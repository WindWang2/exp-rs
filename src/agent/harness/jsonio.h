#pragma once

// Header-only bounded JSON reader (#2315). Untrusted documents must not go
// through the legacy Json::Reader or an unpinned CharReaderBuilder: jsoncpp
// recurses on nesting and throws Json::Exception past stackLimit, which
// becomes std::terminate on a GUI slot or a startup constructor.
//
// No Qt and no extra link edge, so processing, the app, and the harness can
// share it.

#include <json/json.h>

#include <cstddef>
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
                          int stackLimit = 128, std::size_t maxBytes = 256 * 1024 )
{
  if ( bytes.size() > maxBytes )
  {
    if ( error )
      *error = "JSON exceeds the " + std::to_string( maxBytes ) + "-byte bound";
    return false;
  }
  Json::CharReaderBuilder builder;
  builder["collectComments"] = false;
  builder["stackLimit"] = stackLimit;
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

} // namespace sicnu::jsonio
