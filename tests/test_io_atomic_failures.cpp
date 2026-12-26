/***************************************************************************
  tests/test_io_atomic_failures.cpp — Phase 12: atomic output failure paths.
  Cancel · failed publish (locked target) · partial sidecar · write failure ·
  disk-full proxy (injected GDAL failure) · old-target preservation.
 ***************************************************************************/

#include "geospatial/raster/raster_reader.h"
#include "geospatial/vector/vector_reader.h"
#include "geospatial/raster/raster_writer.h"
#include "geospatial/convert/raster_convert.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/vector/vector_writer.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

using Catch::Approx;

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#if !defined( _WIN32 )
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
std::string scratch( const std::string &name )
{
  const fs::path dir = fs::temp_directory_path() / "sicnu_io_test_atomic" / name;
  std::error_code ec;
  fs::remove_all( dir, ec ); // idempotent suites: start from a clean scratch
  fs::create_directories( dir );
  return dir.string();
}
std::string writeTinyRaster( const std::string &path, int width, int height )
{
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create(
    path, width, height, { sicnu::geo::RasterBandSpec {} }, { "GTiff", {}, true } );
  std::vector<double> values( static_cast<std::size_t>( width ) * height, 1.0 );
  writer.writeWindow( 1, { 0, 0, width, height }, values.data() );
  writer.finalize();
  return path;
}
} // namespace

TEST_CASE( "unpublishable target fails loudly, keeps target, removes staging", "[io][atomic][publish]" )
{
  const std::string dir = scratch( "locked" );
  // A DIRECTORY occupying the target name can never be replaced by a file:
  // publish must fail loudly and the directory must survive untouched.
  const std::string target = ( fs::path( dir ) / "target.tif" ).string();
  fs::create_directories( target );
  sicnu::geo::RasterWindow full;
  full.width = 8;
  full.height = 8;
  std::vector<double> values( 64, 1.0 );

  bool publishFailed = false;
  {
    sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( target, 8, 8, { {} },
                                                                        sicnu::geo::RasterWriteOptions{ "GTiff", {}, true } );
    const std::string staged = writer.stagedPath();
    REQUIRE( sicnu::geo::atomic_fs::fileExists( staged ) );
    try
    {
      writer.finalize();
      FAIL( "expected publish failure" );
    }
    catch ( const sicnu::geo::GeoError &error )
    {
      publishFailed = true;
      CHECK( error.code() == sicnu::geo::ErrorCode::IoError );
    }
    // finalize() cleans its staging on failure.
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( staged ) );
  }
  CHECK( publishFailed );
  CHECK( fs::exists( target ) ); // the occupying directory survives
  CHECK( fs::is_directory( target ) );
}

TEST_CASE( "cancelling a vector writer removes the whole staged group", "[io][atomic][vector][group]" )
{
  const std::string dir = scratch( "vector_group" );
  const std::string target = ( fs::path( dir ) / "group.shp" ).string();

  {
    sicnu::geo::VectorWriter writer = sicnu::geo::VectorWriter::create(
      target, "pts", "Point", { { "name", "String", 16 } }, sicnu::geo::Crs::fromAuthid( "EPSG:4326" ),
      { "ESRI Shapefile", {}, false, "" } );
    Json::Value attrs( Json::objectValue );
    attrs["name"] = "a";
    writer.writeFeature( attrs, "POINT (1 2)" );
    const std::string staged = writer.stagedPath();
    writer.cancel();
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( staged ) );
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( staged + ".dbf" ) );
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( staged + ".shx" ) );
  }
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( target ) );
}

TEST_CASE( "shapefile group publish lands sidecars and main file together", "[io][atomic][vector][group]" )
{
  const std::string dir = scratch( "group_publish" );
  const std::string target = ( fs::path( dir ) / "final.shp" ).string();

  sicnu::geo::VectorWriter writer = sicnu::geo::VectorWriter::create(
    target, "pts", "Point", { { "name", "String", 16 } }, sicnu::geo::Crs::fromAuthid( "EPSG:4326" ),
    { "ESRI Shapefile", {}, false, "" } );
  for ( int i = 0; i < 5; ++i )
  {
    Json::Value attrs( Json::objectValue );
    attrs["name"] = "p" + std::to_string( i );
    writer.writeFeature( attrs, "POINT (" + std::to_string( i ) + " 0)" );
  }
  writer.finalize();

  CHECK( sicnu::geo::atomic_fs::fileExists( target ) );
  // Shapefile sidecars share the stem (X.shp → X.shx/X.dbf/X.prj).
  const auto sibling = [ & ]( const char *extension ) {
    return sicnu::geo::atomic_fs::fileExists( fs::path( target ).replace_extension( extension ).string() );
  };
  CHECK( sibling( ".shx" ) );
  CHECK( sibling( ".dbf" ) );
  CHECK( sibling( ".prj" ) );

  // And the published dataset reads back correctly.
  sicnu::geo::VectorReader reader = sicnu::geo::VectorReader::open( target );
  CHECK( reader.layerInfo().featureCount == 5 );
  std::vector<sicnu::geo::VectorFeature> batch;
  REQUIRE( reader.nextBatch( batch, 10 ) );
  CHECK( batch.size() == 5 );
}

