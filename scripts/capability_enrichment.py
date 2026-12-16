#!/usr/bin/env python3
"""D8 capability enrichment applier (ADR 0146).

Injects the authored-only enrichment (summary / failure_modes / applicability /
teaching_use / extra prerequisites) into the v2 capability sidecars under
data/processing/algorithm_meta/capability/. Everything mechanically derivable
belongs to capability_knowledge_tool gen-meta — never hand-write it here.

Usage:
  python3 scripts/capability_enrichment.py [--check]

  --check   verify every sidecar already carries the authored content (no write)

Failure-mode codes are closed vocabulary (capability_catalog.cpp); `when` and
`remedy` are agent-facing Chinese text.
"""

import copy
import json
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
CAP_DIR = REPO / "data/processing/algorithm_meta/capability"

CLOSED_CODES = {
    "BAND_ROLE_UNRESOLVED", "CALIBRATION_MISMATCH", "CANCELLED", "CRS_MISMATCH",
    "DATASET_NOT_FOUND", "EXECUTION_FAILED", "GRID_MISMATCH",
    "INSUFFICIENT_MEMORY", "INVALID_PARAMETER", "INVALID_RADIOMETRY",
    "INVALID_PLAN", "MODALITY_MISMATCH", "MODEL_INCOMPATIBLE",
    "MODEL_NOT_READY", "NOT_SUPPORTED", "OUTPUT_INVALID",
    "POLARIZATION_MISMATCH", "PREFLIGHT_BLOCKED", "TIME_ORDER_INVALID",
    "TRAINING_INVALID", "COMPLEX_BANDS_REQUIRED", "ACQUISITION_DATES_MISSING",
    "DATES_NOT_ASCENDING", "UNWRAP_PROVIDER_UNAVAILABLE",
    "GRID_CRS_MISSING", "DEM_CRS_MISMATCH",
    "SCENE_TRUTH_INVALID", "ORBIT_SEGMENT_INVALID", "ORBIT_EPOCH_MISMATCH",
    "WAVELENGTH_INCOMPATIBLE", "BASELINE_NO_ZERO_DOPPLER_MASTER",
    "BASELINE_NO_ZERO_DOPPLER_SLAVE", "BASELINE_STATE_INTERPOLATION_FAILED",
    "DEM_GRID_UNSUPPORTED", "DEM_EXTENT_INSUFFICIENT",
    "TOPO_PHASE_METADATA_MISSING", "TOPO_PHASE_ORBIT_COVERAGE",
    "COREGISTRATION_FAILED", "PAIR_GRAPH_DISCONNECTED",
    "UNWRAP_PROVIDER_FAILED", "UNWRAP_PROVIDER_TIMEOUT",
    "UNWRAP_PROVIDER_INVALID_OUTPUT", "NETWORK_INVERSION_PATTERN_BLOWUP",
    "NETWORK_INVERSION_RANK_DEFICIENT", "NETWORK_INVERSION_PAIR_LIMIT",
    "NETWORK_INVERSION_EPOCH_LIMIT",
}

def E(summary, land_cover, scenes, concepts, courses, exercise, failures=(), prereqs=(), notes="", grid=False, limitations_extra=()):
    return {
        "summary": summary,
        "applicability": {"land_cover": land_cover, "scenes": scenes, **({"notes": notes} if notes else {})},
        "teaching_use": {"concepts": concepts, "courses": courses, "exercise": exercise},
        "failure_modes": [
            {"code": code, "when": when, "remedy": remedy} for code, when, remedy in failures
        ],
        "prerequisites_extra": list(prereqs),
        "grid": grid,
        "limitations_extra": list(limitations_extra),
    }

# --- 光学 optical -----------------------------------------------------------
OPTICAL = {
"rs:atmospheric_correction": E(
    "通用经验大气校正入口（facade）：按 method 组合 DN→辐亮度→地表反射率的经验校正链（DOS1/DOS2/QUAC），不含辐射传输模型反演。",
    ["植被","水体","城市","土壤"],
    ["地表反射率反演","植被指数计算前的定量预处理","多时相影像辐射一致性归一化"],
    ["经验大气校正","暗像元法","地表反射率"],
    ["遥感数字图像处理","定量遥感基础"],
    "对 L1C 级 Sentinel-2 影像执行大气校正，比较校正前后 NDVI 数值分布的变化。",
    [
        ("INVALID_RADIOMETRY","输入是未定标的 DN 或辐亮度数据","先用 rs:radiometric_calibration 或传感器导入算子得到 TOA 反射率再校正"),
        ("INVALID_PARAMETER","method 取值与所选经验方法不符","method 从 dn_to_radiance/dos1/dos2/quac 中选择；需要辐射传输反演时须外接专用工具"),
    ],
),
"rs:atmospheric_dos1": E(
    "DOS1 暗像元大气校正：假设场景内存在零反射暗像元，估计大气路径辐射，无需大气参数与光谱响应函数。",
    ["植被","土壤","水体"],
    ["缺少辅助大气参数时的快速校正","历史存档影像的相对辐射归一化"],
    ["暗像元法","路径辐射","经验大气校正"],
    ["遥感数字图像处理"],
    "对同一景 Landsat 影像分别执行 DOS1 与 DOS2，比较暗像元估计差异对反射率的影响。",
    [("NOT_SUPPORTED","场景内不存在真正的暗像元（如全部被云覆盖）","先做云掩膜或改用 rs:atmospheric_quac")],
),
"rs:atmospheric_dos2": E(
    "DOS2 经验大气校正（DOS + 透射率）：运行于 TOA 反射率空间（#610），需要带反射率系数的产品元数据；输出地表反射率。",
    ["植被","土壤","水体"],
    ["无大气参数的定量预处理","教学演示经验校正与辐射传输校正的差异"],
    ["暗像元法","大气透过率","路径辐射"],
    ["遥感数字图像处理"],
    "以 DOS2 为基准，评估 DOS1 在高气溶胶场景下的反射率高估。",
    [
        ("INVALID_PARAMETER","缺少带反射率系数的产品元数据（Landsat MTL REFLECTANCE_MULT/ADD + SUN_ELEVATION 或 Sentinel-2 MTD QUANTIFICATION_VALUE），且未提供 metadata_path、输入旁也无 MTL/MTD","提供 metadata_path 或将 MTL/MTD 放在输入旁；只需辐亮度时改用 rs:dn_to_radiance"),
        ("INVALID_RADIOMETRY","输入不是 TOA 反射率空间（DOS1/DOS2 在 #610 后运行于 TOA 反射率空间）","先用 rs:radiometric_calibration 或传感器导入算子得到 TOA 反射率再校正"),
        ("NOT_SUPPORTED","场景内不存在真正的暗像元（DOS 系列 Chavez 1996 暗像元假设不成立，如全部被云覆盖）","先做云掩膜或改用 rs:atmospheric_quac"),
    ],
),
"rs:atmospheric_quac": E(
    "QUAC 快速大气校正：从影像自身统计自动估计平均地表反射率与大气参数，近似精度、零配置。",
    ["植被","土壤","城市"],
    ["批量存档影像的快速定量预处理","缺少传感器定标参数时的兜底校正"],
    ["经验大气校正","辐射传输"],
    ["定量遥感基础"],
    "对 MODIS 与 Sentinel-2 影像各执行 QUAC，检查反射率量纲一致性。",
    [("NOT_SUPPORTED","影像波段配置超出 QUAC 支持范围","改用 rs:atmospheric_dos1 / rs:atmospheric_dos2")],
),
"rs:contrast_stretch": E(
    "对比度拉伸：按百分位或线性截断把影像灰度映射到显示动态范围，属于显示级增强，不改变定量语义。",
    ["任意地物"],
    ["制图出图前的显示优化"," Screenshots 与报告插图的可视化增强"],
    ["直方图拉伸","灰度映射"],
    ["遥感数字图像处理"],
    "对全色影像分别做 2% 与 5% 百分位拉伸，比较地物细节表现。",
    [("INVALID_PARAMETER","百分位参数越界或 min>=max","检查 percent/clip 参数，保证 0<=min<max<=100")],
    notes="仅用于显示，不要对拉伸结果再做定量反演。",
),
"rs:dn_to_radiance": E(
    "把传感器记录的原始 DN 值转换为辐亮度（radiance），是辐射定标链的第一步。",
    ["任意地物"],
    ["Landsat/MODIS 等存档数据的定标入口","定量遥感处理链的起点"],
    ["辐射定标","DN","辐亮度"],
    ["定量遥感基础"],
    "读取 Landsat 8 MTLP 参数文件，把 DN 影像转换为辐亮度并检查数值范围。",
    [("INVALID_RADIOMETRY","缺少增益/偏移参数或元数据不完整","在参数中显式给出 gain/offset，或改用 rs:landsat_import 自动解析元数据")],
),
"rs:radiometric_calibration": E(
    "通用辐射定标：按传感器参数把 DN 转换为辐亮度或 TOA 反射率，统一多源数据的辐射量纲。",
    ["任意地物"],
    ["多源影像的辐射统一","时间序列分析前的定标准备"],
    ["辐射定标","TOA 反射率","表观反射率"],
    ["定量遥感基础"],
    "把两景不同日期的影像定标到 TOA 反射率，比较季节光照差异。",
    [("INVALID_RADIOMETRY","缺少定标参数（增益/偏移/太阳高度角）","补全元数据或在参数中显式提供定标系数")],
),
"rs:topographic_correction": E(
    "地形辐射校正：利用 DEM 与太阳几何消除坡面光照差异，恢复山地地表的真实反射率。",
    ["山地植被","林地","梯田"],
    ["山区遥感定量分析","山地植被变化监测"],
    ["地形效应","余弦校正","C 校正","光照系数"],
    ["定量遥感基础","山地遥感专题"],
    "在山区 DEM 上分别执行 C 校正与 SCS 校正，比较阴坡 NDVI 的恢复程度。",
    [
        ("INVALID_PARAMETER","输入 DEM 与影像网格或范围不一致","先用 rs:align 把 DEM 与影像对齐到同一网格"),
        ("CRS_MISMATCH","DEM 与影像坐标系不同","对 DEM 或影像做重投影后再执行地形校正"),
    ],
    prereqs=["DEM 与影像须覆盖同一区域且波段含太阳角度信息；推荐先 rs:align 统一网格。"],
),
"rs:image_enhancement": E(
    "通用影像增强入口：集成滤波、锐化、直方图均衡等显示级增强算子，按 method 参数选择具体算法。",
    ["任意地物"],
    ["目视解译前的影像优化","教学演示各种增强方法"],
    ["空间域增强","直方图均衡","图像锐化"],
    ["遥感数字图像处理"],
    "同一影像分别用直方图均衡与拉普拉斯锐化增强，比较道路与建筑边缘的可见性。",
    [("INVALID_PARAMETER","method 取值不在枚举内","查看 schema 枚举选择支持的增强方法")],
    notes="显示级增强会破坏辐射定量语义，定量反演前不要使用。",
),
"rs:image_fusion": E(
    "通用全色锐化（pansharpening）入口：把高分辨率全色波段与多光谱波段融合，按 method 选择 Brovey/IHS/GS/PCA 等方法。",
    ["城市","农田","海岸带"],
    ["多光谱影像空间分辨率提升","变化检测前的双时相配准融合"],
    ["全色锐化","空间分辨率","光谱保真"],
    ["遥感数字图像处理"],
    "用 GS 与 Brovey 两种方法融合 Landsat 全色与多光谱，评估水体光谱保真度。",
    [
        ("GRID_MISMATCH","全色与多光谱影像 CRS、原点、旋转或范围不满足配准约束（像元尺寸本身可不同）","保持全色原始分辨率，仅修正 CRS/原点/范围；不要用 rs:align 把全色降到多光谱分辨率"),
        ("BAND_ROLE_UNRESOLVED","输入缺少全色波段角色标注","通过 SICNU_BAND_ROLE 标注 pan 波段或显式指定波段号"),
    ],
    prereqs=["全色与多光谱输入必须同 CRS 且同原点；像元尺寸可不同，MS 会按 pan 网格重采样。不要为融合先把 pan 重采样到 MS 分辨率（ADR 0098）。"],
),
"rs:fusion_brovey": E(
    "Brovey 全色锐化：按波段比例加权融合，计算快、色彩保持好，适合快速出图。",
    ["城市","农田"],
    ["快速可视化产品生产","出版级 RGB 影像制作"],
    ["Brovey 变换","全色锐化"],
    ["遥感数字图像处理"],
    "对 Sentinel-2 10m 多光谱与 10m 全色重采样影像执行 Brovey 融合。",
    [("GRID_MISMATCH","输入网格不一致","先用 rs:align 统一网格")],
),
"rs:fusion_gram_schmidt": E(
    "Gram-Schmidt 全色锐化：以正交化方法保持光谱信息，光谱保真度高于 Brovey，是定量用途的推荐融合方法。",
    ["城市","海岸带","农田"],
    ["高保真融合产品","融合后需继续做指数计算的场景"],
    ["Gram-Schmidt 正交化","光谱保真"],
    ["遥感数字图像处理","定量遥感基础"],
    "比较 GS 与 PCA 融合后 NDWI 的偏差，评估光谱保真。",
    [("GRID_MISMATCH","输入网格不一致","先用 rs:align 统一网格")],
),
"rs:fusion_ihs": E(
    "IHS 全色锐化：RGB→IHS 变换后以全色替换亮度分量，色彩鲜艳但光谱失真较大，仅推荐显示用途。",
    ["城市"],
    ["演示性可视化产品","教学比较不同融合方法的光谱失真"],
    ["IHS 彩色变换","全色锐化"],
    ["遥感数字图像处理"],
    "量化 IHS 融合前后各波段反射率的偏差，说明其不适合定量分析的原因。",
    [("GRID_MISMATCH","输入网格不一致","先用 rs:align 统一网格")],
),
"rs:fusion_linear": E(
    "线性全色锐化：以线性加权方式注入全色细节，参数可控、行为可预期。",
    ["农田","城市"],
    ["批量业务化融合生产","融合参数敏感性实验"],
    ["线性加权融合"],
    ["遥感数字图像处理"],
    "扫描不同加权系数，观察空间细节与光谱失真的权衡。",
    [("GRID_MISMATCH","输入网格不一致","先用 rs:align 统一网格")],
),
"rs:fusion_pca": E(
    "PCA 全色锐化：对多光谱做主成分变换后以全色替换第一主成分，适合波段较多的多光谱数据。",
    ["城市","矿区"],
    ["多波段影像融合","融合前后信息量分析"],
    ["主成分分析","全色锐化"],
    ["遥感数字图像处理"],
    "对 6 波段 Landsat 影像做 PCA 融合，分析 PC1 方差贡献。",
    [
        ("GRID_MISMATCH","输入网格不一致","先用 rs:align 统一网格"),
        ("NOT_SUPPORTED","输入波段过少导致主成分退化","至少保证 3 个以上多光谱波段"),
    ],
),
"rs:apply_mask": E(
    "把掩膜栅格应用到目标影像：掩膜像元处写 nodata，是云/水体/质量掩膜的标准执行算子。",
    ["任意地物"],
    ["云污染像元剔除","QA 波段解析后的质量过滤"],
    ["掩膜","nodata","像元级过滤"],
    ["遥感数字图像处理"],
    "用 QA 波段生成云掩膜并应用到反射率影像，统计被剔除像元比例。",
    [
        ("GRID_MISMATCH","掩膜与影像网格或尺寸不一致","先用 rs:align 对齐掩膜（重采样为最近邻）再应用"),
        ("INVALID_PARAMETER","掩膜值域与期望掩膜值不匹配","掩膜语义固定：band 1 中正值像素视为掩膜（无 mask_value 旋钮）；确认掩膜栅格按该约定编码，必要时先用 rs:band_math 重编码"),
    ],
    prereqs=["掩膜与目标影像须同一网格（可用 rs:align 最近邻重采样对齐）。"],
),
"rs:qa_mask": E(
    "解析传感器 QA 波段（如 Landsat QA_PIXEL、Sentinel-2 SCL）生成质量/云掩膜，按位或类别挑选要剔除的像元。",
    ["任意地物"],
    ["Landsat/Sentinel 时序生产的去云步骤","质量筛选自动化"],
    ["QA 位标志","云检测","像元质量"],
    ["遥感数字图像处理"],
    "从 Landsat QA_PIXEL 提取云与云影标志，生成掩膜并统计云覆盖率。",
    [
        ("NOT_SUPPORTED","QA 波段编码与所选传感器模板不符","确认传感器类型参数与实际数据一致"),
        ("BAND_ROLE_UNRESOLVED","输入缺少 QA 波段角色标注","用 SICNU_BAND_ROLE 标注 qa 波段或显式指定波段号"),
    ],
),
"rs:brdf_normalization": E(
    "用 Ross-Thick + Li-Sparse-Reciprocal 核将遥感反射率从观测太阳/视角几何归一化到参考几何（默认天底视角、太阳不变），使不同视角获取的影像在辐射上可比较。",
    ["植被","农田","林地"],
    ["多时相植被制图","不同观测几何影像的联合分析","多日期堆栈构建前的辐射一致性处理"],
    ["BRDF","核驱动模型","Ross-Thick 核","Li-Sparse-Reciprocal 核","反射各向异性"],
    ["定量遥感","遥感物理"],
    "对同一区域两个不同观测几何获取的反射率影像执行 BRDF 归一化，比较多日期堆栈在归一化前后的辐射一致性差异。",
    [
        ("INVALID_PARAMETER","太阳或观测角度既未通过 sun_zenith/sun_azimuth/view_zenith/view_azimuth 参数给出，栅格元数据中也无 SICNU_SUN_*/SICNU_VIEW_*","显式传入四个角度参数，或先用 rs:solar_geometry 给栅格打上 SICNU_SUN_* 元数据"),
        ("INVALID_PARAMETER","f_vol/f_geo 缺失或既非数值、也非与波段数等长的数值数组；或太阳天顶角≥90°、视角天顶角/方位角越界，使各向异性因子 1+f_vol·k_vol+f_geo·k_geo ≤ 0（非物理）","用标量或逐波段数值数组给出有限核权重；角度取太阳天顶角 [0,90)、视角天顶角 [0,90) 与方位角 [0,360)，保证归一化分母为正"),
        ("DATASET_NOT_FOUND","输入反射率栅格无法打开（路径无效/格式不支持），或为空（宽高或波段数为 0）","检查输入路径与产品完整性，确认为至少含一个波段的反射率栅格"),
        ("OUTPUT_INVALID","输出栅格无法创建、分块写入失败或收尾失败（目标路径不可写、磁盘空间不足）","更换可写输出路径并确认磁盘空间后重跑"),
    ],
    prereqs=["Sun and view angles via parameters or SICNU_SUN_* / SICNU_VIEW_* dataset metadata — a missing angle is a typed refusal (use rs:solar_geometry to stamp sun angles).","Per-band kernel weights (f_vol, f_geo); the normalization denominator must stay positive."],
    limitations_extra=["Single-scene weights cannot be fitted from the scene itself; for angle-less two-date leveling use the BrdfNormalization::PairStatistics::fitCFactor API (mean-preserving c = mean(ref)/mean(target)).","Non-finite pixels pass through as NaN NoData."],
),
"rs:radiometric_qa": E(
    "为反射率栅格的每个波段逐像素导出 uint16 质量标志（饱和、负值、超范围、非有限值、云/云影/雪、QA_RADSAT 饱和位），多源标志取并集，0 表示干净像元，并给出汇总报告。",
    ["含云/雪/饱和场景的质检"],
    ["多源反射率产品的统一质量层生产","时序合成前的像元级质检"],
    ["辐射质量标志","饱和与超范围","QA_RADSAT 位","像元级 QC"],
    ["遥感数字图像处理","定量遥感"],
    "对导入后的反射率产品生成质量标志层，统计各标志位占比并在时序合成前解释掩膜策略。",
    [
        ("INVALID_PARAMETER","缺少必需参数 input/output，或 qa_radsat_band 为负、超过输入波段数，或 qa_radsat_bits 条目数与输入波段数不符、取值超出 [0, 65535]","补齐 input/output；qa_radsat_band 用 0（关闭）或 1..波段数；qa_radsat_bits 按输入波段数给出逗号分隔的 [0, 65535] 掩码"),
        ("GRID_MISMATCH","cloud_mask 与输入栅格的 CRS、地理变换或尺寸不一致（不做重采样）","提供与输入同网格的掩膜，或先用 rs:resample 对齐到同一网格"),
        ("DATASET_NOT_FOUND","输入反射率栅格或 cloud_mask 无法打开（路径无效/格式不支持），或输入为空（宽高或波段数为 0）","检查输入与掩膜路径、驱动及文件权限，确认输入为含至少一个波段的反射率栅格"),
        ("OUTPUT_INVALID","输出标志栅格无法创建、分块写入失败或收尾失败（目标路径不可写、磁盘空间不足）","更换可写输出路径并确认磁盘空间后重跑"),
    ],
    prereqs=["The cloud mask must share the input grid (CRS, geotransform, size); mismatched grids are refused, never resampled."],
    notes="输出 uint16 质量标志图层（0 = 干净像元），多源标志取并集。",
    limitations_extra=["Flags describe the delivered values, not the sensor's full quality model; pair with QaMask on QA_PIXEL/SCL for the complete classification.","A QA_RADSAT band given via qa_radsat_band also receives its own reflectance-domain flag band; consumers should ignore the flag band of the QA band itself."],
),
"rs:solar_geometry": E(
    "由成像日期/UTC 时间与场景中心经纬度，按 Spencer 1971 / NOAA 公式计算太阳高度角、方位角、赤纬、日地距离与平方反比因子，可选把 SICNU_SUN_* 元数据写回输入栅格供定标/BRDF 使用。",
    ["任意光学处理链"],
    ["辐射定标前的太阳几何计算","BRDF 归一化的角度输入准备"],
    ["太阳高度角/方位角","太阳赤纬","日地距离","平方反比因子","Spencer 公式"],
    ["遥感物理","定量遥感"],
    "由成像日期/UTC 时间与场景中心经纬度计算太阳几何并写回元数据，追踪 rs:dn_to_radiance 与 rs:brdf_normalization 如何消费这些角度。",
    [
        ("INVALID_PARAMETER","缺少必需参数 date/utc_time，或 date 不是合法 ISO YYYY-MM-DD、utc_time 不是 HH:mm 或 HH:mm:ss","按 schema 提供成像日期与 UTC 时间（如 Landsat MTL 的 DATE_ACQUIRED + SCENE_CENTER_TIME）"),
        ("INVALID_PARAMETER","latitude/longitude 缺失，或超出 [-90, 90] / [-180, 180] 度范围","提供场景中心经纬度并保证落在合法范围内"),
        ("INVALID_PARAMETER","write_metadata=true 但未提供 input 栅格","补上要写元数据的 input 栅格，或将 write_metadata 置为 false 只取计算结果"),
        ("NOT_SUPPORTED","以 GA_Update 打开 input 栅格失败（只读源或无写权限），无法原地写入 SICNU_SUN_* 元数据","改用可写副本后重试，或将 write_metadata 置为 false"),
    ],
    prereqs=["Acquisition date and UTC time (e.g. Landsat MTL DATE_ACQUIRED + SCENE_CENTER_TIME) and the scene centre latitude/longitude."],
    notes="可把 SICNU_SUN_* 元数据写回输入栅格供定标/BRDF 链使用。",
    limitations_extra=["Below-horizon suns are still stamped for traceability; downstream operators refuse to calibrate with them (sun_above_horizon=false and elevation <= 0 in the record).","In-place metadata update requires a writable raster; read-only sources are refused with a typed error."],
),
}

