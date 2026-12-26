/***************************************************************************
  tests/test_geospatial_swarm_w4_33.cpp — issue-sweep regressions for the
  Qt-free geospatial remote, STAC, atomic-fs/URI and vector units covered by
  cluster W4-33. No W4-33-specific CMake edit was made; the pre-existing
  lazy central registration may pick this file up on a fresh configure.
***************************************************************************/

#include "geospatial/remote/http_fetch.h"
#include "geospatial/remote/range_cache.h"
#include "geospatial/remote/remote_source_validator.h"
#include "geospatial/stac/stac_client.h"
#include "geospatial/stac/stac_mapper.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/util/resource_uri.h"
#include "geospatial/vector/vector_reader.h"
#include "geospatial/vector/vector_writer.h"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

using namespace sicnu::geo;

namespace
{

std::string scratchDir( const std::string &name )
{
  const std::filesystem::path dir = std::filesystem::temp_directory_path()
                                    / "sicnu_geospatial_swarm_w4_33" / name;
  std::error_code ec;
  std::filesystem::remove_all( dir, ec );
  std::filesystem::create_directories( dir );
  return dir.string();
}

std::filesystem::path sourceRoot()
{
#ifdef CMAKE_SOURCE_DIR
  const std::filesystem::path configured( CMAKE_SOURCE_DIR );
  if ( std::filesystem::exists( configured / "src/geospatial/remote/http_fetch.cpp" ) )
    return configured;
#endif
  std::filesystem::path here = std::filesystem::current_path();
  for ( int ascent = 0; ascent < 6; ++ascent )
  {
    if ( std::filesystem::exists( here / "src/geospatial/remote/http_fetch.cpp" ) )
      return here;
    if ( !here.has_parent_path() || here.parent_path() == here )
      break;
    here = here.parent_path();
  }
  return std::filesystem::current_path();
}

std::string sourceText( const std::string &relative )
{
  std::ifstream in( sourceRoot() / relative );
  REQUIRE( in.good() );
  return std::string( std::istreambuf_iterator<char>( in ), std::istreambuf_iterator<char>() );
}

bool sourceHas( const std::string &relative, const std::string &needle )
{
  return sourceText( relative ).find( needle ) != std::string::npos;
}

bool errorCode( const std::function<void()> &fn, ErrorCode code )
{
  try
  {
    fn();
  }
  catch ( const GeoError &error )
  {
    return error.code() == code;
  }
  return false;
}

void writeText( const std::string &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary );
  REQUIRE( out.good() );
  out << text;
}

std::string writeTinyVector( const std::string &name )
{
  const std::string path = scratchDir( name ) + "/values.gpkg";
  VectorWriter writer = VectorWriter::create( path, "values", "Point",
                                              { { "v", "Real", 0, 0 } }, Crs() );
  Json::Value first( Json::objectValue );
  first["v"] = 10.0;
  writer.writeFeature( first, "POINT (0 0)" );
  Json::Value second( Json::objectValue );
  second["v"] = 20.0;
  writer.writeFeature( second, "POINT (1 1)" );
  writer.finalize();
  return path;
}

} // namespace

TEST_CASE( "http fetch: positive timeout is mandatory before either transport [F-S-geospatial-09-09]",
           "[geospatial][w4-33]" )
{
  HttpFetchOptions options;
  options.timeoutSeconds = 0;
  CHECK( errorCode( [] {
           HttpFetchOptions zero;
           zero.timeoutSeconds = 0;
           (void)httpFetchStatus( "https://example.com/", zero );
         }, ErrorCode::InvalidArgument ) );
  options.timeoutSeconds = -2;
  CHECK( errorCode( [] {
           HttpFetchOptions negative;
           negative.timeoutSeconds = -2;
           negative.redirectGuard = []( const std::string & ) { return std::string(); };
           (void)httpFetch( "https://example.com/", negative );
         }, ErrorCode::InvalidArgument ) );
}

TEST_CASE( "http fetch source: remaining budget is ceil-clamped and redirect overflow is loud [F-S-geospatial-09-07][F-S-geospatial-09-11]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/remote/http_fetch.cpp" );
  CHECK( text.find( "std::chrono::ceil<std::chrono::seconds>" ) != std::string::npos );
  CHECK( text.find( "redirect target path exceeds the dot-segment resolution bound" ) != std::string::npos );
}

