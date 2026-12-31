// test_obia_main_window.cpp — OBIA window thin-adapter tests (#663).
//
// The window is a thin client over the rs:obia_* operators: these tests pin
// the ADAPTER contract (dispatched operator ids, parameter mapping,
// schema-driven widget defaults) — the processing semantics themselves are
// pinned by the operator tests (test_obia_operators.cpp) and the Task Center
// seam tests (test_obia_task_center.cpp), not by driving kernels through
// GUI-owned lambdas (that path is deleted).
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#ifdef SICNU_HAS_OPENCV

#include "app/obia/rs_obia_main_window.h"
#include "app/obia/rs_obia_operator_adapter.h"

#include "jobs/job_engine.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_operator_error.h"
#include "processing/framework/task_center.h"
#include "support/bounded_wait.h"

#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSemaphore>
#include <QThreadPool>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QAbstractButton>
#include <QMessageBox>
#include <QThread>
#include <QTimer>
#include <QToolBar>

#include <memory>

#include <gdal.h>

struct RsObiaWindowTestAccess
{
    static QString &segPath( RsObiaMainWindow &w ) { return w.m_segLabelsPath; }
    static QString &pendingSegPath( RsObiaMainWindow &w ) { return w.m_pendingSegLabelsPath; }
    static QString &pendingHierFinePath( RsObiaMainWindow &w ) { return w.m_pendingHierarchyFinePath; }
    static QMap<quint32, int> &labels( RsObiaMainWindow &w ) { return w.mSegmentLabels; }
    static bool startRehydrate( RsObiaMainWindow &w, RsObiaMainWindow::PendingOp op, bool usedOtb )
    { return w.startRehydration( op, usedOtb ); }
    static bool rehydrateRunning( RsObiaMainWindow &w )
    { return w.m_rehydrateWatcher && w.m_rehydrateWatcher->isRunning(); }
};

namespace
{

int fake_argc = 1;
char fake_argv0[] = "test_obia_main_window";
char *fake_argv[] = { fake_argv0, nullptr };

QApplication *ensureApp()
{
    if ( !QApplication::instance() )
        return new QApplication( fake_argc, fake_argv );
    return static_cast<QApplication *>( QApplication::instance() );
}

bool g_gdalInit = ( GDALAllRegister(), true );

// 2048x2048: the segmentation operator needs seconds on this input, so the
// dispatch tests can assert the submitted contract and cancel BEFORE any
// completion handler (which shows modal message boxes) can run.
QString createLargeTestRaster( const QString &dir )
{
    const int w = 2048;
    const int h = 2048;
    const QString path = dir + QStringLiteral( "/seg_input.tif" );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        return {};
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), w, h, 1,
                                  GDT_Float32, nullptr );
    if ( !ds )
        return {};
    QVector<float> row( w );
    for ( int r = 0; r < h; ++r )
    {
        for ( int c = 0; c < w; ++c )
            row[c] = static_cast<float>( ( r * w + c ) % 251 );
        GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, r, w, 1,
                      row.data(), w, 1, GDT_Float32, 0, 0 );
    }
    double gt[6] = { 100.0, 1.0, 0.0, 200.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALClose( ds );
    return path;
}

// Small raster for loadRasterFile acceptance tests (no operator run).
QString createTestRaster( const QString &dir )
{
    const QString path = dir + QStringLiteral( "/tiny_input.tif" );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        return {};
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 16, 16, 1,
                                  GDT_Float32, nullptr );
    if ( !ds )
        return {};
    QVector<float> row( 16 );
    for ( int r = 0; r < 16; ++r )
    {
        for ( int c = 0; c < 16; ++c )
            row[c] = ( c < 8 ) ? 50.0f : 150.0f;
        GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, r, 16, 1,
                      row.data(), 16, 1, GDT_Float32, 0, 0 );
    }
    GDALClose( ds );
    return path;
}

