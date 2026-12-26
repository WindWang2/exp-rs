# test: 测试增量 P2/P3 清单清偿（#2859，191 条）

**未使用 CI，验收全部来自本地命令。** 本 PR 全程未读取任何 GitHub Actions workflow run、PR checks 或 `statusCheckRollup`，也未等待 CI；所有验收结论均来自本机 CMake/CTest/Python 命令的真实退出码与输出，逐条映射记录于 `.planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md` 与 `BASELINE.md`。

**P0 (out of scope)**：本 track 在复现与清偿过程中未发现范围外的 P0 级问题（范围外 P2/P3 与环境观察项记录于 EVIDENCE.md `OUT_OF_SCOPE` 节）。

## 一、处置总览

- 清单总量：191 条（P2 122 条、P3 69 条），涉及 177 个测试文件。
- 处置状态分布（`open` 状态行数 = 0）：
  - `fixed`：144 条（测试侧修复或产品缺陷随测修复，对应测试文件本机 100% passed）
  - `already-fixed`：3 条（master 现状已满足要求，经本地复跑确认）
  - `not-reproduced`：8 条（附最小复现尝试与本机命令证据）
  - `wontfix-with-reason`：32 条（含 #1751 sleep 裁决适用项、平台权限位/DAC 物理约束、文件头明示的 source-contract 既定权衡、刻意崩溃窗口抖动抽样等）
  - `needs-product-track`：3 条（需要产品策略或跨模块行为裁决，超出测试侧修复边界）
  - `deferred-owned-by-04`：1 条（派生数据再生成归并行 track 04 所有，`data/**` 在本 track 只读）

| 级别 | fixed | already-fixed | not-reproduced | wontfix-with-reason | needs-product-track | deferred-owned-by-04 | 合计 |
|---|---|---|---|---|---|---|---|
| P2 | 93 | 0 | 5 | 21 | 3 | 0 | 122 |
| P3 | 51 | 3 | 3 | 11 | 0 | 1 | 69 |

## 二、产品侧缺陷修复（2 处，均附回归用例）

1. **`src/geospatial/util/atomic_fs.cpp`（L03 / TE-07-F15 关联基线红）**：`publishStagedGroup` 的 sidecar 配对原先按各自扩展名取条件键，当暂存产物与目标产物主扩展名不同（如 `.shp` → 无扩展名目标）时，staged 与 target sidecar 向量长度错位，按下标读取越界导致 SIGABRT。修复为取双方扩展名集合的并集生成索引对齐的 sidecar 列表（`sidecarsForPair`）。回归用例：`tests/test_io_atomic_failures.cpp` 中 `"TE-07-F15 regression _te_p2p3_: staged and target sidecars pair across differing main extensions"`（用例名含 `_te_p2p3_`，`ctest -R '_te_p2p3_' -j1` 本地 100% passed）。
2. **`src/operators/runtime/python_worker_provider.cpp`（L07）**：Qt 6.12 的 `QProcess::waitForBytesWritten` 单次返回只表示有字节写出而非缓冲区排空（实测返回 true 时仍有约 5 MB 未写出），导致 R18-B 写超时保护对停止读写的 worker 失效并落入读超时分支。修复为在单一总预算 `m_timeoutMs` 内循环排空 `bytesToWrite() > 0`（`QElapsedTimer` 累计预算，超时进入原 fail-closed 分支）。验证与回归：`tests/test_provider_python.cpp` R18B 用例本地通过。

## 三、oracle 与 #1751 sleep 裁决执行说明

- **oracle 不减弱**：所有改动断言的条目均在 `BASELINE.md` §2（`原断言` / `新断言` / `依据` 三列）与 §4 逐条登记原断言、新断言与理由。修复手段限于消除循环自证（如 TE-17-F05 以独立字面量表替代生产映射自比）、前置空指针/越界守卫、补齐未断言输出判别位、修正字符串前缀包含误判、状态泄漏用 `qScopeGuard`/`addCleanup` 恢复等。
- **失败转跳过 = 0**：本机 `fixed` 目标复跑的 skipped 数均不超过各目标改动前基线 skipped 数（`te_check_fixed.py` 对 139 个目标组校验 `failed==0` 且 `skipped<=baseline_skips` → 0 违规）。个别跨平台 `SUCCEED` 空操作分支（如 TE-04-F06 非 Linux/macOS 分支）改为显式 `SKIP` 以使「分支未执行」在 CTest 中如实记为 skipped 而非 PASS，Linux 本机不参与编译、skipped=0，不属于「把失败测试改成跳过」。
- **#1751 裁决遵循**：负向 oracle 与 deadline 循环中的 sleep 保持既有裁决。对「进入点时条件已成立导致 `qWaitFor` t=0 假等」的条目（如 TE-17-F04），按原注释的 #1751 负向 oracle 决策改为固定有界负向窗口（`QTest::qWait(300)` 覆盖 150ms 防抖周期）后断言次数不变，而非删除负向检查。kill -9 发布窗口抽样测试的刻意随机抖动 sleep（TE-11-F12）予以保留并记 `wontfix-with-reason`。

## 四、本机基线遗留红与预存跳过（非本 track 隐瞒项）

- 改动前基线（191 条涉及目标全集，1985 用例）：**1969 通过 / 12 失败 / 4 跳过**（11 个不同红用例 + `platform_tier_test_cli_batch_manifest` 别名）。其中 10 个红用例已在本 track 修复（L01–L08、L10 及关联用例），2 项非测试侧遗留如实保留：
  - **L09**（`test_r15_B_geodata_persistence` 的 `R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback`）：本机网络/回环探测环境相关（`getaddrinfo` 插桩返回 127.0.0.1 后未发出有效 HTTP 请求行）。所在文件 TE-07-F15 回归用例与本 track 新增 `_te_p2p3_` 回归均通过，D-016 已说明该文件存在非清单归属的环境红，对应 TE-07-F15 不以全文件 100% 声称而单独登记（详见 BASELINE.md L09 与 D-016）。
  - **L11**（`test_recipe_equivalence` 的 `Committed artifacts are drift-free vs a fresh compile`）：`data/**` 派生数据漂移（`lab01_image_enhancement` `goal_pattern.intent differs`），`data/**` 在本 track 只读，归并行 track 04（对应 `TE-16-F11` 标记 `deferred-owned-by-04`）。
- 基线预存 4 个 skipped 为上游注册/环境条件导致的既有跳过，本 track 未通过新增本机跳过掩盖任何失败。

