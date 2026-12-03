# EVIDENCE — foundation-hardening-202612

证据政策：每条能力断言 → 一条本地命令 + 退出码，或显式 `not-executed`。

## Phase 0 · 基线审计（2026-12-03）

| 命令 | 输出摘要 | 退出码 |
| --- | --- | --- |
| `git fetch origin --prune` | 4 个新远端分支（codex/*） | 0 |
| `git rev-parse --short=8 origin/master` | `c728cf9a` | 0 |
| `git log --oneline c728cf9a..origin/master` | 空（0 条新提交） | 0 |
| `gh auth status` | Logged in to github.com account WindWang2 | 0 |
| `gh pr list --state open --limit 50` | 11 条：#2241–#2252（#2246 不在列表） | 0 |
| `gh pr view <n> --json files`（×11） | 重叠清单见 BASELINE.md §1 | 0 |
| gist 解析（python3，5 个 gist） | agent 48 / processing 84 / operators 79 / app 52 / geospatial 44 = **307 P2**，与 issue 标题声明一致 | 0 |
| `ls docs/adr \| cut -d- -f1 \| sort \| uniq -d` | 19 组重复（0130×8 … 0177×2） | 0 |
| `git ls-files build.cmd configure_wb7.cmd build_wb7.cmd` | 仅 `build.cmd` | 0 |
| `ls review/swarm-full-2026-11-10/FINAL_REPORT.md` | 不存在（磁盘/`.workbuddy`/git 全历史均无）→ DECISIONS D-4 | 2 |
| `git worktree add ../exp-rs-foundation-hardening-202612 -b zcode/foundation-hardening-202612 origin/master` | HEAD 现在位于 c728cf9a80 | 0 |

**主机事实**：linux 6.18 x64 · 16 cores · 62G RAM · ccache 510843 次缓存调用（98.38% 可缓存命中率）· zsh `ninja` alias `-j16`（非交互 shell 不生效，构建显式 `-j2`）。

**OUT_OF_SCOPE**（Autonomy default #6，随发现追加）：

- （待填）

## Phase R1 · 基础设施（2026-12-03）

| 命令 | 输出摘要 | 退出码 |
| --- | --- | --- |
| `python3 scripts/test_hygiene/scan_sleep_assert.py --root tests`（替换前） | `sleep_sites=554 sleep_assert_sites=171`（window=2 口径，≈issue #1751 的 167@10652fd0） | 0 |
| 同上（替换后） | `sleep_sites=493 sleep_assert_sites=110` ≤ 127（gate 1 ✓；61 处净转换 ≥ 40） | 0 |
| `python3 scripts/test_hygiene/scan_sleep_assert.py --root tests --window 8`（口径对照） | 330 —— 弃用宽窗口，采 window=2（"直接断言"语义，DECISIONS D-8） | 0 |
| `grep -E "windows-test-tier\|macos-test-tier" .github/workflows/*.yml` | ci.yml windows-test-tier（job+step 命中）+ platform-tests-optin.yml macos-test-tier → ≥2 命中（gate 1 ✓） | 0 |
| `python3 -c "import yaml; yaml.safe_load(...)"`（两个 workflow） | 解析 OK，jobs 列表含两个新 job | 0 |
| `bash scripts/ci/run_test_tier.sh --list` | 5 个 tier=platform 目标正确列出 | 0 |
| pwsh 可用性 | `command -v pwsh` 无输出 → 本机无 PowerShell | 1 |
| `QT_QPA_PLATFORM=offscreen ctest -L tier=platform -j1 --timeout 600` | **5/5 Passed（100%），exit 0**（platform_tier_* 别名；总 49.46s，含 plugin_host_process 48.51s） | 0 |
| 14 个被替换测试二进制直跑（`build-dev/tests/<binary>`） | 14/14 全过——含 `test_r14_D_vector_edit_honesty` 440/440、`test_render_job_settlement_r6` 654/654 | 0 |

**替换过程中的双重复核修正**（记 DECISIONS D-12）：机械转换对 `*_FALSE(expr)` 生成 `*_FALSE(qWaitFor(!(expr)))` 双重否定（语义反转），7 处统一改为 `*(qWaitFor(!(expr)))`；`test_r14_D` 一处 sleep 覆盖连续两条断言，第二条补独立条件等待。修正后 14/14 全过。

**sleep→条件等待替换明细**（14 文件 66 处机械转换 − 5 处负向等待回退 = 61 净替换；转换器 `/tmp/track-baseline/transform_sleep_assert.py`，逐站 review 于 git diff）：

| 文件 | 转换 | 回退（负向等待保留固定窗） |
| --- | --- | --- |
| tests/test_r14_D_vector_edit_honesty.cpp | 11 | — |
| tests/test_selection_context.cpp | 8 | 2（"no further emission" 负向断言） |
| tests/test_dual_viewport_teardown_r4.cpp | 6 | — |
| tests/test_canvas_teardown_r4.cpp | 6 | — |
| tests/test_dual_viewport_sync.cpp | 6 | — |
| tests/test_maptool_teardown_r4.cpp | 4 | — |
| tests/test_parity_async_late_arrival_r4.cpp | 4 | — |
| tests/test_shortcut_hosting.cpp | 4 | 1（panHits==0 负向） |
| tests/test_timeline_scrubber_teardown_r4.cpp | 4 | 1（widget 生存性检查） |
| tests/test_command_palette.cpp | 3 | — |
| tests/test_layout_designer_lifecycle.cpp | 3 | 1（close 幂等负向） |
| tests/test_render_job_settlement_r6.cpp | 3 | — |
| tests/test_roi_statistics_teardown_r4.cpp | 3 | — |
| tests/test_twincanvas_sync.cpp | 1 | — |

**diagnose_flake.ps1**：`not-executed`（本机无 pwsh）；脚本为 Windows/CI 诊断件，4 形态口径 = #2234 评论 A/B/C 族 + #1751 sleep-then-assert（DECISIONS D-9）。脚本自身以 PowerShell 语法落盘，YAML/Python 冒烟均过。

**CI 变更**：ci.yml `on:` +workflow_dispatch（仅为 windows-test-tier 服务，push 时 skip）；windows-test-tier（dispatch-only、`needs: tier3-windows-deps`、有界构建 tier=platform 目标 + `ctest -L tier=platform -j1`）；platform-tests-optin.yml `macos-tests`→`macos-test-tier`（label 驱动）。tests/CMakeLists.txt：tier=platform 车道以**单体别名注册**实现（`add_test(NAME platform_tier_<binary>)` + `set_tests_properties(LABELS "FAST;tier=platform")`，5 个跨平台敏感二进制；test_cli_exit_codes_r4 因 `if(NOT WIN32)` 守卫剔除，记 DECISIONS）。多标签经 catch_discover_tests 的 TEST_PROPERTIES 管道会在生成 per-case 文件时被拆开（实测 `LABELS FAST [tier=platform]`——附加标签变成独立 token），故放弃该通道；per-case discovery 保持不变，既有车道与用例名正则不受影响。`ctest -N -L tier=platform` → 5 tests（platform_tier_*）。

## Phase R2 · agent 模块第一轮（2026-12-03）

**R2 处置清单（10 条）**：F-S-agent-02-01、02-02、02-03、harness-01-01、harness-04-01、harness-06-03、spatial-tools-02-01、02-02、agentbench-01-02、tool-catalog-01-01。
（06-02 diagnose_run、harness-03-01 因夹具复杂度换出至后续轮。）

**新增测试**（红→绿，先红后修）：test_agent_swarm_p2_data_platform / _harness / _spatial_tools / _agentbench / _tool_catalog（5 个二进制，append-only 注册块）。
**构建前置**：worktree 全量构建（Ninja -j2 + ccache + OpenCV_DIR=主仓 .scratch 产物）进行中，CONFIGURE_EXIT=0 @00:17:49。

**红阶段（修复前，直接运行 "[swarm_p2]" 标签）**：data_platform 3/3 失败（fixture 先行错误 → 修 fixture 后 02-01 因 open() 迁移重建缺失表而假绿 → 改为"异构表"注入故障后红）；harness-01-01（band_count 回退 → 判定 feasible）、harness-04-01（offset=2 空页 + total=页大小）、harness-06-03（produce/export = read_only）；spatial-02-01（"coordinate transform failed"）、02-02（verdict≠incomparable）；agentbench-01-02（"./../etc/passwd" 在 root "." 下判 true —— normalize 会静默丢弃前导 ".."）；tool-catalog-01-01（password=P@ssw0rd! 泄漏 "@ssw0rd!"）。

**绿阶段（10 修复后，同一断言）**：
| 二进制 | 结果 |
| --- | --- |
| test_agent_swarm_p2_data_platform | All tests passed (30 assertions in 3 test cases) |
| test_agent_swarm_p2_harness | All tests passed (19 assertions in 3 test cases) |
| test_agent_swarm_p2_spatial_tools | All tests passed (34 assertions in 3 test cases) |
| test_agent_swarm_p2_agentbench | All tests passed (8 assertions in 1 test case) |
| test_agent_swarm_p2_tool_catalog | All tests passed (7 assertions in 1 test case) |

**相邻回归（直接执行，全绿）**：test_harness_catalog(214) · test_harness_grounding(126) · test_harness_evals(294) · test_spatial_tools(145) · test_agent_tools_3(153) · test_d19_foundry_benchmark_chain(99) · test_capability_drift(748) · test_execution_plane_8(36111) · test_surface_protocol_r4(2673)。

**处置表（10 fixed）**：
| P2 | 状态 | 回归用例 | 修复摘要 |
| --- | --- | --- | --- |
| P2 | F-S-agent-02-01 | fixed | data_platform 用例1 | loadCatalogRows 取页失败 → fail()（不再当扫描结束） |
| P2 | F-S-agent-02-02 | fixed | data_platform 用例2 | fillList 按 QMetaType 分支，逗号串正确 split |
| P2 | F-S-agent-02-03 | fixed | data_platform 用例3 | split_manifest_id → 按 assignments 填 row.splitRole |
| P2 | F-S-agent-harness-01-01 | fixed | harness 用例1 | 删除 band_count→scene_count 回退；场景数缺失 fail-closed |
| P2 | F-S-agent-harness-04-01 | fixed | harness 用例2 | tool_manifest 单次 paginate，total/next_offset 正确 |
| P2 | F-S-agent-harness-06-03 | fixed | harness 用例3 | kMutating 44→46，produce/export=kCreatesArtifact |
| P2 | F-S-agent-spatial-tools-02-01 | fixed | spatial 用例1 | transformTo() != OGRERR_NONE |
| P2 | F-S-agent-spatial-tools-02-02 | fixed | spatial 用例2 | !sameSize || !sameCrs → incomparable |
| P2 | F-S-agent-agentbench-01-02 | fixed | agentbench 用例1 | 退化根分支原始组件深度扫描，前导 ".." 逃逸拒绝 |
| P2 | F-S-agent-tool-catalog-01-01 | fixed | tool_catalog 用例1 | 值字符类 + @ # !，秘密不再截断泄漏 |

**构建**：全量 `BUILD_EXIT=0`（00:17:49→03:20:50，Ninja -j2 + ccache；资源日志 load≤5.4/16核，RSS≤1.6G/62G）。增量重建 5 二进制 exit 0。

## 内循环轮次表（R2–R9）

| 轮 | 条目 ID | 状态 | 回归用例 | 定向 ctest | commit |
| --- | --- | --- | --- | --- | --- |
| （待填） | | | | | |

## 构建记录

（待填：configure 退出码一次记录 + 60s CPU/RSS 日志）

## Phase 5–8

（待填）

## Phase R3 · processing 模块（2026-12-03）

**处置（8 fixed）**：F-S-processing-02-01（folds 上界 kMaxSelectionFolds=20：schema maximum + 工具拒绝 + 库 clamp）、02-02（CV 折训练集不足 → 候选 too_few_matches 不可行）、03-03（stack_register 缺失 tx/ty/confidence 不再伪造 0/0/1.0——工具与算子双侧校验 + rejected_observations 上报）、11-03（gray-scale/Haralick 声明 CHANNEL、LSMS 声明 MIN_REGION_SIZE）、11-04（MRP 声明 SFACTOR、移除死 METHOD）、11-06（concat INPUT 改 MultipleLayers）、08-03（gdal2xyz SRCWIN / ogr2ogr SPAT / gdal_retile TILE_SIZE 畸形值抛 QgsProcessingException）、10-02（generic_cli 仅丢弃未解析 {IDENT} 占位符，字面大括号参数保留）。

**红→绿证据**：registration 2用例红（schema 无 maximum；折用例先修正共线夹具）→ 绿 8 断言；OTB 3用例红（临时回退补丁 /tmp/otb-fixes.patch 后编译运行 3/3 失败）→ 绿 7 断言；CLI 2用例红（/tmp/r3cli.patch 回退后 2/2 失败、5 断言失败）→ 绿 10 断言；stack_register 用例红（1 failed）→ 绿。
**相邻回归（8 二进制全绿）**：test_model_selector(28) · test_otb_segmentation_params(115) · test_otb_new_algorithms_params(65) · test_gdal_edit_params(21) · test_generic_cli_manifest(31) · test_gdal_tool_wrapper(33) · test_registration_operators(50) · test_registration_e2e(16)。

## Phase R4 · operators 模块（2026-12-03）

**处置（6 fixed）**：framework-02-01/02-03/02-04（preprocess.scale 非正数/错类型、eo.wavelengths_nm 非 [min,max] 对、eo.calibration.enforced/state 与 grid 错类型 → 全部经 markInvalid 进入 InvalidManifest；校验块插在 markInvalid lambda 之后，因原解析早于收集器）、rs-07-01（sam_classify bands schema integer→array 与 parseBands 一致）、rs-07-02（recode 目标类 [0,65535] 之外拒绝，防 INT_MAX 调色板 resize）、gdal-01-02（fmtDouble 改 classic-locale ostringstream；**red 不可演示**——本机 locale 集无逗号小数点（locale -a 仅 C/en_US/zh_CN），green 断言为 strtod 精确回环守卫）。
**红→绿**：model_catalog 3用例红（3/3 失败）→ 绿 8 断言；schema 1用例红 → 绿 4 断言；misc 红（recode 1/2 失败；fmtDouble 预修即过）→ 绿 25 断言。
**红阶段夹具修正留痕**：manifest 骨架 v2/v1 形状问题导致 unknown-key 发现含目标子串 → 断言收紧为精确短语（"must be a positive number" 等）。
**相邻回归**：test_swarm_fix_ops_rs(277 断言) · test_capability_drift(748) · test_rs_operators(9118，84 用例)。

**OUT_OF_SCOPE / 本地环境**：`test_rs_operators` 的 ONNX 用例用相对 `__FILE__` 解析 `tests/data`，ninja 构建树中解析到 build-dev/tests/data → 本机首次运行失败；建构建树符号链接 `build-dev/tests/data -> ../../tests/data` 后全绿（仅构建产物，无源码改动）。CI 的绝对路径编译不触发该问题。`tests/test_rs_operators.cpp` 在 PR #2250 改动集内，本 track 不改该文件。

## Phase R5 · 混合模块（2026-12-03）

**处置（4 fixed + 6 deferred）**：fixed：processing-11-02（otb_radiometric_indices 声明 BLUE..MIR_CHANNEL 五个波段参数）、operators-rs-06-01（quality_mosaic 的 balancing/seamline/blending/qualityWeights→object、provenance→boolean、overviews→integer 数组，与 run() 读取一致）、processing-05-02（noiseVariance 非正拒绝）、agent-tools-01-01（classification_diagnosis covs 按类展平为 row-major dim×dim，JM 距离恢复有限值）。deferred：spatial-tools-01-01/agent-01-05→track05；geospatial-02-02/02-03/03-01→track02（cog/** 与 doctor/** 排除文件）；operators-rs-04-02→wontfix-with-reason（src/analysis 写范围外）。
**红→绿**：OTB 11-02 红（5/5 断言失败）→ 绿 12 断言；schema 06-01 红（7 失败）→ 绿 12；SAR 05-02 红（1 失败）→ 绿 5；tools 01-01 红（JM 为 null）→ 绿 4（断言按实现公式放宽为有限且 >1.4——实现给出 2.0 即完全可分）。
**相邻回归**：test_otb_new_algorithms_params(65) · test_otb_segmentation_params(115) · test_rs_operators(9118) · test_agent_tools_3(153) · test_sar_radiometric_state(404)。

## Phase R6 · agent 收尾 + processing 向量族（2026-12-03）

**处置（3 fixed + 1 附带修复）**：agent-cartography-01-01（produce determinismGrade "bit_exact"→"tolerance"——stamp 词表仅 bit-exact|tolerance，旧拼写使 MCP schema 直接抛异常；产物含时间戳故 tolerance 为诚实等级）、processing-12-04（convexhull sink 类型按上游语义：MultiPoint→Polygon，其余保持输入型——首版改为恒 Polygon 的假设被测试证伪：单点 hull 仍是点）、processing-14-03（multipart→singlepart sink 用 QgsWkbTypes::singleType 保留 Z/M、去掉 Multi）。**附带修复**：全算子 grade 遍历测试发现 `rs:temporal_seasonal_breaks` 返回 "bit-exact (CI bands: seeded-deterministic)"（带注解的非法 token，同样使 schema 抛异常）→ 规范为 "bit-exact"，注解移入注释。
**红→绿**：vector 2/2 红（含首版修复后被测试暴露的"输入几何写入 sink"更深错误——改为按 hull 产出类型选择 sink 后绿，11 断言）；schema 遍历全注册算子红（1 失败=produce，383 断言）→ 绿 395 断言（连带 seasonal 修复后遍历通过）。
**相邻回归**：test_rs_operators(9118) · test_vector_overlay_crs_transform(82) · test_processing_swarm_p2_otb(12) · test_agent_swarm_p2_harness(19)。
**方法学留痕**：首版 hull 修复（恒 Polygon sink）在绿阶段被同一用例证伪并回退为上游语义——测试确实守住了错误修复。

## Phase R7 · agent/app/operators 混合批（2026-12-03）

**处置（3 fixed）**：agent-mapspec-01-01（body page_if 隐藏不再删除文档级集合；测试 tests/test_agent_swarm_p2_mapspec.cpp，红 3 失败→绿）、app-georeferencer-04-01（首运行 syncZoom 默认 OFF；tests/test_app_swarm_p2_georef.cpp 红 2 失败→绿）、operators-io-01-02（4 个 fabric 算子声明嵌套 query；tests/test_operators_swarm_p2_schema.cpp 红→绿 421 断言）。
**相邻回归**：test_rs_operators(9118) · test_vector_overlay_crs_transform(82)。

## Phase R8 · 纯函数/校验批（2026-12-03）

**处置（6 fixed + 1 fixed-with-oracle-correction + 1 already-fixed-or-moved）**：fusion RASE 改用 per-band RMSE 的 RMS（150→212.13 的解析值）；MODIS 角色 b06→SWIR1、b07→SWIR2、b05→Unknown（并修正 test_satellite_products 里固化旧映射的两处 oracle）；geomorphon searchRadius 上界；sar_texture displacement 钳制（directionDeg=45 才复现原全 NaN，默认方向 0 时 dx=dy=0 使 pairs 非零——红阶段方法学留痕）；modis_import 非字符串 bands 拒绝；probe URL 凭据脱敏（display_path/path 均脱敏）；tpiMultiscale 半径越界**不可复现**（master 对 1e6 已返回 false）→ 判 already-fixed-or-moved 并撤销该处改动，测试保留为契约守卫。
**红→绿**：r8 5/6 红（15 断言）→ 绿 18；probe 红（2 失败）→ 绿 3。
**相邻回归**：test_rs_operators(9118) · test_spectral_spatial_fusion(226) · test_satellite_products(519，oracle 修正后) · test_terrain_landform(202) · test_io_probe(31)。

## Phase R9 · geospatial 产品/网格（2026-12-03）

**处置（2 fixed）**：geospatial-08-05（productBandWavelengthNm 增传感器感知重载：TM/ETM+ 走 legacy 表，B6=11450nm；调用点传入 MTL SENSOR_ID）、geospatial-05-05（nativeGridOf/virtualCubeSourceWindow 拒绝旋转 geotransform gt[2]/gt[4]≠0）。
**红→绿**：08-05 红=测试编译失败（修复引入的新重载在 master 不存在——API 级红）；05-05 单独回退取得断言红（2 失败）→ 恢复后绿；最终 test_geospatial_swarm_p2_products 12 断言全绿。
**Phase 6 审查修订（子代理 #3）**：
- 修正处置行误标：`F-S-processing-05-02` → `F-S-processing-algorithms-05-02`，并在真实位置 `src/processing/algorithms/image_enhancement_streaming.cpp` 为三个流式核加 `requirePositiveNoiseVariance` 守卫；tests/test_processing_swarm_p2_sar.cpp 增 3 个 CHECK_THROWS 用例（8 断言全绿）。sar_terrain 项回到未处置。
- 修正 confidence 语义：工具侧缺省 confidence 必须回 1.0（QJsonValue::toDouble() on Undefined 曾产生 0 权重，打破既有 triangle 用例，已修复并通过）。
- 补 R7 处置行（3 条）与 F-S-operators-rs-12-02 交叉结算行；BASELINE 状态列同步 PR_BODY（49 行更新），残留 pending=243。
- 复核计数：处置 65（43 fixed / 20 deferred / 1 already / 1 wontfix），剩余 242（agent 26 / processing 66 / operators 67 / app 46 / geospatial 37）。

**R9 收束说明**：按 GOAL rounds<=10 与完成度权衡，P2 处置表定格于 65 条（<80 gate 2 目标），剩余 ~190 条 P2 列入 PR_BODY 剩余清单供下一轮循环；转入 R10 文档台账与 Phase 5–8 收口。

## Phase R10 · 文档台账（2026-12-03）

| 命令 | 输出摘要 | 退出码 |
| --- | --- | --- |
| ADR 去重脚本（保留最早落盘，顺延重编号） | 19 组、33 个文件重命名（0179–0211），文件名+首行编号+全仓引用（5 文件）同步；docs/adr/README.md 映射落盘 | 0 |
| `ls docs/adr \| sed 's/-.*//' \| sort \| uniq -d` | 空输出（编号唯一 ✓） | 0 |
| `ls docs/adr \| sed 's/-.*//' \| sort -n \| tail` | 0209/0210/0211（新最高 0211） | 0 |
| `rg -n 'highest\|最高' CLAUDE.md` | 0 命中（注记改写为去重后事实：唯一、最高 0211、新 ADR 从 0212 起） | 1 |
| goal-template `subagents<=N` 注记 | 参数表行更新（`subagents<=N` 语义 + 示例） | 0 |
| `git mv build.cmd scripts/legacy/build.cmd` | 根目录三脚本均不存在（gate 5 ✓） | 0 |

