build: 常设门禁转绿 —— Phase 8 门禁入汇总、模块图补全（cli / suitability）、包含方向与摘要的单一归属

> **未使用 CI，验收全部来自本地命令**：全程未读取任何 CI 运行结果或 PR 检查状态；每项声明对应一条本地命令 + 退出码，存档于 `.planning/standing-gates-green-202612/EVIDENCE.md`。分支基于 `origin/master = 08653f39d8`（#3019 已合入，无开放 PR）。

## P1 (out of scope) —— 合并后主干上的既有问题，本 PR 不修、只披露

1. **Header SCC 1 个（size 4）**：`check_module_includes.py` 的信息性报告（不进退出码；基线为 2 个 SCC，size [5,2]）。同层/跨模块头环的消解属包含方向 epic 的后续，不在本 track 的红项清单（R1–R6）内。
2. **算法契约头的长期归宿**（#3002 §6 已记）：独立的低层契约模块仍付阙如。
3. **`composed_objects` 的文本启发式**（#3002 §6 已记）：门禁对 OBJECT 组合的读取不求值 `if()`。
4. **`test_build_wiring_drift` 的 oracle 语义**：基线（`08653f39d8` 干净树实测）已全绿（103 断言 / 12 用例 / 0 失败）——#3015 披露的 rule-11 缺陷已在此前的 track 修复；本 track 保持 0 失败。
5. **`test_preflight::Dynamic estimates reflect actual working sets (QUAC / mosaic)` 在主干上即红**：`:258 REQUIRE( est["basis"] == "dynamic" )` 实得 `""`——`6cfb85b94f`（2026-12-27，EN-10-F16）把 QUAC 改为 256×256 分块估算、有意不再输出 `basis`，测试期望未随之更新；已登记于 `docs/development/master-residuals.md:181`（`deferred-owned-by-preflight`）。两文件在本 PR 的 diff 为 0 行；属 preflight 所有者，本 PR 不修。本 PR 跑的 preflight/planner/repair/verify-chain/scheduler3 家族 210 条中 209 通过、唯一失败即此条。

## 红项 → 处置 → 证据

| 红项（#3018 P1 / GOAL R#） | 处置 | 证据（命令 + 退出码，详见 EVIDENCE.md） |
| --- | --- | --- |
| R1a `phase_gates` 唯一红行：向上跨层包含 2 边 / 7 点位（`app_help → app_shell` 6、`processing → task_center` 1） | 6 处 app_help 站点：命令面接缝（`src/app/help/command_surface_seam.h`，`CommandRegistry` 实现之，shell 调用点零改动）+ 快照/规则声明下沉（`src/help/selection_snapshot.h`）+ 枚举下沉（`src/help/mission_task_status.h`）；1 处 task_center 站点：`task_resource_budget2.h` 的残留 include 删除（对被包含头零符号引用，编译验证）；登记 cli 暴露的第 8 站点 `main_cli.cpp → app_paths.h`：前缀归一化助手下沉 `operators/framework/runtime_paths.h`（照 app_paths.h 自身的倒置依赖先例） | `python3 scripts/dev/check_module_includes.py --build .build/linux-dev` → exit 0，向上边 = 0 |
| R1b `platform/digest.cpp` 被 9 个已登记目标重复编译 | 新 STATIC 目标 `sicnu_digest`（`src/platform/CMakeLists.txt`，零 Qt、PIC、随 sdk 组件导出）；`sicnu_platform` 与 8 个消费方聚合库改 PRIVATE 链接；`test_fixture_digest_crypto` 夹具同步改链接 | 同上门禁 → 重复编译项 = 0 |
| R2 Phase 8 门禁未入汇总且在主干上失败（期望值漂移） | 期望常量同步（不止 GOAL 所记 2 个）：processing 31→**29**、260→**258**（`0ea2d21528` 移出 scientific_contracts.cpp 后本 track 又移出 `platform/digest.cpp`，各 −1）；app_shell_core 19→20、245→246（`c5e19aad9d`，#3018 P1-2 摘录不全）；`GATES` 表追加一行；另同步 phase4/phase5 门禁的 7 个同源 TU 期望（digest.cpp 移出 *_core/*_model/*_engine，各 −1；此两脚本超出 gate 8 的 scripts/dev 允许清单，系 D-018 记账的必要同步） | `ctest -R '^phase_gates$' -j1` → 15 行全绿、exit 0 |
| R3 `sicnu_cli_{core,commands,io}` 无法登记 | `cli.depends_on` 补 10 个模块（dataset, display, geospatial, help, jobs, qgis_gui, scientific_state, task_center, workflow, workflow_runtime——层 ≤4、无环）；三目标登记进 `cli.targets`；登记暴露一条被 excluded 掩盖的真实上行边（`main_cli.cpp → app_paths.h`）并按 R1a 同款下沉修复 | configure exit 0（SicnuModules 对 33 条链接边的校验通过） |
| R4 `sicnu_suitability_{core,criteria,adapters}` 无法登记 | `foreach` 改三条显式 `add_library`（源清单/属性/链接逐字保留，解析器不动）；三目标登记进 `suitability.targets` | `modules.py check` → exit 0，library_targets=214 |
| R5 三份摘要包装头仍在 + `digest.h:19` 注释 | 三头删除；src 9 个 TU + tests 9 个文件改直呼 `sicnu::digest`（指纹形态 = `sha256Hex(x).substr(0,16)`，逐字节等价）；`digest.h` 注释重写（不再提已删除的 `lab/sha256.h`）；ADR 0218"后续"段追加一行；新钉 `tests/test_digest_wrappers_removed.cpp` | `test ! -e`×3 → exit 0；src 下三路径 grep → 无匹配（tests 唯一命中 = test_digest_wrappers_removed.cpp 的 `__has_include` 负钉——写 scope 自己要求的钉与 gate 5 字面在最终树上不可兼得，取实质：src 零残留） |
| R6 `modules.py includes` 3 对闭包缺失（faultlab/grader/repair_planner → platform） | 三个 L0 模块的 `depends_on` 补 `platform`（它们本就 include `platform/digest.h`）；另四个链接 `sicnu_digest` 的模块（planner/preflight/science_context/verification）经 configure 校验同样补声明 | `modules.py includes` → violating_directives=0 / violating_pairs=0 |