// Matching-size UInt32 labels at an explicit path so rs:obia_features cannot
// fail-fast on a missing file before the dispatch pin inspects the job.
bool createLabelRaster( const QString &path, int w, int h )
{
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), w, h, 1,
                                  GDT_UInt32, nullptr );
    if ( !ds )
        return false;
    QVector<quint32> row( w );
    for ( int r = 0; r < h; ++r )
    {
        for ( int c = 0; c < w; ++c )
            row[c] = static_cast<quint32>( ( r * w + c ) % 17 + 1 );
        GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, r, w, 1,
                      row.data(), w, 1, GDT_UInt32, 0, 0 );
    }
    GDALClose( ds );
    return true;
}

} // namespace

TEST_CASE( "ObiaMainWindow: construction and window chrome", "[obia][ui]" )
{
    ensureApp();

    RsObiaMainWindow window;
    REQUIRE( window.windowTitle().contains( "OBIA" ) );
    REQUIRE( window.centralWidget() != nullptr );
    REQUIRE( window.statusBar() != nullptr );
}

TEST_CASE( "ObiaMainWindow: segmentation widget defaults equal the adapter/schema defaults", "[obia][ui][defaults]" )
{
    ensureApp();

    RsObiaMainWindow window;
    window.show();
    QApplication::processEvents();

    // #663 acceptance: dialog options map to operator schema parameters with
    // ONE source of truth — the widgets initialize FROM the rs:obia_segment
    // schema at runtime (rs_obia_main_window.cpp schemaIntDefault). This test
    // pins the widgets to the adapter's mirror of those defaults (the
    // value-level schema pin itself lives in test_obia_operators.cpp, in the
    // operators' link universe).
    const RsObiaMainWindow::SegmentOptions defaults;
    auto *kernelSpin = window.findChild<QSpinBox *>( "kernelSpin" );
    auto *binsSpin = window.findChild<QSpinBox *>( "binsSpin" );
    auto *rangeSpin = window.findChild<QDoubleSpinBox *>( "rangeSpin" );
    auto *minRegionSpin = window.findChild<QSpinBox *>( "minRegionSpin" );

    REQUIRE( kernelSpin != nullptr );
    REQUIRE( binsSpin != nullptr );
    REQUIRE( rangeSpin != nullptr );
    REQUIRE( minRegionSpin != nullptr );
    REQUIRE( kernelSpin->value() == defaults.smoothKernel );
    REQUIRE( binsSpin->value() == defaults.quantizeBins );
    REQUIRE( minRegionSpin->value() == defaults.minRegionSize );
    REQUIRE( rangeSpin->value() == Catch::Approx( defaults.rangeRadius ) );

    // #2732: the radius is a spectral distance — the tip must not claim
    // metres, and must point at the schema parameter by name.
    const QString rangeTip = rangeSpin->toolTip();
    CHECK( rangeTip.contains( QStringLiteral( "spectral distance" ) ) );
    CHECK( rangeTip.contains( QStringLiteral( "rs:obia_segment.rangeRadius" ) ) );
    CHECK_FALSE( rangeTip.contains( QStringLiteral( "metres" ) ) );
}

TEST_CASE( "ObiaMainWindow: classifier combo lists the operator methods", "[obia][ui]" )
{
    ensureApp();

    RsObiaMainWindow window;
    auto *classifierCombo = window.findChild<QComboBox *>( "classifierCombo" );
    REQUIRE( classifierCombo != nullptr );
    // NormalBayes / SVM / RandomForest / KMeans / MLP — the rs:obia_classify
    // method enum minus the snake_case mapping (adapter-tested below).
    REQUIRE( classifierCombo->count() == 5 );
}

TEST_CASE( "ObiaMainWindow: dock panels exist", "[obia][ui]" )
{
    ensureApp();

    RsObiaMainWindow window;
    window.show();
    QApplication::processEvents();

    REQUIRE( window.findChild<QDockWidget *>( "obiaClassDock" ) != nullptr );
    REQUIRE( window.findChild<QDockWidget *>( "obiaSegmentDock" ) != nullptr );
}

TEST_CASE( "ObiaMainWindow: loadRasterFile accepts valid rasters", "[obia][ui]" )
{
    ensureApp();

    RsObiaMainWindow window;

    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString raster = createTestRaster( tmp.path() );
    REQUIRE( !raster.isEmpty() );

    // The invalid-path branch shows a modal warning (presentation, not
    // contract) and cannot run headless — only the acceptance path is pinned.
    REQUIRE( window.loadRasterFile( raster ) );
}

