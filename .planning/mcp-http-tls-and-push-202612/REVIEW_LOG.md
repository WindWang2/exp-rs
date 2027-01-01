# REVIEW_LOG — mcp-http-tls-and-push-202612

三份独立只读审查（GOAL envelope：子代理名额 3，全只读，主代理承担 100% 实现判断）。审查在全部工作包完成、gate 命令跑完后执行（Phase 5）。

## 审查 #1 — 基线审计（Phase 0，已完成）

- 执行者：只读子代理 #1（独立核对客户端实现方式、SSE 缓存语义、stdio 通知路径）。
- 结论：与主代理自读一致——桥用全局 `fetch`（3 调用点）、SSE 帧 `event: message\r\ndata: …\r\n\r\n` 且无 id 无积压、stdio 通知经 `onNotificationFrame` 背压队列、Qt SSL 在构建内可用（qgsauth 链接证据）、`QSslSocket::supportsSsl()` 全仓从未调用。报告全文要点并入 BASELINE §4。
- P0/P1 发现：0。

## 审查 #2 — 对抗审查 + 终审（Phase 5，完成于 HEAD d080f2aa34）

- 执行者：只读子代理 #2（Qt 6.12.1 / Node 24 探针程序佐证，均在 /tmp，仓库未动）。核对六面：降级路径（明文→TLS 端口、TLS→明文端口、握手窗内 HTTP 文本、误开 allow-plaintext）、桥客户端证书校验（主机名/链/CA 缺失回退/令牌入日志）、服务端 SSE（跨会话投递、重连风暴、伪造 Last-Event-ID、会话结束后通道）、setMaterial（时区/协议下限/默认配置继承）、守卫组合（含 IPv6 映射形态、ip_nonlocal_bind）、入口成对门。
- **干净面（要点）**：TLS 端口对明文客户端**零 HTTP 泄漏**（握手完成前无任何写路径，握手失败全部 abort）；默认明文端口行为与 master 一致；握手窗内的明文请求字节走 errorOccurred→abort；allow-plaintext 只能显式 argv 进入；CA 固定 + 主机名/链校验在每个调用点常开，CA 缺失/不可解析在任何请求发出前类型化失败（r49 钉住 0 请求）；令牌只出现在 Authorization 头，任何 stderr/错误面无密钥字节；跨会话投递被 server 实例路由挡死；伪造 Last-Event-ID 只写进不可观测字段（write-only）；握手计时器 QPointer/socket-parent 无悬挂；`expiryDate()` UTC 绝对时刻比较无时区问题；入口成对门与顺序无关。
- 发现：**P0 = 0，P1 = 1，P2 = 2，P3 = 6**：

