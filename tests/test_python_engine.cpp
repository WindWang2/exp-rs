#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>

#include "python/qgis_python.h"
#include "python/sicnu_python_api.h"
#include "python/sicnu_python_runner.h"
#include "qgspythonrunner.h"

#include "active_view_host.h"
#include "project_context.h"
#include "data/data_manager.h"
#include "display/qgis_display_manager.h"

#include <qgsapplication.h>
#include <qgsproject.h>
#include <qgsmapcanvas.h>
#include <qgslayertreeview.h>

#include <QFileInfo>
#include <QDir>
#include <QMap>
#include <QTemporaryDir>

#include <vector>
#include <gdal.h>
#include <cpl_conv.h>

// Synthesise a small GeoTIFF per distinct `relative` path and cache it for the
// process lifetime, so the test does not depend on a committed sample raster
// under data/samples/.
static QString syntheticSample( const QString &relative )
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

static QString fixturePath( const QString &relativePath )
{
  // Sample rasters under data/samples/ are no longer committed; redirect those
  // to a synthesised GeoTIFF. Other paths (plugins/, etc.) resolve normally.
  if ( relativePath.startsWith( QLatin1String( "samples/" ) ) ||
       relativePath == QLatin1String( "phr_xs.tif" ) )
  {
    return syntheticSample( relativePath );
  }
  return QDir( QString::fromUtf8( TEST_DATA_DIR ) ).filePath( relativePath );
}

int main( int argc, char *argv[] )
{
  QgsApplication application( argc, argv, true );
  QgsApplication::initQgis();
  const int result = Catch::Session().run( argc, argv );
  QgsProject::instance()->clear();
  QgsApplication::exitQgis();
  return result;
}

TEST_CASE( "QgisPython singleton initializes and runs embedded code", "[python][engine]" )
{
  REQUIRE( QgisPython::instance().initialize() );
  CHECK( QgisPython::instance().isInitialized() );

  QString error;
  bool ok = QgisPython::instance().runString( QStringLiteral( "x = 100 + 200" ), error );
  REQUIRE( ok );

  QString result;
  ok = QgisPython::instance().evalString( QStringLiteral( "str(x)" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "300" ) );
}

TEST_CASE( "QgisPython version and package probes use expression-form eval", "[python][engine]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  // Must be a real version string (not empty / not leftover SyntaxError spam path).
  const QString version = QgisPython::instance().pythonVersion();
  REQUIRE_FALSE( version.isEmpty() );
  REQUIRE( version != QStringLiteral( "Not initialized" ) );
  // Typical sys.version starts with major.minor (e.g. "3.12.0 ...").
  CHECK( version.at( 0 ).isDigit() );

  // Built-in module should be available; nonsense name should not.
  CHECK( QgisPython::instance().isPackageAvailable( QStringLiteral( "sys" ) ) );
  CHECK_FALSE( QgisPython::instance().isPackageAvailable(
    QStringLiteral( "definitely_not_a_real_package_xyz_103" ) ) );
}

TEST_CASE( "QgisPython initialize executes init snippets (sicnu module, stdout redirection, qgis.utils stub)", "[python][engine][init_snippets]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  QString result, error;

  // 1. Verify sicnu helper module exists in sys.modules
  bool ok = QgisPython::instance().evalString( QStringLiteral( "'sicnu' in sys.modules" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "True" ) );

  // 2. Verify stdout redirection to SICNUStdout
  ok = QgisPython::instance().evalString( QStringLiteral( "type(sys.stdout).__name__" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "SICNUStdout" ) );

  // 3. Verify qgis.utils stub exists in sys.modules
  ok = QgisPython::instance().evalString( QStringLiteral( "'qgis.utils' in sys.modules" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "True" ) );
}


TEST_CASE( "qgis.utils stub keeps project clear free of spurious NameError", "[python][engine]" )
{
  REQUIRE( QgisPython::instance().initialize() );
  REQUIRE( QgsPythonRunner::isValid() );

  // The vendored QgsProject::clear() path calls this via QgsPythonRunner;
  // without the stub it raises NameError: name 'qgis' is not defined (#103).
  CHECK( QgsPythonRunner::run( QStringLiteral( "qgis.utils.clean_project_expression_functions()" ) ) );

  // Exercise the real call path.
  QgsProject::instance()->clear();
}

TEST_CASE( "SicnuPythonRunner is registered globally with QgsPythonRunner", "[python][runner]" )
{
  REQUIRE( QgisPython::instance().initialize() );
  REQUIRE( QgsPythonRunner::isValid() );

  QString result;
  bool ok = QgsPythonRunner::eval( QStringLiteral( "5 * 9" ), result );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "45" ) );

  ok = QgsPythonRunner::run( QStringLiteral( "y = 'sicnu_geo'" ) );
  REQUIRE( ok );

  ok = QgsPythonRunner::eval( QStringLiteral( "y" ), result );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "sicnu_geo" ) );
}