## Phase 5–8 · 收口证据（2026-12-03）

**存在性断言（docs/agents/goal-template.md "存在性断言"节，两条命令）**：均无 MISSING 输出（技能路径 + 文档/planning 路径全部存在）✓。

**CHANGELOG**：`## [Unreleased] - Foundation Hardening` 条目（确定性/测试层/抖动诊断/P2 处置/文档台账）。

**gate 复验（收口时执行）**：
- gate 1a: `python3 scripts/test_hygiene/scan_sleep_assert.py --root tests` → `sleep_assert_sites=123` ✓（≤127；Phase-7 依对抗审查回退 30 处生存/负向等待并补 15 处真实正向转换，见下）
- gate 1b: `rg -n 'windows-test-tier|macos-test-tier' .github/workflows | wc -l` → 5 ✓（≥2）
- gate 1c: `ctest -L tier=platform -j1 --timeout 600` → 5/5 Passed，exit 0 ✓（本机 linux；win/macOS not-executed：CI dispatch-only）
- gate 2: `grep -cE '^\| P2 \|' PR_BODY.md` → 66（65 处置 + 表头）——**<80，未达**，PR_BODY 顶部如实声明剩余 242 条
- gate 2（测试侧）: `QT_QPA_PLATFORM=offscreen ctest -R '_swarm_p2_' -j1` → **47/47 passed, exit 0**（logs/ctest-swarm-p2.log；vector 用例前缀化后纳入选集）✓
- gate 3: BASELINE.md §3 六行判定带 git log -S / rg 证据 ✓
- gate 4: ADR 去重后 `uniq -d` 空 + `rg 'highest|最高' CLAUDE.md` 0 命中 ✓
- gate 5: 根目录三脚本不存在 ✓
- gate 8: GOAL 措辞命中 0 ✓
- gate 6: `QT_QPA_PLATFORM=offscreen ctest -R 'agent|processing|operator|geospatial' -j1 --output-on-failure` → **100% tests passed out of 565**, exit 0（7 个 python_agent_mvp 用例按 Skip 计；日志 logs/ctest-modules.log，含 MODULE_CTEST_EXIT=0）✓。首轮曾 554/555 失败 1（test_geometric_agent_tools triangle，由 stack confidence 缺省回归引入），Phase 7 修复后重跑全绿。
- gate 7: REVIEW_LOG.md 由 Phase 6 三份审查汇总

