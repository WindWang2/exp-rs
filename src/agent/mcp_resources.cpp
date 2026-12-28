// mcp_resources.cpp — see mcp_resources.h for the contract.
#include "mcp_resources.h"

// ACP-safe string→fs::path boundary (see platform/portable.h toLocalPath).
#include "platform/portable.h"

#include "processing/framework/execution_id.h"
#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"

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
using sicnu::outputs::ArchiveLedger;

/// Phase-4 (WP A): installed by the spatial-tool registration; see
/// mcp_resources.h. ONE mutex guards both the install and the read side
/// (reads ride MCP worker threads, the write happens at registration).
ArchiveLedgerResolver g_archiveLedgerResolver;
std::mutex g_archiveLedgerResolverMutex;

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
  std::ifstream in( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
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
  // Phase-4 (WP A): the archive ledger for the CURRENT workspace arrives
  // through the resolver hook installed by the spatial-tool registration.
  // No resolver (tests / tool-less use) → the historical live-file-only
  // behavior, byte-for-byte.
  ArchiveLedger ledger;
  bool haveLedger = false;
  {
    const std::lock_guard<std::mutex> guard( g_archiveLedgerResolverMutex );
    if ( g_archiveLedgerResolver )
      haveLedger = g_archiveLedgerResolver( ledger );
  }
  return readOutputResourceWithLedger( records, uri, haveLedger ? &ledger : nullptr );
}

void setArchiveLedgerResolver( ArchiveLedgerResolver resolver )
{
  const std::lock_guard<std::mutex> guard( g_archiveLedgerResolverMutex );
  g_archiveLedgerResolver = std::move( resolver );
}

OutputResourceRead readOutputResourceWithLedger( const std::vector<OutputRecord> &records,
                                                 const std::string &uri,
                                                 const sicnu::outputs::ArchiveLedger *ledger )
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

  // Phase-4 (WP A): the live file may have MOVED into the archive cold dir
  // (outputs archive keeps the record, the file left). When the direct
  // path is not a readable regular file and the ledger has a matching row,
  // the VERIFIED cold copy is served instead — the bytes are never served
  // unproven (missing or failing verification → resource missing, GOAL
  // phase-4 autonomy default 2). An intact live file always wins, with no
  // ledger round trip and no behavior change.
  std::optional<OutputRecord> effective = found;
  if ( ledger )
  {
    std::error_code liveEc;
    const std::filesystem::file_status liveStatus =
        std::filesystem::symlink_status( sicnu::portable::toLocalPath( effective->path ), liveEc );
    if ( liveEc || liveStatus.type() != std::filesystem::file_type::regular )
    {
      const std::optional<sicnu::outputs::ArchiveLedgerEntry> entry =
          findArchiveEntry( *ledger, found->executionId, found->assetId );
      if ( entry )
      {
        const sicnu::outputs::ColdCopyStatus cold = verifyColdCopy( *ledger, *entry );
        if ( !cold.present )
        {
          result.errorCode = -32001;
          result.errorMessage =
              "resource missing: archived copy is gone from the cold dir: " + cold.error;
          return result;
        }
        if ( !cold.verified )
        {
          result.errorCode = -32001;
          result.errorMessage =
              "resource missing: archived copy failed verification (" + cold.error + ")";
          return result;
        }
        effective->path = cold.coldPath;
        result.archived = true;
      }
    }
  }

  // A symlink or other non-regular file at a governed path (FIFO, device, or
  // a catalog entry replaced by a link — reachable via asset:relink) must
  // answer "missing". symlink_status does not follow links. is_regular_file
  // (path), status(), file_size, ifstream and sha256HexFile do, and would
  // publish or hash the link target (up to 8 MiB).
  std::error_code typeEc;
  const std::filesystem::file_status typeStatus = std::filesystem::symlink_status( sicnu::portable::toLocalPath( effective->path ), typeEc );
  if ( typeEc || typeStatus.type() != std::filesystem::file_type::regular )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: not a regular file: " + effective->path;
    return result;
  }

  // Size comes FIRST: a file beyond the blob cap is never fully read into
  // memory (the digest streams in 64 KiB chunks instead).
  std::error_code sizeEc;
  const long long declaredSize = static_cast<long long>( std::filesystem::file_size( sicnu::portable::toLocalPath( effective->path ), sizeEc ) );
  if ( sizeEc )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: " + effective->path;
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
    const std::filesystem::file_status blobStatus = std::filesystem::symlink_status( sicnu::portable::toLocalPath( effective->path ), blobTypeEc );
    if ( blobTypeEc || blobStatus.type() != std::filesystem::file_type::regular )
    {
      result.errorCode = -32001;
      result.errorMessage = "resource missing: not a regular file: " + effective->path;
      return result;
    }
    long long size = 0;
    bool readable = false;
    content = readFileForRead( effective->path, kMaxResourceBlobBytes, &size, &readable );
    if ( !readable )
    {
      result.errorCode = -32001;
      result.errorMessage = "resource missing: " + effective->path;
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
  const std::filesystem::file_status hashStatus = std::filesystem::symlink_status( sicnu::portable::toLocalPath( effective->path ), hashTypeEc );
  if ( hashTypeEc || hashStatus.type() != std::filesystem::file_type::regular )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: not a regular file: " + effective->path;
    return result;
  }
  result.sha256 = sicnu::outputs::sha256HexFile( effective->path );
  if ( result.sha256.empty() )
  {
    result.errorCode = -32001;
    result.errorMessage = "resource missing: " + effective->path;
    return result;
  }
  // R2-07: a file that grew past the blob cap between the size stat and the
  // streamed hash must report the size its digest actually covers — the stat
  // above can predate growth, which would leave sizeBytes and sha256
  // describing different snapshots.
  std::error_code freshSizeEc;
  const long long freshSize = static_cast<long long>( std::filesystem::file_size( sicnu::portable::toLocalPath( effective->path ), freshSizeEc ) );
  if ( !freshSizeEc )
    result.sizeBytes = freshSize;
  result.ok = true;
  result.asManifest = true;
  Json::Value manifest( Json::objectValue );
  manifest["schema"] = "sicnu.resource-manifest/1";
  manifest["uri"] = uri;
  manifest["path"] = effective->path;
  // AG3-01-F09 residual: the manifest is the client's traversal contract —
  // like result.sizeBytes (R2-07) it must carry the post-hash re-stat so
  // sizeBytes and sha256 describe the same snapshot, not the pre-growth stat.
  manifest["sizeBytes"] = static_cast<Json::Int64>( result.sizeBytes );
  manifest["sha256"] = result.sha256;
  manifest["mimeType"] = result.mimeType;
  manifest["blobLimitBytes"] = static_cast<Json::Int64>( kMaxResourceBlobBytes );
  manifest["readHint"] = "use the artifact_read meta tool on \"path\" with offset/length slices "
                         "(max 262144 bytes per call) to traverse this file";
  // Phase-4 (WP A): disclose when the bytes came from the archive cold dir.
  if ( result.archived )
    manifest["archived"] = true;
  result.manifestJson = manifest;
  result.readHint = manifest["readHint"].asString();
  return result;
}

