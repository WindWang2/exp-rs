# EVIDENCE — pi-sdk-1-12-and-acceptance-closure-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。SDK 版本：**1.11.0 → 1.12.0**。No CI：本文件不引用任何远端运行/检查状态。

## Phase 0 — 基线审计 + 前置自检（2026-12-26）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | origin/master = `8e5b6a3688e7c1130277ece256f0b22bb0d8bb0e`；`git log 8e5b6a368..origin/master` 空 |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | 2 个（#2882 29 文件 / #2883 57 文件）；重叠仅 `.gitignore`（DECISIONS D1） |
| npm 供应链 | `npm view @earendil-works/pi-coding-agent@1.12.0 dist.integrity dist.tarball dependencies engines --json`（存档 `.build/pi-1-12-research/`） | 0 | 见 BASELINE §3；tarball 本地 sha512 重算 MATCH |
| CHANGELOG | raw.githubusercontent `packages/coding-agent/CHANGELOG.md` @ main | 0 | [1.12.0] 仅 Changed(2)/Fixed(2)，无 Breaking Changes（BASELINE §3.3 逐字） |
| tag commit | `gh api repos/earendil-works/pi/git/refs/tags/v1.12.0 --jq .object.sha` | 0 | `145f6b3a1f9239e82e587ad60a17290227ae1b55`（type=commit） |
| 补丁锚点 | tarball 解包 grep -cF × 7 | 0 | 7/7 恰好一次；dist 两文件 sha256 与 1.11.0 before_sha256 相同；上游 AuthContext 0 命中（BASELINE §3.4） |
| 源补丁面 | 源归档解包 sha256sum model-runtime.ts | 0 | `2233e028…` = manifest upstream_source_sha256（字节不变） |
| pwsh | `command -v pwsh pwsh-preview powershell` | 1 | 不存在 → `.ps1` 静态对齐 |
| stage 目录 | `build-managed` / `pi18-stages` / `pi17-stages` | 2 | 均不存在 → 全新备齐 |
| 凭据存在性 | bash 逐变量 `[ -n "${!v+x}" ]`（只判存在） | 0 | 9 个变量全部 UNSET → P4 真实采样照旧 not-executed |
| worktree | `git worktree add … -b zcode/pi-sdk-1-12-and-acceptance-closure-202612 origin/master` | 0 | 建立于 `8e5b6a368` |
| 白名单自检 | `git check-ignore -v .planning/pi-sdk-1-12-and-acceptance-closure-202612/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步） |
| GOAL 不可判定词 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" …/GOAL.md \| grep -vc "grep -E"` | 0 | 0 命中（gate 12 预验） |

### git status --porcelain（首次 commit 前）

```text
（首次 commit 后由下文各阶段小节如实粘贴）
```

## Phase 1 — WP A（2026-12-26）

（待填）

## Phase 2 — WP B（待填）

## Phase 3 — WP C（待填）

## Phase 4 — WP D（待填）

## Phase 5 — WP E（待填）

## 验收矩阵逐行（终态，结论 ∈ {passed, partial, not-executed}，证据级别注明）

（Phase 5 终验后回填）

## P4-REAL（真实云端采样）

**not-executed** — 9 个 `_TEST_ENV_NAMES` 凭据/端点/模型/prefix/python_root 变量在本机全部 UNSET（Phase 0 存在性探测，BASELINE §6）。0 次真实调用；不改用本地服务冒充。补齐命令见 `--preflight` 输出。

## default-flip 判定

**`default-flip: not-executed`** — 方案第 10 节双条件（Windows P5 可见交付证据 + P4 accepted）均不满足；默认保持 Native，`src/app/**` 零改动（gate 9 断言见 Phase 5）。

## OUT_OF_SCOPE

（待填）

## 脱敏断言

（Phase 5 终验后回填）

## 预算计量

| Phase | 结束时间 | 工具调用（约） | 备注 |
| --- | --- | --- | --- |
| 0 | 2026-12-26 | ~30 | 基线审计 + 上游盘点 + 规划落盘 |
| 1–7 | 待 | — | — |

## Completion gate 检查

（Phase 5/7 逐条回填）

## 存在性断言（runbook 第 5 步）

（Phase 7 回填）
