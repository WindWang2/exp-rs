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

复查补充（review #2 P1/P2）：`destPath: ""` 在内核另有独立前置拒绝
（"destination is empty"，同为 InvalidDestination 信封）——一并搬入 begin 段；
两条 dest 检查置于 selection/overlap 检查之后，保持 master 的拒绝优先序
（例：已存在目的地 + 未知 assetId 仍先报 "unknown assetIds"）。

## D8 — 取消的兜底清理在 worker 侧

取消检测（内核返回 Partial + error=="cancelled"）在 `runAssetExportStage` 内处理：
`fs::remove_all(暂存)` 后返回类型化 cancelled 标记 → 无论 watcher 是否丢弃结果
（run 已 cancelling 时 host 直接 return），文件系统都无残留。备选（watcher 里清理）
存在 run 终止后不执行的窗口，弃用。

复查补充（review #2 P1）：存在第二个窗口——cancel 落在 run 的收尾 poll 之后
（zip/verify 期间）：run 末尾再 poll 一次并自行清理（主修复）；host 丢弃分支
（terminal/cancelling、worker 异常）也调 `abandonAssetExportStaging` 兜底，
两个窗口均无残留。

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

## D14 — 命令注册的落点：command_registry.cpp 内的注入式注册函数

GOAL Completion gate 6 要求 `classification.magic_wand` 字符串出现在
`command_registry.cpp`。仓库体例里命令定义集中在 `command_defs.cpp`（registerShellCommands），
但直接把 handler 写进 command_registry.cpp 会引用 `QgisDesktopWindow` 槽符号——该 TU
被 `test_fixture_workbench_shell` 编译，测试链接里没有主窗口符号，会断测试链接。
取法：`command_registry.{h,cpp}` 提供 `registerMagicWandCommand(registry, activate, active)`
（id / 标题 / 描述 / category / checkable 在此文件；handler 与 checked 探针由 shell 注入
std::function），`main_window_menus.cpp` 在菜单投影前调用并注入 `[this]{ activateMagicWandTool(); }`
与 canvas 工具名探针。注册表 TU 保持零主窗口符号引用。

## D15 — 激活魔棒时确保分类工作台存在并绑定当前图层

结果回填的接收方是 ClassificationStudioWidget（惰性创建于 openClassificationStudio）。
`activateMagicWandTool()` 每次调用 openClassificationStudio()（存在即复用并 show/raise），
随后 `bindInputLayer(当前活动 raster)`，再激活工具——ROI 落地时工作台可见且绑定正确。

## D16 — 拆分路径的两处错误文案角落差异（如实披露）

Phase 0 盘点保证"字段与错误码逐字段一致"。两处错误**文本**在拆分后携带暂存路径而非
最终路径：(a) 大目录打包成功但 zip 失败时，`zipError` 形如 "zip failed for <暂存zip路径>"
（inline 为最终 zip 路径）——成功路径的 `zipPath` 字段不受影响；(b) `verifyError` 的
不匹配描述可能内嵌暂存树内路径。这两处只影响罕见失败分支的 message 子串；code、
字段集合、成功路径逐字段不变，PR_BODY 据实列出。

复查补充（review #2 P3）：第三处同类角落——commit 段 zip 发布失败时 `zipError` 为
"cannot publish zip <最终zip> (fresh archive kept at <暂存zip>)"（inline 同形失败引用
.tmp 临时路径）。code、字段集合不变，PR_BODY 据实列出。

## D17 — 魔棒工具无画布级视觉反馈控件，进度/取消走任务中心

Autonomy default 2（复用任务中心既有呈现，不新造控件）：工具不建 rubber band/进度条；
生长进度经 RSOperatorContext::reportProgress 进任务中心条目，取消经任务的 cancel hook。
工具以 `objectName = "rsMagicWandTool"` 供命令 checkedState 探针（canvas.mapTool() 反查），
与 D14 的注入式探针配合，避免主窗口暴露额外查询接口。

## D18 — 后台生长的栅格读取：worker 专用 GDAL 按路径适配器

图层 provider 句柄不作跨线程共享（roi-spectrum 先例：worker 按路径重开数据集，图层
析构与 worker 读取零耦合——#3020 的 libgdal exit-139 教训同源）。核心库提供两个适配器：
`RasterLayerMagicWandSource`（provider 分块读，主线程同步 widget 路径专用）与
`RasterFileMagicWandSource`（GDALOpen 私有句柄，worker 专用）。两适配器对同一
GTiff 产生逐像元相同平面（test_magic_wand_map_tool 的 parity 用例断言）。

## D19 — 预算截断的"取消后兜底清理"落在 worker（run 段）

取消检测 = 内核返回后复查 shouldStop 标志（覆盖"复制循环结束后才置位"的竞态）。
置位 → 删除自管暂存目录 → 返回 cancelled 标记。host 侧 watcher 丢弃结果（run 终止）也
不残留文件；destination 全程未触碰（内核目标是暂存路径，见 D6）。

