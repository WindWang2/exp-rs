#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QSignalSpy>
#include <QSignalBlocker>
#include <QTest>
#include <QTextBrowser>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <vector>

#include <gdal.h>
#include <cpl_conv.h>

#include <qgsapplication.h>
#include <qgslayertree.h>
#include <qgsmapcanvas.h>
#include <qgsmaplayer.h>
#include <qgsmaplayerstore.h>
#include <qgsrasterlayer.h>

#include "app/display/qgis_display_manager.h"
#include "app/panels/data_manager_panel.h"
#include "data/data_manager.h"
#include "support/qt_lifecycle.h"
#include <QThread>

using sicnu::data::AssetId;
using sicnu::data::AssetState;
using sicnu::data::CollectionCreateRequest;
using sicnu::data::CollectionId;
using sicnu::data::DataManager;
using sicnu::data::PersistencePolicy;
using sicnu::data::ProductMetadata;
using sicnu::data::RegisterRequest;
using sicnu::data::SourceDescriptor;
using sicnu::display::DisplayViewId;
using sicnu::display::DisplayViewSpec;
using sicnu::display::QgisDisplayManager;

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace
{

void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;

  static int argc = 1;
  static char applicationName[] = "test_data_manager_panel";
  static char *argv[] = { applicationName, nullptr };
  static auto *application =
    sicnu::test::qtlifecycle::heapQgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

// Synthesise a small GeoTIFF per distinct `relative` path and cache them (plus
// the holding temp dir) for the process lifetime, so tests do not depend on a
// committed sample raster under data/samples/. Distinct relative paths yield
// distinct files so the Data Manager does not dedup them by SourceKey.
QString syntheticSample( const QString &relative )
{
  static QTemporaryDir dir;
  static QMap<QString, QString> cache;
  auto it = cache.constFind( relative );
  if ( it != cache.constEnd() )
    return it.value();

  GDALAllRegister();
  const QString path = dir.path() + QLatin1Char( '/' ) +
                       QString::number( cache.size() ) + QStringLiteral( ".tif" );
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  constexpr int W = 16, H = 16;
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), W, H, 1, GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );
  double gt[6] = { 0.0, 1.0, 0.0, static_cast<double>( H ), 0.0, -1.0 };
  GDALSetGeoTransform( ds, gt );
  GDALSetProjection(
    ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
        "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]" );
  GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
  std::vector<float> line( W, 1.0f );
  for ( int row = 0; row < H; ++row )
    GDALRasterIO( band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0 );
  GDALClose( ds );
  cache.insert( relative, path );
  return path;
}

QString fixturePath( const QString &relative )
{
  // Sample rasters under data/samples/ and the legacy phr_xs.tif are no longer
  // committed; redirect those to a synthesised sample (one per distinct path).
  // Other paths (e.g. does-not-exist.tif) resolve to the real data tree so
  // they stay missing.
  if ( relative.startsWith( QLatin1String( "samples/" ) ) ||
       relative == QLatin1String( "phr_xs.tif" ) )
  {
    return syntheticSample( relative );
  }
  const QString here = qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" );
  return QFileInfo( here + QStringLiteral( "/../data/" ) + relative ).absoluteFilePath();
}

SourceDescriptor gdalSource( const QString &path )
{
  SourceDescriptor source;
  source.providerKey = QStringLiteral( "gdal" );
  source.canonicalSource = path;
  return source;
}

AssetId registerRaster( DataManager &manager, const QString &path,
                        PersistencePolicy persistence = PersistencePolicy::ProjectPersistent )
{
  RegisterRequest request;
  request.source = gdalSource( path );
  request.persistence = persistence;
  const auto registered = manager.registerSource( request );
  REQUIRE_FALSE( registered.assetId.isNull() );
  return registered.assetId;
}

