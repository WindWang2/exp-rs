// src/processing/framework/algorithm_preflight.cpp
#include "platform/portable.h"
#include "algorithm_preflight.h"

#include "atomic_algorithm_registry.h"
#include "platform/radiometric_vocabulary.h"
#include "data/raster_grid_compat.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "operators/framework/resource_estimation.h"
#include "runtime/chunk/memory_planner.h"
#include "schema_validator.h"
#include "qgsdatasourceresolver.h"

#include <cpl_error.h>
#include <gdal.h>

#include <QString>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>

namespace sicnu::processing {

namespace {

std::string paramPathValue( const Json::Value &value )
{
  if ( value.isString() )
    return value.asString();
  if ( value.isObject() )
  {
    for ( const char *key : { "path", "source", "uri" } )
      if ( value.isMember( key ) && value[key].isString() )
        return value[key].asString();
  }
  return {};
}

/// Records the extended per-dataset contract facts (#6): GDAL type name,
/// declared nodata presence, dataset numeric scale, and GDAL scale/offset.
/// Reporting only — no gating is derived from these keys yet.
void extendProbeWithContractFacts( Json::Value &info, int bandCount,
                                   GDALDatasetH handle )
{
  if ( !handle || bandCount < 1 )
    return;
  bool anyNoData = false;
  bool scaleOffsetApplied = false;
  for ( int b = 1; b <= bandCount; ++b )
  {
    GDALRasterBandH band = GDALGetRasterBand( handle, b );
    if ( !band )
      continue;
    int hasNd = 0;
    GDALGetRasterNoDataValue( band, &hasNd );
    anyNoData = anyNoData || hasNd != 0;
    int hasScale = 0;
    int hasOffset = 0;
    const double scale = GDALGetRasterScale( band, &hasScale );
    const double offset = GDALGetRasterOffset( band, &hasOffset );
    if ( ( hasScale && scale != 1.0 ) || ( hasOffset && offset != 0.0 ) )
    {
      if ( !scaleOffsetApplied )
      {
        Json::Value so( Json::objectValue );
        so["band"] = b;
        so["scale"] = scale;
        so["offset"] = offset;
        info["scaleOffset"] = so;
      }
      scaleOffsetApplied = true;
    }
  }
  info["noDataDeclared"] = anyNoData;
  info["scaleOffsetApplied"] = scaleOffsetApplied;

  // Importer-stamped numeric scale (#680): stored_pixel / scale = physical value.
  if ( const char *scaleMeta = GDALGetMetadataItem( handle, "SICNU_NUMERIC_SCALE", nullptr ) )
  {
    bool ok = false;
    const double v = QString::fromUtf8( scaleMeta ).toDouble( &ok );
    if ( ok && std::isfinite( v ) && v > 0.0 )
      info["numericScale"] = v;
  }
}

/// Lightweight GDAL probe of a raster file. Returns an object with size/bands/
/// dtype/crs/radiometric-state; empty object when the file cannot be opened.
/// For non-local sources (VSI / OGR connection / remote URI) the filesystem
/// existence check is skipped and GDALOpenEx is used as the source of truth.
Json::Value probeRasterDataset( const std::string &path )
{
  Json::Value info( Json::objectValue );
  info["path"] = path;

  const QString qpath = QString::fromStdString( path );
  // file:// sources are checked and opened through their local mapping (#1467).
  const QString qlocalPath = QgsDataSourceResolver::localPath( qpath );
  const bool requiresLocal = QgsDataSourceResolver::requiresLocalExistenceCheck( qpath );

  if ( requiresLocal )
  {
    std::error_code ec;
    const bool exists = std::filesystem::exists( sicnu::portable::pathFromUtf8( qlocalPath.toStdString() ), ec ) && !ec;
    info["exists"] = exists;
    if ( !exists )
      return info;

    GdalDatasetWrapper ds;
    info["open_attempted"] = true;
    if ( !ds.open( qlocalPath ) )
    {
      // The file EXISTS but is unreadable/corrupt: still a hard blocker.
      // Leaving only openError here made the blocker loop (which keyed on
      // exists=false) report a valid preflight for unreadable evidence.
      info["openError"] = ds.lastError().toStdString();
      return info;
    }

    info["width"] = ds.width();
    info["height"] = ds.height();
    info["bandCount"] = ds.bandCount();
    if ( ds.bandCount() >= 1 )
    {
      const int dtype = ds.bandDataType( 1 );
      info["dataType"] = gdalBytesPerSample( dtype ) > 0
                           ? ( gdalBytesPerSample( dtype ) * 8 )
                           : 0; // bit depth (existing key, kept stable)
      // GDAL type name ("Byte", "UInt16", "Int16", "Float32", ...): the bit
      // depth alone cannot distinguish e.g. UInt16 from Int16 (#6).
      if ( const char *typeName = GDALGetDataTypeName( static_cast<GDALDataType>( dtype ) ) )
        info["dtype"] = typeName;
    }
    info["crs"] = ds.projection().toStdString();

    // R10-A/PR-4: record the geotransform so the same-grid compatibility
    // pass can compare resolution/origin with the runtime gate's semantics.
    // (GdalDatasetWrapper exposes no hasGeoTransform(); the raw GDAL call on
    // its dataset() handle is the wrapper's own pattern.)
    if ( void *h = ds.dataset() )
    {
      double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 };
      if ( GDALGetGeoTransform( static_cast<GDALDatasetH>( h ), gt ) == CE_None )
      {
        info["hasGeoTransform"] = true;
        Json::Value gtJson( Json::arrayValue );
        for ( const double coefficient : gt )
          gtJson.append( coefficient );
        info["geoTransform"] = gtJson;
      }
      else
      {
        info["hasGeoTransform"] = false;
      }
    }
    else
    {
      info["hasGeoTransform"] = false;
    }

    // Dataset-level radiometric state metadata (importers write this).
    if ( void *h = ds.dataset() )
    {
      GDALDatasetH handle = static_cast<GDALDatasetH>( h );
      if ( const char *rs = GDALGetMetadataItem( handle, "SICNU_RADIOMETRIC_STATE", nullptr ) )
      {
        info["radiometricState"] = rs;
      }
      extendProbeWithContractFacts( info, ds.bandCount(), handle );
    }
    return info;
  }

