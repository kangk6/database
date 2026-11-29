# 陈礼林：任务 1.3 缓冲池管理器

本说明记录 `BufferPoolManager` 的实现范围、设计约束、复现方法和组内交接事项。
本次交付分支为 `chenlilin-bpm`；`TEAM.md` 中的 `feat/chenlilin-bpm` 是原分支命名。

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

构造函数、公共头文件、PageGuard 和测试源码沿用框架版本；PageGuard 通过现有接口调用本模块。
依赖康凯完成的任务 1.1 `DiskManager` 和任务 1.2 `LRUReplacer`，依赖已随 `main` 合并提交 `5d74d35` 同步。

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

## 四项相关测试的复现

以下命令在 Ubuntu 的仓库根目录执行。先初始化子模块，再配置和编译四个测试目标：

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
需要重新编译这四个目标及其依赖时，可在上述构建命令中加入 `--clean-first`，无需删除构建目录。

| 测试目标 | 用例数 | 本次结果 |
| --- | ---: | --- |
| `lab1_disk_manager_test` | 2 | 全部通过 |
| `lab1_lru_replacer_test` | 3 | 全部通过 |
| `lab1_buffer_pool_manager_test` | 4 | 全部通过 |
| `lab1_page_guard_test` | 3 | 全部通过 |

2026-11-29 干净构建后，4 项 CTest、12 个内部用例全部通过，0 个跳过；CTest 总测试时间为 17.53 秒。
BPM 测试覆盖基础操作、1 万页读写、多文件随机读写和并发；PageGuard 测试覆盖引用释放、移动及脏标记传播。
耗时取决于机器和运行状态，17.53 秒仅记录本次实测值。

## 全量 Lab 1 验收

全量验收包含 8 个 CTest 目标，需要额外编译记录管理相关测试：

```bash
cmake --preset debug
cmake --build --preset debug -j 4 --target \
  lab1_disk_manager_test lab1_lru_replacer_test \
  lab1_buffer_pool_manager_test lab1_page_guard_test \
  lab1_record_manager_test lab1_record_types_test \
  lab1_record_layout_test lab1_rm_page_guard_test
ctest --preset lab1 --output-on-failure --timeout 300 -V
```

本次全量结果为 **7/8 项 CTest 通过**，总测试时间 12.57 秒；内部用例 20 个通过、1 个失败、0 个跳过。

| 测试目标 | 内部用例数 | 全量结果 |
| --- | ---: | --- |
| `lab1_disk_manager_test` | 2 | 通过 |
| `lab1_lru_replacer_test` | 3 | 通过 |
| `lab1_buffer_pool_manager_test` | 4 | 通过 |
| `lab1_page_guard_test` | 3 | 通过 |
| `lab1_record_manager_test` | 2 | `SimpleTest` 失败，`MultipleFilesTest` 通过 |
| `lab1_record_types_test` | 3 | 通过 |
| `lab1_record_layout_test` | 2 | 通过 |
| `lab1_rm_page_guard_test` | 2 | 通过，无跳过 |

记录模块当前仍有空实现：`get_record` 返回空指针，`insert_record` 返回无效 Rid，`RmScan` 构造和 `next` 为空，`is_end` 固定返回 false。
因此，`MultipleFilesTest` 的通过不能证明记录模块已完成。需由对应组员补齐记录操作和迭代器后重新验收。
本分支的验收范围为任务 1.1、1.2、1.3 及 PageGuard 的四项相关测试，均已通过；全组最终验收仍需达到 `8/8`。

## 交接与报告

按 `TEAM.md` 的顺序，康凯的磁盘管理和 LRU 先合入，随后联调并合入本模块，再由程可涵、温芷滢联调记录操作和迭代器。
最终由温芷滢执行全量 Lab 1 验收并统稿。联调需记录代码版本、构建命令、测试完整输出及退出码。

陈礼林在 Overleaf 中负责以下内容，编译器为 XeLaTeX：

- `sections/04_task1_3.tex`：模块设计、数据结构、核心代码及适当注释。
- `sections/07_testing.tex`：BPM 与 PageGuard 的实际测试流程、结果和截图。
- `sections/08_summary.tex`：缓冲池、页面替换、磁盘 I/O 与并发保护的理论联系及总结。

截图上传到 `images/`，只编辑共享章节中自己的对应部分。报告和截图与最终测试版本保持一致，报告文件不放入本代码仓库。
