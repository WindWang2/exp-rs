# CHANGELOG — foundation-fast-suite-green-202612c（轨道变更日志）

说明：按 Write scope（GOAL 第 7 行 Operating envelope）与 D-040，轨道 CHANGELOG 落在此文件，不修改仓库根 `CHANGELOG.md`。

## 产品缺陷修复（均由基线/定向失败定位，配可复现本地验证）

- `src/gui/processing/qgsprocessingalgorithmdialogbase.cpp`（runbook 点名的唯一 `src/gui` 修复）：`moveShortHelpToTab` 中先 `delete mButtonCollapse; mButtonCollapse = nullptr;` 再 `mTabWidget->addTab(...)`，消除 `QSplitter` 销毁 handle 后的 double free；新增离屏回归 `tests/test_gui_wave8_short_help_dialog.cpp`（`master` 源码红：exit 139 SIGSEGV；修复后绿：exit 0，4 断言）。
- `src/experiment/benchmark_runner.cpp`：benchmark 覆盖词表只取真值词表（去掉 prediction 侧 `labelSet`/`labels` 并入）；`metricResultsFromConfusion` 未匹配行计入 `missingEvaluable`（语义裁决见 D-010 / `PR_BODY.md` 语义裁决表）。
- `src/operators/runtime/python_worker_provider.cpp`：写等待由单次 `waitForBytesWritten` 改为 `bytesToWrite() > 0` drain loop（带 `QElapsedTimer` 预算），杜绝半写后向假死 worker 读到陈旧应答（`#r18B`，表 3 第 22 条）。
- `src/agent/agent_copilot_dock_widget.cpp`：`sendPrompt` 的全部拒绝出口在输入框为空时保留被拒 prompt（`keepPromptWithUser`），满足 `#2073`/`#2074`（表 3 第 23/24 条）。
- `src/geospatial/util/atomic_fs.cpp`：sidecar 槽位枚举统一为 `sidecarSlots()`（发布与回滚共用同一槽位表），修复 `publishStagedGroup` 阶段/目标 sidecar 错位配对与越界写（`test_io_atomic_failures` OOB 崩溃，GOAL 前序第 1 条）。
- `src/geospatial/util/atomic_fs.cpp`（续）：`writeJournalFile` 改为同目录 `.tmp` 写入 + fsync + `renameReplaceQuiet` 原子替换（原直接 `trunc` 覆写在 `kill -9` 下会留下撕裂 JSON，撞上 X-DATA-01-F15 腐坏 fail-closed 后永久卡死恢复 —— B13 偶发失败根因，D-047）。
- `src/geospatial/remote/offline_gate.{h,cpp}`、`src/geospatial/remote/http_fetch.cpp`：`resolveForPinning` 的域名私网拒绝按 `blockPrivateNetworks() || callerGuardSupplied` 门控（有 caller `redirectGuard` 或 policy ON 时维持二次解析拒私网防 DNS 重绑定；仅 policy OFF 且无 caller guard 时钉住本次唯一解析的 loopback 供缓存 open 探测使用，D-037 + D-046），修复 R3-10 且保持 `1505-T3` 契约。
- `src/processing/framework/run_record_store.{h,cpp}`：纯内存回退存储增加 `unordered_map`/`multimap` 索引并改用 `std::list` 节点容器，淘汰与去重由 O(N²) 降为 O(log N)/O(1)，修复 `Short-job drain` 二次复杂度悬崖（表 3 第 8 条，D-043）。
- `src/processing/framework/output_export.cpp`：删除遮蔽 `SplitFormatConflict` 的重复 `InvalidDestination` 不可达分支，非原生拆分交付格式正确抛类型化冲突（`test_output_export_ocr_p1_2834`）。
- `src/providers/wms/qgswmsprovider.cpp`：WMTS `TileMatrixSet` 无 tile matrices 时构造期拒绝而不提前置空指针（`#2781`）。
- `src/cli/cli_commands.cpp`：`--bytes` / `--hash-budget` 缺值报错带 `needs a value`（WFC-3，表 3 第 2 条）。
- （已让位上游）`outputs pack|unpack` 接入真 `sicnu_geo_rs_cli` 由已合入 #2878（`6d4eb03c56`）完成，本 track rebase 后不再携带这些文件的重复路由/shim diff（D-049）。
- `src/agent/spatial_tools/notifications_tool.cpp`：局部 schema 变量名改回扫描器契约的 `props`（`schema_drift_scan`，表 3 第 25 条）。
- `src/experiment/debugger/first_divergence.cpp`：外层门控与内层可验证条件拆分（Slice C/D 失败定位，基线第 17/18 条）。
- （已让位上游）vault 菜单 `tr()` 源串与 `sicnu_zh_CN.ts` 同步由已合入上游 #2878（`957afa58ec`）完整落地，本 track rebase 后不再携带该文件 diff（D-049）。
- `src/agent/agent_copilot_dock_widget.cpp`（见上）与其余测试侧修复一并支撑基线失败清零。

