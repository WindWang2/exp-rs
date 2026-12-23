/***************************************************************************
  geospatial/catalog/asset_query.cpp — non-UI catalog query primitives (M7).
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/catalog/asset_query.h"

#include "geospatial/stac/stac_mapper.h"
#include "geospatial/util/time_normalization.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

namespace sicnu::geo
{

namespace
{

bool containsIgnoreCase( const std::string &haystack, const std::string &needle )
{
  if ( needle.empty() )
    return true;
  const auto lower = []( const std::string &text ) {
    std::string out = text;
    for ( char &c : out )
      c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
    return out;
  };
  return lower( haystack ).find( lower( needle ) ) != std::string::npos;
}

/// Inclusive instant-range test with open bounds. An empty record instant
/// fails the filter — absence is not evidence of match.
bool instantInRange( const std::string &recordUtc, const std::string &startUtc, const std::string &endUtc )
{
  if ( recordUtc.empty() )
    return false;
  const InstantParse record = parseIso8601Instant( recordUtc );
  if ( !record.ok )
    return false;
  if ( !startUtc.empty() )
  {
    const InstantParse start = parseIso8601Instant( startUtc );
    if ( !start.ok || record.epochNanos < start.epochNanos )
      return false;
  }
  if ( !endUtc.empty() )
  {
    const InstantParse end = parseIso8601Instant( endUtc );
    if ( !end.ok || record.epochNanos > end.epochNanos )
      return false;
  }
  return true;
}

/// The record's effective temporal window for range filters: the single
/// instant, else [start, end] overlap semantics.
bool temporalOverlap( const AssetRecord &record, const std::string &startUtc, const std::string &endUtc )
{
  if ( startUtc.empty() && endUtc.empty() )
    return true;
  if ( !record.datetimeUtc.empty() )
  {
    // A point instant matches a range when it lies inside it.
    return instantInRange( record.datetimeUtc, startUtc, endUtc );
  }
  if ( !record.startUtc.empty() || !record.endUtc.empty() )
  {
    // Interval overlap: recordStart <= end && recordEnd >= start.
    if ( !endUtc.empty() && !record.startUtc.empty() )
    {
      const InstantParse s = parseIso8601Instant( record.startUtc );
      const InstantParse e = parseIso8601Instant( endUtc );
      if ( !s.ok || !e.ok || s.epochNanos > e.epochNanos )
        return false;
    }
    if ( !startUtc.empty() && !record.endUtc.empty() )
    {
      const InstantParse e = parseIso8601Instant( record.endUtc );
      const InstantParse s = parseIso8601Instant( startUtc );
      if ( !e.ok || !s.ok || e.epochNanos < s.epochNanos )
        return false;
    }
    return true;
  }
  return false; // undated: absence is not evidence
}

std::string normalizedOrNull( const std::string &verbatim )
{
  if ( verbatim.empty() )
    return std::string();
  const InstantParse parsed = parseIso8601Instant( verbatim );
  return parsed.ok ? instantToUtcString( parsed.epochNanos ) : std::string();
}

} // namespace

Json::Value AssetRecord::toJson() const
{
  Json::Value json;
  json["id"] = id;
  json["collection"] = collection;
  json["path"] = path;
  json["media_type"] = mediaType;
  Json::Value rolesJson( Json::arrayValue );
  for ( const std::string &role : roles )
    rolesJson.append( role );
  json["roles"] = rolesJson;
  json["datetime"] = datetime;
  json["datetime_utc"] = datetimeUtc;
  json["start_utc"] = startUtc;
  json["end_utc"] = endUtc;
  json["has_bbox"] = hasBbox;
  if ( hasBbox )
  {
    Json::Value bbox( Json::arrayValue );
    bbox.append( minX );
    bbox.append( minY );
    bbox.append( maxX );
    bbox.append( maxY );
    json["bbox"] = bbox;
  }
  json["has_cloud_cover"] = hasCloudCover;
  if ( hasCloudCover )
    json["cloud_cover"] = cloudCover;
  Json::Value metadataJson;
  for ( const auto &entry : metadata )
    metadataJson[entry.first] = entry.second;
  json["metadata"] = metadataJson;
  return json;
}

AssetRecord AssetRecord::fromJson( const Json::Value &json )
{
  if ( !json.isObject() )
    throw GeoError( ErrorCode::InvalidMetadata, "asset record is not an object" );
  AssetRecord record;
  record.id = json["id"].asString();
  record.collection = json["collection"].asString();
  record.path = json["path"].asString();
  record.mediaType = json["media_type"].asString();
  for ( const Json::Value &role : json["roles"] )
    record.roles.push_back( role.asString() );
  record.datetime = json["datetime"].asString();
  record.datetimeUtc = json["datetime_utc"].asString();
  record.startUtc = json["start_utc"].asString();
  record.endUtc = json["end_utc"].asString();
  record.hasBbox = json["has_bbox"].asBool();
  if ( record.hasBbox )
  {
    const Json::Value &bbox = json["bbox"];
    if ( !bbox.isArray() || bbox.size() != 4 ||
         !bbox[0].isNumeric() || !bbox[1].isNumeric() ||
         !bbox[2].isNumeric() || !bbox[3].isNumeric() )
    {
      throw GeoError( ErrorCode::InvalidMetadata,
                      "asset record has_bbox=true but bbox is missing or malformed" );
    }
    record.minX = bbox[0].asDouble();
    record.minY = bbox[1].asDouble();
    record.maxX = bbox[2].asDouble();
    record.maxY = bbox[3].asDouble();
  }
  record.hasCloudCover = json["has_cloud_cover"].asBool();
  if ( record.hasCloudCover )
    record.cloudCover = json["cloud_cover"].asDouble();
  for ( const std::string &key : json["metadata"].getMemberNames() )
    record.metadata[key] = json["metadata"][key].asString();
  if ( record.id.empty() )
    throw GeoError( ErrorCode::InvalidMetadata, "asset record carries no id" );
  return record;
}

void AssetQuery::validate() const
{
  // NaN survives every crossing comparison below (NaN compares false to
  // everything, ±Inf passes as "not crossing") — refuse non-finite bounds
  // as a typed error before any scan runs.
  if ( requiresBbox )
  {
    for ( const double bound : { minX, maxX, minY, maxY } )
    {
      if ( !std::isfinite( bound ) )
      {
        // No raw bound value in the details — jsoncpp would serialize a
        // bare NaN/Infinity token (invalid JSON) if they stringified.
        throw GeoError( ErrorCode::InvalidArgument, "AssetQuery: bbox bounds must be finite" );
      }
    }
  }
  if ( requiresBbox && minX > maxX )
  {
    Json::Value details;
    details["min_x"] = minX;
    details["max_x"] = maxX;
    throw GeoError( ErrorCode::InvalidArgument, "AssetQuery: bbox minX exceeds maxX", details );
  }
  if ( requiresBbox && minY > maxY )
  {
    Json::Value details;
    details["min_y"] = minY;
    details["max_y"] = maxY;
    throw GeoError( ErrorCode::InvalidArgument, "AssetQuery: bbox minY exceeds maxY", details );
  }
  for ( const std::string &bound : { temporalStartUtc, temporalEndUtc } )
  {
    if ( bound.empty() )
      continue;
    if ( !parseIso8601Instant( bound ).ok )
    {
      Json::Value details;
      details["bound"] = bound;
      throw GeoError( ErrorCode::InvalidArgument, "AssetQuery: unparseable temporal bound", details );
    }
  }
  if ( !sortByTemporal.empty() && sortByTemporal != "asc" && sortByTemporal != "desc" )
  {
    Json::Value details;
    details["value"] = sortByTemporal;
    throw GeoError( ErrorCode::InvalidArgument, "AssetQuery: sortByTemporal must be asc/desc/empty", details );
  }
}

bool AssetQuery::matches( const AssetRecord &record ) const
{
  if ( !idEquals.empty() && record.id != idEquals )
    return false;
  if ( !collectionEquals.empty() && record.collection != collectionEquals )
    return false;
  if ( !roleEquals.empty() )
  {
    bool hasRole = false;
    for ( const std::string &role : record.roles )
      hasRole = hasRole || role == roleEquals;
    if ( !hasRole )
      return false;
  }
  if ( !mediaTypeSubstring.empty() && !containsIgnoreCase( record.mediaType, mediaTypeSubstring ) )
    return false;
  if ( !metadataKeyEquals.empty() )
  {
    const auto it = record.metadata.find( metadataKeyEquals );
    if ( it == record.metadata.end() || it->second != metadataValueEquals )
      return false;
  }
  if ( !instantInRange( record.datetimeUtc, temporalStartUtc, temporalEndUtc )
       && !temporalOverlap( record, temporalStartUtc, temporalEndUtc ) )
    return false;
  if ( requiresBbox )
  {
    // Inclusive intersection; records without a bbox do not match a
    // spatial filter (absence is not evidence of coverage).
    if ( !record.hasBbox )
      return false;
    if ( record.maxX < minX || record.minX > maxX || record.maxY < minY || record.minY > maxY )
      return false;
  }
  return true;
}

AssetQueryPage queryAssets( const std::vector<AssetRecord> &records, const AssetQuery &query,
                            const AssetQueryOptions &options )
{
  query.validate();
  if ( options.limit == 0 || options.hardCap == 0 )
    throw GeoError( ErrorCode::InvalidArgument, "queryAssets: limit and hardCap must be positive" );

  const auto throwCapExceeded = []( std::size_t observedMatches, std::size_t hardCap ) {
    Json::Value details;
    details["matches_at_least"] = static_cast<Json::UInt64>( observedMatches );
    details["hard_cap"] = static_cast<Json::UInt64>( hardCap );
    throw GeoError( ErrorCode::ResourceExhausted,
                    "queryAssets: match count exceeds the declared hard cap", details );
  };

  AssetQueryPage page;
  page.offset = options.offset;

  // Unsorted pages stream in input order: only the requested window is
  // materialized. In count-off mode the scan stops at hardCap + 1 matches;
  // because the query then fails, exact totalMatches is intentionally not
  // computed for the unbounded tail.
  if ( query.sortByTemporal.empty() )
  {
    std::size_t totalMatches = 0;
    for ( const AssetRecord &record : records )
    {
      if ( !query.matches( record ) )
        continue;
      if ( totalMatches >= options.offset && page.records.size() < options.limit )
        page.records.push_back( record );
      ++totalMatches;
      if ( !options.countMatches && totalMatches > options.hardCap )
        throwCapExceeded( totalMatches, options.hardCap );
    }

    page.totalMatches = totalMatches;
    const std::size_t begin = std::min( options.offset, totalMatches );
    const std::size_t pageCount = std::min( options.limit, totalMatches - begin );
    page.hasMore = begin + pageCount < totalMatches;
    return page;
  }

  // Temporal ordering intrinsically needs the complete matching sequence:
  // the last input record may sort first. Ordering is stable so equal keys
  // keep input order (deterministic pages).
  std::vector<const AssetRecord *> matches;
  for ( const AssetRecord &record : records )
  {
    if ( query.matches( record ) )
    {
      matches.push_back( &record );
      if ( !options.countMatches && matches.size() > options.hardCap )
        throwCapExceeded( matches.size(), options.hardCap );
    }
  }

  const bool descending = query.sortByTemporal == "desc";
  std::stable_sort( matches.begin(), matches.end(),
                    [ descending ]( const AssetRecord *a, const AssetRecord *b ) {
                      // Undated records sort LAST in both directions.
                      const std::string aKey = !a->datetimeUtc.empty() ? a->datetimeUtc
                                               : ( !a->startUtc.empty() ? a->startUtc : std::string() );
                      const std::string bKey = !b->datetimeUtc.empty() ? b->datetimeUtc
                                               : ( !b->startUtc.empty() ? b->startUtc : std::string() );
                      if ( aKey.empty() != bKey.empty() )
                        return bKey.empty(); // dated < undated
                      if ( aKey == bKey )
                        return false; // stable: keep input order
                      // 9.0 review: compare by PARSED instant — the string
                      // form keeps fractional seconds ("…00.250Z" sorts
                      // before "…00Z" lexicographically though it is later).
                      const InstantParse aInstant = parseIso8601Instant( aKey );
                      const InstantParse bInstant = parseIso8601Instant( bKey );
                      if ( aInstant.ok != bInstant.ok )
                        return bInstant.ok; // dated-parseable < unparseable
                      if ( aInstant.ok && bInstant.ok && aInstant.epochNanos != bInstant.epochNanos )
                      {
                        const bool aFirst = aInstant.epochNanos < bInstant.epochNanos;
                        return descending ? !aFirst : aFirst;
                      }
                      // Both unparseable or equal instants: keep input order.
                      return false;
                    } );

  const std::size_t totalMatches = matches.size();
  page.totalMatches = totalMatches;
  const std::size_t begin = std::min( options.offset, totalMatches );
  const std::size_t pageCount = std::min( options.limit, totalMatches - begin );
  for ( std::size_t i = begin; i < begin + pageCount; ++i )
    page.records.push_back( *matches[i] );
  page.hasMore = begin + pageCount < totalMatches;
  return page;
}

Json::Value AssetQuerySummary::toJson() const
{
  Json::Value json;
  json["total_matches"] = static_cast<Json::UInt64>( totalMatches );
  json["earliest_utc"] = earliestUtc;
  json["latest_utc"] = latestUtc;
  json["has_spatial_extent"] = hasSpatialExtent;
  if ( hasSpatialExtent )
  {
    Json::Value bbox( Json::arrayValue );
    bbox.append( minX );
    bbox.append( minY );
    bbox.append( maxX );
    bbox.append( maxY );
    json["bbox"] = bbox;
  }
  json["without_datetime"] = static_cast<Json::UInt64>( withoutDatetime );
  return json;
}

AssetQuerySummary summarizeAssets( const std::vector<AssetRecord> &records, const AssetQuery &query )
{
  query.validate();
  AssetQuerySummary summary;
  bool hasEarliest = false;
  bool hasLatest = false;
  std::int64_t earliestNanos = 0;
  std::int64_t latestNanos = 0;
  for ( const AssetRecord &record : records )
  {
    if ( !query.matches( record ) )
      continue;
    summary.totalMatches += 1;
    std::string effective = record.datetimeUtc;
    if ( effective.empty() )
      effective = record.startUtc;
    const std::string latestEffective = !record.endUtc.empty() ? record.endUtc : effective;
    bool hasTemporalFact = false;
    if ( !effective.empty() )
    {
      const InstantParse parsed = parseIso8601Instant( effective );
      if ( parsed.ok )
      {
        hasTemporalFact = true;
        if ( !hasEarliest || parsed.epochNanos < earliestNanos )
        {
          earliestNanos = parsed.epochNanos;
          hasEarliest = true;
        }
      }
    }
    if ( !latestEffective.empty() )
    {
      const InstantParse parsed = parseIso8601Instant( latestEffective );
      if ( parsed.ok )
      {
        hasTemporalFact = true;
        if ( !hasLatest || parsed.epochNanos > latestNanos )
        {
          latestNanos = parsed.epochNanos;
          hasLatest = true;
        }
      }
    }
    if ( !hasTemporalFact )
      summary.withoutDatetime += 1;
    if ( record.hasBbox )
    {
      if ( !summary.hasSpatialExtent )
      {
        summary.hasSpatialExtent = true;
        summary.minX = record.minX;
        summary.minY = record.minY;
        summary.maxX = record.maxX;
        summary.maxY = record.maxY;
      }
      else
      {
        summary.minX = std::min( summary.minX, record.minX );
        summary.minY = std::min( summary.minY, record.minY );
        summary.maxX = std::max( summary.maxX, record.maxX );
        summary.maxY = std::max( summary.maxY, record.maxY );
      }
    }
  }
  if ( hasEarliest )
    summary.earliestUtc = instantToUtcString( earliestNanos );
  if ( hasLatest )
    summary.latestUtc = instantToUtcString( latestNanos );
  return summary;
}

AssetRecord assetRecordFromStacItem( const StacItem &item, const std::string &resolvedPath )
{
  AssetRecord record;
  record.id = item.id;
  record.datetime = item.datetime;
  record.datetimeUtc = item.datetimeUtc;
  record.startUtc = item.startDatetimeUtc;
  record.endUtc = item.endDatetimeUtc;
  record.path = resolvedPath;
  record.hasCloudCover = item.hasCloudCover;
  record.cloudCover = item.cloudCover;
  if ( item.bbox.size() == 4 || item.bbox.size() == 6 )
  {
    // STAC bbox is [w,s,e,n] or [w,s,minZ,e,n,maxZ] — the horizontal extent
    // of a 6-value bbox lives at indices 0/1/3/4, NOT 0/1/2/3.
    record.hasBbox = true;
    record.minX = item.bbox[0];
    record.minY = item.bbox[1];
    const std::size_t eastIndex = item.bbox.size() == 6 ? 3 : 2;
    record.maxX = item.bbox[eastIndex];
    record.maxY = item.bbox[eastIndex + 1];
  }
  // Roles / media type / collection ride on the assets and links; the item
  // itself declares neither — the primary "data" asset donates them.
  for ( const auto &entry : item.assets )
  {
    bool isData = false;
    for ( const std::string &role : entry.second.roles )
      isData = isData || role == "data";
    if ( isData )
    {
      record.roles = entry.second.roles;
      record.mediaType = entry.second.mediaType;
      if ( resolvedPath.empty() )
        record.path = entry.second.href;
      break;
    }
  }
  if ( record.roles.empty() && !item.assets.empty() )
  {
    record.roles = item.assets.begin()->second.roles;
    record.mediaType = item.assets.begin()->second.mediaType;
  }
  // #2774: STAC items declare their collection at the document top level
  // (spec-required for collection members). Without this the catalog
  // service's query.collections filter compared against a permanently empty
  // record.collection and every collection-scoped query returned nothing.
  if ( item.raw.isObject() && item.raw["collection"].isString() )
    record.collection = item.raw["collection"].asString();
  if ( !item.epsg.empty() )
    record.metadata["epsg"] = item.epsg;
  if ( !item.platform.empty() )
    record.metadata["platform"] = item.platform;
  if ( !item.processingLevel.empty() )
    record.metadata["processing_level"] = item.processingLevel;
  record.metadata["stac_version"] = item.stacVersion;
  return record;
}

AssetRecord assetRecordFromCanonical( const RasterMetadata &metadata, const std::string &id,
                                      const std::string &path )
{
  AssetRecord record;
  record.id = id;
  record.path = path.empty() ? metadata.path : path;
  if ( metadata.hasExtent )
  {
    record.hasBbox = true;
    record.minX = metadata.minX;
    record.minY = metadata.minY;
    record.maxX = metadata.maxX;
    record.maxY = metadata.maxY;
  }
  if ( metadata.crs.valid && !metadata.crs.authid.empty() )
    record.metadata["epsg"] = metadata.crs.authid;
  record.metadata["driver"] = metadata.driver;
  record.metadata["band_count"] = std::to_string( metadata.bandCount );
  record.metadata["width"] = std::to_string( metadata.width );
  record.metadata["height"] = std::to_string( metadata.height );
  return record;
}

} // namespace sicnu::geo
