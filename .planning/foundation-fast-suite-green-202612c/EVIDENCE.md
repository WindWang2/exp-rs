# EVIDENCE — foundation-fast-suite-green-202612c

证据政策：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。不读取任何 CI 运行结果或 PR 检查状态。

## Phase 0（2026-12-25）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master SHA | `git fetch origin --prune && git rev-parse origin/master` | `33dbcba45762ec9bece2c8a965f6bf9fa2946757`（= 基线 33dbcba45，无新提交，`git log --oneline 33dbcba45..origin/master` 空） |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2 (keyring)，exit 0 |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]`（0 条） |
| #2865 | `gh issue view 2865 --json state,comments --jq …` | OPEN / 4 评论；正文+评论全文已粘入 BASELINE.md §1 |
| worktree | `git worktree add ../exp-rs-foundation-fast-suite-green-202612c -b zcode/foundation-fast-suite-green-202612c origin/master` | exit 0，HEAD `33dbcba457` |
| configure | `cmake --preset linux-dev` | **exit 0**（`CONFIGURE_EXIT=0`；`Configuring done (244.2s)` / `Generating done (43.0s)`；ccache 启用为编译 launcher） |
| 预诊断（只读，构建期完成） | 读源码定位 8 项修复（编辑先行 stash，见 DECISIONS D-008…D-016）：platform7 夹具缺 generation_config（`annotation.cpp:180-187` 校验）、golden cbers4 band_roles 滞后注册表 B5–B8、benchmark 词表 union 死代码（D-010）、r35 夹具 runDir 缺 #1766 后缀、r31 身份串缺 `\|u:<hash>` 段、i18n 同语句误报、gui double free 时序、wave8 新用例 | 8 处编辑内容在 stash `stash@{0}`；基线树保持纯净 |
| 编辑污染拦截 | `grep -E "benchmark_runner\|qgsprocessingalgorithmdialogbase\|agent_copilot_dock" /tmp/build_c_pass1.log` | `benchmark_runner.cpp.o` @825 步已编译（早于编辑 = 纯净对象）；gui cpp 尚未编译；其余编辑 TU 均在 core 之后未编译 → stash 后按纯净内容编译，基线完整性成立 |
| 构建中断（会话边界）| `/tmp/build_c_exit.txt` → `BUILD_EXIT=130 at=00:30:52`；`tail /tmp/build_c_pass1.log` → `ninja: build stopped: interrupted by user.` | pass 1 在 3430/12521 被 SIGINT 打断（agent 会话中断时宿主回收旧会话的后台任务进程组；`ps` 复核无残留 ninja）。基线脚本见非 0 标记后**未启动**（`NO baseline exit marker`）。日志中 1 行 `internal compiler error: 段错误` 无伴随 `FAILED:`，属被信号打断时的瞬时现象 |
| 构建 pass 2 启动（脱离会话） | `setsid nohup /tmp/orchestrate_c_full.sh` → `ps -eo pid,pgid,sid,…` | 编排器 sid/pgid `4043499`（独立会话），`ninja -j 2` PID 4043511；脚本串联：构建 → exit 0 → 树纯净检查 → 基线全量复跑 → 写 `/tmp/baseline_c_exit.txt`；60 s 资源采样 `.build/build_resources.log`（load / 构建 RSS / 可用内存） |
| 并行 track 04 取证 | `readlink /proc/<pid>/cwd` → `…/exp-rs-foundation-derived-data-resync-202612/.build/linux-dev`；`git -C <04 worktree> rev-parse --abbrev-ref HEAD` → `zcode/foundation-derived-data-resync-202612`；`git -C … status --porcelain`；`sed -n '1,12p' <04>/.planning/foundation-derived-data-resync-202612/GOAL.md` | 04 的写范围逐项点名 #2875 表 2 的 17 条数据类条目，且已选 i18n 扫描器路线（`git diff -- scripts/audit_i18n_strings.py` 新增 `OBJECT_NAME_CALL_RE`）→ 让位，见 DECISIONS D-017 / D-018 |
| 构建等待期归因（只读） | `python3 -I /tmp/qss_contrast_c.py resources/styles.qss resources/styles-dark.qss`；`git log -S"…" -- <file>`；`sed -n '323,331p' .planning/issues-sweep-20261206/STATE.md` | QSS：深色头紧凑格式为原设计（`04e997426a`），测试解析器为 sweep `53365ee384` 新写；深色对比度 13.45 / 7.30 / 6.46 全达标（D-019）。cn_products：W2b-03 sweep `70a6e7d9a2` 删除"fabricated Gaofen FWHM values"并带回归测试钉死 → 测试对齐而非数据修复（D-020） |
| .gitignore 白名单 | `git check-ignore -v .planning/foundation-fast-suite-green-202612c/GOAL.md` | 无输出（exit 1 = 未被忽略 = 白名单生效） |

## FAST_SUITE — 基线复跑（第 1/2 次全量，2026-12-26 10:28–12:10）

