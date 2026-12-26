# EVIDENCE — master-residual-deep-water-202612

> 原则：每条能力断言对应本地命令 + 退出码，或显式标 `not-executed`。全程未执行 `gh run` / `gh pr checks` / 未读取 `statusCheckRollup` 或任何 CI 状态；全程未运行 `scripts/dev/run_fast_suite.py`。

## ENV

- Host: Linux 6.18.68-1-cachyos-lts x64, 16 cores。shell zsh。
- gh auth：`gh auth status` → Logged in (WindWang2, keyring)。GitHub API 偶发 TLS handshake timeout / unexpected EOF（GOAL 已预告），同一命令重试后成功——重试计数逐条随命令记录。

## Phase 0 命令流水（含退出码）

| # | 命令 | 结果 |
| --- | --- | --- |
| 1 | `git fetch origin --prune && git rev-parse origin/master` | exit 0；`8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e`（与 GOAL 基线一致）；`git log --oneline 8e5b6a368..origin/master` → 空 |
| 2 | `gh auth status` | exit 0（WindWang2） |
| 3 | `gh pr list --state open --limit 50 --json …` | 首呼失败（`net/http: TLS handshake timeout`），重试 1 次成功；**open PRs = 2**（#2882 29 文件、#2883 57 文件） |
| 4 | `gh pr view 2882/2883 --json number,title,body,updatedAt,author,headRefOid,createdAt` | 2882：Devin 生成，head `ac436ba469`，created 11:30Z，updated 15:00Z；2883：head `03d14188ea`，created 14:50Z，updated 14:50Z（2882 元数据首呼 `unexpected EOF`，重试成功） |
| 5 | `gh pr diff 2882`（59,249 B）/ `gh pr diff 2883`（445,293 B） | exit 0；逐文件切片固化于 `/tmp/goal02/d2882/`、`/tmp/goal02/d2883/`；TRIAGE.md 自 2882 diff 提取（9,766 B，184 行） |
| 6 | `gh issue view 2865 --comments` | exit 0；benchmark 词表争议原文、"matched 2≠1 / predictions_with_unknown_predicted_label 0≠1" 已录 BASELINE.md |
| 7 | worktree：`git worktree add ../exp-rs-master-residual-deep-water-202612 -b zcode/master-residual-deep-water-202612 origin/master` | exit 0；HEAD = 8e5b6a3688 |
| 8 | `cmake --preset linux-dev`（worktree） | **exit 0**（CONFIGURE_EXIT=0，日志 `/tmp/goal02/configure.log`） |
| 9 | `cmake --build --preset linux-dev -j 2 --target <9 个测试目标>` | **exit 0**（BUILD_EXIT=0；后台 23:22→00:1x；60 s RSS/负载采样 `/tmp/goal02/rss.log`，峰值 load ≈6/16 cores ≪1.5×，未触发降速） |
| 10 | Rule-12 词法移植（与 gate 同语义 Python 复刻） | 3 offender（QJsonValue×3）——后被 gate 二进制输出**逐字证实**（repro-R1.log） |
| 11 | 定向复现 ×8（`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<family>' -j1`） | R1 12 例 3 红 / R2 19 例 2 红 / R3a 11/11 绿 / R3b 2 例 1 红 / R4 1 红 / R5 1 红 / R6 8 例 1 红 / R7 3 例 1 红 / R8 1 红；**8/8 项全部复现，无核销候选**；断言原文逐项入 BASELINE.md「定向复现」表；日志 `/tmp/goal02/repro-*.log` |
| 12 | `ctest --preset linux-dev -N` 注册机制勘误 | `sicnu_add_test` 的 TEST_PREFIX 为空 → 按目标名过滤 0 匹配，须按裸 Catch2 用例名过滤（记入 BASELINE，供接手者修正 gate 2 正则口径） |

## 定向复现（Phase 0 第 6 步）

