# GOAL — 04 · 文档真相：ADR 0213 撞号处置 · 散落在 track 记录里的决策迁入 ADR · 索引与运行时文档同步

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/docs-adr-ledger-truth-202612` (worktree `../exp-rs-docs-adr-ledger-truth-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 为文档类：不改任何源码，验证以链接存在性、编号唯一性与索引一致性为准。
> **Write scope:** `docs/adr/0213-session-resilience.md`（重命名为下一个空号，头部加一行 `renumbered from 0213`）、`docs/adr/README.md`（旧→新映射、完整索引补齐到当前最高号、删除已失效的占位段落）、`docs/adr/0219-benchmark-label-vocabulary.md`（新：benchmark 词表语义的裁决记录）、`docs/adr/0220-staged-output-publication.md`（新：仅当 Phase 0 的盘点确认"输出先写 staging 再原子发布"这一约定尚未被任何 ADR 记录时才写）、`docs/development/master-residuals.md` 与 `docs/development/session-resilience.md`（仅更新被重命名 ADR 的引用）、`docs/adr/0218-single-digest-and-verify-core.md`（仅追加一段"后续：中间层移除"——若 01 已合入则引用其 PR 号）、`CLAUDE.md` 与 `.agents/AGENTS.md`（仅 ADR 范围注记一句：当前最高号、下一个可用号、"以 `ls docs/adr` 为准"）；其它 `docs/**` 与 `src/**`、`tests/**`、`cmake/**` 中引用被重命名 ADR 文件名的地方（仅文件名引用的替换；Phase 0 用 `git grep` 取全集）；`.planning/docs-adr-ledger-truth-202612/`
> **Read-only:** `.github/workflows/**`；`pi/**`、`vendor/**`；`.planning/<其它 track>/**`（历史记录不改写——其中的决策只被**引用**进 ADR，原文保留）；`src/**`（除文件名引用的替换外）；`cmake/modules.json`、`cmake/SicnuDomains.cmake`（→ 02）
> **Baseline captured:** 2026-12-27 · `origin/master` = `12906c22f`（2026-12-27）· open PRs 0 · `docs/adr/` 共 201 份编号文件，最高 0218，0213 被两份文件占用

## Mission

ADR 是这个仓库记录"为什么这样做"的唯一正式位置（`docs/adr/`，格式见 `.agents/skills/domain-modeling/ADR-FORMAT.md`：顺序编号，一段话即可）。近几波的高速并行留下三类账：

- **一处撞号**：`0213-run-history-record.md` 与 `0213-session-resilience.md` 并存——第五波的两条 track 同时预留了同一个号。运行时文档（`CLAUDE.md`）仍写着"每个编号唯一"，`docs/adr/README.md` 的映射表未收录这一处。#2991 的 PR 正文把它列为遗留："ADR 0213 撞号…README 映射未收录"。处理它的成本现在很低：两份文件在 `.planning` 之外合计只有 3 处引用（`docs/development/master-residuals.md`、`docs/development/session-resilience.md`）。
- **已裁决但未落地的决策**：benchmark 词表语义（词表以 truth 侧为权威，prediction 侧的未知标签跳过并计数）已在 #2883 中裁决并实现，但裁决只存在于 `.planning/foundation-fast-suite-green-202612c/DECISIONS.md` 的 D-010 / D-030——`.planning` 目录是各 track 的工作记录，不是长期有效的决策台账。#2991 原话："裁决目前只在 … `DECISIONS.md` D-010 / D-030，`docs/adr/` 无条目。"
- **索引与注记过期**：`docs/adr/README.md` 的完整索引停留在更早的编号；0215、0216 是前两波预留却从未使用的空号；`CLAUDE.md` 与 `.agents/AGENTS.md` 的 ADR 范围注记需要与 `ls docs/adr` 一致。

