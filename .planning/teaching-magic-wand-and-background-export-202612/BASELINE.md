# BASELINE — teaching-magic-wand-and-background-export-202612

Captured: 2027-01-01（本 track Phase 0 实际执行日）。全部盘点基于 worktree HEAD =
`f4ac91982bba75a003942fe069fea6143cb6db0d`（= 2026-12-31 之后的 `origin/master`，见下）。

## 1. Origin 状态

- `git fetch origin --prune` → `origin/master` = `f4ac91982bba75a003942fe069fea6143cb6db0d`。
- `git log --oneline 8610e22ff..origin/master`（GOAL 捕获基线 → 当前，共 10 个提交）：

```
f4ac91982b fix(python): re-arm the stdout drain without UniqueConnection on a lambda (#3035)
73f9e7d489 fix(app): register the command palette before composing the help base (#3034)
ea0e071036 test(help): align the huge-fields oracle with the bounded-refusal contract (#3033)
615f0ed51b test(mixed): sync w4_50 oracle with the bounded-timeout contract (#3032)
4e0b55292f test(dataset): keep the 100k scale fixture's overlaps inside scenes (#3031)
722ecc9ccc test(mission): read the sunk selection_snapshot.h in the ContextRules gate (#3030)
c79fde0230 test(buildci): restore finaliser-last ordering; add missing QJsonValue include (#3029)
b33dcd64ea fix(agent): drop the superseded gain/bias limitation and regenerate pages (#3028)
9543aed230 test(runtime,otb): sync two stale oracles with audited production contracts (#3027)
b38a0c4774 test(io): let netcdf shared-library curl references resolve at runtime (#3026)
```

- 与本 track 写范围的交集：`tests/CMakeLists.txt`（他人在 16255–16290 行附近的 d15 区块
  未动，新增/改动集中在别的测试目标上）→ rebase 时只保本 track 追加行。
  `src/app/main_window_workbench.cpp`（#3034）被触碰 —— 本 track 不写该文件，无冲突。

## 2. OWNED_BY_OPEN_PR

`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`（0 条）。
无开放 PR；下表为空。

| PR | headRefName | 路径 | 本 track 处置 |
| --- | --- | --- | --- |
| （无） | — | — | — |

gh 登录态：`gh auth status` → Logged in to github.com account WindWang2（keyring，https 协议）。
Mission 覆盖度检查：不适用（无开放 PR）。

## 3. 魔棒现状盘点（`runMagicWandAt` 及其邻居）

### 3.1 代码路径（`src/app/workbench/classification_studio_widget.{h,cpp}` @ f4ac91982b）

调用链：`ClassificationStudioWidget::runMagicWandAt(QPoint, double)`（cpp:877-895）
→ `RsRoiMagicWandTool::extractRegion` / `extractRegionPath`（cpp:300-332）
→ `floodFillMask`（cpp:225-297）→ `readLayerPlanes`（cpp:49-107）；
轮廓提取 `maskOutlines`（cpp:117-213）。

- **输入**：`seedPixel`（QPoint，像素坐标）、`spectralTolerance`（double，来自调用方；
  `runMagicWandAt` 调 `extractRegion` 时使用默认 `maxPixels = 50000`、`connectivity = 8`）。
- **读栅格**：`readLayerPlanes` 一次性把整层全部 band 读成 `std::vector<float>` 平面
  （band-sequential），并构建 `valid[]`（任一 band NoData 或非有限 → 0）。
  分配失败（`std::bad_alloc`/size_t 溢出）返回空平面（#1934 防护）。
- **相似度度量**：归一化欧氏距离平方 —— `dist2 = Σ_b (sample[b]-seed[b])² / bands`，
  接受条件 `dist2 <= tol²`（`tol2 = spectralTolerance * spectralTolerance`；阈值语义 =
  "到种子光谱的均方谱差 ≤ 阈值平方"）。
- **遍历方式**：BFS 队列（8 邻域默认，支持 4/8）；`visited` 在入队时标记；
  `region.mask` 在出队时置 1。NoData 像元永不入队、不作种子（cpp:247, cpp:280）。
