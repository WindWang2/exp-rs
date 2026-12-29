# DECISIONS — fast-suite-last-nine-202612

unattended 模式：每个"本应询问"的点在此记录选项与所取默认。

## D-1 · 基点前移（2026-12-29）

- 情形：GOAL 写作时 #3019 开放、基点 `8ef6a2daab`；Phase 0 实测 #3019 已合入，origin/master = `08653f39d8`，开放 PR = 0。
- 选项：(a) 停在 8ef6a2daab 建分支、合入后再 rebase；(b) 直接基于 08653f39d8。
- **取 (b)**：GOAL 的 track 定义即 "worktree … off `origin/master`"；#3019 的 16 文件进入无保护区，`master-residuals.md` 可直接追加（其追加许可条件"#3019 合入后"已满足）。风险（#3019 改动与本 track 冲突）由 rebase 节奏覆盖。

## D-2 · 历史查询必须显式 `origin/master`

- 情形：本地 `master` 停在 `8de0c23f44`（落后 origin），不带 revision 的 `git log -S` 会查旧历史得到假空（Case 2 的 EN-10-F16 初查即落此坑）。
- **取**：Phase 0 起一切 `git log/show/grep` 显式带 `origin/master` 或已验证的 SHA。

## D-3 · `git check-ignore -v` 的预期输出形态（runbook 第 2 步）

- 情形：runbook 要求 `git check-ignore -v <GOAL.md>` "无输出（exit 1）"；实际 `-v` 形式在白名单生效时输出命中的 `!` 规则行（exit 0），plain 形式才是"无输出 exit 1"。
- **取**：以 plain 形式为准（`git check-ignore .planning/fast-suite-last-nine-202612/GOAL.md` → exit 1 = 未被忽略 ✓，实测通过）；`-v` 输出一并留档佐证命中白名单规则。runbook 的语义要求（文件不被忽略）满足。

## D-4 · 条 8 棘轮修复形态

- 选项：(a) 3 条新中文串 `QObject::tr(...)` 包装（nonui_zh 23→20，tr_zh_source 0→3 ≤ 292 ✓）；(b) 3 条改英文（nonui_zh 23→20，其余门禁零接触）；(c) 抬高 allow 上限 —— GOAL 明令禁止。
- **取 (b)**，推翻初判 (a)。理由：`check_translation_freshness.py`（:27-30）对"regenerated catalog 含 tracked .ts 没有的消息"直接 FAIL——tr 包装必须同步给 `resources/translations/sicnu_zh_CN.ts` 补条目，而该文件不在本 track 写范围内；且 `src/processing/` 全层除 band_tools.cpp 外**零中文字面量**（英文/ tr 包装是 processing 层既定惯例），band_tools 的 20 条中文是 burn-down 遗留而非惯例。英文改写与惯例一致、不触碰写范围外文件、两个门禁（audit + freshness）均不新增负债。三条译文（R3 执行）：
  - `无法写入输出 NoData 声明。` → `Failed to write the output NoData declaration.`
  - `无法写入输出波段元数据 %1。` → `Failed to write the output band metadata %1.`
  - `无法写入输出数据集元数据 %1。` → `Failed to write the output dataset metadata %1.`

## D-5 · I1 锁超时失败路径（初判，R5 执行时复核）

- 选项：(a) 超时 → 走既有 `_DISCOVERY_FAILED` 占位路径（ctest 不中断，单条红）；(b) 超时 → FATAL_ERROR（中断整个 ctest）。
- **取 (a)**：与 wrapper 的既有哲学一致（一个坏点一条红，不拖垮整轮）；占位测试超时上限 = 3×probe 既有机制照用。锁为 fcntl 型：持锁进程死亡 OS 自动释放、残留锁文件无害 —— 恢复路径 = 无需恢复，注释写明（对抗审查关注点）。

## D-6 · 条 2 处置类别（初判，R3 执行时复核）

- 归因：`6cfb85b94f`（PR #3007）有意把 QUAC 估计改为 tile-streaming 并移除 `basis` 字段（提交正文明言"truthful QUAC estimate"、 admitted-gate false-reject 修复）。
- **取 `fixed-test`**：断言更新为 256-tile 工作集契约（tileWidth/tileHeight=256、ram=1048576、QUAC==DOS 同型），mosaic 断言不动（现行实现仍 basis=dynamic/512/4194304）。用例名保持不变（注册片段兼容 Completion gate）。

