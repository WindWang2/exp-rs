# DECISIONS — teaching-magic-wand-and-background-export-202612

无人值守模式：以下每条 = 选项 × 取舍 × 依据。GOAL Autonomy defaults 之外的实现级决策。

## D1 — 魔棒"像元预算"的计数口径

GOAL default 1 写"像元预算默认 4,000,000 次访问"。旧行为里 `maxPixels` 限制的是**已接受
像元数**（出队侧 `accepted < maxPixels`）。为使"重构不改语义 + 对比用例逐像元一致"
可成立，预算口径取**已接受像元数**（4,000,000 默认），截断点与旧 `maxPixels` 语义同侧
（出队侧）。"次访问"读作"次接受"。备选（按 provider 读取次数计数）会改变截断 mask 的
构成，破坏逐像元对比，故不取。

## D2 — widget 路径预算保持 50000

`runMagicWandAt`（同步槽）保持旧默认 `maxPixels=50000`（public seam 的现状行为，
test_classification_studio_widget 断言依赖）；地图工具路径用新默认 4,000,000。
同一核心，不同预算参数。

## D3 — Qt-free 边界画法

`rs_magic_wand.h` 不 include 任何 Qt/QGIS 头（`QgsRasterLayer` 仅前向声明），
核心数据为 std:: 类型；`makeRasterLayerSource`（QGIS provider 分块适配器）的**实现**
在 cpp 内 include qgis 头。轮廓多边形化（QPainterPath/QPolygonF 组装）留在 widget 侧，
analysis 库不引入 QtGui 类型。

## D4 — Rs* 地图工具不经 MapToolManager 登记

GOAL write scope 列了 `map_tool_manager.{h,cpp}`（登记）。盘点结论：swipe/roi_spectrum
两个同类先例都由窗口成员直管（`QPointer` 成员 + 槽内懒建 + unset/deleteLater 生命周期），
MapToolManager 只管 QgsMapTool 家族导航/编辑工具且析构序列敏感（#1389/#1745 教训都在
窗口侧）。把 widget 回填型工具塞进 manager 引入跨对象耦合且无先例。取窗口成员直管；
`map_tool_manager.{h,cpp}` 不改动（写范围条目按"工具登记所在处"理解，登记处 =
`main_window.h` 成员 + 命令注册表）。

## D5 — ROI 回填接口：最小扩展为 widget 公开方法

地图工具生长完成后需要把区域送回工作台。选项：(a) 直连 widget 私有信号——不可能；
(b) 新信号 `magicWandRegionReady` + 主窗口转发；(c) widget 公开方法
`acceptMagicWandRegion(int classId, const QPainterPath&, const QPolygonF&)`，内部
emit 既有 `roiPathExtracted` + `roiExtracted`。取 (c)：保持"接收选区结果的既有接口
（两个信号）不变"，类公开面最小扩展（GOAL write scope 预留了"最小扩展"）；主窗口
无需新转发信号。

## D6 — asset:export 提交段的落点

"界面线程提交"实现为主线程 watcher 回调里的 `commitAssetExportStage`：
两个廉价 `fs::rename`（暂存目录→dest、暂存 zip→最终 zip 路径）+ manifestPath 重指向 +
信封组装。内核原有的"内核内暂存 + 原子发布"发生在 worker 侧但目标是**工具自管暂存
路径**（`.exp-rs-copilot-<uuid>`，dest 同父目录，保证同文件系统）——因为内核在
非 split 取消时会发布部分结果到目标路径，直接以 dest 为内核目标会让"取消后目的地
保持原样"不成立（内核文件属 read-only 范围，不能改内核取消语义）。

## D7 — dest 已存在检查移到 begin 段

内核对目标路径做 `fs::exists → InvalidDestination("destination already exists: …")`。
拆分后内核目标是暂存路径（唯一名，永不冲突），dest 的存在检查必须在 begin 段补上，
信封（错误文本、code、category、retryable）与内核完全一致，inline 组合路径行为不变。

## D8 — 取消的兜底清理在 worker 侧

取消检测（内核返回 Partial + error=="cancelled"）在 `runAssetExportStage` 内处理：
`fs::remove_all(暂存)` 后返回类型化 cancelled 标记 → 无论 watcher 是否丢弃结果
（run 已 cancelling 时 host 直接 return），文件系统都无残留。备选（watcher 里清理）
存在 run 终止后不执行的窗口，弃用。

## D9 — inline execute() 保留为三段同步组合

MCP standalone / CLI / 现有测试全部经 `SpatialTool::execute()` 同步路径。保留
`execute()` = begin+run+commit 同线程组合，现有断言（test_asset_output_tools 等）
原样通过；copilot host 才走拆分异步路径。这也满足 #3022 的"结果与错误码不变"两路对齐。

## D10 — 魔棒后台执行的载体

选项：(a) 裸 QtConcurrent（无任务中心行）；(b) TaskCenter::submitJob + 自定义
JobExecutor + cancelHook（georeferencing 体例，rs_georeferencing_session.cpp:461-497）。
GOAL 要求"长任务经任务中心可追踪、可取消"且 gate 3 验证"任务中心出现并在结束时移除
对应条目"。取 (b)。jobExec 内跑核心、进度回调转发任务进度、cancelHook 置取消标志；
完成后条目转入终态（活动列表移除）由 TaskCenter 既有生命周期保证，测试以任务终态
+ 不在活动集合断言。

## D11 — 夹具生成方式（gate 2 的"重构前输出"）

基线构建完成、任何改动**之前**：临时 Catch2 目标（未入 git 的 scratch 文件 +
tests/CMakeLists.txt 临时行）调用基线 `RsRoiMagicWandTool::extractRegionPath`/
`extractRegion` 于两个合成输入（100×100 圆盘单带；8×8 双带非平凡平面），dump 环顶点
字面值 → 写入 `test_magic_wand_core.cpp` 常量夹具 → git checkout 丢弃临时改动。
核心用内存 source 复现同输入 → 逐像元（mask）与顶点级对比。

## D12 — rubber band / 视觉反馈

只用既有令牌：`SicnuUi::Tokens::Light/Dark::mapSelect`（themeIsDark 选择），
`SicnuUi::Tokens::statusRunning` 用于任务进度文案颜色——不新增令牌，QSS 不动
（test_theme_selector_parity 不受影响）。

## D13 — 翻译流程

`resources/translations/sicnu_zh_CN.ts` 按仓库既有 lupdate 流程再生成（找 CMake/脚本
里的 lupdate 目标执行），只填新增串译文，不手改结构。02 track 同改 `band_tools.cpp`
条目 —— 本 track 后到，rebase 时按 GOAL 提示处理。
