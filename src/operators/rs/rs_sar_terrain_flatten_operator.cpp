/***************************************************************************
 * rs_sar_terrain_flatten_operator.cpp — SAR radiometric terrain flattening
 ***************************************************************************/
#include "rs_sar_terrain_flatten_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "processing/algorithms/nodata_utils.h"
#include "processing/algorithms/sar/sar_metadata.h"
#include "processing/algorithms/sar/sar_terrain.h"
#include "processing/algorithms/sar/sar_terrain_geometry.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "processing/gdal/gdal_multiband_block_stream.h"

#include <QString>

#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

namespace {

const std::vector<std::string> s_demUnits = { "meters", "feet", "decimeters",
                                           "centimeters", "millimeters",
                                           "kilometers", "inches" };
const std::vector<std::string> s_lookDirections = { "right", "left" };

Json::Value makeSarInputContract() {
    Json::Value c(Json::objectValue);
    c["modality"] = "sar";
    return c;
}

Json::Value makeDemInputContract() {
    Json::Value c(Json::objectValue);
    c["modality"] = "dem";
    c["gridRelation"] = "same-grid";
    return c;
}

} // anonymous namespace

Json::Value RsSarTerrainFlattenOperator::schema() const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input sigma0 raster (linear power). Legacy undeclared rasters are processed under the documented sigma0/linear assumption; DN or beta0 legacy content produces a wrong gamma0 (calibrate first, rs:sar_calibrate)");
    props["input"]["x-rs-contract"] = makeSarInputContract();
    props["output"] = makeOutputParam("output",
                                     "Output 2-band raster: gamma0 (band 1) + validity mask "
                                     "(band 2, 1/0/255)",
                                     "tif");
    props["band"] = makeIntegerParam("band", "1-based input band", 1);
    props["dem"] = makeRasterParam("dem", "Co-registered DEM covering the exact same grid (radar geometry)");
    props["dem"]["x-rs-contract"] = makeDemInputContract();
    props["incidenceDeg"] = makeNumberParam("incidenceDeg", "Scene incidence angle θ0 in degrees (near-range center). Resolved parameter > declared SICNU_SAR_INCIDENCE_DEG on the input > 30.0 default with a warning", 30.0);
    props["headingDeg"] = makeNumberParam("headingDeg", "Platform flight heading in degrees clockwise from north; combined with lookDirection (#785). Resolved parameter > declared SICNU_SAR_HEADING_DEG on the input > 0.0 default", 0.0);
    props["lookDirection"] = makeEnumParam("lookDirection", "Antenna side relative to the flight path: the look azimuth is heading+90 (right) or heading-90 (left). Ignored when lookAzimuthDeg is given", s_lookDirections, "right");
    props["lookAzimuthDeg"] = makeNumberParam("lookAzimuthDeg", "Explicit antenna look azimuth (boresight ground azimuth, degrees clockwise from north); overrides headingDeg+lookDirection. Supply it explicitly or not at all — UIs must not auto-fill the default", 0.0);
    props["demUnit"] = makeEnumParam("demUnit", "DEM elevation unit (a declared SICNU_DEM_UNIT metadata on the DEM overrides it)", s_demUnits, "meters");
    props["polarizations"] = makeStringParam("polarizations", "Comma-separated polarizations (e.g. VV,VH) recorded on the output", "");
    props["sensor"] = makeStringParam("sensor", "Sensor/instrument id recorded on the output", "");

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeRasterParam("output", "Two-band terrain-flattened raster path (gamma0 + validity mask)");
    outputs["calibration"] = makeStringParam("calibration", "Calibration state of band 1 (gamma0)");
    outputs["bands"] = makeIntegerParam("bands", "Number of output bands (always 2: gamma0 + validity mask)", 2);
    outputs["maskBand"] = makeIntegerParam("maskBand", "1-based validity mask band", 2);
    outputs["layout"] = makeStringParam("layout",
                                        "Band layout: band 1 = gamma0 (Float32); band 2 = validity mask "
                                        "(1 valid / 0 layover-shadow / 255 nodata)",
                                        "band 1: gamma0 (Float32); band 2: validity mask (1=valid, 0=layover/shadow, 255=nodata)");
    outputs["incidenceDeg"] = makeNumberParam("incidenceDeg", "Scene incidence angle used (degrees)");
    outputs["headingDeg"] = makeNumberParam("headingDeg", "Platform heading used (degrees)");
    outputs["lookAzimuthDeg"] = makeNumberParam("lookAzimuthDeg", "Effective antenna look azimuth used (degrees clockwise from north)");
    outputs["demUnit"] = makeStringParam("demUnit", "Effective DEM elevation unit after metadata override");

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"input", "output", "dem"});
    return root;
}

Json::Value RsSarTerrainFlattenOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append("sar");
    meta["tags"].append("terrain");
    meta["tags"].append("radiometry");
    meta["purpose"] = "Radiometric terrain flattening: sigma0 to gamma0 "
                      "(sigma0·sinθi/sinθ0) using a co-registered DEM in radar "
                      "geometry, writing a two-band product (band 1 = gamma0, "
                      "band 2 = validity mask 1/0/255).";
    meta["prerequisites"].append("sigma0 raster (linear power) and a DEM on the exact "
                                 "same grid (radar geometry for GRD products), plus the "
                                 "scene incidence angle and the antenna look azimuth "
                                 "(headingDeg + lookDirection, or an explicit "
                                 "lookAzimuthDeg).");
    meta["workflowHints"].append("Output band 1 is terrain-flattened gamma0; band 2 is the "
                                 "layover/shadow validity mask (1 valid / 0 layover-shadow / "
                                 "255 nodata).");
    meta["workflowHints"].append("rs:sar_terrain_correction is the 3-band product "
                                 "(gamma0 + validity mask + local incidence). Use it when "
                                 "the incidence band is required.");
    meta["limitations"].append("Plane-fit RTC model, NOT range-Doppler terrain correction.");
    meta["limitations"].append("The DEM must be co-registered with the input in radar "
                               "geometry; no resampling is performed.");
    meta["limitations"].append("Facets with a local incidence angle >= 85° are masked as "
                               "layover/shadow.");
    meta["limitations"].append("Always writes two bands (gamma0 + validity mask). "
                               "rs:sar_terrain_correction is the 3-band product "
                               "(gamma0 + mask + local incidence).");
    Json::Value contract(Json::objectValue);
    contract["modality"] = "sar";
    // Second input contract: the DEM port (co-registered elevation raster).
    Json::Value demContract(Json::objectValue);
    demContract["modality"] = "dem";
    demContract["dataKind"] = "raster";
    demContract["gridRelation"] = "same-grid";
    contract["inputs"]["dem"] = demContract;
    meta["x-rs-contract"] = contract;
    return meta;
}

Json::Value RsSarTerrainFlattenOperator::executionEstimate() const {
    Json::Value est(Json::objectValue);
    est["tileWidth"] = 256;
    est["tileHeight"] = 256;
    est["estimatedRamBytes"] = Json::Value::UInt64( 6ULL * 256ULL * 256ULL * 4ULL );
    return est;
}

