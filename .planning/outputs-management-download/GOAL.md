# GOAL — 05 · 生成的文件管理与下载：产物工具 · MCP resources · Dock 产物面板 · CLI outputs · 保留治理

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/outputs-management-download` (worktree `../exp-rs-outputs-management-download`, off `origin/master`)
> **Mode:** unattended long-running epic（五个工作包按序：核心 seam → 工具与 MCP → Dock → CLI → 治理；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/processing/framework/output_catalog.{h,cpp}`、`output_export.{h,cpp}`、`output_retention.{h,cpp}`（新，Qt-free）、`src/processing/framework/output_committer/**`（仅接入状态迁移钩子，不改事务语义）；`src/agent/spatial_tools/governance_tools.{h,cpp}`（新增 3 工具）、`src/agent/harness/tool_taxonomy.cpp`（新增条目）、`src/agent/runtime/agent_tool_host.cpp`（仅新增工具的准入分类与审批类别）、`src/agent/mcp_server.cpp`（仅 `resources/list`、`resources/read`、`resources/templates/list` 分支）、`src/agent/mcp_server.h`、`src/agent/mcp_resources.{h,cpp}`（新）；`src/agent/agent_copilot_dock_widget.{h,cpp}`（新增产物页签与动作槽——与 03 的恢复文案分支重叠，rebase 可合）、`src/agent/widgets/results_panel_*.{h,cpp}`（新）；`src/cli/outputs_commands.{h,cpp}`（新）、`src/cli/cli_commands.cpp`（仅一个分发分支——与 PR #2252 同文件，Phase 0 核对 hunk）、`src/cli/cli_commands.h`、`src/cli/CMakeLists.txt`；`src/data/governance/retention_records.{h,cpp}`（新）、`src/app/preferences_dialog.*`（或 Phase 0 定位的偏好文件，新增"产物"页）；`pi/exp-rs-spatial.ts`（仅 `EXP_RS_TOOL_CATEGORIES` 默认前缀加 `asset` 与 resources 映射段）；`tests/**`（对应测试与注册）；`resources/translations/*.ts`；`docs/agent/asset-output-tools.md`、`docs/agent/mcp-resources.md`、`docs/cli/outputs.md`、`docs/agent/output-retention.md`、`docs/ui-architecture.md`（面板条目）；`.planning/outputs-management-download/`
> **Read-only:** `src/agent/mcp_server.cpp` 的 `prompts/*` 分支（→ 02）；`pi/mcp_bridge.ts`（→ 03）；`src/data/governance/workspace_service.*`（只读查询）；`src/app/main_window_*.cpp`（上图经既有 `showResultOnMapRequested` 信号）
> **Baseline captured:** 2026-12-02 · `origin/master` = `c728cf9a` · 11 open PRs #2241–#2252（全部 fix/merge）· 43 open issues

## Mission

一次 agent 运行提交的产物（GeoTIFF、JSON、报告、图表）经 `OutputCommitter`（`src/processing/framework/tool_call_dispatcher.h`）进入工程资产与血缘，但"生成之后"这一段在四个面上都缺失：

- **Agent 工具面**：`asset:` 族只有 `asset:inspect`（`governance_tools.cpp:367`）、`asset:validate`（:433）、`asset:relink`（:475）；agent 无法列出本次运行的产物、无法把它们交付到用户指定目录、无法清理误操作产物。
- **MCP 面**：`resources/list` 返回空数组（`src/agent/mcp_server.cpp:789-793`），没有 `resources/read`；外部 Pi CLI 或任何 MCP 客户端只能靠 `artifact_read`（`meta_protocol_tools.cpp:176`）按 offset/length 切片拼文件。
- **桌面面**：Dock 对产物只有"在地图上显示结果"（`agent_copilot_dock_widget.h:83`）；没有产物列表、导出/下载、丢弃。
- **CLI 与治理面**：CLI 19 个一级命令（`cli_commands.cpp:3244-3281`）没有 outputs 命令族；临时输出只有 Python 路径有丢弃逻辑（台账 P2 表"未发布 Python staging 清理"），没有保留策略、孤儿检测与审计。

