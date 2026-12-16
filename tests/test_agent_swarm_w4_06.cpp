// tests/test_agent_swarm_w4_06.cpp
//
// Regression corpus for code-review cluster W4-06 (module: agent).
// One TEST_CASE per fixed finding where a deterministic unit/integration
// seam exists.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/agent_copilot_dock_widget.h"
#include "agent/data_platform_tools.h"
#include "agent/interaction_tool_registry.h"
#include "agent/lab_grader_kernels.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/sample.h"
#include "dataset/split.h"
#include "experiment/experiment_store.h"
#include "experiment/experiment_types.h"

#include <sqlite3.h>

#include <QApplication>
#include <QDateTime>
#include <QJsonObject>
#include <QLabel>
#include <QMetaObject>
#include <QString>
#include <QFile>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QVariantMap>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace
{

void ensureW406QtApp()
{
  qputenv( "SICNU_LLM_KEYCHAIN", "0" );
  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  static int argc = 1;
  static char appName[] = "test_agent_swarm_w4_06";
  static char *argv[] = { appName, nullptr };
  if ( !QApplication::instance() )
    new QApplication( argc, argv ); // intentionally process-lifetime, like other GUI fixtures
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "agent-swarm-w4-06" ) );
}

QJsonObject w406ToolCall()
{
  QJsonObject function;
  function[QStringLiteral( "name" )] = QStringLiteral( "w406:unregistered" );
  function[QStringLiteral( "arguments" )] = QStringLiteral( "{}" );
  QJsonObject envelope;
  envelope[QStringLiteral( "id" )] = QStringLiteral( "tc_w406" );
  envelope[QStringLiteral( "type" )] = QStringLiteral( "function" );
  envelope[QStringLiteral( "function" )] = function;
  return envelope;
}

struct W406DataFixture
{
  QTemporaryDir dir;
  sicnu::dataset::DatasetStore store;
  QString versionId;
  QString splitId;

  W406DataFixture()
  {
    using namespace sicnu::dataset;
    REQUIRE( dir.isValid() );
    REQUIRE( store.open( dir.filePath( QStringLiteral( "dataset.sqlite" ) ) ) );
    const QString datasetId = DatasetId::generate().toString();
    versionId = DatasetVersionId::generate().toString();
    REQUIRE( store.createDataset( DatasetId::fromString( datasetId ).value(),
                                  QStringLiteral( "w4-06 leakage fixture" ) ).has_value() );

    DatasetManifest manifest;
    manifest.setDatasetId( datasetId );
    manifest.setVersionId( versionId );
    manifest.setName( QStringLiteral( "w4-06 leakage fixture" ) );
    manifest.setRole( DatasetRole::Training );
    manifest.setCreatedAtUtc( QDateTime::fromString( QStringLiteral( "2026-12-01T00:00:00.000Z" ),
                                                     Qt::ISODateWithMs ) );
    manifest.schema().crs = QStringLiteral( "EPSG:4326" );
    SourceAssetRef source;
    source.assetId = QStringLiteral( "0a0a0a0a-1111-4222-8333-444444444444" );
    source.revision = 1;
    source.role = QStringLiteral( "image" );
    manifest.sourceAssets().append( source );
    DatasetEntry entry;
    entry.kind = QStringLiteral( "asset" );
    entry.refId = source.assetId;
    entry.role = QStringLiteral( "image" );
    manifest.entries().append( entry );
    REQUIRE( store.createDraftVersion( manifest ).has_value() );

    QVector<SampleRecord> samples;
    QVector<SplitInput> splitInputs;
    for ( int i = 0; i < 3; ++i )
    {
      SampleRecord sample;
      const QString sampleId = SampleId::generate().toString();
      sample.setSampleId( sampleId );
      sample.setDatasetVersionId( versionId );
      sample.setKind( SampleKind::Point );
      sample.setGroupId( i < 2 ? QStringLiteral( "grp-a" ) : QStringLiteral( "grp-b" ) );
      PointSample point;
      point.x = i;
      point.y = i;
      sample.payload() = point;
      samples.append( sample );
      SplitInput input;
      input.sampleId = sampleId;
      input.groupId = sample.groupId();
      splitInputs.append( input );
    }
    REQUIRE( store.addSamples( samples ).has_value() );

    SplitConfig config;
    config.method = SplitMethod::Grouped;
    config.trainRatio = 2.0 / 3.0;
    config.validationRatio = 1.0 / 3.0;
    config.testRatio = 0.0;
    config.seed = 7;
    const auto generated = SplitEngine::generate( config, versionId, splitInputs );
    REQUIRE( generated.has_value() );
    REQUIRE( store.saveSplitManifest( generated.value() ).has_value() );
    splitId = generated.value().manifestId();
  }