# --- 光谱 spectral ----------------------------------------------------------
SPECTRAL = {
"rs:spectral_index": E(
    "角色解析的通用光谱指数计算器：按波段角色（nir/red/…）或显式波段号计算 NDVI/EVI/SAVI/NDWI/NDBI/MNDWI 等常用指数。",
    ["植被","水体","建筑","裸土"],
    ["植被/水体/建筑指数制图","时间序列指数生产（配合 rs:temporal_* 算子）"],
    ["归一化指数","波段角色","光谱特征工程"],
    ["遥感数字图像处理","定量遥感基础"],
    "对同一景影像分别计算 NDVI、NDWI、NDBI 并合成 RGB 假彩色判读。",
    [
        ("BAND_ROLE_UNRESOLVED","影像缺少 SICNU_BAND_ROLE 角色标注且未给显式波段号","标注波段角色或以参数形式指定 red/nir 等波段序号"),
        ("INVALID_RADIOMETRY","输入为 DN/辐亮度导致指数物理意义失真","先完成辐射定标与大气校正（rs:radiometric_calibration → rs:atmospheric_correction）"),
    ],
    prereqs=["建议输入经大气校正的地表反射率数据。"],
),
"rs:ndvi": E(
    "归一化植被指数 NDVI = (NIR-Red)/(NIR+Red)，最常用的植被活力与覆盖度指标。",
    ["植被","农田","林地","草地"],
    ["植被长势监测","农作物估产预处理","生态变化监测"],
    ["NDVI","植被指数","红边"],
    ["遥感数字图像处理","植物遥感"],
    "计算研究区生长季 NDVI 并按土地覆盖类型统计分布差异。",
    [
        ("BAND_ROLE_UNRESOLVED","缺少 nir/red 波段角色或波段号","标注角色（SICNU_BAND_ROLE）或显式传参波段号"),
        ("INVALID_RADIOMETRY","未做大气校正导致 NDVI 系统性偏低","先执行 rs:atmospheric_correction"),
    ],
),
"rs:evi": E(
    "增强型植被指数 EVI，在高生物量区比 NDVI 饱和更慢，并引入蓝波段校正大气与土壤背景。",
    ["森林","密集农田"],
    ["高生物量区植被监测","森林蓄积量相关研究"],
    ["EVI","饱和效应","土壤背景校正"],
    ["植物遥感"],
    "在密林区比较 NDVI 与 EVI 的饱和差异。",
    [("BAND_ROLE_UNRESOLVED","缺少 nir/red/blue 波段角色","补齐三个波段的角色标注或显式波段号")],
),
"rs:savi": E(
    "土壤调节植被指数 SAVI，通过 L 系数降低裸土背景对植被指数的影响，适合低覆盖度植被区。",
    ["干旱半干旱植被","稀疏草地","裸土混合区"],
    ["干旱区植被监测","低覆盖度植被估测"],
    ["SAVI","土壤线","背景调节"],
    ["植物遥感"],
    "在荒漠草原区比较 NDVI 与 SAVI 对稀疏植被的敏感度。",
    [("BAND_ROLE_UNRESOLVED","缺少 nir/red 波段角色","标注角色或显式给波段号")],
),
"rs:ndwi": E(
    "归一化水体指数 NDWI = (Green-NIR)/(Green+NIR)，用于地表水体提取与判读。",
    ["水体","湿地","河流","湖泊"],
    ["水体范围制图","洪涝监测的输入特征"],
    ["NDWI","水体指数"],
    ["遥感数字图像处理"],
    "提取丰水期与枯水期湖泊范围并计算面积变化。",
    [("BAND_ROLE_UNRESOLVED","缺少 green/nir 波段角色","标注角色或显式给波段号")],
),
"rs:mndwi": E(
    "改进型归一化水体指数 MNDWI = (Green-SWIR)/(Green+SWIR)，对城镇背景中的水体更稳健。",
    ["水体","城市水体","湿地"],
    ["城市水体提取","细小水体识别"],
    ["MNDWI","短波红外"],
    ["遥感数字图像处理"],
    "在城市区比较 NDWI 与 MNDWI 的水体提取精度。",
    [("BAND_ROLE_UNRESOLVED","缺少 green/swir 波段角色","标注角色或显式给波段号")],
),
"rs:ndbi": E(
    "归一化建筑指数 NDBI = (SWIR-NIR)/(SWIR+NIR)，突出不透水面与建筑信息。",
    ["城市","不透水面"],
    ["城市扩张监测","不透水面制图"],
    ["NDBI","不透水面"],
    ["城市遥感"],
    "结合 NDVI 与 MNDWI 做三指数约束的城市建成区提取。",
    [("BAND_ROLE_UNRESOLVED","缺少 swir/nir 波段角色","标注角色或显式给波段号")],
),
"rs:band_ratio": E(
    "通用波段比值运算：任选两个波段做比值，突出吸收特征与波段差异。",
    ["植被","矿物","水体"],
    ["矿物吸收特征增强","教学演示比值运算"],
    ["波段比值","光谱特征"],
    ["遥感数字图像处理"],
    "用 Landsat band5/band4 比值复现简单植被指数并讨论其与 NDVI 的关系。",
    [("BAND_ROLE_UNRESOLVED","波段号越界或未指定","确认波段序号在影像波段数范围内")],
),
"rs:band_math": E(
    "任意波段代数表达式计算器：以表达式形式组合多个波段做加减乘除与函数运算。",
    ["任意地物"],
    ["自定义指数构建","教学演示波段运算"],
    ["波段代数","表达式求值"],
    ["遥感数字图像处理"],
    "用 band_math 表达式实现 NBR = (NIR-SWIR2)/(NIR+SWIR2) 并用于火烧迹地分析。",
    [
        ("INVALID_PARAMETER","表达式语法错误或引用了不存在的波段","检查表达式变量名与波段列表是否一致"),
        ("EXECUTION_FAILED","表达式除零产生异常值","在表达式中加入分母下限保护或后处理过滤"),
    ],
),
"rs:spectral_derivative": E(
    "光谱导数运算：沿波段维计算一阶/二阶导数，突出红边等吸收特征细节，面向高光谱与多光谱精细分析。",
    ["植被","矿物","水体"],
    ["红边位置分析","作物胁迫探测"],
    ["光谱导数","红边","吸收特征"],
    ["高光谱遥感"],
    "对作物高光谱曲线求一阶导数并定位红边位置随生育期的移动。",
    [("NOT_SUPPORTED","波段数过少无法求导","光谱波段数需满足导数阶数要求")],
),
"rs:extract_bands": E(
    "从多波段影像中抽取指定波段子集，重排为新的影像，是特征筛选与带宽压缩的基础操作。",
    ["任意地物"],
    ["制作指数计算所需的最小波段集","多源影像波段统一"],
    ["波段选择","特征子集"],
    ["遥感数字图像处理"],
    "从 Sentinel-2 13 波段中抽取 B02/B03/B04/B08 做后续 NDVI 生产。",
    [("INVALID_PARAMETER","波段序号越界或重复","检查 bands 列表都在 1..N 且无重复")],
),
"rs:pca": E(
    "主成分分析（PCA/K-L 变换）：把相关波段压缩为按方差排序的互不相关主成分，用于降维、去相关与信息浓缩。",
    ["任意地物"],
    ["多波段数据压缩","分类前特征降维","变化检测（PC 差异法）的输入"],
    ["主成分分析","K-L 变换","降维"],
    ["遥感数字图像处理"],
    "对 6 波段影像做 PCA，统计各主成分方差贡献并解释 PC1 的地物含义。",
    [("INSUFFICIENT_MEMORY","超大影像全量协方差计算内存超限","改用空间子区估计统计量，或先分幅处理")],
),
"rs:endmember_analysis": E(
    "端元集合分析：按光谱角聚类把端元集压缩为非冗余代表，输出 SAM 角度矩阵，并可投影到传感器波段网格，生成带溯源的光谱表。",
    ["矿物蚀变带","植被-土壤-水体混合区"],
    ["端元集精简与冗余剔除","光谱库构建与比对"],
    ["端元","光谱角制图（SAM）","光谱表溯源","传感器波段响应"],
    ["高光谱遥感","矿物光谱"],
    "对 PPI 提取的端元集执行 SAM 聚类压缩，比较压缩前后解混丰度图的差异，并解释投影到传感器波段网格的意义。",
    [
        ("DATASET_NOT_FOUND","endmembersRef 指向的端元表文件不存在","确认 endmembersRef 路径（如上游 rs:endmember_extraction 的 endmembersOut）"),
        ("INVALID_PARAMETER","endmembersRef 不是合法的 exp-rs:spectral-table（行含非有限值或零范数、行宽与 bandCount 不一致），或输入行数超过 512 行的归并上限","重新生成合法端元表，或先筛选/合并到 512 行以内"),
        ("INVALID_PARAMETER","ppiCounts 长度与表行数不符或含负值、angleMatrix/requireFullCoverage 非布尔、缩减后行数超过 64 仍请求角度矩阵","按输入表行数对齐 ppiCounts，修正布尔参数，或在 64 行以内再请求角度矩阵"),
        ("WAVELENGTH_INCOMPATIBLE","传感器投影失败：输入表缺波长元数据、sensor id 未在 data/spectral/sensors.json 注册或未声明波段、端元波长覆盖不足且 requireFullCoverage 被开启","为端元表补齐波长元数据、使用已注册的 sensor id，或关闭 requireFullCoverage 并接受未覆盖波段为 NaN"),
    ],
    prereqs=["Input must be an exp-rs:spectral-table with finite, non-zero endmember rows."],
    notes="输入为端元光谱表（exp-rs:spectral-table）。",
    limitations_extra=["Reduction caps at 512 input rows; the angle matrix embed caps at 64 rows (payload bound).","Projection reflects the reduced NATIVE-space set; angles change under resampling by design."],
),
"rs:library_select": E(
    "光谱库检索与子集：按材料或波长窗口筛选经验库条目，可投影到传感器波段网格。",
    ["矿物/材料样区"],
    ["光谱库构建","端元筛选"],
    ["光谱库","SAM 匹配"],
    ["高光谱遥感"],
    "从光谱库中筛选研究区端元并投影到传感器波段。",
    [
        ("INVALID_PARAMETER","libraryPath 缺失或格式非法","提供 data/spectral 格式的已验证光谱库"),
    ],
    prereqs=["The source library must pass strict validation (loadValidated); sensor projection needs entries with wavelength grids."],
    limitations_extra=["Near-duplicate detection reports pairs below the SAM threshold; it never removes entries by itself."],
),
"rs:mnf_inverse": E(
    "MNF 逆变换：由 MNF 分量重建原始波段空间，支持噪声分量置零后的去噪重建。",
    ["任意光学场景"],
    ["MNF 去噪","分量空间分析回写波段空间"],
    ["MNF","逆变换","噪声分离"],
    ["高光谱遥感"],
    "将噪声分量置零后逆变换，对比去噪前后的光谱曲线。",
    [
        ("INVALID_PARAMETER","输入缺少 MNF 变换元数据","先运行 rs:mnf 并保留其统计 sidecar"),
    ],
    prereqs=["Requires the transform artifact written by rs:mnf (transformOut); the model is digest-verified on load."],
    limitations_extra=["Component subsets are a documented approximation: the dropped components' contribution is reported via errorOut / reconstructionError, never silently ignored."],
),
"rs:sparse_unmixing": E(
    "稀疏解混（L1 + 非负 FISTA）：在（可超完备的）端元字典上估计每像元稀疏丰度，支持端元数多于波段数的过完备字典。",
    ["矿物丰度制图区","植被-土壤-不透水面混合区"],
    ["过完备光谱库解混","丰度图生产"],
    ["稀疏解混","L1 正则","FISTA 迭代","丰度","过完备字典"],
    ["高光谱遥感"],
    "调节 lambda 与容差观察丰度稀疏性与收敛行为，并解释 sum-to-one 作为软约束（惩罚项）而非硬约束的含义。",
    [
        ("DATASET_NOT_FOUND","输入多波段栅格文件不存在或无法用 GDAL 打开","确认 input 路径存在且为可读栅格（必要时先转换格式）"),
        ("INVALID_PARAMETER","必填参数 input/output 缺失，解混参数越界（lambda/sumToOnePenalty 为负、tolerance<=0、maxIterations<1），端元字典（endmembers/endmembersRef/libraryPath）未提供或同时提供多种，或端元波段数与影像波段数不一致且任一侧无波长元数据","补齐必填参数、把解混参数调到合法范围，只通过一种形式提供字典，并使端元波段数与影像一致或补齐波长元数据"),
        ("WAVELENGTH_INCOMPATIBLE","端元字典与输入影像的波长范围不重叠，或所选输入波段落在端元波长覆盖之外","选择落在端元覆盖范围内的输入波段，或提供波长范围匹配的字典"),
        ("NOT_SUPPORTED","字典构建被拒绝：两原子光谱角小于 collinearAngleDegrees（近共线）、端元为零向量或含非有限值、原子数超过 2048、Gram 矩阵退化","删除重复或近共线端元、调高 collinearAngleDegrees（或置 0 显式关闭守卫），并检查端元有限且非零"),
    ],
    prereqs=["Atoms must use the same band order and units as the input raster."],
    notes="端元字典可多于波段数（过完备），lambda 控制稀疏度。",
    limitations_extra=["Sum-to-one is a penalty (like the FCLS solver), not a hard constraint; report mean |sum-1| via sumToOnePenalty QA if needed.","Near-duplicate atoms (below collinearAngleDegrees) refuse: an L1 split across near-identical atoms is not interpretable."],
),
"rs:spectral_band_select": E(
    "按索引或波长范围选择/剔除波段（坏波段剔除与子集提取）。",
    ["任意光学场景"],
    ["坏波段剔除","波段子集"],
    ["坏波段","波长选择"],
    ["高光谱遥感"],
    "剔除水汽吸收波段后重跑分类对比精度。",
    [
        ("INVALID_PARAMETER","波段索引越界或波长窗口为空","检查波段数与波长范围"),
    ],
    prereqs=["wavelengthMin/Max and excludeRanges need WAVELENGTH band metadata; the explicit 'bands' mode does not."],
    limitations_extra=["Band selection renumbers bands; wavelength metadata of kept bands is preserved and normalized to nm."],
),
"rs:spectral_similarity": E(
    "SID-SAM 混合光谱相似度：把光谱角（形状）与信息散度（分布）融合为单一有界相似度，将每像元标注到最相似的参考光谱。",
    ["矿物/植被光谱匹配区"],
    ["参考光谱逐像元标注","光谱库比对分类"],
    ["光谱信息散度（SID）","光谱角（SAM）","混合相似度度量"],
    ["高光谱遥感"],
    "调整 SID-SAM 混合形式观察标注变化，并解释负值波段/零范数光谱输出 NaN（未标注）而非强行归类的设计。",
    [
        ("DATASET_NOT_FOUND","输入多波段栅格文件不存在或无法用 GDAL 打开","确认 input 路径存在且为可读栅格"),
        ("INVALID_PARAMETER","必填参数 input/output 缺失，form 取值不在 product_normalized/classic_tan 之内，参考光谱（refs/refsRef/libraryPath）未提供或同时提供多种，或参考波段数与影像波段数不一致且任一侧无波长元数据","补齐必填参数、只通过一种形式提供参考光谱，并使参考波段数与影像一致或补齐波长元数据"),
        ("INVALID_RADIOMETRY","参考光谱为 DN/辐亮度等非反射率量纲或含负波段，SID 的概率分布假设不成立，这些像元只能留空（NaN 分数）而不被强行归类","先做辐射定标与大气校正，提供反射率量纲、非负的参考光谱"),
        ("WAVELENGTH_INCOMPATIBLE","参考光谱与输入影像的波长范围不重叠，或所选输入波段超出参考光谱波长覆盖","选择落在参考覆盖范围内的输入波段，或提供波长匹配的参考光谱"),
    ],
    prereqs=["References must be reflectance-like (non-negative) on the same band grid as the input."],
    notes="参考光谱需为同网格、反射率域的非负光谱。",
    limitations_extra=["Spectra with negative bands or zero norm are unlabelled (NaN score), never forced into a class.","Pixels whose spectrum carries a declared NoData sentinel are unlabelled; the first declared finite sentinel on the used bands is honoured (-9999 when none is declared)."],
),
}

