# BASELINE — foundation-test-portability-and-provenance-202612

Captured: 2026-12-24 · worktree `../exp-rs-foundation-test-portability-and-provenance-202612` · branch `zcode/foundation-test-portability-and-provenance-202612`

## 1. Git baseline

- `git fetch origin --prune` → exit 0。
- `origin/master` = `8de0c23f442541b1599363d40c254c8ed5978e65`（= GOAL 基线 `8de0c23f4`，2026-12-22）。
- `git log --oneline 8de0c23f4..origin/master` → **空**（master 无新提交；与 GOAL 基线一致）。

## 2. gh 登录态

- `gh auth status` → Logged in to github.com account WindWang2（keyring），Linux 宿主无需 APPDATA 修正。接口调用全部一次成功，无 EOF 重试。

## 3. 开放 PR（Phase 0 时点：3 个，GOAL 基线为 2 个）

| PR | base | head | 与本 track 的交集 |
| --- | --- | --- | --- |
| #2863 OCR P0 14 + P1 17 | master | zcode/p0-batch-202612 | `src/operators/runtime/provenance_verify.cpp`（bounded-parse #2759 hunk，与本 track 的 #2795 无关→不改该文件）；`src/processing/framework/run_record_store.cpp`（本 track 计划零改动）；`tests/test_autosave_store.cpp`、`tests/test_notification_store.cpp`（unconditional POSIX，但文件在 #2863 清单 → `deferred-owned-by-2863`）；`tests/test_env_doctor.cpp`（already-guarded，无交集） |
| #2864 P1 batch 2 | zcode/p0-batch-202612（stacked） | zcode/p1-batch2-202612 | `src/data/governance/repro_bundle.cpp`（#2837 相关 → 保持 `deferred-owned-by-2864`）；`tests/test_stac_cog_batch.cpp`（#2864 改的是 COG batch 逻辑，本 track 改的是其 setenv/unsetenv 行——行级无重叠，rebase 时留意） |
| #2866 网络边界与凭据（GOAL 03） | master | zcode/security-network-and-credentials-202612 | 认领 #2849 的治理脱敏正文（`tests/test_governance_ocr_p1_2849.cpp` + `docs/security/network-boundaries.md`）；**不含** `pi/knowledge/**`、`docs/agent/**` → 本 track 的 #2849 文档切片（凭据形态说明 + 网络边界文档互链）仍归属本 track |
| 覆盖度检查 | — | — | 无任一 PR 覆盖本 Mission ≥ 50%（#2866 与本 track 仅 #2849 一条切片重叠，14 条中占 1/14 ≈ 7%）→ 继续执行 |

## 4. 14 条认领 issue 全文要点（`gh issue view` 逐条取回，均 OPEN、均未认领）

