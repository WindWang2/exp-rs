# feat(gui): 栅格属性对话框的直方图页复活 —— 以 QPainter 实现替换被禁用的 Qwt 版页面

> **未使用 CI，验收全部来自本地命令**：本 track 全程未读取任何远端 workflow 运行、检查结果或队列状态；每一条能力声明都对应 `.planning/raster-histogram-page-revival-202701/EVIDENCE.md` 中的本地命令与退出码。
>
> Issue ref: VD-07-F03（#2858 清单核对按已知限制关闭，本 track 落地）。
>
> **P0 (out of scope)**: `include_root_policy` 静态门在 origin/master（`5dcd616996`）上已是红的——3 处跨模块私有包含（`src/agent/mcp_http_tls.cpp`→`mcp_http_limits.h`；`src/app/map_tools/rs_magic_wand_tool.cpp`、`src/app/workbench/classification_studio_widget.cpp`→`rs_magic_wand.h`）逐字符存在于 master（`git show origin/master:<file> | grep -c <header>` 各 = 1）。三个文件全部在本 track 只读范围内（属同批 01/02/03/04 track），本 track 未新增任何命中点（`git diff origin/master --name-only` 过滤为空），修复交给属主 track。
>
> **P2 (out of scope)**: GDAL 提供方 `QgsRasterHistogram::nonNullCount` 为 `int`、直方图缓存无上限——>2³¹ 有效像元的超大数据源与缓存增长是既有上游限制（qgsrasterhistogram.h:67,75；本 track 的桶数 ≤ 256 与分块读取不放大该问题）。
>
> **P2 (out of scope, 门禁现状)**: `local-gate.sh --fast` 的 translations 新鲜度步骤在 master 上已红——tracked .ts 缺 21 条已合入代码的字符串（QgisDesktopWindow 自动保存/安全模式等，属 autosave/session track）。A/B 证据：用 origin/master 自己的 .ts 跑同一检查器得到**完全相同的 21 条**问题；本 track 的 .ts 差异只有"本部件 11 条已翻译新增 + lupdate 既定流程的 -no-obsolete 清理"。其它 track 的字符串不在本 track 写范围内（"仅新增字符串…填译"），不代填；属主 track 再生成后即闭合。`local-gate` 全量运行 exit 1（仅此一步），`--skip translations` 运行 exit 0（其余 configure/build/ctest/node/words/github 全 PASS）——两者输出均在 EVIDENCE.md。

## 摘要

栅格图层属性对话框的"直方图"页原先被整页禁用（`mHistogramWidget = nullptr` + hide + disable）：唯一实现建在 Qwt 绘图部件上，而本仓库 Qwt 是纯头文件桩（`src/stubs/qwt`，`plotLayout()` 返回 nullptr），真实 `.cpp` 被 `antigravity_remove_checked` 移出编译，桩 TU 提供空实现——创建即"损坏对象"。

本 track 以纯 QPainter 新部件 **`RsRasterHistogramWidget`**（`src/gui/raster/rsrasterhistogramwidget.{h,cpp}`）复活该页：

- 数值来源 = 提供方接口：`bandStatistics`（Min/Max/Mean/StdDev）+ `histogram`（等宽分桶，NoData 像元由接口天然排除），统计表给出最小值、最大值、均值、标准差、像元数；
- 桶数默认 64，可切 16/32/64/128/256；
- 计算走 `QtConcurrent` 工作线程（对话框此前无后台统计路径），`QgsRasterBlockFeedback` 分块取消；图层删除（`willBeDeleted` 先于 provider 释放）与对话框销毁都会先取消并 join 工作线程——后台计算期间移除图层/销毁对话框不崩溃、不回写；
- 绘制只用 palette 角色（无新增设计令牌，明暗主题都跟随 QSS）；
- 两份定义并存被消除：真实 Qwt 版 `.cpp/.h` 从源清单移除并删除，桩 TU 中该类定义删除，`qgis_gui` 链接产物无任何依赖 Qwt 的符号；
- `QgsRasterHistogramWidget` 无任何剩余调用方，不保留兼容壳（成员去向表见下）；
- `qgsrasterhistogramwidgetbase.ui`（`src/ui`，本 track 写范围外、glob 编译）保留，生成头不再被任何 TU 包含。

## `QgsRasterHistogramWidget` 对外成员去向

| 原成员 | 去向 |
| --- | --- |
| 构造函数 | 转接 → `RsRasterHistogramWidget`（新实现，属性对话框使用） |
| `setRendererWidget(name, widget)` | 转接 → 同签名保留（仅存渲染器上下文；不做 min/max 回写） |
| `setActive(bool)` | 转接 → 同签名（页面进出驱动 compute/cancel） |
| `refreshHistogram()` | 因无调用方删除（新 `refresh()` 覆盖语义，异步返回 via `statisticsUpdated`） |
| `computeHistogram(bool)` | 因无调用方删除 |
| `histoAction(QString, bool)` | 因无调用方删除（交互式拉伸属应用层 `histogram_stretch_widget`，范围外） |

（计数勘误：`qgsrasterhistogramwidget.h` 原声明 11 个 private slots + 2 个 public slots + 7 个 public 成员 + 构造函数 = 21 个对外成员，上表逐项对应。）
| `setSelectedBand(int)` | 因无调用方删除（新 `setBand(int)`，对话框未用） |
| `histoSaveAsImage(...)` | 因无调用方删除 |
| `apply()` | 因无调用方删除（栅格属性对话框从不调用该页 apply） |
| 其余 11 个 private slots（mSaveAsImageButton_clicked 等） | 因无调用方删除 |

## 既有测试的修订（随行为变化）

- `tests/test_vendored_swarm_w6b_05.cpp` "[F-VD-gui-04-03]"：原 pin 断言已删除的 `mHistogramWidget = nullptr; + hide() + setEnabled(false)` 死页机制；改写为 pin 新契约（Size 守卫先于构造、构造进 `mHistogramStackedWidget`、`sync()` 先删 widget 后删 page）。pin ID 保留以便台账追溯。
- `tests/test_mixed_swarm_w5_26.cpp` "raster file comments match filenames"：文件名 pin 从被删除的 `qgsrasterhistogramwidget.h` 转到接任的 `rsrasterhistogramwidget.h`（同为"文件头注释与文件名一致"巡检）。

## 测试目标（本 track 新增）

`tests/test_raster_histogram_page.cpp`（`TEST_PREFIX "test_raster_histogram_page::"`，12 用例）：
计数和=有效像元数（双波段、含 NoData）、NoData 不计入（NoData 值落在值域内）、统计=提供方=独立 oracle、桶数切换（16/32/128/256）、浮点波段分桶、整型双值波段首末桶、常量波段、属性对话框页面可见可用、图层移除安全、对话框销毁安全、0ms 定时器持续触发、明暗 palette 绘制。

## 门禁与证据

见 `.planning/raster-histogram-page-revival-202701/EVIDENCE.md`（本地 configure/build/ctest/nm 输出与退出码）与 REVIEW_LOG.md（三份独立审查，P0/P1=0）。

## P0 (out of scope)

（无）
