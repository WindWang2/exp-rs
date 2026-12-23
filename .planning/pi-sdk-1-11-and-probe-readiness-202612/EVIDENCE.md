# EVIDENCE — pi-sdk-1-11-and-probe-readiness-202612

证据政策：每条能力断言映射到本地命令 + 退出码，或显式标注 `not-executed`。SDK 版本：**1.10.0 → 1.11.0**。No CI：本文件不引用任何远端运行/检查状态。

## Phase 0 — 基线审计 + 前置自检（2026-12-24）

| 检查 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | origin/master = `8de0c23f442541b1599363d40c254c8ed5978e65`，`git log 8de0c23f4..origin/master` 空 |
| gh 登录态 | `gh auth status` | 0 | OK（WindWang2） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` | 0 | 3 个（#2863/#2864/#2866）；重叠分析见 DECISIONS D1 |
| #2847 | `gh issue view 2847 --json number,title,state,body,assignees,labels` | 0 | OPEN、无 assignee、无 PR 认领 → 认领（D2） |
| npm 供应链 | `npm view @earendil-works/pi-coding-agent@1.11.0 dist.integrity dist.tarball dependencies --json` 等（存档 `.build/pi-1-11-research/npm-view-1-11-0.json`） | 0 | 见 BASELINE §3 |
| CHANGELOG | raw.githubusercontent `packages/coding-agent/CHANGELOG.md` @ main | 0 | [1.11.0] 无 Breaking Changes 节 |
| AuthContext 锚点 | tarball 解包 grep -c × 7 | 0 | 7/7 恰好一次（BASELINE §3） |
| pwsh | `command -v pwsh pwsh-preview powershell` | 1 | 不存在 → static 自测（D3） |
| worktree | `git worktree add ../exp-rs-pi-sdk-1-11-and-probe-readiness-202612 -b zcode/pi-sdk-1-11-and-probe-readiness-202612 origin/master` | 0 | 建立于 `8de0c23f44` |
| 白名单自检 | `git check-ignore .planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md` | 1（无输出） | 通过（runbook 第 2 步；`-v` 形式显示否定模式命中属预期） |
| 凭据存在性 | bash 逐变量 `[ -n "${!v+x}" ]`（只判存在，不打印值） | 0 | 9 个变量全部 UNSET（`SICNU_PI_P4_ACCEPTANCE/_LANGUAGE/_REAL/_EVIDENCE/_API_KEY/_BASE_URL/_MODEL`、`SICNU_TEST_PI_PRODUCT_PREFIX`、`SICNU_TEST_PYTHON_ENV_ROOT`）→ P4 真实采样照旧 not-executed |
| stage 目录 | `ls -d build-managed ~/projects/rs-studio/pi18-stages build-logs/pi17-stages`（worktree 与主仓库均查） | 2 | 均不存在 → Phase 1 全新备齐；主仓库 `.build/linux-dev` 属 master checkout，不用于本分支 |

### git status --porcelain（Phase 0 首次 commit 前）

```text
（首次 commit 后由下文各阶段小节如实粘贴）
```

## Phase 1 — 工作包 A（WP A）

（待填）

## Phase 2 — 工作包 B（WP B）

（待填）

## Phase 3 — 工作包 C（WP C）

（待填）

## Phase 4 — 工作包 D（WP D）

（待填）

## Phase 5 — 工作包 E（WP E）

（待填）

## 验收矩阵逐行

（Phase 5 填；结论 ∈ {passed, partial, not-executed} + 证据级别）

## OUT_OF_SCOPE

（待填）

## 脱敏断言

（待填）

## Completion gate 检查

（待填）