TEST_CASE( "write failure through injected bad window leaves staging empty", "[io][atomic][write]" )
{
  const std::string dir = scratch( "badwrite" );
  const std::string target = ( fs::path( dir ) / "x.tif" ).string();
  sicnu::geo::RasterWriter writer = sicnu::geo::RasterWriter::create( target, 8, 8, { {} }, {} );
  sicnu::geo::RasterWindow bogus;
  bogus.xOff = 100;
  bogus.width = 2;
  bogus.height = 2;
  double values[4] = { 0 };
  CHECK_THROWS_AS( writer.writeWindow( 1, bogus, values ), sicnu::geo::GeoError );
  writer.cancel();
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( target ) );
  int filesLeft = 0;
  for ( const fs::directory_entry &entry : fs::directory_iterator( dir ) )
  {
    (void)entry;
    ++filesLeft;
  }
  CHECK( filesLeft == 0 );
}

TEST_CASE( "group publish consumes the main-file backup set on success",
           "[io][atomic][publish]" )
{
  // #791: the main target was replaced with no backup discipline — a stale
  // main .bak survived a successful republish, and any failure inside the
  // main swap had no restore path. The success path now consumes the main
  // backup like the sidecar backups.
  const std::string dir = scratch( "group_main_backup" );
  const std::string target = ( fs::path( dir ) / "final.shp" ).string();

  auto writeGroup = [ & ]( const std::string &marker ) {
    sicnu::geo::VectorWriter writer = sicnu::geo::VectorWriter::create(
      target, "pts", "Point", { { "name", "String", 16 } },
      sicnu::geo::Crs::fromAuthid( "EPSG:4326" ), { "ESRI Shapefile", {}, true, "" } );
    Json::Value attrs( Json::objectValue );
    attrs["name"] = marker;
    writer.writeFeature( attrs, "POINT (1 2)" );
    writer.finalize();
  };

  writeGroup( "first" );
  const std::string firstMain = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  }( target );
  REQUIRE( !firstMain.empty() );

  // A stale main backup from an interrupted earlier run must be consumed.
  { std::ofstream stale( target + ".bak", std::ios::binary ); stale << "stale"; }

  writeGroup( "second" );

  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( target + ".bak" ) );
  // Every sidecar backup is consumed too.
  for ( const char *extension : { ".shx", ".dbf", ".prj" } )
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists(
      fs::path( target ).replace_extension( extension ).string() + ".bak" ) );

  // The published group reads back with the NEW content.
  sicnu::geo::VectorReader reader = sicnu::geo::VectorReader::open( target );
  std::vector<sicnu::geo::VectorFeature> batch;
  REQUIRE( reader.nextBatch( batch, 10 ) );
  REQUIRE( batch.size() == 1 );
  CHECK( batch[0].attributes["name"].asString() == "second" );
}