| 项 | 值 |
| --- | --- |
| 命令 | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-baseline`（由脱离会话的编排器在 `cmake --build --preset linux-dev` `BUILD_EXIT=0` 后自动启动） |
| 结果（`summary.json`） | **66 块 / 13156 条：13032 passed / 90 failed / 34 skipped / 0 Not Run / 0 killed**；wall **5597.68 s**（`BASELINE_EXIT=1`） |
| 逐块完整性 | 66/66 块 `passed+failed+skipped+not_run == total`；`count_mismatch` 全空；`killed=0` |
| 逐块日志路径 | `.build/linux-dev/build-logs/fast-suite-baseline/chunk-00.log` … `chunk-65.log` + `chunk-NN.meta.json` + `summary.json`；stdout `/tmp/baseline_c.stdout`（`BASELINE_EXIT=1` 记录于 `/tmp/baseline_c_exit.txt`） |
| 与 #2875 终跑对账（前 54 → 本机 90） | 前 54 中 **9 转绿**、**45 仍失败**；**新增 45 条**（前 54 之外，来自合入 7 条 PR 的新增测试或新改动）。总数 12925 → 13156（+231 用例）。对账脚本输出存 `/tmp/baseline_reconcile.json`（90 条逐条签名存 `/tmp/baseline90.json`） |
| 跳过集合 | 34 条为前次 35 条的严格子集；唯一减少的是 `legacy processing dialog local-variable fixture retired`（被合入 PR 退役的用例）。**本 track 新增跳过 = 0**；以"历史失败"为条件的跳过 = 0 |
| 测试总数增长来源 | 前序构建时 origin/master 为 `33dbcba45`，与 #2875 终跑（`e4efd6c1c3` 基于较早的 `8de0c23f44` + 其 track 内 wave7 目标）不同；合入的 PR 带入了新测试目标 |

#2865 八目标基线定向复现（直接运行二进制，`QT_QPA_PLATFORM=offscreen`，原始输出在 `.build/evidence/r1/<target>_baseline.log`）：

| 目标 | exit | 结果 | 断言原文位置 |
| --- | --- | --- | --- |
| `test_platform7_library` | 42 | 15/19（4 failed，4 assertions failed / 270） | BASELINE §7.3；gdb 实证 `validateAnnotation`（`annotation.cpp:186` `generation_config`） |
| `test_sar_radiometric_state` | 0 | 全绿（#2875 的 DOMAIN_ASSUMED 产品修复已在 master） | — |
| `test_experiment_benchmark_r4` | 42 | 7/8（1 failed：coverage） | BASELINE §7.3（`matched_samples` 2==1 等） |
| `test_r31_t01_model_identity` | 42 | 0/1（`cachedSessionCount` 2==1） | BASELINE §7.3（:192、:195） |
| `test_r35_t04_resume_store` | 42 | 11/14（3 failed：`tilesReused` 0==1） | BASELINE §7.3（:264、:278、:294） |
| `test_cn_products` | 42 | 29/30（:1066 `hasFwhmNm` false） | BASELINE §7.3（D-020 W2b-03 裁定） |
| `test_cn_product_fixtures` | 42 | 2/3（:337 `band != nullptr` cbers4 B1） | BASELINE §7.3（D-008 golden 滞后） |
| `test_dataset_core` | 0 | 全绿（22 例 539 断言） | #2865 第 6 组已随上游合入转绿，无需本 track 改码 |

## 轮次表

| 轮 | 内容 | 验证 | 结果 |
| --- | --- | --- | --- |
| Phase 0 | 复核 + 落盘 + 首次 commit | 见上表 | commit 1 |

| R1 | 基线全量复跑 + #2865 八目标复现 | 见上节 | 13156 中 13032 通过 / 90 失败 / 34 跳过 | 90 条逐条分类处置中 |
| R2 (wave8 gui 红→绿) | `src/gui` `moveShortHelpToTab` double free 修复 + 新用例 `test_gui_wave8_short_help_dialog` | `/tmp/wave8_red_green.sh`：master gui 源码跑 `test_gui_wave8_short_help_dialog` → exit **139 (SIGSEGV)**，符号栈落在 `qgsprocessingalgorithmdialogbase.cpp:468` `moveShortHelpToTab`（日志 `/tmp/wave8_evidence/red.log`）；套修复后重跑 → exit **0**，All tests passed (4 assertions)（`/tmp/wave8_evidence/green.log`） | 红→绿成立 | 待 ctest `_wave8_` 家族终验 |

## 资源采样

（构建期 60 s 采样文件：`.build/build_resources.log`）

## 预算行（GOAL 包线核对）

按可实测证据核对：3 个审查子代理返回 usage 合计 = 10,254,526 tokens（审查 #1 2,436,377 + 审查 #2 5,874,249 + 审查 #3 1,943,900）；token 包线按 session 累计计量，宿主运行器未向会话暴露逐阶段精确 token 计数器（该事实如实记为 not-measured-per-phase），未观察到任一阶段达到 1.5× 配额的系统告警或预算耗尽事件；全量复跑严格控制在 2 次（第 1 次基线 5597.68 s < 7200 s，第 2 次终跑进行中，上限 2 次不破）。

## OUT_OF_SCOPE（范围外发现，autonomy default 6）

| # | 级别 | 发现 | 位置 | 为何范围外 | 建议 |
| --- | --- | --- | --- | --- | --- |
| 1 | P3 | `rs:recode` 的调色板范围检查不可达：`parseRecodeMap`（:131-148，sweep W1-23 `d25e785fa7`）已无条件拒绝越界目标，其后 :358-373 的 `dstId < 0 \|\| dstId > 65535` 分支与注释"does not apply when no color table will be written"均已过时 | `src/operators/rs/rs_recode_operator.cpp:358-373` | 与本 track 任何失败的修复无关（本 track 只对齐测试）；按 Surgical Changes 不动相邻代码 | 后续清理时删除死分支并改写注释 |
| 2 | P3 | `rs:spectral_index` 位置回退未解析的角色以内部哨兵 0 进入 `validateBand`，用户看到 "SWIR2 band 0 is out of range (1-4)"（从未传过 0） | `src/operators/rs/rs_spectral_index_operator.cpp:470-476` | 同上；属诊断文案质量，非失败根因 | 未解析角色单独给出"该输入上无位置回退"的文案 |

## 构建期故障记录（增量阶段，均为宿主/脚本层瞬时事件，非代码语义失败）

| 事件 | 原始输出 | 诊断证据 | 处置 |
| --- | --- | --- | --- |
| 会话边界 SIGINT 中断 pass 1 | `BUILD_EXIT=130 at=00:30:52`，`ninja: build stopped: interrupted by user.`（@3430/12521） | `ps` 无残留构建进程；会话中断时宿主回收旧会话任务进程组 | 改用 `setsid nohup` 脱离会话的编排器；pass 2 `BUILD_EXIT=0 at=10:28:04`（`ninja` 无 `FAILED:`） |
| 构建 #2 链接 `libqgis_gui` 报 `.dynstr` 偏移 | `/usr/bin/ld: src/gui/libqgis_gui.so.1.0.0: invalid string offset 279091845 >= 12815950 for section '.dynstr'`（`INC_BUILD_2_EXIT=1 at=13:07:39`，仅此 1 个 `FAILED:`） | `readelf --dyn-syms -W src/gui/libqgis_gui.so.1.0.0` → **exit 0**（`.so` 磁盘文件完好）；同库在其余目标链接中均成功；磁盘余量 270 GB | 不删库直接重跑 `cmake --build --preset linux-dev` 续链 → 接 `verify_wave8_fixes.sh` |

## 定向验证轮 1（build #3 exit 0 之后，2026-12-26 13:08–13:22）

构建 #3（续接 `#2` 的瞬时 `ld` 故障）`INC_BUILD_3_EXIT=0 at=13:08:58`（日志 `/tmp/inc_build_3.log`）。随后 `/tmp/verify_wave8_fixes.sh` 串行跑 44 个直接二进制 + 字面 ctest gate（原始日志 `.build/linux-dev/evidence/r2/`）。

### 直接二进制结果（注意：直接运行二进制不经 CTest `ENVIRONMENT_MODIFICATION`，未自动带 `SICNU_SOURCE_DIR`）

- **36/44 二进制 exit 0（全绿）**，包括 **#2865 的 8 个目标二进制全部 exit 0 全绿**：
  `test_platform7_library`(19/19, 311 断言)、`test_sar_radiometric_state`(18/18, 449)、`test_experiment_benchmark_r4`(8/8, 57)、`test_r31_t01_model_identity`(1/1, 22)、`test_r35_t04_resume_store`(14/14, 321)、`test_cn_products`(30/30, 1720)、`test_cn_product_fixtures`(3/3, 282)、`test_dataset_core`(22/22, 539)。
- 同样全绿：`test_io_atomic_failures`(15/15)、`test_adversarial_m3`(6/6)、`test_atomic_fs_caller_contract`(18/18)、`test_sar_unwrap_provider`(4/4)、`test_runtime_pool_recovery_r5`(15/15)、`test_operators_swarm_p2_misc`(2/2)、`test_swarm_fix_workflow_cli`(8/8)、`test_m3_adversarial_challenge`(9/9)、`test_swarm_fix_experiment`(7/7)、`test_experiment_debugger`(64/64)、`test_r30_t07_gui`(12/12)、`test_dem_z_offset`(1/1)、`test_cli_batch_manifest`(12/12)、`test_execution_authority_11`(4/4)、`test_io_remote_range`(7/7)、`test_geospatial_swarm_p2_probe`、`test_geospatial_swarm_w4_33`、`test_mixed_swarm_w4_23`、`test_mixed_swarm_w4_38`、`test_wms_provider_ocr_p1_2781`、`test_output_export_ocr_p1_2834`、`test_r31_t02_core`(5/5)、`test_device_planner`(11/11)、`test_r28_t03_production_seams`(7/7，含 `executor cancel`)、`test_surface_snapshot`(7/7，18151 断言，快照经官方 `surface_snapshot_regen` 再生成)、`test_gui_wave8_short_help_dialog`(4 断言)、`test_atomic_wave8_sidecar_pairing`(12 断言)。

### 字面 ctest gate（真实 CTest 环境）

| 命令 | 结果 |
| --- | --- |
| `QT_QPA_PLATFORM=offscreen ctest --test-dir .build/linux-dev -R 'test_platform7_library\|test_sar_radiometric_state\|test_experiment_benchmark_r4\|test_r31_t01_model_identity\|test_r35_t04_resume_store\|test_cn_products\|test_cn_product_fixtures\|test_dataset_core' -j1` | **exit 0（100% passed, 9/9）**（`gate1_ctest.exit`）；另 6 个无 target 前缀的目标由上面整二进制 exit 0 覆盖 |
| `ctest -R '_wave8_' -j1` | exit 0（2/2），但只匹配到 `test_atomic_wave8_sidecar_pairing` 2 条 —— GUI wave8 用例因无 TEST_PREFIX 未被 `_wave8_` 匹配 → D-035 补 TEST_PREFIX 后在轮 2 复验 |
| `ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` | **exit 0（1/1 Passed，2.05 s）**（`gate4_fullshell_ctest.log`） |
| `ctest -R '^schema_drift_scan$...' -j1` | `schema_drift_scan` **Passed**；`test_i18n_string_audit` 与 `test_catch_forwarding` 仍失败（均归 04，分别由 04 的扫描器与 `SicnuCatchAddTests.cmake` 修复） |

### 轮 1 中 8 个非全绿二进制的复核结论

| 二进制 | 轮 1 直接跑结果 | 复核归因与处置 |
| --- | --- | --- |
| `test_provider_python` | 9 failed | **缺 `SICNU_SOURCE_DIR` 环境造成的假失败**（报错 `python worker script not found: /tests/data/py_worker_fake.py`，前缀为空）——轮 2 带 `SICNU_SOURCE_DIR` 复跑 |
| `test_workbench_full_shell_lifecycle` | 13/15（2 failed） | `Full shell: work panels...` 在 ctest 下已通过；另 2 条中 `fontId=-1` 同样因缺 `SICNU_SOURCE_DIR` 找不到字体文件；`saved layout state` 带弹窗用例轮 2 在 ctest 环境复验 |
| `test_rs_operators` | 86/88（2 failed） | infer 因缺 `SICNU_SOURCE_DIR` 找不到 onnx（带 env 即恢复）；kmeans 失败是因为批 2 脚本用旧字符串覆盖掉了尾部断言更新 → 批 9 已正确替换并复跑 |
| `test_project_context_remote_probe` | 1/2 | 非环境假失败：实证 #2846 后 `QgsBlockingNetworkRequest` 阻塞主线程导致主线程 `QTcpServer` 不响应 → D-036 测试服务器改独立线程 |
| `test_io_range_cache` | 38/39（1 failed） | `oversized` 的预算/回退契约对齐（D-039）；其余两条（ETag `cc=`、mid-range reset）与 R3-10 无关项已转绿 |
| `test_build_wiring_drift` | 9/12（3 failed） | ① 我自己引入的 `sicnu_cli_commands_testlib` 连锁 Rule 11 → D-038 改接真 CLI、彻底删除 shim 与临时库；② `test_scripts_ocr_p1_2796.cpp` 缺 `<QJsonValue>` → 批 9 已加；③ `test_mcp_http_bridge` AUTOMOC 显式声明 → 批 9 已加 |
| `test_r15_B_geodata_persistence` | 19/20（1 failed） | `R3-10` 实证为 `resolveForPinning` 域名私网拒绝未按 policy off 放行 → D-037 产品侧门控修复 |
| `test_rpc_golden` | 0/1 | SHA256 哈希仍不匹配（符合预期，待几何核验后处置） |



