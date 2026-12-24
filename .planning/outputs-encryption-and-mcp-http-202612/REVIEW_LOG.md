# REVIEW_LOG — outputs-encryption-and-mcp-http-202612

终态要求（gate 8）：三份独立审查写入本文件，P0/P1 = 0，P2/P3 fixed or justified。
`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。

## 审查 #1 · Phase 0 基线审计（子代理 #1，read-only，2026-12-25）

- 范围：两项缺口现状、可依赖公开接口、开放 PR 交集。完整报告并入 BASELINE §4/§5 与 DECISIONS。
- 发现：GOAL 现状表的 HMAC 归属表述修正（QCryptographicHash 而非 QMessageAuthenticationCode；仓库 HMAC 0 先例）；`build-dev` 预设不存在（→ D-8）；outputs.md/mcp-resources.md 为存量文件（→ D-9）；0215/0216 实际未占用（→ D-3 仍取 0217）。均已在 DECISIONS 记录处置。
- 分级：无 P0/P1。

## 审查 #2 · 对抗审查（子代理 #2，read-only）

（Phase 6 执行后填：口令与派生密钥内存生命周期/清零、口令入日志或崩溃记录路径、容器完整性绕过、错误口令计时侧信道、HTTP 桥接非回环绑定、请求体上限与并发、SSE 连接泄漏）

## 审查 #3 · Standards/Spec 审查（子代理 #3，read-only）

（Phase 6 执行后填：AGENTS.md 四准则、MCP 规范一致性、ADR 0211、Completion gate 逐条预核验）

## 缺陷台账

| ID | 来源 | 级别 | 摘要 | 处置 |
| --- | --- | --- | --- | --- |
| （空——Phase 6 填） | | | | |

## 审查 #2 · 对抗审查检查单（子代理 #2，Phase 6 执行）

范围（GOAL 指定 P0/P1 焦点）：
1. 口令与派生密钥的内存生命周期与清零（SecureBytes wipe 路径、QString 残差、openssl 子进程 env 残留窗口）。
2. 口令进入日志或崩溃记录的路径（qDebug/qWarning、崩溃报告、stderr、envelope、翻译条目）。
3. 容器格式的完整性绕过（头 MAC 与文件 MAC 覆盖面、offset/size 一致性、b64/hex 解码边界、截断）。
4. 错误口令的计时侧信道（常数时间比较覆盖、PBKDF2 固定轮数、提前失败路径）。
5. HTTP 桥接是否可能绑定非回环地址（API 面、默认值、测试覆盖）。
6. 请求体大小上限与并发（8 MiB 强制点、慢客户端、多 socket 并发下 dispatch 的重入）。
7. SSE 连接泄漏（idle 关闭、DELETE/disconnect 清理、m_sseChannel 一致性）。
