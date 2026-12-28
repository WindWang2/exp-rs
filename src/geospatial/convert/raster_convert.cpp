/***************************************************************************
  geospatial/convert/raster_convert.cpp
  Geospatial I/O Foundation 4.0 — GDAL-backed conversion kernels.
  ---------------------------
  Begin                : 2026-09
  Copyright            : (C) 2026 SICNU GEO RS

  Raster conversions delegate to the authoritative GDAL utility kernels
  (GDALTranslate / GDALWarp); vector conversion streams through the
  foundation reader→writer contract so filters, declared CRS transforms and
  dataset-group atomicity behave identically everywhere. All outputs are
  staged beside the target, fsynced, validated and published.
 ***************************************************************************/

#include "geospatial/convert/raster_convert.h"

#include "geospatial/cog/cog_validator.h"
#include "geospatial/crs/crs_policy.h"
#include "geospatial/crs/grid_descriptor.h"
#include "geospatial/gdal_guard.h"
#include "geospatial/metadata/canonical_metadata.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/util/resource_uri.h"
#include "geospatial/vector/vector_reader.h"
#include "geospatial/vector/vector_writer.h"

#include <cpl_conv.h>
#include <cpl_error.h>

#include <cstdio>
#include <cpl_string.h>
#include <gdal.h>
#include <ogr_spatialref.h>
#include <gdal_utils.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <optional>
#include <memory>
#include <utility>

