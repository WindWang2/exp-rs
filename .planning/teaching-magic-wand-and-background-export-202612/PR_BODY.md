feat(teaching): 魔棒选区落地为地图工具 · 产物导出转后台（界面线程保持响应）

> **未使用 CI，验收全部来自本地命令**（本 track 的 ci=none 硬规则：不读取任何
> CI 运行结果或 PR 检查状态）。全部本地命令、匹配数与退出码的台账见
> `.planning/teaching-magic-wand-and-background-export-202612/EVIDENCE.md`
> （「Phase 4 终验」小节为最终 rebase 之后的记录）与 `REVIEW_LOG.md`。

## 改了什么

### A · 魔棒选区落地为地图工具（UI3-03-F04，master 上零生产调用方的死代码 → 产品功能）

- 新核心 `src/analysis/classification/rs_magic_wand.{h,cpp}`：Qt-free 的
  `sicnu::analysis::growMagicWandRegion`（块缓存分块读取、进度回调、协作取消、
  4,000,000 像素预算；与重构前 `runMagicWandAt` 的逐像元行为一致——hole/预算截断
  两夹具取自重构前 scratch dump，逐像元对比通过）。
- 地图工具 `src/app/map_tools/rs_magic_wand_tool.{h,cpp}`：一次点击 = 一个任务中心
  跟踪的后台生长任务；种子像元在主线程解析，生长经 worker 专用按路径 GDAL 适配器
  （图层中途移除与任务无生命周期耦合），成功后经 QPointer 双守卫回填分类工作室；
  停用/销毁即取消在途任务。
- 命令 `classification.magic_wand`（注入式注册 `registerMagicWandCommand`，checkable，
  投影进分类菜单与视图菜单）；工作室新增公开入口
  `acceptMagicWandRegion(mask, w, h)`，发出既有 `roiExtracted`/`roiPathExtracted`。
- 工作室内的旧内联实现（`readLayerPlanes`/`floodFillMask`）删除，薄壳
  `extractRegionPath`/`extractRegion` 保留为兼容入口。

### B · copilot `asset:export` 拆分：界面线程拍快照、后台打包、界面线程提交

- `prepareAssetExportStage`（主线程）：全部校验与快照，拒绝信封逐字保持；
- `runAssetExportStage`（QtConcurrent worker）：纯文件系统打包到工具自有暂存目的地
  （`.exp-rs-copilot-<pid>-<ms>`，目的地的同级目录）+ zip + 校验，不触碰任何
  主线程对象（逐调用线程亲和确认见 REVIEW_LOG 的 14 行被调方表）；
- `commitAssetExportStage`（主线程）：原子 rename 发布 + 信封字段重指，竞态分支
  与内核 fail-closed 信封逐字相同。
- 取消双窗口闭合：worker 收尾 poll 之后再 poll；host 丢弃分支
  （terminal/cancelling、worker 异常）统一经 `abandonAssetExportStaging` 清理——
  目的地永不触碰、无暂存残留（测试断言 glob 计数 = 0）。

## 新增测试目标（全部 `TEST_PREFIX "<target>::"`，最终 rebase 之后 100% passed）

| 目标 | `ctest -N` 匹配 | 运行 |
| --- | --- | --- |
| `test_magic_wand_core` | 10 | 100% passed |
| `test_magic_wand_map_tool` | 5 | 100% passed |
| `test_asset_export_background` | 6（含新增空 destPath SECTION） | 100% passed |

终验合并 run（含回归与门禁）：**100% tests passed out of 55**；`phase_gates`、
`module_registry` 各运行 passed；`test_theme_selector_parity` 4/4 passed；
`bash scripts/local-gate.sh --fast` 退出码 0（摘要粘 EVIDENCE.md）。

## `asset:export` 线契约一致性清单（Phase 0 快照逐项对照，master ↔ 拆分实现）

参数（6，逐字相同）：`destPath`（必填 string）、`assetIds`（string 数组，优先于
executionId）、`executionId`、`zip`（bool）、`zipPath`（string，含空串逐字语义）、
`verify`（bool）。

