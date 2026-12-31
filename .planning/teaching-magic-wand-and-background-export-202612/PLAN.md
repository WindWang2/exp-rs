# PLAN — teaching-magic-wand-and-background-export-202612

Branch: `zcode/teaching-magic-wand-and-background-export-202612` · Worktree: `../exp-rs-teaching-magic-wand-and-background-export-202612` · Base: `f4ac91982b`

## 工作包 → 提交序列

1. **commit 0（Phase 0）**：`.gitignore` 白名单 + `GOAL.md` + `BASELINE.md`（本目录）。
2. **commit A1（生长核心抽取）**
   - 新文件 `src/analysis/classification/rs_magic_wand.{h,cpp}`：
     `sicnu::analysis::growMagicWandRegion(source, params, onProgress, shouldStop)`。
     - 输入抽象 `MagicWandRasterSource`（纯虚：width/height/bandCount/readBlock），
       Qt-free（std::only，不 include 任何 Qt 头）。
     - `RasterLayerSource` 适配器（QgsRasterLayer → source，分块 `provider->block` 读取
       + LRU-ish 块缓存）放在**同一头文件的可选层**？——否：适配器需要 qgis_core 头，
       破坏核心头 Qt-free。适配器放 `rs_magic_wand` 的 cpp 内 → 不行，widget 要用。
       方案：头文件分两层——核心纯 freestanding；适配器 `makeRasterLayerSource`
       声明在**同一头**但仅前向声明 `QgsRasterLayer`，实现放 cpp（cpp include qgis 头）。
       头文件仍然不 include Qt（只 `class QgsRasterLayer;` 前向声明）→ 头 Qt-free 可用。
     - 参数：`seedX/seedY`、`spectralTolerance`、`maxPixels`（默认 4,000,000）、
       `connectivity`（4/8，默认 8）、`blockSize`（默认 256）。
     - 结果：`MagicWandRegion{width, height, mask(0/1), acceptedPixels, status}`；
       `MagicWandStatus { Complete, BudgetReached, Cancelled, InvalidSeed, InvalidInput }`。
       预算截断 → `BudgetReached` + 部分 mask；取消 → `Cancelled` + 部分 mask；
       种子越界/NoData → `InvalidSeed`（空 mask，不启动生长）。
     - 语义逐行保留：`valid[]` 任一 band NoData/非有限 → 0；均方谱差 ≤ tol²；
       visited 入队标记；mask 出队标记；`accepted < maxPixels` 出队侧截断。
     - 进度：每接受一个像元回调一次 `acceptedPixels`（单调不减）；取消令牌
       `std::function<bool()>` 每出队检查。
     - 分块读取：BFS 访问像元时确保其所在 block 已载入（`std::unordered_map<uint64_t, Block>`，
       block = blockSize² × bands float + valid）；同 block 内多 band 一次 `provider->block`。
       内存上界 ≈ 访问足迹 + 常数（预算 4M 像元 ⇒ 有界）。
   - widget 改薄：`RsRoiMagicWandTool::extractRegion(Path)` 改为 `makeRasterLayerSource`
     + `growMagicWandRegion` + `maskOutlines`（maskOutlines 迁入核心文件，仍是实现细节；
     QPainterPath/QPolygonF 组装留在 widget 侧——Qt GUI 类型不进 analysis 库）。
     `runMagicWandAt` 签名与行为不变（同步、默认 50000、double 点击路径）。
   - 登记 `src/analysis/classification/CMakeLists.txt`（无条件段——核心无 OpenCV 依赖）。
   - 新测试 `tests/test_magic_wand_core.cpp`（Qt-free：内存 source 直接喂平面）≥ 8 用例：
     紧致区域 / 阈值边界（==tol² 接受）/ NoData 种子 / 种子越界 / 预算截断（部分+标记）/
     中途取消 / 进度单调 / 4-连通 vs 8-连通 / **对比夹具**（重构前输出，见下）/ budget 默认。
   - 夹具生成：基线构建完成后、改动前，用临时 catch2 目标跑基线
     `RsRoiMagicWandTool::extractRegionPath`（100×100 圆盘 + 一个双带非平凡输入），
     dump 全部环顶点到 stdout；字面值写进 `test_magic_wand_core.cpp` 的夹具常量；
     随后删除临时目标与文件（worktree 回到基线态再开始实现）。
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
