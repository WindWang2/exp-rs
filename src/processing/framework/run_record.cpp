// src/processing/framework/run_record.cpp — see run_record.h. Qt-free
// sicnu.run-record/1 model: surface vocabulary, sanitization, epoch-ms JSON
// round trip and the record schema codec.
#include "processing/framework/run_record.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <regex>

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

/// Compact numeric summary text: exact integers — an integer-backed jsoncpp
/// value (directly constructed or parsed from an integral token this jsoncpp
/// kept exact) prints from its 64-bit integer, NEVER through double: the old
/// asDouble()-first path silently rounded >2^53 parameters (9007199254740993
/// printed as 9007199254740992, flipping a history re-run's parameters).
/// Values jsoncpp stored as doubles take the shortest round-trip path
/// (asString() expands to 17-digit precision); the 2^53 integral gate stays
/// for that path because beyond it the double no longer distinguishes
/// consecutive integers. isInt64()/isUInt64() on double-backed values are
/// only true when the double is EXACTLY representable, so the early-outs
/// never print a value the caller did not have.
std::string numericText( const Json::Value &value )
{
  if ( value.isInt64() )
    return std::to_string( value.asInt64() );
  if ( value.isUInt64() )
    return std::to_string( value.asUInt64() );
  const double d = value.asDouble();
  if ( std::isfinite( d ) && d == std::floor( d )
       && std::fabs( d ) <= 9007199254740992.0 )
    return std::to_string( static_cast<long long>( d ) );
  char buffer[64];
  const auto result = std::to_chars( buffer, buffer + sizeof( buffer ), d );
  if ( result.ec != std::errc() )
    return value.asString();
  return std::string( buffer, static_cast<size_t>( result.ptr - buffer ) );
}

/// True for absolute-looking paths: leading '/' or '\', or a Windows
/// drive prefix ("X:\", "X:/"). Relative paths, expressions and dates are
/// NOT path-like — basename-reducing them destroyed their content.
bool looksLikeAbsolutePath( const std::string &text )
{
  if ( text.empty() )
    return false;
  if ( text[0] == '/' || text[0] == '\\' )
    return true;
  return text.size() >= 3 && std::isalpha( static_cast<unsigned char>( text[0] ) )
         && text[1] == ':' && ( text[2] == '\\' || text[2] == '/' );
}

/// Shared text reduction behind sanitizeParamText/sanitizeParamSummary:
/// secret-scrub, then basename-reduce only absolute paths. Sets
/// @p pathReduced (when non-null) exactly when a basename was taken.
std::string reduceParamText( const std::string &rawValue, bool *pathReduced )
{
  const std::string scrubbed = scrubSecretText( rawValue );
  if ( pathReduced )
    *pathReduced = false;
  if ( looksLikeAbsolutePath( scrubbed ) )
  {
    const size_t slash = scrubbed.find_last_of( "/\\" );
    if ( slash != std::string::npos && slash + 1 < scrubbed.size() )
    {
      if ( pathReduced )
        *pathReduced = true;
      return scrubbed.substr( slash + 1 );
    }
  }
  return scrubbed;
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
    "password", "passwd", "pwd", "token", "secret", "apikey",
    "credential", "authorization", "privatekey", "accesskey",
  };
  // Normalize away separators and case so camelCase and kebab-case keys
  // ("privateKey", "API-KEY") hit the same stems as their snake_case forms.
  std::string normalized;
  normalized.reserve( key.size() );
  for ( char c : key )
  {
    if ( c == '-' || c == '_' )
      continue;
    normalized += static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
  }
  for ( const char *stem : kStems )
    if ( normalized.find( stem ) != std::string::npos )
      return true;
  return false;
}

std::string scrubSecretText( const std::string &text )
{
  // Key/value assignments inside URIs, connection strings and log lines;
  // the stem must be directly followed by the separator so ordinary words
  // ("tokenize=") are untouched.
  // The terminal hook runs on worker threads that can outlive main(); a
  // function-local static is destroyed at exit while such a thread is still
  // scrubbing, so the patterns are deliberately leaked to outlive them.
  static const std::regex &kAssignment = *new std::regex(
      "(password|passwd|pwd|token|secret|api[_-]?key|authorization)"
      "[ \\t]*[:=][ \\t]*[^\\s,&\"']+",
      std::regex::icase );
  // URI user info: scheme://user:secret@host — keep scheme and user.
  static const std::regex &kUserInfo = *new std::regex( "(:\\/\\/[^/\\s:@]+:)[^/\\s@]+@" );
  std::string scrubbed = std::regex_replace( text, kAssignment, "$1=[redacted]" );
  scrubbed = std::regex_replace( scrubbed, kUserInfo, "$1[redacted]@" );
  return scrubbed;
}

void redactCredentialKeys( Json::Value &value )
{
  if ( value.isArray() )
  {
    for ( Json::ArrayIndex i = 0; i < value.size(); ++i )
      redactCredentialKeys( value[i] );
  }
  else if ( value.isObject() )
  {
    for ( const std::string &key : value.getMemberNames() )
    {
      if ( isCredentialLikeKey( key ) )
        value[key] = "[redacted]";
      else
        redactCredentialKeys( value[key] );
    }
  }
}

std::string sanitizeParamText( const std::string &rawValue )
{
  return boundText( reduceParamText( rawValue, nullptr ) );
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
      entry.value = boundText( reduceParamText( value.asString(), &entry.pathReduced ) );
    }
    summary.push_back( std::move( entry ) );
  }
  return summary;
}

std::string joinLogTail( const std::vector<std::string> &lines, size_t maxLines )
{
  // maxLines == 0 keeps everything; each kept line is secret-scrubbed and
  // bounded so an unbounded log buffer cannot blow the record size.
  const size_t first =
      ( maxLines == 0 || lines.size() <= maxLines ) ? 0 : lines.size() - maxLines;
  std::string joined;
  for ( size_t i = first; i < lines.size(); ++i )
  {
    if ( !joined.empty() )
      joined += '\n';
    // Bound BEFORE scrubbing so a multi-gigabyte log line cannot make the
    // regex engine the terminal hook's dominant cost.
    std::string line = lines[i];
    if ( line.size() > kMaxLogLineLength )
        line = line.substr( 0, kMaxLogLineLength - 3 ) + "...";
    line = scrubSecretText( line );
    if ( line.size() > kMaxLogLineLength )
        line = line.substr( 0, kMaxLogLineLength - 3 ) + "...";
    joined += line;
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
    if ( entry.pathReduced )
      item["pathReduced"] = true;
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
      entry.pathReduced = item.isMember( "pathReduced" ) && item["pathReduced"].asBool();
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
