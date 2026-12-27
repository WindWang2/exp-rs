// test_results_panel_preview_dnd.cpp — Outputs management phase-2 (WP D):
// the Dock outputs panel preview pane (raster thumbnail via GDAL, read-only
// plain-text JSON view), the drag payload on output rows, and the
// drop-to-export flow (successful folder drop, governed-tree rejection,
// cooperative cancel with a per-entry progress list). Offscreen; Catch2 +
// Widgets (same recipe as test_results_panel).
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDir>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>
#include <QUrl>

#include <functional>
#include <vector>

#include <gdal.h>

#include "agent/widgets/output_preview_widget.h"
#include "agent/widgets/results_panel_model.h"
#include "agent/widgets/results_panel_widget.h"
#include "processing/framework/output_catalog.h"

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_results_panel_preview_dnd";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() )
        new QApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "results-panel-preview-dnd" ) );
}

sicnu::outputs::OutputRecord makeRecord( const std::string &executionId,
                                         const std::string &assetId,
                                         const QString &path,
                                         const std::string &kind,
                                         long long sizeBytes = 0 )
{
    sicnu::outputs::OutputRecord record;
    record.executionId = executionId;
    record.assetId = assetId;
    record.path = path.toStdString();
    record.displayName = QFileInfo( path ).fileName().toStdString();
    record.kind = kind;
    record.format = kind == "raster" ? "GTiff" : "JSON";
    record.state = sicnu::outputs::OutputState::Committed;
    record.sizeBytes = sizeBytes;
    record.completedAtMs = 1000;
    return record;
}

/// Synthesises a small GeoTIFF (same recipe as test_asset_output_tools).
QString syntheticRaster( const QString &path, int size = 16 )
{
    GDALAllRegister();
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), size, size, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( size ), 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALSetProjection(
        ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
            "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    std::vector<float> line( static_cast<size_t>( size ) );
    for ( int row = 0; row < size; ++row )
    {
        for ( int col = 0; col < size; ++col )
            line[static_cast<size_t>( col )] = static_cast<float>( row + col );
        GDALRasterIO( band, GF_Write, 0, row, size, 1, line.data(), size, 1, GDT_Float32, 0, 0 );
    }
    GDALClose( ds );
    return path;
}

QString writeText( const QString &path, const QByteArray &content )
{
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    file.write( content );
    file.close();
    return path;
}

/// Spins the event loop until `predicate` holds or the timeout elapses.
bool waitFor( const std::function<bool()> &predicate, int timeoutMs = 5000 )
{
    QElapsedTimer timer;
    timer.start();
    while ( !predicate() )
    {
        if ( timer.elapsed() > timeoutMs )
            return false;
        QEventLoop loop;
        QEventLoop *loopPtr = &loop;
        QTimer::singleShot( 20, &loop, &QEventLoop::quit );
        loop.exec();
        Q_UNUSED( loopPtr )
    }
    return true;
}

QModelIndex firstChildRow( const QTreeView *tree )
{
    const QAbstractItemModel *model = tree->model();
    if ( model->rowCount() == 0 )
        return {};
    const QModelIndex group = model->index( 0, 0 );
    if ( model->rowCount( group ) == 0 )
        return {};
    return model->index( 0, 0, group );
}

void dropFolder( QWidget *zone, const QString &folder )
{
    auto *mime = new QMimeData();
    mime->setUrls( { QUrl::fromLocalFile( folder ) } );
    QDragEnterEvent dragEvent( QPoint( 5, 5 ), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier );
    QCoreApplication::sendEvent( zone, &dragEvent );
    QDropEvent dropEvent( QPointF( 5, 5 ), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier );
    QCoreApplication::sendEvent( zone, &dropEvent );
    delete mime;
}

} // namespace

