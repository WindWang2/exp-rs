# GOAL — 01 · 基础完善：本地门禁转绿 · 翻译新鲜度清零 · 任务分类法词表对齐 · 门禁脚本的可判定性

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/local-gate-green-202612` (worktree `../exp-rs-local-gate-green-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 的目标只有一个：让 `bash scripts/local-gate.sh --fast` 在干净的 `origin/master` 检出上退出码为 0——它是本口径下每条 track 提 PR 前的唯一门禁，目前对所有 track 都是必失败。
> **Write scope:** `resources/translations/sicnu_zh_CN.ts` 与 `resources/translations/*.ts`（补 17 条未翻译串与 1 条过期条目——经 `sicnu_i18n_update` 目标再生成后填译，不手写 `<translation>` 之外的结构）；`pi/product-runtime/test/model-runtime-lifecycle.test.mjs` 与 `pi/product-runtime/test/model-runtime-lifecycle-fixture.mjs`（仅环境前置的判定与跳过语义：缺前置时如实 skip 并给出所需变量名，不失败）；`scripts/local-gate.sh`（仅：`node` 步把"前置未满足的跳过"与"失败"分开计数；`translations` 步在 `lupdate` 不可用时输出 `not-executed` 而非失败——与脚本自身注释里的承诺一致；新增 `--strict` 开关把 not-executed 也计为失败，默认不启用）；`src/processing/framework/algorithm_descriptor_validator.{h,cpp}`（仅 `kKnownTaskFamilies` 词表对齐：纳入描述符与 sidecar 实际使用的族名，并统一 `change_detection` / `change-detection` 的写法——以 Phase 0 的盘点为准）；`tests/test_local_gate_semantics.sh`（新：门禁脚本的自测——通过、失败、跳过、空选择四种路径的退出码）；`docs/agents/goal-template.md`（仅在 runbook 提示处补一句：门禁的 `not-executed` 行不改退出码、`--strict` 的用法）；`.planning/local-gate-green-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #2882 改动的 22 个文件（Phase 0 取清单；含 `src/cli/cli_commands.cpp`、`src/experiment/benchmark_runner.cpp`、`src/experiment/debugger/first_divergence.cpp`、`src/processing/framework/output_export.cpp` 与 15 个测试文件）；`vendor/pi/**`、`pi/product-runtime/*.mjs`（除上面点名的两个测试文件）；`data/**`（词表对齐后若 drift 测试提示需再生成 sidecar，交 02 的 Phase 0 记录并按其 runbook 处理——本 track 不改 `data/**`）；`src/core`、`src/gui`
> **Baseline captured:** 2026-12-26 · `origin/master` = `8e5b6a368`（2026-12-26）· open PRs 1（#2882）· open issues 10

## Mission

本波口径要求"验收只认本地命令"，并把 `bash scripts/local-gate.sh --fast` 写进了每条 track 的收尾步骤。问题是**这道门禁目前在主干上必然失败**，而且连续三条已合入的 PR 都因此没能达成自己的完成门禁：

- #2878（接线收口）：「完成门禁 5 子句 `bash scripts/local-gate.sh --fast` → 退出码 0：**未达成**——退出码 1，失败步只有 `node`（主套件 151 tests / 0 fail；挂的是 `model-runtime-lifecycle` 的环境前置）与 `translations`（17 条别的功能的未翻译串）。`--skip node,translations` → 退出码 0」。
- #2879（架构债务第一层）：9 条完成门禁有 3 条未达成，"三条共用同一个根因——基线提交上就存在的失败"：`local-gate.sh --fast` 退出码 1（`node`、`translations` 两步）。
- #2877（派生数据再同步）：「Completion gate 7 的第三项：`bash scripts/local-gate.sh --fast` → **exit 1**」。

三个具体成因都已定位：① `model-runtime-lifecycle.test.mjs` 是 #2868 新增的，需要 Pi SDK stage 等环境前置，`local-gate.sh` 的 `node` 步把它与主套件一起跑，前置缺失时整步失败；② 翻译新鲜度门禁在 master 上有 17 条其它 track 新增的源串未进 `.ts`，另有 1 条过期条目（#2877 记为 P2）；③ 脚本自身的行为与其注释不一致——#2877 记为 P3："`local-gate.sh` 把'前置条件未满足'的 lifecycle 测试计为 FAIL，与其注释里的 not-executed 承诺不符"。另有一处相邻的数据债：drift 测试提示的再生成入口 `sicnu_geo_rs_cli --export-catalog` 在 master 上不可用——59 个描述符里 48 个的 `taskFamily` 不在 `kKnownTaskFamilies` 封闭词表内，fail-closed 校验拒绝整个导出（#2877 记为 P1）。

做完之后：`bash scripts/local-gate.sh --fast` 在干净的 `origin/master` 检出上**退出码 0**，且不依赖 `--skip`；翻译新鲜度门禁通过；lifecycle 测试在缺前置时如实报告 skip（不失败、不静默），在有前置时照常运行；门禁脚本对"通过 / 失败 / 未执行"三类状态的退出码语义有自测锁定；任务分类法词表与描述符、sidecar 一致，`--export-catalog` 可用。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8e5b6a368..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。#2882（`master-test-burndown`，22 个文件、19 个提交，仍在更新）的路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；本文 Write scope 与之重叠的文件剔除并记 DECISIONS.md。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序记录：`.planning/wiring-debts-202612/PR_BODY.md`「残差与已知限制」与「未达成 / 待裁」、`.planning/arch-debt-layer1-digest-verify-include-202612/PR_BODY.md`「验收结果」与"§6 留待后续的债务"、`.planning/foundation-derived-data-resync-202612/PR_BODY.md`「范围外发现」（P1 词表问题、P2 翻译新鲜度、P3 门禁脚本语义）与「未达成项」；`scripts/local-gate.sh` 全文（尤其第 20–27 行的注释与第 212–240 行的 `node` 步）。
5. 本机复现（这是本 track 的基线，必须留下原始输出）：按 Build resources 配置并构建测试目标后，`bash scripts/local-gate.sh --fast` 的完整摘要粘入 BASELINE.md——预期退出码 1，失败步为 `node` 与 `translations`；随后 `bash scripts/local-gate.sh --fast --skip node,translations` 预期退出码 0，用以证明其余步骤是绿的。
6. 三个成因的定位写入 BASELINE.md：① `node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs` 单独运行时的输出与它读取的环境变量名（从该测试与 `model-runtime-lifecycle-fixture.mjs` 读出）；② `python scripts/check_translation_freshness.py --repo-root .` 的逐条清单（源串、所在文件、所属 track），以及 `sicnu_i18n_update` 目标的用法（`CMakeLists.txt:1120`）；③ `src/processing/framework/algorithm_descriptor_validator.cpp:12` 的 `kKnownTaskFamilies` 现值，对照 `data/processing/algorithm_meta/*.json` 与描述符里实际出现的 `taskFamily` 全集（`git grep -h -o '"taskFamily": *"[^"]*"'`），列出差集。
7. 落盘 `.planning/local-gate-green-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/local-gate-green-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成部分走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成项。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复现门禁失败的三步并核对三个成因的定位）；#2 = Phase 6 对抗审查（P0/P1：`not-executed` 的放宽是否可能把真实失败伪装成跳过——空选择、前置判定过宽、变量名拼写；`--strict` 是否真的把未执行计为失败；翻译是否有语义错误或占位符损坏 `%1`/`&`；词表扩容是否放进了拼写错误的族名）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/local-gate-green-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 门禁脚本内部的构建与测试同样受本条约束。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 门禁脚本的四种退出路径先写自测；词表对齐先写"合法族名被拒"的失败用例 | 1–4 |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 三个成因逐一复现与归因，不凭 PR 正文的描述直接改 | 1–3 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：`not-executed` 的语义沿用脚本第 27 行注释的承诺（单独一行、不改退出码）；`--strict` 为新增的显式开关；翻译以 `sicnu_i18n_update` 再生成后的 `.ts` 为底，逐条填写中文译文，保留 `%1`、`&`、HTML 标记与换行位置；任务族名以描述符与 sidecar 的实际用词为准，`change_detection` 与 `change-detection` 取两者中在仓库里出现次数多的为规范写法，另一种登记为别名。
2. **失败项处置**：某条未翻译源串属于开放 PR #2882 正在改动的文件 → 该条让位（`deferred-owned-by-2882`），其余照常；`lupdate` 在宿主上不可用 → 记录 `not-executed`，译文改为对照 `scripts/audit_i18n_strings.py` 的源串清单手工补入 `.ts`，并在 EVIDENCE.md 写明未经 `lupdate` 再生成；词表扩容后发现某个族名是拼写错误（如 `clsasification`）→ 不纳入词表，改为修描述符的拼写并记录；lifecycle 测试需要 Pi SDK stage 才能运行而宿主无法备齐 → 本机只验证"缺前置时 skip 且不失败"，"有前置时通过"标 `not-executed` 并给出备齐命令。
3. **命名/编号**：门禁自测 `tests/test_local_gate_semantics.sh`（在 `tests/CMakeLists.txt` 注册为 CTest，`LABELS FAST`）；开关名 `--strict`；不新增 ADR。
4. **资源与超时**：门禁自测单次 ≤ 10 分钟；翻译补全 ≤ 40 条；`--fast` 全程 ≤ 25 分钟；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；不翻译用户数据或模型输出。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；`<cmd> --help` 是否到达命令族（#2878 的待裁决策）不在本 track。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 本地门禁在 master 上必失败，三条 PR 同报 | `.planning/wiring-debts-202612/PR_BODY.md`（#2878）：「退出码 1，失败步只有 `node`（…挂的是 `model-runtime-lifecycle` 的环境前置）与 `translations`（17 条别的功能的未翻译串）。`--skip node,translations` → 退出码 0」；`.planning/arch-debt-layer1-digest-verify-include-202612/PR_BODY.md`（#2879）：「`local-gate.sh --fast` 退出码 1（`node`、`translations` 两步…configure / build / ctest / words / github 五步通过）」；`.planning/foundation-derived-data-resync-202612/PR_BODY.md`（#2877）：「Completion gate 7 的第三项：`bash scripts/local-gate.sh --fast` → **exit 1**」 |
| 成因①：lifecycle 测试并入 node 步 | `scripts/local-gate.sh` 第 229–240 行：`LIFECYCLE=pi/product-runtime/test/model-runtime-lifecycle.test.mjs`；文件存在时 `node --test "$LIFECYCLE"`，失败即 `fail node` |
| 成因②：翻译新鲜度 | #2877「范围外发现」P2：「翻译新鲜度门禁在 master 上为红：17 条其它 track 的源串未进 `.ts`，另 1 条过期条目」；`CMakeLists.txt:1120` 有 `sicnu_i18n_update` 目标 |
| 成因③：脚本语义与注释不符 | #2877「范围外发现」P3：「`local-gate.sh` 把"前置条件未满足"的 lifecycle 测试计为 FAIL，与其注释里的 not-executed 承诺不符」；`scripts/local-gate.sh:27`：`"not-executed" as its own line and does NOT change the exit code` |
| 相邻数据债：任务分类法词表 | #2877 P1：「`sicnu_geo_rs_cli --export-catalog` 在 master 上不可用：59 个描述符里 48 个的 `taskFamily` 不在校验器封闭词表 `kKnownTaskFamilies` 内，fail-closed 校验拒绝整个导出（exit 6）」；`src/processing/framework/algorithm_descriptor_validator.cpp:12`、`:74` |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → 仅 #2882（22 个文件：`.gitignore`、TRIAGE.md、`src/cli/cli_commands.cpp`、`src/experiment/{benchmark_runner,debugger/first_divergence}.cpp`、`src/processing/framework/output_export.cpp`、`src/providers/wms/qgswmsprovider.cpp`、15 个测试文件）；与本 track Write scope 无交集 |
| `--help` 行为是一个待裁决策 | #2878「未达成 / 待裁」第 4 项：让 `<cmd> --help` 到达命令族会改变全部 CLI 3.0 命令的退出码，属 ADR 0211 稳定契约上的行为变更 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 门禁脚本语义 | `node` 步区分"失败 / 前置未满足的跳过"；`translations` 步在工具不可用时输出 `not-executed`；`--strict` 开关；`tests/test_local_gate_semantics.sh`（四种路径的退出码） |
| B | lifecycle 测试的前置判定 | 缺前置 → skip 并打印所需变量名；有前置 → 照常运行；本机验证前者 |
| C | 翻译新鲜度清零 | `sicnu_i18n_update` 再生成；17 条 + 1 条过期条目补译；`check_translation_freshness.py` 通过 |
| D | 任务分类法词表对齐 | `kKnownTaskFamilies` 纳入实际使用的族名与别名；拼写错误者改描述符；`--export-catalog` 可用（exit 0） |
| E | 收尾 | 在干净检出上 `bash scripts/local-gate.sh --fast` → 0；`docs/agents/goal-template.md` 一句提示；PR_BODY |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 三步失败的本机复现 + 三成因定位 + GOAL/BASELINE 落盘 | 20 |
| 1 | 工作包 A | 56 |
| 2 | 工作包 B | 44 |
| 3 | 工作包 C | 62 |
| 4 | 工作包 D | 56 |
| 5 | 工作包 E：干净检出上的门禁复跑 + 文档 + 认证 | 32 |
| 6 | 交叉复核（3 只读子代理） | 18 |
| 7 | 复核发现修复 + Rebase + PR | 12 |

## Required planning files

`.planning/local-gate-green-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含门禁失败的原始输出、三成因定位、翻译清单、词表差集）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 门禁在干净检出上通过 → 在仅含本 track 改动、已 rebase 到最新 `origin/master` 的 worktree 里 `bash scripts/local-gate.sh --fast` → 退出码 0（不带 `--skip`）；完整摘要粘入 EVIDENCE.md。
2. 门禁语义有自测 → `ctest -R test_local_gate_semantics -j1` → 100% passed（通过 → 0；失败 → 非 0；工具缺失 → 0 且输出含 `not-executed`；空选择 → 非 0）；`bash scripts/local-gate.sh --fast --strict` 在人为制造一处 `not-executed` 时 → 非 0。
3. lifecycle 测试如实报告 → `node --test pi/product-runtime/test/model-runtime-lifecycle.test.mjs` 在缺前置时退出码 0 且输出含 `skipped` 与所需变量名（EVIDENCE.md 粘贴输出）。
4. 翻译新鲜度 → `python scripts/check_translation_freshness.py --repo-root .` → PASS（unfinished = 0；属于 #2882 的条目除外，逐条列入 PR_BODY 的 deferred 表）；`test_theme_selector_parity` 不受影响。
5. 词表对齐 → `build-dev/src/cli/sicnu_geo_rs_cli --export-catalog <临时目录>` → 退出码 0（原为 6）；`ctest -R 'algorithm_meta|descriptor|capability' -j1` 中与本 track 触及文件对应的测试全绿。
6. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master` 与 #2882 的文件清单无交集。
7. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/local-gate-green-202612/REVIEW_LOG.md` → 0。
8. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/local-gate-green-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-local-gate-green-202612 -b zcode/local-gate-green-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/local-gate-green-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`（Completion gate 第 1 条），两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/local-gate-green-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/local-gate-green-202612 --title "fix(dev): 本地门禁转绿 —— lifecycle 前置如实跳过、翻译新鲜度清零、任务分类法词表对齐" --body-file .planning/local-gate-green-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
