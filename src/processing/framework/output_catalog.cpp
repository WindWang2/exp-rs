#include "processing/framework/output_catalog.h"

#include <algorithm>
#include <cctype>

namespace sicnu::outputs
{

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
}

OutputPage OutputCatalog::query( const OutputQuery &query, int limit, int cursor ) const
{
  std::vector<const OutputRecord *> matched;
  for ( const OutputRecord &record : m_records )
    if ( matches( record, query ) )
      matched.push_back( &record );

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

std::optional<OutputRecord> OutputCatalog::find( const std::string &executionId, const std::string &assetId ) const
{
  for ( const OutputRecord &record : m_records )
    if ( record.executionId == executionId && record.assetId == assetId )
      return record;
  return std::nullopt;
}

} // namespace sicnu::outputs