  QVariantMap auditArgs() const
  {
    QVariantMap args;
    args.insert( QStringLiteral( "dataset_db" ), dir.filePath( QStringLiteral( "dataset.sqlite" ) ) );
    args.insert( QStringLiteral( "split_manifest_id" ), splitId );
    args.insert( QStringLiteral( "mode" ), QStringLiteral( "run" ) );
    return args;
  }
};

struct W406ExperimentFixture
{
  QTemporaryDir dir;
  sicnu::experiment::ExperimentStore store;
  QString experimentId;

  W406ExperimentFixture()
  {
    using namespace sicnu::experiment;
    REQUIRE( dir.isValid() );
    REQUIRE( store.open( dir.filePath( QStringLiteral( "experiments.db" ) ) ) );
    Experiment experiment;
    experimentId = ExperimentId::generate().toString();
    experiment.setExperimentId( experimentId );
    experiment.setName( QStringLiteral( "w4-06 inspect fixture" ) );
    experiment.setObjective( QStringLiteral( "exercise experiment inspection" ) );
    REQUIRE( store.upsertExperiment( experiment ).has_value() );
  }

  QVariantMap inspectArgs() const
  {
    QVariantMap args;
    args.insert( QStringLiteral( "experiment_db" ), dir.filePath( QStringLiteral( "experiments.db" ) ) );
    args.insert( QStringLiteral( "experiment" ), experimentId );
    return args;
  }

  void hideRunsTable() const
  {
    sqlite3 *raw = nullptr;
    REQUIRE( sqlite3_open( dir.filePath( QStringLiteral( "experiments.db" ) ).toUtf8().constData(),
                           &raw ) == SQLITE_OK );
    const QString sql = QStringLiteral(
        "INSERT INTO experiment_runs(run_id,experiment_id,status,json,created_ms,updated_ms) "
        "VALUES('corrupt-run','%1','done','not-json',1,1);" ).arg( experimentId );
    REQUIRE( sqlite3_exec( raw, sql.toUtf8().constData(), nullptr, nullptr, nullptr ) == SQLITE_OK );
    sqlite3_close( raw );
  }
};

struct W406InteractionRegistryGuard
{
  std::vector<sicnu::agent::InteractionToolDefinition> previous;

  W406InteractionRegistryGuard()
  {
    previous = sicnu::agent::InteractionToolRegistry::instance().listTools();
    sicnu::agent::InteractionToolRegistry::instance().reset();
  }

  ~W406InteractionRegistryGuard()
  {
    sicnu::agent::InteractionToolRegistry::instance().reset();
    for ( const auto &def : previous )
      sicnu::agent::InteractionToolRegistry::instance().registerTool( def );
  }
};

} // namespace

TEST_CASE( "copilot dock: direct tool admission refusal is visible [F-S-agent-01-04]",
           "[w4-06][agent][copilot]" )
{
  ensureW406QtApp();
  sicnu::agent::AgentCopilotDockWidget dock; // no project context: beginRun must refuse synchronously
  REQUIRE( QMetaObject::invokeMethod( &dock, "onToolCallParsed", Qt::DirectConnection,
                                      Q_ARG( QJsonObject, w406ToolCall() ) ) );

  CHECK( dock.runInspectorSummary().contains( QStringLiteral( "run=-" ) ) );
  CHECK( dock.runInspectorSummary().contains( QStringLiteral( "error=No project context is available" ) ) );
  bool visibleError = false;
  for ( const auto *label : dock.findChildren<QLabel *>() )
    visibleError = visibleError || label->text().contains( QStringLiteral( "No project context is available" ) );
  CHECK( visibleError );
}

