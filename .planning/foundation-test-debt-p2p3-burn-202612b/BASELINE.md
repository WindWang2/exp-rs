# BASELINE — foundation-test-debt-p2p3-burn-202612b

## 1. 基线 SHA 与上游状态

- 基线捕获日期：2026-12-26（本 track Phase 0 实际执行日）
- `origin/master` = `33dbcba45762ec9bece2c8a965f6bf9fa2946757`
- `git log --oneline 33dbcba45..origin/master` → 空（无新增提交，与 GOAL 基线一致）
- `gh pr list --state open --limit 50` → `[]`（开放 PR 为 0，无让位对象）
- `gh auth status` → 已登录 WindWang2（keyring token）
- gist 下载：`https://api.github.com/gists/3ff53507fab567e555c938597b988744` → `files["review-2026-12-23-p2p3-TE.md"].content` 按 UTF-8 解码，落盘 `.planning/foundation-test-debt-p2p3-burn-202612b/review-2026-12-23-p2p3-TE.md`

## 2. 清单表（191 条，来源：gist；机器可读版 review_list.tsv）

处置状态列在对应轮次更新。状态词表：`fixed` / `already-fixed` / `not-reproduced` / `wontfix-with-reason` / `wontfix-superseded-by-1751` / `deferred-owned-by-<track>` / `needs-product-track` / `open`。

