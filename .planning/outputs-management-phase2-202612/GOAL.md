# GOAL — 05 · 生成的文件管理与下载（二期）：资源订阅推送 · 反向索引 · 分卷与续传导出 · 产物预览与拖放 · 桥接订阅

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/outputs-management-phase2-202612` (worktree `../exp-rs-outputs-management-phase2-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（五个工作包按序：订阅推送 → 反向索引 → 分卷/续传导出 → 预览与拖放 → 桥接订阅；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/agent/mcp_server.cpp`（仅 `resources/subscribe`、`resources/unsubscribe` 分支与 `notifications/resources/*` 发送）、`src/agent/mcp_server.h`、`src/agent/mcp_resources.{h,cpp}`；`src/processing/framework/output_catalog.{h,cpp}`（反向索引）、`output_export.{h,cpp}`（分卷与续传）、`src/processing/framework/output_committer/**`（仅订阅通知与索引失效的钩子，不改事务语义）；`src/agent/agent_copilot_dock_widget.{h,cpp}`（产物页签的预览/拖放/进度）、`src/agent/widgets/results_panel_*.{h,cpp}`、`src/agent/widgets/output_preview_*.{h,cpp}`（新）；`src/cli/outputs_commands.{h,cpp}`（`export --split-size` / `--resume`）、`src/cli/cli_commands.cpp`（零改动；如需参数透传只改 `outputs_commands.cpp`）；`pi/exp-rs-spatial.ts`（仅订阅映射段——与 03 重叠，Phase 0 协调）、`pi/test/resources_subscribe_bridge.test.mjs`（新）；`tests/**`（对应测试与注册）；`resources/translations/*.ts`；`docs/agent/mcp-resources.md`、`docs/agent/asset-output-tools.md`、`docs/cli/outputs.md`、`docs/ui-architecture.md`；`.planning/outputs-management-phase2-202612/`
> **Read-only:** `src/agent/mcp_server.cpp` 的 `prompts/*` 分支（→ 02）；`pi/mcp_bridge.ts`（→ 03 / 开放 PR #2262）；`src/data/governance/**`；`src/app/main_window_*.cpp`
> **Baseline captured:** 2026-12-08 · `origin/master` = `2ce21996` · 3 open PRs #2262–#2264 · 上一波 #2255 五个工作包全部完成，OUT_OF_SCOPE 三项

## Mission

上一波 #2255 把产物管理从零建到了一：`OutputCatalog` + `output_export` 作为 Qt-free seam，`asset:list_outputs / export / discard` 三个工具（审批类别 `asset-write`），MCP `resources/list|read|templates`，Dock 产物面板（上图 / 打开文件夹 / 导出 / 复制路径 / 丢弃），CLI `outputs list|export|verify|purge`，以及保留治理（状态机、规则、审计）。它的 PR_BODY 把三件事明确列为后续：`resources/subscribe`（客户端无法在运行产出新文件时被推送，只能轮询 `resources/list`）、反向 task→assets 索引化（`OutputCatalog` 按 execution 查询目前依赖线性扫描）、导出 zip 加密分卷（大文件只能整体导出，失败即重来）。Dock 面板也只有"打开文件夹"，没有预览，也不能把文件拖到资源管理器。

做完之后：MCP 服务端实现 `resources/subscribe` / `resources/unsubscribe` 与 `notifications/resources/updated` / `notifications/resources/list_changed`（产物提交、丢弃、归档时推送；订阅表有上限与会话绑定），桥接为 `exprs_subscribe_outputs` / `exprs_unsubscribe_outputs` 并把通知转成 Pi 会话事件；`OutputCatalog` 增加持久化反向索引（execution → assetIds），提交/丢弃/保留评估时失效更新，查询 O(1) 且分页不变；`output_export` 支持分卷导出（`--split-size`，manifest 记录卷序与每卷 sha256）与大文件续传（中断后按已写入字节 + 校验恢复，进度可取消）；Dock 产物面板新增预览（栅格缩略图、JSON 查看器）与拖放到资源管理器导出、导出进度列表；CLI `outputs export --split-size <MiB> --resume`；全部双语、离屏可测。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 2ce21996..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；仍失败才改用无认证 REST。两者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1 #6（异步路径不捕获裸指针）、§3.5 #50/#51（治理数据竞争、时间戳精度）；`docs/agents/goal-template.md`；MCP 规范 resources 的 `resources/subscribe` / `notifications/resources/*` schema 粘入 BASELINE.md。
5. 一期资产：读 `.planning/outputs-management-download/{PR_BODY.md,REVIEW_LOG.md,DECISIONS.md,EVIDENCE.md}`（OUT_OF_SCOPE 三项、D-016…D-020 决策、已修 P1 的位置），把被 justify 的 P2/P3 并入本文工作包。
6. 接口盘点：`output_catalog.h` 的查询 API 与数据来源；`output_export.h` 的复制/zip 流程与原子写入点；`output_committer` 的提交/丢弃钩子；`mcp_resources.h` 的枚举；`results_panel_widget.h` 的动作槽；记入 BASELINE.md。
7. 落盘 `.planning/outputs-management-phase2-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/outputs-management-phase2-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 9 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对一期 OUT_OF_SCOPE 与 justified 项、MCP 订阅 schema；输出与开放 PR / 02 / 03 的重叠）；#2 = Phase 7 对抗审查（订阅表泄漏与上限、通知风暴、索引失效遗漏导致的陈旧结果、续传校验被绕过、分卷重组错误、拖放目标越界、预览渲染的注入）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + MCP 规范 + `workspace_containment.h` 约束 + `docs/ui-architecture.md` + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/outputs-management-phase2-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/resources_subscribe_bridge.test.mjs`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 订阅、索引、分卷/续传、预览、拖放先写测试 | 1–5 |
| `.agents/skills/codebase-design/SKILL.md` | 索引与导出核心保持 Qt-free；通知发送只在服务端适配层 | 1–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 03 在 `exp-rs-spatial.ts` 的重叠） | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：URI 方案沿用 `exp-rs://outputs/{executionId}/{assetId}`；订阅通知负载 `{uri, kind: created|updated|discarded, executionId, assetId}`；索引 schema `sicnu.output-index/1`（executionId → assetIds[]，builtAt 为 epoch 毫秒）；分卷命名 `<name>.partNN` + `<name>.manifest.json`（卷序、每卷 sha256、总大小）。
2. **失败项处置**：订阅数超过上限（每会话 ≤ 64）→ `-32602` `too many subscriptions`；索引缺失或过期 → 回退线性扫描并在结果标 `index: stale`，同帧重建索引；续传校验不符 → 丢弃已写部分并从头导出，记 `resume-rejected`；拖放目标越出允许根 → 拒绝并提示。
3. **命名/编号**：桥接工具 `exprs_subscribe_outputs` / `exprs_unsubscribe_outputs`；类 `OutputPreviewWidget`；CTest 名 `test_mcp_resources_subscribe`、`test_output_catalog_index`、`test_output_export_split_resume`、`test_results_panel_preview_dnd`、`cli_outputs_split`；设计令牌只用 `SicnuUi::Tokens`。
4. **资源与超时**：通知合并窗口 250 ms（同 execution 的多条合并为一条 `list_changed`）；索引重建 ≤ 5 s（≤ 50,000 产物）；缩略图生成 ≤ 2 s/文件、≤ 512 px；拖放导出在工作线程执行、可取消。
5. **对外动作**：拖放/导出目标必须是用户在操作中显式给出的路径，且不在工程资产根内；对 origin 只读 `git fetch`；push 仅在 runbook 第 8 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（含导出加密——仓库无加密原语，列为后续项）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；`prompts/*` 交 02，`mcp_bridge.ts` 交 03。
7. **依赖新增**：不新增第三方依赖。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 一期五工作包完成、三项列为后续 | `git log --merges` → `Merge PR #2255 from zcode/outputs-management-download`；`.planning/outputs-management-download/PR_BODY.md`："后续项见 OUT_OF_SCOPE（`resources/subscribe`、反向 task→assets 索引化、导出 zip 加密分卷）" |
| 一期已落地的面 | `rg -n 'resources/read' src/agent/mcp_server.cpp` → 4 命中；`rg -n 'asset:list_outputs' src/agent/spatial_tools/governance_tools.cpp` → 1；`rg -n 'OutputsTab' src/agent/agent_copilot_dock_widget.cpp` → 1；CLI `outputs` 分支存在（`src/cli/cli_commands.cpp`） |
| 一期审查 P1 修复点（二期不得回退） | 同 PR_BODY："重叠拒绝下沉 output_export 核心并免疫符号链接、resources/read 非-regular-file 守卫、purge 接线保留规则评估器" |
| MCP 订阅能力现状 | `src/agent/mcp_server.cpp` 中无 `resources/subscribe` 分支（Phase 0 复核：`rg -n 'resources/subscribe' src/agent/mcp_server.cpp` → 0） |
| 异步路径与精度先例 | `review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1 #6、§3.5 #50/#51 |
| 清扫 PR 与本文重叠点 | 开放 PR #2262 触及 `pi/mcp_bridge.ts`（本 track 不改该文件） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 资源订阅推送 | `resources/subscribe/unsubscribe`（上限、会话绑定）；`notifications/resources/updated\|list_changed`（合并窗口）；提交/丢弃/归档钩子触发；`test_mcp_resources_subscribe` |
| B | 反向索引 | `sicnu.output-index/1` 持久化；提交/丢弃/保留评估时失效更新；O(1) 查询；陈旧回退；`test_output_catalog_index` |
| C | 分卷与续传导出 | `--split-size` 分卷 + 每卷 sha256 manifest；中断续传（已写字节 + 校验）；`test_output_export_split_resume`；CLI `outputs export --split-size --resume`（`cli_outputs_split`） |
| D | 预览与拖放 | `OutputPreviewWidget`（栅格缩略图 / JSON 查看器）；拖放到资源管理器导出 + 进度列表 + 取消；`test_results_panel_preview_dnd` |
| E | 桥接订阅与文档 | `exprs_subscribe_outputs` / `exprs_unsubscribe_outputs`；通知 → Pi 会话事件；`pi/test/resources_subscribe_bridge.test.mjs`；三份文档更新 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 一期 OUT_OF_SCOPE/justified 提取 + 接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 66 |
| 2 | 工作包 B | 58 |
| 3 | 工作包 C | 62 |
| 4 | 工作包 D | 60 |
| 5 | 工作包 E | 40 |
| 6 | 测试 + 文档 + 认证 | 24 |
| 7 | 交叉复核（3 只读子代理） | 16 |
| 8 | 复核发现修复 | 6 |
| 9 | Rebase + docs 同步 + PR | 6 |

## Required planning files

`.planning/outputs-management-phase2-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md` · `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`ctest -R test_mcp_resources_subscribe -j1` → 100% passed（订阅后提交产物收到通知、合并窗口、上限拒绝、退订后无通知）；`rg -n 'resources/subscribe|resources/unsubscribe' src/agent/mcp_server.cpp` → ≥ 2 命中。
2. B：`ctest -R test_output_catalog_index -j1` → 100% passed（O(1) 查询、失效更新、陈旧回退）。
3. C：`ctest -R 'test_output_export_split_resume|cli_outputs_split' -j1` → 100% passed（分卷重组 sha256 一致、中断续传、校验不符拒绝）。
4. D：`ctest -R test_results_panel_preview_dnd -j1` → 100% passed（预览两类、拖放成功与越界拒绝、取消）。
5. E：`node --test pi/test/resources_subscribe_bridge.test.mjs` → 退出码 0；`rg -n 'subscribe' docs/agent/mcp-resources.md` → ≥ 1。
6. 一期回归不受影响 → `ctest -R 'test_output_catalog|test_asset_output_tools|test_mcp_resources|test_results_panel|cli_outputs|test_output_retention' -j1` → 100% passed。
7. 双语与令牌：`python scripts/check_translation_freshness.py --repo-root .` → PASS；`ctest -R test_theme_selector_parity -j1` → 100% passed。
8. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/outputs-management-phase2-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-management-phase2-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-outputs-management-phase2-202612 -b zcode/outputs-management-phase2-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/outputs-management-phase2-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/outputs-management-phase2-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/outputs-management-phase2-202612 --title "feat: 产物管理二期——MCP 资源订阅推送、反向索引、分卷与续传导出、预览与拖放" --body-file .planning/outputs-management-phase2-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