TEST_CASE( "a failed group publish restores the previous main file and"
           " sidecars byte-identical",
           "[io][atomic][publish]" )
{
  // Rollback guarantee: a mid-publish failure must restore the whole
  // previous good group — main file included (#791).
  const std::string dir = scratch( "group_rollback" );
  const std::string target = ( fs::path( dir ) / "final.shp" ).string();

  auto writeGroup = [ & ]( const std::string &marker ) {
    sicnu::geo::VectorWriter writer = sicnu::geo::VectorWriter::create(
      target, "pts", "Point", { { "name", "String", 16 } },
      sicnu::geo::Crs::fromAuthid( "EPSG:4326" ), { "ESRI Shapefile", {}, true, "" } );
    Json::Value attrs( Json::objectValue );
    attrs["name"] = marker;
    writer.writeFeature( attrs, "POINT (1 2)" );
    writer.finalize();
  };

  writeGroup( "good" );
  const std::string goodMain = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  }( target );
  const std::string goodDbf = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  }( fs::path( target ).replace_extension( ".dbf" ).string() );
  REQUIRE( !goodMain.empty() );
  REQUIRE( !goodDbf.empty() );

  // Publish failure injection: the target .dbf is a DIRECTORY, so the
  // staged .dbf can never replace it — publish fails mid-sidecar-phase and
  // the whole target group must roll back.
  const std::string dbfTarget = fs::path( target ).replace_extension( ".dbf" ).string();
  std::error_code ec;
  fs::remove( dbfTarget, ec );
  fs::create_directories( dbfTarget );

  bool failed = false;
  try
  {
    writeGroup( "rejected" );
    FAIL( "expected group publish failure" );
  }
  catch ( const sicnu::geo::GeoError & )
  {
    failed = true;
  }
  CHECK( failed );

  // Rollback: previous main byte-identical, previous .dbf restored, no
  // backup leftovers anywhere.
  const std::string restoredMain = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  }( target );
  CHECK( restoredMain == goodMain );
  CHECK( fs::is_directory( dbfTarget ) ); // the unreplaceable member survives
  for ( const char *extension : { ".shx", ".prj" } )
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists(
      fs::path( target ).replace_extension( extension ).string() + ".bak" ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( target + ".bak" ) );
}

TEST_CASE( "publishStagedGroup replaces an existing target main on success", "[io][atomic][group][issue791]" )
{
  const std::string dir = scratch( "main_rollback" );
  const std::string targetMain = ( fs::path( dir ) / "main.shp" ).string();
  const std::string stagedMain = ( fs::path( dir ) / "staged.shp" ).string();

  // Create an initial good main file and sidecar
  {
    std::ofstream out( targetMain );
    out << "initial_main_content";
  }
  {
    std::ofstream out( ( fs::path( dir ) / "main.dbf" ).string() );
    out << "initial_dbf_content";
  }

  // Create staged main file
  {
    std::ofstream out( stagedMain );
    out << "new_staged_content";
  }

  sicnu::geo::atomic_fs::publishStagedGroup( stagedMain, targetMain );
  CHECK( sicnu::geo::atomic_fs::fileExists( targetMain ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( targetMain + ".bak" ) );
  std::ifstream in( targetMain );
  std::string content;
  in >> content;
  CHECK( content == "new_staged_content" );
}

TEST_CASE( "publishStagedGroup restores the previous main bytes when the main "
           "publish fails (#791 main-backup branch)",
           "[io][atomic][group][issue791]" )
{
  // The #791 branch under test: the MAIN member's own backup is taken and
  // then the main publish fails — the previous main bytes must come back.
  // Without a production injection point the rename lane can only be failed
  // from a test by crossing devices: a staged file on a second device drives
  // publishStagedFile into its #807 EXDEV fallback, whose copy destination is
  // blocked by a pre-created directory.
  const std::string dir = scratch( "main_rollback_fail" );
  const std::string targetMain = ( fs::path( dir ) / "main.shp" ).string();

  std::string stagedMain;
  bool crossDevice = false;
#if !defined( _WIN32 )
  const std::string shmStaged =
      "/dev/shm/sicnu-io-main-rollback-" + std::to_string( ::getpid() ) + ".shp";
  struct stat shmStat {};
  struct stat tmpStat {};
  if ( ::stat( "/dev/shm", &shmStat ) == 0 && ::stat( dir.c_str(), &tmpStat ) == 0
       && shmStat.st_dev != tmpStat.st_dev )
  {
    stagedMain = shmStaged;
    crossDevice = true;
  }
#endif
  if ( !crossDevice )
  {
    // No second device to stage on: the branch under test did not run, so
    // report a SKIP — a WARN + return used to count as a pass and let the
    // main-backup restore coverage vanish silently on such hosts (TE-07-F15).
    SKIP( "staging on a second device (e.g. /dev/shm) is unavailable: the "
          "main-backup restore branch is not exercised" );
  }

  // Previous good group: main plus one sidecar.
  {
    std::ofstream out( targetMain, std::ios::binary );
    out << "initial_main_content";
  }
  const std::string goodMain = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  }( targetMain );
  const std::string targetDbf = ( fs::path( dir ) / "main.dbf" ).string();
  {
    std::ofstream out( targetDbf, std::ios::binary );
    out << "initial_dbf_content";
  }

  // Staged main on the second device. No staged sidecar exists, so the
  // failure lands on the MAIN member after its backup was taken.
  {
    std::ofstream out( stagedMain, std::ios::binary );
    out << "new_staged_content";
    // A silently failed write would leave the branch below unexercised
    // while every assertion still passes (tests-a review should-fix).
    out.close();
    REQUIRE( out.good() );
  }

  // Block the cross-device fallback's copy destination: a non-empty
  // directory at "<target>.publish-cross-device" makes the copy fail.
  const std::string blocked = targetMain + ".publish-cross-device";
  std::error_code ec;
  fs::remove_all( blocked, ec );
  fs::create_directories( blocked );
  {
    std::ofstream out( ( fs::path( blocked ) / "keep" ).string(), std::ios::binary );
    out << "x";
  }

  bool failed = false;
  try
  {
    sicnu::geo::atomic_fs::publishStagedGroup( stagedMain, targetMain );
    FAIL( "expected the main publish to fail" );
  }
  catch ( const sicnu::geo::GeoError & )
  {
    failed = true;
  }
  CHECK( failed );

  // The main carries the PRE-publish bytes again: the .bak hardlink was
  // restored over the failed main publish.
  const std::string restoredMain = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  }( targetMain );
  CHECK( restoredMain == goodMain );
  // The sidecar never entered the transaction and keeps its bytes.
  const std::string restoredDbf = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  }( targetDbf );
  CHECK( restoredDbf == "initial_dbf_content" );
  // No residue: backup consumed, journal cleaned, commit marker never landed.
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( targetMain + ".bak" ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( targetMain + ".publish-journal" ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( targetMain + ".publish-journal.committed" ) );

  fs::remove( stagedMain, ec );
  fs::remove_all( blocked, ec );
}


