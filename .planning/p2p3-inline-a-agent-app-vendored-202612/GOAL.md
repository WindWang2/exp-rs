# GOAL — 03 · 基础完善：OCR 深审 P2/P3 —— agent / app / vendored 三张清单中从未认领的 39 条（内嵌清单）

/goal-loop  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/p2p3-inline-a-agent-app-vendored-202612` (worktree `../exp-rs-p2p3-inline-a-agent-app-vendored-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 工作清单**已经写在本文里**（下方「内嵌工作清单」三张表，共 39 条，逐字取自汇总 issue 的清单附件）：**不需要取 gist、不需要比对历史 PR**。每轮从当前分片取 ≤ 4 条；只跑定向测试，**不运行全量快速套件**。
> **Write scope:** `src/agent/**`、`src/agent_ops/**`（清单 A1 的"位置"列所指向的文件及其直接私有助手）；`src/app/**`（清单 A2 的"位置"列所指向的文件及其直接私有助手）；`src/core/**`、`src/gui/**`（**仅**清单 A3 的"位置"列所指向的文件，且遵守下文"本地修改 vendored QGIS 的约定"）；`tests/**`（回归用例与 fixture；`tests/CMakeLists.txt` 只追加或修改本 track 触及测试的注册行，分钟级用例带 `LABELS SLOW`）；`docs/development/master-residuals.md`（追加本 track 的处置台账）；`.planning/p2p3-inline-a-agent-app-vendored-202612/`
> **Read-only:** `.github/workflows/**`；其它开放 PR 的文件（Phase 0 取清单；同批的 `zcode/fast-suite-last-nine-202612` 可能改动 `src/preflight/**`、下载中心恢复相关文件——重叠时让位并在其合入后 rebase）；`src/processing/**`、`src/dataset/**`、`src/experiment/**`、`src/study/**`（→ 同批 05）；`src/agent/mcp_http_*`（→ 同批 04）；`cmake/**`、`scripts/dev/**`（→ 同批 01）；`scripts/local-gate.sh`（→ 同批 02）；`pi/**`、`vendor/**`；清单"位置"列未指向的任何源文件
> **Baseline captured:** 2026-12-29 · `origin/master` = `8ef6a2daa`（2026-12-29）· open PRs 1（#3019）· 三张清单共 80 条，其中 39 条从未出现在 2026-12-20 以来任何已合入 PR 的正文中

## Mission

OCR 全项目深审（索引 #2861）的 P2/P3 清单共 844 条可解析条目，分在六张汇总 issue 里。2026-12-28 起另一条线按模块分批清偿（#3004–#3012 等九条批次）。本次分析扫描了 12-20 以来全部 65 个已合入 PR 的正文：**374 条已被某个 PR 提及，470 条从未被提及**（engine 357、横切 74、vendored 14、app 13、agent 12、测试 0）。其中三张小清单的"从未被提及"部分只剩 12 + 13 + 14 = **39 条**——本 track 把这 39 条全部处置，三张清单里"从未有人认领"的部分即清零。

与以往"清偿整张清单"的写法相比，本 track 有三点不同，都是为了让它确定能产出：

1. **清单内嵌**。每条自带编号、级别、精确的文件行号和可复现的触发条件；分析阶段已对 `origin/master` 核对过 39 个位置全部存在、引用行号均未越界。
2. **不做易碎的前置工作**。不取 gist（匿名接口每小时 60 次，前一天已被限流），不从十来份 PR 正文里反推"哪些已处置"。
3. **定向验证**。每条修复对应一个用例名含清单编号的回归用例；只运行被改动文件所属的测试二进制。

39 条里有几类是成串的同类缺陷，宜成组处理：参数校验缺失导致 `Json::LogicError` 逃逸到 MCP 边界（`AG3-01-F05`、`AG3-01-F06`、`AG3-02-F03`）；光谱波长的单位与顺序（`AG3-02-F04`、`AG3-02-F05`）；崩溃记录按字节截断而破坏 JSON 结构（`UI3-02-F15`）；vendored QGIS 里的空输入与越界（`VD-01-F01`、`VD-01-F02`、`VD-04-F02`）。

