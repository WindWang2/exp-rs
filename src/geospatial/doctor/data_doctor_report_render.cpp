/***************************************************************************
  geospatial/doctor/data_doctor_report_render.cpp — see the header contract.
 ***************************************************************************/

#include "geospatial/doctor/data_doctor_report_render.h"

#include <chrono>

namespace sicnu::geo
{
namespace
{

std::int64_t nowEpochMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
           std::chrono::system_clock::now().time_since_epoch() )
    .count();
}

/// The one escape every dynamic string goes through: & first, then the angle
/// brackets and quotes, so the output is safe in element content and in
/// double-quoted attribute values alike.
std::string htmlEscape( const std::string &value )
{
  std::string out;
  out.reserve( value.size() );
  for ( const char c : value )
  {
    switch ( c )
    {
      case '&':
        out += "&amp;";
        break;
      case '<':
        out += "&lt;";
        break;
      case '>':
        out += "&gt;";
        break;
      case '"':
        out += "&quot;";
        break;
      case '\'':
        out += "&#39;";
        break;
      default:
        out += c;
    }
  }
  return out;
}

void appendSummaryCounters( Json::Value &summary, const std::vector<DoctorBatchItem> &items )
{
  int completed = 0;
  int cancelled = 0;
  int timedOut = 0;
  int errors = 0;
  int warnings = 0;
  for ( const DoctorBatchItem &item : items )
  {
    if ( item.state == "completed" )
      ++completed;
    else if ( item.state == "cancelled" )
      ++cancelled;
    else
      ++timedOut;
    errors += item.report.errorCount;
    warnings += item.report.warningCount;
  }
  summary["total"] = static_cast<Json::ArrayIndex>( items.size() );
  summary["completed"] = completed;
  summary["cancelled"] = cancelled;
  summary["timeout"] = timedOut;
  summary["errors"] = errors;
  summary["warnings"] = warnings;
}

} // namespace

Json::Value renderDoctorReportJson( const std::vector<DoctorBatchItem> &items )
{
  Json::Value doc;
  doc["kind"] = "sicnu.doctor-report";
  doc["schema"] = "sicnu.doctor-report/1";
  doc["generatedAt"] = static_cast<Json::Int64>( nowEpochMs() );

  Json::Value inputs( Json::arrayValue );
  Json::Value findings( Json::arrayValue );
  for ( const DoctorBatchItem &item : items )
  {
    Json::Value input;
    input["path"] = item.path;
    input["state"] = item.state;
    if ( !item.detail.empty() )
      input["detail"] = item.detail;
    input["dataset_kind"] = item.report.kind;
    input["driver"] = item.report.driver;
    input["readable"] = item.report.readable;
    input["error_count"] = item.report.errorCount;
    input["warning_count"] = item.report.warningCount;
    Json::Value remediation( Json::arrayValue );
    for ( const DoctorRemediation &advice : item.report.remediation )
      remediation.append( advice.toJson() );
    input["remediation"] = remediation;
    inputs.append( input );

    if ( item.state != "completed" && item.report.findings.empty() )
    {
      // Honest row for an item the kernel could not even start — the same
      // projection the findings table shows (state carries the severity
      // column, detail carries the message).
      Json::Value row;
      row["path"] = item.path;
      row["state"] = item.state;
      row["check"] = item.state;
      row["severity"] = item.state;
      row["message"] = item.detail;
      findings.append( row );
      continue;
    }

    for ( Json::ArrayIndex i = 0; i < item.report.findings.size(); ++i )
    {
      const Json::Value &finding = item.report.findings[i];
      Json::Value row;
      row["path"] = item.path;
      row["state"] = item.state;
      row["check"] = finding.get( "check", "" );
      row["severity"] = finding.get( "severity", "" );
      row["message"] = finding.get( "message", "" );
      if ( finding.isMember( "detail" ) )
        row["detail"] = finding["detail"];
      findings.append( row );
    }
  }
  doc["inputs"] = inputs;
  doc["findings"] = findings;

  Json::Value summary;
  appendSummaryCounters( summary, items );
  doc["summary"] = summary;
  return doc;
}

std::string renderDoctorReportHtml( const std::vector<DoctorBatchItem> &items )
{
  return renderDoctorReportHtmlFromDoc( renderDoctorReportJson( items ) );
}

std::string renderDoctorReportHtmlFromDoc( const Json::Value &doc )
{
  const Json::Value summary = doc.get( "summary", Json::Value( Json::objectValue ) );

  std::string html;
  html += "<!DOCTYPE html>\n";
  html += "<html lang=\"en\">\n";
  html += "<head><meta charset=\"utf-8\">\n";
  html += "<title>Data Doctor report</title>\n";
  html += "<style>body{font-family:sans-serif;margin:2em}table{border-collapse:collapse;width:100%}"
          "th,td{border:1px solid #999;padding:4px 8px;text-align:left}th{background:#eee}"
          ".severity-error{color:#a00}.severity-warning{color:#850}.severity-ok{color:#080}</style>\n";
  html += "</head>\n<body>\n";
  html += "<h1>Data Doctor report</h1>\n";
  html += "<p>" + htmlEscape( std::to_string( summary.get( "total", 0 ).asInt() ) ) +
          " input(s): " + htmlEscape( std::to_string( summary.get( "completed", 0 ).asInt() ) ) +
          " completed, " + htmlEscape( std::to_string( summary.get( "cancelled", 0 ).asInt() ) ) +
          " cancelled, " + htmlEscape( std::to_string( summary.get( "timeout", 0 ).asInt() ) ) +
          " timed out — " + htmlEscape( std::to_string( summary.get( "errors", 0 ).asInt() ) ) +
          " error(s), " + htmlEscape( std::to_string( summary.get( "warnings", 0 ).asInt() ) ) +
          " warning(s)</p>\n";
  html += "<table>\n<thead><tr><th>Dataset</th><th>State</th><th>Check</th><th>Severity</th>"
          "<th>Message</th></tr></thead>\n<tbody>\n";

  const Json::Value findings = doc.get( "findings", Json::Value( Json::arrayValue ) );
  for ( Json::ArrayIndex i = 0; i < findings.size(); ++i )
  {
    const Json::Value &finding = findings[i];
    const std::string severity = finding.get( "severity", "" ).asString();
    html += "<tr><td>" + htmlEscape( finding.get( "path", "" ).asString() ) + "</td><td>" +
            htmlEscape( finding.get( "state", "" ).asString() ) + "</td><td>" +
            htmlEscape( finding.get( "check", "" ).asString() ) + "</td><td class=\"severity-" +
            htmlEscape( severity ) + "\">" + htmlEscape( severity ) + "</td><td>" +
            htmlEscape( finding.get( "message", "" ).asString() ) + "</td></tr>\n";
  }

  html += "</tbody>\n</table>\n</body>\n</html>\n";
  return html;
}

} // namespace sicnu::geo
