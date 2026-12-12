# GOAL — 01 · 基础完善：主干 CI 转绿 · 上一波新代码独立复审 · sleep 残余清偿 · 台账真相（goal-loop）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=8

> **Track branch:** `zcode/foundation-ci-green-and-new-code-review-202612` (worktree `../exp-rs-foundation-ci-green-and-new-code-review-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. Local build/test evidence only — never block on, trigger, or cite online CI（本 track 的目标之一是让主干 CI 转绿，但证据全部来自本机复现与修复，不等待任何远端运行）.
> **Write scope:** `tests/**`（`test_workflow_crash_recovery_r4` 及其夹具；sleep→条件等待替换的测试文件；新增回归测试）；`src/processing/framework/workflow_*.cpp`、`src/processing/framework/task_center.cpp`、`src/cli/cli_commands.cpp` 的 workflow 分支（仅当 CI 失败用例的根因落在这些文件，改动 ≤ 40 行）；上一波新增代码：`src/processing/framework/output_{catalog,export,retention}.*`、`src/agent/mcp_resources.*`、`src/agent/widgets/results_panel_*`、`src/app/dialogs/{data_doctor,runtime_observability,stac_cog}*_dialog.*`、`src/geospatial/doctor/**`、`src/geospatial/cog/**`（仅 12-03 之后新增的 API）、`src/agent/runtime/conversation_checkpoint_store.*`（仅复审修复）；`scripts/test_hygiene/**`、`scripts/ci/**`；`CHANGELOG.md`、`docs/adr/README.md`；`.planning/foundation-ci-green-and-new-code-review-202612/`
> **Read-only:** 开放 PR #2262/#2263/#2264 改动的文件清单（Phase 0 取得；含 `pi/mcp_bridge.ts`）；`pi/**`；`src/agent/mcp_server.cpp`（→ track 05）；`src/core`、`src/gui`；`.planning/<其它 track>/**`
> **Baseline captured:** 2026-12-08 · `origin/master` = `2ce21996`（2026-12-07）· 3 open PRs #2262–#2264（stacked issues sweep）· 35 open issues（34 条 swarm 汇总 + #1751）

## Mission

主干当前是红的。`origin/master` @ `2ce21996` 的 push 运行 `47751493057`（2026-12-07，"SICNU GEO RS - Autonomous Platform CI"）：Tier 1 - Fast Required (Linux GCC) 失败——`99% tests passed, 1 tests failed out of 10781`，失败的是 `test_workflow_crash_recovery_r4::edge: an empty DAG is refused with a Failed on-disk run and no lock left behind`（测试 #5807），job 以 exit code 8 结束；Tier 2 - Full Integration & Sanitizers 被取消；`Windows - tier=platform bounded test subset`（上一波 #2257 新增）被跳过。其后 `track/issues-all-20261207` 的 PR 运行同样在 Tier 1 失败。换言之：主干没有任何一次近期完整通过的流水线，所有合并都靠 `--admin`，Tier 2 与 Windows 测试层自 12-07 起没有执行过。

同一时期合入的代码量很大：上一波五条 track（#2253–#2257）新增了产物目录/导出/保留、MCP resources、Dock 产物面板、Data Doctor 面板、运行时可观测面板、STAC COG 校验、checkpoint 迁移等模块。它们各自经过自己 track 的三份只读审查，但没有被独立的全库审查覆盖过——`review/swarm-full-2026-11-10` 与 2026-12-04 的 swarm-review 都早于这些代码。swarm issue 的 P2 清偿（剩 242 条，`.planning/foundation-hardening-202612/BASELINE.md` §2）已由 `track/issues-*` 清扫程序接管（#2261 已合入，#2262–#2264 开放中），本 track **不再做通用 P2 清偿**，避免与清扫 PR 撞车。

做完之后：R1 复现并修掉 #5807（区分抖动与回归，保留 oracle 强度），本机 `ctest -R test_workflow_crash_recovery_r4 -j1 --repeat until-fail:20` 全绿；R2–R4 对 12-02 之后新增的代码做独立对抗审查并修复 P1/P2（每条修复配回归用例）；R5–R6 用 `scripts/test_hygiene/scan_sleep_assert.py` 继续清偿 sleep→直接断言（排除清扫 PR 触及文件），净减 ≥ 60 处；R7 派生文件与台账真相（ADR 编号唯一、`docs/adr/README.md` 映射、CHANGELOG 覆盖 #2253–#2261、`review/r6` 索引）；R8 收口。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 2ce21996..origin/master` 全文粘入 BASELINE.md（若为空也记录）。
2. `gh` 登录态：本机 `gh` 已登录（账号 WindWang2，keyring），但沙箱进程里 `APPDATA` 为空时 `gh` 会误报未登录——先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再运行 `gh auth status`；仍失败才改用无认证 REST：`Invoke-RestMethod 'https://api.github.com/repos/WindWang2/exp-rs/pulls?state=open&per_page=100'`（仓库公开）。两者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 清单与文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,files`，把 #2262/#2263/#2264 的全部改动路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；本文 Write scope 内与之重叠的文件一律剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. CI 失败证据：`gh run view 47751493057 --json jobs` 列 job 结论；`gh run view --job 146405105620 --log-failed` 中检索 `#5807` 与 `The following tests FAILED` 附近的断言原文（`with expansion` / `FAILED` / 超时）粘入 BASELINE.md；若该 run 已不可取，改取 `gh run list --workflow 'SICNU GEO RS - Autonomous Platform CI' --branch master --limit 3` 中最近一次失败运行。
5. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.3（workflow durability 相关发现）、`review/r6/*.md`（12-03 普查：census-models / operators / vocabulary）、`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；读上一波五条 track 的 `.planning/<slug>/REVIEW_LOG.md` 中 `justified` 条目（这些是本 track 复审的起点，不是重复报告）。
6. 落盘 `.planning/foundation-ci-green-and-new-code-review-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-ci-green-and-new-code-review-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对 CI 证据、开放 PR 文件清单与本文 Write scope 的交集；输出 OWNED_BY_OPEN_PR 表）；#2 = R2–R4 新代码对抗审查 + Phase 6 复审（P0/P1：路径/审批/线程生命周期/整数精度/错误类型）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions as evidence. Local evidence only → `.planning/foundation-ci-green-and-new-code-review-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed. 读取既有运行日志作为**失败线索**允许（见 Phase 0 第 4 步）。
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | #5807 抖动 vs 回归判定；每条复审发现先复现再改 | R1–R4 |
| `.agents/skills/tdd/SKILL.md` | 先写失败用例再改实现；sleep 替换前后跑同一断言 | R1–R6 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R2–R4, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与清扫 PR 的重叠） | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：CI 失败以 Phase 0 抓取的断言原文为准；复审范围 = `git diff --name-only c728cf9a..origin/master -- src/ scripts/ pi/` 与本文 Write scope 的交集；sleep 清单以扫描脚本输出为准。
2. **失败项处置**：#5807 在本机 20 次重复中不复现 → 判为抖动，修复方向为消除时序依赖（条件等待、确定性夹具、超时放宽须附证据），并在 PR_BODY 写明；复审发现落在开放 PR 文件 → `deferred-owned-by-<PR#>`；sleep 替换后不稳定 → 回退该处，标 `needs-product-fix`。
3. **命名/编号**：新增测试 `tests/test_<module>_wave3_<topic>.cpp`（CTest 同名）；不新增 ADR；CHANGELOG 条目格式沿用既有条目。
4. **资源与超时**：#5807 重复运行 ≤ 30 分钟；单条复审修复 ≤ 25 分钟；单文件 sleep 替换 ≤ 20 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 7 步；不触发 workflow；不评论 issue；不改写其它 track 的 `.planning/` 历史文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；通用 P2 清偿一律不在本 track 做（交清扫程序）。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 主干 CI 红：Tier 1 失败 1/10781（#5807），Tier 2 取消，Windows 测试子集跳过 | `gh run view 47751493057 --json jobs`（job `Tier 1 - Fast Required (Linux GCC)` = failure，`Tier 2` = cancelled，`Windows - tier=platform bounded test subset` = skipped）；`gh run view --job 146405105620 --log-failed` → `99% tests passed, 1 tests failed out of 10781` / `The following tests FAILED` / `Process completed with exit code 8` |
| 失败用例 | 同上日志：`Test #5807: test_workflow_crash_recovery_r4::edge: an empty DAG is refused with a Failed on-disk run and no lock left behind` |
| 上一波五条 track 已合入，新增模块未经独立审查 | `git log --merges --oneline c728cf9a..origin/master` → #2253/#2254/#2255/#2256/#2257（2026-12-03/04） |
| 通用 P2 清偿已由清扫程序接管 | 开放 PR #2262（phase 2，W1-04..W1-15，100 文件）、#2263（W1-01/02/16/17，53 文件）、#2264（W1-18 geospatial fabric，100 文件）；#2261 已合入 |
| #1751 仍开放；扫描脚本已存在 | `gh issue list --state open` → #1751；`ls scripts/test_hygiene` → `scan_sleep_assert.py` |
| ADR 台账已去重 | `ls docs/adr` → 最高 `0211-…`，编号无重复；`CLAUDE.md` "Superseding note"：新 ADR 从 0212 起 |
| 12-03 普查资产 | `ls review/r6` → census-{models,operators,vocabulary,bench-corpus}.md、DECISIONS.md、PR_BODY.md |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | #5807 转绿 | 本机复现记录（20 次重复）；根因（抖动/回归）；修复 + 回归用例；`ctest -R test_workflow_crash_recovery_r4 -j1 --repeat until-fail:20` 全绿 |
| B（R2–R4） | 新代码独立复审 | 对 12-02 之后新增模块的审查发现表（级别 / 文件:行 / 处置）；P1/P2 修复 + 回归用例 |
| C（R5–R6） | sleep 残余 | 扫描脚本基线 → 净减 ≥ 60 处；替换对照表 |
| D（R7） | 台账真相 | ADR 唯一性断言；`docs/adr/README.md` 映射完整；CHANGELOG 覆盖 #2253–#2261；`review/r6` 索引链接 |
| E | 处置总表 | PR_BODY.md：CI 根因说明 + 复审处置表 + sleep 对照 + 剩余清单 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + CI 证据抓取 + 开放 PR 文件表 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R8，每轮 28） | 内循环：R1 CI 转绿；R2–R4 新代码复审；R5–R6 sleep 残余；R7 台账；R8 收口 | 224 |
| 5 | 测试 + 文档 + 认证 | 44 |
| 6 | 交叉复核（3 只读子代理） | 26 |
| 7 | 复核发现修复 | 22 |
| 8 | Rebase + docs 同步 + PR | 22 |

内循环协议（每轮）：① 取本轮任务 → ② 复现/审查并记录 → ③ 写失败用例 → ④ 最小修复 → ⑤ `ctest -R <family> -j1` → ⑥ commit（`fix(<module>): <一句话>`）→ ⑦ 更新 EVIDENCE.md 轮次表。循环出口：A–D 完成 / 达到 rounds<=8 / 阶段包线用尽。

## Required planning files

`.planning/foundation-ci-green-and-new-code-review-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 CI 证据、OWNED_BY_OPEN_PR 表、复审范围表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. #5807 转绿 → `QT_QPA_PLATFORM=offscreen ctest -R test_workflow_crash_recovery_r4 -j1 --repeat until-fail:20` → 100% passed，退出码 0；EVIDENCE.md 记录根因判定与依据。
2. Windows 测试子集本机可过（证明其被跳过只是因为 Tier 1 失败）→ `ctest -L tier=platform -j1 --timeout 600` → 100% passed。
3. 复审处置表存在且每条有处置 → `grep -cE '^\| (P1|P2|P3) \|' .planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md` ≥ 1，且 `open` 状态行数 = 0。
4. sleep 净减 ≥ 60 → `python scripts/test_hygiene/scan_sleep_assert.py --root .` 输出的 `sleep_assert_sites` ≤（BASELINE.md 基线 − 60）。
5. ADR 唯一 → `ls docs/adr \| ForEach-Object { ($_ -split '-')[0] } \| Group-Object \| Where-Object Count -gt 1` → 无输出；CHANGELOG 覆盖 → `rg -n '2253|2254|2255|2256|2257|2261' CHANGELOG.md` → ≥ 3 命中。
6. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-ci-green-and-new-code-review-202612/REVIEW_LOG.md` → 0。
7. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-ci-green-and-new-code-review-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-ci-green-and-new-code-review-202612 -b zcode/foundation-ci-green-and-new-code-review-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-ci-green-and-new-code-review-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase / 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/foundation-ci-green-and-new-code-review-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/foundation-ci-green-and-new-code-review-202612 --title "fix: 主干 CI 转绿（#5807 工作流崩溃恢复用例）+ 上一波新代码独立复审 + sleep 残余清偿 + 台账真相" --body-file .planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
