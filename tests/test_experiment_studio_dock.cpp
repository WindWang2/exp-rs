// test_experiment_studio_dock.cpp — offscreen ExperimentStudioDock fixture.
//
// Lifecycle honesty contracts over the REAL dock widget (headless, no file
// dialogs): the synthetic/live provenance partition, the live-store busy
// gate that keeps store A's in-flight callback from publishing over store
// B, truthful run recording on cancel/close races, and clean destruction
// with a study still in flight.
#include <catch2/catch_test_macros.hpp>

#include <qgsapplication.h>

#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QSpinBox>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>

#include "app/experiment_studio/experiment_studio_dock.h"
#include "app/experiment_studio/study_thread_registry.h"
#include "experiment/experiment_store.h"

#include <gdal.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <sqlite3.h>
#include <vector>

using sicnu::app::ExperimentStudioDock;

namespace
{

void ensureQgisApplication()
{
    // The platform env must be set BEFORE the first QApplication of this
    // binary exists — keep this file's ensure call ahead of any TU that
    // constructs widgets, or the fixture silently runs on the desktop
    // platform.
    if ( QApplication::instance() )
        return;
    // Offscreen: the dock must construct, lay out and destroy without a
    // display server — that IS the fixture. Test-mode AppData keeps the
    // dock's PERSISTED session (R29-T04 D4) out of the real user profile.
    qputenv( "QT_QPA_PLATFORM", QByteArrayLiteral( "offscreen" ) );
    QStandardPaths::setTestModeEnabled( true );
    static int argc = 1;
    static char appName[] = "test_experiment_studio_dock";
    static char *argv[] = { appName, nullptr };
    static auto *application = new QgsApplication( argc, argv, true );
    ( void ) application;
    QgsApplication::initQgis();
    QCoreApplication::setApplicationName(
        QStringLiteral( "experiment-studio-%1" ).arg( QCoreApplication::applicationPid() ) );
}

/// Fresh persisted-session dir per case: the dock SAVES its session
/// (R29-T04 D4); without this, a case that mutates widgets leaks a restored
/// draft (with an input from an already-deleted temp dir) into later cases.
void resetStudioSessionDir()
{
    const QString root = QStandardPaths::writableLocation( QStandardPaths::AppDataLocation );
    // QgsApplication keeps its profile database open. Clear only the dock's
    // persisted session so Windows does not refuse removal of that database.
    std::filesystem::remove_all( ( root + QStringLiteral( "/experiment_studio" ) ).toStdString() );
}

/// Creates an empty (freshly-initialized) experiment store file.
QString createEmptyStore( const QTemporaryDir &dir, const QString &name )
{
    const QString path = dir.filePath( name );
    sicnu::experiment::ExperimentStore store;
    if ( !store.open( path ) )
        return QString();
    return path;
}

qlonglong countRows( const QString &storePath, const char *sql )
{
    sqlite3 *db = nullptr;
    if ( sqlite3_open_v2( storePath.toUtf8().constData(), &db, SQLITE_OPEN_READONLY,
                          nullptr ) != SQLITE_OK )
        return -1;
    // The live study's worker thread may hold the write lock mid-commit; a
    // bare reader would trip SQLITE_BUSY and report -1 for a healthy store.
    sqlite3_busy_timeout( db, 250 );
    sqlite3_stmt *stmt = nullptr;
    qlonglong count = -1;
    if ( sqlite3_prepare_v2( db, sql, -1, &stmt, nullptr ) == SQLITE_OK
         && sqlite3_step( stmt ) == SQLITE_ROW )
        count = sqlite3_column_int64( stmt, 0 );
    sqlite3_finalize( stmt );
    sqlite3_close( db );
    return count;
}

QLabel *matrixStatus( ExperimentStudioDock &dock )
{
    auto *label = dock.findChild<QLabel *>( QStringLiteral( "rsStudioMatrixStatus" ) );
    REQUIRE( label != nullptr );
    return label;
}

QTableWidget *matrixTable( ExperimentStudioDock &dock )
{
    auto *table = dock.findChild<QTableWidget *>();
    REQUIRE( table != nullptr );
    return table;
}

QPushButton *runLiveButton( ExperimentStudioDock &dock )
{
    auto *button = dock.findChild<QPushButton *>( QStringLiteral( "rsStudioRunLiveBtn" ) );
    REQUIRE( button != nullptr );
    return button;
}

QSpinBox *studioStepsSpin( ExperimentStudioDock &dock )
{
    for ( QSpinBox *spin : dock.findChildren<QSpinBox *>() )
    {
        // The designer's step-count control is the only 2..1000 spin box;
        // max-runs starts at 1 and replicates caps at 32.
        if ( spin->minimum() == 2 && spin->maximum() == 1000 )
            return spin;
    }
    REQUIRE( false );
    return nullptr;
}

QSpinBox *studioMaxRunsSpin( ExperimentStudioDock &dock )
{
    for ( QSpinBox *spin : dock.findChildren<QSpinBox *>() )
    {
        // The designer's max-runs control is the only 1..1000 spin box;
        // steps starts at 2 and replicates caps at 32.
        if ( spin->minimum() == 1 && spin->maximum() == 1000 )
            return spin;
    }
    REQUIRE( false );
    return nullptr;
}

void setTextInput( ExperimentStudioDock &dock, const QString &placeholder,
                   const QString &text )
{
    bool found = false;
    const auto edits = dock.findChildren<QLineEdit *>();
    for ( QLineEdit *edit : edits )
    {
        if ( edit->placeholderText().contains( placeholder, Qt::CaseInsensitive ) )
        {
            edit->setText( text );
            found = true;
        }
    }
    REQUIRE( found );
}

/// Writes a minimal single-band Float32 GTiff (the live study input).
void writeInputRaster( const QString &path, int size = 8 )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH dataset =
        GDALCreate( driver, path.toUtf8().constData(), size, size, 1, GDT_Float32, nullptr );
    REQUIRE( dataset != nullptr );
    std::vector<float> pixels( static_cast<size_t>( size ) * size );
    for ( size_t i = 0; i < pixels.size(); ++i )
        pixels[ i ] = static_cast<float>( i ) / static_cast<float>( pixels.size() );
    GDALRasterBandH band = GDALGetRasterBand( dataset, 1 );
    REQUIRE( GDALRasterIO( band, GF_Write, 0, 0, size, size, pixels.data(), size, size,
                           GDT_Float32, 0, 0 ) == CE_None );
    GDALClose( dataset );
}