Json::Value RsSarTerrainFlattenOperator::run(const Json::Value& params,
                                             RSOperatorContext& context) {
    if (!params.isObject()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object");
    }

    const std::string inputPath = requireString(params, "input");
    const std::string outputPath = requireString(params, "output");
    const std::string demPath = requireString(params, "dem");
    if (!fileExists(inputPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "Input raster not found: " + inputPath);
    }
    if (!fileExists(demPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "DEM raster not found: " + demPath);
    }

    const int band = getInt(params, "band", 1);
    const std::string lookDirection = getEnum(params, "lookDirection", s_lookDirections, "right");
    std::string demUnit = getEnum(params, "demUnit", s_demUnits, "meters");
    const QString polarizations =
        QString::fromStdString( getString( params, "polarizations", "" ) );
    const QString sensor = QString::fromStdString( getString( params, "sensor", "" ) );

    GdalDatasetWrapper src;
    if (!src.open(QString::fromStdString(inputPath))) {
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "Cannot open input raster: " + inputPath);
    }
    const QString declaredDomain = sicnu::sar::readDomain( src );
    if ( declaredDomain == QLatin1String( "db" ) )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "input declares SICNU_SAR_DOMAIN=db; these filters operate on "
                               "linear power — convert with rs:sar_backscatter (or rs:sar_calibrate) first" );
    // Declared-state preflight: the flattening factor sigma0·sinθi/sinθ0 is
    // only lawful for sigma0 input. A declared gamma0/beta0 would be
    // double-corrected, a derived product carries no backscatter, and a
    // conflicting or unreadable declaration is never guessed. Legacy products
    // that declare nothing are accepted with a warning (the factor is applied
    // under the documented sigma0 assumption).
    QString stateReason;
    const sicnu::sar::SarStateCheck stateCheck =
        sicnu::sar::checkDeclaredState( src, QLatin1String( "sigma0" ), &stateReason );
    if ( stateCheck == sicnu::sar::SarStateCheck::Refused )
        throw RSOperatorError( ErrorCode::InvalidParameter, stateReason.toStdString() );
    if ( stateCheck == sicnu::sar::SarStateCheck::OkUndeclared )
        context.logWarning( "input declares no SICNU_SAR_CALIBRATION; applying the sigma0 "
                            "terrain-flattening factor under the documented sigma0 assumption" );
    if (band < 1 || band > src.bandCount()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "band out of range: " + std::to_string(band));
    }

    // Scene-geometry provenance (R25-A FEAT-1): explicit parameter >
    // metadata declared on the input (SICNU_SAR_INCIDENCE_DEG /
    // SICNU_SAR_HEADING_DEG / SICNU_SAR_LOOK_AZIMUTH_DEG — rs:sar_terrain_masks
    // and the geocode family stamp them) > documented default + warning. The
    // old resolution never consulted the metadata, so a masks→flatten
    // pipeline silently re-derived geometry from the 30°/0° defaults even
    // though the input declared the scene's actual angles.
    double incidenceDeg = 30.0;
    std::string incidenceSource = "default";
    if (params.isMember("incidenceDeg")) {
        if (!params["incidenceDeg"].isNumeric())
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "incidenceDeg must be a finite numeric angle in degrees");
        incidenceDeg = params["incidenceDeg"].asDouble();
        incidenceSource = "parameter";
    } else if (const std::optional<double> declared =
                   sicnu::sar::datasetMetaDouble(src, sicnu::sar::kIncidenceKey)) {
        incidenceDeg = *declared;
        incidenceSource = "input_metadata";
    } else {
        context.logWarning("incidenceDeg not given and the input declares no "
                           "SICNU_SAR_INCIDENCE_DEG; using the documented 30° default — "
                           "pass incidenceDeg (or declare the metadata) for correct geometry");
    }
    double headingDeg = 0.0;
    std::string headingSource = "default";
    if (params.isMember("headingDeg")) {
        if (!params["headingDeg"].isNumeric())
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "headingDeg must be a finite numeric angle in degrees");
        headingDeg = params["headingDeg"].asDouble();
        headingSource = "parameter";
    } else if (const std::optional<double> declared =
                   sicnu::sar::datasetMetaDouble(src, sicnu::sar::kHeadingKey)) {
        headingDeg = *declared;
        headingSource = "input_metadata";
    }
    // A non-finite heading (declared metadata can carry anything) makes
    // every derived look azimuth NaN and the whole gamma0 product NaN while
    // the validity mask still says 1 — refuse before the geometry becomes
    // meaningless (#2159).
    if (!std::isfinite(headingDeg)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "headingDeg must be a finite angle in degrees (source: " +
                                  headingSource + ")");
    }
    // Physical domain (0, 90) degrees — the refusal rs:sar_backscatter and
    // rs:sar_terrain_masks already apply. Without it a theta of 95 keeps
    // sin > 0 and streams a physically impossible RTC, and theta = 0 nulls
    // the sin(theta0) denominator into a "successful" all-NoData product
    // (R24-A). Applies to the RESOLVED value: metadata-declared garbage
    // fails closed with the source named.
    if (!(incidenceDeg > 0.0 && incidenceDeg < 90.0))
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "incidenceDeg must be in (0, 90) degrees, got " +
                                  std::to_string(incidenceDeg) + " (source: " + incidenceSource + ")");
    // #785: heading (flight direction) and antenna look azimuth are orthogonal.
    // The look azimuth is heading ± 90 by antenna side; an explicit parameter
    // (either spelling) beats the declared SICNU_SAR_LOOK_AZIMUTH_DEG, which
    // beats the heading derivation.
    double lookAzimuthDeg = 0.0;
    std::string lookAzimuthSource = "derived_from_heading";
    if (params.isMember("lookAzimuthDeg")) {
        if (!params["lookAzimuthDeg"].isNumeric())
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "lookAzimuthDeg must be a finite numeric angle in degrees");
        lookAzimuthDeg = params["lookAzimuthDeg"].asDouble();
        // Same finite-angle refusal as the legacy spelling below: a NaN azimuth
        // survived fmod, produced NoData gamma0 pixels whose validity mask
        // still said 1 (valid) — the mask contract broken from the legacy
        // alias only.
        if (!std::isfinite(lookAzimuthDeg)) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "lookAzimuthDeg must be a finite angle in degrees");
        }
        lookAzimuthSource = "parameter";
    } else if (params.isMember("look_azimuth") && params["look_azimuth"].isNumeric()) {
        lookAzimuthDeg = params["look_azimuth"].asDouble();
        if (!std::isfinite(lookAzimuthDeg)) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "look_azimuth must be a finite angle in degrees");
        }
        lookAzimuthSource = "parameter";
    } else if (const std::optional<double> declared =
                   sicnu::sar::datasetMetaDouble(src, sicnu::sar::kLookAzimuthKey)) {
        lookAzimuthDeg = *declared;
        lookAzimuthSource = "input_metadata";
    } else {
        lookAzimuthDeg = sicnu::sar::lookAzimuthFromHeading(headingDeg, lookDirection == "right");
    }
    // Metadata-declared look azimuths bypass the explicit-parameter finite
    // checks above; a NaN survived fmod and produced NoData gamma0 pixels
    // whose validity mask still said valid.
    if (!std::isfinite(lookAzimuthDeg)) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "look azimuth must be a finite angle in degrees (source: " +
                                  lookAzimuthSource + ")");
    }
    lookAzimuthDeg = std::fmod(lookAzimuthDeg, 360.0);
    if (lookAzimuthDeg < 0.0)
        lookAzimuthDeg += 360.0;

    GdalDatasetWrapper demDs;
    if (!demDs.open(QString::fromStdString(demPath))) {
        throw RSOperatorError(ErrorCode::InvalidInputData,
                              "Cannot open DEM raster: " + demPath);
    }
    // Grids must match exactly; no hidden resampling.
    if (src.width() != demDs.width() || src.height() != demDs.height()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "DEM and input grids differ: input is " +
                                  std::to_string(src.width()) + "x" +
                                  std::to_string(src.height()) + ", DEM is " +
                                  std::to_string(demDs.width()) + "x" +
                                  std::to_string(demDs.height()));
    }

    // A declared DEM unit overrides the parameter when present.
    const QString declaredUnit = sicnu::sar::datasetMeta(demDs, "SICNU_DEM_UNIT").toLower();
    if (!declaredUnit.isEmpty()) {
        demUnit = declaredUnit.toStdString();
    }
    // Unit-name -> scale resolution is the shared sar_metadata helper (single
    // owner of the mapping). An unknown unit is a REFUSAL (#1739): assuming
    // metres on a declared non-metre DEM misplaces heights by 100x/3.28x.
    QString appliedDemUnit;
    const double demUnitScale =
        sicnu::sar::demUnitScaleFromName( QString::fromStdString( demUnit ), &appliedDemUnit );
    if ( appliedDemUnit.contains( QStringLiteral( "assumed" ) ) )
    {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Unknown DEM unit '" + demUnit +
                                  "' (SICNU_DEM_UNIT/demUnit); refusing to assume meters. "
                                  "Declare a known unit (meters/feet/inches/dm/cm/mm/km) "
                                  "or fix the DEM metadata.");
    }

    // Sentinel declared on the analysis band (NaN when undeclared).
    const float nodata = sicnu::rs::bandNoDataSentinel(src, band);

    sicnu::sar::TerrainCorrectionOptions options;
    options.incidenceDeg = incidenceDeg;
    options.lookAzimuthDeg = lookAzimuthDeg;
    options.headingDeg = headingDeg;
    options.applyFlattening = true;
    options.applyShadowMask = true;
    options.demUnitScale = demUnitScale;

    context.reportProgress(0.05, "Flattening terrain radiometry");
    // The kernel always writes the Byte validity mask as band 2 when
    // applyShadowMask is on (default): the output carries gamma0 + mask.
    GdalStreamingOutput dst(QString::fromStdString(outputPath), src.width(), src.height(),
                            2, GDT_Float32, src.geoTransform(), src.projection());
    if (!dst.isOpen()) {
        throw RSOperatorError(ErrorCode::GdalError, "Cannot create output raster");
    }
    // Per-band sentinels, matching the kernel's write contract (#854): a
    // dataset-wide NaN made the validity band undeclarable, so its 255
    // no-data pixels read back as valid foreground. Band 1 (gamma0,
    // Float32) is NaN-sentinel; band 2 (the Byte-VALUED Float32 mask band:
    // 1 valid / 0 layover-shadow / 255 nodata) declares 255 — the same
    // convention as rs:sar_terrain_correction. The mask sentinel is
    // written last because GeoTIFF persists one GDAL_NODATA tag per
    // dataset.
    dst.setBandNoDataValue(1, std::numeric_limits<float>::quiet_NaN());
    dst.setBandNoDataValue(2, 255.0); // kernel mask sentinel

    const bool ok = sicnu::sar::terrainFlattenRaster(src, band, demDs, options, nodata,
                                                     dst, 256, polarizations, sensor);
    if (!ok) {
        dst.abandon();
        throw RSOperatorError(ErrorCode::GdalError,
                              "SAR terrain flattening failed while streaming");
    }
    // Radiometric state in the shared vocabulary. When the input declared
    // nothing, the sigma0 assumption is persisted as machine-readable
    // provenance so downstream guards can see it (a log line does not travel
    // with the artifact).
    dst.setMetadataItem("SICNU_RADIOMETRIC_STATE", "gamma0");
    if ( stateCheck == sicnu::sar::SarStateCheck::OkUndeclared )
        dst.setMetadataItem("SICNU_SAR_STATE_ASSUMED", "sigma0_legacy_undeclared");
    // #1165: the numeric domain carries the same assumption provenance — a
    // legacy raster with no SICNU_SAR_DOMAIN is processed as linear power,
    // and a legacy dB product would be exponentially mis-scaled under that
    // assumption (downstream guards can see and warn on the flag).
    if ( declaredDomain.isEmpty() )
        dst.setMetadataItem("SICNU_SAR_DOMAIN_ASSUMED", "linear_power");
    // Propagate the resolved scene geometry so the next SAR consumer
    // inherits it (chainability with rs:sar_terrain_masks). Default-sourced
    // values are NOT stamped: a guessed 30°/0° (or the 90° look azimuth
    // those defaults derive) written as metadata would launder the guess
    // into provenance downstream (R25-A FEAT-1, R1-9).
    const bool lookAzimuthResolved =
        lookAzimuthSource != "derived_from_heading" || headingSource != "default";
    if (lookAzimuthResolved)
        dst.setMetadataItem("SICNU_SAR_LOOK_AZIMUTH_DEG",
                            QString::number(lookAzimuthDeg, 'g', 10));
    if (incidenceSource != "default")
        dst.setMetadataItem(QLatin1String(sicnu::sar::kIncidenceKey),
                            QString::number(incidenceDeg, 'g', 10));
    if (headingSource != "default")
        dst.setMetadataItem(QLatin1String(sicnu::sar::kHeadingKey),
                            QString::number(headingDeg, 'g', 10));

    QString error;
    if (!dst.closeWithError(&error)) {
        throw RSOperatorError(ErrorCode::GdalError, "Failed to finalize output: " +
                                                        error.toStdString());
    }

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["calibration"] = "gamma0";
    result["bands"] = 2;
    result["maskBand"] = 2;
    result["layout"] = "band 1: gamma0 (Float32); band 2: validity mask (1=valid, 0=layover/shadow, 255=nodata)";
    result["incidenceDeg"] = incidenceDeg;
    result["headingDeg"] = headingDeg;
    result["lookAzimuthDeg"] = lookAzimuthDeg;
    result["incidenceSource"] = incidenceSource;
    result["headingSource"] = headingSource;
    result["lookAzimuthSource"] = lookAzimuthSource;
    result["lookDirection"] = lookDirection;
    result["demUnit"] = demUnit;
    context.reportProgress(1.0, "SAR terrain flattening complete");
    return result;
}

} // namespace sicnu::operators::rs