# --- 雷达 SAR ---------------------------------------------------------------
SAR = {
"rs:sar_backscatter": E(
    "SAR 后向散射状态转换：在已定标强度数据上于 sigma0/gamma0/beta0 辐射状态及线性功率/dB 之间转换；不支持 DN 或 SLC 复数据。",
    ["任意地物（SAR）"],
    ["SAR 定量分析入口","土壤水分与作物监测的输入"],
    ["后向散射","sigma0","gamma0"],
    ["微波遥感"],
    "对 Sentinel-1 GRD 计算 gamma0 并比较农田与水体的散射差异。",
    [
        ("POLARIZATION_MISMATCH","请求的极化通道在数据中不存在","确认数据含 VV/VH 通道或改用存在的极化"),
        ("INVALID_RADIOMETRY","输入未定标导致 sigma0 量纲错误","先用 rs:sar_calibrate 完成辐射定标"),
    ],
),
"rs:sar_calibrate": E(
    "SAR 辐射定标：把 SAR L1 数据的 DN 转换为 sigma0 后向散射系数（linear power 或 dB）。",
    ["任意地物（SAR）"],
    ["SAR 处理链第一步","多景 SAR 数据辐射统一"],
    ["SAR 定标","雷达截面"],
    ["微波遥感"],
    "定标两景不同日期 Sentinel-1 数据并比较水田后向散射的季节差异。",
    [("CALIBRATION_MISMATCH","定标参数（LUT）缺失或与产品不匹配","使用官方 LUT 或确认产品类型参数正确")],
),
"rs:sar_change": E(
    "SAR 双时相变化检测：比较两景配准 SAR 影像的后向散射幅度差异，探测地表变化（洪涝、倒伏、滑坡引起的幅度变化等；不含 InSAR 相位）。",
    ["水体","农田","建成区（SAR）"],
    ["洪涝范围快速制图","农作物倒伏监测"],
    ["SAR 变化检测","后向散射差异"],
    ["微波遥感"],
    "对洪水前后两景 Sentinel-1 计算比值变化图并提取淹没区。",
    [
        ("GRID_MISMATCH","两期影像网格不一致","先用 rs:align 或 rs:sar_geocode 配准到同一网格"),
        ("TIME_ORDER_INVALID","before/after 时相顺序颠倒","确认 before 早于 after"),
    ],
    prereqs=["两期 SAR 影像须同极化、同网格；建议先 rs:sar_speckle 滤波。"],
    grid=True
),
"rs:sar_dualpol_features": E(
    "双极化特征提取：从 VV/VH 双通道计算比值、极化分解量等特征，服务作物分类与地表类型识别。",
    ["农田","植被（SAR）"],
    ["雷达植被指数生产","SAR 分类特征工程"],
    ["极化比","双极化分解"],
    ["微波遥感"],
    "计算 VH/VV 比值图并分析其在水稻生育期中的变化。",
    [("POLARIZATION_MISMATCH","数据缺少双极化通道之一","确认输入包含 VV 与 VH 两个通道")],
),
"rs:sar_geocode": E(
    "SAR 地理编码（Range-Doppler 正射校正）：把 SAR 影像从斜距/地距坐标系重投影到地图坐标系，并做地形辐射校正。",
    ["任意地物（SAR）"],
    ["SAR 与光学数据联合分析前的正射化","多时相 SAR 叠加"],
    ["Range-Doppler","正射校正","地理编码"],
    ["微波遥感"],
    "用 SRTM DEM 对 Sentinel-1 GRD 做地理编码并检查几何精度。",
    [
        ("DATASET_NOT_FOUND","缺少 DEM 数据","提供 DEM 路径或先准备研究区 DEM"),
        ("CRS_MISMATCH","目标 CRS 参数非法","指定合法的 EPSG 或 WKT 目标坐标系"),
    ],
    prereqs=["需要覆盖研究区的 DEM；与光学联合分析时统一到同一 CRS。"],
),
"rs:sar_ratio": E(
    "SAR 双通道或多时相比值运算：突出散射机制差异，常用于水体/植被/建筑判别。",
    ["水体","植被（SAR）"],
    ["快速 SAR 判别图生产","教学演示散射机制差异"],
    ["通道比值","散射机制"],
    ["微波遥感"],
    "生成 VV/VH 比值图并解释镜面、体散射与二面角区域的取值差异。",
    [("POLARIZATION_MISMATCH","通道缺失或极化不一致","确认两通道均存在且同为定标后数据")],
),
"rs:sar_speckle": E(
    "SAR 斑点噪声抑制：提供 Refine-Lee 等自适应滤波，保持边缘的同时压制相干斑点。",
    ["任意地物（SAR）"],
    ["SAR 变化检测与分类前的必要滤波","图斑边界保持的平滑处理"],
    ["相干斑点","自适应滤波","Refine-Lee"],
    ["微波遥感"],
    "比较 3x3 与 7x7 Refine-Lee 滤波对田块边缘保持的效果。",
    [("INVALID_PARAMETER","滤波窗口过小或过大","窗口取 3–11 的奇数")],
),
"rs:sar_temporal_stats": E(
    "SAR 时序统计：对多期定标后 SAR 影像按像元统计均值/方差/分位数等，刻画散射时序特征。",
    ["农田","水体（SAR）"],
    ["作物物候的雷达表达","永久散射体预筛选"],
    ["时序统计","后向散射时序"],
    ["微波遥感"],
    "对全年 12 期 Sentinel-1 计算均值与标准差，区分稳定水体与波动农田。",
    [("GRID_MISMATCH","多期影像网格不一致","逐期 rs:sar_geocode + rs:align 后再做时序统计")],
    prereqs=["所有输入须定标并配准到同一网格。"],
),
"rs:sar_terrain_correction": E(
    "SAR 地形校正：消除坡度坡向对后向散射的几何畸变（叠掩/阴影/透视收缩的辐射影响）。",
    ["山地（SAR）"],
    ["山区 SAR 定量分析","SAR 与光学联合制图"],
    ["地形辐射校正","局部入射角"],
    ["微波遥感"],
    "在山区比较地形校正前后 gamma0 的坡向依赖性。",
    [("DATASET_NOT_FOUND","缺少 DEM","提供与研究区匹配的 DEM")],
    prereqs=["需要 DEM；建议在 rs:sar_geocode 之后执行。"],
),
"rs:sar_terrain_flatten": E(
    "SAR 地形辐射平坦化（Gamma Flat / terrain flattening）：以实际散射面积归一化后向散射，使山地 gamma0 接近真实地表。",
    ["山地植被（SAR）"],
    ["山区森林制图","大区域 SAR 时序生产的标准步骤"],
    ["地形平坦化","实际散射面积"],
    ["微波遥感"],
    "对山区 Sentinel-1 执行 terrain flattening 并评估坡面gamma0的稳定性。",
    [("DATASET_NOT_FOUND","缺少 DEM","提供 DEM 后重试")],
    prereqs=["需要 DEM；在定标（rs:sar_calibrate）之后执行。"],
),
"rs:sar_terrain_masks": E(
    "SAR 地形掩膜生成：基于 DEM 与雷达几何把像元标记为叠掩/阴影/Normal（不区分透视收缩），供后续分析剔除不可靠像元。",
    ["山地（SAR）"],
    ["山区 SAR 数据质量评估","时序 SAR 像元可靠性筛选"],
    ["雷达阴影","叠掩","几何畸变"],
    ["微波遥感"],
    "生成山区雷达阴影掩膜并统计不可信像元比例。",
    [("DATASET_NOT_FOUND","缺少 DEM 或入射角信息","提供 DEM 与轨道入射角参数")],
),
"rs:sar_texture": E(
    "SAR 纹理特征提取：基于 GLCM 等计算方差/对比度/熵等纹理量，补充后向散射之外的地表信息。",
    ["城市","农田","森林（SAR）"],
    ["SAR 分类特征增强","建筑区提取"],
    ["GLCM","纹理特征"],
    ["微波遥感"],
    "提取 8 邻域 GLCM 对比度与熵，评估其对城中村边界的刻画能力。",
    [
        ("INVALID_PARAMETER","窗口或位移参数非法","窗口取奇数且大于 1"),
        ("INSUFFICIENT_MEMORY","超大影像 GLCM 全图计算内存超限","分幅处理或减小窗口"),
    ],
),
"rs:sar_coregister_local": E(
    "SAR 局部配准：在同网格复 SLC 对上估计 patch NCC 偏移场（抛物线亚像元精化+中值滤波），把从景重采样到主景网格，输出偏移场与全局平移。",
    ["InSAR 试验区"],
    ["主从 SLC 局部配准","形变链前置几何对齐"],
    ["NCC 偏移场","抛物线亚像元精化","中值滤波","主从重采样"],
    ["微波遥感","InSAR"],
    "对同网格 SLC 对执行局部配准，检查偏移场与滤波后的全局平移输出，并解释亚像元精化对配准精度的贡献。",
    [
        ("COMPLEX_BANDS_REQUIRED","master 或 slave 的指定波段不是复数（CFloat32）SLC 波段","输入复 SLC 数据或校正 masterBand/slaveBand 波段号"),
        ("GRID_MISMATCH","master 与 slave 不共享 CRS、分辨率、原点与范围，或两景栅格尺寸不同","先对齐为同网格 SLC 对（或换用可以外部对齐的产品）"),
        ("INSUFFICIENT_MEMORY","两景复平面物化超过 2 GiB 预算（约 48 字节/像素）","缩小 AOI 后重试"),
        ("COREGISTRATION_FAILED","置信 patch 少于 3 个——两景去相关严重，或 searchRadius 小于真实配准偏差","增大 searchRadius/patchSize，或检查两景相关性"),
    ],
    prereqs=["Same-grid complex SLC pair (rs:sar_coregister preflight semantics apply)."],
    notes="要求同网格复 SLC 对。",
    limitations_extra=["Translation-field model: no affine/polynomial warp and no DEM-based refinement; strong range ramps need a lattice finer than the ramp scale.","Both planes are materialized behind a 2 GiB gate (MEMORY_BUDGET_EXCEEDED beyond — use a smaller AOI)."],
),
"rs:sar_coregister": E(
    "SAR 配准精化：对同网格复 SLC 对做幅度域 patch 归一化互相关（抛物线亚像元精化+中位数稳健估计），估计全局平移并双线性复采样从景。",
    ["任意地物（SAR）"],
    ["InSAR 前置配准"],
    ["影像配准","互相关"],
    ["微波遥感"],
    "对人工平移的合成 SLC 对估计平移量并验证恢复精度（亚像元级）。",
    [
        ("EXECUTION_FAILED","置信 patch 少于 3 个","增大 searchRadius 或检查两景是否相关"),
        ("INSUFFICIENT_MEMORY","平面超出预算","缩小 AOI"),
    ],
    prereqs=["Two complex (CFloat32) SLC rasters on the same grid; granular misalignment within the search radius.","两景复 SLC 必须已粗配准到同一网格，残余偏移在 searchRadius 内。"],
    limitations_extra=["Global translation model only — no affine/polynomial warp, no DEM-based or range-Doppler coregistration.","Full planes are materialized behind a 4 GiB budget (MEMORY_BUDGET_EXCEEDED beyond).","仅全局平移模型——不含仿射/多项式/DEM 配准；整平面材料化受 4 GiB 预算约束。"],
),
"rs:sar_displacement": E(
    "InSAR 形变：把解缠相位按 d_los = −λ·φ/(4π) 转换为视线向形变（米），附带 Itoh 不连续率诊断（输入疑似仍为缠绕相位时告警）。",
    ["城市（SAR）","农田","矿区"],
    ["地表形变定量制图"],
    ["形变测量","相位-位移转换"],
    ["微波遥感"],
    "对已知形变梯度的合成解缠相位验证位移幅值与符号约定（正值朝向传感器）。",
    [
        ("INVALID_PARAMETER","波长未声明","传 wavelengthUm（如 Sentinel-1 为 56235）或声明场景元数据"),
    ],
    prereqs=["Unwrapped phase (rs:sar_unwrap or an external provider); declared or explicit radar wavelength.","输入必须是解缠相位；雷达波长通过 wavelengthUm 参数或场景 SICNU_SAR_WAVELENGTH_UM 声明。"],
    limitations_extra=["Sign convention: positive d_los = motion TOWARD the sensor.","Cannot reliably distinguish wrapped from unwrapped input; the Itoh discontinuity ratio is reported for the caller to judge.","算子无法从数据可靠区分缠绕/解缠——Itoh 不连续率仅供参考告警，判定权在调用方。"],
),
"rs:sar_interferogram": E(
    "InSAR 干涉图：对同网格配准的复 SLC 对生成 s1·conj(s2) 干涉复栅格（缠绕相位+幅度）与窗口相干性质量层，可选稳健平地多项式去除。",
    ["任意地物（SAR）"],
    ["形变监测入口","地表变化检测"],
    ["干涉测量","相干性"],
    ["微波遥感"],
    "对合成 SLC 对生成干涉图并解释相干性从 1（完全相干）到 0（失相干）的物理含义。",
    [
        ("GRID_MISMATCH","主/从景网格不一致","先用 rs:sar_coregister 或外部配准对齐"),
        ("COMPLEX_BANDS_REQUIRED","输入不是复波段","提供复 SLC 产品"),
    ],
    prereqs=["Co-registered complex (CFloat32) SLC pair on the SAME grid (CRS, resolution, origin, extent); use rs:sar_coregister first when the scenes are misaligned.","主/从景必须为 CFloat32 复 SLC 且位于同一网格（CRS/分辨率/原点/范围一致）。"],
    limitations_extra=["Same-grid contract — no hidden resampling.","flattenRamp is a low-order polynomial approximation of the flat-earth phase, not DEM/orbit-based topographic removal.","flattenRamp 是低阶多项式平地近似，不是基于 DEM/轨道的地形相位去除。","不包含大气校正、PSI/SBAS 时序分析——超出基础链的请求不属于本算子能力。"],
),
"rs:sar_network_inversion": E(
    "InSAR 网络反演：小基线线性反演，从连通成对网络的逐对解缠视线向位移栅格求解各历元位移与线性速度场，附拟合 RMS 与缺失数据质量账。",
    ["城市/矿区/滑坡等形变监测区"],
    ["小基线时序反演","线性速度场生产"],
    ["小基线集（SBAS）","网络反演","历元位移","线性速度场","拟合 RMS"],
    ["InSAR","形变测量"],
    "对解缠位移网络执行小基线反演，读取各历元位移与线性速度场，并结合拟合 RMS 与缺失数据质量账评估结果可靠性。",
    [
        ("NETWORK_INVERSION_RANK_DEFICIENT","pair/epoch 契约无效（每对 master 索引未大于 slave、计数不一致或权重 ≤ 0），或某缺失模式的历元方程组秩亏","校正 pairs 的 [masterEpoch, slaveEpoch]（注意其索引方向与 rs:sar_pair_network 输出相反）并保证权重 > 0"),
        ("NETWORK_INVERSION_PATTERN_BLOWUP","互异缺失数据模式数超过 maxPatterns 缓存上限","改用 maskStrategy=intersect，或在确认代价后调大 maxPatterns"),
        ("NETWORK_INVERSION_PAIR_LIMIT","输入位移栅格（成对数）超过 64 对的模式掩码上限","拆分网络分批反演"),
        ("NETWORK_INVERSION_EPOCH_LIMIT","epoch 数超过 200 上限","减少历元数（合并或裁剪场景）后重试"),
    ],
    prereqs=["Connected pair network (rs:sar_pair_network) and per-pair unwrapped displacement rasters on one grid."],
    notes="输入为连通成对网络的逐对解缠视线向位移栅格。",
    limitations_extra=["LINEAR small-baseline model: atmospheric phase stays in the epoch displacements — NOT PSI (no PS selection, no APS separation).","Bounded scale: 64 pairs (pattern-mask bound), 200 epochs, 128 missing-data patterns (typed refusals beyond)."],
),
"rs:sar_pair_network": E(
    "InSAR 成对网络：在重处理前按时间/垂直基线约束从场景真值栈（轨道、波长、采集时刻）筛选干涉对并构建连通性网络，fail-closed 类型化拒绝。",
    ["任意 SAR 台栈规划场景"],
    ["干涉对筛选","重处理前的网络构建"],
    ["时间基线","垂直基线","连通性网络","fail-closed 类型化拒绝"],
    ["InSAR"],
    "给定基线约束从场景栈生成干涉对网络，并故意引入缺失轨道元数据验证类型化拒绝路径。",
    [
        ("SCENE_TRUTH_INVALID","任一场景真值缺失或非法（缺 acquisitionUtc/wavelengthUm），或场景数超过 512、可用对超过 65536、referenceIdx 越界","补齐各场景的采集时刻、波长与轨道状态，并裁剪网络规模"),
        ("ORBIT_SEGMENT_INVALID","轨道状态段无效（少于 2 个状态、时间非严格升序有限或速度退化）","按 SICNU_SAR_ORBIT_STATES 语法修复该场景的轨道串"),
        ("WAVELENGTH_INCOMPATIBLE","某场景波长与参考场景波长相对偏差超过 1e-9","统一全栈为同一雷达波长（µm）"),
        ("PAIR_GRAPH_DISCONNECTED","约束过滤后图为空，或滤波后的图有多个连通分量且未设 allowDisconnected","放宽 maxTemporalDays 或垂直基线约束，或设 allowDisconnected=true 取分量图做 QA"),
    ],
    prereqs=["Scene truth stack: orbit states + acquisition UTC + one common wavelength."],
    notes="基于场景真值栈（轨道、波长、采集时刻）按时间/垂直基线约束筛选。",
    limitations_extra=["Screening B⊥ is evaluated at each master's orbit mid-time nadir — a graph metric, not a per-pixel baseline product.","Bounded scale: 512 scenes, 65536 pairs (typed refusals beyond)."],
),
"rs:sar_phase_filter": E(
    "InSAR 相位滤波：对复干涉图做 Goldstein-Werner 空间自适应滤波，抑制相位噪声，输出单位相量复栅格。",
    ["任意地物（SAR）"],
    ["形变监测链路中间步骤"],
    ["相位滤波","Goldstein-Werner"],
    ["微波遥感"],
    "对比滤波前后干涉图条纹清晰度，理解 α 参数对平滑强度的影响。",
    [
        ("COMPLEX_BANDS_REQUIRED","输入不是复波段","提供复干涉图"),
    ],
    prereqs=["Complex interferogram from rs:sar_interferogram.","输入应为 rs:sar_interferogram 输出的复干涉图。"],
    limitations_extra=["Spatial Goldstein-Werner form; the output is a UNIT phasor (magnitude information is deliberately dropped — the filter is defined on phase).","输出为单位相量（模长被有意归一）——滤波定义在相位上，幅度信息不保留。"],
),
"rs:sar_polsar_decompose": E(
    "全极化分解：从 HH/HV/VV 复散射通道提取 Pauli 分量、H/A/α 熵-各向异性-平均散射角、Freeman-Durden 三分量或 Yamaguchi 四分量功率，刻画地表散射机制。",
    ["农田","森林","城市（SAR）"],
    ["机制识别与分类输入","地表覆盖制图"],
    ["极化分解","Pauli 基","散射熵"],
    ["微波遥感"],
    "对全极化数据做 Freeman-Durden 分解，区分表面散射（裸土/水面）与体散射（植被）主导区。",
    [
        ("POLARIZATION_MISMATCH","输入缺 HH/HV/VV 复通道或声明不完整","确认数据为全极化复产品，或在元数据/参数中声明通道"),
        ("COMPLEX_BANDS_REQUIRED","指定波段不是 CFloat32","使用复 SLC 产品或改用 detected 域算子"),
    ],
    prereqs=["Complex CFloat32 HH/HV/VV (reciprocal) channels from a full-pol SLC product; calibrated scattering amplitudes.","必须为 CFloat32 复 HH/HV/VV 全极化通道；dual-pol/detected 输入被拒绝（POLARIZATION_MISMATCH）。"],
    limitations_extra=["Dual-pol detected inputs are refused — no quad-pol approximation from dual-pol data.","Single-look ensembles are rank 1: H is identically 0 and anisotropy is NaN — use windowSize > 1 for H/A/alpha.","Freeman-Durden/Yamaguchi powers may clamp negative residuals to 0 (documented SPAN break near the noise floor).","Cost is O(windowSize^2) per pixel: windowSize=101 is a deliberately expensive ensemble — use the smallest window that decorrelates the speckle.","单视集合秩为 1：H 恒为 0、anisotropy 为 NaN——用 windowSize>1 的窗口平均获得有效 H/A/α，代价是有效分辨率下降。","Freeman-Durden/Yamaguchi 负残差被钳制为 0（噪声底附近 SPAN 不严格守恒）。"],
),
"rs:sar_remove_topographic_phase": E(
    "InSAR 地形相位剔除：用两景轨道的逐像素严格距离差几何，从复干涉图中移除 DEM/轨道地形相位，留下形变与大气相位。",
    ["起伏地形的形变监测区"],
    ["地形相位剔除","形变/大气相位分离前置步骤"],
    ["地形相位","距离差几何","DEM","残余相位"],
    ["InSAR"],
    "对复干涉图执行地形相位剔除，比较剔除前后的相位结构并解释残余相位的可能来源。",
    [
        ("TOPO_PHASE_METADATA_MISSING","master/slave 轨道状态串无法解析，或雷达波长既无 wavelengthUm 参数也无 SICNU_SAR_WAVELENGTH_UM 元数据","按 SICNU_SAR_ORBIT_STATES 语法补两景轨道状态，并传 wavelengthUm 或在干涉图上声明波长元数据"),
        ("COMPLEX_BANDS_REQUIRED","干涉图的指定 band 不是复（CFloat32）波段","输入复干涉图或校正 band 波段号"),
        ("DEM_CRS_MISMATCH","DEM 与干涉图 CRS 不一致（算子不执行隐式重投影）","先把 DEM 重投影到干涉图 CRS/网格再执行"),
        ("DEM_EXTENT_INSUFFICIENT","DEM 范围未完整覆盖干涉图像元中心所在范围","扩大 DEM 覆盖范围，或裁剪干涉图 AOI 到 DEM 范围内"),
    ],
    prereqs=["Complex interferogram; DEM above the WGS84 ellipsoid in the interferogram CRS; both scene orbit state vectors; radar wavelength."],
    notes="需要 DEM 与两景轨道的逐像素严格距离差几何。",
    limitations_extra=["North-up axis-aligned grids only; DEM must share the interferogram CRS and cover it (warp/clip otherwise).","Height sensitivity degenerates near zero B⊥ — the removal is exact for the given DEM, but pairs without perpendicular baseline carry no height signal to remove."],
),
"rs:sar_temporal_events": E(
    "SAR 时序事件定年：对多期定标 SAR 影像按像元检测相对中位数基线的超阈值变化，输出事件标志/首末事件/持续天数等，全部带真实获取日期语义（ISO 8601 声明）。",
    ["农田","水体（SAR）"],
    ["作物物候的雷达表达","洪水/倒伏事件定年"],
    ["时序变化检测","事件定年"],
    ["微波遥感"],
    "用不规则重访（12 天/6 天混合）的时序定位农田淹没或倒伏发生日期，理解不规则间隔按实际天数计算。",
    [
        ("ACQUISITION_DATES_MISSING","景无日期声明且未给 dates 参数","提供 dates 数组或为每景写 SICNU_SAR_ACQUISITION_UTC"),
        ("DATES_NOT_ASCENDING","日期非严格递增","按时间排序场景与日期数组"),
    ],
    prereqs=["Scenes co-registered on an identical grid; acquisition dates via the dates parameter or per-scene SICNU_SAR_ACQUISITION_UTC metadata (missing dates are refused — no index-only products).","Calibrate scenes first (rs:sar_calibrate).","每景必须有获取日期（dates 参数或 SICNU_SAR_ACQUISITION_UTC 元数据，严格递增）——缺日期类型化拒绝，不产出无语义索引。"],
    limitations_extra=["Incoherent amplitude analysis only — no interferometric phase.","Dates must be UTC ISO 8601 and strictly ascending.","Pixels under minValid observations are NaN everywhere except valid_count.","非相干幅度分析；不规则间隔是常态（所有时间量按实际天数偏移）。"],
),
"rs:sar_unwrap": E(
    "InSAR 相位解缠：内建参考实现（质量引导洪泛、确定性），从缠绕相位恢复绝对相位；提供外部 provider 接口（未注册名称类型化拒绝，绝不静默替代）。",
    ["任意地物（SAR）"],
    ["形变定量前处理"],
    ["相位解缠","Itoh 条件"],
    ["微波遥感"],
    "在合成相位坡面上验证解缠的精确性，并观察残差点密集时的 2π 跳变错误。",
    [
        ("UNWRAP_PROVIDER_UNAVAILABLE","请求未注册的外部解缠 provider","使用 builtin，或先注册对应外部工具"),
        ("INSUFFICIENT_MEMORY","栅格超出整平面预算","缩小 AOI 或使用外部 provider"),
    ],
    prereqs=["Complex interferogram (ideally filtered via rs:sar_phase_filter); optional coherence raster for quality guidance.","输入应为滤波后的复干涉图（rs:sar_phase_filter）；可选相干性栅格引导种子顺序。"],
    limitations_extra=["Single-scale plane unwrapping: 2 GiB plane budget (MEMORY_BUDGET_EXCEEDED beyond; use a smaller AOI).","Dense residue fields yield wrong 2π branches — no branch-cut/MCF global optimization is claimed.","参考实现不感知残差点、不做全局最优（非 SNAPHU/MCF 语义）；残差密集场会产生错误 2π 分支。","单尺度整平面解缠，2 GiB 预算（超出拒绝 MEMORY_BUDGET_EXCEEDED）——用更小 AOI 或外部 provider。"],
),

}