## 内嵌工作清单（逐字取自清单附件；行号以 `origin/master` = `8ef6a2daa` 为准，漂移时按符号名重定位）

**A1 · Agent 核心（汇总 issue #2855，剩余 12 条）**

| 编号 | 级别 | 位置 | 问题摘要 |
| --- | --- | --- | --- |
| AG3-01-F05 | P2 | `src/agent/harness/tool_shortlist.cpp:68` | [P2][契约] src/agent/harness/tool_shortlist.cpp:68,233-239 调用 harness:tool_shortlist 时传 tags:[42] 或 tags:[""]。boundedFilter 将元素变成空串，空串匹配每个 tool tag |
| AG3-01-F06 | P2 | `src/agent/harness/context_checkpoint.cpp:460-468` | [P2][JSON] src/agent/harness/context_checkpoint.cpp:460-468 checkpoint JSON 的 fact_identities 含 {"primary":{"path":{}}} 或字符串型 revision。fromJson 只验证 fact_identities 是对象，staleness/resume 随后裸读嵌套字段 |
| AG3-02-F02 | P2 | `src/agent_ops/task_center_executor.cpp:254-264` | [P2][错误传播/契约] src/agent_ops/task_center_executor.cpp:254-264 agent 任务已进入 poll() 并至少观察到一次 TaskCenter row；任务完成，用户在轮询间隔内点击 Clear Completed；下一次 poll 找不到 row，但 JobEngine::snapshot(lastSeenJobId) 仍为 Succeeded，进入该 fallback |
| AG3-02-F03 | P2 | `src/agent/spatial_tools/sample_tools.cpp:374-380` | spatial:sample_features 未逐项校验 fields[] 为字符串，object/array 元素会在 asString() 处抛 Json::LogicError；错误被 MCP 边界降级为无 INVALID_PARAMETER 语义的未分类错误，不构成进程崩溃。位置：src/agent/spatial_tools/sample_tools.cpp:371-382 |
| AG3-02-F04 | P2 | `src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267` | [P2][数值/科学正确性] src/agent/spatial_tools/spectral_spatial_tools.cpp:253-267 外部光谱栅格的 WAVELENGTH 全部为正，但内部乱序或重复，例如 [500, 700, 600]；back()>front() 仍成立，continuum_valid=true |
| AG3-02-F05 | P2 | `src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98` | [P2][单位/科学正确性] src/agent/spatial_tools/spectral_spatial_tools.cpp:94-98 ENVI/HDF-EOS 等外部产品声明 WAVELENGTH=0.66、WAVELENGTH_UNITS=um；工具把 0.66 当作 0.66 nm |
| AG3-02-F06 | P2 | `src/agent/runtime/agent_tool_host.cpp:859-867` | [P2][生命周期/GUI 线程重 IO] src/agent/runtime/agent_tool_host.cpp:859-867 Copilot 会话调用 spatial:geometric_registration（inspect_misalignment/multimodal_register）、spatial:raster_inspect、spatial:vector_inspect 或 asset:export； |
| AG3-02-F07 | P2 | `src/agent/widgets/download_center_widget.cpp:233-238` | [P2][资源上限/JSON] src/agent/widgets/download_center_widget.cpp:233-238 用户本地 download-history.json 被损坏、手工替换或通过 SICNU_DOWNLOAD_HISTORY 指向一个超大文件；构造 Download Center/dock 时进入 loadHistory() |
| AG3-02-F08 | P2 | `src/agent/widgets/output_preview_widget.cpp:158-166` | [P2][资源上限/生命周期] src/agent/widgets/output_preview_widget.cpp:158-166 选中一个由慢速/远程 VRT 或卡死 GDAL driver 支撑的栅格产物，然后在 thumbnail 完成前关闭 Outputs panel 或退出应用 |
| AG3-02-F09 | P2 | `src/agent/widgets/output_preview_widget.cpp:94-103` | [P2][数值/边界] src/agent/widgets/output_preview_widget.cpp:94-103 栅格第一个下采样像素是 NaN/Inf（常见于角落 NoData），后续像素正常 |
| AG3-02-F10 | P2 | `src/agent_ops/repair_approval.cpp:243-255` | [P2][安全/熵源] src/agent_ops/repair_approval.cpp:243-255 在使用确定性 std::random_device 的 MinGW/libstdc++ 工具链上生成 repair approval secret/nonce；进程重启后 gInstanceCounter 回到 1，consumed ring 清空 |
| AG3-02-F12 | P2 | `src/agent/tool_catalog/agent_tool_catalog.cpp:569-608` | [P2][契约/逻辑] src/agent/tool_catalog/agent_tool_catalog.cpp:569-608 MCP 调用 search_tools，modalities:"optical,sar"，期望匹配任一 modality |

