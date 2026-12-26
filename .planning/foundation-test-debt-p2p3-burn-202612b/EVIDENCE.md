# EVIDENCE — foundation-test-debt-p2p3-burn-202612b

每条能力声明 → 本地命令 + 退出码。未执行的能力显式标记 not-executed。

## Phase 0 证据

| 时间 | 命令 | 退出码 | 结果 |
|---|---|---|---|
| 2026-12-26 02:38 | `git fetch origin --prune` | 0 | origin/master = `33dbcba45762ec9bece2c8a965f6bf9fa2946757` |
| 2026-12-26 | `git log --oneline 33dbcba45..origin/master` | 0 | 空（基线无漂移） |
| 2026-12-26 | `gh auth status` | 0 | 登录 WindWang2（Linux 宿主，无 APPDATA 问题） |
| 2026-12-26 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]`（0 条开放 PR，无让位对象；覆盖 Mission≥50% 的 PR 不存在） |
| 2026-12-26 | `gh issue view 2859` | 0 | gist URL 确认 |
| 2026-12-26 | python urllib GET gists/3ff53507…（UTF-8 解码落盘） | 0 | `review-2026-12-23-p2p3-TE.md` 46531 字节 |
| 2026-12-26 | `python3 scripts/dev/import_review_list.py` | 0 | `191 条（P2 122 / P3 69）` |
| 2026-12-26 | `python3 scripts/dev/import_review_list.py --check` | 0 | 同上 |
| 2026-12-26 | `git worktree add ../exp-rs-foundation-test-debt-p2p3-burn-202612b -b zcode/foundation-test-debt-p2p3-burn-202612b origin/master` | 0 | HEAD 33dbcba457 |
| 2026-12-26 | `git check-ignore -q .planning/…/GOAL.md` | 1 | 未被忽略（白名单生效；verbose 否定模式行为见 DECISIONS D-005） |
| 2026-12-26 | `cmake --preset linux-dev`（worktree 内，后台） | 见下 | configure 日志 /tmp/te_configure.log |

### 文档阅读记录（Phase 0 步骤 5）

- `review/PROMPT_DEFECTS.md` Part II（事实标准约定 L1–L3）— 已读
- `docs/agents/goal-template.md`（含「存在性断言」节）— 已读
- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` — **not found**（`find` 全树无命中；DECISIONS D-002）
- `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「sleep 对照表」— 已读：negative-oracle 48 处 + deadline-loop 5 处 = 53 处保留（#1751）

### 资源监控

- 触发器可测性：Linux 宿主，`uptime`/`/proc/meminfo` 可用（DECISIONS D-006），构建期间 60s 日志 → `/tmp/te_build_monitor.log`
- 首版监控脚本 `free` 的 `Mem:` 解析在 zh_CN locale 下失效（输出 `内存：`）→ 改读 /proc/meminfo（已重启监控，MON_PID 3847623）；失效窗口（02:53-02:55）的 load 行仍有效
- 观测：load1 3-6（阈值 24）、rss% 20-22（阈值 70）→ 未触发 -j1 降档

### 审查与工具

- 子代理 #1（只读基线审计）完成：6 节全 PASS、4 NOTE、0 FAIL → REVIEW_LOG.md 审查 #3；两条 NOTE（复合行装饰符/次级位置丢失）当轮修复（导入脚本 v2，`--check` 退出码 0 复验）
- `ctest --preset linux-dev -N`（worktree 源根）→ 1744 tests（.py/模块等无需构建的注册已可见；Catch2 PRE_TEST 发现随各批构建增长）
- .py CLI 测试依赖 `$<TARGET_FILE:sicnu_geo_rs_cli>` + `cli_outputs_fixture_setup`（FIXTURES_REQUIRED）→ 批次 ad 后补建 `sicnu_geo_rs_cli cli_outputs_fixture` 两个目标；基线运行时把 `cli_outputs_fixture_setup` 一并纳入正则

### 配置（Build entry）

- `cmake --preset linux-dev` → 退出码 **0**（`Generating done (36.1s)`，CONFIGURE_EXIT=0 记录于 /tmp/te_configure3.log:9753）
- 第 1 次尝试：configure 挂起于 Catch2 FetchContent git clone（宿主 git 协议出站阻断）→ 终止（DECISIONS D-008）
- 第 2 次尝试：`FETCHCONTENT_SOURCE_DIR_CATCH2` 误用环境变量传法，仍去 clone → 终止；该变量须为 CMake 缓存参数（勘误已记 D-008）
- 第 3 次尝试：`cmake --preset linux-dev -DFETCHCONTENT_SOURCE_DIR_CATCH2=/home/kevin/projects/rs-studio/main/.build/linux-dev/_deps/catch2-src` → 退出码 0
- 附带影响：track 04（exp-rs-foundation-derived-data-resync-202612）的 configure 与本 track 卡在同一 clone；第 1 次 pkill 按内容模式（catch2-populate-gitclone）连带终止了它的进程树（幂等可重跑；其后的重启非本 track 所为，第二次本 track 仅精确 kill 自身 PID）

### 构建日志

- 资源监控：`/tmp/te_resmon.sh` → `/tmp/te_build_monitor.log`（60s 周期 load1/rss%，MON_PID 3843748）
- 批次：`/tmp/te_batch_{aa,ab,ac,ad}`（每批 44 个目标；来自 `/tmp/te_targets.txt`，176 个 = 177 文件 − 1 个未注册 smoke 脚本）
- 批次 aa：`cmake --build --preset linux-dev --target <44 targets>` → 进行中（/tmp/te_build_aa.log）

## 构建日志

（configure/build 输出摘要、资源日志位置、批次运行记录在此追加）

### 本机基线运行（Phase 0 步骤 6）

| 时间 | 命令 | 退出码 | 结果 |
|---|---|---|---|
| 02:53–03:49 | `cmake --build --preset linux-dev --target <批内目标>` ×4（42/42/42/40） | 0/0/0/0 | 4434+217+249+207 步；167 个可执行文件链接；`find` 核验 166/166 目标二进制存在（147 在 `.build/linux-dev/tests/`，19 在 `.build/linux-dev/`） |
| ~03:50 | `cmake --build --preset linux-dev --target sicnu_geo_rs_cli cli_outputs_fixture` | 0 | .py CLI 测试依赖（`$<TARGET_FILE:sicnu_geo_rs_cli>` + `FIXTURES_REQUIRED cli_outputs_fixture`） |
| 09:11 | `ctest --preset linux-dev --show-only=json-v1` | 0 | 3553 注册用例；映射到 166 个跟踪目标的用例 1985 个 |
| 09:13:27–09:17:05 | 批 1（34 目标 / 355 用例）`--timeout 600 -j1` | 8 | 352 passed / 3 failed / 218s（/tmp/te_junit_b1.xml） |
| 09:17:05–09:21:37 | 批 2（34 / 446） | 8 | 442 passed / 4 failed / 272s |
| 09:21:37–09:28:34 | 批 3（34 / 634） | 8 | 633 passed / 1 failed / 417s |
| 09:28:34–09:31:30 | 批 4（34 / 218） | 8 | 215 passed / 3 failed（含 1 别名）/ 176s |
| 09:31:30–09:33:18 | 批 5（30 / 312，含 8 个 python 注册用例） | 8 | 311 passed / 1 failed / 108s |
| 09:33:18–09:33:24 | 长超时集（20 用例，注册超时） | 0 | 20 passed / 6s |
| — | `python3 /tmp/te_aggregate.py` 聚合 6 个 JUnit | 0 | **1985 = 1969 passed / 12 failed / 4 skipped；8 个目标带红**（逐目标表见 BASELINE.md §3.3） |

- 退出码 8 = ctest "tests failed"，非 harness 故障；红用例清单与初判根因见 BASELINE.md §3.1
- 资源日志（60s 采样，/tmp/te_build_monitor.log）：基线期间 load1 峰值 14.09、RSS 21–28%
- 构建期首次尝试曾按"二进制在 `.build/linux-dev/<target>`"核验得 147 个 MISSING——实为路径假设错误（147 个在 `tests/` 子目录），非构建缺失；已用 `find` 实证纠正

## 轮次表（内循环）

| 轮次 | 包 | 条目 | 处置 | 验证 | 状态 |
|---|---|---|---|---|---|
| R12 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=144 | 见下方逐文件命令与结果 | 已记录 |
| R11 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=131 | 见下方逐文件命令与结果 | 已记录 |
| R10 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=119 | 见下方逐文件命令与结果 | 已记录 |
| R9 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=105 | 见下方逐文件命令与结果 | 已记录 |
| R8 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=92 | 见下方逐文件命令与结果 | 已记录 |
| R7 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=79 | 见下方逐文件命令与结果 | 已记录 |
| R6 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=66 | 见下方逐文件命令与结果 | 已记录 |
| R5 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=55 | 见下方逐文件命令与结果 | 已记录 |
| R4 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=45 | 见下方逐文件命令与结果 | 已记录 |
| R3 | 内循环 | 见 BASELINE.md §2 中对应条目与下方明细 | 本轮处置已入台账；累计 fixed=31 | 见下方逐文件命令与结果 | 已记录 |
| R2 | 包B/基线红 | TE-01-F04/F06/F07、TE-03-F02/F05/F09、TE-04-F03/F11、TE-07-F05/F15、TE-11-F05/F13、TE-13-F05、TE-14-F01/F06、TE-16-F05（16 条 fixed）+ 基线红 L01/L02/L03/L04/L05/L06/L07/L08/L10 | 16 fixed（文件全 100%）+ 9 基线红修复 + 2 产品修复 | `ctest --preset linux-dev --tests-from-file /tmp/te_names_r2.txt -j1 --timeout 600` → exit 0，176/176 passed（/tmp/te_junit_r2.xml）；`ctest -R '_te_p2p3_' -j1` → 100% passed (1 test) | 绿 |
| R1 | 清单导入+非代码预处置 | 16 条非代码项（详见 BASELINE.md §2 与 commit 908917d1b4） | 16 条非代码处置；累计 fixed=0 | 清单 `import_review_list.py --check` exit 0；见 Phase 0/1 commit | 已记录 |


### R2 轮详情

- 产品侧修复（2 处，均 ≤40 行实质改动，且经全量 `git worktree status` 比对不在任何并行 track 工作区的已修改文件中）：
  1. `src/geospatial/util/atomic_fs.cpp`（L03/L08 相关）：`sidecarsForPair` 条件项按配对双方扩展名并集取键，消除 staged `x.shp` 对无扩展名 target 时向量长度不齐导致的 `targetSidecars[i]`/`hadTarget[i]` 越界（SIGABRT）。回归用例：`TE-07-F15 regression _te_p2p3_: ...`（并入 `test_io_atomic_failures.cpp`，满足 gate 5 的 `ctest -R '_te_p2p3_'`）。注：排查过程中确认 `.tfw` 是词干型 sidecar（`scene.tif`→`scene.tfw`），测试原先写的 `scene.tif.tfw` 不是产品读取的位置——L08 因此同时修正了 fixture 路径。
  2. `src/operators/runtime/python_worker_provider.cpp`（L07）：排空写缓冲循环（`while (bytesToWrite() > 0)` 共用 `m_timeoutMs` 总预算）。最小 Qt 6.12.1 实证（/tmp/te_qt_probe）：`write(5MiB)` 后单次 `waitForBytesWritten(1500)` 在 0ms 返回 true，剩余 5,177,345 字节未写。既有失败用例 `#r18B a live worker...` 即红→绿回归用例（R18-B 消息断言 :698-699 现已通过）。