TEST_CASE( "ObiaMainWindow: segmentation dispatches the rs:obia_segment operator", "[obia][ui][dispatch]" )
{
    ensureApp();

    RsObiaMainWindow window;

    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString raster = createLargeTestRaster( tmp.path() );
    REQUIRE( !raster.isEmpty() );
    REQUIRE( window.loadRasterFile( raster ) );

    RsObiaMainWindow::SegmentOptions opts;
    opts.rasterPath = raster;
    opts.engine = QStringLiteral( "auto" );
    opts.smoothKernel = 5;
    opts.quantizeBins = 8;
    opts.minRegionSize = 10;
    opts.spatialRadius = 5;
    opts.rangeRadius = 12.5;

    const long taskId = window.startSegmentationTask( opts );
    REQUIRE( taskId > 0 );
    REQUIRE( window.isBusy() );
    REQUIRE( window.pendingOp() == RsObiaMainWindow::PendingOp::Segmentation );

    // THE architectural pin (#663): the GUI submits a real operator id with
    // the adapter's parameter mapping — no GUI-owned executor lambda.
    const auto info = sicnu::TaskCenter::instance().getTaskInfo( taskId );
    REQUIRE( info.algorithmId == QStringLiteral( "rs:obia_segment" ) );
    REQUIRE( info.autoLoadLayer == false );
    REQUIRE( info.jobRequest.params["input"].asString() == raster.toStdString() );
    REQUIRE( info.jobRequest.params["engine"].asString() == "auto" );
    REQUIRE( info.jobRequest.params["smoothKernel"].asInt() == 5 );
    REQUIRE( info.jobRequest.params["quantizeBins"].asInt() == 8 );
    REQUIRE( info.jobRequest.params["minRegionSize"].asInt() == 10 );
    REQUIRE( info.jobRequest.params["spatialRadius"].asInt() == 5 );
    REQUIRE( info.jobRequest.params["rangeRadius"].asDouble() == Catch::Approx( 12.5 ) );

    // Cancel restores the single-flight slot without executing kernels.
    window.cancelActiveTask();
    REQUIRE( !window.isBusy() );
    REQUIRE( window.pendingOp() == RsObiaMainWindow::PendingOp::None );
}

TEST_CASE( "ObiaMainWindow: busy gate rejects concurrent tasks", "[obia][ui][dispatch]" )
{
    ensureApp();

    RsObiaMainWindow window;

    QTemporaryDir tmp;
    const QString raster = createTestRaster( tmp.path() );
    REQUIRE( !raster.isEmpty() );
    REQUIRE( window.loadRasterFile( raster ) );

    RsObiaMainWindow::SegmentOptions opts;
    opts.rasterPath = raster;
    const long first = window.startSegmentationTask( opts );
    REQUIRE( first > 0 );

    RsObiaMainWindow::SegmentOptions second = opts;
    REQUIRE( window.startSegmentationTask( second ) == -1 );

    window.cancelActiveTask();
    REQUIRE( !window.isBusy() );
}