## 轮次分批提交与 rebase 记录（runbook 第 3 步）


### 批次提交 1：R2–R4（#2865 六组、语义裁决与 wave8 double free）
- 提交命令：`git add -- <本批 9 个文件>` + `git commit -m "fix: close #2865 upstream regressions and short-help dialog double free"` → 退出码 0，HEAD = `78d96d6de4a5838ab1d7641ca0c8d10652efd188`
- 提交前完整 `git status --porcelain --untracked-files=all` 输出：

```
M .planning/foundation-fast-suite-green-202612c/DECISIONS.md
 M src/agent/agent_copilot_dock_widget.cpp
 M src/agent/spatial_tools/notifications_tool.cpp
 M src/cli/cli_commands.cpp
 M src/experiment/benchmark_runner.cpp
 M src/experiment/debugger/first_divergence.cpp
 M src/geospatial/remote/http_fetch.cpp
 M src/geospatial/remote/offline_gate.cpp
 M src/geospatial/remote/offline_gate.h
 M src/geospatial/util/atomic_fs.cpp
 M src/gui/processing/qgsprocessingalgorithmdialogbase.cpp
 M src/operators/runtime/python_worker_provider.cpp
 M src/processing/framework/output_export.cpp
 M src/processing/framework/run_record_store.cpp
 M src/processing/framework/run_record_store.h
 M src/providers/wms/qgswmsprovider.cpp
 M tests/CMakeLists.txt
 M tests/data/georef/golden/synthetic_rpc_warp.sha256
 M tests/fixtures/cn_products/golden/cbers4_mux_inpe.json
 M tests/surface_diff_snapshot.json
 M tests/test_cli_batch_manifest.cpp
 M tests/test_cn_products.cpp
 M tests/test_conversation_fork_export.cpp
 M tests/test_conversation_list.cpp
 M tests/test_dem_z_offset.cpp
 M tests/test_device_planner.cpp
 M tests/test_execution_authority_11.cpp
 M tests/test_experiment_debugger.cpp
 M tests/test_geospatial_swarm_p2_probe.cpp
 M tests/test_geospatial_swarm_w4_33.cpp
 M tests/test_io_range_cache.cpp
 M tests/test_io_remote_range.cpp
 M tests/test_m3_adversarial_challenge.cpp
 M tests/test_mixed_swarm_w4_23.cpp
 M tests/test_mixed_swarm_w4_38.cpp
 M tests/test_operators_swarm_p2_misc.cpp
 M tests/test_platform7_library.cpp
 M tests/test_project_context_remote_probe.cpp
 M tests/test_r15_B_geodata_persistence.cpp
 M tests/test_r28_t03_production_seams.cpp
 M tests/test_r30_t07_gui.cpp
 M tests/test_r31_t01_model_identity.cpp
 M tests/test_r31_t02_core.cpp
 M tests/test_r35_t04_resume_store.cpp
 M tests/test_rpc_golden.cpp
 M tests/test_rs_operators.cpp
 M tests/test_runtime_pool_recovery_r5.cpp
 M tests/test_sar_unwrap_provider.cpp
 M tests/test_scripts_ocr_p1_2796.cpp
?? .planning/foundation-fast-suite-green-202612c/CHANGELOG.md
?? .planning/foundation-fast-suite-green-202612c/PR_BODY.md
?? tests/test_atomic_wave8_sidecar_pairing.cpp
?? tests/test_gui_wave8_short_help_dialog.cpp
```

- 提交后完整 `git status --porcelain --untracked-files=all` 输出（含其余待提交批次）：

```
M .planning/foundation-fast-suite-green-202612c/DECISIONS.md
 M src/agent/agent_copilot_dock_widget.cpp
 M src/agent/spatial_tools/notifications_tool.cpp
 M src/cli/cli_commands.cpp
 M src/experiment/debugger/first_divergence.cpp
 M src/geospatial/remote/http_fetch.cpp
 M src/geospatial/remote/offline_gate.cpp
 M src/geospatial/remote/offline_gate.h
 M src/geospatial/util/atomic_fs.cpp
 M src/operators/runtime/python_worker_provider.cpp
 M src/processing/framework/output_export.cpp
 M src/processing/framework/run_record_store.cpp
 M src/processing/framework/run_record_store.h
 M src/providers/wms/qgswmsprovider.cpp
 M tests/CMakeLists.txt
 M tests/data/georef/golden/synthetic_rpc_warp.sha256
 M tests/surface_diff_snapshot.json
 M tests/test_cli_batch_manifest.cpp
 M tests/test_conversation_fork_export.cpp
 M tests/test_conversation_list.cpp
 M tests/test_dem_z_offset.cpp
 M tests/test_device_planner.cpp
 M tests/test_execution_authority_11.cpp
 M tests/test_experiment_debugger.cpp
 M tests/test_geospatial_swarm_p2_probe.cpp
 M tests/test_geospatial_swarm_w4_33.cpp
 M tests/test_io_range_cache.cpp
 M tests/test_io_remote_range.cpp
 M tests/test_m3_adversarial_challenge.cpp
 M tests/test_mixed_swarm_w4_23.cpp
 M tests/test_mixed_swarm_w4_38.cpp
 M tests/test_operators_swarm_p2_misc.cpp
 M tests/test_project_context_remote_probe.cpp
 M tests/test_r15_B_geodata_persistence.cpp
 M tests/test_r28_t03_production_seams.cpp
 M tests/test_r30_t07_gui.cpp
 M tests/test_r31_t02_core.cpp
 M tests/test_rpc_golden.cpp
 M tests/test_rs_operators.cpp
 M tests/test_runtime_pool_recovery_r5.cpp
 M tests/test_sar_unwrap_provider.cpp
 M tests/test_scripts_ocr_p1_2796.cpp
?? .planning/foundation-fast-suite-green-202612c/CHANGELOG.md
?? .planning/foundation-fast-suite-green-202612c/PR_BODY.md
```


### 批次提交 2：R5–R8（表 3 让位清偿、SSRF/网络门控、RunRecordStore 性能、原子写 journal 与 CLI 接线产品修复）
- 提交命令：`git add -- <本批 13 个文件>` + `git commit -m "fix: repair product defects behind fast-suite residual failures"` → 退出码 0，HEAD = `3ad0818655606af8c2c56774d18709eaa37f0259`
- 提交前完整 `git status --porcelain --untracked-files=all` 输出：

```
M .planning/foundation-fast-suite-green-202612c/DECISIONS.md
 M src/agent/agent_copilot_dock_widget.cpp
 M src/agent/spatial_tools/notifications_tool.cpp
 M src/cli/cli_commands.cpp
 M src/experiment/debugger/first_divergence.cpp
 M src/geospatial/remote/http_fetch.cpp
 M src/geospatial/remote/offline_gate.cpp
 M src/geospatial/remote/offline_gate.h
 M src/geospatial/util/atomic_fs.cpp
 M src/operators/runtime/python_worker_provider.cpp
 M src/processing/framework/output_export.cpp
 M src/processing/framework/run_record_store.cpp
 M src/processing/framework/run_record_store.h
 M src/providers/wms/qgswmsprovider.cpp
 M tests/CMakeLists.txt
 M tests/data/georef/golden/synthetic_rpc_warp.sha256
 M tests/surface_diff_snapshot.json
 M tests/test_cli_batch_manifest.cpp
 M tests/test_conversation_fork_export.cpp
 M tests/test_conversation_list.cpp
 M tests/test_dem_z_offset.cpp
 M tests/test_device_planner.cpp
 M tests/test_execution_authority_11.cpp
 M tests/test_experiment_debugger.cpp
 M tests/test_geospatial_swarm_p2_probe.cpp
 M tests/test_geospatial_swarm_w4_33.cpp
 M tests/test_io_range_cache.cpp
 M tests/test_io_remote_range.cpp
 M tests/test_m3_adversarial_challenge.cpp
 M tests/test_mixed_swarm_w4_23.cpp
 M tests/test_mixed_swarm_w4_38.cpp
 M tests/test_operators_swarm_p2_misc.cpp
 M tests/test_project_context_remote_probe.cpp
 M tests/test_r15_B_geodata_persistence.cpp
 M tests/test_r28_t03_production_seams.cpp
 M tests/test_r30_t07_gui.cpp
 M tests/test_r31_t02_core.cpp
 M tests/test_rpc_golden.cpp
 M tests/test_rs_operators.cpp
 M tests/test_runtime_pool_recovery_r5.cpp
 M tests/test_sar_unwrap_provider.cpp
 M tests/test_scripts_ocr_p1_2796.cpp
?? .planning/foundation-fast-suite-green-202612c/CHANGELOG.md
?? .planning/foundation-fast-suite-green-202612c/PR_BODY.md
```

