<!-- 由 scripts/capability_knowledge_tool gen-pages 自动生成 — 手动编辑是缺陷（ADR 0154）。 修改请改对应 sidecar 后重新生成。 -->

# 栅格空间分析（raster_spatial）

共 18 个算子。数据源：`data/processing/algorithm_meta/capability/`，本页为生成产物。

## rs:align

网格对齐（shared-grid builder）：把多幅栅格重采样/裁剪到统一网格（原点、分辨率、范围），是 ADR 0098 同一网格契约的标准执行算子。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）、reference（raster）
- 输出：alreadyAligned（boolean）、height（integer）、output（raster）、width（integer）
- 参数：categorical（boolean）、output（raster）、resampling（enum）、warpMemoryLimitBytes（numeric）
- 前置条件：作为网格修复器，建议在任何多输入栅格运算前执行。
- 局限：Rotated or flipped reference grids are refused; no hidden resampling of the reference itself.
- 适用地物：任意地物
- 适用场景：多源数据融合前的网格统一、变化检测/堆叠/掩膜前的配准
- 失败模式：
  - `CRS_MISMATCH` — 输入坐标系不一致。处置：先统一重投影或在参数中声明目标 CRS
  - `INVALID_PARAMETER` — 目标分辨率或参考图层缺失。处置：指定参考栅格或显式给出目标网格参数
- 教学概念：重采样、网格对齐、配准
- 适用课程：GIS 原理、遥感数字图像处理
- 典型练习：把 DEM 与 Sentinel-2 影像对齐到 10m 统一网格。

## rs:connected_components

连通组件标记：对二值栅格标记连通斑块并编号，输出斑块 ID 图与面积属性。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：band（integer）、connectivity（enum）、output（raster）
- 前置条件：输入应为二值化栅格（非 0 为前景，0/NoData 为背景）：连续值场先经 rs:threshold_raster 二值化。
- 局限：FullRaster 内存契约（非流式）：标签图与斑块属性驻留内存，超大栅格需预算内存。；两遍 union-find 标记，斑块编号按栅格行序紧凑输出且 0 号保留为背景/NoData；编号顺序依扫描次序，不作为跨输入的稳定斑块标识。
- 适用地物：水体、建筑、烧迹地
- 适用场景：斑块计数与编号、洪水斑块追踪
- 失败模式：
  - `INVALID_PARAMETER` — 连通性规则与数据不匹配。处置：按目标形态选择 4/8 邻域
- 教学概念：连通性、斑块标记、四邻域/八邻域
- 适用课程：GIS 原理
- 典型练习：标记洪水淹没斑块并统计面积大于 1 公顷的斑块数量。

## rs:fill_holes

孔洞填充：把类别图或掩膜内部完全闭合的孔洞按周边类别填充，修复分类碎洞。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：band（integer）、connectivity（enum）、output（raster）
- 前置条件：输入为类别图或二值掩膜：只有与图边界不接触的闭合背景连通域被视为孔洞；开放凹陷不属于孔洞。
- 局限：FullRaster 内存契约（非流式）：孔洞判定需整图连通域结构；与栅格边界接触的背景区域永不填充。；填充值取周边类别（按邻接类别判定），报告 filledPixels 供质检；不修复与边界连通的缺失区域。
- 适用地物：任意地物
- 适用场景：分类图后处理、水体掩膜修复
- 失败模式：
  - `INVALID_PARAMETER` — 最大孔洞面积限制过小。处置：实现无条件填充所有闭合孔洞（无面积阈值旋钮）；若需保留大孔洞，先以掩膜把它们排除在输入之外
- 教学概念：孔洞填充、连通区域
- 适用课程：遥感数字图像处理
- 典型练习：填充土地覆盖图中的孤立孔洞并评估面积变化。

## rs:focal_stats

