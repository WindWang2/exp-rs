/***************************************************************************
  tests/test_io_paths.cpp — Phase 16: security & cross-platform path suite.
  Path traversal · Unicode · Windows path shapes · relative/temp paths ·
  malformed datasets · symlinked sources.
 ***************************************************************************/

#include "platform/portable.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "geospatial/raster/raster_reader.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/io/param_guard.h"
#include "geospatial/formats/format_profiles.h"
#include "geospatial/convert/raster_convert.h"
#include "geospatial/io/vector_interchange.h"
#include "geospatial/products/product_registry.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

using Catch::Approx;

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

namespace fs = std::filesystem;

namespace
{
std::string scratch( const std::string &name )
{
  const fs::path dir = fs::temp_directory_path() / "sicnu_io_test_paths" / name;
  std::error_code ec;
  fs::remove_all( dir, ec ); // idempotent suites: start from a clean scratch
  fs::create_directories( dir );
  return dir.string();
}
} // namespace

TEST_CASE( "nonexistent and hostile paths fail as structured OpenFailed", "[io][paths][security]" )
{
  // Traversal attempts: the layer reports failure, never follows into
  // something unintended silently.
  for ( const std::string &hostile : { std::string( "../../../etc/passwd" ),
                                       std::string( "..\\..\\windows\\system32\\config\\sam" ),
                                       std::string( "/vsizip/../..//etc" ),
                                       std::string( "C:/nonexistent_drive_xyz/a.tif" ) } )
  {
    try
    {
      sicnu::geo::inspectRaster( hostile );
      FAIL( "expected failure for " + hostile );
    }
    catch ( const sicnu::geo::GeoError &error )
    {
      CHECK( error.code() == sicnu::geo::ErrorCode::OpenFailed );
    }
  }
}

TEST_CASE( "unicode and spaces in paths work end to end", "[io][paths][unicode]" )
{
#ifdef _WIN32
  const auto utf8 = []( const fs::path &p ) {
    const std::u8string u8 = p.u8string();
    return std::string( u8.begin(), u8.end() );
  };
#else
  const auto utf8 = []( const fs::path &p ) { return p.string(); };
#endif
  const std::string dir = scratch( "unicode" );
  const fs::path target = fs::u8path( dir ) / fs::u8path( "数据集-ünïcødé-狀態.tif" );
  const std::string targetPath = utf8( target );

  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( targetPath, 4, 4, { {} }, {} );
  sicnu::geo::RasterWindow full;
  full.width = 4;
  full.height = 4;
  std::vector<double> values( 16, 7.0 );
  writer.writeWindow( 1, full, values.data() );
  writer.finalize();

  sicnu::geo::RasterReader reader = sicnu::geo::RasterReader::open( targetPath );
  CHECK( reader.metadata().width == 4 );
  const std::string inspected = sicnu::geo::inspectAny( targetPath )["kind"].asString();
  CHECK( inspected == "raster" );

  // Space paths too.
  const std::string spaced = ( fs::u8path( dir ) / fs::u8path( "with space.tif" ) ).string();
  sicnu::geo::RasterWriter spaceWriter = sicnu::geo::RasterWriter::create( spaced, 4, 4, { {} }, {} );
  spaceWriter.finalize();
  CHECK( sicnu::geo::inspectRaster( spaced ).width == 4 );
}

TEST_CASE( "windows path shapes: relative, backslash, UNC structure", "[io][paths][windows]" )
{
#ifdef _WIN32
  const std::string dir = scratch( "shapes" );
  const std::string target = ( fs::path( dir ) / "plain.tif" ).string();
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( target, 4, 4, { {} }, {} );
  writer.finalize();

  // Backslash spelling of the same file opens to the same metadata.
  std::string backslashed = target;
  for ( char &c : backslashed )
    if ( c == '/' )
      c = '\\';
  CHECK( sicnu::geo::inspectRaster( backslashed ).width == 4 );

  // Relative paths resolve against the process CWD like any file API; verify
  // a same-directory relative form works when we chdir there.
  const fs::path oldCwd = fs::current_path();
  struct CwdGuard
  {
    ~CwdGuard()
    {
      std::error_code ec;
      fs::current_path( old, ec );
    }
    fs::path old;
  } cwdGuard{ oldCwd };
  fs::current_path( dir );
  CHECK( sicnu::geo::inspectRaster( "plain.tif" ).width == 4 );
  CHECK( sicnu::geo::inspectRaster( ".\\plain.tif" ).width == 4 );

  // Long-ish path robustness: nesting depth stays functional.
  fs::path deep = fs::u8path( dir );
  for ( int i = 0; i < 8; ++i )
    deep = deep / "nested_level";
  fs::create_directories( deep );
  const std::string deepTarget = ( deep / "deep.tif" ).string();
  sicnu::geo::RasterWriter deepWriter = sicnu::geo::RasterWriter::create( deepTarget, 4, 4, { {} }, {} );
  deepWriter.finalize();
  CHECK( sicnu::geo::inspectRaster( deepTarget ).width == 4 );
#endif
}