TEST_CASE( "SicnuPythonApi routes layer addition through ActiveViewHost and Data/Display seam", "[python][api]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  QgsProject *project = QgsProject::instance();
  project->clear();

  QgsMapCanvas canvas;
  QgsLayerTreeView treeView;
  const sicnu::display::DisplayViewSpec viewSpec{
      &canvas, project->layerTreeRoot(), project->layerStore()};
  auto createdContext = sicnu::app::ProjectContext::create(viewSpec);
  REQUIRE(createdContext);
  std::unique_ptr<sicnu::app::ProjectContext> context = createdContext.take();

  ActiveViewHost activeViewHost(&canvas, &treeView, nullptr,
                                &context->dataManager(), &context->displayManager(),
                                context->mainViewId(), nullptr);
  activeViewHost.initLayerTree();

  // ADR 0043: no direct canvas — routes through ActiveViewHost.
  SicnuPythonApi::instance().setActiveViewHost(&activeViewHost);

  const QString demPath = fixturePath(QStringLiteral("samples/dem_sample.tif"));
  const QString addedName = SicnuPythonApi::instance().addRasterLayer(demPath);
  REQUIRE_FALSE(addedName.isEmpty());

  // Verify Data Asset was registered in DataManager. REQUIRE, not CHECK:
  // .first() on an empty QList is UB, so a failed size assertion must abort
  // the case before the id() dereference.
  REQUIRE(context->dataManager().assets().size() == 1);
  const auto assetId = context->dataManager().assets().first().id();
  CHECK(context->dataManager().leaseCount(assetId) == 1);

  // Verify Display Layer was created in DisplayManager's main view
  const auto mainView = context->displayManager().view(context->mainViewId());
  REQUIRE(mainView);
  CHECK(mainView->layerIds().size() == 1);
  CHECK(project->count() == 1);
}

// #1647-1: the _SicnuHelper shim advertised sicnu.project_path() while the
// 288-line C++ SicnuPythonApi was never registered into the interpreter —
// calling the advertised API raised AttributeError. The API is now a real
// built-in backed by SicnuPythonApi::projectPath().
TEST_CASE( "sicnu.project_path is a real registered API backed by the platform",
           "[python][engine][sicnu_api]" )
{
  REQUIRE( QgisPython::instance().initialize() );

  QString result, error;

  // No project open: the empty path is honestly reported (not a stub string
  // and not an AttributeError).
  bool ok = QgisPython::instance().evalString(
      QStringLiteral( "repr(sicnu.project_path())" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "''" ) );

  // With a project file set, the platform API answers through Python.
  QgsProject::instance()->setFileName( QStringLiteral( "/tmp/r21b-proj.qgs" ) );
  ok = QgisPython::instance().evalString(
      QStringLiteral( "repr(sicnu.project_path())" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "'/tmp/r21b-proj.qgs'" ) );

  // The built-in itself is visible in the globals (registered via the same
  // table as sicnu_print).
  ok = QgisPython::instance().evalString(
      QStringLiteral( "callable(sicnu_project_path)" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "True" ) );

  QgsProject::instance()->clear();
}

// #1647: every remaining SicnuPythonApi Q_INVOKABLE is a builtin next to
// sicnu_project_path. Null host matches the C++ methods (empty extent, scale 0)
// rather than a new exception. Drop any host a previous case left behind —
// that pointer does not outlive the case that installed it.
TEST_CASE( "SicnuPythonApi builtins are registered and null-host calls match C++",
           "[python][engine][sicnu_api]" )
{
  REQUIRE( QgisPython::instance().initialize() );
  SicnuPythonApi::instance().setActiveViewHost( nullptr );

  QString result, error;
  bool ok = QgisPython::instance().evalString(
      QStringLiteral(
          "all(callable(f) for f in ("
          "sicnu_save_project, sicnu_open_project, sicnu_layer_names, sicnu_layer_count, "
          "sicnu_add_raster_layer, sicnu_add_vector_layer, sicnu_remove_layer, "
          "sicnu_raster_info, sicnu_pixel_value, sicnu_band_statistics, "
          "sicnu_vector_info, sicnu_feature_count, sicnu_run_algorithm, "
          "sicnu_canvas_extent, sicnu_set_canvas_extent, sicnu_refresh_canvas, "
          "sicnu_canvas_scale, sicnu_set_canvas_scale, sicnu_project_crs, "
          "sicnu_set_project_crs, sicnu_application_path, sicnu_version))" ),
      result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "True" ) );

  ok = QgisPython::instance().evalString(
      QStringLiteral( "sicnu_save_project() is False and sicnu_canvas_extent() == {} "
                      "and sicnu_canvas_scale() == 0.0 and sicnu_refresh_canvas() is None "
                      "and sicnu_set_canvas_extent(0, 0, 1, 1) is None "
                      "and isinstance(sicnu_layer_count(), int) "
                      "and isinstance(sicnu_layer_names(), list) "
                      "and sicnu_version() == 'SICNU GEO RS v0.9.2-dev'" ),
      result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "True" ) );

  ok = QgisPython::instance().evalString(
      QStringLiteral( "sicnu_open_project()" ), result, error );
  CHECK_FALSE( ok );

  ok = QgisPython::instance().evalString(
      QStringLiteral( "sicnu_run_algorithm('no.such.alg', {}) is False" ), result, error );
  REQUIRE( ok );
  CHECK( result == QStringLiteral( "True" ) );
}