焦点统计：对每个像元的邻域计算均值/方差/多数等统计量，实现连续场平滑与邻域特征生产。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：band（integer）、output（raster）、stat（enum）、tile_size（integer）、window（integer）
- 前置条件：输入为连续场或类别栅格并给定邻域窗口；NoData 邻居自动排除，不参与统计也不产生 NoData 结果（除非窗口内全为 NoData）。
- 局限：边缘采用复制（replicate）邻域策略（primitives/window.h）；stddev 为总体（population）约定，与样本方差口径不可混比。
- 适用地物：任意地物
- 适用场景：邻域特征生产、景观格局分析
- 失败模式：
  - `INVALID_PARAMETER` — 窗口或统计方法参数非法。处置：检查 window 为奇数且 statistic 在枚举内
- 教学概念：焦点统计、邻域分析、卷积窗口
- 适用课程：GIS 原理
- 典型练习：计算 5x5 邻域 NDVI 标准差图刻画植被空间异质性。

## rs:local_extrema

局部极值检测：在窗口内标记局部极大/极小值点，用于峰值点与坑穴识别。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：band（integer）、extremum（enum）、output（raster）、tile_size（integer）、window（integer）
- 前置条件：输入为连续场栅格并给定窗口；窗口内 NoData 邻居不参与极值比较，NoData 中心像元不产出极值标记。
- 局限：流式 halo 瓦片上做窗口 max/min 测试，边缘采用复制策略；窗口越大越容易把平缓高地把成噪声极值，参数应与目标尺度匹配。
- 适用地物：地形、温度场
- 适用场景：山脊点识别、城市热岛峰值检测
- 失败模式：
  - `INVALID_PARAMETER` — 窗口过小导致大量伪极值。处置：增大窗口并叠加阈值过滤
- 教学概念：局部极值、窗口分析
- 适用课程：数字图像处理
- 典型练习：在地表温度图上标记热岛核心峰值点。

## rs:majority_filter

多数值滤波：以邻域多数类别替换中心像元，平滑分类图同时保持边界，是分类后处理的常用手段。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：kernel（integer）、output（raster）
- 前置条件：Input raster must be a single-band integer classification raster.
- 局限：窗口越大平滑越强，细小斑块可能被多数类吞并：分类后处理需在去噪与保全最小图斑之间权衡；仅对类别/整型栅格有意义。
- 适用地物：任意地物
- 适用场景：分类图平滑、类别噪声抑制
- 失败模式：
  - `INVALID_PARAMETER` — 窗口尺寸非法。处置：使用大于 1 的奇数窗口
- 教学概念：多数滤波、邻域投票
- 适用课程：遥感数字图像处理
- 典型练习：用 3x3 多数滤波平滑分类图并统计边界像元变化。

## rs:morphology

形态学运算：腐蚀/膨胀/开闭运算处理二值或灰度栅格，常用于掩膜修整与对象形状整形。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：band（integer）、connectivity（enum）、iterations（integer）、op（enum）、output（raster）
- 前置条件：输入为二值掩膜（0/1/255 约定）或灰度栅格，并给定结构元；NoData 像元受保护不参与运算。
- 局限：共享 primitives/morphology 内核，边缘为文档化的复制策略；FullRaster 内存契约（非流式），超大栅格需预算内存。
- 适用地物：任意地物
- 适用场景：云掩膜修补、建筑斑块整形
- 失败模式：
  - `INVALID_PARAMETER` — 结构元尺寸非法。处置：使用大于 1 的奇数窗口
- 教学概念：腐蚀、膨胀、开闭运算
- 适用课程：数字图像处理
- 典型练习：对水体二值图做开运算去除细碎误检斑块。

## rs:mosaic

