# GOAL — 01 · 基础完善：主干 CI 转绿 · 未编译修复的回归验证 · 第四波遗留清偿 · 全量快速套件复跑（goal-loop）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/foundation-main-green-and-wave4-debt-202612` (worktree `../exp-rs-foundation-main-green-and-wave4-debt-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. Local build/test evidence only — never block on, trigger, or cite online CI（读取既有运行日志作为失败线索允许）.
> **Write scope:** `tests/**`（含 `test_obia_integration.cpp`、`test_r14_D_vector_edit_honesty`、`tests/test_r22_infra_bundle_guard.sh`）；`src/**` 中 #2714–#2738 修复所在文件与第四波 deferred 条目所在文件（排除 `src/agent/runtime/pi_*`、`src/agent/mcp_server.cpp` 的 `resources/*` 分支、`src/agent/agent_copilot_dock_widget.*` → 03/04/05；排除 `src/app` 的自动保存/崩溃恢复/起始页/运行历史新文件 → 02/04）；`scripts/ci/**`（仅本 track 新增的回归脚本）；`CHANGELOG.md`；`.planning/foundation-main-green-and-wave4-debt-202612/`
> **Read-only:** `pi/**`；`.github/workflows/**`（→ 06）；`cmake/SicnuTestEnv.cmake`（→ 03）；`src/core`、`src/gui`（QGIS 衍生层；条目落在其中 → `deferred-qgis-vendored`）；`.planning/<其它 track>/**`
> **Baseline captured:** 2026-12-20 · `origin/master` = `07758c42c`（2026-12-18）· open PRs 0 · open issues 0

## Mission

主干是红的，而且红在编译期。`origin/master` @ `07758c42c` 的 push 运行 `50308062127`（"SICNU GEO RS - Autonomous Platform CI"）：

