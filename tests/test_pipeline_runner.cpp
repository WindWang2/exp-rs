// Pipeline Runner tests — verify JSON validation and execution
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <QFile>

#include <qgsapplication.h>
#include "support/qt_lifecycle.h"

#include <json/json.h>

#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include <chrono>

#include "app/app_paths.h"
#include "cli/rs_pipeline_runner.h"
#include "data/data_manager.h"
#include "jobs/job_engine.h"
#include "operators/framework/rs_operator_context.h"
#include "processing/framework/task_center.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "workflow/workflow_definition.h"

using namespace sicnu::cli;

namespace {
class PipelineApplication final : public Catch::EventListenerBase
{
public:
    using EventListenerBase::EventListenerBase;

    void testRunStarting(const Catch::TestRunInfo &) override
    {
        sicnu::test::qtlifecycle::heapQCoreApplication(argc, argv);
        QgsApplication::profiler(); // Workers use the main-thread profiler for logging.
    }

    void testRunEnded(const Catch::TestRunStats &) override
    {
        // A terminal result can be read while the worker is still delivering
        // its last notification. Drain the executor before Qt teardown, as in main_cli.
        sicnu::TaskCenter::instance().shutdown();
        sicnu::test::qtlifecycle::orderlyTeardown();
    }

private:
    int argc = 1;
    char name[21] = "test_pipeline_runner";
    char *argv[2] = {name, nullptr};
};
} // namespace

CATCH_REGISTER_LISTENER(PipelineApplication)

namespace {

Json::Value makeNdviPipeline(const QString& input, const QString& output) {
    Json::Value root(Json::objectValue);
    root["name"] = "NDVI test pipeline";
    root["version"] = "1.0";

    Json::Value step(Json::objectValue);
    step["operator"] = "rs:spectral_index";
    step["params"]["input"] = input.toStdString();
    step["params"]["output"] = output.toStdString();
    step["params"]["index"] = "NDVI";
    step["params"]["nir"] = 4;
    step["params"]["red"] = 3;

    root["steps"].append(step);
    return root;
}

std::string writeTestRaster(const QString &path, int width, int height,
                            const std::vector<std::vector<float>> &bands) {
    ensureGdalInit();
    std::array<double, 6> geoTransform = {0, 1, 0, 0, 0, -1};
    QString error;
    if (!writeGdalOutput(path, width, height, bands, geoTransform, "EPSG:4326", &error)) {
        return error.toStdString();
    }
    return {};
}

} // namespace

TEST_CASE("Pipeline JSON validation", "[cli][pipeline]") {
    SECTION("Valid pipeline passes") {
        Json::Value root(Json::objectValue);
        root["steps"].append(Json::Value(Json::objectValue));
        root["steps"][0]["operator"] = "test:op";
        std::string error;
        CHECK(RsPipelineRunner::validatePipelineJson(root, &error) == true);
    }

    SECTION("Missing steps fails") {
        Json::Value root(Json::objectValue);
        std::string error;
        CHECK(RsPipelineRunner::validatePipelineJson(root, &error) == false);
        CHECK(error.find("steps") != std::string::npos);
    }

    SECTION("Missing operator fails") {
        Json::Value root(Json::objectValue);
        root["steps"].append(Json::Value(Json::objectValue));
        std::string error;
        CHECK(RsPipelineRunner::validatePipelineJson(root, &error) == false);
    }

    SECTION("Duplicate explicit step ids are rejected") {
        // A silent duplicate would collide in TaskCenter's stepToTaskId
        // QHash and orphan one step's wiring (#634).
        Json::Value root(Json::objectValue);
        Json::Value s1(Json::objectValue);
        s1["operator"] = "test:op";
        s1["id"] = "dup";
        Json::Value s2(Json::objectValue);
        s2["operator"] = "test:op";
        s2["id"] = "dup";
        root["steps"].append(s1);
        root["steps"].append(s2);
        std::string error;
        CHECK(RsPipelineRunner::validatePipelineJson(root, &error) == false);
        CHECK(error.find("dup") != std::string::npos);
    }
}

