/***************************************************************************
 * rs_spectral_index_operator.cpp  —  Spectral index RSOperator
 ***************************************************************************/
#include "rs_spectral_index_operator.h"

#include "data/band_role.h"
#include "geospatial/util/resource_uri.h"
#include "operators/framework/rs_json_params.h"
#include "operators/framework/json_params_converter.h"  // jsonValueFromQJson (arch-debt-layer2: header moved here from processing/framework)
#include "data/scientific_contracts.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "operators/algorithms/satellite_products.h"
#include "operators/algorithms/spectral_indices.h"
#include "data/raster/math_utils.h"

#include "operators/algorithms/temporal/temporal_band_roles.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "data/raster_grid_compat.h"
#include "data/raster/gdal_grid_compat.h"
#include "data/raster/gdal_multiband_block_stream.h" // GdalStreamingOutput + Tile

#include "platform/portable.h" // UTF-8 <-> fs::path boundary (ACP-safe on Windows)
#include <qgsdatasourceresolver.h>

#include <QCryptographicHash>
#include <QString>

#include <filesystem>
#include <map>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if !defined( _WIN32 )
#include <sys/stat.h>
#endif

#include <gdal.h>
#include <cpl_vsi.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <atomic>
#include <limits>
#include <optional>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

namespace {

bool spectralInputExists( const std::string &path )
{
    // GDAL's curl handlers can keep ranges across dataset closes. Start each
    // reopened network input with fresh ranges, even at an unchanged URL.
    if ( path.rfind( "/vsi", 0 ) == 0 &&
         ( sicnu::geo::ResourceUri::parse( path ).kind == sicnu::geo::ResourceKind::VsiRemote ||
           path.rfind( "/vsicurl?", 0 ) == 0 ) )
        VSICurlPartialClearCache( path.c_str() );
    return fileExists( path );
}

const std::vector<std::string> s_indices = {
    "NDVI", "EVI", "SAVI", "NDWI", "NDBI", "MNDWI",
    "NBR", "dNBR", "BSI", "NDRE", "CI", "NDSI", "NDTI",
    "GNDVI", "NDMI", "MSAVI", "ARVI", "EVI2", "BAI", "UI", "BUI"
};

} // anonymous namespace

Json::Value RsSpectralIndexOperator::schema() const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input multi-band raster");
    props["output"] = makeOutputParam("output", "Output single-band index raster", "tif");
    props["index"] = makeEnumParam("index", "Spectral index to compute", s_indices, "NDVI");
    props["nir"] = makeIntegerParam("nir", "1-based NIR band number (optional; when omitted, resolved from the input's product band roles)", 4);
    props["red"] = makeIntegerParam("red", "1-based Red band number (optional; when omitted, resolved from the input's product band roles)", 3);
    props["green"] = makeIntegerParam("green", "1-based Green band number (optional; when omitted, resolved from the input's product band roles)", 2);
    props["blue"] = makeIntegerParam("blue", "1-based Blue band number (optional; when omitted, resolved from the input's product band roles)", 1);
    props["swir"] = makeIntegerParam("swir", "1-based SWIR/SWIR1 band number (optional; when omitted, resolved from the input's product band roles)", 5);
    props["swir2"] = makeIntegerParam("swir2", "1-based SWIR2 band number (optional; when omitted, resolved from the input's product band roles)", 6);
    props["rededge"] = makeIntegerParam("rededge", "1-based RedEdge band number (optional; when omitted, resolved from the input's product band roles)", 5);
    props["postfire"] = makeRasterParam("postfire", "Optional post-fire raster path for dNBR computation", false);
    // Optional: multiplicative (stored * scale = unit reflectance). No default
    // so an omitted key stays omitted — 0 is not a valid scale.
    props["scale"] = makeNumberParam("scale",
        "multiplicative scale that maps stored pixels to unit reflectance, e.g. 0.0001 for Landsat Collection 2 DN");
    props["scale"].removeMember("default");
    props["offset"] = makeNumberParam("offset",
        "additive offset in stored-value space; physical = (stored - offset) * scale / unit-reflectance normalization");
    props["offset"].removeMember("default");

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeRasterParam("output", "Output raster path");
    outputs["index"] = makeStringParam("index", "Computed index name", "");
    outputs["width"] = makeIntegerParam("width", "Output width", 0);
    outputs["height"] = makeIntegerParam("height", "Output height", 0);

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"input", "output", "index"});
    return root;
}

Json::Value RsSpectralIndexOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append("spectral");
    meta["tags"].append("ndvi");
    meta["tags"].append("evi");
    meta["tags"].append("nbr");
    meta["tags"].append("dnbr");
    meta["tags"].append("bsi");
    meta["tags"].append("ndre");
    meta["tags"].append("ci");
    meta["tags"].append("ndsi");
    meta["tags"].append("ndti");
    meta["tags"].append("gndvi");
    meta["tags"].append("ndmi");
    meta["tags"].append("msavi");
    meta["tags"].append("arvi");
    meta["tags"].append("evi2");
    meta["tags"].append("bai");
    meta["tags"].append("ui");
    meta["tags"].append("bui");
    meta["tags"].append("vegetation");
        meta["task"] = "index-computation";
        meta["notes"] = "Role-resolved spectral indices (NDVI, EVI, SAVI, NDWI, NDBI, MNDWI). NIR/Red resolve by SICNU_BAND_ROLE when present, otherwise explicit band numbers. First analysis step after preprocessing in most workflows.";
    meta["gpu"] = false;
    meta["purpose"] = "Derive vegetation, water, soil, snow, fire, or built-up indices from multispectral imagery.";
    meta["prerequisites"].append("Input raster must have sufficient bands for the selected index.");
    meta["workflowHints"].append("Apply atmospheric correction before computing indices for best results.");
    meta["limitations"].append("Band numbers are 1-based and must exist in the input raster. When a band "
                               "parameter is omitted, it is resolved from the input's SICNU_BAND_ROLE "
                               "product metadata (semantic band roles) instead of the positional default.");
    meta["limitations"].append("EVI and SAVI constants assume unit reflectance [0,1]. When the input "
                               "carries SICNU_NUMERIC_SCALE (stamped by rs:landsat_import / "
                               "rs:sentinel2_import for verbatim DN-scale Level-2 stacks), or when "
                               "params.scale is a finite multiplicative scale (e.g. 0.0001 for "
                               "Landsat Collection 2 DN), the participating bands are mapped to "
                               "unit reflectance for the computation; an explicit scale param wins "
                               "over the metadata stamp. Ratio indices are scale-invariant and "
                               "inputs are never rescaled on disk.");
    meta["limitations"].append("SICNU_NUMERIC_OFFSET (Sentinel-2 L2A baseline >= 04.00 "
                               "BOA_ADD_OFFSET = -1000, Landsat C2 REFLECTANCE_ADD = -0.2) is "
                               "honoured for EVERY index: scale cancels in ratio indices but a "
                               "non-zero offset does not, so bands are un-offset "
                               "(physical = (stored - offset)/scale) before the formula. An "
                               "explicit offset param (stored-value space) wins over the stamp; "
                               "a dNBR postfire raster uses its own declared offset.");
    meta["limitations"].append("MSAVI, EVI2 and BAI are unit-reflectance-anchored like EVI/SAVI; without "
                               "declared scale metadata they fall back to the same documented magnitude "
                               "heuristic (grid-and-radiometric-policy §2), which can misfire on all-dark "
                               "DN scenes — declare the scale for honest results.");
    meta["facadeOf"] = "rs:ndvi,rs:evi,rs:ndwi,rs:savi,rs:ndbi,rs:mndwi,rs:nbr,rs:dnbr,rs:bsi,rs:ndre,rs:ci,rs:ndsi,rs:ndti";
    return meta;
}

Json::Value RsSpectralIndexOperator::executionEstimate() const {
    // Streaming (#664): 256x256 row-blocks; the worst-case index (EVI/BSI,
    // dNBR) keeps 4 input block buffers + 1 output block in flight — about
    // 5 * 256 * 256 * 4 bytes = 1.25 MiB, rounded up to 2 MiB with overhead.
    Json::Value est(Json::objectValue);
    est["tileWidth"] = 256;
    est["tileHeight"] = 256;
    est["estimatedRamBytes"] = 2097152;
    return est;
}