/// Pumps events until the predicate holds or the budget expires.
bool waitFor( const std::function<bool()> &predicate, int timeoutMs, int pumpMs = 20 )
{
    QElapsedTimer timer;
    timer.start();
    while ( !predicate() )
    {
        if ( timer.elapsed() > timeoutMs )
            return false;
        QEventLoop loop;
        QTimer::singleShot( pumpMs, &loop, &QEventLoop::quit );
        loop.exec();
    }
    return true;
}

void drainStudyThreads()
{
    auto &registry = sicnu::app::StudyThreadRegistry::instance();
    REQUIRE( registry.drain( std::chrono::seconds( 30 ) ) );
    CHECK( registry.pendingCount() == 0 );
}

} // namespace

TEST_CASE( "studio dock demo study report is stamped synthetic in the session",
           "[experiment_studio][dock][provenance]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    ExperimentStudioDock dock;
    dock.loadDemoThresholdStudy();

    // Export honesty at the dock boundary: the demo report the session would
    // export carries the synthetic marker on the document itself.
    const auto session = dock.sessionState();
    CHECK( session.lastStudyReport.value( QStringLiteral( "synthetic" ) ).toBool() );
    CHECK( session.lastStudyReport.value( QStringLiteral( "synthetic_note" ) )
               .toString()
               .contains( QStringLiteral( "not derived from recorded runs" ) ) );
}

