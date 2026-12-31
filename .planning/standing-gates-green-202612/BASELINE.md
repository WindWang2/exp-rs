# BASELINE — standing-gates-green-202612

记录时间：2026-12-29（晚）。所有命令在 worktree `/home/kevin/projects/rs-studio/exp-rs-standing-gates-green-202612` 内执行。

## 0 · Master 状态

- `git fetch origin --prune` → exit 0。
- **`origin/master` = `08653f39d803257be6532d899e4bdb99562511ed`**（≠ GOAL 基线 `8ef6a2daa`）。
- `git log --oneline 8ef6a2daa..origin/master`（11 个提交）：

```
08653f39d8 Merge pull request #3019 from WindWang2/zcode/foundation-fast-suite-last-mile-202612
8da56f680d docs: R8–R10 — final fast suite (13259/13207/12/40, verified), second rebase to 8ef6a2daab, module_registry closed by #3018, local-gate --fast exit 0, PR body
6436eea7d2 docs: Phase 7 — review log (3 reviews, P0/P1 = 0), ledger status column for out-of-scope reds (D-13), forensic precision fixes from review #1
ca674b465e test: Phase 7 — close adversarial-review gaps in the new pins (P2×2) and harden fixtures (P3)
55bb8446fb docs(ledger): GOAL 02 residuals — 8-row disposition table (open=0) + out-of-scope registry; D-9..D-12; EVIDENCE R0–R6
b1cfc489c4 test(gate): R5 — ci_gate_scripts lifecycle expectation follows the gate's skip-vs-fail contract (#2917 review round)
3608a5bb75 fix(gate): R4 — X-UI-02 ratchet follows repaid debt (5 -> 2); find_lupdate() maps a dangling $LUPDATE to its exit-2 environment error
ddddedb08f test(gui): R3 — pin the real QgsExpressionBuilderWidget::parserError() (#2908) instead of the retired constant-true stub
b8c4765a23 test(agent): R2 — pin llm settings status colors as a two-sided token sync (#2993 moved the lookup into file-local helpers)
8c6e0b6bc1 test(gate): R1 — local-gate self-test sandbox gets a git repo (github step fail-closes since #2990); register as LABELS SLOW (TIMEOUT 600 is minute-scale, w6b_55 rule)
d2da6a2a3e docs(planning): baseline fast suite (attempt-2⊕3, 13258/17 failed) — forensics, triage, out-of-scope attribution
80b3e249d3 chore(planning): fast-suite-last-mile track scaffolding — GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE + .gitignore whitelist
```

- **#3019 已合入**（`08653f39d8` 即其 merge commit）。本 track 分支直接基于 `origin/master = 08653f39d8` 创建，GOAL 所述"#3019 合入后立即 rebase"已天然满足。
- 与本 track Write scope 重叠的 #3019 文件（`tests/CMakeLists.txt`、`.gitignore`）已随合并进入基线，无并发改写风险。

## 0.1 · gh 登录态与开放 PR

- `gh auth status` → exit 0，Logged in to github.com account **WindWang2**（keyring）。
- `gh pr list --state open --limit 50` → `[]`（**无开放 PR**）。

### OWNED_BY_OPEN_PR 表（空）

| PR | 文件 | 与本 track 的重叠 | 处置 |
| --- | --- | --- | --- |
| （无开放 PR） | — | — | — |

## 1 · 门禁基线（原样落盘）

### 1.1 `python3 scripts/dev/check_module_includes.py --build .build/linux-dev` → **exit 1**