namespace spectral_index_detail {

/// @param allowIndexOverride  true only for the generic rs:spectral_index
///   operator. The facade aliases (rs:ndvi, rs:ndwi, ...) own their index
///   identity: an undeclared `index` param naming a different formula would
///   silently write e.g. MNDWI pixels under an rs:ndvi deliverable (provenance
///   drift), so aliases accept only the identity value and refuse the rest.
Json::Value runSpectralIndexCore(const std::string& defaultIndex,
                                 const Json::Value& params,
                                 RSOperatorContext& context,
                                 bool allowIndexOverride,
                                 const std::string &operatorId,
                                 const sicnu::operators::ChunkedRunOptions &options) {
    if (!params.isObject()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object");
    }

    const std::string inputPath = requireString(params, "input");
    const std::string outputPath = requireString(params, "output");
    std::string indexName = defaultIndex;
    if (params.isMember("index")) {
        const std::string requested = getEnum(params, "index", s_indices, defaultIndex);
        if (requested != defaultIndex && !allowIndexOverride) {
            throw RSOperatorError(
                ErrorCode::InvalidParameter,
                "This alias operator always computes " + defaultIndex
                    + "; refusing conflicting \"index\": \"" + requested
                    + "\" (use rs:spectral_index to select a formula)");
        }
        indexName = requested;
    }

    if (!spectralInputExists(inputPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "Input raster not found: " + inputPath);
    }

    // Explicit band parameters win; when omitted, bands are resolved from the
    // input's semantic band roles (SICNU_BAND_ROLE product metadata).
    const bool hasNir = params.isMember("nir");
    const bool hasRed = params.isMember("red");
    const bool hasGreen = params.isMember("green");
    const bool hasBlue = params.isMember("blue");
    const bool hasSwir = params.isMember("swir");
    const bool hasSwir2 = params.isMember("swir2");
    const bool hasRedEdge = params.isMember("rededge") || params.isMember("red_edge");

    const int nirExplicit = getInt(params, "nir", 4);
    const int redExplicit = getInt(params, "red", 3);
    const int greenExplicit = getInt(params, "green", 2);
    const int blueExplicit = getInt(params, "blue", 1);
    const int swirExplicit = getInt(params, "swir", 5);
    const int swir2Explicit = getInt(params, "swir2", 6);
    const int redEdgeExplicit = params.isMember("rededge")
                                    ? getInt(params, "rededge", 5)
                                    : getInt(params, "red_edge", 5);

    ensureGdalInit();

    GdalDatasetWrapper ds;
    if (!ds.open(QString::fromStdString(inputPath))) {
        throw RSOperatorError(ErrorCode::GdalError,
                              "Failed to open input raster: " + inputPath);
    }

    const int width = ds.width();
    const int height = ds.height();
    const int bandCount = ds.bandCount();

    // #680/#801: EVI/SAVI/EVI2/MSAVI/BAI carry additive constants anchored
    // to unit reflectance [0,1]. Reflectance products stacked at import keep
    // their stored DN-scale pixels (back-compat) and are stamped with
    // SICNU_NUMERIC_SCALE; a declared stamp resolves the domain outright.
    // Without a stamp the domain is resolved ONCE PER RASTER from a bounded
    // decimated statistics probe — NEVER per tile (#801: the old per-block
    // magnitude heuristic let adjacent tiles pick different index constants
    // and stripe the output at tile boundaries). Ratio-based indices are
    // scale-invariant and skip the resolution entirely; stored input pixels
    // are never rescaled on disk, and outputs stay in the index's native
    // [-1, ~1] range.
    const bool indexNeedsScale =
        (indexName == "EVI" || indexName == "SAVI" || indexName == "MSAVI" ||
         indexName == "EVI2" || indexName == "BAI");
    sicnu::contracts::NumericDomainContract numericDomain;
    double declaredScale = 0.0;
    bool hasDeclaredScale = false;
    if (void *datasetHandle = ds.dataset()) {
        GDALDatasetH dsH = static_cast<GDALDatasetH>(datasetHandle);
        // Band-level stamps first (a mixed Landsat stack stamps only its
        // reflectance bands — the dataset key is absent there); the dataset
        // key remains the fallback for single-contract stacks. Band-level
        // values must agree — disagreeing stamps resolve nothing (probe).
        // Without this the mixed-stack EVI/SAVI domain fell back to the
        // statistics probe and mis-anchored the additive constants
        // (review R2 P1-1).
        double bandLevelScale = 0.0;
        int bandLevelBands = 0;
        bool bandLevelUniform = true;
        for (int b = 1; b <= bandCount; ++b) {
            if (GDALRasterBandH band = GDALGetRasterBand(dsH, b)) {
                if (const char *rawBandScale = GDALGetMetadataItem(
                        band, SatelliteProducts::kNumericScaleKey, nullptr)) {
                    bool okB = false;
                    const double vB = QString::fromUtf8(rawBandScale).toDouble(&okB);
                    if (okB && std::isfinite(vB) && vB > 0.0) {
                        if (bandLevelBands == 0) {
                            bandLevelScale = vB;
                        } else if (std::abs(vB - bandLevelScale)
                                   > 1e-9 * std::abs(bandLevelScale)) {
                            bandLevelUniform = false;
                        }
                        ++bandLevelBands;
                    }
                }
            }
        }
        if (bandLevelBands > 0 && bandLevelUniform) {
            declaredScale = bandLevelScale;
            hasDeclaredScale = true;
        } else if (const char *rawScale = GDALGetMetadataItem(
                       dsH, SatelliteProducts::kNumericScaleKey, nullptr)) {
            bool ok = false;
            const double v = QString::fromUtf8(rawScale).toDouble(&ok);
            if (ok && std::isfinite(v) && v > 0.0) {
                declaredScale = v;
                hasDeclaredScale = true;
            }
        }
    }
    // #1740/#1755: the affine term of the scale contract —
    // physical = (stored - offset) / scale. Per-BandSource below (a dNBR
    // postfire raster may declare a different offset than the pre raster);
    // an explicit "offset" param overrides every source.
    std::optional<double> paramOffsetOverride;
    if (params.isMember("offset")) {
        if (!params["offset"].isNumeric()) {
            throw RSOperatorError(ErrorCode::TypeMismatch,
                                  "Parameter 'offset' must be a number");
        }
        const double o = params["offset"].asDouble();
        if (!std::isfinite(o)) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "Parameter 'offset' must be finite (stored-value space, "
                                  "physical = (stored - offset)/scale)");
        }
        paramOffsetOverride = o;
    }
    // Offset resolution order: explicit param > BAND-level stamp (the
    // per-band contract covers mixed stacks — thermal/QA bands stay clean)
    // > dataset-level stamp (single-contract stacks). @a bandNum 0 skips the
    // band level.
    const auto readDeclaredOffset = [&](GdalDatasetWrapper &dataset, int bandNum) -> double {
        if (paramOffsetOverride)
            return *paramOffsetOverride;
        if (void *handle = dataset.dataset()) {
            GDALDatasetH dsH = static_cast<GDALDatasetH>(handle);
            if (bandNum >= 1) {
                if (GDALRasterBandH band = GDALGetRasterBand(dsH, bandNum)) {
                    if (const char *rawBandOffset = GDALGetMetadataItem(
                            band, SatelliteProducts::kNumericOffsetKey, nullptr)) {
                        bool ok = false;
                        const double o = QString::fromUtf8(rawBandOffset).toDouble(&ok);
                        if (ok && std::isfinite(o))
                            return o;
                    }
                }
            }
            if (const char *rawOffset = GDALGetMetadataItem(
                    dsH, SatelliteProducts::kNumericOffsetKey, nullptr)) {
                bool ok = false;
                const double o = QString::fromUtf8(rawOffset).toDouble(&ok);
                if (ok && std::isfinite(o))
                    return o;
            }
        }
        return 0.0;
    };
    // Recipe/user override: `scale` is ALWAYS multiplicative for finite > 0
    // (stored * scale = unit reflectance), e.g. Landsat C2 0.0001 or scale=2
    // for ×2. domainFromDeclaredScale and SICNU_NUMERIC_SCALE use a divisor
    // (stored / divisor) — convert here with divisor = 1/v. Do NOT infer
    // convention from magnitude (scale>1 is still multiplicative, #945).
    // Explicit param wins over the stamp when both are present.
    if (params.isMember("scale")) {
        if (!params["scale"].isNumeric()) {
            throw RSOperatorError(ErrorCode::TypeMismatch,
                                  "Parameter 'scale' must be a number");
        }
        const double v = params["scale"].asDouble();
        if (!std::isfinite(v) || v <= 0.0) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "Parameter 'scale' must be a finite number > 0");
        }
        declaredScale = 1.0 / v;
        hasDeclaredScale = true;
    }
    if (!indexNeedsScale) {
        numericDomain = sicnu::contracts::defaultUnitDomain();
        // Ratio indices: the scale cancels in (a-b)/(a+b), but a NON-ZERO
        // offset does NOT (#1755) — BandSources still subtract it, and the
        // resolvedBy marker says which case ran.
        numericDomain.resolvedBy = QStringLiteral("not-needed-ratio-index");
    } else if (hasDeclaredScale) {
        numericDomain = sicnu::contracts::domainFromDeclaredScale(declaredScale);
    }
    // (The no-declared-scale branch runs below, after the participating
    // bands are resolved — the probe samples exactly those bands.)

    // Band resolution is delegated to the shared temporal resolver
    // (explicit > SICNU_BAND_ROLE > SWIR1/SWIR2 cross-fallback > positional
    // defaults) so single-scene and temporal-series operators cannot drift.
    int nirBand, redBand, greenBand, blueBand, swirBand, swir2Band, redEdgeBand;
    bool anyHardcodedFallback = false;
    auto resolveWithFlag = [&](const char *roleId, int explicitBand, bool hasExplicit) {
        if (hasExplicit)
            return explicitBand;
        bool fallback = false;
        const int band = sicnu::temporal::resolveBand(ds, QLatin1String(roleId), 0, &fallback);
        anyHardcodedFallback = anyHardcodedFallback || fallback;
        return band;
    };
    nirBand = resolveWithFlag("nir", nirExplicit, hasNir);
    redBand = resolveWithFlag("red", redExplicit, hasRed);
    greenBand = resolveWithFlag("green", greenExplicit, hasGreen);
    blueBand = resolveWithFlag("blue", blueExplicit, hasBlue);
    swirBand = resolveWithFlag("swir1", swirExplicit, hasSwir);
    swir2Band = resolveWithFlag("swir2", swir2Explicit, hasSwir2);
    redEdgeBand = resolveWithFlag("red_edge", redEdgeExplicit, hasRedEdge);

    // Degenerate-duplicate guard: a positional fallback that lands on the
    // same band as another *participating* role produces an all-constant
    // ratio (NBR on a 4-band stack: swir2 clamped onto band 4 == nir →
    // constant 0 with exit success). Checked per index over its participating
    // roles only — non-participating collisions are irrelevant. Refuse when a
    // duplicate pair involves at least one resolver-resolved role; two
    // explicitly-equal bands stay the caller's documented choice.
    {
        static const std::map<std::string, std::vector<std::string>> kParticipation = {
            {"NDVI", {"nir", "red"}},      {"EVI", {"nir", "red", "blue"}},
            {"SAVI", {"nir", "red"}},      {"NDWI", {"green", "nir"}},
            {"NDBI", {"swir1", "nir"}},    {"MNDWI", {"green", "swir1"}},
            {"NBR", {"nir", "swir2"}},     {"dNBR", {"nir", "swir2"}},
            {"BSI", {"swir1", "red", "nir", "blue"}},
            {"NDRE", {"nir", "red_edge"}}, {"CI", {"nir", "red_edge"}},
            {"NDSI", {"green", "swir1"}},  {"NDTI", {"swir1", "swir2"}},
            {"GNDVI", {"nir", "green"}},   {"NDMI", {"nir", "swir1"}},
            {"MSAVI", {"nir", "red"}},     {"ARVI", {"nir", "red", "blue"}},
            {"EVI2", {"nir", "red"}},      {"BAI", {"red", "nir"}},
            {"UI", {"swir2", "nir"}},      {"BUI", {"swir1", "nir", "red"}},
        };
        const std::pair<const char *, std::pair<int, bool>> roles[] = {
            {"nir", {nirBand, hasNir}},       {"red", {redBand, hasRed}},
            {"green", {greenBand, hasGreen}}, {"blue", {blueBand, hasBlue}},
            {"swir1", {swirBand, hasSwir}},   {"swir2", {swir2Band, hasSwir2}},
            {"red_edge", {redEdgeBand, hasRedEdge}},
        };
        const auto participating = kParticipation.find(indexName);
        if (participating != kParticipation.end()) {
            auto bandOf = [&](const std::string &role) {
                for (const auto &r : roles)
                    if (role == r.first)
                        return r.second;
                return std::make_pair(0, true);
            };
            const auto &needed = participating->second;
            for (size_t i = 0; i < needed.size(); ++i) {
                for (size_t j = i + 1; j < needed.size(); ++j) {
                    const auto a = bandOf(needed[i]);
                    const auto b = bandOf(needed[j]);
                    if (a.first != b.first || (a.second && b.second))
                        continue; // distinct bands, or both explicit
                    throw RSOperatorError(
                        ErrorCode::InvalidParameter,
                        "Band roles '" + needed[i] + "' and '" + needed[j]
                            + "' both resolved to band " + std::to_string(a.first)
                            + " on a " + std::to_string(bandCount)
                            + "-band input (role/positional fallback); " + indexName
                            + " would be a degenerate all-constant ratio. Pass "
                              "explicit band parameters, or stack the raster with "
                              "correct SICNU_BAND_ROLE metadata.");
                }
            }
        }
    }

    if (anyHardcodedFallback) {
        context.logWarning(
            "No semantic band roles (SICNU_BAND_ROLE) on the input and no "
            "explicit band parameters; assuming conventional band numbering. "
            "Verify with describe_dataset or pass band parameters explicitly.");
    }

    auto validateBand = [&](int bandNum, const std::string& label) {
        if (bandNum < 1 || bandNum > bandCount) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  label + " band " + std::to_string(bandNum) +
                                      " is out of range (1-" + std::to_string(bandCount) + ")");
        }
    };

    // No declared scale and a scale-sensitive index: resolve the numeric
    // domain ONCE from a bounded decimated whole-raster probe over the
    // participating bands (#801 — never per tile).
    if (indexNeedsScale && !hasDeclaredScale) {
        double observedMaxAbs = 0.0;
        int probeBands[3] = { nirBand, redBand, 0 };
        int probeBandCount = 2;
        if (indexName == "EVI")
            probeBands[probeBandCount++] = blueBand;
        const int probe = 32;
        bool hasNodataProbe[3] = { false, false, false };
        double nodataProbe[3] = { 0.0, 0.0, 0.0 };
        for (int b = 0; b < probeBandCount; ++b) {
            bool hasNd = false;
            const double nd = ds.bandNoDataValue(probeBands[b], &hasNd);
            nodataProbe[b] = nd;
            hasNodataProbe[b] = hasNd && std::isfinite(nd);
        }
        std::vector<float> window(static_cast<size_t>(probe) * probe);
        for (int ty = 0; ty < 4; ++ty) {
            const int y0 = height > probe ? (height - probe) * ty / 3 : 0;
            for (int tx = 0; tx < 4; ++tx) {
                const int x0 = width > probe ? (width - probe) * tx / 3 : 0;
                const int w = std::min(probe, width);
                const int h = std::min(probe, height);
                for (int b = 0; b < probeBandCount; ++b) {
                    if (!ds.readBandWindow(probeBands[b], x0, y0, w, h, window.data()))
                        continue;
                    for (int i = 0; i < w * h; ++i) {
                        const float v = window[static_cast<size_t>(i)];
                        if (!std::isfinite(v))
                            continue;
                        // Compare in float — the streaming path excludes
                        // sentinels as float too; a double compare would let
                        // sentinels without an exact float representation
                        // slip into the probe statistics (review FINDING).
                        if (hasNodataProbe[b] && v == static_cast<float>(nodataProbe[b]))
                            continue;
                        // Scale evidence is POSITIVE magnitudes only (#856):
                        // reflectance and DN domains are non-negative, so a
                        // finite negative value is either an undeclared
                        // sentinel (its magnitude folds positive under abs
                        // and falsely flips the scene into DN scale) or
                        // noise — never a reason to divide every pixel by
                        // the canonical DN divisor.
                        // #1740: measure magnitude on the UN-OFFSET value
                        // (stored - offset) — an offset-bearing DN scene
                        // otherwise looks brighter than its reflectance and
                        // the probe picks the wrong domain.
                        const float vv = v - static_cast<float>(readDeclaredOffset(ds, probeBands[b]));
                        if (vv > 0.0f)
                            observedMaxAbs = std::max(observedMaxAbs,
                                                      static_cast<double>(vv));
                    }
                }
            }
        }
        if (observedMaxAbs > 0.0) {
            numericDomain = sicnu::contracts::domainFromMaxAbsSample(observedMaxAbs);
        } else {
            // No finite probe evidence: keep the unit default but say so —
            // a silent unit assumption on a DN scene corrupts the constants
            // (adversarial review FINDING).
            numericDomain = sicnu::contracts::defaultUnitDomain();
            context.logWarning("Numeric-domain probe found no finite samples; "
                               "assuming unit reflectance for " + indexName +
                               ". Declare SICNU_NUMERIC_SCALE if this raster is "
                               "DN-scaled.");
        }
        context.logInfo("Numeric domain resolved by dataset statistics for " + indexName +
                        ": regime=" +
                        (numericDomain.isDnScale() ? std::string("dn_scale") : std::string("unit_reflectance")) +
                        ", observed_max_abs=" + std::to_string(observedMaxAbs) +
                        " (decimated whole-raster probe, resolved once)");
    }
    const bool applyNumericScale = numericDomain.isDnScale();
    const double numericScale = numericDomain.divisor;

    context.logInfo("Computing " + indexName + " from " + inputPath);
    if (applyNumericScale) {
        context.logInfo(indexName + " numeric domain: divisor="
                        + std::to_string(numericScale)
                        + " (resolved by "
                        + numericDomain.resolvedBy.toStdString() + ")"
                        + "; dividing the participating bands by it");
    }

    // A (dataset, band) pair with the band's finite NoData sentinel resolved
    // once. Blocks read through it apply the same normalization the
    // full-raster path used (sentinel / non-finite -> NaN) and, when the
    // numeric contract requires it (#680 scale, #1740/#1755 offset), the
    // affine normalization (finite values -> (v - offset) * invScale; the
    // ratio paths leave invScale at 1 and subtract only the offset — the
    // scale cancels in the ratio but the offset does not).
    struct BandSource
    {
        GdalDatasetWrapper *ds = nullptr;
        int band = 0;
        bool hasNodata = false;
        double nodata = 0.0;
        float invScale = 1.0f; // 1/SICNU_NUMERIC_SCALE when #680 applies, else 1
        float offset = 0.0f;   // stored-space SICNU_NUMERIC_OFFSET (#1740)
        bool applyTransform = false;
    };
    auto makeSource = [&](GdalDatasetWrapper &dataset, int bandNum,
                          bool applyScale = false) {
        BandSource src;
        src.ds = &dataset;
        src.band = bandNum;
        src.nodata = dataset.bandNoDataValue(bandNum, &src.hasNodata);
        if (src.hasNodata && !std::isfinite(src.nodata))
            src.hasNodata = false;
        if (applyScale && applyNumericScale)
            src.invScale = static_cast<float>(1.0 / numericScale);
        src.offset = static_cast<float>(readDeclaredOffset(dataset, bandNum));
        src.applyTransform = (src.invScale != 1.0f) || (src.offset != 0.0f);
        return src;
    };

    auto readTileBand = [&](const BandSource &src,
                            const sicnu::runtime::chunk::TileSpec &spec,
                            float *buf) {
        if (!src.ds->readBandWindow(src.band, spec.xOffset, spec.yOffset,
                                    spec.width, spec.height, buf)) {
            throw RSOperatorError(ErrorCode::GdalError,
                                  "Failed to read band " + std::to_string(src.band) +
                                      " for tile " + std::to_string(spec.index));
        }
        const size_t count = static_cast<size_t>(spec.width) * spec.height;
        const auto normalizeOne = [&](float v) {
            if (src.invScale != 1.0f)
                return (v - src.offset) * src.invScale;
            return v - src.offset;
        };
        if (src.hasNodata) {
            const float nodataF = static_cast<float>(src.nodata);
            if (src.applyTransform) {
                for (size_t i = 0; i < count; ++i) {
                    const float v = buf[i];
                    if (v == nodataF || !std::isfinite(v))
                        buf[i] = std::numeric_limits<float>::quiet_NaN();
                    else
                        buf[i] = normalizeOne(v);
                }
            } else {
                for (size_t i = 0; i < count; ++i) {
                    const float v = buf[i];
                    if (v == nodataF || !std::isfinite(v))
                        buf[i] = std::numeric_limits<float>::quiet_NaN();
                }
            }
        } else if (src.applyTransform) {
            for (size_t i = 0; i < count; ++i) {
                if (std::isfinite(buf[i]))
                    buf[i] = normalizeOne(buf[i]);
                else
                    buf[i] = std::numeric_limits<float>::quiet_NaN();
            }
        } else {
            for (size_t i = 0; i < count; ++i)
                if (!std::isfinite(buf[i]))
                    buf[i] = std::numeric_limits<float>::quiet_NaN();
        }
    };

    const std::string effectiveOpId = !operatorId.empty()
        ? operatorId
        : (allowIndexOverride ? "rs:spectral_index" : ("rs:" + QString::fromStdString(defaultIndex).toLower().toStdString()));

    sicnu::operators::ChunkedRunOptions runOpts = options;
    // R10-A/PR-5: mode switches refuse non-enum shapes typed (bools
    // normalize explicitly) — never a silent fallback to the default mode.
    // executionMode takes precedence over the legacy chunkedMode spelling.
    const bool hasExecutionMode = params.isMember( "executionMode" );
    const Json::Value &mode = hasExecutionMode ? params["executionMode"] : params["chunkedMode"];
    sicnu::operators::parseChunkedModeValue( mode, hasExecutionMode ? "executionMode" : "chunkedMode", &runOpts.mode );
    if (params.isMember("ramBudgetBytes") && params["ramBudgetBytes"].isUInt64()) {
        runOpts.ramBudgetBytes = params["ramBudgetBytes"].asUInt64();
    }
    if (params.isMember("resumeStateBase") && params["resumeStateBase"].isString()) {
        runOpts.resumeStateBase = params["resumeStateBase"].asString();
    }
    if (params.isMember("scratchRoot") && params["scratchRoot"].isString()) {
        runOpts.scratchRoot = params["scratchRoot"].asString();
    }

    Json::Value canonicalParams(Json::objectValue);
    canonicalParams["input"] = inputPath;
    canonicalParams["output"] = outputPath;
    canonicalParams["index"] = indexName;
    canonicalParams["nir"] = nirBand;
    canonicalParams["red"] = redBand;
    canonicalParams["green"] = greenBand;
    canonicalParams["blue"] = blueBand;
    canonicalParams["swir"] = swirBand;
    canonicalParams["swir2"] = swir2Band;
    canonicalParams["rededge"] = redEdgeBand;
    if (applyNumericScale) {
        canonicalParams["numericScale"] = numericScale;
    }
    // #1740/#1755: record the affine term actually applied to the primary
    // raster's bands (per-source offsets live in the BandSources).
    if (const double primaryOffset = readDeclaredOffset(ds, nirBand); primaryOffset != 0.0) {
        canonicalParams["numericOffset"] = primaryOffset;
    }
    if (params.isMember("postfire") && params["postfire"].isString()) {
        canonicalParams["postfire"] = params["postfire"].asString();
    } else if (params.isMember("after") && params["after"].isString()) {
        canonicalParams["postfire"] = params["after"].asString();
    }
    if (indexName == "dNBR") {
        // Identity/resume keys must use the bands that will actually be read.
        // With a separate post-fire raster, omitted postNir/postSwir2 resolve
        // to the primary NIR/SWIR2 band numbers; recording the raw zero would
        // make identical requests look different and different requests collide.
        const bool separatePostfire = canonicalParams.isMember("postfire");
        canonicalParams["postNir"] = params.isMember("postNir")
            ? getInt(params, "postNir", separatePostfire ? nirBand : 0)
            : (separatePostfire ? nirBand : 0);
        canonicalParams["postSwir2"] = params.isMember("postSwir2")
            ? getInt(params, "postSwir2", separatePostfire ? swir2Band : 0)
            : (separatePostfire ? swir2Band : 0);
    }
    // Tolerant typed reads (R10-A/PR-8): schema_validator accepts numeric
    // strings for Integer ports — a bare asInt() on those throws jsoncpp
    // LogicError through the parameter contract (#1447 pattern).

    // Input revision token (R29-T02 WP03): the identity chain covers the
    // input PATH + parameters, but not the input's CONTENT — a same-path
    // replacement would otherwise be served from the published cache as if
    // nothing had changed. The (size, mtime, ctime) probe is deliberately
    // conservative: any content rewrite drifts the identity and forces a
    // rebuild; it never claims freshness it cannot prove. ctime closes the
    // cp -p corner (mtime + size preserved, content different — R1 review
    // P2): POSIX bumps ctime on every inode change a restore cannot fake.
    // A stat failure on an input we just opened races with external
    // mutation — fail closed.
    bool reusableInputIdentity = true;
    {
        const auto fingerprintField = [&]( const std::string &prefix,
                                          const std::string &path,
                                          Json::Value &into ) {
            // A cached origin validator does not identify the bytes held by
            // an open GDAL handle (or the component files of a virtual raster).
            // Only local file revisions can certify persistent tile reuse.
            const QString source = QString::fromStdString( path );
            if ( !QgsDataSourceResolver::requiresLocalExistenceCheck( source ) ) {
                reusableInputIdentity = false;
                return;
            }
            const std::filesystem::path p =
                sicnu::portable::pathFromUtf8( QgsDataSourceResolver::localPath( source ).toStdString() );
            std::error_code statEc;
            const std::uintmax_t bytes = std::filesystem::file_size( p, statEc );
            if ( statEc )
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    "Input raster cannot be fingerprinted for run identity: "
                        + path + " (" + statEc.message() + ")" );
            const std::intmax_t mtime =
                static_cast<std::intmax_t>( std::filesystem::last_write_time(
                                                p, statEc )
                                                .time_since_epoch()
                                                .count() );
            if ( statEc )
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    "Input raster timestamp cannot be read for run identity: "
                        + path + " (" + statEc.message() + ")" );
            // ctime is not exposed through std::filesystem; st_ctime on POSIX
            // bumps on every inode change (cp -p cannot fake it), Windows
            // falls back to mtime (its ctime is creation time). A stat
            // failure fails closed like every other probe here.
