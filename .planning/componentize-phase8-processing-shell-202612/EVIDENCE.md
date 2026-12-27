# EVIDENCE — componentize-phase8-processing-shell-202612

规则：每条能力声明 = 本地命令 + 退出码，或显式标 `not-executed`。不读取任何 CI 运行结果。

## P0 基线审计

- `git fetch origin --prune` → exit 0；`git rev-parse origin/master` → `12906c22f369301dbab64ea2630017aac7568027`；`git log --oneline 12906c22f..origin/master` → 空（0 新提交）。
- `gh auth status` → Logged in (WindWang2)，exit 0。
- `gh pr list --state open --limit 50 --json …` → #3003、#3002（GOAL 基线"open PRs 0"已过期）；文件级比对见 BASELINE.md §1 / DECISIONS D-01。仅读取标题/正文/文件清单，未读取任何 workflow/检查状态。
- 工作树：`git worktree add ../exp-rs-componentize-phase8-processing-shell-202612 -b zcode/componentize-phase8-processing-shell-202612 origin/master` → exit 0（18,191 文件检出，HEAD=12906c22f3）。
- 子域取证命令与结果 → BASELINE.md §5（providers→algorithms 96 处包含、algorithms→providers 0 处、sar/temporal/registration 被引用数 0/0/0）。
- `git check-ignore -v .planning/componentize-phase8-processing-shell-202612/GOAL.md` → exit 1（无输出，白名单生效）。
- 宿主事实：16 核 / 62GB；ccache 预热（总命中率 64.15%）；`ninja` 在宿主 shell 被别名 `-j16`（违禁）→ 本 track 一切构建经 `cmake --build`（其内部不经 shell 别名）。

## P0 CONFIGURE（full）

- 命令：`cd <worktree> && cmake --preset linux-dev`
- **exit 0**；`Generating done (53.3s)`；warning 计数 2（既有：`src/cli/CMakeLists.txt:140 target_link_libraries` author warning ×2）；`sicnu-module-graph.json` 已生成；`SicnuModules`/`SicnuDomains`/`SicnuFeatureFlags` STATUS 行被 Ninja 进度行覆盖未单独捕获（以产物存在为准）。

## P0-BUILD（full 基线完整构建，进行中 → 完成后回填）

- 命令：`flock /tmp/exp-rs-phase8-build.lock cmake --build --preset linux-dev`（Ninja，preset 钉 -j2）
- 状态：后台运行中；资源采样 → `build_resources_baseline.log`（60s 间隔）。
- 结果（待回填）：exit code / 步骤数 / 耗时。

## OUT_OF_SCOPE（范围外发现）

| 级别 | 发现 | 证据 | 处置 |
|---|---|---|---|
| P1 | `python3 scripts/dev/modules.py check` 在基线 master 即红：exit 1，108 个 "library target '…' is not in any module"（全部为 Phase 6/7 的 rs_* OBJECT 子目标与 sicni_agent_* 拆分目标未登记 `cmake/modules.json`） | `/tmp/modules_check_baseline.txt` 快照 110 行；BASELINE.md §8 | 不修（超 GOAL 两字段授权）；本 track 保持 delta=0；PR_BODY 顶部标注 |
| P2 | open PR #3003 标题称 master 存在 qgis_gui moc 多重定义与插件宿主不完整类型（红热修未合入） | `gh pr view 3003` 文件清单；本机基线构建为最终裁决（§P0-BUILD） | 若基线构建在本机复现同一红 → 按 runbook 步骤 9 处理；否则记录为"未复现" |
| P2 | 宿主 shell `ninja` 别名 `-j16`（违反 -j2 硬约束的环境陷阱） | `alias ninja` 输出 | 已规避（DECISIONS D-09） |

## 预算日志（phase 超出 1.5× 分配时追加）

（暂无）
