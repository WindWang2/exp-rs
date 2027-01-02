// tests/test_app_swarm_w1_09.cpp — regression tests for the W1-09 app cluster.
//
// One TEST_CASE per fixed finding:
//   F-S-app-classification-02-01  loadProject: OA/Kappa-only project is partial
//   F-S-app-classification-02-02  spectral curves must drop NoData samples
//   F-S-app-classification-03-01  accuracy panel: missing != 0
//   F-S-app-dialogs-03-01         product import: path edit invalidates preview
//   F-S-app-display-01-03         TMS probe substitutes {-y}
//   F-S-app-display-01-02         WMS 1.3.0 EX_GeographicBoundingBox children
//   F-S-app-editing-01-01         bandStatsPreview fails closed on no valid px
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMap>
#include <QString>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTextStream>

#include <gdal.h>
#include <gdal_priv.h>
#include <qgsapplication.h>
#include <qgscoordinatereferencesystem.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgspointxy.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>

#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "app/classification/rs_accuracy_panel.h"
#include "app/classification/rs_classify_workflow_controller.h"
#include "app/classification/rs_spectral_curve_widget.h"
#include "app/classification/qgsclassificationmainwindow.h"
#include "app/dialogs/product_import_dialog.h"
#include "app/display/network_probe.h"
#include "app/display/remote_map_capabilities_parser.h"
#include "app/editing/rs_roi_semantics.h"
#include "analysis/classification/rs_accuracy_assessment.h"
#include "data/collection_types.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/raster/gdal_dataset_wrapper.h"

using Catch::Approx;

namespace
{

QApplication *ensureApp()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QApplication *>( QCoreApplication::instance() );
  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  static int argc = 1;
  static char applicationName[] = "test_app_swarm_w1_09";
  static char *argv[] = { applicationName, nullptr };
  auto *application = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  return application;
}

// ---------------------------------------------------------------------------
// F-S-app-display-01-02: schema-shaped WMS Capabilities fixture.
// ---------------------------------------------------------------------------
QByteArray wms130WithChildExtent()
{
  return QByteArrayLiteral(
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
    "<WMS_Capabilities version=\"1.3.0\" xmlns=\"http://www.opengis.net/wms\">"
    "  <Capability>"
    "    <Request><GetMap><Format>image/png</Format></GetMap></Request>"
    "    <Layer>"
    "      <CRS>EPSG:4326</CRS>"
    "      <EX_GeographicBoundingBox>"
    "        <westBoundLongitude>-179.5</westBoundLongitude>"
    "        <eastBoundLongitude>179.5</eastBoundLongitude>"
    "        <southBoundLatitude>-85.5</southBoundLatitude>"
    "        <northBoundLatitude>85.5</northBoundLatitude>"
    "      </EX_GeographicBoundingBox>"
    "      <Layer><Name>imagery</Name></Layer>"
    "    </Layer>"
    "  </Capability>"
    "</WMS_Capabilities>" );
}

// ---------------------------------------------------------------------------
// F-S-app-display-01-03: probe fetcher stub (no network).
// ---------------------------------------------------------------------------
class StubFetcher final : public sicnu::display::CapabilitiesFetcher
{
  public:
    sicnu::display::CapabilitiesResponse response;
    mutable QString lastUrl;

    std::optional<sicnu::display::CapabilitiesResponse>
    fetch( const QString &url, const QString & ) const override
    {
      lastUrl = url;
      return response;
    }
};

// ---------------------------------------------------------------------------
// F-S-app-dialogs-03-01: minimal synthetic Landsat scene.
// ---------------------------------------------------------------------------
void writeTinyBand( const QString &path, float fill )
{
  ensureGdalInit();
  std::array<double, 6> gt = { 500000, 30, 0, 4500000, 0, -30 };
  std::vector<std::vector<float>> bands( 1, std::vector<float>( 4 * 4, fill ) );
  QString err;
  REQUIRE( writeGdalOutput( path, 4, 4, bands, gt,
                            QStringLiteral( "EPSG:32648" ), &err ) );
}

