# BASELINE — run-history-cross-project-and-bridge-sync-202612

Captured: 2026-12-25 · host: Linux (CachyOS, kernel 6.18.68-1-cachyos-lts) · main checkout `/home/kevin/projects/rs-studio/main`

## 1. Master state

- `git fetch origin --prune` → exit 0
- `origin/master` = `8de0c23f442541b1599363d40c254c8ed5978e65` (2026-12-22, "fix(ui): remove the dead #rsRibbonQat qss blocks re-added by outputs phase 4 (#2745)")
- `git log --oneline 8de0c23f4..origin/master` → **empty**（基线无漂移，GOAL 基线仍为当前 master）

## 2. gh 登录态与 PR 读取

- `gh auth status` → Logged in to github.com account WindWang2 (keyring), Active account: true（Linux 宿主直连，无 APPDATA 问题）
- 读取范围：仅 PR 正文/标题/文件清单（`gh pr list --json number,title,headRefName,baseRefName,files`、`gh pr view 2868 --json body`）。未读取任何 workflow 运行、检查结果或队列状态。

### 开放 PR 清单（8 条）

| PR | title | headRefName | baseRefName | files |
| --- | --- | --- | --- | --- |
| #2871 | fix: OCR 深审未认领 P1 —— 输出事务化、输入信任、生命周期与证据诚实性（21 条） | zcode/security-output-transactions-and-contracts-202612 | master | 62 |
| #2870 | P1 批次 4 首批：资源上限/数据诚实 5 项 + #2773 误报甄别 | zcode/p1-batch4-202612 | zcode/p1-batch3-202612 | 100 |
| #2869 | P1 批次 3：engine 数值/契约/数据丢失簇 18 issue | zcode/p1-batch3-202612 | zcode/p1-batch2-202612 | (见并集) |
| #2868 | feat(pi): SDK 1.10.0 → 1.11.0、Windows 发布探针脚本修复、原生运行时响应上限（#2847）与验收矩阵补齐 | zcode/pi-sdk-1-11-and-probe-readiness-202612 | master | 46 |
| #2867 | test: 测试可移植层与 Windows 构建解锁、测试诚实性修复、运行历史 provenance 与导出/验证契约（OCR 深审未认领 P1，14 条） | zcode/foundation-test-portability-and-provenance-202612 | master | 55 |
| #2866 | fix(security): 网络边界与凭据收口 —— SSRF 信任边界、响应接收上限、URL 脱敏 | zcode/security-network-and-credentials-202612 | master | 35 |
| #2864 | fix: P1 批次 2 — 数据丢失事务化 + SSRF/凭据脱敏 | zcode/p1-batch2-202612 | zcode/p0-batch-202612 | (见并集) |
| #2863 | fix: OCR 深审 P0 全部 14 项 + P1 首批 17 项 | zcode/p0-batch-202612 | master | 56 |

文件并集总计 403 个路径（/tmp/open_pr_files.txt 快照，主 checkout 会话内）。

### OWNED_BY_OPEN_PR（与本 track Write scope 的交集）

| File | Owner PR | 处置（按 GOAL 头部约定） |
| --- | --- | --- |
| `src/processing/framework/run_record_store.cpp` | #2863 | 只读。新增聚合/导出/清理方法放新文件 `run_record_export.{h,cpp}`；`run_record_store.h` 仅追加声明（.h 未被持有） |
| `src/cli/cli_commands.cpp` | #2863 | 只读。`history export` / `history prune` 的分发接线 = 后续项；实现写在 `history_commands.{h,cpp}` |
| `docs/adr/0213-run-history-record.md` | #2867 | 只读。"跨项目视图"一节改写进 `docs/adr/README.md` 待办 + PR_BODY 注明 |
| `tests/test_run_record_store.cpp` | #2867 | 只读。本 track 新测试独立成文件，不触碰该文件 |
| `tests/CMakeLists.txt` | #2866/#2867/#2868/#2871 | GOAL Write scope 明文包含"注册行"；注册为纯追加（文件尾/既有 target 块之后），rebase 冲突面最小。记 DECISIONS |
| `src/agent/mcp_server.cpp` | #2867/#2868 | 只读（本 track 不涉及） |
| `pi/product-runtime/**`、`vendor/pi/*` | #2868 | 只读（`model-runtime-lifecycle.test.mjs` 不改文件，仅纳入本地 `node --test` 列表） |

