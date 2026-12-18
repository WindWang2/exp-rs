/***************************************************************************
  tests/test_io_uri.cpp — Foundation 5.0: resource URI classification,
  identity vs display (credential redaction), local safety (traversal
  containment, long paths, Unicode), subdataset/VSI/STAC/in-memory kinds.
 ***************************************************************************/

#include "geospatial/remote/remote_identity_token.h"
#include "geospatial/util/resource_uri.h"

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using sicnu::geo::ResourceKind;
using sicnu::geo::ResourceUri;

namespace
{
std::string scratch( const std::string &name )
{
  const fs::path dir = fs::temp_directory_path() / "sicnu_io_test_uri" / name;
  std::error_code ec;
  fs::remove_all( dir, ec );
  fs::create_directories( dir );
  return dir.string();
}
} // namespace

TEST_CASE( "local paths classify by existence and shape", "[io][uri]" )
{
  const std::string dir = scratch( "local" );
  const std::string file = ( fs::path( dir ) / "scene.tif" ).string();
  { std::ofstream out( file ); out << "x"; }

  CAPTURE( dir, file );

  const ResourceUri parsedFile = ResourceUri::parse( file );
  REQUIRE( parsedFile.kind == ResourceKind::LocalFile );
  REQUIRE_FALSE( parsedFile.isRemote() );
  REQUIRE( parsedFile.isLocalPayload() );
  // Canonical form normalizes separators and drops trailing slashes.
  REQUIRE( parsedFile.canonical() == ResourceUri::parse( parsedFile.canonical() ).canonical() );

  const ResourceUri parsedDir = ResourceUri::parse( dir );
  REQUIRE( parsedDir.kind == ResourceKind::LocalDirectory );

  // Backslash spelling is the same identity as forward slashes.
  std::string backslashed = file;
  std::replace( backslashed.begin(), backslashed.end(), '/', '\\' );
#ifdef _WIN32
  REQUIRE( ResourceUri::parse( backslashed ).canonical() == parsedFile.canonical() );
#endif

  // Missing path: Invalid with a reason, never a silent classification.
  const ResourceUri missing = ResourceUri::parse( dir + "/definitely_missing.tif" );
  REQUIRE( missing.kind == ResourceKind::Invalid );
  REQUIRE_FALSE( missing.parseReason.empty() );

  // Empty input is invalid, not a crash.
  REQUIRE( ResourceUri::parse( std::string() ).kind == ResourceKind::Invalid );
}

TEST_CASE( "directory products are recognized by suffix and markers",
           "[io][uri][products]" )
{
  const std::string dir = scratch( "product" );
  const std::string safe = ( fs::path( dir ) / "S2A_MSIL1C_20260101T000000_N0400_R000_T00AAA_20260101T010000.SAFE" ).string();
  fs::create_directories( fs::path( safe ) / "GRANULE" / "L1C_T00AAA_A000000_20260101T010000" / "IMG_DATA" );
  REQUIRE( ResourceUri::parse( safe ).kind == ResourceKind::DirectoryProduct );

  // A plain directory with no product markers stays a plain directory.
  const std::string plain = ( fs::path( dir ) / "plain_folder" ).string();
  fs::create_directories( plain );
  REQUIRE( ResourceUri::parse( plain ).kind == ResourceKind::LocalDirectory );
}

#ifdef _WIN32
TEST_CASE( "Windows drives, UNC and long paths", "[io][uri][windows]" )
{
  const std::string dir = scratch( "windows" );
  REQUIRE( ResourceUri::parse( dir ).kind == ResourceKind::LocalDirectory );

  // Drive letter is not a URI scheme; drive-letter and UNC spellings parse as
  // local paths rather than scheme URIs.
  REQUIRE( ( dir.size() >= 2 && dir[1] == ':' ) );
  CHECK( ResourceUri::parse( "C:\\data\\x.tif" ).kind == ResourceKind::LocalFile );
  CHECK( ResourceUri::parse( "\\\\server\\share\\x.tif" ).kind == ResourceKind::LocalFile );

  // Unicode (Chinese) filename classifies as a local file. The foundation
  // contract is UTF-8 paths, so the fixture is created through u8path.
  const std::string unicodeFile = ( fs::path( dir ) / "\xE6\x95\xB0\xE6\x8D\xAE\xE5\xBD\xB1\xE5\x83\x8F.tif" ).string();
  {
    std::ofstream out( fs::u8path( unicodeFile ), std::ios::binary );
    out << "x";
  }
  REQUIRE( ResourceUri::parse( unicodeFile ).kind == ResourceKind::LocalFile );
  REQUIRE( ResourceUri::parse( unicodeFile ).canonical().find( "\xE6\x95\xB0\xE6\x8D\xAE" ) != std::string::npos );

  // Long-path helper: \\?\ prefix + backslashes, idempotent for UNC/extended.
  const std::string longPath = ResourceUri::toWindowsLongPath( dir );
  REQUIRE( longPath.rfind( "\\\\?\\", 0 ) == 0 );
  REQUIRE( longPath.find( '/' ) == std::string::npos );
  REQUIRE( ResourceUri::toWindowsLongPath( "\\\\server\\share\\x.tif" ) == "\\\\server\\share\\x.tif" );
}
#endif

