// tests/test_contract_rulings_w1_geo.cpp — ADR 0224 behavior contracts for
// the geospatial-layer rulings:
//   EN-16-P3-10  cog_remote open-phase network classification ("unreachable")
//   EN-17-F07    virtual cube keeps authority-less WKT (semantic comparison)
//   EN-17-F08    multidim descriptor round-trip fidelity + masked export
//   EN-18-F04    range cache latched-size superseded-generation refusal
//   cn_products  band alias layer (local numbering → official bands)
//
// Each TEST_CASE pins ONE reading of the ledger entry; an implementation
// switched to the OTHER reading fails the case (mutation check recorded in
// .planning/product-contract-rulings-202612/EVIDENCE.md).
#include <catch2/catch_test_macros.hpp>

#include "geospatial/cog/cog_presets.h"
#include "geospatial/cog/cog_remote.h"
#include "geospatial/convert/raster_convert.h"
#include "geospatial/fabric/virtual_cube.h"
#include "geospatial/multidim/multidim_cube.h"
#include "geospatial/products/cn_product_metadata.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/remote/range_cache.h"
#include "support/http_range_server.h"
#include "support/offline_probe.h"

#include <cpl_conv.h>
#include <gdal.h>
#include <json/json.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace sicnu::geo;
using sicnu::geo::testsupport::HttpRangeServer;
using sicnu::geo::testsupport::ServerBehavior;

// ADR 0146: never die by timeout when the loopback transport is missing —
// report `sicnu-skip: <reason>` + exit 77 instead.
SICNU_OFFLINE_GUARD()

namespace
{

std::string scratchDir( const char *name )
{
  const std::filesystem::path dir =
    std::filesystem::temp_directory_path() / "sicnu_contract_rulings_geo" / name;
  std::error_code ec;
  std::filesystem::remove_all( dir, ec );
  std::filesystem::create_directories( dir );
  return dir.string();
}

std::vector<unsigned char> fileBytes( const std::string &path )
{
  std::ifstream in( path, std::ios::binary );
  return std::vector<unsigned char>( ( std::istreambuf_iterator<char>( in ) ),
                                     std::istreambuf_iterator<char>() );
}

std::string makeCogFile( const std::string &dir )
{
  const std::string plain = ( std::filesystem::path( dir ) / "plain.tif" ).string();
  {
    RasterWriter writer = RasterWriter::create( plain, 64, 64, { {} }, RasterWriteOptions{} );
    std::vector<double> values( 64ull * 64, 1.0 );
    writer.writeWindow( 1, { 0, 0, 64, 64 }, values.data() );
    writer.finalize();
  }
  const std::string cog = ( std::filesystem::path( dir ) / "cog.tif" ).string();
  makeCog( plain, cog, CogPreset::LosslessScientific );
  return cog;
}

AssetRecord cubeAsset( const std::string &id, const std::string &path, double minX,
                       double minY, double maxX, double maxY )
{
  AssetRecord record;
  record.id = id;
  record.path = path;
  record.datetimeUtc = "2024-01-01T00:00:00Z";
  record.hasBbox = true;
  record.minX = minX;
  record.minY = minY;
  record.maxX = maxX;
  record.maxY = maxY;
  return record;
}

void writeRaster( const std::string &path, int size, const Crs &crs,
                  const std::array<double, 6> &gt )
{
  RasterWriter writer = RasterWriter::create(
    path, size, size, { RasterBandSpec {} },
    { "GTiff", { "TILED=YES", "BLOCKXSIZE=16", "BLOCKYSIZE=16" }, true } );
  writer.setCrs( crs );
  writer.setGeotransform( gt );
  std::vector<double> raster( static_cast<std::size_t>( size ) * size );
  for ( std::size_t i = 0; i < raster.size(); ++i )
    raster[i] = double( i % 251 );
  writer.writeWindow( 1, { 0, 0, size, size }, raster.data() );
  writer.finalize();
}

/// A large tiled Float32 GeoTIFF (distinctive ramp) for the range cache.
std::vector<unsigned char> buildBigTiff( const std::string &path, int size )
{
  {
    RasterWriter writer = RasterWriter::create( path, size, size, { RasterBandSpec {} },
                                                { "GTiff", { "TILED=YES", "BLOCKXSIZE=128", "BLOCKYSIZE=128" }, true } );
    writer.setGeotransform( { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 } );
    std::vector<double> values( static_cast<std::size_t>( size ) * size );
    for ( int y = 0; y < size; ++y )
      for ( int x = 0; x < size; ++x )
        values[static_cast<std::size_t>( y ) * size + x] = double( ( x + y * 3 ) % 977 );
    writer.writeWindow( 1, { 0, 0, size, size }, values.data() );
    writer.finalize();
  }
  return fileBytes( path );
}

struct InstalledCache
{
  explicit InstalledCache( const RangeCacheConfig &config ) { RemoteRangeCache::install( config ); }
  ~InstalledCache() { RemoteRangeCache::uninstall(); }
  InstalledCache( const InstalledCache & ) = delete;
  InstalledCache &operator=( const InstalledCache & ) = delete;
};

/// WKT without any AUTHORITY node — a legitimate CRS the driver cannot label.
constexpr const char *kAuthorityLessWkt =
  "PROJCS[\"custom_tm_117\","
  "GEOGCS[\"custom_gcs\","
  "DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
  "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]],"
  "PROJECTION[\"Transverse_Mercator\"],"
  "PARAMETER[\"latitude_of_origin\",0],"
  "PARAMETER[\"central_meridian\",117],"
  "PARAMETER[\"scale_factor\",1],"
  "PARAMETER[\"false_easting\",500000],"
  "PARAMETER[\"false_northing\",0],"
  "UNIT[\"metre\",1]]";

} // namespace