# --- 地形 terrain -----------------------------------------------------------
TERRAIN = {
"rs:terrain_analysis": E(
    "地形参数分析：由 DEM 计算坡度、坡向、山体阴影等地形因子，是所有地形定量化分析的入口。",
    ["山地","丘陵","河谷"],
    ["地形因子制图","滑坡/水土流失分析的基础图层"],
    ["坡度","坡向","山体阴影"],
    ["GIS 原理","地形分析"],
    "由 SRTM DEM 生成坡度、坡向与山体阴影三张图层并叠加判读。",
    [
        ("INVALID_PARAMETER","Z 因子与 DEM 垂直单位不匹配（度 vs 米）","确认 Z 因子参数与 DEM 高程单位一致"),
    ],
    prereqs=["建议使用投影坐标系（米制）的 DEM。"],
),
"rs:terrain_flow": E(
    "地形水文分析：填洼与平地解析、D8/D∞ 流向、汇流累积、河网提取（Strahler 级序）、流域划分与出口识别，服务流域建模。",
    ["流域","河谷","山地"],
    ["流域划分","河网提取","水文站选址分析"],
    ["D8 流向","D∞ 流向","汇流累积","Strahler 河流级序","流域"],
    ["GIS 原理","水文建模"],
    "从 DEM 填洼并解析平地后提取研究区主河网（含级序）并与真实水系对比。",
    [
        ("INVALID_PARAMETER","threshold 小于 1（累积计数为自包含计数）","提高 threshold 或使用默认值 50"),
        ("INVALID_PARAMETER","product=watershed 缺少 pour_points 或格式非法","以 'col,row' 分号分隔给出流域出口"),
        ("INSUFFICIENT_MEMORY","大区域高分辨率 DEM 流向计算内存超限","分幅处理、重采样降低分辨率，或在预算内提高 SICNU_TERRAIN_MAX_CELLS"),
    ],
),
"rs:terrain_landform": E(
    "地貌形态分析：多尺度地形位置指数（TPI）、Weiss 六类地貌分类与 J&S 地貌形态元（ternary pattern）分类。",
    ["山地","丘陵","河谷"],
    ["地貌形态制图","多尺度地形位置分区","坡面单元划分"],
    ["地形位置指数 TPI","多尺度分析","Weiss 地貌分类","地貌形态元 geomorphon"],
    ["GIS 原理","地貌学"],
    "用不同尺度组合对同一山区做地貌分区，讨论尺度对分类结果的影响。",
    [
        ("INVALID_PARAMETER","radii 含非正整数或超过 16 个尺度","给出 1–16 个递增的像元半径"),
        ("INVALID_PARAMETER","geomorphon 参数非法（search_radius ≤ 0、flat_thresh ≥ 90 等）","使用默认参数或检查单位（像元/度）"),
        ("INSUFFICIENT_MEMORY","多尺度 TPI/地貌形态在大 DEM 上内存超预算","减少尺度数量或提高 SICNU_TERRAIN_MAX_CELLS"),
    ],
    prereqs=["Projected (metric) DEM recommended; radii are in cells."],
    limitations_extra=[
        "Full-frame memory: peak ≈ 24 + 8·scales bytes/cell (integral images + retained per-scale TPI); capped by SICNU_TERRAIN_MAX_CELLS.",
        "Square TPI windows; geomorphon uses nearest-cell line-of-sight scans.",
        "Full-frame memory (≈ 12 bytes/cell per scale pass); capped by SICNU_TERRAIN_MAX_CELLS.",
    ],
),
"rs:terrain_solar": E(
    "太阳地形分析：按太阳轨迹（显式给出或按日期/纬度以本地太阳时生成）计算地形阴影时长分数，并生成逐时相山体阴影序列。",
    ["山地","河谷","建筑场地"],
    ["日照/阴影时长制图","场地太阳能潜力评估","山体阴影动画帧生成"],
    ["平行光线阴影","太阳轨迹","阴影时长","山体阴影"],
    ["GIS 原理","地形分析"],
    "对比冬至/夏至同一山地的阴影时长图，解释坡向对日照差异的影响。",
    [
        ("INVALID_PARAMETER","sun_track 全为夜间样本（elevation ≤ 0）或为空","提供含白天样本的轨迹，或调整生成时段"),
        ("INVALID_PARAMETER","sun_track 超过 1024 个样本","增大采样步长（step_hours）"),
        ("INSUFFICIENT_MEMORY","超大 DEM 阴影时长计算内存超预算","分幅处理或提高 SICNU_TERRAIN_MAX_CELLS"),
    ],
    prereqs=["Projected (metric) DEM recommended; cell size comes from the geotransform."],
    limitations_extra=[
        "Full-frame memory (~16 bytes/cell for shadow duration); capped by SICNU_TERRAIN_MAX_CELLS.",
        "No curvature/refraction on shadows (v1); quantized 1° azimuth sectors.",
        "Track length capped at 1024 samples.",
    ],
),
"rs:terrain_viewshed": E(
    "地形视域分析：单观察点视域与多观察点累计覆盖（环扫 R3，可选地球曲率/大气折射校正），服务通视与选址评估。",
    ["山地","城市周边","河谷"],
    ["瞭望塔/基站选址","通视与景观视线分析","多观察点覆盖评估"],
    ["视域","地平线","地球曲率与折射","累计可视度"],
    ["GIS 原理","空间分析"],
    "在山地区域为瞭望塔选址：单点视域与多塔累计覆盖对比，解释山脊遮挡。",
    [
        ("INVALID_PARAMETER","observer 位于栅格外或 NoData 单元上","给出栅格内的 'col,row' 且避开 NoData 区域"),
        ("INVALID_PARAMETER","curvature=true 但输入为地理坐标系（度）","先投影到投影坐标系（米）再启用曲率校正"),
        ("INSUFFICIENT_MEMORY","超大 DEM 全帧视域内存超预算","设置 radius 限制分析范围或提高 SICNU_TERRAIN_MAX_CELLS"),
    ],
    prereqs=["Projected (metric) DEM recommended; curvature correction refuses geographic CRS."],
    limitations_extra=[
        "Full-frame memory (~22 bytes/cell); capped by SICNU_TERRAIN_MAX_CELLS (2^28 cells default).",
        "Permissive R3 merge may slightly overestimate visibility on convex ridgelines.",
        "Observers on NoData are refused; rays stop at NoData cells.",
    ],
),
}

