# BASELINE — feature-platform-capabilities-phase2-202612

Captured: 2026-12-09 · worktree `/home/kevin/projects/rs-studio/exp-rs-feature-platform-capabilities-phase2-202612` · branch `zcode/feature-platform-capabilities-phase2-202612`

## 1. Git baseline

- `git fetch origin --prune` → exit 0。
- `origin/master` = `2ce21996d416994d94479ea8ad93ab0e94719a1a` — 与 GOAL 基线一致。
- `git log --oneline 2ce21996..origin/master` → 空(GOAL 落盘后基线无漂移)。
- Worktree 创建 exit 0:`git worktree add ../exp-rs-feature-platform-capabilities-phase2-202612 -b zcode/feature-platform-capabilities-phase2-202612 origin/master`。

## 2. `gh` 登录态

`gh auth status` → exit 0,已登录 `WindWang2`(keyring)。GOAL 的 Windows APPDATA 步骤不适用(Linux 主机),未触发 REST 降级路径。

## 3. 开放 PR 清单与重叠(Phase 0 步骤 3)

| PR | 标题 | 与本 track Write scope 的重叠 | Mission 覆盖 |
| --- | --- | --- | --- |
| #2262 | swarm-review sweep phase 2 | `pi/mcp_bridge.ts`(本 track 只读)、`tests/` 等;无本 track 独占写文件 | ≈0% |
| #2263 | W1 sweep 续 | `pi/mcp_bridge.ts`(只读)、`src/experiment/**` 等 — 无 Write scope 重叠 | ≈0% |
| #2264 | W1-18 cluster | `.planning/issues-sweep-20261206/**`、清扫修复文件 — 无 Write scope 重叠 | ≈0% |
| #2265 | OCR 委托审查出口门禁收敛(**基线后新增**,2026-12-08 16:17) | `src/app/dialogs/stac_browser_dialog.cpp`、`src/geospatial/cog/cog_remote.{h,cpp}` — 安全加固(SSRF 门禁),与二期批量校验为相邻不同目的的改动 | ≈0% |

结论:无 PR 覆盖本 Mission ≥ 50% → 继续。#2265 与工作包 D 的冲突风险见 DECISIONS.md D-002。

## 4. Review 材料可得性(Phase 0 步骤 4)

- `review/swarm-full-2026-11-10/FINAL_REPORT.md` → **不存在**(两份 checkout 均无 `review/swarm-full-2026-11-10/`)。其被引用的结论("上游 STAC parser 缺陷,UI 层不重复补偿")以 GOAL "Current state & evidence" 表为准并继续生效;政策本身已写入 WP D 实现约束。
- `review/r6/census-vocabulary.md` → 存在,已读(词汇表;对本期无新增约束,术语沿用)。
- `docs/ui-architecture.md`、`src/app/design_tokens.h`(`SicnuUi::Tokens`)、`docs/agents/goal-template.md`(存在性断言两命令)→ 存在,已定位。

## 5. ADR 0211(即 GOAL 所指 "ADR 0177" — 编号漂移,见 DECISIONS.md D-001)退出码表

来源:`docs/headless/README.md` "Exit codes (stable contract)" + `src/cli/cli_commands.h:34-48 exitCodeSymbol()`:

| code | symbol | meaning |
| --- | --- | --- |
| 0 | OK | success |
| 1 | GENERIC_ERROR | unclassified failure |
| 2 | VALIDATION_FAILURE | schema/contract failure |
| 3 | EXECUTION_FAILURE | operator/workflow step failed |
| 4 | CANCELLED | SIGINT/SIGTERM or cooperative cancel |
| 5 | MISSING_DEPENDENCY | unknown algorithm/model/plugin |
| 6 | INVALID_INPUT | malformed arguments / unreadable files |
| 7 | RUNTIME_UNAVAILABLE | core failed to initialize |

错误四元组:`[E-<exit>:<SYMBOL>] <reason>; expected: …; actual: …; hint: …`(text)/ `error_details = {code, expected?, actual?, hint?}`(JSON)。**缺参 = E-6 INVALID_INPUT**(README 原例即"--dataset-db <path> is required" → E-6)。

## 6. 一期 justified / deferred / OUT_OF_SCOPE 条目 → 工作包映射

