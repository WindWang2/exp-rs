# exp-rs 2026-12-23 全项目深审 — Vendored QGIS 本地部分 P2/P3 清单

共 26 条（P2 25 / P3 1）。完整描述见各分片/横切报告。

| 编号 | 级别 | 位置 | 问题摘要 |
|---|---|---|---|
| VD-01-F01 | P2 | src/core/pal/feature.cpp:2593 | [P2][空输入] src/core/pal/feature.cpp:2593 通过公开 PAL API 创建带空 GEOS_POINT、非空 label size 的 QgsLabelFeature，注册到开启 DrawLabels 的 pal::Layer，随后调用 Pal::extract()。Util::unmulti() 会保留空点，GEOSisValid_r() 对空点返回 valid； |
| VD-01-F02 | P2 | src/core/pal/geomfunction.cpp:294 | [P2][边界] src/core/pal/geomfunction.cpp:294 同类:4 直接调用公开函数 GeomFunction::reorderPolygon()，传入 x={0,1,2,3}、y={0,0,0,0}。新增守卫允许该输入；convexHullId() 发现所有点共线，最终 convexHull.resize(top + 1) 只保留 2 个点，随后第 294 行直访 convexHull[2] |
| VD-02-F01 | P2 | src/core/plugin_host.cpp:251 | [P2][生命周期 / 资源泄漏] src/core/plugin_host.cpp:251 PluginHost::loadPlugins() 先加载 allowlisted native 插件，再扫描 Python 插件目录；若 Python metadata.txt 的 name 与已加载 native 插件同名，loadPythonPlugin() 覆盖唯一属主条目。随后 plugin(name) 返回 Python 实例， |
| VD-02-F02 | P2 | src/core/proj/qgscoordinatereferencesystem.cpp:3272 | [P2][构建] src/core/proj/qgscoordinatereferencesystem.cpp:3272 使用 PROJ < 9.2 的头文件编译本文件；该版本没有 PJ_TYPE_DERIVED_PROJECTED_CRS 枚举 |
| VD-02-F03 | P2 | src/core/proj/qgscoordinatereferencesystem.cpp:2990-2992 | CRS 数据库同步把 PROJ code 查询失败当作合法空列表，可删除整个 authority 的 tbl_srs 记录并提交；位置 src/core/proj/qgscoordinatereferencesystem.cpp:2753-2757,2990-2994 |
| VD-04-F01 | P2 | src/core/qobjectuniqueptr.h:103-106 | QObjectUniquePtr::reset() 缺少自赋值保护，裸指针自赋值会把已删除对象的悬垂指针写回 QPointer，造成 double delete；位置 src/core/qobjectuniqueptr.h:103-106,167-170 |
| VD-04-F02 | P2 | src/core/qgis.h:6898-6908 | qgsDoubleToString 未校验负 precision 的计算域，INT_MIN 可触发有符号溢出，极负精度会把有限输入格式化为 "nan"；位置 src/core/qgis.h:6898-6908 |
| VD-04-F03 | P2 | src/core/qgsziputils.cpp:480-508 | [P2][资源泄漏][同类:15] src/core/qgsziputils.cpp:480-508 打开一个合法但高压缩比的 .slpk，其中 metadata.json 或 3dSceneLayer.json.gz 条目声明 1.5 GiB 未压缩大小。QgsEsriI3SDataProvider 调用 extractFileFromZip()，尺寸小于 INT_MAX 因此通过检查，随后在读取/解析前分配约 1.5 GiB |
| VD-05-F03 | P2 | src/gui/antigravity_codeeditor_stubs.cpp:704-705 | HTML frame 的 URL/表达式/样式表编辑先由 setter 刷新，stub 又以禁用缓存的默认参数刷新一次，造成重复网络抓取与嵌套事件循环；位置 src/gui/antigravity_codeeditor_stubs.cpp:704-705,715-720,744-749 |
| VD-05-F04 | P2 | src/gui/antigravity_codeeditor_stubs.cpp:751-763 | HTML 来源模式切换未同步编辑控件 enabled 状态，URL 模式下 HTML 源码仍可编辑但不生效，Manual 模式下 URL 仍可误改；位置 src/gui/antigravity_codeeditor_stubs.cpp:751-763,786-817 |
| VD-06-F01 | P2 | src/gui/processing/qgsprocessingoutputdestinationwidget.cpp:717-755 | [P2][契约][同类:5] src/gui/processing/qgsprocessingoutputdestinationwidget.cpp:717-755 打开含 QgsProcessingParameterVectorTileDestination 的算法，从 QGIS Browser 或图层树拖入一个 vector tile 图层。 |
| VD-07-F01 | P2 | src/gui/vector/qgsvectorlayerproperties.cpp:1065-1075 | [P2][边界] src/gui/vector/qgsvectorlayerproperties.cpp:1065-1075 图层至少有两个命名样式；选择 Save Multiple Styles…，勾选多个 QML/SLD 样式，输出基名为 C:\out\layer.qml；若 C:\out\layer_<第一个样式>.qml 已存在，styleIndex == 0 跳过碰撞检查，直接保存 |
| VD-07-F02 | P2 | src/gui/vector/qgsvectorlayerproperties.cpp:1733-1744 | [P2][ocr:Performance] src/gui/vector/qgsvectorlayerproperties.cpp:1733-1744 打开一个包含 N 个要素、F 个数值型 Join/Expression 字段的矢量图层属性，切换到 Statistics 页 |
| VD-08-F01 | P2 | src/core/layout/qgslayoutitemelevationprofile.cpp:1062 | 旧 elevation-profile job 完成会错误清除新 job 的后台忙状态；当前布局导出实际同步重绘，故原报的导出缺图后果不能成立，按内部状态契约问题降为 P2。位置：src/core/layout/qgslayoutitemelevationprofile.cpp:1062、src/core/layout/qgslayout.cpp:1240 |
| VD-08-F02 | P2 | src/core/pointcloud/expression/qgspointcloudexpressionnodeimpl.cpp:114 | [P2][契约] src/core/pointcloud/expression/qgspointcloudexpressionnodeimpl.cpp:114 构造含二元比较/逻辑操作数的 unary point-cloud expression，例如 NOT (Classification = 2)；调用 unary 节点的 dump()，再把结果交给 QgsExpression 重新解析 |
| VD-08-F03 | P2 | src/core/plot/qgspiechartplot.cpp:146 | [P2][边界] src/core/plot/qgspiechartplot.cpp:146,170,206 自定义 QgsXyPlotSeries 提供 NaN、Infinity 或超出 int 表示范围的 category x 值，进入饼图渲染/统计路径 |
| VD-09-F01 | P2 | src/core/raster/qgsmultibandcolorrenderer.cpp:165-190 | [P2][资源泄漏] src/core/raster/qgsmultibandcolorrenderer.cpp:165-190 样式或 API 设置重复 RGB 波段（如 1,1,3），调用 block() |
| VD-09-F02 | P2 | src/core/raster/qgsrastersinglecolorrenderer.cpp:80-127 | [P2][数值] src/core/raster/qgsrastersinglecolorrenderer.cpp:80-127 alpha 波段读取失败返回非 null 但 empty 的 QgsRasterBlock |
| VD-09-F03 | P2 | src/core/symbology/qgslinesymbollayer.cpp:2662-2664 | [P2][契约] src/core/symbology/qgslinesymbollayer.cpp:2662-2664 导入带 vendor option rotateMarker="0" 的 SLD |
| VD-09-F04 | P2 | src/core/textrenderer/qgstextrenderer.cpp:1342-1354 | [P2][生命周期] src/core/textrenderer/qgstextrenderer.cpp:1342-1354 公共 setFillSymbol(nullptr) 后绘制 shape 背景 |
| VD-09-F07 | P2 | src/core/vectortile/qgsvectortileutils.cpp:369-372 | [P2][契约] src/core/vectortile/qgsvectortileutils.cpp:369-372 styleUrl 为 https://host/path/style.json，sprite 为 ./sprite |
| VD-09-F08 | P2 | src/gui/auth/qgsauthconfigedit.cpp:63-66 | auth disabled 或 authcfg 未加载分支读取尚未由 setupUi() 赋值的 buttonBox，存在未初始化指针访问 UB；常规 UI 在 disabled 时不开放该入口，故降为 P2。位置：src/gui/auth/qgsauthconfigedit.cpp:50-66 |
| VD-10-F03 | P2 | src/gui/qgsrasterlayersaveasdialog.cpp:994 | [P2][数值] src/gui/qgsrasterlayersaveasdialog.cpp:994 OSM 栅格图层，将输出列/行设置为 QIntValidator 允许的接近 INT_MAX 的值，点击确定 |
| VD-10-F04 | P2 | src/gui/symbology/qgssymbolslistwidget.cpp:748 | [P2][契约] src/gui/symbology/qgssymbolslistwidget.cpp:748 把使用 mm/map-unit scale 的 marker 样式，或使用非默认 width unit/map-unit scale 的 line 样式，应用到不同单位的当前 symbol |
| VD-10-F05 | P2 | src/gui/qgsexpressionbuilderwidget.cpp:1221 | [P2][错误传播] src/gui/qgsexpressionbuilderwidget.cpp:1221 导出表达式到磁盘已满/配额耗尽或发生短写的文件系统 |
| VD-07-F03 | P3 | src/gui/raster/qgsrasterlayerproperties.cpp:423-432 | [P3][其他] src/gui/raster/qgsrasterlayerproperties.cpp:423-432 打开任意 Raster Layer Properties |
