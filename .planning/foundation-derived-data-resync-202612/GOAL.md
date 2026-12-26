# GOAL — 04 · 基础完善：数据派生物再同步与新鲜度门禁 · 配方、能力元数据、契约快照、帮助页、实验室文档

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/foundation-derived-data-resync-202612` (worktree `../exp-rs-foundation-derived-data-resync-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 派生数据一律由各自的生成器再生成后提交，**不手改生成物**；生成器本身有缺陷时修生成器。
> **Write scope:** `data/agent/scientific_recipes/*.json`（经配方编译器再导出）；`data/processing/algorithm_meta/*.json`（经目录导出命令再生成）；`data/contracts/*.snap.json` 与契约清单（经 `contract_inventory` 再生成）；`data/help/commands.json` 与 `docs/generated/help/**`（经帮助生成器再生成）；`docs/labs/*.md`（经 `scripts/gen_lab_docs.py` 再生成）；`data/benchmarks/spatial_scientist_tasks.json`（仅 wf-001..008 的 `host` 字段改为 typed host 词表值）；`tools/X-UI-02/baseline.json`（仅随已还清的债更新基线）；`scripts/**` 中对应的生成器与检查脚本（仅当再生成暴露出生成器缺陷时）；`cmake/SicnuCatchAddTests.cmake`（仅 discovery probe 的失败条目注册一处）；`scripts/audit_i18n_strings.py`（仅让扫描器识别对象名查找）；`pi/exp-rs-spatial.ts`（仅 tool-domain 列表补 `mission` 一项）；`src/agent/agent_copilot_dock_widget.cpp`（仅 `findChild(..., "outputsFilterEdit")` 一处，若选择改调用而非改扫描器——二者取一）；`tests/test_derived_data_freshness.py`（新）；`docs/development/derived-data.md`（新：每类派生物的生成命令、所属模块与再生成时机）；`.planning/foundation-derived-data-resync-202612/`
> **Read-only:** `.github/workflows/**`；`vendor/pi/**`、`pi/product-runtime/**`、`pi/mcp_bridge.ts`；`src/core`、`src/gui`；`src/**` 中各生成器的实现（只在生成器有缺陷时修改，并须附复现）；`cmake/modules.json`
> **Baseline captured:** 2026-12-25 · `origin/master` = `33dbcba45`（2026-12-25）· open PRs 0 · 开放 issue 10（含 7 个 P2/P3 汇总清单）

## Mission

#2875 在清偿全量快速套件时，把 18 条失败判为"不可本机处置"——不是因为它们需要特殊环境，而是因为它们的根因是**仓库里提交的派生数据已经落后于生成它们的源**，而修复要写入的目录（`data/**`、`docs/generated/**`、`tools/**`、`pi/**`）超出了那条 track 的写范围。这类失败的共同形态是测试名称里带着 "drift-free"、"match regeneration byte-for-byte"、"snapshot is fresh"、"in sync (zero diff)"——它们是仓库自带的**新鲜度门禁**，如今成片变红，等于门禁失效：

- `data/agent/scientific_recipes/*.json` 仍是提交 `1c68d9ab11` 之前的 intent（最后修改于 2026-12-16），导致配方等价性、教学 E2E 等 3 组测试漂移；
- `data/processing/algorithm_meta/*.json`（267 个）与注册表描述符漂移（#707 / #729）；
- 契约快照 `contract_graph.snap.json`、`determinism_census.snap.json` 与契约清单落后于实际面；
- `data/help/commands.json` 缺 `command.layer.relocate`（该命令由 #2703 引入），CLI 文档表、帮助注册表与参考页随之漂移；
- `docs/labs/*.md` 与 `docs/generated/help` 参考页需要再生成；
- 零散的数据债：`spatial_scientist_tasks.json` 的 wf-001..008 把 `host` 写成字符串 `"TaskPanel"`，被 #2314 引入的 typed host 校验拒绝；Pi 适配器的 tool-domain 列表缺 `mission`；i18n 字符串审计把一处对象名查找误计为硬编码英文；`tools/X-UI-02/baseline.json` 的债务已经还清但基线未更新；Catch2 的 discovery probe 注册了一个失败条目。

