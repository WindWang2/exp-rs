/***************************************************************************
  tests/test_run_history_cross_project.cpp — GOAL 05 WP A: read-only
  cross-project run-history aggregation over the per-project governance-DB
  volumes (sicnu.run-history aggregate; the panel's "All projects" view).

  Seams under test (public surface only):
  * aggregateRunHistory merges the per-project volumes newest-first across
    projects, with per-volume records carrying their project label/path
  * the shared RunRecordFilter narrows every volume
  * an unreadable volume (garbage file, missing file, DB without the
    run-history table) is skipped and reported — the other volumes still
    aggregate
  * aggregation never writes any volume (byte-identical DB files)
  * per-volume and per-aggregation caps (perVolumeLimit / maxVolumes)
  * defaultAggregateVolumes derives the volume list from a session dir's
    recent projects plus the current store path, deduped by DB path
  * the panel's "All projects" toggle swaps in the aggregate model, marks
    unreadable volumes on the count label, disables the write buttons
    (pin/rerun/outputs stay read-only on aggregate rows) and offers the
    jump-to-project seam (jumpToProjectRequested)
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QAbstractItemModel>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTableView>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "support/sicnu_test_portability.h"

#include <sqlite3.h>

#include "app/dialogs/run_history_dialog.h"
#include "app/run_history/run_history_aggregate_model.h"
#include "app/session/recent_projects.h"
#include "processing/framework/run_record_export.h"
#include "processing/framework/run_record_store.h"

namespace fs = std::filesystem;
using sicnu::run_history::AggregateOptions;
using sicnu::run_history::AggregateRunRecord;
using sicnu::run_history::AggregateVolume;
using sicnu::run_history::AggregateResult;
using sicnu::run_history::aggregateRunHistory;
using sicnu::run_history::RunRecord;
using sicnu::run_history::RunRecordFilter;
using sicnu::run_history::RunRecordStore;
using sicnu::run_history::RunSurface;

namespace
{

int g_dirCounter = 0;

std::string uniqueDir()
{
    return ( fs::temp_directory_path()
             / ( "sicnu-cross-project-test-"
                 + std::to_string( static_cast<int>( sicnu_test::pid() ) ) + "-"
                 + std::to_string( g_dirCounter++ ) ) )
        .string();
}

RunRecord makeRecord( const std::string &executionId, const std::string &algorithmId,
                      const std::string &status, long long finishedAtMs,
                      RunSurface surface = RunSurface::Gui )
{
    RunRecord record;
    record.executionId = executionId;
    record.algorithmId = algorithmId;
    record.status = status;
    record.startedAtMs = finishedAtMs - 5000;
    record.finishedAtMs = finishedAtMs;
    record.surface = surface;
    return record;
}

/// Seeds one volume DB (real store write path) and returns its path.
std::string seedVolume( const std::string &dir, const std::string &name,
                        const std::vector<RunRecord> &records )
{
    fs::create_directories( dir );
    const std::string dbPath = ( fs::path( dir ) / ( name + ".governance.db" ) ).string();
    RunRecordStore store;
    REQUIRE( store.open( dbPath ) );
    for ( const RunRecord &record : records )
        REQUIRE( store.append( record ) > 0 );
    store.close();
    return dbPath;
}

std::vector<char> fileBytes( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    return std::vector<char>( ( std::istreambuf_iterator<char>( in ) ),
                              std::istreambuf_iterator<char>() );
}

void ensureApplication()
{
    if ( QApplication::instance() )
        return;
    static int argc = 1;
    static char applicationName[] = "test_run_history_cross_project";
    static char *argv[] = { applicationName, nullptr };
    static QApplication application( argc, argv );
    ( void ) application;
}

/// RAII singleton hygiene — every test ends provider-less with a closed store.
class InstanceGuard
{
  public:
    ~InstanceGuard()
    {
        sicnu::run_history::setRunRecordWarningSink( {} );
        sicnu::run_history::setRunRecordStorePathProvider( {} );
        sicnu::run_history::RunRecordStore::instance().close();
        sicnu::run_history::RunRecordStore::instance().resetOpenState();
    }
};

} // namespace

TEST_CASE( "aggregation merges volumes newest-first across projects", "[run_history_cross_project]" )
{
    InstanceGuard guard;
    const std::string dirA = uniqueDir();
    const std::string dirB = uniqueDir();
    const std::string dbA = seedVolume( dirA, "alpha", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
        makeRecord( "task-2", "rs:pca", "failed", 3000 ),
    } );
    const std::string dbB = seedVolume( dirB, "beta", {
        makeRecord( "task-3", "rs:kmeans", "completed", 2000, RunSurface::Cli ),
        makeRecord( "task-4", "rs:ndvi", "completed", 4000, RunSurface::Mcp ),
    } );

    const AggregateResult result = aggregateRunHistory(
        { { dbA, dirA + "/alpha.qgz", "alpha" }, { dbB, dirB + "/beta.qgz", "beta" } },
        {} );

    REQUIRE( result.volumes.size() == 2 );
    REQUIRE( result.unreadableCount() == 0 );
    REQUIRE( result.merged.size() == 4 );
    // Newest first across the volumes, ties broken per store order.
    CHECK( result.merged[0].record.executionId == "task-4" );
    CHECK( result.merged[0].projectLabel == "beta" );
    CHECK( result.merged[1].record.executionId == "task-2" );
    CHECK( result.merged[1].projectLabel == "alpha" );
    CHECK( result.merged[2].record.executionId == "task-3" );
    CHECK( result.merged[3].record.executionId == "task-1" );
    // Per-volume results keep their own provenance too.
    CHECK( result.volumes[0].projectPath == dirA + "/alpha.qgz" );
    CHECK( result.volumes[1].records.size() == 2 );
}

TEST_CASE( "the shared filter narrows every volume", "[run_history_cross_project]" )
{
    InstanceGuard guard;
    const std::string dirA = uniqueDir();
    const std::string dirB = uniqueDir();
    const std::string dbA = seedVolume( dirA, "alpha", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
        makeRecord( "task-2", "rs:pca", "failed", 3000 ),
    } );
    const std::string dbB = seedVolume( dirB, "beta", {
        makeRecord( "task-3", "rs:ndvi", "completed", 2000 ),
        makeRecord( "task-4", "rs:pca", "canceled", 4000 ),
    } );

    RunRecordFilter filter;
    filter.statuses = { "completed" };
    filter.algorithms = { "rs:ndvi" };
    AggregateOptions options;
    options.filter = filter;

    const AggregateResult result = aggregateRunHistory(
        { { dbA, "p://a", "alpha" }, { dbB, "p://b", "beta" } }, options );

    REQUIRE( result.merged.size() == 2 );
    CHECK( result.merged[0].record.executionId == "task-3" );
    CHECK( result.merged[1].record.executionId == "task-1" );
}

TEST_CASE( "unreadable volumes are skipped and reported, others still aggregate",
           "[run_history_cross_project]" )
{
    InstanceGuard guard;
    const std::string dirGood = uniqueDir();
    const std::string dirGarbage = uniqueDir();
    const std::string dbGood = seedVolume( dirGood, "good", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
    } );
    fs::create_directories( dirGarbage );
    const std::string dbGarbage = ( fs::path( dirGarbage ) / "garbage.governance.db" ).string();
    {
        std::ofstream out( dbGarbage, std::ios::binary );
        out << "definitely not a sqlite database";
    }
    const std::string dbMissing = ( fs::path( dirGarbage ) / "missing.governance.db" ).string();
    // A valid SQLite file WITHOUT the run-history table is also unreadable
    // (created with raw sqlite: the store's open() would add the table).
    const std::string dbNoTable = ( fs::path( dirGarbage ) / "notable.governance.db" ).string();
    {
        sqlite3 *raw = nullptr;
        REQUIRE( sqlite3_open_v2( dbNoTable.c_str(), &raw,
                                  SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                                  nullptr ) == SQLITE_OK );
        char *error = nullptr;
        REQUIRE( sqlite3_exec( raw, "CREATE TABLE other_stuff (id INTEGER)",
                               nullptr, nullptr, &error ) == SQLITE_OK );
        sqlite3_free( error );
        sqlite3_close( raw );
    }

    const AggregateResult result = aggregateRunHistory(
        { { dbGarbage, "p://g", "garbage" },
          { dbGood, "p://ok", "good" },
          { dbMissing, "p://m", "missing" },
          { dbNoTable, "p://n", "notable" } },
        {} );

    REQUIRE( result.unreadableCount() == 3 );
    REQUIRE( result.merged.size() == 1 );
    CHECK( result.merged[0].record.executionId == "task-1" );
    CHECK( result.merged[0].projectLabel == "good" );
    // Every unreadable volume carries a non-empty reason.
    int reported = 0;
    for ( const auto &volume : result.volumes )
    {
        if ( volume.readable )
            continue;
        CHECK( !volume.error.empty() );
        ++reported;
    }
    CHECK( reported == 3 );
}

TEST_CASE( "aggregation never writes any volume", "[run_history_cross_project]" )
{
    InstanceGuard guard;
    const std::string dirA = uniqueDir();
    const std::string dirB = uniqueDir();
    const std::string dbA = seedVolume( dirA, "alpha", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
    } );
    const std::string dbB = seedVolume( dirB, "beta", {
        makeRecord( "task-2", "rs:pca", "failed", 2000 ),
    } );

    const std::vector<char> beforeA = fileBytes( dbA );
    const std::vector<char> beforeB = fileBytes( dbB );
    REQUIRE( !beforeA.empty() );

    ( void )aggregateRunHistory(
        { { dbA, "p://a", "alpha" }, { dbB, "p://b", "beta" } }, {} );
    // Repeat: an aggregation over the same volumes must stay inert too.
    ( void )aggregateRunHistory(
        { { dbA, "p://a", "alpha" }, { dbB, "p://b", "beta" } }, {} );

    CHECK( fileBytes( dbA ) == beforeA );
    CHECK( fileBytes( dbB ) == beforeB );
}

TEST_CASE( "per-volume and per-aggregation caps hold", "[run_history_cross_project]" )
{
    InstanceGuard guard;
    const std::string dirA = uniqueDir();
    std::vector<RunRecord> many;
    for ( int i = 0; i < 5; ++i )
        many.push_back( makeRecord( "task-" + std::to_string( i ), "rs:ndvi",
                                    "completed", 1000 * ( i + 1 ) ) );
    const std::string dbA = seedVolume( dirA, "alpha", many );

    AggregateOptions options;
    options.perVolumeLimit = 3;
    const AggregateResult result = aggregateRunHistory( { { dbA, "p://a", "alpha" } }, options );
    REQUIRE( result.merged.size() == 3 );
    CHECK( result.merged[0].record.executionId == "task-4" );
    CHECK( result.merged[2].record.executionId == "task-2" );

    const AggregateResult capped = aggregateRunHistory(
        { { dbA, "p://a", "a" }, { dbA, "p://a2", "a2" }, { dbA, "p://a3", "a3" } },
        AggregateOptions{ {}, 1000, 2 } );
    CHECK( capped.volumes.size() == 2 );
}

TEST_CASE( "empty input aggregates to empty", "[run_history_cross_project]" )
{
    InstanceGuard guard;
    const AggregateResult result = aggregateRunHistory( {}, {} );
    CHECK( result.volumes.empty() );
    CHECK( result.merged.empty() );
    CHECK( result.unreadableCount() == 0 );
}

TEST_CASE( "defaultAggregateVolumes derives recent projects plus the current store, deduped",
           "[run_history_cross_project]" )
{
    InstanceGuard guard;
    ensureApplication();
    const QTemporaryDir session;
    const std::string sessionDir = session.path().toStdString();
    const std::string projectA = ( fs::path( uniqueDir() ) / "alpha.qgz" ).string();
    const std::string projectB = ( fs::path( uniqueDir() ) / "beta.qgs" ).string();
    { fs::create_directories( fs::path( projectA ).parent_path() ); std::ofstream{ projectA }; }
    { fs::create_directories( fs::path( projectB ).parent_path() ); std::ofstream{ projectB }; }
    REQUIRE( sicnu::app::session::RecentProjects::recordOpen( sessionDir, projectA, 1000 ) );
    REQUIRE( sicnu::app::session::RecentProjects::recordOpen( sessionDir, projectB, 2000 ) );

    // The current store is alpha's governance DB — it must appear exactly once.
    const std::string currentStore =
        ( fs::path( projectA ).parent_path() / "alpha.governance.db" ).string();
    const std::vector<AggregateVolume> volumes =
        sicnu::app::defaultAggregateVolumes( sessionDir, currentStore );

    REQUIRE( volumes.size() == 2 );
    CHECK( volumes[0].projectPath == projectB ); // newest first
    CHECK( volumes[0].projectLabel == "beta" );
    CHECK( volumes[0].dbPath ==
           ( fs::path( projectB ).parent_path() / "beta.governance.db" ).string() );
    CHECK( volumes[1].projectPath == projectA );
    CHECK( volumes[1].dbPath == currentStore );
}

TEST_CASE( "the All-projects toggle swaps in the aggregate model and read-only behaviour",
           "[run_history_cross_project]" )
{
    InstanceGuard guard;
    ensureApplication();
    const std::string dirA = uniqueDir();
    const std::string dirB = uniqueDir();
    const std::string dbA = seedVolume( dirA, "alpha", {
        makeRecord( "task-1", "rs:ndvi", "completed", 1000 ),
    } );
    const std::string dbB = seedVolume( dirB, "beta", {
        makeRecord( "task-2", "rs:pca", "failed", 2000 ),
    } );
    const std::string garbageDb = ( fs::path( uniqueDir() ) / "bad.governance.db" ).string();
    { std::ofstream out( garbageDb, std::ios::binary ); out << "not sqlite"; }

    sicnu::app::RunHistoryDialog dialog;
    bool jumpRequested = false;
    QString jumpedTo;
    QObject::connect( &dialog, &sicnu::app::RunHistoryDialog::jumpToProjectRequested,
                      [&]( const QString &path )
                      {
                          jumpRequested = true;
                          jumpedTo = path;
                      } );
    dialog.setAggregateVolumesProvider( [&]
    {
        return std::vector<AggregateVolume>{
            { dbA, dirA + "/alpha.qgz", "alpha" },
            { dbB, dirB + "/beta.qgz", "beta" },
            { garbageDb, "/tmp/bad.qgz", "bad" } };
    } );

    auto *table = dialog.findChild<QTableView *>( "runHistoryTableView" );
    auto *check = dialog.findChild<QCheckBox *>( "runHistoryAllProjectsCheck" );
    auto *count = dialog.findChild<QLabel *>( "runHistoryCountLabel" );
    auto *pin = dialog.findChild<QPushButton *>( "runHistoryPinButton" );
    auto *rerun = dialog.findChild<QPushButton *>( "runHistoryRerunButton" );
    auto *outputs = dialog.findChild<QPushButton *>( "runHistoryOutputsButton" );
    auto *jump = dialog.findChild<QPushButton *>( "runHistoryJumpButton" );
    auto *prune = dialog.findChild<QPushButton *>( "runHistoryPruneButton" );
    auto *exportButton = dialog.findChild<QPushButton *>( "runHistoryExportButton" );
    REQUIRE( table );
    REQUIRE( check );
    REQUIRE( count );
    REQUIRE( pin );
    REQUIRE( rerun );
    REQUIRE( outputs );
    REQUIRE( jump );
    REQUIRE( prune );
    REQUIRE( exportButton );

    // Aggregate mode: the merged projection, the unreadable annotation,
    // disabled writes and the enabled jump seam.
    check->setChecked( true );
    dialog.refreshForTests();
    auto *aggregateModel = table->model();
    REQUIRE( aggregateModel );
    CHECK( aggregateModel->rowCount() == 2 );
    CHECK( aggregateModel->columnCount() == 8 ); // Project + the seven columns
    CHECK( count->text().toStdString().find( "1" ) != std::string::npos );
    CHECK_FALSE( pin->isEnabled() );
    CHECK_FALSE( rerun->isEnabled() );
    CHECK_FALSE( outputs->isEnabled() );
    CHECK( jump->isEnabled() );
    // Aggregate stays read-only: cleanup refuses, export (a read) remains.
    CHECK_FALSE( prune->isEnabled() );
    CHECK( exportButton->isEnabled() );

    // Select the newest row and jump to its project.
    table->selectRow( 0 );
    auto *aggregate = qobject_cast<sicnu::app::RunHistoryAggregateModel *>( aggregateModel );
    REQUIRE( aggregate );
    CHECK( aggregate->recordAtRow( 0 )->record.executionId == "task-2" );
    jump->click();
    CHECK( jumpRequested );
    CHECK( jumpedTo.toStdString() == dirB + "/beta.qgz" );

    // Back to the single-project view: writes re-enable (provider-less store,
    // so pin stays inert but the buttons return to the interactive state).
    check->setChecked( false );
    dialog.refreshForTests();
    CHECK( table->model() != aggregateModel );
}