TEST_CASE( "ObiaMainWindow: hierarchy-chain features uses the fine labels raster", "[obia][ui][dispatch]" )
{
    ensureApp();

    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    RsObiaMainWindow window;
    const QString raster = createLargeTestRaster( tmp.path() );
    REQUIRE( !raster.isEmpty() );
    REQUIRE( window.loadRasterFile( raster ) );

    auto &center = sicnu::TaskCenter::instance();
    center.shutdownForTests();
    auto &engine = sicnu::jobs::JobEngine::instance();
    sicnu_test::TestGate releaseJobs;
    const auto settleJobs = qScopeGuard( [&] {
        window.cancelActiveTask();
        releaseJobs.open();
        center.shutdownForTests();
    } );
    // Keep job bodies pending while the test inspects dispatch parameters.
    // OTB may be absent, so even a large raster cannot guarantee that a real
    // hierarchy job stays alive long enough to avoid the UI's error dialog.
    const auto holdUntilCancelled = [&]( const sicnu::jobs::JobRequest &,
                                         sicnu::operators::RSOperatorContext &context ) {
        releaseJobs.wait();
        context.throwIfCancelled();
        return Json::Value();
    };
    engine.registerExecutor( "rs:obia_hierarchy", holdUntilCancelled );
    engine.registerExecutor( "rs:obia_features", holdUntilCancelled );

    // Stage the same hierarchy paths as the button while mHasHierarchy is
    // still false, as it is when the production hierarchy chains to features.
    const long hierId = window.startHierarchyTask( 5, 15.0, 10 );
    REQUIRE( hierId > 0 );
    REQUIRE( window.pendingOp() == RsObiaMainWindow::PendingOp::Hierarchy );

    const auto hierInfo = center.getTaskInfo( hierId );
    REQUIRE( hierInfo.algorithmId == QStringLiteral( "rs:obia_hierarchy" ) );
    const QString finePath = QString::fromStdString(
        hierInfo.jobRequest.params["outputFine"].asString() );
    REQUIRE( QFileInfo( finePath ).fileName().startsWith( QStringLiteral( "hier_fine" ) ) );
    REQUIRE( finePath.endsWith( QStringLiteral( ".tif" ) ) );

    window.cancelActiveTask();
    REQUIRE( !window.isBusy() );

    REQUIRE( createLabelRaster( finePath, 2048, 2048 ) );
    // #2819/R2-13: cancel clears pending paths; stage the post-rehydrate
    // pending fine path that the real chain passes to startFeaturesTask.
    RsObiaWindowTestAccess::pendingHierFinePath( window ) = finePath;

    // The chained call PendingOp::Hierarchy makes after rehydrate:
    // startFeaturesTask( 0, /*afterHierarchyBuild=*/true ). Labels must be
    // the hierarchy fine raster, not empty / not the flat seg_labels.tif.
    const long featId = window.startFeaturesTask( 0, /*afterHierarchyBuild=*/true );
    REQUIRE( featId > 0 );
    REQUIRE( window.pendingOp() == RsObiaMainWindow::PendingOp::HierarchyFeatures );

    const auto featInfo = center.getTaskInfo( featId );
    REQUIRE( featInfo.algorithmId == QStringLiteral( "rs:obia_features" ) );
    const QString labels = QString::fromStdString(
        featInfo.jobRequest.params["labels"].asString() );
    REQUIRE( labels == finePath );
    REQUIRE( QFileInfo( labels ).fileName().startsWith( QStringLiteral( "hier_fine" ) ) );
    REQUIRE( labels.endsWith( QStringLiteral( ".tif" ) ) );
    REQUIRE( !labels.contains( QStringLiteral( "seg_labels.tif" ) ) );

    window.cancelActiveTask();
    REQUIRE( !window.isBusy() );
}

TEST_CASE( "ObiaMainWindow: classifier label → operator method mapping", "[obia][adapter]" )
{
    using RsObiaOperatorAdapter::methodForClassifierLabel;
    REQUIRE( methodForClassifierLabel( QStringLiteral( "NormalBayes" ) ) == QStringLiteral( "normal_bayes" ) );
    REQUIRE( methodForClassifierLabel( QStringLiteral( "SVM" ) ) == QStringLiteral( "svm" ) );
    REQUIRE( methodForClassifierLabel( QStringLiteral( "RandomForest" ) ) == QStringLiteral( "random_forest" ) );
    REQUIRE( methodForClassifierLabel( QStringLiteral( "KMeans" ) ) == QStringLiteral( "kmeans" ) );
    REQUIRE( methodForClassifierLabel( QStringLiteral( "MLP" ) ) == QStringLiteral( "mlp" ) );
}

