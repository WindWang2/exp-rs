# GOAL — 03 · 基础完善：全量套件残余清零 · 5 个基线红测试目标 · 3 条范围外 P1 · 嵌入 Python 构建线

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/foundation-residual-red-zero-202612` (worktree `../exp-rs-foundation-residual-red-zero-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 这是一个**封闭清单**的循环：清单 = 下列 11 项已知残余，按工作包分组逐项处置；**只在收尾时跑一次全量快速套件**（用于确认"残余清零"），其余验证一律是定向测试。
> **Write scope:** A 组（5 个基线红目标）：`tests/test_m2_dialog_stress.cpp`、`tests/test_batch_processing_dialog.cpp`、`tests/test_edit_roi_semantics.cpp`、`tests/test_mission_runtime_parity.cpp`、`tests/test_obia_main_window.cpp`、`tests/CMakeLists.txt`（仅这些目标的源列表与链接行）；这些测试所验证的产品缺陷所在文件（仅当修复 ≤ 40 行且不在其它并行 track 的写范围内——`src/processing/CMakeLists.txt`、`src/app/CMakeLists.txt`、`cmake/SicnuDomains.cmake` → 02；`src/operators/**`、`src/processing/**` 中的 include 与接口声明 → 01；`pi/exp-rs-spatial.ts`、`pi/README.md` → 06）；B 组（3 条 P1）：`src/python/qgis_python.cpp`（仅第 827 行的 `Qt::ConvertInvalidToNull` 一处）、`tests/CMakeLists.txt` 中 `if(SICNU_EMBED_PYTHON)` 内的 6 个嵌入 lane 目标（建立 `test_fixture_python_host` 并改为链接）、`tests/test_build_wiring_drift.cpp`（仅 Rule 11 的标识符归属与 helper 位置参数、Rule 13 的显式 moc 识别）、`scripts/dev/test_build_debt.py`（新增 `--allowlist` 已登记豁免机制）；C 组（3 项）：`data/labs/lab14_cartographic_mapping.labspec.json`（或 Phase 0 定位到的源规格）与 `src/recipes/recipe_compiler.cpp`（仅 preflight 并入逻辑与去重一处）、`data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json`（经编译器再生成，不手改）、`tests/test_buildci_swarm_w6b_01.cpp`（仅在确认契约后对齐）；`src/execution/execution_id.h`（仅移除对 `<QString>` 的依赖或自带包含路径）、`tests/test_gdal_errors.cpp`（仅以 `QTemporaryDir` 取代 `QDir::current()` 路径）；`tests/test_network_probe.cpp`（新增"真 fetcher 打 loopback"一例）；`docs/development/master-residuals.md`（处置台账）；`.planning/foundation-residual-red-zero-202612/`
> **Read-only:** `.github/workflows/**`；`pi/**`（除 06 负责的文件）；`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码；`src/platform/**`、`src/verify/**`、`src/verification/**`（→ 01）；`cmake/modules.json`、`cmake/SicnuModules.cmake`、`cmake/SicnuFeatureFlags.cmake`（→ 02）；`src/experiment/benchmark_runner.cpp`（词表语义已由 #2883 裁决并修复，本 track 只运行其测试）
> **Baseline captured:** 2026-12-27 · `origin/master` = `12906c22f`（2026-12-27）· open PRs 0 · open issues 8（7 个 P2/P3 汇总清单、索引 #2861、#2945）

## Mission

全量快速套件从未像现在这样接近全绿。#2883 的终跑是 13,179 条中 **13,138 passed / 7 failed / 34 skipped**；那 7 条里 5 条在终跑后已定向修复并通过，剩下 2 条有明确去向。同时 #2996（测试构建债）在把 290 个测试目标改为链接夹具库时，逐个比对了改动前后：同绿 241、转绿 40、回归 0，并如实列出 **5 个"基线红"目标**——它们在 master 的构建配方下本来就构建失败或运行失败，与夹具库无关：

- `test_m2_dialog_stress`：5 个用例 4 过 1 败（`dlg.minimumWidth() >= 500`）；
- `test_batch_processing_dialog`：7 个用例 5 过 2 败；
- `test_edit_roi_semantics`：5 个用例 4 过 1 败；
- `test_mission_runtime_parity`：6 个用例 5 过 1 败（`pi/exp-rs-spatial.ts` 工具清单的 source-pin）；
- `test_obia_main_window`：**链接失败、无二进制**——master 配方从未正确链接（`vtable for sicnu::app::GuiJobHandle`）。

#2996 还以"范围外、另开 issue"的名义留下三条 P1：`src/python/qgis_python.cpp:827` 用了 Qt4 时代的 `Qt::ConvertInvalidToNull`，使 `SICNU_EMBED_PYTHON=ON` 构建线上所有编译该文件的目标无法在 Qt6 下构建；`test_build_wiring_drift.cpp` 的 Rule 11 与 Rule 13 各有一处判定缺陷会造成误报；`scripts/dev/test_build_debt.py` 在存在已登记的剩余项时恒退出码 1，作为回归报警需要一个"已登记豁免"机制才能重新可用。

最后是 #2883 留下的两条去向：`test_buildci_swarm_w6b_01` 的 lab14 配方——#2877 再生成时用编译器的整体输出覆盖了 #2480 的手工对齐（`preflight.required_operators` 有 3 个，而 `kind=="operator"` 的阶段只有 1 个）；以及 `the mission family is wired into every surface`（当时因 `pi/**` 只读而无法处置——当前 `pi/exp-rs-spatial.ts:129` 的默认列表里已有 `mission`，需复跑判定）。

做完之后：这 11 项逐项有处置——修复（配回归用例）、或本机两次复跑通过判为已愈、或有证据的移交；`test_obia_main_window` 重新可以链接并运行；嵌入 Python 构建线上因 `qgis_python.cpp` 而无法构建的问题消除（本机用编译探针验证）；`test_build_wiring_drift` 的两条规则不再误报；`test_build_debt.py` 可以作为回归报警长期使用；收尾的全量快速套件 failed = 0，或剩余每条都有书面理由。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 12906c22f..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；若出现与本 track 重叠的 PR，重叠文件上的条目让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 清单来源全文抄入 BASELINE.md：`.planning/foundation-test-build-debt-202612/PR_BODY.md`（#2996）的「基线红」「needs-source-seam」「P0 / P1」三节；`.planning/foundation-fast-suite-green-202612c/PR_BODY.md`（#2883）的「终跑原始失败去向明细」第 3、6 两行与「移交 04 清单」；`.planning/master-residual-deep-water-202612/PR_BODY.md`（#2991）的「遗留」5 条。
5. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；#2480（`0deafe2b82`，lab14 preflight 的手工对齐与它新增的测试）的提交说明；`data/labs/lab14_cartographic_mapping.labspec.json` 与 `src/recipes/recipe_compiler.cpp:472-475`（preflight 的并入逻辑）。
6. 本机定向复现（**不跑全量**）：逐项运行对应的测试目标，把失败断言或构建错误原文粘入 BASELINE.md——5 个基线红目标各一次；`test_buildci_swarm_w6b_01`；`the mission family is wired into every surface`；`test_build_wiring_drift`；`python scripts/dev/test_build_debt.py`。某项在本机通过 → 再运行一次，两次都通过则记为"核销候选"。
7. `test_obia_main_window` 的链接失败定位写入 BASELINE.md：完整构建错误原文；`src/app/shell/gui_job_adapter.cpp:70` 有 `GuiJobHandle::~GuiJobHandle()` 的定义——核对测试目标的源列表是否遗漏了该实现文件或其所在的夹具库。
8. 嵌入 Python 构建线的编译探针：用 `ninja -t commands <某个嵌入 lane 目标>` 取真实编译命令，加 `-DSICNU_EMBED_PYTHON=1` 与系统 Python 头路径，对 `src/python/qgis_python.cpp` 做一次编译探针（`-fsyntax-only`），把错误原文粘入 BASELINE.md（#2996 记录为 rc=1）。
9. 落盘 `.planning/foundation-residual-red-zero-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-residual-red-zero-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复现 11 项并核对各条线索是否仍成立）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：测试修复是否弱化 oracle、是否把失败改成跳过；产品修复的生命周期与线程安全；`Qt::ConvertInvalidToNull` 的替换是否改变了无效字节的转换语义；Rule 11 / 13 的修正是否让真实的违规漏报；`--allowlist` 是否可能把新增的债务也豁免掉）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-residual-red-zero-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**全量快速套件只允许在收尾时运行一次**（`python scripts/dev/run_fast_suite.py`），其余验证一律定向。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 11 项逐一按线索复现与归因 | R1–R9 |
| `.agents/skills/tdd/SKILL.md` | 每项修复先有失败用例 | R1–R9 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R9, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（`tests/CMakeLists.txt` 为公共文件） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：11 项以三份 PR 正文（#2996、#2883、#2991）的记录为准；每项处置状态 ∈ {fixed, closed-as-passing, deferred-owned-by-<track>, needs-domain-ruling, wontfix-environment}；测试 oracle 不因清偿而减弱。
2. **失败项处置**：本机两次复跑通过 → `closed-as-passing`（附两次输出）；产品修复需要改动的文件属于其它并行 track 的写范围 → `deferred-owned-by-<track>` 并列出所需修改；lab14 的 preflight 问题 → 取与 #2480 的意图一致的一侧：让编译器在并入 `requiredOperatorIds` 时剔除 `human_only` 步骤所引用的算子（或让源规格不再把它们列为必需），**二选一并记录依据**，然后经编译器再生成；`test_m2_dialog_stress` 的 `minimumWidth() >= 500` → 先查该对话框的设计宽度是否有意变更（提交记录），有则更新断言，无则修产品；`Qt::ConvertInvalidToNull` → 替换为 Qt6 的 `QStringConverterBase::ConvertInvalidToNull` 并用编译探针验证；Rule 11 / 13 → 补上标识符归属与 helper 位置参数的绑定、显式 moc 的识别，使 `sicnu_algorithm_dialog.cpp` 类误报消除，同时用一个人造违规用例证明规则仍会报错；`--allowlist` → 豁免项必须逐条写明文件、原因与复查条件，新增的未登记债务仍使脚本退出码 1。
3. **命名/编号**：台账 `docs/development/master-residuals.md`（若已存在则追加本 track 的小节）；新测试 `tests/test_network_probe.cpp` 内新增一例"真 fetcher 打 loopback"（不新建文件）；夹具库 `test_fixture_python_host`；不新增 ADR。
4. **资源与超时**：单项的复现 + 归因 + 修复 + 定向测试 ≤ 40 分钟；每轮 ≤ 3 项；全量复跑一次 ≤ 120 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；网络类测试只连接 loopback。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 全量套件接近全绿，余留有去向 | `.planning/foundation-fast-suite-green-202612c/PR_BODY.md`（#2883）：终跑 13179 条中 13138 passed / 7 failed / 34 skipped；「终跑原始失败去向明细」逐条给出类别与命令 |
| 5 个基线红目标 | `.planning/foundation-test-build-debt-202612/PR_BODY.md`（#2996）「基线红」表：`test_m2_dialog_stress`（`dlg.minimumWidth() >= 500`）、`test_batch_processing_dialog`、`test_edit_roi_semantics`、`test_mission_runtime_parity`、`test_obia_main_window`（链接失败 `vtable for sicnu::app::GuiJobHandle`）；"R4 的 112 个消费者中，51 个在 master 配方下本就构建失败…仅 `test_obia_main_window` 仍无法链接" |
| `GuiJobHandle` 的析构有定义 | `src/app/shell/gui_job_adapter.cpp:70`：`GuiJobHandle::~GuiJobHandle()`；`src/app/shell/gui_job_adapter.h:25` 声明——链接失败更可能来自测试目标未链接该实现 |
| 3 条范围外 P1 | #2996「P0 / P1」：`src/python/qgis_python.cpp:827` 的 `Qt::ConvertInvalidToNull`；`tests/test_build_wiring_drift.cpp` Rule 11 / 13；`scripts/dev/test_build_debt.py` 恒 exit 1、缺"已登记豁免" |
| Qt4 枚举仍在 | `git grep -n ConvertInvalidToNull origin/master -- src` → `src/python/qgis_python.cpp:827: QTextCodec::ConverterState state( Qt::ConvertInvalidToNull );` |
| Rule 11 / 13 的位置 | `tests/test_build_wiring_drift.cpp:2747`（Rule 11）、`:2952`（Rule 13）及其 SECTION |
| `test_build_debt.py` 无豁免机制 | `git grep -n -E 'allowlist\|registered' origin/master -- scripts/dev/test_build_debt.py` → 0 命中 |
| lab14 配方的 preflight 不一致 | `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json`（最后再生成于 `650f20ecb`，2026-12-26）：`required_operators` 为 `rs:temporal_composite, rs:temporal_index_series, rs:threshold_raster`，`kind=="operator"` 的阶段只有 `s02_s2`；#2883 移交说明：再生成覆盖了 #2480（`0deafe2b82`）的手工对齐 |
| mission 条目可能已愈 | `pi/exp-rs-spatial.ts:129` 的默认 tool-domain 列表为 `"meta,spatial,data,temporal,cartography,symbology,workflow,workspace,layout,harness,mission,asset"`——已含 `mission`；#2883 当时因 `pi/**` 只读未能处置 |
| 两条 P2 | #2996：`src/execution/execution_id.h` include `<QString>` 却不自带 Qt 包含路径；`tests/test_gdal_errors.cpp` 以 `QDir::current()` 取路径 |
| 一项未写的最小复现 | #2991「遗留」第 5 条：`test_network_probe.cpp` 内"真 fetcher 打 loopback"一例未写（case2 已通过集成路径转绿，不再阻塞） |
| 开放 PR / issue | `gh pr list --state open` → 空；开放 issue 8 个（#2945、#2861、#2860、#2859、#2858、#2857、#2855、#2854） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1–R3） | 5 个基线红目标 | `test_obia_main_window` 恢复链接（补齐 `gui_job_adapter.cpp` 的实现或其夹具库）；其余 4 个逐个归因（对话框宽度、批处理对话框、ROI 语义、mission 工具清单的 source-pin）并修复或 `closed-as-passing` |
| B（R4–R5） | 3 条范围外 P1 | `Qt::ConvertInvalidToNull` 替换 + 编译探针；`test_fixture_python_host` 与 6 个嵌入 lane 目标改为链接；Rule 11 / 13 修正 + 人造违规用例；`test_build_debt.py --allowlist` |
| C（R6–R8） | 3 项收尾 | lab14 preflight 的裁决与再生成；`execution_id.h` 与 `test_gdal_errors.cpp` 两条 P2；`test_network_probe` 的"真 fetcher 打 loopback"一例；mission 条目的复跑判定 |
| D（R9–R10） | 台账与收尾全量 | `docs/development/master-residuals.md` 追加 11 项处置；收尾全量快速套件一次；PR_BODY |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 11 项定向复现 + 链接失败与编译探针定位 + GOAL/BASELINE 落盘 | 26 |
| 1–4（R1–R10，每轮 25） | 内循环：R1–R3 基线红目标；R4–R5 三条 P1；R6–R8 收尾三项；R9–R10 台账与收尾全量 | 250 |
| 5 | 收尾认证（`local-gate --fast`）+ 文档 | 30 |
| 6 | 交叉复核（3 只读子代理） | 26 |
| 7 | 复核发现修复 + Rebase + PR | 28 |

内循环协议（每轮）：① 从 BASELINE.md 取一至三项 → ② 本机复现并归因 → ③ 写失败用例（产品缺陷）或确认 oracle 不变（测试修复）→ ④ 最小修复 → ⑤ 定向 `ctest -R <目标> -j1` → ⑥ commit → ⑦ 更新 EVIDENCE.md 轮次表。循环出口：11 项全部有处置 / 达到 rounds<=10 / 阶段包线用尽。R9 执行收尾全量（仅此一次）。

## Required planning files

`.planning/foundation-residual-red-zero-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 11 项清单、复现原文、编译探针输出）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：`test_obia_main_window` 可链接并运行 → `QT_QPA_PLATFORM=offscreen ctest -R 'test_obia_main_window' -j1` → 100% passed（退出码 0）；其余 4 个目标 `ctest -R 'test_m2_dialog_stress|test_batch_processing_dialog|test_edit_roi_semantics|test_mission_runtime_parity' -j1` → 100% passed，或对应条目为 `deferred-owned-by-<track>` 并写明所需修改。
2. B：`Qt::ConvertInvalidToNull` 消除 → `rg -n 'Qt::ConvertInvalidToNull' src` → 0 命中；编译探针（`-DSICNU_EMBED_PYTHON=1` + `-fsyntax-only`）对 `src/python/qgis_python.cpp` → 退出码 0（命令与输出粘入 EVIDENCE.md）。
3. B：规则与报警 → `ctest -R test_build_wiring_drift -j1` → 100% passed，且新增的人造违规 SECTION 在修复前的规则下会失败（红→绿记录于 EVIDENCE.md）；`python scripts/dev/test_build_debt.py --allowlist .planning/foundation-residual-red-zero-202612/allowlist.json` → 退出码 0，去掉 `--allowlist` → 非 0；在 allowlist 之外新增一处直接编译的生产源 → 仍为非 0（自测后还原）。
4. C：lab14 → `ctest -R 'test_buildci_swarm_w6b_01|Committed artifacts are drift-free' -j1` → 100% passed；再生命令与退出码记入 EVIDENCE.md；`git diff --name-only origin/master -- data/agent/scientific_recipes` 仅含该配方。
5. 台账完整 → `docs/development/master-residuals.md` 含 11 行处置，状态均在第 1 条 Autonomy default 的集合内；`open` 状态行数 = 0。
6. 收尾全量 → EVIDENCE.md `FAST_SUITE` 节含 passed / failed / skipped / Not Run 四个计数与总耗时；failed = 0，或剩余每条在 PR_BODY 的「未通过」表中有类别、复现命令与理由。
7. oracle 不减弱 → 把失败测试改为跳过的条目数 = 0；每条修改过断言的条目在 BASELINE.md 有"原断言 / 新断言 / 依据"。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-residual-red-zero-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-residual-red-zero-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-residual-red-zero-202612 -b zcode/foundation-residual-red-zero-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-residual-red-zero-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/foundation-residual-red-zero-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-residual-red-zero-202612 --title "test: 全量套件残余清零 —— 5 个基线红目标、3 条范围外 P1（嵌入 Python 构建线等）与 lab14 配方 preflight" --body-file .planning/foundation-residual-red-zero-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、收尾全量在预算内未能完成）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
