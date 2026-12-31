/***************************************************************************
  runtime/observability/observability_export.cpp — see the header contract.
 ***************************************************************************/

#include "runtime/observability/observability_export.h"

#include <algorithm>
#include <cstring>

namespace sicnu::runtime::observability
{
namespace
{

/// RFC 4180 field: quote only when needed, double the embedded quotes.
/// EN-21-F24: spreadsheet formula injection — a field whose first character
/// is one of = + - @ \t \r would be evaluated as a formula when the CSV is
/// opened in a spreadsheet. Those cells are quoted AND prefixed with a
/// literal-quote guard so consumers cannot execute operator ids or metric
/// names that happen to start with a dangerous character.
std::string csvField( const std::string &value )
{
  static constexpr const char *const kFormulaStarts = "=+-@\t\r";
  const bool dangerousPrefix =
    !value.empty() && std::strchr( kFormulaStarts, value.front() ) != nullptr;
  const bool needsQuoting =
    dangerousPrefix || value.find_first_of( ",\"\r\n" ) != std::string::npos;
  if ( !needsQuoting )
    return value;
  std::string quoted;
  quoted += '"';
  if ( dangerousPrefix )
    quoted += '\'';
  for ( const char c : value )
  {
    if ( c == '"' )
      quoted += "\"\"";
    else
      quoted += c;
  }
  quoted += '"';
  return quoted;
}

} // namespace

std::vector<ObservabilityExportRecord> recentExportRecords(
    const std::vector<ObservabilityExportRecord> &records, int limit )
{
  std::size_t keep = records.size();
  if ( keep > static_cast<std::size_t>( kMaxExportRecords ) )
    keep = static_cast<std::size_t>( kMaxExportRecords );
  if ( limit > 0 && static_cast<std::size_t>( limit ) < keep )
    keep = static_cast<std::size_t>( limit );
  // The MOST RECENT keep records, input order preserved.
  return std::vector<ObservabilityExportRecord>( records.end() - static_cast<std::ptrdiff_t>( keep ),
                                                 records.end() );
}

std::string exportMetricsCsv( const std::vector<ObservabilityExportRecord> &records )
{
  std::string csv;
  csv += "run,status,duration_ms,ts_ms,detail\r\n";
  for ( const ObservabilityExportRecord &record : records )
  {
    csv += csvField( record.run ) + "," + csvField( record.status ) + "," +
           std::to_string( record.durationMs ) + "," + std::to_string( record.tsMs ) + "," +
           csvField( record.detail ) + "\r\n";
  }
  return csv;
}

Json::Value exportMetricsJson( const std::vector<ObservabilityExportRecord> &records )
{
  Json::Value doc;
  doc["kind"] = "observability-metrics/1";
  Json::Value array( Json::arrayValue );
  for ( const ObservabilityExportRecord &record : records )
  {
    Json::Value entry;
    entry["run"] = record.run;
    entry["status"] = record.status;
    entry["duration_ms"] = static_cast<Json::Int64>( record.durationMs );
    entry["ts_ms"] = static_cast<Json::Int64>( record.tsMs );
    if ( !record.detail.empty() )
      entry["detail"] = record.detail;
    array.append( entry );
  }
  doc["count"] = static_cast<Json::ArrayIndex>( array.size() );
  doc["records"] = array;
  return doc;
}

std::vector<ObservabilityAlert> evaluateObservabilityThresholds(
    int cachedSessions, int maxSessions, int newFaultsInWindow,
    const ObservabilityThresholds &thresholds )
{
  std::vector<ObservabilityAlert> alerts;

  const bool poolCheckEnabled =
    thresholds.poolUsagePercent > 0 && thresholds.poolUsagePercent <= 100;
  if ( poolCheckEnabled && maxSessions > 0 )
  {
    const int usagePercent = static_cast<int>(
      ( static_cast<std::int64_t>( cachedSessions ) * 100 ) / maxSessions );
    if ( usagePercent >= thresholds.poolUsagePercent )
    {
      ObservabilityAlert alert;
      alert.code = "pool_usage";
      alert.message = "GPU session pool at " + std::to_string( usagePercent ) + "% (" +
                      std::to_string( cachedSessions ) + "/" + std::to_string( maxSessions ) +
                      "), configured threshold " + std::to_string( thresholds.poolUsagePercent ) + "%";
      alerts.push_back( std::move( alert ) );
    }
  }

  const bool faultCheckEnabled =
    thresholds.faultWindowSeconds > 0 && thresholds.faultMinNewCount > 0;
  if ( faultCheckEnabled && newFaultsInWindow >= thresholds.faultMinNewCount )
  {
    ObservabilityAlert alert;
    alert.code = "fault_rate";
    alert.message = "fault registry gained " + std::to_string( newFaultsInWindow ) +
                    " probe(s) within " + std::to_string( thresholds.faultWindowSeconds ) +
                    " s, configured threshold " + std::to_string( thresholds.faultMinNewCount );
    alerts.push_back( std::move( alert ) );
  }

  return alerts;
}

} // namespace sicnu::runtime::observability
