# BASELINE — wiring-debts-202612

Captured: 2026-12-25 (Asia/Shanghai) · worktree `/home/kevin/projects/rs-studio/exp-rs-wiring-debts-202612` · branch `zcode/wiring-debts-202612` off `origin/master`.

## 0 · Git baseline

- `git fetch origin --prune` → exit 0
- `origin/master` = `33dbcba45762ec9bece2c8a965f6bf9fa2946757`（= GOAL baseline `33dbcba45`，无漂移）
- `git log --oneline 33dbcba45..origin/master` → **空输出**（无新提交）
- `gh auth status` → Logged in to github.com account **WindWang2**（exit 0；Linux 宿主直接检查，无需 APPDATA 变通）
- `gh pr list --state open --limit 50` → `[]`（**开放 PR = 0**，与 GOAL 基线一致；无 Write-scope 文件冲突需要剔除）

## 1 · 欠账对照表（五处）

| # | 欠账 | 主干现状证据（本 worktree = origin/master 内容） | 前序 track 记录出处 |
| --- | --- | --- | --- |
| 1 | `outputs pack/unpack` 无路由 | `git grep -n -E '"pack"\|"unpack"\|outputs_pack\|outputsCrypto' -- src/cli/cli_commands.cpp` → **0 命中**；`commandOutputs`（outputs_commands.cpp:196）的 `kKnownSubs = {list,export,verify,purge,archive,restore,publish}` 不含 pack/unpack；`commandOutputsCrypto(sub,args,io)` 在 `src/cli/outputs_crypto_commands.{h,cpp}` 完整交付 | PR #2873 OUT_OF_SCOPE 第 1 条（"接一行路由即可"）；`.planning/outputs-encryption-and-mcp-http-202612/PR_BODY.md` |
| 2 | `history export/prune` 无路由 | `commandHistory`（history_commands.cpp:211）只认 `list`/`show`，其余子命令 → `invalidUsage`；`commandHistoryExport(args,io)` / `commandHistoryPrune(args,io)`（history_commands.cpp:266/307）完整交付 | PR #2872 后续项第 1 条（"cli_commands.cpp 被开放 PR #2863 持有"） |
| 3 | `--mcp-http` 入口缺失 | `git grep -n -E 'mcp-http\|McpHttpBridge' -- src/app/main.cpp` → **0 命中**；`McpHttpBridge`（mcp_http_bridge.{h,cpp}）完整交付：`listen()` 只接受 loopback（非回环 → 类型化拒绝），`port()`、`server()` 依赖注入点齐全 | PR #2873 OUT_OF_SCOPE 第 2 条 |
| 4 | ADR 0213 "跨项目视图" 待落位 | `docs/adr/README.md:236` "## Pending ADR amendment (blocked by an open PR)" 节含该节全文（"When #2867 merges, append this section to the ADR under 'Decision' and drop this entry"） | PR #2872 后续项第 2 条 |
| 5 | 桥接侧无 HTTP 客户端 | `pi/mcp_bridge.ts`（1002 行）仅有 stdio 传输（spawn + line buffer）；`pi/exp-rs-spatial.ts:443` `new McpBridge(bin ?? "sicnu_geo_rs", extraArgs, …)`；守卫 `pi/test/no_drift.test.mjs`：传输只允许一个实现（扩展壳不得 re-declare `class McpBridge`/超时常量/exit hook） | PR #2873 OUT_OF_SCOPE 第 3 条（"→ 05 track"） |

## 2 · 接口盘点

### 2.1 `src/cli/cli_commands.cpp` 分发结构

- 顶层：`dispatchCliCommand`（:3284，最外层异常边界）→ `dispatchCliCommandImpl`（:3331）：`command = args.takeFirst()` 后一条 `if (command == X) return commandX(move(args), io)` 链。
- `isCliCommand`（:3248）的 `kCommands` 已含 `"outputs"`（:3270）与 `"history"`（:3274）。
- outputs 分支（:3381-3387）：`sub = args.isEmpty() ? QString() : args.takeFirst(); return commandOutputs(sub, move(args), io);`
- history 分支（:3388-3394）：同形，转发 `commandHistory(sub, move(args), io)`。
- 全局 flags：`main_cli.cpp:371-376` 在 dispatch 前装配 `CliIO`（`io.json = arguments.contains("--json")` 等）；子命令体内再 `extractGlobalFlags(args)`/`takeFlag` 清理残留 flag。
- 退出码：命令体经 `io.finish(...)` 输出 ADR 0211 envelope（`CliIO::finish`，outputs_crypto_commands.cpp:414-460）；路由层不自行返回码。

