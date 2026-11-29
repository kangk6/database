// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include <gtest/gtest.h>

#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "record/rm_manager.h"

/** @brief 单帧缓冲池强制跨页淘汰；不依赖任务 2.2 的 RmScan。 */
class RecordOperationsTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (disk_.is_file(filename_)) {
            disk_.destroy_file(filename_);
        }
        manager_.create_file(filename_, RM_MAX_RECORD_SIZE);
        file_ = manager_.open_file(filename_);
    }

    void TearDown() override {
        EXPECT_TRUE(pool_.get_pin_snapshot().empty());
        manager_.close_file(file_.get());
        file_.reset();
        manager_.destroy_file(filename_);
    }

    void reopen() {
        manager_.close_file(file_.get());
        file_ = manager_.open_file(filename_);
    }

    /** @brief 对照所有数据页，检查 bitmap、计数和空闲页链表的一致性。 */
    void check_layout() {
        const RmFileHdr hdr = file_->get_file_hdr();
        std::set<int> expected_free_pages;
        std::map<int, int> next_pages;
        for (int page_no = RM_FIRST_RECORD_PAGE; page_no < hdr.num_pages; ++page_no) {
            RmPageHandle page = file_->fetch_page_handle(page_no);
            int occupied = 0;
            for (int slot = 0; slot < hdr.num_records_per_page; ++slot) {
                occupied += Bitmap::is_set(page.bitmap, slot) ? 1 : 0;
            }
            EXPECT_EQ(page.page_hdr->num_records, occupied);
            if (occupied < hdr.num_records_per_page) {
                expected_free_pages.insert(page_no);
            }
            next_pages[page_no] = page.page_hdr->next_free_page_no;
            EXPECT_TRUE(pool_.unpin_page(page.page->get_page_id(), false));
        }
        std::set<int> actual_free_pages;
        for (int page_no = hdr.first_free_page_no; page_no != RM_NO_PAGE; page_no = next_pages.at(page_no)) {
            ASSERT_TRUE(next_pages.contains(page_no));
            ASSERT_TRUE(actual_free_pages.insert(page_no).second) << "cycle or duplicate free page";
        }
        EXPECT_EQ(actual_free_pages, expected_free_pages);
        EXPECT_TRUE(pool_.get_pin_snapshot().empty());
    }

    const std::string filename_ = "record_operations_test.db";
    DiskManager disk_;
    BufferPoolManager pool_{1, &disk_};
    RmManager manager_{&disk_, &pool_};
    std::unique_ptr<RmFileHandle> file_;
};

TEST_F(RecordOperationsTest, ReadsOwnCopiesAndUpdatesOnlyTheSelectedRecord) {
    const std::string original(RM_MAX_RECORD_SIZE, '\0');
    const std::string replacement(RM_MAX_RECORD_SIZE, 'b');
    const Rid first = file_->insert_record(original.data(), nullptr);
    const Rid second = file_->insert_record(replacement.data(), nullptr);
    auto copy = file_->get_record(first, nullptr);
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(copy->size, RM_MAX_RECORD_SIZE);
    file_->update_record(first, replacement.data(), nullptr);
    EXPECT_EQ(std::string(copy->data, copy->size), original);
    EXPECT_EQ(file_->get_file_hdr().num_pages, 2);
    reopen();
    for (Rid rid : {first, second}) {
        auto record = file_->get_record(rid, nullptr);
        EXPECT_EQ(std::string(record->data, record->size), replacement);
    }
    check_layout();
}

TEST_F(RecordOperationsTest, ReusesDeletedSlotsAcrossPagesAndReopen) {
    const std::string value(RM_MAX_RECORD_SIZE, 'x');
    const int capacity = file_->get_file_hdr().num_records_per_page;
    std::vector<Rid> records;
    for (int i = 0; i < 3 * capacity + 2; ++i) {
        records.push_back(file_->insert_record(value.data(), nullptr));
    }
    const int page_count = file_->get_file_hdr().num_pages;
    const std::set<int> deleted_indices{0, 1, capacity, 2 * capacity, 3 * capacity};
    std::set<std::pair<int, int>> holes;
    for (int index : deleted_indices) {
        const Rid rid = records[index];
        file_->delete_record(rid, nullptr);
        holes.emplace(rid.page_no, rid.slot_no);
        EXPECT_FALSE(file_->is_record(rid));
        EXPECT_THROW(file_->get_record(rid, nullptr), RecordNotFoundError);
        check_layout();
    }
    reopen();
    check_layout();
    // 填满所有页面；最终应精确复用所有删除的槽位，不增加页面。
    while (file_->get_file_hdr().first_free_page_no != RM_NO_PAGE) {
        const Rid inserted = file_->insert_record(value.data(), nullptr);
        holes.erase({inserted.page_no, inserted.slot_no});
        ASSERT_EQ(file_->get_file_hdr().num_pages, page_count);
        check_layout();
    }
    EXPECT_TRUE(holes.empty());
    for (Rid rid : records) {
        auto record = file_->get_record(rid, nullptr);
        EXPECT_EQ(std::string(record->data, record->size), value);
    }
    // 删除全部记录后，再插入同样数量的数据仍应复用原来的页。
    for (int page_no = 1; page_no < page_count; ++page_no) {
        for (int slot = 0; slot < capacity; ++slot) {
            file_->delete_record(Rid{page_no, slot}, nullptr);
        }
    }
    check_layout();
    for (int i = 0; i < (page_count - 1) * capacity; ++i) {
        file_->insert_record(value.data(), nullptr);
    }
    EXPECT_EQ(file_->get_file_hdr().num_pages, page_count);
    check_layout();
}

