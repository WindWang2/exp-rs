/***************************************************************************
 * test_otb_operators.cpp  —  Tests for OTB CLI-based RSOperators
 ***************************************************************************/
#include <catch2/catch_test_macros.hpp>

#include "operators/framework/rs_operator.h"
#include "geospatial/util/atomic_fs.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/otb/otb_compute_images_statistics_operator.h"
#include "operators/otb/otb_segmentation_operator.h"
#include "operators/otb/otb_svm_classification_operator.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "processing/tools/tool_path_manager.h"

#include <gdal.h>
#include <cpl_string.h>
#include <ogr_api.h>
#include <ogr_srs_api.h>
#include <ogrsf_frmts.h>

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QTextStream>

#include <array>
#include <limits>
#include <chrono>
#include <thread>
#include <vector>

using namespace sicnu::operators;
using namespace sicnu::operators::otb;

namespace {

bool otbCliAvailable(const QString& appName) {
    return !ToolPathManager::instance().otbToolPath(appName).isEmpty();
}

/**
 * Some composite OTB apps (e.g. TrainImagesClassifier) segfault during Init when
 * ApplicationEngine is linked statically into each otbapp_*.so. Probe -help so
 * execution tests skip instead of failing hard.
 */
bool otbCliHelpWorks(const QString& appName) {
    const QString program = ToolPathManager::instance().otbToolPath(appName);
    if (program.isEmpty())
        return false;
    QProcess proc;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_NUMERIC"), QStringLiteral("C"));
    const QString bundle = ToolPathManager::instance().otbBundleDir();
    if (!bundle.isEmpty()) {
        const QString appPath = QDir(bundle).filePath(QStringLiteral("lib/otb/applications"));
        if (QFileInfo::exists(appPath))
            env.insert(QStringLiteral("OTB_APPLICATION_PATH"), appPath);
        const QString libPath = QDir(bundle).filePath(QStringLiteral("lib"));
        const QString ld = env.value(QStringLiteral("LD_LIBRARY_PATH"));
        env.insert(QStringLiteral("LD_LIBRARY_PATH"),
                   libPath + (ld.isEmpty() ? QString() : QStringLiteral(":") + ld));
    }
    proc.setProcessEnvironment(env);
    proc.start(program, {QStringLiteral("-help")});
    if (!proc.waitForFinished(15000)) {
        proc.kill();
        return false;
    }
    // Exit 1 is normal for OTB -help (prints usage); crash / signal → fail.
    return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() < 128;
}

QString createTestRaster(const QString& dir, const QString& name, int w, int h, int bands = 1) {
    ensureGdalInit();

    QString path = dir + QDir::separator() + name;

    GDALDriverH driver = GDALGetDriverByName("GTiff");
    REQUIRE(driver != nullptr);

    char** opts = nullptr;
    opts = CSLSetNameValue(opts, "COMPRESS", "LZW");
    GDALDatasetH ds = GDALCreate(driver, path.toUtf8().constData(), w, h, bands, GDT_Float32, opts);
    CSLDestroy(opts);
    REQUIRE(ds != nullptr);

    std::vector<float> data(w * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            data[y * w + x] = static_cast<float>((x + y) % 256);
        }
    }

    for (int b = 1; b <= bands; ++b) {
        GDALRasterBandH band = GDALGetRasterBand(ds, b);
        CPLErr err = GDALRasterIO(band, GF_Write, 0, 0, w, h, data.data(), w, h, GDT_Float32, 0, 0);
        REQUIRE(err == CE_None);
    }

    // North-up geotransform covering [0,w] x [0,h] so training polygons at
    // positive map coordinates (see createTestVector) fall inside the raster.
    std::array<double, 6> gt = {0.0, 1.0, 0.0, static_cast<double>(h), 0.0, -1.0};
    GDALSetGeoTransform(ds, gt.data());
    GDALSetProjection(ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]");

    GDALClose(ds);
    return path;
}