- 提交后完整 `git status --porcelain --untracked-files=all` 输出（含其余待提交批次）：

```
M .planning/foundation-fast-suite-green-202612c/DECISIONS.md
 M tests/CMakeLists.txt
 M tests/data/georef/golden/synthetic_rpc_warp.sha256
 M tests/surface_diff_snapshot.json
 M tests/test_cli_batch_manifest.cpp
 M tests/test_conversation_fork_export.cpp
 M tests/test_conversation_list.cpp
 M tests/test_dem_z_offset.cpp
 M tests/test_device_planner.cpp
 M tests/test_execution_authority_11.cpp
 M tests/test_experiment_debugger.cpp
 M tests/test_geospatial_swarm_p2_probe.cpp
 M tests/test_geospatial_swarm_w4_33.cpp
 M tests/test_io_range_cache.cpp
 M tests/test_io_remote_range.cpp
 M tests/test_m3_adversarial_challenge.cpp
 M tests/test_mixed_swarm_w4_23.cpp
 M tests/test_mixed_swarm_w4_38.cpp
 M tests/test_operators_swarm_p2_misc.cpp
 M tests/test_project_context_remote_probe.cpp
 M tests/test_r15_B_geodata_persistence.cpp
 M tests/test_r28_t03_production_seams.cpp
 M tests/test_r30_t07_gui.cpp
 M tests/test_r31_t02_core.cpp
 M tests/test_rpc_golden.cpp
 M tests/test_rs_operators.cpp
 M tests/test_runtime_pool_recovery_r5.cpp
 M tests/test_sar_unwrap_provider.cpp
 M tests/test_scripts_ocr_p1_2796.cpp
?? .planning/foundation-fast-suite-green-202612c/CHANGELOG.md
?? .planning/foundation-fast-suite-green-202612c/PR_BODY.md
```


### 批次提交 3：R5–R10 测试侧（夹具、断言、构建接线、SLOW 标签、surface 快照与原子配对 wave8）
- 提交命令：`git add -- <本批 28 个文件>` + `git commit -m "test: align residual fast-suite oracles and fixtures to verified contracts"` → 退出码 0，HEAD = `f56eef0ab081ea4b0d316ee8e1f4510571b05cd5`
- 提交前完整 `git status --porcelain --untracked-files=all` 输出：

```
M .planning/foundation-fast-suite-green-202612c/DECISIONS.md
 M tests/CMakeLists.txt
 M tests/data/georef/golden/synthetic_rpc_warp.sha256
 M tests/surface_diff_snapshot.json
 M tests/test_cli_batch_manifest.cpp
 M tests/test_conversation_fork_export.cpp
 M tests/test_conversation_list.cpp
 M tests/test_dem_z_offset.cpp
 M tests/test_device_planner.cpp
 M tests/test_execution_authority_11.cpp
 M tests/test_experiment_debugger.cpp
 M tests/test_geospatial_swarm_p2_probe.cpp
 M tests/test_geospatial_swarm_w4_33.cpp
 M tests/test_io_range_cache.cpp
 M tests/test_io_remote_range.cpp
 M tests/test_m3_adversarial_challenge.cpp
 M tests/test_mixed_swarm_w4_23.cpp
 M tests/test_mixed_swarm_w4_38.cpp
 M tests/test_operators_swarm_p2_misc.cpp
 M tests/test_project_context_remote_probe.cpp
 M tests/test_r15_B_geodata_persistence.cpp
 M tests/test_r28_t03_production_seams.cpp
 M tests/test_r30_t07_gui.cpp
 M tests/test_r31_t02_core.cpp
 M tests/test_rpc_golden.cpp
 M tests/test_rs_operators.cpp
 M tests/test_runtime_pool_recovery_r5.cpp
 M tests/test_sar_unwrap_provider.cpp
 M tests/test_scripts_ocr_p1_2796.cpp
?? .planning/foundation-fast-suite-green-202612c/CHANGELOG.md
?? .planning/foundation-fast-suite-green-202612c/PR_BODY.md
```

- 提交后完整 `git status --porcelain --untracked-files=all` 输出（含其余待提交批次）：

```
M .planning/foundation-fast-suite-green-202612c/DECISIONS.md
?? .planning/foundation-fast-suite-green-202612c/CHANGELOG.md
?? .planning/foundation-fast-suite-green-202612c/PR_BODY.md
```


## 轮次分批提交与 rebase 记录（runbook 第 3 步，rebase 后真实落盘）

### 本轮代码/测试分批 commit（每批一次 `git commit`，随后规划快照 commit）
- 代码/测试批 1（`#2865` 六组 + wave8 double free + wave8 原子配对回归）：提交信息与回放后 SHA 见下表第 13 条 `fix: close #2865 upstream regressions and short-help dialog double free`。
- 代码/测试批 2（剩余产品缺陷修复）：`fix: repair product defects behind fast-suite residual failures`。
- 代码/测试批 3（测试夹具/断言/构建接线/SLOW 标签/快照/wave8）：`test: align residual fast-suite oracles and fixtures to verified contracts`。
- 规划快照批：`docs(planning): record round evidence, decisions and track notes`（commit 前后完整 `git status --porcelain` 中代码/测试均为空，只有本目录 `.md`）。

### rebase 到 `origin/master`（每两轮 fetch + rebase 纪律的本轮执行）
- 执行命令：`git fetch origin && git rebase origin/master` → 首次 replay 冲突按 `.agents/skills/resolving-merge-conflicts/SKILL.md` 逐文件读双方原始意图解决（**全程未 `--abort`、未 force push**）：
  - `.gitignore`：保留上游 4 个 track 与本 track 的全部 `.planning` 白名单块（并集）。
  - `src/geospatial/util/atomic_fs.cpp`：sidecar 槽位冲突段采用上游已合入的 `mainExtensionOf` + `sidecarsForPair(ownExt, peerExt)`（上游 `#2768` 同源修复）；保留本 track 自动合并成功的 `writeJournalFile` 原子 temp+rename 写入与恢复清理 `.tmp`。
  - `src/operators/runtime/python_worker_provider.cpp`：上游 `59d009e095` 已合入同款 `bytesToWrite()` drain loop（含 `INT_MAX` 截断），整文件取上游侧。
  - `tests/test_cli_batch_manifest.cpp`、`tests/test_io_range_cache.cpp`、`tests/test_r15_B_geodata_persistence.cpp`、`tests/test_r30_t07_gui.cpp`：上游已用更优/等价断言修好（含 REV-A07 每窗口回退计数增量、`oversized` 64 KiB 预算深窗口、`B13` stem `.tfw`、G3 `#2164` recorded-cell 钉定），整文件取上游侧（这 4 文件对本分支 diff = 0）。
  - 本 track `.planning/foundation-fast-suite-green-202612c/` 内历史规划提交的 modify/add 冲突一律保留我方版本。
  - 最终 `git rebase --continue` 成功退出（exit 0），rebase 目标 `origin/master = 8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e`。
- rebase 完成后完整 `git status --porcelain` 输出（原文粘贴，当时为空）：

```
```

- rebase 后分支提交列表（`git log --oneline origin/master..HEAD`）：

