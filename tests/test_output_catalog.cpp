// Outputs management track (GOAL 05 / WP-A): Qt-free OutputCatalog +
// output_export contract tests. These compile the framework TUs directly so
// the suite stays Qt-free and fast (sicnu_add_io_test pattern, but the sources
// under test live in sicnu_processing/framework — they carry no Qt includes).
#include <system_error>
#include <catch2/catch_test_macros.hpp>

#include "framework/output_catalog.h"
#include "platform/portable.h"
#include "processing/framework/output_export.h"

#include <chrono>
#include <filesystem>
#include <fstream>

namespace
{

sicnu::outputs::OutputRecord makeRecord( const std::string &executionId,
                                         const std::string &assetId,
                                         long long completedAtMs,
                                         sicnu::outputs::OutputState state = sicnu::outputs::OutputState::Committed )
{
  sicnu::outputs::OutputRecord record;
  record.executionId = executionId;
  record.assetId = assetId;
  record.path = "/tmp/stable/" + assetId + ".tif";
  record.displayName = assetId;
  record.kind = "raster";
  record.format = "GTiff";
  record.state = state;
  record.sizeBytes = 1024;
  record.mtimeMs = completedAtMs;
  record.completedAtMs = completedAtMs;
  return record;
}

std::filesystem::path makeTempDir( const std::string &tag )
{
  const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto base = std::filesystem::temp_directory_path() /
                    ( "exp-rs-outputs-test-" + tag + "-" + std::to_string( tick ) );
  std::filesystem::remove_all( base );
  std::filesystem::create_directories( base );
  return base;
}

void writeFile( const std::filesystem::path &path, const std::string &content )
{
  std::filesystem::create_directories( path.parent_path() );
  std::ofstream out( path, std::ios::binary );
  out << content;
}

std::string readFile( const std::filesystem::path &path )
{
  std::ifstream in( path, std::ios::binary );
  return std::string( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
}

} // namespace


namespace
{
// Minimal JSON string escaping for hand-built manifests — Windows native
// paths carry backslashes which are invalid JSON escapes raw.
std::string jsonEscape( const std::string &in )
{
  std::string out;
  out.reserve( in.size() + 8 );
  for ( const char c : in )
  {
    if ( c == '\\' || c == '"' )
      out += '\\';
    out += c;
  }
  return out;
}
} // namespace

namespace
{
void makeDirSymlinkOrSkip( const std::filesystem::path &target, const std::filesystem::path &link )
{
    std::error_code ec;
    std::filesystem::create_directory_symlink( target, link, ec );
    if ( ec )
    {
        if ( ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted
             || ec == std::errc::not_supported )
            SKIP( "symlink creation privilege unavailable on this host" );
        FAIL( "unexpected directory symlink creation error" );
    }
}
void makeFileSymlinkOrSkip( const std::filesystem::path &target, const std::filesystem::path &link )
{
    std::error_code ec;
    std::filesystem::create_symlink( target, link, ec );
    if ( ec )
    {
        if ( ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted
             || ec == std::errc::not_supported )
            SKIP( "symlink creation privilege unavailable on this host" );
        FAIL( "unexpected file symlink creation error" );
    }
}
} // namespace

TEST_CASE( "OutputCatalog filters by execution id", "[outputs][catalog]" )
{
  sicnu::outputs::OutputCatalog catalog;
  catalog.replaceRecords( {
    makeRecord( "task-1", "aaaa", 1000 ),
    makeRecord( "task-2", "bbbb", 2000 ),
    makeRecord( "task-1", "cccc", 3000 ),
  } );

  const auto page = catalog.query( sicnu::outputs::OutputQuery{ /*executionId*/ "task-1" }, 200, 0 );
  REQUIRE( page.total == 2 );
  REQUIRE( page.records.size() == 2 );
  // Most recent first.
  REQUIRE( page.records[0].assetId == "cccc" );
  REQUIRE( page.records[1].assetId == "aaaa" );
}

TEST_CASE( "OutputCatalog filters by time window", "[outputs][catalog]" )
{
  sicnu::outputs::OutputCatalog catalog;
  catalog.replaceRecords( {
    makeRecord( "task-1", "aaaa", 1000 ),
    makeRecord( "task-2", "bbbb", 2000 ),
    makeRecord( "task-3", "cccc", 3000 ),
  } );

  sicnu::outputs::OutputQuery query;
  query.fromMs = 1500;
  query.toMs = 2500;
  const auto page = catalog.query( query, 200, 0 );
  REQUIRE( page.total == 1 );
  REQUIRE( page.records.size() == 1 );
  REQUIRE( page.records[0].assetId == "bbbb" );
}

TEST_CASE( "OutputCatalog filters by state", "[outputs][catalog]" )
{
  sicnu::outputs::OutputCatalog catalog;
  catalog.replaceRecords( {
    makeRecord( "task-1", "aaaa", 1000, sicnu::outputs::OutputState::Temp ),
    makeRecord( "task-1", "bbbb", 2000, sicnu::outputs::OutputState::Committed ),
    makeRecord( "task-1", "cccc", 3000, sicnu::outputs::OutputState::Orphaned ),
  } );

  sicnu::outputs::OutputQuery query;
  query.executionId = "task-1";
  query.state = "temp";
  auto page = catalog.query( query, 200, 0 );
  REQUIRE( page.total == 1 );
  REQUIRE( page.records[0].assetId == "aaaa" );

  query.state = "orphaned";
  page = catalog.query( query, 200, 0 );
  REQUIRE( page.total == 1 );
  REQUIRE( page.records[0].assetId == "cccc" );
}

TEST_CASE( "OutputCatalog pagination caps at 200 and continues via cursor", "[outputs][catalog]" )
{
  sicnu::outputs::OutputCatalog catalog;
  std::vector<sicnu::outputs::OutputRecord> records;
  for ( int i = 0; i < 450; ++i )
    records.push_back( makeRecord( "task-1", "asset-" + std::to_string( i ), 1000 + i ) );
  catalog.replaceRecords( records );

  sicnu::outputs::OutputQuery query;
  query.executionId = "task-1";

  // A limit above the hard cap is clamped to 200.
  auto page = catalog.query( query, 10000, 0 );
  REQUIRE( page.records.size() == 200 );
  REQUIRE( page.total == 450 );
  REQUIRE( page.nextCursor == 200 );

  // Follow the cursor to the end.
  page = catalog.query( query, 200, page.nextCursor );
  REQUIRE( page.records.size() == 200 );
  REQUIRE( page.nextCursor == 400 );

  page = catalog.query( query, 200, page.nextCursor );
  REQUIRE( page.records.size() == 50 );
  REQUIRE( page.nextCursor == 0 );

  // Pages never overlap and stay ordered by completedAtMs desc.
  REQUIRE( page.records.back().assetId == "asset-0" );
}

TEST_CASE( "OutputCatalog finds a record by execution + asset id", "[outputs][catalog]" )
{
  sicnu::outputs::OutputCatalog catalog;
  catalog.replaceRecords( { makeRecord( "task-1", "aaaa", 1000 ) } );

  const auto found = catalog.find( "task-1", "aaaa" );
  REQUIRE( found.has_value() );
  REQUIRE( found->executionId == "task-1" );

  REQUIRE( !catalog.find( "task-1", "zzzz" ).has_value() );
  REQUIRE( !catalog.find( "task-9", "aaaa" ).has_value() );
}

TEST_CASE( "output_export copies files and writes a manifest with sha256", "[outputs][export]" )
{
  const auto dir = makeTempDir( "export-ok" );
  const auto sourceDir = dir / "src";
  writeFile( sourceDir / "a.tif", "AAA-content" );
  writeFile( sourceDir / "b.json", "{}" );

  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "aaaa", 1000 );
  a.path = ( sourceDir / "a.tif" ).string();
  sicnu::outputs::OutputRecord b = makeRecord( "task-2", "bbbb", 2000 );
  b.path = ( sourceDir / "b.json" ).string();

