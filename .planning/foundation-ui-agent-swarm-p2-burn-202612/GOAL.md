# GOAL — 01 · 基础完善：12-08 UI/agent 专项审查残余清偿 · result_lattice 系统性修法 · sleep/ACP/陈旧依赖收口（goal-loop）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/foundation-ui-agent-swarm-p2-burn-202612` (worktree `../exp-rs-foundation-ui-agent-swarm-p2-burn-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner burn-down loop. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/app/**`、`src/agent/**`、`src/gui/**`（仅 12-08 审查条目所在文件；排除 `src/agent/runtime/pi_*`、`conversation_checkpoint_store.*` → 03/04；排除 `src/agent/mcp_server.cpp` 的 `resources/*` 分支 → 05；排除通知中心/诊断包新文件 → 02）；`src/verification/**`、`src/verify/**`、`src/agent_loop/**`（#2319 接入点）；`src/agent/harness/{harness_verification,lab_grader_kernels}.*`（#2319 两个残余校验器）；`src/agent/CMakeLists.txt`（仅 :294-301 陈旧 `CMAKE_CONFIGURE_DEPENDS`）；`tests/**`；`.planning/foundation-ui-agent-swarm-p2-burn-202612/`
> **Read-only:** `pi/**`（→ 03/05）；`cmake/SicnuTestEnv.cmake`（→ 04）；`.github/workflows/**`（→ 06）；`src/core`、`src/geospatial`（QGIS 衍生层与 Qt-free 基座；条目落在其中 → `deferred-core-geospatial`）；`.planning/<其它 track>/**`
> **Baseline captured:** 2026-12-16 · `origin/master` = `239ce0303` · open PRs 0 · 30 open issues（28 条 swarm 汇总 + #2319 + #1751）

## Mission

2026-12-08 对 UI 与 AI agent 做了一次专项审查（`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md`，基线 master `54460431`）：435,165 行、686 条发现，复核后 P0 2 / P1 39 / P2 158 / P3 481，拆成 54 个 issue（#2269–#2322）。此后一周，P0/P1 的 41 个 issue 与 7 个系统性修法中的 6 个（#2315–#2318、#2320、#2321）已被 `fix/issues-23xx` 系列 PR 关闭；仍开放的是 5 个 P2/P3 汇总 issue——UI #2310（250 条）、横切 UI #2311（49）、AG #2312（193）、横切 AG #2313（42）、agent 支撑环 #2314（105），合计 639 条，其中 P2 158 条——以及系统性修法 #2319（"抽出共享的 result_lattice：空 → Indeterminate、fail 占优、未知 → Indeterminate 只写一次"：`harness_verification` 与 `lab_grader_kernels` 两个自带结构校验器仍会在证据缺失时让检查项静默消失，全仓有 ≥ 6 套并列的三值判定体系）。

上一波基础 track 还留下三件小事：sleep→直接断言扫描从 128 清到 67（`scan_sleep_assert.py`），其中约 65 对正向 pair 仍在；`governance_tools / outputs_commands / mcp_resources` 的 string→path ACP 转换未统一；`src/agent/CMakeLists.txt:294-301` 的 `CMAKE_CONFIGURE_DEPENDS` 仍指向已删除的 `vendor/pi/runtime.lock.json`、`vendor/node/runtime.lock.json`。

