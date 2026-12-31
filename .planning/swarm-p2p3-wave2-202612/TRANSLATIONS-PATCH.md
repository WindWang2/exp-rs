# TRANSLATIONS-PATCH — wave-2 新增 tr() 消息的 lupdate 补丁（未应用）

`resources/translations/sicnu_zh_CN.ts` 不在本 track 的 Write scope（GOAL 第 7 行只列 `src/** tests/** scripts/** examples/plugins/** docs/** data/**` 与两处文档），
因此本 track **不改** 受跟踪的 .ts。本文件给出可直接应用的等价补丁，供 i18n 所有者（GOAL 门禁 7 括注中的 02 track）合入。

## 事实

- `bash scripts/local-gate.sh --fast`：`translations` 步 FAIL，`FRESHNESS GATE: FAIL (14 problem(s))`；其余 6 步 PASS；exit=1。
- `bash scripts/local-gate.sh --fast --skip translations`：exit=0。
- 14 条全部是本 track 新增的 `tr()` 字面量：对 `origin/master`（08653f39d8）逐条 `git grep -l -F "<前缀>" origin/master -- src` → 0 命中（非 GOAL 括注所述的"主干既有 4 条"）。
- 以项目同一 lupdate 调用（`-no-obsolete -locations none <13 个目录>`）合并进 tracked .ts 的**临时副本**：`Found 24768 source text(s) (14 new and 24754 already existing)`；与 tracked .ts 的差异恰为 14 个新增 `<message>`、0 删除（`git status -- resources` 为空）。

## 14 条消息与建议的 zh_CN 译文

| # | context | source | 建议 zh_CN | 源位置 |
|---|---|---|---|---|
| 1 | `QObject` | `Skipping argument that resolved to an empty value` | 跳过解析为空值的参数 | `src/processing/providers/generic_cli/generic_cli_algorithm.cpp:275:                feedback->pushWarning(QObje` |
| 2 | `QObject` | `MIN must be a finite value strictly less than MAX (got MIN=%1, MAX=%2)` | MIN 必须是严格小于 MAX 的有限值（当前 MIN=%1，MAX=%2） | `src/processing/providers/otb_tools/algorithms/otb_gray_level_cooccurrence_matrix.cpp:65:            QObject::t` |
| 3 | `QObject` | `Cannot write output file: %1 (%2)` | 无法写入输出文件：%1（%2） | `src/processing/providers/qgis_algorithms/algorithms/native/native_raster_statistics.h:110:                thro` |
| 4 | `QObject` | `OTB Segmentation timed out after %1 s and was terminated.` | OTB 分割超时（%1 秒），已被终止。 | `src/analysis/segmentation/rs_otb_segmenter.cpp:224:            result.errorMessage = QObject::tr( "OTB Segment` |
| 5 | `QObject` | `OTB segmentation succeeded but the void relabel pass failed (input unreadable or grid mismatch): %1` | OTB 分割成功，但空值重标注步骤失败（输入不可读或网格不匹配）：%1 | `src/analysis/segmentation/rs_otb_segmenter.cpp:296:        result.errorMessage = QObject::tr( "OTB segmentatio` |
| 6 | `QObject` | `SCALE must be a finite value greater than zero (got &apos;%1&apos;)` | SCALE 必须是大于零的有限值（当前为“%1”） | `src/processing/providers/gdal_tools/algorithms/gdal_dem.cpp:57:            QObject::tr("SCALE must be a finite` |
| 7 | `QObject` | `ZFACTOR must be a finite value greater than zero (got &apos;%1&apos;)` | ZFACTOR 必须是大于零的有限值（当前为“%1”） | `src/processing/providers/gdal_tools/algorithms/gdal_dem.cpp:65:            QObject::tr("ZFACTOR must be a fini` |
| 8 | `QObject` | `MAX_DISTANCE must be a finite value of zero or greater (got &apos;%1&apos;)` | MAX_DISTANCE 必须是大于或等于零的有限值（当前为“%1”） | `src/processing/providers/gdal_tools/algorithms/gdal_proximity.cpp:48:                QObject::tr("MAX_DISTANCE` |
| 9 | `QObject` | `THRESHOLD must be an integer of zero or greater (got &apos;%1&apos;)` | THRESHOLD 必须是大于或等于零的整数（当前为“%1”） | `src/processing/providers/gdal_tools/algorithms/gdal_sieve.cpp:37:            QObject::tr("THRESHOLD must be an` |
| 10 | `QgisDesktopWindow` | `The autosave copy was written WITHOUT the SICNU data catalog — recovery from it would lose datasets and labels:⏎%1` | 自动保存副本已写入，但未包含 SICNU 数据目录——从中恢复将丢失数据集和标注：⏎%1 | `src/app/main_window.cpp:599:    notifyAutosaveIssue( tr( "The autosave copy was written WITHOUT the SICNU data` |
| 11 | `QgisDesktopWindow` | `Failed to clear the autosave copy for %1 — it will be offered again at the next start` | 无法清除 %1 的自动保存副本——下次启动时将再次提示恢复 | `src/app/main_window.cpp:616:      notifyAutosaveIssue( tr( "Failed to clear the autosave copy for %1 — it will` |
| 12 | `RoiStatisticsWidget` | `ROI cannot be mapped into raster pixels.` | ROI 无法映射到栅格像素。 | `src/app/widgets/roi_statistics_widget.cpp:330:            QMetaObject::invokeMethod(qApp, [self, reqId, error ` |
| 13 | `RsObiaMainWindow` | `Uncertainty sidecar ignored (%1)` | 不确定性伴随文件已忽略（%1） | `src/app/obia/rs_obia_main_window.cpp:1187:                        tr( "Uncertainty sidecar ignored (%1)" ).arg` |
| 14 | `sicnu::app::session::RecoveryDialog` | `Cannot discard the autosave copy:⏎%1⏎It will be offered again at the next start.` | 无法丢弃自动保存副本：⏎%1⏎下次启动时将再次提示恢复。 | `src/app/session/recovery_dialog.cpp:251:      tr( "Cannot discard the autosave copy:\n%1\nIt will be offered a` |

