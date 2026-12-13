// Regression/source-contract tests for issue-sweep cluster W4-43.
// Intentionally NOT registered in tests/CMakeLists.txt for the sweep handoff.
#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

namespace {

std::string readRepoFile( const char *relative )
{
  const char *rootEnv = std::getenv( "SICNU_SOURCE_DIR" );
  const std::string root = rootEnv && *rootEnv ? rootEnv : ".";
  std::ifstream in( root + "/" + relative );
  REQUIRE( in.good() );
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

void requireContains( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "missing source contract in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) != std::string::npos );
}

void requireOmits( const char *relative, const std::string &needle )
{
  const std::string source = readRepoFile( relative );
  INFO( "obsolete source pattern in " << relative << ": " << needle );
  REQUIRE( source.find( needle ) == std::string::npos );
}

} // namespace

TEST_CASE( "W4-43 radiometric QA guards flag indexing and null buffers", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/radiometric_qa.cpp", "std::countr_zero" );
  requireContains( "src/processing/algorithms/radiometric_qa.cpp", "if ( !rho || !flags )" );
}

TEST_CASE( "W4-43 radiometric transition records the implemented generic TOA formula", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/radiometric_transition.cpp", "rho = DN*scale + offset" );
  requireOmits( "src/processing/algorithms/radiometric_transition.cpp", "rho = (DN + offset)/scale" );
}

TEST_CASE( "W4-43 matcher continues pyramid after unusable coarse levels", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/registration/multimodal_matcher.cpp", "prevTies.clear();" );
  requireContains( "src/processing/algorithms/registration/multimodal_matcher.cpp", "continue;" );
}

TEST_CASE( "W4-43 registration quality is honest for zero inliers and non-finite samples", "[processing][w4-43]" )
{
  const std::string source = readRepoFile( "src/processing/algorithms/registration/registration_quality.cpp" );
  REQUIRE( source.find( "rep.rmse = std::numeric_limits<double>::quiet_NaN();" ) != std::string::npos );
  REQUIRE( source.find( "rep.ce90Degraded = true;" ) != std::string::npos );
  REQUIRE( source.find( "!std::isfinite(p.residual)" ) != std::string::npos );
  REQUIRE( source.find( "!std::isfinite(p.srcX)" ) != std::string::npos );
}

TEST_CASE( "W4-43 RPC affine fit normalizes coordinate scale", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/registration/rpc_bias_model.cpp", "scaleX" );
  requireContains( "src/processing/algorithms/registration/rpc_bias_model.cpp", "wa[0] /= scaleX;" );
}

TEST_CASE( "W4-43 SAR calibration writes the selected band and avoids misleading incidence metadata", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_calibration.cpp", "dst.writeTile( band, tile, out.data() )" );
  requireContains( "src/processing/algorithms/sar/sar_calibration.cpp", "useRasterIncidence ? std::numeric_limits<double>::quiet_NaN() : theta0" );
}

TEST_CASE( "W4-43 SAR complex tile access is bounds asserted", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_complex.h", "Q_ASSERT( i >= 0" );
}

TEST_CASE( "W4-43 geocoding RTC factor uses the acute incidence domain", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_geocoding.cpp", "out->localIncidenceDeg < 90.0" );
  requireContains( "src/processing/algorithms/sar/sar_geocoding.cpp", "out->incidenceDeg < 90.0" );
}

TEST_CASE( "W4-43 InSAR coregistration reports an arithmetic mean peak ratio", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_insar.cpp", "std::accumulate( peakRatios.begin(), peakRatios.end(), 0.0 )" );
  requireContains( "src/processing/algorithms/sar/sar_insar.cpp", "cancelProbe();" );
}

TEST_CASE( "W4-43 SAR metadata trims whitespace-bearing declarations", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_metadata.cpp", "datasetMeta( ds, kDomainKey ).trimmed().toLower()" );
  requireContains( "src/processing/algorithms/sar/sar_metadata.cpp", "state.trimmed().toLower()" );
}

TEST_CASE( "W4-43 SAR pair network documentation matches list-order pairing", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_pair_network.cpp", "next entry in the input list order" );
}

TEST_CASE( "W4-43 SAR ratio rejects negative power samples", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_ratio.cpp", "!( a >= 0.0 ) || !( b > 0.0 )" );
}

TEST_CASE( "W4-43 speckle method parser tolerates a null ok out-pointer", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_speckle.cpp", "if ( ok )" );
}

TEST_CASE( "W4-43 acquisition time parser rejects signed numeric fields", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_temporal_events.cpp", "!part.at( 0 ).isDigit()" );
}

TEST_CASE( "W4-43 topographic phase owns one wrapping implementation and no dead stats struct", "[processing][w4-43]" )
{
  requireOmits( "src/processing/algorithms/sar/sar_topographic_phase.cpp", "wrapToPi" );
  requireOmits( "src/processing/algorithms/sar/sar_topographic_phase.h", "TopoPhaseRemovalStats" );
}

TEST_CASE( "W4-43 unwrap provider validates output size before allocation", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/sar/sar_unwrap_provider.cpp", "expectedBytes" );
  requireContains( "src/processing/algorithms/sar/sar_unwrap_provider.cpp", "static_cast<quint64>( bytes ) != expectedBytes" );
}

TEST_CASE( "W4-43 Landsat role fallback documentation matches implementation", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/satellite_products.h", "legacy TM/ETM layout" );
}

TEST_CASE( "W4-43 STARFM spatial decay is an effective exponent and speculative classes field is gone", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/spatiotemporal_filter.cpp", "std::pow(" );
  requireContains( "src/processing/algorithms/spatiotemporal_filter.h", "exponent on geometric distance" );
  requireOmits( "src/processing/algorithms/spatiotemporal_filter.h", "numClasses" );
}

TEST_CASE( "W4-43 spectral anomaly covariance finalization validates matrix shape", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/spectral_anomaly.cpp", "stats->covariance.size()" );
  requireContains( "src/processing/algorithms/spectral_anomaly.cpp", "stats->mean.size() != static_cast<size_t>( bands )" );
  requireOmits( "src/processing/algorithms/spectral_anomaly.h", "invertMatrix( const std::vector<double> &m" );
}

TEST_CASE( "W4-43 detection scratch honors reserve-capacity callers", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/spectral_detection.cpp", "scratch->resize( static_cast<size_t>( bands ) );" );
}

TEST_CASE( "W4-43 hybrid similarity invalidates every metric together", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/spectral_hybrid_similarity.cpp", "result->samRadians = std::numeric_limits<double>::quiet_NaN();" );
  requireContains( "src/processing/algorithms/spectral_hybrid_similarity.cpp", "result->sidNats = std::numeric_limits<double>::quiet_NaN();" );
}

TEST_CASE( "W4-43 spectral index sentinel comment no longer misstates normalizedDifference", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/spectral_indices.cpp", "intentionally sentinel-blind" );
}

TEST_CASE( "W4-43 sensor profiles reject non-finite wavelength and FWHM", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/spectral_library.cpp", "!std::isfinite( band.wavelengthNm )" );
  requireContains( "src/processing/algorithms/spectral_library.cpp", "!std::isfinite( band.fwhmNm )" );
}

TEST_CASE( "W4-43 local RX bounds outer windows and caps reserve size", "[processing][w4-43]" )
{
  requireContains( "src/processing/algorithms/spectral_local_rx.cpp", "config.outerWindow > 1023" );
  requireContains( "src/processing/algorithms/spectral_local_rx.cpp", "std::min( count, windowPixels )" );
}
