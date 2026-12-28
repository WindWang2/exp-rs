// Operation Logger tests — verify recording, export, and RSOperator integration
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>

#include <json/json.h>

#include <gdal.h>

#include <algorithm>
#include <array>
#include <vector>

#include "operators/framework/rs_operation_logger.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"

using namespace sicnu::operators;

namespace
{

void writeFourBandRaster( const QString &path )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 4, 4, 4,
                                  GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    std::array<double, 6> gt = { 0.0, 1.0, 0.0, 4.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt.data() );
    const std::vector<float> red( 16, 50.0f );
    const std::vector<float> nir( 16, 100.0f );
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 3 ), GF_Write, 0, 0, 4, 4,
                           const_cast<float *>( red.data() ), 4, 4, GDT_Float32, 0, 0 ) == CE_None );
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 4 ), GF_Write, 0, 0, 4, 4,
                           const_cast<float *>( nir.data() ), 4, 4, GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( ds );
}

} // namespace

TEST_CASE("RSOperationLogger records runs", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.clear();

    REQUIRE(logger.recordCount() == 0);

    Json::Value params(Json::objectValue);
    params["input"] = "test.tif";
    params["index"] = "NDVI";

    const size_t handle = logger.beginRun("rs:spectral_index", params);
    CHECK(logger.recordCount() == 1);

    Json::Value result(Json::objectValue);
    result["output"] = "out.tif";
    logger.finishRun(handle, result, 123.4);

    const auto records = logger.records();
    REQUIRE(records.size() == 1);
    CHECK(records[0].operatorName == "rs:spectral_index");
    CHECK(records[0].success == true);
    CHECK(records[0].durationMs == Catch::Approx(123.4));
    CHECK(records[0].parameters["input"].asString() == "test.tif");
}

TEST_CASE("RSOperationLogger records failures", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.clear();

    Json::Value params(Json::objectValue);
    params["input"] = "missing.tif";

    const size_t handle = logger.beginRun("rs:band_math", params);
    logger.failRun(handle, static_cast<int>(ErrorCode::FileNotFound), "File not found", 5.0);

    const auto records = logger.records();
    REQUIRE(records.size() == 1);
    CHECK(records[0].success == false);
    CHECK(records[0].errorCode == static_cast<int>(ErrorCode::FileNotFound));
    CHECK(records[0].errorMessage == "File not found");
    CHECK(records[0].durationMs == Catch::Approx(5.0));
}

TEST_CASE("RSOperationLogger JSON export", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.clear();

    Json::Value params(Json::objectValue);
    params["input"] = "in.tif";
    const size_t handle = logger.beginRun("test:op", params);
    logger.finishRun(handle, Json::Value(Json::objectValue), 10.0);

    const Json::Value json = logger.toJson();
    REQUIRE(json.isArray());
    REQUIRE(json.size() == 1);
    CHECK(json[0]["operator"].asString() == "test:op");
    CHECK(json[0]["success"].asBool() == true);
}

TEST_CASE("RSOperationLogger CSV export", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.clear();

    Json::Value params(Json::objectValue);
    params["input"] = "in.tif";
    const size_t handle = logger.beginRun("test:op", params);
    logger.failRun(handle, 1000, "Invalid parameter", 2.5);

    const std::string csv = logger.toCsv();
    CHECK(csv.find("test:op") != std::string::npos);
    CHECK(csv.find("Invalid parameter") != std::string::npos);
    CHECK(csv.find("1000") != std::string::npos);
}

TEST_CASE("RSOperationLogger CSV export quotes bare carriage returns", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.clear();

    Json::Value params(Json::objectValue);
    params["input"] = "in.tif";
    const size_t handle = logger.beginRun("test:op", params);
    // EN-09-F09: external error text carrying a lone CR must not split the
    // CSV record — the field has to be quoted like comma/quote/LF fields.
    logger.failRun(handle, 1001, "boom\rdetail", 2.5);

    const std::string csv = logger.toCsv();
    // The whole message stays inside one quoted field on one record line.
    CHECK(csv.find("\"boom\rdetail\"") != std::string::npos);
    const size_t records =
        static_cast<size_t>(std::count(csv.begin(), csv.end(), '\n'));
    CHECK(records == 2); // header + the single run record
}

