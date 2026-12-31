# GOAL — 03 · 基础完善：OCR 深审 P2/P3 清单 wave 2 —— 按模块分片的封闭清偿（engine · xcut · agent · app · vendored）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=12

> **Track branch:** `zcode/swarm-p2p3-wave2-202612` (worktree `../exp-rs-swarm-p2p3-wave2-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 这是一个**封闭清单**的循环：清单 = 五个汇总 issue（#2854 engine、#2860 xcut、#2855 agent、#2857 app、#2858 vendored）的 gist 清单中，**尚未被 wave 1 批次处置的条目**；每轮取一个模块分片里的 ≤ 24 条；**不跑全量快速套件**，只跑被改动条目对应的定向测试与被改模块的定向套件。
> **Write scope:** `src/**` 中清单条目"位置"列所指向、且属于本 track 分片的源文件（排除：`cmake/modules.json`、`cmake/SicnuDomains.cmake`、`cmake/SicnuFeatureFlags.cmake`、`src/**/CMakeLists.txt` → 01 与开放 PR #3002 / #3015；`src/operators/**` 与 `src/processing/**` 中被 #3002 的"WP C：116 个文件迁移 / 2 个接缝抽取"触及的 include 与接口声明 → #3002；`src/core`、`src/gui` 中属于 QGIS 上游原样的代码——本 track 只处理 `src/core` / `src/gui` 里**本地修改过的文件**中的条目，上游原样代码的条目标 `deferred-qgis-vendored`）；`tests/**`（清单条目对应的回归用例与 fixture；`tests/CMakeLists.txt` 只追加或修改本 track 触及测试的注册行，且带 `LABELS SLOW` 的分层规则须遵守）；`scripts/**` 中清单条目指向的脚本（排除 `scripts/local-gate.sh`、`tests/test_local_gate_semantics.sh` → 02；`scripts/dev/check_*.py`、`scripts/dev/modules.py` → 01）；`examples/plugins/**`、`docs/**` 中清单条目指向的文档；`data/**`（仅当条目根因是数据文件且修复 ≤ 40 行——派生数据一律经生成器再生成，不手改）；`docs/development/master-residuals.md`（追加 wave 2 的处置台账）；`.planning/swarm-p2p3-wave2-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #3002、#3015 改动的全部文件（Phase 0 取清单）；`pi/**`、`vendor/**`；`src/platform/**`、`src/verify_adapters/**`（→ #3002）；`src/agent/llm_settings_dialog.cpp`（→ 02）
> **Baseline captured:** 2026-12-28 · `origin/master` = `535b0b2ba`（2026-12-28）· open PRs 2（#3002、#3015）· 开放 issue 7（五个 P2/P3 汇总清单 #2854 / #2855 / #2857 / #2858 / #2860、索引 #2861，以及 #2859 测试清单——后者已在 #2880 清偿）

## Mission

OCR 全项目深审（索引 #2861）的 P0/P1 早已全部关闭；它留下的 **866 条 P2/P3**（engine 463、tests 191、xcut 125、app 28、vendored 26、agent 26、support 7）以汇总 issue 的形式开着，每条的完整清单在各自的 gist 附件里。测试清单（#2859，191 条）已由 #2880 清偿。今天，另一条线开始清剩下的七张清单——合入了 9 条 `swarm-fix-*-w1` 批次（#3004–#3008、#3010–#3012）：geospatial 26 条、processing 26 条、vendored 12 条、operators 12 条、tests-xcut 13 条、agent 11 条、app 18 条、scripts-build 13 条，**合计约 114 条**。

wave 1 的做法值得沿用：**每批一个模块、每批 4–26 条、每条一个处置状态**（fixed / already-fixed / wontfix / deferred），PR 正文是一张处置表而不是叙述。这个粒度被证明是可以产出的——9 条全部在一天内合入，没有一条烂尾。与之对照，此前两次写成"清偿整张清单"的 track 都没有产出。

剩余约 750 条里，本 track 认领**除 tests 之外的四张清单的下一批**：engine（#2854，463 条里 wave 1 只碰了 geospatial / processing / operators / scripts-build 的约 77 条）、xcut（#2860，125 条里 wave 1 处置约 58 条）、agent（#2855）、app（#2857）、vendored（#2858）。每轮取一个模块分片的 ≤ 24 条，按依赖方向从低层到高层推进。

做完之后：本 track 处置 ≥ 200 条（每轮 ≤ 24 条 × 12 轮的上限之内），每条有可核查的处置状态与证据；新增或修改的每条修复都有回归用例并在本机通过；处置台账写入 `docs/development/master-residuals.md`；PR 正文是一张可机器核对的处置表，使下一条 track 能从表中精确地续跑，而不用重新比对 gist 与 PR。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 535b0b2ba..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。#3002（100 文件）与 #3015（18 文件）的路径列入 `OWNED_BY_OPEN_PR` 表；清单条目的"位置"列若指向其中任一文件 → 该条 `deferred-owned-by-<PR#>`，不改。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. **清单落盘（本 track 最关键的一步）**：五张清单的 gist 分别是——engine `ba5f8ede1ded77145daa013bc413e4b4`、xcut `fa7bc478332fb9e67b071145d937569d`、agent `021c644055a64a13afd7325234153841`、app `7128f7c91ef103160b52861050eb98c6`；vendored 的 gist 地址从 `gh issue view 2858` 的正文取。用**带认证的** `gh api gists/<id>`（匿名访问 `api.github.com/gists` 每小时仅 60 次，今天已被耗尽过一次）读取 `files.*.content`，把原始字节按 UTF-8 解码后写入 `.planning/swarm-p2p3-wave2-202612/lists/<模块>.md`；解析成表：编号 · 级别 · 位置（文件:行）· 问题摘要。任一张取不到 → 用 `gh issue view <n> --comments` 里可能附带的清单替代，仍取不到则该模块不进入本 track 并记 DECISIONS.md。
5. **wave 1 已处置集合**：读 9 条 PR（#3004、#3005、#3006、#3007、#3008、#3010、#3011、#3012）正文的处置表，取出每条已处置的清单编号，写入 `.planning/swarm-p2p3-wave2-202612/lists/wave1-disposed.txt`；同时取 `gh pr list --state open --search "swarm" ` 与最近合入的同类 PR，防止与另一条线正在进行的 wave 2 撞车。本 track 的工作清单 = 五张清单 − wave 1 已处置集合 − `deferred-owned-by` 集合。
6. 分片划分写入 BASELINE.md：对工作清单按"位置列的顶级目录"聚合，按模块注册表的层次从低到高排列分片顺序（platform → foundation → engine → services → application → shell）；每片 ≤ 24 条；记录每片的条数与涉及的文件数。
7. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`.planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md`（#2880，191 条测试清单的处置范式与"wontfix-with-reason"的既有裁决）；wave 1 任一 PR 的正文（处置表格式）。
8. 本机基线：对本 track 首个分片涉及的测试目标做一次定向运行（`-j1 --timeout 600`），记录通过 / 失败状态——清单里的"问题"与本机的"失败"是两件事，都要有记录。
9. 落盘 `.planning/swarm-p2p3-wave2-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable）

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/swarm-p2p3-wave2-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未处置的分片与条数。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对五张清单的解析结果、wave 1 已处置集合与分片划分）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：修复是否改变既有数值结果或对外契约；"防御性校验"是否把合法输入也拒绝；修复是否引入新的生命周期或线程问题；wontfix 的理由是否成立）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则——尤其"外科手术式修改"与"不做无关重构"——+ 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/swarm-p2p3-wave2-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 每轮只构建该轮改动影响的测试目标。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**；收尾运行 `bash scripts/local-gate.sh --fast`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条先按"位置 + 摘要"复现，再判定是产品缺陷、测试缺陷还是清单描述过期 | R1–R11 |
| `.agents/skills/tdd/SKILL.md` | 产品缺陷修复先写失败用例 | R1–R12 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R11, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（`tests/CMakeLists.txt`、`.gitignore`、`CHANGELOG.md` 为公共文件） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：清单以五张 gist 的解析表（落盘于 `.planning/.../lists/`）为准；行号在 `origin/master` 上过期时按符号名重定位；处置状态 ∈ {fixed, fixed-test, already-fixed, not-reproduced, wontfix-with-reason, deferred-owned-by-<PR#>, deferred-qgis-vendored, needs-product-track}；每行必须带证据指针（用例名或复现命令）。
2. **失败项处置**：清单描述的问题在当前主干上已不存在（被其它 PR 顺带修掉）→ `already-fixed`，附 `git log -S` 或 `rg` 证据；本机不复现 → `not-reproduced`，附最小复现尝试；修复会改变既有数值结果或对外契约且无法判定哪一侧正确 → `needs-product-track` 并写明两种读法；条目要求的是重构而非缺陷修复（纯代码债）→ `wontfix-with-reason`，理由须具体到"风险大于收益"的依据；位置在开放 PR 的文件里 → `deferred-owned-by-<PR#>`；位置在 QGIS 上游原样代码里 → `deferred-qgis-vendored` 并给出补丁建议。
3. **命名/编号**：新增回归测试 `tests/test_<module>_w2_<编号后缀>.cpp`（CTest 同名；并入既有文件时用例名含清单编号）；每轮一个 commit（`fix(<module>): <清单编号区间> <一句话>`）；处置台账追加在 `docs/development/master-residuals.md`；不新增 ADR。
4. **资源与超时**：单条的复现 + 归因 + 修复 + 定向测试 ≤ 20 分钟；每轮 ≤ 24 条；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；访问 gist 用带认证的 `gh api`。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 七张 P2/P3 清单仍开放，tests 那张已清 | `gh issue list --state open` → #2854（engine 463）、#2855（agent 26）、#2857（app 28）、#2858（vendored 26）、#2860（xcut 125）、#2861（索引）；#2859（tests 191）与 #2856（support 7）已关闭 |
| wave 1 的九条批次今天合入 | `gh pr list --state merged`：#3004 geospatial 26 条、#3005 processing 26 条、#3006 vendored 12 条、#3007 operators 12 条、#3008 tests-xcut 13 条、#3010 agent 11 条、#3011 app 18 条、#3012 scripts-build 13 条（合计约 114 条，各批 4–26 条，全部在 2026-12-28 合入） |
| wave 1 的粒度可产出 | 同上：九条全部当天合入；对照 `.planning` 中此前两次"清偿整张清单"的 track 未产出 |
| 剩余约 750 条 | 866 − 191（tests）− 约 114（wave 1）≈ 560–750 条，取决于各批次与清单编号的重叠 |
| 清单的访问方式脆弱 | 五张清单的完整内容只在 gist 附件里；匿名访问 `api.github.com/gists` 每小时 60 次——本次分析中已触发 `HTTP Error 403: rate limit exceeded` |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → #3002（100 文件，其中"WP C：116 个文件迁移 / 2 个接缝抽取"集中在 `src/operators`、`src/processing`、`src/agent`）、#3015（18 文件，集中在 `cmake/`、`src/processing/CMakeLists.txt`、`src/app/CMakeLists.txt`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 清单落盘与分片 | 五张清单解析表、wave 1 已处置集合、工作清单、分片划分（每片 ≤ 24 条） |
| B（R2–R3） | 低层分片 | platform / foundation 层目录（`src/platform`、`src/data`、`src/runtime`、`src/sdk`、`src/geospatial` 等）的条目 |
| C（R4–R6） | engine 层分片 | `src/analysis`、`src/dataset`、`src/operators`（#3002 未触及的部分）、`src/scientific_state`、`src/preflight`、`src/planner` 等 |
| D（R7–R9） | services / application 层分片 | `src/workflow`、`src/experiment`、`src/study`、`src/help`、`src/agent`、`src/experiment_studio`、`src/teaching` 等 |
| E（R10–R11） | vendored 与 app 分片 | `src/core` / `src/gui` 中本地修改过的文件；`src/app`（#3015 未触及的部分） |
| F（R12） | 台账与收口 | `docs/development/master-residuals.md` 追加；PR_BODY 的处置表（可机器核对）与未处置分片表 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 五张清单落盘 + wave 1 已处置集合 + 分片划分 + GOAL/BASELINE 落盘 | 28 |
| 1–4（R1–R12，每轮 24） | 内循环：R1 清单与分片；R2–R3 低层；R4–R6 engine；R7–R9 services / application；R10–R11 vendored 与 app；R12 台账与收口 | 288 |
| 5 | 测试收口（全部被修改的测试目标定向复跑）+ 文档 | 16 |
| 6 | 交叉复核（3 只读子代理） | 12 |
| 7 | 复核发现修复 + Rebase + PR | 16 |

内循环协议（每轮）：① 从 BASELINE.md 分片表取一片（≤ 24 条）→ ② 逐条按位置与摘要复现并归因 → ③ 产品缺陷先写失败用例 → ④ 最小修复 → ⑤ 该条目对应的定向 `ctest -R <目标> -j1` → ⑥ commit → ⑦ 在 EVIDENCE.md 轮次表与台账中回填处置。循环出口：工作清单全部有处置 / 达到 rounds<=12 / 阶段包线用尽。

## Required planning files

`.planning/swarm-p2p3-wave2-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含分片表、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md` · `lists/`（五张清单的解析表与 `wave1-disposed.txt`）。

## Completion gate

1. 清单落盘完整 → `.planning/swarm-p2p3-wave2-202612/lists/` 下五张清单的解析表存在，各自条数与 issue 正文声明的数字一致（engine 463、xcut 125、agent 26、app 28、vendored 26）；`wave1-disposed.txt` 的条数等于九条 PR 正文处置表行数之和（数字与差异说明写入 EVIDENCE.md）。
2. 处置量 → PR_BODY 处置表中本 track 的行数 ≥ 200，每行有且仅有一个状态与一个证据指针；`open` 状态行数 = 0。
3. 修复有回归 → 凡状态为 `fixed` 的产品侧条目，至少对应一个新回归用例；`ctest -R '_w2_' -j1` → 100% passed（并入既有文件的用例按清单编号在 EVIDENCE.md 逐条列出运行结果）。
4. 被改模块的定向套件全绿 → 每个被改动模块在本 track 收尾时运行其定向套件（`ctest -R '<模块正则>' -j1`），结果逐模块写入 EVIDENCE.md；基线上已红的用例逐条标注归属。
5. 台账 → `docs/development/master-residuals.md` 含 wave 2 小节，覆盖处置表的全部行。
6. 不跑全量 → EVIDENCE.md 中不出现 `run_fast_suite.py` 的调用记录；所有验证均为定向测试。
7. 门禁与声明 → `bash scripts/local-gate.sh --fast` 的退出码与摘要写入 EVIDENCE.md（`translations` 步若因 4 条主干既有未翻译消息失败，附 `--skip translations` 的结果——该 4 条归 02）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master` 与 `OWNED_BY_OPEN_PR` 表无交集。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/swarm-p2p3-wave2-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/swarm-p2p3-wave2-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-swarm-p2p3-wave2-202612 -b zcode/swarm-p2p3-wave2-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/swarm-p2p3-wave2-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；#3002 与 #3015 合入后立即 rebase 并把对应条目从 `deferred-owned-by` 移回工作清单；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/swarm-p2p3-wave2-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/swarm-p2p3-wave2-202612 --title "fix: OCR 深审 P2/P3 清单 wave 2 —— engine / xcut / agent / app / vendored 分片清偿（封闭清单）" --body-file .planning/swarm-p2p3-wave2-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（五张清单全部取不到、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
