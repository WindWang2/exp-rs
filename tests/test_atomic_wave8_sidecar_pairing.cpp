// test_atomic_wave8_sidecar_pairing.cpp — wave8 regression for the
// publishStagedGroup sidecar index-pairing out-of-bounds write and
// cross-member mis-pairing.
//
// Root cause: sidecarsFor() has extension-dependent conditional entries
// (.shp.xml, .tfw, .jgw/.jpw), so sidecarsFor(stagedMain) and
// sidecarsFor(targetMain) have DIFFERENT lengths whenever the staged and
// target main files carry different extensions (e.g. staged.shp has 16
// entries, extensionless target "grid" has 15). publishStagedGroup sized
// hadTarget from targetSidecars.size() but indexed it (and targetSidecars[i])
// by stagedSidecars.size(), while pairing stagedSidecars[i] with
// targetSidecars[i] positionally — cross-filling different suffix slots and
// writing out of bounds.
#include <catch2/catch_test_macros.hpp>

#include "geospatial/util/atomic_fs.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
namespace fs = std::filesystem;

fs::path freshDir( const std::string &tag )
{
  const fs::path dir = fs::temp_directory_path() / ( "sicnu_wave8_pair_" + tag );
  std::error_code ec;
  fs::remove_all( dir, ec );
  fs::create_directories( dir );
  return dir;
}

void writeText( const std::string &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary | std::ios::trunc );
  out << text;
  out.close();
}

std::string readText( const std::string &path )
{
  std::ifstream in( path, std::ios::binary );
  return std::string( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
}

} // namespace

TEST_CASE( "wave8: group publish pairs sidecars by slot, never by raw vector position",
           "[wave8][atomic][group][pairing]" )
{
  const fs::path dir = freshDir( "diff_ext" );
  const std::string target = ( dir / "grid" ).string(); // no main extension -> 15 target slots
  const std::string staged = ( dir / "s.shp" ).string(); // .shp -> .shp.xml extra slot

  // Pre-existing target sidecars.
  writeText( target, "OLD_MAIN" );
  writeText( target + ".aux", "OLD_AUX" );
  writeText( target + ".aux.xml", "OLD_AUXXML" );

  // Staged sidecars: .aux (must land on target .aux, never cross-fill .aux.xml)
  // and .shx (stem sidecar of staged .shp).
  writeText( staged, "STAGED_MAIN" );
  writeText( staged + ".aux", "STAGED_AUX" );
  writeText( ( dir / "s.shx" ).string(), "STAGED_SHX" );

  sicnu::geo::atomic_fs::publishStagedGroup( staged, target );

  CHECK( readText( target ) == "STAGED_MAIN" );
  CHECK( readText( target + ".aux" ) == "STAGED_AUX" );
  CHECK( readText( ( dir / "grid.shx" ).string() ) == "STAGED_SHX" );
  // Target .aux.xml had no staged .aux.xml counterpart: retired by deletion,
  // NEVER overwritten with the .aux member's bytes (the cross-pairing symptom).
  CHECK_FALSE( fs::exists( target + ".aux.xml" ) );

  CHECK_FALSE( sicnu::geo::atomic_fs::hasPendingJournal( target ) );
  CHECK_FALSE( fs::exists( target + ".bak" ) );
  CHECK_FALSE( fs::exists( target + ".aux.bak" ) );

  std::error_code ec;
  fs::remove_all( dir, ec );
}

TEST_CASE( "wave8: group publish treats stem world files (X.tif -> X.tfw) as group slots",
           "[wave8][atomic][group][worldfile]" )
{
  const fs::path dir = freshDir( "worldfile" );
  const std::string target = ( dir / "r.tif" ).string();
  const std::string targetTfw = ( dir / "r.tfw" ).string();

  writeText( target, "gen0-main" );
  writeText( targetTfw, "gen0-tfw" );

  const std::string staged = sicnu::geo::atomic_fs::stagedPathFor( target );
  const std::string stagedTfw = fs::path( staged ).replace_extension( ".tfw" ).string();
  writeText( staged, "gen1-main" );
  writeText( stagedTfw, "gen1-tfw" );

  sicnu::geo::atomic_fs::publishStagedGroup( staged, target );

  CHECK( readText( target ) == "gen1-main" );
  CHECK( readText( targetTfw ) == "gen1-tfw" );
  CHECK_FALSE( fs::exists( target + ".tfw" ) ); // never g.tif.tfw
  CHECK_FALSE( fs::exists( stagedTfw ) ); // consumed by rename
  CHECK_FALSE( sicnu::geo::atomic_fs::hasPendingJournal( target ) );

  std::error_code ec;
  fs::remove_all( dir, ec );
}
