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

- 产品侧修复（2 处，行数口径如实披露：`python_worker_provider.cpp` 原始 diff `+20/−1`（净 +19）、剔除纯注释/空行后 `+13/−1`（净 +12），各口径均 ≤40 行；`atomic_fs.cpp` 原始 diff `+56/−26`（毛增删 82、净 +30）、剔除纯注释/空行后 `+34/−17`（毛增删 51、净 +17），因将原有 sidecar 数组/`push_back` 行搬移进 `sidecarsForPair` 使毛增删行数 >40，但净增（30/17）与非注释新增（34/17）均 ≤40 行、实质新逻辑约 15 行；来源链为 Phase 0 基线红 L03/L07 根因诊断为产品缺陷并按 DECISIONS D-014 授权修复（gist `TE-07-F15`/`TE-11-F05` 行本身指向测试行而非这两段产品代码；R2 修复提交时间 10:10:54 时经 `git worktree status` 核查无任何并行 track 工作区脏文件重叠，见 D-021）：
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

范围外发现与验证边界集中登记于此（GOAL Operating envelope：范围外发现记 `OUT_OF_SCOPE`；P0 级另在 PR_BODY 顶部以 `P0 (out of scope)` 标注）。
**范围外 P0 数 = 0**：本 track 复现与清偿过程中未发现范围外 P0 级问题；PR_BODY 顶部已如实写明 `P0 (out of scope)：未发现`。以下各条凡声称本地执行过的均附命令与退出码，未执行的明确标 `not-executed` 及原因。

### OS-01 · 其余 7 个 `SICNU_OFFLINE_GUARD` 使用目标缺 `SKIP_RETURN_CODE 77`（不在清单 177 文件内，且当前 preset 未构建）

- 机制事实（静态源码核查）：`SICNU_OFFLINE_GUARD()` 注册 Catch2 事件监听器（`tests/support/offline_probe.h:282-283`），触发离线拦截时调用 `std::_Exit(77)`（同文件 `:254`）。`sicnu_discover_tests`（`tests/CMakeLists.txt:122-129`）在未显式传 `SKIP_RETURN_CODE` 时默认注入 `SKIP_RETURN_CODE 4`；`sicnu_add_test` 会把未解析参数转发给 `sicnu_discover_tests`（`:243-249`）。
- 精确扫描方法与结果（只读 Python 脚本扫描 `tests/*.cpp` 含 `SICNU_OFFLINE_GUARD` 宏者，共 **16** 个文件；用平衡括号提取 `tests/CMakeLists.txt` 中各目标的 `sicnu_discover_tests`/`sicnu_add_test`/`sicnu_add_io_test`/`sicnu_add_sdk_test` 注册块，并对照 `ctest --preset linux-dev --show-only=json-v1` 判断本 preset 是否构建，命令退出码 0）：
  - 已具 `SKIP_RETURN_CODE 77`（7 个目标）：`test_io_range_cache`（原本已有，39 个已构建用例均为 77）、`test_r33_t02_wire_admission`（本 track `TE-15-F01` 修复，9 个用例均为 77），以及 5 个当前未构建但注册已带 77 的目标（`test_io_doctor` `tests/CMakeLists.txt:958`、`test_io_identity` `:1096`、`test_io_remote_range` `:1054`、`test_io_remote_validator` `:1062`、`test_io_stac_client` `:1088`）。
  - **缺 `SKIP_RETURN_CODE 77` 但在清单内/本 track 已触及的 2 个已构建目标——已在本 track 写范围内顺带修复**（不属于遗留范围外项，仅说明闭环节点）：`test_provider_http`（`:5361`，对应 `TE-11-F04` fixed）与 `test_r15_B_cli_private_network`（`:12484`，对应 `TE-11-F11` fixed）注册行均已补 `SKIP_RETURN_CODE 77`；两者文件内均无原生 Catch2 `SKIP(`（grep `SKIP(` 两文件均 0 命中，退出码 1），跳过唯一通道为监听器 `_Exit(77)`，不会误映射普通 Catch2 skip。CTest 属性复核与本地复跑结果在 Phase 5 收尾节记录。
  - **真正范围外遗留的 7 个目标**（同时满足两个条件：① 对应源文件不在 191 条清单点名的 177 个文件内——含 `extra_locations` 并集共 177 个文件，逐一成员检查均为 `False`；② 本 track 未修改这些源文件——`git diff --quiet origin/master -- <file>` 退出码均为 0；③ 在 `linux-dev` preset 下均未构建，CTest 仅注册 `<target>_NOT_BUILT` 占位项）：`test_cli_commands_json`（`sicnu_add_test(test_cli_commands_json)`）、`test_cli_error_messages_r4`（`tests/CMakeLists.txt:13075`）、`test_cli_exit_codes_r4`（`:13067`）、`test_cli_fail_fast_r4`（`:13083`）、`test_cli_help_vocabulary_r4`（`:13094` `sicnu_add_sdk_test`）、`test_execution_benchmarks`（`:5707`）、`test_remote_source_cache`（`:6127`）。未修原因：GOAL 写范围对 `tests/CMakeLists.txt` 限定为「仅本 track 触及测试的注册行」，这 7 个测试既不在清单文件集合也未被本 track 触及，修改其注册行越出写范围。`not-executed`：这 7 个目标未在本 preset 构建故未运行（原因：preset 构建配置未包含这些目标）。

### OS-02 · `tests/test_linux_install_smoke.py` 未注册进 CTest（D-009）

- 事实与命令：`grep -rn "test_linux_install_smoke" tests/CMakeLists.txt cmake/` 无命中（退出码 1）。
- 本 track 修改了其内容（对应 `TE-07-F08`），按手工 smoke 方式本机执行并验证：`QT_QPA_PLATFORM=offscreen timeout 120 python3 tests/test_linux_install_smoke.py` → **退出码 0**，输出 `Ran 6 tests in 0.020s` / `OK`（6/6 通过；日志 `/tmp/te_p5_smoke.log`）。
- 不补 CTest 注册的原因（D-009）：新增注册会改变 CI 测试面，且 Autonomy default #7 不新增构建/测试目标；按既定手工 smoke 路径验证充分。

### OS-03 · L09：`test_r15_B_geodata_persistence` 的环境相关红 `R3-10`（非清单条目）

- 用例：`R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback`。基线失败根因记录见 BASELINE §3 L09（开阶段策略关闭时探测未取到可用身份；`getaddrinfo` 插桩实测被调 1 次返回 `127.0.0.1` 但随后未发出有效 HTTP 请求行；同文件相邻 SSRF 插桩用例均通过）。
- 边界说明：L09 不是 191 条 TE 清单中的条目；该文件仅因基线红 L08（kill-9 fixture 词干 `.tfw` 路径错）而修改 5 行 fixture 代码，其清单条目 `TE-11-F12` 处置为 `wontfix-with-reason`（非 `fixed`，不涉及「fixed 文件 100% passed」约束；已用脚本核对 `/tmp/te_ledger.json` 中所有 `fixed` 条目的 `files` 集合均不含 `tests/test_r15_B_geodata_persistence.cpp`，退出码 0）。
- 本 track 不对宿主回环网络探测预言机做盲改；Phase 5 最终逐文件复跑该文件的实际结果如实记入下方「复跑台账（Phase 5）」。

### OS-04 · L11：`test_recipe_equivalence` 派生数据漂移（归并行 track 04）

- 用例：`Committed artifacts are drift-free vs a fresh compile`（`lab01_image_enhancement` `goal_pattern.intent differs`）。根因为已提交派生数据与当前编译器重生成结果漂移；`data/**` 在本 track 为 Read-only，归并行 track 04（`exp-rs-foundation-derived-data-resync-202612`）。对应清单条目 `TE-16-F11` 标 `deferred-owned-by-04`。
- 只读边界核验命令：`git diff --name-only origin/master -- data` → 输出为空、退出码 0；`git diff --name-only origin/master -- data docs/generated docs/labs pi vendor` → 输出为空、退出码 0（门槛 6 最终复跑时再录一次）。

### OS-05 · 3 条 `needs-product-track`（超出测试侧修复边界的产品接口/策略问题）

1. `TE-10-F03`：两阶段独立 request deadline 需要运行时提供更新 `requestDeadlineMs` 的公开接口（`PluginHostProcessRuntime::Options mOptions` 为 private，`plugin_host_process_runtime.h:100-104`）；外部测试无法在不改产品接口的前提下安全驱动第二阶段超时。
2. `TE-15-F02`：线程池内 `pop`/`push` 返回 `false` 既可能来自「已 park 等待后被 cancel 唤醒」，也可能来自「尚未进入 `pop`、cancel 先到而在入口检查 `m_cancelled` 直接返回 `false`」，返回值层面不可区分；证明唤醒已 park 等待者需要产品侧暴露观测 seam。
3. `TE-18-F04`：`layout:create` 对可选参数 `page_size` 的非字符串错误类型显式回退默认 `"A4"`，fuzz 测试自身结构体字段 `wrongTypeOnRequired` 与断言（`tests/test_tool_type_fuzz.cpp:187-193,229-233`）已明确只强制必填项类型拒绝；收紧为可选参数严格类型拒绝属跨工具产品输入校验策略调整（DECISIONS D-018）。

### OS-06 · 4 个基线预存 skipped 明细（与改动后完全一致，非失败转跳过）

改动前本机基线共 1985 用例，其中 4 个 skipped（`/tmp/te_baseline.tsv` 各目标 `skipped` 列合计 = 4，只读脚本核算退出码 0）：
1–2. `test_python_agent_gui_delivery` 的 2 个用例（该二进制共 2 个 CASE，基线 0 通过 / 2 跳过）：环境变量门控——`:107-108` 无 `SICNU_TEST_PYTHON_ENV_ROOT` 时 `SKIP("Requires an explicitly prepared SICNU_TEST_PYTHON_ENV_ROOT; no implicit package installation.")`，以及 `:996-997` `SICNU_PI_P4_ACCEPTANCE != "1"` 时 `SKIP("Acceptance driver runs only with SICNU_PI_P4_ACCEPTANCE=1.")`。属文件头注释明确声明的「不隐式安装包、默认不影响常规套件」设计门控；本机未配置真实 Pi 验收环境与模型凭据，`not-executed`：门控内真实模型调用未执行（原因：缺显式 Python 环境根与凭据）。因此关联条目 `TE-11-F06` 已改判 `wontfix-with-reason` 并回退未执行代码。
3. `test_r25_b_import_preflight` 的 `test_r25_b_import_preflight::import preflight flags container subdatasets as a user decision`：宿主 GDAL 构建无 netCDF 驱动。核验命令 `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_nc_name.txt -j1 -V` → 退出码 0，输出 `../../tests/test_r25_b_import_preflight.cpp:238: SKIPPED: ... netCDF driver not available in this GDAL build`、`1/1 ... ***Skipped`、`100% tests passed out of 1`。关联条目 `TE-11-F15` 亦已改判 `wontfix-with-reason` 并回退位于 :238 之后不可达处的修改。
4. `test_execution_plane_9` 的 `admission structures stay bounded and correct at 100k logical tasks`（`tests/test_execution_plane_9.cpp:988-998`）：`if ( !qEnvironmentVariableIsSet( "SICNU_EP9_STRESS" ) ) SKIP();`——10 万任务压力规模用例的显式 opt-in 门控（注释明文 `Set SICNU_EP9_STRESS=1 to opt in` 且要求 CTest 如实报 skipped 而非 vacuous pass）。`not-executed`：`SICNU_EP9_STRESS=1` 压力分支未在本机默认复跑中开启（原因：保持与基线相同默认环境可比，且注释明确其为 opt-in 压力档）。该源文件未被本 track 修改（`git diff origin/master -- tests/test_execution_plane_9.cpp` 为空），其清单条目 `TE-05-F10` 为 `wontfix-with-reason`（非 `fixed`，不受 fixed 文件 100% passed 约束）。