TEST_CASE("Pipeline runner executes NDVI step", "[cli][pipeline]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());

    const QString inputPath = tmp.path() + "/input.tif";
    const QString outputPath = tmp.path() + "/ndvi.tif";

    constexpr int W = 4;
    constexpr int H = 4;
    std::vector<std::vector<float>> bands(4);
    for (auto &b : bands) b.assign(W * H, 0.0f);
    for (size_t i = 0; i < W * H; ++i) {
        bands[3][i] = 100.0f; // NIR
        bands[2][i] = 50.0f;  // Red
    }

    REQUIRE(writeTestRaster(inputPath, W, H, bands).empty());

    RsPipelineRunner runner;
    const auto result = runner.runFromJson(makeNdviPipeline(inputPath, outputPath));

    REQUIRE(result.success == true);
    REQUIRE(result.steps.size() == 1);
    CHECK(result.steps[0].success == true);
    CHECK(QFile::exists(outputPath));
}

TEST_CASE("Pipeline runner reports progress and logs", "[cli][pipeline]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());

    const QString inputPath = tmp.path() + "/input.tif";
    const QString outputPath = tmp.path() + "/ndvi.tif";

    constexpr int W = 4;
    constexpr int H = 4;
    std::vector<std::vector<float>> bands(4);
    for (auto &b : bands) b.assign(W * H, 0.0f);
    for (size_t i = 0; i < W * H; ++i) {
        bands[3][i] = 100.0f;
        bands[2][i] = 50.0f;
    }

    REQUIRE(writeTestRaster(inputPath, W, H, bands).empty());

    int progressCount = 0;
    int logCount = 0;

    RsPipelineRunner runner(
        [&progressCount](int, int, double, const std::string&) { progressCount++; },
        [&logCount](const std::string&, const std::string&) { logCount++; }
    );

    const auto result = runner.runFromJson(makeNdviPipeline(inputPath, outputPath));

    REQUIRE(result.success == true);
    CHECK(progressCount > 0);
    CHECK(logCount > 0);
}

TEST_CASE("Pipeline runner fails on unknown operator", "[cli][pipeline]") {
    Json::Value root(Json::objectValue);
    root["steps"][0]["operator"] = "unknown:operator";
    root["steps"][0]["params"] = Json::Value(Json::objectValue);

    RsPipelineRunner runner;
    const auto result = runner.runFromJson(root);

    CHECK(result.success == false);
    CHECK((result.errorMessage.find("not registered") != std::string::npos
           || result.errorMessage.find("Unknown") != std::string::npos
           || result.errorMessage.find("failed") != std::string::npos));
    REQUIRE(result.steps.size() == 1);
    CHECK(result.steps[0].success == false);
}

TEST_CASE("Pipeline runner two-step DAG resolves $stepId.output via TaskCenter", "[cli][pipeline][task_center]") {
    auto& engine = sicnu::jobs::JobEngine::instance();
    engine.shutdownForTests();
    engine.clearExecutors();

    std::string observedStep2Input;
    engine.registerExecutor("cli:step1", [](const sicnu::jobs::JobRequest& req, sicnu::operators::RSOperatorContext& ctx) {
        ctx.logInfo("cli step1");
        Json::Value result(Json::objectValue);
        if (req.params.isMember("output") && req.params["output"].isString())
            result["output"] = req.params["output"].asString();
        else
            result["output"] = "/tmp/cli_step1.tif";
        return result;
    });
    engine.registerExecutor("cli:step2", [&](const sicnu::jobs::JobRequest& req, sicnu::operators::RSOperatorContext& ctx) {
        ctx.logInfo("cli step2");
        if (req.params.isMember("input") && req.params["input"].isString())
            observedStep2Input = req.params["input"].asString();
        Json::Value result(Json::objectValue);
        result["output"] = "/tmp/cli_step2.tif";
        return result;
    });

    Json::Value root(Json::objectValue);
    root["name"] = "two-step TaskCenter CLI";
    Json::Value s1(Json::objectValue);
    s1["id"] = "s1";
    s1["operator"] = "cli:step1";
    s1["params"]["output"] = "/tmp/cli_step1.tif";
    Json::Value s2(Json::objectValue);
    s2["id"] = "s2";
    s2["operator"] = "cli:step2";
    s2["params"]["input"] = "$s1.output";
    s2["params"]["output"] = "/tmp/cli_step2.tif";
    root["steps"].append(s1);
    root["steps"].append(s2);

    RsPipelineRunner runner;
    const auto result = runner.runFromJson(root);

    REQUIRE(result.success == true);
    REQUIRE(result.steps.size() == 2);
    CHECK(result.steps[0].success == true);
    CHECK(result.steps[1].success == true);
    CHECK(observedStep2Input == "/tmp/cli_step1.tif");

    engine.clearExecutors();
}

