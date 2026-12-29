/***************************************************************************
  geospatial/cog/cog_validator.cpp
  Geospatial I/O Foundation 4.0 — COG structural validation.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS
 ***************************************************************************/

#include "geospatial/cog/cog_validator.h"

#include "geospatial/gdal_guard.h"
#include "geospatial/remote/offline_gate.h"
#include "geospatial/util/resource_uri.h"
#include "geospatial/util/atomic_fs.h"

#include <gdal.h>

#include <cctype>
#include <cstdlib>
#include <cmath>
#include <cstring>

namespace sicnu::geo
{
namespace
{
/// SICNU_* boolean env flag with the repo's shared semantics
/// ("1"/"true"/"yes"/"on", case-insensitive, trimmed) — mirrors
/// stac_client.cpp's twin of src/agent/env_flag.h.
bool sicnuEnvFlagEnabled( const char *name )
{
  const char *raw = std::getenv( name );
  if ( raw == nullptr )
    return false;
  std::string value;
  for ( const char *c = raw; *c; ++c )
  {
    if ( *c == ' ' || *c == '\t' )
      continue;
    value += static_cast<char>( std::tolower( static_cast<unsigned char>( *c ) ) );
  }
  return value == "1" || value == "true" || value == "yes" || value == "on";
}

bool isPowerOfTwo( int value )
{
  return value > 0 && ( value & ( value - 1 ) ) == 0;
}

void addCheck( Json::Value &checks, const char *name, bool pass, const std::string &detail )
{
  Json::Value check;
  check["check"] = name;
  check["verdict"] = pass ? "pass" : "fail";
  check["detail"] = detail;
  checks.append( check );
}

} // namespace

Json::Value CogValidationReport::toJson() const
{
  Json::Value json;
  json["format_version"] = 1;
  json["kind"] = "cog_validation";
  json["path"] = path;
  json["is_cog"] = isCog;
  json["checks"] = checks;
  return json;
}

CogValidationReport validateCog( const std::string &path )
{
  if ( path.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "validateCog: empty path" );

  CogValidationReport report;
  report.path = path;

  const std::string gdalPath = ResourceUri::toGdalPath( path );
  if ( offline::isRemoteTarget( path ) || offline::isRemoteTarget( gdalPath ) )
  {
    if ( offline::enabled() )
    {
      addCheck( report.checks, "offline_gate", false, offline::refusalMessage( path ) );
      report.isCog = false;
      return report;
    }
    if ( offline::isPrivateHost( path ) || offline::isPrivateHost( gdalPath ) )
    {
      // SICNU_COG_ALLOW_PRIVATE mirrors the STAC client's explicit env
      // opt-in (SICNU_STAC_ALLOW_PRIVATE): the remote range validator
      // (cog_remote) probes the origin under its own policy first and the
      // loopback fixtures need the same opt-in for local HTTP tests.
      if ( !sicnuEnvFlagEnabled( "SICNU_COG_ALLOW_PRIVATE" ) )
      {
        addCheck( report.checks, "private_network", false,
                  "private / loopback / link-local hosts are blocked: " + path );
        report.isCog = false;
        return report;
      }
    }
  }

  ensureGdalRegistered();
  QuietCplErrors quiet;
  // R15-B (item 7): validating a mixed-generation group would certify it.
  atomic_fs::throwIfInterruptedPublish( gdalPath );
  GDALDatasetH handle = GDALOpenEx( gdalPath.c_str(), GDAL_OF_READONLY | GDAL_OF_RASTER, nullptr, nullptr, nullptr );
  // R15-B (item 7): post-open re-check narrows the check→open window.
  if ( handle && atomic_fs::interruptedPublishPending( gdalPath ) )
  {
    GDALClose( handle );
    atomic_fs::throwInterruptedPublish( gdalPath );
  }
  if ( !handle )
  {
    Json::Value details;
    details["path"] = path;
    if ( gdalPath != path )
      details["resolved_path"] = gdalPath;
    const char *lastError = CPLGetLastErrorMsg();
    if ( lastError && *lastError )
      details["gdal_error"] = lastError;
    throw GeoError( ErrorCode::OpenFailed, "validateCog: cannot open dataset: " + path, details );
  }
  GdalDatasetGuard guard( handle );

  bool allPass = true;

  GDALDriverH driver = GDALGetDatasetDriver( handle );
  const char *driverName = GDALGetDriverShortName( driver );
  const bool isTiff = driverName && std::strcmp( driverName, "GTiff" ) == 0;
  addCheck( report.checks, "gtiff_driver", isTiff,
            isTiff ? "GTiff" : std::string( "driver is " ) + ( driverName ? driverName : "?" ) );
  allPass = allPass && isTiff;

  const int width = GDALGetRasterXSize( handle );
  const int height = GDALGetRasterYSize( handle );
  const int bandCount = GDALGetRasterCount( handle );

  // Tiled base image with power-of-two block size.
  int blockX = 0;
  int blockY = 0;
  bool tiled = false;
  if ( bandCount > 0 )
  {
    GDALRasterBandH band = GDALGetRasterBand( handle, 1 );
    GDALGetBlockSize( band, &blockX, &blockY );
    tiled = isPowerOfTwo( blockX ) && isPowerOfTwo( blockY ) && blockX >= 128 && blockY >= 128;
  }
  // The COG spec permits strip layout only for images smaller than one tile.
  const bool tiny = width <= 512 && height <= 512;
  const bool tilingOk = tiled || tiny;
  addCheck( report.checks, "tiling", tilingOk,
            tiled ? "block " + std::to_string( blockX ) + "x" + std::to_string( blockY )
                  : "untiled but within the small-image allowance" );
  allPass = allPass && tilingOk;

  // Overviews down to roughly one tile, themselves tiled.
  int overviewCount = 0;
  bool overviewsTiled = true;
  // EN-16-F16: a multi-band GTiff must expose the same overview pyramid on
  // every band; band 1 alone carrying overviews (others none) is a malformed
  // product, not a COG.
  bool overviewsConsistent = true;
  int smallestX = width;
  int smallestY = height;
  if ( bandCount > 0 )
  {
    GDALRasterBandH band = GDALGetRasterBand( handle, 1 );
    overviewCount = GDALGetOverviewCount( band );
    for ( int i = 0; i < overviewCount; ++i )
    {
      GDALRasterBandH overview = GDALGetOverview( band, i );
      if ( !overview )
        continue;
      int ox = 0;
      int oy = 0;
      GDALGetBlockSize( overview, &ox, &oy );
      if ( !isPowerOfTwo( ox ) || !isPowerOfTwo( oy ) || ox < 128 || oy < 128 )
        overviewsTiled = false;
      const int overviewX = GDALGetRasterBandXSize( overview );
      const int overviewY = GDALGetRasterBandYSize( overview );
      if ( overviewX < smallestX )
        smallestX = overviewX;
      if ( overviewY < smallestY )
        smallestY = overviewY;
    }
    for ( int b = 2; b <= bandCount; ++b )
    {
      GDALRasterBandH otherBand = GDALGetRasterBand( handle, b );
      if ( otherBand && GDALGetOverviewCount( otherBand ) != overviewCount )
      {
        overviewsConsistent = false;
        break;
      }
    }
  }
  const bool needsOverviews = width > 512 || height > 512;
  bool overviewsOk = true;
  std::string overviewDetail = "image within one tile, overviews optional";
  if ( needsOverviews )
  {
    // Both axes, matching the small-image allowance (width AND height).
    // A 4096x256 overview used to pass because only the short axis was tested.
    const bool reachedTile = smallestX <= 512 && smallestY <= 512;
    const bool covered = overviewCount > 0 && reachedTile;
    overviewsOk = covered && overviewsTiled && overviewsConsistent;
    if ( !covered )
    {
      overviewDetail = overviewCount > 0
                         ? "present, but an axis stays larger than one tile"
                         : "missing for a large image";
    }
    else if ( !overviewsConsistent )
    {
      overviewDetail = "band 1 carries the overview pyramid but other bands do not";
    }
    else
    {
      overviewDetail = overviewsTiled ? "levels down to one tile, all tiled"
                                      : "present but some overview levels are untiled";
    }
  }
  addCheck( report.checks, "overviews", overviewsOk, overviewDetail );
  allPass = allPass && overviewsOk;

  // Compression declared (COG driver always compresses; plain GTiff may not).
  const char *compression = GDALGetMetadataItem( handle, "COMPRESSION", "IMAGE_STRUCTURE" );
  const bool compressionOk = compression != nullptr && *compression != '\0';
  addCheck( report.checks, "compression", compressionOk,
            compressionOk ? compression : "no IMAGE_STRUCTURE COMPRESSION" );
  allPass = allPass && compressionOk;

  // Float bands benefit (COG spec recommends) from a predictor; detectable
  // via the PREDICTOR tag mirror in metadata when the producer set it.
  if ( bandCount > 0 )
  {
    GDALRasterBandH band = GDALGetRasterBand( handle, 1 );
    const GDALDataType dtype = GDALGetRasterDataType( band );
    const bool isFloat = dtype == GDT_Float32 || dtype == GDT_Float64;
    const char *predictor = GDALGetMetadataItem( handle, "PREDICTOR", "IMAGE_STRUCTURE" );
    if ( isFloat && ( !predictor || std::strcmp( predictor, "3" ) != 0 ) )
    {
      addCheck( report.checks, "float_predictor", false,
                predictor ? predictor : "float data without PREDICTOR=3 (recommended)" );
      // Advisory-level: the COG spec marks the predictor as recommended, so a
      // missing predictor does not by itself disqualify the file.
    }
    else
    {
      addCheck( report.checks, "float_predictor", true,
                predictor ? predictor : "not applicable" );
    }
  }

  report.isCog = allPass;
  return report;
}

} // namespace sicnu::geo