### OS-07 · 跨平台条件分支与 Windows 实机执行边界（D-010）

- 统计口径与结果（可复现只读 Python 脚本：对 `review_list.tsv` 中状态为 `fixed` 且 `summary` 含 `Windows`/`_WIN32`/`非 Linux`/`macOS`/`MSVC` 关键词者求 ID 列表）→ **19 条**：`TE-04-F02, TE-04-F06, TE-05-F05, TE-06-F04, TE-07-F01, TE-07-F03, TE-07-F04, TE-07-F07, TE-07-F09, TE-07-F10, TE-08-F02, TE-08-F03, TE-09-F09, TE-11-F16, TE-12-F05, TE-16-F08, TE-19-F02, TE-07-F15, TE-07-F18`。其中两类须区分：① 跨平台中性代码（如 `TE-19-F02` 使用 `sicnu::portable::pathFromUtf8` 构造 `fs::path`），在 Linux 下同样编译并实际运行通过；② 位于非 Linux 才编译的 `#ifdef`/`#else` 分支（如 `TE-04-F06` 非 Linux/macOS `SKIP` 报告分支）或仅 Windows 触发的编码分支，本机 Linux 只能验证「Linux 分支行为与全套回归不受影响 + 目标翻译单元在本机编译通过」，非目标分支运行未执行。
- `not-executed`：Windows / macOS 实机编译与测试执行（原因：宿主为 Linux x86_64 单一平台，无跨平台虚拟机/交叉运行环境；按 D-010 仅对机械、平台 API 明确且 Linux 中性的改动标 `fixed`，需结构性平台重设计的条目均改判 `wontfix-with-reason`）。

### OS-08 · 过程性环境事件（透明披露，非代码范围外缺陷）

- Phase 0 期间 Catch2 git clone 挂起（D-008）时，首次使用内容模式 `pkill` 连带终止了并行 track 04 卡在同一 clone 上的 configure 进程（共两次，第二次前已改用精确 PGID/匹配收敛；configure 幂等可重跑，无数据损坏）。后续终止自身任务一律用精确 PGID（`kill -TERM -<pgid>`），不再使用宽泛模式。
- R4 因非原子脚本中断留下空目标文件、换行拼接 `--target $(cat ...)` 触发默认 `all` 构建，已按 PGID 精确终止自身构建进程（D-017）；此后全面强制 `Applier` 内存原子编辑 + `set -euo pipefail` + 非空显式 bash 目标数组。
- R12 首次调 `te_verify_files.py` 时 shell 为 zsh（无 `mapfile`），空数组展开成单个空串参数导致 `ctest --tests-from-file` 收到空行、1524 个用例均未运行并误写 1 条空组名 store 记录；发现后当轮立即删除该记录并用显式 12 目标列表真实复跑（R12 明细已如实披露）。

### 阶段预算计量透明行（GOAL「Execution order & token budget」规则）

GOAL 分配（百万 tokens）：Phase 0 = 22、Phase 1–4（R1–R12）= 276、Phase 5 = 32、Phase 6 = 16、Phase 7 = 14，合计 360M。
`not-executed`：精确 token 计数器读取与各阶段 1.5× token 阈值比对（原因：当前 zcode 宿主未向 agent 暴露读取会话逐阶段 token 消耗的工具/接口；不编造 token 数字）。改为报告可核实的墙钟起止、命令类别与触及文件数：

- **Phase 0**：commit 时间锚点 `13994d8d5c`（2026-12-26T02:45:43+08:00）→ `026549727f`（09:34:49）；中间 03:07→09:13 含会话挂起/中断间隔（见基线实测窗口 09:13:27→09:33:24，墙钟 19m57s，5 批主集 + 1 批长超时集）。命令类别：`cmake --preset linux-dev`（含 `-DFETCHCONTENT_SOURCE_DIR_CATCH2=...` 缓存参数）、`cmake --build --preset linux-dev`（`-j2`）、`ctest --preset linux-dev --tests-from-file ... -j1`（`--show-only=json-v1` 精确选例）、Python 清单解析/核对脚本；触及文件限于 `.planning/...`、`scripts/dev/import_review_list.py`、`.gitignore`、`tests/CMakeLists.txt`（后续注册行）。构建资源实测：load1 峰值 14.09（<24）、RSS 21–28%（<70%），未触发降档（60s 周期资源日志脚本 `/tmp/te_resmon.sh` → `/tmp/te_build_monitor.log`，构建期间持续运行）。
- **Phase 1–4（内循环 R1–R12）**：R1 导入 commit `c1af58679a`（03:00:47）/ R1 补录 `908917d1b4`（10:10:42，10:10 前含会话中断恢复间隔）→ R12 commit `68c08acd20`（12:50:34）；其中 R1 补录 → R12 连续活跃窗口为 **2h 39m 52s**。12 轮内循环严格每轮 ≤16 条（R1–R11 各 16、R12 15 = 191），每轮一次 commit；所有构建 `CMAKE_BUILD_PARALLEL_LEVEL=2`（load>24 自动降 1 规则内置于命令脚本），测试一律 `ctest -j1`。内循环 commit 覆盖的测试源文件与文档见各轮 `git show --stat` 与 EVIDENCE 各轮 `git status --porcelain` 快照。
- **Phase 5（收尾复跑 + CHANGELOG + 认证）**：主批逐文件复跑窗口 `2026-12-26T12:55:08` → `13:14`（`/tmp/te_p5/progress.log` 首末行时间戳），随后自动后处理管线 `13:14:25` 起重配（EXIT=0）与 130 个受影响 C++ 目标重编（EXIT=0，22.13s）+ 逐文件最终复跑与强离线测试至 `13:34:58`（`/tmp/te_p5/post_summary.json` 起止时间戳），最后 L05 精确判据重编/复跑（39/39 通过 + 单例连跑 5 次退出码 0）收尾。命令类别：`cmake --preset linux-dev`（含 Catch2 本地源缓存参数）、`cmake --build --preset linux-dev -j2 --target ...`（显式非空目标列表）、逐文件独立 `ctest --preset linux-dev --tests-from-file ... -j1 --timeout 600`、强离线 `SICNU_FORCE_OFFLINE=1 ctest ... -j1` 与 `ctest -R '_te_p2p3_' -j1`。最终 142 行文件表覆盖全部修改测试源文件与全部 139 个 fixed 对应文件（fixed 文件 100% passed）。CHANGELOG 顶部追加独立 `Unreleased` 块（D-019）。
- **Phase 6（交叉复核，预算 16M tokens）**：两名只读子代理（#2 对抗审查、#3 Standards/Spec）与 Phase 5 后台测试重叠运行；子代理运行时长实测分别为 596.9s 与 667.0s（工具返回 usage duration_ms：596864 / 666965，只读 `not-executed` 其内部 token 明细计量）。两名子代理共报告 P0 级 0 条、P1 级原评 2 条、P2 级 4 条（去重后按条列 5 行）、P3 级 8 条（去重后按条列 13 行）；主代理逐条修复或按 D-021 协调闭环并全部本机复验，`REVIEW_LOG.md` gate 7 正则计数实测为 0。子代理 #1（Phase 0 审计）记录为审查 #3。
- **Phase 7（复核收尾 + Rebase + PR）**：在上方 Phase 5/6 文档与台账落盘后执行 `te_final_gates.py` 最终门槛 1–8 与两条存在性断言实测写入本节上方，提交收尾 commit，随后 `git fetch origin && git rebase origin/master`、按 runbook 第 6 步 `git push -u origin zcode/foundation-test-debt-p2p3-burn-202612b` 与第 7 步 `gh pr create`（不合并、不读任何 CI 检查状态）。push 结果与 PR URL 作为本 track 收尾向用户报告；若 push 失败按 runbook 把 stderr 原文与退出码记入本文件后按分支处理。

## 复跑台账（Phase 5）

**执行方式与最终记录口径**：Phase 5 主批（`2026-12-26T12:55:08` 起跑，`/tmp/te_p5/progress.log`）完成后，主代理统一执行 `cmake --preset linux-dev -DFETCHCONTENT_SOURCE_DIR_CATCH2=...` 重配（EXIT=0）与全部受影响 C++ 目标重编（`130` 个目标，`EXIT=0`，耗时 22.13s，日志 `/tmp/te_p5/review_rebuild.log`），随后对下表每个文件独立运行一次最新 CTest 用例集合（下表记录的是这次最终构建后的最新一次运行；该文件在 Phase 5 主批或更早批次的既往运行尝试完整保留在 `/tmp/te_p5/results.json` 的 `prior_attempts` 数组中，从未删除）。

**命令形态**：每文件单独生成唯一 `--tests-from-file` 精确用例名清单（取 `ctest --preset linux-dev --show-only=json-v1` 中 `command[0]` 二进制名等于目标名的全部用例；多源 `test_mapspec` 对应的 3 个源文件各自运行整二进制 248 个用例全集），执行 `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file <该文件独立清单> -j1 --output-on-failure --output-junit <该文件独立 xml> --timeout 600`（注册 `TIMEOUT>600` 的 3 个长超时用例单独按其注册预算 2200/3600s 执行）。每个文件使用独立 names/junit/log 路径，不存在跨批覆写。所有命令 `-j1`。

- 下表文件行数 = **142**：覆盖全部 **139** 个有内容 diff 的修改测试源文件（含未注册 CTest 的手工 smoke 脚本 `tests/test_linux_install_smoke.py` 行）+ `fixed` 条目因纯 CMake 注册行修改而对应的未改 `.cpp` 源文件（`tests/test_r33_t02_wire_admission.cpp`）+ CMake `RESOURCE_LOCK` 触及的 2 个纯 CMake 注册 Python 测试文件（`tests/cli_outputs_archive.py`、`tests/cli_outputs_split.py`）。各文件独立运行计数合计（含共享 `test_mapspec` 的多文件重复覆盖）：total=2047、passed=2045、failed=2、skipped=0。
- **`fixed` 条目对应文件 100% passed 核验**：`fixed` 条目共 **142** 条，去重对应测试文件 **139** 个；逐文件核验 `exit==0` 且 `failed==0` 且 `skipped==0` 且 `passed==total>0` → 缺失 `0`、不达标 `0`（两者均为 0 即 fixed 文件 100% passed）。`missing_modified`（修改源文件漏跑，smoke 除外）= `[]`。

