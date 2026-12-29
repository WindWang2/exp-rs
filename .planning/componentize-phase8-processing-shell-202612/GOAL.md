# GOAL — 02 · 组件化 Phase 8：拆分 `sicnu_processing`（278 TU）与主壳剩余域 · 裁剪构建的本机验证

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/componentize-phase8-processing-shell-202612` (worktree `../exp-rs-componentize-phase8-processing-shell-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 延续 Phase 0–7 的做法：把重型库按功能子域拆成 `OBJECT` 子目标，父库、`ALIAS` 与对外链接接口保持逐字兼容，并配一个零依赖的门禁脚本。
> **Write scope:** `src/processing/CMakeLists.txt`（把 `sicnu_processing` 的直接源拆为 `OBJECT` 子目标；`sicnu_run_history_core`、`sicnu_task_center` 两个既有目标不动）；`src/app/CMakeLists.txt`（仅把仍直接编入 `sicnu_geo_rs_shell` 的 `workbench`、`dialogs`、`maptools`、`widgets`、`shell` 等拆为 `OBJECT` 子目标；`sicnu_ui_language`、`sicnu_notification_core`、`sicnu_session_core`、`sicnu_qgis_display`、`sicnu_session_map`、`sicnu_app_component_bootstrap` 等既有目标不动）；`cmake/SicnuDomains.cmake`（登记新的子目标到对应的 `domain_*` 聚合目标）；`cmake/SicnuFeatureFlags.cmake`（仅当裁剪配置需要新增一个按域的开关时）；`scripts/dev/check_phase8_processing_shell.py`（新：门禁脚本，体例照 `check_phase6_heavy_domains.py`）；`scripts/dev/README.md`（补一行；与 track 01 重叠，按 README 的启动顺序本 track 先行，后合入的一方只做追加）；`docs/architecture/module-map.md`（经 `modules.py graph --format markdown` 再生成）、`docs/repo-layout.md`（Modules 一节）；`tests/components/CMakeLists.txt`（仅注册一行）与 `tests/components/test_phase8_assembly.cpp`（新：裁剪配置下装配宿主的冒烟用例）；`.planning/componentize-phase8-processing-shell-202612/`
> **Read-only:** `.github/workflows/**`；`src/**/*.cpp`、`src/**/*.h`（**不改任何源码**——拆库只动构建图；若某个源文件必须改动才能归入某个子目标，该文件留在父库并列入"未归类"表）；`cmake/modules.json`、`cmake/SicnuModules.cmake`（模块注册表——本 track 不拆出新的注册模块，只在既有的 `processing`、`app_shell` 模块内部拆目标；若 `modules.py check` 因目标变化而需要更新 `targets` 列表，允许只改这两个字段）；`scripts/dev/check_phase*.py`、`scripts/dev/check_domain_targets.py`、`scripts/dev/check_module_includes.py`、`scripts/dev/check_includes.py`（只运行；若它们因"子目标数量"的硬编码而需要同步，只允许更新脚本里的期望清单常量，并在 DECISIONS.md 逐条记录）；`pi/**`、`vendor/**`
> **Baseline captured:** 2026-12-27 · `origin/master` = `12906c22f`（2026-12-27）· open PRs 0 · Phase 0–7 已合入，`SicnuDomains` 登记 11 个功能域目标

## Mission

另一条线在 12-27 一天内合入了组件化的 Phase 0–7（#2993–#3001）：解环与去重编译、组件化宿主框架、按功能域拆库、编译裁剪开关（`EXP_RS_DOMAIN_PROFILE`：`full` / `headless_science` / `raster_only` 等）、无头工作台装配宿主，以及 5 个阶段各自的零依赖门禁脚本。这套做法在每一个阶段都遵循同一条规矩——"与全部开放 PR 零文件重叠"，因此每个阶段的正文都留有一张"被在途 PR 锁定、待解锁后再拆"的清单。随着最后一批 PR 合入，这些清单大多已在后续阶段完成（`operators`、`geospatial`、`app/classification`、`app/georeferencer` 在 Phase 6 拆完；`qgis_gui`、CLI、`study`、`explain`、debugger、`verify_adapters` 在 Phase 7 拆完）。

**还剩两处没有拆**，而且恰好是最大的两处：

- **`sicnu_processing`**（`src/processing/CMakeLists.txt:19`，SHARED）仍是单个目标直接收录全部源文件——`git grep -c 'add_library([a-z_]+ OBJECT'` 在该文件中为 0。目录下约 278 个 `.cpp`：`algorithms` 128、`providers` 99、`framework` 39、`gdal` 7。Phase 4 与 Phase 5 的正文都把它列为"后续待解锁重型目标（`src/processing/CMakeLists.txt`，261 / 289 TU）"，但 Phase 6 的拆分清单里没有它。
- **主壳 `sicnu_geo_rs_shell`**（`src/app/CMakeLists.txt:222`，STATIC `EXCLUDE_FROM_ALL`）已把语言、通知、会话、显示、会话地图、组件装配抽成独立目标，但 `workbench`（42 个 `.cpp`）、`dialogs`（42）、`maptools`（24）、`widgets`（22）、`shell`（15）、`editing`（10）、`display`（9）等仍直接编入主壳。