## 应用方式

任选其一：

1. 运行项目自带目标刷新 .ts（生成 `type="unfinished"` 条目），再填入上表译文：
   `cmake --build --preset linux-dev --target sicnu_i18n_update`
2. 直接应用下面的 unified diff（译文已填好；`patch -p1` 时去掉首行路径差异：目标文件为 `resources/translations/sicnu_zh_CN.ts`）。

应用后复验：`python scripts/check_translation_freshness.py --repo-root .` → 期望退出码 0。

## Unified diff（对 tracked .ts；行号基于 08653f39d8）

```diff
--- resources/translations/sicnu_zh_CN.ts	2026-12-28 23:50:46.404036281 +0800
+++ resources/translations/sicnu_zh_CN.ts
@@ -9901,6 +9901,10 @@
         <translation>跳过含有未解析占位符的参数: %1</translation>
     </message>
     <message>
+        <source>Skipping argument that resolved to an empty value</source>
+        <translation>跳过解析为空值的参数</translation>
+    </message>
+    <message>
         <source>No command specified in tool configuration</source>
         <translation>工具配置中未指定命令</translation>
     </message>
@@ -23118,6 +23122,10 @@
         <translation>输出栅格 (GLCM)</translation>
     </message>
     <message>
+        <source>MIN must be a finite value strictly less than MAX (got MIN=%1, MAX=%2)</source>
+        <translation>MIN 必须是严格小于 MAX 的有限值（当前 MIN=%1，MAX=%2）</translation>
+    </message>
+    <message>
         <source>glcm</source>
         <translation>glcm</translation>
     </message>
@@ -23750,6 +23758,10 @@
         <translation>无法写入输出文件：%1</translation>
     </message>
     <message>
+        <source>Cannot write output file: %1 (%2)</source>
+        <translation>无法写入输出文件：%1（%2）</translation>
+    </message>
+    <message>
         <source>Reproject Layer</source>
         <translation>重投影图层</translation>
     </message>
@@ -25082,6 +25094,10 @@
         <translation>OTB 分割已取消</translation>
     </message>
     <message>
+        <source>OTB Segmentation timed out after %1 s and was terminated.</source>
+        <translation>OTB 分割超时（%1 秒），已被终止。</translation>
+    </message>
+    <message>
         <source>OTB Segmentation crashed (killed by signal): %1</source>
         <translation>OTB 分段崩溃（被信号终止）：%1</translation>
     </message>
@@ -25102,6 +25118,10 @@
         <translation>OTB 标签尺寸不匹配：%1x%2，源为 %3x%4</translation>
     </message>
     <message>
+        <source>OTB segmentation succeeded but the void relabel pass failed (input unreadable or grid mismatch): %1</source>
+        <translation>OTB 分割成功，但空值重标注步骤失败（输入不可读或网格不匹配）：%1</translation>
+    </message>
+    <message>
         <source>%1 → %2</source>
         <translation>%1 → %2</translation>
     </message>
@@ -25407,6 +25427,22 @@
         <source>%1 was modified within the last 10 minutes — it may belong to a running export and was left untouched.</source>
         <translation>%1 在最近 10 分钟内有过改动——它可能属于正在进行的导出，保持原样未动。</translation>
     </message>
+    <message>
+        <source>SCALE must be a finite value greater than zero (got &apos;%1&apos;)</source>
+        <translation>SCALE 必须是大于零的有限值（当前为“%1”）</translation>
+    </message>
+    <message>
+        <source>ZFACTOR must be a finite value greater than zero (got &apos;%1&apos;)</source>
+        <translation>ZFACTOR 必须是大于零的有限值（当前为“%1”）</translation>
+    </message>
+    <message>
+        <source>MAX_DISTANCE must be a finite value of zero or greater (got &apos;%1&apos;)</source>
+        <translation>MAX_DISTANCE 必须是大于或等于零的有限值（当前为“%1”）</translation>
+    </message>
+    <message>
+        <source>THRESHOLD must be an integer of zero or greater (got &apos;%1&apos;)</source>
+        <translation>THRESHOLD 必须是大于或等于零的整数（当前为“%1”）</translation>
+    </message>
 </context>
 <context>
     <name>QRasterAttributeTableDialogBase</name>
@@ -25654,10 +25690,19 @@
         <translation>自动保存标记写入失败：%1</translation>
     </message>
     <message>
+        <source>The autosave copy was written WITHOUT the SICNU data catalog — recovery from it would lose datasets and labels:
+%1</source>
+        <translation>自动保存副本已写入，但未包含 SICNU 数据目录——从中恢复将丢失数据集和标注：
%1</translation>
+    </message>
+    <message>
         <source>Autosave took %1 ms (over the 2 s budget)</source>
         <translation>自动保存耗时 %1 ms（超过 2 s 预算）</translation>
     </message>
     <message>
+        <source>Failed to clear the autosave copy for %1 — it will be offered again at the next start</source>
+        <translation>无法清除 %1 的自动保存副本——下次启动时将再次提示恢复</translation>
+    </message>
+    <message>
         <source>Autosave</source>
         <translation>自动保存</translation>
     </message>
@@ -91696,6 +91741,10 @@
 %2</translation>
     </message>
     <message>
+        <source>ROI cannot be mapped into raster pixels.</source>
+        <translation>ROI 无法映射到栅格像素。</translation>
+    </message>
+    <message>
         <source>ROI statistics computed for %1 bands, %2 pixels</source>
         <translation>已计算 ROI 统计：%1 个波段，%2 个像素</translation>
     </message>
@@ -94201,6 +94250,10 @@
         <translation>分类未生成输出栅格。</translation>
     </message>
     <message>
+        <source>Uncertainty sidecar ignored (%1)</source>
+        <translation>不确定性伴随文件已忽略（%1）</translation>
+    </message>
+    <message>
         <source>No uncertainty sidecar (unsupervised method)</source>
         <translation>无不确定性伴随文件（非监督方法）</translation>
     </message>
@@ -104511,6 +104564,12 @@
         <translation>已恢复自动保存副本：%1</translation>
     </message>
     <message>
+        <source>Cannot discard the autosave copy:
+%1
+It will be offered again at the next start.</source>
+        <translation>无法丢弃自动保存副本：
%1
下次启动时将再次提示恢复。</translation>
+    </message>
+    <message>
         <source>Autosave copy discarded: %1</source>
         <translation>已丢弃自动保存副本：%1</translation>
     </message>
```