影像镶嵌：把多幅相邻影像拼接为一幅，重叠区按输入顺序合并，无羽化/接缝线处理；输出大区域底图。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输出：height（integer）、inputCount（integer）、output（raster）、width（integer）
- 参数：inputs（string[]）、output（raster）
- 前置条件：输入为影像路径列表：各影像需带地理参考且 CRS/网格一致；镶嵌仅按输入顺序合成重叠区，不做几何配准、匀色、羽化或接缝线处理。
- 局限：仅处理各输入的第 1 波段；多波段数据需先按波段拆分或改用支持多波段的流程。；要求所有输入 CRS 一致。
- 适用地物：任意地物
- 适用场景：区域底图生产、分幅成果拼接
- 失败模式：
  - `CRS_MISMATCH` — 输入影像坐标系不一致。处置：先统一重投影再镶嵌
  - `GRID_MISMATCH` — 输入分辨率不一致。处置：先 rs:resample 统一分辨率
- 教学概念：镶嵌、重叠区合并
- 适用课程：遥感数字图像处理
- 典型练习：把 4 景相邻 Sentinel-2 镶嵌为全市底图并检查接缝色差。

## rs:proximity

proximity 距离栅格：计算每个像元到目标要素的欧氏距离（像素单位），生产可达性/影响区分析图层；按像元尺寸换算为地面距离。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：band（integer）、connectivity（enum）、output（raster）
- 前置条件：输出距离以像素为单位；需要地面距离时必须按输入像元尺寸换算。
- 局限：输出为欧氏距离栅格（源网格单位）：不含代价距离/障碍距离语义；目标要素之外的全场景均产距离值，分析时需按研究区裁剪。
- 适用地物：河流、道路、居民点
- 适用场景：河流缓冲分析、城市设施可达性
- 失败模式：
  - `INVALID_PARAMETER` — 输入掩膜含非 0/1 有限值，或 band/connectivity 参数非法。处置：先用 rs:threshold_raster 或 rs:recode 归一化为严格 0/1 掩膜，并确认 band/connectivity 参数
- 教学概念：欧氏距离、缓冲区
- 适用课程：GIS 原理
- 典型练习：生成距最近河流距离图，按像元尺寸把 500m 折算为像素阈值后划定缓冲带。

## rs:quality_mosaic

生产级质量镶嵌：辐射均衡、接缝线、羽化过渡与逐像素来源溯源，输出分块原子化 GeoTIFF、金字塔与质量报告。

- 确定性：逐位一致（bit_exact）
- 模态：optical
- 输出：bandCount（integer）、height（integer）、inputCount（integer）、output（raster）、rejectedInputs（integer[]）、seamCount（integer）、width（integer）
- 参数：balancing（json）、bandCount（integer）、blending（json）、inputs（string[]）、method（enum）、output（raster）、overviews（integer[]）、provenance（boolean）、qualityWeights（json）、reportOutput（string）、seamline（json）
- 前置条件：输入影像需带地理参考且 CRS/网格可对齐：辐射均衡与接缝线生成在合成阶段完成，几何配准需在上游完成。
- 局限：输出为分块原子化 GeoTIFF 并附金字塔与质量报告：分块布局与接缝线走向由实现决定，重跑在相同输入下保持一致，但接缝位置不应被下游硬编码依赖。
- 适用地物：大区域底图生产、省级/国家级镶嵌制图
- 适用场景：生产级影像镶嵌、带溯源要求的产品底图
- 适用性备注：需要辐射均衡与接缝线场景；简单快速拼接用 rs:mosaic。
- 失败模式：
  - `INVALID_PARAMETER` — 缺少必需参数 inputs/output，或 method、balancing.rejectPolicy、blending.mode 枚举非法、bandCount 超过最小输入波段数。处置：按 schema 校正参数与枚举值，bandCount 取不超过最小输入波段数的值
  - `GRID_MISMATCH` — 输入未共配准到同一 CRS/像素网格（CRS、像素尺寸、Y 方向或旋转/剪切不一致），或云掩模与场景地理配准不符。处置：先将各输入重投影/重采样到同一参考网格，并修正云掩模的地理配准
  - `DATASET_NOT_FOUND` — 输入栅格路径不存在或无法用 GDAL 打开。处置：检查输入路径与文件完整性
  - `EXECUTION_FAILED` — 辐射均衡被拒（增益异常且 rejectPolicy 为 fail），或拼接瓦片读写与输出发布失败。处置：放宽 balancing.minGain/maxGain 或改用 rejectPolicy=drop，并确认输出目录可写