namespace
{

/// Review F12: the COG private-gate opt-in must survive a failing REQUIRE —
/// an unguarded setenv leaks into sibling cases of the same binary.
struct ScopedEnv
{
  ScopedEnv( const char *name, const char *value ) : mName( name ) { setenv( name, value, 1 ); }
  ~ScopedEnv() { unsetenv( mName ); }
  ScopedEnv( const ScopedEnv & ) = delete;
  ScopedEnv &operator=( const ScopedEnv & ) = delete;
  const char *mName;
};

} // namespace

TEST_CASE( "EN-16-P3-10: an open-phase transport failure reports the "
           "unreachable badge, not fail",
           "[contract_rulings][EN-16-P3-10]" )
{
  // ADR 0224 (expand taxonomy): the probe passes, then the structural open
  // dies on a connection reset — a NETWORK failure classifies as typed
  // NetworkError and reports "unreachable". Maintaining the status quo
  // (everything from validateCog flattens to OpenFailed → "fail") fails the
  // state assertion below.
  ScopedEnv cogPrivate( "SICNU_COG_ALLOW_PRIVATE", "1" );
  const std::string dir = scratchDir( "cog_open_reset" );
  const std::string cog = makeCogFile( dir );
  HttpRangeServer server( fileBytes( cog ), ServerBehavior::Normal );
  // Request 0 = the reachability probe (normal), every later request (the
  // structural open's ranged GETs, including GDAL retries) resets mid-body.
  server.setFaultScript( { ServerBehavior::Normal, ServerBehavior::ResetRanged,
                           ServerBehavior::ResetRanged, ServerBehavior::ResetRanged,
                           ServerBehavior::ResetRanged, ServerBehavior::ResetRanged,
                           ServerBehavior::ResetRanged } );

  const CogRemoteReport report = validateCogRemote( server.url() );
  INFO( "state: " << report.state );
  INFO( "reason: " << report.reason );
  CHECK( report.state == "unreachable" );
  CHECK( report.reason.find( "could not be reached during the structural open" ) != std::string::npos );
}