## D-7 · 构建策略：定向 target，不跑全图（2026-12-29 23:35）

- 情形：worktree 首次全图构建 = 28,846 条 ninja 边，-j2 全速估计 4 小时以上；而 `scripts/local-gate.sh --fast` 的 build 步**只构建受影响 target**（`--target …` 白名单，:121-135 注释明言"GOAL wording: build the AFFECTED targets — a full build on the shared host costs hours per track"）。
- 选项：(a) 等全图构建；(b) 定向构建本 track 需要的二进制。
- **取 (b)**：定向构建九条的 8 个 Catch2 二进制 + `capability_knowledge_tool`（条 4 再生成器）；后续每轮修复后仍走同一 preset 的定向 `--target` 重建；local-gate --fast 的 build 步按其自身白名单自足。全图构建不执行（EVIDENCE 如实记录）。资源纪律不变：`CMAKE_BUILD_PARALLEL_LEVEL=2`、load 阈值监控。

## D-8 · 条 9 偶发修复方案（初判，R4 执行时复核）

- 归因：in-flight 窗口 = `QtConcurrent::run`（QThreadPool 全局池）上的 `RsSegmentMap::fromGeoTIFF( bigLabels 4000×4000 )`，时长不确定（热页缓存下毫秒级）；断言 `isBusy()`/三条 admission `-1` 依赖 worker 仍在运行——满套件负载下窗口可能提前关闭。
- 选项：(a) RUN_SERIAL / 加 sleep / 加长等待 —— GOAL 明令禁止；(b) QThreadPool 占位门闩：startRehydrate 前用 N 个阻塞在 QSemaphore 上的任务占满全局池（N = maxThreadCount），worker 必然排队；admission 断言确定性通过后释放信号量，链路照常结算（成功路径 → errorModalCount==0 保持）；(c) FIFO/GDAL 阻塞文件 —— GTiff 需 seek，失败路径触发 error modal，破坏 `errorModalCount()==0` 断言，弃。
- **取 (b)**：纯测试内、产品零改动、无 sleep、确定性；占位任务在 qScopeGuard 中释放/回收，不跨用例泄漏（QtConcurrent 全局池即共享状态本身——该方案消除用例对池调度时序的依赖）。

## D-9 · 条 3 裁决 = `fixed-source`（运行时实证，2026-12-30）

- 定向基线断言原文：`tests/test_download_center_restore.cpp:391 REQUIRE_FALSE( QFileInfo::exists( dir ) )` → `!true`、`:444` 同型。#3019 表中"REQUIRE_FALSE( QFileInfo::exists(…) ) → !true"逐字吻合。
- 实证（临时 INFO/WARN 探针 + 直接运行二进制）：fullyOurs 拒绝原因为 **"file outside the manifest: delivered/manifest.json"** —— manifest 自己被当成外来文件。
- 根因：`260ca76b40`（PR **#3013** WP C）写 `info.dir().relativeFilePath( path )`，而 `QFileInfo::dir()` 返回的是**父目录**（把 `…/delivered` 当文件取其所在目录），相对路径带上 `delivered/` 前缀，永不等于裸 `manifest.json` → 每个完全自有导出目录都被判外来 → "replace in place" 与 staging 清理全部静默降级为兄弟路径新导出。同提交引入该测试且自述"GUI 测试二进制仍被 D-16 阻塞"——回归从未运行。
- 处置：**`fixed-source`**（改动无意、实现背离同 PR 声明的 "replace in place" 契约）：`info.dir()` → `QDir( dir )`（`src/agent/widgets/download_center_widget.cpp` 一行 + 注释）。回归用例 = #3013 自带的、因 D-16 未跑过的既有用例（TDD 形态天然成立：失败用例先于修复存在）。
- 产品源候选集合更新（写范围条款）：`src/agent/widgets/download_center_widget.cpp` 正式入集（BASELINE §3.5 三栏）。PLAN.md"预期产品源改动 = 空集"据此推翻。
- 验证：`./tests/test_download_center_restore` → All tests passed (176 assertions in 6 test cases)；`ctest -R 're-export never overwrites|cleanup removes only product-marked' -j1` → 100% passed（2/2）。
