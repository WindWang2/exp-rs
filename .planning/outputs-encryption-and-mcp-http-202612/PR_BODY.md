## 摘要

GOAL 04 —— outputs 系列自 phase 1 起挂账的两个后续项一次落地：**口令保护的导出包**与 **MCP Streamable HTTP 传输（仅本地回环）**。

**WP A · 导出加密核心**（`src/processing/framework/output_crypto.{h,cpp}`，Qt-free）：容器格式 `sicnu.export-vault/1`——12B 前导 + 明文头 JSON（schema/kdf/cipher/文件清单 name·size·sha256·nonce·offset）+ headerMac + 逐文件 密文‖fileMac。全部公开标准原语、无自创算法：PBKDF2-HMAC-SHA256（RFC 8018，默认 600k 轮，头内声明）、HMAC-SHA256 域分隔双 MAC（RFC 2104）、AES-256-CTR（NIST SP 800-38A，每文件随机 nonce 作 IV）、Encrypt-then-MAC（认证先于解密：口令错误或任一字节被篡改 → `AUTH_FAILED`，任何明文不落盘）。明文头使无口令也能核对清单；头不含任何密文衍生字段（MAC 在容器体内，头长不依赖密文）。全链路 64 KiB 流式，单文件上限 8 GiB，内存占用与文件大小无关（64 MiB 用例 RSS 增量 < 64 MiB）。密码学后端为接缝（`OutputCryptoBackend`）：默认 `openssl-enc-aes-256-ctr` 驱动系统 `openssl enc` 工具（密钥经环境变量、永不出现在 argv/日志/磁盘；显式 `-iv` 传 nonce；工具缺失 → 类型化 `BACKEND_UNAVAILABLE`，绝不回退自制密码）。SHA-256/HMAC/PBKDF2 进程内实现带 FIPS 180-4 / RFC 4231 / RFC 8018 发布向量测试。

**WP B · 编排 + CLI**（`export_archive.{h,cpp}`、`outputs_crypto_commands.{h,cpp}`）：`outputs pack/unpack` 把已导出目录装进容器、还原后**回接既有 manifest 校验链**（`verifyExportedTree`：vault 层失败 → 3，还原 manifest 失败 → 2，后端缺失 → 5，用法/结构性 → 6，ADR 0211 表内映射）。路径穿越防护（拒绝绝对路径/`..`/反斜杠）、symlink 不跟随不打包。口令从 `SICNU_EXPORT_VAULT_PASSWORD` 或回显关闭的终端提示读取。

**WP C · Dock 入口**：「窗口 → 加密导出包…」（`ExportCryptoDialog`：口令 + 确认 + 强度提示，不持久化，关闭即清空；`main_window_docks.cpp` 单一调用点；zh_CN 翻译 21 条，freshness gate PASS）。

**WP D · MCP Streamable HTTP**（`src/agent/mcp_http_bridge.{h,cpp}`）：`McpServer` 子类覆写 protected-virtual 传输缝，`mcp_server.{h,cpp}` **零改动**。单端点 `/mcp`：POST 单条 JSON-RPC（application/json 应答，notification 202）、GET = 唯一 server→client SSE 通道、DELETE 结束会话；OS 熵铸造 `Mcp-Session-Id` 并**复用 phase-3 订阅会话键**（drop-before-rebind）；Origin 校验（DNS rebinding MUST）、8 MiB 请求体上限（413）、16 KiB 头上限（431）、SSE 空闲 90 s、非回环绑定在 API 内**类型化拒绝**（无任何其它监听路径）。协议版本头仅接受受支持修订集 `{2024-11-05, 2025-03-26, 2025-06-18}`（invalid/unsupported 均 400）。

决策记录：`docs/adr/0217-export-vault-and-mcp-http.md`；安全/用法文档：`docs/security/export-encryption.md`、`docs/cli/outputs.md`（加密导出包节）、`docs/agent/mcp-resources.md`（HTTP 传输节）。

## Test evidence（local only — no CI）

未使用 CI，也不等待 CI；验收全部来自本地命令（完整命令+退出码见 `.planning/outputs-encryption-and-mcp-http-202612/EVIDENCE.md`）：