TEST_CASE( "remote URLs classify, redact and preserve identity", "[io][uri][remote]" )
{
  // Plain https
  const ResourceUri plain = ResourceUri::parse( "https://example.com/data/scene.tif" );
  REQUIRE( plain.kind == ResourceKind::RemoteHttp );
  REQUIRE( plain.isRemote() );
  REQUIRE( plain.host == "example.com" );
  REQUIRE( plain.path == "/data/scene.tif" );
  REQUIRE( plain.display() == "https://example.com/data/scene.tif" );

  // Query strings survive identity.
  const std::string signedUrl =
    "https://example.com/cog.tif?X-Amz-Signature=SECRETVALUE&X-Amz-Expires=3600&x=y";
  const ResourceUri signed_ = ResourceUri::parse( signedUrl );
  REQUIRE( signed_.kind == ResourceKind::RemoteHttp );
  REQUIRE( signed_.canonical() == signedUrl ); // identity keeps everything
  REQUIRE( signed_.display().find( "SECRETVALUE" ) == std::string::npos );
  REQUIRE( signed_.display().find( "X-Amz-Signature=***" ) != std::string::npos );
  REQUIRE( signed_.display().find( "x=y" ) != std::string::npos ); // benign params stay

  // Userinfo is masked in display, kept in identity.
  const ResourceUri cred = ResourceUri::parse( "https://user:secret@example.com/f.tif" );
  REQUIRE( cred.display().find( "secret" ) == std::string::npos );
  REQUIRE( cred.display().find( "user:***@example.com" ) != std::string::npos );
  REQUIRE( cred.canonical().find( "secret" ) != std::string::npos );

  // Token without colon is also masked (#776)
  const ResourceUri tokenOnly = ResourceUri::parse( "https://SECRET_TOKEN@example.com/f.tif" );
  REQUIRE( tokenOnly.display().find( "SECRET_TOKEN" ) == std::string::npos );
  REQUIRE( tokenOnly.display().find( "***@example.com" ) != std::string::npos );

  // Non-HTTP URIs with credentials mask userinfo (#776)
  const ResourceUri s3Cred = ResourceUri::parse( "s3://KEY:SECRET_AWS_KEY@bucket/f.tif" );
  REQUIRE( s3Cred.display().find( "SECRET_AWS_KEY" ) == std::string::npos );

  // Additional credential query parameters are masked (#810)
  const ResourceUri queryCred = ResourceUri::parse( "https://example.com/f.tif?auth=SECRET_AUTH&bearer=SECRET_BEARER&access_key=SECRET_KEY&safe=1" );
  REQUIRE( queryCred.display().find( "SECRET_AUTH" ) == std::string::npos );
  REQUIRE( queryCred.display().find( "SECRET_BEARER" ) == std::string::npos );
  REQUIRE( queryCred.display().find( "SECRET_KEY" ) == std::string::npos );
  REQUIRE( queryCred.display().find( "safe=1" ) != std::string::npos );

  // Percent-encoded credential keys must not survive into the log line, and
  // a ';' separator hides the same keys. Benign pairs stay, masked pairs
  // keep their key ("key=***") instead of dropping the parameter.
  const ResourceUri encodedKey = ResourceUri::parse(
    "https://example.com/f.tif?%74oken=SECRETVALUE&safe=1" );
  REQUIRE( encodedKey.display().find( "SECRETVALUE" ) == std::string::npos );
  REQUIRE( encodedKey.display().find( "%74oken=***" ) != std::string::npos );
  REQUIRE( encodedKey.display().find( "safe=1" ) != std::string::npos );
  const ResourceUri encodedHyphen = ResourceUri::parse(
    "https://example.com/f.tif?X-Amz%2DSignature=SECRETVALUE&X-Amz-Expires=60" );
  REQUIRE( encodedHyphen.display().find( "SECRETVALUE" ) == std::string::npos );
  REQUIRE( encodedHyphen.display().find( "X-Amz-Expires=60" ) != std::string::npos );
  const ResourceUri semicolon = ResourceUri::parse(
    "https://example.com/f.tif?a=1;token=SECRETVALUE;b=2" );
  REQUIRE( semicolon.display().find( "SECRETVALUE" ) == std::string::npos );
  REQUIRE( semicolon.display().find( "token=***" ) != std::string::npos );
  REQUIRE( semicolon.display().find( "a=1" ) != std::string::npos );
  REQUIRE( semicolon.display().find( "b=2" ) != std::string::npos );

  // Percent-encoded path decodes for display only.
  const ResourceUri encoded = ResourceUri::parse( "https://example.com/%E6%95%B0%E6%8D%AE.tif" );
  REQUIRE( encoded.display().find( "\xE6\x95\xB0\xE6\x8D\xAE" ) != std::string::npos );
  REQUIRE( encoded.canonical() == "https://example.com/%E6%95%B0%E6%8D%AE.tif" );

  // Hostless URL is Invalid with a reason.
  REQUIRE( ResourceUri::parse( "https:///nohost.tif" ).kind == ResourceKind::Invalid );
}