TEST_CASE( "copilot dock: a refused send preserves the composer text [F-S-agent-01-06]",
           "[w4-06][agent][copilot]" )
{
  ensureW406QtApp();
  sicnu::agent::AgentCopilotDockWidget dock; // no project context: sendPrompt refuses before starting a run
  auto *input = dock.findChild<QTextEdit *>( QStringLiteral( "agentPromptInput" ) );
  REQUIRE( input != nullptr );
  const QString draft = QStringLiteral( "  keep this draft exactly  \n" );
  input->setPlainText( draft );

  REQUIRE( QMetaObject::invokeMethod( &dock, "onSendClicked", Qt::DirectConnection ) );

  CHECK( input->toPlainText() == draft );
  CHECK_FALSE( dock.isRunActive() );
}

TEST_CASE( "leakage audit: non-numeric thresholds are refused [F-S-agent-02-05]",
           "[w4-06][agent][data-platform]" )
{
  for ( const char *key : { "distance_threshold", "overlap_fraction_threshold", "buffer_distance" } )
  {
    W406DataFixture fx;
    QVariantMap args = fx.auditArgs();
    args.insert( QString::fromLatin1( key ), QStringLiteral( "not-a-number" ) );
    REQUIRE_THROWS_WITH( sicnu::agent::handleDataPlatformTool( QStringLiteral( "dataset:leakage_audit" ), args ),
                         Catch::Matchers::ContainsSubstring( std::string( key ) + " must be a number" ) );
  }
}

TEST_CASE( "leakage audit: point samples contribute degenerate bounds [F-S-agent-02-06]",
           "[w4-06][agent][data-platform]" )
{
  W406DataFixture fx;
  const QVariantMap result = sicnu::agent::handleDataPlatformTool(
      QStringLiteral( "dataset:leakage_audit" ), fx.auditArgs() );
  CHECK( result.value( QStringLiteral( "bounds_unknown_count" ) ).toInt() == 0 );
}

TEST_CASE( "experiment inspect: a failed run listing is an error [F-S-agent-02-07]",
           "[w4-06][agent][data-platform]" )
{
  W406ExperimentFixture fx;
  fx.hideRunsTable();
  REQUIRE_THROWS_WITH( sicnu::agent::handleDataPlatformTool( QStringLiteral( "experiment:inspect" ),
                                                             fx.inspectArgs() ),
                       Catch::Matchers::ContainsSubstring( "run listing failed" ) );
}

TEST_CASE( "experiment compare: dataset_db is a declared optional input [R1-agent-P3-20]",
           "[w4-06][agent][data-platform]" )
{
  bool found = false;
  for ( const auto &def : sicnu::agent::dataPlatformToolDefs() )
  {
    if ( std::string( def.name ) != "experiment:compare" )
      continue;
    for ( const auto &input : def.inputs )
    {
      if ( std::string( input.name ) == "dataset_db" )
      {
        found = true;
        CHECK_FALSE( input.required );
      }
    }
  }
  CHECK( found );
}