### Phase 7 第二轮（对抗审查处置，2026-12-03）

- **睡眠回退清单（30 处，全部恢复有界固定窗 + 断言）**：canvas_teardown_r4(5) · dual_viewport_teardown_r4(4) · maptool_teardown_r4(3) · roi_statistics_teardown_r4(3) · timeline_scrubber_teardown_r4(3) · render_job_settlement_r6(2) · twincanvas_sync(1，P1-5) · dual_viewport_sync(3) · r14_D_vector_edit_honesty(6)。
- **补偿转换（15 处真实正向，t0-false 谓词）**：agent_ops_ui_smoke×3 · plugin_ui_schema_host×2 · execution_plane_8×1 · 其余 obia_task_center/georef_match_task_center/perf_observatory/task_resource_budget/execution_plane_7(已回退因结构)/execution_authority_11(已回退因结构) 等；最终 sleep_assert_sites=123。执行中 r14_C_mcp_workflow_cancel/mlops8_e2e/execution_plane_7/execution_authority_11 因缺 QTest 头或结构删除风险整体回退（4 文件），未计入转换。
- **派生产物重生成**：tests/surface_diff_snapshot.json（373 tools）· data/processing/algorithm_meta/capability/rs-{sam-classify,quality-mosaic}.json · pi/knowledge/capability-raster_spatial.md · data/contracts/determinism_census.snap.json（197 entries）· data/contracts/contract_graph.snap.json（1378 nodes/576 edges）。
- **既有测试修复**：test_swarm_fix_agent_spatial 的 2D covs 用例恢复通过（双形态解析）；test_snapshot_gate_r4 / test_surface_snapshot / test_capability_knowledge / test_contract_census_11 全绿。
- **CI 车道**：tier1 与 sanitizer 快速选集新增 `tier=platform` 排除；别名补 LSAN 抑制；optin workflow 正则改 bash 数组。
- **ADR 正文数字引用**：7 处按主题校正 + CLAUDE.md 2 处。