- 教学概念：影像镶嵌、接缝线、羽化过渡、直方图匹配/辐射均衡、数据溯源
- 适用课程：遥感数字图像处理、摄影测量与遥感
- 典型练习：对两景重叠影像分别执行 rs:mosaic 与 rs:quality_mosaic，比较接缝处的辐射差异与过渡带，并读取质量报告与逐像素来源层。

## rs:rasterize

矢量转栅格：按属性字段把面/线/点要素烧录到参考网格，生成类别或掩膜栅格。

- 确定性：逐位一致（bit_exact）
- 模态：vector
- 输入：input（raster）、vector（vector）
- 输出：output（raster）
- 参数：allTouched（boolean）、field（string）、layer（string）、output（raster）、value（numeric）
- 前置条件：Reference raster carries a CRS and a north-up geotransform.；Vector features carry geometry; zone/attribute fields are numeric when used as burn values.；需要指定与目标输出一致的参考网格。
- 局限：Overlapping geometries: last feature wins (input order).；Unburned pixels are NaN (declared NoData) — not zero.；The feature set is byte-budgeted (256 MiB); subset larger vectors first.
- 适用地物：行政区划、地块、道路
- 适用场景：样本掩膜生产、参考数据栅格化
- 失败模式：
  - `CRS_MISMATCH` — 矢量与参考网格坐标系不一致。处置：先重投影矢量或声明目标 CRS
  - `INVALID_PARAMETER` — 属性字段类型不支持。处置：使用数值或类别型字段
- 教学概念：栅格化、属性烧录
- 适用课程：GIS 原理
- 典型练习：把耕地地块矢量按作物类别栅格化为分类参考图。

## rs:recode

类别重编码：按映射表把旧类别值映射为新值（合并/二值化/重排序），不改几何只改编码。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、multimodal
- 输入：input（raster）
- 输出：output（raster）
- 参数：map（json）、output（raster）、recode（json）、recode_map（string）
- 前置条件：Input raster must be a single-band integer classification raster.
- 局限：仅替换类别编码、不改几何与投影：映射表未覆盖的旧值保留原值；合并/二值化/重排序均通过映射表表达。
- 适用地物：任意地物
- 适用场景：类别体系归并、二值掩膜生成
- 失败模式：
  - `INVALID_PARAMETER` — 映射表中引用了不存在的源类别。处置：核对类别编码与映射表
- 教学概念：重编码、类别映射
- 适用课程：GIS 原理
- 典型练习：把 10 类土地覆盖归并为 5 大类并生成映射对照表。

## rs:register_images

跨模态（光学-SAR）影像配准：匹配、拟合、重采样到参考框架并报告 CE90/残差场质量，拒配时 fail-closed 不写输出，低置信结果标记待审。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar
- 输出：ce90Px（numeric）、coverageRatio（numeric）、inlierCount（integer）、inlierRmsePx（numeric）、output（raster）、outputGridDecimated（boolean）、outputHeight（integer）、outputWidth（integer）、reason（string）、rmsePx（numeric）、status（string）
- 参数：maxDim（integer）、metric（enum）、output（raster）、reference（string）、reportPath（string）、resampling（enum）、source（string）
- 前置条件：Source and reference rasters readable by GDAL
- 局限：拒配时 fail-closed 不写输出：宁缺毋滥；低置信配准结果会标记待审，不声称达到标称精度。；配准精度报告（CE90/残差场）基于匹配点拟合，不等于全图逐像元几何精度。
- 适用地物：光学-SAR 跨模态叠合区
- 适用场景：跨模态影像配准、变化检测前的几何统一
- 适用性备注：输出配准结果与 CE90/残差场质量报告；低置信结果标记待审。
- 失败模式：
  - `COREGISTRATION_FAILED` — 跨模态匹配被拒（too_few_matches、flat_region、low_peak_snr 等），或共识内点少于 3 个、仿射拟合失败。处置：更换 metric（如 mutual_information）、检查两景重叠与辐射差异后重试
  - `DATASET_NOT_FOUND` — source 或 reference 栅格无法用 GDAL 打开，或读取其 band 1 失败。处置：确认两幅影像路径正确且可被 GDAL 读取
  - `INVALID_PARAMETER` — 缺少必需参数 source、reference 或 output。处置：补齐三个必需参数
  - `EXECUTION_FAILED` — 仿射求解后的重采样 warp 失败，或输出 GeoTIFF 创建/写入失败。处置：检查输出路径可写、磁盘空间与 GDAL 驱动可用性