TEST_CASE("Pipeline runner fails on missing input", "[cli][pipeline]") {
    Json::Value root(Json::objectValue);
    root["steps"][0]["operator"] = "rs:spectral_index";
    root["steps"][0]["params"]["input"] = "nonexistent.tif";
    root["steps"][0]["params"]["output"] = "out.tif";
    root["steps"][0]["params"]["index"] = "NDVI";

    RsPipelineRunner runner;
    const auto result = runner.runFromJson(root);

    CHECK(result.success == false);
    CHECK(result.errorMessage.find("failed") != std::string::npos);
}

TEST_CASE("Pipeline runner from file", "[cli][pipeline]") {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());

    const QString pipelinePath = tmp.path() + "/pipeline.json";
    const QString inputPath = tmp.path() + "/input.tif";
    const QString outputPath = tmp.path() + "/ndvi.tif";

    constexpr int W = 4;
    constexpr int H = 4;
    std::vector<std::vector<float>> bands(4);
    for (auto &b : bands) b.assign(W * H, 0.0f);
    for (size_t i = 0; i < W * H; ++i) {
        bands[3][i] = 100.0f;
        bands[2][i] = 50.0f;
    }

    REQUIRE(writeTestRaster(inputPath, W, H, bands).empty());

    // Write pipeline file
    Json::Value pipeline = makeNdviPipeline(inputPath, outputPath);
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "  ";
    const std::string jsonText = Json::writeString(builder, pipeline);

    QFile file(pipelinePath);
    REQUIRE(file.open(QIODevice::WriteOnly | QIODevice::Text));
    file.write(jsonText.c_str());
    file.close();

    RsPipelineRunner runner;
    const auto result = runner.runFromFile(pipelinePath.toStdString());

    REQUIRE(result.success == true);
    CHECK(QFile::exists(outputPath));
}

TEST_CASE( "RsPipelineRunner addPythonPluginDirectory validates plugin directories", "[cli][pipeline_runner][python]" )
{
    RsPipelineRunner runner;
    std::string error;
    CHECK( runner.addPythonPluginDirectory( "/nonexistent/plugin/dir", &error ) == false );
    CHECK( !error.empty() );

    error.clear();
    const QString fixtureDir = QDir( QStringLiteral( TEST_DATA_DIR ) ).filePath(
        QStringLiteral( "plugins/echo_plugin" ) );
    CHECK( runner.addPythonPluginDirectory( fixtureDir.toStdString(), &error ) == true );
}

