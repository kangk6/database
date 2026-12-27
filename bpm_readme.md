# 陈礼林：任务 1.3 缓冲池管理器（阶段性联调记录）

> **阶段说明**：本文档记录任务 1.3（`BufferPoolManager`）在独立开发与早期联调阶段的实现范围、设计约束和历史测试结果。后续任务 2.1（`RmFileHandle`）与任务 2.2（`RmScan`）均已完成集成，最终 Lab 1 全量验收已达到 **8/8 项 CTest（21/21 个 GoogleTest 用例）全部通过**。项目最终实验说明与完整验收结果请参阅根目录 [LAB1_README.md](LAB1_README.md)。

本模块历史交付分支为 `chenlilin-bpm`（`TEAM.md` 中原规划分支名为 `feat/chenlilin-bpm`），已合并至 `main`。

## 实现范围

源码改动集中在 `src/storage/buffer_pool_manager.cpp`，完成以下 8 个方法：

| 方法 | 职责 |
| --- | --- |
| `find_victim_page` | 优先使用空闲帧，否则向 LRU 替换器申请可淘汰帧 |
| `update_page` | 保存旧脏页，更新页表，重置帧的数据及元信息 |
| `fetch_page` | 获取并固定指定页；未命中时从磁盘读入 |
| `new_page` | 分配页号并创建空白页；没有可用帧时返回空指针 |
| `unpin_page` | 释放一次引用，保留脏标记，最后一次释放后允许淘汰 |
| `delete_page` | 移除未被固定的驻留页，回收帧；不删除磁盘文件 |
| `flush_page` | 强制写回指定驻留页，不改变其引用计数 |
| `flush_all_pages` | 写回指定文件的全部驻留页 |

构造函数、公共头文件、PageGuard 和测试源码沿用框架版本；PageGuard 通过现有接口调用本模块。本模块依赖康凯完成的任务 1.1 `DiskManager` 和任务 1.2 `LRUReplacer`。

## 设计约束

- 页表使用完整的 `(fd, page_no)` 标识页面，不同文件的同号页相互独立。
- `pin_count > 0` 的页面不可淘汰或删除；引用减至 0 后才交给 LRU 替换器。
- 解除固定时合并新旧脏标记，避免后一次只读操作清除已有修改。
- 淘汰或删除脏页前先写回磁盘；帧被回收时同时清理页表、替换器和页面元信息。
- 新建失败时不消耗页号；`flush_all_pages(fd)` 只处理指定文件，不改变引用计数。
- 6 个公有操作使用 `std::scoped_lock` 保护缓冲池状态；两个私有辅助函数由已持锁的调用方使用。
- 批量刷盘直接处理页面，不嵌套调用会获取同一把锁的 `flush_page`。

## 实测环境

| 项目 | 本次环境 |
| --- | --- |
| 系统 | Ubuntu 22.04 虚拟机 |
| 编译器 | GCC 11.4，C++20 |
| 构建工具 | CMake 3.28.6，Debug 预设 |
| 依赖测试 | GoogleTest / CTest |

移植到其他环境时，遵循仓库要求：GCC 11 及以上或 Clang 14 及以上、CMake 3.22 及以上，并支持 C++20。

## 历史测试记录（任务 1.3 独立联调阶段）

### 1. 四项相关测试复现

以下命令在 Ubuntu 仓库根目录执行，用于编译并验证磁盘管理、LRU 替换器、缓冲池与 PageGuard 四项测试目标：

```bash
git submodule update --init --recursive
cmake --preset debug
cmake --build --preset debug -j 4 --target \
  lab1_disk_manager_test lab1_lru_replacer_test \
  lab1_buffer_pool_manager_test lab1_page_guard_test
ctest --preset lab1 \
  -R '^lab1_(disk_manager|lru_replacer|buffer_pool_manager|page_guard)_test$' \
  --output-on-failure --timeout 300 -V
```

CTest 会在各目标的独立测试目录中运行，避免把测试数据生成在源码目录。

| 测试目标 | 用例数 | 当时实测结果 |
| --- | ---: | --- |
| `lab1_disk_manager_test` | 2 | 全部通过 |
| `lab1_lru_replacer_test` | 3 | 全部通过 |
| `lab1_buffer_pool_manager_test` | 4 | 全部通过 |
| `lab1_page_guard_test` | 3 | 全部通过 |

2026-11-29 干净构建后，上述 4 项 CTest、12 个内部用例全部通过，0 个跳过；CTest 总测试时间为 17.53 秒。BPM 测试覆盖基础操作、1 万页读写、多文件随机读写和并发；PageGuard 测试覆盖引用释放、移动及脏标记传播。

### 2. 当时全量 Lab 1 回归测试记录（7/8，任务二尚未合入）

在任务 1.3 联调阶段运行全量 8 项 CTest 时，当时的回归结果为 **7/8 项 CTest 通过**（总测试时间 12.57 秒；内部用例 20 个通过、1 个失败、0 个跳过）：

| 测试目标 | 内部用例数 | 当时阶段结果 |
| --- | ---: | --- |
| `lab1_disk_manager_test` | 2 | 通过 |
| `lab1_lru_replacer_test` | 3 | 通过 |
| `lab1_buffer_pool_manager_test` | 4 | 通过 |
| `lab1_page_guard_test` | 3 | 通过 |
| `lab1_record_manager_test` | 2 | `SimpleTest` 失败，`MultipleFilesTest` 通过 |
| `lab1_record_types_test` | 3 | 通过 |
| `lab1_record_layout_test` | 2 | 通过 |
| `lab1_rm_page_guard_test` | 2 | 通过 |

当时记录管理模块尚未完成实现（`get_record` 返回空指针，`insert_record` 返回无效 `Rid`，`RmScan` 构造与 `next` 为空，`is_end` 固定返回 `false`），因此 `lab1_record_manager_test` 中的 `SimpleTest` 失败属于预期现象。后续程可涵与温芷滢完成任务 2.1 和任务 2.2 并集成到 `main` 后，全量 Lab 1 验收已全部通过（8/8），最终结果见 [LAB1_README.md](LAB1_README.md)。