QString createTestVector(const QString& dir, const QString& name) {
    ensureGdalInit();

    QString path = dir + QDir::separator() + name;

    OGRSFDriverH driver = OGRGetDriverByName("ESRI Shapefile");
    REQUIRE(driver != nullptr);

    GDALDatasetH ds = OGR_Dr_CreateDataSource(driver, path.toUtf8().constData(), nullptr);
    REQUIRE(ds != nullptr);

    // Same WGS84 as createTestRaster so OTB sampling can reproject/match extents.
    OGRSpatialReferenceH srs = OSRNewSpatialReference(nullptr);
    OSRSetFromUserInput(srs, "EPSG:4326");
    OGRLayerH layer = GDALDatasetCreateLayer(ds, "training", srs, wkbPolygon, nullptr);
    OSRDestroySpatialReference(srs);
    REQUIRE(layer != nullptr);

    OGRFieldDefnH field = OGR_Fld_Create("Class", OFTInteger);
    REQUIRE(OGR_L_CreateField(layer, field, TRUE) == OGRERR_NONE);
    OGR_Fld_Destroy(field);

    auto createPolygon = [](double xmin, double ymin, double xmax, double ymax) {
        OGRGeometryH ring = OGR_G_CreateGeometry(wkbLinearRing);
        OGR_G_AddPoint(ring, xmin, ymin, 0);
        OGR_G_AddPoint(ring, xmax, ymin, 0);
        OGR_G_AddPoint(ring, xmax, ymax, 0);
        OGR_G_AddPoint(ring, xmin, ymax, 0);
        OGR_G_AddPoint(ring, xmin, ymin, 0);
        OGRGeometryH poly = OGR_G_CreateGeometry(wkbPolygon);
        OGR_G_AddGeometryDirectly(poly, ring);
        return poly;
    };

    struct Sample { double xmin, ymin, xmax, ymax; int label; };
    std::vector<Sample> samples = {
        {1.0, 1.0, 3.0, 3.0, 1},
        {5.0, 1.0, 7.0, 3.0, 2},
        {1.0, 5.0, 3.0, 7.0, 1},
        {5.0, 5.0, 7.0, 7.0, 2},
    };

    for (const auto& s : samples) {
        OGRFeatureH feat = OGR_F_Create(OGR_L_GetLayerDefn(layer));
        OGRGeometryH geom = createPolygon(s.xmin, s.ymin, s.xmax, s.ymax);
        OGR_F_SetGeometry(feat, geom);
        OGR_G_DestroyGeometry(geom);
        OGR_F_SetFieldInteger(feat, OGR_F_GetFieldIndex(feat, "Class"), s.label);
        REQUIRE(OGR_L_CreateFeature(layer, feat) == OGRERR_NONE);
        OGR_F_Destroy(feat);
    }

    GDALClose(ds);
    return path;
}

} // anonymous namespace

TEST_CASE("OtbSegmentationOperator schema and metadata", "[otb]") {
    auto op = std::make_unique<OtbSegmentationOperator>();
    REQUIRE(op->name() == "otb:meanshift_segmentation");

    Json::Value schema = op->schema();
    REQUIRE(schema["properties"].isMember("input"));
    REQUIRE(schema["properties"].isMember("output"));
    REQUIRE(schema["properties"].isMember("filter"));
    REQUIRE(schema["properties"]["filter"]["default"].asString() == "meanshift");
    REQUIRE(schema["properties"].isMember("outputMode"));
    REQUIRE(schema["properties"].isMember("spatialRadius"));

    Json::Value meta = op->metadata();
    REQUIRE(meta["group"].asString() == "otb-segmentation");
}

TEST_CASE("OtbSegmentationOperator rejects invalid filter", "[otb]") {
    auto op = std::make_unique<OtbSegmentationOperator>();
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["input"] = "/nonexistent/input.tif";
    params["output"] = "/tmp/out.shp";
    params["filter"] = "invalid_filter";

    try {
        op->run(params, ctx);
        FAIL("Expected RSOperatorError");
    } catch (const RSOperatorError& e) {
        REQUIRE(e.code() == ErrorCode::InvalidEnumValue);
    }
}

TEST_CASE("OtbSegmentationOperator execution", "[otb]") {
    if (!otbCliAvailable("Segmentation")) {
        SKIP("OTB Segmentation CLI not available");
    }

    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    QString input = createTestRaster(tempDir.path(), "seg_in.tif", 64, 64, 3);
    QString output = tempDir.path() + QDir::separator() + "seg_out.shp";

    auto op = std::make_unique<OtbSegmentationOperator>();
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();
    params["filter"] = "meanshift";
    params["outputMode"] = "vector";
    params["spatialRadius"] = 3;
    params["rangeRadius"] = 10.0;
    params["minRegionSize"] = 1;
    params["maxIterations"] = 50;

    Json::Value result = op->run(params, ctx);
    REQUIRE(result["output"].asString() == output.toStdString());
    REQUIRE(QFile::exists(output));
}