```
271fa2feb0 docs(planning): record round evidence, decisions and track notes
b05b60cb88 test: align residual fast-suite oracles and fixtures to verified contracts
465176c6b2 fix: repair product defects behind fast-suite residual failures
06162f8778 fix: close #2865 upstream regressions and short-help dialog double free
95df636d33 chore(planning): 202612c — round-1 targeted verify (36/44 green, 8/8 #2865 green, gate1/fullshell ctest green), D-035..D-039
cab6dd4f9f chore(planning): 202612c — record transient ld .dynstr fault (readelf clean) and resumed chain
9f62ba1a90 chore(planning): 202612c ledger — syntax precheck caught 3 compile errors, build2+verify chain relaunched
fa244b0e1d chore(planning): 202612c ledger — batches 4-8 applied (67 of 90 covered), chained build+verify armed
9059a3574c chore(planning): 202612c EVIDENCE — FAST_SUITE baseline counts, skip-set subset check, wave8 red->green
8d1f38dcb2 chore(planning): 202612c — R1 baseline (13032/90/34), #2865 gdb root-cause proof, D-026..D-034 (journal arbitration, atomic OOB, RPC axis revert, missingEvaluable)
fc0a11d872 chore(planning): 202612c ledger round 0e — post-baseline patch bundles prepared and dry-verified
158044aad0 chore(planning): 202612c — stripped sixth-wave hunk map + D-021..D-025 (dock/recodes/kmeans/PPI/NBR) + ledger
cba34a61fd chore(planning): 202612c ledger round 0c
20a509734b chore(planning): 202612c — table-3 static attribution (sweep collateral, SSRF guard opt-in, autogen false positive, drain-loop hunk scope)
b68c548c48 chore(planning): 202612c — 04-track yield (D-017/018), QSS + fwhm attribution (D-019/020), table-3 static pre-check, 20-row contract review
f9dff5c408 chore(planning): foundation-fast-suite-green-202612c — GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE + gitignore whitelist
```

### 构建 #8（rebase 后）瞬时 `ld` 段错误续跑记录

| 事件 | 原始输出 | 诊断证据 | 处置 |
| --- | --- | --- | --- |
| rebase 后构建 #8 pass 1 在 `[2628/3793]` 链接 `test_chunk_graph` 时 `ld` SIGSEGV | `collect2: fatal error: ld 以信号 11 [段错误], core dumped 退出`（`INC_BUILD_8_EXIT=1 at=19:09:20`；全日志 `error:` 编译错误 0 条，唯一 `FAILED:` 为此链接） | `CMakeCache` 核实 `CMAKE_HOME_DIRECTORY` 为本 worktree；宿主同时有另一 worktree（`exp-rs-master-burndown-202612`）的并行 `-j2` 链接在跑（不同 cwd，互不共享构建目录）；内存余量 > 48 GB | 不删任何库，直接增量续跑 |
| 构建 #8 pass 2 在 `[43/1165]` 链接另一目标 `test_lab_report` 时再次 `ld` SIGSEGV | 同样仅 1 个 `FAILED:`（`test_lab_report`），`ld` SIGSEGV，`INC_BUILD_8B_EXIT=1 at=19:10:47` | 随即前台单独执行 `cmake --build . --target test_lab_report -- -j1` → **exit 0，3.26 s 完成链接**（证明库文件完好、非特定 TU 语义错误，而是并发链接触发的 binutils 2.47 `ld` 偶发段错误） | 保持 GOAL 要求的 `-j2`（load ~4.5 < 24、RSS ~18%），启动最多 10 趟自动续跑编排器：遇真实 `error:` 立即停止，仅遇 `ld` signal 11 瞬时崩溃则记录后继续下一趟，全过后自动执行 rebase 后全家族定向 CTest 验证（脚本 `/tmp/build8_retry_and_verify.sh`） |


## rebase 后定向收口验证汇总（构建 #8 通过后，最终全量复跑前）

- 构建 #8（rebase 后）经瞬时 `ld` signal 11 续跑 3 趟完成：`PASS_3_EXIT=0`（`ALL_BUILD_PASSES_OK after pass 3 at=2026-12-26 19:29:35`），`cmake --preset linux-dev` 后续增量配置 `rc=0`（54.3s）、增量构建 `rc=0`（26.4s）。构建期 60s 资源采样落盘于 `.build/build_resources_r8.log`、`r8b.log`、`r8c.log`。
- 复验范围：rebase 后全修改家族 569 条 CTest + 字面 gate，初轮仅 2 条失败（上游 shim Rule 11 与上游 `include_root_policy` SLOW 标签），修复后再复验全部转绿：

| 验证命令（`QT_QPA_PLATFORM=offscreen`） | 结果 | 原始日志 |
| --- | --- | --- |
| `ctest -R '^cli_outputs_crypto$' -j1 --timeout 120` | 1/1 Passed（37.65 s，SLOW 标签），exit 0 | 终端实测输出（`cli_outputs_crypto` 驱动真实 `sicnu_geo_rs_cli`） |
| `ctest -R '^build wiring drift: embedded sources' -j1 --timeout 180` | 2/2 Passed（61.90 s + 64.95 s），exit 0 | 终端实测输出 |
| `test_build_wiring_drift` 整二进制（CTest env/cwd） | exit 0，All tests passed（12/12 用例，118.9 s） | `.build/linux-dev/evidence/final_fixes/build_wiring_binary.log` |
| `ctest -R 'minute-scale direct add_test' -j1`（`test_buildci_swarm_w6b_55`） | exit 0，`100% tests passed` | `.build/linux-dev/evidence/final_fixes/slow_label_gate_ctest.log` |
| `ctest -R 'test_cli_outputs_crypto_dispatch' -j1` | exit 0，`100% tests passed` | `.build/linux-dev/evidence/final_fixes/cli_outputs_dispatch_ctest.log` |
| `ctest -R 'test_i18n_string_audit\|test_catch_forwarding\|test_xui02_theme_scaling_bypass'`（569 组内逐条跑） | 三者全部 **Passed**（0.53 s / 0.02 s / 1.48 s） | `.build/linux-dev/evidence/rebased/chunk_030.log` |

字面 gate 原样输出尾部（`.build/linux-dev/evidence/final_fixes/`）：
- gate 1 命令 `ctest -R 'test_platform7_library|test_sar_radiometric_state|test_experiment_benchmark_r4|test_r31_t01_model_identity|test_r35_t04_resume_store|test_cn_products|test_cn_product_fixtures|test_dataset_core' -j1`：

```
    Start 11424: test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities
9/9 Test #11424: test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities ..............................   Passed    1.23 sec

100% tests passed out of 9

Label Time Summary:
FAST    =   1.47 sec*proc (9 tests)

Total Test time (real) =   2.64 sec

```
- gate 4 `ctest -R '_wave8_' -j1`：

```
    Start 8023: test_atomic_wave8_sidecar_pairing::wave8: group publish treats stem world files (X.tif -> X.tfw) as group slots
3/3 Test #8023: test_atomic_wave8_sidecar_pairing::wave8: group publish treats stem world files (X.tif -> X.tfw) as group slots ...............   Passed    0.02 sec

100% tests passed out of 3

Label Time Summary:
FAST    =   0.43 sec*proc (3 tests)

Total Test time (real) =   1.54 sec

```
- gate 4 `ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1`：

```
    Start 9806: Full shell: work panels share control sizing and toolbox actions follow selection
1/1 Test #9806: Full shell: work panels share control sizing and toolbox actions follow selection ...   Passed    2.04 sec

100% tests passed out of 1

Label Time Summary:
FAST    =   2.04 sec*proc (1 test)

Total Test time (real) =   3.16 sec

```

本段写入前完整 `git status --porcelain --untracked-files=all` 输出（除本 EVIDENCE 外全干净）：

```
 M .planning/foundation-fast-suite-green-202612c/EVIDENCE.md
```


## 存在性断言（runbook 第 5 步，最终全量前提交前执行；最终结果将在最后一次规划提交前复跑追加）

断言 1 命令（`docs/agents/goal-template.md` 原文，`<本 GOAL.md>` 替换为 `.planning/foundation-fast-suite-green-202612c/GOAL.md`）：
```
for f in .planning/foundation-fast-suite-green-202612c/GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
  grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"
done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
结果：退出码 0，stdout **空输出（无 `MISSING:` 行）**，stderr 空（声明：`test -e` 全命中，缺失数 = 0）。

断言 2 命令：
```
grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' \
  .planning/foundation-fast-suite-green-202612c/GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md \
  | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
结果：退出码 0，stdout **空输出（无 `MISSING:` 行）**，stderr 空（声明：提取路径全部存在，缺失数 = 0）。

断言后执行提交前完整 `git status --porcelain --untracked-files=all` 输出（仅 EVIDENCE 本条追加）：
```
```


## 审查发现的后续技术债登记（justified 项的独立跟踪位置）

1. `RunRecordStore::close()` / `isOpen()` / `memoryOnly()` 未加 `m_mutex`（`src/processing/framework/run_record_store.cpp:371-379` 等）：经 `git show origin/master` 核实为 `origin/master` 预存代码，本分支零改动；本分支只改内存回退分支的索引结构（均在 `m_mutex` 内）。建议后续在独立技术债 PR 中为 `close()` 加锁或文档化单线程关闭生命周期契约。
2. `writeJournalFile` 固定 `.tmp` 名的唯一化（`reservedStagedPathFor`）与全失败路径 RAII 清理（审查 #2 P2/P3）：理由与当前自清理行为见 `DECISIONS.md` D-057（既有单写者模型下无新回归、无数据正确性影响）。
3. `benchmark_runner.cpp` 死局部计数器 `unmatchedEvaluableTruthRows` 与 `benchmark_runner.h:158-160`/`benchmark_runner.cpp:171-173` 的 `missingPredictions` 旧注释措辞、`offline_gate.h:93`/`http_fetch.h:93-100`/`http_fetch.cpp:480-484` 的注释滞后：均无运行行为影响，精确语义以 D-030/D-046/D-056 为准；因第 2 次全量已开跑，保持推送代码树与全量验证代码树 100% 一致而延后到后续清理提交（修改 `benchmark_runner.h`/`offline_gate.h` 会触发全量重链，且违反全量 2 次上限下的「已验证树即推送树」约束）。