**未被持有（可写）**：`src/app/dialogs/run_history_dialog.{h,cpp}`、`src/app/run_history/**`、`src/app/main_window_docks.cpp`、`src/processing/framework/run_record_store.h`、`src/processing/framework/run_record.{h,cpp}`、`src/cli/history_commands.{h,cpp}`、`pi/package.json`、`pi/test/**`（非 product-runtime）、`pi/README.md`、`pi/roles/README.md`、`docs/cli/history.md`、`docs/ui-architecture.md`、`docs/adr/README.md`、`scripts/**`（除被持有者）、`resources/translations/*.ts`。

**Mission 覆盖检查**：无任何开放 PR 覆盖本 GOAL Mission ≥ 50%（四个工作包 A–D 均在开放 PR 范围外——OUT_OF_SCOPE 四项中前两项属 #2867，后两项即本 track 主体；桥接升版与本地门禁 #2868 明文 OUT_OF_SCOPE/禁改）。→ 继续。

## 3. 接口盘点

### 3.1 RunRecordStore（`src/processing/framework/run_record_store.h`）

- `static constexpr long long kMaxRecords = 10000;` — 滚动上限，溢出丢最旧未固定
- `static RunRecordStore &instance();` — 进程单例（dock/terminal hook/CLI 共享）
- `bool open(dbPath, errorOut)` — 打开（或重开）治理 DB；成功才换入连接；失败保留旧状态
- `bool openReadOnly(dbPath, errorOut)` — 只读打开：绝不建文件/表/索引/WAL；缺 schema 报错
- `void close(); bool isOpen(); bool memoryOnly();`
- `long long append(const RunRecord &)` — executionId 去重
- `std::vector<RunRecord> list(const RunRecordFilter &) const` — newest-first
- `std::optional<RunRecord> find(executionId) const`
- `bool pin(executionId, atMs=0); bool unpin(executionId);`
- `struct Counts { long long total; long long pinned; }; Counts counts() const;`
- `void resetOpenState();` — 清 lazy-open 闩
- 自由函数：`setRunRecordStorePathProvider(fn)`、`setRunRecordWarningSink(fn)`、`noteTaskSurface(taskId, sourceTag)`、`recordTerminalRun(TerminalRun)`
- 单元为 Qt-free 静态库 `sicnu_run_history_core`（CLI/app/tests 独立链接）

### 3.2 RunRecordFilter 字段

```cpp
struct RunRecordFilter {
  std::vector<std::string> statuses;   // 空=任意 completed|failed|canceled
  std::vector<std::string> algorithms; // 空=任意，精确 id
  std::vector<std::string> surfaces;   // 空=任意，规范名
  long long fromMs = 0;                // 0=不设界
  long long toMs = 0;
  std::string search;                  // 大小写不敏感子串（algorithmId/executionId/参数摘要）
  long long limit = 0;                 // 0=不设界
};
```

### 3.3 RunRecord（`run_record.h`，sicnu.run-record/1）

executionId("task-<id>") · algorithmId · paramSummary(vector<RunParamValue>{name,type,value,pathReduced}) · status · startedAtMs/finishedAtMs(epoch ms，JSON double↔qint64) · outputCount · parentExecutionIds · surface(RunSurface{Gui,Cli,Mcp,Pi}) · pinnedAtMs(0=未固定) · logTail(≤200 行×500 字符) · metrics(Json object，已脱敏)。辅助：`sanitizeParamSummary`、`isCredentialLikeKey`、`scrubSecretText`、`sanitizeParamText`（绝对路径→basename）、`joinLogTail`、`countCommittedOutputs`、`toJson/fromJson`。

### 3.4 治理 DB 路径解析

- 打开的工作区：`ProjectContext::workspaceService()` → `WorkspaceService::isStoreOpen()` + `storePath()`（main_window_docks.cpp:483-489 的 store path provider 即此）
- 项目文档 → DB：`WorkspaceService::defaultStorePathFor` → 同目录 `<project>.governance.db`（history_commands.cpp:7 注释）
- 跨项目枚举来源：`sicnu::app::session::RecentProjects::list(sessionDir)` → `vector<RecentProjectEntry>{path, openedAtMs, pin, missing}`，sessionDir = `sessionDataDir()`（AppDataLocation/session；Qt-free core 接收路径参数）；每条 path 经 `defaultStorePathFor` 派生分册 DB

