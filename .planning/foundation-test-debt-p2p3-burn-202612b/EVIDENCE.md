# EVIDENCE — foundation-test-debt-p2p3-burn-202612b

每条能力声明 → 本地命令 + 退出码。未执行的能力显式标记 not-executed。

## Phase 0 证据

| 时间 | 命令 | 退出码 | 结果 |
|---|---|---|---|
| 2026-12-26 02:38 | `git fetch origin --prune` | 0 | origin/master = `33dbcba45762ec9bece2c8a965f6bf9fa2946757` |
| 2026-12-26 | `git log --oneline 33dbcba45..origin/master` | 0 | 空（基线无漂移） |
| 2026-12-26 | `gh auth status` | 0 | 登录 WindWang2（Linux 宿主，无 APPDATA 问题） |
| 2026-12-26 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 0 | `[]`（0 条开放 PR，无让位对象；覆盖 Mission≥50% 的 PR 不存在） |
| 2026-12-26 | `gh issue view 2859` | 0 | gist URL 确认 |
| 2026-12-26 | python urllib GET gists/3ff53507…（UTF-8 解码落盘） | 0 | `review-2026-12-23-p2p3-TE.md` 46531 字节 |
| 2026-12-26 | `python3 scripts/dev/import_review_list.py` | 0 | `191 条（P2 122 / P3 69）` |
| 2026-12-26 | `python3 scripts/dev/import_review_list.py --check` | 0 | 同上 |
| 2026-12-26 | `git worktree add ../exp-rs-foundation-test-debt-p2p3-burn-202612b -b zcode/foundation-test-debt-p2p3-burn-202612b origin/master` | 0 | HEAD 33dbcba457 |
| 2026-12-26 | `git check-ignore -q .planning/…/GOAL.md` | 1 | 未被忽略（白名单生效；verbose 否定模式行为见 DECISIONS D-005） |
| 2026-12-26 | `cmake --preset linux-dev`（worktree 内，后台） | 见下 | configure 日志 /tmp/te_configure.log |

### 文档阅读记录（Phase 0 步骤 5）

- `review/PROMPT_DEFECTS.md` Part II（事实标准约定 L1–L3）— 已读
- `docs/agents/goal-template.md`（含「存在性断言」节）— 已读
- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` — **not found**（`find` 全树无命中；DECISIONS D-002）
- `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「sleep 对照表」— 已读：negative-oracle 48 处 + deadline-loop 5 处 = 53 处保留（#1751）

### 资源监控

- 触发器可测性：Linux 宿主，`uptime`/`free`/`ps` 可用（DECISIONS D-006），构建期间 60s 日志。

### 配置（Build entry）

- `cmake --preset linux-dev` → 退出码 **0**（`Generating done (36.1s)`，CONFIGURE_EXIT=0 记录于 /tmp/te_configure3.log:9753）
- 第 1 次尝试：configure 挂起于 Catch2 FetchContent git clone（宿主 git 协议出站阻断）→ 终止（DECISIONS D-008）
- 第 2 次尝试：`FETCHCONTENT_SOURCE_DIR_CATCH2` 误用环境变量传法，仍去 clone → 终止；该变量须为 CMake 缓存参数（勘误已记 D-008）
- 第 3 次尝试：`cmake --preset linux-dev -DFETCHCONTENT_SOURCE_DIR_CATCH2=/home/kevin/projects/rs-studio/main/.build/linux-dev/_deps/catch2-src` → 退出码 0
- 附带影响：track 04（exp-rs-foundation-derived-data-resync-202612）的 configure 与本 track 卡在同一 clone；第 1 次 pkill 按内容模式（catch2-populate-gitclone）连带终止了它的进程树（幂等可重跑；其后的重启非本 track 所为，第二次本 track 仅精确 kill 自身 PID）

### 构建日志

- 资源监控：`/tmp/te_resmon.sh` → `/tmp/te_build_monitor.log`（60s 周期 load1/rss%，MON_PID 3843748）
- 批次：`/tmp/te_batch_{aa,ab,ac,ad}`（每批 44 个目标；来自 `/tmp/te_targets.txt`，176 个 = 177 文件 − 1 个未注册 smoke 脚本）
- 批次 aa：`cmake --build --preset linux-dev --target <44 targets>` → 进行中（/tmp/te_build_aa.log）

## 构建日志

（configure/build 输出摘要、资源日志位置、批次运行记录在此追加）

## 轮次表（内循环）

| 轮次 | 包 | 条目 | 处置 | 验证 | 状态 |
|---|---|---|---|---|---|
| （待填） | | | | | |

## OUT_OF_SCOPE

（范围外发现在此登记；P0 级另在 PR_BODY.md 顶部标注）

## 复跑台账（Phase 5）

（逐文件命令与结果）
