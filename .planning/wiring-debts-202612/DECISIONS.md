# DECISIONS — wiring-debts-202612

Autonomy defaults 逐条落地的决策记录（GOAL: unattended，"surface options" 义务由本文件履行）。

## D-1 构建预设：`linux-dev`（GOAL 文中 `build-dev` 不存在）

`cmake --list-presets` → 无 `build-dev`。取 **`linux-dev`**（AGENTS.md §2 + 前序 track `outputs-encryption-and-mcp-http-202612` DECISIONS D-8 同先例）。完成门禁里的 `build-dev/src/cli/…` 路径一律映射为 `.build/linux-dev/src/cli/…`。configure 退出码记 EVIDENCE.md（已记：exit 0）。

## D-2 路由位置：`cli_commands.cpp` 的族分支处，不动 `outputs_commands.cpp`

Write scope 只列 `cli_commands.cpp`（"各一处"）。因此 pack/unpack 的转发加在 `outputs` 分支（sub 判别后、`commandOutputs` 之前），`history` 的 export/prune 转发加在 `history` 分支同处。`commandOutputs` 的 `kKnownSubs` 不改（其文件不在 scope），unknown-sub 的错误文案由既有路径给出。

## D-3 `outputs --help` 含 pack/unpack 的实现：路由层 help 拦截 —— **已作废，见 D-13**

（原 D-3 取"在 cli_commands.cpp 的 outputs 分支合成族帮助"，基于"`outputs --help` 会到达命令族"的假设。真实二进制冒烟证明该假设不成立：`--help` 在分发之前就被全局投影消费。草案分支已删除，处置见 D-13。）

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

## D-12 受裁文件：`src/cli/CMakeLists.txt`（不在 Write scope，纯新增两行）

**发现方式**（真实链接错误，非推断）：`sicnu_geo_rs_cli` 链接失败 —

```
undefined reference to `sicnu::cli::commandOutputsCrypto(QString const&, QList<QString>, sicnu::cli::CliIO const&)'
```

`cli_commands.cpp` 的路由编译通过，但 `outputs_crypto_commands.cpp` 从未进入真实二进制：`src/cli/CMakeLists.txt:9-30` 的 `sicnu_geo_rs_cli` 源列表不含它，前序 track（#2873）只把它编进了测试专用 `cli_outputs_crypto_shim`（tests/CMakeLists.txt:2255-2257）。#2873 的"接一行路由即可"漏了这一步；本 track 的 Phase 0 接口盘点同样漏查了目标源列表（BASELINE §2.1/§2.6 只核对了分发结构与头文件签名——盘点缺口，已在此更正）。#2873 留在 tests/CMakeLists.txt:2249-2254 的注释原话是 "the follow-up wiring swaps the shim for the real CLI with zero command-code changes"，即它预期本 track 让真实 CLI 承载该 TU。

**选项**：

- (a) 在 `sicnu_geo_rs_cli` 的 `add_executable` 源列表追加 `outputs_crypto_commands.cpp` + `.h`（与该列表中每个命令族的既有写法一致；两行纯新增）。
- (b) 在 `cli_commands.cpp` 末尾 `#include "outputs_crypto_commands.cpp"`——字面上留在 Write scope 内，但 include 一个 .cpp 是反模式，且偏离仓库"每个命令 TU 列入目标"的惯例。
- (c) 在 tests/CMakeLists.txt（在 scope 内）用 `target_sources(sicnu_geo_rs_cli PRIVATE …)` 注入生产源——为迎合字面约束把生产源注册放进测试 CMake，CLI 的组成会随 `BUILD_TESTING` 变化，设计上更差。
- (d) 不修，`outputs pack/unpack` 记为"未接通"出 PR——完成门禁 1（真实二进制 `outputs --help` 含 pack/unpack + dispatch e2e 100%）无法达成，而预算未耗尽，GOAL 的"未接通出 PR"出口不适用。

**取 (a)**。理由：这是达成 GOAL 硬门禁的唯一必要手段；GOAL 自身把"构建注册行"视为接线（Write scope 明文含 `tests/CMakeLists.txt` 只追加注册行），CLI 目标源列表属同一性质，只是所在文件被 GOAL 作者遗漏——与其遗漏该 TU 未入目标同源。按仓库先例处理（#2873 DECISIONS D-4 对 CHANGELOG.md 的自我裁定）：最小纯新增 + 本记录 + PR_BODY 声明受裁文件。