| ID | 级别 | 位置 | 发现 | 处置 |
| --- | --- | --- | --- | --- |
| A-F1 | P1 | `.planning/.../REVIEW_LOG.md`（工作树）vs `pi/mcp_bridge.ts` 等 | **记录先于实现**：审查 #3 的 S-F2…S-F6 在日志里已标 fixed，但修复当时尚未落盘（修复批被有意延后到审查 #2 读完之后）；记录与树不一致属实 | fixed：本修复批（Phase 5→6 同批）把 S-F2…S-F6 与本审查全部发现一并落盘，随后的全套件重跑即为记录=树的验证；本表为终版记录 |
| A-F2 | P2 | `pi/mcp_bridge.ts`（httpOpenSseSocket/httpScheduleSseReconnect） | 与审查 #3 S-F2 同一缺陷：无 pending-timer 去重、无 in-flight 守卫——非 200 与 `close`/`error` 交错时双调度 → 两路并发 GET → 服务端 503 单通道规则 → 终身 503/重连抖动 | fixed：`httpScheduleSseReconnect` 去重 + `httpOpenSseSocket` in-flight 守卫 + **非 200 分支显式退役单飞槽位**（该分支的 close 监听在 200 分支才注册——r49 回归用例实测抓出并修复）；r49 新增"非 200 → 恰好一次重连并恢复、安静期零抖动"用例 |
| A-F3 | P2 | `mcp_http_bridge.cpp` bindWouldExpose + 明文守卫 | (a) IPv4 映射 IPv6 形态（`::ffff:a.b.c.d`）既非通配又非接口地址 → 守卫跳过（Linux 恰好拒映射 bind，但守卫不应依赖该偶然）；(b) `ip_nonlocal_bind=1` 宿主上未配置地址可绑定 → 绕过明文守卫（令牌守卫仍生效）——D-5 已记录但 boundaries 未登记 | fixed：新增 `guardAddress()` 解码（::ffff:0:0/96 手工前缀比对，不用 toIPv4Address 的兼容转换——它会把 ::1 折成 v4）；**令牌守卫保持 raw 判定逐字 master**，仅新守卫用解码值，拒绝消息仍打印操作者原输入；ip_nonlocal_bind 残差登记进 boundaries 入口行；bridge 测试 ADDITION-only 新用例钉住映射形态 |
| A-F4 | P3 | `src/app/main.cpp` | allow-plaintext 告警在 `listen()` **之前**打印——启动失败（端口占用/绑定拒绝）也打"明文传输已运行"误导日志抓取器 | fixed：告警移入 `listen()` 成功分支（测试钉住的成功路径告警不变） |
| A-F5 | P3 | `pi/mcp_bridge.ts` vs ADR 0225 §3 | CA 文件**未设**的 https 端点走 node 系统信任栈（rejectUnauthorized 仍开，无降级）——代码注释如实，ADR 绝对措辞（"ONLY trust anchor … never a silent system-store fallback"）只在变量已设时为真 | fixed：ADR 句子限定为"when set"；未设 = node 标准系统信任（文档明示） |
| A-F6 | P3 | `mcp_http_tls.cpp` setMaterial | TOCTOU + 无界读：stat 后重新 open 再 `readAll()`，交换文件可破尺寸/权限上限且读入无上限 | fixed：**先 open、在打开句柄上判尺寸上限、直接从设备解析**（QSslCertificate(QIODevice*)/QSslKey(QIODevice*)，key 每算法 seek(0)）；权限探针保持 pre-open（交换文件者本就控制所服务材料——残差注释写明）；tls 测试新增超限材料用例 |
| A-F7 | P3 | `pi/mcp_bridge.ts`（SSE GET 404）+ 服务端 reaper | (a) SSE GET 自己的 404 不重置会话 → 对死会话按 30 s 上限永久重试（POST 404 分支正确重置）；(b) 服务端空闲 reaper 只看请求活动——开着 SSE 通道的订阅会话会被收割，杀死推送 | fixed：(a) SSE 404 分支复刻 POST-404 重置（`httpSessionId=null; httpInitialized=false; httpCloseSseChannel()`），r49 新增用例（404 一次 → 零重试 → 下次使用重新握手到新会话）；(b) `reapIdleSessions` 跳过有活 SSE 通道的会话（通道自身的 idle 上限仍然生效） |
| A-F8 | P3 | `pi/mcp_bridge.ts`（退避复位 + GET 无超时） | (a) 退避梯在 200 响应头即复位——200 后立即关闭的抖动端点把客户端钉在 250 ms 地板（4 次握手/秒持续不断）；(b) SSE GET 无任何超时，黑洞 accept 让通道无声死亡 | fixed：(a) 梯在**首帧送达**才复位（httpOpenSseChannel 打开时保持乐观复位——重连经 timer 路径不复位）；(b) 新常量 `HTTP_SSE_RESPONSE_TIMEOUT_MS = 30 s` 只约束响应头，流建立后由自身生命周期治理 |
| A-F9 | P3 | `pi/mcp_bridge.ts:1316-1319` | 类注释仍写 "No SSE GET channel is opened: server→client push is dropped server-side"——与 400 行下的 WP-C 实现自相矛盾（与 S-F3 同族文档漂移） | fixed：注释改写为 WP-C 姿态 |

- 审查者结论原文要点：降级路径、证书校验、SSE 隔离/关闭、setMaterial、守卫组合、入口成对门六面全部 CLEAN（含逐面证据）；真风险 = A-F2 抖动与 A-F1 记录不一致；"if the coordinator lands the S-F2…S-F6 fixes before merge, re-verify F-2's guards and re-run the r45/r49 suites" —— 已照办（见下方重跑记录）。

## 审查 #3 — Standards/Spec 审查（Phase 5，完成于 HEAD d080f2aa34）

- 执行者：只读子代理 #3。核对：AGENTS.md 四纪律、ADR 0222/0223 默认姿态逐字性（拒绝消息 byte-identical、明文 `QTcpServer` 路径、TEST-NET OS 拒绝形态、OPTIONS/Origin/401、stdio 桥区域零 diff）、MCP Streamable HTTP/SSE 线格式合规、network-boundaries 格式、gate 命令 8 条复跑、tests/CMakeLists.txt 单 hunk 隔离、README/mcp-resources 准确性。
- 通过项（要点）：默认姿态**逐字未动**（全项 byte-level 验证）；SSE 线格式 `id:/event:/data:` + CRLF + 每会话单调 id 合规；`Last-Event-ID` 不重放在 4 处文档如实写明；gate 8 条命令在 HEAD 全过；`tests/CMakeLists.txt` 仅 1 hunk 43 行；gate-8 src 白名单精确 7 路径、`.github` 空。
- 发现：**P0 = 0，P1 = 0**；P2 ×3、P3 ×4：