### 3.5 run_history_dialog / 模型

- `RunHistoryModel`（`src/app/run_history/run_history_model.h`）：QAbstractTableModel，7 列（Algorithm/Status/Surface/Finished/Duration/Outputs/Pinned），`setRecords(QVector<RunRecord>)` 整体替换（newest-first），kMaxRows=10000；`RunHistoryDelegate` 用 SicnuUi::Tokens 画状态/pin
- `RunHistoryDialog`（`src/app/dialogs/run_history_dialog.h`）：setStorePathProvider(fn) + refreshForTests()；筛选（搜索/状态/算法/时间窗/来源面）与 1s 轮询共用 `buildFilter()`；详情（参数树/日志尾/指标/产物链接）；pin/unpin；一键重跑（rerunParams/rerunDrifts/submitRerun）；showEvent/hideEvent 控制轮询；信号 showOutputsRequested/actionFeedback
- Dock 注册：main_window_docks.cpp:530-560 `RunHistoryDock`，tabify 到 workflow dock，store path provider 接 workspaceService

### 3.6 CLI history 命令族（`src/cli/history_commands.{h,cpp}`）

- `int commandHistory(const QString &sub, QStringList args, const CliIO &io)`；分发在 cli_commands.cpp:3391（**被 #2863 持有**）
- 参数范式：`argValue(args, "--key", &found)`、`positionalTarget(args)`（首个非 `-` 开头参数）；`--json` 在命令词之后
- 错误范式（ADR 0211）：`invalidUsage()` → InvalidInput(6) + expected/actual/hint 四元组，`io.finish(false, "history", …)`；store 失败同为 E-6（"unreadable input files are InvalidInput"，review 3-P2-3）
- 既有子命令：`list`、`show`；usage 常量 `kHistoryUsage`
- 测试范式：`tests/cli_history_fixture.cpp` 播种真实 store，`cli_history` 驱动实际二进制（tests/CMakeLists.txt:10572+）

### 3.7 测试注册范式（tests/CMakeLists.txt）

- Qt-free core 测试：`add_executable(test_X test_X.cpp)` + `target_link_libraries(... sicnu_run_history_core ...)` + `sicnu_link_jsoncpp` + `sicnu_discover_tests(test_X TEST_PREFIX "test_X::")`（:1529-1544 范式）
- 对话框测试：`sicnu_add_dialog_test(... TEST_PREFIX ...)`（:673 范式）

## 4. 桥接侧现状

| 项 | 现状 |
| --- | --- |
| `pi/package.json` | `"devDependencies": { "@earendil-works/pi-coding-agent": "1.10.0" }`（精确版本，无 lock 文件在主干——`git ls-tree origin/master pi/package-lock.json` 待工作包 C 时复核） |
| npm registry | `dist-tags.latest = 1.11.0`（2026-12-21 实测）；`dist.integrity(1.11.0) = sha512-fbrXgetaUwe5gn6rU4KUe5kzqZOzuupjmerbTNCa+0KPtkdJpVUkQEMC1WF93T1zT6qC+oOk961uUFKv24WbPA==` |
| 版本钉定 e2e | `r40_c_e2e_pi_1_7`（1.7.0，frozen）、`r41_c_e2e_pi_1_8`（1.8.0，frozen）、`r42_c_e2e_pi_1_10`（1.10.0，`ready = existsSync(cli) && !!host && existsSync(extension) && installedVersion === "1.10.0"`，devDependency 变更后诚实 skip）；e2e 走 REAL extension + REAL `surface_mcp_host` + 127.0.0.1 模型 fixture + 隔离 `PI_CODING_AGENT_DIR` + `--agent-dir`，前后快照用户级 `~/.pi` |
| 候选 host 路径 | `EXP_RS_MCP_BIN` env → `.build/linux-dev/tests/surface_mcp_host` → `build-dev/tests/…` → `build/tests/…` |
| 漂移守卫 | `pi/test/no_drift.test.mjs`：静态断言（扩展壳只 import 共享 McpBridge，不重声明 transport 常量/类）+ 行为断言（>32MiB 行杀子进程、懒重启成功）；只依赖 `pi/mcp_bridge.ts`/`exp-rs-spatial.ts` 源码，不依赖 package.json 版本 |
| Node 套件 | `pi/package.json` scripts.test = `node --test test/*.test.mjs`；32 个 .mjs 于 pi/test/ |
| #2868 后续项 | `pi/product-runtime/test/model-runtime-lifecycle.test.mjs` 应纳入常规 `node --test` 列表（本 track 禁改 `.github/**` → 由工作包 D 的 local-gate 承接）；桥接 devDependency 升版记 OUT_OF_SCOPE → 本 track 工作包 C |
| pi/README.md | 待工作包 C 加"与 Pi 1.11.0 的兼容性"一节；pi/roles/README.md 存在，断链检查在工作包 C |