TEST_CASE( "Mixed Python/C++ pipeline end-to-end", "[cli][pipeline_runner][python]" )
{
#if defined( SICNU_EMBED_PYTHON ) && SICNU_EMBED_PYTHON
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );

    const QString inputPath = tmp.path() + "/input.tif";
    const QString outputPath = tmp.path() + "/ndvi.tif";

    constexpr int W = 4;
    constexpr int H = 4;
    std::vector<std::vector<float>> bands(4);
    for (auto &b : bands) b.assign(W * H, 0.0f);
    for (size_t i = 0; i < W * H; ++i) {
        bands[3][i] = 100.0f; // NIR
        bands[2][i] = 50.0f;  // Red
    }
    REQUIRE( writeTestRaster(inputPath, W, H, bands).empty() );

    sicnu::data::DataManager dataManager;

    int progressCount = 0;
    std::vector<std::string> logMessages;
    RsPipelineRunner runner(
        [&progressCount](int, int, double, const std::string&) { progressCount++; },
        [&logMessages](const std::string&, const std::string& message) { logMessages.push_back(message); }
    );
    runner.setAssetRegistry( &dataManager );

    const QString pluginDir = QDir( QStringLiteral( TEST_DATA_DIR ) ).filePath(
        QStringLiteral( "plugins/echo_plugin" ) );
    std::string pluginError;
    REQUIRE( runner.addPythonPluginDirectory( pluginDir.toStdString(), &pluginError ) );

    // The two operators cannot chain data directly — py:echo_plugin echoes its
    // params and produces no raster output — so they run as independent steps
    // in one pipeline.
    Json::Value root(Json::objectValue);
    root["name"] = "mixed python/cpp pipeline";
    Json::Value s1(Json::objectValue);
    s1["id"] = "s1";
    s1["operator"] = "py:echo_plugin";
    s1["params"]["value"] = 7; // working shape per test_python_plugin_host.cpp
    Json::Value s2(Json::objectValue);
    s2["id"] = "s2";
    s2["operator"] = "rs:spectral_index";
    s2["params"]["input"] = inputPath.toStdString();
    s2["params"]["output"] = outputPath.toStdString();
    s2["params"]["index"] = "NDVI";
    s2["params"]["nir"] = 4;
    s2["params"]["red"] = 3;
    root["steps"].append(s1);
    root["steps"].append(s2);

    const auto result = runner.runFromJson(root);
    INFO( result.errorMessage );
    REQUIRE( result.success == true );
    REQUIRE( result.steps.size() == 2 );
    CHECK( result.steps[0].success == true );
    CHECK( result.steps[1].success == true );

    // The echo fixture is only useful if the pipeline result exposes both the
    // substituted parameters and the worker's echoed payload; pinning them
    // keeps a dropped params/result mapping from passing silently.
    CHECK( result.steps[0].params["value"].asInt() == 7 );
    CHECK( result.steps[0].result["result"]["echo"]["value"].asInt() == 7 );

    // Progress/log callbacks captured the plugin load and the step messages.
    CHECK( progressCount > 0 );
    const auto hasLog = [&logMessages](const std::string &needle) {
        return std::any_of( logMessages.begin(), logMessages.end(),
                            [&](const std::string &m) { return m.find(needle) != std::string::npos; } );
    };
    CHECK( hasLog( "Loaded Python plugin" ) );
    CHECK( hasLog( "Starting pipeline" ) );
    CHECK( hasLog( "Pipeline completed successfully" ) );

    // The spectral_index step output is registered as a Data Asset (the echo
    // step has no output path and registers nothing).
    const auto assets = dataManager.assets();
    REQUIRE( assets.size() == 1 );
    CHECK( assets[0].source().canonicalSource == outputPath );
#endif
}

TEST_CASE( "All shipped sample pipelines validate against schema and runner parser", "[cli][pipeline][samples]" )
{
    const QString pipelinesDir = AppPaths::resolveDataPath( QStringLiteral( "data/pipelines" ) );
    QDir dir( pipelinesDir );
    REQUIRE( dir.exists() );

    const QStringList pipelineFiles = dir.entryList( QStringList{ QStringLiteral( "*.json" ) }, QDir::Files );
    REQUIRE( pipelineFiles.size() >= 3 );

    for ( const QString &filename : pipelineFiles )
    {
        const QString filePath = dir.filePath( filename );
        INFO( "Validating sample pipeline file: " << filePath.toStdString() );

        QFile file( filePath );
        REQUIRE( file.open( QIODevice::ReadOnly | QIODevice::Text ) );
        const QByteArray content = file.readAll();
        file.close();

        Json::CharReaderBuilder builder;
        Json::Value root;
        std::string errs;
        std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
        const bool parseOk = reader->parse( content.constData(), content.constData() + content.size(), &root, &errs );
        REQUIRE( parseOk );

        std::string validationError;
        CHECK( RsPipelineRunner::validatePipelineJson( root, &validationError ) == true );
    }
}