| ID | 级别 | 位置 | 发现 | 处置 |
| --- | --- | --- | --- | --- |
| S-F1 | P2 | `pi/test/r45_c_http_transport.test.mjs` | r45 在 Write scope 之外（GOAL 只列 r49）；改动必要（https 语义 + GET 流），但 WP-C 的 method-log 期望改动未记录，ledger:375 "仅按 WP-B 语义"措辞不准 | fixed：DECISIONS 补 D-11（r45 双改动 + gate-1 ADDITION-only 之 letter 偏离申报）；ledger 措辞改"两处" |
| S-F2 | P2 | `pi/mcp_bridge.ts:1744-1841` | SSE 非响应 200 分支与 `close` 处理**双重调度重连**（无 pending-timer 去重、`httpOpenSseSocket` 无 in-flight 守卫）→ 两路并发 GET → 服务端 503 → 再调度 → 终身 503 抖动；r49 只测了 200 流断开路径 | fixed：`httpScheduleSseReconnect` 加 pending-timer 去重 + `httpOpenSseSocket` 加 in-flight 守卫；r49 增非 200（404 后恢复）回归用例 |
| S-F3 | P2 | `pi/README.md:207-215`、`docs/agent/mcp-resources.md:349-350` | 三段旧文与新文自相矛盾（"no SSE channel"、"redirect: error" 已失效、"plaintext HTTP" 残留） | fixed：三处改写为新姿态 |
| S-F4 | P3 | `src/agent/mcp_http_tls.h:29` | 头注释仍写 "shared McpHttpAuth probe"（实现是本地逐字镜像，d080f2aa34 改了 ADR/ledger 漏了头文件） | fixed |
| S-F5 | P3 | `src/agent/mcp_http_tls.cpp:165` | `abortHandshake` 的 `reason` 形参全程 `Q_UNUSED`——死参数 | fixed：删除形参 |
| S-F6 | P3 | `docs/security/network-boundaries.md:48` | 入口行 16 沿写 "typed -32001"，线上代码是 `-32003`（-32001 已被占用） | fixed：改 -32003 |
| S-F7 | P3 | `pi/mcp_bridge.ts:1727` vs DECISIONS D-7 | D-7 记"非 200 → 停通道"，实现是退避重连（代码注释已说明，记录滞后） | fixed：D-7 补一行终版行为 |

- 审查者结论原文要点："default posture is genuinely untouched… SSE wire format and Last-Event-ID honesty are spec-conformant; all eight completion-gate commands pass at HEAD. The real risks are the client-side double-reconnect churn (F2) and the r45 out-of-scope edit being only half-documented (F1); the rest is stale doc text. P0/P1: none."

## 裁定汇总

| 来源 | P0 数 | P1 数 | P2 数 | P3 数 | 处置 |
| --- | --- | --- | --- | --- | --- |
| 审查 #1（Phase 0 基线审计） | 0 | 0 | 0 | 0 | 无发现 |
| 审查 #2（对抗 + 终审） | 0 | 1（A-F1 记录先于实现） | 2（A-F2 重连抖动 / A-F3 守卫完备性） | 6 | 全部 fixed（同一修复批落盘 + 全套件重跑验证） |
| 审查 #3（Standards/Spec） | 0 | 0 | 3（S-F2=S-F1/S-F3 文档 / 唯一代码项与 A-F2 同源） | 4 | 全部 fixed（同一修复批落盘 + 全套件重跑验证） |

- **gate 9 裁定：P0 = 0，无任何 P1**；P2/P3 = fixed（无 "justified-only" 项——每一条都改了树上的文件）。
- 修复后的重跑（2027-01-01，本表之下 EVIDENCE Phase 6 有逐条命令）：ctest 家族 **70/70**（基线 62 + 本 track 8 个新增用例，ADDITION-only 字面保持）、`test_mcp_http_tls` **9/9**、node r45/r47/r48/r49 **29/29**、no_drift + resources **16/16**、bridge_parity/r43/scientific_workflow_compiler_11/mcp_bridge **37/37**、`--row mcp_http_tls_push` **passed 1/1**——审查者要求的 "re-verify F-2's guards and re-run the r45/r49 suites" 逐字照办。
