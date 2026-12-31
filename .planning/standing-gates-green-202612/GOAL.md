# GOAL — 01 · 基础完善：常设门禁转绿 —— Phase 8 门禁入汇总 · 模块图补全 · 包含方向与摘要的单一归属

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/standing-gates-green-202612` (worktree `../exp-rs-standing-gates-green-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 的每一条验收都是"某道常设门禁在干净检出上退出码 0"。上一条 track（#3018）把这些门禁接成了常设检查并如实保持其红；本 track 把红的原因逐项消掉——不修改门禁的判定规则来迁就现状。
> **Write scope:** `cmake/modules.json`（`cli.depends_on` 补全；`sicnu_cli_{core,commands,io}` 与 `sicnu_suitability_{core,criteria,adapters}` 从 `excluded_targets` 移入所属模块的 `targets`；仅此）；`cmake/SicnuModules.cmake`（仅当覆盖校验对新增的链接边需要一条与既有规则同等严格的声明时）；`scripts/dev/modules.py`（仅 `foreach` 创建目标的识别，且仅当工作包 B 选择"教解析器"而非"改写 CMake"时）；`scripts/dev/check_phase8_processing_shell.py`（仅两个期望常量）；`scripts/dev/check_module_includes.py`（仅当接入常设检查后暴露出脚本自身的缺陷，每处附复现）；`tests/test_phase_gates.py`（在 `GATES` 表追加 Phase 8 一行）；`src/suitability/CMakeLists.txt`（`foreach` 改为显式的三条 `add_library`，源清单不变）；`src/platform/CMakeLists.txt`（新增承载 `digest.cpp` 的目标）与 `src/{faultlab,grader,planner,preflight,processing,repair_planner,science_context,verification}/CMakeLists.txt`（仅把"直接编译 `platform/digest.cpp`"改为链接该目标）；`src/planner/sha256_util.h`、`src/preflight/sha256.h`、`src/repair_planner/repair_sha256.h`（删除）及 `src/planner/**`、`src/preflight/**`、`src/repair_planner/**` 中指向这三个头的 `#include` 行；`src/platform/digest.h`（仅第 19 行注释）；`src/help/**` 中 6 处向上包含 `app_shell` 的语句，以及为消除这 6 处而新增或下沉的声明文件（位置由 Phase 0 的门禁输出决定，默认落在 `src/help/` 或其下层）；`src/processing/framework/agent_workflow_executor.cpp`、`src/processing/framework/tool_call_dispatcher_task_center.cpp` 中向上包含 `task_center.h` 的语句，以及为此新增的接缝头（默认 `src/processing/framework/task_center_seam.h`，做法照 #3002 的 `output_commit_seam.h`）；`tests/**`（新增：接缝的行为测试、三个旧头已删除的 `__has_include` 钉、被改目标的既有套件；`tests/CMakeLists.txt` 只追加本 track 的注册行）；`docs/architecture/module-map.md`、`docs/repo-layout.md`（经 `modules.py graph --format markdown` 再生成）、`scripts/dev/README.md`；`docs/adr/0218-single-digest-and-verify-core.md`（仅在末尾"后续"段追加一行）；`.planning/standing-gates-green-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #3019 的文件（Phase 0 取清单；已知为 `tests/CMakeLists.txt` 之外的 15 个文件与 `docs/development/master-residuals.md`——后者本 track 不写）；门禁脚本的判定规则（`check_module_includes.py` 的阈值、`check_phase*_*.py` 的覆盖/去重/PIC/隔离守卫逻辑）；`cmake/SicnuDomains.cmake`、`cmake/SicnuFeatureFlags.cmake`；`src/core`、`src/gui`（QGIS 上游）；`src/agent/**`；`pi/**`、`vendor/**`
> **Baseline captured:** 2026-12-29 · `origin/master` = `8ef6a2daa`（2026-12-29）· open PRs 1（#3019）· `phase_gates` 汇总 13 行中 1 行红；`check_phase8_processing_shell.py` 自 #3002 合入起在主干上失败

## Mission

模块注册表（#2876）与组件化 Phase 0–8（#2993–#3001、#3015）把二十多个库拆成了 `OBJECT` 子目标，并给每个阶段配了门禁脚本。#3018（今天合入）做完了两件收尾：把 108 个未登记的子目标中的 105 个登记进注册表，并把七个阶段门禁接成常设 CTest `phase_gates`（`LABELS SLOW`）。它的正文同时如实列出了**合并后主干上仍然红着的部分**——这些就是本 track 的封闭清单：