TEST_CASE( "studio dock presents a production study designer by default",
           "[experiment_studio][dock][ux]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    qputenv( "SICNU_UI_DEMO_MODE", QByteArrayLiteral( "0" ) );
    ExperimentStudioDock dock;
    const auto buttons = dock.findChildren<QPushButton *>();
    int demoLikeButtonCount = 0;
    for ( QPushButton *button : buttons )
    {
        if ( button->text().contains( QStringLiteral( "demo" ), Qt::CaseInsensitive )
             || button->text().contains( QStringLiteral( "Synthetic" ), Qt::CaseInsensitive ) )
        {
            ++demoLikeButtonCount;
            CHECK( button->isHidden() );
        }
    }
    // A text rename must fail here rather than turn the loop above into a
    // zero-match no-op. Production currently has exactly the two demo-only
    // entry points named by the fixture.
    REQUIRE( demoLikeButtonCount == 2 );
    auto *tabs = dock.findChild<QTabWidget *>();
    REQUIRE( tabs != nullptr );
    CHECK( tabs->tabText( 0 ) == QStringLiteral( "Study Designer" ) );
    auto *scroll = dock.findChild<QScrollArea *>( QStringLiteral( "rsStudioDesignerScroll" ) );
    REQUIRE( scroll != nullptr );
    CHECK( scroll->widgetResizable() );
    dock.resize( 640, 360 );
    dock.show();
    QCoreApplication::processEvents();
    // Every studio page shares the same scrolling contract (#1822) — the
    // designer used to be the only scrollable tab.
    CHECK( tabs->count() == 7 );
    for ( int i = 0; i < tabs->count(); ++i )
    {
      INFO( "tab " << i << ": " << tabs->tabText( i ).toStdString() );
      auto *pageScroll = qobject_cast<QScrollArea *>( tabs->widget( i ) );
      REQUIRE( pageScroll != nullptr );
      CHECK( pageScroll->widgetResizable() );
      CHECK( pageScroll->widget() != nullptr );
    }
    // Font/DPI-independent scrollability: the content is at least as tall as
    // the viewport. A raw scrollBar->maximum() > 0 depends on platform fonts.
    REQUIRE( scroll->widget() != nullptr );
    CHECK( scroll->widget()->sizeHint().height() >= scroll->viewport()->height() );
    auto *algorithm = dock.findChild<QLineEdit *>( QStringLiteral( "rsStudioAlgorithmEdit" ) );
    REQUIRE( algorithm != nullptr );
    CHECK( algorithm->isReadOnly() );

    // D1 (R29-T04): the design gate consumes the REAL input field — a
    // valid design requires an existing input raster the run could open.
    QLineEdit *inputRaster = nullptr;
    for ( QLineEdit *edit : dock.findChildren<QLineEdit *>() )
        if ( edit->placeholderText().contains( QStringLiteral( "Input raster" ) ) )
            inputRaster = edit;
    REQUIRE( inputRaster != nullptr );
    QTemporaryDir inputDir;
    const QString inputPath = inputDir.filePath( "ndvi_input.tif" );
    {
        GDALDriverH driver = GDALGetDriverByName( "GTiff" );
        REQUIRE( driver != nullptr );
        GDALDatasetH ds = GDALCreate( driver, inputPath.toUtf8().constData(), 8, 8, 1,
                                      GDT_Float32, nullptr );
        REQUIRE( ds != nullptr );
        GDALClose( ds );
    }
    inputRaster->setText( inputPath );

    bool validated = false;
    for ( QPushButton *button : buttons )
    {
        if ( button->text() == QLatin1String( "Validate Study Design" ) )
        {
            button->click();
            validated = true;
        }
    }
    REQUIRE( validated );
    auto *summary = dock.findChild<QLabel *>( QStringLiteral( "rsStudioDesignerSummary" ) );
    REQUIRE( summary != nullptr );
    INFO( summary->text().toStdString() );
    CHECK( summary->text().contains( QStringLiteral( "Valid design" ) ) );
    CHECK( !dock.sessionState().designerDraft.isEmpty() );

    inputRaster->clear();
    dock.validateDesigner();
    CHECK( summary->text().contains( QStringLiteral( "invalid" ) ) );
    CHECK( dock.sessionState().designerDraft.isEmpty() );
    qunsetenv( "SICNU_UI_DEMO_MODE" );
}

TEST_CASE( "studio dock store open failures are typed and honest",
           "[experiment_studio][dock][store]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    ExperimentStudioDock dock;

    // A missing store file is a typed refusal, never a silent half-open.
    CHECK( !dock.openLiveStoreAtPath( QStringLiteral( "/definitely/not/here.sqlite" ) ) );

    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString storeA = createEmptyStore( dir, QStringLiteral( "store-a.sqlite" ) );
    REQUIRE( !storeA.isEmpty() );
    CHECK( dock.openLiveStoreAtPath( storeA ) );

    // With a live store open, the demo matrix is refused: synthetic rows must
    // not contaminate a session that can export live capsule refs.
    dock.loadDemoThresholdStudy();
    CHECK( matrixStatus( dock )->text().contains( QStringLiteral( "refused" ) ) );
    CHECK( dock.sessionState().lastStudyReport.isEmpty() );
}

