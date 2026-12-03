# GOAL — 01 · 基础完善：swarm P2 清偿 + 测试确定性 + CI 测试层 + 文档台账（goal-loop）

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/foundation-hardening-202612` (worktree `../exp-rs-foundation-hardening-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner burn-down loop. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/agent/**`（排除 `src/agent/runtime/pi_*`、`conversation_checkpoint_store.*` → track 03/04；排除 `src/agent/mcp_server.cpp` 的 `resources/*`、`prompts/*` 分支 → track 02/05；排除 `src/agent/agent_copilot_dock_widget.*`、`src/agent/spatial_tools/governance_tools.cpp` → track 05）；`src/processing/**`（排除 `output_catalog.*`、`output_export.*`、`output_retention.*` → track 05）；`src/operators/**`；`src/geospatial/**`（排除 `doctor/**` 与 `cog/**` 的新增 API → track 02）；`src/app/**`（排除 track 02 的 `data_doctor_*`、`runtime_observability_*`、`stac_*` 与 track 05 的 dock 改动）；`tests/**`；`.github/workflows/**`、`scripts/ci/**`、`scripts/test_hygiene/**`；`docs/adr/**`、`docs/agents/**`、`CLAUDE.md`、`.agents/AGENTS.md`、`.gitignore`（仅新增 `=` 一条）；根目录 `build.cmd` / `configure_wb7.cmd` / `build_wb7.cmd`；`.planning/foundation-hardening-202612/`
> **Read-only:** 上述排除文件；`src/core`、`src/gui`（QGIS 衍生层）；`pi/**`；`.planning/<其它 track>/**`
> **Baseline captured:** 2026-12-02 · `origin/master` = `c728cf9a` · 11 open PRs #2241–#2252（全部 fix/merge）· 43 open issues

## Mission

两轮 swarm 全库逐行审查（2026-11-11、2026-11-23）的 P1 已由 PR #2224 等修掉，P2 层仍整体留在 master 上：issue #2163（agent 202 条，P2 48）、#2160（processing 202，P2 84）、#2159（operators 201，P2 79）、#2164（app 258，P2 52）、#2162（geospatial 118，P2 44）——五个模块 P2 合计 307 条，没有任何开放 PR 认领。这些缺陷是契约违背、缺失防御、错误类型不一致与非确定性，会沿 CLI → MCP → 工作流 → 实验评分放大。

同一层面还有三件基础设施欠账：#1751（505 处 sleep，其中 167 处 sleep 后直接断言，是 #2234 "CI 抖动 4 形态"的温床）；#1682（Windows/macOS CI 以 `ENABLE_TESTS=OFF` 仅编译，平台相关代码零测试覆盖）；文档台账漂移（ADR 编号 0163×3、0165×2、0166×3、0172×2、0174×2、0177×2 重复；`CLAUDE.md` 仍写"最高 0165"；根目录陈旧脚本与未跟踪残留）。

做完之后：R1 先把基础设施立起来（sleep→条件等待扫描脚本与首批替换、Win/mac 有界测试层、抖动诊断脚本），使后续轮次的验证稳定；R2–R9 按模块清偿 P2（每轮 ≤ 10 条，每条 fixed 配一个失败→通过的回归用例，其余状态为 already-fixed / not-reproduced / wontfix-with-reason / deferred-owned-by-<track>）；R10 收口文档台账。PR 内附完整处置表与剩余清单，供下一轮循环续跑。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline c728cf9a..origin/master` 全文粘入 BASELINE.md。
2. 开放 PR 清单：优先 `gh pr list --state open --limit 50 --json number,title,headRefName,files`；`gh auth status` 失败时改用无认证 REST：`Invoke-RestMethod 'https://api.github.com/repos/WindWang2/exp-rs/pulls?state=open&per_page=100'`（仓库公开）。两者都失败 → 记 `UNDETERMINED`，按本地 `git log origin/master` 继续。
3. 与本文 Write scope 逐目录比对每个开放 PR 的改动文件（#2244/#2245/#2248 动测试 oracle、#2252 动 CLI 工作流、#2249 动 workspace）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md`（§3 各模块 P1 清单——逐条在 `origin/master` 重定位判定"已修 / 仍在"，仍在者优先）、`review/PROMPT_DEFECTS.md` Part II 与 D-004/D-020/D-027/D-028、`docs/agents/goal-template.md`、`docs/agents/command-vocabulary.md`（P0–P3 词表）；用 REST 读 issue #2163、#2160、#2159、#2164、#2162、#1751、#1682、#2234 正文，P2 条目逐条列入 BASELINE.md 表（编号 · 模块 · 文件 · 符号 · 一句话）。
5. 盘点：`.github/workflows/*.yml` 每个 job 的 `ENABLE_TESTS` / 并发 / 超时表；`ls docs/adr` 重复编号与最早落盘者（`git log --diff-filter=A`）；`git ls-files build.cmd configure_wb7.cmd build_wb7.cmd`。
6. 落盘 `.planning/foundation-hardening-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-hardening-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对本文 Mission 的每条 文件:行号 在 origin/master 上仍成立；输出与开放 PR 的重叠）；#2 = Phase 6 对抗审查（全 diff 找 P0/P1，重点：条件等待是否弱化 oracle、CI job 是否阻塞编译产物）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + QGIS/Qt6 约定 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/foundation-hardening-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条 P2 先复现、定位根因，再改；判定 sleep 真正等待的终态 | R1–R9 |
| `.agents/skills/tdd/SKILL.md` | 先写失败用例（红）再改实现（绿）；替换前后跑同一断言 | R1–R9 |
| `.agents/skills/domain-modeling/SKILL.md` | ADR 编号约定与台账格式 | R10 |
| `.agents/skills/writing-for-agents/SKILL.md` | `CLAUDE.md` / `AGENTS.md` / goal-template 的措辞与互引规则 | R10 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：P2 条目以五个 issue 正文为唯一清单；行号过期时按符号名在 `origin/master` 重定位；无法重定位 → `already-fixed-or-moved`，附 `git log -S<symbol>` 输出。sleep→assert 清单以 `scripts/test_hygiene/scan_sleep_assert.py` 输出为准，issue #1751 作对照。
2. **失败项处置**：单条无法复现 → 记录最小复现尝试命令与输出，标 `not-reproduced`，不改代码；条件等待替换后仍不稳定（连续 3 次 1 次失败）→ 回退该处，标 `needs-product-fix`；条目落在排除文件 → `deferred-owned-by-<track>`，不改。
3. **命名/编号**：新增测试 `tests/test_<module>_swarm_p2_<topic>.cpp`（CTest 同名）；扫描脚本 `scripts/test_hygiene/scan_sleep_assert.py`；CI 脚本 `scripts/ci/run_test_tier.{ps1,sh}`、`diagnose_flake.ps1`；新 job `windows-test-tier` / `macos-test-tier`；不新增 ADR（修复不改变架构决策），ADR 重编号只改文件名与头部编号行。
4. **资源与超时**：单条 P2 的编译 + 定向测试 ≤ 25 分钟；单文件 sleep 替换 ≤ 20 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 7 步；不手动触发 workflow（`gh workflow run` 禁止）；不在 issue 下评论；不改写 `.planning/<其它 track>` 历史文件；不删除用户工作树中的未跟踪文件（残留只在 PR_BODY 给出建议）。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项、不新增 CI action；脚本只用 Python 标准库。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 五模块 P2 合计 307 条，均开放且无 PR 认领 | GitHub `/issues?state=open` → #2163（P2 48）、#2160（P2 84）、#2159（P2 79）、#2164（P2 52）、#2162（P2 44）；`/pulls?state=open` 11 条标题均不含这些模块的 P2 清偿 |
| P1 已由 #2224 修掉 | `git log --oneline -40` → `2224 fix: 修复 2026-11-23 全库 swarm 逐行审查的 49 条 P1 缺陷` |
| 旧一轮 6 条本地 P1（需重定位判定） | `review/swarm-full-2026-11-10/FINAL_REPORT.md` §3.1 |
| #1751 开放：505 处 sleep / 167 处 sleep 后直接断言 | GitHub `/issues?state=open` → `1751 … (BCT-22)` |
| #2234 开放：CI 抖动 4 形态，master 亦复现 | 同上 → `2234 … CI 抖动目录` |
| #1682 开放：Win/mac CI `ENABLE_TESTS=OFF` | 同上 → `1682 … 平台相关代码零测试覆盖` |
| ADR 编号重复；CLAUDE.md 注记过期 | `ls docs/adr`（0163×3、0165×2、0166×3、0172×2、0174×2、0177×2；最高 0178）；`CLAUDE.md` "Superseding note (ADR 0166)" |
| 根目录残留与陈旧脚本 | `git status --short` → `?? =`、`kMaxGridPairs`、`resolution`、`sweepEnd`；`review/PROMPT_DEFECTS.md` D-028 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 基础设施 | 扫描脚本 + 首批 ≥ 40 处 sleep→条件等待；`tier=platform` 标签 + 两个有界测试 job + 本机 Windows 运行记录；`diagnose_flake.ps1` 4 形态 |
| B（R2–R9） | P2 清偿内循环 | 每轮 ≤ 10 条：复现 → 红 → 绿 → 定向 ctest → commit → EVIDENCE 轮次表；模块顺序 agent → processing → operators → app → geospatial |
| C | 旧 P1 判定 | 6 条逐条 `已修 / 仍在` 判定表（BASELINE.md）；仍在者优先修 |
| D（R10） | 文档台账 | ADR 去重 + `docs/adr/README.md` 映射；`CLAUDE.md`/`AGENTS.md` 注记；goal-template `subagents<=N` 注记；陈旧脚本移出根目录；`.gitignore` 加 `=` |
| E | 处置总表 | PR_BODY.md：P2 处置表 + sleep 替换对照 + 剩余清单 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + PR/review/issue 比对 + 盘点表 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R10，每轮 24） | 内循环：R1 基础设施；R2–R9 P2 清偿；R10 文档台账 | 240 |
| 5 | 测试 + 文档（CHANGELOG）+ 认证 | 40 |
| 6 | 交叉复核（3 只读子代理） | 24 |
| 7 | 复核发现修复 | 20 |
| 8 | Rebase + docs 同步 + PR | 14 |

内循环协议（每轮）：① 从 BASELINE.md 表取下一条未处置项（或本轮基础设施任务）→ ② 复现并记录命令 → ③ 写失败用例 → ④ 最小修复 → ⑤ `ctest -R <family> -j1` → ⑥ commit（`fix(<module>): <issue#> <一句话>`）→ ⑦ 更新 EVIDENCE.md 轮次表。循环出口：307 条全部有处置 / 达到 rounds<=10 / 阶段包线用尽。

## Required planning files

`.planning/foundation-hardening-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 P2 表、旧 P1 判定表、workflow 盘点、ADR 盘点）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。按需追加：`TEST_MATRIX.md`。

## Completion gate

1. 基础设施到位 → `python scripts/test_hygiene/scan_sleep_assert.py --root .` 输出 `sleep_assert_sites` ≤ 127（基线 167 − 首批 ≥ 40）；`rg -n 'windows-test-tier|macos-test-tier' .github/workflows` → ≥ 2 命中；`QT_QPA_PLATFORM=offscreen ctest -L tier=platform -j1 --timeout 600` → 100% passed（本机 Windows；macOS 记 `not-executed`）。
2. P2 处置 ≥ 80 条且每条有且仅有一个状态 → `grep -cE '^\| P2 \|' .planning/foundation-hardening-202612/PR_BODY.md` → ≥ 80；每条 `fixed` 对应回归用例 → `ctest -R '_swarm_p2_' -j1` → 100% passed。
3. 旧 6 条 P1 有判定表 → `test -s .planning/foundation-hardening-202612/BASELINE.md` → exit 0，且表内 6 行各带 `git log -S` 或 `rg -n` 证据。
4. ADR 编号唯一 → `ls docs/adr \| ForEach-Object { ($_ -split '-')[0] } \| Group-Object \| Where-Object Count -gt 1` → 无输出；`rg -n 'highest|最高' CLAUDE.md` → 0 命中或仅命中已更新行。
5. 陈旧脚本移出根目录 → `Get-ChildItem build.cmd,configure_wb7.cmd,build_wb7.cmd -ErrorAction SilentlyContinue` → 无输出。
6. 触及模块的定向测试全绿 → `QT_QPA_PLATFORM=offscreen ctest -R 'agent|processing|operator|geospatial' -j1` → 100% passed，退出码 0。
7. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-hardening-202612/REVIEW_LOG.md` → 0。
8. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-hardening-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-hardening-202612 -b zcode/foundation-hardening-202612 origin/master`；此后全部工作（含本 GOAL.md 的落盘）只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-hardening-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase / 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/foundation-hardening-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/foundation-hardening-202612 --title "fix: swarm P2 清偿（≥80 条）+ 测试确定性 + Win/mac CI 测试层 + 文档台账" --body-file .planning/foundation-hardening-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置表现状、失败步骤原文、退出码），向用户报告后停止。