- Tier 1 - Fast Required (Linux GCC) 在 **Compile Core & Test Targets** 步骤失败：`tests/test_obia_integration.cpp:45:39: error: invalid conversion from 'const double*' to 'double*' [-fpermissive]`（该文件第 44 行把 `const double geoTransform[6]` 传给接收 `double*` 的 `GDALSetGeoTransform`；MSVC 放行，GCC 拒绝）。后面的 Clang-Tidy、快速测试套件全部跳过。
- Tier 2 - Full Integration & Sanitizers 在 **Build Sanitizer Test Targets** 步骤以同一文件失败，ASan+UBSan 套件没有执行。
- macOS 作业构建通过，但 **Offline Bundle Guard Test (#1697)** 失败：`test_r22_infra_bundle_guard: FAIL: incremental: existing bundle content was deleted`（`tests/test_r22_infra_bundle_guard.sh:117`）。

结果是：主干测试套件自 12-03（上一次完整通过）以来没有任何一次完整结论，12-16 至 12-18 合入的约 280 个提交只经过各自的本地验证。其中 #2739（12-18 合入，50 文件 / +2006 −236，修复模块审查确认的 25 个缺陷 #2714–#2738）在 PR 正文里写明："本地 `build-dev` 没有可编译工程，这批回归测试还没有跑过"。

第四波还留下三类账：#2652 的 9 行 `deferred-<scope>`（写范围外）与 15 行 `deferred-followup`（设计/线程类）处置，以及基线既有悬挂——`test_r14_D_vector_edit_honesty` 的 2 个 W1b 用例（toggleEditing stop / saveEdits refused commit）以 300 s 超时挂起；#2646 的 4 条 justified P3（retention sink 在 GUI 进程无 dry-run 调用点、治理库同路径原地重建的重开探测等）。

做完之后：R1 修掉 GCC 编译错误并扫描同类写法，查清离线包守卫失败的根因；R2–R3 对 #2739 的 25 处修复逐一编译并跑回归（缺用例的补上 ≥ 10 条）；R4–R8 清偿第四波 deferred 条目并定位悬挂用例；R9 在宿主机上分块复跑全量快速套件并修复首批失败；R10 收口出表。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 07758c42c..origin/master` 粘入 BASELINE.md（为空也记录）。若主干已前进且编译错误已被他人修复，A 包改为"复核 + 同类写法扫描"，不得重复修改。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`；当前为 0 个，启动时复核）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. CI 失败证据：`gh run view 50308062127 --json jobs`；`gh run view --job 155254235623 --log-failed`、`--job 155254236138 --log-failed` 中检索 `error:` 与 `ninja: build stopped`；`gh api repos/WindWang2/exp-rs/actions/jobs/155254235741/logs` 中检索 `test_r22_infra_bundle_guard`；断言原文粘入 BASELINE.md。运行不可取时改取 `gh run list --workflow "SICNU GEO RS - Autonomous Platform CI" --branch master --event push --limit 5` 中最近一次非 cancelled 的失败运行。
5. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；第四波台账 `.planning/foundation-ui-agent-swarm-p2-burn-202612/{PR_BODY.md（"P2 处置总表"与"剩余清单 / 边界"）,BASELINE.md,EVIDENCE.md}`、`.planning/feature-notification-center-and-support-bundle/{PR_BODY.md,REVIEW_LOG.md}`。
6. #2739 盘点：`git show --stat 07758c42c^2` 列出 50 个文件；对 #2714–#2738 每个问题建立一行（问题号 · 修复文件 · 对应测试是否存在 · 命令），写入 BASELINE.md。
7. 落盘 `.planning/foundation-main-green-and-wave4-debt-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-main-green-and-wave4-debt-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对编译错误同类写法、#2739 清单与第四波 deferred 清单；输出与开放 PR 的重叠）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：生命周期、线程、整数精度、错误类型；修复是否弱化 oracle）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions as a pass/fail gate. Local evidence only → `.planning/foundation-main-green-and-wave4-debt-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；全量复跑按家族分块、每块 `-j1`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 离线包守卫失败归因；#2739 修复的回归失败归因；悬挂用例根因 | R1–R9 |
| `.agents/skills/tdd/SKILL.md` | 缺回归用例的修复先写用例；每条修复先红后绿 | R1–R10 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R9, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：编译错误以 Phase 0 抓取的断言原文为准；#2739 清单以其 PR 正文与 `git show --stat 07758c42c^2` 为准；第四波 deferred 条目以 #2652 PR_BODY 处置表为准。
2. **失败项处置**：#2739 某处修复的回归用例不存在 → 补写一条最小用例；修复本身有误 → 按原问题意图改正并记 DECISIONS.md；deferred 条目需要重设计（网络/线程模型）→ 标 `wontfix-needs-design` 并写明依据；条目落在只读层 → `deferred-qgis-vendored`。
3. **命名/编号**：新增测试 `tests/test_<module>_wave5_<topic>.cpp`（CTest 同名）；回归脚本 `scripts/ci/compile_changed_guard.sh`（仅 GCC 宿主使用的同类写法扫描）；不新增 ADR。
4. **资源与超时**：单个测试目标的编译 + 定向测试 ≤ 25 分钟；全量复跑单块 ≤ 40 分钟、累计 ≤ 3 小时；悬挂用例单次复现 ≤ 15 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 7 步；不触发 workflow；不在 issue 下评论；不改写其它 track 的 `.planning/` 历史文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；CI 工作流改动交 06。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 主干 CI 红：Tier 1 编译步骤失败 | `gh run view 50308062127 --json jobs` → `Tier 1 - Fast Required (Linux GCC)` failure；`gh api .../jobs/155254235623` 的 steps → `Compile Core & Test Targets` failure，其后步骤 skipped；日志 `tests/test_obia_integration.cpp:45:39: error: invalid conversion from 'const double*' to 'double*' [-fpermissive]` |
| 同一文件使 Tier 2 失败 | steps → `Build Sanitizer Test Targets` failure；`Execute Sanitizer CTest Suite (ASan + UBSan)` skipped |
| macOS 离线包守卫失败 | `Tier 3 - macOS Clang Configure & Build Seam` failure；steps → `Offline Bundle Guard Test (#1697)` failure；日志 `test_r22_infra_bundle_guard: FAIL: incremental: existing bundle content was deleted`（`tests/test_r22_infra_bundle_guard.sh:117`） |
| 错误写法仍在 HEAD | `git show origin/master:tests/test_obia_integration.cpp` 第 44 行 `const double geoTransform[6] = {…}` 传给 `GDALSetGeoTransform` |
| #2739 未经编译即合入 | PR #2739 正文："本地 `build-dev` 没有可编译工程，这批回归测试还没有跑过"；`git show --stat 07758c42c^2` → 50 files changed, 2006 insertions(+), 236 deletions(-) |
| #2652 遗留 | `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`：`deferred-<scope>` 9 行、`deferred-followup` 15 行；`test_r14_D_vector_edit_honesty` 2 个 W1b 用例 300 s 超时挂起 |
| #2646 遗留 | `.planning/feature-notification-center-and-support-bundle/PR_BODY.md` "Review"：justified P3 —— retention sink 在 GUI 进程无 dry-run 调用点、治理库同路径原地重建的重开探测、`beforeMs` 预留泛化等 |
| 主干测试套件长期无结论 | `.planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md`："主干最后一次全绿是 12-03（run 47032931463 @ 259ec4bf）" |
| 开放 PR / issue 均为 0 | `gh pr list --state open`、`gh issue list --state open` → 空 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 编译与守卫转绿 | 修复 `test_obia_integration.cpp` 并扫描 `tests/` 中同类写法；受影响测试目标在本机编译通过；离线包守卫根因与修复；`sh tests/test_r22_infra_bundle_guard.sh --repo-root .` 通过 |
| B（R2–R3） | #2739 回归验证 | 25 行验证表（问题号 · 命令 · 退出码）；缺用例的修复补 ≥ 10 条回归用例；修复有误的改正 |
| C（R4–R8） | 第四波 deferred 清偿 | 24 行逐条处置（fixed / already-fixed / not-reproduced / wontfix-needs-design / deferred-qgis-vendored）；悬挂用例根因与修复 |
| D（R9） | 全量快速套件复跑 | 按家族分块运行快速套件（排除 SLOW、LONG_RUN 与 tier=platform 三个标签；命令见 Completion gate 第 6 条）；首批失败 ≤ 20 条修复；`FAST_SUITE` 节记录计数 |
| E（R10） | 收口 | PR_BODY.md：转绿说明 + 三张处置表 + 剩余清单；CHANGELOG |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + CI 证据抓取 + #2739 与 deferred 清单落盘 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R10，每轮 27） | 内循环：R1 转绿；R2–R3 #2739 验证；R4–R8 deferred 清偿；R9 全量复跑；R10 收口 | 270 |
| 5 | 测试 + 文档（CHANGELOG）+ 认证 | 30 |
| 6 | 交叉复核（3 只读子代理） | 16 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 10 |

内循环协议（每轮）：① 取本轮条目 → ② 复现并记录命令 → ③ 写失败用例 → ④ 最小修复 → ⑤ `ctest -R <family> -j1` → ⑥ commit（`fix(<module>): <issue#/文件> <一句话>`）→ ⑦ 更新 EVIDENCE.md 轮次表。循环出口：A–D 完成 / 达到 rounds<=10 / 阶段包线用尽。

## Required planning files

`.planning/foundation-main-green-and-wave4-debt-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 CI 证据、#2739 清单、deferred 清单）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 编译转绿 → 受影响测试目标 `cmake --build build-dev --target test_obia_integration -j2` → 退出码 0；同类写法扫描 → `rg -n 'GDALSetGeoTransform' tests` 的每个调用点实参均为非 const 数组（EVIDENCE.md 列出）。
2. 离线包守卫通过 → `sh tests/test_r22_infra_bundle_guard.sh --repo-root .` → 退出码 0；EVIDENCE.md 记录根因。
3. #2739 验证表完整 → `grep -cE '^\| 27[1-3][0-9] \|' .planning/foundation-main-green-and-wave4-debt-202612/PR_BODY.md` → 25；新增回归用例 → `ctest -R '_wave5_' -j1` → 100% passed。
4. deferred 处置 ≥ 24 行且 `open` 状态行数 = 0 → `grep -cE '^\| (fixed|already-fixed|not-reproduced|wontfix-needs-design|deferred-qgis-vendored) \|' .planning/foundation-main-green-and-wave4-debt-202612/PR_BODY.md` ≥ 24。
5. 悬挂用例收敛 → `QT_QPA_PLATFORM=offscreen ctest -R test_r14_D_vector_edit_honesty -j1 --timeout 120` → 100% passed，退出码 0（或 EVIDENCE.md 记录根因属产品侧且给出复现命令）。
6. 全量快速套件有结论 → 按家族分块运行 `QT_QPA_PLATFORM=offscreen ctest -LE "SLOW|LONG_RUN|tier=platform" -j1`；EVIDENCE.md `FAST_SUITE` 节含 passed / failed / Not Run 三个计数与总耗时。
7. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-main-green-and-wave4-debt-202612/REVIEW_LOG.md` → 0。
8. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-main-green-and-wave4-debt-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-main-green-and-wave4-debt-202612 -b zcode/foundation-main-green-and-wave4-debt-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-main-green-and-wave4-debt-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase / 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/foundation-main-green-and-wave4-debt-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/foundation-main-green-and-wave4-debt-202612 --title "fix: 主干 CI 转绿（GCC 编译与离线包守卫）+ #2739 回归验证 + 第四波遗留清偿 + 全量快速套件复跑" --body-file .planning/foundation-main-green-and-wave4-debt-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