TEST_CASE( "symlinked raster sources are readable through the link", "[io][paths][symlink]" )
{
  const std::string dir = scratch( "symlink" );
  const std::string target = ( fs::path( dir ) / "real.tif" ).string();
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( target, 4, 4, { {} }, {} );
  writer.finalize();

  const std::string linkPath = ( fs::path( dir ) / "link.tif" ).string();
  std::error_code ec;
  fs::create_symlink( fs::u8path( target ), fs::u8path( linkPath ), ec );
  if ( ec )
  {
    // Windows without symlink privilege: a hardlink exercises the same
    // indirection contract at directory-entry level.
    fs::create_hard_link( fs::u8path( target ), fs::u8path( linkPath ), ec );
    if ( ec )
    {
      WARN( "symlink/hardlink unavailable on this host — case self-skipped" );
      return;
    }
  }
  CHECK( sicnu::geo::inspectRaster( linkPath ).width == 4 );
}

TEST_CASE( "malformed datasets fail without crashing and without junk metadata", "[io][paths][malformed]" )
{
  const std::string dir = scratch( "malformed" );

  // Truncated TIFF: real header, cut off mid-file.
  {
    const std::string good = ( fs::path( dir ) / "to_truncate.tif" ).string();
    sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( good, 64, 64, { {} }, {} );
    writer.finalize();
    const auto fullSize = sicnu::geo::atomic_fs::fileSize( good );
    {
      std::ifstream in( good, std::ios::binary );
      std::string content( static_cast<std::size_t>( fullSize ), '\0' );
      in.read( content.data(), fullSize );
      in.close();
      std::ofstream out( ( fs::path( dir ) / "truncated.tif" ).string(), std::ios::binary );
      out.write( content.data(), static_cast<std::streamsize>( fullSize / 3 ) );
    }
  }
  const std::string truncated = ( fs::path( dir ) / "truncated.tif" ).string();
  try
  {
    sicnu::geo::RasterReader reader = sicnu::geo::RasterReader::open( truncated );
    // Some GDAL builds open truncated TIFFs read-only; a window read crossing
    // the truncation must then fail loudly.
    bool failed = false;
    try
    {
      sicnu::geo::RasterWindow full;
      full.width = 64;
      full.height = 64;
      reader.readWindow( { 1 }, full );
    }
    catch ( const sicnu::geo::GeoError & )
    {
      failed = true;
    }
    CHECK( failed );
  }
  catch ( const sicnu::geo::GeoError &error )
  {
    CHECK( error.code() == sicnu::geo::ErrorCode::OpenFailed );
  }

  // An empty file with a raster extension.
  const std::string empty = ( fs::path( dir ) / "empty.tif" ).string();
  { std::ofstream out( empty ); }
  CHECK( sicnu::geo::atomic_fs::fileExists( empty ) );
  try
  {
    sicnu::geo::inspectRaster( empty );
    FAIL( "expected OpenFailed" );
  }
  catch ( const sicnu::geo::GeoError &error )
  {
    CHECK( error.code() == sicnu::geo::ErrorCode::OpenFailed );
  }
}

TEST_CASE( "atomic staging never escapes the target directory", "[io][paths][security]" )
{
  const std::string dir = scratch( "staging" );
  const std::string target = ( fs::path( dir ) / "out.tif" ).string();
  const std::string staged = sicnu::geo::atomic_fs::stagedPathFor( target );

  // The staged path lives beside the target (same volume → atomic rename).
  CHECK( staged.rfind( dir, 0 ) == 0 );
  CHECK( staged.find( ".tmp" ) != std::string::npos );
  // The name mixes the process id: repeated allocations in one process (and
  // across processes) can never share a staged name.
  const std::string second = sicnu::geo::atomic_fs::stagedPathFor( target );
  CHECK( staged != second );
}