**已完成**（2026-12-27 00:1x–00:3x）：8 项全部在本机复现为真失败，无核销候选；逐项命令、退出码、失败断言原文见 BASELINE.md「定向复现」表与 `/tmp/goal02/repro-*.log`。R1 的三条 gate 失败清单与主代理的独立词法移植、对抗审查的全仓普查三方一致。

## 构建期资源纪律

- `-j 2` 显式指定；未用 `-j$(nproc)`。
- 采样显示峰值 load 4.15 / 16 cores（≈0.26×，远低于 1.5× 触发线）；RSS 峰值未见异常（采样器记录 TOP4 进程，编译进程未进 TOP4）。
- 宿主并行活动披露：另一 track 的 configure（`exp-rs-local-gate-green-202612`）同期运行（单核、短时）。

## OUT_OF_SCOPE

- （登记不处理）`exp-rs-local-gate-green-202612` worktree 活动的 configure 进程：属 01 track 本地工作，不影响本 track 判定。
- （登记不处理）#2883 PR 正文自述的 7 条终跑残余失败与其"表 2 移交"口径——归 #2883 与 04 track 的所有权，本 track 仅在覆盖度归因中引用其 hunk。

## 收尾报告（tripwire 路径）

见 BASELINE.md「覆盖度矩阵」与 DECISIONS.md D-003/D-004/D-005。要点：

1. **触发**：执行时点 open PRs = 2（#2882 已扩到 29 文件；GOAL 断言"无 PR"的 #2883 已建出 57 文件 PR）。两 PR 合计实质处置 8 项中 7 项 + R1 的 2/3 子项 ≈ **96% ≥ 50%**。
2. **GOAL 明文路径**：Phase 0 第 3 步 tripwire → "停止，写收尾报告，不建 PR"。
3. **已做**：基线情报、覆盖度归因、源码级抽检（R3/R4/ADR 台账）、R1 三子项三方一致复核、**8 项定向复现全量完成（8/8 复现，无核销候选）**；规划全套 + 台账落盘于本地分支。standards/对抗两审查的全部发现已整改（REVIEW_LOG.md）。
4. **未做（且为何）**：R2–R8 修复与 R9 台账的"本 track 修复"版本（所有权已被两 PR 实质覆盖；重复实现必然三方冲突）；push 与 PR（tripwire 路径无此授权）。
5. **移交清单**：见 BASELINE.md「移交清单」——R1-TU-includes 归因 + #2882/#2883 五处语义对立 + 合并序建议。

## 存在性断言（goal-template 节，收尾 commit 前执行）

- 断言 1（`.agents/skills/**/SKILL.md` 路径）：**通过**（无 MISSING 行）。
- 断言 2（`docs/agents/*.md`、`review/**`、`.planning/**/…md` 路径）：唯一缺失 `.planning/master-test-burndown-202612/TRIAGE.md` —— 该文件随开放 PR #2882 分发、尚未在 master 存在；GOAL 原文即引用它，本 track 已把其全文（`gh pr diff 2882` 提取）固化进 BASELINE.md，缺失属合并序事实，非本 track 缺陷。
- `scripts/local-gate.sh --fast`：**not-executed** —— 属 PR runbook 第 5 步（pre-PR 卫生检查）；tripwire 停止路径不建 PR，故该步随 runbook 3–9 一并豁免（D-004）。

## runbook 执行状态（tripwire 路径）

| 步 | 状态 |
| --- | --- |
| 1 worktree+branch | ✅（EVIDENCE #7） |
| 2 .gitignore 白名单 + check-ignore | ✅（plain exit 1；`-v` 打印否定模式属新版 git 行为，已注释） |
| 3 增量 commit | ⚠️ 改形：本 track 单笔收尾 commit（无逐项实现 commit——无实现） |
| 4 本地验证 | ✅（构建 -j2 + 定向 ctest ×9，见上表） |
| 5 存在性断言 + local-gate | 断言 ✅（上文）；local-gate not-executed（无 PR 路径） |
| 6 push | **不执行**（tripwire："不建 PR"；push 仅在 runbook 第 6 步授权） |
| 7 PR | **不执行**（同上） |
| 8/9 | 不适用 |