TEST_CASE("OtbSvmClassificationOperator schema and metadata", "[otb]") {
    auto op = std::make_unique<OtbSvmClassificationOperator>();
    REQUIRE(op->name() == "otb:svm_classification");

    Json::Value schema = op->schema();
    REQUIRE(schema["properties"].isMember("input"));
    REQUIRE(schema["properties"].isMember("vector"));
    REQUIRE(schema["properties"].isMember("labelField"));
    REQUIRE(schema["properties"].isMember("kernel"));
    REQUIRE(schema["properties"]["kernel"]["default"].asString() == "linear");

    Json::Value meta = op->metadata();
    REQUIRE(meta["group"].asString() == "otb-classification");
}

TEST_CASE("OtbSvmClassificationOperator rejects invalid kernel", "[otb]") {
    auto op = std::make_unique<OtbSvmClassificationOperator>();
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["input"] = "/nonexistent/input.tif";
    params["vector"] = "/nonexistent/vector.shp";
    params["output"] = "/tmp/model.txt";
    params["kernel"] = "unknown";

    try {
        op->run(params, ctx);
        FAIL("Expected RSOperatorError");
    } catch (const RSOperatorError& e) {
        REQUIRE(e.code() == ErrorCode::InvalidEnumValue);
    }
}

TEST_CASE("OtbSvmClassificationOperator execution", "[otb]") {
    if (!otbCliAvailable("TrainImagesClassifier")) {
        SKIP("OTB TrainImagesClassifier CLI not available");
    }
    if (!otbCliHelpWorks("TrainImagesClassifier")) {
        SKIP("TrainImagesClassifier crashes on load (static ApplicationEngine / composite apps)");
    }

    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    QString input = createTestRaster(tempDir.path(), "svm_in.tif", 16, 16, 3);
    QString vector = createTestVector(tempDir.path(), "svm_train.shp");
    QString output = tempDir.path() + QDir::separator() + "svm_model.txt";

    auto op = std::make_unique<OtbSvmClassificationOperator>();
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["input"] = input.toStdString();
    params["vector"] = vector.toStdString();
    params["output"] = output.toStdString();
    params["labelField"] = "Class";
    params["kernel"] = "linear";
    params["C"] = 1.0;

    Json::Value result = op->run(params, ctx);
    REQUIRE(result["output"].asString() == output.toStdString());
    REQUIRE(QFile::exists(output));
    CHECK(QFileInfo(output).size() > 0);
}

TEST_CASE("OtbComputeImagesStatisticsOperator schema and metadata", "[otb]") {
    auto op = std::make_unique<OtbComputeImagesStatisticsOperator>();
    REQUIRE(op->name() == "otb:compute_images_statistics");

    Json::Value schema = op->schema();
    REQUIRE(schema["properties"].isMember("input"));
    REQUIRE(schema["properties"].isMember("inputs"));
    REQUIRE(schema["properties"].isMember("output"));

    Json::Value meta = op->metadata();
    REQUIRE(meta["group"].asString() == "otb-classification");
}

TEST_CASE("OtbComputeImagesStatisticsOperator rejects missing inputs", "[otb]") {
    auto op = std::make_unique<OtbComputeImagesStatisticsOperator>();
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["output"] = "/tmp/stats.xml";

    try {
        op->run(params, ctx);
        FAIL("Expected RSOperatorError");
    } catch (const RSOperatorError& e) {
        REQUIRE(e.code() == ErrorCode::MissingRequiredParameter);
    }
}

TEST_CASE("OtbComputeImagesStatisticsOperator execution", "[otb]") {
    if (!otbCliAvailable("ComputeImagesStatistics")) {
        SKIP("OTB ComputeImagesStatistics CLI not available");
    }

    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    QString input = createTestRaster(tempDir.path(), "stats_in.tif", 16, 16, 3);
    QString output = tempDir.path() + QDir::separator() + "stats.xml";

    auto op = std::make_unique<OtbComputeImagesStatisticsOperator>();
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["input"] = input.toStdString();
    params["output"] = output.toStdString();

    Json::Value result = op->run(params, ctx);
    REQUIRE(result["output"].asString() == output.toStdString());
    REQUIRE(QFile::exists(output));
    CHECK(QFileInfo(output).size() > 0);
}

