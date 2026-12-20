// src/processing/framework/run_record.cpp — see run_record.h. Qt-free
// sicnu.run-record/1 model: surface vocabulary, sanitization, epoch-ms JSON
// round trip and the record schema codec.
#include "processing/framework/run_record.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>

namespace sicnu::run_history
{
namespace
{

std::string toLowerAscii( std::string text )
{
  std::transform( text.begin(), text.end(), text.begin(),
                  []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  return text;
}

/// Bounds @p text to kMaxParamTextLength characters (… suffix marks cut text).
std::string boundText( const std::string &text )
{
  if ( text.size() <= kMaxParamTextLength )
    return text;
  return text.substr( 0, kMaxParamTextLength - 3 ) + "...";
}

std::string jsonTypeName( const Json::Value &value )
{
  if ( value.isNull() )
    return "null";
  if ( value.isBool() )
    return "boolean";
  if ( value.isNumeric() )
    return "number";
  if ( value.isString() )
    return "string";
  if ( value.isArray() )
    return "array";
  if ( value.isObject() )
    return "object";
  return "unknown";
}

/// Compact numeric summary text: exact integers, shortest round-trip
/// doubles (jsoncpp's asString() expands to full 17-digit precision).
std::string numericText( const Json::Value &value )
{
  if ( value.isInt64() && !value.isDouble() )
    return std::to_string( value.asInt64() );
  if ( value.isUInt64() && !value.isDouble() )
    return std::to_string( value.asUInt64() );
  char buffer[64];
  const auto result = std::to_chars( buffer, buffer + sizeof( buffer ),
                                     value.asDouble() );
  if ( result.ec != std::errc() )
    return value.asString();
  return std::string( buffer, static_cast<size_t>( result.ptr - buffer ) );
}

} // namespace

std::string runSurfaceName( RunSurface surface )
{
  switch ( surface )
  {
    case RunSurface::Gui:
      return "gui";
    case RunSurface::Cli:
      return "cli";
    case RunSurface::Mcp:
      return "mcp";
    case RunSurface::Pi:
      return "pi";
  }
  return "gui";
}

std::optional<RunSurface> runSurfaceFromName( const std::string &name )
{
  if ( name == "gui" )
    return RunSurface::Gui;
  if ( name == "cli" )
    return RunSurface::Cli;
  if ( name == "mcp" )
    return RunSurface::Mcp;
  if ( name == "pi" )
    return RunSurface::Pi;
  return std::nullopt;
}

RunSurface runSurfaceFromSourceTag( const std::string &sourceTag )
{
  const std::string tag = toLowerAscii( sourceTag );
  if ( tag == "cli" )
    return RunSurface::Cli;
  if ( tag == "mcp" )
    return RunSurface::Mcp;
  // Copilot-mediated flows (embedded Pi runtime and the native copilot host
  // share the AgentToolHost dispatcher whose source tag is "agent").
  if ( tag == "agent" || tag == "pi" )
    return RunSurface::Pi;
  // gui/ui/dialog/toolbox/task_panel/module/guided_lab/app plus the
  // machinery/unknown tags (workflow/plane/dispatcher/empty) — DECISIONS D-08.
  return RunSurface::Gui;
}

bool isCredentialLikeKey( const std::string &key )
{
  static const char *kStems[] = {
    "password", "passwd", "pwd", "token", "secret", "api_key", "apikey",
    "credential", "authorization", "private_key", "access_key",
  };
  const std::string lower = toLowerAscii( key );
  for ( const char *stem : kStems )
    if ( lower.find( stem ) != std::string::npos )
      return true;
  return false;
}

std::string sanitizeParamText( const std::string &rawValue )
{
  const size_t slash = rawValue.find_last_of( "/\\" );
  if ( slash != std::string::npos )
  {
    const std::string basename = rawValue.substr( slash + 1 );
    // "…/" keeps its basename only when one exists; a bare trailing
    // separator has no filename to keep, so the raw text is bounded instead.
    if ( !basename.empty() )
      return boundText( basename );
  }
  return boundText( rawValue );
}

std::vector<RunParamValue> sanitizeParamSummary( const Json::Value &params )
{
  std::vector<RunParamValue> summary;
  if ( !params.isObject() )
    return summary;
  summary.reserve( params.size() );
  for ( const std::string &key : params.getMemberNames() )
  {
    const Json::Value &value = params[key];
    RunParamValue entry;
    entry.name = boundText( key );
    entry.type = jsonTypeName( value );
    if ( isCredentialLikeKey( key ) )
    {
      entry.value = "[redacted]";
    }
    else if ( value.isArray() )
    {
      entry.value = "[array:" + std::to_string( value.size() ) + "]";
    }
    else if ( value.isObject() )
    {
      entry.value = "[object]";
    }
    else if ( value.isNull() )
    {
      entry.value = "(null)";
    }
    else if ( value.isNumeric() )
    {
      entry.value = numericText( value );
    }
    else
    {
      entry.value = sanitizeParamText( value.asString() );
    }
    summary.push_back( std::move( entry ) );
  }
  return summary;
}

std::string joinLogTail( const std::vector<std::string> &lines, size_t maxLines )
{
  if ( maxLines == 0 || lines.size() <= maxLines )
  {
    std::string joined;
    for ( size_t i = 0; i < lines.size(); ++i )
    {
      if ( i )
        joined += '\n';
      joined += lines[i];
    }
    return joined;
  }
  const size_t first = lines.size() - maxLines;
  std::string joined;
  for ( size_t i = first; i < lines.size(); ++i )
  {
    if ( i > first )
      joined += '\n';
    joined += lines[i];
  }
  return joined;
}

long long countCommittedOutputs( const Json::Value &resultPayload )
{
  if ( !resultPayload.isObject() )
    return 0;
  // Committed single asset (OutputCommitter publishes "assetId").
  if ( resultPayload.isMember( "assetId" ) && resultPayload["assetId"].isString()
       && !resultPayload["assetId"].asString().empty() )
    return 1;
  const Json::Value &output = resultPayload["output"];
  if ( output.isArray() )
    return static_cast<long long>( output.size() );
  if ( output.isObject() )
  {
    // {"assetIds": [...]} or one member per asset — count the ids when the
    // committed form carries them, otherwise the members themselves.
    if ( output.isMember( "assetIds" ) && output["assetIds"].isArray() )
      return static_cast<long long>( output["assetIds"].size() );
    return static_cast<long long>( output.size() );
  }
  return 0;
}

const std::string &RunRecord::schemaName()
{
  static const std::string kSchema{ "sicnu.run-record/1" };
  return kSchema;
}

Json::Value epochMsToJson( long long ms )
{
  // double write (#51): JSON consumers and the sqlite REAL column both keep
  // epoch-ms exact up to 2^53; toInt()/Int64-in-JSON paths are what zeroed
  // timestamps in the governance precedent.
  return Json::Value( static_cast<double>( ms ) );
}

long long jsonToEpochMs( const Json::Value &value )
{
  if ( value.isNull() || !value.isNumeric() )
    return 0;
  const double ms = value.asDouble();
  return static_cast<long long>( std::llround( ms ) );
}

Json::Value RunRecord::toJson() const
{
  Json::Value json( Json::objectValue );
  json["schema"] = schemaName();
  json["executionId"] = executionId;
  json["algorithmId"] = algorithmId;
  Json::Value params( Json::arrayValue );
  for ( const RunParamValue &entry : paramSummary )
  {
    Json::Value item( Json::objectValue );
    item["name"] = entry.name;
    item["type"] = entry.type;
    item["value"] = entry.value;
    params.append( item );
  }
  json["paramSummary"] = params;
  json["status"] = status;
  json["startedAtMs"] = epochMsToJson( startedAtMs );
  json["finishedAtMs"] = epochMsToJson( finishedAtMs );
  json["outputCount"] = static_cast<Json::Int64>( outputCount );
  Json::Value parents( Json::arrayValue );
  for ( const std::string &parent : parentExecutionIds )
    parents.append( parent );
  json["parentExecutionIds"] = parents;
  json["surface"] = runSurfaceName( surface );
  json["pinnedAtMs"] = epochMsToJson( pinnedAtMs );
  // Additive /1 fields (ADR 0213).
  json["logTail"] = logTail;
  json["metrics"] = metrics;
  return json;
}

std::optional<RunRecord> RunRecord::fromJson( const Json::Value &json )
{
  if ( !json.isObject() )
    return std::nullopt;
  const Json::Value &executionId = json["executionId"];
  const Json::Value &algorithmId = json["algorithmId"];
  const Json::Value &status = json["status"];
  if ( !executionId.isString() || executionId.asString().empty() )
    return std::nullopt;
  if ( !algorithmId.isString() || algorithmId.asString().empty() )
    return std::nullopt;
  if ( !status.isString() || status.asString().empty() )
    return std::nullopt;
  const std::optional<RunSurface> surface =
      json.isMember( "surface" ) && json["surface"].isString()
          ? runSurfaceFromName( json["surface"].asString() )
          : RunSurface::Gui;
  if ( !surface )
    return std::nullopt;

  RunRecord record;
  record.executionId = executionId.asString();
  record.algorithmId = algorithmId.asString();
  record.status = status.asString();
  record.startedAtMs = json.isMember( "startedAtMs" ) ? jsonToEpochMs( json["startedAtMs"] ) : 0;
  record.finishedAtMs = json.isMember( "finishedAtMs" ) ? jsonToEpochMs( json["finishedAtMs"] ) : 0;
  record.outputCount = json.isMember( "outputCount" ) && json["outputCount"].isNumeric()
                           ? static_cast<long long>( json["outputCount"].asInt64() )
                           : 0;
  record.pinnedAtMs = json.isMember( "pinnedAtMs" ) ? jsonToEpochMs( json["pinnedAtMs"] ) : 0;
  record.surface = *surface;
  if ( json.isMember( "paramSummary" ) && json["paramSummary"].isArray() )
  {
    for ( const Json::Value &item : json["paramSummary"] )
    {
      if ( !item.isObject() || !item["name"].isString() || !item["type"].isString()
           || !item["value"].isString() )
        return std::nullopt;
      RunParamValue entry;
      entry.name = item["name"].asString();
      entry.type = item["type"].asString();
      entry.value = item["value"].asString();
      record.paramSummary.push_back( std::move( entry ) );
    }
  }
  if ( json.isMember( "parentExecutionIds" ) && json["parentExecutionIds"].isArray() )
  {
    for ( const Json::Value &parent : json["parentExecutionIds"] )
    {
      if ( !parent.isString() )
        return std::nullopt;
      record.parentExecutionIds.push_back( parent.asString() );
    }
  }
  if ( json.isMember( "logTail" ) && json["logTail"].isString() )
    record.logTail = json["logTail"].asString();
  if ( json.isMember( "metrics" ) && json["metrics"].isObject() )
    record.metrics = json["metrics"];
  return record;
}

} // namespace sicnu::run_history
