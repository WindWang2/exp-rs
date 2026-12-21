// test_results_panel.cpp — Outputs management track (GOAL 05 / WP-C):
// grouping, filtering and the action-state contract of the Dock outputs
// panel (including the disabled discard for lineage-referenced artifacts).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QPushButton>
#include <QTreeView>

#include "agent/widgets/results_panel_model.h"
#include "agent/widgets/results_panel_widget.h"
#include "processing/framework/output_catalog.h"

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_results_panel";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "results-panel" ) );
}

sicnu::outputs::OutputRecord makeRecord( const std::string &executionId,
                                         const std::string &assetId,
                                         long long completedAtMs,
                                         sicnu::outputs::OutputState state =
                                             sicnu::outputs::OutputState::Committed,
                                         bool referenced = false )
{
    sicnu::outputs::OutputRecord record;
    record.executionId = executionId;
    record.assetId = assetId;
    record.path = "/data/" + assetId + ".tif";
    record.displayName = assetId;
    record.kind = "raster";
    record.state = state;
    record.sizeBytes = 2048;
    record.completedAtMs = completedAtMs;
    record.lineageReferenced = referenced;
    return record;
}

} // namespace

TEST_CASE( "ResultsPanelModel groups by execution and applies filters",
           "[outputs][results_panel]" )
{
    ensureApp();
    sicnu::agent::ResultsPanelModel model;
    QVector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-2", "bbb", 2000 ) );
    records.push_back( makeRecord( "task-1", "aaa", 1000 ) );
    records.push_back( makeRecord( "task-2", "abc", 2100 ) );
    records.push_back( makeRecord( "task-3", "ghost", 3000,
                                   sicnu::outputs::OutputState::Orphaned ) );
    model.setRecords( records );

    SECTION( "two runs appear as groups, newest first" )
    {
        REQUIRE( model.rowCount() == 3 );
        REQUIRE( model.data( model.index( 0, 0 ), sicnu::agent::ResultsPanelModel::ExecutionIdRole ).toString()
                 == QStringLiteral( "task-3" ) );
        REQUIRE( model.rowCount( model.index( 0, 0 ) ) == 1 ); // task-3
        REQUIRE( model.rowCount( model.index( 1, 0 ) ) == 2 ); // task-2 (bbb, abc)
        REQUIRE( model.rowCount( model.index( 2, 0 ) ) == 1 ); // task-1
    }

    SECTION( "text filter matches name/path/execution" )
    {
        model.applyFilter( QStringLiteral( "task-2" ), QString() );
        REQUIRE( model.rowCount() == 1 );
        REQUIRE( model.rowCount( model.index( 0, 0 ) ) == 2 );
    }

    SECTION( "state filter keeps only the matching records" )
    {
        model.applyFilter( QString(), QStringLiteral( "orphaned" ) );
        REQUIRE( model.rowCount() == 1 );
        REQUIRE( model.data( model.index( 0, 0, model.index( 0, 0 ) ),
                             sicnu::agent::ResultsPanelModel::StateRole )
                     .toString() == QStringLiteral( "orphaned" ) );
    }

    SECTION( "child rows carry action roles" )
    {
        const QModelIndex groupIndex = model.index( 1, 0 ); // task-2
        const QModelIndex child = model.index( 0, 0, groupIndex );
        REQUIRE( model.data( child, sicnu::agent::ResultsPanelModel::AssetIdRole ).toString()
                 == QStringLiteral( "bbb" ) );
        REQUIRE( model.data( child, sicnu::agent::ResultsPanelModel::PathRole ).toString()
                 == QStringLiteral( "/data/bbb.tif" ) );
        REQUIRE( model.data( child, sicnu::agent::ResultsPanelModel::LineageReferencedRole ).toBool() == false );
    }
}

