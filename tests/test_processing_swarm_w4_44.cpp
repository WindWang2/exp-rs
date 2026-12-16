// tests/test_processing_swarm_w4_44.cpp — regression anchors for the W4-44
// processing-algorithms issue sweep. This file is deliberately not registered
// in tests/CMakeLists.txt by the sweep worker; integration is owned by the
// coordinating lane.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QFile>
#include <QString>
#include <QStringList>

#include <json/json.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <vector>

#include "processing/algorithms/spectral_spatial_fusion.h"
#include "processing/algorithms/terrain_analysis.h"
#include "processing/algorithms/temporal/spatiotemporal_contracts.h"
#include "processing/algorithms/temporal/temporal_collection.h"
#include "processing/algorithms/temporal_smoothing.h"
#include "processing/algorithms/temporal/temporal_stac_adapter.h"
#include "processing/algorithms/trend_analysis.h"

namespace
{

QString repoSource( const char *relative )
{
  QFile file( QString::fromLatin1( CMAKE_SOURCE_DIR ) + QLatin1Char( '/' ) +
              QString::fromLatin1( relative ) );
  if ( !file.open( QIODevice::ReadOnly | QIODevice::Text ) )
    return {};
  return QString::fromUtf8( file.readAll() );
}

void requireSourceContract( const char *path, std::initializer_list<const char *> needles )
{
  const QString text = repoSource( path );
  REQUIRE_FALSE( text.isEmpty() );
  for ( const char *needle : needles )
    REQUIRE( text.contains( QString::fromUtf8( needle ) ) );
}

sicnu::temporal::StacItem stacItem( const char *id, const char *datetime )
{
  sicnu::temporal::StacItem item;
  item.id = QString::fromLatin1( id );
  item.datetime = QString::fromLatin1( datetime );
  item.rasterHref = QStringLiteral( "memory.tif" );
  return item;
}

} // namespace

TEST_CASE( "W4-44 spatial fusion never lets a mask rehabilitate non-finite scores", "[w4-44][processing]" )
{
  // Width 2 / radius 1: the right pixel is mask-valid but NaN. Before the
  // fix the mask XOR logic treated it as valid and leaked NaN weight into the
  // neighbourhood.
  const float scores[2] = { 0.5f, std::numeric_limits<float>::quiet_NaN() };
  const std::uint8_t valid[2] = { 1, 1 };
  SpectralSpatialFusion::Config config;
  config.radius = 1;
  config.sigmaRange = 1.0;
  config.beta = 0.5;
  SpectralSpatialFusion::Result result;
  QString error;
  REQUIRE( SpectralSpatialFusion::fuseScores( scores, valid, 2, 1, config, &result, &error ) );
  REQUIRE( result.covered[0] == 1 );
  REQUIRE( result.neighborCount[0] == 1 );
  REQUIRE( std::isfinite( result.fused[0] ) );
  REQUIRE( result.covered[1] == 0 );
  REQUIRE( result.neighborCount[1] == 0 );
  REQUIRE( !std::isfinite( result.fused[1] ) );
}

TEST_CASE( "W4-44 d16 Whittaker insufficient/singular fits keep the input length", "[w4-44][processing]" )
{
  using sicnu::temporal::d16::whittakerSmooth;
  const std::vector<float> oneFinite = { std::numeric_limits<float>::quiet_NaN(), 0.7f,
                                         std::numeric_limits<float>::quiet_NaN() };
  const std::vector<float> out = whittakerSmooth( oneFinite, {}, 10.0, 2 );
  REQUIRE( out.size() == oneFinite.size() );
  for ( const float v : out )
    REQUIRE( !std::isfinite( v ) );
}

