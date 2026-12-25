#pragma once

// Header-only bounded JSON reader (#2315). Untrusted documents must not go
// through the legacy jsoncpp reader API or an unpinned CharReaderBuilder: jsoncpp
// recurses on nesting and throws Json::Exception past stackLimit, which
// becomes std::terminate on a GUI slot or a startup constructor.
//
// No Qt and no extra link edge, so processing, the app, and the harness can
// share it.

#include "platform/portable.h"
#include <json/json.h>

#include <cstddef>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace sicnu::jsonio {

inline std::string_view bytesOf( const char *data, long long size )
{
  if ( !data || size <= 0 )
    return {};
  return std::string_view( data, static_cast<std::size_t>( size ) );
}

inline bool parseBounded( std::string_view bytes, Json::Value &out, std::string *error,
                          int stackLimit = 128, std::size_t maxBytes = 256 * 1024,
                          bool rejectDupKeys = false, bool failIfExtra = false,
                          bool allowComments = true )
{
  if ( bytes.size() > maxBytes )
  {
    if ( error )
      *error = "JSON exceeds the " + std::to_string( maxBytes ) + "-byte bound";
    return false;
  }
  Json::CharReaderBuilder builder;
  builder["collectComments"] = false;
  if ( !allowComments )
    builder["allowComments"] = false;
  builder["stackLimit"] = stackLimit;
  if ( rejectDupKeys )
    builder["rejectDupKeys"] = true;
  if ( failIfExtra )
    builder["failIfExtra"] = true;
  const std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
  const char *begin = bytes.data();
  // string_view::data() may be nullptr when empty. jsoncpp wants a range.
  const char empty = '\0';
  if ( !begin )
    begin = &empty;
  std::string parseError;
  try
  {
    if ( !reader->parse( begin, begin + bytes.size(), &out, &parseError ) )
    {
      if ( error )
        *error = parseError.empty() ? "malformed JSON" : parseError;
      return false;
    }
  }
  catch ( const std::exception &exception )
  {
    if ( error )
      *error = exception.what();
    return false;
  }
  return true;
}

// Reads at most maxBytes of a file into out. A missing or unreadable file
// and an oversized file are both typed failures, never exceptions. The cap
// is what makes parseBounded's byte bound meaningful for on-disk input:
// without it a multi-gigabyte file is slurped into memory before the parse
// cap can refuse it.
inline bool readFileBounded( const std::string &path, std::string &out, std::string *error,
                             std::size_t maxBytes = 256 * 1024 )
{
  // UTF-8 path bytes — narrow ifstream construction would decode them
  // through the ANSI code page on Windows (X-EN-04-F07).
  std::ifstream input( sicnu::portable::pathFromUtf8( path ), std::ios::binary );
  if ( !input )
  {
    if ( error )
      *error = "cannot open " + path;
    return false;
  }
  input.seekg( 0, std::ios::end );
  const std::streamoff size = input.tellg();
  if ( size < 0 )
  {
    if ( error )
      *error = "cannot stat " + path;
    return false;
  }
  if ( static_cast<std::size_t>( size ) > maxBytes )
  {
    if ( error )
      *error = path + " exceeds the " + std::to_string( maxBytes ) + "-byte bound";
    return false;
  }
  input.seekg( 0, std::ios::beg );
  std::ostringstream buffer;
  buffer << input.rdbuf();
  if ( !input.good() && !input.eof() )
  {
    if ( error )
      *error = "cannot read " + path;
    return false;
  }
  out = buffer.str();
  return true;
}

inline bool copyString( const Json::Value &value, std::string &out )
{
  if ( !value.isString() )
    return false;
  out = value.asString();
  return true;
}

// True only when the value is an integer that fits in int. jsoncpp asInt()
// throws LogicError for a uint above INT_MAX and for non-integral types.
inline bool copyInt( const Json::Value &value, int &out )
{
  if ( !value.isInt() )
    return false;
  out = value.asInt();
  return true;
}

inline bool copyBool( const Json::Value &value, bool &out )
{
  if ( !value.isBool() )
    return false;
  out = value.asBool();
  return true;
}

inline bool copyDouble( const Json::Value &value, double &out )
{
  if ( !value.isNumeric() )
    return false;
  out = value.asDouble();
  return true;
}

// Member-level fallback getters: a missing key AND a wrong-typed key both
// yield the fallback, so `object.get(k, d).asXxx()` — which only covers the
// missing case and throws on a wrong type — never needs to be written.
inline std::string stringOr( const Json::Value &object, const char *key, std::string fallback = {} )
{
  if ( !object.isObject() || !object.isMember( key ) )
    return fallback;
  const Json::Value &member = object[key];
  return member.isString() ? member.asString() : fallback;
}

inline int intOr( const Json::Value &object, const char *key, int fallback = 0 )
{
  if ( !object.isObject() || !object.isMember( key ) )
    return fallback;
  int out = 0;
  return copyInt( object[key], out ) ? out : fallback;
}

inline bool boolOr( const Json::Value &object, const char *key, bool fallback = false )
{
  if ( !object.isObject() || !object.isMember( key ) )
    return fallback;
  bool out = false;
  return copyBool( object[key], out ) ? out : fallback;
}

inline double doubleOr( const Json::Value &object, const char *key, double fallback = 0.0 )
{
  if ( !object.isObject() || !object.isMember( key ) )
    return fallback;
  double out = 0.0;
  return copyDouble( object[key], out ) ? out : fallback;
}

} // namespace sicnu::jsonio