# --- 时序 temporal ----------------------------------------------------------
TEMPORAL = {
"rs:temporal_composite": E(
    "时序合成：多期影像按最优像元（质量分）/均值/中值合成一景，压制云与噪声；quality_band 默认 0=各期等分、就近目标日期。",
    ["植被","水体","任意地物"],
    ["月度/季度无云底图生产","NDVI 时序预处理"],
    ["影像合成","最优像元合成","中值合成"],
    ["遥感数字图像处理"],
    "把 12 期月度 NDVI 合成为年度最大值图并对比云污染情况。",
    [
        ("TIME_ORDER_INVALID","各期影像未按时间排序或日期缺失","提供含日期的时序输入集合并检查排序"),
        ("GRID_MISMATCH","各期影像网格不一致","逐期 rs:align 对齐后再合成"),
    ],
    prereqs=["所有期次影像须配准到同一网格并统一辐射量纲。"],
),
"rs:temporal_extract_series": E(
    "从影像集合中按 ROI 或像元抽取时序曲线，输出点/区时序表，用于时序建模输入与教学演示。",
    ["植被","水体","农田"],
    ["物候曲线提取","样点时序采样"],
    ["时序曲线","物候"],
    ["遥感应用分析"],
    "提取农田样区 NDVI 时序曲线并标注播种与收获窗口。",
    [("DATASET_NOT_FOUND","时序集合中引用的影像缺失","检查时序集合清单与文件路径")],
),
"rs:temporal_gap_fill": E(
    "时序插值补洞：对含缺失（云/阴影）的时序按时间维度插值（线性/最近邻），恢复连续时序。",
    ["植被","农田"],
    ["去云后的 NDVI 时序修复","物候分析前的时间连续化"],
    ["时间插值","缺失值"],
    ["遥感数字图像处理"],
    "对含云 NDVI 时序执行线性插值并检查插值段与实测段的吻合度。",
    [
        ("INVALID_PARAMETER","最大插值窗口超过时序可用长度","缩短 max_gap 参数或补充影像期次"),
        ("TIME_ORDER_INVALID","时序日期乱序","先按时间排序输入集合"),
    ],
),
"rs:temporal_smooth": E(
    "时序平滑：Savitzky-Golay 等方法压制时序残余噪声，恢复物候曲线形态（容差级算子）。",
    ["植被","农田"],
    ["物候曲线整形","时序异常检测前的平滑"],
    ["Savitzky-Golay","时序平滑"],
    ["遥感应用分析"],
    "对比原始与 SG 平滑后的 NDVI 时序，量化噪声压制幅度。",
    [("INVALID_PARAMETER","平滑窗口大于时序长度","缩短窗口或补充期次")],
),
"rs:temporal_decompose": E(
    "时序分解：把时序拆为趋势/季节/残差分量（STL 思想），支撑长期趋势与季节动态分离（容差级算子）。",
    ["植被","水体","农田"],
    ["长期趋势与季节动态分离","城郊扩张的时序证据分析"],
    ["季节-趋势分解（Whittaker+气候态）","季节分量","趋势分量"],
    ["遥感应用分析","时间统计"],
    "分解 5 年月度 NDVI 时序并解读趋势项的城市绿地变化。",
    [("NOT_SUPPORTED","时序长度不足以估计季节分量","至少需要两个完整周期的观测")],
),
"rs:temporal_trend": E(
    "逐像元 OLS 趋势拟合：输出斜率/截距与 R²/RMSE 拟合佐证；显著性检验请用 rs:temporal_sen_trend。",
    ["植被","城市","水体"],
    ["绿化/退化趋势制图","围填海等长期变化速率估计"],
    ["最小二乘趋势","变化速率","拟合优度"],
    ["遥感应用分析"],
    "计算 20 年生长季 NDVI 趋势斜率并用 R² 过滤可信区域。",
    [("NOT_SUPPORTED","有效观测期数过少","每个像元至少需要 2 期有效观测，建议 ≥3 期以获得稳定 R²/RMSE")],
),
"rs:temporal_sen_trend": E(
    "Theil-Sen 稳健趋势 + Mann-Kendall 检验：稳健斜率与显著性检验，抗离群值优于 OLS。",
    ["植被","干旱区","农田"],
    ["干旱区退化监测","含云时序的稳健趋势估计"],
    ["Theil-Sen","Mann-Kendall","稳健趋势"],
    ["遥感应用分析","统计方法"],
    "对比 OLS 与 Theil-Sen 在含云 NDVI 时序上的趋势差异。",
    [("NOT_SUPPORTED","期数不足导致 MK 检验失效","建议至少 8–10 期有效观测")],
),
"rs:temporal_harmonic_fit": E(
    "谐波拟合：以正弦/余弦基拟合年内地物节律（HANTS 思想），可同时插值与去云。",
    ["农田","落叶林"],
    ["双季作物识别","物候参数（峰值/相位）提取"],
    ["谐波回归","物候相位","HANTS"],
    ["遥感应用分析"],
    "用两个谐波拟合一年 NDVI 并提取峰值日期图。",
    [("NOT_SUPPORTED","一年内有效观测过少无法稳定拟合","保证全年至少 10–12 个有效观测")],
),
"rs:temporal_phenology": E(
    "物候参数提取：从重构时序中计算生长季开始/结束/峰值等物候期，输出物候图层。",
    ["农田","草地","落叶林"],
    ["作物生育期监测","物候对气候响应研究"],
    ["生长季 SOS/EOS","物候期","返青"],
    ["植物遥感","农业气象"],
    "提取研究区小麦 SOS/EOS 图并分析海拔梯度上的推迟效应。",
    [("INVALID_PARAMETER","阈值或拟合参数与数据周期不匹配","按影像时间分辨率与作物类型调整阈值")],
    prereqs=["建议先用 rs:temporal_smooth / rs:temporal_harmonic_fit 重构时序。"],
),
"rs:temporal_index_series": E(
    "时序指数生产：对多期影像逐期计算光谱指数并堆叠为时序立方体，是时序分析的标准输入准备。",
    ["植被","水体","城市"],
    ["NDVI/NDWI 时序立方体生产","长时序变化检测输入"],
    ["指数时序","时序立方体"],
    ["遥感数字图像处理"],
    "生成 5 年 16 天合成的 NDVI 时序立方体供趋势分析。",
    [
        ("BAND_ROLE_UNRESOLVED","个别期次影像缺少波段角色标注","统一输入集合的波段角色标注"),
        ("GRID_MISMATCH","期次间网格不一致","逐期 rs:align 对齐"),
    ],
    grid=True,
),
"rs:temporal_anomaly": E(
    "时序异常检测：以历史均值基线计算 z-score 或差值，标记显著偏离当期的异常像元。",
    ["植被","水体","农田"],
    ["病虫害/旱情异常提示","水体异常扩张告警"],
    ["Z 分数","基线偏离","时序异常"],
    ["遥感应用分析"],
    "以 2015–2020 基线检测 2024 年夏季 NDVI 负异常区域。",
    [
        ("NOT_SUPPORTED","基线期观测过少","基线至少需要 5 期以上可靠观测"),
        ("TIME_ORDER_INVALID","基线与当期时间标签错乱","核对影像日期元数据"),
    ],
),
"rs:temporal_breakpoints": E(
    "时序断点检测：逐像元分段线性趋势拟合检测结构性突变点（扰动、撂荒、洪泛），定位变化发生时间。",
    ["森林","农田","水体"],
    ["森林扰动年份制图","土地利用转型检测"],
    ["分段线性回归","结构断点","突变检测"],
    ["遥感应用分析"],
    "检测 2000–2024 NDVI 时序的断点年份并与采伐记录核对。",
    [("NOT_SUPPORTED","时序过短无法建立稳定历史段","建议 3 年以上周期观测")],
),
"rs:temporal_monitor": E(
    "时序监测算子：对多时相逐像元序列计算 CUSUM、EWMA 或季节性 Mann-Kendall 统计，输出 statistic/extreme/aux 三波段监测栅格，用于发现持续或渐进变化。",
    ["植被","水体","农田"],
    ["耕地撂荒预警","裸土开发行为监测"],
    ["CUSUM","EWMA","季节性 Mann-Kendall"],
    ["遥感应用分析"],
    "对 8 期 NDVI 序列分别运行 cusum 与 ewma，比较 statistic/extreme 波段对同一渐进下降过程的响应。",
    [
        ("INVALID_PARAMETER","method 非法，或 EWMA lambda 不在 (0,1]","method 使用 cusum/ewma/seasonal_mk；EWMA lambda 保持 (0,1]"),
        ("INVALID_PARAMETER","seasonal_mk 的 scenes²×tilePixels 超过 max_pairwork","减少期次或 tile_size，或在确知内存预算时提高 max_pairwork"),
        ("NOT_SUPPORTED","输入期数少于 max(3, min_observations)","补充时序期次，或把 min_observations 降到数据可支持的范围（实现下限为 3）"),
    ],
),
"rs:temporal_summary": E(
    "时序摘要统计：对时序立方体按像元输出最小/最大/均值/方差等概要图层，用于快速体检时序数据。",
    ["任意地物"],
    ["时序数据质量体检","变化检测前的概要统计"],
    ["时序统计量","数据概要"],
    ["遥感数字图像处理"],
    "对全年 NDVI 时序生成最小值/方差图层定位不稳定区域。",
    [("GRID_MISMATCH","时序各期网格不一致","先统一网格（rs:align）再做摘要")],
),
"rs:temporal_extract_regions": E(
    "多区域时序提取：一次调用对多个点/面提取时序统计，输出区域×日期表。",
    ["耕地","林地","水体"],
    ["多地块物候对比","时序监测"],
    ["时序提取","区域统计"],
    ["遥感时序分析"],
    "对多地块一次提取 NDVI 时序并比较物候差异。",
    [("INVALID_PARAMETER","regions 为空或 id 重复","为每个区域提供唯一调用方 id")],
    prereqs=["多个点/面区域以参数列表给出：区域几何需与影像 CRS 一致。"],
    limitations_extra=["区域×日期统计表：区域统计是像元聚合，大区域平滑内部异质性；区域数线性增加计算量。"],
),
"rs:temporal_harmonic_breaks": E(
    "季节调整趋势断裂分割：逐段谐波+线性趋势重拟合（BFAST/CCDP 思想的诚实实现）。",
    ["耕地","林地"],
    ["扰动检测","物候突变分析"],
    ["谐波模型","趋势断裂","扰动恢复"],
    ["遥感时序分析"],
    "对长时序 NDVI 检测扰动年份并解释 recovery 语义。",
    [("INVALID_PARAMETER","时序过短无法拟合","保证足够时相数或降低谐波阶数")],
    prereqs=["需要覆盖完整季节周期的时序：逐段谐波+线性趋势重拟合要求每段最少观测数。"],
    limitations_extra=["断点密度受断点预算约束；谐波阶数过高会吸收真实突变——与 BFAST/CCDP 相同的阶数-灵敏度权衡。"],
),
"rs:temporal_model_select": E(
    "逐像元有界模型选择：{谐波阶数}×{断点预算} 候选网格按 AICc/BIC/分块 CV 打分，平局取最小。",
    ["农田","草地","森林"],
    ["物候建模前的模型复杂度选择","谐波阶数论证","分区拟合诊断"],
    ["AICc/BIC","分块交叉验证","确定性平局规则","模型退化与拒绝"],
    ["时间序列分析","统计方法"],
    "对农田与自然植被分区运行，比较 AICc 与 BIC 的谐波阶数选择。",
    [
        ("INVALID_PARAMETER","maxHarmonics/maxBreaks/cvFolds 超范围","maxHarmonics 0-3，maxBreaks 0-4，cvFolds 2-10"),
        ("NOT_SUPPORTED","样本不足或无候选可拟合","输出 NaN 拒绝带（degraded），勿用其参与下游统计"),
    ],
    prereqs=[">= 4 valid samples"],
    limitations_extra=["模型选择只在候选网格内进行，网格外形态不可达；打分/平局/退化拒绝规则见摘要。"],
),
"rs:temporal_phenology_multi": E(
    "物候 2.0：自动多周期候选，跨年窗口按收获年归属，低覆盖窗口拒绝输出。",
    ["农田","果园","草地"],
    ["多熟制识别","跨年作物窗口","物候质量分级"],
    ["自动周期候选","跨年（收获年）窗口","质量旗标与拒绝语义","多熟制指数"],
    ["农业遥感","物候学"],
    "对比华北冬小麦区（一年两熟）与东北地区（一熟）的 cycle_count 空间格局并核对统计数据。",
    [
        ("INVALID_PARAMETER","crossingFraction/maxGapFraction/minCoverage 超范围","各参数均在 (0,1]；阈值按数据质量调整"),
        ("NOT_SUPPORTED","窗口样本不足/覆盖不足/间隙过大","refusal 计数带如实记录；先用 rs:temporal_gap_fill 补齐再运行"),
    ],
    prereqs=["Common grid, acquisition times; >= ~2 full years for stable climatology; >= ~12 valid samples"],
    limitations_extra=["低覆盖窗口拒绝输出而非硬猜；跨年窗口按收获年归属，物候年定义随窗口参数。"],
),
"rs:temporal_region_features": E(
    "区域级时序特征表：质量、分布、Sen/OLS 趋势、异常与多物候特征，带版本化 schema sidecar。",
    ["耕地","林地","水体"],
    ["样本特征生成","监督学习前处理"],
    ["时序特征工程","Sen 趋势"],
    ["遥感时序分析"],
    "生成区域特征表并与标签联接构建分类样本。",
    [("INVALID_PARAMETER","region id 与时序表不匹配","先运行 rs:temporal_extract_regions 保持一致 id")],
    prereqs=["输入为区域×日期时序（或时序立方体与区域定义）：区域几何需与影像 CRS 一致。"],
    limitations_extra=["特征表带版本化 schema sidecar：下游应按 schema 版本解析列，不假设固定表结构。"],
),
"rs:temporal_regularize": E(
    "规则日历重采样：将不规则时相重排到 16 天/月等规则日历，带有效计数与填充计数溯源波段。",
    ["耕地","林地"],
    ["规则时序构建","多源时相对齐"],
    ["规则日历","重采样","插值"],
    ["遥感时序分析"],
    "将不规则获取重排到 16 天日历并检查 filled_count。",
    [("INVALID_PARAMETER","calendar 非法或外推请求","使用 16d/monthly 等受支持日历；不外推")],
    prereqs=["不规则时相输入需声明观测日期/时间戳，并给定目标规则日历（16 天/月等）。"],
    limitations_extra=["规则化按目标日历采样/聚合：非观测期来自邻近期或插值——有效/填充计数必须参与下游质检。"],
),
"rs:temporal_sar_fusion": E(
    "Fuse co-registered optical and SAR temporal feature rasters into one stacked feature cube",
    ["光学/SAR 联合覆盖区"],
    ["光学-SAR 时序特征融合","云污染区的时序补全"],
    ["光学-SAR 融合","特征堆栈","时序立方体"],
    ["微波遥感","时序分析"],
    "融合光学与 SAR 时序特征栅格，检查输出特征堆栈的波段组织与缺失标记方式。",
    [
        ("GRID_MISMATCH","the optical and SAR inputs are not on the same pixel grid","co-register both inputs first (rs:align or io:warp); the operator never resamples"),
        ("INVALID_PARAMETER","a band name in the fusion band list is missing from one of the inputs","check band names against each input's wavelength metadata before running"),
    ],
    prereqs=["输入必须为已配准（同网格）的光学与 SAR 时序特征栅格。"],
    notes="输入为已配准的光学与 SAR 时序特征栅格。",
    limitations_extra=["融合是特征堆叠：不消除光学/SAR 特征的辐射语义差异，特征定义由上游算子决定。"],
),
"rs:temporal_seasonal_breaks": E(
    "季节突变检测与归因：谐波+趋势分段后用嵌套 F 检验区分趋势与季节幅相突变，可选 bootstrap 置信区间。",
    ["森林","农田","灌草地"],
    ["植被物候突变监测","作物制度转换识别","干扰与恢复制图"],
    ["季节分量突变","嵌套 F 检验","归因（趋势 vs 季节）","bootstrap 置信区间"],
    ["植物遥感","时间序列分析"],
    "对 2019-2024 NDVI 时序运行本算子，区分灌溉（季节突变）与采伐（趋势突变）。",
    [
        ("INVALID_PARAMETER","harmonics/alpha/minImprovement 超出允许范围","harmonics 1-3，alpha (0.001,0.5]，minImprovement (0,1]"),
        ("NOT_SUPPORTED","有效样本不足或单侧分段过短无法完成嵌套检验","延长时序或降低 maxBreaks；untestable 用类别 4 如实标记"),
    ],
    prereqs=["Common grid, acquisition times, consistent radiometric state; >= ~2 years for stable harmonics"],
    limitations_extra=["归因结论受样本量与噪声影响；bootstrap 置信区间为可选输出，开启后计算量上升。"],
),
}


# --- 分类 classification ----------------------------------------------------
CLASSIFICATION = {
"rs:supervised_classification": E(
    "监督分类：基于训练样本（随机森林/ SVM 等按 model 参数）对影像逐像元分类，输出类别图与精度报告。",
    ["农田","森林","城市","水体"],
    ["土地覆盖/利用制图","作物分布制图"],
    ["监督分类","训练样本","混淆矩阵"],
    ["遥感数字图像处理","模式识别"],
    "用 5 类训练样本完成研究区土地覆盖分类，并以 30% 独立样本评价总体精度。",
    [
        ("TRAINING_INVALID","训练样本缺失、类间不平衡或类别数不一致","检查训练样本覆盖所有类别且每类有足够样本"),
        ("MODEL_INCOMPATIBLE","输入波段数与模型期望特征数不符","让模型与特征波段集一致，或用 rs:feature_stack 重排特征"),
    ],
    prereqs=["需要标注训练数据；输入特征建议先统一网格与量纲。"],
),
"rs:kmeans_classification": E(
    "K-Means 非监督分类：按光谱聚类自动划分地物类别，无需训练样本，结果受初始中心影响。",
    ["任意地物"],
    ["无训练数据时的快速聚类","类内光谱结构探索"],
    ["非监督分类","K-Means","聚类中心"],
    ["遥感数字图像处理"],
    "对研究区做 8 类 K-Means 聚类并人工归并类别为土地覆盖图。",
    [
        ("INVALID_PARAMETER","类别数 k 设置不合理","k 取 5–20 并结合研究区复杂度调整"),
    ],
),
"rs:sam_classify": E(
    "光谱角制图（SAM）分类：以光谱向量夹角度量相似度，对光照差异不敏感，适合矿物/目标精细分类。",
    ["矿物","植被","目标光谱"],
    ["矿物填图","已知端元的目标识别"],
    ["光谱角","端元光谱"],
    ["高光谱遥感"],
    "以实验室光谱为端元对影像做 SAM 分类并对比真实矿物分布。",
    [("INVALID_PARAMETER","端元光谱波段数与影像波段数不一致","重采样端元光谱到影像波段设置")],
),
"rs:feature_stack": E(
    "特征堆叠：把多个波段/指数/纹理图层按像元对齐堆叠为多特征影像，是分类前的标准组织步骤。",
    ["任意地物"],
    ["分类特征工程","多源数据（光学+SAR+DEM）融合组织"],
    ["特征堆叠","特征工程"],
    ["遥感数字图像处理"],
    "把 NDVI、NDWI、DEM、VV/VH 堆叠为 5 维特征影像用于土地覆盖分类。",
    [("GRID_MISMATCH","参与堆叠的图层网格/尺寸不一致","先统一网格（rs:align）再堆叠")],
    prereqs=["所有输入图层须同一网格与范围（ADR 0098）。"],
),
"rs:feature_normalize": E(
    "特征归一化：按 min-max 或 z-score 把各特征缩放到可比量纲，改善距离度量类分类器的表现（容差级算子）。",
    ["任意地物"],
    ["SVM/KNN 等分类器的预处理","多源特征量纲统一"],
    ["归一化","z-score","量纲"],
    ["模式识别"],
    "对堆叠特征做 z-score 归一化并比较 K-Means 聚类结果的稳定性。",
    [("INVALID_PARAMETER","统计范围参数非法或含 nodata 未剔除","检查归一化区间并在统计中排除 nodata")],
),
"rs:feature_select": E(
    "特征筛选：按重要性/相关性挑选对分类最有贡献的特征子集，降低维度并抑制冗余。",
    ["任意地物"],
    ["高维特征集精简","分类精度优化实验"],
    ["特征重要性","相关性过滤"],
    ["模式识别"],
    "对 20 维特征集筛选出重要性前 8 的特征并评估精度变化。",
    [("INVALID_PARAMETER","目标特征数大于可用特征数","调整选择数量参数")],
),
"rs:detect": E(
    "目标检测算子：用训练好的检测模型在影像中定位目标（车辆/船舶/飞机等）并输出框/类别/置信度。",
    ["船舶","车辆","人工目标"],
    ["港口船舶监测","交通目标普查"],
    ["目标检测","深度学习推理"],
    ["深度学习与遥感应用"],
    "在港口影像上运行船舶检测模型并按置信度过滤结果。",
    [
        ("MODEL_NOT_READY","模型文件缺失或未加载","先注册/加载模型再执行检测"),
        ("MODEL_INCOMPATIBLE","输入分辨率/波段与模型训练设置不符","按模型卡要求重采样或调整波段"),
    ],
    prereqs=["需要已部署的检测模型与匹配的输入规格。"],
),
"rs:infer": E(
    "通用深度学习推理算子：加载平台模型库中的分割/分类/检测模型执行推理，输出类别图或目标列表。",
    ["任意地物"],
    ["模型业务化落地","地物要素智能提取"],
    ["深度学习推理","模型部署"],
    ["深度学习与遥感应用"],
    "用建筑提取模型对城区影像推理并叠加矢量边界核查。",
    [
        ("MODEL_NOT_READY","模型未注册或权重文件缺失","在模型库中注册模型并确认权重路径"),
        ("MODEL_INCOMPATIBLE","模型输入规格（波段/尺寸/归一化）不匹配","按模型清单准备输入"),
        ("INSUFFICIENT_MEMORY","大图一次推理内存超限","启用分块推理参数或降低输入尺寸"),
    ],
    prereqs=["需要平台模型库中的已注册模型。"],
),
"rs:embedding": E(
    "特征嵌入提取：用预训练模型把影像编码为稠密特征向量/嵌入图，供检索、聚类与少样本分类复用。",
    ["任意地物"],
    ["样本检索与相似影像搜索","少样本分类的特征底座"],
    ["特征嵌入","自监督特征"],
    ["深度学习与遥感应用"],
    "提取影像块嵌入并检索与目标样区最相似的 10 个区块。",
    [("MODEL_NOT_READY","嵌入模型未加载","先加载嵌入模型")],
    prereqs=["需要嵌入模型；输出为非显示用特征数据。"],
),
"rs:classify": E(
    "场景/切片分类：用分类模型对单景窗口执行一次前向推理（chip 输入上限 2048x2048 像素，类别平面按空间均值池化），发布带预测类别与概率分布的 typed 分类 JSON 产物（exp-rs-classification/1）。",
    ["地物分类制图区"],
    ["单景场景分类","切片批量推理"],
    ["深度学习分类","前向推理","类别概率分布","空间均值池化"],
    ["遥感数字图像处理","深度学习"],
    "对单景影像运行分类模型，读取 typed 分类 JSON 产物中的预测类别与概率分布，并解释置信度的含义与局限。",
    [
        ("MODEL_NOT_READY","模型未注册、权重文件缺失，或运行时判据（设备/显存）不可用","在模型库注册模型并确认权重路径；按 executionEstimate 评估分块执行"),
        ("MODEL_INCOMPATIBLE","模型清单的 canonical EO task 不是 classification，或多输入/检测类请求走了单输入路径","改用 task 为 classification 的模型；本算子只处理单景单次前向"),
        ("INVALID_PARAMETER","参数不是 JSON 对象，或缺少 input/model/output 必填项","按 schema 提供必填参数"),
    ],
    prereqs=["分类模型必须已就绪：模型清单声明输入契约与类别集合，模型缺失或未加载时以类型化错误拒绝。","输入影像窗口不超过 chip 上限 2048×2048 像素。"],
    notes="输入为单景窗口（chip 上限 2048×2048 像素），类别平面按空间均值池化聚合为场景级预测。",
    limitations_extra=["单次前向推理输出场景级预测（类别平面经空间均值池化），不是逐像素分割图；概率分布质量取决于模型训练域与输入影像的匹配程度。"],
),
"rs:regress": E(
    "连续值回归：对栅格执行回归模型，输出每个清单输出通道一条连续值波段（无 argmax、无类别堆栈）；值语义遵循模型契约，NoData 像素保持 NoData。",
    ["连续变量制图区（生物量、叶面积指数、PM 浓度等）"],
    ["回归模型推理","定量参数反演"],
    ["回归推理","模型清单契约","连续值波段","NoData 传播"],
    ["遥感应用","机器学习"],
    "用回归模型对栅格推理，检查输出通道数与清单一致，并验证 NoData 输入像元在输出中保持 NoData。",
    [
        ("MODEL_NOT_READY","模型未注册、权重文件缺失，或运行时判据（设备/显存）不可用","在模型库注册模型并确认权重路径；按 executionEstimate 评估分块执行"),
        ("MODEL_INCOMPATIBLE","模型清单的 canonical EO task 不是 regression","改用 task 为 regression 的模型"),
        ("INVALID_PARAMETER","参数不是 JSON 对象，或缺少 input/model/output 必填项","按 schema 提供必填参数"),
    ],
    prereqs=["回归模型必须已就绪：清单声明输入契约与输出通道，模型缺失或未加载时类型化拒绝。","首个 feed 为网格权威：多输入按位置喂入且必须已配准，未配准输入被类型化拒绝。"],
    notes="输出为每个清单输出通道一条连续值波段。",
    limitations_extra=["输出为连续值波段（无 argmax、无类别堆栈）：值语义遵循模型契约，模型训练域决定外推可靠性。"],
),
}

