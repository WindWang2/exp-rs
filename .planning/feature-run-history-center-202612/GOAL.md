# GOAL — 04 · 增加功能：运行历史中心 · 一键重跑与参数复用 · 副驾驶会话工作台（会话列表 / 分支 / 导出）

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/feature-run-history-center-202612` (worktree `../exp-rs-feature-run-history-center-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/processing/framework/run_record.{h,cpp}`（新，Qt-free 记录模型）、`src/processing/framework/run_record_store.{h,cpp}`（新，治理 DB 读写）、`src/processing/framework/tool_call_dispatcher.cpp`（仅终态处写运行记录的钩子）、`src/processing/framework/task_center.cpp`（仅终态通知钩子，≤ 30 行）；`src/app/dialogs/run_history_dialog.{h,cpp}`、`src/app/run_history/{model,delegate}.{h,cpp}`（新）、`src/app/main_window_docks.cpp`（注册）、`src/app/CMakeLists.txt`；`src/cli/cli_commands.cpp`（仅一个 `history` 分发分支）、`src/cli/history_commands.{h,cpp}`（新）；`src/agent/runtime/conversation_checkpoint_store.{h,cpp}`（仅新增：列出检查点、按检查点派生新会话、导出）、`src/agent/agent_copilot_dock_widget.{h,cpp}`（仅会话列表入口、分支与导出动作——与 05 的产物页签重叠，Phase 0 协调）、`src/agent/widgets/conversation_list_widget.{h,cpp}`（新）、`src/agent/CMakeLists.txt`；`tests/**`（对应测试与注册）；`resources/translations/*.ts`；`docs/ui-architecture.md`、`docs/cli/history.md`（新）、`docs/development/pi-product-agent/conversation-recovery.md`（仅分支与导出一节）；`.planning/feature-run-history-center-202612/`
> **Read-only:** `src/agent/mcp_server.cpp`（→ 05）；`src/agent/runtime/pi_process.cpp`、`pi/**`（→ 03/05）；`src/processing/framework/output_catalog.*`、`output_index`（只读调用）；`src/data/governance/workspace_service.*`（只读调用）；`src/app/main_window_project.cpp`（→ 02）；`src/core`、`src/gui`
> **Baseline captured:** 2026-12-20 · `origin/master` = `07758c42c`（2026-12-18）· open PRs 0 · open issues 0

## Mission

平台现在能很好地管理"产物"（一至三期：目录、导出、订阅、索引、归档、下载中心），但对"运行"本身没有跨会话的记忆。在 `origin/master` 上：`git grep -l -i -E 'TaskHistory|task_history|taskHistory|runHistory|RunHistory' -- src/app src/processing/framework` 为 0 文件。Task Center 的任务行只活在当前进程里，应用重启后用户找不到"上周那次分类用的是哪些参数"，也无法以相同参数再跑一次；产物面板能按运行分组，却不能从一条运行记录跳回它的参数与日志。副驾驶同理：对话有检查点与恢复，但没有会话列表，不能从某条消息分叉出新会话，也不能把对话导出留档（`exportConversation|transcriptExport|exportTranscript` 为 0 文件，`forkConversation|forkFrom|branchConversation|ForkCheckpoint` 为 0 文件）。

做完之后：每次执行（GUI、CLI、MCP、Pi 四个来源面）在终态写入一条运行记录（`sicnu.run-record/1`：execution id、算法 id、脱敏参数摘要、状态、起止时间、产物数、血缘父节点、来源面），保存在治理 DB；主窗口新增"运行历史"面板——搜索、按状态/算法/时间/来源面筛选、详情（参数、日志尾部、指标、产物链接跳转产物页签）、固定收藏；"一键重跑"以相同参数经 Task Center / Tool Call Dispatcher 重新提交（不新建执行路径），算法 schema 已变更时给出参数漂移提示；CLI `history list|show --json`；副驾驶新增会话列表、从选中消息分支（派生新检查点，不改写原会话）与对话导出（Markdown / JSON，脱敏）。全部双语、离屏可测。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 07758c42c..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 中 agent 支撑环与 Dock 相关发现；`review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.5 #50/#51（治理数据竞争、时间戳精度——运行记录的时间戳必须毫秒精度往返）；`docs/ui-architecture.md`、`src/app/design_tokens.h`、`docs/agents/goal-template.md`、`docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`（退出码表粘入 BASELINE.md）。
5. 接口盘点写入 BASELINE.md：`tool_call_dispatcher.h` 的终态完成回调与参数可见范围；`task_center.cpp` 的终态信号；`src/data/governance/workspace_service.h` 的建表与读写 API；`src/processing/framework/output_catalog.h` 的按 execution 查询（用于产物数与链接）；`conversation_checkpoint_store.h` 的列出/加载/保存接口与检查点标识；`agent_copilot_dock_widget.h` 的页签结构与消息模型；`metrics`（`agent.run.metrics`）读取接口。
6. 落盘 `.planning/feature-run-history-center-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/feature-run-history-center-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对终态钩子位置、治理 DB 接口与检查点接口；输出与开放 PR / 05 的重叠）；#2 = Phase 6 对抗审查（终态钩子对执行路径的性能与异常安全、参数摘要的脱敏、治理 DB 写入线程、重跑是否绕过审批、分支是否改写原检查点、导出内容的注入与脱敏）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `docs/ui-architecture.md` + ADR 0211 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/feature-run-history-center-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；CLI 子进程测试沿用 `tests/cli_outputs.py` 范式（`tests/cli_history.py`）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 记录模型、终态钩子、重跑、分支、导出先写测试 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 运行记录作为 Qt-free 深 seam；面板、CLI、副驾驶只做薄适配 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 05 在 Dock 文件的重叠） | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：运行记录 schema `sicnu.run-record/1`（executionId、algorithmId、paramSummary（键名 + 类型 + 脱敏后的值，路径类值只保留文件名）、status、startedAtMs、finishedAtMs、outputCount、parentExecutionIds[]、surface ∈ {gui, cli, mcp, pi}、pinnedAtMs）；时间戳以 epoch 毫秒存储、JSON 以 double 写入并读回 qint64；导出格式 `sicnu.conversation-export/1`（Markdown 与 JSON 同源）。
2. **失败项处置**：终态处写记录失败 → 记一条 warning 到通知中心，不影响任务终态；治理 DB 不可用 → 记录写入内存并标 `volatile`；重跑时算法 schema 已变 → 弹出差异列表，由用户确认后再提交；分支所选消息之前的检查点已失效 → 拒绝并提示从最近有效检查点分支。
3. **命名/编号**：类 `RunRecord` / `RunRecordStore` / `RunHistoryModel` / `RunHistoryDialog` / `ConversationListWidget`；dock objectName `RunHistoryDock`；CLI 命令 `history list|show`（实现文件 `src/cli/history_commands.{h,cpp}`）；CTest 名 `test_run_record`、`test_run_record_store`、`test_run_history_dialog`、`test_run_rerun`、`cli_history`、`test_conversation_list`、`test_conversation_fork_export`；行为决策记录 `docs/adr/0213-run-history-record.md`（Phase 0 以 `ls docs/adr` 复核，撞号顺延）；设计令牌只用 `SicnuUi::Tokens`。
4. **资源与超时**：运行记录上限 10,000 条（滚动丢弃最旧且未固定的记录）；列表查询 ≤ 200 ms（10,000 条）；日志尾部 ≤ 200 行；重跑提交沿用 Task Center 默认超时；对话导出单次 ≤ 5 s。
5. **对外动作**：重跑沿用既有审批门（需要审批的算法照常审批），不绕过；导出文件只写到用户显式选择的路径；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 无跨会话运行历史 | `git grep -l -i -E 'TaskHistory\|task_history\|taskHistory\|runHistory\|RunHistory' origin/master -- src/app src/processing/framework` → 0 文件 |
| 产物按运行可查（可作链接来源） | `.planning/outputs-management-phase2-202612/PR_BODY.md`：`sicnu.output-index/1`（executionId → assetIds[]）；`OutputsTab` → `git grep -l -F OutputsTab origin/master -- src` → 多文件 |
| 副驾驶无对话导出 / 分支 | `git grep -l -i -E 'exportConversation\|transcriptExport\|exportTranscript' origin/master -- src/agent` → 0；`forkConversation\|forkFrom\|branchConversation\|ForkCheckpoint` → 0 |
| 检查点存储已有恢复与版本准入 | `.planning/pi-sdk-1-7-integration/PR_BODY.md`（history-only 迁移）；`src/agent/runtime/conversation_checkpoint_store.{h,cpp}` |
| 执行身份与提交路径 | `CONTEXT.md` "Execution Id"（`task-<taskId>`，唯一可持久化的身份）与 "Tool Call Dispatcher"（`dispatchAndAwait`、OutputCommitter） |
| 治理 DB 的时间戳精度先例 | `review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.5 #51（toInt 归零） |
| CLI 错误契约 | `docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md` |
| UI 契约与令牌 | `docs/ui-architecture.md`；`src/app/design_tokens.h`（`test_theme_selector_parity`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 运行记录模型与钩子 | `RunRecord`（Qt-free）、`RunRecordStore`（治理 DB、上限、索引）；四个来源面的终态钩子；`test_run_record`、`test_run_record_store` |
| B | 运行历史面板 | `RunHistoryDialog`（搜索、筛选、详情、固定）；产物链接跳转产物页签；`RunHistoryDock` 注册；`test_run_history_dialog` |
| C | 一键重跑与 CLI | 参数复用 + schema 漂移提示 + 经 Task Center 重新提交；CLI `history list\|show --json`；`test_run_rerun`、`cli_history` |
| D | 副驾驶会话工作台 | `ConversationListWidget`（会话列表、恢复入口）；从消息分支（派生新检查点）；对话导出（Markdown / JSON，脱敏）；`test_conversation_list`、`test_conversation_fork_export` |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 终态钩子与接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 70 |
| 2 | 工作包 B | 70 |
| 3 | 工作包 C | 64 |
| 4 | 工作包 D | 64 |
| 5 | 测试 + 文档（`docs/ui-architecture.md`、`docs/cli/history.md`、ADR、CHANGELOG）+ 认证 | 30 |
| 6 | 交叉复核（3 只读子代理） | 18 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 10 |

## Required planning files

`.planning/feature-run-history-center-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含钩子位置表、接口盘点表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`QT_QPA_PLATFORM=offscreen ctest -R 'test_run_record|test_run_record_store' -j1` → 100% passed（四个来源面各写入一条、脱敏、毫秒精度往返、上限滚动）。
2. B：`ctest -R test_run_history_dialog -j1` → 100% passed（搜索、四种筛选、详情、固定、产物链接）；`rg -n 'RunHistoryDock' src/app/main_window_docks.cpp` → ≥ 1。
3. C：`ctest -R 'test_run_rerun|cli_history' -j1` → 100% passed（相同参数重新提交、schema 漂移提示、`--json` 输出、缺参退出码 = ADR 0211 用法错误码）；`git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` ≤ 15。
4. D：`ctest -R 'test_conversation_list|test_conversation_fork_export' -j1` → 100% passed（列表、分支不改写原检查点、导出两种格式且不含凭据与本机绝对路径）。
5. 既有执行路径回归不受影响 → `ctest -R 'test_tool_call_dispatcher|test_output_committer|test_agent_copilot_ui' -j1` → 100% passed。
6. 双语与令牌 → `python scripts/check_translation_freshness.py --repo-root .` → PASS；`ctest -R test_theme_selector_parity -j1` → 100% passed。
7. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/feature-run-history-center-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/feature-run-history-center-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-feature-run-history-center-202612 -b zcode/feature-run-history-center-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/feature-run-history-center-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/feature-run-history-center-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/feature-run-history-center-202612 --title "feat: 运行历史中心（跨会话运行记录、面板、一键重跑、CLI history）与副驾驶会话工作台" --body-file .planning/feature-run-history-center-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