DisplayViewId createView( QgisDisplayManager &manager, QgsMapCanvas &canvas,
                          QgsLayerTree &tree, QgsMapLayerStore &store )
{
  DisplayViewSpec spec;
  spec.canvas = &canvas;
  spec.layerTree = &tree;
  spec.layerStore = &store;
  const auto created = manager.createView( spec );
  REQUIRE( created );
  return created.value();
}

} // namespace

TEST_CASE( "The panel shows one row per Data Asset, not per Display Layer",
           "[data_manager_panel]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager( &dataManager );
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const AssetId first =
    registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );
  const AssetId second =
    registerRaster( dataManager, fixturePath( QStringLiteral( "phr_xs.tif" ) ) );

  // Two Display Layers present the first asset; a separate asset is also shown.
  const auto firstLayer = displayManager.addLayer( viewId, first );
  REQUIRE( firstLayer );
  sicnu::display::AddLayerOptions duplicateOptions;
  duplicateOptions.allowDuplicate = true;
  const auto duplicateLayer = displayManager.addLayer( viewId, first, duplicateOptions );
  REQUIRE( duplicateLayer );
  CHECK( duplicateLayer.value() != firstLayer.value() );
  REQUIRE( displayManager.addLayer( viewId, second ) );

  const auto viewSnapshot = displayManager.view( viewId );
  REQUIRE( viewSnapshot.has_value() );
  int firstAssetLayers = 0;
  for ( const auto &layerId : viewSnapshot->layerIds() )
  {
    const auto layerSnapshot = displayManager.layer( layerId );
    REQUIRE( layerSnapshot.has_value() );
    if ( layerSnapshot->assetId() == first )
      ++firstAssetLayers;
  }
  CHECK( viewSnapshot->layerIds().size() == 3 );
  CHECK( firstAssetLayers == 2 );

  sicnu::DataManagerPanel panel( &dataManager );

  // The panel projects assets, not display layers: two assets, two rows.
  CHECK( panel.rowCount() == 2 );
}

TEST_CASE( "Rows show status and persistence indicators", "[data_manager_panel]" )
{
  ensureQgisApplication();
  DataManager dataManager;

  const AssetId ready = registerRaster(
    dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ),
    PersistencePolicy::ProjectPersistent );
  const AssetId missing = registerRaster(
    dataManager, fixturePath( QStringLiteral( "does-not-exist.tif" ) ),
    PersistencePolicy::SessionTemporary );

  sicnu::DataManagerPanel panel( &dataManager );

  CHECK( panel.rowText( ready, 2 ) == QStringLiteral( "Ready" ) );
  CHECK( panel.rowText( ready, 3 ) == QStringLiteral( "Project Persistent" ) );
  CHECK( panel.rowText( missing, 2 ) == QStringLiteral( "Source Missing" ) );
  CHECK( panel.rowText( missing, 3 ) == QStringLiteral( "Session Temporary" ) );

  auto *tree = panel.findChild<QTreeWidget *>( QStringLiteral( "dataManagerTree" ) );
  REQUIRE( tree != nullptr );
  bool sawReadyText = false;
  bool sawMissingText = false;
  for ( int i = 0; i < tree->topLevelItemCount(); ++i )
  {
    const auto *item = tree->topLevelItem( i );
    const QString id = item->data( 0, Qt::UserRole ).toString();
    sawReadyText |= id == ready.toString() && item->text( 0 ).contains( QStringLiteral( "Ready" ) );
    sawMissingText |= id == missing.toString() && item->text( 0 ).contains( QStringLiteral( "Source Missing" ) );
  }
  CHECK( sawReadyText );
  CHECK( sawMissingText );
}