TEST_F(RecordOperationsTest, RejectsInvalidAndDeletedRecordsWithoutLeakingPins) {
    const std::string value(RM_MAX_RECORD_SIZE, 'v');
    const Rid rid = file_->insert_record(value.data(), nullptr);
    const int capacity = file_->get_file_hdr().num_records_per_page;
    for (Rid invalid : {Rid{rid.page_no, -1}, Rid{rid.page_no, capacity}, Rid{rid.page_no, 1}}) {
        EXPECT_THROW(file_->get_record(invalid, nullptr), RecordNotFoundError);
        EXPECT_THROW(file_->delete_record(invalid, nullptr), RecordNotFoundError);
        EXPECT_THROW(file_->update_record(invalid, value.data(), nullptr), RecordNotFoundError);
    }
    for (int page_no : {-1, 0, file_->get_file_hdr().num_pages}) {
        EXPECT_THROW(file_->fetch_page_handle(page_no), PageNotExistError);
    }
    EXPECT_THROW(file_->insert_record(nullptr, nullptr), InternalError);
    EXPECT_THROW(file_->update_record(rid, nullptr, nullptr), InternalError);
    file_->delete_record(rid, nullptr);
    EXPECT_THROW(file_->delete_record(rid, nullptr), RecordNotFoundError);
    EXPECT_THROW(file_->update_record(rid, value.data(), nullptr), RecordNotFoundError);
    EXPECT_THROW(file_->get_record(rid, nullptr), RecordNotFoundError);
    check_layout();
}

TEST_F(RecordOperationsTest, ReportsPoolExhaustionWithoutConsumingPageNumbers) {
    RmPageHandle page = file_->create_new_page_handle();
    const PageId page_id = page.page->get_page_id();
    EXPECT_TRUE(page.page->is_dirty());
    EXPECT_EQ(pool_.get_pin_snapshot().at(page_id), 1);
    const RmFileHdr before = file_->get_file_hdr();
    EXPECT_THROW(file_->create_new_page_handle(), InternalError);
    EXPECT_EQ(file_->get_file_hdr().num_pages, before.num_pages);
    EXPECT_EQ(file_->get_file_hdr().first_free_page_no, before.first_free_page_no);
    EXPECT_EQ(disk_.get_fd2pageno(file_->fd()), before.num_pages);
    ASSERT_TRUE(pool_.unpin_page(page_id, false));
    // 新建第二张页并将它固定，迫使读取第一张页的请求失败。
    page = file_->create_new_page_handle();
    EXPECT_THROW(file_->fetch_page_handle(page_id.page_no), InternalError);
    ASSERT_TRUE(pool_.unpin_page(page.page->get_page_id(), false));
    reopen();
    check_layout();
}

TEST_F(RecordOperationsTest, RandomOperationsMatchAnIndependentModel) {
    std::mt19937 random(20261129);
    std::map<std::pair<int, int>, std::string> expected;
    for (int round = 0; round < 600; ++round) {
        const unsigned operation = random() % 3;
        if (expected.empty() || operation == 0) {
            const std::string value(RM_MAX_RECORD_SIZE, static_cast<char>(random() % 256));
            const Rid rid = file_->insert_record(value.data(), nullptr);
            ASSERT_TRUE(expected.emplace(std::make_pair(rid.page_no, rid.slot_no), value).second);
        } else {
            auto it = expected.begin();
            std::advance(it, random() % expected.size());
            const Rid rid{it->first.first, it->first.second};
            if (operation == 1) {
                const std::string value(RM_MAX_RECORD_SIZE, static_cast<char>(random() % 256));
                file_->update_record(rid, value.data(), nullptr);
                it->second = value;
            } else {
                file_->delete_record(rid, nullptr);
                expected.erase(it);
            }
        }
        if (round % 50 == 0) {
            reopen();
        }
        for (const auto& [position, value] : expected) {
            auto record = file_->get_record(Rid{position.first, position.second}, nullptr);
            ASSERT_EQ(std::string(record->data, record->size), value);
        }
        check_layout();
    }
}