TEST_CASE( "EN-17-F07: an authority-less WKT keeps the cube valid and mixes "
           "are refused, never guessed",
           "[contract_rulings][EN-17-F07]" )
{
  // Reading (a) / ADR 0224: CrsInfo retention + semantic comparison. Reading
  // (b) (authid identity, "authid non-empty = valid") drops authority-less
  // WKT entirely — the WKT-only cube would negotiate no CRS, valid stays
  // false, and the first CHECK block fails.
  const std::string dir = scratchDir( "wkt_cube" );
  const Crs wktCrs = Crs::fromWkt( kAuthorityLessWkt );
  const std::string a = dir + "/a.tif";
  const std::string b = dir + "/b.tif";
  writeRaster( a, 16, wktCrs, { 0.0, 1.0, 0.0, 16.0, 0.0, -1.0 } );
  writeRaster( b, 16, wktCrs, { 0.0, 1.0, 0.0, 16.0, 0.0, -1.0 } );

  // The probe must actually see the authority-less CRS.
  const RasterMetadata probed = RasterReader::open( a ).metadata();
  REQUIRE( probed.crs.valid );
  CHECK( probed.crs.authid.empty() );
  CHECK( !probed.crs.wkt.empty() );

  // Two identical authority-less scenes negotiate a VALID cube whose grid
  // CRS carries the WKT (authid stays empty — nothing is invented).
  std::vector<AssetRecord> assets = { cubeAsset( "a", a, 0.0, 0.0, 16.0, 16.0 ),
                                      cubeAsset( "b", b, 16.0, 0.0, 32.0, 16.0 ) };
  const VirtualCube cube = VirtualCube::build( assets, VirtualCubeGrid{}, OverlapPolicy::FirstWins, {} );
  CHECK( cube.grid().crs.valid );
  CHECK( cube.grid().crs.authid.empty() );
  CHECK( !cube.grid().crs.wkt.empty() );

  // A labeled asset (EPSG:4326) mixed with the unlabeled identity is a typed
  // refusal: equivalence without an authority is a guess.
  const std::string c = dir + "/c.tif";
  writeRaster( c, 16, Crs::fromAuthid( "EPSG:4326" ), { 0.0, 1.0, 0.0, 16.0, 0.0, -1.0 } );
  std::vector<AssetRecord> mixed = { cubeAsset( "a", a, 0.0, 0.0, 16.0, 16.0 ),
                                     cubeAsset( "c", c, 16.0, 0.0, 32.0, 16.0 ) };
  REQUIRE_THROWS_AS( VirtualCube::build( mixed, VirtualCubeGrid{}, OverlapPolicy::FirstWins, {} ),
                     GeoError );
}

TEST_CASE( "EN-17-F08: the descriptor round-trips exactly and the export "
           "variant masks only the path",
           "[contract_rulings][EN-17-F08]" )
{
  // ADR 0224: persistence keeps the raw locator (fromJson must round-trip
  // it exactly); export goes through the explicit masked variant. The
  // conflicting reading (toJson itself redacts) breaks the round-trip the
  // workspace seam depends on and fails the roundTrip equality below.
  MultidimCubeDescriptor descriptor;
  descriptor.path = "https://user:secret@example.com/data/store.nc";
  descriptor.driver = "netCDF";
  descriptor.variable = "sst";
  descriptor.dtype = "Float32";
  descriptor.dimensionNames = { "time", "y", "x" };

  const Json::Value persisted = descriptor.toJson();
  CHECK( persisted["path"].asString() == descriptor.path );
  const MultidimCubeDescriptor roundTrip = MultidimCubeDescriptor::fromJson( persisted );
  CHECK( roundTrip.toJson() == persisted );

  // The export variant masks credentials and changes NOTHING else.
  const Json::Value exported = descriptor.toExportJson();
  CHECK( exported["path"].asString() != descriptor.path );
  CHECK( exported["path"].asString().find( "secret" ) == std::string::npos );
  Json::Value exportedReidented = exported;
  exportedReidented["path"] = descriptor.path;
  CHECK( exportedReidented == persisted );
}

