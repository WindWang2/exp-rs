# GOAL — 02 · 增加功能：Data Doctor 面板 · MCP 配方 prompts · 运行时可观测面板 · STAC COG 校验 · sidecar 全覆盖

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/feature-platform-capabilities-202612` (worktree `../exp-rs-feature-platform-capabilities-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（五个工作包按优先级顺序执行；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** 工作包 A：`src/app/dialogs/data_doctor_dialog.{h,cpp}`、`src/app/main_window_docks.cpp`、`src/app/main_window_misc.cpp`、`src/app/CMakeLists.txt`、`src/geospatial/doctor/**`（仅新增 Qt-free 批量诊断 API）；工作包 B：`src/agent/mcp_server.cpp`（仅 `prompts/list`、`prompts/get` 分支）、`src/agent/mcp_server.h`（handler 声明）、`src/agent/harness/recipe_catalog.{h,cpp}`（仅新增只读投影 API）、`pi/exp-rs-spatial.ts`（仅 prompts 映射段）、`pi/test/prompts_bridge.test.mjs`；工作包 C：`src/app/dialogs/runtime_observability_dialog.{h,cpp}`、`src/runtime/observability/**`、`src/runtime/gpu/**`（仅新增只读快照 API）；工作包 D：`src/app/stac_client.{h,cpp}`、`src/app/dialogs/stac_*`、`src/geospatial/cog/**`（仅新增 range 校验入口）；工作包 E：`data/processing/algorithm_meta/**`、`scripts/algorithm_meta/**`、`pi/knowledge/capability-index.md`、`tests/processing/test_algorithm_meta_coverage.cpp`；共用：`resources/translations/*.ts`、`tests/test_data_doctor_*`、`tests/agent/test_mcp_prompts.cpp`、`tests/test_runtime_observability_*`、`tests/test_stac_cog_validation.cpp`、`docs/ui-architecture.md`、`docs/agent/mcp-prompts.md`、`docs/processing/algorithm-meta.md`、`.planning/feature-platform-capabilities-202612/`
> **Read-only:** `src/agent/mcp_server.cpp` 的 `resources/*` 分支（→ track 05）；`src/agent/agent_copilot_dock_widget.*`、`src/agent/spatial_tools/governance_tools.cpp`（→ track 05）；`pi/mcp_bridge.ts`、`pi/knowledge/capability-*.md`（index 除外）、`pi/product-runtime/**`（→ track 03/04）；`src/core`、`src/gui`；`data/processing/toolbox_manifest.json`（分母来源，不改）
> **Baseline captured:** 2026-12-02 · `origin/master` = `c728cf9a` · 11 open PRs #2241–#2252（全部 fix/merge）· 43 open issues

## Mission

开放 PR 全部在修缺陷，平台能力层有五处"内核已有、产品面缺失"的落差，每一处都能用既有内核补齐而不新建执行路径：

- **A Data Doctor 面板**：`src/geospatial/doctor/data_doctor.{h,cpp}` 已有 Qt-free 诊断内核，CLI 有 `env-doctor`（`src/cli/cli_commands.cpp:3270`），但 `rg -l -i 'DataDoctor|data_doctor|geospatial/doctor' src/app src/gui` 为 0——桌面端零入口。
- **B MCP 配方 prompts**：`prompts/list` 返回空数组（`src/agent/mcp_server.cpp:795-799`），而配方层（`src/agent/harness/recipe_catalog.*`）本身就是"任务 → 步骤 → 参数"的模板。
- **C 运行时可观测面板**：GPU plane（`src/runtime/gpu/`）、telemetry + fault registry（`src/runtime/observability/`）、模型会话池统计（`CONTEXT.md` "Model Session Pool"）都有内核，但 `rg -l -i 'telemetry' src/app` 为 0。
- **D STAC COG 校验与预览**：STAC 浏览器在 `src/app/stac_client.*`，COG 校验在 `src/geospatial/cog/`，range cache 在 `src/geospatial/remote/`（ADR 0139），但 `rg -l 'CogValidator|cog::' src/app` 为 0。
- **E 算法 sidecar 全覆盖**：`data/processing/algorithm_meta/` 仅 59 个文件，`pi/README.md` 自述覆盖是增量式。

