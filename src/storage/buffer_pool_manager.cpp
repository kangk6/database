// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "buffer_pool_manager.h"

#include "disk_manager.h"

/** @brief 寻找可用帧。两个私有辅助函数均由已持有 latch_ 的调用方使用。 */
bool BufferPoolManager::find_victim_page(frame_id_t* frame_id) {
    if (!free_list_.empty()) {
        *frame_id = free_list_.front();
        free_list_.pop_front();
        return true;
    }
    return replacer_->victim(frame_id);
}

/** @brief 保存旧脏页并重置帧；无效的新页号表示回收，不建立页表映射。 */
void BufferPoolManager::update_page(Page* page, PageId new_page_id, frame_id_t new_frame_id) {
    if (page->is_dirty_) {
        disk_manager_->write_page(page->id_.fd, page->id_.page_no, page->data_, PAGE_SIZE);
    }
    page_table_.erase(page->id_);
    page->reset_memory();
    page->id_ = new_page_id;
    page->is_dirty_ = false;
    page->pin_count_ = 0;
    if (new_page_id.page_no != INVALID_PAGE_ID) {
        page_table_[new_page_id] = new_frame_id;
    }
}

/** @brief 获取并固定指定页；没有可用帧时返回空指针。 */
Page* BufferPoolManager::fetch_page(PageId page_id) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    frame_id_t frame_id;
    if (it != page_table_.end()) {
        frame_id = it->second;
    } else {
        if (!find_victim_page(&frame_id)) {
            return nullptr;
        }
        update_page(&pages_[frame_id], page_id, frame_id);
        disk_manager_->read_page(page_id.fd, page_id.page_no, pages_[frame_id].data_, PAGE_SIZE);
    }
    Page* page = &pages_[frame_id];
    ++page->pin_count_;
    replacer_->pin(frame_id);
    return page;
}

/** @brief 释放一次引用，保留已有脏标记，最后一次释放后才允许淘汰。 */
bool BufferPoolManager::unpin_page(PageId page_id, bool is_dirty) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return false;
    }
    Page& page = pages_[it->second];
    if (page.pin_count_ == 0) {
        return false;
    }
    page.is_dirty_ = page.is_dirty_ || is_dirty;
    if (--page.pin_count_ == 0) {
        replacer_->unpin(it->second);
    }
    return true;
}

/** @brief 强制写回驻留页，不改变引用计数和替换顺序。 */
bool BufferPoolManager::flush_page(PageId page_id) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return false;
    }
    Page& page = pages_[it->second];
    disk_manager_->write_page(page_id.fd, page_id.page_no, page.data_, PAGE_SIZE);
    page.is_dirty_ = false;
    return true;
}

/** @brief 创建并固定一个空白页；池满且无可淘汰帧时不分配页号。 */
Page* BufferPoolManager::new_page(PageId* page_id) {
    std::scoped_lock lock{latch_};
    frame_id_t frame_id;
    if (!find_victim_page(&frame_id)) {
        return nullptr;
    }
    const PageId new_page_id{page_id->fd, disk_manager_->allocate_page(page_id->fd)};
    Page* page = &pages_[frame_id];
    update_page(page, new_page_id, frame_id);
    page->pin_count_ = 1;
    replacer_->pin(frame_id);
    *page_id = new_page_id;
    return page;
}

/** @brief 移除未被固定的驻留页，将帧归还空闲表。 */
bool BufferPoolManager::delete_page(PageId page_id) {
    std::scoped_lock lock{latch_};
    auto it = page_table_.find(page_id);
    if (it == page_table_.end()) {
        return true;
    }
    const frame_id_t frame_id = it->second;
    Page* page = &pages_[frame_id];
    if (page->pin_count_ != 0) {
        return false;
    }
    update_page(page, PageId{}, frame_id);
    replacer_->pin(frame_id);
    free_list_.push_back(frame_id);
    return true;
}

/** @brief 写回指定文件的全部驻留页；直接处理，避免嵌套获取同一把锁。 */
void BufferPoolManager::flush_all_pages(int fd) {
    std::scoped_lock lock{latch_};
    for (const auto& [page_id, frame_id] : page_table_) {
        if (page_id.fd == fd) {
            Page& page = pages_[frame_id];
            disk_manager_->write_page(fd, page_id.page_no, page.data_, PAGE_SIZE);
            page.is_dirty_ = false;
        }
    }
}