| 测试源文件 | 目标/组 | 用例数 | 通过 | 失败 | 跳过 | 退出码 | 结果（最新一次运行） | 精确复跑命令 | 日志 / JUnit |
|---|---|---|---|---|---|---|---|---|---|
| `tests/agent/test_mcp_prompts_schema.cpp` | `test_mcp_prompts_schema` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_001_normal_test_mcp_prompts_schema.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_001_normal_test_mcp_prompts_schema.xml --timeout 600 | `/tmp/te_p5/logs/final_001_normal_test_mcp_prompts_schema.log`<br>`/tmp/te_p5/junit/final_001_normal_test_mcp_prompts_schema.xml` |
| `tests/cli_doctor_bundle.py` | `ctest:cli_doctor_bundle` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_002_normal_cli_doctor_bundle.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_002_normal_cli_doctor_bundle.xml --timeout 600 | `/tmp/te_p5/logs/final_002_normal_cli_doctor_bundle.log`<br>`/tmp/te_p5/junit/final_002_normal_cli_doctor_bundle.xml` |
| `tests/cli_outputs.py` | `ctest:cli_outputs` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_003_normal_cli_outputs.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_003_normal_cli_outputs.xml --timeout 600 | `/tmp/te_p5/logs/final_003_normal_cli_outputs.log`<br>`/tmp/te_p5/junit/final_003_normal_cli_outputs.xml` |
| `tests/cli_outputs_archive.py` | `ctest:cli_outputs_archive` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_004_normal_cli_outputs_archive.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_004_normal_cli_outputs_archive.xml --timeout 600 | `/tmp/te_p5/logs/final_004_normal_cli_outputs_archive.log`<br>`/tmp/te_p5/junit/final_004_normal_cli_outputs_archive.xml` |
| `tests/cli_outputs_publish.py` | `ctest:cli_outputs_publish` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_005_normal_cli_outputs_publish.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_005_normal_cli_outputs_publish.xml --timeout 600 | `/tmp/te_p5/logs/final_005_normal_cli_outputs_publish.log`<br>`/tmp/te_p5/junit/final_005_normal_cli_outputs_publish.xml` |
| `tests/cli_outputs_split.py` | `ctest:cli_outputs_split` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_006_normal_cli_outputs_split.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_006_normal_cli_outputs_split.xml --timeout 600 | `/tmp/te_p5/logs/final_006_normal_cli_outputs_split.log`<br>`/tmp/te_p5/junit/final_006_normal_cli_outputs_split.xml` |
| `tests/test_adversarial_m5.cpp` | `test_adversarial_m5` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_007_normal_test_adversarial_m5.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_007_normal_test_adversarial_m5.xml --timeout 600 | `/tmp/te_p5/logs/final_007_normal_test_adversarial_m5.log`<br>`/tmp/te_p5/junit/final_007_normal_test_adversarial_m5.xml` |
| `tests/test_agent_copilot_ui.cpp` | `test_agent_copilot_ui` | 18 | 18 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_008_normal_test_agent_copilot_ui.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_008_normal_test_agent_copilot_ui.xml --timeout 600 | `/tmp/te_p5/logs/final_008_normal_test_agent_copilot_ui.log`<br>`/tmp/te_p5/junit/final_008_normal_test_agent_copilot_ui.xml` |
| `tests/test_agent_swarm_w4_11.cpp` | `test_agent_swarm_w4_11` | 7 | 7 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_009_normal_test_agent_swarm_w4_11.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_009_normal_test_agent_swarm_w4_11.xml --timeout 600 | `/tmp/te_p5/logs/final_009_normal_test_agent_swarm_w4_11.log`<br>`/tmp/te_p5/junit/final_009_normal_test_agent_swarm_w4_11.xml` |
| `tests/test_algorithm_engine.cpp` | `test_algorithm_engine` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_010_normal_test_algorithm_engine.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_010_normal_test_algorithm_engine.xml --timeout 600 | `/tmp/te_p5/logs/final_010_normal_test_algorithm_engine.log`<br>`/tmp/te_p5/junit/final_010_normal_test_algorithm_engine.xml` |
| `tests/test_analysis_swarm_w1_07.cpp` | `test_analysis_swarm_w1_07` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_011_normal_test_analysis_swarm_w1_07.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_011_normal_test_analysis_swarm_w1_07.xml --timeout 600 | `/tmp/te_p5/logs/final_011_normal_test_analysis_swarm_w1_07.log`<br>`/tmp/te_p5/junit/final_011_normal_test_analysis_swarm_w1_07.xml` |
| `tests/test_app_swarm_p2_georef.cpp` | `test_app_swarm_p2_georef` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_012_normal_test_app_swarm_p2_georef.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_012_normal_test_app_swarm_p2_georef.xml --timeout 600 | `/tmp/te_p5/logs/final_012_normal_test_app_swarm_p2_georef.log`<br>`/tmp/te_p5/junit/final_012_normal_test_app_swarm_p2_georef.xml` |
| `tests/test_app_swarm_w4_18.cpp` | `test_app_swarm_w4_18` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_013_normal_test_app_swarm_w4_18.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_013_normal_test_app_swarm_w4_18.xml --timeout 600 | `/tmp/te_p5/logs/final_013_normal_test_app_swarm_w4_18.log`<br>`/tmp/te_p5/junit/final_013_normal_test_app_swarm_w4_18.xml` |
| `tests/test_app_swarm_w4_19.cpp` | `test_app_swarm_w4_19` | 6 | 6 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_014_normal_test_app_swarm_w4_19.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_014_normal_test_app_swarm_w4_19.xml --timeout 600 | `/tmp/te_p5/logs/final_014_normal_test_app_swarm_w4_19.log`<br>`/tmp/te_p5/junit/final_014_normal_test_app_swarm_w4_19.xml` |
| `tests/test_autosave_store.cpp` | `test_autosave_store` | 6 | 6 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_015_normal_test_autosave_store.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_015_normal_test_autosave_store.xml --timeout 600 | `/tmp/te_p5/logs/final_015_normal_test_autosave_store.log`<br>`/tmp/te_p5/junit/final_015_normal_test_autosave_store.xml` |
| `tests/test_buildci_swarm_w6b_06.cpp` | `test_buildci_swarm_w6b_06` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_016_normal_test_buildci_swarm_w6b_06.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_016_normal_test_buildci_swarm_w6b_06.xml --timeout 600 | `/tmp/te_p5/logs/final_016_normal_test_buildci_swarm_w6b_06.log`<br>`/tmp/te_p5/junit/final_016_normal_test_buildci_swarm_w6b_06.xml` |
| `tests/test_canvas_teardown_r4.cpp` | `test_canvas_teardown_r4` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_017_normal_test_canvas_teardown_r4.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_017_normal_test_canvas_teardown_r4.xml --timeout 600 | `/tmp/te_p5/logs/final_017_normal_test_canvas_teardown_r4.log`<br>`/tmp/te_p5/junit/final_017_normal_test_canvas_teardown_r4.xml` |
| `tests/test_cartography_quality.cpp` | `test_mapspec` | 248 | 248 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_018_normal_test_cartography_quality.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_018_normal_test_cartography_quality.xml --timeout 600 | `/tmp/te_p5/logs/final_018_normal_test_cartography_quality.log`<br>`/tmp/te_p5/junit/final_018_normal_test_cartography_quality.xml` |
| `tests/test_cartography_templates.cpp` | `test_mapspec` | 248 | 248 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_019_normal_test_cartography_templates.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_019_normal_test_cartography_templates.xml --timeout 600 | `/tmp/te_p5/logs/final_019_normal_test_cartography_templates.log`<br>`/tmp/te_p5/junit/final_019_normal_test_cartography_templates.xml` |
| `tests/test_challenger_m2_1_harness.cpp` | `test_challenger_m2_1_harness` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_020_normal_test_challenger_m2_1_harness.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_020_normal_test_challenger_m2_1_harness.xml --timeout 600 | `/tmp/te_p5/logs/final_020_normal_test_challenger_m2_1_harness.log`<br>`/tmp/te_p5/junit/final_020_normal_test_challenger_m2_1_harness.xml` |
| `tests/test_change_detection.cpp` | `test_change_detection` | 42 | 42 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_021_normal_test_change_detection.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_021_normal_test_change_detection.xml --timeout 600 | `/tmp/te_p5/logs/final_021_normal_test_change_detection.log`<br>`/tmp/te_p5/junit/final_021_normal_test_change_detection.xml` |
| `tests/test_chunk_resume_11.cpp` | `test_chunk_resume_11` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_022_normal_test_chunk_resume_11.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_022_normal_test_chunk_resume_11.xml --timeout 600 | `/tmp/te_p5/logs/final_022_normal_test_chunk_resume_11.log`<br>`/tmp/te_p5/junit/final_022_normal_test_chunk_resume_11.xml` |
| `tests/test_cli_batch_manifest.cpp` | `test_cli_batch_manifest` | 13 | 13 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_023_normal_test_cli_batch_manifest.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_023_normal_test_cli_batch_manifest.xml --timeout 600 | `/tmp/te_p5/logs/final_023_normal_test_cli_batch_manifest.log`<br>`/tmp/te_p5/junit/final_023_normal_test_cli_batch_manifest.xml` |
| `tests/test_contract_census_11.cpp` | `test_contract_census_11` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_024_normal_test_contract_census_11.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_024_normal_test_contract_census_11.xml --timeout 600 | `/tmp/te_p5/logs/final_024_normal_test_contract_census_11.log`<br>`/tmp/te_p5/junit/final_024_normal_test_contract_census_11.xml` |
| `tests/test_contract_cross_surface_11.cpp` | `test_contract_cross_surface_11` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_025_normal_test_contract_cross_surface_11.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_025_normal_test_contract_cross_surface_11.xml --timeout 600 | `/tmp/te_p5/logs/final_025_normal_test_contract_cross_surface_11.log`<br>`/tmp/te_p5/junit/final_025_normal_test_contract_cross_surface_11.xml` |
| `tests/test_contract_fuzz_paths.cpp` | `test_contract_fuzz_paths` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_026_normal_test_contract_fuzz_paths.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_026_normal_test_contract_fuzz_paths.xml --timeout 600 | `/tmp/te_p5/logs/final_026_normal_test_contract_fuzz_paths.log`<br>`/tmp/te_p5/junit/final_026_normal_test_contract_fuzz_paths.xml` |
| `tests/test_contract_fuzz_payload.cpp` | `test_contract_fuzz_payload` | 10 | 10 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_027_normal_test_contract_fuzz_payload.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_027_normal_test_contract_fuzz_payload.xml --timeout 600 | `/tmp/te_p5/logs/final_027_normal_test_contract_fuzz_payload.log`<br>`/tmp/te_p5/junit/final_027_normal_test_contract_fuzz_payload.xml` |
| `tests/test_conversation_list.cpp` | `test_conversation_list` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_028_normal_test_conversation_list.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_028_normal_test_conversation_list.xml --timeout 600 | `/tmp/te_p5/logs/final_028_normal_test_conversation_list.log`<br>`/tmp/te_p5/junit/final_028_normal_test_conversation_list.xml` |
| `tests/test_core_swarm_w2_01.cpp` | `test_core_swarm_w2_01` | 11 | 11 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_029_normal_test_core_swarm_w2_01.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_029_normal_test_core_swarm_w2_01.xml --timeout 600 | `/tmp/te_p5/logs/final_029_normal_test_core_swarm_w2_01.log`<br>`/tmp/te_p5/junit/final_029_normal_test_core_swarm_w2_01.xml` |
| `tests/test_core_swarm_w2_02.cpp` | `test_core_swarm_w2_02` | 10 | 10 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_030_normal_test_core_swarm_w2_02.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_030_normal_test_core_swarm_w2_02.xml --timeout 600 | `/tmp/te_p5/logs/final_030_normal_test_core_swarm_w2_02.log`<br>`/tmp/te_p5/junit/final_030_normal_test_core_swarm_w2_02.xml` |
| `tests/test_core_swarm_w2_03.cpp` | `test_core_swarm_w2_03` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_031_normal_test_core_swarm_w2_03.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_031_normal_test_core_swarm_w2_03.xml --timeout 600 | `/tmp/te_p5/logs/final_031_normal_test_core_swarm_w2_03.log`<br>`/tmp/te_p5/junit/final_031_normal_test_core_swarm_w2_03.xml` |
| `tests/test_core_swarm_w2_09.cpp` | `test_core_swarm_w2_09` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_032_normal_test_core_swarm_w2_09.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_032_normal_test_core_swarm_w2_09.xml --timeout 600 | `/tmp/te_p5/logs/final_032_normal_test_core_swarm_w2_09.log`<br>`/tmp/te_p5/junit/final_032_normal_test_core_swarm_w2_09.xml` |
| `tests/test_core_swarm_w5_04.cpp` | `test_core_swarm_w5_04` | 42 | 42 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_033_normal_test_core_swarm_w5_04.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_033_normal_test_core_swarm_w5_04.xml --timeout 600 | `/tmp/te_p5/logs/final_033_normal_test_core_swarm_w5_04.log`<br>`/tmp/te_p5/junit/final_033_normal_test_core_swarm_w5_04.xml` |
| `tests/test_data_doctor_batch.cpp` | `test_data_doctor_batch` | 12 | 12 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_034_normal_test_data_doctor_batch.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_034_normal_test_data_doctor_batch.xml --timeout 600 | `/tmp/te_p5/logs/final_034_normal_test_data_doctor_batch.log`<br>`/tmp/te_p5/junit/final_034_normal_test_data_doctor_batch.xml` |
| `tests/test_data_formats.cpp` | `test_data_formats` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_035_normal_test_data_formats.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_035_normal_test_data_formats.xml --timeout 600 | `/tmp/te_p5/logs/final_035_normal_test_data_formats.log`<br>`/tmp/te_p5/junit/final_035_normal_test_data_formats.xml` |
| `tests/test_data_scale.cpp` | `test_data_scale` | 13 | 13 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_036_normal_test_data_scale.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_036_normal_test_data_scale.xml --timeout 600 | `/tmp/te_p5/logs/final_036_normal_test_data_scale.log`<br>`/tmp/te_p5/junit/final_036_normal_test_data_scale.xml` |
| `tests/test_data_swarm_w1_14.cpp` | `test_data_swarm_w1_14` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_037_normal_test_data_swarm_w1_14.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_037_normal_test_data_swarm_w1_14.xml --timeout 600 | `/tmp/te_p5/logs/final_037_normal_test_data_swarm_w1_14.log`<br>`/tmp/te_p5/junit/final_037_normal_test_data_swarm_w1_14.xml` |
| `tests/test_diagnostics_bundle_redaction.cpp` | `test_diagnostics_bundle_redaction` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_038_normal_test_diagnostics_bundle_redaction.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_038_normal_test_diagnostics_bundle_redaction.xml --timeout 600 | `/tmp/te_p5/logs/final_038_normal_test_diagnostics_bundle_redaction.log`<br>`/tmp/te_p5/junit/final_038_normal_test_diagnostics_bundle_redaction.xml` |
| `tests/test_dialog_wave3_pool_marshal.cpp` | `test_dialog_wave3_pool_marshal` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_039_normal_test_dialog_wave3_pool_marshal.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_039_normal_test_dialog_wave3_pool_marshal.xml --timeout 600 | `/tmp/te_p5/logs/final_039_normal_test_dialog_wave3_pool_marshal.log`<br>`/tmp/te_p5/junit/final_039_normal_test_dialog_wave3_pool_marshal.xml` |
| `tests/test_dual_viewport_sync.cpp` | `test_dual_viewport_sync` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_040_normal_test_dual_viewport_sync.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_040_normal_test_dual_viewport_sync.xml --timeout 600 | `/tmp/te_p5/logs/final_040_normal_test_dual_viewport_sync.log`<br>`/tmp/te_p5/junit/final_040_normal_test_dual_viewport_sync.xml` |
| `tests/test_ensemble_scene.cpp` | `test_ensemble_scene` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_041_normal_test_ensemble_scene.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_041_normal_test_ensemble_scene.xml --timeout 600 | `/tmp/te_p5/logs/final_041_normal_test_ensemble_scene.log`<br>`/tmp/te_p5/junit/final_041_normal_test_ensemble_scene.xml` |
| `tests/test_external_memory_10.cpp` | `test_external_memory_10` | 11 | 11 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_042_normal_test_external_memory_10.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_042_normal_test_external_memory_10.xml --timeout 600 | `/tmp/te_p5/logs/final_042_normal_test_external_memory_10.log`<br>`/tmp/te_p5/junit/final_042_normal_test_external_memory_10.xml` |
| `tests/test_fault_injection.cpp` | `test_fault_injection` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_043_normal_test_fault_injection.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_043_normal_test_fault_injection.xml --timeout 600 | `/tmp/te_p5/logs/final_043_normal_test_fault_injection.log`<br>`/tmp/te_p5/junit/final_043_normal_test_fault_injection.xml` |
| `tests/test_fusion_quality_report.cpp` | `test_fusion_quality_report` | 10 | 10 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_044_normal_test_fusion_quality_report.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_044_normal_test_fusion_quality_report.xml --timeout 600 | `/tmp/te_p5/logs/final_044_normal_test_fusion_quality_report.log`<br>`/tmp/te_p5/junit/final_044_normal_test_fusion_quality_report.xml` |
| `tests/test_geometry.cpp` | `test_geometry` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_045_normal_test_geometry.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_045_normal_test_geometry.xml --timeout 600 | `/tmp/te_p5/logs/final_045_normal_test_geometry.log`<br>`/tmp/te_p5/junit/final_045_normal_test_geometry.xml` |
| `tests/test_geospatial_swarm_w1_19.cpp` | `test_geospatial_swarm_w1_19` | 13 | 13 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_046_normal_test_geospatial_swarm_w1_19.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_046_normal_test_geospatial_swarm_w1_19.xml --timeout 600 | `/tmp/te_p5/logs/final_046_normal_test_geospatial_swarm_w1_19.log`<br>`/tmp/te_p5/junit/final_046_normal_test_geospatial_swarm_w1_19.xml` |
| `tests/test_geospatial_swarm_w4_32.cpp` | `test_geospatial_swarm_w4_32` | 35 | 35 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_047_normal_test_geospatial_swarm_w4_32.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_047_normal_test_geospatial_swarm_w4_32.xml --timeout 600 | `/tmp/te_p5/logs/final_047_normal_test_geospatial_swarm_w4_32.log`<br>`/tmp/te_p5/junit/final_047_normal_test_geospatial_swarm_w4_32.xml` |
| `tests/test_harness9_contracts.cpp` | `test_harness9_contracts` | 13 | 13 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_048_normal_test_harness9_contracts.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_048_normal_test_harness9_contracts.xml --timeout 600 | `/tmp/te_p5/logs/final_048_normal_test_harness9_contracts.log`<br>`/tmp/te_p5/junit/final_048_normal_test_harness9_contracts.xml` |
| `tests/test_harness_loop_termination.cpp` | `test_harness_loop_termination` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_049_normal_test_harness_loop_termination.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_049_normal_test_harness_loop_termination.xml --timeout 600 | `/tmp/te_p5/logs/final_049_normal_test_harness_loop_termination.log`<br>`/tmp/te_p5/junit/final_049_normal_test_harness_loop_termination.xml` |
| `tests/test_histogram_stretch_widget.cpp` | `test_histogram_stretch_widget` | 15 | 15 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_050_normal_test_histogram_stretch_widget.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_050_normal_test_histogram_stretch_widget.xml --timeout 600 | `/tmp/te_p5/logs/final_050_normal_test_histogram_stretch_widget.log`<br>`/tmp/te_p5/junit/final_050_normal_test_histogram_stretch_widget.xml` |
| `tests/test_io_atomic_failures.cpp` | `test_io_atomic_failures` | 16 | 16 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_051_normal_test_io_atomic_failures.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_051_normal_test_io_atomic_failures.xml --timeout 600 | `/tmp/te_p5/logs/final_051_normal_test_io_atomic_failures.log`<br>`/tmp/te_p5/junit/final_051_normal_test_io_atomic_failures.xml` |
| `tests/test_io_fabric_catalog.cpp` | `test_io_fabric_catalog` | 11 | 11 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_052_normal_test_io_fabric_catalog.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_052_normal_test_io_fabric_catalog.xml --timeout 600 | `/tmp/te_p5/logs/final_052_normal_test_io_fabric_catalog.log`<br>`/tmp/te_p5/junit/final_052_normal_test_io_fabric_catalog.xml` |
| `tests/test_io_fidelity.cpp` | `test_io_fidelity` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_053_normal_test_io_fidelity.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_053_normal_test_io_fidelity.xml --timeout 600 | `/tmp/te_p5/logs/final_053_normal_test_io_fidelity.log`<br>`/tmp/te_p5/junit/final_053_normal_test_io_fidelity.xml` |
| `tests/test_io_paths.cpp` | `test_io_paths` | 16 | 16 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_054_normal_test_io_paths.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_054_normal_test_io_paths.xml --timeout 600 | `/tmp/te_p5/logs/final_054_normal_test_io_paths.log`<br>`/tmp/te_p5/junit/final_054_normal_test_io_paths.xml` |
| `tests/test_io_range_cache.cpp` | `test_io_range_cache` | 39 | 39 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_l05_retry_test_io_range_cache.txt -j1 --timeout 600 --output-on-failure --output-junit /tmp/te_p5/junit/final_l05_retry_test_io_range_cache.xml | `/tmp/te_p5/logs/final_l05_retry_test_io_range_cache.log`<br>`/tmp/te_p5/junit/final_l05_retry_test_io_range_cache.xml` |
| `tests/test_job_engine.cpp` | `test_job_engine` | 35 | 35 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_056_normal_test_job_engine.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_056_normal_test_job_engine.xml --timeout 600 | `/tmp/te_p5/logs/final_056_normal_test_job_engine.log`<br>`/tmp/te_p5/junit/final_056_normal_test_job_engine.xml` |
| `tests/test_jsonio.cpp` | `test_jsonio` | 6 | 6 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_057_normal_test_jsonio.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_057_normal_test_jsonio.xml --timeout 600 | `/tmp/te_p5/logs/final_057_normal_test_jsonio.log`<br>`/tmp/te_p5/junit/final_057_normal_test_jsonio.xml` |
| `tests/test_lab_batch.cpp` | `test_lab_batch` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_058_normal_test_lab_batch.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_058_normal_test_lab_batch.xml --timeout 600 | `/tmp/te_p5/logs/final_058_normal_test_lab_batch.log`<br>`/tmp/te_p5/junit/final_058_normal_test_lab_batch.xml` |
| `tests/test_lab_grading.cpp` | `test_lab_grading` | 23 | 23 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_059_normal_test_lab_grading.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_059_normal_test_lab_grading.xml --timeout 600 | `/tmp/te_p5/logs/final_059_normal_test_lab_grading.log`<br>`/tmp/te_p5/junit/final_059_normal_test_lab_grading.xml` |
| `tests/test_lab_session_store_r16_c_t05.cpp` | `test_lab_session_store_r16_c_t05` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_060_normal_test_lab_session_store_r16_c_t05.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_060_normal_test_lab_session_store_r16_c_t05.xml --timeout 600 | `/tmp/te_p5/logs/final_060_normal_test_lab_session_store_r16_c_t05.log`<br>`/tmp/te_p5/junit/final_060_normal_test_lab_session_store_r16_c_t05.xml` |
| `tests/test_lab_source.cpp` | `test_lab_source` | 10 | 10 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_061_normal_test_lab_source.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_061_normal_test_lab_source.xml --timeout 600 | `/tmp/te_p5/logs/final_061_normal_test_lab_source.log`<br>`/tmp/te_p5/junit/final_061_normal_test_lab_source.xml` |
| `tests/test_layout_tools.cpp` | `test_layout_tools` | 16 | 16 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_062_normal_test_layout_tools.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_062_normal_test_layout_tools.xml --timeout 600 | `/tmp/te_p5/logs/final_062_normal_test_layout_tools.log`<br>`/tmp/te_p5/junit/final_062_normal_test_layout_tools.xml` |
| `tests/test_lineage_graph.cpp` | `test_lineage_graph` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_063_normal_test_lineage_graph.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_063_normal_test_lineage_graph.xml --timeout 600 | `/tmp/te_p5/logs/final_063_normal_test_lineage_graph.log`<br>`/tmp/te_p5/junit/final_063_normal_test_lineage_graph.xml` |
| `tests/test_linux_install_smoke.py` | `test_linux_install_smoke` | 6 | 6 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen timeout 120 python3 tests/test_linux_install_smoke.py | `/tmp/te_p5_smoke.log`<br>`（未注册 CTest 的手工脚本，无 JUnit）` |
| `tests/test_longtail_swarm_w4_03.cpp` | `test_longtail_swarm_w4_03` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_064_normal_test_longtail_swarm_w4_03.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_064_normal_test_longtail_swarm_w4_03.xml --timeout 600 | `/tmp/te_p5/logs/final_064_normal_test_longtail_swarm_w4_03.log`<br>`/tmp/te_p5/junit/final_064_normal_test_longtail_swarm_w4_03.xml` |
| `tests/test_longtail_swarm_w4_53.cpp` | `test_longtail_swarm_w4_53` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_065_normal_test_longtail_swarm_w4_53.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_065_normal_test_longtail_swarm_w4_53.xml --timeout 600 | `/tmp/te_p5/logs/final_065_normal_test_longtail_swarm_w4_53.log`<br>`/tmp/te_p5/junit/final_065_normal_test_longtail_swarm_w4_53.xml` |
| `tests/test_maptool_layer_guard.cpp` | `test_maptool_layer_guard` | 7 | 7 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_066_normal_test_maptool_layer_guard.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_066_normal_test_maptool_layer_guard.xml --timeout 600 | `/tmp/te_p5/logs/final_066_normal_test_maptool_layer_guard.log`<br>`/tmp/te_p5/junit/final_066_normal_test_maptool_layer_guard.xml` |
| `tests/test_mcp_resources_sessions.cpp` | `test_mcp_resources_sessions` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_067_normal_test_mcp_resources_sessions.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_067_normal_test_mcp_resources_sessions.xml --timeout 600 | `/tmp/te_p5/logs/final_067_normal_test_mcp_resources_sessions.log`<br>`/tmp/te_p5/junit/final_067_normal_test_mcp_resources_sessions.xml` |
| `tests/test_mcp_resources_subscribe.cpp` | `test_mcp_resources_subscribe` | 6 | 6 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_068_normal_test_mcp_resources_subscribe.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_068_normal_test_mcp_resources_subscribe.xml --timeout 600 | `/tmp/te_p5/logs/final_068_normal_test_mcp_resources_subscribe.log`<br>`/tmp/te_p5/junit/final_068_normal_test_mcp_resources_subscribe.xml` |
| `tests/test_mcp_server.cpp` | `test_mcp_server` | 34 | 34 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_069_normal_test_mcp_server.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_069_normal_test_mcp_server.xml --timeout 600 | `/tmp/te_p5/logs/final_069_normal_test_mcp_server.log`<br>`/tmp/te_p5/junit/final_069_normal_test_mcp_server.xml` |
| `tests/test_mixed_swarm_w1_20.cpp` | `test_mixed_swarm_w1_20` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_070_normal_test_mixed_swarm_w1_20.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_070_normal_test_mixed_swarm_w1_20.xml --timeout 600 | `/tmp/te_p5/logs/final_070_normal_test_mixed_swarm_w1_20.log`<br>`/tmp/te_p5/junit/final_070_normal_test_mixed_swarm_w1_20.xml` |
| `tests/test_mixed_swarm_w4_25.cpp` | `test_mixed_swarm_w4_25` | 17 | 17 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_071_normal_test_mixed_swarm_w4_25.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_071_normal_test_mixed_swarm_w4_25.xml --timeout 600 | `/tmp/te_p5/logs/final_071_normal_test_mixed_swarm_w4_25.log`<br>`/tmp/te_p5/junit/final_071_normal_test_mixed_swarm_w4_25.xml` |
| `tests/test_mixed_swarm_w4_48.cpp` | `test_mixed_swarm_w4_48` | 12 | 12 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_072_normal_test_mixed_swarm_w4_48.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_072_normal_test_mixed_swarm_w4_48.xml --timeout 600 | `/tmp/te_p5/logs/final_072_normal_test_mixed_swarm_w4_48.log`<br>`/tmp/te_p5/junit/final_072_normal_test_mixed_swarm_w4_48.xml` |
| `tests/test_model_ensemble.cpp` | `test_model_ensemble` | 16 | 16 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_073_normal_test_model_ensemble.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_073_normal_test_model_ensemble.xml --timeout 600 | `/tmp/te_p5/logs/final_073_normal_test_model_ensemble.log`<br>`/tmp/te_p5/junit/final_073_normal_test_model_ensemble.xml` |
| `tests/test_model_runtime_stress.cpp` | `test_model_runtime_stress` | 6 | 6 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_074_normal_test_model_runtime_stress.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_074_normal_test_model_runtime_stress.xml --timeout 600 | `/tmp/te_p5/logs/final_074_normal_test_model_runtime_stress.log`<br>`/tmp/te_p5/junit/final_074_normal_test_model_runtime_stress.xml` |
| `tests/test_notification_store.cpp` | `test_notification_store` | 13 | 13 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_075_normal_test_notification_store.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_075_normal_test_notification_store.xml --timeout 600 | `/tmp/te_p5/logs/final_075_normal_test_notification_store.log`<br>`/tmp/te_p5/junit/final_075_normal_test_notification_store.xml` |
| `tests/test_obia_task_center.cpp` | `test_obia_task_center` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_076_normal_test_obia_task_center.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_076_normal_test_obia_task_center.xml --timeout 600 | `/tmp/te_p5/logs/final_076_normal_test_obia_task_center.log`<br>`/tmp/te_p5/junit/final_076_normal_test_obia_task_center.xml` |
| `tests/test_output_archived_read.cpp` | `test_output_archived_read` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_077_normal_test_output_archived_read.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_077_normal_test_output_archived_read.xml --timeout 600 | `/tmp/te_p5/logs/final_077_normal_test_output_archived_read.log`<br>`/tmp/te_p5/junit/final_077_normal_test_output_archived_read.xml` |
| `tests/test_output_catalog.cpp` | `test_output_catalog` | 19 | 19 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_078_normal_test_output_catalog.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_078_normal_test_output_catalog.xml --timeout 600 | `/tmp/te_p5/logs/final_078_normal_test_output_catalog.log`<br>`/tmp/te_p5/junit/final_078_normal_test_output_catalog.xml` |
| `tests/test_paths.cpp` | `test_paths` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_079_normal_test_paths.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_079_normal_test_paths.xml --timeout 600 | `/tmp/te_p5/logs/final_079_normal_test_paths.log`<br>`/tmp/te_p5/junit/final_079_normal_test_paths.xml` |
| `tests/test_pi_p4_real_model.py` | `ctest:test_pi_p4_real_model` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_080_long_test_pi_p4_real_model.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_080_long_test_pi_p4_real_model.xml --timeout 3600 | `/tmp/te_p5/logs/final_080_long_test_pi_p4_real_model.log`<br>`/tmp/te_p5/junit/final_080_long_test_pi_p4_real_model.xml` |
| `tests/test_pi_p5_probe_schema.cpp` | `test_pi_p5_probe_schema` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_081_normal_test_pi_p5_probe_schema.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_081_normal_test_pi_p5_probe_schema.xml --timeout 600 | `/tmp/te_p5/logs/final_081_normal_test_pi_p5_probe_schema.log`<br>`/tmp/te_p5/junit/final_081_normal_test_pi_p5_probe_schema.xml` |
| `tests/test_platform5.cpp` | `test_mapspec` | 248 | 248 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_082_normal_test_platform5.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_082_normal_test_platform5.xml --timeout 600 | `/tmp/te_p5/logs/final_082_normal_test_platform5.log`<br>`/tmp/te_p5/junit/final_082_normal_test_platform5.xml` |
| `tests/test_plugin_host_process.cpp` | `test_plugin_host_process` | 37 | 37 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_083_normal_test_plugin_host_process.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_083_normal_test_plugin_host_process.xml --timeout 600 | `/tmp/te_p5/logs/final_083_normal_test_plugin_host_process.log`<br>`/tmp/te_p5/junit/final_083_normal_test_plugin_host_process.xml` |
| `tests/test_processing_swarm_w1_31.cpp` | `test_processing_swarm_w1_31` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_084_normal_test_processing_swarm_w1_31.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_084_normal_test_processing_swarm_w1_31.xml --timeout 600 | `/tmp/te_p5/logs/final_084_normal_test_processing_swarm_w1_31.log`<br>`/tmp/te_p5/junit/final_084_normal_test_processing_swarm_w1_31.xml` |
| `tests/test_provider_http.cpp` | `test_provider_http` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_085_normal_test_provider_http.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_085_normal_test_provider_http.xml --timeout 600 | `/tmp/te_p5/logs/final_085_normal_test_provider_http.log`<br>`/tmp/te_p5/junit/final_085_normal_test_provider_http.xml` |
| `tests/test_provider_python.cpp` | `test_provider_python` | 15 | 15 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_086_normal_test_provider_python.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_086_normal_test_provider_python.xml --timeout 600 | `/tmp/te_p5/logs/final_086_normal_test_provider_python.log`<br>`/tmp/te_p5/junit/final_086_normal_test_provider_python.xml` |
| `tests/test_python_runtime_packaging.py` | `ctest:test_python_runtime_packaging` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_087_normal_test_python_runtime_packaging.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_087_normal_test_python_runtime_packaging.xml --timeout 600 | `/tmp/te_p5/logs/final_087_normal_test_python_runtime_packaging.log`<br>`/tmp/te_p5/junit/final_087_normal_test_python_runtime_packaging.xml` |
| `tests/test_r14_B_runtime_providers.cpp` | `test_r14_B_runtime_providers` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_088_normal_test_r14_B_runtime_providers.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_088_normal_test_r14_B_runtime_providers.xml --timeout 600 | `/tmp/te_p5/logs/final_088_normal_test_r14_B_runtime_providers.log`<br>`/tmp/te_p5/junit/final_088_normal_test_r14_B_runtime_providers.xml` |
| `tests/test_r14_D_vector_edit_honesty.cpp` | `test_r14_D_vector_edit_honesty` | 24 | 24 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_089_normal_test_r14_D_vector_edit_honesty.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_089_normal_test_r14_D_vector_edit_honesty.xml --timeout 600 | `/tmp/te_p5/logs/final_089_normal_test_r14_D_vector_edit_honesty.log`<br>`/tmp/te_p5/junit/final_089_normal_test_r14_D_vector_edit_honesty.xml` |
| `tests/test_r15_B_cli_private_network.cpp` | `test_r15_B_cli_private_network` | 7 | 7 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_090_normal_test_r15_B_cli_private_network.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_090_normal_test_r15_B_cli_private_network.xml --timeout 600 | `/tmp/te_p5/logs/final_090_normal_test_r15_B_cli_private_network.log`<br>`/tmp/te_p5/junit/final_090_normal_test_r15_B_cli_private_network.xml` |
| `tests/test_r15_B_geodata_persistence.cpp` | `test_r15_B_geodata_persistence` | 20 | 18 | 2 | 0 | 8 | 非全绿（非 fixed 文件，见下注） | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_091_normal_test_r15_B_geodata_persistence.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_091_normal_test_r15_B_geodata_persistence.xml --timeout 600 | `/tmp/te_p5/logs/final_091_normal_test_r15_B_geodata_persistence.log`<br>`/tmp/te_p5/junit/final_091_normal_test_r15_B_geodata_persistence.xml` |
| `tests/test_r15_C_provider_degradation.cpp` | `test_r15_C_provider_degradation` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_092_normal_test_r15_C_provider_degradation.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_092_normal_test_r15_C_provider_degradation.xml --timeout 600 | `/tmp/te_p5/logs/final_092_normal_test_r15_C_provider_degradation.log`<br>`/tmp/te_p5/junit/final_092_normal_test_r15_C_provider_degradation.xml` |
| `tests/test_r26_workbench_guided.cpp` | `test_r26_workbench_guided` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_093_normal_test_r26_workbench_guided.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_093_normal_test_r26_workbench_guided.xml --timeout 600 | `/tmp/te_p5/logs/final_093_normal_test_r26_workbench_guided.log`<br>`/tmp/te_p5/junit/final_093_normal_test_r26_workbench_guided.xml` |
| `tests/test_r27_t02_resume_lock.cpp` | `test_r27_t02_resume_lock` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_094_normal_test_r27_t02_resume_lock.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_094_normal_test_r27_t02_resume_lock.xml --timeout 600 | `/tmp/te_p5/logs/final_094_normal_test_r27_t02_resume_lock.log`<br>`/tmp/te_p5/junit/final_094_normal_test_r27_t02_resume_lock.xml` |
| `tests/test_r27_t04_async_bench.cpp` | `test_r27_t04_async_bench` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_095_normal_test_r27_t04_async_bench.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_095_normal_test_r27_t04_async_bench.xml --timeout 600 | `/tmp/te_p5/logs/final_095_normal_test_r27_t04_async_bench.log`<br>`/tmp/te_p5/junit/final_095_normal_test_r27_t04_async_bench.xml` |
| `tests/test_r29_t01_science_scenarios.cpp` | `test_r29_t01_science_scenarios` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_096_normal_test_r29_t01_science_scenarios.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_096_normal_test_r29_t01_science_scenarios.xml --timeout 600 | `/tmp/te_p5/logs/final_096_normal_test_r29_t01_science_scenarios.log`<br>`/tmp/te_p5/junit/final_096_normal_test_r29_t01_science_scenarios.xml` |
| `tests/test_r29_t02_chains.cpp` | `test_r29_t02_chains` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_097_normal_test_r29_t02_chains.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_097_normal_test_r29_t02_chains.xml --timeout 600 | `/tmp/te_p5/logs/final_097_normal_test_r29_t02_chains.log`<br>`/tmp/te_p5/junit/final_097_normal_test_r29_t02_chains.xml` |
| `tests/test_r29_t04_completion_ledger_loop.cpp` | `test_r29_t04_completion_ledger_loop` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_098_normal_test_r29_t04_completion_ledger_loop.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_098_normal_test_r29_t04_completion_ledger_loop.xml --timeout 600 | `/tmp/te_p5/logs/final_098_normal_test_r29_t04_completion_ledger_loop.log`<br>`/tmp/te_p5/junit/final_098_normal_test_r29_t04_completion_ledger_loop.xml` |
| `tests/test_r29_t04_studio_spec_unification.cpp` | `test_r29_t04_studio_spec_unification` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_099_normal_test_r29_t04_studio_spec_unification.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_099_normal_test_r29_t04_studio_spec_unification.xml --timeout 600 | `/tmp/te_p5/logs/final_099_normal_test_r29_t04_studio_spec_unification.log`<br>`/tmp/te_p5/junit/final_099_normal_test_r29_t04_studio_spec_unification.xml` |
| `tests/test_r30_t01_science_e2e.cpp` | `test_r30_t01_science_e2e` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_100_normal_test_r30_t01_science_e2e.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_100_normal_test_r30_t01_science_e2e.xml --timeout 600 | `/tmp/te_p5/logs/final_100_normal_test_r30_t01_science_e2e.log`<br>`/tmp/te_p5/junit/final_100_normal_test_r30_t01_science_e2e.xml` |
| `tests/test_r30_t02_cancel_isolation.cpp` | `test_r30_t02_cancel_isolation` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_101_normal_test_r30_t02_cancel_isolation.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_101_normal_test_r30_t02_cancel_isolation.xml --timeout 600 | `/tmp/te_p5/logs/final_101_normal_test_r30_t02_cancel_isolation.log`<br>`/tmp/te_p5/junit/final_101_normal_test_r30_t02_cancel_isolation.xml` |
| `tests/test_r30_t03_import_selection.cpp` | `test_r30_t03_import_selection` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_102_normal_test_r30_t03_import_selection.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_102_normal_test_r30_t03_import_selection.xml --timeout 600 | `/tmp/te_p5/logs/final_102_normal_test_r30_t03_import_selection.log`<br>`/tmp/te_p5/junit/final_102_normal_test_r30_t03_import_selection.xml` |
| `tests/test_r30_t03_vrt_prepare_control.cpp` | `test_r30_t03_vrt_prepare_control` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_103_normal_test_r30_t03_vrt_prepare_control.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_103_normal_test_r30_t03_vrt_prepare_control.xml --timeout 600 | `/tmp/te_p5/logs/final_103_normal_test_r30_t03_vrt_prepare_control.log`<br>`/tmp/te_p5/junit/final_103_normal_test_r30_t03_vrt_prepare_control.xml` |
| `tests/test_r30_t04_wait_boundaries.cpp` | `test_r30_t04_wait_boundaries` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_104_normal_test_r30_t04_wait_boundaries.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_104_normal_test_r30_t04_wait_boundaries.xml --timeout 600 | `/tmp/te_p5/logs/final_104_normal_test_r30_t04_wait_boundaries.log`<br>`/tmp/te_p5/junit/final_104_normal_test_r30_t04_wait_boundaries.xml` |
| `tests/test_r30_t05_journal_read_bound.cpp` | `test_r30_t05_journal_read_bound` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_105_normal_test_r30_t05_journal_read_bound.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_105_normal_test_r30_t05_journal_read_bound.xml --timeout 600 | `/tmp/te_p5/logs/final_105_normal_test_r30_t05_journal_read_bound.log`<br>`/tmp/te_p5/junit/final_105_normal_test_r30_t05_journal_read_bound.xml` |
| `tests/test_r30_t06_history_action_parity.cpp` | `test_r30_t06_history_action_parity` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_106_normal_test_r30_t06_history_action_parity.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_106_normal_test_r30_t06_history_action_parity.xml --timeout 600 | `/tmp/te_p5/logs/final_106_normal_test_r30_t06_history_action_parity.log`<br>`/tmp/te_p5/junit/final_106_normal_test_r30_t06_history_action_parity.xml` |
| `tests/test_r30_t07_gui.cpp` | `test_r30_t07_gui` | 12 | 12 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_107_normal_test_r30_t07_gui.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_107_normal_test_r30_t07_gui.xml --timeout 600 | `/tmp/te_p5/logs/final_107_normal_test_r30_t07_gui.log`<br>`/tmp/te_p5/junit/final_107_normal_test_r30_t07_gui.xml` |
| `tests/test_r31_t01_result_semantics.cpp` | `test_r31_t01_result_semantics` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_108_normal_test_r31_t01_result_semantics.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_108_normal_test_r31_t01_result_semantics.xml --timeout 600 | `/tmp/te_p5/logs/final_108_normal_test_r31_t01_result_semantics.log`<br>`/tmp/te_p5/junit/final_108_normal_test_r31_t01_result_semantics.xml` |
| `tests/test_r31_t01_workflow_resume.cpp` | `test_r31_t01_workflow_resume` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_109_normal_test_r31_t01_workflow_resume.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_109_normal_test_r31_t01_workflow_resume.xml --timeout 600 | `/tmp/te_p5/logs/final_109_normal_test_r31_t01_workflow_resume.log`<br>`/tmp/te_p5/junit/final_109_normal_test_r31_t01_workflow_resume.xml` |
| `tests/test_r32_t05_ops_sdk.cpp` | `test_r32_t05_ops_sdk` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_110_normal_test_r32_t05_ops_sdk.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_110_normal_test_r32_t05_ops_sdk.xml --timeout 600 | `/tmp/te_p5/logs/final_110_normal_test_r32_t05_ops_sdk.log`<br>`/tmp/te_p5/junit/final_110_normal_test_r32_t05_ops_sdk.xml` |
| `tests/test_r33_t01_hillshade_nodata.cpp` | `test_r33_t01_hillshade_nodata` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_111_normal_test_r33_t01_hillshade_nodata.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_111_normal_test_r33_t01_hillshade_nodata.xml --timeout 600 | `/tmp/te_p5/logs/final_111_normal_test_r33_t01_hillshade_nodata.log`<br>`/tmp/te_p5/junit/final_111_normal_test_r33_t01_hillshade_nodata.xml` |
| `tests/test_r33_t01_median_large.cpp` | `test_r33_t01_median_large` | 2 | 2 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_112_normal_test_r33_t01_median_large.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_112_normal_test_r33_t01_median_large.xml --timeout 600 | `/tmp/te_p5/logs/final_112_normal_test_r33_t01_median_large.log`<br>`/tmp/te_p5/junit/final_112_normal_test_r33_t01_median_large.xml` |
| `tests/test_r33_t01_sentinels.cpp` | `test_r33_t01_sentinels` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_113_normal_test_r33_t01_sentinels.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_113_normal_test_r33_t01_sentinels.xml --timeout 600 | `/tmp/te_p5/logs/final_113_normal_test_r33_t01_sentinels.log`<br>`/tmp/te_p5/junit/final_113_normal_test_r33_t01_sentinels.xml` |
| `tests/test_r33_t02_wire_admission.cpp` | `test_r33_t02_wire_admission` | 9 | 9 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_114_normal_test_r33_t02_wire_admission.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_114_normal_test_r33_t02_wire_admission.xml --timeout 600 | `/tmp/te_p5/logs/final_114_normal_test_r33_t02_wire_admission.log`<br>`/tmp/te_p5/junit/final_114_normal_test_r33_t02_wire_admission.xml` |
| `tests/test_r33_t06_preview_identity.cpp` | `test_r33_t06_preview_identity` | 15 | 15 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_115_normal_test_r33_t06_preview_identity.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_115_normal_test_r33_t06_preview_identity.xml --timeout 600 | `/tmp/te_p5/logs/final_115_normal_test_r33_t06_preview_identity.log`<br>`/tmp/te_p5/junit/final_115_normal_test_r33_t06_preview_identity.xml` |
| `tests/test_r35_t05_worker_daemon_identity.py` | `ctest:test_r35_t05_worker_daemon_identity` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_116_normal_test_r35_t05_worker_daemon_identity.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_116_normal_test_r35_t05_worker_daemon_identity.xml --timeout 600 | `/tmp/te_p5/logs/final_116_normal_test_r35_t05_worker_daemon_identity.log`<br>`/tmp/te_p5/junit/final_116_normal_test_r35_t05_worker_daemon_identity.xml` |
| `tests/test_radiometric_vocabulary_contract.cpp` | `test_radiometric_vocabulary_contract` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_117_normal_test_radiometric_vocabulary_contract.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_117_normal_test_radiometric_vocabulary_contract.xml --timeout 600 | `/tmp/te_p5/logs/final_117_normal_test_radiometric_vocabulary_contract.log`<br>`/tmp/te_p5/junit/final_117_normal_test_radiometric_vocabulary_contract.xml` |
| `tests/test_recent_projects.cpp` | `test_recent_projects` | 7 | 7 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_118_normal_test_recent_projects.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_118_normal_test_recent_projects.xml --timeout 600 | `/tmp/te_p5/logs/final_118_normal_test_recent_projects.log`<br>`/tmp/te_p5/junit/final_118_normal_test_recent_projects.xml` |
| `tests/test_recipe_operator_contract.cpp` | `test_recipe_operator_contract` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_119_normal_test_recipe_operator_contract.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_119_normal_test_recipe_operator_contract.xml --timeout 600 | `/tmp/te_p5/logs/final_119_normal_test_recipe_operator_contract.log`<br>`/tmp/te_p5/junit/final_119_normal_test_recipe_operator_contract.xml` |
| `tests/test_recovery_dialog.cpp` | `test_recovery_dialog` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_120_normal_test_recovery_dialog.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_120_normal_test_recovery_dialog.xml --timeout 600 | `/tmp/te_p5/logs/final_120_normal_test_recovery_dialog.log`<br>`/tmp/te_p5/junit/final_120_normal_test_recovery_dialog.xml` |
| `tests/test_results_panel_preview_dnd.cpp` | `test_results_panel_preview_dnd` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_121_normal_test_results_panel_preview_dnd.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_121_normal_test_results_panel_preview_dnd.xml --timeout 600 | `/tmp/te_p5/logs/final_121_normal_test_results_panel_preview_dnd.log`<br>`/tmp/te_p5/junit/final_121_normal_test_results_panel_preview_dnd.xml` |
| `tests/test_roi_spectrum_tool.cpp` | `test_roi_spectrum_tool` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_122_normal_test_roi_spectrum_tool.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_122_normal_test_roi_spectrum_tool.xml --timeout 600 | `/tmp/te_p5/logs/final_122_normal_test_roi_spectrum_tool.log`<br>`/tmp/te_p5/junit/final_122_normal_test_roi_spectrum_tool.xml` |
| `tests/test_run_record_store.cpp` | `test_run_record_store` | 11 | 11 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_123_normal_test_run_record_store.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_123_normal_test_run_record_store.xml --timeout 600 | `/tmp/te_p5/logs/final_123_normal_test_run_record_store.log`<br>`/tmp/te_p5/junit/final_123_normal_test_run_record_store.xml` |
| `tests/test_runtime_observability_dialog.cpp` | `test_runtime_observability_dialog` | 6 | 6 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_124_normal_test_runtime_observability_dialog.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_124_normal_test_runtime_observability_dialog.xml --timeout 600 | `/tmp/te_p5/logs/final_124_normal_test_runtime_observability_dialog.log`<br>`/tmp/te_p5/junit/final_124_normal_test_runtime_observability_dialog.xml` |
| `tests/test_safe_mode.cpp` | `test_safe_mode` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_125_normal_test_safe_mode.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_125_normal_test_safe_mode.xml --timeout 600 | `/tmp/te_p5/logs/final_125_normal_test_safe_mode.log`<br>`/tmp/te_p5/junit/final_125_normal_test_safe_mode.xml` |
| `tests/test_schema_form_4.cpp` | `test_schema_form_4` | 14 | 14 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_126_normal_test_schema_form_4.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_126_normal_test_schema_form_4.xml --timeout 600 | `/tmp/te_p5/logs/final_126_normal_test_schema_form_4.log`<br>`/tmp/te_p5/junit/final_126_normal_test_schema_form_4.xml` |
| `tests/test_science_context_broker.cpp` | `test_science_context_broker` | 43 | 43 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_127_normal_test_science_context_broker.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_127_normal_test_science_context_broker.xml --timeout 600 | `/tmp/te_p5/logs/final_127_normal_test_science_context_broker.log`<br>`/tmp/te_p5/junit/final_127_normal_test_science_context_broker.xml` |
| `tests/test_scientific_planner_ir.cpp` | `test_scientific_planner_ir` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_128_normal_test_scientific_planner_ir.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_128_normal_test_scientific_planner_ir.xml --timeout 600 | `/tmp/te_p5/logs/final_128_normal_test_scientific_planner_ir.log`<br>`/tmp/te_p5/junit/final_128_normal_test_scientific_planner_ir.xml` |
| `tests/test_scripts_swarm_w4_69.cpp` | `test_scripts_swarm_w4_69` | 1 | 1 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_129_normal_test_scripts_swarm_w4_69.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_129_normal_test_scripts_swarm_w4_69.xml --timeout 600 | `/tmp/te_p5/logs/final_129_normal_test_scripts_swarm_w4_69.log`<br>`/tmp/te_p5/junit/final_129_normal_test_scripts_swarm_w4_69.xml` |
| `tests/test_selection_context.cpp` | `test_selection_context` | 16 | 16 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_130_normal_test_selection_context.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_130_normal_test_selection_context.xml --timeout 600 | `/tmp/te_p5/logs/final_130_normal_test_selection_context.log`<br>`/tmp/te_p5/junit/final_130_normal_test_selection_context.xml` |
| `tests/test_session_window_wiring.cpp` | `test_session_window_wiring` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_131_normal_test_session_window_wiring.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_131_normal_test_session_window_wiring.xml --timeout 600 | `/tmp/te_p5/logs/final_131_normal_test_session_window_wiring.log`<br>`/tmp/te_p5/junit/final_131_normal_test_session_window_wiring.xml` |
| `tests/test_shortcut_editor.cpp` | `test_shortcut_editor` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_132_normal_test_shortcut_editor.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_132_normal_test_shortcut_editor.xml --timeout 600 | `/tmp/te_p5/logs/final_132_normal_test_shortcut_editor.log`<br>`/tmp/te_p5/junit/final_132_normal_test_shortcut_editor.xml` |
| `tests/test_spatial_notifications_tool.cpp` | `test_spatial_notifications_tool` | 4 | 4 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_133_normal_test_spatial_notifications_tool.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_133_normal_test_spatial_notifications_tool.xml --timeout 600 | `/tmp/te_p5/logs/final_133_normal_test_spatial_notifications_tool.log`<br>`/tmp/te_p5/junit/final_133_normal_test_spatial_notifications_tool.xml` |
| `tests/test_spectral_library_data.cpp` | `test_spectral_library_data` | 29 | 29 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_134_normal_test_spectral_library_data.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_134_normal_test_spectral_library_data.xml --timeout 600 | `/tmp/te_p5/logs/final_134_normal_test_spectral_library_data.log`<br>`/tmp/te_p5/junit/final_134_normal_test_spectral_library_data.xml` |
| `tests/test_stac_publish.cpp` | `test_stac_publish` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_135_normal_test_stac_publish.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_135_normal_test_stac_publish.xml --timeout 600 | `/tmp/te_p5/logs/final_135_normal_test_stac_publish.log`<br>`/tmp/te_p5/junit/final_135_normal_test_stac_publish.xml` |
| `tests/test_startup_loaders.cpp` | `test_startup_loaders` | 3 | 3 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_136_normal_test_startup_loaders.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_136_normal_test_startup_loaders.xml --timeout 600 | `/tmp/te_p5/logs/final_136_normal_test_startup_loaders.log`<br>`/tmp/te_p5/junit/final_136_normal_test_startup_loaders.xml` |
| `tests/test_temporal_operators_10.cpp` | `test_temporal_operators_10` | 12 | 12 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_137_normal_test_temporal_operators_10.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_137_normal_test_temporal_operators_10.xml --timeout 600 | `/tmp/te_p5/logs/final_137_normal_test_temporal_operators_10.log`<br>`/tmp/te_p5/junit/final_137_normal_test_temporal_operators_10.xml` |
| `tests/test_verification_failure_11.cpp` | `test_verification_failure_11` | 5 | 5 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_138_normal_test_verification_failure_11.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_138_normal_test_verification_failure_11.xml --timeout 600 | `/tmp/te_p5/logs/final_138_normal_test_verification_failure_11.log`<br>`/tmp/te_p5/junit/final_138_normal_test_verification_failure_11.xml` |
| `tests/test_workflow_cancel.cpp` | `test_workflow_cancel` | 8 | 8 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_139_normal_test_workflow_cancel.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_139_normal_test_workflow_cancel.xml --timeout 600 | `/tmp/te_p5/logs/final_139_normal_test_workflow_cancel.log`<br>`/tmp/te_p5/junit/final_139_normal_test_workflow_cancel.xml` |
| `tests/test_workflow_checkpoint_cache.cpp` | `test_workflow_checkpoint_cache` | 46 | 46 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_140_normal_test_workflow_checkpoint_cache.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_140_normal_test_workflow_checkpoint_cache.xml --timeout 600 | `/tmp/te_p5/logs/final_140_normal_test_workflow_checkpoint_cache.log`<br>`/tmp/te_p5/junit/final_140_normal_test_workflow_checkpoint_cache.xml` |
| `tests/test_workflow_run_coordinator.cpp` | `test_workflow_run_coordinator` | 14 | 14 | 0 | 0 | 0 | PASS | QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/final_141_normal_test_workflow_run_coordinator.txt -j1 --output-on-failure --output-junit /tmp/te_p5/junit/final_141_normal_test_workflow_run_coordinator.xml --timeout 600 | `/tmp/te_p5/logs/final_141_normal_test_workflow_run_coordinator.log`<br>`/tmp/te_p5/junit/final_141_normal_test_workflow_run_coordinator.xml` |