TEST_CASE("OTB operators are registered", "[otb]") {
    RSOperatorRegistry& reg = RSOperatorRegistry::instance();
    REQUIRE(reg.hasOperator("otb:meanshift_segmentation"));
    REQUIRE(reg.hasOperator("otb:svm_classification"));
    REQUIRE(reg.hasOperator("otb:compute_images_statistics"));

    auto op = reg.create("otb:meanshift_segmentation");
    REQUIRE(op != nullptr);
    REQUIRE(op->name() == "otb:meanshift_segmentation");
}

namespace {

class MockOtbTimeoutOperator final : public OtbOperatorBase {
public:
    std::string name() const override { return "otb:mock_timeout"; }
    std::string group() const override { return "otb-test"; }
    std::string description() const override { return "Mock OTB operator for timeout and process control testing"; }
    Json::Value schema() const override {
        Json::Value props(Json::objectValue);
        props["output"] = schema::makeOutputParam("output", "Output path");
        props["timeout_s"] = schema::makeNumberParam("timeout_s", "Timeout in seconds");
        props["max_runtime_s"] = schema::makeNumberParam("max_runtime_s", "Max runtime in seconds");
        return buildSchema("Mock Timeout", description(), props, Json::Value(), {"output"});
    }
protected:
    QString otbApplicationName() const override { return QStringLiteral("MockTimeout"); }
    QStringList buildOtbArgs(const Json::Value& params, RSOperatorContext&) const override {
        QStringList args;
        args << QStringLiteral("-out") << QString::fromStdString(params["output"].asString());
        return args;
    }
};

class MockOtbInputOutOperator final : public OtbOperatorBase {
public:
    std::string name() const override { return "otb:mock_input_out"; }
    std::string group() const override { return "otb-test"; }
    std::string description() const override { return "Mock OTB operator whose input value ends in .out"; }
    Json::Value schema() const override {
        Json::Value props(Json::objectValue);
        props["input"] = schema::makeStringParam("input", "Input path");
        props["output"] = schema::makeOutputParam("output", "Output path");
        return buildSchema("Mock Input Out", description(), props, Json::Value(), {"input", "output"});
    }
protected:
    QString otbApplicationName() const override { return QStringLiteral("MockInputOut"); }
    QStringList buildOtbArgs(const Json::Value& params, RSOperatorContext&) const override {
        QStringList args;
        args << QStringLiteral("-in") << QString::fromStdString(params["input"].asString());
        args << QStringLiteral("-io.out") << QString::fromStdString(params["output"].asString());
        return args;
    }
};

struct OtbPathPin {
    explicit OtbPathPin(const QString& path) {
        ToolPathManager::instance().setOtbPath(path);
    }
    ~OtbPathPin() {
        ToolPathManager::instance().setOtbPath(QString());
    }
};

} // namespace

TEST_CASE("OtbOperatorBase enforces configurable timeout and preserves partial output on timeout", "[otb][timeout]") {
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    const QString scriptPath = tempDir.path() + QDir::separator() + QStringLiteral("otbcli_MockTimeout");
    {
        QFile script(scriptPath);
        REQUIRE(script.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&script);
        out << "#!/bin/sh\n";
        out << "OUT=\"\"\n";
        out << "while [ $# -gt 0 ]; do\n";
        out << "  if [ \"$1\" = \"-out\" ]; then OUT=\"$2\"; shift 2; else shift; fi\n";
        out << "done\n";
        out << "if [ -n \"$OUT\" ]; then\n";
        out << "  echo 'partial content before timeout' > \"$OUT\"\n";
        out << "fi\n";
        out << "sleep 30\n";
        script.close();
    }
    QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                      QFileDevice::ReadUser | QFileDevice::WriteUser | QFileDevice::ExeUser);

    const OtbPathPin pathPin(tempDir.path());

    const QString outputPath = tempDir.path() + QDir::separator() + QStringLiteral("hung_output.tif");
    const QString partialPath = outputPath + QStringLiteral(".partial");

    MockOtbTimeoutOperator op;
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["output"] = outputPath.toStdString();
    params["timeout_s"] = 0.01; // Below the 1000 ms floor: proves the floor clamp is applied

    bool caughtTimeout = false;
    try {
        op.run(params, ctx);
    } catch (const RSOperatorError& e) {
        caughtTimeout = true;
        CHECK(e.code() == ErrorCode::ExternalProcessTimeout);
        CHECK(e.details().isMember("timeoutMs"));
        CHECK(e.details()["timeoutMs"].asInt64() == 1000);
        CHECK(e.details().isMember("applicationName"));
    }
    CHECK(caughtTimeout);
    CHECK_FALSE(QFile::exists(outputPath));
    CHECK(QFile::exists(partialPath));
}