namespace sicnu::geo
{
namespace
{
void validateWarpCrsText( const std::string &text, const char *role )
{
  if ( text.empty() )
    throw GeoError( ErrorCode::InvalidCrs, std::string( "warpRaster: empty " ) + role );
  const bool epsga = text.size() >= 6 && EQUALN( text.c_str(), "EPSGA:", 6 );
  const bool epsg = !epsga && text.size() >= 5 && EQUALN( text.c_str(), "EPSG:", 5 );
  // Authority spellings intentionally use the strict authority parser: PROJ
  // otherwise canonicalizes trailing punctuation/whitespace silently.
  if ( epsg || epsga )
    ( void )Crs::fromAuthid( text );
  else
    ( void )Crs::fromUserInput( text );
}
} // namespace

namespace
{

struct ProgressCtx
{
    ConvertProgress *progress = nullptr;
};

int CPL_STDCALL progressTrampoline( double fraction, const char *message, void *user )
{
  auto *ctx = static_cast<ProgressCtx *>( user );
  if ( ctx && ctx->progress )
  {
    if ( ctx->progress->cancelFlag && ctx->progress->cancelFlag->load() )
      return 0;
    if ( ctx->progress->report )
      ctx->progress->report( fraction, message ? message : "" );
  }
  return 1;
}

void throwGdalFailure( ErrorCode code, const std::string &message )
{
  const char *lastError = CPLGetLastErrorMsg();
  Json::Value details;
  if ( lastError && *lastError )
    details["gdal_error"] = lastError;
  throw GeoError( code, message, details );
}

std::vector<char *> toArgv( const std::vector<std::string> &args, std::vector<std::string> &storage )
{
  storage = args;
  std::vector<char *> argv;
  argv.reserve( storage.size() + 1 );
  for ( std::string &value : storage )
    argv.push_back( value.data() );
  argv.push_back( nullptr ); // GDAL option parsers expect a null-terminated argv
  return argv;
}

TranslateResult describeStaged( GDALDatasetH handle )
{
  TranslateResult result;
  result.width = GDALGetRasterXSize( handle );
  result.height = GDALGetRasterYSize( handle );
  result.bandCount = GDALGetRasterCount( handle );
  return result;
}

GDALDatasetH openRasterReadOnly( const std::string &path )
{
  ensureGdalRegistered();
  QuietCplErrors quiet;
  const std::string gdalPath = ResourceUri::toGdalPath( path );
  // R15-B (item 7): a convert input is a reader too — never translate /
  // warp / COG-ify a possibly mixed-generation group.
  atomic_fs::throwIfInterruptedPublish( gdalPath );
  GDALDatasetH handle = GDALOpenEx( gdalPath.c_str(), GDAL_OF_READONLY | GDAL_OF_RASTER, nullptr, nullptr, nullptr );
  // R15-B (item 7): post-open re-check narrows the check→open window.
  if ( handle && atomic_fs::interruptedPublishPending( gdalPath ) )
  {
    GDALClose( handle );
    atomic_fs::throwInterruptedPublish( gdalPath );
  }
  if ( !handle )
    throwGdalFailure( ErrorCode::OpenFailed, "Cannot open raster input: " + path );
  return handle;
}

void finishStaged( const std::string &stagedPath, const std::string &targetPath, TranslateResult &result )
{
  atomic_fs::fsyncFile( stagedPath );
  atomic_fs::publishStagedGroup( stagedPath, targetPath );
  result.output = targetPath;
}

} // namespace

Json::Value TranslateResult::toJson() const
{
  Json::Value json;
  json["output"] = output;
  json["width"] = width;
  json["height"] = height;
  json["band_count"] = bandCount;
  if ( warnings.isArray() && warnings.size() > 0 )
    json["warnings"] = warnings;
  return json;
}

TranslateResult translateRaster( const std::string &inputPath, const std::string &targetPath,
                                 const TranslateOptions &options, ConvertProgress *progress )
{
  if ( inputPath.empty() || targetPath.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "translateRaster: empty input or target path" );

  GdalDatasetGuard source( openRasterReadOnly( inputPath ) );
  // Resampling policy (F-S-geospatial-02-09): a categorical source may never
  // be averaged with an interpolating kernel.
  if ( !options.resampling.empty() )
    checkResamplingPolicy( inspectOpenRaster( source.get(), inputPath ), options.resampling );

  std::vector<std::string> args;
  args.emplace_back( "-of" );
  args.emplace_back( options.outputFormat );
  for ( const std::string &creationOption : options.creationOptions )
  {
    args.emplace_back( "-co" );
    args.emplace_back( creationOption );
  }
  if ( !options.resampling.empty() )
  {
    args.emplace_back( "-r" );
    args.emplace_back( options.resampling );
  }
  if ( options.targetWidth > 0 || options.targetHeight > 0 )
  {
    args.emplace_back( "-ts" );
    args.emplace_back( std::to_string( options.targetWidth ) );
    args.emplace_back( std::to_string( options.targetHeight ) );
  }
  if ( !options.exportCrs.empty() )
  {
    args.emplace_back( "-a_srs" );
    args.emplace_back( options.exportCrs );
  }
  for ( const int band : options.bands )
  {
    args.emplace_back( "-b" );
    args.emplace_back( std::to_string( band ) );
  }
  std::vector<std::string> storage;
  std::vector<char *> argv = toArgv( args, storage );
  // Reserved (not created) staging name: GDALTranslate/GDALWarp create the
  // dataset through drivers that refuse an existing target — the
  // O_EXCL-pre-created file of stagedPathFor would fail them up front.
  // EN-16-P3-13: reservedStagedPathFor can throw; it runs BEFORE the GDAL
  // options allocation so a staging-name failure cannot leak the options.
  const std::string stagedPath = atomic_fs::reservedStagedPathFor( targetPath );
  GDALTranslateOptions *translateOptions = GDALTranslateOptionsNew( argv.data(), nullptr );
  if ( !translateOptions )
    throw GeoError( ErrorCode::InvalidArgument, "translateRaster: option construction failed" );
  ProgressCtx ctx{ progress };
  GDALTranslateOptionsSetProgress( translateOptions, &progressTrampoline, &ctx );

  try
  {
    int usageError = 0;
    GDALDatasetH stagedDataset = GDALTranslate( stagedPath.c_str(), source.get(), translateOptions, &usageError );
    GDALTranslateOptionsFree( translateOptions );
    if ( !stagedDataset )
    {
      const bool cancelled = progress && progress->cancelFlag && progress->cancelFlag->load();
      throwGdalFailure( cancelled ? ErrorCode::Cancelled : ErrorCode::WriteFailed,
                        "translateRaster: conversion failed" );
    }
    GdalDatasetGuard stagedGuard( stagedDataset );
    TranslateResult result = describeStaged( stagedDataset );
    // A failed close leaves buffered writes unflushed: publishing that file
    // as the result would ship a truncated raster (F-S-geospatial-01-01).
    if ( !stagedGuard.reset() )
      throwGdalFailure( ErrorCode::WriteFailed,
                        "translateRaster: closing the staged dataset failed" );
    source.reset();
    finishStaged( stagedPath, targetPath, result );
    return result;
  }
  catch ( ... )
  {
    atomic_fs::discardStaged( stagedPath );
    throw;
  }
}

TranslateResult warpRaster( const std::string &inputPath, const std::string &targetPath,
                            const WarpOptions &options, ConvertProgress *progress )
{
  if ( inputPath.empty() || targetPath.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "warpRaster: empty input or target path" );
  // CRS policy: a warp without a declared target CRS is a caller bug.
  if ( options.targetCrs.empty() )
    throw GeoError( ErrorCode::MissingCrs,
                    "warpRaster: no target CRS declared; refusing to guess (declare target_crs explicitly)" );

  GdalDatasetGuard source( openRasterReadOnly( inputPath ) );
  // Resampling policy (F-S-geospatial-02-09): warp interpolates by default;
  // categorical classes must use near/nearest/mode.
  checkResamplingPolicy( inspectOpenRaster( source.get(), inputPath ), options.resampling );

  // CRS policy (F-S-geospatial-02-01): a source that carries no CRS and no
  // declared source CRS is refused, never silently re-tagged. Without -s_srs
  // and without a source SRS, GDALWarp builds no coordinate transform at all
  // (GDAL 3.10 alg/gdaltransformer.cpp: the transformer is only established
  // when both source and destination SRS are non-empty), so the pixels pass
  // through untransformed while the output is stamped targetCrs — every
  // downstream CRS-based overlay then measures the wrong place. The only
  // sanctioned fallback is an explicit sourceCrsOverride (io:reproject /
  // io:clip); the "CRS-less input is already in the target CRS" reading has no
  // caller here.
  // "Carries a CRS" is the repo-wide definition in canonical_metadata.cpp
  // (!IsEmpty()): a VRT with an empty <SRS/> element yields a NON-null but
  // EMPTY SRS, and GDALWarp declines the transform for that too (review
  // follow-up on 02-01), so the nullptr test alone let the silent re-tag
  // through for exactly the VRT case the issue lists.
  if ( options.sourceCrsOverride.empty() )
  {
      // Not const: the reinterpret_cast to OGRSpatialReference* below would
      // otherwise cast away a qualifier (canonical_metadata.cpp's pattern).
      OGRSpatialReferenceH srs = GDALGetSpatialRef( source.get() );
      const bool carriesCrs =
          srs != nullptr && !reinterpret_cast< OGRSpatialReference * >( srs )->IsEmpty();
      if ( !carriesCrs )
          throw GeoError( ErrorCode::MissingCrs,
                          "warpRaster: input raster carries no CRS; refusing to guess "
                          "(declare sourceCrsOverride to take responsibility for the source CRS)" );
  }

  validateWarpCrsText( options.targetCrs, "target CRS" );
  if ( !options.sourceCrsOverride.empty() )
    validateWarpCrsText( options.sourceCrsOverride, "source CRS override" );

  std::vector<std::string> args;
  if ( !options.sourceCrsOverride.empty() )
  {
    // CRS-less input with a declared source CRS (the only sanctioned
    // fallback): without -s_srs GDALWarp treats the source as already in
    // the target CRS and the pixels pass through untransformed while the
    // output is tagged targetCrs (whole-repo review F-OPS-4).
    args.emplace_back( "-s_srs" );
    args.emplace_back( options.sourceCrsOverride );
  }
  args.emplace_back( "-t_srs" );
  args.emplace_back( options.targetCrs );
  args.emplace_back( "-r" );
  args.emplace_back( options.resampling );
  args.emplace_back( "-of" );
  args.emplace_back( "GTiff" );
  // Round-trippable double formatting (R29-T02 R1 review P2-7): std::to_string
  // quantizes to 6 decimals, so a warp grid pinned at full precision by the
  // caller (e.g. a virtual-raster target grid) could drift by an edge pixel
  // against the -te/-tr values the warp actually received.
  const auto formatDouble = []( double value ) {
    char buffer[32];
    std::snprintf( buffer, sizeof( buffer ), "%.17g", value );
    return std::string( buffer );
  };
  // EN-16-P3-14: a single-axis resolution was silently dropped — refuse the
  // half-specified pair instead of ignoring it.
  if ( ( options.targetResolutionX > 0 ) != ( options.targetResolutionY > 0 ) )
    throw GeoError( ErrorCode::InvalidArgument,
                    "targetResolutionX and targetResolutionY must be given together" );
  if ( options.targetResolutionX > 0 && options.targetResolutionY > 0 )
  {
    args.emplace_back( "-tr" );
    args.emplace_back( formatDouble( options.targetResolutionX ) );
    args.emplace_back( formatDouble( options.targetResolutionY ) );
  }
  if ( options.targetAlignedPixels == "YES" )
    args.emplace_back( "-tap" );
  if ( options.targetBounds.size() == 4 )
  {
    args.emplace_back( "-te" );
    for ( const double bound : options.targetBounds )
      args.emplace_back( formatDouble( bound ) );
  }
  if ( options.warpMemoryLimitBytes > 0 )
  {
    args.emplace_back( "-wm" );
    args.emplace_back( std::to_string( options.warpMemoryLimitBytes / ( 1024 * 1024 ) ) + "m" );
  }
  if ( options.multithread )
    args.emplace_back( "-multi" );
  // Explicit void contract (R5 NoData audit): emit the caller-pinned nodata
  // lists instead of relying on gdalwarp's implicit copy-source-declarations
  // default. Multi-band values join into gdalwarp's space-separated form.
  if ( !options.sourceNodata.empty() )
  {
    std::string joined;
    for ( const double nd : options.sourceNodata )
      joined += ( joined.empty() ? std::string() : std::string( " " ) ) + formatDouble( nd ); // EN-16-P3-14: %.17g, not 6-decimal to_string
    args.emplace_back( "-srcnodata" );
    args.push_back( joined );
  }
  if ( !options.targetNodata.empty() )
  {
    std::string joined;
    for ( const double nd : options.targetNodata )
      joined += ( joined.empty() ? std::string() : std::string( " " ) ) + formatDouble( nd ); // EN-16-P3-14
    args.emplace_back( "-dstnodata" );
    args.push_back( joined );
  }
  for ( const std::string &creationOption : options.creationOptions )
  {
    args.emplace_back( "-co" );
    args.emplace_back( creationOption );
  }
  std::vector<std::string> storage;
  std::vector<char *> argv = toArgv( args, storage );
  // Reserved (not created) staging name: GDALTranslate/GDALWarp create the
  // dataset through drivers that refuse an existing target — the
  // O_EXCL-pre-created file of stagedPathFor would fail them up front.
  // EN-16-P3-13: reservedStagedPathFor can throw; it runs BEFORE the GDAL
  // options allocation so a staging-name failure cannot leak the options.
  const std::string stagedPath = atomic_fs::reservedStagedPathFor( targetPath );
  GDALWarpAppOptions *warpOptions = GDALWarpAppOptionsNew( argv.data(), nullptr );
  if ( !warpOptions )
    throw GeoError( ErrorCode::InvalidArgument, "warpRaster: option construction failed" );
  ProgressCtx ctx{ progress };
  GDALWarpAppOptionsSetProgress( warpOptions, &progressTrampoline, &ctx );

  try
  {
    int usageError = 0;
    GDALDatasetH sourceHandle = source.get();
    GDALDatasetH stagedDataset = GDALWarp( stagedPath.c_str(), nullptr, 1, &sourceHandle, warpOptions, &usageError );
    GDALWarpAppOptionsFree( warpOptions );
    if ( !stagedDataset )
    {
      const bool cancelled = progress && progress->cancelFlag && progress->cancelFlag->load();
      throwGdalFailure( cancelled ? ErrorCode::Cancelled : ErrorCode::WriteFailed,
                        "warpRaster: reprojection failed" );
    }
    GdalDatasetGuard stagedGuard( stagedDataset );
    TranslateResult result = describeStaged( stagedDataset );
    if ( !stagedGuard.reset() )
      throwGdalFailure( ErrorCode::WriteFailed,
                        "warpRaster: closing the staged dataset failed" );
    source.reset();
    finishStaged( stagedPath, targetPath, result );
    return result;
  }
  catch ( ... )
  {
    atomic_fs::discardStaged( stagedPath );
    throw;
  }
}

int buildOverviews( const std::string &path, const std::vector<int> &levels,
                    const std::string &resampling, ConvertProgress *progress )
{
  if ( path.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "buildOverviews: empty path" );
  if ( levels.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "buildOverviews: no levels requested" );

  ensureGdalRegistered();
  QuietCplErrors quiet;
  // Update mode: overviews are derived data; base pixels are untouched by the
  // algorithm contract and a crash only loses derived levels.
  const std::string gdalPath = ResourceUri::toGdalPath( path );
  GDALDatasetH handle = GDALOpenEx( gdalPath.c_str(), GDAL_OF_UPDATE | GDAL_OF_RASTER, nullptr, nullptr, nullptr );
  if ( !handle )
    throwGdalFailure( ErrorCode::OpenFailed, "buildOverviews: cannot open for update: " + path );
  GdalDatasetGuard guard( handle );
  // Overview kernels average pixels: categorical sources are refused unless
  // the requested kernel is class-safe (F-S-geospatial-02-09).
  checkResamplingPolicy( inspectOpenRaster( handle, path ), resampling );

  std::vector<int> effectiveLevels = levels;
  std::sort( effectiveLevels.begin(), effectiveLevels.end() );
  ProgressCtx ctx{ progress };
  const CPLErr error = GDALBuildOverviews( handle, resampling.c_str(),
                                           static_cast<int>( effectiveLevels.size() ), effectiveLevels.data(),
                                           0, nullptr, &progressTrampoline, &ctx );
  if ( error != CE_None )
  {
    const bool cancelled = progress && progress->cancelFlag && progress->cancelFlag->load();
    throwGdalFailure( cancelled ? ErrorCode::Cancelled : ErrorCode::WriteFailed,
                      "buildOverviews: overview building failed" );
  }
  return static_cast<int>( effectiveLevels.size() );
}

namespace
{

/// Shared tail of makeCog/makeCogWithOptions: COG-driver translate into a
/// staged file, COG-validate BEFORE publish, then atomic group publish.
TranslateResult cogStagedPublish( const std::string &inputPath, const std::string &targetPath,
                                  const std::vector<std::string> &creationOptions, ConvertProgress *progress )
{
  if ( inputPath.empty() || targetPath.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "makeCog: empty input or target path" );

  GdalDatasetGuard source( openRasterReadOnly( inputPath ) );

  std::vector<std::string> args;
  args.emplace_back( "-of" );
  args.emplace_back( "COG" );
  for ( const std::string &option : creationOptions )
  {
    args.emplace_back( "-co" );
    args.emplace_back( option );
  }
  std::vector<std::string> storage;
  std::vector<char *> argv = toArgv( args, storage );
  // Reserved (not created) staging name: GDALTranslate/GDALWarp create the
  // dataset through drivers that refuse an existing target — the
  // O_EXCL-pre-created file of stagedPathFor would fail them up front.
  // EN-16-P3-13: reservedStagedPathFor can throw; it runs BEFORE the GDAL
  // options allocation so a staging-name failure cannot leak the options.
  const std::string stagedPath = atomic_fs::reservedStagedPathFor( targetPath );
  GDALTranslateOptions *translateOptions = GDALTranslateOptionsNew( argv.data(), nullptr );
  if ( !translateOptions )
    throw GeoError( ErrorCode::InvalidArgument, "makeCog: option construction failed" );
  ProgressCtx ctx{ progress };
  GDALTranslateOptionsSetProgress( translateOptions, &progressTrampoline, &ctx );

  try
  {
    int usageError = 0;
    GDALDatasetH stagedDataset = GDALTranslate( stagedPath.c_str(), source.get(), translateOptions, &usageError );
    GDALTranslateOptionsFree( translateOptions );
    if ( !stagedDataset )
    {
      const bool cancelled = progress && progress->cancelFlag && progress->cancelFlag->load();
      throwGdalFailure( cancelled ? ErrorCode::Cancelled : ErrorCode::WriteFailed, "makeCog: COG creation failed" );
    }
    GdalDatasetGuard stagedGuard( stagedDataset );
    TranslateResult result = describeStaged( stagedDataset );
    if ( !stagedGuard.reset() )
      throwGdalFailure( ErrorCode::WriteFailed,
                        "makeCog: closing the staged dataset failed" );
    source.reset();

    // Validate BEFORE publishing: a file that is not COG-conformant never
    // reaches the target path.
    const CogValidationReport report = validateCog( stagedPath );
    if ( !report.isCog )
    {
      Json::Value details;
      details["validation"] = report.checks;
      throw GeoError( ErrorCode::WriteFailed, "makeCog: staged output failed COG validation", details );
    }
    finishStaged( stagedPath, targetPath, result );
    return result;
  }
  catch ( ... )
  {
    atomic_fs::discardStaged( stagedPath );
    throw;
  }
}

} // namespace

TranslateResult makeCog( const std::string &inputPath, const std::string &targetPath,
                         CogPreset preset, const std::vector<std::string> &extraCreationOptions,
                         ConvertProgress *progress )
{
  if ( inputPath.empty() || targetPath.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "makeCog: empty input or target path" );

  // Preset policy is dtype-aware: the first band decides lossless/lossy fit.
  {
    GdalDatasetGuard dtypeProbe( openRasterReadOnly( inputPath ) );
    GDALRasterBandH firstBand = GDALGetRasterBand( dtypeProbe.get(), 1 );
    if ( !firstBand )
      throw GeoError( ErrorCode::InvalidArgument, "makeCog: input has no bands" );
    const char *dtypeName = GDALGetDataTypeName( GDALGetRasterDataType( firstBand ) );
    const CogPresetResult presetResult = cogPresetOptions( preset, dtypeName ? dtypeName : "" );

    std::vector<std::string> creationOptions = presetResult.creationOptions;
    for ( const std::string &option : extraCreationOptions )
      creationOptions.push_back( option );
    TranslateResult result = cogStagedPublish( inputPath, targetPath, creationOptions, progress );
    for ( const std::string &warning : presetResult.warnings )
      result.warnings.append( warning );
    return result;
  }
}

TranslateResult makeCogWithOptions( const std::string &inputPath, const std::string &targetPath,
                                    const std::vector<std::string> &creationOptions,
                                    ConvertProgress *progress )
{
  return cogStagedPublish( inputPath, targetPath, creationOptions, progress );
}

Json::Value vectorConvert( const std::string &inputPath, const std::string &targetPath,
                           const std::string &driverName, const std::string &layerName,
                           const std::string &targetCrs, const std::string &whereClause,
                           const std::vector<double> &clipBounds, ConvertProgress *progress )
{
  if ( inputPath.empty() || targetPath.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "vectorConvert: empty input or target path" );
  if ( driverName.empty() )
    throw GeoError( ErrorCode::InvalidArgument, "vectorConvert: no output driver declared" );

  VectorReader reader = VectorReader::open( inputPath, layerName );

  // CRS transform: explicit target or nothing — the reader refuses to guess.
  std::optional<Crs> target;
  if ( !targetCrs.empty() )
    target = Crs::fromUserInput( targetCrs );
  if ( target )
    reader.setTargetCrs( *target );

  if ( !whereClause.empty() )
    reader.setAttributeFilter( whereClause );
  if ( clipBounds.size() == 4 )
  {
    // The clip box is expressed in the SOURCE layer CRS (documented in the
    // operator schema); filtering happens before any CRS transform.
    CrsBoundingBox box;
    box.minX = clipBounds[0];
    box.minY = clipBounds[1];
    box.maxX = clipBounds[2];
    box.maxY = clipBounds[3];
    reader.setSpatialFilter( box );
  }

  // Field schema flows through unchanged; the writer re-declares it.
  std::vector<VectorFieldSpec> fields;
  for ( const FieldInfo &field : reader.layerInfo().fields )
    fields.push_back( VectorFieldSpec{ field.name, field.typeName, field.width, field.precision } );

  VectorWriteOptions writeOptions;
  writeOptions.driver = driverName;
  writeOptions.overwrite = true; // conversion into an existing conversion target replaces it
  // Layer CRS flows through when present; a CRS-less layer stays CRS-less
  // unless an explicit target was declared (never guessed).
  Crs layerCrs;
  if ( reader.layerInfo().crs.valid )
    layerCrs = Crs::fromDatasetInfo( reader.layerInfo().crs );
  const Crs &outputCrs = target ? *target : layerCrs;
  VectorWriter writer = VectorWriter::create( targetPath, reader.layerInfo().name,
                                              reader.layerInfo().geometryTypeName, fields,
                                              outputCrs, writeOptions );

  Json::Value result;
  result["output"] = targetPath;
  Json::Int64 featureCount = 0;
  try
  {
    std::vector<VectorFeature> batch;
    while ( reader.nextBatch( batch, 2048 ) || !batch.empty() )
    {
      if ( progress && progress->cancelFlag && progress->cancelFlag->load() )
      {
        writer.cancel();
        throw GeoError( ErrorCode::Cancelled, "vectorConvert: cancelled by caller" );
      }
      for ( const VectorFeature &feature : batch )
      {
        writer.writeFeature( feature.attributes, feature.geometryWkt );
        ++featureCount;
      }
      if ( progress && progress->report )
        progress->report( -1.0, "converted " + std::to_string( featureCount ) + " features" );
      batch.clear();
    }
    writer.finalize();
  }
  catch ( ... )
  {
    writer.cancel();
    throw;
  }
  result["feature_count"] = featureCount;
  if ( target )
    result["target_crs"] = target->authid();
  return result;
}

} // namespace sicnu::geo