- 教学概念：影像配准、特征匹配、CE90 精度评定、残差场、重采样
- 适用课程：摄影测量与遥感、微波遥感
- 典型练习：对光学与 SAR 影像执行跨模态配准，读取 CE90 与残差场报告，并验证拒配（fail-closed）路径不产出结果文件。

## rs:resample

栅格重采样：最近邻/双线性/立方卷积改变栅格分辨率，分类图用最近邻保持类别编码。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：height（integer）、output（raster）、resolutionX（numeric）、resolutionY（numeric）、width（integer）
- 参数：categorical（boolean）、output（raster）、resampling（enum）、resolution（numeric）、warpMemoryLimitBytes（numeric）
- 前置条件：按数据类型选择插值方法：类别图/掩膜必须用最近邻以保持类别编码，连续场可选双线性或立方卷积。
- 局限：Keeps the input CRS and derived extent; use rs:align to hit an exact reference grid.
- 适用地物：任意地物
- 适用场景：分辨率统一、金字塔生产
- 适用性备注：类别图必须用最近邻，避免类别值被插值污染。
- 失败模式：
  - `INVALID_PARAMETER` — 不支持的 resample 方法。处置：resampling 取 near/bilinear/cubic/cubicspline/lanczos/average/mode/rms（分类图用 near）
- 教学概念：重采样方法、分辨率变换
- 适用课程：GIS 原理
- 典型练习：把 30m 土地覆盖图最近邻重采样到 250m 并检查类别占比漂移。

## rs:sieve

筛除（sieve）：移除小于指定像元数的孤立斑块，压制椒盐噪声，保持大类斑块。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：output（raster）
- 参数：band（integer）、connectivity（enum）、min_area_pixels（integer）、output（raster）
- 前置条件：输入为二值掩膜/类别图并给定最小斑块像元数阈值：小于阈值的连通斑块被移除以压制椒盐噪声。
- 局限：筛除不区分噪声与真实小目标：阈值过大时真实小斑块一并被移除；连通性约定（4/8 邻接）决定斑块判定结果。
- 适用地物：任意地物
- 适用场景：分类图去噪、细碎斑块清理
- 失败模式：
  - `INVALID_PARAMETER` — 阈值像元数设置过大导致真实小图斑被删。处置：按最小制图图斑标准设置
- 教学概念：斑块筛除、最小图斑
- 适用课程：遥感数字图像处理
- 典型练习：对 K-Means 分类结果执行 8 像元筛除并对比斑块数变化。

## rs:stack_register

