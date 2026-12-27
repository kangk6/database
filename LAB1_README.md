# Rucbase 实验配置与存储管理

## 一、项目简介

本项目为《数据库系统实验》课程设计“Rucbase 实验配置与存储管理”的实现仓库，基于中国人民大学开源教学型关系数据库管理系统 [RUCBase（ruc-deke/rucbase-lab）](https://github.com/ruc-deke/rucbase-lab) 框架完成 **Lab 1：存储管理** 全部实验任务。

实验范围覆盖 Rucbase 存储引擎的核心底层模块，包括磁盘存储管理、LRU 页面替换策略、缓冲池管理、定长记录文件操作与记录顺序扫描迭代器。

## 二、开发与测试环境

主要集成与验证环境如下（各成员亦可使用其他兼容 Linux 环境开展开发，遵循官方 GCC 11+ 或 Clang 14+、CMake 3.22+、C++20 要求）：

- 操作系统：Windows 11 + WSL 2（Ubuntu 24.04.4 LTS）
- 编译器：GCC 13.3.0（C++20 标准）
- 构建工具：CMake 3.28.3（使用仓库自带 `CMakePresets.json` 的 `debug` 预设）
- 词法/语法工具：Flex 2.6.4、Bison 3.8.2
- 测试框架：GoogleTest / CTest

## 三、任务分工与完成情况

| 子任务 | 模块名称 | 源码路径 | 负责人 | 完成情况 |
| --- | --- | --- | --- | --- |
| 任务 1.1 | 磁盘存储管理器（`DiskManager`） | `src/storage/disk_manager.cpp` | 康凯 | 已完成 |
| 任务 1.2 | 缓冲池替换策略（`LRUReplacer`） | `src/replacer/lru_replacer.cpp` | 康凯 | 已完成 |
| 任务 1.3 | 缓冲池管理器（`BufferPoolManager`） | `src/storage/buffer_pool_manager.cpp` | 陈礼林 | 已完成 |
| 任务 2.1 | 记录操作（`RmFileHandle`） | `src/record/rm_file_handle.cpp` | 程可涵 | 已完成 |
| 任务 2.2 | 记录迭代器（`RmScan`） | `src/record/rm_scan.cpp` | 温芷滢 | 已完成 |

此外，康凯负责实验环境配置与 Git 协作维护，温芷滢负责全组功能测试联调与课程设计报告汇总。

## 四、主要实现内容

- **`DiskManager`**：封装 Linux POSIX 文件系统调用，实现按 `PAGE_SIZE` 偏移定位的页面读写、自增页号分配及文件创建、打开、关闭与删除操作；通过双向哈希表维护已打开文件，并在字符串查找未命中时结合 `stat` 与 `fstat` 比对 `(st_dev, st_ino)` 识别路径别名，避免重复打开或误删未关闭文件。
- **`LRUReplacer`**：采用双向链表 `LRUlist_` 与哈希表 `LRUhash_` 组合结构维护可淘汰候选缓冲帧，队首存放最近解除固定的帧、队尾存放最早解除固定的帧，并通过 `std::scoped_lock` 保护多线程并发操作。
- **`BufferPoolManager`**：基于页表 `page_table_`、空闲帧链表 `free_list_` 与 `LRUReplacer` 管理内存缓冲帧的获取、新建、解除固定、单页/整文件刷盘与页面回收；通过引用计数控制淘汰资格、采用逻辑或合并脏标记，并在淘汰或删除脏页前写回磁盘，使用 `std::scoped_lock` 保护共享状态。
- **`RmFileHandle`**：在缓冲池之上管理表文件中的定长记录，实现数据页句柄获取/创建、记录读取（返回独立副本）、插入、删除与原地更新；同步维护页内位图、记录计数与未满空闲页链表，并在正常及异常路径中成对解除页面固定。
- **`RmScan`**：实现表的顺序记录扫描迭代器，从首个数据页起借助 `Bitmap::next_bit` 逐页定位有效记录槽位，使用 `RmPageGuard` 自动管理页面固定引用的释放，并在遍历结束后稳定进入结束状态。

## 五、编译与运行

以下命令在 Linux 或 WSL 环境的项目根目录执行：

```bash
git submodule update --init --recursive
cmake --preset debug
cmake --build --preset debug -j 4
```

**GoogleTest 依赖说明**（参见根目录 `CMakeLists.txt`）：

- 配置阶段优先使用本地子模块目录 `deps/googletest`；对于通过 `git clone` 获取且尚未拉取子模块的仓库，请先执行 `git submodule update --init --recursive`。
- 对于直接解压得到的源码提交包，若目录中已包含 `deps/googletest` 的完整源码，则无需执行 Git 子模块初始化命令，直接运行 `cmake --preset debug` 即可。
- 若本地缺少 `deps/googletest`，CMake 会依次尝试查找系统已安装的 `GTest` 包；在未找到且 `RUCBASE_FETCH_DEPENDENCIES=ON`（默认开启）时，将通过 `FetchContent` 自动下载 GoogleTest。

## 六、功能测试与验收结果

在项目根目录执行 Lab 1 全量测试验收命令：

```bash
ctest --preset lab1 --output-on-failure
```

根据项目已完成的集成验收记录（对应 `build/debug/Testing/Temporary/LastTest.log`），官方 Lab 1 全部测试结果如下：

| 测试程序 | 用例数 | 结果 |
| --- | ---: | --- |
| `lab1_disk_manager_test` | 2 | 通过 |
| `lab1_lru_replacer_test` | 3 | 通过 |
| `lab1_buffer_pool_manager_test` | 4 | 通过 |
| `lab1_page_guard_test` | 3 | 通过 |
| `lab1_record_manager_test` | 2 | 通过 |
| `lab1_record_types_test` | 3 | 通过 |
| `lab1_record_layout_test` | 2 | 通过 |
| `lab1_rm_page_guard_test` | 2 | 通过 |

最终验收结论：

- 8 个 CTest 测试程序全部通过；
- 21 个 GoogleTest 测试用例全部通过；
- 测试通过率 100%。

## 七、补充说明

- 本次课程设计的实现范围为 Lab 1（存储管理），其余实验模块（Lab 2 索引管理、Lab 3 查询执行、Lab 4 并发控制及恢复相关扩展接口）沿用 RUCBase 官方框架，其未实现接口不属于本课程设计范围。
- 课程设计报告由独立 Overleaf LaTeX 工程维护，未纳入本代码仓库。
- 本仓库保留 RUCBase 官方项目的版权声明与 MulanPSL-2.0 许可证标识。