### 2.2 命令头文件签名（接线目标）

- `outputs_crypto_commands.h:25`：`int commandOutputsCrypto(const QString &sub, QStringList args, const CliIO &io)` — `sub` ∈ {pack, unpack}，其余 → invalidUsage(6)。内部 `takeFlag` 自取 `--json/--json-lines/--quiet/--progress-json`（:414-418）。头注释明示：*Dispatch wiring lands in cli_commands.cpp AFTER open PR #2863 merges — until then the test-only cli_outputs_crypto_shim executable drives this entry point (SICNU_CLI_CRYPTO_SHIM block at the bottom of outputs_crypto_commands.cpp)*。
- `history_commands.h:21`：`int commandHistory(const QString &sub, QStringList args, const CliIO &io)` — 仅 list/show；`:27` `int commandHistoryExport(QStringList args, const CliIO &io)`；`:33` `int commandHistoryPrune(QStringList args, const CliIO &io)` — 两者自取 global flags、自解析 target/`--format/--out/--older-than/--dry-run/--apply`。**签名与路由层完全匹配，无需适配**。
- 退出码映射（ADR 0211，命令体内已实现）：outputs crypto — usage/缺参/不可读 → 6，口令错/篡改/IO → 3，后端缺失 → 5，还原 manifest 失败 → 2；history — `invalidUsage`/`storeFailure` → 6，export 写失败 → 6。
- `SICNU_CLI_CRYPTO_SHIM`（outputs_crypto_commands.cpp:463-493）：`#ifdef` 包裹的测试 `main()`，构造 CliIO 后与真实路由同形地调用 `commandOutputsCrypto`；真实二进制接线后 shim 保留（tests/CMakeLists.txt:2255 注册不动）。

### 2.3 `src/app/main.cpp` 的 `--mcp` 启动序列

- 参数解析（:167-177）：朴素 argv 循环，`--mcp` → `mcpMode=true`；`--export-tools/--export-openai-tools/--list-tools` → `toolQueryMode`。
- :187 `QgsApplication *app = new QgsApplication(argc, argv, !(mcpMode || toolQueryMode))`（headless 路径不带 GUI）。
- mcpMode 块（:319-442）依赖装配顺序：`McpServer::installWorkspaceSandbox()` → `DataManager`（unique_ptr）→ `WorkspaceService` + governance store（`SICNU_MCP_WORKSPACE` 或 temp）→ `TaskCenter::setCatalog` + `temporal::setWorkspaceCatalog` → `InteractionToolRegistry::registerDataTools` → `AgentServices::setDataManager/setWorkspaceService` → workflow runs provider → `WorkflowRunCoordinator::recoverAtStartup(false)` → `installMissionToolHost()` → `{ McpServer server; server.setDataManager(...); server.setAgentOpsDriver(productionAgentOpsDriver()); server.start(app); result = app->exec(); }` → StudyThreadRegistry::drain(90s) → TaskCenter/JobEngine shutdown → 接缝置空 → QThreadPool 等待 → `exitQgis()` → `delete app` → return。
- `McpServer::start()`（mcp_server.cpp:692-719）做四件事：`installWorkspaceSandbox()`（幂等）、`ProcessingJobAdapter::registerProcessingJobExecutor()`（公开、`static bool` 幂等，processing_job_adapter.cpp:70）、`sicnu::run_history::setRunRecordStorePathProvider(lambda)`（公开自由函数，run_record_store.h:148；lambda 读 `AgentServices::workspaceService()` 的 storePath）、**创建 StdinReader 并连接 quit**（stdio 专用）+ `wireOutputNotifications()`。
- `McpHttpBridge`（mcp_http_bridge.h）：`explicit McpHttpBridge(QObject* parent = nullptr)`（构造即建 `HttpServer`(McpServer 子类) 并 `activateTransport()`=wireOutputNotifications，mcp_http_bridge.cpp:206）；依赖在 `server()` 上注入（`setDataManager`/`setAgentOpsDriver`，BEFORE listen）；`bool listen(const QHostAddress&, quint16, QString* error=nullptr)` — **非 loopback → 类型化拒绝 false**；`bool listen(quint16 port = 0)`（LocalHost 便捷式）；`quint16 port() const`；`close()`（析构自动）；信号 sessionStarted/Ended、transportRejected。`Options`：port/maxBodyBytes/sseIdleSeconds/maxConnections/endpointPath。
- **桥接不走 `McpServer::start()`**（避免 StdinReader），因此 HTTP 入口需在 main.cpp 显式补两个公开注册：`ProcessingJobAdapter::registerProcessingJobExecutor()` 与 `setRunRecordStorePathProvider(同形 lambda)`（补齐依赖注入而非桥接内新建执行权威 — GOAL default 2）。
- 协议细节（mcp_http_bridge.cpp）：`/mcp` 单端点；Origin（若给出）必须为 `http://127.0.0.1:<port>` 或 `http://localhost:<port>`（:501-513）；`MCP-Protocol-Version` 头（若给出）∈ {2024-11-05, 2025-03-26, 2025-06-18}（:49-53），否则 400；会话 id 在 initialize 应答头 `Mcp-Session-Id`（:815），后续请求必带。