这两处不拆的后果是实际的：改 `processing/algorithms` 里的一个文件，整个 `sicnu_processing` 动态库要重新链接；想用裁剪配置只构建某一块功能时，粒度停在"整个处理框架"。

做完之后：`sicnu_processing` 按子域拆为若干 `OBJECT` 子目标（至少：算法内核、providers、framework、gdal），父库与 `ALIAS` 保持兼容；主壳剩余的直接源按子域拆出；`SicnuDomains.cmake` 登记新子目标；新增 `scripts/dev/check_phase8_processing_shell.py`（源文件 100% 覆盖、0 遗漏、0 重复、父库上 0 个直接 `.cpp`、PIC、隔离守卫、`--build` 的 Ninja 图完整性）；并**在本机实际验证三种裁剪配置**（`full` 与两个非 `full` 的配置）都能 configure 并构建出各自声称的域——此前各阶段的裁剪验证只在正文里写了一句"Cropped CMake configure PASS"，本 track 要把它做成有命令、有退出码、有产物清单的证据。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 12906c22f..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；重叠文件让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 Phase 0–7 的正文以沿用其体例：`gh pr view 2993`（Phase 0：`check_module_includes.py` 的三项指标）、`gh pr view 2997`（Phase 3：`SicnuFeatureFlags.cmake` 的开关与裁剪配置、无头装配宿主）、`gh pr view 2998`、`gh pr view 2999`（Phase 4 / 5：各自"后续待解锁重型目标"的原文）、`gh pr view 3000`（Phase 6：重型库拆分的表格、`domain_*` 聚合目标、`check_phase6_heavy_domains.py`）、`gh pr view 3001`（Phase 7：`qgis_gui` 与 CLI 的拆分与门禁）；`.planning/modularize-project-202612/REVIEW.md`（模块划分的依据）；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`。
5. 两个待拆文件的现状写入 BASELINE.md：`src/processing/CMakeLists.txt` 与 `src/app/CMakeLists.txt` 各自的目标列表、每个目标的源文件数、源文件按子目录的分布（`git ls-tree -r --name-only origin/master -- src/processing | grep '\.cpp$' | awk -F/ '{print $3}' | sort | uniq -c`）；既有 `ALIAS` 与被外部链接的目标名（`git grep -n 'Sicnu::processing\|sicnu_processing' -- src tests cmake | head -80`）。
6. 子域划分方案写入 DECISIONS.md：`processing` 的子目标划分依据"目录 + 依赖方向"——`algorithms`（128）是否需要再按光学 / SAR / 地形 / 分类 / 配准等切分，取决于这些子目录之间的包含关系（用 `python scripts/dev/modules.py includes --json` 与 `git grep` 取证）；主壳的划分沿用既有目录（`workbench`、`dialogs`、`maptools`、`widgets`、`shell`、`editing`、`display`、`pipeline`、`workflow` 等），每个目录一个或多个子目标。
7. 裁剪配置的现状写入 BASELINE.md：`cmake/SicnuFeatureFlags.cmake` 里 `EXP_RS_DOMAIN_PROFILE` 的全部取值与每个取值下各域的开关；`full` 配置下的 configure 与一次完整构建作为本 track 的基线（记录耗时与步骤数）。
8. 落盘 `.planning/componentize-phase8-processing-shell-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/componentize-phase8-processing-shell-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算两个文件的源分布与外部链接面）；#2 = Phase 6 对抗审查（P0/P1：拆分后父库的符号导出与链接顺序是否变化——SHARED 库的 `OBJECT` 子目标是否都带 PIC；AUTOMOC / AUTOUIC / AUTORCC 在子目标上是否保持；某个 `.qrc` 或生成的源文件是否被两个子目标重复携带；裁剪配置下是否出现"开关关掉了域、但链接仍依赖它"的断裂）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 与 Phase 0–7 门禁的一致性 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/componentize-phase8-processing-shell-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 裁剪配置的验证各用一个独立的构建目录（`build-dev-cropped-<profile>`），不与 `build-dev` 混用，收尾时删除这些临时构建目录。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 完整构建在本 track 内至多两次（基线一次、收尾一次）；裁剪配置只要求 configure 通过 + 构建该配置下的 `domain_*` 聚合目标，不构建测试。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；`ctest -R '^module_registry$' -j1` 与 `tests/components` 下的既有用例；收尾运行 `bash scripts/local-gate.sh --fast`（要求退出码 0）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 子域划分：按依赖方向而不是只按目录 | 1 |
| `.agents/skills/tdd/SKILL.md` | 先写门禁脚本（红），再拆 | 1–3 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：拆分体例以 Phase 6 / 7 为准（`OBJECT` 子目标、`POSITION_INDEPENDENT_CODE ON`、父库零直接 `.cpp`、configure 期隔离守卫、`SicnuDomains.cmake` 登记、零依赖门禁脚本）；子域命名沿用 `rs_<library>_<subdomain>`；裁剪配置的取值以 `cmake/SicnuFeatureFlags.cmake` 现有的 `STRINGS` 属性为准，不新增取值（除非某个新子目标在所有非 `full` 配置下都应被排除而现有开关覆盖不到——此时新增一个按域的开关并记 DECISIONS.md）。
2. **失败项处置**：某个源文件依赖两个子目标的内部头、无法归入其一 → 留在父库并列入"未归类"表，不为拆分而改源码；`providers`（99）内部若存在彼此独立的 provider 家族（gdal / otb / qgis / generic-cli / python）→ 按家族拆，若相互依赖则作为一个子目标；裁剪配置构建失败且根因是既有开关之间的依赖断裂 → 记录失败原文与复现命令，标 `pre-existing-cropped-break`，不为本 track 的拆分背锅，也不修该开关；某个既有门禁脚本硬编码了"父库上应有 N 个直接 `.cpp`"之类的期望 → 只更新该常量并记录。
3. **命名/编号**：子目标 `rs_processing_<subdomain>`、`rs_app_shell_<subdomain>`；门禁脚本 `scripts/dev/check_phase8_processing_shell.py`；冒烟用例 `tests/components/test_phase8_assembly.cpp`（CTest 同名）；不新增 ADR（子域划分记入 DECISIONS.md 与 `docs/architecture/module-map.md`）。
4. **资源与超时**：单次 configure ≤ 10 分钟；完整构建一次 ≤ 150 分钟；裁剪配置的域目标构建每个 ≤ 60 分钟；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；临时构建目录只在 worktree 旁创建并在收尾时删除。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项（`EXP_RS_DOMAIN_PROFILE` 的取值集合按第 1 条处理）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| Phase 0–7 已合入 | `git log --merges 8e5b6a368..origin/master` 与 `gh pr list --state merged`：#2993（Phase 0）、#2994（1）、#2995（2）、#2997（3）、#2998（4）、#2999（5）、#3000（6）、#3001（7），均在 2026-12-27 合入 |
| `sicnu_processing` 尚未拆分 | `git grep -c -E 'add_library\([a-z_]+ OBJECT' origin/master -- src/processing/CMakeLists.txt` → 0；`src/processing/CMakeLists.txt:19` `add_library(sicnu_processing SHARED …`；该目录 `.cpp` 约 278 个（`algorithms` 128、`providers` 99、`framework` 39、`gdal` 7） |
| 它被两度列为"待解锁" | PR #2998（Phase 4）「后续待解锁重型目标」与 PR #2999（Phase 5）「后续等待解锁的重型库」均点名 `src/processing/CMakeLists.txt`（261 / 289 TU）；PR #3000（Phase 6）的拆分清单只含 `geospatial`、`operators`、`app/classification`、`app/georeferencer` |
| 主壳仍有大量直接源 | `src/app/CMakeLists.txt` 中既有目标：`sicnu_ui_language`（:1）、`sicnu_notification_core`（:17 别名）、`sicnu_session_core`（:54）、`sicnu_qgis_display`（:101）、`sicnu_session_map`（:145）、`sicnu_app_component_bootstrap`（:187，OBJECT）、`sicnu_geo_rs_shell`（:222）；`src/app` 下 `.cpp`：`workbench` 42、`dialogs` 42、`maptools` 24、`widgets` 22、`shell` 15、`editing` 10、`display` 9 等 |
| 拆分的既定体例 | PR #3000：4 库 301 TU → 19 个 `OBJECT` 子目标，"父库与 `ALIAS` 保持 100% 向后兼容"，`cmake/SicnuDomains.cmake` 登记到 `domain_*`，门禁脚本 `scripts/dev/check_phase6_heavy_domains.py`（源覆盖 / 去重 / 父库零直接源 / PIC / 隔离守卫 / `--build` Ninja 图） |
| 裁剪开关已存在 | `cmake/SicnuFeatureFlags.cmake`：`EXP_RS_DOMAIN_PROFILE`（`full` / `headless_science` / `raster_only` …），"Compute per-domain defaults from EXP_RS_DOMAIN_PROFILE" |
| 功能域聚合目标 | `cmake/SicnuDomains.cmake:247`："SicnuDomains: registered 11 functional-domain targets" |
| 开放 PR | `gh pr list --state open` → 空 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 门禁脚本先行 | `scripts/dev/check_phase8_processing_shell.py`（在未拆分的基线上运行应失败）；`--build` 模式 |
| B | 拆分 `sicnu_processing` | `algorithms` / `providers` / `framework` / `gdal` 等子目标；父库与 `ALIAS` 兼容；隔离守卫；`SicnuDomains.cmake` 登记 |
| C | 拆分主壳剩余域 | `workbench` / `dialogs` / `maptools` / `widgets` / `shell` 等子目标；AUTOMOC 等属性保持；`SicnuDomains.cmake` 登记 |
| D | 裁剪配置的本机验证 | `full` 与两个非 `full` 配置各 configure 一次并构建其 `domain_*` 目标；产物清单与退出码写入 EVIDENCE.md；装配冒烟用例 |
| E | 文档与收口 | 门禁脚本转绿；Phase 0–7 的各门禁脚本不被破坏；`scripts/dev/README.md`、模块映射、`docs/repo-layout.md`；PR_BODY |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 两个待拆文件的现状 + 子域划分方案 + 基线构建 + GOAL/BASELINE 落盘 | 26 |
| 1 | 工作包 A | 34 |
| 2 | 工作包 B | 96 |
| 3 | 工作包 C | 78 |
| 4 | 工作包 D | 62 |
| 5 | 工作包 E：门禁转绿、既有门禁复跑、文档 | 34 |
| 6 | 交叉复核（3 只读子代理） | 18 |
| 7 | 复核发现修复 + Rebase + PR | 12 |

