# EVIDENCE — feature-notification-center-and-support-bundle

约定：每条能力声明对应"本地命令 + 退出码"；未执行的明确标 `not-executed`。无 CI 证据。

## Phase 0 — 基线审计（2026-12-16）

| 步骤 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| fetch + 基线 | `git fetch origin --prune && git rev-parse origin/master` | `9af771a92533e711a5f28e1cb9066afe0f567cdd`；exit 0 |
| 新提交 | `git log --oneline 239ce0303..origin/master` | 60 commits（science/state/workflow/preflight fix 族）；`git diff --stat 239ce0303..origin/master -- <写范围>` → 空（不触碰本 track 写范围） |
| gh 登录态 | `gh auth status` | logged in `WindWang2`；exit 0（Linux，无需 APPDATA 步骤） |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,files` | 第 1 次 GraphQL TLS timeout；第 2 次重试 → `[]`（0 个开放 PR）；exit 0 |
| review 轨迹 | `ls review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` | 不存在 → UNDETERMINED（review/ 仅 findings/operators.md、findings/pi.md；无 UI 状态栏/线程发现可用） |
| ADR 0211 | `docs/adr/0211-…` + `docs/headless/README.md` 退出码表 | 已读；0-7 表粘入 BASELINE.md |
| 必读文档 | `docs/ui-architecture.md`、`src/app/design_tokens.h`、`docs/agents/goal-template.md`、一期/二期 PR_BODY、`conversation_metrics.h`、`env_doctor.h`、`workspace_service.h` | 已读/盘点中（子代理 #1） |
| worktree | `git worktree add ../exp-rs-feature-notification-center-and-support-bundle -b zcode/… origin/master` | exit 0；HEAD = 9af771a925 |
| gitignore 白名单 | 追加三行模式 + `git check-ignore -v .planning/…/GOAL.md` | `-v` 显示否定模式；plain `git check-ignore` → 无输出 exit 1（未忽略）✓ |
| configure | `cmake --preset linux-dev`（worktree 内，`CMAKE_BUILD_PARALLEL_LEVEL=2`） | 见下方 Configure 小节（后台运行中） |

## Configure 记录（EVIDENCE 硬约束：记录一次）

- 预设：`linux-dev`（GOAL 写 `build-dev` 不存在 → D-001）
- 命令：`cmake --preset linux-dev` · 退出码：**0**（`Generating done (41.8s)`；build 目录 `.build/linux-dev`）
- 资源约束：`CMAKE_BUILD_PARALLEL_LEVEL=2` 已设；构建期 60 s load/RSS 采样
- 基线构建（预热 ccache + 工具链验证）：`cmake --build --preset linux-dev -j2` 后台运行中

## 资源采样（构建期，60 s 间隔）

_待构建启动。_

## OUT_OF_SCOPE（范围外发现）

（待填）
