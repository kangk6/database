# 《数据库系统实验》课程设计小组分工与协作说明

**课题名称**：Rucbase 实验配置与存储管理（Lab 1）  
**仓库权限**：**私有仓库（Private）**（遵守 RUCBase 官方规定，请勿公开包含实验答案的仓库）

---

## 一、小组成员与分工

> 严格满足课程要求：每名成员至少负责 1 个子任务的设计与实现，修改的源码文件互不重叠。

| 角色 | 姓名 | 负责子任务与代码文件 | 报告分值对应 | 专属开发分支 | 附加协作职责 |
| --- | --- | --- | --- | --- | --- |
| A | **康凯** | 任务 1.1 磁盘存储管理器（`src/storage/disk_manager.cpp`）<br>任务 1.2 缓冲池替换策略（`src/replacer/lru_replacer.cpp`） | 10 + 10 = 20 分 | `feat/kangkai-disk-lru` | 实验环境配置、Git 仓库维护与合并 |
| B | **陈礼林** | 任务 1.3 缓冲池管理器（`src/storage/buffer_pool_manager.cpp`） | 10 分（核心模块） | `feat/chenlilin-bpm` | 缓冲池并发锁与 `PageGuard` 联动调试 |
| C | **程可涵** | 任务 2.1 记录操作（`src/record/rm_file_handle.cpp`） | 5 分 | `feat/chengkehan-rm-file` | 页内 Bitmap 与空闲页链表维护 |
| D | **温芷滢** | 任务 2.2 记录迭代器（`src/record/rm_scan.cpp`） | 5 分 | `feat/wenzhiying-rm-scan` | 全组功能测试验收（10 分）、报告汇总排版 |

---

## 二、队友克隆与开发流程

### 1. 首次克隆（务必带 `--recursive`，否则缺少 GoogleTest）
```bash
git clone --recursive <本私有仓库地址>
cd <仓库目录>
```

### 2. 切换到自己的开发分支
```bash
# 康凯
git checkout feat/kangkai-disk-lru

# 陈礼林
git checkout feat/chenlilin-bpm

# 程可涵
git checkout feat/chengkehan-rm-file

# 温芷滢
git checkout feat/wenzhiying-rm-scan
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

## 三、联调与合并顺序

4 人可以**同时编写代码**（所有 `.h` 接口已固定），合并测试按以下顺序推进：

1. **阶段一**：康凯完成任务 1.1 & 1.2 并通过 `lab1_disk_manager_test`、`lab1_lru_replacer_test` → 合并进 `main`。
2. **阶段二**：陈礼林拉取 `main` 更新，联调通过 `lab1_buffer_pool_manager_test`、`lab1_page_guard_test` → 合并进 `main`。
3. **阶段三**：程可涵、温芷滢拉取 `main` 更新，共同联调通过 `lab1_record_manager_test` → 合并进 `main`。
4. **阶段四**：温芷滢运行全量 `ctest --preset lab1` 验证 8/8 全部通过，汇总各位同学的代码注释与截图，完成 `report/课程设计报告.md` 并导出提交。