做完之后：Qt-free 的 `OutputCatalog`（按 execution / conversation / 时间窗列出产物）与 `output_export`（复制或 zip + `manifest.json`，sha256）成为唯一 seam；三个工具 `asset:list_outputs`（只读）/ `asset:export`（审批类别 `asset-write`）/ `asset:discard`（审批 + confirm，被血缘引用者拒绝）接入目录、宿主、MCP 允许清单与 Pi 桥接前缀；MCP `resources/templates/list` / `resources/list` / `resources/read`（≤ 8 MiB 走 blob，更大走 manifest + 分块指引）并桥接为 `exprs_list_output_resources` / `exprs_read_output_resource`；Dock "产物"页签按运行分组并提供上图 / 打开文件夹 / 导出下载 / 复制路径 / 丢弃；CLI `outputs list|export|verify|purge` 按 ADR 0177 退出码；`output_retention` 定义 `temp → committed → archived` 状态机、保留天数/配额规则、dry-run 计划与审计记录，偏好页提供默认下载目录、保留天数与配额。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline c728cf9a..origin/master` 全文粘入 BASELINE.md。
2. 开放 PR 清单：优先 `gh pr list --state open --limit 50 --json number,title,headRefName,files`；`gh auth status` 失败时改用无认证 REST：`Invoke-RestMethod 'https://api.github.com/repos/WindWang2/exp-rs/pulls?state=open&per_page=100'`。两者都失败 → 记 `UNDETERMINED`，按本地 `git log origin/master` 继续。
3. 与本文 Write scope 逐文件比对每个开放 PR 的改动文件（#2252 改 `cli_commands.cpp` / `tests/CMakeLists.txt`；#2249 改 workspace 治理记录；#2245 改 worker 退出）；重叠 hunk 从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1 #6（undo lambda 捕获裸指针——discard 与导出的异步路径绝不捕获裸指针）、§3.3 #10（CLI `takeFirst()` 对空列表 UB）、§3.5 #50/#51（治理数据竞争、时间戳 toInt 归零）；`review/PROMPT_DEFECTS.md` D-026（CLI 目标名 `sicnu_geo_rs_cli`）；`docs/agents/goal-template.md`；`docs/adr/0177-cli-error-contract-vs-agent-envelope-adapter.md`（退出码表粘入 BASELINE.md）；`docs/ui-architecture.md`、`src/app/design_tokens.h`；`CONTEXT.md` "Tool Call Dispatcher / Execution Id / MCP Server" 词条。
5. 接口盘点写入 BASELINE.md：`tool_call_dispatcher.h` 的 OutputCommitter 提交记录结构；"产物 → execution → assetId"的权威记录（Task Center 历史侧车 / 治理 DB / 资产注册表）与查询命令样例；`governance_tools.cpp` 既有工具的实现与审批范式；`agent_tool_host.cpp:83-130` 工具分类；`workspace_containment.h` 路径准入；`mcp_server.cpp` 的 `handleArtifactRead` 与 `tools/list` 分页写法；`workspace_service.h` 审计写入 API；偏好键惯例；MCP 规范 resources 节 schema；`tests/cli_workflow_execution.py` 范式。
6. 落盘 `.planning/outputs-management-download/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/outputs-management-download/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 9 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对权威记录位置、既有工具范式、退出码表、#2252 重叠 hunk；输出与开放 PR / 02 / 03 的重叠）；#2 = Phase 7 对抗审查（路径穿越、符号链接、审批绕过、discard 误删被引用资产、异步路径裸指针、URI 注入、blob 上限绕过、脱敏、误删与并发竞态）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `workspace_containment.h` 约束 + MCP 规范 + ADR 0177 + `docs/ui-architecture.md` + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/outputs-management-download/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/resources_bridge.test.mjs`；CLI 子进程测试 `ctest -R cli_outputs -j1`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 目录、导出、审批、引用拒绝、URI、CLI 四命令、状态机先写测试 | 1–5 |
| `.agents/skills/codebase-design/SKILL.md` | `OutputCatalog` / `output_export` / `mcp_resources` / `output_retention` 作为 Qt-free 深 seam，工具/面板/CLI 只做薄适配 | 1–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 03 在 dock 文案、与 #2252 在 `cli_commands.cpp` 的重叠） | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：产物身份以 execution id（`task-<taskId>`）与 assetId 为准；manifest schema `sicnu.output-manifest/1`；URI 方案 `exp-rs://outputs/{executionId}/{assetId}`（另有 `exp-rs://outputs/recent`）；退出码与 JSON envelope 以 ADR 0177 为准；状态枚举 `temp / committed / archived / orphaned`；审计 schema `sicnu.retention-record/1`（`evaluatedAt` 为 epoch 毫秒，JSON 以 double 写入、读回 qint64）。
2. **失败项处置**：单个产物导出失败 → manifest 记 `missing`，整体 `EXPORT_PARTIAL`；被血缘引用的产物 `discard` 整体拒绝（不跳过继续）；URI 越界 → `-32602`；文件缺失 → `-32001 resource missing`；清理中某文件删除失败 → 审计 `failed[]` 列出并继续；评估阶段文件缺失 → 标 `orphaned`，不删记录。
3. **命名/编号**：工具 `asset:list_outputs` / `asset:export` / `asset:discard`；审批类别 `asset-write`（discard 另需 `confirm: true`）；桥接工具 `exprs_list_output_resources` / `exprs_read_output_resource`；类 `ResultsPanelModel` / `ResultsPanelWidget`，页签 objectName `OutputsTab`；CLI 实现文件 `src/cli/outputs_commands.{h,cpp}`；偏好键 `preferences/outputs/defaultDownloadDir`、`retentionDays`、`quotaMB`；CTest 名 `test_output_catalog`、`test_asset_output_tools`、`test_mcp_resources`、`test_results_panel`、`cli_outputs`、`test_output_retention`、`test_preferences_outputs`。
4. **资源与超时**：导出 ≤ 2 GiB / ≤ 500 文件（超出 `EXPORT_TOO_LARGE`），单工具 ≤ 120 s；`resources/list` 单页 ≤ 100，`resources/read` ≤ 8 MiB 走 blob；列表刷新由运行终态与资产提交事件触发，不定时轮询；保留评估单次 ≤ 5 s（≤ 10,000 产物）。
5. **对外动作**：导出目标必须是用户在审批/对话框/CLI 参数中显式给出的路径，且不在工程资产根内；MCP 路径目标位于 `SICNU_MCP_WORKSPACE` 内；丢弃需确认；策略不在启动时自动执行，只提供"立即评估"与 dry-run；对 origin 只读 `git fetch`；push 仅在 runbook 第 8 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（含 `resources/subscribe` 作为后续项）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；`prompts/*` 交 02，`mcp_bridge.ts` 交 03。
7. **依赖新增**：不新增第三方依赖；zip 用 Qt 自带能力放在 Qt 适配层，`output_export` 保持 Qt-free 并只产出目录 + manifest。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| `asset:` 族只有三个工具 | `src/agent/spatial_tools/governance_tools.cpp:367`、`:433`、`:475` |
| `resources/list` 返回空，无 `resources/read` | `src/agent/mcp_server.cpp:789-793`；方法分发 `:789-801` |
| `artifact_read` 只是有界切片 | `src/agent/tool_catalog/meta_protocol_tools.cpp:176`；`src/agent/mcp_server.h:229-232` |
| Dock 只有"上图" | `src/agent/agent_copilot_dock_widget.h:83`、`:191`（`m_hideRunDelivery`） |
| CLI 无 outputs 命令族；错误契约 ADR | `src/cli/cli_commands.cpp:3244-3281`；`docs/adr/0177-cli-error-contract-vs-agent-envelope-adapter.md` |
| 产物经 OutputCommitter；仅 Python 路径有 staging 丢弃 | `src/processing/framework/tool_call_dispatcher.h`；`docs/development/pi-product-agent/implementation-ledger.md` P2 表 |
| Pi 桥接默认前缀不含 `asset` | `pi/exp-rs-spatial.ts:124` |
| CLI 子进程 e2e 范式 | 开放 PR #2252 正文（`tests/cli_workflow_execution.py`、CTest `cli_workflow_execution`） |
| 偏好键惯例 | `CLAUDE.md`："(`preferences/theme=dark`)" |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 核心 seam | `OutputCatalog`（分页 ≤ 200）；`output_export`（复制 / zip + manifest、上限、原子写入、`EXPORT_PARTIAL`） |
| B | 工具与 MCP | 三工具 + 审批类别 + taxonomy + 宿主分类 + 桥接前缀 `asset`；`mcp_resources` 核心 + 三分支 + 桥接两工具；两份协议文档 |
| C | Dock 产物面板 | `ResultsPanelModel` / `Widget`：按运行分组、筛选、上图 / 打开文件夹 / 导出下载 / 复制路径 / 丢弃；工作线程可取消；页签挂载 |
| D | CLI outputs | `list` / `export` / `verify` / `purge --temp [--dry-run]`；ADR 0177 退出码；`tests/cli_outputs.py` |
| E | 保留治理 | `output_retention` 状态机与规则（默认 7 天、配额 0 关闭、committed 永不自动删、被引用不删）；`retention_records` 审计；偏好"产物"页 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 权威记录定位 + 退出码表 + 重叠核对 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 58 |
| 2 | 工作包 B | 56 |
| 3 | 工作包 C | 56 |
| 4 | 工作包 D | 50 |
| 5 | 工作包 E | 50 |
| 6 | 测试 + 文档 + 认证 | 24 |
| 7 | 交叉复核（3 只读子代理） | 24 |
| 8 | 复核发现修复 | 10 |
| 9 | Rebase + docs 同步 + PR | 10 |

