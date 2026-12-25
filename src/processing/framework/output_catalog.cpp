#include <stdexcept>
#include "geospatial/util/atomic_fs.h"
#include "processing/framework/output_catalog.h"

#include "platform/portable.h"

#include "agent/harness/jsonio.h"

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace sicnu::outputs
{

std::vector<std::string> archiveLedgerPathsForStore( const std::string &storePath )
{
  std::vector<std::string> paths;
  if ( storePath.empty() )
    return paths;
  namespace fs = std::filesystem;
  const fs::path store = portable::pathFromUtf8( storePath );
  const std::string storeName = portable::pathToUtf8( store.filename() );
  static constexpr const char *kStoreSuffix = ".governance.db";
  std::string base = storeName;
  if ( base.empty() )
    return paths;
  if ( !base.ends_with( kStoreSuffix ) )
  {
    // Not the conventional store name (a hand-opened DB): fall back to the
    // stem so the candidates still land next to the store file.
    base = portable::pathToUtf8( store.stem() );
  }
  else
  {
    base.resize( base.size() - std::char_traits<char>::length( kStoreSuffix ) );
  }
  if ( base.empty() )
    return paths;
  const fs::path dir = store.parent_path();
  for ( const char *suffix : { ".qgz.output-archive.json", ".qgs.output-archive.json" } )
    paths.push_back( portable::pathToUtf8( dir / portable::pathFromUtf8( base + suffix ) ) );
  // The archive command names the ledger after the PROJECT path, so the
  // exact candidates above miss any project whose name does not end in
  // .qgz/.qgs (extension-less or multi-dot names — R2-8). A sorted glob of
  // <base>*.output-archive.json beside the store covers those shapes
  // deterministically; the exact candidates keep priority.
  std::vector<std::string> globbed;
  std::error_code iterEc;
  const std::string prefix = base + ".";
  fs::directory_iterator it( dir, fs::directory_options::skip_permission_denied, iterEc );
  if ( !iterEc )
  {
    for ( const fs::directory_entry &entry : it )
    {
      std::error_code entryEc;
      if ( !entry.is_regular_file( entryEc ) || entryEc )
        continue;
      const std::string name = portable::pathToUtf8( entry.path().filename() );
      if ( name.size() <= prefix.size() || name.rfind( prefix, 0 ) != 0 ||
           !name.ends_with( ".output-archive.json" ) )
        continue;
      const std::string candidate = portable::pathToUtf8( dir / portable::pathFromUtf8( name ) );
      if ( std::find( paths.begin(), paths.end(), candidate ) == paths.end() )
        globbed.push_back( std::move( candidate ) );
    }
  }
  std::sort( globbed.begin(), globbed.end() );
  paths.insert( paths.end(), globbed.begin(), globbed.end() );
  return paths;
}

namespace
{

/// Phase-2 (WP B) index schema (GOAL autonomy default 1).
constexpr const char *kIndexSchema = "sicnu.output-index/1";

long long nowEpochMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch() )
      .count();
}

} // namespace

namespace
{

std::string toLowerAscii( const std::string &text )
{
  std::string out;
  out.reserve( text.size() );
  for ( const char c : text )
    out.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) ) );
  return out;
}

bool matches( const OutputRecord &record, const OutputQuery &query )
{
  if ( !query.executionId.empty() && record.executionId != query.executionId )
    return false;
  if ( query.fromMs > 0 && record.completedAtMs < query.fromMs )
    return false;
  if ( query.toMs > 0 && record.completedAtMs > query.toMs )
    return false;
  if ( !query.state.empty() && outputStateToString( record.state ) != toLowerAscii( query.state ) )
    return false;
  if ( !query.kind.empty() && record.kind != query.kind )
    return false;
  return true;
}

/// Sorts the matched pointers (completedAtMs desc, assetId asc — one shared
/// comparator for the linear and indexed paths) and builds one page.
OutputPage paginate( std::vector<const OutputRecord *> matched, int limit, int cursor )
{
  OutputPage page;
  page.total = static_cast<long long>( matched.size() );

  std::stable_sort( matched.begin(), matched.end(), []( const OutputRecord *a, const OutputRecord *b )
  {
    if ( a->completedAtMs != b->completedAtMs )
      return a->completedAtMs > b->completedAtMs;
    return a->assetId < b->assetId;
  } );

  int clampedLimit = limit <= 0 ? 100 : limit;
  clampedLimit = std::clamp( clampedLimit, 1, kMaxPageSize );

  if ( cursor < 0 || static_cast<size_t>( cursor ) >= matched.size() )
  {
    page.records.clear();
    page.nextCursor = 0;
    return page;
  }

  const size_t begin = static_cast<size_t>( cursor );
  const size_t end = std::min( matched.size(), begin + static_cast<size_t>( clampedLimit ) );
  page.records.reserve( end - begin );
  for ( size_t i = begin; i < end; ++i )
    page.records.push_back( *matched[i] );

  page.nextCursor = end < matched.size() ? static_cast<int>( end ) : 0;
  return page;
}

} // namespace

