# PR BODY — pi-sdk-1-8-integration

（Phase 9 定稿；骨架先落盘满足 Required planning files）

## Summary

产品运行时 SDK `@earendil-works/pi-coding-agent` 1.7.0 → 1.8.0：锁/制品/integrity/补丁/notices 一次到位；三处破坏性变更逐项核对（wrapper 零引用证明 + 回归断言）；`pi.appendUsage()` 指标接入（可选字段，向后兼容）；外部桥接在隔离 `PI_CODING_AGENT_DIR` 下以 1.8.0 CLI 完成 e2e；`mcp.json` `$schema` 文档化。

## Evidence

见 `.planning/pi-sdk-1-8-integration/EVIDENCE.md`（本地命令 + 退出码；无 CI 证据）。

## 未完成项清单

（无 / Phase 9 定稿时如实填写）