## Required planning files

`.planning/outputs-management-download/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含权威记录样例、退出码表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。按需追加：`CAPABILITY_MATRIX.md`（能力 × 准入面：copilot / MCP / Pi 桥接 / CLI / Dock）。

## Completion gate

1. A：`QT_QPA_PLATFORM=offscreen ctest -R test_output_catalog -j1` → 100% passed（按 execution 过滤、分页上限）。
2. B-工具：`ctest -R test_asset_output_tools -j1` → 100% passed（越界拒绝、未审批不执行、manifest sha256 一致、被引用 discard 拒绝）；`rg -n 'asset:list_outputs|asset:export|asset:discard' src/agent/harness/tool_taxonomy.cpp src/agent/runtime/agent_tool_host.cpp` → ≥ 3 命中；`rg -n 'asset' pi/exp-rs-spatial.ts` 在默认前缀行命中。
3. B-MCP：`ctest -R test_mcp_resources -j1` → 100% passed（分页、小文件 blob + sha256、大文件 manifest、越界 `-32602`）；`node --test pi/test/resources_bridge.test.mjs` → 退出码 0；`rg -n 'resources/list|resources/read|resources/templates/list' src/agent/mcp_server.cpp` → ≥ 3 命中。
4. C：`ctest -R test_results_panel -j1` → 100% passed（分组、筛选、四动作、被引用产物丢弃禁用）；`rg -n 'OutputsTab' src/agent/agent_copilot_dock_widget.cpp` → ≥ 1；`ctest -R test_agent_copilot_ui -j1` → 100% passed。
5. D：`ctest -R cli_outputs -j1` → 100% passed（四命令 × 成功 / 用法错误 / 部分成功）；`git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` ≤ 15。
6. E：`ctest -R 'test_output_retention|test_preferences_outputs' -j1` → 100% passed（引用保护、配额顺序、committed 不自动删、中途失败无半删、审计毫秒精度、三键持久化）；`rg -n -i 'retention' src/app/main.cpp src/app/main_window.cpp` → 0 命中（无启动时自动清理）。
7. 双语与令牌：Phase 0 定位的翻译新鲜度测试 + `ctest -R test_theme_selector_parity -j1` → 100% passed。
8. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/outputs-management-download/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-management-download/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-outputs-management-download -b zcode/outputs-management-download origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/outputs-management-download/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/outputs-management-download`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/outputs-management-download --title "feat: 生成产物管理与下载——OutputCatalog、asset 工具、MCP resources、Dock 产物面板、CLI outputs 与保留治理" --body-file .planning/outputs-management-download/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