TEST_CASE( "Metadata HTML follows the active theme palette", "[data_manager_panel][theme]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );

  const QPalette previous = QApplication::palette();
  // A REQUIRE failure below must not leave the dark palette installed for
  // every later test case in this process (#1811).
  struct PaletteScope {
    QPalette p;
    ~PaletteScope() { QApplication::setPalette( p ); }
  } scope{ previous };
  QPalette dark = previous;
  dark.setColor( QPalette::Window, QColor( 0x1A, 0x1D, 0x23 ) );

  // Theme colors are embedded in the detail HTML. h3/.muted CSS round-trips
  // through QTextDocument::toHtml(), while the body color rule does not, so
  // the assertions target the accent (h3) and the light/dark pair as a whole.
  // The later palette switch is checked without reselecting the asset.
  auto detailHtmlAfterReselect = []( sicnu::DataManagerPanel &panel ) {
    auto *tree = panel.findChild<QTreeWidget *>( QStringLiteral( "dataManagerTree" ) );
    REQUIRE( tree != nullptr );
    REQUIRE( tree->topLevelItemCount() == 1 );
    tree->topLevelItem( 0 )->setSelected( false );
    tree->topLevelItem( 0 )->setSelected( true );
    auto *details = panel.findChild<QTextBrowser *>( QStringLiteral( "dataManagerDetailView" ) );
    REQUIRE( details != nullptr );
    return details->toHtml();
  };

  QApplication::setPalette( dark );
  sicnu::DataManagerPanel panel( &dataManager );
  panel.show();
  QCoreApplication::processEvents();
  QString html = detailHtmlAfterReselect( panel );
  INFO( html.toStdString() );
  CHECK( html.contains( QStringLiteral( "#2bb673" ), Qt::CaseInsensitive ) );  // Dark::accent
  CHECK_FALSE( html.contains( QStringLiteral( "#0b6e4f" ), Qt::CaseInsensitive ) );

  QApplication::setPalette( previous );
  QCoreApplication::processEvents();
  auto *details = panel.findChild<QTextBrowser *>( QStringLiteral( "dataManagerDetailView" ) );
  REQUIRE( details != nullptr );
  html = details->toHtml();
  CHECK( html.contains( QStringLiteral( "#0b6e4f" ), Qt::CaseInsensitive ) );  // Light::accent
  CHECK_FALSE( html.contains( QStringLiteral( "#2bb673" ), Qt::CaseInsensitive ) );
}

TEST_CASE( "Palette refresh preserves selection intent and defers hidden details",
           "[data_manager_panel][theme]" )
{
  ensureQgisApplication();
  const QPalette previous = QApplication::palette();
  struct PaletteScope {
    QPalette palette;
    ~PaletteScope() { QApplication::setPalette( palette ); }
  } scope{ previous };
  QPalette light = previous;
  light.setColor( QPalette::Window, Qt::white );
  QPalette dark = previous;
  dark.setColor( QPalette::Window, QColor( 0x1A, 0x1D, 0x23 ) );
  QApplication::setPalette( light );

  DataManager dataManager;
  const AssetId id = registerRaster(
    dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );
  sicnu::DataManagerPanel panel( &dataManager );
  panel.show();
  QCoreApplication::processEvents();
  panel.selectAsset( id );
  auto *tree = panel.findChild<QTreeWidget *>( QStringLiteral( "dataManagerTree" ) );
  auto *details = panel.findChild<QTextBrowser *>( QStringLiteral( "dataManagerDetailView" ) );
  REQUIRE( tree );
  REQUIRE( details );
  QSignalSpy selectionSpy( &panel, &sicnu::DataManagerPanel::assetSelectionChanged );
  QSignalSpy detailSpy( details, &QTextBrowser::textChanged );

  QApplication::setPalette( dark );
  QCoreApplication::processEvents();
  CHECK( detailSpy.count() == 1 );
  CHECK( selectionSpy.isEmpty() );
  CHECK( panel.selectedAssetId() == id );

  panel.hide();
  detailSpy.clear();
  const QString hiddenHtml = details->toHtml();
  QApplication::setPalette( light );
  QCoreApplication::processEvents();
  CHECK( detailSpy.isEmpty() );
  CHECK( details->toHtml() == hiddenHtml );
  panel.show();
  QCoreApplication::processEvents();
  CHECK( detailSpy.count() == 1 );
  CHECK( details->toHtml().contains( QStringLiteral( "#0b6e4f" ), Qt::CaseInsensitive ) );
  CHECK( selectionSpy.isEmpty() );

  // A transient empty tree selection must not erase the remembered asset.
  // refresh() uses this same blocked-selection shape while rebuilding rows.
  {
    const QSignalBlocker blocker( tree );
    tree->clearSelection();
  }
  QApplication::setPalette( dark );
  QCoreApplication::processEvents();
  CHECK( selectionSpy.isEmpty() );
  panel.refresh();
  CHECK( panel.selectedAssetId() == id );

  // A real user deselection still clears the remembered identity.
  tree->clearSelection();
  selectionSpy.clear();
  QApplication::setPalette( light );
  QCoreApplication::processEvents();
  CHECK( selectionSpy.isEmpty() );
  panel.refresh();
  CHECK( panel.selectedAssetIds().isEmpty() );
}