| Issue | 状态 | 目标文件 | 缺陷与复现（正文要点） |
| --- | --- | --- | --- |
| #2800 | OPEN | `tests/cli_data_doctor.py:242` | Windows `subprocess.Popen.send_signal(signal.SIGINT)` 抛 ValueError（只支持 SIGTERM）；Popen 后无异常路径 kill/wait 清理；CLI 子进程可能残留运行 |
| #2802 | OPEN | `tests/test_chunk_resume_11.cpp:628-630` | Windows 命令 `set VAR="value"` 把引号写进环境变量，crash child 的 scratch/state/output 路径失效；正确写法 `set "VAR=value"` |
| #2803 | OPEN | `tests/test_dem_z_offset.cpp:57` | RPC 夹具 `LINE_NUM_COEFF=0 1 0 0.5`（高度项进 line/latitude），测试却期望 longitude 变化、latitude 不变——期望轴写反；应期望 `x1-x0==0`、`y1-y0==+5e-5` |
| #2807 | OPEN | `tests/test_provider_http.cpp:438-471` | 仍断言"无 dispatcher 线程拒绝"契约（`requestsServed==0`、`!message.empty()`）；现行 `http_provider.cpp:101-130` 是 marshalling 到 session dispatcher 并发请求——测试与实现相反，确定性失败 |
| #2809 | OPEN | `tests/test_r18_e_batch_cli.cpp:22,31-37`、`test_r18_e_teaching_state.cpp:31,78-83`、`test_r18_e_completion_ledger.cpp:23,66-70` | 三目标无条件 `#include <unistd.h>` + `::getpid()`，无 `_WIN32` 分支；建议 `QCoreApplication::applicationPid()` / `_getpid()` 分支（与 test_r16_a_faultlab 一致） |
| #2810 | OPEN | `tests/test_r27_t04_export_atomic.cpp:24` | `unistd.h` 在 `#ifndef _WIN32` 之外，只有 `::geteuid()` 调用有守卫；include 需同守卫 |
| #2811 | OPEN | `tests/test_r29_t02_published_claim.cpp:357` | `unistd.h` 有非 Windows 分支，但 `::getpid()` 无守卫；临时目录名 `sicnu-r29-t02-r8-<pid>`；建议复用 `tests/support/exprs_test_env.h` 的 `localPid()` |
| #2812 | OPEN | `tests/test_r31_t01_model_identity.cpp:143` | 全局初始化器 `HttpAllowPrivateEnv() { setenv("SICNU_HTTP_ALLOW_PRIVATE","1",1); }` 无平台分支；建议 `qputenv` 或 `_putenv_s` + 恢复旧值（参照 test_autonomy_gate.cpp:64-87） |
| #2813 | OPEN | `test_safe_mode.cpp:14,24,125-131`、`test_run_record_store.cpp:26,49`、`test_recent_projects.cpp:12,22`、`test_recovery_dialog.cpp:22,45`、`test_r35_t04_resume_store.cpp:24-26,76` | 五目标无条件 `unistd.h`/`getpid`/`setenv`/`unsetenv`；`resume_store` 只保护了 include 未保护调用点 |
| #2814 | OPEN | `test_start_page_dialog.cpp:25,50`、`test_stac_cog_batch.cpp:139-146`、`test_stac_cog_validation.cpp:131-193`、`test_spatial_notifications_tool.cpp:143-153` | getpid/setenv/unsetenv 直调 + POSIX socket/`::close` HTTP fixture；建议 `_getpid`、`qputenv/qunsetenv`、`QTcpServer` 或 Winsock 适配；CMake 注册行无平台守卫 |
| #2815 | OPEN | `tests/test_stac_object_details_dialog.cpp:54` | fixture 把 `thumb.png"><h1>injected<x x="` 直接当真实文件名创建——Windows 非法字符使 `QFile::open` 在 REQUIRE 失败；应使用合法临时文件名，恶意串留在 href/URL |
| #2833 | OPEN | `tests/CMakeLists.txt:22920-22924`、`tests/test_cli_batch_manifest.cpp:84+` | macOS lane 正则 `test_platform_portability|test_portability_source_contract|cli_batch` 只命中 monolithic alias，12 个 `[cli_batch]` tag cases 漏跑；建议 `-L tier=platform` + 同 label alias 或 TEST_PREFIX；本 track 的写范围修复 = 使目标名/CTest 用例名与正则一致（不改 .github/workflows/**） |
| #2834 | OPEN | `src/processing/framework/output_export.cpp:1393-1458`、`src/cli/outputs_commands.cpp:444-524` | split 分支 `continue` 绕过 `format != Native` 转换；CLI 仍接受 `--split-size=1 --format=cog` 并报告 cog；建议显式拒绝 `splitSizeBytes>0 && format!=Native` + 组合 e2e 测试 |
| #2795 | OPEN | `scripts/verification_ladder.py:278` | CTest resume 身份只纳入 CTestTestfile.cmake + `*_include.cmake`；"改测试函数体→重建（HEAD 不变）→resume"复用旧 passed，`OVERALL: PASSED` 虚假；建议身份纳入已注册测试可执行文件路径/大小/mtime/内容 hash + 源码 |