# --- 变化 change ------------------------------------------------------------
CHANGE = {
"rs:change_detection": E(
    "通用双时相变化检测入口：按 method 选择差值/比值/CVA 等策略生成变化图，需两期配准影像。",
    ["城市","农田","森林","水体"],
    ["土地覆盖变化检测","灾害应急变化速报"],
    ["双时相变化检测","变化阈值"],
    ["遥感数字图像处理"],
    "对两期城市影像执行变化检测并按阈值提取新建区。",
    [
        ("GRID_MISMATCH","两期影像网格/配准不一致","先用 rs:align 配准到同一网格"),
        ("TIME_ORDER_INVALID","before/after 顺序颠倒","确认 before 为早期影像"),
        ("MODALITY_MISMATCH","两期数据模态不一致（光学 vs SAR）","同模态两期数据才能直接比较"),
    ],
    prereqs=["两期影像须同模态、同网格、可比辐射量纲。"],
),
"rs:change_difference": E(
    "差值法变化检测：两期同波段影像直接相减，|差值| 超阈值判为变化，简单稳健，要求输入可比。",
    ["植被","水体","城市"],
    ["NDVI 差值植被变化","水体涨落检测"],
    ["影像差值","变化阈值"],
    ["遥感数字图像处理"],
    "计算两期 NDVI 差值并取 ±0.2 阈值提取退化/恢复区。",
    [
        ("GRID_MISMATCH","两期影像网格不一致","先 rs:align 对齐（同一网格契约）"),
        ("INVALID_RADIOMETRY","两期辐射量纲不可比（DN vs 反射率）","统一完成定标/大气校正后再做差值"),
    ],
    prereqs=["两期影像须配准到同一网格；辐射量纲需一致。"],
),
"rs:change_ratio": E(
    "比值法变化检测：两期影像相比值突出比例型变化，对乘性光照差异比差值法更稳健。",
    ["植被","裸土"],
    ["光照差异较大的两期比较","矿物蚀变粗查"],
    ["影像比值","乘性噪声"],
    ["遥感数字图像处理"],
    "对两期影像做比值检测并讨论光照差异下差值法的误报。",
    [("GRID_MISMATCH","两期影像网格不一致","先 rs:align 对齐")],
),
"rs:change_log_ratio": E(
    "对数比值变化检测：log(a/b) 把乘性差异化为加性并压缩动态范围，统计解释性更好。",
    ["植被","土壤"],
    ["SAR 变化检测常用策略","对数域阈值实验"],
    ["对数比值","对数正态"],
    ["微波遥感","遥感数字图像处理"],
    "对两期 Sentinel-1 做 log-ratio 变化检测并与差值法比较噪声水平。",
    [
        ("GRID_MISMATCH","两期影像网格不一致","先 rs:align 对齐"),
        ("INVALID_PARAMETER","出现零值/负值导致对数无定义","先保证输入为正值（定标后数据）"),
    ],
    grid=True
),
"rs:change_cva": E(
    "变化向量分析（CVA）：在多波段空间计算两期变化向量的模长，全面刻画多波段变化强度。",
    ["城市","农田","森林"],
    ["多波段变化强度制图","城市扩张多维度检测"],
    ["变化向量","欧氏距离"],
    ["遥感数字图像处理"],
    "对 6 波段两期影像做 CVA 并分析变化强度空间格局。",
    [
        ("GRID_MISMATCH","两期影像网格不一致","先 rs:align 对齐"),
        ("INVALID_PARAMETER","两期波段数不一致","保证两期使用相同波段集"),
    ],
    prereqs=["两期影像同网格、同波段集。"],
),
"rs:change_cva_angle": E(
    "CVA 角度变体：在变化强度之外输出变化方向角，区分变化类型（增/减、类型转换方向）。",
    ["农田","森林"],
    ["变化方向判读","植被退化 vs 恢复区分"],
    ["变化方向","CVA 角度"],
    ["遥感数字图像处理"],
    "用 CVA 角度把变化区分为绿化与退化两类。",
    [("INVALID_PARAMETER","两期波段数不一致","保证相同波段集与顺序")],
    grid=True
),
"rs:change_mad": E(
    "MAD 变化检测（多元变化检测）：对两期多波段做典型相关变换后取方差不变分量，自动突出真实变化。",
    ["城市","农田"],
    ["辐射差异较大时的稳健变化检测","多波段统计变化检测"],
    ["典型相关","MAD 变量","方差不变"],
    ["遥感数字图像处理","统计方法"],
    "对光照差异明显的两期影像执行 MAD 并与差值法比较虚警率。",
    [
        ("GRID_MISMATCH","两期影像网格不一致","先 rs:align 对齐"),
        ("NOT_SUPPORTED","样本像元过少导致协方差估计不稳定","保证足够重叠区域样本"),
    ],
),
"rs:change_irmad": E(
    "IR-MAD 迭代加权 MAD：在 MAD 基础上迭代降权不变像元，收敛出更纯净的变化概率图。",
    ["城市","森林"],
    ["高精度变化检测","变化概率制图"],
    ["IR-MAD","迭代加权","变化概率"],
    ["统计方法","遥感数字图像处理"],
    "运行 IR-MAD 得到变化概率图并与固定阈值法对比。",
    [("NOT_SUPPORTED","迭代不收敛（数据方差结构病态）","检查输入波段相关性或减少波段数")],
    grid=True
),
"rs:change_sam": E(
    "光谱角变化检测：以两期光谱向量的夹角度量光谱形态变化，对亮度差异不敏感。",
    ["矿物","植被"],
    ["光谱形态变化识别","光照不一致场景的变化检测"],
    ["光谱角","形态变化"],
    ["高光谱遥感"],
    "用 SAM 角度区分两期高光谱影像的光谱形态变化与亮度变化。",
    [("INVALID_PARAMETER","两期波段配置不一致","统一波段集后重试")],
    grid=True
),
"rs:change_normalized_difference": E(
    "归一化差值变化检测：(a-b)/(a+b) 形式压制公共乘性因子，兼顾差值与比值的优点。",
    ["植被","水体"],
    ["指数时序变化（如 dNDVI）","归一化变化制图"],
    ["归一化差值","相对变化"],
    ["遥感数字图像处理"],
    "对两期 NDVI 做归一化差值并比较与简单差值的检测结果。",
    [("GRID_MISMATCH","两期影像网格不一致","先 rs:align 对齐")],
),
"rs:post_classification_change": E(
    "分类后变化检测：对两期分类图做类别转移矩阵与变化/保留图输出，变化类型可解释，精度受两期分类质量约束。",
    ["城市","农田","森林"],
    ["土地覆盖转移矩阵","用途变更统计"],
    ["转移矩阵","分类后比较"],
    ["遥感应用分析"],
    "对 2010/2020 两期土地覆盖图生成转移矩阵并统计耕地流失去向。",
    [
        ("GRID_MISMATCH","两期分类图网格不一致","先 rs:align 最近邻对齐"),
        ("INVALID_PARAMETER","两期分类体系（类别数/编码）不一致","统一类别编码或提供映射表"),
    ],
    prereqs=["两期分类图须同一分类体系与网格。"],
),
"rs:change": E(
    "双时相变化检测：按位置（A→inputs[0]，B→inputs[1]）喂入两个已配准时相执行变化模型推理，发布变化概率栅格（波段语义来自清单输出类）；首个 feed 为网格权威，未配准输入直接拒绝，不隐式扭曲。",
    ["城镇建成区","植被覆盖区","水体"],
    ["双时相变化检测","灾害前后对比","城市扩展监测"],
    ["深度学习变化检测","双时相推理","模型清单契约","变化概率"],
    ["遥感应用","深度学习"],
    "用已训练的变化检测模型对两个时相影像执行推理，故意传入未配准时相验证类型化拒绝行为，并解释首个 feed 作为网格权威的约定。",
    [
        ("MODEL_NOT_READY","模型未注册、权重文件缺失，或运行时判据（设备/显存）不可用","在模型库注册模型并确认权重路径；按 executionEstimate 评估分块执行"),
        ("MODEL_INCOMPATIBLE","模型清单的 canonical EO task 不是 change_detection","改用 task 为 change_detection 的模型（siamese/change manifest）"),
        ("GRID_MISMATCH","两个时相输入的网格或 CRS 不一致（未配准）","先执行 rs:align 或提供已配准输入；运行时拒绝扭曲对齐，不隐式重采样"),
        ("INVALID_PARAMETER","参数不是 JSON 对象，或缺少 inputA/inputB/model/output 必填项","按 schema 提供必填参数"),
    ],
    prereqs=["两个时相按位置喂入（A=inputs[0]，B=inputs[1]）且必须已配准：首个 feed 为网格权威，未配准输入被类型化拒绝，不做隐式扭曲。","推理模型必须已就绪：模型清单需声明输入契约与输出类别，模型缺失或未加载时以类型化错误拒绝。"],
    notes="要求两个时相已配准，且所用模型清单覆盖目标变化类型。",
    limitations_extra=["输出为变化概率堆栈，类别语义来自清单输出类；输入时相的辐射一致性由上游算子负责，本算子执行模型推理与网格校验。"],
),
}

# --- 面向对象 obia ----------------------------------------------------------
OBIA = {
"rs:segment": E(
    "深度学习分割模型推理（薄适配器）：加载平台模型库中的分割模型执行推理，输出类别/对象栅格；经典多尺度分割请用 rs:obia_segment。",
    ["城市","农田","森林"],
    ["业务化地物要素提取","面向对象分析的对象底图生产"],
    ["深度学习推理","分割模型","模型输入规格"],
    ["深度学习与遥感应用"],
    "用建筑提取分割模型对城区影像推理并叠加矢量边界核查。",
    [
        ("MODEL_NOT_READY","模型未注册或权重缺失","在模型库注册分割模型并确认权重路径"),
        ("MODEL_INCOMPATIBLE","输入波段/尺寸/归一化与模型规格不符","按模型清单准备输入"),
    ],
    prereqs=["需要平台模型库中的已注册分割模型。"],
),
"rs:obia_segment": E(
    "OBIA 多尺度分割：面向对象分析的专用分割算子，输出对象标签栅格（对象层级由 rs:obia_hierarchy 构建）。",
    ["城市","农田","林地"],
    ["对象层级构建","OBIA 分类底图"],
    ["多尺度分割","对象标签栅格"],
    ["面向对象遥感"],
    "生成田块尺度的对象分割结果并叠加边界可视化。",
    [("INVALID_PARAMETER","分割引擎参数配置失衡","按 engine 调整：simple 引擎用 smoothKernel/quantizeBins/minRegionSize，otb MeanShift 用 spatialRadius/rangeRadius/threshold")],
),
"rs:obia_features": E(
    "对象特征计算：为分割对象统计光谱均值、形状指数、纹理等特征，形成对象级特征表。",
    ["城市","农田"],
    ["对象分类特征工程","对象级统计分析"],
    ["对象特征","形状指数"],
    ["面向对象遥感"],
    "为田块对象计算光谱与形状特征并导出属性表。",
    [("DATASET_NOT_FOUND","缺少分割对象图层","先运行 rs:obia_segment/rs:segment")],
    prereqs=["需要先有分割对象图层。"],
),
"rs:obia_classify": E(
    "对象级分类：基于对象特征用规则或模型给对象赋类别，输出矢量/栅格类别图。",
    ["城市","农田","林地"],
    ["面向对象土地覆盖制图","建筑/植被对象提取"],
    ["对象分类","规则集"],
    ["面向对象遥感"],
    "用 NDVI 与面积规则把对象分为植被/裸地/建筑三类。",
    [
        ("TRAINING_INVALID","对象样本缺失或与特征表不匹配","补采对象样本或重算特征"),
        ("DATASET_NOT_FOUND","缺少对象特征图层","先运行 rs:obia_features"),
    ],
    prereqs=["需要对象特征表（rs:obia_features）。"],
),
"rs:obia_label": E(
    "对象标注：把标签/样本赋予对象，生成对象级训练集，支持交互式补标。",
    ["任意地物"],
    ["对象样本采集","标注质量控制"],
    ["对象标注","样本管理"],
    ["面向对象遥感"],
    "对 200 个田块对象赋予作物类别标签并导出训练集。",
    [("INVALID_PARAMETER","标签值超出类别体系","按既定类别编码标注")],
),
"rs:obia_hierarchy": E(
    "对象层级管理：构建/查询多尺度对象层级（父-子对象关系），支持跨尺度聚合分析。",
    ["城市","流域"],
    ["多尺度分析","地块→区域聚合统计"],
    ["对象层级","尺度"],
    ["面向对象遥感"],
    "在两级对象层级上聚合田块产量到行政区。",
    [("DATASET_NOT_FOUND","层级数据缺失","先完成多尺度分割")],
),
"rs:segment_stats": E(
    "对象统计：按分割对象统计内部像元面积与各波段均值，输出对象属性表供后续分类与报表。",
    ["农田","城市","水体"],
    ["对象属性报表","对象间均值对比"],
    ["对象统计","区域统计"],
    ["面向对象遥感"],
    "统计每个田块对象的 NDVI 均值并比较对象间长势差异。",
    [("DATASET_NOT_FOUND","缺少分割对象图层或统计输入","先分割并确保统计输入对齐")],
),
}

# --- 高光谱 hyperspectral ---------------------------------------------------
HYPER = {
"rs:ace": E(
    "自适应相干估计（ACE）目标检测：在白化空间度量目标光谱匹配度，对噪声与背景变化稳健。",
    ["矿物","人工目标"],
    ["高光谱目标检测","小目标搜索"],
    ["ACE","目标检测","白化"],
    ["高光谱遥感"],
    "以标布光谱为目标运行 ACE 并评估 ROC 检测性能。",
    [("INVALID_PARAMETER","目标光谱与影像波段数不匹配","重采样目标光谱到影像波段")],
),
"rs:matched_filter": E(
    "匹配滤波目标检测：以目标光谱与背景协方差构造最优滤波器，最大化目标-背景对比。",
    ["矿物","植被胁迫目标"],
    ["矿物异常探测","肥料/胁迫高光谱识别"],
    ["匹配滤波","背景协方差"],
    ["高光谱遥感"],
    "对矿区分执行 matched filter 并提取异常得分图。",
    [("NOT_SUPPORTED","背景协方差估计样本不足","在足够大的背景区域上估计统计量")],
),
"rs:rx_anomaly": E(
    "RX 异常检测（Reed-Xiaoli）：以背景统计检测与局部背景显著不同的异常像元，无需先验目标光谱。",
    ["任意异常目标"],
    ["未知异常目标搜索","安全监测筛查"],
    ["RX 算法","异常检测","马氏距离"],
    ["高光谱遥感"],
    "对港口高光谱影像运行 RX 并定位异常停泊目标。",
    [("INSUFFICIENT_MEMORY","大场景全局协方差计算内存超限","使用局部 RX 或分幅处理")],
),
"rs:endmember_extraction": E(
    "端元提取：用 PPI（像元纯度指数）从影像中抽取数据云角点处的纯净地物光谱，是光谱解混的前置步骤。",
    ["矿物","植被","土壤"],
    ["端元光谱库构建","解混前的端元估计"],
    ["端元","纯像元","单形"],
    ["高光谱遥感"],
    "提取研究区 4 个端元并与 USGS 光谱库比对。",
    [("INVALID_PARAMETER","端元数设置与场景复杂度不符","按场景主要地物数量设置端元数")],
),
"rs:spectral_unmixing": E(
    "光谱解混：按线性混合模型求解每个像元中各端元的丰度，输出丰度图，服务亚像元定量分析。",
    ["矿物","稀疏植被","城市混合区"],
    ["亚像元植被覆盖估计","矿物丰度制图"],
    ["线性混合模型","丰度","和为一约束"],
    ["高光谱遥感"],
    "解混得到植被/土壤/水体丰度图并验证丰度和为 1。",
    [
        ("INVALID_PARAMETER","端元数与波段数不匹配","保证波段数大于端元数"),
        ("NOT_SUPPORTED","端元光谱缺失","先运行 rs:endmember_extraction 或提供外部端元"),
    ],
    prereqs=["需要端元光谱（rs:endmember_extraction 或外部库）。"],
),
"rs:mnf": E(
    "MNF 最小噪声分离变换：按信噪比排序的正交变换，先白化噪声再做 PCA，是高光谱去噪与降维的标准起点。",
    ["任意地物（高光谱）"],
    ["高光谱数据降维","去噪后的波段精简"],
    ["MNF","信噪比","噪声白化"],
    ["高光谱遥感"],
    "对 200 波段影像做 MNF 并保留前 20 个高信噪比分量。",
    [("INSUFFICIENT_MEMORY","波段数过大导致协方差矩阵内存超限","分块统计或先做波段筛选")],
),
"rs:continuum_removal": E(
    "连续统去除：归一化吸收特征深度，突出矿物/植被的吸收峰位置与形状，便于特征比对。",
    ["矿物","植被"],
    ["矿物吸收特征分析","实验室光谱与影像光谱比对"],
    ["连续统","吸收深度"],
    ["高光谱遥感"],
    "对蚀变矿物光谱做连续统去除并比较 2200nm 吸收深度。",
    [("INVALID_PARAMETER","波段范围设置未覆盖吸收特征","按目标吸收谷设置起止波段")],
),
"rs:spectral_resample": E(
    "光谱重采样：把高光谱数据按传感器光谱响应函数重采样到多光谱波段设置，或统一不同传感器的波段。",
    ["任意地物（高光谱）"],
    ["高光谱→多光谱模拟","跨传感器光谱统一"],
    ["光谱响应函数","波段模拟"],
    ["高光谱遥感"],
    "把 EO-1 Hyperion 重采样到 Sentinel-2 波段设置并对比 NDVI。",
    [("NOT_SUPPORTED","缺少目标传感器响应函数","选择内置传感器模板或提供响应函数")],
),
"rs:cem_detection": E(
    "约束能量最小化（CEM）目标检测：以场景相关矩阵建模背景，无失真约束下目标得分恒为 1，对乘性亮度变化稳健。",
    ["人工目标","自然背景"],
    ["高光谱目标检测","亚像素小目标场景"],
    ["约束能量最小化","目标检测","背景相关矩阵","投影滤波"],
    ["高光谱遥感","目标检测"],
    "在小场景高光谱影像上指定目标光谱运行 CEM，比较不同背景正则强度（loading）下目标得分的稳定性，并解释无失真约束下目标得分恒为 1 的含义。",
    [
        ("INVALID_PARAMETER","目标光谱与影像波段数不匹配","将目标光谱重采样到影像波段，保证每个波段对应一个有限值"),
        ("INVALID_PARAMETER","有效背景像元不足（无 loading 需 2B+2，loading>0 需 B+1）","扩大场景范围或增大 loading 对角加载系数"),
    ],
    prereqs=["'target' must have one finite value per input band.","At least 2*B+2 valid background pixels (B+1 when 'loading' > 0) — under-sampled scenes are refused."],
    limitations_extra=["Background statistics come from the input scene by default; 'background' accepts an independent background raster (spectral statistics only — no spatial co-registration required)."],
),
"rs:local_rx_anomaly": E(
    "局部（双窗口）RX 异常检测：以内窗口作保护带，计算各像元对局部背景的马氏距离，捕捉全局 RX 会平均掉的局部异常。",
    ["港口、机场等背景相对均质的区域","背景与目标尺度差异明显的城区"],
    ["局部异常目标定位","小目标检测预处理"],
    ["局部 RX","双窗口（guard window）","马氏距离","背景协方差"],
    ["高光谱遥感","异常检测"],
    "对同一高光谱场景分别运行全局 RX 与局部 RX，比较局部背景差异区域的检出差异，并解释内窗口保护带的作用。",
    [
        ("DATASET_NOT_FOUND","输入多波段栅格文件不存在或无法用 GDAL 打开","确认 input 路径存在且为可读栅格"),
        ("INVALID_PARAMETER","outerWindow 非奇数或小于 3、innerWindow 非奇数/小于 1/不小于 outerWindow、covariance 取值不在 full/diagonal 之内、loading 为负或非有限","按约束设置窗口与协方差参数（outer 为 >=3 的奇数，inner 为小于 outer 的奇数）"),
        ("NOT_SUPPORTED","输入栅格波段数少于 2（无法估计局部协方差），或 full 协方差模式下波段数超过 8192","提供至少 2 个波段；高光谱场景改用 covariance=diagonal"),
        ("EXECUTION_FAILED","瓦片 halo 读取、分数/质量栅格写出或栅格 finalize 失败，或 RX 内核计算返回错误","检查输出路径可写与磁盘空间，缩小 AOI 后重试"),
    ],
    prereqs=["需给定内窗口（guard window）与外窗口尺寸；有效背景样本不足的像元输出 NaN（计入 unscoredPixels），绝不硬评分。","波段数很高时建议 covariance=diagonal（全协方差在窗口样本量下不稳定）。"],
    notes="内窗口为保护带：目标位于内窗口、背景统计取自内外窗之间。",
    limitations_extra=["Pixels whose window has fewer valid background samples than the minimum stay NaN (reported in unscoredPixels), never faked.","Raster edges use clamped (shrunken) windows; no replicated border pixels enter the statistics."],
),
"rs:osp_detection": E(
    "正交子空间投影（OSP）目标检测：将目标光谱投影到已知干扰子空间的正交补空间上逐像元打分，不估计背景统计量（单遍流式），干扰光谱得分恒为 0。",
    ["人工目标","自然背景"],
    ["高光谱目标检测","已知干扰子空间的场景"],
    ["正交子空间投影（OSP）","干扰子空间","正交补投影","目标检测"],
    ["高光谱遥感","目标检测"],
    "给定目标光谱与干扰光谱运行 OSP，验证干扰光谱像元得分恒为 0，并与 CEM 的背景统计路线比较各自的适用条件。",
    [
        ("INVALID_PARAMETER","缺少干扰光谱或干扰光谱波段数不匹配","通过 interference / interferenceRef 提供至少一个与影像波段数一致的非零干扰光谱"),
        ("INVALID_PARAMETER","干扰光谱线性相关（UᵀU 奇异），或目标投影后能量不足","剔除重复或共线的干扰光谱；确认目标不在干扰子空间内"),
        ("INVALID_PARAMETER","为 OSP 提供了 background 参数","OSP 不消费背景栅格；需要背景驱动检测时使用 rs:tcimf_detection 或 rs:cem_detection"),
    ],
    prereqs=["'target' must have one finite value per input band.","'interference' (or 'interferenceRef') must resolve to at least one finite, non-zero spectrum per input band, linearly independent of the others."],
    limitations_extra=["A target that lies (numerically) inside the undesired subspace is refused — no filter can suppress the interference and keep the target at the same time."],
),
"rs:spectral_spatial_fuse": E(
    "光谱—空间融合：对目标检测得分图做局部窗口聚合（mean 均值或 bilateral 保边），抑制孤立单像素虚警，无效像元不参与邻域聚合。",
    ["人工目标"],
    ["目标检测后处理","孤立虚警抑制"],
    ["得分图邻域聚合","均值滤波","双边滤波（保边）","虚警抑制"],
    ["目标检测","高光谱遥感"],
    "对目标检测得分图分别用 mean 与 bilateral 聚合，比较孤立虚警抑制效果与目标边缘保持的权衡。",
    [
        ("INVALID_PARAMETER","输入不是单波段得分栅格","先用 rs:matched_filter/rs:ace/rs:cem_detection 生成单波段得分图"),
        ("INVALID_PARAMETER","sigmaRange 非正或非有限值","method='bilateral' 时提供有限的 sigmaRange（得分单位）"),
    ],
    prereqs=["Input must be a single-band score raster."],
    limitations_extra=["The bilateral method is O(pixels * (2r+1)^2) with no interior cancellation point, like the mean; radius is bounded to [0, 128]."],
),
"rs:tcimf_detection": E(
    "目标约束干扰最小化滤波（TCIMF）目标检测：在 CEM 的无失真约束之外，对已知干扰光谱施加精确零约束（干扰得分恒为 0），以场景相关矩阵建模背景。",
    ["人工目标","自然背景"],
    ["高光谱目标检测","存在已知干扰光谱的场景"],
    ["目标约束干扰最小化滤波（TCIMF）","零约束","干扰光谱","背景相关矩阵"],
    ["高光谱遥感","目标检测"],
    "在已知干扰光谱条件下对比 CEM 与 TCIMF：验证 TCIMF 对干扰光谱得分恒为 0 的精确零约束，并讨论目标灵敏度的差异。",
    [
        ("INVALID_PARAMETER","缺少干扰光谱或干扰光谱波段数不匹配","通过 interference / interferenceRef 提供至少一个与影像波段数一致的非零干扰光谱"),
        ("INVALID_PARAMETER","干扰光谱在背景度量下线性相关，或目标位于干扰子空间内","剔除重复或共线的干扰光谱；确认目标不在干扰张成的子空间内"),
        ("INVALID_PARAMETER","有效背景像元不足（无 loading 需 2B+2，loading>0 需 B+1）","扩大场景范围或增大 loading 对角加载系数"),
    ],
    prereqs=["'target' must have one finite value per input band.","At least 2*B+2 valid background pixels (B+1 when 'loading' > 0) — under-sampled scenes are refused.","'interference' (or 'interferenceRef') must resolve to at least one finite, non-zero spectrum per input band."],
    limitations_extra=["Background statistics come from the input scene by default; 'background' accepts an independent background raster (spectral statistics only — no spatial co-registration required).","Interference spectra must be linearly independent under the background metric; a target inside the interference span is refused."],
),
}