TEST_CASE( "studio spatial comparison requires a report and two selected points",
           "[experiment_studio][dock][compare]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    ExperimentStudioDock dock;
    auto *log = dock.findChild<QPlainTextEdit *>( QStringLiteral( "rsStudioSpatialLog" ) );
    REQUIRE( log );
    auto *matrix = dock.findChild<QTableWidget *>( QStringLiteral( "rsStudioMatrixTable" ) );
    REQUIRE( matrix );
    CHECK( matrix->editTriggers() == QAbstractItemView::NoEditTriggers );

    dock.compareSelectedSpatial();
    CHECK( log->toPlainText().startsWith( QStringLiteral( "Run a study" ) ) );

    dock.applySyntheticRunMatrix();
    dock.compareSelectedSpatial();
    CHECK( log->toPlainText().startsWith( QStringLiteral( "Select exactly two" ) ) );

    REQUIRE( matrix->rowCount() >= 2 );
    matrix->setRangeSelected( QTableWidgetSelectionRange( 0, 0, 1, matrix->columnCount() - 1 ), true );
    dock.compareSelectedSpatial();
    CHECK( log->toPlainText().contains( QStringLiteral( "synthetic://" ) ) );
}

TEST_CASE( "studio dock busy gate keeps store A runs from publishing over store B",
           "[experiment_studio][dock][storeswitch]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString storeA = createEmptyStore( dir, QStringLiteral( "store-a.sqlite" ) );
    const QString storeB = createEmptyStore( dir, QStringLiteral( "store-b.sqlite" ) );
    REQUIRE( !storeA.isEmpty() );
    REQUIRE( !storeB.isEmpty() );
    const QString inputRaster = dir.filePath( QStringLiteral( "input.tif" ) );
    writeInputRaster( inputRaster, 1024 );

    auto dock = std::make_unique<ExperimentStudioDock>();
    REQUIRE( dock->openLiveStoreAtPath( storeA ) );
    setTextInput( *dock, QStringLiteral( "input" ), inputRaster );
    // Enough unsubmitted points that cancellation must bite even after the
    // first execution appears in the store. A five-point tiny fixture can
    // finish the in-flight window before the cancel request lands, which was
    // why the old 0..5 row-count assertion proved nothing. The design must
    // stay inside the run budget: validation refuses oversampled designs
    // fail-closed (study.budget_exceeded) rather than silently capping them.
    studioStepsSpin( *dock )->setValue( 40 );
    studioMaxRunsSpin( *dock )->setValue( 40 );

    runLiveButton( *dock )->click();
    // Busy is observable at the UI boundary: the run button is disabled the
    // moment the worker exists, and re-enabled only after the queued result
    // landed (the same window the store gate must cover).
    REQUIRE( waitFor( [ & ] { return !runLiveButton( *dock )->isEnabled(); }, 5000 ) );

    // The gate: no store switch while the run is in flight — store B stays
    // untouched by run A's eventual callback.
    CHECK( !dock->openLiveStoreAtPath( storeB ) );

    // Cancel only after the first run row exists. Cancelling before the
    // runner's first submission is truthful too, but records zero rows and
    // therefore cannot prove that the cooperative flag reaches in-flight
    // work; polling at a fine cadence keeps the race window small while the
    // 1 Mi-pixel input keeps the first execution observable.
    REQUIRE( waitFor( [ & ] {
        return countRows( storeA, "SELECT COUNT(*) FROM experiment_runs" ) > 0;
    }, 10000, 2 ) );
    dock->cancelLiveStudy();
    // The cancellation request is synchronous at the dock boundary. If this
    // status never appears, the cancel slot itself is broken regardless of
    // where the worker happens to observe the cooperative flag.
    CHECK( matrixStatus( *dock )->text().contains( QStringLiteral( "Cancellation requested" ) ) );
    // The cooperative cancel flag is set immediately; where it lands decides
    // how many of the forty-point design ever get submitted — the store
    // records EXACTLY that truth, never a fabricated completion.
    REQUIRE( waitFor( [ & ] { return runLiveButton( *dock )->isEnabled(); }, 30000 ) );
    CHECK( matrixStatus( *dock )->text().contains( QStringLiteral( "live study" ) ) );
    // The pre-cancel wait already observed a row, and the forty-run budget
    // caps the forty-step design at forty executions.
    const qlonglong rowsA = countRows( storeA, "SELECT COUNT(*) FROM experiment_runs" );
    CHECK( rowsA >= 1 );
    CHECK( rowsA <= 40 );
    // At least one started execution must have been drained through the
    // truthful cancelled transition. If cancelLiveStudy() only updates the
    // label (or drops the shared flag), every started row can complete and
    // this oracle fails even though the broad terminal-count checks pass.
    CHECK( countRows( storeA,
                      "SELECT COUNT(*) FROM experiment_runs WHERE status = 'cancelled'" ) >= 1 );
    CHECK( countRows( storeA,
                      "SELECT COUNT(*) FROM experiment_runs WHERE status IN"
                      " ('completed','failed','cancelled')" ) == rowsA );
    CHECK( countRows( storeB, "SELECT COUNT(*) FROM experiment_runs" ) == 0 );

    // After the queued result landed the gate reopens and a switch works.
    CHECK( dock->openLiveStoreAtPath( storeB ) );

    // Restore the small five-point design before the uncancelled control run;
    // the forty-point shape above exists only to keep cancellation observable.
    // A full study on store B then records EVERY sampled point — and store A's
    // pre-cancel truth stays exactly as it was.
    studioStepsSpin( *dock )->setValue( 5 );
    runLiveButton( *dock )->click();
    REQUIRE( waitFor( [ & ] { return !runLiveButton( *dock )->isEnabled(); }, 5000 ) );
    REQUIRE( waitFor( [ & ] { return runLiveButton( *dock )->isEnabled(); }, 120000 ) );
    CHECK( matrixStatus( *dock )->text().contains( QStringLiteral( "live study" ) ) );
    CHECK( countRows( storeB, "SELECT COUNT(*) FROM experiment_runs" ) == 5 );
    CHECK( countRows( storeA, "SELECT COUNT(*) FROM experiment_runs" ) == rowsA );
    drainStudyThreads();
}