### 处置规则（来自 GOAL Autonomy defaults 2）

- #2801/#2804/#2805 → `deferred-owned-by-2863`（不在本 track issue 表内）。
- #2837 → `deferred-owned-by-2864`（WP D 只复核：#2864 合入后核对其 hunk 是否覆盖 issue 建议的 intent-journal 顺序）。
- #2849 → 文档切片归本 track（`pi/knowledge/**` + `docs/agent/**` 凭据形态说明、与 `docs/security/network-boundaries.md` 互链）；正文修复已由 #2866 认领（`fixed` 状态以其 PR 为准）。

## 5. POSIX 使用面盘点（主代理 + 子代理 #1 独立复算合并）

方法：`git grep`（GOAL 第 5 步三条命令）+ 预处理守卫栈分析（`#if(n)def _WIN32` / `Q_OS_WIN` / `Q_OS_UNIX` / `__linux__` / 项目宏门控）+ `tests/CMakeLists.txt` 的 `if(NOT WIN32)` 包含性栈。两轮独立计算：主代理初版分类器（要求 `::` 前缀的调用）与子代理 #1 手工逐文件审计各自产出后交叉合并；裸调用（无 `::` 前缀的 `setenv(...)` 等）以 GOAL 原文 grep 模式（`::?`）复核补齐——初版两轮均漏裸调用，已在 #2812/#2814 四文件上修正。

原始命令输出（基线 `8de0c23f4`）：

- `git grep -l -E '#include <unistd\.h>' -- tests` → **79 文件**
- `git grep -l -E '::?(getpid|geteuid|getuid|setenv|unsetenv|fork|kill)\(' -- tests` → **65 文件**（GOAL 基线表载 getpid 单符号 37 文件，口径为单符号）
- `git grep -l -E 'SIGINT|SIGTERM|SIGKILL' -- tests` → **19 文件**
- `git grep -l -E '#include <(signal|sys/wait|sys/socket|netinet/in|arpa/inet|pwd|dl)\.h>' -- tests` → **20 文件**
- 命中总数含仅注释/字符串命中（9 个文件，排除出分类）与 Python（cli_data_doctor.py 单列）。

### 5.1 would-fail（无条件 / 部分守卫，且目标在规范 MSVC 构建中编译 = ALLPLATFORMS）→ 本 track 迁移