TEST_CASE( "ObiaAdapter: params builders carry the operator contract", "[obia][adapter]" )
{
    // Segment
    RsObiaMainWindow::SegmentOptions opts;
    opts.rasterPath = QStringLiteral( "/in.tif" );
    opts.outputLabelsPath = QStringLiteral( "/out.tif" );
    const Json::Value seg = RsObiaOperatorAdapter::buildSegmentParams( opts );
    REQUIRE( seg["engine"].asString() == "auto" );
    REQUIRE( seg["input"].asString() == "/in.tif" );
    REQUIRE( seg["threshold"].asDouble() == Catch::Approx( 0.1 ) );

    // Classify
    const Json::Value cls = RsObiaOperatorAdapter::buildFlatClassifyParams(
        QStringLiteral( "/in.tif" ), QStringLiteral( "/labels.tif" ),
        QStringLiteral( "/class.tif" ), { { 1, 1 }, { 2, 2 } },
        RsObiaOperatorAdapter::ClassifierOptions{}, RsFeatureSelection{},
        { { 1, QColor( 255, 0, 0 ) } }, QStringLiteral( "/u.csv" ) );
    REQUIRE( cls["labels"].asString() == "/labels.tif" );
    REQUIRE( cls["features"].asString() == "full" );
    REQUIRE( cls["segmentClasses"]["1"].asInt() == 1 );
    REQUIRE( cls["classColors"]["1"].asString() == "#ff0000" );
    REQUIRE( cls["outputUncertainty"].asString() == "/u.csv" );
    REQUIRE( cls["featureSelection"].isObject() );
    REQUIRE( cls["featureSelection"].size() == 14 );

    // Hierarchy classify round-trip pieces
    const Json::Value hier = RsObiaOperatorAdapter::buildHierarchyClassifyParams(
        QStringLiteral( "/in.tif" ), QStringLiteral( "/fine.tif" ),
        QStringLiteral( "/coarse.tif" ), QStringLiteral( "/parents.csv" ),
        QStringLiteral( "/class.tif" ), 1, { { 3, 2 } },
        RsObiaOperatorAdapter::ClassifierOptions{}, {}, QString() );
    REQUIRE( hier["labelsFine"].asString() == "/fine.tif" );
    REQUIRE( hier["labelsCoarse"].asString() == "/coarse.tif" );
    REQUIRE( hier["parents"].asString() == "/parents.csv" );
    REQUIRE( hier["classifyLevel"].asInt() == 1 );
    REQUIRE( hier.isMember( "outputUncertainty" ) == false );
}

#include "app/obia/rs_segment_select_tool.h"
#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <QMouseEvent>

TEST_CASE( "OBIA/MapTools: RsSegmentSelectTool rubber band canvas destruction safety", "[obia][maptool]" )
{
    ensureApp();

    auto canvas = std::make_unique<QgsMapCanvas>();
    auto tool = std::make_unique<RsSegmentSelectTool>( canvas.get() );

    QVector<quint32> labels = { 1, 1, 1, 1 };
    RsSegmentMap segMap( labels, 2, 2 );
    tool->setSegmentMap( segMap );

    tool->clearSelection();

    // Clean teardown: destroy tool before canvas
    tool.reset();
    canvas.reset();
}

namespace
{

class TestableRsSegmentSelectTool : public RsSegmentSelectTool
{
    public:
        using RsSegmentSelectTool::RsSegmentSelectTool;
        using RsSegmentSelectTool::canvasReleaseEvent;
};

} // namespace

TEST_CASE( "OBIA/MapTools: RsSegmentSelectTool highlight survives canvas teardown (#1048)", "[obia][maptool]" )
{
    ensureApp();

    auto canvas = std::make_unique<QgsMapCanvas>();
    // The tool is owned by the canvas (QgsMapTool parents itself to the
    // canvas), so the canvas teardown must delete the highlight rubber band
    // exactly once — the OBIA window never deletes mSelectTool itself.
    auto *tool = new TestableRsSegmentSelectTool( canvas.get() );

    QVector<quint32> labels = { 1, 1, 1, 1 };
    RsSegmentMap segMap( labels, 2, 2 );
    tool->setSegmentMap( segMap );

    QMouseEvent me( QEvent::MouseButtonRelease, QPointF( 1.0, 1.0 ),
                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier );
    QgsMapMouseEvent mme( canvas.get(), &me );
    tool->canvasReleaseEvent( &mme );
    REQUIRE( tool->selectedSegmentId() != 0 );

    // Canvas dies first with a live highlight: no double free of the band.
    canvas.reset();
}


namespace
{

bool writeMockLabelGeoTiff( const QString &path )
{
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), 16, 16, 1, GDT_UInt32, nullptr );
    if ( !ds )
        return false;
    QVector<quint32> row( 16 );
    for ( int r = 0; r < 16; ++r )
    {
        for ( int c = 0; c < 16; ++c )
            row[c] = static_cast<quint32>( ( r * 16 + c ) % 4 + 1 );
        GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, r, 16, 1,
                      row.data(), 16, 1, GDT_UInt32, 0, 0 );
    }
    double gt[6] = { 100.0, 1.0, 0.0, 200.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALClose( ds );
    return true;
}

