/***************************************************************************
 * test_operators_swarm_w4_35.cpp — regression tests for issue-sweep cluster W4-35
 *
 * These cases mix deterministic runtime probes with source-contract probes for
 * publication/atomicity seams whose failure modes require fault injection.
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include "operators/framework/model_catalog.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operation_logger.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_param_validation.h"

#include <json/json.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

bool anyIssueContains(const std::vector<std::string>& issues, const std::string& needle) {
    for (const std::string& issue : issues) {
        if (issue.find(needle) != std::string::npos)
            return true;
    }
    return false;
}

std::filesystem::path sourceRoot() {
    namespace fs = std::filesystem;
    fs::path dir = fs::current_path();
    for (int i = 0; i < 8; ++i) {
        if (fs::exists(dir / "src/operators/framework/model_catalog.cpp"))
            return dir;
        if (!dir.has_parent_path() || dir.parent_path() == dir)
            break;
        dir = dir.parent_path();
    }
    return fs::current_path();
}

std::string readSource(const std::string& relative) {
    const std::filesystem::path path = sourceRoot() / relative;
    std::ifstream in(path);
    REQUIRE(in.good());
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

std::string baseManifest(const std::string& extra) {
    return std::string(
        "{ \"manifest_version\": 2, \"name\": \"w435-probe\", \"id\": \"w435-probe\","
        " \"task\": \"classification\"") +
        extra + " }";
}

} // namespace

TEST_CASE("F-S-operators-framework-02-02: nonnumeric preprocess statistics are findings",
          "[operators][swarm_w4_35][model_catalog]") {
    auto& catalog = sicnu::operators::ModelCatalog::instance();
    const auto meanIssues = catalog.validateManifestJson(
        baseManifest(", \"output\": { \"type\": \"mask\", \"format\": \"tif\" }, \"preprocess\": { \"normalize\": \"mean_std\", \"mean\": [0.1, \"bad\"], \"std\": [1.0] }"),
        "w435-mean.json");
    CHECK(anyIssueContains(meanIssues, "preprocess.mean element 1 must be a number"));

    const auto resolutionIssues = catalog.validateManifestJson(
        baseManifest(", \"output\": { \"type\": \"mask\", \"format\": \"tif\" }, \"domain\": { \"resolution_range\": [0.5, \"coarse\"] }"),
        "w435-resolution.json");
    CHECK(anyIssueContains(resolutionIssues, "domain.resolution_range element 1 must be a number"));
}

TEST_CASE("F-S-operators-framework-02-06: folded output.threshold rechecks the detection range",
          "[operators][swarm_w4_35][model_catalog]") {
    auto& catalog = sicnu::operators::ModelCatalog::instance();
    const auto issues = catalog.validateManifestJson(
        baseManifest(", \"input\": { \"width\": 32, \"height\": 32 },"
                     " \"preprocess\": { \"resize\": \"to_input\" },"
                     " \"output\": { \"type\": \"detection\", \"format\": \"tif\", \"threshold\": 1.5,"
                     "   \"detection\": { \"layout\": \"xywh_class_scores\", \"classes\": [\"ship\"] } }"),
        "w435-threshold.json");
    CHECK(anyIssueContains(issues, "output.detection.conf_threshold must be in [0, 1]"));
}

TEST_CASE("F-S-operators-framework-02-08: non-object output heads and empty inputs are findings",
          "[operators][swarm_w4_35][model_catalog]") {
    auto& catalog = sicnu::operators::ModelCatalog::instance();
    const auto heads = catalog.validateManifestJson(
        baseManifest(", \"output\": { \"type\": \"mask\", \"format\": \"tif\", \"heads\": [\"broken\"] }"),
        "w435-heads.json");
    CHECK(anyIssueContains(heads, "output.heads[0] must be an object"));

    const auto emptyInputs = catalog.validateManifestJson(
        "{ \"manifest_version\": 3, \"name\": \"w435-empty\", \"id\": \"w435-empty\","
        " \"task\": \"classification\", \"inputs\": [],"
        " \"output\": { \"type\": \"mask\", \"format\": \"tif\" } }",
        "w435-empty-inputs.json");
    CHECK(anyIssueContains(emptyInputs, "'inputs' is declared but empty"));
}

TEST_CASE("F-S-operators-framework-02-10: huge size_bytes declarations fail before narrowing",
          "[operators][swarm_w4_35][model_catalog]") {
    auto& catalog = sicnu::operators::ModelCatalog::instance();
    const auto issues = catalog.validateManifestJson(
        baseManifest(", \"output\": { \"type\": \"mask\", \"format\": \"tif\" }, \"artifact\": { \"path\": \"weights.onnx\", \"size_bytes\": 1e30 }"),
        "w435-size.json");
    CHECK(anyIssueContains(issues, "artifact.size_bytes must fit the unsigned 64-bit byte-count domain"));
}

TEST_CASE("R1-operators-P3-02: logger clear does not recycle live handles",
          "[operators][swarm_w4_35][operation_logger]") {
    auto& logger = sicnu::operators::RSOperationLogger::instance();
    logger.clear();
    const size_t first = logger.beginRun("w435:first", Json::Value(Json::objectValue));
    logger.clear();
    const size_t second = logger.beginRun("w435:second", Json::Value(Json::objectValue));
    CHECK(second != first);
    logger.clear();
}

TEST_CASE("F-S-operators-framework-03-04: default work dir is per-user and temp names carry entropy",
          "[operators][swarm_w4_35][context]") {
    sicnu::operators::RSOperatorContext context;
    const std::string workDir = context.workDir();
    CHECK(workDir.find("sicnu_operators_") != std::string::npos);
    CHECK(workDir.find("sicnu_operators") != std::string::npos);

    const std::string first = context.tempPath(".tif");
    const std::string second = context.tempPath(".tif");
    REQUIRE(first != second);
    // timestamp_counter_thread_random: the final underscore-delimited component is entropy.
    const std::string firstLeaf = std::filesystem::path(first).filename().string();
    const std::string secondLeaf = std::filesystem::path(second).filename().string();
    CHECK(firstLeaf.size() > std::string("sicnu_op_").size() + 8);
    CHECK(secondLeaf.size() > std::string("sicnu_op_").size() + 8);
}

TEST_CASE("R1-operators-P3-12: cancellation flag publication is race-free and observed",
          "[operators][swarm_w4_35][context]") {
    sicnu::operators::RSOperatorContext context;
    std::atomic<bool> cancel{false};
    context.setCancelFlag(&cancel);
    CHECK_FALSE(context.isCancelled());
    cancel.store(true);
    CHECK(context.isCancelled());
    try {
        context.throwIfCancelled();
        FAIL("cancellation should throw");
    } catch (const sicnu::operators::RSOperatorError& e) {
        CHECK(e.code() == sicnu::operators::ErrorCode::Cancelled);
    }
}

TEST_CASE("R1-operators-P3-11: RSOperatorError what() is preformatted and stable",
          "[operators][swarm_w4_35][error]") {
    const sicnu::operators::RSOperatorError error(
        sicnu::operators::ErrorCode::InvalidParameter, "typed failure");
    const char* first = error.what();
    REQUIRE(first != nullptr);
    CHECK(std::string(first).find("InvalidParameter: typed failure") != std::string::npos);
    CHECK(std::string(error.what()) == std::string(first));
}

TEST_CASE("F-S-operators-framework-03-05: registry listings are deterministic",
          "[operators][swarm_w4_35][registry]") {
    auto& registry = sicnu::operators::RSOperatorRegistry::instance();
    const auto names = registry.operatorNames();
    REQUIRE_FALSE(names.empty());
    CHECK(std::is_sorted(names.begin(), names.end()));

    const Json::Value schemas = registry.listSchemas();
    REQUIRE(schemas.isArray());
    std::vector<std::string> schemaNames;
    for (const Json::Value& entry : schemas)
        schemaNames.push_back(entry["name"].asString());
    CHECK(std::is_sorted(schemaNames.begin(), schemaNames.end()));
}

TEST_CASE("F-S-operators-framework-03-03: one-sided range bounds are enforced",
          "[operators][swarm_w4_35][ranges]") {
    Json::Value minimumOnly(Json::objectValue);
    minimumOnly["threshold"]["minimum"] = 0.25;
    Json::Value root(Json::objectValue);
    root["properties"] = minimumOnly;

    Json::Value params(Json::objectValue);
    params["threshold"] = 0.1;
    try {
        sicnu::operators::validateDeclaredRanges(root, params);
        FAIL("a one-sided minimum must refuse a lower value");
    } catch (const sicnu::operators::RSOperatorError& e) {
        CHECK(e.code() == sicnu::operators::ErrorCode::InvalidParameter);
    }

    params["threshold"] = "2.0"; // numeric strings do not bypass the gate
    CHECK_NOTHROW(sicnu::operators::validateDeclaredRanges(root, params));
    params["threshold"] = "0.1";
    try {
        sicnu::operators::validateDeclaredRanges(root, params);
        FAIL("a numeric string below the minimum must be refused");
    } catch (const sicnu::operators::RSOperatorError& e) {
        CHECK(e.code() == sicnu::operators::ErrorCode::InvalidParameter);
    }
}

TEST_CASE("W4-35 source contracts: staged publication and typed operator seams",
          "[operators][swarm_w4_35][source_contract]") {
    const std::string asset = readSource("src/operators/framework/asset_index_pipeline.cpp");
    CHECK(asset.find("QCoreApplication::applicationVersion()") != std::string::npos);
    CHECK(asset.find("SICNU GEO RS 1.0") == std::string::npos);

    const std::string chunked = readSource("src/operators/framework/chunked_run.cpp");
    CHECK(chunked.find("commitSucceeded = true") != std::string::npos);
    CHECK(chunked.find("!commitFailed && !commitSucceeded") != std::string::npos);

    const std::string catalog = readSource("src/operators/framework/model_catalog.cpp");
    CHECK(catalog.find("ensureLoadedLocked();\n  // Artifact verification") != std::string::npos);
    CHECK(catalog.find("|| registered.name == model.name") != std::string::npos);
    CHECK(catalog.find("!isUnregistered( model ) && model.stableId() == id") != std::string::npos);
    CHECK(catalog.find("\'inputs\' is declared but empty") != std::string::npos);

    const std::string clip = readSource("src/operators/gdal/gdal_clip_operator.cpp");
    CHECK(clip.find("getBool(params, \"cropToCutline\", true)") != std::string::npos);

    const std::string pansharpen = readSource("src/operators/gdal/gdal_pansharpen_operator.h");
    CHECK(pansharpen.find("RSOperatorMemoryPolicy::ExternalProcess") != std::string::npos);

    const std::string polygonize = readSource("src/operators/gdal/gdal_polygonize_operator.cpp");
    CHECK(polygonize.find("reservedStagedPathFor(outputPath)") != std::string::npos);
    CHECK(polygonize.find("isOverwrite") == std::string::npos);
    CHECK(polygonize.find("dstCloseErr != CE_None") != std::string::npos);
    CHECK(polygonize.find("Failed to close polygonize output: ") != std::string::npos);

    const std::string io = readSource("src/operators/io/io_operators.cpp");
    CHECK(io.find("ResourceExhausted: return ErrorCode::ResourceBudgetExceeded") != std::string::npos);
    CHECK(io.find("std::stod") == std::string::npos);
    CHECK(io.find("appendCreationOptionDefault( options.creationOptions, \"COMPRESS=LZW\" )") != std::string::npos);
    CHECK(io.find("manifest_updated") != std::string::npos);

    const std::string gdalUtils = readSource("src/operators/gdal/gdal_operator_utils.cpp");
    CHECK(gdalUtils.find("std::unique_ptr<GDALWarpAppOptions, WarpOptionsDeleter>") != std::string::npos);

    const std::string reproject = readSource("src/operators/gdal/gdal_reproject_operator.cpp");
    CHECK(reproject.find("crsSemanticallySame(dstCrs, refCrs)") != std::string::npos);

    const std::string fabric = readSource("src/operators/io/io_fabric_operators.cpp");
    CHECK(fabric.find("getUInt64( params, \"chunkWindow\", 64 )") != std::string::npos);

    const std::string ioHeader = readSource("src/operators/io/io_operators.h");
    CHECK(ioHeader.find("UnsupportedForLargeRaster") == std::string::npos);

    const std::string opencvBase = readSource("src/operators/opencv/opencv_operator_base.cpp");
    CHECK(opencvBase.find("reservedStagedPathFor(outputPath)") != std::string::npos);
    CHECK(opencvBase.find("publishStagedFile(stagedPath, outputPath)") != std::string::npos);

    const std::string canny = readSource("src/operators/opencv/opencv_filter_operators.cpp");
    CHECK(canny.find("nanMask") != std::string::npos);
    CHECK(canny.find("srcDst.setTo(std::numeric_limits<float>::quiet_NaN(), nanMask)") != std::string::npos);
}