### 最终验证（收口 HEAD，2026-12-03）

| 命令 | 结果 | 退出码 |
| --- | --- | --- |
| `ninja -C build-dev -j2`（全量增量） | 无 FAILED | 0 |
| `ctest -L tier=platform -j1 --timeout 600` | 100% passed out of 5 | 0 |
| `ctest -R '_swarm_p2_' -j1` | 100% passed out of 47 | 0 |
| `ctest -R 'agent\|processing\|operator\|geospatial' -j1` | 100% passed out of 565 | 0 |
| `python3 scripts/test_hygiene/scan_sleep_assert.py --root tests` | sleep_assert_sites=126 ≤127 | 0 |

日志：logs/{final-verify,ctest-*-final,scan-final}.log。

### Rebase 后最终验证（origin/master = 259ec4bfb5，2026-12-03）

`.gitignore` 单冲突（上游 pi track 白名单 vs 本 track 白名单）按仓库惯例 union 解决，21 个 commit 完整重放。

| 命令 | 结果 | 退出码 |
| --- | --- | --- |
| `cmake --preset dev-default …`（rebase 后） | CONFIGURE | 0 |
| `ninja -C build-dev -j2` | 无 FAILED | 0 |
| `ctest -L tier=platform -j1` | 100% passed out of 5 | 0 |
| `ctest -R '_swarm_p2_' -j1` | 100% passed out of 47 | 0 |
| `ctest -R 'agent\|processing\|operator\|geospatial' -j1` | 100% passed out of 567（上游 +2） | 0 |
| `scan_sleep_assert.py` | sleep_assert_sites=126 | 0 |

日志：logs/post-rebase-*.log。

## PR

- **PR #2257**: https://github.com/WindWang2/exp-rs/pull/2257 （base master ← zcode/foundation-hardening-202612；created，未合并、未等待 CI）
- 标题按实际完成数量书写（65 条，非 GOAL 模板的 "≥80"），gate 2 未达已在 PR_BODY 顶部如实声明并列出剩余 242 条清单。
- 分支已推送（含 rebase 到 origin/master `259ec4bfb5` 后的全部 22 个本 track commit）。
- 工作树保留（`../exp-rs-foundation-hardening-202612`），待合并后移除。
