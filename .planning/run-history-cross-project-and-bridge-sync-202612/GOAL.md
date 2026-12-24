# GOAL — 05 · 运行历史与 Pi 收口：跨项目运行历史 · 运行记录导出与清理 · 桥接侧对齐 Pi 1.11.0 · 本地一键门禁

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/run-history-cross-project-and-bridge-sync-202612` (worktree `../exp-rs-run-history-cross-project-and-bridge-sync-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 产出一键本地门禁脚本，供后续所有 track 在提 PR 前运行。
> **Write scope:** `src/app/dialogs/run_history_dialog.{h,cpp}`、`src/app/run_history/**`（若该目录不存在则新建模型与代理文件）、`src/app/main_window_docks.cpp`（仅"全部项目"视图开关的接线；若该文件在开放 PR 内则列为后续项）；`src/processing/framework/run_record_store.{h,cpp}`（仅新增只读聚合入口与导出/清理方法；**不改**既有 `list` / `find` / `pin` / `counts` 的签名）；`src/cli/history_commands.{h,cpp}`（`history export` / `history prune`；`src/cli/cli_commands.cpp` 的分发分支不在本 track 改——该文件在开放 PR 内，接线列为后续项）；`src/processing/framework/run_record_export.{h,cpp}`（新，Qt-free：导出格式与清理计划）；`pi/package.json`（devDependency 升 1.11.0）、`pi/package-lock.json`（新或更新）、`pi/test/**`（版本断言与 1.11.0 下的 e2e；新增用例命名 `r44_*`）、`pi/README.md`（仅"与 Pi 1.11.0 的兼容性"一节）、`pi/roles/README.md`（仅在断链时修正）；`scripts/local-gate.sh`（新：一键本地门禁）；`tests/test_run_history_cross_project.cpp`、`tests/test_run_record_export.cpp`、`tests/cli_history_export.py`（新）与 `tests/CMakeLists.txt` 的注册行；`resources/translations/*.ts`；`docs/cli/history.md`、`docs/ui-architecture.md`（运行历史条目）、`docs/adr/0213-run-history-record.md`（**只在其被开放 PR #2867 持有的改动合入后**追加"跨项目视图"一节；未合入时把该节写进 `docs/adr/README.md` 的待办并在 PR_BODY 注明）；`.planning/run-history-cross-project-and-bridge-sync-202612/`
> **Read-only:** 8 条开放 PR 改动的全部文件（Phase 0 取清单）——特别是 `src/agent/mcp_server.cpp`、`src/cli/cli_commands.cpp`、`src/processing/framework/run_record_store.cpp`（#2863）、`pi/product-runtime/**`、`vendor/pi/**`、`src/agent/runtime/pi_process.cpp`（#2868）；`.github/workflows/**`；`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`（除非 1.11.0 下的 e2e 失败且根因在扩展侧——此时只做最小修正并逐条记录）；`src/app/main_window_project.cpp`
> **Baseline captured:** 2026-12-24 · `origin/master` = `8de0c23f4`（2026-12-22）· open PRs 8 · `pi/package.json` devDependency 钉 `@earendil-works/pi-coding-agent@1.10.0` · npm latest 1.11.0

## Mission

运行历史中心（#2742，第五波）把跨会话的运行记录、面板、一键重跑和 CLI `history` 带进了主干，但它当时如实留下四处边界：运行记录按项目分册存储（每个项目的治理 DB 一册，单册上限 10,000 条），**没有跨项目聚合视图**；**没有导出与清理的产品面**；CLI 发起的 pipeline 步骤记为 surface `gui`；MCP server 进程内的记录只在会话内可见。后两处已由第六波的 #2867 处理（开放中，并改动了 `cli_commands.cpp`、`mcp_server.cpp`、`run_record_store.cpp`）。本 track 接手前两处——它们不在任何开放 PR 的范围内。

Pi 一侧还有两件收尾。产品运行时已随 #2868 升到 1.11.0，但外部桥接（ADR 0122，`pi/exp-rs-spatial.ts` + `mcp_bridge.ts`）的测试对端仍钉在 `pi/package.json` 的 `1.10.0`——#2868 的 PR_BODY 明确把它记为 OUT_OF_SCOPE（"桥接为外部 Pi 扩展，与产品运行时解耦，写范围只读"）。另外，#2868 还留下一项"合并后"的后续：`pi/product-runtime/test/model-runtime-lifecycle.test.mjs` 应纳入常规测试列表，而按本波的 No CI 口径它不能靠工作流来保证——需要一个**本地一键门禁**让"提 PR 前跑齐本机能跑的检查"成为一条命令。