TEST_CASE( "Double-clicking a row emits a display request for the Asset ID",
           "[data_manager_panel]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  const AssetId id =
    registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );

  sicnu::DataManagerPanel panel( &dataManager );
  QSignalSpy displaySpy( &panel, &sicnu::DataManagerPanel::displayRequested );
  QSignalSpy unloadSpy( &panel, &sicnu::DataManagerPanel::unloadRequested );

  // The double-click / activation intent carries the asset to the Display Manager.
  panel.activateAsset( id );

  REQUIRE( displaySpy.count() == 1 );
  CHECK( displaySpy.first().first().value<AssetId>() == id );
  // Activation must not be confused with the remove intent.
  CHECK( unloadSpy.count() == 0 );
}

TEST_CASE( "The remove action emits an unload request, not a layer removal",
           "[data_manager_panel]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager( &dataManager );
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const AssetId id =
    registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );
  const auto displayed = displayManager.addLayer( viewId, id );
  REQUIRE( displayed );

  sicnu::DataManagerPanel panel( &dataManager );
  QSignalSpy unloadSpy( &panel, &sicnu::DataManagerPanel::unloadRequested );

  panel.requestRemove( id );

  REQUIRE( unloadSpy.count() == 1 );
  CHECK( unloadSpy.first().first().value<AssetId>() == id );

  // The panel must not remove the display layer or touch the data itself.
  CHECK( displayManager.layer( displayed.value() ).has_value() );
  CHECK( dataManager.asset( id ).has_value() );
}

TEST_CASE( "Selecting a row does not change renderer state", "[data_manager_panel]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager( &dataManager );
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const AssetId id =
    registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );
  const auto displayed = displayManager.addLayer( viewId, id );
  REQUIRE( displayed );

  QgsMapLayer *layer = displayManager.mapLayer( displayed.value() );
  REQUIRE( layer != nullptr );
  layer->setOpacity( 0.33 );

  sicnu::DataManagerPanel panel( &dataManager );
  panel.selectAsset( id );

  // Selection is a pure projection read: the display layer's renderer/opacity is
  // untouched.
  CHECK( layer->opacity() == 0.33 );
  CHECK( displayManager.mapLayer( displayed.value() ) == layer );
}

TEST_CASE( "The reference count reflects Display Layer view leases",
           "[data_manager_panel]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QgsMapCanvas canvas;
  QgsLayerTree layerTree;
  QgsMapLayerStore layerStore;
  QgisDisplayManager displayManager( &dataManager );
  const DisplayViewId viewId = createView( displayManager, canvas, layerTree, layerStore );

  const AssetId id =
    registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );

  sicnu::DataManagerPanel panel( &dataManager );
  CHECK( panel.rowText( id, 4 ) == QStringLiteral( "0" ) );

  REQUIRE( displayManager.addLayer( viewId, id ) );
  panel.refresh();
  CHECK( panel.rowText( id, 4 ) == QStringLiteral( "1" ) );

  sicnu::display::AddLayerOptions dupOptions;
  dupOptions.allowDuplicate = true;
  REQUIRE( displayManager.addLayer( viewId, id, dupOptions ) );
  panel.refresh();
  CHECK( panel.rowText( id, 4 ) == QStringLiteral( "2" ) );
}