TEST_CASE( "W4-44 Mann-Kendall duplicate-time-only series publishes all NaN statistics", "[w4-44][processing]" )
{
  const std::vector<float> y = { 1.0f, 2.0f, 3.0f };
  const std::vector<double> t = { 5.0, 5.0, 5.0 };
  const sicnu::temporal::MannKendallResult r = sicnu::temporal::TrendAnalyzer::computeMannKendall( y, t );
  REQUIRE_FALSE( r.valid );
  REQUIRE( r.sampleCount == 3 );
  REQUIRE( !std::isfinite( r.senSlope ) );
  REQUIRE( !std::isfinite( r.intercept ) );
  REQUIRE( !std::isfinite( r.tau ) );
  REQUIRE( !std::isfinite( r.tauVariance ) );
  REQUIRE( !std::isfinite( r.zScore ) );
  REQUIRE( !std::isfinite( r.pValue ) );
}

TEST_CASE( "W4-44 modality inference prefers measurement clues over platform names", "[w4-44][processing]" )
{
  using sicnu::temporal::Modality;
  using sicnu::temporal::inferModalityFromClues;
  REQUIRE( inferModalityFromClues( QStringLiteral( "ALOS" ), QString(), QString(),
                                   QStringList{ QStringLiteral( "red" ) } ) == Modality::Optical );
  REQUIRE( inferModalityFromClues( QStringLiteral( "Tandem-X" ), QString(), QString(),
                                   QStringList{ QStringLiteral( "elevation" ) } ) == Modality::Dem );
  REQUIRE( inferModalityFromClues( QStringLiteral( "Tandem-X" ), QString(), QString(), QStringList() ) == Modality::Sar );
}

TEST_CASE( "W4-44 inline temporal scene fields are strict integers", "[w4-44][processing]" )
{
  Json::Value scene( Json::objectValue );
  scene["path"] = "scene.tif";
  scene["time"] = "2024-01-02";
  scene["quality_band"] = 2.5;
  sicnu::temporal::TemporalSceneRef out;
  QString error;
  REQUIRE_FALSE( sicnu::temporal::TemporalSceneRef::parseInline( scene, 0, &out, &error, false ) );
  REQUIRE( error.contains( QStringLiteral( "quality_band" ) ) );

  scene["quality_band"] = 2;
  scene["mask_band"] = true;
  error.clear();
  REQUIRE_FALSE( sicnu::temporal::TemporalSceneRef::parseInline( scene, 0, &out, &error, false ) );
  REQUIRE( error.contains( QStringLiteral( "mask_band" ) ) );
}

TEST_CASE( "W4-44 STAC date filtering is half-open at expanded day ends and sorts date-only items", "[w4-44][processing]" )
{
  using sicnu::temporal::StacItem;
  using sicnu::temporal::filterStacItems;
  QVector<StacItem> items;
  items.push_back( stacItem( "jan3", "2024-01-03T00:00:00Z" ) );
  items.push_back( stacItem( "date-only", "2024-01-02" ) );
  items.push_back( stacItem( "jan2", "2024-01-02T12:00:00Z" ) );
  QStringList warnings;
  const QVector<StacItem> range = filterStacItems( items, QString(), QStringLiteral( "2024-01-01/2024-01-02" ),
                                                   0, QString(), &warnings );
  REQUIRE( range.size() == 2 );
  REQUIRE( range[0].id == QStringLiteral( "date-only" ) );
  REQUIRE( range[1].id == QStringLiteral( "jan2" ) );

  const QVector<StacItem> oneDay = filterStacItems( items, QString(), QStringLiteral( "2024-01-02" ),
                                                    0, QString(), &warnings );
  REQUIRE( oneDay.size() == 2 );

  const QVector<StacItem> instant = filterStacItems( items, QString(), QStringLiteral( "2024-01-02T12:00:00Z" ),
                                                     0, QString(), &warnings );
  REQUIRE( instant.size() == 1 );
  REQUIRE( instant[0].id == QStringLiteral( "jan2" ) );
}

