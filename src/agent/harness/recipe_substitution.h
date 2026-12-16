#pragma once

#include <json/json.h>

#include <string>

namespace sicnu::agent::harness::recipesubst {

/// Replaces one recipe mini-language token. `$outputs` and slot tokens are
/// inherently path strings; `$params` tokens represent caller-supplied JSON
/// values and must preserve their JSON type for operator schema validation.
inline Json::Value substituteToken( const std::string &value, const Json::Value &slotPaths,
                                    const Json::Value &outputPaths, const Json::Value &paramBindings )
{
  if ( value.rfind( "$outputs.", 0 ) == 0 )
  {
    const std::string name = value.substr( 9 );
    return Json::Value( outputPaths.get( name, "" ).asString() );
  }
  if ( value.rfind( "$params.", 0 ) == 0 )
  {
    const std::string key = value.substr( 8 );
    if ( paramBindings.isMember( key ) )
      return paramBindings[key];
    return Json::Value( "" );
  }
  if ( value.rfind( "$", 0 ) == 0 )
  {
    std::string slot = value.substr( 1 );
    const size_t dot = slot.find( '.' );
    if ( dot != std::string::npos )
      slot = slot.substr( 0, dot );
    return Json::Value( slotPaths.get( slot, "" ).asString() );
  }
  return Json::Value( value );
}

inline Json::Value substituteParams( const Json::Value &params, const Json::Value &slotPaths,
                                     const Json::Value &outputPaths, const Json::Value &paramBindings )
{
  Json::Value out( Json::objectValue );
  for ( const std::string &key : params.getMemberNames() )
  {
    const Json::Value &value = params[key];
    if ( value.isString() )
      out[key] = substituteToken( value.asString(), slotPaths, outputPaths, paramBindings );
    else
      out[key] = value;
  }
  return out;
}

} // namespace sicnu::agent::harness::recipesubst
