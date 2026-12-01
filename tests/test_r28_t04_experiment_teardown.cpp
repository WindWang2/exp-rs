// test_r28_t04_experiment_teardown.cpp — #1805 F18: the experiment studio
// dock destructor must not block the GUI thread on the live study worker.
//
// ~ExperimentStudioDock used to join m_liveRunThread (and every retired
// reaper) synchronously — up to 60 s of frozen UI while one long study
// point drained, because the cooperative cancel flag is only observed
// BETWEEN study points. The fix hands ownership to a process-level reaper
// registry and delivers the worker's result through a GUI-thread-constructed
// QPointer. This suite pins destructor promptness while a real threshold
// provider is blocked inside run() and proves the registry ultimately joins
// it. An explicit provider-entry gate avoids a false pass when the worker has
// not been scheduled yet.
#include <catch2/catch_test_macros.hpp>

#include <qgsapplication.h>

#include <QElapsedTimer>
#include <QEventLoop>
#include <QLineEdit>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTimer>

#include "app/experiment_studio/experiment_studio_dock.h"
#include "app/experiment_studio/study_thread_registry.h"
#include "experiment/experiment_store.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/rs/rs_threshold_raster_operator.h"
#include "processing/framework/atomic_algorithm_adapter.h"
#include "processing/framework/atomic_algorithm_registry.h"

#include <gdal.h>

#include <sqlite3.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <memory>
#include <thread>
#include <vector>

using sicnu::app::ExperimentStudioDock;

namespace
{

void ensureQgisApplication()
{
    if ( QApplication::instance() )
        return;
    qputenv( "QT_QPA_PLATFORM", QByteArrayLiteral( "offscreen" ) );
    static int argc = 1;
    static char appName[] = "test_r28_t04_experiment_teardown";
    static char *argv[] = { appName, nullptr };
    static auto *application = new QgsApplication( argc, argv, true );
    ( void ) application;
    QgsApplication::initQgis();
}

qlonglong countRows( const QString &storePath, const char *sql )
{
    sqlite3 *db = nullptr;
    if ( sqlite3_open_v2( storePath.toUtf8().constData(), &db, SQLITE_OPEN_READONLY,
                          nullptr ) != SQLITE_OK )
        return -1;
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

bool waitFor( const std::function<bool()> &predicate, int timeoutMs )
{
    QElapsedTimer timer;
    timer.start();
    while ( !predicate() )
    {
        if ( timer.elapsed() > timeoutMs )
            return false;
        QEventLoop loop;
        QTimer::singleShot( 20, &loop, &QEventLoop::quit );
        loop.exec();
    }
    return true;
}

QString writeRaster( const QString &path, int size )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    const char *options[] = { "TILED=YES", "BLOCKXSIZE=512", "BLOCKYSIZE=512",
                              nullptr };
    GDALDatasetH dataset = GDALCreate( driver, path.toUtf8().constData(), size, size,
                                       1, GDT_Float32, const_cast<char **>( options ) );
    REQUIRE( dataset != nullptr );
    GDALRasterBandH band = GDALGetRasterBand( dataset, 1 );
    const int rows = 512;
    std::vector<float> line( static_cast<size_t>( size ) * rows, 0.25f );
    for ( int y = 0; y < size; y += rows )
    {
        const int h = std::min( rows, size - y );
        REQUIRE( GDALRasterIO( band, GF_Write, 0, y, size, h, line.data(), size, h,
                               GDT_Float32, 0, 0 ) == CE_None );
    }
    GDALClose( dataset );
    return path;
}

constexpr char kF18GatedAlgorithm[] = "test:f18_gated_threshold";

struct GatedThresholdState
{
    std::promise<void> release;
    std::shared_future<void> gate = release.get_future().share();
    std::atomic<bool> entered{ false };
};

/// Real threshold provider with a deterministic entry gate. F18 destroys the
/// dock only after run() has entered and is blocked here, so a synchronous
/// legacy join cannot pass merely because the worker was not scheduled yet.
class GatedThresholdOperator final : public sicnu::operators::rs::RsThresholdRasterOperator
{
  public:
    explicit GatedThresholdOperator( std::shared_ptr<GatedThresholdState> state )
        : m_state( std::move( state ) )
    {
    }

    std::string name() const override { return kF18GatedAlgorithm; }

    Json::Value run( const Json::Value &params,
                     sicnu::operators::RSOperatorContext &context ) override
    {
        m_state->entered.store( true, std::memory_order_release );
        // Bound a broken test harness too: a legacy blocking destructor must
        // fail F18's timing assertion rather than hang the suite forever.
        m_state->gate.wait_for( std::chrono::seconds( 30 ) );
        return RsThresholdRasterOperator::run( params, context );
    }

  private:
    std::shared_ptr<GatedThresholdState> m_state;
};

} // namespace

