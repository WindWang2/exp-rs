# GOAL — 02 · 增加功能（二期）：Data Doctor 批量体检与 CLI · 可观测导出与告警 · STAC 批量校验 · prompts 参数 schema · 体检报告导出

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/feature-platform-capabilities-phase2-202612` (worktree `../exp-rs-feature-platform-capabilities-phase2-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（五个工作包按优先级顺序执行；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/app/dialogs/data_doctor_dialog.{h,cpp}`、`src/geospatial/doctor/**`（批量队列、报告渲染、审计钩子）、`src/cli/cli_commands.cpp`（仅一个 `data-doctor` 分发分支）、`src/cli/data_doctor_commands.{h,cpp}`（新）、`src/app/dialogs/runtime_observability_dialog.{h,cpp}`、`src/runtime/observability/**`（仅新增导出与阈值评估的只读 API）、`src/app/stac_client.{h,cpp}`、`src/app/dialogs/stac_*`、`src/geospatial/cog/**`（仅新增批量入口）、`src/agent/mcp_server.cpp`（仅 `prompts/get` 分支的 schema 返回与 `prompts/list` 的本地化字段）、`src/agent/harness/recipe_catalog.{h,cpp}`（仅新增参数 schema 投影）、`pi/exp-rs-spatial.ts`（仅 prompts 工具的 schema 描述段）、`tests/**`（对应测试与注册）、`resources/translations/*.ts`、`docs/ui-architecture.md`、`docs/cli/data-doctor.md`（新）、`.planning/feature-platform-capabilities-phase2-202612/`
> **Read-only:** `src/agent/mcp_server.cpp` 的 `resources/*` 分支（→ track 05）；`pi/mcp_bridge.ts`（→ 03 与开放 PR #2262）；`src/agent/agent_copilot_dock_widget.*`（→ 05）；`src/core`、`src/gui`；`src/runtime/gpu/**`、`src/operators/framework/model_runtime_registry.*`（只调用）
> **Baseline captured:** 2026-12-08 · `origin/master` = `2ce21996` · 3 open PRs #2262–#2264（stacked issues sweep）· 35 open issues

## Mission

上一波（#2253）把五处"内核已有、产品面缺失"补齐了：Data Doctor 面板（`DataDoctorDock`）、MCP 配方 prompts（`prompts/list` / `prompts/get`）、运行时可观测面板（`RuntimeObservabilityDock`）、STAC 浏览器 COG 徽标与预览、算法 sidecar 覆盖。它们都是**第一版**：单次诊断、单次校验、只读展示、无参数 schema、无导出。其 PR_BODY 记录两份审查共 P1×3 / P2×6 / P3×12，"P2/P3 fixed or justified"——被 justify 而未做的项，正是二期的需求来源（Phase 0 从 `.planning/feature-platform-capabilities-202612/REVIEW_LOG.md` 与 `DECISIONS.md` 提取）。

具体缺口（已核验）：Data Doctor 只能对当前选中图层单次体检，没有批量队列、没有报告导出，CLI 侧只有 `env-doctor`（`src/cli/cli_commands.cpp` 中 `command == "env-doctor"`），没有 `data-doctor` 命令；可观测面板只读不导出、没有阈值告警；STAC COG 徽标逐资产点击校验，没有"校验整个 Item / 整页"与结果导出；`prompts/get` 接受参数但不返回 arguments 的 JSON schema，桥接侧模型只能靠描述文字猜参数形态。

做完之后：Data Doctor 支持多输入批量体检（并发 ≤ 2、可取消）、体检报告导出（JSON + HTML）、修复动作审计记录，并新增 CLI `data-doctor run <path…> --json`（ADR 0177 退出码）；可观测面板新增指标导出（CSV/JSON，最近 N 条）与阈值告警（GPU 会话池耗尽、fault registry 新增 → 状态栏通知，阈值可配）；STAC 浏览器支持整 Item / 整页批量 COG 校验（并发 ≤ 4）与结果导出（JSON）；`prompts/get` 返回 `arguments[].schema`，`prompts/list` 增加 `zh/en` 描述字段，桥接工具描述携带 schema；全部双语、离屏可测。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 2ce21996..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；仍失败才改用无认证 REST（`Invoke-RestMethod 'https://api.github.com/repos/WindWang2/exp-rs/pulls?state=open&per_page=100'`）。两者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 清单与文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）：#2262/#2263/#2264 触及的本文 Write scope 文件一律剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.4 #43（上游 STAC parser 缺陷，UI 层不重复补偿）、`review/r6/census-vocabulary.md`；`docs/ui-architecture.md`、`src/app/design_tokens.h`、`docs/agents/goal-template.md`、`docs/adr/0177-cli-error-contract-vs-agent-envelope-adapter.md`（退出码表粘入 BASELINE.md）。
5. 二期需求来源：读 `.planning/feature-platform-capabilities-202612/{REVIEW_LOG.md,DECISIONS.md,EVIDENCE.md}`，把 `justified` / `deferred` / `OUT_OF_SCOPE` 条目逐条列入 BASELINE.md 并归入工作包 A–E（归不进的记 OUT_OF_SCOPE）。
6. 接口盘点：`data_doctor.h` 的 `runBatch` 签名与 Finding 结构；`runtime_observability_dialog.cpp` 的快照来源；`stac_client.h` 的校验队列 API；`mcp_server.cpp` 的 `prompts/get` 渲染函数；`recipe_catalog.h` 的参数声明结构；记入 BASELINE.md。
7. 落盘 `.planning/feature-platform-capabilities-phase2-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/feature-platform-capabilities-phase2-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 9 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对一期 REVIEW_LOG 的 justified 项与本文工作包的对应；输出与开放 PR 的重叠）；#2 = Phase 7 对抗审查（批量并发的取消与线程生命周期、报告渲染的注入（HTML 转义）、CLI 路径包含、告警阈值边界、schema 投影与真实参数定义一致性）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `docs/ui-architecture.md` + ADR 0177 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/feature-platform-capabilities-phase2-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；CLI 子进程测试沿用 `tests/cli_outputs.py` 范式（`tests/cli_data_doctor.py`）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 每个工作包先写离屏/夹具/子进程测试 | 1–5 |
| `.agents/skills/codebase-design/SKILL.md` | 批量队列与报告渲染作为 Qt-free 核心；面板/CLI 只做薄适配 | 1–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：体检报告 schema `sicnu.doctor-report/1`（inputs[]、findings[]、summary、generatedAt 为 epoch 毫秒）；CLI 退出码与 JSON envelope 以 ADR 0177 为准；告警阈值默认：GPU 会话池占用 ≥ 90%、fault registry 60 s 内新增 ≥ 5 条；阈值与导出路径持久化到 `preferences/observability/*`。
2. **失败项处置**：批量体检中单个输入失败 → 该输入记 error 级发现，继续其它输入；STAC 批量校验单资产超时 → `unreachable`，不阻塞其它；HTML 报告渲染对发现文本一律转义；某 justified 项需要改动一期写范围外的文件 → 记 OUT_OF_SCOPE。
3. **命名/编号**：CLI 命令 `data-doctor run|report`（实现文件 `src/cli/data_doctor_commands.{h,cpp}`）；导出 `observability_export.{h,cpp}`（Qt-free）；CTest 名 `test_data_doctor_batch`、`test_observability_export`、`test_stac_cog_batch`、`test_mcp_prompts_schema`、`cli_data_doctor`；设计令牌只用 `SicnuUi::Tokens`。
4. **资源与超时**：批量体检并发 ≤ 2、单输入 ≤ 30 s；STAC 批量并发 ≤ 4、单资产 ≤ 20 s；导出 ≤ 10,000 条记录；CLI 单次 ≤ 120 s。
5. **对外动作**：对 origin 只读 `git fetch`；push 仅在 runbook 第 8 步；STAC 测试只用本地 HTTP 夹具；修复动作只经 Task Center 并写审计记录。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 一期五项功能已合入 | `git log --merges --oneline c728cf9a..origin/master` → `Merge PR #2253 from zcode/feature-platform-capabilities-202612`；`rg -n 'DataDoctorDock\|RuntimeObservabilityDock' src/app/main_window_docks.cpp` 各 1 命中；`rg -c 'prompts/get' src/agent/mcp_server.cpp` → 6 |
| 一期审查有 justified 项 | `.planning/feature-platform-capabilities-202612/PR_BODY.md` "Review" 节：P1=2/1、P2=3/3、P3=7/5，"P2/P3 fixed or justified" |
| Data Doctor 无 CLI 面 | `src/cli/cli_commands.cpp` 分发表只有 `env-doctor`；无 `data-doctor` |
| 可观测面板为只读展示 | 一期 GOAL 约束："面板无任何写操作"、"不提供清除故障按钮"（`.planning/feature-platform-capabilities-202612/GOAL.md`） |
| STAC 校验为逐资产 | 一期 GOAL 工作包 B："徽标列 + 预览按钮"，并发 ≤ 4 为点击触发 |
| `prompts/get` 不返回参数 schema | 一期 GOAL 工作包 B 只定义 name/description/arguments 列表与渲染，未定义 schema 投影 |
| 上游 STAC parser 缺陷不在 UI 层补偿 | `review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.4 #43 |
| 清扫 PR 与本文重叠点 | `gh pr view 2262 --json files` 含 `pi/mcp_bridge.ts`（本 track 不改该文件） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | Data Doctor 二期 | 批量体检队列（并发 ≤ 2、取消）；报告导出 JSON/HTML（转义）；修复动作审计记录；`test_data_doctor_batch` |
| B | CLI `data-doctor` | `run <path…> --json`、`report <in> --format html\|json --out <path>`；ADR 0177 退出码；`tests/cli_data_doctor.py`；`docs/cli/data-doctor.md` |
| C | 可观测二期 | 指标导出 CSV/JSON（最近 N 条）；阈值评估（Qt-free）+ 状态栏通知 + 偏好页三项；`test_observability_export` |
| D | STAC 批量校验 | 整 Item / 整页批量校验、进度与取消、结果导出 JSON、缓存沿用；`test_stac_cog_batch`（本地 HTTP 夹具） |
| E | prompts 参数 schema | `recipe_catalog` 参数 schema 投影；`prompts/get` 返回 `arguments[].schema`；`prompts/list` 本地化描述；桥接描述携带 schema；`test_mcp_prompts_schema` |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + justified 项提取 + 接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 66 |
| 2 | 工作包 B | 58 |
| 3 | 工作包 C | 56 |
| 4 | 工作包 D | 54 |
| 5 | 工作包 E | 52 |
| 6 | 测试 + 文档（`docs/ui-architecture.md`、CHANGELOG）+ 认证 | 20 |
| 7 | 交叉复核（3 只读子代理） | 18 |
| 8 | 复核发现修复 | 8 |
| 9 | Rebase + docs 同步 + PR | 6 |

## Required planning files

`.planning/feature-platform-capabilities-phase2-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 justified 项 → 工作包映射表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`QT_QPA_PLATFORM=offscreen ctest -R test_data_doctor_batch -j1` → 100% passed（多输入、单输入失败不影响其它、取消、报告转义）。
2. B：`ctest -R cli_data_doctor -j1` → 100% passed（`run --json` 非空、缺参退出码 = ADR 0177 用法错误码）；`git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` ≤ 15。
3. C：`ctest -R test_observability_export -j1` → 100% passed（导出 N 条、阈值触发/不触发各一条）；面板仍无写操作（`rg -n -i 'clear|remove|delete|reset' src/app/dialogs/runtime_observability_dialog.cpp` → 0 或逐条说明）。
4. D：`ctest -R test_stac_cog_batch -j1` → 100% passed（整 Item 批量、取消、导出）。
5. E：`ctest -R test_mcp_prompts_schema -j1` → 100% passed（`arguments[].schema` 存在且与配方参数声明一致）；`node --test pi/test/prompts_bridge.test.mjs` → 退出码 0。
6. 一期回归不受影响 → `ctest -R 'test_data_doctor|test_runtime_observability|test_stac_cog|test_mcp_prompts' -j1` → 100% passed。
7. 双语与令牌：Phase 0 定位的翻译新鲜度测试（`python scripts/check_translation_freshness.py --repo-root .`）+ `ctest -R test_theme_selector_parity -j1` → 100% passed。
8. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/feature-platform-capabilities-phase2-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/feature-platform-capabilities-phase2-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-feature-platform-capabilities-phase2-202612 -b zcode/feature-platform-capabilities-phase2-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/feature-platform-capabilities-phase2-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/feature-platform-capabilities-phase2-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/feature-platform-capabilities-phase2-202612 --title "feat: Data Doctor 批量体检与 CLI、可观测导出与告警、STAC 批量 COG 校验、prompts 参数 schema" --body-file .planning/feature-platform-capabilities-phase2-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