# --- 栅格空间 raster_spatial --------------------------------------------------
RASTER_SPATIAL = {
"rs:align": E(
    "网格对齐（shared-grid builder）：把多幅栅格重采样/裁剪到统一网格（原点、分辨率、范围），是 ADR 0098 同一网格契约的标准执行算子。",
    ["任意地物"],
    ["多源数据融合前的网格统一","变化检测/堆叠/掩膜前的配准"],
    ["重采样","网格对齐","配准"],
    ["GIS 原理","遥感数字图像处理"],
    "把 DEM 与 Sentinel-2 影像对齐到 10m 统一网格。",
    [
        ("CRS_MISMATCH","输入坐标系不一致","先统一重投影或在参数中声明目标 CRS"),
        ("INVALID_PARAMETER","目标分辨率或参考图层缺失","指定参考栅格或显式给出目标网格参数"),
    ],
    prereqs=["作为网格修复器，建议在任何多输入栅格运算前执行。"],
),
"rs:resample": E(
    "栅格重采样：最近邻/双线性/立方卷积改变栅格分辨率，分类图用最近邻保持类别编码。",
    ["任意地物"],
    ["分辨率统一","金字塔生产"],
    ["重采样方法","分辨率变换"],
    ["GIS 原理"],
    "把 30m 土地覆盖图最近邻重采样到 250m 并检查类别占比漂移。",
    [("INVALID_PARAMETER","不支持的 resample 方法","resampling 取 near/bilinear/cubic/cubicspline/lanczos/average/mode/rms（分类图用 near）")],
    notes="类别图必须用最近邻，避免类别值被插值污染。",
),
"rs:mosaic": E(
    "影像镶嵌：把多幅相邻影像拼接为一幅，重叠区按输入顺序合并，无羽化/接缝线处理；输出大区域底图。",
    ["任意地物"],
    ["区域底图生产","分幅成果拼接"],
    ["镶嵌","重叠区合并"],
    ["遥感数字图像处理"],
    "把 4 景相邻 Sentinel-2 镶嵌为全市底图并检查接缝色差。",
    [
        ("CRS_MISMATCH","输入影像坐标系不一致","先统一重投影再镶嵌"),
        ("GRID_MISMATCH","输入分辨率不一致","先 rs:resample 统一分辨率"),
    ],
    limitations_extra=["仅处理各输入的第 1 波段；多波段数据需先按波段拆分或改用支持多波段的流程。",
                       "要求所有输入 CRS 一致。"],
),
"rs:morphology": E(
    "形态学运算：腐蚀/膨胀/开闭运算处理二值或灰度栅格，常用于掩膜修整与对象形状整形。",
    ["任意地物"],
    ["云掩膜修补","建筑斑块整形"],
    ["腐蚀","膨胀","开闭运算"],
    ["数字图像处理"],
    "对水体二值图做开运算去除细碎误检斑块。",
    [("INVALID_PARAMETER","结构元尺寸非法","使用大于 1 的奇数窗口")],
),
"rs:fill_holes": E(
    "孔洞填充：把类别图或掩膜内部完全闭合的孔洞按周边类别填充，修复分类碎洞。",
    ["任意地物"],
    ["分类图后处理","水体掩膜修复"],
    ["孔洞填充","连通区域"],
    ["遥感数字图像处理"],
    "填充土地覆盖图中的孤立孔洞并评估面积变化。",
    [("INVALID_PARAMETER","最大孔洞面积限制过小","实现无条件填充所有闭合孔洞（无面积阈值旋钮）；若需保留大孔洞，先以掩膜把它们排除在输入之外")],
),
"rs:sieve": E(
    "筛除（sieve）：移除小于指定像元数的孤立斑块，压制椒盐噪声，保持大类斑块。",
    ["任意地物"],
    ["分类图去噪","细碎斑块清理"],
    ["斑块筛除","最小图斑"],
    ["遥感数字图像处理"],
    "对 K-Means 分类结果执行 8 像元筛除并对比斑块数变化。",
    [("INVALID_PARAMETER","阈值像元数设置过大导致真实小图斑被删","按最小制图图斑标准设置")],
),
"rs:majority_filter": E(
    "多数值滤波：以邻域多数类别替换中心像元，平滑分类图同时保持边界，是分类后处理的常用手段。",
    ["任意地物"],
    ["分类图平滑","类别噪声抑制"],
    ["多数滤波","邻域投票"],
    ["遥感数字图像处理"],
    "用 3x3 多数滤波平滑分类图并统计边界像元变化。",
    [("INVALID_PARAMETER","窗口尺寸非法","使用大于 1 的奇数窗口")],
),
"rs:connected_components": E(
    "连通组件标记：对二值栅格标记连通斑块并编号，输出斑块 ID 图与面积属性。",
    ["水体","建筑","烧迹地"],
    ["斑块计数与编号","洪水斑块追踪"],
    ["连通性","斑块标记","四邻域/八邻域"],
    ["GIS 原理"],
    "标记洪水淹没斑块并统计面积大于 1 公顷的斑块数量。",
    [("INVALID_PARAMETER","连通性规则与数据不匹配","按目标形态选择 4/8 邻域")],
),
"rs:local_extrema": E(
    "局部极值检测：在窗口内标记局部极大/极小值点，用于峰值点与坑穴识别。",
    ["地形","温度场"],
    ["山脊点识别","城市热岛峰值检测"],
    ["局部极值","窗口分析"],
    ["数字图像处理"],
    "在地表温度图上标记热岛核心峰值点。",
    [("INVALID_PARAMETER","窗口过小导致大量伪极值","增大窗口并叠加阈值过滤")],
),
"rs:focal_stats": E(
    "焦点统计：对每个像元的邻域计算均值/方差/多数等统计量，实现连续场平滑与邻域特征生产。",
    ["任意地物"],
    ["邻域特征生产","景观格局分析"],
    ["焦点统计","邻域分析","卷积窗口"],
    ["GIS 原理"],
    "计算 5x5 邻域 NDVI 标准差图刻画植被空间异质性。",
    [("INVALID_PARAMETER","窗口或统计方法参数非法","检查 window 为奇数且 statistic 在枚举内")],
),
"rs:proximity": E(
    "proximity 距离栅格：计算每个像元到目标要素的欧氏距离（像素单位），生产可达性/影响区分析图层；按像元尺寸换算为地面距离。",
    ["河流","道路","居民点"],
    ["河流缓冲分析","城市设施可达性"],
    ["欧氏距离","缓冲区"],
    ["GIS 原理"],
    "生成距最近河流距离图，按像元尺寸把 500m 折算为像素阈值后划定缓冲带。",
    [("INVALID_PARAMETER","输入掩膜含非 0/1 有限值，或 band/connectivity 参数非法","先用 rs:threshold_raster 或 rs:recode 归一化为严格 0/1 掩膜，并确认 band/connectivity 参数")],
    prereqs=["输出距离以像素为单位；需要地面距离时必须按输入像元尺寸换算。"],
),
"rs:rasterize": E(
    "矢量转栅格：按属性字段把面/线/点要素烧录到参考网格，生成类别或掩膜栅格。",
    ["行政区划","地块","道路"],
    ["样本掩膜生产","参考数据栅格化"],
    ["栅格化","属性烧录"],
    ["GIS 原理"],
    "把耕地地块矢量按作物类别栅格化为分类参考图。",
    [
        ("CRS_MISMATCH","矢量与参考网格坐标系不一致","先重投影矢量或声明目标 CRS"),
        ("INVALID_PARAMETER","属性字段类型不支持","使用数值或类别型字段"),
    ],
    prereqs=["需要指定与目标输出一致的参考网格。"],
),
"rs:recode": E(
    "类别重编码：按映射表把旧类别值映射为新值（合并/二值化/重排序），不改几何只改编码。",
    ["任意地物"],
    ["类别体系归并","二值掩膜生成"],
    ["重编码","类别映射"],
    ["GIS 原理"],
    "把 10 类土地覆盖归并为 5 大类并生成映射对照表。",
    [("INVALID_PARAMETER","映射表中引用了不存在的源类别","核对类别编码与映射表")],
),
"rs:threshold_raster": E(
    "单一阈值二值化：支持 manual/Otsu/percentile/statistical 阈值，可做形态学清理与最小图斑过滤，输出二值掩膜。",
    ["植被","水体","温度场"],
    ["NDVI 阈值提取植被","热异常分级"],
    ["阈值分割","二值化","分级"],
    ["遥感数字图像处理"],
    "以 NDWI>0.3 提取水面并评估与 MNDWI 结果的差异。",
    [("INVALID_PARAMETER","未知的 thresholdMethod 值","thresholdMethod 从 manual/otsu/percentile/statistical 中选择")],
),
"rs:zonal_stats": E(
    "分区统计：按矢量分区计算内部像元的 min/max/mean/stddev/median 与有效像元数，输出区域属性表。",
    ["行政区","流域","地块"],
    ["行政区指标统计","地块产量评价"],
    ["分区统计","区域均值"],
    ["GIS 原理"],
    "按乡镇统计 NDVI 均值并生成长势排名表。",
    [
        ("CRS_MISMATCH","分区矢量缺少 CRS，或无法建立到值栅格 CRS 的转换","为矢量图层声明正确 CRS，或先用矢量重投影工具生成带 CRS 输入；无需 rs:align（它只处理栅格）"),
        ("INVALID_PARAMETER","bands 不是 1-based 整数数组、波段越界，或 zoneField/bands/median 等实参类型错误","统计量集合固定为 count/min/max/mean/stddev，median 为布尔开关；无统计量名称参数。把 bands 改为 1-based 整数数组并检查 zoneField/median 类型"),
    ],
    prereqs=["分区矢量可使用不同 CRS；算子会自动重投影到值栅格 CRS（缺失 CRS 会拒绝），无需先用 rs:align。"],
),
"rs:quality_mosaic": E(
    "生产级质量镶嵌：辐射均衡、接缝线、羽化过渡与逐像素来源溯源，输出分块原子化 GeoTIFF、金字塔与质量报告。",
    ["大区域底图生产","省级/国家级镶嵌制图"],
    ["生产级影像镶嵌","带溯源要求的产品底图"],
    ["影像镶嵌","接缝线","羽化过渡","直方图匹配/辐射均衡","数据溯源"],
    ["遥感数字图像处理","摄影测量与遥感"],
    "对两景重叠影像分别执行 rs:mosaic 与 rs:quality_mosaic，比较接缝处的辐射差异与过渡带，并读取质量报告与逐像素来源层。",
    [
        ("INVALID_PARAMETER","缺少必需参数 inputs/output，或 method、balancing.rejectPolicy、blending.mode 枚举非法、bandCount 超过最小输入波段数","按 schema 校正参数与枚举值，bandCount 取不超过最小输入波段数的值"),
        ("GRID_MISMATCH","输入未共配准到同一 CRS/像素网格（CRS、像素尺寸、Y 方向或旋转/剪切不一致），或云掩模与场景地理配准不符","先将各输入重投影/重采样到同一参考网格，并修正云掩模的地理配准"),
        ("DATASET_NOT_FOUND","输入栅格路径不存在或无法用 GDAL 打开","检查输入路径与文件完整性"),
        ("EXECUTION_FAILED","辐射均衡被拒（增益异常且 rejectPolicy 为 fail），或拼接瓦片读写与输出发布失败","放宽 balancing.minGain/maxGain 或改用 rejectPolicy=drop，并确认输出目录可写"),
    ],
    prereqs=["输入影像需带地理参考且 CRS/网格可对齐：辐射均衡与接缝线生成在合成阶段完成，几何配准需在上游完成。"],
    notes="需要辐射均衡与接缝线场景；简单快速拼接用 rs:mosaic。",
    limitations_extra=["输出为分块原子化 GeoTIFF 并附金字塔与质量报告：分块布局与接缝线走向由实现决定，重跑在相同输入下保持一致，但接缝位置不应被下游硬编码依赖。"],
),
"rs:register_images": E(
    "跨模态（光学-SAR）影像配准：匹配、拟合、重采样到参考框架并报告 CE90/残差场质量，拒配时 fail-closed 不写输出，低置信结果标记待审。",
    ["光学-SAR 跨模态叠合区"],
    ["跨模态影像配准","变化检测前的几何统一"],
    ["影像配准","特征匹配","CE90 精度评定","残差场","重采样"],
    ["摄影测量与遥感","微波遥感"],
    "对光学与 SAR 影像执行跨模态配准，读取 CE90 与残差场报告，并验证拒配（fail-closed）路径不产出结果文件。",
    [
        ("COREGISTRATION_FAILED","跨模态匹配被拒（too_few_matches、flat_region、low_peak_snr 等），或共识内点少于 3 个、仿射拟合失败","更换 metric（如 mutual_information）、检查两景重叠与辐射差异后重试"),
        ("DATASET_NOT_FOUND","source 或 reference 栅格无法用 GDAL 打开，或读取其 band 1 失败","确认两幅影像路径正确且可被 GDAL 读取"),
        ("INVALID_PARAMETER","缺少必需参数 source、reference 或 output","补齐三个必需参数"),
        ("EXECUTION_FAILED","仿射求解后的重采样 warp 失败，或输出 GeoTIFF 创建/写入失败","检查输出路径可写、磁盘空间与 GDAL 驱动可用性"),
    ],
    prereqs=["Source and reference rasters readable by GDAL"],
    notes="输出配准结果与 CE90/残差场质量报告；低置信结果标记待审。",
    limitations_extra=["拒配时 fail-closed 不写输出：宁缺毋滥；低置信配准结果会标记待审，不声称达到标称精度。","配准精度报告（CE90/残差场）基于匹配点拟合，不等于全图逐像元几何精度。"],
),
"rs:stack_register": E(
    "多景影像堆栈配准：对成对平移观测做全局平移最小二乘平差，输出各景偏移与回路闭合漂移指标（最大/RMS 边残差），断开景被报告而非静默丢弃。",
    ["多时相堆栈生产区"],
    ["时序堆栈构建前的平移配准"],
    ["全局平移平差","最小二乘","回路闭合漂移","边残差"],
    ["遥感数字图像处理"],
    "对多景影像执行堆栈配准，解读回路闭合漂移指标（最大/RMS 边残差）并定位被报告的断开景。",
    [
        ("COREGISTRATION_FAILED","成对观测约束不足，平差解算被拒（观测为空、控制几何退化或超出场景上限）","用 rs:register_images 补齐成对 tx/ty 观测，或拆分场景集后重试"),
        ("INVALID_PARAMETER","缺少必需参数 scenes 或 observations","传入场景 id 数组与成对观测数组"),
        ("EXECUTION_FAILED","解算报告 sidecar（reportPath）原子写入失败","检查报告路径可写后重试"),
    ],
    prereqs=["Pairwise translations measured by rs:register_images (or the agent tool)"],
    notes="仅处理成对平移观测（无旋转/缩放）。",
    limitations_extra=["仅估计全局平移：旋转、缩放与局部形变需上游处理；断开景被显式报告而非静默丢弃，闭合漂移超阈值时应人工复核。"],
),
}

