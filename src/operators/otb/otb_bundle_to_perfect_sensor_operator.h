/***************************************************************************
 * otb_bundle_to_perfect_sensor_operator.h — OTB BundleToPerfectSensor
 *
 * Thin adapter over OtbOperatorBase for pan-sharpening: the fusion dialog's
 * former inline QProcess lambda (thin-client migration, Desktop Workbench
 * UX 4.0). Args follow the otbcli_BundleToPerfectSensor contract:
 *   -in <multispectral> -inp <panchromatic> -out <output>
 ***************************************************************************/
#pragma once

#include "otb_operator_base.h"

#include "operators/framework/rs_schema.h"

namespace sicnu::operators::otb {

class OtbBundleToPerfectSensorOperator : public OtbOperatorBase {
public:
    std::string name() const override { return "otb:bundle_to_perfect_sensor"; }
    std::string displayName() const override { return "OTB Bundle To Perfect Sensor"; }
    std::string group() const override { return "fusion"; }
    std::string description() const override {
        return "Pan-sharpen a multispectral image with a panchromatic image (OTB).";
    }

    Json::Value schema() const override {
        using namespace schema;
        Json::Value props(Json::objectValue);
        props["ms"] = makeRasterParam("ms", "Multispectral raster input file path");
        props["pan"] = makeRasterParam("pan", "Panchromatic raster input file path");
        props["output"] = makeOutputParam("output", "Pan-sharpened output raster file path", "tif");

        Json::Value outputs(Json::objectValue);
        outputs["output"] = makeStringParam("output", "Pan-sharpened output raster file path");

        return buildSchema(displayName(), description(), props, outputs, {"ms", "pan"});
    }

    Json::Value metadata() const override {
        Json::Value meta(Json::objectValue);
        meta["group"] = group();
        meta["displayName"] = displayName();
        meta["description"] = description();
        meta["tags"].append("fusion");
        meta["tags"].append("pan-sharpening");
        meta["tags"].append("otb");
        meta["purpose"] = "Fuse a multispectral raster with a higher-resolution panchromatic raster.";
        meta["prerequisites"].append("The multispectral and panchromatic rasters must overlap spatially.");
        meta["workflowHints"].append("Provide the multispectral raster as 'ms' and the panchromatic raster as 'pan'.");
        meta["limitations"].append("Delegates radiometric fusion behavior to the OTB BundleToPerfectSensor application.");
        return meta;
    }

protected:
    QString otbApplicationName() const override { return QStringLiteral( "BundleToPerfectSensor" ); }

    QStringList buildOtbArgs( const Json::Value& params, RSOperatorContext& context ) const override;
};

} // namespace sicnu::operators::otb
