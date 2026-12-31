// tests/test_processing_swarm_w4_42.cpp — source-contract regression anchors
// for the W4-42 processing-algorithms issue sweep. This file is deliberately
// not registered in tests/CMakeLists.txt by the sweep worker; integration is
// owned by the coordinating lane.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QString>

#include <initializer_list>

namespace
{

QString repoSource( const char *relative )
{
  QFile file( QString::fromLatin1( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' ) + QString::fromLatin1( relative ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
    REQUIRE( text.contains( QString::fromLatin1( needle ) ) );
}

} // namespace

TEST_CASE( "W4-42 atmospheric calibration rejects unknown methods", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/atmospheric_correction.cpp",
    { "method != Method::DnToRadiance", "Method::Dos1", "Method::Dos2" } );
  requireSourceContract( "src/operators/algorithms/atmospheric_correction.h",
    { "Negative values are clamped to 0" } );
}

TEST_CASE( "W4-42 band math lexer is ASCII-safe and register overflow is rejected", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/operators/algorithms/band_math_ast.h",
    { "isAsciiDigit", "isAsciiAlpha", "isAsciiSpace", "registerOverflow" } );
  requireSourceContract( "src/processing/algorithms/band_math_simd.cpp",
    { "registerOverflow", "ptrdiff_t" } );
}

TEST_CASE( "W4-42 breakpoint detection propagates invalid time and tests all candidates", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/breakpoint_detection.cpp",
    { "std::isfinite( y[i] ) && std::isfinite( tDays[i] )", "best.ok", "statistically supported" } );
}

TEST_CASE( "W4-42 fusion quality aggregates valid bands and writes JSON-safe nulls", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/fusion_quality_report.cpp",
    { "rmseSqSum", "validStatsBands", "jsonNumber", "flush" } );
}

TEST_CASE( "W4-42 geometric transforms expose real conditioning", "[w4-42][processing][source-contract]" )
{
  // EN-01-F02 (PR #3005): the similarity/rigid solve reported the source
  // second-moment eigen-ratio as its condition number, so the model gate
  // (conditionNumber > 1e14) rejected exactly the collinear transects
  // those models fit exactly. The shipped contract: the similarity/rigid
  // rung reports a neutral 1 (point degeneracy is refused at the
  // t <= 1e-300 guard instead) and the REAL conditioning lives in the
  // affine ladder's own normal-equation solves.
  requireSourceContract( "src/processing/algorithms/geometric_transform.cpp",
    { "result.conditionNumber = 1.0;", "result.conditionNumber = std::max(kappa, kappaY);" } );
  // Two-sided (EN-01-F02): both needles above also exist in the pre-fix
  // source (the Translation rung), so a verbatim revert would leave them
  // green. The retired eigen-ratio conditioning — this case's original
  // needles — is pinned as absent, and the neutral 1 must appear on both
  // the similarity and the Translation rung (review 1-2).
  const QString text = repoSource( "src/processing/algorithms/geometric_transform.cpp" );
  REQUIRE_FALSE( text.isEmpty() );
  CHECK_FALSE( text.contains( QString::fromLatin1( "lambdaMax / lambdaMin" ) ) );
  CHECK_FALSE( text.contains( QString::fromLatin1( "centered source second moments" ) ) );
  CHECK( text.count( QString::fromLatin1( "result.conditionNumber = 1.0;" ) ) >= 2 );
}

TEST_CASE( "W4-42 GCP triangulation cavity edges are counted not pairwise scanned", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/gcp_manager.cpp",
    { "edgeUse", "std::minmax(e.first, e.second)" } );
}

TEST_CASE( "W4-42 enhancement kernels use wide indexing and cross-tile noise pairs", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/image_enhancement.cpp",
    { "centerIndex", "noiseWidth", "bw + 1" } );
  requireSourceContract( "src/processing/algorithms/image_enhancement_streaming.cpp",
    { "pctClamped", "std::clamp( pct, 0.0f, 50.0f )" } );
}

TEST_CASE( "W4-42 fusion paths refuse empty scenes and use the pan joint-valid PCA set", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/image_fusion.cpp",
    { "hpfValidPixels", "HPF fusion found no pixel valid", "panBand[i] != nodata" } );
}

TEST_CASE( "W4-42 mosaic contracts are bounded, mutable for OGR, and neutral without evidence", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/mosaic_blend.cpp",
    { "maxLevels", "levels > maxLevels" } );
  requireSourceContract( "src/processing/algorithms/mosaic_plan.cpp",
    { "cornersX", "double xs[4]", "ct->Transform( 4, xs, ys )" } );
  requireSourceContract( "src/processing/algorithms/mosaic_quality.cpp",
    { "result.score = 0.5" } );
  requireSourceContract( "src/operators/algorithms/mosaic_balancing.h",
    { "naming every", "scene is rejected rather than silently keeping identity" } );
}

TEST_CASE( "W4-42 pansharpening statistics exclude non-finite samples", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/pansharpening.cpp",
    { "one NaN/Inf pixel must not poison", "quiet_NaN", "n > 1 ? cov" } );
}

TEST_CASE( "W4-42 phenology seasons split at deepest valleys", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/phenology_metrics.cpp",
    { "deepest valley left", "leftValley", "rightValley" } );
}

TEST_CASE( "W4-42 linalg histogram and calibration edge cases fail closed", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/primitives/dense_linalg.cpp",
    { "m.size() != static_cast<size_t>( n ) * n" } );
  requireSourceContract( "src/processing/algorithms/primitives/raster_histogram.cpp",
    { "nearestRankPosition" } );
  requireSourceContract( "src/processing/algorithms/primitives/percentile.h",
    { "nearestRankPosition", "8.0 * std::numeric_limits<double>::epsilon()" } );
  requireSourceContract( "src/processing/algorithms/radiometric_calibration.cpp",
    { "gOk && bOk", "rmOk && raOk", "std::log1p", "!std::isfinite( k1 )" } );
}

TEST_CASE( "W4-42 GLCM and kmeans maintainability anchors", "[w4-42][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/glcm_texture.cpp",
    { "windowSide" } );
  requireSourceContract( "src/processing/algorithms/glcm_texture.h",
    { "separate streaming implementation" } );
  requireSourceContract( "src/processing/algorithms/classifier_engine.cpp",
    { "nearestDist", "O(k^2 n d)" } );
}
