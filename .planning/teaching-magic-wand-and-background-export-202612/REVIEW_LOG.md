# REVIEW_LOG — teaching-magic-wand-and-background-export-202612

三只读子代理（Explore，均只读、无二级子代理、无文件写入）于实现完成后对
`origin/master...HEAD` 独立复核。发现行格式 `| 级别 | 描述 | 状态 |`
（fixed / justified；本台账最终 `| P0 |` 与 open `| P1 |` 计数为 0）。
复核修复 commit：`b22d491d75`（fix(review): close the adversarial cross-check findings）。

## Review #1 — Phase 0 基线交叉审计（BASELINE.md vs origin/master blobs）

结论：五项基线断言全部 **VERIFIED**（对照 `git show origin/master:<path>` 逐行核验）：

1. `runMagicWandAt` 位于 `classification_studio_widget.cpp:877`（声明 h:253），全树仅
   测试调用（`tests/test_classification_studio_widget.cpp:109,125,133`），无生产调用方；
   `roiExtracted`/`roiPathExtracted` 同样无生产接收方。✔
2. 洪泛常量逐项吻合：预算 50000（默认参数）、`tol²` 均值逐波段光谱距离 vs SEED、
   邻域数组 `{1,-1,0,0,1,1,-1,-1}`/`{0,0,1,-1,1,-1,1,-1}`、NoData 永不种子/生长
   （cpp:247, 280 + `valid[]` 构造）、BFS 入队标记/出队置掩码。BASELINE 引用行号全部精确。✔
3. master `AssetExportTool::execute()`（governance_tools.cpp:1015-1192）全程内联，
   无 QtConcurrent/QFuture/QThread/std::thread/std::async；host 侧 heavy 集合仅含
   raster/vector_inspect，`asset:export` 走内联尾路径（agent_tool_host.cpp:971）。✔
4. 线契约逐字枚举完成（参数 `destPath`/`assetIds`/`executionId`/`zip`/`zipPath`/`verify`；
   成功字段 `status manifestPath copied missing failed totalBytes destination` + 可选
   `zipPath | zipFailed+zipError | verified+verifyError`；九类失败信封含精确文本）→
   作为 PR_BODY 一致性清单的快照来源。✔
5. BASELINE §5.2 线名表与 master 字符串逐字一致；`EXPORT_DEST_INVALID` 的双重语义
   （validation 预检 / io 内核状态串）两侧记录一致。✔

未复核项（BASELINE 自身标注为占位/网络项）：§2 gh 状态、§1 逐 commit 主题、
§3.4/§4 部分行号引用、§5.4/§6 tests/CMakeLists 行号——均非本 track 行为断言。

## Review #2 — 对抗审查（线程亲和 / 生命周期 / 字段一致性 / 设计令牌）

### 后台阶段逐调用线程亲和确认（gate 5 交付项）

`runAssetExportStage`（QtConcurrent worker）可达闭包内全部被调方逐项核验，均
Qt-free/可重入/线程安全，**无一处触及主线程对象**（无 QWidget、无 QgsProject、
无 DataManager/WorkspaceService 解引用、无 widget 信号、无图层/provider 句柄）：

| 被调方 | 位置 | 判定 |
|---|---|---|
| `ExportOptions` 值构造 | output_export.h:104-156 | 安全（纯值） |
| `exportOutputsToDirectory` 内核 | output_export.cpp:1663/core:1032 | 安全（Qt-free） |
| ├ `uniqueSuffix` 静态原子计数 | output_export.cpp:163 | 安全 |
| ├ `sha256HexFile` | platform/digest.h:15 | 安全（std-only 叶子） |
| ├ `findArchiveEntry`/`verifyColdCopy` | output_retention.cpp:1392/1402 | 安全（文件级 Qt-free） |
| ├ `writeSplitArtifact`/`convertStagedCopy` | — | 不可达（splitSizeBytes=0/format=Native） |
| `exportStatusToString` | output_export.cpp:230 | 安全（纯函数） |
| `std::filesystem::remove_all` + `portable::pathFromUtf8` | platform/portable.h:108 | 安全（header-only） |
| `QFile::remove` | governance_tools.cpp:1416 | 安全（可重入） |
| `zipExportedDirectory`（QDir/QFileInfo/applicationPid/QDateTime） | governance_tools.cpp:1614 | 安全（可重入/线程安全静态） |
| ├ `QgsZipUtils::zip`（libzip + QgsMessageLog） | src/core/qgsziputils.cpp:233 | 安全（无 widget/QgsProject） |
| ├ `atomic_fs::renameReplaceQuiet` | rename(2)/MoveFileExW | 安全 |
| `verifyExportedTree` | output_export.cpp:712 | 安全（Qt-free） |
| `SpatialToolResult::ok/failure` + Json 值 | spatial_tool.h | 安全 |

账本指针指向 worker 自己的按值 `stage` 副本（生命周期正确）；`shouldStop` 仅读
`std::atomic_bool`。

### 发现与处置