TEST_CASE( "studio dock refuses recorded-run browsing while a live run is in flight",
           "[experiment_studio][dock][storeswitch]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString storeA = createEmptyStore( dir, QStringLiteral( "store-a.sqlite" ) );
    REQUIRE( !storeA.isEmpty() );
    const QString inputRaster = dir.filePath( QStringLiteral( "input.tif" ) );
    writeInputRaster( inputRaster, 1024 );

    auto dock = std::make_unique<ExperimentStudioDock>();
    REQUIRE( dock->openLiveStoreAtPath( storeA ) );
    setTextInput( *dock, QStringLiteral( "input" ), inputRaster );
    studioStepsSpin( *dock )->setValue( 40 );
    studioMaxRunsSpin( *dock )->setValue( 40 );

    runLiveButton( *dock )->click();
    REQUIRE( waitFor( [ & ] { return !runLiveButton( *dock )->isEnabled(); }, 5000 ) );

    // While the worker holds store transactions, the recorded-run browser must
    // refuse instead of blocking the GUI thread on the store mutex — the same
    // discipline the bundle-import paths already enforce.
    auto *browseRunsBtn = dock->findChild<QPushButton *>( QStringLiteral( "rsStudioOpenRecordedRunBtn" ) );
    REQUIRE( browseRunsBtn != nullptr );
    browseRunsBtn->click();
    QCoreApplication::processEvents();
    bool refusalSeen = false;
    for ( QPlainTextEdit *log : dock->findChildren<QPlainTextEdit *>() )
    {
        if ( log->toPlainText().contains( QStringLiteral( "in progress" ), Qt::CaseInsensitive )
             || log->toPlainText().contains( QStringLiteral( "in flight" ), Qt::CaseInsensitive ) )
            refusalSeen = true;
    }
    CHECK( refusalSeen );

    dock->cancelLiveStudy();
    REQUIRE( waitFor( [ & ] { return runLiveButton( *dock )->isEnabled(); }, 30000 ) );
    drainStudyThreads();
}

