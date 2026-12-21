# GOAL — 05 · 生成的文件管理与下载（四期）：归档产物可读 · 导出即转换 · STAC Item 发布 · 血缘图视图

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/outputs-phase4-publish-convert-202612` (worktree `../exp-rs-outputs-phase4-publish-convert-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/agent/mcp_resources.{h,cpp}`（已归档资产读取）、`src/agent/spatial_tools/governance_tools.cpp`（`asset:list_outputs` 标注归档状态、`asset:export` 支持归档来源）、`src/agent/tool_catalog/agent_tool.cpp`（仅输出 schema 的状态字段）；`src/processing/framework/output_catalog.{h,cpp}`（归档状态与冷目录定位）、`output_export.{h,cpp}`（导出即转换）、`output_retention.cpp`（仅冷目录查询接口）；`src/geospatial/stac/publish/stac_item_writer.{h,cpp}`（新，Qt-free）、`src/geospatial/cog/**`（只读调用校验与写出）、`src/geospatial/products/**`（只读元数据来源）；`src/cli/outputs_commands.{h,cpp}`（`export --format`、`publish`）、`src/cli/cli_commands.cpp`（零改动）；`src/agent/agent_copilot_dock_widget.{h,cpp}`（血缘页签——与 04 的会话入口重叠，Phase 0 协调）、`src/agent/widgets/lineage_graph_widget.{h,cpp}`（新）、`src/agent/CMakeLists.txt`；`pi/knowledge/spatial-algorithm-guide.md` 与 `pi/test/scientific_workflow_compiler_11.test.mjs`（仅知识页预算修复）；`tests/**`（对应测试与注册）；`resources/translations/*.ts`；`docs/agent/mcp-resources.md`、`docs/cli/outputs.md`、`docs/ui-architecture.md`、`docs/agent/output-stac-publish.md`（新）；`.planning/outputs-phase4-publish-convert-202612/`
> **Read-only:** `src/agent/mcp_server.cpp`（协议分发不改）；`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`；`src/geospatial/stac/` 既有客户端（只读复用其 Item/资产模型）；`src/data/governance/**`；`src/app/main_window_*.cpp`；`src/app/stac_client.*`
> **Baseline captured:** 2026-12-20 · `origin/master` = `07758c42c`（2026-12-18）· open PRs 0 · 第三期 #2644 已合入，OUT_OF_SCOPE 四项

## Mission

产物管理三期（#2644）把能力补到了"订阅推送、会话隔离、归档/恢复、下载中心"，但它的 PR_BODY「OUT_OF_SCOPE」仍列着四件事，其中两件直接影响日常使用：① `resources/read` 对已归档资产应答 `RESOURCE_MISSING`——归档只是把文件移入冷目录，血缘与索引都还在，agent 与 MCP 客户端却读不到；② 导出只有"原样复制或打包"一种形态。在 `origin/master` 上，`git grep -l -i -E 'KMZ|\.pgw|world ?file|toCog|cog_convert'` 在 `output_export.*` 与 `src/cli` 下为 0 文件：用户把结果交给 QGIS/ArcGIS 之外的同事、放进 Google Earth、或发布到数据门户时，必须自己再走一遍格式转换。同样为 0 的还有"血缘图视图"（`lineage.*(graph|view)|LineageGraph|lineageGraph` 在 `src/app`、`src/agent` 下 0 文件）：血缘数据是完整的（运行记录、`sicnu.output-index/1`、产物面板按运行分组），但没有一处能看出"这幅 NDVI 是由哪两幅影像、经哪几步得到的"。

做完之后：已归档产物在 `asset:list_outputs` 中带 `archived` 状态并可经 `asset:export` / `resources/read` 从冷目录读取（含校验）；导出时可选交付格式——COG、PNG + 世界文件、KMZ（栅格叠加）——转换经仓库既有内核与 GDAL 驱动，manifest 记录派生关系与 sha256；新增 STAC Item 发布：把一次运行的产物生成为 STAC Item 与静态 catalog（`sicnu.stac-publish/1`：相对 href、COG 校验结果、bbox 与 datetime 来自元数据），离线可测；Dock 新增"血缘"页签，以有向图呈现"输入 → 运行 → 产物 → 下游运行"，点击节点跳到对应运行或产物；并修复三期记录的 `scientific_workflow_compiler_11.test.mjs` 知识页预算超限。全部双语、离屏可测。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 07758c42c..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1 #6（异步路径不捕获裸指针）、§3.4 #43（上游 STAC parser 缺陷，不在本层重复补偿）、§3.5 #50/#51；`docs/agents/goal-template.md`；`docs/adr/0130-*`（STAC canonical client）、`docs/adr/0139-*`（range cache）；MCP 规范 `resources/read` 与 `resources/subscribe` 的通知负载定义粘入 BASELINE.md。
5. 三期资产：`.planning/outputs-management-phase3-202612/{PR_BODY.md,REVIEW_LOG.md,DECISIONS.md}`（OUT_OF_SCOPE 四项、D-P1-2 归档设计、被 justify 的 P2/P3）；`docs/cli/outputs.md` 中"已归档资产应答 RESOURCE_MISSING"的现有约定。
6. 接口盘点写入 BASELINE.md：`output_retention.h` 的归档记录（`sicnu.output-archive/1`）与冷目录定位方式；`output_catalog.h` 的状态字段；`output_export.h` 的复制/打包流程与 manifest 扩展点；`src/geospatial/stac/` 的 Item 与资产模型；`src/geospatial/cog/` 的校验与写出入口；GDAL 驱动在仓库中的注册方式（PNG/JPEG/KML/KMZ 的可用性以本机 `gdalinfo --formats` 为准并记录）；血缘数据来源（运行记录、OutputCommitter 的血缘字段、`output-index`）。另核对 `git grep -l -i -E 'stac.*(publish|writeItem|createItem)|writeStacItem|StacItemWriter' origin/master -- src` 命中的 2 个文件，确认与本文是否重叠。
7. 落盘 `.planning/outputs-phase4-publish-convert-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/outputs-phase4-publish-convert-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对三期 OUT_OF_SCOPE、归档记录结构与 STAC/COG 接口；输出与开放 PR / 04 的重叠）；#2 = Phase 6 对抗审查（冷目录路径穿越与符号链接、转换失败时的部分产物、KMZ/PNG 的坐标与 NoData 语义、STAC Item 的 href 注入与 bbox 错误、血缘图大数据量下的布局性能）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `workspace_containment.h` 约束 + STAC 规范字段 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/outputs-phase4-publish-convert-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/scientific_workflow_compiler_11.test.mjs`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 归档读取、格式转换、STAC Item、血缘图先写测试 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | STAC Item 写出与转换核心保持 Qt-free；工具与面板只做薄适配 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 04 在 Dock 文件的重叠） | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：STAC Item 遵循仓库既有客户端使用的 STAC 版本（Phase 0 读出并记录）；资产 `href` 一律为相对发布目录的路径；发布清单 schema `sicnu.stac-publish/1`（item 路径、资产列表、COG 校验结果、generatedAtMs）；导出 manifest 在 `sicnu.output-manifest/1` 上以追加字段记录 `derivedFrom`（源 assetId）与 `format`。
2. **失败项处置**：某格式转换失败 → 该文件记 `failed` 并给出原因，其余继续，整体返回部分成功；源栅格无 CRS → 不生成 KMZ 与世界文件，只保留可转换的格式并在 manifest 说明；本机 GDAL 缺少所需驱动 → 该格式在 UI 与 CLI 中置灰并记 DECISIONS.md；已归档产物的冷副本缺失 → 返回 `resource missing` 并在 `list_outputs` 标 `archived-missing`。
3. **命名/编号**：CLI `outputs export --format cog|pngw|kmz`、`outputs publish --execution <id> --dest <dir>`；类 `StacItemWriter`、`LineageGraphWidget`；页签 objectName `LineageTab`；CTest 名 `test_output_archived_read`、`test_output_export_convert`、`test_stac_publish`、`test_lineage_graph`、`cli_outputs_publish`；行为决策记录 `docs/adr/0214-output-publish-and-convert.md`（Phase 0 以 `ls docs/adr` 复核，撞号顺延）；设计令牌只用 `SicnuUi::Tokens`。
4. **资源与超时**：单次转换 ≤ 120 s/文件、≤ 2 GiB；发布生成的 Item 数上限 500；血缘图节点上限 2,000（超出时折叠同运行产物并提示）。
5. **对外动作**：发布与导出目标必须是用户显式给出的路径且不在工程资产根内；不上传到任何远端目录；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（导出加密与 MCP 网络传输继续列为后续）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖；只使用本机 GDAL 已注册的驱动。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 三期完成、四项列为后续 | `.planning/outputs-management-phase3-202612/PR_BODY.md`「OUT_OF_SCOPE（记录）」：导出加密、多会话/网络传输、`scientific_workflow_compiler_11.test.mjs` 知识页预算超限、已归档资产的 `resources/read` 语义 |
| 已归档资产当前读不到 | 同 PR_BODY："MCP `resources/read` 对已归档资产应答 RESOURCE_MISSING（活文件已入冷目录…）" |
| 导出无格式转换 | `git grep -l -i -E 'KMZ\|\.pgw\|world ?file\|toCog\|cog_convert' origin/master -- src/processing/framework/output_export.cpp src/processing/framework/output_export.h src/cli` → 0 文件 |
| 无血缘图视图 | `git grep -l -i -E 'lineage.*(graph\|view)\|LineageGraph\|lineageGraph' origin/master -- src/app src/agent` → 0 文件 |
| STAC 写出面需核对 | `git grep -l -i -E 'stac.*(publish\|writeItem\|createItem)\|writeStacItem\|StacItemWriter' origin/master -- src` → 2 文件（Phase 0 确认其职责） |
| 可复用内核 | `CLAUDE.md`：STAC canonical client `src/geospatial/stac/`（ADR 0130）、COG validation `src/geospatial/cog/`、range cache `src/geospatial/remote/`（ADR 0139） |
| 异步路径与精度先例 | `review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1 #6、§3.5 #50/#51 |
| 上游 STAC parser 缺陷不在本层补偿 | 同报告 §3.4 #43 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 归档产物可读 | `OutputCatalog` 标注归档状态并定位冷副本；`asset:list_outputs` / `asset:export` / `resources/read` 支持归档来源（含校验）；`test_output_archived_read` |
| B | 导出即转换 | `output_export` 增加 `cog` / `pngw` / `kmz` 三种交付格式（经既有内核与 GDAL 驱动）；manifest 记录派生关系；CLI `--format`；Dock 导出对话框格式选项；`test_output_export_convert` |
| C | STAC Item 发布 | `StacItemWriter`（Qt-free）：运行 → Item + 静态 catalog，COG 校验结果入资产属性，bbox/datetime 取自元数据；CLI `outputs publish`；`test_stac_publish`、`cli_outputs_publish`；`docs/agent/output-stac-publish.md` |
| D | 血缘图视图 | `LineageGraphWidget`（输入 → 运行 → 产物 → 下游运行；节点上限与折叠；点击跳转）；`LineageTab` 挂载；`test_lineage_graph` |
| E | 收尾 | `scientific_workflow_compiler_11.test.mjs` 知识页预算修复（精简页面或校正预算，二者取其一并记录依据）；三份文档更新；CHANGELOG |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 三期 OUT_OF_SCOPE 与接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 60 |
| 2 | 工作包 B | 72 |
| 3 | 工作包 C | 72 |
| 4 | 工作包 D | 66 |
| 5 | 工作包 E | 30 |
| 6 | 交叉复核（3 只读子代理） | 18 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 8 |

## Required planning files

`.planning/outputs-phase4-publish-convert-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md` · `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`QT_QPA_PLATFORM=offscreen ctest -R test_output_archived_read -j1` → 100% passed（归档状态列出、冷副本读取与校验、冷副本缺失的 `resource missing`）。
2. B：`ctest -R test_output_export_convert -j1` → 100% passed（三种格式各一条、转换失败的部分成功、无 CRS 时的降级）；`git diff origin/master -- src/cli/cli_commands.cpp` → 无差异。
3. C：`ctest -R 'test_stac_publish|cli_outputs_publish' -j1` → 100% passed（Item 必填字段、相对 href、COG 校验结果、缺 `--dest` 的退出码 = ADR 0211 用法错误码）。
4. D：`ctest -R test_lineage_graph -j1` → 100% passed（四类节点、折叠、点击跳转）；`rg -n 'LineageTab' src/agent/agent_copilot_dock_widget.cpp` → ≥ 1。
5. E：`node --test pi/test/scientific_workflow_compiler_11.test.mjs` → 退出码 0。
6. 一至三期回归 → `ctest -R 'test_output_catalog|test_asset_output_tools|test_mcp_resources|test_results_panel|cli_outputs|test_output_retention' -j1` → 100% passed。
7. 双语与令牌 → `python scripts/check_translation_freshness.py --repo-root .` → PASS；`ctest -R test_theme_selector_parity -j1` → 100% passed。
8. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/outputs-phase4-publish-convert-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-phase4-publish-convert-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-outputs-phase4-publish-convert-202612 -b zcode/outputs-phase4-publish-convert-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/outputs-phase4-publish-convert-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/outputs-phase4-publish-convert-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/outputs-phase4-publish-convert-202612 --title "feat: 产物管理四期——归档产物可读、导出即转换、STAC Item 发布与血缘图视图" --body-file .planning/outputs-phase4-publish-convert-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
