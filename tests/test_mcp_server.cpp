// tests/test_mcp_server.cpp
#include <catch2/catch_test_macros.hpp>

#include <cstdio>
#include <QJsonObject>
#include <QJsonDocument>
#include <QVariantMap>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>

#include <algorithm>
#include <chrono>
#include <thread>
#include <array>
#include <vector>
#include <sstream>
#include <iostream>

#include "agent/mcp_server.h"
#include "platform/portable.h"
#include "agent/tool_catalog/surface_registry.h"
#include "agent/tool_catalog/workspace_containment.h"
#include "agent_ops/ops_driver.h"
#include "data/asset_types.h"
#include "data/data_manager.h"
#include "data/data_result.h"
#include "data/derivation_record.h"
#include "data/internal/source_provider.h"
#include "data/internal/source_provider_registry.h"
#include "jobs/job_engine.h"
#include "support/bounded_wait.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/provider_algorithm_adapter.h"
#include "processing/framework/output_committer.h"
#include "processing/framework/task_center.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "operators/framework/rs_operator_registry.h"
#include "agent/interaction_tool_registry.h"
#include <qgsapplication.h>
#include <processing/qgsprocessingregistry.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include "processing/providers/qgis_algorithms/provider.h"
#include "processing/providers/gdal_tools/provider.h"
#include "processing/providers/otb_tools/provider.h"
#include <QCoreApplication>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include "dataset/dataset_types.h"
#include "experiment/experiment_store.h"
#include <QThread>
#include <QScopeGuard>
#include <QSemaphore>
#include <QTimer>
#include <gdal_priv.h>
#include <ogrsf_frmts.h>

// Review P1-1: the MCP sandbox is default-deny (unset SICNU_MCP_WORKSPACE =
// the process CWD). This binary's fixtures live at arbitrary absolute paths
// (QTemporaryDir, /tmp/...), so it opts into the widest sandbox explicitly —
// the documented SICNU_MCP_WORKSPACE=/ — unless the caller configured one.
// Sandbox-specific test cases set (and restore) their own root.
static const bool kFixtureWorkspaceInstalled = [] {
    if ( qEnvironmentVariableIsEmpty( "SICNU_MCP_WORKSPACE" ) )
        qputenv( "SICNU_MCP_WORKSPACE", QDir::rootPath().toUtf8() );
    return true;
}();

// Helper subclass of McpServer to expose handlers directly for unit testing
class TestMcpServer : public McpServer
{
public:
    TestMcpServer() : McpServer() {}

    QVariant lastResponseId;
    QVariantMap lastResponseResult;
    QVariant lastErrorId;
    int lastErrorCode = 0;
    QString lastErrorMessage;

    void testHandleRequest(const QVariantMap &req) { handleRequest(req); }

    void sendResponse(const QVariant &id, const QVariantMap &result) override
    {
        lastResponseId = id;
        lastResponseResult = result;
    }

    void sendError(const QVariant &id, int code, const QString &message) override
    {
        lastErrorId = id;
        lastErrorCode = code;
        lastErrorMessage = message;
        lastErrorData.clear();
    }

    void sendError(const QVariant &id, int code, const QString &message, const QVariantMap &data) override
    {
        lastErrorId = id;
        lastErrorCode = code;
        lastErrorMessage = message;
        lastErrorData = data;
    }

    QVariantMap lastErrorData;

    // Paginate through every page (#701): sections assert on specific
    // entries anywhere in the catalog, which exceeds one 50-entry page.
    QVariantMap testListAlgorithms()
    {
        QVariantMap all;
        QVariantList entries;
        int cursor = 0;
        for ( ;; )
        {
            const QVariantMap page = handleListAlgorithms( 500, cursor );
            const QVariantList slice = page.value( "algorithms" ).toList();
            entries.append( slice );
            const QVariant next = page.value( "nextCursor" );
            if ( slice.isEmpty() || !next.isValid() || next.toInt() < 0 )
                break;
            cursor = next.toInt();
        }
        all[QStringLiteral("algorithms")] = entries;
        all[QStringLiteral("count")] = entries.size();
        return all;
    }
    QVariantMap testGetAlgorithmSchema(const QString &id) { return handleGetAlgorithmSchema(id); }
    QVariantMap testListLayers() { return handleListLayers(); }
    QVariantMap testDescribeDataset(const QString &id) { return handleDescribeDataset(id); }
    QVariantMap testListOperators()
    {
        QVariantMap all;
        QVariantList entries;
        int cursor = 0;
        for ( ;; )
        {
            const QVariantMap page = handleListOperators( 500, cursor );
            const QVariantList slice = page.value( "operators" ).toList();
            entries.append( slice );
            const QVariant next = page.value( "nextCursor" );
            if ( slice.isEmpty() || !next.isValid() || next.toInt() < 0 )
                break;
            cursor = next.toInt();
        }
        all[QStringLiteral("operators")] = entries;
        all[QStringLiteral("count")] = entries.size();
        return all;
    }
    QVariantMap testGetOperatorSchema(const QString &id) { return handleGetOperatorSchema(id); }
    QVariantMap testGetToolHelp(const QString &id) { return handleGetToolHelp(id); }
    QVariantMap testExecuteOperator(const QString &id, const QVariantMap &params)
    {
        return handleExecuteOperator(id, params);
    }
    QVariantMap testExecuteAlgorithm(const QString &id, const QVariantMap &params)
    {
        return handleExecuteAlgorithm(id, params);
    }
    QVariantMap testGetExecutionStatus(const QString &id) { return handleGetExecutionStatus(id); }
    QVariantMap testCancelExecution(const QString &id) { return handleCancelExecution(id); }
    QVariantMap testRunWorkflow(const QVariantMap &args) { return handleRunWorkflow(args); }
    QVariantMap testGetWorkflowStatus(long pipelineId) { return handleGetWorkflowStatus(pipelineId); }
    QVariantMap testSpatialToolCall(const QString &name, const QVariantMap &args)
    {
        return handleSpatialToolCall(name, args);
    }
    QVariantMap testGetLineage(const QString &id) { return handleGetLineage(id); }
    QVariantMap testPreflightAlgorithm(const QString &id, const QVariantMap &params)
    {
        return handlePreflightAlgorithm(id, params);
    }
    QVariantMap testListTools(const QString &category = QString(), bool compact = true)
    {
        return handleListTools(category, compact);
    }
    QVariantMap testSearchTools(const QString &query, const QString &group = QString(),
                                const QString &tag = QString(), const QString &inputType = QString(),
                                const QString &outputType = QString())
    {
        return handleSearchTools(query, group, tag, inputType, outputType);
    }
    QVariantMap testSearchAlgorithms(const QString &query, const QString &group = QString(),
                                     const QString &inputType = QString(), const QString &outputType = QString(),
                                     bool largeRasterSafeOnly = false)
    {
        QVariantMap args;
        if (!query.isEmpty())
            args[QStringLiteral("query")] = query;
        if (!group.isEmpty())
            args[QStringLiteral("group")] = group;
        if (!inputType.isEmpty())
            args[QStringLiteral("input_type")] = inputType;
        if (!outputType.isEmpty())
            args[QStringLiteral("output_type")] = outputType;
        args[QStringLiteral("large_raster_safe")] = largeRasterSafeOnly;
        args[QStringLiteral("limit")] = 500;
        return handleSearchAlgorithms(args);
    }
    QVariantMap testGetToolSchema(const QString &id) { return handleGetToolSchema(id); }
};