TEST_CASE( "reserved staging names are unique but never pre-created", "[io][paths][atomic]" )
{
  const std::string dir = scratch( "staging_reserved" );
  const std::string target = ( fs::path( dir ) / "out.tif" ).string();
  const std::string staged = sicnu::geo::atomic_fs::reservedStagedPathFor( target );

  // Same-directory reservation (same volume → atomic rename), same shape.
  CHECK( staged.rfind( dir, 0 ) == 0 );
  CHECK( staged.find( ".tmp" ) != std::string::npos );
  // The reserved name is NOT claimed: GDAL-style creators require a target
  // that does not exist — the driver's own Create is what claims it, and it
  // fails loudly if the name was somehow taken in between.
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( staged ) );
  const std::string second = sicnu::geo::atomic_fs::reservedStagedPathFor( target );
  CHECK( staged != second );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( second ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( staged ) );
}

// R5 core/platform: ".." after a symlinked directory component resolves
// PHYSICALLY (the kernel walks through the link, then pops its parent),
// while lexically_normal() drops the link textually. Allocating the staged
// name from the lexical form can therefore place it in a different physical
// directory than the one the publish rename's destination resolves into —
// a silent cross-device fallback, or a rename that fails where it should
// have been same-directory. The allocator must resolve symlinks (best
// effort, with the lexical form as fallback) so staging lands beside the
// target the way rename(2)/MoveFileExW will see it.
TEST_CASE( "staging allocation resolves symlinked '..' to the physical directory",
           "[io][paths][atomic][symlink]" )
{
#if !defined( _WIN32 )
  const fs::path dir = fs::path( scratch( "staging_symlink" ) );
  const fs::path elsewhere = dir / "elsewhere";
  fs::create_directories( elsewhere );
  const fs::path sub = dir / "sub";
  fs::create_directories( sub );
  const fs::path link = sub / "link";
  fs::create_directory_symlink( elsewhere, link );

  const std::string target = ( link / ".." / "out.tif" ).string();
  // Kernel truth: link → elsewhere, then ".." pops to dir. Lexical truth:
  // sub/link/.. collapses to sub. These MUST disagree for the case to bite.
  const fs::path kernelParent = fs::canonical( link ) / "..";
  REQUIRE( fs::weakly_canonical( kernelParent ) == dir );
  REQUIRE( fs::path( target ).lexically_normal().parent_path() == sub );

  for ( const std::string staged : { sicnu::geo::atomic_fs::stagedPathFor( target ),
                                     sicnu::geo::atomic_fs::reservedStagedPathFor( target ) } )
  {
    INFO( "target: " << target << "\nstaged: " << staged );
    // The staged name must live in the PHYSICAL directory the rename
    // destination resolves into (same volume, one atomic rename, no
    // cross-device fallback detour). Both sides canonicalized so the
    // comparison is independent of how the temp root is spelled.
    CHECK( fs::weakly_canonical( fs::path( staged ).parent_path() )
           == fs::weakly_canonical( dir ) );
    // stagedPathFor's claim created an empty file — clean it up like a
    // publisher's discard path would.
    sicnu::geo::atomic_fs::discardStaged( staged );
  }
#endif
}

TEST_CASE( "staging allocation failure carries the typed OS cause",
           "[io][paths][atomic]" )
{
  // A staging directory that cannot hold the claim (missing parent) fails
  // with the typed GeoError AND the raw OS error code — a failure you can
  // locate (ENOENT here) instead of a bare "cannot allocate" string.
  const fs::path absent = fs::temp_directory_path() / "sicnu_io_test_paths" /
                          "staging_missing" / "absent-subdir";
  std::error_code ec;
  fs::remove_all( absent.parent_path(), ec );
  const std::string target = ( absent / "out.tif" ).string();
  bool threw = false;
  try
  {
    (void)sicnu::geo::atomic_fs::stagedPathFor( target );
  }
  catch ( const sicnu::geo::GeoError &ex )
  {
    threw = true;
    CHECK( ex.code() == sicnu::geo::ErrorCode::IoError );
    CHECK( std::string( ex.what() ).find( "out.tif" ) != std::string::npos );
#if !defined( _WIN32 )
    INFO( "details: " << ex.toJson()["details"] );
    CHECK( ex.details().isMember( "errno" ) );
    CHECK( ex.details()["errno"].asInt() == ENOENT );
#endif
  }
  REQUIRE( threw );
}

