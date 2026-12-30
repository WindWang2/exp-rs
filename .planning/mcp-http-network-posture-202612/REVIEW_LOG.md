# REVIEW_LOG — mcp-http-network-posture-202612

三份独立只读子代理审查（Phase 7，2026-12-30）。格式照 #3017。审查基点：`3aabd24b10`（WP A-F 提交后）；修复提交见文末。

## 审查 #1 — 基线审计（子代理 #1）

独立复核 BASELINE 各项断言（只读工具依据表、pre-auth 槽与 Origin 现状、鉴权核心语法/轮换/节流逐条）。

| # | 发现 | 级别 | 状态 | 处置 |
| --- | --- | --- | --- | --- |
| 1-F1 | `-32001` 并不空闲：`src/agent/mcp_resources.cpp:282-423` 有 9 处既有 "resource missing" 类型化错误码，经 `McpServer::sendError(id, read.errorCode)`（`mcp_server.cpp:2034-2038`）直达 MCP 线上——只读令牌 resources/read 未命中与被拒 tools/call 同码不可分；BASELINE §4 与 limits.h 注释的 "-32001 was free" 均为假（Phase 0 grep 覆盖面不足） | P2 | fixed | `kReadOnlyToolErrorCode` → **`-32003`**（全仓 0 占用，已验证）；limits.h 注释改写为真实依据；BASELINE §4 行、DECISIONS D-5、ADR 0223、mcp-resources、runbook、ledger、r48 同步修订；62/62 + r48 3/3 复跑全绿 |
| 1-F2 | BASELINE §3 排除裁定措辞过强："其余处理器至少调用 Task Center/DataManager/workspace 写路径"——实测 `explain:step`（仅读 GuidanceStore/provenance）与 `workflow:preflight`（纯内存校验）也无持久写路径，但被排除 | P3 | fixed | BASELINE §3 改写：承认欠包含（保守安全侧），扩充须按同一依据表标准补书面依据；默认清单仍 3 项不变 |
| 1-F3 | 审查委托文本中 "origin → auth → OPTIONS-preflight" 的相对次序描述有误：代码有意在鉴权**之前**应答预检（预检无凭据，:951-956 注释） | P3 | justified | BASELINE §4 记录的是**改动前基线**（彼时 OPTIONS 落 405 于鉴权后，描述准确）；现行次序（origin → preflight(仅清单) → auth → …）在 DECISIONS D-13 与 ADR 0223 §4 已如实记录，无文档矛盾 |
| 1-F4 | `spatial:list_models` 依据行"纯目录查找"不精确：命名未命中会触发 `ModelCatalog::reload()`（全清单重扫 + 重哈希——磁盘读与内存缓存变更，无持久写） | P3 | fixed | BASELINE §3 行改写为精确描述（reload 的读性质），无写结论维持 |
| 1-F5 | 节流 `prune` 在 < 1024 来源时惰性（空闲淘汰只在过顶后才执行），头注释读起来像无条件空闲淘汰 | P3 | fixed | `mcp_http_auth.h` prune 注释改写：明确"仅过 1024 顶才运行；顶下不修剪（每来源仅三小字段，来源数受连接表约束）" |

## 审查 #2 — 对抗审查 + 终审（子代理 #2）

只读作用域绕过 / 轮换竞态 / 节流反噬 / Origin 精确性 / 每客户端上限滥用 / 测试质量六面攻击。**结论：作用域无绕过、轮换无竞态绕过、Origin/CORS 无绕过（全部响应路径 0 处 `Allow-Credentials`）；gates 2-5 的测试断言与 GOAL 逐字对齐。**