TEST_CASE("OtbOperatorBase terminates process group and preserves partial output on cancellation", "[otb][cancel]") {
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    const QString scriptPath = tempDir.path() + QDir::separator() + QStringLiteral("otbcli_MockTimeout");
    {
        QFile script(scriptPath);
        REQUIRE(script.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&script);
        out << "#!/bin/sh\n";
        out << "OUT=\"\"\n";
        out << "while [ $# -gt 0 ]; do\n";
        out << "  if [ \"$1\" = \"-out\" ]; then OUT=\"$2\"; shift 2; else shift; fi\n";
        out << "done\n";
        out << "if [ -n \"$OUT\" ]; then\n";
        out << "  echo 'partial content before cancel' > \"$OUT\"\n";
        out << "fi\n";
        out << "sleep 30\n";
        script.close();
    }
    QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                      QFileDevice::ReadUser | QFileDevice::WriteUser | QFileDevice::ExeUser);

    const OtbPathPin pathPin(tempDir.path());

    const QString outputPath = tempDir.path() + QDir::separator() + QStringLiteral("cancelled_output.tif");
    const QString partialPath = outputPath + QStringLiteral(".partial");

    MockOtbTimeoutOperator op;
    RSOperatorContext ctx;
    std::atomic<bool> cancelled{ false };
    ctx.setCancelFlag(&cancelled);

    std::jthread cancelThread([&cancelled](std::stop_token) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        cancelled.store(true);
    });

    Json::Value params(Json::objectValue);
    params["output"] = outputPath.toStdString();
    params["timeout_s"] = 15.0;

    bool caughtCancel = false;
    try {
        op.run(params, ctx);
    } catch (const RSOperatorError& e) {
        caughtCancel = true;
        CHECK(e.code() == ErrorCode::Cancelled);
    }

    CHECK(caughtCancel);
    CHECK_FALSE(QFile::exists(outputPath));
    CHECK(QFile::exists(partialPath));
}

TEST_CASE("OtbOperatorBase output scan treats .out input values as data", "[otb][cleanup]") {
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    const QString scriptPath = tempDir.path() + QDir::separator() + QStringLiteral("otbcli_MockInputOut");
    {
        QFile script(scriptPath);
        REQUIRE(script.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&script);
        out << "#!/bin/sh\n";
        out << "OUT=\"\"\n";
        out << "while [ $# -gt 0 ]; do\n";
        out << "  if [ \"$1\" = \"-io.out\" ]; then OUT=\"$2\"; shift 2; else shift; fi\n";
        out << "done\n";
        out << "echo 'partial content before failure' > \"$OUT\"\n";
        out << "exit 7\n";
        script.close();
    }
    QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                                      QFileDevice::ReadUser | QFileDevice::WriteUser | QFileDevice::ExeUser);

    const QString inputPath = tempDir.path() + QDir::separator() + QStringLiteral("input.out");
    {
        QFile input(inputPath);
        REQUIRE(input.open(QIODevice::WriteOnly));
    }

    const OtbPathPin pathPin(tempDir.path());
    const QString outputPath = tempDir.path() + QDir::separator() + QStringLiteral("statistics.xml");
    const QString partialPath = outputPath + QStringLiteral(".partial");

    MockOtbInputOutOperator op;
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["input"] = inputPath.toStdString();
    params["output"] = outputPath.toStdString();

    bool caughtFailure = false;
    try {
        op.run(params, ctx);
    } catch (const RSOperatorError& e) {
        caughtFailure = true;
        CHECK(e.code() == ErrorCode::OtbError);
    }

    CHECK(caughtFailure);
    CHECK_FALSE(QFile::exists(outputPath));
    CHECK(QFile::exists(partialPath));
}

namespace {

class MockOtbFailOperator final : public OtbOperatorBase {
public:
    std::string name() const override { return "otb:mock_fail"; }
    std::string group() const override { return "otb-test"; }
    std::string description() const override { return "Mock OTB operator whose application exits non-zero without writing"; }
    Json::Value schema() const override {
        Json::Value props(Json::objectValue);
        props["output"] = schema::makeOutputParam("output", "Output path");
        return buildSchema("Mock Fail", description(), props, Json::Value(), {"output"});
    }
protected:
    QString otbApplicationName() const override { return QStringLiteral("MockFail"); }
    QStringList buildOtbArgs(const Json::Value& params, RSOperatorContext&) const override {
        QStringList args;
        args << QStringLiteral("-out") << QString::fromStdString(params["output"].asString());
        return args;
    }
};

} // namespace