TEST_CASE( "live dock shutdown retirement is idempotent before registry drain",
           "[experiment_studio][dock][lifetime][shutdown]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString storeA = createEmptyStore( dir, QStringLiteral( "store-a.sqlite" ) );
    const QString storeB = createEmptyStore( dir, QStringLiteral( "store-b.sqlite" ) );
    const QString inputRaster = dir.filePath( QStringLiteral( "input.tif" ) );
    writeInputRaster( inputRaster, 2048 );

    auto dock = std::make_unique<ExperimentStudioDock>();
    REQUIRE( dock->openLiveStoreAtPath( storeA ) );
    setTextInput( *dock, QStringLiteral( "input" ), inputRaster );
    runLiveButton( *dock )->click();
    REQUIRE( waitFor( [ & ] { return !runLiveButton( *dock )->isEnabled(); }, 5000 ) );
    REQUIRE_FALSE( dock->openLiveStoreAtPath( storeB ) );

    // GUI main performs this handoff while the dock and all execution
    // authorities are still alive, then drains the registry. A second call
    // (including the later destructor call) must be a harmless no-op.
    dock->retireLiveStudyForShutdown();
    auto &registry = sicnu::app::StudyThreadRegistry::instance();
    CHECK( registry.pendingCount() <= 1 );
    CHECK( runLiveButton( *dock )->isEnabled() );
    CHECK( dock->openLiveStoreAtPath( storeB ) );
    dock->retireLiveStudyForShutdown();
    drainStudyThreads();
    dock->retireLiveStudyForShutdown();
}

TEST_CASE( "studio dock destruction with a study in flight is clean",
           "[experiment_studio][dock][lifetime]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString storeA = createEmptyStore( dir, QStringLiteral( "store-a.sqlite" ) );
    const QString inputRaster = dir.filePath( QStringLiteral( "input.tif" ) );
    writeInputRaster( inputRaster );

    auto dock = std::make_unique<ExperimentStudioDock>();
    REQUIRE( dock->openLiveStoreAtPath( storeA ) );
    setTextInput( *dock, QStringLiteral( "input" ), inputRaster );
    runLiveButton( *dock )->click();
    REQUIRE( waitFor( [ & ] { return !runLiveButton( *dock )->isEnabled(); }, 5000 ) );

    // Close mid-run: the destructor raises the cooperative cancel flag and
    // transfers ownership to the process reaper. The worker must be drained
    // before this test's temporary store and Qt/QGIS world are destroyed.
    const auto session = dock->sessionState(); // refs survive for assertions
    dock.reset();
    QApplication::processEvents();

    // Terminal store rows are necessary but not sufficient: report generation
    // still reads the store after the final row is written. The registry's
    // join is the actual end-of-worker proof (#2233).
    CHECK( waitFor(
        [ & ] {
            const qlonglong opened =
                countRows( storeA, "SELECT COUNT(*) FROM experiment_runs" );
            const qlonglong terminal = countRows(
                storeA,
                "SELECT COUNT(*) FROM experiment_runs WHERE status IN"
                " ('completed','failed','cancelled')" );
            return opened >= 0 && opened == terminal;
        },
        30000 ) );
    drainStudyThreads();
}

TEST_CASE( "studio dock matrix table population and reset honesty",
           "[experiment_studio][dock][matrix_table]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    ExperimentStudioDock dock;
    auto *table = matrixTable( dock );
    REQUIRE( table != nullptr );
    CHECK( table->rowCount() == 0 );

    dock.loadDemoThresholdStudy();
    CHECK( table->rowCount() == 5 );
    CHECK( matrixStatus( dock )->text().contains( QStringLiteral( "points=5" ) ) );

    // Opening a fresh live store clears any demo/previous report rows honestly
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString storePath = createEmptyStore( dir, QStringLiteral( "test-matrix.sqlite" ) );
    REQUIRE( !storePath.isEmpty() );
    CHECK( dock.openLiveStoreAtPath( storePath ) );
    CHECK( table->rowCount() == 0 );
    CHECK( matrixStatus( dock )->text().contains( QStringLiteral( "No report loaded" ) ) );
}

