/***************************************************************************
 * rs_radiometric_calibration_operator.cpp  —  Radiometric calibration RSOperator
 ***************************************************************************/
#include "rs_radiometric_calibration_operator.h"
#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "processing/algorithms/radiometric_calibration.h"
#include "processing/algorithms/satellite_products.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QFile>
#include <QString>
#include <QList>
#include <vector>

namespace sicnu::operators::rs {

using namespace params;

namespace {
const std::vector<std::string> s_units = {
    "radiance", "toa_reflectance", "brightness_temperature"
};
} // anonymous namespace

Json::Value RsRadiometricCalibrationOperator::schema() const
{
    using namespace schema;
    Json::Value props(Json::objectValue);
    props["input"] = makeRasterParam("input", "Input raster (DN values)");
    props["output"] = makeOutputParam("output", "Output calibrated raster", "tif");
    props["metadata_path"] = makeStringParam("metadata_path",
        "Path to Landsat *_MTL.txt or Sentinel-2 MTD_*.xml (optional; falls back to embedded GDAL metadata)", "");
    props["unit"] = makeEnumParam("unit", "Output physical unit", s_units, "radiance");

    Json::Value bands = makeIntegerParam("bands", "Optional 1-based band indices (default: all bands)", 0);
    bands["type"] = "array";
    bands["items"] = Json::Value(Json::objectValue);
    bands["items"]["type"] = "integer";
    bands["required"] = false;
    props["bands"] = bands;

    Json::Value outputs(Json::objectValue);
    outputs["output"] = makeOutputParam("output", "Calibrated raster path", "tif");
    outputs["unit"] = makeStringParam("unit", "Applied output unit", "");
    outputs["bandCount"] = makeIntegerParam("bandCount", "Number of processed bands", 0);

    Json::Value root = makeRootSchema(displayName(), description(), props, outputs);
    root["required"] = makeRequired({"input", "output"});
    return root;
}

Json::Value RsRadiometricCalibrationOperator::metadata() const
{
    Json::Value meta(Json::objectValue);
    meta["group"] = group();
    meta["displayName"] = displayName();
    meta["description"] = description();
    meta["tags"].append("radiometric");
    meta["tags"].append("calibration");
    meta["tags"].append("preprocessing");
    meta["purpose"] = "Convert DN to radiance / TOA reflectance / brightness temperature "
                      "before quantitative analysis or multi-temporal comparison.";
    meta["workflowHints"].append("Run after rs:landsat_import / rs:sentinel2_import, "
                                 "before rs:atmospheric_correction or rs:spectral_index.");
    meta["limitations"].append("Coefficients are read from MTL/MTD metadata; "
                               "provide metadata_path for stacked rasters without embedded coefficients.");
    meta["limitations"].append("Brightness temperature requires thermal-band K1/K2 constants.");
    return meta;
}

Json::Value RsRadiometricCalibrationOperator::executionEstimate() const
{
    // Streaming: 256x256 stream tiles (kTile in
    // RadiometricCalibration::processFile) with the source tile and one float
    // output buffer in flight -> ~0.5 MiB.
    Json::Value est(Json::objectValue);
    est["tileWidth"] = 256;
    est["tileHeight"] = 256;
    est["estimatedRamBytes"] = 524288;
    return est;
}

Json::Value RsRadiometricCalibrationOperator::run(const Json::Value &params,
                                                  RSOperatorContext &context)
{
    if (!params.isObject()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "Operator parameters must be a JSON object");
    }

    const std::string inputPath = requireString(params, "input");
    const std::string outputPath = requireString(params, "output");

    if (!fileExists(inputPath)) {
        throw RSOperatorError(ErrorCode::FileNotFound,
                              "Input raster not found: " + inputPath);
    }

    // Double-calibration guard (R28-T01 WP04): an input that already carries
    // a physical radiometric state has DN coefficients applied once — running
    // it through this operator again re-applies DN→physical formulas to
    // already-physical values and silently mislabels the output. Atmospheric
    // correction and rs:sar_calibrate already refuse this way; the natural
    // failure here is the output sitting next to the original MTL/MTD, where
    // autoDetectMetadataFile finds the same coefficients again. A DN-stamped
    // (or un-stamped) raster is the legitimate input and passes.
    {
        const QString inputState =
            SatelliteProducts::readRadiometricState(QString::fromStdString(inputPath));
        if (inputState == SatelliteProducts::kRadiometricStateRadiance ||
            inputState == SatelliteProducts::kRadiometricStateToaReflectance ||
            inputState == SatelliteProducts::kRadiometricStateSurfaceReflectance ||
            inputState == SatelliteProducts::kRadiometricStateBrightnessTemperature) {
            throw RSOperatorError(
                ErrorCode::InvalidInputData,
                "Input raster already carries radiometric state '" +
                    inputState.toStdString() +
                    "' (SICNU_RADIOMETRIC_STATE): calibrating it again would re-apply "
                    "DN coefficients to physical values. Calibrate the original DN "
                    "product instead.");
        }
    }

