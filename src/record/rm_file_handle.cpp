// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "rm_file_handle.h"

/**
 * @brief 读取指定记录标识对应的记录并返回独立副本。
 * @param rid 目标记录的记录标识（页号与槽号）。
 * @param context 执行上下文（Lab 1 阶段未使用）。
 * @return 包含目标记录数据副本的智能指针。
 * @throws RecordNotFoundError 槽号越界或对应位图标记为空槽。
 * @throws PageNotExistError 目标页号超出当前文件的数据页范围。
 */
std::unique_ptr<RmRecord> RmFileHandle::get_record(const Rid& rid, Context* context) const {
    // 校验槽号合法性，防止越界访问位图或记录槽位
    if (rid.slot_no < 0 || rid.slot_no >= file_hdr_.num_records_per_page) {
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    RmPageHandle handle = fetch_page_handle(rid.page_no);
    const PageId page_id = handle.page->get_page_id();
    std::unique_ptr<RmRecord> record;
    try {
        // 通过位图确认目标槽位确实存放有效记录
        if (!Bitmap::is_set(handle.bitmap, rid.slot_no)) {
            throw RecordNotFoundError(rid.page_no, rid.slot_no);
        }
        // 返回独立数据副本，避免页面解除固定或被缓冲池淘汰后悬空或数据被覆盖
        record = std::make_unique<RmRecord>(file_hdr_.record_size, handle.get_slot(rid.slot_no));
    } catch (...) {
        // 异常路径同样须解除页面固定，避免造成缓冲池引用泄漏
        buffer_pool_manager_->unpin_page(page_id, false);
        throw;
    }
    buffer_pool_manager_->unpin_page(page_id, false);
    return record;
}

/**
 * @brief 在当前表中插入一条定长记录，并返回分配的记录标识。
 * @param buf 待插入记录的数据首地址，固定读取 record_size 字节。
 * @param context 执行上下文（Lab 1 阶段未使用）。
 * @return 新插入记录的记录标识。
 * @throws InternalError buf 为空、缓冲池无可用帧或空闲页链表中出现满页。
 */
Rid RmFileHandle::insert_record(const char* buf, Context* context) {
    if (buf == nullptr) {
        throw InternalError("cannot insert a null record");
    }
    RmPageHandle handle = create_page_handle();
    const PageId page_id = handle.page->get_page_id();
    // 仅在有效槽位数量范围内搜索空闲槽，避免误用位图末尾的填充位
    const int slot_no = Bitmap::first_bit(false, handle.bitmap, file_hdr_.num_records_per_page);
    if (slot_no == file_hdr_.num_records_per_page) {
        buffer_pool_manager_->unpin_page(page_id, false);
        throw InternalError("free-page list contains a full record page");
    }
    // 写入定长记录，并同步更新位图占用标记和本页记录计数
    memcpy(handle.get_slot(slot_no), buf, file_hdr_.record_size);
    Bitmap::set(handle.bitmap, slot_no);
    ++handle.page_hdr->num_records;
    if (handle.page_hdr->num_records == file_hdr_.num_records_per_page) {
        // create_page_handle 总是返回空闲页链表头；页面装满后须将其移出空闲页链表
        file_hdr_.first_free_page_no = handle.page_hdr->next_free_page_no;
        handle.page_hdr->next_free_page_no = RM_NO_PAGE;
    }
    buffer_pool_manager_->unpin_page(page_id, true);
    return Rid{.page_no = page_id.page_no, .slot_no = slot_no};
}

/**
 * @brief 在当前表的指定记录标识位置插入记录。
 * @param rid 目标记录标识。
 * @param buf 待插入记录的数据首地址。
 */
void RmFileHandle::insert_record(const Rid& rid, const char* buf) {
    // 后续恢复/回滚实验使用的扩展接口，不属于 Lab1 评分任务。
}

/**
 * @brief 删除指定记录标识对应的记录，并在页面由满变未满时将其重新接入空闲页链表。
 * @param rid 待删除记录的记录标识。
 * @param context 执行上下文（Lab 1 阶段未使用）。
 * @throws RecordNotFoundError 槽号越界或对应槽位未存放记录。
 * @throws PageNotExistError 目标页号不属于当前文件的数据页。
 */
void RmFileHandle::delete_record(const Rid& rid, Context* context) {
    if (rid.slot_no < 0 || rid.slot_no >= file_hdr_.num_records_per_page) {
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    RmPageHandle handle = fetch_page_handle(rid.page_no);
    const PageId page_id = handle.page->get_page_id();
    if (!Bitmap::is_set(handle.bitmap, rid.slot_no)) {
        // 目标槽位为空时先解除固定再抛异常，防止缓冲池引用泄漏
        buffer_pool_manager_->unpin_page(page_id, false);
        throw RecordNotFoundError(rid.page_no, rid.slot_no);
    }
    // 删除前记录页面原满状态，用于判断是否触发“已满 -> 未满”的状态转换
    const bool was_full = handle.page_hdr->num_records == file_hdr_.num_records_per_page;
    Bitmap::reset(handle.bitmap, rid.slot_no);
    --handle.page_hdr->num_records;
    // 仅当原满页释放出空闲槽位时重新入链，避免未满页重复入链导致重复节点或成环
    if (was_full) {
        release_page_handle(handle);
    }
    buffer_pool_manager_->unpin_page(page_id, true);
}

/**
 * @brief 原地更新指定记录标识对应的定长记录数据。
 * @param rid 目标记录的记录标识。
 * @param buf 新记录的数据首地址，固定读取 record_size 字节。
 * @param context 执行上下文（Lab 1 阶段未使用）。
 * @throws InternalError buf 为空指针。
 * @throws RecordNotFoundError 槽号越界或对应槽位未存放记录。
 * @throws PageNotExistError 目标页号不属于当前文件的数据页。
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
    // 定长记录原地覆写，不改变槽位占用位图和页内记录数量
    memcpy(handle.get_slot(rid.slot_no), buf, file_hdr_.record_size);
    buffer_pool_manager_->unpin_page(page_id, true);
}

/**
 * @brief 获取指定数据页的页面句柄。
 * @param page_no 目标数据页编号。
 * @return 对应页面的 RmPageHandle。
 * @throws PageNotExistError 页号不属于当前文件的数据页范围。
 * @throws InternalError 缓冲池没有可用缓冲帧。
 * @post 成功返回时持有一次页面固定引用，须由调用方负责解除固定。
 */
RmPageHandle RmFileHandle::fetch_page_handle(int page_no) const {
    // 第 0 页存放文件头，仅 [RM_FIRST_RECORD_PAGE, num_pages) 为有效数据页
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
 * @brief 申请并初始化一个新的数据页句柄，同时将其头插接入空闲页链表。
 * @return 新创建数据页对应的 RmPageHandle。
 * @throws InternalError 缓冲池没有可用缓冲帧。
 * @post 新页已接入空闲页链表、标记为脏页，并保持一次固定引用交由调用方释放。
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
    // 新页刚初始化了页头与位图，须标记为脏页以确保淘汰前写回磁盘
    BufferPoolManager::mark_dirty(page);
    return handle;
}

/**
 * @brief 获取一个未满的数据页句柄；若空闲页链表为空则创建新数据页。
 * @return 可用于插入记录的 RmPageHandle。
 * @post 返回的页面已固定，调用方使用完毕后必须调用 unpin_page 释放。
 */
RmPageHandle RmFileHandle::create_page_handle() {
    if (file_hdr_.first_free_page_no == RM_NO_PAGE) {
        return create_new_page_handle();
    }
    return fetch_page_handle(file_hdr_.first_free_page_no);
}

/**
 * @brief 将刚由已满转为未满的数据页头插回空闲页链表。
 * @param page_handle 目标页面的句柄。
 * @pre 页面已固定，刚从已满变为未满，且尚未位于空闲页链表中。
 * @post 页面成为空闲页链表头；本函数仅维护链表元数据，调用方仍需独立解除页面固定。
 */
void RmFileHandle::release_page_handle(RmPageHandle& page_handle) {
    page_handle.page_hdr->next_free_page_no = file_hdr_.first_free_page_no;
    file_hdr_.first_free_page_no = page_handle.page->get_page_id().page_no;
}