TEST_CASE( "preview renders a raster thumbnail and a read-only text view",
           "[agent][results_panel_preview_dnd]" )
{
    ensureApp();
    QTemporaryDir root;
    REQUIRE( root.isValid() );
    const QString assetRoot = root.filePath( QStringLiteral( "assets" ) );
    REQUIRE( QDir().mkpath( assetRoot ) );
    const QString raster = syntheticRaster( assetRoot + QStringLiteral( "/ndvi.tif" ) );
    const QString report = writeText( assetRoot + QStringLiteral( "/report.json" ),
                                      QByteArray( "{\"mean\": 0.42, \"note\": \"preview\"}" ) );

    sicnu::agent::ResultsPanelWidget panel;
    panel.setRecordsForTest( { makeRecord( "task-1", "asset-rast", raster, "raster" ),
                               makeRecord( "task-2", "asset-json", report, "report" ) } );

    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );
    sicnu::agent::OutputPreviewWidget *preview = panel.previewWidgetForTest();
    REQUIRE( preview != nullptr );

    SECTION( "raster selection renders a bounded thumbnail" )
    {
        const QModelIndex rasterRow = firstChildRow( tree );
        REQUIRE( rasterRow.isValid() );
        tree->setCurrentIndex( rasterRow );
        REQUIRE( waitFor( [preview]() { return !preview->thumbnailForTest().isNull(); } ) );
        const QPixmap thumbnail = preview->thumbnailForTest();
        REQUIRE( thumbnail.width() <= sicnu::agent::OutputPreviewWidget::kThumbnailMaxEdge );
        REQUIRE( thumbnail.height() <= sicnu::agent::OutputPreviewWidget::kThumbnailMaxEdge );
        REQUIRE( thumbnail.width() > 0 );
    }
    SECTION( "text selection renders the JSON content read-only" )
    {
        const QModelIndex group = tree->model()->index( 1, 0 );
        REQUIRE( tree->model()->rowCount( group ) > 0 );
        tree->setCurrentIndex( tree->model()->index( 0, 0, group ) );
        REQUIRE( preview->textContentForTest().contains( QStringLiteral( "\"mean\": 0.42" ) ) );
        auto *textEdit = panel.findChild<QPlainTextEdit *>( QStringLiteral( "outputsPreviewText" ) );
        REQUIRE( textEdit != nullptr );
        REQUIRE( textEdit->isReadOnly() );
    }
}

TEST_CASE( "output rows carry the drag payload", "[agent][results_panel_preview_dnd]" )
{
    ensureApp();
    QTemporaryDir root;
    REQUIRE( root.isValid() );
    const QString raster = syntheticRaster( root.filePath( QStringLiteral( "a.tif" ) ) );

    sicnu::agent::ResultsPanelWidget panel;
    panel.setRecordsForTest( { makeRecord( "task-7", "asset-9", raster, "raster" ) } );
    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );
    const QModelIndex row = firstChildRow( tree );
    REQUIRE( row.isValid() );
    REQUIRE( tree->model()->flags( row ) & Qt::ItemIsDragEnabled );

    QScopedPointer<QMimeData> mime( tree->model()->mimeData( { row } ) );
    REQUIRE( !mime.isNull() );
    REQUIRE( mime->hasFormat( QString::fromLatin1( sicnu::agent::kOutputRecordsMimeType ) ) );
    REQUIRE( mime->hasUrls() );
    REQUIRE( mime->urls().first().toLocalFile() == raster );
    const QJsonDocument payload =
        QJsonDocument::fromJson( mime->data( QString::fromLatin1( sicnu::agent::kOutputRecordsMimeType ) ) );
    REQUIRE( payload.isArray() );
    const QJsonObject entry = payload.array().first().toObject();
    REQUIRE( entry["executionId"].toString() == QStringLiteral( "task-7" ) );
    REQUIRE( entry["assetId"].toString() == QStringLiteral( "asset-9" ) );
    REQUIRE( entry["path"].toString() == raster );
}

TEST_CASE( "dropping a folder exports the selection with progress",
           "[agent][results_panel_preview_dnd]" )
{
    ensureApp();
    QTemporaryDir root;
    REQUIRE( root.isValid() );
    const QString assetRoot = root.filePath( QStringLiteral( "assets" ) );
    REQUIRE( QDir().mkpath( assetRoot ) );
    const QString raster = syntheticRaster( assetRoot + QStringLiteral( "/out.tif" ) );
    // The DROPPED folder exists (it comes from the file manager); the export
    // lands in a fresh timestamped child (atomic publish needs a new path).
    const QString dest = root.filePath( QStringLiteral( "exported" ) );
    REQUIRE( QDir().mkpath( dest ) );

    sicnu::agent::ResultsPanelWidget panel;
    panel.setRecordsForTest( { makeRecord( "task-1", "asset-1", raster, "raster" ) } );
    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );
    const QModelIndex row = firstChildRow( tree );
    REQUIRE( row.isValid() );
    tree->setCurrentIndex( row );

    dropFolder( panel.exportDropZoneForTest(), dest );
    REQUIRE( panel.exportRunningForTest() );
    auto *progress = qobject_cast<QListWidget *>( panel.exportProgressListForTest() );
    REQUIRE( progress != nullptr );
    REQUIRE( progress->count() == 1 );

    REQUIRE( waitFor( [&panel]() { return !panel.exportRunningForTest(); } ) );
    // The dropped folder receives a fresh child directory (atomic publish).
    const QStringList children =
        QDir( dest ).entryList( { QStringLiteral( "outputs-export-*" ) }, QDir::Dirs );
    REQUIRE( children.size() == 1 );
    const QString published = dest + QLatin1Char( '/' ) + children.first();
    REQUIRE( QFile::exists( published + QStringLiteral( "/out.tif" ) ) );
    REQUIRE( progress->item( 0 )->text().contains( QStringLiteral( "exported" ) ) );
}

