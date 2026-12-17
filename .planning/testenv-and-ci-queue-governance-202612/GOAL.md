# GOAL — 06 · 测试环境与 CI 队列治理：工作流并发与路径过滤 · 队列报表 · 受管 env 预置 · 抖动监视

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/testenv-and-ci-queue-governance-202612` (worktree `../exp-rs-testenv-and-ci-queue-governance-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. Local build/test evidence only — never block on, trigger, or cite online CI（本 track 修改 CI 工作流文件，但验证证据全部来自本机运行同一命令与对既有运行的只读统计；不触发任何 workflow）.
> **Write scope:** `.github/workflows/**`（仅 `concurrency`、`paths`/`paths-ignore`、超时与 job 依赖）；`scripts/ci/**`（新：`queue_report.py`、`flake_watch.ps1`、`prepare_managed_env.{ps1,sh}`、`audit_labels.py`）；`tests/CMakeLists.txt`（仅 LABELS 行）；`cmake/**` 中与测试注册相关的辅助模块（仅新增）；`docs/ci/queue-governance.md`（新）、`CHANGELOG.md`；`.planning/testenv-and-ci-queue-governance-202612/`
> **Read-only:** `src/**`；`cmake/SicnuTestEnv.cmake`（→ 04）；`tests/**` 的用例正文；`CMakePresets.json`
> **Baseline captured:** 2026-12-16 · `origin/master` = `239ce0303` · open PRs 0 · 12-16 主干 5 次 push 的三条工作流运行全部排队无结论

## Mission

两件基础设施问题在 12-16 同时暴露：

**CI 队列**：账号级执行器实际约 1 个并发，而 12-16 14:01–14:20 的 5 次主干 push 让三条工作流（Autonomous Platform CI / Python Runtime Package / Pi Runtime Package）各排了 5 个运行，全部无结论（`gh run list --branch master --event push --limit 5`）；同日合入了约 80 个 `devin/*` 小 PR，每个 PR 又各排 3 条运行。主干上最后一次完整通过的流水线停在 12-03（上一波基础 track 的记录）。工作流文件里没有 `concurrency`、`paths` 过滤（Phase 0 以 `ls .github/workflows` + 逐文件核对为准）：Python/Pi Runtime Package 在只改 `src/**` 的 push 上也会排队，PR 分支的旧运行不会被新 push 取消。

**测试环境**：`cmake/SicnuTestEnv.cmake` 把 `SICNU_PYTHON_EXECUTABLE` 钉死（#730，04 负责解除），受管 env root 没有预置脚本，导致打包运行时无法经 ctest 验证；历史上反复抖动的测试家族（工作流崩溃恢复、Task Center 取消、JobEngine 退出、plugin-host 崩溃恢复）没有常设的重复运行工具，每次都靠人工 `--repeat until-fail`。

