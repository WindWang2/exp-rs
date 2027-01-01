# PLAN — teaching-magic-wand-and-background-export-202612

Branch: `zcode/teaching-magic-wand-and-background-export-202612` · Worktree: `../exp-rs-teaching-magic-wand-and-background-export-202612` · Base: `f4ac91982b`

## 工作包 → 提交序列

1. **commit 0（Phase 0）**：`.gitignore` 白名单 + `GOAL.md` + `BASELINE.md`（本目录）。
2. **commit A1（生长核心抽取）** —— 实现落点定稿：
   - `src/analysis/classification/rs_magic_wand.{h,cpp}`（已按此设计写好，待基线夹具后联编）：
     核心 `growMagicWandRegion` + 两个适配器 `RasterLayerMagicWandSource`（provider 分块，
     widget 同步路径）与 `RasterFileMagicWandSource`（worker 私有 GDAL 句柄，见 D18）；
     头文件零 Qt/QGIS include（QgsRasterLayer 仅前向声明）。块缓存 64 块全清淘汰
     （~17MB/band 上界），BFS 邻域序逐字保留（kDx8/kDy8 同序保证预算截断逐像元一致）。
   - widget：删除 readLayerPlanes/floodFillMask（孤儿化），`extractRegion(Path)` 走核心，
     `maskOutlines` 与 QPainterPath/QPolygonF 组装留在 widget；新增公开
     `acceptMagicWandRegion(mask, w, h)`（D5，发既有两信号）。
   - 登记 `src/analysis/classification/CMakeLists.txt` 无条件段（已完成编辑）。
   - `tests/test_magic_wand_core.cpp`：内存 source，≥8 用例 + 夹具（hole 12×12 双带
     NoData 掩码、disk 预算 1000 截断掩码 —— scratch dump 取得）。
   - 夹具生成：`tests/test_scratch_mw_dump.cpp`（临时，含基线 floodFillMask 逐字副本），
     dump /tmp/mw_fixture_*.txt 后 git checkout tests/CMakeLists.txt 并删除 scratch 文件。
3. **commit A2（魔棒地图工具）**
   - 新文件 `src/app/map_tools/rs_magic_wand_tool.{h,cpp}`：`RsMagicWandTool : QgsMapTool`。
     - 构造 `(QgsMapCanvas*, QgsRasterLayer*, ClassificationStudioWidget* target, int defaultBudget=4'000'000)`；
       `canvasReleaseEvent` 单击 → 屏幕坐标 → 像素坐标（`mapToLayerCoordinates`/extent 换算）→
       校验层有效性 → TaskCenter `submitJob(req, jobExec, cancelHook)`（georef 体例）：
       jobExec 内 `growMagicWandRegion`（进度 → 任务进度；shouldStop → cancel 标志），
       结果经主线程回调回填 widget。
     - 生命周期：`QPointer<QgsRasterLayer>` + `QPointer<ClassificationStudioWidget>`；
       `deactivate()`/层移除（`QgsProject::layerWillBeRemoved`）/目标析构 → cancelHook 生效，
       回调侧 QPointer 复查，销毁对象零回写；rubber band 用 `SicnuUi::Tokens` mapSelect 色。
     - 结果回填：构造 QPainterPath（OddEven）+ QPolygonF 外环 → 经 widget 新增的最小公开入口
       `acceptMagicWandRegion(int classId, const QPainterPath&, const QPolygonF&)` 发出
       `roiPathExtracted`+`roiExtracted`（既有信号，最小扩展；DECISIONS 记录）。
   - 命令：`command_defs.cpp` 注册 `classification.magic_wand`（handler →
     `window->activateMagicWandTool()`）；菜单：Analysis → Classification →
     "Magic Wand Selection"（registry projection）；`main_window.h` 加槽声明 +
     `main_window_view.cpp` 实现激活逻辑（重入替换，roi_spectrum 体例）。
   - 新测试 `tests/test_magic_wand_map_tool.cpp`（离屏）≥ 5 用例：点击后 ROI 回填 /
     停用取消在途且无回写 / 图层移除不崩溃 / 命令在注册表 / TaskCenter 条目出现且结束移除。
4. **commit B（产物导出转后台）**
   - `governance_tools.h/.cpp`：拆 `AssetExportTool::execute()` 为三段自由函数（同文件）：
     - `beginAssetExportStage(input, inlineResult&) → std::optional<AssetExportSnapshot>`
       （主线程：unavailable/INVALID_PARAMETER/NOT_FOUND/EXPORT_DEST_INVALID 全部原样；
       dest 已存在检查补在此处，信封与内核一致；快照仅值类型：records、ledger 值、
       destPath、zipPath、verify、stagingDestPath=dest 同父 `.exp-rs-copilot-<uuid>`）。
     - `runAssetExportStage(snapshot, shouldStop) → SpatialToolResult`（worker：内核对
       stagingDestPath 导出 → zip 对暂存目录（写 `<staging>.zip` 邻位）→ verify 对暂存树；
       触碰清单零主线程对象；**取消**（内核 Partial+error=="cancelled"）→ remove_all 暂存
       → 返回 typed cancelled 标记（目的地未动、无残留）。
     - `commitAssetExportStage(snapshot, workerOutcome) → SpatialToolResult`（主线程：
       `fs::rename(stagingDestPath, destPath)`（dest 出现并发 → 内核同款
       InvalidDestination 信封）、zip 改名至最终 zipPath、manifestPath 重指向 dest；
       组装信封字段与 inline 完全一致）。
     - inline `execute()` = 三段同线程组合（无 shouldStop）→ MCP/CLI 路径行为不变。
   - `agent_tool_host.cpp`：spatial 分支加 asset:export 专用路径：主线程 begin →
     QtConcurrent run（`HeavyOutcome` 同款 pair + 异常转 native_dispatch_error +
     shouldStop 绑 run->cancelFlag）→ watcher 主线程 commit → complete。
   - 新测试 `tests/test_asset_export_background.cpp` ≥ 6 用例：大目录导出期间零毫秒定时器
     ≥ 20 次（响应性）/ 取消后 dest 原样 + 暂存无残留 / 一致性（字段×错误码清单）/
     inline execute() 断言不回退 / 后台阶段线程检查（QtObjects 检查或线程 id 断言）/
     zip+verify 字段。
5. **commit C（文档与收口）**：USER_GUIDE.md / USER_GUIDE.en.md 各两节；ui-architecture.md
   §12.2 加一行 `classification.magic_wand`；台账 UI3-03-F04 两行改写（404 行 needs-product-track
   → 已落地；499 行 wontfix 行加"superseded by track"注）；zh_CN.ts 走 lupdate 再生成 + 填译。
6. **Phase 4**：最终 rebase → 显式构建 3 个新测试目标 + `local-gate.sh --fast` +
   `phase_gates`/`module_registry` + 全部 gate 命令。
7. **Phase 5/6**：三只读子代理复核 → 修复 → push → `gh pr create`。

## 明确不做

- 魔棒形态学后处理 / 多种子生长（OUT_OF_SCOPE）；导出增量/断点续传（OUT_OF_SCOPE）；
  不新增 ADR；不动 design_tokens/QSS；不改 `.github/**`；不运行全量套件。
