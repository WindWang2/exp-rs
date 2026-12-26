# CHANGELOG — foundation-fast-suite-green-202612c（轨道变更日志）

说明：按 Write scope（GOAL 第 7 行 Operating envelope）与 D-040，轨道 CHANGELOG 落在此文件，不修改仓库根 `CHANGELOG.md`。

## 产品缺陷修复（均由基线/定向失败定位，配可复现本地验证）

- `src/agentbench/trace.cpp`：`parseTrace` 将 `trace.raw` 填充移到全部校验通过之后（`std::move(root)`），超预算（>100,000 步）等拒绝路径不再深拷贝并立即析构 100k 步 `trace.raw` 副本（修复 `test_agentbench_trace` 步数预算用例约 10% 概率的 SIGSEGV 堆损坏 —— coredump 实证崩在 `trace.raw` 的 `dupPayload`/`releasePayload`，D-059）。
- `src/gui/processing/qgsprocessingalgorithmdialogbase.cpp`（runbook 点名的唯一 `src/gui` 修复）：`moveShortHelpToTab` 中先 `delete mButtonCollapse; mButtonCollapse = nullptr;` 再 `mTabWidget->addTab(...)`，消除 `QSplitter` 销毁 handle 后的 double free；新增离屏回归 `tests/test_gui_wave8_short_help_dialog.cpp`（`master` 源码红：exit 139 SIGSEGV；修复后绿：exit 0，4 断言）。
- `src/experiment/benchmark_runner.cpp`：benchmark 覆盖词表只取真值词表（去掉 prediction 侧 `labelSet`/`labels` 并入）；`metricResultsFromConfusion` 缺失分母传精确 `missingEvaluable`（D-010/D-030）；终跑后追加 `benchmark_no_overlap` 改按样本 ID 重叠判定并删死局部计数 `unmatchedEvaluableTruthRows`（修 truth-only 词表暴露的 D19 连带误判，D-058）。
- （上游已合入同款修复）`#r18B` 写 drain loop 由上游 `59d009e095` 落地（含 `INT_MAX` 截断），rebase 时本 track 重复 hunk 已让位，本分支对 `python_worker_provider.cpp` 零 diff（D-051）。
- `src/agent/agent_copilot_dock_widget.cpp`：`sendPrompt` 的全部拒绝出口在输入框为空时保留被拒 prompt（`keepPromptWithUser`），满足 `#2073`/`#2074`（表 3 第 23/24 条）。
- `src/geospatial/util/atomic_fs.cpp`：写者侧 `writeJournalFile` 改为同目录 `.tmp` 写入 + fsync + `renameReplaceQuiet` 原子替换并在恢复成功时清理 `.tmp` 残留（原直接 `trunc` 覆写可在 `kill -9` 或 ENOSPC 下留下撕裂/半写 journal；原子替换与上游 #2881 的读者侧优雅恢复互补，D-047/D-048/D-051）。sidecar 槽位配对修复已由上游 `sidecarsForPair` 接管，本分支对该段零 diff。
- `src/geospatial/remote/offline_gate.{h,cpp}`、`src/geospatial/remote/http_fetch.cpp`：`resolveForPinning` 的域名私网拒绝按 `blockPrivateNetworks() || callerGuardSupplied` 门控（有 caller `redirectGuard` 或 policy ON 时维持二次解析拒私网防 DNS 重绑定；仅 policy OFF 且无 caller guard 时钉住本次唯一解析的 loopback 供缓存 open 探测使用，D-037 + D-046），修复 R3-10 且保持 `1505-T3` 契约。
- `src/processing/framework/run_record_store.{h,cpp}`：纯内存回退存储增加 `unordered_map`/`multimap` 索引并改用 `std::list` 节点容器，淘汰与去重由 O(N²) 降为 O(log N)/O(1)，修复 `Short-job drain` 二次复杂度悬崖（表 3 第 8 条，D-043）。
- `src/processing/framework/output_export.cpp`：删除遮蔽 `SplitFormatConflict` 的重复 `InvalidDestination` 不可达分支，非原生拆分交付格式正确抛类型化冲突（`test_output_export_ocr_p1_2834`）。
- `src/providers/wms/qgswmsprovider.cpp`：WMTS `TileMatrixSet` 无 tile matrices 时构造期拒绝而不提前置空指针（`#2781`）。
- `src/cli/cli_commands.cpp`：`--bytes` / `--hash-budget` 缺值报错带 `needs a value`（WFC-3，表 3 第 2 条）。
- （产品侧让位上游）`outputs pack|unpack` 接入真 `sicnu_geo_rs_cli` 由已合入 #2878（`6d4eb03c56`）完成，`src/cli/CMakeLists.txt`、`outputs_commands.cpp`、`outputs_crypto_commands.cpp` 对本分支零 diff（D-049）。
- `src/agent/spatial_tools/notifications_tool.cpp`：局部 schema 变量名改回扫描器契约的 `props`（`schema_drift_scan`，表 3 第 25 条）。
- `src/experiment/debugger/first_divergence.cpp`：外层门控与内层可验证条件拆分（Slice C/D 失败定位，基线第 17/18 条）。
- （已让位上游）vault 菜单 `tr()` 源串与 `sicnu_zh_CN.ts` 同步由已合入上游 #2878（`957afa58ec`）完整落地，本 track rebase 后不再携带该文件 diff（D-049）。
- `src/agent/agent_copilot_dock_widget.cpp`（见上）与其余测试侧修复一并支撑基线失败清零。