  // Non-local (VSI / connection string / remote URI): probe via GDAL directly.
  // ensureGdalInit() (not a bare GDALAllRegister): preflight runs on JobEngine
  // runner threads, so registration must go through the process-wide
  // call_once that also caps OpenCV's nested parallelism (#692).
  ensureGdalInit();
  CPLErrorReset();
  GDALDatasetH hDS = GDALOpenEx( path.c_str(),
                                 GDAL_OF_RASTER | GDAL_OF_READONLY | GDAL_OF_VERBOSE_ERROR,
                                 nullptr, nullptr, nullptr );
  if ( !hDS )
  {
    info["exists"] = false;
    info["open_attempted"] = true;
    const char *msg = CPLGetLastErrorMsg();
    if ( msg && msg[0] )
      info["openError"] = msg;
    CPLErrorReset();
    return info;
  }

  info["exists"] = true;
  info["open_attempted"] = true;
  info["width"] = GDALGetRasterXSize( hDS );
  info["height"] = GDALGetRasterYSize( hDS );
  info["bandCount"] = GDALGetRasterCount( hDS );
  if ( GDALGetRasterCount( hDS ) >= 1 )
  {
    GDALRasterBandH band = GDALGetRasterBand( hDS, 1 );
    if ( band )
    {
      const GDALDataType dt = GDALGetRasterDataType( band );
      const int bytes = GDALGetDataTypeSizeBytes( dt );
      info["dataType"] = bytes > 0 ? bytes * 8 : 0;
      if ( const char *typeName = GDALGetDataTypeName( dt ) )
        info["dtype"] = typeName;
    }
  }
  if ( const char *proj = GDALGetProjectionRef( hDS ) )
    info["crs"] = proj;
  else
    info["crs"] = "";
  // R10-A/PR-4: geotransform facts for the same-grid compatibility pass
  // (non-local branch — see the local branch above).
  {
    double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 };
    info["hasGeoTransform"] = GDALGetGeoTransform( hDS, gt ) == CE_None;
    if ( info["hasGeoTransform"].asBool() )
    {
      Json::Value gtJson( Json::arrayValue );
      for ( const double coefficient : gt )
        gtJson.append( coefficient );
      info["geoTransform"] = gtJson;
    }
  }
  if ( const char *rs = GDALGetMetadataItem( hDS, "SICNU_RADIOMETRIC_STATE", nullptr ) )
    info["radiometricState"] = rs;
  extendProbeWithContractFacts( info, GDALGetRasterCount( hDS ), hDS );

  GDALClose( hDS );
  CPLErrorReset();
  return info;
}

/// Records a warning/blocker with a stable code.
void addIssue( Json::Value &issues, const std::string &code, const std::string &message )
{
  Json::Value item( Json::objectValue );
  item["code"] = code;
  item["message"] = message;
  issues.append( item );
}

/// Relative scalar equality with the runtime gate's tolerance
/// (raster_grid_compat.cpp sameScalar/kGridTolerance) — R10-A/PR-4 mirrors
/// it so preflight never disagrees with compareGrids on borderline values.
bool sameGridScalar( double a, double b )
{
  const double scale = std::max( { std::abs( a ), std::abs( b ), 1.0 } );
  return std::abs( a - b ) <= 1e-9 * scale;
}