QString writeFakeLandsatScene( const QString &rootPath, const QString &id )
{
  const QString sceneName = QStringLiteral( "LC08_L1TP_" ) + id;
  const QString scene = QDir( rootPath ).filePath( sceneName );
  QDir().mkpath( scene );
  QDir sdir( scene );

  QFile mtl( sdir.filePath( sceneName + QStringLiteral( "_MTL.txt" ) ) );
  REQUIRE( mtl.open( QIODevice::WriteOnly | QIODevice::Text ) );
  QTextStream out( &mtl );
  out << "GROUP = LANDSAT_METADATA_FILE\n";
  out << "  SPACECRAFT_ID = \"LANDSAT_8\"\n";
  out << "  PROCESSING_LEVEL = \"L1TP\"\n";
  out << "  DATE_ACQUIRED = \"2020-06-15\"\n";
  out << "  LANDSAT_PRODUCT_ID = \"" << sceneName << "\"\n";
  for ( const char *band : { "2", "3", "4", "5" } )
    out << "  FILE_NAME_BAND_" << band << " = \"" << sceneName << "_B" << band
        << ".TIF\"\n";
  out << "END_GROUP = LANDSAT_METADATA_FILE\n";
  out << "END\n";
  mtl.close();

  writeTinyBand( sdir.filePath( sceneName + QStringLiteral( "_B2.TIF" ) ), 100.f );
  writeTinyBand( sdir.filePath( sceneName + QStringLiteral( "_B3.TIF" ) ), 120.f );
  writeTinyBand( sdir.filePath( sceneName + QStringLiteral( "_B4.TIF" ) ), 80.f );
  writeTinyBand( sdir.filePath( sceneName + QStringLiteral( "_B5.TIF" ) ), 200.f );
  return scene;
}

// ---------------------------------------------------------------------------
// F-S-app-classification-02-02: 48x48 3-band raster whose band 1 is entirely
// NoData (constant 5 marked as nodata); bands 2/3 are constants 10/15.
// ---------------------------------------------------------------------------
QString makeSpectralNodataRaster( const QString &path )
{
  GDALAllRegister();
  GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  if ( !driver )
    return QStringLiteral( "GTiff driver unavailable" );
  GDALDataset *dataset =
    driver->Create( path.toUtf8().constData(), 48, 48, 3, GDT_Float32, nullptr );
  if ( !dataset )
    return QStringLiteral( "could not create raster" );
  double gt[6] = { 0, 1, 0, 0, 0, -1 };
  dataset->SetGeoTransform( gt );
  for ( int band = 1; band <= 3; ++band )
  {
    std::vector<float> line( 48, 5.f * band );
    for ( int row = 0; row < 48; ++row )
      dataset->GetRasterBand( band )->RasterIO( GF_Write, 0, row, 48, 1, line.data(),
                                                48, 1, GDT_Float32, 0, 0 );
  }
  dataset->GetRasterBand( 1 )->SetNoDataValue( 5.0 );
  GDALClose( dataset );
  return {};
}

void addClassOneSample( QgsVectorLayer *layer )
{
  REQUIRE( layer );
  if ( !layer->isEditable() )
    REQUIRE( layer->startEditing() );
  QgsFeature feature( layer->fields() );
  const double x0 = 2.0;
  const double y0 = -20.0;
  const double size = 6.0;
  QgsPolygonXY poly;
  QgsPolylineXY ring = { QgsPointXY( x0, y0 ), QgsPointXY( x0 + size, y0 ),
                         QgsPointXY( x0 + size, y0 + size ),
                         QgsPointXY( x0, y0 + size ), QgsPointXY( x0, y0 ) };
  poly << ring;
  feature.setGeometry( QgsGeometry::fromPolygonXY( poly ) );
  feature.setAttribute( QStringLiteral( "cls_id" ), 1 );
  REQUIRE( layer->addFeature( feature ) );
  REQUIRE( layer->commitChanges() );
  QCoreApplication::processEvents( QEventLoop::AllEvents, 100 );
}