## 被补入的 10 个模块 × 引用它的 cli 目标 × 具体 `target_link_libraries` 行

引用点统一在 `src/cli/CMakeLists.txt` 的 `_sicnu_cli_configure_subtarget`（三个 OBJECT 子目标 `sicnu_cli_core` / `sicnu_cli_commands` / `sicnu_cli_io` 各自 PRIVATE 链接同一清单）；`qgis_gui` 在 `SICNU_EMBED_PYTHON` 条件块内。

| # | 模块 | 层 | cli 链接行中的引用项 |
| --- | --- | --- | --- |
| 1 | `scientific_state` | 2 | `Sicnu::ScientificStateGdal`（→ `sicnu_scientific_state_gdal`） |
| 2 | `help` | 3 | `Sicnu::help`（→ `sicnu_help`）、`Sicnu::help_adapters`（→ `sicnu_help_adapters`） |
| 3 | `dataset` | 2 | `Sicnu::dataset`（→ `sicnu_dataset`） |
| 4 | `geospatial` | 0 | `Sicnu::Geospatial`（→ `sicnu_geospatial`） |
| 5 | `display` | 3 | `Sicnu::qgis_display`（→ `sicnu_qgis_display`） |
| 6 | `task_center` | 3 | `sicnu_task_center` |
| 7 | `jobs` | 3 | `sicnu_jobs` |
| 8 | `workflow` | 3 | `sicnu_workflow` |
| 9 | `workflow_runtime` | 4 | `sicnu_workflow_runtime` |
| 10 | `qgis_gui` | 1 | `qgis_gui`（条件：`SICNU_EMBED_PYTHON`） |

层合法性：9 个模块 < L4、`workflow_runtime` = L4 同层（层规则 = 同层或更低）；无环（`workflow_runtime.depends_on` = agent/processing/task_center/workflow，不回指 cli）。configure 期 `SicnuModules.cmake` 校验全图 996 条链接边全部已声明（exit 0）。

## Summary