TEST_CASE("RSOperationLogger file export", "[operators][logger]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());

    auto& logger = RSOperationLogger::instance();
    logger.clear();

    Json::Value params(Json::objectValue);
    params["input"] = "in.tif";
    const size_t handle = logger.beginRun("test:op", params);
    logger.finishRun(handle, Json::Value(Json::objectValue), 1.0);

    const QString jsonPath = tmp.path() + "/report.json";
    std::string error;
    REQUIRE(logger.exportToFile(jsonPath.toStdString(), &error));
    CHECK(QFile::exists(jsonPath));

    const QString csvPath = tmp.path() + "/report.csv";
    REQUIRE(logger.exportToFile(csvPath.toStdString(), &error));
    CHECK(QFile::exists(csvPath));
}

TEST_CASE("RSOperator::execute logs automatically", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.clear();

    auto op = RSOperatorRegistry::instance().create("rs:spectral_index");
    REQUIRE(op != nullptr);

    RSOperatorContext ctx;

    SECTION("Success is logged") {
        QTemporaryDir tmp;
        REQUIRE(tmp.isValid());
        const QString input = tmp.filePath(QStringLiteral("input.tif"));
        const QString output = tmp.filePath(QStringLiteral("ndvi.tif"));
        writeFourBandRaster(input);

        Json::Value params(Json::objectValue);
        params["input"] = input.toStdString();
        params["output"] = output.toStdString();
        params["index"] = "NDVI";
        params["red"] = 3;
        params["nir"] = 4;

        const Json::Value result = op->execute(params, ctx);
        CHECK(result["output"].asString() == output.toStdString());
        REQUIRE(logger.recordCount() == 1);
        CHECK(logger.records()[0].success == true);
    }

    SECTION("Failure is logged") {
        Json::Value params(Json::objectValue);
        params["input"] = "nonexistent.tif";
        params["output"] = "out.tif";
        params["index"] = "NDVI";

        REQUIRE_THROWS_AS(op->execute(params, ctx), RSOperatorError);
        REQUIRE(logger.recordCount() == 1);
        CHECK(logger.records()[0].success == false);
    }
}

TEST_CASE("RSOperationLogger clear works", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.beginRun("test:op", Json::Value(Json::objectValue));
    REQUIRE(logger.recordCount() > 0);
    logger.clear();
    CHECK(logger.recordCount() == 0);
}

TEST_CASE("RSOperationLogger bounded capacity and eviction", "[operators][logger]") {
    auto& logger = RSOperationLogger::instance();
    logger.clear();
    logger.setMaxRecords(3);
    REQUIRE(logger.maxRecords() == 3);

    const size_t h0 = logger.beginRun("op0", Json::Value(Json::objectValue));
    logger.beginRun("op1", Json::Value(Json::objectValue));
    logger.beginRun("op2", Json::Value(Json::objectValue));
    REQUIRE(logger.recordCount() == 3);

    // Evicts op0
    const size_t h3 = logger.beginRun("op3", Json::Value(Json::objectValue));
    REQUIRE(logger.recordCount() == 3);

    // Finishing evicted handle is safely ignored
    logger.finishRun(h0, Json::Value(Json::objectValue), 10.0);

    // Finishing active handles succeeds
    Json::Value res(Json::objectValue);
    res["status"] = "ok";
    logger.finishRun(h3, res, 25.0);

    const auto recs = logger.records();
    REQUIRE(recs.size() == 3);
    CHECK(recs[0].operatorName == "op1");
    CHECK(recs[1].operatorName == "op2");
    CHECK(recs[2].operatorName == "op3");
    CHECK(recs[2].success == true);
    CHECK(recs[2].durationMs == Catch::Approx(25.0));

    // Reset back to default
    logger.setMaxRecords(5000);
}
