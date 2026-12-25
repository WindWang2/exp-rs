/***************************************************************************
 * rs_sar_terrain_correction_operator.cpp — SAR DEM terrain correction product
 ***************************************************************************/
#include "rs_sar_terrain_correction_operator.h"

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

#include <cmath>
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

Json::Value RsSarTerrainCorrectionOperator::schema() const {
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input sigma0 raster (linear power). Legacy undeclared rasters are processed under the documented sigma0/linear assumption; DN or beta0 legacy content produces a wrong gamma0 (calibrate first, rs:sar_calibrate)");
    props["input"]["x-rs-contract"] = makeSarInputContract();
    props["output"] = makeOutputParam("output", "Output terrain correction raster (Float32; optional 0/1/255 mask band)", "tif");
    props["band"] = makeIntegerParam("band", "1-based input band", 1);
    props["dem"] = makeRasterParam("dem", "Co-registered DEM covering the exact same grid (radar geometry)");
    props["dem"]["x-rs-contract"] = makeDemInputContract();
    props["incidenceDeg"] = makeNumberParam("incidenceDeg", "Scene incidence angle θ0 in degrees (near-range center). Resolved parameter > declared SICNU_SAR_INCIDENCE_DEG on the input > 30.0 default with a warning", 30.0);
    props["headingDeg"] = makeNumberParam("headingDeg", "Platform flight heading in degrees clockwise from north; combined with lookDirection (#785). Resolved parameter > declared SICNU_SAR_HEADING_DEG on the input > 0.0 default", 0.0);
    props["lookDirection"] = makeEnumParam("lookDirection", "Antenna side relative to the flight path: the look azimuth is heading+90 (right) or heading-90 (left). Ignored when lookAzimuthDeg is given", s_lookDirections, "right");
    props["lookAzimuthDeg"] = makeNumberParam("lookAzimuthDeg", "Explicit antenna look azimuth (boresight ground azimuth, degrees clockwise from north); overrides headingDeg+lookDirection. Supply it explicitly or not at all — UIs must not auto-fill the default", 0.0);
    props["demUnit"] = makeEnumParam("demUnit", "DEM elevation unit (a declared SICNU_DEM_UNIT metadata on the DEM overrides it)", s_demUnits, "meters");
    props["flagMask"] = makeBooleanParam("flagMask", "Write the Byte layover/shadow validity mask band", true);
    props["flagIncidence"] = makeBooleanParam("flagIncidence", "Write the local incidence angle band (degrees)", true);
    props["polarizations"] = makeStringParam("polarizations", "Comma-separated polarizations (e.g. VV,VH) recorded on the output", "");
    props["sensor"] = makeStringParam("sensor", "Sensor/instrument id recorded on the output", "");

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeRasterParam("output", "Terrain correction raster path");
    outputs["calibration"] = makeStringParam("calibration", "Calibration state of band 1 (gamma0)");
    outputs["bands"] = makeIntegerParam("bands", "Number of output bands");
    outputs["incidenceBand"] = makeIntegerParam("incidenceBand", "1-based local incidence angle band (0 when disabled)");
    outputs["maskBand"] = makeIntegerParam("maskBand", "1-based validity mask band (0 when disabled)");
    outputs["layout"] = makeStringParam("layout", "Human-readable band layout description");

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"input", "output", "dem"});
    return root;
}

Json::Value RsSarTerrainCorrectionOperator::metadata() const {
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append("sar");
    meta["tags"].append("terrain");
    meta["tags"].append("radiometry");
    meta["purpose"] = "Full DEM terrain correction product: terrain-flattened gamma0 "
                      "(sigma0·sinθi/sinθ0 from a co-registered DEM in radar geometry) "
                      "plus an optional layover/shadow validity mask and the local "
                      "incidence angle band.";
    meta["prerequisites"].append("sigma0 raster (linear power) and a DEM on the exact "
                                 "same grid (radar geometry for GRD products), plus the "
                                 "scene incidence angle and platform heading.");
    meta["workflowHints"].append("rs:sar_terrain_flatten writes the 2-band gamma0+mask "
                                 "product; this operator is the 3-band product "
                                 "(gamma0 + validity mask + local incidence).");
    meta["limitations"].append("Plane-fit RTC model, NOT range-Doppler terrain correction.");
    meta["limitations"].append("The DEM must be co-registered with the input in radar "
                               "geometry; no resampling is performed.");
    meta["limitations"].append("Facets with a local incidence angle >= 85° are masked as "
                               "layover/shadow.");
    meta["limitations"].append("The output includes the layover/shadow validity mask and "
                               "the local incidence angle band (both optional via "
                               "flagMask/flagIncidence).");
    Json::Value contract(Json::objectValue);
    contract["modality"] = "sar";
    meta["x-rs-contract"] = contract;
    return meta;
}