```
Upward cross-layer #include leaks: 2
  - app_help (L3) -> app_shell (L5): 6 sites
      src/app/help/command_help_source.cpp:6 -> app/workbench/command_registry.h
      src/app/help/contextual_help_resolver.cpp:9 -> app/workbench/command_registry.h
      src/app/help/contextual_help_resolver.cpp:10 -> app/workbench/selection_context.h
      src/app/help/help_system_controller.cpp:11 -> app/workbench/command_registry.h
      src/app/help/help_system_controller.cpp:12 -> app/workbench/selection_context.h
      src/app/help/availability_facts_adapter.h:13 -> app/workbench/selection_context.h
  - processing (L2) -> task_center (L3): 1 sites
      src/processing/framework/task_resource_budget2.h:15 -> processing/framework/task_resource_budget.h
Header SCC cycles (>1 module): 2 (sizes=[5, 2])
Duplicate-compiled registered src/ files: 1
  - platform/digest.cpp: 9 targets ['rs_processing_framework', 'sicnu_faultlab_core', 'sicnu_grader_model', 'sicnu_planner_model', 'sicnu_platform', 'sicnu_preflight_engine', 'sicnu_repair_planner_model', 'sicnu_science_context_core', 'sicnu_verification_core']
```

### 1.2 `python3 scripts/dev/check_phase8_processing_shell.py --build .build/linux-dev` → **exit 1**

```
Phase 8 gate FAILED:
  - src/processing/CMakeLists.txt: rs_processing_framework has 30 .cpp TUs (expected 31)
  - src/processing/CMakeLists.txt: total split TUs=259 (expected 260)
  - src/app/CMakeLists.txt: rs_app_shell_core has 20 .cpp TUs (expected 19)
  - src/app/CMakeLists.txt: total split TUs=246 (expected 245)
Phase 8 gate summary: subtargets=21 tus=505 duplicates=0 missing=0
```

> **超 GOAL 预期的发现**：GOAL 只记录了 processing 的两条（`31/260`）；当前 master 上**还有 app_shell 的两条**（`19/245`）。归因见 §4.6：`c5e19aad9d`（2026-12-29，MCP HTTP transport）向 `rs_app_shell_core` 追加了 1 个 TU（`src/agent/mcp_http_auth.cpp`），未同步门禁期望。`src/app/CMakeLists.txt` 与该脚本在 `8ef6a2daa` 与 `08653f39d8` 间逐字节相同 → 该漂移在 GOAL 基线上即存在，#3018 P1-2 只摘录了 processing 两条。WP A 需同步 **4 个**期望常量（DECISIONS D-002）。

### 1.3 `ctest -N -R '^phase_gates$'` → 匹配数 **1**；`QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` → **exit 1**（104.23s，1/1 failed）

13 行汇总（LastTest.log 摘录，`exit` 列为门禁脚本退出码）：

```
  check_phase3_assembly          static     0  yes    0.06  Phase 3 assembly gate PASS: 74 TUs ...
  check_phase3_assembly          build      0  yes    0.05  ...
  check_phase4_domains           static     0  yes    0.04  PHASE 4 DOMAIN GATE: PASS (6 libraries, 22 OBJECT sub-targets, 106 TUs, 0 duplicates)
  check_phase4_domains           build      0  yes   26.29  ... build graph verified
  check_phase5_domains           static     0  yes    0.05  Phase 5 domain split gate: PASS (libraries=9, subtargets=28, tus=86, duplicates=0)
  check_phase5_domains           build      0  yes    1.43  ... build.ninja targets=37
  check_phase6_heavy_domains     static     0  yes    0.07  Phase 6 gate PASSED: 4 heavyweight libs / 19 OBJECT sub-targets / 301 TUs ...
  check_phase6_heavy_domains     build      0  yes    1.02  ... + Ninja graph
  check_phase7_display_cli       static     0  yes    0.05  PASS: Phase 7 gate verified (8 rs_gui_* + 13 core/cli = 21 OBJECT sub-targets, 11 domain_* targets)
  check_phase7_display_cli       build      0  yes   26.85  ... Ninja graph
  check_domain_targets           static     0  yes    0.17  Phase 2 Domain Target Verification Summary:
  check_module_includes          static     0  yes    2.48  Upward cross-layer #include leaks: 0
  check_module_includes          build      1   NO   45.59  Upward cross-layer #include leaks: 2
FAILED: 12/13 rows passed
```