**核对**：`git diff origin/master -- src/cli/CMakeLists.txt` 为 2 行新增、0 删除、不改既有行。该文件不被任何开放 PR 持有（开放 PR = 0）。**如实声明**：该文件不可"无痕摘除"——移除即回到链接失败，reviewer 若不认可此越界，WP A 须整体退回为未接通。

**不随附的改动**（同一次发现暴露、但不做）：`outputs_crypto_commands.{h,cpp}` 顶部关于"dispatch wiring lands … AFTER #2863 merges / owned by open PR #2863"的注释，以及 tests/CMakeLists.txt:2249-2254 的 shim 注释，接线后已过时。前者所在文件 GOAL 限定"仅签名对齐；命令体不改"，后者限定"只追加注册行"——注释更新非达成门禁所必需，不改，记入 EVIDENCE 的 OUT_OF_SCOPE。shim 保留（GOAL 约束只追加 + default 3 不新增/移除模块），继续作为命令体契约测试；真实入口覆盖由新增的 `test_cli_outputs_crypto_dispatch` 提供。

## D-13 完成门禁 A/B 的 `--help` 子句：按原文**未达成**，不自我裁定越界

**发现方式**（真实二进制冒烟）：接线后的 `sicnu_geo_rs_cli outputs --help` 输出的是顶层 "Unified Help 6.0 CLI projections" 选项表、exit 0，不含 `pack`/`unpack`；`history --help` 同理不含 `export`/`prune`。

**机制**：`src/cli/main_cli.cpp` 在命令分发之前调用 `sicnu::cli::runHelpProjections(app.arguments())`；该函数（`help_cli_projections.cpp:157-171`）只要 argv 里有以 `--help` 开头的词就接管，`parser.isSet("help")` → `showHelp(0)` 直接退出进程。`dispatchCliCommand` 永远看不到 `<cmd> --help`。GOAL 的门禁 A/B 写的是"`outputs --help` 含 `pack` 与 `unpack`"、"`… history --help` 含 `export` 与 `prune`"，其前提（`<cmd> --help` 到达命令族）在主干上不成立。

**选项**：