Json::Value RsSarTerrainCorrectionOperator::executionEstimate() const {
    Json::Value est(Json::objectValue);
    est["tileWidth"] = 256;
    est["tileHeight"] = 256;
    est["estimatedRamBytes"] = Json::Value::UInt64( 8ULL * 256ULL * 256ULL * 4ULL );
    return est;
}

Json::Value RsSarTerrainCorrectionOperator::run(const Json::Value& params,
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
    const bool flagMask = getBool(params, "flagMask", true);
    const bool flagIncidence = getBool(params, "flagIncidence", true);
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
                            "terrain-correction factor under the documented sigma0 assumption" );
    if (band < 1 || band > src.bandCount()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "band out of range: " + std::to_string(band));
    }

    // Scene-geometry provenance (R25-A FEAT-1, mirrors rs:sar_terrain_flatten):
    // explicit parameter > metadata declared on the input
    // (SICNU_SAR_INCIDENCE_DEG / SICNU_SAR_HEADING_DEG /
    // SICNU_SAR_LOOK_AZIMUTH_DEG) > documented default + warning.
    double incidenceDeg = 30.0;
    std::string incidenceSource = "default";
    if (params.isMember("incidenceDeg") && params["incidenceDeg"].isNumeric()) {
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
    if (params.isMember("headingDeg") && params["headingDeg"].isNumeric()) {
        headingDeg = params["headingDeg"].asDouble();
        headingSource = "parameter";
    } else if (const std::optional<double> declared =
                   sicnu::sar::datasetMetaDouble(src, sicnu::sar::kHeadingKey)) {
        headingDeg = *declared;
        headingSource = "input_metadata";
    }
    // Physical domain (0, 90) degrees — the refusal rs:sar_backscatter and
    // rs:sar_terrain_masks already apply (see flatten's twin note; R24-A).
    // Applies to the RESOLVED value: metadata-declared garbage fails closed
    // with the source named.
    if (!(incidenceDeg > 0.0 && incidenceDeg < 90.0))
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "incidenceDeg must be in (0, 90) degrees, got " +
                                  std::to_string(incidenceDeg) + " (source: " + incidenceSource + ")");
    // #785: the antenna look azimuth is orthogonal to the flight heading;
    // derive it from the antenna side unless the boresight is given
    // explicitly (parameter first, then the declared
    // SICNU_SAR_LOOK_AZIMUTH_DEG). The old code fed the heading itself into
    // the geometry.
    double lookAzimuthDeg = 0.0;
    std::string lookAzimuthSource = "derived_from_heading";
    if (params.isMember("lookAzimuthDeg") && params["lookAzimuthDeg"].isNumeric()) {
        lookAzimuthDeg = params["lookAzimuthDeg"].asDouble();
        if (!std::isfinite(lookAzimuthDeg)) {
            throw RSOperatorError(ErrorCode::InvalidParameter,
                                  "lookAzimuthDeg must be a finite angle in degrees");
        }
        lookAzimuthSource = "parameter";
    } else if (const std::optional<double> declared =
                   sicnu::sar::datasetMetaDouble(src, sicnu::sar::kLookAzimuthKey)) {
        lookAzimuthDeg = *declared;
        lookAzimuthSource = "input_metadata";
    } else {
        lookAzimuthDeg = sicnu::sar::lookAzimuthFromHeading(headingDeg, lookDirection == "right");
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
    options.applyShadowMask = flagMask;
    options.writeIncidenceBand = flagIncidence;
    options.demUnitScale = demUnitScale;

    // Kernel band layout: band 1 = gamma0; band 2 = Float32 mask (0/1/255) when enabled;
    // last band = local incidence (degrees) when enabled.
    const int outBands = 1 + (flagMask ? 1 : 0) + (flagIncidence ? 1 : 0);
    const int maskBand = flagMask ? 2 : 0;
    const int incidenceBand = flagIncidence ? (flagMask ? 3 : 2) : 0;

    context.reportProgress(0.05, "Running DEM terrain correction");
    GdalStreamingOutput dst(QString::fromStdString(outputPath), src.width(), src.height(),
                            outBands, GDT_Float32, src.geoTransform(), src.projection());
    if (!dst.isOpen()) {
        throw RSOperatorError(ErrorCode::GdalError, "Cannot create output raster");
    }
    // Per-band sentinels with the GTiff tag-ordering rule (#854): GeoTIFF
    // serializes ONE GDAL_NODATA tag per dataset (last write wins for every
    // band on re-open), so every NaN band is declared FIRST and the
    // Byte-valued mask's 255 LAST — otherwise the mask's no-data pixels read
    // back as valid foreground data.
    dst.setBandNoDataValue(1, std::numeric_limits<float>::quiet_NaN());
    if (incidenceBand > 0) {
        dst.setBandNoDataValue(incidenceBand, std::numeric_limits<float>::quiet_NaN());
    }
    if (maskBand > 0) {
        dst.setBandNoDataValue(maskBand, 255.0); // kernel mask sentinel
    }

    const bool ok = sicnu::sar::terrainFlattenRaster(src, band, demDs, options, nodata,
                                                     dst, 256, polarizations, sensor);
    if (!ok) {
        dst.abandon();
        throw RSOperatorError(ErrorCode::GdalError,
                              "SAR terrain correction failed while streaming");
    }
    // Radiometric state in the shared vocabulary. When the input declared
    // nothing, the sigma0 assumption is persisted as machine-readable
    // provenance so downstream guards can see it (a log line does not travel
    // with the artifact).
    dst.setMetadataItem("SICNU_RADIOMETRIC_STATE", "gamma0");
    if ( stateCheck == sicnu::sar::SarStateCheck::OkUndeclared )
        dst.setMetadataItem("SICNU_SAR_STATE_ASSUMED", "sigma0_legacy_undeclared");
    // #1165: the numeric domain carries the same assumption provenance as in
    // terrain_flatten, independently of the calibration declaration — a
    // legacy raster with no SICNU_SAR_DOMAIN is processed as linear power
    // whether it declares sigma0 or nothing at all, and a legacy dB product
    // would be exponentially mis-scaled under that assumption (downstream
    // guards can see and warn on the flag). #2865: this write used to sit
    // inside the undeclared branch, so a declared-sigma0 input lost it.
    if ( declaredDomain.isEmpty() )
        dst.setMetadataItem("SICNU_SAR_DOMAIN_ASSUMED", "linear_power");
    // Propagate the resolved scene geometry (chainability with
    // rs:sar_terrain_masks); default-sourced guesses are NOT stamped —
    // including the 90° look azimuth the default heading derives (R25-A
    // FEAT-1, R1-9 — same ruling as rs:sar_terrain_flatten).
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

    std::string layout = "band 1: gamma0 (Float32)";
    if (maskBand > 0) {
        layout += "; band 2: validity mask (Float32-valued: 1=valid, 0=layover/shadow, 255=nodata)";
    }
    if (incidenceBand > 0) {
        layout += "; band " + std::to_string(incidenceBand) +
                  ": local incidence angle (degrees, Float32)";
    }

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["calibration"] = "gamma0";
    result["bands"] = outBands;
    result["incidenceBand"] = incidenceBand;
    result["maskBand"] = maskBand;
    result["layout"] = layout;
    result["incidenceDeg"] = incidenceDeg;
    result["headingDeg"] = headingDeg;
    result["lookAzimuthDeg"] = lookAzimuthDeg;
    result["incidenceSource"] = incidenceSource;
    result["headingSource"] = headingSource;
    result["lookAzimuthSource"] = lookAzimuthSource;
    context.reportProgress(1.0, "SAR terrain correction complete");
    return result;
}

} // namespace sicnu::operators::rs
