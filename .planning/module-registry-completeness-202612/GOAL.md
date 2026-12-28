# GOAL — 01 · 基础完善：模块注册表补全（108 个未登记库目标）· 把 Phase 3–7 的门禁脚本接进常设检查

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/module-registry-completeness-202612` (worktree `../exp-rs-module-registry-completeness-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** **启动条件**：本 track 改 `cmake/modules.json` 与 `tests/CMakeLists.txt`，而这两个文件正被开放 PR #3015（组件化 Phase 8）与 #3002（架构债务第二层）改动。Phase 0 第 3 步要求：先判定两条 PR 的处置状态——已合入则以合入后的主干为基线；仍开放则**只做不依赖这两个文件的工作包（C：门禁脚本接入的设计与 `scripts/dev/` 下的实现）**，并在其合入后 rebase 再完成 A、B。
> **Write scope:** `cmake/modules.json`（仅各模块的 `targets` 字段追加与 `excluded_targets` 追加；不改模块划分、`depends_on` 与 `layers`）；`cmake/SicnuModules.cmake`（仅当注册表的 schema 需要新增一个字段来登记 `OBJECT` 子目标与其父库的关系时——例如 `parent`，且向后兼容）；`tests/CMakeLists.txt`（仅新增若干 `add_test` 注册行：把 Phase 3–7 的门禁脚本、`check_domain_targets.py`、`check_module_includes.py` 接成 CTest，`LABELS SLOW`，带超时）；`tests/test_phase_gates.py`（新：一个驱动脚本，依次调用各阶段门禁并汇总退出码——便于只注册一个 CTest 条目）；`scripts/dev/check_phase3_assembly.py`、`check_phase4_domains.py`、`check_phase5_domains.py`、`check_phase6_heavy_domains.py`、`check_phase7_display_cli.py`、`check_domain_targets.py`、`check_module_includes.py`（仅当接入常设检查时暴露出脚本自身的缺陷：硬编码的期望清单与当前主干不符、对构建目录的假设、退出码不一致——每处修正须附复现）；`scripts/dev/modules.py`（仅 `check` 子命令对 `OBJECT` 子目标的识别，若其当前不把子目标算作"library target"）；`scripts/dev/README.md`（补"常设门禁"一节：每个脚本检查什么、如何单独运行、失败时看哪里）；`docs/architecture/module-map.md`（经 `modules.py graph --format markdown` 再生成）、`docs/repo-layout.md`（Modules 一节）；`.planning/module-registry-completeness-202612/`
> **Read-only:** `.github/workflows/**`；`src/**`（不改任何源码或 `CMakeLists.txt`——子目标的定义不动，只做登记）；`pi/**`、`vendor/**`；`cmake/SicnuDomains.cmake`、`cmake/SicnuFeatureFlags.cmake`（→ #3015）；`docs/adr/**`（→ 已合入的 #3009；本 track 不新增 ADR）
> **Baseline captured:** 2026-12-28 · `origin/master` = `535b0b2ba`（2026-12-28）· open PRs 2（#3002、#3015）· 模块注册表声明 78 个目标，主干上有 108 个库目标未登记

## Mission

#2876 建立了模块注册表（`cmake/modules.json`，51 个模块 / 6 层）与 configure 期校验（`cmake/SicnuModules.cmake`："每个 `src/**` 下的库目标都必须登记或显式排除"），并配了一个 CTest `module_registry`（`LABELS FAST`）。此后另一条线合入了组件化的 Phase 2–7：把二十多个库拆成了 `OBJECT` 子目标，每个阶段都带一个零依赖的门禁脚本。问题是**这些子目标从未被登记进注册表，而那些阶段门禁脚本也没有被接进任何常设检查**。