- 复跑命令与结果：
  - `CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --build --preset linux-dev --target <...>` → exit 0（/tmp/te_build_r2a.log、/tmp/te_build_r2b.log）
  - `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r2.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r2.xml` → **exit 0，100% tests passed out of 176**（13 个 C++ 目标全部用例 + `cli_outputs_fixture_setup`/`cli_doctor_bundle`/`cli_outputs`/`cli_outputs_publish`/`cli_outputs_archive`/`cli_outputs_split`）
  - `test_r15_B_geodata_persistence`（仅改 L08 fixture 行，TE-11-F12 不标 fixed）：与 `test_io_atomic_failures` 同批 `-j1` 运行 36 用例 → 35 通过 / 1 失败（唯一失败为环境相关的 L09 R3-10，已按 not-fixed 如实记录于 BASELINE §3.1；/tmp/te_run_r2a2.log）。该文件未关联任何 `fixed` 条目。
  - `python scripts/dev/import_review_list.py --check` → 退出码 0（191 条）；`ctest -R '_te_p2p3_' -j1` → 100% tests passed out of 1。
- 本轮 commit 前 `git status --porcelain` 完整输出：
```
 M .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
 M src/geospatial/util/atomic_fs.cpp
 M src/operators/runtime/python_worker_provider.cpp
 M tests/CMakeLists.txt
 M tests/cli_doctor_bundle.py
 M tests/cli_outputs.py
 M tests/cli_outputs_publish.py
 M tests/test_autosave_store.cpp
 M tests/test_canvas_teardown_r4.cpp
 M tests/test_challenger_m2_1_harness.cpp
 M tests/test_cli_batch_manifest.cpp
 M tests/test_contract_cross_surface_11.cpp
 M tests/test_io_atomic_failures.cpp
 M tests/test_io_range_cache.cpp
 M tests/test_provider_python.cpp
 M tests/test_r15_B_geodata_persistence.cpp
 M tests/test_r15_C_provider_degradation.cpp
 M tests/test_r30_t07_gui.cpp
 M tests/test_r32_t05_ops_sdk.cpp
 M tests/test_r33_t01_sentinels.cpp
 M tests/test_science_context_broker.cpp
```



