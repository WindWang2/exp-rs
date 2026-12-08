// test_results_panel_wave3_modal_refresh.cpp — R2-01 regression (foundation
// CI-green + new-code review track): onExport/onDiscard must hold the
// selected OutputRecord BY VALUE across modal dialogs. A dock refresh()
// (assetAdded/assetChanged → 250 ms debounce) can land inside the modal
// event loop and reallocate m_lastRecords; the pre-fix code read
// `record->assetId` / `*record` from the freed buffer after the dialog
// returned. This test replays that interleaving deterministically: the
// modal helper swaps the record set (with enough new rows to force a
// reallocation) while the confirmation box is open, then answers Yes.
//
// Oracle: the reap acts on the ORIGINAL asset id — the source file is
// really deleted and the flow completes without touching freed memory
// (ASan/sanitizer builds turn a regression into a hard abort).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QFile>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>

#include <gdal_priv.h>

#include "agent/workspace_state.h"
#include "data/asset_types.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/source_descriptor.h"
#include "support/bounded_wait.h"
#include "agent/widgets/results_panel_widget.h"
#include "processing/framework/output_catalog.h"

using namespace sicnu::data;

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_results_panel_wave3_modal_refresh";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "results-panel-wave3" ) );
}

/// Minimal 16x16 GeoTIFF (same recipe as test_data_manager_reap).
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
    ds->SetProjection(
        "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
        "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    std::vector<float> line( W, 1.0f );
    for ( int row = 0; row < H; ++row )
        ds->GetRasterBand( 1 )->RasterIO(
            GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return path;
}

/// While a modal dialog pumps: swap the record set under the panel (the
/// refresh() landing the dock would deliver mid-dialog), then answer the
/// message box. The swap allocates well past the previous buffer so a
/// pre-fix read of the stale `selectedRecord()` pointer lands in freed
/// memory. Guarded by QPointer: once the panel (or the binary's single test
/// case) is gone, the queued probe self-terminates instead of re-arming.
void armRefreshInsideModal( QPointer<sicnu::agent::ResultsPanelWidget> panel, int budget = 8 )
{
    if ( budget <= 0 || panel.isNull() )
        return;
    QTimer::singleShot( 0, QCoreApplication::instance(), [panel, budget] {
        if ( panel.isNull() )
            return;
        if ( QApplication::activeModalWidget() != nullptr )
        {
            QVector<sicnu::outputs::OutputRecord> churn;
            for ( int i = 0; i < 64; ++i )
            {
                sicnu::outputs::OutputRecord record;
                record.executionId = "task-churn";
                record.assetId = "churn-" + std::to_string( i );
                record.path = "/data/churn-" + std::to_string( i ) + ".tif";
                record.displayName = "churn-" + std::to_string( i );
                record.kind = "raster";
                record.state = sicnu::outputs::OutputState::Committed;
                record.sizeBytes = 64;
                record.completedAtMs = 9000 + i;
                churn.push_back( record );
            }
            panel->setRecordsForTest( churn );
            if ( QWidget *modal = QApplication::activeModalWidget() )
            {
                if ( QMessageBox *box = qobject_cast<QMessageBox *>( modal ) )
                {
                    if ( QAbstractButton *yes = box->button( QMessageBox::Yes ) )
                        yes->click();
                    else
                        box->close();
                }
                else
                {
                    modal->close();
                }
            }
            return; // answered: the interleaving under test already happened
        }
        armRefreshInsideModal( panel, budget - 1 );
    } );
}

} // namespace

TEST_CASE( "ResultsPanelWidget discard survives a refresh landing inside the modal loop",
           "[outputs][results_panel][wave3][r2_01]" )
{
    ensureApp();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    sicnu::data::DataManager manager;
    auto &services = sicnu::agent::AgentServices::instance();
    services.setDataManager( &manager );

    // A real, GDAL-resolved raster registered as reappable temporary asset.
    const QString rasterPath = createTestRaster( dir.path(), QStringLiteral( "wave3-target.tif" ) );
    sicnu::data::SourceDescriptor source;
    source.providerKey = QStringLiteral( "gdal" );
    source.canonicalSource = rasterPath;
    sicnu::data::RegisterRequest request;
    request.source = source;
    request.persistence = sicnu::data::PersistencePolicy::SessionTemporary;
    request.additionalCapabilities = sicnu::data::AssetCapability::DeletableSource;
    const sicnu::data::RegisterResult registered = manager.registerSource( request );
    REQUIRE( !registered.assetId.isNull() );
    const std::string assetId = registered.assetId.toString().toStdString();

    sicnu::agent::ResultsPanelWidget panel;
    sicnu::outputs::OutputRecord record;
    record.executionId = "task-wave3";
    record.assetId = assetId;
    record.path = rasterPath.toStdString();
    record.displayName = "wave3-target";
    record.kind = "raster";
    record.state = sicnu::outputs::OutputState::Committed;
    record.sizeBytes = 2048;
    record.completedAtMs = 1000;
    QVector<sicnu::outputs::OutputRecord> records{ record };
    panel.setRecordsForTest( records );

    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );
    auto *discard = panel.findChild<QPushButton *>( QStringLiteral( "outputsDiscardBtn" ) );
    REQUIRE( discard != nullptr );
    const QModelIndex group = tree->model()->index( 0, 0 );
    tree->setCurrentIndex( tree->model()->index( 0, 0, group ) );
    REQUIRE( discard->isEnabled() );

    armRefreshInsideModal( &panel );
    discard->click();

    // The discard answer path settled; drain any trailing queued probes.
    REQUIRE( sicnu_test::waitUntil(
        [] { return QApplication::activeModalWidget() == nullptr; },
        5000, [] { return "modal chain fully dismissed"; } ) );

    // R2-01 oracle: the reap ran on the ORIGINAL asset id even though the
    // record set was swapped underneath the open dialog.
    REQUIRE_FALSE( manager.asset( registered.assetId ).has_value() );
    REQUIRE_FALSE( QFile::exists( rasterPath ) );

    services.setDataManager( nullptr );
}