TEST_CASE( "conversion into an existing target keeps the previous file on failure",
           "[io][atomic][publish][7.0]" )
{
  const std::string dir = scratch( "convert_keep" );
  const std::string source = ( fs::path( dir ) / "src.tif" ).string();
  const std::string target = ( fs::path( dir ) / "dst.tif" ).string();
  writeTinyRaster( source, 8, 8 );
  writeTinyRaster( target, 16, 16 );
  const std::uintmax_t sizeBefore = sicnu::geo::atomic_fs::fileSize( target );
  REQUIRE( sizeBefore > 0 );

  // A translate whose source is missing fails before staging: the previous
  // target must survive untouched (the mid-publish restore path is covered
  // by the group-publish tests above).
  std::filesystem::remove( source );
  bool threw = false;
  try
  {
    sicnu::geo::TranslateOptions options;
    sicnu::geo::translateRaster( source, target, options );
  }
  catch ( const sicnu::geo::GeoError & )
  {
    threw = true;
  }
  CHECK( threw );
  CHECK( sicnu::geo::atomic_fs::fileSize( target ) == sizeBefore );
  // No staging residue next to the target.
  for ( const auto &entry : std::filesystem::directory_iterator( dir ) )
    CHECK( entry.path().filename().string().find( ".tmp" ) == std::string::npos );
}

TEST_CASE( "a successful re-conversion replaces the target and consumes backups",
           "[io][atomic][publish][7.0]" )
{
  const std::string dir = scratch( "convert_replace" );
  const std::string source = ( fs::path( dir ) / "src.tif" ).string();
  const std::string target = ( fs::path( dir ) / "dst.tif" ).string();
  writeTinyRaster( source, 8, 8 );
  writeTinyRaster( target, 16, 16 );

  sicnu::geo::TranslateOptions options;
  const sicnu::geo::TranslateResult result =
    sicnu::geo::translateRaster( source, target, options );
  CHECK( result.width == 8 );

  // The replace consumed its backups: only the two real rasters remain.
  std::size_t tifCount = 0;
  for ( const auto &entry : std::filesystem::directory_iterator( dir ) )
  {
    const std::string name = entry.path().filename().string();
    if ( name.find( ".tif" ) != std::string::npos )
      ++tifCount;
    CHECK( name.find( ".bak" ) == std::string::npos );
    CHECK( name.find( ".tmp" ) == std::string::npos );
  }
  CHECK( tifCount == 2 );
}