TEST_CASE( "VSI handles classify and expose their payload", "[io][uri][vsi]" )
{
  const ResourceUri curl = ResourceUri::parse( "/vsicurl/https://example.com/a.tif" );
  REQUIRE( curl.kind == ResourceKind::VsiRemote );
  REQUIRE( curl.isRemote() );
  REQUIRE( curl.vsiPrefix == "/vsicurl" );
  REQUIRE( curl.remoteUrl() == "https://example.com/a.tif" );
  REQUIRE( curl.canonical() == "/vsicurl/https://example.com/a.tif" );

  const ResourceUri zip = ResourceUri::parse( "/vsizip/C:/data/bundle.zip/inner.tif" );
  REQUIRE( zip.kind == ResourceKind::VsiVirtual );
  REQUIRE_FALSE( zip.isRemote() );
  REQUIRE( zip.embeddedLocalPath() == "C:/data/bundle.zip/inner.tif" );

  // Windows spelling of a VSI payload canonicalizes identically.
  const ResourceUri zippedBack = ResourceUri::parse( "/vsizip/C:\\data\\bundle.zip\\inner.tif" );
  REQUIRE( zippedBack.canonical() == zip.canonical() );
}

TEST_CASE( "subdataset selectors parse with quoted and drive-letter payloads",
           "[io][uri][subdataset]" )
{
  const ResourceUri quoted = ResourceUri::parse( "NETCDF:\"C:/data/climate.nc\":temperature" );
  REQUIRE( quoted.kind == ResourceKind::Subdataset );
  REQUIRE( quoted.scheme == "NETCDF" );
  REQUIRE( quoted.path == "C:/data/climate.nc" );
  REQUIRE( quoted.fragment == "temperature" );
  REQUIRE( quoted.isLocalPayload() );
  REQUIRE( quoted.canonical() == "NETCDF:\"C:/data/climate.nc\":temperature" );

  // Unquoted with a Windows drive: the first ':' after the driver is the
  // selector boundary only when not followed by a path separator.
  const ResourceUri unquoted = ResourceUri::parse( "NETCDF:C:/data/x.nc:temp" );
  REQUIRE( unquoted.kind == ResourceKind::Subdataset );
  REQUIRE( unquoted.path == "C:/data/x.nc" );
  REQUIRE( unquoted.fragment == "temp" );

  // HDF5-style //variable selector.
  const ResourceUri hdf5 = ResourceUri::parse( "HDF5:\"D:/tile.h5\"://grid/reflectance" );
  REQUIRE( hdf5.kind == ResourceKind::Subdataset );
  REQUIRE( hdf5.path == "D:/tile.h5" );
  REQUIRE( hdf5.fragment == "//grid/reflectance" );

  // http:// keeps being a URL — the lowercase driver word is a scheme, and it
  // matched RemoteHttp earlier in the pipeline anyway.
  REQUIRE( ResourceUri::parse( "http://example.com/a.tif" ).kind == ResourceKind::RemoteHttp );
}