#if defined( _WIN32 )
            const std::intmax_t inodeChange = mtime;
#else
            struct stat st
            {
            };
            if ( ::stat( p.c_str(), &st ) != 0 )
                throw RSOperatorError(
                    ErrorCode::InvalidInputData,
                    "Input raster status cannot be read for run identity: "
                        + path );
            const std::intmax_t inodeChange =
                static_cast<std::intmax_t>( st.st_ctime );
#endif
            into[prefix + "Bytes"] = Json::UInt64( bytes );
            into[prefix + "Mtime"] = Json::Int64( mtime );
            into[prefix + "Ictime"] = Json::Int64( inodeChange );
        };
        fingerprintField( "input", inputPath, canonicalParams );
        if ( canonicalParams.isMember( "postfire" )
             && canonicalParams["postfire"].isString() )
        {
            fingerprintField( "postfire", canonicalParams["postfire"].asString(),
                              canonicalParams );
        }
    }

    // ChunkedRunOptions::mode defaults to Resumable, which fsyncs every tile.
    // The common NDVI path did not ask for that: only an explicit resumable
    // mode or a resume base keeps the checkpointed run. A requested resume
    // against an input with no verifiable revision still fails closed.
    {
        const bool explicitResume = mode == "resumable" || ( mode.isBool() && mode.asBool() );
        const bool resumeRequested = explicitResume || !runOpts.resumeStateBase.empty();
        if ( resumeRequested ) {
            runOpts.mode = ChunkedRunOptions::Mode::Resumable;
            if ( !reusableInputIdentity )
                throw RSOperatorError( ErrorCode::InvalidInputData,
                                       "Resuming a spectral index requires a verifiable input revision" );
        } else if ( runOpts.mode == ChunkedRunOptions::Mode::Resumable ) {
            if ( !reusableInputIdentity )
                context.logInfo( "Input revision unavailable; streaming the spectral index without checkpoint reuse" );
            runOpts.mode = ChunkedRunOptions::Mode::Pipeline;
        }
    }

    // EN-12-F08: tif size/mtime does not move when only the PAM sidecar
    // changes. The digest has to carry every participating band's offset
    // and NoData (GDAL already merged the sidecar into this open dataset).
    {
        Json::Value radiometry( Json::arrayValue );
        auto noteBand = [&]( const char *which, GdalDatasetWrapper &dataset, int band ) {
            if ( band < 1 || band > dataset.bandCount() )
                return;
            bool has = false;
            const double nd = dataset.bandNoDataValue( band, &has );
            Json::Value row( Json::objectValue );
            row["dataset"] = which;
            row["band"] = band;
            row["offset"] = readDeclaredOffset( dataset, band );
            if ( has && std::isfinite( nd ) )
                row["nodata"] = nd;
            radiometry.append( row );
        };
        noteBand( "input", ds, nirBand );
        noteBand( "input", ds, redBand );
        noteBand( "input", ds, greenBand );
        noteBand( "input", ds, blueBand );
        noteBand( "input", ds, swirBand );
        noteBand( "input", ds, swir2Band );
        noteBand( "input", ds, redEdgeBand );
        if ( canonicalParams.isMember( "postfire" ) && canonicalParams["postfire"].isString()
             && indexName == "dNBR" )
        {
            GdalDatasetWrapper postProbe;
            const std::string postPath = canonicalParams["postfire"].asString();
            if ( !postProbe.open( QString::fromStdString( postPath ) ) )
                throw RSOperatorError( ErrorCode::InvalidInputData,
                                       "Cannot open post-fire raster for identity: " + postPath );
            noteBand( "postfire", postProbe, canonicalParams.get( "postNir", 0 ).asInt() );
            noteBand( "postfire", postProbe, canonicalParams.get( "postSwir2", 0 ).asInt() );
        }
        canonicalParams["bandRadiometry"] = radiometry;
    }

    // Identity stamp (R29-T02 WP02, same contract as the change-streaming
    // operator's SICNU_CHANGE_IDENTITY): the digest of the full canonical
    // identity is written into the published artifact and re-verified before
    // a PUBLISHED-marker hit may report zero-work success.
    const std::string spectralIdentityDigest = [] ( const Json::Value & cp ) {
        Json::FastWriter writer; // fixed formatting: same value => same bytes
        return QCryptographicHash::hash(
                   QByteArray( writer.write( cp ).c_str() ), QCryptographicHash::Sha1 )
            .toHex()
            .toStdString();
    }( canonicalParams );

    sicnu::runtime::chunk::TileRunPartition partition;
    partition.rasterWidth = width;
    partition.rasterHeight = height;
    partition.tileWidth = 256;
    partition.tileHeight = 256;
    partition.halo = 0;
    partition.bands = 1;

    const QString writeTarget = runOpts.commitSpec
        ? runOpts.commitSpec->tempPath
        : QString::fromStdString(outputPath);

    std::unique_ptr<GdalStreamingOutput> output;
    auto ensureOutput = [&]() {
        if (!output) {
            output = std::make_unique<GdalStreamingOutput>(
                writeTarget, width, height, 1,
                GDT_Float32, ds.geoTransform(), ds.projection());
            if (!output->isOpen()) {
                throw RSOperatorError(ErrorCode::FileNotWritable,
                                      "Failed to create output raster: " + writeTarget.toStdString());
            }
            output->setNoDataValue(std::numeric_limits<double>::quiet_NaN());
        }
    };

    auto userPublish = runOpts.publish;
    runOpts.publish = [&]() {
        if (output) {
            // Identity stamp BEFORE close (dataset metadata survives the
            // flush): the published-artifact verifier below compares it to
            // this run's canonical identity.
            if ( reusableInputIdentity )
                output->setMetadataItem( "SICNU_SPECTRAL_IDENTITY",
                                         QString::fromStdString( spectralIdentityDigest ) );
            QString closeErr;
            if (!output->closeWithError(&closeErr)) {
                throw RSOperatorError(ErrorCode::FileNotWritable,
                                      "Failed to flush output raster: " + closeErr.toStdString());
            }
        }
        if (userPublish) {
            userPublish();
        }
    };

    // Published-claim verifier (R29-T02 WP02): before a PUBLISHED-marker hit
    // may return zero-work success, the declared artifact must be reopened
    // and prove it carries THIS parameterization's identity (and this run's
    // geometry). A missing/unopenable/replaced artifact demotes the hit to a
    // rebuild — same self-heal contract as #667, at the chunked-run layer.
    {
        const QString artifactPath = runOpts.commitSpec
            ? runOpts.commitSpec->stablePath
            : QString::fromStdString( outputPath );
        // #R33-T04/WP10: the claim must prove the FULL data contract this
        // run would produce — geometry alone let a same-shaped artifact with
        // a different dtype / CRS / rotated affine / NoData convention
        // masquerade as this run's product (zero-work success over foreign
        // bytes). The expected values are captured from THIS run's inputs.
        const QString expectedProjection = ds.projection();
        const bool expectedHasGeoTransform = ds.hasGeoTransform();
        const std::vector<double> expectedGeoTransform = [ &ds ]() {
            std::vector<double> gt( 6 );
            const auto src = ds.geoTransform();
            for ( int i = 0; i < 6; ++i )
                gt[static_cast<std::size_t>( i )] = src[i];
            return gt;
        }();
        runOpts.verifyPublishedOutput =
            [artifactPath, width, height, spectralIdentityDigest, expectedProjection,
             expectedHasGeoTransform, expectedGeoTransform]( std::string &reason ) {
            GdalDatasetWrapper probe;
            if ( !probe.open( artifactPath ) || !probe.dataset() )
            {
                reason = "published output cannot be reopened: "
                         + artifactPath.toStdString();
                return false;
            }
            auto dsH = reinterpret_cast<GDALDatasetH>( probe.dataset() );
            const bool geometryOk = GDALGetRasterCount( dsH ) == 1
                                    && GDALGetRasterXSize( dsH ) == static_cast<int>( width )
                                    && GDALGetRasterYSize( dsH ) == static_cast<int>( height );
            if ( !geometryOk )
            {
                reason = "published output geometry differs from this run: "
                         + artifactPath.toStdString();
                return false;
            }
            // Data contract: this operator always writes Float32 index
            // values under the input raster's CRS and FULL affine (rotation
            // and pixel-size terms included).
            if ( GDALGetRasterDataType( GDALGetRasterBand( dsH, 1 ) ) != GDT_Float32 )
            {
                reason = "published output dtype differs from this run's "
                         "Float32 contract: "
                    + artifactPath.toStdString();
                return false;
            }
            if ( QString::fromUtf8( GDALGetProjectionRef( dsH ) ) != expectedProjection )
            {
                reason = "published output CRS differs from this run: "
                         + artifactPath.toStdString();
                return false;
            }
            // NoData convention: this operator always writes NoData=NaN.
            int nodataSet = 0;
            const double nodata =
                GDALGetRasterNoDataValue( GDALGetRasterBand( dsH, 1 ), &nodataSet );
            if ( !nodataSet || !std::isnan( nodata ) )
            {
                reason = "published output NoData convention differs from this "
                         "run's NaN contract: "
                    + artifactPath.toStdString();
                return false;
            }
            double gt[6] = { 0, 0, 0, 0, 0, 0 };
            const bool hasGt = GDALGetGeoTransform( dsH, gt ) == CE_None;
            if ( hasGt != expectedHasGeoTransform
                 || ( hasGt
                      && !std::equal( gt, gt + 6, expectedGeoTransform.begin() ) ) )
            {
                reason = "published output affine (grid/rotation) differs "
                         "from this run: "
                    + artifactPath.toStdString();
                return false;
            }
            const char *identity =
                GDALGetMetadataItem( dsH, "SICNU_SPECTRAL_IDENTITY", nullptr );
            const bool identityOk = identity && *identity
                                    && std::string( identity ) == spectralIdentityDigest;
            if ( !identityOk )
            {
                // No stamp (pre-R29 artifact) or a different parameterization
                // last wrote this path: the claim cannot be proven — rebuild.
                reason = "published output carries no matching SICNU_SPECTRAL_IDENTITY "
                         "stamp: "
                         + artifactPath.toStdString();
                return false;
            }
            return true;
        };
    }

    // Output quality counters (D: verifiable output quality) — finite output
    // pixels vs total. Atomics: the chunked runner may invoke sinks from its
    // worker lane. Coverage note (R30-T04 WP05): counters observe freshly
    // SUNK tiles only — a resumed run that reuses already-committed tiles
    // (tiles_reused > 0) counts just the recomputed subset, and a
    // PUBLISHED-marker cache hit counts nothing. The result carries
    // stats_coverage (full | recomputed_subset | cache_hit | none) so
    // consumers never read "not measured" as "zero non-finite pixels".
    std::atomic<long long> totalPixels{0};
    std::atomic<long long> finitePixels{0};
    auto sink = [&](const sicnu::runtime::chunk::TilePayload &payload) {
        ensureOutput();
        const auto &spec = payload.spec;
        GdalBlockStream::Tile tile;
        tile.xOffset = spec.xOffset;
        tile.yOffset = spec.yOffset;
        tile.width = spec.width;
        tile.height = spec.height;
        tile.halo = spec.halo;
        tile.bufferWidth = spec.bufferWidth;
        tile.bufferHeight = spec.bufferHeight;
        tile.index = spec.index;
        tile.totalTiles = spec.totalTiles;
        tile.rasterWidth = spec.rasterWidth;
        tile.rasterHeight = spec.rasterHeight;
        if (!output->writeTile(1, tile, payload.pixels->data())) {
            throw RSOperatorError(ErrorCode::FileNotWritable,
                                  "Failed to write tile " + std::to_string(spec.index));
        }
        long long tileTotal = 0;
        long long tileFinite = 0;
        for (const float v : *payload.pixels) {
            ++tileTotal;
            if (std::isfinite(v))
                ++tileFinite;
        }
        totalPixels.fetch_add(tileTotal, std::memory_order_relaxed);
        finitePixels.fetch_add(tileFinite, std::memory_order_relaxed);
    };

    ChunkedRunResult chunkResult;
    const auto streamBlocks = [&](const std::vector<BandSource> &sources,
                                  const std::function<bool(const float *const *, float *, size_t)> &kernel) -> bool {
        const size_t k = sources.size();
        ChunkTileKernel chunkKernel = [&](const sicnu::runtime::chunk::TileSpec &spec) -> std::vector<float> {
            const size_t n = static_cast<size_t>(spec.width) * spec.height;
            std::vector<std::vector<float>> in(k);
            std::vector<const float *> inPtr(k);
            for (size_t s = 0; s < k; ++s) {
                in[s].resize(n);
                readTileBand(sources[s], spec, in[s].data());
                inPtr[s] = in[s].data();
            }
            std::vector<float> outBlk(n);
            if (!kernel(inPtr.data(), outBlk.data(), n)) {
                throw RSOperatorError(ErrorCode::ComputationError,
                                      "Index kernel failed on tile " + std::to_string(spec.index));
            }
            return outBlk;
        };

        chunkResult = sicnu::operators::runChunkedOperator(
            effectiveOpId, canonicalParams, context, partition,
            sicnu::runtime::chunk::TileRunDeterminism::BitExact,
            chunkKernel, sink, runOpts);
        return true;
    };

    context.reportProgress(0.1, "Reading input bands");

    bool ok = false;

    if (indexName == "NDVI") {
        validateBand(nirBand, "NIR");
        validateBand(redBand, "Red");
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, redBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "EVI") {
        validateBand(nirBand, "NIR");
        validateBand(redBand, "Red");
        validateBand(blueBand, "Blue");
        // Scale-sensitive constants: normalise to unit reflectance first (#680).
        ok = streamBlocks({makeSource(ds, nirBand, true), makeSource(ds, redBand, true),
                           makeSource(ds, blueBand, true)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              // #801: inputs are normalized to unit reflectance
                              // by the BandSource (domain resolved once per
                              // raster) — the Unit kernel never guesses.
                              return SpectralIndices::eviUnit(in[0], in[1], in[2], outBlk, n);
                          });
    } else if (indexName == "SAVI") {
        validateBand(nirBand, "NIR");
        validateBand(redBand, "Red");
        ok = streamBlocks({makeSource(ds, nirBand, true), makeSource(ds, redBand, true)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              // #801: see EVI — unit-domain inputs, no guessing.
                              return SpectralIndices::saviUnit(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "NDWI") {
        validateBand(greenBand, "Green");
        validateBand(nirBand, "NIR");
        ok = streamBlocks({makeSource(ds, greenBand), makeSource(ds, nirBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "NDBI") {
        validateBand(swirBand, "SWIR");
        validateBand(nirBand, "NIR");
        ok = streamBlocks({makeSource(ds, swirBand), makeSource(ds, nirBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "MNDWI") {
        validateBand(greenBand, "Green");
        validateBand(swirBand, "SWIR");
        ok = streamBlocks({makeSource(ds, greenBand), makeSource(ds, swirBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "NBR") {
        validateBand(nirBand, "NIR");
        validateBand(swir2Band, "SWIR2");
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, swir2Band)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "dNBR") {
        // dNBR = NBR_pre - NBR_post, streamed across both rasters' blocks.
        std::string postfirePath;
        if (params.isMember("postfire") && params["postfire"].isString())
            postfirePath = params["postfire"].asString();
        else if (params.isMember("after") && params["after"].isString())
            postfirePath = params["after"].asString();

        GdalDatasetWrapper postDs;
        int postNirBand = 0;
        int postSwir2Band = 0;
        if (!postfirePath.empty()) {
            if (!spectralInputExists(postfirePath)) {
                throw RSOperatorError(ErrorCode::FileNotFound, "Post-fire raster not found: " + postfirePath);
            }
            if (!postDs.open(QString::fromStdString(postfirePath))) {
                throw RSOperatorError(ErrorCode::GdalError, "Failed to open post-fire raster: " + postfirePath);
            }
            if (postDs.width() != width || postDs.height() != height) {
                throw RSOperatorError(ErrorCode::InvalidInputData, "Pre-fire and post-fire rasters must have identical dimensions");
            }
            // Shared grid preflight (Foundation 4.0): the dimension check above
            // alone let CRS/geotransform-mismatched pairs combine silently —
            // sampling the wrong post-fire location. Blocking grid issues are a
            // typed refusal; pre-align via the grid-harmonization seam.
            {
                const sicnu::data::GridCompatReport nbrGridReport = sicnu::data::compareGrids(
                    sicnu::processing::gridFromDataset(ds),
                    sicnu::processing::gridFromDataset(postDs));
                for (const sicnu::data::GridCompatIssue &issue : nbrGridReport.issues) {
                    if (issue.blocking)
                        throw RSOperatorError(ErrorCode::InvalidInputData,
                                              "dNBR grid mismatch: " + issue.message.toStdString());
                }
            }
            validateBand(nirBand, "NIR (pre-fire)");
            validateBand(swir2Band, "SWIR2 (pre-fire)");
            postNirBand = params.isMember("postNir") ? getInt(params, "postNir", nirBand) : nirBand;
            postSwir2Band = params.isMember("postSwir2") ? getInt(params, "postSwir2", swir2Band) : swir2Band;
            if (postNirBand < 1 || postNirBand > postDs.bandCount() || postSwir2Band < 1 || postSwir2Band > postDs.bandCount()) {
                throw RSOperatorError(ErrorCode::InvalidParameter, "Post-fire band numbers out of range");
            }
        } else {
            // Single raster pre/post bands
            postNirBand = getInt(params, "postNir", 0);
            postSwir2Band = getInt(params, "postSwir2", 0);
            if (postNirBand < 1 || postSwir2Band < 1) {
                throw RSOperatorError(ErrorCode::InvalidParameter,
                                      "dNBR requires either 'postfire' raster path or 'postNir'/'postSwir2' band numbers");
            }
            validateBand(nirBand, "NIR (pre)");
            validateBand(swir2Band, "SWIR2 (pre)");
            validateBand(postNirBand, "NIR (post)");
            validateBand(postSwir2Band, "SWIR2 (post)");
        }
        GdalDatasetWrapper &postRef = postDs.isValid() ? postDs : ds;
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, swir2Band),
                           makeSource(postRef, postNirBand), makeSource(postRef, postSwir2Band)},
                          [&](const float *const *in, float *outBlk, size_t n) {
                              // dNBR = ND(NIR,SWIR)_pre - ND(NIR,SWIR)_post, fused
                              // into one pass: the old form staged both normalized
                              // differences into per-block heap vectors and re-read
                              // them (two extra full-block round trips and two
                              // allocations per block). Same values, same NaN mask.
                              const float nan = std::numeric_limits<float>::quiet_NaN();
                              const float *preA = in[0];
                              const float *preB = in[1];
                              const float *postA = in[2];
                              const float *postB = in[3];
                              for (size_t i = 0; i < n; ++i) {
                                  // Legacy undeclared-sentinel screen lives at this
                                  // seam (r21-A R2/M3, #1687): the shared predicate is
                                  // finite-only, so the -9999-family values older
                                  // pipelines stamped without a NoData tag are voided
                                  // here instead of surfacing as extreme change.
                                  if (!MathUtils::legacyNegativeSentinelFree(preA[i], preB[i])
                                      || !MathUtils::legacyNegativeSentinelFree(postA[i], postB[i])) {
                                      outBlk[i] = nan;
                                      continue;
                                  }
                                  const float pre = MathUtils::safeDiv(preA[i] - preB[i], preA[i] + preB[i]);
                                  const float post = MathUtils::safeDiv(postA[i] - postB[i], postA[i] + postB[i]);
                                  outBlk[i] = (std::isfinite(pre) && std::isfinite(post))
                                                  ? (pre - post) : nan;
                              }
                              return true;
                          });
    } else if (indexName == "BSI") {
        // BSI = ((SWIR + Red) - (NIR + Blue)) / ((SWIR + Red) + (NIR + Blue))
        validateBand(swirBand, "SWIR");
        validateBand(redBand, "Red");
        validateBand(nirBand, "NIR");
        validateBand(blueBand, "Blue");
        ok = streamBlocks({makeSource(ds, swirBand), makeSource(ds, redBand),
                           makeSource(ds, nirBand), makeSource(ds, blueBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              const float nan = std::numeric_limits<float>::quiet_NaN();
                              const float *swir = in[0];
                              const float *red = in[1];
                              const float *nirB = in[2];
                              const float *blue = in[3];
                              for (size_t i = 0; i < n; ++i) {
                                  const float s = swir[i];
                                  const float r = red[i];
                                  const float nv = nirB[i];
                                  const float b = blue[i];
                                  if (!std::isfinite(s) || !std::isfinite(r)
                                      || !std::isfinite(nv) || !std::isfinite(b)) {
                                      outBlk[i] = nan;
                                      continue;
                                  }
                                  const float num = (s + r) - (nv + b);
                                  const float denom = (s + r) + (nv + b);
                                  outBlk[i] = MathUtils::safeDiv(num, denom);
                              }
                              return true;
                          });
    } else if (indexName == "NDRE") {
        // NDRE = (NIR - RedEdge) / (NIR + RedEdge)
        validateBand(nirBand, "NIR");
        validateBand(redEdgeBand, "RedEdge");
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, redEdgeBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "CI") {
        // CI = (NIR / RedEdge) - 1.0 = (NIR - RedEdge) / RedEdge
        validateBand(nirBand, "NIR");
        validateBand(redEdgeBand, "RedEdge");
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, redEdgeBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              const float nan = std::numeric_limits<float>::quiet_NaN();
                              const float *nirB = in[0];
                              const float *re = in[1];
                              for (size_t i = 0; i < n; ++i) {
                                  if (!std::isfinite(nirB[i]) || !std::isfinite(re[i]) || re[i] == 0.0f)
                                      outBlk[i] = nan;
                                  else
                                      outBlk[i] = (nirB[i] / re[i]) - 1.0f;
                              }
                              return true;
                          });
    } else if (indexName == "NDSI") {
        // NDSI = (Green - SWIR) / (Green + SWIR)
        validateBand(greenBand, "Green");
        validateBand(swirBand, "SWIR");
        ok = streamBlocks({makeSource(ds, greenBand), makeSource(ds, swirBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "NDTI") {
        // NDTI = (SWIR1 - SWIR2) / (SWIR1 + SWIR2)
        validateBand(swirBand, "SWIR1");
        validateBand(swir2Band, "SWIR2");
        ok = streamBlocks({makeSource(ds, swirBand), makeSource(ds, swir2Band)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "GNDVI") {
        // GNDVI = (NIR - Green) / (NIR + Green)
        validateBand(nirBand, "NIR");
        validateBand(greenBand, "Green");
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, greenBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "NDMI") {
        // NDMI = (NIR - SWIR1) / (NIR + SWIR1)
        validateBand(nirBand, "NIR");
        validateBand(swirBand, "SWIR1");
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, swirBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "MSAVI") {
        // MSAVI: unit-reflectance constants → declared-scale normalization (#680).
        validateBand(nirBand, "NIR");
        validateBand(redBand, "Red");
        ok = streamBlocks({makeSource(ds, nirBand, true), makeSource(ds, redBand, true)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return SpectralIndices::msaviUnit(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "ARVI") {
        // ARVI = (NIR - (2Red - Blue)) / (NIR + (2Red - Blue))
        validateBand(nirBand, "NIR");
        validateBand(redBand, "Red");
        validateBand(blueBand, "Blue");
        ok = streamBlocks({makeSource(ds, nirBand), makeSource(ds, redBand),
                           makeSource(ds, blueBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return SpectralIndices::arvi(in[0], in[1], in[2], outBlk, n);
                          });
    } else if (indexName == "EVI2") {
        // EVI2: two-band EVI with the same constant-regime rules as EVI (#680).
        validateBand(nirBand, "NIR");
        validateBand(redBand, "Red");
        ok = streamBlocks({makeSource(ds, nirBand, true), makeSource(ds, redBand, true)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return SpectralIndices::evi2Unit(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "BAI") {
        // BAI: unit-reflectance anchors → declared-scale normalization (#680).
        validateBand(redBand, "Red");
        validateBand(nirBand, "NIR");
        ok = streamBlocks({makeSource(ds, redBand, true), makeSource(ds, nirBand, true)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return SpectralIndices::baiUnit(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "UI") {
        // UI = (SWIR2 - NIR) / (SWIR2 + NIR)
        validateBand(swir2Band, "SWIR2");
        validateBand(nirBand, "NIR");
        ok = streamBlocks({makeSource(ds, swir2Band), makeSource(ds, nirBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return MathUtils::normalizedDifference(in[0], in[1], outBlk, n);
                          });
    } else if (indexName == "BUI") {
        // BUI = NDBI - NDVI
        validateBand(swirBand, "SWIR");
        validateBand(nirBand, "NIR");
        validateBand(redBand, "Red");
        ok = streamBlocks({makeSource(ds, swirBand), makeSource(ds, nirBand),
                           makeSource(ds, redBand)},
                          [](const float *const *in, float *outBlk, size_t n) {
                              return SpectralIndices::bui(in[0], in[1], in[2], outBlk, n);
                          });
    }

    context.throwIfCancelled();
    if (!ok) {
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Spectral index computation failed");
    }

    // Capture before close(): the calibration record in the result must read
    // the dataset metadata while the handle is still open.
    const double primaryOffsetForSummary = readDeclaredOffset(ds, nirBand);
    ds.close();

    context.reportProgress(1.0, indexName + " complete");

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["index"] = indexName;
    result["width"] = width;
    result["height"] = height;
    // Provenance: how the numeric domain was resolved (once, dataset-level).
    result["numeric_domain"] =
        sicnu::processing::jsonValueFromQJson( numericDomain.toJson() );
    // Output quality summary (R27-T01 D): valid-pixel ratio, NoData share
    // and the calibration record actually applied to the primary raster.
    // R30-T04 WP05: the counters observe only freshly SUNK tiles, so their
    // COVERAGE is reported alongside them (stats_coverage below). A
    // PUBLISHED-marker cache hit sinks nothing: absent counters + coverage
    // "cache_hit" mean "not measured this run" — never a silent zero that
    // a consumer could misread as "zero non-finite pixels".
    const bool measuredStats = totalPixels.load() > 0;
    {
        const long long total = totalPixels.load();
        const long long finite = finitePixels.load();
        if (total > 0) {
            result["valid_pixel_ratio"] = static_cast<double>(finite)
                                          / static_cast<double>(total);
            result["nodata_pixel_ratio"] =
                static_cast<double>(total - finite) / static_cast<double>(total);
        }
        if (measuredStats) {
            result["nonfinite_output_pixels"] =
                static_cast<Json::Int64>(total - finite);
        }
        Json::Value calibration(Json::objectValue);
        const bool scaleFromParam = params.isMember("scale");
        if (applyNumericScale) {
            calibration["scale"] = numericScale;
            calibration["scaleSource"] = scaleFromParam ? "param" : "SICNU_NUMERIC_SCALE metadata";
        }
        if (primaryOffsetForSummary != 0.0) {
            calibration["offset"] = primaryOffsetForSummary;
            calibration["offsetSource"] = paramOffsetOverride ? "param"
                                                              : "SICNU_NUMERIC_OFFSET metadata";
        }
        if (calibration.isMember("scale") || calibration.isMember("offset")) {
            calibration["contract"] = "physical = (stored - offset) / scale";
            result["calibration"] = calibration;
        }
    }
    result["total_tiles"] = static_cast<Json::UInt64>(chunkResult.totalTiles);
    result["tiles_computed"] = static_cast<Json::UInt64>(chunkResult.tilesComputed);
    result["tiles_reused"] = static_cast<Json::UInt64>(chunkResult.tilesReused);
    result["already_published"] = chunkResult.alreadyPublished;
    // Statistics provenance (R30-T04 WP05): what the counters above cover.
    //   full                — every output pixel was sunk (and counted) this run
    //   recomputed_subset   — resumed run: only recomputed tiles were counted
    //                         (tiles_reused > 0), ratios are NOT whole-raster
    //   cache_hit           — PUBLISHED-marker hit: nothing sunk, nothing
    //                         counted; the ratios/counters above are absent,
    //                         which means UNKNOWN, not zero
    //   none                — nothing measured (no tiles sank)
    result["stats_coverage"] = chunkResult.alreadyPublished
                                   ? std::string("cache_hit")
                                   : (measuredStats
                                          ? (chunkResult.tilesReused > 0
                                                 ? std::string("recomputed_subset")
                                                 : std::string("full"))
                                          : std::string("none"));
    if (!chunkResult.publishedAssetId.isEmpty()) {
        result["published_asset_id"] = chunkResult.publishedAssetId.toStdString();
    }
    return result;
}

} // namespace spectral_index_detail

Json::Value RsSpectralIndexOperator::run(const Json::Value& params,
                                         RSOperatorContext& context) {
    return spectral_index_detail::runSpectralIndexCore("NDVI", params, context,
                                                       /*allowIndexOverride=*/true,
                                                       name());
}

} // namespace sicnu::operators::rs
