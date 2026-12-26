// test_digest_unification.cpp — ADR 0218 unification pin.
//
// One SHA-256 implementation lives in src/platform/digest.{h,cpp}; every
// former carry-around (geospatial, faultlab, grader, lab, planner,
// preflight, repair_planner, verify, the export vault's HMAC/PBKDF2 stack,
// the export archive, the operators artifact digest and the plugin
// packager) now either wraps it or calls it directly. This suite pins the
// authority against the FIPS 180-4 / RFC 4231 / RFC 7914 vectors and then
// proves every legacy entry point produces byte-identical digests on the
// same inputs — including the empty input, block-boundary lengths and
// chunked vs one-shot updates.
//
// Pure C++ (Catch2 + jsoncpp): the platform digest TU is linked in, and the
// outputs-vault / artifact-digest TUs are compiled in (both Qt-free after
// the unification), so the test exercises the real production code paths.

#include <catch2/catch_test_macros.hpp>

#include "platform/digest.h"

// Legacy entry points (inline wrappers or direct sicnu::digest call sites).
#include "faultlab/util/sha256.h"
#include "grader/grader_sha256.h"
#include "lab/sha256.h"
#include "operators/framework/artifact_digest.h"
#include "planner/sha256_util.h"
#include "preflight/sha256.h"
#include "processing/framework/output_crypto.h"
#include "repair_planner/repair_sha256.h"
#include "verify/verify_sha256.h"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

std::string toHexManual( const std::vector<unsigned char> &bytes )
{
  static const char *digits = "0123456789abcdef";
  std::string out;
  for ( const unsigned char b : bytes )
  {
    out += digits[b >> 4];
    out += digits[b & 0x0F];
  }
  return out;
}

// Deterministic pseudo bytes of any length (no <random> state drift).
std::string bytesOfLength( std::size_t n )
{
  std::string s;
  s.reserve( n );
  for ( std::size_t i = 0; i < n; ++i )
    s += static_cast<char>( ( i * 31 + 7 ) % 251 );
  return s;
}

std::vector<unsigned char> chunkBytes( const std::string &s, std::size_t chunk )
{
  sicnu::digest::Sha256 hash;
  for ( std::size_t i = 0; i < s.size(); i += chunk )
    hash.update( s.data() + i, std::min( chunk, s.size() - i ) );
  return hash.finalize();
}

} // namespace