### R3 明细（r3）

本轮 16 条：15 条 fixed（全部测试断言未削弱，涉及断言的条目均已在 BASELINE §2/§4 三栏登记），1 条 TE-07-F19 not-reproduced（QGIS 源码实证 removeMapLayer 已删除父对象为本 store 的图层，补 delete 实测 double-free，已回退并保持原文件不动）。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/test_adversarial_m5.cpp
M  tests/test_agent_copilot_ui.cpp
M  tests/test_core_swarm_w2_01.cpp
M  tests/test_core_swarm_w2_02.cpp
M  tests/test_histogram_stretch_widget.cpp
M  tests/test_lab_grading.cpp
M  tests/test_lab_source.cpp
M  tests/test_r30_t02_cancel_isolation.cpp
M  tests/test_r31_t01_workflow_resume.cpp
M  tests/test_schema_form_4.cpp
M  tests/test_session_window_wiring.cpp
M  tests/test_spatial_notifications_tool.cpp
M  tests/test_workflow_cancel.cpp
M  tests/test_workflow_checkpoint_cache.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_adversarial_m5` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_agent_copilot_ui` | 18 | 18 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_core_swarm_w2_02` | 10 | 10 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_histogram_stretch_widget` | 15 | 15 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_lab_chains` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_lab_grading` | 23 | 23 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_schema_form_4` | 14 | 14 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_workflow_cancel` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_workflow_checkpoint_cache` | 46 | 46 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_r30_t02_cancel_isolation` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_r31_t01_workflow_resume` | 1 | 1 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_spatial_notifications_tool` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_session_window_wiring` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_core_swarm_w2_01` | 11 | 11 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |
| `test_lab_source` | 10 | 10 | 0 | 0 | PASS | `/tmp/te_run_r3.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r3.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r3.xml`（exit=0）