// Cross-platform parity oracle: POSIX rename(2) replaces a read-only TARGET
// (the gate is the directory's write permission, never the target's R/O
// bit). Windows ReplaceFileW/MoveFileExW refuse a READONLY target, so the
// publish path must clear that stale attribute to keep the same contract
// there (static evidence: the portability source contract).
TEST_CASE( "publish replaces a read-only target file (rename semantics)",
           "[io][paths][atomic]" )
{
#if !defined( _WIN32 )
  const fs::path dir = fs::path( scratch( "publish_ro_target" ) );
  const std::string target = ( dir / "out.tif" ).string();
  {
    std::ofstream out( target, std::ios::binary );
    out << "old-bytes";
  }
  fs::permissions( target, fs::perms::owner_read, fs::perm_options::replace );
  REQUIRE( fs::status( target ).permissions() == fs::perms::owner_read );

  const std::string staged = ( dir / "in.tif" ).string();
  {
    std::ofstream out( staged, std::ios::binary );
    out << "new-bytes";
  }
  REQUIRE_NOTHROW( sicnu::geo::atomic_fs::publishStagedFile( staged, target ) );
  std::ifstream in( target, std::ios::binary );
  const std::string body( ( std::istreambuf_iterator<char>( in ) ),
                          std::istreambuf_iterator<char>() );
  CHECK( body == "new-bytes" );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( staged ) );
#endif
}

TEST_CASE( "file:// URLs open seamlessly via RasterReader and inspectRaster (Oracle-B1.2)",
           "[io][paths][file_uri]" )
{
  const std::string dir = scratch( "file_uri_direct_open" );
  const std::string rasterPath = ( fs::path( dir ) / "test_scene.tif" ).string();

  // Create valid raster fixture
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( rasterPath, 4, 4, { {} }, {} );
  sicnu::geo::RasterWindow full;
  full.width = 4;
  full.height = 4;
  std::vector<double> values( 16, 42.0 );
  writer.writeWindow( 1, full, values.data() );
  writer.finalize();

  const std::string fileUri = "file://" + rasterPath;

  // 1. inspectRaster via file://
  sicnu::geo::RasterMetadata meta;
  REQUIRE_NOTHROW( meta = sicnu::geo::inspectRaster( fileUri ) );
  CHECK( meta.width == 4 );
  CHECK( meta.height == 4 );

  // 2. inspectAny via file://
  Json::Value anyMeta;
  REQUIRE_NOTHROW( anyMeta = sicnu::geo::inspectAny( fileUri ) );
  CHECK( anyMeta["kind"].asString() == "raster" );

  // 3. RasterReader::open via file://
  REQUIRE_NOTHROW( [&]() {
    sicnu::geo::RasterReader reader = sicnu::geo::RasterReader::open( fileUri );
    CHECK( reader.metadata().width == 4 );
    CHECK( reader.metadata().height == 4 );
  }() );
}

TEST_CASE( "CheckedPath resolves file:// URIs to GDAL-openable targets and verifies target dirs (Thread #8)",
           "[io][param_guard][thread8]" )
{
  const std::string dir = scratch( "thread8_param_guard" );
  const std::string sampleFile = ( fs::path( dir ) / "source.tif" ).string();
  {
    std::ofstream out( sampleFile, std::ios::binary );
    out << "sample";
  }

  // Case A: checkSourcePath with file:// URI
  const std::string sourceUri = "file://" + sampleFile;
  const sicnu::geo::io::CheckedPath checkedSource = sicnu::geo::io::checkSourcePath( sourceUri );
  CHECK( checkedSource.raw == sourceUri );
  CHECK( checkedSource.openPath() == sampleFile );
  CHECK( checkedSource.isLocalPayload );

  // Case B: checkTargetPath with file:// URI in an existing directory
  const std::string targetUri = "file://" + ( fs::path( dir ) / "output.tif" ).string();
  REQUIRE_NOTHROW( sicnu::geo::io::checkTargetPath( targetUri ) );
}