| 编号 | 级别 | 位置 | 问题摘要 | 处置状态 |
|---|---|---|---|---|
| TE-01-F02 | P2 | tests/test_adversarial_m5.cpp:143 | [P2][生命周期] tests/test_adversarial_m5.cpp:143 任一 pool slot 在 1 秒内未进入 active（高负载 CI 或调度回归），REQUIRE 直接展开栈并跳过释放 | open |
| TE-01-F03 | P2 | tests/test_agent_copilot_ui.cpp:1277-1281 | CheckpointNativeWorker 在构造函数中用 REQUIRE 等待异步任务，失败时跳过释放与 shutdownForTests，已提交 executor 继续捕获并访问已销毁的 this，形成测试失败路径 UAF | open |
| TE-01-F04 | P2 | tests/cli_doctor_bundle.py:120-122 | [P2][ocr:测试] tests/cli_doctor_bundle.py:120-122 bundle 中任一成员字节被篡改，或 manifest 的 sha256 被改成另一个 64 字符字符串 | open |
| TE-01-F05 | P2 | tests/test_agent_swarm_w4_06.cpp:360-366 | [P2][ocr:测试] tests/test_agent_swarm_w4_06.cpp:360-366,375-380 cap 常量/字段名仍存在但上限判断失效，或 MCP 赋值所在分支变为不可达/被后续逻辑覆盖 | open |
| TE-01-F06 | P2 | tests/cli_outputs.py:196-198 | 四个 cli_outputs E2E 共享同一可变 fixture，cli_outputs 还永久删除 committed.tif，CTest 未串行化，并行运行会互相污染并产生与产品无关的失败 | open |
| TE-01-F07 | P2 | tests/cli_outputs_publish.py:64-65 | cli_outputs_publish.py 使用固定兄弟目录和固定 publish-ok 目标，仅靠 finally 清理；中断残留会让后续成功发布用例误入 existing-destination 拒绝分支并稳定失败 | open |
| TE-01-F08 | P2 | tests/test_agent_copilot_ui.cpp:790-805 | [P2][ocr:测试] tests/test_agent_copilot_ui.cpp:790-805 wire test 先于任何使用 active profile 或 view:get_state 的用例运行（随机顺序或筛选后的完整二进制） | open |
| TE-02-F01 | P2 | tests/test_app_swarm_w4_17.cpp:26-45 | [P2][ocr:测试][同类:14] tests/test_app_swarm_w4_17.cpp:26-45 任何保持行为但改变格式化、标识符或注释文本的重构都会失败；反之，只要被 pin 的字符串仍在，真实行为回归仍可能通过。tests/test_autonomy_gate.cpp:796-797 甚至要求 gate 调用与 handler 之间精确为 16 个空格 | open |
| TE-02-F02 | P2 | tests/test_analysis_swarm_w1_07.cpp:115-120 | [P2][测试] tests/test_analysis_swarm_w1_07.cpp:115-120 OpenCV ANN_MLP 对 fixture 返回 fit()==false（代码明确记录 OpenCV 5.0.0 的 all-NaN 路径会发生）时，用例直接成功返回，永不执行 sidecar 截短、save/load 和 isFitted 断言 | open |
| TE-02-F03 | P2 | tests/test_algorithm_engine.cpp:99-127 | 该测试直接写真实 "SICNU"/"SICNU GEO RS" QSettings，恢复依赖顺序执行；initialize() 抛异常或进程被终止会把已删除的临时 GDAL 路径永久留在用户配置中 | open |
| TE-03-F02 | P2 | tests/test_canvas_teardown_r4.cpp:56 | [P2][测试] tests/test_canvas_teardown_r4.cpp:56 运行 Canvas teardown: used canvas with CRS extent deletes cleanly | open |
| TE-03-F03 | P2 | tests/test_cartography_templates.cpp:315-323 | [P2][测试] tests/test_cartography_templates.cpp:315-323 设置 SICNU_CARTOGRAPHY_REGENERATE_INDEX=0 后运行 catalog drift 测试 | open |
| TE-03-F05 | P2 | tests/test_autosave_store.cpp:22-30 | [P2][资源泄漏] tests/test_autosave_store.cpp:22-30 反复运行 [autosave] 测试，或失败后重跑 | open |
| TE-03-F06 | P2 | tests/test_buildci_swarm_w2b_02.cpp:115-122 | [P2][测试][同类:14] tests/test_buildci_swarm_w2b_02.cpp:115-122 对 scripts/gen_lab_fixtures.py、pi/test/*.mjs、tools/verification12/env.sh、scripts/dev/*.py 做等价重构或格式调整 | open |
| TE-03-F07 | P2 | tests/test_buildci_swarm_w6b_06.cpp:49-54 | runSnapshotDiffRef 只凭 stdout 判定参考实现契约，脚本打印预期字节后非零退出仍会被测试接受；超时分支本身会返回空串并失败，原报告该分支应排除 | open |
| TE-04-F02 | P2 | tests/test_core_swarm_w2_09.cpp:622 | [P2][测试] tests/test_core_swarm_w2_09.cpp:622,626；tests/test_core_swarm_w5_02.cpp:987；tests/test_core_swarm_w5_05.cpp:1869 Windows 的 TEMP 或 checkout 路径含中文 / 非 ANSI 字符。QString::toStdString() 产生 UTF-8， | open |
| TE-04-F03 | P2 | tests/test_contract_cross_surface_11.cpp:174-246 | [P2][测试] tests/test_contract_cross_surface_11.cpp:174-246 扫描 src/agent/runtime/conversation_checkpoint_store.cpp。该文件 537、541 行含 R"((?:^/(?<=[\s("'\[<{]))...)"，raw string 内部有双引号；lexer 把内部 " 当作普通字符串结束， | open |
| TE-04-F04 | P2 | tests/test_contract_fuzz_payload.cpp:857-891 | [P2][测试] tests/test_contract_fuzz_payload.cpp:857-891 mutated 是合法 object 且 plugins 是 array，但 applyPins 回归为返回 null / 非 object | open |
| TE-04-F05 | P2 | tests/test_core_swarm_w5_04.cpp:1799-1804 | [P2][测试] tests/test_core_swarm_w5_04.cpp:1799-1804 MiB 分支字符串被删除，indexOf("1.048576e6") 返回 -1，另一字符串仍存在 | open |
| TE-04-F06 | P2 | tests/test_change_detection.cpp:743-745 | [P2][测试] tests/test_change_detection.cpp:743-745 Windows CI 运行 [memory] case | open |
| TE-05-F02 | P2 | tests/test_dialog_wave3_pool_marshal.cpp:107 | [P2][测试] tests/test_dialog_wave3_pool_marshal.cpp:107 执行 destroyed-mid-examination CASE；waitUntil 首次调用 predicate 就返回 true | open |
| TE-05-F03 | P2 | tests/test_data_scale.cpp:516 | [P2][测试] tests/test_data_scale.cpp:516 路径索引回归导致 findByPath 返回 nullopt | open |
| TE-05-F04 | P2 | tests/test_data_formats.cpp:83 | [P2][测试] tests/test_data_formats.cpp:83；tests/test_data_doctor_batch.cpp:35 同一测试的两个 ctest 进程并行运行，或两个 worktree/CI runner 共享临时目录 | open |
| TE-05-F05 | P2 | tests/test_data_formats.cpp:93 | [P2][测试] tests/test_data_formats.cpp:93；tests/test_data_doctor_batch.cpp:44 Windows 的 TEMP/用户目录包含非 ANSI 字符（例如中文用户名） | open |
| TE-05-F06 | P2 | tests/test_e2e_open_issues.cpp:769 | [P2][测试] tests/test_e2e_open_issues.cpp:769 主机网络对 TEST-NET-1 不是静默丢弃，而是路由、代理或安全设备响应；或网络栈超时行为不同 | open |
| TE-05-F07 | P2 | tests/test_data_doctor_dialog.cpp:42 | [P2][生命周期] tests/test_data_doctor_dialog.cpp:42 该测试二进制所有 CASE 结束后进程退出 | open |
| TE-06-F01 | P2 | tests/test_geospatial_swarm_w1_19.cpp:260-275 | credential metadata 用例没有把 remote URL 注入 RasterMetadata，只覆盖 ResourceUri::display()，因此 RasterMetadata::toJson()/subdataset 的密钥泄漏回归不会被发现 | open |
| TE-06-F02 | P2 | tests/test_gui_swarm_w5_16.cpp:55 | [P2][测试] tests/test_gui_swarm_w5_16.cpp:55 生产逻辑发生空指针、生命周期或连接行为回归，但只要被检查的源码字面量仍在，测试继续绿色 | open |
| TE-06-F03 | P2 | tests/test_external_memory_10.cpp:316-330 | [P2][资源泄漏] tests/test_external_memory_10.cpp:316-330 每次运行 DiskTileStore round-trips a payload and refuses corruption 都会把 finalized scratch 文件扩展到 1 GiB + 112 字节；ScratchLease 的释放逻辑明确不删除 finalized 文件，tempRoot("tilestore") | open |
| TE-06-F04 | P2 | tests/test_fault_injection.cpp:46-65 | [P2][构建] tests/test_fault_injection.cpp:46-65,261 Windows 上测试二进制位于含中文/非 ASCII 字符的路径；GetModuleFileNameA 返回 ANSI 代码页字节，QString::fromStdString 按 UTF-8 解释，子进程路径被破坏 | open |
| TE-07-F01 | P2 | tests/test_harness9_contracts.cpp:69-71 | [P2][路径编码] tests/test_harness9_contracts.cpp:69-71,699 Windows 上测试可执行文件位于中文或非 ANSI 代码页目录，父用例启动 ledger 子进程 | open |
| TE-07-F02 | P2 | tests/test_io_fabric_catalog.cpp:400-404 | 第二个 offline 测试段在 REQUIRE_THROWS_AS 前开启进程级 offline 门，失败时跳过关闭，污染同进程后续用例；应复用前一段的 OfflineGuard | open |
| TE-07-F03 | P2 | tests/test_io_fidelity.cpp:31-35 | [P2][路径编码] tests/test_io_fidelity.cpp:31-35,145 Windows 中文 temp/profile 目录下运行 palette fidelity 用例 | open |
| TE-07-F04 | P2 | tests/test_io_paths.cpp:493-506 | [P2][路径编码] tests/test_io_paths.cpp:493-506,510-551 Windows 中文 temp/profile 目录下运行新 STAC sniff 用例 | open |
| TE-07-F05 | P2 | tests/test_io_range_cache.cpp:1490-1495 | [P2][测试][退出阶段] tests/test_io_range_cache.cpp:1490-1495,1745-1770,1821-1833 3 秒内服务器未观察到 body/retry 请求，waitUntil 返回 false | open |
| TE-07-F06 | P2 | tests/test_job_engine.cpp:1033 | [P2][测试][退出阶段] tests/test_job_engine.cpp:1033,1043,1048 job 未成功、listener 未触发，或 executor 析构门未进入 | open |
| TE-07-F07 | P2 | tests/test_lab_session_store_r16_c_t05.cpp:183-212 | [P2][测试][平台差异] tests/test_lab_session_store_r16_c_t05.cpp:183-212 Windows 上运行 read-only root 用例 | open |
| TE-07-F08 | P2 | tests/test_linux_install_smoke.py:36-39 | [P2][测试][外部进程] tests/test_linux_install_smoke.py:36-39 verify_linux_install.sh 或 fixture CLI 卡住 | open |
| TE-07-F09 | P2 | tests/test_longtail_swarm_w4_03.cpp:76-78 | [P2][测试][平台差异] tests/test_longtail_swarm_w4_03.cpp:76-78; tests/test_longtail_swarm_w4_53.cpp:32-38 Windows CI 只提供 python/项目 pin 的解释器，没有 python3 别名 | open |
| TE-07-F10 | P2 | tests/test_harness_loop_termination.cpp:99 | [P2][测试][路径编码][竞态] tests/test_harness_loop_termination.cpp:99,180,192,199,219 Windows 上 /tmp 不存在/不可写，或两个测试进程并行运行同一用例 | open |
| TE-08-F01 | P2 | tests/test_mixed_swarm_w2b_06.cpp:36 | [P2][测试][同类:14] tests/test_mixed_swarm_w2b_06.cpp:36 生产实现把该调用移入不可达分支、注释掉调用但保留字符串，或改变几何统计 Walk 的实际边界；这些用例仍只读取源码并命中子串 | open |
| TE-08-F02 | P2 | tests/test_mixed_swarm_w4_25.cpp:151 | [P2][测试] tests/test_mixed_swarm_w4_25.cpp:151 Windows 检出路径或 TEMP 含中文/非 ANSI 字符（本项目明确要求支持的场景） | open |
| TE-08-F03 | P2 | tests/test_mixed_swarm_w1_20.cpp:50 | [P2][测试] tests/test_mixed_swarm_w1_20.cpp:50 两个测试进程/CI job 同时运行，或 Windows 上不存在原生 \tmp 目录 | open |
| TE-08-F04 | P2 | tests/test_mcp_resources_subscribe.cpp:296 | gotResponse 是跨请求粘性标志，initialize 的旧响应使多个 subscribe 断言无法证明本次请求确有回复；应按 request id 记录或在每次请求前重置状态 | open |
| TE-08-F05 | P2 | tests/test_mcp_resources_sessions.cpp:194 | [P2][测试] tests/test_mcp_resources_sessions.cpp:194 将 dropResourcesSession() 改成 no-op | open |
| TE-08-F06 | P2 | tests/test_mcp_server.cpp:2133 | [P2][测试] tests/test_mcp_server.cpp:2133 开发者/CI 环境预先设置 SICNU_TEST_MCP_UNICODE_BASE | open |
| TE-09-F04 | P2 | tests/test_model_runtime_stress.cpp:487-495 | [P2][测试] tests/test_model_runtime_stress.cpp:487-495 同一进程先运行第一个 same-key 用例，再运行 CPU/failed 用例；RegistryReset（71-89）不重置该计数，releaseAll() 也不重置（src/operators/runtime/model_runtime.cpp:1726-1732）。 | open |
| TE-09-F05 | P2 | tests/test_object_hierarchy.cpp:145-166 | [P2][测试] tests/test_object_hierarchy.cpp:145-166,204-225 把生产实现回退成旧 int 索引/32-bit 计数，再运行这两个用例 | open |
| TE-09-F06 | P2 | tests/test_paths.cpp:57-61 | [P2][测试] tests/test_paths.cpp:57-61 AppPaths::samplesDataDir() 因回归永远返回空；仓库实际存在 data/samples/manifest.template.json，正常解析应非空 | open |
| TE-09-F07 | P2 | tests/test_model_ensemble.cpp:36-43 | [P2][测试] tests/test_model_ensemble.cpp:36-43 member B 在完成 4 次 forward 前抛错；runMembersBounded 设置 stopWorkers 并等待所有 worker，但 member A 仍阻塞在 atomic wait | open |
| TE-09-F08 | P2 | tests/test_native_conversation_runtime.cpp:40-45 | [P2][资源泄漏] tests/test_native_conversation_runtime.cpp:40-45 该 target 使用 Catch2::Catch2WithMain（tests/CMakeLists.txt:209-220），没有 Qt application；首个用例调用 application() 即裸分配 | open |
| TE-09-F09 | P2 | tests/test_output_catalog.cpp:342 | [P2][测试] tests/test_output_catalog.cpp:342,352,409,576；tests/test_output_archived_read.cpp:208 Windows CI 账户未启用 Developer Mode/SeCreateSymbolicLinkPrivilege | open |
| TE-09-F10 | P2 | tests/test_operators_swarm_w4_35.cpp:217-267 | [P2][测试] tests/test_operators_swarm_w4_35.cpp:217-267；tests/test_operators_swarm_w4_37.cpp:84-256；tests/test_operators_swarm_w4_39.cpp:32-38 生产行为回退，但相关字符串仍存在于死代码、注释或未执行分支；或无害格式化/重命名 | open |
| TE-10-F01 | P2 | tests/test_pi_p4_real_model.py:51-65 | [P2][测试] tests/test_pi_p4_real_model.py:51-65 设置 SICNU_PI_P4_REAL=1 且完整 credential/product 环境，driver 真正执行 real acceptance。scripts/pi_p4_acceptance.py:769-773 写的是 report-en.json，不是 report-en-real.json； | open |
| TE-10-F02 | P2 | tests/test_processing_swarm_w4_43.cpp:12-18 | [P2][测试] tests/test_processing_swarm_w4_43.cpp:12-18；tests/test_processing_swarm_w4_46.cpp:18-24 标准 ctest --preset linux-dev 或 Windows scripts/build.ps1 -Test 运行 test_processing_swarm_w4_43 / test_processing_swarm_w4_46。 | open |
| TE-10-F03 | P2 | tests/test_plugin_host_process.cpp:1543-1570 | deadline 负例把 50ms quota 同时用于必超时的 iso-hang 和恢复后的 iso-echo，使正确恢复在慢环境下仍可能假红；应为两阶段设置独立 deadline | open |
| TE-10-F04 | P2 | tests/test_processing_swarm_w1_31.cpp:346-350 | [P2][测试] tests/test_processing_swarm_w1_31.cpp:346-350 删除 TpsInterpolator::fit 的 2048 控制点上限后运行本用例。2049 个点全部共线，TPS 增广矩阵的仿射块秩不足，后续求解仍会失败 | open |
| TE-10-F05 | P2 | tests/test_platform5.cpp:1085-1094 | [P2][测试] tests/test_platform5.cpp:1085-1094 实现把“有 dates、无 scene_count”从 warning 升级为 blocked，或反过来降级为 ok 但保留 issue code | open |
| TE-10-F06 | P2 | tests/test_pi_p5_probe_schema.cpp:96-133 | [P2][测试] tests/test_pi_p5_probe_schema.cpp:96-133 从 shell report here-document 删除某字段，但同一 key 仍出现在脚本其他 JSON 片段；或双方同时删除某个 lifecycle payload 字段 | open |
| TE-10-F07 | P2 | tests/test_platform_durable_sidecar.cpp:70-81 | [P2][资源泄漏][待确认] tests/test_platform_durable_sidecar.cpp:70-81,163-204 在未启用 longPathAware 的 Windows 上运行 Windows sidecars verify, recover and clean up long Unicode paths。子路径超过 MAX_PATH，但 ScratchDir 析构用未加 \\?\ 前缀的根路径递归删除， | open |
| TE-11-F04 | P2 | tests/test_provider_http.cpp:567-581 | [P2][测试][RAII] tests/test_provider_http.cpp:567-581 临时目录创建或后续 REQUIRE 失败 | open |
| TE-11-F05 | P2 | tests/test_provider_python.cpp:490-505 | [P2][测试][RAII] tests/test_provider_python.cpp:490-505 workspace 内脚本解析断言失败 | open |
| TE-11-F06 | P2 | tests/test_python_agent_gui_delivery.cpp:1131-1137 | [P2][安全][生命周期] tests/test_python_agent_gui_delivery.cpp:1131-1137,1275-1279 real-model branch 在 profile 安装后任一 REQUIRE 失败（工具未调用、metrics 缺失、输出错误等） | open |
| TE-11-F07 | P2 | tests/test_python_output_discard.cpp:250-254 | [P2][测试][可移植性] tests/test_python_output_discard.cpp:250-254 Windows 无 symlink privilege时，QFile::link 可退回 .lnk shortcut | open |
| TE-11-F08 | P2 | tests/test_python_runtime_packaging.py:43-53 | [P2][测试][竞态] tests/test_python_runtime_packaging.py:43-53 系统 temp 根已存在 escape，或并行进程创建/删除同名路径 | open |
| TE-11-F09 | P2 | tests/test_r14_B_runtime_providers.cpp:152-171 | [P2][测试][资源] tests/test_r14_B_runtime_providers.cpp:152-171 SICNU_HTTP_ALLOW_PRIVATE 原先已设置 | open |
| TE-11-F10 | P2 | tests/test_r14_D_vector_edit_honesty.cpp:147-177 | [P2][测试][竞态] tests/test_r14_D_vector_edit_honesty.cpp:147-177 某 case 实际 modal 数少于 budget，case 结束后剩余 timer 在下一 case 的 nested modal loop 中执行 | open |
| TE-11-F11 | P2 | tests/test_r15_B_cli_private_network.cpp:60-101 | [P2][测试][资源] tests/test_r15_B_cli_private_network.cpp:60-101 CLI 挂死或子进程继承 stdout 不退出；任一 spawn setup REQUIRE 失败 | open |
| TE-11-F12 | P2 | tests/test_r15_B_geodata_persistence.cpp:156-224 | kill-9 发布窗口测试用微秒级 sleep 推断 child 已开始工作，child 未及时调度时 40 轮都命中不了目标窗口，固定 seed 仍会假失败 | open |
| TE-11-F13 | P2 | tests/test_r15_C_provider_degradation.cpp:206-222 | [P2][测试][RAII] tests/test_r15_C_provider_degradation.cpp:206-222 测试运行前两个 env 已有值 | open |
| TE-11-F14 | P2 | tests/test_r22_workbench_ui_contract.cpp:145-179 | [P2][测试][断言] tests/test_r22_workbench_ui_contract.cpp:145-179 生产生命周期行为回归但源码文本仍保留声明 | open |
| TE-11-F15 | P2 | tests/test_r25_b_import_preflight.cpp:263-267 | [P2][测试][资源] tests/test_r25_b_import_preflight.cpp:263-267 netCDF fixture 成功打开 | open |
| TE-11-F16 | P2 | tests/test_r26_workbench_guided.cpp:219-254 | [P2][测试][可移植性] tests/test_r26_workbench_guided.cpp:219-254 非 Linux，或 Windows 特权 runner 可创建根盘 \proc | open |
| TE-11-F17 | P2 | tests/test_r27_t02_resume_lock.cpp:241-257 | resume-lock 测试在 worker 进入 compute 前无限等待 promise；提前返回会挂死，提前抛异常会因线程内未捕获异常而 abort，应使用有界等待并保证 release/join | open |
| TE-11-F18 | P2 | tests/test_r27_t04_classification_orphan.cpp:157-207 | [P2][测试][断言] tests/test_r27_t04_classification_orphan.cpp:157-207 重排函数、添加注释或改变字符串距离 | open |
| TE-11-F19 | P2 | tests/test_r27_t04_async_bench.cpp:175-197 | [P2][测试][竞态] tests/test_r27_t04_async_bench.cpp:175-197 首次 landing 已完成，后续 recompute 仍在跑 | open |
| TE-12-F03 | P2 | tests/test_r29_t04_completion_ledger_loop.cpp:61-64 | [P2][测试] tests/test_r29_t04_completion_ledger_loop.cpp:61-64 两个 worktree/构建目录对同一 CASE 并行运行 ctest；二者使用相同 r29_t04_ledger_loop 或 r29_t04_ledger_nopass 临时根 | open |
| TE-12-F04 | P2 | tests/test_r30_t02_cancel_isolation.cpp:309-314 | 该取消隔离测试在首个 REQUIRE 失败时未 join 工作线程，会把可诊断的回归断言升级为测试进程 abort；位置 tests/test_r30_t02_cancel_isolation.cpp:309-314 | open |
| TE-12-F05 | P2 | tests/test_r30_t01_science_e2e.cpp:44-60 | [P2][测试] tests/test_r30_t01_science_e2e.cpp:44-60,339-360 Windows 或其他非 Linux 平台运行该 CASE；两次采样均为 -1，差值为 0 | open |
| TE-13-F02 | P2 | tests/test_r30_t03_import_selection.cpp:105-108 | [P2][测试] tests/test_r30_t03_import_selection.cpp:105-108 GDAL 未编入 netCDF driver，或 GDALCreate 因 fixture/磁盘问题失败；四个 case 在 105、143、228、331 行均走该分支 | open |
| TE-13-F03 | P2 | tests/test_r31_t01_result_semantics.cpp:198-201 | [P2][生命周期] tests/test_r31_t01_result_semantics.cpp:198-201 直接运行整个 test binary（不加 Catch2 case filter，或任何复用进程的 harness）；前两个 case 返回后局部 autoLoadPaths 销毁，后续 case 若触发 layerAutoLoadRequested，旧 lambda 仍被调用 | open |
| TE-13-F04 | P2 | tests/test_r30_t06_history_action_parity.cpp:58-65 | [P2][测试] tests/test_r30_t06_history_action_parity.cpp:58-65 把一个损坏/文本 .tif 放入历史输出；artifactKind() 仅按后缀返回 Raster，面板启用 Compare 并发出 compareRequested，但 shell 的 loadRasterLayer() 无法打开 | open |
| TE-13-F05 | P2 | tests/test_r30_t07_gui.cpp:383-400 | [P2][测试] tests/test_r30_t07_gui.cpp:383-400 假设生产保存失败会截断/破坏旧 session；该 case 在触发保存前已删除旧文件，失败后又由测试亲手写回 before | open |
| TE-13-F06 | P2 | tests/test_r30_t05_journal_read_bound.cpp:32-40 | [P2][资源/竞态] tests/test_r30_t05_journal_read_bound.cpp:32-40 两个进程并发运行同一 case（并行 ctest 分片、重复运行、CI 重试），或同一 case 连续运行；两者得到同一目录并互相删除。三个 case 分别留下约 64 MiB、64 MiB、8 MiB 文件 | open |
| TE-13-F07 | P2 | tests/test_r31_t01_workflow_resume.cpp:121-137 | [P2][生命周期] tests/test_r31_t01_workflow_resume.cpp:121-137 worker 已进入 release.acquire() 后，QDir::setCurrent(other.path()) 失败（或该 REQUIRE 与 release 之间任何致命断言触发） | open |
| TE-13-F08 | P2 | tests/test_r30_t04_wait_boundaries.cpp:189-201 | [P2][测试] tests/test_r30_t04_wait_boundaries.cpp:189-201 回归让未知 task id 也等待完整 timeout 再返回；100ms 仍远小于 400ms，测试通过 | open |
| TE-13-F09 | P2 | tests/test_r30_t03_vrt_prepare_control.cpp:199-223 | [P2][测试] tests/test_r30_t03_vrt_prepare_control.cpp:199-223 实现先启动第二个 warp，随后在 warp 内部因 cancel flag 退出且尚未发出完成回调；计数仍为 1 | open |
| TE-14-F01 | P2 | tests/test_r33_t01_sentinels.cpp:273 | SAR sentinel 测试在读取 intersect 输出后未检查向量尺寸即索引 [0]/[7]，会把输出读取失败变成测试进程 UB；位置 tests/test_r33_t01_sentinels.cpp:271-274 | open |
| TE-14-F02 | P2 | tests/test_r33_t01_median_large.cpp:240 | [P2][ocr:测试][同类:6] tests/test_r33_t01_median_large.cpp:240 all-NaN section 中 runMedian() 只确认输出文件存在；若 GDAL 打开或读波段失败，readRaster() 返回空向量，range-for 执行零次 | open |
| TE-14-F03 | P2 | tests/test_r31_t03_guide_packaging.py:64 | [P2][ocr:测试][同类:14] tests/test_r31_t03_guide_packaging.py:64 安装目标被改错、install(FILES ...) 命令被注释，或文件名/目标路径仅出现在其他命令或注释中；子串仍存在，测试通过 | open |
| TE-14-F04 | P2 | tests/test_r32_t05_ops_sdk.cpp:628 | [P2][ocr:测试][同类:2,15] tests/test_r32_t05_ops_sdk.cpp:628 生产 src/sdk/exprs/plugin_package.cpp:528 的 builder["stackLimit"] = 16 若被删除或提高到 40 以上，40 层数组会被默认 reader 正常解析，随后仍因 !store.isObject() 被拒绝；上述三个断言全部保持通过 | open |
| TE-14-F05 | P2 | tests/test_r32_t02_feather_rows.cpp:676 | [P2][ocr:测试] tests/test_r32_t02_feather_rows.cpp:676 engine 对一个 all-NoData tile 错误执行 forward，但仍把 core 标成 NoData、保持 tilesSkippedNoData == 2，并报告 tilesProcessed == 1 | open |
| TE-15-F01 | P2 | tests/test_r33_t02_wire_admission.cpp:424 | [P2][测试] tests/test_r33_t02_wire_admission.cpp:424 设置 SICNU_FORCE_OFFLINE=1，或主机无法创建 loopback TCP 探针；测试进程返回 77，CTest 将该 CASE 记为失败 | open |
| TE-15-F02 | P2 | tests/test_r35_t04_chunk_contracts.cpp:264 | [P2][测试] tests/test_r35_t04_chunk_contracts.cpp:264 高负载 CI 上线程调度超过 50ms，cancel 先于线程 park；pop/push 因 m_cancelled/m_closed 直接返回 false，断言仍通过 | open |
| TE-15-F03 | P2 | tests/test_r33_t06_preview_identity.cpp:169 | [P2][测试] tests/test_r33_t06_preview_identity.cpp:169 preview worker 卡死、pool 未调度 fence task，或线程创建失败；测试线程永久自旋，最终只能由 CTest 默认 300s 外层超时终止 | open |
| TE-16-F02 | P2 | tests/test_radiometric_transition.cpp:298 | [P2][契约][测试] tests/test_radiometric_transition.cpp:298 按 ADR 0158 补齐直接 Radiance→Boa 边；isLawfulEdge 返回 true，本用例立即失败 | open |
| TE-16-F03 | P2 | tests/test_recipe_operator_contract.cpp:137 | [P2][测试][同类:12] tests/test_recipe_operator_contract.cpp:137 使任意一个 shipped recipe JSON 损坏、超过 8 MiB、版本不支持或 recipe_id 类型错误；reload() 把它写入 loadProblems() 并继续加载其余文件 | open |
| TE-16-F04 | P2 | tests/test_results_panel_preview_dnd.cpp:313 | [P2][测试] tests/test_results_panel_preview_dnd.cpp:313 worker 尚未开始，或首个文件尚未开始复制时 cancel 已置位；测试仍看到 cancelled 并通过 | open |
| TE-16-F05 | P2 | tests/test_science_context_broker.cpp:443 | [P2][生命周期][测试] tests/test_science_context_broker.cpp:443 hits.size()/total/truncated 任一断言失败，栈上 broker 已析构，但全局 shared broker 仍指向它 | open |
| TE-16-F06 | P2 | tests/test_schema_form_4.cpp:536 | [P2][生命周期][测试] tests/test_schema_form_4.cpp:536 blocker 启动后任一前置断言失败（例如 form 未生成 combo），栈展开进入 QThreadPool 析构；worker 仍在等永不置位的 release | open |
| TE-16-F07 | P2 | tests/test_runtime_observability_dialog.cpp:192 | [P2][测试][同类:14] tests/test_runtime_observability_dialog.cpp:192 无害注释或标识符包含 clear 即使行为完全只读也会失败；反之，通过别名、封装或拆分字符串发出的 destructive call 仍可通过 | open |
| TE-16-F08 | P2 | tests/test_runtime_observability_dialog.cpp:148 | [P2][路径编码] tests/test_runtime_observability_dialog.cpp:148 Windows 用户名、temp 或 repo 路径含中文/非 ANSI 字符；QString::toStdString() 产生 UTF-8，而 Windows 窄流按 ANSI 代码页解释 | open |
| TE-17-F04 | P2 | tests/test_selection_context.cpp:506 | [P2][测试] tests/test_selection_context.cpp:506 进入 identical pipeline node announcements do not reschedule，此时 spy.count() 已经为 2 | open |
| TE-17-F05 | P2 | tests/test_scientific_planner_ir.cpp:214 | [P2][测试] tests/test_scientific_planner_ir.cpp:214 detection 或 map_product 的映射在生产代码中退化为空字符串，但 projection 仍输出对应 warning | open |
| TE-17-F06 | P2 | tests/test_stac_cog_validation.cpp:143 | 一次性 JSON fixture 在验证提前返回时先 join 阻塞在 accept 的线程，会把本可报告的测试失败变成测试进程挂死；位置 tests/test_stac_cog_validation.cpp:143-169 | open |
| TE-17-F07 | P2 | tests/test_startup_loaders.cpp:27 | [P2][并发] tests/test_startup_loaders.cpp:27（同类：共享临时目录） 两个 worktree/CI shard 同时运行同名测试 | open |
| TE-17-F08 | P2 | tests/test_spatial_notifications_tool.cpp:143 | [P2][生命周期] tests/test_spatial_notifications_tool.cpp:143 REQUIRE(result.success) 或文件存在断言失败；或运行前已存在 SICNU_MCP_WORKSPACE | open |
| TE-17-F09 | P2 | tests/test_session_window_wiring.cpp:112 | [P2][测试] tests/test_session_window_wiring.cpp:112 safe-mode 用例中任意 REQUIRE 失败；或 registry 在测试进程中本来为空 | open |
| TE-17-F10 | P2 | tests/test_scripts_swarm_w4_69.cpp:106 | [P2][测试] tests/test_scripts_swarm_w4_69.cpp:106 运行 export lab map MCP: empty content and broken pipe are typed failures | open |
| TE-17-F11 | P2 | tests/test_surface_e2e.cpp:120 | [P2][测试] tests/test_surface_e2e.cpp:120 malformed request 后、错误响应前插入任意不带 id 的 notification | open |
| TE-17-F12 | P2 | tests/test_spectral_library_data.cpp:596 | [P2][边界] tests/test_spectral_library_data.cpp:596（同类:4；旧账 R1/189-01） shipped spectrum 数组短于 361 项 | open |
| TE-17-F13 | P2 | tests/test_startup_loaders.cpp:100 | [P2][测试] tests/test_startup_loaders.cpp:100 template/capability loader 静默丢弃全部坏文件且不记录 loadProblems | open |
| TE-17-F14 | P2 | tests/test_spectral_library_dialog.cpp:137 | [P2][测试] tests/test_spectral_library_dialog.cpp:137 Windows 目录权限语义、root 用户或其他可绕过目录写权限的环境 | open |
| TE-18-F01 | P2 | tests/test_verification_failure_11.cpp:182-197 | [P2][测试] tests/test_verification_failure_11.cpp:182-197 RSOperatorRegistry::create(id) 对 io:translate、io:warp 或 rs:band_ratio 返回空指针时，F4 的 DYNAMIC_SECTION 解空指针 | open |
| TE-18-F02 | P2 | tests/test_workflow_cancel.cpp:310-328 | [P2][生命周期] tests/test_workflow_cancel.cpp:310-328 cancelRun 返回 false、终态超时或 states.contains("Canceled") 失败，REQUIRE 提前展开栈；单例 WorkflowRunCoordinator 仍持有捕获已销毁 states/statesMutex 的回调 | open |
| TE-18-F03 | P2 | tests/test_workflow_checkpoint_cache.cpp:448-468 | checkpoint cancel-race 测试在 join 前有多个 REQUIRE，失败展开时 joinable canceler 析构会 abort 测试进程；位置 tests/test_workflow_checkpoint_cache.cpp:449-468 | open |
| TE-18-F04 | P2 | tests/test_tool_type_fuzz.cpp:197-205 | [P2][测试] tests/test_tool_type_fuzz.cpp:197-205 layout:create 的 required name="x" 保持合法，optional page_size 被替换为 object/array/int/bool；生产实现把非字符串 page_size 当作缺省 "A4"，随后 createLayout("x", ...) 成功 | open |
| TE-18-F05 | P2 | tests/test_temporal_operators_10.cpp:583 | [P2][边界] tests/test_temporal_operators_10.cpp:583 被测 CSV 输出回归导致 valid_count 列被删除或改名，indexOf 返回 -1，随后访问 cols[-1] | open |
| TE-18-F06 | P2 | tests/test_workflow_run_coordinator.cpp:234-248 | [P2][测试] tests/test_workflow_run_coordinator.cpp:234-248 共享 CI 主机一次 >100 ms 的调度抢占发生在 runs()/runForPipeline()/explainDump() 三次查询期间 | open |
| TE-18-F07 | P2 | tests/test_vendored_swarm_w6b_05.cpp:53-72 | [P2][测试] tests/test_vendored_swarm_w6b_05.cpp:53-72；tests/test_tests_swarm_w3_23.cpp:11-28 生产代码保留这些字符串但改变比较方向、把检查移到分配之后、或让 CMake helper 忽略 SKIP_RETURN_CODE；测试仍绿 | open |
| TE-19-F02 | P2 | tests/agent/test_mcp_prompts_schema.cpp:635 | [P2][路径编码] tests/agent/test_mcp_prompts_schema.cpp:635 Windows 用户目录或临时目录含非 ASCII 字符（如中文用户名）；QTemporaryDir 返回 Unicode 路径，toStdString() 产生 UTF-8，而 MSVC 窄字符 ofstream / filesystem::path(std::string) 按本地 ANSI 代码页解释 | open |
| TE-19-F03 | P2 | tests/support/modal_watchdog.cpp:626 | [P2][测试] tests/support/modal_watchdog.cpp:626 offscreen GUI 测试回归导致 modal exec() 永久阻塞；watchdog 在约 6 秒后点击 Discard 或 reject，测试随后继续执行 | open |
| TE-02-F04 | P3 | tests/test_agent_swarm_w4_13.cpp:95-113 | 非 Unix 分支只有 CHECK(true)，Windows 上 FIFO 回归静默消失 | open |
| TE-02-F05 | P3 | tests/test_agent_swarm_w4_11.cpp:203-220 | causes 缺失或非数组时整个断言被跳过，仍算通过 | open |
| TE-02-F06 | P3 | tests/test_app_swarm_p2_georef.cpp:20-37 | 修改全局 QSettings::setPath 后未恢复，并把默认格式硬编码为 NativeFormat | open |
| TE-02-F07 | P3 | tests/test_app_swarm_w1_09.cpp:351-357 | 用 processEvents + 10 秒轮询等待曲线完成，而非完成回调 | open |
| TE-02-F08 | P3 | tests/test_app_swarm_w4_18.cpp:135-139 | 全局 sForceRasterizeGeometriesFailure 手动恢复，异常时污染后续用例 | open |
| TE-02-F09 | P3 | tests/test_app_swarm_w4_19.cpp:171-204 | fake executor 返回 task id 17 且未提供 cancel hook；session 析构回退到真实 TaskCenter::cancelTask(17) | open |
| TE-03-F08 | P3 | tests/test_cartography_quality.cpp:608 | [P3][测试] tests/test_cartography_quality.cpp:608 把 repair 的上限从 10 回退到更小值，或 swarm fixture 提前收敛 | open |
| TE-03-F09 | P3 | tests/test_challenger_m2_1_harness.cpp:612-613 | [P3][测试] tests/test_challenger_m2_1_harness.cpp:612-613,698-699 execute() 吞掉 ChunkCancelled 并正常返回 | open |
| TE-04-F07 | P3 | tests/test_conversation_list.cpp:365-373 | [P3][测试] tests/test_conversation_list.cpp:365-373 测试进程退出；若 target 初始化了任何 QGIS global，函数静态 QApplication 的 atexit 析构顺序存在风险 | open |
| TE-04-F08 | P3 | tests/test_conversation_checkpoint_store.cpp:25-32 | [P3][资源泄漏] tests/test_conversation_checkpoint_store.cpp:25-32；tests/test_conversation_fork_export.cpp:34-41 任一新 conversation test case 结束 | open |
| TE-04-F09 | P3 | tests/test_chunk_resume_11.cpp:105-110 | [P3][边界] tests/test_chunk_resume_11.cpp:105-110 SICNU_TEST_CRASH_AFTER 为超长数字串（超出 int 范围） | open |
| TE-04-F10 | P3 | tests/test_contract_fuzz_paths.cpp:103-105 | [P3][UB] tests/test_contract_fuzz_paths.cpp:103-105 执行 independentlyContained | open |
| TE-04-F11 | P3 | tests/test_cli_batch_manifest.cpp:431-453 | [P3][资源] tests/test_cli_batch_manifest.cpp:431-453 中间 REQUIRE 失败 | open |
| TE-04-F12 | P3 | tests/test_contract_census_11.cpp:354-384 | [P3][竞态] tests/test_contract_census_11.cpp:354-384；tests/test_contract_fuzz_payload.cpp:1032-1035 两个重叠的测试进程运行同一 case（例如重叠 ctest 调用） | open |
| TE-04-F13 | P3 | tests/test_core_swarm_w2_01.cpp:117-134 | [P3][全局状态] tests/test_core_swarm_w2_01.cpp:117-134 findFile 回归并改变 CWD，或断言失败提前退出 | open |
| TE-04-F14 | P3 | tests/test_core_swarm_w2_02.cpp:203-215 | [P3][测试] tests/test_core_swarm_w2_02.cpp:203-215；tests/test_core_swarm_w2_08.cpp:537-550 旧对象被替换但未释放 | open |
| TE-04-F15 | P3 | tests/test_core_swarm_w2_02.cpp:188-200 | [P3][竞态] tests/test_core_swarm_w2_02.cpp:188-200 另一进程/用户创建同名目录，或 bug 创建后测试失败 | open |
| TE-04-F16 | P3 | tests/test_core_swarm_w2_03.cpp:191-202 | [P3][测试] tests/test_core_swarm_w2_03.cpp:191-202 malformed 输入被静默接受，或 valid 输入未加载 | open |
| TE-04-F17 | P3 | tests/test_core_swarm_w2_03.cpp:271-279 | [P3][死代码] tests/test_core_swarm_w2_03.cpp:271-279 编译该新测试文件 | open |
| TE-04-F18 | P3 | tests/test_core_swarm_w2_07.cpp:426-441 | [P3][测试] tests/test_core_swarm_w2_07.cpp:426-441 移除 mMutex 锁但保留功能结果 | open |
| TE-04-F19 | P3 | tests/test_core_swarm_w5_01.cpp:439-453 | [P3][全局状态] tests/test_core_swarm_w5_01.cpp:439-453 start 成功后的任一 CHECK 失败或异常 | open |
| TE-04-F20 | P3 | tests/test_core_swarm_w5_01.cpp:679-963 | [P3][测试] tests/test_core_swarm_w5_01.cpp:679-963 clang-format 或无关格式调整 | open |
| TE-05-F08 | P3 | tests/test_data_swarm_w1_14.cpp:88 | [P3][测试] tests/test_data_swarm_w1_14.cpp:88 该 CASE 结束后继续运行同二进制后续 CASE 或进程退出 | open |
| TE-05-F09 | P3 | tests/test_ensemble_scene.cpp:249 | [P3][测试] tests/test_ensemble_scene.cpp:249 输出数据集能打开，但某个 band 的 RasterIO 失败 | open |
| TE-05-F10 | P3 | tests/test_execution_plane_9.cpp:1430 | [P3][测试] tests/test_execution_plane_9.cpp:1430 markTaskCompleted 与 store 调用之间出现含花括号的注释/字符串，或锁作用域重构但行为不变 | open |
| TE-05-F11 | P3 | tests/test_diagnostics_bundle_redaction.cpp:388 | [P3][测试] tests/test_diagnostics_bundle_redaction.cpp:388 zip packer 从 STORE 改为 DEFLATE，或 secret 未 redact 但被压缩 | open |
| TE-05-F12 | P3 | tests/test_dual_viewport_sync.cpp:216 | [P3][测试] tests/test_dual_viewport_sync.cpp:216 primary.setExtent(30,30,40,40) 后立即调用 | open |
| TE-06-F05 | P3 | tests/test_geometry.cpp:178-190 | [P3][资源泄漏] tests/test_geometry.cpp:178-190 GDALCreate 成功后任一 REQUIRE 失败，或 OGR_L_CreateField/OGR_L_CreateFeature 失败，栈展开跳过后续 GDALClose/OGR_Fld_Destroy/OGR_F_Destroy | open |
| TE-06-F06 | P3 | tests/test_fusion_quality_report.cpp:312-330 | [P3][测试] tests/test_fusion_quality_report.cpp:312-330 若 fork 时 Qt/QGIS 已有后台线程或持锁，子进程继承不可用锁，随后调用 QFile、std::string 等非 async-signal-safe 操作可能死锁 | open |
| TE-06-F07 | P3 | tests/test_georef_window_rpc_mode.cpp:87-107 | [P3][测试] tests/test_georef_window_rpc_mode.cpp:87-107 正常测试运行会经 RsGeorefParamsPanel 的 crsChanged 连接写入真实 QSettings；若 95/99/104 行断言失败，107 行清理不执行，用户原值被 UTM 或 WGS84 覆盖 | open |
| TE-06-F08 | P3 | tests/test_geospatial_swarm_w4_32.cpp:248-249 | [P3][测试] tests/test_geospatial_swarm_w4_32.cpp:248-249 若 inspectVector() 回归为完全不返回 extent（hasExtent == false），该用例不会执行任何断言，仍显示通过 | open |
| TE-07-F11 | P3 | tests/test_help_core.cpp:501-518 | 生产 anchor 行为用源码 contains("helpid:/%1") 代验，重构/注释变化会误报或漏报 | open |
| TE-07-F12 | P3 | tests/test_histogram_stretch_widget.cpp:113-124 | pumpUntil 以 msleep + 轮询状态等待异步扫描，未等待完成信号 | open |
| TE-07-F13 | P3 | tests/test_histogram_stretch_widget.cpp:572 | dataProvider()->block() 返回的 QgsRasterBlock 未释放 | open |
| TE-07-F14 | P3 | tests/test_interaction_tools.cpp:419-428 | 超时路径 detach 阻塞 worker 并泄漏 canvas/service，随后 Qt application 销毁，失败退出阶段仍可能崩溃 | open |
| TE-07-F15 | P3 | tests/test_io_atomic_failures.cpp:325-344 | #791 main-backup 分支在 Windows/无跨设备环境 WARN + return，CI 静默失去覆盖 | open |
| TE-07-F16 | P3 | tests/test_io_metadata_patch.cpp:193-196 | root 下直接 SKIP，常见 root 容器失去 read-only 负例 | open |
| TE-07-F17 | P3 | tests/test_jsonio.cpp:55-74 | 固定临时文件名 jsonio_rf_test.json，并行会互相截断，失败会留文件 | open |
| TE-07-F18 | P3 | tests/test_lab_batch.cpp:270-294 | /dev/full 写失败回归在 Windows 走 SUCCEED，静默失去覆盖 | open |
| TE-07-F19 | P3 | tests/test_lab_chains.cpp:239-246 | QgsProject::removeMapLayer 不删除 layer，清理后未 delete/takeMapLayer | open |
| TE-07-F20 | P3 | tests/test_lab_grading.cpp:203-225 | 新 temporal/SAR 用例多个 REQUIRE 后才 GDALClose，失败泄漏句柄 | open |
| TE-07-F21 | P3 | tests/test_lab_source.cpp:96-124 | 固定 temp 目录名和固定兄弟文件名，无进程隔离 | open |
| TE-07-F22 | P3 | tests/test_layout_tools.cpp:593-623 | 500-item 性能用例删除 listMs/readMs/editMs 阈值，只留 INFO，O(n²) 回归不再失败 | open |
| TE-07-F23 | P3 | tests/test_lineage_graph.cpp:124-127 | 修改 SICNU_LLM_KEYCHAIN、QSettings format、organization/application name 后未恢复 | open |
| TE-07-F24 | P3 | tests/test_lineage_graph.cpp:210-214 | 用固定 QTest::qWait(20) 制造时间差，低精度时钟/时间调整仍可能偶发失败 | open |
| TE-07-F25 | P3 | tests/test_longtail_swarm_w4_03.cpp:25-37 | 用源码 indexOf/contains 代替行为断言（同类:14） | open |
| TE-07-F26 | P3 | tests/test_maptool_layer_guard.cpp:242 | 多个 UAF 回归以 REQUIRE(true) 收尾，本身不能失败；工具若因其他原因 no-op 仍通过 | open |
| TE-08-F07 | P3 | tests/test_mixed_swarm_w4_01.cpp:110 | [P3][测试] tests/test_mixed_swarm_w4_01.cpp:110 check_braces.py 挂起或启动失败 | open |
| TE-08-F08 | P3 | tests/test_mixed_swarm_w1_28.cpp:259 | [P3][测试] tests/test_mixed_swarm_w1_28.cpp:259 attachPluginSchema、page 或 button 查找失败 | open |
| TE-08-F09 | P3 | tests/test_mixed_swarm_w4_52.cpp:249 | [P3][测试] tests/test_mixed_swarm_w4_52.cpp:249 该 TEST_CASE 执行 | open |
| TE-08-F10 | P3 | tests/test_mixed_swarm_w4_48.cpp:2 | [P3][测试] tests/test_mixed_swarm_w4_48.cpp:2 维护者依据文件头判断 CI 覆盖 | open |
| TE-09-F11 | P3 | tests/test_notification_store.cpp:281-284 | &instance() == &instance() 对同一 accessor 恒真，不能证明跨 TU/进程级唯一性。 | open |
| TE-09-F12 | P3 | tests/test_obia_task_center.cpp:180-182 | QTest::qWaitFor 前保留 6000 次空 busy-spin，浪费 CPU 且可能拖慢 worker 调度。 | open |
| TE-10-F08 | P3 | tests/test_plugin_host_process.cpp:1722-1742 | missing-worker 用例新增 elapsedMs < 1000 绝对墙钟门禁；调度抖动即可假红。缺二进制预检通常立即返回，因此由 P2 降为 P3。 | open |
| TE-12-F06 | P3 | tests/test_r29_t02_chains.cpp:407-409 | [P3][测试] tests/test_r29_t02_chains.cpp:407-409 恢复任务 againInfo 的 payload 缺少 artifact；守卫检查的是旧任务 okInfo，因此不会提前失败，后续对 againInfo 的未守卫 operator[]/asString() 可能抛异常或在 debug 中止 | open |
| TE-12-F07 | P3 | tests/test_r29_t04_studio_spec_unification.cpp:417-419 | [P3][测试] tests/test_r29_t04_studio_spec_unification.cpp:417-419 非法 spec 后 listRuns 自身返回错误；空结果断言被跳过，但后续 typed-refusal 日志检查仍可通过 | open |
| TE-12-F08 | P3 | tests/test_r29_t01_science_scenarios.cpp:223-229 | [P3][测试] tests/test_r29_t01_science_scenarios.cpp:223-229 第三次 extraction 成功但返回不同样本/顺序；测试不会比较 res3 与 res | open |
| TE-14-F06 | P3 | tests/test_r32_t05_ops_sdk.cpp:42 | uniqueTemp() 定义后全文件无调用（Dead Code）。 | open |
| TE-14-F07 | P3 | tests/test_r33_t01_hillshade_nodata.cpp:23 | kNoData 定义后全文件无引用（Dead Code）。 | open |
| TE-15-F04 | P3 | tests/test_r33_t06_preview_identity.cpp:558 | [P3][测试] tests/test_r33_t06_preview_identity.cpp:558 临时目录位于时间戳分辨率粗于 25ms 的文件系统（如 FAT/exFAT、部分网络盘）时，重写后 mtime 可能不变，测试假失败 | open |
| TE-16-F09 | P3 | tests/test_radiometric_vocabulary_contract.cpp:50-52 | 新增 Brovey token 用字面量而非生产常量，实际 writer 拼写漂移不会被合同捕获。 | open |
| TE-16-F10 | P3 | tests/test_recent_projects.cpp:17-25 | 临时目录/DB 每次运行遗留，无 RAII cleanup。 | open |
| TE-16-F11 | P3 | tests/test_recipe_equivalence.cpp:270-274 | malformed verifier_hooks 用例仅 CHECK_NOTHROW，没有拒绝/接受结果断言。 | open |
| TE-16-F12 | P3 | tests/test_roi_spectrum_tool.cpp:190-192 | 空 ROI 失败只检查 layerName != "roi_empty"，任意其他错误也能通过。 | open |
| TE-16-F13 | P3 | tests/test_results_panel_preview_dnd.cpp:282 | no-write oracle 检查 insideTarget/guarded.tif，实际成功发布路径是 insideTarget/outputs-export-*/guarded.tif。 | open |
| TE-16-F14 | P3 | tests/test_r35_t05_worker_daemon_identity.py:77-80 | proxy 模块级 buffer/lines/sequence 被改写但无 tearDown 恢复；当前同类测试均先 setUp，跨模块影响未确认。 | open |
| TE-16-F15 | P3 | tests/test_runloop_recovery_r4.cpp:203-207 | root 下直接 SKIP，root CI 失去 unwritable-store 回归覆盖。 | open |
| TE-17-F15 | P3 | tests/test_stac_publish.cpp:88-92 | pathInsideDir 用字符串前缀判断包含关系，/root/foo2 会被当作 /root/foo 内路径，containment oracle 可假通过。 | open |
| TE-17-F16 | P3 | tests/test_shortcut_editor.cpp:94 | buttonFor(...)->click() 未检查返回指针；objectName 漂移时测试进程直接空指针崩溃。 | open |