## 五、191 条完整处置表

| 编号 | 级别 | 位置 | 处置状态 | 说明 |
|---|---|---|---|---|
| TE-01-F02 | P2 | tests/test_adversarial_m5.cpp:143 | fixed | tests/test_adversarial_m5.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-01-F03 | P2 | tests/test_agent_copilot_ui.cpp:1277-1281 | fixed | tests/test_agent_copilot_ui.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-01-F04 | P2 | tests/cli_doctor_bundle.py:120-122 | fixed | tests/cli_doctor_bundle.py 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-01-F05 | P2 | tests/test_agent_swarm_w4_06.cpp:360-366 | wontfix-with-reason | 用例注释（:358-359）明确声明权衡：'Pinned as a source contract — a functional case would need a 100k-row store fixture'。构造 10 万行 store 的越界拒绝需大夹具与产品审计接口，超出测试内轻量修复；source-contract 家族按 DECISIONS D-011 处置。 |
| TE-01-F06 | P2 | tests/cli_outputs.py:196-198 | fixed | tests/cli_outputs.py 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-01-F07 | P2 | tests/cli_outputs_publish.py:64-65 | fixed | tests/cli_outputs_publish.py 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-01-F08 | P2 | tests/test_agent_copilot_ui.cpp:790-805 | fixed | tests/test_agent_copilot_ui.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-02-F01 | P2 | tests/test_app_swarm_w4_17.cpp:26-45 | wontfix-with-reason | test_app_swarm_w4_17.cpp:1-4 文件头明确声明采用源码契约的原因（私有 GUI 接线无窄链接 seam，避免 sleep/网络/模态交互）；:796-797 精确空格 pin 属同类风格 pin。整体重写为行为测试超出单条预算且违背文件既定权衡（D-011）。 |
| TE-02-F02 | P2 | tests/test_analysis_swarm_w1_07.cpp:115-120 | fixed | tests/test_analysis_swarm_w1_07.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-02-F03 | P2 | tests/test_algorithm_engine.cpp:99-127 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-03-F02 | P2 | tests/test_canvas_teardown_r4.cpp:56 | fixed | tests/test_canvas_teardown_r4.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-03-F03 | P2 | tests/test_cartography_templates.cpp:315-323 | fixed | tests/test_cartography_templates.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-03-F05 | P2 | tests/test_autosave_store.cpp:22-30 | fixed | tests/test_autosave_store.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-03-F06 | P2 | tests/test_buildci_swarm_w2b_02.cpp:115-122 | wontfix-with-reason | 同类:14 源码/生成器格式 pin：该用例同时校验 lab10 data-spec JSON 中的语义区间（:110-113 已断言 [0,86)、x=90、max(x,1/255)）与 pack 清单数值，:115-122 对 scripts/gen_lab_fixtures.py 的字符串 pin 属于固定的 fixture 生成脚本契约家族；数据派生物与脚本行为重构的等价证明需生成器重跑并逐像素比对产物（data/** 在本 track Read-only，归 …。 |
| TE-03-F07 | P2 | tests/test_buildci_swarm_w6b_06.cpp:49-54 | fixed | tests/test_buildci_swarm_w6b_06.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-04-F02 | P2 | tests/test_core_swarm_w2_09.cpp:622 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-04-F03 | P2 | tests/test_contract_cross_surface_11.cpp:174-246 | fixed | tests/test_contract_cross_surface_11.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-04-F04 | P2 | tests/test_contract_fuzz_payload.cpp:857-891 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-04-F05 | P2 | tests/test_core_swarm_w5_04.cpp:1799-1804 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-04-F06 | P2 | tests/test_change_detection.cpp:743-745 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-05-F02 | P2 | tests/test_dialog_wave3_pool_marshal.cpp:107 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-05-F03 | P2 | tests/test_data_scale.cpp:516 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-05-F04 | P2 | tests/test_data_formats.cpp:83 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-05-F05 | P2 | tests/test_data_formats.cpp:93 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-05-F06 | P2 | tests/test_e2e_open_issues.cpp:769 | not-reproduced | 清单担心主机网络对 TEST-NET-1 有响应时测试假失败，但现有 oracle（:797-805）本来就同时接受两条路径：`bool threw=false; try { probeResult = probeResource(...); } catch (const GeoError &) { threw = true; }`，断言只有 `CHECK(elapsedMs < 30000)` 和 `if (!threw) CHECK(probeResult.form…。 |
| TE-05-F07 | P2 | tests/test_data_doctor_dialog.cpp:42 | wontfix-with-reason | new QgsApplication 进程级驻留是仓库测试通用 idiom；sanitizer lane 显式设 LSAN_OPTIONS=detect_leaks=0（tests/CMakeLists.txt:131-132）。进程退出阶段析构 QGIS 应用单例反而触发静态析构序风险（#1357 exit-phase 背景）。 |
| TE-06-F01 | P2 | tests/test_geospatial_swarm_w1_19.cpp:260-275 | fixed | tests/test_geospatial_swarm_w1_19.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-06-F02 | P2 | tests/test_gui_swarm_w5_16.cpp:55 | wontfix-with-reason | 清单称'只要字面量仍在测试继续绿色'与代码不符：:49-53 已直接调用 QgsDoubleValidator::toDouble("1.5", nullptr)、("not a number", nullptr)、("2.5", &ok) 做活体行为断言，null ok 解引用或返回值回归会立即在这些行失败；:55-56 只是附加源码 pin，非唯一 oracle。 |
| TE-06-F03 | P2 | tests/test_external_memory_10.cpp:316-330 | fixed | tests/test_external_memory_10.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-06-F04 | P2 | tests/test_fault_injection.cpp:46-65 | fixed | tests/test_fault_injection.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-07-F01 | P2 | tests/test_harness9_contracts.cpp:69-71 | fixed | tests/test_harness9_contracts.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-07-F02 | P2 | tests/test_io_fabric_catalog.cpp:400-404 | fixed | tests/test_io_fabric_catalog.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-07-F03 | P2 | tests/test_io_fidelity.cpp:31-35 | fixed | tests/test_io_fidelity.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-07-F04 | P2 | tests/test_io_paths.cpp:493-506 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F05 | P2 | tests/test_io_range_cache.cpp:1490-1495 | fixed | tests/test_io_range_cache.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-07-F06 | P2 | tests/test_job_engine.cpp:1033 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F07 | P2 | tests/test_lab_session_store_r16_c_t05.cpp:183-212 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F08 | P2 | tests/test_linux_install_smoke.py:36-39 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F09 | P2 | tests/test_longtail_swarm_w4_03.cpp:76-78 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F10 | P2 | tests/test_harness_loop_termination.cpp:99 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-08-F01 | P2 | tests/test_mixed_swarm_w2b_06.cpp:36 | wontfix-with-reason | 目标文件 src/gui/raster/qgsrasterlayerproperties.cpp 与 qgsvectorlayerproperties.cpp 为 QGIS 上游 GUI 属性页代码（GOAL 将 src/gui QGIS 上游原样代码列为 Read-only，亦不适合为其改生产 seam）；当前源码 pin 为 D-011 家族权衡。 |
| TE-08-F02 | P2 | tests/test_mixed_swarm_w4_25.cpp:151 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-08-F03 | P2 | tests/test_mixed_swarm_w1_20.cpp:50 | fixed | tests/test_mixed_swarm_w1_20.cpp 本地 ctest -j1 全文件 100% 通过（R8：17/17，0 失败 0 跳过）。 |
| TE-08-F04 | P2 | tests/test_mcp_resources_subscribe.cpp:296 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-08-F05 | P2 | tests/test_mcp_resources_sessions.cpp:194 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-08-F06 | P2 | tests/test_mcp_server.cpp:2133 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-09-F04 | P2 | tests/test_model_runtime_stress.cpp:487-495 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-09-F05 | P2 | tests/test_object_hierarchy.cpp:145-166 | wontfix-with-reason | 要确定性让 32-bit int 循环上界回绕为负，必须提供 >INT_MAX（2,147,483,647）个像素——单个 quint32 标签向量即 ≥8.0 GiB，多数投票 counter 缓冲区再加 ≥16 GB 内存。文件注释 :150 已明示物理约束：'Allocating past INT_MAX is not practical; this modest map still calls link(), and the last pixel must be…。 |
| TE-09-F06 | P2 | tests/test_paths.cpp:57-61 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-09-F07 | P2 | tests/test_model_ensemble.cpp:36-43 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-09-F08 | P2 | tests/test_native_conversation_runtime.cpp:40-45 | wontfix-with-reason | application() 仅在 QCoreApplication::instance() 为空时创建一次进程级实例（:45），属既定测试 idiom；LSAN 泄漏检查在测试 lane 全局关闭（tests/CMakeLists.txt:131-132），删除该实例反而引入退出期析构序风险。 |
| TE-09-F09 | P2 | tests/test_output_catalog.cpp:342 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-09-F10 | P2 | tests/test_operators_swarm_w4_35.cpp:217-267 | wontfix-with-reason | 用例名即 'W4-35 source contracts: ...' 且标签为 [source_contract]（:215-216）——刻意的源码契约家族；readSource 定位 CMAKE_SOURCE_DIR（harness 已注入），字符串 pin 失效属 D-011 家族共性权衡。 |
| TE-10-F01 | P2 | tests/test_pi_p4_real_model.py:51-65 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-10-F02 | P2 | tests/test_processing_swarm_w4_43.cpp:12-18 | not-reproduced | 在标准 ctest --preset linux-dev 下本机基线 test_processing_swarm_w4_43 24/24 通过、test_processing_swarm_w4_46 亦全通过（BASELINE §3 红目标清单不含二者）；SICNU_SOURCE_DIR 由 harness 统一注入（cmake/SicnuTestEnv.cmake:190 'SICNU_SOURCE_DIR=set:${CMAKE_SOURCE_DIR}'），ctes…。 |
| TE-10-F03 | P2 | tests/test_plugin_host_process.cpp:1543-1570 | needs-product-track | 两阶段独立 request deadline 需要运行时提供更新 requestDeadlineMs 的公开接口：PluginHostProcessRuntime 的 Options mOptions 为 private（plugin_host_process_runtime.h:100-104）且全头文件无 options/quota setter，测试侧无法在保留同一 runtime（restartCount 1→恢复语义）的前提下把 50ms 调到恢复阶段的独立预…。 |
| TE-10-F04 | P2 | tests/test_processing_swarm_w1_31.cpp:346-350 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-10-F05 | P2 | tests/test_platform5.cpp:1085-1094 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-10-F06 | P2 | tests/test_pi_p5_probe_schema.cpp:96-133 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-10-F07 | P2 | tests/test_platform_durable_sidecar.cpp:70-81 | wontfix-with-reason | ScratchDir 本身已实现 RAII 析构清理（`~ScratchDir() { std::error_code ec; fs::remove_all(path, ec); }` :81，且构造带 pid 隔离）。清单担心的是未启用 longPathAware manifest 的 Windows 上 >MAX_PATH 长 Unicode 路径删除需要 `\\?\` 扩展长度前缀——正确拼接 \\?\ 需先规范化盘符绝对路径且只能作用于宽路径（UNC 盘符 \\…。 |
| TE-11-F04 | P2 | tests/test_provider_http.cpp:567-581 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F05 | P2 | tests/test_provider_python.cpp:490-505 | fixed | tests/test_provider_python.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-11-F06 | P2 | tests/test_python_agent_gui_delivery.cpp:1131-1137 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F07 | P2 | tests/test_python_output_discard.cpp:250-254 | wontfix-with-reason | Windows 无 symlink privilege 时 QFile::link 可退回创建 .lnk shortcut 的行为依赖 Windows 特权、Qt 平台插件实现与文件系统（且测试已紧邻写 REQUIRE(QFileInfo(alias).isSymLink()) 在 :254——若 .lnk 不被 Qt 判为 symlink 该行即失败；若 Qt 把 .lnk 报为 isSymLink，需区分原生 symlink 与 shortcut 需 Win32 属…。 |
| TE-11-F08 | P2 | tests/test_python_runtime_packaging.py:43-53 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F09 | P2 | tests/test_r14_B_runtime_providers.cpp:152-171 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-11-F10 | P2 | tests/test_r14_D_vector_edit_honesty.cpp:147-177 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F11 | P2 | tests/test_r15_B_cli_private_network.cpp:60-101 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F12 | P2 | tests/test_r15_B_geodata_persistence.cpp:156-224 | wontfix-with-reason | kill -9 发布窗口测试（test_r15_B_geodata_persistence.cpp:255-300）的微秒级随机 sleep 是刻意抽样 kill 时点的抖动源——若在 SIGKILL 前加“已入窗口”确定性握手，就消灭了测试刻意采样的崩溃窗口分布。固定种子 1505 下 40 轮全部命中发布窗口（本地未出现 pendingObserved 不足导致失败；基线红是 L08 词干 .tfw fixture 路径错，已在 R2 修正并实测 40 轮一致性通过）。 |
| TE-11-F13 | P2 | tests/test_r15_C_provider_degradation.cpp:206-222 | fixed | tests/test_r15_C_provider_degradation.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-11-F14 | P2 | tests/test_r22_workbench_ui_contract.cpp:145-179 | wontfix-with-reason | 用例名即 'lifecycle #2339 contract: shared_ptr ownership for ...' 且标签含 [contract]，:148/:157/:167 分段声明各自的 ownership 契约（UI-09-F02 / UI-06-F02 / UI-08-F07）。这些是所有权类型与禁用原语的结构契约（shared_ptr 成员声明与禁止裸 delete），行为测试无法仅凭外部输入证明内部成员声明类型；文件测试目标即 workbench …。 |
| TE-11-F15 | P2 | tests/test_r25_b_import_preflight.cpp:263-267 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F16 | P2 | tests/test_r26_workbench_guided.cpp:219-254 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F17 | P2 | tests/test_r27_t02_resume_lock.cpp:241-257 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-11-F18 | P2 | tests/test_r27_t04_classification_orphan.cpp:157-207 | wontfix-with-reason | 用例名自带 '(source contract, #1746)'，:160-165 注释明确给出为何采用结构 pin：'A rolled-back relabel cannot be induced deterministically on a memory layer in-process' —— 回滚重标签在进程内内存图层上无法确定性诱发。注释诚实记录了权衡且按 rollBack() 位置/return/setClassDefs 相对顺序验证回滚分支先退出的核心不变…。 |
| TE-11-F19 | P2 | tests/test_r27_t04_async_bench.cpp:175-197 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-12-F03 | P2 | tests/test_r29_t04_completion_ledger_loop.cpp:61-64 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-12-F04 | P2 | tests/test_r30_t02_cancel_isolation.cpp:309-314 | fixed | tests/test_r30_t02_cancel_isolation.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-12-F05 | P2 | tests/test_r30_t01_science_e2e.cpp:44-60 | fixed | 非 Linux 下 currentVmHwmKb() 两次返回 -1 相减得 0 KB，使峰值内存上限 CHECK 假通过。现仅在四次采样均有效（>=0）时执行原 CHECK，非 Linux 无 /proc VmHWM 时显式 WARN 报告测量不可用（不伪装 0 KB、不转 SKIP）；Linux 上完整内存上限与 legacy==chunked 逐位一致 oracle 均保留。 |
| TE-13-F02 | P2 | tests/test_r30_t03_import_selection.cpp:105-108 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-13-F03 | P2 | tests/test_r31_t01_result_semantics.cpp:198-201 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-13-F04 | P2 | tests/test_r30_t06_history_action_parity.cpp:58-65 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-13-F05 | P2 | tests/test_r30_t07_gui.cpp:383-400 | fixed | tests/test_r30_t07_gui.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-13-F06 | P2 | tests/test_r30_t05_journal_read_bound.cpp:32-40 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-13-F07 | P2 | tests/test_r31_t01_workflow_resume.cpp:121-137 | fixed | tests/test_r31_t01_workflow_resume.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-13-F08 | P2 | tests/test_r30_t04_wait_boundaries.cpp:189-201 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-13-F09 | P2 | tests/test_r30_t03_vrt_prepare_control.cpp:199-223 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-14-F01 | P2 | tests/test_r33_t01_sentinels.cpp:273 | fixed | tests/test_r33_t01_sentinels.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-14-F02 | P2 | tests/test_r33_t01_median_large.cpp:240 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-14-F03 | P2 | tests/test_r31_t03_guide_packaging.py:64 | wontfix-with-reason | 测试检查的不是纯源码文本，而是生成构建产物 cmake_install.cmake（:64-70，且注释 :61-63 明确解释“生成安装脚本是权威构建产物、静默跳过会漏掉 configure 错误”）；紧邻其后 :75-100 已做 relocated-install 字节复制与校验和保真行为验证（模拟安装前缀拷贝并核对 sha256）。安装规则子串在生成脚本中属 CMake install 契约 pin 家族；更严格的 AST 解析 CMake 语法需引入解析器超出…。 |
| TE-14-F04 | P2 | tests/test_r32_t05_ops_sdk.cpp:628 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-14-F05 | P2 | tests/test_r32_t02_feather_rows.cpp:676 | not-reproduced | 摘要给出的精确计数组合（tilesSkippedNoData == 2 且 tilesProcessed == 1）在当前 master 的 tests/test_r32_t02_feather_rows.cpp 中不存在（grep `tilesSkippedNoData == 2` 与 `tilesProcessed == 1` 均零命中）。锚点 :676 附近实际用例是 :652 'an all-NoData raster publishes NoData ever…。 |
| TE-15-F01 | P2 | tests/test_r33_t02_wire_admission.cpp:424 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-15-F02 | P2 | tests/test_r35_t04_chunk_contracts.cpp:264 | needs-product-track | 清单说得对：线程内 `pop`/`push` 的返回 false 既可能来自'阻塞后被 cancel 唤醒'，也可能来自'线程尚未进入 pop，cancel 先到、函数入口检查 m_cancelled 直接返回 false'，外部测试从返回值无法区分这两条路径。要证明唤醒的是'已 park 的等待者'，需要 BoundedChunkQueue 暴露条件变量上的当前等待者计数（或测试专用 park 钩子 seam，如 waitingConsumers()/waitingP…。 |
| TE-15-F03 | P2 | tests/test_r33_t06_preview_identity.cpp:169 | fixed | tests/test_r33_t06_preview_identity.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-16-F02 | P2 | tests/test_radiometric_transition.cpp:298 | wontfix-with-reason | 这是**刻意的 ADR 偏差 conscious-diff 门**：用例注释 :292-297 明文写道“ADR 0158 declares a direct Radiance → BoaReflectance edge…This implementation has no such step…Pinning the detour makes the deviation visible: adding the direct edge later intentionall…。 |
| TE-16-F03 | P2 | tests/test_recipe_operator_contract.cpp:137 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-16-F04 | P2 | tests/test_results_panel_preview_dnd.cpp:313 | wontfix-with-reason | 现有用例在取消前已 REQUIRE(panel.exportRunningForTest())（:317，证明导出确实在运行态）并在取消后遍历 progress 列表 REQUIRE(sawCancelled)（:325-331，证明结果条目真实呈现 'cancelled' 而非其它终态）。建议在点击取消前等待首个文件落盘以证明复制已开始，但 4 个 16 MiB 共 64 MiB 拷贝在本地 NVMe 上极快，等待首个产物落盘会把原本稳定的取消窗口变成高概率已完成全部…。 |
| TE-16-F05 | P2 | tests/test_science_context_broker.cpp:443 | fixed | tests/test_science_context_broker.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-16-F06 | P2 | tests/test_schema_form_4.cpp:536 | fixed | tests/test_schema_form_4.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-16-F07 | P2 | tests/test_runtime_observability_dialog.cpp:192 | wontfix-with-reason | 用例名即 'source carries no destructive widget calls'，是注释明示的 Completion gate 3 只读源码门禁（:201 'zero matches for the no-write scan'）；紧邻上一用例（:185-189）已做行为级只读刷新断言（refreshForTests 后 activeAlertsForTests 为空）。源码门禁按 D-011 保留。 |
| TE-16-F08 | P2 | tests/test_runtime_observability_dialog.cpp:148 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-17-F04 | P2 | tests/test_selection_context.cpp:506 | fixed | 进入 identical announcements CASE 末段时 spy.count() 已为 2，REQUIRE(qWaitFor(spy.count()==2, 5000)) 在 t=0 即返回，无法捕获重复重调度。按紧邻注释 #1751 负向 oracle 决策改为固定有界等待 QTest::qWait(300)（2 倍于 150ms 防抖间隔）后 CHECK(spy.count()==2)。 |
| TE-17-F05 | P2 | tests/test_scientific_planner_ir.cpp:214 | fixed | 原断言把 projectPlanToIr 的 intent 与生产映射函数 harnessIntentForGoalKind(goalKind) 对比，二者共用同一映射源，classification/change/monitoring/temporal_analysis 退化为 "" 时会循环自证通过。改为测试内独立字面量期望表（4 个已映射字面量 + 封闭 3 个无 intent 集合），REQUIRE 校验 kGoalKinds 恰等于二者并集，再逐项 CHECK…。 |
| TE-17-F06 | P2 | tests/test_stac_cog_validation.cpp:143 | not-reproduced | OneShotJsonServer 线程主循环 waitForNewConnection(200) 为 200ms 超时轮询且每轮先查 !m_stop.load()，析构置 m_stop 后 join 最多 200ms 退出；socket 的 waitForReadyRead/waitForBytesWritten/waitForDisconnected 均有 5000ms 上限（:151-174）。不存在无限阻塞 accept 导致 join 挂死的路径；本机基线 t…。 |
| TE-17-F07 | P2 | tests/test_startup_loaders.cpp:27 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-17-F08 | P2 | tests/test_spatial_notifications_tool.cpp:143 | fixed | tests/test_spatial_notifications_tool.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-17-F09 | P2 | tests/test_session_window_wiring.cpp:112 | fixed | tests/test_session_window_wiring.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-17-F10 | P2 | tests/test_scripts_swarm_w4_69.cpp:106 | fixed | 脚本输出 10 个错误判别标志（broken_* 与 empty_* 各 5 个），原测试只断言其中 6 个，broken_index_error/broken_no_layout/empty_broken_pipe_type/empty_closed_stdin 即使为 True 也照样通过。实测脚本真实 stdout 后补齐剩余 4 个 =False 断言，10/10 标志全部钉死。 |
| TE-17-F11 | P2 | tests/test_surface_e2e.cpp:120 | not-reproduced | test_surface_e2e.cpp readResponse（:103-128）的循环契约就是'读到指定 id 的响应为止，其余帧收集到 notifications'：对 id 不匹配的帧显式 REQUIRE_FALSE(contains("id")) 且 REQUIRE(method 为字符串) 后 append 并继续循环。错误响应前插入不带 id 的 notification 已被现有代码正确处理；test_surface_e2e 本机基线全通过。 |
| TE-17-F12 | P2 | tests/test_spectral_library_data.cpp:596 | fixed | spectrum[52]/[88]/[360]/[200]/[190] 下标访问出现在 spectrum.size()>360 的 REQUIRE 之后面之前（越界风险）。把 healthy/stressed/snow/turbid/clear 五个条目声明后立刻执行原 size()>360 循环 REQUIRE，再执行全部数值 CHECK，断言语义与阈值完全不变。 |
| TE-17-F13 | P2 | tests/test_startup_loaders.cpp:100 | fixed | 文件头 #2315 契约明确写“record the broken file in load problems”，但 template 用例注释放宽为“recorded or skipped 均可”且未断言 problems 非空，capability 用例完全没读 loadProblems()，loader 静默丢弃全部坏文件时两例均绿。现核对实现（loadCartographyDirectory 对解析失败/非字符串 id 逐文件写 mLoadProblems；Ca…。 |
| TE-17-F14 | P2 | tests/test_spectral_library_dialog.cpp:137 | wontfix-with-reason | 失败前提依赖“目录去掉写权限位后 QSaveFile 落盘失败”（QFile::setPermissions(ReadOwner｜ExeOwner)）。Windows 目录 ACL 语义及 root/CAP_DAC_OVERRIDE 可绕过 POSIX DAC 写位是操作系统事实，该环境下第一次保存本应成功而非“失败后再重试”，无法用 QFile 权限位模拟。 |
| TE-18-F01 | P2 | tests/test_verification_failure_11.cpp:182-197 | fixed | F4 的 DYNAMIC_SECTION 内 auto op = create(id) 若注册表返回空 unique_ptr 会直接解引用崩溃。在 create(id) 后立即 REQUIRE(op != nullptr)，注册缺失时输出清晰断言失败。 |
| TE-18-F02 | P2 | tests/test_workflow_cancel.cpp:310-328 | fixed | tests/test_workflow_cancel.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-18-F03 | P2 | tests/test_workflow_checkpoint_cache.cpp:448-468 | fixed | tests/test_workflow_checkpoint_cache.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-18-F04 | P2 | tests/test_tool_type_fuzz.cpp:197-205 | needs-product-track | fuzz 用例表结构体字段显式命名为 wrongTypeOnRequired，测试标题与契约只要求“必填属性错误类型拒绝（wrongRequiredAccepted==0）、可选属性允许回落默认值、所有输入不抛异常（threwCount==0）且失败必须带类型化 error（untypedFailures==0）”。layout:create 的 optional page_size 收到 object/array/int/bool 时产品实现显式回退缺省 "A4" 并…。 |
| TE-18-F05 | P2 | tests/test_temporal_operators_10.cpp:583 | fixed | CSV 列名 valid_count 若改名/删除，header.indexOf("valid_count") 返回 -1 并在循环内直接 cols[-1] 越界访问。把 countColumn 提取到循环外并在 extraction 分支 REQUIRE(countColumn >= 0)，行内再 REQUIRE(countColumn < cols.size()) 后取 cols[countColumn]。 |
| TE-18-F06 | P2 | tests/test_workflow_run_coordinator.cpp:234-248 | fixed | 原逐样本 REQUIRE(queryMs < 100) 在共享主机单次 >100ms 调度抢占期间即失败（假阳性）；而测试注入的人工延迟约 400ms 期间互斥锁是释放的，真正互斥锁反转会让窗口内大多数查询阻塞在 ~400ms 量级。改为收集全部 queryMs 样本，REQUIRE(!queryTimesMs.empty()) 与 REQUIRE(finished()) 保留，排序后 REQUIRE(medianMs < 100)（与 400ms 反转窗口仍有 4 倍…。 |
| TE-18-F07 | P2 | tests/test_vendored_swarm_w6b_05.cpp:53-72 | wontfix-with-reason | 断言对象是 src/core/qgsziputils.cpp（QGIS 上游源码，GOAL 列为 Read-only）及 tests/CMakeLists.txt helper 的源码契约 pin（带 F-VD-core-04-01/02/03 标记的源扫描用例）。清单指出的比较方向/分配次序回归需构造特定畸形 ZIP 包做行为级解压测试——test_core_swarm_w2_03.cpp:264 已有行为级解压垃圾条目+句柄泄漏测试，而 zip 尺寸上限的运行时大对…。 |
| TE-19-F02 | P2 | tests/agent/test_mcp_prompts_schema.cpp:635 | fixed | QTemporaryDir::filePath(...).toStdString() 是 UTF-8 窄串，MSVC std::ofstream 窄串重载按 ANSI 代码页解释导致中文路径创建失败。改用 sicnu::portable::pathFromUtf8 构造 std::filesystem::path（MSVC 上 wchar_t value_type，std::ofstream 走 path 重载宽字符打开；Linux 与原生路径逐字节一致）。 |
| TE-19-F03 | P2 | tests/support/modal_watchdog.cpp:626 | wontfix-with-reason | 锚点 626 漂移（文件现 149 行；poll/answerStuckModal 在 :50-112）。行为变更即 #2355 的设计意图：tests/support/modal_watchdog.cpp:1-24 文件头明文说明 offscreen 测试下一旦 modal exec() 回归挂死，整个普查进程会永久阻塞；watchdog 在约 6 秒确认卡死（g_sightings>=kStuckSightings）后打印 [modal-watchdog] 日志并点…。 |
| TE-02-F04 | P3 | tests/test_agent_swarm_w4_13.cpp:95-113 | already-fixed | 外层 #ifndef _WIN32 已包住整个 FIFO TEST_CASE（:95 与 :114-116），Windows 不再注册该用例（注释标记 X-TE-01-F09）；当前 :99-112 内已不存在 CHECK(true)，清单描述的空 CHECK(true) 形态在 master 上不存在。 |
| TE-02-F05 | P3 | tests/test_agent_swarm_w4_11.cpp:203-220 | fixed | tests/test_agent_swarm_w4_11.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-02-F06 | P3 | tests/test_app_swarm_p2_georef.cpp:20-37 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-02-F07 | P3 | tests/test_app_swarm_w1_09.cpp:351-357 | wontfix-with-reason | 建议改用完成信号等待，但核查产品头文件：QgsClassificationMainWindow::recomputeSpectralCurves() 所在类 signals: 段仅有 requestLoadToMainMap（qgsclassificationmainwindow.h:139-140），无曲线计算完成信号；RsSpectralCurveWidget 亦未暴露完成信号。添加产品信号属产品 API 改动。 |
| TE-02-F08 | P3 | tests/test_app_swarm_w4_18.cpp:135-139 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-02-F09 | P3 | tests/test_app_swarm_w4_19.cpp:171-204 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-03-F08 | P3 | tests/test_cartography_quality.cpp:608 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-03-F09 | P3 | tests/test_challenger_m2_1_harness.cpp:612-613 | fixed | tests/test_challenger_m2_1_harness.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-04-F07 | P3 | tests/test_conversation_list.cpp:365-373 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-04-F08 | P3 | tests/test_conversation_checkpoint_store.cpp:25-32 | wontfix-with-reason | test_conversation_checkpoint_store.cpp:25-32 与 test_conversation_fork_export.cpp:34-41 的 application() 均为幂等进程级 QCoreApplication（先查 instance() 再创建）；同 TE-05-F07 的退出期析构序与 LSAN 约定依据。 |
| TE-04-F09 | P3 | tests/test_chunk_resume_11.cpp:105-110 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-04-F10 | P3 | tests/test_contract_fuzz_paths.cpp:103-105 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R6：0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r6）。 |
| TE-04-F11 | P3 | tests/test_cli_batch_manifest.cpp:431-453 | fixed | tests/test_cli_batch_manifest.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-04-F12 | P3 | tests/test_contract_census_11.cpp:354-384 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-04-F13 | P3 | tests/test_core_swarm_w2_01.cpp:117-134 | fixed | tests/test_core_swarm_w2_01.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-04-F14 | P3 | tests/test_core_swarm_w2_02.cpp:203-215 | fixed | tests/test_core_swarm_w2_02.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-04-F15 | P3 | tests/test_core_swarm_w2_02.cpp:188-200 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-04-F16 | P3 | tests/test_core_swarm_w2_03.cpp:191-202 | fixed | tests/test_core_swarm_w2_03.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-04-F17 | P3 | tests/test_core_swarm_w2_03.cpp:271-279 | fixed | tests/test_core_swarm_w2_03.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-04-F18 | P3 | tests/test_core_swarm_w2_07.cpp:426-441 | wontfix-with-reason | “移除 mMutex 锁但保留功能结果”属于数据竞争（data race）缺陷：并发读写 QMap 哈希表在 C++ 内存模型下是 UB，功能结果在大多数运行下仍可能碰巧正确。无 TSan 时写多线程压测既不能确定性地暴露数据竞争，又会引入偶发崩溃 flake；当前文件（61 行，锚点 426-441 已漂移）的功能一致性断言（cache.hasAnyCacheImage/dependentLayers 与 clear 后失效）已正确覆盖缓存行为本身。 |
| TE-04-F19 | P3 | tests/test_core_swarm_w5_01.cpp:439-453 | not-reproduced | 符号重定位失败（对象在 master 不存在）：锚点 test_core_swarm_w5_01.cpp:439-453 当前是 qgis.h PolyhedralSurfaceZM / UseLowerZoomLevelTile / SIP_SKIP 的 source-contract 用例；全文件 689 行内 grep `start(` / `.start(` **零命中**（文件全为源码文本契约断言，无进程/服务/定时器 start 调用）。清单摘要“start…。 |
| TE-04-F20 | P3 | tests/test_core_swarm_w5_01.cpp:679-963 | wontfix-with-reason | 锚点 679-963 已漂移（文件现仅 689 行）：当前 :673-689 的用例是 qgisfeaturepickermodelbase 的 [source-contract] 标记源码契约测试（pin mEntryStylesMap 不存在、beginInsertRows 参数顺序）。文件整体定位为 core source-contract 套件（45 个用例绝大多数标签 [source-contract]），属清单点名的'同类:14'源码 pin 家族（D-01…。 |
| TE-05-F08 | P3 | tests/test_data_swarm_w1_14.cpp:88 | fixed | tests/test_data_swarm_w1_14.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-05-F09 | P3 | tests/test_ensemble_scene.cpp:249 | fixed | tests/test_ensemble_scene.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-05-F10 | P3 | tests/test_execution_plane_9.cpp:1430 | wontfix-with-reason | 该用例注释 :1422-1425 明文声明这是**词法锁作用域门**而非单纯行为等价测试：'The store call must be lexically outside markTaskCompleted's m_mutex scope (function-body brace depth exactly one). Moving it back inside the locked block — even without changing status or ca…。 |
| TE-05-F11 | P3 | tests/test_diagnostics_bundle_redaction.cpp:388 | fixed | tests/test_diagnostics_bundle_redaction.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-05-F12 | P3 | tests/test_dual_viewport_sync.cpp:216 | fixed | tests/test_dual_viewport_sync.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-06-F05 | P3 | tests/test_geometry.cpp:178-190 | fixed | tests/test_geometry.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-06-F06 | P3 | tests/test_fusion_quality_report.cpp:312-330 | fixed | tests/test_fusion_quality_report.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-06-F07 | P3 | tests/test_georef_window_rpc_mode.cpp:87-107 | not-reproduced | 主述“正常测试运行写入真实 QSettings、覆盖用户原值”不成立：test_georef_window_rpc_mode.cpp:38-46 已有 X-TE-01-F05 隔离——ensureApp() 先设 pid 唯一组织名 SICNU-Test-GeorefRpc-<pid> 与 QStandardPaths::setTestModeEnabled(true)，所有 lastDestCrs 写入均落在独立测试域而非用户配置。本机单独复跑该目标 4/4 通过（r…。 |
| TE-06-F08 | P3 | tests/test_geospatial_swarm_w4_32.cpp:248-249 | fixed | tests/test_geospatial_swarm_w4_32.cpp 本地 ctest -j1 全文件 100% 通过（R7：13 组共 145 用例全过，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r7）。 |
| TE-07-F11 | P3 | tests/test_help_core.cpp:501-518 | wontfix-with-reason | 用例注释 :503-505 明确说明采用源码 oracle 的权衡：'This source oracle is intentionally tied to the emitted anchor pattern: reverting to helpid://%1 (the case-destroying host form) fails here.' 同时 :512-518 已直接执行 QUrl 行为断言证明核心机制（helpid:// 形式 QUrl.host() 被…。 |
| TE-07-F12 | P3 | tests/test_histogram_stretch_widget.cpp:113-124 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F13 | P3 | tests/test_histogram_stretch_widget.cpp:572 | fixed | tests/test_histogram_stretch_widget.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-07-F14 | P3 | tests/test_interaction_tools.cpp:419-428 | wontfix-with-reason | detach 与刻意保留 captured/service/canvas 只发生在**已判死的超时分支**（:419-428），且代码注释 :421-423 明文给出设计权衡：'A marshalling deadlock cannot be joined or cancelled safely through std::thread. Keep the objects it references alive, detach the stuck worker, and …。 |
| TE-07-F15 | P3 | tests/test_io_atomic_failures.cpp:325-344 | fixed | tests/test_io_atomic_failures.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-07-F16 | P3 | tests/test_io_metadata_patch.cpp:193-196 | wontfix-with-reason | root 下分支用的是 Catch2 `SKIP(...)` 而非 WARN/return（:195）——CMake harness 已把 SKIP_RETURN_CODE=4 映射为 CTest skipped（tests/CMakeLists.txt:120-129），root lane 结果是**显式 skipped 报告**而非绿色假通过，覆盖损失可见。root 绕过 POSIX DAC 权限位是内核语义，在测试进程内降权 seteuid 会破坏进程级凭据且无法…。 |
| TE-07-F17 | P3 | tests/test_jsonio.cpp:55-74 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-07-F18 | P3 | tests/test_lab_batch.cpp:270-294 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F19 | P3 | tests/test_lab_chains.cpp:239-246 | not-reproduced | 清单前提在当前 QGIS 源码不成立：src/core/qgsmaplayerstore.cpp 的 QgsMapLayerStore::removeMapLayers 对父对象为 mLayerStore 的图层执行 `if (lyr->parent() == this) delete lyr;`，而 addMapLayer 已把图层父对象设为 mLayerStore —— removeMapLayer 已释放图层，并非不删除（不删除而转移所有权的是 takeMapLa…。 |
| TE-07-F20 | P3 | tests/test_lab_grading.cpp:203-225 | fixed | tests/test_lab_grading.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-07-F21 | P3 | tests/test_lab_source.cpp:96-124 | fixed | tests/test_lab_source.cpp 本地 ctest -j1 全文件通过（R3：176/176，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r3）。 |
| TE-07-F22 | P3 | tests/test_layout_tools.cpp:593-623 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F23 | P3 | tests/test_lineage_graph.cpp:124-127 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-07-F24 | P3 | tests/test_lineage_graph.cpp:210-214 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-07-F25 | P3 | tests/test_longtail_swarm_w4_03.cpp:25-37 | wontfix-with-reason | 同类:14 源码 indexOf/contains 家族，断言对象为外部插件示例源（examples/plugins/data-provider-demo/plugin.cpp 等，涉及 test_longtail_swarm_w4_03/w4_04/w4_05 三文件）。SUG 建议'执行 demo/bridge/review 程序并断言输出'，但 examples/plugins 下的这些 demo 源码不是本构建树中的 CTest 可执行目标，执行它们需新增构建目…。 |
| TE-07-F26 | P3 | tests/test_maptool_layer_guard.cpp:242 | fixed | 涉及文件本地 ctest -j1 全量 100% 通过（R8：13 个 C++ 组 136 用例 + smoke 6 项全过，0 失败 0 跳过；见 /tmp/te_file_runs.json 轮次 r8）。 |
| TE-08-F07 | P3 | tests/test_mixed_swarm_w4_01.cpp:110 | already-fixed | 外部进程挂起/启动失败在 master 上已有守卫：:121 为 REQUIRE( process.waitForFinished( 60000 ) )——启动失败或 60s 内未完成均返回 false 触发 REQUIRE 失败，QProcess 栈对象析构负责回收子进程，不会无限挂死或静默继续。 |
| TE-08-F08 | P3 | tests/test_mixed_swarm_w1_28.cpp:259 | already-fixed | 清单指向的查找失败未守卫在 master 上不存在：:264-265 已 REQUIRE(renderer.attachPluginSchema(...))、:267 已 REQUIRE(page != nullptr)、:269 已 REQUIRE(button != nullptr)，三处必需守卫全部在位。 |
| TE-08-F09 | P3 | tests/test_mixed_swarm_w4_52.cpp:249 | wontfix-with-reason | :249-254 为带注释说明的进程级测试 QCoreApplication（'process-lifetime test app, same pattern as coordinator suites'），清单摘要截断于 '该 TEST_CASE 执行' 未指出其它具体缺陷；处置同进程级 QApp 驻留 idiom。 |
| TE-08-F10 | P3 | tests/test_mixed_swarm_w4_48.cpp:2 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-09-F11 | P3 | tests/test_notification_store.cpp:281-284 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-09-F12 | P3 | tests/test_obia_task_center.cpp:180-182 | fixed | 涉及文件本地运行 100% 通过（R9：13 个 C++ 组 + test_pi_p4_real_model CTest 全过，详见 /tmp/te_file_runs.json；TE-10-F01 本地默认跳过出口已如实披露）。 |
| TE-10-F08 | P3 | tests/test_plugin_host_process.cpp:1722-1742 | fixed | tests/test_plugin_host_process.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-12-F06 | P3 | tests/test_r29_t02_chains.cpp:407-409 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-12-F07 | P3 | tests/test_r29_t04_studio_spec_unification.cpp:417-419 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-12-F08 | P3 | tests/test_r29_t01_science_scenarios.cpp:223-229 | fixed | 涉及文件本地复跑 0 失败且跳过数不超过改动前基线（R10：各文件 JUnit 见 /tmp/te_file_runs.json；既有默认跳过条目已逐条披露基线一致）。 |
| TE-14-F06 | P3 | tests/test_r32_t05_ops_sdk.cpp:42 | fixed | tests/test_r32_t05_ops_sdk.cpp 本地定向 ctest -j1 全文件通过（R2 合计 176/176，见 EVIDENCE 与 te_junit_r2.xml）。 |
| TE-14-F07 | P3 | tests/test_r33_t01_hillshade_nodata.cpp:23 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-15-F04 | P3 | tests/test_r33_t06_preview_identity.cpp:558 | fixed | tests/test_r33_t06_preview_identity.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-16-F09 | P3 | tests/test_radiometric_vocabulary_contract.cpp:50-52 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-16-F10 | P3 | tests/test_recent_projects.cpp:17-25 | fixed | 涉及文件本地 ctest -j1 全量通过（R4：20 组 118/118，0 失败 0 跳过，见 /tmp/te_file_runs.json 轮次 r4）。 |
| TE-16-F11 | P3 | tests/test_recipe_equivalence.cpp:270-274 | deferred-owned-by-04 | 所在文件 tests/test_recipe_equivalence.cpp 在本机基线存在红用例 L11（'Committed artifacts are drift-free vs a fresh compile'：lab01_image_enhancement `goal_pattern.intent differs`）——根因是**派生数据再生成漂移**，而归 04（并行 track `exp-rs-foundation-derived-data-resync-…。 |
| TE-16-F12 | P3 | tests/test_roi_spectrum_tool.cpp:190-192 | fixed | 涉及文件本地复跑 100% 通过（R11：0 失败、0 skipped；见 /tmp/te_file_runs.json；TE-15-F01 另有 SICNU_FORCE_OFFLINE=1 全跳过不计失败的独立验证记录）。 |
| TE-16-F13 | P3 | tests/test_results_panel_preview_dnd.cpp:282 | fixed | tests/test_results_panel_preview_dnd.cpp 本地 ctest -j1 全文件 100% 通过（R5 轮，0 失败 0 跳过；逐组见 /tmp/te_file_runs.json）。 |
| TE-16-F14 | P3 | tests/test_r35_t05_worker_daemon_identity.py:77-80 | fixed | 两个测试类 setUp 改写 worker_daemon 模块级 _pending_proxy_buf/_pending_proxy_lines/_proxy_request_seq 却不恢复。保存原三元组并用 self.addCleanup(self._restore_proxy_state) 在测试后（含断言失败路径）恢复原引用与序号。 |
| TE-16-F15 | P3 | tests/test_runloop_recovery_r4.cpp:203-207 | wontfix-with-reason | 与 TE-07-F16 同理：root 分支用的是 Catch2 `SKIP("running as root: directory permission bits are not enforced")`（:207），CTest 明确记为 skipped（SKIP_RETURN_CODE=4），不会把未运行的用例报成 PASS；root 下目录权限位不生效是 POSIX 内核事实，SUG 也允许“明确把该用例作为非 root 专用测试单独报告”。本机 uid=1000 …。 |
| TE-17-F15 | P3 | tests/test_stac_publish.cpp:88-92 | fixed | pathInsideDir 用字符串 rfind(rootText,0)==0 判断包含，会把 /root/foo2/x 误判为 /root/foo 内路径。改为对 lexically_normal 后的 std::filesystem::path 逐组件比较前缀（rit 走到 root 末尾即真），精确相等亦真。 |
| TE-17-F16 | P3 | tests/test_shortcut_editor.cpp:94 | fixed | buttonFor(...)->click() 在 objectName 漂移时 findChild 返回空指针直接解引用崩溃。在 buttonFor 内先 REQUIRE(button != nullptr) 再返回指针，统一覆盖 :94、:146、:153 等全部调用点。 |
