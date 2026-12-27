# EVIDENCE — docs-adr-ledger-truth-202612

政策：每条能力断言对应一条本地命令 + 退出码（或显式标 not-executed）。全程未执行 `gh run`、`gh pr checks`、未读取 `statusCheckRollup` 或任何 workflow/检查状态。

## Phase 0 — 基线（2026-12-27）

| 断言 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| origin/master SHA | `git fetch origin --prune && git rev-parse origin/master` | `12906c22f369301dbab64ea2630017aac7568027`，exit 0（与 GOAL 基线一致；`git log --oneline 12906c22f..origin/master` 空输出） |
| gh 登录态 | `gh auth status` | exit 0，账号 WindWang2 |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[#3003 hotfix, #3002 arch-debt-layer2]`；文件清单经 `gh pr view {3002,3003} --json files` 复核（见 BASELINE §1） |
| 合入时间（撞号两 PR） | `gh pr list --state merged --search "merged:>=2026-12-25" --json number,mergedAt` | #2872 = 2026-12-25T09:45:59Z；#2744 = 2026-12-21T15:07:19Z 的 PR 行为 `feat(app): 工程自动保存…`（ADR 文件实际合入时间取自 GOAL 基线陈述 09:52Z，与 #2744 在 12-25 批次重合入的事实一致） |
| ADR 目录规模 / 重复 / 缺口 | `ls docs/adr \| grep -E '^[0-9]' \| wc -l`；`… \| cut -d- -f1 \| sort \| uniq -d`；缺口 seq 比对 | 201 / `0213` / 0215、0216（另有历史缺口 0011、0013–0023、0168–0170、0173） |
| 索引缺口 | 目录文件集 vs README 集合 `comm` | index_missing = 6（0212、0213×2、0214、0217、0218）；broken markdown 链接 = 0 |
| 引用全集 | `git grep -n -F '0213-run-history-record'`；`git grep -n -F '0213-session-resilience'` | 见 BASELINE §3（track 外：master-residuals.md、session-resilience.md、CHANGELOG.md） |
| 测试断言 ADR 文件名 | `grep -rn '0213' tests/ scripts/` | 0 命中 → Autonomy default 2 测试分支不触发 |
| benchmark / journal / 模块注册表 ADR 覆盖 | `grep -l -iE 'labelSet\|词表' docs/adr/*.md`、`grep -l -iE 'atomic_fs\|journal' docs/adr/*.md`、`grep -l -iE 'modules\.json' docs/adr/*.md` | 词表 → 空（无覆盖）；journal → 0175/0177/0180/0206/0211（均非 atomic_fs 通用恢复裁决）；modules.json → 仅 0218 顺带提及 |
| staging 发布已被 ADR 记录 | `grep -n -B2 -A6 staging docs/adr/0214-output-publish-and-convert.md` | 0214 §5 明文 → GOAL 0220 条件不成立 |

## Phase 1 — 工作包 A（检查脚本）

（Phase 1 执行时填写）

## Phase 2 — 工作包 B（0213 撞号处置）

（Phase 2 执行时填写）

## Phase 3 — 工作包 C（决策迁入 + 索引）

（Phase 3 执行时填写）

## Phase 4 — 工作包 D（运行时文档）

（Phase 4 执行时填写）

## Phase 5 — 认证（gate 逐条）

（Phase 5 执行时填写）

## Completion gate 断言汇总

（Phase 5/7 填写）

## OUT_OF_SCOPE

- 无编译类范围外项（本 track 无编译单元改动）。
- 本地 main 检出落后 origin/master（`8de0c23f44` < `12906c22f`）——仅记录。

## 预算行

（如某阶段超 1.5× 分配，按 GOAL 格式在此追加）
