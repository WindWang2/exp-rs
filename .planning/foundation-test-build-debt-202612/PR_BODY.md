# PR_BODY — test(cmake): 测试构建债 —— 被重复编译的生产源收敛为共享测试夹具库

> **未使用 CI，验收全部来自本地命令**：本 PR 的每条断言对应 `.planning/foundation-test-build-debt-202612/EVIDENCE.md` 中的本地命令与退出码；未读取任何 CI 运行、检查状态或队列信息。

## 摘要

`tests/CMakeLists.txt` 里被 ≥ 2 个测试目标直接编译的生产 `.cpp`（基线 Phase 0 `c1025a7d6b`：**250** 个唯一源 / **1,193** 次目标级编译 / **174** 个命中；rebase 后在合并基 `343362fdc4` 上重测 250 / 1,117 / 174；解析器口径，经独立第二解释器复算一致），按"总是一起出现"分组收敛为 **22 个 `test_fixture_<group>` 静态库（169 个生产源，107 个逐头 moc 对象）**；**249 个测试可执行文件**改为链接夹具库，隔离语义不变（同一份源、同样的包含/定义面、静态档按需拉对象）。收尾：**8 个命中 / 115 次编译 / 90 个唯一源**——7 条在嵌入 Python lane，1 条是构建接线门禁要求的例外，逐条列于「needs-source-seam」。

收益（`touch src/app/widgets/rs_scan_pool.cpp` 后对同一组 23 个对话框族目标 `ninja -n`）：**94 步 → 27 步**（1 次成员编译 + 1 次 autogen 扫描 + 1 个空捆绑 TU + 1 次归档 + 23 次链接；基线为 23×(编译 + AUTOMOC 重扫 + moc 编译) + 23 次链接 + 2 步噪声）；对全部 149 个已构建的 `test_fixture_dialog` 消费者：152 步；对照目标（不消费该夹具）：0 步。基线时这个源被 66 个目标各自编译。

## 夹具库的 moc 处理（审阅重点）

带 Qt 的夹具 = **`AUTOMOC ON` + `qt6_wrap_cpp(TARGET <fixture>)` 逐头 moc**，两者缺一不可：

- **逐头粒度是正确性要求，不是风格。** 捆绑的 `mocs_compilation.cpp.o` 一旦被拉入就是整体：消费者同时链接"也编译了同一 TU 的生产静态库"时，两份捆绑相撞——实测 `test_r27_t04_async_bench` 链接 `libqgis_app_classify.a`（自带捆绑）与 `test_fixture_app_shell`，`RsClassifyWorkflowController::*` `multiple definition`。逐头对象只拉缺的那一个。
- **`AUTOMOC ON` 是 `test_build_wiring_drift`（规则 13）的要求**，并原生处理 `#include "x.moc"`；`qt6_wrap_cpp` 给输入头打的目录级 `SKIP_AUTOMOC` 让 AUTOMOC 不重复生成它们。副作用：直接编译夹具成员的目标失去自带 moc，须链接该夹具取 moc——终态唯一实例是 `test_mission_timeline_surface`（它的字面源列表被 `test_mission_surface_parity` 钉住，不能改为只链接夹具、删掉字面源）。
- Qt-free 的 11 个夹具保持 `AUTOMOC OFF`。

## 度量与回归报警

`python3 scripts/dev/test_build_debt.py`（默认阈值 2；`--json` 全量 dump 恒 exit 0；命中 > 0 时 exit 1 报警；`--file <src>` 查单个源）。解析器口径：消费方只计可执行目标；无法求值的条件按 union 语义处理（只多算不少算）。

**注意**：默认运行在本 PR 合入后仍 exit 1——恰好是下文 8 条已登记的剩余；回归 = `--json` 输出里出现第 9 个 ≥ 2 的源。给脚本加"已登记豁免"使其重新成为可用的报警是后续工作（见文末 P1）。

## 分组与夹具库

