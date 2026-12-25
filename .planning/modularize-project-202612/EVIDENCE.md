# EVIDENCE — modularize-project-202612

## R1 — 审查（2026-12-25 18:05–18:20）

| 项 | 命令 / 来源 | 结果 |
| --- | --- | --- |
| 分支 | `git checkout -b zcode/modularize-project-202612 origin/master` | HEAD `c510955438`（12 条 PR 合并后），工作树干净 |
| Swarm 审查 | 3 个只读子代理并行（A：CMake 目标图；B：include 耦合；C：构建/测试接线与文档） | 三份报告完成 → `.planning/modularize-project-202612/REVIEW.md` |
| 库目标图 | 子代理 A：解析 `src/**/CMakeLists.txt` | 82 库 target（70 STATIC / 11 SHARED / 1 INTERFACE），254 链接边，**无环**，最长链 13–14 节点；`qgis_core`+`qgis_gui` = 66.4% LOC |
| include 耦合 | 子代理 B：6,901 文件 / 29,354 include | 跨顶层目录 7,270 条 / 201 对；顶层粒度 39 目录一个 SCC；21 个直接 2-cycle（10 个由 `agent/harness/jsonio.h` 造成） |
| 构建接线 | 子代理 C：根 CMakeLists / 预设 / tests / scripts | 根 1,161 行 64 个 add_subdirectory；`tests/CMakeLists.txt` 24,725 行 / 1,669 Catch2 二进制；无模块清单/模块 CLI |
| 合并后 master configure | `cmake --preset linux-dev` | exit 0（40.4 s） |
| 合并后 master 重建 | `cmake --build --preset linux-dev`（后台，`-j2`，资源采样 `.build/mod_build_resources.log`） | 进行中；过程中发现并修复 3 处合并冲突解决遗留的编译断点（见 R2） |

## R2 — 合并断点修复（2026-12-25 18:08–18:16）

| 文件 | 错误 | 修法 | 提交 |
| --- | --- | --- | --- |
| `src/dataset/dataset_store.h` / `dataset_store_samples.cpp` | `const QString& datasetVersionId` 重定义（master 自动合并的参数行 + PR 的可选尾参） | 去掉 master 行，保留 PR 签名 `(sampleId, limit, scanError, datasetVersionId = QString())` | `3f648b9088` |
| `src/operators/rs/rs_feature_stack_operator.cpp` | `removeFileQuiet(QString)` 不能绑定 `const std::string&` | `stagedOutPath.toStdString()` | `3f648b9088` |
| `src/agent_ops/operations_coordinator.cpp` | `deps.autonomyPolicy` 为 `std::optional<AutonomyPolicy>`（master 类型），PR 辅助函数按非 optional 写 | `effectiveOpsAutonomyPolicy` 改为 optional 语义（nullopt → holder 生效策略） | `3f648b9088` |

## R3 — 模块系统实现（2026-12-25 18:16–18:25）

| 项 | 命令 | 结果 |
| --- | --- | --- |
| 模块划分 | 由库链接图计算 + 拆分 `task_center`/`workflow_runtime` 破除模块级环 | 51 模块 / 6 层，模块图无环，依赖只指向同层或更低层 |
| `cmake/modules.json` | 51 模块、79 库 target + 3 excluded（`exprs_sdk`、`layer_tree_plugin`、`processing_plugin`） | 覆盖 82/82 `src/**` 库 target |
| `python3 scripts/dev/modules.py check` | 清单结构 + 覆盖 + 文本链接边（Wiring） | `modules=51 layers=6 library_targets=82 link_edges=226` → **OK**（exit 0） |
| `python3 scripts/dev/build_module.py platform --dry-run` | 解析 registry → 打印 cmake 命令 | `cmake --build --preset linux-dev --target sicnu_platform` |
| `python3 scripts/dev/build_module.py processing --with-deps --dry-run` | 依赖闭包（依赖优先拓扑序） | `sicnu_geospatial sicnu_platform sicnu_runtime sicnu_data sicnu_operators_core qgis_core sicnu_sdk sicnu_processing` |
| `python3 scripts/dev/modules.py includes` | 跨模块 include 方向报告（债务报告） | 1,131 跨模块 include，77 条违反 19 对（主要 `→ agent` 的 jsonio.h、`→ platform` 的 portable.h） |
| 提交 | `git commit` | `3c0dcf4dfa`（feat(modules)） |

## R4 — 合并后 master 全量重建完成（2026-12-25 18:25–19:03）

| 项 | 命令 / 来源 | 结果 |
| --- | --- | --- |
| configure 期模块校验 | `cmake --preset linux-dev`（38.7 s） | `SicnuModules: 51 modules, 223 cross-module link edges validated -> .build/linux-dev/sicnu-module-graph.json`，exit 0 |
| 追加合并断点（3 处） | `cmake --build --preset linux-dev` 迭代 | `tests/test_provider_http.cpp` 残留 `std::vector<NamedTensor> outputs;` 声明；`src/app/obia/rs_obia_main_window.h` 缺 `friend struct RsObiaWindowTestAccess;`；`tests/test_exprs_ipc.cpp:608` `delivered` → `state->delivered`（合并后 master 本身的编译错误） |
| 全量构建 | `cmake --build --preset linux-dev`（后台 `-j2`） | **exit 0**（19:03:28，`[1919/1919] Linking CXX executable tests/test_app_jsonio_sites`） |
| 模块门接线 | 根 `CMakeLists.txt` 调 `sicnu_apply_module_registry()`；`tests/CMakeLists.txt` 新增 `module_registry` 测试（`modules.py check --build-dir <build> --json`，LABELS FAST） | 待随 R5 一起验证 |