  const auto dest = dir / "out";
  const auto result = sicnu::outputs::exportOutputsToDirectory( { a, b }, dest.string(), {} );

  REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
  REQUIRE( result.copied == 2 );
  REQUIRE( result.missing == 0 );
  // Source base names are preserved in the export directory.
  REQUIRE( std::filesystem::exists( dest / "a.tif" ) );
  REQUIRE( readFile( dest / "a.tif" ) == "AAA-content" );
  REQUIRE( std::filesystem::exists( dest / "b.json" ) );

  // Manifest: schema + entry digest that matches the actual bytes.
  const std::string manifest = readFile( dest / "manifest.json" );
  REQUIRE( manifest.find( "sicnu.output-manifest/1" ) != std::string::npos );

  const auto parsed = sicnu::outputs::parseManifestJson( manifest );
  REQUIRE( parsed.has_value() );
  REQUIRE( parsed->schema == "sicnu.output-manifest/1" );
  REQUIRE( parsed->entries.size() == 2 );
  REQUIRE( parsed->entries[0].assetId == "aaaa" );
  REQUIRE( parsed->entries[0].sha256 == sicnu::outputs::sha256HexFile( ( sourceDir / "a.tif" ).string() ) );
  REQUIRE( parsed->entries[0].status == "ok" );
  REQUIRE( parsed->summary.copied == 2 );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export records missing sources and returns EXPORT_PARTIAL", "[outputs][export]" )
{
  const auto dir = makeTempDir( "export-partial" );
  const auto sourceDir = dir / "src";
  writeFile( sourceDir / "a.tif", "AAA" );

  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "aaaa", 1000 );
  a.path = ( sourceDir / "a.tif" ).string();
  sicnu::outputs::OutputRecord ghost = makeRecord( "task-2", "ghost", 2000 );
  ghost.path = ( sourceDir / "vanished.tif" ).string();