namespace {

/// Trivial fast operator: completes immediately with a fixed result, so
/// integration tests can drive execute → status → cancel through TaskCenter.
class NoopOperator : public sicnu::operators::RSOperator
{
public:
    std::string name() const override { return "rs:mcp_noop"; }
    Json::Value run(const Json::Value &, sicnu::operators::RSOperatorContext &) override
    {
        Json::Value result(Json::objectValue);
        result["output"] = "/tmp/mcp_noop.tif";
        return result;
    }
};

void registerNoopOperator()
{
    sicnu::operators::RSOperatorRegistry::instance().registerOperator(
        "rs:mcp_noop", []() { return std::make_unique<NoopOperator>(); });
    // Mirror the new operator into AtomicAlgorithmRegistry (dispatcher
    // surface) WITHOUT reset(): reset() drops every provider-based adapter
    // (qgis_algorithms:*, ...) for the rest of the process and broke the
    // later search/schema sections. Register the single noop adapter
    // directly instead.
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();
    if (!registry.findAdapter("rs:mcp_noop")) {
        auto op = sicnu::operators::RSOperatorRegistry::instance().create("rs:mcp_noop");
        if (op)
            registry.registerAdapter(std::make_shared<sicnu::processing::RsOperatorAdapter>(std::move(op)));
    }
}

/// Blocks inside execute until the test releases the gate, so a recording
/// commit failure can be observed against a pipeline that is
/// deterministically still RUNNING (gate/barrier discipline — no
/// sleep-guessed races).
class GatedNoopOperator : public sicnu::operators::RSOperator
{
public:
    static QSemaphore &releaseGate() { static QSemaphore gate; return gate; }
    std::string name() const override { return "rs:mcp_gated_noop"; }
    Json::Value run(const Json::Value &, sicnu::operators::RSOperatorContext &) override
    {
        releaseGate().acquire();
        Json::Value result(Json::objectValue);
        result["output"] = "/tmp/mcp_gated_noop.tif";
        return result;
    }
};

void registerGatedNoopOperator()
{
    sicnu::operators::RSOperatorRegistry::instance().registerOperator(
        "rs:mcp_gated_noop", []() { return std::make_unique<GatedNoopOperator>(); });
    auto &registry = sicnu::processing::AtomicAlgorithmRegistry::instance();
    if (!registry.findAdapter("rs:mcp_gated_noop")) {
        auto op = sicnu::operators::RSOperatorRegistry::instance().create("rs:mcp_gated_noop");
        if (op)
            registry.registerAdapter(std::make_shared<sicnu::processing::RsOperatorAdapter>(std::move(op)));
    }
}

QString waitForTerminal(TestMcpServer &server, const QString &execId)
{
    for (int attempt = 0; attempt < 400; ++attempt)
    {
        const QString status = server.testGetExecutionStatus(execId).value("status").toString();
        if (status == QLatin1String("completed") || status == QLatin1String("failed")
            || status == QLatin1String("canceled"))
        {
            return status;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return QString();
}

} // namespace

namespace {
/// Mirrors production app startup (src/app/main.cpp): the engine registers
/// its provider adapters, which mirror qgis_algorithms:*/gdal_tools:*/*
/// descriptors into AtomicAlgorithmRegistry. Without this the schema and
/// execute_algorithm surfaces see only rs: operators (#620 regression fix;
/// the call was lost when the legacy suites were pruned in the workflow-v2
/// test pass).
void ensureAlgorithmEngineInitialized()
{
    static const bool done = [] {
        sicnu::AlgorithmEngine::instance().initialize();
        // Mirror src/app/main.cpp: bridge the unified registry into the
        // JobEngine fallback so provider algorithms (qgis_algorithms:*,
        // gdal_tools:*, ...) are executable when submitted as jobs.
        sicnu::jobs::JobEngine::instance().setFallbackExecutor(
            []( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext &ctx ) {
                const auto adapter =
                    sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( req.algorithmId );
                if ( !adapter )
                    throw std::runtime_error( "Unknown algorithm: " + req.algorithmId );
                sicnu::processing::ProgressCallback progressBridge;
                progressBridge = [&ctx]( int percent, const std::string &message ) {
                    ctx.reportProgress( percent / 100.0, message );
                };
                return adapter->execute( req.params, progressBridge, [&ctx]() { return ctx.isCancelled(); } );
            } );
        return true;
    }();
    (void)done;
}
} // namespace

TEST_CASE("MCP Server tests", "[agent][mcp]") {
    // Register providers if not already registered
    if (!QgsApplication::processingRegistry()->providerById("qgis_algorithms"))
    {
        QgsApplication::processingRegistry()->addProvider(new QgisAlgorithmsProvider());
    }
    ensureAlgorithmEngineInitialized();

    TestMcpServer server;

    SECTION("list_algorithms lists RS algorithms") {
        QVariantMap res = server.testListAlgorithms();
        QVariantList algs = res.value("algorithms").toList();
        REQUIRE_FALSE(algs.isEmpty());

        bool foundBandMath = false;
        for (const QVariant &alg : algs) {
            QVariantMap algMap = alg.toMap();
            if (algMap.value("id").toString() == "qgis_algorithms:rs_band_math") {
                foundBandMath = true;
                QVariantMap meta = algMap.value("metadata").toMap();
                CHECK(meta.value("purpose").toString().contains("band algebra"));
            }
        }
        CHECK(foundBandMath);
    }

    SECTION("get_algorithm_schema returns valid schema") {
        QVariantMap schema = server.testGetAlgorithmSchema("qgis_algorithms:rs_band_math");
        REQUIRE_FALSE(schema.isEmpty());
        // The canonical descriptor serves the algorithm under its registered
        // id; the schema title is the human-readable display name.
        CHECK(schema.value("algorithm_id").toString() == "qgis_algorithms:rs_band_math");
        CHECK_FALSE(schema.value("title").toString().isEmpty());
        CHECK(schema.value("type").toString() == "object");

        QVariantMap properties = schema.value("properties").toMap();
        REQUIRE(properties.contains("INPUT_LAYERS"));
        REQUIRE(properties.contains("EXPRESSION"));
    }

    SECTION("list_layers lists active project layers") {
        // Create a temporary project layer
        QgsRasterLayer *layer = new QgsRasterLayer("invalid_file_path", "test_mcp_layer");
        QgsProject::instance()->addMapLayer(layer);

        QVariantMap res = server.testListLayers();
        QVariantList layers = res.value("layers").toList();
        REQUIRE_FALSE(layers.isEmpty());

        bool foundLayer = false;
        for (const QVariant &l : layers) {
            QVariantMap lMap = l.toMap();
            if (lMap.value("name").toString() == "test_mcp_layer") {
                foundLayer = true;
                CHECK(lMap.value("type").toString() == "raster");
            }
        }
        CHECK(foundLayer);

        // Clean up
        QgsProject::instance()->removeMapLayer(layer);
    }

    SECTION("list_operators lists RSOperator kernel") {
        QVariantMap res = server.testListOperators();
        QVariantList ops = res.value("operators").toList();
        REQUIRE(res.value("count").toInt() == ops.size());
        REQUIRE(ops.size() >= 15);

        bool foundSpectral = false;
        bool foundReproject = false;
        for (const QVariant &op : ops) {
            QVariantMap opMap = op.toMap();
            const QString id = opMap.value("id").toString();
            if (id == "rs:spectral_index") {
                foundSpectral = true;
                CHECK(opMap.value("group").toString() == "spectral");
            }
            if (id == "gdal:reproject") {
                foundReproject = true;
            }
        }
        CHECK(foundSpectral);
        CHECK(foundReproject);
    }

    SECTION("get_operator_schema returns schema for spectral index") {
        QVariantMap schema = server.testGetOperatorSchema("rs:spectral_index");
        REQUIRE_FALSE(schema.contains("error"));
        CHECK(schema.value("operator_id").toString() == "rs:spectral_index");
        QVariantMap properties = schema.value("properties").toMap();
        REQUIRE(properties.contains("input"));
        REQUIRE(properties.contains("index"));
    }

    SECTION("get_operator_schema throws error for unknown operator (#342)") {
        REQUIRE_THROWS_AS(server.testGetOperatorSchema("no:such_operator"), std::runtime_error);
    }

    // Simulate a GUI host: headless hiding (6b64259fbf) only lists
    // Interaction tools that are registered in the runtime registry.
    auto registerGuiHost = []() {
        auto &reg = sicnu::agent::InteractionToolRegistry::instance();
        reg.reset();
        sicnu::agent::InteractionToolDefinition view;
        view.name = "view:get_state";
        view.displayName = "Get view state";
        view.category = "view";
        reg.registerTool(view);
        sicnu::agent::InteractionToolDefinition composite;
        composite.name = "raster:set_band_composite";
        composite.displayName = "Set band composite";
        composite.category = "raster";
        reg.registerTool(composite);
    };

    SECTION("list_tools returns unified schema with category, name, description, schema") {
        registerGuiHost();
        // compact=false embeds the per-entry schemas (#643 default omits them).
        QVariantMap res = server.testListTools(QString(), false);
        QVariantList tools = res.value("tools").toList();
        REQUIRE_FALSE(tools.isEmpty());
        REQUIRE(res.value("count").toInt() == tools.size());

        bool foundProcessing = false;
        bool foundInteraction = false;
        bool foundData = false;

        for (const QVariant &t : tools) {
            QVariantMap tMap = t.toMap();
            REQUIRE(tMap.contains("category"));
            REQUIRE(tMap.contains("name"));
            REQUIRE(tMap.contains("description"));
            REQUIRE(tMap.contains("schema"));

            const QString cat = tMap.value("category").toString();
            if (cat == "Processing") foundProcessing = true;
            if (cat == "Interaction") foundInteraction = true;
            if (cat == "Data") foundData = true;
        }

        CHECK(foundProcessing);
        CHECK(foundInteraction);
        CHECK(foundData);
    }

    SECTION("list_tools defaults to compact: no per-entry schemas, pagination fields present") {
        registerGuiHost();
        QVariantMap res = server.testListTools();
        QVariantList tools = res.value("tools").toList();
        REQUIRE_FALSE(tools.isEmpty());
        CHECK(res.value("compact").toBool());
        CHECK(res.value("count").toInt() == tools.size());
        for (const QVariant &t : tools) {
            QVariantMap tMap = t.toMap();
            REQUIRE(tMap.contains("name"));
            REQUIRE_FALSE(tMap.contains("schema"));
        }
        // The full-schema surface remains reachable via compact=false and
        // per-tool schemas via get_tool_schema.
        QVariantMap full = server.testListTools(QString(), false);
        REQUIRE(full.value("count").toInt() == res.value("count").toInt());
        CHECK(full.value("tools").toList().first().toMap().contains("schema"));
    }

    SECTION("search_tools searches unified catalog by query") {
        registerGuiHost();
        QVariantMap res = server.testSearchTools("show raster");
        QVariantList tools = res.value("tools").toList();
        REQUIRE_FALSE(tools.isEmpty());

        bool foundBandComposite = false;
        for (const QVariant &t : tools) {
            QVariantMap tMap = t.toMap();
            if (tMap.value("name").toString() == "raster:set_band_composite") {
                foundBandComposite = true;
            }
        }
        CHECK(foundBandComposite);
    }

    SECTION("headless MCP hides GUI-only interaction tools when registry is empty") {
        sicnu::agent::InteractionToolRegistry::instance().reset();
        QVariantMap res = server.testListTools();
        QVariantList tools = res.value("tools").toList();
        REQUIRE_FALSE(tools.isEmpty());
        for (const QVariant &t : tools) {
            const QString name = t.toMap().value("name").toString();
            CHECK_FALSE(name.startsWith(QStringLiteral("view:")));
            CHECK_FALSE(name.startsWith(QStringLiteral("roi:")));
            CHECK_FALSE(name.startsWith(QStringLiteral("canvas:")));
            CHECK_FALSE(name.startsWith(QStringLiteral("raster:")));
        }
        // And search cannot surface the hidden GUI tool either.
        QVariantMap sres = server.testSearchTools("show raster");
        QVariantList stools = sres.value("tools").toList();
        for (const QVariant &t : stools) {
            CHECK(t.toMap().value("name").toString() != QStringLiteral("raster:set_band_composite"));
        }
        // Restore a non-empty registry for later sections/tests.
        sicnu::agent::InteractionToolRegistry::instance().reset();
    }

    SECTION("get_tool_schema returns schema for unified tools") {
        QVariantMap schema = server.testGetToolSchema("canvas:draw_roi");
        REQUIRE_FALSE(schema.contains("error"));
        CHECK(schema.value("category").toString() == "Interaction");
        CHECK(schema.value("name").toString() == "canvas:draw_roi");
        QVariantMap propMap = schema.value("schema").toMap().value("properties").toMap();
        REQUIRE(propMap.contains("bbox"));

        // search_tools implements the plural modalities facet; schema-driven
        // clients must be able to discover it rather than guessing the
        // singular modality spelling.
        QVariantMap searchSchema = server.testGetToolSchema("search_tools");
        REQUIRE_FALSE(searchSchema.contains("error"));
        QVariantMap searchProps = searchSchema.value("schema").toMap().value("properties").toMap();
        CHECK(searchProps.contains("modalities"));
    }
}

TEST_CASE("mcpStatusForTask maps TaskCenter states to MCP status", "[agent][mcp][status]") {
    SECTION("queued/running/paused map to running") {
        for (const sicnu::TaskStatus status : { sicnu::TaskStatus::Queued,
                                                sicnu::TaskStatus::Running,
                                                sicnu::TaskStatus::Paused }) {
            sicnu::AlgorithmTaskInfo info;
            info.taskId = 7;
            info.algorithmId = "rs:spectral_index";
            info.status = status;
            info.progressPercentage = 0.25;
            QVariantMap res = mcpStatusForTask(info);
            REQUIRE(res.value("status").toString() == "running");
            REQUIRE(res.value("progress").toDouble() == 0.25);
        }
    }

    SECTION("completed includes result payload and last log line") {
        sicnu::AlgorithmTaskInfo info;
        info.taskId = 8;
        info.algorithmId = "rs:spectral_index";
        info.status = sicnu::TaskStatus::Completed;
        info.progressPercentage = 1.0;
        info.logBuffer = { QStringLiteral("queued"), QStringLiteral("running"), QStringLiteral("finished") };
        info.resultPayload["output"] = "/tmp/out.tif";
        QVariantMap res = mcpStatusForTask(info);
        REQUIRE(res.value("status").toString() == "completed");
        REQUIRE(res.value("progress").toDouble() == 1.0);
        REQUIRE(res.value("progressText").toString() == "finished");
        QVariantMap result = res.value("result").toMap();
        REQUIRE(result.value("output").toString() == "/tmp/out.tif");
    }

    SECTION("completed with null payload omits result") {
        sicnu::AlgorithmTaskInfo info;
        info.taskId = 9;
        info.status = sicnu::TaskStatus::Completed;
        QVariantMap res = mcpStatusForTask(info);
        REQUIRE(res.value("status").toString() == "completed");
        REQUIRE_FALSE(res.contains("result"));
    }

    SECTION("empty log buffer omits progressText") {
        sicnu::AlgorithmTaskInfo info;
        info.taskId = 10;
        info.status = sicnu::TaskStatus::Running;
        QVariantMap res = mcpStatusForTask(info);
        REQUIRE_FALSE(res.contains("progressText"));
    }

    SECTION("failed includes errorMessage") {
        sicnu::AlgorithmTaskInfo info;
        info.taskId = 11;
        info.status = sicnu::TaskStatus::Failed;
        info.errorMessage = QStringLiteral("boom");
        QVariantMap res = mcpStatusForTask(info);
        REQUIRE(res.value("status").toString() == "failed");
        REQUIRE(res.value("errorMessage").toString() == "boom");
    }

    SECTION("canceled maps to canceled") {
        sicnu::AlgorithmTaskInfo info;
        info.taskId = 12;
        info.status = sicnu::TaskStatus::Canceled;
        QVariantMap res = mcpStatusForTask(info);
        REQUIRE(res.value("status").toString() == "canceled");
    }
}

TEST_CASE("McpServer executes operators through TaskCenter", "[agent][mcp][execute]") {
    registerNoopOperator();
    TestMcpServer server;

    QVariantMap res = server.testExecuteOperator("rs:mcp_noop", QVariantMap());
    REQUIRE(res.value("status").toString() == "running");
    const QString execId = res.value("execution_id").toString();
    REQUIRE(execId.startsWith("task-"));

    const QString terminal = waitForTerminal(server, execId);
    REQUIRE(terminal == "completed");

    QVariantMap status = server.testGetExecutionStatus(execId);
    QVariantMap result = status.value("result").toMap();
    REQUIRE(result.value("output").toString() == "/tmp/mcp_noop.tif");
    REQUIRE(status.value("progress").toDouble() == 1.0);
}

TEST_CASE("McpServer cancel_execution reports the actual status of terminal tasks", "[agent][mcp][cancel]") {
    registerNoopOperator();
    TestMcpServer server;

    // Run a task to completion first.
    QVariantMap res = server.testExecuteOperator("rs:mcp_noop", QVariantMap());
    const QString execId = res.value("execution_id").toString();
    REQUIRE(waitForTerminal(server, execId) == "completed");

    // Cancelling an already-terminal task must report its ACTUAL status,
    // never the old blanket "canceled".
    QVariantMap cancelRes = server.testCancelExecution(execId);
    REQUIRE(cancelRes.value("execution_id").toString() == execId);
    REQUIRE(cancelRes.value("status").toString() == "completed");

    // Malformed and unknown execution ids keep the historical error text.
    for (const QString &badId : { QStringLiteral("not-a-task-id"), QStringLiteral("task-999999") }) {
        try {
            server.testCancelExecution(badId);
            FAIL("expected std::runtime_error for " + badId.toStdString());
        } catch (const std::runtime_error &e) {
            REQUIRE(QString::fromStdString(e.what()).contains("Execution ID not found"));
        }
        try {
            server.testGetExecutionStatus(badId);
            FAIL("expected std::runtime_error for " + badId.toStdString());
        } catch (const std::runtime_error &e) {
            REQUIRE(QString::fromStdString(e.what()).contains("Execution ID not found"));
        }
    }
}

TEST_CASE("McpServer synchronously rejects unknown algorithms and operators", "[agent][mcp][rejection]") {
    TestMcpServer server;

    SECTION("execute_algorithm throws Algorithm not found for unresolvable id") {
        for (const char *id : { "gdal:no_such_algorithm", "processing:gdal:no_such_algorithm", "rs:no_such_algorithm" }) {
            try {
                server.testExecuteAlgorithm(id, QVariantMap());
                FAIL(std::string("expected std::runtime_error for ") + id);
            } catch (const std::runtime_error &e) {
                REQUIRE(QString::fromStdString(e.what()) == QString("Algorithm not found: ") + id);
            }
        }
    }

    SECTION("execute_operator throws Operator not found for unresolvable id") {
        try {
            server.testExecuteOperator("rs:no_such_operator", QVariantMap());
            FAIL("expected std::runtime_error");
        } catch (const std::runtime_error &e) {
            REQUIRE(QString::fromStdString(e.what()) == "Operator not found: rs:no_such_operator");
        }
    }
}

TEST_CASE("McpServer executes qgis processing algorithms to terminal state", "[agent][mcp][execute_algorithm]") {
    ensureAlgorithmEngineInitialized();
    if (!QgsApplication::processingRegistry()->providerById("qgis_algorithms"))
    {
        QgsApplication::processingRegistry()->addProvider(new QgisAlgorithmsProvider());
    }

    TestMcpServer server;

    QTemporaryDir tempDir;
    REQUIRE(tempDir.isValid());

    // #630: the previous version never created the input raster, used an
    // invalid expression ('A + 10' is not band-math syntax), and accepted
    // 'failed' as terminal - it passed purely through the failure path and
    // proved nothing about executing qgis algorithms.
    const QString inputPath = tempDir.filePath("input.tif");
    {
        std::vector<std::vector<float>> bands(2, std::vector<float>(16, 0.0f));
        for (size_t i = 0; i < 16; ++i)
        {
            bands[0][i] = 100.0f + static_cast<float>(i);
            bands[1][i] = 50.0f + static_cast<float>(i);
        }
        std::array<double, 6> gt = {0, 1, 0, 0, 0, -1};
        QString writeErr;
        REQUIRE(writeGdalOutput(inputPath, 4, 4, bands, gt, QString(), &writeErr));
    }

    QVariantMap params;
    params["INPUT_LAYERS"] = inputPath;
    params["EXPRESSION"] = QStringLiteral("b1 + 10");
    params["OUTPUT"] = tempDir.filePath("band_math_out.tif");

    QVariantMap res = server.testExecuteAlgorithm("qgis_algorithms:rs_band_math", params);
    REQUIRE(res.value("status").toString() == "running");
    const QString execId = res.value("execution_id").toString();
    REQUIRE(execId.startsWith("task-"));

    const QString terminal = waitForTerminal(server, execId);
    QVariantMap dbgStatus = server.testGetExecutionStatus(execId);
    const long dbgTaskId = execId.mid(QStringLiteral("task-").size()).toLong();
    const auto dbgInfo = sicnu::TaskCenter::instance().getTaskInfo(dbgTaskId);
    INFO("terminal=" << terminal.toStdString()
         << " taskError=" << dbgInfo.errorMessage.toStdString()
         << " taskStatus=" << static_cast<int>(dbgInfo.status));
    REQUIRE(terminal == "completed");
    CHECK(QFile::exists(tempDir.filePath("band_math_out.tif")));

    QVariantMap status = server.testGetExecutionStatus(execId);
    REQUIRE(status.value("execution_id").toString() == execId);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    sicnu::jobs::JobEngine::instance().shutdownForTests();
}

TEST_CASE("McpServer describe_dataset exposes semantic band roles", "[agent][mcp][semantic]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());

    // A stacked product-style raster: band 1 NIR, band 2 Red (SICNU_BAND_ROLE).
    const QString path = dir.filePath(QStringLiteral("product.tif"));
    std::vector<std::vector<float>> bands(2, std::vector<float>(4, 100.0f));
    std::array<double, 6> gt = {0, 1, 0, 0, 0, -1};
    QString err;
    REQUIRE(writeGdalOutput(path, 2, 2, bands, gt, "EPSG:32648", &err));

    GDALDatasetH ds = GDALOpenEx(path.toUtf8().constData(),
                                 GDAL_OF_RASTER | GDAL_OF_UPDATE, nullptr, nullptr, nullptr);
    REQUIRE(ds != nullptr);
    GDALSetMetadataItem(GDALGetRasterBand(ds, 1), "SICNU_BAND_ROLE", "nir", nullptr);
    GDALSetMetadataItem(GDALGetRasterBand(ds, 2), "SICNU_BAND_ROLE", "red", nullptr);
    GDALClose(ds);

    QgsRasterLayer *layer = new QgsRasterLayer(path, QStringLiteral("product_semantic"));
    REQUIRE(layer->isValid());
    QgsProject::instance()->addMapLayer(layer);

    TestMcpServer server;
    QVariantMap result = server.testDescribeDataset(layer->id());
    REQUIRE(result.contains(QStringLiteral("bands")));
    const QVariantList bandList = result.value(QStringLiteral("bands")).toList();
    REQUIRE(bandList.size() == 2);
    CHECK(bandList[0].toMap().value(QStringLiteral("role")).toString() == QStringLiteral("nir"));
    CHECK(bandList[1].toMap().value(QStringLiteral("role")).toString() == QStringLiteral("red"));
    CHECK(bandList[0].toMap().value(QStringLiteral("index")).toInt() == 1);

    QgsProject::instance()->removeMapLayer(layer);
}

namespace
{

/// Minimal in-memory raster source provider for DataManager lineage tests.
class LineageMemoryProvider final : public sicnu::data::internal::SourceProvider
{
  public:
    bool supports( const sicnu::data::SourceDescriptor &source ) const override
    {
      return source.providerKey == QStringLiteral( "memory-raster" )
             || source.providerKey == QStringLiteral( "gdal" );
    }

    sicnu::data::Result<sicnu::data::internal::ResolvedSource> resolve(
      const sicnu::data::SourceDescriptor &source ) const override
    {
      const sicnu::data::StorageKind storage =
        ( source.providerKey == QStringLiteral( "gdal" ) )
          ? sicnu::data::StorageKind::File
          : sicnu::data::StorageKind::Memory;
      return sicnu::data::Result<sicnu::data::internal::ResolvedSource>::success(
        sicnu::data::internal::ResolvedSource{ sicnu::data::AssetKind::Raster,
                                     sicnu::data::AssetState::Ready,
                                     sicnu::data::AssetCapability::Renderable
                                       | sicnu::data::AssetCapability::ReadablePixels,
                                     storage,
                                     source.canonicalSource } );
    }
};

std::unique_ptr<sicnu::data::DataManager> makeLineageDataManager()
{
  sicnu::data::internal::SourceProviderRegistry providers;
  providers.add( std::make_unique<LineageMemoryProvider>() );
  return providers.createDataManager();
}

sicnu::data::SourceDescriptor memoryRasterSource( const QString &source )
{
  sicnu::data::SourceDescriptor descriptor;
  descriptor.providerKey = QStringLiteral( "memory-raster" );
  descriptor.canonicalSource = source;
  return descriptor;
}

} // namespace

TEST_CASE( "McpServer get_lineage exposes provenance and lineage", "[agent][mcp][provenance]" )
{
  using namespace sicnu::data;

  const auto manager = makeLineageDataManager();
  REQUIRE( manager );

  TestMcpServer server;
  server.setDataManager( manager.get() );

  RegisterRequest inputRequest;
  inputRequest.source = memoryRasterSource( QStringLiteral( "scene-raw" ) );
  const auto input = manager->registerSource( inputRequest );
  REQUIRE_FALSE( input.assetId.isNull() );

  RegisterRequest outputRequest;
  outputRequest.source = memoryRasterSource( QStringLiteral( "ndvi-output" ) );
  const auto output = manager->registerSource( outputRequest );
  REQUIRE_FALSE( output.assetId.isNull() );

  DerivationRecord record = makeTaskDerivation(
    QStringLiteral( "rs:spectral_index" ),
    QJsonObject{ { QStringLiteral( "index" ), QStringLiteral( "NDVI" ) } },
    QStringLiteral( "task-42" ) );
  DerivationInput derivedFrom;
  derivedFrom.assetId = input.assetId;
  derivedFrom.revision = AssetRevision::initial();
  record.inputs = { derivedFrom };
  REQUIRE( manager->attachDerivationRecord( output.assetId, record ) );

  SECTION( "Derived asset reports provenance and inputs" )
  {
    const QVariantMap out = server.testGetLineage( output.assetId.toString() );
    CHECK( out.value( QStringLiteral( "id" ) ).toString() == output.assetId.toString() );
    CHECK( out.value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "ndvi-output" ) );

    const QVariantMap prov = out.value( QStringLiteral( "provenance" ) ).toMap();
    CHECK( prov.value( QStringLiteral( "algorithmId" ) ).toString()
           == QStringLiteral( "rs:spectral_index" ) );
    CHECK( prov.value( QStringLiteral( "taskReference" ) ).toString() == QStringLiteral( "task-42" ) );
    CHECK( prov.value( QStringLiteral( "parameters" ) ).toMap()
               .value( QStringLiteral( "index" ) ).toString()
           == QStringLiteral( "NDVI" ) );

    const QVariantList inputs = out.value( QStringLiteral( "derivedFrom" ) ).toList();
    REQUIRE( inputs.size() == 1 );
    CHECK( inputs.first().toMap().value( QStringLiteral( "id" ) ).toString()
           == input.assetId.toString() );
    CHECK( out.value( QStringLiteral( "derivedOutputsOf" ) ).toList().isEmpty() );
  }

  SECTION( "Input asset reports its derived outputs" )
  {
    const QVariantMap in = server.testGetLineage( input.assetId.toString() );
    CHECK_FALSE( in.contains( QStringLiteral( "provenance" ) ) );
    const QVariantList outputs = in.value( QStringLiteral( "derivedOutputsOf" ) ).toList();
    REQUIRE( outputs.size() == 1 );
    CHECK( outputs.first().toMap().value( QStringLiteral( "id" ) ).toString()
           == output.assetId.toString() );
  }

  SECTION( "Invalid and unknown asset ids fail with actionable errors" )
  {
    try
    {
      server.testGetLineage( QStringLiteral( "not-an-asset-id" ) );
      FAIL( "expected std::runtime_error for malformed id" );
    }
    catch ( const std::runtime_error &e )
    {
      CHECK( QString::fromStdString( e.what() ).contains( QStringLiteral( "Invalid asset id" ) ) );
    }

    try
    {
      server.testGetLineage( AssetId::generate().toString() );
      FAIL( "expected std::runtime_error for unknown id" );
    }
    catch ( const std::runtime_error &e )
    {
      CHECK( QString::fromStdString( e.what() ).contains( QStringLiteral( "Asset not found" ) ) );
    }
  }
}



TEST_CASE( "OutputCommitter registers a published output on the owning thread", "[agent][mcp][commit]" )
{
  const auto manager = makeLineageDataManager();
  REQUIRE( manager );

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString output = dir.filePath( QStringLiteral( "scene.tif" ) );
  std::vector<std::vector<float>> bands( 1, std::vector<float>( 4, 10.0f ) );
  std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
  QString err;
  REQUIRE( writeGdalOutput( output, 2, 2, bands, gt, QStringLiteral( "EPSG:32648" ), &err ) );

  sicnu::OutputCommitter committer( manager.get() );
  sicnu::AlgorithmOutputRequest request;
  request.kind = sicnu::data::AssetKind::Raster;
  request.tempPath = output;
  request.stablePath = output + QStringLiteral( ".stable.tif" );
  request.persistence = sicnu::data::PersistencePolicy::TaskTemporary;
  request.autoLoad = false;
  request.derivation.algorithmId = QStringLiteral( "rs:test" );

  const auto commitResult = committer.commit( request );
  if ( !commitResult )
  {
    INFO( "commit failed: "
          << ( commitResult.diagnostics().isEmpty()
                 ? QStringLiteral( "no diagnostics" )
                 : commitResult.diagnostics().first().message ).toStdString() );
    FAIL( "commit should succeed" );
  }

  bool registered = false;
  for ( const auto &snapshot : manager->assets() )
  {
    if ( snapshot.source().canonicalSource == output + QStringLiteral( ".stable.tif" ) )
      registered = true;
  }
  CHECK( registered );
}

TEST_CASE( "MCP Server protocol lifecycle handshake and meta handlers", "[agent][mcp][lifecycle]" )
{
  TestMcpServer server;

  // 1. initialize request
  QVariantMap initReq;
  initReq[QStringLiteral( "id" )] = 1;
  initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
  QVariantMap initParams;
  initParams[QStringLiteral( "protocolVersion" )] = QStringLiteral( "2024-11-05" );
  initReq[QStringLiteral( "params" )] = initParams;

  server.testHandleRequest( initReq );
  CHECK( server.lastResponseId.toInt() == 1 );
  CHECK( server.lastResponseResult.contains( QStringLiteral( "protocolVersion" ) ) );
  CHECK( server.lastResponseResult.contains( QStringLiteral( "capabilities" ) ) );
  CHECK( server.lastResponseResult.contains( QStringLiteral( "serverInfo" ) ) );
  const QVariantMap serverInfo = server.lastResponseResult.value( QStringLiteral( "serverInfo" ) ).toMap();
  CHECK( serverInfo.value( QStringLiteral( "name" ) ).toString() == QStringLiteral( "exp-rs-mcp" ) );

  // 2. notifications/initialized notification (no error, no response required)
  server.lastErrorId = QVariant();
  QVariantMap notifReq;
  notifReq[QStringLiteral( "method" )] = QStringLiteral( "notifications/initialized" );
  server.testHandleRequest( notifReq );
  CHECK_FALSE( server.lastErrorId.isValid() );

  // 3. ping request
  QVariantMap pingReq;
  pingReq[QStringLiteral( "id" )] = 2;
  pingReq[QStringLiteral( "method" )] = QStringLiteral( "ping" );
  server.testHandleRequest( pingReq );
  CHECK( server.lastResponseId.toInt() == 2 );

  // 4. tools/list request
  QVariantMap toolsListReq;
  toolsListReq[QStringLiteral( "id" )] = 3;
  toolsListReq[QStringLiteral( "method" )] = QStringLiteral( "tools/list" );
  server.testHandleRequest( toolsListReq );
  CHECK( server.lastResponseId.toInt() == 3 );
  CHECK( server.lastResponseResult.contains( QStringLiteral( "tools" ) ) );
  CHECK_FALSE( server.lastResponseResult.value( QStringLiteral( "tools" ) ).toList().isEmpty() );

  // 5. resources/list and prompts/list
  QVariantMap resReq;
  resReq[QStringLiteral( "id" )] = 4;
  resReq[QStringLiteral( "method" )] = QStringLiteral( "resources/list" );
  server.testHandleRequest( resReq );
  CHECK( server.lastResponseId.toInt() == 4 );

  // 6. Unknown method returns -32601
  QVariantMap unknownReq;
  unknownReq[QStringLiteral( "id" )] = 5;
  unknownReq[QStringLiteral( "method" )] = QStringLiteral( "custom/unknown_method" );
  server.testHandleRequest( unknownReq );
  CHECK( server.lastErrorId.toInt() == 5 );
  CHECK( server.lastErrorCode == -32601 );
}

// ---------------------------------------------------------------------------
// ADR 0122 — spatial intelligence layer: run_workflow, get_workflow_status,
// spatial: tool dispatch, and catalog tools in tools/list.
// ---------------------------------------------------------------------------
#include <string>

namespace {

/// Relocates the checkpoint family (SICNU_CHECKPOINT_DIR) for the duration of
/// one TEST_CASE: a run_workflow submission persists checkpoints and run-lock
/// files, and without this guard they land in the developer's real
/// ~/.rs_studio/checkpoints where accumulated state from other sessions made
/// these cases flaky (crash-at-exit/hang; #1351 backlog). Restores the
/// previous env on scope exit.
struct CheckpointEnvGuard
{
    QTemporaryDir dir;
    const QByteArray saved = qgetenv( "SICNU_CHECKPOINT_DIR" );
    const bool had = qEnvironmentVariableIsSet( "SICNU_CHECKPOINT_DIR" );
    CheckpointEnvGuard() { REQUIRE( dir.isValid() ); REQUIRE( qputenv( "SICNU_CHECKPOINT_DIR", dir.path().toUtf8() ) ); }
    ~CheckpointEnvGuard()
    {
        if ( had )
            qputenv( "SICNU_CHECKPOINT_DIR", saved );
        else
            qunsetenv( "SICNU_CHECKPOINT_DIR" );
    }
    /// Mirror of workflow_checkpoint.cpp's isAuthorityTempName: the
    /// durable-sidecar staged-temp shape
    /// "checkpoint_<runId>.<pid>.<ctr>.<rng>.tmp.json" (three decimal
    /// fields). A committed "checkpoint_x.tmp.json" (runId ending in
    /// ".tmp") is NOT a temp and must still be counted.
    static bool isCheckpointTempName( const QString &name )
    {
        if ( !name.startsWith( QLatin1String( "checkpoint_" ) )
             || !name.endsWith( QLatin1String( ".tmp.json" ) ) )
            return false;
        const QString body =
            name.mid( QStringLiteral( "checkpoint_" ).size(),
                      name.size() - QStringLiteral( "checkpoint_" ).size()
                          - QStringLiteral( ".tmp.json" ).size() );
        const QStringList fields = body.split( QLatin1Char( '.' ) );
        if ( fields.size() < 4 )
            return false;
        const auto digits = []( const QString &f ) {
            return !f.isEmpty()
                   && std::all_of( f.begin(), f.end(),
                                   []( const QChar c ) { return c.isDigit(); } );
        };
        const QString &pidField = fields.at( fields.size() - 3 );
        const QString runId = fields.mid( 0, fields.size() - 3 ).join( QLatin1Char( '.' ) );
        return digits( pidField ) && pidField != QLatin1String( "0" )
               && digits( fields.at( fields.size() - 2 ) )
               && digits( fields.at( fields.size() - 1 ) ) && !runId.isEmpty();
    }
    QStringList checkpoints() const
    {
        // Exclude in-flight atomic-save temps: they match "checkpoint_*.json"
        // but are not committed checkpoints — counting them races the writer
        // and flakes (assert landed mid-save ~50% of runs).
        QStringList names = QDir( dir.path() )
                                .entryList( QStringList{ QStringLiteral( "checkpoint_*.json" ) },
                                            QDir::Files );
        names.removeIf( isCheckpointTempName );
        return names;
    }
    /// Checkpoints anywhere in the family: a COMPLETED run is archived into
    /// history/ by the finalize sweep, so the live-directory count alone
    /// races the run's completion (a fast noop pipeline can finish and
    /// archive before the assertion runs).
    int checkpointCount() const
    {
        QStringList hist =
            QDir( dir.filePath( QStringLiteral( "history" ) ) )
                .entryList( QStringList{ QStringLiteral( "checkpoint_*.json" ) }, QDir::Files );
        hist.removeIf( isCheckpointTempName );
        return checkpoints().size() + hist.size();
    }
    /// Bounded wait for a run's LAST DURABLE STATE: a checkpoint carrying @p
    /// workflowId that reads back with a terminal @p state from the family
    /// (live dir or history/). Waiting on get_workflow_status alone races
    /// the coordinator fold — the pipeline status flips BEFORE the fold's
    /// identity hashing and terminal persist complete, and an exit-time fold
    /// still in flight segfaults against process teardown (Qt's lazy OpenSSL
    /// provider load on a JobEngine worker thread).
    bool waitDurableTerminal( const QString &workflowId, const QString &state )
    {
        for ( int attempt = 0; attempt < 1200; ++attempt )
        {
            const QStringList live =
                checkpoints()
                + QDir( dir.filePath( QStringLiteral( "history" ) ) )
                      .entryList( QStringList{ QStringLiteral( "checkpoint_*.json" ) },
                                  QDir::Files );
            for ( const QString &entry : live )
            {
                QFile f( dir.filePath( QStringLiteral( "history" ) ) + QDir::separator() + entry );
                if ( !f.exists() )
                    f.setFileName( dir.filePath( entry ) );
                if ( !f.open( QIODevice::ReadOnly ) )
                    continue;
                const QJsonDocument doc = QJsonDocument::fromJson( f.readAll() );
                f.close();
                if ( doc.object().value( QStringLiteral( "workflowId" ) ).toString() == workflowId
                     && doc.object().value( QStringLiteral( "state" ) ).toString() == state )
                    return true;
            }
            std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
        }
        return false;
    }
};

QString createWorkflowGeoJson( const QString &path )
{
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GeoJSON" );
    if ( !driver )
        return QString();
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 0, 0, 0, GDT_Unknown, nullptr );
    if ( !ds )
        return QString();
    OGRLayer *layer = ds->CreateLayer( "points", nullptr, wkbPoint, nullptr );
    OGRFieldDefn nameField( "name", OFTString );
    layer->CreateField( &nameField );
    for ( int i = 0; i < 2; ++i )
    {
        OGRFeature *feature = OGRFeature::CreateFeature( layer->GetLayerDefn() );
        feature->SetField( "name", ( std::string( "p" ) + std::to_string( i ) ).c_str() );
        OGRPoint point( 116.0 + i, 39.0 );
        feature->SetGeometry( &point );
        layer->CreateFeature( feature );
        OGRFeature::DestroyFeature( feature );
    }
    GDALClose( ( GDALDatasetH )ds );
    return path;
}

} // namespace

