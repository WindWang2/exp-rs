// mcp_resources.cpp — see mcp_resources.h for the contract.
#include "mcp_resources.h"

#include "processing/framework/execution_id.h"
#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <system_error>

namespace sicnu::agent
{

namespace
{

using sicnu::outputs::OutputRecord;

constexpr const char *kRecentSegment = "recent";

std::string base64Encode( const std::string &raw )
{
  static const char *kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve( ( ( raw.size() + 2 ) / 3 ) * 4 );
  size_t i = 0;
  while ( i + 3 <= raw.size() )
  {
    const unsigned n = ( static_cast<unsigned char>( raw[i] ) << 16 ) |
                       ( static_cast<unsigned char>( raw[i + 1] ) << 8 ) |
                       static_cast<unsigned char>( raw[i + 2] );
    out.push_back( kAlphabet[( n >> 18 ) & 0x3F] );
    out.push_back( kAlphabet[( n >> 12 ) & 0x3F] );
    out.push_back( kAlphabet[( n >> 6 ) & 0x3F] );
    out.push_back( kAlphabet[n & 0x3F] );
    i += 3;
  }
  const size_t rest = raw.size() - i;
  if ( rest == 1 )
  {
    const unsigned n = static_cast<unsigned char>( raw[i] ) << 16;
    out.push_back( kAlphabet[( n >> 18 ) & 0x3F] );
    out.push_back( kAlphabet[( n >> 12 ) & 0x3F] );
    out.push_back( '=' );
    out.push_back( '=' );
  }
  else if ( rest == 2 )
  {
    const unsigned n = ( static_cast<unsigned char>( raw[i] ) << 16 ) |
                       ( static_cast<unsigned char>( raw[i + 1] ) << 8 );
    out.push_back( kAlphabet[( n >> 18 ) & 0x3F] );
    out.push_back( kAlphabet[( n >> 12 ) & 0x3F] );
    out.push_back( kAlphabet[( n >> 6 ) & 0x3F] );
    out.push_back( '=' );
  }
  return out;
}

/// Reads at most `maxBytes + 1` bytes so a file that grew past the cap
/// between the caller's size check and this open is DETECTED (size > cap),
/// never blindly inflated into memory. No seekg/tellg: a non-regular file
/// that slips through would previously produce tellg() == -1 and an
/// std::string length_error.
std::string readFileForRead( const std::string &path, long long maxBytes, long long *sizeOut, bool *ok )
{
  *ok = false;
  *sizeOut = 0;
  std::ifstream in( path, std::ios::binary );
  if ( !in )
    return {};
  std::string content( static_cast<size_t>( maxBytes ) + 1, '\0' );
  in.read( content.data(), static_cast<std::streamsize>( content.size() ) );
  const std::streamsize got = in.gcount();
  if ( got < 0 || in.bad() || ( got == 0 && !in.eof() ) )
    return {};
  content.resize( static_cast<size_t>( got ) );
  *sizeOut = static_cast<long long>( got );
  *ok = true;
  return content;
}

std::string recentUri()
{
  return std::string( kOutputUriScheme ) + "/" + kRecentSegment;
}

} // namespace

OutputResourceUri parseOutputResourceUri( const std::string &uri )
{
  OutputResourceUri parsed;
  const std::string prefix = std::string( kOutputUriScheme ) + "/";
  if ( uri.rfind( prefix, 0 ) != 0 )
  {
    parsed.error = std::string( "unsupported resource uri (expected ") + kOutputUriScheme + "/...)";
    return parsed;
  }
  std::string rest = uri.substr( prefix.size() );
  if ( rest == kRecentSegment )
  {
    parsed.valid = true;
    parsed.recent = true;
    return parsed;
  }
  // {executionId}/{assetId} — exactly two non-empty path segments.
  const size_t slash = rest.find( '/' );
  if ( slash == std::string::npos || slash == 0 || slash + 1 >= rest.size() ||
       rest.find( '/', slash + 1 ) != std::string::npos )
  {
    parsed.error = std::string( "malformed output resource uri (expected ") + kOutputUriScheme +
                   "/{executionId}/{assetId} or " + kOutputUriScheme + "/recent)";
    return parsed;
  }
  parsed.executionId = rest.substr( 0, slash );
  parsed.assetId = rest.substr( slash + 1 );
  if ( !sicnu::processing::ExecutionId::fromWire( QString::fromStdString( parsed.executionId ) ) )
  {
    parsed.error = std::string( "executionId segment is not an Execution Id wire form (task-<taskId>)");
    return parsed;
  }
  parsed.valid = true;
  return parsed;
}

std::string outputResourceMimeType( const OutputRecord &record )
{
  const std::string lowered = [&]
  {
    std::string out = record.format;
    std::transform( out.begin(), out.end(), out.begin(), []( unsigned char c ) { return std::tolower( c ); } );
    return out;
  }();
  if ( lowered == "gtiff" || lowered == "geotiff" )
    return "image/tiff";
  if ( lowered == "geojson" )
    return "application/geo+json";
  if ( lowered == "gpkg" )
    return "application/geopackage+sqlite3";
  if ( lowered == "png" )
    return "image/png";
  if ( lowered == "jpeg" || lowered == "jpg" )
    return "image/jpeg";
  if ( lowered == "csv" )
    return "text/csv";
  if ( lowered == "pdf" )
    return "application/pdf";
  return "application/octet-stream";
}

std::string outputResourceUriFor( const OutputRecord &record )
{
  return std::string( kOutputUriScheme ) + "/" + record.executionId + "/" + record.assetId;
}

OutputResourcePage listOutputResources( const std::vector<OutputRecord> &records, int limit, int cursor )
{
  // Stable ordering identical to OutputCatalog::query.
  std::vector<const OutputRecord *> ordered;
  ordered.reserve( records.size() );
  for ( const OutputRecord &record : records )
    ordered.push_back( &record );
  std::stable_sort( ordered.begin(), ordered.end(), []( const OutputRecord *a, const OutputRecord *b )
  {
    if ( a->completedAtMs != b->completedAtMs )
      return a->completedAtMs > b->completedAtMs;
    return a->assetId < b->assetId;
  } );

  OutputResourcePage page;
  int clampedLimit = limit <= 0 ? 50 : limit;
  clampedLimit = std::clamp( clampedLimit, 1, kMaxResourcesPage );

  const auto descriptorFor = []( const OutputRecord &record )
  {
    OutputResourceDescriptor descriptor;
    descriptor.uri = outputResourceUriFor( record );
    descriptor.name = record.displayName.empty() ? record.assetId : record.displayName;
    descriptor.description = "Generated output " + record.executionId + " (" +
                             sicnu::outputs::outputStateToString( record.state ) + ")";
    descriptor.mimeType = outputResourceMimeType( record );
    return descriptor;
  };

  // cursor < 0 treats the listing as the virtual "recent" collection head.
  const size_t begin = cursor < 0 ? 0 : static_cast<size_t>( cursor );
  if ( begin >= ordered.size() )
  {
    page.nextCursor = 0;
    return page;
  }
  const size_t end = std::min( ordered.size(), begin + static_cast<size_t>( clampedLimit ) );
  for ( size_t i = begin; i < end; ++i )
    page.resources.push_back( descriptorFor( *ordered[i] ) );
  page.nextCursor = end < ordered.size() ? static_cast<int>( end ) : 0;
  return page;
}

Json::Value outputResourceTemplates()
{
  Json::Value templates( Json::arrayValue );
  Json::Value artifact( Json::objectValue );
  artifact["uriTemplate"] = std::string( kOutputUriScheme ) + "/{executionId}/{assetId}";
  artifact["name"] = "Generated output artifact";
  artifact["description"] = "One artifact committed by an execution (executionId = task-<taskId> wire "
                            "form, assetId = governed asset id).";
  artifact["mimeType"] = "application/octet-stream";
  templates.append( artifact );
  Json::Value recent( Json::objectValue );
  recent["uriTemplate"] = recentUri();
  recent["name"] = "Recent outputs";
  recent["description"] = "The most recently completed generated outputs (listing resource).";
  templates.append( recent );
  return templates;
}

OutputResourceRead readOutputResource( const std::vector<OutputRecord> &records, const std::string &uri )
{
  OutputResourceRead result;
  result.uri = uri;

  const OutputResourceUri parsed = parseOutputResourceUri( uri );
  if ( !parsed.valid )
  {
    result.errorCode = -32602;
    result.errorMessage = parsed.error;
    return result;
  }

  // Resolve the record: exact (executionId, assetId), or the head of the
  // recent listing for the virtual collection.
  std::optional<OutputRecord> found;
  if ( parsed.recent )
  {
    const OutputResourcePage head = listOutputResources( records, 1, 0 );
    if ( !head.resources.empty() )
    {
      const std::string headUri = head.resources.front().uri;
      for ( const OutputRecord &record : records )
        if ( outputResourceUriFor( record ) == headUri )
          found = record;
    }
    if ( !found )
    {
      result.errorCode = -32001;
      result.errorMessage = "resource missing: no generated outputs exist";
      return result;
    }
  }
  else
  {
    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( records );
    found = catalog.find( parsed.executionId, parsed.assetId );
    if ( !found )
    {
      result.errorCode = -32602;
      result.errorMessage = "unknown resource: " + uri;
      return result;
    }
  }

  result.mimeType = outputResourceMimeType( *found );

  // A symlink or other non-regular file at a governed path (FIFO, device, or
  // a catalog entry replaced by a link — reachable via asset:relink) must
  // answer "missing". symlink_status does not follow links. is_regular_file
  // (path), status(), file_size, ifstream and sha256HexFile do, and would
  // publish or hash the link target (up to 8 MiB).
  std::error_code typeEc;
  const std::filesystem::file_status typeStatus = std::filesystem::symlink_status( found->path, typeEc );
  if ( typeEc || typeStatus.type() != std::filesystem::file_type::regular )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: not a regular file: " + found->path;
    return result;
  }