- **预算/上限**：`while (!queue.empty() && accepted < maxPixels)` —— `maxPixels` 限制
  **已接受像元数**（默认 50000）。队列非空但预算用尽 → 截断（现实现无类型化标记，
  mask 直接短）。
- **返回**：`RegionMask{width, height, mask}` → `maskOutlines` 沿裂缝边生成多边形环
  （整数格点、内部在左、鞍点保留两条出边、最右转优先），按包围面积降序排序。
  `extractRegionPath` → 全部环按 OddEvenFill 的 QPainterPath（孔洞保留）；
  `extractRegion` → 仅最大环的 QPolygonF（兼容投影）。
- **`runMagicWandAt` 行为**（cpp:877-895）：`mLayer` 为空 / `mClassTable` 无当前行 → 静默返回；
  取当前行 class id；`extractRegion` 得空多边形 → 返回；否则 `emit roiExtracted(classId, polygon)`；
  若有 `roiPathExtracted` 接收者，再跑一次 `extractRegionPath` 并 `emit roiPathExtracted`。
  同步执行（界面线程上整层读 + BFS）。
- **失败分支**（均返回空区域，无类型区分）：null/invalid layer、空平面、尺寸非法、
  种子越界、种子 NoData、`maxPixels <= 0`、connectivity ∉ {4,8}。

### 3.2 既有测试断言（`tests/test_classification_studio_widget.cpp`）

对 `runMagicWandAt` 的两处 TEST_CASE（重构后必须原样通过）：

1. `"Studio magic wand emits the extracted ROI with the selected class"`（行 94-114）：
   磁盘 100×100 单 band Float32（圆 r=20 @ (50,50) 值 100，背景 0）层 + palette {7} →
   `runMagicWandAt(QPoint(50,50), 5.0)` → `roiExtracted` 恰 1 次；classId == 7；
   `QPolygonF::size() >= 4`。
2. `"Studio wand is QPointer-safe against destroyed layers"`（行 116-135）：未绑定层 /
   `layer.reset()` 后调用 → 不崩溃、`roiExtracted` 0 次。

其余 TEST_CASE（palette 表、slider/combo 信号、F12 面板）与魔棒无关但同一目标编译
`classification_studio_widget.cpp`（经 `test_fixture_workbench_shell` 静态库）。

### 3.3 工作台接收 ROI 的既有公开接口

- 信号：`roiExtracted(int classId, const QPolygonF)`（旧外环投影）、
  `roiPathExtracted(int classId, const QPainterPath)`（精确 odd-even 区域）。
- 生产代码中**没有任何** `roiExtracted`/`roiPathExtracted` 接收者（grep 仅命中定义与测试）；
  分类工作台在 `openClassificationStudio()`（`main_window_view.cpp:563-660`）创建，
  `bindInputLayer` 仅由 `main_window_view.cpp:641` 以当前选中 raster 层调用。
- `RsRoiMagicWandTool` 是 widget 头里的公开 QObject（h:147-168），仅被 widget 自持（`mWand`）。

### 3.4 画布 ↔ 工作台现成连接

无直接连接。工作台是独立 QMainWindow 的 central widget；画布点击路径的现成范例是
`RsRoiSpectrumTool`（工具→回调→主窗口槽），本 track 沿用该形态把结果送回工作台。

## 4. 地图工具与命令体例

### 4.1 地图工具结构（模板 = `rs_roi_spectrum_tool.{h,cpp}`）

- 基类 `QgsMapTool`；构造 `(QgsMapCanvas*, QgsRasterLayer*, ResultCallback)`；
  `QPointer<QgsRasterLayer>` 持层；`canvasPressEvent/MoveEvent/ReleaseEvent/DoubleClickEvent`
  重写；`deactivate()` 重写做自释放（abandoned polygon → deleteLater）。
- 回调契约：每次 finish 恰好回调一次（失败也回调，错误文案随参）；**调用方是唯一所有者**，
  在回调内恢复前一个 map tool 并 `release()->deleteLater()`。