## 5. 其它基线事实

- 构建预设：`linux-dev`（CMakePresets.json:19 configure + :122 build）。GOAL 正文"development preset `build-dev`"为陈旧表述——仓库无该名预设；按 AGENTS.md §2 与实际预设取 `linux-dev`，构建目录 `.build/linux-dev`（记 DECISIONS D-1）
- `scripts/check_translation_freshness.py` 存在（`--repo-root` 参数）；`scripts/dev/preflight.py` 存在（只读巡检）
- `docs/cli/history.md` 存在（工作包 B 追加 export/prune 节）
- `src/app/run_history/` 已存在（run_history_model.*、run_history_delegate.*）——聚合模型加在该目录
- ADR 0213 撞号（0213-run-history-record.md 与 0213-session-resilience.md 并存）：GOAL 明文留待人工处置，本 track 只在 README 待办追加一节，不重命名
- ADR 0211 = `docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`（CLI 退出码 0-7 + E-n:SYMBOL 四元组）
- .gitignore 白名单三行模式（照 lab-spec-data-driven:175-177）：`!.planning/<slug>/` + `.planning/<slug>/*` + `!.planning/<slug>/*.md`

## 6. 子代理 #1 独立审计结果（2026-12-25，只读）

三项核对全部与主代理盘点一致（无 ⚠️ 反证），补充以下增量事实：

- **defaultStorePathFor 实现**（workspace_service.cpp:216-220）：`info.dir().filePath(info.completeBaseName() + ".governance.db")` —— 项目同目录 + 剥扩展名 + `.governance.db`。`storePath()` 在 open 失败时仍保留路径。
- **sicnu_run_record 列**（run_record_store.cpp:320-334）：id, execution_id UNIQUE, algorithm_id, param_summary, status, started_at_ms REAL, finished_at_ms REAL, output_count, parent_execution_ids, surface, pinned_at_ms REAL, log_tail, metrics + 3 索引（finished_at_ms DESC / algorithm_id / surface）。list() 的 search 走 `instr(lower(col), lower(?))`（algorithm_id/execution_id/param_summary 三列），ORDER BY finished_at_ms DESC, started_at_ms DESC。
- **前向容忍**：gov_meta schema_version > 1 时连只读 open 也拒绝（"read-only for this build"）——跨项目聚合同样要按"版本较新 → 不可读"处置。
- **桥接版本闸门清单**：钉版本会诚实 skip 的 4 个 = r42_c_e2e_pi_1_10、r42_c_pending_namespace（1.10.0）、r41_c_e2e_pi_1_8、r41_c_session_dir（1.8.0）。**无版本闸门、升 1.11.0 后会真实运行的 2 个 = r40_c_e2e_pi_1_7、r40_c_agent_dir_isolation**（工作包 C 的实际风险面）。no_drift / bridge_parity / surface_snapshot 只依赖 .ts 源码，与版本无关。
- `exp-rs-spatial.ts` 对 Pi API 的调用是可选链 `pi.registerPendingNamespace?.(`（旧 CLI 安全跳过）；.ts 源码无硬编码 Pi 版本逻辑；`mcp_bridge.ts:524` 的 version "1.0.0" 是桥自身 clientInfo，非 Pi 版本。
- `pi/roles/README.md` 存在，仅引用工具名，无版本引用 → 升级不断链（无需修正，除非工作包 C 实测断链）。
- `pi/README.md` 无专门兼容性章节；内联散布 "1.10.0" 表述（:7/:19-27/:90-108），工作包 C 需同步更新为 1.11.0 并加专节。
- 8 条开放 PR 清单与 BASELINE §2 表逐条一致；`vendor/pi/package.json`（#2868 持有）与根级 `pi/package.json`（未被持有）分属两条轨道，无文件冲突。