TEST_CASE( "FormatRegistry profileForPath decodes percent-escapes and strips query strings (Thread #18)",
           "[formats][profiles][thread18]" )
{
  const auto &registry = sicnu::geo::FormatRegistry::instance();

  // Case A: Percent-encoded filename with encoded dot (%2E) and space (%20)
  const auto *profileA = registry.profileForPath( "file:///data/eo%20scene%2Etif" );
  REQUIRE( profileA != nullptr );
  CHECK( profileA->id == "GeoTIFF" );

  // Case B: URL with query parameters containing dots
  const auto *profileB = registry.profileForPath( "https://example.com/cog.tif?v=2.1&token=abc.xyz" );
  REQUIRE( profileB != nullptr );
  CHECK( profileB->id == "GeoTIFF" );

  // Case C: URL with fragment identifier
  const auto *profileC = registry.profileForPath( "/vsicurl/http://example.com/vector.gpkg#layer_name" );
  REQUIRE( profileC != nullptr );
  CHECK( profileC->id == "GeoPackage" );
}

TEST_CASE( "FormatRegistry profileForPath resolves two-segment extensions without shadowing (#1637-2)",
           "[formats][profiles][zarr]" )
{
  const auto &registry = sicnu::geo::FormatRegistry::instance();

  // A Zarr v3 store root is "…zarr.json": the declared two-segment extension
  // must win over the earlier-registered GeoJSON "json". The old
  // last-dot-first-match resolution made every "zarr.json" declaration
  // unreachable (extension after the last dot is plain "json").
  const auto *zarrDoc = registry.profileForPath( "/data/store.zarr.json" );
  REQUIRE( zarrDoc != nullptr );
  CHECK( zarrDoc->id == "Zarr" );

  // Directory-shaped Zarr stores keep resolving through the single-segment
  // declaration.
  const auto *zarrDir = registry.profileForPath( "/data/cube.zarr" );
  REQUIRE( zarrDir != nullptr );
  CHECK( zarrDir->id == "Zarr" );

  // Remote + query + uppercase: the suffix match must compose with the
  // percent-decode, query-strip and case-folding the single-segment path
  // already guarantees.
  const auto *zarrRemote =
    registry.profileForPath( "/vsicurl/https://example.com/sst.zarr.json?token=a.b" );
  REQUIRE( zarrRemote != nullptr );
  CHECK( zarrRemote->id == "Zarr" );
  const auto *zarrUpper = registry.profileForPath( "file:///data/STORE.ZARR.JSON" );
  REQUIRE( zarrUpper != nullptr );
  CHECK( zarrUpper->id == "Zarr" );

  // Compat pin: a missing ".json" stays GeoJSON. Equal-length "json" keeps
  // the first-registered profile unless a local file's capped prefix is a
  // STAC document (the sniff case below).
  const auto *plainJson = registry.profileForPath( "/data/item.json" );
  REQUIRE( plainJson != nullptr );
  CHECK( plainJson->id == "GeoJSON" );

  // Negative pins: a dot with no declared extension behind it stays
  // nullptr, and a two-segment name with NO dot before its tail keeps the
  // tail's resolution (same as before this fix — the anchor is REQUIRED).
  CHECK( registry.profileForPath( "/data/archive.tar.gz" ) == nullptr );
  CHECK( registry.profileForPath( "/data/noextension" ) == nullptr );
  const auto *bareZarr = registry.profileForPath( "zarr.json" );
  REQUIRE( bareZarr != nullptr );
  CHECK( bareZarr->id == "GeoJSON" );
}

