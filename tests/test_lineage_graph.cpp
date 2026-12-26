// test_lineage_graph.cpp — Outputs management phase 4 (WP D): the lineage
// graph. buildLineageGraphData assembles 输入 → 运行 → 产物 → 下游运行 from
// the governance mirror + provenance (dedup, cycle-safe, most-recent-run
// default, node ceiling with same-run output folding); the widget paints
// palette-neutrally and translates clicks into nodeActivated (offscreen).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include "agent/runtime/agent_tool_host.h"
#include "agent/widgets/lineage_graph_widget.h"
#include "data/data_manager.h"
#include "data/governance/governance_store.h"
#include "data/governance/workspace_service.h"
#include "processing/framework/output_committer.h"
#include "processing/framework/task_center.h"
#include "support/qsettings_redirect.h"

#include <gdal.h>

#include <chrono>
#include <set>

using sicnu::data::AssetId;
using sicnu::data::AssetKind;
using sicnu::data::DataManager;
using sicnu::data::DerivationInput;
using sicnu::data::DerivationRecord;
using sicnu::AlgorithmOutputRequest;
using sicnu::OutputCommitter;

namespace
{

exprs_test::QSettingsUserRootRedirect settingsRedirect;

QString syntheticSample( const QString &name )
{
    static QTemporaryDir dir;
    const QString path = dir.path() + QLatin1Char( '/' ) + name + QStringLiteral( ".tif" );
    if ( QFile::exists( path ) )
        return path;
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 16, 16, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, 16.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALSetProjection(
        ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
            "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    GDALClose( ds );
    return path;
}

AssetId commitAsset( QTemporaryDir &dir, OutputCommitter &committer, DataManager &manager,
                     const QString &stableName, const QString &taskReference,
                     const QVector<DerivationInput> &inputs = {},
                     const QDateTime &completedAt = QDateTime() )
{
    AlgorithmOutputRequest request;
    request.kind = AssetKind::Raster;
    const QString tempPath = dir.filePath( stableName + QStringLiteral( ".scratch.tif" ) );
    REQUIRE( QFile::copy( syntheticSample( stableName ), tempPath ) );
    request.tempPath = tempPath;
    request.stablePath = dir.filePath( stableName );
    request.autoLoad = false;

    DerivationRecord derivation;
    derivation.algorithmId = QStringLiteral( "sicnu:fixture" );
    derivation.algorithmVersion = QStringLiteral( "1.0.0" );
    derivation.inputs = inputs;
    derivation.outputAssetId = AssetId();
    derivation.taskReference = taskReference;
    // The most-recent-run default orders by provenance completedAtUtc —
    // without a stamp collection falls back to the governance row's
    // updatedAtMs, which the single mirrorAllAssets pass ties for ALL
    // rows (row order would then decide, not commit time).
    derivation.completedAtUtc = completedAt.isValid() ? completedAt : QDateTime::currentDateTimeUtc();
    request.derivation = derivation;

    const sicnu::CommitResult result = committer.commit( request );
    if ( !result )
    {
        for ( const sicnu::data::Diagnostic &d : result.diagnostics() )
            std::cerr << "COMMIT-DIAG " << qPrintable( d.code ) << ": "
                      << qPrintable( d.message ) << std::endl;
    }
    REQUIRE( result );
    REQUIRE( manager.provenance( result.value() ).has_value() );
    return result.value();
}

DerivationInput inputOf( const AssetId &assetId )
{
    DerivationInput input;
    input.assetId = assetId;
    return input;
}

int countKind( const sicnu::agent::LineageGraphData &data, sicnu::agent::LineageGraphNode::Kind kind )
{
    int count = 0;
    for ( const sicnu::agent::LineageGraphNode &node : data.nodes )
        if ( node.kind == kind )
            count++;
    return count;
}

} // namespace

namespace
{
struct LineageAppStateGuard
{
    QByteArray keychain = qgetenv( "SICNU_LLM_KEYCHAIN" );
    QSettings::Format fmt = QSettings::defaultFormat();
    QString org = QCoreApplication::organizationName();
    QString app = QCoreApplication::applicationName();
    ~LineageAppStateGuard()
    {
        if ( keychain.isNull() )
            qunsetenv( "SICNU_LLM_KEYCHAIN" );
        else
            qputenv( "SICNU_LLM_KEYCHAIN", keychain );
        QSettings::setDefaultFormat( fmt );
        QCoreApplication::setOrganizationName( org );
        QCoreApplication::setApplicationName( app );
    }
};
}

TEST_CASE( "lineage graph assembles the four node kinds from provenance",
           "[agent][lineage_graph]" )
{
    static int argc = 1;
    static char appName[] = "test_lineage_graph";
    static char *argv[] = { appName, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    const LineageAppStateGuard appStateGuard{}; // TE-07-F23 (snapshot BEFORE any mutation)
    qputenv( "SICNU_LLM_KEYCHAIN", "0" );
    QSettings::setDefaultFormat( QSettings::IniFormat );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "lineage-graph" ) );
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );

    const AssetId raw = commitAsset( dir, committer, manager, QStringLiteral( "raw_scene.tif" ),
                                     QStringLiteral( "task-10" ) );
    const AssetId ndvi = commitAsset( dir, committer, manager, QStringLiteral( "ndvi_mid.tif" ),
                                      QStringLiteral( "task-11" ), { inputOf( raw ) } );
    const AssetId changeMap = commitAsset(
        dir, committer, manager, QStringLiteral( "change_map.tif" ), QStringLiteral( "task-12" ),
        { inputOf( ndvi ) } );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 3 );

    // Deterministic lineage edges (the bulk mirror does not derive them —
    // same seeding pattern as test_asset_output_tools):
    // raw_scene <- ndvi_mid <- change_map.
    sicnu::workspace::GovernanceStore::LineageEdge upstreamEdge;
    upstreamEdge.outputAssetId = ndvi.toString();
    upstreamEdge.inputAssetId = raw.toString();
    upstreamEdge.operatorId = QStringLiteral( "sicnu:fixture" );
    sicnu::workspace::GovernanceStore::LineageEdge downstreamEdge;
    downstreamEdge.outputAssetId = changeMap.toString();
    downstreamEdge.inputAssetId = ndvi.toString();
    downstreamEdge.operatorId = QStringLiteral( "sicnu:fixture" );
    REQUIRE( workspace.store().addLineageEdges( { upstreamEdge, downstreamEdge }, false ) );

    const sicnu::agent::LineageGraphData data = sicnu::agent::buildLineageGraphData(
        &manager, &workspace, QStringLiteral( "task-11" ) );
    REQUIRE( data.executionId == QStringLiteral( "task-11" ) );
    CHECK( data.totalOutputs == 1 );
    CHECK( countKind( data, sicnu::agent::LineageGraphNode::Kind::Input ) == 1 );
    CHECK( countKind( data, sicnu::agent::LineageGraphNode::Kind::Run ) == 1 );
    CHECK( countKind( data, sicnu::agent::LineageGraphNode::Kind::Output ) == 1 );
    CHECK( countKind( data, sicnu::agent::LineageGraphNode::Kind::DownstreamRun ) == 1 );
    CHECK( data.note.isEmpty() );

    // Edges: input → run → output, run → downstream run.
    CHECK( data.edges.size() == 3 );
    CHECK_FALSE( data.nodes.isEmpty() );

    // Empty selection: honest note, no nodes.
    const sicnu::agent::LineageGraphData empty =
        sicnu::agent::buildLineageGraphData( &manager, &workspace, QStringLiteral( "task-777" ) );
    CHECK( empty.nodes.isEmpty() );
    CHECK_FALSE( empty.note.isEmpty() );

    // Ceiling 3 with one input + one downstream run: inputs/runs eat the
    // whole budget, so the outputs get ZERO slots — no output nodes AND no
    // fold summary (a fold node would exceed the ceiling; R2-7), just the
    // truncation note.
    const sicnu::agent::LineageGraphData tight = sicnu::agent::buildLineageGraphData(
        &manager, &workspace, QStringLiteral( "task-11" ), /*maxNodes=*/3 );
    CHECK( tight.nodes.size() == 3 ); // run + input + downstream run
    CHECK( countKind( tight, sicnu::agent::LineageGraphNode::Kind::Output ) == 0 );
    CHECK( countKind( tight, sicnu::agent::LineageGraphNode::Kind::Run ) == 1 );
    bool hasFold = false;
    for ( const sicnu::agent::LineageGraphNode &node : tight.nodes )
        hasFold = hasFold || node.folded;
    CHECK_FALSE( hasFold );
    CHECK_FALSE( tight.note.isEmpty() );
}