## 测试与测试夹具修复（`tests/**`）

- `#2865` 六组：`test_platform7_library.cpp` 夹具补 `generation_config`；`test_r31_t01_model_identity.cpp` 身份串拼入 load contract identity；`test_r35_t04_resume_store.cpp` `runDir()` 用 `probe.runKey()`；`tests/fixtures/cn_products/golden/cbers4_mux_inpe.json` CBERS-4 MUX band_roles 对齐 B5–B8；`test_cn_products.cpp` FWHM 断言对齐 W2b-03 注册表（D-020）。`test_dataset_core`、`test_sar_radiometric_state` 在本机基线即绿。
- 测试构建接线：在 `tests/CMakeLists.txt` 给 `test_log_panel`、`test_r22_workbench_log_tagfilter`、`test_mcp_http_bridge` 补显式 `AUTOMOC ON`；在 `test_conversation_fork_export.cpp`、`test_conversation_list.cpp`、`test_scripts_ocr_p1_2796.cpp` 三个测试 `.cpp` 补 `<QJsonValue>` 直接 include；`tests/cli_outputs_crypto.py` 改以 `[cli, 'outputs', *args]` 驱动真 CLI；`tests/CMakeLists.txt` 中 `jsonio_sites` 注册块放在 QML 清扫枚举之前（最终 QML 与 modal 两个清扫块统一移至文件末尾所有注册之后，D-058）；`cli_history_export_fixture_setup`、`cli_history_export`、`cli_outputs_crypto` 及上游 `include_root_policy` 共 4 个分钟级 `TIMEOUT ∈ [300,900]` 直接 `add_test` 按上游 `w6b_55` 门禁标 `LABELS SLOW`（D-055，4 项在基线均非失败，透明披露移出 `-LE SLOW` 选择集并单独复验）；另删除测试侧 `cli_outputs_crypto_shim` 目标并把 `cli_outputs_crypto` Python 契约测试改驱真 `sicnu_geo_rs_cli`（上游 `test_cli_outputs_crypto_dispatch` 保留并存，D-052）；`r23_e_merge_registration_integrity` 注册命令加 `--allow-removed cli_outputs_crypto_shim` 声明有意删除（D-058）。
- 新回归测试：`tests/test_gui_wave8_short_help_dialog.cpp`、`tests/test_atomic_wave8_sidecar_pairing.cpp`（sidecar 配对不变量），均含 `wave8` 可匹配标识。
- 其他测试契约/夹具对齐（`test_adversarial_m3.cpp`、`test_atomic_fs_caller_contract.cpp` 的 D-026 fail-closed 测试改写已因上游 #2881 裁定撤销并恢复原样，见 D-048）：`test_rs_operators.cpp`（infer `SICNU_SOURCE_DIR` 路径、PPI 有方差夹具、NBR 类型化拒绝、kmeans 8 点初值无关夹具与规范划分断言）`test_runtime_pool_recovery_r5.cpp` 与 `test_sar_unwrap_provider.cpp`（#2838 环境继承 opt-in）、`test_device_planner.cpp`（无线程内 Catch2 断言）、`test_r31_t02_core.cpp`（piVersion 1.11.0）、`test_dem_z_offset.cpp`（恢复正确轴差分）、`test_io_remote_range.cpp`（206）、`test_project_context_remote_probe.cpp`（线程化 loopback 服务器，D-036）、`test_r28_t03_production_seams.cpp`（`SlowOperator` 自持 `shared_ptr` 消除 UAF，D-042）、`test_rpc_golden.cpp`（重钉哈希 + 独立 GDAL 几何预言机，D-044）、`tests/surface_diff_snapshot.json`（经官方 `surface_snapshot_regen` 再生成并对 diff 逐行核验）。
### 全部改动测试文件对照清单（与 `git diff --name-only origin/master -- tests` 逐文件对应）