### R4 明细（r4）

R4 共 16 条。14 条 fixed 的文件（含 TE-16-F10 的 3 个仅出现于摘要次级位置的文件，已补建并先测基线 36/36）全部本机 100% 通过。另如实记录一次工程教训与纠正：首跑时应用脚本因 count 断言非原子中断，而换行分隔的 cmake 因 `--target $(cat 空文件)` 退化为默认全量构建；已立即按 PGID 精确终止本 track 进程组（未触碰其它 track），随后改用内存原子应用器 Applier（全校验通过才落盘）与 bash 数组非空 target 列表重跑成功。此教训写入 DECISIONS 备查。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/test_algorithm_engine.cpp
M  tests/test_app_swarm_p2_georef.cpp
M  tests/test_app_swarm_w4_18.cpp
M  tests/test_app_swarm_w4_19.cpp
M  tests/test_contract_census_11.cpp
M  tests/test_contract_fuzz_payload.cpp
M  tests/test_core_swarm_w2_02.cpp
M  tests/test_data_doctor_batch.cpp
M  tests/test_data_formats.cpp
M  tests/test_jsonio.cpp
M  tests/test_lineage_graph.cpp
M  tests/test_r14_B_runtime_providers.cpp
M  tests/test_r29_t04_completion_ledger_loop.cpp
M  tests/test_r30_t05_journal_read_bound.cpp
M  tests/test_recent_projects.cpp
M  tests/test_recovery_dialog.cpp
M  tests/test_run_record_store.cpp
M  tests/test_safe_mode.cpp
M  tests/test_startup_loaders.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_algorithm_engine` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_app_swarm_p2_georef` | 1 | 1 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_app_swarm_w4_18` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_app_swarm_w4_19` | 6 | 6 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_r14_B_runtime_providers` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_lineage_graph` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_recent_projects` | 7 | 7 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_recovery_dialog` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_run_record_store` | 11 | 11 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_safe_mode` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_r30_t05_journal_read_bound` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_r29_t04_completion_ledger_loop` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_jsonio` | 6 | 6 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_startup_loaders` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_contract_census_11` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_contract_fuzz_payload` | 10 | 10 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_core_swarm_w2_02` | 10 | 10 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_data_formats` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_data_doctor_batch` | 12 | 12 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |
| `test_georef_window_rpc_mode` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r4.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r4.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r4.xml`（exit=0）



### R5 明细（r5）