## 测试与测试夹具修复（`tests/**`）

- `#2865` 六组：`test_platform7_library.cpp` 夹具补 `generation_config`；`test_r31_t01_model_identity.cpp` 身份串拼入 load contract identity；`test_r35_t04_resume_store.cpp` `runDir()` 用 `probe.runKey()`；`tests/fixtures/cn_products/golden/cbers4_mux_inpe.json` CBERS-4 MUX band_roles 对齐 B5–B8；`test_cn_products.cpp` FWHM 断言对齐 W2b-03 注册表（D-020）。`test_dataset_core`、`test_sar_radiometric_state` 在本机基线即绿。
- 测试构建接线（`tests/CMakeLists.txt`）：补显式 `AUTOMOC ON`（`test_log_panel`、`test_r22_workbench_log_tagfilter`、`test_mcp_http_bridge`），补 `<QJsonValue>` 直接 include；`jsonio_sites` 注册块移到 QML 清扫枚举之前；`cli_history_export*` 与 `cli_outputs_crypto` 标 `LABELS SLOW`；`cli_outputs_crypto` 驱动真 CLI。
- 新回归测试：`tests/test_gui_wave8_short_help_dialog.cpp`、`tests/test_atomic_wave8_sidecar_pairing.cpp`（sidecar 配对不变量），均含 `wave8` 可匹配标识。
- 其他测试契约/夹具对齐（`test_adversarial_m3.cpp`、`test_atomic_fs_caller_contract.cpp` 的 D-026 fail-closed 测试改写已因上游 #2881 裁定撤销并恢复原样，见 D-048）：`test_rs_operators.cpp`（infer `SICNU_SOURCE_DIR` 路径、PPI 有方差夹具、NBR 类型化拒绝、kmeans 8 点初值无关夹具与规范划分断言）、`test_adversarial_m3.cpp` 与 `test_atomic_fs_caller_contract.cpp`（腐坏 journal fail-closed 语义）、`test_r15_B_geodata_persistence.cpp` B13（stem world-file `.tfw`）、`test_runtime_pool_recovery_r5.cpp` 与 `test_sar_unwrap_provider.cpp`（#2838 环境继承 opt-in）、`test_device_planner.cpp`（无线程内 Catch2 断言）、`test_r31_t02_core.cpp`（piVersion 1.11.0）、`test_dem_z_offset.cpp`（恢复正确轴差分）、`test_io_remote_range.cpp`（206）、`test_project_context_remote_probe.cpp`（线程化 loopback 服务器，D-036）、`test_io_range_cache.cpp`（`cc=` 身份、单次尝试重试、压预算深窗口回退契约，D-041）、`test_r28_t03_production_seams.cpp`（`SlowOperator` 自持 `shared_ptr` 消除 UAF，D-042）、`test_rpc_golden.cpp`（重钉哈希 + 独立 GDAL 几何预言机，D-044）、`tests/surface_diff_snapshot.json`（经官方 `surface_snapshot_regen` 再生成并对 diff 逐行核验）。
- 未新增任何跳过；以「历史失败」为条件的跳过数为 0。