// ---------------------------------------------------------------------------
// F-S-app-editing-01-01: 20x20 single-band raster, every pixel NoData.
// ---------------------------------------------------------------------------
QString makeAllNodataRaster( const QString &path )
{
  ensureGdalInit();
  std::array<double, 6> gt = { 100000.0, 10.0, 0.0, 3000000.0, 0.0, -10.0 };
  GDALDatasetH ds = createOutputTiff( path, 20, 20, 1, GDT_Float32, gt, QString() );
  if ( !ds )
    return QStringLiteral( "createOutputTiff failed" );
  const char *wkt =
    "PROJCS[\"WGS 84 / UTM zone 50N\",GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\","
    "SPHEROID[\"WGS 84\",6378137,298.257223563]],PRIMEM[\"Greenwich\",0],"
    "UNIT[\"degree\",0.0174532925199433]],PROJECTION[\"Transverse_Mercator\"],"
    "PARAMETER[\"latitude_of_origin\",0],PARAMETER[\"central_meridian\",117],"
    "PARAMETER[\"scale_factor\",0.9996],PARAMETER[\"false_easting\",500000],"
    "PARAMETER[\"false_northing\",0],UNIT[\"metre\",1]]";
  GDALSetProjection( ds, wkt );
  std::vector<float> band( 20 * 20, 255.0f );
  const CPLErr written =
    GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, 20, 20, band.data(),
                  20, 20, GDT_Float32, 0, 0 );
  GDALSetRasterNoDataValue( GDALGetRasterBand( ds, 1 ), 255.0 );
  GDALClose( ds );
  return written == CE_None ? QString() : QStringLiteral( "GDALRasterIO failed" );
}

/// ROI enclosing the pixel centers of cols {4..9} × rows {2..8} (42 pixels).
QgsGeometry standardRoi()
{
  return QgsGeometry::fromPolygonXY( { QVector<QgsPointXY>{
    QgsPointXY( 100044.0, 2999914.0 ), QgsPointXY( 100096.0, 2999914.0 ),
    QgsPointXY( 100096.0, 2999976.0 ), QgsPointXY( 100044.0, 2999976.0 ),
    QgsPointXY( 100044.0, 2999914.0 ) } } );
}

} // namespace

TEST_CASE( "RsAccuracyPanel: unsaved confusion metrics render as missing, not zero [F-S-app-classification-03-01]",
           "[classification][accuracy][swarm_w1_09]" )
{
  ensureApp();
  RsAccuracyPanel panel;

  RsAccuracyAssessment::Result partial;
  partial.overallAccuracy = 0.75;
  partial.kappa = 0.5;
  partial.classIds = QVector<int>{ 1, 2 };
  QHash<int, QString> names{ { 1, QStringLiteral( "Water" ) },
                             { 2, QStringLiteral( "Forest" ) } };

  panel.setResult( partial, names );

  auto *confusion =
    panel.findChild<QTableWidget *>( QStringLiteral( "rsAccuracyConfusion" ) );
  REQUIRE( confusion );
  REQUIRE( confusion->rowCount() == 2 );
  CHECK( confusion->item( 0, 0 )->text() == QStringLiteral( "—" ) );
  CHECK( confusion->item( 1, 1 )->text() == QStringLiteral( "—" ) );

  auto *perClass =
    panel.findChild<QTableWidget *>( QStringLiteral( "rsAccuracyPerClass" ) );
  REQUIRE( perClass );
  INFO( "per-class rows=" << perClass->rowCount() << " cols=" << perClass->columnCount() );
  REQUIRE( perClass->columnCount() == 4 );
  REQUIRE( perClass->item( 0, 0 ) != nullptr );
  REQUIRE( perClass->item( 0, 1 ) != nullptr );
  CHECK( perClass->item( 0, 1 )->text() == QStringLiteral( "—" ) );
  CHECK( perClass->item( 0, 2 )->text() == QStringLiteral( "—" ) );
  CHECK( perClass->item( 0, 3 )->text() == QStringLiteral( "—" ) );

  auto *header = panel.findChild<QLabel *>( QStringLiteral( "rsAccuracyHeader" ) );
  REQUIRE( header );
  CHECK( header->text().contains( QStringLiteral( "not saved" ) ) );

  // A real computed result still shows numbers: the missing-vs-zero gate must
  // not turn legitimate values into dashes.
  const RsAccuracyAssessment::Result computed = RsAccuracyAssessment::compute(
    QVector<int>{ 1, 1, 2, 2 }, QVector<int>{ 1, 2, 2, 2 } );
  panel.setResult( computed, names );
  CHECK( confusion->item( 0, 0 )->text() == QStringLiteral( "1" ) );
  CHECK( perClass->item( 0, 1 )->text() != QStringLiteral( "—" ) );
}