| 文件 | 改动要点与依据 |
| --- | --- |
| `tests/CMakeLists.txt` | 3 处显式 AUTOMOC ON、wave8 两新目标注册（GUI 带 TEST_PREFIX）、`jsonio_sites` 注册块移至 QML 清扫枚举前（满足 w2b_32 结构门禁）、4 个分钟级测试标 LABELS SLOW、删除测试侧 shim 目标改 `cli_outputs_crypto` 驱真 CLI（D-052/D-055） |
| `tests/cli_outputs_crypto.py` | `[cli, 'outputs', *args]` 驱动真 `sicnu_geo_rs_cli`，保留全部退出码/包络/密码不泄露断言（D-052） |
| `tests/data/georef/golden/synthetic_rpc_warp.sha256` | RPC golden SHA 重钉为经 GDAL 同参参考 warp 100% 像素验证的当前值（D-044） |
| `tests/fixtures/cn_products/golden/cbers4_mux_inpe.json` | CBERS-4 MUX `band_roles` 对齐注册表 B5–B8（D-008） |
| `tests/surface_diff_snapshot.json` | 官方 `surface_snapshot_regen` 再生成，审计 diff 仅含上游 #2764/#2771 算子 schema 变化 |
| `tests/test_atomic_wave8_sidecar_pairing.cpp` | 新增 wave8 sidecar 槽位配对与 stem world-file 行为回归（对上游 `sidecarsForPair` 亦验证通过） |
| `tests/test_cn_products.cpp` | GF1-PMS FWHM 对齐 W2b-03 无虚构 FWHM 注册表（D-020） |
| `tests/test_conversation_fork_export.cpp` | 补 `<QJsonValue>` 直接 include（Rule 12） |
| `tests/test_conversation_list.cpp` | 补 `<QJsonValue>` 直接 include（Rule 12） |
| `tests/test_dem_z_offset.cpp` | 恢复 `b27edfcfe8` 前正确的 Δlon=-5e-5、Δlat=0 轴差分期望（RPC00B 项序核对） |
| `tests/test_device_planner.cpp` | worker 线程内 Catch2 宏（非线程安全）改为异常+原子失败标志回主线程断言，准入断言保留 |
| `tests/test_execution_authority_11.cpp` | `schedulerAllowlist()` 按序补 `src/app/main.cpp`（仅退出 `waitForDone(5000)` 排空，非调度构造，D-053） |
| `tests/test_experiment_debugger.cpp` | Slice D 删除坏合并残留的提前 stamp 循环，恢复三段 digest 序列契约（D-032） |
| `tests/test_geospatial_swarm_p2_probe.cpp` | 凭据掩码断言接受产品现行 `***@`（`redactUserinfo`）或旧 `[REDACTED]@`，明文 `s3cret` 不出现断言保留（D-054） |
| `tests/test_geospatial_swarm_w4_33.cpp` | maxProbeBytes 针词对齐 `CURLOPT_NOBODY, 1L` 实现 |
| `tests/test_gui_wave8_short_help_dialog.cpp` | 新增 wave8 `src/gui` short-help 对话框 double-free 红→绿离屏回归（`master` 下 SIGSEGV 139 → 修复后 exit 0） |
| `tests/test_io_remote_range.cpp` | Range 探测接受标准 206 响应（其余 reachability/size/range 断言不变） |
| `tests/test_m3_adversarial_challenge.cpp` | `qssTokenColor` 支持深色 QSS 单行 `·` 分隔 token 头（D-019，精确 token 边界+十六进制合法性校验，对比度阈值不变） |
| `tests/test_mixed_swarm_w4_23.cpp` | temporal 针词对齐 `parseBounded` 实现 |
| `tests/test_mixed_swarm_w4_38.cpp` | W4-38 针词对齐 `#2771` 后算子 schema/公式实现 |
| `tests/test_operators_swarm_p2_misc.cpp` | recode 目标界对齐 W1-23 `[0,65535]` 统一契约，含类型化 `InvalidParameter`、消息与输出不生成断言及阳性控制（D-022） |
| `tests/test_platform7_library.cpp` | 夹具 `sourceDetail` 补 `generation_config` 满足 `validateAnnotation` 四键（gdb 实证非 `requireDraftVersion`） |
| `tests/test_project_context_remote_probe.cpp` | LoopbackWmsServer 移至专属带事件循环 QThread，匹配 #2846 阻塞请求模型（D-036） |
| `tests/test_r28_t03_production_seams.cpp` | `SlowOperator` 自持 `shared_ptr<atomic<int>>`，消除 poll 先返回后 worker 写已释放计数器 UAF（gdb watchpoint 实证，D-042） |
| `tests/test_r31_t01_model_identity.cpp` | `loadIdentityA` 拼入 `loadContractIdentity` 段对齐产品卸载身份（D-011） |
| `tests/test_r31_t02_core.cpp` | `piVersion` 对齐产品 `kPinnedPiVersion` = 1.11.0（`conversation_checkpoint_store.cpp:52`） |
| `tests/test_r35_t04_resume_store.cpp` | `runDir()` 用 `ResumableTileRun(...).runKey()` 真实目录（#1766） |
| `tests/test_rpc_golden.cpp` | SHA 改 `.toStdString()` 可读输出、重钉哈希并加入独立 GDAL C API GenImgProj MEM 参考 warp `maxDiff==0` 与 CRS/分辨率/非空栅格断言（D-044） |
| `tests/test_rs_operators.cpp` | infer `SICNU_SOURCE_DIR` 路径、PPI 有方差夹具+范围断言、NBR `InvalidParameter(SWIR2)` 类型拒绝、kmeans 8 点夹具+canonical 精确分区且 `expectRaw != expectZs`（D-023） |
| `tests/test_runtime_pool_recovery_r5.cpp` | `FixtureEnv` RAII 设/还原 `SICNU_WORKER_INHERIT_ENV=1`（#2838 opt-in 假 worker 夹具穿透白名单） |
| `tests/test_sar_unwrap_provider.cpp` | `makeRequest` 设 `request.inheritEnvironment = true`（#2838 opt-in） |
| `tests/test_scripts_ocr_p1_2796.cpp` | 补 `<QJsonValue>` 直接 include（Rule 12） |

- 未新增任何跳过；以「历史失败」为条件的跳过数为 0。