TEST_CASE( "stac and memory resources classify", "[io][uri][stac][memory]" )
{
  const ResourceUri stac = ResourceUri::parse( "stac://catalog/item-42" );
  REQUIRE( stac.kind == ResourceKind::StacAsset );

  const ResourceUri memory = ResourceUri::parse( "memory://scratch/derived.tif" );
  REQUIRE( memory.kind == ResourceKind::InMemory );
  REQUIRE( ResourceUri::parse( "/vsimem/scratch.tif" ).kind == ResourceKind::InMemory );
}

TEST_CASE( "resolveAgainst joins relatives and refuses traversal escapes",
           "[io][uri][security]" )
{
  const std::string base = scratch( "resolve" );

  const ResourceUri joined = ResourceUri::resolveAgainst( base, "sub/data.tif" );
  REQUIRE( joined.kind == ResourceKind::LocalFile );
  REQUIRE( joined.canonical() == ResourceUri::parse( base + "/sub/data.tif" ).canonical() );

  // Staying inside the base with ".." is fine ("a/b/../c.tif" → "a/c.tif").
  const ResourceUri inner = ResourceUri::resolveAgainst( base, "a/b/../c.tif" );
  REQUIRE( inner.kind == ResourceKind::LocalFile );
  REQUIRE( inner.canonical() == ResourceUri::parse( base + "/a/c.tif" ).canonical() );

  // Escaping the base is refused as Invalid with a reason.
  const ResourceUri escape = ResourceUri::resolveAgainst( base, "../outside.tif" );
  REQUIRE( escape.kind == ResourceKind::Invalid );
  REQUIRE( escape.parseReason.find( "escape" ) != std::string::npos );

  // A nested reference that climbs above the base is refused too.
  const ResourceUri deepEscape = ResourceUri::resolveAgainst( base, "a/../../outside.tif" );
  REQUIRE( deepEscape.kind == ResourceKind::Invalid );
  REQUIRE( deepEscape.parseReason.find( "escape" ) != std::string::npos );

  // Percent-encoded escapes (%2e%2e, %2E%2E) are refused (DEF-GEO-03).
  const ResourceUri pctEscape = ResourceUri::resolveAgainst( base, "%2e%2e/outside.tif" );
  REQUIRE( pctEscape.kind == ResourceKind::Invalid );
  REQUIRE( pctEscape.parseReason.find( "escape" ) != std::string::npos );

  const ResourceUri upperPctEscape = ResourceUri::resolveAgainst( base, "%2E%2E/outside.tif" );
  REQUIRE( upperPctEscape.kind == ResourceKind::Invalid );
  REQUIRE( upperPctEscape.parseReason.find( "escape" ) != std::string::npos );

  const ResourceUri mixedPctEscape = ResourceUri::resolveAgainst( base, "a/%2e%2e/%2e%2e/outside.tif" );
  REQUIRE( mixedPctEscape.kind == ResourceKind::Invalid );
  REQUIRE( mixedPctEscape.parseReason.find( "escape" ) != std::string::npos );

  // Absolute and remote references pass through untouched.
  const ResourceUri absolute = ResourceUri::resolveAgainst( base, "C:/other/x.tif" );
  REQUIRE( absolute.kind == ResourceKind::Invalid ); // does not exist, but was not joined
  REQUIRE( absolute.parseReason.find( "escape" ) == std::string::npos );
  const ResourceUri remote = ResourceUri::resolveAgainst( base, "https://example.com/x.tif" );
  REQUIRE( remote.kind == ResourceKind::RemoteHttp );
}

TEST_CASE( "kind names are stable strings", "[io][uri]" )
{
  REQUIRE( std::string( sicnu::geo::resourceKindName( ResourceKind::LocalFile ) ) == "local_file" );
  REQUIRE( std::string( sicnu::geo::resourceKindName( ResourceKind::RemoteHttp ) ) == "remote_http" );
  REQUIRE( std::string( sicnu::geo::resourceKindName( ResourceKind::VsiRemote ) ) == "vsi_remote" );
  REQUIRE( std::string( sicnu::geo::resourceKindName( ResourceKind::Subdataset ) ) == "subdataset" );
  REQUIRE( std::string( sicnu::geo::resourceKindName( ResourceKind::Invalid ) ) == "invalid" );
}

