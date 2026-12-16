#pragma once

#include <json/json.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string>
#include <system_error>

namespace sicnu::test::evalcorpus
{

inline Json::Value resolveDottedPath( const Json::Value &doc, const std::string &dotted )
{
  Json::Value cursor = doc;
  size_t start = 0;
  while ( start <= dotted.size() )
  {
    const size_t dot = dotted.find( '.', start );
    std::string segment = dotted.substr( start, dot == std::string::npos
                                                  ? std::string::npos
                                                  : dot - start );
    if ( segment.empty() )
      return Json::Value();
    // Optional trailing [N] index — parsed strictly so a malformed index
    // resolves to nothing instead of silently passing on element 0 (P3).
    size_t index = std::string::npos;
    const size_t open = segment.find( '[' );
    if ( open != std::string::npos && segment.back() == ']' )
    {
      const std::string digits = segment.substr( open + 1, segment.size() - open - 2 );
      if ( digits.empty() ||
           !std::all_of( digits.begin(), digits.end(),
                         []( unsigned char ch ) { return std::isdigit( ch ); } ) )
        return Json::Value();
      size_t parsed = 0;
      const auto conversion = std::from_chars( digits.data(), digits.data() + digits.size(), parsed );
      if ( conversion.ec != std::errc() || conversion.ptr != digits.data() + digits.size() )
        return Json::Value();
      index = parsed;
      segment = segment.substr( 0, open );
    }
    if ( !cursor.isObject() || !cursor.isMember( segment ) )
      return Json::Value();
    cursor = cursor[ segment ];
    if ( index != std::string::npos )
    {
      if ( !cursor.isArray() || index >= static_cast<size_t>( cursor.size() ) )
        return Json::Value();
      cursor = cursor[ static_cast<Json::ArrayIndex>( index ) ];
    }
    if ( dot == std::string::npos )
      break;
    start = dot + 1;
  }
  return cursor;
}

/// Substitutes $fixture / $tmp / $previous[.path] string leaves in place.
inline void substituteReferences( Json::Value &node, const std::string &fixturePath,
                                  const std::string &tmpPath, const Json::Value &previousOutput )
{
  if ( node.isString() )
  {
    const std::string text = node.asString();
    const std::string prefix = "$previous";
    if ( text == "$fixture" )
    {
      node = Json::Value( fixturePath );
      return;
    }
    if ( text == "$tmp" )
    {
      node = Json::Value( tmpPath );
      return;
    }
    const auto replacePathPrefix = [ &node, &text ]( const std::string &token,
                                                      const std::string &base ) {
      const std::string tokenWithSlash = token + "/";
      if ( text.rfind( tokenWithSlash, 0 ) != 0 )
        return false;
      node = Json::Value( base + "/" + text.substr( tokenWithSlash.size() ) );
      return true;
    };
    if ( replacePathPrefix( "$fixture", fixturePath ) ||
         replacePathPrefix( "$tmp", tmpPath ) )
      return;
    if ( text.rfind( prefix, 0 ) == 0 &&
         ( text.size() == prefix.size() || text[ prefix.size() ] == '.' ) )
    {
      if ( text.size() == prefix.size() )
        node = previousOutput;
      else
        node = resolveDottedPath( previousOutput, text.substr( prefix.size() + 1 ) );
      return;
    }
    return;
  }
  if ( node.isObject() )
  {
    for ( const std::string &key : node.getMemberNames() )
      substituteReferences( node[ key ], fixturePath, tmpPath, previousOutput );
    return;
  }
  if ( node.isArray() )
    for ( Json::ArrayIndex i = 0; i < node.size(); ++i )
      substituteReferences( node[ i ], fixturePath, tmpPath, previousOutput );
}

} // namespace sicnu::test::evalcorpus