/// Reads a probe's recorded geotransform; false when the probe carries none
/// (unopened dataset, or a raster without georeferencing).
bool probeGeoTransform( const Json::Value &info, double ( &gt )[6] )
{
  if ( !info.isMember( "geoTransform" ) || !info["geoTransform"].isArray()
       || info["geoTransform"].size() != 6 )
    return false;
  for ( int i = 0; i < 6; ++i )
    gt[i] = info["geoTransform"][static_cast<Json::ArrayIndex>( i )].asDouble();
  return true;
}

} // namespace

Json::Value preflightAlgorithm( const std::string &algorithmId, const Json::Value &params )
{
  const auto adapter = AtomicAlgorithmRegistry::instance().findAdapter( algorithmId );
  if ( !adapter )
  {
    Json::Value result( Json::objectValue );
    result["algorithmId"] = algorithmId;
    result["valid"] = false;
    Json::Value blockers( Json::arrayValue );
    addIssue( blockers, "algorithm_not_registered", "Algorithm not registered: " + algorithmId );
    result["blockers"] = blockers;
    return result;
  }
  return preflightAdapter( *adapter, params );
}

Json::Value preflightAdapter( const AtomicAlgorithmAdapter &adapter, const Json::Value &params )
{
  Json::Value result( Json::objectValue );
  result["algorithmId"] = adapter.algorithmId();

  const AlgorithmDescriptor desc = adapter.descriptor();

  // --- 1. Schema validation (shared validator, no filesystem access) -------
  const ParameterValidationResult validation =
    validateParameters( params, desc, UnknownParameterPolicy::Warn );
  result["schemaValidation"] = validation.toJson();

  // --- 2. Parameter normalization / missing / unknown ----------------------
  Json::Value paramReport( Json::objectValue );
  Json::Value missingArr( Json::arrayValue );
  Json::Value unknownArr( Json::arrayValue );
  for ( const auto &port : desc.inputs )
  {
    if ( port.required && !params.isMember( port.name ) )
      missingArr.append( port.name );
  }
  for ( const auto &member : params.getMemberNames() )
  {
    bool declared = false;
    for ( const auto &port : desc.inputs )
      if ( port.name == member ) { declared = true; break; }
    if ( !declared )
      unknownArr.append( member );
  }
  paramReport["missing"] = missingArr;
  paramReport["unknown"] = unknownArr;
  result["parameters"] = paramReport;

  // --- 3. Dataset probes for raster/vector inputs --------------------------
  Json::Value datasets( Json::objectValue );
  std::vector<std::pair<std::string, Json::Value>> probedRasters; // name, info
  for ( const auto &port : desc.inputs )
  {
    // Output destinations (SicnuFileRole == "output") are paths to write, not
    // input datasets to open (PortDescriptor::fileRole contract). They stay in
    // desc.inputs so parameter presence/type validation still covers them.
    if ( port.fileRole == "output" )
      continue;
    if ( port.type != DataType::Raster && port.type != DataType::Vector )
      continue;
    if ( !params.isMember( port.name ) )
      continue;
    const std::string path = paramPathValue( params[port.name] );
    if ( path.empty() )
      continue;
    if ( port.type == DataType::Raster )
    {
      const Json::Value info = probeRasterDataset( path );
      datasets[port.name] = info;
      if ( info.isMember( "width" ) )
        probedRasters.emplace_back( port.name, info );
    }
    else
    {
      Json::Value info( Json::objectValue );
      info["path"] = path;
      const QString qpath = QString::fromStdString( path );
      if ( QgsDataSourceResolver::requiresLocalExistenceCheck( qpath ) )
      {
        const QString localPath = QgsDataSourceResolver::localPath( qpath );
        std::error_code ec;
        info["exists"] =
          std::filesystem::exists( sicnu::portable::pathFromUtf8( localPath.toStdString() ), ec ) && !ec;
        if ( info["exists"].asBool() )
        {
          // Filesystem existence is not evidence: probe the vector source
          // once (the local branch used to skip GDALOpenEx entirely, so a
          // corrupt/unreadable layer passed preflight).
          ensureGdalInit();
          CPLErrorReset();
          info["open_attempted"] = true;
          GDALDatasetH hDS = GDALOpenEx( localPath.toUtf8().constData(),
                                         GDAL_OF_VECTOR | GDAL_OF_READONLY
                                           | GDAL_OF_VERBOSE_ERROR,
                                         nullptr, nullptr, nullptr );
          if ( hDS )
          {
            GDALClose( hDS );
          }
          else
          {
            const char *msg = CPLGetLastErrorMsg();
            if ( msg && msg[0] )
              info["openError"] = msg;
          }
          CPLErrorReset();
        }
      }
      else
      {
        // Same init contract as the raster probe above: the one-shot
        // ensureGdalInit() instead of a bare GDALAllRegister() (#692).
        ensureGdalInit();
        CPLErrorReset();
        GDALDatasetH hDS = GDALOpenEx( path.c_str(),
                                       GDAL_OF_VECTOR | GDAL_OF_READONLY | GDAL_OF_VERBOSE_ERROR,
                                       nullptr, nullptr, nullptr );
        if ( hDS )
        {
          info["exists"] = true;
          info["open_attempted"] = true;
          GDALClose( hDS );
          CPLErrorReset();
        }
        else
        {
          info["exists"] = false;
          info["open_attempted"] = true;
          const char *msg = CPLGetLastErrorMsg();
          if ( msg && msg[0] )
            info["openError"] = msg;
          CPLErrorReset();
        }
      }
      datasets[port.name] = info;
    }
  }
  result["datasets"] = datasets;

  // --- 4. Compatibility checks ---------------------------------------------
  Json::Value compat( Json::objectValue );
  compat["ok"] = true;
  Json::Value compatIssues( Json::arrayValue );

  // Same-grid / CRS consistency across raster inputs (same-grid operators).
  bool sameGridRequested = false;
  for ( const auto &port : desc.inputs )
  {
    if ( port.fileRole == "output" )
      continue;
    if ( port.rsContract.isObject() && port.rsContract.isMember( "gridRelation" )
         && port.rsContract["gridRelation"].isString()
         && port.rsContract["gridRelation"].asString() == "same-grid" )
    {
      sameGridRequested = true;
      break;
    }
  }
  if ( sameGridRequested && probedRasters.size() >= 2 )
  {
    const auto &first = probedRasters.front().second;
    for ( std::size_t i = 1; i < probedRasters.size(); ++i )
    {
      const auto &other = probedRasters[i].second;
      if ( first.isMember( "width" ) && other.isMember( "width" )
           && ( first["width"].asInt() != other["width"].asInt()
                || first["height"].asInt() != other["height"].asInt() ) )
      {
        addIssue( compatIssues, "grid_mismatch",
                  "Raster inputs '" + probedRasters.front().first + "' and '"
                  + probedRasters[i].first + "' have different dimensions; the "
                  "algorithm requires a same-grid relation." );
      }
      const std::string crsA = first["crs"].asString();
      const std::string crsB = other["crs"].asString();
      // R10-A/PR-4: semantic CRS equality (OSRIsSame through the shared
      // data-side service) — a raw WKT string compare flagged dialect
      // differences (ESRI vs OGC encodings of one CRS) that the runtime
      // gate accepts, telling the agent "not runnable" for runnable inputs.
      if ( !crsA.empty() && !crsB.empty()
           && !sicnu::data::isSameCrs( QString::fromStdString( crsA ),
                                       QString::fromStdString( crsB ) ) )
      {
        addIssue( compatIssues, "crs_mismatch",
                  "Raster inputs '" + probedRasters.front().first + "' and '"
                  + probedRasters[i].first + "' have different CRS (" + crsA
                  + " vs " + crsB + ")." );
      }
      // EN-05-F02 (a): exactly one side unreferenced is a BLOCKING refusal
      // in the runtime gate (compareGrids grid.missing_crs) — preflight used
      // to stay silent here and the agent paid for a refused run. Flagged
      // only when both probes recorded their CRS facts (absent facts never
      // fabricate issues).
      if ( first.isMember( "crs" ) && other.isMember( "crs" )
           && ( crsA.find_first_not_of( " \t\r\n" ) == std::string::npos )
               != ( crsB.find_first_not_of( " \t\r\n" ) == std::string::npos ) )
      {
        addIssue( compatIssues, "missing_crs",
                  "Raster inputs '" + probedRasters.front().first + "' and '"
                  + probedRasters[i].first
                  + ": exactly one side carries no CRS; the runtime gate "
                    "refuses the comparison (assign a CRS first)." );
      }
      // R10-A/PR-4: resolution/origin drift used to be invisible here (only
      // width/height were compared) while the runtime gate blocks it — the
      // agent got valid=true and paid for a refused run. Mirror the runtime
      // tolerances (compareGrids: relative 1e-9 pixel-size equality,
      // 1e-6-pixel origin snap). Compared only when BOTH probes recorded a
      // geotransform: absent facts never fabricate issues (fail-closed
      // without false positives). EN-05-F02 (b)(c)(d): the mirror covers the
      // WHOLE runtime refusal ladder in its order — axis orientation,
      // rotation terms, pixel size, origin lattice, and (same lattice, whole
      // pixel shift) footprint equality.
      double gtA[6], gtB[6];
      if ( probeGeoTransform( first, gtA ) && probeGeoTransform( other, gtB ) )
      {
        // (b) opposite axis orientation (north-up vs south-up/mirrored) —
        // the runtime's AxisOrientationMismatch; pixel-size magnitude
        // equality below is meaningless across a flip.
        if ( gtA[1] * gtB[1] <= 0.0 || gtA[5] * gtB[5] <= 0.0 )
        {
          addIssue( compatIssues, "axis_orientation_mismatch",
                    "Raster inputs '" + probedRasters.front().first + "' and '"
                    + probedRasters[i].first
                    + "' have opposite axis orientation (north-up vs south-up "
                      "or mirrored); rectify them onto a common grid before "
                      "running." );
        }
        // (c) rotation terms — the runtime's RotationMismatch.
        else if ( gtA[2] != 0.0 || gtA[4] != 0.0 || gtB[2] != 0.0
                  || gtB[4] != 0.0 )
        {
          addIssue( compatIssues, "rotation_mismatch",
                    "Raster inputs '" + probedRasters.front().first + "' and '"
                    + probedRasters[i].first
                    + "' carry rotation terms; rectify/orthorectify them "
                      "onto a common grid before running." );
        }
        else
        {
          const double psxA = std::abs( gtA[1] ), psyA = std::abs( gtA[5] );
          const double psxB = std::abs( gtB[1] ), psyB = std::abs( gtB[5] );
          if ( !sameGridScalar( psxA, psxB ) || !sameGridScalar( psyA, psyB ) )
          {
            addIssue( compatIssues, "pixel_size_mismatch",
                      "Raster inputs '" + probedRasters.front().first + "' and '"
                      + probedRasters[i].first + "' use different pixel grids ("
                      + std::to_string( psxA ) + " x " + std::to_string( psyA )
                      + " vs " + std::to_string( psxB ) + " x " + std::to_string( psyB )
                      + "); resample them onto a common grid before running." );
          }
          else if ( psxA > 0.0 && psyA > 0.0 )
          {
            // Same lattice: origins must land on the same pixel corners; a
            // sub-pixel offset shifts every pixel's footprint (runtime
            // OriginMisalignment semantics).
            const double dxPx = ( gtB[0] - gtA[0] ) / psxA;
            const double dyPx = ( gtB[3] - gtA[3] ) / psyA;
            if ( std::abs( dxPx - std::round( dxPx ) ) > 1e-6
                 || std::abs( dyPx - std::round( dyPx ) ) > 1e-6 )
            {
              addIssue( compatIssues, "origin_misalignment",
                        "Raster inputs '" + probedRasters.front().first + "' and '"
                        + probedRasters[i].first + "' have sub-pixel offset origins ("
                        + std::to_string( dxPx ) + ", " + std::to_string( dyPx )
                        + " pixels); align both rasters to a common grid before running." );
            }
            else
            {
              // (d) same lattice, whole-pixel shift: pixel correspondence
              // still requires IDENTICAL footprints — exact mirror of
              // runtime RasterGrid::extent() + sameExtent() + extentsOverlap()
              // (src/data/raster_grid_compat.cpp): each side's own four-corner
              // min/max bounds, tolerance scale over all 8 bounds (relative
              // 1e-9), and 2-D overlap verdict.
              const auto extentBounds = []( const Json::Value &info, const double gt[6],
                                            double &minX, double &maxX,
                                            double &minY, double &maxY ) {
                if ( !info.isMember( "width" ) || !info.isMember( "height" ) )
                  return false;
                const int w = info["width"].asInt();
                const int h = info["height"].asInt();
                if ( w <= 0 || h <= 0 )
                  return false;
                const double x0 = gt[0], y0 = gt[3];
                const double xs[4] = { x0, x0 + w * gt[1], x0 + h * gt[2],
                                       x0 + w * gt[1] + h * gt[2] };
                const double ys[4] = { y0, y0 + w * gt[4], y0 + h * gt[5],
                                       y0 + w * gt[4] + h * gt[5] };
                minX = maxX = xs[0];
                minY = maxY = ys[0];
                for ( int k = 1; k < 4; ++k )
                {
                  minX = std::min( minX, xs[k] );
                  maxX = std::max( maxX, xs[k] );
                  minY = std::min( minY, ys[k] );
                  maxY = std::max( maxY, ys[k] );
                }
                return true;
              };
              double aMinX = 0, aMaxX = 0, aMinY = 0, aMaxY = 0;
              double bMinX = 0, bMaxX = 0, bMinY = 0, bMaxY = 0;
              if ( extentBounds( first, gtA, aMinX, aMaxX, aMinY, aMaxY )
                   && extentBounds( other, gtB, bMinX, bMaxX, bMinY, bMaxY ) )
              {
                const double extentScale = std::max(
                  { std::abs( aMinX ), std::abs( aMaxX ), std::abs( bMinX ), std::abs( bMaxX ),
                    std::abs( aMinY ), std::abs( aMaxY ), std::abs( bMinY ), std::abs( bMaxY ),
                    1.0 } );
                const double extentTolerance = 1e-9 * extentScale;
                const bool sameFootprint =
                  std::abs( aMinX - bMinX ) <= extentTolerance
                  && std::abs( aMaxX - bMaxX ) <= extentTolerance
                  && std::abs( aMinY - bMinY ) <= extentTolerance
                  && std::abs( aMaxY - bMaxY ) <= extentTolerance;
                if ( !sameFootprint )
                {
                  const bool overlaps =
                    aMaxX > bMinX && bMaxX > aMinX && aMaxY > bMinY && bMaxY > aMinY;
                  addIssue( compatIssues, "extent_mismatch",
                            std::string( "Raster inputs '" )
                              + probedRasters.front().first + "' and '"
                              + probedRasters[i].first
                              + "' sit on the same lattice but cover different "
                                "footprints ("
                              + ( overlaps ? "overlapping" : "disjoint" )
                              + "); align both rasters to a common extent "
                                "before running." );
                }
              }
            }
          }
        }
      }
    }
  }

  // Band-count contract (x-rs-contract bands.min).
  for ( const auto &port : desc.inputs )
  {
    if ( port.fileRole == "output" || !port.rsContract.isObject() || !params.isMember( port.name ) )
      continue;
    const auto &contract = port.rsContract;
    if ( !contract.isMember( "bands" ) || !contract["bands"].isObject() )
      continue;
    if ( contract["bands"].isMember( "min" ) && contract["bands"]["min"].isInt() )
    {
      const Json::Value &info = datasets[port.name];
      if ( info.isMember( "bandCount" )
           && info["bandCount"].asInt() < contract["bands"]["min"].asInt() )
      {
        addIssue( compatIssues, "band_count_mismatch",
                  "Input '" + port.name + "' has " + std::to_string( info["bandCount"].asInt() )
                  + " bands but the algorithm requires at least "
                  + std::to_string( contract["bands"]["min"].asInt() ) + "." );
      }
    }
  }

  // Radiometric-state contract (x-rs-contract radiometricState[]) — fail-closed.
  // Also unconditionally block NonRadiometricVisual products (e.g. Brovey fusion)
  // from entering quantitative spectral/radiometric operators.
  auto isQuantitativeRadiometricOp = []( const std::string &id ) -> bool {
    static const char *const kQuantitativeOps[] = {
      "rs:spectral_index",
      "rs:spectral_indices",
      "rs:ndvi",
      "rs:band_math",
      "rs:radiometric_calibration",
      "rs:atmospheric_correction",
      "rs:spectral_unmixing",
      "rs:rx_anomaly",
      "rs:local_rx",
      "rs:local_rx_anomaly",
      "rs:sam_classify",
      "rs:endmember_extraction",
      "rs:endmember_analysis",
      "rs:brdf_normalization",
      "rs:topographic_correction",
      "rs:continuum_removal",
    };
    for ( const char *op : kQuantitativeOps )
      if ( id == op )
        return true;
    return false;
  };

  Json::Value radiometricWarnings( Json::arrayValue );
  const bool quantitativeOp = isQuantitativeRadiometricOp( desc.id );
  for ( const auto &port : desc.inputs )
  {
    if ( !params.isMember( port.name ) || !datasets.isMember( port.name ) )
      continue;
    const Json::Value &info = datasets[port.name];
    if ( info.isMember( "exists" ) && !info["exists"].asBool() )
      continue;

    const bool hasContractList =
      port.rsContract.isObject() &&
      port.rsContract.isMember( "radiometricState" ) &&
      port.rsContract["radiometricState"].isArray() &&
      !port.rsContract["radiometricState"].empty();

    const bool hasState =
      info.isMember( "radiometricState" ) &&
      info["radiometricState"].isString() &&
      !info["radiometricState"].asString().empty();

    if ( hasContractList && !hasState )
    {
      std::string allowedList;
      for ( const auto &allowed : port.rsContract["radiometricState"] )
      {
        if ( allowed.isString() )
        {
          if ( !allowedList.empty() )
            allowedList += ", ";
          allowedList += allowed.asString();
        }
      }
      addIssue( radiometricWarnings, "radiometric_state_missing",
                "Input '" + port.name + "' carries no SICNU_RADIOMETRIC_STATE metadata; "
                "this algorithm expects one of [" + allowedList
                + "]. Run radiometric calibration or stamp the physical unit to guarantee "
                  "physical comparability." );
      continue;
    }

    if ( !hasState )
      continue;

    const std::string state = info["radiometricState"].asString();
    const QString qState = QString::fromStdString( state );
    exp_radiometric::RadiometricUnit parsedUnit = exp_radiometric::RadiometricUnit::DigitalNumber;
    const bool knownUnit = exp_radiometric::vocabulary::lookup( qState, &parsedUnit );
    const bool isVisualOnly =
      knownUnit && parsedUnit == exp_radiometric::RadiometricUnit::NonRadiometricVisual;

    if ( hasContractList )
    {
      bool accepted = false;
      for ( const auto &allowed : port.rsContract["radiometricState"] )
      {
        if ( allowed.isString() &&
             exp_radiometric::vocabulary::tokensEquivalent(
               QString::fromStdString( allowed.asString() ), qState ) )
        {
          accepted = true;
          break;
        }
      }
      if ( !accepted )
      {
        std::string msg = "Input '" + port.name + "' carries radiometric state '" + state
                          + "' which is not accepted by this algorithm.";
        if ( isVisualOnly )
          msg += " Non-radiometric visual products (e.g. Brovey fusion) cannot feed quantitative "
                 "algorithms; use calibrated reflectance or Gram-Schmidt/PCA fusion.";
        addIssue( compatIssues, "radiometric_state_mismatch", msg );
      }
    }
    else if ( quantitativeOp && isVisualOnly )
    {
      addIssue( compatIssues, "radiometric_state_mismatch",
                "Input '" + port.name + "' carries radiometric state '" + state
                + "' (visual-only product, e.g. Brovey fusion) and cannot feed quantitative "
                  "operator '" + desc.id
                + "'. Use calibrated reflectance or Gram-Schmidt/PCA fusion instead." );
    }
  }

  // File existence / open blockers. Non-local sources that were probed via
  // GDALOpenEx and failed produce gdal_open_failed; local files keep
  // input_not_found. The open_attempted flag distinguishes the two.
  for ( auto it = datasets.begin(); it != datasets.end(); ++it )
  {
    const Json::Value &info = *it;
    // An OPEN FAILURE is a blocker whether or not the path exists: a local
    // file that exists but GDAL cannot read (corrupt/truncated/permission)
    // is unreadable evidence, not a valid input.
    const bool openFailed = info.isMember( "openError" ) && info["openError"].isString()
                            && !info["openError"].asString().empty();
    if ( openFailed )
    {
      addIssue( compatIssues, "gdal_open_failed",
                "GDAL/OGR could not open datasource: " + info["path"].asString() + " ("
                  + info["openError"].asString() + ")" );
      continue;
    }
    if ( info.isMember( "exists" ) && !info["exists"].asBool() )
    {
      const bool isGdalProbe = info.isMember( "open_attempted" ) && info["open_attempted"].asBool();
      if ( isGdalProbe )
      {
        addIssue( compatIssues, "gdal_open_failed",
                  "GDAL/OGR could not open datasource: " + info["path"].asString() );
      }
      else
      {
        addIssue( compatIssues, "input_not_found",
                  "Input file does not exist: " + info["path"].asString() );
      }
    }
  }

  compat["issues"] = compatIssues;
  compat["ok"] = compatIssues.empty();
  result["compatibility"] = compat;

  // --- 5. Resource estimate (dynamic preferred, static fallback) -----------
  Json::Value estimate = adapter.estimateExecution( params );
  if ( estimate.isObject() )
  {
    if ( !estimate.empty() )
    {
      if ( !estimate.isMember( "basis" ) )
        estimate["basis"] = "static";
      result["resources"] = estimate;
    }
    else
    {
      Json::Value unknown( Json::objectValue );
      unknown["basis"] = "unknown";
      unknown["estimatedRamBytes"] = 0;
      result["resources"] = unknown;
    }
  }

  // --- 5b. Tile working-set plan (LSEE 10.0, ADR 0148 §3) -------------------
  // For streaming-family operators over a probed raster, refine the estimate
  // with the runtime memory planner: the planner widens the per-tile working
  // set by the declared halo and reports the peak in-RAM stream footprint
  // (advisory here — the gate stays in TaskCenter admission; the plan's
  // actionable reason is what a refusal would carry).
  const Json::Value &agentExec = desc.agentMetadata.execution;
  const std::string &memoryPolicy = desc.agentMetadata.memoryPolicy;
  const bool streamingFamily =
    memoryPolicy.empty() || memoryPolicy == "streaming"
    || memoryPolicy == "multipass_streaming"
    || memoryPolicy == "global_reduction_streaming"
    || memoryPolicy == "external_memory_streaming";
  if ( streamingFamily && !probedRasters.empty() && agentExec.isObject() )
  {
    const Json::Value &firstRaster = probedRasters.front().second;
    if ( firstRaster.isMember( "width" ) && firstRaster.isMember( "height" ) )
    {
      runtime::chunk::TileMemoryRequest request;
      // Descriptor JSON is unvalidated for the execution block — a 0 tile
      // dimension would divide by zero in the planner's ceil-div (F-A-3).
      request.tileWidth = agentExec.isMember( "tileWidth" ) && agentExec["tileWidth"].isUInt()
                            ? std::max( 1u, agentExec["tileWidth"].asUInt() )
                            : 256;
      request.tileHeight = agentExec.isMember( "tileHeight" ) && agentExec["tileHeight"].isUInt()
                             ? std::max( 1u, agentExec["tileHeight"].asUInt() )
                             : 256;
      request.haloPixels =
        agentExec.isMember( "haloPixels" ) && agentExec["haloPixels"].isUInt()
          ? agentExec["haloPixels"].asUInt()
          : 0;
      request.bands = firstRaster.isMember( "bandCount" ) && firstRaster["bandCount"].isInt()
                        ? static_cast<std::uint32_t>( std::max( 1, firstRaster["bandCount"].asInt() ) )
                        : 1;
      // Unknown dtype (probe writes 0) degrades to the 4-byte float default,
      // NOT to 1 byte — the unknown case is where conservatism matters (F-B-11).
      request.bytesPerSample =
        firstRaster.isMember( "dataType" ) && firstRaster["dataType"].isUInt()
          ? std::max( 1u, firstRaster["dataType"].asUInt() / 8u )
          : 4;
      if ( request.bytesPerSample == 1 && firstRaster.isMember( "dataType" )
           && firstRaster["dataType"].isUInt() && firstRaster["dataType"].asUInt() == 0 )
        request.bytesPerSample = 4;
      request.expectedTileCount =
        ( static_cast<std::uint64_t>( firstRaster["width"].asInt() ) + request.tileWidth - 1 )
          / request.tileWidth
        * ( ( static_cast<std::uint64_t>( firstRaster["height"].asInt() ) + request.tileHeight - 1 )
            / request.tileHeight );
      request.allowSpill = memoryPolicy == "external_memory_streaming";
      request.scratchBudgetBytes =
        agentExec.isMember( "temporaryDiskBytes" ) && agentExec["temporaryDiskBytes"].isUInt64()
          ? agentExec["temporaryDiskBytes"].asUInt64()
          : 0;
      // budgetBytes stays 0 → Advisory: the preflight reports the estimate;
      // the enforcing gate is TaskCenter admission.
      const runtime::chunk::TileMemoryPlan plan = runtime::chunk::planTileMemory( request );

      Json::Value tilePlan( Json::objectValue );
      tilePlan["requestedShapePeakBytes"] =
        static_cast<Json::UInt64>( plan.requestedPeakBytes );
      tilePlan["recommendedShapePeakBytes"] =
        static_cast<Json::UInt64>( plan.estimatedPeakBytes );
      tilePlan["recommendedQueueCapacity"] = plan.recommendedQueueCapacity;
      tilePlan["expectedTileCount"] = static_cast<Json::UInt64>( request.expectedTileCount );
      tilePlan["action"] = [&] {
        switch ( plan.action )
        {
        case runtime::chunk::TileMemoryPlan::Action::Admit:
          return "admit";
        case runtime::chunk::TileMemoryPlan::Action::Advisory:
          return "advisory";
        case runtime::chunk::TileMemoryPlan::Action::ReduceConcurrency:
          return "reduce_concurrency";
        case runtime::chunk::TileMemoryPlan::Action::Spill:
          return "spill";
        case runtime::chunk::TileMemoryPlan::Action::Refuse:
          return "refuse";
        }
        return "advisory";
      }();
      if ( !plan.reason.empty() )
        tilePlan["reason"] = plan.reason;
      // Unconditional key (F-B-10): the tilePlan lives at
      // resources.tilePlan on every shape of the surrounding object.
      result["resources"]["tilePlan"] = tilePlan;
    }
  }

  // --- 6. Agent metadata summary -------------------------------------------
  Json::Value meta( Json::objectValue );
  const AgentMetadata &am = desc.agentMetadata;
  meta["memoryPolicy"] = am.memoryPolicy;
  meta["largeRasterSafe"] = am.largeRasterSafe;
  meta["supportsCancellation"] = am.supportsCancellation;
  meta["deterministic"] = am.deterministic;
  if ( !am.costClass.empty() )
    meta["costClass"] = am.costClass;
  result["metadata"] = meta;

  // --- 7. Warnings / blockers ----------------------------------------------
  Json::Value warnings( Json::arrayValue );
  for ( const auto &w : validation.warnings )
    warnings.append( w.toJson() );
  for ( const auto &rw : radiometricWarnings )
    warnings.append( rw );

  // Cancellation advisory: full-scene operators cannot be cancelled mid-run.
  if ( !am.largeRasterSafe )
    addIssue( warnings, "large_raster_unsafe",
              "Memory policy '" + am.memoryPolicy
              + "' may load the full scene; prefer a streaming operator for large rasters." );

  result["warnings"] = warnings;

  Json::Value blockers( Json::arrayValue );
  if ( !validation.ok() )
    addIssue( blockers, "schema_invalid", "Parameter schema validation failed (see schemaValidation)." );
  if ( !compat["ok"].asBool() )
    addIssue( blockers, "compatibility_failed", "Dataset compatibility checks failed (see compatibility)." );
  result["blockers"] = blockers;

  result["valid"] = validation.ok() && compat["ok"].asBool();
  return result;
}

} // namespace sicnu::processing