做完之后：三条工作流具备 `concurrency`（PR 分支 `cancel-in-progress: true`；主干按工作流分组、保留最新 pending）与路径过滤（Runtime Package 仅在其输入变化时触发）；`scripts/ci/queue_report.py` 用 gh API 输出最近 7 天的排队时长 / 运行时长 / 取消数报表（只读）；`scripts/ci/prepare_managed_env.{ps1,sh}` 一键预置受管 env root（供 04 与本地 ctest 使用）；`scripts/ci/flake_watch.ps1` 对固定家族做 N 轮重复并记录 RSS 与首失败原文；`scripts/ci/audit_labels.py` 审计 `tier=platform` 标签覆盖并输出缺口；文档 `docs/ci/queue-governance.md`。本机证据：`queue_report.py` 对既有运行输出报表、`flake_watch.ps1` 对两个家族各 10 轮、`audit_labels.py` 退出码 0。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 239ce0303..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` D-020/D-028、`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 中 build-ci 相关段落、`docs/agents/goal-template.md`；`.planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md`（R1 根因：#3656 堆损坏的排水修复——抖动监视的首选家族）。
5. 工作流盘点写入 BASELINE.md：`ls .github/workflows`；每个文件的 `on`（触发/分支/路径）、`concurrency`、`timeout-minutes`、job 依赖、`ENABLE_TESTS`；`gh run list --limit 30 --json name,status,conclusion,createdAt,startedAt,updatedAt` 统计排队时长（`startedAt − createdAt`）分布。
6. 测试标签盘点：`ctest -N -L tier=platform`（或 `ctest --show-only=json-v1`）列出带标签测试；`tests/CMakeLists.txt` 中 `LABELS` 的写法；记入 BASELINE.md。
7. 落盘 `.planning/testenv-and-ci-queue-governance-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/testenv-and-ci-queue-governance-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算排队时长分布与工作流盘点表；输出与开放 PR 的重叠）；#2 = Phase 6 对抗审查（YAML 语义：`cancel-in-progress` 是否会取消主干必需运行；路径过滤是否会让依赖 Runtime Package 的发布流程漏跑；脚本是否可能写入用户目录或泄漏 token）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions as a pass/fail gate. Local evidence only → `.planning/testenv-and-ci-queue-governance-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed. 读取既有运行的元数据做统计允许。
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`) to build the flake-watch 所需测试目标；record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. `flake_watch` 串行运行（`-j1`），不与编译并行。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 抖动家族首失败原文的归因记录格式 | 3 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：`concurrency.group` 命名 `<workflow-file>-<branch|pr>`；Runtime Package 的路径过滤输入集 = `pi/**`、`scripts/prepare_*`、`cmake/**`、对应 workflow 文件与 `data/tools/**`（Phase 0 按 workflow 实际读取的路径修正并记 DECISIONS.md）；队列报表字段 = 工作流 · 分支 · 排队时长 · 运行时长 · 结论 · 是否被取代。
2. **失败项处置**：`queue_report.py` 取不到 `startedAt`（仍在排队）→ 计入 `queued` 列；`flake_watch` 某家族 10 轮内失败 → 记录首失败原文与轮次，不修测试（归 01）；标签审计发现缺口 → 列表输出，不改测试（只允许在 `tests/CMakeLists.txt` 补标签）。
3. **命名/编号**：脚本 `scripts/ci/queue_report.py`（`--days 7 --json`）、`scripts/ci/flake_watch.ps1`（`-Family <regex> -Rounds N -Out <dir>`）、`scripts/ci/prepare_managed_env.{ps1,sh}`、`scripts/ci/audit_labels.py`；文档 `docs/ci/queue-governance.md`。
4. **资源与超时**：`flake_watch` 单轮 ≤ 10 分钟、总时长 ≤ 90 分钟；队列报表单次 ≤ 2 分钟（API 分页 ≤ 5 页）；env 预置 ≤ 15 分钟。
5. **对外动作**：禁止 `gh workflow run` / 任何触发；`gh api` 只读；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步；不写入用户级目录（env root 位于 worktree 内的 `build-managed/`）。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；`SicnuTestEnv.cmake` 交 04。
7. **依赖新增**：不新增 CI action（只用仓库已有的 action）；脚本只用 Python 标准库与 PowerShell 内置模块。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 12-16 主干 5 次 push 的运行全部排队无结论 | `gh run list --branch master --event push --limit 5`（三条工作流各 5 条，`conclusion` 为空：14:01–14:20 的 `7d26c334`、`50288e78`、`e7a3f981`、`239ce030`、`1d902781`） |
| 同日合入约 80 个小 PR，每个各排 3 条运行 | `gh pr list --state merged` 12-16 的 `devin/*` PR（#2433–#2512）与对应的 `pull_request` 运行 |
| 主干最后一次完整通过停在 12-03 | `.planning/foundation-ci-green-and-new-code-review-202612/PR_BODY.md`："主干最后一次全绿是 12-03（run 47032931463 @ 259ec4bf）" |
| 执行器实际约 1 个并发 | 本机历史观测（2026-12-13）：账号级共用执行器，多仓排队数小时 |
| 受管 env root 无预置；#730 钉值 | `.planning/pi-p4-p5-execution-and-default-flip/PR_BODY.md`："受管 env root 未预准备"；`cmake/SicnuTestEnv.cmake:174,262` |
| 抖动家族先例 | 同 PR_BODY R1：`Classification Task Center keeps cancellation running until its worker exits` 5 断言全过后堆损坏；修复用 `waitUntilIdleForTests()` 排水 |
| 工作流文件现状 | Phase 0 以 `ls .github/workflows` 与逐文件核对为准（本机 rg 对该目录的 glob 失败，未取得结论） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 工作流并发与过滤 | 三条工作流的 `concurrency`（PR 取消旧运行；主干保留最新 pending）与路径过滤（Runtime Package）；超时与 job 依赖核对表 |
| B | 队列报表 | `queue_report.py`：最近 7 天排队/运行时长分布、被取代运行数、按工作流汇总；本机运行输出进 EVIDENCE.md |
| C | 受管 env 预置 | `prepare_managed_env.{ps1,sh}`：按既有准备脚本备齐 Node/Python/Pi stage 到 `build-managed/`；幂等；供 04 与本地 ctest 使用 |
| D | 抖动监视与标签审计 | `flake_watch.ps1`（两家族 × 10 轮，RSS 与首失败原文）；`audit_labels.py`（`tier=platform` 覆盖缺口）；`docs/ci/queue-governance.md` |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 工作流/标签盘点 + 排队分布 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A：并发与过滤 | 50 |
| 2 | 工作包 B：队列报表 | 48 |
| 3 | 工作包 C：受管 env 预置 | 46 |
| 4 | 工作包 D：抖动监视与标签审计 | 44 |
| 5 | 文档 + 认证 | 38 |
| 6 | 交叉复核（3 只读子代理） | 24 |
| 7 | 复核发现修复 | 18 |
| 8 | Rebase + docs 同步 + PR | 14 |

## Required planning files

`.planning/testenv-and-ci-queue-governance-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含工作流盘点表、排队分布表、标签清单）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 并发与过滤落地 → `rg -n 'concurrency:' .github/workflows` → ≥ 3 命中；`rg -n 'cancel-in-progress' .github/workflows` → ≥ 3 命中；Runtime Package 两个 workflow 文件含 `paths:`（EVIDENCE.md 记录命中行）。
2. YAML 可解析 → `python -c "import glob,yaml; [yaml.safe_load(open(f,encoding='utf-8')) for f in glob.glob('.github/workflows/*.yml')+glob.glob('.github/workflows/*.yaml')]; print('ok')"` → `ok`（PyYAML 缺失时记 `not-executed` 并改用 `ruby -ryaml` 或 `actionlint` 若本机可用）。
3. 队列报表可运行 → `python scripts/ci/queue_report.py --days 7 --json` → 退出码 0，输出含 `queued`、`cancelled`、`completed` 三类计数；文本表粘入 EVIDENCE.md。
4. env 预置幂等 → `pwsh scripts/ci/prepare_managed_env.ps1 -Root build-managed` 连续两次 → 均退出码 0，第二次输出 `unchanged`。
5. 抖动监视 → `pwsh scripts/ci/flake_watch.ps1 -Family 'test_workflow_crash_recovery_r4|Classification Task Center' -Rounds 10` → 退出码 0（无失败）或 2（有失败，附首失败原文）；结果写入 EVIDENCE.md。
6. 标签审计 → `python scripts/ci/audit_labels.py --json` → 退出码 0，输出 `labeled=<n>` 与 `missing=<m>`。
7. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/testenv-and-ci-queue-governance-202612/REVIEW_LOG.md` → 0。
8. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/testenv-and-ci-queue-governance-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-testenv-and-ci-queue-governance-202612 -b zcode/testenv-and-ci-queue-governance-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/testenv-and-ci-queue-governance-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Completion gate 执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/testenv-and-ci-queue-governance-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/testenv-and-ci-queue-governance-202612 --title "ci: 工作流并发与路径过滤、队列报表、受管 env 预置与抖动监视" --body-file .planning/testenv-and-ci-queue-governance-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