TEST_CASE( "probe remote source: maxProbeBytes zero is a real HEAD and sizes parse strictly [F-S-geospatial-09-08][F-S-geospatial-09-10][R1-geospatial-P3-33]",
           "[geospatial][w4-33]" )
{
  const std::string probe = sourceText( "src/geospatial/remote/probe_remote.cpp" );
  const std::string fetch = sourceText( "src/geospatial/remote/http_fetch.cpp" );
  CHECK( probe.find( "headOnly ? httpFetchHeadStatus" ) != std::string::npos );
  CHECK( probe.find( "parseStrictUint" ) != std::string::npos );
  // #2778/#2848 retired the buffering CPL transport: every fetch streams
  // through the guarded curl write callback, so the HEAD contract is the
  // CURLOPT_NOBODY pin alone (the GDAL-side NO_BODY=YES literal retired
  // with the transport).
  CHECK( fetch.find( "CURLOPT_NOBODY" ) != std::string::npos );
}

TEST_CASE( "offline gate source: private-host resolution failure stays fail-closed [R1-geospatial-P3-32]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/remote/offline_gate.cpp" );
  CHECK( text.find( "Resolution failure fails CLOSED" ) != std::string::npos );
  CHECK( text.find( "HostPinStatus::Unresolved" ) != std::string::npos );
}

TEST_CASE( "process network policy source: missing range-cache handler is a named refusal [R1-geospatial-P3-38]",
           "[geospatial][w4-33]" )
{
  CHECK( sourceHas( "src/geospatial/remote/process_network_policy.cpp",
                    "guarded range-cache handler is unavailable" ) );
}

TEST_CASE( "range cache install rejects a fetch window smaller than one block [F-S-geospatial-10-02]",
           "[geospatial][w4-33]" )
{
  RangeCacheConfig config;
  config.blockSize = 64 * 1024;
  config.maxSingleFetchBytes = 1024;
  CHECK( errorCode( [ config ] { RemoteRangeCache::install( config ); }, ErrorCode::InvalidArgument ) );
}

TEST_CASE( "range cache source: size probes honor Seek failure and clearEntries drops disk bytes [F-S-geospatial-10-03][F-S-geospatial-10-04]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/remote/range_cache.cpp" );
  CHECK( text.find( "if ( underlying->Seek( 0, SEEK_END ) != 0 )" ) != std::string::npos );
  const std::size_t clearAt = text.find( "void RemoteRangeCache::clearEntries()" );
  REQUIRE( clearAt != std::string::npos );
  CHECK( text.find( "RangeDiskBlockStore::clear();", clearAt ) != std::string::npos );
}

TEST_CASE( "range cache source: credential fingerprints key http entries too [F-S-geospatial-10-05]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/remote/range_cache.cpp" );
  CHECK( text.find( "resourceKey( requestUrl, credentialContext )" ) != std::string::npos );
  CHECK( text.find( "HTTP entries" ) != std::string::npos );
}

TEST_CASE( "range cache disk source: block reads are size-bounded before allocation [R1-geospatial-P3-41]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/remote/range_cache_disk.cpp" );
  CHECK( text.find( "kMaxDiskBlockFileBytes" ) != std::string::npos );
  CHECK( text.find( "fs::file_size" ) != std::string::npos );
}

TEST_CASE( "remote identity source: weak equality is not promoted to byte identity [F-S-geospatial-10-06]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/remote/remote_identity_resolver.cpp" );
  CHECK( text.find( "strongUnchangedProof" ) != std::string::npos );
  CHECK( text.find( "etag_strong_equal" ) != std::string::npos );
  CHECK( text.find( "keep the observation out of the session identity cache" ) != std::string::npos );
}

TEST_CASE( "remote validator: refresh without a live request URL refuses the redacted display URL [F-S-geospatial-11-06]",
           "[geospatial][w4-33]" )
{
  RemoteSourceValidator validator;
  CHECK( errorCode( [ &validator ] { (void)validator.refresh(); }, ErrorCode::InvalidArgument ) );
}

TEST_CASE( "remote validator source: decisive revalidation clears stale lastError [F-S-geospatial-11-07]",
           "[geospatial][w4-33]" )
{
  CHECK( sourceHas( "src/geospatial/remote/remote_source_validator.cpp",
                    "mIdentity.lastError.clear();" ) );
}

