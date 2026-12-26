# GOAL — 05 · 基础完善：测试构建债 · 249 个被测试直接编译的生产源收敛为共享测试夹具库

/goal-loop  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/foundation-test-build-debt-202612` (worktree `../exp-rs-foundation-test-build-debt-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 这是一个封闭清单的循环：清单 = `tests/CMakeLists.txt` 里被 ≥ 2 个测试目标直接编译的生产 `.cpp`，按被编译次数从高到低处理。
> **Write scope:** `tests/CMakeLists.txt`（仅：新增少量 `OBJECT` / `STATIC` 测试夹具库目标；把各测试目标源列表里对应的生产 `.cpp` 替换为链接该夹具库；`sicnu_add_test` 一族的辅助函数签名保持不变，或在新增可选参数的情况下向后兼容）；`tests/support/**`（仅新增夹具库所需的桩与测试辅助）；`tests/cmake/**` 或 `cmake/SicnuTestEnv.cmake`（仅新增辅助函数，不改既有函数行为）；`scripts/dev/test_build_debt.py`（新：统计"被 ≥ 2 个测试直接编译的生产源"并输出清单，命中数 > 阈值时退出码 1）；`docs/development/test-build-layout.md`（新）；`.planning/foundation-test-build-debt-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #2882 改动的文件（Phase 0 取清单；其 15 个测试文件的**源码**不改——本 track 只改它们在 `tests/CMakeLists.txt` 中的源列表行，这些行与 #2882 的 `.cpp` 改动不在同一文件）；`src/**`（**不改任何生产源**——若某个 `.cpp` 无法在不改源的前提下进入夹具库，例如含有 `main`、静态初始化副作用或与测试桩冲突的定义，该文件标 `needs-source-seam` 并列入暂缓表，交后续 track）；`pi/**`、`vendor/**`；`cmake/modules.json`、`cmake/SicnuModules.cmake`（测试目标不在模块注册表的校验范围内——Phase 0 复核确认）
> **Baseline captured:** 2026-12-26 · `origin/master` = `8e5b6a368`（2026-12-26）· open PRs 1（#2882）· `tests/CMakeLists.txt` 约 24,725 行、1,669 个 Catch2 二进制

## Mission

每条 track 都在为同一件事付账：改一行产品代码，然后等二进制重编。#2882 的作战图把这件事写成了经验——"实证树快速通道价值持续：`test_rs_operators` 大二进制构建 ~10min 一波"；全量快速套件每次要约 100 分钟。根因之一在构建图里，而且是可测的：

- `tests/CMakeLists.txt` 里的测试目标**直接把生产 `.cpp` 编进自己的可执行文件**，而不是链接生产库。在 `origin/master` 上，被这样引用的生产 `.cpp` 共 **249 个**。
- 其中被重复编译的相当多：`${CMAKE_SOURCE_DIR}/src/app/widgets/rs_scan_pool.cpp` 出现在 **44** 个测试目标里、`src/app/shell/gui_job_adapter.cpp` 31 个、`src/app/workbench/workbench_host.cpp` 29 个、`selection_context.cpp` 27 个、`dialog_utils.cpp` 27 个、`src/agent/mcp_server.cpp` 23 个、`src/app/shell/processing_job_adapter.cpp` 23 + 12 个、`operator_preflight.cpp` 15 个、`gdal_dataset_wrapper.cpp` 12 个、`output_retention.cpp` 与 `output_export.cpp` 各 11 个。也就是说 `rs_scan_pool.cpp` 每改一次，有 44 个测试二进制要重新编译它。
- #2876 的 REVIEW 把它列为债务："`sicnu_add_test` 固定链接 9 库重栈（376 个目标），451 个重栈二进制 + ~265 个直接编译生产 `.cpp` 的测试"；#2879 也提到同一惯例："`digest.cpp` 现在被编入 16 个库目标…和 3 个测试目标…'一份源码多处编译'的既有惯例"。

这类"同一份源码在几十个目标里各编一遍"的做法，通常起初是为了让测试链接到一个隔离的副本（带测试桩、不受生产库的其它符号影响）。所以本 track 的做法不是简单地改为链接生产库——那会改变测试的隔离语义——而是**把被重复编译的那份源码编成一个共享的测试夹具库**（每个夹具库对应一组总是一起出现的生产源 + 桩），测试目标链接它。隔离语义不变（同一份源、同样的桩），但每个夹具库只编译一次。

做完之后：被 ≥ 2 个测试直接编译的生产源从基线数量降到 0，或剩余每条都有书面理由（`needs-source-seam`：必须改源才能入库）；测试目标数量与测试用例不变（1,669 个二进制的用例集合逐一对应）；改一个高频源码后需要重编的测试目标数显著下降（以实测的 `ninja -n` 步数对比写入证据）；`scripts/dev/test_build_debt.py` 使这项债可以在本地被度量，并在回归时报警。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8e5b6a368..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。若 #2882 仍开放：其 22 个文件列入 `OWNED_BY_OPEN_PR` 表；其中 15 个测试文件（`test_cn_products.cpp`、`test_experiment_debugger.cpp`、`test_gdal_errors.cpp`、`test_platform7_library.cpp`、`test_r31_t01_model_identity.cpp`、`test_r35_t04_resume_store.cpp`、`test_rs_operators.cpp`、`test_runtime_pool_recovery_r5.cpp` 等）**对应的测试目标在本 track 中暂缓**——它们在 `tests/CMakeLists.txt` 里的源列表行可能在 #2882 的后续提交里变化，等其合入后再处理。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/` 与前序记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`.planning/modularize-project-202612/REVIEW.md` 第 13 行与 §6（测试构建的规模与债务描述）；`.planning/master-test-burndown-202612/TRIAGE.md`（经 `gh pr diff 2882`；其中关于大二进制构建成本的经验）；`tests/CMakeLists.txt` 第 1–420 行（`sicnu_add_test`、`sicnu_discover_tests`、`sicnu_add_source_contract_test` 等辅助函数的实现与"9 库重栈"的含义）；`.planning/foundation-test-portability-and-provenance-202612/PR_BODY.md`（#2867 对 `tests/CMakeLists.txt` 的改动方式，避免回退其 LABELS 修正）。
5. 债务清单写入 BASELINE.md：先写 `scripts/dev/test_build_debt.py`，解析 `tests/CMakeLists.txt`（处理 `${CMAKE_SOURCE_DIR}/src/...` 与 `../src/...` 两种写法，以及列表变量），输出每个被测试直接编译的生产 `.cpp` 及其出现次数与所属测试目标；筛出次数 ≥ 2 的条目，按次数降序列表（基线预期：249 个不同文件，其中被编译 ≥ 2 次的构成工作清单）。
6. 语义盘点写入 BASELINE.md：对清单前 20 项，逐个查清它们为什么被直接编译——是否为了隔离（配合 `tests/support/` 下的桩）、是否因为生产库不可链接（GUI 依赖、`main` 冲突）、还是历史遗留；按"总是一起出现"分组，得到夹具库的候选划分。
7. 本机基线度量写入 BASELINE.md：完整配置后，选取清单第 1 项（`rs_scan_pool.cpp`），`touch` 该文件后 `ninja -n -C build-dev` 统计需要重编的目标数与步骤数（干跑，不实际编译）；再对一个未被直接编译的普通生产源做同样的统计作为对照。
8. 落盘 `.planning/foundation-test-build-debt-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable）

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-test-build-debt-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算债务清单与前 20 项的语义分组）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：夹具库是否改变了测试的隔离语义——静态初始化顺序、单例状态在测试间的共享、桩的可见性；`OBJECT` 库的 position-independent-code 与链接顺序；是否误删了某个测试目标独有的源；是否出现同一符号在夹具库与生产库中双重定义后被链接器静默择一）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-test-build-debt-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 本 track 不要求全量构建全部测试目标：每轮只构建被该轮改动影响的测试目标（`cmake --build build-dev --target <t1> <t2> … -j2`）。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不跑全量快速套件**；每轮对该轮改动的全部测试目标运行一次。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 先写债务度量脚本（红：命中数 > 0），每轮让计数下降 | R1–R9 |
| `.agents/skills/codebase-design/SKILL.md` | 夹具库的划分：按"总是一起出现"分组，保持隔离语义 | R1 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R9, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（`tests/CMakeLists.txt` 是公共文件，且 #2882 合入时会改） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：债务清单以 `scripts/dev/test_build_debt.py` 的解析结果为准；夹具库的划分以 BASELINE.md 的语义分组为准；测试目标与用例集合以 Phase 0 的 `ctest -N` 输出为准（约 1,669 个二进制），收尾时逐一比对。
2. **失败项处置**：某个生产 `.cpp` 必须与不同测试各自的桩配对、无法进入共享夹具库 → 保留原样，标 `needs-source-seam` 并写明需要什么样的接缝；进入夹具库后出现双重定义或静态初始化顺序变化 → 回退该组，改用 `OBJECT` 库或拆小分组，仍不行则 `needs-source-seam`；某测试目标属于开放 PR #2882 的文件 → 暂缓；夹具库导致某个测试从通过变为失败 → 回退该测试目标的源列表并记录，不修改测试源码去适配。
3. **命名/编号**：夹具库目标 `test_fixture_<group>`（`STATIC`，源为该组生产源 + 桩）；度量脚本 `scripts/dev/test_build_debt.py`（`--json`、`--min-count N`，默认 N = 2）；文档 `docs/development/test-build-layout.md`；不新增 ADR。
4. **资源与超时**：每轮处理一个分组或 ≤ 12 个测试目标；单轮构建 + 定向测试 ≤ 30 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（`qgis_core` / `qgis_gui` 巨石、58 条前向引用、`sicnu_add_test` 固定链接的 9 库重栈本身）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 测试构建的规模 | `.planning/modularize-project-202612/REVIEW.md:13`："`tests/CMakeLists.txt` 24,725 行；1,669 个 Catch2 二进制 + 24 fixture；`sicnu_add_test` 固定链接 9 库重栈（376 个目标），451 个重栈二进制 + ~265 个直接编译生产 `.cpp` 的测试" |
| 被测试直接编译的生产源数量 | `git grep -h -o -E 'src/[a-z_]+/[A-Za-z0-9_/.-]+\.cpp' origin/master -- tests/CMakeLists.txt \| sort -u \| wc -l` → 249 |
| 重复编译最严重的几项 | 同一统计按出现次数：`src/app/widgets/rs_scan_pool.cpp` 44、`src/app/shell/gui_job_adapter.cpp` 31、`src/app/workbench/workbench_host.cpp` 29、`selection_context.cpp` 27、`src/app/dialogs/dialog_utils.cpp` 27、`../src/app/shell/processing_job_adapter.cpp` 23、`../src/agent/mcp_server.cpp` 23、`dialog_help_catalog.cpp` 21、`operator_preflight.cpp` 15、`gdal_dataset_wrapper.cpp` 12 |
| 构建成本的实际影响 | `.planning/master-test-burndown-202612/TRIAGE.md`（经 `gh pr diff 2882`）："实证树快速通道价值持续：test_rs_operators 大二进制构建 ~10min 一波" |
| 该债务被两度记录 | `REVIEW.md` §6："测试 9 库重栈 451 个 + 265 个直接编译生产源码的测试"；`.planning/arch-debt-layer1-digest-verify-include-202612/PR_BODY.md`（#2879）："`digest.cpp` 现在被编入 16 个库目标…和 3 个测试目标…'一份源码多处编译'的既有惯例" |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → 仅 #2882（22 个文件，其中 15 个测试 `.cpp`）；本 track 不改任何 `.cpp`，只改 `tests/CMakeLists.txt` 的源列表行——但这 15 个测试的目标行暂缓 |
| 测试辅助函数的位置 | `tests/CMakeLists.txt:103` `sicnu_discover_tests`、`:209` `sicnu_add_test`、`:259` `sicnu_add_source_contract_test`、`:350` / `:372` 两个 qgis contract 变体 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 度量脚本与清单 | `scripts/dev/test_build_debt.py`；基线清单（次数 ≥ 2 的生产源及其测试目标）；前 20 项的语义分组；干跑对照度量 |
| B（R2–R3） | 高频组 | 清单前 20 项按分组建立 `test_fixture_<group>`；对应测试目标改为链接；逐目标构建与运行 |
| C（R4–R8） | 中低频组 | 清单其余条目按出现次数降序逐组处理；每轮 ≤ 12 个测试目标 |
| D（R9） | 暂缓与例外 | #2882 合入后处理其测试目标；`needs-source-seam` 的条目列表与所需接缝说明 |
| E（R10） | 收口 | 用例集合比对（`ctest -N` 前后一致）；干跑对照的复测；`docs/development/test-build-layout.md`；PR_BODY |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 度量脚本 + 清单与语义分组 + 干跑对照 + GOAL/BASELINE 落盘 | 22 |
| 1–4（R1–R10，每轮 26） | 内循环：R1 度量；R2–R3 高频组；R4–R8 中低频组；R9 暂缓与例外；R10 收口 | 260 |
| 5 | 用例集合比对 + 文档 + 认证 | 34 |
| 6 | 交叉复核（3 只读子代理） | 22 |
| 7 | 复核发现修复 + Rebase + PR | 22 |

内循环协议（每轮）：① 从清单取一个分组 → ② 为该组建夹具库（红：`test_build_debt.py` 计数尚未下降）→ ③ 把该组涉及的测试目标改为链接夹具库 → ④ 构建这些目标并运行（`-j2`）→ ⑤ `python scripts/dev/test_build_debt.py` 确认计数下降 → ⑥ commit → ⑦ 更新 EVIDENCE.md 轮次表。循环出口：清单为空或剩余条目均有 `needs-source-seam` / 暂缓理由 / 达到 rounds<=10 / 阶段包线用尽。

## Required planning files

`.planning/foundation-test-build-debt-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含债务清单、语义分组、干跑对照）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 度量脚本可用 → `python scripts/dev/test_build_debt.py --json` → 退出码 0 且输出每个生产源的被编译次数；`--min-count 2` 的命中数写入 EVIDENCE.md。
2. 债务下降 → 收尾时 `python scripts/dev/test_build_debt.py --min-count 2` 的命中数为 0，或剩余每条在 PR_BODY 的「needs-source-seam」或「暂缓」表中（附所需接缝说明）。
3. 用例集合不变 → `ctest -N` 的测试总数与名称集合在改动前后一致（把前后两份 `ctest -N --show-only=json-v1` 的名称集合做差，差集为空；写入 EVIDENCE.md）。
4. 改动的测试目标全部通过 → 每轮改动过的测试目标在本机 `QT_QPA_PLATFORM=offscreen ctest -R '<名称正则>' -j1` → 100% passed（基线上已红的用例逐条标注归属，不计入本 track）。
5. 隔离语义不变 → 被改动的每个测试目标在其夹具库建立前后各运行一次，两次结果一致（通过 / 失败 / 跳过的集合相同）；抽查 5 个目标用 `nm` 确认关键符号只来自夹具库或生产库之一。
6. 收益有度量 → `touch src/app/widgets/rs_scan_pool.cpp && ninja -n -C build-dev` 的待重编目标数与步骤数，相对 Phase 0 的基线下降（数字与命令写入 EVIDENCE.md）。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出「分组与夹具库」「needs-source-seam」「暂缓」三张表；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- src` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-test-build-debt-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-test-build-debt-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-test-build-debt-202612 -b zcode/foundation-test-build-debt-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-test-build-debt-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；#2882 合入后立即 rebase 一次并处理其测试目标；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md；随后运行 `bash scripts/local-gate.sh --fast`（若 01 尚未合入导致其 `node` / `translations` 两步失败，如实记录并附 `--skip node,translations` 的结果，不改脚本）。
6. `git push -u origin zcode/foundation-test-build-debt-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-test-build-debt-202612 --title "test(cmake): 测试构建债 —— 被重复编译的生产源收敛为共享测试夹具库" --body-file .planning/foundation-test-build-debt-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、债务现状、失败步骤原文、退出码），向用户报告后停止。