成功信封字段（逐字相同）：`status`（EXPORT_OK / EXPORT_PARTIAL / EXPORT_TOO_LARGE /
EXPORT_SPLIT_FORMAT_CONFLICT 零信封回落形状同 master）、`manifestPath`
（`<dest>/manifest.json`）、`copied`、`missing`、`failed`、`totalBytes`、`destination`；
可选 `zipPath` 或 `zipFailed`+`zipError`；可选 `verified`+`verifyError`。

失败信封（9 类，文本/code/category/retryable 逐字相同）：`WORKSPACE_UNAVAILABLE`
（runtime）、`INVALID_PARAMETER`（缺 destPath / 无界导出拒绝，validation）、
`NOT_FOUND`（未知 assetIds / execution 无输出，validation）、`EXPORT_DEST_INVALID`
（refusing closed / 受管树重叠，validation；已存在目的地，io）、`EXPORT_IO_ERROR`
（io）。

**快照（`AssetExportStage`）携带的全部信息**（主线程 → worker 仅此值拷贝）：
`records`（OutputRecord 值数组，含 archive overlay 投影）、`archiveLedger`+
`haveArchiveLedger`、`destPath`/`destPathQt`、`wantZip`、`zipPath`、`verify`、
`stagingDestPath`、`stagingZipPath`。回程（`AssetExportOutcome`）：`kernelOk`、
`stagedManifest`、`stagedZip`、`cancelled`、`result`（信封 JSON）。

**已披露的错误文本角落（DECISIONS D16，三处——只影响罕见失败分支的 message 子串，
code 与字段集合不变）**：(a) 打包后 zip 失败的 `zipError` 引暂存 zip 路径；
(b) `verifyError` 可能内嵌暂存树内路径；(c) commit 段 zip 发布失败的 `zipError`
为 "cannot publish zip <最终> (fresh archive kept at <暂存>)"（inline 同形引用 .tmp）。

**拆分路径新增、master 无对应的类型化标记**：`EXPORT_CANCELLED`（"export cancelled",
io, retryable）——仅 commit 段防御分支可达（host 对 cancelled 结果不调 commit），
属取消能力自带；inline 路径永不取消，行为不变。

## 随本 track 的台账/门禁维护（均有据）

- 翻译目录：lupdate 重生成带入 22 个新来源条目，其中 14 条是其它特性在 master 目录
  中缺失的串（processing 阈值校验、OTB 状态行、会话自动保存恢复、ROI 统计、OBIA
  伴随文件）——全部填译，新鲜度门禁 PASS（unfinished=0, new messages=0）。
- 两个源契约 pin 因本重构过时，按各测试自身协议更新：GDAL-open freeze 的
  `classification_studio_widget.cpp` 计数 1→0（最后一条 GUI 线程 `provider->block`
  随 `readLayerPlanes` 删除消失，按 "fully cleaned → remove the entry" 协议删行）；
  w4_23 魔棒机制 needle 重指 Qt-free 核心（行为逐像元 pin 在 `test_magic_wand_core`）。
- phase-8 TU 计数 pin：maptools 32→33、总计 246→247（新增 `rs_magic_wand_tool.cpp`），
  带 changelog 注释。
- 文档：`docs/USER_GUIDE.md` §3.3.3/§8.5、`docs/USER_GUIDE.en.md`、
  `docs/ui-architecture.md` §12.2（`classification.magic_wand`）、
  `docs/development/master-residuals.md` 两行 UI3-03-F04 → fixed；
  zh_CN 翻译（10 条 track 串 + 14 条外来串）。
- 三只读子代理交叉复核（Phase 0 基线审计 / 对抗性线程·生命周期·一致性·令牌审查 /
  规范与门禁复测）→ `REVIEW_LOG.md`：P0/P1 全部修复（4×P1、2×P2、2×P3，
  commit b22d491d75），无 open 项。