- 激活点：`main_window_processing.cpp:325-389` `activateRoiSpectrumTool()`——重入时先
  `unsetMapTool(abandoned)` + `deleteLater()`（#1745：延迟释放、恰好一次）；`selfGuard`
  （`shared_ptr<QPointer<Tool>>`）破构造期自引用；菜单入口
  `main_window_menus.cpp:604-606`（RS → Analysis → Spectral Analysis → "ROI Mean Spectrum..."）。
- `SwipeMapTool`（toggle 型，`main_window_processing.cpp:669-711`）：canvas 父化防泄漏
  （#1389）；再点退出恢复 pan tool；状态栏消息。
- `MeasureTool`：常规 `QgsMapTool` + rubber band；命令 checkable 态由
  `canvas->mapTool()` 反推（`command_defs.cpp:295-304`）。
- `MapToolManager`（`map_tool_manager.{h,cpp}`）：集中 new 全部 QgsMapTool、
  `m_allTools` 清理表、析构先 `unsetMapTool` 再手动 delete（防 canvas ~QObject 双删）。
  Rs* 工具（swipe/roi_spectrum）**不经** MapToolManager —— 由窗口成员直管；
  本 track 的 `RsMagicWandTool` 沿用 Rs* 形态（GOAL 写范围同时含 map_tool_manager 登记，
  二者取一即可满足"登记"；DECISIONS 记录取窗口成员直管 + 命令激活，与 swipe/roi_spectrum
  同例，map_tool_manager 不改动）。
  （更正：GOAL write scope 列了 `map_tool_manager.{h,cpp}`（登记）——但 swipe/roi_spectrum
  两个先例都不在 manager 里注册；把 widget 型工具塞进 manager 反而引入跨对象耦合。
  采取与最近先例一致的窗口成员直管，写范围条目按"可登记处"理解并在 DECISIONS.md 记录。）

### 4.2 命令登记形态

- 定义在 `src/app/workbench/command_defs.cpp` `registerShellCommands()`：`RS_CMD` 宏
  （id/title/desc/icon/category）+ `d.handler = [window]{ window->slot(); }` +
  `registry->registerCommand(d)`。工具型先例：`map.swipe`（command_defs.cpp:319-325，
  handler → `window->toggleSwipeTool()`）。
- 菜单消费：`main_window_menus.cpp` 的 `addCmd(menu, "id")`（registry projection，
  installShortcut=true；行 135-141）。
- 快照可用性：`d.availability`/`d.explain` 用 `ContextRules`；canvas 工具态经
  `QgsMapCanvas::mapToolSet → registry->refreshAll()`（command_defs.cpp:58-62）。
- 注册表本体 `command_registry.{h,cpp}`：`registerCommand` 拒空 id/handler、拒重 id、
  拒重 shortcut；projection action 缓存于 `m_actions`。

### 4.3 长任务接入任务中心的既有做法

- 统一 GUI 适配器：`src/app/shell/gui_job_adapter.h` `GuiJobHandle::submitJob(req,
  executor, cancelCallback, autoLoad, onSuccess, onFailure, onProgress)`（TaskCenter 行 +
  进度 + 取消 + 结果解析一体化）。
- 任意后台工作挂 TaskCenter 的最小例子：
  `src/app/georeferencer/rs_georeferencing_session.cpp:461-497` —— 构造
  `JobRequest` + 自定义 `JobExecutor`（lambda 内跑 Qgs 任务）+ `cancelHook`（→ task->cancel()），
  `sicnu::TaskCenter::instance().submitJob(req, jobExec, cancelHook)` 返回 taskId；
  失败返回 <0。
- Copilot 侧轻量后台（无 TaskCenter 行）：`agent_tool_host.cpp:937-970` 的
  QtConcurrent + `QFutureWatcher<HeavyOutcome>`（pair<SpatialToolResult, threw>），
  watcher 挂 `keeper`，异常转 `native_dispatch_error`；析构排空见
  `agent_tool_host.cpp:1028-1044`（cancel 全部 run + detachedRetention）。
- python-approval 快照同惯用法：`agent_tool_host.cpp:753-781`。

## 5. `asset:export` 现状盘点

### 5.1 `execute()` 全路径（`governance_tools.cpp:1015-1192` @ f4ac91982b）

