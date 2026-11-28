# 《数据库系统实验》课程设计小组分工与协作说明

**课题名称**：Rucbase 实验配置与存储管理（Lab 1）  
**代码仓库**：GitHub **私有仓库（Private）**（遵守 RUCBase 官方规定，请勿公开包含实验答案的仓库）  
**报告协作**：Overleaf（使用 `report/latex/` 下的模块化 LaTeX 模板，编译器选择 **XeLaTeX**）

---

## 一、小组成员与全流程分工（代码 + 报告）

> 严格满足课程要求：每名成员至少负责 1 个子任务的设计与实现，代码文件与报告核心文件均互不重叠。

| 角色 | 姓名 | 代码模块与源码文件 | 报告章节与对应 `.tex` 文件 | 专属 Git 分支 |
| --- | --- | --- | --- | --- |
| A | **康凯** | **任务 1.1** 磁盘存储管理器（`src/storage/disk_manager.cpp`）<br>**任务 1.2** 缓冲池替换策略（`src/replacer/lru_replacer.cpp`）<br>+ 环境配置、Git 仓库维护 | `01_env.tex`（开发环境与工具）<br>`03_task1_1_1_2.tex`（任务 1.1 & 1.2）<br>`07_testing.tex`（1.1 & 1.2 截图）<br>`08_summary.tex`（磁盘与 LRU 理论） | `feat/kangkai-disk-lru` |
| B | **陈礼林** | **任务 1.3** 缓冲池管理器（`src/storage/buffer_pool_manager.cpp`）<br>*(代码最核心、难度最高)* | `04_task1_3.tex`（任务 1.3）<br>`07_testing.tex`（1.3 & PageGuard 截图）<br>`08_summary.tex`（缓冲池与并发理论） | `feat/chenlilin-bpm` |
| C | **程可涵** | **任务 2.1** 记录操作（`src/record/rm_file_handle.cpp`） | `02_purpose.tex`（具体实验目的）<br>`05_task2_1.tex`（任务 2.1）<br>`07_testing.tex`（记录操作测试截图）<br>`08_summary.tex`（堆文件与记录组织理论） | `feat/chengkehan-rm-file` |
| D | **温芷滢** | **任务 2.2** 记录迭代器（`src/record/rm_scan.cpp`） | `06_task2_2.tex`（任务 2.2）<br>`07_testing.tex`（全量 `ctest` 验收总截图）<br>`08_summary.tex`（迭代器理论 + 统稿）<br>+ Overleaf 终版排版检查与导出 PDF | `feat/wenzhiying-rm-scan` |

---

## 二、Overleaf 报告协作说明

1. 将 `report/rucbase_lab1_overleaf.zip` 直接上传到 Overleaf（**New Project → Upload Project**）。
2. **重要**：点击 Overleaf 左上角 **Menu → Compiler**，务必改为 **XeLaTeX**（否则中文无法编译）。
3. 在 Overleaf 右上角点击 **Share**，邀请其余三位同学共同编辑。
4. 每位同学只需编辑自己对应的 `sections/*.tex` 文件，测试截图上传到 `images/` 目录后取消 `07_testing.tex` 中对应的 `\includegraphics` 注释即可。

---

## 三、代码克隆、编译与测试流程

### 1. 首次克隆（务必带 `--recursive`，否则缺少 GoogleTest）
```bash
git clone --recursive <本私有仓库地址>
cd <仓库目录>
```

### 2. 切换到自己的开发分支
```bash
git checkout feat/kangkai-disk-lru      # 康凯
git checkout feat/chenlilin-bpm         # 陈礼林
git checkout feat/chengkehan-rm-file    # 程可涵
git checkout feat/wenzhiying-rm-scan    # 温芷滢
```

### 3. 本地编译与测试（在 Ubuntu / WSL2 中执行）
```bash
cmake --preset debug
cmake --build --preset debug -j $(nproc)

# 单独运行自己模块的测试：
./build/debug/bin/lab1_disk_manager_test          # 康凯（任务 1.1）
./build/debug/bin/lab1_lru_replacer_test          # 康凯（任务 1.2）
./build/debug/bin/lab1_buffer_pool_manager_test   # 陈礼林（任务 1.3）
./build/debug/bin/lab1_page_guard_test            # 陈礼林（任务 1.3 联动）
./build/debug/bin/lab1_record_manager_test        # 程可涵 + 温芷滢（任务 2.1 + 2.2）

# 全量运行 Lab 1 测试（最终验收需 8/8 Passed）：
ctest --preset lab1
```

---

## 四、联调与合并顺序

4 人可以**同时编写代码**（所有 `.h` 接口已固定），合并测试按以下顺序推进：

1. **阶段一**：康凯完成任务 1.1 & 1.2 并通过 `lab1_disk_manager_test`、`lab1_lru_replacer_test` → 合并进 `main`。
2. **阶段二**：陈礼林拉取 `main` 更新，联调通过 `lab1_buffer_pool_manager_test`、`lab1_page_guard_test` → 合并进 `main`。
3. **阶段三**：程可涵、温芷滢拉取 `main` 更新，共同联调通过 `lab1_record_manager_test` → 合并进 `main`。
4. **阶段四**：温芷滢运行全量 `ctest --preset lab1` 验证 8/8 全部通过，所有人补齐各自 Overleaf 章节与截图，统稿导出 PDF 提交。
