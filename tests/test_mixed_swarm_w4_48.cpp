// Regression/source-contract tests for issue-sweep cluster W4-48.
// Registered in tests/CMakeLists.txt (swarm static target list, runs under CTest);
// the earlier "not registered for sweep handoff" note was stale (TE-08-F10).
#include <catch2/catch_test_macros.hpp>

#include <fstream>
#include <sstream>
#include <string>

namespace {

std::string readRepoFile( const char *relative )
{
  const char *rootEnv = std::getenv( "SICNU_SOURCE_DIR" );
  const std::string root = rootEnv && *rootEnv ? rootEnv : CMAKE_SOURCE_DIR;
  std::ifstream in( root + "/" + relative );
  REQUIRE( in.good() );
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void requireSourceContains( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "missing source contract in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) != std::string::npos );
}

void requireSourceOmits( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "obsolete source pattern in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) == std::string::npos );
}

} // namespace

TEST_CASE( "W4-48 nearest neighbor caches reference centroids", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "std::map<QgsFeatureId, QgsPointXY> refCentroids" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "refCentroids.emplace" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "centroidIt->second" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "QMetaType::Type::Double" );
  requireSourceOmits( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "QVariant::Double" );
  requireSourceOmits( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "refGeom.centroid().asPoint()" );
}

TEST_CASE( "W4-48 vector reprojection validates source target and transform", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_reproject.cpp", "!source->sourceCrs().isValid() || !targetCrs.isValid()" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_reproject.cpp", "!transform.isValid()" );
}

TEST_CASE( "W4-48 select-by-location validates predicates and indexed ids", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_select_by_location.cpp", "Unsupported spatial predicate index" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_select_by_location.cpp", "Spatial index returned an unknown intersect feature id" );
  requireSourceOmits( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_select_by_location.cpp", "intersectGeometries[fid]" );
}

TEST_CASE( "W4-48 symmetrical difference generates unique overlay field names", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_symmetrical_difference.cpp", "while ( outFields.lookupField( name ) >= 0 )" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_symmetrical_difference.cpp", "overlay_" );
}

TEST_CASE( "W4-48 tool discovery normalizes Windows executable suffixes", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/processing/tools/cli_tool_discovery.cpp", "normalizedFileName.endsWith" );
  requireSourceContains( "src/processing/tools/cli_tool_discovery.cpp", "baseName.endsWith( QStringLiteral( \".exe\" )" );
}

TEST_CASE( "W4-48 SDK client uses explicit UTF-8 discovery fallback and locking", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/python/sdk/exprs/client.py", "encoding=\"utf-8\", errors=\"replace\"" );
  requireSourceContains( "src/python/sdk/exprs/client.py", "build-dev" );
  requireSourceContains( "src/python/sdk/exprs/client.py", "_default_lock" );
  requireSourceContains( "src/python/sdk/exprs/client.py", "with _default_lock" );
}

TEST_CASE( "W4-48 plugin declarations reject cross-module overwrite without sys frames", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/python/sdk/exprs/plugin.py", "refusing cross-module overwrite" );
  requireSourceContains( "src/python/sdk/exprs/plugin.py", "inspect.currentframe" );
  requireSourceOmits( "src/python/sdk/exprs/plugin.py", "sys._getframe" );
}

TEST_CASE( "W4-48 workflow validation is fail-closed and port references are precise", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/python/sdk/exprs/workflow.py", "_PORT_REFERENCE" );
  requireSourceContains( "src/python/sdk/exprs/workflow.py", "workflow validation returned no structured verdict" );
  requireSourceOmits( "src/python/sdk/exprs/workflow.py", "{\"valid\": True}" );
}

TEST_CASE( "W4-48 worker validates plugin packages and gates crash test methods", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/python/scripts/worker_daemon.py", "invalid plugin package name" );
  requireSourceContains( "src/python/scripts/worker_daemon.py", "does not match directory" );
  requireSourceContains( "src/python/scripts/worker_daemon.py", "SICNU_ENABLE_WORKER_TEST_METHODS" );
  requireSourceContains( "src/python/scripts/worker_daemon.py", "sys.path.insert(0, parent_dir)" );
}

TEST_CASE( "W4-48 embedded Python honors transcoded encoding cookies and conversion failures", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/python/qgis_python.cpp", "Rewrite the PEP 263 cookie" );
  requireSourceContains( "src/python/qgis_python.cpp", "Python result could not be converted" );
  requireSourceOmits( "src/python/qgis_python.cpp", "utf8Source = decoded.toUtf8();" );
}

TEST_CASE( "W4-48 Python API honors display names and catches algorithm exceptions", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/python/sicnu_python_api.cpp", "openRasterPath(path, name)" );
  requireSourceContains( "src/python/sicnu_python_api.cpp", "openVectorPath(path, name)" );
  requireSourceContains( "src/python/sicnu_python_api.cpp", "crossing those frames is undefined" );
  requireSourceOmits( "src/python/sicnu_python_api.cpp", "Q_UNUSED(name);" );
}

TEST_CASE( "W4-48 app interface bridge rebinds cleanly validates ids and replaces duplicate actions", "[processing][python][w4-48]" )
{
  requireSourceContains( "src/python/isolated/app_interface_bridge.cpp", "disconnect( m_ipcServer" );
  requireSourceContains( "src/python/isolated/app_interface_bridge.cpp", "non-integer id" );
  requireSourceContains( "src/python/isolated/app_interface_bridge.cpp", "m_parentMenu->removeAction( existing )" );
}
