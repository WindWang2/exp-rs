# EVIDENCE — mcp-http-tls-and-push-202612

证据纪律：每条能力声明 = 本地命令 + 退出码；`ctest -R` 先 `ctest -N -R` 记匹配数；私钥/令牌字节永不落盘；无 CI，一切验收来自本地命令。

## Phase 0（2027-01-01）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | 无冲突 |
| `git rev-parse origin/master` | 0 | `f4ac91982bba75a003942fe069fea6143cb6db0d`（GOAL 基线 `8610e22ff` 后 10 提交，明细 BASELINE §1） |
| `gh auth status` | 0 | 已登录 WindWang2（keyring）；无需重试 |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` + files 展开 | 0 | `[]`（0 开放 PR） |
| `git log --oneline 8610e22ff..origin/master --stat -- <write-scope 过滤>` | 0 | 仅 2 提交触碰 `tests/CMakeLists.txt`（#3029/#3026，他人行）；无其它交集 |
| `ls docs/adr \| sort \| tail -8` | 0 | 最高 `0223-mcp-http-scopes-rotation-origins.md`；`0224`、`0225` 均空闲 → 本 track 用 0225 |
| `which openssl && openssl version` | 0 | OpenSSL 4.1.1 1 Dec 2026（依赖证书用例可实跑） |
| `node --version` / `python3 --version` | 0 | v24.21.0 / 3.14.10 |
| `cmake --preset linux-dev`（worktree 内） | 0 | 配置成功（.build/linux-dev） |
| `git check-ignore .planning/mcp-http-tls-and-push-202612/GOAL.md; echo $?` | **1（期望）** | 无输出——白名单生效（runbook 第 2 步）。附注：`git check-ignore -v` 在本宿主 git 上对"匹配到取反模式"输出该取反行且 exit 0（新版行为）；以无 `-v` 的 exit 1 为裁决口径 |
| 独立审计 #1（只读子代理） | 完成 | 与主代理自读结论一致：全局 fetch、SSE 无 id/无缓存、stdio 经 onNotificationFrame、Qt SSL 在构建内可用（qgsauth 链接证据）、`QSslSocket::supportsSsl()` 全仓未调用过。报告要点已并入 BASELINE §4 |

### 资源日志（Build resources 硬约束）

- 本宿主可测（Linux，`ps`/`uptime` 可用）。Phase 0 无编译；配置为单进程短任务。构建期每 60 s 的 CPU/RSS 日志自 Phase 1 起追加。

## Phase 1（工作包 A）

（待填——构建与 ctest 于 2027-01-01 进行中；CMake 登记 = `src/agent/CMakeLists.txt` sicnu_agent_core 块 + `tests/CMakeLists.txt` test_mcp_http_tls 块）

## Phase 2（工作包 B）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `node --test pi/test/r45_c_http_transport.test.mjs`（传输迁移后首跑） | 1 | 2 失败：(1) r45 钉住 `https://127.0.0.1:8765` 为 wrong-scheme——WP-B 按设计放开（r45 该行已移至 https 接受断言，注明 DECISIONS D-6/D-8）；(2) node 默认 keep-alive agent 复用已死 socket → "socket hang up"——修复：`agent: false`（每请求一连接，DECISIONS D-6 补注）。修后 ↓ |
| `node --test pi/test/r45_c_http_transport.test.mjs` | 0 | 9 用例：8 pass / 1 skip（真实进程二进制未出）/ 0 fail |
| `node --test pi/test/r47_http_auth.test.mjs pi/test/no_drift.test.mjs pi/test/resources_subscribe_bridge.test.mjs pi/test/bridge_parity.test.mjs pi/test/r43_push_forward.test.mjs pi/test/scientific_workflow_compiler_11.test.mjs pi/test/mcp_bridge.test.mjs` | 0 | 59 用例：58 pass / 1 skip（同一真实进程用例）/ 0 fail——no_drift 位置锚点、bridge_parity 的 failDesyncedStream 计数、r43 的 push 断言全部完好 |

## Phase 3（工作包 C）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `node --test pi/test/r49_http_tls_push.test.mjs`（首跑） | 1 | 测试侧缺 import / 缺 caFile 传参 / 假服务器 minted id < 32 字节——逐项修复（桥实现无误） |
| `node --test pi/test/r49_http_tls_push.test.mjs`（修后） | 0 | 9 用例：8 pass / 0 fail / 1 skip（真实进程 e2e——二进制未出，gate 5 待 Phase 3 末回填）。覆盖：正确 CA 往返 ✓、CA 缺失类型化失败且 **0 请求发出** ✓、CA 不可解析 ✓、错误 CA 无系统信任回退 ✓、SSE 通知达 stdio 同路 ✓、断流退避重连带 Last-Event-ID ✓、DELETE 后 1.5 s 零重连 ✓、双会话通道隔离 ✓ |

### 服务端 SSE 事件 id（WP-C 服务端半）

- `writeSseEvent` 帧前加 `id: <n>`（每会话计数器，1 起）；`handleGetSse` 记录 `Last-Event-ID` 原文（不重放）；`tests/test_mcp_http_bridge.cpp` 追加新用例（"SSE frames carry per-session event ids; Last-Event-ID is accepted without replay"——ADDITION-only，未改任何既有用例）。验证随 Phase 1 的 ctest 回填。

## Phase 4（工作包 D + local-gate）

（待填）

## Phase 5（交叉复核）

（待填）

## Phase 6（修复 + Rebase + PR）

（待填）

## OUT_OF_SCOPE（Autonomy default #6 登记；持续追加）

- **OAuth / MCP Resource Server 形态**：仅记录不实现。
- **证书的自动轮换**：listen() 一次性加载；轮换需重启（与令牌文件的"无热加载"纪律对齐——桥内令牌轮换是特例，不外推到证书）。
- **HTTP/2**：ALPN 只通告 `http/1.1`；h2 不支持、不协商。
- **Pi 默认后端切换**：不触碰。
- **桥接客户端的非回环端点**：D-8 维持 loopback-only；远程 Pi 客户端属后续项（SSH 隧道/端口转发部署路径不受影响）。
- **`Last-Event-ID` 重放/补发**：服务端无事件缓存（BASELINE §4(b)），只原样记录不重放；可靠补发需事件缓冲层，属后续项。
