# EVIDENCE — docs-adr-ledger-truth-202612

政策：每条能力断言对应一条本地命令 + 退出码（或显式标 not-executed）。全程未执行 `gh run`、`gh pr checks`、未读取 `statusCheckRollup` 或任何 workflow/检查状态。

## Phase 0 — 基线（2026-12-27）

| 断言 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| origin/master SHA | `git fetch origin --prune && git rev-parse origin/master` | `12906c22f369301dbab64ea2630017aac7568027`，exit 0（与 GOAL 基线一致；`git log --oneline 12906c22f..origin/master` 空输出） |
| gh 登录态 | `gh auth status` | exit 0，账号 WindWang2 |
| 开放 PR | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[#3003 hotfix, #3002 arch-debt-layer2]`；文件清单经 `gh pr view {3002,3003} --json files` 复核（见 BASELINE §1） |
| 开放 PR 复核（Phase 7 前，2026-12-28） | `gh pr list --state open --limit 50` + 逐 PR `--json files` | 7 条（#3002–#3008）；#3002 仍开放；#3004–#3008 与写范围零重叠、无新增 ADR（BASELINE §1 附录） |
| 合入时间（撞号两 PR） | `gh pr list --state merged --search "merged:>=2026-12-25" --json number,mergedAt` + `gh pr view 2742/2744 --json files,mergedAt` + `git log --diff-filter=A origin/master -- docs/adr/0213-*` | #2744 = 2026-12-21T15:07:19Z，#2872 = 2026-12-25T09:45:59Z；run-history ADR 的进入 PR 为 **#2742**（mergedAt 与 #2744 **同秒**，批量合入）；文件 add 提交 `281507457a`（session，12-21T00:11+0800）与 `63a620152e`（run-history，12-21T04:36+0800）**非祖先关系** → 合入先后不可判定 → **Phase 6 审查 F-1 据此修正 D-02 为 Autonomy default 2 字母序裁决（落点不变）**；GOAL 基线"#2872 早 7 分钟"陈述与全部证据矛盾，如实废弃；**first-parent 合并提交序**（`git log --first-parent`）：`453e7bd9ec` #2742 23:02:05+0800 早于 `61b0c992dc` #2744 23:06:02+0800 → run-history ADR 先入台账，Autonomy default 1 在正确事实下直接支撑落点（字母序 r < s 为同落点回退，审查 R-07） |
| ADR 目录规模 / 重复 / 缺口 | `ls docs/adr \| grep -E '^[0-9]' \| wc -l`；`… \| cut -d- -f1 \| sort \| uniq -d`；缺口 seq 比对 | 201 / `0213` / 0215、0216（另有历史缺口 0011、0013–0023、0168–0170、0173） |
| 索引缺口 | 目录文件集 vs README 集合 `comm` | index_missing = 6（0212、0213×2、0214、0217、0218）；broken markdown 链接 = 0 |
| 引用全集 | `git grep -n -F '0213-run-history-record'`；`git grep -n -F '0213-session-resilience'` | 见 BASELINE §3（track 外：master-residuals.md、session-resilience.md、CHANGELOG.md） |
| 测试断言 ADR 文件名 | `grep -rn '0213' tests/ scripts/` | tests/ 5 命中（CMakeLists.txt:904、test_agent_ocr_p1_mcp_persist.cpp:1、test_processing_ocr_p1_surface.cpp:1/:137、test_recent_projects.cpp:202——均裸编号注释/TEST_CASE 名）、scripts/ 0 命中；**无文件名常量** → Autonomy default 2 测试分支不触发（审查 R-03 修正计数表述） |
| benchmark / journal / 模块注册表 ADR 覆盖 | `git grep -l -i -e labelSet -e 词表 -- docs/adr`、`git grep -l -i -e atomic_fs -e journal -- docs/adr`、`git grep -l -i -e 'modules\.json' -- docs/adr`（原转写 `grep -iE 'a\|b'` 在 `-E` 下 `\|` 为字面竖线——Phase 6 审查 F-3 修正为可复现形式；两断言本身经审查独立复核为真） | 词表 → 空（无覆盖）；journal → 0175/0177/0180/0206/0211（均非 atomic_fs 通用恢复裁决）；modules.json → 仅 0218 顺带提及 |
| staging 发布已被 ADR 记录 | `grep -n -B2 -A6 staging docs/adr/0214-output-publish-and-convert.md` | 0214 §5 明文 → GOAL 0220 条件不成立 |

## Phase 1 — 工作包 A（检查脚本）

| 断言 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| 语法自检 | `python3 -m py_compile scripts/dev/check_adr_ledger.py` | OK，exit 0 |
| 基线三检（任意 cwd，/tmp 下运行） | `python3 …/scripts/dev/check_adr_ledger.py` | `duplicates=1 index_missing=6 broken_links=0` + 明细（duplicate 0213 两文件；6 条 not-in-Complete-index），exit 1 —— 与 Phase 0 手工 comm 比对完全一致 |
| `--json` 模式 | `python3 scripts/dev/check_adr_ledger.py --json` | 摘要行 + JSON（`numbered_files: 201`，三个明细数组），exit 1 |
| commit | `21bc060fa3`；`git status --porcelain` 当时输出：`?? scripts/dev/check_adr_ledger.py` | rebase origin/master → "分支最新" |

## Phase 2 — 工作包 B（0213 撞号处置）

| 断言 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| 重命名 | `git mv docs/adr/0213-session-resilience.md docs/adr/0219-session-resilience.md` + 头部改 `# ADR 0219` + 加 `Renumbered from 0213` 行 | 完成；`head -7` 见正文 |
| 引用更新 | `docs/development/session-resilience.md`（:5 链接+编号、:37 `ADR 0213 D2`→`0219`）、`docs/ui-architecture.md`（:1050 会话契约句 `ADR 0213`→`0219`）、`CHANGELOG.md`（:261 `ADR 0213 +`→`0219 +`、:286 文件名 token→`0219-session-resilience.md`） | python 替换全部带 assert，exit 0 |
| README 映射 | 映射表尾新增 `\| 0213 \| 0213-run-history-record.md \| 0213-session-resilience.md → 0219-session-resilience.md \|` + 第二批 dedup 说明段（含 check_adr_ledger.py 指针） | 替换带 assert，exit 0 |
| 中间态三检 | `python3 scripts/dev/check_adr_ledger.py` | `duplicates=0 index_missing=6 broken_links=0`（0213 重复已消除；索引缺项待 Phase 3 补齐） |
| commit | 本 WP 提交（哈希见 git log）；`git status --porcelain` 全量输出：` M .gitignore→已在前次提交`无——实际输出见下 | 见下 |

`git status --porcelain`（WP-B 提交前实输出，已全部入该次提交）：

```
 M CHANGELOG.md
 M docs/adr/README.md
 M docs/development/session-resilience.md
 M docs/ui-architecture.md
 R docs/adr/0213-session-resilience.md -> docs/adr/0219-session-resilience.md
 M .planning/docs-adr-ledger-truth-202612/EVIDENCE.md
```

### 范围外记录（OUT_OF_SCOPE，gate 7 路径内零改动）

裸编号 `(ADR 0213)` 注释在 `src/**`/`tests/**` 各 1 处按**语义**应指 session-resilience，但 GOAL 对 src/tests 只允许"文件名引用的替换"、gate 7 要求 `src tests cmake pi` 零 diff → 本 track 不改，留待下一个代码 track 顺带修正（零运行时影响，仅注释指针）：

- `src/app/session/recent_projects.cpp:133` — `(ADR 0213)` → 应为 0219
- `tests/test_recent_projects.cpp:202` — `(ADR 0213 / review F-09)` → 应为 0219

其余全部裸编号 `ADR 0213`（CHANGELOG :25/:164/:186/:366、docs/cli/history.md、conversation-recovery.md、ui-architecture :976/:1022、src 各注释、tests 注释）语义均指 run-history-record，保留 0213 正确无需动。

## Phase 3 — 工作包 C（决策迁入 + 索引）

| 断言 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| 新 ADR 存在 | `test -s docs/adr/0220-benchmark-label-vocabulary.md`；`test -s docs/adr/0221-atomic-journal-graceful-recovery.md` | 均 exit 0（编号按 BASELINE §5：先重编号 0219，再新 ADR 0220/0221） |
| 索引补齐后三检 | `python3 scripts/dev/check_adr_ledger.py` | `duplicates=0 index_missing=0 broken_links=0`，exit 0 |
| 0215/0216 预留说明 | README Complete index 行 `\| 0215 \| — \| 预留未用 (reserved, never issued) \|` 与导语段 | 存在（见 README） |
| master-residuals R6 | python assert 替换"剩余缺口…"→"已处置…"（含 0220/0221/0219 与 check 脚本指针） | exit 0 |
| commit | `65c2028e86`；`git status --porcelain`：` M docs/adr/README.md`、` M docs/development/master-residuals.md`、`?? docs/adr/0220-…`、`?? docs/adr/0221-…`（全部入该提交） | rebase origin/master → "分支最新" |

## Phase 4 — 工作包 D（运行时文档）

| 断言 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| AGENTS.md 注记改写 | python assert 替换 §4 `docs/` 行："deduplicated twice … 0213 collision: session-resilience renumbered to 0219 … reserved-unused gaps (0215, 0216) … top number is 0221 and the next free number is 0222 … `check_adr_ledger.py`" | exit 0 |
| 注记与目录一致性（gate 6 实质） | `ls docs/adr \| grep -E '^[0-9]' \| sort \| tail -3` | `0219-session-resilience.md`、`0220-benchmark-label-vocabulary.md`、`0221-atomic-journal-graceful-recovery.md` → 注记 "top 0221 / next free 0222" 与目录一致 |
| 0218 让位（D-01） | `git diff --name-only origin/master -- docs/adr/0218-single-digest-and-verify-core.md` | 无输出 → 本 track 未触碰 0218（"后续：中间层移除"段由开放 PR #3002 的 WP D 落位） |
| commit | 本 WP 提交（哈希见 git log） | rebase origin/master → 待执行 |

## Phase 5 — 认证（gate 逐条）

| gate | 命令 | 实测结果 | 判定 |
| --- | --- | --- | --- |
| 1 | `python scripts/dev/check_adr_ledger.py --json` | stdout 首行 `duplicates=0 index_missing=0 broken_links=0`，JSON `"numbered_files": 203`，**exit 0** | ✅ |
| 2 | `ls docs/adr \| grep -E '^[0-9]' \| cut -d- -f1 \| sort \| uniq -d` | 无输出（0 重复） | ✅ |
| 3a | `grep -n '0213-session-resilience' docs/adr/README.md` | :39 映射行 `0213-session-resilience.md → 0219-session-resilience.md` | ✅ |
| 3b | `git grep -n -F '0213-session-resilience.md' -- docs src tests cmake scripts pi CLAUDE.md .agents` | **恰 1 命中 = README:39 映射行本身**（gate 3a 要求该行存在，其定义即含旧名——字面 0 与 3a 自相矛盾时的诚实读法：映射锚之外 0 命中；master-residuals 的处置描述已改写为不含旧名 token） | ✅（按上述口径） |
| 4 | `test -s docs/adr/0220-benchmark-label-vocabulary.md`；`grep -c '0220-benchmark-label-vocabulary' docs/adr/README.md` | exit 0；命中 1（≥1）。**编号说明**：GOAL 字面写 `0219-…`，其自注"编号以 Phase 0 复核为准"→ 实取 0220（Autonomy default 3：先重编号 0219 再新 ADR） | ✅ |
| 5 | 索引完整性 | 脚本断言（gate 1 同源）；README:46 导语 + :250/:251 两行 `预留未用 (reserved, never issued)` | ✅ |
| 6 | `grep -o 'As of that track the top number is 0221 and the next free number is 0222' AGENTS.md` + `ls docs/adr \| sort \| tail -3` | 注记行输出 0221/0222；目录末三项 `0219-session-resilience.md`、`0220-benchmark-label-vocabulary.md`、`0221-atomic-journal-graceful-recovery.md` —— 一致。**偏差声明（D-06）**：GOAL 点名 `CLAUDE.md`/`.agents/AGENTS.md`，但两者在 origin/master 上是纯指针 shim（"Edit AGENTS.md, not this file"），注记实际在根 `AGENTS.md`；shim 零改动（`git diff --name-only origin/master -- CLAUDE.md .agents/AGENTS.md` 无输出）——避免把必然过期的数字复制三份（X-DOC-01-F01） | ✅（按实质） |
| 7 | `git diff --name-only origin/master -- .github` | 无输出，exit 0 | ✅（PR_BODY 三张表 Phase 7 落） |
| 7b | `git diff --stat origin/master -- src tests cmake pi` | 无输出（零字节）——Autonomy default 2 的测试文件名常量分支未触发（`grep -rn 0213 tests/ scripts/` 基线 0 命中） | ✅ |
| 8 | REVIEW_LOG 三审查 | 三份审查全部落盘（#1 基线复算 9 项 / #2 对抗 5 项 / #3 Standards 4 项，共 18 项全部 fixed or justified，明细见 REVIEW_LOG 发现登记表）；`grep -cE '\| P0 \||\| P1 \|.*open' .planning/docs-adr-ledger-truth-202612/REVIEW_LOG.md` → **0** | ✅ |
| 9 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/…/GOAL.md \| grep -vc "grep -E"` | 0 | ✅ |
| 存在性断言 1 | goal-template 两条命令（skills 引用扫描） | 无 MISSING 行 | ✅ |
| 存在性断言 2 | goal-template 两条命令（docs/agents、review、.planning 引用扫描） | 无 MISSING 行 | ✅ |

### gate 3b / gate 6 的两处"字面 vs 实质"偏差（如实声明，供审查）

1. **gate 3b**：映射行本身必然含旧文件名（gate 3a 要求它存在）→ 验收口径 = "映射锚之外 0 命中"（实测恰 1 命中且即为映射行，README:39）。
2. **gate 6**：GOAL 基线把根 `AGENTS.md` 误记为 `CLAUDE.md`/`.agents/AGENTS.md`（它们是 shims）。注记改在根 `AGENTS.md`，shim 不动，理由与证据如上（D-06）。

## Completion gate 断言汇总（终版，Phase 7 前）

| # | gate | 终态 |
| --- | --- | --- |
| 1 | 检查脚本 | `python scripts/dev/check_adr_ledger.py --json` → `duplicates=0 index_missing=0 broken_links=0`（`numbered_files: 203`），exit 0 |
| 2 | 编号唯一 | `ls docs/adr \| grep -E '^[0-9]' \| cut -d- -f1 \| sort \| uniq -d` → 无输出 |
| 3 | 撞号处置 | README:39 映射行存在；gate 3b grep 恰 1 命中 = 映射行本体（偏差声明见上） |
| 4 | 新 ADR | `0220-benchmark-label-vocabulary.md` 存在（test -s exit 0）且 README 索引命中 ≥1；编号按 Autonomy default 3 复核为 0220（GOAL 字面 0219 已由其自注让位） |
| 5 | 索引完整 | 脚本断言 + 0215/0216 "预留未用"（README 导语 + 索引行） |
| 6 | 运行时文档一致 | 根 AGENTS.md 注记 top 0221 / next 0222 与 `ls docs/adr` 末三项一致（shim 落点偏差声明 D-06 见上） |
| 7 | PR_BODY 三张表 + 零越界 | PR_BODY 含「新 ADR 清单」「无需 ADR 的决策及理由」「待合入后再记录」；`.github` diff 空；`src tests cmake pi` diff 空 |
| 8 | 三份审查 | REVIEW_LOG 落盘，18 项全 fixed/justified，P0/P1 open grep = 0 |
| 9 | 不可判定词 | GOAL.md grep 计数 = 0 |
| 存在性断言 | goal-template 两条 | 无 MISSING |

三份审查过程事实：审查 #1/#2/#3 均由只读子代理完成并返回；#3 返回时 gate 8 曾 FAIL（REVIEW_LOG 未落盘），属"审查先于落盘"的时序事实，落盘后转 PASS——时序如实记录于此。

## Phase 7 — push / PR（runbook 第 5–7 步）

| 断言 | 命令 | 结果 / 退出码 |
| --- | --- | --- |
| 最终存在性断言 1（skills 引用） | goal-template 命令原样复跑 | 无 MISSING，exit 0 |
| 最终存在性断言 2（docs/agents、review、.planning 引用） | 同上 | 无 MISSING，exit 0 |
| 最终三检 | `python3 scripts/dev/check_adr_ledger.py --json` | `duplicates=0 index_missing=0 broken_links=0`（`numbered_files: 203`），exit 0 |
| gate 8 终版 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | 0（18 项发现全 fixed/justified） |
| 分支状态 | `git log --oneline origin/master..HEAD \| wc -l` | 8 个提交；`git rebase origin/master` → "分支最新" |
| 提交清单（8 个） | `git log --oneline origin/master..HEAD` | `f71d2d6c18`（规划+白名单）→ `21bc060fa3`（脚本）→ `b2bf323840`（撞号处置）→ `65c2028e86`（决策迁入+索引）→ `f33f3e4ec9`（AGENTS 注记）→ `216220bb64`（Phase 5 认证证据）→ `6346f3247b`（审查修复 #2/#3）→ `2c7b19de0d`（审查 #1 落盘+终版认证） |
| `git status --porcelain`（Phase 6 收尾提交 2c7b19de0d 前） | 完整输出：` M BASELINE.md`、` M DECISIONS.md`、` M EVIDENCE.md`、` M PR_BODY.md`、` M REVIEW_LOG.md`、` M docs/adr/0219-session-resilience.md`、` M docs/adr/README.md`（均 .planning 本 track 目录 + 2 个公开文档，全部入该提交） | 干净 |

## OUT_OF_SCOPE

- 无编译类范围外项（本 track 无编译单元改动）。
- 本地 main 检出落后 origin/master（`8de0c23f44` < `12906c22f`）——仅记录。

## 预算行

（如某阶段超 1.5× 分配，按 GOAL 格式在此追加）
