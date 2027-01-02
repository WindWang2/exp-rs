# GOAL — 02 · 基础完善：主干全量认证 —— 全量构建 · 一次全量快速套件 · 失败的封闭处置与认证记录

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=8

> **Track branch:** `zcode/master-full-suite-certification-202701` (worktree `../exp-rs-master-full-suite-certification-202701`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** **启动条件**：同批 01（`zcode/landing-verify-uncompiled-merges-202701`，两条未经编译的合入的落地验证与修复）已合入主干；未合入时先做 Phase 0 的构建探针——主干在空构建树上能完整构建才继续，否则停止并报告（不与 01 重复修同一批编译错误）。本 track 的产出是一份**可复核的认证记录**：全量构建退出码、一次独占运行的全量快速套件的四个计数、每一条失败的处置或归属。
> **Write scope:** 全量运行中失败的用例所指向的测试源文件与其直接夹具；产品源文件**仅限**被裁决为真实产品缺陷的那几条所指向的文件（每处在 PR_BODY 中有"现象 / 根因 / 修改 / 证据"四栏）；派生数据（仅经其生成器再生成，不手改）；`tests/CMakeLists.txt`（仅本 track 触及测试的注册行与标签）；`docs/development/master-residuals.md`（新增"主干认证 2027-01"一节）；`.planning/master-full-suite-certification-202701/`
> **Read-only:** `.github/workflows/**`；`scripts/dev/run_fast_suite.py`（只调用）；`scripts/local-gate.sh`、`scripts/dev/affected_targets.py`、`cmake/**`（→ 01）；同批其它 track 的主题文件（Phase 0 取清单）：`src/app/main_window.cpp` 的自动保存段、`src/app/session/**`（→ 03）；`src/agent/mcp_http_*`、`src/app/main.cpp` 的 `--mcp-http` 段、`src/processing/framework/task_center*`、`src/jobs/**`、`pi/**`（→ 04）；`src/gui/raster/**`（→ 05）；`resources/translations/**`、`vendor/**`、`src/core`、`src/gui` 中非失败所指向的文件
> **Baseline captured:** 2027-01-01 · `origin/master` = `6d6d8ddb9`（2027-01-01）· open PRs 0 · 最近一次有记录的全量快速套件运行停在 2026-12-29（#3019 的收尾全量），此后合入的 PR 均以"本地定向验证"为准

## Mission

全量快速套件上一次完整跑完，是 #3019 在 2026-12-29 的收尾全量：13,259 条、约 86 分钟、9 条失败——这 9 条随后由 #3023 全部处置。此后两天多，主干合入了三十多条 PR（#3020 至 #3051）：我下发的各条 track 以"本地定向验证"为准，另一条线的二十来条小修合同样如此，其中 #3050 与 #3051 干脆没有编译过。**没有人在这些合入之后完整跑过一次。**

同批 01 负责"编不过、局部测试不过"的那一层；本 track 负责它上面的那一层：在 01 合入后的主干上，从空构建树完整构建，独占运行一次全量快速套件，把失败清单当作封闭清单逐条处置，留下四个计数（总数 / 通过 / 失败 / 跳过）与逐条归属。

这是此前三次没能产出的那类 track，所以这次把边界收紧：

- 全量快速套件在本 track 中**至多运行两次**——认证一次；仅当认证出现的失败已被修复时，才允许复证一次。
- 失败清单是封闭的：认证运行报出的每一条要么在本 track 处置，要么登记归属；清单之外的东西不做。
- 失败数不超过 25 条时逐条处置；超过 25 条时只处置"单一根因覆盖 5 条以上"的簇，其余登记归属并移交。

做完之后：`docs/development/master-residuals.md` 有一节"主干认证 2027-01"，写明基点、构建结果、四个计数、总耗时、名单与日志实名的核对结果、每条失败的处置；此后每条 track 的"已知红"又有了一份权威的起点。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 6d6d8ddb9..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；同批 01 若仍开放（以 `git cat-file -e origin/master:scripts/dev/affected_targets.py` 判断其是否已合入），记下它的文件清单——认证中落在这些文件上的失败一律 `deferred-owned-by-<PR#>`，不处理。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与前序记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`gh pr view 3019`（最近两次全量的运行方法：分块重跑、`meta` 名单与日志实名逐条比对、采信前的核验）；`gh pr view 3023`（处置状态词表与"源码钉住裁决"的体例）；`scripts/dev/run_fast_suite.py` 的用法说明全文；`docs/development/master-residuals.md` 的现有结构与最近三节。
5. **构建探针**：从空构建树 `cmake --preset linux-dev`（退出码写入 EVIDENCE.md），随后 `cmake --build --preset linux-dev`（`-j2`）——这是 Phase 0 唯一一次全量构建，结果决定是否继续：退出码非 0 → 记录首批错误原文，写收尾报告后停止（归同批 01 或登记为新的编译红）。
6. **发现期健全性**：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -N` 的用例总数；名字以 `_NOT_BUILT` 结尾的占位用例数（应为 0）；重名检查（`ctest -N` 输出排序后相邻重复行数，应为 0）；标签分布（FAST / SLOW / LONG_RUN 各多少）。
7. **宿主与并发事实**写入 BASELINE.md：`uname -a`、内存、当前负载；确认没有其它 ctest 或构建在本构建树上运行（`pgrep -a ctest`、`pgrep -a ninja`）。
8. 落盘 `.planning/master-full-suite-certification-202701/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。**本步不运行全量快速套件。**

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/master-full-suite-certification-202701/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按 runbook 第 7 步出 PR，PR_BODY.md 顶部声明认证是否已完成。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = 数字复核（认证完成后独立核对"名单 vs 日志实名"的逐条一致性：总数、0 错位、0 缺失、0 泄漏；独立复算四个计数）；#2 = 对抗审查 + 终审（P0/P1：oracle 是否被减弱——不得把失败用例改成跳过、不得放宽源码钉住、不得提高棘轮上限；"产品缺陷"的裁决是否成立；偶发用例是否只是被改串行或加长超时；认证运行是否独占、有没有分块重跑导致的部分结果被当成完整结果）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/master-full-suite-certification-202701/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest；认证运行必须独占——运行期间不在本构建树上做任何构建或其它 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; 定向 `ctest -R <family> -j1`；认证用 `python3 scripts/dev/run_fast_suite.py`（全量快速套件，本 track 至多两次）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册，对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 认证中每条失败的归因（源码钉住漂移 / oracle 过期 / 产品缺陷 / 偶发 / 环境） | R2–R7 |
| `.agents/skills/tdd/SKILL.md` | 产品侧修复先写失败用例 | R2–R7 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R8 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`docs/development/master-residuals.md` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：处置状态 ∈ {fixed-source, fixed-test, fixed-fixture, fixed-registration, fixed-derived, closed-as-passing, flaky-contained, deferred-owned-by-<track>}；认证记录的体例照 #3019「基线与收尾全量」一节。
2. **失败项处置**：源码钉住漂移——被钉源码是被某个已合入 PR 有意改动且新契约在其正文写明 → `fixed-test`（更新钉并做突变检查：把源码临时回退，测试必须失败）；oracle 过期 → `fixed-test`，写明新契约的依据；真实产品缺陷 → `fixed-source` 并配回归用例；派生数据漂移 → `fixed-derived`（经生成器再生成）；偶发 → 找到并消除共享状态（每条用例自备临时目录与设置重定向），不得以改标签为串行、加 sleep 或加长超时代替；找不到共享状态 → `flaky-contained`，附隔离运行与整二进制运行各 5 次的取证；落在开放 PR 文件上的失败 → `deferred-owned-by-<PR#>`；清单之外的新发现 → 只登记，不处理。
3. **命名/编号**：认证记录小节标题"主干认证 2027-01"；新增回归测试并入同主题的既有测试文件，用例名含被处置用例的注册名片段；不新增 ADR。
4. **资源与超时**：全量构建 ≤ 180 分钟；认证全量单次 ≤ 150 分钟；超时记 EVIDENCE.md 并重试一次；每条失败的复现 + 归因 + 处置 + 定向复验 ≤ 30 分钟。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 最近一次有记录的全量 | PR #3019（MERGED 2026-12-29）「基线与收尾全量」：收尾 13259 条 / 12 failed（原始）→ 9（最终基点有效集），85.8 分钟，独占运行；"采信前核验：meta 名单 vs 日志实名 13259 条 0 错位 / 0 缺失"；PR #3023（MERGED 2026-12-31）："#3019 移交的 9 条预期失败 + #3002 §6 的 3 条测试基础设施债，12 条全部处置，deferred = 0" |
| 此后的合入没有任何全量记录 | `git log --merges 8ef6a2daa..origin/master`：#3020 至 #3051 共三十余条合入，正文的验证口径均为本地定向命令；PR #3050 正文：「Verification」"The session that wrote this did not compile it, and this commit was not built or tested locally before opening the PR."；PR #3051 正文："No local build tree was available, so this was not compiled and the new test was not run." |
| 发现期并发已安全 | `tests/test_catch_discovery_concurrency.sh` 与 `cmake/SicnuCatchAddTests.cmake` 的发现期加锁已由 #3023 合入主干（此前 #3002 与 #3019 的全量曾因并发写竞态作废） |
| 全量运行工具 | `scripts/dev/run_fast_suite.py`（#2883、#3016、#3019 均以其运行；支持分块重跑，采信前须做名单与实名的逐条比对） |
| 开放 PR 与 issue | `gh pr list --state open` → 0 条；`gh issue list --state open` → 仅 #2857 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| C1（R1） | 全量构建与发现期健全性 | 空构建树上的全量构建退出码；用例总数；`_NOT_BUILT` 占位 = 0；无重名 |
| C2（R2） | 认证运行 | 独占运行一次全量快速套件；四个计数；名单 vs 实名逐条比对；失败清单全文入 BASELINE.md |
| C3（R3–R6） | 失败的封闭处置 | 每条失败一个处置状态与证据指针；单一根因覆盖 ≥ 5 条的簇优先 |
| C4（R7） | 复证 | 对处置过的用例定向复跑；若有修复落地且预算允许，复证全量一次 |
| C5（R8） | 认证记录 | `docs/development/master-residuals.md`「主干认证 2027-01」；PR_BODY |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 构建探针与发现期健全性 + GOAL/BASELINE 落盘 | 30 |
| 1–4（R1–R8，每轮 24） | 内循环：R1 工作包 C1；R2 工作包 C2；R3–R6 工作包 C3；R7 工作包 C4；R8 工作包 C5 | 192 |
| 5 | 复证与认证（定向复跑；复证全量至多一次；`local-gate --fast`） | 46 |
| 6 | 交叉复核（3 只读子代理） | 46 |
| 7 | 复核发现修复 + Rebase + PR | 46 |

内循环协议（每轮）：① 从认证失败清单取一至三条（或一个簇）→ ② 定向复现（先 `ctest -N` 记匹配数）并归因 → ③ 最小修复 → ④ 定向复验 → ⑤ commit → ⑥ 在 EVIDENCE.md 轮次表与认证记录草稿回填。循环出口：失败清单全部有处置 / 达到 rounds<=8 / 阶段包线用尽。工作包 C2 在 C1 的全量构建退出码为 0 之后才开始；C4 在 C3 结束之后才开始。

## Required planning files

`.planning/master-full-suite-certification-202701/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含认证运行的失败清单全文、`OWNED_BY_OPEN_PR` 表、宿主事实）· `DECISIONS.md` · `EVIDENCE.md`（含 `FAST_SUITE` 认证节）· `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 全量构建 → EVIDENCE.md 记录空构建树上 `cmake --build --preset linux-dev` 的退出码（0）与总耗时。
2. 认证运行 → EVIDENCE.md 的 `FAST_SUITE` 节含总数 / passed / failed / skipped / Not Run 五个计数、总耗时、基点 SHA、独占运行的证据（运行前后的 `pgrep` 输出）、"名单 vs 日志实名"的核对结果（总数一致、0 错位、0 缺失、0 泄漏）。
3. 失败各有结局 → BASELINE.md 失败清单中的每一条在 PR_BODY 的处置表里有一行：状态 ∈ Autonomy defaults 第 1 条的集合、证据指针（用例名或复现命令）；`deferred-owned-by-*` 与 `flaky-contained` 合计不超过失败总数的一半。
4. oracle 不减弱 → 把失败用例改成跳过的条数 = 0；`fixed-test` 的每一条在 EVIDENCE.md 中有"源码临时回退 → 测试失败 → 还原 → 测试通过"的突变检查记录（对抗审查逐条确认，结论写入 REVIEW_LOG）。
5. 复证 → 被处置的每条用例定向复跑通过（先 `ctest -N` 记匹配数）；若做了复证全量，其四个计数写入 `FAST_SUITE` 节并标明"复证"；若未做，PR_BODY 写明原因。
6. 认证记录 → `rg -n '主干认证 2027-01' docs/development/master-residuals.md` → ≥ 1 命中；该节含基点、构建结果、四个计数、总耗时与逐条处置。
7. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master` 与 `OWNED_BY_OPEN_PR` 表无交集。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/master-full-suite-certification-202701/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/master-full-suite-certification-202701/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-master-full-suite-certification-202701 -b zcode/master-full-suite-certification-202701 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/master-full-suite-certification-202701/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/master-full-suite-certification-202701`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/master-full-suite-certification-202701 --title "test: 主干全量认证 2027-01 —— 全量构建、一次全量快速套件与失败的封闭处置" --body-file .planning/master-full-suite-certification-202701/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（主干在空构建树上构建失败、认证全量两次都未跑完、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（构建结果、认证是否完成、已处置与未处置的失败、失败步骤原文、退出码），向用户报告后停止。