| 级别 | 描述 | 状态 |
|---|---|---|
| P1 | 空 `destPath: ""` 丢失内核前置拒绝 → 复核发现该场景在 master 同样不可达（`pathsOverlap` 对空 canonical 恒返回 Unknown → overlap 门先行 "refusing closed"，内核的 "destination is empty" 分支在 asset:export 路径为死代码）；拆分路径按 master 语义补入同位防御分支（loop 之后、信封与内核一致），测试锚定实际可达信封（refusing closed/validation） | fixed（按复核修正后的口径） |
| P1 | `zipPath: ""` 语义漂移（新增 `!empty()` 守卫把空串回退成 `<dest>.zip` 并返回成功信封）→ 去掉守卫，恢复 master 逐字语义（空串原样作 zip 目标，失败进 zipFailed 信封） | fixed |
| P1 | cancel 落在 run 收尾 poll 之后（zip/verify 期间）时 host 丢弃结果但遗留暂存树/zip → 双修复：run 末尾补 poll 并自清理（主修复）+ host 丢弃分支（terminal/cancelling、worker 异常）调 `abandonAssetExportStaging` 兜底；新增 `abandonAssetExportStaging(stage)` 收敛全部清理点（worker cancel、commit 两处 fail-closed 也改用它，连带修掉 commit 失败分支不删 staged zip 的 P2） | fixed |
| P1 | 魔棒工具 `mBusy` 在 submitJob 同步终结追赶（#453）后被无条件置 true，工具自此假死 → 改为 `mBusy = mJob->isRunning()`（镜像句柄实时状态） | fixed |
| P2 | 拒绝优先序翻转（dest-exists 被提升到 selection/overlap 之前）→ 空串+已存在两条 dest 检查移至 selection/overlap 之后，恢复 master 拒绝顺序（D7 已补记） | fixed |
| P2 | commit 两处 fail-closed 分支只删暂存树不删暂存 zip → 两分支统一改调 `abandonAssetExportStaging`（树+zip 一并清理） | fixed |
| P3 | commit 段残留无效 `fs::weakly_canonical(dest, canonEc)`（结果被丢弃）→ 删除死调用 | fixed |
| P3 | D16 未列第三处同类文案角落（commit zip 发布失败 `zipError` 引暂存 zip 路径）→ D16 补记第三角落，PR_BODY 据实列出 | fixed |

RU-2 补充核验（无发现项）：成功回调对 studio 与图层双 QPointer 守卫；
GuiJobHandle 以工具为父，析构取消并清空全部回调（`[this]` lambda 不可能触达死对象）；
deactivate()/析构取消在途生长；submit 失败路径 mBusy 保持 false。
RU-5：`design_tokens.h`/`styles*.qss` 零改动，全 diff 无新增颜色/字体/尺寸；
工具仅 `Qt::CrossCursor`（Qt 内建），无自定义样式。

### RU-3 一致性确认（origin/master ↔ 拆分实现，逐项相同）

参数 6 项、成功字段集合、九类失败信封（文本/code/category/retryable）全部逐字相同；
D7 dest-exists 信封与内核逐字相同；commit 竞态信封
（"destination appeared concurrently: "/"publish failed: "）与内核 fail-closed 文本逐字相同；
TooLarge/SplitFormatConflict 零信封回落形状相同。拆分路径新增唯一 master 无对应的
类型化标记：`EXPORT_CANCELLED`（"export cancelled", io, retryable）——仅 commit 段防御
分支可达（host 对 cancelled 结果不调 commit），属取消能力自带的信封，PR_BODY 列明。

## Review #3 — 规范与完成门禁复测

| 门 | 实测 | 判定 |
|---|---|---|
| G1 三新家族 `ctest -N` | 10 / 5 / 6（逐名列出） | PASS |
| G2 `classification.magic_wand` 两处命中 | command_registry.cpp:1、ui-architecture.md:1 | PASS |
| G3 文档命中 | 魔棒 zh×6、magic wand en×3、UI3-03-F04 两行均 fixed | PASS |
| G4 planning 目录禁词 grep | 3（全部位于 GOAL.md 自身的规则引文行 46/50/120） | justified：完成门禁 12 实为「不可判定词」grep（尽量/适当/必要时/合理/充分/酌情 → 0，已实测 0）；禁工具硬规则的约束对象是 EVIDENCE.md（0 命中）与 `.github`（diff 为空），均满足。GOAL.md 引述禁令原文不构成违规 |
| G5 `git diff --name-only origin/master -- .github` | 空 | PASS |
| G6 EVIDENCE 中 `run_fast_suite` | 0 | PASS |
| G7 TEST_PREFIX 体例 + 无杂散构建目录 | 三目标均 `<target>::` 前缀（tests/CMakeLists.txt:16299/16331/16349）；根目录仅 `.build` | PASS |
| G8 只读范围 | 34 文件 diff 无一触及 src/processing|src/core|src/gui|vendor|cmake|local-gate.sh|design_tokens.h|styles*.qss|.github | PASS |
| G9 EVIDENCE 运行记录缺口 | phase_gates/module_registry 仅有 -N 计数无 "100% passed" 运行行；test_theme_selector_parity 完全缺席 | fixed：终验小节补齐（见 EVIDENCE「最终 rebase 之后」） |

工作区卫生：根目录仅 `.build`；无 build*/cmake-build* 目录；phase-8 TU pin 修正
（32→33/246→247）经核实为新增 TU 的必要改动且带 changelog 注释。

## 修复验证

review-fix commit 后重跑：`test_asset_export_background`（7 用例含新增空 destPath
SECTION）、`test_magic_wand_map_tool`、构建 exit 0、最终 local-gate --fast exit 0——
数字见 EVIDENCE.md「最终 rebase 之后」小节。
