# 《数据库系统实验》课程设计小组分工与协作说明

- **课题名称**：Rucbase 实验配置与存储管理（Lab 1）
- **代码仓库**：GitHub 团队协作仓库（全部模块已合并至 `main` 分支）
- **报告协作**：独立 Overleaf LaTeX 工程（XeLaTeX 编译，本代码仓库不存放报告文件）
- **最终实验说明与验收结果**：详见根目录 [LAB1_README.md](LAB1_README.md)

---

## 一、小组成员与分工

每名成员均独立负责至少一个子任务的设计与实现，各成员负责修改的源码文件互不重叠。

| 角色 | 姓名 | 代码模块与源码文件 | 报告对应章节 | 历史开发分支 |
| --- | --- | --- | --- | --- |
| A | 康凯 | 任务 1.1 磁盘存储管理器（`src/storage/disk_manager.cpp`）<br>任务 1.2 缓冲池替换策略（`src/replacer/lru_replacer.cpp`）<br>实验环境配置与 Git 仓库维护 | `01_env.tex`、`03_task1_1_1_2.tex`、`07_testing.tex`（1.1 与 1.2）、`08_summary.tex`（磁盘与 LRU 部分） | `feat/kangkai-disk-lru` |
| B | 陈礼林 | 任务 1.3 缓冲池管理器（`src/storage/buffer_pool_manager.cpp`） | `04_task1_3.tex`、`07_testing.tex`（1.3 与 PageGuard）、`08_summary.tex`（缓冲池与并发控制部分） | `chenlilin-bpm`（原规划分支名为 `feat/chenlilin-bpm`） |
| C | 程可涵 | 任务 2.1 记录操作（`src/record/rm_file_handle.cpp`） | `02_purpose.tex`、`05_task2_1.tex`、`07_testing.tex`（任务二部分）、`08_summary.tex`（堆文件与定长记录部分） | `feat/chengkehan-rm-file` |
| D | 温芷滢 | 任务 2.2 记录迭代器（`src/record/rm_scan.cpp`） | `06_task2_2.tex`、`07_testing.tex`（任务二与全量验收）、`08_summary.tex`（迭代器部分及全篇统稿） | `feat/wenzhiying-rm-scan` |

---

## 二、协作开发与逐层集成过程

项目严格按照模块依赖层次完成并行编码与逐层联调合并：

1. **阶段一（底层存储与替换策略）**：康凯完成任务 1.1 与任务 1.2 并通过 `lab1_disk_manager_test` 和 `lab1_lru_replacer_test` 后合入 `main`。
2. **阶段二（缓冲池管理）**：陈礼林在 `chenlilin-bpm` 分支同步最新 `main`，完成任务 1.3 并通过 `lab1_buffer_pool_manager_test` 和 `lab1_page_guard_test` 后合入 `main`（阶段性联调记录见 [bpm_readme.md](bpm_readme.md)）。
3. **阶段三（记录管理与迭代器）**：程可涵先完成任务 2.1 并合入 `main`，温芷滢随后同步 `main` 完成任务 2.2 并通过 Pull Request 合入 `main`，联合通过 `lab1_record_manager_test`。
4. **阶段四（全量验收与收尾修复）**：完成 Lab 1 全部 8 个 CTest 测试程序（21 个 GoogleTest 用例）100% 验收通过；随后复核并修复了 `DiskManager` 在路径别名场景下的已打开文件识别问题，并同步完成 Overleaf 课程设计报告整合。

---

## 三、常用构建与测试命令

在 Linux 或 WSL 环境的仓库根目录执行以下命令即可构建并复现 Lab 1 测试（完整环境与依赖说明参见 [LAB1_README.md](LAB1_README.md)）：

```bash
cmake --preset debug
cmake --build --preset debug -j 4
ctest --preset lab1 --output-on-failure
```