TEST_CASE( "display() masks token-only userinfo and non-HTTP credentials",
           "[io][uri][redaction]" )
{
  // #776: token-only userinfo (no colon) used to render verbatim, and
  // redaction was applied only to RemoteHttp — every other scheme with an
  // authority (s3://, gs://, postgres://, ftp://, signed VSI payloads)
  // leaked credentials through display().
  const auto displays = []( const std::string &raw ) {
    return ResourceUri::parse( raw ).display();
  };

  // Token-only https userinfo.
  const std::string tokenOnly = displays( "https://SECRET-TOKEN@data.example.com/x.tif" );
  CHECK( tokenOnly.find( "SECRET-TOKEN" ) == std::string::npos );
  CHECK( tokenOnly.find( "***@data.example.com" ) != std::string::npos );

  // user:password@ keeps the user, masks the password.
  const std::string userPass = displays( "https://bob:hunter2@data.example.com/x.tif" );
  CHECK( userPass.find( "hunter2" ) == std::string::npos );
  CHECK( userPass.find( "bob:***@" ) != std::string::npos );

  // s3:// path-style payload with embedded credentials in the path.
  const std::string s3 = displays( "/vsis3/bucket/key?X-Amz-Signature=abc123&expires=1" );
  CHECK( s3.find( "abc123" ) == std::string::npos );

  // A credential-shaped query on any scheme is masked (uniform pass).
  const std::string pg = displays( "/vsicurl/http://host/db?password=topsecret&x=1" );
  CHECK( pg.find( "topsecret" ) == std::string::npos );

  // Non-credential URLs survive display unchanged in their meaningful parts.
  const std::string plain = displays( "https://data.example.com/x.tif?band=2" );
  CHECK( plain.find( "band=2" ) != std::string::npos );
  CHECK( plain.find( "data.example.com/x.tif" ) != std::string::npos );
}

TEST_CASE( "credential query denylist covers the common signed-URL and"
           " OAuth keys",
           "[io][uri][redaction]" )
{
  // #810: auth/bearer/access_key and friends were missing from the
  // denylist and rendered in clear text.
  const auto queryDisplayed = []( const std::string &query ) {
    ResourceUri uri = ResourceUri::parse(
      "https://data.example.com/x.tif?" + query );
    const std::string displayed = uri.display();
    const std::size_t question = displayed.find( '?' );
    return displayed.substr( question + 1 );
  };
  for ( const char *key : { "auth", "bearer", "access_key", "aws_access_key_id",
                            "client_secret", "refresh_token", "session_token" } )
  {
    const std::string displayed =
      queryDisplayed( std::string( key ) + "=SECRETVALUE&keep=1" );
    INFO( "key: " << key );
    CHECK( displayed.find( "SECRETVALUE" ) == std::string::npos );
    CHECK( displayed.find( "keep=1" ) != std::string::npos );
  }
}

TEST_CASE( "percent-encoded '=' redacts credential query pairs only",
           "[io][uri][redaction]" )
{
  // No raw '=' used to skip the denylist, so "token%3DSECRET" stayed in the
  // log line. Decode that pair once and rewrite only a credential key.
  // A benign "%3D", a failed decode, and a raw '=' split stay byte-exact.
  const auto displayed = []( const std::string &raw ) {
    return ResourceUri::parse( raw ).display();
  };

  const std::string encoded =
    "https://data.example.com/x.tif?a=1;token%3DSECRET;file%3Dname";
  CHECK( displayed( encoded ) ==
         "https://data.example.com/x.tif?a=1;token=***;file%3Dname" );
  CHECK( ResourceUri::parse( encoded ).canonical() == encoded );

  // Raw '=' owns the split: "%3D" in the value is masked with the value,
  // "%3D" in a non-credential pair is not rewritten, and the stored key
  // (even if it contains "%3D") is not decoded on output.
  CHECK( displayed( "https://data.example.com/x.tif?token=sec%3Dret" ) ==
         "https://data.example.com/x.tif?token=***" );
  CHECK( displayed( "https://data.example.com/x.tif?band=sec%3Dret" ) ==
         "https://data.example.com/x.tif?band=sec%3Dret" );
  CHECK( displayed( "https://data.example.com/x.tif?to%3Dken=SECRET" ) ==
         "https://data.example.com/x.tif?to%3Dken=SECRET" );

  // A malformed escape fails the decode; the original pair is kept.
  const std::string malformed =
    "https://data.example.com/x.tif?token%3DSE%GCRET";
  CHECK( displayed( malformed ) == malformed );
}

