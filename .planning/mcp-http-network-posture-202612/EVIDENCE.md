# EVIDENCE — mcp-http-network-posture-202612

证据纪律：每条能力声明 = 本地命令 + 退出码；`ctest -R` 先 `ctest -N -R` 记匹配数；令牌字节永不落盘；无 CI，一切验收来自本地命令。

## Phase 0（2026-12-30）

| 命令 | 退出码 | 结果摘要 |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | 无新引用冲突 |
| `git rev-parse origin/master` | 0 | `08653f39d8`（GOAL 基线 `8ef6a2daa` 之后 12 提交，全属已合入的 #3019；明细见 BASELINE §1） |
| `gh auth status` | 0 | 已登录 WindWang2（keyring），无需重试 |
| `gh pr list --state open --limit 50 --json …` | 0 | 4 个开放 PR（#3020/3021/3022/3023）；对 track 相关路径过滤均 0 交集（BASELINE §2） |
| `ls docs/adr \| sort \| tail` | 0 | 最高号 `0222-mcp-http-sessions-and-auth.md` → 本 track ADR = 0223 |
| `grep -rn 'readOnlyHint\|destructiveHint\|idempotentHint' src/ \| wc -l` | 0 | `0`（工具目录无副作用标注 → 依据表手工建立，BASELINE §3） |
| `grep -rn -- '-3200[0-9]' src/agent/mcp_server.cpp src/agent/mcp_http_bridge.cpp` | 0 | `-32000`×8、`-32002`×3；`-32001` 空闲 → `kReadOnlyToolErrorCode = -32001` |
| `grep -rn 'mcp_http' --include='CMakeLists.txt' src/ cmake/` | 0 | app TU 宿主 = `src/app/CMakeLists.txt:328-332`；`src/agent/CMakeLists.txt` 无 mcp_http 行 → 不新增源文件即无登记需求（DECISIONS D-7） |
| `git worktree add ../exp-rs-mcp-http-network-posture-202612 -b zcode/mcp-http-network-posture-202612 origin/master` | 0 | 18263 文件检出，HEAD = `08653f39d8` |
| `git check-ignore -v .planning/mcp-http-network-posture-202612/GOAL.md; echo $?` | 1（期望） | 无输出（白名单生效，runbook 第 2 步通过） |

### 资源日志（Build resources 硬约束）

- 本宿主可测（Linux `ps`/`uptime` 可用）。Phase 0 无构建；构建期每 60 s 的 CPU/RSS 日志随各 Phase 追加。

## OUT_OF_SCOPE（Autonomy default #6 登记；Phase 0 起持续追加）

- **TLS 终止**：本 track 之后令牌在链路上仍可见；非回环暴露仅限可信二层网段或 TLS 终止反向代理（ADR 0222 §7 / network-boundaries R4 延续）。
- **OAuth / MCP Resource Server 形态**：仅记录不实现。
- **`resources/subscribe` 的网络化推送**。
- **Pi 默认后端切换**。
- **Pi 桥客户端的 loopback 限制**：`HTTP_LOOPBACK_HOSTS` 使 Pi 桥无法直连非回环端点——本 track 不改（客户端侧反代/隧道属部署话题）；r48 e2e 因此全部走 `127.0.0.1`。
