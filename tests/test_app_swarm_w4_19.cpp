// W4-19 regression: georeferencer, help, layout, and map-tool contracts.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "qgsgcpcanvasitem.h"
#include "qgsgcplist.h"
#include "qgsgeorefdelegates.h"
#include "rs_georeferencing_session.h"

#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <qgsapplication.h>
#include <qgsmapcanvas.h>
#include <qgspointxy.h>
#include <qgsrasterlayer.h>
#include <qgsrectangle.h>

#include <gdal.h>

namespace
{

struct W419Fixture
{
  W419Fixture()
  {
    if ( !QgsApplication::instance() )
    {
      static int argc = 1;
      static char arg0[] = "test_app_swarm_w4_19";
      static char arg1[] = "--quiet";
      static char *argv[] = { arg0, arg1, nullptr };
      new QgsApplication( argc, argv, false );
    }
    QgsApplication::initQgis();
  }
};

bool writeRotatedRaster( const QString &path )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  if ( !driver )
    return false;
  const QByteArray utf8 = path.toUtf8();
  GDALDatasetH ds = GDALCreate( driver, utf8.constData(), 10, 10, 1, GDT_Byte, nullptr );
  if ( !ds )
    return false;
  double gt[6] = { 100.0, 2.0, 0.1, 200.0, 0.4, -5.0 };
  const bool ok = GDALSetGeoTransform( ds, gt ) == CE_None;
  GDALClose( ds );
  return ok;
}

bool writeTextFile( const QString &path, const QString &text )
{
  QFile file( path );
  if ( !file.open( QIODevice::WriteOnly | QIODevice::Text ) )
    return false;
  QTextStream out( &file );
  out << text;
  return true;
}

QVector<QgsGcpPoint> linearGcpsW419()
{
  QVector<QgsGcpPoint> gcps;
  gcps.append( QgsGcpPoint( QgsPointXY( 0, 0 ), QgsPointXY( 100, 200 ), QgsCoordinateReferenceSystem(), true ) );
  gcps.append( QgsGcpPoint( QgsPointXY( 10, 0 ), QgsPointXY( 110, 200 ), QgsCoordinateReferenceSystem(), true ) );
  gcps.append( QgsGcpPoint( QgsPointXY( 0, 10 ), QgsPointXY( 100, 210 ), QgsCoordinateReferenceSystem(), true ) );
  gcps.append( QgsGcpPoint( QgsPointXY( 10, 10 ), QgsPointXY( 110, 210 ), QgsCoordinateReferenceSystem(), true ) );
  return gcps;
}

} // namespace

TEST_CASE( "GCP residual arrows use the full image-to-map transform [F-S-app-georeferencer-01-04]",
           "[w4-19][georef][canvas]" )
{
  W419Fixture fx;
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString rasterPath = dir.filePath( QStringLiteral( "rotated-anisotropic.tif" ) );
  REQUIRE( writeRotatedRaster( rasterPath ) );

  QgsRasterLayer layer( rasterPath, QStringLiteral( "rotated" ), QStringLiteral( "gdal" ) );
  REQUIRE( layer.isValid() );

  QgsMapCanvas canvas;
  canvas.resize( 200, 200 );
  canvas.mapSettings().setOutputSize( QSize( 200, 200 ) );
  canvas.setLayers( { &layer } );
  canvas.setExtent( QgsRectangle( 60.0, 100.0, 160.0, 200.0 ) );
  REQUIRE( canvas.mapUnitsPerPixel() > 0.0 );

  // Layer coordinates of image pixel (col=5,row=5) under the geotransform.
  auto *item = new QgsGCPCanvasItem( &canvas, -1, QgsPointXY( 110.5, 177.0 ), true );
  item->setResidual( QPointF( 0.0, 10.0 ) );

  // Ten rows of residual are 50 map units with gt5=-5. The old uniform
  // rasterUnitsPerPixelX scale is only about 2 map units per pixel, so it
  // produces a bounding box less than half this height.
  const double expectedBottom = 50.0 / canvas.mapUnitsPerPixel() + 2.0;
  CHECK( item->boundingRect().bottom() == Catch::Approx( expectedBottom ).margin( 1.0 ) );
}

TEST_CASE( "GCP points files reject corrupt rows instead of loading a subset [F-S-app-georeferencer-01-02]",
           "[w4-19][georef][points]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QgsCoordinateReferenceSystem crs( QStringLiteral( "EPSG:4326" ) );

  const QString corruptPath = dir.filePath( QStringLiteral( "corrupt.points" ) );
  REQUIRE( writeTextFile( corruptPath,
                          QStringLiteral( "# QGEOS .points v2\n"
                                          "mapX,mapY,pixelX,pixelY,enable,dX,dY,residual,pointType,crs\n"
                                          "10,20,30,-40,1,0,0,0,,EPSG:4326\n"
                                          "not-a-coordinate,20,30,-40,1,0,0,0,,EPSG:4326\n" ) ) );
  QVector<QgsGcpPoint> loaded;
  CHECK_FALSE( rsLoadGcpPointsFile( corruptPath, crs, loaded ) );
  CHECK( loaded.isEmpty() );

  const QString missingHeaderPath = dir.filePath( QStringLiteral( "missing-header.points" ) );
  REQUIRE( writeTextFile( missingHeaderPath,
                          QStringLiteral( "# QGEOS .points v2\n"
                                          "10,20,30,-40,1,0,0,0,,EPSG:4326\n" ) ) );
  CHECK_FALSE( rsLoadGcpPointsFile( missingHeaderPath, crs, loaded ) );
}

