// src/agent/harness/band_facts.cpp
#include "band_facts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <set>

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

namespace {

// The canonical window table — the single home of spectral-role wavelength
// evidence. Bounds inclusive. Consumers that used to keep their own copies
// (workflow analysis windows, preflight feasibility) read this one.
const std::vector<WavelengthWindow> kWindows = {
  { "coastal", 400.0, 460.0 },   { "blue", 430.0, 520.0 },
  { "green", 500.0, 600.0 },     { "red", 600.0, 700.0 },
  { "red_edge", 700.0, 745.0 },  { "rededge", 700.0, 745.0 },
  { "nir", 750.0, 1100.0 },      { "swir", 1550.0, 1750.0 },
  { "swir1", 1550.0, 1750.0 },   { "swir2", 2080.0, 2350.0 },
};

// One band's center wavelength in nm from its per-band entry, or false when
// absent/unparseable. The producer emits raw strings; the contracts adapter
// normalizes to numeric nm — both shapes arrive here depending on how far
// the document travelled.
bool bandCenterNm( const Json::Value &band, double &nm )
{
  const Json::Value &wavelength = band["wavelength"];
  double value = 0.0;
  if ( wavelength.isNumeric() )
    value = wavelength.asDouble();
  else if ( wavelength.isString() )
  {
    try
    {
      value = std::stod( wavelength.asString() );
    }
    catch ( ... )
    {
      return false;
    }
  }
  else
    return false;
  if ( !std::isfinite( value ) || value <= 0.0 )
    return false;
  const Json::Value &unitsValue = band["wavelengthUnits"];
  const std::string units =
    lowered( unitsValue.isString() ? unitsValue.asString() : "nm" );
  if ( units == "µm" || units == "um" )
    value *= 1000.0;
  nm = value;
  return true;
}

} // namespace

const std::vector<WavelengthWindow> &wavelengthWindows()
{
  return kWindows;
}

bool wavelengthWindowForRole( const std::string &role, double &lowNm, double &highNm )
{
  for ( const WavelengthWindow &window : kWindows )
  {
    if ( role == window.role )
    {
      lowNm = window.lowNm;
      highNm = window.highNm;
      return true;
    }
  }
  return false;
}