多景影像堆栈配准：对成对平移观测做全局平移最小二乘平差，输出各景偏移与回路闭合漂移指标（最大/RMS 边残差），断开景被报告而非静默丢弃。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar
- 输出：disconnectedScenes（integer）、maxEdgeResidualPx（numeric）、reference（string）、rmsEdgeResidualPx（numeric）、status（string）
- 参数：observations（string）、reference（string）、reportPath（string）、scenes（string）
- 前置条件：Pairwise translations measured by rs:register_images (or the agent tool)
- 局限：仅估计全局平移：旋转、缩放与局部形变需上游处理；断开景被显式报告而非静默丢弃，闭合漂移超阈值时应人工复核。
- 适用地物：多时相堆栈生产区
- 适用场景：时序堆栈构建前的平移配准
- 适用性备注：仅处理成对平移观测（无旋转/缩放）。
- 失败模式：
  - `COREGISTRATION_FAILED` — 成对观测约束不足，平差解算被拒（观测为空、控制几何退化或超出场景上限）。处置：用 rs:register_images 补齐成对 tx/ty 观测，或拆分场景集后重试
  - `INVALID_PARAMETER` — 缺少必需参数 scenes 或 observations。处置：传入场景 id 数组与成对观测数组
  - `EXECUTION_FAILED` — 解算报告 sidecar（reportPath）原子写入失败。处置：检查报告路径可写后重试
- 教学概念：全局平移平差、最小二乘、回路闭合漂移、边残差
- 适用课程：遥感数字图像处理
- 典型练习：对多景影像执行堆栈配准，解读回路闭合漂移指标（最大/RMS 边残差）并定位被报告的断开景。

## rs:threshold_raster

单一阈值二值化：支持 manual/Otsu/percentile/statistical 阈值，可做形态学清理与最小图斑过滤，输出二值掩膜。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）
- 输出：maskedPercent（numeric）、maskedPixels（integer）、output（raster）、thresholdUsed（numeric）、totalPixels（integer）
- 参数：cleanup（enum）、cleanupIterations（integer）、minAreaPixels（integer）、output（raster）、percentile（numeric）、statisticalK（numeric）、threshold（numeric）、thresholdMethod（enum）
- 前置条件：Input must be a single-band raster (e.g. a change magnitude from rs:change_difference / rs:change_cva).
- 局限：Multi-band input uses band 1 only.
- 适用地物：植被、水体、温度场
- 适用场景：NDVI 阈值提取植被、热异常分级
- 失败模式：
  - `INVALID_PARAMETER` — 未知的 thresholdMethod 值。处置：thresholdMethod 从 manual/otsu/percentile/statistical 中选择
- 教学概念：阈值分割、二值化、分级
- 适用课程：遥感数字图像处理
- 典型练习：以 NDWI>0.3 提取水面并评估与 MNDWI 结果的差异。

## rs:zonal_stats

分区统计：按矢量分区计算内部像元的 min/max/mean/stddev/median 与有效像元数，输出区域属性表。

- 确定性：逐位一致（bit_exact）
- 模态：optical、sar、thermal、dem
- 输入：input（raster）、vector（vector）
- 输出：output（table）
- 参数：bands（integer[]）、layer（string）、median（boolean）、output（table）、zoneField（string）
- 前置条件：Value raster carries a CRS and a north-up geotransform.；Zone features carry geometry; a declared zoneField must exist on every feature.；分区矢量可使用不同 CRS；算子会自动重投影到值栅格 CRS（缺失 CRS 会拒绝），无需先用 rs:align。
- 局限：Overlapping zones: last feature wins (input order), matching rs:rasterize.；Median is budgeted (shared 16M-value collection); zones beyond it are flagged while their other statistics stay exact.；stddev is the population statistic (divided by N).
- 适用地物：行政区、流域、地块
- 适用场景：行政区指标统计、地块产量评价
- 失败模式：
  - `CRS_MISMATCH` — 分区矢量缺少 CRS，或无法建立到值栅格 CRS 的转换。处置：为矢量图层声明正确 CRS，或先用矢量重投影工具生成带 CRS 输入；无需 rs:align（它只处理栅格）
  - `INVALID_PARAMETER` — bands 不是 1-based 整数数组、波段越界，或 zoneField/bands/median 等实参类型错误。处置：统计量集合固定为 count/min/max/mean/stddev，median 为布尔开关；无统计量名称参数。把 bands 改为 1-based 整数数组并检查 zoneField/median 类型
- 教学概念：分区统计、区域均值
- 适用课程：GIS 原理
- 典型练习：按乡镇统计 NDVI 均值并生成长势排名表。