| # | 文件 | 命中（行号:符号） | 分类 | issue |
| --- | --- | --- | --- | --- |
| 1 | `tests/test_r18_e_batch_cli.cpp` | L22 unistd.h；L34 ::getpid | unconditional | #2809 |
| 2 | `tests/test_r18_e_teaching_state.cpp` | L31 unistd.h；L95 ::getpid | unconditional | #2809 |
| 3 | `tests/test_r18_e_completion_ledger.cpp` | L23 unistd.h；L69 ::getpid | unconditional | #2809 |
| 4 | `tests/test_r18_e_golden_loop.cpp` | L25 unistd.h；L50 ::getpid | unconditional | 未列号（同根因 #2809） |
| 5 | `tests/test_r27_t04_export_atomic.cpp` | L24 unistd.h 无守卫；L126 ::geteuid 有守卫 | partially-guarded | #2810 |
| 6 | `tests/test_r29_t02_published_claim.cpp` | L35-37 include 有守卫；L357 ::getpid 无守卫 | partially-guarded | #2811 |
| 7 | `tests/test_r31_t01_model_identity.cpp` | L143 裸 setenv（全局初始化器）；无 POSIX include | unconditional | #2812 |
| 8 | `tests/test_safe_mode.cpp` | L14 unistd.h；L24 ::getpid；L125/127/129 ::setenv；L131 ::unsetenv | unconditional | #2813 |
| 9 | `tests/test_run_record_store.cpp` | L26 unistd.h；L49 ::getpid | unconditional | #2813 |
| 10 | `tests/test_recent_projects.cpp` | L12 unistd.h；L22 ::getpid | unconditional | #2813 |
| 11 | `tests/test_recovery_dialog.cpp` | L22 unistd.h；L45 ::getpid | unconditional | #2813 |
| 12 | `tests/test_r35_t04_resume_store.cpp` | L24-26 include 有守卫；L76 ::getpid 无守卫 | partially-guarded | #2813 |
| 13 | `tests/test_start_page_dialog.cpp` | L25 unistd.h；L50 ::getpid | unconditional | #2814 |
| 14 | `tests/test_stac_cog_batch.cpp` | L139/144 setenv、L146 unsetenv（裸调用，无守卫） | unconditional | #2814（文件亦在 #2864 清单，行级无重叠） |
| 15 | `tests/test_stac_cog_validation.cpp` | L186/191 setenv、L193 unsetenv；L131-168 POSIX socket/bind/listen/getsockname/accept/::close | unconditional | #2814 |
| 16 | `tests/test_spatial_notifications_tool.cpp` | L143 setenv；L153 unsetenv | unconditional | #2814 |
| 17 | `tests/test_crash_record.cpp` | L14 unistd.h；L24 ::getpid | unconditional | 未列号 |
| 18 | `tests/test_challenger_m2_1_harness.cpp` | L129 ::getpid（无 include，传递包含） | unconditional | 未列号 |
| 19 | `tests/test_core_failure_injection_r4.cpp` | L47-48 sys/stat.h+unistd.h 无守卫；L101 ::geteuid 有守卫 | partially-guarded | 未列号 |
| 20 | `tests/test_r32_t05_ops_sdk.cpp` | L515/588 ::unsetenv；L517/528-530/557/590-603 ::setenv 无守卫 | partially-guarded | 未列号 |
| 21 | `tests/test_stac_object_details_dialog.cpp` | L54 恶意文件名 fixture（非 POSIX） | runtime-fixture | #2815 |
| 22 | `tests/test_chunk_resume_11.cpp` | L628-630 `set VAR="value"`（POSIX 部分已守卫） | windows-quoting | #2802 |
| 23 | `tests/cli_data_doctor.py` | L242 send_signal(SIGINT) | python | #2800 |

### 5.2 windows-gated（文件内 unconditional，但目标注册在 `if(NOT WIN32)` 内——规范 MSVC 构建不编译它们；扫描脚本单列 `windows_gated_posix=N`，不计入 `unconditional_posix`）

| 文件 | 命中摘要 | CMake 证据 |
| --- | --- | --- |
| `tests/test_execution_benchmarks.cpp` | L52-55 arpa/inet+netinet+sys/socket+unistd | tests/CMakeLists.txt L5464 `if(NOT WIN32)` |
| `tests/test_surface_parity_r4.cpp` | L24 unistd.h；L75 ::getpid | NOWIN32 注册 |
| `tests/test_runtime_pool_recovery_r5.cpp` | L279/516/688/862/891 ::kill(pid, SIGKILL) | L18384-18424 块内 |
| `tests/test_workflow_cache_e2e.cpp` | L1116 ::kill(SIGSTOP)；`#ifdef SICNU_CLI_BINARY` 区内 | L12279-12304 |
| `tests/test_mlops9_cli_record.cpp` | L34 sys/wait.h | L5596-5615 |
| `tests/test_r15_B_cli_private_network.cpp` | L29-30 sys/wait+unistd；L97 ::waitpid | L12093-12103 |
| `tests/fixtures/fake_python_worker.cpp` | L54 unistd；L109/119/210/259 ::getpid；L134 ::kill(SIGKILL) | L18384 块内 |
| `tests/support/mini_cog_server.h` | L9-13 arpa/inet+netinet+sys/socket+sys/time+unistd | 两个 includer 均 NOWIN32 |
| `tests/test_exprs_external_process.cpp` | L123 ::waitpid；L194 SIGTERM（include 有守卫） | NOWIN32 |
| `tests/test_exprs_plugin_system.cpp` | L85 ::getpid；L129-130 ::setenv 静态初始化器（include 有守卫） | NOWIN32 |