bool writeMockFeaturesCsv( const QString &path )
{
    QFile f( path );
    if ( !f.open( QIODevice::WriteOnly | QIODevice::Text ) )
        return false;
    const QByteArray header =
        "segment_id,area,perimeter,shape_index,compactness,rectangularity,aspect_ratio,"
        "mean_b1,stddev_b1,min_b1,max_b1,glcm_contrast_b1,glcm_correlation_b1,glcm_energy_b1,"
        "glcm_homogeneity_b1\n";
    f.write( header );
    for ( int id = 1; id <= 4; ++id )
    {
        f.write( QStringLiteral( "%1,10,12,1.0,1.0,1.0,1.0,1.5,0.5,0.5,2.5,0.1,0.2,0.3,0.4\n" )
                     .arg( id ).toUtf8() );
    }
    return true;
}

void pumpGuiEvents()
{
    QCoreApplication::processEvents();
}

int &errorModalCount()
{
    static int count = 0;
    return count;
}

bool &expectConfirmNo()
{
    static bool expect = false;
    return expect;
}

bool &noClickedFlag()
{
    static bool clicked = false;
    return clicked;
}

void handleModalDialogs()
{
    for ( QWidget *w : QApplication::topLevelWidgets() )
    {
        auto *mb = qobject_cast<QMessageBox *>( w );
        if ( !mb || !mb->isVisible() )
            continue;
        if ( expectConfirmNo() )
        {
            if ( QAbstractButton *noBtn = mb->button( QMessageBox::No ) )
            {
                noClickedFlag() = true;
                noBtn->click();
                return;
            }
        }
        if ( mb->icon() == QMessageBox::Critical || mb->icon() == QMessageBox::Warning )
        {
            ++errorModalCount();
            fprintf( stderr, "[test error modal] %s\n", mb->text().toUtf8().constData() );
            fflush( stderr );
        }
        mb->accept(); // dismiss information boxes inside their own test scope
    }
}

} // namespace


