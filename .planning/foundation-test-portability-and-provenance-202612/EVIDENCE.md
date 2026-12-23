# EVIDENCE — foundation-test-portability-and-provenance-202612

证据政策：每条能力断言 = 一条本地命令 + 退出码，或显式 `not-executed`。

## Phase 0（2026-12-24）

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | origin/master = 8de0c23f442541b1599363d40c254c8ed5978e65 |
| `git log --oneline 8de0c23f4..origin/master` | 0 | 空（无新提交） |
| `gh auth status` | 0 | WindWang2 keyring 登录 |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | 3 个开放 PR：#2866（新增）、#2864、#2863 |
| `gh pr view 2863/2864/2866 --json files` | 0 | 文件清单见 BASELINE §3 |
| `gh issue view <n>` ×16（14 认领 + #2837 + #2849） | 0 | 全部 OPEN；#2800/2802/2803/2807/2809/2810/2811/2812/2813/2814/2815/2833/2834/2795 均未认领 |
| `git grep -l -E '#include <unistd\.h>' -- tests` | 0 | 79 文件（与 GOAL 基线一致） |
| `git grep -l -E '::?(getpid\|geteuid\|getuid\|setenv\|unsetenv\|fork\|kill)\(' -- tests` | 0 | 65 文件 |
| `git grep -l -E 'SIGINT\|SIGTERM\|SIGKILL' -- tests` | 0 | 19 文件 |
| POSIX 守卫分类（预处理栈分析） | 0 | would-fail 20 C++ 文件 + fixture 1 + quoting 1 + python 1；windows-gated 10；deferred-2863 2；already-guarded 63（BASELINE §5） |
| `git worktree add ../exp-rs-foundation-test-portability-and-provenance-202612 -b zcode/foundation-test-portability-and-provenance-202612 origin/master` | 0 | HEAD 8de0c23f44 |
| `git check-ignore .planning/foundation-test-portability-and-provenance-202612/GOAL.md` | 1 | 无输出 = 未被忽略（`-v` 形态输出的是 `!` 白名单模式本身；提交后复跑 `-v` exit 1，见下） |

### 首次 commit 前白名单自检（runbook 第 2 步）

- `git check-ignore -v .planning/foundation-test-portability-and-provenance-202612/GOAL.md`（提交前）：exit 0，输出 `.gitignore:983:!.planning/foundation-test-portability-and-provenance-202612/*.md` —— 匹配到的即白名单否定模式（未提交文件会显示否定匹配；对照既有 track `feature-session-resilience-202612/GOAL.md`（已提交）同命令 exit 1 无输出）。**实质判定用 plain 形态 exit 1（未被忽略）+ 提交后 `-v` exit 1 复核**。

## 预算节

| Phase | 结束时间 | 工具调用数（近似） | 触及文件数 | 包线 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 0 | Phase 0 收盘时回填 | ~40 | 7（.gitignore + 6 planning） | 22M | 正常 |

## 子代理记录

| # | 职责 | 状态 | 产出 |
| --- | --- | --- | --- |
| 1 | Phase 0 基线审计（POSIX 分类独立复算 + PR 交集） | completed（316s，30 工具调用） | 21 unconditional / 7 partial / 63 guarded 独立复算 + CMake 门注记 + PR 交集表；其 `::` 前缀 grep 漏裸调用由主代理以 GOAL 原文模式修正（D-02）；完整报告存档于本文件末尾附录 |

## OUT_OF_SCOPE

（空 —— 发现即追加）

## 附录：子代理 #1 完整报告

（独立复算报告全文由主代理归纳进 BASELINE §5/§10；原始报告文本见会话记录。关键修正项：`test_chunk_resume_11.cpp` POSIX 段 already-guarded（#2802 仅引号问题）；8 个"无命中"点名文件中 4 个系裸调用漏检（#2812/#2814 修正），其余 4 个（#2803/#2807/#2815/#2833 目标）确无 POSIX 用法——其缺陷为逻辑/fixture/注册类。）

## Phase 1–4 实现证据（构建验证见 Phase 5 节）