  const auto dest = dir / "out";
  const auto result = sicnu::outputs::exportOutputsToDirectory( { a, ghost }, dest.string(), {} );

  REQUIRE( result.status == sicnu::outputs::ExportStatus::Partial );
  REQUIRE( result.copied == 1 );
  REQUIRE( result.missing == 1 );

  const auto parsed = sicnu::outputs::parseManifestJson( readFile( dest / "manifest.json" ) );
  REQUIRE( parsed.has_value() );
  REQUIRE( parsed->entries.size() == 2 );
  const auto *ghostEntry = [&]
  {
    for ( const auto &entry : parsed->entries )
      if ( entry.assetId == "ghost" )
        return &entry;
    return static_cast<const sicnu::outputs::ManifestEntry *>( nullptr );
  }();
  REQUIRE( ghostEntry != nullptr );
  REQUIRE( ghostEntry->status == "missing" );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export refuses oversized exports before copying", "[outputs][export]" )
{
  const auto dir = makeTempDir( "export-toolarge" );
  const auto sourceDir = dir / "src";

  sicnu::outputs::OutputRecord big = makeRecord( "task-1", "big", 1000 );
  big.path = ( sourceDir / "big.tif" ).string();
  big.sizeBytes = 3LL * 1024 * 1024 * 1024; // > 2 GiB budget (file need not exist)

  sicnu::outputs::ExportOptions options;
  const auto result = sicnu::outputs::exportOutputsToDirectory( { big }, ( dir / "out" ).string(), options );
  REQUIRE( result.status == sicnu::outputs::ExportStatus::TooLarge );
  // Nothing was created.
  REQUIRE( !std::filesystem::exists( dir / "out" ) );

  // Too many files.
  std::vector<sicnu::outputs::OutputRecord> many;
  for ( int i = 0; i < 501; ++i )
  {
    sicnu::outputs::OutputRecord record = makeRecord( "task-1", "asset-" + std::to_string( i ), i );
    record.path = ( sourceDir / ( "f" + std::to_string( i ) + ".tif" ) ).string();
    many.push_back( record );
  }
  const auto resultMany = sicnu::outputs::exportOutputsToDirectory( many, ( dir / "out2" ).string(), {} );
  REQUIRE( resultMany.status == sicnu::outputs::ExportStatus::TooLarge );
  REQUIRE( !std::filesystem::exists( dir / "out2" ) );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export refuses an existing destination (no merge, no clobber)", "[outputs][export]" )
{
  const auto dir = makeTempDir( "export-exists" );
  const auto sourceDir = dir / "src";
  writeFile( sourceDir / "a.tif", "AAA" );
  std::filesystem::create_directories( dir / "out" );

  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "aaaa", 1000 );
  a.path = ( sourceDir / "a.tif" ).string();

  const auto result = sicnu::outputs::exportOutputsToDirectory( { a }, ( dir / "out" ).string(), {} );
  REQUIRE( result.status == sicnu::outputs::ExportStatus::InvalidDestination );
  REQUIRE( readFile( sourceDir / "a.tif" ) == "AAA" );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export treats a non-file source as a failed entry and stays partial", "[outputs][export]" )
{
  const auto dir = makeTempDir( "export-nonfile" );
  // The record's path is a DIRECTORY, not a regular file: export must not
  // copy it, must record the entry as missing and must stay EXPORT_PARTIAL.
  // The pseudo source lives one level under `dir` so the destination below
  // is a SIBLING of the governed directory (the overlap refusal must not
  // fire here — this case exercises the per-entry missing path).
  const auto governedDir = dir / "governed";
  const auto pseudoSource = governedDir / "not-a-file";
  std::filesystem::create_directories( pseudoSource );

  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "aaaa", 1000 );
  a.path = pseudoSource.string();

  const auto result = sicnu::outputs::exportOutputsToDirectory( { a }, ( dir / "out" ).string(), {} );
  REQUIRE( result.status == sicnu::outputs::ExportStatus::Partial );
  REQUIRE( result.copied == 0 );
  REQUIRE( result.entries.size() == 1 );
  REQUIRE( result.entries[0].ok == false );
  REQUIRE( result.entries[0].status == "missing" );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export refuses destinations overlapping the governed tree", "[outputs][export][overlap]" )
{
  const auto dir = makeTempDir( "export-overlap" );
  const auto sourceDir = dir / "governed";
  writeFile( sourceDir / "a.tif", "AAA" );
  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "aaaa", 1000 );
  a.path = ( sourceDir / "a.tif" ).string();

  // Destination INSIDE a governed source directory.
  const auto inside = sicnu::outputs::exportOutputsToDirectory(
      { a }, ( sourceDir / "out" ).string(), {} );
  REQUIRE( inside.status == sicnu::outputs::ExportStatus::InvalidDestination );
  REQUIRE( inside.error.find( "overlaps" ) != std::string::npos );
  REQUIRE( !std::filesystem::exists( sourceDir / "out" ) );

  // Destination is an ANCESTOR of a governed directory (would swallow it).
  const auto ancestor = sicnu::outputs::exportOutputsToDirectory( { a }, dir.string(), {} );
  REQUIRE( ancestor.status == sicnu::outputs::ExportStatus::InvalidDestination );
  REQUIRE( !std::filesystem::exists( dir / "manifest.json" ) );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "a symlinked destination cannot smuggle an export into the governed tree",
           "[outputs][export][overlap][symlink]" )
{
  const auto dir = makeTempDir( "export-symlink" );
  const auto sourceDir = dir / "governed";
  writeFile( sourceDir / "a.tif", "AAA" );
  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "aaaa", 1000 );
  a.path = ( sourceDir / "a.tif" ).string();

