// Regression/source-contract tests for issue-sweep cluster W4-47.
// Intentionally NOT registered in tests/CMakeLists.txt for the sweep handoff.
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

TEST_CASE( "W4-47 GDAL edit and grid reject invalid raster resolutions", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdal_edit.cpp", "X_RES must be positive and Y_RES must be non-zero" );
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdal_edit.cpp", "!std::isfinite(xRes)" );
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdal_grid.cpp", "PIXEL_SIZE must be a finite value greater than zero" );
  requireSourceOmits( "src/processing/providers/gdal_tools/algorithms/gdal_grid.cpp", "if (pixelSize > 0)" );
}

TEST_CASE( "W4-47 fillnodata preserves explicit zero and rejects invalid distances", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdal_fillnodata.cpp", "MAX_DISTANCE must be a finite, non-negative value" );
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdal_fillnodata.cpp", "Zero is an explicit user choice" );
}

TEST_CASE( "W4-47 rasterize fails closed for unreadable templates", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdal_rasterize.cpp", "Cannot open raster template" );
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdal_rasterize.cpp", "-a_srs" );
}

TEST_CASE( "W4-47 destructive gdalmanage actions require explicit confirmation", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdalmanage.cpp", "CONFIRM_DESTRUCTIVE" );
  requireSourceContains( "src/processing/providers/gdal_tools/algorithms/gdalmanage.cpp", "modifies or deletes the input dataset" );
}

TEST_CASE( "W4-47 GDAL wrapper stages outputs bounds diagnostics and supports cancel", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/gdal_tools/gdal_tool_wrapper.cpp", "atomic_fs::reservedStagedPathFor" );
  requireSourceContains( "src/processing/providers/gdal_tools/gdal_tool_wrapper.cpp", "discardStagedDestinations" );
  requireSourceContains( "src/processing/providers/gdal_tools/gdal_tool_wrapper.cpp", "kMaxDiagnosticBytes" );
  requireSourceContains( "src/processing/providers/gdal_tools/gdal_tool_wrapper.h", "CanCancel" );
  requireSourceOmits( "src/processing/providers/gdal_tools/gdal_tool_wrapper.cpp", "outputStart" );
}

TEST_CASE( "W4-47 generic CLI rejects unknown schemas and CWD command accidents", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/generic_cli/generic_cli_algorithm.cpp", "Unknown parameter type" );
  requireSourceContains( "src/processing/providers/generic_cli/generic_cli_algorithm.cpp", "hasPathSeparator" );
  requireSourceContains( "src/processing/providers/generic_cli/generic_cli_algorithm.cpp", "commandFile.isFile() && commandFile.isExecutable()" );
}

TEST_CASE( "W4-47 OTB wrappers expose truthful syntax resources and values", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/otb_tools/algorithms/otb_band_math.cpp", "im1b1" );
  requireSourceContains( "src/processing/providers/otb_tools/algorithms/otb_compute_images_statistics.cpp", "Available RAM in MB" );
  requireSourceContains( "src/processing/providers/otb_tools/algorithms/otb_compute_images_statistics.cpp", "requires a STATS output file" );
  requireSourceContains( "src/processing/providers/otb_tools/algorithms/otb_lsms.cpp", "MIN_REGION_SIZE" );
  requireSourceContains( "src/processing/providers/otb_tools/algorithms/otb_pixel_info.cpp", "QgsProcessingOutputString" );
  requireSourceContains( "src/processing/providers/otb_tools/algorithms/otb_pixel_info.cpp", "no pixel value was present" );
  requireSourceOmits( "src/processing/providers/otb_tools/algorithms/otb_pixel_info.cpp", "Pixel info retrieved successfully" );
}

TEST_CASE( "W4-47 native raster algorithms propagate geometry and output failures", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/native/native_difference.h", "completely erased by the overlay" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/native/native_hillshade.h", "qsizetype i" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/native/native_intersection.h", "QgsSpatialIndex overlayIndex" );
}

TEST_CASE( "W4-47 raster resample and statistics validate dimensions and statistics", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp", "kMaxOutputPixels" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/raster/raster_resample.cpp", "QgsRasterBlockFeedback rasterFeedback" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/raster/raster_statistics.cpp", "statsGathered.testFlag" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/raster/raster_statistics.cpp", "no valid pixel statistics" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/raster/raster_statistics.cpp", "STATISTICS" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/native/native_raster_statistics.h", "statsGathered.testFlag" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/native/native_raster_statistics.h", "no valid pixel statistics" );
}

TEST_CASE( "W4-47 atmospheric correction and band math fail before silent corruption", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/remote_sensing/atmospheric_correction_algorithm.cpp", "Non-QUAC atmospheric correction processes band 1 only" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/remote_sensing/atmospheric_correction_algorithm.cpp", "DOS2 transmittance must be in range" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp", "BandMathBytecode::compile" );
  // #3050 landing verification (needle updated): the loadedBands counter
  // became the BandSlot vector, and this pin's contract — every referenced
  // band is tracked as loaded, and a missing one fails the run instead of
  // corrupting silently — now lives in the referenced-present verification.
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp", "loaded.insert( bandIndex )" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp", "allReferencedPresent" );
  requireSourceOmits( "src/processing/providers/qgis_algorithms/algorithms/remote_sensing/band_math_algorithm.cpp", "(void)allReferencedPresent" );
}

TEST_CASE( "W4-47 raster preflight refuses unrepresentable inverse divisors", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/toolbox_raster_preflight.h", "reciprocal is" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/toolbox_raster_preflight.h", "!std::isfinite( inv ) || inv <= 0.0f" );
}

TEST_CASE( "W4-47 expression and buffer algorithms surface skipped or failed work", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_attribute_query.cpp", "Expression preparation error" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_attribute_query.cpp", "Evaluation error" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_buffer.cpp", "QgsProcessingParameterDistance" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_buffer.cpp", "noGeometryCount" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_buffer.cpp", "emptyBufferCount" );
}

TEST_CASE( "W4-47 vector difference preserves rows and detects GEOS failures", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_difference.cpp", "QgsGeometry::unaryUnion" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_difference.cpp", "Geometry-less input rows" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_difference.cpp", "Difference failed for feature" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_difference.cpp", "promoteNonPointTypesToMulti" );
}

TEST_CASE( "W4-47 location predicates fail closed and avoid map insertion", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_extract_by_location.cpp", "Spatial index returned an unknown intersect feature id" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_extract_by_location.cpp", "Location predicate evaluation failed" );
  requireSourceOmits( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_extract_by_location.cpp", "intersectGeometries[fid]" );
}

TEST_CASE( "W4-47 fix geometries does not export unrepairable geometry as fixed", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_fix_geometries.h", "failedCount" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_fix_geometries.h", "could not be repaired and were omitted" );
}

TEST_CASE( "W4-47 nearest neighbor measures geographic distances honestly", "[processing][w4-47]" )
{
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "QgsDistanceArea" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "distances and MAX_DISTANCE are measured in meters" );
  requireSourceContains( "src/processing/providers/qgis_algorithms/algorithms/vector/vector_nearest_neighbor.cpp", "refCentroids" );
}