TEST_CASE( "The persistence column distinguishes all three policies",
           "[data_manager_panel]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QTemporaryDir dir;

  // Three distinct source paths so the assets are not deduped to one.
  const auto stagedPath = [&dir]( const QString &name ) {
    const QString path = dir.filePath( name );
    REQUIRE( QFile::copy(
      fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ), path ) );
    return path;
  };

  const AssetId persistent =
    registerRaster( dataManager, stagedPath( QStringLiteral( "a.tif" ) ),
                    PersistencePolicy::ProjectPersistent );
  const AssetId session =
    registerRaster( dataManager, stagedPath( QStringLiteral( "b.tif" ) ),
                    PersistencePolicy::SessionTemporary );
  const AssetId task =
    registerRaster( dataManager, stagedPath( QStringLiteral( "c.tif" ) ),
                    PersistencePolicy::TaskTemporary );

  sicnu::DataManagerPanel panel( &dataManager );

  CHECK( panel.rowText( persistent, 3 ) == QStringLiteral( "Project Persistent" ) );
  CHECK( panel.rowText( session, 3 ) == QStringLiteral( "Session Temporary" ) );
  CHECK( panel.rowText( task, 3 ) == QStringLiteral( "Task Temporary" ) );
}

TEST_CASE( "A promote request is emitted for a temporary asset's id",
           "[data_manager_panel][promote]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  const AssetId id = registerRaster(
    dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ),
    PersistencePolicy::SessionTemporary );

  sicnu::DataManagerPanel panel( &dataManager );
  QSignalSpy promoteSpy( &panel, &sicnu::DataManagerPanel::promoteRequested );

  // The promote intent carries the temporary asset's id to the shell, which
  // calls DataManager::promote. The panel itself holds no promote business logic.
  panel.requestPromote( id );

  REQUIRE( promoteSpy.count() == 1 );
  CHECK( promoteSpy.first().first().value<AssetId>() == id );
}

TEST_CASE( "requestPromote on an unknown asset emits nothing",
           "[data_manager_panel][promote]" )
{
  ensureQgisApplication();
  DataManager dataManager;

  sicnu::DataManagerPanel panel( &dataManager );
  QSignalSpy promoteSpy( &panel, &sicnu::DataManagerPanel::promoteRequested );

  panel.requestPromote( AssetId::generate() );

  CHECK( promoteSpy.count() == 0 );
}

TEST_CASE( "requestPromote on a persistent asset emits nothing",
           "[data_manager_panel][promote]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  const AssetId id = registerRaster(
    dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ),
    PersistencePolicy::ProjectPersistent );

  sicnu::DataManagerPanel panel( &dataManager );
  QSignalSpy promoteSpy( &panel, &sicnu::DataManagerPanel::promoteRequested );

  panel.requestPromote( id );

  CHECK( promoteSpy.count() == 0 );
}

TEST_CASE( "A promoted asset is reflected immediately in the panel",
           "[data_manager_panel][promote]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  const AssetId id = registerRaster(
    dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ),
    PersistencePolicy::SessionTemporary );

  sicnu::DataManagerPanel panel( &dataManager );
  REQUIRE( panel.rowText( id, 3 ) == QStringLiteral( "Session Temporary" ) );

  // The shell consumes promoteRequested and calls DataManager::promote. The
  // panel refreshes automatically via the assetChanged ->
  // scheduleCoalescedRefresh connection wired in its constructor (#704: one
  // trailing rebuild per signal burst, 250 ms) - no project reload, no
  // manual refresh needed. Pump the event loop until the coalesced rebuild
  // lands (bounded; failure surfaces as the CHECK below).
  REQUIRE( dataManager.promote( id ) );
  const bool promoted = QTest::qWaitFor( [&]() {
    return panel.rowText( id, 3 ) == QStringLiteral( "Project Persistent" );
  }, 2000 );
  CHECK( promoted );
  CHECK( panel.rowText( id, 3 ) == QStringLiteral( "Project Persistent" ) );
}