TEST_CASE( "Degenerate and empty pipelines complete immediately in TaskCenter without stall", "[processing][task_center][pipeline]" )
{
    auto &tc = sicnu::TaskCenter::instance();

    SECTION( "Completely empty steps definition completes immediately" )
    {
        sicnu::workflow::WorkflowDefinition emptyDef;
        emptyDef.id = "empty_pipeline";
        long pipeId = tc.submitPipeline( emptyDef );
        REQUIRE( pipeId > 0 );

        auto info = tc.waitForPipeline( pipeId, std::chrono::milliseconds( 500 ) );
        CHECK( info.isCompleted );
        CHECK_FALSE( info.isFailed );
    }

    SECTION( "Pipeline with 0 dispatchable operator steps fails immediately without 30m stall" )
    {
        sicnu::workflow::WorkflowDefinition noOpDef;
        noOpDef.id = "no_operator_pipeline";
        sicnu::workflow::StepDef step;
        step.id = "review_step";
        step.kind = sicnu::workflow::StepKind::Review;
        noOpDef.steps.push_back( step );

        long pipeId = tc.submitPipeline( noOpDef );
        REQUIRE( pipeId > 0 );

        auto info = tc.waitForPipeline( pipeId, std::chrono::milliseconds( 500 ) );
        CHECK( info.isCompleted );
        CHECK( info.isFailed );
    }
}



// Env hygiene for the containment test below: a failing REQUIRE previously
// leaked SICNU_PIPELINE_WORKSPACE into later tests in the same process.
namespace {
struct WorkspaceEnvGuard
{
    ~WorkspaceEnvGuard()
    {
        qunsetenv("SICNU_PIPELINE_WORKSPACE");
        qunsetenv("W1_SECRET_OUT");
    }
};
} // namespace

// Restored regression (formerly tests/test_w1_regression.cpp #313, deleted
// with the legacy W-suites): pipeline paths must stay inside
// SICNU_PIPELINE_WORKSPACE after placeholder expansion.
TEST_CASE("CLI workspace containment enforced post-expansion", "[cli][pipeline][workspace][313]") {
    const WorkspaceEnvGuard workspaceEnvGuard;
    QTemporaryDir ws;
    REQUIRE(ws.isValid());
    qputenv("SICNU_PIPELINE_WORKSPACE", ws.path().toUtf8());

    QTemporaryDir outside;
    REQUIRE(outside.isValid());
    qputenv("W1_SECRET_OUT", outside.path().toUtf8());

    Json::Value pipeline(Json::objectValue);
    Json::Value steps(Json::arrayValue);
    Json::Value step(Json::objectValue);
    step["operator"] = "rs:spectral_index";
    Json::Value params(Json::objectValue);
    params["input"] = std::string("${W1_SECRET_OUT}/outside.tif");
    params["output"] = std::string(ws.path().toStdString() + "/out.tif");
    step["params"] = params;
    steps.append(step);
    pipeline["steps"] = steps;

    sicnu::cli::RsPipelineRunner runner;
    auto result = runner.runFromJson(pipeline);

    // The env-expanded input escapes the workspace: the run must fail
    // CONTAINMENT validation (not merely fail because the file is missing -
    // deleting the containment check must turn this test red, #630).
    CHECK(!result.success);
    CHECK(QString::fromStdString(result.errorMessage).contains("workspace", Qt::CaseInsensitive));

    qunsetenv("SICNU_PIPELINE_WORKSPACE");
    qunsetenv("W1_SECRET_OUT");
}

// ---------------------------------------------------------------------------
// Review P1-4: the CLI used to carry its own drifted sandbox copy with no
// URL-scheme policy, so "https://..." inputs were joined into the workspace,
// classified "inside" and handed to GDAL — bypassing the remote default-deny.
// The runner now uses the shared containment policy.
// ---------------------------------------------------------------------------
namespace {
struct PipelineSecurityEnvGuard
{
    QByteArray remote = qgetenv("SICNU_MCP_ALLOW_REMOTE");
    bool hadRemote = qEnvironmentVariableIsSet("SICNU_MCP_ALLOW_REMOTE");
    QString cwd = QDir::currentPath();
    ~PipelineSecurityEnvGuard()
    {
        QDir::setCurrent(cwd);
        qunsetenv("SICNU_PIPELINE_WORKSPACE");
        if (hadRemote) qputenv("SICNU_MCP_ALLOW_REMOTE", remote); else qunsetenv("SICNU_MCP_ALLOW_REMOTE");
    }
};

Json::Value singleStepPipeline(const std::string &input, const std::string &output)
{
    Json::Value pipeline(Json::objectValue);
    Json::Value steps(Json::arrayValue);
    Json::Value step(Json::objectValue);
    step["operator"] = "rs:spectral_index";
    Json::Value params(Json::objectValue);
    params["input"] = input;
    params["output"] = output;
    step["params"] = params;
    steps.append(step);
    pipeline["steps"] = steps;
    return pipeline;
}
} // namespace