TEST_CASE( "McpServer run_workflow executes agent-generated pipelines", "[agent][mcp][workflow]" )
{
    registerNoopOperator();
    TestMcpServer server;
    // The submission persists checkpoints + run locks: keep them in a
    // session-scoped family, never the developer's real HOME.
    CheckpointEnvGuard checkpointGuard;

    QVariantMap args;
    args[QStringLiteral( "pipeline" )] = QStringLiteral( R"({
        "id": "agent_pipeline",
        "name": "noop chain",
        "steps": [
            {"id": "s1", "title": "first", "operator": "rs:mcp_noop", "params": {}},
            {"id": "s2", "title": "second", "operator": "rs:mcp_noop", "params": {},
             "inputs": [{"fromStepId": "s1", "fromPort": "output", "toPort": "input"}]}
        ]
    })" );

    const QVariantMap submitted = server.testRunWorkflow( args );
    const long pipelineId = submitted.value( QStringLiteral( "pipeline_id" ) ).toLongLong();
    CHECK( pipelineId >= 0 );
    // Pollution gate: the tracked run's checkpoint lands in the isolated
    // session family (never the shared ~/.rs_studio/checkpoints).
    REQUIRE( checkpointGuard.checkpointCount() == 1 );

    const QVariantList steps = submitted.value( QStringLiteral( "steps" ) ).toList();
    REQUIRE( steps.size() == 2 );
    CHECK( steps[0].toMap().value( QStringLiteral( "execution_id" ) ).toString()
               .startsWith( QStringLiteral( "task-" ) ) );
    CHECK( steps[1].toMap().value( QStringLiteral( "algorithm_id" ) ).toString()
               == QStringLiteral( "rs:mcp_noop" ) );

    // Poll the aggregate workflow status to a terminal state.
    bool completed = false;
    CHECK( sicnu_test::waitUntil(
        [&]() {
            const QVariantMap status = server.testGetWorkflowStatus( pipelineId );
            if ( status.value( QStringLiteral( "isFailed" ) ).toBool() )
                return true; // stop early; the CHECK below delivers the verdict
            if ( status.value( QStringLiteral( "isCompleted" ) ).toBool() )
            {
                completed = true;
                const QVariantList statusSteps = status.value( QStringLiteral( "steps" ) ).toList();
                REQUIRE( statusSteps.size() == 2 );
                for ( const QVariant &stepVar : statusSteps )
                {
                    CHECK( stepVar.toMap().value( QStringLiteral( "status" ) ).toString()
                               == QStringLiteral( "completed" ) );
                }
            }
            return completed;
        },
        3000, [] { return "workflow status reaches a terminal state"; } ) );
    CHECK( completed );
    // Drain to the run's last durable state before the test ends — the
    // pipeline status can flip before the coordinator fold finishes its
    // terminal persist (see CheckpointEnvGuard::waitDurableTerminal).
    CHECK( checkpointGuard.waitDurableTerminal( QStringLiteral( "agent_pipeline" ),
                                                QStringLiteral( "Completed" ) ) );

    // Unknown pipeline ids surface a readable error.
    bool threw = false;
    try
    {
        server.testGetWorkflowStatus( 999999 );
    }
    catch ( const std::runtime_error & )
    {
        threw = true;
    }
    CHECK( threw );
}

TEST_CASE( "McpServer run_workflow opt-in experiment recording records the run",
           "[agent][mcp][workflow][mlops8]" )
{
    registerNoopOperator();
    // Queued lifecycle delivery needs a QCoreApplication (event queue).
    int appArgc = 1;
    static char appArg0[] = "test_mcp_server";
    static char *appArgv[] = { appArg0, nullptr };
    if ( !QCoreApplication::instance() )
        new QCoreApplication( appArgc, appArgv );
    TestMcpServer server;
    // The submission persists a tracked run: session-scoped checkpoint family.
    CheckpointEnvGuard checkpointGuard;

    QTemporaryDir storeDir;
    const QString experimentDb = storeDir.filePath( QStringLiteral( "exp.db" ) );
    const QString experimentId = QStringLiteral( "aaaaaaaa-0000-4000-8000-0000000m1001" );

    QVariantMap args;
    args[QStringLiteral( "pipeline" )] = QStringLiteral( R"({
        "id": "recorded_pipeline",
        "name": "recorded noop chain",
        "steps": [
            {"id": "s1", "title": "first", "operator": "rs:mcp_noop", "params": {}}
        ]
    })" );
    args[QStringLiteral( "experiment_db" )] = experimentDb;
    args[QStringLiteral( "experiment_id" )] = experimentId;
    args[QStringLiteral( "experiment_name" )] = QStringLiteral( "mcp recording" );

    const QVariantMap submitted = server.testRunWorkflow( args );
    const long pipelineId = submitted.value( QStringLiteral( "pipeline_id" ) ).toLongLong();
    REQUIRE( pipelineId >= 0 );
    REQUIRE( checkpointGuard.checkpointCount() == 1 );
    // The submission response carries the experiment run id (recorded
    // synchronously with the submission).
    const QString experimentRunId =
        submitted.value( QStringLiteral( "experiment_run_id" ) ).toString();
    REQUIRE( !experimentRunId.isEmpty() );

    bool completed = false;
    REQUIRE( sicnu_test::waitUntil(
        [&]() {
            const QVariantMap status = server.testGetWorkflowStatus( pipelineId );
            completed = status.value( QStringLiteral( "isCompleted" ) ).toBool()
                        || status.value( QStringLiteral( "isFailed" ) ).toBool();
            return completed;
        },
        3000, [] { return "workflow status reaches a terminal state (2)"; } ) );
    REQUIRE( completed );
    // The coordinator's fold finalizes (and emits) slightly AFTER TaskCenter
    // reports completion: wait until the recorded run leaves Running.
    sicnu::experiment::ExperimentStore store;
    REQUIRE( store.open( experimentDb ) );
    bool recorded_terminal = false;
    REQUIRE( sicnu_test::waitUntil(
        [&]() {
            server.flushExperimentRecording();
            const auto recorded = store.runById( experimentRunId );
            recorded_terminal = recorded && recorded->status() != sicnu::dataset::RunStatus::Running;
            return recorded_terminal;
        },
        3000, [] { return "experiment run recorded terminal"; } ) );
    REQUIRE( recorded_terminal );

    const auto run = store.runById( experimentRunId );
    REQUIRE( run.has_value() );
    REQUIRE( run->status() == sicnu::dataset::RunStatus::Completed );
    CHECK( run->algorithmId() == QStringLiteral( "recorded_pipeline" ) );
    CHECK( !run->executionRef().isEmpty() );
}

TEST_CASE( "McpServer run_workflow recording requires experiment_id and valid seed",
           "[agent][mcp][workflow][mlops8]" )
{
    registerNoopOperator();
    TestMcpServer server;

    QTemporaryDir storeDir;
    QVariantMap args;
    args[QStringLiteral( "pipeline" )] = QStringLiteral( R"({
        "id": "refused_pipeline",
        "steps": [
            {"id": "s1", "title": "first", "operator": "rs:mcp_noop", "params": {}}
        ]
    })" );
    args[QStringLiteral( "experiment_db" )] = storeDir.filePath( QStringLiteral( "exp.db" ) );

    // experiment_db without experiment_id is a typed refusal.
    bool threw = false;
    try
    {
        server.testRunWorkflow( args );
    }
    catch ( const std::runtime_error & )
    {
        threw = true;
    }
    CHECK( threw );

    // A malformed seed pin is refused, never silently dropped.
    args[QStringLiteral( "experiment_id" )] =
        QStringLiteral( "aaaaaaaa-0000-4000-8000-0000000m1002" );
    args[QStringLiteral( "seed" )] = -5;
    threw = false;
    try
    {
        server.testRunWorkflow( args );
    }
    catch ( const std::runtime_error & )
    {
        threw = true;
    }
    CHECK( threw );
}