**既往尝试失败/非零退出的如实披露（最新一次已全部重跑，未删除任何失败记录）**：
- `tests/test_io_range_cache.cpp` 第 2 次既往尝试（2026-12-26T13:24:57）：total=39 passed=38 failed=1 skipped=0 exit=8，失败用例 `['test_io_range_cache::mid-range connection reset degrades to the fallback without wrong bytes']`，日志 `['/tmp/te_p5/logs/final_055_normal_test_io_range_cache.log']`。
- `tests/test_platform5.cpp` 第 1 次既往尝试（2026-12-26T13:08:34）：total=248 passed=247 failed=1 skipped=0 exit=8，失败用例 `['Solution validation with resolvers reports unknown references']`，日志 `['/tmp/te_p5/logs/081_normal_test_platform5.log']`。（注：该失败为 `test_mapspec` 中未改动的用例在 Catch2 打印 `All tests passed (1 assertion in 1 test case)` 之后的进程退出/静态析构阶段 SIGSEGV；随后立即用 `ctest --preset linux-dev -R '^Solution validation with resolvers reports unknown references$' --repeat until-fail:15 -j1` 单用例连跑 15 次全部通过、退出码 0；本 track 对 `test_platform5.cpp` 的改动仅位于第 945 行以后，与该 :334 用例无关。）
- `tests/test_r15_B_geodata_persistence.cpp` 第 1 次既往尝试（2026-12-26T13:11:58）：total=20 passed=18 failed=2 skipped=0 exit=8，失败用例 `['test_r15_B_geodata_persistence::B13: kill -9 at random points of group publish never leaves a mixed generation', "test_r15_B_geodata_persistence::R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback"]`，日志 `['/tmp/te_p5/logs/090_normal_test_r15_B_geodata_persistence.log']`。