主线程读取点（全部在拷贝/读库阶段，导出前完成）：
1. `service()`（cpp:60 — `AgentServices::instance().workspaceService()`）与
   `AgentServices::instance().dataManager()`；`!ws || !ws->isStoreOpen() || !manager` → `unavailable()`。
2. `requireStringField(input,"destPath")` → 失败 `INVALID_PARAMETER`/"validation"。
3. `collectOutputRecords(manager, ws)`（cpp:1362 — 读 governance mirror + DataManager
   provenance，两处主线程存储）。
4. `loadWorkspaceArchiveLedger(ws, ledger)`（cpp:173 — 读 WorkspaceService 侧 ledger）+
   `applyArchiveOverlay`。
5. 选择：`assetIds`（未知 id → `NOT_FOUND`）或 `executionId`（无输出 → `NOT_FOUND`）；
   都无 → `INVALID_PARAMETER`（"assetIds or executionId is required…"）。
6. 目的地校验：`pathsOverlap`（containment 权威，弱规范形）；自定义 `zipPath` 的父目录
   不得落入治理树。任一 Unknown/Yes → `EXPORT_DEST_INVALID`/"validation"。
7. `sicnu::outputs::exportOutputsToDirectory(records, dest, options{archiveLedger})`
   （Qt-free 内核：预算预检 TooLarge → 自建唯一暂存目录 `.exp-rs-export-<suffix>`（dest
   同父目录）→ 逐文件 copy + sha256 → manifest.json → `fs::rename(staging, dest)` 原子发布；
   InvalidDestination（dest 已存在等）/IoError → `failure(result.error,
   exportStatusToString(status), "io", false)`；TooLarge 不进该 if —— 
   注意：现 inline 路径对 TooLarge/SplitFormatConflict 不映射 typed failure，直接落入
   成功信封分支（status 非 Success/Partial 时 manifestPath 为空 —— 逐字段保留现状）。
8. 成功信封 `out`：`status`=exportStatusToString、`manifestPath`、`copied`、`missing`、
   `failed`、`totalBytes`(Int64)、`destination`=destPath。
9. 可选 zip：`zipExportedDirectory(destPath, zipPath, &err)`（governance_tools.cpp:1433，
   QGIS zip 适配器；zip 先写唯一 temp 再移动到 zipPath —— #3020 原子替换；失败 →
   `zipFailed:true`+`zipError`，不污染成功信封；成功 → `zipPath` 字段）。
10. 可选 verify：`verifyExportedTree(manifestPath)` → `verified:true`/`verifyError`。

取消语义现状：inline 路径无 `shouldStop` —— 不可取消；内核在 shouldStop 触发时
（非 split）把剩余条目记 `missing/cancelled` 并**仍发布**部分结果到 dest
（split 模式才保留暂存、不发布）。

### 5.2 全部错误码与结果字段（逐字段保持清单）

错误：`INVALID_PARAMETER`（destPath 缺失；无选择）、`NOT_FOUND`（未知 assetId；executionId
无输出）、`EXPORT_DEST_INVALID`（重叠/不可解析）、`exportStatusToString(InvalidDestination|IoError)`
（io 类，retryable=false）、`unavailable()`（无 workspace/manager）。
成功字段：`status` `manifestPath` `copied` `missing` `failed` `totalBytes` `destination`，
可选 `zipFailed` `zipError` `zipPath`，可选 `verified` `verifyError`。

### 5.3 调用点与线程（`agent_tool_host.cpp`）

- `asset:export`/`asset:discard` ∈ `spatialOutputsWrite`（cpp:145-151）→ 审批类
  `asset-write`（cpp:735）；执行在 `execute()` 的 spatial 分支（cpp:930-972）：
  `heavySpatialTool`（仅 raster/vector_inspect）→ QtConcurrent；其余
  （含 asset:export/discard）**inline 同步**（cpp:971）。
- 下放体例（对等保障，#3022）：worker 异常 → `HeavyOutcome{., threw=true}` →
  watcher（主线程）转 `native_dispatch_error`；host 析构 `cancel(host_closed)` +
  在途调用排空（cpp:1028-1044，AG3-02-F06）。
- python-approval 快照（cpp:753-781）：主线程取参数 → QtConcurrent 拍快照 → watcher 回主线程。