唯一红行 = `check_module_includes [build]`，与 GOAL R1 一致。

### 1.4 `ctest -N -R '^module_registry$'` → 匹配数 **1**；`ctest -R '^module_registry$' -j1` → **exit 0**（100% passed，2.85s）

### 1.5 `python3 scripts/dev/modules.py includes` → exit 0

```
cross_module_includes=1554 violating_directives=6 violating_pairs=3
  faultlab -> platform: 3 directive(s)
  grader -> platform: 2 directive(s)
  repair_planner -> platform: 1 directive(s)
```

3 对闭包缺失，与 GOAL R6 一致。

### 1.6 `python3 scripts/dev/modules.py check` → **exit 0**

```
modules=51 layers=6 library_targets=210 link_edges=925 edge_source=…/.build/linux-dev/sicnu-module-graph.json
OK
```

## 2 · 7 个点位表（check_module_includes，含归属与层号）

归属规则（读 `check_module_includes.py` `analyze()` 得出，只读不修改）：文件归属 = ① compile_commands.json 里编译它的已登记目标 → 其模块；② 同名 stem TU 的编译目标模块；③ 目录投票（`most_common`）。`public_headers` 声明**不参与**该门禁。

| # | 文件:行 | 被包含头 | 被包含头归属模块（层） | 包含方归属模块（层） | 归属依据 |
| --- | --- | --- | --- | --- | --- |
| 1 | `src/app/help/command_help_source.cpp:6` | `app/workbench/command_registry.h` | app_shell (L5) | app_help (L3) | 双方均为已编译 TU（`sicnu_help_gui` / app_shell 侧目标） |
| 2 | `src/app/help/contextual_help_resolver.cpp:9` | `app/workbench/command_registry.h` | app_shell (L5) | app_help (L3) | 同上 |
| 3 | `src/app/help/contextual_help_resolver.cpp:10` | `app/workbench/selection_context.h` | app_shell (L5) | app_help (L3) | 同上 |
| 4 | `src/app/help/help_system_controller.cpp:11` | `app/workbench/command_registry.h` | app_shell (L5) | app_help (L3) | 同上 |
| 5 | `src/app/help/help_system_controller.cpp:12` | `app/workbench/selection_context.h` | app_shell (L5) | app_help (L3) | 同上 |
| 6 | `src/app/help/availability_facts_adapter.h:13` | `app/workbench/selection_context.h` | app_shell (L5) | app_help (L3) | 头文件；stem（`availability_facts_adapter.cpp`）由 `sicnu_help_gui` 编译 |
| 7 | `src/processing/framework/task_resource_budget2.h:15` | `processing/framework/task_resource_budget.h` | task_center (L3) | processing (L2) | 被包含头 stem（`task_resource_budget.cpp`）由 `sicnu_task_center` 编译 → task_center；包含方头无 stem，目录投票 `src/processing/framework` → processing |

**WP C 的关键勘误**（详见 DECISIONS D-003）：

- GOAL 写 scope 点名的 `src/processing/framework/agent_workflow_executor.cpp` 与 `tool_call_dispatcher_task_center.cpp` **不是门禁点位**：二者由 `sicnu_task_center`（STATIC，定义于 `src/processing/CMakeLists.txt:546`）编译，本身就是 **task_center 模块的 TU**，对同模块头 `task_center.h` 的包含合法且不被门禁报告。
- 真正的第 7 点位是**头对头**包含：`task_resource_budget2.h`（仅被 `task_center.h:36` 与 `tests/test_scheduler3.cpp` 包含；目录投票误归 processing）→ `task_resource_budget.h`（stem 归 task_center）。且 `task_resource_budget2.h` 全文对 `task_resource_budget.h` 的引用均为注释性（`TaskResourceBudget`×6、`TaskPriority`×1、`canLaunch`×3 全部为注释/自身成员）——include 疑似残留，待编译验证。

## 3 · 10 个缺失模块表（cli.depends_on 补全清单）