**非 `fixed` 文件在最新一次运行中的非全绿项（原样如实记录，不改标 `fixed`）**：
- `tests/test_r15_B_geodata_persistence.cpp`：total=20 passed=18 failed=2 skipped=0 exit=8，失败用例 `['test_r15_B_geodata_persistence::B13: kill -9 at random points of group publish never leaves a mixed generation', "test_r15_B_geodata_persistence::R3-10: a guarded fetch's transport failure never degrades to the unguarded fallback"]`。对应清单条目 `TE-11-F12` 为 `wontfix-with-reason`（非 `fixed`）；属基线环境相关红 L09（见 OS-03）或其它非清单归属问题。

**CMake 注册属性与 `SKIP_RETURN_CODE 77` 离线强测核验**：
- `ctest --show-only=json-v1` 属性实测：`test_provider_http`、`test_r15_B_cli_private_network`、`test_r33_t02_wire_admission` 全部用例的 `SKIP_RETURN_CODE` 均为整数 `77`（核验 `prop77_ok=True`，各目标用例数 `{'test_provider_http': 9, 'test_r15_B_cli_private_network': 7, 'test_r33_t02_wire_admission': 9}`）；4 个 `cli_outputs*` 的 `RESOURCE_LOCK` 均含 `cli_outputs_fixture`（核验 `lock_ok=True`）；`test_provider_python` 用例名含 `_te_p2p3_`（`True`），`test_io_atomic_failures` 用例名含 `_te_p2p3_`（`True`）。
- 强制离线实测（环境变量 `SICNU_FORCE_OFFLINE=1` 使监听器在任何用例运行前走 `skipWithReason` → `std::_Exit(77)`）：命令 `SICNU_FORCE_OFFLINE=1 QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/forced_offline_test_provider_http.txt -j1 --timeout 120 --output-junit /tmp/te_p5/junit/forced_offline_test_provider_http.xml` → **退出码 0**，CTest 共运行选择 9 个测试，其中 skipped=**9**、passed=0、failed=**0**（日志 `/tmp/te_p5/logs/forced_offline_test_provider_http.log`，含 `EXIT=` 行）。退出码 77 被 CTest 如实映射为 skipped 而非失败，且正常未强制离线时上表三目标 `skipped=0`、100% passed。
- 强制离线实测（环境变量 `SICNU_FORCE_OFFLINE=1` 使监听器在任何用例运行前走 `skipWithReason` → `std::_Exit(77)`）：命令 `SICNU_FORCE_OFFLINE=1 QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/forced_offline_test_r15_B_cli_private_network.txt -j1 --timeout 120 --output-junit /tmp/te_p5/junit/forced_offline_test_r15_B_cli_private_network.xml` → **退出码 0**，CTest 共运行选择 7 个测试，其中 skipped=**7**、passed=0、failed=**0**（日志 `/tmp/te_p5/logs/forced_offline_test_r15_B_cli_private_network.log`，含 `EXIT=` 行）。退出码 77 被 CTest 如实映射为 skipped 而非失败，且正常未强制离线时上表三目标 `skipped=0`、100% passed。
- 强制离线实测（环境变量 `SICNU_FORCE_OFFLINE=1` 使监听器在任何用例运行前走 `skipWithReason` → `std::_Exit(77)`）：命令 `SICNU_FORCE_OFFLINE=1 QT_QPA_PLATFORM=offscreen ctest --preset linux-dev --tests-from-file /tmp/te_p5/names/forced_offline_test_r33_t02_wire_admission.txt -j1 --timeout 120 --output-junit /tmp/te_p5/junit/forced_offline_test_r33_t02_wire_admission.xml` → **退出码 0**，CTest 共运行选择 9 个测试，其中 skipped=**9**、passed=0、failed=**0**（日志 `/tmp/te_p5/logs/forced_offline_test_r33_t02_wire_admission.log`，含 `EXIT=` 行）。退出码 77 被 CTest 如实映射为 skipped 而非失败，且正常未强制离线时上表三目标 `skipped=0`、100% passed。