### 5.3 deferred-owned-by-2863（文件内 unconditional，但文件在开放 PR #2863 清单 → 不改；扫描脚本 `--exclude` 清单）

| 文件 | 命中摘要 | 理由 |
| --- | --- | --- |
| `tests/test_autosave_store.cpp` | L17 unistd.h；L28 ::getpid | 文件 ∈ #2863 清单（#2801 认领） |
| `tests/test_notification_store.cpp` | L13 unistd.h；L28 ::getpid | 文件 ∈ #2863 清单（#2804 认领） |

### 5.4 already-guarded（63 文件，MSVC 可编译；代表样本：`exprs_test_env.h`、`http_range_server.h`、`test_chunk_resume_11.cpp` POSIX 段、`test_autonomy_gate.cpp` 双分支、`test_faultlab.cpp`、`exit_drain.cpp` 项目宏门控等）——完整清单见子代理 #1 报告（EVIDENCE.md Phase 0 附录存档）；扫描脚本对它们输出 0。

## 6. provenance 接线点盘点

| 接线点 | 事实（文件:行） | 本 track 动作 |
| --- | --- | --- |
| 终态汇聚写点 | `src/processing/framework/task_center.cpp:1252-1265`：`fireTaskCompletionCallbacks` 构造 `TerminalRun`，`run.sourceTag = snapshot.source`；`recordTerminalRun` 恰好一次 | 无签名改动；写点消费 `def.surface` |
| pipeline 步骤创建 | `task_center.cpp` `submitPipeline`（L4529 起）步骤 `AlgorithmTaskInfo` **从不设置 `info.source`** → 空串 → `runSurfaceFromSourceTag("")` → Gui（`run_record.cpp:131-145` 的 machinery/unknown 回退）= D-08 已知偏差根因 | `WorkflowDefinition` 增可选 `surface`（默认空）；`submitPipeline` 写点处 `info.source = QString::fromStdString(def.surface)`；CLI runner 提交前置 `surface="cli"`（透传，不改调度/优先级/审批） |
| surface 词表映射 | `run_record.cpp:131 runSurfaceFromSourceTag`：cli→Cli、mcp→Mcp、agent/pi→Pi、其余→Gui | 不新增取值 |
| dispatcher 注记 | `tool_call_dispatcher.cpp:737` `noteTaskSurface(taskId, mSourceTag)`；store 消费于 `run_record_store.cpp:843-852`（note 优先于 sourceTag） | 复用既有机制，不改 |
| pipeline runner 提交 | `src/cli/rs_pipeline_runner.cpp:631` `WorkflowRunCoordinator::startTrackedPipeline(def, false)`；resume 路径 `coordinator.resumeRun(runId,...)` → `workflow_run_coordinator.cpp:1518` `startTrackedPipeline(remaining, true, runId)` | 两条路径均在提交前把 def.surface 置 `cli`（runner 侧设置；resume 由 coordinator 重载透传） |
| store path provider | `run_record_store.h:148` `setRunRecordStorePathProvider`（懒打开 provider，`run_record_store.cpp:370-387 ensureOpenLocked`）；**全仓无任何调用者**；GUI 的持久化来自 `run_history_dialog.cpp:217-232` 面板轮询主动 `store.open(path)`（provider 闭包 `main_window_docks.cpp:538-546` 从 `ProjectContext::workspaceService` 解析）；headless 进程 = memory-only | WP C：`mcp_server.cpp` `McpServer::start`（L688）一处接线安装 provider（`AgentServices::instance().workspaceService()` 可空指针 → 空 = memory-only） |
| MCP server 初始化 | `src/agent/mcp_server.cpp:688-704 McpServer::start`；`AgentServices`（`src/agent/workspace_state.h:40-55`）持有 `WorkspaceService*`（可空） | 一处接线 |
| ladder resume 身份 | `scripts/verification_ladder.py:278-302 ctest_registration_identity`：只哈希 CTestTestfile.cmake + `*_include.cmake` 内容；`item_identity`（L304-317）；resume 比较于 main 循环 L656-667；状态文件 `<build-dir>/verification-ladder-state.json` | WP D：身份纳入已注册测试可执行文件（路径+大小+mtime，从 `*_include.cmake` 的 `TEST_EXECUTABLE` 解析）+ 测试源码树内容哈希；行为回归测试 |
| Catch2 discovery 结构 | `<build>/tests/*_include.cmake` 含 `TEST_EXECUTABLE [==[<build>/<name>]==]`（二进制位于 build 根，非 tests/ 子目录）；`.build/linux-dev/tests` 实测 6134 个注册项 | 解析器据此枚举注册二进制 |