  // /link → governed; the destination /link/out does not exist, so a lexical
  // comparison would see no overlap. The weakly-canonical check must.
  const auto link = dir / "link";
  makeDirSymlinkOrSkip( sourceDir, link );
  const auto smuggled = sicnu::outputs::exportOutputsToDirectory(
      { a }, ( link / "out" ).string(), {} );
  REQUIRE( smuggled.status == sicnu::outputs::ExportStatus::InvalidDestination );
  // Nothing materialized behind the symlink either.
  REQUIRE( !std::filesystem::exists( sourceDir / "out" ) );

  // A dangling symlink destination cannot be classified safely: refuse
  // closed rather than guess.
  const auto dangling = dir / "dangling";
  makeDirSymlinkOrSkip( dir / "nowhere", dangling );
  const auto unsafe = sicnu::outputs::exportOutputsToDirectory(
      { a }, ( dangling / "out" ).string(), {} );
  REQUIRE( unsafe.status == sicnu::outputs::ExportStatus::InvalidDestination );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export measures unknown sizeBytes and refuses an over-budget file",
           "[outputs][export][budget]" )
{
  const auto dir = makeTempDir( "export-unknown-size" );
  const auto sourceDir = dir / "src";
  const std::string payload( 64, 'Q' );
  writeFile( sourceDir / "big.bin", payload );

  // sizeBytes 0 is unknown, not an empty file. The real 64-byte file is
  // larger than the tiny budget, so the run is TooLarge and the destination
  // is never published.
  sicnu::outputs::OutputRecord unknown = makeRecord( "task-1", "unk", 1000 );
  unknown.path = ( sourceDir / "big.bin" ).string();
  unknown.sizeBytes = 0;

  sicnu::outputs::ExportOptions options;
  options.maxTotalBytes = 8;
  const auto dest = dir / "out";
  const auto result = sicnu::outputs::exportOutputsToDirectory( { unknown }, dest.string(), options );
  REQUIRE( result.status == sicnu::outputs::ExportStatus::TooLarge );
  REQUIRE( !std::filesystem::exists( dest ) );
  for ( const auto &entry : std::filesystem::directory_iterator( dir ) )
    REQUIRE( entry.path().filename().string().find( ".exp-rs-export-" ) == std::string::npos );

  // A positive declared size that understates the file must still roll back
  // once the copied bytes exceed the budget. Nothing is published.
  sicnu::outputs::OutputRecord under = makeRecord( "task-1", "under", 1000 );
  under.path = ( sourceDir / "big.bin" ).string();
  under.sizeBytes = 4;
  const auto destUnder = dir / "out-under";
  const auto underResult =
      sicnu::outputs::exportOutputsToDirectory( { under }, destUnder.string(), options );
  REQUIRE( underResult.status == sicnu::outputs::ExportStatus::TooLarge );
  REQUIRE( !std::filesystem::exists( destUnder ) );
  REQUIRE( readFile( sourceDir / "big.bin" ) == payload );
  for ( const auto &entry : std::filesystem::directory_iterator( dir ) )
    REQUIRE( entry.path().filename().string().find( ".exp-rs-export-" ) == std::string::npos );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export does not copy a symlink source", "[outputs][export][symlink]" )
{
  const auto dir = makeTempDir( "export-symlink-source" );
  const auto sourceDir = dir / "src";
  const auto outside = dir / "outside";
  const std::string secret = "SYMLINK-TARGET-SECRET-BYTES";
  writeFile( outside / "secret.tif", secret );
  std::filesystem::create_directories( sourceDir );
  makeFileSymlinkOrSkip( outside / "secret.tif", sourceDir / "link.tif" );
  writeFile( sourceDir / "plain.txt", "plain-ok" );

  sicnu::outputs::OutputRecord link = makeRecord( "task-1", "link", 1000 );
  link.path = ( sourceDir / "link.tif" ).string();
  // Known size so the budget preflight is not the gate — the symlink itself
  // must be rejected and its target must not be followed.
  link.sizeBytes = static_cast<long long>( secret.size() );
  sicnu::outputs::OutputRecord plain = makeRecord( "task-1", "plain", 2000 );
  plain.path = ( sourceDir / "plain.txt" ).string();
  plain.sizeBytes = static_cast<long long>( std::string( "plain-ok" ).size() );

  const auto dest = dir / "out";
  const auto result = sicnu::outputs::exportOutputsToDirectory( { link, plain }, dest.string(), {} );
  REQUIRE( result.status == sicnu::outputs::ExportStatus::Partial );
  REQUIRE( result.copied == 1 );
  REQUIRE( result.missing == 1 );
  REQUIRE( result.entries.size() == 2 );
  REQUIRE( result.entries[0].ok == false );
  REQUIRE( result.entries[0].status == "missing" );
  REQUIRE( readFile( dest / "plain.txt" ) == "plain-ok" );
  REQUIRE( !std::filesystem::exists( dest / "link.tif" ) );
  REQUIRE( !std::filesystem::is_symlink( dest / "link.tif" ) );

  for ( const auto &entry : std::filesystem::recursive_directory_iterator( dest ) )
  {
    if ( !entry.is_regular_file() )
      continue;
    REQUIRE( readFile( entry.path() ).find( secret ) == std::string::npos );
  }

  std::filesystem::remove_all( dir );
}

TEST_CASE( "output_export keeps an artifact named manifest.json distinct from the manifest",
           "[outputs][export][manifest]" )
{
  const auto dir = makeTempDir( "export-manifest-name" );
  const auto sourceDir = dir / "src";
  const std::string artifact = "ARTIFACT-BYTES-NOT-THE-MANIFEST";
  writeFile( sourceDir / "manifest.json", artifact );

  sicnu::outputs::OutputRecord record = makeRecord( "task-1", "aaaa", 1000 );
  record.path = ( sourceDir / "manifest.json" ).string();
  record.sizeBytes = static_cast<long long>( artifact.size() );

  const auto dest = dir / "out";
  const auto result = sicnu::outputs::exportOutputsToDirectory( { record }, dest.string(), {} );
  REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
  REQUIRE( result.copied == 1 );
  REQUIRE( result.entries.size() == 1 );
  REQUIRE( result.entries[0].fileName != "manifest.json" );
  REQUIRE( result.entries[0].ok == true );

  const std::string manifest = readFile( dest / "manifest.json" );
  REQUIRE( manifest.find( "sicnu.output-manifest/1" ) != std::string::npos );
  REQUIRE( manifest.find( artifact ) == std::string::npos );

  const auto parsed = sicnu::outputs::parseManifestJson( manifest );
  REQUIRE( parsed.has_value() );
  REQUIRE( parsed->entries.size() == 1 );
  REQUIRE( parsed->entries[0].file == result.entries[0].fileName );
  REQUIRE( parsed->entries[0].file != "manifest.json" );
  REQUIRE( parsed->entries[0].status == "ok" );
  REQUIRE( std::filesystem::is_regular_file( dest / parsed->entries[0].file ) );
  REQUIRE( readFile( dest / parsed->entries[0].file ) == artifact );
  REQUIRE( parsed->entries[0].sha256 ==
           sicnu::outputs::sha256HexFile( ( dest / parsed->entries[0].file ).string() ) );
  // The manifest document was not mistaken for the artifact.
  REQUIRE( readFile( dest / "manifest.json" ).find( "sicnu.output-manifest/1" ) != std::string::npos );

  std::filesystem::remove_all( dir );
}

TEST_CASE( "parseManifestJson refuses type-mismatched manifests", "[outputs][export][manifest]" )
{
  // jsoncpp typed getters throw on a type mismatch; manifests are untrusted
  // input, so every field must be guarded (verify answers "malformed", the
  // CLI exits 2 — it never crashes).
  REQUIRE( !sicnu::outputs::parseManifestJson( R"({"schema": [], "entries": []})" ) );
  REQUIRE( !sicnu::outputs::parseManifestJson(
      R"({"schema": "sicnu.output-manifest/1", "destination": 5, "entries": []})" ) );
  REQUIRE( !sicnu::outputs::parseManifestJson(
      R"({"schema": "sicnu.output-manifest/1", "entries": [ {"assetId": [], "bytes": 0}]})" ) );
  REQUIRE( !sicnu::outputs::parseManifestJson(
      R"({"schema": "sicnu.output-manifest/1", "entries": [ {"bytes": "big"}]})" ) );
  REQUIRE( !sicnu::outputs::parseManifestJson(
      R"({"schema": "sicnu.output-manifest/1", "entries": "not-an-array"})" ) );
  REQUIRE( !sicnu::outputs::parseManifestJson(
      R"({"schema": "sicnu.output-manifest/1", "entries": [], "summary": {"copied": "x"}})" ) );
}

TEST_CASE( "verifyExportedTree refuses manifest file names that escape the tree",
           "[outputs][export][verify]" )
{
  const auto dir = makeTempDir( "export-verify-traversal" );
  const auto sourceDir = dir / "governed";
  const std::string secret = "TOP-SECRET-CONTENT";
  writeFile( sourceDir / "secret.tif", secret );

  // A hand-crafted manifest claiming a `..`-shaped entry: verifying it must
  // not stat/hash the outside file — it answers "unsafe file name".
  const auto exported = dir / "exported";
  std::filesystem::create_directories( exported );
  writeFile( exported / "manifest.json",
             R"({"schema": "sicnu.output-manifest/1", "destination": ")" +
                 jsonEscape( exported.string() ) +
                 R"(", "entries": [{"assetId": "x", "executionId": "task-1", )"
                 R"("file": "../governed/secret.tif", "sourcePath": "p", "bytes": 18, )"
                 R"("sha256": "00", "status": "ok"}], )"
                 R"("summary": {"total": 1, "copied": 1, "missing": 0, "bytes": 18}})" );

  const std::string mismatch = sicnu::outputs::verifyExportedTree( ( exported / "manifest.json" ).string() );
  REQUIRE( mismatch.find( "unsafe manifest file name" ) != std::string::npos );

  std::filesystem::remove_all( dir );
}

// R2-03 contract lock: the export seam converts every std::string path
// through sicnu::portable::pathFromUtf8, so a non-ASCII destination and
// source name land at the requested location instead of an ACP-mangled
// sibling (discriminating on Windows/MSVC; byte-identical on POSIX).
TEST_CASE( "output_export round-trips non-ASCII destination and source names",
           "[outputs][export][utf8]" )
{
  const auto dir = makeTempDir( "export-utf8" );
  const auto sourceDir = dir / "src";
  writeFile( sourceDir / "影像_α.tif", "NONASCII-content" );

  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "alpha", 1000 );
  a.path = sicnu::portable::pathToUtf8( sourceDir / "影像_α.tif" );

  const auto dest = dir / "导出目标";
  const auto result =
      sicnu::outputs::exportOutputsToDirectory( { a }, sicnu::portable::pathToUtf8( dest ), {} );

  REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
  REQUIRE( result.copied == 1 );
  // The payload landed at the requested destination, not a re-encoded one.
  REQUIRE( std::filesystem::exists( dest / "影像_α.tif" ) );
  REQUIRE( readFile( dest / "影像_α.tif" ) == "NONASCII-content" );
  // The manifest names the destination (UTF-8 bytes) and points at itself.
  const std::string manifest = readFile( dest / "manifest.json" );
  REQUIRE( manifest.find( "destination" ) != std::string::npos );
  REQUIRE( sicnu::portable::pathFromUtf8( result.manifestPath ) == dest / "manifest.json" );

  std::filesystem::remove_all( dir );
}

