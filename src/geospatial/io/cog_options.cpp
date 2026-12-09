/***************************************************************************
  geospatial/io/cog_options.cpp
  Geospatial I/O, COG & Interchange 11.0 — explicit COG production options
  on top of the preset authority.
 ***************************************************************************/

#include "geospatial/io/cog_options.h"

#include <algorithm>
#include <cctype>
#include <exception>

namespace sicnu::geo::io
{

namespace
{

bool isPowerOfTwo( int value )
{
  return value > 0 && ( value & ( value - 1 ) ) == 0;
}

/// GDAL creation-option keys are case-insensitive; the plan's replace/has
/// checks must match the same spelling the driver accepts, or a lowercase
/// EXTRA silently appends a second key and never overrides the preset.
std::string upperAscii( std::string text )
{
  for ( char &c : text )
    c = static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) );
  return text;
}

/// Replaces "KEY=VALUE" for an existing KEY (case-insensitively) in place;
/// appends when absent. The COG driver's first-match lookup makes in-place
/// replacement the ONLY override semantics that work.
void replaceOrAppend( std::vector<std::string> &options, const std::string &key,
                      const std::string &value, std::vector<std::string> *replacedKeys = nullptr )
{
  const std::string canonicalKey = upperAscii( key );
  const std::string needle = canonicalKey + "=";
  for ( std::string &option : options )
  {
    if ( upperAscii( option ).rfind( needle, 0 ) == 0 )
    {
      option = canonicalKey + "=" + value;
      if ( replacedKeys )
        replacedKeys->push_back( key );
      return;
    }
  }
  options.push_back( canonicalKey + "=" + value );
}

bool hasKey( const std::vector<std::string> &options, const std::string &key )
{
  const std::string needle = upperAscii( key ) + "=";
  for ( const std::string &option : options )
  {
    if ( upperAscii( option ).rfind( needle, 0 ) == 0 )
      return true;
  }
  return false;
}

std::string optionValue( const std::vector<std::string> &options, const std::string &key )
{
  const std::string needle = upperAscii( key ) + "=";
  for ( const std::string &option : options )
  {
    const std::string upper = upperAscii( option );
    if ( upper.rfind( needle, 0 ) == 0 )
      return option.substr( key.size() + 1 );
  }
  return {};
}

bool parseStrictInt( const std::string &text, int &value )
{
  if ( text.empty() )
    return false;
  std::size_t consumed = 0;
  try
  {
    const int parsed = std::stoi( text, &consumed );
    if ( consumed != text.size() )
      return false;
    value = parsed;
    return true;
  }
  catch ( const std::exception & )
  {
    return false;
  }
}

Json::Value optionEntry( const std::string &key, const std::string &value, const char *source,
                         const char *reason )
{
  Json::Value entry;
  entry["key"] = key;
  entry["value"] = value;
  entry["source"] = source;
  entry["reason"] = reason;
  return entry;
}

void upsertOptionEntry( Json::Value &optionsArray, const Json::Value &entry )
{
  const std::string key = upperAscii( entry["key"].asString() );
  for ( Json::ArrayIndex i = 0; i < optionsArray.size(); ++i )
  {
    if ( upperAscii( optionsArray[i]["key"].asString() ) == key )
    {
      optionsArray[i] = entry;
      return;
    }
  }
  optionsArray.append( entry );
}

} // namespace

Json::Value CogProductionPlan::toJson() const
{
  Json::Value json;
  Json::Value optionsArray( Json::arrayValue );
  for ( const std::string &option : creationOptions )
    optionsArray.append( option );
  json["creation_options"] = optionsArray;
  Json::Value warningsArray( Json::arrayValue );
  for ( const std::string &warning : warnings )
    warningsArray.append( warning );
  json["warnings"] = warningsArray;
  json["explanation"] = explanation;
  return json;
}