TEST_CASE( "GCP points files reject non-finite coordinates [F-S-app-georeferencer-01-03]",
           "[w4-19][georef][points]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "nan.points" ) );
  REQUIRE( writeTextFile( path,
                          QStringLiteral( "# QGEOS .points v2\n"
                                          "mapX,mapY,pixelX,pixelY,enable,dX,dY,residual,pointType,crs\n"
                                          "nan,20,30,-40,1,0,0,0,,EPSG:4326\n" ) ) );

  QVector<QgsGcpPoint> loaded;
  CHECK_FALSE( rsLoadGcpPointsFile( path, QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ), loaded ) );
  CHECK( loaded.isEmpty() );
}

TEST_CASE( "GCP legacy v1 data without a header keeps its first point and degenerate transforms fail [R1-app-P3-39]",
           "[w4-19][georef][points]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString path = dir.filePath( QStringLiteral( "legacy-no-header.points" ) );
  REQUIRE( writeTextFile( path, QStringLiteral( "10,20,30,-40,1,0,0,0\n" ) ) );

  QVector<QgsGcpPoint> loaded;
  const QgsCoordinateReferenceSystem crs( QStringLiteral( "EPSG:4326" ) );
  REQUIRE( rsLoadGcpPointsFile( path, crs, loaded ) );
  REQUIRE( loaded.size() == 1 );
  CHECK( loaded.at( 0 ).destinationPoint().x() == Catch::Approx( 10.0 ) );
  CHECK( loaded.at( 0 ).sourcePoint().x() == Catch::Approx( 30.0 ) );
  CHECK( loaded.at( 0 ).sourcePoint().y() == Catch::Approx( 40.0 ) );

  const double degenerateGt[6] = { 0.0, 1.0, 2.0, 0.0, 2.0, 4.0 };
  QVector<QgsGcpPoint> points{ QgsGcpPoint( QgsPointXY( 1.0, 2.0 ), QgsPointXY( 10.0, 20.0 ), crs, true ) };
  CHECK_FALSE( rsSaveGcpPointsFile( dir.filePath( QStringLiteral( "degenerate.points" ) ), points, degenerateGt ) );
}

TEST_CASE( "georef session explains a single-flight warp refusal [F-S-app-georeferencer-02-03]",
           "[w4-19][georef][session]" )
{
  W419Fixture fx;
  int submissions = 0;
  CustomWarpExecutor customExec;
  customExec.submit = [&submissions]( const sicnu::jobs::JobRequest &,
                                      const sicnu::TaskCenter::JobExecutor &,
                                      const sicnu::TaskCenter::CancelHook & ) {
    ++submissions;
    return 17L;
  };
  // TE-02-F09: provide the fake cancel hook so session teardown cancels via
  // the fake executor instead of touching real TaskCenter task id 17.
  customExec.cancel = []( long taskId ) { return taskId == 17L; };

  RsGeoreferencingSession session( customExec );
  session.setSourceRasterPath( QStringLiteral( "/tmp/source.tif" ) );
  session.setTransformMethod( QgsGcpTransformerInterface::TransformMethod::Linear );
  session.setGcps( linearGcpsW419() );
  REQUIRE( session.refit().ready );

  const auto snap = session.createWarpSnapshot(
    QStringLiteral( "/tmp/out.tif" ), QgsImageWarper::ResamplingMethod::NearestNeighbour,
    QgsCoordinateReferenceSystem(), 0.0 );
  REQUIRE( snap.has_value() );

  const auto first = session.startWarpTaskDetailed( *snap );
  REQUIRE( first.taskCenterId == 17L );
  REQUIRE( first.error == RsGeoreferencingSession::WarpStartError::None );

  const auto second = session.startWarpTaskDetailed( *snap );
  CHECK( second.taskCenterId == -1L );
  CHECK( second.error == RsGeoreferencingSession::WarpStartError::AlreadyRunning );
  CHECK( second.errorMessage.contains( QStringLiteral( "already running" ) ) );
  CHECK( submissions == 1 );
}

TEST_CASE( "georef DMS parsing rejects incomplete input [F-S-app-georeferencer-03-02]",
           "[w4-19][georef][coordinates]" )
{
  CHECK_FALSE( QgsDmsAndDdDelegate::dmsToDD( QStringLiteral( "-" ) ).has_value() );
  CHECK_FALSE( QgsDmsAndDdDelegate::dmsToDD( QStringLiteral( "12 60" ) ).has_value() );
  const auto parsed = QgsDmsAndDdDelegate::dmsToDD( QStringLiteral( "-12 30 15" ) );
  REQUIRE( parsed.has_value() );
  CHECK( *parsed == Catch::Approx( -12.5041666667 ).margin( 1e-9 ) );
}
