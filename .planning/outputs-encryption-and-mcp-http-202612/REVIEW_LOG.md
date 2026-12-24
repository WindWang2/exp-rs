# REVIEW_LOG — outputs-encryption-and-mcp-http-202612

终态要求（gate 8）：三份独立审查写入本文件，P0/P1 = 0，P2/P3 fixed or justified。
`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。

## 审查 #1 · Phase 0 基线审计（子代理 #1，read-only，2026-12-25）

- 范围：两项缺口现状、可依赖公开接口、开放 PR 交集。完整报告并入 BASELINE §4/§5 与 DECISIONS。
- 发现：GOAL 现状表的 HMAC 归属表述修正（QCryptographicHash 而非 QMessageAuthenticationCode；仓库 HMAC 0 先例）；`build-dev` 预设不存在（→ D-8）；outputs.md/mcp-resources.md 为存量文件（→ D-9）；0215/0216 实际未占用（→ D-3 仍取 0217）。均已在 DECISIONS 记录处置。
- 分级：无 P0/P1。

## 审查 #2 · 对抗审查（子代理 #2，read-only，2026-12-25）

范围：口令/派生密钥内存生命周期与清零、口令入日志或崩溃记录路径、容器完整性绕过（MAC 覆盖/offset/b64 边界/截断）、错误口令计时侧信道、桥接回环绑定、请求体上限与并发、SSE 连接泄漏。基线 commit 081de0283e，全程只读。

**结论**：正面确认项——清零路径有效、日志零泄漏、MAC 覆盖完整、计时均匀、回环硬门不可绕、8 MiB 强制点正确、close() 双删已修、shim 门控干净。缺陷：**P0 = 0，P1 = 0；P2 × 6，P3 × 16**，与审查 #3 的 F-1..F-10 无重叠（唯一相邻点 7.3"无通道事件丢弃"已由 Phase 7 的 F-4 修复覆盖）。全部 22 项逐条处置见缺陷台账（P2 全修；P3 修 8 项、justified 8 项）。

## 缺陷台账

## 审查 #3 · Standards/Spec 审查（子代理 #3，read-only，2026-12-25）

范围：AGENTS.md 四准则（Think Before Coding / Simplicity First / Surgical Changes / Goal-Driven Execution）、MCP Streamable HTTP 规范一致性、ADR 0211 退出码表、Write scope 与开放 PR 交集声明、Completion gate 逐条预核验。

**结论**：无代码语义缺陷；两处 P1 均为声明/文档层面，Phase 7 修复后 gate 8 可满足（P0/P1 = 0）。发现清单：

- **F-1（P1）CHANGELOG.md 越界改行**：我的插入把既有 `## [Unreleased] - Session resilience` 标题降级为单 `#`（子串替换副作用）。该文件不在 Write scope 明文清单且被 3 条开放 PR 持有。→ **已修复**：标题还原，`git diff origin/master -- CHANGELOG.md` 复核为纯新增（0 删除行）；受裁例外声明并入 D-4 修订（见 F-2）。
- **F-2（P1）gate 7 交集声明失实**：受裁交集实为 3 文件（`tests/CMakeLists.txt` + `CHANGELOG.md` + `.gitignore`），此前声明为 1。→ **已修复**：BASELINE §3 表格补两行、DECISIONS D-4 增补"Phase 7 修订"三文件声明（各文件授权来源分别注明：Write scope 明文 / runbook 白名单 / 逐 track 惯例的自我裁定）。
- **F-3（P2）协议版本头接受面过宽**：`isDateLikeVersion` 接受任意日期形值（如 `2030-01-01`），规范 MUST 是 invalid **or unsupported** 都 400。→ **已修复（代码）**：收窄为受支持修订集 `{2024-11-05, 2025-03-26, 2025-06-18}`，测试补两断言（受支持 200 / 日期形未支持 400）；D-7 与用户文档同步。
- **F-4（P3）SSE 防御性转发路径**：dispatch 外到达的 response/error 帧被写入 SSE 流；服务器从不主动发 response，响应进 SSE 通道只对 server→client request 有定义。→ **已修复（代码）**：改为丢弃 + `transportRejected` 信号（含原因串）。
- **F-5（P3）用户文档缺 HTTP 边缘行为**：chunked 400 / 第二 SSE 流 503 / 协议版本行为未写进 docs。→ **已修复**：docs/agent/mcp-resources.md HTTP 节补"HTTP edge behavior"段。
- **F-6（P3）D-6 未记 prompt-cancel 选择**：交互提示 EOF/Ctrl-D → 6 是既定选择但未记录。→ **已修复**：D-6 补一行。
- **F-7（P3）D-6 缺 manifest→2 行**：文档表（export-encryption.md）有，DECISIONS 映射表漏。→ **已修复**：D-6 补一行。
- **F-8（P3）405 缺 Allow 头**：HTTP 语义建议 405 携带 `Allow`。→ **已修复（代码）**：405 响应加 `Allow: POST, GET, DELETE`。
- **F-9（P3）commit-message/evidence 同步提示**：后续 commit 信息需与 EVIDENCE 记录一致（Phase 7 提交按此执行）。
- **F-10（P3）EVIDENCE 缺断言命令原文**：存在性断言只记了结果没记命令行。→ **已修复**：EVIDENCE 补两条命令原文。