**A2 · 应用层（汇总 issue #2857，剩余 13 条）**

| 编号 | 级别 | 位置 | 问题摘要 |
| --- | --- | --- | --- |
| UI3-02-F05 | P2 | `src/app/shell/workflow_session_controller.cpp:963` | [P2][状态机/错误传播] src/app/shell/workflow_session_controller.cpp:963 pipeline 最后一个步骤 Completed，但 commitTaskOutput() 因输出无效、只读或注册失败而返回失败 |
| UI3-02-F06 | P2 | `src/app/qgsclipboard.cpp:523` | 剪贴板跨 CRS 转换失败仍返回未转换要素，粘贴调用方会把源 CRS 坐标写入目标图层，造成静默空间错位；位置 src/app/qgsclipboard.cpp:523-535 |
| UI3-02-F09 | P2 | `src/app/obia/rs_obia_main_window.cpp:1101` | [P2][错误传播/证据] src/app/obia/rs_obia_main_window.cpp:1101 已有 uncertainty.csv sidecar，但表头缺失、行被截断或含非数值 |
| UI3-02-F12 | P2 | `src/app/main_window.cpp:502` | [P2][错误传播/持久化] src/app/main_window.cpp:502 canWrite() 预检通过，但实际 sidecar 序列化阶段 SICNU catalog 写入失败 |
| UI3-02-F13 | P2 | `src/app/main_window.cpp:564` | [P2][线程/性能] src/app/main_window.cpp:564 大型或慢速存储上的脏项目达到 autosave 间隔 |
| UI3-02-F15 | P2 | `src/app/session/crash_record.cpp:315` | crash payload 超过 32 KiB 时按字节截断可能破坏 JSON 结构，导致崩溃记录无法解析、最近通知/任务诊断丢失；位置 src/app/session/crash_record.cpp:309-317 |
| UI3-02-F16 | P2 | `src/app/session/recovery_dialog.cpp:220` | [P2][错误传播] src/app/session/recovery_dialog.cpp:220 sidecar 目录只读、文件被占用或删除失败 |
| UI3-02-F17 | P2 | `src/app/qgis_app_facade.cpp:382` | [P2][生命周期/错误传播] src/app/qgis_app_facade.cpp:382 Stop Editing 选择 Discard，provider 的 rollBack() 返回 false |
| UI3-03-F02 | P2 | `src/app/widgets/roi_statistics_widget.cpp:260` | [P2][并发] src/app/widgets/roi_statistics_widget.cpp:260,361 启动整幅或大 ROI 统计→worker 通过 !self 检查后、读取 m_requestEpoch 前，GUI 线程销毁面板；或新请求在 band checkpoint 附近递增 epoch |
| UI3-03-F03 | P2 | `src/app/workbench/georef_dual_window.cpp:553-557` | [P2][生命周期] src/app/workbench/georef_dual_window.cpp:553-557 Load Source/Reference→开启 Swipe→再次 Load Source 或 Reference→旧 layer 的 QPointer 被清空→关闭再打开 Swipe |
| UI3-03-F04 | P2 | `src/app/workbench/classification_studio_widget.cpp:49-107` | [P2][性能][旧账仍在] src/app/workbench/classification_studio_widget.cpp:49-107,225 对大栅格调用 runMagicWandAt()；当前 git grep 显示生产代码没有该槽的调用方，只有 tests/test_classification_studio_widget.cpp 直接调用 |
| UI3-03-F05 | P2 | `src/app/widgets/cross_section_widget.cpp:125` | [P2][数值] src/app/widgets/cross_section_widget.cpp:125 栅格像素对角长度超过 INT_MAX（例如超大 int 维度栅格），用户绘制跨整幅 transect；ceil(length) 超过 int 范围 |
| UI3-03-F06 | P2 | `src/app/widgets/roi_statistics_widget.cpp:314-317` | [P2][数值] src/app/widgets/roi_statistics_widget.cpp:314-317 ROI 图层含远离栅格的超大但有限坐标，或栅格 geotransform 将 ROI bbox 映射到超出 int 范围的像素坐标 |

