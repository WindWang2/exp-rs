# GOAL — 05 · 生成的文件管理与下载（三期）：桥接实时推送 · 多会话订阅 · 归档动作 · 下载中心

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/outputs-management-phase3-202612` (worktree `../exp-rs-outputs-management-phase3-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `pi/mcp_bridge.ts`（入站 `notifications/resources/*` 转发——本 track 独占该文件）、`pi/exp-rs-spatial.ts`（仅通知处理段——与 03 的 pending namespace 段重叠，Phase 0 协调，03 先合则 rebase）、`pi/test/**`（新增 `r43_*`）；`src/agent/mcp_server.cpp`（仅 `resources/subscribe` 分支的会话键隔离与订阅表）、`src/agent/mcp_server.h`、`src/agent/mcp_resources.{h,cpp}`；`src/processing/framework/output_retention.{h,cpp}`（`committed → archived` 迁移的产线动作与 restore）、`src/cli/outputs_commands.{h,cpp}`（`archive` / `restore`）、`src/cli/cli_commands.cpp`（零改动）；`src/agent/agent_copilot_dock_widget.{h,cpp}`（产物页签的下载中心）、`src/agent/widgets/results_panel_*.{h,cpp}`、`src/agent/widgets/download_center_*.{h,cpp}`（新）；`tests/**`（对应测试与注册）；`resources/translations/*.ts`；`docs/agent/mcp-resources.md`、`docs/cli/outputs.md`、`docs/ui-architecture.md`；`.planning/outputs-management-phase3-202612/`
> **Read-only:** `src/agent/mcp_server.cpp` 的 `prompts/*` 分支；`src/processing/framework/output_catalog.*`、`output_export.*`、`output_committer/**`（只调用既有钩子）；`src/data/governance/**`；`src/app/main_window_*.cpp`
> **Baseline captured:** 2026-12-16 · `origin/master` = `239ce0303` · open PRs 0 · 上一波 #2323 五个工作包完成，OUT_OF_SCOPE 四项

## Mission

产物管理二期（#2323）补上了订阅、反向索引、分卷/续传导出、预览与拖放，但它自己的 PR_BODY「OUT_OF_SCOPE」列了四件事没有做：① 实时推送入 Pi 需要 `mcp_bridge.ts` 转发入站通知——"桥接丢弃入站通知 … 当前为 2 s `resources/list` 差分轮询"（`rg -n 'notifications/resources' pi/mcp_bridge.ts` → 0），模型看到新产物最多晚 2 秒且靠轮询；② 多会话/网络传输（订阅表已按会话键预留，当前仅 stdio 单会话）；③ 归档事件的生产触发面（投影核心支持 `archived`，尚无应用保留转移的产线表面——保留策略能评估、能 dry-run，却不能把 committed 产物真正转入冷目录再恢复）；④ 导出加密（仓库无加密原语，继续列为后续）。Dock 的产物面板也没有"下载中心"：每次导出/拖放是一次性动作，没有历史、不能再打开、不能重跑。