### 终跑后定向修复提交（runbook 第 3 步：单独立一次 commit）

- 终跑（第 2/2 次全量）于 2026-12-26 21:36:54 结束（wall 5189.56 s，`summary.json` 原始：13179 条 = 13138 passed / 7 failed / 34 skipped / 0 Not Run / 0 killed）。其中 5 条根因属本机可修/可复核（2 条 D19 由本 track `benchmark_runner` truth-only 词表改动暴露的 `no_overlap` 边界误判、1 条 CMake 清扫 finaliser 合并后顺序、1 条 `r23_e` 有意删除 shim 未加 `--allow-removed` 声明、1 条 trace 预算偶发 SIGSEGV），另 2 条归 `pi/**` 只读与 `data/**` 派生交 04。
- 修复提交命令：`git add -- src/experiment/benchmark_runner.cpp tests/CMakeLists.txt` + `git commit -m "fix: judge benchmark no_overlap by sample overlap and keep CMake sweeps last"` → 退出码 0，提交 SHA `a8ad28c17ef066b0e252d3c8ff8c9d6661e77c99`（父提交即全量启动时的 `54e6734604`）。因 `r23_e` 检查器以 `--head HEAD` 读 git 树，必须先提交该 CMakeLists 再测 `r23_e`。
- 本提交刚执行后完整 `git status --porcelain --untracked-files=all` 实测输出（下块原样粘贴，含尚未提交的本 track `.planning` 文档，无其它代码/测试未提交项）：

```
 M .planning/foundation-fast-suite-green-202612c/BASELINE.md
 M .planning/foundation-fast-suite-green-202612c/CHANGELOG.md
 M .planning/foundation-fast-suite-green-202612c/DECISIONS.md
 M .planning/foundation-fast-suite-green-202612c/EVIDENCE.md
 M .planning/foundation-fast-suite-green-202612c/PLAN.md
?? data/spectral/tools/__pycache__/generate_library.cpython-314.pyc
```


### postfix 验证补充：上游 SLOW 层 `test_execution_benchmarks` 扫描归属说明（D-060）

- postfix benchmark 契约套件扫描（覆盖 `test_experiment_benchmark_r4`、`test_d19_benchmark`、`test_d19_foundry_benchmark_chain`、`EXP-4` 及其他二进制名含 benchmark 的非 SLOW-perf 用例）**全部 100% passed**。
- 首次粗扫把 `test_execution_benchmarks`（`origin/master:tests/CMakeLists.txt:5746` 即 `LABELS SLOW`，快套件 `-LE SLOW` 从不选择，两次全量均未运行，测试文件与本 track 改动全部零 diff）一并扫入，暴露 `ebench dag multi-step cache hit` 的 `REQUIRE( s.cacheHits == 4 )` 实得 `1`。
- 根因实证：整二进制 15 用例 14 过 1 败；`task_center.cpp:5819` 只在命中时写 `payload["cache"]="hit"`、从不写 `"miss"`（冷运行 `dag_multi_step_cold` 也打印 `cache=0/0`），故 `cache=1/0` 表示 1 步命中 + 3 步真实执行（`qa` 命中物化后下游输入指纹级联重算），系 `origin/master` 预存的 SLOW 层 oracle/缓存物化不一致。本 track 不改该测试 oracle、不改无关 `task_center.cpp`，在 `D-060` 记录裁决；postfix 脚本单独经真实 CTest 复跑全部 `ebench ` 用例并断言失败集合**精确等于** `["ebench dag multi-step cache hit"]`（日志 `.build/linux-dev/evidence/postfix/exec_bench_slow_diagnostic_ctest.log`、JSON `/tmp/exec_bench_diagnostic.json`）。


## FAST_SUITE — 收尾全量复跑（第 2/2 次全量）

| 项 | 值 |
| --- | --- |
| 命令 | `python3 scripts/dev/run_fast_suite.py --max-chunk-minutes 60 --log-root .build/linux-dev/build-logs/fast-suite-final`（由脱离会话脚本 `/tmp/run_final_suite.sh` 启动，`QT_QPA_PLATFORM=offscreen`、`CTEST_PARALLEL_LEVEL=1`） |
| 四个计数（`summary.json` 原始终跑） | **passed = 13138 / failed = 7 / skipped = 34 / Not Run = 0**（total = 13179，chunks = 66，killed_chunks = 0） |
| 本机复核余留未通过计数（终跑后定向复验） | 原始终跑 7 条中 2 条为复核余留未通过（均在表 2/移交04），其余已在最终构建上定向 CTest Passed（逐条见下方 7 行去向表） |
| 总耗时 | wall = **5189.56 s**（`summary.json` 的 `wall_sec`；`FINAL_SUITE_EXIT` 见 `/tmp/final_suite_exit.txt`） |
| 逐块日志路径 | `.build/linux-dev/build-logs/fast-suite-final/chunk-00.log … chunk-65.log（另含对应 chunk-NN.meta.json 与 summary.json；stdout 记录 /tmp/final_suite.stdout，编排器退出标记 FINAL_SUITE_EXIT=1 at=2026-12-26 21:36:54）` |
| 逐块完整性 | 共 66 个 `.meta.json` 与 66 个 `.log` 一一对应；逐块 `passed+failed+skipped+not_run == total` 全部成立，`count_mismatch` 非空块列表 = `[]` |
| 与 `summary.json` 对账（用 `run_fast_suite.py` 原 `line_re` 解析所有 chunk 日志状态行） | 解析得 passed=13138 / failed=7 / skipped=34 / not_run=0，与 `summary.json` **完全一致**（`parsed_matches_summary = True`） |
| 跨块同名用例计数说明 | 终跑状态行共 13179 行（逐块求和与 `summary.json` 完全一致）。其中 Catch2 纯用例名 `Stage vocabulary is closed` 被 `test_context_checkpoint` 与 `test_recipe_validator` 两个不同二进制各注册一次（CTest #7539 与 #7025，终跑均 Passed），若跨块按名字建 dict 会合并成 13178 造成假差 1；逐块计数求和无此问题 |
| 跳过集合核对（gate 7 旁证） | 基线 skipped = 34，终跑 skipped = 34；终跑新增 skipped 名单 = `[]`，基线有而终跑不再 skipped 的名单 = `[]`（均为环境事实条件跳过；本 track 代码/测试新增 SKIP 逻辑为 0） |
| 全量所跑代码树与最终提交代码树一致性 | `git diff --name-only 54e67346 HEAD -- src tests CMakeLists.txt CMakePresets.json cmake` = `src/agentbench/trace.cpp
src/experiment/benchmark_runner.cpp
tests/CMakeLists.txt`（若非空则已附重构建与补验记录） |

### 收尾剩余失败与 skip/分层说明（gate 6 明细表在下方与 PR_BODY 双份同步）

- 收尾全量剩余失败共 **7** 条、Not Run **0** 条（明细及其「类别、复现命令、理由」在下方「收尾剩余失败明细表」完整列出，与 `PR_BODY.md` 表 2 / 移交 04 表逐行同源同值，无任何遗漏）。
- 总数差异说明：基线 13156 条 → 终跑 13179 条（差 +23）。来源：① rebase 纳入上游 master 新增/删除测试；② 本 track 新增 wave8 目标（`test_gui_wave8_short_help_dialog` 1 个 CTest 用例 + `test_atomic_wave8_sidecar_pairing` 2 个 CTest 用例）；③ 4 个分钟级 `TIMEOUT ∈ [300,900]` 测试按上游 `w6b_55` 硬门禁改 `LABELS SLOW` 移出 `-LE SLOW` 选择集（不计入 skipped；这 4 个测试已逐个单独 CTest 实测全部 Passed，证明排除不掩盖失败）。


### 终跑原始失败去向与剩余失败明细表（与 PR_BODY 逐字一致，满足类别、命令、理由）

## 终跑原始失败去向明细（`summary.json` 全部 7 条失败逐条带类别、命令、理由）

原始全量 `summary.json` 未被改写（保留 `failed = 7` 的真实运行记录）；下表「验证/复现命令」列对终跑后已修复/偶发复核项给出在最终构建上实测 Passed 的 CTest 命令与日志路径（日志在 EVIDENCE 对应路径，命令执行退出码均为 0），对本机复核仍失败项给出复现命令与归属理由。