TEST_CASE( "W4-44 multidirectional hillshade validity is independent of nodata value zero", "[w4-44][processing]" )
{
  // A steep east-west plane produces zero illumination for some directions at
  // sun elevation 45°. With nodata = 0 those legitimate shadow values must not
  // be confused with missing evidence.
  float dem[9];
  for ( int r = 0; r < 3; ++r )
    for ( int c = 0; c < 3; ++c )
      dem[r * 3 + c] = static_cast<float>( c * 100 );
  float out[9] = {};
  REQUIRE( TerrainAnalysis::hillshadeMultidirectional( dem, out, 3, 3, 1.0f, 1.0f, 0.0f, 45.0f ) );
  REQUIRE( out[4] != 0.0f );
  REQUIRE( std::isfinite( out[4] ) );
}

TEST_CASE( "W4-44 spectral production hardening anchors", "[w4-44][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/spectral_sparse_unmixing.h",
    { "operator infinity-norm upper bound on lambda_max(G)" } );
  requireSourceContract( "src/processing/algorithms/spectral_table.cpp",
    { "createdAtMs: must be a finite non-negative integer milliseconds value",
      "digest: missing (digest-verified payload required)", "file.flush()" } );
  requireSourceContract( "src/processing/algorithms/spectral_tcimf.cpp",
    { "target spectrum is the zero spectrum", "targetNorm2" } );
  requireSourceContract( "src/processing/algorithms/spectral_unmixing.cpp",
    { "blockingMember", "no numerical progress — fail closed" } );
  requireSourceContract( "src/processing/algorithms/spectral_wavelength.h",
    { "optional per-band FWHM (value, units) pairs" } );
}

TEST_CASE( "W4-44 SAR headers state the implemented contracts", "[w4-44][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/sar/sar_insar.h",
    { "Returns the filtered phase", "best-quality already-visited neighbor" } );
  requireSourceContract( "src/processing/algorithms/sar/sar_coregistration.h",
    { "zero-initialized", "peakRatio = 0.0" } );
  requireSourceContract( "src/processing/algorithms/sar/sar_geocoding.h",
    { "no zero-Doppler", "state interpolation fails", "line-of-sight vector degenerates" } );
  requireSourceContract( "src/processing/algorithms/sar/sar_network_inversion.h",
    { "reference anchor (t0, 0)", "master = the later epoch" } );
}

TEST_CASE( "W4-44 temporal production hardening anchors", "[w4-44][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/temporal/temporal_change.cpp",
    { "harmonicsClamped = std::clamp( harmonics, 1, 3 )" } );
  requireSourceContract( "src/processing/algorithms/temporal/temporal_collection.cpp",
    { "strictIntIfFits", "scene-specific declarations win over global defaults",
      "'duplicate_policy' must be keep_all or reject", "jsonWriteStatus" } );
  requireSourceContract( "src/processing/algorithms/temporal/temporal_fit.h",
    { "Tolerance-grade (documented 1e-4)" } );
  requireSourceContract( "src/processing/algorithms/temporal/temporal_preflight.cpp",
    { "datasetMetadataItem( ds, SatelliteProducts::kRadiometricStateKey )",
      "non-zero = masked, zero = valid" } );
  requireSourceContract( "src/processing/algorithms/temporal/temporal_region_table.cpp",
    { "polygon needs at least 3 vertices", "i < regionInsideCounts.size()" } );
  requireSourceContract( "src/processing/algorithms/temporal/temporal_selection.cpp",
    { "fittedValidCount", "scoreFromRss( fit.rss, fit.validCount" } );
  requireSourceContract( "src/processing/algorithms/temporal/temporal_stream.cpp",
    { "1u << 0", "never zero, which would mean \"no QA flags\"" } );
}

TEST_CASE( "W4-44 terrain/topographic production hardening anchors", "[w4-44][processing][source-contract]" )
{
  requireSourceContract( "src/processing/algorithms/terrain_flow.cpp",
    { "validate before mutating labels" } );
  requireSourceContract( "src/processing/algorithms/topographic_correction.cpp",
    { "catastrophic cancellation is possible" } );
}