TEST_CASE( "remote identity URL drops the same credential queries display redaction masks",
           "[io][uri][identity]" )
{
  // Display redaction splits on '&' and ';' and decodes a pair with no raw
  // '='. The identity URL must drop the whole query in those same cases,
  // and keep a query that has no credential key.
  const auto basis = []( const std::string &url ) {
    return sicnu::geo::remoteIdentityUrlBasis( url );
  };

  const std::string semicolon =
    basis( "https://example.com/data.tif?a=1;token=SECRETVALUE;b=2" );
  CHECK( semicolon.find( "SECRETVALUE" ) == std::string::npos );
  CHECK( semicolon == "https://example.com/data.tif" );

  const std::string encodedEquals =
    basis( "https://example.com/data.tif?token%3DSECRETVALUE" );
  CHECK( encodedEquals.find( "SECRETVALUE" ) == std::string::npos );
  CHECK( encodedEquals == "https://example.com/data.tif" );

  const std::string benign =
    basis( "https://example.com/data.tif?a=1;b=2&c=3" );
  CHECK( benign == "https://example.com/data.tif?a=1;b=2&c=3" );

  const std::string benignEncoded =
    basis( "https://example.com/data.tif?file%3Dname" );
  CHECK( benignEncoded == "https://example.com/data.tif?file%3Dname" );
}

TEST_CASE( "file:// URIs classify as local filesystem resources (Oracle-B1.1)",
           "[io][uri][file_scheme]" )
{
  // 1. file:///path/to/raster.tif
  const ResourceUri uri1 = ResourceUri::parse( "file:///path/to/raster.tif" );
  REQUIRE( uri1.kind == ResourceKind::LocalFile );
  REQUIRE( uri1.path == "/path/to/raster.tif" );
  REQUIRE_FALSE( uri1.isRemote() );
  REQUIRE( uri1.isLocalPayload() );

  // 2. file://localhost/data/test.tif
  const ResourceUri uri2 = ResourceUri::parse( "file://localhost/data/test.tif" );
  REQUIRE( uri2.kind == ResourceKind::LocalFile );
  REQUIRE( uri2.path == "/data/test.tif" );
  REQUIRE( uri2.host == "localhost" );

  // 3. file://server/share/test.tif (UNC mapping)
  const ResourceUri uri3 = ResourceUri::parse( "file://server/share/test.tif" );
  REQUIRE( uri3.kind == ResourceKind::LocalFile );
  REQUIRE( uri3.path == "//server/share/test.tif" );

  // 4. file:///C:/data/test.tif (Windows drive letter)
  const ResourceUri uri4 = ResourceUri::parse( "file:///C:/data/test.tif" );
  REQUIRE( uri4.kind == ResourceKind::LocalFile );
  REQUIRE( uri4.path == "C:/data/test.tif" );

  // 5. file://localhost/C:/data/test.tif
  const ResourceUri uri5 = ResourceUri::parse( "file://localhost/C:/data/test.tif" );
  REQUIRE( uri5.kind == ResourceKind::LocalFile );
  REQUIRE( uri5.path == "C:/data/test.tif" );

  // 6. Percent decoding: file:///path/to/my%20data%20file.tif
  const ResourceUri uri6 = ResourceUri::parse( "file:///path/to/my%20data%20file.tif" );
  REQUIRE( uri6.kind == ResourceKind::LocalFile );
  REQUIRE( uri6.path == "/path/to/my data file.tif" );

  // 7. Canonical roundtrip idempotency (P1-1 regression guard)
  CHECK( uri1.canonical() == "file:///path/to/raster.tif" );
  const ResourceUri roundtrip1 = ResourceUri::parse( uri1.canonical() );
  CHECK( roundtrip1.kind == ResourceKind::LocalFile );
  CHECK( roundtrip1.path == uri1.path );
  CHECK_FALSE( roundtrip1.path.rfind( "//", 0 ) == 0 ); // Must NOT turn into UNC share!

  CHECK( uri4.canonical() == "file:///C:/data/test.tif" );
  const ResourceUri roundtrip4 = ResourceUri::parse( uri4.canonical() );
  CHECK( roundtrip4.kind == ResourceKind::LocalFile );
  CHECK( roundtrip4.path == uri4.path );
}