做完之后：`mcp_bridge.ts` 转发 `notifications/resources/updated|list_changed` → Pi 会话消息（取消 2 s 轮询，仅在无通知能力时回退轮询）；订阅表按会话键隔离并以双实例测试证明互不串扰；`output_retention` 新增产线动作 `archive`（committed → archived，移动到用户指定的冷目录，血缘与索引保留）与 `restore`，CLI `outputs archive --execution <id> | --older-than <days> --dest <dir>` / `outputs restore --asset <id>…`（ADR 0211 退出码）；Dock 新增"下载中心"页签（导出历史持久化：时间 / 目标 / 文件数 / 大小 / 状态，支持打开目标文件夹、重跑、复制 manifest 路径）；全部双语、离屏可测。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 239ce0303..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 中 agent 支撑环与 Dock 相关发现；`docs/agents/goal-template.md`；MCP 规范 `resources/subscribe` 与 `notifications/resources/*` schema 粘入 BASELINE.md；`docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`（退出码表）。
5. 二期资产：`.planning/outputs-management-phase2-202612/{PR_BODY.md,REVIEW_LOG.md,DECISIONS.md,EVIDENCE.md}`（D-P5-1 轮询决策、D-P1-2 归档触发面缺口、订阅表会话键设计、被 justify 的 P2/P3）；`src/processing/framework/output_retention.h`（状态机与 `archived` 投影）；`src/cli/outputs_commands.cpp`（`purge` 的参数解析范式）。
6. 接口盘点：`mcp_bridge.ts` 的入站消息处理循环；`exp-rs-spatial.ts` 的 `exprs_subscribe_outputs` 实现与 Pi 会话消息 API；`mcp_resources.h` 的订阅表结构；`results_panel_widget.h` 的导出入口；记入 BASELINE.md。
7. 落盘 `.planning/outputs-management-phase3-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/outputs-management-phase3-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对二期 OUT_OF_SCOPE 与接口现状；输出与开放 PR / 03 的重叠）；#2 = Phase 7 对抗审查（通知风暴与背压、会话键碰撞、归档移动的原子性与跨卷失败、restore 的路径穿越、下载中心历史中的敏感路径显示）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + MCP 规范 + `workspace_containment.h` 约束 + ADR 0211 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/outputs-management-phase3-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/r43_*.test.mjs`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 转发、会话隔离、归档/恢复、下载中心先写测试 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 归档迁移与下载历史作为 Qt-free 核心；桥接/面板只做薄适配 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 03 在 `exp-rs-spatial.ts` 的重叠） | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：Pi 会话消息名 `exp-rs.outputs.updated`（沿用二期）；订阅会话键 = MCP 连接的会话 id；归档记录 schema `sicnu.output-archive/1`（assetId、原路径、冷目录相对路径、archivedAtMs、manifest sha256）；下载历史 schema `sicnu.download-history/1`（≤ 500 条滚动）；CLI 退出码以 ADR 0211 为准。
2. **失败项处置**：通知转发遇到未知 `kind` → 忽略并计数，不中断；无通知能力的旧服务端 → 回退 2 s 轮询并在 `exprs_status` 标 `push: fallback-polling`；归档移动跨卷失败 → 整体回滚（已移动的移回）并返回 ADR 0211 的 IO 错误码；被血缘引用且 `--force` 未给出的产物拒绝归档。
3. **命名/编号**：桥接不改工具名（沿用 `exprs_subscribe_outputs`）；类 `DownloadCenterWidget`；页签 objectName `DownloadCenterTab`；CTest 名 `test_mcp_resources_sessions`、`test_output_retention_archive`、`cli_outputs_archive`、`test_download_center`。
4. **资源与超时**：通知合并窗口沿用 250 ms，桥接侧背压队列 ≤ 256 条（超出丢弃最旧并计数）；归档单文件原子移动，单次归档 ≤ 500 文件 / ≤ 2 GiB；下载历史刷新由导出完成事件触发。
5. **对外动作**：冷目录与导出目标必须是用户显式给出的路径且不在工程资产根内；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（导出加密继续列为后续）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；`prompts/*` 与 pending namespace 段交 03。
7. **依赖新增**：不新增第三方依赖。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 二期完成、四项列为后续 | `.planning/outputs-management-phase2-202612/PR_BODY.md`「OUT_OF_SCOPE（记录）」：桥接转发、多会话/网络传输、归档事件的生产触发面、导出加密 |
| 桥接丢弃入站通知（2 s 轮询） | 同 PR_BODY WP E："桥接丢弃入站通知（`mcp_bridge.ts` 归 03 / 开放 PR）→ 2 s `resources/list` 差分轮询转 `exp-rs.outputs.updated`（D-P5-1）"；`rg -n 'notifications/resources' pi/mcp_bridge.ts` → 0 |
| 归档触发面缺口 | 同 PR_BODY："投影核心支持 `archived`；尚无应用保留转移的产线表面，D-P1-2" |
| 订阅表按会话键预留 | 同 PR_BODY WP A："按资产与按执行两级目标；每会话 64 上限" |
| CLI 命令族 | `src/cli/outputs_commands.cpp`（`list/export/verify/purge`，二期加 `--split-size/--resume`） |
| Dock 面板现状 | 二期 WP D：预览、拖出、掉落导出、进度列表、取消；无历史 |
| 异步路径与精度先例 | `review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1 #6、§3.5 #50/#51 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 桥接实时推送 | `mcp_bridge.ts` 转发 `notifications/resources/*`；`exp-rs-spatial.ts` 处理段；背压与回退轮询；`pi/test/r43_*`（fake server 注入通知 → 会话消息；风暴；回退） |
| B | 多会话订阅隔离 | 订阅表会话键隔离；双实例互不串扰测试；`test_mcp_resources_sessions` |
| C | 归档与恢复 | `output_retention` 的 `archive` / `restore`（原子、回滚、引用保护、血缘与索引保留）；CLI `outputs archive` / `restore`；`test_output_retention_archive`、`cli_outputs_archive` |
| D | 下载中心 | `DownloadCenterWidget`（历史、打开目标、重跑、复制 manifest）；持久化；`test_download_center` |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 二期 OUT_OF_SCOPE 提取 + 接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A：桥接实时推送 | 68 |
| 2 | 工作包 B：会话隔离 | 58 |
| 3 | 工作包 C：归档与恢复 | 64 |
| 4 | 工作包 D：下载中心 | 60 |
| 5 | 测试 + 文档 + 认证 | 46 |
| 6 | 交叉复核（3 只读子代理） | 24 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 6 |

## Required planning files

`.planning/outputs-management-phase3-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md` · `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`node --test pi/test/r43_push_forward.test.mjs pi/test/r43_push_fallback.test.mjs` → 退出码 0；`rg -n 'notifications/resources' pi/mcp_bridge.ts` → ≥ 1。
2. B：`ctest -R test_mcp_resources_sessions -j1` → 100% passed（双实例订阅互不串扰、单会话退订不影响另一会话）。
3. C：`ctest -R 'test_output_retention_archive|cli_outputs_archive' -j1` → 100% passed（归档后血缘与索引仍可查、restore 还原、跨卷失败回滚、被引用拒绝）。
4. D：`ctest -R test_download_center -j1` → 100% passed（历史写入、打开目标、重跑、复制 manifest）；`rg -n 'DownloadCenterTab' src/agent/agent_copilot_dock_widget.cpp` → ≥ 1。
5. 一期/二期回归 → `ctest -R 'test_output_catalog|test_asset_output_tools|test_mcp_resources|test_results_panel|cli_outputs|test_output_retention' -j1` → 100% passed；`node --test pi/test/resources_subscribe_bridge.test.mjs` → 退出码 0。
6. 双语与令牌 → `python scripts/check_translation_freshness.py --repo-root .` → PASS；`ctest -R test_theme_selector_parity -j1` → 100% passed。
7. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/outputs-management-phase3-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-management-phase3-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-outputs-management-phase3-202612 -b zcode/outputs-management-phase3-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/outputs-management-phase3-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/outputs-management-phase3-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/outputs-management-phase3-202612 --title "feat: 产物管理三期——桥接实时推送、多会话订阅、归档/恢复与下载中心" --body-file .planning/outputs-management-phase3-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
