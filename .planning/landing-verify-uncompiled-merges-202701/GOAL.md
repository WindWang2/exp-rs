# GOAL — 01 · 基础完善：未经编译的合入的落地验证与修复 —— #3050 / #3051 · 门禁受影响目标自举 · 翻译门禁收口

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=8

> **Track branch:** `zcode/landing-verify-uncompiled-merges-202701` (worktree `../exp-rs-landing-verify-uncompiled-merges-202701`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 回答一个此刻没有人能回答的问题：**当前主干到底能不能编过、测试过不过**。两条在今天 20:46 与 21:06 合入主干、合计改动 104 个文件的 PR，正文都写明没有编译、没有运行测试。本 track 先把这件事查清并修好，再补上让它们进得来的那个门禁漏洞。**不运行全量快速套件**（那是同批 02 的事，且须在本 track 合入之后）。
> **Write scope:** 集合 S = #3050 与 #3051 改动过的文件（Phase 0 取清单：`src/app` 43、`src/operators` 14、`src/geospatial` 10、`src/agent` 5、`src/analysis` 4、`src/data` 4、`src/agent_ops` 1、`src/core` 1、`src/experiment` 1、`tests/test_workspace_services.cpp` 等）中，编译失败或测试失败所指向的文件——**只做让它们按各自 PR 正文所述意图编译通过、既有测试通过所必需的最小修改**；被这些失败牵连的既有测试源文件（断言与 PR 正文的意图冲突时更新断言）；`scripts/dev/affected_targets.py`（新）、`tests/test_affected_targets.py`（新）；`scripts/local-gate.sh`（仅构建步的目标来源；其余步骤的语义不动）；`tests/test_local_gate_semantics.sh`（门禁自测的扩展）；`resources/translations/sicnu_zh_CN.ts`（经仓库既有的 lupdate 流程再生成后填译，不手写结构）；`tests/CMakeLists.txt`（仅：标签纠偏涉及的 `set_tests_properties` 行、本 track 新测试的注册行）；`docs/development/master-residuals.md`（追加本 track 的处置与认证记录）、`scripts/dev/README.md`；`.planning/landing-verify-uncompiled-merges-202701/`
> **Read-only:** `.github/workflows/**`；同批其它 track 的主题文件（Phase 0 取清单）：`src/app/main_window.cpp` 的自动保存段与 `src/app/session/**`（→ 03）；`src/agent/mcp_http_*`、`src/app/main.cpp` 的 `--mcp-http` 段、`src/processing/framework/task_center*`、`src/jobs/**`（→ 04）；`src/gui/raster/**`（→ 05）——**但集合 S 中的文件若因这两条 PR 而编不过或测试不过，允许最小修复，并在 PR_BODY 的「与同批 track 的重叠」表中列出（先合入者为准，后到者 rebase）**；`cmake/modules.json`、`cmake/SicnuDomains.cmake`、`cmake/SicnuFeatureFlags.cmake`、`cmake/SicnuModules.cmake`、`cmake/SicnuCatchAddTests.cmake`；`scripts/dev/check_*.py`、`scripts/dev/modules.py`、`scripts/dev/run_fast_suite.py`（只调用）；`pi/**`、`vendor/**`
> **Baseline captured:** 2027-01-01 · `origin/master` = `6d6d8ddb9`（2027-01-01）· open PRs 0 · open issues 1（#2857）· 本地门禁快速模式仍只构建一张写死的 12 个目标清单

## Mission

今天合入主干的 #3050 与 #3051，正文里各有一句如实的自述：

| PR | 规模 | 正文自述 | 合入时间 |
| --- | --- | --- | --- |
| #3050 Performance, lab grading, and satellite package preflight | PR 文件 100 个（正文称 144 个受跟踪文件，+5115 −1150）；`src/app` 43、`src/operators` 14、`src/geospatial` 10、`src/agent` 5、`src/analysis` 4、`src/data` 4 等；**没有新增或修改任何测试** | "The session that wrote this did not compile it, and this commit was not built or tested locally before opening the PR." | 2027-01-01 20:46 |
| #3051 Roll back a failed document restore as one transaction | 4 个文件，+422 −206：`GovernanceStore::RestoreBatch`（pimpl，写事务 + 保存点）与一条回归用例（以 `governance_store.commit` 为故障注入点、断言 `keep-me` 仍是唯一数据集） | "No local build tree was available, so this was not compiled and the new test was not run." | 2027-01-01 21:06 |

在一个 13000 多条用例、1700 多个测试二进制的 C++ 工程里，100 多个未经编译的源文件改动意味着：主干此刻可能编不过，也可能编得过但若干既有测试与新的行为不符。两天前刚发生过一次同类事故——#3020 新增的测试文件在执行主机上没被编译就合入，主干红了约十小时，由热修 #3025 恢复。

它当时能进来，是因为本地门禁有个洞，这个洞现在还在：

```
scripts/local-gate.sh:136:
  TARGETS_OVERRIDE="test_run_history_cross_project test_run_record_export cli_history_export_fixture
    test_run_history_dialog test_run_rerun test_run_record test_run_record_store cli_history_fixture
    test_theme_selector_parity sicnu_geo_rs_cli surface_mcp_host test_cli_history_dispatch"
```

快速模式默认只构建这 12 个目标（"每一步 --fast 的消费者"，也就是当初某一条 track 所需的那几个）。任何改动新增的测试目标、任何改动波及的库，都不在其中，除非 track 自己记得用 `--targets` 交过去。

此外，#3043 报告门禁的翻译步在主干上是红的：17 个问题中 14 个在该分支基线上即已存在、3 个是该 PR 新增的 `tr()` 字符串；#3036 也新增了界面字符串。于是"门禁退出码 0"这个所有 track 共用的收尾条件，目前在主干上达不到。

本 track 按下面的顺序把这些补上：

| # | 事项 | 完成标志 |
| --- | --- | --- |
| L1 | 受影响目标的编译验证与修复 | 集合 S 的每一个文件都被某个目标编译过；编译错误逐条修复，全部目标构建退出码 0 |
| L2 | 受影响测试的运行与裁决 | 每个受影响的测试目标运行一次；每条失败有处置（修复 / 证明为合入前即红 / 断言随意图更新） |
| L3 | 门禁受影响目标自举 | 构建目标 = 默认消费者 ∪ 由本次改动推导出的目标；在故意加入编不过的测试的临时工作树上，门禁不加参数即失败 |
| L4 | 翻译门禁收口与分层标签 | `check_translation_freshness.py` 退出码 0；`TIMEOUT ≥ 300` 且 `LABELS FAST` 的登记为 0 |

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 6d6d8ddb9..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。基线为 0 条；若出现开放 PR（包括同批的 `zcode/gate-self-bootstrap-and-suite-cert-202612`——上一波下发、至今未出 PR 的那条，若它此时出现且已覆盖工作包 L3，则本 track 让出 L3，只做 L1、L2、L4），把它的每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. **取集合 S 与合并前的基点**：`gh pr view 3050 --json files,mergeCommit,baseRefOid` 与 `gh pr view 3051 --json files,mergeCommit,baseRefOid`；两条 PR 的合并提交分别是 `96a3e27ff` 与 `6d6d8ddb9`——合并前的主干 = `96a3e27ff^1`（第一条的父提交）。文件清单全文粘入 BASELINE.md，并按目录聚合计数。读两条 PR 的正文全文（它们声明的意图是修复时的唯一依据）。
5. **读规范与前序记录**：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`scripts/local-gate.sh` 全文（七步、`--fast` / `--full` / `--targets` / `--skip` / `--strict` 的语义、`TARGETS_OVERRIDE` 的来源）；`gh pr view 3025` 与 `gh pr view 3020`（上一次未编译合入的来龙去脉）；`gh pr view 3043`（翻译步 17 个问题的构成）与 `gh pr view 3023`（「范围外登记」四条；由 diff 推导受影响测试的既有先例 `scripts/dev/check_source_pin_impact.py`）。
6. **映射手段的现状**写入 BASELINE.md：构建目录里 `compile_commands.json` 是否存在、单条记录的字段（`file`、`output`、`command`）、由 `output` 推目标名的规则是否对所有记录成立；`ninja -t deps <目标>` 的输出形态；`scripts/dev/check_source_pin_impact.py` 如何取"改动过的文件"（新脚本沿用同一取法）。
7. **翻译门禁的现状**：`python3 scripts/check_translation_freshness.py --repo-root .` 的完整输出（退出码与逐条问题）；lupdate 的定位方式（`LUPDATE` 环境变量与 `find_lupdate()`）；仓库里更新 `.ts` 的既有命令与填译体例（看 `git log -5 --format='%h %s' -- resources/translations/sicnu_zh_CN.ts`）。
8. **分层标签现状**：脚本化列出 `tests/CMakeLists.txt` 中 `TIMEOUT ≥ 300` 且 `LABELS FAST` 的全部登记。
9. 落盘 `.planning/landing-verify-uncompiled-merges-202701/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。**本步不运行全量构建、不运行全量快速套件。**

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/landing-verify-uncompiled-merges-202701/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成的事项与仍未编译 / 未通过的目标清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = 基线审计（独立复算集合 S 与受影响目标集合；独立核对每条"合入前即红"的证明）；#2 = 对抗审查 + 终审（P0/P1：为让代码编过而做的修改是否改变了 #3050 / #3051 正文声明的意图——每处修复都要能指回正文的一句；被更新的测试断言是否弱化了 oracle；受影响目标推导会不会**漏**——头文件改动、重命名、删除文件、被多个目标编译的源文件；推导脚本出错时门禁是 FAIL 而不是静默回退到默认清单；翻译是否只补了条目而没有改动既有译文）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `local-gate.sh` 头部的语义声明 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/landing-verify-uncompiled-merges-202701/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 首次构建从空构建树开始（configure 退出码写入 EVIDENCE.md）。为证明"合入前即红"而在父提交上重建单个目标时，使用自建的临时工作树 `../exp-rs-landing-base-<短哈希>`（自带构建目录），结束后用 `git worktree remove`（不带 `--force`）清理。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0——本 track 的 L4 就是为了让它在主干上重新为 0）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册，新增测试目标登记时带 `TEST_PREFIX <目标名>::`，对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 编译错误与测试失败的归因（PR 引入 / 合入前即红 / 环境因素） | R1–R5 |
| `.agents/skills/tdd/SKILL.md` | 每处产品侧修复先有失败用例；门禁自测先有"会漏"的红 | R1–R6 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R8 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`resources/translations/sicnu_zh_CN.ts` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：修复的唯一依据是 #3050 / #3051 正文声明的意图；受影响目标的判定以构建目录中的 `compile_commands.json` 为准（`file` → `output` → 目标名），头文件以 `ninja -t deps` 的反向映射为准；"改动过的文件"的取法与 `scripts/dev/check_source_pin_impact.py` 一致；默认消费者清单原样保留为 `scripts/local-gate.sh` 中的一个常量。
2. **失败项处置**：编译错误 → 最小修改使其符合正文意图（缺包含、签名不符、未声明符号、类型不匹配、缺失的注册）；同一处的修复需要重新设计（改动超过 60 行，或牵涉 8 处以上相互依赖的改动）→ 该处停手，标 `blocked-by-redesign` 并在 PR_BODY 顶部列出，其余照常；测试失败 → 先在父提交的临时工作树上重建同一目标并运行，失败逐字相同即 `baseline-red`（附两份输出），否则属于这两条 PR 引入：断言与正文意图冲突 → 更新断言并在 PR_BODY 列出"旧断言 → 新断言 → 正文依据"，行为与正文意图不符 → 修产品侧并配回归用例；#3051 的新用例必须编译通过且通过——不通过时以其正文所述语义（"clear、upsert 或最终 commit 任一失败则整体回滚，`keep-me` 仍是唯一数据集"）为准修复实现而不是改用例；推导脚本出错、`compile_commands.json` 缺失或无法解析 → 门禁构建步 **FAIL** 并给出原因（不得静默回退到默认清单）；头文件在依赖信息中查不到 → 记为 `unresolved` 并列出，同时把同名 `.cpp` 所属目标并入；受影响目标数超过 60 → 照常全部构建，并输出一句规模提示；翻译 → 只补未翻译的条目并填 zh_CN 译文，不改既有译文、不提高任何上限；标签 → 凡 `TIMEOUT ≥ 300` 且 `LABELS FAST` 的登记改标 `SLOW`。
3. **命名/编号**：`scripts/dev/affected_targets.py`（默认输出目标清单；`--explain <文件>`；`--json`；`--since <提交>` 取以某提交为起点的改动）；`tests/test_affected_targets.py`；不新增 ADR。
4. **资源与超时**：推导脚本单次 ≤ 60 秒；受影响目标的构建分批进行，每批 ≤ 90 分钟；单个测试二进制的运行 ≤ 15 分钟（超时的记 `timeout` 并单独归因）；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；验证"门禁能拦住编不过的测试"的实验只在自建的临时工作树 `../exp-rs-gate-probe-<短哈希>` 内进行，结束后用 `git worktree remove`（不带 `--force`）清理。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（集合 S 之外发现的编译错误或测试失败、`blocked-by-redesign` 的事项）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖（推导脚本只用 Python 标准库与构建目录里既有的文件）、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| #3050 未经编译即合入 | PR #3050（MERGED 2027-01-01 20:46）正文「Verification」："The session that wrote this did not compile it, and this commit was not built or tested locally before opening the PR."；「Summary」："Work recovered from Grok session … and pushed as one branch. 144 tracked files, +5115 / −1150."；PR 文件清单 100 个：`src/app` 43、`src/operators` 14、`src/geospatial` 10、`src/agent` 5、`src/analysis` 4、`src/data` 4、`src/agent_ops` 1、`src/core` 1、`src/experiment` 1，`tests/` 0 |
| #3051 未经编译即合入 | PR #3051（MERGED 2027-01-01 21:06）正文「Verification」："No local build tree was available, so this was not compiled and the new test was not run."；改动 `src/data/governance/governance_store.{h,cpp}`、`src/data/governance/workspace_service.cpp`、`tests/test_workspace_services.cpp`（+422 −206）；新增 `GovernanceStore::RestoreBatch` 与一条用例（`tests/test_workspace_services.cpp:1114` 起，故障注入点 `governance_store.commit`，断言 `keep-me`） |
| 上一次同类事故 | PR #3025（MERGED 2026-12-31）："`tests/test_analysis_w2_r7.cpp:234` fails with `invalid conversion from 'const double*' to 'double*'`"——主干构建红约十小时 |
| 门禁的构建目标是一张写死的清单 | `scripts/local-gate.sh:136`：`TARGETS_OVERRIDE="test_run_history_cross_project test_run_record_export cli_history_export_fixture test_run_history_dialog test_run_rerun test_run_record test_run_record_store cli_history_fixture test_theme_selector_parity sicnu_geo_rs_cli surface_mcp_host test_cli_history_dispatch"`；主干上不存在 `scripts/dev/affected_targets.py` |
| 翻译门禁在主干上为红 | PR #3043（MERGED 2027-01-01）正文："`local-gate.sh --fast` → exit 1，7 步中 6 步 PASS……唯一红步 translations（17 个问题）。其中 14 个在本分支基线上就已存在（master 自身在该步为红），3 个是本 PR 新增的 `tr()` 字符串" |
| 合并前的主干 | `git log --merges`：`96a3e27ff`（#3050 的合并提交）与 `6d6d8ddb9`（#3051 的合并提交）；`96a3e27ff^1` 即两条 PR 合入前的主干 |
| 开放 PR 与 issue | `gh pr list --state open` → 0 条；`gh issue list --state open` → 仅 #2857 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| L1（R1–R2） | 编译验证与修复 | 集合 S → 受影响目标集合；从空构建树构建；编译错误逐条"文件 / 错误 / 修复 / 正文依据"；全部受影响目标构建退出码 0 |
| L2（R3–R5） | 测试运行与裁决 | 每个受影响测试目标运行一次；失败逐条 `fixed` / `baseline-red`（附父提交上的同一失败）/ `assertion-updated`；#3051 的新用例通过 |
| L3（R6） | 门禁受影响目标自举 | `scripts/dev/affected_targets.py` + 单测；`local-gate.sh` 构建步取"默认消费者 ∪ 受影响目标"；临时工作树上的拦截实验 |
| L4（R7） | 翻译与分层 | `.ts` 经 lupdate 流程再生成并填译，检查器退出码 0；`TIMEOUT ≥ 300` 且 `FAST` 的登记清零 |
| R8 | 补跑与台账 | 超时项补跑；`docs/development/master-residuals.md` 记录逐条处置；PR_BODY |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 集合 S 与基点 + 映射手段现状 + 翻译与标签现状 + GOAL/BASELINE 落盘 | 30 |
| 1–4（R1–R8，每轮 24） | 内循环：R1–R2 工作包 L1；R3–R5 工作包 L2；R6 工作包 L3；R7 工作包 L4；R8 补跑与台账 | 192 |
| 5 | 认证（最终 rebase 后重新构建并运行全部修复所涉目标；`local-gate --fast`）+ 文档 | 46 |
| 6 | 交叉复核（3 只读子代理） | 46 |
| 7 | 复核发现修复 + Rebase + PR | 46 |

内循环协议（每轮）：① 取当前工作包的下一批目标 → ② 构建 / 运行并保存首条错误原文 → ③ 归因（PR 引入 / 合入前即红 / 环境）→ ④ 最小修复或登记 → ⑤ 定向复跑（先 `ctest -N` 记匹配数）→ ⑥ commit → ⑦ 在 EVIDENCE.md 轮次表回填。循环出口：L1–L4 全部有结果 / 达到 rounds<=8 / 阶段包线用尽。工作包 L2 在 L1 的编译错误全部处置（修复或标 `blocked-by-redesign`）之后才开始。

## Required planning files

`.planning/landing-verify-uncompiled-merges-202701/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含集合 S、受影响目标集合、合并前基点、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 集合 S 全部被编译过 → BASELINE.md 列出集合 S 的每个文件与编译它的至少一个目标；`python3 scripts/dev/affected_targets.py --since 96a3e27ff^1 --build .build/linux-dev` 的输出包含所有这些目标；对输出的全部目标执行 `cmake --build --preset linux-dev --target …` → 退出码 0（命令与摘要粘入 EVIDENCE.md）；该构建与本 track 修复所涉每个测试目标的运行，须在最终 rebase 之后重做一次并各自留下命令与退出码。
2. 编译修复可核查 → PR_BODY 有一张"文件 / 编译错误（首条原文）/ 修复 / #3050 或 #3051 正文中的一句依据"的表；`blocked-by-redesign` 的事项在 PR_BODY 顶部单独列出（可为空）。
3. 受影响测试有结局 → BASELINE.md 的受影响测试目标表中，每个目标有：`ctest -N -R '<目标>::'` 的匹配数、一次定向运行的结果；每条失败有处置——`fixed`（附修复后通过的输出）、`baseline-red`（附父提交临时工作树上同一目标的失败原文，二者逐字一致）、`assertion-updated`（附"旧断言 → 新断言 → 正文依据"）、`timeout`（附单独归因）。
4. #3051 的新用例成立 → `ctest -N -R 'test_workspace_services::'` 匹配数 ≥ 1，运行 100% passed，输出中含 `keep-me` 所在的用例名。
5. 门禁能拦住编不过的新测试 → 在临时工作树中加入一个含编译错误的测试目标并注册，**不传 `--targets`** 运行 `bash scripts/local-gate.sh --fast` → 构建步 FAIL、脚本退出码非 0；移除后同一命令 → 退出码 0（两份摘要粘入 EVIDENCE.md）。若工作包 L3 因开放 PR 已覆盖而让出，本条改为在 PR_BODY 写明"工作包 L3 未做"及让位对象。
6. 推导脚本可用且不静默回退 → `python3 -m unittest tests/test_affected_targets.py -v` → 全部通过；在未改动的树上 `python3 scripts/dev/affected_targets.py --build .build/linux-dev --base origin/master` 的输出恰为默认消费者清单；临时把 `compile_commands.json` 改名为不可读后运行门禁 → 构建步 FAIL 且输出含原因（实验记录于 EVIDENCE.md，随后还原）。
7. 翻译与标签 → `python3 scripts/check_translation_freshness.py --repo-root .` → 退出码 0（输出粘入 EVIDENCE.md）；`git diff origin/master -- resources/translations/sicnu_zh_CN.ts` 只新增条目与译文，不改动既有译文；BASELINE.md 清单中的每一条测试登记不再同时含 `TIMEOUT ≥ 300` 与 `LABELS FAST`（复查脚本输出粘入 EVIDENCE.md）。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0，七步摘要粘入 EVIDENCE.md；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；EVIDENCE.md 中不出现 `run_fast_suite.py`。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/landing-verify-uncompiled-merges-202701/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/landing-verify-uncompiled-merges-202701/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-landing-verify-uncompiled-merges-202701 -b zcode/landing-verify-uncompiled-merges-202701 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/landing-verify-uncompiled-merges-202701/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/landing-verify-uncompiled-merges-202701`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/landing-verify-uncompiled-merges-202701 --title "fix(build): #3050 / #3051 未经编译合入的落地验证与修复 · 门禁受影响目标自举 · 翻译门禁收口" --body-file .planning/landing-verify-uncompiled-merges-202701/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（主干在空构建树上连 configure 都失败且归因不到这两条 PR、需要重新设计的事项使受影响目标无法整体构建、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已处置与未处置的编译错误和测试失败、失败步骤原文、退出码），向用户报告后停止。