TEST_CASE( "resolveAgainst preserves absolute file:// URIs without corruption (Thread #9, SEC-07)",
           "[io][uri][resolve][thread9]" )
{
  const std::string baseDir = "/home/user/project";

  // 1. Absolute POSIX file URI
  const ResourceUri res1 = ResourceUri::resolveAgainst( baseDir, "file:///var/data/scene.tif" );
  CHECK( res1.kind == ResourceKind::LocalFile );
  CHECK( res1.path == "/var/data/scene.tif" );
  CHECK( res1.raw == "file:///var/data/scene.tif" );
  CHECK( res1.path.find( "file:" ) == std::string::npos );

  // 2. Windows drive file URI
  const ResourceUri res2 = ResourceUri::resolveAgainst( baseDir, "file:///C:/data/scene.tif" );
  CHECK( res2.kind == ResourceKind::LocalFile );
  CHECK( res2.path == "C:/data/scene.tif" );
  CHECK( res2.path.find( "file:" ) == std::string::npos );

  // 3. Localhost file URI
  const ResourceUri res3 = ResourceUri::resolveAgainst( baseDir, "file://localhost/data/scene.tif" );
  CHECK( res3.kind == ResourceKind::LocalFile );
  CHECK( res3.path == "/data/scene.tif" );
  CHECK( res3.path.find( "file:" ) == std::string::npos );

  // 4. UNC file URI
  const ResourceUri res4 = ResourceUri::resolveAgainst( baseDir, "file://server/share/scene.tif" );
  CHECK( res4.kind == ResourceKind::LocalFile );
  CHECK( res4.path == "//server/share/scene.tif" );
  CHECK( res4.path.find( "file:" ) == std::string::npos );
}

TEST_CASE( "ResourceUri::parse handles case-insensitive localhost and loopback authorities (Thread #6)",
           "[io][uri][localhost][thread6]" )
{
  for ( const std::string &uriStr : { "file://localhost/data/test.tif",
                                      "file://LocalHost/data/test.tif",
                                      "file://LOCALHOST/data/test.tif",
                                      "file://localhost.localdomain/data/test.tif",
                                      "file://127.0.0.1/data/test.tif",
                                      "file://[::1]/data/test.tif",
                                      "file://::1/data/test.tif" } )
  {
    INFO( "Testing URI: " << uriStr );
    const ResourceUri uri = ResourceUri::parse( uriStr );
    CHECK( uri.kind == ResourceKind::LocalFile );
    CHECK( uri.path == "/data/test.tif" );
    CHECK_FALSE( uri.path.rfind( "//", 0 ) == 0 );
  }
}

TEST_CASE( "ResourceUri::parse rejects embedded NUL bytes and %00 in file URIs (Thread #7)",
           "[io][uri][security][nul_byte][thread7]" )
{
  // 1. %00 in path
  const ResourceUri uri1 = ResourceUri::parse( "file:///var/data/scene.tif%00.jpg" );
  CHECK( uri1.kind == ResourceKind::Invalid );
  CHECK( uri1.parseReason.find( "NUL" ) != std::string::npos );

  // 2. %00 path traversal attempt
  const ResourceUri uri2 = ResourceUri::parse( "file:///allowed/dir%00/../../etc/passwd" );
  CHECK( uri2.kind == ResourceKind::Invalid );

  // 3. Literal NUL byte in raw input
  const std::string rawWithNul = std::string( "file:///var/data/scene.tif" ) + '\0' + ".jpg";
  const ResourceUri uri3 = ResourceUri::parse( rawWithNul );
  CHECK( uri3.kind == ResourceKind::Invalid );
  CHECK( uri3.parseReason.find( "NUL" ) != std::string::npos );

  // 4. resolveAgainst rejects NUL byte in reference
  const ResourceUri resWithNul = ResourceUri::resolveAgainst( "/base", "file:///data/scene.tif%00.jpg" );
  CHECK( resWithNul.kind == ResourceKind::Invalid );
}

