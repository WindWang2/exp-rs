/***************************************************************************
  geospatial/crs/crs_policy.cpp
  Geospatial I/O Foundation 4.0 — explicit CRS resolution & transform policy.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/crs/crs_policy.h"

#include "geospatial/gdal_guard.h"

#include <cpl_conv.h>
#include <ogr_spatialref.h>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <utility>

namespace sicnu::geo
{
namespace
{

std::string lastCplError()
{
  const char *message = CPLGetLastErrorMsg();
  return ( message && *message ) ? std::string( message ) : std::string();
}

/// True when the text is a plain non-negative integer — the only shape an
/// EPSG code may take. Signs and decimal points are deliberately NOT numeric:
/// std::atoi stops at the first non-digit, so "3857-" and "38.57" would both
/// be silently truncated to a DIFFERENT, valid code (swarm-review: the
/// malformed authid "EPSG:3857-" used to resolve to EPSG:3857 without a
/// word). An "EPSG:"-spelled id whose code is not digits-only is refused
/// outright below — PROJ's own user-input parser truncates the same way, so
/// the generic path cannot be the guard.
bool isNumericOnly( const std::string &text )
{
  if ( text.empty() )
    return false;
  for ( const char c : text )
  {
    if ( std::isdigit( static_cast<unsigned char>( c ) ) == 0 )
      return false;
  }
  return true;
}

OGRSpatialReferenceH importAndValidate( OGRSpatialReferenceH handle, ErrorCode failureCode,
                                        const std::string &failureMessage, const std::string &input )
{
  if ( !handle )
    throw GeoError( failureCode, failureMessage, [ & ] {
      Json::Value details;
      details["input"] = input;
      const std::string error = lastCplError();
      if ( !error.empty() )
        details["gdal_error"] = error;
      return details;
    }() );
  if ( reinterpret_cast< OGRSpatialReference * >( handle )->IsEmpty() )
  {
    OSRDestroySpatialReference( handle );
    Json::Value details;
    details["input"] = input;
    throw GeoError( failureCode, failureMessage + " (resolved to an empty CRS)", details );
  }
  return handle;
}

} // namespace

const char *axisOrderName( AxisOrder order )
{
  return order == AxisOrder::Authority ? "authority" : "traditional_gis";
}

AxisOrder axisOrderFromName( const std::string &name )
{
  if ( name == "authority" )
    return AxisOrder::Authority;
  if ( name == "traditional_gis" || name.empty() )
    return AxisOrder::TraditionalGis;
  throw GeoError( ErrorCode::InvalidArgument, "Unknown axis order: " + name,
                  Json::Value( "expected \"authority\" or \"traditional_gis\"" ) );
}

// ─── Crs ─────────────────────────────────────────────────────────────────────

Crs::Crs( OGRSpatialReferenceH handle ) : mHandle( handle ) {}

Crs::~Crs()
{
  if ( mHandle )
    OSRDestroySpatialReference( mHandle );
}

Crs::Crs( const Crs &other )
  : mHandle( other.mHandle ? static_cast<OGRSpatialReferenceH>( OSRClone( other.mHandle ) ) : nullptr )
{
}

Crs &Crs::operator=( const Crs &other )
{
  if ( this == &other )
    return *this;
  if ( mHandle )
    OSRDestroySpatialReference( mHandle );
  mHandle = other.mHandle ? static_cast<OGRSpatialReferenceH>( OSRClone( other.mHandle ) ) : nullptr;
  return *this;
}

Crs::Crs( Crs &&other ) noexcept : mHandle( std::exchange( other.mHandle, nullptr ) ) {}

Crs &Crs::operator=( Crs &&other ) noexcept
{
  if ( this != &other )
  {
    if ( mHandle )
      OSRDestroySpatialReference( mHandle );
    mHandle = std::exchange( other.mHandle, nullptr );
  }
  return *this;
}

/// See crs_policy.h: the shared safe user-input CRS import (RIO-12).
OGRErr osrSetFromUserInputNoNetworkNoFile( OGRSpatialReferenceH handle,
                                           const char *text )
{
  const std::string input( text );
  const auto hasNetworkSpelling = input.rfind( "http://", 0 ) == 0
                                  || input.rfind( "https://", 0 ) == 0
                                  || input.rfind( "ftp://", 0 ) == 0;
  // Recognize absolute paths, Windows drive prefixes and the file:// scheme.
  const auto hasFileSpelling = input.rfind( "file://", 0 ) == 0
                               || ( !input.empty() && input[0] == '/' )
                               || ( input.size() > 2 && input[1] == ':' );
  // GDAL can silently reject a path and leave an earlier, unrelated CPL error.
  // Report the policy decision before parsing or probing the named resource.
  CPLErrorReset();
  if ( hasNetworkSpelling || hasFileSpelling )
  {
    CPLError( CE_Failure, CPLE_NotSupported, "%s",
              hasNetworkSpelling ? "CRS input refused: ALLOW_NETWORK_ACCESS=NO"
                                 : "CRS input refused: ALLOW_FILE_ACCESS=NO" );
    return OGRERR_FAILURE;
  }
#if GDAL_VERSION_NUM >= GDAL_COMPUTE_VERSION( 3, 9, 0 )
  const char *const options[] = { "ALLOW_NETWORK_ACCESS=NO", "ALLOW_FILE_ACCESS=NO",
                                  nullptr };
  return OSRSetFromUserInputEx( handle, text, options );
#else
  return OSRSetFromUserInput( handle, text );
#endif
}

Crs Crs::fromAuthid( const std::string &authid )
{
  if ( authid.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "fromAuthid: empty authority id" );
  Json::Value details;
  details["authid"] = authid;

  OGRSpatialReferenceH handle = OSRNewSpatialReference( nullptr );
  OGRErr error = OGRERR_FAILURE;
  const bool epsgaSpelled = authid.size() >= 6 && EQUALN( authid.c_str(), "EPSGA:", 6 );
  const bool epsgSpelled = !epsgaSpelled && authid.size() >= 5 && EQUALN( authid.c_str(), "EPSG:", 5 );
  // swarm-review: a malformed EPSG code must be refused HERE. PROJ itself
  // stops at the first non-digit, so OSRSetFromUserInput silently resolves
  // "EPSG:3857-" / "EPSG:3857x" / "EPSG:3857 " / "EPSG:3857.0" to EPSG:3857
  // (verified against the runtime PROJ) — routing the spelling through the
  // generic path would accept it anyway. GDAL's authority spellings are
  // case-insensitive and include the axis-aware EPSGA: form. Digits only, or
  // a typed refusal.
  const std::size_t codeOffset = epsgaSpelled ? 6 : 5;
  if ( ( epsgSpelled || epsgaSpelled ) && !isNumericOnly( authid.substr( codeOffset ) ) )
  {
    OSRDestroySpatialReference( handle );
    throw GeoError( ErrorCode::InvalidCrs, "Malformed EPSG authority id: " + authid, details );
  }
  if ( epsgSpelled || epsgaSpelled )
  {
    // strtol with a range check: an out-of-int code is malformed, not a
    // silent atoi truncation (same defect class as the trailing-character
    // truncation above).
    errno = 0;
    const long code = std::strtol( authid.c_str() + codeOffset, nullptr, 10 );
    if ( errno == ERANGE || code <= 0 || code > std::numeric_limits<int>::max() )
    {
      OSRDestroySpatialReference( handle );
      throw GeoError( ErrorCode::InvalidCrs, "Cannot resolve CRS authority id: " + authid, details );
    }
    error = epsgaSpelled ? OSRImportFromEPSGA( handle, static_cast<int>( code ) )
                       : OSRImportFromEPSG( handle, static_cast<int>( code ) );
  }
  else
  {
    error = osrSetFromUserInputNoNetworkNoFile( handle, authid.c_str() );
  }
  if ( error != OGRERR_NONE )
  {
    OSRDestroySpatialReference( handle );
    const std::string gdalError = lastCplError();
    if ( !gdalError.empty() )
      details["gdal_error"] = gdalError;
    throw GeoError( ErrorCode::InvalidCrs, "Cannot resolve CRS authority id: " + authid, details );
  }
  return Crs( importAndValidate( handle, ErrorCode::InvalidCrs, "Cannot resolve CRS authority id: " + authid, authid ) );
}

Crs Crs::fromWkt( const std::string &wkt )
{
  if ( wkt.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "fromWkt: empty WKT" );
  OGRSpatialReferenceH handle = OSRNewSpatialReference( nullptr );
  char *wktMutable = const_cast<char *>( wkt.c_str() );
  const OGRErr error = OSRImportFromWkt( handle, &wktMutable );
  if ( error != OGRERR_NONE )
  {
    OSRDestroySpatialReference( handle );
    Json::Value details;
    details["wkt_prefix"] = wkt.substr( 0, 80 );
    const std::string gdalError = lastCplError();
    if ( !gdalError.empty() )
      details["gdal_error"] = gdalError;
    throw GeoError( ErrorCode::InvalidCrs, "Cannot import CRS from WKT", details );
  }
  return Crs( importAndValidate( handle, ErrorCode::InvalidCrs, "Cannot import CRS from WKT", wkt ) );
}

Crs Crs::fromUserInput( const std::string &text )
{
  if ( text.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "fromUserInput: empty CRS text" );
  OGRSpatialReferenceH handle = OSRNewSpatialReference( nullptr );
  const OGRErr error = osrSetFromUserInputNoNetworkNoFile( handle, text.c_str() );
  if ( error != OGRERR_NONE )
  {
    OSRDestroySpatialReference( handle );
    Json::Value details;
    details["input_prefix"] = text.substr( 0, 80 );
    const std::string gdalError = lastCplError();
    if ( !gdalError.empty() )
      details["gdal_error"] = gdalError;
    // The GDAL refusal (e.g. "... due to ALLOW_NETWORK_ACCESS=NO") rides in
    // the MESSAGE too: callers diagnosing logs must see WHICH vector was
    // blocked without digging into details.
    const std::string message =
        "Cannot resolve CRS from user input"
        + ( gdalError.empty() ? std::string() : " (" + gdalError + ")" );
    throw GeoError( ErrorCode::InvalidCrs, message, details );
  }
  return Crs( importAndValidate( handle, ErrorCode::InvalidCrs, "Cannot resolve CRS from user input", text ) );
}

Crs Crs::fromDatasetInfo( const CrsInfo &info )
{
  if ( !info.valid || ( info.wkt.empty() && info.authid.empty() ) )
  {
    throw GeoError( ErrorCode::MissingCrs,
                    "Dataset carries no coordinate reference system; refusing to guess. "
                    "Declare an explicit destination CRS or enable a declared fallback policy." );
  }
  if ( !info.wkt.empty() )
  {
    try
    {
      return fromWkt( info.wkt );
    }
    catch ( const GeoError &wktError )
    {
      if ( info.authid.empty() )
        throw;
      // Broken WKT with a usable authority id is still resolvable; this is
      // driver data repair, not a guess (the id comes from the dataset).
      try
      {
        return fromAuthid( info.authid );
      }
      catch ( const GeoError & )
      {
        throw wktError;
      }
    }
  }
  return fromAuthid( info.authid );
}

bool Crs::isValid() const { return mHandle && !reinterpret_cast< OGRSpatialReference * >( mHandle )->IsEmpty(); }

std::string Crs::wkt() const
{
  if ( !mHandle )
    return std::string();
  char *text = nullptr;
  if ( OSRExportToWkt( mHandle, &text ) != OGRERR_NONE || !text )
  {
    if ( text )
      CPLFree( text );
    return std::string();
  }
  std::string result( text );
  CPLFree( text );
  return result;
}

std::string Crs::authid() const
{
  if ( !mHandle )
    return std::string();
  const char *authority = OSRGetAuthorityName( mHandle, nullptr );
  const char *code = OSRGetAuthorityCode( mHandle, nullptr );
  if ( authority && code )
    return std::string( authority ) + ":" + code;
  return std::string();
}

bool Crs::isGeographic() const { return mHandle && OSRIsGeographic( mHandle ) == TRUE; }
bool Crs::isProjected() const { return mHandle && OSRIsProjected( mHandle ) == TRUE; }

double Crs::coordinateEpoch() const
{
  return mHandle ? OSRGetCoordinateEpoch( mHandle ) : 0.0;
}

Json::Value Crs::toJson() const
{
  Json::Value json;
  json["valid"] = isValid();
  json["wkt"] = wkt();
  json["authid"] = authid();
  json["is_geographic"] = isGeographic();
  json["is_projected"] = isProjected();
  const double epoch = coordinateEpoch();
  json["has_coordinate_epoch"] = epoch > 0.0;
  if ( epoch > 0.0 )
    json["coordinate_epoch"] = epoch;
  return json;
}

CrsInfo Crs::toCrsInfo() const
{
  CrsInfo info;
  info.valid = isValid();
  info.wkt = wkt();
  info.authid = authid();
  info.isGeographic = isGeographic();
  info.isProjected = isProjected();
  const double epoch = coordinateEpoch();
  info.hasCoordinateEpoch = epoch > 0.0;
  info.coordinateEpoch = epoch > 0.0 ? epoch : 0.0;
  return info;
}

// ─── CrsTransform ────────────────────────────────────────────────────────────

CrsTransform::CrsTransform( OGRCoordinateTransformationH transformation, TransformDiagnostics diagnostics )
  : mForward( transformation ), mDiagnostics( std::move( diagnostics ) )
{
}

CrsTransform::~CrsTransform()
{
  if ( mForward )
    OCTDestroyCoordinateTransformation( mForward );
  if ( mInverse )
    OCTDestroyCoordinateTransformation( mInverse );
}

CrsTransform::CrsTransform( CrsTransform &&other ) noexcept
  : mForward( std::exchange( other.mForward, nullptr ) )
  , mInverse( std::exchange( other.mInverse, nullptr ) )
  , mDiagnostics( std::move( other.mDiagnostics ) )
  , mTargetGeographic( std::exchange( other.mTargetGeographic, false ) )
{
}

CrsTransform &CrsTransform::operator=( CrsTransform &&other ) noexcept
{
  if ( this != &other )
  {
    if ( mForward )
      OCTDestroyCoordinateTransformation( mForward );
    if ( mInverse )
      OCTDestroyCoordinateTransformation( mInverse );
    mForward = std::exchange( other.mForward, nullptr );
    mInverse = std::exchange( other.mInverse, nullptr );
    mDiagnostics = std::move( other.mDiagnostics );
    mTargetGeographic = std::exchange( other.mTargetGeographic, false );
  }
  return *this;
}

CrsTransform CrsTransform::create( const Crs &source, const Crs &target, AxisOrder workingOrder )
{
  if ( !source.isValid() )
    throw GeoError( ErrorCode::InvalidCrs, "CrsTransform: source CRS is not valid" );
  if ( !target.isValid() )
    throw GeoError( ErrorCode::InvalidCrs, "CrsTransform: target CRS is not valid" );

  QuietCplErrors quiet;

  // The mapping strategy lives on the CRS handles; clone so we never mutate
  // caller-owned CRS objects.
  OGRSpatialReferenceH sourceHandle = static_cast<OGRSpatialReferenceH>( OSRClone( source.handle() ) );
  OGRSpatialReferenceH targetHandle = static_cast<OGRSpatialReferenceH>( OSRClone( target.handle() ) );
  const OSRAxisMappingStrategy strategy = workingOrder == AxisOrder::Authority
                                            ? OAMS_AUTHORITY_COMPLIANT
                                            : OAMS_TRADITIONAL_GIS_ORDER;
  OSRSetAxisMappingStrategy( sourceHandle, strategy );
  OSRSetAxisMappingStrategy( targetHandle, strategy );
  const double sourceEpoch = source.coordinateEpoch();
  if ( sourceEpoch > 0.0 )
    OSRSetCoordinateEpoch( sourceHandle, sourceEpoch );
  const double targetEpoch = target.coordinateEpoch();
  if ( targetEpoch > 0.0 )
    OSRSetCoordinateEpoch( targetHandle, targetEpoch );

  OGRCoordinateTransformationH forward = nullptr;
  OGRCoordinateTransformationH inverse = nullptr;
  bool exactProbeAttempted = false;
  bool ballparkFallbackUsed = false;

  // PROJ does not report its ballpark decision as a CPL error string. Probe
  // with ballpark operations disallowed first; when that refusal disappears
  // under GDAL's default policy, the successful pipeline is the ballpark one.
  CPLErrorReset();
  OGRCoordinateTransformationOptionsH exactOptions = OCTNewCoordinateTransformationOptions();
  if ( exactOptions )
  {
    exactProbeAttempted = OCTCoordinateTransformationOptionsSetBallparkAllowed( exactOptions, 0 ) != 0;
    if ( exactProbeAttempted )
    {
      forward = OCTNewCoordinateTransformationEx( sourceHandle, targetHandle, exactOptions );
      if ( forward )
        inverse = OCTNewCoordinateTransformationEx( targetHandle, sourceHandle, exactOptions );
    }
    OCTDestroyCoordinateTransformationOptions( exactOptions );
  }

  if ( exactProbeAttempted && ( !forward || !inverse ) )
  {
    if ( forward )
      OCTDestroyCoordinateTransformation( forward );
    if ( inverse )
      OCTDestroyCoordinateTransformation( inverse );
    forward = nullptr;
    inverse = nullptr;
    ballparkFallbackUsed = true;
  }

  if ( !forward )
  {
    CPLErrorReset();
    forward = OCTNewCoordinateTransformation( sourceHandle, targetHandle );
    if ( forward )
      inverse = OCTNewCoordinateTransformation( targetHandle, sourceHandle );
  }
  OSRDestroySpatialReference( sourceHandle );
  OSRDestroySpatialReference( targetHandle );

  if ( !forward || !inverse )
  {
    if ( forward )
      OCTDestroyCoordinateTransformation( forward );
    if ( inverse )
      OCTDestroyCoordinateTransformation( inverse );
    Json::Value details;
    details["source"] = source.authid().empty() ? source.wkt().substr( 0, 80 ) : source.authid();
    details["target"] = target.authid().empty() ? target.wkt().substr( 0, 80 ) : target.authid();
    details["axis_order"] = axisOrderName( workingOrder );
    const std::string gdalError = lastCplError();
    if ( !gdalError.empty() )
      details["gdal_error"] = gdalError;
    throw GeoError( ErrorCode::TransformFailed,
                    "Cannot build coordinate transformation between the declared CRS", details );
  }

  TransformDiagnostics diagnostics;
  diagnostics.sourceAuthid = source.authid();
  diagnostics.targetAuthid = target.authid();
  diagnostics.workingOrder = workingOrder;
  const std::string caution = lastCplError();
  diagnostics.ballpark = ballparkFallbackUsed;
  diagnostics.cautionNotes = caution;

  CrsTransform result( forward, std::move( diagnostics ) );
  result.mInverse = inverse;
  result.mTargetGeographic = target.isGeographic();
  return result;
}

CrsPoint CrsTransform::transform( OGRCoordinateTransformationH transformation, const CrsPoint &point,
                                  const char *direction ) const
{
  if ( !transformation )
    throw GeoError( ErrorCode::TransformFailed, "CrsTransform: transformation not initialized" );
  double x = point.x;
  double y = point.y;
  double z = 0.0;
  int success = 0;
  QuietCplErrors quiet;
  if ( !OCTTransformEx( transformation, 1, &x, &y, &z, &success ) || !success )
  {
    Json::Value details;
    details["direction"] = direction;
    details["x"] = point.x;
    details["y"] = point.y;
    const std::string gdalError = lastCplError();
    if ( !gdalError.empty() )
      details["gdal_error"] = gdalError;
    throw GeoError( ErrorCode::TransformFailed,
                    std::string( "Coordinate transformation failed (" ) + direction + ")", details );
  }
  return CrsPoint{ x, y };
}

CrsPoint CrsTransform::forward( const CrsPoint &point ) const
{
  return transform( mForward, point, "forward" );
}

CrsPoint CrsTransform::inverse( const CrsPoint &point ) const
{
  return transform( mInverse, point, "inverse" );
}

CrsBoundingBox CrsTransform::forwardBounds( const CrsBoundingBox &box, int edgeSamples ) const
{
  if ( edgeSamples < 2 )
    edgeSamples = 2;
  const int samplesPerEdge = edgeSamples;
  const int totalSamples = samplesPerEdge * 4;
  std::vector<double> xs;
  std::vector<double> ys;
  xs.reserve( totalSamples );
  ys.reserve( totalSamples );
  for ( int i = 0; i < samplesPerEdge; ++i )
  {
    const double t = static_cast<double>( i ) / ( samplesPerEdge - 1 );
    xs.push_back( box.minX + t * ( box.maxX - box.minX ) );
    ys.push_back( box.minY );
  }
  for ( int i = 0; i < samplesPerEdge; ++i )
  {
    const double t = static_cast<double>( i ) / ( samplesPerEdge - 1 );
    xs.push_back( box.minX + t * ( box.maxX - box.minX ) );
    ys.push_back( box.maxY );
  }
  for ( int i = 1; i < samplesPerEdge - 1; ++i )
  {
    const double t = static_cast<double>( i ) / ( samplesPerEdge - 1 );
    xs.push_back( box.minX );
    ys.push_back( box.minY + t * ( box.maxY - box.minY ) );
    xs.push_back( box.maxX );
    ys.push_back( box.minY + t * ( box.maxY - box.minY ) );
  }

  QuietCplErrors quiet;
  const int count = static_cast<int>( xs.size() );
  std::vector<double> zs( count, 0.0 );
  std::vector<int> success( count, 0 );
  if ( !OCTTransformEx( mForward, count, xs.data(), ys.data(), zs.data(), success.data() ) )
  {
    throw GeoError( ErrorCode::TransformFailed, "Coordinate transformation failed (bounds)" );
  }
  // EN-16-F17: edge samples outside the CRS valid domain come back with
  // success[i] == 0. Silently dropping them would publish a shrunken envelope
  // (e.g. a STAC bbox) that under-covers the real footprint, so a partially
  // failed sampling refuses the bounds instead of quietly guessing.
  // A sample that "succeeds" with a non-finite ordinate (the pole in Web
  // Mercator) is just as unusable: it would otherwise leak inf into the bounds.
  int failedSamples = 0;
  for ( int i = 0; i < count; ++i )
  {
    if ( !success[i] || !std::isfinite( xs[i] ) || !std::isfinite( ys[i] ) )
      ++failedSamples;
  }
  if ( failedSamples > 0 )
  {
    Json::Value details;
    details["failed_samples"] = failedSamples;
    details["total_samples"] = count;
    details["reason"] = "edge sampling left the CRS valid domain";
    throw GeoError( ErrorCode::TransformFailed,
                    "Coordinate transformation failed (bounds): " + std::to_string( failedSamples ) + " of " +
                      std::to_string( count ) + " edge samples outside the CRS valid domain",
                    details );
  }
  std::vector<CrsPoint> transformed;
  transformed.reserve( count );
  for ( int i = 0; i < count; ++i )
  {
    double x = xs[i];
    if ( mTargetGeographic )
    {
      // Normalize wrapped longitudes into [-180, 180] before aggregating so a
      // genuine antimeridian crossing becomes visible as a ~360° span.
      x = std::fmod( x + 180.0, 360.0 );
      if ( x < 0.0 )
        x += 360.0;
      x -= 180.0;
    }
    transformed.push_back( CrsPoint{ x, ys[i] } );
  }
  if ( transformed.empty() )
    throw GeoError( ErrorCode::TransformFailed, "Coordinate transformation failed (bounds): no sample transformed" );

  CrsBoundingBox result;
  result.minX = result.maxX = transformed.front().x;
  result.minY = result.maxY = transformed.front().y;
  for ( const CrsPoint &point : transformed )
  {
    result.minX = std::min( result.minX, point.x );
    result.maxX = std::max( result.maxX, point.x );
    result.minY = std::min( result.minY, point.y );
    result.maxY = std::max( result.maxY, point.y );
  }

  // EN-16-F01: a polar projection's pole is an interior singularity, not an
  // edge sample. A source rectangle that contains it (EPSG:3413/3995/6931)
  // otherwise publishes a geographic latitude short of ±90 — the STAC bbox
  // under-covers the pole. Traditional GIS order: x = longitude, y = latitude.
  if ( mTargetGeographic && mInverse )
  {
    const auto containsPole = [&]( double latitude ) {
      try
      {
        const CrsPoint pole = transform( mInverse, CrsPoint{ 0.0, latitude }, "inverse" );
        return std::isfinite( pole.x ) && std::isfinite( pole.y ) && pole.x >= box.minX &&
               pole.x <= box.maxX && pole.y >= box.minY && pole.y <= box.maxY;
      }
      catch ( const GeoError & )
      {
        return false;
      }
    };
    if ( containsPole( 90.0 ) )
      result.maxY = 90.0;
    if ( containsPole( -90.0 ) )
      result.minY = -90.0;
  }

  // Antimeridian detection: only meaningful for geographic targets, where a
  // dense sampled edge crossing ±180 shows up as an x-range near 360°.
  if ( mTargetGeographic && ( result.maxX - result.minX ) > 340.0 )
    result.crossesAntimeridian = true;
  return result;
}

// ─── Policy resolution ───────────────────────────────────────────────────────

ResolvedCrs resolveDatasetCrs( const CrsInfo &info, const CrsPolicy &policy, const std::string &context )
{
  ResolvedCrs resolved;
  const bool missing = !info.valid || ( info.wkt.empty() && info.authid.empty() );
  if ( missing )
  {
    if ( policy.allowDeclaredFallback && policy.fallbackCrs.valid
         && ( !policy.fallbackCrs.wkt.empty() || !policy.fallbackCrs.authid.empty() ) )
    {
      resolved.crs = policy.fallbackCrs.wkt.empty() ? Crs::fromAuthid( policy.fallbackCrs.authid )
                                                    : Crs::fromWkt( policy.fallbackCrs.wkt );
      resolved.usedDeclaredFallback = true;
      return resolved;
    }
    Json::Value details;
    if ( !context.empty() )
      details["context"] = context;
    details["policy"] = "missing CRS is an error unless a declared fallback is enabled";
    throw GeoError( ErrorCode::MissingCrs,
                    "Dataset carries no CRS and no declared fallback policy: " + context, details );
  }

  resolved.crs = Crs::fromDatasetInfo( info );
  resolved.usedDeclaredFallback = false;
  return resolved;
}

} // namespace sicnu::geo
