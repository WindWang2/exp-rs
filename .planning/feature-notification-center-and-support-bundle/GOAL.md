# GOAL — 02 · 增加功能：通知中心 · 一键诊断包（Dock + CLI `doctor bundle`）· 只读告警工具

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/feature-notification-center-and-support-bundle` (worktree `../exp-rs-feature-notification-center-and-support-bundle`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/app/notification_center.{h,cpp}`（新，Qt-free 核心 `notification_store.*` + Qt 面板）、`src/app/dialogs/notification_center_dialog.{h,cpp}`（新）、`src/app/main_window_docks.cpp`、`src/app/main_window_misc.cpp`（菜单/状态栏入口）、`src/app/CMakeLists.txt`、`src/app/diagnostics_bundle.{h,cpp}`（新，组装与脱敏）、`src/cli/cli_commands.cpp`（仅一个 `doctor bundle` 分发分支）、`src/cli/data_doctor_commands.{h,cpp}`（`doctor bundle --out`）、`src/agent/spatial_tools/notifications_tool.cpp`（新，只读工具 `spatial:notifications`）、`src/agent/spatial_tools/CMakeLists.txt`、`src/agent/harness/tool_taxonomy.cpp`（新增条目）、`src/agent/runtime/agent_tool_host.cpp`（仅该工具的只读准入）、`src/app/dialogs/runtime_observability_dialog.cpp`（仅把告警写入通知中心的调用）、`src/app/dialogs/data_doctor_dialog.cpp`（同上）、`src/processing/framework/output_retention.cpp`（仅 dry-run 结果通知钩子）；`tests/**`（对应测试与注册）；`resources/translations/*.ts`；`docs/ui-architecture.md`、`docs/cli/doctor-bundle.md`（新）、`.planning/feature-notification-center-and-support-bundle/`
> **Read-only:** `src/agent/mcp_server.cpp`（→ 05）；`pi/**`（→ 03/05；`spatial:` 前缀已在默认桥接表内，无需改桥接）；`src/agent/agent_copilot_dock_widget.*`（→ 05）；`src/processing/framework/output_export.*`（只调用）；`src/core`、`src/gui`
> **Baseline captured:** 2026-12-16 · `origin/master` = `239ce0303` · open PRs 0 · 30 open issues

## Mission

平台现在有多个"会告警但无处安放"的来源：运行时可观测面板的阈值告警（二期 #2267：GPU 会话池 ≥ 90%、fault registry 60 s 内新增 ≥ 5 条 → 状态栏通知，键 `preferences/observability/*`）、Data Doctor 批量体检的发现（#2267）、保留策略 dry-run 的清理计划（#2255）、Task Center 的失败终态。它们各自以状态栏瞬时提示或对话框出现，关掉即消失：`rg -l -i 'notification(center|history)|NotificationCenter' src/app src/agent` 为 0——没有通知历史、没有确认状态、没有跨来源汇总。出问题时用户也没法把"这台机器上发生了什么"打包给支持人员：`rg -l -i 'diagnostic.*(bundle|zip)|support.?bundle' src/app src/agent src/cli src/geospatial` 至多 1 个文件命中（Phase 0 核实是否已成面）。

