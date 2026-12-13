// src/agent/harness/band_facts.cpp
#include "band_facts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>

namespace sicnu::agent::harness::facts {

namespace {

// asInt64() throws when a numeric value does not fit in int64.
// isInt64() is the only safe guard. An in-range fraction is not isInt64();
// it truncates toward zero. INT64_MAX is not exactly representable as a
// double (it rounds to 2^63), so the upper bound is exclusive.
bool fitsTruncatedInt64( const Json::Value &value, long long &out )
{
  if ( value.isInt64() )
  {
    out = value.asInt64();
    return true;
  }
  if ( !value.isNumeric() )
    return false;
  const double number = value.asDouble();
  if ( !std::isfinite( number )
       || number < static_cast<double>( std::numeric_limits<long long>::min() )
       || number >= static_cast<double>( std::numeric_limits<long long>::max() ) )
    return false;
  out = static_cast<long long>( number );
  return true;
}

} // namespace

std::string lowered( std::string text )
{
  std::transform( text.begin(), text.end(), text.begin(),
                  []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
  return text;
}

BandFacts bandFacts( const Json::Value &understanding )
{
  BandFacts facts;
  // band_count is a summary field some understanding docs carry alongside
  // the band arrays; count the arrays and fall back to the summary only
  // when neither array is present (otherwise the count double-counts).
  const bool hasBandArray =
    ( understanding.isMember( "bands" ) && understanding["bands"].isArray() ) ||
    ( understanding.isMember( "band_roles" ) && understanding["band_roles"].isArray() );
  // R1-agent-P2-07: understanding is caller-supplied JSON. asInt()/asString()
  // throw Json::LogicError on array/object values, so every read is type-gated
  // and a mistyped field reads as absent.
  const Json::Value bandCount = understanding.get( "band_count", Json::Value() );
  facts.bandCount =
    hasBandArray ? 0 : ( bandCount.isNumeric() ? bandCount.asInt() : 0 );
  auto window = []( const Json::Value &band, double &wavelengthNm ) {
    if ( band.isMember( "wavelength" ) && band["wavelength"].isNumeric() )
    {
      wavelengthNm = band["wavelength"].asDouble();
      const Json::Value &unitsValue = band["wavelengthUnits"];
      const std::string units =
        lowered( unitsValue.isString() ? unitsValue.asString() : "nm" );
      if ( units == "µm" || units == "um" )
        wavelengthNm *= 1000.0;
    }
  };
  auto inWindow = []( double wavelengthNm, double low, double high ) {
    return wavelengthNm >= low && wavelengthNm <= high;
  };
  const auto countExplicitRole = [ &facts ]( const std::string &role ) {
    ++facts.roleCounts[role];
    // swir1/swir2 are narrower spellings of the aggregate SWIR demand; count
    // both the precise role and the aggregate once for this band.
    if ( role == "swir1" || role == "swir2" )
      ++facts.roleCounts["swir"];
    if ( role == "rededge" )
      ++facts.roleCounts["red_edge"];
  };
  if ( understanding.isMember( "bands" ) && understanding["bands"].isArray() )
  {
    for ( const auto &band : understanding["bands"] )
    {
      ++facts.bandCount;
      if ( !band.isObject() )
        continue;
      const Json::Value &roleValue = band["role"];
      const std::string role =
        roleValue.isString() ? lowered( roleValue.asString() ) : std::string();
      if ( !role.empty() )
      {
        facts.roles.push_back( role );
        countExplicitRole( role );
      }
      double wavelengthNm = -1;
      window( band, wavelengthNm );
      const bool isNirRole = role == "nir";
      const bool isRedRole = role == "red";
      const bool isGreenRole = role == "green";
      const bool isBlueRole = role == "blue";
      const bool isSwirRole = role == "swir" || role == "swir1" || role == "swir2";
      const bool isRedEdgeRole = role == "red_edge" || role == "rededge";
      const bool nirWindow = inWindow( wavelengthNm, 750.0, 1100.0 );
      const bool redWindow = wavelengthNm >= 600.0 && wavelengthNm < 700.0;
      const bool greenWindow = inWindow( wavelengthNm, 500.0, 600.0 );
      const bool blueWindow = inWindow( wavelengthNm, 430.0, 520.0 );
      const bool swirWindow = inWindow( wavelengthNm, 1550.0, 1750.0 ) ||
                              inWindow( wavelengthNm, 2080.0, 2350.0 );
      const bool redEdgeWindow = inWindow( wavelengthNm, 700.0, 745.0 );
      if ( isNirRole || nirWindow )
      {
        facts.hasNir = true;
        facts.nirByWavelength = isNirRole ? facts.nirByWavelength : true;
        if ( !isNirRole )
          ++facts.roleCounts["nir"];
      }
      if ( isRedRole || redWindow )
      {
        facts.hasRed = true;
        facts.redByWavelength = isRedRole ? facts.redByWavelength : true;
        if ( !isRedRole )
          ++facts.roleCounts["red"];
      }
      if ( isGreenRole || greenWindow )
      {
        facts.hasGreen = true;
        if ( !isGreenRole )
          ++facts.roleCounts["green"];
      }
      if ( isBlueRole || blueWindow )
      {
        facts.hasBlue = true;
        if ( !isBlueRole )
          ++facts.roleCounts["blue"];
      }
      if ( isSwirRole || swirWindow )
      {
        facts.hasSwir = true;
        if ( !isSwirRole )
          ++facts.roleCounts["swir"];
      }
      if ( isRedEdgeRole || redEdgeWindow )
      {
        facts.hasRedEdge = true;
        if ( !isRedEdgeRole )
          ++facts.roleCounts["red_edge"];
      }
    }
  }
  else if ( understanding.isMember( "band_roles" ) && understanding["band_roles"].isArray() )
  {
    for ( const auto &role : understanding["band_roles"] )
    {
      ++facts.bandCount;
      if ( !role.isString() )
        continue;
      const std::string r = lowered( role.asString() );
      if ( !r.empty() )
      {
        facts.roles.push_back( r );
        countExplicitRole( r );
        if ( r == "nir" )
          facts.hasNir = true;
        if ( r == "red" )
          facts.hasRed = true;
        if ( r == "green" )
          facts.hasGreen = true;
        if ( r == "blue" )
          facts.hasBlue = true;
        if ( r == "swir" || r == "swir1" || r == "swir2" )
          facts.hasSwir = true;
        if ( r == "red_edge" || r == "rededge" )
          facts.hasRedEdge = true;
      }
    }
  }
  return facts;
}

std::string crsOf( const Json::Value &understanding )
{
  const Json::Value &crs = understanding.get( "crs", Json::Value() );
  if ( crs.isString() )
    return crs.asString();
  if ( crs.isObject() )
  {
    const Json::Value authid = crs.get( "authid", Json::Value() );
    return authid.isString() ? authid.asString() : std::string();
  }
  return "";
}

// Closed geographic-authid list, shared with the workflow requires_projected
// check (workflow_analysis.cpp) so both layers agree on which CRS carry
// degree-based pixel sizes. Unknown/WKT-only CRS are deliberately not
// recognized: their units are unknown, never silently assumed to be meters.
bool isGeographicAuthid( const std::string &crs )
{
  static const char *const kGeographicAuthids[] = {
    "epsg:4326", "epsg:4269", "epsg:4258", "epsg:4610", "crs:84", "ogc:crs84",
  };
  const std::string authid = lowered( crs );
  for ( const char *geo : kGeographicAuthids )
    if ( authid == geo )
      return true;
  return false;
}

GridFacts gridFacts( const Json::Value &understanding )
{
  GridFacts facts;
  facts.crs = crsOf( understanding );
  // Shape tolerance (mirrors the GridShapeFacts review A-4 convention in
  // workflow_analysis.cpp): the inspect tools emit `size` {width,height} /
  // `pixel_size` {x,y} OBJECTS (raster_inspect_tool.cpp) while declared
  // facts use [w,h]/[x,y] ARRAYS. Both shapes are the same physical fact;
  // parsing only one of them silently zeroed every grid check on
  // inspect-derived inputs. Non-numeric members stay unknown (0) — checks
  // skip, they never fake a verdict.
  const auto readXy = []( const Json::Value &value, double &first, double &second ) {
    if ( value.isArray() && value.size() == 2 && value[0].isNumeric()
         && value[1].isNumeric() )
    {
      first = value[0].asDouble();
      second = value[1].asDouble();
      return true;
    }
    if ( value.isObject() && value["x"].isNumeric() && value["y"].isNumeric() )
    {
      first = value["x"].asDouble();
      second = value["y"].asDouble();
      return true;
    }
    return false;
  };
  const auto readWh = []( const Json::Value &value, Json::Int &first, Json::Int &second ) {
    const auto pairFits = []( const Json::Value &left, const Json::Value &right, Json::Int &outFirst,
                               Json::Int &outSecond ) {
      long long parsedFirst = 0;
      long long parsedSecond = 0;
      if ( !fitsTruncatedInt64( left, parsedFirst ) || !fitsTruncatedInt64( right, parsedSecond ) )
        return false;
      outFirst = static_cast<Json::Int64>( parsedFirst );
      outSecond = static_cast<Json::Int64>( parsedSecond );
      return true;
    };
    if ( value.isArray() && value.size() == 2 )
      return pairFits( value[0], value[1], first, second );
    if ( value.isObject() )
      return pairFits( value["width"], value["height"], first, second );
    return false;
  };
  if ( understanding.isMember( "pixel_size" ) )
    readXy( understanding["pixel_size"], facts.pixelSizeX, facts.pixelSizeY );
  readWh( understanding.get( "size", Json::Value() ), facts.width, facts.height );
  return facts;
}

std::string radiometricState( const Json::Value &understanding )
{
  const Json::Value state = understanding.get( "radiometric_state", Json::Value() );
  return lowered( state.isString() ? state.asString() : std::string() );
}

std::string modalityOf( const Json::Value &understanding )
{
  const Json::Value modality = understanding.get( "modality", Json::Value() );
  return lowered( modality.isString() ? modality.asString() : std::string() );
}

SarFacts sarFacts( const Json::Value &understanding )
{
  SarFacts facts;
  const BandFacts bands = bandFacts( understanding );
  for ( const std::string &role : bands.roles )
  {
    if ( role == "hh" || role == "vv" || role == "hv" || role == "vh" )
    {
      facts.polarization = role;
      break;
    }
  }
  const std::string state = radiometricState( understanding );
  for ( const char *domain : { "sigma0", "gamma0", "beta0", "dn" } )
  {
    if ( state.find( domain ) != std::string::npos )
    {
      facts.calibrationDeclared = true;
      facts.calibration = domain;
      break;
    }
  }
  return facts;
}

std::string acquisitionTime( const Json::Value &understanding )
{
  for ( const char *key : { "acquisition_time", "SICNU_ACQUISITION_DATE" } )
  {
    if ( understanding.isMember( key ) && understanding[key].isString() )
      return understanding[key].asString();
  }
  return std::string();
}

} // namespace sicnu::agent::harness::facts