  // Size comes FIRST: a file beyond the blob cap is never fully read into
  // memory (the digest streams in 64 KiB chunks instead).
  std::error_code sizeEc;
  const long long declaredSize = static_cast<long long>( std::filesystem::file_size( found->path, sizeEc ) );
  if ( sizeEc )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: " + found->path;
    return result;
  }
  result.sizeBytes = declaredSize;

  bool useBlob = declaredSize <= kMaxResourceBlobBytes;
  std::string content;
  if ( useBlob )
  {
    // R2-06: same recheck the streamed path does — a path swapped to a
    // symlink between the first type stat and this read must not have its
    // link target base64-shipped to the client.
    std::error_code blobTypeEc;
    const std::filesystem::file_status blobStatus = std::filesystem::symlink_status( found->path, blobTypeEc );
    if ( blobTypeEc || blobStatus.type() != std::filesystem::file_type::regular )
    {
      result.errorCode = -32001;
      result.errorMessage = "resource missing: not a regular file: " + found->path;
      return result;
    }
    long long size = 0;
    bool readable = false;
    content = readFileForRead( found->path, kMaxResourceBlobBytes, &size, &readable );
    if ( !readable )
    {
      result.errorCode = -32001;
      result.errorMessage = "resource missing: " + found->path;
      return result;
    }
    if ( size > kMaxResourceBlobBytes )
    {
      // Grew past the cap between the stat and the read — fall through to
      // the streamed manifest answer instead of holding cap+1 bytes.
      useBlob = false;
    }
    else
    {
      result.sha256 = sicnu::outputs::sha256HexBytes( content.data(), content.size() );
      result.ok = true;
      result.blob = true;
      result.blobBase64 = base64Encode( content );
      return result;
    }
  }

  // Large artifact: manifest + chunked-read guidance instead of bytes. The
  // digest streams; no blob-sized allocation ever happens. sha256HexFile
  // follows symlinks, so refuse again if the path was replaced by a link
  // after the size stat — the hash must not run on one.
  std::error_code hashTypeEc;
  const std::filesystem::file_status hashStatus = std::filesystem::symlink_status( found->path, hashTypeEc );
  if ( hashTypeEc || hashStatus.type() != std::filesystem::file_type::regular )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: not a regular file: " + found->path;
    return result;
  }
  result.sha256 = sicnu::outputs::sha256HexFile( found->path );
  if ( result.sha256.empty() )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: " + found->path;
    return result;
  }
  // R2-07: a file that grew past the blob cap between the size stat and the
  // streamed hash must report the size its digest actually covers — the stat
  // above can predate growth, which would leave sizeBytes and sha256
  // describing different snapshots.
  std::error_code freshSizeEc;
  const long long freshSize = static_cast<long long>( std::filesystem::file_size( found->path, freshSizeEc ) );
  if ( !freshSizeEc )
    result.sizeBytes = freshSize;
  result.ok = true;
  result.asManifest = true;
  Json::Value manifest( Json::objectValue );
  manifest["schema"] = "sicnu.resource-manifest/1";
  manifest["uri"] = uri;
  manifest["path"] = found->path;
  manifest["sizeBytes"] = static_cast<Json::Int64>( declaredSize );
  manifest["sha256"] = result.sha256;
  manifest["mimeType"] = result.mimeType;
  manifest["blobLimitBytes"] = static_cast<Json::Int64>( kMaxResourceBlobBytes );
  manifest["readHint"] = "use the artifact_read meta tool on \"path\" with offset/length slices "
                         "(max 262144 bytes per call) to traverse this file";
  result.manifestJson = manifest;
  result.readHint = manifest["readHint"].asString();
  return result;
}

} // namespace sicnu::agent
