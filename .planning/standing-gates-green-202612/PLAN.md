# PLAN — standing-gates-green-202612

执行序：Phase 0（本文件）→ WP A → WP B → WP C → WP D → WP E → 复核 → PR。
每个 WP：红→改→绿（TDD）→ 增量构建（-j2）→ 目标化 ctest → commit → rebase。

## WP A — Phase 8 门禁入汇总（Phase 1）

1. `scripts/dev/check_phase8_processing_shell.py`：`rs_processing_framework: 31→30`、processing `expected_tu_count: 260→259`（依据 `0ea2d21528`）；`rs_app_shell_core: 19→20`、app_shell `expected_tu_count: 245→246`（依据 `c5e19aad9d`）。仅常量，判定逻辑零改动。
2. `tests/test_phase_gates.py` `GATES` 追加 `("check_phase8_processing_shell", True, False, 120)`（脚本仅支持 `--build`，无 `--repo`；实测 argparse）。
3. 验证：脚本单跑 exit 0；`ctest -N -R '^phase_gates$'`=1；`ctest -R '^phase_gates$' -j1` 15 行全绿 exit 0（原 13 行 + phase8 static + phase8 build）。

## WP B — 模块图补全（Phase 2）

1. `cmake/modules.json`：
   - `cli.depends_on` 按字母序补 10 个：dataset, display, geospatial, help, jobs, qgis_gui, scientific_state, task_center, workflow, workflow_runtime。
   - `faultlab.depends_on` / `grader.depends_on` / `repair_planner.depends_on` = `["platform"]`（消 3 对闭包缺失，D-006）。
   - `cli.targets` += sicnu_cli_core, sicnu_cli_commands, sicnu_cli_io；`suitability.targets` += 三个 sicnu_suitability_*。
   - `excluded_targets` 删除上述 6 条 → 恰剩 exprs_sdk / layer_tree_plugin / processing_plugin / _sicnu_operators。
2. `src/suitability/CMakeLists.txt`：foreach → 三条显式 `add_library`（D-004）。
3. 验证：configure exit 0（SicnuModules.cmake 的边校验通过 = 无未声明边）；`modules.py check` exit 0；`module_registry` 绿；`modules.py includes` 不再报 3 对；增量构建 exit 0。

## WP C — 包含方向（Phase 3）

1. `task_resource_budget2.h:15`：先编译验证 include 为残留（D-003）；删 include 行 → 门禁第 7 点位消失。行为钉：`tests/test_task_center_seam.cpp` 改为钉"budget2 可独立于 budget 使用/不再包含"的行为测试（若编译证明非残留则走接缝路径，见 D-003 (c)）。
2. `app_help → app_shell` 6 处：新建自包含接缝头于 `src/app/help/`（D-008；命名在实现时最小化，如 `workbench_surface_seam.h`），声明消费方实际用到的子集（CommandRegistry 的读取 API + `availabilityChanged` 信号语义 + `SelectionContextSnapshot` 值类型的归宿按实现最小化：能下沉则下沉到消费方模块，app_shell 侧向下包含接缝头并适配/继承）。6 个 `#include` 行改为本地接缝头。app_shell 侧适配文件（如 `src/app/workbench/command_registry_seam_adapter.*`，实现留在原类）。
3. 行为测试：接缝头的行为测试（注册进 `tests/CMakeLists.txt` 追加行）。
4. 验证：`check_module_includes --build` 向上边 = 0；受影响套件（help/app_shell 相关）绿；增量构建 exit 0。

## WP D — 摘要单一归属（Phase 4）

1. `src/platform/CMakeLists.txt`：新增 `sicnu_digest`（STATIC，仅 `digest.cpp`，PIC ON，install/export 照 `sicnu_platform` 先例，含 `ExpRSTargets` 与 sdk 组件）；`sicnu_platform` 源清单移除 `digest.cpp` 并链接 `sicnu_digest`。
2. 8 个消费点：源清单移除 `${CMAKE_SOURCE_DIR}/src/platform/digest.cpp`；按 D-007 在子目标/父库放置 `sicnu_digest` 链接。目标清单（compile_commands 实测）：sicnu_faultlab_core / sicnu_grader_model / sicnu_planner_model / sicnu_preflight_engine / rs_processing_framework / sicnu_repair_planner_model / sicnu_science_context_core / sicnu_verification_core。
3. 删三份包装头；调用方改 `sicnu::digest::sha256Hex` + `.substr(0,16)`（D-005）：src 侧 9 个 TU（含 `src/science_context/planner_goal_projection.cpp`）+ tests 侧 9 个文件（改写 include 与限定名）。`digest.h:19` 注释去除 `lab/sha256.h` 引用。
4. `modules.json`：`platform.targets` += `sicnu_digest`（D-006）；核查 WP B 后 faultlab/grader/repair_planner→platform 已声明、planner/science_context/preflight/processing/verification 闭包是否覆盖 platform（`modules.py includes` 复核，缺则按同样方式补声明并记录）。
5. 新测试 `tests/test_digest_wrappers_removed.cpp`（`__has_include` 三钉 + `sicnu::digest` 行为冒烟）；`test_digest_unification.cpp` 改写后保留。
6. ADR 0218 末尾"后续"段追加一行（三份包装头已删）。
7. 验证：Completion gate 5 的三条命令；`ctest -R 'test_digest_unification|test_digest_wrappers_removed'` ≥2 全绿；`check_module_includes --build` 重复编译项 = 0；增量构建 exit 0。

## WP E — 收口（Phase 5）

1. 全量构建 `cmake --build --preset linux-dev`（-j2）exit 0。
2. `modules.py graph --format markdown` 再生成 `docs/architecture/module-map.md`、`docs/repo-layout.md`；`scripts/dev/README.md` 常设门禁节补 Phase 8 行。
3. `test_build_wiring_drift` 前后对比（规则 11 offender 不增）。
4. 存在性断言两条命令；`bash scripts/local-gate.sh --fast` exit 0。
5. Completion gate 1–10 逐条跑数；PR_BODY.md（「红项 → 处置 → 证据」表 + 10 模块链接边表 + "未使用 CI"声明）。

## Phase 6 — 三份只读审查

#1 基线复算、#2 对抗审查（ODR/depends_on 合法化/重载解析/接缝等价/判定规则未动）、#3 标准/规格 + 证据正则核验。主代理承担全部实现；子代理只读。

## Phase 7 — 修复 + rebase + push + PR

按 runbook 3/5/6/7 逐字执行；`tests/CMakeLists.txt`、`.gitignore`、`cmake/modules.json` 冲突照 resolving-merge-conflicts 技能。