TEST_CASE( "lineage graph defaults to the most recent run and folds beyond the ceiling",
           "[agent][lineage_graph]" )
{
    static int argc = 1;
    static char appName[] = "test_lineage_graph";
    static char *argv[] = { appName, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    const LineageAppStateGuard appStateGuard{}; // TE-07-F23 (snapshot BEFORE any mutation)
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "lineage-graph" ) );
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    DataManager manager;
    OutputCommitter committer( &manager );

    // TE-07-F24: inject explicit completedAt stamps instead of racing the
    // wall clock with qWait(20) — deterministic even with coarse clocks/NTP.
    const QDateTime baseStamp = QDateTime::fromMSecsSinceEpoch( 1700000000000LL, Qt::UTC );
    commitAsset( dir, committer, manager, QStringLiteral( "older_run.tif" ), QStringLiteral( "task-20" ),
                 {}, baseStamp );
    for ( int i = 0; i < 5; ++i )
        commitAsset( dir, committer, manager, QStringLiteral( "recent_%1.tif" ).arg( i ),
                     QStringLiteral( "task-21" ), {}, baseStamp.addSecs( 60 + i * 5 ) );

    sicnu::workspace::WorkspaceService workspace;
    REQUIRE( workspace.openStore( dir.filePath( QStringLiteral( "gov.db" ) ) ) );
    workspace.bindDataManager( &manager );
    REQUIRE( workspace.mirrorAllAssets() == 6 );

    SECTION( "empty executionId picks the most recent run" )
    {
        const sicnu::agent::LineageGraphData data =
            sicnu::agent::buildLineageGraphData( &manager, &workspace, QString() );
        CHECK( data.executionId == QStringLiteral( "task-21" ) );
        CHECK( data.totalOutputs == 5 );
        CHECK( countKind( data, sicnu::agent::LineageGraphNode::Kind::Output ) == 5 );
    }
    SECTION( "a tight ceiling folds same-run outputs into one summary node" )
    {
        // Ceiling 4: run node + 2 unfolded outputs + 1 folded summary
        // (3 outputs would exceed the run node + 2-output budget).
        const sicnu::agent::LineageGraphData data =
            sicnu::agent::buildLineageGraphData( &manager, &workspace, QStringLiteral( "task-21" ),
                                                 /*maxNodes=*/4 );
        CHECK_FALSE( data.note.isEmpty() ); // folding disclosed
        const int foldedNodes =
            countKind( data, sicnu::agent::LineageGraphNode::Kind::Output );
        CHECK( data.nodes.size() <= 4 );
        bool hasFold = false;
        int foldedCount = 0;
        for ( const sicnu::agent::LineageGraphNode &node : data.nodes )
            if ( node.folded )
            {
                hasFold = true;
                foldedCount = node.foldedCount;
            }
        CHECK( hasFold );
        CHECK( foldedCount == 5 - ( foldedNodes - 1 ) ); // totalOutputs minus the unfolded ones
        CHECK( data.totalOutputs == 5 );
    }
}