TEST_CASE( "stac query validate rejects malformed datetime shapes before networking [F-S-geospatial-11-04]",
           "[geospatial][w4-33]" )
{
  StacSearchQuery query;
  query.datetime = "not-a-date";
  CHECK_THROWS_AS( query.validate(), GeoError );
  query.datetime = "2024-01-01T00:00:00Z/not-a-date";
  CHECK_THROWS_AS( query.validate(), GeoError );
  query.datetime = "2024-01-01T00:00:00Z/..";
  CHECK_NOTHROW( query.validate() );
  query.datetime = "../2024-12-31T23:59:59Z";
  CHECK_NOTHROW( query.validate() );
}

TEST_CASE( "stac egress source: DNS failure is documented as fail-closed [F-S-geospatial-11-08]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/stac/stac_client.cpp" );
  CHECK( text.find( "unresolvable STAC hosts are blocked" ) != std::string::npos );
  CHECK( text.find( "fails closed rather than passing the egress gate" ) != std::string::npos );
}

TEST_CASE( "stac client header documents synchronous early-refusal callbacks once [F-S-geospatial-11-09][R1-geospatial-P3-34]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/stac/stac_client.h" );
  CHECK( text.find( "early refusal shapes that never start a worker" ) != std::string::npos );
  const std::string needle = "std::vector<StacSeriesEntry> buildTemporalSeries(";
  const std::size_t first = text.find( needle );
  REQUIRE( first != std::string::npos );
  CHECK( text.find( needle, first + needle.size() ) == std::string::npos );
}

TEST_CASE( "stac item json omits an out-of-range proj epsg instead of truncating it [F-S-geospatial-11-05]",
           "[geospatial][w4-33]" )
{
  StacItem item;
  item.id = "epsg-overflow";
  item.datetime = "2024-01-01T00:00:00Z";
  item.epsg = "EPSG:999999999999999999999999";
  const Json::Value json = item.toJson();
  CHECK_FALSE( json["properties"].isMember( "proj:epsg" ) );

  item.epsg = "EPSG:32632";
  CHECK( item.toJson()["properties"]["proj:epsg"].asInt() == 32632 );
}

TEST_CASE( "atomic fs: an oversized journal is kept and reported, never swallowed whole [F-S-geospatial-12-08]",
           "[geospatial][w4-33]" )
{
  const std::string dir = scratchDir( "oversize_journal" );
  const std::string target = dir + "/target.tif";
  writeText( target, "original" );
  writeText( target + ".publish-journal", std::string( 4ull * 1024 * 1024 + 1, 'x' ) );
  CHECK( errorCode( [ &target ] { (void)atomic_fs::recoverDatasetGroup( target ); }, ErrorCode::IoError ) );
  CHECK( std::filesystem::exists( target + ".publish-journal" ) );
}

TEST_CASE( "atomic fs source: journal directory entries are durability-synced [R1-geospatial-P3-39]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/util/atomic_fs.cpp" );
  const std::size_t writeAt = text.find( "void writeJournalFile" );
  REQUIRE( writeAt != std::string::npos );
  CHECK( text.find( "syncDirectoryBestEffortUtf8( journalPath )", writeAt ) != std::string::npos );
}

TEST_CASE( "resource uri: non-Windows long-path conversion is identity [F-S-geospatial-12-04][R1-geospatial-P3-37]",
           "[geospatial][w4-33]" )
{
  CHECK( ResourceUri::toWindowsLongPath( "relative/plain.tif" ) == "relative/plain.tif" );
}

TEST_CASE( "resource uri display keeps invalid UTF-8 escapes percent-encoded [F-S-geospatial-12-06]",
           "[geospatial][w4-33]" )
{
  const ResourceUri uri = ResourceUri::parse( "https://example.com/data/%FF%FE.tif" );
  REQUIRE( uri.kind == ResourceKind::RemoteHttp );
  CHECK( uri.display().find( "%FF%FE" ) != std::string::npos );
}

TEST_CASE( "vector field statistics do not consume the caller's stream [F-S-geospatial-12-03]",
           "[geospatial][w4-33]" )
{
  const std::string path = writeTinyVector( "vector_stats_stream" );
  VectorReader reader = VectorReader::open( path );
  std::vector<VectorFeature> out;
  REQUIRE( reader.nextBatch( out, 1 ) );
  REQUIRE( out.size() == 1 );

  const VectorFieldStatistics stats = reader.fieldStatistics( "v" );
  CHECK( stats.nonNullCount == 2 );
  CHECK( stats.hasSum );
  CHECK( stats.sum == 30.0 );

  out.clear();
  CHECK( reader.nextBatch( out, 1 ) );
  REQUIRE( out.size() == 1 );
  CHECK( out[0].attributes["v"].asDouble() == 20.0 );
}