### 2.4 `docs/adr/README.md` 待办节（:236 起，全文）

```
## Pending ADR amendment (blocked by an open PR)

`docs/adr/0213-run-history-record.md` is held by open PR #2867
(foundation-test-portability-and-provenance-202612), so the
run-history-cross-project-and-bridge-sync-202612 track records its planned
"跨项目视图" (cross-project view) section here instead of editing the ADR.
When #2867 merges, append this section to the ADR under "Decision" and drop
this entry:

**跨项目视图（GOAL 05 WP A）.** The per-project sharding of
`sicnu_run_record` stays authoritative; a read-only aggregation
(`aggregateRunHistory`, `run_record_export.{h,cpp}`) merges the recent
projects' governance DBs (session recent-projects + the open workspace,
deduped, ≤30 volumes, newest 1,000 rows per volume) into one
newest-first view. Every volume opens with `openReadOnly` semantics
(`SQLITE_OPEN_READONLY` + `query_only`, no file/table/WAL creation, gov_meta
forward-tolerance); an unreadable volume (corruption, missing table, newer
schema) is skipped and reported — never fatal, never written. Aggregated
rows are a view-layer projection (`AggregateRunRecord` = record + project
path/label) and are never persisted; write actions (pin/rerun/prune) stay
on the single-project view.
```

落位目标：`docs/adr/0213-run-history-record.md` 的 `## Decision`（:15）与 `## Consequences`（:78）之间（Decision 节内末尾追加编号条目，匹配现有 1.-7. 列表形态 → 作为第 8 条）。ADR 结构：# title(1) / ## Context(5) / ## Decision(15) / ## Consequences(78) / ## Review hardening(106)。

### 2.5 Pi 桥接传输抽象

