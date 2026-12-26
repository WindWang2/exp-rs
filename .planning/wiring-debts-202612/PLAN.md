# PLAN — wiring-debts-202612

五条路由按 WP A → B → C → D 顺序接线；每包先写"从真实入口出发会失败"的端到端用例（tdd skill），再接路由，再定向 ctest，再 commit + rebase。

> **执行偏差（与初稿的差异，详见 DECISIONS / EVIDENCE）**
>
> 1. **先写用例 → 看它红 → 再接线**的顺序在本 track 被构建时长打乱：新 worktree 的首次全量构建（共享宿主争用）历时约 10 小时墙钟，期间代码/测试/文档全部起草完毕；构建抵达 CLI TU 时接线已在磁盘上。补偿方式 = **RED run**（12-26）：把 `cli_commands.cpp`、`main.cpp` 换回 origin/master 版本重建两个二进制，跑同一批新测试确认它们会红，并顺手取得 GOAL Phase 0 第 6 步要求的"接线前真实二进制"输出（BASELINE §3），然后恢复接线版重建再跑 GREEN。
> 2. **D-12**：`outputs_crypto_commands.cpp` 从未进入真实 CLI 的目标源列表（#2873 的"接一行路由即可"漏了这一步）→ `src/cli/CMakeLists.txt` 纯新增 2 行（**受裁文件**，不在 Write scope）。
> 3. **D-13**：完成门禁 A/B 的 `--help` 子句按原文**未达成**——`<cmd> --help` 在分发前被全局 Unified Help 投影消费，Write scope 内无法改变；所需改动是对全部 CLI 3.0 命令的行为变更，不自我裁定，上报待裁。

## WP A — `outputs pack/unpack`（Phase 1）

1. `tests/test_cli_outputs_crypto_dispatch.cpp`（新）：照 `test_cli_exit_codes_r4` 模式 popen 真实 `sicnu_geo_rs_cli`（stdin=`/dev/null`、env 逐项 shell-quote、envelope 取首个 JSON 行）。
   - RED（接线前二进制）：`outputs pack …` → E-6 `unknown subcommand 'pack'`；GREEN（接线后）：`ok:true` + envelope。RED run 实测 0/3 通过。
   - 用例：① usage（无参 → E-6，四元组 `expected` 即该动词用法；缺选项/源不可读/无口令来源 → 6；无副作用）② 往返（pack → 错误口令 E-3 且不落明文 → unpack → `outputs verify` 0；口令不出现在 stdout/stderr）③ 后端不可用（`PATH=`）→ E-5。
2. 路由（cli_commands.cpp `outputs` 分支一处，纯新增 6 行）：`sub ∈ {pack,unpack}` → `commandOutputsCrypto(sub, move(args), io)`；include `outputs_crypto_commands.h`。
3. **目标源列表（D-12）**：`src/cli/CMakeLists.txt` 的 `sicnu_geo_rs_cli` 追加 `outputs_crypto_commands.cpp` + `.h`——否则链接报 `undefined reference to sicnu::cli::commandOutputsCrypto`（实测）。
4. ~~`outputs --help` 含 pack/unpack~~ → **D-13 未达成**；发现面改为 E-6 四元组里的动词用法（用例①断言）。路由层 `--help` 草案分支已删除（从真实二进制不可达）。
5. `tests/cli_outputs_crypto.py`：接线复验（shim 路径保持，仅 docstring 更新；不改断言）。
6. `docs/cli/outputs.md`："Dispatch wiring note"段 → 正式用法（含 `--help` 不列出命令族的如实说明）。
7. `ctest -R 'test_cli_outputs_crypto_dispatch|cli_outputs_crypto' -j1` → 100%（4 个测试）。

## WP B — `history export/prune`（Phase 2）

1. `tests/test_cli_history_dispatch.cpp`（新）：真实 CLI 驱动，库由 `cli_history_export_fixture seed` 经真实 store API 建立（每用例独立临时库）。
   - RED：export / prune 两用例失败（E-6 `unknown history subcommand`）；vocabulary 用例在接线前后都通过（它断言的族 usage 串本就在主干上——是发现面断言，不是接线断言）。RED run 实测 1/3 通过。
   - 用例：① vocabulary（`history frobnicate` → E-6，`expected` 含 `history export` / `history prune` / `<list|show|export|prune>`）② export（用法错误 6；json/csv 同记录集 rows=4；脱敏：无 `hunter2`、无 `/data/fixtures`；库不变）③ prune（无 flag = dry-run、库不变；`--dry-run` 同；`--apply --dry-run` / `--older-than=0` → 6；`--apply` 删 1 条、pinned 幸存）。
2. 路由（cli_commands.cpp `history` 分支一处，纯新增 7 行）：`sub=="export"` → `commandHistoryExport`；`sub=="prune"` → `commandHistoryPrune`；else → `commandHistory`（`history_commands.h` 已被 include，无需改）。
3. `tests/cli_history_export.py`：接线复验（仅 docstring 更新）。
4. `docs/cli/history.md`："Wiring note (GOAL 05 D-9)"段 → 正式用法。
5. `ctest -R 'test_cli_history_dispatch|cli_history_export' -j1` → 100%（5 个测试，含 fixture setup）。

## WP C — `--mcp-http <port>`（Phase 3）