| # | 红项 | 现状（`origin/master` = `8ef6a2daa`） |
| --- | --- | --- |
| R1 | `phase_gates` 的 13 行汇总中唯一红行：`check_module_includes --build` | 退出码 1：**2 条向上跨层包含边 / 7 个点位**（`app_help → app_shell` 6 处、`processing → task_center` 1 处）；**`platform/digest.cpp` 被 9 个已登记目标重复编译**（`sicnu_platform`、`rs_processing_framework` 与 faultlab / grader / planner / preflight / repair_planner / science_context / verification 的 7 个子目标） |
| R2 | `check_phase8_processing_shell.py` 不在 `phase_gates` 汇总里，且自 #3002 合入起在主干上失败 | `rs_processing_framework has 30 .cpp TUs (expected 31)`、`total split TUs=259 (expected 260)`——#3002 的 `0ea2d21528` 从该子目标删掉了 `contracts/scientific_contracts.cpp`，#3015 的门禁期望值没有同步；`scripts/dev/check_phase8_processing_shell.py:42` 的 `expected_tu_count` 仍为 260 |
| R3 | `sicnu_cli_{core,commands,io}` 无法登记 | 链接集引用 10 个未在 `cli.depends_on` 声明的模块（当前声明 10 个：agent、contracts、data、experiment、operators、platform、plugins、processing、python、sdk），登记即 configure FATAL；三条以带理由的 `excluded_targets` 落地 |
| R4 | `sicnu_suitability_{core,criteria,adapters}` 无法登记 | `src/suitability/CMakeLists.txt:64-70` 经 `foreach` 变量名创建，`modules.py check` 的文本解析器看不见它们；同样以 `excluded_targets` 落地 |
| R5 | 三份摘要包装头仍在 | `src/planner/sha256_util.h`、`src/preflight/sha256.h`、`src/repair_planner/repair_sha256.h`——#3002（ADR 0218）删了另外三份，这三份在其写权限之外；`src/platform/digest.h:19` 的注释仍提到已删除的 `lab/sha256.h` |
| R6 | `modules.py includes` 报告的 3 对 `depends_on` 闭包缺失 | faultlab / grader / repair_planner → platform |

