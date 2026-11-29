
// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "rm_scan.h"

#include "rm_file_handle.h"

/**
 * @brief 初始化file_handle和rid
 * @param file_handle
 */
RmScan::RmScan(const RmFileHandle* file_handle) : file_handle_(file_handle) {
    // 从第一个数据页开始，slot_no = -1 表示尚未检查任何slot
    rid_.page_no = RM_FIRST_RECORD_PAGE;
    rid_.slot_no = -1;

    // 定位到第一条有效记录
    next();
}

/**
 * @brief 找到文件中下一个存放了记录的位置
 */
void RmScan::next() {
    // 已经遍历结束，不再移动
    if (is_end()) {
        return;
    }

    const auto& file_hdr = file_handle_->file_hdr_;

    int page_no = rid_.page_no;
    int slot_no = rid_.slot_no;

    // 遍历所有数据页
    while (page_no < file_hdr.num_pages) {
        // 获取当前页面
        auto page_guard = file_handle_->fetch_page_guard(page_no);

        if (!page_guard.valid()) {
            throw InternalError("failed to fetch record page");
        }

        // 在当前页面寻找下一个有效slot
        int next_slot = Bitmap::next_bit(
            true,
            page_guard->bitmap,
            file_hdr.num_records_per_page,
            slot_no
        );

        if (next_slot < file_hdr.num_records_per_page) {
            // 找到记录，更新当前RID
            rid_.page_no = page_no;
            rid_.slot_no = next_slot;
            return;
        }

        // 当前页面没有更多记录，切换到下一页
        page_no++;
        slot_no = -1;
    }

    // 所有页面遍历完毕，设置结束标记
    rid_.page_no = file_hdr.num_pages;
    rid_.slot_no = -1;
}

/**
 * @brief 判断是否到达文件末尾
 */
bool RmScan::is_end() const {
    return rid_.page_no >= file_handle_->file_hdr_.num_pages;
}

/**
 * @brief RmScan内部存放的rid
 */
Rid RmScan::rid() const {
    return rid_;
}