1. `tests/test_mcp_http_entry.cpp`（新）：fork/exec 真实 `sicnu_geo_rs --mcp-http 0`（offscreen、`SICNU_MCP_WORKSPACE`→临时目录），stdout 轮询一行 `{"mcp_http_port":N}`（实测冷启动 ~800 ms，预算 ≤10 s）；loopback 原生 socket 客户端：initialize → 200 + `Mcp-Session-Id` + serverInfo/protocolVersion；notifications/initialized → 202；tools/list → 200；SIGTERM → 进程退出；**端口释放** = connect 被拒 + 带 `SO_REUSEADDR` 可重绑 + **用同一固定端口重新拉起真实入口并公告同一端口**（服务端先关的连接会在端口上留 TIME_WAIT，无 SO_REUSEADDR 的 bind 必然失败——初稿判定有误，已改）。第二用例：`--mcp-http` 缺端口参数 → `EXIT_FAILURE`。
   - RED：旧二进制不认识 `--mcp-http`，启动 GUI、60 s 内无端口公告 → 用例失败（HOME 隔离下执行）。
2. `main.cpp`（一处启动分支）：argv 循环加 `--mcp-http <port>`（缺参/非 0..65535 → stderr + `EXIT_FAILURE`）；`QgsApplication` GUI 判定加 `mcpHttpMode`；mcpMode 块条件改为 `mcpMode || mcpHttpMode`，服务器实例化点分支：HTTP → `McpHttpBridge` + `server()` 依赖注入 + `registerProcessingJobExecutor()` + `setRunRecordStorePathProvider(同形 lambda)` + `listen(QHostAddress::LocalHost, port, &err)` + stdout 端口 JSON（flush）；失败 → stderr + `EXIT_FAILURE`，走共享 teardown。`mcp_http_bridge.{h,cpp}` **零改动**。
3. `docs/headless/README.md` 增"MCP server entry"节；`docs/agent/mcp-resources.md` HTTP 节改为正式入口说明。
4. `ctest -R test_mcp_http_entry -j1` → 100%（2 个测试）；`rg 'mcp-http' src/app/main.cpp` ≥ 1；`rg -i 'QHostAddress::Any|0\.0\.0\.0' src/app/main.cpp src/agent/mcp_http_bridge.cpp` = 0。

## WP D — ADR 0213 落位 + 桥接 HTTP 客户端（Phase 4）

1. ADR：README 待办节的"跨项目视图"全文 → `docs/adr/0213-run-history-record.md` Decision 节第 8 条（原序原文，外加一句落位出处）；README 删整个 "## Pending ADR amendment" 节。
2. `pi/mcp_bridge.ts`：类内传输分支 — 构造时解析 `EXP_RS_MCP_HTTP`（仅接受 `http://127.0.0.1:<port>` / `http://localhost:<port>` / `http://[::1]:<port>` 且必须带显式端口，否则 typed `HTTP_ENDPOINT_INVALID`、不回退 stdio）；HTTP 模式下 `start()` → `httpStart()`（POST initialize + 会话头捕获 + 代际/握手簿记 + notifications/initialized）、`request()` → `httpSendRequest()`（超时/abort → `notifications/cancelled`；404 → 丢弃会话、下次请求重新 initialize）、`notify()` → `httpSendNotification()`、`stop()` → `httpStop()`（DELETE）；`killNow()`/`alive` 适配；未设置 env 时 stdio 路径逐字不变。不新建第二份传输实现/文件。
3. `pi/exp-rs-spatial.ts`：最小分支 — HTTP 模式下二进制不再是启动依赖（`if (!bin)` 早退与状态文案）、状态行与 `details.transport`。
4. `pi/test/r45_c_http_transport.test.mjs`（新）：① 端点解析（回环三形接受；非回环 IP/主机名/https/无端口/垃圾 → typed 错误）② 误配端点 typed 拒绝且 spawn 计数 = 0 ③ env 未设置 → stdio 路径不变 ④ HTTP 往返 + DELETE（进程内 stub 实现同一端点契约）⑤ 真实入口 `sicnu_geo_rs --mcp-http 0` + 桥接（二进制缺失时诚实 skip）。
5. `pi/README.md` 增"HTTP transport"一节。
6. `node --test pi/test/r45_c_http_transport.test.mjs` → 0；`node --test pi/test/no_drift.test.mjs` → 0。

## Phase 5 — 收尾

`ctest -R 'test_output_crypto|test_export_archive|test_mcp_http_bridge|test_run_record_export|test_cli_outputs' -j1` → 100%；`rg -n -E '--password|--passphrase' src/cli/cli_commands.cpp src/cli/outputs_crypto_commands.cpp` = 0；存在性断言两条（goal-template）；`bash scripts/local-gate.sh --fast` → 0；全量 `node --test --test-concurrency=1 pi/test/*.test.mjs`。

## Phase 6 — 交叉复核

子代理 #1 基线审计、#2 对抗、#3 Standards/Spec — 只读；REVIEW_LOG.md 三节入档；P0/P1=0，P2/P3 fixed-or-justified。

## Phase 7 — 修复 + rebase + PR

复核发现修复 → runbook 3-7 逐字（commit 粒度=每 WP 一次；push 一次；`gh pr create` 不合并）。