依据：#3018 `excluded_targets` 里 `sicnu_cli_{core,commands,io}` 的理由 + `src/cli/CMakeLists.txt` `_sicnu_cli_configure_subtarget`（120-178 行）直读复核。

| # | 模块 | 层 | cli 目标引用它的 `target_link_libraries` 项 |
| --- | --- | --- | --- |
| 1 | `scientific_state` | 2 (engine) | `Sicnu::ScientificStateGdal` |
| 2 | `help` | 3 (services) | `Sicnu::help`、`Sicnu::help_adapters` |
| 3 | `dataset` | 2 (engine) | `Sicnu::dataset` |
| 4 | `geospatial` | 0 (platform) | `Sicnu::Geospatial` |
| 5 | `display` | 3 (services) | `Sicnu::qgis_display` |
| 6 | `task_center` | 3 (services) | `sicnu_task_center` |
| 7 | `jobs` | 3 (services) | `sicnu_jobs` |
| 8 | `workflow` | 3 (services) | `sicnu_workflow` |
| 9 | `workflow_runtime` | 4 (application，与 cli 同层) | `sicnu_workflow_runtime` |
| 10 | `qgis_gui` | 1 (foundation) | `qgis_gui`（条件 `SICNU_EMBED_PYTHON` 块内） |

- cli 模块层 = 4 (application)；10 个模块层号 ≤ 4（9 个 < 4，`workflow_runtime` = 4 同层）→ 补入后**无向上边**（同层声明合法：层规则为"同层或更低"）。
- 成环检查：`workflow_runtime` 的直接 `depends_on` 不含 cli 且其闭包不回指 cli（SicnuModules configure 校验通过 = 无环，另九个模块层号低于 cli）→ 无环。

## 4 · 结构盘点 (a)–(e)

### (a) cli 三兄弟链接集

`src/cli/CMakeLists.txt:137-178` `_sicnu_cli_configure_subtarget` 对三个 OBJECT 子目标（`sicnu_cli_core`/`sicnu_cli_commands`/`sicnu_cli_io`）统一 PRIVATE 链接（原文摘录）：

```
Sicnu::ScientificStateGdal  Sicnu::help  Sicnu::help_adapters  Sicnu::dataset
Sicnu::experiment  Sicnu::Geospatial  Qt6::Core  Sicnu::data  Sicnu::agent_ops
sicnu_cli_agent_ops  sicnu_lab_batch  sicnu_cli_batch  sicnu_lab_report
sicnu_lab_self_check  Sicnu::experiment_bridge  SQLite::SQLite3
sicnu_plugins_framework  sicnu_sdk  sicnu_python_isolated  Sicnu::qgis_display
sicnu_operators  sicnu_processing  sicnu_task_center  sicnu_jobs
sicnu_workflow  sicnu_workflow_runtime  GDAL::GDAL
```

条件块（`SICNU_EMBED_PYTHON`）：`Qt6::Gui`、`Qt6::Widgets`、`qgis_gui` + include `src/core`、`src/app` + 定义 `SICNU_EMBED_PYTHON=1`。

已声明模块覆盖：agent（`Sicnu::agent_ops`）、contracts（间接）、data、experiment（`Sicnu::experiment`、`Sicnu::experiment_bridge`）、operators、platform（间接）、plugins、processing、python、sdk。缺失 10 个见 §3。

### (b) suitability `foreach` 体

`src/suitability/CMakeLists.txt:63-82`：

```cmake
foreach(_sub_tgt sicnu_suitability_core sicnu_suitability_criteria sicnu_suitability_adapters)
  if(_sub_tgt STREQUAL "sicnu_suitability_core")
    add_library(${_sub_tgt} OBJECT ${SICNU_SUITABILITY_CORE_SOURCES})
  elseif(_sub_tgt STREQUAL "sicnu_suitability_criteria")
    add_library(${_sub_tgt} OBJECT ${SICNU_SUITABILITY_CRITERIA_SOURCES})
  else()
    add_library(${_sub_tgt} OBJECT ${SICNU_SUITABILITY_ADAPTER_SOURCES})
  endif()
  target_include_directories(${_sub_tgt} PUBLIC ${CMAKE_SOURCE_DIR}/src)
  target_link_libraries(${_sub_tgt} PUBLIC Qt6::Core Sicnu::data Sicnu::dataset)
  set_target_properties(${_sub_tgt} PROPERTIES CXX_STANDARD 20 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
endforeach()
```