TEST_CASE( "FormatRegistry profileForPath sniffs a STAC marker only on a local json tie (#1637-2)",
           "[formats][profiles][stac]" )
{
  const std::string dir = scratch( "stac_json_sniff" );
  const auto &registry = sicnu::geo::FormatRegistry::instance();
  const auto write = []( const fs::path &path, const std::string &body ) {
    std::ofstream out( path, std::ios::binary );
    REQUIRE( out );
    out << body;
  };

  const fs::path item = fs::path( dir ) / "item.json";
  write( item, R"({"type":"Feature","stac_version":"1.0.0","id":"scene"})" );
  const auto *stacItem = registry.profileForPath( sicnu::portable::pathToUtf8( item ) );
  REQUIRE( stacItem != nullptr );
  CHECK( stacItem->id == "STAC" );
  const auto *stacFileUrl = registry.profileForPath( "file://" + sicnu::portable::pathToUtf8( item ) );
  REQUIRE( stacFileUrl != nullptr );
  CHECK( stacFileUrl->id == "STAC" );

  const fs::path catalog = fs::path( dir ) / "catalog.json";
  write( catalog, R"({"type":"Catalog","id":"root"})" );
  const auto *stacCatalog = registry.profileForPath( sicnu::portable::pathToUtf8( catalog ) );
  REQUIRE( stacCatalog != nullptr );
  CHECK( stacCatalog->id == "STAC" );

  const fs::path collection = fs::path( dir ) / "collection.json";
  write( collection, R"({"type": "Collection", "id": "c"})" );
  const auto *stacCollection = registry.profileForPath( sicnu::portable::pathToUtf8( collection ) );
  REQUIRE( stacCollection != nullptr );
  CHECK( stacCollection->id == "STAC" );

  // "Feature" alone is GeoJSON. A marker past the 8 KiB cap is not read.
  const fs::path feature = fs::path( dir ) / "feature.json";
  write( feature, R"({"type":"Feature","geometry":null,"properties":{}})" );
  const auto *featureProfile = registry.profileForPath( sicnu::portable::pathToUtf8( feature ) );
  REQUIRE( featureProfile != nullptr );
  CHECK( featureProfile->id == "GeoJSON" );

  const fs::path features = fs::path( dir ) / "features.json";
  write( features, R"({"type":"FeatureCollection","features":[]})" );
  const auto *plain = registry.profileForPath( sicnu::portable::pathToUtf8( features ) );
  REQUIRE( plain != nullptr );
  CHECK( plain->id == "GeoJSON" );

  const fs::path buried = fs::path( dir ) / "buried.json";
  write( buried, std::string( 9000, ' ' ) + "\"stac_version\"" );
  const auto *buriedProfile = registry.profileForPath( sicnu::portable::pathToUtf8( buried ) );
  REQUIRE( buriedProfile != nullptr );
  CHECK( buriedProfile->id == "GeoJSON" );

  const auto *missing = registry.profileForPath( sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( dir ) / "absent.json" ) );
  REQUIRE( missing != nullptr );
  CHECK( missing->id == "GeoJSON" );
  const auto *remote = registry.profileForPath( "https://example.com/item.json" );
  REQUIRE( remote != nullptr );
  CHECK( remote->id == "GeoJSON" );

  // A longer declared extension is not sniffed back into STAC.
  const fs::path zarr = fs::path( dir ) / "store.zarr.json";
  write( zarr, R"({"stac_version":"1.0.0"})" );
  const auto *zarrProfile = registry.profileForPath( sicnu::portable::pathToUtf8( zarr ) );
  REQUIRE( zarrProfile != nullptr );
  CHECK( zarrProfile->id == "Zarr" );
}

TEST_CASE( "SEC-09: Uncovered GDAL open call sites accept file:// URIs seamlessly",
           "[geospatial][sec09]" )
{
  const std::string dir = scratch( "sec09_open_sites" );
  const std::string rasterPath = ( fs::path( dir ) / "test_sec09.tif" ).string();

  // Create valid 4x4 GeoTIFF fixture using RasterWriter
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( rasterPath, 4, 4, { {} }, {} );
  sicnu::geo::RasterWindow full{ 0, 0, 4, 4 };
  std::vector<double> vals( 16, 99.0 );
  writer.writeWindow( 1, full, vals.data() );
  writer.finalize();

  const std::string fileUri = "file://" + rasterPath;

  // 1. raster_convert: translateRaster (calls openRasterReadOnly)
  const std::string translatedPath = ( fs::path( dir ) / "translated.tif" ).string();
  sicnu::geo::TranslateOptions topts;
  topts.outputFormat = "GTiff";
  REQUIRE_NOTHROW( sicnu::geo::translateRaster( fileUri, translatedPath, topts ) );

  // 2. raster_convert: buildOverviews
  REQUIRE_NOTHROW( sicnu::geo::buildOverviews( fileUri, { 2 }, "NEAREST" ) );

  // 3. vector_interchange: inputOpensAsRaster
  CHECK( sicnu::geo::io::inputOpensAsRaster( fileUri ) == true );

  // 4. product_registry: GenericRasterAdapter::enumerate via describe()
  const auto assets = sicnu::geo::ProductAdapterRegistry::instance().describe( fileUri );
  CHECK( assets.completeness == sicnu::geo::ProductCompleteness::Complete );
  CHECK( assets.kind == sicnu::geo::ProductKind::GenericRaster );
}