- (a) 改 `main_cli.cpp`：command-mode 下把 `--help` 交给命令族（跳过全局投影）。影响面 = **全部** CLI 3.0 命令：没有任何命令族今天处理 `--help`，`algorithms --help` 等会从"全局帮助、exit 0"变成"E-6 用法、exit 6"——对 ADR 0211 稳定契约的行为变更。
- (a') 只对 `outputs`/`history` 两个命令族做 (a) 的特例——仍在 scope 外，且在命令族之间制造不一致。
- (b) 不动全局 `--help`；本 track 通过 CLI 3.0 既有发现面交付同一意图（见下），把门禁 A/B 的 `--help` 子句如实记为未达成，并在 PR_BODY 里给出 (a) 作为待裁决策。

**取 (b)**。理由：与 D-12 不同，这不是"达成门禁的必要机械手段"，而是一个影响全部命令、改变稳定契约退出码的设计决策；GOAL 明文本 track"不新增功能面"，这类变更不该由接线 track 单方自我裁定。(a) 的实现量很小（main_cli.cpp 一处 + 命令族各自回答 help），但取舍归 reviewer/用户。

**本 track 就同一意图实际交付的发现面**（均在 Write scope 内，均有真实二进制断言）：

- `outputs pack` / `outputs unpack`（无参）→ `E-6:INVALID_INPUT`，四元组 `error_details.expected` 即该动词的用法行（`usage: outputs pack <dir> --out=<vault> [--iterations=N]` / `usage: outputs unpack <vault.vault> --dest=<dir>`）——冒烟实测，`test_cli_outputs_crypto_dispatch` 的 usage 用例断言。
- `history frobnicate <db>` → `E-6`，`error_details.expected` 携带完整族 usage（`history <list|show|export|prune> …`，含 `history export` 与 `history prune` 行）——`test_cli_history_dispatch` 的 vocabulary 用例断言。
- 草案中路由层的 `--help`/`-h` 分支**已删除**：从真实二进制不可达（仅 `outputs --help --json` 这类因全局投影 parse 失败而漏到分发的偶然组合才会触到），留着即是陷阱。
- `docs/cli/outputs.md` 原稿中"`outputs --help` names both verbs"一句为不实陈述，已改为实际行为。

**附带观察**：`sicnu_geo_rs --help`（GUI 二进制）没有任何 help 处理，会直接启动 GUI——`--mcp` 同样不可经 `--help` 发现（既有现状，非本 track 引入；记入 EVIDENCE OUT_OF_SCOPE）。门禁 C 不含 help 要求，不受影响。

## D-14 桥接 HTTP 端点路径：env 值是 origin，归一到服务端唯一的 `/mcp`

**发现方式**（r45 的真实入口用例，二进制首次在位时执行）：TS 桥接的 initialize 被真实 C++ 服务端以 **HTTP 404 `{"error":{"code":-32601,"message":"unknown endpoint"}}`** 拒绝。`EXP_RS_MCP_HTTP=http://127.0.0.1:<port>` 的 URL 路径是 `/`，而 `McpHttpBridge` 只在 `Options.endpointPath`（`/mcp`，`mcp_http_bridge.cpp:632/670/695` 的 `pendingPath != endpointPath` → 404）服务；程序入口不暴露端点路径。此前 r45 的 stub 对任何路径都应答，把这个不匹配掩盖成"4 pass"。

**选项**：(a) 要求用户把 `/mcp` 写进 env 值（把服务端内部端点路径转嫁给配置，且与 GOAL default 1 给的形态 `http://127.0.0.1:<port>` 不符）；(b) 桥接把空/根路径归一到 `/mcp`，显式给出的非根路径原样保留；(c) 无条件改写路径为 `/mcp`。

**取 (b)**：env 值的语义是"服务端的 origin"（与 GOAL default 1 的形态一致）；显式路径不被静默改写（用户指向别的端点是明确选择，服务端会用同样的 404 如实回答）。落在 `parseHttpEndpoint` 里，一处。

**配套**：r45 的 stub 改为严格（仅 `/mcp`，其它路径回 C++ 同款 404），并断言请求路径集合恰为 `["POST /mcp", "DELETE /mcp"]`；解析用例增加路径归一化断言；`pi/README.md` 写明"值是 origin，桥接打它的 `/mcp`"。

## D-15 桥接 HTTP 传输的两处加固：拒绝重定向；传输失败 = 惰性重生的 HTTP 等价物

**发现方式**：自查（读 code-review skill 时按对抗视角过桥接的 HTTP 分支），在 Phase 6 子代理启动之前。

1. **重定向**。三处 `fetch` 原先都没设 `redirect`，而 fetch 默认跟随重定向：回环端口上监听的一方（服务端本身，或任何占着该端口的本地进程）只要回 307/308，桥接就会把请求体**重新发往非回环地址**——违反 GOAL default 5"桥接 HTTP 分支只连接回环地址"。env 值的回环校验只约束了初始 URL，约束不了跳转。**取**：三处 fetch 一律 `redirect: "error"`，重定向即传输错误（"回环only"是传输不变量，不只是配置校验）。r45 以**回环 canary** 作重定向目标验证（即使守卫失效，流量也不会出回环，只会让 canary 响）。
2. **传输失败的分类**。原 `httpSendRequest` 的 `catch` 靠 `err.name === "TimeoutError"` 分类，且 try 块把传输调用与协议判定（404 / 非 200 / JSON-RPC error）混在一起；外部 abort 的传递依赖 `AbortSignal.any`（Node ≥ 20.3 才有，缺失时静默降级为不可中止）。**取**：`httpPostMessage` 用显式 `AbortController` + 可清除的定时器 + 外部 signal 监听（任何 Node ≥ 18 行为一致；settled 后定时器与监听必释放，不钉住事件循环），由 `outcome.timedOut` 显式报告是否超时；`httpSendRequest` 的 try/catch **只包住传输调用**——落进 catch 的只会是传输层失败：外部 abort → `ABORTED` + `notifications/cancelled`；超时 → `REQUEST_TIMEOUT` + `notifications/cancelled`（会话保留）；其余（连接被拒、断连、重定向）→ 丢弃会话、typed `CHILD_EXITED` retryable，下一次请求重新 initialize（stdio 惰性重生的等价物）。已在 fetch 之前 typed 抛出的（如 `PAYLOAD_TOO_LARGE`）原样透传。

**配套**：r45 从 5 个用例扩到 9 个——新增 JSON-RPC 错误透传且会话保留、超时 + 服务端取消、服务端死掉后恢复（generations 1 → 2）、重定向被拒（canary 0 命中）；解析用例加 `http://127.0.0.1:80@example.invalid`（回环文本只是 userinfo）、`http://0.0.0.0:…`、`http://localhost.:…` 三个非回环变形。`pi/README.md` 的 HTTP 传输节写明这两点。