做完之后：运行历史面板新增"全部项目"视图（只读聚合各项目治理 DB 中的运行记录：按时间排序、筛选、跳转到所属项目；不改写任何项目的数据库）；运行记录可导出为 CSV / JSON（脱敏：参数摘要中的路径只保留文件名），可按条件生成清理计划并经确认执行（固定的不清理）；CLI `history export` / `history prune --dry-run`（ADR 0211 退出码）；桥接测试对端升到 1.11.0 并在隔离的 `PI_CODING_AGENT_DIR` 下重新通过 e2e 与漂移守卫；`scripts/local-gate.sh` 把本机能跑的门禁（配置与构建受影响目标、定向测试、Node 套件、翻译新鲜度、不可判定词与 `.github` 零改动断言）串成一条命令。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`，路径并集列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表。本文 Write scope 与之重叠的文件（`run_record_store.cpp`、`cli_commands.cpp`、`docs/adr/0213-run-history-record.md`、可能的 `main_window_docks.cpp`）按头文件约定处理：本 track 新增的聚合、导出与清理方法**优先放在新文件** `run_record_export.{h,cpp}`，只在 `run_record_store.h` 追加声明；`.cpp` 的实现若必须落在被持有的文件里，则改为后续项并记 DECISIONS.md。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`.planning/feature-run-history-center-202612/{PR_BODY.md,DECISIONS.md}`（"未完成工作包"与 OUT_OF_SCOPE 四项、store 的分册设计）；`docs/adr/0213-run-history-record.md`；`.planning/pi-sdk-1-11-and-probe-readiness-202612/PR_BODY.md`（若该 track 的 PR 正文已落盘；否则读 PR #2868 正文）中桥接侧 OUT_OF_SCOPE 与 Follow-up 两项；`docs/adr/0122-pi-spatial-intelligence-layer.md`、`pi/README.md`。
5. 接口盘点写入 BASELINE.md：`run_record_store.h` 的公开接口（`open` / `openReadOnly` / `list` / `find` / `pin` / `unpin` / `counts`，`kMaxRecords = 10000`）与 `RunRecordFilter` 字段；治理 DB 的路径解析方式（`WorkspaceService` 或 store path provider）与"最近工程"列表（`src/app/session/recent_projects.*`，可作为跨项目枚举的来源）；`run_history_dialog` 的模型与代理结构；`src/cli/history_commands.{h,cpp}` 的现有命令与参数解析范式。
6. 桥接侧现状写入 BASELINE.md：`pi/package.json` 的 devDependency；`npm view @earendil-works/pi-coding-agent@1.11.0 dist.integrity`；现有 e2e 用例（`pi/test/r4*_*.test.mjs`、`r25_c_e2e_real_host`、`r30_t05_e2e_real_host`）所依赖的 CLI 行为。
7. 落盘 `.planning/run-history-cross-project-and-bridge-sync-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/run-history-cross-project-and-bridge-sync-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对运行记录的存储分册方式、桥接侧现状与开放 PR 的交集）；#2 = Phase 6 对抗审查（P0/P1：跨项目聚合是否可能写坏任一项目数据库或在其损坏时崩溃、导出内容的敏感路径脱敏、清理是否可能删除固定记录、桥接升级是否改变了工具名或协议行为、本地门禁是否存在"空选择即通过"）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 0211 + ADR 0213 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/run-history-cross-project-and-bridge-sync-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 本地门禁脚本内部的构建与测试同样遵守本条。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；Node 侧 `node --test pi/test/*.test.mjs`（`--test-concurrency=1`）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 聚合、导出、清理与桥接版本断言先写失败用例 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 导出与清理计划作为 Qt-free 深模块；聚合只读 | 1–2 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：运行记录 schema 沿用 `sicnu.run-record/1`；导出 schema `sicnu.run-history-export/1`（CSV 与 JSON 同源，字段 = 记录字段，路径类值只保留文件名）；清理计划 schema `sicnu.run-history-prune-plan/1`（保留固定记录；默认只清理超过 N 天且未固定的记录，N 默认 90）；桥接版本来源 = npm registry `dist-tags.latest`（记录 1.11.0 的 `dist.integrity`）。
2. **失败项处置**：某项目的治理 DB 损坏或版本较新 → 跨项目视图跳过该册并在界面标注"不可读"，不中断其它册；清理执行中某册失败 → 该册回滚并记录，其它册照常；1.11.0 下桥接 e2e 失败且根因在扩展自身 → 最小修正并逐条记录"旧行为 / 新行为 / 依据"；根因在 `--mcp` 服务端 → 记 OUT_OF_SCOPE 不改；本地门禁的某项检查在宿主上不可用（如缺 Node）→ 该项标 `not-executed` 且整体退出码不变，但必须在输出中单列。
3. **命名/编号**：类 `RunHistoryAggregateModel`（或并入既有模型）、`RunRecordExport`；CLI `history export --format csv|json --out <path>`、`history prune --older-than <days> --dry-run`；脚本 `scripts/local-gate.sh`（`--fast` / `--full`，退出码 0 全过、1 有失败、2 用法错误）；新测试 `tests/test_run_history_cross_project.cpp`、`tests/test_run_record_export.cpp`、`tests/cli_history_export.py`、`pi/test/r44_c_e2e_pi_1_11.test.mjs`；不新增 ADR 号（只追加 0213 的一节）。
4. **资源与超时**：跨项目聚合单次 ≤ 2 s（≤ 30 册、每册取最近 1,000 条）；导出 ≤ 50,000 行、≤ 30 s；清理 dry-run ≤ 5 s；本地门禁 `--fast` ≤ 20 分钟。
5. **对外动作**：跨项目视图只以只读方式打开各册数据库；清理必须经确认（CLI 默认 dry-run，执行需显式 `--apply`）；导出文件只写到用户显式给出的路径；桥接 e2e 使用隔离的临时 `PI_CODING_AGENT_DIR`，不写入用户级 `~/.pi`；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（CLI 分发接线若被开放 PR 持有、桥接的 HTTP 客户端、Pi 默认后端切换）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：仅桥接测试对端升一个精确版本；产品运行时不新增依赖；不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 运行历史已落地但按项目分册 | `src/processing/framework/run_record_store.h`：`static constexpr long long kMaxRecords = 10000;`、`open` / `openReadOnly` / `list` / `find` / `pin` / `unpin` / `counts`；`.planning/feature-run-history-center-202612/PR_BODY.md`「OUT_OF_SCOPE」："运行记录的导出/清理 UI（store 已有 10k 滚动上限与固定豁免）"、"跨项目运行记录聚合视图（store 按项目治理 DB 分册）" |
| 跨项目视图与导出/清理在主干上不存在 | `git grep -l -i -E 'crossProject\|cross_project\|allProjects.*history' origin/master -- src/app src/processing/framework` → 0 文件；`exportRuns\|clearHistory\|purgeHistory` → 0 文件 |
| 后两处偏差已由开放 PR 处理 | `.planning/feature-run-history-center-202612/PR_BODY.md`「未完成工作包」：CLI pipeline 步骤的 surface、MCP 进程跨会话持久化；PR #2867 的文件含 `src/agent/mcp_server.cpp`、`src/workflow/workflow_run_coordinator.*`、`tests/test_processing_ocr_p1_surface.cpp`、`tests/test_agent_ocr_p1_mcp_persist.cpp` |
| 桥接测试对端仍钉 1.10.0 | `git show origin/master:pi/package.json` → `"devDependencies": { "@earendil-works/pi-coding-agent": "1.10.0" }`；产品运行时由 PR #2868 升到 1.11.0（`vendor/pi/*1.11.0*`、`pi/product-runtime/version.mjs` 在其文件清单内） |
| #2868 留下的后续项 | PR #2868「未完成项清单」："桥接侧 devDependency（pi/package.json）保持 1.10.0…记 OUT_OF_SCOPE"；"Follow-up（合并后）：`model-runtime-lifecycle.test.mjs` 应加入 … `node --test` 列表（本 track 禁改 `.github/**`）" |
| npm 最新 1.11.0 | npm registry `dist-tags.latest = 1.11.0`（2026-12-21） |
| 仓库没有本地一键门禁 | `git ls-tree -r --name-only origin/master -- scripts` 中无 `ci-local` / `local-gate` 一类脚本；仅有 `scripts/dev/preflight.py`（只读巡检） |
| 运行历史面板文件不被开放 PR 持有 | `src/app/dialogs/run_history_dialog.{h,cpp}`、`src/processing/framework/run_record_store.h` 不在 8 条开放 PR 文件并集内；`run_record_store.cpp`、`src/cli/cli_commands.cpp`、`docs/adr/0213-run-history-record.md` 在并集内 |
| ADR 0213 撞号 | `git ls-tree --name-only origin/master docs/adr/ \| grep -c '0213-'` → 2（`0213-run-history-record.md`、`0213-session-resilience.md`）；重命名会波及互引，留待人工处置 |
| CLI 错误契约 | `docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md` |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 跨项目运行历史视图 | 只读聚合各项目治理 DB（来源 = 最近工程列表）；"全部项目"开关；排序、筛选、跳转所属项目；损坏册跳过并标注；`test_run_history_cross_project` |
| B | 运行记录导出与清理 | `RunRecordExport`（CSV / JSON，脱敏）；清理计划（固定不清理、默认 90 天）与确认执行；面板导出/清理入口；CLI `history export` / `history prune`（实现文件，分发接线视开放 PR 而定）；`test_run_record_export`、`cli_history_export` |
| C | 桥接侧对齐 1.11.0 | `pi/package.json` devDependency → 1.11.0；隔离目录下的 e2e（`r44_*`）与漂移守卫复跑；`model-runtime-lifecycle.test.mjs` 纳入本地 `node --test` 列表（经本地门禁保证）；README 兼容性一节 |
| D | 本地一键门禁 | `scripts/local-gate.sh --fast`：配置、构建受影响目标、定向测试、Node 套件、翻译新鲜度、不可判定词、`.github` 零改动断言；空选择拒绝通过；用法说明写入 `docs/agents/goal-template.md` 的 runbook 提示处（仅一句引用） |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 接口盘点 + 桥接现状 + 开放 PR 交集 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A | 66 |
| 2 | 工作包 B | 74 |
| 3 | 工作包 C | 52 |
| 4 | 工作包 D | 44 |
| 5 | 测试收口 + 文档 + 认证（以 `scripts/local-gate.sh --fast` 自检收尾） | 24 |
| 6 | 交叉复核（3 只读子代理） | 12 |
| 7 | 复核发现修复 + Rebase + PR | 10 |

