# feat: 接线收口 —— outputs pack/unpack、history export/prune、--mcp-http 入口、ADR 0213 落位与桥接 HTTP 客户端

**未使用 CI，验收全部来自本地命令**（每条声明 → 命令 + 退出码，见 `.planning/wiring-debts-202612/EVIDENCE.md`）。本 track 不读取任何远端运行结果或 PR 检查状态（No CI 硬规则），全程只认本地 ctest / node --test / CLI 冒烟的实际输出。

## 摘要

12-25 合入的 13 条 PR 留下了同一类欠账：模块、命令体、测试、文档全部交付，只差最后一步"接一行路由"（入口文件当时被开放 PR 持有）。本 PR 把五条路由全部接通并补上从真实入口出发的端到端验证，不新增任何功能面。

| WP | 交付 | 关键验证（本地） |
| --- | --- | --- |
| A `outputs pack/unpack` | `cli_commands.cpp` outputs 分支路由 → `commandOutputsCrypto`；族 help（`outputs --help`）含 pack/unpack；`tests/test_cli_outputs_crypto_dispatch.cpp`（真实二进制：往返+错误口令 3+缺参 6+后端不可用 5+口令不经 argv）；`docs/cli/outputs.md` 转正式用法 | `ctest -R 'test_cli_outputs_crypto_dispatch\|cli_outputs_crypto' -j1` → 100% |
| B `history export/prune` | history 分支路由 → `commandHistoryExport/Prune`；`tests/test_cli_history_dispatch.cpp`（真实二进制：双格式、dry-run 默认零删除、`--apply` 需显式、pinned 幸存）；`docs/cli/history.md` 转正式用法 | `ctest -R 'test_cli_history_dispatch\|cli_history_export' -j1` → 100% |
| C `--mcp-http <port>` | `main.cpp` 参数解析 + 启动分支（共享 `--mcp` 依赖装配块；0=随机端口，stdout 一行 `{"mcp_http_port":N}`；只绑 `127.0.0.1`，无地址参数面）；补齐 `registerProcessingJobExecutor` + run-record store provider（`start()` 里除 StdinReader 外的两个公开注册）；`tests/test_mcp_http_entry.cpp`（启动→initialize 往返→SIGTERM→端口释放）；`docs/headless/README.md`、`docs/agent/mcp-resources.md` 转正式用法 | `ctest -R test_mcp_http_entry -j1` → 100%；`rg 'mcp-http' src/app/main.cpp` ≥ 1；`rg -i 'QHostAddress::Any\|0\.0\.0\.0' …` = 0 |
| D ADR 0213 落位 + 桥接 HTTP 客户端 | "跨项目视图"全文落位 `docs/adr/0213-run-history-record.md` Decision 第 8 条；README 待办节移除；`mcp_bridge.ts` 类内 HTTP 传输分支（`EXP_RS_MCP_HTTP`，仅回环三形，误配 → typed `HTTP_ENDPOINT_INVALID` 不回退 stdio；未设置逐字不变）；壳层最小分支（二进制不再是 HTTP 模式的启动依赖 + 状态行）；`pi/test/r45_c_http_transport.test.mjs`（解析/非回环拒绝/stdio 不变/HTTP 往返+DELETE/真实入口）；`pi/README.md` HTTP 传输节 | `node --test pi/test/r45_c_http_transport.test.mjs` → 0；`node --test pi/test/no_drift.test.mjs` → 0 |

## 已接通 / 未接通

| # | 欠账 | 状态 | 证据 |
| --- | --- | --- | --- |
| 1 | `outputs pack/unpack` 路由 | ✅ 已接通 | gate A 全绿（真实二进制 `outputs --help` 含 pack/unpack + dispatch e2e） |
| 2 | `history export/prune` 路由 | ✅ 已接通 | gate B 全绿（真实二进制 export 双格式 + prune dry-run/apply） |
| 3 | `--mcp-http` 入口 | ✅ 已接通 | gate C 全绿（入口启动/回环/端口释放） |
| 4 | ADR 0213 跨项目视图落位 | ✅ 已落位 | `rg '跨项目视图' docs/adr/0213-run-history-record.md` ≥ 1；`rg 'Pending ADR amendment' docs/adr/README.md` = 0 |
| 5 | 桥接 HTTP 客户端 | ✅ 已接通 | r45 全绿 + no_drift/mcp_bridge 套件无回归 |

（无未接通项 — 以最终 EVIDENCE.md 为准。）

## 设计决策（DECISIONS.md 摘录）

- 构建/门禁预设取 `linux-dev`（GOAL 文中 `build-dev` 不存在；前序 track D-8 同先例）。
- `outputs --help` 的族帮助在路由层合成（outputs_commands.cpp 不在 write scope）；裸 `outputs` 与 unknown-sub 仍为 E-6（既有断言保持）。
- HTTP 入口复用 `--mcp` 的完整依赖装配块与 teardown，仅传输实例化点分支；`--mcp`+`--mcp-http` 同给时 HTTP 胜出。
- 桥接 HTTP 分支以类内私有方法实现（不新建文件/第二实现）；无 SSE 通道，push 降级轮询（同 push-less stdio 语义）；exit-hook 内 DELETE 尽力而为，孤儿会话由服务端 crash-recovery 收割。

## Review notes

（Phase 6 三审查入档后回填：P0/P1 = 0，P2/P3 fixed or justified 明细。）

## 写范围声明

`git diff --name-only origin/master -- .github` → 空。`.gitignore` 仅追加三行白名单；`tests/CMakeLists.txt` 仅追加三个注册块。命令体文件（`outputs_crypto_commands.cpp`、`history_commands.cpp`、`output_crypto.*`、`export_archive.*`、`run_record_export.*`、`mcp_server.cpp`）零改动。