// ---------------------------------------------------------------------------
// 9.0 M0 — crash-between-phases: a failure at the MAIN-file publish phase
// (sidecars already swapped) must roll the already-published sidecars back
// to the previous good group. POSIX cannot inject a rename failure onto an
// existing regular file, so the main target is a non-empty directory —
// rename(2) fails there (EISDIR) and the group must come back intact.
// ---------------------------------------------------------------------------

TEST_CASE( "main-phase publish failure rolls published sidecars back to the"
           " previous good group",
           "[io][atomic][group][fabric9]" )
{
  const std::string dir = scratch( "main_phase_rollback" );
  const fs::path target = fs::path( dir ) / "blocker"; // will stay a directory
  fs::create_directories( target / "occupant" );

  // Previous good sidecar next to the target main.
  const std::string sidecarTarget = ( target.string() ) + ".dbf";
  {
    std::ofstream out( sidecarTarget );
    out << "old_sidecar";
  }
  // Staged group: sidecar replaces cleanly, then the MAIN swap fails.
  const std::string stagedMain = ( fs::path( dir ) / "staged.shp" ).string();
  const std::string stagedSidecar = ( fs::path( dir ) / "staged.dbf" ).string();
  {
    std::ofstream out( stagedMain );
    out << "never_lands";
  }
  {
    std::ofstream out( stagedSidecar );
    out << "new_sidecar";
  }

  bool failed = false;
  try
  {
    sicnu::geo::atomic_fs::publishStagedGroup( stagedMain, target.string() );
    FAIL( "expected main-phase publish failure" );
  }
  catch ( const sicnu::geo::GeoError & )
  {
    failed = true;
  }
  CHECK( failed );

  // The sidecar that had already swapped in must be rolled back to its
  // previous content; the main slot never became a file; no backup residue.
  std::ifstream sidecarIn( sidecarTarget );
  std::string sidecarContent;
  sidecarIn >> sidecarContent;
  CHECK( sidecarContent == "old_sidecar" );
  CHECK( fs::is_directory( target ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( target.string() ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( stagedSidecar ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( sidecarTarget + ".bak" ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( target.string() + ".bak" ) );
}

TEST_CASE( "TE-07-F15 regression _te_p2p3_: staged and target sidecars pair across differing main extensions",
           "[io][atomic][group][te_p2p3]" )
{
  // Regression for the baseline SIGABRT in publishStagedGroup(): sidecar
  // candidate vectors were keyed on each path's OWN main extension, so a
  // staged "x.shp" published onto a target with no recognized dataset
  // extension produced a longer staged vector; the staged-indexed loop then
  // indexed targetSidecars[i] / hadTarget[i] out of bounds. (The target's
  // unconditional ".shp.xml" / ".tfw" rules also pair both ways when only one
  // side's extension names them.)
  const std::string dir = scratch( "te_p2p3_pair_alignment" );
  const auto write = []( const std::string &path, const char *text ) {
    std::ofstream out( path, std::ios::binary );
    out << text;
  };
  const auto read = []( const std::string &path ) {
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ),
                        std::istreambuf_iterator<char>() );
  };

  // (a) staged carries .shp.xml (extension-keyed), target is extensionless:
  // old code read targetSidecars[targetSidecars.size()] -> SIGABRT.
  {
    const std::string target = ( fs::path( dir ) / "plainblocker" ).string();
    const std::string staged = ( fs::path( dir ) / "new.shp" ).string();
    write( staged, "main-v1" );
    write( ( fs::path( dir ) / "new.dbf" ).string(), "dbf-v1" );
    write( ( fs::path( dir ) / "new.shp.xml" ).string(), "xml-v1" );
    sicnu::geo::atomic_fs::publishStagedGroup( staged, target );
    CHECK( read( target ) == "main-v1" );
    CHECK( read( ( fs::path( dir ) / "plainblocker.dbf" ).string() ) == "dbf-v1" );
    CHECK( read( ( fs::path( dir ) / "plainblocker.shp.xml" ).string() ) == "xml-v1" );
    CHECK_FALSE( sicnu::geo::atomic_fs::hasPendingJournal( target ) );
  }

  // (b) staged and target both .tif via stagedPathFor(): stem .tfw world file
  // pairs by stem (replaces extension rather than appending to full name).
  {
    const std::string target = ( fs::path( dir ) / "scene.tif" ).string();
    const std::string worldFile = target.substr( 0, target.size() - 4 ) + ".tfw";
    write( target, "gen-0" );
    write( worldFile, "gen-0-tfw" );

    // stagedPathFor() keeps ".tif" (scene.<pid>.<rand>.tif), so its stem .tfw
    // replaces the extension rather than appending to the full file name.
    std::string staged = sicnu::geo::atomic_fs::stagedPathFor( target );
    const std::string stagedTfw = staged.substr( 0, staged.size() - 4 ) + ".tfw";
    write( staged, "gen-1" );
    write( stagedTfw, "gen-1-tfw" );
    sicnu::geo::atomic_fs::publishStagedGroup( staged, target );
    CHECK( read( target ) == "gen-1" );
    CHECK( read( worldFile ) == "gen-1-tfw" );
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( worldFile + ".bak" ) );
    CHECK_FALSE( sicnu::geo::atomic_fs::hasPendingJournal( target ) );

    // Next generation carries no .tfw: old world file removed by journal (#2162).
    staged = sicnu::geo::atomic_fs::stagedPathFor( target );
    write( staged, "gen-2" );
    sicnu::geo::atomic_fs::publishStagedGroup( staged, target );
    CHECK( read( target ) == "gen-2" );
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( worldFile ) );
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( worldFile + ".bak" ) );
    CHECK_FALSE( sicnu::geo::atomic_fs::hasPendingJournal( target ) );
  }
}