TEST_CASE( "McpServer run_workflow recording handshake refuses truthfully",
           "[agent][mcp][workflow][mlops8]" )
{
    registerNoopOperator();
    registerGatedNoopOperator();
    // Queued lifecycle delivery needs a QCoreApplication (event queue).
    int appArgc = 1;
    static char appArg0[] = "test_mcp_server";
    static char *appArgv[] = { appArg0, nullptr };
    if ( !QCoreApplication::instance() )
        new QCoreApplication( appArgc, appArgv );
    TestMcpServer server;
    CheckpointEnvGuard checkpointGuard;
    QTemporaryDir storeDir;

    SECTION( "a rejected pipeline records nothing (#1448)" )
    {
        const QString dbPath = storeDir.filePath( QStringLiteral( "orphan.db" ) );
        QVariantMap args;
        // A valid JSON OBJECT with no steps passes the document parse and
        // the recording prepare, then fails the submission gate — on the
        // old enable-before-submit order this is what left an orphan
        // experiment row behind.
        args[QStringLiteral( "pipeline" )] = QStringLiteral( "{\"id\": \"orphan_pipeline\"}" );
        args[QStringLiteral( "experiment_db" )] = dbPath;
        args[QStringLiteral( "experiment_id" )] =
            QStringLiteral( "aaaaaaaa-0000-4000-8000-0000000m1101" );
        bool threw = false;
        try
        {
            server.testRunWorkflow( args );
        }
        catch ( const std::runtime_error &e )
        {
            threw = true;
            CHECK( QString::fromUtf8( e.what() ).contains( QStringLiteral( "pipeline rejected" ) ) );
        }
        REQUIRE( threw );
        // prepare() is side-effect free: no experiment db file, no row, no
        // orphan monitor binding (#1448: the old enable-before-submit order
        // created both). The tracked-persist inside startTrackedPipelineJson
        // may still leave a workflow-plane checkpoint before its TaskCenter
        // submission fails — pre-existing master behavior, not the recording
        // plane this gate owns.
        CHECK( !QFile::exists( dbPath ) );
    }

    SECTION( "a commit-stage refusal rolls the dispatched pipeline back (#1469 review)" )
    {
        // Garbage bytes pass prepare()'s writability probe (a plain
        // ReadWrite open succeeds on any writable file) but make the
        // enable() COMMIT fail when sqlite rejects the file — a recording
        // failure that can only surface AFTER the pipeline was dispatched.
        QFile garbage( storeDir.filePath( QStringLiteral( "corrupt.db" ) ) );
        REQUIRE( garbage.open( QIODevice::WriteOnly ) );
        garbage.write( "this is not a sqlite database file" );
        garbage.close();

        QVariantMap args;
        args[QStringLiteral( "pipeline" )] = QStringLiteral( R"({
            "id": "handshake_rollback",
            "steps": [
                {"id": "s1", "title": "gated", "operator": "rs:mcp_gated_noop", "params": {}}
            ]
        })" );
        args[QStringLiteral( "experiment_db" )] = garbage.fileName();
        args[QStringLiteral( "experiment_id" )] =
            QStringLiteral( "aaaaaaaa-0000-4000-8000-0000000m1102" );

        bool threw = false;
        try
        {
            server.testRunWorkflow( args );
        }
        catch ( const std::runtime_error &e )
        {
            threw = true;
            CHECK( QString::fromUtf8( e.what() ).contains( QStringLiteral( "recording refused" ) ) );
            CHECK( QString::fromUtf8( e.what() ).contains( QStringLiteral( "rolled back" ) ) );
        }
        REQUIRE( threw );
        // The pipeline WAS dispatched: its tracked checkpoint exists while
        // the gated step is still RUNNING (the refusal happened mid-run,
        // which is exactly the window the old order could not handle).
        REQUIRE( checkpointGuard.checkpointCount() >= 1 );
        // Release the gate AFTER the refusal (cancel was already requested
        // inside the handler): the compensated run must reach a durable
        // terminal Canceled state — no unrecorded execution keeps running.
        GatedNoopOperator::releaseGate().release();
        REQUIRE( checkpointGuard.waitDurableTerminal( QStringLiteral( "handshake_rollback" ),
                                                      QStringLiteral( "Canceled" ) ) );
    }

    SECTION( "a prepare-stage refusal dispatches nothing" )
    {
        // First: one successful recorded run binds the monitor to db A.
        QVariantMap ok;
        ok[QStringLiteral( "pipeline" )] = QStringLiteral( R"({
            "id": "bound_run",
            "steps": [
                {"id": "s1", "title": "first", "operator": "rs:mcp_noop", "params": {}}
            ]
        })" );
        ok[QStringLiteral( "experiment_db" )] = storeDir.filePath( QStringLiteral( "a.db" ) );
        ok[QStringLiteral( "experiment_id" )] =
            QStringLiteral( "aaaaaaaa-0000-4000-8000-0000000m1103" );
        const QVariantMap submitted = server.testRunWorkflow( ok );
        REQUIRE( submitted.value( QStringLiteral( "pipeline_id" ) ).toLongLong() >= 0 );
        REQUIRE( !submitted.value( QStringLiteral( "experiment_run_id" ) ).toString().isEmpty() );
        // Second: recording into a DIFFERENT db must refuse at prepare(),
        // BEFORE any dispatch — the refused rebind must leave no tracked run.
        QVariantMap rebind = ok;
        // Distinct pipeline id: the original == 1 checkpoint-count assertion
        // was timing-dependent (on a fast host the bound_run completes and
        // the archive sweep leaves live + history copies = 2; pre-existing
        // deterministic failure at f72f0c117, A/B-verified against the
        // unfixed tree). Asserting "no checkpoint for the REFUSED id" pins
        // the actual contract with no timing dependence (R14-C FIX-9).
        rebind[QStringLiteral( "pipeline" )] = QStringLiteral( R"({
            "id": "rebind_refused_probe",
            "steps": [
                {"id": "s1", "title": "first", "operator": "rs:mcp_noop", "params": {}}
            ]
        })" );
        rebind[QStringLiteral( "experiment_db" )] =
            storeDir.filePath( QStringLiteral( "b.db" ) );
        bool threw = false;
        try
        {
            server.testRunWorkflow( rebind );
        }
        catch ( const std::runtime_error & )
        {
            threw = true;
        }
        REQUIRE( threw );
        CHECK( checkpointGuard.waitDurableTerminal( QStringLiteral( "bound_run" ),
                                                    QStringLiteral( "Completed" ) ) );
        for ( const QString &family : { QString(), QStringLiteral( "history" ) } )
        {
            const QDir dir( checkpointGuard.dir.filePath( family ) );
            for ( const QString &entry :
                  dir.entryList( QStringList{ QStringLiteral( "checkpoint_*.json" ) }, QDir::Files ) )
            {
                QFile f( dir.filePath( entry ) );
                if ( !f.open( QIODevice::ReadOnly ) )
                    continue;
                const QJsonDocument doc = QJsonDocument::fromJson( f.readAll() );
                f.close();
                CHECK( doc.object().value( QStringLiteral( "workflowId" ) ).toString()
                       != QStringLiteral( "rebind_refused_probe" ) );
            }
        }
        CHECK( !QFile::exists( storeDir.filePath( QStringLiteral( "b.db" ) ) ) );
    }
}

TEST_CASE( "McpServer bounded request maps keep the newest in-flight entry",
           "[agent][mcp][unit]" )
{
    // The cancel map's eviction must never remove the JUST-INSERTED entry:
    // past the 1024-entry bound an in-flight request would otherwise become
    // uncancellable (#1452). QHash's begin() is arbitrary bucket order, so
    // the invariant is only guaranteed by keeping the newest on purpose —
    // pinned here deterministically instead of probabilistically through
    // 1025 live tool calls.
    QHash<QString, long> cancelMap;
    for ( int i = 0; i < 2000; ++i )
    {
        insertBoundedKeepingNewest( cancelMap, QStringLiteral( "rpc-%1" ).arg( i ),
                                    static_cast<long>( i ), 1024 );
        // The invariant, checked at EVERY insert: bounded, and the newest
        // in-flight request is still cancellable.
        REQUIRE( cancelMap.size() <= 1024 );
        REQUIRE( cancelMap.contains( QStringLiteral( "rpc-%1" ).arg( i ) ) );
    }
    REQUIRE( cancelMap.size() == 1024 );

    // Degenerate limit: with one slot the eviction can only take the OLDER
    // key — deterministic whatever QHash's bucket order is.
    QHash<QString, long> single;
    insertBoundedKeepingNewest( single, QStringLiteral( "first" ), 1, 1 );
    REQUIRE( single.size() == 1 );
    insertBoundedKeepingNewest( single, QStringLiteral( "second" ), 2, 1 );
    REQUIRE( single.size() == 1 );
    CHECK( single.contains( QStringLiteral( "second" ) ) );
    CHECK( single.value( QStringLiteral( "second" ) ) == 2 );
    CHECK( !single.contains( QStringLiteral( "first" ) ) );

    // The progress map rides the same rule with a different key/value type.
    QHash<long, long> progressMap;
    for ( long i = 0; i < 300; ++i )
    {
        insertBoundedKeepingNewest( progressMap, i, i * 2, 256 );
        REQUIRE( progressMap.size() <= 256 );
        REQUIRE( progressMap.contains( i ) );
    }
    REQUIRE( progressMap.size() == 256 );
    CHECK( progressMap.value( 299 ) == 598 );
}

TEST_CASE( "McpServer run_workflow rejects malformed pipelines", "[agent][mcp][workflow]" )
{
    TestMcpServer server;
    // Rejections persist nothing: prove no checkpoint (and no lock file)
    // leaks into the checkpoint family, session-scoped for this case.
    CheckpointEnvGuard checkpointGuard;

    QVariantMap args;
    args[QStringLiteral( "pipeline" )] = QStringLiteral( "{not json" );
    bool threw = false;
    try
    {
        server.testRunWorkflow( args );
    }
    catch ( const std::runtime_error &e )
    {
        threw = true;
        CHECK( QString::fromUtf8( e.what() ).contains( QStringLiteral( "pipeline rejected" ) ) );
    }
    CHECK( threw );

    QVariantMap missing;
    bool threwMissing = false;
    try
    {
        server.testRunWorkflow( missing );
    }
    catch ( const std::runtime_error &e )
    {
        threwMissing = true;
        CHECK( QString::fromUtf8( e.what() ).contains( QStringLiteral( "pipeline" ) ) );
    }
    CHECK( threwMissing );

    // Neither the malformed document nor the missing parameter left a run
    // behind: a rejection must not fabricate persistent state.
    REQUIRE( checkpointGuard.checkpointCount() == 0 );
}

TEST_CASE( "McpServer run_workflow survives a deeply-nested pipeline depth bomb (#1154)",
           "[agent][mcp][workflow][robustness]" )
{
    registerNoopOperator();
    TestMcpServer server;
    CheckpointEnvGuard checkpointGuard;

    // ~1000 nested arrays: past jsoncpp's useful recursion bound. The pre-fix
    // default reader crashed the process (SIGSEGV on MSVC at depth ~866,
    // escaping Json::LogicError -> terminate on GCC); the hardened reader
    // must refuse it as a plain malformed pipeline and leave the server alive
    // for the next request.
    QString depthBomb;
    for ( int i = 0; i < 1000; ++i )
        depthBomb += QLatin1Char( '[' );
    depthBomb += QStringLiteral( "1" );
    for ( int i = 0; i < 1000; ++i )
        depthBomb += QLatin1Char( ']' );

    QVariantMap args;
    args[QStringLiteral( "pipeline" )] = depthBomb;
    bool threw = false;
    try
    {
        server.testRunWorkflow( args );
    }
    catch ( const std::runtime_error &e )
    {
        threw = true;
        CHECK( QString::fromUtf8( e.what() ).contains( QStringLiteral( "pipeline rejected" ) ) );
    }
    REQUIRE( threw );

    // The server is still alive: a well-formed pipeline is accepted.
    QVariantMap okArgs;
    okArgs[QStringLiteral( "pipeline" )] = QStringLiteral( R"({
        "id": "after_depth_bomb",
        "name": "noop",
        "steps": [{"id": "s1", "title": "only", "operator": "rs:mcp_noop", "params": {}}]
    })" );
    const QVariantMap submitted = server.testRunWorkflow( okArgs );
    CHECK( submitted.value( QStringLiteral( "pipeline_id" ) ).toLongLong() >= 0 );
    // The accepted control run landed in the session-scoped family.
    CHECK( checkpointGuard.checkpointCount() == 1 );
    // Drain the control run to its LAST DURABLE STATE before the test ends
    // (see waitDurableTerminal — an exit-time fold still in flight races
    // process teardown). The test is about the depth bomb, not teardown.
    CHECK( checkpointGuard.waitDurableTerminal( QStringLiteral( "after_depth_bomb" ),
                                                QStringLiteral( "Completed" ) ) );
}

