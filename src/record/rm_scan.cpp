// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "rm_scan.h"

#include "rm_file_handle.h"

/**
 * @brief 构造记录扫描迭代器，并将内部游标定位到表中第一条有效记录。
 * @param file_handle 待扫描表文件的句柄。
 */
RmScan::RmScan(const RmFileHandle* file_handle) : file_handle_(file_handle) {
    // 从第一个数据页开始，槽号设为 -1 以便 next() 从 0 号槽位起搜索第一条有效记录
    rid_.page_no = RM_FIRST_RECORD_PAGE;
    rid_.slot_no = -1;

    // 推进至第一条有效记录；若表为空则直接进入结束状态
    next();
}

/**
 * @brief 将内部游标推进到文件中下一个存放有效记录的槽位；若无更多记录则置为结束状态。
 * @throws InternalError 获取数据页失败（缓冲池无可用缓冲帧）。
 */
void RmScan::next() {
    // 已到达文件末尾时直接返回，避免越界访问页面
    if (is_end()) {
        return;
    }

    const auto& file_hdr = file_handle_->file_hdr_;

    int page_no = rid_.page_no;
    int slot_no = rid_.slot_no;

    while (page_no < file_hdr.num_pages) {
        // 使用 RmPageGuard 基于 RAII 自动管理页面固定引用，离开本轮作用域即自动解除固定
        auto page_guard = file_handle_->fetch_page_guard(page_no);

        if (!page_guard.valid()) {
            throw InternalError("failed to fetch record page");
        }

        // 在区间 [slot_no + 1, num_records_per_page) 内查找下一个有效槽位；未找到则返回上限值
        int next_slot = Bitmap::next_bit(
            true,
            page_guard->bitmap,
            file_hdr.num_records_per_page,
            slot_no
        );

        if (next_slot < file_hdr.num_records_per_page) {
            rid_.page_no = page_no;
            rid_.slot_no = next_slot;
            return;
        }

        // 当前页面无后续有效记录，切至下一页并重置槽号为 -1 以便从 0 号槽位重新搜索
        page_no++;
        slot_no = -1;
    }

    // 所有数据页遍历完毕，以 page_no == num_pages 与 slot_no == -1 表示扫描结束
    rid_.page_no = file_hdr.num_pages;
    rid_.slot_no = -1;
}

/**
 * @brief 判断扫描是否已到达文件末尾（即当前页号达到或超过已分配总页数）。
 * @return 若已无更多有效记录返回 true，否则返回 false。
 */
bool RmScan::is_end() const {
    return rid_.page_no >= file_handle_->file_hdr_.num_pages;
}

/** @brief 返回迭代器当前指向的记录标识（RID）。 */
Rid RmScan::rid() const {
    return rid_;
}