做完之后：0213 的撞号消除（一份文件重编号，映射入 README，引用全部更新）；benchmark 词表裁决成为一份 ADR；Phase 0 盘点出的其它"已实现但无 ADR"的架构决策（若确有）各补一份简短 ADR 或在索引中注明"无需 ADR"的理由；`docs/adr/README.md` 的完整索引覆盖全部编号文件且无断链；`CLAUDE.md` 与 `.agents/AGENTS.md` 的注记与实际一致；并留下一个本地检查脚本，使"编号唯一、索引完整、引用可达"可以在提 PR 前被一条命令验证。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 12906c22f..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；若 01（架构债务第二层）或 02（Phase 8）正开放且各自可能新增 ADR，本 track 为它们预留号段并避开；重叠文件让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`.agents/skills/domain-modeling/{SKILL.md,ADR-FORMAT.md,CONTEXT-FORMAT.md}`；`docs/agents/domain.md`；`.agents/skills/writing-for-agents/SKILL.md`；`docs/adr/README.md` 全文；`.planning/foundation-fast-suite-green-202612c/DECISIONS.md` 的 D-010 与 D-030、同目录 `PR_BODY.md` 的「语义裁决」一节；`.planning/master-residual-deep-water-202612/PR_BODY.md` 的「遗留」；`.planning/arch-debt-layer1-digest-verify-include-202612/PR_BODY.md` 与 `gh pr view 2993`（Phase 0 的依赖倒置钩子、`platform/radiometric_vocabulary.h` 的抽取等决策——判断是否已有 ADR 覆盖）；`review/PROMPT_DEFECTS.md` Part II；`docs/agents/goal-template.md`。
5. ADR 现状盘点写入 BASELINE.md：编号文件全集与最高号；重复编号（当前仅 0213）；空号（当前 0215、0216）；README「Complete index」覆盖到的编号范围与缺失的文件清单（用脚本比对：目录里的每个编号文件是否都在索引里出现，索引里的每个链接是否都指向存在的文件）。
6. 引用盘点写入 BASELINE.md：`git grep -n -F '0213-run-history-record'` 与 `git grep -n -F '0213-session-resilience'` 在全仓（含 `.planning`）的命中——`.planning` 之外的命中需要在本 track 中更新，`.planning` 内的命中保留原文并在 README 映射中承担解引用。
7. **无 ADR 的已实现决策盘点**写入 BASELINE.md：扫描近几波已合入 PR 的正文（`gh pr list --state merged --search "merged:>=2026-12-20" --limit 60`）中带有"裁决 / 决策 / D-0xx / 语义"字样的段落，逐条判断"是否改变了架构或契约、是否已被某份 ADR 覆盖"；需要新 ADR 的列入清单，每条附一句话说明决策内容与出处 PR。
8. 落盘 `.planning/docs-adr-ledger-truth-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/docs-adr-ledger-truth-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成部分走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成项。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算编号重复、索引缺口、引用全集与"无 ADR 的决策"清单）；#2 = Phase 6 对抗审查（P0/P1：重编号后是否仍有断链——尤其是 `.planning` 之外的任何引用；新写的 ADR 是否准确转述了已实现的裁决、有没有把未实现的内容写成已决定；ADR 之间是否出现互相矛盾的表述；`CLAUDE.md` 与 `.agents/AGENTS.md` 是否被改出新的不一致）；#3 = Phase 6 Standards/Spec 审查（`ADR-FORMAT.md` 的格式与编号规则 + `.agents/skills/writing-for-agents/SKILL.md` + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/docs-adr-ledger-truth-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: 本 track 不改编译单元，不执行构建与测试；configure 不作为证据。若 Phase 0 发现必须编译才能验证的改动 → 该改动不属本 track，记 OUT_OF_SCOPE。
- **Build resources (hard)**: 本 track 不执行编译与测试；若 Phase 0 发现必须编译才能验证的改动 → 该改动不属本 track，记 OUT_OF_SCOPE。仍然遵守仓库规则以备万一：`CMAKE_BUILD_PARALLEL_LEVEL=2`、Ninja `-j2`、RSS > 70% 或 load > 1.5× cores 时 `-j1`、`CTEST_PARALLEL_LEVEL=1`；`-j$(nproc)` 在任何情况下禁止。
- **Tests**: 以本地检查脚本代替（见 Completion gate）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/domain-modeling/SKILL.md` | ADR 编号约定、格式与索引维护 | 1–3 |
| `.agents/skills/writing-for-agents/SKILL.md` | `CLAUDE.md` / `.agents/AGENTS.md` 注记的措辞与互引规则 | 4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：编号权威 = `docs/adr/` 目录本身（`CLAUDE.md` 既有裁决："Treat `ls docs/adr` as the authority"）；新 ADR 取"当前最大号 + 1"，不回填 0215、0216 这类历史空号（空号在 README 中注明"预留未用"）；重编号保留较早合入的一份用原号——`0213-run-history-record.md`（#2872，12-25 09:45 合入）早于 `0213-session-resilience.md`（#2744，12-25 09:52 合入），因此后者重编号；ADR 正文按 `ADR-FORMAT.md`：一段话说清上下文、决定与理由，仅在有价值时加"考虑过的选项 / 后果"。
2. **失败项处置**：两份 0213 的合入时间无法判定先后 → 按文件名字母序保留第一个，其余重编号并在映射表注明"按字母序裁决"；某条"无 ADR 的决策"盘点结果为已被现有 ADR 覆盖 → 只在索引里补一条交叉引用，不新写；盘点发现某条决策其实**尚未实现**或仍在开放 PR 中 → 不写 ADR，列入"待其合入后再记录"的清单；重编号使某个测试（如断言 ADR 文件名的契约测试）失败 → 同步更新该测试中的文件名常量（此时允许改对应测试文件的一行）。
3. **命名/编号**：重编号后的文件名保持原 slug、只换号（如 `0219-session-resilience.md`）；benchmark 词表 ADR 的 slug 为 `benchmark-label-vocabulary`；编号分配顺序：先重编号、再新 ADR，连续不跳号；检查脚本 `scripts/dev/check_adr_ledger.py`（`--json`，发现重复编号、索引缺项或断链时退出码 1）。
4. **资源与超时**：全仓引用扫描单次 ≤ 5 分钟（限定 `docs/ .agents/ CLAUDE.md CONTEXT.md src/ tests/ cmake/ scripts/ pi/`）；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不改写 `.planning/<其它 track>` 的历史文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；`CONTEXT.md` 词条与代码现状的偏差若发现则只记录（词条修订属 domain-modeling 的另一类工作）。
7. **依赖新增**：无；检查脚本只用 Python 标准库。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| ADR 目录规模与撞号 | `git ls-tree --name-only origin/master docs/adr/` 解析：编号文件 201 份，最高 `0218-single-digest-and-verify-core.md`；重复编号仅 `0213`（`0213-run-history-record.md`、`0213-session-resilience.md`）；0215、0216 为空号 |
| 撞号的来历 | 第五波两条 track 同时预留 0213：#2744（会话韧性，2026-12-25T09:52 合入）与 #2872（运行历史跨项目，2026-12-25T09:45 合入）；`.planning/docs` 未收录映射 |
| 撞号已被列为遗留 | `.planning/master-residual-deep-water-202612/PR_BODY.md`（#2991）「遗留」第 2 条："ADR 0213 撞号：…并存，README 映射未收录；AGENTS.md 仍称'每个编号唯一'" |
| 撞号文件在 `.planning` 之外的引用面很小 | `git grep -l -F 0213-run-history-record origin/master -- docs src tests cmake scripts pi` → 1 个文件（`docs/development/master-residuals.md`）；`0213-session-resilience` → 2 个文件（`docs/development/master-residuals.md`、`docs/development/session-resilience.md`） |
| benchmark 词表裁决未落地为 ADR | 同 PR_BODY「遗留」第 1 条："裁决（truth 词表为权威）目前只在 `.planning/foundation-fast-suite-green-202612c/DECISIONS.md` D-010 / D-030，`docs/adr/` 无条目" |
| ADR 格式与编号规则 | `.agents/skills/domain-modeling/ADR-FORMAT.md`："ADRs live in `docs/adr/` and use sequential numbering…An ADR can be a single paragraph" |
| 运行时文档的权威裁决 | `CLAUDE.md`："Treat `ls docs/adr` (or that README) as the authority, not any index" |
| 开放 PR | `gh pr list --state open` → 空 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 检查脚本先行 | `scripts/dev/check_adr_ledger.py`：编号唯一、索引完整、链接可达；在基线上运行应报 0213 重复与索引缺项 |
| B | 0213 撞号处置 | `0213-session-resilience.md` 重编号；README 旧→新映射；3 处外部引用更新；若有断言文件名的测试则同步 |
| C | 无 ADR 的决策迁入 | benchmark 词表 ADR；Phase 0 盘点出的其它条目各补一份简短 ADR 或交叉引用；README 完整索引补齐到当前最高号并注明空号 |
| D | 运行时文档同步 | `CLAUDE.md` 与 `.agents/AGENTS.md` 的 ADR 范围注记（当前最高号、下一个可用号、以目录为准）；ADR 0218 追加"后续"一段；PR_BODY |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + ADR / 引用 / 无 ADR 决策三项盘点 + GOAL/BASELINE 落盘 | 40 |
| 1 | 工作包 A | 40 |
| 2 | 工作包 B | 62 |
| 3 | 工作包 C | 96 |
| 4 | 工作包 D | 34 |
| 5 | 认证（检查脚本转绿、存在性断言） | 12 |
| 6 | 交叉复核（3 只读子代理） | 10 |
| 7 | 复核发现修复 + Rebase + PR | 6 |

