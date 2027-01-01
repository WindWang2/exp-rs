# fix: OCR 深审 P2/P3 清单 wave 3 —— 横切与 processing / operators 中从未认领的 43 条（内嵌清单）

## 概述

处置 OCR 深审 P2/P3 清单中"从未出现在 2026-12-20 以来任何已合入 PR 正文"的 43 条：
横切清单（#2860）31 条 + engine 清单（#2854）`EN-05` 6 条 + `EN-14` 6 条。
分支基线 `origin/master = 8610e22ff`（2026-12-31，Phase 0 起点后随每两轮一次的 rebase
推进；收尾最终基线 `b2a19931c0`，全部 gate 证据均采集于该最终基线之后）。

**处置统计：fixed 11 · already-fixed 31 · not-reproduced 1**
（deferred 0；`deferred-*` + `needs-product-track` = 0 ≤ 6）。

要点：

- **31 条 already-fixed**：延续 #3022 的教训（"从未被提及"≠"未被修复"），Phase 0 逐点核对
  发现多数条目已被 12-24 的两个 xcut P2 batch 提交（49f6b80257 数值/契约组、
  17f816c091 原子写/路径编码组）及更早批次修掉并带清单编号注释，但从未销账。本 track
  为每条补钉住测试（行为级优先：zonal/feature_select 分数 band、空 tasks、深嵌套
  sidecar、regions_file 读取上界、saveIndex 二次替换、pngw 世界文件、hillshade 有效性
  门、3 处 source-contract 组），无法确定性驱动的（Windows 代码页、跨进程 staging 竞态、
  configure 期守卫、并发拒绝路径）用源码契约钉并在用例内注明。
- **11 条真修**（每条先写失败用例，先红后绿）：
  - **X-DATA-01-F03 / X-EN-04-F12**：publish-then-swap 在 `.old` 挪开与替换 rename 之间的
    崩溃窗口留下 stable 缺失；reconcilePublishedImpl 现按清单"启动恢复"诉求先自愈
    `<stable>.old` 再走正常 reconcile（负控：两者皆无 → reconcile_missing 不变）。
  - **X-EN-01-F01**：形态学窗口预算分支的裸 throw 绕过 failMorphology，泄漏 `.morph~`
    中间产物与 GDAL 句柄 → 改走 failMorphology。
  - **X-EN-05-F01**：JobEngine::shutdown 不清 listener 槽，TaskCenter 的 listener 捕获裸
    `this`——被有界 join 放弃的 worker 迟到记录会打进已析构中心（静态析构 UAF）；
    TaskCenter::shutdown 现在引擎关闭前撤下 listener（`src/jobs/**` 不在本 track 写范围，
    修复落在调用侧）。行为级用例：shutdown 后装测试 listener，释放卡死 executor，
    迟到记录投递到新 listener。
  - **X-EN-05-F02 / X-UI-07-F04**：plugin test 的 runBounded 预算超时 detach runner 后，
    conformance 仍可能 unload/dlclose —— use-after-unload。新增 `ScopedBoundedProbe`
    全生命周期计数（含 detach 尾段），PT_RESTART 与 PT_REVOKE 两处 unload 前排水
    （30 s）；超时跳过 unload 并把 PT_RESTART 判负、PT_REVOKE 如实注明"revocation
    unverified"。端到端需真实插件 kit（cancel/crash targets），以源码契约钉并注明。
  - **EN-05-F02**：preflight 的同网格兼容块此前只镜像 runtime 阶梯的一部分
    （像素尺寸+亚像素 origin），单侧无 CRS / 南北轴翻转 / 旋转项 / 整像素错位的
    footprint 差 异都会 valid=true 而 runtime 拒绝。现按 compareGrids 的全序镜像：
    missing_crs(XOR) → axis_orientation → rotation → pixel_size → origin → extent
    （相对 1e-9），absent-facts 不虚构问题的原则保留。
  - **EN-05-F03**：融合路径忽略显式 `offset` 参数（未融合路径按 explicit-param 优先级
    应用，融合路径只应用声明的 stamp offset）→ makeNdviStage 对显式非零 offset
    拒绝融合（fail-closed，与本文件 scale/postfire 变体的既有拒绝模式一致）；
    offset=0（恒等减法）与无 offset 保持融合，位等价用例继续通过。
  - **EN-14-F02**：VRAM 容量未强制（0）时 `reservedMb += vramMb` 的 int 累加在
    极端 manifest（estimated_vram_mb=INT_MAX）下回绕破坏账本 → projected > INT_MAX
    时 typed 拒绝（拒绝路径恢复先前预留，与既有 capacity 拒绝同纪律）。
  - **EN-14-F03**：`timeoutSeconds = max(1, (m_timeoutMs + 999)/1000) + 1` 在
    timeout_ms=INT_MAX（catalog 明确接受）时 int 溢出把预算坍缩为 ~2 s → 64 位换算
    + int 顶夹取。行为级用例：2.5 s 延时响应在 INT_MAX 预算下到达。
  - **EN-14-F05**：exact-dedup 键 `llround(v*100)` 把 x=0 与 x=0.001（IoU<1，NMS 本应
    双保）并成一 → 键改 float 位模式精确键（-0.0f 归一；非有限/越界仍拒）。