std::optional<OutputState> outputStateFromString( const std::string &text )
{
  const std::string lowered = toLowerAscii( text );
  if ( lowered == "temp" )
    return OutputState::Temp;
  if ( lowered == "committed" )
    return OutputState::Committed;
  if ( lowered == "archived" )
    return OutputState::Archived;
  if ( lowered == "orphaned" )
    return OutputState::Orphaned;
  return std::nullopt;
}

std::string outputStateToString( OutputState state )
{
  switch ( state )
  {
    case OutputState::Temp:
      return "temp";
    case OutputState::Committed:
      return "committed";
    case OutputState::Archived:
      return "archived";
    case OutputState::Orphaned:
      return "orphaned";
  }
  return "committed";
}

void OutputCatalog::replaceRecords( std::vector<OutputRecord> records )
{
  m_records = std::move( records );
  m_indexValid = false;
  m_indexStaleRequested = false; // a fresh snapshot supersedes a loaded index
  m_indexLoaded = false;
}

void OutputCatalog::addRecords( const std::vector<OutputRecord> &records )
{
  for ( const OutputRecord &record : records )
  {
    const auto it = std::find_if( m_records.begin(), m_records.end(), [&]( const OutputRecord &known )
                                  { return known.executionId == record.executionId && known.assetId == record.assetId; } );
    if ( it == m_records.end() )
      m_records.push_back( record );
  }
  m_indexValid = false;
}

void OutputCatalog::removeRecords( const std::vector<std::pair<std::string, std::string>> &keys )
{
  if ( keys.empty() )
    return;
  const auto shouldRemove = [&keys]( const OutputRecord &record )
  {
    for ( const auto &key : keys )
      if ( record.executionId == key.first && record.assetId == key.second )
        return true;
    return false;
  };
  m_records.erase( std::remove_if( m_records.begin(), m_records.end(), shouldRemove ), m_records.end() );
  m_indexValid = false;
}

OutputPage OutputCatalog::query( const OutputQuery &query, int limit, int cursor ) const
{
  // Phase-2 (WP B): an executionId-only query answers from the reverse
  // index (O(1) bucket) with the identical ordering/pagination contract.
  if ( !query.executionId.empty() && query.fromMs == 0 && query.toMs == 0
       && query.state.empty() && query.kind.empty() )
    return queryByExecution( query.executionId, limit, cursor );

  std::vector<const OutputRecord *> matched;
  for ( const OutputRecord &record : m_records )
    if ( matches( record, query ) )
      matched.push_back( &record );

  return paginate( matched, limit, cursor );
}

OutputPage OutputCatalog::queryByExecution( const std::string &executionId, int limit, int cursor ) const
{
  // A loaded index mapping over an empty snapshot: nothing to page through
  // (the index is a directory, not a record store) — reported stale so the
  // adapter knows records must be collected.
  if ( m_indexLoaded && m_records.empty() )
  {
    OutputPage empty;
    empty.indexStale = true;
    return empty;
  }

  // A failed loadIndex armed the stale flag: this answer comes from the
  // linear (rebuilt) path — report it, then serve cleanly from here on.
  const bool wasStaleRequest = m_indexStaleRequested;
  if ( !m_indexValid )
  {
    rebuildIndex(); // same-frame rebuild (GOAL default 2)
    m_indexStaleRequested = false;
  }

  const auto bucketIt = m_executionIndex.find( executionId );
  if ( bucketIt == m_executionIndex.end() )
  {
    OutputPage empty;
    empty.indexStale = wasStaleRequest;
    return empty;
  }

  std::vector<const OutputRecord *> matched;
  matched.reserve( bucketIt->second.size() );
  for ( const size_t slot : bucketIt->second )
    matched.push_back( &m_records[slot] );
  OutputPage page = paginate( matched, limit, cursor );
  page.indexStale = wasStaleRequest;
  return page;
}

std::optional<OutputRecord> OutputCatalog::find( const std::string &executionId, const std::string &assetId ) const
{
  for ( const OutputRecord &record : m_records )
    if ( record.executionId == executionId && record.assetId == assetId )
      return record;
  return std::nullopt;
}

void OutputCatalog::rebuildIndex() const
{
  m_executionIndex.clear();
  m_executionIndex.reserve( m_records.size() / 4 + 16 );
  for ( size_t i = 0; i < m_records.size(); ++i )
    m_executionIndex[m_records[i].executionId].push_back( i );
  m_indexAssetCount = m_records.size();
  m_indexBuiltAtMs = nowEpochMs();
  m_indexValid = true;
}

