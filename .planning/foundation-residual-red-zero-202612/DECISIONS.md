# DECISIONS — foundation-residual-red-zero-202612

格式：`D-### | 场景 | 选项 | 采纳 | 依据`。Autonomy defaults 优先；每条采纳均可在 EVIDENCE.md 复核。

| ID | 场景（选项） | 采纳 | 依据 / 记录 |
| --- | --- | --- | --- |
| D-001 | configure preset：GOAL 写 `build-dev`，AGENTS.md/`CMakePresets.json` 均为 `linux-dev`，`build-dev` 不存在 | `linux-dev` | `CMakePresets.json` configurePresets 实测无 `build-dev`；GOAL「Quick Commands」处亦写 `linux-dev`。configure exit 0 见 EVIDENCE R0 |
| D-002 | Phase 0 步 3 开放 PR 比对：启动时实测 2 个开放 PR（基线写 0）——#3002（arch-debt-layer2，100 文件：src/agent·analysis·app·cli·contracts·data + docs）、#3003（hotfix master red：src/gui/CMakeLists.txt、src/plugins/host/*、tests/test_plugin_host_process.cpp） | 无 Mission ≥50% 覆盖 → 不停止；与本 track 写范围零重叠，继续 | `gh pr view 3002/3003 --json files` 全清单核对；邻接文件 `src/app/obia/rs_obia_main_window.cpp`、`src/app/display/network_probe.h` 属 #3002——本 track 对这两项（item-5 链接修复、item-11 测试新增）的改动均落在 `tests/**`，若后续需要 ≤40 行产品修复且触及上述两文件，则该条让位记 deferred-owned-by-3002 |
| D-003 | 嵌入 Python 线验证 lane：`SICNU_EMBED_PYTHON=ON` 仅存在于 `ci-full` preset；但 `ci-full` 同时 `SICNU_BUILD_OTB=ON` 且要求可选 vendored 树 `itk_ref/`——本机不存在该树（主检出亦无），ci-full 原样 configure exit 1 | `cmake --preset ci-full -DSICNU_BUILD_OTB=OFF`（独立 binaryDir `.build/ci-full`，linux-dev 保持 OFF） | configure 错误原文见 EVIDENCE R0；OTB=OFF 只影响本机不可满足的可选覆盖，嵌入 lane 的编译/链接命令不含 OTB 依赖（链接行核查见 R4/R5 证据）。ci-full 的 OTB 覆盖声明记 not-executed（环境限制，wontfix-environment 性质） |
| D-004 | lab14 源规格路径：GOAL 写 `data/labs/lab14_cartographic_mapping.labspec.json`，该文件不存在；实测源规格为 `data/labs/lab14_cartographic_mapping.lab.json`（`data/labs/data-specs/lab11_cartographic_mapping.json` 是其 data-spec 引用） | 以 `data/labs/lab14_cartographic_mapping.lab.json` 为源规格（GOAL 已预留"或 Phase 0 定位到的源规格"） | Phase 0 实测 `ls data/labs`；GOAL 授权 Phase 0 定位 |
| D-005 | 台账行口径：GOAL 的"11 项"在文本中可作多种行切分（P2 两条与 network_probe 是否单列） | 主表 11 行 = 5 基线红 + 3 P1（Rule 11/13 记一行）+ lab14 + mission + network_probe；另 2 行 P2（`execution_id.h`、`test_gdal_errors.cpp`）同表随附清偿 | gate 5 要求"含 11 行处置、状态在集合内、open=0"——13 行 ⊇ 11 行且每行状态合规；行-条目映射写进 PLAN.md |
