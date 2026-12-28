/***************************************************************************
  geospatial/fabric/catalog_service.cpp — unified catalog service.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "platform/jsonio.h"
#include "geospatial/fabric/catalog_service.h"

#include "geospatial/fabric/object_store.h"
#include "geospatial/remote/offline_gate.h"
#include "geospatial/util/resource_uri.h"
#include "geospatial/util/time_normalization.h"
#include "platform/portable.h"

#include <cpl_conv.h>
#include <cpl_port.h>
#include <cpl_string.h>
#include <cpl_vsi.h>

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace sicnu::geo
{

namespace
{

std::string lowerAscii( std::string text )
{
  std::transform( text.begin(), text.end(), text.begin(),
                  [] ( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  return text;
}

bool containsCaseInsensitive( const std::string &haystack, const std::string &needle )
{
  return lowerAscii( haystack ).find( lowerAscii( needle ) ) != std::string::npos;
}

/// The STAC API datetime interval form ("start/end"; open ends "..").
std::string stacDatetimeInterval( const CatalogQuery &query )
{
  const std::string start =
    query.temporalStartUtc.empty() ? std::string( ".." ) : query.temporalStartUtc;
  const std::string end = query.temporalEndUtc.empty() ? std::string( ".." ) : query.temporalEndUtc;
  return start + "/" + end;
}

bool itemMatchesPlatform( const StacItem &item, const CatalogQuery &query )
{
  if ( query.platformEquals.empty() )
    return true;
  return lowerAscii( item.platform ) == lowerAscii( query.platformEquals );
}

bool itemMatchesInstruments( const StacItem &item, const CatalogQuery &query )
{
  if ( query.sensorInstruments.empty() )
    return true;
  for ( const std::string &wanted : query.sensorInstruments )
    for ( const std::string &instrument : item.instruments )
      if ( lowerAscii( instrument ) == lowerAscii( wanted ) )
        return true;
  return false;
}

bool itemMatchesCloudCover( const StacItem &item, const CatalogQuery &query )
{
  if ( !query.hasCloudCoverMax )
    return true;
  // Absence is not evidence (StacClient::matchesCloudCover parity).
  if ( !item.hasCloudCover )
    return false;
  return item.cloudCover <= query.cloudCoverMax;
}

/// The assets a query's role/media-type selection qualifies ("" role → the
/// "data" assets when present, else every asset).
std::vector<const StacAsset *> qualifyingAssets( const StacItem &item, const CatalogQuery &query )
{
  std::vector<const StacAsset *> candidates;
  const std::string &wantedRole = !query.assetRole.empty() ? query.assetRole : std::string( "data" );
  const bool filterByRole = !query.assetRole.empty();
  for ( const auto &entry : item.assets )
  {
    const StacAsset &asset = entry.second;
    if ( filterByRole )
    {
      const bool hasRole = std::find( asset.roles.begin(), asset.roles.end(), wantedRole ) !=
                           asset.roles.end();
      if ( !hasRole )
        continue;
    }
    candidates.push_back( &asset );
  }
  if ( query.assetRole.empty() )
  {
    std::vector<const StacAsset *> dataAssets;
    for ( const auto &entry : item.assets )
    {
      const StacAsset &asset = entry.second;
      if ( std::find( asset.roles.begin(), asset.roles.end(), "data" ) != asset.roles.end() )
        dataAssets.push_back( &asset );
    }
    if ( !dataAssets.empty() )
      candidates = std::move( dataAssets );
  }
  if ( !query.mediaTypeSubstring.empty() )
  {
    std::vector<const StacAsset *> typed;
    for ( const StacAsset *asset : candidates )
      if ( containsCaseInsensitive( asset->mediaType, query.mediaTypeSubstring ) )
        typed.push_back( asset );
    return typed;
  }
  return candidates;
}

/// Enriches a record with item facts the shared adapter does not carry
/// (constellation/instruments/modality/gsd) — fabric-side keys only, the
/// asset_query authority is untouched.
void enrichRecord( AssetRecord &record, const StacItem &item, const StacAsset &qualifying )
{
  if ( !item.constellation.empty() )
    record.metadata["constellation"] = item.constellation;
  if ( !item.instruments.empty() )
  {
    std::string joined;
    for ( const std::string &instrument : item.instruments )
    {
      if ( !joined.empty() )
        joined += ",";
      joined += instrument;
    }
    record.metadata["instruments"] = joined;
  }
  if ( !item.modality.empty() )
    record.metadata["modality"] = item.modality;
  if ( item.hasGsd )
    record.metadata["gsd"] = [] ( double v ) {
      char buffer[32];
      std::snprintf( buffer, sizeof( buffer ), "%.6g", v );
      return std::string( buffer );
    }( item.gsd );
  // Keep the record's donated roles/type aligned with the ASSET THE RECORD
  // POINTS AT (the adapter donates the first data asset's facts — the
  // qualifying asset wins when they differ).
  record.roles = qualifying.roles;
  record.mediaType = qualifying.mediaType;
}

/// Client-side item filter (the part server pushdown cannot express —
/// DECISIONS D-1004). `qualifying` receives the first qualifying asset.
bool itemMatchesQuery( const StacItem &item, const CatalogQuery &query,
                       const StacAsset *&qualifying )
{
  if ( !itemMatchesPlatform( item, query ) )
    return false;
  if ( !itemMatchesInstruments( item, query ) )
    return false;
  if ( !itemMatchesCloudCover( item, query ) )
    return false;
  const std::vector<const StacAsset *> assets = qualifyingAssets( item, query );
  if ( assets.empty() )
    return false;
  qualifying = assets.front();
  return true;
}

// --- record-level filter (InMemoryRecords backend — records may exist
// without item provenance) -------------------------------------------------

std::string recordInstruments( const AssetRecord &record )
{
  const auto it = record.metadata.find( "instruments" );
  return it == record.metadata.end() ? std::string() : it->second;
}

/// Splits a comma-joined instrument list into EDGE-trimmed, lower-cased
/// tokens (the enrichment joins item.instruments verbatim with ","; edge
/// trimming keeps externally-built records spelled "MSI, OLI" on the same
/// contract). INTERIOR characters are kept verbatim — an instrument name
/// may contain spaces ("OLI TIRS"), and collapsing them would break the
/// exact-token parity with itemMatchesInstruments this split exists for.
std::vector<std::string> splitInstrumentTokens( const std::string &joined )
{
  std::vector<std::string> tokens;
  std::string segment;
  auto pushTrimmed = [ &tokens ]( std::string text )
  {
    std::size_t begin = 0;
    while ( begin < text.size() &&
            std::isspace( static_cast<unsigned char>( text[begin] ) ) )
      ++begin;
    std::size_t end = text.size();
    while ( end > begin && std::isspace( static_cast<unsigned char>( text[ end - 1 ] ) ) )
      --end;
    if ( end > begin )
      tokens.push_back( lowerAscii( text.substr( begin, end - begin ) ) );
  };
  for ( const char c : joined )
  {
    if ( c == ',' )
    {
      pushTrimmed( segment );
      segment.clear();
    }
    else
    {
      segment += c;
    }
  }
  pushTrimmed( segment );
  return tokens;
}

bool recordMatchesQuery( const AssetRecord &record, const CatalogQuery &query )
{
  if ( !query.platformEquals.empty() )
  {
    const auto it = record.metadata.find( "platform" );
    if ( it == record.metadata.end() || lowerAscii( it->second ) != lowerAscii( query.platformEquals ) )
      return false;
  }
  if ( !query.sensorInstruments.empty() )
  {
    // Comma-joined list (our enrichment) — any-of, EXACT-TOKEN,
    // case-insensitive: the same predicate as itemMatchesInstruments, so a
    // record and the item it was enriched from cannot disagree ("MSI" must
    // not substring-match "MSI2").
    const std::vector<std::string> tokens = splitInstrumentTokens( recordInstruments( record ) );
    bool matched = false;
    for ( const std::string &wanted : query.sensorInstruments )
    {
      const std::string wantedLower = lowerAscii( wanted );
      if ( wantedLower.empty() )
        continue;
      for ( const std::string &token : tokens )
        if ( token == wantedLower )
          matched = true;
    }
    if ( !matched )
      return false;
  }
  if ( query.hasCloudCoverMax && ( !record.hasCloudCover || record.cloudCover > query.cloudCoverMax ) )
    return false;
  if ( !query.assetRole.empty() &&
       std::find( record.roles.begin(), record.roles.end(), query.assetRole ) == record.roles.end() )
    return false;
  if ( !query.mediaTypeSubstring.empty() &&
       !containsCaseInsensitive( record.mediaType, query.mediaTypeSubstring ) )
    return false;
  return true;
}

bool recordMatchesTemporal( const AssetRecord &record, const CatalogQuery &query )
{
  if ( query.temporalStartUtc.empty() && query.temporalEndUtc.empty() )
    return true;
  if ( !record.datetimeUtc.empty() )
  {
    // Point instants keep the catalog's half-open [start, end) contract —
    // instantInRange's inclusive end is asset_query doctrine, not ours.
    const InstantParse instant = parseIso8601Instant( record.datetimeUtc );
    if ( !instant.ok )
      return false;
    if ( !query.temporalStartUtc.empty() )
    {
      const InstantParse start = parseIso8601Instant( query.temporalStartUtc );
      if ( start.ok && instant.epochNanos < start.epochNanos )
        return false;
    }
    if ( !query.temporalEndUtc.empty() )
    {
      const InstantParse end = parseIso8601Instant( query.temporalEndUtc );
      if ( end.ok && instant.epochNanos >= end.epochNanos )
        return false;   // end is exclusive (half-open intervals)
    }
    return true;
  }
  // #2775: a range-only STAC item (start/end without a point datetime) must
  // match queries overlapping its acquisition window instead of being
  // dropped as undated.
  if ( !record.startUtc.empty() || !record.endUtc.empty() )
    return temporalOverlap( record, query.temporalStartUtc, query.temporalEndUtc );
  return false;   // undated: absence is not evidence — same doctrine as asset_query
}

bool recordMatchesBbox( const AssetRecord &record, const CatalogQuery &query )
{
  if ( query.bbox.empty() )
    return true;
  if ( query.bbox.size() != 4 && query.bbox.size() != 6 )
    return true;   // foreign shapes are validate()'s to refuse
  // STAC bbox order is [w,s,e,n] or [w,s,minZ,e,n,maxZ] — the horizontal
  // extent of a 6-value bbox lives at indices 0/1/3/4 (asset_query
  // doctrine). A legal 3D query must keep its spatial arm on the record
  // backends; otherwise the remote arm filters while the local arm does not.
  const std::size_t eastIndex = query.bbox.size() == 6 ? 3 : 2;
  if ( !record.hasBbox )
    return false;
  return record.maxX >= query.bbox[0] && record.minX <= query.bbox[eastIndex] &&
         record.maxY >= query.bbox[1] && record.minY <= query.bbox[eastIndex + 1];
}

/// The one filter entry point over records (all backends).
bool recordPasses( const AssetRecord &record, const CatalogQuery &query )
{
  if ( !query.ids.empty() &&
       std::find( query.ids.begin(), query.ids.end(), record.id ) == query.ids.end() )
    return false;
  if ( !query.collections.empty() &&
       std::find( query.collections.begin(), query.collections.end(), record.collection ) ==
         query.collections.end() )
    return false;
  return recordMatchesBbox( record, query ) && recordMatchesTemporal( record, query ) &&
         recordMatchesQuery( record, query );
}

/// Builds the record + provenance pair for one item (typed failure when the
/// qualifying asset cannot resolve to a fetchable path).
enum class ItemVerdict
{
    Rejected,      ///< filtered out by the query vocabulary
    Unresolvable,  ///< passed filters but the qualifying asset href resolves
                   ///< to nothing fetchable — dropped with its own counter
    Accepted,
};

ItemVerdict recordForItem( const StacClient &client, const StacItem &item,
                           const CatalogQuery &query, AssetRecord &recordOut )
{
  const StacAsset *qualifying = nullptr;
  if ( !itemMatchesQuery( item, query, qualifying ) )
    return ItemVerdict::Rejected;
  std::string resolved;
  try
  {
    resolved = client.resolveAssetHref( item, *qualifying );
  }
  catch ( const GeoError & )
  {
    return ItemVerdict::Unresolvable;   // a path we cannot fetch is not a record
  }
  // 11.0 (Windows portability): a record's path is its IDENTITY spelling —
  // separator-normalized ('/') so a href resolved on a backslash filesystem
  // does not fork every consumer keyed on the STAC href shape (matching
  // ResourceUri::canonical's contract).
  resolved = ResourceUri::parse( resolved ).canonical();
  recordOut = assetRecordFromStacItem( item, resolved );
  enrichRecord( recordOut, item, *qualifying );
  // The service-layer temporal/bbox checks ride on the record (one truth).
  if ( !recordPasses( recordOut, query ) )
    return ItemVerdict::Rejected;
  return ItemVerdict::Accepted;
}

} // namespace

// --- CatalogQuery ----------------------------------------------------------

void CatalogQuery::validate() const
{
  if ( !bbox.empty() && bbox.size() != 4 && bbox.size() != 6 )
    throw GeoError( ErrorCode::InvalidArgument,
                    "catalog query bbox must be 4 or 6 values, got " +
                      std::to_string( bbox.size() ) );
  // NaN survives every crossing comparison below (NaN compares false to
  // everything, ±Inf passes as "not crossing") — refuse non-finite bounds
  // as a typed error before any scan or network round-trip runs.
  for ( std::size_t i = 0; i < bbox.size(); ++i )
  {
    if ( !std::isfinite( bbox[i] ) )
      throw GeoError( ErrorCode::InvalidArgument,
                      "catalog query bbox values must be finite (non-finite value at index " +
                        std::to_string( i ) + ")" );
  }
  if ( bbox.size() >= 4 )
  {
    // Horizontal bounds in the STAC order [w,s,e,n] (+ [minZ,maxZ] in 3D):
    // west/east and south/north must not cross. The east slot is 3 for a
    // 6-value bbox — index 2 is minZ there, so comparing west against it
    // used to reject legal 3D queries whose west bound sits above zero.
    const double east = bbox[bbox.size() == 6 ? 3 : 2];
    const double minY = bbox[1];
    const double maxY = bbox[bbox.size() == 6 ? 4 : 3];
    if ( bbox[0] > east || minY > maxY )
      throw GeoError( ErrorCode::InvalidArgument, "catalog query bbox bounds cross" );
  }
  if ( !temporalStartUtc.empty() )
  {
    const InstantParse parse = parseIso8601Instant( temporalStartUtc );
    if ( !parse.ok )
      throw GeoError( ErrorCode::InvalidArgument,
                      "catalog query temporalStartUtc is not an ISO-8601 instant: " +
                        temporalStartUtc );
  }
  if ( !temporalEndUtc.empty() )
  {
    const InstantParse parse = parseIso8601Instant( temporalEndUtc );
    if ( !parse.ok )
      throw GeoError( ErrorCode::InvalidArgument,
                      "catalog query temporalEndUtc is not an ISO-8601 instant: " +
                        temporalEndUtc );
  }
  if ( hasCloudCoverMax &&
       ( !std::isfinite( cloudCoverMax ) || cloudCoverMax < 0.0 || cloudCoverMax > 100.0 ) )
    throw GeoError( ErrorCode::InvalidArgument,
                    "catalog query cloudCoverMax must be a finite value within [0,100]" );
  if ( limit < 0 || maxItems < 1 )
    throw GeoError( ErrorCode::InvalidArgument, "catalog query limit/maxItems out of range" );
}

// --- info / stats ----------------------------------------------------------

const char *catalogBackendKindName( CatalogBackendKind kind )
{
  switch ( kind )
  {
    case CatalogBackendKind::LocalStacFiles: return "local_stac_files";
    case CatalogBackendKind::RemoteStacApi: return "remote_stac_api";
    case CatalogBackendKind::InMemoryRecords: return "in_memory_records";
  }
  return "unknown";
}

Json::Value CatalogServiceInfo::toJson() const
{
  Json::Value json;
  json["backend"] = catalogBackendKindName( kind );
  json["displayOrigin"] = displayOrigin;
  return json;
}

Json::Value CatalogPage::statsJson() const
{
  Json::Value json;
  json["records"] = static_cast<Json::UInt64>( records.size() );
  json["offset"] = static_cast<Json::UInt64>( offset );
  json["hasMore"] = next.hasMore;
  json["truncatedByCap"] = truncatedByCap;
  json["serverFiltered"] = serverFiltered;
  json["clientFilteredOut"] = static_cast<Json::UInt64>( clientFilteredOut );
  json["unresolvable"] = static_cast<Json::UInt64>( unresolvable );
  json["skippedFiles"] = static_cast<Json::UInt64>( skippedFiles );
  json["unreadableFiles"] = static_cast<Json::UInt64>( unreadableFiles );
  json["walkTruncated"] = walkTruncated;
  return json;
}

// --- backends --------------------------------------------------------------

namespace
{

/// A catalog item/link document is a small JSON sidecar; anything bigger is
/// not a catalog document (memory-DoS guard for the read path).
constexpr std::uintmax_t kMaxCatalogJsonBytes = 16ull * 1024ull * 1024ull;

/// Bounded generic JSON file reader (shape sniffing for local candidates).
/// The budget binds the actual READ, not the stat: the precheck below is a
/// fast path only — a file that grows between stat and read (or a transport
/// whose stat under-reports) still materializes at most cap+1 bytes before
/// the typed refusal. Throws GeoError(OpenFailed/InvalidMetadata).
Json::Value readJsonFile( const std::string &path )
{
  if ( path.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "readJsonFile: empty path" );
  // Size the buffer from the stat when it is available (small files stay
  // small allocations); without a stat the read itself carries the bound.
  std::uintmax_t expected = kMaxCatalogJsonBytes;
  VSIStatBufL statBuffer;
  if ( VSIStatL( path.c_str(), &statBuffer ) == 0 )
  {
    if ( static_cast<std::uintmax_t>( statBuffer.st_size ) > kMaxCatalogJsonBytes )
      throw GeoError( ErrorCode::InvalidMetadata,
                      "readJsonFile: file exceeds the size cap; refusing to read: " + path );
    expected = static_cast<std::uintmax_t>( statBuffer.st_size );
  }
  // Same path dialect as the fabric writers (mirror.cpp): a narrow open
  // fails on non-ASCII catalog paths that VSI handles fine (#1456).
  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !in )
    throw GeoError( ErrorCode::OpenFailed, "readJsonFile: cannot open " + path );
  std::string text( static_cast<std::size_t>( expected ) + 1, '\0' );
  in.read( text.data(), static_cast<std::streamsize>( text.size() ) );
  const std::streamsize bytesRead = in.gcount();
  if ( in.bad() )
    throw GeoError( ErrorCode::OpenFailed, "readJsonFile: read error on " + path );
  if ( bytesRead < 0 || static_cast<std::uintmax_t>( bytesRead ) > kMaxCatalogJsonBytes )
    throw GeoError( ErrorCode::InvalidMetadata,
                    "readJsonFile: file exceeds the size cap; refusing to read: " + path );
  if ( static_cast<std::uintmax_t>( bytesRead ) > expected )
    throw GeoError( ErrorCode::InvalidMetadata,
                    "readJsonFile: file size changed while reading; refusing: " + path );
  text.resize( bytesRead > 0 ? static_cast<std::size_t>( bytesRead ) : 0 );
  // #2759: bounded parse — jsoncpp's default reader recurses on nesting
  // with no depth pin, so a few hundred levels of nested arrays SIGSEGVed
  // the CLI past any catch. 16 MiB matches the read cap enforced above.
  Json::Value parsed;
  if ( !sicnu::jsonio::parseBounded( text, parsed, nullptr, 128, 16 * 1024 * 1024 ) )
    throw GeoError( ErrorCode::InvalidMetadata, "readJsonFile: invalid JSON in " + path );
  return parsed;
}

bool isItemShape( const Json::Value &json )
{
  return json.isObject() && json["type"].isString() && json["type"].asString() == "Feature" &&
         json["assets"].isObject();
}

// --- VSI path helpers (portable; these helpers stay clear of
// std::filesystem — the host GCC 16 snapshot breaks its declaration through
// common include orders, and GDAL VSI is the transport this layer already
// owns; stream reads open through pathFromUtf8 like mirror.cpp) ----------

/// Lexical path cleanup: collapses '.'/'..' and duplicate separators.
/// Purely textual — no filesystem access, no symlink resolution.
std::string FileSystemlessNormalize( std::string path )
{
  if ( path.empty() )
    return path;
  const bool absolute = path.front() == '/';
  std::vector<std::string> parts;
  std::string segment;
  for ( const char c : path )
  {
    if ( c == '/' )
    {
      if ( !segment.empty() )
      {
        parts.push_back( segment );
        segment.clear();
      }
    }
    else
    {
      segment += c;
    }
  }
  if ( !segment.empty() )
    parts.push_back( segment );
  std::vector<std::string> resolved;
  for ( const std::string &part : parts )
  {
    if ( part == "." )
      continue;
    if ( part == ".." && !resolved.empty() && resolved.back() != ".." )
    {
      resolved.pop_back();
      continue;
    }
    if ( part == ".." && absolute && resolved.empty() )
      continue;   // climbing past an absolute root stays at the root
    resolved.push_back( part );
  }
  std::string out = absolute ? "/" : "";
  for ( std::size_t i = 0; i < resolved.size(); ++i )
  {
    if ( i > 0 )
      out += "/";
    out += resolved[i];
  }
  if ( out.empty() )
    out = ".";
  return out;
}

std::string VSIJoinPath( const std::string &directory, const std::string &name )
{
  if ( directory.empty() )
    return name;
  return directory.back() == '/' ? directory + name : directory + "/" + name;
}

std::string VSIDirectoryOf( const std::string &path )
{
  const std::size_t slash = path.find_last_of( '/' );
  if ( slash == std::string::npos )
    return ".";
  if ( slash == 0 )
    return "/";
  return path.substr( 0, slash );
}

bool VSIFileExists( const std::string &path )
{
  VSIStatBufL statBuffer;
  return VSIStatL( path.c_str(), &statBuffer ) == 0;
}

bool isContainedWithin( const std::string &parentDir, const std::string &path )
{
  const std::string normParent = FileSystemlessNormalize( parentDir );
  const std::string normChild = FileSystemlessNormalize( path );
  if ( normChild == normParent )
    return true;
  const std::string prefix = normParent.back() == '/' ? normParent : normParent + "/";
#ifdef _WIN32
  const std::string lowerChild = lowerAscii( normChild );
  const std::string lowerPrefix = lowerAscii( prefix );
  return lowerChild.rfind( lowerPrefix, 0 ) == 0;
#else
  return normChild.rfind( prefix, 0 ) == 0;
#endif
}

} // namespace

struct CatalogService::LocalImpl
{
  std::vector<std::string> itemFiles;   // candidate files, walk order
  std::string root;
  std::unique_ptr<StacClient> resolver; // href-resolution authority (local items never network)
  std::uint64_t skippedFiles = 0;       // candidate files that parsed to no item
  std::uint64_t unreadableFiles = 0;    // open/parse failures (typed skip)
  bool walkTruncated = false;           // the plain-scan walk stopped at a declared bound
};

struct CatalogService::RemoteImpl
{
  std::unique_ptr<StacClient> client;
};

struct CatalogService::MemoryImpl
{
  std::vector<AssetRecord> records;     // detached snapshot, caller's order
};

CatalogService::~CatalogService() = default;
CatalogService::CatalogService( CatalogService && ) noexcept = default;
CatalogService &CatalogService::operator=( CatalogService && ) noexcept = default;

CatalogService openCatalogService( const std::string &root, const CatalogServiceOptions &options )
{
  const ResourceUri uri = ResourceUri::parse( root );

  if ( uri.kind == ResourceKind::RemoteHttp )
  {
    std::string refusal;
    if ( fabricOfflineRefusal( root, refusal ) )
      throw GeoError( ErrorCode::NetworkError, refusal );
    CatalogService service;
    service.mInfo.kind = CatalogBackendKind::RemoteStacApi;
    service.mInfo.origin = root;
    service.mInfo.displayOrigin = uri.display();
    service.mOptions = options;
    service.mRemote = std::make_unique<CatalogService::RemoteImpl>();
    service.mRemote->client = std::make_unique<StacClient>( root, options.stac );
    return service;
  }

  if ( uri.kind == ResourceKind::LocalDirectory || uri.kind == ResourceKind::LocalFile )
  {
    // A missing local root is an open failure, not an empty catalog: an
    // empty-success page hides a typo or an unmounted volume (#2162).
    VSIStatBufL rootStat;
    if ( VSIStatL( root.c_str(), &rootStat ) != 0 )
      throw GeoError( ErrorCode::NotFound, "catalog root does not exist: " + uri.display() );
    CatalogService service;
    service.mInfo.kind = CatalogBackendKind::LocalStacFiles;
    service.mInfo.origin = root;
    service.mInfo.displayOrigin = uri.display();
    service.mOptions = options;
    service.mLocal = std::make_unique<CatalogService::LocalImpl>();
    service.mLocal->root = root;
    // StacClient's ctor validates remote roots, but resolveAssetHref (the
    // only call we make) uses the item's own provenance for local items —
    // the placeholder root is never dereferenced and never hits the network.
    service.mLocal->resolver = std::make_unique<StacClient>( "http://fabric-local-resolver", options.stac );

    if ( uri.kind == ResourceKind::LocalFile )
    {
      service.mLocal->itemFiles.push_back( root );
      return service;
    }
    // Directory root: a root catalog/collection.json gets link-following
    // (rel child/item, bounded + cycle-safe); otherwise a bounded recursive
    // VSI scan for Item-shaped JSON candidates (shape checked lazily at
    // parse). Directory primitives are GDAL VSI calls — the transport
    // authority this layer already owns (portable, and immune to the host
    // toolchain's include-order-sensitive <filesystem> breakage).
    const std::string rootNormalized = FileSystemlessNormalize( root );
    const std::string rootCatalog = VSIJoinPath( rootNormalized, "catalog.json" );
    const std::string rootCollection = VSIJoinPath( rootNormalized, "collection.json" );
    const bool hasRootCatalog = VSIFileExists( rootCatalog );
    const bool hasRootCollection = VSIFileExists( rootCollection );
    if ( hasRootCatalog || hasRootCollection )
    {
      // Breadth-first over link documents. Depth is tracked alongside the
      // document so the child-link branch honors localMaxDepth exactly like
      // the plain walk does (#1941/#2162).
      std::set<std::string> visited;
      std::vector<std::pair<std::string, int>> queue;
      std::size_t queueHead = 0;
      const std::string firstDocument = hasRootCatalog ? rootCatalog : rootCollection;
      queue.emplace_back( firstDocument, 0 );
      visited.insert( firstDocument );
      while ( queueHead < queue.size() && static_cast<int>( service.mLocal->itemFiles.size() ) <
                                  options.localMaxFiles )
      {
        const std::string document = queue[queueHead].first;
        const int documentDepth = queue[queueHead].second;
        ++queueHead;
        std::vector<std::string> childLinks;
        std::vector<std::string> itemLinks;
        try
        {
          const Json::Value parsed = readJsonFile( document );
          // A document whose own shape is an Item doubles as a leaf.
          if ( isItemShape( parsed ) )
          {
            service.mLocal->itemFiles.push_back( document );
            continue;
          }
          const Json::Value &links = parsed["links"];
          if ( !links.isArray() )
            continue;
          for ( const Json::Value &link : links )
          {
            if ( !link.isObject() )
              continue;   // foreign-typed element: not a link document
            const std::string rel = link["rel"].isString() ? link["rel"].asString() : std::string();
            const std::string href = link["href"].isString() ? link["href"].asString() : std::string();
            if ( href.empty() )
              continue;
            if ( rel == "child" || rel == "item" )
              ( rel == "child" ? childLinks : itemLinks ).push_back( href );
          }
        }
        catch ( const GeoError & )
        {
          ++service.mLocal->unreadableFiles;
          continue;
        }
        const std::string baseDirectory = VSIDirectoryOf( document );
        for ( const std::string &href : itemLinks )
        {
          // EN-16-F12: one catalog document can declare far more item links
          // than localMaxFiles — the while loop only checks the cap between
          // documents, so the single-document fan-out needs its own bound
          // (same discipline as the plain walk's per-entry cap below).
          if ( static_cast<int>( service.mLocal->itemFiles.size() ) >= options.localMaxFiles )
          {
            ++service.mLocal->skippedFiles;
            service.mLocal->walkTruncated = true;
            break;
          }
          const ResourceUri resolved = ResourceUri::resolveAgainst( baseDirectory, href );
          if ( resolved.kind == ResourceKind::LocalFile )
          {
            const std::string normal = FileSystemlessNormalize( resolved.path.empty() ? resolved.raw : resolved.path );
            if ( isContainedWithin( rootNormalized, normal ) )
            {
              if ( visited.insert( normal ).second )
                service.mLocal->itemFiles.push_back( normal );
            }
            else
            {
              ++service.mLocal->skippedFiles;
            }
          }
          else
          {
            ++service.mLocal->skippedFiles;   // remote links / out of bounds: not this backend's crawl
          }
        }
        for ( const std::string &href : childLinks )
        {
          const ResourceUri resolved = ResourceUri::resolveAgainst( baseDirectory, href );
          if ( resolved.kind == ResourceKind::LocalFile || resolved.kind == ResourceKind::LocalDirectory )
          {
            const std::string normal = FileSystemlessNormalize( resolved.path.empty() ? resolved.raw : resolved.path );
            if ( isContainedWithin( rootNormalized, normal ) )
            {
              if ( documentDepth + 1 > options.localMaxDepth )
              {
                ++service.mLocal->skippedFiles;
                service.mLocal->walkTruncated = true;
                continue;
              }
              if ( visited.insert( normal ).second )
                queue.emplace_back( normal, documentDepth + 1 );
            }
            else
            {
              ++service.mLocal->skippedFiles;
            }
          }
          else
          {
            ++service.mLocal->skippedFiles;
          }
        }
        if ( static_cast<int>( visited.size() ) > options.localMaxFiles )
        {
          service.mLocal->walkTruncated = true;   // visited cap stopped the walk
          break;
        }
      }
      return service;
    }

    // Plain directory walk: BOUNDED per-directory traversal. The walk works
    // one directory listing at a time and stops at the caps — a huge tree is
    // never materialized whole the way VSIReadDirRecursive does before its
    // result set gets truncated. (A SINGLE directory's listing is still as
    // large as that directory — VSIReadDir has no partial mode; the tree
    // bound is what this walk adds.) Directory primitives stay GDAL VSI
    // (the transport authority this layer owns); per-directory listings are
    // sorted for a deterministic walk order. Symlinks are followed like the
    // old recursive scan — this is a lexical containment walk, not a
    // sandbox; the depth cap and the visited set bound (lexically distinct)
    // symlink loops, and files reachable through several lexical paths may
    // appear as several candidates (same aliasing as the old scan).
    std::set<std::string> visitedDirs;
    std::vector<std::pair<std::string, int>> pendingDirs;   // BFS: (path, depth)
    std::size_t pendingHead = 0;   // pop-front via head index (no O(n²) erase)
    visitedDirs.insert( rootNormalized );
    pendingDirs.emplace_back( rootNormalized, 0 );
    // Work bound: one listing per directory; the candidate cap doubles as
    // the directory-visit cap so a tree of empty directories cannot walk
    // unboundedly while collecting nothing.
    const std::int64_t maxDirectories = std::max<int64_t>( options.localMaxFiles, 1 );
    while ( pendingHead < pendingDirs.size() )
    {
      const std::string directory = pendingDirs[pendingHead].first;
      const int depth = pendingDirs[pendingHead].second;
      ++pendingHead;
      char **entries = VSIReadDir( directory.c_str() );
      if ( !entries )
      {
        ++service.mLocal->unreadableFiles;
        continue;
      }
      std::vector<std::string> names;
      const int count = CSLCount( entries );
      names.reserve( static_cast<std::size_t>( count > 0 ? count : 0 ) );
      for ( int i = 0; i < count; ++i )
        names.emplace_back( entries[i] );
      CSLDestroy( entries );
      std::sort( names.begin(), names.end() );
      for ( const std::string &name : names )
      {
        if ( name.empty() || name == "." || name == ".." )
          continue;
        const std::string full = VSIJoinPath( directory, name );
        VSIStatBufL entryStat;
        if ( VSIStatL( full.c_str(), &entryStat ) != 0 )
        {
          ++service.mLocal->skippedFiles;   // raced away / dangling link: typed skip
          continue;
        }
        if ( VSI_ISDIR( entryStat.st_mode ) )
        {
          if ( depth + 1 > options.localMaxDepth )
          {
            ++service.mLocal->skippedFiles;
            service.mLocal->walkTruncated = true;   // a declared bound stopped the walk
            continue;
          }
          const std::string normal = FileSystemlessNormalize( full );
          if ( !visitedDirs.insert( normal ).second )
            continue;
          if ( static_cast<std::int64_t>( visitedDirs.size() ) > maxDirectories )
          {
            ++service.mLocal->skippedFiles;
            service.mLocal->walkTruncated = true;
            continue;
          }
          pendingDirs.emplace_back( normal, depth + 1 );
          continue;
        }
        const std::size_t dot = full.find_last_of( '.' );
        const std::string extension = dot == std::string::npos ? std::string() : full.substr( dot );
        if ( lowerAscii( extension ) != ".json" )
          continue;
        if ( static_cast<int>( service.mLocal->itemFiles.size() ) >= options.localMaxFiles )
        {
          ++service.mLocal->skippedFiles;
          service.mLocal->walkTruncated = true;
          continue;
        }
        service.mLocal->itemFiles.push_back( full );
      }
      // Once the candidate cap is full, finishing the CURRENT listing for
      // honest skip counting is enough — deeper directories hold only more
      // of the same refusal.
      if ( service.mLocal->walkTruncated &&
           static_cast<int>( service.mLocal->itemFiles.size() ) >= options.localMaxFiles )
        break;
    }
    return service;
  }

  throw GeoError( ErrorCode::InvalidArgument,
                  "catalog root is neither local nor remote: " + uri.display() );
}

CatalogService catalogServiceOverRecords( std::vector<AssetRecord> records )
{
  CatalogService service;
  service.mInfo.kind = CatalogBackendKind::InMemoryRecords;
  service.mInfo.origin = "<records>";
  service.mInfo.displayOrigin = "<records>";
  service.mMemory = std::make_shared<CatalogService::MemoryImpl>();
  service.mMemory->records = std::move( records );
  return service;
}

// --- search ----------------------------------------------------------------

namespace
{

/// The declared per-page ceiling is a HARD memory bound: a caller's limit
/// may lower it, never raise it (#2162).
int boundedPageSize( int requested, int maxRecordsPerPage )
{
  const int cap = std::max( maxRecordsPerPage, 1 );
  return std::min( requested > 0 ? requested : cap, cap );
}

} // namespace

CatalogPage CatalogService::searchPage( const CatalogQuery &query,
                                        const CatalogContinuation &continuation,
                                        const CancelToken &cancel ) const
{
  query.validate();

  if ( mMemory )
  {
    // The asset_query engine is the in-memory truth (one vocabulary); the
    // fabric-specific filters already rode in on the enriched records.
    CatalogPage page;
    page.offset = continuation.localOffset;
    const std::vector<AssetRecord> &all = mMemory->records;
    const int pageSize = boundedPageSize( query.limit, mOptions.maxRecordsPerPage );
    std::size_t index = continuation.localOffset;
    bool cappedByMax = false;
    for ( ; index < all.size() && page.records.size() < static_cast<std::size_t>( pageSize ); ++index )
    {
      if ( cancel.cancelled() )
        throw GeoError( ErrorCode::Cancelled, "catalog search cancelled" );
      if ( recordPasses( all[index], query ) )
      {
        page.records.push_back( all[index] );
        if ( query.maxItems > 0 &&
             page.records.size() >= static_cast<std::size_t>( query.maxItems ) )
        {
          ++index;
          cappedByMax = index < all.size();
          break;
        }
      }
      else
      {
        ++page.clientFilteredOut;
      }
    }
    page.truncatedByCap = cappedByMax;
    page.next.hasMore = index < all.size();
    page.next.localOffset = index;
    return page;
  }

  if ( mRemote )
  {
    std::string refusal;
    if ( fabricOfflineRefusal( mInfo.origin, refusal ) )
      throw GeoError( ErrorCode::NetworkError, refusal );

    StacSearchQuery stacQuery;
    stacQuery.bbox = query.bbox;
    stacQuery.datetime = stacDatetimeInterval( query );
    stacQuery.collections = query.collections;
    stacQuery.ids = query.ids;
    stacQuery.limit = boundedPageSize( query.limit, mOptions.maxRecordsPerPage );

    CatalogPage page;
    StacPage stacPage;
    bool usingBuffered = !continuation.remoteBufferedItems.empty();
    if ( usingBuffered )
    {
      stacPage.items = continuation.remoteBufferedItems;
      stacPage.selfMethod = continuation.remoteSelfMethod.empty() ? "GET" : continuation.remoteSelfMethod;
      stacPage.selfBody = continuation.remoteSelfBody;
      stacPage.nextMethod = continuation.remoteMethod;
      stacPage.nextHref = continuation.remoteHref;
      stacPage.nextBody = continuation.remoteBody;
      stacPage.nextMerge = continuation.remoteMerge;
    }
    else if ( continuation.hasMore || !continuation.remoteHref.empty() )
    {
      StacPage previous;
      previous.selfMethod = continuation.remoteSelfMethod.empty() ? "GET" : continuation.remoteSelfMethod;
      previous.selfBody = continuation.remoteSelfBody;
      previous.nextMethod = continuation.remoteMethod;
      previous.nextHref = continuation.remoteHref;
      previous.nextBody = continuation.remoteBody;
      previous.nextMerge = continuation.remoteMerge;
      if ( !previous.nextHref.empty() )
        stacPage = mRemote->client->nextPage( previous );
    }
    else
    {
      stacPage = mRemote->client->search( stacQuery );
    }

    bool cappedByMax = false;
    std::size_t consumedCount = 0;
    for ( std::size_t i = 0; i < stacPage.items.size(); ++i )
    {
      const StacItem &item = stacPage.items[i];
      if ( cancel.cancelled() )
        throw GeoError( ErrorCode::Cancelled, "catalog search cancelled" );
      AssetRecord record;
      switch ( recordForItem( *mRemote->client, item, query, record ) )
      {
        case ItemVerdict::Accepted:
          page.records.push_back( std::move( record ) );
          page.items.push_back( item );
          if ( query.maxItems > 0 &&
               page.records.size() >= static_cast<std::size_t>( query.maxItems ) )
          {
            consumedCount = i + 1;
            cappedByMax = ( i + 1 < stacPage.items.size() ) || stacPage.hasMore();
            goto remoteItemsFinished;
          }
          break;
        case ItemVerdict::Unresolvable:
          ++page.unresolvable;
          break;
        case ItemVerdict::Rejected:
          ++page.clientFilteredOut;
          break;
      }
      consumedCount = i + 1;
    }
remoteItemsFinished:
    page.offset = 0;
    page.serverFiltered = true;   // bbox/datetime/collections/ids went to the server
    page.truncatedByCap = cappedByMax;
    if ( consumedCount < stacPage.items.size() )
    {
      page.next.remoteBufferedItems.assign( stacPage.items.begin() + consumedCount, stacPage.items.end() );
    }
    page.next.hasMore = !page.next.remoteBufferedItems.empty() || stacPage.hasMore();
    page.next.remoteMethod = stacPage.nextMethod;
    page.next.remoteHref = stacPage.nextHref;
    page.next.remoteBody = stacPage.nextBody;
    page.next.remoteMerge = stacPage.nextMerge;
    page.next.remoteSelfMethod = stacPage.selfMethod;
    page.next.remoteSelfBody = stacPage.selfBody;
    return page;
  }

  // Local backend: lazy parse over the bounded candidate list.
  if ( mLocal )
  {
    CatalogPage page;
    page.offset = continuation.localOffset;
    const int pageSize = boundedPageSize( query.limit, mOptions.maxRecordsPerPage );
    if ( mLocal->itemFiles.empty() && mLocal->unreadableFiles > 0 )
      throw GeoError( ErrorCode::OpenFailed,
                      "catalog root is unreadable: no candidate documents and " +
                        std::to_string( mLocal->unreadableFiles ) + " unreadable entries" );
    std::size_t index = continuation.localOffset;
    bool cappedByMaxItems = false;
    for ( ; index < mLocal->itemFiles.size(); ++index )
    {
      if ( cancel.cancelled() )
        throw GeoError( ErrorCode::Cancelled, "catalog search cancelled" );
      if ( static_cast<int>( page.records.size() ) >= pageSize )
        break;
      try
      {
        const Json::Value document = readJsonFile( mLocal->itemFiles[index] );
        if ( !isItemShape( document ) )
        {
          ++mLocal->skippedFiles;   // a link document or stray JSON — not an item
          continue;
        }
        StacItem item = StacItem::parse( document );
        std::error_code ec;
        const std::filesystem::path absolute =
          std::filesystem::weakly_canonical( sicnu::portable::pathFromUtf8( mLocal->itemFiles[index] ), ec );
        item.sourceHref = ec ? mLocal->itemFiles[index] : sicnu::portable::pathToUtf8( absolute );
        AssetRecord record;
        switch ( recordForItem( *mLocal->resolver, item, query, record ) )
        {
          case ItemVerdict::Accepted:
            page.records.push_back( std::move( record ) );
            page.items.push_back( item );
            if ( query.maxItems > 0 &&
                 page.records.size() >= static_cast<std::size_t>( query.maxItems ) )
            {
              ++index;
              cappedByMaxItems = index < mLocal->itemFiles.size();
              goto localScanFinished;
            }
            break;
          case ItemVerdict::Unresolvable:
            ++page.unresolvable;
            break;
          case ItemVerdict::Rejected:
            ++page.clientFilteredOut;
            break;
        }
      }
      catch ( const GeoError & )
      {
        ++mLocal->unreadableFiles;   // one bad file never kills the walk
      }
    }
localScanFinished:
    page.next.hasMore = index < mLocal->itemFiles.size();
    page.next.localOffset = index;
    // Walk health is part of the page contract: bytes that were refused or
    // unreadable never vanish behind an empty-looking success (#2162). The
    // counters are the walk's cumulative totals (they include the plain-scan
    // phase run at open), not just what this page consumed.
    page.skippedFiles = mLocal->skippedFiles;
    page.unreadableFiles = mLocal->unreadableFiles;
    page.walkTruncated = mLocal->walkTruncated;
    // The walk bounds are honest: a page that consumed candidates up to
    // (or past) the declared file cap or maxItems, or whose candidate list
    // was truncated by a walk bound (file/dir cap, depth cap), reports it.
    page.truncatedByCap =
      cappedByMaxItems || mLocal->walkTruncated ||
      ( static_cast<int>( mLocal->itemFiles.size() ) >= mOptions.localMaxFiles );
    return page;
  }

  throw GeoError( ErrorCode::InvalidArgument, "catalog service has no backend" );
}

CatalogService::SearchAllResult CatalogService::searchAll( const CatalogQuery &query,
                                                           const CancelToken &cancel ) const
{
  query.validate();
  SearchAllResult result;
  CatalogContinuation continuation;
  std::set<std::string> visitedRemotePages;
  int guard = 0;
  while ( true )
  {
    const CatalogPage page = searchPage( query, continuation, cancel );
    bool maxReached = false;
    for ( std::size_t i = 0; i < page.records.size(); ++i )
    {
      if ( query.maxItems > 0 &&
           static_cast<int>( result.records.size() ) >= query.maxItems )
      {
        result.truncatedByCap = true;
        maxReached = true;
        break;
      }
      result.records.push_back( page.records[i] );
      if ( i < page.items.size() )
        result.items.push_back( page.items[i] );
      if ( query.maxItems > 0 &&
           static_cast<int>( result.records.size() ) >= query.maxItems )
      {
        result.truncatedByCap = page.truncatedByCap || page.next.hasMore || ( i + 1 < page.records.size() );
        maxReached = true;
        break;
      }
    }
    result.clientFilteredOut += page.clientFilteredOut;
    result.unresolvable += page.unresolvable;
    if ( page.truncatedByCap )
      result.truncatedByCap = true;
    // EN-16-F23: page walk-health counters are cumulative service totals,
    // so the latest page carries the honest running totals — propagate them
    // instead of letting a partially corrupt catalog look like clean success.
    result.skippedFiles = page.skippedFiles;
    result.unreadableFiles = page.unreadableFiles;
    if ( maxReached || !page.next.hasMore )
      return result;
    // R15-B (B05): a remote origin whose rel=next repeats (self-loop or
    // cycle) must be refused, not re-fetched until maxItems fills with
    // duplicates (or the 100000-page backstop). Buffered tails do not
    // re-fetch, so only a request-issuing continuation is keyed — same
    // contract as StacClient::searchAll's revisit guard.
    if ( mRemote && page.next.remoteBufferedItems.empty() && !page.next.remoteHref.empty() )
    {
      std::string loopKey = page.next.remoteMethod + " " + page.next.remoteHref;
      if ( !page.next.remoteBody.isNull() )
      {
        Json::StreamWriterBuilder writerBuilder;
        writerBuilder["indentation"] = "";
        loopKey += " " + Json::writeString( writerBuilder, page.next.remoteBody );
      }
      if ( !visitedRemotePages.insert( loopKey ).second )
        throw GeoError( ErrorCode::InvalidMetadata,
                        "catalog pagination loop detected (repeated rel=next continuation)" );
    }
    continuation = page.next;
    if ( ++guard > 100000 )   // loop backstop (bounds beats cleverness)
      throw GeoError( ErrorCode::ResourceExhausted, "catalog pagination failed to terminate" );
  }
}

} // namespace sicnu::geo