- **not-reproduced（1 条）**：X-EN-03-F10——清单描述在上游即被截断（仅存
  `[已知:R1/150-14 同类新站点]` 指针，该已知缺陷单在仓库与全部 planning 文档中不可考）；
  最小复现尝试记录于 DECISIONS D6（HEAD 与审查期基线站点核对 + 10 个 wrapper 的
  EXTRA 处理横向一致 + EXTENT/PIXEL_SIZE 校验硬化在位）。
- **P0 (out of scope)**：无。
- **REMAINDER 声明**：engine 清单其余 ~190 条从未被提及条目（`EN-02`、`EN-21`、
  `EN-12`、`EN-11` 等）与 `X-BUILD-01-F06`（`.github/**`，No-CI 硬规则）不在本封闭
  清单内，留待后续 wave。

**复核**：独立审查 #1（Phase-0 基线复核）与 #3（Standards/Completion gate）均 PASS；审查 #2 子代理因宿主会话挂起被停止（未返回报告），依规则由主代理内联完成对抗审查（未追加名额）——补出并修复 `executeBounded` 探针未入排水门、PT_REVOKE 后收尾 unload 绕过排水门、extent 容差尺度偏离运行时三处缺陷（先红后绿），全部记录于 `REVIEW_LOG.md` 与 `EVIDENCE.md`（P0/P1 open = 0）。

**契约变化声明**：
1. EN-14-F05 exact-dedup 键量化 → 位模式（仅合并位相同的 box；量化碰撞但并非相同的
   box 回归 NMS 的 IoU 裁决——这正是清单指认的缺陷面）。
2. EN-14-F03 INT_MAX timeout 的实际预算由 ~2 s（溢出坍缩）恢复为声明的 ~24.8 天。
3. EN-05-F03 显式非零 offset 的工作流不再融合（结果与未融合路径一致；此前融合路径
   静默丢参数）。
4. X-EN-05-F02/X-UI-07-F04 探针仍存活时跳过 unload：PT_RESTART/PT_REVOKE 在此情形
   如实判负（此前是 crash 风险换绿灯）。终审补全：`executeBounded` 适配器探针一并纳入
   计数，PT_REVOKE 跳过 unload 时后续 PT_ROUNDTRIP 与收尾 unload 同门跳过（判负/跳过，不再
   发生绕过门的 dlclose）。
5. EN-14-F02 未强制容量（capacity=0）设备在累计预留超过 int 账本上限（`projected >
   INT_MAX`，即 > 2 PiB 或叠加单个近 INT_MAX 估值）时由"恒准入"改为 typed 拒绝
   （清单 EN-14-F02 明文授权"projected > INT_MAX 直接 typed refusal"；头文件 `tryReserve`
   注释已同步；`reservedMb ≤ INT_MAX` 不变式保证 0 MiB 预留仍恒成功）。

## 分条状态（43 行；完整单元格见 `docs/development/master-residuals.md` wave-3 节与
`.planning/p2p3-inline-c-xcut-and-processing-202612/EVIDENCE.md`）