| 工作包 | 变更 | 验证命令 → 结果 |
| --- | --- | --- |
| A 可移植层 | `tests/support/sicnu_test_portability.h`（pid/setEnv/unsetEnv/ScopedEnv）+ `tests/test_support_portability.cpp`（3 cases）+ 17 文件迁移（BASELINE 5.1 表 1–20 中全部 C++ 项；#2815 fixture 文件名；#2802 cmd 引号） | `python3 scripts/dev/scan_posix_in_tests.py --root tests` → exit 0，`unconditional_posix=0`（windows_gated=7、deferred=2、clean=1729） |
| B 诚实性 | #2800 cli_data_doctor.py（CTRL_BREAK 分支 + finally 回收；语法 `ast.parse` → OK）；#2803 dem_z_offset 期望轴（Δlat=−5e-5，Δlon=0）；#2807 provider_http 改断言 marshalling 成功路径；#2833 TEST_PREFIX `test_cli_batch_manifest::` | 待 Phase 5 ctest |
| C provenance | `workflow_types.h` `WorkflowDefinition::surface`；`task_center.cpp` 写点 1 行消费；`workflow_run_coordinator.{h,cpp}` resume 链 surface 透传；`rs_pipeline_runner.cpp` fresh+resume 置 `cli`；`mcp_server.cpp` start() 一处 provider 接线；回归 `test_processing_ocr_p1_surface`（cli/gui 双 SECTION）+ `test_agent_ocr_p1_mcp_persist`（store 级持久化 + wiring 源码契约） | 待 Phase 5 ctest |
| D 契约 | `ExportStatus::SplitFormatConflict`（wire `EXPORT_SPLIT_FORMAT_CONFLICT`）+ 入口 NOTHING-created 校验 + CLI 早拒/尾部映射/ValidationFailure；ladder `ctest_registration_identity` 扩展（注册二进制 path/size/mtime + 测试源码内容 sha256）；回归 `test_output_export_ocr_p1_2834`（4 SECTION）+ `test_buildci_ocr_p1_2795`（stub ctest 4-run 行为验证，POSIX-only 登记 BASELINE §9） | 待 Phase 5 ctest；`python3 scripts/verification_ladder.py --help` → exit 0 |
| #2837 复核 | 缺陷确认：`output_retention.cpp:614→667→691`（archive）、`:832→881→892`（restore）先移动后提交；#2864 明示「未覆盖」→ 状态 `deferred`（D-13） | `gh pr view 2864 --json body`（正文「未覆盖（后续批次）」含 #2837）；`sed -n` 行序证据如上 |
| 文档 | ADR 0213 后续项闭合记录；CHANGELOG 条目；`pi/knowledge/spatial-algorithm-guide.md` #2849 凭据形态节；`docs/agent/tool-contracts.md` 互链 | `grep -c "Remote URLs can carry" pi/knowledge/spatial-algorithm-guide.md` → 1 |

### OUT_OF_SCOPE 发现

- `src/agent/spatial_tools/governance_tools.cpp:1137-1138`：`exportOutputsToDirectory(...)` 的返回值被丢弃（未赋给 `result`），其后的 `result.status` 读取的是陈旧值。P2（mcp 工具层导出报告可能失真），不在本 track 写范围（该文件属 03/04 邻域），未修改。记录于此供后续 track 认领。
- 构建期资源监控：共享宿主上另有 track（p0-batch）并发构建；本 track 严格 `-j2`，load 峰值 3.69（16 核），内存 3.9% — 未触发降级线（RSS>70% 或 load>24）。监控日志 `.build/build_resources.log`。

### 扫描器自校准记录（Phase 1 内发现并修复，全部有 rerun 证据）

1. 初版把 `#include` 行当预处理指令跳过 → 无守卫 POSIX 头文件漏检（test_execution_benchmarks / mlops9_cli_record / mini_cog_server 等 3 文件曾假阴性）。修复：指令行也做 POSIX_HEADERS 检查。rerun: windows_gated 7→9。
2. `GuardState::effective()` 把 project-macro gate 折叠成 `none` → macro 命中被静默丢弃（test_workflow_cache_e2e 的 `::kill`）。修复：`any(macro)` 短路为可区分的 `macro` 态。rerun: macro_gated 0→11。
3. `#elif` 一律记 undecided → `#elif defined(__linux__)` 等真实平台分支被误报 macro。修复：`classify_condition` 复用于 `#if`/`#elif`。rerun: macro_gated 11→10（perf_observatory/http_s3/offline_probe 归位）。
4. 头文件 include guard（`#ifndef FOO_H`）与 `#ifdef Q_OS_UNIX` 未识别 → 整文件误报 macro。修复：INCLUDE_GUARD_RE 启发式 + `#ifdef/#ifndef` 的 nix 词表。rerun: macro_gated 10→4（残余 4 文件均为真实 project-macro 门控：SICNU_TEST_EXIT_DRAIN / SICNU_TEST_CRASH_REPORT / SICNU_CLI_BINARY — MSVC 下宏未定义整段编译排除，如实披露）。
最终口径：`unconditional_posix=0`（exit 0）、windows_gated=9、deferred=2、macro_gated=4、clean=1731 — 与子代理 #1 独立审计完全对齐。