## 缺陷台账

| ID | 来源 | 级别 | 摘要 | 处置 |
| --- | --- | --- | --- | --- |
| F-1 | 审查 #3 | P1 | CHANGELOG 既有标题被降级（越界改行） | 已修复（还原为纯新增 + D-4 声明） |
| F-2 | 审查 #3 | P1 | gate 7 受裁交集实为 3 文件，声明为 1 | 已修复（BASELINE §3 + D-4 三文件声明） |
| F-3 | 审查 #3 | P2 | 协议版本头日期形即接受（规范应 unsupported 也 400） | 已修复（收窄至支持集 + 测试两断言） |
| F-4 | 审查 #3 | P3 | SSE 防御路径转发 response 帧 | 已修复（丢弃 + transportRejected） |
| F-5 | 审查 #3 | P3 | 文档缺 chunked/503/版本行为 | 已修复（mcp-resources.md 补段） |
| F-6 | 审查 #3 | P3 | prompt-cancel 退出码选择未记录 | 已修复（D-6 补行） |
| F-7 | 审查 #3 | P3 | D-6 缺 manifest→2 映射 | 已修复（D-6 补行） |
| F-8 | 审查 #3 | P3 | 405 缺 Allow 头 | 已修复（加 Allow） |
| F-9 | 审查 #3 | P3 | commit/evidence 同步提示 | Phase 7 提交时执行 |
| F-10 | 审查 #3 | P3 | EVIDENCE 缺断言命令原文 | 已修复（补录命令） |
| A-1 | 审查 #2 | P2 | 临时名可预测 + 无 O_EXCL：pack 可截断预置 symlink 指向的任意文件、unpack 明文可入攻击路径（output_crypto.cpp:1108/1357/1365/1388） | 已修复：scratch 全部不可预测名（scratchToken=8B 熵 hex）+ vault 改 building 临时名终态原子 rename + 既有 vaultPath（含预置 symlink）类型化拒绝（更强防护）+ 解包 scratch 移入新建 destDir；回归测试覆盖"vault 路径预置 link → 拒收且受害文件无损"与"legacy scratch 预置 link → 打包成功且受害文件无损" |
| A-2 | 审查 #2 | P2 | 解包 rename 跨文件系统必败（EXDEV；U 盘/挂载交付不可用）且明文暂存落 vault 盘（output_crypto.cpp:1388/1416） | 已修复：scratch 一并移入 destDir（与 rename 目标同 fs），EXDEV 消除，明文暂存只落目标盘 |
| A-3 | 审查 #2 | P2 | CLI 交互提示接受空口令（空口令 vault 任何人可开；GUI 有门槛 CLI 无）（outputs_crypto_commands.cpp:165-172/203-229） | 已修复：提示路径空口令 → 类型化 6 INVALID_INPUT（"vault password must not be empty"）；env 空值本就回退提示路径，不变 |
| A-4 | 审查 #2 | P2 | 桥连接数无上限 → N 连接 × 8 MiB 缓冲内存放大（mcp_http_bridge.cpp:307-330/534-545） | 已修复：`Options.maxConnections=16`，超出 503 + close；新增 `setOptions`（同时解决 Options 不可配置）；测试覆盖 503 与上限释放 |
| A-5 | 审查 #2 | P2 | 僵尸会话无恢复：客户端崩溃未 DELETE → initialize 永久 400（mcp_http_bridge.cpp:668-683） | 已修复：**无会话头的 initialize 替换孤儿会话**（旧 id 立即 404，sessionEnded 正常发；带活跃 id 的二次 initialize 仍是规范 400）；新增崩溃恢复测试 |
| A-6 | 审查 #2 | P2 | 桥 sendError 恒发 `id:null`，丢失 JSON-RPC 请求关联，无测试（mcp_http_bridge.cpp:150-163） | 已修复：镜像基类 id 语义（缺失抑制 / 显式 null / 合法回显，#644 同形）；transport errors 用例补 unknown-method → id:77 回显断言 |
| A-7 | 审查 #2 | P3 | 头声明 iterations 无上限：篡改容器可设 1e8+ 轮 → 解包 CPU-DoS（KDF 先于 MAC 验证） | 已修复：`kMaxIterations=10M`，读头后、派生前类型化拒绝；pack 侧同样拒绝超限请求；测试两条（pack 拒收 + 篡改容器快速 BadHeader） |
| A-8 | 审查 #2 | P3 | mintSessionId 熵失败回退全零（可预测会话 id）（mcp_http_bridge.cpp） | 已修复：熵失败返回空 → 建会话路径类型化 500 拒绝；Windows rand_s 失败同 |
| A-9 | 审查 #2 | P3 | Options 死旋钮（不可配置） | 已修复：公共 `setOptions()`（测试用于 maxConnections=1） |
| A-10 | 审查 #2 | P3 | chunked 400 行为无测试 | 已修复：transport errors 用例补 chunked → 400 断言 |
| A-11 | 审查 #2 | P3 | CLI 口令不匹配早退分支不清零（堆残留口令字节）（outputs_crypto_commands.cpp:215-218） | 已修复：mismatch 分支补 secureWipeString(first/second) |
| A-12 | 审查 #2 | P3 | 头解析不拒重名条目（overwrite=true 时后者静默覆前者） | 已修复：parseHeaderJson 拒绝重复名（BadHeader） |
| A-13 | 审查 #2 | P3 | offset 求和非溢出安全（近 2^63 可回绕过界；后续仅 typed IoError，无绕过，纯硬化） | 已修复：改为减法安全式（offset/bytes/mac 逐项对 fileSize 比较） |
| A-14 | 审查 #2 | P3 | abortPack 后端失败分支不清 .part 残件 | 已修复：该分支补 fs::remove(ctPath)（best effort） |
| A-15 | 审查 #2 | P3 | verify→unpack 的 TOCTOU 兜底理由未成文 | 已修复：docs/security/export-encryption.md「残差与威胁模型边界」节成文（头 sha256 已被 headerMac 认证，与 MAC 等效绑定明文） |
| A-16 | 审查 #2 | P3 | KEK env 残差与 PATH 假 openssl 未成文声明 | 已修复：并入上节（同 uid 边界内不设防、两次 exec 走调用方 PATH，记录备查） |
| A-17 | 审查 #2 | P3 | kill -9 残留明文 .plain 未声明（连带 abortPack 残件） | 已修复：上节成文（kill 残留固有、成败路径均清理、暂存不可预测且目录新建）+ A-14 代码侧补清理 |
| A-18 | 审查 #2 | P3 | 对话框 toStdString() 临时 UTF-8 副本不可清零 | justified：QString 残差同类，已在 docs/45 残差节与实现头注释声明（审查自评为"文档面确认项而非缺陷"） |
| A-19 | 审查 #2 | P3 | 常时比较硬化（长度先行泄漏） | justified：constantTimeEquals 仅作用于定长 32B MAC，长度恒定无泄漏面 |
| A-20 | 审查 #2 | P3 | dispatch 重入隐患（当前 handler 全同步、不可达） | 已修复（守卫）：processBuffer 入口 m_dispatching 时丢弃连接 + transportRejected（防未来 handler 自旋事件循环 smear 帧） |
| A-21 | 审查 #2 | P3 | 重复 Content-Length 取首值；超发体字节被流水线化重解析 | 已修复：冲突重复 CL → 400；声明长度之外字节 → 400 + close（单请求传输，无流水线化） |
| A-22 | 审查 #2 | P3 | SSE 写缓冲无背压上限（不读的客户端无界积累） | 已修复：服务端积压 4 MiB 上限，超限丢弃该流 + transportRejected（对齐 idle-close 姿态，文档同步）；windowsQuote：QProcess 直接传参不走 shell、路径非尾反斜杠，justified |

## 审查 #2 · 对抗审查检查单（子代理 #2，Phase 6 执行）

范围（GOAL 指定 P0/P1 焦点）：
1. 口令与派生密钥的内存生命周期与清零（SecureBytes wipe 路径、QString 残差、openssl 子进程 env 残留窗口）。
2. 口令进入日志或崩溃记录的路径（qDebug/qWarning、崩溃报告、stderr、envelope、翻译条目）。
3. 容器格式的完整性绕过（头 MAC 与文件 MAC 覆盖面、offset/size 一致性、b64/hex 解码边界、截断）。
4. 错误口令的计时侧信道（常数时间比较覆盖、PBKDF2 固定轮数、提前失败路径）。
5. HTTP 桥接是否可能绑定非回环地址（API 面、默认值、测试覆盖）。
6. 请求体大小上限与并发（8 MiB 强制点、慢客户端、多 socket 并发下 dispatch 的重入）。
7. SSE 连接泄漏（idle 关闭、DELETE/disconnect 清理、m_sseChannel 一致性）。
