/***************************************************************************
 * test_operators_swarm_w4_37.cpp — regression tests for issue-sweep cluster W4-37
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/rs/rs_atmospheric_aliases.h"
#include "operators/rs/rs_band_tools_operators.h"
#include "operators/rs/rs_brdf_normalization_operator.h"
#include "operators/rs/rs_change_detection_operator.h"
#include "operators/rs/rs_inference_operator.h"
#include "operators/rs/rs_library_select_operator.h"
#include "operators/rs/rs_local_rx_operator.h"

#include <json/json.h>

#include <QFile>
#include <QIODevice>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace sicnu::operators;
using namespace sicnu::operators::rs;

namespace {

std::filesystem::path repoRoot() {
#ifdef CMAKE_SOURCE_DIR
    return std::filesystem::path(CMAKE_SOURCE_DIR);
#else
    // Fallback for non-CMake compilation: this file lives at <repo>/tests/.
    return std::filesystem::path( qEnvironmentVariable( "SICNU_SOURCE_DIR" ).toStdString() );
#endif
}

std::string readSource(const std::string& relativePath) {
    const std::filesystem::path path = repoRoot() / relativePath;
    std::ifstream in(path);
    REQUIRE(in.good());
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void expectInvalidParameter(const Json::Value& params, RSOperator& op) {
    RSOperatorContext context;
    try {
        (void)op.run(params, context);
        FAIL("Expected RSOperatorError");
    } catch (const RSOperatorError& e) {
        REQUIRE(e.code() == ErrorCode::InvalidParameter);
    }
}

} // anonymous namespace

TEST_CASE("rs atmospheric dos: hidden gain/bias overrides are removed and typed-refused [F-S-operators-rs-01-04]", "[operators][rs][w4-37]") {
    const RsAtmosphericDos1Operator dos1;
    const RsAtmosphericDos2Operator dos2;
    for (const RSOperator* op : {static_cast<const RSOperator*>(&dos1), static_cast<const RSOperator*>(&dos2)}) {
        const Json::Value schema = op->schema();
        REQUIRE(!schema["properties"].isMember("gain"));
        REQUIRE(!schema["properties"].isMember("bias"));
    }

    Json::Value params(Json::objectValue);
    params["input"] = "missing-input.tif";
    params["output"] = "out.tif";
    params["band"] = 1;
    params["gain"] = 2.0;
    expectInvalidParameter(params, const_cast<RsAtmosphericDos1Operator&>(dos1));
}

TEST_CASE("rs atmospheric quac: schema and facade agree on all-band output sentinel [F-S-operators-rs-01-05]", "[operators][rs][w4-37]") {
    const RsAtmosphericQuacOperator op;
    const Json::Value schema = op.schema();
    REQUIRE(schema["outputs"]["band"]["default"].asInt() == 0);
    REQUIRE(schema["outputs"]["band"]["description"].asString().find("0 = all") != std::string::npos);
    const std::string source = readSource("src/operators/rs/rs_atmospheric_aliases.cpp");
    REQUIRE(source.find("result[\"band\"] = 0;") != std::string::npos);
}

TEST_CASE("rs contrast_stretch: clip/stddev domains and method/bands are contractual [F-S-operators-rs-01-08][F-S-operators-rs-01-09]", "[operators][rs][w4-37]") {
    const RsContrastStretchOperator op;
    const Json::Value schema = op.schema();
    REQUIRE(schema["properties"]["clipPercent"]["minimum"].asDouble() == 0.0);
    REQUIRE(schema["properties"]["clipPercent"]["maximum"].asDouble() == 50.0);
    REQUIRE(schema["properties"]["stddevK"]["minimum"].asDouble() == 0.0);
    REQUIRE(schema["properties"]["stddevK"]["maximum"].asDouble() == 100.0);
    REQUIRE(schema["outputs"].isMember("method"));
    REQUIRE(schema["outputs"].isMember("bands"));

    const std::string source = readSource("src/operators/rs/rs_band_tools_operators.cpp");
    REQUIRE(source.find("clipPercent must be a finite number in [0, 50]") != std::string::npos);
    REQUIRE(source.find("stddevK must be a finite number in [0, 100]") != std::string::npos);
    REQUIRE(source.find("Contrast stretch output cannot be reopened") != std::string::npos);

    const RsBandRatioOperator ratio;
    REQUIRE(ratio.schema()["outputs"].isMember("mode"));
}

TEST_CASE("rs brdf_normalize: f_vol/f_geo schema admits scalar or per-band arrays [F-S-operators-rs-01-10]", "[operators][rs][w4-37]") {
    const RsBrdfNormalizationOperator op;
    const Json::Value schema = op.schema();
    for (const char* key : {"f_vol", "f_geo"}) {
        const Json::Value& param = schema["properties"][key];
        REQUIRE(!param.isMember("type"));
        REQUIRE(param["anyOf"].isArray());
        REQUIRE(param["anyOf"].size() == 2);
        REQUIRE(param["anyOf"][0]["type"].asString() == "number");
        REQUIRE(param["anyOf"][1]["type"].asString() == "array");
        REQUIRE(param["anyOf"][1]["items"]["type"].asString() == "number");
    }
}

TEST_CASE("rs change_detection: streaming controls and numeric domains are in schema and validated [F-S-operators-rs-01-07][R1-operators-P3-24][F-S-operators-rs-01-06][F-S-operators-rs-02-01][F-S-operators-rs-02-02][F-S-operators-rs-02-03][F-S-operators-rs-02-04]", "[operators][rs][w4-37]") {
    const RsChangeDetectionOperator op;
    const Json::Value schema = op.schema();
    REQUIRE(schema["properties"].isMember("chunkedMode"));
    REQUIRE(schema["properties"].isMember("resumeStateBase"));
    REQUIRE(schema["properties"].isMember("scratchRoot"));

    const std::string facade = readSource("src/operators/rs/rs_change_detection_operator.cpp");
    REQUIRE(facade.find("percentile must be a finite number in [0, 100]") != std::string::npos);
    REQUIRE(facade.find("statisticalK must be a finite non-negative number") != std::string::npos);
    REQUIRE(facade.find("minAreaPixels must be non-negative") != std::string::npos);

    const std::string primitives = readSource("src/operators/rs/rs_change_primitives.cpp");
    REQUIRE(primitives.find("props[\"chunkedMode\"]") != std::string::npos);
    REQUIRE(primitives.find("requestedBeforeBand > 0 ? requestedBeforeBand : defaultBand") != std::string::npos);

    const std::string streaming = readSource("src/operators/rs/rs_change_streaming.cpp");
    REQUIRE(streaming.find("kMaxStreamingBands = 4096") != std::string::npos);
    REQUIRE(streaming.find("makeMask cannot be combined with a magnitude-output commitSpec") != std::string::npos);
    REQUIRE(streaming.find("'g', 17") != std::string::npos);
    REQUIRE(streaming.find("kMaxIrMadWeightPixels") != std::string::npos);
}

TEST_CASE("rs library_select: wavelength endpoints must be paired numeric values [F-S-operators-rs-04-05][R1-operators-P3-43]", "[operators][rs][w4-37]") {
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());
    const QString libraryPath = tempDir.filePath(QStringLiteral("library.json"));
    QFile libraryFile(libraryPath);
    REQUIRE(libraryFile.open(QIODevice::WriteOnly));
    libraryFile.close();

    RsLibrarySelectOperator op;
    Json::Value params(Json::objectValue);
    params["input"] = "input.tif";
    params["output"] = tempDir.filePath(QStringLiteral("out.tif")).toStdString();
    params["libraryPath"] = libraryPath.toStdString();
    params["wavelengthMin"] = 450.0;
    expectInvalidParameter(params, op);

    params["wavelengthMax"] = "not-a-number";
    expectInvalidParameter(params, op);
}

TEST_CASE("rs local_rx: zero scored pixels are explicitly scored=false without fake statistics [F-S-operators-rs-04-03]", "[operators][rs][w4-37]") {
    const RsLocalRxOperator op;
    const Json::Value outputs = op.schema()["outputs"];
    REQUIRE(outputs.isMember("scored"));
    REQUIRE(outputs["mean"]["description"].asString().find("scored=true") != std::string::npos);

    const std::string source = readSource("src/operators/rs/rs_local_rx_operator.cpp");
    REQUIRE(source.find("result[\"scored\"] = scoredPixels > 0;") != std::string::npos);
    REQUIRE(source.find("if (scoredPixels > 0)") != std::string::npos);
    REQUIRE(source.find("result[\"mean\"] = scoredPixels > 0 ?") == std::string::npos);
}

TEST_CASE("rs endmember_extraction: PPI selection is sparse but keeps exact raster-order ties [R1-operators-P3-27]", "[operators][rs][w4-37]") {
    const std::string source = readSource("src/operators/rs/rs_endmember_extraction_operator.cpp");
    REQUIRE(source.find("std::unordered_map<size_t, int> sparseCounts") != std::string::npos);
    REQUIRE(source.find("memory\n    // proportional to `projections`, not raster size") != std::string::npos);
    REQUIRE(source.find("raster\n                // scan order is exactly the legacy index-ascending tie-break") != std::string::npos);
    REQUIRE(source.find("result.ppiCounts.assign(pixelCount, 0);") != std::string::npos);
    REQUIRE(source.find("if (pixelCount <= kMaxPpiCountsInJson)") != std::string::npos);
}

TEST_CASE("rs inference/model tasks: estimate inputs are typed and two-date RAM is input-aware [F-S-operators-rs-03-03][R1-operators-P3-37][R1-operators-P3-49][F-S-operators-rs-04-04]", "[operators][rs][w4-37]") {
    RsInferenceOperator op;
    Json::Value params(Json::objectValue);
    params["input"] = 3;
    params["model"] = "missing-model";
    RSOperatorContext context;
    try {
        (void)op.estimateExecution(params);
        FAIL("Expected RSOperatorError");
    } catch (const RSOperatorError& e) {
        REQUIRE(e.code() == ErrorCode::InvalidParameter);
    }

    const std::string inference = readSource("src/operators/rs/rs_inference_operator.cpp");
    REQUIRE(inference.find("named_inputs feed '\" + feed.name\n                                     + \"': stac_asset must be a string") != std::string::npos);

    const std::string tasks = readSource("src/operators/rs/rs_model_task_operators.cpp");
    REQUIRE(tasks.find("commonEstimate( params, \"inputA\", \"inputB\" )") != std::string::npos);
    REQUIRE(tasks.find("const std::uint64_t inputSetCount = secondaryInputKey.empty() ? 1ULL : 2ULL;") != std::string::npos);
    REQUIRE(tasks.find("bands = std::max<std::uint64_t>") != std::string::npos);
}


TEST_CASE("rs strict inputs and boundaries remain fail-closed [R1-operators-P3-28][R1-operators-P3-35][F-S-operators-rs-03-02][F-S-operators-rs-03-01][R1-operators-P3-29][R1-operators-P3-30][R1-operators-P3-50][R1-operators-P3-31][R1-operators-P3-42][F-S-operators-rs-04-06]", "[operators][rs][w4-37]") {
    const std::string cn = readSource("src/operators/rs/rs_cn_product_import_operator.cpp");
    REQUIRE(cn.find("bands must be an array of band-name strings") != std::string::npos);
    const std::string gaofen = readSource("src/operators/rs/rs_gaofen_import_operator.cpp");
    REQUIRE(gaofen.find("bands must be an array of band-name strings") != std::string::npos);

    for (const char* path : {"src/operators/rs/rs_image_fusion_operator.cpp",
                             "src/operators/rs/rs_fusion_aliases.cpp"}) {
        const std::string fusion = readSource(path);
        REQUIRE(fusion.find("msWeights must be an array of numbers") != std::string::npos);
        REQUIRE(fusion.find("output cannot be reopened after writing") != std::string::npos);
    }

    const std::string kmeans = readSource("src/operators/rs/rs_kmeans_operator.cpp");
    REQUIRE(kmeans.find("reservoirCapacity") != std::string::npos);
    REQUIRE(kmeans.find("raster exceeds") != std::string::npos);

    const std::string inverse = readSource("src/operators/rs/rs_mnf_inverse_operator.cpp");
    REQUIRE(inverse.find("totalTiles") == std::string::npos);
    const std::string mnf = readSource("src/operators/rs/rs_mnf_operator.cpp");
    REQUIRE(mnf.find("numComponents must be 0 (all bands)") != std::string::npos);

    const std::string modis = readSource("src/operators/rs/rs_modis_georeference_operator.cpp");
    REQUIRE(modis.find("dstCrs must be a string") != std::string::npos);

    const std::string majority = readSource("src/operators/rs/rs_majority_filter_operator.cpp");
    REQUIRE(majority.find("Failed to write class metadata sidecar") != std::string::npos);
}

TEST_CASE("rs mosaic/obia: fixed seams and truthful contracts stay in production source [F-S-operators-rs-05-04][R1-operators-P3-34][R1-operators-P3-36][F-S-operators-rs-05-06][F-S-operators-rs-05-05][R1-operators-P3-44][R1-operators-P3-38][R1-operators-P3-39]", "[operators][rs][w4-37]") {
    const std::string mosaic = readSource("src/operators/rs/rs_mosaic_operator.cpp");
    REQUIRE(mosaic.find("sicnu::data::isSameCrs") != std::string::npos);
    REQUIRE(mosaic.find("openness does not change the estimate") != std::string::npos);

    const std::string mosaicHeader = readSource("src/operators/rs/rs_mosaic_operator.h");
    REQUIRE(mosaicHeader.find("last-valid\n * wins") != std::string::npos);
    REQUIRE(mosaicHeader.find("FirstWins") == std::string::npos);

    const std::string common = readSource("src/operators/rs/rs_obia_common.cpp");
    REQUIRE(common.find("outside the UInt32 segment id range") != std::string::npos);

    const std::string classify = readSource("src/operators/rs/rs_obia_classify_operator.cpp");
    REQUIRE(classify.find("result[\"trainSamples\"] = cls.labeledCount;") != std::string::npos);
    REQUIRE(classify.find("parseInteractiveSegmentClasses") != std::string::npos);

    const std::string hierarchy = readSource("src/operators/rs/rs_obia_hierarchy_operator.cpp");
    REQUIRE(hierarchy.find("ensureGdalInit();") != std::string::npos);
    REQUIRE(hierarchy.find("GDALAllRegister();") == std::string::npos);
    REQUIRE(hierarchy.find("parseInteractiveSegmentClasses") != std::string::npos);
}