## Phase 5 · 测试收口与认证（全部命令 + 退出码实录）

### 构建

| 命令 | 退出码 | 结果 |
| --- | --- | --- |
| `cmake --preset linux-dev`（configure，含新增目标） | 0 | 全量图 2941 步 |
| `cmake --build --preset linux-dev --target <33 个 WP 目标> -j 2` | 初跑 1 → 修复 3 轮后 **0** | 修复：mcp_server 补 `data/governance/workspace_service.h`（不完全类型）；两个新测试 API 对齐（`RunRecord::status`、`RunSurface` 枚举）；表面复用 `sicnu_test_portability.h` 链接 |
| `cmake --build --preset linux-dev --target cli_outputs_fixture -j 2` | 0 | gate 6 的 cli_outputs 族前置 |

### Completion gate 逐条（QT_QPA_PLATFORM=offscreen，CTEST_PARALLEL_LEVEL=1，-j1）

| Gate | 命令（字面） | 退出码 | 结果 |
| --- | --- | --- | --- |
| 1 可移植层自测 | `ctest -R 'test_support_portability' -j1` | **0** | 100%（3/3） |
| 2 无条件 POSIX 归零 | `python scripts/dev/scan_posix_in_tests.py --root tests` | **0** | `unconditional_posix=0`；windows_gated=9、macro_gated=4、deferred=2、clean=1731；**verified-on: static**（逐文件清单：`--verbose` 输出存 `/tmp/scan_evidence.txt` 口径一致，最终态汇总同上） |
| 3 迁移目标（字面正则） | `ctest -R '_ocr_p1_(2802\|2809\|2810\|2811\|2812\|2813\|2814\|2815)\|test_chunk_resume_11\|test_r27_t04_export_atomic\|test_r29_t02_published_claim\|test_r31_t01_model_identity' -j1` | 8（4/5） | **r31 的 1 例失败为 master 既有缺陷**：将 `tests/test_r31_t01_model_identity.cpp` 还原为 `origin/master` 版本重建后同样失败（`cachedSessionCount()` 2≠1，直接释放按 load identity 未驱逐）——master-revert 证明与本 track 无关；本 track 对该文件只改 include+setenv 形态（行为逐字节等价）。OUT_OF_SCOPE 记录在案（见下） |
| 3 扩展（全部迁移目标，R3-P2-1 处置） | `ctest -R '<24 个迁移/回归目标精确名>' -j1` | **0** | **100%（99/99）** |
| 4 测试诚实性（字面正则） | `ctest -R '_ocr_p1_(2800\|2803\|2807\|2833)\|cli_data_doctor\|cli_batch_manifest' -j1` | **0** | 100%（13/13，含 cli_data_doctor SIGINT 用例真实跑通） |
| 4 #2833 计数 | `ctest -N -R cli_batch_manifest` | **0** | **Total Tests: 12**（≥12 ✓，修复前 0） |
| 5 provenance（字面正则） | `ctest -R '_ocr_p1_(surface\|mcp_persist)\|test_run_record\|test_run_history' -j1` | **0** | 100%（26/26）：CLI pipeline 步骤 surface==cli；空 surface 回退 gui；MCP 进程记录跨会话可读；provider wiring 源码契约 |
| 6 导出与验证（字面正则） | `ctest -R '_ocr_p1_(2834\|2795)\|cli_outputs' -j1` | **0** | 100%（7/7，含 cli_outputs 全族 + 两个新回归） |
| 6 ladder --help | `python scripts/verification_ladder.py --help` | **0** | argparse 正常 |
| 7 issue 处置表 | PR_BODY.md 14 行 | — | 每行恰一状态，`open` 行数 = 0 |
| 8 无 CI | `git diff --name-only origin/master -- .github` | — | **空** |
| 9 三份审查 | REVIEW_LOG.md | — | #1/#2/#3 齐备；终态 P0=0、P1=0（R2-P0-1/R3-P0-1 均已修）；`grep -cE '\| P0 \|\| P1 \|.*open'` → 0 |
| 10 不可判定词 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | — | **0** |

### Gate 3/5/6 运行期发现的修复（全部已复跑绿）