| 夹具库 | 成员源 | moc | 消费目标 | 轮次 |
| --- | --- | --- | --- | --- |
| `test_fixture_dialog` | 7（raster_layer_combo / raster_processing_dialog_base / processing_job_adapter / gui_job_adapter / dialog_help_catalog / dialog_utils / rs_scan_pool） | 4 | 151 | R1 |
| `test_fixture_outputs_framework` | 4（output_catalog / output_export / output_retention / mcp_resources） | 0 | 11 | R2 |
| `test_fixture_digest_crypto` | 2（digest / output_crypto） | 0 | 3 | R2 |
| `test_fixture_run_history` | 4（run_history_dialog / model / delegate / aggregate_model） | 4 | 3 | R2 |
| `test_fixture_workbench_shell` | 21（`src/app/workbench/*`；成员清单来自 `SICNU_MISSION_TASK_SPACE_SOURCES` 变量） | 10 | 44 | R3 |
| `test_fixture_agent_tools` | 4（mission_tools / spatial_tool_registry / spatial_contracts / harness_actions） | 0 | 5 | R3 |
| `test_fixture_app_shell` | 38（widgets / shell / dialogs / panels / preview / stac_client + mcp_server / mcp_http_bridge） | 35 | 142 | R4（R8 声明对 dialog 的依赖；R9 扩容；R10 补 workbench 运行时依赖） |
| `test_fixture_workflow_narrow` | 14（`src/workflow/*` 引擎） | 1 | 16 | R5 |
| `test_fixture_workflow_canvas` | 5（`src/app/workflow/pipeline_*`） | 4 | 5 | R5 |
| `test_fixture_experiment_studio` | 3 | 2 | 5 | R6 |
| `test_fixture_display_stretch` | 5 | 0 | 4 | R6（R9 补收 `test_m2_batch_a_dialogs`） |
| `test_fixture_gdal_dataset_wrapper` | 1 | 0 | 11 | R7 |
| `test_fixture_fault_registry` | 1 | 0 | 8 | R7 |
| `test_fixture_atomic_fs` | 1 | 0 | 4 | R7 |
| `test_fixture_algorithm_descriptor` | 1 | 0 | 2 | R7 |
| `test_fixture_app_pipeline` | 6（`src/app/pipeline/*`） | 4 | 3 | R7 |
| `test_fixture_dialog_forms` | 34（算法对话框形态 / 分类与地理配准对话框 / CRS 预设 / 异步 runner） | 33 | 25 | R8（R10 去掉 `sicnu_algorithm_dialog.cpp`） |
| `test_fixture_editing` | 10（`src/app/editing/*` 会话簇） | 7 | 11 | R9 |
| `test_fixture_teaching` | 5（`src/app/teaching/*`） | 3 | 6 | R9 |
| `test_fixture_layer_tree_menu` | 1 | 0 | 2 | R9 |
| `test_fixture_mapspec` | 1 | 0 | 2 | R9 |
| `test_fixture_cli_history` | 1 | 0 | 2 | R9 |

"消费目标" = 直接或经 helper 族（`sicnu_add_dialog_test` / `sicnu_add_mission_test` / `sicnu_add_mission_runtime_test` / `sicnu_add_w4_44_algorithm_test`）链接该夹具的真实可执行文件数（构建图任意输出位置）；helper 的签名与关键字参数未变。

## needs-source-seam

