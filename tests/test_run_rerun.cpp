/***************************************************************************
  tests/test_run_rerun.cpp — GOAL 04 WP C: one-click rerun semantics.

  Seams under test (public surface only):
  * rerunParams reconstructs typed parameters from the sanitized summary
  * rerunDrifts lists the schema drift against the CURRENT descriptor
    (unregistered algorithm / missing required parameter / changed type)
    and reports no drift for a compatible schema
  * submitRerun resubmits through TaskCenter::enqueueTask (the original
    seam — no new execution path) with surface "gui", and the terminal
    hook then records the rerun as its own execution
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>
#include "support/task_center_lifecycle.h"

#include <QApplication>
#include <QTemporaryDir>
#include <QVariantMap>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>
#include <thread>

#include "app/dialogs/run_history_dialog.h"
#include "jobs/job_engine.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/run_record_store.h"
#include "processing/framework/task_center.h"

#include <json/json.h>

namespace
{

void ensureApplication()
{
    if ( QApplication::instance() )
        return;
    static int argc = 1;
    static char applicationName[] = "test_run_rerun";
    static char *argv[] = { applicationName, nullptr };
    static QApplication application( argc, argv );
    ( void ) application;
}

/// RAII singleton hygiene — every test ends provider-less with a closed store.
class StoreGuard
{
  public:
    ~StoreGuard()
    {
        sicnu::run_history::setRunRecordWarningSink( {} );
        sicnu::run_history::setRunRecordStorePathProvider( {} );
        sicnu::run_history::RunRecordStore::instance().close();
        sicnu::run_history::RunRecordStore::instance().resetOpenState();
    }
};

sicnu::processing::AlgorithmDescriptor descriptorWithInputs()
{
    sicnu::processing::AlgorithmDescriptor descriptor;
    descriptor.id = "stub:rerun_ok";
    sicnu::processing::PortDescriptor input;
    input.name = "input";
    input.required = true;
    descriptor.inputs.push_back( input );
    sicnu::processing::PortDescriptor optionalMask;
    optionalMask.name = "mask";
    optionalMask.required = false;
    descriptor.inputs.push_back( optionalMask );
    return descriptor;
}

sicnu::run_history::RunRecord rerunRecord()
{
    sicnu::run_history::RunRecord record;
    record.executionId = "task-100";
    record.algorithmId = "stub:rerun_ok";
    record.status = "completed";
    record.startedAtMs = 1000;
    record.finishedAtMs = 2000;
    record.paramSummary = {
        { "input", "string", "scene.tif" },
        { "threshold", "number", "0.35" },
        { "enabled", "boolean", "true" },
    };
    record.surface = sicnu::run_history::RunSurface::Gui;
    return record;
}

} // namespace

TEST_CASE( "rerunParams reconstructs typed parameters from the summary",
           "[run_history][rerun]" )
{
    ensureApplication();
    const QVariantMap params = sicnu::app::RunHistoryDialog::rerunParams( rerunRecord() );
    REQUIRE( params.size() == 3 );
    REQUIRE( params["input"].toString() == QStringLiteral( "scene.tif" ) );
    REQUIRE( params["threshold"].toDouble() == 0.35 );
    REQUIRE( params["enabled"].toBool() );
}

TEST_CASE( "rerunDrifts lists schema drift against the current descriptor",
           "[run_history][rerun][drift]" )
{
    ensureApplication();

    // Unregistered algorithm → one truthful drift entry.
    sicnu::run_history::RunRecord unregistered = rerunRecord();
    unregistered.algorithmId = "stub:deleted_algorithm";
    const QStringList unregisteredDrifts =
        sicnu::app::RunHistoryDialog::rerunDrifts( unregistered, nullptr );
    REQUIRE( unregisteredDrifts.size() == 1 );
    REQUIRE( unregisteredDrifts[0].contains( QStringLiteral( "no longer registered" ) ) );

    sicnu::processing::AlgorithmDescriptor descriptor = descriptorWithInputs();

    // Compatible schema → no drift (optional ports absent are not a drift).
    REQUIRE( sicnu::app::RunHistoryDialog::rerunDrifts( rerunRecord(), &descriptor ).isEmpty() );

    // Missing required input port.
    sicnu::run_history::RunRecord missingInput = rerunRecord();
    missingInput.paramSummary.erase(
        std::remove_if( missingInput.paramSummary.begin(), missingInput.paramSummary.end(),
                        []( const auto &entry ) { return entry.name == "input"; } ),
        missingInput.paramSummary.end() );
    const QStringList missingDrifts =
        sicnu::app::RunHistoryDialog::rerunDrifts( missingInput, &descriptor );
    REQUIRE( missingDrifts.size() == 1 );
    REQUIRE( missingDrifts[0].contains( QStringLiteral( "'input'" ) ) );

    // Drifted port value type (recorded number, ports take path strings).
    sicnu::run_history::RunRecord typeDrift = rerunRecord();
    for ( auto &entry : typeDrift.paramSummary )
        if ( entry.name == "input" )
            entry.type = "number";
    const QStringList typeDrifts =
        sicnu::app::RunHistoryDialog::rerunDrifts( typeDrift, &descriptor );
    REQUIRE( typeDrifts.size() == 1 );
    REQUIRE( typeDrifts[0].contains( QStringLiteral( "'input'" ) ) );
}

TEST_CASE( "Non-reproducible recorded values become drifts and are omitted from the resubmission",
           "[run_history][rerun][drift]" )
{
    ensureApplication();

    // Reviews 2-P1-1 / 2-P2-5: a basename-reduced path cannot reproduce the
    // original absolute path, and null/array/object/redacted placeholders are
    // not parameters at all — every one of them is surfaced in the drift list
    // (confirm dialog, Cancel default) and omitted from the submitted map.
    sicnu::run_history::RunRecord record = rerunRecord();
    for ( auto &entry : record.paramSummary )
        if ( entry.name == "input" )
            entry.pathReduced = true;
    record.paramSummary.push_back( { "mask", "null", "(null)", false } );
    record.paramSummary.push_back( { "bands", "array", "[array:2]", false } );
    record.paramSummary.push_back( { "api_key", "string", "[redacted]", false } );

    sicnu::processing::AlgorithmDescriptor descriptor = descriptorWithInputs();
    const QStringList drifts = sicnu::app::RunHistoryDialog::rerunDrifts( record, &descriptor );
    REQUIRE( drifts.size() == 4 );
    REQUIRE( drifts.join( QLatin1Char( '\n' ) )
                 .contains( QStringLiteral( "'input'" ) ) );
    REQUIRE( drifts.join( QLatin1Char( '\n' ) )
                 .contains( QStringLiteral( "'mask'" ) ) );
    REQUIRE( drifts.join( QLatin1Char( '\n' ) )
                 .contains( QStringLiteral( "'bands'" ) ) );
    REQUIRE( drifts.join( QLatin1Char( '\n' ) )
                 .contains( QStringLiteral( "'api_key'" ) ) );

    const QVariantMap params = sicnu::app::RunHistoryDialog::rerunParams( record );
    REQUIRE( params.size() == 3 ); // input + threshold + enabled
    REQUIRE_FALSE( params.contains( QStringLiteral( "mask" ) ) );
    REQUIRE_FALSE( params.contains( QStringLiteral( "bands" ) ) );
    REQUIRE_FALSE( params.contains( QStringLiteral( "api_key" ) ) );
    REQUIRE( params["input"].toString() == QStringLiteral( "scene.tif" ) );
}

TEST_CASE( "submitRerun resubmits through TaskCenter and the rerun lands as its own record",
           "[run_history][rerun][taskcenter]" )
{
    ensureApplication();
    StoreGuard guard;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string dbPath = dir.filePath( QStringLiteral( "gov.db" ) ).toStdString();

    sicnu::processing::AtomicAlgorithmRegistry::instance().reset();
    class RerunStubAdapter : public sicnu::processing::AtomicAlgorithmAdapter
    {
      public:
        std::string algorithmId() const override { return "stub:rerun_ok"; }
        sicnu::processing::AlgorithmDescriptor descriptor() const override
        {
            return descriptorWithInputs();
        }
        Json::Value execute( const Json::Value &params,
                             sicnu::processing::ProgressCallback,
                             std::function<bool()> ) override
        {
            Json::Value result( Json::objectValue );
            result["status"] = "ok";
            result["echo"] = params;
            return result;
        }
    };
    sicnu::processing::AtomicAlgorithmRegistry::instance().registerAdapter(
        std::make_shared<RerunStubAdapter>() );
    // Host-installed fallback bridge (ADR 0062) — see test_run_record_store.
    sicnu::jobs::JobEngine::instance().setFallbackExecutor(
        []( const sicnu::jobs::JobRequest &req,
            sicnu::operators::RSOperatorContext &ctx )
        {
            const auto adapter =
                sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(
                    req.algorithmId );
            if ( !adapter )
                throw std::runtime_error( "Unknown algorithm: " + req.algorithmId );
            return adapter->execute(
                req.params,
                [&ctx]( int percent, const std::string &message )
                { ctx.reportProgress( percent / 100.0, message ); },
                [&ctx]() { return ctx.isCancelled(); } );
        } );

    sicnu::run_history::RunRecordStore &store = sicnu::run_history::RunRecordStore::instance();
    REQUIRE( store.open( dbPath ) );
    REQUIRE( store.append( rerunRecord() ) > 0 );

    sicnu::app::RunHistoryDialog dialog;
    const long taskId = dialog.submitRerun( rerunRecord() );
    REQUIRE( taskId > 0 );
    REQUIRE( taskId != 100 ); // a NEW execution identity, not the recorded one

    // The rerun goes through the ORIGINAL submission seam: TaskCenter owns
    // the task and the terminal hook records it as its own execution with
    // the reconstructed parameters.
    const sicnu::AlgorithmTaskInfo info =
        sicnu::TaskCenter::instance().waitForTask( taskId, std::chrono::seconds( 60 ) );
    INFO( "task error: [" << info.errorMessage.toStdString() << "]" );
    REQUIRE( info.status == sicnu::TaskStatus::Completed );
    REQUIRE( info.parameterMap["input"].toString() == QStringLiteral( "scene.tif" ) );
    REQUIRE( info.parameterMap["threshold"].toDouble() == 0.35 );

    std::optional<sicnu::run_history::RunRecord> rerunRecordWritten;
    for ( int i = 0; i < 500 && !rerunRecordWritten.has_value(); ++i )
    {
        rerunRecordWritten = store.find( "task-" + std::to_string( taskId ) );
        if ( !rerunRecordWritten.has_value() )
            std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
    }
    REQUIRE( rerunRecordWritten.has_value() );
    REQUIRE( rerunRecordWritten->algorithmId == "stub:rerun_ok" );
    REQUIRE( rerunRecordWritten->surface == sicnu::run_history::RunSurface::Gui );
    // The original record is untouched — rerun creates a sibling, never
    // rewrites history.
    REQUIRE( store.find( "task-100" )->finishedAtMs == 2000 );
}