    const std::string metadataPathParam = getString(params, "metadata_path", "");
    const std::string unit = getEnum(params, "unit", s_units, "radiance");

    // Auto-detect the sensor metadata file (MTL/MTD) next to the input when the
    // caller did not supply one — "metadata automatically detected" workflow.
    QString metadataPath = QString::fromStdString(metadataPathParam);
    if (metadataPath.isEmpty()) {
        QString detectError;
        metadataPath = RadiometricCalibration::autoDetectMetadataFile(
            QString::fromStdString(inputPath), &detectError);
        // Ambiguous sibling metadata must fail closed, not guess (#699).
        if (metadataPath.isEmpty() && !detectError.isEmpty())
            throw RSOperatorError(ErrorCode::InvalidInputData,
                                  detectError.toStdString());
        if (!metadataPath.isEmpty())
            context.logInfo("Auto-detected calibration metadata: " + metadataPath.toStdString());
    }

    int unitCode = 0; // Radiance
    if (unit == "toa_reflectance") unitCode = 1;
    else if (unit == "brightness_temperature") unitCode = 2;

    // Optional band selection (1-based indices). Empty -> all bands. A
    // non-integral entry (2.5, "3") used to be silently dropped, which
    // emptied the list and silently widened the run to ALL bands — refuse
    // instead so the caller learns their request was malformed. Out-of-range
    // integers remain refused by RadiometricCalibration::processFile.
    QList<int> bandIndices;
    if (params.isMember("bands") && !params["bands"].isArray()) {
        throw RSOperatorError(ErrorCode::InvalidParameter,
                              "bands must be an array of 1-based integer band indices");
    }
    if (params.isMember("bands") && !params["bands"].empty()) {
        for (Json::ArrayIndex i = 0; i < params["bands"].size(); ++i) {
            if (!params["bands"][i].isInt()) {
                throw RSOperatorError(
                    ErrorCode::InvalidParameter,
                    "bands entries must be integers (1-based); entry " +
                        std::to_string(i) + " is not integral");
            }
            bandIndices.append(params["bands"][i].asInt());
        }
    }

    context.logInfo("Radiometric calibration (" + unit + ") on " + inputPath);
    context.reportProgress(0.1, "Loading calibration metadata");

    QString errorMessage;
    if (!RadiometricCalibration::processFile(
            QString::fromStdString(inputPath),
            QString::fromStdString(outputPath),
            metadataPath,
            unitCode, bandIndices, &errorMessage,
            [&](double frac, const QString &msg) {
                context.reportProgress(0.1 + 0.85 * frac, msg.toStdString());
                context.throwIfCancelled();
            })) {
        throw RSOperatorError(ErrorCode::ComputationError,
                              "Radiometric calibration failed: " + errorMessage.toStdString());
    }

    context.throwIfCancelled();
    context.reportProgress(1.0, "Radiometric calibration complete");

    // Record the radiometric state so downstream multi-date operators can
    // verify comparability (ADR 0114). BT is a physical quantity like radiance
    // and is recorded under its own state id.
    const char *state = SatelliteProducts::kRadiometricStateRadiance;
    if ( unit == "toa_reflectance" )
        state = SatelliteProducts::kRadiometricStateToaReflectance;
    else if ( unit == "brightness_temperature" )
        state = SatelliteProducts::kRadiometricStateBrightnessTemperature;
    QString stateError;
    if ( !SatelliteProducts::setRadiometricState( QString::fromStdString( outputPath ),
                                                  state, &stateError ) )
    {
        // Downstream multi-date operators rely on this stamp to prove
        // comparability; an unstamped radiance product that claims success is
        // silently indistinguishable from digital numbers. Remove it and fail
        // typed (same rule as the import plan) (#2159).
        QFile::remove( QString::fromStdString( outputPath ) );
        throw RSOperatorError(
            ErrorCode::ComputationError,
            "Radiometric calibration produced an output but its radiometric-state "
            "stamp could not be written; the output was removed: " +
                stateError.toStdString() );
    }

    // Report the actual number of processed bands (empty bandIndices = all bands).
    int processedBandCount = static_cast<int>(bandIndices.size());
    if (processedBandCount == 0) {
        GdalDatasetWrapper src;
        if (src.open(QString::fromStdString(inputPath)))
            processedBandCount = src.bandCount();
    }

    Json::Value result(Json::objectValue);
    result["output"] = outputPath;
    result["unit"] = unit;
    result["bandCount"] = processedBandCount;
    return result;
}

} // namespace sicnu::operators::rs