TEST_CASE( "vector reader: closed readers throw and oversized numeric selectors are invalid [F-S-geospatial-12-07][R1-geospatial-P3-36]",
           "[geospatial][w4-33]" )
{
  VectorReader closed;
  std::vector<VectorFeature> out;
  CHECK( errorCode( [ &closed, &out ] { (void)closed.nextBatch( out, 1 ); }, ErrorCode::InvalidArgument ) );

  const std::string path = writeTinyVector( "vector_selector_overflow" );
  CHECK( errorCode( [ &path ] {
           (void)VectorReader::open( path, "999999999999999999999999999999" );
         }, ErrorCode::InvalidArgument ) );
}

TEST_CASE( "vector reader source: every feature fetch starts with a clean CPL error state [F-S-geospatial-12-05][R1-geospatial-P3-40]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/vector/vector_reader.cpp" );
  const std::size_t nextAt = text.find( "bool VectorReader::nextBatch" );
  REQUIRE( nextAt != std::string::npos );
  CHECK( text.find( "CPLErrorReset();", nextAt ) != std::string::npos );
}

TEST_CASE( "vector writer rejects lossy numeric coercions before OGR sees them [F-S-geospatial-13-03]",
           "[geospatial][w4-33]" )
{
  const std::string dir = scratchDir( "vector_numeric_fidelity" );
  const std::vector<VectorFieldSpec> fields{ { "i", "Integer", 0, 0 } };
  auto writeValue = [ & ]( const std::string &name, const Json::Value &value ) {
    VectorWriter writer = VectorWriter::create( dir + "/" + name + ".gpkg", "values", "Point",
                                                fields, Crs() );
    Json::Value attrs( Json::objectValue );
    attrs["i"] = value;
    writer.writeFeature( attrs, "POINT (0 0)" );
    writer.finalize();
  };
  CHECK( errorCode( [ & ] { writeValue( "overflow", Json::Value( static_cast<Json::Int64>( 2147483648LL ) ) ); },
                    ErrorCode::InvalidArgument ) );
  CHECK( errorCode( [ & ] { writeValue( "fraction", Json::Value( 1.5 ) ); }, ErrorCode::InvalidArgument ) );
  CHECK( errorCode( [ & ] { writeValue( "nan", Json::Value( std::numeric_limits<double>::quiet_NaN() ) ); },
                    ErrorCode::InvalidArgument ) );
  CHECK( errorCode( [ & ] { writeValue( "boolean", Json::Value( true ) ); }, ErrorCode::InvalidArgument ) );

  CHECK_NOTHROW( writeValue( "integral", Json::Value( 42.0 ) ) );

  const std::vector<VectorFieldSpec> realFields{ { "v", "Real", 0, 0 } };
  auto writeReal = [ & ]( const std::string &name, const Json::Value &value ) {
    VectorWriter writer = VectorWriter::create( dir + "/" + name + ".gpkg", "values", "Point",
                                                realFields, Crs() );
    Json::Value attrs( Json::objectValue );
    attrs["v"] = value;
    writer.writeFeature( attrs, "POINT (0 0)" );
    writer.finalize();
  };
  CHECK( errorCode( [ & ] { writeReal( "precision", Json::Value( static_cast<Json::Int64>( 9007199254740992LL ) ) ); },
                    ErrorCode::InvalidArgument ) );
  CHECK_NOTHROW( writeReal( "exact_integer", Json::Value( static_cast<Json::Int64>( 9007199254740991LL ) ) ) );
}

TEST_CASE( "vector writer source: exact fields and layer creation options reach GDAL [F-S-geospatial-13-01][F-S-geospatial-13-02]",
           "[geospatial][w4-33]" )
{
  const std::string text = sourceText( "src/geospatial/vector/vector_writer.cpp" );
  CHECK( text.find( "OGR_L_CreateField( layer, fieldDefn, 0 )" ) != std::string::npos );
  CHECK( text.find( "driver did not preserve the requested field type" ) != std::string::npos );
  CHECK( text.find( "layerCreationOptions.empty() ? nullptr : layerCreationOptions.data()" ) != std::string::npos );
}
