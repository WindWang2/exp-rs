// test_digest_wrappers_removed.cpp — wrapper-free digest surface pin.
//
// ADR 0218 + the standing-gates-green track: the repository's SHA-256 lives
// only in src/platform/digest.{h,cpp} (carried by the sicnu_digest target).
// The last three summary wrappers — the planner, preflight and
// repair_planner digest surfaces — are deleted; every caller names
// sicnu::digest directly and the repo's 16-char fingerprint form is a plain
// substr(0, 16). This suite pins the absence of the three header paths with
// __has_include and pins the exact digest/fingerprint behavior the deleted
// wrappers used to provide. ( Catch2, Qt-free, links sicnu_digest. )

#include <catch2/catch_test_macros.hpp>

#include "platform/digest.h"

#ifdef __has_include
static_assert( !__has_include( "planner/sha256_util.h" ),
               "planner digest wrapper must stay deleted (sicnu::digest is the only surface)" );
static_assert( !__has_include( "preflight/sha256.h" ),
               "preflight digest wrapper must stay deleted (sicnu::digest is the only surface)" );
static_assert( !__has_include( "repair_planner/repair_sha256.h" ),
               "repair_planner digest wrapper must stay deleted (sicnu::digest is the only surface)" );
#endif

#include <string>

namespace
{

// Former sicnu::planner::fingerprint16 / sicnu::preflight::shortDigest form,
// now spelled inline at every call site: first 16 lowercase hex chars.
std::string fingerprint16( const std::string &data )
{
  return sicnu::digest::sha256Hex( data ).substr( 0, 16 );
}

} // namespace

TEST_CASE( "digest: wrappers are gone, sicnu::digest is the only surface", "[digest][wrappers-removed]" )
{
  // FIPS 180-4 one-shot vectors through the surviving authority.
  CHECK( sicnu::digest::sha256Hex( std::string{} ) ==
         "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" );
  CHECK( sicnu::digest::sha256Hex( "abc" ) ==
         "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" );
}

TEST_CASE( "digest: the 16-char fingerprint form survives the wrapper deletion", "[digest][wrappers-removed]" )
{
  // Byte-equal to the deleted wrappers' outputs (planner fingerprint16,
  // preflight shortDigest): first 16 lowercase hex characters.
  CHECK( fingerprint16( "abc" ) == "ba7816bf8f01cfea" );
  CHECK( fingerprint16( "" ) == "e3b0c44298fc1c14" );
  CHECK( fingerprint16( "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq" ) == "248d6a61d20638b8" );
  CHECK( fingerprint16( "sicnu-preflight" ).size() == 16 );
}