三个源清单变量：`SICNU_SUITABILITY_CORE_SOURCES` / `SICNU_SUITABILITY_CRITERIA_SOURCES` / `SICNU_SUITABILITY_ADAPTER_SOURCES`。后续 `qt_add_library(sicnu_suitability STATIC $<TARGET_OBJECTS:…>×3)` + alias + 同样的 PUBLIC 链接 + 层守卫循环（禁 Widgets/qgis_gui/Network）保持不变。改写方案：三条显式 `add_library` + 各自的 include/link/properties（逐字复制循环体），删除 foreach（DECISIONS D-004）。

### (c) 8 个 digest.cpp 直接编译点与 Qt-free 约束

`git grep -n 'platform/digest\.cpp' -- src cmake`：

| 文件:行 | 所属目标（compile_commands 实测） |
| --- | --- |
| `src/faultlab/CMakeLists.txt:34` | `sicnu_faultlab_core` |
| `src/grader/CMakeLists.txt:11` | `sicnu_grader_model` |
| `src/planner/CMakeLists.txt:27` | `sicnu_planner_model` |
| `src/preflight/CMakeLists.txt:52` | `sicnu_preflight_engine` |
| `src/processing/CMakeLists.txt:133` | `rs_processing_framework` |
| `src/repair_planner/CMakeLists.txt:26` | `sicnu_repair_planner_model` |
| `src/science_context/CMakeLists.txt:21` | `sicnu_science_context_core` |
| `src/verification/CMakeLists.txt:55` | `sicnu_verification_core` |

- **`sicnu_platform` 本身就是 Qt-free**（`add_library(sicnu_platform STATIC durable_sidecar.cpp digest.cpp)`，头注释明确 "No Qt, no GDAL, no jsoncpp"；PIC ON；随 sdk 组件 install/export）。这些消费方不链接它不是 Qt 问题，而是 **#2993/#3002 时代的纪律：静态叶子库"直接把 digest.cpp 编进自己、不新增下游链接"**（digest.h:19 注释原文："a std-only leaf, so leaf libraries that must not grow a downstream link compile digest.cpp directly into themselves"）。
- 结论：新承载目标 `sicnu_digest` 必须 STATIC、零 Qt、仅 `digest.{h,cpp}`（与 GOAL default 一致）；`sicnu_platform` 也要改为链接它（否则 digest.cpp 仍被编译两次、重复编译项无法归零）。

### (d) 三份包装头与调用方

| 包装头 | 内容 | #include 方（src） | #include 方（tests） |
| --- | --- | --- | --- |
| `src/planner/sha256_util.h` | `sicnu::planner::sha256Hex` / `fingerprint16`（= hex 前 16 字符） | `src/planner/live/capability_live.cpp:6`、`src/planner/planner_core.cpp:8`、`src/planner/planner_proposal.cpp:6`、`src/planner/scientific_plan.cpp:5`、`src/science_context/planner_goal_projection.cpp:6` | `tests/test_digest_unification.cpp:23`、`tests/test_scientific_planner_vocab.cpp:7` |
| `src/preflight/sha256.h` | `sicnu::preflight::sha256Hex` / `shortDigest` | `src/preflight/engine.cpp:3`、`src/preflight/report.cpp:3` | `tests/test_digest_unification.cpp:24`、`tests/test_preflight_engine.cpp:21`、`tests/test_preflight_render.cpp:20`、`tests/test_preflight_report_schema.cpp:17`、`tests/test_verify_chain_locale_matrix.cpp:29` |
| `src/repair_planner/repair_sha256.h` | `sicnu::repair::sha256Hex` | （src 无 TU 直接包含——仅头） | `tests/test_digest_unification.cpp:26`、`tests/test_repair_planner_schema.cpp:18` |