| 源 | 消费目标 | 类型 | 所需接缝 |
| --- | --- | --- | --- |
| `src/python/qgis_python.cpp` | `test_python_engine` / `test_python_plugin_manager` / `test_plugin_host` / `test_python_plugin_host` / `test_python_processing_provider` / `test_python_script_editor`（均在 `if(SICNU_EMBED_PYTHON)` 内） | 必须改源 | 第 827 行 `QTextCodec::ConverterState state( Qt::ConvertInvalidToNull )` 使用 Qt4 时代的 `Qt::ConvertInvalidToNull`，Qt6 下不存在（仅有 `QStringConverterBase::ConvertInvalidToNull`）。用 ninja 真实编译命令 + `-DSICNU_EMBED_PYTHON=1` + 系统 Python 头做编译探针：其余 4 个 TU rc=0，此 TU rc=1。`src/**` 对本 track 只读。 |
| `src/python/sicnu_python_api.cpp`、`src/python/sicnu_python_runner.cpp`、`src/app/python/sicnu_app_interface.cpp`、`src/core/plugin_host.cpp` | 同上 6 个嵌入 lane 目标；后两者另被 `test_pipeline_runner` / `test_workflow_resume_provenance` 在 `if(SICNU_EMBED_PYTHON)` 内直接编译 | lane 守卫 | 修掉上一条的枚举后：`if(SICNU_EMBED_PYTHON)` 内建 `test_fixture_python_host`（5 源）并把上述目标改为链接它。linux-dev 预设下 `SICNU_EMBED_PYTHON=OFF`，这些目标不存在，本 track 无法做构建验证（编译探针 4/5 通过）。 |
| `src/app/active_view_host.cpp` | `test_python_engine` / `test_python_processing_provider` / `test_python_script_editor`（嵌入 lane） | lane 守卫 | 其 moc 已在 `test_fixture_app_shell`；这三个目标仍直接编译实现 TU，落地 python 夹具时须同时改为链接 `test_fixture_app_shell`（+ `test_fixture_dialog`）。三者各自都编译 `qgis_python.cpp`，在 Qt6 lane 上本就不可构建，linux-dev 上为幻影，改动不可验证。 |
| `src/cli/rs_pipeline_runner.cpp` | `test_pipeline_runner` / `test_workflow_resume_provenance`（真实；ci-full 上以 `SICNU_EMBED_PYTHON=1` 编译），`test_python_plugin_host`（嵌入 lane） | lane 私有宏 | 该 TU 有 4 处 `SICNU_EMBED_PYTHON` 条件编译（其头 1 处）：夹具副本需要在 `if(SICNU_EMBED_PYTHON)` 内带同一编译定义，并在 ci-full lane 上做一次构建验证；linux-dev 无法验证该分支。 |
| `src/app/dialogs/sicnu_algorithm_dialog.cpp` | `test_gui_wave8_short_help_dialog` / `test_m2_batch_b_dialogs`（与 master 相同：经 `sicnu_add_dialog_test` 位置参数直接编译） | 构建接线门禁 | `test_build_wiring_drift` 规则 11 把该 TU 的 `#include "main_window.h"` 判为"使用了 `main_window.cpp`"（TU 自身的 `SicnuAlgorithmDialog::closeEvent` 覆写与头中声明的 `QgisDesktopWindow::closeEvent` 同名），要求嵌入它的夹具链接 `sicnu_geo_rs_shell`（`EXCLUDE_FROM_ALL` 的整壳静态库，25 个消费者不能挂）。目标文件实测不引用任何 MainWindow 符号（nm 为空）。接缝：删掉该 TU 未使用的 `#include "main_window.h"`，即可并入 `test_fixture_dialog_forms`。 |

## 暂缓（开放 PR 所有）

| 目标 | 仍直接编译的生产源 | 所有 PR | 说明 |
| --- | --- | --- | --- |
| `test_analysis_swarm_w1_07`、`test_cartography_templates`、`test_classifier_mlp`、`test_gdal_errors`、`test_runtime_pool_recovery_r5` | 0 | #2882 | 其 `.cpp` 由 #2882 改动；本 track 未触碰它们的 CMake 块（与 master 逐字一致）。它们不直接编译任何生产源，没有遗留债务。 |
| `test_descriptor_outputs` | 0 | #2917 | 同上（#2917 触及 `tests/CMakeLists.txt`，rebase 冲突时按 runbook 处理）。 |

GOAL 撰写时 #2882 拥有 24 个测试目标（含 `test_m2_dialog_stress` / `test_m2_batch_a_dialogs` / `test_m2_batch_b_dialogs`）；收尾时实测其测试 `.cpp` 清单已缩为 5 个，其余 18 个已随批次合入 master，不再属开放 PR——这 18 个目标已按常规收敛（见 DECISIONS D-025）。

## 基线红（不计入本 track，夹具库前后同码同用例）

| 目标 | 现象 | 归属证据 |
| --- | --- | --- |
| `test_m2_dialog_stress` | rc=42：5 用例 4 过 1 败（`dlg.minimumWidth() >= 500`） | stash 本轮改动 → 以 `origin/master` 的 `tests/CMakeLists.txt` 构建 → 同码同用例集（EVIDENCE R7） |
| `test_batch_processing_dialog` | rc=42：7 用例 5 过 2 败 | R8 前态 = master 配方，同码 |
| `test_edit_roi_semantics` | rc=42：5 用例 4 过 1 败 | R9 前态 = master 配方，同码 |
| `test_mission_runtime_parity` | rc=42：6 用例 5 过 1 败（`pi/exp-rs-spatial.ts` 工具清单的 source-pin） | R3 前态 = master 配方，同码；`pi/**` 对本 track 只读 |
| `test_obia_main_window` | 链接失败，无二进制 | master 配方自身从未正确链接（R4 前态构建日志 FAILED：`vtable for sicnu::app::GuiJobHandle`；收口构建仅此 1 个 FAILED） |