TEST_CASE( "ResourceUri preserves root slash in file:/// and canonicalizes file:// (Thread #19)",
           "[io][uri][canonical][root][thread19]" )
{
  // 1. Root POSIX file URI preservation
  const ResourceUri rootUri = ResourceUri::parse( "file:///" );
  CHECK( rootUri.kind == ResourceKind::LocalDirectory );
  CHECK( rootUri.path == "/" );
  CHECK( rootUri.canonical() == "file:///" );

  // Canonical roundtrip idempotency
  const ResourceUri roundtrip = ResourceUri::parse( rootUri.canonical() );
  CHECK( roundtrip.kind == ResourceKind::LocalDirectory );
  CHECK( roundtrip.path == "/" );
  CHECK( roundtrip.canonical() == "file:///" );

  // 2. file:// parses to root and canonicalizes to file:///
  const ResourceUri fileNoSlash = ResourceUri::parse( "file://" );
  CHECK( fileNoSlash.kind == ResourceKind::LocalDirectory );
  CHECK( fileNoSlash.path == "/" );
  CHECK( fileNoSlash.canonical() == "file:///" );

  // 3. Root directory on Windows drive
  const ResourceUri winRoot = ResourceUri::parse( "file:///C:/" );
  CHECK( winRoot.canonical() == "file:///C:/" );

  // 4. Windows drive root with host authority preserves trailing slash and roundtrip idempotency
  for ( const char *winHostRoot : { "file://localhost/C:/",
                                           "file://LOCALHOST/C:/",
                                           "file://127.0.0.1/C:/",
                                           "file://[::1]/C:/" } )
  {
    INFO( "Testing winHostRoot: " << winHostRoot );
    const ResourceUri uri = ResourceUri::parse( winHostRoot );
    CHECK( uri.path == "C:/" );
    CHECK( uri.canonical() == winHostRoot );

    const ResourceUri rt = ResourceUri::parse( uri.canonical() );
    CHECK( rt.path == "C:/" );
    CHECK( rt.canonical() == winHostRoot );
  }
}

TEST_CASE( "resolveAgainst prevents traversal bypass via single-dot and relative file URIs",
           "[io][uri][resolve][security][challenger]" )
{
  const std::string base = "/data/repo/project";

  // 1. Single-dot traversal bypasses (CWE-22)
  const ResourceUri dotDot = ResourceUri::resolveAgainst( base, "./.." );
  CHECK( dotDot.kind == ResourceKind::Invalid );
  CHECK( dotDot.parseReason.find( "traversal" ) != std::string::npos );

  const ResourceUri dotDotFile = ResourceUri::resolveAgainst( base, "./../outside.tif" );
  CHECK( dotDotFile.kind == ResourceKind::Invalid );
  CHECK( dotDotFile.parseReason.find( "traversal" ) != std::string::npos );

  const ResourceUri nestedDotEscape = ResourceUri::resolveAgainst( base, "sub/./../../outside.tif" );
  CHECK( nestedDotEscape.kind == ResourceKind::Invalid );
  CHECK( nestedDotEscape.parseReason.find( "traversal" ) != std::string::npos );

  // 2. Normal dot references resolve cleanly without embedded '.'
  const ResourceUri dotFile = ResourceUri::resolveAgainst( base, "./raster.tif" );
  CHECK( dotFile.kind == ResourceKind::LocalFile );
  CHECK( dotFile.path == "/data/repo/project/raster.tif" );
  CHECK( dotFile.path.find( "/./" ) == std::string::npos );

  const ResourceUri dotDir = ResourceUri::resolveAgainst( base, "." );
  CHECK( dotDir.kind == ResourceKind::LocalFile );
  CHECK( dotDir.path == "/data/repo/project" );

  // 3. Relative file: URIs resolve cleanly without scheme in folder name
  const ResourceUri relFile = ResourceUri::resolveAgainst( base, "file:sub/raster.tif" );
  CHECK( relFile.kind == ResourceKind::LocalFile );
  CHECK( relFile.path == "/data/repo/project/sub/raster.tif" );
  CHECK( relFile.path.find( "file:" ) == std::string::npos );

  const ResourceUri relFileDot = ResourceUri::resolveAgainst( base, "file:./sub/raster.tif" );
  CHECK( relFileDot.kind == ResourceKind::LocalFile );
  CHECK( relFileDot.path == "/data/repo/project/sub/raster.tif" );
  CHECK( relFileDot.path.find( "file:" ) == std::string::npos );

  // 4. Relative file: traversal is blocked
  const ResourceUri relFileEscape = ResourceUri::resolveAgainst( base, "file:../outside.tif" );
  CHECK( relFileEscape.kind == ResourceKind::Invalid );
  CHECK( relFileEscape.parseReason.find( "traversal" ) != std::string::npos );

  const ResourceUri relFileNestedEscape = ResourceUri::resolveAgainst( base, "file:sub/../../outside.tif" );
  CHECK( relFileNestedEscape.kind == ResourceKind::Invalid );
  CHECK( relFileNestedEscape.parseReason.find( "traversal" ) != std::string::npos );
}