今天的实测（对 `origin/master` 的 `add_library(... OBJECT|STATIC|SHARED)` 与 `modules.json` 的 `targets` / `excluded_targets` 做差）：非 `INTERFACE` 的库目标共 185 个，**108 个未登记**——分布在 35 个 `CMakeLists.txt` 里：`src/gui` 8 个、`src/operators` 8 个、`src/geospatial` 5 个、`src/data` 4 个、`src/help` 4 个、`src/experiment` 4 个、`src/teaching_admin` 4 个、`src/science_context` 4 个、`src/verification` 4 个、`src/cli` 3 个、`src/contracts` 3 个、`src/dataset` 3 个、`src/faultlab` 3 个、`src/grader` 3 个、`src/planner` 3 个、`src/preflight` 3 个、`src/recipes` 3 个、`src/repair_planner` 3 个、`src/agent/autonomy` 3 个、`src/agentbench` 3 个、`src/app/classification` 3 个、`src/app/georeferencer` 3 个、`src/experiment/debugger` 3 个、`src/experiment_studio` 3 个、`src/verify_adapters` 3 个，以及 `src/agent`、`src/analysis`、`src/study`、`src/explain`、`src/plugins`、`src/workflow` 等处的其余子目标。

后果是双重的：

- **`module_registry` 这道 FAST 门禁在主干上一直是红的**——#3015 的正文把它列为"主干预存问题 1：`scripts/dev/modules.py check` exit 1，108 个 library target … is not in any module…问题集与基线逐项相同"；#3016 的全量套件收尾也把它列入"未通过（master 既有漂移）"。
- **阶段门禁只在各自的 PR 里被手动跑过一次。** 五个 `check_phase*.py`、`check_domain_targets.py`、`check_module_includes.py` 在 `tests/CMakeLists.txt` 与 `scripts/local-gate.sh` 中的出现次数都是 0。所以 Phase 7 的"孤儿头"规则缺陷（把私有伴生 `.cpp` 当成头、没有镜像 AUTOMOC 的配对规则）能让 `libqgis_gui` 链接失败合入主干，只能靠后来的热修 #3003 补救；Phase 0 的解环（把 `plugin_interface.h` 向上的包含删掉）让两个测试目标因 `RSOperator` 不完全类型而编不过，同样由 #3003 修补。