TEST_CASE( "McpServer enforces the SICNU_MCP_WORKSPACE sandbox on every execution entry point", "[agent][mcp][sandbox]" )
{
    registerNoopOperator();
    TestMcpServer server;

    // tools/call is refused with -32002 before the handshake, so the sandbox
    // sections below must drive an initialized server.
    QVariantMap initReq;
    initReq[QStringLiteral( "id" )] = 1;
    initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
    initReq[QStringLiteral( "params" )] = QVariantMap();
    server.testHandleRequest( initReq );
    REQUIRE( server.lastResponseResult.contains( QStringLiteral( "protocolVersion" ) ) );

    // Save/restore the process env so other test cases are unaffected.
    const QString savedWorkspace = qEnvironmentVariable( "SICNU_MCP_WORKSPACE" );
    struct EnvGuard {
        QString saved;
        ~EnvGuard()
        {
            if ( saved.isEmpty() )
                qunsetenv( "SICNU_MCP_WORKSPACE" );
            else
                qputenv( "SICNU_MCP_WORKSPACE", saved.toUtf8() );
        }
    } envGuard{ savedWorkspace };

    QTemporaryDir workspace;
    QTemporaryDir outside;
    CheckpointEnvGuard checkpointGuard;
    REQUIRE( qputenv( "SICNU_MCP_WORKSPACE", workspace.path().toUtf8() ) );

    SECTION( "run_workflow rejects a JSON-text pipeline whose step param is outside" )
    {
        QVariantMap args;
        args[QStringLiteral( "pipeline" )] = QStringLiteral(
            "{\"id\":\"p1\",\"steps\":[{\"id\":\"s1\",\"operator\":\"rs:mcp_noop\","
            "\"params\":{\"output\":\"%1\"}}]}" )
            .arg( outside.filePath( QStringLiteral( "out.tif" ) ) );
        try
        {
            server.testRunWorkflow( args );
            FAIL( "expected PATH_OUTSIDE_WORKSPACE rejection" );
        }
        catch ( const std::runtime_error &e )
        {
            REQUIRE( QString::fromStdString( e.what() )
                         .contains( QStringLiteral( "Path outside SICNU_MCP_WORKSPACE" ) ) );
        }
    }

    SECTION( "run_workflow rejects an out-of-workspace path in a map pipeline" )
    {
        QVariantList steps;
        QVariantMap step;
        step[QStringLiteral( "id" )] = QStringLiteral( "s1" );
        step[QStringLiteral( "operator" )] = QStringLiteral( "rs:mcp_noop" );
        QVariantMap params;
        params[QStringLiteral( "output" )] = outside.filePath( QStringLiteral( "out.tif" ) );
        step[QStringLiteral( "params" )] = params;
        steps.append( step );
        QVariantMap pipeline;
        pipeline[QStringLiteral( "id" )] = QStringLiteral( "p1" );
        pipeline[QStringLiteral( "steps" )] = steps;
        QVariantMap args;
        args[QStringLiteral( "pipeline" )] = pipeline;
        try
        {
            server.testRunWorkflow( args );
            FAIL( "expected PATH_OUTSIDE_WORKSPACE rejection" );
        }
        catch ( const std::runtime_error &e )
        {
            REQUIRE( QString::fromStdString( e.what() )
                         .contains( QStringLiteral( "Path outside SICNU_MCP_WORKSPACE" ) ) );
        }
    }

    SECTION( "run_workflow still accepts in-workspace and relative paths" )
    {
        QVariantList steps;
        QVariantMap step;
        step[QStringLiteral( "id" )] = QStringLiteral( "s1" );
        step[QStringLiteral( "operator" )] = QStringLiteral( "rs:mcp_noop" );
        QVariantMap params;
        params[QStringLiteral( "output" )] = workspace.filePath( QStringLiteral( "out.tif" ) );
        params[QStringLiteral( "scratch" )] = QStringLiteral( "relative/scratch.tif" );
        step[QStringLiteral( "params" )] = params;
        steps.append( step );
        QVariantMap pipeline;
        pipeline[QStringLiteral( "id" )] = QStringLiteral( "p1" );
        pipeline[QStringLiteral( "steps" )] = steps;
        QVariantMap args;
        args[QStringLiteral( "pipeline" )] = pipeline;
        const QVariantMap submitted = server.testRunWorkflow( args );
        REQUIRE( submitted.value( QStringLiteral( "pipeline_id" ) ).toLongLong() >= 0 );
        CHECK( checkpointGuard.waitDurableTerminal( QStringLiteral( "p1" ), QStringLiteral( "Completed" ) ) );
    }

    SECTION( "preflight_algorithm rejects paths outside before algorithm resolution" )
    {
        try
        {
            server.testPreflightAlgorithm( "rs:no_such_algorithm",
                                           { { QStringLiteral( "input" ), outside.filePath( QStringLiteral( "probe.tif" ) ) } } );
            FAIL( "expected PATH_OUTSIDE_WORKSPACE rejection" );
        }
        catch ( const std::runtime_error &e )
        {
            // The sandbox must run BEFORE algorithm resolution: the error is
            // the containment denial, not "Algorithm not found".
            REQUIRE( QString::fromStdString( e.what() )
                         .contains( QStringLiteral( "Path outside SICNU_MCP_WORKSPACE" ) ) );
        }
    }

    SECTION( "data-platform tools reject an out-of-workspace database path (#1033)" )
    {
        const QString rogueDb = outside.filePath( QStringLiteral( "rogue_dataset.db" ) );
        QVariantMap arguments;
        arguments[QStringLiteral( "dataset_db" )] = rogueDb;
        QVariantMap callReq;
        callReq[QStringLiteral( "id" )] = 900;
        callReq[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
        QVariantMap callParams;
        callParams[QStringLiteral( "name" )] = QStringLiteral( "dataset:list" );
        callParams[QStringLiteral( "arguments" )] = arguments;
        callReq[QStringLiteral( "params" )] = callParams;

        server.testHandleRequest( callReq );
        CHECK( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( server.lastResponseResult.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "PATH_OUTSIDE_WORKSPACE" ) );
        // Containment runs BEFORE the store opens: no SQLite file appeared.
        CHECK_FALSE( QFile::exists( rogueDb ) );
    }

    SECTION( "data-platform tools still accept an in-workspace database path (#1033)" )
    {
        QVariantMap arguments;
        arguments[QStringLiteral( "dataset_db" )] = workspace.filePath( QStringLiteral( "ok_dataset.db" ) );
        QVariantMap callReq;
        callReq[QStringLiteral( "id" )] = 901;
        callReq[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
        QVariantMap callParams;
        callParams[QStringLiteral( "name" )] = QStringLiteral( "dataset:list" );
        callParams[QStringLiteral( "arguments" )] = arguments;
        callReq[QStringLiteral( "params" )] = callParams;

        server.testHandleRequest( callReq );
        CHECK_FALSE( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( QFile::exists( workspace.filePath( QStringLiteral( "ok_dataset.db" ) ) ) );
    }

    SECTION( "run_workflow rejects an out-of-workspace recording database (#1033)" )
    {
        const QString validPipeline =
            QStringLiteral( R"({"id":"p1","steps":[{"id":"s1","operator":"rs:mcp_noop","params":{}}]})" );
        for ( const QString &key : { QStringLiteral( "experiment_db" ), QStringLiteral( "dataset_db" ) } )
        {
            const QString rogueDb = outside.filePath( key + QStringLiteral( ".db" ) );
            QVariantMap args;
            args[QStringLiteral( "pipeline" )] = validPipeline;
            args[key] = rogueDb;
            try
            {
                server.testRunWorkflow( args );
                FAIL( "expected PATH_OUTSIDE_WORKSPACE rejection" );
            }
            catch ( const std::runtime_error &e )
            {
                REQUIRE( QString::fromStdString( e.what() )
                             .contains( QStringLiteral( "Path outside SICNU_MCP_WORKSPACE" ) ) );
            }
            // The containment gate runs BEFORE enable(): no store was opened.
            CHECK_FALSE( QFile::exists( rogueDb ) );
        }
    }

    SECTION( "run_workflow still accepts an in-workspace recording database (#1033)" )
    {
        QVariantMap args;
        args[QStringLiteral( "pipeline" )] = QStringLiteral(
            R"({"id":"p1","steps":[{"id":"s1","operator":"rs:mcp_noop","params":{}}]})" );
        args[QStringLiteral( "experiment_db" )] = workspace.filePath( QStringLiteral( "ok_exp.db" ) );
        args[QStringLiteral( "experiment_id" )] =
            QStringLiteral( "aaaaaaaa-0000-4000-8000-0000000m1033" );
        const QVariantMap submitted = server.testRunWorkflow( args );
        CHECK( submitted.value( QStringLiteral( "pipeline_id" ) ).toLongLong() >= 0 );
        CHECK( checkpointGuard.waitDurableTerminal( QStringLiteral( "p1" ), QStringLiteral( "Completed" ) ) );
    }
}

namespace
{
/// Saves/restores SICNU_MCP_WORKSPACE, SICNU_MCP_ALLOW_REMOTE, HOME and the
/// CWD around the default-deny sandbox tests (review P1-1..P1-3).
struct SandboxEnvGuard
{
    QByteArray workspace = qgetenv( "SICNU_MCP_WORKSPACE" );
    bool hadWorkspace = qEnvironmentVariableIsSet( "SICNU_MCP_WORKSPACE" );
    QByteArray remote = qgetenv( "SICNU_MCP_ALLOW_REMOTE" );
    bool hadRemote = qEnvironmentVariableIsSet( "SICNU_MCP_ALLOW_REMOTE" );
    QByteArray relativeDeny = qgetenv( "SICNU_MCP_RELATIVE_DENY" );
    bool hadRelativeDeny = qEnvironmentVariableIsSet( "SICNU_MCP_RELATIVE_DENY" );
    QByteArray home = qgetenv( "HOME" );
    QString cwd = QDir::currentPath();
    ~SandboxEnvGuard()
    {
        QDir::setCurrent( cwd );
        if ( hadWorkspace ) qputenv( "SICNU_MCP_WORKSPACE", workspace ); else qunsetenv( "SICNU_MCP_WORKSPACE" );
        if ( hadRemote ) qputenv( "SICNU_MCP_ALLOW_REMOTE", remote ); else qunsetenv( "SICNU_MCP_ALLOW_REMOTE" );
        if ( hadRelativeDeny ) qputenv( "SICNU_MCP_RELATIVE_DENY", relativeDeny ); else qunsetenv( "SICNU_MCP_RELATIVE_DENY" );
        qputenv( "HOME", home );
    }
};

QString writeFile( const QString &path, const QByteArray &bytes )
{
    QDir().mkpath( QFileInfo( path ).absolutePath() );
    QFile file( path );
    if ( !file.open( QIODevice::WriteOnly ) )
        return QString();
    file.write( bytes );
    return path;
}

QVariantMap callTool( TestMcpServer &server, int id, const QString &name, const QVariantMap &arguments )
{
    QVariantMap callParams;
    callParams[QStringLiteral( "name" )] = name;
    callParams[QStringLiteral( "arguments" )] = arguments;
    QVariantMap req;
    req[QStringLiteral( "id" )] = id;
    req[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
    req[QStringLiteral( "params" )] = callParams;
    server.testHandleRequest( req );
    return server.lastResponseResult;
}

QString toolText( const QVariantMap &result )
{
    return result.value( QStringLiteral( "content" ) ).toList().value( 0 ).toMap()
        .value( QStringLiteral( "text" ) ).toString();
}

void initializeServer( TestMcpServer &server )
{
    QVariantMap initReq;
    initReq[QStringLiteral( "id" )] = 1;
    initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
    initReq[QStringLiteral( "params" )] = QVariantMap();
    server.testHandleRequest( initReq );
}
} // namespace

TEST_CASE( "MCP sandbox is default-deny when SICNU_MCP_WORKSPACE is unset", "[agent][mcp][sandbox][security]" )
{
    const SandboxEnvGuard guard;
    qunsetenv( "SICNU_MCP_WORKSPACE" );
    qunsetenv( "SICNU_MCP_ALLOW_REMOTE" );

    QTemporaryDir project;
    QTemporaryDir outside;
    REQUIRE( project.isValid() );
    REQUIRE( outside.isValid() );
    const QString secret = writeFile( outside.filePath( QStringLiteral( "id_rsa" ) ), "PRIVATE KEY\n" );
    const QString inside = writeFile( project.filePath( QStringLiteral( "notes.txt" ) ), "project notes\n" );
    REQUIRE( !secret.isEmpty() );
    REQUIRE( !inside.isEmpty() );
    REQUIRE( QDir::setCurrent( project.path() ) );

    namespace containment = sicnu::agent::tool_catalog::containment;
    CHECK( containment::effectiveMcpWorkspaceRoot() == QDir( project.path() ).canonicalPath() );

    TestMcpServer server;
    initializeServer( server );

    SECTION( "artifact_read refuses files outside the default workspace" )
    {
        const QVariantMap result = callTool( server, 10, QStringLiteral( "artifact_read" ),
                                             { { QStringLiteral( "path" ), secret } } );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( toolText( result ).contains( QStringLiteral( "rejected" ) ) );
        CHECK_FALSE( toolText( result ).contains( QStringLiteral( "PRIVATE KEY" ) ) );
    }

    SECTION( "artifact_read still serves files inside the default workspace" )
    {
        const QVariantMap result = callTool( server, 11, QStringLiteral( "artifact_read" ),
                                             { { QStringLiteral( "path" ), QStringLiteral( "notes.txt" ) } } );
        CHECK_FALSE( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( toolText( result ).contains( QStringLiteral( "project notes" ) ) );
    }

    SECTION( "artifact_read paging terminates at EOF (no infinite next page)" )
    {
        const QString bin =
            writeFile( project.filePath( QStringLiteral( "page.bin" ) ), "0123456789" );
        REQUIRE( !bin.isEmpty() );

        // Walk every page with a small length: the loop must TERMINATE. Each
        // response's next_offset (when present) strictly advances, and the
        // page that consumes the last byte reports truncated=false with NO
        // next_offset (#1452: offset==sizeBytes must not re-prompt a page).
        qint64 offset = 0;
        int pages = 0;
        while ( true )
        {
            const QVariantMap result = callTool(
                server, 100 + pages, QStringLiteral( "artifact_read" ),
                { { QStringLiteral( "path" ), QStringLiteral( "page.bin" ) },
                  { QStringLiteral( "offset" ), offset },
                  { QStringLiteral( "length" ), 3 } } );
            REQUIRE_FALSE( result.value( QStringLiteral( "isError" ) ).toBool() );
            const QVariantMap page = QJsonDocument::fromJson( toolText( result ).toUtf8() )
                                          .object()
                                          .toVariantMap();
            ++pages;
            // 10 bytes at 3 per page: 4 pages are enough; more = a spin.
            REQUIRE( pages <= 4 );
            if ( !page.value( QStringLiteral( "truncated" ) ).toBool() )
            {
                CHECK( !page.contains( QStringLiteral( "next_offset" ) ) );
                break;
            }
            const qint64 next = page.value( QStringLiteral( "next_offset" ) ).toLongLong();
            REQUIRE( next > offset );
            offset = next;
        }
        REQUIRE( pages == 4 );

        // The EOF follow-up (offset == sizeBytes) is a clean EMPTY page:
        // length 0, truncated false, no next_offset — a paging client that
        // asks once more cannot be told to ask again forever.
        const QVariantMap eofResult = callTool(
            server, 200, QStringLiteral( "artifact_read" ),
            { { QStringLiteral( "path" ), QStringLiteral( "page.bin" ) },
              { QStringLiteral( "offset" ), 10 },
              { QStringLiteral( "length" ), 3 } } );
        REQUIRE_FALSE( eofResult.value( QStringLiteral( "isError" ) ).toBool() );
        const QVariantMap eofPage = QJsonDocument::fromJson( toolText( eofResult ).toUtf8() )
                                         .object()
                                         .toVariantMap();
        CHECK( eofPage.value( QStringLiteral( "length" ) ).toInt() == 0 );
        CHECK_FALSE( eofPage.value( QStringLiteral( "truncated" ) ).toBool() );
        CHECK( !eofPage.contains( QStringLiteral( "next_offset" ) ) );
    }

    SECTION( "artifact_read pages agree on the digest and a rewrite invalidates it" )
    {
        // F-S-agent-04-01 (#2163): pages reuse a whole-file digest cached by
        // (path,size,mtime) instead of re-reading the file per page. Two pages
        // must report the same digest, and a same-size rewrite with a newer
        // mtime must never be served the stale one.
        const QString path = project.filePath( QStringLiteral( "digest.bin" ) );
        const QString created = writeFile( path, "abcdef" );
        REQUIRE( !created.isEmpty() );

        const auto readPage = [&]( int id, qint64 offset ) {
            const QVariantMap result = callTool(
                server, id, QStringLiteral( "artifact_read" ),
                { { QStringLiteral( "path" ), QStringLiteral( "digest.bin" ) },
                  { QStringLiteral( "offset" ), offset },
                  { QStringLiteral( "length" ), 3 } } );
            REQUIRE_FALSE( result.value( QStringLiteral( "isError" ) ).toBool() );
            return QJsonDocument::fromJson( toolText( result ).toUtf8() )
                .object()
                .toVariantMap();
        };
        const QVariantMap firstPage = readPage( 300, 0 );
        const QVariantMap secondPage = readPage( 301, 3 );
        const QString digest = firstPage.value( QStringLiteral( "sha256" ) ).toString();
        REQUIRE( digest.size() == 64 );
        CHECK( secondPage.value( QStringLiteral( "sha256" ) ).toString() == digest );

        // Same size, different bytes, mtime bumped past the cache key.
        const QString rewritten = writeFile( path, "ABCDEF" );
        REQUIRE( !rewritten.isEmpty() );
        {
            QFile stamp( path );
            REQUIRE( stamp.open( QIODevice::ReadWrite ) );
            REQUIRE( stamp.setFileTime( QDateTime::currentDateTime().addSecs( 5 ),
                                        QFileDevice::FileModificationTime ) );
        }
        const QVariantMap afterRewrite = readPage( 302, 0 );
        const QByteArray expected =
            QCryptographicHash::hash( QByteArray( "ABCDEF" ), QCryptographicHash::Sha256 ).toHex();
        CHECK( afterRewrite.value( QStringLiteral( "sha256" ) ).toString()
               == QString::fromLatin1( expected ) );
        CHECK( afterRewrite.value( QStringLiteral( "sha256" ) ).toString() != digest );
    }

    SECTION( "execution entry points reject outside paths without any configuration" )
    {
        try
        {
            server.testPreflightAlgorithm( "rs:no_such_algorithm",
                                           { { QStringLiteral( "input" ), secret } } );
            FAIL( "expected PATH_OUTSIDE_WORKSPACE rejection" );
        }
        catch ( const std::runtime_error &e )
        {
            CHECK( QString::fromStdString( e.what() ).contains( QStringLiteral( "Path outside" ) ) );
        }
    }

    SECTION( "remote references stay default-deny with no workspace configured" )
    {
        try
        {
            server.testPreflightAlgorithm( "rs:no_such_algorithm",
                                           { { QStringLiteral( "input" ),
                                               QStringLiteral( "https://169.254.169.254/latest/meta-data" ) } } );
            FAIL( "expected remote reference rejection" );
        }
        catch ( const std::runtime_error &e )
        {
            CHECK( QString::fromStdString( e.what() ).contains( QStringLiteral( "SICNU_MCP_ALLOW_REMOTE" ) ) );
        }
    }
}

TEST_CASE( "MCP default workspace avoids / and $HOME", "[agent][mcp][sandbox][security]" )
{
    const SandboxEnvGuard guard;
    qunsetenv( "SICNU_MCP_WORKSPACE" );
    QTemporaryDir fakeHome;
    REQUIRE( fakeHome.isValid() );
    qputenv( "HOME", fakeHome.path().toUtf8() );
    namespace containment = sicnu::agent::tool_catalog::containment;
    const QString expected = QDir( fakeHome.path() ).filePath( QStringLiteral( ".exp-rs/workspace" ) );

    SECTION( "CWD == HOME" )
    {
#ifdef Q_OS_WIN
        // QDir::homePath() on Windows uses GetUserProfileDirectory — neither
        // HOME nor USERPROFILE env overrides reach it, so the fake-home
        // premise of this section cannot hold here.
        SKIP( "QDir::homePath() ignores HOME/USERPROFILE on Windows" );
#endif
        REQUIRE( QDir::setCurrent( fakeHome.path() ) );
        const QString root = containment::effectiveMcpWorkspaceRoot();
        CHECK( root == QDir( expected ).canonicalPath() );
        CHECK( QFileInfo( root ).isDir() );
    }
    SECTION( "CWD == filesystem root" )
    {
#ifdef Q_OS_WIN
        SKIP( "QDir::homePath() ignores HOME/USERPROFILE on Windows" );
#endif
        REQUIRE( QDir::setCurrent( QDir::rootPath() ) );
        // Resolve first: the fallback directory is created on demand, so its
        // canonical path only exists after effectiveMcpWorkspaceRoot() ran.
        const QString root = containment::effectiveMcpWorkspaceRoot();
        CHECK( root == QDir( expected ).canonicalPath() );
        CHECK( QFileInfo( root ).isDir() );
    }
    SECTION( "an explicit SICNU_MCP_WORKSPACE always wins" )
    {
        qputenv( "SICNU_MCP_WORKSPACE", "/" );
        REQUIRE( QDir::setCurrent( fakeHome.path() ) );
        CHECK( containment::effectiveMcpWorkspaceRoot() == QStringLiteral( "/" ) );
    }
}

TEST_CASE( "MCP installWorkspaceSandbox publishes the root and anchors relative paths", "[agent][mcp][sandbox][security]" )
{
    const SandboxEnvGuard guard;
    QTemporaryDir launchDir;
    QTemporaryDir workspace;
    REQUIRE( launchDir.isValid() );
    REQUIRE( workspace.isValid() );

    SECTION( "unset variable: the launch directory becomes the published workspace" )
    {
        qunsetenv( "SICNU_MCP_WORKSPACE" );
        REQUIRE( QDir::setCurrent( launchDir.path() ) );
        const QString installed = McpServer::installWorkspaceSandbox();
        CHECK( installed == QDir( launchDir.path() ).canonicalPath() );
        CHECK( qEnvironmentVariable( "SICNU_MCP_WORKSPACE" ) == installed );
    }

    SECTION( "explicit workspace != CWD: relative paths open where they were validated (P1-2)" )
    {
        // Same relative name exists in both places; only the workspace copy
        // may ever be opened.
        writeFile( launchDir.filePath( QStringLiteral( "Documents/secret.tif" ) ), "cwd-copy" );
        writeFile( workspace.filePath( QStringLiteral( "Documents/secret.tif" ) ), "workspace-copy" );
        qputenv( "SICNU_MCP_WORKSPACE", workspace.path().toUtf8() );
        REQUIRE( QDir::setCurrent( launchDir.path() ) );
        McpServer::installWorkspaceSandbox();
        CHECK( QDir::current().canonicalPath() == QDir( workspace.path() ).canonicalPath() );
        CHECK_FALSE( qEnvironmentVariableIsSet( "SICNU_MCP_RELATIVE_DENY" ) );
        QFile opened( QStringLiteral( "Documents/secret.tif" ) );
        REQUIRE( opened.open( QIODevice::ReadOnly ) );
        CHECK( opened.readAll() == QByteArray( "workspace-copy" ) );
    }
}


#ifdef Q_OS_WIN
TEST_CASE( "MCP Windows Unicode workspace survives repeated publication", "[agent][mcp][sandbox][security][windows][unicode]" )
{
    namespace containment = sicnu::agent::tool_catalog::containment;
    const QString childBase = qEnvironmentVariable( "SICNU_TEST_MCP_UNICODE_BASE" );
    const QString suffix = QStringLiteral( "/\u79bb\u7ebf NDVI \u0416/workspace" );
    // TE-08-F06: enter the child branch ONLY when spawned by this test's parent
    // (explicit sentinel), never merely because a developer pre-exported
    // SICNU_TEST_MCP_UNICODE_BASE in their shell.
    if ( qEnvironmentVariable( "SICNU_TEST_MCP_UNICODE_CHILD" ) != QLatin1String( "1" ) )
    {
        // QProcess builds a UTF-16 CreateProcessW environment block. Do not
        // use qputenv(UTF-8) to seed this regression: that hides the bug.
        QTemporaryDir root;
        REQUIRE( root.isValid() );
        const QString workspace = root.path() + suffix;
        REQUIRE( QDir().mkpath( workspace ) );
        REQUIRE_FALSE( writeFile( workspace + "/inside.txt", "inside-marker" ).isEmpty() );
        REQUIRE_FALSE( writeFile( workspace + "-sibling/secret.txt", "sibling-secret" ).isEmpty() );
        REQUIRE_FALSE( writeFile( root.filePath( "outside/secret.txt" ), "outside-secret" ).isEmpty() );
        auto environment = QProcessEnvironment::systemEnvironment();
        environment.insert( QStringLiteral( "SICNU_MCP_WORKSPACE" ), workspace );
        environment.insert( QStringLiteral( "SICNU_TEST_MCP_UNICODE_BASE" ), root.path() );
        environment.insert( QStringLiteral( "SICNU_TEST_MCP_UNICODE_CHILD" ), QStringLiteral( "1" ) );
        environment.remove( QStringLiteral( "SICNU_MCP_ALLOW_REMOTE" ) );

        // This binary does not require an application instance, so obtain
        // its native executable path without applicationFilePath().
        std::wstring executable( 32768, L'\0' );
        const DWORD length = GetModuleFileNameW( nullptr, executable.data(),
                                                 static_cast<DWORD>( executable.size() ) );
        REQUIRE( length > 0 );
        REQUIRE( length < executable.size() );
        executable.resize( length );
        QProcess child;
        child.setProcessEnvironment( environment );
        child.setWorkingDirectory( root.path() );
        child.setProcessChannelMode( QProcess::MergedChannels );
        child.start( QString::fromStdWString( executable ),
                     { "MCP Windows Unicode workspace survives repeated publication", "--reporter", "compact" } );
        REQUIRE( child.waitForStarted( 5000 ) );
        const bool finished = child.waitForFinished( 30000 );
        if ( !finished )
        {
            child.kill();
            child.waitForFinished( 5000 );
        }
        INFO( child.readAll().toStdString() );
        REQUIRE( finished );
        REQUIRE( child.exitStatus() == QProcess::NormalExit );
        REQUIRE( child.exitCode() == 0 );
        return;
    }

    // The first call mirrors main(), the second mirrors McpServer::start().
    // Check both Qt and the native-wide downstream path-policy boundary.
    const QString workspace = childBase + suffix;
    const QString canonical = containment::canonicalWorkspaceRoot( workspace );
    REQUIRE_FALSE( canonical.isEmpty() );
    REQUIRE( qEnvironmentVariable( "SICNU_MCP_WORKSPACE" ) == workspace );
    for ( int installation = 0; installation < 2; ++installation )
    {
        CHECK( McpServer::installWorkspaceSandbox() == canonical );
        CHECK( qEnvironmentVariable( "SICNU_MCP_WORKSPACE" ) == canonical );
        CHECK( QString::fromStdString( sicnu::portable::envUtf8( "SICNU_MCP_WORKSPACE" ) ) == canonical );
        CHECK( QDir::current().canonicalPath() == canonical );
    }

    TestMcpServer server;
    initializeServer( server );
    int id = 20;
    for ( const QString &inside : { workspace + "/inside.txt", QStringLiteral( "inside.txt" ) } )
    {
        const QVariantMap result = callTool( server, ++id, QStringLiteral( "artifact_read" ),
                                             { { QStringLiteral( "path" ), inside } } );
        CHECK_FALSE( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( toolText( result ).contains( QStringLiteral( "inside-marker" ) ) );
    }
    for ( const QString &outside : { workspace + "-sibling/secret.txt",
                                      childBase + "/outside/secret.txt",
                                      QStringLiteral( "../workspace-sibling/secret.txt" ) } )
    {
        const QVariantMap result = callTool( server, ++id, QStringLiteral( "artifact_read" ),
                                             { { QStringLiteral( "path" ), outside } } );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( toolText( result ).contains( QStringLiteral( "Path outside SICNU_MCP_WORKSPACE" ) ) );
        CHECK_FALSE( toolText( result ).contains( QStringLiteral( "sibling-secret" ) ) );
        CHECK_FALSE( toolText( result ).contains( QStringLiteral( "outside-secret" ) ) );
    }
}
#endif

TEST_CASE( "MCP sandbox resolves symlinks through multiple missing directories (P1-3)", "[agent][mcp][sandbox][security]" )
{
    const SandboxEnvGuard guard;
    QTemporaryDir workspace;
    QTemporaryDir outside;
    REQUIRE( workspace.isValid() );
    REQUIRE( outside.isValid() );
    const QString link = workspace.filePath( QStringLiteral( "link" ) );
    if ( !QFile::link( outside.path(), link ) )
        SKIP( "symlinks unavailable on this filesystem" );
    if ( !QFileInfo( link ).isSymLink() )
        SKIP( "QFile::link succeeded but did not produce a real symlink "
              "(Windows .lnk shortcut fallback — symlink privilege unavailable)" );
    qputenv( "SICNU_MCP_WORKSPACE", workspace.path().toUtf8() );
    REQUIRE( QDir::setCurrent( workspace.path() ) );

    using sicnu::agent::tool_catalog::surfacePathOutsideWorkspace;
    // The review reproduction: one missing level was caught, two were not.
    CHECK( surfacePathOutsideWorkspace( link + QStringLiteral( "/file.tif" ), workspace.path() ) );
    CHECK( surfacePathOutsideWorkspace( link + QStringLiteral( "/newdir/file.tif" ), workspace.path() ) );
    CHECK( surfacePathOutsideWorkspace( link + QStringLiteral( "/a/b/c/file.tif" ), workspace.path() ) );
    CHECK( surfacePathOutsideWorkspace( QStringLiteral( "link/newdir/file.tif" ), workspace.path() ) );
    // ".." after a missing component cannot be resolved safely -> rejected.
    CHECK( surfacePathOutsideWorkspace( QStringLiteral( "sub/missing/../../x.tif" ), workspace.path() ) );
    // Dangling symlink: open(O_CREAT) would follow it outside.
    REQUIRE( QFile::link( outside.filePath( QStringLiteral( "not-yet" ) ),
                          workspace.filePath( QStringLiteral( "dangling" ) ) ) );
    CHECK( surfacePathOutsideWorkspace( QStringLiteral( "dangling" ), workspace.path() ) );
    // Legitimate deep outputs inside the workspace stay allowed.
    CHECK_FALSE( surfacePathOutsideWorkspace( workspace.filePath( QStringLiteral( "out/a/b/c.tif" ) ),
                                              workspace.path() ) );
    CHECK_FALSE( surfacePathOutsideWorkspace( QStringLiteral( "out/a/b/c.tif" ), workspace.path() ) );

    // And through the MCP gate itself.
    TestMcpServer server;
    try
    {
        server.testPreflightAlgorithm( "rs:no_such_algorithm",
                                       { { QStringLiteral( "output" ), QStringLiteral( "link/newdir/deeper/out.tif" ) } } );
        FAIL( "expected PATH_OUTSIDE_WORKSPACE rejection" );
    }
    catch ( const std::runtime_error &e )
    {
        CHECK( QString::fromStdString( e.what() ).contains( QStringLiteral( "Path outside" ) ) );
    }
}

#ifdef Q_OS_WIN
TEST_CASE( "MCP sandbox rejects junction escapes on Windows (P1-3 junction variant)",
           "[agent][mcp][sandbox][security]" )
{
    // Junctions (mklink /J) need no symlink privilege and ARE traversed by
    // the Win32 file APIs, but QFileInfo::isSymLink()/canonicalFilePath()
    // do not resolve them — the workspace escape must be caught by the
    // existing-prefix resolution resolving reparse points to the final path.
    const SandboxEnvGuard guard;
    QTemporaryDir workspace;
    QTemporaryDir outside;
    REQUIRE( workspace.isValid() );
    REQUIRE( outside.isValid() );
    writeFile( outside.filePath( QStringLiteral( "secret.txt" ) ), "top-secret\n" );

    const QString link = workspace.filePath( QStringLiteral( "link_j" ) );
    QProcess mklink;
    mklink.start( QStringLiteral( "cmd.exe" ),
                  { QStringLiteral( "/c" ), QStringLiteral( "mklink" ),
                    QStringLiteral( "/J" ), QDir::toNativeSeparators( link ),
                    QDir::toNativeSeparators( outside.path() ) } );
    mklink.waitForFinished();
    if ( mklink.exitCode() != 0 || !QFileInfo( link ).exists() )
        SKIP( QStringLiteral( "mklink /J unavailable: %1" )
                  .arg( QString::fromLocal8Bit( mklink.readAllStandardError()
                                                + mklink.readAllStandardOutput() ) )
                  .toUtf8()
                  .constData() );

    using sicnu::agent::tool_catalog::surfacePathOutsideWorkspace;
    // Existing file through the junction, the junction itself, and a
    // non-existing tail below it are all OUTSIDE the workspace.
    CHECK( surfacePathOutsideWorkspace( link + QStringLiteral( "/secret.txt" ),
                                        workspace.path() ) );
    CHECK( surfacePathOutsideWorkspace( link, workspace.path() ) );
    CHECK( surfacePathOutsideWorkspace( link + QStringLiteral( "/new/not-yet.tif" ),
                                        workspace.path() ) );

    // Positive controls: real children stay inside, and the root itself is
    // inside when spelled with different case or as an 8.3 short path.
    writeFile( workspace.filePath( QStringLiteral( "real/ok.tif" ) ), "ok\n" );
    CHECK_FALSE( surfacePathOutsideWorkspace( workspace.filePath( QStringLiteral( "real/ok.tif" ) ),
                                              workspace.path() ) );
    CHECK_FALSE( surfacePathOutsideWorkspace( workspace.path(), workspace.path() ) );
    const QString lowerRoot = workspace.path().toLower();
    if ( lowerRoot != workspace.path() )
        CHECK_FALSE( surfacePathOutsideWorkspace( lowerRoot, workspace.path() ) );
    QProcess forCmd;
    forCmd.start( QStringLiteral( "cmd.exe" ),
                  { QStringLiteral( "/c" ),
                    QStringLiteral( "for %I in (\"%1\") do @echo %~sI" )
                        .arg( QDir::toNativeSeparators( workspace.path() ) ) } );
    forCmd.waitForFinished();
    const QString shortRoot =
        QDir::fromNativeSeparators( QString::fromLocal8Bit( forCmd.readAllStandardOutput() ).trimmed() );
    if ( !shortRoot.isEmpty() && shortRoot.contains( QLatin1Char( '~' ) ) )
        CHECK_FALSE( surfacePathOutsideWorkspace( shortRoot, workspace.path() ) );

    // rmdir removes the junction itself (never recurse through it); the
    // outside fixture must survive.
    QProcess rmdir;
    rmdir.start( QStringLiteral( "cmd.exe" ),
                 { QStringLiteral( "/c" ), QStringLiteral( "rmdir" ),
                   QDir::toNativeSeparators( link ) } );
    rmdir.waitForFinished();
    CHECK( !QFileInfo( link ).exists() );
    CHECK( QFile::exists( outside.filePath( QStringLiteral( "secret.txt" ) ) ) );
}
#endif // Q_OS_WIN

TEST_CASE( "McpServer dispatches spatial: tools and lists them", "[agent][mcp][spatial]" )
{
    QTemporaryDir dir;
    const QString geojsonPath = createWorkflowGeoJson( dir.filePath( "points.geojson" ) );
    REQUIRE( !geojsonPath.isEmpty() );

    TestMcpServer server;
    QVariantMap initReq;
    initReq[QStringLiteral( "id" )] = 1;
    initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
    server.testHandleRequest( initReq );
    server.lastErrorId = QVariant();
    server.lastResponseId = QVariant();

    // tools/call dispatch: full JSON-RPC path for a spatial: tool.
    QVariantMap callReq;
    callReq[QStringLiteral( "id" )] = 42;
    callReq[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
    QVariantMap callParams;
    callParams[QStringLiteral( "name" )] = QStringLiteral( "spatial:vector_inspect" );
    QVariantMap toolArgs;
    toolArgs[QStringLiteral( "path" )] = geojsonPath;
    callParams[QStringLiteral( "arguments" )] = toolArgs;
    callReq[QStringLiteral( "params" )] = callParams;

    server.testHandleRequest( callReq );
    CHECK( server.lastResponseId.toInt() == 42 );
    CHECK_FALSE( server.lastErrorId.isValid() );
    const QVariantMap callResult = server.lastResponseResult;
    REQUIRE( callResult.contains( QStringLiteral( "content" ) ) );
    const QString payload = callResult.value( QStringLiteral( "content" ) )
                                .toList()
                                .first()
                                .toMap()
                                .value( QStringLiteral( "text" ) )
                                .toString();
    CHECK( payload.contains( QStringLiteral( "\"status\":" ) ) );
    CHECK( payload.contains( QStringLiteral( "featureCount" ) ) );
    CHECK( payload.contains( geojsonPath ) );

    // Missing required parameter surfaces a tool-level error with structured codes.
    QVariantMap badReq = callReq;
    badReq[QStringLiteral( "id" )] = 43;
    QVariantMap badParams;
    badParams[QStringLiteral( "name" )] = QStringLiteral( "spatial:vector_inspect" );
    badReq[QStringLiteral( "params" )] = badParams;
    server.lastErrorId = QVariant();
    server.lastResponseId = QVariant();
    server.testHandleRequest( badReq );
    // Execution failures are MCP tool results with isError:true (#620), not
    // JSON-RPC errors; structured codes ride along in the result object.
    CHECK( server.lastErrorId.isNull() );
    CHECK( server.lastResponseId.toInt() == 43 );
    CHECK( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
    const auto badContent = server.lastResponseResult.value( QStringLiteral( "content" ) ).toList();
    REQUIRE( badContent.size() == 1 );
    CHECK( badContent.first().toMap().value( QStringLiteral( "text" ) ).toString().contains( QStringLiteral( "path" ) ) );
    CHECK( server.lastResponseResult.value( QStringLiteral( "errorCode" ) ).toString() == QStringLiteral( "INVALID_PARAMETER" ) );
    CHECK( server.lastResponseResult.value( QStringLiteral( "errorCategory" ) ).toString() == QStringLiteral( "validation" ) );

    // Registered io: spatial tools (Foundation 5.0) share the io: namespace
    // with the io:inspect/io:doctor RSOperators; the probe tool must be
    // dispatchable, not an "Algorithm not found" fallthrough (#1056).
    const QString rasterPath = dir.filePath( QStringLiteral( "io_probe.tif" ) );
    {
        std::vector<std::vector<float>> bands( 1, std::vector<float>( 4, 1.0f ) );
        std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
        QString err;
        REQUIRE( writeGdalOutput( rasterPath, 2, 2, bands, gt, QString(), &err ) );
    }
    QVariantMap ioCallReq;
    ioCallReq[QStringLiteral( "id" )] = 45;
    ioCallReq[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
    QVariantMap ioParams;
    ioParams[QStringLiteral( "name" )] = QStringLiteral( "io:probe" );
    QVariantMap ioArgs;
    ioArgs[QStringLiteral( "path" )] = rasterPath;
    ioParams[QStringLiteral( "arguments" )] = ioArgs;
    ioCallReq[QStringLiteral( "params" )] = ioParams;
    server.lastErrorId = QVariant();
    server.lastResponseId = QVariant();
    server.testHandleRequest( ioCallReq );
    CHECK( server.lastResponseId.toInt() == 45 );
    CHECK_FALSE( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
    const QString ioPayload = server.lastResponseResult.value( QStringLiteral( "content" ) )
                                  .toList()
                                  .first()
                                  .toMap()
                                  .value( QStringLiteral( "text" ) )
                                  .toString();
    CHECK( ioPayload.contains( QStringLiteral( "GTiff" ) ) );

    // The shared namespace split must not hijack the io:inspect operator.
    QVariantMap inspectReq = ioCallReq;
    inspectReq[QStringLiteral( "id" )] = 46;
    QVariantMap inspectParams;
    inspectParams[QStringLiteral( "name" )] = QStringLiteral( "io:inspect" );
    inspectParams[QStringLiteral( "arguments" )] = ioArgs;
    inspectReq[QStringLiteral( "params" )] = inspectParams;
    server.lastErrorId = QVariant();
    server.lastResponseId = QVariant();
    server.testHandleRequest( inspectReq );
    CHECK( server.lastResponseId.toInt() == 46 );
    CHECK_FALSE( server.lastResponseResult.value( QStringLiteral( "errorCode" ) ).toString()
                 == QStringLiteral( "UNKNOWN_TOOL" ) );
    for ( const QVariant &contentVar : server.lastResponseResult.value( QStringLiteral( "content" ) ).toList() )
    {
        CHECK_FALSE( contentVar.toMap().value( QStringLiteral( "text" ) ).toString()
                     .contains( QStringLiteral( "Unknown spatial tool" ) ) );
    }

    // tools/list includes the spatial catalog tools alongside meta tools.
    QVariantMap listReq;
    listReq[QStringLiteral( "id" )] = 44;
    listReq[QStringLiteral( "method" )] = QStringLiteral( "tools/list" );
    server.testHandleRequest( listReq );
    CHECK( server.lastResponseId.toInt() == 44 );
    const QVariantList tools = server.lastResponseResult.value( QStringLiteral( "tools" ) ).toList();
    bool hasRunWorkflow = false, hasRasterInspect = false, hasIoProbe = false;
    for ( const QVariant &toolVar : tools )
    {
        const QString name = toolVar.toMap().value( QStringLiteral( "name" ) ).toString();
        if ( name == QStringLiteral( "run_workflow" ) )
            hasRunWorkflow = true;
        if ( name == QStringLiteral( "spatial:raster_inspect" ) )
            hasRasterInspect = true;
        if ( name == QStringLiteral( "io:probe" ) )
            hasIoProbe = true;
    }
    CHECK( hasRunWorkflow );
    CHECK( hasRasterInspect );
    CHECK( hasIoProbe );
}

TEST_CASE( "McpServer::handleSearchAlgorithms performs case-insensitive inputType and outputType matching", "[agent][mcp]" )
{
    if (!QgsApplication::processingRegistry()->providerById("qgis_algorithms"))
    {
        QgsApplication::processingRegistry()->addProvider(new QgisAlgorithmsProvider());
    }
    sicnu::processing::AtomicAlgorithmRegistry::instance().reset();
    // reset() drops every provider-based adapter (qgis_algorithms:*, ...) and
    // re-applies only the rs-operator provider; under this bare
    // QCoreApplication the findAdapter lazy provider path declines (#697), so
    // without re-mirroring the adapters stay missing for the rest of the
    // process and every qgis-dependent case ordered after this one
    // (--order rand) fails. Re-register them exactly the way
    // QgsProcessingProviderAdapter::discoverAlgorithms does.
    auto &algorithmRegistry = sicnu::processing::AtomicAlgorithmRegistry::instance();
    for ( const QgsProcessingAlgorithm *alg : QgsApplication::processingRegistry()->algorithms() )
    {
        if ( !alg )
            continue;
        if ( !algorithmRegistry.findAdapter( alg->id().toStdString() ) )
            algorithmRegistry.registerAdapter(
                std::make_shared<sicnu::processing::ProviderAlgorithmAdapter>( *alg ) );
    }
    TestMcpServer server;

    // Verify every hit of a search page honestly carries a Raster port on the
    // filtered side. Results may include provider algorithms (the type filters
    // resolve their adapter-typed ports, matching the pre-refactor contract);
    // under a bare QCoreApplication findAdapter intentionally declines the
    // lazy provider path (#697), so provider entries are verified through the
    // processing registry's own adapter view — the same one the engine searched.
    const auto checkRasterPorts = []( const QVariantList &page, bool inputSide ) {
        for ( const QVariant &entryVar : page )
        {
            const QVariantMap entry = entryVar.toMap();
            const QString id = entry.value( QStringLiteral( "id" ) ).toString();
            const auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter( id.toStdString() );
            sicnu::processing::AlgorithmDescriptor descriptor;
            if ( adapter )
            {
                descriptor = adapter->descriptor();
            }
            else
            {
                const QgsProcessingAlgorithm *alg =
                    QgsApplication::processingRegistry()->algorithmById( id );
                REQUIRE( alg != nullptr );
                descriptor = sicnu::processing::ProviderAlgorithmAdapter( *alg ).descriptor();
            }
            const auto &ports = inputSide ? descriptor.inputs : descriptor.outputs;
            bool hasRasterPort = false;
            for ( const auto &port : ports )
                if ( port.type == sicnu::processing::DataType::Raster )
                {
                    hasRasterPort = true;
                    break;
                }
            CHECK( hasRasterPort );
        }
    };
    const auto idsOf = []( const QVariantList &page ) {
        QStringList ids;
        for ( const QVariant &entryVar : page )
            ids.append( entryVar.toMap().value( QStringLiteral( "id" ) ).toString() );
        return ids;
    };

    // input_type matching is case-insensitive: every casing must return the
    // same non-empty page of raster-input algorithms (previously only the
    // lowercase form was ever passed, so a case-sensitive filter — or one
    // dropped entirely — stayed green).
    const QVariantMap res = server.testSearchAlgorithms( QString(), QString(), QStringLiteral( "raster" ) );
    const QVariantList results = res.value( QStringLiteral( "algorithms" ) ).toList();
    REQUIRE_FALSE( results.isEmpty() );
    checkRasterPorts( results, true );
    for ( const QString &casing : { QStringLiteral( "RASTER" ), QStringLiteral( "Raster" ) } )
    {
        const QVariantList casingResults =
            server.testSearchAlgorithms( QString(), QString(), casing )
                .value( QStringLiteral( "algorithms" ) ).toList();
        CHECK( idsOf( casingResults ) == idsOf( results ) );
    }

    // output_type is honored and equally case-insensitive (it was never
    // passed before: removing the filter implementation could not fail).
    const QVariantList outResults =
        server.testSearchAlgorithms( QString(), QString(), QString(), QStringLiteral( "raster" ) )
            .value( QStringLiteral( "algorithms" ) ).toList();
    REQUIRE_FALSE( outResults.isEmpty() );
    checkRasterPorts( outResults, false );
    const QVariantList upperOutResults =
        server.testSearchAlgorithms( QString(), QString(), QString(), QStringLiteral( "RASTER" ) )
            .value( QStringLiteral( "algorithms" ) ).toList();
    CHECK( idsOf( upperOutResults ) == idsOf( outResults ) );
}



TEST_CASE( "McpServer data surfaces list and describe committed assets without "
           "QgsProject layers",
           "[agent][mcp][catalog]" )
{
  // A real temp raster registered in the DataManager catalog; no map layer is
  // added to QgsProject (headless shape, #688).
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "scene.tif" ) );
  std::vector<std::vector<float>> bands( 2, std::vector<float>( 4, 5.0f ) );
  std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
  QString err;
  REQUIRE( writeGdalOutput( path, 2, 2, bands, gt, QStringLiteral( "EPSG:32648" ), &err ) );

  sicnu::data::DataManager manager;
  sicnu::data::RegisterRequest request;
  request.source.providerKey = QStringLiteral( "gdal" );
  request.source.canonicalSource = path;
  const auto registered = manager.registerSource( request );
  REQUIRE_FALSE( registered.assetId.isNull() );
  REQUIRE( manager.assets().size() == 1 );

  QgsProject::instance()->removeAllMapLayers();

  TestMcpServer server;
  server.setDataManager( &manager );

  SECTION( "list_layers reports the committed asset" )
  {
    const QVariantMap result = server.testListLayers();
    REQUIRE( result.contains( QStringLiteral( "layers" ) ) );
    const QVariantList layers = result.value( QStringLiteral( "layers" ) ).toList();
    REQUIRE( layers.size() == 1 );
    const QVariantMap layer = layers.first().toMap();
    CHECK( layer.value( QStringLiteral( "assetId" ) ).toString()
           == registered.assetId.toString() );
    CHECK( layer.value( QStringLiteral( "id" ) ).toString()
           == registered.assetId.toString() );
    CHECK( layer.value( QStringLiteral( "name" ) ).toString()
           == QStringLiteral( "scene" ) );
    CHECK( layer.value( QStringLiteral( "path" ) ).toString() == path );
    CHECK( layer.value( QStringLiteral( "type" ) ).toString() == QStringLiteral( "raster" ) );
    CHECK( layer.value( QStringLiteral( "kind" ) ).toString() == QStringLiteral( "raster" ) );
    CHECK( layer.value( QStringLiteral( "revision" ) ).toULongLong() == 1 );
    CHECK( layer.value( QStringLiteral( "bandCount" ) ).toInt() == 2 );
    // This binary has no QgsApplication::initQgis fixture, so the CRS may
    // resolve to an empty authid here; the authid itself is covered by the
    // interaction-tools suite. Structure wiring is what this asserts.
    const QString crs = layer.value( QStringLiteral( "crs" ) ).toString();
    CHECK( ( crs.isEmpty() || crs == QLatin1String( "EPSG:32648" ) ) );
    CHECK_FALSE( layer.contains( QStringLiteral( "displayed" ) ) );
  }

  SECTION( "describe_dataset describes the committed asset by id" )
  {
    const QVariantMap result = server.testDescribeDataset( registered.assetId.toString() );
    CHECK( result.value( QStringLiteral( "assetId" ) ).toString()
           == registered.assetId.toString() );
    CHECK( result.value( QStringLiteral( "width" ) ).toInt() == 2 );
    CHECK( result.value( QStringLiteral( "height" ) ).toInt() == 2 );
    CHECK( result.value( QStringLiteral( "band_count" ) ).toInt() == 2 );
    const QVariantList bandList = result.value( QStringLiteral( "bands" ) ).toList();
    REQUIRE( bandList.size() == 2 );
    CHECK( bandList.first().toMap().value( QStringLiteral( "index" ) ).toInt() == 1 );
    CHECK( bandList.first().toMap().contains( QStringLiteral( "role" ) ) );
  }

  SECTION( "describe_dataset also accepts the asset path" )
  {
    const QVariantMap result = server.testDescribeDataset( path );
    CHECK( result.value( QStringLiteral( "assetId" ) ).toString()
           == registered.assetId.toString() );
  }

  SECTION( "unknown targets still fail with the actionable error" )
  {
    try
    {
      server.testDescribeDataset( QStringLiteral( "no-such-layer" ) );
      FAIL( "expected std::runtime_error for unknown target" );
    }
    catch ( const std::runtime_error &e )
    {
      CHECK( QString::fromStdString( e.what() ).contains( QStringLiteral( "Layer not found" ) ) );
    }
  }

  QgsProject::instance()->removeAllMapLayers();
}

TEST_CASE( "Tool-call output commits stamp derivation input lineage (#698)",
           "[agent][mcp][provenance]" )
{
  using namespace sicnu::data;

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString inputPath = dir.filePath( QStringLiteral( "input.tif" ) );
  const QString outputPath = dir.filePath( QStringLiteral( "out.tif" ) );
  std::vector<std::vector<float>> bands( 1, std::vector<float>( 4, 3.0f ) );
  std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
  QString err;
  REQUIRE( writeGdalOutput( inputPath, 2, 2, bands, gt, QString(), &err ) );
  REQUIRE( writeGdalOutput( outputPath, 2, 2, bands, gt, QString(), &err ) );

  DataManager manager;
  RegisterRequest inputRequest;
  inputRequest.source.providerKey = QStringLiteral( "gdal" );
  inputRequest.source.canonicalSource = inputPath;
  const auto input = manager.registerSource( inputRequest );
  REQUIRE_FALSE( input.assetId.isNull() );

  sicnu::processing::ToolCallDispatcher dispatcher( {}, {} );
  dispatcher.setDataManager( &manager );

  sicnu::AlgorithmTaskInfo info;
  info.taskId = 77;
  info.algorithmId = QStringLiteral( "rs:spectral_index" );
  info.status = sicnu::TaskStatus::Completed;
  info.outputLayerPath = outputPath;

  SECTION( "a registered input path becomes a derivedFrom edge" )
  {
    info.parameterMap.insert( QStringLiteral( "input" ), inputPath );
    const Json::Value payload = sicnu::processing::ToolCallDispatcher::buildTaskResultPayload(
      info, dispatcher.outputCommitterHandler(), {} );
    REQUIRE( payload["status"].asString() == "success" );
    REQUIRE( payload.isMember( "assetId" ) );

    const auto outputAsset =
      AssetId::fromString( QString::fromStdString( payload["assetId"].asString() ) );
    REQUIRE( outputAsset.has_value() );

    const QVector<AssetId> inputs = manager.derivedFrom( *outputAsset );
    REQUIRE( inputs.size() == 1 );
    CHECK( inputs.first() == input.assetId );
    CHECK( manager.derivedOutputsOf( input.assetId ).first() == *outputAsset );

    const auto provenance = manager.provenance( *outputAsset );
    REQUIRE( provenance.has_value() );
    REQUIRE( provenance->inputs.size() == 1 );
    CHECK( provenance->inputs.first().assetId == input.assetId );
    CHECK( provenance->inputs.first().revision == manager.asset( input.assetId )->revision() );
    CHECK( provenance->unresolvedInputPaths.isEmpty() );
  }

  SECTION( "an unregistered existing input path is recorded, not dropped" )
  {
    info.parameterMap.insert( QStringLiteral( "input" ), inputPath );
    // A second existing file that was never registered as an asset.
    const QString strayPath = dir.filePath( QStringLiteral( "stray.tif" ) );
    REQUIRE( writeGdalOutput( strayPath, 2, 2, bands, gt, QString(), &err ) );
    info.parameterMap.insert( QStringLiteral( "aux_input" ), strayPath );

    const Json::Value payload = sicnu::processing::ToolCallDispatcher::buildTaskResultPayload(
      info, dispatcher.outputCommitterHandler(), {} );
    REQUIRE( payload["status"].asString() == "success" );
    const auto outputAsset =
      AssetId::fromString( QString::fromStdString( payload["assetId"].asString() ) );
    REQUIRE( outputAsset.has_value() );

    // The registered input still resolves; the stray path is preserved in the
    // diagnostics field instead of vanishing.
    const QVector<AssetId> inputs = manager.derivedFrom( *outputAsset );
    REQUIRE( inputs.size() == 1 );
    CHECK( inputs.first() == input.assetId );

    const auto provenance = manager.provenance( *outputAsset );
    REQUIRE( provenance.has_value() );
    REQUIRE( provenance->unresolvedInputPaths.size() == 1 );
    CHECK( provenance->unresolvedInputPaths.first() == strayPath );
  }
}

TEST_CASE( "OutputCommitter re-commit over the stable path advances the revision "
           "and emits assetChanged (#687)",
           "[agent][mcp][commit]" )
{
  const auto manager = makeLineageDataManager();
  REQUIRE( manager );

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString stablePath = dir.filePath( QStringLiteral( "scene_committed.tif" ) );

  // First commit registers the stable path at revision 1.
  const QString tempA = dir.filePath( QStringLiteral( "temp_a.tif" ) );
  {
    std::vector<std::vector<float>> bands( 1, std::vector<float>( 4, 1.0f ) );
    std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
    QString err;
    REQUIRE( writeGdalOutput( tempA, 2, 2, bands, gt, QString(), &err ) );
  }
  sicnu::OutputCommitter committer( manager.get() );
  sicnu::AlgorithmOutputRequest request;
  request.kind = sicnu::data::AssetKind::Raster;
  request.persistence = sicnu::data::PersistencePolicy::TaskTemporary;
  request.stablePath = stablePath;
  request.derivation.algorithmId = QStringLiteral( "rs:first" );
  request.derivation.taskReference = QStringLiteral( "task-1" );

  int changeEvents = 0;
  QObject::connect( manager.get(), &sicnu::data::DataManager::assetChanged,
                    [&]( sicnu::data::AssetId ) { ++changeEvents; } );

  {
    request.tempPath = tempA;
    const auto first = committer.commit( request );
    REQUIRE( first );
    const auto snapshot = manager->asset( first.value() );
    REQUIRE( snapshot.has_value() );
    CHECK( snapshot->revision() == sicnu::data::AssetRevision::initial() );
    CHECK( manager->provenance( first.value() )->algorithmId == QStringLiteral( "rs:first" ) );
    CHECK( changeEvents == 0 );
  }

  // Re-commit: new bytes, same stable path. The asset must not silently keep
  // its stale snapshot: revision bumps and observers are notified.
  const QString tempB = dir.filePath( QStringLiteral( "temp_b.tif" ) );
  {
    std::vector<std::vector<float>> bands( 2, std::vector<float>( 4, 2.0f ) );
    std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
    QString err;
    REQUIRE( writeGdalOutput( tempB, 2, 2, bands, gt, QString(), &err ) );
  }
  sicnu::data::AssetId committedId;
  {
    request.tempPath = tempB;
    request.derivation.algorithmId = QStringLiteral( "rs:second" );
    request.derivation.taskReference = QStringLiteral( "task-2" );
    const auto second = committer.commit( request );
    REQUIRE( second );
    committedId = second.value();
  }

  const auto snapshot = manager->asset( committedId );
  REQUIRE( snapshot.has_value() );
  CHECK( manager->assets().size() == 1 );
  CHECK( snapshot->revision() == sicnu::data::AssetRevision::initial().next() );
  // One change from the registerSource update, one from the replaced derivation.
  CHECK( changeEvents == 2 );
  const auto provenance = manager->provenance( committedId );
  REQUIRE( provenance.has_value() );
  CHECK( provenance->algorithmId == QStringLiteral( "rs:second" ) );
}

// ---------------------------------------------------------------------------
// R3: scientific:agent_session — one MCP tool over the shared session
// surface. Fail-closed without an injected driver; driver envelopes pass
// through verbatim when one is injected.
// ---------------------------------------------------------------------------

TEST_CASE( "mcp agent_session tool fails closed without an injected driver",
           "[mcp][agent_ops]" )
{
    TestMcpServer server;
    server.setAgentOpsDriver( nullptr );

    // MCP gate: other requests are refused until the initialize handshake.
    QVariantMap initReq;
    initReq[QStringLiteral( "id" )] = 70;
    initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
    QVariantMap initParams;
    initParams[QStringLiteral( "protocolVersion" )] = QStringLiteral( "2024-11-05" );
    initReq[QStringLiteral( "params" )] = initParams;
    server.testHandleRequest( initReq );
    QVariantMap notifReq;
    notifReq[QStringLiteral( "method" )] = QStringLiteral( "notifications/initialized" );
    server.testHandleRequest( notifReq );

    QVariantMap req;
    req[QStringLiteral( "id" )] = 71;
    req[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
    QVariantMap params;
    params[QStringLiteral( "name" )] = QStringLiteral( "scientific:agent_session" );
    QVariantMap args;
    args[QStringLiteral( "action" )] = QStringLiteral( "status" );
    params[QStringLiteral( "arguments" )] = args;
    req[QStringLiteral( "params" )] = params;
    server.testHandleRequest( req );

    CHECK( server.lastResponseId.toInt() == 71 );
    CHECK( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
    CHECK( server.lastResponseResult.value( QStringLiteral( "errorCode" ) ).toString()
           == QStringLiteral( "AGENT_OPS_UNAVAILABLE" ) );
}

TEST_CASE( "mcp agent_session tool drives the shared driver envelope",
           "[mcp][agent_ops][parity]" )
{
    TestMcpServer server;
    // No production science seams injected: the driver refuses run with the
    // SAME typed code the CLI reports, and discovery/status stay live.
    static sicnu::agent_ops::OpsDriver driver{ sicnu::agent_ops::OpsDriver::Options{} };
    server.setAgentOpsDriver( &driver );

    // MCP gate: other requests are refused until the initialize handshake.
    QVariantMap initReq;
    initReq[QStringLiteral( "id" )] = 70;
    initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
    QVariantMap initParams;
    initParams[QStringLiteral( "protocolVersion" )] = QStringLiteral( "2024-11-05" );
    initReq[QStringLiteral( "params" )] = initParams;
    server.testHandleRequest( initReq );
    QVariantMap notifReq;
    notifReq[QStringLiteral( "method" )] = QStringLiteral( "notifications/initialized" );
    server.testHandleRequest( notifReq );

    // Missing action: typed invalid parameter.
    QVariantMap noAction;
    noAction[QStringLiteral( "id" )] = 72;
    noAction[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
    QVariantMap naParams;
    naParams[QStringLiteral( "name" )] = QStringLiteral( "scientific:agent_session" );
    naParams[QStringLiteral( "arguments" )] = QVariantMap{};
    noAction[QStringLiteral( "params" )] = naParams;
    server.testHandleRequest( noAction );
    CHECK( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
    CHECK( server.lastResponseResult.value( QStringLiteral( "errorCode" ) ).toString()
           == QStringLiteral( "INVALID_PARAMETER" ) );

    // Discovery: the tool result carries the driver's actions document.
    QVariantMap discReq;
    discReq[QStringLiteral( "id" )] = 73;
    discReq[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
    QVariantMap dParams;
    dParams[QStringLiteral( "name" )] = QStringLiteral( "scientific:agent_session" );
    QVariantMap dArgs;
    dArgs[QStringLiteral( "action" )] = QStringLiteral( "actions" );
    dParams[QStringLiteral( "arguments" )] = dArgs;
    discReq[QStringLiteral( "params" )] = dParams;
    server.testHandleRequest( discReq );
    CHECK( server.lastResponseId.toInt() == 73 );
    CHECK_FALSE( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
    const QString actionsText = server.lastResponseResult.value( QStringLiteral( "content" ) )
                                    .toList()
                                    .first()
                                    .toMap()
                                    .value( QStringLiteral( "text" ) )
                                    .toString();
    CHECK( actionsText.contains( QStringLiteral( "reconcile" ) ) );
    CHECK( actionsText.contains( QStringLiteral( "clear_cancel" ) ) );
    CHECK( actionsText.contains( QStringLiteral( "sicnu.agent_ops.ops_driver/v1" ) ) );

    // run without seams: the TOOL call succeeds; the ENVELOPE inside carries
    // the typed fail-closed refusal (wire parity with the CLI `session run`).
    QVariantMap runReq;
    runReq[QStringLiteral( "id" )] = 74;
    runReq[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
    QVariantMap rParams;
    rParams[QStringLiteral( "name" )] = QStringLiteral( "scientific:agent_session" );
    QVariantMap rArgs;
    rArgs[QStringLiteral( "action" )] = QStringLiteral( "run" );
    rArgs[QStringLiteral( "goal" )] = QStringLiteral( "compute NDVI for the scene" );
    rParams[QStringLiteral( "arguments" )] = rArgs;
    runReq[QStringLiteral( "params" )] = rParams;
    server.testHandleRequest( runReq );
    CHECK_FALSE( server.lastResponseResult.value( QStringLiteral( "isError" ) ).toBool() );
    const QString runText = server.lastResponseResult.value( QStringLiteral( "content" ) )
                                .toList()
                                .first()
                                .toMap()
                                .value( QStringLiteral( "text" ) )
                                .toString();
    CHECK( runText.contains( QStringLiteral( "SEAMS_UNAVAILABLE" ) ) );
    CHECK( runText.contains( QStringLiteral( "missing_seams" ) ) );
}

// ---------------------------------------------------------------------------
// Track 10 R5 — workflow tool error-code parity: every parameter gate on the
// run_workflow / get_workflow_status / resume_workflow family answers with a
// STABLE structured code on the wire (errorCode/errorCategory ride the
// isError result), never an untyped transport error.
// ---------------------------------------------------------------------------
TEST_CASE( "workflow tool gates return stable structured error codes", "[agent][mcp][workflow][r5]" )
{
    TestMcpServer server;
    initializeServer( server );

    SECTION( "run_workflow with a missing pipeline parameter is INVALID_PIPELINE" )
    {
        const QVariantMap result = callTool( server, 50, QStringLiteral( "run_workflow" ), {} );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PIPELINE" ) );
        CHECK( result.value( QStringLiteral( "errorCategory" ) ).toString()
               == QStringLiteral( "validation" ) );
    }

    SECTION( "run_workflow with an empty pipeline document is INVALID_PIPELINE" )
    {
        const QVariantMap result = callTool(
            server, 51, QStringLiteral( "run_workflow" ),
            { { QStringLiteral( "pipeline" ), QStringLiteral( "   " ) } } );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PIPELINE" ) );
    }

    SECTION( "a malformed pipeline text is INVALID_PIPELINE, never a workspace verdict" )
    {
        // Deliberately malformed AND starting with an absolute path: the raw
        // text used to be scanned as a path and misclassified as
        // PATH_OUTSIDE_WORKSPACE instead of the pipeline-structure verdict.
        const QVariantMap result = callTool(
            server, 52, QStringLiteral( "run_workflow" ),
            { { QStringLiteral( "pipeline" ),
                QStringLiteral( "/etc/outside {\"steps\": [not json" ) } } );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PIPELINE" ) );
        CHECK( toolText( result ).contains( QStringLiteral( "pipeline rejected" ) ) );
    }

    SECTION( "a bare-array pipeline document is INVALID_PIPELINE" )
    {
        const QVariantMap result = callTool(
            server, 53, QStringLiteral( "run_workflow" ),
            { { QStringLiteral( "pipeline" ), QStringLiteral( "[{\"id\": \"s1\"}]" ) } } );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PIPELINE" ) );
    }

    SECTION( "a deeply-nested depth bomb is INVALID_PIPELINE, never an escaping exception" )
    {
        // #1154 regression: the bounded reader must refuse the bomb INSIDE the
        // structural gate (typed INVALID_PIPELINE), not let the Json::Exception
        // escape the tools/call dispatcher as an untyped error.
        QString depthBomb;
        for ( int i = 0; i < 1000; ++i )
            depthBomb += QLatin1Char( '[' );
        depthBomb += QStringLiteral( "1" );
        for ( int i = 0; i < 1000; ++i )
            depthBomb += QLatin1Char( ']' );
        const QVariantMap result = callTool(
            server, 57, QStringLiteral( "run_workflow" ),
            { { QStringLiteral( "pipeline" ), depthBomb } } );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PIPELINE" ) );
    }

    SECTION( "resume_workflow without run_id is INVALID_PARAMETER" )
    {
        const QVariantMap result = callTool( server, 54, QStringLiteral( "resume_workflow" ), {} );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PARAMETER" ) );
        CHECK( result.value( QStringLiteral( "errorCategory" ) ).toString()
               == QStringLiteral( "validation" ) );
    }

    SECTION( "resume_workflow keeps the handler's INVALID_PARAMETER for bad run-id characters" )
    {
        const QVariantMap result = callTool(
            server, 55, QStringLiteral( "resume_workflow" ),
            { { QStringLiteral( "run_id" ), QStringLiteral( "../escape" ) } } );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PARAMETER" ) );
    }

    SECTION( "get_workflow_status without pipeline_id is INVALID_PARAMETER" )
    {
        const QVariantMap result = callTool( server, 56, QStringLiteral( "get_workflow_status" ), {} );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PARAMETER" ) );
    }
}

TEST_CASE( "StdinReader treats clean EOF as end-of-input, not an overlong line",
           "[agent][mcp][stdio]" )
{
    // Regression: at clean end-of-stdin (last frame newline-terminated, then
    // EOF) getline extracts zero characters and sets eofbit|failbit. The fail
    // branch used to emit "__MCP_LINE_TOO_LONG__", so every normal shutdown
    // answered the peer with a bogus "-32700 Parse error: line too long"
    // (id:null). Clean EOF must emit nothing — while a REAL overlong line
    // still yields exactly one sentinel and later lines keep being served.
    auto collect = []( const std::string &input ) {
        std::istringstream stream( input );
        std::streambuf *old = std::cin.rdbuf( stream.rdbuf() );
        const auto restoreCin = qScopeGuard( [old] { std::cin.rdbuf( old ); } );
        QStringList lines;
        StdinReader reader;
        // DirectConnection: the lambda runs in the reader thread; the list is
        // only read after wait() joins it, so no mutex is needed.
        QObject::connect( &reader, &StdinReader::lineRead, &reader,
                          [&lines]( const QString &l ) { lines << l; },
                          Qt::DirectConnection );
        reader.start();
        REQUIRE( reader.wait( 15000 ) );
        return lines;
    };

    SECTION( "newline-terminated frames then EOF deliver exactly the frames" )
    {
        const QStringList lines = collect( "A\nB\n" );
        CHECK( lines == QStringList{ QStringLiteral( "A" ), QStringLiteral( "B" ) } );
        CHECK( !lines.contains( QStringLiteral( "__MCP_LINE_TOO_LONG__" ) ) );
    }

    SECTION( "a final unterminated frame is still delivered, no sentinel" )
    {
        const QStringList lines = collect( "A\nB" );
        CHECK( lines == QStringList{ QStringLiteral( "A" ), QStringLiteral( "B" ) } );
    }

    SECTION( "a >4 MiB line yields one sentinel, then service continues" )
    {
        const std::string oversized( 5 * 1024 * 1024, 'x' );
        const QStringList lines = collect( oversized + "\nC\n" );
        CHECK( lines == QStringList{ QStringLiteral( "__MCP_LINE_TOO_LONG__" ),
                                     QStringLiteral( "C" ) } );
    }

    SECTION( "a line of exactly 4 MiB is at the cap, not over it" )
    {
        // getline fills the buffer at kMaxMcpLine chars without seeing the
        // delimiter and sets failbit — the off-by-one rejected the largest
        // LEGAL line (the Pi bridge's outbound cap is the same 4 MiB, so a
        // max-size request was falsely answered with id:null -32700).
        const std::string exact( 4 * 1024 * 1024, 'x' );
        const QStringList lines = collect( exact + "\nC\n" );
        REQUIRE( lines.size() == 2 );
        CHECK( lines.at( 0 ) == QString::fromStdString( exact ) );
        CHECK( lines.at( 1 ) == QStringLiteral( "C" ) );
    }

    SECTION( "a line of exactly 4 MiB ending at EOF is delivered, then stops" )
    {
        const std::string exact( 4 * 1024 * 1024, 'x' );
        const QStringList lines = collect( exact );
        REQUIRE( lines.size() == 1 );
        CHECK( lines.at( 0 ) == QString::fromStdString( exact ) );
    }

    SECTION( "4 MiB plus one char is overlong, exactly one sentinel" )
    {
        const std::string over( 4 * 1024 * 1024 + 1, 'x' );
        const QStringList lines = collect( over + "\nC\n" );
        CHECK( lines == QStringList{ QStringLiteral( "__MCP_LINE_TOO_LONG__" ),
                                     QStringLiteral( "C" ) } );
    }
}

TEST_CASE( "dispatch refuses non-object parameters instead of silently running defaults",
           "[agent][mcp][typed-args][r21c]" )
{
    // R21-C F2: tools/call used arguments.value("parameters").toMap() with
    // no type gate, so a model sending parameters as a string/array got an
    // EMPTY map — preflight_algorithm then validated defaults and answered
    // ok (a lying preflight) and execute_algorithm ran with defaults. The
    // schemas (meta_protocol_tools.cpp) all declare parameters type
    // "object"; the dispatch layer must enforce the same contract it
    // already enforces for run_workflow's pipeline argument.
    TestMcpServer server;
    // Handshake first: tools/call before initialize is refused with -32002
    // Server not initialized (#701.7) — the request never reaches dispatch.
    {
        QVariantMap initReq;
        initReq[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
        initReq[QStringLiteral( "id" )] = 1;
        initReq[QStringLiteral( "method" )] = QStringLiteral( "initialize" );
        initReq[QStringLiteral( "params" )] = QVariantMap{};
        server.testHandleRequest( initReq );
    }

    auto callWithStringParams = [&server]( const QString &tool, const QString &idKey,
                                           int requestId ) {
        QVariantMap arguments;
        arguments[idKey] = QStringLiteral( "rs:mcp_noop" );
        arguments[QStringLiteral( "parameters" )] = QStringLiteral( "not-an-object" );
        QVariantMap callReq;
        callReq[QStringLiteral( "id" )] = requestId;
        callReq[QStringLiteral( "method" )] = QStringLiteral( "tools/call" );
        QVariantMap callParams;
        callParams[QStringLiteral( "name" )] = tool;
        callParams[QStringLiteral( "arguments" )] = arguments;
        callReq[QStringLiteral( "params" )] = callParams;
        server.testHandleRequest( callReq );
        return server.lastResponseResult;
    };

    SECTION( "preflight_algorithm" )
    {
        const QVariantMap result = callWithStringParams(
            QStringLiteral( "preflight_algorithm" ), QStringLiteral( "algorithm_id" ), 910 );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PARAMETER" ) );
    }
    SECTION( "execute_algorithm" )
    {
        const QVariantMap result = callWithStringParams(
            QStringLiteral( "execute_algorithm" ), QStringLiteral( "algorithm_id" ), 911 );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PARAMETER" ) );
    }
    SECTION( "execute_operator" )
    {
        const QVariantMap result = callWithStringParams(
            QStringLiteral( "execute_operator" ), QStringLiteral( "operator_id" ), 912 );
        CHECK( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( result.value( QStringLiteral( "errorCode" ) ).toString()
               == QStringLiteral( "INVALID_PARAMETER" ) );
    }
}

// ---------------------------------------------------------------------------
// R30-T05 WP05 — serialized session executor table bounds: the finished-
// session table keeps at most 64 launch entries (oldest FINISHED evicted,
// never the running one); an EVICTED id answers UNKNOWN_SESSION pointing
// at reconcile instead of resurrecting stale memory state, a still-tracked
// id answers from the table, and the id-less status answers the LAST
// launch's final envelope (content-equal to the newest tracked id's
// envelope — the seam-less driver's typed refusals are identical for every
// session, so the pointer itself is observable only through which id
// still resolves).
// ---------------------------------------------------------------------------

TEST_CASE( "r30t05 session table evicts oldest finished beyond the cap, keeps last_completed",
           "[mcp][agent_ops][r30t05]" )
{
    TestMcpServer server;
    // No production seams: every launch settles immediately with the typed
    // SEAMS_UNAVAILABLE envelope — fast outcomes ride the synchronous
    // submit path, so each launch lands in the finished table.
    static sicnu::agent_ops::OpsDriver driver{ sicnu::agent_ops::OpsDriver::Options{} };
    server.setAgentOpsDriver( &driver );
    initializeServer( server );

    // McpServer::kMaxTrackedAgentSessions (64) is private; mirror the value
    // here — the eviction contract is wire-visible, and a cap change that
    // breaks this test must update both places deliberately.
    constexpr int kLaunches = 64 + 4;
    int id = 950;
    for ( int i = 0; i < kLaunches; ++i )
    {
        QVariantMap args;
        args[QStringLiteral( "action" )] = QStringLiteral( "run" );
        args[QStringLiteral( "session_id" )] =
            QStringLiteral( "r30t05-evict-%1" ).arg( i );
        args[QStringLiteral( "goal" )] = QStringLiteral( "bounded table" );
        const QVariantMap result = callTool( server, ++id,
            QStringLiteral( "scientific:agent_session" ), args );
        // The launch itself answers synchronously with the typed refusal.
        CHECK_FALSE( result.value( QStringLiteral( "isError" ) ).toBool() );
        CHECK( toolText( result ).contains( QStringLiteral( "SEAMS_UNAVAILABLE" ) ) );
    }

    // The FIRST launches were evicted: their ids must answer UNKNOWN_SESSION
    // with the reconcile pointer, never a stale final envelope.
    QVariantMap evictedArgs;
    evictedArgs[QStringLiteral( "action" )] = QStringLiteral( "status" );
    evictedArgs[QStringLiteral( "session_id" )] = QStringLiteral( "r30t05-evict-0" );
    const QVariantMap evicted = callTool( server, ++id,
        QStringLiteral( "scientific:agent_session" ), evictedArgs );
    CHECK( toolText( evicted ).contains( QStringLiteral( "UNKNOWN_SESSION" ) ) );
    CHECK( toolText( evicted ).contains( QStringLiteral( "reconcile" ) ) );

    // The LAST launch is still tracked: its id returns its final envelope
    // (found in the table — NOT the UNKNOWN_SESSION refusal).
    QVariantMap recentArgs;
    recentArgs[QStringLiteral( "action" )] = QStringLiteral( "status" );
    recentArgs[QStringLiteral( "session_id" )] =
        QStringLiteral( "r30t05-evict-%1" ).arg( kLaunches - 1 );
    const QVariantMap recent = callTool( server, ++id,
        QStringLiteral( "scientific:agent_session" ), recentArgs );
    const QString recentText = toolText( recent );
    CHECK_FALSE( recentText.contains( QStringLiteral( "UNKNOWN_SESSION" ) ) );
    CHECK( recentText.contains( QStringLiteral( "SEAMS_UNAVAILABLE" ) ) );

    // The id-less status prefers the LAST launch's final envelope — the
    // same envelope the newest tracked id resolves to.
    QVariantMap idlessArgs;
    idlessArgs[QStringLiteral( "action" )] = QStringLiteral( "status" );
    const QVariantMap idless = callTool( server, ++id,
        QStringLiteral( "scientific:agent_session" ), idlessArgs );
    CHECK( toolText( idless ) == recentText );
}

TEST_CASE("get_tool_help returns bounded help and refuses unknown tools", "[agent][mcp][tool_help]") {
    // X-AG-01-F11: get_tool_help had zero by-name test invocation despite
    // carrying the budget logic (summary char cap) — a regression in the
    // cap or the topic resolution would ship silently.
    TestMcpServer server;

    const QVariantMap help = server.testGetToolHelp("rs:spectral_index");
    REQUIRE(help.value("help_id").toString() == QStringLiteral("operator.rs.spectral_index"));
    REQUIRE(help.contains("title"));
    const QString summary = help.value("summary").toString();
    REQUIRE_FALSE(summary.isEmpty());
    // The bounded-projection contract: the summary never exceeds its cap.
    REQUIRE(summary.size() <= 220);

    REQUIRE_THROWS_AS(server.testGetToolHelp("no:such_tool"), std::runtime_error);
}
