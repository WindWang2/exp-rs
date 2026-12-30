# REVIEW_LOG — p2p3-inline-a-agent-app-vendored-202612

三份独立只读审查 + 主代理内联自查。子代理均为 Explore（只读工具集），未派生子代理、未构建、未运行 ctest（仅 `ctest -N`/读源/`git grep`）。
级别口径：P0 = 必然崩溃/数据损坏/错误结果；P1 = 可复现回归、线程安全违规、对外契约破坏；P2 = 边界/健壮性缺口；P3 = 风格/注释/测试精度。

## Review 1 · Phase 0 基线审计（子代理 #1，Explore，只读）

| 项 | 结论 |
|---|---|
| 职责 | 独立核对 39 个位置在 HEAD = `08653f39d8` 的现状与入口；测试落点盘点 |
| 39 个位置 | 文件全部存在；**21 条已修**（带注释守卫）/ 14 条在案 / 4 条待复核 |
| 对处置的影响 | 把"39 条真修"的预期改写为"已修条目补钉住测试 + 在案条目真修"，直接决定了 fixed 13 / already-fixed 24 的分布 |
| 测试落点 | 给出 30 余个源文件 → 测试目标的映射与三种注册模板（一行式宏 / qgis_core·gui 契约车道 / 显式块） |
| 读码误判 1 处 | `VD-04-F02` 判 already-fixed——被行为级钉住推翻（HEAD 上 `qgsDoubleToString(1.5, INT_MIN)` 仍输出 "nan"；既有 w5_01 只钉 `1e19,-3` 的 long-long 域）→ 改判 fixed（DECISIONS D14）。**行为证据优先于读码结论** |
| P0 / P1 | 0 / 0 |

## Review 2 · 对抗审查（子代理 #2，Explore，只读）

审查快照：工作树 10:27–10:49（期间主代理并发修正 F06/F15/D18，审查方已在 F6 指出证据过期）。范围：`git diff origin/master -- src tests/CMakeLists.txt` + 三个新测试文件 + 台账/决策/基线。

**结论：P0=0 · P1=0 · P2=1 · P3=5。**

逐项核验（全部 OK）：AG3-02-F06 (a) 结果文档逐字段一致 (b) 异常对等 (c) worker 仅按值捕获工具句柄与 args (d) 两工具不访问 GUI 线程状态 (e) `asset:export` 读 `AgentServices::dataManager()/workspaceService()`，排除理由成立 (f) `waitForFinished()` 不转事件循环、无死锁路径 (g) 无既有测试依赖同步完成；AG3-02-F12 契约三方证据一致、无测试钉 AND；`qgsDoubleToString` 在 [-300,-1] 逐位一致；`boundedFilter` 无合法空白调用方；crash payload 最多 41 次渲染、丢最旧、格式仍为内成员；ROI epoch 全部 11 处读写点改对；cross-section/ROI clamp 对正常输入逐值相同；swipe setter 无副作用累积；PAL `return {}` 对空候选安全（`pal.cpp` 不假设至少一个候选）；`NotificationStore` 无信号、无递归；wontfix / needs-product-track 理由成立；vendored 改动仅两文件两块、均带 `exp-rs` 标注；fixed 项用例在修复前均会失败，无伪回归。

| ID | 级别 | 位置 | 主张 | 处置 | 状态 |
|---|---|---|---|---|---|
| F1 | P2 | `src/app/widgets/roi_statistics_widget.cpp` 像素映射 | `std::clamp` 原样放行 NaN，损坏的 geotransform 仍到达 `static_cast<int>`（UB；非回归） | `finiteBox` 判定：非有限 bbox 走既有 "ROI outside raster extent." 分支，不进入窄化；`test_a2_w2::UI3-03-F06` 加钉 | fixed |
| F2 | P3 | `src/app/session/recovery_dialog.cpp` copy 失败分支 | copy 未留下文件时 `QFile::remove` 返回 false，每次 copy 失败都误报"staged 无法清理" | 两分支改为 `QFileInfo::exists( staged ) && !QFile::remove( staged )` 才告警；`UI3-02-F16` 钉改为存在性守卫形态 | fixed |
| F3 | P3 | `src/app/qgsclipboard.cpp` 通知正文 | "Transform error caught: 3" 把计数当作错误详情，语义别扭（D18 的既有消息复用约束所致） | 复用串的 `%1` 改填首个失败的异常原因 `e.what()`，多于一个失败时追加语言中立的后缀 `(N)`；`UI3-02-F06` 钉随之收紧 | fixed |
| F4 | P3 | `tests/test_a2_w2.cpp` F03/F06 钉；另 5 处钉偏弱 | F03 只验注释与早已存在的 `setMapTool`；F06 的 `tr( "Paste features" )` 被 5 个既有调用点满足；AG3-02-F02/F09、VD-02-F01/F02、VD-07-F01 的 needle 为通用 token | 全部改为**有序结构断言**（区域有界 + 先后次序 + 负断言）：F03 create-once → enable → setBase → setCompare → setMapTool 且 create-once 分支内无 setBaseLayer；F06 报告调用点与 `translate(...).arg(firstFailure)` 的相邻性；VD-02-F02 逐处向上扫描最内层开放条件必须是 PROJ `#if`（`#else`/`#elif`/裸 `#endif` 判失败）；VD-07-F01 注释与 exists 循环之间不得出现按位置豁免；AG3-02-F02 在 4000 字节区域内核对三个 job 状态 → 执行结果的同分支映射 | fixed |
| F5 | P3 | `tests/test_a3_w2.cpp` 注释 | 头注释仍写 VD-04-F02 already-fixed；正文说 "the integer 2" 而断言 0 | 两处注释改正（fixed；指数封顶 300 → 1.5@INT_MIN 为 0） | fixed |
| F6 | P3 | 证据时效 | i18n 日志判 FAIL 的是 D18 改串前的版本；两个测试二进制早于当前测试源码 | 重编 + 重跑（新套件 37/37、带前缀既有目标 95/95、无前缀二进制直跑 35 用例全过）；i18n 日志重跑为 PASS（24754 = 24754，new messages=0） | fixed |

### 主代理内联自查（宿主重启后的复审，先于 Review 2 完成）

| 项 | 发现 | 处置 |
|---|---|---|
| AG3-02-F06 | Qt6 在 `QFutureWatcher::result()` 处重抛 worker 异常，而 finished 槽在原 try/catch 之外 → 内联路径的 `native_dispatch_error` 对等被破坏（本次改动引入的回归） | worker `catch(...)` + pair 标志位 → 同款错误结果（D16） |
| AG3-02-F06 | `asset:export` 的 `execute()` 读主线程 `DataManager`/`WorkspaceService`，不可下放 | 重集合收敛为两个纯路径工具（D15） |
| AG3-02-F06 | host 析构不等待在途 GDAL 调用 → `OutputPreviewWidget` 记录的 exit-139 同类风险 | 命名 watcher + 析构 `waitForFinished()` 排空（D16） |
| UI3-02-F15 | 注释误写"丢最新"，实际数组 newest-first、丢的是最旧 | 注释与测试断言更正（D17） |
| 翻译门禁 | 新增 3 条 `tr()` 使 `check_translation_freshness.py` FAIL（24754→24757），`.ts` 不在写范围 | 复用既有已翻译消息（D18）；门禁恢复 PASS |

## Review 3 · Standards / Spec（子代理 #3，只读）

（待填）