TEST_CASE("OTB failure cleanup never destroys a pre-existing output (_ocr_p1_2768)",
          "[otb][cleanup][ocr_p1_2768]")
{
    // #2768: uncommitted failure cleanup used to rename/whatever the TARGET
    // path itself, so a failed run that never wrote output destroyed the
    // previous product there. Cleanup must only ever touch THIS run's staged
    // file; the target is replaced by an atomic publish on success only.
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    SECTION("child exits non-zero without writing: previous output untouched")
    {
        const QString scriptPath = tempDir.path() + QDir::separator() + QStringLiteral("otbcli_MockFail");
        {
            QFile script(scriptPath);
            REQUIRE(script.open(QIODevice::WriteOnly | QIODevice::Text));
            QTextStream out(&script);
            out << "#!/bin/sh\nexit 3\n";
            script.close();
        }
        QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                              QFileDevice::ExeOwner | QFileDevice::ReadUser |
                                              QFileDevice::WriteUser | QFileDevice::ExeUser);
        const OtbPathPin pathPin(tempDir.path());

        const QString outputPath = tempDir.path() + QDir::separator() + QStringLiteral("good_output.tif");
        const QByteArray oldBytes = QByteArrayLiteral("PREVIOUS-PRODUCT-BYTES");
        {
            QFile oldFile(outputPath);
            REQUIRE(oldFile.open(QIODevice::WriteOnly));
            REQUIRE(oldFile.write(oldBytes) == oldBytes.size());
        }

        MockOtbFailOperator op;
        RSOperatorContext ctx;
        Json::Value params(Json::objectValue);
        params["output"] = outputPath.toStdString();
        bool caught = false;
        try {
            op.run(params, ctx);
        } catch (const RSOperatorError& e) {
            caught = true;
            CHECK(e.code() == ErrorCode::OtbError);
        }
        REQUIRE(caught);

        // The previous product is byte-identical; no partial rename happened.
        QFile after(outputPath);
        REQUIRE(after.open(QIODevice::ReadOnly));
        REQUIRE(after.readAll() == oldBytes);
        REQUIRE_FALSE(QFile::exists(outputPath + QStringLiteral(".partial")));
    }

    SECTION("timeout after the child wrote staged output: previous output untouched, partial kept")
    {
        const QString scriptPath = tempDir.path() + QDir::separator() + QStringLiteral("otbcli_MockTimeout");
        {
            QFile script(scriptPath);
            REQUIRE(script.open(QIODevice::WriteOnly | QIODevice::Text));
            QTextStream out(&script);
            out << "#!/bin/sh\n";
            out << "OUT=\"\"\n";
            out << "while [ $# -gt 0 ]; do\n";
            out << "  if [ \"$1\" = \"-out\" ]; then OUT=\"$2\"; shift 2; else shift; fi\n";
            out << "done\n";
            out << "if [ -n \"$OUT\" ]; then\n";
            out << "  echo 'partial content before timeout' > \"$OUT\"\n";
            out << "fi\n";
            out << "sleep 30\n";
            script.close();
        }
        QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                              QFileDevice::ExeOwner | QFileDevice::ReadUser |
                                              QFileDevice::WriteUser | QFileDevice::ExeUser);
        const OtbPathPin pathPin(tempDir.path());

        const QString outputPath = tempDir.path() + QDir::separator() + QStringLiteral("good_output2.tif");
        const QString partialPath = outputPath + QStringLiteral(".partial");
        const QByteArray oldBytes = QByteArrayLiteral("PREVIOUS-PRODUCT-BYTES-2");
        {
            QFile oldFile(outputPath);
            REQUIRE(oldFile.open(QIODevice::WriteOnly));
            REQUIRE(oldFile.write(oldBytes) == oldBytes.size());
        }

        MockOtbTimeoutOperator op;
        RSOperatorContext ctx;
        Json::Value params(Json::objectValue);
        params["output"] = outputPath.toStdString();
        params["timeout_s"] = 0.01;
        bool caught = false;
        try {
            op.run(params, ctx);
        } catch (const RSOperatorError& e) {
            caught = true;
            CHECK(e.code() == ErrorCode::ExternalProcessTimeout);
        }
        REQUIRE(caught);

        // Previous product intact; the child's partial output is preserved
        // under the conventional .partial forensics name.
        QFile after(outputPath);
        REQUIRE(after.open(QIODevice::ReadOnly));
        REQUIRE(after.readAll() == oldBytes);
        REQUIRE(QFile::exists(partialPath));
        QFile partial(partialPath);
        REQUIRE(partial.open(QIODevice::ReadOnly));
        REQUIRE(partial.readAll().contains("partial content before timeout"));
    }
}