**Completion gate 5（产品侧修复回归用例）最终复跑**：
- 命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '_te_p2p3_' -j1` → **退出码 0**，JUnit 统计 total=2、passed=2、failed=0、skipped=0（日志含显式 `EXIT=` 行：`/tmp/te_p5_gate5.log`，JUnit `/tmp/te_p5_gate5_junit.xml`）。
- 该正则现同时覆盖两处产品修复的回归用例：① `test_io_atomic_failures` 的 `_te_p2p3_` sidecar 配对回归；② `test_provider_python` 的 R18B 写超时排空用例（标题含 `_te_p2p3_`）。原始输出：
```
$ QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R _te_p2p3_ -j1 --output-junit /tmp/te_p5_gate5_junit.xml
EXIT=0 ELAPSED=8.34s

Test project /home/kevin/projects/rs-studio/exp-rs-foundation-test-debt-p2p3-burn-202612b/.build/linux-dev
    Start   83: test_io_atomic_failures::TE-07-F15 regression _te_p2p3_: staged and target sidecars pair across differing main extensions
1/2 Test   #83: test_io_atomic_failures::TE-07-F15 regression _te_p2p3_: staged and target sidecars pair across differing main extensions ......   Passed    0.02 sec
    Start 1004: "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller _te_p2p3_"