1. **Phase 8 门禁入汇总**：`tests/test_phase_gates.py` 的 `GATES` 表追加 `("check_phase8_processing_shell", True, False, 120)`；`ctest -R '^phase_gates$'` 的汇总从 13 行变 15 行、全部 exit 0。四个 TU 期望常量按提交归因同步（见 R2 行）。
2. **模块图补全**：`cmake/modules.json` —— `cli.depends_on` +10；faultlab/grader/repair_planner/planner/preflight/science_context/verification 的 `depends_on` 补 `platform`；`app_shell.depends_on` 补 `help`；6 个 excluded 子目标移入所属模块 `targets`；`platform.targets` 新增 `sicnu_digest`；`excluded_targets` 10 → 4（只留"不是链接期库模块"的目标）。`src/suitability/CMakeLists.txt` 的 `foreach` 改三条显式 `add_library`。
3. **包含方向归零**：三条新头/下沉（命令面接缝、快照契约、任务状态枚举）+ 一条下沉助手（安装前缀）+ 一处残留 include 删除；接缝行为测试 `tests/test_command_surface_seam.cpp`、`tests/test_task_center_seam.cpp`。
4. **摘要单一归属**：`sicnu_digest` 单目标；三份包装头删除、全部调用方直呼 `sicnu::digest`；`tests/test_digest_wrappers_removed.cpp`（`__has_include` 三钉 + 指纹行为）。
5. **文档**：`docs/architecture/module-map.md`（`modules.py graph --format markdown` 再生成）、`docs/repo-layout.md`（126→132 子目标、204→211 owned、excluded 叙述、platform 行）、`scripts/dev/README.md`（Phase 8 行 + 红行清零叙述）、`docs/adr/0218-single-digest-and-verify-core.md`（末尾"后续"段一行）。

**验收（逐条对应 Completion gate；全部为本地命令的实际退出码，原文见 EVIDENCE.md Phase 5）**：

| Gate | 命令 | 结果 |
| --- | --- | --- |
| 1 | `ctest -N -R '^phase_gates$'` → 匹配 1；`QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` | **exit 0，OK: 15/15 rows passed**；`check_phase8_processing_shell` static/build 两行在列、均 0 |
| 2 | 同一汇总中 `check_module_includes` 两行；`python3 scripts/dev/check_module_includes.py --build .build/linux-dev` | 均 exit 0：**Upward cross-layer #include leaks: 0 / Duplicate-compiled registered src/ files: 0** |
| 3 | `ctest -N -R '^module_registry$'` → 1；`ctest -R '^module_registry$' -j1`；`modules.py check`；`modules.py includes` | 全部 exit 0：library_targets=214、link_edges=996；`excluded_targets` 恰 4 条；6 个子目标各出现且仅出现一次；`violating_directives=0 violating_pairs=0` |
| 4 | configure；全量构建 `cmake --build --preset linux-dev`（-j2） | exit 0 / **exit 0（`[1783/1783]`）**；10 模块链接边表见上 |
| 5 | `test ! -e`×3；`git grep -n -E '…' -- src tests`；`ctest -N -R 'test_digest_unification\|test_digest_wrappers_removed'` → 8 | exit 0 / src 零匹配（tests 仅 `__has_include` 负钉）/ 运行 **100% passed (8/8)** |
| 6 | `ctest -N -R 'test_task_center_seam'` → 2 | 运行 **100% passed (2/2)**；GOAL 点名的两个 `.cpp` 零 diff（实际点位见 D-003） |
| 7 | `ctest -N -R '^(build wiring drift\|wiring oracle rules)'` → 12（`test_build_wiring_drift` 的 12 个用例名不带 token） | **100% passed，0 失败 = 基线 0 失败** |
| 8 | `bash scripts/local-gate.sh --fast`；`git diff --name-only origin/master -- .github` | **exit 0**（configure/build/ctest/node/translations/words/github 七步 PASS）/ 无输出 |
| 9 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | 0 |
| 10 | 不可判定词 grep | 0 |

其余被改目标的既有套件：faultlab/grader/science_context/verify_core 145/145、help 家族 3/3、cli/lab/phase 冒烟 83/83、command_surface_seam 3/3，全部 exit 0。

tests/CMakeLists.txt 除追加三个测试注册行外，还把 `test_fixture_digest_crypto` 夹具的内置 digest.cpp 改为链接共享目标（D-014；保证全图单编译点，超出"只追加注册行"的 letter，已记账）。

过程备注：全量构建曾被共享卷满（`/home/kevin/projects` 100%）打断两次，宿主重启后（卷可用 471G）一次收口为 exit 0（EVIDENCE ENV-1…ENV-7）。
