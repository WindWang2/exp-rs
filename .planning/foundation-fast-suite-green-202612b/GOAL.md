# GOAL — 01 · 基础完善：全量快速套件 352 条失败清零 · 上游回归（#2865）· 本地分块运行器（goal-loop）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=12

> **Track branch:** `zcode/foundation-fast-suite-green-202612b` (worktree `../exp-rs-foundation-fast-suite-green-202612b`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：本 track 全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 长时测试分块运行并写日志。
> **Write scope:** `tests/**`（失败用例的夹具路径、环境变量、断言修复；**排除**开放 PR 已改动的测试文件——Phase 0 取清单，当前为 82 个，含 `tests/CMakeLists.txt`；本 track 在 `tests/CMakeLists.txt` 只追加自己的注册行，其余 hunk 一律让位）；`cmake/SicnuTestEnv.cmake`（仅测试夹具根目录与 `SICNU_SOURCE_DIR` 的注入）；`src/app/workbench/inspector_host.{h,cpp}`（仅当 #2808 的修复未随 PR #2863 合入时才改；合入后只复核）；`src/dataset/sample_promotion.{h,cpp}`（仅 #2865 的 platform7 部分）；`src/operators/rs/rs_sar_terrain_flatten_operator.cpp`、`src/operators/rs/rs_sar_terrain_correction_operator.cpp`（仅 #2865 的 SAR 部分）；`scripts/dev/run_fast_suite.py`（新）；`src/**` 中 product-baseline 失败所定位到的产品缺陷，**但排除** 8 条开放 PR 改动的全部文件（Phase 0 的 `OWNED_BY_OPEN_PR` 表，当前并集 323 个）以及 `.github/**`；`.planning/foundation-fast-suite-green-202612b/`
> **Read-only:** `.github/workflows/**`（不改）；`pi/**`、`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码（发现记 `deferred-qgis-vendored`）；开放 PR #2863、#2864、#2869、#2870、#2866、#2867、#2868、#2871 改动的全部文件
> **Baseline captured:** 2026-12-24 · `origin/master` = `8de0c23f4`（2026-12-22，自 12-22 未前进）· open PRs 8 · open issues 10（7 个 P2/P3 清单、索引 #2861、#2862、#2865）

## Mission

全量快速套件不是绿的，而且这件事拖了很多波。#2743（第五波 01）第一次在宿主机上把它跑完：`ctest -LE "SLOW|LONG_RUN|tier=platform" -j1` 分 200 条一块共 12,813 条，**12461 passed / 352 failed / 35 skipped**，耗时 6,331 s；它修掉了首批 20 条，其余按成因分为 fixture-path 87 条、source-root-env 36 条、python-env 32 条、host/perf 7 条、host-ui 5 条、product-baseline 185 条。第六波为这件事下发的 track（`foundation-fast-suite-green-202612`）没有产出任何 PR 或分支——`git branch -r` 与 `gh pr list --state all` 均为空——所以这 352 条至今原样留在主干上。

同时主干上多了两条确定性的上游回归（#2865，批处理线在 `8de0c23f4` 的干净构建上报告）：`test_platform7_library` 19 个用例中 4 个失败（`promoteClassification` / `promoteAnnotations` 返回错误，疑为 `requireDraftVersion` 的可变性判定与夹具建库路径错位）；`test_sar_radiometric_state` 中 declared sigma0 输入的 `SICNU_SAR_DOMAIN_ASSUMED` 读取为空（期望 `linear_power`）。批处理线已把这两个测试文件收入开放 PR，所以本 track 只修产品侧（`src/dataset/sample_promotion.*`、两处 SAR terrain 算子），测试文件的改动让位。

做完之后：全量快速套件在本机**复跑至 failed = 0**，或剩余每条都有不可本机处置的书面理由（需要 GPU、网络或仓库外数据）；fixture-path 与 source-root-env 两类以一次基础设施迁移解决；其余类别逐条归因修复或按环境事实条件跳过；#2865 的两条回归修复并各配一个失败→通过的回归用例；交付一个可重复使用的本地分块运行脚本，使"全量快速套件是否全绿"成为每条 track 都能回答的问题。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md（为空也记录）。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`，把全部开放 PR 的路径并集列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表（当前 8 条、并集 323 个文件；其中 #2864、#2869、#2870 是栈在其它分支上的，base 不是 master）。本文 Write scope 内与之重叠的文件一律剔除并记 DECISIONS.md；`tests/CMakeLists.txt`、`CHANGELOG.md`、`.gitignore` 这类公共文件只追加本 track 自己的行。若某开放 PR 覆盖本文 Mission ≥ 50%（例如另有 PR 声称清偿同一批失败）：停止，写收尾报告，不建 PR。
4. 失败清单来源：`.planning/foundation-main-green-and-wave4-debt-202612/{PR_BODY.md,EVIDENCE.md}`——后者含 352 条失败的逐条 target 与断言、各 chunk 日志路径与六类归因。把 352 条按类别抄入 BASELINE.md 表（编号 · 类别 · CTest 名 · 一句话归因 · 是否落在开放 PR 文件内）。
5. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`gh issue view 2865`（两条回归的现象、归因证据与建议）与 `gh issue view 2808`；`.planning/feature-session-resilience-202612/PR_BODY.md`「已知基线问题」。
6. 本机基线：按 Build resources 配置并构建测试目标；`ctest -N -LE "SLOW|LONG_RUN|tier=platform"` 记录总数（预期约 12,800），与 #2743 的 12,813 对照并解释差异；先定向复现 #2865 的两个测试，把失败断言原文粘入 BASELINE.md。
7. 落盘 `.planning/foundation-fast-suite-green-202612b/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-fast-suite-green-202612b/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算 352 条分类、#2865 两条回归的归因，以及与开放 PR 文件的交集）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：测试修复是否弱化 oracle、跳过条件是否掩盖真实失败、产品缺陷修复的生命周期与线程安全、#2865 的修复是否改变既定语义）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-fast-suite-green-202612b/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；全量复跑按 200 条一块、每块 `-j1 --timeout 600`，单块输出写入 `build-logs/fast-suite/chunk-NN.log`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条失败先归因（夹具 / 环境 / 契约漂移 / 产品缺陷）；#2865 两条回归的根因定位 | R1–R11 |
| `.agents/skills/tdd/SKILL.md` | 产品缺陷修复先写失败用例；测试修复前后比对 oracle 强度 | R1–R12 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R11, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：失败清单以 #2743 的 `EVIDENCE.md` 与本机 Phase 0 复跑为准（不一致处以本机复跑为准并记录差异）；归因六类沿用 #2743 的命名；跳过条件必须引用环境事实（如"无 GPU""无网络""非 Windows"），不得以"历史失败"为条件。
2. **失败项处置**：某条失败需要 GPU、网络或仓库外数据 → 改为条件跳过并在 BASELINE.md 写明条件；契约漂移且无法判定哪一侧正确 → 修测试使其断言当前契约，同时记 `needs-contract-review` 进 PR_BODY；某条失败的根因落在开放 PR 已改动的文件 → 标 `deferred-owned-by-<PR#>`，不改该文件，等其合入后在本 track 的下一次 rebase 时复核；#2808 的 `inspector_host.*` 在 #2863 合入前不改，合入后复核并补用例。
3. **命名/编号**：本地脚本 `scripts/dev/run_fast_suite.py`（分块、并行度固定 1、日志落盘、按类别汇总）；新增回归测试 `tests/test_<module>_wave7_<topic>.cpp`（CTest 同名）；不新增 ADR。
4. **资源与超时**：单条失败归因 + 修复 ≤ 25 分钟；单块 ≤ 40 分钟；全量复跑累计 ≤ 4 小时/次，整 track 全量复跑不超过 2 次（首次基线与收尾各一次），其余用定向家族验证；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不改写其它 track 的 `.planning/` 历史文件；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项（CMake 新增的仅为测试夹具路径缓存变量）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 全量快速套件 352 条失败，六类归因 | `.planning/foundation-main-green-and-wave4-debt-202612/PR_BODY.md`「摘要」第 6 条与「剩余清单 / 边界」：12461 passed / 352 failed / 35 skipped / 0 Not Run，6331.69 s；fixture-path 87、source-root-env 36、python-env 32、host/perf 7、host-ui 5、product-baseline 185 |
| 夹具路径与源码根的成因 | 同 PR_BODY 剩余清单第 3 条："相对 `__FILE__` 使已提交的 model/corpus fixture 解析到 `.build/tests/data`；W4-43/W4-46 源契约测试依赖缺失的 `SICNU_SOURCE_DIR`" |
| 第六波的同类 track 未产出 | `git branch -r \| grep foundation-fast-suite-green` → 空；`gh pr list --state all --head zcode/foundation-fast-suite-green-202612` → 空；`git grep -l -F run_fast_suite origin/master -- scripts` → 0 文件 |
| 两条上游回归（#2865） | `gh issue view 2865`：`test_platform7_library` 19 用例中 4 失败（`promoteClassification`/`promoteAnnotations` 返回错误，疑为 `requireDraftVersion` 拒绝）；`test_sar_radiometric_state` 的 `DOMAIN_ASSUMED` 用例读取为空，期望 `linear_power`；"失败来自上游 rebase 基线本身，或更早已存在" |
| #2865 涉及文件与开放 PR 的关系 | `tests/test_platform7_library.cpp`、`tests/test_sar_radiometric_state.cpp` 在开放 PR 文件并集内；`src/operators/rs/rs_sar_terrain_flatten_operator.cpp`、`rs_sar_terrain_correction_operator.cpp`、`src/dataset/sample_promotion.{h,cpp}` 不在并集内 |
| `InspectorHost` 析构缺陷（P0，#2808） | `.planning/foundation-main-green-and-wave4-debt-202612/PR_BODY.md` 剩余清单第 1 条；`src/app/workbench/inspector_host.{h,cpp}` 在开放 PR #2863 文件清单内 |
| 主干一天未前进，8 条开放 PR | `git rev-parse --short origin/master` → `8de0c23f4`（2026-12-22）；`gh pr list --state open` → #2863、#2864、#2866、#2867、#2868、#2869、#2870、#2871；其中 #2864/#2869/#2870 为栈式（base 非_master） |
| 开放 PR 的文件并集规模 | 8 条 PR 文件清单并集 323 个文件，其中 `tests/**` 82 个 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 本地分块运行器 | `scripts/dev/run_fast_suite.py`：分块、串行、日志落盘、按类别汇总；首次基线复跑结果进 EVIDENCE.md |
| B（R2） | #2865 上游回归 | `promoteClassification` / `promoteAnnotations` 的拒绝根因与修复；SAR `SICNU_SAR_DOMAIN_ASSUMED` 写读路径修复；各配回归用例（不改开放 PR 已占用的两个测试文件） |
| C（R3–R4） | 夹具与源码根迁移 | CMake 注入夹具根目录与 `SICNU_SOURCE_DIR`；87 + 36 条对应的测试改为读取注入值；定向复跑全绿 |
| D（R5） | python-env / host 类 | 32 + 12 条逐条归因：修复、条件跳过或 `needs-owner`，三者必居其一并写明 |
| E（R6–R11） | product-baseline 清偿 | 185 条按模块分轮，每轮一个模块；产品缺陷修复配回归用例；落在开放 PR 文件的条目标 `deferred-owned-by-<PR#>` |
| F（R12） | 收口 | `InspectorHost` 修复复核；收尾全量快速套件复跑；PR_BODY 四张表 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 开放 PR 文件表 + 352 条分类落盘 + #2865 复现 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R12，每轮 23） | 内循环：R1 运行器；R2 #2865；R3–R4 夹具迁移；R5 python/host；R6–R11 product-baseline；R12 收口 | 276 |
| 5 | 收尾全量复跑 + 文档（CHANGELOG）+ 认证 | 32 |
| 6 | 交叉复核（3 只读子代理） | 16 |
| 7 | 复核发现修复 + Rebase + PR | 14 |

内循环协议（每轮）：① 从 BASELINE.md 表取一个类别或模块 → ② 本机复现并归因 → ③ 写失败用例（产品缺陷）或确认 oracle 不变（测试修复）→ ④ 最小修复 → ⑤ 定向 `ctest -R <family> -j1` → ⑥ commit → ⑦ 更新 EVIDENCE.md 轮次表。循环出口：failed = 0 或剩余项均有书面理由 / 达到 rounds<=12 / 阶段包线用尽。

## Required planning files

`.planning/foundation-fast-suite-green-202612b/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 352 条分类表、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 分块运行器可用 → `python scripts/dev/run_fast_suite.py --dry-run` → 退出码 0 且输出块数与总测试数。
2. #2865 → 两个既有测试在本机 `QT_QPA_PLATFORM=offscreen ctest -R 'test_platform7_library|test_sar_radiometric_state' -j1` → 100% passed（测试文件若被开放 PR 占用则以该 PR 合入后的版本为准，并记录依赖）；新增的回归用例 → `ctest -R '_wave7_' -j1` → 100% passed。
3. 夹具迁移 → #2743 列出的 fixture-path 与 source-root-env 对应测试定向复跑全绿（命令与计数写入 EVIDENCE.md）。
4. 收尾全量快速套件 → EVIDENCE.md `FAST_SUITE` 节含 passed / failed / skipped / Not Run 四个计数、总耗时与逐块日志路径；failed = 0，或剩余每条在 PR_BODY 的「不可本机处置」或「deferred-owned-by」表中有类别、命令与理由。
5. 跳过不掩盖失败 → `git diff origin/master -- tests` 中新增的跳过逻辑逐条在 BASELINE.md 有环境条件说明；以"历史失败"为条件的跳过数 = 0。
6. PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出四张表（分类清偿、不可本机处置、deferred-owned-by、范围外发现）；`git diff --name-only origin/master -- .github` → 无输出。
7. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-fast-suite-green-202612b/REVIEW_LOG.md` → 0。
8. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-fast-suite-green-202612b/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-fast-suite-green-202612b -b zcode/foundation-fast-suite-green-202612b origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-fast-suite-green-202612b/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/foundation-fast-suite-green-202612b`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-fast-suite-green-202612b --title "test: 全量快速套件 352 条失败清偿 + 上游回归（#2865）+ 本地分块运行器" --body-file .planning/foundation-fast-suite-green-202612b/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、清偿现状、失败步骤原文、退出码），向用户报告后停止。