做完之后：#2319 落地为 header-only `sicnu::result_lattice`（空 → Indeterminate、fail 占优、未知 → Indeterminate，每个评分内核执行"vacuous check 拒绝"），≥ 6 套判定体系接入并各自有回归用例；五个汇总 issue 的 P2 处置 ≥ 70 条（每条 fixed 配失败→通过用例）；sleep 正向 pair 67 → ≤ 37；ACP 转换统一为一处助手；陈旧 configure-depends 清除。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 239ce0303..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`；当前为 0 个，但启动时可能已变化）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 全文（结论节、修复优先级三批）、`findings_verified.tsv`（P2 行逐条列入 BASELINE.md 表：编号 · 轨迹 · 文件:行 · 一句话）、`prior_status.tsv`（已被处理的不重复）；`review/PROMPT_DEFECTS.md` Part II；`docs/agents/goal-template.md`。
5. issue 正文：`gh issue view 2310/2311/2312/2313/2314/2319`（P2/P3 清单在 gist 附件，取不到时以 `findings_verified.tsv` 为准）；`gh issue view 1751`。
6. 既有判定体系盘点：`rg -n 'Indeterminate|indeterminate' src/verification src/verify src/agent_loop src/agent/harness src/agent/lab_grader_kernels.cpp | head -80`，列出各套入口，写入 BASELINE.md。
7. 落盘 `.planning/foundation-ui-agent-swarm-p2-burn-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-ui-agent-swarm-p2-burn-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对 P2 清单与已处理状态；输出与开放 PR 的重叠）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：生命周期、线程、整数精度、错误类型；#2319 接入是否改变既有判定语义）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/foundation-ui-agent-swarm-p2-burn-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条 P2 先复现、定位根因，再改 | R1–R9 |
| `.agents/skills/tdd/SKILL.md` | 先写失败用例再改实现；sleep 替换前后跑同一断言 | R1–R10 |
| `.agents/skills/codebase-design/SKILL.md` | `result_lattice` 作为深 seam：各模块只保留 wire 拼写映射 | R1 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R9, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：P2 条目以 `findings_verified.tsv` 的 P2 行为唯一清单（issue gist 附件为辅）；已关闭 issue 中的条目只在 `prior_status.tsv` 标 `fixed` 时跳过；sleep 清单以 `scripts/test_hygiene/scan_sleep_assert.py --json` 输出为准。
2. **失败项处置**：单条无法复现 → 记录最小复现尝试，标 `not-reproduced`；条目落在只读层或其它 track 写范围 → `deferred-<scope>`；#2319 接入某套判定体系会改变既有 wire 拼写 → 不接入该套，记 DECISIONS.md 并在 PR_BODY 列出；sleep 替换后不稳定 → 回退该处，标 `needs-product-fix`。
3. **命名/编号**：`src/verification/result_lattice.h`（header-only，命名空间 `sicnu`）；新增测试 `tests/test_<module>_wave4_<topic>.cpp`（CTest 同名）；不新增 ADR（若 #2319 需要记录决策，用 `docs/adr/0212-result-lattice.md`，Phase 0 以 `ls docs/adr` 复核撞号则顺延）。
4. **资源与超时**：单条 P2 的编译 + 定向测试 ≤ 25 分钟；单文件 sleep 替换 ≤ 20 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 7 步；不触发 workflow；不在 issue 下评论；不改写其它 track 的 `.planning/` 历史文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 12-08 专项审查规模与拆分 | `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md`：686 条（P0 2 / P1 39 / P2 158 / P3 481）；issues #2269–#2322；P2/P3 汇总 #2310–#2314 |
| 仍开放的审查 issue | `gh issue list --state open` → 30 个：28 条 swarm 汇总（含 #2310–#2314）+ #2319 + #1751；非 swarm 标题仅 #2319、#1751 |
| #2319 内容 | issue 正文："证据收集不到 → 检查项静默消失 → 结论仍是 PASS … `harness_verification`（X-AG-04-F01）与 `lab_grader_kernels`（X-AG-04-F02）… ≥6 套并列的判定体系 … 抽成 header-only `result_lattice.h`" |
| sleep 现状 | `.planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md`："`scan_sleep_assert.py` 基线 128 → 67"；#1751 仍开放 |
| 陈旧 configure-depends | `src/agent/CMakeLists.txt:294-301` → `vendor/pi/runtime.lock.json`、`vendor/node/runtime.lock.json` |
| ACP 未统一 | 同 PR_BODY 剩余清单 OUT_OF_SCOPE："governance_tools/outputs_commands/mcp_resources 的 string→path ACP 统一" |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | #2319 result_lattice | header-only 聚合 + vacuous check 拒绝；≥ 6 套判定体系接入；两个残余校验器修复；回归用例 |
| B（R2–R9） | 汇总 issue P2 清偿 | 轨迹顺序 UI #2310 → 横切 UI #2311 → AG #2312 → 横切 AG #2313 → 支撑环 #2314；每轮 ≤ 10 条；每条 fixed 配回归用例 |
| C（R10） | 收口 | sleep 正向 pair 67 → ≤ 37；ACP 转换统一助手；陈旧 configure-depends 清除 |
| D | 处置总表 | PR_BODY.md：#2319 接入表 + P2 处置表 + sleep 对照 + 剩余清单 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + P2 清单落盘 + 判定体系盘点 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R10，每轮 27） | 内循环：R1 #2319；R2–R9 P2 清偿；R10 收口 | 270 |
| 5 | 测试 + 文档（CHANGELOG、按需 ADR）+ 认证 | 30 |
| 6 | 交叉复核（3 只读子代理） | 16 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 10 |

内循环协议（每轮）：① 取本轮条目 → ② 复现/审查并记录 → ③ 写失败用例 → ④ 最小修复 → ⑤ `ctest -R <family> -j1` → ⑥ commit（`fix(<module>): <issue#> <一句话>`）→ ⑦ 更新 EVIDENCE.md 轮次表。循环出口：A–C 完成 / 达到 rounds<=10 / 阶段包线用尽。

## Required planning files

`.planning/foundation-ui-agent-swarm-p2-burn-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 P2 表、判定体系盘点表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. #2319 落地 → `test -f src/verification/result_lattice.h` → exit 0；`rg -l 'result_lattice' src/verification src/verify src/agent_loop src/agent/harness src/agent/lab_grader_kernels.cpp` → ≥ 6 文件；对应测试 `ctest -R 'lattice|harness_verification|lab_grader' -j1` → 100% passed。
2. P2 处置 ≥ 70 条且每条有且仅有一个状态 → `grep -cE '^\| P2 \|' .planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md` ≥ 70；`open` 状态行数 = 0。
3. sleep 正向 pair ≤ 37 → `python scripts/test_hygiene/scan_sleep_assert.py --root . --json` 的正向 pair 计数 ≤ 37（负向 oracle 与 deadline 循环不计）。
4. 陈旧依赖清除 → `rg -n 'runtime.lock.json' src/agent/CMakeLists.txt` → 0 命中；`cmake --preset dev-default` → 退出码 0。
5. ACP 统一 → 三处调用点改为同一助手 → `rg -n 'toLocalPath|toNativePath|ACP' src/agent/spatial_tools/governance_tools.cpp src/cli/outputs_commands.cpp src/agent/mcp_resources.cpp` 的命中均为同一助手名（EVIDENCE.md 记录）。
6. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-ui-agent-swarm-p2-burn-202612/REVIEW_LOG.md` → 0。
7. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-ui-agent-swarm-p2-burn-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-ui-agent-swarm-p2-burn-202612 -b zcode/foundation-ui-agent-swarm-p2-burn-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-ui-agent-swarm-p2-burn-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase / 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/foundation-ui-agent-swarm-p2-burn-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/foundation-ui-agent-swarm-p2-burn-202612 --title "fix: 12-08 UI/agent 专项审查 P2 清偿 + 共享 result_lattice（#2319）+ sleep/ACP/陈旧依赖收口" --body-file .planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