TEST_CASE( "a drop inside the governed asset tree is refused",
           "[agent][results_panel_preview_dnd]" )
{
    ensureApp();
    QTemporaryDir root;
    REQUIRE( root.isValid() );
    const QString assetRoot = root.filePath( QStringLiteral( "assets" ) );
    const QString insideTarget = assetRoot + QStringLiteral( "/nested-export" );
    REQUIRE( QDir().mkpath( insideTarget ) );
    const QString raster = syntheticRaster( assetRoot + QStringLiteral( "/guarded.tif" ) );

    sicnu::agent::ResultsPanelWidget panel;
    panel.setRecordsForTest( { makeRecord( "task-1", "asset-1", raster, "raster" ) } );
    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );
    const QModelIndex row = firstChildRow( tree );
    REQUIRE( row.isValid() );
    tree->setCurrentIndex( row );

    dropFolder( panel.exportDropZoneForTest(), insideTarget );
    REQUIRE( waitFor( [&panel]() { return !panel.exportRunningForTest(); } ) );
    // The export core refused the overlap: nothing was written and the
    // refusal is surfaced (never a silent success).
    REQUIRE_FALSE( QFile::exists( insideTarget + QStringLiteral( "/guarded.tif" ) ) );
    // TE-16-F13: real publish layout is insideTarget/outputs-export-*/... — assert
    // that NO publication bundle directory appeared at all (zero artifacts).
    CHECK( QDir( insideTarget ).entryList( { QStringLiteral( "outputs-export-*" ) },
                                          QDir::Dirs | QDir::NoDotAndDotDot ).isEmpty() );
    auto *status = panel.findChild<QLabel *>( QStringLiteral( "outputsExportStatus" ) );
    REQUIRE( status != nullptr );
    REQUIRE( status->text().contains( QStringLiteral( "overlaps" ) ) );
}

TEST_CASE( "an in-flight export can be cancelled cooperatively",
           "[agent][results_panel_preview_dnd]" )
{
    ensureApp();
    QTemporaryDir root;
    REQUIRE( root.isValid() );
    const QString assetRoot = root.filePath( QStringLiteral( "assets" ) );
    REQUIRE( QDir().mkpath( assetRoot ) );
    // Four payloads large enough that the worker crosses file boundaries
    // while the cancel click lands.
    QVector<sicnu::outputs::OutputRecord> records;
    const QByteArray blob( 16 * 1024 * 1024, 'x' );
    for ( int i = 0; i < 4; ++i )
    {
        const QString path = writeText( assetRoot + QStringLiteral( "/blob-%1.bin" ).arg( i ), blob );
        records.push_back( makeRecord( "task-1", QStringLiteral( "asset-%1" ).arg( i ).toStdString(),
                                       path, "binary", blob.size() ) );
    }
    const QString dest = root.filePath( QStringLiteral( "exported" ) );
    REQUIRE( QDir().mkpath( dest ) );

    sicnu::agent::ResultsPanelWidget panel;
    panel.setRecordsForTest( records );
    auto *tree = panel.findChild<QTreeView *>( QStringLiteral( "outputsTree" ) );
    REQUIRE( tree != nullptr );
    const QModelIndex row = firstChildRow( tree );
    tree->setCurrentIndex( row );

    dropFolder( panel.exportDropZoneForTest(), dest );
    REQUIRE( panel.exportRunningForTest() );
    // Cancel immediately: the flag is checked between files.
    auto *cancelBtn = panel.findChild<QPushButton *>( QStringLiteral( "outputsCancelExportBtn" ) );
    REQUIRE( cancelBtn != nullptr );
    cancelBtn->click();
    REQUIRE( waitFor( [&panel]() { return !panel.exportRunningForTest(); } ) );

    auto *progress = qobject_cast<QListWidget *>( panel.exportProgressListForTest() );
    REQUIRE( progress != nullptr );
    bool sawCancelled = false;
    for ( int i = 0; i < progress->count(); ++i )
        if ( progress->item( i )->text().contains( QStringLiteral( "cancelled" ) ) )
            sawCancelled = true;
    REQUIRE( sawCancelled );
}

TEST_CASE( "preview image label imposes no hard pixel minimum (#2945)",
           "[agent][results_panel_preview_dnd][regression]" )
{
    // #2945: setMinimumSize(160,120) wedged the outputs-dock splitter pane
    // open in narrow docks / small screens; the label now takes whatever the
    // layout gives (QSizePolicy::Ignored) and the centered pixmap clips.
    ensureApp();
    sicnu::agent::ResultsPanelWidget panel;
    sicnu::agent::OutputPreviewWidget *preview = panel.previewWidgetForTest();
    REQUIRE( preview != nullptr );
    auto *imageLabel = preview->findChild<QLabel *>( QStringLiteral( "outputsPreviewImage" ) );
    REQUIRE( imageLabel != nullptr );
    CHECK( imageLabel->minimumSize() == QSize( 0, 0 ) );
    CHECK( imageLabel->sizePolicy().horizontalPolicy() == QSizePolicy::Ignored );
    CHECK( imageLabel->sizePolicy().verticalPolicy() == QSizePolicy::Ignored );
}
