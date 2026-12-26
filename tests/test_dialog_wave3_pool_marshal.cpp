// test_dialog_wave3_pool_marshal.cpp — R2-02 regression (foundation CI-green
// + new-code review track): the dialogs' pool-thread completion path must
// never dereference the dialog QPointer on the pool thread. The marshal
// target is qApp; the queued lambda runs on the GUI thread where its
// `if (!self)` guard is synchronized with destruction.
//
// Test 1 drives the full marshal path end-to-end: an examination over a
// missing input lands through marshalTo(qApp, …) and the honest per-item
// row appears. Test 2 is the lifetime contract: a dialog destroyed while its
// batch is on the pool survives the landing (sanitizer builds abort on any
// stale dereference).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QCoreApplication>
#include <QTemporaryDir>

#include <gdal_priv.h>

#include "app/dialogs/data_doctor_dialog.h"
#include "app/widgets/rs_scan_pool.h"
#include "support/bounded_wait.h"

using sicnu::app::DataDoctorDialog;

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_dialog_wave3_pool_marshal";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "pool-marshal-wave3" ) );
}

QString createTestRaster( const QString &dirPath, const QString &name )
{
    GDALAllRegister();
    const QString path = dirPath + QLatin1Char( '/' ) + name;
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    constexpr int W = 16, H = 16;
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( H ), 0.0, -1.0 };
    ds->SetGeoTransform( gt );
    std::vector<float> line( W, 1.0f );
    for ( int row = 0; row < H; ++row )
        ds->GetRasterBand( 1 )->RasterIO(
            GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

} // namespace

TEST_CASE( "doctor dialog delivers a batch landing through the qApp marshal",
           "[app][data_doctor][wave3][r2_02]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    DataDoctorDialog dialog;
    bool finished = false;
    QObject::connect( &dialog, &DataDoctorDialog::examinationFinished,
                      [&]( int, int, int ) { finished = true; } );
    // A missing input must produce an honest per-item row, not a silent drop.
    dialog.addPath( dir.path() + QStringLiteral( "/missing-input.tif" ) );
    dialog.startExamination();

    REQUIRE( sicnu_test::waitUntil(
        [&] {
            QCoreApplication::processEvents();
            return finished;
        },
        30000, [] { return "examinationFinished lands through the qApp marshal"; } ) );
    REQUIRE( finished );
    REQUIRE( dialog.findingCount() >= 1 );
    REQUIRE( dialog.findingText( 0 ).contains( QStringLiteral( "missing-input.tif" ) ) );
}

TEST_CASE( "doctor dialog destroyed mid-examination survives the pool landing",
           "[app][data_doctor][wave3][r2_02][lifetime]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    // A real raster keeps the batch busy enough to overlap the destruction.
    const QString raster = createTestRaster( dir.path(), QStringLiteral( "wave3-race.tif" ) );

    auto *dialog = new DataDoctorDialog;
    dialog->addPath( raster );
    dialog->startExamination();
    // Destroy while the batch may still be on the pool: the marshal target is
    // qApp and the queued lambda's QPointer guard runs on the GUI thread —
    // the landing must be dropped, never dereference the dying dialog.
    dialog->deleteLater();

    // Drain until the pool task and the queued marshal have both had their
    // turn. Survival IS the oracle here (a stale dereference aborts under
    // ASan and corrupts the heap under glibc).
    REQUIRE( sicnu_test::waitUntil(
        [] {
            // TE-05-F02: the old predicate returned true on its first call
            // (with a fixed 5 ms slice) even when the pool task was still
            // running. Pump, wait for actual pool completion (bounded 20 ms
            // per tick inside waitUntil's 10 s budget), then pump again so
            // the queued marshal landing is delivered before exiting.
            auto &pool = sicnu::app::RsScanPool::instance().pool();
            QCoreApplication::processEvents();
            const bool poolDrained = pool.waitForDone( 20 );
            QCoreApplication::processEvents();
            return poolDrained;
        },
        10000, [] { return "pool drains and queued marshal is delivered"; } ) );
    SUCCEED( "dialog destroyed mid-flight: landing dropped without touching freed memory" );
}