做完之后：五个工作包各交付可离屏验证的功能 + 双语 + 文档；E 的覆盖率脚本与校验脚本成为本地门禁。预算用尽时按 A→B→C→D→E 的顺序保留已完成项，未完成项整体列入 PR 声明。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline c728cf9a..origin/master` 全文粘入 BASELINE.md。
2. 开放 PR 清单：优先 `gh pr list --state open --limit 50 --json number,title,headRefName,files`；`gh auth status` 失败时改用无认证 REST：`Invoke-RestMethod 'https://api.github.com/repos/WindWang2/exp-rs/pulls?state=open&per_page=100'`。两者都失败 → 记 `UNDETERMINED`，按本地 `git log origin/master` 继续。
3. 与本文 Write scope 逐目录比对每个开放 PR 的改动文件（#2243 改 RemoteMap/WMS 物化可能触及 `stac_*`；#2242 改配方；#2237 已合入配方契约门禁）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1（harness 初始化顺序——投影 API 不得复刻）、§3.4 #43（上游 STAC parser 缺陷，UI 层不重复补偿）、`src/geospatial` 与 dock 相关发现；`docs/ui-architecture.md`、`src/app/design_tokens.h`、`docs/agents/goal-template.md`、`docs/adr/0139-*`、`docs/adr/0130-*`。
5. 接口盘点写入 BASELINE.md：`data_doctor.h` 既有诊断项；`recipe_catalog.h` 参数结构；`src/runtime/observability/*.h`、`gpu/*.h`、`src/operators/framework/model_runtime_registry.h` 的只读接口；`src/geospatial/cog/*.h`、`remote/*.h`、`src/app/stac_client.h`；`src/processing/framework/algorithm_meta_store.{h,cpp}` 解析规则；MCP prompts schema。
6. 落盘 `.planning/feature-platform-capabilities-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/feature-platform-capabilities-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 9 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对五处内核接口与本文 Mission 断言；输出与开放 PR 的重叠）；#2 = Phase 7 对抗审查（线程生命周期、QObject 跨线程、dock 销毁时序、prompts 注入与分页、STAC 网络线程、sidecar 臆造能力）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `docs/ui-architecture.md` 契约 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/feature-platform-capabilities-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；Node 侧 `node --test pi/test/prompts_bridge.test.mjs`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 每个工作包先写离屏/夹具测试 | 1–5 |
| `.agents/skills/codebase-design/SKILL.md` | 面板与内核之间的只读 seam；配方只读投影 | 1–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 03 在 `exp-rs-spatial.ts` 的重叠） | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：诊断项编码沿用 doctor 内核枚举；prompt name 固定 `recipe/<id>`，arguments 来自配方参数声明；COG 徽标状态 `pass / fail(reason) / checking / not-applicable / unreachable`；sidecar 字段以 `algorithm_meta_store` 解析规则为准，`handcrafted_required` 内的算法标 `"authoring": "handcrafted"`。
2. **失败项处置**：某内核接口不存在或非只读 → 该功能面显示"不可用：<原因>"，不新增采集；某算法参数定义在仓库内找不到 → sidecar 标 `"coverage": "partial"` 并单列；STAC range 请求失败 → `unreachable`。
3. **命名/编号**：类 `DataDoctorDialog`、`RuntimeObservabilityDialog`；dock objectName `DataDoctorDock`、`RuntimeObservabilityDock`；桥接工具 `exprs_list_prompts` / `exprs_get_prompt`；脚本 `scripts/algorithm_meta/coverage.py`、`validate.py`；设计令牌只用 `SicnuUi::Tokens`。
4. **资源与超时**：诊断单次 ≤ 30 s 可取消；可观测面板轮询 1000 ms、隐藏即停；STAC 并发校验 ≤ 4、单资产 ≤ 20 s；`prompts/list` 单页 ≤ 100、单条渲染 ≤ 64 KiB；sidecar 每批 ≤ 12 个。
5. **对外动作**：对 origin 只读 `git fetch`；push 仅在 runbook 第 8 步；STAC 测试只用本地 HTTP 夹具；修复动作只经 Task Center。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；`resources/*` 交 05，`mcp_bridge.ts` 交 03。
7. **依赖新增**：不新增第三方依赖；脚本只用 Python 标准库。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| doctor 内核存在、GUI 零引用 | `ls src/geospatial/doctor`；`rg -l -i 'DataDoctor\|data_doctor\|geospatial/doctor' src/app src/gui` → 0；CLI `src/cli/cli_commands.cpp:3270` |
| `prompts/list` 返回空 | `src/agent/mcp_server.cpp:795-799` |
| 可观测内核存在、GUI 零引用 | `CLAUDE.md` "src/runtime/"; `rg -l -i 'telemetry' src/app` → 0；`CONTEXT.md` "Model Session Pool" |
| COG 未接 UI | `rg -l 'CogValidator\|cog::' src/app` → 0；`CLAUDE.md` "COG validation (`cog/`)… remote fetch + range cache (`remote/`, ADR 0139)" |
| sidecar 59 个、覆盖增量式 | `ls data/processing/algorithm_meta/*.json \| wc -l` → 59；`pi/README.md` "coverage is incremental" |
| 桥接自持 transport | `pi/README.md` "The extension still owns this stdio transport" |
| UI 契约与令牌 | `docs/ui-architecture.md`；`src/app/design_tokens.h`（`test_theme_selector_parity`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | Data Doctor 面板 | `runBatch()` Qt-free 批量诊断；`DataDoctorDialog`（输入 → 发现表 → 修复动作经 Task Center）；dock 注册；离屏测试 |
| B | MCP 配方 prompts | `recipe_catalog` 只读投影；`prompts/list`（分页）、`prompts/get`（校验/渲染/上限/错误码）；桥接映射；`docs/agent/mcp-prompts.md` |
| C | 运行时可观测面板 | 只读快照 API（若缺）；`RuntimeObservabilityDialog` 四分区（GPU / 会话池 / `agent.run.metrics` / 故障登记）；离屏测试 |
| D | STAC COG 校验与预览 | range 校验入口；徽标列 + 预览按钮；并发/取消/缓存；本地 HTTP 夹具测试 |
| E | sidecar 全覆盖 | `coverage.py` / `validate.py`；按类别补齐至 100%；C++ 覆盖率测试；`capability-index.md` 再生；`docs/processing/algorithm-meta.md` |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 五处接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 64 |
| 2 | 工作包 B | 56 |
| 3 | 工作包 C | 56 |
| 4 | 工作包 D | 50 |
| 5 | 工作包 E | 50 |
| 6 | 测试 + 文档（`docs/ui-architecture.md`、CHANGELOG）+ 认证 | 18 |
| 7 | 交叉复核（3 只读子代理） | 20 |
| 8 | 复核发现修复 | 12 |
| 9 | Rebase + docs 同步 + PR | 12 |

## Required planning files

`.planning/feature-platform-capabilities-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md` · `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。按需追加：`CAPABILITY_MATRIX.md`（功能 × 准入面：GUI / MCP / Pi 桥接 / CLI）。

## Completion gate

1. A：`rg -n 'DataDoctorDock' src/app/main_window_docks.cpp` → ≥ 1；`QT_QPA_PLATFORM=offscreen ctest -R test_data_doctor -j1` → 100% passed。
2. B：`ctest -R test_mcp_prompts -j1` → 100% passed（含未知 name `-32602`、messages 不含本机路径/凭据）；`node --test pi/test/prompts_bridge.test.mjs` → 退出码 0。
3. C：`ctest -R test_runtime_observability_dialog -j1` → 100% passed；面板源码无写操作（`rg -n -i 'clear\|remove\|delete\|reset' src/app/dialogs/runtime_observability_dialog.cpp` → 0 或逐条说明）。
4. D：`ctest -R test_stac_cog_validation -j1` → 100% passed（四种徽标状态各一条断言）。
5. E：`python scripts/algorithm_meta/coverage.py --root . --json` → `"missing": []`；`python scripts/algorithm_meta/validate.py --root . --require-handcrafted` → 退出码 0；`ctest -R test_algorithm_meta_coverage -j1` → 100% passed。
6. 双语与令牌：Phase 0 定位的翻译新鲜度测试 + `ctest -R test_theme_selector_parity -j1` → 100% passed。
7. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/feature-platform-capabilities-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/feature-platform-capabilities-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-feature-platform-capabilities-202612 -b zcode/feature-platform-capabilities-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/feature-platform-capabilities-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/feature-platform-capabilities-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/feature-platform-capabilities-202612 --title "feat: Data Doctor 面板、MCP 配方 prompts、运行时可观测面板、STAC COG 校验与 sidecar 全覆盖" --body-file .planning/feature-platform-capabilities-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