- `src/platform/digest.{h,cpp}` 自身：零 Qt / 零 GDAL / 零 jsoncpp（头注释明示；实现仅 std）。`digest.h` 无 `fingerprint16`/`shortDigest` 助手——调用方改写需自带 `.substr(0, 16)`（或经本 track 评估是否值得在 digest 层新增助手：DECISIONS D-005 取"不新增助手、调用点 `.substr(0,16)`"，避免扩大 digest 公开面）。

### (e) `test_build_wiring_drift` 现状

在干净基线 worktree（`../sg-baseline-tree`，detached `08653f39d8`）上 configure + 单目标构建后直接运行二进制：**All tests passed (103 assertions in 12 test cases)，退出码 0，0 条失败断言**。#3015 披露的 rule-11 红（oracle 不追踪 `$<TARGET_OBJECTS:>`、51 offender）已在 #3015 合入后的后续 track 中修复——当前 master 基线即绿。本 track 的完成判据相应为：最终树上失败断言数 ≤ 0（保持全绿）。（复跑数字见 EVIDENCE Phase 5 节。）

## 5 · 前序 track 决策摘录（本 track 要兑现的六条 `excluded_targets` 理由）

来自 `.planning/module-registry-completeness-202612/DECISIONS.md`（#3018）：

- **D-012**（suitability 三兄弟）：文本解析器看不见 foreach 变量名目标；先例 `_sicnu_operators`；备选"修 narrow_targets 支持 foreach 展开"被否（超写权限 + 脆弱性升级）。→ **本 track 取 GOAL default：改写 CMake 为三条显式 add_library，不动解析器**。
- **D-016**（cli 三兄弟）：`_sicnu_cli_configure_subtarget` 的 PRIVATE 链接引用 10 个未声明模块（33 条未声明边）；选项 (a) 登记+补 depends_on 当时违反写权限——**本 track 的写权限正是补 depends_on**；(b) 接受 configure 红——否；(c) excluded 带理由——#3018 落地方式。→ **本 track 兑现 (a)**。

来自 PR #3002 §6（本 track 承接的债务项）：三份包装头；`digest.h:19` 注释；`modules.py includes` 3 对闭包缺失；门禁对 OBJECT 组合的文本启发式（`composed_objects`）与算法契约头归宿为范围外（EVIDENCE OUT_OF_SCOPE）。

来自 PR #3015：`check_phase8_processing_shell.py` 的期望值（sicnu_processing 260/31；sicnu_geo_rs_shell 245/rs_app_shell_core 19）+ `--build` Ninja 图守卫；注册方式照 Phase 6（零依赖、体例一致）。

## 6 · GOAL 基线与本 track 基线的差异（诚实声明）

| 项 | GOAL 假设 | 实测（08653f39d8） | 影响 |
| --- | --- | --- | --- |
| origin/master | `8ef6a2daa` | `08653f39d8`（#3019 已合入，+11 commits） | track 分支直接基于新 master；无 rebase 负担 |
| 开放 PR | 1（#3019） | 0 | OWNED_BY_OPEN_PR 空 |
| phase8 门禁失败 | 2 条（31/260） | **4 条**（另加 `rs_app_shell_core` 19→20、`total split TUs` 245→246） | WP A 修 4 个常量（D-002），依据 `c5e19aad9d` |
| task_center 点位 | 2 个 .cpp（`agent_workflow_executor.cpp` 等） | 1 个头点位（`task_resource_budget2.h:15`）；被点名的 .cpp 是 task_center 模块 TU | WP C 处置改为"删除残留 include / 最小接缝"（D-003） |
| app_help 点位位置 | `src/help/**` | `src/app/help/**`（app_help 模块目录） | 无实质影响（GOAL 注明"位置由 Phase 0 的门禁输出决定"） |