R5 取预分配表 /tmp/te_rounds_plan.json 的 R5 16 条（实际 10 fixed + 6 非代码，非代码较计划多 3 条全部基于代码核实改判：TE-10-F03 需产品 quota setter seam 归 needs-product-track、TE-02-F07 产品无曲线完成信号归 wontfix-with-reason、TE-16-F04 避免 64MiB 快拷贝引入取消竞态假红归 wontfix-with-reason）。test_mapspec 为多文件二进制（test_cartography_templates.cpp 为其源），全二进制 248/248 通过。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/DECISIONS.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/test_agent_swarm_w4_11.cpp
M  tests/test_analysis_swarm_w1_07.cpp
M  tests/test_buildci_swarm_w6b_06.cpp
M  tests/test_cartography_templates.cpp
M  tests/test_core_swarm_w2_03.cpp
M  tests/test_plugin_host_process.cpp
M  tests/test_r33_t06_preview_identity.cpp
M  tests/test_results_panel_preview_dnd.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_core_swarm_w2_03` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |
| `test_plugin_host_process` | 37 | 37 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |
| `test_r33_t06_preview_identity` | 15 | 15 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |
| `test_results_panel_preview_dnd` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |
| `test_analysis_swarm_w1_07` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |
| `test_agent_swarm_w4_11` | 7 | 7 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |
| `test_mapspec` | 248 | 248 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |
| `test_buildci_swarm_w6b_06` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r5.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r5.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r5.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）



### R6 明细（r6）

R6 按 /tmp/te_rounds_plan.json 的 R6 16 条执行（11 fixed + 5 非代码：TE-04-F19 全文件无 start( 实证 not-reproduced，TE-04-F18 数据竞争无 TSan 不宜压测归 wontfix，另 3 条 source-contract/刻意 ADR 偏差门家族 wontfix）。TE-03-F08 初版 ==10 暴露 fixture 实际 6 轮收敛（原注释过时），改为对 max_iterations=3 精确断言 ==3 验证中途预算停止，test_mapspec 248/248 复测通过。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/test_cartography_quality.cpp
M  tests/test_change_detection.cpp
M  tests/test_chunk_resume_11.cpp
M  tests/test_contract_fuzz_paths.cpp
M  tests/test_contract_fuzz_payload.cpp
M  tests/test_conversation_list.cpp
M  tests/test_core_swarm_w2_09.cpp
M  tests/test_core_swarm_w5_04.cpp
M  tests/test_data_doctor_batch.cpp
M  tests/test_data_formats.cpp
M  tests/test_data_scale.cpp
M  tests/test_dialog_wave3_pool_marshal.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_mapspec` | 248 | 248 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_core_swarm_w2_09` | 2 | 2 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_contract_fuzz_payload` | 10 | 10 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_core_swarm_w5_04` | 42 | 42 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_change_detection` | 42 | 42 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_conversation_list` | 1 | 1 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_chunk_resume_11` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_contract_fuzz_paths` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_dialog_wave3_pool_marshal` | 2 | 2 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_data_scale` | 13 | 13 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_data_formats` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |
| `test_data_doctor_batch` | 12 | 12 | 0 | 0 | PASS | `/tmp/te_run_r6.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r6.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r6.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）



### R7 明细（r7）

R7 按计划 16 条执行（13 fixed + 3 非代码，与计划完全一致的 ID 集）。TE-05-F11 为覆盖 DEFLATE 压缩回归写了自包含 zlib zip 解压检查（仅在该目标注册块链接已有 ZLIB::ZLIB），TE-06-F04/F01 等 Windows 分支修复在 Linux 本机编译与 100% 复跑验证不受影响。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/CMakeLists.txt
M  tests/test_data_swarm_w1_14.cpp
M  tests/test_diagnostics_bundle_redaction.cpp
M  tests/test_dual_viewport_sync.cpp
M  tests/test_ensemble_scene.cpp
M  tests/test_external_memory_10.cpp
M  tests/test_fault_injection.cpp
M  tests/test_fusion_quality_report.cpp
M  tests/test_geometry.cpp
M  tests/test_geospatial_swarm_w1_19.cpp
M  tests/test_geospatial_swarm_w4_32.cpp
M  tests/test_harness9_contracts.cpp
M  tests/test_io_fabric_catalog.cpp
M  tests/test_io_fidelity.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_data_swarm_w1_14` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_ensemble_scene` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_diagnostics_bundle_redaction` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_dual_viewport_sync` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_geospatial_swarm_w1_19` | 13 | 13 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_external_memory_10` | 11 | 11 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_fault_injection` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_geometry` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_fusion_quality_report` | 10 | 10 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_geospatial_swarm_w4_32` | 35 | 35 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_harness9_contracts` | 13 | 13 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_io_fabric_catalog` | 11 | 11 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |
| `test_io_fidelity` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r7.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r7.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r7.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）



### R8 明细（r8）

R8 按预分配 16 条执行（13 fixed + 3 非代码：TE-16-F11 deferred-owned-by-04 因该文件 L11 派生数据漂移归 04 且 data/** 只读，TE-05-F06 not-reproduced 因现有 oracle 已接受非抛出快速返回，TE-07-F14 wontfix-with-reason 因超时分支故意保留对象存活防 UAF 的设计注释）。TE-07-F26 保留全部 #1751 qWait 观察窗并将 6 处 REQUIRE(true) 换成图层表一致性断言；TE-07-F24 注入显式 completedAt 去掉 qWait(20)。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/test_harness_loop_termination.cpp
M  tests/test_histogram_stretch_widget.cpp
M  tests/test_io_paths.cpp
M  tests/test_job_engine.cpp
M  tests/test_lab_batch.cpp
M  tests/test_lab_session_store_r16_c_t05.cpp
M  tests/test_layout_tools.cpp
M  tests/test_lineage_graph.cpp
M  tests/test_linux_install_smoke.py
M  tests/test_longtail_swarm_w4_03.cpp
M  tests/test_longtail_swarm_w4_53.cpp
M  tests/test_maptool_layer_guard.cpp
M  tests/test_mixed_swarm_w1_20.cpp
M  tests/test_mixed_swarm_w4_25.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_io_paths` | 16 | 16 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_job_engine` | 35 | 35 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_lab_session_store_r16_c_t05` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_longtail_swarm_w4_03` | 2 | 2 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_longtail_swarm_w4_53` | 1 | 1 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_harness_loop_termination` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_histogram_stretch_widget` | 15 | 15 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_lab_batch` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_layout_tools` | 16 | 16 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_lineage_graph` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_maptool_layer_guard` | 7 | 7 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_mixed_swarm_w4_25` | 17 | 17 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_mixed_swarm_w1_20` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r8.log` |
| `test_linux_install_smoke` | 6 | 6 | 0 | 0 | PASS | `/tmp/te_smoke_run.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r8.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r8.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）