# --- 数据导入 io --------------------------------------------------------------
IO = {
"rs:landsat_import": E(
    "Landsat 数据导入：读取 Landsat 系列（5/7/8/9）产品包，自动解析元数据完成定标、角度与 QA 波段组织。",
    ["任意地物"],
    ["Landsat 存档数据处理入口","长时序生产的标准化输入"],
    ["Landsat 产品结构","元数据解析","辐射定标"],
    ["遥感数据处理"],
    "导入 Landsat 8 Collection 2 产品包并输出 TOA 反射率与 QA 掩膜。",
    [("DATASET_NOT_FOUND","产品包文件缺失或命名不合规","检查 MTL 元数据文件与产品目录结构")],
),
"rs:sentinel2_import": E(
    "Sentinel-2 数据导入：解析 SAFE/JP2 产品包，输出多波段反射率（含 10/20/60m 多分辨率组织）与 SCL 掩膜。",
    ["任意地物"],
    ["Sentinel-2 处理入口","红边/SWIR 应用数据准备"],
    ["SAFE 格式","分辨率分级","SCL 场景分类"],
    ["遥感数据处理"],
    "导入 L1C 产品并组织 10m 四波段子集供后续指数计算。",
    [("DATASET_NOT_FOUND","SAFE 目录结构不完整","检查 Granule 与 MTD 元数据文件齐全")],
),
"rs:modis_import": E(
    "MODIS 数据导入：读取 MODIS HDF 产品（MOD13Q1 等），完成重投影与定标缩放（scale/offset），输出标准栅格。",
    ["植被","地表温度","积雪"],
    ["大区域低分辨率时序生产","全球产品本地化"],
    ["HDF 格式","Sinusoidal 投影","scale/offset"],
    ["遥感数据处理"],
    "导入一年 MOD13Q1 NDVI 并重投影到研究区 UTM 网格。",
    [
        ("DATASET_NOT_FOUND","HDF 文件缺失或损坏","检查下载文件完整性"),
        ("CRS_MISMATCH","目标投影参数缺失","显式指定目标 EPSG/WKT 与分辨率"),
    ],
),
"rs:modis_georeference": E(
    "MODIS 地理参考处理：把 Sinusoidal/Integerized 网格的 MODIS 数据重投影并几何对齐到用户网格。",
    ["任意地物（MODIS）"],
    ["MODIS 本地网格对齐","时序生产的网格统一"],
    ["重投影","几何对齐"],
    ["遥感数据处理"],
    "把 Sinusoidal 投影的 MODIS LST 对齐到区域 1km 网格。",
    [("CRS_MISMATCH","源/目标投影信息缺失","提供完整的目标 CRS 与变换参数")],
),
"rs:gaofen_import": E(
    "高分数据导入：读取 GF-1/2/6 PMS/WFV 与 GF-7 FWD/BWD L1A 产品包（CRESDA sidecar XML + TIFF），自动解析元数据、映射波段角色并标注太阳几何与定标系数。",
    ["任意地物"],
    ["高分系列数据处理入口","国内教学数据标准化导入"],
    ["CRESDA 产品结构","波段角色","辐射定标声明","太阳几何"],
    ["遥感数据处理"],
    "导入 GF-1 WFV 四波段影像并直接计算 NDVI（波段角色自动解析）。",
    [
        ("DATASET_NOT_FOUND","产品目录缺少 sidecar XML 或测量 TIFF","检查 CRESDA 产品包的 -MSS1.xml/-PAN1.xml 与同名 TIFF"),
        ("NOT_SUPPORTED","输入为 GF-3/GF-4/GF-5 等未适配家族","查看诊断原因；SAR/高光谱产品暂不支持"),
    ],
    prereqs=["离线可用：仅解析产品自带文件；大部分批次需另查发布定标表做 TOA 转换。"],
),
"rs:zy3_import": E(
    "资源三号数据导入：读取 ZY-3 TLC/NAD/FWD/BWD L1A 产品，自动区分全色/多光谱（按声明波段清单），映射波段角色并标注元数据。",
    ["任意地物"],
    ["资源三号立体测绘数据处理","教学立体观察数据准备"],
    ["ZY-3 产品结构","全色/多光谱区分","波段角色"],
    ["遥感数据处理"],
    "导入 ZY-3 NAD 多光谱四波段并输出角色标注的多波段 GeoTIFF。",
    [
        ("DATASET_NOT_FOUND","sidecar XML 或 TIFF 缺失","检查 ZY3_NAD/TLC/FWD/BWD 命名产品包完整性"),
        ("NOT_SUPPORTED","ZY-1 02D/02E AHSI 高光谱家族不支持","高光谱产品暂不支持"),
    ],
),
"rs:hj_import": E(
    "环境减灾 CCD 数据导入：读取 HJ-1A/1B CCD 与 HJ-2A/B CCD L1A 产品，映射 B1–B4 波段角色并标注声明元数据。",
    ["植被","水体","灾区"],
    ["环境减灾数据处理入口","灾区快速 NDVI/水体提取"],
    ["HJ CCD 产品结构","波段角色","16m/30m 分辨率"],
    ["遥感数据处理"],
    "导入 HJ-1A CCD 四波段并计算大区域 NDVI。",
    [
        ("DATASET_NOT_FOUND","sidecar XML 或 TIFF 缺失","检查 HJ1A/HJ1B/HJ2A/HJ2B-CCD 命名产品包完整性"),
        ("NOT_SUPPORTED","HJ-1 IRS 或 HJ-2 HSI 载荷不支持","仅支持 CCD 光学相机产品"),
    ],
),
"rs:cn_product_import": E(
    "国产卫星产品统一导入：自动识别 GF-1/2/6/7、ZY-3、ZY-1 02C、HJ-1/2 CCD 家族，走标准化导入计划（识别→检查→校验→组成解析→角色映射→可选定标→堆栈→溯源）。",
    ["任意地物"],
    ["不确定产品家族时的统一入口","Agent 自动化数据准备"],
    ["产品识别","sidecar 世代检测","传感器画像","可选定标","导入溯源"],
    ["遥感数据处理"],
    "对混合目录中的国产产品统一调用导入，从结果判断完整性与缺失声明字段。",
    [
        ("DATASET_NOT_FOUND","无法解析 sidecar/TIFF 组成","按结果中 missingConstituents 补齐产品文件"),
        ("NOT_SUPPORTED","产品家族未被适配","结果携带具体原因；不回退到通用栅格读取"),
        ("INVALID_PARAMETER","apply_calibration=true 但部分波段缺定标系数","查看 bandsMissingCoefficients；改用发布定标表或不定标"),
    ],
    prereqs=["离线可用：仅解析产品自带文件；传感器画像来自 data/products/sensor_profiles。"],
),
}

ENRICHMENT = {}
for family_dict in (OPTICAL, SPECTRAL, SAR, TERRAIN, TEMPORAL, CLASSIFICATION, CHANGE, OBIA, HYPER, RASTER_SPATIAL, IO):
    for op_id, content in family_dict.items():
        if op_id in ENRICHMENT:
            raise SystemExit(f"duplicate enrichment entry: {op_id}")
        ENRICHMENT[op_id] = content

def sidecar_paths():
    return sorted(CAP_DIR.glob("rs-*.json"))

def id_from_path(path: Path) -> str:
    return "rs:" + path.stem[len("rs-"):].replace("-", "_")

def apply(check: bool) -> int:
    problems = []
    enriched = 0
    for path in sidecar_paths():
        op_id = id_from_path(path)
        entry = ENRICHMENT.get(op_id)
        doc = json.loads(path.read_text(encoding="utf-8"))
        if entry is None:
            problems.append(f"{op_id}: no authored enrichment (coverage must be 115/115)")
            continue
        for failure in entry["failure_modes"]:
            if failure["code"] not in CLOSED_CODES:
                problems.append(f"{op_id}: failure code '{failure['code']}' not in closed vocabulary")
        # PSB-2 (swarm review 2026-11-04): --check used to mutate an in-memory
        # copy and never look at it again, so a drifted sidecar (edited by
        # hand, rewritten by gen-meta, or simply never enriched) passed the
        # gate green — the check verified only coverage, not CONTENT. Snapshot
        # the parsed document before the mutation and compare the two after:
        # any authored key that differs is drift and must fail the gate, so
        # re-running without --check is the only way to clear it. Key ORDER is
        # a serialization concern (gen-meta normalizes it), so both sides are
        # dumped with sort_keys=True.
        original = copy.deepcopy(doc)
        cap = doc.setdefault("capability", {})
        cap["summary"] = entry["summary"]
        cap["applicability"] = entry["applicability"]
        cap["teaching_use"] = entry["teaching_use"]
        cap["failure_modes"] = entry["failure_modes"]
        merged = list(cap.get("prerequisites", []))
        for extra in entry["prerequisites_extra"]:
            if extra not in merged:
                merged.append(extra)
        cap["prerequisites"] = merged
        merged_limits = list(cap.get("limitations", []))
        for extra in entry.get("limitations_extra", []):
            if extra not in merged_limits:
                merged_limits.append(extra)
        cap["limitations"] = merged_limits
        if entry.get("grid"):
            # Authored grid requirement (review P1): the operator metadata
            # demands co-registration but its contract under-declares it.
            # deriveCapabilityBlock ORs the authored flag with the derived one.
            cap.setdefault("crs", {})["requires_shared_grid"] = True
        enriched += 1
        if check:
            before = json.dumps(original, sort_keys=True, ensure_ascii=False)
            after = json.dumps(doc, sort_keys=True, ensure_ascii=False)
            if after != before:
                old_cap = original.get("capability", {})
                drifted = sorted(
                    key for key in set(cap) | set(old_cap)
                    if cap.get(key) != old_cap.get(key))
                problems.append(
                    f"{op_id}: capability block drifted from the authored enrichment "
                    f"(keys: {', '.join(drifted)}) — re-run without --check to apply")
        else:
            path.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    missing = [p.name for p in sidecar_paths() if id_from_path(p) not in ENRICHMENT]
    if missing:
        problems.append(f"missing enrichment for {len(missing)} operators: {', '.join(missing)}")
    for problem in problems:
        print("problem:", problem, file=sys.stderr)
    mode = "checked" if check else "applied"
    print(f"{mode}: {enriched}/{len(ENRICHMENT)} authored entries; {len(sidecar_paths())} sidecars on disk")
    return 0 if not problems else 1


# --- 关系图（authored 数据，gen-meta 只维护 requires_shared_grid） -------------

def _pairs(ids):
    out = []
    for i, a in enumerate(ids):
        for b in ids[i + 1:]:
            out.append([a, b])
    return out

_ATMOS_CORRECTORS = [
    "rs:atmospheric_correction", "rs:atmospheric_dos1",
    "rs:atmospheric_dos2", "rs:atmospheric_quac",
]
_FUSION_METHODS = [
    "rs:fusion_brovey", "rs:fusion_gram_schmidt", "rs:fusion_ihs",
    "rs:fusion_linear", "rs:fusion_pca",
]
_CHANGE_METHODS = [
    "rs:change_difference", "rs:change_ratio", "rs:change_log_ratio",
    "rs:change_cva", "rs:change_cva_angle", "rs:change_mad", "rs:change_irmad",
    "rs:change_sam", "rs:change_normalized_difference",
]

CHAINS = [
    # 光学校正是指数计算的事实前置（输入辐射状态不达标时触发）
    {"from": "rs:atmospheric_correction", "to": "rs:spectral_index",
     "when": {"radiometric_state": ["digital_number", "radiance", "toa_reflectance"]},
     "why": "指数计算需要地表反射率；DN/TOA 输入先做大气校正"},
    {"from": "rs:atmospheric_correction", "to": "rs:ndvi",
     "when": {"radiometric_state": ["digital_number", "radiance", "toa_reflectance"]},
     "why": "NDVI 物理意义依赖地表反射率"},
    {"from": "rs:atmospheric_correction", "to": "rs:evi",
     "when": {"radiometric_state": ["digital_number", "radiance", "toa_reflectance"]},
     "why": "EVI 对大气干扰敏感，需反射率输入"},
    {"from": "rs:atmospheric_correction", "to": "rs:ndwi",
     "when": {"radiometric_state": ["digital_number", "radiance", "toa_reflectance"]},
     "why": "水体指数需要可比的反射率量纲"},
    {"from": "rs:atmospheric_correction", "to": "rs:mndwi",
     "when": {"radiometric_state": ["digital_number", "radiance", "toa_reflectance"]},
     "why": "MNDWI 需要地表反射率输入"},
    {"from": "rs:atmospheric_correction", "to": "rs:ndbi",
     "when": {"radiometric_state": ["digital_number", "radiance", "toa_reflectance"]},
     "why": "NDBI 需要地表反射率输入"},
    {"from": "rs:atmospheric_correction", "to": "rs:savi",
     "when": {"radiometric_state": ["digital_number", "radiance", "toa_reflectance"]},
     "why": "SAVI 需要地表反射率输入"},
    # 辐射定标链
    {"from": "rs:dn_to_radiance", "to": "rs:radiometric_calibration",
     "when": {"calibration_chain": ["true"]},
     "why": "DN→辐亮度后继续做 TOA/地表反射率换算"},
    # 变化检测的特征前置
    {"from": "rs:spectral_index", "to": "rs:change_normalized_difference",
     "when": {"index_timeseries": ["true"]},
     "why": "先逐期计算指数再做归一化差值变化"},
    # SAR 链
    {"from": "rs:sar_calibrate", "to": "rs:sar_change",
     "when": {"radiometric_state": ["digital_number"]},
     "why": "SAR 变化检测必须在定标后的数据上进行"},
    {"from": "rs:sar_speckle", "to": "rs:sar_change",
     "when": {"speckle_filtered": ["false"]},
     "why": "未滤波时建议先做斑点抑制再做变化检测"},
    {"from": "rs:sar_calibrate", "to": "rs:sar_temporal_stats",
     "when": {"radiometric_state": ["digital_number"]},
     "why": "时序统计必须基于定标后数据"},
    # 分类链
    {"from": "rs:pca", "to": "rs:supervised_classification",
     "when": {"feature_reduction": ["pca"]},
     "why": "PCA 降维特征作为监督分类输入"},
    {"from": "rs:feature_stack", "to": "rs:supervised_classification",
     "when": {"feature_stack": ["ready"]},
     "why": "堆叠好的特征图层直接作为分类输入"},
    {"from": "rs:feature_normalize", "to": "rs:kmeans_classification",
     "when": {"feature_normalized": ["true"]},
     "why": "归一化后的特征改善聚类表现"},
    # 掩膜链（硬前置：应用掩膜必须先有掩膜）
    {"from": "rs:qa_mask", "to": "rs:apply_mask", "when": {},
     "why": "应用掩膜前需先生成质量/云掩膜"},
    # OBIA 硬前置链（无条件：特征与分类必须有对象与特征表）
    {"from": "rs:obia_segment", "to": "rs:obia_features", "when": {},
     "why": "对象特征必须基于已分割的对象图层"},
    {"from": "rs:obia_features", "to": "rs:obia_classify", "when": {},
     "why": "对象分类依赖对象特征表"},
    # 时序链
    {"from": "rs:temporal_index_series", "to": "rs:temporal_trend",
     "when": {"trend_analysis": ["true"]},
     "why": "趋势拟合以指数时序为输入"},
    {"from": "rs:temporal_index_series", "to": "rs:temporal_phenology",
     "when": {"phenology_analysis": ["true"]},
     "why": "物候参数以重构的指数时序为输入"},
    {"from": "rs:temporal_gap_fill", "to": "rs:temporal_phenology",
     "when": {"timeseries": ["gappy"]},
     "why": "含缺失的时序先补洞再提物候参数"},
    {"from": "rs:temporal_smooth", "to": "rs:temporal_phenology",
     "when": {"timeseries": ["noisy"]},
     "why": "含噪时序先平滑再提物候参数"},
    # 数据导入 → 校正
    {"from": "rs:sentinel2_import", "to": "rs:atmospheric_correction",
     "when": {"data_source": ["sentinel2_l1c"]},
     "why": "L1C 为 TOA 反射率，定量使用前需大气校正"},
    {"from": "rs:landsat_import", "to": "rs:atmospheric_correction",
     "when": {"data_source": ["landsat_l1"]},
     "why": "L1 产品定量使用前需大气校正"},
]

_SPECTRAL_INDEX_FACADE = [
    "rs:ndvi", "rs:evi", "rs:savi", "rs:ndwi", "rs:mndwi", "rs:ndbi",
]

EXCLUSIVE = (
    _pairs(_ATMOS_CORRECTORS)
    + [[ "rs:spectral_index", op ] for op in _SPECTRAL_INDEX_FACADE]
    + [[ "rs:image_enhancement", "rs:contrast_stretch" ]]
    + _pairs(_FUSION_METHODS)
    + [[ "rs:image_fusion", m ] for m in _FUSION_METHODS]
    + _pairs(_CHANGE_METHODS)
    + [[ "rs:change_detection", m ] for m in _CHANGE_METHODS]
)

def sync_relations() -> int:
    """把 authored 的 chains/exclusive 写入 capability_relations.json，
    保留 gen-meta 维护的 requires_shared_grid / grid_fixer。幂等。"""
    path = CAP_DIR / "capability_relations.json"
    if path.exists():
        doc = json.loads(path.read_text(encoding="utf-8"))
    else:
        doc = {}
    doc["schema_version"] = 1
    doc["chains"] = CHAINS
    doc["exclusive"] = EXCLUSIVE
    doc.setdefault("requires_shared_grid", [])
    doc.setdefault("grid_fixer", "rs:align")
    path.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"relations: {len(CHAINS)} chains, {len(EXCLUSIVE)} exclusive pairs")
    return 0

if __name__ == "__main__":
    # PSB-2 (swarm review 2026-11-04): the header used to document a --strict
    # gate that was never implemented, so passing it did nothing at all — and
    # without --check it fell through to APPLY (writing every sidecar) instead
    # of gating. The doc line is gone; anything unrecognized is refused loudly
    # rather than silently reinterpreted.
    argv = sys.argv[1:]
    if "--relations" in argv:
        sys.exit(sync_relations())
    unknown = [a for a in argv if a != "--check"]
    if unknown:
        print(f"refused: unknown argument(s): {' '.join(unknown)} (usage: --check)",
              file=sys.stderr)
        sys.exit(2)
    sys.exit(apply("--check" in argv))
