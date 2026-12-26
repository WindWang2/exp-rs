# GOAL — 05 · 基础完善：测试增量 P2/P3 清单清偿 · 176 条（#2859）（goal-loop）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=12

> **Track branch:** `zcode/foundation-test-debt-p2p3-burn-202612b` (worktree `../exp-rs-foundation-test-debt-p2p3-burn-202612b`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。**
> **Write scope:** `tests/**` 中被 OCR 深审「测试增量 P2/P3 清单」（issue #2859，gist `review-2026-12-23-p2p3-TE.md`）点名的测试文件（基线快照：191 条发现，分布在 177 个文件）；`tests/CMakeLists.txt`（仅本 track 触及测试的注册行）；`tests/support/**`（仅测试辅助；沿用已落地的可移植层 `tests/support/sicnu_test_portability.h`）；`cmake/SicnuTestEnv.cmake`（仅清单条目要求的环境注入）；`src/**` 中清单条目指向的产品缺陷（仅当修复 ≤ 40 行，且该文件不在其它并行 track 的写范围内——Phase 0 取清单）；`scripts/dev/import_review_list.py`（新：把 gist 清单转成本地表）；`.planning/foundation-test-debt-p2p3-burn-202612b/`
> **Read-only:** `.github/workflows/**`；`pi/**`、`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码；`data/**`、`docs/generated/**`、`docs/labs/**`（→ 04：派生数据再生成；清单条目若因派生数据漂移而失败，交 04 处理）；`src/platform/digest.*`、`src/verify/**`、`src/verification/**` 及摘要实现的调用方（→ 03）；`src/cli/cli_commands.cpp`、`src/app/main.cpp`、`pi/exp-rs-spatial.ts`、`pi/mcp_bridge.ts`（→ 01）；`src/experiment/benchmark_runner.*`、`src/dataset/**`、`src/operators/rs/rs_sar_terrain_*`、`src/gui/processing/qgsprocessingalgorithmdialogbase.cpp`（→ 02）
> **Baseline captured:** 2026-12-25 · `origin/master` = `33dbcba45`（2026-12-25）· open PRs 0 · open issues 10（含 #2859）

## Mission

OCR 全项目深审（索引 #2861）的 P0/P1 已全部关闭，剩下 866 条 P2/P3 以 7 个汇总 issue 的形式开着，没有任何 PR 触碰。其中「测试增量」清单（#2859，191 条：P2 122 / P3 69）有一个别的清单没有的特点：它**几乎全部落在 `tests/` 目录内**——191 条发现分布在 177 个测试文件上。测试债是全仓库最适合并行清偿的一类：不改产品代码、不与修复类工作抢文件、每条都能用一次本地运行验证。

这条 track 在第七波下发过一次（`foundation-test-debt-p2p3-burn-202612`），没有产出任何 PR 或分支——`gh pr list --state all --head zcode/foundation-test-debt-p2p3-burn-202612` 为空、远端无该分支。当时它的 Phase 0 要求先与 8 条开放 PR 的 323 个文件做让位比对，并因此把范围缩到 176 条；今天开放 PR 归零，这个限制不复存在，**191 条全部可动**。

这些发现的形态（取自清单开头）：生命周期类（如 `tests/test_adversarial_m5.cpp:143`）、夹具与断言强度类、超时与等待类、平台假设类。单个都不致命，合起来则让测试套件的可信度下降——"全量快速套件长期带着几百条失败而无人发现"（见 02）正是在这种土壤上出现的。

做完之后：191 条逐条有可核查处置（fixed + 该测试文件本地运行通过 / already-fixed / not-reproduced / wontfix-with-reason / deferred-owned-by-<track>）；`scripts/dev/import_review_list.py` 把 gist 清单转成本地表并可在处置表中回填；每个被修改的测试文件至少在本机运行一次并记录结果；凡修改断言的条目，都写明"原断言 / 新断言 / 依据"，测试所验证的行为不因清偿而减弱。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 33dbcba45..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；若启动时出现与本 track 重叠的 PR，重叠文件上的条目让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 清单来源：`gh issue view 2859` 取 gist 地址；下载 `review-2026-12-23-p2p3-TE.md`（gist ID `3ff53507fab567e555c938597b988744`；经 `https://api.github.com/gists/<id>` 的 JSON 读取 `files.*.content`，把原始字节按 UTF-8 解码——不要经本机控制台编码中转）。用 `scripts/dev/import_review_list.py` 解析成表：编号 · 级别 · 位置（文件:行）· 问题摘要；行号在 `origin/master` 上过期时按符号名重定位。
5. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 中测试相关结论（避免重复清偿已处理过的条目）；#1751 的既有裁决（负向 oracle 与 deadline 循环里的 sleep 保留——清单中涉及 sleep 的条目沿用这一裁决，见 `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「sleep 对照表」）。
6. 本机基线：对清单涉及的测试目标做一次定向运行（分批，每批 ≤ 40 个目标，`-j1 --timeout 600`），把当前通过 / 失败状态记入 BASELINE.md——清单里的"问题"与本机的"失败"是两件事，都要有记录；本机失败且根因是数据派生物漂移的条目交 04。
7. 落盘 `.planning/foundation-test-debt-p2p3-burn-202612b/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-test-debt-p2p3-burn-202612b/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对清单解析结果与本机基线）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：清偿是否弱化 oracle、是否把失败测试改成跳过、是否引入新的时序依赖、产品侧修复的生命周期与线程安全）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；每批定向运行 ≤ 40 个目标。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条发现先复现（测试自身的缺陷还是被测产品的缺陷）再改 | R2–R11 |
| `.agents/skills/tdd/SKILL.md` | 产品缺陷修复先写失败用例；修改断言前后比对 oracle 强度 | R2–R12 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R2–R11, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（`tests/CMakeLists.txt` 为公共文件） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：清单以 gist `review-2026-12-23-p2p3-TE.md` 为准（解析后的表存入 BASELINE.md）；已在本机基线中通过的测试也可能有清单指出的潜在缺陷——按清单处置，不以"当前通过"为由关闭；修改断言必须记录"原断言 / 新断言 / 依据"。
2. **失败项处置**：发现指向产品缺陷、修复 ≤ 40 行且文件不在其它并行 track 的写范围内 → 修复并配回归用例；否则 `deferred-owned-by-<track>` 或 `needs-product-track`；本机失败且根因是数据派生物漂移 → `deferred-owned-by-04`；发现描述的问题在本机不复现 → `not-reproduced`（附最小复现尝试）；发现与 #1751 的既有裁决冲突（要求删除负向 oracle 的 sleep）→ `wontfix-superseded-by-1751`。
3. **命名/编号**：清单导入脚本 `scripts/dev/import_review_list.py`；新增回归测试 `tests/test_<module>_te_p2p3_<编号后缀>.cpp`（CTest 同名；并入既有文件时用例名含清单编号，如 `TE-01-F02`）；不新增 ADR。
4. **资源与超时**：单条发现的复现 + 修复 + 定向测试 ≤ 20 分钟；每轮 ≤ 16 条；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；访问 gist 只读。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| P2/P3 清单规模与现状 | `gh issue list --state open` → #2854（engine 463 条）、#2855（agent 26 条）、#2856（support 7 条）、#2857（app 28 条）、#2858（vendored 26 条）、#2859（tests 191 条）、#2860（xcut 125 条），合计 866 条；今天合入的 13 条 PR 均未认领这些清单 |
| 测试增量清单几乎全部落在 tests/ | gist `3ff53507fab567e555c938597b988744`（`review-2026-12-23-p2p3-TE.md`）：191 行发现，位置列指向 177 个不同文件，其中 388 处引用在 `tests/` 下 |
| 第七波的同类 track 未产出 | `gh pr list --state all --head zcode/foundation-test-debt-p2p3-burn-202612` → 空；`git branch -r` 中无该分支；`git grep -l -F import_review_list origin/master -- scripts` → 0 文件 |
| 开放 PR 归零，让位限制不复存在 | `gh pr list --state open` → 空；第七波时因 8 条开放 PR 占用文件而缩到 176 条，现在 191 条全部可动 |
| 清单条目形态 | 清单开头示例：`TE-01-F02 \| P2 \| tests/test_adversarial_m5.cpp:143 \| [P2][生命周期] …` |
| 可移植层已落地 | PR #2867（已合入）：`tests/support/sicnu_test_portability.h`；`tests/` 中含 `unistd.h` 的文件已从 79 降到 69 |
| sleep 的既有裁决 | `.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「sleep 对照表」：负向 oracle 与 deadline 循环中的 sleep 保留 |
| 测试套件可信度的背景 | #2875 终跑：全量快速套件 12836 passed / 54 failed / 35 skipped（见 02） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 清单导入与基线 | `scripts/dev/import_review_list.py`；191 条落表；177 个文件的当前通过 / 失败状态 |
| B（R2–R4） | 生命周期与资源类 | 对象生命周期、句柄与线程清理、夹具泄漏类发现；逐条处置并复跑 |
| C（R5–R7） | 断言强度与夹具类 | 弱断言、恒真断言、夹具与被测行为不符；修改断言须记录依据 |
| D（R8–R10） | 时序、超时与平台假设类 | 固定 sleep、竞态、POSIX 假设（使用既有可移植层，不新增助手） |
| E（R11–R12） | 收口 | 剩余条目归类（not-reproduced / needs-product-track / deferred-owned-by）；PR_BODY 处置表 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 清单导入 + 本机基线运行 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R12，每轮 23） | 内循环：R1 导入与基线；R2–R4 生命周期；R5–R7 断言与夹具；R8–R10 时序与平台；R11–R12 收口 | 276 |
| 5 | 收尾复跑（全部被修改的测试文件）+ 文档（CHANGELOG）+ 认证 | 32 |
| 6 | 交叉复核（3 只读子代理） | 16 |
| 7 | 复核发现修复 + Rebase + PR | 14 |

内循环协议（每轮）：① 从 BASELINE.md 清单表取一批（≤ 16 条）→ ② 本机复现并判定"测试自身缺陷 / 产品缺陷 / 数据漂移 / 不复现" → ③ 修复（产品缺陷先写失败用例）→ ④ 该测试文件定向 `ctest -R <name> -j1` → ⑤ commit（`test(<module>): <清单编号> <一句话>`）→ ⑥ 更新 EVIDENCE.md 轮次表。循环出口：191 条全部有处置 / 达到 rounds<=12 / 阶段包线用尽。

## Required planning files

`.planning/foundation-test-debt-p2p3-burn-202612b/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 191 条清单表、本机基线状态）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 清单导入可用 → `python scripts/dev/import_review_list.py --check` → 退出码 0（输出 191 条）。
2. 处置表完整 → `grep -cE '^\| TE-' .planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md` → 191；`open` 状态行数 = 0。
3. 被修改的测试全部本机复跑 → EVIDENCE.md 逐文件记录命令与结果；`fixed` 状态的条目所对应的测试文件 100% passed。
4. oracle 不减弱 → 每条修改过断言的条目在 BASELINE.md 有"原断言 / 新断言 / 依据"三栏；把失败测试改为跳过的条目数 = 0。
5. 产品侧修复有回归用例 → 若存在产品侧修复：`ctest -R '_te_p2p3_' -j1` → 100% passed；否则在 EVIDENCE.md 写明"本 track 无产品侧修复"。
6. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- data docs/generated docs/labs pi vendor` → 无输出。
7. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-test-debt-p2p3-burn-202612b/REVIEW_LOG.md` → 0。
8. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-test-debt-p2p3-burn-202612b/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-test-debt-p2p3-burn-202612b -b zcode/foundation-test-debt-p2p3-burn-202612b origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-test-debt-p2p3-burn-202612b/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/foundation-test-debt-p2p3-burn-202612b`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-test-debt-p2p3-burn-202612b --title "test: 测试增量 P2/P3 清单清偿（#2859，191 条）" --body-file .planning/foundation-test-debt-p2p3-burn-202612b/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、gist 不可读）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