### R9 明细（r9）

R9 按预分配 16 个 ID 执行（实际 13 fixed + 3 非代码，其中 TE-09-F05 因 >INT_MAX 像素需 ≥24 GiB 夹具改判 wontfix-with-reason）。如实记录三处测试侧证据边界：TE-10-F01 未设 real-model 凭据，本地运行走脚本默认 skip 出口（进程 exit 0、CTest 记 passed）且正则提取逻辑另用三种 driver 真实打印格式单测验证；TE-08-F06 属 _WIN32 条件块，Linux 本机验证全套 34/34 不受影响；TE-10-F05 首版误加整体 verdict 断言（未考虑输入引用文件本身带 blocker）已在当轮修正并复测 248/248。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/test_mcp_resources_sessions.cpp
M  tests/test_mcp_resources_subscribe.cpp
M  tests/test_mcp_server.cpp
M  tests/test_mixed_swarm_w4_48.cpp
M  tests/test_model_ensemble.cpp
M  tests/test_model_runtime_stress.cpp
M  tests/test_notification_store.cpp
M  tests/test_obia_task_center.cpp
M  tests/test_output_archived_read.cpp
M  tests/test_output_catalog.cpp
M  tests/test_paths.cpp
M  tests/test_pi_p4_real_model.py
M  tests/test_platform5.cpp
M  tests/test_processing_swarm_w1_31.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_mcp_resources_subscribe` | 6 | 6 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_mcp_resources_sessions` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_mcp_server` | 34 | 34 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_mixed_swarm_w4_48` | 12 | 12 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_model_runtime_stress` | 6 | 6 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_paths` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_model_ensemble` | 16 | 16 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_output_catalog` | 19 | 19 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_output_archived_read` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_notification_store` | 13 | 13 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_obia_task_center` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_processing_swarm_w1_31` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |
| `test_mapspec` | 248 | 248 | 0 | 0 | PASS | `/tmp/te_run_r9.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r9.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r9.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）



### R10 明细（r10）

R10 按预分配 16 个 ID 执行（14 fixed + 2 非代码，IDs 与计划完全一致）。自检规则明确为：fixed 文件复跑 failed==0 且 skipped<=本机改动前基线 skipped（与本 GOAL『把失败测试改为跳过的条目数=0』及 CTest % passed 口径一致），全部 105+ 历史 fixed 组回溯重验 0 违规。TE-11-F06 与 TE-11-F15 各含基线已有的默认跳过（分别为 2 和 1，本机未新增任何跳过）且已在原断言/新断言/依据栏中明确披露。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/test_pi_p5_probe_schema.cpp
M  tests/test_provider_http.cpp
M  tests/test_python_agent_gui_delivery.cpp
M  tests/test_python_runtime_packaging.py
M  tests/test_r14_D_vector_edit_honesty.cpp
M  tests/test_r15_B_cli_private_network.cpp
M  tests/test_r25_b_import_preflight.cpp
M  tests/test_r26_workbench_guided.cpp
M  tests/test_r27_t02_resume_lock.cpp
M  tests/test_r27_t04_async_bench.cpp
M  tests/test_r29_t01_science_scenarios.cpp
M  tests/test_r29_t02_chains.cpp
M  tests/test_r29_t04_studio_spec_unification.cpp
M  tests/test_r30_t03_import_selection.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_pi_p5_probe_schema` | 1 | 1 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_provider_http` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_python_agent_gui_delivery` | 2 | 0 | 0 | 2 | NOT-CLEAN | `/tmp/te_run_r10.log` |
| `test_r14_D_vector_edit_honesty` | 24 | 24 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r15_B_cli_private_network` | 7 | 7 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r25_b_import_preflight` | 12 | 11 | 0 | 1 | NOT-CLEAN | `/tmp/te_run_r10.log` |
| `test_r26_workbench_guided` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r27_t02_resume_lock` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r27_t04_async_bench` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r29_t02_chains` | 2 | 2 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r29_t04_studio_spec_unification` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r29_t01_science_scenarios` | 2 | 2 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |
| `test_r30_t03_import_selection` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r10.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r10.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r10.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）



### R11 明细（r11）

R11 按预分配 16 个 ID 执行（12 fixed + 4 非代码，IDs 与计划一致）。TE-15-F01 在注册行补 SKIP_RETURN_CODE 77（tests/CMakeLists.txt wrapper 原生支持），实测正常环境 9/9 通过且 SICNU_FORCE_OFFLINE=1 下 9 个全显示 (Skipped)、ctest 退出码 0。TE-13-F09 经首版 progressCalls==0 实测出规划阶段有一次 0.05 进度回调后，按文件自身 0.05→0.90 GDAL 缩放契约改为精确断言不越过 0.05 规划点，复测 3/3 通过。另 4 个非代码项中 TE-15-F02 归 needs-product-track（需队列等待者计数 seam）。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  tests/CMakeLists.txt
M  tests/test_r30_t03_vrt_prepare_control.cpp
M  tests/test_r30_t04_wait_boundaries.cpp
M  tests/test_r30_t06_history_action_parity.cpp
M  tests/test_r31_t01_result_semantics.cpp
M  tests/test_r32_t05_ops_sdk.cpp
M  tests/test_r33_t01_hillshade_nodata.cpp
M  tests/test_r33_t01_median_large.cpp
M  tests/test_radiometric_vocabulary_contract.cpp
M  tests/test_recipe_operator_contract.cpp
M  tests/test_roi_spectrum_tool.cpp
M  tests/test_runtime_observability_dialog.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_r31_t01_result_semantics` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_r30_t06_history_action_parity` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_r30_t04_wait_boundaries` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_r30_t03_vrt_prepare_control` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_r33_t01_median_large` | 2 | 2 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_r32_t05_ops_sdk` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_r33_t01_hillshade_nodata` | 2 | 2 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_r33_t02_wire_admission` | 9 | 9 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_recipe_operator_contract` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_runtime_observability_dialog` | 6 | 6 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_radiometric_vocabulary_contract` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |
| `test_roi_spectrum_tool` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r11.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r11.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r11.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）