| Gate | 命令（`QT_QPA_PLATFORM=offscreen`，`ctest -j1`） | 结果 |
| --- | --- | --- |
| 1 | `ctest -R "test_output_crypto"` | 18/18 PASS（FIPS/RFC 向量、往返、六区域篡改、大文件 RSS、迭代上限、symlink-scratch 回归） |
| 2 | `ctest -R "test_export_archive\|cli_outputs_crypto"` | 4/4 + 31 项子断言 PASS（退出码 0/2/3/5/6 全路径、口令不出现在 argv/stdout/stderr） |
| 3 | `ctest -R "^test_export_crypto_dialog"` + 翻译 freshness 脚本 | 1/1 PASS；FRESHNESS GATE: PASS (unfinished=0) |
| 4 | `ctest -R "^test_mcp_http_bridge"` | 9/9 PASS（会话规则、SSE 通知、上限、回环拒绝、协议版本门、崩溃恢复、连接上限） |
| 5 | 存在性断言两条（goal-template 原文） | 输出空 → PASS |
| 6 | `ctest -R "test_output_catalog\|test_output_export\|cli_outputs"` | 48/48 PASS（一至四期无回归） |
| 7 | `git diff origin/master --name-only` 与 OWNED_BY_OPEN_PR 并集比对 | 仅 3 个受裁文件（见 Review notes）；被持有文件与 `.github` 零触及 |
| 8 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | 0（三审查入档：#3 F-1..F-10 + #2 P2×6/P3×16 全部 fixed 或 justified） |
| 9 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |

审查后的完整复跑（`ctest -R "^test_output_crypto|^test_export_archive|^test_mcp_http_bridge|cli_outputs_crypto" -j1`）→ **100% tests passed out of 32**。

口令纪律核查：`grep -i password src/app/dialogs/export_crypto_dialog.cpp | grep -cE "qDebug|qWarning|qInfo|qCritical"` → 0。

## OUT_OF_SCOPE / 后续项

- `src/cli/cli_commands.cpp` 的 `outputs pack/unpack` 分发接线（文件被 #2863 持有；shim + `docs/cli/outputs.md` 已给出接线说明，接一行路由即可）。
- `src/app/main.cpp` 的 `--mcp-http <port>` 入口接线（文件被 #2870 持有）。
- `pi/` 桥接侧 MCP HTTP 客户端（→ 05 track）。
- 网络传输鉴权与多会话（回环单会话之外的形态）。
- 进程内审计密码库引入（DECISIONS D-1 人工决策项；当前默认后端 = 系统 openssl 工具，不可用时类型化拒绝）。
- CHANGELOG 顶部新段与 open PR（#2871/#2867/#2866）的合并顺序协调。

## Review notes

- **受裁交集（gate 7）共 3 个文件，全部声明**（DECISIONS D-4 及其 Phase 7 修订）：
  1. `tests/CMakeLists.txt` —— GOAL Write scope 显式包含"注册行"，仅追加注册块、不改既有行；
  2. `.gitignore` —— runbook 第 2 步明文要求的三行 `.planning/…` 白名单，仅追加行；
  3. `CHANGELOG.md` —— 不在 Write scope 明文清单，按仓库逐 track 顶部 `## [Unreleased]` 惯例**自我裁定**追加新段；已核对 `git diff origin/master -- CHANGELOG.md` 为纯新增（0 删除行，不动既有行）。该文件被 #2871/#2867/#2866 持有，合并顺序由 reviewer 定夺；如需移出本 PR 可无痕摘除。
- 三份独立审查（Phase 0 基线 / 对抗 / Standards-Spec）入档 `.planning/…/REVIEW_LOG.md`，缺陷台账 32 项全部 fixed 或 justified：Standards 审查 F-1..F-10（含 CHANGELOG 标题还原、协议版本门收窄至受支持修订集、SSE 防御路径改丢弃+transportRejected、405 补 Allow）；对抗审查 P2×6 全修（scratch 不可预测名 + vault 原子 rename + 解包同盘放置与 EXDEV 消除、CLI 空口令类型化拒收、连接上限 16 + 503、sendError 回显请求 id、无头 initialize 替换僵尸会话）与 P3×16（iterations 10M 预认证上限、SSE 背压 4 MiB、重复/超发 Content-Length 400、dispatch 重入守卫、重名条目拒绝、溢出安全 offset 检查、熵失败拒绝建会话等 11 项代码修复 + 4 项 documented-justified，残差成文于 `docs/security/export-encryption.md`「残差与威胁模型边界」节）。
- 零依赖新增（vcpkg.json 未动）；密码学全部为公开标准 + 系统工具；口令不落盘/不进日志/不进 argv（CLI 交互用 termios 回显关闭，测试有专项断言）。
- P0：无。