| # | 发现 | 级别 | 状态 | 处置 |
| --- | --- | --- | --- | --- |
| 2-F1 | 共享代理地址的同等锁定残余未记录：(a) 攻击者经同一代理插入 401 使共享延迟序列维持 2 s（软——一次合法成功即重置，`authSucceeded` bridge.cpp:1010）；(b) `--mcp-http-max-sessions-per-client 1` + 攻击者经同代理持有一会话并保活 = 合法代理客户端硬锁定 | P2 | fixed | ADR 0223 Consequences 增 "Shared-address fate" 残余段 + network-boundaries Known residuals 增条目（部署指引：代理侧自带限流/按客户端身份代理） |
| 2-F2 | 源地址轮换可绕过全部按地址键控的节流/槽位/上限（每个新地址获得全新预算）；D-12 只记录了键控选择（TCP 握手使伪造不可行）未记录轮换后果 | P2 | fixed | 并入上述 "Shared-address fate" 残余段（many-addresss 情形明示）；与 ADR 0222 的受信网段信任模型一致 |
| 2-F3 | 排队 401 定时器的悬垂指针窗口：`m_connections.contains(connection)` 对已释放指针的比较在地址复用时理论上可穿过守卫（形式 UB，单线程下无实际崩溃路径） | P3 | fixed | `answerAuthFailure` 重写：捕获 `QPointer<QTcpSocket>`，触发时按**当前** socket 指针在 `m_connections` 中反查 Connection——无任何捕获指针的解引用（bridge.cpp 注释钉 review #2 F3） |
| 2-F4 | 轮换指纹 (mtime**秒**, size) 对同一秒内同尺寸改写不敏感——同秒等长令牌替换在秒翻转前不生效 | P3 | fixed | 指纹改纳秒精度（POSIX `st_mtim.tv_sec*1e9+tv_nsec`；Windows 64 位 FILETIME 100 ns ticks）；FileIdentity 注释钉 review #2 F4 |
| 2-F5 | 死成员 `m_effectiveSessionsPerClient`（"resolved once in listen()" 从未读写） | P3 | fixed | 删除（AGENTS §3.3 orphan cleanup；实际逻辑用 `m_options.maxSessionsPerClient` 直读 + 0 哨兵） |
| 2-F6 | 只读连接的 client→server **response 帧**（method 空 + result/error）被作用域门以 -32003 "method '' is not available" 拒绝，而非规范的 202（该 202 分支对只读不可达） | P3 | fixed | 202 分支上移至作用域门**之前**（response 帧不是请求，作用域不适用——bridge.cpp 注释钉 review #2 F6） |
| 2-F7 | DELETE/GET-SSE/POST 仅按会话 id 解析——任何已认证令牌（含只读）得知他人会话 id 即可终结/挂流其会话（id 为 256 bit 熵；R4 已让步明文） | P3 | justified | ADR 0223 增 "Session ids are the session bearer" 残余段：对等绑定（peer-binding）在共享地址代理后无保护意义且破坏合法重连（DHCP 变更/重连场景），暴露面仅剩 id 泄漏 |
| 2-F8 | 默认单会话姿态下只读 initialize 触发僵尸替换、可逐出 full 客户端会话（#3017 既有形状，作用域不设防） | P3 | fixed(文档) | ADR 0223 增残余段 + mcp-resources "Mixing scopes" 指引：混用作用域时 `--mcp-http-max-sessions >= 2`；代码保持 #3017 逐字形状（默认姿态不变式优先） |
| 2-F9 | gate 3 "重读期间并发请求无一失败（用例断言）" 仅宽松满足：轮换测试为顺序请求，无重叠在飞请求断言 | P3 | justified | 桥为单线程事件循环，重读在单个请求的鉴权门内同步完成——任何请求都不可能观察到半更新表；"并发"请求由既有 deferred 机制排队、重读后处理。测试已断言轮换前后的全部请求得到合法应答（可观察形态）；真正的并发交错在该执行模型下不可构造，如实记录 |

## 审查 #3 — Standards/Spec 审查（子代理 #3）

| # | 发现 | 级别 | 状态 | 处置 |
| --- | --- | --- | --- | --- |
| 3-F1 | `McpHttpAuth::tokenMatches` 沦为 3 行包装且失去生产调用者（桥改用 authenticate），但 track 又为它新增了测试 | P3 | justified | 保留：该 API 被 **#3017 的既有用例**（"tokenMatches: equal length…" 等）钉住，gate 1 禁止改写既有用例体 → 删除 API 即必须改既有测试；包装委托 authenticate()，比较实现只有一份（无漂移）。属"由既有契约保留的公共 API" |
| 3-F2 | gate 7 的 `test -s docs/adr/0223…` 与 `rg 'mcp-http-allowed-origin'` 两行未见于（其审查时点的）EVIDENCE.md（断言本身为真：ADR 存在、rg = 3 命中） | P3 | fixed | EVIDENCE Phase 6 表已含两行；Phase 7 表追加其本机复算数（51/11/0/0/6 文件/3 命中） |
| 3-F3 | （确认项）diff 范围、add-only 测试、DECISIONS 选项/取舍结构、ADR 0222 §1 默认姿态逐条、network-boundaries 格式、D-2/D-13 三层门禁一致性、gate 10 不可判定词——全部 PASS | — | — | 记录在案 |

## 汇总

**P0：0 条。P1：0 条。**（三份审查均未发现 P0 或 P1 级问题。）

| 级别 | 总数 | fixed | justified | open |
| --- | --- | --- | --- | --- |
| P2 | 3 | 3 | 0 | 0 |
| P3 | 11 | 8 | 3 | 0 |

`grep -cE '\| P0 \||\| P1 \|.*open' .planning/mcp-http-network-posture-202612/REVIEW_LOG.md` → **0**

修复提交：见 git log（"fix(agent): review findings — error code -32003, nanosecond rotation fingerprint, dangling-free 401 timer, 202-before-scope-gate + residual documentation"）。修复后复跑：家族 62/62、r48 3/3（0 跳过）。
