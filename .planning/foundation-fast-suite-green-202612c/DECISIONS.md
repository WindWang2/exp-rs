# DECISIONS — foundation-fast-suite-green-202612c

格式：D-xxx | 日期 | 决策 | 备选项 | 取舍理由。

| # | 决策 | 备选 | 理由 |
| --- | --- | --- | --- |
| D-001 | 构建预设用 `cmake --preset linux-dev`（CMakePresets.json 实名） | GOAL 文字里的名义名 `build-dev` | presets 清单中不存在 `build-dev`；`linux-dev` 是 AGENTS.md §2 与 preset 文件一致的 development preset。GOAL 的 "Build entry" 意图（用 CMakePresets 的 development preset）不受影响 |
| D-002 | worktree 建在 `/home/kevin/projects/rs-studio/exp-rs-foundation-fast-suite-green-202612c`（`../` 相对主 worktree） | 仓库外路径 | AGENTS.md §1.2 与 GOAL runbook 第 1 步一致；ccache 跨 worktree 共享 |
| D-003 | 基线预期清单以前序终跑 `summary.json` 的 54 条为初始假设，以**本机基线复跑结果为权威** | 只抄 #2875 四表 | GOAL autonomy default 1（不一致处以本机为准并记录差异） |
| D-004 | 表 2 的数据派生条目（recipes / docs/generated / docs/labs / data/help / data/contracts / algorithm_meta / benchmarks / CLI docs）→ `deferred-owned-by-04`，本 track 不再生成 | 自己再生成 | GOAL write scope 明令 `data/**`、`docs/generated/**`、`docs/labs/**` 只读，派生数据一律由 04 再生成 |
| D-005 | `test_dataset_core` 7 条（#2865 评论 4）预判已被 #2871 修复（不在前序终跑 54 条清单） | 当作仍红 | 以本机定向复现为准；若红则按 #2865 归因修复 |
| D-006 | 账本落在 `.planning/foundation-fast-suite-green-202612c/.goal-loop-ledger.md`（随白名单入库）+ EVIDENCE.md 轮次表 | 主 worktree 根（会污染只读 master） | goal-loop 技能要求账本存在；write scope 只允许本 planning 目录 |

（后续 D-0xx 按轮次追加）