1. `test_support_portability` 缺 CTest 名前缀（plain sicnu_add_test 不带名字）→ 注册行补 `TEST_PREFIX "test_support_portability::"`。
2. `OneShotJsonServer`（#2814 QTcpServer 重写）信号驱动版等不到客户端事件循环 → 改后台线程阻塞式 `waitForNewConnection`（保留 QTcpServer 平台中立）；复跑 8/8。
3. `test_output_export_ocr_p1_2834` 布局：源文件与 dest 同目录触发 governed-tree overlap 拒绝 → 源移入 `source_dir/` 子目录（与 split_resume 布局一致）；复跑全绿（28 断言）。
4. `test_buildci_ocr_p1_2795`：resume-only 轮的 ladder 按诚实守卫（"无新执行 ≠ pass"）合法退出 1 → 测试对 run2/run4 断言 exit 1 + JSON 计数；`std::system` 原始 wait status 归一化 `WEXITSTATUS`；ctest 的 PYTHONHOME 钉定与子进程 python 冲突 → `env -u PYTHONHOME -u PYTHONPATH` 剥离；`<iostream>` 补 include。复跑全绿（14 断言）。

### OUT_OF_SCOPE（新增）

- **P2（master 既有）** `test_r31_t01_model_identity` 的 "directed unload" 用例在 master 上确定性失败（`registry.release("http", loadIdentityA)` 后 `cachedSessionCount()==2`）：master-revert 重建实证。产品侧 `ModelRuntimeRegistry` 的 directed release 语义或测试期望二者其一有错，归后续 track 认领；`tests/warper_test_helpers.h` 的 RPC00B 系数序注释同样 pre-existing 错误（R2-P2-2）。
- `src/agent/spatial_tools/governance_tools.cpp:1137` 丢弃 `exportOutputsToDirectory` 返回值（Phase 1 记录，未改）。

### 资源

- 构建监控 `.build/build_resources.log`：load 峰值 ~5.9（16 核；降级线 24）、构建 RSS 峰值 ~2.4 GB（宿主内存降级线 70%）——全程未触发降级，`-j2` 恒定。

### 存在性断言（runbook 第 5 步）

```
for f in GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do
  grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"; done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
→ 无输出（pass）

grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' … | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
→ 无输出（pass）
```

### git status --porcelain（实现 commit 前，52 行）

```
 M .planning/foundation-test-portability-and-provenance-202612/BASELINE.md
 M .planning/foundation-test-portability-and-provenance-202612/DECISIONS.md
 M .planning/foundation-test-portability-and-provenance-202612/EVIDENCE.md
 M .planning/foundation-test-portability-and-provenance-202612/PR_BODY.md
 M .planning/foundation-test-portability-and-provenance-202612/REVIEW_LOG.md
 M CHANGELOG.md
 M docs/adr/0213-run-history-record.md
 M docs/agent/tool-contracts.md
 M pi/knowledge/spatial-algorithm-guide.md
 M scripts/verification_ladder.py
 M src/agent/mcp_server.cpp
 M src/cli/outputs_commands.cpp
 M src/cli/rs_pipeline_runner.cpp
 M src/processing/framework/output_export.cpp
 M src/processing/framework/output_export.h
 M src/processing/framework/task_center.cpp
 M src/workflow/workflow_run_coordinator.cpp
 M src/workflow/workflow_run_coordinator.h
 M src/workflow/workflow_types.h
 M tests/CMakeLists.txt
 M tests/cli_data_doctor.py
 M tests/test_challenger_m2_1_harness.cpp
 M tests/test_chunk_resume_11.cpp
 M tests/test_core_failure_injection_r4.cpp
 M tests/test_crash_record.cpp
 M tests/test_dem_z_offset.cpp
 M tests/test_provider_http.cpp
 M tests/test_r18_e_batch_cli.cpp
 M tests/test_r18_e_completion_ledger.cpp
 M tests/test_r18_e_golden_loop.cpp
 M tests/test_r18_e_teaching_state.cpp
 M tests/test_r27_t04_export_atomic.cpp
 M tests/test_r29_t02_published_claim.cpp
 M tests/test_r31_t01_model_identity.cpp
 M tests/test_r32_t05_ops_sdk.cpp
 M tests/test_r35_t04_resume_store.cpp
 M tests/test_recent_projects.cpp
 M tests/test_recovery_dialog.cpp
 M tests/test_run_record_store.cpp
 M tests/test_safe_mode.cpp
 M tests/test_spatial_notifications_tool.cpp
 M tests/test_stac_cog_batch.cpp
 M tests/test_stac_cog_validation.cpp
 M tests/test_stac_object_details_dialog.cpp
 M tests/test_start_page_dialog.cpp
?? scripts/dev/scan_posix_in_tests.py
?? tests/support/sicnu_test_portability.h
?? tests/test_agent_ocr_p1_mcp_persist.cpp
?? tests/test_buildci_ocr_p1_2795.cpp
?? tests/test_output_export_ocr_p1_2834.cpp
?? tests/test_processing_ocr_p1_surface.cpp
?? tests/test_support_portability.cpp
```
