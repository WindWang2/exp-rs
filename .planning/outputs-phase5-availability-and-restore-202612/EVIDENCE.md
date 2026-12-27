# EVIDENCE — outputs-phase5-availability-and-restore-202612

政策：每条能力声明对应一条本地命令 + 退出码；跑不了的明确标 `not-executed`。禁止读取 CI/远端运行结果。

## Phase 0（2026-12-28）

| 声明 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 与 baseline 一致 | `git fetch origin --prune && git rev-parse origin/master` | exit 0，`12906c22f369301dbab64ea2630017aac7568027`；`git log --oneline 12906c22f..origin/master` 空 |
| gh 登录态 | `gh auth status` | exit 0，WindWang2 (keyring) |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | exit 0，8 个（#3002–#3009），文件清单见 BASELINE §0 |
| 本机 openssl | `openssl version; which openssl` | exit 0，`OpenSSL 4.1.1 1 Dec 2026`，`/usr/sbin/openssl` |
| 子代理 #1 基线审计 | Explore 子代理（只读），独立核对探测时机 / DC schema / 保留策略调用面 / 测试注册 / preset / 翻译 | 完成，报告全文并入 BASELINE §1–§5（关键修正：CLI 二进制路径 `.build/linux-dev/sicnu_geo_rs_cli`；Data Doctor 无 output catalog；`toArchive` 计数器非评估器自增） |
| 新接缝无撞名 | `grep -rn "sicnu.crypto-backend-status\|check-backend\|restore-point\|restorePoint" src tests` | 0 命中（子代理复核） |
| 事实表来源 | WebFetch openssl-library.org / github libsodium LICENSE / vcpkg.io / doc.qt.io qt-6.8 | 4 页取到（内容见 BASELINE §4）；包体增量与 OpenSSL 官方平台矩阵 = `not-verified` |
| gate 9 预检 | `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/outputs-phase5-availability-and-restore-202612/GOAL.md \| grep -vc "grep -E"` | `0` |
| worktree 创建 | `git worktree add ../exp-rs-outputs-phase5-availability-and-restore-202612 -b zcode/outputs-phase5-availability-and-restore-202612 origin/master` | exit 0，HEAD 12906c22f3 |

## Runbook 第 2 步：.gitignore 白名单与 check-ignore

（待首次 commit 后填写）

## Phase 1（工作包 A）

（待填：configure 退出码、构建日志摘要、ctest 输出、`git status --porcelain`）

## Phase 2（工作包 B）

（待填）

## Phase 3（工作包 C）

（待填）

## Phase 4（工作包 D）

（待填）

## Phase 5（收口验证）

（待填：ctest 家族全绿、存在性断言、local-gate --fast 退出码）

## Phase 6（交叉复核）

（待填：#2 对抗审查、#3 标准审查结论 + REVIEW_LOG 摘要）

## Phase 7（rebase / push / PR）

（待填：rebase 结果、push stderr（如失败）、PR URL）

## OUT_OF_SCOPE（范围外发现，不修）

- 进程内加密后端的引入（OpenSSL::Crypto / vcpkg openssl / libsodium）——#2873 D-1 人工决策项；本 track 仅备齐事实表（docs/security/export-encryption.md）。
- MCP HTTP 的多会话与鉴权（mcp_http_bridge / mcp_server 只读）。
- `scripts/local-gate.sh` 的 `words` 步骤仍指向前一 track 的 planning 目录（:310，`outputs-phase4-publish-convert-202612` 前身）——对本 track 打印 not-executed；gate 9 的 GOAL.md grep 由本 track 自行执行补位。属上轨遗留，不动 scripts（不在 write scope）。
- （后续发现在此追加）

## 预算行（phase 超 1.5× 分配时追加）

（暂无）