// R2-13 contract lock: a symlink planted at the staging-root level cannot
// capture the export. A planted symlink at the unpredictable ".exp-rs-export-*"
// leaf cannot be targeted deterministically, so this case proves the next
// best invariant: creation of the staging leaf never follows a symlink when
// one occupies the target name — creation is retried under a fresh suffix
// (observed here via a successful export beside a symlink bait at the root).
TEST_CASE( "output_export staging survives a symlink bait beside the destination",
           "[outputs][export][symlink]" )
{
  const auto dir = makeTempDir( "export-staging-bait" );
  const auto sourceDir = dir / "src";
  writeFile( sourceDir / "a.tif", "BAIT-SURVIVOR" );
  sicnu::outputs::OutputRecord a = makeRecord( "task-1", "bait", 1000 );
  a.path = ( sourceDir / "a.tif" ).string();

  // Dangling symlink bait sitting where staging leaves get created.
  const auto dest = dir / "out";
  std::filesystem::create_directory( dest.parent_path() );
  makeDirSymlinkOrSkip(
      dir / "nowhere", dest.parent_path() / ".exp-rs-export-bait" );

  const auto result = sicnu::outputs::exportOutputsToDirectory( { a }, dest.string(), {} );
  REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
  REQUIRE( result.copied == 1 );
  REQUIRE( std::filesystem::exists( dest / "a.tif" ) );
  // The bait never materialized into the published tree.
  REQUIRE_FALSE( std::filesystem::exists( dest / "nowhere" ) );

  std::filesystem::remove_all( dir );
}
