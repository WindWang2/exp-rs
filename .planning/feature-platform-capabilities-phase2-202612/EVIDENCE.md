# EVIDENCE — feature-platform-capabilities-phase2-202612

每条能力主张 ↔ 本地命令 + 退出码;未执行的主张显式标 not-executed。CI 一律不引用。

## Phase 0(2026-12-09)

| 步骤 | 命令 | 结果 |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0;origin/master 不变 = `2ce21996d416994d94479ea8ad93ab0e94719a1a`;`git log --oneline 2ce21996..origin/master` 空 |
| gh 登录态 | `gh auth status` | exit 0,账号 WindWang2(Linux,无 APPDATA 步骤必要) |
| PR 清单 | `gh pr list --state open --limit 50 --json number,title,headRefName` | #2262/#2263/#2264/#2265(#2265 为基线后新增,已比对,见 DECISIONS D-003) |
| PR 文件 | `gh pr view {2262,2263,2264,2265} --json files` | 全量文件清单已取;重叠分析见 BASELINE §3/§6.1(子代理 #1 复核) |
| worktree | `git worktree add ../exp-rs-feature-platform-capabilities-phase2-202612 -b zcode/feature-platform-capabilities-phase2-202612 origin/master` | exit 0 |
| .gitignore 白名单 | 追加三行 + `git check-ignore -v .planning/.../GOAL.md` | `-v` 输出 = 命中白名单否定规则 `!.planning/feature-platform-capabilities-phase2-202612/*.md`;裸 `git check-ignore <path>` exit 1(未被忽略)→ runbook 断言通过 |
| gate #10 预检 | `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/.../GOAL.md \| grep -vc "grep -E"` | `0` |
| configure(1) | `cmake --preset dev-default` | **exit 1** — `sicnu_processing requires OpenCV`(系统无 OpenCV CMake 包;另记:qgis_app_classify/obia 因 OpenCV ml 缺失被跳过,与本 track 无关) |
| configure(2) | `cmake --preset dev-default -DOpenCV_DIR=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5` | **exit 0**(40.5 s;Build files written to build-dev)。此 OpenCV_DIR 为本机 configure 必要参数,后续 configure 沿用 |
| 子代理 #1 | Phase 0 基线审计(read-only Explore) | 完成(216.5k tokens):justified 映射 R2-4→A、R2-3→D、R3-6→E(不采纳);PR 重叠:A/B/C 零重叠、D=#2265 高风险(未合入)、E=#2262 中低;无 PR 覆盖 Mission ≥50%。报告归档 BASELINE §6.1 |

资源硬约束记录:Linux 主机,16 核 / 64 GB;`ps`/`uptime` 可测 → 触发条件可执行,构建期 -j2、RSS>70%(≈45 GB)或 load>24 时降 -j1,60 s 间隔采样。

## Phase 1 — WP A

(进行中,完成后补:命令、退出码、测试输出、`git status --porcelain` 全文)

## OUT_OF_SCOPE 节

- `review/swarm-full-2026-11-10/FINAL_REPORT.md` 不存在(一期 D-001 同款);其政策结论按 GOAL 证据表执行,不另立补偿(上游 STAC parser 缺陷不在 UI 层处理)。
- PR #2265 引入的 `src/geospatial/remote/process_network_policy.{h,cpp}` 进程级私网策略:本 track 只读语义(徽标行为受其影响),不修改;若其未合入,批量校验在 master 语义下行为不变。
- R3-6(OneShotJsonServer accept 超时):considered-not-taken(DECISIONS D-010)。
- 一期 D-002 约束沿用:WP E 不改既有 recipe sidecar 文件,只新增投影代码。
