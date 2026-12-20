# EVIDENCE — feature-run-history-center-202612

Local evidence only. Never cites online CI. Every claim = command + exit code（或显式标 not-executed）。

## Environment

- Host: Linux 6.18.67-1-cachyos-lts x64 · 16 cores（`uptime` load 基线 1.5× 判据）· zsh
- Worktree: `/home/kevin/projects/rs-studio/exp-rs-feature-run-history-center-202612`（branch `zcode/feature-run-history-center-202612` off `origin/master@07758c42c`）
- Build preset: `linux-dev` → `.build/linux-dev`（Ninja；`CMAKE_BUILD_PARALLEL_LEVEL=2`）

## Phase 0 — baseline audit

### origin 状态

```
git fetch origin --prune        # exit 0（无输出 = 无变更拉取）
git rev-parse origin/master     # → 07758c42c74ca69b086eec7239b284142fd71fe4
git log --oneline 07758c42c..origin/master   # → 空（基线 SHA 即当前 origin/master，无新提交）
```

### gh 登录态与开放 PR

```
gh auth status                  # exit 0 · logged in (WindWang2, keyring)
gh pr list --state open --limit 50 --json number,title,headRefName,files
                                # → []（exit 0）· 无开放 PR → 无文件重叠需剔除
```

### 引用材料存在性核验

- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` → 不存在（本地 + `git ls-tree origin/master review/` 均无 swarm 目录）→ **UNDETERMINED**（处置见 DECISIONS D-01）
- `review/swarm-full-2026-11-10/FINAL_REPORT.md` → 不存在 → **UNDETERMINED**；其被引要求（毫秒精度时间戳往返、治理 DB 竞争安全）已内联进实现与 Phase 6 审查清单
- `docs/ui-architecture.md` / `src/app/design_tokens.h` / `docs/agents/goal-template.md` / `docs/adr/0211-…md` → 存在，已读
- `.planning/outputs-management-phase2-202612/PR_BODY.md` → 存在，已读（`sicnu.output-index/1`、`queryByExecution`、`OutputCommitter::outputCommitted`）

### .gitignore 白名单验证

```
git check-ignore -v .planning/feature-run-history-center-202612/GOAL.md
# → .gitignore:963:!.planning/feature-run-history-center-202612/*.md  GOAL.md（最后匹配 = ! 白名单规则）
git check-ignore .planning/feature-run-history-center-202612/GOAL.md
# → 无输出，exit 1（未忽略 —— runbook 第 2 步判据）
git add -n .planning/feature-run-history-center-202612/GOAL.md
# → add '.planning/…/GOAL.md'，exit 0（可添加）
```

注：`-v` 形式对命中白名单的路径会打印该 `!` 规则且 exit 0，这是 `-v` 打印最后匹配规则的行为；"未忽略"判据以 plain 形式 exit 1 为准。

### Build 资源探针（host 可测性）

- RSS/负载：Linux 宿主 `ps`/`uptime` 可测 → 构建期按 60 s 间隔记录（monitor 脚本 `/tmp/sicnu-build-monitor.sh`，RSS 70% 阈值 = MemTotal×0.7，load 阈值 = 1.5×nproc）；越界时降 `-j1`
- Configure：`cmake --preset linux-dev`（worktree 内）→ **exit 0**，build files written to `.build/linux-dev`（Generating done 46.2 s；仅一条既有 SQLite::SQLite3 deprecated author warning，与本 track 无关）

### 既有设施盘点（影响设计）

- 既有 `src/app/workbench/processing_history_model.{h,cpp}` + `processing_history_panel.{h,cpp}`（Workbench 7.0 §17）：**内存投影**、cap 5000、无持久化、重启即失。与本 track 的持久化 `RunRecord`/`RunHistoryDock` 互补，不冲突（D-04）。旧面板不在本 track 写范围。

## Phase 1–8 证据随各 Phase 追加。
