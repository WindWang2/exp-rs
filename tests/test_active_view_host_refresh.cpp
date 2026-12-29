// Regression harness for the P5 visible-row follow-up: displayAsset() must
// leave the target canvas with a render scheduled even when the canvas extent
// was empty before the display. The visible-row harness intentionally used to
// re-issue canvas.refresh() itself; this test does not, so it pins the product
// behavior rather than the harness workaround.
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryDir>

#include <functional>
#include <memory>

#include <gdal_priv.h>
#include <ogr_spatialref.h>

#include <qgsapplication.h>
#include <qgslayertreeview.h>
#include <qgsmapcanvas.h>
#include <qgsproject.h>

#include "app/active_view_host.h"
#include "app/project_context.h"

namespace {

void spinEvents( int milliseconds )
{
  QElapsedTimer deadline;
  deadline.start();
  while ( deadline.elapsed() < milliseconds )
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
}

bool spinUntil( int timeoutMs, const std::function<bool()> &predicate )
{
  QElapsedTimer deadline;
  deadline.start();
  while ( deadline.elapsed() < timeoutMs )
  {
    if ( predicate() )
      return true;
    QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
  }
  return predicate();
}

QString writeTinyRaster( const QString &path )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  GDALDatasetH dataset = GDALCreate( driver, path.toUtf8().constData(), 4, 3, 1, GDT_Byte, nullptr );
  REQUIRE( dataset != nullptr );
  double transform[6] = { 300000.0, 10.0, 0.0, 4000000.0, 0.0, -10.0 };
  REQUIRE( GDALSetGeoTransform( dataset, transform ) == CE_None );
  OGRSpatialReference crs;
  REQUIRE( crs.importFromEPSG( 32648 ) == OGRERR_NONE );
  char *wkt = nullptr;
  REQUIRE( crs.exportToWkt( &wkt ) == OGRERR_NONE );
  const CPLErr projectionError = GDALSetProjection( dataset, wkt );
  CPLFree( wkt );
  REQUIRE( projectionError == CE_None );
  unsigned char pixels[12] = { 0, 20, 40, 60, 80, 100, 120, 140, 160, 180, 200, 220 };
  REQUIRE( GDALRasterIO( GDALGetRasterBand( dataset, 1 ), GF_Write, 0, 0, 4, 3,
                         pixels, 4, 3, GDT_Byte, 0, 0 ) == CE_None );
  GDALClose( dataset );
  return path;
}

} // namespace

int main( int argc, char *argv[] )
{
  QgsApplication application( argc, argv, true );
  QgsApplication::initQgis();
  const int result = Catch::Session().run( argc, argv );
  QgsProject::instance()->clear();
  QgsApplication::exitQgis();
  return result;
}

TEST_CASE( "displayAsset schedules the first canvas render without a caller workaround",
           "[active_view_host][display][refresh]" )
{
  QTemporaryDir workspace;
  REQUIRE( workspace.isValid() );
  const QString rasterPath = writeTinyRaster( workspace.filePath( QStringLiteral( "tiny.tif" ) ) );

  QgsProject *project = QgsProject::instance();
  project->clear();
  QgsMapCanvas canvas;
  canvas.resize( 320, 240 );
  canvas.show();
  spinEvents( 500 );

  QgsLayerTreeView treeView;
  const sicnu::display::DisplayViewSpec viewSpec{ &canvas, project->layerTreeRoot(), project->layerStore() };
  auto createdContext = sicnu::app::ProjectContext::create( viewSpec );
  REQUIRE( createdContext );
  std::unique_ptr<sicnu::app::ProjectContext> context = createdContext.take();

  sicnu::data::RegisterRequest request;
  request.source.providerKey = QStringLiteral( "gdal" );
  request.source.canonicalSource = rasterPath;
  const sicnu::data::AssetId assetId = context->dataManager().registerSource( request ).assetId;
  REQUIRE_FALSE( assetId.isNull() );

  ActiveViewHost host( &canvas, &treeView, nullptr,
                       &context->dataManager(), &context->displayManager(),
                       context->mainViewId(), nullptr );
  host.initLayerTree();

  int startedRenders = 0;
  int completedRenders = 0;
  QObject::connect( &canvas, &QgsMapCanvas::renderStarting, &canvas, [&] { ++startedRenders; } );
  QObject::connect( &canvas, &QgsMapCanvas::renderComplete, &canvas, [&] { ++completedRenders; } );
  spinEvents( 500 );
  const int completedBeforeDisplay = completedRenders;

  const auto displayed = host.displayAsset( assetId, true );
  INFO( "displayAsset has_value=" + std::to_string( displayed.has_value() ) );
  REQUIRE( displayed.has_value() );
  REQUIRE( !canvas.layers().isEmpty() );

  const bool rendered = spinUntil( 10000, [&] { return completedRenders > completedBeforeDisplay; } );
  INFO( "started=" << startedRenders << " completed=" << completedRenders
                   << " before=" << completedBeforeDisplay
                   << " valid_settings=" << canvas.mapSettings().hasValidSettings() );
  REQUIRE( rendered );
}