R4 的 112 个消费者中，51 个在 master 配方下本就构建失败（AUTOMOC/链接缺陷）；夹具库修复了其中 50 个（终态逐个复核，仅 `test_obia_main_window` 仍无法链接）。收口逐目标比对（290 个目标）：同绿 241、同红 5（4 个基线红 + 1 个前后均无二进制）、转绿 40、输出等价 4、回归 0；用例集合实际比对 210 对，差异 0。

## 收尾中发现并修复的三处回归（本 track 自己引入的）

- **`surface_mcp_host` 链接失败（D-037，由 runbook 的本地门禁 `scripts/local-gate.sh` 抓到）**：R4 把该目标的夹具链接追加在了 `if(TARGET jsoncpp)` 内的那句 `target_link_libraries` 之后。顶层 CMake 只在存在上游/vcpkg 的 `jsoncpp` 目标或 Ubuntu 的 `jsoncpp_lib`/`jsoncpp_static` 时才创建 `jsoncpp` 目标；Arch（pkg-config-only）走 find_path/find_library 回退、没有该目标 → 守卫为假 → 既没有源也没有夹具，`McpServer::*` 未定义。master 配方下该目标正常链接（R4 前态构建日志）；它是 `test_surface_e2e` 实际拉起的 stdio 宿主。同一形态的 `surface_snapshot_gen`（主 TU 不引用被移走的源，所以本机不报错）、`test_perf_observatory`（`if(TARGET Sicnu::session_map)`）、`test_app_swarm_w4_16`（`if(TARGET qgis_app_classify)`）一并修正：四处链接移出守卫，原 `if/endif` 块与 master 逐字相同。修复后：`surface_mcp_host` 运行 rc=0，`test_surface_protocol` 103 断言 / 10 用例、`test_surface_e2e` 4771 断言全过，`surface_snapshot_gen` 输出与前态逐字相同，`test_perf_observatory` 13294 断言 / 9 用例、`test_app_swarm_w4_16` 30 断言 / 6 用例全过；收口重建 FAILED=1（仅上表的 `test_obia_main_window`）。结构扫描全部 328 条含夹具的 `target_link_libraries`：位于 `if()` 之下的 22 条，修复后每一条都与目标定义同守卫或以目标自身存在为条件。此前本表曾把 `surface_mcp_host` 记为"master 配方自身从未正确链接"，是把它与 `test_obia_main_window` 的归属错套，已更正（EVIDENCE R10、D-037）。

- **`test_mission_surface_parity`**（D-034）：该测试解析 `tests/CMakeLists.txt` 的字面清单（#1300 回归门禁）——`set(SICNU_MISSION_TASK_SPACE_SOURCES …)` 必须恰好等于 mission gate 的 include 闭包，`add_executable(test_mission_timeline_surface …)` 必须恰好等于其闭包。R3 删掉变量、把后者改为链接夹具后它从 rc=0 变为 rc=42，并被 R3 证据误记为基线红。修复：逐字恢复两处清单（夹具消费该变量），复验 rc=0（73 断言 / 8 用例，与前态逐字一致）。
- **`test_build_wiring_drift`**（D-035）：R3–R9 从未构建运行过"读 CMake 文本但不编译生产源"的 37 个测试；收口时构建运行发现该门禁在 master 文本上 rc=0、在本 track 文本上 rc=42（2 用例）。处置：Qt 夹具 `AUTOMOC ON`（规则 13）、5 个夹具声明对伴生实现提供者的依赖（规则 11：`agent_tools` + `sicnu_agent` + workbench_shell；`app_pipeline` + `sicnu_workflow`；`editing` + `sicnu_agent`；`app_shell` + `sicnu_workflow_runtime` + workflow_canvas；`dialog_forms` + `sicnu_ui_language`）、`sicnu_algorithm_dialog.cpp` 退出夹具（见 needs-source-seam）。复验 rc=0（85 断言 / 12 用例）。

## P0 / P1（范围外，另开 issue）