TEST_CASE( "OTB segmentation enforces schema bounds before invoking a CLI", "[otb][schema-bounds]" )
{
    class Probe : public OtbSegmentationOperator {
    public:
        using OtbSegmentationOperator::buildOtbArgs;
    } op;
    QTemporaryDir temporary;
    REQUIRE( temporary.isValid() );
    QFile input( temporary.filePath( QStringLiteral( "input.tif" ) ) );
    REQUIRE( input.open( QIODevice::WriteOnly ) );
    input.close(); // Argument validation checks existence; no raster is read.
    Json::Value base( Json::objectValue );
    base["input"] = input.fileName().toStdString();
    base["output"] = temporary.filePath( QStringLiteral( "out.shp" ) ).toStdString();
    RSOperatorContext context;
    const auto props = op.schema()["properties"];
    const auto refuses = [&]( const Json::Value &params ) {
        bool rejected = false;
        try { op.buildOtbArgs( params, context ); }
        catch ( const RSOperatorError &error ) {
            rejected = true;
            CHECK( error.code() == ErrorCode::InvalidParameter );
        }
        CHECK( rejected );
    };
    const std::vector<std::pair<std::string, std::string>> active = {
        { "meanshift", "spatialRadius" }, { "meanshift", "rangeRadius" },
        { "meanshift", "minRegionSize" }, { "meanshift", "maxIterations" },
        { "meanshift", "threshold" }, { "watershed", "threshold" },
        { "mprofiles", "profileSize" }, { "mprofiles", "startRadius" },
        { "mprofiles", "radiusStep" }, { "mprofiles", "sigma" }
    };
    for ( const auto &[filter, key] : active ) {
        CAPTURE( filter, key );
        const double minimum = props[key]["minimum"].asDouble();
        const double maximum = props[key]["maximum"].asDouble();
        Json::Value params = base;
        params["filter"] = filter;
        for ( double endpoint : { minimum, maximum } ) {
            params[key] = endpoint;
            CHECK_FALSE( op.buildOtbArgs( params, context ).isEmpty() );
        }
        for ( double outside : { minimum - 1, maximum + 1 } ) {
            params[key] = outside;
            refuses( params );
        }
        if ( props[key]["type"].asString() == "number" ) {
            for ( double nonfinite : { std::numeric_limits<double>::quiet_NaN(),
                std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity() } ) {
                params[key] = nonfinite;
                refuses( params );
            }
        }
    }
    base["spatialRadius"] = 0;
    try { op.run( base, context ); FAIL( "Out-of-range parameters must be rejected" ); }
    catch ( const RSOperatorError &error ) { CHECK( error.code() == ErrorCode::InvalidParameter ); }
}

namespace {
class MockOtbExtNameOperator final : public OtbOperatorBase {
public:
    std::string name() const override { return "otb:mock_ext"; }
    std::string group() const override { return "otb-test"; }
    std::string description() const override { return "Mock OTB extended-filename probe"; }
    Json::Value schema() const override {
        Json::Value props(Json::objectValue);
        props["output"] = schema::makeOutputParam("output", "Output path");
        return buildSchema("Mock Ext", description(), props, Json::Value(), {"output"});
    }
protected:
    QString otbApplicationName() const override { return QStringLiteral("MockExt"); }
    QStringList buildOtbArgs(const Json::Value& params, RSOperatorContext&) const override {
        return QStringList{ QStringLiteral("-out"), QString::fromStdString(params["output"].asString()) };
    }
};
} // namespace