// ── Outputs management phase-2 (WP A): subscription + push core ──────────

namespace
{

/// Splits the path segment after "exp-rs://outputs/" into its "/"-separated
/// parts. Returns an empty vector for the bare scheme root.
std::vector<std::string> outputUriSegments( const std::string &uri )
{
    static const std::string prefix = "exp-rs://outputs/";
    if ( uri.rfind( prefix, 0 ) != 0 )
        return {};
    const std::string rest = uri.substr( prefix.size() );
    std::vector<std::string> segments;
    std::string current;
    for ( const char c : rest )
    {
        if ( c == '/' )
        {
            segments.push_back( current );
            current.clear();
        }
        else
        {
            current.push_back( c );
        }
    }
    if ( !current.empty() || !rest.empty() )
        segments.push_back( current );
    return segments;
}

bool validEventKind( const std::string &kind )
{
    return kind == "created" || kind == "updated" || kind == "discarded" || kind == "archived";
}

} // namespace

OutputSubscriptionTarget parseOutputSubscriptionTarget( const std::string &uri )
{
    OutputSubscriptionTarget target;
    target.uri = uri;
    if ( uri == "exp-rs://outputs/recent" )
    {
        target.error = "the recent collection is not subscribable; subscribe per execution "
                       "(exp-rs://outputs/{executionId}) or per artifact";
        return target;
    }
    const std::vector<std::string> segments = outputUriSegments( uri );
    if ( segments.empty() || segments.front().empty() )
    {
        target.error = "invalid exp-rs://outputs uri: " + uri;
        return target;
    }
    target.executionId = segments.front();
    if ( segments.size() == 1 )
    {
        // Execution-level: every artifact of one run.
        target.valid = true;
        target.executionLevel = true;
        return target;
    }
    if ( segments.size() == 2 && !segments[1].empty() )
    {
        target.valid = true;
        target.assetId = segments[1];
        return target;
    }
    target.error = "invalid exp-rs://outputs subscription uri (expected /{executionId} or "
                   "/{executionId}/{assetId}): " + uri;
    return target;
}

bool outputSubscriptionMatches( const std::string &subscribedUri, const OutputResourceEvent &event )
{
    if ( subscribedUri == event.uri && !event.uri.empty() )
        return true;
    const OutputSubscriptionTarget target = parseOutputSubscriptionTarget( subscribedUri );
    if ( !target.valid || !target.executionLevel )
        return false;
    return target.executionId == event.executionId;
}