TEST_CASE( "ObiaMainWindow: busy admission covers an in-flight rehydration (_ocr_p1_2818)",
           "[obia][ui][ocr_p1_2818]" )
{
    ensureApp();
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    RsObiaMainWindow window;
    const QString raster = createLargeTestRaster( tmp.path() );
    REQUIRE( !raster.isEmpty() );
    REQUIRE( window.loadRasterFile( raster ) );
    REQUIRE_FALSE( window.isBusy() );
    errorModalCount() = 0;
    expectConfirmNo() = false;
    QTimer modalTimer;
    QObject::connect( &modalTimer, &QTimer::timeout, &modalTimer, handleModalDialogs );
    modalTimer.start( 15 );

    // Mock features so the post-rehydration chain settles cleanly on its own.
    auto &center = sicnu::TaskCenter::instance();
    center.shutdownForTests();
    auto &engine = sicnu::jobs::JobEngine::instance();
    engine.clearExecutors();
    const auto cleanupJobs = qScopeGuard( [&] {
        center.shutdownForTests();
        engine.clearExecutors();
    } );
    engine.registerExecutor( "rs:obia_features",
        []( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext & ) {
            const QString csvPath = QString::fromStdString( req.params["output"].asString() );
            writeMockFeaturesCsv( csvPath );
            return Json::Value( Json::objectValue );
        } );

    // A large label raster keeps the pool-thread rehydration reader busy long
    // enough to assert admission refusal deterministically.
    const QString bigLabels = tmp.filePath( QStringLiteral( "big_labels.tif" ) );
    REQUIRE( createLabelRaster( bigLabels, 4000, 4000 ) );
    RsObiaWindowTestAccess::segPath( window ) = bigLabels;

    // (_ocr_p1_2818 flake root cause) The rehydration worker runs on the
    // QtConcurrent GLOBAL pool; on a warm page cache the 4000x4000 read can
    // finish before the assertions below run, so the "in-flight rehydration
    // refuses admission" contract was only *usually* observable. Occupy
    // every pool thread with a semaphore-gated task: the pool queue is FIFO,
    // so the worker (enqueued after the blockers) cannot start until every
    // blocker has started, and with maxThreadCount() blockers no thread is
    // free — the worker is deterministically QUEUED (a queued future still
    // reports isRunning(), verified on this Qt build), busy stays up, and
    // the admission asserts below hold without sleeps, waits, or
    // RUN_SERIAL. FIFO is the Qt implementation's behaviour (same-priority
    // queue, no priority used here; Qt 6.12.1 qtconcurrentrunbase.h),
    // not a documented contract. Opening the gate lets the chain settle
    // through the mock features executor.
    // The gate is shared_ptr-owned and opened exactly once: a blocker still
    // QUEUED behind work left over from an earlier case may start after this
    // case has unwound (assertion failure) and must then find a live
    // semaphore with a permit left for it — never a dangling stack
    // reference, never a permanent block.
    auto rehydrateGate = std::make_shared<QSemaphore>();
    QThreadPool *const pool = QThreadPool::globalInstance();
    const int poolThreads = pool->maxThreadCount();
    for ( int i = 0; i < poolThreads; ++i )
        pool->start( [rehydrateGate] { rehydrateGate->acquire(); } );
    bool gateOpened = false;
    const auto openGate = qScopeGuard( [&] {
        if ( !gateOpened )
        {
            gateOpened = true;
            rehydrateGate->release( poolThreads );
        }
    } );

    REQUIRE( RsObiaWindowTestAccess::startRehydrate(
        window, RsObiaMainWindow::PendingOp::Segmentation, false ) );
    REQUIRE( RsObiaWindowTestAccess::rehydrateRunning( window ) );
    REQUIRE( window.isBusy() );

    RsObiaMainWindow::SegmentOptions opts;
    opts.rasterPath = raster;
    CHECK( window.startSegmentationTask( opts ) == -1 );
    CHECK( window.startHierarchyTask( 5, 15.0, 10 ) == -1 );
    CHECK( window.startFeaturesTask( -1, false ) == -1 );

    // In-flight contract asserted; let the worker (and the chained mock
    // features task it triggers) run by opening the pool gate.
    gateOpened = true;
    rehydrateGate->release( poolThreads );

    // Once rehydration (and its chained mock features) settles, busy clears.
    REQUIRE( sicnu_test::waitUntil( [&] { return !window.isBusy(); }, 20000,
                                   [] { return std::string( "rehydration chain settles" ); },
                                   [] { pumpGuiEvents(); } ) );
    modalTimer.stop();
    CHECK( errorModalCount() == 0 );
}