TEST_CASE( "EN-18-F04: a handle whose latched size belongs to a superseded "
           "generation fails typed",
           "[contract_rulings][EN-18-F04]" )
{
  // Reading (a) / ADR 0224: Read/Seek_END bounds from a dead generation's
  // size are a typed refusal — the caller reopens. Reading (b) ("keep using
  // the old size, with a warning") serves the stale bounds and the
  // REQUIRE_THROWS below fails.
  CPLSetConfigOption( "GDAL_PAM_ENABLED", "NO" );
  const std::string dir = scratchDir( "stale_size" );
  const std::vector<unsigned char> payloadV1 = buildBigTiff( dir + "/scene_v1.tif", 1024 );
  HttpRangeServer server( payloadV1 );
  server.setEtag( "\"gen-1\"" );

  RangeCacheConfig config;
  config.blockSize = 32 * 1024;
  config.stalePolicy = RangeCacheStalePolicy::RevalidateOnOpen;
  InstalledCache guard( config );
  const std::string cachedPath = RemoteRangeCache::cachedPath( server.url() );

  // Latch a v1-generation size on the open reader (the first window read
  // runs ensureSize against generation 1).
  RasterReader reader = RasterReader::open( cachedPath );
  REQUIRE( reader.isOpen() );
  const std::vector<double> v1 = reader.readWindow( { 1 }, { 0, 0, 256, 256 } );
  REQUIRE( v1.size() == 256ull * 256 );

  // The origin swaps the object (smaller v2, new validator). A fresh open
  // revalidates: blocks drop, the generation moves.
  const std::vector<unsigned char> payloadV2 = buildBigTiff( dir + "/scene_v2.tif", 256 );
  server.replacePayload( payloadV2, "\"gen-2\"", "Wed, 09 Sep 2026 08:00:00 GMT" );
  {
    RasterReader fresh = RasterReader::open( cachedPath );
    REQUIRE( fresh.isOpen() );
    REQUIRE( fresh.readWindow( { 1 }, { 0, 0, 256, 256 } ).size() == 256ull * 256 );
  }

  // The OLD handle now refuses: its latched size belongs to a superseded
  // generation (v2 is a different byte length, so the stale bounds would
  // silently clip or extend reads).
  bool refusedTyped = false;
  try
  {
    ( void )reader.readWindow( { 1 }, { 0, 0, 256, 256 } );
  }
  catch ( const GeoError &error )
  {
    refusedTyped = std::string( error.what() ).find( "superseded" ) != std::string::npos;
  }
  CHECK( refusedTyped );

  // A REOPENED handle serves the new generation byte-correct.
  RasterReader reopened = RasterReader::open( cachedPath );
  const std::vector<double> v2 = reopened.readWindow( { 1 }, { 0, 0, 256, 256 } );
  REQUIRE( v2.size() == 256ull * 256 );
}

TEST_CASE( "cn_products band aliases: local numbering resolves to official "
           "roles, unknown numbers degrade",
           "[contract_rulings][cn-band-aliases]" )
{
  // ADR 0224 (needs-domain-ruling closure): known aliases map to OFFICIAL
  // bands; the table is revisable with the official documentation; unknown
  // local ids stay unresolved (the "unknown" degradation) — never guessed.
  const CnBandRoleTable mux = cnBandRoleTable( "cbers4_mux" );
  const CnBandSpec *localB1 = nullptr;
  const CnBandSpec *localB4 = nullptr;
  for ( const CnBandSpec &spec : mux.bands )
  {
    if ( spec.band == "B1" )
      localB1 = &spec;
    if ( spec.band == "B4" )
      localB4 = &spec;
  }
  REQUIRE( localB1 != nullptr );
  CHECK( localB1->role == "blue" );
  CHECK( localB1->roleReason.find( "alias" ) != std::string::npos );
  CHECK( localB1->roleReason.find( "revisable" ) != std::string::npos );
  REQUIRE( localB4 != nullptr );
  CHECK( localB4->role == "nir" );

  const CnBandRoleTable wfi = cnBandRoleTable( "cbers4_wfi" );
  const CnBandSpec *wfiLocalB1 = nullptr;
  for ( const CnBandSpec &spec : wfi.bands )
  {
    if ( spec.band == "B1" )
      wfiLocalB1 = &spec;
  }
  REQUIRE( wfiLocalB1 != nullptr );
  CHECK( wfiLocalB1->role == "blue" );

  // A local ordinal OUTSIDE the inventory (MUX local "B9") has no alias —
  // the lookup misses and the import path reports the "unknown" note.
  const CnBandSpec *unknown = nullptr;
  for ( const CnBandSpec &spec : mux.bands )
  {
    if ( spec.band == "B9" )
      unknown = &spec;
  }
  CHECK( unknown == nullptr );

  // A sensor without aliases keeps its registry projection 1:1.
  const CnBandRoleTable gf1 = cnBandRoleTable( "gf1_pms" );
  bool anyAliasReason = false;
  for ( const CnBandSpec &spec : gf1.bands )
    anyAliasReason |= spec.roleReason.find( "alias" ) != std::string::npos;
  CHECK_FALSE( anyAliasReason );
}