TEST_CASE( "interaction tools: exports use deterministic name order [R1-agent-P3-56]",
           "[w4-06][agent][interaction]" )
{
  W406InteractionRegistryGuard guard;
  auto addTool = []( const std::string &name ) {
    sicnu::agent::InteractionToolDefinition def;
    def.name = name;
    def.displayName = name;
    def.category = "view";
    def.description = "ordering fixture";
    def.inputSchema = Json::Value( Json::objectValue );
    def.handler = []( const Json::Value & ) { return Json::Value( Json::objectValue ); };
    sicnu::agent::InteractionToolRegistry::instance().registerTool( std::move( def ) );
  };
  addTool( "view:zeta" );
  addTool( "view:alpha" );
  addTool( "view:middle" );

  const Json::Value exported = sicnu::agent::InteractionToolRegistry::instance().exportOpenAiToolDefinitions();
  REQUIRE( exported.size() == 3 );
  CHECK( exported[0]["function"]["name"].asString() == "view_alpha" );
  CHECK( exported[1]["function"]["name"].asString() == "view_middle" );
  CHECK( exported[2]["function"]["name"].asString() == "view_zeta" );

  const std::string catalog = sicnu::agent::InteractionToolRegistry::instance().exportSystemPromptCatalog();
  const auto alpha = catalog.find( "`view:alpha`" );
  const auto middle = catalog.find( "`view:middle`" );
  const auto zeta = catalog.find( "`view:zeta`" );
  REQUIRE( alpha != std::string::npos );
  REQUIRE( middle != std::string::npos );
  REQUIRE( zeta != std::string::npos );
  CHECK( alpha < middle );
  CHECK( middle < zeta );
}

TEST_CASE( "lab file checks: invalid params are usage errors [F-S-agent-03-06]",
           "[w4-06][agent][lab]" )
{
  sicnu::agent::LabKernelSpec spec;
  spec.id = QStringLiteral( "file-usage" );
  spec.kind = QStringLiteral( "file_check" );
  spec.params = Json::Value( Json::objectValue );
  std::map<QString, sicnu::agent::LabKernelOutcome> outcomes;
  QString usageError;
  CHECK_FALSE( sicnu::agent::runLabFileChecks( QStringLiteral( "artifact.json" ), { spec },
                                               QString(), outcomes, &usageError ) );
  CHECK( usageError.contains( QStringLiteral( "file_check requires" ) ) );
  CHECK( outcomes.empty() );
}

TEST_CASE( "lab band layout: empty explicit bands are a usage error [F-S-agent-03-07]",
           "[w4-06][agent][lab]" )
{
  Json::Value params( Json::objectValue );
  params["min_valid_fraction"] = 0.5;
  params["bands"] = Json::Value( Json::arrayValue );
  QString error;
  CHECK_FALSE( sicnu::agent::validateLabKernelParams( QStringLiteral( "band_layout" ), params,
                                                      &error ) );
  CHECK( error.contains( QStringLiteral( "non-empty array" ) ) );
}

TEST_CASE( "leakage audit view is bounded and refuses unbounded materialization [AG-02-F03]",
           "[w4-06][agent][data-platform]" )
{
  // AG-02-F03: the inline audit view materializes every sample; the cap is a
  // typed refusal (never a partial audit). Pinned as a source contract — a
  // functional case would need a 100k-row store fixture.
  const QString path = QStringLiteral( CMAKE_SOURCE_DIR )
                       + QStringLiteral( "/src/agent/data_platform_tools.cpp" );
  QFile source( path );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  const QByteArray text = source.readAll();
  REQUIRE( text.contains( "kMaxAuditSamples" ) );
  REQUIRE( text.contains( "refuses unbounded materialization" ) );
}

TEST_CASE( "spatial failure output survives the MCP boundary [AG-10-F02]", "[w4-06][agent][mcp]" )
{
  // AG-10-F02 (MCP leg): the spatial dispatch forwards the failing tool's
  // partial output through McpToolError.toolData into the tool result's
  // structuredContent — pinned as a source contract (a functional case needs
  // a live McpServer socket).
  const QString path = QStringLiteral( CMAKE_SOURCE_DIR ) + QStringLiteral( "/src/agent/mcp_server.cpp" );
  QFile source( path );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  const QByteArray text = source.readAll();
  REQUIRE( text.contains( "err.toolData = sicnu::processing::jsonValueToVariant(result.output)" ) );
  REQUIRE( text.contains( "callResult[QStringLiteral(\"structuredContent\")] = toolData;" ) );
}