## Required planning files

`.planning/componentize-phase8-processing-shell-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含两个文件的源分布表、外部链接面、裁剪配置表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 门禁脚本存在且转绿 → `python scripts/dev/check_phase8_processing_shell.py` → 退出码 0；带构建图 → `python scripts/dev/check_phase8_processing_shell.py --build build-dev` → 退出码 0（输出含 `tus=<n>`、`duplicates=0`、`missing=0`）。
2. 父库零直接源 → `src/processing/CMakeLists.txt` 中 `sicnu_processing` 的源列表不含任何 `.cpp`（"未归类"表中的文件除外，逐个列入 PR_BODY）；`git grep -c -E 'add_library\(rs_processing_[a-z_]+ OBJECT' -- src/processing/CMakeLists.txt` → ≥ 4。
3. 主壳拆分 → `git grep -c -E 'add_library\(rs_app_shell_[a-z_]+ OBJECT' -- src/app/CMakeLists.txt` → ≥ 5；`sicnu_geo_rs_shell` 的直接源列表中 `.cpp` 数较基线下降（数字写入 EVIDENCE.md）。
4. 向后兼容 → `python scripts/dev/modules.py check` → 退出码 0；`ctest -R '^module_registry$' -j1` → 100% passed；链接到 `Sicnu::processing` 的既有目标在完整构建中全部构建成功（完整构建退出码 0）。
5. 既有阶段门禁不被破坏 → `for s in scripts/dev/check_phase*.py scripts/dev/check_domain_targets.py scripts/dev/check_module_includes.py scripts/dev/check_includes.py; do python "$s" …; done` 中除 Phase 8 之外的全部脚本退出码为 0（每个脚本的调用参数与输出摘要写入 EVIDENCE.md）。
6. 裁剪配置本机验证 → 三个配置各一次 configure 的退出码均为 0；两个非 `full` 配置下 `cmake --build <dir> --target <其 domain_* 目标> -j2` → 退出码 0；每个配置的目标清单与产物数量写入 EVIDENCE.md；若某配置失败，标 `pre-existing-cropped-break` 并附失败原文。
7. 装配冒烟 → `QT_QPA_PLATFORM=offscreen ctest -R 'test_phase8_assembly|test_shell_component_bootstrap' -j1` → 100% passed。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0；PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出"子目标清单""未归类文件""裁剪配置验证结果"三张表；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- 'src/**/*.cpp' 'src/**/*.h'` → 无输出。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/componentize-phase8-processing-shell-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/componentize-phase8-processing-shell-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-componentize-phase8-processing-shell-202612 -b zcode/componentize-phase8-processing-shell-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/componentize-phase8-processing-shell-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md；删除本 track 创建的临时裁剪构建目录。
6. `git push -u origin zcode/componentize-phase8-processing-shell-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/componentize-phase8-processing-shell-202612 --title "refactor(build): 组件化 Phase 8 —— 拆分 sicnu_processing（278 TU）与主壳剩余域，裁剪配置本机验证" --body-file .planning/componentize-phase8-processing-shell-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、完整构建失败且不可归因于本 track 的构建图改动）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