CogProductionPlan planCogProduction( const CogProductionOptions &settings )
{
  // Preset authority first (also enforces the dtype fidelity policy).
  const sicnu::geo::CogPresetResult presetResult =
    sicnu::geo::cogPresetOptions( settings.preset, settings.expectedDtypeName );

  CogProductionPlan plan;
  plan.creationOptions = presetResult.creationOptions;
  for ( const std::string &warning : presetResult.warnings )
    plan.warnings.push_back( warning );

  Json::Value optionsArray( Json::arrayValue );

  // 1) Caller extras merge first. Controlled keys are re-applied below and
  // the FINAL merged key set is what legality validation sees — an extra can
  // never smuggle an invalid BLOCKSIZE/LEVEL past the explicit-knob checks or
  // undo deterministic/overview policy by arriving after them.
  for ( const std::string &extra : settings.extraCreationOptions )
  {
    const std::size_t eq = extra.find( '=' );
    if ( eq == std::string::npos || eq == 0 )
    {
      Json::Value details;
      details["option"] = extra;
      throw GeoError( ErrorCode::InvalidArgument, "creation option must be KEY=VALUE", details );
    }
    const std::string key = extra.substr( 0, eq );
    const std::string value = extra.substr( eq + 1 );
    std::vector<std::string> replaced;
    replaceOrAppend( plan.creationOptions, key, value, &replaced );
    if ( !replaced.empty() )
    {
      plan.warnings.push_back( "creation option '" + key + "' overrides the preset value" );
      upsertOptionEntry( optionsArray, optionEntry( key, value, "override",
                                                    "caller creation option replaced the preset value" ) );
    }
    else
    {
      upsertOptionEntry( optionsArray, optionEntry( key, value, "caller",
                                                    "additional driver creation option" ) );
    }
  }

  // 2) Blocksize override (validated before any GDAL call).
  if ( settings.blocksize != 0 )
  {
    if ( settings.blocksize < 128 || settings.blocksize > 4096 || !isPowerOfTwo( settings.blocksize ) )
    {
      Json::Value details;
      details["blocksize"] = settings.blocksize;
      details["allowed"] = "power of two, 128..4096";
      throw GeoError( ErrorCode::InvalidArgument, "COG blocksize outside the allowed range", details );
    }
    replaceOrAppend( plan.creationOptions, "BLOCKSIZE", std::to_string( settings.blocksize ) );
    upsertOptionEntry( optionsArray, optionEntry( "BLOCKSIZE", std::to_string( settings.blocksize ), "override",
                                                  "explicit caller blocksize; must stay a power of two for tiled reads" ) );
  }

  // 3) Overview policy is controlled by the planner: the COG driver chooses
  // levels itself under AUTO; explicit custom levels are built AFTER publish
  // by the caller (in-place buildOverviews is the platform's one sanctioned
  // in-place op). Re-apply after extras so OVERVIEWS cannot be repudiated.
  if ( !settings.buildOverviews )
  {
    replaceOrAppend( plan.creationOptions, "OVERVIEWS", "NONE" );
    upsertOptionEntry( optionsArray, optionEntry( "OVERVIEWS", "NONE", "override",
                                                  "caller declined overviews inside the COG" ) );
  }
  else
  {
    replaceOrAppend( plan.creationOptions, "OVERVIEWS", "AUTO" );
    upsertOptionEntry( optionsArray, optionEntry( "OVERVIEWS", "AUTO", "preset",
                                                  "driver-chosen overview stack, tiled per the COG spec" ) );
  }
  plan.explanation["overviews"]["mode"] = settings.buildOverviews ? "AUTO" : "NONE";
  plan.explanation["overviews"]["levels_hint"] = "driver-chosen under AUTO; build explicitly with "
                                                 "io:build_overviews after publish for custom levels";

  // 4) Determinism: pin worker count (and DEFLATE level where DEFLATE),
  // after extras so a caller-supplied NUM_THREADS cannot undo the contract.
  if ( settings.deterministic )
  {
    if ( settings.deflateLevel < 1 || settings.deflateLevel > 9 )
    {
      Json::Value details;
      details["deflate_level"] = settings.deflateLevel;
      throw GeoError( ErrorCode::InvalidArgument, "DEFLATE level outside 1..9", details );
    }
    replaceOrAppend( plan.creationOptions, "NUM_THREADS", "1" );
    upsertOptionEntry( optionsArray, optionEntry( "NUM_THREADS", "1", "override",
                                                  "deterministic mode: single-threaded compression gives a stable byte layout" ) );
    if ( hasKey( plan.creationOptions, "COMPRESS" ) )
    {
      const bool deflate = std::any_of( plan.creationOptions.begin(), plan.creationOptions.end(),
                                        []( const std::string &option ) {
                                          return upperAscii( option ) == "COMPRESS=DEFLATE";
                                        } );
      if ( deflate )
      {
        replaceOrAppend( plan.creationOptions, "LEVEL", std::to_string( settings.deflateLevel ) );
        upsertOptionEntry( optionsArray, optionEntry( "LEVEL", std::to_string( settings.deflateLevel ), "override",
                                                      "deterministic mode: pinned DEFLATE level" ) );
      }
      else
      {
        plan.warnings.push_back(
          "deterministic=true with a non-DEFLATE compressor: NUM_THREADS is pinned, but other "
          "compressor settings may still vary the byte layout" );
      }
    }
  }

  // 5) Validate the final merged key set. Extras are allowed to replace a
  // preset, never to bypass the geometry/compression legality rules.
  int finalBlocksize = 0;
  if ( !parseStrictInt( optionValue( plan.creationOptions, "BLOCKSIZE" ), finalBlocksize )
       || finalBlocksize < 128 || finalBlocksize > 4096 || !isPowerOfTwo( finalBlocksize ) )
  {
    Json::Value details;
    details["blocksize"] = optionValue( plan.creationOptions, "BLOCKSIZE" );
    details["allowed"] = "power of two, 128..4096";
    throw GeoError( ErrorCode::InvalidArgument, "COG blocksize outside the allowed range", details );
  }
  const bool finalDeflate = std::any_of( plan.creationOptions.begin(), plan.creationOptions.end(),
                                         []( const std::string &option ) {
                                           return upperAscii( option ) == "COMPRESS=DEFLATE";
                                         } );
  if ( finalDeflate && hasKey( plan.creationOptions, "LEVEL" ) )
  {
    const std::string levelText = optionValue( plan.creationOptions, "LEVEL" );
    int finalLevel = 0;
    if ( !parseStrictInt( levelText, finalLevel ) || finalLevel < 1 || finalLevel > 9 )
    {
      Json::Value details;
      details["deflate_level"] = levelText;
      throw GeoError( ErrorCode::InvalidArgument, "DEFLATE level outside 1..9", details );
    }
  }

  Json::Value determinism;
  determinism["pinned"] = settings.deterministic;
  determinism["scope"] = "byte-identical output for identical input within one GDAL/libtiff build; "
                         "no cross-platform byte guarantee";
  plan.explanation["determinism"] = determinism;
  plan.explanation["options"] = optionsArray;
  plan.explanation["preset"] = sicnu::geo::cogPresetName( settings.preset );
  return plan;
}

} // namespace sicnu::geo::io