做完之后：108 个目标全部登记到各自所属的模块（或带理由地显式排除），`ctest -R '^module_registry$'` 在干净检出上通过；全部阶段门禁脚本接成常设 CTest（`LABELS SLOW`，一个汇总条目加可单独运行的驱动），在主干上通过；`scripts/dev/README.md` 有一节告诉下一条 track 这些门禁在哪里、怎么跑、失败了看哪里。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 535b0b2ba..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 处置判定（决定本 track 能否立即开始 A、B）：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。对 #3002 与 #3015 各取文件清单，与本文 Write scope 比对：`cmake/modules.json`、`tests/CMakeLists.txt`、`scripts/dev/README.md`、`docs/architecture/module-map.md`、`docs/repo-layout.md` 为重叠文件。若两者中任一仍开放 → 把重叠文件列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表，本 track 先执行工作包 C 中不涉及重叠文件的部分（门禁脚本的缺陷修正、`tests/test_phase_gates.py`），并在每次工作包 commit 后 rebase；重叠文件在 #3002 与 #3015 都合入（或关闭）之后才修改。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序记录：`gh pr view 2876`（模块注册表与校验的设计）、`gh pr view 2993`（Phase 0：`check_module_includes.py` 的三项指标）、`gh pr view 2994`–`gh pr view 3001`（Phase 1–7：各自新增的子目标与门禁脚本，记下每个脚本声明的检查项与它期望的子目标清单）、`gh pr view 3003`（主干红热修：两处回归的根因——它们正是"阶段门禁未常设"的实例）、`gh pr view 3015`（正文开头的 7 条"主干预存问题"）；`.planning/modularize-project-202612/{REVIEW.md,DECISIONS.md}`；`cmake/SicnuModules.cmake` 全文；`scripts/dev/modules.py` 的 `check` 子命令；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`。
5. 未登记目标清单写入 BASELINE.md：对 `origin/master` 的全部 `src/**/CMakeLists.txt` 提取 `add_library(<name> OBJECT|STATIC|SHARED)`，与 `modules.json` 的 `modules[].targets` 及 `excluded_targets[].target` 做差（`INTERFACE` 目标按既有排除惯例不登记）；逐条记录：目标名、所在文件、类型、其源文件所在目录（用于判定所属模块）、它的父库（子目标名与 Phase 各 PR 正文中的拆分表对照）。
6. 阶段门禁的基线运行写入 BASELINE.md：对七个脚本各运行一次（`--build build-dev` 形式与纯静态形式各一，若脚本支持），记录退出码与输出的头 20 行；特别记录哪些脚本在**当前主干**上失败以及失败项——这些失败分为"主干真实违规"与"脚本的期望清单已过期"两类，后者是本 track 要修的脚本缺陷。
7. `ctest -R '^module_registry$' -j1` 与 `ctest -R '^include_root_policy$' -j1` 的基线输出粘入 BASELINE.md（预期均失败）。
8. 落盘 `.planning/module-registry-completeness-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/module-registry-completeness-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成部分走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成项。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算未登记目标清单与各脚本的基线退出码）；#2 = Phase 6 对抗审查（P0/P1：子目标登记到错误的层会不会让校验器接受一条本应被拒的链接边；`excluded_targets` 是否被用来"把问题排除掉"而不是如实归类——每条排除必须有与既有条目同等具体的理由；把阶段门禁接成常设检查后，是否会因为脚本依赖构建目录或绝对路径而在干净检出上假失败；汇总驱动是否可能吞掉某个子脚本的失败退出码）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `cmake/SicnuModules.cmake` 的既有校验语义 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/module-registry-completeness-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 本 track 只需要 configure 成功（校验发生在 configure 期）与七个门禁脚本所需的构建图；**不要求完整构建**——`--build` 形式的脚本校验读取 `build.ninja` / `compile_commands.json`，configure 之后即可运行。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；收尾运行 `bash scripts/local-gate.sh --fast`（要求退出码 0；若其 `translations` 步因主干上 4 条 QGIS 原生类的未翻译消息而失败，如实记录并附 `--skip translations` 的结果——该 4 条归 02）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 注册表 schema 是否需要一个表达"子目标属于哪个父库"的字段 | 1 |
| `.agents/skills/tdd/SKILL.md` | 先让门禁红（基线），每登记一批就看计数下降 | 1–3 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（`cmake/modules.json`、`tests/CMakeLists.txt` 为公共文件） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：模块归属以子目标的**源文件所在目录**对照 `modules.json` 的 `directory` 字段为准；同一父库拆出的子目标归入父库所在的模块；`excluded_targets` 的每条理由须与既有条目同样具体（既有先例：`INTERFACE` 头文件-only 目标、运行时 `dlopen` 的插件模块）；阶段门禁接成 CTest 时统一 `LABELS SLOW`、`TIMEOUT 300`、经 `sicnu_set_test_env` 设置环境，与既有 `include_root_policy` 的注册方式一致。
2. **失败项处置**：某个子目标的源文件跨两个模块的目录 → 按其父库所在的模块登记，并在 DECISIONS.md 记录（这是拆库时的既有事实，不在本 track 里重新划分）；`modules.py check` 当前不把 `OBJECT` 子目标算作"library target"、因而配置后并不报错 → 如实记录（说明 `module_registry` 的红来自别处），并仍然完成登记与 `SicnuModules.cmake` 侧的覆盖校验；某阶段门禁脚本在当前主干上失败且失败项是"期望清单已过期"（例如 Phase 8 之后 `sicnu_processing` 的子目标不在 Phase 6 的清单里）→ 更新脚本的期望清单常量并逐条记录；失败项是"主干真实违规" → **不修产品代码**，把该门禁注册为预期失败是不可接受的——改为在 CTest 注册时用 `WILL_FAIL` 之外的显式机制：把它登记进 BASELINE.md 的"主干真实违规"表、接成常设检查（保持红），并在 PR_BODY 顶部以 `P1 (out of scope)` 列出，交对应的模块 track；#3002 / #3015 合入后 `modules.json` 出现冲突 → 以合入后的主干为底，只追加本 track 的登记行。
3. **命名/编号**：驱动脚本 `tests/test_phase_gates.py`（依次运行七个门禁，汇总为一张表；任一失败则退出码 1；`--only <name>` 可单独运行）；CTest 条目名 `phase_gates`；不新增 ADR（子目标登记属注册表的数据补全，不改变架构决策）。
4. **资源与超时**：七个门禁脚本单次合计 ≤ 10 分钟；configure ≤ 10 分钟；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（`include_root_policy` 的 285 处私有头包含——归 #3002 与后续的包含方向 track；`check_module_includes.py` 报告的 `digest.cpp` 重复编译——归 #3002）；P0/P1 级另在 PR_BODY.md 顶部标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 模块注册表与覆盖校验的既定规则 | `cmake/SicnuModules.cmake:9`："validates coverage: every library target defined under src/ must be…"；`:180`：`library target '${_t}' (${_rel}) is not registered in cmake/modules.json`；`cmake/modules.json`：51 个模块、6 层，`targets` 共声明 78 个，`excluded_targets` 5 条 |
| 108 个库目标未登记 | 对 `origin/master` 的 `src/**/CMakeLists.txt` 提取非 `INTERFACE` 的 `add_library` 共 185 个，与 `targets` / `excluded_targets[].target` 做差 → 108 个未登记，全部为 `OBJECT` 子目标，分布在 35 个 `CMakeLists.txt`（`src/gui` 8、`src/operators` 8、`src/geospatial` 5、`src/data` / `help` / `experiment` / `teaching_admin` / `science_context` / `verification` 各 4，其余 1–3 个） |
| `module_registry` 在主干上为红 | PR #3015 正文"主干预存问题 1：`scripts/dev/modules.py check` exit 1（= ctest `module_registry`）：108 个 'library target … is not in any module'——Phase 6/7 拆出的 OBJECT 子目标从未登记 `cmake/modules.json`。本 PR 只登记了自己的 21 个子目标，问题集与基线逐项相同"；PR #3016「未通过」表末行：`module_registry` — "master 既有漂移…`rs_analysis_*`/`rs_classify_*`/`rs_georef_*` 新库目标 not in any module" |
| `module_registry` 是 FAST 门禁 | `tests/CMakeLists.txt:26368-26372`：`NAME module_registry … LABELS FAST` |
| 阶段门禁未接入任何常设检查 | 对 `tests/CMakeLists.txt` 与 `scripts/local-gate.sh` 检索：`check_phase3_assembly`、`check_phase4_domains`、`check_phase5_domains`、`check_phase6_heavy_domains`、`check_phase7_display_cli`、`check_domain_targets`、`check_module_includes` 的出现次数均为 0（对照：`check_includes`、`check_derived_freshness` 各被 `tests/CMakeLists.txt` 引用 1 次） |
| 阶段门禁未常设的代价 | PR #3003（主干红热修）：#3001 Phase 7 的"孤儿头"计算把私有伴生 `.cpp` 当成头、且没有镜像 AUTOMOC 的配对规则，致 `libqgis_gui.so` 链接失败（`multiple definition of QgsDockBrowserTreeView::metaObject()`）；#2993 Phase 0 的解环使 `src/plugins/host` 与其测试因 `RSOperator` 不完全类型编译失败——"都是今天合入的 PR 引入的" |
| 包含方向门禁同样为红 | PR #3015 正文"主干预存问题 2：`scripts/dev/check_includes.py` exit 1（= ctest `include_root_policy`）：285 处跨模块私有头包含"；`tests/CMakeLists.txt:26380-26384`：`include_root_policy` 的 `LABELS SLOW` |
| 两条架构 PR 仍开放且与本 track 重叠 | `gh pr list --state open`：#3002（`arch-debt-layer2-wrappers-and-direction-202612`，100 文件）、#3015（`componentize-phase8-processing-shell-202612`，18 文件）；两者交集 5 个文件，均与本 track 的 Write scope 重叠（`.gitignore`、`cmake/modules.json`、`docs/architecture/module-map.md`、`docs/repo-layout.md`、`scripts/dev/README.md`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 未登记目标清单与归属判定 | BASELINE.md 的 108 行表（目标 · 文件 · 类型 · 源目录 · 父库 · 所属模块）；归属有歧义者列入 DECISIONS.md |
| B | 注册表补全 | `cmake/modules.json` 的 `targets` 追加（仅对无法归入任何模块的目标使用 `excluded_targets`，每条带与既有条目同等具体的理由）；`ctest -R '^module_registry$'` 通过；configure 期覆盖校验无误报 |
| C | 阶段门禁常设化 | 修正各脚本已过期的期望清单；`tests/test_phase_gates.py` 汇总驱动；CTest `phase_gates`（SLOW）；主干真实违规登记表；`scripts/dev/README.md`「常设门禁」一节 |
| D | 文档与收口 | 模块映射与 `docs/repo-layout.md` 再生成；PR_BODY 三张表（登记表、脚本修正表、主干真实违规表） |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 未登记清单 + 七个门禁的基线运行 + 开放 PR 处置判定 + GOAL/BASELINE 落盘 | 32 |
| 1 | 工作包 A（不依赖重叠文件） | 40 |
| 2 | 工作包 C 中不依赖重叠文件的部分（脚本修正、汇总驱动） | 64 |
| 3 | 工作包 B（#3002 与 #3015 合入后） | 56 |
| 3 | 工作包 C 的 CTest 注册 + 工作包 D | 48 |
| 5 | 认证（`local-gate --fast`） | 26 |
| 6 | 交叉复核（3 只读子代理） | 20 |
| 7 | 复核发现修复 + Rebase + PR | 14 |

## Required planning files

`.planning/module-registry-completeness-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含未登记目标表、七个门禁的基线输出、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 注册表完整 → `ctest -R '^module_registry$' -j1` → 100% passed，退出码 0；configure 输出中不再出现 `is not registered in cmake/modules.json`。
2. 归属判定可核查 → PR_BODY 的登记表中 108 行各有所属模块与依据；`excluded_targets` 的新增条目每条有具体理由（与既有条目同等粒度），数量写入 EVIDENCE.md。
3. 阶段门禁常设 → `ctest -R '^phase_gates$' -j1` → 被执行（非 Not Run）；其汇总表中七个脚本各有退出码；除"主干真实违规"表中登记者外全部为 0。
4. 汇总驱动不吞失败 → 人为让其中一个脚本失败（例如传入不存在的 `--build` 目录）后 `python tests/test_phase_gates.py` → 退出码 1（实验记录于 EVIDENCE.md，随后还原）。
5. 脚本修正有复现 → 每处被修改的期望清单常量在 PR_BODY 的脚本修正表中有"原值 / 新值 / 依据（哪个 PR 引入的变化）"。
6. 文档 → `rg -n '常设门禁' scripts/dev/README.md` → ≥ 1 命中；`docs/architecture/module-map.md` 由 `modules.py graph --format markdown` 再生成且与注册表一致。
7. 门禁与声明 → `bash scripts/local-gate.sh --fast` 的退出码与摘要写入 EVIDENCE.md（`translations` 步的 4 条主干既有未翻译消息如导致失败，附 `--skip translations` 的结果）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- src` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0 → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/module-registry-completeness-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/module-registry-completeness-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-module-registry-completeness-202612 -b zcode/module-registry-completeness-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/module-registry-completeness-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；#3002 与 #3015 合入后立即再 rebase 一次；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/module-registry-completeness-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/module-registry-completeness-202612 --title "build: 模块注册表补全（108 个未登记的 OBJECT 子目标）与 Phase 3–7 门禁的常设化" --body-file .planning/module-registry-completeness-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（#3002 与 #3015 长期不合入导致重叠文件无法修改、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、登记现状、失败步骤原文、退出码），向用户报告后停止。