## 3. 本机基线状态（清单测试目标定向运行）

**执行记录**（2026-12-26 09:13:27 → 09:33:24，worktree HEAD `ba988b76e0`，测试源码未改动）：

- 命令形态：`ctest --preset linux-dev --tests-from-file <精确用例名文件> -j1 --timeout 600 --output-on-failure --output-junit <xml>`（源根执行，`QT_QPA_PLATFORM=offscreen` 由 preset 注入）
- 选择方式：按**精确用例名**而非 `-R` 正则——Catch2 用例名含 `#`、`:`、`()》、中文，正则易错且有长度上限（DECISIONS D-007 修订：`--show-only=json-v1` 取「用例→二进制」映射后用 `--tests-from-file`）
- 分批：5 批，每批 ≤ 34 个目标（355 / 446 / 634 / 218 / 312 用例，用时 218 / 272 / 417 / 176 / 108 秒）+ 长超时集 20 用例（注册超时 2400/3600s 的用例按各自预算运行，用时 6 秒；DECISIONS D-013）
- 资源：load1 峰值 14.09、RSS 21–28%（阈值 24 / 70%），未触发 -j1 降档

**结果：1985 用例 = 1969 通过 / 12 失败 / 4 跳过；8 个目标带失败（11 个不同红用例，`platform_tier_test_cli_batch_manifest` 是同二进制同用例的平台层别名）。**

### 3.1 本机失败清单（与清单"问题"是两件事；逐条诊断）

| # | 目标 | 用例 | 初判根因 | 处置 |
|---|---|---|---|---|
| L01 | test_cli_batch_manifest | Manifest parsing rejects contract violations（+ platform_tier_ 别名） | 测试缺陷：产品 `cli_batch_runner.cpp:235-242` 有意先拒空 `tasks`（X-IO-02-F04），用例用 `"tasks": []` 构造，5 个 case 被空数组守卫遮蔽、命不中预期检查 | fixed（给这些 case 合法的非空 task，使被测检查可达） |
| L02 | test_contract_cross_surface_11 | committed contract graph snapshot mirrors the live surface | 测试过时：`data/contracts/contract_graph.snap.json` 于 #2474（12-16）再生成后六个 `cartography:*` 已有 operator 节点，测试（12-07）的"已知缺口"豁免清单未同步 | fixed（数据侧较新且完整，不需 04 再生成；测试收紧为"全部焊接"） |
| L03 | test_io_atomic_failures | main-phase publish failure rolls published sidecars back to the previous good group | **产品缺陷**：`src/geospatial/util/atomic_fs.cpp:835-837` 按 staged sidecar 下标遍历却索引按 target 定长的向量；staged `x.shp` 对无扩展名 target 时向量差 1 → 越界，libstdc++ 硬化下 SIGABRT（gdb 栈：`publishStagedGroup` :837） | fixed（产品修复 ≤40 行 + 回归用例；文件不在其它 track 写范围） |
| L04 | test_io_range_cache | an oversized range-ignoring origin fails with typed errors, never wrong bytes | 测试缺陷：默认预算 64 MiB / 单次 8 MiB，~4 MB fixture 不触预算，"预算中止每次应答"前提不成立 | fixed（用例显式设小预算，不依赖默认值） |
| L05 | test_io_range_cache | mid-range connection reset degrades to the fallback without wrong bytes | 诊断中：gdb dprintf 序列 `FETCH×3 → RESET → FETCH`，未进入 `fallbackRead`；字节正确 | 待定 |
| L06 | test_io_range_cache | disk identityBasis requires a strong ETag (LM alone is refused) | 测试过时：X-EN-06-F10（#21d05d5afe，12-25）有意在磁盘身份基线追加 `\ncc=<credentialContext>`，期望串未同步 | fixed（同步期望并钉住 F10 意图） |
| L07 | test_provider_python | #r18B a live worker that stops accepting writes fails the session closed | 诊断中 | 待定 |
| L08 | test_r15_B_geodata_persistence | B13: kill -9 at random points of group publish never leaves a mixed generation | 诊断中（与 TE-11-F12 同一用例区域） | 待定 |
| L09 | test_r15_B_geodata_persistence | R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback | 诊断中（与 L05 同产品区域） | 待定 |
| L10 | test_r30_t07_gui | R30-T07 G3: matrix shows typed missing metrics and navigable pages | 诊断中 | 待定 |
| L11 | test_recipe_equivalence | Committed artifacts are drift-free vs a fresh compile | 诊断中（疑派生数据漂移 → 04） | 待定 |

### 3.2 跳过（4，均 SKIP_RETURN_CODE=4）

- `test_r25_b_import_preflight`：import preflight flags container subdatasets as a user decision（netCDF fixture 未暴露 SUBDATASETS → 显式 SKIP）
- `test_execution_plane_9`：admission structures stay bounded and correct at 100k logical tasks
- `test_python_agent_gui_delivery`：Approved Python GUI calls deliver the raster…；Pi acceptance drives one bilingual NDVI delivery…（未设 real-model 门控）

### 3.3 逐目标结果（红目标在前）

| 构建目标 | 用例数 | 通过 | 失败 | 跳过 | 秒 | 失败用例 |
|---|---|---|---|---|---|---|
| `test_cli_batch_manifest` | 13 | 11 | 2 | 0 | 4 | test_cli_batch_manifest::Manifest parsing rejects contract violations :: Failed \|\| platform_tier_test_cli_batch_manifest :: Failed **← 红** |
| `test_contract_cross_surface_11` | 4 | 3 | 1 | 0 | 2 | committed contract graph snapshot mirrors the live surface :: Failed **← 红** |
| `test_io_atomic_failures` | 15 | 14 | 1 | 0 | 1 | test_io_atomic_failures::main-phase publish failure rolls published sidecars back to the previous good group :: Subprocess aborted **← 红** |
| `test_io_range_cache` | 39 | 36 | 3 | 0 | 36 | test_io_range_cache::an oversized range-ignoring origin fails with typed errors, never wrong bytes :: Failed \|\| test_io_range_cache::mid-range connection reset degrades to the fallback without wrong bytes :: Failed \|\| test_io_range_cache::disk identityBasis requires a strong ETag (LM alone is refused) :: Failed **← 红** |
| `test_provider_python` | 15 | 14 | 1 | 0 | 21 | "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller" :: Failed **← 红** |
| `test_r15_B_geodata_persistence` | 20 | 18 | 2 | 0 | 1 | test_r15_B_geodata_persistence::B13: kill -9 at random points of group publish never leaves a mixed generation :: Failed \|\| test_r15_B_geodata_persistence::R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback :: Failed **← 红** |
| `test_r30_t07_gui` | 12 | 11 | 1 | 0 | 8 | test_r30_t07_gui::R30-T07 G3: matrix shows typed missing metrics and navigable pages :: Failed **← 红** |
| `test_recipe_equivalence` | 6 | 5 | 1 | 0 | 0 | Committed artifacts are drift-free vs a fresh compile :: Failed **← 红** |
| `(python 注册的 8 个 ctest)` | 8 | 8 | 0 | 0 | 18 |  |
| `test_adversarial_m5` | 4 | 4 | 0 | 0 | 2 |  |
| `test_agent_copilot_ui` | 18 | 18 | 0 | 0 | 13 |  |
| `test_agent_swarm_w4_06` | 11 | 11 | 0 | 0 | 4 |  |
| `test_agent_swarm_w4_11` | 7 | 7 | 0 | 0 | 2 |  |
| `test_agent_swarm_w4_13` | 15 | 15 | 0 | 0 | 4 |  |
| `test_algorithm_engine` | 3 | 3 | 0 | 0 | 1 |  |
| `test_analysis_swarm_w1_07` | 8 | 8 | 0 | 0 | 2 |  |
| `test_app_swarm_p2_georef` | 1 | 1 | 0 | 0 | 0 |  |
| `test_app_swarm_w1_09` | 7 | 7 | 0 | 0 | 3 |  |
| `test_app_swarm_w4_17` | 20 | 20 | 0 | 0 | 1 |  |
| `test_app_swarm_w4_18` | 5 | 5 | 0 | 0 | 2 |  |
| `test_app_swarm_w4_19` | 6 | 6 | 0 | 0 | 2 |  |
| `test_autosave_store` | 6 | 6 | 0 | 0 | 0 |  |
| `test_buildci_swarm_w2b_02` | 5 | 5 | 0 | 0 | 0 |  |
| `test_buildci_swarm_w6b_06` | 5 | 5 | 0 | 0 | 0 |  |
| `test_canvas_teardown_r4` | 5 | 5 | 0 | 0 | 2 |  |
| `test_challenger_m2_1_harness` | 1 | 1 | 0 | 0 | 0 |  |
| `test_change_detection` | 42 | 42 | 0 | 0 | 18 |  |
| `test_chunk_resume_11` | 8 | 8 | 0 | 0 | 3 |  |
| `test_contract_census_11` | 9 | 9 | 0 | 0 | 119 |  |
| `test_contract_fuzz_paths` | 4 | 4 | 0 | 0 | 0 |  |
| `test_contract_fuzz_payload` | 10 | 10 | 0 | 0 | 0 |  |
| `test_conversation_checkpoint_store` | 11 | 11 | 0 | 0 | 3 |  |
| `test_conversation_list` | 1 | 1 | 0 | 0 | 0 |  |
| `test_core_swarm_w2_01` | 11 | 11 | 0 | 0 | 3 |  |
| `test_core_swarm_w2_02` | 10 | 10 | 0 | 0 | 3 |  |
| `test_core_swarm_w2_03` | 8 | 8 | 0 | 0 | 4 |  |
| `test_core_swarm_w2_07` | 2 | 2 | 0 | 0 | 1 |  |
| `test_core_swarm_w2_09` | 2 | 2 | 0 | 0 | 1 |  |
| `test_core_swarm_w5_01` | 45 | 45 | 0 | 0 | 7 |  |
| `test_core_swarm_w5_04` | 42 | 42 | 0 | 0 | 7 |  |
| `test_data_doctor_dialog` | 6 | 6 | 0 | 0 | 5 |  |
| `test_data_formats` | 3 | 3 | 0 | 0 | 1 |  |
| `test_data_scale` | 13 | 13 | 0 | 0 | 87 |  |
| `test_data_swarm_w1_14` | 5 | 5 | 0 | 0 | 2 |  |
| `test_diagnostics_bundle_redaction` | 8 | 8 | 0 | 0 | 2 |  |
| `test_dialog_wave3_pool_marshal` | 2 | 2 | 0 | 0 | 1 |  |
| `test_dual_viewport_sync` | 9 | 9 | 0 | 0 | 3 |  |
| `test_e2e_open_issues` | 44 | 44 | 0 | 0 | 27 |  |
| `test_ensemble_scene` | 9 | 9 | 0 | 0 | 14 |  |
| `test_execution_plane_9` | 18 | 17 | 0 | 1 | 5 |  |
| `test_external_memory_10` | 11 | 11 | 0 | 0 | 3 |  |
| `test_fault_injection` | 9 | 9 | 0 | 0 | 3 |  |
| `test_fusion_quality_report` | 10 | 10 | 0 | 0 | 2 |  |
| `test_geometry` | 8 | 8 | 0 | 0 | 2 |  |
| `test_georef_window_rpc_mode` | 4 | 4 | 0 | 0 | 2 |  |
| `test_geospatial_swarm_w1_19` | 13 | 13 | 0 | 0 | 0 |  |
| `test_geospatial_swarm_w4_32` | 35 | 35 | 0 | 0 | 1 |  |
| `test_gui_swarm_w5_16` | 34 | 34 | 0 | 0 | 7 |  |
| `test_harness9_contracts` | 13 | 13 | 0 | 0 | 4 |  |
| `test_harness_loop_termination` | 3 | 3 | 0 | 0 | 1 |  |
| `test_help_core` | 17 | 17 | 0 | 0 | 1 |  |
| `test_histogram_stretch_widget` | 15 | 15 | 0 | 0 | 11 |  |
| `test_interaction_tools` | 10 | 10 | 0 | 0 | 4 |  |
| `test_io_fabric_catalog` | 11 | 11 | 0 | 0 | 0 |  |
| `test_io_fidelity` | 4 | 4 | 0 | 0 | 0 |  |
| `test_io_metadata_patch` | 6 | 6 | 0 | 0 | 0 |  |
| `test_io_paths` | 16 | 16 | 0 | 0 | 1 |  |
| `test_job_engine` | 35 | 35 | 0 | 0 | 40 |  |
| `test_jsonio` | 6 | 6 | 0 | 0 | 0 |  |
| `test_lab_batch` | 9 | 9 | 0 | 0 | 3 |  |
| `test_lab_chains` | 4 | 4 | 0 | 0 | 2 |  |
| `test_lab_grading` | 23 | 23 | 0 | 0 | 11 |  |
| `test_lab_session_store_r16_c_t05` | 3 | 3 | 0 | 0 | 0 |  |
| `test_lab_source` | 10 | 10 | 0 | 0 | 0 |  |
| `test_layout_tools` | 16 | 16 | 0 | 0 | 9 |  |
| `test_lineage_graph` | 4 | 4 | 0 | 0 | 1 |  |
| `test_longtail_swarm_w4_03` | 2 | 2 | 0 | 0 | 0 |  |
| `test_mapspec` | 248 | 248 | 0 | 0 | 133 |  |
| `test_maptool_layer_guard` | 7 | 7 | 0 | 0 | 4 |  |
| `test_mcp_prompts_schema` | 4 | 4 | 0 | 0 | 1 |  |
| `test_mcp_resources_sessions` | 5 | 5 | 0 | 0 | 1 |  |
| `test_mcp_resources_subscribe` | 6 | 6 | 0 | 0 | 3 |  |
| `test_mcp_server` | 34 | 34 | 0 | 0 | 13 |  |
| `test_mixed_swarm_w1_20` | 8 | 8 | 0 | 0 | 0 |  |
| `test_mixed_swarm_w1_28` | 8 | 8 | 0 | 0 | 3 |  |
| `test_mixed_swarm_w2b_06` | 2 | 2 | 0 | 0 | 1 |  |
| `test_mixed_swarm_w4_01` | 8 | 8 | 0 | 0 | 0 |  |
| `test_mixed_swarm_w4_25` | 17 | 17 | 0 | 0 | 55 |  |
| `test_mixed_swarm_w4_48` | 12 | 12 | 0 | 0 | 0 |  |
| `test_mixed_swarm_w4_52` | 8 | 8 | 0 | 0 | 2 |  |
| `test_model_ensemble` | 16 | 16 | 0 | 0 | 16 |  |
| `test_model_runtime_stress` | 6 | 6 | 0 | 0 | 3 |  |
| `test_native_conversation_runtime` | 12 | 12 | 0 | 0 | 9 |  |
| `test_notification_store` | 13 | 13 | 0 | 0 | 3 |  |
| `test_obia_task_center` | 4 | 4 | 0 | 0 | 1 |  |
| `test_object_hierarchy` | 41 | 41 | 0 | 0 | 9 |  |
| `test_operators_swarm_w4_35` | 11 | 11 | 0 | 0 | 3 |  |
| `test_output_catalog` | 19 | 19 | 0 | 0 | 1 |  |
| `test_paths` | 5 | 5 | 0 | 0 | 1 |  |
| `test_pi_p5_probe_schema` | 1 | 1 | 0 | 0 | 0 |  |
| `test_platform_durable_sidecar` | 13 | 13 | 0 | 0 | 0 |  |
| `test_plugin_host_process` | 37 | 37 | 0 | 0 | 109 |  |
| `test_processing_swarm_w1_31` | 9 | 9 | 0 | 0 | 3 |  |
| `test_processing_swarm_w4_43` | 24 | 24 | 0 | 0 | 0 |  |
| `test_provider_http` | 9 | 9 | 0 | 0 | 12 |  |
| `test_python_agent_gui_delivery` | 2 | 0 | 0 | 2 | 1 |  |
| `test_python_output_discard` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r14_B_runtime_providers` | 5 | 5 | 0 | 0 | 8 |  |
| `test_r14_D_vector_edit_honesty` | 24 | 24 | 0 | 0 | 75 |  |
| `test_r15_B_cli_private_network` | 7 | 7 | 0 | 0 | 9 |  |
| `test_r15_C_provider_degradation` | 4 | 4 | 0 | 0 | 3 |  |
| `test_r22_workbench_ui_contract` | 6 | 6 | 0 | 0 | 0 |  |
| `test_r25_b_import_preflight` | 12 | 11 | 0 | 1 | 1 |  |
| `test_r26_workbench_guided` | 3 | 3 | 0 | 0 | 5 |  |
| `test_r27_t02_resume_lock` | 5 | 5 | 0 | 0 | 1 |  |
| `test_r27_t04_async_bench` | 3 | 3 | 0 | 0 | 12 |  |
| `test_r27_t04_classification_orphan` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r29_t01_science_scenarios` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r29_t02_chains` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r29_t04_completion_ledger_loop` | 3 | 3 | 0 | 0 | 2 |  |
| `test_r29_t04_studio_spec_unification` | 5 | 5 | 0 | 0 | 3 |  |
| `test_r30_t01_science_e2e` | 4 | 4 | 0 | 0 | 1 |  |
| `test_r30_t02_cancel_isolation` | 4 | 4 | 0 | 0 | 5 |  |
| `test_r30_t03_import_selection` | 4 | 4 | 0 | 0 | 1 |  |
| `test_r30_t03_vrt_prepare_control` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r30_t04_wait_boundaries` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r30_t05_journal_read_bound` | 3 | 3 | 0 | 0 | 0 |  |
| `test_r30_t06_history_action_parity` | 8 | 8 | 0 | 0 | 3 |  |
| `test_r31_t01_result_semantics` | 5 | 5 | 0 | 0 | 1 |  |
| `test_r31_t01_workflow_resume` | 1 | 1 | 0 | 0 | 0 |  |
| `test_r32_t02_feather_rows` | 10 | 10 | 0 | 0 | 10 |  |
| `test_r32_t05_ops_sdk` | 8 | 8 | 0 | 0 | 2 |  |
| `test_r33_t01_hillshade_nodata` | 2 | 2 | 0 | 0 | 0 |  |
| `test_r33_t01_median_large` | 2 | 2 | 0 | 0 | 1 |  |
| `test_r33_t01_sentinels` | 3 | 3 | 0 | 0 | 1 |  |
| `test_r33_t02_wire_admission` | 9 | 9 | 0 | 0 | 6 |  |
| `test_r33_t06_preview_identity` | 15 | 15 | 0 | 0 | 6 |  |
| `test_r35_t04_chunk_contracts` | 16 | 16 | 0 | 0 | 5 |  |
| `test_radiometric_transition` | 10 | 10 | 0 | 0 | 2 |  |
| `test_radiometric_vocabulary_contract` | 5 | 5 | 0 | 0 | 1 |  |
| `test_recent_projects` | 7 | 7 | 0 | 0 | 0 |  |
| `test_recipe_operator_contract` | 3 | 3 | 0 | 0 | 1 |  |
| `test_results_panel_preview_dnd` | 5 | 5 | 0 | 0 | 4 |  |
| `test_roi_spectrum_tool` | 4 | 4 | 0 | 0 | 4 |  |
| `test_runloop_recovery_r4` | 9 | 9 | 0 | 0 | 2 |  |
| `test_runtime_observability_dialog` | 6 | 6 | 0 | 0 | 5 |  |
| `test_schema_form_4` | 14 | 14 | 0 | 0 | 4 |  |
| `test_science_context_broker` | 43 | 43 | 0 | 0 | 1 |  |
| `test_scientific_planner_ir` | 8 | 8 | 0 | 0 | 0 |  |
| `test_scripts_swarm_w4_69` | 1 | 1 | 0 | 0 | 0 |  |
| `test_selection_context` | 16 | 16 | 0 | 0 | 6 |  |
| `test_session_window_wiring` | 4 | 4 | 0 | 0 | 7 |  |
| `test_shortcut_editor` | 5 | 5 | 0 | 0 | 1 |  |
| `test_spatial_notifications_tool` | 4 | 4 | 0 | 0 | 1 |  |
| `test_spectral_library_data` | 29 | 29 | 0 | 0 | 5 |  |
| `test_spectral_library_dialog` | 1 | 1 | 0 | 0 | 0 |  |
| `test_stac_cog_validation` | 8 | 8 | 0 | 0 | 6 |  |
| `test_stac_publish` | 8 | 8 | 0 | 0 | 1 |  |
| `test_startup_loaders` | 3 | 3 | 0 | 0 | 1 |  |
| `test_surface_e2e` | 1 | 1 | 0 | 0 | 1 |  |
| `test_temporal_operators_10` | 12 | 12 | 0 | 0 | 3 |  |
| `test_tool_type_fuzz` | 1 | 1 | 0 | 0 | 1 |  |
| `test_vendored_swarm_w6b_05` | 18 | 18 | 0 | 0 | 0 |  |
| `test_verification_failure_11` | 5 | 5 | 0 | 0 | 1 |  |
| `test_workflow_cancel` | 8 | 8 | 0 | 0 | 2 |  |
| `test_workflow_checkpoint_cache` | 46 | 46 | 0 | 0 | 25 |  |
| `test_workflow_run_coordinator` | 14 | 14 | 0 | 0 | 5 |  |

## 4. 断言变更台账（原断言 / 新断言 / 依据）

（修改断言的条目在此登记三栏，保证 oracle 不减弱）
