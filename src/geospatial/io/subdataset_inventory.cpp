/***************************************************************************
  geospatial/io/subdataset_inventory.cpp
  Geospatial I/O, COG & Interchange 11.0 — HDF/NetCDF/VRT subdataset
  inventory, safe-URI accounting and selection projection.
 ***************************************************************************/

#include "geospatial/io/subdataset_inventory.h"

#include "geospatial/gdal_guard.h"
#include "geospatial/io/param_guard.h"
#include "geospatial/util/resource_uri.h"

#include <gdal.h>
#include <gdal_priv.h>
#include <cpl_conv.h>
#include <cpl_error.h>

#include <cstdlib>
#include <map>

namespace sicnu::geo::io
{

namespace
{

void ensureGdalRegistered()
{
  static bool registered = [] {
    GDALAllRegister();
    return true;
  }();
  ( void )registered;
}

bool hasRemotePayload( const ResourceUri &uri )
{
  return uri.isRemote() ||
    ( ( uri.kind == ResourceKind::Subdataset || uri.kind == ResourceKind::VsiVirtual ) &&
      uri.embeddedLocalPath().empty() );
}

/// Parses the GDAL SUBDATASETS key shape exactly:
/// "SUBDATASET_<digits>_NAME=" / "_DESC=". atoi-based indexing treats gaps,
/// reordered keys and malformed suffixes as index zero/one and can attach a
/// description to the wrong inventory row; malformed keys simply do not count.
bool parseSubdatasetKey( const std::string &text, const char *suffix, int &index, std::size_t &valueOffset )
{
  constexpr std::size_t kPrefixLength = 11; // "SUBDATASET_"
  if ( text.rfind( "SUBDATASET_", 0 ) != 0 )
    return false;
  std::size_t pos = kPrefixLength;
  long long parsed = 0;
  bool anyDigit = false;
  while ( pos < text.size() && text[pos] >= '0' && text[pos] <= '9' )
  {
    anyDigit = true;
    parsed = parsed * 10 + ( text[pos] - '0' );
    if ( parsed > 2147483647LL )
      return false;
    ++pos;
  }
  const std::string suffixText = suffix;
  if ( !anyDigit || text.compare( pos, suffixText.size(), suffixText ) != 0 )
    return false;
  index = static_cast<int>( parsed );
  valueOffset = pos + suffixText.size();
  return true;
}

Json::Value entryToJson( const SubdatasetEntry &entry, bool remoteContainer = false )
{
  Json::Value json;
  json["index"] = entry.index;
  // A remote SDS name embeds the full connection string (possibly
  // credentials or signed query values): only the redacted display form
  // crosses the JSON boundary. Selection stays index-based.
  if ( !remoteContainer && !entry.remoteSource )
    json["name"] = entry.name;
  json["description"] = entry.description;
  json["display"] = entry.display;
  json["kind"] = entry.kind;
  if ( !remoteContainer && !entry.remoteSource && !entry.embeddedLocalPath.empty() )
    json["embedded_local_path"] = entry.embeddedLocalPath;
  return json;
}

} // namespace

Json::Value SubdatasetEntry::toJson() const
{
  return entryToJson( *this );
}

Json::Value SubdatasetInventory::toJson() const
{
  Json::Value json;
  // #2121: the raw source spelling crosses the JSON boundary only for LOCAL
  // payloads — a subdataset whose container is remote embeds credentials in
  // its connection string, and Subdataset/VsiVirtual kinds never satisfy
  // isRemote() alone. embeddedLocalPath() is empty exactly for those remote
  // payloads; source_display (redacted) always carries the readable form.
  const ResourceUri sourceUri = ResourceUri::parse( source );
  const bool remotePayload = hasRemotePayload( sourceUri );
  if ( !remotePayload )
    json["source"] = source;
  json["source_display"] = sourceDisplay;
  json["count"] = static_cast<Json::ArrayIndex>( entries.size() );
  json["truncated"] = truncated;
  Json::Value array( Json::arrayValue );
  for ( const SubdatasetEntry &entry : entries )
    array.append( entryToJson( entry, remotePayload ) );
  json["entries"] = array;
  return json;
}

SubdatasetInventory inventorySubdatasets( const std::string &source, int maxEntries )
{
  ensureGdalRegistered();
  if ( maxEntries < 1 || maxEntries > kMaxSubdatasetEntries )
  {
    Json::Value details;
    details["max_entries"] = maxEntries;
    details["cap"] = kMaxSubdatasetEntries;
    throw GeoError( ErrorCode::InvalidArgument, "subdataset inventory cap outside bounds", details );
  }

  CPLErrorStateBackuper errorState;
  CPLErrorHandlerPusher quietErrors( CPLQuietErrorHandler );
  const std::string gdalPath = ResourceUri::toGdalPath( source );
  GDALDatasetH rawHandle = GDALOpenEx( gdalPath.c_str(), GDAL_OF_READONLY | GDAL_OF_RASTER, nullptr, nullptr, nullptr );
  if ( !rawHandle )
  {
    const char *lastError = CPLGetLastErrorMsg();
    Json::Value details;
    details["display"] = ResourceUri::parse( source ).display();
    if ( gdalPath != source )
      details["resolved_path"] = gdalPath;
    if ( lastError && *lastError )
      details["gdal_error"] = lastError;
    throw GeoError( ErrorCode::OpenFailed, "subdataset inventory: cannot open source", details );
  }
  GdalDatasetGuard handleGuard( rawHandle );
  GDALDatasetH handle = rawHandle;
  CSLConstList subdatasets = GDALGetMetadata( handle, "SUBDATASETS" );
  SubdatasetInventory inventory;
  inventory.source = source;
  const ResourceUri sourceUri = ResourceUri::parse( source );
  inventory.sourceDisplay = sourceUri.display();
  const bool remoteContainer = hasRemotePayload( sourceUri );
  if ( !subdatasets )
  {
    Json::Value details;
    details["display"] = inventory.sourceDisplay;
    throw GeoError( ErrorCode::InvalidArgument, "source carries no SUBDATASETS domain", details );
  }

  // Count declared entries first so truncation is honest.
  int declared = 0;
  for ( const char *const *item = subdatasets; *item; ++item )
  {
    int index = 0;
    std::size_t valueOffset = 0;
    if ( parseSubdatasetKey( *item, "_NAME=", index, valueOffset ) )
      ++declared;
  }

  int seen = 0;
  std::map<int, std::size_t> positionsByDeclaredIndex;
  for ( const char *const *item = subdatasets; *item; ++item )
  {
    const std::string text = *item;
    int declaredIndex = 0;
    std::size_t valueOffset = 0;
    if ( !parseSubdatasetKey( text, "_NAME=", declaredIndex, valueOffset ) )
      continue;
    ++seen;
    if ( seen > maxEntries )
      break;
    SubdatasetEntry entry;
    entry.index = declaredIndex;
    entry.name = text.substr( valueOffset );
    // Descriptions ride the sibling "_DESC=" lines (second pass below).
    const ResourceUri uri = ResourceUri::parse( entry.name );
    entry.kind = resourceKindName( uri.kind );
    entry.display = uri.display();
    // #2121 (R1): the SAME remote-payload classification gates the raw
    // name — a subdataset/virtual entry whose CONTAINER is remote embeds
    // credentials in its full connection string, and uri.isRemote() alone
    // is never true for those kinds.
    // The container is authoritative for selectors the URI parser does not
    // recognize yet (for example GTIFF_DIR). Never expose their raw names.
    entry.remoteSource = remoteContainer || hasRemotePayload( uri );
    if ( !entry.remoteSource )
      entry.embeddedLocalPath = uri.embeddedLocalPath();
    positionsByDeclaredIndex[declaredIndex] = inventory.entries.size();
    inventory.entries.push_back( entry );
  }

  // Second pass for descriptions (GDAL lists NAME/DESC as separate lines of
  // the same index).
  for ( const char *const *item = subdatasets; *item; ++item )
  {
    const std::string text = *item;
    int declaredIndex = 0;
    std::size_t valueOffset = 0;
    if ( !parseSubdatasetKey( text, "_DESC=", declaredIndex, valueOffset ) )
      continue;
    const auto position = positionsByDeclaredIndex.find( declaredIndex );
    if ( position != positionsByDeclaredIndex.end() )
      inventory.entries[position->second].description = text.substr( valueOffset );
  }

  inventory.truncated = declared > maxEntries;
  return inventory;
}

RasterMetadata inspectSubdataset( const std::string &subdatasetName )
{
  if ( subdatasetName.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "subdataset selector is empty" );
  const ResourceUri uri = ResourceUri::parse( subdatasetName );
  // Trust boundary: only real subdataset selectors are projected. Plain local
  // paths belong to inspectRaster; refusing here prevents the inventory and
  // the projection from drifting into two overlapping surfaces.
  if ( uri.kind != ResourceKind::Subdataset )
  {
    Json::Value details;
    details["kind"] = resourceKindName( uri.kind );
    details["display"] = uri.display();
    throw GeoError( ErrorCode::InvalidArgument, "not a subdataset selector; inspect plain sources with inspectRaster", details );
  }
  return inspectRaster( subdatasetName );
}

} // namespace sicnu::geo::io