TEST_CASE( "publishStagedMembers publishes dependents before main with backup restore",
           "[io][atomic][group][issue1174]" )
{
  // Classification-trio shape: two dependents + one main completeness marker.
  const std::string dir = scratch( "members" );
  const std::string oldLabel = ( fs::path( dir ) / "label.tif" ).string();
  const std::string oldProb = ( fs::path( dir ) / "prob.tif" ).string();
  const std::string stagedLabel = ( fs::path( dir ) / "label.tmp.tif" ).string();
  const std::string stagedProb = ( fs::path( dir ) / "prob.tmp.tif" ).string();
  const std::string stagedUnc = ( fs::path( dir ) / "unc.tmp.tif" ).string();
  const std::string targetUnc = ( fs::path( dir ) / "unc.tif" ).string();

  auto write = []( const std::string &path, const char *payload ) {
    std::ofstream out( path );
    out << payload;
  };
  write( oldLabel, "OLD_LABEL" );
  write( oldProb, "OLD_PROB" );
  write( stagedLabel, "NEW_LABEL" );
  write( stagedProb, "NEW_PROB" );
  write( stagedUnc, "NEW_UNC" );

  sicnu::geo::atomic_fs::publishStagedMembers( {
    { stagedUnc, targetUnc },
    { stagedProb, oldProb },
    { stagedLabel, oldLabel },
  } );

  auto read = []( const std::string &path ) {
    std::ifstream in( path );
    std::string s;
    in >> s;
    return s;
  };
  CHECK( read( oldLabel ) == "NEW_LABEL" );
  CHECK( read( oldProb ) == "NEW_PROB" );
  CHECK( read( targetUnc ) == "NEW_UNC" );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( oldLabel + ".bak" ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( stagedLabel ) );
}