TEST_CASE( "LoadProject: OA/Kappa-only project does not certify accuracy or fake a matrix [F-S-app-classification-02-01]",
           "[classification][project][swarm_w1_09]" )
{
  ensureApp();
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString projectPath = tmp.filePath( QStringLiteral( "partial.rscproj" ) );
  {
    QJsonObject root;
    root.insert( QStringLiteral( "version" ), 1 );
    root.insert( QStringLiteral( "workflowStep" ), 4 );
    root.insert( QStringLiteral( "overallAccuracy" ), 0.75 );
    root.insert( QStringLiteral( "kappa" ), 0.6 );
    QFile file( projectPath );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( QJsonDocument( root ).toJson() );
  }

  QgsClassificationMainWindow window( nullptr );
  auto *workflow = window.findChild<RsClassifyWorkflowController *>();
  REQUIRE( workflow );
  auto *panel = window.findChild<RsAccuracyPanel *>();
  REQUIRE( panel );

  REQUIRE( window.loadProjectFromFile( projectPath ) );

  // The stored OA/Kappa is displayed, but the absent matrix must neither be
  // fabricated nor mark the accuracy step complete.
  CHECK( panel->hasResult() );
  CHECK_FALSE( workflow->isStepComplete( RsClassifyStep::Accuracy ) );

  auto *header = panel->findChild<QLabel *>( QStringLiteral( "rsAccuracyHeader" ) );
  REQUIRE( header );
  CHECK( header->text().contains( QStringLiteral( "not saved" ) ) );

  auto *confusion =
    panel->findChild<QTableWidget *>( QStringLiteral( "rsAccuracyConfusion" ) );
  REQUIRE( confusion );
  REQUIRE( confusion->rowCount() > 0 );
  CHECK( confusion->item( 0, 0 )->text() == QStringLiteral( "—" ) );
}

TEST_CASE( "Spectral curves: band NoData is not folded into class means [F-S-app-classification-02-02]",
           "[classification][spectral][swarm_w1_09]" )
{
  ensureApp();
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString rasterPath = tmp.filePath( QStringLiteral( "spectral_nodata.tif" ) );
  REQUIRE( makeSpectralNodataRaster( rasterPath ).isEmpty() );

  QgsClassificationMainWindow window( nullptr );
  REQUIRE( window.openSourceRaster( rasterPath ) );
  addClassOneSample(
    window.findChild<QgsVectorLayer *>( QStringLiteral( "rsClassifySampleLayer" ) ) );

  auto *curves = window.findChild<RsSpectralCurveWidget *>();
  REQUIRE( curves );
  window.recomputeSpectralCurves();

  QElapsedTimer timer;
  timer.start();
  while ( curves->curves().isEmpty() )
  {
    REQUIRE( timer.elapsed() < 10000 );
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
  }

  REQUIRE( curves->curves().size() == 1 );
  const RsSpectralCurveWidget::Curve &curve = curves->curves().first();
  REQUIRE( curve.bandMeans.size() == 3 );
  // Band 1 is entirely its declared NoData value: no sample is accumulated.
  // #3050 / UI3-01-F12: a band with no valid sample reports NaN ("no
  // measurement") rather than a fake zero spectrum; the curve widget breaks
  // the polyline there.
  CHECK( std::isnan( curve.bandMeans[0] ) );
  CHECK( curve.bandMeans[1] == Approx( 10.0 ) );
  CHECK( curve.bandMeans[2] == Approx( 15.0 ) );
}

TEST_CASE( "ProductImport: a path edited after probe cannot commit the old product [F-S-app-dialogs-03-01]",
           "[product_import][dialog][swarm_w1_09]" )
{
  ensureApp();
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString sceneA = writeFakeLandsatScene( tmp.path(), QStringLiteral( "AAA" ) );
  const QString sceneB = writeFakeLandsatScene( tmp.path(), QStringLiteral( "BBB" ) );

  sicnu::data::DataManager manager;
  ProductImportDialog dialog;
  dialog.setDataManager( &manager );
  dialog.setSourcePath( sceneA );
  REQUIRE( dialog.probe() );
  REQUIRE( dialog.previewCount() == 4 );

  // Edit the path after the probe: the preview belongs to scene A and must be
  // dropped, so Import cannot register A under the B path.
  dialog.setSourcePath( sceneB, /*autoProbe=*/false );
  CHECK( dialog.previewCount() == 0 );

  const sicnu::data::CollectionId collectionId = dialog.commitSelection();
  REQUIRE( !collectionId.isNull() );

  bool sawB = false;
  bool sawA = false;
  for ( const sicnu::data::AssetSnapshot &asset : manager.assets() )
  {
    const QString source = asset.source().canonicalSource;
    if ( source.contains( QStringLiteral( "BBB" ) ) )
      sawB = true;
    if ( source.contains( QStringLiteral( "AAA" ) ) )
      sawA = true;
  }
  CHECK( sawB );
  CHECK_FALSE( sawA );
}