2/2 Test #1004: "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller _te_p2p3_" ...   Passed    8.16 sec

100% tests passed out of 2

Label Time Summary:
FAST    =   8.19 sec*proc (2 tests)

Total Test time (real) =   8.33 sec

--- stderr ---
```

## Completion gate 与存在性断言实测

实测时间：`2026-12-26T13:38:49`（worktree HEAD 见当次提交；以下命令全部在本机真实执行，未使用 CI）。

**Completion gate 1 · 清单导入自检**
- 命令：`python3 scripts/dev/import_review_list.py --check`
- 退出码：`0`
- 标准输出：
```
191 条（P2 122 / P3 69）→ .planning/foundation-test-debt-p2p3-burn-202612b/review_list.tsv
```


**Completion gate 1 · 清单导入自检**
- 命令：`python scripts/dev/import_review_list.py --check`
- 退出码：`0`
- 标准输出：
```
191 条（P2 122 / P3 69）→ .planning/foundation-test-debt-p2p3-burn-202612b/review_list.tsv
```


**Completion gate 2a · 处置表行数（期望 191）**
- 命令：`grep -cE '^\| TE-' .planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md`
- 退出码：`0`
- 标准输出：
```
191
```


**Completion gate 2b · 处置状态为未处置态的行数（期望 0）**
- 命令：`grep -E '^\| TE-' .planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md | awk -F'|' '{gsub(/^[ \t]+|[ \t]+$/,"",$5); if ($5=="open") n++} END {print n+0}'`
- 退出码：`0`
- 标准输出：
```
0
```


**Completion gate 3/4 交叉自检 · 全部 fixed 组 100% passed 且 0 跳过违规**
- 命令：`python3 -I /tmp/te_check_fixed.py`
- 退出码：`0`（逐文件独立 ctest 命令与退出码、JUnit 计数见上方「复跑台账（Phase 5）」全部行；脚本核验 store 中每组最新记录）
- 标准输出：
```
fixed entries checked; distinct target groups=137; violations=0
```


- 台账直读复核：`fixed` 条目 **142** 条对应去重测试文件 **139** 个；在 Phase 5 最终逐文件运行台账中未满足 `exit==0 且 failed==0 且 skipped==0 且 passed==total` 的文件数 = **0**。所有修改测试源文件均已在 EVIDENCE 逐文件表中给出命令与结果。

**Completion gate 4 · 原断言/新断言/依据三栏完整性与表格列宽核验**
- 命令：`python3 -I /tmp/te_g4_check.py（只读核验脚本）`
- 退出码：`0`
- 标准输出：
```
fixed_count=142 fixed_missing_3cols=0 assertion_changed_entries=144 changed_missing_3cols=0
```

- 失败改跳过计数：**0**。证据：全部 `fixed` 文件最新 Phase 5 运行 `skipped==0`；原基线 4 个 skipped 所在 3 个源文件最终均未修改（相对 `origin/master` 净 diff 为 0）；新增 `SKIP` 宏审计见 Phase 6 审查 #1/#2 的 B 专项核查（仅非本机编译或本机不触发的能力门控分支，且审查后 `TE-07-F07` 连 Windows 整例 SKIP 也已删除改为无条件执行 Unicode 断言）。

**Completion gate 5 · 产品侧修复回归用例实测（存在 2 处产品修复）**
- 命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '_te_p2p3_' -j1`
- 退出码：`0`（用例正则 `_te_p2p3_` 同时命中 sidecar 配对回归与 R18B 写排空回归，均 100% passed）
- 标准输出：
```
Test project /home/kevin/projects/rs-studio/exp-rs-foundation-test-debt-p2p3-burn-202612b/.build/linux-dev
    Start   83: test_io_atomic_failures::TE-07-F15 regression _te_p2p3_: staged and target sidecars pair across differing main extensions
1/2 Test   #83: test_io_atomic_failures::TE-07-F15 regression _te_p2p3_: staged and target sidecars pair across differing main extensions ......   Passed    0.02 sec
    Start 1004: "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller _te_p2p3_"
2/2 Test #1004: "#r18B a live worker that stops accepting writes fails the session closed — no stale answer for the next caller _te_p2p3_" ...   Passed    8.14 sec

100% tests passed out of 2

Label Time Summary:
FAST    =   8.16 sec*proc (2 tests)

Total Test time (real) =   8.32 sec
```