TEST_CASE("staged group publish covers uppercase SHP sidecars and world files (_ocr_p1_2768)",
          "[otb][cleanup][ocr_p1_2768]")
{
    // R2-05: sidecarsFor() matched kMainExtensions case-sensitively and put
    // .tfw into appended names ("x.tif.tfw" instead of "x.tfw"), so a .SHP
    // vector output or a GeoTIFF world file lost its sidecars on publish.
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    auto writeFile = [](const QString& path, const QByteArray& bytes) {
        QFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
    };

    SECTION("uppercase .SHP group publishes .shx and .dbf beside .SHP")
    {
        const QString stagedShp = tmp.filePath("vec.123.0.999.tmp.SHP");
        const QString targetShp = tmp.filePath("seg.SHP");
        const QString stagedStem = stagedShp.left(stagedShp.size() - 4);
        const QString targetStem = targetShp.left(targetShp.size() - 4);
        REQUIRE(writeFile(stagedShp, "shp"));
        REQUIRE(writeFile(stagedStem + ".shx", "shx"));
        REQUIRE(writeFile(stagedStem + ".dbf", "dbf"));
        sicnu::geo::atomic_fs::publishStagedGroup(stagedShp.toStdString(), targetShp.toStdString());
        CHECK(QFile::exists(targetShp));
        CHECK(QFile::exists(targetStem + ".shx"));
        CHECK(QFile::exists(targetStem + ".dbf"));
        CHECK_FALSE(QFile::exists(stagedStem + ".shx"));
    }

    SECTION(".tif world file (.tfw on stem) and PAM (.aux.xml appended) both publish")
    {
        const QString stagedTif = tmp.filePath("w.123.0.456.tmp.tif");
        const QString targetTif = tmp.filePath("world_out.tif");
        const QString stagedStem = stagedTif.left(stagedTif.size() - 4);
        const QString targetStem = targetTif.left(targetTif.size() - 4);
        REQUIRE(writeFile(stagedTif, "tif"));
        REQUIRE(writeFile(stagedStem + ".tfw", "1 0 0 1 0 0\n"));
        REQUIRE(writeFile(stagedTif + ".aux.xml", "<PAMDataset/>"));
        sicnu::geo::atomic_fs::publishStagedGroup(stagedTif.toStdString(), targetTif.toStdString());
        CHECK(QFile::exists(targetTif));
        CHECK(QFile::exists(targetStem + ".tfw"));
        CHECK(QFile::exists(targetTif + ".aux.xml"));
        CHECK_FALSE(QFile::exists(targetTif + ".tfw"));
    }
}

TEST_CASE("OTB extended-filename query survives staged publication (_ocr_p1_2768)",
          "[otb][cleanup][ocr_p1_2768]")
{
    // target "out.tif?&pixeltype=uint8" is a GDAL extended filename: the
    // staged file on disk must be a pure filesystem name, the child receives
    // the query suffix, and publish renames onto the real file path.
    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());
    const QString scriptPath = tempDir.path() + QDir::separator() + QStringLiteral("otbcli_MockExt");
    {
        QFile script(scriptPath);
        REQUIRE(script.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&script);
        out << "#!/bin/sh\n"
               "OUT=\"\"\n"
               "while [ $# -gt 0 ]; do\n"
               "  if [ \"$1\" = \"-out\" ]; then OUT=\"$2\"; shift 2; else shift; fi\n"
               "done\n"
               "CLEAN=$(printf '%s' \"$OUT\" | cut -d '?' -f 1)\n"
               "printf 'geotiff-bytes\\n' > \"$CLEAN\"\n"
               "exit 0\n";
        script.close();
    }
    QFile::setPermissions(scriptPath, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                                        QFileDevice::ExeOwner);
    const OtbPathPin pathPin(tempDir.path());

    const QString realTarget = tempDir.path() + QDir::separator() + QStringLiteral("out_ext.tif");
    MockOtbExtNameOperator op;
    RSOperatorContext ctx;
    Json::Value params(Json::objectValue);
    params["output"] = (realTarget + QStringLiteral("?&pixeltype=uint8")).toStdString();

    Json::Value result;
    try {
        result = op.run(params, ctx);
    } catch (const RSOperatorError& e) {
        FAIL_CHECK("unexpected publish failure: " << e.what());
    }
    CHECK(result["output"].asString() == (realTarget + QStringLiteral("?&pixeltype=uint8")).toStdString());
    CHECK(QFile::exists(realTarget));
    const QFileInfoList entries = QDir(tempDir.path()).entryInfoList(QDir::Files);
    for (const QFileInfo& fi : entries)
        CHECK_FALSE(fi.fileName().contains(QLatin1Char('?')));
}