TEST_CASE( "NetworkProbe: TMS row placeholders are substituted and mirrored [F-S-app-display-01-03]",
           "[remote_map][network_probe][swarm_w1_09]" )
{
  ensureApp();
  QMap<QString, QString> options;
  options.insert( QStringLiteral( "zMin" ), QStringLiteral( "2" ) );

  SECTION( "explicit {-y} is replaced, never requested literally" )
  {
    StubFetcher fetcher;
    fetcher.response.httpStatus = 200;
    sicnu::display::QgisNetworkProbe probe( &fetcher );
    const auto outcome = probe.probe(
      sicnu::data::RemoteMapService::Tms,
      QStringLiteral( "https://tms.example.com/{z}/{x}/{-y}.png" ), options );
    CHECK( outcome.state == sicnu::data::AssetState::Ready );
    CHECK_FALSE( fetcher.lastUrl.contains( QStringLiteral( "{-y}" ) ) );
    CHECK( fetcher.lastUrl ==
           QStringLiteral( "https://tms.example.com/2/2/1.png" ) );
  }

  SECTION( "plain {y} is mirrored for a TMS service" )
  {
    StubFetcher fetcher;
    fetcher.response.httpStatus = 200;
    sicnu::display::QgisNetworkProbe probe( &fetcher );
    const auto outcome = probe.probe(
      sicnu::data::RemoteMapService::Tms,
      QStringLiteral( "https://tms.example.com/{z}/{x}/{y}.png" ), options );
    CHECK( outcome.state == sicnu::data::AssetState::Ready );
    CHECK( fetcher.lastUrl ==
           QStringLiteral( "https://tms.example.com/2/2/1.png" ) );
  }
}

TEST_CASE( "WMS 1.3.0 EX_GeographicBoundingBox child elements fill the extent [F-S-app-display-01-02]",
           "[remote_map][capabilities_parser][swarm_w1_09]" )
{
  const sicnu::data::RemoteMapStructure structure =
    sicnu::display::parseWmsCapabilities( wms130WithChildExtent() );

  REQUIRE( structure.valid );
  REQUIRE( structure.extent.valid );
  CHECK( structure.extent.minimumX == Approx( -179.5 ) );
  CHECK( structure.extent.minimumY == Approx( -85.5 ) );
  CHECK( structure.extent.maximumX == Approx( 179.5 ) );
  CHECK( structure.extent.maximumY == Approx( 85.5 ) );
}

TEST_CASE( "bandStatsPreview: an all-NoData band fails closed instead of zero stats [F-S-app-editing-01-01]",
           "[editing][roi][swarm_w1_09]" )
{
  ensureApp();
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString path = tmp.filePath( QStringLiteral( "all_nodata.tif" ) );
  REQUIRE( makeAllNodataRaster( path ).isEmpty() );

  QgsRasterLayer layer( path, QStringLiteral( "all-nodata" ), QStringLiteral( "gdal" ) );
  REQUIRE( layer.isValid() );

  const RsRoiStatsResult result = RsRoiSemantics::bandStatsPreview(
    &layer, standardRoi(), layer.crs(), {}, RsRoiSemantics::kDefaultMaxPixels,
    QVector<int>{ 1 } );

  // The old code returned ok=true with a zero-filled RsRoiBandStats; the
  // fail-closed contract reports the band instead of faking a 0-valued ROI.
  CHECK_FALSE( result.ok );
  CHECK( result.error.contains( QStringLiteral( "no valid pixels" ) ) );
  CHECK( result.bands.isEmpty() );
}