TEST_CASE( "digest: FIPS 180-4 known answers", "[digest][unification]" )
{
  REQUIRE( sicnu::digest::sha256Hex( std::string{} ) ==
           "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" );
  REQUIRE( sicnu::digest::sha256Hex( "abc" ) ==
           "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad" );
  REQUIRE( sicnu::digest::sha256Hex( "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq" ) ==
           "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1" );
  REQUIRE( sicnu::digest::sha256Hex(
               "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopjklmnopq"
               "klmnopqrlmnopqrsmnopqrstnopqrstu" ) ==
           "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1" );

  // One million 'a' — fed in 997-byte chunks (a chunk size that straddles
  // the 64-byte block).
  sicnu::digest::Sha256 hash;
  const std::string block( 997, 'a' );
  std::size_t fed = 0;
  while ( fed < 1000000 )
  {
    const std::size_t take = std::min<std::size_t>( block.size(), 1000000 - fed );
    hash.update( block.data(), take );
    fed += take;
  }
  REQUIRE( hash.finalizeHex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0" );
}

TEST_CASE( "digest: block boundaries — chunked equals one-shot", "[digest][unification]" )
{
  for ( const std::size_t n : { 0u, 1u, 3u, 54u, 55u, 56u, 57u, 63u, 64u, 65u, 111u, 112u, 119u,
                                120u, 127u, 128u, 129u, 1000u } )
  {
    const std::string input = bytesOfLength( n );
    const std::string oneShot = sicnu::digest::sha256Hex( input );
    CAPTURE( n, oneShot );
    for ( const std::size_t chunk : { 1u, 7u, 63u, 64u, 65u, 128u } )
      REQUIRE( toHexManual( chunkBytes( input, chunk ) ) == oneShot );
    // Raw-byte and hex entries agree.
    const std::vector<unsigned char> raw = sicnu::digest::sha256Bytes( input.data(), input.size() );
    REQUIRE( toHexManual( raw ) == oneShot );
    REQUIRE( sicnu::digest::sha256Hex( input.data(), input.size() ) == oneShot );

    // The allocation-free stack form (key-derivation paths) writes the same
    // 32 bytes as the vector form, at every block-boundary length.
    sicnu::digest::Sha256 stackForm;
    stackForm.update( input );
    unsigned char out[32] = {};
    stackForm.finalize( out );
    REQUIRE( std::vector<unsigned char>( out, out + 32 ) == raw );
  }
}

TEST_CASE( "digest: streaming state — reuse and copyable midstate", "[digest][unification]" )
{
  const std::string a = bytesOfLength( 100 );
  const std::string b = bytesOfLength( 233 );

  sicnu::digest::Sha256 hash;
  hash.update( a );
  (void) hash.finalize();          // resets
  hash.update( b );
  REQUIRE( hash.finalizeHex() == sicnu::digest::sha256Hex( b ) );

  // HMAC-style midstate: copy after update, both halves finish identically
  // to a fresh single update of the concatenation.
  sicnu::digest::Sha256 base;
  base.update( a );
  sicnu::digest::Sha256 copy = base;
  copy.update( b );
  sicnu::digest::Sha256 whole;
  whole.update( a + b );
  REQUIRE( copy.finalizeHex() == whole.finalizeHex() );
  REQUIRE( toHexManual( sicnu::digest::sha256Bytes( a.data(), a.size() ) ) ==
           sicnu::digest::sha256Hex( a ) );
}

TEST_CASE( "digest: every legacy entry point agrees with the authority", "[digest][unification]" )
{
  for ( const std::size_t n : { 0u, 1u, 55u, 56u, 57u, 64u, 65u, 200u } )
  {
    const std::string input = bytesOfLength( n );
    const std::string expected = sicnu::digest::sha256Hex( input );
    CAPTURE( n, expected );
    REQUIRE( sicnu::faultlab::sha256Hex( input ) == expected );
    REQUIRE( sicnu::faultlab::sha256Hex( input.data(), input.size() ) == expected );
    REQUIRE( sicnu::grader::sha256Hex( input ) == expected );
    REQUIRE( sicnu::lab::sha256Hex( std::string_view{ input } ) == expected );
    REQUIRE( sicnu::planner::sha256Hex( input ) == expected );
    REQUIRE( sicnu::preflight::sha256Hex( input ) == expected );
    REQUIRE( sicnu::repair::sha256Hex( input ) == expected );
    REQUIRE( sicnu::verify::sha256Hex( input ) == expected );
    REQUIRE( sicnu::verify::sha256Hex(
                 reinterpret_cast<const std::uint8_t *>( input.data() ), input.size() ) == expected );
    std::uint8_t raw[32];
    sicnu::outputs::sha256Bytes(
        reinterpret_cast<const std::uint8_t *>( input.data() ), input.size(), raw );
    REQUIRE( toHexManual( std::vector<unsigned char>( raw, raw + 32 ) ) == expected );
  }

  // The repo fingerprint form is the 16-char prefix.
  const std::string input = bytesOfLength( 77 );
  REQUIRE( sicnu::planner::fingerprint16( input ) == sicnu::digest::sha256Hex( input ).substr( 0, 16 ) );
  REQUIRE( sicnu::preflight::shortDigest( input ) == sicnu::digest::sha256Hex( input ).substr( 0, 16 ) );
  // Streaming hex entry (grader used hexDigest(), lab used finalizeHex()).
  sicnu::digest::Sha256 stream;
  stream.update( input );
  REQUIRE( stream.finalizeHex() == sicnu::digest::sha256Hex( input ) );
}

TEST_CASE( "digest: file digests — outputs::sha256FileBytes and operators::artifactSha256Hex",
           "[digest][unification]" )
{
  const std::filesystem::path dir = std::filesystem::temp_directory_path() /
                                    "sicnu_test_digest_unification";
  std::filesystem::create_directories( dir );
  const std::string payload = bytesOfLength( 150000 ); // spans many blocks
  const std::string file = ( dir / "artifact.bin" ).string();
  {
    std::ofstream out( file, std::ios::binary );
    out.write( payload.data(), static_cast<std::streamsize>( payload.size() ) );
  }
  const std::string expected = sicnu::digest::sha256Hex( payload );

  std::uint8_t raw[32];
  REQUIRE( sicnu::outputs::sha256FileBytes( file, raw ) );
  REQUIRE( toHexManual( std::vector<unsigned char>( raw, raw + 32 ) ) == expected );
  REQUIRE( sicnu::operators::artifactSha256Hex( file ) == expected );
  REQUIRE( sicnu::operators::artifactSha256Hex( file + ".missing" ).empty() );
  std::error_code ec;
  std::filesystem::remove_all( dir, ec );
}

TEST_CASE( "digest: HMAC-SHA256 and PBKDF2 published vectors", "[digest][unification]" )
{
  // RFC 4231 test case 2.
  const std::string key = "Jefe";
  const std::string data = "what do ya want for nothing?";
  sicnu::outputs::HmacSha256 hmac( reinterpret_cast<const std::uint8_t *>( key.data() ), key.size() );
  hmac.update( data.data(), data.size() );
  std::uint8_t mac[32];
  hmac.final( mac );
  REQUIRE( toHexManual( std::vector<unsigned char>( mac, mac + 32 ) ) ==
           "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843" );

  // RFC 7914 §11 PBKDF2-HMAC-SHA256 vector (c = 1, dkLen = 64).
  std::uint8_t dk[64];
  sicnu::outputs::pbkdf2HmacSha256( reinterpret_cast<const std::uint8_t *>( "passwd" ), 6,
                                    reinterpret_cast<const std::uint8_t *>( "salt" ), 4, 1, dk,
                                    sizeof( dk ) );
  REQUIRE( toHexManual( std::vector<unsigned char>( dk, dk + sizeof( dk ) ) ) ==
           "55ac046e56e3089fec1691c22544b605"
           "f94185216dde0465e68b9d57c20dacbc49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783" );
}