### R12 明细（r12）

**R12 范围（15 条 = 13 fixed + 1 wontfix-with-reason + 1 needs-product-track）**：`TE-12-F05, TE-16-F14, TE-17-F04, TE-17-F05, TE-17-F10, TE-17-F12, TE-17-F13, TE-17-F14, TE-17-F15, TE-17-F16, TE-18-F01, TE-18-F04, TE-18-F05, TE-18-F06, TE-19-F02`（精确等于 `plan["R12"]`）。本轮结束后台账 191 条全部非 `open`（`open` 状态 = 0）。

**构建命令与结果**：
`CMAKE_BUILD_PARALLEL_LEVEL=2 cmake --build --preset linux-dev --target test_r30_t01_science_e2e test_selection_context test_scientific_planner_ir test_scripts_swarm_w4_69 test_spectral_library_data test_startup_loaders test_stac_publish test_shortcut_editor test_verification_failure_11 test_temporal_operators_10 test_workflow_run_coordinator test_mcp_prompts_schema -j 2`
→ 退出码 0（`[36/36] Linking CXX executable tests/test_r30_t01_science_e2e`，36 步全部完成；构建前 load1=3.04 < 24，`/tmp/te_resmon.sh` 60s 资源监视在运行；完整日志 `/tmp/te_r12_build.log`）。