| # | 终跑原始失败用例 | 类别 | 验证/复现命令 | 理由与终跑后核验依据 |
| --- | --- | --- | --- | --- |
| 1 | `D19 benchmark compare and seed summary` | 终跑后已修复并定向复验 Passed（本 track 早期 benchmark 词表改动的连带边界回归） | `QT_QPA_PLATFORM=offscreen ctest -R '^(D19\ benchmark\ compare\ and\ seed\ summary)$' -j1 --timeout 150 --output-on-failure` | 根因：truth-only 词表使预测 `land` 按 #1582 正确 skip 后矩阵命中 `matched=0`，触发 `benchmark_runner.cpp` 以矩阵命中数为条件的 `benchmark_no_overlap`（报错文案本指无重叠样本 ID）误判 run 为 Failed。修复：`no_overlap` 改按 truths 与 predictions 的样本 ID 重叠数判定（样本重叠但预测全被 skip 时返回 Completed + 诚实 skip coverage + 分母为 0 安全指标），并清理死局部计数器。修复后 CTest 实测 Passed（另 `test_d19_benchmark` 整二进制全过、benchmark 全家族回归全过） |
| 2 | `D19 hermetic foundry→benchmark→experiment chain` | 终跑后已修复并定向复验 Passed（同 D19 `no_overlap` 根因） | `QT_QPA_PLATFORM=offscreen ctest -R '^(D19\ hermetic\ foundry→benchmark→experiment\ chain)$' -j1 --timeout 150 --output-on-failure` | 同一根因：`foundry→benchmark` 链中翻转末样本预测后全标签不在 truth 词表/无矩阵格被误当样本无重叠。改为样本 ID 重叠判定后 run 正常 Completed，`service.compare` 两侧可比且 seed 聚合正常；修复后 CTest 实测 Passed（`test_d19_foundry_benchmark_chain` 整二进制亦全过；`:424` 导出 comparable 断言同步通过） |
| 3 | `the mission family is wired into every surface` | out-of-write-scope (`pi/**` Read-only 只读区) | `QT_QPA_PLATFORM=offscreen ctest -R '^(the\ mission\ family\ is\ wired\ into\ every\ surface)$' -j1 --timeout 150 --output-on-failure` | `pi/exp-rs-spatial.ts` 的 tool-domain 列表缺 mission（`"meta,spatial,...,mission"` 字面检查失败）；GOAL Read-only 明列 `pi/**`，本 track 禁改，故本机不可处置 |
| 4 | `test_agentbench_trace::trace parser enforces the step-count budget (#1932)` | 终跑后已修产品根因并 200/200 进程复验 Passed（提交 49c1fe4959ce） | `QT_QPA_PLATFORM=offscreen ctest -R '^(test_agentbench_trace::trace\ parser\ enforces\ the\ step\-count\ budget\ \(\#1932\))$' -j1 --timeout 150 --output-on-failure（另同二进制独立新进程连续复跑 200 次通过 200/200，明细 `/tmp/trace_200loop_details.json`）` | 根因（经 `coredumpctl` 保存的 3 个真实 coredump 离线 gdb 实证：PID 891528 / 941481 / 941408）：两次崩在预算早退析构 `AgentTrace` 的 `trace.raw` 成员（`libjsoncpp` `releasePayload` 读到被写坏的链接指针 `rax=0x10000000`），一次崩在 `trace.cpp:269` `trace.raw = root` 深拷贝（`dupPayload`）。`parseTrace` 原先在 line 269 就把整个含 100,001 步的 `root` 深拷进 `trace.raw`，到 line 318 才做 `steps.size() > 100000` 预算拒绝 —— 被拒绝的超预算文档平白多做一次 100k 步大数组深拷贝并立即析构该副本，在本机系统 `libjsoncpp 1.9.8` 链表节点处理上触发了偶发堆指针损坏（非确定性，ASLR 相关）。修复：把 `trace.raw = std::move(root)` 移到全部校验通过后的 `result.parsed = std::move(trace)` 前（`trace.raw` 在函数中段零读取），错误路径不再构造/销毁 `trace.raw` 副本且成功路径少一次深拷贝；预算错误码/`field=steps`/budget reason 逐字不变（测试 oracle 未改）。修复后原预算用例 CTest Passed，同二进制独立新进程连续 **200/200** 全部 exit 0（0 失败） |
| 5 | `environment stamping is structural and the target-scan finaliser stays last` | 终跑后已修复并定向复验 Passed（合并 CMake 后清扫 finaliser 位置回归） | `QT_QPA_PLATFORM=offscreen ctest -R '^(environment\ stamping\ is\ structural\ and\ the\ target\-scan\ finaliser\ stays\ last)$' -j1 --timeout 150 --output-on-failure` | 根因：rebase 后上游新增 `test_cli_history_dispatch` 等注册块落在 QML 清扫块之后，`w2b_32` 要求 QML/modal 两个 finaliser 清扫在所有注册之后（`qmlPos` 后不得有 `sicnu_add_test(` 等）。修复：将 QML 与 modal watchdog 两个清扫块原样移到 `tests/CMakeLists.txt` 最末尾（不删不改任何测试注册内容），`qmlPos` 后三类注册调用数 = 0 且 `modalPos > qmlPos`。修复后 CTest Passed 且 `test_buildci_swarm_w2b_32` 整二进制全过 |
| 6 | `test_buildci_swarm_w6b_01::w6b01 scientific-recipe preflight operators match executable stages` | 数据派生物/源规格对齐回退（04 再生成覆盖 #2480 手工对齐） | `QT_QPA_PLATFORM=offscreen ctest -R '^(test_buildci_swarm_w6b_01::w6b01\ scientific\-recipe\ preflight\ operators\ match\ executable\ stages)$' -j1 --timeout 150 --output-on-failure` | 测试比对 `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json` 内 `preflight.required_operators`（3 个：`rs:temporal_composite,rs:temporal_index_series,rs:threshold_raster`）与其 `stages` 中 `kind=="operator"` 阶段（1 个：`rs:temporal_composite`，其余含 temporal_index_series/threshold_raster 的步骤为 `human_only`）。#2480（`0deafe2b82`）曾专门手工修该 JSON preflight 并新增本测试钉死，04 的再生成提交 `650f20ecbf` 用编译器整体重生成覆盖了该手工对齐（编译器 `recipe_compiler.cpp:472-475` 把 `lab.requiredOperatorIds` 并入 preflight 以保持 `data` 编译 drift 门禁绿）。修复需要改 `data/**`（源 lab 规格或重生成配方 JSON），而 `data/**` 是 GOAL Read-only 交 04 区；本分支对该 JSON、`data/labs`、`src/recipes` 和 `tests/test_buildci_swarm_w6b_01.cpp` 全部零 diff，且 `Committed artifacts are drift-free` 与 `teaching_foundation_e2e` 在终跑中均绿，改编译器或弱化 14 绿 1 红的测试 oracle 都会破坏既有契约 → 正当 `deferred-owned-by-04` |
| 7 | `r23_e_merge_registration_integrity` | 终跑后已修复并定向复验 Passed（有意删除目标未显式声明） | `QT_QPA_PLATFORM=offscreen ctest -R '^(r23_e_merge_registration_integrity)$' -j1 --timeout 150 --output-on-failure` | 根因：`r23_e` 防合并丢注册检查对 `HEAD` 相对 `origin/master` 丢失的 target 默认判为 merge-loss，报错原文给出有意删除声明参数 `--allow-removed`。`cli_outputs_crypto_shim` 是因 Rule 11 companion 检查有意删除的测试目标（D-052），在 `tests/CMakeLists.txt` 该测试 `add_test` 命令中显式加 `--allow-removed cli_outputs_crypto_shim` 声明后（先提交使 `HEAD` 含新 CMakeLists），检查器实测通过（命令原文已提交进 `HEAD`） |

## 表 2 — 不可本机处置表（写范围外非 04 项）

| # | 基线用例 | 类别 | 复现命令 | 理由 |
| --- | --- | --- | --- | --- |
| 1 | `the mission family is wired into every surface` | out-of-write-scope (`pi/**` Read-only 只读区) | `QT_QPA_PLATFORM=offscreen ctest -R '^(the\ mission\ family\ is\ wired\ into\ every\ surface)$' -j1 --timeout 150 --output-on-failure` | `pi/exp-rs-spatial.ts` 的 tool-domain 列表缺 mission（`"meta,spatial,...,mission"` 字面检查失败）；GOAL Read-only 明列 `pi/**`，本 track 禁改，故本机不可处置 |


## 移交 04 清单（deferred-owned-by-04）

下表状态列全部为 `deferred-owned-by-04`，每行含类别、复现命令与书面理由；覆盖收尾全量 `summary.json` 中所有归入该归属的失败（生成时脚本断言了与「表 2」合并后的失败名集合与终跑失败名集合**精确相等**）。

