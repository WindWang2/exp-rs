# GOAL — 02 · 基础完善：全量快速套件余留 54 条清零 · 上游回归与语义仲裁（#2865）（goal-loop）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=12

> **Track branch:** `zcode/foundation-fast-suite-green-202612c` (worktree `../exp-rs-foundation-fast-suite-green-202612c`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 长时测试分块运行并写日志。
> **Write scope:** `tests/**`（余留失败用例的夹具、断言与注册行）；`cmake/SicnuTestEnv.cmake`（仅测试夹具与环境注入）；`src/**` 中余留失败所定位到的产品缺陷（开放 PR 当前为 0，无让位对象；Phase 0 复核）；`src/gui/processing/qgsprocessingalgorithmdialogbase.cpp`（仅 #2875 记录的 P1 double free 一处：`moveShortHelpToTab` 中 `mButtonCollapse` 的删除时序）；`scripts/dev/run_fast_suite.py`（仅在分块或汇总需要修补时）；`.planning/foundation-fast-suite-green-202612c/`
> **Read-only:** `.github/workflows/**`；`pi/**`、`vendor/**`；`data/**`、`docs/generated/**`、`docs/labs/**`（派生数据一律由 04 再生成——本 track 遇到这类失败只做归因并把条目交给 04，**不自己再生成、不改动这些目录下的任何文件**）；`src/core`、`src/gui` 的 QGIS 上游原样代码（上一条的一处修复除外；其余发现记 `deferred-qgis-vendored`）；`cmake/modules.json`、`cmake/SicnuModules.cmake`（→ 03）
> **Baseline captured:** 2026-12-25 · `origin/master` = `33dbcba45`（2026-12-25）· open PRs 0 · open issues 10

## Mission

全量快速套件正处在历史上最接近全绿的位置。#2743（12-21）第一次跑完全量时是 12461 passed / **352 failed**；#2875（今天合入）把其中 52 条修复、30 条判为"归属其它开放 PR"而让位、18 条判为不可本机处置，终跑为 12,925 条中 **12836 passed / 54 failed / 35 skipped**。这 54 条之所以还留着，原因是昨天那 30 条的归属 PR（#2863、#2864、#2866–#2871）当时还没合入，本 track 不能动它们的文件。**今天这些 PR 全部合入、开放 PR 归零**——让位的理由不存在了。

同时 #2865「上游回归」issue 在四轮评论里累积登记了至少六组确定性失败，全部被归因为"预存、与批处理无关"：`test_platform7_library` 的 4 个 promotion 用例（疑为 `requireDraftVersion` 的可变性判定与夹具建库路径错位）；`test_sar_radiometric_state` 的 `DOMAIN_ASSUMED` 用例（declared sigma0 输入的域标记读取为空）；`test_experiment_benchmark_r4` 的 coverage 用例（词表并入了 prediction 侧标签，使"未知预测标签"分支成为死代码，与同一提交里的测试断言矛盾——评论写明"两种语义必错其一…需要上游仲裁"）；`test_r31_t01_model_identity`（`cachedSessionCount` 2≠1）；`test_r35_t04_resume_store`（resume-journal 的 `tilesReused` / torn-tail）；`test_cn_products` / `test_cn_product_fixtures`（波段注册表与夹具数据不同步）；`test_dataset_core` 的 7 处失败（manifest `fromJson`、`stageVersion`、`staleStagedDrafts`）。issue 至今开放，没有人认领。

做完之后：全量快速套件在本机**复跑至 failed = 0**（或剩余每条都有不可本机处置的书面理由）；#2865 登记的每一组失败都有根因、修复与回归用例，其中需要语义仲裁的（benchmark 词表）给出有依据的裁决并写入决策记录；#2875 留下的 20 条"需契约复核"逐条给出结论（确认当前契约、或改回并修复产品侧）；`src/gui` 的 double free 一处修复。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 33dbcba45..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；若出现与本 track 范围重叠的 PR，重叠文件让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 余留清单来源：`.planning/foundation-fast-suite-green-202612b/{PR_BODY.md,EVIDENCE.md}`（#2875）——表 2（不可本机处置 18 条）、表 3（deferred-owned-by 30 条：#2867 7、#2863 6、#2869 5、#2871 5、#2870 4、#2868 2、#2864 1）、表 4（范围外发现）、needs-contract-review 20 条，以及终跑的 54 条失败逐条记录与 chunk 日志路径。把这些表抄入 BASELINE.md，并在每行标注"归属 PR 已合入，现在可动"。
5. `gh issue view 2865 --comments` 全文粘入 BASELINE.md：每组失败的现象、归因证据与建议；`git log --oneline -5 -- src/experiment/benchmark_runner.cpp`（定位评论提到的提交 `831f8d6006`）。
6. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`.planning/modularize-project-202612/FINAL_REPORT.md`「遗留债务」一节（其中关于测试的条目——测试直接编译生产源码、9 个重栈测试库——决定某些失败是否只能在本机而非规范构建上复现）。
7. 本机基线：按 Build resources 配置并构建测试目标；`python scripts/dev/run_fast_suite.py --max-chunk-minutes 60` 跑一次全量作为本 track 的基线（预期约 54 条失败），结果写入 EVIDENCE.md 的 `FAST_SUITE` 节；随后定向复现 #2865 的六组失败，把断言原文粘入 BASELINE.md。
8. 落盘 `.planning/foundation-fast-suite-green-202612c/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-fast-suite-green-202612c/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算 54 条的归属现状与 #2865 各组失败的归因是否成立）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：测试修复是否弱化 oracle、跳过是否掩盖真实失败、产品修复的生命周期与线程安全、语义仲裁是否与既有契约和文档冲突、`src/gui` 那处修复是否与上游 QGIS 的做法一致）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-fast-suite-green-202612c/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；全量复跑经 `scripts/dev/run_fast_suite.py`（并行度固定 1，日志落盘）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条失败先归因（夹具 / 环境 / 契约漂移 / 产品缺陷）；#2865 各组的根因定位 | R1–R11 |
| `.agents/skills/tdd/SKILL.md` | 产品缺陷修复先写失败用例；测试修复前后比对 oracle 强度 | R1–R12 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R11, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：余留清单以 #2875 的四张表与终跑记录为准，并与本机基线复跑对照（不一致处以本机为准并记录差异）；#2865 以 issue 正文与四轮评论为准；跳过条件必须引用环境事实（无 GPU、无网络、非 Windows），不得以"历史失败"为条件。
2. **失败项处置**：需要 GPU、网络或仓库外数据 → 按环境事实条件跳过并写明；失败根因是数据派生物过时（科学配方、算法能力元数据、契约快照、帮助页）→ 归因后交 04，本 track 标 `deferred-owned-by-04` 并保持测试原样；需要语义仲裁 → 取与既有契约文档、ADR 和同一提交内测试意图一致的一侧，把另一种读法与不选的理由写入 DECISIONS.md，并在 PR_BODY 单列"语义裁决"表；QGIS 上游原样代码里的缺陷（除已点名的 double free 一处）→ `deferred-qgis-vendored`。
3. **命名/编号**：新增回归测试 `tests/test_<module>_wave8_<topic>.cpp`（CTest 同名）；`src/gui` 那处修复配一个离屏用例（打开带简短帮助的算法对话框后关闭，不崩溃）；不新增 ADR。
4. **资源与超时**：单条失败的归因 + 修复 + 定向测试 ≤ 25 分钟；全量复跑累计 ≤ 2 小时/次，整 track 全量复跑不超过 2 次（基线与收尾各一次），其余用定向家族验证；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 全量快速套件从 352 条失败降到 54 条 | `.planning/foundation-fast-suite-green-202612b/PR_BODY.md`（#2875）「验收数字」：R1 基线 12925 条中 12799 通过 / 91 失败 / 35 跳过；终跑 12836 通过 / 54 失败 / 35 跳过；对照 #2743 的 352 失败 |
| 30 条让位的归属 PR 已全部合入 | 同 PR_BODY 表 3：归属 #2867（7）、#2863（6）、#2869（5）、#2871（5）、#2870（4）、#2868（2）、#2864（1）；`gh pr list --state open` → 空，这 7 条 PR 均在 2026-12-25 合入 |
| 18 条不可本机处置主要是数据派生物过时 | 同 PR_BODY 表 2：`data/agent/scientific_recipes/*.json` 仍是旧的 intent（配方需重新导出）、`docs/generated/help` 需再生成、`data/` 下的契约快照需核对；另 1 条为 `src/gui` 的 double free |
| 20 条需契约复核 | 同 PR_BODY「needs-contract-review」：测试断言被对齐到"当前实现的契约"，是否即设计意图需确认（如 `Quality: no dimensions provided -> neutral score` 的 0.5、`RsMultiresSegmenter` 的形状项） |
| #2865 登记的六组上游回归 | `gh issue view 2865 --comments`：`test_platform7_library` 4 个 promotion 用例；`test_sar_radiometric_state` 的 `DOMAIN_ASSUMED` 用例；`test_experiment_benchmark_r4` 的 coverage 用例（词表并入 prediction 侧标签，"需要上游仲裁"）；`test_r31_t01_model_identity`（`cachedSessionCount` 2≠1）与 `test_r35_t04_resume_store`（`tilesReused` / torn-tail）；`test_cn_products` / `test_cn_product_fixtures`（`gaofen.json` 缺 `fwhm_nm`、cbers4 波段查表为空）；`test_dataset_core` 7 处失败 |
| #2865 无人认领 | `gh issue view 2865 --json state,comments` → OPEN、4 条评论、无关联 PR |
| `src/gui` 的 double free（P1） | #2875 表 4 第 2 条：`QgsProcessingAlgorithmDialogBase::moveShortHelpToTab` 中 `delete mButtonCollapse` 在 `addTab` 把帮助浏览器移出 splitter 之后执行，`QSplitter` 已销毁该 handle；位置 `src/gui/processing/qgsprocessingalgorithmdialogbase.cpp:468`；由清扫提交 `6f82436040` 引入 |
| 科学配方的数据日期 | `git log -1 --format='%h %ad' --date=short origin/master -- data/agent/scientific_recipes/` → `0deafe2b8 2026-12-16`；配方 JSON 15 个 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 基线复跑 | 全量快速套件本机基线（预期约 54 条失败）；#2865 六组失败的定向复现与断言原文 |
| B（R2–R4） | #2865 上游回归 | promotion 的 `requireDraftVersion` 判定；SAR 域标记写读路径；benchmark 词表的语义裁决与修复；模型会话缓存计数；resume-journal 的 `tilesReused` / torn-tail；cn_products 波段注册表与夹具同步；dataset manifest / staging 的 7 处——每组一个根因、一个修复、一个回归用例 |
| C（R5–R8） | 让位条目清偿 | 表 3 的 30 条逐条复核（归属 PR 合入后是否已转绿；未转绿者修复）；表 2 中非数据类的条目；`src/gui` double free 一处修复 |
| D（R9–R10） | 契约复核结论 | needs-contract-review 20 条逐条给出"确认当前契约 / 改回并修复产品侧"的结论与依据 |
| E（R11–R12） | 收口 | 收尾全量复跑；数据派生物类条目移交 04 的清单；PR_BODY 四张表与"语义裁决"表 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 余留清单落盘 + #2865 评论全文 + 本机基线全量复跑 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R12，每轮 23） | 内循环：R1 基线；R2–R4 #2865；R5–R8 让位条目；R9–R10 契约复核；R11–R12 收口 | 276 |
| 5 | 收尾全量复跑 + 文档（CHANGELOG）+ 认证 | 32 |
| 6 | 交叉复核（3 只读子代理） | 16 |
| 7 | 复核发现修复 + Rebase + PR | 14 |

内循环协议（每轮）：① 从 BASELINE.md 取一组 → ② 本机复现并归因 → ③ 写失败用例（产品缺陷）或确认 oracle 不变（测试修复）→ ④ 最小修复 → ⑤ 定向 `ctest -R <family> -j1` → ⑥ commit → ⑦ 更新 EVIDENCE.md 轮次表。循环出口：failed = 0 或剩余项均有书面理由 / 达到 rounds<=12 / 阶段包线用尽。

## Required planning files

`.planning/foundation-fast-suite-green-202612c/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含余留清单、#2865 六组、契约复核清单）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. #2865 六组各有处置 → PR_BODY「#2865」表中六行，每行含根因、修复与用例名；对应测试在本机 `QT_QPA_PLATFORM=offscreen ctest -R 'test_platform7_library|test_sar_radiometric_state|test_experiment_benchmark_r4|test_r31_t01_model_identity|test_r35_t04_resume_store|test_cn_products|test_cn_product_fixtures|test_dataset_core' -j1` → 100% passed（或该行标 `deferred-owned-by-04` 且注明属于数据派生物）。
2. 语义裁决有记录 → DECISIONS.md 含 benchmark 词表一题的两种读法、所选一侧与依据；`test_experiment_benchmark_r4` 的 coverage 用例通过。
3. 让位条目清偿 → #2875 表 3 的 30 条在 PR_BODY 中各有状态（fixed / already-fixed / deferred-owned-by-04 / deferred-qgis-vendored）；`open` 状态行数 = 0。
4. `src/gui` double free → 新增离屏用例 `ctest -R '_wave8_' -j1` → 100% passed；#2875 表 2 第 4 条对应的 full-shell 用例 `ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` → 100% passed。
5. 契约复核 → PR_BODY「契约复核」表 20 行，每行有结论与依据；`open` 状态行数 = 0。
6. 收尾全量快速套件 → EVIDENCE.md `FAST_SUITE` 节含 passed / failed / skipped / Not Run 四个计数、总耗时与逐块日志路径；failed = 0，或剩余每条在「不可本机处置」或「deferred-owned-by-04」表中有类别、命令与理由。
7. 跳过不掩盖失败 → `git diff origin/master -- tests` 中新增的跳过逻辑逐条有环境条件说明；以"历史失败"为条件的跳过数 = 0。
8. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- data docs/generated` → 无输出（数据派生物一律交 04）。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-fast-suite-green-202612c/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-fast-suite-green-202612c/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-fast-suite-green-202612c -b zcode/foundation-fast-suite-green-202612c origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-fast-suite-green-202612c/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/foundation-fast-suite-green-202612c`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-fast-suite-green-202612c --title "test: 全量快速套件余留 54 条清零 + 上游回归与语义裁决（#2865）" --body-file .planning/foundation-fast-suite-green-202612c/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、清偿现状、失败步骤原文、退出码），向用户报告后停止。