TEST_CASE( "lineage graph click-through emits nodeActivated", "[agent][lineage_graph]" )
{
    static int argc = 1;
    static char appName[] = "test_lineage_graph";
    static char *argv[] = { appName, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    const LineageAppStateGuard appStateGuard{}; // TE-07-F23 (snapshot BEFORE any mutation)
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "lineage-graph" ) );
    sicnu::agent::LineageGraphData data;
    sicnu::agent::LineageGraphNode run;
    run.kind = sicnu::agent::LineageGraphNode::Kind::Run;
    run.executionId = QStringLiteral( "task-30" );
    run.label = QStringLiteral( "task-30" );
    sicnu::agent::LineageGraphNode output;
    output.kind = sicnu::agent::LineageGraphNode::Kind::Output;
    output.executionId = QStringLiteral( "task-30" );
    output.assetId = QStringLiteral( "asset-9" );
    output.label = QStringLiteral( "ndvi.tif" );
    data.nodes = { run, output };
    data.edges = { { 0, 1 } };

    sicnu::agent::LineageGraphWidget widget;
    QSignalSpy spy( &widget, &sicnu::agent::LineageGraphWidget::nodeActivated );
    widget.setGraph( data );
    widget.resize( 900, 560 );
    widget.show();
    QVERIFY( QTest::qWaitForWindowExposed( &widget ) );

    const QVector<QRect> rects = widget.nodeRects();
    REQUIRE( rects.size() == 2 );

    // Click the OUTPUT node (column 2 → right half of the widget).
    QTest::mouseClick( &widget, Qt::LeftButton, Qt::NoModifier, rects.at( 1 ).center() );
    REQUIRE( spy.size() == 1 );
    CHECK( spy.at( 0 ).at( 0 ).toInt() ==
           static_cast<int>( sicnu::agent::LineageGraphNode::Kind::Output ) );
    CHECK( spy.at( 0 ).at( 1 ).toString() == QStringLiteral( "task-30" ) );
    CHECK( spy.at( 0 ).at( 2 ).toString() == QStringLiteral( "asset-9" ) );

    // A click on empty space emits nothing.
    QTest::mouseClick( &widget, Qt::LeftButton, Qt::NoModifier, QPoint( 2, 2 ) );
    CHECK( spy.size() == 1 );
}