## Required planning files

`.planning/run-history-cross-project-and-bridge-sync-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含接口盘点表、`OWNED_BY_OPEN_PR` 表、桥接现状表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`QT_QPA_PLATFORM=offscreen ctest -R test_run_history_cross_project -j1` → 100% passed（多册聚合按时间排序、筛选、跳转；损坏册被跳过且其它册仍可读；聚合过程不写入任何册）。
2. B：`ctest -R 'test_run_record_export|cli_history_export' -j1` → 100% passed（两种格式导出一致、路径脱敏、清理计划不包含固定记录、dry-run 不删除任何记录）。
3. C：`node --test --test-concurrency=1 pi/test/r44_c_e2e_pi_1_11.test.mjs` → 退出码 0；`node --test pi/test/no_drift.test.mjs` → 退出码 0；`rg -n '"@earendil-works/pi-coding-agent": "1.11.0"' pi/package.json` → 1 命中。
4. D：`bash scripts/local-gate.sh --fast` → 退出码 0；空选择拒绝通过 → `bash scripts/local-gate.sh --fast --tests '__no_such_test__'` → 非 0 退出码并输出"空选择"。
5. 既有运行历史回归不受影响 → `ctest -R 'test_run_record|test_run_history|test_run_rerun' -j1` → 100% passed（既有失败逐条标注归属）。
6. 双语与令牌 → `python scripts/check_translation_freshness.py --repo-root .` → PASS；`ctest -R test_theme_selector_parity -j1` → 100% passed。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」并列出"后续项"节；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/run-history-cross-project-and-bridge-sync-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/run-history-cross-project-and-bridge-sync-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-run-history-cross-project-and-bridge-sync-202612 -b zcode/run-history-cross-project-and-bridge-sync-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/run-history-cross-project-and-bridge-sync-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md；随后运行 `bash scripts/local-gate.sh --fast` 并把输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/run-history-cross-project-and-bridge-sync-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/run-history-cross-project-and-bridge-sync-202612 --title "feat: 跨项目运行历史、运行记录导出与清理、桥接侧对齐 Pi 1.11.0 与本地一键门禁" --body-file .planning/run-history-cross-project-and-bridge-sync-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、1.11.0 的测试对端无法获取）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
