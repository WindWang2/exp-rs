# GOAL — 05 · 增加功能：教学工作台两项体验功能 —— 魔棒地图工具落地 · 产物导出转后台

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/teaching-magic-wand-and-background-export-202612` (worktree `../exp-rs-teaching-magic-wand-and-background-export-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 做两项用户可见的功能，都来自台账与已合入 PR 正文里写明的缺口：(A) 分类工作台里已有实现、却没有生产调用方的"魔棒"选区，落地为地图工具；(B) Copilot 的 `asset:export` 目前在界面线程上同步执行，改为"界面线程拍快照、后台打包、界面线程提交"。**(A) 涉及一项产品取舍**——台账把它列为"保留为产品功能"或"按死代码删除"两种读法，本 track 取前者；维护者若取后者，这条 track 不必启动。**不运行全量快速套件**，只跑定向测试。
> **Write scope:** `src/analysis/classification/rs_magic_wand.{h,cpp}`（新：Qt-free 的区域生长核心）及 `src/analysis/classification/CMakeLists.txt` 的登记行；`src/app/workbench/classification_studio_widget.{h,cpp}`（现有魔棒槽改为对核心的薄封装；接收选区结果的既有接口不变或做最小扩展）；`src/app/map_tools/rs_magic_wand_tool.{h,cpp}`（新）、`src/app/map_tools/map_tool_manager.{h,cpp}`（登记）；`src/app/workbench/command_registry.{h,cpp}`（登记一条命令）；`src/app/main_window_menus.cpp`、`src/app/main_window_view.cpp`（仅入口接线的若干行）；`src/app/CMakeLists.txt`（仅新源文件的登记行）；`src/agent/spatial_tools/governance_tools.{h,cpp}` 与 `src/agent/runtime/agent_tool_host.cpp`（仅 `asset:export` 的执行路径拆分）；`resources/translations/sicnu_zh_CN.ts`（仅新增字符串，经仓库既有的 lupdate 流程再生成后填译，不手写结构）；`docs/USER_GUIDE.md`、`docs/USER_GUIDE.en.md`（两项功能的使用说明）、`docs/ui-architecture.md`（新命令登记一行）；`tests/**`（新增用例；`tests/CMakeLists.txt` 只追加本 track 的注册行）；`docs/development/master-residuals.md`（`UI3-03-F04` 一行改写为"已按功能落地"）；`.planning/teaching-magic-wand-and-background-export-202612/`
> **Read-only:** `.github/workflows/**`；同批其它 track 的文件（Phase 0 取清单）：`src/processing/**`、`src/operators/**`、`src/cli/**`（→ 01）；`scripts/local-gate.sh`、`cmake/**`、`tests/CMakeLists.txt` 中他人的行（→ 02；02 也会改 `resources/translations/sicnu_zh_CN.ts` 中 `band_tools.cpp` 的条目——后到者 rebase）；`src/data/**`、`src/providers/**`、`src/python/**`、`src/geospatial/**`、`src/app/qgsclipboard.cpp`、`src/app/main_window.cpp`（→ 03）；`src/agent/mcp_http_*`、`src/app/main.cpp`、`pi/**`（→ 04）；`src/app/design_tokens.h` 与 `resources/styles*.qss`（新界面只用既有令牌——若确需新令牌，按 `CLAUDE.md` 第 8 节同步并记入 DECISIONS.md）；`vendor/**`、`src/core`、`src/gui`

## Baseline captured: 2026-12-31 · `origin/master` = `8610e22ff`（2026-12-31）· open PRs 0 · `runMagicWandAt` 在生产代码中零调用方

## Mission

教学增强界面此前落地过卷帘对比、实时直方图拉伸、实验日志导出三项（`docs/agent/AGENT_TODO.md` 的 P1，已全部完成）。台账 `UI3-03-F04` 记着第四项的半成品：

> `src/app/workbench/classification_studio_widget.cpp:49-107` …… `rg runMagicWandAt` 生产零调用方（仅 `tests/test_classification_studio_widget.cpp`）。两种读法：(a) 魔棒保留为产品功能 → 先落生产调用方（地图工具）再谈像元预算 / 分块；(b) 死代码 → 删除公开槽（改变 widget 公开面）。是否保留功能属产品决定

也就是说，"点击一个像元、按光谱相似度长出一片同质区域"的能力已经写好并有测试，却没有任何入口能让用户用到它。本 track 按读法 (a) 把它做成产品功能：把生长算法从界面部件里抽成 Qt-free 的核心（带像元预算、分块读取、进度与取消），再以地图工具的形式接到画布上，结果送回分类工作台成为 ROI / 样本区，长任务经任务中心可追踪、可取消。

第二项来自 #3022 的一条范围裁决：