// --- Collections (#53) ---

TEST_CASE( "The panel shows a collection as a parent row with its children nested",
           "[data_manager_panel][collection]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QTemporaryDir dir;

  const auto stagedPath = [&dir]( const QString &name ) {
    const QString path = dir.filePath( name );
    REQUIRE( QFile::copy(
      fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ), path ) );
    return path;
  };

  const AssetId childA = registerRaster( dataManager, stagedPath( QStringLiteral( "a.tif" ) ) );
  const AssetId childB = registerRaster( dataManager, stagedPath( QStringLiteral( "b.tif" ) ) );

  ProductMetadata metadata;
  metadata.platform = QStringLiteral( "Sentinel-2A" );
  CollectionCreateRequest collectionRequest{ QStringLiteral( "S2A scene" ), metadata };
  const CollectionId collectionId =
    dataManager.createCollection( collectionRequest ).collectionId;
  REQUIRE( dataManager.addChildToCollection( collectionId, childA ) );
  REQUIRE( dataManager.addChildToCollection( collectionId, childB ) );

  sicnu::DataManagerPanel panel( &dataManager );

  // The collection is one parent row (the two children are nested under it, so
  // topLevelItemCount is 1 for this collection).
  CHECK( panel.rowCount() == 1 );
  // Both children are present, carrying their own AssetIds.
  CHECK( panel.rowText( childA, 0 ) == QStringLiteral( "a" ) );
  CHECK( panel.rowText( childB, 0 ) == QStringLiteral( "b" ) );
}

TEST_CASE( "Double-clicking a collection's child emits a display request for the child",
           "[data_manager_panel][collection]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QTemporaryDir dir;

  const QString path = dir.filePath( QStringLiteral( "child.tif" ) );
  REQUIRE( QFile::copy(
    fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ), path ) );
  const AssetId child = registerRaster( dataManager, path );

  const CollectionId collectionId = dataManager
    .createCollection( { QStringLiteral( "scene" ), ProductMetadata() } ).collectionId;
  REQUIRE( dataManager.addChildToCollection( collectionId, child ) );

  sicnu::DataManagerPanel panel( &dataManager );
  QSignalSpy displaySpy( &panel, &sicnu::DataManagerPanel::displayRequested );

  // A collection's child is a full Data Asset: activating it still emits a
  // display request for the child's AssetId (collection membership does not
  // limit what the user can do with the band).
  panel.activateAsset( child );

  REQUIRE( displaySpy.count() == 1 );
  CHECK( displaySpy.first().first().value<AssetId>() == child );
}

TEST_CASE( "Standalone assets stay top-level alongside collection parent rows",
           "[data_manager_panel][collection]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  QTemporaryDir dir;

  const auto stagedPath = [&dir]( const QString &name ) {
    const QString path = dir.filePath( name );
    REQUIRE( QFile::copy(
      fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ), path ) );
    return path;
  };

  const AssetId standalone = registerRaster( dataManager, stagedPath( QStringLiteral( "s.tif" ) ) );
  const AssetId child = registerRaster( dataManager, stagedPath( QStringLiteral( "c.tif" ) ) );

  const CollectionId collectionId = dataManager
    .createCollection( { QStringLiteral( "scene" ), ProductMetadata() } ).collectionId;
  REQUIRE( dataManager.addChildToCollection( collectionId, child ) );

  sicnu::DataManagerPanel panel( &dataManager );

  // One collection parent row + one standalone asset row = 2 top-level items.
  CHECK( panel.rowCount() == 2 );
  // Both the standalone asset and the collection's child are findable.
  CHECK( panel.rowText( standalone, 0 ) == QStringLiteral( "s" ) );
  CHECK( panel.rowText( child, 0 ) == QStringLiteral( "c" ) );
}