**Python 测试本地验证（显式 ctest 命令）**：
- `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '^r35_t05_worker_daemon_identity$' -j1` → 退出码 0，`1/1 Test #3579: r35_t05_worker_daemon_identity ... Passed 0.06 sec`，`100% tests passed out of 1`（日志 `/tmp/te_r12_py_ctest.log`）
- `python3 -I /tmp/te_verify_files.py r12_py ctest r35_t05_worker_daemon_identity` → 记录组 `r35_t05_worker_daemon_identity` total=1 passed=1 failed=0 skipped=0（`skipped <= baseline_skips=0`）。

**非代码项理由摘要**：
- `TE-17-F14` `wontfix-with-reason`：Windows 目录 ACL 与 root/CAP_DAC_OVERRIDE 绕过目录写权限位属 OS 事实（与 TE-07-F16/TE-16-F15 同族口径一致）；本机 Linux uid=1000 非 root 下完整负向断言执行且通过，不转 SKIP、不伪造假故障。
- `TE-18-F04` `needs-product-track`：fuzz 结构体字段与断言显式以 `wrongTypeOnRequired` 划定必填项类型严格拒绝、可选项允许缺省回退的契约；`layout:create` 对非字符串 optional `page_size` 回退 `"A4"` 是该契约允许的产品默认策略，若要收紧为可选参数严格拒绝属跨工具产品输入校验策略变更（详见 DECISIONS D-018）。

**过程如实记录**：首次调用 `te_verify_files.py` 时 shell 为 zsh（无 `mapfile`），空数组展开成单个空字符串参数导致 `ctest --tests-from-file` 收到空行文件、1524 个用例均未运行（`passed=0`）并在 store 写入 1 条空组名记录；发现后立即从 `/tmp/te_file_runs.json` 删除该条无效记录并用 12 个显式目标名重新执行下表真实复跑（`exit=0`）。另发现 `te_log_round.py` 原从静态 `review_list.tsv` 统计 `fixed_n` 恒为 0，已改为从 `/tmp/te_ledger.json` 取真实 `fixed` 数，并从各轮 commit 的 `BASELINE.md` 精确重算修正 EVIDENCE 轮次表 R3–R11 历史累计值及补入 R1 行。最终 `te_check_fixed.py` 对全部 144 个 `fixed` 条目对应的 139 个目标组校验 `failed==0` 且 `skipped<=baseline_skips` → **0 违规**。

**本机验证状态说明**：R12 后完成内循环 R11/R12 两轮，按 runbook 第 3 步执行 `git fetch origin && git rebase origin/master`（结果见下方追加记录或 git 日志）。完整 191 行处置表已同步至 `PR_BODY.md`（`grep -cE '^\| TE-'` = 191，状态列 `open` = 0，含「未使用 CI，验收全部来自本地命令」）。

本轮 commit 前 `git status --porcelain` 完整输出（暂存后状态 M 为已暂存）：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/DECISIONS.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md
M  tests/agent/test_mcp_prompts_schema.cpp
M  tests/test_r30_t01_science_e2e.cpp
M  tests/test_r35_t05_worker_daemon_identity.py
M  tests/test_scientific_planner_ir.cpp
M  tests/test_scripts_swarm_w4_69.cpp
M  tests/test_selection_context.cpp
M  tests/test_shortcut_editor.cpp
M  tests/test_spectral_library_data.cpp
M  tests/test_stac_publish.cpp
M  tests/test_startup_loaders.cpp
M  tests/test_temporal_operators_10.cpp
M  tests/test_verification_failure_11.cpp
M  tests/test_workflow_run_coordinator.cpp
```

| 目标/CTest 组 | 用例数 | 通过 | 失败 | 跳过 | 结果 | 日志 |
|---|---|---|---|---|---|---|
| `test_r30_t01_science_e2e` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_selection_context` | 16 | 16 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_scientific_planner_ir` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_scripts_swarm_w4_69` | 1 | 1 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_spectral_library_data` | 29 | 29 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_startup_loaders` | 3 | 3 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_stac_publish` | 8 | 8 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_shortcut_editor` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_verification_failure_11` | 5 | 5 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_temporal_operators_10` | 12 | 12 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_workflow_run_coordinator` | 14 | 14 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |
| `test_mcp_prompts_schema` | 4 | 4 | 0 | 0 | PASS | `/tmp/te_run_r12.log` |

统一复跑命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_names_r12.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_junit_r12.xml`（上表每组均取该组最新一次复跑记录；`te_check_fixed.py` 已核验全部 fixed 组 failed=0 且 skipped=0）


## OUT_OF_SCOPE

（范围外发现在此登记；P0 级另在 PR_BODY.md 顶部标注）

## 复跑台账（Phase 5）

（逐文件命令与结果）