> `asset:export` **不下放**——其 `execute()` 读主线程 `DataManager` / `WorkspaceService`，下放即违反线程亲和

也就是说，导出产物包时界面线程会被整段占用（导出越大占用越久），而另外两个纯路径工具已经下放到工作线程。"不能整段下放"不等于"不能拆开"：界面线程只负责读主线程状态并拍一份快照，打包在工作线程完成，最后的提交回到界面线程。工具的参数、结果结构与错误码保持不变。

做完之后：分类工作台与地图工具栏有"魔棒选区"入口，点击画布即在后台生长区域并回填为 ROI，带进度、可取消、有像元预算上限；`asset:export` 期间界面线程保持响应，取消不留半成品，结果与错误码与改动前逐字段一致；两项功能在用户手册（中、英）各有一节。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8610e22ff..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。基线为 0 条；若出现开放 PR，把它的每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表，重叠文件上本 track 只动自己的行。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/ui-architecture.md`（桌面信息架构、命令模型、任务 / 结果 UX 契约、扩展规则）；`CLAUDE.md` 第 8 节与 `src/app/design_tokens.h`（新界面只用既有令牌）；`docs/agent/AGENT_TODO.md`（P1 三项教学功能的交付形态，作为本 track 的体例参照）；`gh pr view 3022`（`AG3-02-F06` 的范围裁决：`asset:export` 为何不下放、另两个工具下放时的两项对等保障）；`docs/development/master-residuals.md` 中 `UI3-03-F04` 一行。
5. **魔棒现状盘点**写入 BASELINE.md：`classification_studio_widget.{h,cpp}` 中 `runMagicWandAt` 及其邻居的完整代码（输入、相似度度量、阈值来源、遍历方式、是否有预算或上限、返回什么）；`tests/test_classification_studio_widget.cpp` 对它的全部断言（这些断言在重构后必须原样通过）；工作台接收 ROI / 样本区的既有公开接口；画布与工作台之间现成的信号连接。
6. **地图工具与命令的体例**写入 BASELINE.md：`src/app/map_tools/swipe_map_tool.{h,cpp}`、`rs_roi_spectrum_tool.{h,cpp}`、`measure_tool.{h,cpp}` 的结构（基类、事件重写、光标、激活 / 停用、与图层和画布的耦合方式）；`map_tool_manager.{h,cpp}` 的登记方式；`command_registry.{h,cpp}` 中一条命令的登记形态与菜单 / 工具栏的接线位置；长任务接入任务中心的既有做法（任取一个现成例子，记下文件与行）。
7. **`asset:export` 现状盘点**写入 BASELINE.md：`governance_tools.cpp` 中该工具的 `execute()` 全路径——读了哪些主线程对象（`DataManager` / `WorkspaceService` 的哪些调用）、如何遍历与压缩、写到何处、如何发布（#3020 已把覆盖已有 zip 的做法改接原子替换——以当前主干代码为准）、全部错误码与结果字段；`agent_tool_host.cpp` 中的调用点与线程（两个已下放到 QtConcurrent 的工具是怎么接的：异常转换、析构排空）；现有测试覆盖了哪些路径。
8. **测试落点**写入 BASELINE.md：上述文件各自被哪些测试目标编译或链接；每个测试目标记一条 `ctest -N -R '<名>::'` 的匹配数与一次定向运行的基线结果（离屏）。
9. 落盘 `.planning/teaching-magic-wand-and-background-export-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/teaching-magic-wand-and-background-export-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作包，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对魔棒现有断言、地图工具与命令的体例、`asset:export` 的主线程读取点与错误码清单）；#2 = 对抗审查 + 终审（P0/P1：线程与生命周期——地图工具停用、图层移除、画布销毁时在途的生长任务是否被取消且结果不会回写到已销毁的对象；`asset:export` 的后台阶段是否触碰了任何主线程对象（`QWidget`、`DataManager`、`QgsProject`）；取消与析构竞态；"结果与错误码不变"是否逐字段成立；新界面是否绕过了设计令牌）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `docs/ui-architecture.md` 的命令与任务 / 结果契约 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/teaching-magic-wand-and-background-export-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 新源文件必须登记到所属的 `OBJECT` 子目标——登记后 `ctest -R '^phase_gates$'` 与 `ctest -R '^module_registry$'` 必须仍为绿。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0；并把本 track 新增的全部测试目标经 `--targets` 交给门禁构建，或逐个显式构建）。本 track 新增的每个 Catch2 测试目标在 `sicnu_discover_tests` 登记时带 `TEST_PREFIX <目标名>::`（用例注册名为 `<目标名>::<用例名>`）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 把生长算法抽成深模块（Qt-free 核心 + 薄界面封装）；`asset:export` 的快照 / 后台 / 提交接缝 | 0–2 |
| `.agents/skills/tdd/SKILL.md` | 核心算法、预算与取消、线程响应性先写失败用例 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | 5 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`resources/translations/sicnu_zh_CN.ts` 的 rebase 冲突 | 6 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：魔棒的相似度度量、阈值语义与遍历顺序沿用 `runMagicWandAt` 的现行实现（重构不改语义）；像元预算默认 4,000,000 次访问，超出即返回"部分结果 + 已达预算"的类型化标记；新命令 id `classification.magic_wand`；地图工具类 `RsMagicWandTool`；`asset:export` 的参数、结果字段、错误码以 Phase 0 盘点出的清单为准，逐字段保持不变。
2. **失败项处置**：种子像元为 NoData 或不在栅格范围内 → 类型化结果，不启动生长；生长期间图层被移除、画布被销毁或工具被停用 → 取消在途任务且不回写；`asset:export` 的后台阶段需要某个只在主线程可读的信息 → 由快照携带，后台阶段不得触碰任何主线程对象（审查逐调用确认）；现有测试对 `asset:export` 的结果有断言 → 断言不变；需要新界面元素（进度 / 忙碌提示）→ 优先复用任务中心既有的呈现，不新造控件；确需新令牌 → 按 `CLAUDE.md` 第 8 节同步 C++ 令牌与 QSS 令牌头，并保持 `test_theme_selector_parity` 通过；`docs/USER_GUIDE.en.md` 与 `docs/USER_GUIDE.md` 同步更新。
3. **命名/编号**：核心 `sicnu::analysis::growMagicWandRegion(...)`（`src/analysis/classification/rs_magic_wand.{h,cpp}`）；新测试 `tests/test_magic_wand_core.cpp`、`tests/test_magic_wand_map_tool.cpp`、`tests/test_asset_export_background.cpp`；不新增 ADR（功能记录进用户手册与 `docs/ui-architecture.md`）。
4. **资源与超时**：单次生长 ≤ 30 s（超出按预算截断）；单个界面用例 ≤ 20 s；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；测试栅格一律为用例内生成的临时文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（魔棒结果的形态学后处理、多种子生长；导出的增量 / 断点续传）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 魔棒有实现、无入口 | `docs/development/master-residuals.md` 的 `UI3-03-F04` 行："`rg runMagicWandAt` 生产零调用方（仅 tests/test_classification_studio_widget.cpp）。两种读法：(a) 魔棒保留为产品功能 → 先落生产调用方（地图工具）再谈像元预算/分块；(b) 死代码 → 删除公开槽（改变 widget 公开面）。是否保留功能属产品决定"；`git grep -l runMagicWandAt origin/master -- src tests` → `src/app/workbench/classification_studio_widget.{h,cpp}` 与 `tests/test_classification_studio_widget.cpp` |
| `asset:export` 在界面线程同步执行 | PR #3022（MERGED 2026-12-31）正文："`asset:export` **不下放**——其 `execute()` 读主线程 `DataManager` / `WorkspaceService`，下放即违反线程亲和"；同文：另两个纯路径工具已下放到 QtConcurrent，并附"worker 异常转换为内联路径同款 `native_dispatch_error`；析构排空在途调用"两项保障 |
| 地图工具与命令的既有体例 | `src/app/map_tools/`：`map_tool_manager.{h,cpp}`、`measure_tool.{h,cpp}`、`rs_roi_spectrum_tool.{h,cpp}`、`swipe_map_tool.{h,cpp}`；命令注册表 `src/app/workbench/command_registry.{h,cpp}`（ADR 0179） |
| 教学增强功能的先例 | `docs/agent/AGENT_TODO.md` P1：卷帘对比（`swipe_map_tool`）、实时直方图拉伸、实验日志导出——"状态（2026-08-24）：全部 P0–P2 任务已完成"；均配套 `tests/test_*.cpp` |
| 界面令牌约束 | `CLAUDE.md` 第 8 节：C++ 设计令牌 `src/app/design_tokens.h`（`SicnuUi::Tokens`）须与 QSS 令牌头同步（`test_theme_selector_parity` 强制） |
| 位置有效 | 对 `origin/master` = `8610e22ff`：`classification_studio_widget.cpp`（897 行）、`map_tool_manager.cpp`（160 行）、`governance_tools.cpp`（1515 行）均存在 |
| 开放 PR | `gh pr list --state open` → 0 条 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A1 | 生长核心抽取 | `sicnu::analysis::growMagicWandRegion`（Qt-free；像元预算、分块读取、进度回调、取消令牌；语义与现行实现一致）；现有魔棒槽改为薄封装；`test_magic_wand_core` |
| A2 | 魔棒地图工具 | `RsMagicWandTool`（点击取种子 → 后台生长 → 回填 ROI / 样本区）；进度与取消经任务中心；命令 `classification.magic_wand` 与入口；`test_magic_wand_map_tool` |
| B | 产物导出转后台 | `asset:export` 拆为"界面线程快照 → 后台打包到暂存 → 界面线程提交"；进度与取消；结果字段与错误码逐字段不变；`test_asset_export_background` |
| C | 文档与收口 | 用户手册（中、英）两节；`docs/ui-architecture.md` 一行；台账 `UI3-03-F04` 改写；zh_CN 翻译；门禁复验（`phase_gates`、`module_registry`） |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 魔棒 / 地图工具 / `asset:export` 三项盘点 + 测试落点 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A1、A2 | 84 |
| 2 | 工作包 B | 76 |
| 3 | 工作包 C（文档、翻译、台账） | 16 |
| 4 | 认证（最终 rebase 后重新编译并运行本 track 全部新增测试目标；`local-gate --fast`；`phase_gates`、`module_registry`） | 16 |
| 5 | 交叉复核（3 只读子代理） | 44 |
| 6 | 复核发现修复 + Rebase + PR | 40 |