**A3 · Vendored QGIS 本地部分（汇总 issue #2858，剩余 14 条）**

| 编号 | 级别 | 位置 | 问题摘要 |
| --- | --- | --- | --- |
| VD-01-F01 | P2 | `src/core/pal/feature.cpp:2593` | [P2][空输入] src/core/pal/feature.cpp:2593 通过公开 PAL API 创建带空 GEOS_POINT、非空 label size 的 QgsLabelFeature，注册到开启 DrawLabels 的 pal::Layer，随后调用 Pal::extract()。Util::unmulti() 会保留空点，GEOSisValid_r() 对空点返回 valid； |
| VD-01-F02 | P2 | `src/core/pal/geomfunction.cpp:294` | [P2][边界] src/core/pal/geomfunction.cpp:294 同类:4 直接调用公开函数 GeomFunction::reorderPolygon()，传入 x={0,1,2,3}、y={0,0,0,0}。新增守卫允许该输入；convexHullId() 发现所有点共线，最终 convexHull.resize(top + 1) 只保留 2 个点，随后第 294 行直访 convexHull[2] |
| VD-02-F01 | P2 | `src/core/plugin_host.cpp:251` | [P2][生命周期 / 资源泄漏] src/core/plugin_host.cpp:251 PluginHost::loadPlugins() 先加载 allowlisted native 插件，再扫描 Python 插件目录；若 Python metadata.txt 的 name 与已加载 native 插件同名，loadPythonPlugin() 覆盖唯一属主条目。随后 plugin(name) 返回 Python 实例， |
| VD-02-F02 | P2 | `src/core/proj/qgscoordinatereferencesystem.cpp:3272` | [P2][构建] src/core/proj/qgscoordinatereferencesystem.cpp:3272 使用 PROJ < 9.2 的头文件编译本文件；该版本没有 PJ_TYPE_DERIVED_PROJECTED_CRS 枚举 |
| VD-02-F03 | P2 | `src/core/proj/qgscoordinatereferencesystem.cpp:2990-2992` | CRS 数据库同步把 PROJ code 查询失败当作合法空列表，可删除整个 authority 的 tbl_srs 记录并提交；位置 src/core/proj/qgscoordinatereferencesystem.cpp:2753-2757,2990-2994 |
| VD-04-F01 | P2 | `src/core/qobjectuniqueptr.h:103-106` | QObjectUniquePtr::reset() 缺少自赋值保护，裸指针自赋值会把已删除对象的悬垂指针写回 QPointer，造成 double delete；位置 src/core/qobjectuniqueptr.h:103-106,167-170 |
| VD-04-F02 | P2 | `src/core/qgis.h:6898-6908` | qgsDoubleToString 未校验负 precision 的计算域，INT_MIN 可触发有符号溢出，极负精度会把有限输入格式化为 "nan"；位置 src/core/qgis.h:6898-6908 |
| VD-05-F03 | P2 | `src/gui/antigravity_codeeditor_stubs.cpp:704-705` | HTML frame 的 URL/表达式/样式表编辑先由 setter 刷新，stub 又以禁用缓存的默认参数刷新一次，造成重复网络抓取与嵌套事件循环；位置 src/gui/antigravity_codeeditor_stubs.cpp:704-705,715-720,744-749 |
| VD-05-F04 | P2 | `src/gui/antigravity_codeeditor_stubs.cpp:751-763` | HTML 来源模式切换未同步编辑控件 enabled 状态，URL 模式下 HTML 源码仍可编辑但不生效，Manual 模式下 URL 仍可误改；位置 src/gui/antigravity_codeeditor_stubs.cpp:751-763,786-817 |
| VD-07-F01 | P2 | `src/gui/vector/qgsvectorlayerproperties.cpp:1065-1075` | [P2][边界] src/gui/vector/qgsvectorlayerproperties.cpp:1065-1075 图层至少有两个命名样式；选择 Save Multiple Styles…，勾选多个 QML/SLD 样式，输出基名为 C:\out\layer.qml；若 C:\out\layer_<第一个样式>.qml 已存在，styleIndex == 0 跳过碰撞检查，直接保存 |
| VD-09-F04 | P2 | `src/core/textrenderer/qgstextrenderer.cpp:1342-1354` | [P2][生命周期] src/core/textrenderer/qgstextrenderer.cpp:1342-1354 公共 setFillSymbol(nullptr) 后绘制 shape 背景 |
| VD-09-F07 | P2 | `src/core/vectortile/qgsvectortileutils.cpp:369-372` | [P2][契约] src/core/vectortile/qgsvectortileutils.cpp:369-372 styleUrl 为 https://host/path/style.json，sprite 为 ./sprite |
| VD-09-F08 | P2 | `src/gui/auth/qgsauthconfigedit.cpp:63-66` | auth disabled 或 authcfg 未加载分支读取尚未由 setupUi() 赋值的 buttonBox，存在未初始化指针访问 UB；常规 UI 在 disabled 时不开放该入口，故降为 P2。位置：src/gui/auth/qgsauthconfigedit.cpp:50-66 |
| VD-10-F05 | P2 | `src/gui/qgsexpressionbuilderwidget.cpp:1221` | [P2][错误传播] src/gui/qgsexpressionbuilderwidget.cpp:1221 导出表达式到磁盘已满/配额耗尽或发生短写的文件系统 |

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8ef6a2daa..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；清单条目的"位置"若落在其中 → 该条 `deferred-owned-by-<PR#>`，不改；对应 PR 合入后 rebase 并移回工作清单。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. **逐条定位核对**：对 39 条各执行一次——位置列的文件在 `origin/master` 上是否存在；引用行处是否仍是摘要所述的代码（粘入 BASELINE.md 每条 3–5 行上下文）；不是则按摘要中的符号名重定位并记录新行号。同一步里标注该条触发的入口（MCP 工具名 / 槽函数 / 公开 API）。
5. **"本地修改 vendored QGIS 的约定"**写入 BASELINE.md：读 `gh pr view 3006`（vendored-w1 批次）的文件清单与 diff，看它修改 `src/core`、`src/gui` 时用什么标注（注释前缀、补丁清单、或没有约定）；读 `gh pr view 3006` 正文中 wontfix 那一条的理由。若仓库没有约定 → 默认做法见 Autonomy defaults 第 2 条。
6. 读前序记录：`gh pr view 3010`、`gh pr view 3011`、`gh pr view 3006` 三条 PR 的正文（三张清单上一批的处置表体例、"跨片需求"与 wontfix 理由的写法）——它们的 `.planning/` 目录名各不相同，以 `gh pr view <n> --json files` 的输出为准；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`。
7. **测试落点盘点**写入 BASELINE.md：对 39 个位置文件，逐个找出 `tests/CMakeLists.txt` 中编译或链接到它的测试目标（`git grep -n '<文件名>' -- tests/CMakeLists.txt`），以及已有的同主题测试文件（如 `tests/test_swarm_fix_vendored.cpp`、`tests/test_swarm_fix_agent*`）；每个测试目标记一条 `ctest -N -R '<名>::'` 的匹配数与一次定向运行的基线结果。
8. 落盘 `.planning/p2p3-inline-a-agent-app-vendored-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/p2p3-inline-a-agent-app-vendored-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余条目的编号清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 39 个位置与各自的入口；核对测试落点）；#2 = 内循环对抗审查 + 终审（P0/P1：修复是否改变既有数值结果或对外契约；"防御性校验"是否把合法输入也拒绝；是否引入新的生命周期或线程问题；wontfix 的理由是否成立；vendored 文件的改动是否越出最小守卫）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则——尤其"外科手术式修改"与"不做无关重构"——+ 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/p2p3-inline-a-agent-app-vendored-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 每轮只构建该轮改动影响的测试目标。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps`/`free` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条先按"位置 + 触发条件"复现，再判定是产品缺陷、测试缺陷还是清单描述过期 | R1–R9 |
| `.agents/skills/tdd/SKILL.md` | 产品缺陷修复先写失败用例（用例名含清单编号） | R1–R10 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R9, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`docs/development/master-residuals.md` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：清单以本文内嵌的三张表为准；处置状态 ∈ {fixed, fixed-test, already-fixed, not-reproduced, wontfix-with-reason, deferred-owned-by-<PR#>, deferred-qgis-vendored, needs-product-track}；每行带证据指针（用例名或复现命令）。
2. **失败项处置**：清单描述的问题在当前主干上已不存在 → `already-fixed`，附 `git log -S` 或 `rg` 证据；本机不复现 → `not-reproduced`，附最小复现尝试；修复会改变既有数值结果或对外契约且无法判定哪一侧正确 → `needs-product-track` 并写明两种读法；条目要求的是重构而非缺陷修复 → `wontfix-with-reason`，理由写到"风险大于收益"的具体依据；A3（vendored）→ 只加最小守卫（空输入 / 越界 / 自赋值 / 未初始化指针的检查），不重构上游代码；仓库对本地修改 vendored QGIS 没有约定时，每处改动上方加一行注释 `// exp-rs <清单编号>: <一句话原因>`，并在 DECISIONS.md 记录"这是新增的标注方式"；需要改变上游行为语义（而不仅是守卫）才能修的 → `deferred-qgis-vendored`，在 PR_BODY 给出补丁建议；`UI3-03-F04`（生产代码无调用方的槽）→ 取"删除死槽并同步其测试"或 `wontfix-with-reason`，以 `git grep` 的调用方证据为准；生命周期类条目（`AG3-02-F06`、`AG3-02-F08`、`UI3-03-F02`、`UI3-03-F03`）→ 修复不得改变调用方可见的行为。
3. **命名/编号**：新增回归测试 `tests/test_<a1|a2|a3>_w2.cpp`（可各拆多个；每个 `TEST_CASE` 名含清单编号）；每轮一个 commit（`fix(<a1|a2|a3>): <编号列表> <一句话>`）；处置台账追加在 `docs/development/master-residuals.md`；不新增 ADR。
4. **资源与超时**：单条的复现 + 归因 + 修复 + 定向测试 ≤ 20 分钟；每轮 ≤ 4 条；超时记 EVIDENCE.md 并在本轮末尾重试一次，两次超时则该条按已有材料给出处置。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；不访问 gist。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；清单之外的条目（即使同文件）不处理。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 清单规模与剩余量 | 六张清单附件（经带认证的 `gh api gists/<id>` 取得，未截断）：可解析 844 条 = EN 448（issue 声明 463）/ AG3 26 / UI3 28 / VD 26 / TE 191 / X 125；扫描 12-20 以来 65 个已合入 PR 的正文：374 条被提及、470 条从未被提及；三张小清单的未提及部分为 AG3 12 / UI3 13 / VD 14 |
| 39 个位置在当前主干有效 | 对 `origin/master` = `8ef6a2daa`：39 个位置文件全部存在，引用行号均不超出文件行数 |
| 上一批的粒度可产出 | `gh pr list --state merged`：#3006（vendored 12 条）、#3010（agent 11 条）、#3011（app 18 条）均于 2026-12-28 当天合入，正文为逐条处置表 |
| 测试清单已被清偿但 issue 仍开放 | `gh pr view 2880` → MERGED（2026-12-26）"测试增量 P2/P3 清单清偿（#2859，191 条）"；`gh issue view 2859` → OPEN |
| 写"清偿整张清单"的 track 不产出 | `gh pr list --state all --head zcode/swarm-p2p3-wave2-202612` → 空（2026-12-28 下发，无分支、无 PR） |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → 仅 #3019（测试与门禁脚本，不含本清单的位置文件） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A1（R1–R3） | Agent 核心 12 条 | 逐条处置；回归用例名含编号；`tests/test_a1_w2*.cpp` |
| A2（R4–R6） | 应用层 13 条 | 同上；`tests/test_a2_w2*.cpp`（离屏 Qt） |
| A3（R7–R9） | Vendored 本地部分 14 条 | 最小守卫 + 标注注释；`tests/test_a3_w2*.cpp`；改动文件集合 ⊆ A3 位置文件 |
| R10 | 补跑与台账 | 两次超时条目的补跑；`docs/development/master-residuals.md` 追加 39 行处置；PR_BODY 处置表 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 39 条定位核对 + vendored 约定 + 测试落点盘点 + GOAL/BASELINE 落盘 | 28 |
| 1–4（R1–R10，每轮 18） | 内循环：R1–R3 工作包 A1；R4–R6 工作包 A2；R7–R9 工作包 A3；R10 补跑与台账 | 180 |
| 5 | 收口（全部被改动测试目标的定向复跑）+ 认证（`local-gate --fast`）+ 文档 | 40 |
| 6 | 交叉复核（3 只读子代理） | 28 |
| 7 | 复核发现修复 + Rebase + PR | 24 |

内循环协议（每轮）：① 从当前分片取 ≤ 4 条 → ② 逐条按位置与触发条件复现并归因 → ③ 产品缺陷先写失败用例（名含编号）→ ④ 最小修复 → ⑤ 定向 `ctest -R`（先 `ctest -N` 记匹配数）→ ⑥ commit → ⑦ 在 EVIDENCE.md 轮次表回填处置。循环出口：39 条全部有处置 / 达到 rounds<=10 / 阶段包线用尽。

## Required planning files

`.planning/p2p3-inline-a-agent-app-vendored-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 39 条定位核对表、测试落点表、vendored 约定、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 39 条各有处置 → PR_BODY 的处置表恰 39 行，编号集合与本文三张表逐一对应；每行有且仅有一个状态与一个证据指针；`deferred-*` 与 `needs-product-track` 合计 ≤ 8 行。
2. 修复有回归 → 状态为 `fixed` 的条目各至少对应一个在本机通过的用例，用例名含清单编号：`ctest -N -R 'AG3-|UI3-|VD-'` 的匹配数 ≥ `fixed` 行数（数字与清单写入 EVIDENCE.md），运行 100% passed。
3. 被改文件所属测试目标复跑 → BASELINE.md 测试落点表中的每个目标在收尾时定向运行一次，结果逐个写入 EVIDENCE.md；基线上已红的用例逐条标注归属，不得多于基线。
4. vendored 约定 → `git diff --name-only origin/master -- src/core src/gui` 的每一行都在 A3 的位置文件集合内；`git diff origin/master -- src/core src/gui` 中每个改动块上方有 `// exp-rs <清单编号>:` 注释或仓库既有约定的标注。
5. 不越界 → `git diff --name-only origin/master -- src` 中除 `src/agent`、`src/agent_ops`、`src/app`、`src/core`、`src/gui` 之外无其它路径，且 `src/agent`、`src/app` 下的改动文件均可在 A1 / A2 的位置列找到依据（直接助手文件在 PR_BODY 中列明其服务的那一条）。
6. 不跑全量 → EVIDENCE.md 中不出现 `run_fast_suite.py` 的调用记录；所有验证均为定向测试。
7. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master` 与 `OWNED_BY_OPEN_PR` 表无交集。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0 → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/p2p3-inline-a-agent-app-vendored-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/p2p3-inline-a-agent-app-vendored-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-p2p3-inline-a-agent-app-vendored-202612 -b zcode/p2p3-inline-a-agent-app-vendored-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/p2p3-inline-a-agent-app-vendored-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/p2p3-inline-a-agent-app-vendored-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/p2p3-inline-a-agent-app-vendored-202612 --title "fix: OCR 深审 P2/P3 —— agent / app / vendored 三张清单中从未认领的 39 条（内嵌清单）" --body-file .planning/p2p3-inline-a-agent-app-vendored-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