做完之后：`ctest -R '^phase_gates$'` 的汇总里每个脚本一行、全部退出码 0，Phase 8 门禁在列；`module_registry` 仍绿且 `excluded_targets` 回到 #3018 之前的 4 条；`check_module_includes --build` 报告的向上包含边为 0、重复编译项为 0；三份包装头删除、全部调用方直接使用 `sicnu::digest`；模块图与文档再生成。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8ef6a2daa..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；与本文 Write scope 重叠的文件（已知：#3019 的 `tests/CMakeLists.txt`、`.gitignore`）上，本 track 的改动限于自己的若干行；#3019 合入后立即 rebase。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序记录：`gh pr view 3018`（正文顶部 4 条 `P1 (out of scope)`、表 3「主干真实违规表」、`DECISIONS.md` 中关于 `excluded_targets` 的六条理由——本 track 要把这六条理由逐条"兑现"成登记）；`gh pr view 3002`（正文「§6 留待后续的债务」：门禁对 `OBJECT` 组合的读取是文本启发式、算法契约头的归宿、三份包装头、`modules.py includes` 的 3 对缺失；以及 WP C 抽接缝的做法）；`gh pr view 3015`（Phase 8 门禁的设计与它声明的期望值）；`gh pr view 2993`（Phase 0：`check_module_includes.py` 的三项指标、`digest.cpp` 重复编译的由来）；`.planning/module-registry-completeness-202612/{BASELINE.md,DECISIONS.md,EVIDENCE.md}`；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`。
5. **门禁基线原样落盘**：配置完成后依次运行并粘入 BASELINE.md（含退出码与完整输出）——`python3 scripts/dev/check_module_includes.py --build .build/linux-dev`；`python3 scripts/dev/check_phase8_processing_shell.py --build .build/linux-dev`；`ctest -N -R '^phase_gates$'` 后 `ctest -R '^phase_gates$' -j1`；`ctest -N -R '^module_registry$'` 后 `ctest -R '^module_registry$' -j1`；`python3 scripts/dev/modules.py includes`；`python3 scripts/dev/modules.py check`。对 `check_module_includes` 的 7 个点位逐个记录：文件、行、被包含的头、它所属的模块与层。
6. 结构盘点写入 BASELINE.md：(a) `src/cli/CMakeLists.txt:140-178` 三个 cli 子目标的完整链接集 → 缺失的 10 个模块名单、各自层号、补入 `cli.depends_on` 后是否成环；(b) `src/suitability/CMakeLists.txt` 的 `foreach` 体与三个源清单变量；(c) 8 个直接编译 `platform/digest.cpp` 的 `CMakeLists.txt` 各自为何不链接 `sicnu_platform`（是否因为 `sicnu_platform` 依赖 Qt 而这些消费方是 Qt-free 的 L0 库）——这决定新承载目标必须是 Qt-free；(d) 三份包装头的全部 `#include` 方；`src/platform/digest.{h,cpp}` 自身是否依赖 Qt；(e) `test_build_wiring_drift` 的现状（`ctest -N -R test_build_wiring_drift` 匹配数与运行结果；规则 11 的 offender 数——#3015 披露其 oracle 不追踪 `$<TARGET_OBJECTS:>`）。
7. 落盘 `.planning/standing-gates-green-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/standing-gates-green-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作包，按已完成部分走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成项。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算 7 个点位、10 个缺失模块及其层号、digest 的 8 个消费点与 Qt-free 约束）；#2 = 对抗审查 + 终审（P0/P1：`depends_on` 补全是否把一条本应被拒的链接边"合法化"——逐条核对 10 个模块各自被哪个 cli 目标的哪条 `target_link_libraries` 实际引用；`digest.cpp` 改为共享目标后，同一符号是否可能进入同一个可执行文件两次而违反 ODR；删除包装头是否改变了任何调用方的重载解析或命名空间可见性；接缝是否只是把向上包含换成了等价的隐式依赖；门禁的判定规则有没有被改动）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/standing-gates-green-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 本 track 改动链接图，收尾须完成一次全量构建（退出码 0）。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 摘要单一归属的目标形态；6 处向上包含是"下沉声明"还是"抽接缝" | 0–2 |
| `.agents/skills/tdd/SKILL.md` | 每消掉一个点位前先有红的门禁输出，后有绿的复跑 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | 终审的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`cmake/modules.json` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：模块归属与层号以 `cmake/modules.json` 为准；`excluded_targets` 只保留确属"不是链接期库模块"的目标（#3018 之前的 4 条）；`digest.cpp` 的承载目标命名 `sicnu_digest`（`src/platform/CMakeLists.txt`，STATIC，零 Qt 依赖，仅 `digest.{h,cpp}`）；接缝做法照 #3002 的 `output_commit_seam.h`（声明在被消费层、实现留在原处、链接边不变）。
2. **失败项处置**：某个 cli 子目标的链接集补入 `depends_on` 后成环或跨层 → 该目标保留在 `excluded_targets` 并把理由从"无法登记"改写为具体的环或跨层边（写明两端模块），其余照常登记；`foreach` 的处置取"改写为三条显式 `add_library`"（源清单、属性、安装规则逐字不变），不改解析器；`app_help → app_shell` 的 6 处 → 被包含的声明若只被 `src/help` 消费则把声明下沉到 `src/help`，否则抽接缝；`processing → task_center` 的 1 处 → 抽接缝；`check_module_includes.py` 的重复编译判定若在共享目标下仍判红（例如它按"符号出现在多个目标"而非"源文件被多个目标编译"判定）→ 属脚本缺陷，按 Write scope 修正并附修复前后输出；`test_build_wiring_drift` 的规则 11 在本 track 后 offender 数不得增加，减少了如实记录，规则本身的 oracle 缺陷（不追踪 `$<TARGET_OBJECTS:>`）不在本 track 修。
3. **命名/编号**：新目标 `sicnu_digest`；接缝头 `src/processing/framework/task_center_seam.h`；新测试 `tests/test_task_center_seam.cpp`、`tests/test_digest_wrappers_removed.cpp`；不新增 ADR，只在 ADR 0218 末尾"后续"段追加一行。
4. **资源与超时**：门禁脚本单次 ≤ 4 分钟；增量构建每个工作包 ≤ 40 分钟；全量构建 ≤ 150 分钟；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（Header SCC 2 个——脚本仅报告、不计入退出码；算法契约头的归宿；`composed_objects` 的文本启发式）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 门禁已常设、且有一行红 | PR #3018 正文 `P1 (out of scope)` 第 1 条："本 PR 把这道门禁接成常设检查（CTest `phase_gates`）并保持其红：`ctest -R '^phase_gates$'` 的 13 行汇总中 12 行绿，唯一红行就是它"；`tests/test_phase_gates.py` 的 `GATES` 表：元组为（脚本名、支持 `--build`、支持 `--repo`、超时秒），现有 7 行，不含 Phase 8 |
| Phase 8 门禁的期望值未同步 | PR #3018 `P1` 第 2 条："`scripts/dev/check_phase8_processing_shell.py` 自 #3002 合入起在主干上失败：`rs_processing_framework has 30 .cpp TUs (expected 31)`、`total split TUs=259 (expected 260)`…修法是把两个期望常量改为 30 / 259，并建议把它一并接入 `phase_gates`"；`scripts/dev/check_phase8_processing_shell.py:42`：`"expected_tu_count": 260` |
| 六个目标以"排除"落地 | `cmake/modules.json` 的 `excluded_targets` 现有 10 条：`exprs_sdk`、`layer_tree_plugin`、`processing_plugin`、`_sicnu_operators`（#3018 之前）与 `sicnu_suitability_{core,criteria,adapters}`、`sicnu_cli_{core,commands,io}`（#3018 新增）；`cli.depends_on` 现为 agent、contracts、data、experiment、operators、platform、plugins、processing、python、sdk |
| `suitability` 经 `foreach` 创建 | `src/suitability/CMakeLists.txt:64-70`：`foreach(_sub_tgt sicnu_suitability_core sicnu_suitability_criteria sicnu_suitability_adapters)` 内 `add_library(${_sub_tgt} OBJECT ${…_SOURCES})` |
| `digest.cpp` 的 8 个直接编译点 | `git grep -n 'platform/digest\.cpp' -- src cmake`：`src/faultlab/CMakeLists.txt:34`、`src/grader/CMakeLists.txt:11`、`src/planner/CMakeLists.txt:27`、`src/preflight/CMakeLists.txt:52`、`src/processing/CMakeLists.txt:133`、`src/repair_planner/CMakeLists.txt:26`、`src/science_context/CMakeLists.txt:21`、`src/verification/CMakeLists.txt:55` |
| 三份包装头仍在 | `git ls-tree origin/master -- src/planner/sha256_util.h src/preflight/sha256.h src/repair_planner/repair_sha256.h` → 三个均存在；PR #3002「§6」："planner / preflight / repair_planner 三份摘要包装头：写权限外，仍在使用"、"`src/platform/digest.h:19` 的注释仍提到已删除的 `lab/sha256.h`" |
| 3 对闭包缺失 | PR #3002「§6 留待后续的债务」："`modules.py includes` 的 3 对 depends_on 闭包缺失（faultlab/grader/repair_planner → platform）" |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → 仅 #3019（16 文件：`tests/CMakeLists.txt`、`tests/test_*.cpp`、`scripts/check_translation_freshness.py`、`tools/X-UI-02/baseline.json`、`docs/development/master-residuals.md` 等），不含本 track 的任何构建文件 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | Phase 8 门禁入汇总 | 期望常量 31 / 260 → 30 / 259（依据 `0ea2d21528`）；`GATES` 追加一行；`ctest -R '^phase_gates$'` 汇总含 Phase 8 且该行退出码 0 |
| B | 模块图补全 | `cli.depends_on` 补 10 个模块；三个 cli 目标登记；`suitability` 的 `foreach` 改显式；三个 suitability 目标登记；`excluded_targets` 回到 4 条；3 对闭包缺失消除；`module_registry` 绿 |
| C | 包含方向 | `app_help → app_shell` 6 处、`processing → task_center` 1 处 → 0；接缝行为测试；`check_module_includes --build` 的向上包含边为 0 |
| D | 摘要单一归属 | `sicnu_digest` 目标；8 个消费点改为链接；三份包装头删除、调用方改用 `sicnu::digest`；`digest.h:19` 注释；重复编译项为 0 |
| E | 收口 | 全量构建；模块图与 `docs/repo-layout.md` 再生成；`scripts/dev/README.md`；PR_BODY 的「红项 → 处置 → 证据」表 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 门禁基线落盘 + 结构盘点 + GOAL/BASELINE | 28 |
| 1 | 工作包 A | 20 |
| 2 | 工作包 B | 72 |
| 3 | 工作包 C | 84 |
| 4 | 工作包 D | 56 |
| 5 | 工作包 E + 认证（全量构建、`local-gate --fast`） | 40 |
| 6 | 交叉复核（3 只读子代理） | 36 |
| 7 | 复核发现修复 + Rebase + PR | 24 |

## Required planning files

`.planning/standing-gates-green-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含门禁基线输出、7 个点位表、10 个缺失模块表、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. Phase 8 入汇总 → `ctest -N -R '^phase_gates$'` 匹配数 = 1；`QT_QPA_PLATFORM=offscreen ctest -R '^phase_gates$' -j1` → 100% passed、退出码 0；汇总表中 `check_phase8_processing_shell` 在列且退出码 0。
2. 其余门禁随之为绿 → 同一份汇总中 `check_module_includes` 一行退出码 0；`python3 scripts/dev/check_module_includes.py --build .build/linux-dev` → 退出码 0，输出中向上跨层包含边 = 0、重复编译项 = 0（原始输出粘入 EVIDENCE.md）。
3. 模块图 → `ctest -N -R '^module_registry$'` 匹配数 = 1；`ctest -R '^module_registry$' -j1` → passed；`python3 scripts/dev/modules.py check` → 退出码 0；`cmake/modules.json` 的 `excluded_targets` 恰为 `exprs_sdk`、`layer_tree_plugin`、`processing_plugin`、`_sicnu_operators` 四条；`sicnu_cli_core`、`sicnu_cli_commands`、`sicnu_cli_io`、`sicnu_suitability_core`、`sicnu_suitability_criteria`、`sicnu_suitability_adapters` 各出现在且仅出现在一个模块的 `targets` 中；`python3 scripts/dev/modules.py includes` 不再报告 faultlab / grader / repair_planner → platform 的闭包缺失。
4. 链接边可核查 → PR_BODY 有一张"被补入的 10 个模块 × 引用它的 cli 目标 × 具体 `target_link_libraries` 行"的表；configure 与全量构建（`cmake --build --preset linux-dev`，`-j2`）→ 退出码 0。
5. 包装头删除 → `test ! -e src/planner/sha256_util.h && test ! -e src/preflight/sha256.h && test ! -e src/repair_planner/repair_sha256.h` → 退出码 0；`git grep -n -E 'planner/sha256_util\.h|preflight/sha256\.h|repair_planner/repair_sha256\.h' -- src tests` → 无输出；`ctest -N -R 'test_digest_unification|test_digest_wrappers_removed'` 匹配数 ≥ 2 且运行 100% passed。
6. 接缝有测试且不改变行为 → `ctest -N -R 'test_task_center_seam'` 匹配数 ≥ 1 且 100% passed；被抽接缝的两个 `.cpp` 的 diff 只含 `#include` 与限定名的改动。
7. 既有 oracle 不恶化 → `test_build_wiring_drift`（先 `ctest -N` 记匹配数）运行结果的失败断言数不多于 Phase 0 基线；数字前后写入 EVIDENCE.md。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- scripts/dev` 仅含 `check_phase8_processing_shell.py`、`modules.py`、`README.md` 与（若有）`check_module_includes.py`。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/standing-gates-green-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/standing-gates-green-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-standing-gates-green-202612 -b zcode/standing-gates-green-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/standing-gates-green-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/standing-gates-green-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/standing-gates-green-202612 --title "build: 常设门禁转绿 —— Phase 8 门禁入汇总、模块图补全（cli / suitability）、包含方向与摘要的单一归属" --body-file .planning/standing-gates-green-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（`cli.depends_on` 补全后 configure 持续失败且归因不到本 track、全量构建失败且归因不到本 track、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、各红项现状、失败步骤原文、退出码），向用户报告后停止。