| 编号 | 级别 | 位置 | 状态 | 证据 |
|---|---|---|---|---|
| X-BUILD-01-F02 | P2 | cmake/SicnuTestEnv.cmake:6-11 | already-fixed | test_c1a_w3::X-BUILD-01-F02（source pin）+ 既有 test_buildci_swarm_w6b_21 行为 pin |
| X-DATA-01-F03 | P2 | src/processing/framework/output_committer.cpp:475-490 | fixed | test_c1_w3::"X-DATA-01-F03 + X-EN-04-F12 heal"（先红后绿 + 负控） |
| X-DATA-01-F11 | P2 | src/processing/framework/output_export.cpp:732-748 | already-fixed | test_c1a_w3::X-DATA-01-F11（行为级：删 .pgw → 非空错误） |
| X-DATA-01-F12 | P2 | src/processing/framework/output_export.cpp:1246-1250 | already-fixed | test_c1a_w3::X-DATA-01-F12（source contract：唯一 staging 后缀） |
| X-DOC-01-F05 | P2 | src/agent/harness/harness_error.cpp:295-317 | already-fixed | test_harness_error "X-DOC-01-F05"（NO_SESSION→2 / SEAMS_UNAVAILABLE→5） |
| X-EN-01-F01 | P2 | src/operators/runtime/tile_inference_engine.cpp:342-352 | fixed | test_c1b_w3::X-EN-01-F01（source contract；修复前裸 throw → pin 红） |
| X-EN-02-F01 | P2 | src/processing/algorithms/sar/sar_complex.cpp:191-200 | already-fixed | test_c1a_w3::X-EN-02-F01（source pin 64-bit 网格） |
| X-EN-02-F05 | P2 | src/operators/rs/rs_zonal_stats_operator.cpp:156-165 | already-fixed | test_c1b_w3::X-EN-02-F05（行为级 [1.9]→typed 拒绝 + 正控） |
| X-EN-02-F06 | P2 | src/operators/rs/rs_feature_select_operator.cpp:162-175 | already-fixed | test_c1b_w3::X-EN-02-F06（行为级 [1.9]→typed 拒绝 + 正控） |
| X-EN-03-F10 | P3 | gdal_grid.cpp:139-143; gdal_rasterize.cpp:153-157 | not-reproduced | DECISIONS D6（站点核对 + wrapper 横向一致；描述上游截断） |
| X-EN-04-F02 | P2 | src/processing/framework/algorithm_preflight.cpp:107,355 | already-fixed | test_c1a_w3::X-EN-04-F02（source pin 双探针） |
| X-EN-04-F03 | P2 | src/cli/data_doctor_commands.cpp:176-178 | already-fixed | test_c1a_w3::X-EN-04-F03（source pin） |
| X-EN-04-F10 | P2 | src/processing/framework/output_retention.cpp:651,789 | already-fixed | test_c1a_w3::X-EN-04-F10（source pin 全链） |
| X-EN-04-F12 | P2 | src/processing/framework/output_committer.cpp:475-490 | fixed | test_c1_w3 heal 用例 + test_c1a_w3::"X-EN-04-F12: …"（专属编号 pin） |
| X-EN-04-F14 | P2 | src/processing/framework/task_center.cpp:5558-5566 | already-fixed | test_c1a_w3::X-EN-04-F14（source contract：renameReplaceQuiet） |
| X-EN-04-F15 | P2 | src/processing/framework/output_catalog.cpp:326-347 | already-fixed | test_c1a_w3::X-EN-04-F15（行为级二次保存） |
| X-EN-04-F19 | P2 | src/processing/features/feature_cube.cpp:122-137 | already-fixed | test_c1a_w3::X-EN-04-F19 + EN-05-F06（source pin QSaveFile） |
| X-EN-04-F21 | P2 | src/operators/rs/rs_mnf_operator.cpp:266-283 | already-fixed | test_c1a_w3::X-EN-04-F21（source pin） |
| X-EN-04-F25 | P3 | src/processing/framework/output_retention.cpp:575-591,825-880 | already-fixed | test_c1a_w3::X-EN-04-F25（source pin） |
| X-EN-05-F01 | P2 | src/processing/framework/task_center.cpp:521-530 | fixed | test_c2_w3::X-EN-05-F01（行为级迟到记录投递新 listener） |
| X-EN-05-F02 | P2 | src/cli/cli_commands.cpp（runBounded/两处 unload） | fixed | test_c1a_w3::X-EN-05-F02 + X-UI-07-F04（source contract：排水门/SKIPPED 判负） |
| X-EN-05-F10 | P2 | src/teaching_admin/batch_assessment.cpp:848-866 | already-fixed | test_c1a_w3::X-EN-05-F10（source pin） |
| X-EN-05-F12 | P3 | src/processing/framework/run_record_store.cpp:196-200 | already-fixed | test_c1a_w3::X-EN-05-F12（source pin） |
| X-EN-05-F14 | P3 | src/faultlab/util/canonical_json.cpp:117-140 | already-fixed | test_c1a_w3::X-EN-05-F14（source pin atomic 重试） |
| X-EN-05-F15 | P3 | src/processing/algorithms/spectral_library_scale.cpp:134-147 | already-fixed | test_c1a_w3::X-EN-05-F15（source pin out-param） |
| X-IO-01-F05 | P2 | src/operators/rs/rs_temporal_extract_regions_operator.cpp:55-77 | already-fixed | test_c1b_w3::X-IO-01-F05（行为级 65 MiB + 深嵌套） |
| X-IO-01-F07 | P2 | src/processing/tools/cli_tool_discovery.cpp:157-176 | already-fixed | test_c1a_w3::X-IO-01-F07（source pin） |
| X-IO-02-F04 | P2 | src/cli/cli_batch_runner.cpp:235-239 | already-fixed | test_cli_batch_manifest::X-IO-02-F04（行为级） |
| X-IO-02-F05 | P2 | src/processing/framework/schema_validator.cpp:113-121 | already-fixed | 既有 test_schema_validator::"…cardinality…(X-IO-02-F05)" 通过 |
| X-IO-02-F08 | P2 | src/processing/providers/qgis_algorithms/algorithms/native/native_clip.h:84-94 | already-fixed | test_c1a_w3::X-IO-02-F08（source contract） |
| X-UI-07-F04 | P2 | src/cli/cli_commands.cpp（runBounded/unload 两处） | fixed | test_c1a_w3::X-EN-05-F02+X-UI-07-F04 + ::X-UI-07-F04（专属编号 pin） |
| EN-05-F02 | P2 | src/processing/framework/algorithm_preflight.cpp:455-600 | fixed | test_c2_w3::EN-05-F02（先红后绿 + 容差/南向/位移判别正控）+ test_preflight:: 11/11 无回归 |
| EN-05-F03 | P2 | src/processing/framework/fused_chain.cpp:118-131 | fixed | test_c2_w3::EN-05-F03（先红后绿 + 2 正控）+ test_fused_chain 4/4 无回归 |
| EN-05-F04 | P2 | src/processing/algorithms/terrain_analysis.cpp:817-842 | already-fixed | test_c2_w3::EN-05-F04（行为级 3×3 nodata 中心） |
| EN-05-F05 | P2 | src/processing/features/feature_cube.cpp:344-357 | already-fixed | test_c2_w3::EN-05-F05（行为级深嵌套 typed 失败） |
| EN-05-F06 | P2 | src/processing/features/feature_cube.cpp:122-137 | already-fixed | test_c2_w3::EN-05-F06（source pin） |
| EN-05-F07 | P2 | src/processing/framework/algorithm_meta_store.cpp:318-352 | already-fixed | test_c2_w3::EN-05-F07（source pin UTF-8 原子写） |
| EN-14-F02 | P2 | src/operators/runtime/device_planner.cpp:120-138 | fixed | test_c3_w3::EN-14-F02（先红后绿：typed 拒绝 + 精确释放）+ test_device_planner 11/11 无回归 |
| EN-14-F03 | P2 | src/operators/runtime/http_provider.cpp:185-193 | fixed | test_provider_http "EN-14-F03"（行为级延时响应到达）+ 全套 10/10 无回归 |
| EN-14-F04 | P2 | src/operators/rs/rs_zonal_stats_operator.cpp:154-165 | already-fixed | test_c1b_w3 同名用例（与 X-EN-02-F05 双编号） |
| EN-14-F05 | P2 | src/operators/runtime/detection_postprocess.cpp:230-250 | fixed | test_c3_w3::EN-14-F05（先红后绿 + 位等正控）+ test_detection_nms_10 / test_r15_C_detection_decode 无回归 |
| EN-14-F06 | P3 | src/operators/runtime/inference_plan.{h,cpp} | already-fixed | test_c3_w3::EN-14-F06（source contract 双侧） |
| EN-14-F07 | P3 | src/operators/runtime/http_provider.cpp:403-425 | already-fixed | test_c3_w3::EN-14-F07（source contract 会话身份） |

## 测试目标

**新增**：`test_c1_w3`（reconcile heal 行为级 + 负控）· `test_c1a_w3`（输出框架行为级
与 source-contract pins ×21）· `test_c1b_w3`（算子拒绝行为级 + source pins ×4）·
`test_c2_w3`（preflight/fused 先红用例 + EN-05 pins + 生命周期行为级 ×7）·
`test_c3_w3`（EN-14 行为级与 source pins ×4）。
**既有目标新增用例**：`test_harness_error`（X-DOC-01-F05）·
`test_cli_batch_manifest`（X-IO-02-F04）· `test_provider_http`（EN-14-F03，含夹具延时模式）。
全部以 `sicnu_discover_tests(<目标> TEST_PREFIX "<目标>::" …)` 登记（既有无前缀目标
沿用其原约定，新增用例名携带清单编号）。

## 验收声明

**未使用 CI，验收全部来自本地命令**（定向 `ctest -R` 先 `ctest -N` 记匹配数、
逐目标显式构建、`scripts/local-gate.sh --fast`）；命令与退出码逐条记录于
`.planning/p2p3-inline-c-xcut-and-processing-202612/EVIDENCE.md`。全程未读取任何
远端运行结果或 PR 检查状态。