## Required planning files

`.planning/teaching-magic-wand-and-background-export-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含三项盘点、测试落点、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 重构不改语义 → `ctest -N -R 'test_classification_studio_widget::'` 匹配数不少于基线，运行 100% passed，且 `git diff origin/master -- tests/test_classification_studio_widget.cpp` 只含因公开接口变化而必需的改动（为空最佳；有改动则逐处说明）。
2. 核心可测 → `ctest -N -R 'test_magic_wand_core::'` 匹配数 ≥ 8，运行 100% passed；用例覆盖：紧致区域、阈值边界、NoData 种子、种子越界、预算截断（返回部分结果 + 标记）、中途取消、进度单调不减；对比用例——同一输入下核心的结果与重构前 `runMagicWandAt` 的结果逐像元一致（把重构前的输出做成夹具）。
3. 地图工具可用 → `ctest -N -R 'test_magic_wand_map_tool::'` 匹配数 ≥ 5，运行 100% passed；用例覆盖：点击后 ROI 回填、工具停用时取消在途任务且无回写、图层移除后不崩溃、命令出现在注册表中、任务中心出现并在结束时移除对应条目。
4. 界面线程不被导出占用 → `ctest -N -R 'test_asset_export_background::'` 匹配数 ≥ 6，运行 100% passed；其中响应性用例：导出一棵合成的大目录期间，界面线程上的零毫秒定时器触发次数 ≥ 20；取消用例：目的地保持原样、暂存目录无残留；一致性用例：结果字段与错误码与 Phase 0 盘点清单逐项对应（清单在 PR_BODY）。
5. 后台阶段不碰主线程对象 → 子代理 #2 对后台阶段的每个调用逐项确认并写入 REVIEW_LOG；PR_BODY 列出快照所携带的全部信息。
6. 新界面合乎约定 → `ctest -N -R 'test_theme_selector_parity'` 匹配数 ≥ 1 且运行 100% passed；`rg -n 'classification.magic_wand' docs/ui-architecture.md src/app/workbench/command_registry.cpp` → 两处均命中。
7. 文档 → `rg -n '魔棒' docs/USER_GUIDE.md` 与 `rg -n -i 'magic wand' docs/USER_GUIDE.en.md` → 各 ≥ 1 命中；`docs/development/master-residuals.md` 中 `UI3-03-F04` 的状态不再是"待产品裁决"。
8. 构建图门禁仍绿 → `ctest -N -R '^phase_gates$'` 匹配数 = 1 且运行 passed；`ctest -N -R '^module_registry$'` 匹配数 = 1 且运行 passed。
9. 新增测试确实被编译并运行 → PR_BODY 列出本 track 新增的全部测试目标；对其中每一个，EVIDENCE.md 有一条"最终 rebase 之后：构建退出码 0"与"`ctest -N -R '<目标>::'` 匹配数 ≥ 1、运行 100% passed"的记录。
10. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；EVIDENCE.md 中不出现 `run_fast_suite.py`。
11. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/teaching-magic-wand-and-background-export-202612/REVIEW_LOG.md` → 0。
12. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/teaching-magic-wand-and-background-export-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-teaching-magic-wand-and-background-export-202612 -b zcode/teaching-magic-wand-and-background-export-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/teaching-magic-wand-and-background-export-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/teaching-magic-wand-and-background-export-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/teaching-magic-wand-and-background-export-202612 --title "feat(teaching): 魔棒选区落地为地图工具 · 产物导出转后台（界面线程保持响应）" --body-file .planning/teaching-magic-wand-and-background-export-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（`asset:export` 的后台阶段无法做到不触碰主线程对象、地图工具在离屏环境下无法构造可判定的用例、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