BandFacts bandFacts( const Json::Value &understanding )
{
  BandFacts facts;
  // band_count is a summary field some understanding docs carry alongside
  // the band arrays; count the arrays and fall back to the summary only
  // when neither array is present (otherwise the count double-counts).
  const bool hasBandsArray =
    understanding.isMember( "bands" ) && understanding["bands"].isArray();
  const bool hasRolesArray =
    understanding.isMember( "band_roles" ) && understanding["band_roles"].isArray();
  // R1-agent-P2-07: understanding is caller-supplied JSON. asInt()/asString()
  // throw Json::LogicError on array/object values, so every read is type-gated
  // and a mistyped field reads as absent.
  const Json::Value bandCountValue = understanding.get( "band_count", Json::Value() );
  facts.bandCount =
    ( hasBandsArray || hasRolesArray ) ? 0
                                       : ( bandCountValue.isNumeric() ? bandCountValue.asInt() : 0 );

  const auto countExplicitRole = [ &facts ]( const std::string &role ) {
    ++facts.roleCounts[role];
    // swir1/swir2 are narrower spellings of the aggregate SWIR demand; count
    // both the precise role and the aggregate once for this band.
    if ( role == "swir1" || role == "swir2" )
      ++facts.roleCounts["swir"];
    if ( role == "rededge" )
      ++facts.roleCounts["red_edge"];
  };

  // Pass 1: per-band positions, explicit roles, center wavelengths. Centers
  // come from the per-band entries first; the merged wavelengths_nm array
  // fills gaps (the contracts adapter emits both shapes, hand-written docs
  // may carry only the merged one).
  struct BandEvidence {
    std::string role;
    double centerNm = 0.0; // 0 = unknown
  };
  std::vector<BandEvidence> bands;
  if ( hasBandsArray )
  {
    for ( const auto &band : understanding["bands"] )
    {
      ++facts.bandCount;
      BandEvidence evidence;
      if ( band.isObject() )
      {
        const Json::Value &roleValue = band["role"];
        if ( roleValue.isString() )
          evidence.role = lowered( roleValue.asString() );
        bandCenterNm( band, evidence.centerNm );
      }
      bands.push_back( evidence );
    }
  }
  else if ( hasRolesArray )
  {
    for ( const auto &role : understanding["band_roles"] )
    {
      ++facts.bandCount;
      BandEvidence evidence;
      if ( role.isString() )
        evidence.role = lowered( role.asString() );
      bands.push_back( evidence );
    }
  }

  // wavelengths_nm fills gaps: object entries carry a 1-based "band" index
  // (adapter spelling), bare numerics align positionally (legacy spelling).
  if ( understanding.isMember( "wavelengths_nm" ) &&
       understanding["wavelengths_nm"].isArray() )
  {
    int position = 0;
    for ( const Json::Value &entry : understanding["wavelengths_nm"] )
    {
      double center = 0.0;
      int bandPosition = position; // legacy positional default
      if ( entry.isObject() && entry["center"].isNumeric() )
      {
        center = entry["center"].asDouble();
        const Json::Value &bandIndex = entry["band"];
        if ( bandIndex.isNumeric() && bandIndex.asInt() >= 1 )
          bandPosition = bandIndex.asInt() - 1;
      }
      else if ( entry.isNumeric() )
        center = entry.asDouble();
      if ( center > 0.0 && std::isfinite( center ) )
      {
        if ( bandPosition >= static_cast<int>( bands.size() ) )
          bands.resize( bandPosition + 1 );
        if ( bands[bandPosition].centerNm == 0.0 )
          bands[bandPosition].centerNm = center;
      }
      ++position;
    }
  }

  // Pass 2: uniform window evaluation over the collected evidence.
  for ( const BandEvidence &evidence : bands )
  {
    facts.centersNm.push_back( evidence.centerNm );
    const std::string &role = evidence.role;
    if ( !role.empty() )
    {
      facts.roles.push_back( role );
      countExplicitRole( role );
    }
    const double nm = evidence.centerNm;
    const bool isNirRole = role == "nir";
    const bool isRedRole = role == "red";
    const bool isGreenRole = role == "green";
    const bool isBlueRole = role == "blue";
    const bool isSwirRole = role == "swir" || role == "swir1" || role == "swir2";
    const bool isRedEdgeRole = role == "red_edge" || role == "rededge";

    // Pure wavelength evidence — counted once per band per role even where
    // windows overlap or the table carries mirrored spellings (the swir
    // aggregate covers both swir ranges; rededge mirrors red_edge), matching
    // the explicit-role aggregate rules above.
    if ( nm > 0.0 )
    {
      std::set<std::string> hit;
      for ( const WavelengthWindow &window : kWindows )
      {
        if ( nm >= window.lowNm && nm <= window.highNm )
          hit.insert( window.role );
      }
      if ( hit.count( "swir1" ) || hit.count( "swir2" ) )
        hit.insert( "swir" );
      if ( hit.count( "rededge" ) )
        hit.insert( "red_edge" );
      else if ( hit.count( "red_edge" ) )
        hit.insert( "rededge" );
      for ( const std::string &roleName : hit )
        ++facts.wavelengthRoleCounts[roleName];
    }

    const bool nirWindow = nm >= 750.0 && nm <= 1100.0;
    const bool redWindow = nm >= 600.0 && nm <= 700.0;
    const bool greenWindow = nm >= 500.0 && nm <= 600.0;
    const bool blueWindow = nm >= 430.0 && nm <= 520.0;
    const bool swirWindow = ( nm >= 1550.0 && nm <= 1750.0 ) ||
                            ( nm >= 2080.0 && nm <= 2350.0 );
    const bool redEdgeWindow = nm >= 700.0 && nm <= 745.0;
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