### 5.4 现有测试覆盖（`tests/test_asset_output_tools.cpp`，qt_add_executable，链接
sicnu_agent/sicnu_processing/sicnu_task_center/sicnu_data）

- "asset:export copies with a sha256 manifest and refuses overlapping destinations"：
  成功信封（status=EXPORT_OK、copied=1、manifestPath 可解析、sha256 双向一致、verify=true）；
  重叠 dest → `EXPORT_DEST_INVALID` 且 dest 不存在；无选择 → `INVALID_PARAMETER`；
  未知 id → `NOT_FOUND`。**全部走 inline `execute()` —— 断言原样保留。**
- "asset:export and asset:discard do not execute before host approval"（行 360-408）：
  目录含 `asset:export` + 审批门。
- `test_a1_w2.cpp:408-411`：源契约钉 —— copilot 文档正文不得含 "asset:export" 的
  （下放承诺）——语义是"不下放整段 execute"；本 track 拆分后仍不把 execute 整段下放
  （begin/commit 在主线程），契约不破。

## 6. 测试落点

| 生产文件 | 编译/链接进测试目标 | ctest -N 基线 | 定向基线运行（离屏） |
| --- | --- | --- | --- |
| `src/app/workbench/classification_studio_widget.cpp` | `test_fixture_workbench_shell`（静态库，tests/CMakeLists.txt:17627-17677）→ `test_classification_studio_widget` / `test_magic_wand_roi` / `test_feature_scatter` 等（foreach，行 16260+，TEST_PREFIX `<目标>::`，TIMEOUT 120） | 待构建后记录（二进制未建时 `ctest -N` 计 0） | 待构建后记录 |
| `src/app/map_tools/swipe_map_tool.cpp` | `test_swipe_map_tool`（行 7866-7885，链接 test_fixture_app_shell/test_fixture_dialog） | 同上 | 同上 |
| `src/app/map_tools/rs_roi_spectrum_tool.cpp` | `test_roi_spectrum_tool`（行 7944-7965） | 同上 | 同上 |
| `src/agent/spatial_tools/governance_tools.cpp` | `test_asset_output_tools`（行 11567-11583，qt_add_executable；`sicnu_agent` 等全栈链接）；`test_governance_tools`（行 6781，TIMEOUT 300） | 同上 | 同上 |
| `src/agent/runtime/agent_tool_host.cpp` | copilot host 测试族（`test_agent_tool_host*`，经 sicnu_agent） | 同上 | 同上 |

基线构建（`cmake --preset linux-dev` exit 0）+ 定向目标构建结果与各目标
`ctest -N`/首次运行记入 EVIDENCE.md §Phase 0。

## 7. 关键设计事实（影响实现，Phase 0 判定）

1. `exportOutputsToDirectory` 内核已 Qt-free、已内建"唯一暂存 + 原子 rename 发布 +
   shouldStop 协作取消 + 预算"；但**非 split 取消会发布部分结果到目标**。
   门禁 4 要求"取消后目的地保持原样、暂存无残留" → 拆分路径必须把内核目标指向
   工具自管的暂存目的路径，取消/提交语义在工具层闭环（写范围不含
   `src/processing/framework/output_export.*`）。
2. `zipExportedDirectory` 已是"temp 构建 + 移动"的原子替换（governance_tools.cpp:1433）。
3. `runMagicWandAt` 的 mask 在无预算截断时是纯不动点（连通分量），与遍历顺序无关；
   有预算截断时保持 `accepted < maxPixels` 出队侧截断语义即可逐像元对齐旧行为。
4. `readLayerPlanes` 一次性全层读是内存热点（`UI3-03-F04` "再谈像元预算/分块" 的由来）；
   核心按分块缓存读取重写 I/O 层，比较逻辑逐行保留。
5. 命令注册表 + `command_defs.cpp` 是命令唯一登记处；菜单必须走 registry projection
   （ui-architecture §12.2 / menus.cpp:129-141）。
6. GUI 长任务挂 TaskCenter 的现成最小接口：`TaskCenter::submitJob(req, executor, cancelHook)`
   （georeferencing 例子）；魔法棒工具用它拿到可取消的 Task Center 行。