bool OutputCatalog::saveIndex( const std::string &path ) const
{
  if ( !m_indexValid )
    rebuildIndex();

  Json::Value root( Json::objectValue );
  root["schema"] = kIndexSchema;
  root["builtAtMs"] = static_cast<Json::Int64>( m_indexBuiltAtMs );
  Json::Value entries( Json::arrayValue );
  // Deterministic serialization: executions ascending, assetIds within a
  // bucket ascending — the file is byte-stable across equal snapshots.
  std::vector<std::string> executions;
  executions.reserve( m_executionIndex.size() );
  for ( const auto &entry : m_executionIndex )
    executions.push_back( entry.first );
  std::sort( executions.begin(), executions.end() );
  for ( const std::string &executionId : executions )
  {
    Json::Value entry( Json::objectValue );
    entry["executionId"] = executionId;
    std::vector<std::string> assetIds;
    for ( const size_t slot : m_executionIndex.at( executionId ) )
      assetIds.push_back( m_records[slot].assetId );
    std::sort( assetIds.begin(), assetIds.end() );
    Json::Value ids( Json::arrayValue );
    for ( const std::string &assetId : assetIds )
      ids.append( assetId );
    entry["assetIds"] = ids;
    entries.append( entry );
  }
  root["entries"] = entries;

  // Atomic write: temp sibling + rename (a torn index must never be
  // trusted by the next loader).
  // Atomic publish through the canonical primitive (X-EN-04-F15): the
  // staged path is unique per save (no fixed-.tmp collision between
  // concurrent savers) and the commit rename REPLACES atomically on both
  // platforms — no window where the target is absent or half-written.
  const std::string text = Json::writeString( Json::StreamWriterBuilder(), root );
  // writeFileAtomic contract: throwing inside the writer discards the
  // staging and skips publication; returning normally publishes.
  try
  {
    sicnu::geo::atomic_fs::writeFileAtomic( path, [&text]( const std::string &staged ) {
      std::ofstream out( staged, std::ios::binary | std::ios::trunc );
      if ( !out )
        throw std::runtime_error( "cannot open staged catalog index" );
      out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
      out.close();
      if ( !out )
        throw std::runtime_error( "short write to staged catalog index" );
    } );
  }
  catch ( const std::exception & )
  {
    return false;
  }
  return true;
}

bool OutputCatalog::loadIndex( const std::string &path )
{
  m_indexLoaded = true;
  m_indexValid = false;
  m_indexStaleRequested = true; // pessimistic: cleared on a trusted load

  // #2862: bounded read + bounded parse. The index loader's own contract is
  // "must answer stale, never throw" — parseBounded keeps jsoncpp's depth
  // exception in-band, and the read no longer buffers an unbounded file
  // whole. 16 MiB matches the batch-manifest read discipline.
  constexpr std::size_t kIndexMaxBytes = 16 * 1024 * 1024;
  std::string bytes;
  std::string readError;
  if ( !sicnu::jsonio::readFileBounded( path, bytes, &readError, kIndexMaxBytes ) )
    return false;
  Json::Value root;
  std::string errors;
  if ( !sicnu::jsonio::parseBounded( bytes, root, &errors, 128, kIndexMaxBytes ) || !root.isObject() )
    return false;
  // Untrusted file: typed getters only — jsoncpp's asString() THROWS on a
  // type mismatch, and an index loader must answer "stale", never throw.
  if ( !root["schema"].isString() || root["schema"].asString() != kIndexSchema )
    return false;
  if ( !root["entries"].isArray() )
    return false;

  // Validate the mapping against the LIVE snapshot: a persisted index that
  // no longer describes the records (commits/discards since) is stale, and
  // the linear fallback must serve until the same-frame rebuild.
  std::unordered_map<std::string, std::vector<std::string>> live;
  for ( const OutputRecord &record : m_records )
    live[record.executionId].push_back( record.assetId );
  std::unordered_map<std::string, std::vector<std::string>> stored;
  size_t storedAssets = 0;
  for ( const Json::Value &entry : root["entries"] )
  {
    if ( !entry.isObject() || !entry["executionId"].isString() || !entry["assetIds"].isArray() )
      return false;
    std::vector<std::string> ids;
    for ( const Json::Value &id : entry["assetIds"] )
    {
      if ( !id.isString() )
        return false;
      ids.push_back( id.asString() );
    }
    storedAssets += ids.size();
    stored[entry["executionId"].asString()] = std::move( ids );
  }
  m_indexAssetCount = storedAssets;

  // A catalog holding no record snapshot cannot cross-check the mapping:
  // the file's structure is all there is to verify. The mapping is adopted
  // as a DIRECTORY (execution → assetIds); queries answer empty with
  // indexStale=true until records are collected.
  if ( m_records.empty() )
  {
    m_indexStaleRequested = false;
    return true;
  }

  const auto normalized = []( std::unordered_map<std::string, std::vector<std::string>> map )
  {
    for ( auto &entry : map )
      std::sort( entry.second.begin(), entry.second.end() );
    return map;
  };
  if ( normalized( live ) != normalized( stored ) )
    return false; // stale: mapping disagrees with the snapshot

  // Trusted: adopt the mapping's validity over the live slots.
  rebuildIndex();
  m_indexStaleRequested = false;
  return true;
}

size_t OutputCatalog::indexRecordCount() const
{
  return m_indexAssetCount; // last build/load coverage (0 when never indexed)
}

} // namespace sicnu::outputs