## Required planning files

`.planning/docs-adr-ledger-truth-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 ADR 盘点表、引用全集、无 ADR 决策清单）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 检查脚本可用且转绿 → `python scripts/dev/check_adr_ledger.py --json` → 退出码 0（输出含 `duplicates=0`、`index_missing=0`、`broken_links=0`）。
2. 编号唯一 → 列出 `docs/adr/` 编号文件的前四位并统计重复 → 无输出。
3. 撞号处置完整 → `docs/adr/README.md` 含 `0213-session-resilience` → 新号的映射行；`git grep -n -F '0213-session-resilience.md' -- docs src tests cmake scripts pi CLAUDE.md .agents` → 0 命中（`.planning` 除外）。
4. 新 ADR 存在且被索引 → `test -s docs/adr/0219-benchmark-label-vocabulary.md` → exit 0（编号以 Phase 0 复核为准）；`rg -n '0219-benchmark-label-vocabulary' docs/adr/README.md` → ≥ 1 命中。
5. 索引完整 → README「Complete index」覆盖 `docs/adr/` 中全部编号文件（脚本断言）；空号 0215、0216 在 README 中有"预留未用"的说明。
6. 运行时文档一致 → `rg -n '0218|0219' CLAUDE.md` 与 `.agents/AGENTS.md` 中 ADR 注记行给出的"当前最高号 / 下一个可用号"与 `ls docs/adr` 一致（把注记行与目录末三项粘入 EVIDENCE.md）。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出"新 ADR 清单""无需 ADR 的决策及理由""待合入后再记录"三张表；`git diff --name-only origin/master -- .github` → 无输出；`git diff --stat origin/master -- src tests cmake pi` 为空（第 2 条 Autonomy default 所述的一行测试文件名常量除外，需单列说明）。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/docs-adr-ledger-truth-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/docs-adr-ledger-truth-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-docs-adr-ledger-truth-202612 -b zcode/docs-adr-ledger-truth-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/docs-adr-ledger-truth-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Completion gate 执行。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令）与 `python scripts/dev/check_adr_ledger.py --json`，结果粘进 EVIDENCE.md。本 track 不运行 `scripts/local-gate.sh`（它要求构建，而本文无编译单元改动）；若第 2 条 Autonomy default 触发了测试文件的一行改动，则只运行该测试。
6. `git push -u origin zcode/docs-adr-ledger-truth-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/docs-adr-ledger-truth-202612 --title "docs: ADR 0213 撞号处置、track 决策迁入 ADR 与索引/运行时文档同步" --body-file .planning/docs-adr-ledger-truth-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
