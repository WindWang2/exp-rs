# PR_BODY — outputs-encryption-and-mcp-http-202612

> 终态由 Phase 7 生成；本骨架先占位。创建 PR 时以本文件为 `--body-file`。

## 标题

feat: 口令保护的导出包（sicnu.export-vault/1）与 MCP Streamable HTTP 传输（本地回环）

## 摘要

（待 Phase 7 填：两能力、容器格式、后端决策、传输语义）

## Test evidence（local only — no CI）

未使用 CI，验收全部来自本地命令（EVIDENCE.md 全量记录，含退出码）。

（待 Phase 7 填：gate 1-9 逐条命令与结果）

## OUT_OF_SCOPE / 后续项

- `src/cli/cli_commands.cpp` 的 `outputs pack/unpack` 分发接线（文件被 #2863 持有；shim + 文档已给出接线说明）。
- `src/app/main.cpp` 的 `--mcp-http <port>` 入口接线（文件被 #2870 持有）。
- `pi/` 桥接侧 MCP HTTP 客户端（→ 05）。
- 网络传输鉴权与多会话。
- 进程内审计密码库引入（DECISIONS D-1 人工决策项；当前默认后端 = 系统 openssl 工具，不可用时类型化拒绝）。

## Review notes

- tests/CMakeLists.txt 被开放 PR 持有但 GOAL Write scope 显式含注册行（DECISIONS D-4；gate 7 唯一受裁交集）。
- P0 (out of scope)：无。

（待 Phase 7 完整生成）