TEST_CASE( "ObiaMainWindow: refused apply keeps confirmed outputs and pending paths are per-task (_ocr_p1_2819)",
           "[obia][ui][ocr_p1_2819]" )
{
    ensureApp();
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    RsObiaMainWindow window;
    const QString raster = createLargeTestRaster( tmp.path() );
    REQUIRE( !raster.isEmpty() );
    REQUIRE( window.loadRasterFile( raster ) );

    auto &center = sicnu::TaskCenter::instance();
    center.shutdownForTests();
    auto &engine = sicnu::jobs::JobEngine::instance();
    engine.clearExecutors();
    sicnu_test::TestGate holdSegmentJobs;
    const auto cleanupJobs = qScopeGuard( [&] {
        holdSegmentJobs.open();
        window.cancelActiveTask();
        center.shutdownForTests();
        engine.clearExecutors();
    } );

    bool holdSegments = false;
    QStringList segOutputs;
    engine.registerExecutor( "rs:obia_segment",
        [&]( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext &ctx ) {
            const QString outPath = QString::fromStdString( req.params["output"].asString() );
            if ( holdSegments )
            {
                holdSegmentJobs.wait();
                ctx.throwIfCancelled();
                return Json::Value( Json::objectValue );
            }
            segOutputs.append( outPath );
            if ( !writeMockLabelGeoTiff( outPath ) )
                throw sicnu::operators::RSOperatorError(
                    sicnu::operators::ErrorCode::FileNotWritable, "mock label write failed" );
            return Json::Value( Json::objectValue );
        } );
    engine.registerExecutor( "rs:obia_features",
        []( const sicnu::jobs::JobRequest &req, sicnu::operators::RSOperatorContext & ) {
            if ( !writeMockFeaturesCsv( QString::fromStdString( req.params["output"].asString() ) ) )
                throw sicnu::operators::RSOperatorError(
                    sicnu::operators::ErrorCode::FileNotWritable, "mock features csv write failed" );
            return Json::Value( Json::objectValue );
        } );

    RsObiaMainWindow::SegmentOptions opts;
    opts.rasterPath = raster;

    errorModalCount() = 0;
    noClickedFlag() = false;
    expectConfirmNo() = false;
    QTimer modalTimer;
    QObject::connect( &modalTimer, &QTimer::timeout, &modalTimer, handleModalDialogs );
    modalTimer.start( 15 );

    // 1. Full flat-segmentation chain: segment → rehydrate → features(-1,false)
    //    → apply. On the broken #2819 first cut startFeaturesTask(-1,false)
    //    read the still-empty confirmed m_segLabelsPath and returned -1, so
    //    the chain silently never applied (segmentCount stayed 0).
    REQUIRE( window.startSegmentationTask( opts ) > 0 );
    REQUIRE( sicnu_test::waitUntil(
        [&] { return !segOutputs.isEmpty() && window.segmentCount() > 0 && !window.isBusy(); },
        20000, [] { return std::string( "first flat segmentation chain applies" ); },
        [] { pumpGuiEvents(); } ) );
    REQUIRE( segOutputs.size() == 1 );
    const QString confirmedPath = segOutputs.first();
    CHECK( RsObiaWindowTestAccess::segPath( window ) == confirmedPath );
    CHECK( RsObiaWindowTestAccess::pendingSegPath( window ).isEmpty() );
    CHECK( QFile::exists( confirmedPath ) );

    auto readFileBytes = []( const QString &path ) {
        QFile f( path );
        if ( !f.open( QIODevice::ReadOnly ) )
            return QByteArray();
        return f.readAll();
    };
    const QByteArray confirmedBefore = readFileBytes( confirmedPath );
    REQUIRE( !confirmedBefore.isEmpty() );

    // 2. Second segmentation with training labels present → user clicks "No"
    //    on the confirm dialog. Refusal must preserve the confirmed file
    //    bytes AND the confirmed path, and remove only the refused pending
    //    file (a distinct scratch file from the confirmed one).
    RsObiaWindowTestAccess::labels( window ).insert( 1, 1 );
    expectConfirmNo() = true;

    REQUIRE( window.startSegmentationTask( opts ) > 0 );
    const bool settled = sicnu_test::waitUntil(
        [&] { return noClickedFlag() && !window.isBusy() && window.pendingTaskId() < 0; },
        20000, [] { return std::string( "refused second segmentation settles" ); },
        [] { pumpGuiEvents(); } );
    modalTimer.stop();
    REQUIRE( settled );
    CHECK( noClickedFlag() );
    CHECK( errorModalCount() == 0 );

    REQUIRE( segOutputs.size() == 2 );
    const QString secondPendingPath = segOutputs.at( 1 );
    CHECK( secondPendingPath != confirmedPath );
    CHECK( RsObiaWindowTestAccess::segPath( window ) == confirmedPath );
    CHECK( RsObiaWindowTestAccess::pendingSegPath( window ).isEmpty() );
    CHECK( readFileBytes( confirmedPath ) == confirmedBefore );
    CHECK_FALSE( QFile::exists( secondPendingPath ) );

    // 3. Cancel during a held task clears pending path bookkeeping (R2-13) so
    //    stale pending paths are never picked up by later rehydrations.
    holdSegments = true;
    REQUIRE( window.startSegmentationTask( opts ) > 0 );
    const QString heldPending = RsObiaWindowTestAccess::pendingSegPath( window );
    CHECK( !heldPending.isEmpty() );
    window.cancelActiveTask();
    CHECK( RsObiaWindowTestAccess::pendingSegPath( window ).isEmpty() );
    CHECK( RsObiaWindowTestAccess::pendingHierFinePath( window ).isEmpty() );
    CHECK( !window.isBusy() );
    holdSegmentJobs.open();
}

#endif // SICNU_HAS_OPENCV
