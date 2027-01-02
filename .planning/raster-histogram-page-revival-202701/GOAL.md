# GOAL — 05 · 增加功能：栅格属性对话框的直方图页复活 —— 以 QPainter 实现替换被禁用的 Qwt 版页面

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/raster-histogram-page-revival-202701` (worktree `../exp-rs-raster-histogram-page-revival-202701`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 栅格图层属性对话框里的"直方图"页目前被**隐藏并禁用**——代码注释写明原因：原实现建在 Qwt 上，而本仓库里 Qwt 的绘图部件是一个桩（stub），创建它会得到"损坏的对象"。本 track 用 QPainter 重写这一页并把它重新打开。**不运行全量快速套件**，只跑定向测试。**启动条件**：同批 01（两条未经编译的合入的落地验证与修复）已合入主干，或 Phase 0 确认主干可完整构建。
> **Write scope:** `src/gui/raster/rsrasterhistogramwidget.{h,cpp}`（新：QPainter 实现的直方图部件）；`src/gui/raster/qgsrasterhistogramwidget.{h,cpp}`（仅：保留对外仍被使用的接口并转接到新实现，或在其不再被任何编译单元使用时从源清单移除）；`src/gui/raster/qgsrasterlayerproperties.cpp`（仅直方图页的创建、显隐与联动）；`src/gui/antigravity_codeeditor_stubs.cpp`（仅与 `QgsRasterHistogramWidget` 相关的桩定义）；`src/gui/CMakeLists.txt`（仅源清单中与上述文件对应的行）；`tests/**`（新增用例；`tests/CMakeLists.txt` 只追加本 track 的注册行）；`resources/translations/sicnu_zh_CN.ts`（仅新增字符串，经仓库既有的 lupdate 流程再生成后填译）；`docs/USER_GUIDE.md`、`docs/USER_GUIDE.en.md`（栅格属性一节补"直方图"页）、`docs/development/master-residuals.md`（`VD-07-F03` 一行补记）；`.planning/raster-histogram-page-revival-202701/`
> **Read-only:** `.github/workflows/**`；同批其它 track 的文件（Phase 0 取清单）：`scripts/local-gate.sh`、`scripts/dev/affected_targets.py`、`cmake/**`（→ 01、02）；`src/app/main_window.*`、`src/app/session/**`（→ 03）；`src/agent/mcp_http_*`、`src/app/main.cpp`、`src/processing/framework/task_center*`、`src/jobs/**`、`pi/**`（→ 04）；`src/app/widgets/histogram_widget.*` 与 `src/app/widgets/histogram_stretch_widget.*`（应用层的既有直方图部件——`src/gui` 是下层，不得包含 `src/app`；只作为体例参照）；`src/gui/qgshistogramwidget.*`（矢量直方图部件，体例参照）；`external/qwt-6.3.0/**`、`vendor/**`、`src/core`；`src/gui/raster/qgsrasterlayerproperties.cpp` 中与直方图页无关的段落
> **Baseline captured:** 2027-01-01 · `origin/master` = `6d6d8ddb9`（2027-01-01）· open PRs 0 · `src/gui/raster/qgsrasterlayerproperties.cpp:423-431` 把直方图部件置空并隐藏、禁用该页

## Mission

栅格图层的属性对话框本来有一页"直方图"：按波段显示像元值的分布，供用户判断拉伸范围。在本仓库里这一页被关掉了，代码里留着原因：

```
src/gui/raster/qgsrasterlayerproperties.cpp:423-431
  // ANTIGRAVITY: creating QgsRasterHistogramWidget currently produces a
  // corrupted object because of the QwtPlot stub/vtable workaround. Keep the
  // widget null, and disable/hide the dead Histogram page instead of
  // presenting an empty enabled tab.
  mHistogramWidget = nullptr;
  if ( mOptsPage_Histogram )
  {
    mOptsPage_Histogram->hide();
    mOptsPage_Histogram->setEnabled( false );
  }
```

原因是双重的：原实现 `src/gui/raster/qgsrasterhistogramwidget.cpp` 整个建在 Qwt 的绘图部件上（`qwt_plot.h`、`qwt_plot_curve.h`、`qwt_plot_zoomer.h` 等十余个头），而构建里并没有配置 Qwt（`WITH_QWTPOLAR` 为 OFF，没有 `add_subdirectory` 或目标把 `external/qwt-6.3.0/` 编进去）；同时 `src/gui/antigravity_codeeditor_stubs.cpp:978-987` 里有一组桩，替 `QgsRasterHistogramWidget` 定义了构造函数、`histoSaveAsImage`、`setRendererWidget`。于是这个类同时有"真实的、依赖 Qwt 的实现"和"桩"两份定义在场——注释里说的"QwtPlot stub/vtable workaround"。

今天清单核对时，这一条（VD-07-F03）被按已知限制关闭："直方图页仍关闭。`QgsRasterHistogramWidget` 建在空的 QwtPlot 桩上，`plotLayout()` 为空，打开这一页要换绘图实现，不是一行守卫。" 本 track 就做这件"换绘图实现"的事。

仓库里已有两处可以参照的 QPainter 直方图：应用层的 `src/app/widgets/histogram_widget.{h,cpp}`（`HistogramWidget`：`computeHistograms`、`drawChart`、`drawBars`、`drawStats`，全部以 `QPainter` 绘制）和 GUI 层的 `src/gui/qgshistogramwidget.{h,cpp}`（`QgsHistogramWidget`，同样以 `QPainter` 绘制，但只接受矢量图层）。前者在下层不能引用，后者不处理栅格——所以新写一个只属于 GUI 层、只依赖 QPainter 与栅格提供方统计接口的部件。

做完之后：对任何栅格图层打开属性对话框，"直方图"页可见可用；选择波段后显示该波段的直方图与统计表（最小值、最大值、均值、标准差、像元数）；统计计算不在界面线程上长时间占用（沿用属性对话框既有的后台统计做法）；该页在明暗两套主题下都使用既有设计令牌；`QgsRasterHistogramWidget` 的两份定义不再并存；直方图相关的离屏用例通过；用户手册的中英两版各补一段。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 6d6d8ddb9..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/ui-architecture.md`（桌面信息架构与主题约定）、`CLAUDE.md` 第 8 节（设计令牌；`test_theme_selector_parity` 强制 C++ 令牌与 QSS 令牌头同步）；`gh issue view 2858 --comments`（VD-07-F03 的关闭说明）；`.agents/AGENTS.md` 中关于本地修改 vendored QGIS 的约定（若仓库对"本地新增 / 修改 vendored 文件"有标注方式，照做；没有约定时每处改动上方加一行 `// exp-rs VD-07-F03: <一句话原因>`，并在 DECISIONS.md 记录这是新增的标注方式）。
5. **现状盘点**写入 BASELINE.md：(a) `QgsRasterHistogramWidget` 的全部使用方（`git grep -n 'QgsRasterHistogramWidget\|mHistogramWidget' -- src tests`）与它们各自调用的成员；(b) 桩文件里与该类有关的全部定义（`src/gui/antigravity_codeeditor_stubs.cpp:978` 起）与真实的 `.cpp` 在 `src/gui/CMakeLists.txt` 中的登记位置（:22、:1941；头文件 :1579）——两份定义为何能共存、链接时用的是哪一份；(c) 属性对话框里直方图页的创建与其它页的联动（`mOptsPage_Histogram` 的其余引用：:332–:338、:600–:601、:748 起）；(d) 栅格统计的既有取法——属性对话框"信息"页或样式页如何取 `QgsRasterBandStats`（是否已有后台计算与进度提示）；(e) 两处 QPainter 直方图的实现要点（`src/app/widgets/histogram_widget.cpp` 的绘制与坐标轴、`src/gui/qgshistogramwidget.cpp` 的取值与绘制）。
6. **"本地修改 vendored 文件"的构建约束**写入 BASELINE.md：`src/gui` 现被拆成多个 `OBJECT` 子目标（组件化 Phase 7），新源文件必须登记到正确的子目标；`scripts/dev/check_phase7_display_cli.py` 与 `scripts/dev/check_includes.py` 对 `src/gui` 下的文件清单与包含方向有何检查。
7. **测试落点**写入 BASELINE.md：属性对话框与直方图相关的既有测试目标（`git grep -n 'qgsrasterlayerproperties\|RasterHistogram\|raster_layer_properties' -- tests/CMakeLists.txt`），各自的 `ctest -N -R '<名>::'` 匹配数与一次定向运行的基线结果（离屏）。
8. 落盘 `.planning/raster-histogram-page-revival-202701/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/raster-histogram-page-revival-202701/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作包，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对使用方清单、两份定义并存的机理、测试落点）；#2 = 对抗审查 + 终审（P0/P1：生命周期——图层在统计计算期间被移除、对话框在统计完成前被销毁；大栅格上的内存与时间——统计是否分块、是否有上限与进度、能否取消；数值——直方图桶数、NoData 的处理、浮点与整型波段、均值 / 标准差的计算方式是否与提供方统计一致；两份定义并存的问题是否真的消除——链接产物里是否还有桩的构造函数；新部件是否只在 GUI 线程绘图）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `docs/ui-architecture.md` 的主题与令牌约定 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/raster-histogram-page-revival-202701/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028)。新源文件登记到 `src/gui` 的正确 `OBJECT` 子目标后，`ctest -R '^phase_gates$'` 与 `ctest -R '^module_registry$'` 必须仍为绿。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0；并把本 track 新增的全部测试目标经 `--targets` 交给门禁构建，或逐个显式构建）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册，新增测试目标登记时带 `TEST_PREFIX <目标名>::`，对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 新部件的接口（输入图层与波段、输出统计与直方图、进度与取消）；与属性对话框之间的接缝 | 0–1 |
| `.agents/skills/tdd/SKILL.md` | 直方图计数与统计先用合成栅格写失败用例 | 1–3 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | 5 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `src/gui/CMakeLists.txt`、`tests/CMakeLists.txt`、`.gitignore`、`resources/translations/sicnu_zh_CN.ts` 的 rebase 冲突 | 6 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：统计值以栅格提供方的 `bandStatistics` 为准（均值、标准差、最小值、最大值、有效像元数）；直方图的桶数默认 64，可在 16–256 之间切换；NoData 像元不计入直方图与统计；颜色、字号与间距只用 `src/app/design_tokens.h` 所对应的 QSS 令牌头里既有的名字（GUI 层部件读取样式表既有的角色）；对外仍被使用的 `QgsRasterHistogramWidget` 成员（以 Phase 0 的使用方清单为准）保留签名并转接到新实现。
2. **失败项处置**：真实的 Qwt 版 `.cpp` 仍在源清单中且依赖 Qwt → 从源清单移除（或以配置条件排除），使链接产物里不再有依赖 Qwt 的目标文件；桩里与该类有关的定义与新实现重复 → 删除桩中重复的那些，保留仍被其它目标文件引用的；使用方清单显示 `QgsRasterHistogramWidget` 已无任何调用 → 不保留兼容壳，直接让属性对话框使用新部件；统计计算沿用属性对话框既有的后台做法，若没有 → 以 `QtConcurrent` 在工作线程计算，图层与对话框均以 `QPointer` 守卫，图层移除或对话框销毁即丢弃结果；浮点波段的直方图按最小值到最大值等宽分桶，整型波段按值分桶并在取值范围超过桶数上限时等宽合并；仓库没有"本地修改 vendored 文件"的约定 → 每处改动上方加一行 `// exp-rs VD-07-F03: <一句话原因>`，并在 DECISIONS.md 记录这是新增的标注方式。
3. **命名/编号**：新部件类 `RsRasterHistogramWidget`（`src/gui/raster/rsrasterhistogramwidget.{h,cpp}`）；新测试 `tests/test_raster_histogram_page.cpp`；不新增 ADR。
4. **资源与超时**：合成栅格 512×512×4 波段的统计计算 ≤ 2 秒；单个用例 ≤ 20 秒；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；测试栅格一律为用例内生成的临时文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（把 Qwt 正式编入构建以恢复其它依赖它的部件；直方图上的交互式拉伸——应用层已有 `histogram_stretch_widget`）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖（不把 Qwt 编入构建）、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 直方图页被隐藏并禁用 | `src/gui/raster/qgsrasterlayerproperties.cpp:423-431`："ANTIGRAVITY: creating QgsRasterHistogramWidget currently produces a corrupted object because of the QwtPlot stub/vtable workaround. Keep the widget null, and disable/hide the dead Histogram page instead of presenting an empty enabled tab." → `mHistogramWidget = nullptr;`、`mOptsPage_Histogram->hide();`、`setEnabled( false );` |
| 原实现依赖 Qwt，而构建里没有 Qwt | `src/gui/raster/qgsrasterhistogramwidget.cpp:42-55`：`#include <qwt_plot.h>`、`<qwt_plot_curve.h>`、`<qwt_plot_histogram.h>`、`<qwt_plot_zoomer.h>` 等；`CMakeLists.txt:935`：`option(WITH_QWTPOLAR "Enable QwtPolar dependent widgets" OFF)`；`external/qwt-6.3.0/` 有源码但仓库的 CMake 中没有任何把它编入的目标；`src/gui/antigravity_codeeditor_stubs.cpp:978-987`：桩定义了 `QgsRasterHistogramWidget` 的构造函数、`histoSaveAsImage`、`setRendererWidget` |
| 清单核对把它按已知限制关闭 | issue #2858（CLOSED 2027-01-01）的核对评论："VD-07-F03 直方图页仍关闭。`QgsRasterHistogramWidget` 建在空的 QwtPlot 桩上，`plotLayout()` 为空，打开这一页要换绘图实现，不是一行守卫。按已知限制关闭。" |
| 可参照的 QPainter 直方图 | `src/app/widgets/histogram_widget.h`（`HistogramWidget`：`setRasterLayer`、`setBand`、`computeHistograms`、`drawChart`、`drawAxes`、`drawBars`、`drawStats`；位于应用层）；`src/gui/qgshistogramwidget.h`（`QgsHistogramWidget`：`setLayer( QgsVectorLayer * )`、`refreshValues`、`refresh`；位于 GUI 层，仅矢量） |
| 界面令牌约束 | `CLAUDE.md` 第 8 节：C++ 设计令牌 `src/app/design_tokens.h`（`SicnuUi::Tokens`）须与 QSS 令牌头同步（`test_theme_selector_parity` 强制） |
| 开放 PR | `gh pr list --state open` → 0 条 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 新部件 | `RsRasterHistogramWidget`：波段选择、桶数、直方图、统计表；QPainter 绘制；后台统计与取消；合成栅格上的计数与统计用例 |
| B | 接入与收尾 | 属性对话框的直方图页重新可见可用；两份定义不再并存；使用方转接；源清单与 `OBJECT` 子目标登记 |
| C | 测试与界面约定 | 离屏用例（页面可见、按波段显示、NoData 不计、图层移除与对话框销毁的安全、主题令牌）；zh_CN 翻译 |
| D | 文档 | 用户手册中英两版各一段；台账 `VD-07-F03` 补记 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 现状盘点 + vendored 约定与构建约束 + 测试落点 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A | 84 |
| 2 | 工作包 B | 56 |
| 3 | 工作包 C | 48 |
| 4 | 工作包 D + 认证（最终 rebase 后重新构建并运行本 track 全部新增测试目标；`local-gate --fast`；`phase_gates`、`module_registry`） | 16 |
| 5 | 交叉复核（3 只读子代理） | 36 |
| 6 | 复核发现修复 + Rebase + PR | 36 |

## Required planning files

`.planning/raster-histogram-page-revival-202701/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含使用方清单、两份定义并存的机理、统计取法、测试落点、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 新部件的数值正确 → `ctest -N -R 'test_raster_histogram_page::'` 匹配数 ≥ 8，运行 100% passed；其中对一幅合成栅格（取值已知、含 NoData）的用例断言：各桶计数之和等于有效像元数、NoData 不计入、均值 / 标准差 / 最小值 / 最大值与提供方 `bandStatistics` 的结果一致、桶数切换生效。
2. 页面复活 → 离屏用例：对一个栅格图层构造属性对话框，直方图页可见且可用；属性对话框既有测试目标的定向运行结果与基线一致或更好；`git grep -n 'ANTIGRAVITY: creating QgsRasterHistogramWidget' -- src/gui/raster/qgsrasterlayerproperties.cpp` → 无输出。
3. 两份定义不再并存 → PR_BODY 有一张表列出 `QgsRasterHistogramWidget` 原有的每个对外成员的去向（转接到新实现 / 因无调用方而删除）；对链接后的 `qgis_gui` 库执行 `nm -C -D`（或 `nm -C`）检索依赖 Qwt 的符号 → 0 命中（命令与输出粘入 EVIDENCE.md）；`git grep -n 'qwt_' -- src/gui/raster/qgsrasterhistogramwidget.cpp src/gui/raster/rsrasterhistogramwidget.cpp` → 无输出。
4. 生命周期安全 → 用例：统计计算期间移除图层或销毁对话框，不崩溃、不回写；统计在后台线程进行（用例断言界面线程上的零毫秒定时器在统计期间持续触发）。
5. 界面约定 → `ctest -N -R 'test_theme_selector_parity'` 匹配数 ≥ 1 且运行 100% passed；`rg -n 'RsRasterHistogramWidget' src/gui/CMakeLists.txt` → ≥ 1 命中；`ctest -N -R '^phase_gates$'` 与 `ctest -R '^module_registry$'` 匹配数各 = 1 且运行 passed；`ctest -N -R '^include_root_policy$'` 匹配数 = 1 且运行 passed。
6. 新增测试确实被编译并运行 → PR_BODY 列出本 track 新增与修改的全部测试目标；对其中每一个，EVIDENCE.md 有"最终 rebase 之后：构建退出码 0"与"`ctest -N -R '<目标>::'` 匹配数 ≥ 1、运行 100% passed"的记录。
7. 文档 → `rg -n '直方图' docs/USER_GUIDE.md` 与 `rg -n -i 'histogram' docs/USER_GUIDE.en.md` → 各 ≥ 1 命中；`docs/development/master-residuals.md` 中 `VD-07-F03` 一行标注已由本 track 落地。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- src/app` → 无输出；EVIDENCE.md 中不出现 `run_fast_suite.py`。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/raster-histogram-page-revival-202701/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/raster-histogram-page-revival-202701/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-raster-histogram-page-revival-202701 -b zcode/raster-histogram-page-revival-202701 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/raster-histogram-page-revival-202701/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/raster-histogram-page-revival-202701`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/raster-histogram-page-revival-202701 --title "feat(gui): 栅格属性对话框的直方图页复活 —— 以 QPainter 实现替换被禁用的 Qwt 版页面" --body-file .planning/raster-histogram-page-revival-202701/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（桩与真实定义的并存无法在不重排 `src/gui` 源清单的前提下消除、离屏环境下无法构造可判定的对话框用例、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