TEST_CASE( "Selecting an asset fills the metadata detail panel",
           "[data_manager_panel][detail]" )
{
  ensureQgisApplication();
  DataManager dataManager;
  const AssetId id =
    registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );

  sicnu::DataManagerPanel panel( &dataManager );
  panel.selectAsset( id );

  const QString html = panel.detailHtml();
  REQUIRE_FALSE( html.isEmpty() );
  CHECK( html.contains( QStringLiteral( "Asset ID" ) ) );
  CHECK( html.contains( id.toString() ) );
  CHECK( html.contains( QStringLiteral( "Data Source" ) ) );
  CHECK( ( html.contains( QStringLiteral( "Raster Structure" ) )
           || html.contains( QStringLiteral( "Structure" ) ) ) );
}

TEST_CASE( "The detail view shows provenance and lineage", "[data_manager_panel][provenance]" )
{
  ensureQgisApplication();
  DataManager dataManager;

  const AssetId input =
    registerRaster( dataManager, fixturePath( QStringLiteral( "samples/dem_sample.tif" ) ) );
  const AssetId output =
    registerRaster( dataManager, fixturePath( QStringLiteral( "phr_xs.tif" ) ) );

  // The output asset was produced from the input by an algorithm.
  sicnu::data::DerivationRecord record = sicnu::data::makeTaskDerivation(
    QStringLiteral( "rs:spectral_index" ),
    QJsonObject{ { QStringLiteral( "index" ), QStringLiteral( "NDVI" ) } },
    QStringLiteral( "task-9" ) );
  sicnu::data::DerivationInput derivedFrom;
  derivedFrom.assetId = input;
  derivedFrom.revision = sicnu::data::AssetRevision::initial();
  record.inputs = { derivedFrom };
  REQUIRE( dataManager.attachDerivationRecord( output, record ) );

  sicnu::DataManagerPanel panel( &dataManager );
  auto *tree = panel.findChild<QTreeWidget *>( QStringLiteral( "dataManagerTree" ) );
  REQUIRE( tree != nullptr );
  auto *view = panel.findChild<QTextBrowser *>( QStringLiteral( "dataManagerDetailView" ) );
  REQUIRE( view != nullptr );

  // Rows store their AssetId in the name cell's data (kAssetIdRole).
  QTreeWidgetItem *inputRow = nullptr;
  QTreeWidgetItem *outputRow = nullptr;
  for ( int i = 0; i < tree->topLevelItemCount(); ++i )
  {
    QTreeWidgetItem *item = tree->topLevelItem( i );
    const auto id = sicnu::data::AssetId::fromString( item->data( 0, Qt::UserRole ).toString() );
    if ( id && *id == input )
      inputRow = item;
    if ( id && *id == output )
      outputRow = item;
  }
  REQUIRE( inputRow != nullptr );
  REQUIRE( outputRow != nullptr );

  // Output asset: shows the derivation record and its inputs.
  tree->setCurrentItem( outputRow );
  QString html = view->toHtml();
  CHECK( html.contains( QStringLiteral( "Provenance and Lineage" ) ) );
  CHECK( html.contains( QStringLiteral( "rs:spectral_index" ) ) );
  CHECK( html.contains( QStringLiteral( "task-9" ) ) );
  CHECK( html.contains( QStringLiteral( "Derived from" ) ) );

  // Input asset: shows that it has no derivation record but produced outputs.
  tree->setCurrentItem( inputRow );
  html = view->toHtml();
  CHECK( html.contains( QStringLiteral( "No derivation record" ) ) );
  CHECK( html.contains( QStringLiteral( "Derived Artifacts" ) ) );
}