TEST_CASE( "study reaper registry drain is bounded, observable and idempotent",
           "[r28t04][experiment_studio][f18][teardown]" )
{
    ensureQgisApplication(); // waitFor() below runs a Qt event loop
    auto &registry = sicnu::app::StudyThreadRegistry::instance();
    REQUIRE( registry.pendingCount() == 0 );

    std::promise<void> release;
    const auto gate = release.get_future().share();
    struct WorkerState
    {
        std::atomic<bool> entered{ false };
        std::atomic<bool> finished{ false };
    };
    const auto state = std::make_shared<WorkerState>();
    std::thread worker( [gate, state]() {
        state->entered.store( true, std::memory_order_release );
        gate.wait();
        state->finished.store( true, std::memory_order_release );
    } );
    REQUIRE( registry.retire( worker ) );
    CHECK_FALSE( worker.joinable() );
    REQUIRE( waitFor( [&] { return state->entered.load( std::memory_order_acquire ); }, 2000 ) );
    CHECK( registry.pendingCount() == 1 );

    // A zero deadline must not wait for or silently forget a live worker.
    CHECK_FALSE( registry.drain( std::chrono::milliseconds( 0 ) ) );
    CHECK( registry.pendingCount() == 1 );

    release.set_value();
    REQUIRE( registry.drain( std::chrono::seconds( 2 ) ) );
    CHECK( state->finished.load( std::memory_order_acquire ) );
    CHECK( registry.pendingCount() == 0 );
    CHECK( registry.drain( std::chrono::milliseconds( 0 ) ) );

    // Successive submissions must not leave a retired-reaper list behind:
    // every completed worker is joined and removed before drain returns.
    std::atomic<int> completed{ 0 };
    for ( int i = 0; i < 64; ++i )
    {
        std::thread worker( [&completed]() {
            completed.fetch_add( 1, std::memory_order_relaxed );
        } );
        REQUIRE( registry.retire( worker ) );
        CHECK_FALSE( worker.joinable() );
    }
    REQUIRE( registry.drain( std::chrono::seconds( 2 ) ) );
    CHECK( completed.load( std::memory_order_relaxed ) == 64 );
    CHECK( registry.pendingCount() == 0 );
}

TEST_CASE( "dock destructor returns promptly while a long study point is mid-flight (F18)",
           "[r28t04][experiment_studio][f18][teardown]" )
{
    ensureQgisApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString store = dir.filePath( QStringLiteral( "store.sqlite" ) );
    sicnu::experiment::ExperimentStore opener;
    REQUIRE( opener.open( store ) );

    // A real threshold provider is gated at operator entry. This proves the
    // point is genuinely mid-flight before destruction, independently of
    // worker scheduling and raster size.
    const QString input = writeRaster( dir.filePath( QStringLiteral( "input.tif" ) ), 64 );
    const auto state = std::make_shared<GatedThresholdState>();
    auto &operators = sicnu::operators::RSOperatorRegistry::instance();
    operators.registerOperator( kF18GatedAlgorithm, [state]() {
        return std::make_unique<GatedThresholdOperator>( state );
    } );
    auto &algorithms = sicnu::processing::AtomicAlgorithmRegistry::instance();
    algorithms.registerAdapter( std::make_shared<sicnu::processing::RsOperatorAdapter>(
        std::make_unique<GatedThresholdOperator>( state ) ) );

    auto dock = std::make_unique<ExperimentStudioDock>();
    auto &registry = sicnu::app::StudyThreadRegistry::instance();
    bool released = false;
    const auto releaseGate = [&] {
        if ( !released )
        {
            released = true;
            state->release.set_value();
        }
    };
    // Any assertion failure must still release, retire and join the worker
    // before the temporary store and registered providers disappear.
    const auto cleanup = qScopeGuard( [&] {
        releaseGate();
        if ( dock )
            dock->retireLiveStudyForShutdown();
        if ( !registry.drain( std::chrono::seconds( 30 ) ) )
        {
            std::fputs( "F18 cleanup could not drain the gated provider\n", stderr );
            std::_Exit( EXIT_FAILURE );
        }
        operators.unregisterOperator( kF18GatedAlgorithm );
        algorithms.unregisterAdapter( kF18GatedAlgorithm );
    } );
    REQUIRE( dock->openLiveStoreAtPath( store ) );

    auto *algorithm = dock->findChild<QLineEdit *>( QStringLiteral( "rsStudioAlgorithmEdit" ) );
    REQUIRE( algorithm != nullptr );
    algorithm->setText( QString::fromLatin1( kF18GatedAlgorithm ) );

    bool inputFound = false;
    const auto edits = dock->findChildren<QLineEdit *>();
    for ( QLineEdit *edit : edits )
    {
        if ( edit->placeholderText().contains( QStringLiteral( "input" ),
                                               Qt::CaseInsensitive ) )
        {
            edit->setText( input );
            inputFound = true;
        }
    }
    REQUIRE( inputFound );

    QPushButton *run = dock->findChild<QPushButton *>( QStringLiteral( "rsStudioRunLiveBtn" ) );
    REQUIRE( run != nullptr );
    run->click();
    REQUIRE( waitFor( [ & ] { return !run->isEnabled(); }, 5000 ) );
    REQUIRE( waitFor( [ & ] { return state->entered.load( std::memory_order_acquire ); }, 5000 ) );
    CHECK_FALSE( released );

    QElapsedTimer teardown;
    teardown.start();
    dock.reset(); // F18: must NOT block on the gated provider's join
    const qint64 elapsedMs = teardown.elapsed();

    // 1.5 s remains the existing promptness budget. The provider is known to
    // be inside run() and cannot finish until releaseGate() below.
    CHECK( elapsedMs < 1500 );
    WARN( "F18 teardown took " << elapsedMs << " ms" );

    // Destruction transfers (never detaches) ownership to the process registry.
    CHECK( registry.pendingCount() == 1 );
    releaseGate();

    // Wait for the run's store truth, then explicitly join the worker and its
    // Qt/QGIS dependencies before the temporary store and application die.
    REQUIRE( waitFor(
        [ & ] {
            const qlonglong opened = countRows( store, "SELECT COUNT(*) FROM experiment_runs" );
            const qlonglong terminal = countRows(
                store,
                "SELECT COUNT(*) FROM experiment_runs WHERE status IN"
                " ('completed','failed','cancelled')" );
            return opened > 0 && opened == terminal;
        },
        180000 ) );
    REQUIRE( registry.drain( std::chrono::seconds( 30 ) ) );
    CHECK( registry.pendingCount() == 0 );
}