TEST_CASE("CLI pipeline rejects remote references by default (P1-4)", "[cli][pipeline][workspace][security]")
{
    const PipelineSecurityEnvGuard guard;
    qunsetenv("SICNU_MCP_ALLOW_REMOTE");
    QTemporaryDir ws;
    REQUIRE(ws.isValid());
    const std::string out = ws.path().toStdString() + "/out.tif";

    for (const bool withWorkspace : { false, true })
    {
        if (withWorkspace)
            qputenv("SICNU_PIPELINE_WORKSPACE", ws.path().toUtf8());
        else
            qunsetenv("SICNU_PIPELINE_WORKSPACE");
        INFO("workspace configured: " << withWorkspace);
        for (const std::string input : { std::string("https://169.254.169.254/latest/x.tif"),
                                         std::string("http://example.invalid/x.tif"),
                                         std::string("/vsicurl/https://example.invalid/x.tif") })
        {
            INFO("input: " << input);
            sicnu::cli::RsPipelineRunner runner;
            const auto result = runner.runFromJson(singleStepPipeline(input, out));
            CHECK_FALSE(result.success);
            CHECK(QString::fromStdString(result.errorMessage).contains(QStringLiteral("SICNU_MCP_ALLOW_REMOTE")));
        }
        for (const std::string input : { std::string("/vsizip/evil.zip/x.tif"), std::string("s3://bucket/x.tif") })
        {
            INFO("input: " << input);
            sicnu::cli::RsPipelineRunner runner;
            const auto result = runner.runFromJson(singleStepPipeline(input, out));
            CHECK_FALSE(result.success);
            CHECK((QString::fromStdString(result.errorMessage).contains(QStringLiteral("vsicurl"))
                   || QString::fromStdString(result.errorMessage).contains(QStringLiteral("scheme"))));
        }
    }

    // Explicit opt-in lifts only the remote gate (the run may still fail for
    // other reasons — it must not fail the containment check).
    qputenv("SICNU_MCP_ALLOW_REMOTE", "1");
    qunsetenv("SICNU_PIPELINE_WORKSPACE");
    sicnu::cli::RsPipelineRunner runner;
    const auto result = runner.runFromJson(singleStepPipeline("https://example.invalid/x.tif", out));
    CHECK_FALSE(QString::fromStdString(result.errorMessage).contains(QStringLiteral("Remote data references are disabled")));
}

TEST_CASE("CLI pipeline workspace resolves symlinks through missing directories (P1-3)", "[cli][pipeline][workspace][security]")
{
    const PipelineSecurityEnvGuard guard;
    QTemporaryDir ws;
    QTemporaryDir outside;
    REQUIRE(ws.isValid());
    REQUIRE(outside.isValid());
    if (!QFile::link(outside.path(), ws.filePath(QStringLiteral("link"))))
        SKIP("symlinks unavailable on this filesystem");
    qputenv("SICNU_PIPELINE_WORKSPACE", ws.path().toUtf8());

    for (const std::string output : { ws.path().toStdString() + "/link/newdir/out.tif",
                                      std::string("link/a/b/out.tif") })
    {
        INFO("output: " << output);
        sicnu::cli::RsPipelineRunner runner;
        const auto result = runner.runFromJson(singleStepPipeline(ws.path().toStdString() + "/in.tif", output));
        CHECK_FALSE(result.success);
        CHECK(QString::fromStdString(result.errorMessage).contains(QStringLiteral("SICNU_PIPELINE_WORKSPACE")));
    }
    // The run restores the caller's working directory (P1-2 scoped anchor).
    CHECK(QDir::currentPath() == guard.cwd);
}