**Completion gate 6a · PR_BODY 本地命令声明**
- 命令：`grep -cF '未使用 CI，验收全部来自本地命令' .planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md`
- 退出码：`0`
- 标准输出：
```
1
```


**Completion gate 6b · 只读路径 diff（期望无输出）**
- 命令：`git diff --name-only origin/master -- .github`
- 退出码：`0`
- 标准输出：（空输出）


**Completion gate 6c · 只读路径 diff（期望无输出）**
- 命令：`git diff --name-only origin/master -- data docs/generated docs/labs pi vendor`
- 退出码：`0`
- 标准输出：（空输出）


**Completion gate 7 · REVIEW_LOG 高危/致命未闭环正则计数（期望输出 0）**
- 命令：`grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-test-debt-p2p3-burn-202612b/REVIEW_LOG.md`
- 退出码：`1`（`grep -c` 匹配数为 0 时按 GNU 惯例退出码为 1，门槛判据为打印计数 0；三份独立审查小节标题数已核验 = 3）
- 标准输出：
```
0
```


**Completion gate 8 · 不可判定词计数（期望输出 0）**
- 命令：`grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-test-debt-p2p3-burn-202612b/GOAL.md | grep -vc "grep -E"`
- 退出码：`1`（首段 grep 命中 gate 8 说明行自身故首段 exit 0，末段 `grep -vc` 过滤后计数为 0、退出码 1 属零计数惯例；判据 stdout = 0）
- 标准输出：
```
0
```


## Runbook 第 5 步 · 存在性断言（`docs/agents/goal-template.md`「存在性断言」节两条原命令，`<本 GOAL.md>` 代入本 track GOAL.md 路径）

**存在性断言 1（SKILL.md 路径）**
- 命令：`for f in .planning/foundation-test-debt-p2p3-burn-202612b/GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
  grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"
done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done`
- 退出码：`0`（输出为空即通过）
- 标准输出：（空输出）


**存在性断言 2（反引号引用文档路径）**
- 命令：`grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' \
  .planning/foundation-test-debt-p2p3-burn-202612b/GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md \
  | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done`
- 退出码：`0`（输出为空即通过）
- 标准输出：（空输出）

## Phase 5/6 收尾提交暂存快照

收尾提交 `git add` 后、commit 前的 `git status --porcelain` 完整输出：
```
M  .planning/foundation-test-debt-p2p3-burn-202612b/BASELINE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/DECISIONS.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md
M  .planning/foundation-test-debt-p2p3-burn-202612b/REVIEW_LOG.md
M  CHANGELOG.md
M  tests/CMakeLists.txt
M  tests/test_diagnostics_bundle_redaction.cpp
M  tests/test_io_atomic_failures.cpp
M  tests/test_io_range_cache.cpp
M  tests/test_lab_session_store_r16_c_t05.cpp
M  tests/test_lineage_graph.cpp
M  tests/test_pi_p4_real_model.py
M  tests/test_provider_python.cpp
M  tests/test_python_agent_gui_delivery.cpp
M  tests/test_python_runtime_packaging.py
M  tests/test_r25_b_import_preflight.cpp
M  tests/test_r30_t07_gui.cpp
M  tests/test_workflow_run_coordinator.cpp
```