TEST_CASE( "ResultsPanelWidget gates the discard action on lineage references",
           "[outputs][results_panel]" )
{
    ensureApp();
    sicnu::agent::ResultsPanelWidget panel;
    REQUIRE( panel.objectName() == QStringLiteral( "OutputsTab" ) );

    QVector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-1", "free", 1000 ) );
    records.push_back( makeRecord( "task-1", "referenced", 900,
                                   sicnu::outputs::OutputState::Committed, /*referenced=*/true ) );
    panel.setRecordsForTest( records );

    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );
    auto *discard = panel.findChild<QPushButton *>( QStringLiteral( "outputsDiscardBtn" ) );
    REQUIRE( discard != nullptr );
    auto *showOnMap = panel.findChild<QPushButton *>( QStringLiteral( "outputsShowOnMapBtn" ) );
    REQUIRE( showOnMap != nullptr );
    auto *openFolder = panel.findChild<QPushButton *>( QStringLiteral( "outputsOpenFolderBtn" ) );
    REQUIRE( openFolder != nullptr );
    auto *exportBtn = panel.findChild<QPushButton *>( QStringLiteral( "outputsExportBtn" ) );
    REQUIRE( exportBtn != nullptr );
    auto *copyPath = panel.findChild<QPushButton *>( QStringLiteral( "outputsCopyPathBtn" ) );
    REQUIRE( copyPath != nullptr );

    SECTION( "no selection: every record action is disabled" )
    {
        REQUIRE( !showOnMap->isEnabled() );
        REQUIRE( !openFolder->isEnabled() );
        REQUIRE( !exportBtn->isEnabled() );
        REQUIRE( !copyPath->isEnabled() );
        REQUIRE( !discard->isEnabled() );
    }

    SECTION( "selecting an unreferenced artifact enables discard" )
    {
        // The first data row is the newest record ("free").
        const QModelIndex group = tree->model()->index( 0, 0 );
        tree->setCurrentIndex( tree->model()->index( 0, 0, group ) );
        REQUIRE( showOnMap->isEnabled() );
        REQUIRE( exportBtn->isEnabled() );
        REQUIRE( discard->isEnabled() );
    }

    SECTION( "selecting a lineage-referenced artifact DISABLES discard" )
    {
        // The referenced record lives in the same run group, second row.
        const QModelIndex group = tree->model()->index( 0, 0 );
        tree->setCurrentIndex( tree->model()->index( 1, 0, group ) );
        REQUIRE( showOnMap->isEnabled() );
        REQUIRE( !discard->isEnabled() );
        REQUIRE( panel.selectionIsLineageReferenced() );
    }
}

TEST_CASE( "ResultsPanelWidget lineage click-through focuses asset and run rows",
           "[outputs][results_panel]" )
{
    ensureApp();
    sicnu::agent::ResultsPanelWidget panel;

    QVector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( "task-1", "alpha", 1000 ) );
    records.push_back( makeRecord( "task-2", "beta", 900 ) );
    panel.setRecordsForTest( records );

    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );

    SECTION( "focusAsset selects the matching output row" )
    {
        REQUIRE( panel.focusAsset( QStringLiteral( "beta" ) ) );
        const QModelIndex current = tree->currentIndex();
        REQUIRE( current.isValid() );
        REQUIRE( current.parent().isValid() ); // a record row, not the group
        REQUIRE( current.data( sicnu::agent::ResultsPanelModel::AssetIdRole ).toString()
                 == QStringLiteral( "beta" ) );
    }
    SECTION( "focusExecution lands on the run's first output row" )
    {
        REQUIRE( panel.focusExecution( QStringLiteral( "task-1" ) ) );
        const QModelIndex current = tree->currentIndex();
        REQUIRE( current.isValid() );
        REQUIRE( current.parent().isValid() );
        REQUIRE( current.data( sicnu::agent::ResultsPanelModel::ExecutionIdRole ).toString()
                 == QStringLiteral( "task-1" ) );
    }
    SECTION( "no match returns false and leaves the selection empty" )
    {
        REQUIRE_FALSE( panel.focusAsset( QStringLiteral( "ghost" ) ) );
        REQUIRE_FALSE( panel.focusExecution( QStringLiteral( "task-9" ) ) );
        REQUIRE( !tree->currentIndex().isValid() );
    }
}