## 7. OCR 索引与上游 review

- #2861（OCR 深审索引）正文要点：全项目深审、批次 V04–V17、reports/TE-*/xcut/X-* 分片、基线 `8de0c23f4`；14 条 issue 原文均含 `provenance: first-party` 与来源分片锚点。
- `review/PROMPT_DEFECTS.md` Part II：24 track 事实标准（L1：一次性 epic/PR 不合并、master 只读、无 CI 本地证据、子代理只读、FAIL-honesty、review gate P0/P1=0）——本 track 的执行约束逐条吻合。
- `docs/agents/goal-template.md`：预算计量（时间戳/工具调用/文件数入 EVIDENCE.md）、存在性断言两条命令、措辞封闭清单。
- `.planning/feature-run-history-center-202612/PR_BODY.md`「未完成工作包」：D-08（pipeline 步骤 surface gui）+ MCP 会话本地两条偏差，与本 track WP C 一一对应；OUT_OF_SCOPE 节同源。
- `.planning/outputs-phase4-publish-convert-202612/PR_BODY.md`：WP B「导出即转换」契约（`--format=native|cog|pngw|kmz`、manifest 增补 format/derivedFrom）为 #2834 的契约基线。
- `docs/adr/0213-run-history-record.md`：Consequences「Known limitation (P3, documented)」明记两条后续项 → WP C 完成后更新该节。

## 8. CMake 注册行（迁移目标，`tests/CMakeLists.txt`）

全部 5.1 表中 1–20 的目标均为无条件（ALLPLATFORMS）注册；issue #2814 引用的注册行段（L740-756、L1924-1944、L2016-2029）确认无平台守卫。`tests/CMakeLists.txt` 本 track 仅允许 LABELS 与条件编译行改动（#2833 的 #2633 目标名/正则一致性属 GOAL 写范围单独条款）。

## 9. Windows 不适用预登记（Autonomy default 2）

- 5.1 表内全部迁移文件均给出 Windows 等价（可移植层/QTcpServer/合法文件名/cmd 引号/console-control 中断），无静默排除。
- 追加登记 1 条（WP D 执行中发现）：`tests/test_buildci_ocr_p1_2795.cpp` — #2795 行为回归需以 POSIX shell stub 冒充 `ctest`（PATH 注入），Windows 无等价 stub 形态（.bat 不能被 CreateProcess 以裸名解析）。整文件 `#ifndef _WIN32` 条件编译排除；其保护的身份数学本身在 ladder 脚本内，平台无关。

## 10. 子代理 #1 独立复算结论（摘要）

- 复算得 unconditional 21 / partially-guarded 7 / already-guarded 63（.cpp/.h）+ Python 1 + 仅注释 9；与本节 5.1–5.4 合并结果一致（差异全部源于初版 `::` 前缀限制，已由 GOAL 原文 grep 模式复核修正）。
- 开放 PR 交集：`test_autosave_store.cpp`、`test_notification_store.cpp`（→ 5.3）；`run_record_store.cpp`、`provenance_verify.cpp` ∈ #2863（本 track 零改动计划）；`test_stac_cog_batch.cpp` ∈ #2864（行级无重叠）。
- MSVC 影响面注记：5.2 表 10 文件不参与规范 MSVC 构建；5.1 表 1–20 全部真实失败。