(Phase 0 步骤 5;子代理 #1 全目录审计,主代理核验。一期无 `deferred` 状态条目;"欠账"性质的 justified 项为 R2-3 与 R2-4 两条 P2;一期 `EVIDENCE.md` 无 OUT_OF_SCOPE 节,PR_BODY "未完成工作包"节为空。)

| 来源(一期文件) | ID/标题 | 级别 | 一期处置 | 工作包 | 二期落点 |
| --- | --- | --- | --- | --- | --- |
| REVIEW_LOG.md:12 | R3-2 cog_validator env seam 超出 WP D 字面 | P2 | justified(D-010/D-015) | D | seam 已落地;PR #2265 未合入,基线仍为 master 语义(见 §3);批量队列在队列层实现单资产墙钟,不改 validateCogRemote 内部 |
| REVIEW_LOG.md:13 | R3-3 main_window.h/CMakeLists 机械注册超清单 | P2 | justified(D-015) | OUT_OF_SCOPE | 机械注册豁免沿用(二期新增测试/CMake 注册同款) |
| REVIEW_LOG.md:16 | R3-6 OneShotJsonServer accept() 无超时 | P3 | justified(上游兜底) | E(可选) | 不采纳:二期 E 复用既有 prompts_bridge 测试基建,不新增敌意主机面(YAGNI) |
| REVIEW_LOG.md:17 | R3-7 in-scope 支撑 hunk 未记 scope note | P3 | justified(D-015) | OUT_OF_SCOPE | 纯记录动作,无动作 |
| REVIEW_LOG.md:28 | **R2-3** "单资产 ≤ 20 s" 只约束 probe,无 per-asset 墙钟 seam | P2 | justified(显式 defer 到写范围外) | **D** | 二期 D 在批量队列层补 per-asset 墙钟(相位/资产边界 + cancelled 谓词),不改内核内部 |
| REVIEW_LOG.md:29 | **R2-4** doctor 30 s 预算/取消只在相位边界;inspect 阶段位于检查点之间 | P2 | justified | **A** | 二期 A 队列化时把取消/预算检查点下沉到 inspect 相位内(runDoctorImpl 的 DoctorRunControl 已支持,补检查点密度) |
| REVIEW_LOG.md:31 | R2-6 marshalTo QPointer TOCTOU(窄窗口) | P3 | justified(accepted-risk,与既有实践一致) | A(共用模式) | accepted-risk 延续;不强制加固;ownerKey 纪律沿用 |
| DECISIONS.md:13-21 | D-002 开放 PR 重叠剔除 + 机械注册保留 | 决策 | 已执行 | E(约束) | "不改既有 sidecar、只新增"约束在二期 E 继续有效 |
| DECISIONS.md:7-11 | D-001 swarm-full-2026-11-10 报告不存在 → UNDETERMINED | 决策 | 已按原则执行 | OUT_OF_SCOPE | 本期同样不存在(§4);继续按"UI 不补偿上游 parser"原则执行 |
| GOAL.md:61 | `resources/*` → track 05;`pi/mcp_bridge.ts` → track 03 | 机制 | 全程未触碰 | OUT_OF_SCOPE | 二期同样不写 pi/mcp_bridge.ts(与 #2262/#2263 对该文件的改动无冲突) |

小结:**B(CLI)与 C(可观测)无任何一期欠账落入,为净新增**;A 与 D 各继承一条 P2 欠账(R2-4、R2-3)。

### 6.1 子代理 #1 基线审计报告(归档)

**(1) 映射表**:见 §6 主表(主代理自子代理原始输出核验转写,语义未变)。

**(2) 开放 PR 重叠表**(子代理原始结论):

| PR | 重叠文件 | 改动性质 | 冲突风险 |
| --- | --- | --- | --- |
| #2262 | `src/agent/harness/recipe_catalog.cpp` | 1 hunk(≈:789)instantiateRecipe 输出布线修复,不触 prompts 投影 | 中(E 写同文件,相邻区域;rebase 复核) |
| #2262 | `resources/translations/sicnu_zh_CN.ts` | 17 hunk 追加译文(其他 track 功能串) | 低(追加;勿用 lupdate 全量再生,见 DECISIONS D-004) |
| #2263 | `tests/CMakeLists.txt`(+29) | 末尾追加 4 个测试注册 | 低(机械注册惯例) |
| #2263 | `tests/test_experiment_evaluation.cpp` 等 6 个测试 | experiment/faultlab/processing 域回归 | 低(仅 tests/** 通配) |
| #2263 | `pi/mcp_bridge.ts`(+1-1) | 子进程 env 白名单正则扩充 | 低(本 track 不写该文件) |
| #2264 | 无重叠 | 98 台账 + 2 data/agent json | 无 |
| #2265 | `src/geospatial/cog/cog_remote.{h,cpp}` | 改写 validateCogRemote(safeRemoteRasterPath + 进程私网策略联动) | **高**(D 的直接基座,但未合入;基线仍 master,语义见 §3/D-003) |
| #2265 | `src/app/dialogs/stac_browser_dialog.cpp`(+54-12) | scheduleCogValidationForRow 策略化 + loadSelectedAsset safe 路径 | 中(D 扩展同对话框;批量入口走独立函数降低冲突) |
| #2265 | `src/geospatial/remote/process_network_policy.{h,cpp}` | 进程级私网策略(不在二期 scope) | 低(不写;徽标行为把进程策略计入) |
| #2265 | `tests/test_provider_http.cpp` 等 7 个测试 | provider/manifest 私网拒绝断言 | 低(未触 test_stac_cog_validation) |

归并:A/B/C **完全无重叠**;D 唯一高风险(#2265);E 中低(#2262)。无 PR 覆盖任一 Mission ≥50%。

## 7. 接口盘点(Phase 0 步骤 6)

### 7.1 Data Doctor 内核(`src/geospatial/doctor/`)

- `data_doctor.h`:`DoctorReport {path, kind, driver, readable, errorCount, warningCount, findings(Json array {check,severity,message,detail}), identity, format, grid, remote, remediation[]}`;`runDoctor(path, InspectOptions)`;`DoctorRemediation {check, severity, advice, autoFixable}`。
- `data_doctor_batch.h`(**一期已存在**,commit df3be5a137):`DoctorBatchOptions {inspect, perFileTimeoutSeconds=30}`;`DoctorBatchItem {path, state: completed|cancelled|timeout, detail, report}`;`runBatch(paths, options, cancelled(path)->bool)` — **顺序执行**、同步、Qt-free、path-aware 取消、每文件 30 s 相位边界预算;`batchReportToJson(items)`(kind=doctor_batch, doctor_version=2)。
- `data_doctor_internal.h`:`DoctorRunControl {cancelled, deadline, wasCancelled, deadlineExceeded}` — runDoctorImpl 的相位边界检查点。
- 面板 `data_doctor_dialog.{h,cpp}`:thin client;`addPath/paths/startExamination/cancelExamination/submitSelectedRepair`;修复走 Task Center seam(GuiJobHandle→JobRequest);RsScanPool + generation token + marshalTo。

### 7.2 可观测面板(`runtime_observability_dialog.{h,cpp}`)

快照来源(四个只读 kernel):`NvidiaInventory::probe()`(operators/runtime/nvml_inventory.h)、`ModelRuntimeRegistry::instance().poolStats()`(cachedSessions/maxSessions/loads/hits/misses/evictions/coalescedWaits + idleEvictionMs)、`Trace::sink()`→`RingTraceSink::snapshot()`(过滤 `agent.run.metrics`,最近 50 条展示;event 字段 run/status/durationUs)、`fault::armedFaults()`(name/mode/remaining/calls/payload)。1000 ms 轮询、隐藏即停。**注意**:cpp 头注释声明该文件必须保持无 `clear|remove|delete|reset` 子串(completion gate #3 扫描),现有代码用 `setRowCount(0)`/`setText`/`stop()` 规避。

### 7.3 STAC(`src/app/stac_client.h` + `src/geospatial/cog/`)

- Qt 适配器 `StacClient`:search/searchNext/cancelInFlight;`selectCogHref(feature)`(首个 .tif 或 image/tiff 资产 → 校验 → /vsicurl/ 前缀);`validateAssetHref`、`validateUrlPolicy`(SSRF 门禁,域内 StacClient::egressPolicyError)。
- `stac_browser_dialog.cpp`:逐行 `scheduleCogValidationForRow(row, generation)` → RsScanPool worker 跑 `validateCogRemote(urlStd, options)`(options.cancelled = generation stale),回填徽标 `cogBadgeForRow`。
- `cog_remote.h`:`CogRemoteOptions {timeoutSeconds=20, connectTimeoutSeconds=5, maxRetries=1, blockPrivateNetworks, cancelled}`;`CogRemoteReport {url, state: pass|fail|not-applicable|unreachable, reason, acceptsRanges, checks}`;`validateCogRemote(url, options)`。徽标五态契约见头注释。
- `cog_validator.h`:结构校验(本地/远程共用)。

### 7.4 MCP prompts(`src/agent/mcp_server.cpp` + `src/agent/harness/recipe_catalog.{h,cpp}`)

- `handlePromptsList(limit, cursor)`(mcp_server.cpp:2956):catalog.promptSummaries() → 分页 {prompts, count, total, cursor, nextCursor?}。
- `handlePromptsGet(name, arguments)`(:2984):args→Json,`promptDocument()` 渲染文本,redaction + 64 KiB 上限,返回 `{description, messages:[{role:user, content:{type:text}}]}` — **无 schema**。
- `RecipeCatalog::promptSummaries()`(recipe_catalog.cpp:441):`[{name:"recipe/<id>", title, description, arguments:[{name, description, required}]}]`。
- 配方槽位声明(recipe JSON `slots[]`):`{name, kind("raster"|"vector"|…), description, required}` — `kind` 是 schema 投影的现成类型源。
- Pi 桥:`pi/exp-rs-spatial.ts` 注册 `exprs_list_prompts` / `exprs_get_prompt`(name/description 描述段 :1054-1100);`pi/test/prompts_bridge.test.mjs` 已存在。

### 7.5 CLI(`src/cli/`)

- 分发:`cli_commands.cpp:3274-3318` if 链;`env-doctor` 在 :3300;`isCliCommand` 白名单 :3201 附近。
- 范式:`cli_env_doctor.{h,cpp}` — `commandEnvDoctor(QStringList args, const CliIO &io)`,CliErrorDetails 四元组,`exprs::ExitCode`。
- 子进程测试范式:`tests/cli_outputs.py`(+ `cli_outputs_fixture.cpp` 可执行夹具,CMake :9337-9357)。

### 7.6 基础设施事实

- 偏好:`QSettings().value("preferences/uiScale")` 范式 → `preferences/observability/*` 为 QSettings 键。
- 状态栏通知:`MainWindow::statusBar()->showMessage(text, timeoutMs)` 范式(main_window_*.cpp 多处)。
- CMake presets:`dev-default`(Debug、ENABLE_TESTS=ON、binaryDir=build-dev)、offline-lab、ci-fast、ci-full、sanitizer-debug、release-package。GOAL "build-dev" = dev-default 的 binaryDir,配置命令 `cmake --preset dev-default`。
- 本机依赖:OpenCV 不在系统 CMake 路径,须 `-DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5`(姊妹 worktree build-dev/CMakeCache 同款;OpenCV ml 组件不可用 → `qgis_app_classify`/`obia` 跳过,与本 track 无关)。
- 翻译新鲜度:`scripts/check_translation_freshness.py --repo-root .`;翻译文件 `resources/translations/sicnu_zh_CN.ts`。
- 主机:16 核 / 64 GB;Linux → RSS 用 `ps`、负载用 `uptime` 可测(硬约束触发条件可执行)。

## 8. 一期回归面(Completion gate #6)

`ctest -R 'test_data_doctor|test_runtime_observability|test_stac_cog|test_mcp_prompts' -j1` 涉及的一期测试(已注册):`test_data_doctor_batch`(sicnu_add_io_test)、`test_data_doctor_dialog`、`test_runtime_observability_dialog`(sicnu_add_dialog_test)、`test_stac_cog_validation`、`test_stac_client`、`test_io_stac_client` 等;二期新增/扩展名:`test_data_doctor_batch`(扩展)、`test_observability_export`(新)、`test_stac_cog_batch`(新)、`test_mcp_prompts_schema`(新)、`cli_data_doctor`(新,cli_outputs.py 范式)。
