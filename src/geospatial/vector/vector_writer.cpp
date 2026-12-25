/***************************************************************************
  geospatial/vector/vector_writer.cpp
  Geospatial I/O Foundation 4.0 — atomic vector write contract.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/vector/vector_writer.h"

#include "geospatial/gdal_guard.h"
#include "geospatial/util/atomic_fs.h"

#include <gdal.h>
#include <ogr_api.h>
#include <ogr_geometry.h>
#include <ogr_srs_api.h>

#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <cstring>

namespace sicnu::geo
{
namespace
{

GDALDatasetH datasetOf( void *handle ) { return static_cast<GDALDatasetH>( handle ); }
OGRLayerH layerOf( void *handle ) { return static_cast<OGRLayerH>( handle ); }

OGRwkbGeometryType geometryTypeFromName( const std::string &name )
{
  struct Mapping
  {
    const char *name;
    OGRwkbGeometryType type;
  };
  // Compact OGR WKT dialect — the spelling operator schemas and direct
  // callers use ("LineString", "MultiPolygon", ...).
  static const Mapping kMappings[] = {
    { "Point", wkbPoint },
    { "LineString", wkbLineString },
    { "Polygon", wkbPolygon },
    { "MultiPoint", wkbMultiPoint },
    { "MultiLineString", wkbMultiLineString },
    { "MultiPolygon", wkbMultiPolygon },
    { "GeometryCollection", wkbGeometryCollection },
    { "Unknown", wkbUnknown },
    { "None", wkbNone },
  };
  // swarm-review GEO-1: OGR's display dialect — spaced base names, "3D "
  // 25D prefixes, curve spellings, "Unknown (any)". This is what
  // OGRGeometryTypeToName actually emits, and canonical_metadata.cpp:958 is
  // the only producer of geometryTypeName, so this dialect — not the compact
  // one above — is what every conversion carries. The table above knew none of
  // these spellings, so Line/Multi/25D/collection layers fell through to
  // wkbUnknown and create() threw: only Point/Polygon/None could convert.
  // Every name below was verified against the runtime libgdal (GDAL 3.9).
  // Curve types are named for round-tripping; drivers that cannot create them
  // fail closed at layer creation. M/ZM ("Measured ..." / "3D Measured ...")
  // spellings are deliberately absent: no supported driver creates an M layer,
  // and an unmapped name still fails closed with its spelling in the details.
  static const Mapping kDisplayNames[] = {
    { "Line String", wkbLineString },
    { "Multi Point", wkbMultiPoint },
    { "Multi Line String", wkbMultiLineString },
    { "Multi Polygon", wkbMultiPolygon },
    { "Geometry Collection", wkbGeometryCollection },
    { "Circular String", wkbCircularString },
    { "Compound Curve", wkbCompoundCurve },
    { "Curve Polygon", wkbCurvePolygon },
    { "Multi Curve", wkbMultiCurve },
    { "Multi Surface", wkbMultiSurface },
    { "Curve", wkbCurve },
    { "Surface", wkbSurface },
    { "PolyhedralSurface", wkbPolyhedralSurface },
    { "TIN", wkbTIN },
    { "Triangle", wkbTriangle },
    { "Unknown (any)", wkbUnknown },
    { "3D Point", wkbPoint25D },
    { "3D Line String", wkbLineString25D },
    { "3D Polygon", wkbPolygon25D },
    { "3D Multi Point", wkbMultiPoint25D },
    { "3D Multi Line String", wkbMultiLineString25D },
    { "3D Multi Polygon", wkbMultiPolygon25D },
    { "3D Geometry Collection", wkbGeometryCollection25D },
    // 25D curves use the ISO Z codes (1008..1017), not the 99-402 high bit.
    { "3D Circular String", wkbCircularStringZ },
    { "3D Compound Curve", wkbCompoundCurveZ },
    { "3D Curve Polygon", wkbCurvePolygonZ },
    { "3D Multi Curve", wkbMultiCurveZ },
    { "3D Multi Surface", wkbMultiSurfaceZ },
    { "3D Curve", wkbCurveZ },
    { "3D Surface", wkbSurfaceZ },
    { "3D PolyhedralSurface", wkbPolyhedralSurfaceZ },
    { "3D TIN", wkbTINZ },
    { "3D Triangle", wkbTriangleZ },
    // The 25D flag on an unknown type carries no layer-creation meaning;
    // flatten it so the fail-closed gate below keeps its meaning.
    { "3D Unknown (any)", wkbUnknown },
  };
  for ( const Mapping &mapping : kMappings )
  {
    if ( name == mapping.name )
      return mapping.type;
  }
  for ( const Mapping &mapping : kDisplayNames )
  {
    if ( name == mapping.name )
      return mapping.type;
  }
  return wkbUnknown;
}

OGRFieldType fieldTypeFromName( const std::string &name, const VectorFieldSpec &spec )
{
  if ( name == "Integer" )
    return OFTInteger;
  if ( name == "Integer64" )
    return OFTInteger64;
  if ( name == "Real" )
    return OFTReal;
  if ( name == "String" )
    return OFTString;
  if ( name == "Date" )
    return OFTDate;
  if ( name == "Time" )
    return OFTTime;
  if ( name == "DateTime" )
    return OFTDateTime;
  Json::Value details;
  details["field"] = spec.name;
  details["type"] = name;
  throw GeoError( ErrorCode::Unsupported, "Unsupported vector field type", details );
}

} // namespace

VectorWriter VectorWriter::create( const std::string &targetPath, const std::string &layerName,
                                   const std::string &geometryTypeName, const std::vector<VectorFieldSpec> &fields,
                                   const Crs &crs, const VectorWriteOptions &options )
{
  if ( targetPath.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "VectorWriter::create: empty target path" );
  if ( layerName.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "VectorWriter::create: empty layer name" );

  const OGRwkbGeometryType geometryType = geometryTypeFromName( geometryTypeName );
  if ( geometryType == wkbUnknown )
  {
    Json::Value details;
    details["geometry_type"] = geometryTypeName;
    throw GeoError( ErrorCode::InvalidArgument, "VectorWriter::create: unknown geometry type", details );
  }

  ensureGdalRegistered();

  if ( atomic_fs::fileExists( targetPath ) && !options.overwrite )
  {
    Json::Value details;
    details["path"] = targetPath;
    details["hint"] = "set overwrite=true to replace an existing output explicitly";
    throw GeoError( ErrorCode::IoError, "VectorWriter::create: target already exists: " + targetPath, details );
  }

  GDALDriverH driver = GDALGetDriverByName( options.driver.c_str() );
  if ( !driver )
  {
    Json::Value details;
    details["driver"] = options.driver;
    throw GeoError( ErrorCode::DriverMissing, "Vector driver not available: " + options.driver, details );
  }
  if ( !GDALGetMetadataItem( driver, GDAL_DCAP_CREATE, nullptr ) )
  {
    Json::Value details;
    details["driver"] = options.driver;
    throw GeoError( ErrorCode::Unsupported, "Driver cannot create datasets: " + options.driver, details );
  }

  std::vector<const char *> creationOptions;
  creationOptions.reserve( options.creationOptions.size() + 1 );
  for ( const std::string &option : options.creationOptions )
    creationOptions.push_back( option.c_str() );
  creationOptions.push_back( nullptr );

  // Reserved (not created) staging name: GDALCreate refuses an existing
  // target, so the O_EXCL-pre-created stagedPathFor empty file would fail
  // the driver before a single feature lands.
  const std::string stagedPath = atomic_fs::reservedStagedPathFor( targetPath );
  QuietCplErrors quiet;
  GDALDatasetH handle = GDALCreate( driver, stagedPath.c_str(), 0, 0, 0, GDT_Unknown,
                                    const_cast<char **>( creationOptions.data() ) );
  if ( !handle )
  {
    atomic_fs::discardStaged( stagedPath );
    const char *lastError = CPLGetLastErrorMsg();
    Json::Value details;
    details["path"] = stagedPath;
    if ( lastError && *lastError )
      details["gdal_error"] = lastError;
    throw GeoError( ErrorCode::WriteFailed, "VectorWriter::create: dataset creation failed for " +
                                                  targetPath + " (staged " + stagedPath + ")",
                    details );
  }

  OGRSpatialReferenceH layerSrs = nullptr;
  OGRSpatialReferenceH srsClone = nullptr;
  if ( crs.isValid() )
  {
    srsClone = static_cast<OGRSpatialReferenceH>( OSRClone( crs.handle() ) );
    layerSrs = srsClone;
  }

  std::vector<const char *> layerCreationOptions;
  if ( !options.layerCreationOptions.empty() )
  {
    layerCreationOptions.push_back( options.layerCreationOptions.c_str() );
    layerCreationOptions.push_back( nullptr );
  }
  else if ( options.driver == "CSV" && geometryType != wkbNone )
  {
    // Without GEOMETRY=AS_WKT the GDAL CSV driver creates a wkbNone table and
    // rejects (or drops) every geometry. Persist coordinates as WKT instead.
    layerCreationOptions.push_back( "GEOMETRY=AS_WKT" );
    layerCreationOptions.push_back( nullptr );
  }

  // From the moment the raw dataset exists until the VectorWriter object
  // below takes ownership, EVERY failure path must close the handle AND
  // discard the staged group — fieldTypeFromName() throws between the old
  // per-site cleanups and leaked both the GDAL handle and the staged file
  // (#2120). One try, one cleanup, no per-site duplication.
  try
  {
    OGRLayerH layer =
      GDALDatasetCreateLayer( handle, layerName.c_str(), layerSrs, geometryType,
                              layerCreationOptions.empty() ? nullptr : layerCreationOptions.data() );
    OSRDestroySpatialReference( srsClone );
    srsClone = nullptr;
    if ( !layer )
      throw GeoError( ErrorCode::WriteFailed, "VectorWriter::create: layer creation failed" );

    for ( const VectorFieldSpec &spec : fields )
    {
      if ( spec.name.empty() )
        throw GeoError( ErrorCode::InvalidArgument, "VectorWriter::create: empty field name" );
      OGRFieldDefnH fieldDefn =
        OGR_Fld_Create( spec.name.c_str(), fieldTypeFromName( spec.typeName, spec ) );
      if ( spec.width > 0 )
        OGR_Fld_SetWidth( fieldDefn, spec.width );
      if ( spec.precision > 0 )
        OGR_Fld_SetPrecision( fieldDefn, spec.precision );
      const OGRFieldType requestedType = OGR_Fld_GetType( fieldDefn );
      const OGRErr error = OGR_L_CreateField( layer, fieldDefn, 0 );
      OGR_Fld_Destroy( fieldDefn );
      if ( error != OGRERR_NONE )
        throw GeoError( ErrorCode::WriteFailed,
                        "VectorWriter::create: field creation failed for " + spec.name );
      OGRFeatureDefnH layerDefn = OGR_L_GetLayerDefn( layer );
      const int createdIndex = layerDefn ? OGR_FD_GetFieldIndex( layerDefn, spec.name.c_str() ) : -1;
      OGRFieldDefnH createdDefn =
        createdIndex >= 0 ? OGR_FD_GetFieldDefn( layerDefn, createdIndex ) : nullptr;
      if ( createdDefn == nullptr || OGR_Fld_GetType( createdDefn ) != requestedType )
      {
        Json::Value details;
        details["field"] = spec.name;
        details["requested_type"] = spec.typeName;
        throw GeoError( ErrorCode::FidelityLoss,
                        "VectorWriter::create: driver did not preserve the requested field type", details );
      }
    }

    // Batch the feature stream in one transaction: drivers with transaction
    // support (GPKG, PG) otherwise autocommit per feature — a 100x penalty on
    // bulk writes. Drivers without transactions (Shapefile, GeoJSON) keep the
    // unbatched path.
    VectorWriter writer;
    writer.mTargetPath = targetPath;
    writer.mStagedPath = stagedPath;
    writer.mTransactionActive = GDALDatasetStartTransaction( handle, FALSE ) == OGRERR_NONE;
    // Finish potentially throwing preparation before transferring ownership.
    // The return move is noexcept; the catch no longer owns this handle.
    writer.mHandle = std::exchange( handle, nullptr );
    writer.mLayer = layer;
    return writer;
  }
  catch ( ... )
  {
    OSRDestroySpatialReference( srsClone );   // null after a successful layer create
    if ( handle )
      GDALClose( handle );
    atomic_fs::discardStaged( stagedPath );
    throw;
  }
}

VectorWriter::~VectorWriter()
{
  if ( !mFinalized )
    cancel();
}

VectorWriter::VectorWriter( VectorWriter &&other ) noexcept
  : mHandle( std::exchange( other.mHandle, nullptr ) )
  , mLayer( std::exchange( other.mLayer, nullptr ) )
  , mTargetPath( std::move( other.mTargetPath ) )
  , mStagedPath( std::move( other.mStagedPath ) )
  , mTransactionActive( other.mTransactionActive )
  , mFinalized( other.mFinalized )
{
  // #850: the open transaction belongs to the GDAL dataset, so it moves WITH
  // the dataset — dropping the flag here made finalize() skip the commit and
  // GDALClose silently roll the whole feature stream back.
  other.mTransactionActive = false;
  other.mFinalized = true;
}

VectorWriter &VectorWriter::operator=( VectorWriter &&other ) noexcept
{
  if ( this != &other )
  {
    if ( !mFinalized )
      cancel();
    mHandle = std::exchange( other.mHandle, nullptr );
    mLayer = std::exchange( other.mLayer, nullptr );
    mTargetPath = std::move( other.mTargetPath );
    mStagedPath = std::move( other.mStagedPath );
    mTransactionActive = std::exchange( other.mTransactionActive, false );
    mFinalized = std::exchange( other.mFinalized, true );
  }
  return *this;
}

void VectorWriter::writeFeature( const Json::Value &attributes, const std::string &geometryWkt )
{
  if ( !mLayer )
    throw GeoError( ErrorCode::InvalidArgument, "writeFeature: writer is closed" );
  if ( !attributes.isNull() && !attributes.isObject() )
    throw GeoError( ErrorCode::InvalidArgument, "writeFeature: attributes must be an object" );

  OGRLayerH layer = layerOf( mLayer );
  OGRFeatureDefnH defn = OGR_L_GetLayerDefn( layer );

  OGRFeatureH feature = OGR_F_Create( defn );
  if ( !feature )
    throw GeoError( ErrorCode::WriteFailed, "writeFeature: feature allocation failed" );
  bool ok = false;
  try
  {
    if ( attributes.isObject() )
    {
      for ( const std::string &key : attributes.getMemberNames() )
      {
        const int index = OGR_F_GetFieldIndex( feature, key.c_str() );
        if ( index < 0 )
        {
          Json::Value details;
          details["field"] = key;
          throw GeoError( ErrorCode::InvalidArgument, "writeFeature: unknown field", details );
        }
        const Json::Value &value = attributes[key];
        if ( value.isNull() )
        {
          OGR_F_SetFieldNull( feature, index );
        }
        else
        {
          const OGRFieldType fieldType =
            OGR_Fld_GetType( OGR_F_GetFieldDefnRef( feature, index ) );
          const auto conversionError = [ & ]( const char *reason ) -> void {
            Json::Value details;
            details["field"] = key;
            details["reason"] = reason;
            throw GeoError( ErrorCode::InvalidArgument,
                            "writeFeature: attribute value does not fit the target field type", details );
          };

          if ( value.isBool() )
          {
            conversionError( "boolean value supplied for a typed OGR field" );
          }
          else if ( value.isIntegral() )
          {
            std::int64_t integer = 0;
            if ( !value.isInt64() )
              conversionError( "unsigned integer exceeds the signed 64-bit OGR range" );
            integer = value.asInt64();
            if ( fieldType == OFTInteger )
            {
              if ( integer < std::numeric_limits<int>::min() || integer > std::numeric_limits<int>::max() )
                conversionError( "integer overflows a 32-bit Integer field" );
              OGR_F_SetFieldInteger( feature, index, static_cast<int>( integer ) );
            }
            else if ( fieldType == OFTInteger64 )
            {
              OGR_F_SetFieldInteger64( feature, index, integer );
            }
            else if ( fieldType == OFTReal )
            {
              // Doubles represent every integer exactly only through 2^53.
              // Refuse the silent precision loss instead of letting the OGR
              // conversion invent nearby integer values.
              constexpr std::int64_t maxExactlyRepresentable = 9007199254740991LL; // 2^53 - 1
              if ( integer < -maxExactlyRepresentable || integer > maxExactlyRepresentable )
                conversionError( "integer loses precision when stored in a Real field" );
              OGR_F_SetFieldDouble( feature, index, static_cast<double>( integer ) );
            }
            else
            {
              conversionError( "numeric value supplied for a non-numeric field" );
            }
          }
          else if ( value.isDouble() )
          {
            const double number = value.asDouble();
            if ( !std::isfinite( number ) )
              conversionError( "NaN or infinity cannot be represented in an OGR field" );
            if ( fieldType == OFTReal )
            {
              OGR_F_SetFieldDouble( feature, index, number );
            }
            else if ( fieldType == OFTInteger || fieldType == OFTInteger64 )
            {
              if ( std::trunc( number ) != number )
                conversionError( "fractional value would be truncated by an integer field" );
              if ( fieldType == OFTInteger )
              {
                if ( number < static_cast<double>( std::numeric_limits<int>::min() ) ||
                     number > static_cast<double>( std::numeric_limits<int>::max() ) )
                  conversionError( "real value overflows a 32-bit Integer field" );
                OGR_F_SetFieldInteger( feature, index, static_cast<int>( number ) );
              }
              else
              {
                // 2^63 is exactly representable as a double and is the
                // exclusive upper bound; -2^63 is representable and valid.
                if ( number < -9223372036854775808.0 || number >= 9223372036854775808.0 )
                  conversionError( "real value overflows a 64-bit Integer field" );
                OGR_F_SetFieldInteger64( feature, index, static_cast<std::int64_t>( number ) );
              }
            }
            else
            {
              conversionError( "numeric value supplied for a non-numeric field" );
            }
          }
          else if ( value.isString() )
          {
            // Date/Time/DateTime fields carry their canonical string form in
            // JSON (the reader's lossless-enough view); parse back into the
            // TYPED OGR field. A string that does not parse is a typed
            // refusal — never a silently-zero date (#2120/#2121 track).
            if ( fieldType == OFTDate || fieldType == OFTTime || fieldType == OFTDateTime )
            {
              OGRField parsed;
              std::memset( &parsed, 0, sizeof( parsed ) );
              if ( OGRParseDate( value.asString().c_str(), &parsed, 0 ) == 0 )
              {
                Json::Value details;
                details["field"] = key;
                details["value_prefix"] = value.asString().substr( 0, 40 );
                throw GeoError( ErrorCode::InvalidArgument,
                                "writeFeature: value does not parse as a date/time", details );
              }
              OGR_F_SetFieldRaw( feature, index, &parsed );
            }
            else if ( fieldType == OFTString )
            {
              OGR_F_SetFieldString( feature, index, value.asString().c_str() );
            }
            else
            {
              conversionError( "string value supplied for a typed non-string field" );
            }
          }
          else
          {
            Json::Value details;
            details["field"] = key;
            throw GeoError( ErrorCode::InvalidArgument, "writeFeature: unsupported attribute value type", details );
          }
        }
      }
    }

    if ( !geometryWkt.empty() )
    {
      OGRGeometryH geometry = nullptr;
      {
        QuietCplErrors quiet;
        char *wktMutable = const_cast<char *>( geometryWkt.c_str() );
        if ( OGR_G_CreateFromWkt( &wktMutable, nullptr, &geometry ) != OGRERR_NONE || !geometry )
        {
          Json::Value details;
          details["wkt_prefix"] = geometryWkt.substr( 0, 80 );
          throw GeoError( ErrorCode::InvalidArgument, "writeFeature: invalid geometry WKT", details );
        }
      }
      // OGR_F_SetGeometryDirectly consumes and destroys the geometry even on
      // failure, so destroying it again in the error branch double-frees.
      // Use copying OGR_F_SetGeometry and release our handle exactly once.
      const OGRErr error = OGR_F_SetGeometry( feature, geometry );
      OGR_G_DestroyGeometry( geometry );
      if ( error != OGRERR_NONE )
      {
        throw GeoError( ErrorCode::WriteFailed, "writeFeature: geometry attach failed" );
      }
    }

    {
      QuietCplErrors quiet;
      ok = OGR_L_CreateFeature( layer, feature ) == OGRERR_NONE;
    }
    if ( !ok )
    {
      const char *lastError = CPLGetLastErrorMsg();
      Json::Value details;
      if ( lastError && *lastError )
        details["gdal_error"] = lastError;
      throw GeoError( ErrorCode::WriteFailed, "writeFeature: driver rejected the feature", details );
    }
  }
  catch ( ... )
  {
    OGR_F_Destroy( feature );
    throw;
  }
  OGR_F_Destroy( feature );
}

void VectorWriter::writeFeatures( const std::vector<FeatureInput> &features )
{
  for ( std::size_t i = 0; i < features.size(); ++i )
  {
    try
    {
      writeFeature( features[i].attributes, features[i].geometryWkt );
    }
    catch ( GeoError &error )
    {
      Json::Value details = error.details();
      if ( details.isNull() || !details.isObject() )
        details = Json::Value( Json::objectValue );
      details["feature_index"] = static_cast<Json::UInt64>( i );
      details["batch_size"] = static_cast<Json::UInt64>( features.size() );
      throw GeoError( error.code(), error.what(), details );
    }
  }
}

void VectorWriter::cancel()
{
  if ( mHandle )
  {
    GDALDatasetH dataset = datasetOf( mHandle );
    {
      // Roll back explicitly and keep the whole teardown quiet: after a
      // rollback GDAL's deferred bookkeeping (e.g. GPKG feature-count
      // triggers) legitimately references rolled-back tables — the staged
      // file is discarded either way, so CPL complaints here are noise.
      QuietCplErrors quiet;
      if ( mTransactionActive )
      {
        GDALDatasetRollbackTransaction( dataset );
        mTransactionActive = false;
      }
      GDALClose( dataset );
    }
    mHandle = nullptr;
    mLayer = nullptr;
  }
  if ( !mStagedPath.empty() )
  {
    atomic_fs::discardStaged( mStagedPath );
    mStagedPath.clear();
  }
  mTransactionActive = false;
  mFinalized = true;
}

void VectorWriter::finalize()
{
  if ( mFinalized )
    throw GeoError( ErrorCode::InvalidArgument, "finalize: writer already closed" );
  if ( !mHandle )
    throw GeoError( ErrorCode::InvalidArgument, "finalize: writer is closed" );

  GDALDatasetH dataset = datasetOf( mHandle );
  if ( mTransactionActive )
  {
    QuietCplErrors quiet;
    if ( GDALDatasetCommitTransaction( dataset ) != OGRERR_NONE )
    {
      // A failed commit leaves the transaction open — roll back explicitly
      // instead of trusting GDALClose's implicit behavior.
      GDALDatasetRollbackTransaction( dataset );
      mTransactionActive = false;
      GDALClose( dataset );
      mHandle = nullptr;
      mLayer = nullptr;
      atomic_fs::discardStaged( mStagedPath );
      throw GeoError( ErrorCode::WriteFailed, "finalize: transaction commit failed; output discarded" );
    }
    mTransactionActive = false;
  }
  if ( GDALFlushCache( dataset ) != CE_None )
  {
    GDALClose( dataset );
    mHandle = nullptr;
    mLayer = nullptr;
    atomic_fs::discardStaged( mStagedPath );
    throw GeoError( ErrorCode::WriteFailed, "finalize: flush failed; output discarded" );
  }
  // Sync the feature count / close any transactional buffering before fsync.
  OGR_L_SyncToDisk( layerOf( mLayer ) );
  GDALClose( dataset );
  mHandle = nullptr;
  mLayer = nullptr;

  try
  {
    atomic_fs::fsyncFile( mStagedPath );

    {
      QuietCplErrors quiet;
      GDALDatasetH probe = GDALOpenEx( mStagedPath.c_str(), GDAL_OF_READONLY | GDAL_OF_VECTOR, nullptr, nullptr, nullptr );
      if ( !probe )
        throw GeoError( ErrorCode::WriteFailed, "finalize: staged output failed validation (unreadable)" );
      GDALClose( probe );
    }

    atomic_fs::publishStagedGroup( mStagedPath, mTargetPath );
    mStagedPath.clear();
    mFinalized = true;
  }
  catch ( ... )
  {
    atomic_fs::discardStaged( mStagedPath );
    throw;
  }
}

} // namespace sicnu::geo