做完之后：上述派生数据全部由生成器再生成并提交，对应的新鲜度门禁在本机全部通过；每类派生物的生成命令、所属模块与"何时需要再生成"写入一份文档；并交付一个本地新鲜度检查脚本，把这些门禁串成一条命令，使"提交的派生数据是否新鲜"可以在提 PR 前回答，而不是等到全量测试时才发现。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 33dbcba45..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；重叠文件让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 清单来源：`.planning/foundation-fast-suite-green-202612b/PR_BODY.md`（#2875）表 2（18 条）与表 4（范围外发现 14 条，其中第 3–13 条属于本 track）全文抄入 BASELINE.md；逐条补上"该测试的复现命令"与"PR 正文给出的再生成指引"。**注意：PR 正文提到的 `--export-catalog`、`--census-out`、`--source-root` 等命令行标志在 `src/cli` 中未按字面检索到——Phase 0 必须从各新鲜度测试的失败输出与生成器源码中核实真实入口，不得照抄。**
5. 读 `review/` 与文档：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/repo-layout.md`（`data/` 与 `docs/generated` 的归属说明）；`CONTEXT.md` 的 "Algorithm Capability Sidecar" 词条；`.planning/feature-platform-capabilities-202612/PR_BODY.md` 与 `.planning/feature-platform-capabilities-phase2-202612/PR_BODY.md`（能力 sidecar 覆盖率与校验脚本的由来：`scripts/algorithm_meta/coverage.py`、`validate.py`）。
6. 生成器入口盘点写入 BASELINE.md——每类派生物一行：源是什么、生成器在哪、确切命令、输出路径、对应的新鲜度测试名。至少覆盖：科学配方（`src/recipes/recipe_compiler.*`，参考 `tests/data/scientific_recipes/reference/*` 的契约）、算法能力元数据、契约快照与清单、帮助命令表与参考页、实验室文档（`scripts/gen_lab_docs.py`）。
7. 本机复现：逐条运行表 2 中属于本 track 的测试，确认当前失败，把失败输出里的"期望 / 实际"与测试建议的再生成命令粘入 BASELINE.md。
8. 落盘 `.planning/foundation-derived-data-resync-202612/GOAL.md`（本文逐字存档）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-derived-data-resync-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已再生成的类别走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 18 条的根因归类与生成器入口）；#2 = Phase 6 对抗审查（P0/P1：再生成是否引入非确定性输出——时间戳、路径、排序；生成器修复是否改变既有生成物的语义；`host` 字段的数据修正是否与 #2314 的词表一致；帮助与文档再生成是否丢失人工撰写的内容；`mission` 加入桥接后工具名是否与既有工具冲突）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-derived-data-resync-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；每类派生物再生成后立即运行其新鲜度测试；收尾运行 `bash scripts/local-gate.sh --fast`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条漂移先定位"源变了而生成物没跟上"还是"生成器有缺陷" | 1–4 |
| `.agents/skills/tdd/SKILL.md` | 生成器缺陷先写复现用例再修；新鲜度检查脚本先写自测 | 1–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：各类派生物的权威来源 = 生成它的源码或数据（配方源、算法注册表、契约图、命令注册表、LabSpec）；生成物一律整体再生成后提交；typed host 词表以 #2314 引入的校验代码为准（Phase 0 读出合法取值）；桥接 tool-domain 列表以 `src/agent/harness/tool_taxonomy.cpp` 登记的域为准。
2. **失败项处置**：再生成后新鲜度测试仍失败 → 判定生成器缺陷，按"先写复现用例、再修生成器"处理，不手改生成物；再生成产生大量与漂移无关的差异（格式化、排序、时间戳）→ 判定为生成器的非确定性，修生成器使输出稳定，并在 DECISIONS.md 记录；再生成会覆盖人工撰写内容 → 停止该类别的再生成，改为"生成器只写生成区"的最小改造，无法改造时该类别标 `needs-manual-merge` 并列出冲突文件；某类别需要完整构建才能再生成 → 先完成所需目标的构建，资源约束照 Build resources 执行。
3. **命名/编号**：新鲜度检查脚本 `scripts/dev/check_derived_freshness.py`（`--json`，任一类别不新鲜时退出码 1）；新测试 `tests/test_derived_data_freshness.py`；文档 `docs/development/derived-data.md`；不新增 ADR。
4. **资源与超时**：单个类别的再生成 + 新鲜度测试 ≤ 30 分钟；新鲜度检查脚本单次 ≤ 10 分钟；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；再生成不需要网络。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；发现源码本身与生成物应当一致却两方都有错 → 只记录，不改源码语义；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 18 条"不可本机处置"多为派生数据漂移 | `.planning/foundation-fast-suite-green-202612b/PR_BODY.md`（#2875）表 2：`Committed artifacts are drift-free vs a fresh compile`、`Committed reference pages match regeneration byte-for-byte (zero-diff)`、`Contract snapshot is fresh`、`Generated lab documentation is in sync (zero diff)`、`Help ↔ registry: no phantom and no uncovered commands`、`Shipped algorithm_meta sidecars agree with the registry descriptors`、`committed contract graph snapshot mirrors the live surface`、`committed snapshots equal the fresh generation byte-for-byte`、`the documented CLI command table matches the implemented surface` 等，归类均为 `out-of-write-scope` |
| 根因与再生成指引 | 同 PR_BODY 表 4：第 3 条科学配方仍是 `1c68d9ab11` 之前的 intent；第 4 条算法能力元数据与注册表描述符漂移（#707 / #729）；第 5 条契约快照漂移；第 6 条 `data/help/commands.json` 缺 `command.layer.relocate`；第 7 条 `docs/labs` 与 `docs/generated/help` 漂移（`scripts/gen_lab_docs.py`）；第 8 条 `spatial_scientist_tasks.json` 的 wf-001..008 `host` 为字符串；第 9 条 Pi 适配器缺 `mission`；第 10–12 条 i18n 审计误报、`tools/X-UI-02/baseline.json`、Catch2 discovery probe |
| 科学配方数据的日期 | `git log -1 --format='%h %ad' --date=short origin/master -- data/agent/scientific_recipes/` → `0deafe2b8 2026-12-16`；配方 JSON 15 个 |
| 涉及的文件均存在于主干 | `scripts/gen_lab_docs.py`、`scripts/capability_enrichment.py`、`scripts/audit_i18n_strings.py`、`data/help/commands.json`、`data/contracts/contract_graph.snap.json`、`data/contracts/determinism_census.snap.json`、`data/benchmarks/spatial_scientist_tasks.json`、`tools/X-UI-02/baseline.json`、`cmake/SicnuCatchAddTests.cmake`、`src/recipes/recipe_compiler.{h,cpp}` |
| PR 正文给出的部分命令行标志未能按字面核实 | `git grep -n -E '"--export-catalog"\|--census-out\|--source-root' origin/master -- src/cli` → 0 命中——真实入口需从测试失败输出与生成器源码核实 |
| 算法能力元数据规模 | `data/processing/algorithm_meta/*.json` 共 267 个 |
| 开放 PR | `gh pr list --state open` → 空（昨天占用这些目录的 PR 已全部合入） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 生成器入口表 | 每类派生物的源、生成器、确切命令、输出路径、新鲜度测试名（BASELINE.md 一张表） |
| B | 再生成五类派生物 | 科学配方、算法能力元数据、契约快照与清单、帮助命令表与参考页、实验室文档——逐类再生成、提交、跑其新鲜度测试；生成器有缺陷者先写复现再修 |
| C | 零散数据债 | `host` 字段改为 typed 词表值；Pi 适配器补 `mission`；i18n 审计识别对象名查找（或改调用）；`X-UI-02` 基线更新；Catch2 discovery probe 的失败条目 |
| D | 新鲜度检查与文档 | `scripts/dev/check_derived_freshness.py`（串起全部新鲜度门禁，空选择拒绝通过）；`tests/test_derived_data_freshness.py`；`docs/development/derived-data.md` |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 清单落盘 + 生成器入口盘点 + 本机复现 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 30 |
| 2 | 工作包 B | 112 |
| 3 | 工作包 C | 52 |
| 4 | 工作包 D | 48 |
| 5 | 收尾（`bash scripts/local-gate.sh --fast`）+ 认证 | 18 |
| 6 | 交叉复核（3 只读子代理） | 10 |
| 7 | 复核发现修复 + Rebase + PR | 8 |

## Required planning files

`.planning/foundation-derived-data-resync-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 18 条清单、生成器入口表、本机复现记录）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 五类派生物再生成 → 对应的新鲜度测试在本机 `QT_QPA_PLATFORM=offscreen ctest -R 'drift-free|match regeneration|snapshot is fresh|in sync|no phantom|agree with the registry|mirrors the live surface|equal the fresh generation|documented CLI command table' -j1` → 100% passed（逐条用例名与结果写入 EVIDENCE.md）。
2. 零散数据债 → `ctest -R 'Spatial Scientist Benchmark|test_i18n_string_audit|test_xui02_theme_scaling_bypass|test_catch_forwarding|mission family' -j1` → 100% passed；`rg -n '"host": "TaskPanel"' data/benchmarks/spatial_scientist_tasks.json` → 0 命中；`rg -n 'mission' pi/exp-rs-spatial.ts` 在 tool-domain 列表命中。
3. 再生成未手改 → 每个再生成的文件在 EVIDENCE.md 记录"生成命令 + 退出码"；`git diff --stat origin/master -- data docs/generated docs/labs` 的每个文件都对应一条生成命令（`host` 字段、`baseline.json` 这类非生成数据除外，需单独列出）。
4. 生成器确定性与缺陷 → 若修过生成器：对应复现用例 `ctest -R '_derived_' -j1` → 100% passed；同一类别连续再生成两次的输出逐字节一致。
5. 新鲜度检查脚本 → `python scripts/dev/check_derived_freshness.py --json` → 退出码 0；空选择拒绝通过 → `python scripts/dev/check_derived_freshness.py --only __no_such_category__` → 非 0 退出码。
6. 文档存在 → `test -s docs/development/derived-data.md` → exit 0；表中类别数 ≥ 5。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」并列出每类派生物的再生成记录；`git diff --name-only origin/master -- .github` → 无输出；`bash scripts/local-gate.sh --fast` → 退出码 0。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-derived-data-resync-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-derived-data-resync-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-derived-data-resync-202612 -b zcode/foundation-derived-data-resync-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-derived-data-resync-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/foundation-derived-data-resync-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-derived-data-resync-202612 --title "chore(data): 派生数据再同步 —— 科学配方、能力元数据、契约快照、帮助页与实验室文档，并加本地新鲜度检查" --body-file .planning/foundation-derived-data-resync-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、某类别的再生成需要人工合并）：在 EVIDENCE.md 写收尾报告（已再生成类别、失败步骤原文、退出码），向用户报告后停止。