TEST_CASE( "lineage graph layout stays bounded at the node ceiling",
           "[agent][lineage_graph][perf]" )
{
    static int argc = 1;
    static char appName[] = "test_lineage_graph";
    static char *argv[] = { appName, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    const LineageAppStateGuard appStateGuard{}; // TE-07-F23 (snapshot BEFORE any mutation)
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "lineage-graph" ) );

    // 2,000-node model (the GOAL ceiling): setGraph + layout must be
    // bounded — well under a second on the CI floor, milliseconds locally.
    sicnu::agent::LineageGraphData data;
    sicnu::agent::LineageGraphNode run;
    run.kind = sicnu::agent::LineageGraphNode::Kind::Run;
    run.executionId = QStringLiteral( "task-40" );
    run.label = run.executionId;
    data.nodes.push_back( run );
    for ( int i = 0; i < sicnu::agent::kMaxLineageNodes - 1; ++i )
    {
        sicnu::agent::LineageGraphNode node;
        node.kind = sicnu::agent::LineageGraphNode::Kind::Output;
        node.executionId = run.executionId;
        node.assetId = QStringLiteral( "asset-%1" ).arg( i );
        node.label = node.assetId;
        data.nodes.push_back( node );
        data.edges.push_back( { 0, i + 1 } );
    }
    REQUIRE( data.nodes.size() == sicnu::agent::kMaxLineageNodes );

    sicnu::agent::LineageGraphWidget widget;
    widget.resize( 900, 560 );
    widget.show();
    QVERIFY( QTest::qWaitForWindowExposed( &widget ) );

    const auto started = std::chrono::steady_clock::now();
    widget.setGraph( data );
    const QVector<QRect> rects = widget.nodeRects();
    const auto elapsed = std::chrono::steady_clock::now() - started;
    REQUIRE( rects.size() == sicnu::agent::kMaxLineageNodes );
    const long long ms =
        std::chrono::duration_cast<std::chrono::milliseconds>( elapsed ).count();
    INFO( "layout took " << ms << " ms for " << sicnu::agent::kMaxLineageNodes << " nodes" );
    CHECK( ms < 1000 );
}