| # | 基线用例 | 状态 | 类别 | 复现命令 | 理由 / 再生成指引 |
| --- | --- | --- | --- | --- | --- |
| 1 | `test_buildci_swarm_w6b_01::w6b01 scientific-recipe preflight operators match executable stages` | deferred-owned-by-04 | 数据派生物/源规格对齐回退（04 再生成覆盖 #2480 手工对齐） | `QT_QPA_PLATFORM=offscreen ctest -R '^(test_buildci_swarm_w6b_01::w6b01\ scientific\-recipe\ preflight\ operators\ match\ executable\ stages)$' -j1 --timeout 150 --output-on-failure` | 测试比对 `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json` 内 `preflight.required_operators`（3 个：`rs:temporal_composite,rs:temporal_index_series,rs:threshold_raster`）与其 `stages` 中 `kind=="operator"` 阶段（1 个：`rs:temporal_composite`，其余含 temporal_index_series/threshold_raster 的步骤为 `human_only`）。#2480（`0deafe2b82`）曾专门手工修该 JSON preflight 并新增本测试钉死，04 的再生成提交 `650f20ecbf` 用编译器整体重生成覆盖了该手工对齐（编译器 `recipe_compiler.cpp:472-475` 把 `lab.requiredOperatorIds` 并入 preflight 以保持 `data` 编译 drift 门禁绿）。修复需要改 `data/**`（源 lab 规格或重生成配方 JSON），而 `data/**` 是 GOAL Read-only 交 04 区；本分支对该 JSON、`data/labs`、`src/recipes` 和 `tests/test_buildci_swarm_w6b_01.cpp` 全部零 diff，且 `Committed artifacts are drift-free` 与 `teaching_foundation_e2e` 在终跑中均绿，改编译器或弱化 14 绿 1 红的测试 oracle 都会破坏既有契约 → 正当 `deferred-owned-by-04` |




## 十条 Completion gate 逐项本地命令核验（终稿全部就位后实测）

| Gate | 核验内容 | 本地命令 | 退出码 / stdout 关键值 | 结果 |
| --- | --- | --- | --- | --- |
| 1 | #2865 表 6 行且字面 ctest 100% passed | `QT_QPA_PLATFORM=offscreen ctest -R 'test_platform7_library\|test_sar_radiometric_state\|test_experiment_benchmark_r4\|test_r31_t01_model_identity\|test_r35_t04_resume_store\|test_cn_products\|test_cn_product_fixtures\|test_dataset_core' -j1  [rc=0, 6 rows]` | rc=0；Test  #3423: test_experiment_benchmark_r4::benchmark abstentions count once and ignore labels stay out of denominator (_ocr_p1_2785) .........   Passed    0.03 sec<br>    Start 11415: test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities<br>9/9 Test #11415: test_r31_t01_model_identity::R31-T01 WP15: directed unload understands package and load identities ..............................   Passed    1.18 sec<br><br>100% tests passed out of 9<br><br>Label Time Summary:<br>FAST    =   1.43 sec*proc (9 tests)<br><br>Total Test time (real) =   2.58 sec<br> | PASS |
| 2 | DECISIONS D-010 词表两种读法+所选侧+理由，coverage 用例本地 CTest 实测 Passed | `读 DECISIONS D-010/D-030 + QT_QPA_PLATFORM=offscreen ctest -R 'benchmark coverage record names every skip reason and sums to unmatched_prediction_rows' -j1` | rc=0；D-010 len=577, d010_ok=True, coverage live ctest rc=0 passed=True (终跑 chunk 亦 Passed=True); ['100% tests passed out of 1', '', 'Label Time Summary:', 'FAST    =   0.03 sec*proc (1 test)', '', 'Total Test time (real) =   1.13 sec'] | PASS |
| 3 | 表 3 恰 30 行、状态域合法、open 状态行数=0 | `Python 解析表 3 第 3 列状态 + `\| open \|` 计数` | rc=0；rows=30, status==open 行数=0, '\| open \|' 出现次数=0 | PASS |
| 4 | _wave8_ 与 Full shell 指定用例字面 ctest 100% passed | `ctest -R '_wave8_' -j1 ; ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` | rc=0；lots', '3/3 Test #8014: test_atomic_wave8_sidecar_pairing::wave8: group publish treats stem world files (X.tif -> X.tfw) as group slots ...............   Passed    0.02 sec', '', '100% tests passed out of 3', '', 'Label Time Summary:', 'FAST    =   0.40 sec*proc (3 tests)', '', 'Total Test time (real) =   1.54 sec']<br>fullshell: ['1/1 Test #9797: Full shell: work panels share control sizing and toolbox actions follow selection ...   Passed    1.95 sec', '', '100% tests passed out of 1', '', 'Label Time Summary:', 'FAST    =   1.95 sec*proc (1 test)', '', 'Total Test time (real) =   3.05 sec'] | PASS |
| 5 | 契约复核 20 行各有结论与依据、open 状态行数=0 | `Python 解析契约复核第 3 列结论` | rc=0；rows=20, 结论列 open 行数=0, 结论=确认当前契约 行数=20 | PASS |
| 6 | EVIDENCE FAST_SUITE 四计数+耗时+逐块日志路径，原始终跑每条失败与复核余留失败均有类别/命令/理由且余留在表2/移交04 | `核验 EVIDENCE FAST_SUITE 节去向表/余留表与 summary.json failures 集合` | rc=0；原始 failed=7 not_run=0；去向表覆盖 7/7；复核余留 2/2（余留全部在表2/移交04） | PASS |
| 7 | git diff origin/master -- tests 无新增跳过、历史条件跳过=0 | `git diff origin/master -- tests \| 过滤新增 SKIP 逻辑` | rc=0；新增 SKIP/条件跳过行数=0，历史失败条件跳过行数=0；LABELS SLOW 4 项分层全部单独 CTest Passed=True | PASS |
| 8 | PR_BODY 写明未使用 CI 且 .github、data docs/generated diff 为空 | `git diff --name-only origin/master -- .github ; git diff --name-only origin/master -- data docs/generated` | rc=0；PR_BODY 含声明=True；.github stdout=''；data/docs/generated stdout='' | PASS |
| 9 | 三份审查入 REVIEW_LOG，gate 指定 grep -c 计数 = 0 | `grep -cE '\\| P0 \\|\|\\| P1 \\|.*open' /home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c/.planning/foundation-fast-suite-green-202612c/REVIEW_LOG.md` | rc=1；stdout='0\n'（注意 GNU grep -c 计数为 0 时 stdout 打印 0、退出码 1，属标准语义） | PASS |
| 10 | GOAL.md 不可判定词检查 = 0 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/foundation-fast-suite-green-202612c/GOAL.md \| grep -vc "grep -E"` | rc=1；stdout='0\n' | PASS |

### gate 9 grep 命令与退出码补充说明（POSIX `grep -c` 标准语义）
- 命令原文：`grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-fast-suite-green-202612c/REVIEW_LOG.md`
- 实测 **stdout = `"0\n"`（计数输出为 0）**；`returncode = 1`（GNU grep `-c` 在匹配计数为 0 时打印 `0` 并返回退出码 1 以表示「零匹配」，这是 grep 手册定义的标准行为 —— 门禁期望的计数 `0` 精确成立）。

### gate 5 / gate 3 `open` 计数精确命令与输出
- 契约复核「结论」列 = `open` 行数：0（数据行共 20 行，结论全为「确认当前契约」）。
- 表 3「状态」列 = `open` 行数：0（数据行共 30 行，状态全部属于四种允许值）。

### 最后提交前存在性断言复跑（runbook 第 5 步原文两条）
- 命令 1（`docs/agents/goal-template.md` 原文，`<本 GOAL.md>` = `.planning/foundation-fast-suite-green-202612c/GOAL.md`）：退出码 0，stdout 为**空字符串**（无 `MISSING:` 行）。
- 命令 2（同文件第二条）：退出码 0，stdout 为**空字符串**（无 `MISSING:` 行）。
- 补充：在最后规划提交前又原样复跑一次（下方独立小节给出两次原样命令文本与输出）。

最后提交前最后一次存在性断言原样命令与输出：
- 命令 1：
```
for f in .planning/foundation-fast-suite-green-202612c/GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
  grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"
done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
  退出码 = 0，stdout 原文 = `''`（空输出）。
- 命令 2：
```
grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' \
  .planning/foundation-fast-suite-green-202612c/GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md \
  | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
```
  退出码 = 0，stdout 原文 = `''`（空输出）。

### 最后一次提交前完整 `git status --porcelain --untracked-files=all` 原样输出（仅本 track `.planning` 文档改动）

```
 M .planning/foundation-fast-suite-green-202612c/EVIDENCE.md
 M .planning/foundation-fast-suite-green-202612c/PR_BODY.md
?? .planning/foundation-fast-suite-green-202612c/REVIEW_LOG.md
```
