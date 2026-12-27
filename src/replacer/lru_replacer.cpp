// Copyright (c) 2023-2027 Renmin University of China
// SPDX-License-Identifier: MulanPSL-2.0

#include "lru_replacer.h"

/** @brief 构造 LRU 替换器并设置可容纳候选缓冲帧的最大数量。 */
LRUReplacer::LRUReplacer(size_t num_pages) { max_size_ = num_pages; }

LRUReplacer::~LRUReplacer() = default;

/**
 * @brief 按 LRU 策略选出并移除一个淘汰目标缓冲帧。
 *
 * LRUlist_ 按解除固定顺序维护候选缓冲帧（队首最近解除固定，队尾最早解除固定），
 * 配合 LRUhash_ 保存帧号到链表迭代器的映射，使主要操作具有平均 O(1) 时间复杂度。
 *
 * @param frame_id 输出参数，成功淘汰时写入被移除的缓冲帧编号。
 * @return 若存在可淘汰的缓冲帧则返回 true，否则返回 false。
 */
bool LRUReplacer::victim(frame_id_t* frame_id) {
    // 通过 scoped_lock 保护 LRUlist_ 和 LRUhash_ 的并发访问一致性
    std::scoped_lock lock{latch_};

    if (LRUlist_.empty()) {
        return false;
    }
    // 队尾是最早解除固定的淘汰目标，需同步从哈希表与链表移除以保持索引一致
    *frame_id = LRUlist_.back();
    LRUhash_.erase(*frame_id);
    LRUlist_.pop_back();
    return true;
}

/**
 * @brief 固定指定缓冲帧，使其从可淘汰候选集合中移除。
 * @param frame_id 需要固定的缓冲帧编号。
 */
void LRUReplacer::pin(frame_id_t frame_id) {
    std::scoped_lock lock{latch_};
    // 已固定的缓冲帧正在被上层使用，不能继续参与淘汰；若不在候选集合中则忽略
    auto it = LRUhash_.find(frame_id);
    if (it != LRUhash_.end()) {
        LRUlist_.erase(it->second);
        LRUhash_.erase(it);
    }
}

/**
 * @brief 解除固定指定缓冲帧，将其加入可淘汰候选集合。
 * @param frame_id 需要解除固定的缓冲帧编号。
 */
void LRUReplacer::unpin(frame_id_t frame_id) {
    std::scoped_lock lock{latch_};
    // 重复解除固定时不重复插入，也不改变已存在候选帧的原有淘汰顺序
    if (LRUhash_.contains(frame_id)) {
        return;
    }
    // 防止候选集合超出缓冲池容量上限
    if (LRUlist_.size() >= max_size_) {
        return;
    }
    // 新进入候选集合的缓冲帧属于最近刚释放状态，插入队首并登记其链表迭代器
    LRUlist_.push_front(frame_id);
    LRUhash_[frame_id] = LRUlist_.begin();
}

/**
 * @brief 返回当前可被淘汰的候选缓冲帧数量。
 * @return 当前候选缓冲帧个数。
 */
size_t LRUReplacer::Size() {
    std::scoped_lock lock{latch_};
    return LRUlist_.size();
}
