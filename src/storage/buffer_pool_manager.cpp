// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "buffer_pool_manager.h"

#include "disk_manager.h"

/**
 * @brief 获取一个可用缓冲帧，优先从空闲帧链表取帧，无空闲帧时由 LRU 替换器选择淘汰目标。
 * @pre 调用方已持有 latch_。
 */
bool BufferPoolManager::find_victim_page(frame_id_t* frame_id) {
    if (!free_list_.empty()) {
        *frame_id = free_list_.front();
        free_list_.pop_front();
        return true;
    }
    return replacer_->victim(frame_id);
}

/**
 * @brief 写回旧脏页并重置缓冲帧元数据；新页面标识无效时表示回收帧，不建立新页表映射。
 * @pre 调用方已持有 latch_。
 */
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

/** @brief 获取并固定指定页面；页表命中时直接复用，未命中时申请缓冲帧并从磁盘读入。 */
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
    // 页面被固定后须从可淘汰集合移除，防止使用期间被换出
    replacer_->pin(frame_id);
    return page;
}

/** @brief 解除一次页面固定，保留已有脏标记，仅在引用计数减至 0 时允许参与淘汰。 */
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
    // 采用逻辑或合并脏标记，避免后续只读调用传入 false 覆盖已有的修改状态
    page.is_dirty_ = page.is_dirty_ || is_dirty;
    if (--page.pin_count_ == 0) {
        replacer_->unpin(it->second);
    }
    return true;
}

/** @brief 强制写回指定驻留页面到磁盘，不改变其引用计数和淘汰顺序。 */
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

/** @brief 创建并固定一个空白页面；先确认存在可用缓冲帧再分配页号，避免池满时浪费页号。 */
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

/** @brief 移除未被固定的驻留页面并将缓冲帧归还空闲帧链表（仅回收缓冲池页面，不删除磁盘文件）。 */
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
    // 归还空闲帧链表前须将其从替换器移除，防止帧同时出现在两个结构中
    replacer_->pin(frame_id);
    free_list_.push_back(frame_id);
    return true;
}

/** @brief 写回指定文件的全部驻留页面；直接持锁遍历处理，避免嵌套调用 flush_page 重复加锁。 */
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
