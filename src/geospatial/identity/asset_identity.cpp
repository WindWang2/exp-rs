/***************************************************************************
  geospatial/identity/asset_identity.cpp — unified asset identity (M1).
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/identity/asset_identity.h"

#include "geospatial/remote/remote_identity_token.h"
#include "geospatial/util/resource_uri.h"
#include "platform/digest.h"
#include "platform/portable.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>

#ifndef _WIN32
#include <sys/stat.h>
#endif

namespace fs = std::filesystem;

namespace sicnu::geo
{

namespace
{

/// Canonical absolute spelling of a local path (identity, not display).
/// Best effort: a path that cannot be canonicalized (deep link loops,
/// permission walls) still normalizes lexically — the SIZE/MTime/Inode facts
/// carried alongside remain the change-detection basis.
std::string canonicalLocalPath( const std::string &path )
{
  std::error_code ec;
  fs::path canonical = fs::weakly_canonical( sicnu::portable::pathFromUtf8( path ), ec );
  if ( ec )
  {
    canonical = sicnu::portable::pathFromUtf8( path ).lexically_normal();
    if ( canonical.is_relative() )
      return sicnu::portable::pathToUtf8( canonical );
  }
#if defined( _WIN32 )
  const std::wstring wide = canonical.wstring();
  if ( wide.size() >= 2 && wide[1] == L':' )
  {
    // Stable lowercase drive letter.
    std::wstring lowered = wide;
    lowered[0] = static_cast<wchar_t>( std::tolower( wide[0] ) );
    return sicnu::portable::utf8FromWide( lowered );
  }
  return sicnu::portable::utf8FromWide( wide );
#else
  return sicnu::portable::pathToUtf8( canonical );
#endif
}

struct LocalFacts
{
  bool readable = false;
  std::uintmax_t size = 0;
  std::uintmax_t mtimeTicks = 0;
  std::uintmax_t inode = 0;
};

LocalFacts localFacts( const fs::path &path )
{
  LocalFacts facts;
  std::error_code ec;
  const fs::file_status status = fs::status( path, ec );
  if ( ec || !fs::is_regular_file( status ) )
    return facts;
  facts.size = fs::file_size( path, ec );
  if ( ec )
    return facts;
  const fs::file_time_type mtime = fs::last_write_time( path, ec );
  if ( ec )
    return facts;
  facts.mtimeTicks = static_cast<std::uintmax_t>( mtime.time_since_epoch().count() );
#ifndef _WIN32
  struct stat st;
  if ( ::stat( path.c_str(), &st ) == 0 )
    facts.inode = static_cast<std::uintmax_t>( st.st_ino );
  else
    return facts;
#endif
  facts.readable = true;
  return facts;
}

/// Content hash of the first `budget` bytes (or the whole file when smaller).
/// Returns false when the file cannot be read (unprovable, never a guess).
bool hashFilePrefix( const fs::path &path, std::uint64_t budget, std::string &hexOut,
                     std::uintmax_t &hashedOut )
{
  // fs::path overload: `path` arrives UTF-8-built from the caller (fs::u8path);
  // the narrow fopen it replaces was ACP-encoded on Windows.
  std::ifstream in( path, std::ios::binary );
  if ( !in )
    return false;
  sicnu::digest::Sha256 hash;
  unsigned char buffer[64 * 1024];
  std::uint64_t remaining = budget;
  bool anyRead = false;
  while ( remaining > 0 )
  {
    const std::size_t chunk = static_cast<std::size_t>( std::min<std::uint64_t>( remaining, sizeof( buffer ) ) );
    in.read( reinterpret_cast<char *>( buffer ), static_cast<std::streamsize>( chunk ) );
    const std::size_t got = static_cast<std::size_t>( in.gcount() );
    if ( got == 0 )
      break;
    hash.update( buffer, got );
    remaining -= got;
    hashedOut += got;
    anyRead = true;
    if ( got < chunk )
      break; // EOF (or read error — istream cannot tell, checked below)
  }
  // istream::read cannot distinguish a device error from EOF the way
  // ferror(3) could for the FILE* build this replaces, so fail closed
  // unless the loop provably reached the end: the budget was exhausted,
  // or the bytes hashed equal the file size (an unprovable short read
  // must never be pinned as asset identity).
  std::error_code sizeEc;
  const std::uintmax_t fileSize = std::filesystem::file_size( path, sizeEc );
  const bool ok = anyRead && !sizeEc && ( remaining == 0 || hashedOut == fileSize );
  if ( !ok )
    return false;
  hexOut = sicnu::digest::toHex( hash.finalize() );
  return true;
}

} // namespace

Json::Value LocalIdentityToken::toJson() const
{
  Json::Value json;
  json["token"] = token;
  json["strength"] = strength;
  json["canonical_path"] = canonicalPath;
  json["size_bytes"] = static_cast<Json::UInt64>( sizeBytes );
  json["hashed_bytes"] = static_cast<Json::UInt64>( hashedBytes );
  json["provable"] = provable();
  return json;
}

LocalIdentityToken localIdentityToken( const std::string &path, const LocalIdentityOptions &options )
{
  LocalIdentityToken result;
  if ( path.empty() )
    return result; // unprovable

  const LocalFacts facts = localFacts( sicnu::portable::pathFromUtf8( path ) );
  if ( !facts.readable )
    return result; // fail-closed: missing/unreadable ⇒ no identity claim

  result.canonicalPath = canonicalLocalPath( path );
  result.sizeBytes = facts.size;

  std::string contentHex;
  const std::uint64_t budget = options.hashBytes;
  if ( budget > 0 )
  {
    std::uintmax_t hashed = 0;
    if ( !hashFilePrefix( sicnu::portable::pathFromUtf8( path ), budget, contentHex, hashed ) )
      return result; // read failure ⇒ unprovable
    result.hashedBytes = hashed;
  }

  // Field-tagged basis: the canonical path is itself hashed so arbitrary
  // path bytes (including newlines) can never forge field boundaries — the
  // basis stays injective.
  const std::string contentField =
    std::string( "content=" ) + ( contentHex.empty() ? "unhashed" : contentHex ) + "\n";
  sicnu::digest::Sha256 basis;
  basis.update( "li1-basis:v1\n" );
  basis.update( "path=" + sicnu::digest::sha256Hex( result.canonicalPath ) + "\n" );
  basis.update( "size=" + std::to_string( facts.size ) + "\n" );
  basis.update( "mtime=" + std::to_string( facts.mtimeTicks ) + "\n" );
#ifndef _WIN32
  basis.update( "inode=" + std::to_string( facts.inode ) + "\n" );
#endif
  basis.update( contentField );

  result.token = std::string( "li1:v1:" ) + sicnu::digest::toHex( basis.finalize() );
  result.strength = contentHex.empty() ? "metadata" : "content";
  return result;
}

namespace
{

AssetIdentity fromLocal( const LocalIdentityToken &local, const std::string &kind )
{
  AssetIdentity identity;
  identity.token = local.token;
  identity.strength = local.strength;
  identity.resourceKind = kind;
  return identity;
}

/// Wraps the 8.0 remote token (fail-closed ETag basis) with honest strength
/// naming: a token exists ONLY on a strong ETag, so presence ⇒ "etag".
AssetIdentity fromRemoteToken( const std::string &token, const std::string &kind )
{
  AssetIdentity identity;
  identity.token = token;
  identity.strength = token.empty() ? std::string() : std::string( "etag" );
  identity.resourceKind = kind;
  return identity;
}

/// Subdataset identity = container identity + the canonical selector. Two
/// variables of one store are two identities; a mutated container invalidates
/// every subdataset identity derived from it.
AssetIdentity qualifiedIdentity( const AssetIdentity &container, const std::string &qualifier,
                                 const std::string &kind )
{
  AssetIdentity identity;
  identity.resourceKind = kind;
  if ( !container.provable() || qualifier.empty() )
    return identity; // unprovable container ⇒ unprovable subdataset
  sicnu::digest::Sha256 basis;
  basis.update( std::string( "subdataset-basis:v1\n" ) );
  basis.update( container.token + "\n" );
  basis.update( "selector=" + sicnu::digest::sha256Hex( qualifier ) + "\n" );
  identity.token = std::string( "sd1:v1:" ) + sicnu::digest::toHex( basis.finalize() );
  identity.strength = container.strength;
  return identity;
}

} // namespace

Json::Value AssetIdentity::toJson() const
{
  Json::Value json;
  json["token"] = token;
  json["strength"] = strength;
  json["resource_kind"] = resourceKind;
  json["provable"] = provable();
  return json;
}

AssetIdentity assetIdentityToken( const std::string &resource, const AssetIdentityOptions &options )
{
  const ResourceUri uri = ResourceUri::parse( resource );

  // Plain local files take the strong local path; the canonical spelling is
  // the identity key. Subdatasets are deliberately NOT routed here (their
  // local payload is a CONTAINER — the selector must join the basis below).
  if ( uri.kind == ResourceKind::LocalFile )
    return fromLocal( localIdentityToken( resource, options.local ), resourceKindName( uri.kind ) );

  switch ( uri.kind )
  {
    case ResourceKind::VsiVirtual:
    {
      // A local container accessed through a virtual handler (zip/tar):
      // identity of the container bytes.
      const std::string localPayload = uri.embeddedLocalPath();
      if ( localPayload.empty() )
        break;
      return fromLocal( localIdentityToken( localPayload, options.local ), resourceKindName( uri.kind ) );
    }
    case ResourceKind::RemoteHttp:
    case ResourceKind::VsiRemote:
    {
      RemoteIdentityTokenOptions remote;
      remote.timeoutSeconds = options.timeoutSeconds;
      remote.connectTimeoutSeconds = options.connectTimeoutSeconds;
      remote.maxRetries = options.maxRetries;
      remote.probeBytes = options.probeBytes;
      remote.blockPrivateNetworks = options.blockPrivateNetworks;
      const std::string url = uri.kind == ResourceKind::VsiRemote ? uri.remoteUrl() : resource;
      return fromRemoteToken( remoteIdentityToken( url, remote ), resourceKindName( uri.kind ) );
    }
    case ResourceKind::Subdataset:
    {
      // Container: local payload when wrapped locally, else the remote
      // target. #2121: the container spelling lives in uri.path (a
      // Subdataset's remoteUrl() is empty — the old dead branch parsed ""
      // and left every remote subdataset unprovable), and a remote payload
      // reaches this branch only when embeddedLocalPath() declined it.
      AssetIdentity container;
      const std::string localPayload = uri.embeddedLocalPath();
      if ( !localPayload.empty() )
        container = fromLocal( localIdentityToken( localPayload, options.local ), "local_file" );
      else
      {
        const ResourceUri payload = ResourceUri::parse( uri.path );
        if ( payload.kind == ResourceKind::RemoteHttp || payload.kind == ResourceKind::VsiRemote )
        {
          RemoteIdentityTokenOptions remote;
          remote.timeoutSeconds = options.timeoutSeconds;
          remote.connectTimeoutSeconds = options.connectTimeoutSeconds;
          remote.maxRetries = options.maxRetries;
          remote.probeBytes = options.probeBytes;
          remote.blockPrivateNetworks = options.blockPrivateNetworks;
          container = fromRemoteToken(
            remoteIdentityToken( payload.kind == ResourceKind::VsiRemote ? payload.remoteUrl() : payload.raw,
                                 remote ),
            resourceKindName( payload.kind ) );
        }
      }
      return qualifiedIdentity( container, uri.canonical(), resourceKindName( uri.kind ) );
    }
    default:
      break; // directories, in-memory, stac references, invalid: unprovable
  }

  AssetIdentity unprovable;
  unprovable.resourceKind = uri.kind == ResourceKind::Invalid ? std::string( "invalid" ) : resourceKindName( uri.kind );
  return unprovable;
}

} // namespace sicnu::geo
