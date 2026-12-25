# FINAL_REPORT — modularize-project-202612

Branch: `zcode/modularize-project-202612`（从合并后的 `origin/master` = `c510955438` 切出）
Worktree: `../exp-rs-foundation-fast-suite-green-202612b`

## 结果（Oracle 对照）

| # | 完成条件 | 证据 | 状态 |
| --- | --- | --- | --- |
| 1 | `REVIEW.md`：合并后架构事实 + 划分依据 | `.planning/modularize-project-202612/REVIEW.md`（3 个只读子代理：CMake 目标图 / include 耦合 / 构建测试接线） | ✅ |
| 2 | 机器可读模块清单 + 检查器（覆盖 `src/**` 全部库 target、name/layer/directory/target/depends_on、无环、层序、实际 link ⊆ 声明、exit 0） | `cmake/modules.json`（51 模块 / 6 层 / 79 拥有 target + 3 excluded 覆盖 82/82）；`cmake/SicnuModules.cmake`（configure 期校验，`51 modules, 223 cross-module link edges validated`）；`scripts/dev/modules.py check` → `modules=51 layers=6 library_targets=82 link_edges=223` → OK | ✅ |
| 3 | 按模块编译：`build_module.py <module>` 只构建该模块及声明依赖；全部注册模块 target 可 `cmake --build --preset linux-dev --target` exit 0 | `build_module.py` 51/51 exit 0；`module_<name>` 聚合目标 51/51 exit 0；删对象实测：`platform` 仅 2 步、`lab_pack --with-deps` 仅 4 步（grader+lab_pack，platform 最新） | ✅ |
| 4 | 全量构建 `cmake --build --preset linux-dev` exit 0 | 合并后 master 重建 exit 0；jsonio 迁移后 3385 步 exit 0；OBIA 修复后 1259 步 exit 0 | ✅ |
| 5 | 文档：`docs/architecture/module-map.md` + `docs/repo-layout.md` 同步 | `module-map.md` 由 `modules.py graph --format markdown` 生成（层表/模块表/mermaid）；`repo-layout.md` 增加 Modules 节；`scripts/dev/README.md` 增加两个工具条目 | ✅ |
| 6 | 既有测试仍可构建；新增模块图检查在验收命令中运行并 exit 0 | 全量构建含全部 1,669 Catch2 测试目标 exit 0；`module_registry` ctest（LABELS FAST）：`ctest --preset linux-dev -R '^module_registry$' -j1` → **1/1 Passed** | ✅ |

## 交付内容

1. **模块划分**（D-002）：51 模块 / 6 层（platform → foundation → engine → services → application → shell）；由库目标链接图（254 边 DAG）计算模块依赖；拆出 `task_center`（来自 processing）与 `workflow_runtime`（来自 workflow）打破模块级 SCC；`python` 按 D-007 移到 L3。
2. **模块系统**：
   - `cmake/modules.json`（schema `sicnu.modules/1`）单一事实来源；
   - `cmake/SicnuModules.cmake`：configure 期覆盖/层序/无环/实际 `LINK_LIBRARIES` 边校验（漂移 `FATAL_ERROR`），`SICNU_MODULE` 属性，每模块 `module_<name>` 聚合目标，写 `<build>/sicnu-module-graph.json`；
   - `scripts/dev/modules.py`：`check/list/show/closure/graph/includes`（stdlib，0/1/2 退出码，`--json`）；
   - `scripts/dev/build_module.py`：按模块编译（`--with-deps`、`--dry-run`、`--list`、`--configure`）；
   - `tests/CMakeLists.txt`：`module_registry` ctest 门（FAST）。
3. **边界修复**：
   - `agent/harness/jsonio.h` → `src/platform/jsonio.h`（96 文件 include/文档/扫描脚本；破除 10 个直接 include 2-cycle）；
   - include 方向违规 77 条/19 对 → **0**（补声明 `platform`、`cli→plugins/python`、`python→display/jobs` 并移 `python` 到 L3）；
   - 合并遗留编译断点 8 处 + 合并语义冲突 1 处（`cancelActiveTask` 补 `discardPendingScratch()`，`test_obia_main_window` 120 assertions/14 cases 全绿）。
4. **测试**：新增 `scripts/dev/tests/test_modules.py`（15 例）；`python3 -m unittest discover -s scripts/dev/tests -t scripts/dev` → 91 tests OK。

## 提交

- `3c0dcf4dfa` feat(modules): module registry, configure-time validation, per-module build CLI and docs
- `3f648b9088` fix: compile breaks left by the all-PR merge resolutions
- `982c2f1448` chore(planning): modularize-project-202612 — GOAL, decisions, evidence ledger
- `4947c2fbaa` fix: remaining merge-resolution compile breaks (provider_http, obia test seam, exprs_ipc)
- `e945370e29` feat(modules): wire registry validation into configure + module_registry test
- `041ec784fd` fix(app): restore cancel-path pending scratch cleanup in OBIA window (merge conflict 9024 vs 1ef2)
- `67a434e26d` feat(modules): move jsonio.h to src/platform, declare header deps, move python to L3; regenerate module map
- `8031dee391` chore(planning): modularize-project-202612 — R5/R6 evidence, D-007/D-008, review sync

## 遗留债务（记录在案，未在本轮处理）

见 `REVIEW.md` §6：`qgis_core`/`qgis_gui` 巨石（66% LOC）、`operators ↔ processing` 双向 include、`qgis_analysis → sicnu_processing`、`sicnu_core → app/python`、`plugins_framework → agent`、`data/dataset/experiment → runtime`、root 顺序敏感 58 条前向引用、跨目录源文件编译与 8 份 sha256 重复实现、`src/verify` 与 `src/verification` 双验证核心、测试 9 库重栈与直接编译生产源码的测试、`${CMAKE_SOURCE_DIR}/src` 全局 include 根（头文件无公私边界）。

## 约束遵守

- preset-only（`linux-dev`）、`-j2` 上限、无新建 build 目录；未改 `.github/workflows/**`；未 force push；未触碰 `master`（仅本地分支提交，未推送）。
- 未新增第三方依赖；`src/core`/`src/gui` 上游代码零改动（仅边界声明）。