TEST_CASE( "studio dock exception barrier handles invalid backend gracefully",
           "[experiment_studio][dock][exception_barrier][issue1492]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString storePath = createEmptyStore( dir, QStringLiteral( "test-barrier.sqlite" ) );
    REQUIRE( !storePath.isEmpty() );

    // An existing-but-unreadable raster passes the D1 existence gate, so the
    // worker really starts; the backend then refuses it during execution.
    // (A non-existent path returns before m_liveRunThread is created and
    // never exercises the barrier this case is named for.)
    const QString invalidRaster = dir.filePath( QStringLiteral( "invalid.tif" ) );
    {
        QFile invalid( invalidRaster );
        REQUIRE( invalid.open( QIODevice::WriteOnly ) );
        REQUIRE( invalid.write( "junk" ) == 4 );
    }
    auto dock = std::make_unique<ExperimentStudioDock>();
    REQUIRE( dock->openLiveStoreAtPath( storePath ) );
    setTextInput( *dock, QStringLiteral( "input" ), invalidRaster );

    // Run study: worker thread runs with exception barrier.
    // Must NOT crash or call std::terminate() even if execution throws.
    runLiveButton( *dock )->click();
    REQUIRE( waitFor( [ & ] { return !runLiveButton( *dock )->isEnabled(); }, 5000 ) );
    REQUIRE( waitFor( [ & ] { return runLiveButton( *dock )->isEnabled(); }, 30000 ) );

    auto *summary = dock->findChild<QLabel *>( QStringLiteral( "rsStudioDesignerSummary" ) );
    REQUIRE( summary != nullptr );
    CHECK( ( summary->text().contains( QStringLiteral( "5 failed" ) )
           || matrixStatus( *dock )->text().contains( QStringLiteral( "5 failed" ) ) ) );
    CHECK( countRows( storePath,
                      "SELECT COUNT(*) FROM experiment_runs WHERE status = 'failed'" ) == 5 );
    drainStudyThreads();
}

TEST_CASE( "studio dock rapid destruction during active study run",
           "[experiment_studio][dock][rapid_destruction][issue1492]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    for ( int i = 0; i < 5; ++i )
    {
        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        const QString storePath = createEmptyStore( dir, QStringLiteral( "test-rapid-destruct.sqlite" ) );
        REQUIRE( !storePath.isEmpty() );
        const QString inputRaster = dir.filePath( QStringLiteral( "input.tif" ) );
        writeInputRaster( inputRaster );

        auto dock = std::make_unique<ExperimentStudioDock>();
        REQUIRE( dock->openLiveStoreAtPath( storePath ) );
        setTextInput( *dock, QStringLiteral( "input" ), inputRaster );

        runLiveButton( *dock )->click();
        // Thread creation and the busy transition are synchronous in
        // runLiveStudy; this proves the reset below really happens with
        // m_liveRunThread non-null rather than after a pre-thread refusal.
        REQUIRE( !runLiveButton( *dock )->isEnabled() );
        // Immediately destroy dock while background thread is active
        dock.reset();
        drainStudyThreads();
    }
}

TEST_CASE( "studio dock matrix table displays bounded rows for large study reports",
           "[experiment_studio][dock][matrix_table][bounding]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    ExperimentStudioDock dock;
    auto *table = matrixTable( dock );
    REQUIRE( table != nullptr );

    auto *spin = dock.findChild<QSpinBox *>();
    REQUIRE( spin != nullptr );
    spin->setValue( 800 );
    dock.applySyntheticRunMatrix();

    // Table rows must be bounded to 500, avoiding heap blowup
    CHECK( table->rowCount() == 500 );
    CHECK( matrixStatus( dock )->text().contains( QStringLiteral( "preview limited to first 500 of 800 rows" ) ) );
}

TEST_CASE( "studio dock matrix keeps requested page synchronized with clamped page",
           "[experiment_studio][dock][matrix_table][paging]" )
{
    ensureQgisApplication();
    resetStudioSessionDir();
    ExperimentStudioDock dock;

    auto *spin = dock.findChild<QSpinBox *>();
    auto *next = dock.findChild<QPushButton *>( QStringLiteral( "rsStudioMatrixNextPage" ) );
    auto *pageLabel = dock.findChild<QLabel *>( QStringLiteral( "rsStudioMatrixPageLabel" ) );
    REQUIRE( spin != nullptr );
    REQUIRE( next != nullptr );
    REQUIRE( pageLabel != nullptr );

    spin->setValue( 800 );
    dock.applySyntheticRunMatrix();
    next->click();
    REQUIRE( pageLabel->text().contains( QStringLiteral( "page 2 / 2" ) ) );

    spin->setValue( 400 );
    dock.applySyntheticRunMatrix();
    REQUIRE( pageLabel->text().contains( QStringLiteral( "page 1 / 1" ) ) );

    spin->setValue( 800 );
    dock.applySyntheticRunMatrix();
    CHECK( pageLabel->text().contains( QStringLiteral( "page 1 / 2" ) ) );
}
