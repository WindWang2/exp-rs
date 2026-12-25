# EVIDENCE — wiring-debts-202612

每条能力声明 → 本地命令 + 退出码。未执行的事项显式标注 `not-executed`。

## Phase 0 — 基线审计

- `git fetch origin --prune` → exit 0
- `git rev-parse origin/master` → `33dbcba45762ec9bece2c8a965f6bf9fa2946757`（= GOAL 基线）
- `git log --oneline 33dbcba45..origin/master` → 空（exit 0，无新提交）
- `gh auth status` → exit 0（WindWang2，keyring）
- `gh pr view 2873` / `gh pr view 2872` → 正文读取成功（OUT_OF_SCOPE/后续项与 GOAL "Current state" 表逐条一致；只读正文/标题/文件清单，未读取任何检查状态）
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`（exit 0）
- 前序 track 记录：`.planning/outputs-encryption-and-mcp-http-202612/{PR_BODY.md,DECISIONS.md,EVIDENCE.md}`、`.planning/run-history-cross-project-and-bridge-sync-202612/{PR_BODY.md,DECISIONS.md}` 读取完成（工作树 `exp-rs-outputs-encryption-and-mcp-http-202612` / `exp-rs-run-history-cross-project-and-bridge-sync-202612` 内）
- 欠账 grep 复现（worktree = origin/master 内容）：
  - `git grep -n -E '"pack"|"unpack"|outputs_pack|outputsCrypto' -- src/cli/cli_commands.cpp` → **0 命中**（exit 1）
  - `git grep -n -E 'history_export|runHistoryCommand|"export"|"prune"|HistoryCommand' -- src/cli/cli_commands.cpp` → 仅 `catalog export` 分支命中（:3398-3399，与 history/outputs 无关）
  - `git grep -n -E 'mcp-http|McpHttpBridge|mcp_http' -- src/app/main.cpp` → **0 命中**（exit 1）
- `cmake --preset linux-dev` → **exit 0**（Generating done，49.6 s）
- 构建：`cmake --build --preset linux-dev --target sicnu_geo_rs_cli sicnu_geo_rs` → 后台执行中（结果回填）
- 资源监控：每 60 s load%/RSS 后台记录（监控进程 exec_5e189a71）
- `git check-ignore -v .planning/wiring-debts-202612/GOAL.md` → 打印决定性负模式 `.gitignore:1022:!.planning/wiring-debts-202612/*.md`，exit 0；`git check-ignore`（无 -v）→ 无输出 exit 1（未忽略 ✓）；`git add --dry-run` → addable ✓（与 outputs-encryption track EVIDENCE :31-32 同形）

### 本机复现欠账（真实二进制）

（构建完成后回填）

## OUT_OF_SCOPE（本 track 发现，不修）

（空 — 暂无）
