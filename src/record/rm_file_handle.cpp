// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "rm_file_handle.h"

/**
 * @description: 获取当前表中记录号为rid的记录
 * @param {Rid&} rid 记录号，指定记录的位置
 * @param {Context*} context
 * @return {unique_ptr<RmRecord>} rid对应的记录对象指针
 */
std::unique_ptr<RmRecord> RmFileHandle::get_record(const Rid& rid, Context* context) const {
    if (rid.slot_no < 0 || rid.slot_no >= file_hdr_.num_records_per_page) {
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    RmPageHandle handle = fetch_page_handle(rid.page_no);
    const PageId page_id = handle.page->get_page_id();
    std::unique_ptr<RmRecord> record;
    try {
        if (!Bitmap::is_set(handle.bitmap, rid.slot_no)) {
            throw RecordNotFoundError(rid.page_no, rid.slot_no);
        }
        // 返回独立副本，页面解除固定或被淘汰后记录仍然有效。
        record = std::make_unique<RmRecord>(file_hdr_.record_size, handle.get_slot(rid.slot_no));
    } catch (...) {
        buffer_pool_manager_->unpin_page(page_id, false);
        throw;
    }
    buffer_pool_manager_->unpin_page(page_id, false);
    return record;
}

/**
 * @description: 在当前表中插入一条记录，不指定插入位置
 * @param {const char*} buf 要插入的记录数据，只读取 record_size 字节
 * @param {Context*} context
 * @return {Rid} 插入的记录的记录号（位置）
 */
Rid RmFileHandle::insert_record(const char* buf, Context* context) {
    if (buf == nullptr) {
        throw InternalError("cannot insert a null record");
    }
    RmPageHandle handle = create_page_handle();
    const PageId page_id = handle.page->get_page_id();
    const int slot_no = Bitmap::first_bit(false, handle.bitmap, file_hdr_.num_records_per_page);
    if (slot_no == file_hdr_.num_records_per_page) {
        buffer_pool_manager_->unpin_page(page_id, false);
        throw InternalError("free-page list contains a full record page");
    }
    memcpy(handle.get_slot(slot_no), buf, file_hdr_.record_size);
    Bitmap::set(handle.bitmap, slot_no);
    ++handle.page_hdr->num_records;
    if (handle.page_hdr->num_records == file_hdr_.num_records_per_page) {
        // create_page_handle 总是返回链表头；装满后将它移出空闲链表。
        file_hdr_.first_free_page_no = handle.page_hdr->next_free_page_no;
        handle.page_hdr->next_free_page_no = RM_NO_PAGE;
    }
    buffer_pool_manager_->unpin_page(page_id, true);
    return Rid{.page_no = page_id.page_no, .slot_no = slot_no};
}

/**
 * @description: 在当前表中的指定位置插入一条记录
 * @param {Rid&} rid 要插入记录的位置
 * @param {const char*} buf 要插入的记录数据，只读取 record_size 字节
 */
void RmFileHandle::insert_record(const Rid& rid, const char* buf) {
    // 后续恢复/回滚实验使用的扩展接口，不属于 Lab1 评分任务。
}

/**
 * @description: 删除记录文件中记录号为rid的记录
 * @param {Rid&} rid 要删除的记录的记录号（位置）
 * @param {Context*} context
 */
void RmFileHandle::delete_record(const Rid& rid, Context* context) {
    if (rid.slot_no < 0 || rid.slot_no >= file_hdr_.num_records_per_page) {
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    RmPageHandle handle = fetch_page_handle(rid.page_no);
    const PageId page_id = handle.page->get_page_id();
    if (!Bitmap::is_set(handle.bitmap, rid.slot_no)) {
        buffer_pool_manager_->unpin_page(page_id, false);
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    const bool was_full = handle.page_hdr->num_records == file_hdr_.num_records_per_page;
    Bitmap::reset(handle.bitmap, rid.slot_no);
    --handle.page_hdr->num_records;
    if (was_full) {
        release_page_handle(handle);
    }
    buffer_pool_manager_->unpin_page(page_id, true);
}

/**
 * @description: 更新记录文件中记录号为rid的记录
 * @param {Rid&} rid 要更新的记录的记录号（位置）
 * @param {const char*} buf 新记录的数据，只读取 record_size 字节
 * @param {Context*} context
 */
void RmFileHandle::update_record(const Rid& rid, const char* buf, Context* context) {
    if (buf == nullptr) {
        throw InternalError("cannot update from a null record");
    }
    if (rid.slot_no < 0 || rid.slot_no >= file_hdr_.num_records_per_page) {
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    RmPageHandle handle = fetch_page_handle(rid.page_no);
    const PageId page_id = handle.page->get_page_id();
    if (!Bitmap::is_set(handle.bitmap, rid.slot_no)) {
        buffer_pool_manager_->unpin_page(page_id, false);
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    memcpy(handle.get_slot(rid.slot_no), buf, file_hdr_.record_size);
    buffer_pool_manager_->unpin_page(page_id, true);
}

/**
 * 以下函数为辅助函数，仅提供参考，可以选择完成如下函数，也可以删除如下函数，在单元测试中不涉及如下函数接口的直接调用
 */
/**
 * @description: 获取指定页面的页面句柄
 * @param {int} page_no 页面号
 * @return {RmPageHandle} 指定页面的句柄
 * @throws PageNotExistError 页号不属于当前文件的数据页。
 * @throws InternalError 缓冲池没有可用帧。
 * @post 成功返回时持有一次 pin，调用方负责 unpin。
 */
RmPageHandle RmFileHandle::fetch_page_handle(int page_no) const {
    if (page_no < RM_FIRST_RECORD_PAGE || page_no >= file_hdr_.num_pages) {
        throw PageNotExistError(disk_manager_->get_file_name(fd_), page_no);
    }
    Page* page = buffer_pool_manager_->fetch_page(PageId{.fd = fd_, .page_no = page_no});
    if (page == nullptr) {
        throw InternalError("failed to fetch record page: buffer pool is full");
    }
    return {&file_hdr_, page};
}

/**
 * @description: 创建一个新的page handle
 * @return {RmPageHandle} 新的PageHandle
 * @post 新页加入空闲页链表，标记为脏，并保持一次 pin 交给调用方。
 */
RmPageHandle RmFileHandle::create_new_page_handle() {
    PageId page_id{.fd = fd_, .page_no = INVALID_PAGE_ID};
    Page* page = buffer_pool_manager_->new_page(&page_id);
    if (page == nullptr) {
        throw InternalError("failed to create record page: buffer pool is full");
    }
    RmPageHandle handle(&file_hdr_, page);
    handle.page_hdr->num_records = 0;
    handle.page_hdr->next_free_page_no = file_hdr_.first_free_page_no;
    Bitmap::init(handle.bitmap, file_hdr_.bitmap_size);
    ++file_hdr_.num_pages;
    file_hdr_.first_free_page_no = page_id.page_no;
    BufferPoolManager::mark_dirty(page);
    return handle;
}

/**
 * @brief 创建或获取一个空闲的page handle
 *
 * @return RmPageHandle 返回生成的空闲page handle
 * @note pin the page, remember to unpin it outside!
 */
RmPageHandle RmFileHandle::create_page_handle() {
    if (file_hdr_.first_free_page_no == RM_NO_PAGE) {
        return create_new_page_handle();
    }
    return fetch_page_handle(file_hdr_.first_free_page_no);
}

/**
 * @description: 当一个页面从没有空闲空间的状态变为有空闲空间状态时，更新文件头和页头中空闲页面相关的元数据
 * @pre 页面已固定，刚从已满变为未满，尚未位于空闲页链表中。
 * @post 页面成为空闲链表头；调用方负责携带脏标记解除固定。
 */
void RmFileHandle::release_page_handle(RmPageHandle& page_handle) {
    page_handle.page_hdr->next_free_page_no = file_hdr_.first_free_page_no;
    file_hdr_.first_free_page_no = page_handle.page->get_page_id().page_no;
}