- `pi/mcp_bridge.ts`（1002 行，唯一传输实现）：`export class McpBridge`（:247）。stdio 路径：`start()`（:376）→ `spawnAndInitialize()`（:387）— 环境白名单过滤（AS-011）后 `spawn(bin, [...args, "--mcp"])`（子进程由调用方传入的 bin+extraArgs 启动，`--mcp` 由扩展壳的默认参数携带）；`request()`（:791）→ `sendRequest(child,…)`（:814）— JSON-RPC 行写 `child.stdin`，`pending` map + 超时 + `notifications/cancelled`；`notify()`（:927）— 同形写 notification；`stop()`（:952）— latch + pending 拒绝 + terminateChild；会话/代际跟踪 `serverInfoValue/protocolVersionValue/generationsValue/onGeneration/onNotification` 与 initialize 应答解耦于传输。
- `pi/exp-rs-spatial.ts:443`：`const bridge = new McpBridge(bin ?? "sicnu_geo_rs", extraArgs, {...})`；binary 探测 `detectBinary()`（:100 起，`EXP_RS_MCP_BIN` 覆盖）；:379 `session_shutdown → stopAllBridges()`。
- `no_drift.test.mjs` 守卫：扩展壳必须 `from "./mcp_bridge.ts"` 且不得 re-declare `class McpBridge`/`MAX_LINE_BUFFER_*`/`STARTUP_TIMEOUT_MS`/`REQUEST_TIMEOUT_MS`/`new Set<McpBridge>`/`installExitHook`（:26-35）；bridge 源内溢出分支必须走 `failDesyncedStream(`、exit handler 持 `this.exited` latch、`cancelStartupDeadline()` 在 initialize race 的 finally（:38-70）→ **HTTP 分支必须写在 mcp_bridge.ts 类内，且不得破坏上述四段文本锚点**。
- C++ HTTP 服务端对客户端的要求（r45 用例与 TS 客户端实现依据）：POST `/mcp`、`Content-Type: application/json`、（建议）`Accept: application/json`、`Origin: http://127.0.0.1:<port>`、`MCP-Protocol-Version: 2025-06-18`；initialize 后从应答头取 `Mcp-Session-Id` 随每请求回传；DELETE 结束会话；通知 POST → 202；非回环地址由 `EXP_RS_MCP_HTTP` 值校验拒绝（connect 目标 host 必须为 127.0.0.1/localhost/::1）。

### 2.6 测试注册现状（tests/CMakeLists.txt）

- `cli_outputs_crypto_shim`（:2255-2286）：`add_executable` 编译生产 TU + `SICNU_CLI_CRYPTO_SHIM=1`；`add_test(cli_outputs_crypto … cli_outputs_crypto.py $<TARGET_FILE:cli_outputs_crypto_shim>)`，TIMEOUT 300，LABELS FAST，`sicnu_set_test_env`。
- `cli_history_export`（:740-785）：`cli_history_export_fixture`（seed 子命令建 `${CMAKE_BINARY_DIR}/cli-history-export-fixture.db`，FIXTURES_SETUP）+ `add_test(cli_history_export … cli_history_export.py $<TARGET_FILE:cli_history_export_fixture> …)`。
- 真实二进制 e2e 先例：`test_cli_exit_codes_r4`（:13060-13067）— `sicnu_add_test(test_cli_exit_codes_r4)` + `target_compile_definitions(… SICNU_TEST_CLI="$<TARGET_FILE:sicnu_geo_rs_cli>")` + `add_dependencies(… sicnu_geo_rs_cli)`；测试内 `popen`/`WEXITSTATUS` 驱动真实 CLI（POSIX-only，`if(NOT WIN32)` 包裹）。本 track 三个新测试照此模式。
- 目标名：CLI = `sicnu_geo_rs_cli`（src/cli/CMakeLists.txt:9）；GUI app = `sicnu_geo_rs`（src/app/CMakeLists.txt:514）。

### 2.7 构建与资源

- `cmake --list-presets` → base, **linux-dev**, win-dev, dev-default, offline-lab, ci-fast, ci-full, sanitizer-debug, release-package（**无 `build-dev`** — 照前序 track D-8 先例取 `linux-dev`，完成门禁里的 `build-dev/…` 路径映射为 `.build/linux-dev/…`）。
- `cmake --preset linux-dev` → **exit 0**（Generating done, 49.6 s；author warnings 为既有）。
- 资源监控：后台每 60 s 记 load% 与 max RSS（ps）→ EVIDENCE.md。
- 加密后端：`which openssl` → `/usr/sbin/openssl`，`openssl version` → **OpenSSL 4.1.1（可用）** → pack/unpack e2e 走完整往返路径（默认后端在本机可用）。

## 3 · 本机复现欠账（GOAL Phase 0 第 6 步）

（真实二进制构建完成后回填本节；构建后台进行中。）

- `sicnu_geo_rs_cli outputs --help` → 预期不含 `pack`（待构建）
- `sicnu_geo_rs_cli history --help` → 预期不含 `export`（待构建）
- `sicnu_geo_rs --help` → 预期无 `--mcp-http`（待构建）