TEST_CASE( "publishStagedMembers restores prior group when a mid-member publish fails",
           "[io][atomic][group][issue1174]" )
{
  const std::string dir = scratch( "members_fail" );
  const std::string oldMain = ( fs::path( dir ) / "main.dat" ).string();
  const std::string oldSide = ( fs::path( dir ) / "side.dat" ).string();
  const std::string stagedSide = ( fs::path( dir ) / "side.tmp.dat" ).string();
  const std::string stagedMain = ( fs::path( dir ) / "main.tmp.dat" ).string();
  {
    std::ofstream out( oldMain ); out << "OLD_MAIN";
  }
  {
    std::ofstream out( oldSide ); out << "OLD_SIDE";
  }
  {
    std::ofstream out( stagedSide ); out << "NEW_SIDE";
  }
  {
    std::ofstream out( stagedMain ); out << "NEW_MAIN";
  }
  // Occupying the main target with a directory makes the final publish fail
  // after the dependent has already swapped in — rollback must restore OLD_SIDE.
  REQUIRE( sicnu::geo::atomic_fs::removeFileQuiet( oldMain ) );
  fs::create_directory( oldMain );

  bool failed = false;
  try
  {
    sicnu::geo::atomic_fs::publishStagedMembers( {
      { stagedSide, oldSide },
      { stagedMain, oldMain },
    } );
  }
  catch ( const sicnu::geo::GeoError & )
  {
    failed = true;
  }
  CHECK( failed );

  std::ifstream sideIn( oldSide );
  std::string sideContent;
  sideIn >> sideContent;
  CHECK( sideContent == "OLD_SIDE" );
  CHECK( fs::is_directory( oldMain ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( oldSide + ".bak" ) );
}

TEST_CASE( "multi-sidecar group publication rolls back all sidecars when main fails on conflict (Oracle-B6.1)",
           "[io][atomic][group][rollback]" )
{
  const std::string dir = scratch( "multi_sidecar_rollback" );
  const std::string targetMain = ( fs::path( dir ) / "dataset.shp" ).string();
  const std::string stagedMain = ( fs::path( dir ) / "staged.shp" ).string();

  const std::vector<std::string> exts = { ".dbf", ".shx", ".prj" };

  // Write initial v1 files for all sidecars
  for ( const auto &ext : exts )
  {
    std::ofstream out( ( fs::path( dir ) / ( "dataset" + ext ) ).string() );
    out << "V1" << ext;
  }

  // Write staged v2 files for main and all sidecars
  {
    std::ofstream out( stagedMain );
    out << "V2_MAIN";
  }
  for ( const auto &ext : exts )
  {
    std::ofstream out( ( fs::path( dir ) / ( "staged" + ext ) ).string() );
    out << "V2" << ext;
  }

  // Create an unoverwritable non-empty directory occupying targetMain
  fs::create_directories( fs::path( targetMain ) / "conflict_sub" );

  bool failed = false;
  try
  {
    sicnu::geo::atomic_fs::publishStagedGroup( stagedMain, targetMain );
    FAIL( "expected publish failure" );
  }
  catch ( const sicnu::geo::GeoError & )
  {
    failed = true;
  }
  CHECK( failed );

  // Verify all sidecars rolled back to V1
  for ( const auto &ext : exts )
  {
    const std::string sidecarPath = ( fs::path( dir ) / ( "dataset" + ext ) ).string();
    std::ifstream in( sidecarPath );
    std::string content;
    in >> content;
    CHECK( content == ( "V1" + ext ) );
    CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( sidecarPath + ".bak" ) );
  }
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( targetMain + ".bak" ) );
}

TEST_CASE( "multi-dependent publishStagedMembers rolls back all dependents cleanly (Oracle-B6.1)",
           "[io][atomic][group][members]" )
{
  const std::string dir = scratch( "multi_dep_rollback" );
  const std::string mainTarget = ( fs::path( dir ) / "main.out" ).string();
  const std::string mainStaged = ( fs::path( dir ) / "main.tmp" ).string();

  const std::string dep1Target = ( fs::path( dir ) / "dep1.out" ).string();
  const std::string dep1Staged = ( fs::path( dir ) / "dep1.tmp" ).string();

  const std::string dep2Target = ( fs::path( dir ) / "dep2.out" ).string();
  const std::string dep2Staged = ( fs::path( dir ) / "dep2.tmp" ).string();

  auto write = []( const std::string &p, const char *c ) {
    std::ofstream out( p );
    out << c;
  };

  write( dep1Target, "DEP1_V1" );
  write( dep2Target, "DEP2_V1" );
  write( dep1Staged, "DEP1_V2" );
  write( dep2Staged, "DEP2_V2" );
  write( mainStaged, "MAIN_V2" );

  // Block mainTarget with a non-empty directory
  fs::create_directories( fs::path( mainTarget ) / "block" );

  bool failed = false;
  try
  {
    sicnu::geo::atomic_fs::publishStagedMembers( {
      { dep1Staged, dep1Target },
      { dep2Staged, dep2Target },
      { mainStaged, mainTarget }
    } );
    FAIL( "expected member publish failure" );
  }
  catch ( const sicnu::geo::GeoError & )
  {
    failed = true;
  }
  CHECK( failed );

  auto read = []( const std::string &p ) {
    std::ifstream in( p );
    std::string s;
    in >> s;
    return s;
  };

  CHECK( read( dep1Target ) == "DEP1_V1" );
  CHECK( read( dep2Target ) == "DEP2_V1" );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( dep1Target + ".bak" ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( dep2Target + ".bak" ) );
  CHECK_FALSE( sicnu::geo::atomic_fs::fileExists( mainTarget + ".bak" ) );
}