- **P1** `src/python/qgis_python.cpp:827`：Qt4 时代的 `Qt::ConvertInvalidToNull` 使 `SICNU_EMBED_PYTHON=ON` lane 上所有编译该 TU 的目标无法在 Qt6 下构建。
- **P1** `tests/test_build_wiring_drift.cpp` 规则 11 的标识符归属会把 TU 自身的覆写算到无关头上，且不绑定 helper 调用点的位置参数（同一个 TU 写在 `add_library` 里会被报、经 helper 位置参数嵌入则不报）；规则 13 不认识显式 moc。给门禁补这两点后 `sicnu_algorithm_dialog.cpp` 类误报即可消除。
- **P1** `scripts/dev/test_build_debt.py` 在 8 条已登记剩余存在时恒 exit 1，作为回归报警需要一个"已登记豁免"机制（如 `--allowlist`）才能重新可用。
- **P2** `src/execution/execution_id.h` include `<QString>` 却不自带 Qt 包含路径（`test_fixture_outputs_framework` 因此需链接 `Qt6::Core`）；`tests/test_gdal_errors.cpp` 以 `QDir::current()` 取路径，只在 ctest 的工作目录下成立。

## 验证要点（详见 EVIDENCE.md）

- configure exit 0；每轮对改动目标做夹具库前后构建 + 运行（`-j2`，offscreen）：逐目标 rc 相同、`--list-tests` 用例集差集为空。
- 收口：290 个目标（253 个被切换 + 37 个读 CMake 文本的测试）+ 22 个夹具全量重建（536 步；修正 D-037 后复建 FAILED=1，仅 master 基线坏的 `test_obia_main_window` 未链接）；逐目标与"切换前（master 配方）"运行比对：同绿 241 / 同红 5 / 转绿 40 / 输出等价 4 / 回归 0；用例集合比对 210 对，差异 0。
- 本地门禁（runbook 第 7 步）：`bash scripts/local-gate.sh --fast --skip node,translations` 以默认目标集运行 **exit=0**（configure / build / ctest / words / github 全 PASS）。未加 `--skip` 时 node 与 translations 两项失败，均为本机环境/基线：node 的 `model-runtime-lifecycle` 需要 `SICNU_TEST_PI_NODE_MODULES`（套件 133 pass / 0 fail / 18 skipped），translations 报的 21 个问题在纯 master 普查 worktree 上逐条相同。
- ctest：`ctest --preset linux-dev --tests-from-file <2,161 个用例名> -j1`（253 个被切换目标 + 37 个读 CMake 文本的测试的全部 Catch2 用例；单个 `-R` 正则 159,523 字节超过内核单参数上限 128 KiB（`E2BIG`），故用同一份清单）：**2,158 / 2,161 通过**，3 个失败全部是基线红用例——`test_m2_dialog_stress` 的 `M2 Batch B Dialogs Structure and Reset Verification`（`dlg.minimumWidth() >= 500`，得 0）、`test_edit_roi_semantics`、`test_mission_runtime_parity` 的 `the mission family is wired into every surface`（`pi/exp-rs-spatial.ts` pin）。
- 用例集合：构建图可执行目标集合与 `origin/master`（分离 worktree configure）逐路径一致（1,721 = 1,721）；`ctest -N --show-only=json-v1` 的 94 个 `add_test` 名集合与 master 普查一致，track 独有的名字全部是已构建二进制的发现用例，无新增占位符。
- 档级审计：11 个 Qt 夹具的 107 个逐头 moc 对象与 `qt6_wrap_cpp` 清单逐一相符，捆绑对象均无 moc 符号。nm 抽查 12 个目标：关键符号在二进制中恰定义一次（7 个唯一来源为夹具档；2 个同时被生产共享库导出，与 master 直接编译状态相同）。
- `git diff --name-only origin/master -- src` → 无输出；`git diff --name-only origin/master -- .github` → 无输出。
- 写范围：改动只落在 `tests/CMakeLists.txt`、`scripts/dev/test_build_debt.py`、`docs/development/test-build-layout.md`、`.planning/foundation-test-build-debt-202612/*.md`，以及 `.gitignore` 的 5 行本 track planning 白名单块（GOAL runbook 第 2 步要求，与仓库其它 track 条目同一模式）。helper 的 `function(...)` 与 `cmake_parse_arguments` 行与 master 逐字相同。
