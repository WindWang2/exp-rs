# PLAN — outputs-encryption-and-mcp-http-202612

四个工作包按序（GOAL Work packages），每包 = 失败用例先行（tdd skill）→ 实现 → 定向 ctest → commit → fetch/rebase。

## 文件与目标映射

| WP | 新文件 | 注册/接线 | 测试 |
| --- | --- | --- | --- |
| A | `src/processing/framework/output_crypto.{h,cpp}` | `src/processing/CMakeLists.txt`（追加两行） | `tests/test_output_crypto.cpp`（源内联 TU，照 test_mcp_resources 范式） |
| B | `src/processing/framework/export_archive.{h,cpp}`、`src/cli/outputs_crypto_commands.{h,cpp}`（含 shim main） | `src/processing/CMakeLists.txt`、`tests/CMakeLists.txt`（shim + add_test） | `tests/test_export_archive.cpp`、`tests/cli_outputs_crypto.py` |
| C | `src/app/dialogs/export_crypto_dialog.{h,cpp}` | `src/app/CMakeLists.txt`、`src/app/main_window_docks.cpp`（唯一调用点）、`resources/translations/sicnu_zh_CN.ts` | 对话框离屏 Catch2（挂哪？→ 独立轻目标或并入既有 app 测试注册模式；详见 Phase 3 落点记录） |
| D | `src/agent/mcp_http_bridge.{h,cpp}` | `src/agent/CMakeLists.txt`（+Qt6::Network）、`tests/CMakeLists.txt` | `tests/test_mcp_http_bridge.cpp`（照 test_mcp_server 注册） |
| 5 | `docs/security/export-encryption.md`（新）、`docs/cli/outputs.md`（+节）、`docs/agent/mcp-resources.md`（+节）、`docs/adr/0217-export-vault-and-mcp-http.md`（新） | — | `scripts/check_translation_freshness.py`；存在性断言两条 |

## 顺序与门禁

1. **Phase 0**（本文件）：基线 + 选型 + 落盘。✅
2. **Phase 1 / WP A**：`sicnu.export-vault/1` 容器核心。TDD 序：sha/hmac/pbkdf2 自检向量（NIST/RFC 测试向量）→ 容器往返 → 错误口令 → 篡改 → 密钥清零 → openssl 后端可用性/加密矩阵 → 大文件内存。门禁 gate 1。
3. **Phase 2 / WP B**：ExportArchive 编排（目录↔包 + verifyExportedTree 复用）+ CLI 命令 + shim。门禁 gate 2。
4. **Phase 3 / WP C**：ExportCryptoDialog（输入/确认/强度/不记忆）+ docks 调用点 + 翻译。门禁 gate 3。
5. **Phase 4 / WP D**：McpHttpBridge。TDD 序：initialize 往返 → tools/list → 202 通知 → SSE 通知 → 会话 id 校验 → DELETE → 8 MiB 上限 → 非回环拒绝 → Origin → 头超限。门禁 gate 4。
6. **Phase 5**：三份文档 + ADR 0217 + 翻译门禁 + 回归三族（gate 6）+ 存在性断言。
7. **Phase 6**：子代理 #2 对抗审查 / #3 Standards 审查（+主代理内联保底）。
8. **Phase 7**：修复 + rebase + push + PR（runbook 6-7）。

## 资源纪律

- configure/build：`cmake --preset linux-dev` / `cmake --build --preset linux-dev`（-j2 封顶；RSS>70% 或 load>1.5×cores 时 -j1；60s 间隔 CPU/RSS 日志）。
- 测试：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R <family> -j1`。
- 每 Phase commit 一次；commit 后 `git fetch origin && git rebase origin/master`。

## 后续项（不在本 track）

1. `src/cli/cli_commands.cpp`：`outputs` 分发分支加 pack/unpack 路由（文件被 #2863 持有）。
2. `src/app/main.cpp`：`--mcp-http <port>` 入口接线（被 #2870 持有）。
3. `pi/`：桥接侧 MCP HTTP 客户端（GOAL 明确 → 05）。
4. 网络传输的鉴权与多会话（回环单会话之外的形态）。
5. 进程内审计密码库引入（D-1 的人工决策项）。