bool OutputSubscriptionTable::subscribe( const std::string &session, const std::string &uri )
{
    const std::lock_guard<std::mutex> lock( m_mutex );
    std::set<std::string> &set = m_bySession[session];
    if ( set.count( uri ) > 0 )
        return true; // idempotent duplicate
    if ( static_cast<int>( set.size() ) >= kMaxSubscriptionsPerSession )
        return false;
    set.insert( uri );
    m_byUri[uri].insert( session );
    return true;
}

bool OutputSubscriptionTable::unsubscribe( const std::string &session, const std::string &uri )
{
    const std::lock_guard<std::mutex> lock( m_mutex );
    const auto sessionIt = m_bySession.find( session );
    if ( sessionIt == m_bySession.end() || sessionIt->second.erase( uri ) == 0 )
        return false;
    const auto uriIt = m_byUri.find( uri );
    if ( uriIt != m_byUri.end() )
    {
        uriIt->second.erase( session );
        if ( uriIt->second.empty() )
            m_byUri.erase( uriIt );
    }
    if ( sessionIt->second.empty() )
        m_bySession.erase( sessionIt );
    return true;
}

void OutputSubscriptionTable::dropSession( const std::string &session )
{
    const std::lock_guard<std::mutex> lock( m_mutex );
    const auto sessionIt = m_bySession.find( session );
    if ( sessionIt == m_bySession.end() )
        return;
    for ( const std::string &uri : sessionIt->second )
    {
        const auto uriIt = m_byUri.find( uri );
        if ( uriIt != m_byUri.end() )
        {
            uriIt->second.erase( session );
            if ( uriIt->second.empty() )
                m_byUri.erase( uriIt );
        }
    }
    m_bySession.erase( sessionIt );
}

bool OutputSubscriptionTable::hasSubscriberForEvent( const OutputResourceEvent &event ) const
{
    const std::lock_guard<std::mutex> lock( m_mutex );
    for ( const auto &entry : m_byUri )
        if ( outputSubscriptionMatches( entry.first, event ) )
            return true;
    return false;
}

int OutputSubscriptionTable::subscriptionCount( const std::string &session ) const
{
    const std::lock_guard<std::mutex> lock( m_mutex );
    const auto it = m_bySession.find( session );
    return it == m_bySession.end() ? 0 : static_cast<int>( it->second.size() );
}

size_t OutputSubscriptionTable::size() const
{
    const std::lock_guard<std::mutex> lock( m_mutex );
    size_t total = 0;
    for ( const auto &entry : m_bySession )
        total += entry.second.size();
    return total;
}

OutputNotificationProjector::OutputNotificationProjector( const OutputSubscriptionTable &table,
                                                          long long mergeWindowMs )
    : m_table( table )
    , m_mergeWindowMs( mergeWindowMs )
{
}

std::vector<OutputResourceNotification> OutputNotificationProjector::project(
    const OutputResourceEvent &event, long long nowMs )
{
    std::vector<OutputResourceNotification> out;
    if ( event.uri.empty() || !validEventKind( event.kind ) )
        return out; // malformed events never notify
    if ( !m_table.hasSubscriberForEvent( event ) )
        return out;

    OutputResourceNotification updated;
    updated.method = "notifications/resources/updated";
    updated.params["uri"] = event.uri;
    updated.params["kind"] = event.kind;
    updated.params["executionId"] = event.executionId;
    updated.params["assetId"] = event.assetId;
    out.push_back( std::move( updated ) );

    if ( m_listChangedDeadlineMs < 0 )
        m_listChangedDeadlineMs = nowMs + m_mergeWindowMs;
    return out;
}

std::vector<OutputResourceNotification> OutputNotificationProjector::flushDue( long long nowMs )
{
    std::vector<OutputResourceNotification> out;
    if ( m_listChangedDeadlineMs < 0 || nowMs < m_listChangedDeadlineMs )
        return out;
    m_listChangedDeadlineMs = -1;
    OutputResourceNotification listChanged;
    listChanged.method = "notifications/resources/list_changed";
    listChanged.params = Json::Value( Json::objectValue ); // spec: no params
    out.push_back( std::move( listChanged ) );
    return out;
}

bool OutputNotificationProjector::pendingListChanged() const
{
    return m_listChangedDeadlineMs >= 0;
}

long long OutputNotificationProjector::pendingListChangedDueInMs( long long nowMs ) const
{
    if ( m_listChangedDeadlineMs < 0 )
        return -1;
    return m_listChangedDeadlineMs - nowMs;
}

} // namespace sicnu::agent
