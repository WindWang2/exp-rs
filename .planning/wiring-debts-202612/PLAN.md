# PLAN — wiring-debts-202612

五条路由按 WP A → B → C → D 顺序接线；每包先写"从真实入口出发会失败"的端到端用例（tdd skill），再接路由，再定向 ctest，再 commit + rebase。

## WP A — `outputs pack/unpack`（Phase 1）

1. `tests/test_cli_outputs_crypto_dispatch.cpp`（新）：照 `test_cli_exit_codes_r4` 模式 popen 真实 `sicnu_geo_rs_cli`。
   - 先写失败用例：`outputs pack <dir> --out=<vault>`（带 `SICNU_EXPORT_VAULT_PASSWORD`）→ 当前预期 E-6 unknown subcommand；接线后预期 0 + envelope。
   - 断言族：往返（pack→unpack→`outputs verify` 0）、错误口令 → 3、缺参 → 6、后端不可用（PATH 清空）→ 5、`--json` envelope 形状、口令不出现在 argv/stdout。
2. 路由（cli_commands.cpp `outputs` 分支一处）：`sub ∈ {pack,unpack}` → `commandOutputsCrypto(sub, move(args), io)`；include `outputs_crypto_commands.h`。
3. `outputs --help` 含 pack/unpack：`--help/-h` 子命令在路由层拦截，输出族帮助（含 pack/unpack 行）→ exit 0（DECISIONS D-3）。
4. `tests/cli_outputs_crypto.py`：接线复验（shim 路径保持，不改断言语义；确认与真实入口一致的字段）。
5. `docs/cli/outputs.md`：删"Dispatch wiring note"段 → 正式用法。
6. `ctest -R 'test_cli_outputs_crypto_dispatch|cli_outputs_crypto' -j1` → 100%。

## WP B — `history export/prune`（Phase 2）

1. `tests/test_cli_history_dispatch.cpp`（新）：真实 CLI 驱动（夹具 DB 由测试内 seed：`cli_history_export_fixture seed <path>` 复用）。
   - 失败先行：`history export <db> --format=csv --out=…` 当前 → E-6 unknown subcommand。
   - 断言族：csv/json 两格式往返、`--dry-run`（默认）零删除、`--apply` 缺省不删（用例断言 store 记录数不变）、`--apply` 真删、退出码表。
2. 路由（cli_commands.cpp `history` 分支一处）：`sub=="export"` → `commandHistoryExport`；`sub=="prune"` → `commandHistoryPrune`；else → `commandHistory`；include `history_commands.h`。
3. `tests/cli_history_export.py`：接线复验。
4. `docs/cli/history.md`：删"Wiring note (GOAL 05 D-9)"段 → 正式用法。
5. `ctest -R 'test_cli_history_dispatch|cli_history_export' -j1` → 100%。

## WP C — `--mcp-http <port>`（Phase 3）

1. `tests/test_mcp_http_entry.cpp`（新）：popen `sicnu_geo_rs --mcp-http 0`（QT_QPA_PLATFORM=offscreen、SICNU_MCP_WORKSPACE→tmp），≤10 s 读到 stdout 一行 `{"mcp_http_port":N}`；TCP connect 127.0.0.1:N；POST initialize（Origin/协议头照 2.5）→ JSON-RPC 应答含 serverInfo；terminate；端口释放（同端口重绑成功）。另起一例：非回环参数在入口即被拒（`--mcp-http` 只收端口数字，无地址参数面 → 拒绝路径=listen 类型化拒绝，用 API 级断言不重复；入口测试断言 bind 失败路径显式报错退出非 0）。
2. `main.cpp`（一处启动分支）：argv 循环加 `--mcp-http <port>`（缺参/非数字 → stderr + EXIT_FAILURE）；`QgsApplication` GUI 判定加 `mcpHttpMode`；mcpMode 块条件改为 `mcpMode || mcpHttpMode`，服务器实例化点分支：HTTP → `McpHttpBridge` + `server()` 依赖注入 + `registerProcessingJobExecutor()` + `setRunRecordStorePathProvider(同形 lambda)` + `listen(LocalHost, port, &err)` + stdout 端口 JSON（flush）；失败 → 共享 teardown 前置退出码 EXIT_FAILURE。include：`agent/mcp_http_bridge.h`、`app/shell/processing_job_adapter.h`、`processing/framework/run_record_store.h`。
3. `docs/headless/README.md` 增"MCP 传输入口"正式用法节；`docs/agent/mcp-resources.md` HTTP 节把"entry wiring … lands in main.cpp after open PR #2870 merges"改为正式入口说明。
4. `ctest -R test_mcp_http_entry -j1` → 100%；`rg 'mcp-http' src/app/main.cpp` ≥ 1；`rg -i 'QHostAddress::Any|0\.0\.0\.0' src/app/main.cpp src/agent/mcp_http_bridge.cpp` = 0。

## WP D — ADR 0213 落位 + 桥接 HTTP 客户端（Phase 4）

1. ADR：README 待办节的"跨项目视图"全文 → `docs/adr/0213-run-history-record.md` Decision 节第 8 条（原序原文）；README 删整个 "## Pending ADR amendment" 节。
2. `pi/mcp_bridge.ts`：类内传输分支 — 构造时解析 `EXP_RS_MCP_HTTP`（仅接受 `http://127.0.0.1:<port>` / `http://localhost:<port>` / `http://[::1]:<port>`，否则启动即 typed 失败）；HTTP 模式下 `spawnAndInitialize` → HTTP initialize（POST + 会话头捕获 + notifications/initialized POST）、`request/notify` → POST、`stop` → DELETE；未设置 env 时 stdio 路径逐字不变。不新建第二份传输实现/文件。
3. `pi/exp-rs-spatial.ts`：最小分支 — `EXP_RS_MCP_HTTP` 设置时跳过二进制探测失败文案、状态行标注 transport；其余逐字不变。
4. `pi/test/r45_c_http_transport.test.mjs`（新）：stdio 路径不变（现行为锚点仍过）；HTTP 往返（对真实 `sicnu_geo_rs --mcp-http 0` 或进程内 HTTP stub——取真实二进制，r44 同法）；非回环地址（`http://10.0.0.5:9/`）被拒。
5. `pi/README.md` 增"HTTP 传输"一节。
6. `node --test pi/test/r45_c_http_transport.test.mjs` → 0；`node --test pi/test/no_drift.test.mjs` → 0。

## Phase 5 — 收尾

`ctest -R 'test_output_crypto|test_export_archive|test_mcp_http_bridge|test_run_record_export|test_cli_outputs' -j1` → 100%；`rg -n -E '--password|--passphrase' src/cli/cli_commands.cpp src/cli/outputs_crypto_commands.cpp` = 0；存在性断言两条（goal-template）；`bash scripts/local-gate.sh --fast` → 0。

## Phase 6 — 交叉复核

子代理 #1（Phase 0 已并走的基线复核）、#2 对抗、#3 Standards/Spec — 只读；REVIEW_LOG.md 三节入档；P0/P1=0，P2/P3 fixed-or-justified。

## Phase 7 — 修复 + rebase + PR

复核发现修复 → runbook 3-7 逐字（commit 粒度=每 WP 一次；push 一次；`gh pr create` 不合并）。
