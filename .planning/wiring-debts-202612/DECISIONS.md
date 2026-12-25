# DECISIONS — wiring-debts-202612

Autonomy defaults 逐条落地的决策记录（GOAL: unattended，"surface options" 义务由本文件履行）。

## D-1 构建预设：`linux-dev`（GOAL 文中 `build-dev` 不存在）

`cmake --list-presets` → 无 `build-dev`。取 **`linux-dev`**（AGENTS.md §2 + 前序 track `outputs-encryption-and-mcp-http-202612` DECISIONS D-8 同先例）。完成门禁里的 `build-dev/src/cli/…` 路径一律映射为 `.build/linux-dev/src/cli/…`。configure 退出码记 EVIDENCE.md（已记：exit 0）。

## D-2 路由位置：`cli_commands.cpp` 的族分支处，不动 `outputs_commands.cpp`

Write scope 只列 `cli_commands.cpp`（"各一处"）。因此 pack/unpack 的转发加在 `outputs` 分支（sub 判别后、`commandOutputs` 之前），`history` 的 export/prune 转发加在 `history` 分支同处。`commandOutputs` 的 `kKnownSubs` 不改（其文件不在 scope），unknown-sub 的错误文案由既有路径给出。

## D-3 `outputs --help` 含 pack/unpack 的实现：路由层 help 拦截

完成门禁 A 要求真实二进制 `outputs --help` 含 `pack` 与 `unpack`，但 outputs 族 usage 文本在不可写的 `outputs_commands.cpp`（不含 pack/unpack）。选项：(a) 改 outputs_commands.cpp usage 串 — 越界；(b) 路由层对 `--help`/`-h`/空 sub 拦截，输出**合成帮助**（list/export/verify/purge/archive/restore/publish 一行 + pack/unpack 两行，注明口令来源）→ exit 0。取 (b)：`--help` 本就是帮助语义（exit 0 符合 CLI 惯例），改动限定在 cli_commands.cpp 的 outputs 分支内（算入"路由一处"），`history --help` 无需此处理（kHistoryUsage 串本就含 export/prune，invalidUsage 路径已覆盖）。

## D-4 history 路由形态：export/prune 短路转发，其余原样

`commandHistoryExport/Prune` 签名 `(args, io)` 与族分发 `(sub, args, io)` 不完全同形 — 以命令体为准（GOAL default 2），路由层 sub 判别后直接转发剩余 args，无适配代码（0 行适配 < 15 行上限）。

## D-5 `--mcp-http` 双 flag 冲突：`--mcp-http` 胜出

`--mcp` 与 `--mcp-http` 同时给出时取 HTTP（更具体的请求）。共享同一依赖装配块与 teardown，仅传输实例化点分支。不新增互斥报错路径（YAGNI）。

## D-6 `--mcp-http` 参数校验：`--mcp-http <port>` 邻接形

缺下一个 argv 或非 0-65535 数字 → stderr 一行用法 + `EXIT_FAILURE`（app 二进制不走 ADR 0211 表——该表属于 `sicnu_geo_rs_cli`；与 main.cpp 既有 `EXIT_FAILURE` 用法一致）。端口 `0` = 随机，listen 后把 `{"mcp_http_port":N}` 单行 JSON 写 stdout 并 flush（stdio 传输的协议面不在 stdout——HTTP 模式 stdout 空闲，无冲突）。

## D-7 HTTP 入口的依赖补齐：main.cpp 直调两个公开注册

`McpHttpBridge` 不调 `McpServer::start()`（那会创建 StdinReader——stdio 专用）。`start()` 里另外两件公共服务——`ProcessingJobAdapter::registerProcessingJobExecutor()`（公开、幂等）与 `sicnu::run_history::setRunRecordStorePathProvider(lambda)`（公开自由函数）——在 main.cpp 的 HTTP 分支直调（store-provider lambda 逐字复制 mcp_server.cpp:697-705 的版本并注释指认孪生）。**不改 mcp_http_bridge.{h,cpp}**（其"工厂/生命周期接线"预留额度用不上——桥接已完备）。"补齐依赖注入而非在桥接内新建执行权威"（GOAL default 2）。

## D-8 桥接 HTTP 客户端：env 解析与回环校验在 `McpBridge` 构造内

`EXP_RS_MCP_HTTP` 形如 `http://127.0.0.1:<port>` / `http://localhost:<port>` / `http://[::1]:<port>`；其它 host（含域名、非回环 IP、https）→ 构造即 typed 失败（start() 与 request() 拒绝），不回退 stdio（显式配置了错误地址应显式失败，而非静默换道）。env 未设置 → stdio 路径逐字不变。传输分支以类内私有方法实现（`httpStart/httpRequest/httpNotify/httpStop` 命名段），不新建文件（no_drift 守卫：传输单实现）。

## D-9 r45 测试的服务端：真实 `sicnu_geo_rs --mcp-http 0`

r45 用真实入口拉起 HTTP 服务端（子进程 + 端口 JSON 行解析），与 test_mcp_http_entry 同源；Node 侧用 fetch（Node ≥ 18 内建）驱动 initialize/tools/list 往返。pi 1.11.0 CLI 的 e2e（经 Pi host 走 HTTP）不在本 track（GOAL default 2 预留 not-executed 出口——若 stdio Pi e2e 不受影响则不强行构造）。

## D-10 加密后端：本机可用，走完整往返

`/usr/sbin/openssl` = OpenSSL 4.1.1 → pack/unpack e2e 以完整往返 + 错误口令 + 后端不可用（PATH 清空 → 5）全部为通过条件；"本机无后端"分支不触发（记录在案以防漂移）。

## D-11 WP 提交粒度

每 WP 一次 commit（runbook 第 3 步）；首次 commit = .gitignore 白名单 + 全部 planning 骨架（GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE/REVIEW_LOG/PR_BODY 占位）。