做完之后：主窗口新增"通知中心"停靠面板——按时间列出全部来源的告警（来源 · 级别 · 标题 · 详情 · 时间），支持按来源/级别筛选、单条与批量确认、清空已确认，历史持久化到治理 DB（schema `sicnu.notification/1`，≤ 1,000 条滚动）；可观测阈值、Data Doctor 批量体检、保留策略 dry-run、Task Center 失败四类来源接入；一键诊断包：Dock 按钮与 CLI `doctor bundle --out <zip>` 生成 `sicnu-support-bundle-<时间>.zip`（env-doctor 输出、Data Doctor 摘要、Pi/Python/Node 三份 receipt、最近 N 条 `agent.run.metrics`（固定字段）、fault registry 快照、日志尾部经脱敏、构建身份与 manifest sha256），脱敏用金丝雀密钥测试锁定；新增只读工具 `spatial:notifications`（列告警历史，供 agent 诊断时读取）。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 239ce0303..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 中 UI 轨迹关于状态栏/对话框/线程的发现（避免复刻同类缺陷）；`docs/ui-architecture.md`、`src/app/design_tokens.h`、`docs/agents/goal-template.md`、`docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`（退出码表粘入 BASELINE.md）。
5. 一期/二期资产：`.planning/feature-platform-capabilities-phase2-202612/PR_BODY.md`（阈值告警与导出的现状）、`.planning/outputs-management-download/PR_BODY.md`（保留策略 dry-run 的形态）、`src/agent/runtime/conversation_metrics.h`（metrics 固定字段）、`src/geospatial/doctor/env_doctor.h`、`src/data/governance/workspace_service.h`（治理 DB 写入 API）。
6. 落盘 `.planning/feature-notification-center-and-support-bundle/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/feature-notification-center-and-support-bundle/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对四类告警来源的现有接口与诊断包已有程度；输出与开放 PR 的重叠）；#2 = Phase 7 对抗审查（脱敏完整性：密钥/令牌/用户名/endpoint/模型文本是否可能进入诊断包；通知风暴与上限；治理 DB 写入线程；只读工具是否可能泄漏敏感详情）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `docs/ui-architecture.md` + ADR 0211 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/feature-notification-center-and-support-bundle/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；CLI 子进程测试沿用 `tests/cli_outputs.py` 范式（`tests/cli_doctor_bundle.py`）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 通知存储、脱敏、诊断包先写测试（含金丝雀密钥） | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 通知存储与诊断包组装作为 Qt-free 核心；面板/CLI 只做薄适配 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：通知 schema `sicnu.notification/1`（id、source、severity、title、detail、createdAtMs、acknowledgedAtMs）；诊断包 manifest schema `sicnu.support-bundle/1`（files[]: name, bytes, sha256；generatedAtMs；build: git sha + 版本 + 平台；redaction: 规则名列表）。
2. **失败项处置**：某来源无法接入（接口缺失）→ 该来源记 OUT_OF_SCOPE 并在面板显示"来源不可用"；诊断包中某项收集失败 → manifest 记 `missing[]`，整体仍生成（退出码 = ADR 0211 的"部分成功"码）；脱敏规则命中不确定 → 一律脱掉。
3. **命名/编号**：类 `NotificationCenterDialog` / `NotificationStore` / `DiagnosticsBundle`；dock objectName `NotificationCenterDock`；工具 id `spatial:notifications`；CTest 名 `test_notification_store`、`test_notification_center_dialog`、`test_diagnostics_bundle_redaction`、`cli_doctor_bundle`、`test_spatial_notifications_tool`；设计令牌只用 `SicnuUi::Tokens`。
4. **资源与超时**：通知写入合并窗口 250 ms；历史上限 1,000 条（滚动丢弃最旧已确认）；诊断包 ≤ 50 MiB、收集 ≤ 60 s、日志尾部 ≤ 2,000 行/文件；缩略与导出无关。
5. **对外动作**：诊断包只写到用户在对话框/CLI 参数中显式给出的路径，不上传；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；`mcp_server.cpp` 与 Dock 副驾驶文件交 05。
7. **依赖新增**：不新增第三方依赖；zip 复用 `output_export`。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 告警来源已存在但无通知中心 | `rg -l -i 'notification(center\|history)\|NotificationCenter' src/app src/agent` → 0 文件；二期 #2267 交付"阈值告警 → 状态栏通知"（`.planning/feature-platform-capabilities-phase2-202612/PR_BODY.md` WP C） |
| Data Doctor 批量体检可产出多级发现 | 同 PR_BODY WP A：`runBatchConcurrent`、`sicnu.doctor-report/1`、修复审计 |
| 保留策略 dry-run 有清理计划 | `.planning/outputs-management-download/PR_BODY.md`（`output_retention` dry-run 计划） |
| 诊断包未成面 | `rg -l -i 'diagnostic.*(bundle\|zip)\|support.?bundle' src/app src/agent src/cli src/geospatial` → ≤ 1 文件（Phase 0 核实） |
| env-doctor 与 data-doctor CLI 已存在 | `src/cli/cli_commands.cpp`（`env-doctor`；#2267 新增 `data-doctor run/report`，ADR 0211 退出码） |
| metrics 字段无敏感信息 | `docs/development/pi-product-agent/implementation-ledger.md` P4 段："统计只含固定状态和数值，不含 profile、endpoint、模型文本、工具内容或凭据" |
| 三份 receipt 可读 | 台账：Pi receipt `sicnu.pi-receipt/1`；Python/Node stage receipt（`build-logs/<stage>/share/sicnu-geo-rs/*.json`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 通知中心 | `NotificationStore`（治理 DB、schema、上限、合并窗口）；`NotificationCenterDialog`（列表/筛选/确认/清空）；四类来源接入；双语；`test_notification_store`、`test_notification_center_dialog` |
| B | 一键诊断包 | `DiagnosticsBundle`（收集 env-doctor / Data Doctor 摘要 / receipts / metrics / fault registry / 日志尾部 / 构建身份；脱敏；manifest）；Dock 按钮；CLI `doctor bundle --out`；`test_diagnostics_bundle_redaction`（金丝雀密钥/路径/用户名）、`cli_doctor_bundle` |
| C | 只读告警工具 | `spatial:notifications`（列历史、按来源/级别过滤）；taxonomy 与宿主只读准入；`test_spatial_notifications_tool` |
| D | 文档 | `docs/ui-architecture.md`（通知中心条目）、`docs/cli/doctor-bundle.md`（内容、脱敏规则、退出码）；CHANGELOG |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 四类来源接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A：存储与面板 | 70 |
| 2 | 工作包 A 续：四类来源接入 | 64 |
| 3 | 工作包 B：诊断包组装与脱敏 | 60 |
| 4 | 工作包 B 续：Dock 按钮与 CLI | 54 |
| 5 | 工作包 C + D | 50 |
| 6 | 测试 + 认证 | 16 |
| 7 | 交叉复核（3 只读子代理） | 12 |
| 8 | 复核发现修复 | 6 |
| 9 | Rebase + docs 同步 + PR | 6 |

## Required planning files

`.planning/feature-notification-center-and-support-bundle/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含来源接口表、脱敏规则表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 通知中心注册 → `rg -n 'NotificationCenterDock' src/app/main_window_docks.cpp` → ≥ 1；`ctest -R 'test_notification_store|test_notification_center_dialog' -j1` → 100% passed（四类来源各一条、上限滚动、确认/清空）。
2. 诊断包脱敏 → `ctest -R test_diagnostics_bundle_redaction -j1` → 100% passed（金丝雀密钥、令牌、用户目录、endpoint 均不出现在 zip 任一成员中）；`ctest -R cli_doctor_bundle -j1` → 100% passed（含缺 `--out` 的退出码 = ADR 0211 用法错误码）。
3. 只读工具 → `ctest -R test_spatial_notifications_tool -j1` → 100% passed；`rg -n 'spatial:notifications' src/agent/harness/tool_taxonomy.cpp` → ≥ 1。
4. CLI 分支最小 → `git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` ≤ 15。
5. 一期/二期回归 → `ctest -R 'test_runtime_observability|test_data_doctor|test_output_retention' -j1` → 100% passed。
6. 双语与令牌 → `python scripts/check_translation_freshness.py --repo-root .` → PASS；`ctest -R test_theme_selector_parity -j1` → 100% passed。
7. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/feature-notification-center-and-support-bundle/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/feature-notification-center-and-support-bundle/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-feature-notification-center-and-support-bundle -b zcode/feature-notification-center-and-support-bundle origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/feature-notification-center-and-support-bundle/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/feature-notification-center-and-support-bundle`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/feature-notification-center-and-support-bundle --title "feat: 通知中心、一键诊断包（Dock + CLI doctor bundle）与只读告警工具" --body-file .planning/feature-notification-center-and-support-bundle/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
