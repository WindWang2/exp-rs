// src/operators/runtime/tile_inference_engine.cpp
#include "operators/runtime/tile_inference_engine.h"
#include "geospatial/crs/crs_policy.h"

#include "operators/runtime/eo_preflight.h"
#include "operators/runtime/execution_contract.h"
#include "operators/runtime/forward_cancel_bridge.h"
#include "operators/runtime/model_publish.h"
#include "operators/framework/artifact_digest.h"
#include "operators/framework/bounded_math.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "data/raster/gdal_multiband_block_stream.h"

#include "rs_classification_utils.h"

#include <gdal.h>
#include <ogr_spatialref.h>

#include <opencv2/imgproc.hpp>

#include <json/json.h>

#include <array>
#include <cstring>
#include <map>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

namespace sicnu::operators::runtime {

// sicnu::operators::ErrorCode (free enum in rs_operator_error.h, visible via
// the parent namespace).

/// R30-T02 (WP08): the tile grid's total count, computed in 64-bit and
/// typed-refused ABOVE INT_MAX before anything is allocated. A sparse VRT
/// can declare huge dimensions for free; the engines used to materialize
/// one CoreTile (16 B) per grid cell up front and truncate the count into
/// an int — a hostile grid committed gigabytes of scheduling metadata
/// before the first window read. Stats and progress report tiles as int,
/// so anything above INT_MAX can neither be reported nor scheduled.
/// #2087: declared in the header and shared with the detection engine —
/// ONE authority for the schedulable-grid bound, no drifting copies.
int checkedTileCount( int rasterW, int rasterH, int tileSize )
{
  // R1 review (public API): the division is guarded — the engines always
  // clamp through effectiveTileSize (>= 1), but this is now a shared header
  // authority and a hand-built caller must not reach a division by zero.
  if ( tileSize < 1 )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "checkedTileCount requires tileSize >= 1 (got "
                             + std::to_string( tileSize ) + ")" );
  const std::int64_t gridX =
    ( static_cast<std::int64_t>( rasterW ) + tileSize - 1 ) / tileSize;
  const std::int64_t gridY =
    ( static_cast<std::int64_t>( rasterH ) + tileSize - 1 ) / tileSize;
  const std::optional<std::int64_t> total = checkedMul( gridX, gridY );
  if ( !total || *total > static_cast<std::int64_t>( std::numeric_limits<int>::max() ) )
    throw RSOperatorError(
      ErrorCode::InvalidInputData,
      "the tile grid over this raster needs "
        + ( total ? std::to_string( *total ) : std::string( "more than 2^63" ) )
        + " tiles (raster " + std::to_string( rasterW ) + "x" + std::to_string( rasterH )
        + " at tile " + std::to_string( tileSize )
        + " px), above the schedulable bound of 2147483647 — raise the tile size or crop "
          "the raster extent" );
  return static_cast<int>( *total );
}

namespace {

constexpr int kMinTileSize = 16;
constexpr int kDefaultTileSize = 512;

/// #1044: window-side bound shared by both engines. tileSize/halo/pad all
/// enter the per-tile window allocation, so the side is computed in int64
/// and typed-refused BEFORE any buffer is sized — an assert cannot protect a
/// release build, and a hand-built ModelInfo bypasses the catalog ceilings.
std::int64_t checkedWindowSide( int tileSize, int halo, int pad,
                                const std::string &feedName = std::string() )
{
  const std::int64_t side = static_cast<std::int64_t>( tileSize )
                              + 2 * static_cast<std::int64_t>( halo )
                              + 2 * static_cast<std::int64_t>( pad );
  if ( side > kMaxWindowPx )
    throw RSOperatorError(
      ErrorCode::InvalidParameter,
      ( feedName.empty() ? std::string() : "feed '" + feedName + "': " )
        + "the inference window side tile+2*halo+2*pad = " + std::to_string( tileSize ) + "+2*"
        + std::to_string( halo ) + "+2*" + std::to_string( pad ) + " = "
        + std::to_string( side ) + " px exceeds the window bound of "
        + std::to_string( kMaxWindowPx )
        + " px — the window buffer would be memory-unbounded (reduce tile_size, halo or "
          "preprocess.pad)" );
  return side;
}

/// #1044: window-buffer budget — side² × channels float elements, computed
/// in 64-bit and refused above kMaxWindowFloats before the allocation. The
/// window is materialized outside the OOM ladder, so an oversized request
/// must be a typed refusal, not a std::bad_alloc.
std::size_t checkedWindowFloats( std::int64_t side, std::int64_t channels,
                                 const std::string &feedName = std::string() )
{
  const std::optional<std::int64_t> side64 = checkedMul( side, side );
  const std::optional<std::int64_t> floats = side64 ? checkedMul( *side64, channels )
                                                    : std::nullopt;
  if ( !floats || *floats > static_cast<std::int64_t>( kMaxWindowFloats ) )
    throw RSOperatorError(
      ErrorCode::InvalidParameter,
      ( feedName.empty() ? std::string() : "feed '" + feedName + "': " )
        + "the inference window needs " + ( floats ? std::to_string( *floats )
                                                   : std::string( "more than 2^63" ) )
        + " float elements (side " + std::to_string( side ) + " × channels "
        + std::to_string( channels ) + "), above the "
        + std::to_string( kMaxWindowFloats )
        + "-element window budget — reduce tile_size, halo, preprocess.pad or the fed "
          "channel count" );
  return static_cast<std::size_t>( *floats );
}

struct CoreTile
{
  int x = 0;
  int y = 0;
  int w = 0;
  int h = 0;
};

/// Read a halo-extended window as BIP floats, padding fully out-of-raster
/// regions with NaN. readWindowBip clamps to the raster extent itself, but
/// requires non-negative offsets, so left/top overhang is shifted here.
bool readBipWindow( const GdalDatasetWrapper &ds, const std::vector<int> &bands,
                    int winX, int winY, int winW, int winH, float *buffer )
{
  // The window may extend past the raster left/top/inside edges (negative
  // winX/winY from halo, or a right/bottom overhang). Fill NaN, then place
  // the clamped read at its shifted offset so the engine sees the window's
  // true geometry (halo rows/cols are NaN where outside the raster).
  std::fill( buffer, buffer + static_cast<std::size_t>( winW ) * winH * bands.size(),
             std::numeric_limits<float>::quiet_NaN() );
  const int ix0 = std::max( 0, winX );
  const int iy0 = std::max( 0, winY );
  // winX + winW overflows int on a near-INT_MAX sparse grid: narrow after a
  // 64-bit clamp, never before.
  const int ix1 = static_cast<int>(
    std::min<std::int64_t>( ds.width(), static_cast<std::int64_t>( winX ) + winW ) );
  const int iy1 = static_cast<int>(
    std::min<std::int64_t>( ds.height(), static_cast<std::int64_t>( winY ) + winH ) );
  const int iw = ix1 - ix0;
  const int ih = iy1 - iy0;
  if ( iw <= 0 || ih <= 0 )
    return true; // fully outside — NaN padding stands
  // Read the clamped region into a temp and scatter it into the window at
  // the shifted offset — never via buffer itself which would require a risky
  // in-place shift + stale-region clear.
  const std::size_t bandCount = bands.size();
  std::vector<float> temp( static_cast<std::size_t>( iw ) * ih * bandCount );
  if ( !ds.readWindowBip( bands, ix0, iy0, iw, ih, temp.data() ) )
    return false;
  const int shiftCols = ix0 - winX;
  const int shiftRows = iy0 - winY;
  for ( int row = 0; row < ih; ++row )
  {
    const std::size_t dstBase =
      ( static_cast<std::size_t>( row + shiftRows ) * winW + shiftCols ) * bandCount;
    const std::size_t srcBase = static_cast<std::size_t>( row ) * iw * bandCount;
    std::copy( temp.begin() + srcBase,
               temp.begin() + srcBase + static_cast<std::size_t>( iw ) * bandCount,
               buffer + dstBase );
  }
  return true;
}

// --- Platform 8.0 provenance helpers ----------------------------------------
// crsDisplayName and the sidecar publisher moved to model_publish.{h,cpp}
// (completion 13/15): ONE authority shared with the ensemble lanes.

/// Semantic CRS comparison through GDAL (geodetic authority for the
/// co-registration verdict — string equality of WKT would false-negative on
/// formatting). SetFromUserInput accepts WKT AND authority codes
/// ("EPSG:4326"), so callers may hand over either spelling.
/// Returns: 0 = same, 1 = different/unverifiable, -1 = at least one side
/// undeclared.
int compareCrs( const QString &primaryCrs, const QString &otherCrs )
{
  const bool primaryEmpty = primaryCrs.trimmed().isEmpty();
  const bool otherEmpty = otherCrs.trimmed().isEmpty();
  if ( primaryEmpty && otherEmpty )
    return 0; // nothing declared on either side — nothing to disagree about
  if ( primaryEmpty || otherEmpty )
    return -1;
  OGRSpatialReference primary;
  OGRSpatialReference other;
  // Dataset-carried projections are untrusted input — RIO-12: never let a
  // CRS string fetch a URL or open a file.
  if ( sicnu::geo::osrSetFromUserInputNoNetworkNoFile(
           OGRSpatialReference::ToHandle( &primary ), primaryCrs.toUtf8().constData() )
       != OGRERR_NONE
       || sicnu::geo::osrSetFromUserInputNoNetworkNoFile(
              OGRSpatialReference::ToHandle( &other ), otherCrs.toUtf8().constData() )
              != OGRERR_NONE )
    return 1; // unparsable declarations cannot be verified equal
  return primary.IsSame( &other ) ? 0 : 1;
}

/// The sidecar publisher moved to model_publish.{h,cpp} (completion 13/15).

/// Platform 10.0: sentinel-aware morphology on a published single-band
/// Labels/Mask product. Streaming pass over full-width row bands read with a
/// 2*radius halo: BOTH morphological operations run over the FULL window
/// (op2 at every core row consumes op1 rows within `radius`, which are exact
/// because the window carries 2*radius of context), so band seams are exact
/// for open/close as well as for single-op erode/dilate. NoData pixels never
/// leak into the min/max neighborhood — a kernel with no valid pixels stays
/// NoData. Rewrites @p stagePath atomically (staged copy + rename) and
/// re-tallies the per-class pixel counts of the PUBLISHED product.
/// Cancellation is polled per row band; memory is O(W x windowRows).
void applyMorphologyPass( const QString &stagePath, const std::string &morphology, int kernel,
                          std::vector<long long> &classPixelCounts,
                          const std::function<bool()> &cancelled )
{
  // [3, 65] odd — the same bound the manifest validator enforces
  // (model_catalog: "the streaming window memory scales with the kernel
  // edge"). The runtime re-checks because the pass is a scan of full-width
  // row bands whose window rows scale with the kernel: an unbounded kernel
  // arriving past a non-catalog contract path would turn one model setting
  // into an unbounded memory/time sink. 2*radius rows per band are bounded
  // by the same 65-edge the window sizing below assumes.
  if ( kernel < 3 || kernel % 2 == 0 || kernel > 65 )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "morphology kernel must be odd and in [3, 65], got "
                             + std::to_string( kernel ) );
  if ( cancelled && cancelled() )
    throw RSOperatorError( ErrorCode::Cancelled, "morphology pass cancelled before the scan" );
  GDALAllRegister();
  GDALDatasetH src = GDALOpen( stagePath.toUtf8().constData(), GA_ReadOnly );
  if ( !src )
    throw RSOperatorError( ErrorCode::GdalError,
                           "morphology pass could not reopen the staged product: "
                             + stagePath.toStdString() );
  // RAII: every early throw (bad band, allocation failure, cancellation) must
  // not leak the reopened product. The destructor is the only closer of src.
  struct SrcGuard
  {
    GDALDatasetH handle;
    ~SrcGuard()
    {
      if ( handle )
        GDALClose( handle );
    }
  } srcGuard{ src };
  GDALRasterBandH band = GDALGetRasterBand( src, 1 );
  const int width = GDALGetRasterBandXSize( band );
  const int height = GDALGetRasterBandYSize( band );
  const GDALDataType dtype = GDALGetRasterDataType( band );
  int hasNoData = 0;
  const double noData = GDALGetRasterNoDataValue( band, &hasNoData );
  const QString morphStage = stagePath + QStringLiteral( ".morph~" );
  // The re-tally REPLACES the pre-morphology counts (they describe a product
  // that is about to stop existing); keep the original width so a run whose
  // highest classes vanish still reports zeroed slots, never a shorter
  // vector than the class vocabulary.
  const std::size_t tallyWidth = std::max<std::size_t>( 1, classPixelCounts.size() );
  classPixelCounts.assign( tallyWidth, 0 );
  // Every exit after GDALCreate must not strand the .morph~ intermediate:
  // close the datasets, drop the stage, then throw (publication never
  // happened, so the caller's own failure cleanup still applies).
  // Preserve the publication encoding of the stage (tiled + compressed) and
  // its dataset metadata (SICNU_CLASS_PALETTE / SICNU_CLASS_NAMES / heads) —
  // a morphology run must publish the same product a plain run would.
  const char *createOptions[] = { "TILED=YES", "BLOCKXSIZE=256", "BLOCKYSIZE=256",
                                  "COMPRESS=LZW", nullptr };
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  GDALDatasetH dst = GDALCreate( driver, morphStage.toUtf8().constData(), width, height, 1,
                                 dtype, const_cast<char **>( createOptions ) );
  if ( !dst )
  {
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "morphology pass could not stage the output: "
                             + morphStage.toStdString() );
  }
  // Every failure exit below must not strand the .morph~ intermediate:
  // close both datasets, drop the stage file, then throw — publication never
  // happened, so the caller's own failure cleanup still governs its stage.
  auto failMorphology = [ & ]( ErrorCode code, const std::string &what ) {
    GDALClose( dst );
    dst = nullptr;
    QFile::remove( morphStage );
    throw RSOperatorError( code, what );
  };
  GDALRasterBandH dstBand = GDALGetRasterBand( dst, 1 );
  if ( !dstBand )
    failMorphology( ErrorCode::FileNotWritable,
                    "morphology pass staged product carries no writable band" );
  if ( hasNoData )
    GDALSetRasterNoDataValue( dstBand, noData );
  double gt[6] = { 0, 1, 0, 0, 0, 1 };
  if ( GDALGetGeoTransform( src, gt ) == CE_None )
    GDALSetGeoTransform( dst, gt );
  if ( const char *wkt = GDALGetProjectionRef( src ); wkt && *wkt )
    GDALSetProjection( dst, wkt );
  if ( CSLConstList meta = GDALGetMetadata( src, "" ); meta )
  {
    // Copy item-by-item: entries are "KEY=VALUE" strings in a const list.
    for ( const char *const *entry = meta; entry && *entry; ++entry )
    {
      const std::string kv = *entry;
      const std::string::size_type eq = kv.find( '=' );
      if ( eq != std::string::npos && eq > 0 )
        GDALSetMetadataItem( dst, kv.substr( 0, eq ).c_str(), kv.substr( eq + 1 ).c_str(), "" );
    }
  }

  const int radius = kernel / 2;
  const bool twoOp = morphology == "open" || morphology == "close";
  const int halo = 2 * radius; // op2 needs op1 rows within radius of the core
  const int firstOp = morphology == "dilate" || morphology == "close" ? 1 : -1; // +1 dilate
  const int secondOp = -firstOp;
  const float sentinel = hasNoData ? static_cast<float>( noData )
                                   : std::numeric_limits<float>::quiet_NaN();

  // Full-width row bands; bound the window to ~8M floats (kernel <= 65 is
  // manifest-validated, so the 2*halo rows stay a small multiple of that).
  const std::int64_t maxWindowPixels = 8LL * 1024 * 1024;
  int rowsPerBand = std::max( 1, static_cast<int>( maxWindowPixels / std::max( 1, width ) ) );
  rowsPerBand = std::max( rowsPerBand, 2 * halo + 1 );
  // …but the exactness floor (2*halo+1 rows) breaks the cap for very WIDE
  // rasters: width × (2*halo+1) floats used to be allocated no matter how
  // large the product grew — the ~8M bound simply did not hold. Beyond the
  // budget the honest answer is a typed refusal (a column-striping pass
  // with kernel-column halo would be the capability-preserving extension;
  // silently allocating unbounded memory is never one). The refusal rides
  // failMorphology (X-EN-01-F01): the .morph~ stage exists by now, and a
  // bare throw here used to bypass the cleanup and strand the intermediate
  // file plus the open dataset handle.
  if ( static_cast<std::int64_t>( width ) * rowsPerBand > maxWindowPixels )
    failMorphology(
      ErrorCode::InvalidInputData,
      "raster width " + std::to_string( width ) + " with morphology kernel "
        + std::to_string( kernel ) + " needs a " + std::to_string( rowsPerBand )
        + "-row window above the streaming budget (" + std::to_string( maxWindowPixels )
        + " floats); strip the raster or shrink the kernel" );

  std::vector<float> window;
  auto morphOp = [ & ]( std::vector<float> &data, int w, int h, int op ) {
    // op +1: dilate (max), -1: erode (min); sentinel-aware, in place.
    std::vector<float> out( static_cast<std::size_t>( w ) * h, 0.0f );
    for ( int y = 0; y < h; ++y )
      for ( int x = 0; x < w; ++x )
      {
        bool anyValid = false;
        float bestv = 0.0f;
        for ( int dy = -radius; dy <= radius; ++dy )
        {
          const int yy = y + dy;
          if ( yy < 0 || yy >= h )
            continue;
          for ( int dx = -radius; dx <= radius; ++dx )
          {
            const int xx = x + dx;
            if ( xx < 0 || xx >= w )
              continue;
            const float v = data[static_cast<std::size_t>( yy ) * w + xx];
            if ( hasNoData && v == sentinel )
              continue;
            if ( !anyValid )
            {
              anyValid = true;
              bestv = v;
              continue;
            }
            bestv = op > 0 ? std::max( bestv, v ) : std::min( bestv, v );
          }
        }
        out[static_cast<std::size_t>( y ) * w + x] = anyValid ? bestv : sentinel;
      }
    data.swap( out );
  };

  for ( int coreY = 0; coreY < height; coreY += rowsPerBand )
  {
    if ( cancelled && cancelled() )
      failMorphology( ErrorCode::Cancelled, "morphology pass cancelled mid-scan" );
    const int coreH = std::min( rowsPerBand, height - coreY );
    const int winY = std::max( 0, coreY - halo );
    const int winH = std::min( height, coreY + coreH + halo ) - winY;
    window.assign( static_cast<std::size_t>( width ) * winH, 0.0f );
    if ( GDALRasterIO( band, GF_Read, 0, winY, width, winH, window.data(), width, winH,
                       GDT_Float32, 0, 0 ) != CE_None )
      failMorphology( ErrorCode::GdalError, "morphology pass failed to read a window" );
    // Both ops over the FULL window: op1 at core±radius rows is exact (they
    // have radius context inside the 2*radius-halo window), so op2 at core
    // rows consumes exact values. Band seams are exact; only window-edge
    // rows — never written — are inexact.
    morphOp( window, width, winH, firstOp );
    if ( twoOp )
      morphOp( window, width, winH, secondOp );
    const float *coreRows = window.data() + static_cast<std::size_t>( coreY - winY ) * width;
    if ( GDALRasterIO( dstBand, GF_Write, 0, coreY, width, coreH,
                       const_cast<float *>( coreRows ), width, coreH, GDT_Float32, 0, 0 )
         != CE_None )
      failMorphology( ErrorCode::FileNotWritable,
                      "morphology pass failed to write a window" );
    // Re-tally the per-class counts of the PUBLISHED product (pre-morphology
    // tallies would misdescribe it).
    for ( int y = 0; y < coreH; ++y )
      for ( int x = 0; x < width; ++x )
      {
        const float v = coreRows[static_cast<std::size_t>( y ) * width + x];
        if ( hasNoData && v == sentinel )
          continue;
        if ( v >= 0.0f && v == std::floor( v ) )
        {
          const std::size_t cls = static_cast<std::size_t>( v );
          if ( classPixelCounts.size() <= cls )
            classPixelCounts.resize( cls + 1, 0 );
          classPixelCounts[cls]++;
        }
      }
  }
  // A delayed flush failure must never rename a truncated product into the
  // published path (GDALClose returns the flush verdict).
  if ( GDALClose( dst ) != CE_None )
  {
    dst = nullptr;
    QFile::remove( morphStage );
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "morphology pass could not finalize its staged product" );
  }
  dst = nullptr;
  // src is closed by SrcGuard (read-only; its close verdict cannot truncate
  // the published product).
  QFile::remove( stagePath );
  if ( !QFile::rename( morphStage, stagePath ) )
  {
    QFile::remove( morphStage );
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "morphology pass could not publish the staged product" );
  }
}

/// Builds the shared provenance document body for one engine run (everything
/// the caller needs to reproduce the run's semantics). Fields the run cannot
/// know stay absent — truthful provenance, never placeholders. R30-T02
/// (WP11): postprocess/blend claims come from the RESOLVED contract — a
/// product claims exactly what executed, never what the manifest declared.
Json::Value buildProvenanceDocument( const ModelInfo &model, const ModelRuntimePtr &runtime,
                                     const TileInferenceStats &stats,
                                     const std::string &outputModeNote,
                                     const ResolvedExecutionContract &contract )
{
  Json::Value prov( Json::objectValue );
  prov["schema"] = "exp-rs-prov/1";

  Json::Value modelJson( Json::objectValue );
  modelJson["name"] = model.name;
  if ( !model.id.empty() )
    modelJson["id"] = model.id;
  if ( !model.modelVersion.empty() )
    modelJson["version"] = model.modelVersion;
  modelJson["identity_tag"] = model.identityTag();
  if ( !model.contentDigest.empty() )
    modelJson["content_digest"] = model.contentDigest;
  // Platform 9.0 (M7/M8): the whole-package digest when the model ships one.
  if ( !model.packageDigest.empty() )
    modelJson["package_digest"] = model.packageDigest;
  modelJson["framework"] = model.framework;
  // Task intent travels with the identity — the detection sidecar and the
  // scene artifact record the same field (provenance parity): the sidecar
  // names WHAT KIND of product this is. Truthful absence when undeclared.
  if ( !model.task.empty() )
    modelJson["task"] = model.task;
  if ( !model.sourceManifest.empty() )
    modelJson["source_manifest"] = model.sourceManifest;
  if ( !model.license.empty() )
    modelJson["license"] = model.license;
  prov["model"] = modelJson;

  Json::Value execution( Json::objectValue );
  if ( runtime )
  {
    execution["backend"] = runtime->backendName();
    execution["device"] = runtime->deviceName();
    // Platform 9.0 (M8) execution identity: the execution provider that was
    // engaged and the backend library version — reproducibility can name the
    // exact software that ran, honestly ("" stays absent).
    const ProviderRuntimeDetails details = runtime->providerDetails();
    if ( !details.executionProvider.empty() )
      execution["execution_provider"] = details.executionProvider;
    if ( !details.runtimeVersion.empty() )
      execution["runtime_version"] = details.runtimeVersion;
  }
  execution["tile_size"] = stats.tileSize;
  execution["halo"] = stats.halo;
  execution["batch_size"] = stats.batchSize;
  execution["tiles_planned"] = stats.tilesPlanned;
  execution["tiles_processed"] = stats.tilesProcessed;
  execution["tiles_skipped_nodata"] = stats.tilesSkippedNoData;
  if ( stats.batchReductions > 0 )
    execution["batch_reductions"] = stats.batchReductions;
  if ( !outputModeNote.empty() )
    execution["output_mode"] = outputModeNote;
  // Platform 9.0 (M5/B5): the resolved blend method is part of the output
  // identity — a blended and a hard-stitched product are different products.
  // R30-T02 (WP11): claimed from the RESOLVED blend, so a request-level
  // blend=none override over a feather manifest no longer claims feather.
  if ( contract.blend == TileBlend::Feather )
    execution["blend"] = "feather";
  // Platform 10.0: the effective preprocess/postprocess extensions are part
  // of the output identity — a calibrated and an uncalibrated product are
  // different products, and the difference must be auditable. R30-T02
  // (WP11): calibration/morphology are claimed only when the unified
  // contract resolved them to ACTUALLY EXECUTE on this lane.
  if ( model.preprocess.offset != 0.0 )
    execution["preprocess_offset"] = model.preprocess.offset;
  if ( contract.calibrationExecutes )
    execution["calibration_temperature"] = model.postprocess.calibrationTemperature;
  if ( contract.morphologyExecutes && !model.postprocess.morphology.empty() )
  {
    execution["morphology"] = model.postprocess.morphology;
    execution["morphology_kernel_px"] = model.postprocess.morphologyKernelPx;
  }
  prov["execution"] = execution;

  Json::Value inputs( Json::arrayValue );
  for ( const GridProvenance &grid : stats.inputGrids )
  {
    Json::Value input( Json::objectValue );
    input["name"] = grid.name;
    input["path"] = grid.path;
    if ( !grid.preparedFrom.empty() )
    {
      Json::Value prepared( Json::arrayValue );
      for ( const std::string &origin : grid.preparedFrom )
        prepared.append( origin );
      input["prepared_from"] = prepared;
    }
    if ( !grid.crs.empty() )
      input["crs"] = grid.crs;
    input["crs_verified"] = grid.crsVerified;
    input["width"] = grid.width;
    input["height"] = grid.height;
    if ( grid.frames > 1 )
      input["frames"] = grid.frames;
    // Platform 9.0 (M3): effective preprocess + identity fingerprint — the
    // reproduction record states what preprocessed this feed and what the
    // fed raster was fingerprinted as.
    if ( !grid.preprocessNote.empty() )
      input["preprocess"] = grid.preprocessNote;
    if ( grid.fingerprint.isObject() )
      input["fingerprint"] = grid.fingerprint;
    inputs.append( input );
  }
  prov["inputs"] = inputs;

  Json::Value output( Json::objectValue );
  output["bands"] = stats.outBands;
  output["width"] = stats.outWidth;
  output["height"] = stats.outHeight;
  Json::Value heads( Json::arrayValue );
  for ( int channels : stats.headChannels )
    heads.append( channels );
  if ( !stats.headChannels.empty() )
    output["head_channels"] = heads;
  // Platform 9.0 (M6): per-product-class pixel metadata for Labels/Mask.
  if ( !stats.classPixelCounts.empty() )
  {
    Json::Value counts( Json::arrayValue );
    for ( long long pixels : stats.classPixelCounts )
      counts.append( static_cast<Json::Int64>( pixels ) );
    output["class_pixel_counts"] = counts;
    // Names index the counts only when no remap reorders the product domain.
    if ( !model.output.classes.empty() && model.postprocess.classMapping.empty() )
    {
      Json::Value names( Json::arrayValue );
      for ( const std::string &cls : model.output.classes )
        names.append( cls );
      output["classes"] = names;
    }
  }
  prov["output"] = output;

  prov["created_utc"] =
    QDateTime::currentDateTimeUtc().toString( Qt::ISODateWithMs ).toStdString();
  return prov;
}

/// mask_threshold binarizes CLASS-PROBABILITY planes only. The manifest's
/// confidence-semantics contract is explicit: "Consumers must not threshold
/// across semantics" — uncertainty, embedding, detection and auxiliary
/// heads pass through untouched, whatever the postprocess block says
/// (risk B5).
///
/// The role is looked up BY NAME against output.heads[], never by index:
/// manifest validation only pins heads[0] to tensorNames[0], so a positional
/// lookup can gate the wrong head's planes (review R1-F3). A head with no
/// matching contract entry is UNDECLARED: thresholding it would assume
/// probability semantics the manifest never states, so undeclared heads are
/// NOT thresholdable (R1-F9) — except in the legacy flat shape, where heads
/// is empty and the flat output block carries segmentation semantics.
bool headRoleIsThresholdable( const std::vector<ModelHeadContract> &heads,
                              const std::string &headName )
{
  if ( heads.empty() )
    return true; // legacy flat head: segmentation semantics
  for ( const ModelHeadContract &head : heads )
  {
    if ( head.name == headName )
      return head.role.empty() || head.role == "segmentation"
             || head.role == "classification";
  }
  return false; // undeclared head: no thresholding
}

} // namespace

TileInferenceEngine::TileInferenceEngine( ModelInfo model, ModelRuntimePtr runtime )
    : m_model( std::move( model ) ), m_runtime( std::move( runtime ) )
{
}

int TileInferenceEngine::effectiveTileSize( const ModelInfo &model )
{
  int tile = model.tiling.tileSize;
  if ( tile <= 0 && model.input.width > 0 )
    tile = model.input.width; // fixed graph input ⇒ tiles at the input size
  if ( tile <= 0 )
    tile = kDefaultTileSize;
  return std::max( kMinTileSize, tile );
}

int TileInferenceEngine::effectiveHalo( const ModelInfo &model )
{
  return model.tiling.halo > 0 ? model.tiling.halo : model.tiling.overlap / 2;
}

std::string TileInferenceEngine::inputDTypeMismatch( const ModelInfo &model,
                                                     const std::vector<int> &bands,
                                                     const std::function<int( int )> &bandDataType )
{
  if ( model.input.dtype.empty() || bands.empty() )
    return {};
  static const std::map<std::string, int> kAccepted = {
    { "float32", GDT_Float32 }, { "float64", GDT_Float64 },
    { "float16", GDT_Float32 }, { "uint16", GDT_UInt16 },
    { "int16", GDT_Int16 },     { "uint8", GDT_Byte },
    { "int32", GDT_Int32 },     { "uint32", GDT_UInt32 },
  };
  const auto accepted = kAccepted.find( model.input.dtype );
  if ( accepted == kAccepted.end() )
    return "model manifest declares unsupported input dtype '" + model.input.dtype + "'";
  for ( int band : bands )
  {
    const int rasterType = bandDataType( band );
    if ( rasterType != accepted->second )
      return "model manifest requires input dtype '" + model.input.dtype
               + "' but the raster band " + std::to_string( band ) + " has GDAL type "
               + std::to_string( rasterType )
               + " (convert the raster or update the manifest)";
  }
  return {};
}

std::string TileInferenceEngine::missingOutputTensor( const ModelInfo &model,
                                                      const std::vector<std::string> &graphOutputNames )
{
  if ( model.output.tensorNames.empty() )
    return {};
  if ( graphOutputNames.empty() )
    return {}; // runtime cannot enumerate outputs — contract stays advisory
  for ( const auto &declared : model.output.tensorNames )
  {
    if ( std::find( graphOutputNames.begin(), graphOutputNames.end(), declared )
         == graphOutputNames.end() )
    {
      std::string available;
      for ( const auto &name : graphOutputNames )
        available += ( available.empty() ? "" : ", " ) + name;
      return "model manifest declares output tensor '" + declared
               + "' but the loaded graph provides only: " + available;
    }
  }
  return {};
}

std::string TileInferenceEngine::outputTypeMismatch( int outputCvType, const std::string &tensorName )
{
  if ( outputCvType == CV_32F )
    return {};
  // Mnemonic for the common depths keeps the message readable; quantized
  // (8U/16U) heads are rejected until a dequantizing write path exists (#690).
  const char *depthName = nullptr;
  switch ( outputCvType )
  {
    case CV_8U: depthName = "CV_8U"; break;
    case CV_8S: depthName = "CV_8S"; break;
    case CV_16U: depthName = "CV_16U"; break;
    case CV_16S: depthName = "CV_16S"; break;
    case CV_32S: depthName = "CV_32S"; break;
    case CV_64F: depthName = "CV_64F"; break;
    case CV_16F: depthName = "CV_16F"; break;
    default: break; // the numeric type is authoritative for exotic combos
  }
  std::string actual = std::to_string( outputCvType );
  if ( depthName )
    actual += std::string( " (" ) + depthName + ")";
  return "model output tensor '" + ( tensorName.empty() ? std::string( "<default>" ) : tensorName )
           + "' has OpenCV type " + actual
           + " but the raster writer emits float32: expected CV_32F (type 5)";
}

std::string TileInferenceEngine::classesChannelMismatch( const ModelInfo &model, int outputChannels,
                                                         const std::string &tensorName )
{
  // Heterogeneous multi-head manifests declare classes PER HEAD: validating
  // every head against the flat output.classes (heads[0]'s mirror) rejected
  // legitimate heads. Resolve the head by tensor name first, then fall back
  // to the flat legacy schema.
  std::size_t declared = model.output.classes.size();
  for ( const ModelHeadContract &head : model.output.heads )
  {
    if ( !head.classes.empty()
         && ( head.name == tensorName
              || ( tensorName.empty() && &head == &model.output.heads.front() ) ) )
    {
      declared = head.classes.size();
      break;
    }
  }
  if ( declared == 0 || outputChannels == static_cast<int>( declared ) )
    return {};
  return "model output tensor '" + ( tensorName.empty() ? std::string( "<default>" ) : tensorName )
           + "' has " + std::to_string( outputChannels ) + " channel(s) but the manifest declares "
           + std::to_string( declared )
           + " classes (the raster head writes one channel per class)";
}

bool TileInferenceEngine::batchIsAllNoData( const std::vector<int> &validPixelCounts )
{
  if ( validPixelCounts.empty() )
    return false;
  for ( int valid : validPixelCounts )
  {
    if ( valid > 0 )
      return false;
  }
  return true;
}

Json::Value TileInferenceEngine::feedFingerprint( const std::string &path,
                                                  const std::vector<int> &bands,
                                                  std::int64_t contentMaxBytes )
{
  GdalDatasetWrapper ds;
  if ( !ds.open( QString::fromStdString( path ) ) )
    throw RSOperatorError( ErrorCode::GdalError, "failed to open input raster: " + path );

  Json::Value fp( Json::objectValue );
  fp["path"] = path;
  fp["width"] = ds.width();
  fp["height"] = ds.height();
  fp["band_count"] = ds.bandCount();
  Json::Value dtypes( Json::arrayValue );
  for ( int b = 1; b <= ds.bandCount(); ++b )
    dtypes.append( GDALGetDataTypeName(
      static_cast<GDALDataType>( ds.bandDataType( b ) ) ) );
  fp["band_dtypes"] = dtypes;
  const std::array<double, 6> gt = ds.geoTransform();
  Json::Value gtJson( Json::arrayValue );
  for ( int i = 0; i < 6; ++i )
    gtJson.append( gt[static_cast<std::size_t>( i )] );
  fp["geotransform"] = gtJson;
  const QString projection = ds.projection();
  if ( !projection.trimmed().isEmpty() )
    fp["crs"] = crsDisplayName( projection );
  Json::Value selected( Json::arrayValue );
  for ( int band : bands )
    selected.append( band );
  fp["selected_bands"] = selected;

  // Content identity: a real digest when the file fits the bound; an honest
  // size+mtime marker when it does not (never a digest-shaped lie).
  const QFileInfo info( QString::fromStdString( path ) );
  const qint64 bytes = info.size();
  Json::Value content( Json::objectValue );
  content["bytes"] = static_cast<Json::Int64>( bytes );
  if ( bytes >= 0 && bytes <= contentMaxBytes )
  {
    content["sha256"] = sicnu::operators::artifactSha256Hex( path );
  }
  else
  {
    content["reason"] = "file-too-large";
    content["mtime_utc"] =
      info.lastModified().toUTC().toString( Qt::ISODateWithMs ).toStdString();
  }
  fp["content"] = content;
  return fp;
}

// --- Platform 9.0 (M5): feather-weighted tile blending -----------------------

/// Cosine-feather weight for one output pixel of a tile window: 1.0 inside
/// the core, ramping from 1 (core edge) to 0 (window edge) across the halo
/// with a cosine profile. @p distance is how far the pixel lies beyond the
/// core edge in px; @p halo is the ramp width (<=0 → everything is core).
float featherWeight( int distance, int halo )
{
  if ( distance <= 0 )
    return 1.0f;
  if ( distance >= halo )
    return 0.0f;
  // Cosine taper: 1 at the core edge, 0 at the window edge — the overlap
  // contribution fades smoothly with distance from the tile's core.
  const double r = static_cast<double>( distance ) / static_cast<double>( halo );
  constexpr double kPi = 3.14159265358979323846;
  return static_cast<float>( 0.5 * ( 1.0 + std::cos( kPi * r ) ) );
}

/**
 * Feather-weighted tile accumulator (Platform 9.0 M5). The historical stitch
 * crops every tile's halo and writes hard core edges — visible seams where
 * neighboring tiles disagree. With blending, the tile's FULL window
 * prediction (core + halo, i.e. exactly what the model saw) contributes a
 * weighted average: weight 1 in the core, cosine ramp across the halo.
 * Final pixel = Σ(w·v)/Σw over every tile that saw it (NaN predictions are
 * skipped — weight 0 — and a pixel no tile predicted stays NoData).
 *
 * The blend is PER SLOT (#1706): each output band (class plane, uncertainty
 * plane) carries its own weighted-sum AND its own weight ledger, so band s
 * is normalized exactly by the tiles that contributed a finite value to
 * band s. Slots never share buffers — cv::Mat copies alias, one prototype
 * Mat assigned n times is one buffer — and a tile's weight is booked once
 * per slot it feeds, never once for the whole stack.
 *
 * Memory is bounded by a sliding row window of (tile + 2·halo) rows: rows are
 * final once every tile whose halo could reach them has been added, and tiles
 * arrive in row-major order, so rows leave the window monotonically. The
 * accumulator never holds the whole raster.
 */
class FeatherAccumulator
{
  public:
    FeatherAccumulator( int rasterW, int rasterH, int slotCount, int tileSize, int halo,
                        RasterOutputMode mode, float maskThreshold,
                        const std::vector<int> &classMapping, float writeNoData )
        : m_rasterW( rasterW ), m_rasterH( rasterH ), m_slots( std::max( 1, slotCount ) ),
          m_span( std::clamp( tileSize + 2 * std::max( 0, halo ), 1, rasterH ) ),
          m_mode( mode ), m_maskThreshold( maskThreshold ), m_classMapping( classMapping ),
          m_writeNoData( writeNoData )
    {
      // The accumulator keeps slots×span×rasterW×2 float ledgers resident;
      // an N-class head over a wide raster could demand gigabytes with no
      // declared bound. Refuse above a 2 GiB working set.
      constexpr std::uint64_t kMaxFeatherBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;
      const std::uint64_t bytes =
        ( static_cast<std::uint64_t>( m_slots ) * 2ULL + 1ULL ) *
        static_cast<std::uint64_t>( m_span ) *
        static_cast<std::uint64_t>( m_rasterW ) * sizeof( float );
      if ( bytes > kMaxFeatherBytes )
        throw RSOperatorError(
          ErrorCode::InvalidParameter,
          "feather accumulator needs " +
            std::to_string( bytes / ( 1024ULL * 1024ULL ) ) +
            " MiB for " + std::to_string( m_slots ) + " slots over " +
            std::to_string( m_rasterW ) + "x" + std::to_string( m_rasterH ) +
            " (budget 2048 MiB); use blend=none or a smaller class head" );
      resetWindow( 0 );
    }

    int windowTop() const { return m_top; }

    /// Adds one full-window plane (fed-size, core+halo) for one slot. The
    /// window must already cover the tile's affected rows — the engine calls
    /// flushThrough( tile.y - halo ) BEFORE adding, per tile, in row-major
    /// order (rows below tile.y - halo can receive no further contributions).
    /// Platform 9.0 (A4): records the tile's OWN core validity verdict. Cores
    /// are disjoint, so a marked pixel is NoData even where a neighbor's halo
    /// predicted a finite value — blending refines valid pixels only.
    void addInvalidMask( const cv::Mat &invalidMask, const CoreTile &core, int halo )
    {
      for ( int row = 0; row < core.h; ++row )
      {
        const uchar *maskRow = invalidMask.ptr<uchar>( row );
        for ( int col = 0; col < core.w; ++col )
        {
          if ( !maskRow[col] )
            continue;
          const int y = core.y + row;
          const int x = core.x + col;
          if ( y < m_top || y >= m_top + m_span || x < 0 || x >= m_rasterW )
            continue;
          m_invalid.ptr<float>( y - m_top )[x] += 1.0f;
        }
      }
    }

    void add( int slot, const cv::Mat &windowPlane, const CoreTile &core, int halo,
              int windowW, int windowH )
    {
      CV_Assert( slot >= 0 && slot < m_slots );
      // The window prediction may overhang the raster; clip to it.
      const int x0 = std::max( 0, core.x - halo );
      const int y0 = std::max( 0, core.y - halo );
      const int x1 = std::min( m_rasterW, core.x + core.w + halo );
      const int y1 = std::min( m_rasterH, core.y + core.h + halo );
      if ( x0 >= x1 || y0 >= y1 )
        return;
      cv::Mat &sum = m_sum[static_cast<std::size_t>( slot )];
      // #1706: the weight ledger is PER SLOT. add() runs once per class slot
      // per tile; the former single shared m_weight counted every tile's
      // feather weight C times and scaled every band down by C. A per-slot
      // denominator also keeps a band's blend honest when another band's
      // prediction was non-finite at this pixel (that band alone drops the
      // contribution).
      cv::Mat &weight = m_weight[static_cast<std::size_t>( slot )];
      for ( int y = y0; y < y1; ++y )
      {
        const int wy = y - ( core.y - halo ); // window-plane row
        if ( wy < 0 || wy >= windowH )
          continue;
        // Flush-then-add contract made loud (R2 review): the write offset
        // must land inside the sliding window — a caller that ever advanced
        // the window out of contract would otherwise write past the Mats
        // silently (the read side is clamped in flushThrough).
        CV_Assert( y >= m_top && y < m_top + m_span );
        const float *srcRow = windowPlane.ptr<float>( wy );
        float *sumRow = sum.ptr<float>( y - m_top );
        float *weightRow = weight.ptr<float>( y - m_top );
        for ( int x = x0; x < x1; ++x )
        {
          const int wx = x - ( core.x - halo );
          if ( wx < 0 || wx >= windowW )
            continue;
          const float v = srcRow[wx];
          if ( !std::isfinite( v ) )
            continue; // nodata prediction: weight 0, never poisons the average
          // Weight: distance from the CORE rect (per axis), cosine ramp.
          const int dx = std::max( { core.x - x, x - ( core.x + core.w - 1 ), 0 } );
          const int dy = std::max( { core.y - y, y - ( core.y + core.h - 1 ), 0 } );
          const float w = featherWeight( dx, halo ) * featherWeight( dy, halo );
          sumRow[x] += v * w;
          weightRow[x] += w;
        }
      }
    }

    /// Finalizes rows [m_top, rowExclusive) through the writer. The window
    /// never holds more than m_span rows, so the finalize is CLAMPED to the
    /// window bottom — finalizeRows would otherwise read past the Mats if a
    /// caller ever advanced more than one window at once (today the per-tile
    /// and deferred-tile walks advance by at most one tile row, but the bound
    /// is enforced here structurally, not by distant invariants — R1 review).
    /// finish() relies on the deferred-tile walk having advanced the window
    /// for tall NoData tails before the final flush (same bound).
    void flushThrough( int rowExclusive, GdalStreamingOutput &writer )
    {
      const int last = std::min( { rowExclusive, m_rasterH, m_top + m_span } );
      if ( last <= m_top )
        return;
      finalizeRows( m_top, last, writer );
      // The window is a LINEAR offset map: pending row y lives at offset
      // y - m_top. Finalizing [m_top, last) frees the first (last - m_top)
      // offsets, so every still-pending row's data must MOVE UP by the same
      // amount — after the slide the old offsets would name DIFFERENT rows,
      // blending one row's weights/marks into another (R18-B: every feather
      // run taller than one window (tile + 2·halo rows) corrupted its output
      // this way; the M5 regression raster is single-window and never slid).
      const int cleared = std::min( last - m_top, m_span );
      const int keep = m_span - cleared;
      const auto slideUp = [ this, keep, cleared ]( cv::Mat &m ) {
        for ( int row = 0; row < keep; ++row )
          std::memcpy( m.ptr<float>( row ), m.ptr<float>( row + cleared ),
                       static_cast<std::size_t>( m.cols ) * sizeof( float ) );
        m( cv::Range( keep, m_span ), cv::Range::all() ) = 0.0f;
      };
      for ( int s = 0; s < m_slots; ++s )
      {
        slideUp( m_sum[static_cast<std::size_t>( s )] );
        slideUp( m_weight[static_cast<std::size_t>( s )] );
      }
      slideUp( m_invalid );
      m_top = last;
    }

    /// Finalizes everything remaining (end of run).
    void finish( GdalStreamingOutput &writer ) { flushThrough( m_rasterH, writer ); }

  private:
    void resetWindow( int top )
    {
      m_top = top;
      // #1706: every slot owns its OWN sum and weight ledgers. cv::Mat's copy
      // constructor is a refcounted shallow alias, so the former
      // `assign(n, cv::Mat::zeros(...))` pointed all n slots at ONE buffer —
      // multi-class runs then published the class MEAN on every band and
      // argmax = class 0 everywhere. Fresh zeros per slot, never a shared
      // prototype Mat.
      m_sum.assign( static_cast<std::size_t>( m_slots ), cv::Mat() );
      m_weight.assign( static_cast<std::size_t>( m_slots ), cv::Mat() );
      for ( int s = 0; s < m_slots; ++s )
      {
        m_sum[static_cast<std::size_t>( s )] = cv::Mat::zeros( m_span, m_rasterW, CV_32FC1 );
        m_weight[static_cast<std::size_t>( s )] = cv::Mat::zeros( m_span, m_rasterW, CV_32FC1 );
      }
      m_invalid = cv::Mat::zeros( m_span, m_rasterW, CV_32FC1 );
    }

    /// Writes rows [from, to): Probability mode writes every slot as its own
    /// band; derived modes collapse the class slots into ONE band (argmax /
    /// threshold), the class blend happening BEFORE the collapse.
    void finalizeRows( int from, int to, GdalStreamingOutput &writer )
    {
      const int rows = to - from;
      const GdalBlockStream::Tile writeTile{ 0, from, m_rasterW, rows, 0, m_rasterW, rows, 0, 1 };
      if ( m_mode == RasterOutputMode::Probability )
      {
        cv::Mat out( rows, m_rasterW, CV_32FC1 );
        for ( int s = 0; s < m_slots; ++s )
        {
          for ( int r = 0; r < rows; ++r )
          {
            const float *sumRow = m_sum[static_cast<std::size_t>( s )].ptr<float>( r );
            const float *weightRow = m_weight[static_cast<std::size_t>( s )].ptr<float>( r );
            const float *invalidRow = m_invalid.ptr<float>( r );
            float *outRow = out.ptr<float>( r );
            for ( int x = 0; x < m_rasterW; ++x )
              outRow[x] = ( weightRow[x] > 0.0f && invalidRow[x] <= 0.0f )
                            ? sumRow[x] / weightRow[x] : m_writeNoData;
          }
          if ( !writer.writeTile( s + 1, writeTile, out.ptr<float>() ) )
            throw RSOperatorError( ErrorCode::FileNotWritable,
                                   "failed to write blended output rows" );
        }
        return;
      }
      // Derived modes: the class slots are [0, m_classCount); slot
      // m_classCount (when present) is the blended uncertainty band.
      const int classes = m_classCount > 0 ? m_classCount : m_slots;
      const bool hasUncertainty = m_slots > classes;
      cv::Mat derived( rows, m_rasterW, CV_32FC1 );
      for ( int r = 0; r < rows; ++r )
      {
        const float *invalidRow = m_invalid.ptr<float>( r );
        float *outRow = derived.ptr<float>( r );
        for ( int x = 0; x < m_rasterW; ++x )
        {
          if ( invalidRow[x] > 0.0f )
          {
            outRow[x] = m_writeNoData;
            continue;
          }
          int best = 0;
          float bestv = -std::numeric_limits<float>::infinity();
          bool invalid = false;
          for ( int c = 0; c < classes; ++c )
          {
            // #1706: each class band normalizes by ITS OWN denominator; a
            // class whose ledger has no finite contribution at this pixel
            // has no blend to argue with (fail-closed to NoData below —
            // argmax over a partially-defined stack would be fabricated).
            const float w = m_weight[static_cast<std::size_t>( c )].ptr<float>( r )[x];
            if ( !( w > 0.0f ) )
            {
              invalid = true;
              break;
            }
            const float v = m_sum[static_cast<std::size_t>( c )].ptr<float>( r )[x] / w;
            if ( !std::isfinite( v ) )
            {
              invalid = true;
              break;
            }
            if ( v > bestv )
            {
              bestv = v;
              best = c;
            }
          }
          if ( invalid )
          {
            outRow[x] = m_writeNoData;
            continue;
          }
          switch ( m_mode )
          {
            case RasterOutputMode::Labels:
            {
              const int productClass = ( static_cast<std::size_t>( best ) < m_classMapping.size() )
                                         ? m_classMapping[static_cast<std::size_t>( best )]
                                         : best;
              outRow[x] = static_cast<float>( productClass );
              if ( m_classTally && productClass >= 0
                   && static_cast<std::size_t>( productClass ) < m_classTally->size() )
                ( *m_classTally )[static_cast<std::size_t>( productClass )]++;
              break;
            }
            case RasterOutputMode::Mask:
            {
              const float maskValue = ( classes == 1 )
                                        ? ( bestv >= m_maskThreshold ? 1.0f : 0.0f )
                                        : ( best != 0 ? 1.0f : 0.0f );
              outRow[x] = maskValue;
              if ( m_classTally && static_cast<std::size_t>( maskValue ) < m_classTally->size() )
                ( *m_classTally )[static_cast<std::size_t>( maskValue )]++;
              break;
            }
            case RasterOutputMode::Confidence:
              outRow[x] = bestv;
              break;
            default:
              outRow[x] = m_writeNoData;
              break;
          }
        }
      }
      GdalBlockStream::Tile bandTile = writeTile;
      if ( !writer.writeTile( 1, bandTile, derived.ptr<float>() ) )
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "failed to write blended output rows" );
      if ( hasUncertainty )
      {
        cv::Mat unc( rows, m_rasterW, CV_32FC1 );
        for ( int r = 0; r < rows; ++r )
        {
          const float *sumRow = m_sum[static_cast<std::size_t>( classes )].ptr<float>( r );
          const float *weightRow = m_weight[static_cast<std::size_t>( classes )].ptr<float>( r );
          const float *invalidRow = m_invalid.ptr<float>( r );
          float *outRow = unc.ptr<float>( r );
          for ( int x = 0; x < m_rasterW; ++x )
          {
            outRow[x] = ( weightRow[x] > 0.0f && invalidRow[x] <= 0.0f )
                          ? sumRow[x] / weightRow[x] : m_writeNoData;
          }
        }
        if ( !writer.writeTile( 2, bandTile, unc.ptr<float>() ) )
          throw RSOperatorError( ErrorCode::FileNotWritable,
                                 "failed to write blended uncertainty rows" );
      }
    }

    int m_rasterW;
    int m_rasterH;
    int m_slots;
    int m_span;      // window height in rows (tile + 2·halo, clamped to raster)
    int m_top = 0;   // first raster row held by the window
    std::vector<cv::Mat> m_sum;
    /// #1706: per-slot denominators. One shared weight matrix counted each
    /// tile's feather weight once per class slot (C× overcount → every band
    /// scaled by 1/C) and couples bands through shared non-finite drops.
    /// Window-bounded like m_sum: slots × (tile + 2·halo) rows × rasterW.
    std::vector<cv::Mat> m_weight;
    cv::Mat m_invalid; // core-invalid marks (Platform 9.0: NoData wins)
    RasterOutputMode m_mode;
    float m_maskThreshold = 0.5f;
    std::vector<int> m_classMapping;
    float m_writeNoData = std::numeric_limits<float>::quiet_NaN();
    int m_classCount = 0; // derived modes: how many of the slots are head-0 classes
    std::vector<long long> *m_classTally = nullptr; // Platform 9.0 (M6), optional

  public:
    /// Declared by the engine after construction: how many of the slots are
    /// CLASS planes of head 0 (derived modes), enabling the blended collapse.
    void setClassCount( int classes ) { m_classCount = classes; }
    /// Platform 9.0 (M6): shared per-product-class tally (engine-owned,
    /// lives for the whole run).
    void setClassTally( std::vector<long long> *tally ) { m_classTally = tally; }
};

void ensureDerivedModeMatchesHeadContract( const ModelInfo &model, RasterOutputMode mode )
{
  // Derived modes collapse head 0's class planes under probability
  // semantics (argmax / threshold / top-1 band). A typed head whose
  // declared role produces no class planes (embedding / detection /
  // uncertainty / auxiliary) or whose confidence semantics are not
  // probabilities would be collapsed into a fabricated product — the
  // manifest contract says "consumers must not threshold across
  // semantics". Refuse before any compute; legacy flat manifests
  // (no output.heads[]) keep the historical permissive behavior, and a
  // Probability request never collapses anything, so ANY head contract
  // may write its raw stack (the gate is about the derived collapse
  // only — guarding here keeps every call site trivially correct).
  if ( mode == RasterOutputMode::Probability || model.output.heads.empty() )
    return;
  const ModelHeadContract &head = model.output.heads.front();
  const bool classPlanes = head.role == "segmentation" || head.role == "classification";
  if ( !classPlanes )
    throw RSOperatorError(
      ErrorCode::InvalidInputData,
      "derived output.format collapses head 0's class planes, but head '" + head.name
        + "' of model '" + model.name + "' declares role '" + head.role
        + "' — declare a segmentation/classification head or write the probability stack "
          "and derive from it afterwards" );
  // labels=argmax is order-preserving on logits (monotonic map), so a
  // logit head may still produce a label raster; mask/confidence
  // consume the [0,1] probability value itself, and "distance"
  // (smaller = closer) inverts argmax outright.
  if ( head.confidence == "distance"
       || ( head.confidence == "logit" && mode != RasterOutputMode::Labels ) )
    throw RSOperatorError(
      ErrorCode::InvalidInputData,
      "derived output.format consumes [0,1] class probabilities, but head '" + head.name
        + "' of model '" + model.name + "' declares confidence '" + head.confidence
        + "' — write the raw stack or declare probability semantics" );
}

TileInferenceStats TileInferenceEngine::run( const std::string &inputPath,
                                             const std::vector<int> &bands,
                                             const std::string &outputPath,
                                             RSOperatorContext &context )
{
  return run( inputPath, bands, outputPath, context, TileInferenceRunOptions{} );
}

TileInferenceStats TileInferenceEngine::run( const std::string &inputPath,
                                             const std::vector<int> &bands,
                                             const std::string &outputPath,
                                             RSOperatorContext &context,
                                             const TileInferenceRunOptions &options )
{
  if ( !m_runtime )
    throw RSOperatorError( ErrorCode::ComputationError, "tile inference engine has no runtime session" );

  // R30-T02 (WP01): the unified execution-contract resolver owns every
  // manifest+request gate this engine used to check inline (per-input
  // preprocess overrides, pad/clamp lane support, derived-mode conflicts,
  // head contracts, the Labels class domain, morphology/calibration
  // execution and the blend contract). The inference PLAN feeds the same
  // resolver, so a refusal can never disagree between plan and run.
  const ResolvedExecutionContract contract = enforceExecutionContract(
    m_model, InferenceLane::SingleInputRaster, options.outputMode, options.blend );
  const RasterOutputMode mode = contract.outputMode;
  // R30-T02 (WP05): forwards THIS run issues become cancellable mid-pass on
  // providers that support per-invocation interruption; coarse providers
  // keep batch-boundary cancellation (the tile loop polls the context).
  const ForwardCancelBridge cancelBridge( m_runtime, context );

  // Manifest output.tensor_names contract (#705): every declared name must
  // exist in the loaded graph; the first declared name selects the head the
  // engine consumes. Skipped when the runtime cannot enumerate its outputs.
  // Platform 3.0 multi-head: when the runtime can enumerate its outputs, ALL
  // declared tensor names are consumed and their channels stacked in manifest
  // order. Without enumeration the contract stays advisory and only the first
  // declared name (or the default head) is used — the historical behavior.
  std::vector<std::string> headNames;
  if ( !m_model.output.tensorNames.empty() )
  {
    if ( const std::string missing = missingOutputTensor( m_model, m_runtime->outputTensorNames() );
         !missing.empty() )
      throw RSOperatorError( ErrorCode::InvalidInputData, missing );
    if ( m_runtime->outputTensorNames().empty() )
      headNames = { m_model.output.tensorNames.front() };
    else
      headNames = m_model.output.tensorNames;
  }
  else
  {
    headNames = { std::string() };
  }
  const std::string uncertainty = uncertaintyMethod( m_model );

  // Platform 4.0 derived output modes. Every derived-mode CONFLICT (multi
  // head, uncertainty, head contract, mask_threshold, morphology,
  // calibration, the Labels class domain) is resolved by the unified
  // contract resolver above — this block only computes the WRITER geometry.
  int writeBands = 0;      // resolved when the writer is created
  int writeType = 6;       // GDT_Float32; Labels/Mask write Byte/UInt16
  float writeNoData = std::numeric_limits<float>::quiet_NaN();
  if ( mode != RasterOutputMode::Probability )
  {
    switch ( mode )
    {
      case RasterOutputMode::Labels:
      {
        // The writable domain is the PRODUCT classes (after class_mapping),
        // not the model classes: a mapped value >= the NoData sentinel would
        // be clamped into it on write and silently vanish on read. This is
        // the same domain classPixelCounts is allocated with below (F-OPS-1).
        int domainSize = static_cast<int>( m_model.output.classes.size() );
        if ( !m_model.postprocess.classMapping.empty() )
          domainSize = 1 + *std::max_element( m_model.postprocess.classMapping.begin(),
                                              m_model.postprocess.classMapping.end() );
        // domainSize > 65535 is refused by the unified contract resolver
        // before any compute (plan.labels_domain_overflow).
        writeBands = 1;
        writeType = domainSize <= 255 ? /*GDT_Byte*/ 1 : /*GDT_UInt16*/ 2;
        writeNoData = domainSize <= 255 ? 255.0f : 65535.0f;
        break;
      }
      case RasterOutputMode::Mask:
        writeBands = 1;
        writeType = /*GDT_Byte*/ 1;
        writeNoData = 255.0f;
        break;
      case RasterOutputMode::Confidence:
        writeBands = 1;
        writeType = /*GDT_Float32*/ 6;
        writeNoData = std::numeric_limits<float>::quiet_NaN();
        break;
      case RasterOutputMode::Probability:
        break; // unreachable: handled above
    }
  }

  GdalDatasetWrapper ds;
  if ( !ds.open( QString::fromStdString( inputPath ) ) )
    throw RSOperatorError( ErrorCode::GdalError, "failed to open input raster: " + inputPath );
  const int rasterW = ds.width();
  const int rasterH = ds.height();
  const int rasterBands = ds.bandCount();
  if ( rasterW <= 0 || rasterH <= 0 || rasterBands <= 0 )
    throw RSOperatorError( ErrorCode::InvalidInputData, "input raster is empty: " + inputPath );

  std::vector<int> bandList = bands;
  if ( bandList.empty() )
  {
    bandList.resize( rasterBands );
    for ( int i = 0; i < rasterBands; ++i )
      bandList[static_cast<std::size_t>( i )] = i + 1;
  }
  else
  {
    for ( int b : bandList )
    {
      if ( b < 1 || b > rasterBands )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "band " + std::to_string( b ) + " out of range (1.." + std::to_string( rasterBands ) + ")" );
    }
  }
  const int bandCount = static_cast<int>( bandList.size() );
  // CV_MAKETYPE packs the channel count into 9 bits: a >512-band selection
  // (e.g. hyperspectral rasters with bands unset) wraps the cv::Mat type —
  // the Mat then strides garbage and the blob packer reads past the split
  // vector. Typed refusal at the seam (#1044 family).
  if ( bandCount > CV_CN_MAX )
    throw RSOperatorError( ErrorCode::InvalidInputData,
                           "input selection carries " + std::to_string( bandCount )
                             + " bands but cv::Mat supports at most " + std::to_string( CV_CN_MAX )
                             + " channels — declare input.bands to select a subset" );

  // Platform 10.0: EO domain preflight — the manifest's `eo` section is
  // enforced against the input raster BEFORE any tile is read, with the
  // EFFECTIVE band selection so wavelength windows verify the physical bands
  // actually fed (typed refusals; advisories recorded into the run stats).
  if ( m_model.eo.declared )
    m_lastEoPreflight = enforceEoPreflight( m_model, inputPath, bandList ).toJson();

  // Manifest dtype contract (#632/#705): input.dtype must match the raster's
  // actual GDAL type for EVERY band fed to the model (the engine always reads
  // float32; a mismatched dtype silently misnormalizes). Checking band 1
  // alone let mixed-type rasters pass validation and fail only mid-read.
  if ( const std::string dtypeError =
         inputDTypeMismatch( m_model, bandList,
                             [ &ds ]( int band ) { return ds.bandDataType( band ); } );
       !dtypeError.empty() )
    throw RSOperatorError( ErrorCode::InvalidInputData, dtypeError );

  // Manifest band_roles contract (#646): roles feed ranking, but at inference
  // the fed band count must match the declared roles (band i maps to role i,
  // and channel order is the file order - see the blob construction below).
  if ( !m_model.input.bandRoles.empty()
       && m_model.input.bandRoles.size() != static_cast<std::size_t>( bandCount ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "model manifest declares "
                             + std::to_string( m_model.input.bandRoles.size() )
                             + " band roles but " + std::to_string( bandCount )
                             + " bands are fed (pass an explicit band list or fix the manifest)" );

  // Contract check that needs real data: per-channel mean/std must match the
  // bands actually fed to the model.
  const ModelPreprocessContract &pre = m_model.preprocess;
  const bool meanStd = pre.normalize == "mean_std";
  if ( meanStd && !pre.mean.empty() && pre.mean.size() != static_cast<std::size_t>( bandCount ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "preprocess.mean declares " + std::to_string( pre.mean.size() )
                             + " channels but " + std::to_string( bandCount ) + " bands are fed" );
  if ( meanStd && !pre.stdv.empty() && pre.stdv.size() != static_cast<std::size_t>( bandCount ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "preprocess.std declares " + std::to_string( pre.stdv.size() )
                             + " channels but " + std::to_string( bandCount ) + " bands are fed" );

  const int tileSize = std::min( effectiveTileSize( m_model ), std::max( rasterW, rasterH ) );
  const int halo = std::max( 0, effectiveHalo( m_model ) );
  int batchSize = effectiveBatchSize( m_model, ModelRuntimeRegistry::instance().hardware(),
                                      tileSize, bandCount );
  // batchCap is a CAP, never an upgrade: it can only lower the effective
  // batch (memory-pinned runs), keeping the manifest/budget verdict as the
  // upper bound that estimateExecution also admitted on.
  if ( options.batchSizeOverride > 0 )
    batchSize = std::min( batchSize, options.batchSizeOverride );
  batchSize = std::max( 1, batchSize );
  const bool resizeToInput = pre.resize == "to_input" && m_model.input.width > 0 && m_model.input.height > 0;
  const int modelW = resizeToInput ? m_model.input.width : 0;
  const int modelH = resizeToInput ? m_model.input.height : 0;
  const int interp = pre.interpolation == "nearest" ? cv::INTER_NEAREST : cv::INTER_LINEAR;

  // Platform 9.0 (M5): tile output blending — resolved (and halo-checked) by
  // the unified contract resolver above; options.blend (Unset) defers to the
  // manifest's tiling.blend (default none = the historical hard-edge stitch).
  const TileBlend blend = contract.blend;
  // A per-tile binary threshold followed by feather averaging publishes
  // fractional values from a Probability product (mask semantics destroyed).
  // Refuse the combination instead of silently averaging binarized planes.
  if ( blend == TileBlend::Feather && mode == RasterOutputMode::Probability
       && m_model.postprocess.maskThreshold >= 0.0 )
    throw RSOperatorError(
      ErrorCode::InvalidParameter,
      "mask_threshold with feather blending is undefined: per-tile binary masks "
      "would be averaged into fractional probabilities; threshold the blended "
      "product downstream or set blend=none" );

  // Core tile grid over the raster extent.
  // R30-T02 (WP08): the grid count is checked (see checkedTileCount) and the
  // tiles STREAM by index — the whole-raster CoreTile vector is gone, so a
  // huge virtual raster no longer allocates its scheduling metadata before
  // the first window read.
  const int totalTiles = checkedTileCount( rasterW, rasterH, tileSize );
  // R1-1: the grid axes are derived in int64 too — the int add
  // (rasterW + tileSize - 1) overflows before the division on a giant
  // single-axis raster, exactly the shape checkedTileCount guards. Safe to
  // narrow: totalTiles <= INT_MAX already bounds gridX (gridY >= 1).
  const int gridX = static_cast<int>(
    ( static_cast<std::int64_t>( rasterW ) + tileSize - 1 ) / tileSize );
  const auto coreTileAt = [ rasterW, rasterH, tileSize, gridX ]( int index ) {
    const int x = ( index % gridX ) * tileSize;
    const int y = ( index / gridX ) * tileSize;
    return CoreTile{ x, y, std::min( tileSize, rasterW - x ), std::min( tileSize, rasterH - y ) };
  };

  TileInferenceStats stats;
  stats.tileSize = tileSize;
  stats.halo = halo;
  stats.batchSize = batchSize;
  stats.outputMode = mode; // resolved — the request's Probability may be auto
  stats.tilesPlanned = totalTiles;
  stats.outWidth = rasterW;
  stats.outHeight = rasterH;

  // Platform 8.0 grid provenance: the single input's verified grid identity
  // (self-consistent by construction; recorded for payload + sidecar).
  {
    GridProvenance grid;
    grid.name = m_model.input.name.empty() ? "input" : m_model.input.name;
    grid.path = inputPath;
    grid.crs = crsDisplayName( ds.projection() );
    grid.crsVerified = !grid.crs.empty();
    grid.width = rasterW;
    grid.height = rasterH;
    // options.computeFeedFingerprints was ignored on the single-input lane:
    // the sidecar then lacked the identity digest every multi-input feed
    // records. feedFingerprint() is the same authority the multi lane uses.
    if ( options.computeFeedFingerprints )
      grid.fingerprint = feedFingerprint( inputPath, bandList,
                                          options.fingerprintContentMaxBytes );
    stats.inputGrids.push_back( std::move( grid ) );
  }

  // Reusable read buffer: one halo-extended window at a time.
  const int maxWin = static_cast<int>( checkedWindowSide( tileSize, halo, 0 ) );
  std::vector<float> windowBuffer( checkedWindowFloats( maxWin, bandCount ) );
  // Per-band declared NoData sentinels (the BIP read yields raw values; the
  // shared NaN convention is applied here, matching opencv_utils semantics).
  std::vector<float> bandSentinel( static_cast<std::size_t>( bandCount ), 0.0f );
  std::vector<bool> bandHasSentinel( static_cast<std::size_t>( bandCount ), false );
  for ( int i = 0; i < bandCount; ++i )
  {
    bool has = false;
    const double nd = ds.bandNoDataValue( bandList[static_cast<std::size_t>( i )], &has );
    if ( has && std::isfinite( nd ) )
    {
      bandSentinel[static_cast<std::size_t>( i )] = static_cast<float>( nd );
      bandHasSentinel[static_cast<std::size_t>( i )] = true;
    }
  }

  // Per-batch preprocessed tiles (HWC float32) + their core nodata masks,
  // the fed spatial sizes and the core tiles themselves, awaiting one forward
  // pass. An explicit batchCores vector eliminates any arithmetic derivation
  // of the core tile index in the tail batch.
  std::vector<cv::Mat> batchMats;
  std::vector<cv::Mat> batchMasks;
  std::vector<std::pair<int, int>> batchFedSize;
  std::vector<CoreTile> batchCores;
  std::vector<int> batchValidPixels;
  // Core tiles of batches whose every pixel is nodata: their forward pass is
  // skipped and NoData is written directly once the writer exists (#705).
  std::vector<CoreTile> deferredNoData;

  std::unique_ptr<GdalStreamingOutput> writer;
  // Platform 9.0 (M5): the feather-blending accumulator (created with the
  // writer; owns all output writing while active).
  std::unique_ptr<FeatherAccumulator> accumulator;
  // Staging path for the atomic publish (assigned when the writer is created;
  // empty until then — the publish step runs only on full success).
  QString stagePath;
  // Any failure after the writer exists must not leave a truncated GeoTIFF at
  // the caller's output path looking like a result (#647): the catch below
  // abandons the writer so its destructor removes the partial file.
  auto abandonOnFailure = [ &writer ]() {
    if ( writer )
      writer->abandon();
  };
  const std::array<double, 6> geoTransform = ds.geoTransform();
  const QString projection = ds.projection();

  context.reportProgressForced( 0.0, "Tiled inference: " + std::to_string( totalTiles ) + " tiles" );

  int done = 0;    // tiles fully written (forwarded or NoData-flushed)
  int skipped = 0; // tiles deferred as all-nodata, not yet written

  // Writes NoData directly for tiles whose forward pass was skipped (#705):
  // every core pixel of these tiles is invalid, so every output channel is
  // the writer's NoData value — the same NaN the mask restore writes for
  // partially invalid tiles. @p flushCeiling caps the blended-path row
  // flush: mid-run it is the CURRENT batch's window top (rows below it can
  // still receive the batch's own contributions); the end-of-run tail passes
  // the raster height.
  auto flushDeferredNoData = [ & ]( int currentTileIndex, int flushCeiling )
  {
    // Platform 9.0 (M5): under feather blending the accumulator owns every
    // written pixel; an all-nodata tile contributes nothing and its pixels
    // end as NoData wherever no neighbor covered them (finish() normalizes).
    if ( !writer || deferredNoData.empty() )
      return;
    if ( blend == TileBlend::Feather )
    {
      // Platform 9.0 (A4): under blending a deferred all-nodata tile must
      // still declare its cores invalid, or neighbor halos would inpaint
      // them with predictions (the stitched path writes NoData directly).
      // R18-B: a deferred run can be TALLER than the accumulator's sliding
      // window (tile + 2·halo rows) — addInvalidMask drops marks outside
      // [m_top, m_top + m_span), so marks on the far rows silently vanished
      // and the next valid tile's halo finalized fabricated predictions over
      // NoData ground (an end-of-run tail past the window additionally made
      // finish() read rows the accumulator never held). Advancing the window
      // to each tile's top (capped at @p flushCeiling) before marking keeps
      // every mark in-window for arbitrarily tall runs; NoData still wins by
      // A4 wherever a later valid tile's halo reaches a marked core.
      for ( const CoreTile &dt : deferredNoData )
      {
        // Bring the window to this tile's TOP before marking it: rows above
        // are final (earlier deferred tiles' marks already landed and are
        // consumed by the finalize) while same-row peers stay untouched —
        // flushing past a tile's top instead DROPPED the marks of every
        // deferred tile sharing its rows.
        accumulator->flushThrough( std::min( dt.y, flushCeiling ), *writer );
        cv::Mat allInvalid( dt.h, dt.w, CV_8UC1, cv::Scalar( 1 ) );
        accumulator->addInvalidMask( allInvalid, dt, halo );
      }
      deferredNoData.clear();
      return;
    }
    for ( const CoreTile &dt : deferredNoData )
    {
      // NoData fill uses the WRITER's sentinel (NaN for float stacks, 255/65535
      // for derived label/mask rasters — a NaN bit-cast into Byte is garbage).
      cv::Mat nodataPlane( dt.h, dt.w, CV_32FC1, cv::Scalar( writeNoData ) );
      for ( int c = 0; c < stats.outBands; ++c )
      {
        const GdalBlockStream::Tile writeTile{ dt.x, dt.y, dt.w, dt.h, 0, dt.w, dt.h,
                                               currentTileIndex, totalTiles };
        if ( !writer->writeTile( c + 1, writeTile, nodataPlane.ptr<float>() ) )
          throw RSOperatorError( ErrorCode::FileNotWritable,
                                 "failed to write output tile at ("
                                   + std::to_string( dt.x ) + ", " + std::to_string( dt.y ) + ")" );
      }
      ++done;
      --skipped;
    }
    deferredNoData.clear();
  };

  // One forward pass + streaming write for the tiles accumulated in the
  // batch buffers. Runs for regular batches and for the all-nodata probe.
  auto flushBatch = [ & ]( int currentTileIndex )
  {
    // One forward pass per batch on the shared (cached) session.
    // Manual NCHW pack (#671): blobFromImage(s) asserts channels in
    // {1,3,4} — multispectral / SAR inference (2, >=5 channels) died with
    // a raw cv::Exception that also violates the engine's RSOperatorError
    // contract. The buffer already holds GDAL band order and manifest
    // band_roles expect channel i == file band i, so we keep that order
    // (swapRB=false equivalent) without delegating to the imread helper.
    // The band_roles arity contract is validated up front in run().
    cv::Mat blob;
    try
    {
      const int C = bandCount;
      const int B = static_cast<int>( batchMats.size() );
      const int H = batchMats.front().rows;
      const int W = batchMats.front().cols;
      // blobFromImages asserted same-size batches (a mixed batch threw);
      // edge tiles make that reachable whenever raster dims are not a
      // multiple of the tile size and resizeToInput is off — keep the check
      // LOUD instead of silently packing garbage.
      for ( const cv::Mat &m : batchMats )
      {
        if ( m.rows != H || m.cols != W )
          throw RSOperatorError( ErrorCode::InvalidInputData,
                                 "mixed tile sizes in one inference batch (" + std::to_string( m.cols ) + "x"
                                   + std::to_string( m.rows ) + " vs " + std::to_string( W ) + "x"
                                   + std::to_string( H ) + ") - enable resize:to_input or align the raster" );
      }
      int dims[4] = { B, C, H, W };
      blob = cv::Mat( 4, dims, CV_32F );
      blob.setTo( 0 );
      for ( int b = 0; b < B; ++b )
      {
        std::vector<cv::Mat> channels;
        cv::split( batchMats[static_cast<std::size_t>( b )], channels );
        for ( int c = 0; c < C; ++c )
        {
          const cv::Mat &ch = channels[static_cast<std::size_t>( c )];
          // ptr(b, c, 0) is the 3-arg overload (data + b*step0 + c*step1):
          // the const int* overload reads idx[dims] (a 4th, garbage element)
          // on a 4-D Mat — an OOB stack read whose damage depends on the
          // stack garbage.
          float *dst = blob.ptr<float>( b, c, 0 );
          for ( int y = 0; y < H; ++y )
          {
            std::memcpy( dst + static_cast<std::size_t>( y ) * W, ch.ptr<float>( y ),
                         static_cast<std::size_t>( W ) * sizeof( float ) );
          }
        }
      }
    }
    catch ( const RSOperatorError & )
    {
      throw;
    }
    catch ( const std::exception &e )
    {
      throw RSOperatorError( ErrorCode::OpenCvError,
                             std::string( "failed to build inference blob (bands fed: " )
                               + std::to_string( bandCount ) + "): " + e.what() );
    }
    catch ( ... )
    {
      throw RSOperatorError( ErrorCode::OpenCvError, "failed to build inference blob (unknown)" );
    }
    // TTA helper: average the head logits over horizontal/vertical flips so
    // the result stays on the original orientation (Platform 3.0 goal §10;
    // opt-in via run options — compute doubles, honest default off).
    auto forwardHead = [ & ]( const std::string &headName ) -> cv::Mat {
      auto forwardOnce = [ & ]( const cv::Mat &b ) -> cv::Mat {
        try
        {
          return headName.empty() ? m_runtime->infer( b ) : m_runtime->infer( b, headName );
        }
        catch ( const RSOperatorError & )
        {
          throw;
        }
        catch ( const std::exception &e )
        {
          throw RSOperatorError( ErrorCode::ComputationError,
                                 std::string( "inference forward pass failed: " ) + e.what() );
        }
      };
      cv::Mat output = forwardOnce( blob );
      if ( options.tta == TtaMode::None )
        return output;

      // cv::flipND needs OpenCV 4.5+; CI images may lack it. For NCHW 4-D
      // tensors, flip H (axis 2) / W (axis 3) via per-(n,c) 2-D cv::flip.
      auto flipNCHWAxis = []( const cv::Mat &src, int axis ) {
        CV_Assert( src.dims == 4 && ( axis == 2 || axis == 3 ) );
        const int sizes[4] = { src.size[0], src.size[1], src.size[2], src.size[3] };
        cv::Mat dst( 4, sizes, src.type() );
        const int N = sizes[0], C = sizes[1], H = sizes[2], W = sizes[3];
        for ( int n = 0; n < N; ++n )
        {
          for ( int c = 0; c < C; ++c )
          {
            // ptr(n,c) yields the contiguous HxW plane for continuous NCHW.
            cv::Mat srcPlane( H, W, src.type(), const_cast<uchar *>( src.ptr( n, c ) ) );
            cv::Mat dstPlane( H, W, dst.type(), dst.ptr( n, c ) );
            cv::flip( srcPlane, dstPlane, axis == 3 ? 1 : 0 );
          }
        }
        return dst;
      };
      // Every forward returns a freshly detached Mat (the runtime clones its
      // output), so the accumulator is safe from aliasing.
      auto flipH = [ & ]( const cv::Mat &b ) { return flipNCHWAxis( b, 3 ); };
      auto flipV = [ & ]( const cv::Mat &b ) { return flipNCHWAxis( b, 2 ); };
      auto forwardUnflippedH = [ & ]( ) {
        return flipNCHWAxis( forwardOnce( flipH( blob ) ), 3 );
      };
      auto forwardUnflippedHV = [ & ]( ) {
        return flipNCHWAxis( flipNCHWAxis( forwardOnce( flipH( flipV( blob ) ) ), 2 ), 3 );
      };
      cv::Mat acc = output.clone();
      acc += forwardUnflippedH();
      if ( options.tta == TtaMode::HVFlip )
      {
        auto forwardUnflippedV = [ & ]( ) {
          return flipNCHWAxis( forwardOnce( flipV( blob ) ), 2 );
        };
        acc += forwardUnflippedV();
        acc += forwardUnflippedHV();
        acc *= 0.25;
      }
      else
      {
        acc *= 0.5;
      }
      return acc;
    };

    // Forward every declared head (multi-head = one forward per head; the
    // shared session serializes them). Heads are validated with the same
    // contracts as the historical single-head path.
    std::vector<cv::Mat> headOutputs( headNames.size() );
    for ( std::size_t h = 0; h < headNames.size(); ++h )
    {
      const std::string &headName = headNames[h];
      cv::Mat output = forwardHead( headName );
      if ( output.dims != 4 || output.size[0] != static_cast<int>( batchMats.size() ) )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "model output is not a 4-D NCHW batch matching the input tiles (got dims="
                                 + std::to_string( output.dims ) + ", N=" + std::to_string( output.size[0] ) + ")" );
      if ( const std::string typeError = outputTypeMismatch( output.type(), headName );
           !typeError.empty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, typeError );
      if ( output.size[1] <= 0 )
        throw RSOperatorError( ErrorCode::ComputationError, "model output has no channels" );
      if ( const std::string classesError = classesChannelMismatch( m_model, output.size[1], headName );
           !classesError.empty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, classesError );
      headOutputs[h] = output;
    }

    // Band layout: every head's channels in declaration order, plus one
    // uncertainty band after the first head with >= 2 channels when the
    // manifest declares output.uncertainty (classification/segmentation
    // semantics).
    const bool addUncertainty = !uncertainty.empty();
    int totalBands = 0;
    std::vector<int> headChannelList( headOutputs.size() );
    int uncertaintyHeadIndex = -1;
    for ( std::size_t h = 0; h < headOutputs.size(); ++h )
    {
      headChannelList[h] = headOutputs[h].size[1];
      totalBands += headChannelList[h];
      if ( addUncertainty && uncertaintyHeadIndex < 0 && headChannelList[h] >= 2 )
        uncertaintyHeadIndex = static_cast<int>( h );
    }
    const int uncertaintyBandOffset = uncertaintyHeadIndex >= 0 ? totalBands : -1;
    // R20-02: a declared output.uncertainty with no eligible head is a
    // broken contract, not a silent downgrade — without this refusal the
    // run published a product simply MISSING the declared band (#646
    // declared-but-never-executed class). Refuse before any staging so no
    // partial product appears at the output path.
    if ( addUncertainty && uncertaintyHeadIndex < 0 )
      throw RSOperatorError(
        ErrorCode::InvalidParameter,
        "output.uncertainty '" + uncertainty
          + "' is declared but no model head has >= 2 channels — entropy/margin "
            "need a per-class distribution; fix the manifest or drop the "
            "uncertainty declaration" );
    if ( uncertaintyHeadIndex >= 0 )
      ++totalBands;

    if ( !writer )
    {
      // Atomic publication (Platform 4.0): the streaming writer stages into a
      // same-directory temp file; on success it is renamed onto the caller's
      // path, so the output path only ever holds a COMPLETE raster — a crash
      // or failure leaves no truncated file that could look like a result.
      const QFileInfo outFi( QString::fromStdString( outputPath ) );
      QDir().mkpath( outFi.absolutePath() );
      // R24-B: the stage is unique per attempt ("<final>.<pid>x<n>.tmp~").
      // The fixed "<final>.tmp~" let a concurrent run on the same output
      // path QFile::remove + recreate the stage mid-write — the occupancy
      // fence only covers the swap, not the staged write. The sweep keeps
      // crashed attempts self-healing like the fixed name's pre-clean did.
      sweepStaleStagePaths( QString::fromStdString( outputPath ) );
      stagePath = uniqueStagePath( QString::fromStdString( outputPath ) );
      const int writerBands = mode == RasterOutputMode::Probability ? totalBands : writeBands;
      writer = std::make_unique<GdalStreamingOutput>( stagePath,
                                                      rasterW, rasterH, writerBands, writeType,
                                                      geoTransform, projection );
      if ( !writer->isOpen() )
        throw RSOperatorError( ErrorCode::FileNotWritable, "failed to create output raster: " + outputPath );
      writer->setNoDataValue( static_cast<double>( writeNoData ) );
      stats.outBands = writerBands;
      stats.headChannels = headChannelList;
      if ( uncertaintyHeadIndex >= 0 )
        stats.headChannels[static_cast<std::size_t>( uncertaintyHeadIndex )] += 1;
      // Platform 9.0 (M6): per-class product metadata for Labels/Mask.
      if ( mode == RasterOutputMode::Labels || mode == RasterOutputMode::Mask )
      {
        // Labels: PRODUCT classes after the remap; Mask: the {0,1} domain.
        int productClasses = 2;
        if ( mode == RasterOutputMode::Labels )
          productClasses = m_model.postprocess.classMapping.empty()
            ? static_cast<int>( m_model.output.classes.size() )
            : 1 + *std::max_element( m_model.postprocess.classMapping.begin(),
                                     m_model.postprocess.classMapping.end() );
        stats.classPixelCounts.assign(
          static_cast<std::size_t>( std::max( 1, productClasses ) ), 0 );
      }
      // Platform 9.0 (M5): with feather blending the accumulator owns ALL
      // output writing — one slot per Probability band, or the head-0 class
      // slots (+ optional blended uncertainty slot) for derived modes.
      if ( blend == TileBlend::Feather )
      {
        // The blended Mask collapse must threshold EXACTLY like the stitched
        // path: an undeclared mask_threshold means 0.5, never the raw -1
        // sentinel (which would write all-ones masks).
        const float blendedMaskThreshold =
          m_model.postprocess.maskThreshold >= 0.0
            ? static_cast<float>( m_model.postprocess.maskThreshold ) : 0.5f;
        if ( mode == RasterOutputMode::Probability )
          accumulator = std::make_unique<FeatherAccumulator>(
            rasterW, rasterH, writerBands, tileSize, halo, mode,
            blendedMaskThreshold,
            m_model.postprocess.classMapping, writeNoData );
        else
        {
          const int head0Classes = headChannelList.empty() ? 0 : headChannelList.front();
          const int slotCount = head0Classes + ( uncertaintyHeadIndex >= 0 ? 1 : 0 );
          accumulator = std::make_unique<FeatherAccumulator>(
            rasterW, rasterH, std::max( 1, slotCount ), tileSize, halo, mode,
            blendedMaskThreshold,
            m_model.postprocess.classMapping, writeNoData );
          accumulator->setClassCount( head0Classes );
          accumulator->setClassTally( &stats.classPixelCounts );
        }
      }
      // Record the head layout so downstream consumers can split the stack.
      {
        QString layout;
        for ( std::size_t h = 0; h < headNames.size(); ++h )
        {
          if ( h )
            layout += QLatin1Char( ',' );
          const QString name = headNames[h].empty() ? QStringLiteral( "default" )
                                                    : QString::fromStdString( headNames[h] );
          layout += QString( "%1:%2" ).arg( name ).arg( headChannelList[h] );
        }
        if ( uncertaintyHeadIndex >= 0 )
          layout += QString( ",uncertainty:%1" ).arg( QString::fromStdString( uncertainty ) );
        if ( mode == RasterOutputMode::Labels )
        {
          layout = QStringLiteral( "labels:1" );
          // Deterministic palette (analysis-layer convention, ADR 0061) so
          // label rasters render meaningfully without a lookup sidecar.
          QString palette;
          QString names;
          // Platform 8.0 WP-E: with a declared product-class remap the
          // palette keys are the PRODUCT class ids (what the raster holds),
          // keyed by their model class order.
          const std::vector<int> &classRemap = m_model.postprocess.classMapping;
          for ( int classId = 0; classId < static_cast<int>( m_model.output.classes.size() ); ++classId )
          {
            const QColor color = rsSynthesizedClassColor( classId );
            if ( classId )
            {
              palette += QLatin1Char( ';' );
              names += QLatin1Char( ';' );
            }
            const int productClass =
              ( static_cast<std::size_t>( classId ) < classRemap.size() )
                ? classRemap[static_cast<std::size_t>( classId )] : classId;
            palette += QString( "%1:%2,%3,%4" ).arg( productClass ).arg( color.red() )
                         .arg( color.green() ).arg( color.blue() );
            names += QString::fromStdString( m_model.output.classes[static_cast<std::size_t>( classId )] );
          }
          writer->setMetadataItem( QStringLiteral( "SICNU_CLASS_PALETTE" ), palette );
          writer->setMetadataItem( QStringLiteral( "SICNU_CLASS_NAMES" ), names );
        }
        writer->setMetadataItem( QStringLiteral( "SICNU_OUTPUT_HEADS" ), layout );
      }
    }
    else if ( mode == RasterOutputMode::Probability && totalBands != stats.outBands )
    {
      throw RSOperatorError( ErrorCode::ComputationError,
                             "model output channel count changed mid-run (" + std::to_string( stats.outBands )
                               + " → " + std::to_string( totalBands) + ")" );
    }

    // The writer exists now, so NoData tiles deferred by earlier all-nodata
    // batches can go straight to disk.
    flushDeferredNoData( currentTileIndex,
                         std::max( 0, batchCores.front().y - halo ) );

    // Per-tile class planes of head 0, collected for the derived output
    // modes (labels/mask/confidence) and written as ONE band per tile.
    std::vector<std::vector<cv::Mat>> derivedPlanes(
      batchMats.size() );

    // R32-T02 (WP01, #2086): the stitch loop is TILE-OUTER / HEAD-INNER.
    // The historical head-outer order advanced the sliding window per
    // (head, tile): with batchSize >= 2 a batch fills row-major and crosses
    // tile rows, so head 0's later-row tiles finalized rows that heads 1..H-1
    // still had to blend — their add() then tripped the window CV_Assert
    // (crash) or, where rows stayed inside the window, blended rows the
    // first head had already finalized (NaN bands), and addInvalidMask
    // silently dropped its marks on finalized rows. Rows above a tile's
    // window top are final only when EVERY head of EVERY remaining tile has
    // landed: tile-outer flushes once per tile and immediately blends that
    // tile's full head set in one window position, and the core validity
    // mark is recorded once per tile (every head sees the same fed window,
    // so the verdicts agree by construction).
    std::vector<int> headBandOffsets( headOutputs.size(), 0 );
    for ( std::size_t h = 1; h < headOutputs.size(); ++h )
      headBandOffsets[h] = headBandOffsets[h - 1] + headOutputs[h - 1].size[1];
    for ( std::size_t bi = 0; bi < batchMats.size(); ++bi )
    {
      const CoreTile &bt = batchCores[bi];
      const int fedW = batchFedSize[bi].first;
      const int fedH = batchFedSize[bi].second;
      // Platform 9.0 (M5): rows strictly above this tile's window top can
      // receive no further contributions (row-major tiles, every head of
      // this tile lands below) — finalize them.
      if ( accumulator )
      {
        accumulator->flushThrough( std::max( 0, bt.y - halo ), *writer );
        // The tile's OWN core validity verdict (NoData wins over neighbor
        // halo predictions — Platform 9.0 A4 remediation).
        accumulator->addInvalidMask( batchMasks[bi], bt, halo );
      }
      for ( std::size_t h = 0; h < headOutputs.size(); ++h )
      {
        const int bandOffset = headBandOffsets[h];
        const cv::Mat &output = headOutputs[h];
        const std::string &headName = headNames[h];
        const int outChannels = output.size[1];
        const int outH = output.size[2];
        const int outW = output.size[3];
        const bool isUncertaintyHead = ( uncertaintyHeadIndex == static_cast<int>( h ) );
        const bool thresholdableHead =
          headRoleIsThresholdable( m_model.output.heads, headName );
        const cv::Mat flat = output.reshape( 1, std::vector<int>{ static_cast<int>( batchMats.size() ) * outChannels,
                                                                 outH * outW } );
        // Whether this tile's head output maps 1:1 back onto the FED window
        // (the geometry feather blending needs: the accumulator averages the
        // whole window prediction, so resizing/cropping paths must not run).
        const bool blendThisHead = accumulator && !resizeToInput
                                     && outW == fedW && outH == fedH;
        // Platform 9.0 (M5): blending REQUIRES grid-preserving heads. A
        // strided/resized head would bypass the accumulator and write its
        // tiles directly — mixing two write paths over the same pixels. A
        // typed refusal, never silent mixing (edge tiles make the fed sizes
        // vary per tile, hence the per-tile verdict).
        if ( accumulator && !blendThisHead )
          throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "tiling.blend=feather requires grid-preserving heads: head '" + headName
              + "' produced " + std::to_string( outW ) + "x" + std::to_string( outH )
              + " against a " + std::to_string( fedW ) + "x" + std::to_string( fedH )
              + " fed window (strided export or preprocess.resize=to_input) — drop "
                "the blend contract or use a grid-preserving export" );
        // Stitched (core-size) planes of this tile for the uncertainty pass.
        std::vector<cv::Mat> headPlanes;
        if ( isUncertaintyHead && !uncertainty.empty() )
          headPlanes.reserve( static_cast<std::size_t>( outChannels ) );
        for ( int c = 0; c < outChannels; ++c )
        {
          cv::Mat plane = flat.row( static_cast<int>( bi ) * outChannels + c )
                            .reshape( 1, outH )
                            .clone(); // (outH, outW) CV_32F
          // Map the output plane back onto the core tile. Grid-preserving
          // models (out == fed spatial size): CROP the halo margin away — the
          // core pixels are [halo, halo+core) so overlapping windows never
          // shift or duplicate output. Models that change the spatial dims
          // (strided heads): resample back to the core size.
          // Platform 9.0 (M5): under feather blending the FULL window
          // prediction (core + halo — exactly what the model saw) is what the
          // accumulator averages, so the crop/resize mapping is skipped and
          // the plane stays fed-size.
          if ( !blendThisHead )
          {
            if ( outW == fedW && outH == fedH )
            {
              if ( resizeToInput )
              {
                // The window was resampled to the fixed model input before the
                // forward pass; scale the core rect accordingly.
                const double sxF = static_cast<double>( outW ) / std::max( 1, bt.w + 2 * halo );
                const double syF = static_cast<double>( outH ) / std::max( 1, bt.h + 2 * halo );
                int cx = static_cast<int>( std::lround( halo * sxF ) );
                int cy = static_cast<int>( std::lround( halo * syF ) );
                int cw = std::max( 1, static_cast<int>( std::lround( bt.w * sxF ) ) );
                int ch = std::max( 1, static_cast<int>( std::lround( bt.h * syF ) ) );
                cx = std::clamp( cx, 0, std::max( 0, outW - 1 ) );
                cy = std::clamp( cy, 0, std::max( 0, outH - 1 ) );
                cw = std::min( cw, outW - cx );
                ch = std::min( ch, outH - cy );
                plane = plane( cv::Range( cy, cy + ch ), cv::Range( cx, cx + cw ) ).clone();
                if ( plane.cols != bt.w || plane.rows != bt.h )
                  cv::resize( plane, plane, cv::Size( bt.w, bt.h ), 0, 0, interp );
              }
              else if ( halo > 0 && outW == fedW && outH == fedH )
              {
                // Grid-preserving with halo: crop the halo border away.
                plane = plane( cv::Range( halo, halo + bt.h ), cv::Range( halo, halo + bt.w ) ).clone();
              }
            }
            else
            {
              // Strided/interpolating head (out != fed): the output STILL
              // COVERS THE FED WINDOW (core + halo — plus the fixed model
              // input when resize=to_input resampled it). Resizing the whole
              // window plane straight onto the core maps window pixel (0,0)
              // onto core pixel (0,0) — but the core starts halo pixels in,
              // so every output pixel shifts by halo·(core/fed) and halo-only
              // context leaks into the product. Crop the core rect through
              // the window→output scale FIRST (the same chain the
              // grid-preserving resize=to_input branch above uses: raster
              // window → model input → output), then resample the crop.
              const double sxF = static_cast<double>( outW ) / std::max( 1, bt.w + 2 * halo );
              const double syF = static_cast<double>( outH ) / std::max( 1, bt.h + 2 * halo );
              int cx = static_cast<int>( std::lround( halo * sxF ) );
              int cy = static_cast<int>( std::lround( halo * syF ) );
              int cw = std::max( 1, static_cast<int>( std::lround( bt.w * sxF ) ) );
              int ch = std::max( 1, static_cast<int>( std::lround( bt.h * syF ) ) );
              cx = std::clamp( cx, 0, std::max( 0, outW - 1 ) );
              cy = std::clamp( cy, 0, std::max( 0, outH - 1 ) );
              cw = std::min( cw, outW - cx );
              ch = std::min( ch, outH - cy );
              plane = plane( cv::Range( cy, cy + ch ), cv::Range( cx, cx + cw ) ).clone();
              if ( plane.cols != bt.w || plane.rows != bt.h )
                cv::resize( plane, plane, cv::Size( bt.w, bt.h ), 0, 0, interp );
            }
          }
          // Uncertainty statistics need the PRE-threshold class planes:
          // entropy/margin over binarized {0,1} planes would be meaningless.
          cv::Mat thresholded;
          if ( isUncertaintyHead )
            headPlanes.push_back( plane );
          // R29-T01 (WP09): count model-emitted non-finite probability
          // samples BEFORE the threshold (which would mask NaN to 0) and
          // BEFORE the NoData restore (which writes NaN deliberately for
          // invalid input cores). The run still succeeds; the counter makes
          // a diverged/garbage export visible in the result contract.
          if ( mode == RasterOutputMode::Probability )
          {
            for ( int row = 0; row < plane.rows; ++row )
            {
              const float *rowPtr = plane.ptr<float>( row );
              for ( int col = 0; col < plane.cols; ++col )
                if ( !std::isfinite( rowPtr[col] ) )
                  ++stats.nonFiniteOutputPixels;
            }
          }
          if ( mode == RasterOutputMode::Probability && thresholdableHead
               && m_model.postprocess.maskThreshold >= 0.0 )
          {
            const float thr = static_cast<float>( m_model.postprocess.maskThreshold );
            cv::Mat mask = plane >= thr; // NaN ≥ thr is false → 0, restored below
            mask.convertTo( thresholded, CV_32F, 1.0 / 255.0 );
            plane = thresholded;
          }
          // Restore nodata on core pixels whose every input band was invalid.
          // Under blending the plane is the FED window: the core sits halo px in.
          const cv::Mat &tileMask = batchMasks[bi];
          for ( int row = 0; row < bt.h; ++row )
          {
            const uchar *maskRow = tileMask.ptr<uchar>( row );
            float *outRow = plane.ptr<float>( row + ( blendThisHead ? halo : 0 ) );
            for ( int col = 0; col < bt.w; ++col )
            {
              if ( maskRow[col] )
                outRow[col + ( blendThisHead ? halo : 0 )] =
                  std::numeric_limits<float>::quiet_NaN();
            }
          }
          if ( mode == RasterOutputMode::Probability )
          {
            if ( blendThisHead )
            {
              accumulator->add( bandOffset + c, plane, bt, halo, fedW, fedH );
            }
            else
            {
              const GdalBlockStream::Tile writeTile{ bt.x, bt.y, bt.w, bt.h, 0, bt.w, bt.h,
                                                     currentTileIndex, totalTiles };
              if ( !writer->writeTile( bandOffset + c + 1, writeTile, plane.ptr<float>() ) )
                throw RSOperatorError( ErrorCode::FileNotWritable, "failed to write output tile at ("
                                       + std::to_string( bt.x ) + ", " + std::to_string( bt.y ) + ")" );
            }
          }
          else if ( h == 0 )
          {
            // Derived modes keep the class planes in memory; ONE derived band
            // is written after the channel loop below. Under blending these
            // are the WINDOW planes — the accumulator collapses AFTER blending
            // (blend probabilities, then argmax — never blend labels).
            derivedPlanes[bi].push_back( std::move( plane ) );
          }
        }
        if ( mode != RasterOutputMode::Probability && h == 0 )
        {
          const std::vector<cv::Mat> &planes = derivedPlanes[bi];
          const int channels = static_cast<int>( planes.size() );
          // Platform 8.0 WP-E: the Labels remap must cover every model class
          // of this head — a partial mapping would silently pass classes
          // through un-remapped (the #646 failure class).
          if ( mode == RasterOutputMode::Labels && !m_model.postprocess.classMapping.empty()
               && m_model.postprocess.classMapping.size()
                    != static_cast<std::size_t>( channels ) )
            throw RSOperatorError(
              ErrorCode::InvalidInputData,
              "postprocess.class_mapping declares "
                + std::to_string( m_model.postprocess.classMapping.size() )
                + " entries but head '" + headNames[h] + "' produces "
                + std::to_string( channels ) + " class planes" );
          // Platform 9.0 (M5): blending hands the class planes to the
          // accumulator; the argmax/threshold collapse happens at row
          // finalization on the BLENDED probabilities.
          if ( blendThisHead )
          {
            for ( int c = 0; c < channels; ++c )
              accumulator->add( c, planes[static_cast<std::size_t>( c )], bt, halo, fedW, fedH );
            derivedPlanes[bi].clear();
          }
          else
          {
          cv::Mat derived( bt.h, bt.w, CV_32FC1, cv::Scalar( writeNoData ) );
          const float maskThr = m_model.postprocess.maskThreshold >= 0.0
                                  ? static_cast<float>( m_model.postprocess.maskThreshold )
                                  : 0.5f;
          // Platform 10.0: probability calibration (temperature scaling in
          // probability space) BEFORE the derived decision. Argmax is
          // invariant; Confidence/Mask thresholds deliberately move.
          const double calibT = m_model.postprocess.calibrationTemperature;
          const bool calibrate = !std::isnan( calibT ) && calibT > 0.0;
          const double invT = calibrate ? 1.0 / calibT : 1.0;
          std::vector<float> calibrated( static_cast<std::size_t>( channels ), 0.0f );
          for ( int row = 0; row < bt.h; ++row )
          {
            float *outRow = derived.ptr<float>( row );
            for ( int col = 0; col < bt.w; ++col )
            {
              bool invalid = false;
              int best = 0;
              float bestv = -std::numeric_limits<float>::infinity();
              double calibSum = 0.0;
              for ( int c = 0; c < channels; ++c )
              {
                const float v = planes[static_cast<std::size_t>( c )].ptr<float>( row )[col];
                if ( !std::isfinite( v ) )
                {
                  invalid = true;
                  break;
                }
                float score = v;
                if ( calibrate )
                {
                  score = static_cast<float>( std::pow( static_cast<double>( v ), invT ) );
                  calibSum += score;
                }
                calibrated[static_cast<std::size_t>( c )] = score;
                if ( score > bestv )
                {
                  bestv = score;
                  best = c;
                }
              }
              if ( invalid )
                continue; // stays NoData
              if ( calibrate && calibSum > 0.0 && channels > 1 )
                for ( int c = 0; c < channels; ++c )
                  calibrated[static_cast<std::size_t>( c )] =
                    static_cast<float>( calibrated[static_cast<std::size_t>( c )] / calibSum );
              // channels == 1: a single Bernoulli plane cannot be normalized;
              // sharpening stays p^(1/T) — exactly what shifts a threshold.
              switch ( mode )
              {
                case RasterOutputMode::Labels:
                {
                  // Platform 8.0 WP-E: declared product-class remap (model
                  // class → product class). Guarded below so an arity
                  // mismatch refuses loudly instead of indexing OOB.
                  const int productClass =
                    m_model.postprocess.classMapping.empty()
                      ? best
                      : m_model.postprocess.classMapping[static_cast<std::size_t>( best )];
                  outRow[col] = static_cast<float>( productClass );
                  // Platform 9.0 (M6): per-product-class pixel tally.
                  if ( productClass >= 0
                       && static_cast<std::size_t>( productClass )
                            < stats.classPixelCounts.size() )
                    stats.classPixelCounts[static_cast<std::size_t>( productClass )]++;
                  break;
                }
                case RasterOutputMode::Confidence:
                  outRow[col] = calibrate
                                  ? calibrated[static_cast<std::size_t>( best )]
                                  : bestv;
                  break;
                case RasterOutputMode::Mask:
                {
                  outRow[col] = channels == 1
                                  ? ( ( calibrate
                                          ? calibrated[static_cast<std::size_t>( best )]
                                          : bestv ) >= maskThr
                                        ? 1.0f
                                        : 0.0f )
                                  : ( best != 0 ? 1.0f : 0.0f );
                  // The header contract promises per-class counts for Mask
                  // products too ({0,1} domain) — the blended path tallies
                  // (setClassTally); the stitched path must not report zeros.
                  if ( stats.classPixelCounts.size() >= 2 )
                    ++stats.classPixelCounts[outRow[col] > 0.5f ? 1 : 0];
                  break;
                }
                case RasterOutputMode::Probability:
                  break; // unreachable
              }
            }
          }
          const GdalBlockStream::Tile writeTile{ bt.x, bt.y, bt.w, bt.h, 0, bt.w, bt.h,
                                                 currentTileIndex, totalTiles };
          if ( !writer->writeTile( 1, writeTile, derived.ptr<float>() ) )
            throw RSOperatorError( ErrorCode::FileNotWritable, "failed to write output tile at ("
                                     + std::to_string( bt.x ) + ", " + std::to_string( bt.y ) + ")" );
          derivedPlanes[bi].clear();
          }
        }
        if ( isUncertaintyHead && uncertaintyBandOffset >= 0 )
        {
          // Platform 9.0 (M5): uncertainty is computed per pixel over this
          // tile's planes — window-size planes under blending, so the band
          // blends exactly like every other output band.
          const std::string headConfidence =
            h < m_model.output.heads.size() ? m_model.output.heads[h].confidence
                                            : std::string();
          cv::Mat unc = headUncertainty( headPlanes, uncertainty,
                                         headConfidence != "logit" );
          // R20-02: NoData pixels fed all-NaN planes, and entropy/margin
          // fold that to 0.0 = MAXIMUM confidence on the pixels the model
          // knows the least about — the class bands get the sentinel
          // restore below, the uncertainty band must get the identical
          // restore or the two bands contradict each other.
          {
            const cv::Mat &tileMask = batchMasks[bi];
            for ( int row = 0; row < bt.h; ++row )
            {
              const uchar *maskRow = tileMask.ptr<uchar>( row );
              float *uncRow = unc.ptr<float>( row + ( blendThisHead ? halo : 0 ) );
              for ( int col = 0; col < bt.w; ++col )
              {
                if ( maskRow[col] )
                  uncRow[col + ( blendThisHead ? halo : 0 )] =
                    std::numeric_limits<float>::quiet_NaN();
              }
            }
          }
          if ( blendThisHead )
          {
            accumulator->add( uncertaintyBandOffset, unc, bt, halo, fedW, fedH );
          }
          else
          {
            const GdalBlockStream::Tile writeTile{ bt.x, bt.y, bt.w, bt.h, 0, bt.w, bt.h,
                                                   currentTileIndex, totalTiles };
            if ( !writer->writeTile( uncertaintyBandOffset + 1, writeTile, unc.ptr<float>() ) )
              throw RSOperatorError( ErrorCode::FileNotWritable, "failed to write uncertainty tile" );
          }
        }
      }
      // Tiles are counted once — every head shares this tile's fed window.
      ++done;
    }
    batchMats.clear();
    batchMasks.clear();
    batchFedSize.clear();
    batchCores.clear();
    batchValidPixels.clear();
  };

  // R20-02: flush the pending accumulation buffers — the all-nodata
  // deferral, the forward+stitch (with its OOM ladder) and the progress
  // step, factored out of the size-full path so the edge-tile geometry
  // break below can flush a homogeneous prefix through the IDENTICAL
  // code path (per-tile semantics, ladder and accounting unchanged).
  auto flushPendingBatch = [ & ]( int lastTileIndex )
  {
    // #705: a batch whose tiles hold ZERO valid pixels would run full forward
    // passes only for every output pixel to be overwritten by the NoData
    // restore — skip the forward and queue direct NoData writes instead
    // (flushed as soon as the streaming writer exists).
    if ( batchIsAllNoData( batchValidPixels ) )
    {
      skipped += static_cast<int>( batchCores.size() );
      stats.tilesSkippedNoData += static_cast<int>( batchCores.size() );
      deferredNoData.insert( deferredNoData.end(), batchCores.begin(), batchCores.end() );
      batchMats.clear();
      batchMasks.clear();
      batchFedSize.clear();
      batchCores.clear();
      batchValidPixels.clear();
      context.reportProgress( static_cast<double>( done + skipped ) / static_cast<double>( totalTiles ),
                              "Tiled inference: " + std::to_string( done + skipped ) + "/"
                                + std::to_string( totalTiles ) );
      return;
    }

    // OOM ladder (Platform 4.0, goal §3): an over-budget batch is retried
    // tile-by-tile — per-tile semantics never change, so the scientific
    // contract holds (only the batching shrinks). At batch=1 an OOM is final
    // and carries the diagnostic. The engine NEVER responds to OOM by
    // shrinking tiles, changing resolution, or altering model semantics.
    try
    {
      flushBatch( lastTileIndex );
    }
    catch ( const RSOperatorError &e )
    {
      if ( classifyInferenceError( e.what() ) != InferenceFailureKind::OutOfMemory )
        throw;
      if ( batchMats.size() <= 1 )
        throw RSOperatorError(
          ErrorCode::ComputationError,
          std::string( "inference ran out of memory even at batch=1 (tile " )
            + std::to_string( tileSize )
            + " px): free memory or use a smaller model - the engine never alters spatial "
              "resolution or model semantics to fit memory. Original error: "
            + e.what() );
      ++stats.batchReductions;
      // Serial retry: hold the pending batch, flush one tile per forward.
      const std::vector<cv::Mat> pending = std::move( batchMats );
      const std::vector<cv::Mat> pendingMasks = std::move( batchMasks );
      const std::vector<std::pair<int, int>> pendingFed = std::move( batchFedSize );
      const std::vector<CoreTile> pendingCores = std::move( batchCores );
      const std::vector<int> pendingValid = std::move( batchValidPixels );
      batchMats.clear();
      batchMasks.clear();
      batchFedSize.clear();
      batchCores.clear();
      batchValidPixels.clear();
      for ( std::size_t i = 0; i < pending.size(); ++i )
      {
        batchMats.assign( 1, pending[i] );
        batchMasks.assign( 1, pendingMasks[i] );
        batchFedSize.assign( 1, pendingFed[i] );
        batchCores.assign( 1, pendingCores[i] );
        batchValidPixels.assign( 1, pendingValid[i] );
        try
        {
          flushBatch( lastTileIndex );
        }
        catch ( const RSOperatorError &inner )
        {
          if ( classifyInferenceError( inner.what() ) == InferenceFailureKind::OutOfMemory )
            throw RSOperatorError(
              ErrorCode::ComputationError,
              "inference ran out of memory even at batch=1 (tile " + std::to_string( tileSize )
                + " px): free memory or use a smaller model — the engine never alters spatial "
                  "resolution or model semantics to fit memory. Original error: "
                + inner.what() );
          throw;
        }
      }
    }
    context.reportProgress( static_cast<double>( done + skipped ) / static_cast<double>( totalTiles ),
                            "Tiled inference: " + std::to_string( done + skipped ) + "/"
                              + std::to_string( totalTiles ) );
  };

  try
  {
  for ( int tileIndex = 0; tileIndex < totalTiles; ++tileIndex )
  {
    context.throwIfCancelled();

    const CoreTile t = coreTileAt( tileIndex );
    const int winX = t.x - halo;
    const int winY = t.y - halo;
    const int winW = t.w + 2 * halo;
    const int winH = t.h + 2 * halo;
    if ( !readBipWindow( ds, bandList, winX, winY, winW, winH, windowBuffer.data() ) )
      throw RSOperatorError( ErrorCode::GdalError, "failed to read tile window at (" + std::to_string( t.x )
                             + ", " + std::to_string( t.y ) + ")" );

    // Declared sentinels → NaN so the mask/zero pipeline below sees them.
    {
      const std::size_t totalFloats = static_cast<std::size_t>( winH ) * winW * bandCount;
      for ( std::size_t i = 0; i < totalFloats; ++i )
      {
        const std::size_t b = i % static_cast<std::size_t>( bandCount );
        if ( bandHasSentinel[b] && windowBuffer[i] == bandSentinel[b] )
          windowBuffer[i] = std::numeric_limits<float>::quiet_NaN();
      }
    }

    // Wrap the window as HWC float and preprocess in place. Pixels where EVERY
    // band is non-finite are marked invalid: the model sees 0 (nodata_policy
    // "zero") and the output pixel is restored to NaN afterwards.
    cv::Mat hwc( winH, winW, CV_32FC( bandCount ), windowBuffer.data() );
    cv::Mat invalidMask( t.h, t.w, CV_8UC1, cv::Scalar( 0 ) );
    int validPixels = 0; // core pixels with at least one finite band (#705)
    {
      const float *src = windowBuffer.data();
      const std::size_t windowStride = static_cast<std::size_t>( winW ) * bandCount;
      for ( int row = 0; row < t.h; ++row )
      {
        // Core region row inside the window starts at halo pixels in.
        const float *winRow = src + static_cast<std::size_t>( row + halo ) * windowStride
                              + static_cast<std::size_t>( halo ) * bandCount;
        uchar *maskRow = invalidMask.ptr<uchar>( row );
        for ( int col = 0; col < t.w; ++col )
        {
          const float *px = winRow + static_cast<std::size_t>( col ) * bandCount;
          bool allInvalid = true;
          for ( int c = 0; c < bandCount; ++c )
          {
            if ( std::isfinite( px[c] ) )
            {
              allInvalid = false;
              break;
            }
          }
          maskRow[col] = allInvalid ? 1 : 0;
          if ( !allInvalid )
            ++validPixels;
        }
      }
      // R15-C C07: the per-tile coverage gate (tiling.min_valid_coverage).
      // The multi-input engine has always applied it; the single-input
      // engine computed the per-tile valid count but consulted it only at
      // BATCH granularity (all-NoData), so a documented manifest gate was
      // silently ignored on this path — a low-coverage tile ran a full
      // forward pass and wrote predictions where the contract promises
      // NoData. Same semantics as the multi-input lane (and the #705 skip):
      // decided per TILE over the CORE pixels, skipped tiles become NoData
      // rows — never a resolution change, never a model change.
      // Scope note (review R1 P3): with the DEFAULT gate (0) only
      // validPixels==0 tiles are deferred, and they are now deferred
      // individually BEFORE batching instead of running the forward inside a
      // mixed batch and being masked afterwards. The written raster is
      // unchanged; what changes is stats.tilesSkippedNoData and the
      // forward-pass compute (an all-NoData tile inside a mixed batch no
      // longer runs a forward whose output it would only overwrite) — the
      // batch-level batchIsAllNoData skip below is the belt-and-braces
      // remnant of the old shape.
      {
        const double minValidCoverage = std::clamp( m_model.tiling.minValidCoverage, 0.0, 1.0 );
        const double coverage =
          static_cast<double>( validPixels ) / static_cast<double>( std::max( 1, t.w * t.h ) );
        if ( validPixels == 0 || ( minValidCoverage > 0.0 && coverage < minValidCoverage ) )
        {
          // R32-T02 (#2086 family, R2 review Finding 2): flush the pending
          // batch BEFORE the deferral. Without this, the all-nodata tile
          // leaves earlier valid tiles pending and the NEXT valid tile
          // completes a batch that STRADDLES the deferred tile rows — the
          // stitch's per-tile window flush advances at most one window per
          // call, so it can never catch up across the skipped rows
          // (CV_Assert crash in add()) and the deferred run's marks are
          // silently dropped above the window. All pending tiles precede
          // the deferred tile in row-major order, so the global flush
          // order stays monotone.
          if ( !batchMats.empty() )
            flushPendingBatch( tileIndex - 1 );
          ++skipped;
          ++stats.tilesSkippedNoData;
          deferredNoData.push_back( t );
          context.reportProgress(
            static_cast<double>( done + skipped ) / static_cast<double>( totalTiles ),
            "Tiled inference: " + std::to_string( done + skipped ) + "/"
              + std::to_string( totalTiles ) );
          continue;
        }
      }
      // nodata_policy "zero" (default; the only supported policy - others
      // are rejected at manifest parse, #646): non-finite samples become 0.
      const std::size_t totalFloats = static_cast<std::size_t>( winH ) * winW * bandCount;
      for ( std::size_t i = 0; i < totalFloats; ++i )
      {
        if ( !std::isfinite( windowBuffer[i] ) )
          windowBuffer[i] = 0.0f;
      }
      // Normalize in place (HWC): linear x*scale, mean_std (x-mean)/std*scale.
      const double *meanArr = meanStd && !pre.mean.empty() ? pre.mean.data() : nullptr;
      const double *stdArr = meanStd && !pre.stdv.empty() ? pre.stdv.data() : nullptr;
      const double scale = pre.scale;
      // Scale applies only to linear/mean_std normalization (#646): with
      // normalize "none" the pixels must reach the model unscaled, matching
      // the model_catalog.h contract ("applied last (linear & mean_std)").
      if ( meanStd || ( pre.normalize == "linear" && ( scale != 1.0 || pre.offset != 0.0 ) ) )
      {
        const double offset = pre.offset; // Platform 10.0: additive, after scale
        float *data = windowBuffer.data();
        for ( std::size_t i = 0; i < totalFloats; ++i )
        {
          const std::size_t c = i % static_cast<std::size_t>( bandCount );
          double v = data[i];
          if ( meanStd )
          {
            if ( meanArr )
              v -= meanArr[c];
            if ( stdArr )
              {
                if ( !( stdArr[c] > 0.0 ) || !std::isfinite( stdArr[c] ) )
                  throw RSOperatorError( ErrorCode::InvalidParameter,
                                         "preprocess.std must be finite and > 0 for every fed channel" );
                v /= stdArr[c];
              }
          }
          v = v * scale + offset;
          data[i] = static_cast<float>( v );
        }
      }
    }

    cv::Mat tileMat = hwc.clone(); // detached from the reused window buffer
    if ( resizeToInput && ( winW != modelW || winH != modelH ) )
    {
      // cv::resize is limited to few channels; resample per band and merge.
      std::vector<cv::Mat> channels;
      cv::split( tileMat, channels );
      for ( auto &ch : channels )
      {
        cv::Mat resized;
        cv::resize( ch, resized, cv::Size( modelW, modelH ), 0, 0, interp );
        ch = resized;
      }
      cv::merge( channels, tileMat );
    }
    // R20-02 (edge tiles): raster dims that are not a multiple of the
    // tile size shrink the fed window of the last column/row tiles, so the
    // batch would mix geometries and the forward refuses it ("mixed tile
    // sizes") — the WHOLE run failed on rasters the engine should tile
    // fine; every bundled segmentation manifest without resize:to_input
    // hits it (batch_size >= 2). Flush the homogeneous prefix before
    // admitting this tile (its core joins the vectors with the mat, AFTER
    // the flush — flushPendingBatch clears all five batch vectors, so a
    // core pushed here would be dropped and the arrays would desync).
    // Correctness-first: a non-divisible edge splits batches at every
    // geometry flip (row-major order: full/narrow alternate per row), so
    // some batches shrink below batch_size; per-tile semantics, the OOM
    // ladder and the output are untouched.
    if ( !batchMats.empty()
         && ( batchMats.front().cols != tileMat.cols
              || batchMats.front().rows != tileMat.rows ) )
      flushPendingBatch( tileIndex - 1 );
    batchCores.push_back( t );
    batchMats.push_back( std::move( tileMat ) );
    batchMasks.push_back( invalidMask.clone() ); // detached from the per-tile scratch mask
    batchFedSize.emplace_back( resizeToInput ? modelW : winW, resizeToInput ? modelH : winH );
    batchValidPixels.push_back( validPixels );

    const bool batchFull = static_cast<int>( batchMats.size() ) >= batchSize || tileIndex == totalTiles - 1;
    if ( !batchFull )
      continue;

    flushPendingBatch( tileIndex );
  }

  // R24-B (adversarial review, P1): a VALID tail batch could sit pending
  // forever — the last tile deferring as all-NoData `continue`s past the
  // batch-full check, and when a writer already exists neither the probe
  // block nor flushDeferredNoData touches the pending mats, so the final
  // valid strip never reached the model or the output (silently zeros in a
  // Labels product, weight-0 NoData under feathering). Flush unconditionally:
  // with an empty batch it is a no-op, and it makes the !writer prefix
  // flush below redundant but harmless.
  if ( !batchMats.empty() )
    flushPendingBatch( totalTiles - 1 );

  // Entire raster is NoData: no regular batch ever ran, so the writer (and
  // with it the model's true output channel count) does not exist yet. One
  // zero-tile probe forward establishes the output shape — its result is
  // NaN-restored like any other invalid tile. The probe tile is popped from
  // the deferred list and written by the normal flushBatch path. (R20-02's
  // earlier "flush the pending prefix" leg is subsumed by the unconditional
  // flush above and kept only as belt-and-braces.)
  if ( !deferredNoData.empty() && !writer && !batchMats.empty() )
    flushPendingBatch( totalTiles - 1 );
  if ( !deferredNoData.empty() && !writer )
  {
    const CoreTile probeTile = deferredNoData.front();
    deferredNoData.erase( deferredNoData.begin() );
    // The probe tile was counted as skipped when it deferred; the probe now
    // FORWARDS it, so the skip accounting rolls back — otherwise the tile is
    // counted twice (tilesProcessed + tilesSkippedNoData both include it)
    // and the done+skipped progress numerator passes totalTiles.
    --skipped;
    --stats.tilesSkippedNoData;
    const int probeFedW = resizeToInput ? modelW : probeTile.w + 2 * halo;
    const int probeFedH = resizeToInput ? modelH : probeTile.h + 2 * halo;
    batchMats.push_back( cv::Mat( probeFedH, probeFedW, CV_32FC( bandCount ), cv::Scalar( 0.0 ) ) );
    batchMasks.push_back( cv::Mat( probeTile.h, probeTile.w, CV_8UC1, cv::Scalar( 1 ) ) );
    batchFedSize.emplace_back( probeFedW, probeFedH );
    batchCores.push_back( probeTile );
    batchValidPixels.push_back( 0 );
    flushBatch( totalTiles - 1 );
  }
  if ( !deferredNoData.empty() )
    flushDeferredNoData( totalTiles - 1, rasterH );

  }
  catch ( ... )
  {
    // R30-T02 (WP05): a forward terminated mid-pass by the cancel bridge
    // surfaces as whatever the provider threw; the run's own context is the
    // authority on WHY — report Cancelled, not a failed computation.
    if ( context.isCancelled() )
    {
      abandonOnFailure();
      throw RSOperatorError( ErrorCode::Cancelled,
                             "inference cancelled during the forward pass" );
    }
    abandonOnFailure();
    throw;
  }

  QString writeError;
  if ( accumulator )
    accumulator->finish( *writer ); // Platform 9.0 (M5): blended rows finalize here
  if ( !writer || !writer->closeWithError( &writeError ) )
  {
    if ( writer )
      writer->removeOutput();
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "failed to finalize output raster: " + writeError.toStdString() );
  }
  // Platform 10.0: manifest-driven morphological cleanup runs on the STAGED
  // product BEFORE publication — the caller's path still only ever sees a
  // complete product, and a crash can only abandon the stage.
  if ( ( mode == RasterOutputMode::Labels || mode == RasterOutputMode::Mask )
       && !m_model.postprocess.morphology.empty() )
  {
    try
    {
      applyMorphologyPass( stagePath, m_model.postprocess.morphology,
                           m_model.postprocess.morphologyKernelPx, stats.classPixelCounts,
                           [ &context ] { return context.isCancelled(); } );
    }
    catch ( ... )
    {
      // The stage sits outside the tile loop's abandon scope (the writer is
      // already closed) — remove it explicitly or a cancelled/failed pass
      // strands `<output>.tmp~` next to the caller's path. The .morph~
      // intermediate is removed too: allocation failures inside the pass
      // (bad_alloc from a row-band window) bypass the pass's own cleanup.
      QFile::remove( stagePath + QStringLiteral( ".morph~" ) );
      QFile::remove( stagePath );
      throw;
    }
  }

  // Atomic publish: only a fully written, closed raster is renamed onto the
  // caller's path (same directory — same volume). ProductPublishGuard owns
  // the previous pair across the swap AND the sidecar publish: a failure at
  // ANY step restores it, and the crash-orphan states a killed run leaves
  // (a parked product, or a swapped product that never got its sidecar) are
  // adopted back on the next publish instead of being destroyed. Platform
  // 8.0: a published raster inference product always carries its provenance
  // sidecar — the guard parks the old sidecar with the old product BEFORE
  // the swap, so a crash can only leave a MISSING sidecar, never a stale one.
  const QString finalPath = QString::fromStdString( outputPath );
  {
    ProductPublishGuard publishGuard( finalPath, QStringLiteral( ".prev~" ),
                                      "raster.publish_park", stagePath );
    publishGuard.publishStaged( stagePath, "raster.publish_swap",
                                "failed to publish output raster to: " + outputPath );
    stats.tilesProcessed = done; // counters finalized BEFORE the document build
    const Json::Value prov = buildProvenanceDocument( m_model, m_runtime, stats, {}, contract );
    std::string provError;
    if ( !publishProvenanceSidecar( finalPath, prov, "raster.publish_sidecar", &provError ) )
      throw RSOperatorError( ErrorCode::FileNotWritable, provError );
    publishGuard.disarm();
  }
  context.reportProgressForced( 1.0, "Tiled inference complete" );
  stats.tilesProcessed = done;
  stats.eoPreflight = m_lastEoPreflight;
  return stats;
}

// --- Platform 7.0: multimodal / temporal tiled inference --------------------

void TileInferenceEngine::publishClassificationArtifact( const Json::Value &doc,
                                                        const std::string &outputPath )
{
  // Same publish contract as the raster engines — ProductPublishGuard owns
  // the previous artifact across the swap (no separate sidecar: the artifact
  // IS the provenance document) and adopts the crash-orphan state a killed
  // run leaves. Shared by the single-model writer and the ensemble combiner
  // (Platform 13.0) so ONE atomic-publish contract exists.
  const QFileInfo outFi( QString::fromStdString( outputPath ) );
  // R24-B: unique per attempt — the fixed ".stage~" name left the staged
  // write outside the (swap-time) fence, so two concurrent scene publishes
  // on one output path interleaved writes on one shared stage file.
  sweepStaleStagePaths( outFi.absoluteFilePath() );
  const QString stagePath = uniqueStagePath( outFi.absoluteFilePath() );
  QFile stage( stagePath );
  if ( !stage.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "failed to stage the classification artifact: "
                             + stagePath.toStdString() );
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "  ";
  const std::string text = Json::writeString( builder, doc );
  stage.write( text.data(), static_cast<qint64>( text.size() ) );
  stage.close();
  if ( stage.error() != QFileDevice::NoError )
  {
    stage.remove();
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "failed to write the classification artifact: "
                             + stagePath.toStdString() );
  }
  ProductPublishGuard publishGuard( outFi.absoluteFilePath(), QStringLiteral( ".prev~" ),
                                    "scene.publish_park", stagePath );
  publishGuard.publishStaged( stagePath, "scene.publish_swap",
                              "failed to publish the classification artifact: "
                                + outFi.absoluteFilePath().toStdString() );
  publishGuard.disarm();
}

SceneClassificationResult TileInferenceEngine::classifyScene( const std::string &inputPath,
                                                             const std::vector<int> &bands,
                                                             RSOperatorContext &context,
                                                             const TileInferenceRunOptions &options )
{
  if ( !m_runtime )
    throw RSOperatorError( ErrorCode::ComputationError, "tile inference engine has no runtime session" );

  // R30-T02 (WP01): unified execution-contract resolver — the lane-shared
  // rules (preprocess pad/clamp support, declared postprocess that can never
  // execute on this lane) refuse here exactly as the plan reports them.
  enforceExecutionContract( m_model, InferenceLane::SceneClassification, options.outputMode,
                            options.blend );
  // R30-T02 (WP05): per-invocation forward cancellation (see run()).
  const ForwardCancelBridge cancelBridge( m_runtime, context );

  // Scene classification contract: declared classes, single head, and a
  // score semantics that is actually a class score (a "distance" head is a
  // retrieval/embedding output, not a classification distribution).
  if ( m_model.output.classes.empty() )
    throw RSOperatorError( ErrorCode::InvalidInputData,
                           "scene classification requires output.classes in the manifest" );
  if ( m_model.output.tensorNames.size() > 1 )
    throw RSOperatorError( ErrorCode::InvalidInputData,
                           "scene classification consumes ONE head; this manifest declares "
                             + std::to_string( m_model.output.tensorNames.size() ) + " tensor names" );
  const std::string confidenceSemantics =
    m_model.output.heads.empty() ? std::string() : m_model.output.heads.front().confidence;
  if ( confidenceSemantics == "distance" )
    throw RSOperatorError( ErrorCode::InvalidInputData,
                           "head confidence semantics 'distance' is not a classification "
                             "distribution — scene classification refuses it" );
  const std::string headName = m_model.output.tensorNames.empty() ? std::string()
                                                                  : m_model.output.tensorNames.front();

  GdalDatasetWrapper ds;
  if ( !ds.open( QString::fromStdString( inputPath ) ) )
    throw RSOperatorError( ErrorCode::GdalError, "failed to open input raster: " + inputPath );
  const int rasterW = ds.width();
  const int rasterH = ds.height();
  const int rasterBands = ds.bandCount();
  if ( rasterW <= 0 || rasterH <= 0 || rasterBands <= 0 )
    throw RSOperatorError( ErrorCode::InvalidInputData, "input raster is empty: " + inputPath );

  std::vector<int> bandList = bands;
  if ( bandList.empty() )
  {
    bandList.resize( rasterBands );
    for ( int i = 0; i < rasterBands; ++i )
      bandList[static_cast<std::size_t>( i )] = i + 1;
  }
  else
  {
    for ( int b : bandList )
      if ( b < 1 || b > rasterBands )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "band " + std::to_string( b ) + " out of range (1.."
                                 + std::to_string( rasterBands ) + ")" );
  }
  const int bandCount = static_cast<int>( bandList.size() );
  if ( bandCount > CV_CN_MAX )
    throw RSOperatorError( ErrorCode::InvalidInputData,
                           "input selection carries " + std::to_string( bandCount )
                             + " bands but cv::Mat supports at most " + std::to_string( CV_CN_MAX )
                             + " channels — declare input.bands to select a subset" );

  // EO domain preflight (same contract as run()): AFTER the effective band
  // selection resolves, so wavelength windows verify the PHYSICAL bands the
  // caller actually fed (R18-B: passing no band list checked role i against
  // file band i+1 — wrong refusals for band-selected inputs and false passes
  // for out-of-window fed bands).
  if ( m_model.eo.declared )
    m_lastEoPreflight = enforceEoPreflight( m_model, inputPath, bandList ).toJson();

  if ( const std::string dtypeError =
         inputDTypeMismatch( m_model, bandList,
                             [ &ds ]( int band ) { return ds.bandDataType( band ); } );
       !dtypeError.empty() )
    throw RSOperatorError( ErrorCode::InvalidInputData, dtypeError );
  // The input fingerprint is computed HERE (where the band list lives) so the
  // artifact writer and the ensemble combiner record the same evidence.
  const Json::Value windowFingerprint =
    feedFingerprint( inputPath, bandList, options.fingerprintContentMaxBytes );
  if ( !m_model.input.bandRoles.empty()
       && m_model.input.bandRoles.size() != static_cast<std::size_t>( bandCount ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "model manifest declares "
                             + std::to_string( m_model.input.bandRoles.size() )
                             + " band roles but " + std::to_string( bandCount )
                             + " bands are fed (pass an explicit band list or fix the manifest)" );

  // (#646 discipline: the multimodal-only preprocess knobs are refused by the
  // unified contract resolver at the top of this function — never silently
  // ignored.)

  // The WHOLE scene is one window: bound it so a scene run can never turn
  // into an unbounded allocation (extent AND extent x bands — a hyperspectral
  // chip allocates extent*bands floats). Chips/resampled scenes are the
  // contract; full rasters belong to rs:segment / rs:infer (tiled semantics).
  constexpr long long kMaxScenePixels = 2048LL * 2048LL;
  constexpr long long kMaxSceneFloats = 33554432LL; // 128 MiB of float32 samples
  if ( static_cast<long long>( rasterW ) * rasterH > kMaxScenePixels )
    throw RSOperatorError(
      ErrorCode::InvalidInputData,
      "scene classification feeds the whole raster as ONE window; input is "
        + std::to_string( rasterW ) + "x" + std::to_string( rasterH ) + " px which exceeds the "
        + std::to_string( kMaxScenePixels ) + " px scene bound — feed a chip or resampled scene, "
        "or use the tiled operators for full rasters" );
  if ( static_cast<long long>( rasterW ) * rasterH * bandCount > kMaxSceneFloats )
    throw RSOperatorError(
      ErrorCode::InvalidInputData,
      "scene window " + std::to_string( rasterW ) + "x" + std::to_string( rasterH ) + " x "
        + std::to_string( bandCount ) + " bands exceeds the scene sample bound ("
        + std::to_string( kMaxSceneFloats ) + " floats) — reduce the bands fed or the scene size" );

  // Read the scene window and preprocess with the SAME semantics as the tile
  // path: declared sentinels -> NaN, all-invalid tracking, nodata zero-fill,
  // linear/mean_std normalization (scale applied last), per-channel resize.
  const ModelPreprocessContract &pre = m_model.preprocess;
  const bool meanStd = pre.normalize == "mean_std";
  if ( meanStd && !pre.mean.empty() && pre.mean.size() != static_cast<std::size_t>( bandCount ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "preprocess.mean declares " + std::to_string( pre.mean.size() )
                             + " channels but " + std::to_string( bandCount ) + " bands are fed" );
  if ( meanStd && !pre.stdv.empty() && pre.stdv.size() != static_cast<std::size_t>( bandCount ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "preprocess.std declares " + std::to_string( pre.stdv.size() )
                             + " channels but " + std::to_string( bandCount ) + " bands are fed" );

  std::vector<float> sceneBuffer( static_cast<std::size_t>( rasterW ) * rasterH * bandCount );
  if ( !readBipWindow( ds, bandList, 0, 0, rasterW, rasterH, sceneBuffer.data() ) )
    throw RSOperatorError( ErrorCode::GdalError,
                           "failed to read scene window from: " + inputPath );

  // Declared per-band sentinels -> NaN (band i = bandList[i]).
  std::vector<bool> bandHasSentinel( static_cast<std::size_t>( bandCount ), false );
  std::vector<float> bandSentinel( static_cast<std::size_t>( bandCount ), 0.0f );
  for ( int i = 0; i < bandCount; ++i )
  {
    bool has = false;
    const double sentinel = ds.bandNoDataValue( bandList[static_cast<std::size_t>( i )], &has );
    bandHasSentinel[static_cast<std::size_t>( i )] = has;
    bandSentinel[static_cast<std::size_t>( i )] = static_cast<float>( sentinel );
  }
  std::size_t validSamples = 0;
  const std::size_t totalFloats = sceneBuffer.size();
  for ( std::size_t i = 0; i < totalFloats; ++i )
  {
    const std::size_t b = i % static_cast<std::size_t>( bandCount );
    float &v = sceneBuffer[i];
    if ( bandHasSentinel[b] && v == bandSentinel[b] )
      v = std::numeric_limits<float>::quiet_NaN();
    if ( !std::isfinite( v ) )
      v = 0.0f; // nodata_policy "zero"
    else
      ++validSamples;
  }
  // Zero evidence must not be classified: forwarding an all-zero window
  // publishes a confident-looking label from pixels the input never had.
  if ( validSamples == 0 )
    throw RSOperatorError(
      ErrorCode::InvalidInputData,
      "scene classification input window contains no valid samples (every fed "
      "band value is NoData/NaN); refusing to classify from zero evidence" );
  if ( meanStd || ( pre.normalize == "linear" && ( pre.scale != 1.0 || pre.offset != 0.0 ) ) )
  {
    const double *meanArr = meanStd && !pre.mean.empty() ? pre.mean.data() : nullptr;
    const double *stdArr = meanStd && !pre.stdv.empty() ? pre.stdv.data() : nullptr;
    for ( std::size_t i = 0; i < totalFloats; ++i )
    {
      const std::size_t c = i % static_cast<std::size_t>( bandCount );
      double v = sceneBuffer[i];
      if ( meanStd )
      {
        if ( meanArr )
          v -= meanArr[c];
        if ( stdArr )
          {
            if ( !( stdArr[c] > 0.0 ) || !std::isfinite( stdArr[c] ) )
              throw RSOperatorError( ErrorCode::InvalidParameter,
                                     "preprocess.std must be finite and > 0 for every fed channel" );
            v /= stdArr[c];
          }
      }
      v = v * pre.scale + pre.offset; // Platform 10.0: additive offset, after scale
      sceneBuffer[i] = static_cast<float>( v );
    }
  }

  cv::Mat sceneMat( rasterH, rasterW, CV_32FC( bandCount ), sceneBuffer.data() );
  const bool resizeToInput =
    pre.resize == "to_input" && m_model.input.width > 0 && m_model.input.height > 0;
  if ( resizeToInput )
  {
    const int interp = pre.interpolation == "nearest" ? cv::INTER_NEAREST : cv::INTER_LINEAR;
    std::vector<cv::Mat> channels;
    cv::split( sceneMat, channels );
    for ( auto &ch : channels )
    {
      cv::Mat resized;
      cv::resize( ch, resized, cv::Size( m_model.input.width, m_model.input.height ), 0, 0, interp );
      ch = resized;
    }
    cv::merge( channels, sceneMat );
  }

  // The runtime contract is 4-D NCHW; sceneMat is an HWC (multi-channel 2-D)
  // image. Pack band-major planes before the forward — handing the 2-D HWC
  // Mat to infer() made every default-backend rs:classify fail.
  cv::Mat nchw;
  {
    const int inputH = sceneMat.rows;
    const int inputW = sceneMat.cols;
    const int dims[4] = { 1, bandCount, inputH, inputW };
    nchw.create( 4, dims, CV_32F );
    std::vector<cv::Mat> planes;
    cv::split( sceneMat, planes );
    const int planeDims[2] = { inputH, inputW };
    for ( int c = 0; c < bandCount; ++c )
      planes[static_cast<std::size_t>( c )].copyTo(
        cv::Mat( 2, planeDims, CV_32F, nchw.ptr<float>( 0, c ) ) );
  }
  context.reportProgress( 0.4, "Scene classification: single forward pass" );
  cv::Mat out;
  try
  {
    out = headName.empty() ? m_runtime->infer( nchw )
                           : m_runtime->infer( nchw, headName );
  }
  catch ( ... )
  {
    // R1-2: a forward terminated by the cancel bridge reports Cancelled —
    // the run context is the authority on WHY (same conversion as the
    // raster/detection engines).
    if ( context.isCancelled() )
      throw RSOperatorError( ErrorCode::Cancelled,
                             "inference cancelled during the forward pass" );
    throw;
  }
  if ( out.empty() || out.type() != CV_32F )
    throw RSOperatorError( ErrorCode::ComputationError,
                           "classification head output must be a non-empty float32 tensor" );

  // Reduce the class axis to per-class scores by spatial mean-pooling.
  const int classCount = static_cast<int>( m_model.output.classes.size() );
  std::vector<double> scores( static_cast<std::size_t>( classCount ), 0.0 );
  bool reduced = false;
  if ( out.dims == 4 && out.size[1] == classCount )
  {
    const int N = out.size[0], H = out.size[2], W = out.size[3];
    for ( int c = 0; c < classCount; ++c )
    {
      double sum = 0.0;
      for ( int n = 0; n < N; ++n )
        for ( int y = 0; y < H; ++y )
          for ( int x = 0; x < W; ++x )
          {
            // ptr(i0,i1) is documented for 2-D mats; the explicit N-D index
            // form is unambiguous for the 4-D output batch.
            const int index[4] = { n, c, y, 0 };
            sum += out.ptr<float>( index )[x];
          }
      scores[static_cast<std::size_t>( c )] = sum / static_cast<double>( N * H * W );
    }
    reduced = true;
  }
  else if ( out.dims == 2 && out.rows == 1 && out.cols == classCount )
  {
    for ( int c = 0; c < classCount; ++c )
      scores[static_cast<std::size_t>( c )] = out.ptr<float>( 0 )[c];
    reduced = true;
  }
  else if ( out.dims == 2 && out.rows == classCount )
  {
    for ( int c = 0; c < classCount; ++c )
    {
      double sum = 0.0;
      for ( int x = 0; x < out.cols; ++x )
        sum += out.ptr<float>( c )[x];
      scores[static_cast<std::size_t>( c )] = sum / static_cast<double>( out.cols );
    }
    reduced = true;
  }
  else if ( out.dims == 1 && out.size[0] == classCount )
  {
    for ( int c = 0; c < classCount; ++c )
      scores[static_cast<std::size_t>( c )] = out.ptr<float>()[c];
    reduced = true;
  }
  if ( !reduced )
    throw RSOperatorError(
      ErrorCode::ComputationError,
      "classification head output shape does not expose the declared class axis ("
        + std::to_string( classCount ) + " classes); got dims=" + std::to_string( out.dims ) );

  // Scores -> probabilities per the head's confidence semantics.
  std::vector<double> probabilities( static_cast<std::size_t>( classCount ), 0.0 );
  if ( confidenceSemantics == "logit" )
  {
    const double maxLogit = *std::max_element( scores.begin(), scores.end() );
    double sum = 0.0;
    for ( int c = 0; c < classCount; ++c )
    {
      probabilities[static_cast<std::size_t>( c )] =
        std::exp( scores[static_cast<std::size_t>( c )] - maxLogit );
      sum += probabilities[static_cast<std::size_t>( c )];
    }
    for ( int c = 0; c < classCount; ++c )
      probabilities[static_cast<std::size_t>( c )] /= sum;
  }
  else
  {
    // "probability" (default [0,1]): clamped, never re-normalized silently.
    for ( int c = 0; c < classCount; ++c )
      probabilities[static_cast<std::size_t>( c )] =
        std::clamp( scores[static_cast<std::size_t>( c )], 0.0, 1.0 );
  }
  // Hardening 15/20: fail closed on non-finite scores. std::clamp passes NaN
  // through, a single NaN logit poisons the whole softmax denominator, and a
  // NaN probability used to be published verbatim (or silently elected class
  // 0 under weighted voting, because NaN never wins a `>` comparison).
  // classifyScene is the shared core for the single-model writer AND every
  // ensemble member, so this one gate protects both lanes — the scene lane
  // now matches the raster combine's NaN poisoning and WBF's non-finite box
  // gate.
  for ( double value : probabilities )
  {
    if ( !std::isfinite( value ) )
      throw RSOperatorError(
        ErrorCode::ComputationError,
        "model produced non-finite class scores (NaN/Inf) — refusing to publish "
        "a scene classification built on them" );
  }
  m_lastScene = SceneClassificationResult{
    probabilities, scores,
    confidenceSemantics.empty() ? std::string( "probability" ) : confidenceSemantics,
    validSamples, totalFloats, rasterW, rasterH, bandCount, windowFingerprint };
  return m_lastScene;
}

Json::Value TileInferenceEngine::runSceneClassification( const std::string &inputPath,
                                                         const std::vector<int> &bands,
                                                         const std::string &outputPath,
                                                         RSOperatorContext &context,
                                                         const TileInferenceRunOptions &options )
{
  // The computation core is shared with the ensemble combiner (Platform 13.0):
  // ONE implementation of the scene window, preprocessing, forward pass and
  // score→probability semantics.
  const SceneClassificationResult scene = classifyScene( inputPath, bands, context, options );
  const std::vector<double> &probabilities = scene.probabilities;
  const std::string &confidenceSemantics = scene.scoreSemantics;
  const int classCount = static_cast<int>( m_model.output.classes.size() );

  int best = 0;
  for ( int c = 1; c < classCount; ++c )
    if ( probabilities[static_cast<std::size_t>( c )]
         > probabilities[static_cast<std::size_t>( best )] )
      best = c; // ties keep the lowest index (deterministic)

  // Typed classification artifact (exp-rs-classification/1), written with the
  // same stage+rename atomicity as the provenance sidecars.
  Json::Value doc( Json::objectValue );
  doc["schema"] = "exp-rs-classification/1";
  Json::Value artifact( Json::objectValue );
  artifact["kind"] = "classification";
  artifact["path"] = outputPath;
  artifact["schema_version"] = 1;
  doc["artifact"] = artifact;
  doc["predicted_index"] = best;
  doc["predicted_class"] = m_model.output.classes[static_cast<std::size_t>( best )];
  Json::Value probabilitiesJson( Json::objectValue );
  for ( int c = 0; c < classCount; ++c )
    probabilitiesJson[m_model.output.classes[static_cast<std::size_t>( c )].c_str()] =
      probabilities[static_cast<std::size_t>( c )];
  doc["probabilities"] = probabilitiesJson;
  doc["score_semantics"] = confidenceSemantics.empty() ? "probability" : confidenceSemantics;
  Json::Value sceneJson( Json::objectValue );
  sceneJson["width"] = scene.width;
  sceneJson["height"] = scene.height;
  sceneJson["bands"] = scene.bands;
  sceneJson["valid_fraction"] = scene.totalSamples > 0
                                  ? static_cast<double>( scene.validSamples )
                                      / static_cast<double>( scene.totalSamples )
                                  : 0.0;
  doc["scene"] = sceneJson;
  Json::Value modelJson( Json::objectValue );
  modelJson["name"] = m_model.name;
  modelJson["identity_tag"] = m_model.identityTag();
  if ( !m_model.contentDigest.empty() )
    modelJson["content_digest"] = m_model.contentDigest;
  if ( !m_model.packageDigest.empty() )
    modelJson["package_digest"] = m_model.packageDigest;
  modelJson["task"] = m_model.task;
  doc["model"] = modelJson;
  Json::Value inputJson( Json::objectValue );
  inputJson["path"] = inputPath;
  inputJson["fingerprint"] = scene.inputFingerprint;
  doc["input"] = inputJson;
  {
    const ProviderRuntimeDetails details = m_runtime->providerDetails();
    Json::Value provider( Json::objectValue );
    if ( !details.executionProvider.empty() )
      provider["execution_provider"] = details.executionProvider;
    if ( !details.runtimeVersion.empty() )
      provider["runtime_version"] = details.runtimeVersion;
    if ( !provider.empty() )
      doc["provider"] = provider;
  }
  if ( !m_lastEoPreflight.isNull() )
    doc["eo_preflight"] = m_lastEoPreflight;
  // Hardening 15/20: the durable artifact carries the same top-level identity
  // fields the service returns in its payload — they used to exist only on
  // the in-memory copy AFTER this publish, so the on-disk document silently
  // lacked them.
  doc["backend"] = m_runtime->backendName();
  doc["device"] = m_runtime->deviceName();
  doc["model_ref"] = m_model.stableId();

  publishClassificationArtifact( doc, outputPath );

  context.reportProgress( 1.0, "Scene classification: " + m_model.output.classes[static_cast<std::size_t>( best )] );
  return doc;
}

std::string TileInferenceEngine::gridMismatch( const std::string &primaryPath, int primaryW,
                                               int primaryH, const double *primaryGeoTransform,
                                               const std::string &otherPath, int otherW, int otherH,
                                               const double *otherGeoTransform )
{
  if ( primaryW != otherW || primaryH != otherH )
    return "input grids are not co-registered: '" + primaryPath + "' is "
             + std::to_string( primaryW ) + "x" + std::to_string( primaryH ) + " but '" + otherPath
             + "' is " + std::to_string( otherW ) + "x" + std::to_string( otherH )
             + " — align the rasters first (the runtime never warps implicitly)";
  if ( primaryGeoTransform && otherGeoTransform )
  {
    for ( int i = 0; i < 6; ++i )
    {
      if ( std::abs( primaryGeoTransform[i] - otherGeoTransform[i] ) > 1e-6 )
        return "input grids are not co-registered: '" + primaryPath + "' and '" + otherPath
                 + "' carry different geotransforms — align the rasters first (warp/resample "
                   "through the geospatial raster_convert seam), the runtime refuses misaligned "
                   "feeds instead of guessing";
    }
  }
  return {};
}

std::string TileInferenceEngine::crsMismatch( const std::string &primaryPath,
                                              const std::string &primaryCrs,
                                              const std::string &otherPath,
                                              const std::string &otherCrs,
                                              bool strictAlignment )
{
  const int comparison = compareCrs( QString::fromStdString( primaryCrs ),
                                     QString::fromStdString( otherCrs ) );
  if ( comparison == 0 )
    return {};
  if ( comparison < 0 )
  {
    // At least one side declares no CRS. Non-strict feeds keep the
    // historical behavior (geometry-only check); alignment=reference demands
    // VERIFIED co-registration, so an unverifiable CRS is a refusal.
    if ( !strictAlignment )
      return {};
    return "input grids are not verifiably co-registered: '" + primaryPath + "' and '"
             + otherPath + "' — one of the rasters declares no CRS, and the input "
             "contract demands alignment=reference (verify the CRS or relax the "
             "alignment declaration; the runtime never guesses a CRS)";
  }
  return "input grids are not co-registered: '" + primaryPath + "' ("
           + ( primaryCrs.empty() ? "<no CRS>" : crsDisplayName( QString::fromStdString( primaryCrs ) ) )
           + ") and '" + otherPath + "' ("
           + ( otherCrs.empty() ? "<no CRS>" : crsDisplayName( QString::fromStdString( otherCrs ) ) )
           + ") carry different coordinate reference systems — identical geotransform "
             "numbers under different CRS do NOT describe the same ground. Align the "
             "rasters through the geospatial raster_convert warp seam; the runtime "
             "refuses misaligned feeds instead of warping implicitly";
}

TileInferenceStats TileInferenceEngine::runMultiInput( const std::vector<NamedRasterFeed> &feeds,
                                                       const std::string &outputPath,
                                                       RSOperatorContext &context,
                                                       const TileInferenceRunOptions &options )
{
  if ( !m_runtime )
    throw RSOperatorError( ErrorCode::ComputationError, "tile inference engine has no runtime session" );
  if ( feeds.empty() )
    throw RSOperatorError( ErrorCode::InvalidParameter, "multi-input inference needs at least one feed" );
  // R29-T01 (WP07): feather blending is implemented for the multi-input
  // engine (probability stack only — the lane's only output format), reusing
  // the single-input FeatherAccumulator semantics. R30-T02 (WP01): every
  // blend/preprocess/postprocess contract this lane enforces (halo, pad,
  // derived-format refusal, resize=to_input, morphology/calibration
  // execution) is resolved by the unified contract resolver — the same
  // function the inference plan consults, so the two can no longer drift.
  const ResolvedExecutionContract contract = enforceExecutionContract(
    m_model, InferenceLane::MultiInputRaster, options.outputMode, options.blend );
  const TileBlend blend = contract.blend;
  if ( blend == TileBlend::Feather && m_model.postprocess.maskThreshold >= 0.0 )
    throw RSOperatorError(
      ErrorCode::InvalidParameter,
      "mask_threshold with feather blending is undefined: per-tile binary masks "
      "would be averaged into fractional probabilities; threshold the blended "
      "product downstream or set blend=none" );
  // R30-T02 (WP05): per-invocation forward cancellation (see run()).
  const ForwardCancelBridge cancelBridge( m_runtime, context );

  // Head resolution: identical contract to run() (manifest tensor_names vs
  // the graph's own outputs; advisory when the runtime cannot enumerate).
  std::vector<std::string> headNames;
  if ( !m_model.output.tensorNames.empty() )
  {
    if ( const std::string missing = missingOutputTensor( m_model, m_runtime->outputTensorNames() );
         !missing.empty() )
      throw RSOperatorError( ErrorCode::InvalidInputData, missing );
    headNames = m_runtime->outputTensorNames().empty() ? std::vector<std::string>{ m_model.output.tensorNames.front() }
                                                       : m_model.output.tensorNames;
  }
  else
    headNames = { std::string() };
  const std::string uncertainty = uncertaintyMethod( m_model );

  // (R30-T02 WP01: the probability-stack-only and resize=to_input refusals
  // moved into the unified contract resolver — same messages, one source.)

  // Map feeds onto the manifest input contracts: by NAME (the binding
  // document) or positionally when the feed omits its name. Duplicate names
  // refuse — ambiguity is never resolved silently.
  if ( feeds.size() != m_model.inputs.size() )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "model declares " + std::to_string( m_model.inputs.size() )
                             + " inputs but " + std::to_string( feeds.size() )
                             + " feeds were given" );

  // R15-C C05 (B3): capability negotiation BEFORE the first forward. The
  // session's declared capabilities are the contract consumers negotiate
  // against; a manifest asking beyond them used to be discovered by the
  // provider's own throw INSIDE the tile loop — after the input rasters were
  // opened and read, and classified as a computation failure instead of a
  // schema mismatch. Refuse here, where the seam is cheap and nothing ran.
  // Either seam counts as a declaration: Platform 7.0 capabilities()
  // (multiInput) or the historical supportsMultiInput() — a session that
  // implements neither cannot feed several inputs in one pass.
  // (The rank axis stays enforced by the provider's own inferNamed refusal:
  // the default capabilities() describes the historical rank-4 contract and
  // sessions that accept more do not re-declare it, so a preflight gate on
  // maxRank would refuse legitimate N-D sessions.)
  if ( feeds.size() > 1 && !m_runtime->capabilities().multiInput
       && !m_runtime->supportsMultiInput() )
    throw RSOperatorError(
      ErrorCode::InvalidInputData,
      "session backend '" + m_runtime->backendName()
        + "' does not support multi-input models (capabilities().multiInput and "
          "supportsMultiInput() are both false) — the model declares "
      + std::to_string( m_model.inputs.size() )
      + " inputs; run it on a multi-input backend or one input at a time" );

  std::vector<std::size_t> feedContract( feeds.size() );
  for ( std::size_t f = 0; f < feeds.size(); ++f )
  {
    if ( feeds[f].name.empty() )
    {
      // EN-15-F06: an unnamed feed takes the next UNCLAIMED input, not
      // slot f. A named feed that already claimed that slot (feeds
      // [B, unnamed] on inputs [A, B]) used to bind both feeds to B.
      bool placed = false;
      for ( std::size_t c = 0; c < m_model.inputs.size(); ++c )
      {
        if ( std::find( feedContract.begin(), feedContract.begin() + f, c )
             == feedContract.begin() + f )
        {
          feedContract[f] = c;
          placed = true;
          break;
        }
      }
      if ( !placed )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "unnamed feed has no remaining model input" );
      continue;
    }
    bool matched = false;
    for ( std::size_t c = 0; c < m_model.inputs.size(); ++c )
    {
      if ( m_model.inputs[c].name == feeds[f].name )
      {
        if ( std::find( feedContract.begin(), feedContract.begin() + f, c ) != feedContract.begin() + f )
          throw RSOperatorError( ErrorCode::InvalidParameter,
                                 "two feeds share the input name '" + feeds[f].name + "'" );
        feedContract[f] = c;
        matched = true;
        break;
      }
    }
    if ( !matched )
      throw RSOperatorError( ErrorCode::InvalidInputData,
                             "feed '" + feeds[f].name
                               + "' matches no declared model input (declared: "
                               + ( m_model.inputs.empty() || m_model.inputs[0].name.empty()
                                     ? std::string( "<unnamed>" )
                                     : m_model.inputs[0].name )
                               + "...)" );
  }

  // Platform 10.0: EO domain preflight per feed — enforced against each
  // feed's BOUND contract and ITS effective band selection, after the
  // by-name/positional binding above, BEFORE any tile is read (and therefore
  // before any product is staged or published — R18-B: this gate used to run
  // after publishStaged/publishProvenanceSidecar/disarm, so an enforced
  // calibration refusal left a fully published product behind a "failed" run).
  if ( m_model.eo.declared )
  {
    Json::Value perFeed( Json::arrayValue );
    for ( std::size_t f = 0; f < feeds.size(); ++f )
    {
      const ModelInputContract &contract = m_model.inputs[feedContract[f]];
      for ( const std::string &feedPath : feeds[f].paths )
      {
        Json::Value entry( Json::objectValue );
        entry["path"] = feedPath;
        entry["report"] = enforceEoPreflight( m_model, feedPath, feeds[f].bands, &contract ).toJson();
        perFeed.append( entry );
      }
    }
    m_lastEoPreflight = perFeed;
  }

  // Platform 9.0 (M3): each feed resolves its EFFECTIVE preprocessing — the
  // per-input override when the manifest declares one, else the global
  // contract. The shared `pre`/`meanStd`/`hasClamp` locals below remain the
  // SINGLE-INPUT path; runMultiInput never reads them for a feed.
  const ModelPreprocessContract &pre = m_model.preprocess;
  const bool meanStd = pre.normalize == "mean_std";
  const bool hasClamp = !std::isnan( pre.clampMin ) || !std::isnan( pre.clampMax );

  // Open every feed's frames; validate the temporal contract and co-registration.
  struct FeedReader
  {
    std::vector<std::unique_ptr<GdalDatasetWrapper>> frames; // per timestep
    /// Platform 8.0 WP-D: per-timestep quality masks (optional, parallel to
    /// frames; null entries only when the feed declares no masks at all).
    std::vector<std::unique_ptr<GdalDatasetWrapper>> qualityMasks;
    std::vector<int> bands;
    int channels = 0;        // bands × temporal length (the fed channel count)
    const ModelInputContract *contract = nullptr;
    std::vector<float> sentinel;
    std::vector<bool> hasSentinel;
    std::vector<float> window; // reused per-tile buffer
    std::vector<float> qualityWindow; // reused per-tile mask buffer (WP-D)
    // Platform 9.0 (M3): the feed's resolved preprocessing contract.
    ModelPreprocessContract preprocess;
  };
  std::vector<FeedReader> readers( feeds.size() );

  // The empty-paths refusal must precede the primary open: feed 0's
  // paths.at(0) below used to run BEFORE the typed check inside the feed
  // loop, so a pathless first feed died on a raw std::out_of_range instead
  // of the typed refusal every other feed gets.
  for ( const NamedRasterFeed &feed : feeds )
    if ( feed.paths.empty() )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feed.name + "' provides no raster paths" );

  GdalDatasetWrapper primary;
  if ( !primary.open( QString::fromStdString( feeds[0].paths.at( 0 ) ) ) )
    throw RSOperatorError( ErrorCode::GdalError,
                           "failed to open primary input raster: " + feeds[0].paths[0] );
  const int rasterW = primary.width();
  const int rasterH = primary.height();
  if ( rasterW <= 0 || rasterH <= 0 )
    throw RSOperatorError( ErrorCode::InvalidInputData, "input raster is empty: " + feeds[0].paths[0] );
  const std::array<double, 6> primaryGt = primary.geoTransform();
  // Raw projection strings are the COMPARISON input (display names can be
  // lossy — authority-less WKT is truncated for messages and would never
  // re-parse); crsDisplayName is for messages/sidecar only.
  const QString primaryProjection = primary.projection();
  const std::string primaryCrsRaw = primaryProjection.toStdString();
  const std::string primaryCrs = crsDisplayName( primaryProjection );
  // Declared before the feed loop: grid provenance accumulates per feed.
  TileInferenceStats stats;
  stats.outputMode = contract.outputMode; // resolved — see the single-input lane

  for ( std::size_t f = 0; f < feeds.size(); ++f )
  {
    FeedReader &reader = readers[f];
    reader.contract = &m_model.inputs[feedContract[f]];
    const ModelInputContract &contract = *reader.contract;
    // Contract dtype of this feed; checked against EVERY temporal frame below.
    int expectedFrameDtype = GDT_Unknown;

    // Platform 9.0 (M3): effective preprocessing for THIS feed — the per-input
    // override when declared, else the global contract (identical values for
    // override-free manifests; historical behavior preserved bit-for-bit).
    reader.preprocess = contract.preprocessDeclared ? contract.preprocess : m_model.preprocess;
    const ModelPreprocessContract &feedPre = reader.preprocess;

    // Platform 8.0 alignment provenance: preparedFrom must parallel the fed
    // paths (or be absent) — a partial list would record wrong origins.
    if ( !feeds[f].preparedFrom.empty()
         && feeds[f].preparedFrom.size() != feeds[f].paths.size() )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feeds[f].name + "': prepared_from provenance has "
                               + std::to_string( feeds[f].preparedFrom.size() ) + " entries but "
                               + std::to_string( feeds[f].paths.size() ) + " frames are fed" );
    // Platform 8.0 CRS authority: strict only when the contract demands
    // verified co-registration (alignment=reference).
    const bool strictAlignment = ( contract.alignment == "reference" );

    // Platform 8.0 dynamic T (sequence collapse): the FEED defines T — every
    // provided frame is fed, no missing-frame policy exists by definition.
    const bool dynamicT = contract.temporalCollapse == "sequence" && contract.temporalDynamic;
    const std::size_t declaredFrames =
      dynamicT ? feeds[f].paths.size()
               : ( contract.temporalLength > 0 ? static_cast<std::size_t>( contract.temporalLength )
                                               : 1u );
    // #1044: with missing_timestep=zero the DECLARED axis materializes frame
    // by frame exactly like the provided axis, so it inherits the same
    // ceiling before reader.frames is resized below (the catalog rejects
    // oversized temporal_length values; this guards hand-built ModelInfo).
    if ( declaredFrames > static_cast<std::size_t>( kMaxTemporalFrames ) )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feeds[f].name + "' declares "
                               + std::to_string( declaredFrames )
                               + " temporal frames; the temporal lane is bounded at "
                               + std::to_string( kMaxTemporalFrames )
                               + " (split the series or coarsen it)" );
    const std::string missingPolicy =
      contract.missingTimestep.empty() ? "refuse" : contract.missingTimestep;
    if ( feeds[f].paths.empty() )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feeds[f].name + "' provides no raster paths" );
    // Resource bound (WP-D): a feed materializes ALL its frames in memory —
    // an unbounded time axis is an unbounded allocation. The ceiling is the
    // shared kMaxTemporalFrames (bounded_math.h) — the same bound the
    // declared axis is held to above, so the two can never diverge.
    if ( feeds[f].paths.size() > static_cast<std::size_t>( kMaxTemporalFrames ) )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feeds[f].name + "' provides "
                               + std::to_string( feeds[f].paths.size() ) + " frames; the "
                               "temporal lane is bounded at " + std::to_string( kMaxTemporalFrames )
                               + " (split the series or coarsen it)" );
    if ( dynamicT )
    {
      if ( feeds[f].paths.size() < 2 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "feed '" + feeds[f].name
                                 + "' declares temporal_dynamic but provides only "
                                 + std::to_string( feeds[f].paths.size() )
                                 + " frame (a time axis needs T >= 2)" );
    }
    else
    {
      if ( feeds[f].paths.size() > declaredFrames )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "feed '" + feeds[f].name + "' provides "
                                 + std::to_string( feeds[f].paths.size() ) + " frames but the input "
                                 "contract declares temporal_length "
                                 + std::to_string( contract.temporalLength ) );
      if ( feeds[f].paths.size() < declaredFrames && missingPolicy != "zero" )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "feed '" + feeds[f].name + "' provides "
                                 + std::to_string( feeds[f].paths.size() ) + " of "
                                 + std::to_string( declaredFrames )
                                 + " temporal frames and missing_timestep=refuse (declare "
                                   "missing_timestep=zero to fill missing frames explicitly)" );
    }
    // Zero-filled frames beyond the provided paths materialize as absent
    // datasets — the read path substitutes zeros for them.

    // Platform 8.0 WP-D: declared acquisition times must parse as ISO 8601
    // and be STRICTLY INCREASING in feed order. A misordered series is a
    // typed refusal — the engine never silently sorts (the model would see a
    // different time axis than the agent intended).
    if ( !feeds[f].timestamps.empty() )
    {
      if ( feeds[f].timestamps.size() != feeds[f].paths.size() )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "feed '" + feeds[f].name + "': " + std::to_string( feeds[f].timestamps.size() )
                                 + " timestamps but " + std::to_string( feeds[f].paths.size() )
                                 + " frames (timestamps must parallel the frames)" );
      QDateTime previous;
      for ( std::size_t t = 0; t < feeds[f].timestamps.size(); ++t )
      {
        const QDateTime parsed =
          QDateTime::fromString( QString::fromStdString( feeds[f].timestamps[t] ), Qt::ISODate );
        if ( !parsed.isValid() )
          throw RSOperatorError( ErrorCode::InvalidInputData,
                                 "feed '" + feeds[f].name + "': timestamp '"
                                   + feeds[f].timestamps[t]
                                   + "' is not a valid ISO 8601 instant" );
        if ( t > 0 && !( previous < parsed ) )
          throw RSOperatorError( ErrorCode::InvalidInputData,
                                 "feed '" + feeds[f].name + "': timestamps are not strictly "
                                   "increasing ('" + feeds[f].timestamps[t - 1] + "' then '"
                                   + feeds[f].timestamps[t]
                                   + "') — order the frames by acquisition time; the engine "
                                     "never reorders a temporal series silently" );
        previous = parsed;
      }
    }
    // Quality masks must parallel the frames 1:1 (Platform 8.0 WP-D).
    if ( !feeds[f].qualityMasks.empty()
         && feeds[f].qualityMasks.size() != feeds[f].paths.size() )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feeds[f].name + "': " + std::to_string( feeds[f].qualityMasks.size() )
                               + " quality masks but " + std::to_string( feeds[f].paths.size() )
                               + " frames (quality masks must parallel the frames)" );

    // Band selection against the FIRST provided frame.
    const std::string &firstPath = feeds[f].paths.front();
    std::vector<int> bandList = feeds[f].bands;
    std::string feedCrs;     // display CRS of the first frame ("" = undeclared)
    std::string feedCrsRaw;  // RAW projection string (the comparison input)
    {
      GdalDatasetWrapper probe;
      if ( !probe.open( QString::fromStdString( firstPath ) ) )
        throw RSOperatorError( ErrorCode::GdalError, "failed to open input raster: " + firstPath );
      if ( probe.width() != rasterW || probe.height() != rasterH )
      {
        const std::array<double, 6> gt = probe.geoTransform();
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               gridMismatch( feeds[0].paths[0], rasterW, rasterH, primaryGt.data(),
                                             firstPath, probe.width(), probe.height(), gt.data() ) );
      }
      const std::array<double, 6> gt = probe.geoTransform();
      feedCrs = crsDisplayName( probe.projection() );
      feedCrsRaw = probe.projection().toStdString();
      if ( f > 0 )
      {
        if ( const std::string grid = gridMismatch( feeds[0].paths[0], rasterW, rasterH,
                                                    primaryGt.data(), firstPath, rasterW, rasterH,
                                                    gt.data() );
             !grid.empty() )
          throw RSOperatorError( ErrorCode::InvalidInputData, grid );
        // Platform 8.0: same geotransform NUMBERS under different CRS are
        // different grids — the CRS verdict is part of co-registration.
        if ( const std::string crs = crsMismatch( feeds[0].paths[0], primaryCrsRaw, firstPath,
                                                  feedCrsRaw, strictAlignment );
             !crs.empty() )
          throw RSOperatorError( ErrorCode::InvalidInputData, crs );
      }
      const int rasterBands = probe.bandCount();
      if ( rasterBands <= 0 )
        throw RSOperatorError( ErrorCode::InvalidInputData, "input raster is empty: " + firstPath );
      if ( bandList.empty() )
      {
        bandList.resize( rasterBands );
        for ( int i = 0; i < rasterBands; ++i )
          bandList[static_cast<std::size_t>( i )] = i + 1;
      }
      else
      {
        for ( int b : bandList )
          if ( b < 1 || b > rasterBands )
            throw RSOperatorError( ErrorCode::InvalidParameter,
                                   "feed '" + feeds[f].name + "': band "
                                     + std::to_string( b ) + " out of range (1.."
                                     + std::to_string( rasterBands ) + ")" );
      }
      // Dtype contract per feed: each input contract's declared dtype must
      // match the actual GDAL type of every band fed from that feed (same
      // semantics as the single-input engine's #632/#705 check).
      if ( !contract.dtype.empty() )
      {
        static const std::map<std::string, int> kAccepted = {
          { "float32", GDT_Float32 }, { "float64", GDT_Float64 },
          { "float16", GDT_Float32 }, { "uint16", GDT_UInt16 },
          { "int16", GDT_Int16 },     { "uint8", GDT_Byte },
          { "int32", GDT_Int32 },     { "uint32", GDT_UInt32 },
        };
        const auto accepted = kAccepted.find( contract.dtype );
        if ( accepted == kAccepted.end() )
          throw RSOperatorError( ErrorCode::InvalidInputData,
                                 "feed '" + feeds[f].name + "': manifest declares unsupported "
                                   "input dtype '" + contract.dtype + "'" );
        expectedFrameDtype = accepted->second;
        for ( int band : bandList )
        {
          if ( probe.bandDataType( band ) != accepted->second )
            throw RSOperatorError( ErrorCode::InvalidInputData,
                                   "feed '" + feeds[f].name + "': manifest requires input dtype '"
                                     + contract.dtype + "' but band " + std::to_string( band )
                                     + " has GDAL type "
                                     + std::to_string( probe.bandDataType( band ) )
                                     + " (convert the raster or update the manifest)" );
        }
      }
      if ( !contract.bandRoles.empty()
           && contract.bandRoles.size() != bandList.size() )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "feed '" + feeds[f].name + "': manifest declares "
                                 + std::to_string( contract.bandRoles.size() ) + " band roles but "
                                 + std::to_string( bandList.size() ) + " bands are fed" );
      // Platform 9.0 (M3): mean/std arity is checked against THIS feed's
      // EFFECTIVE preprocess and ITS fed channel count — a per-input override
      // with its own channel count validates alone, never against another
      // feed's band count.
      const bool feedMeanStd = feedPre.normalize == "mean_std";
      if ( feedMeanStd && !feedPre.mean.empty() && feedPre.mean.size() != bandList.size() )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "feed '" + feeds[f].name + "': preprocess.mean declares "
                                 + std::to_string( feedPre.mean.size() )
                                 + " channels but " + std::to_string( bandList.size() )
                                 + " bands are fed" );
      if ( feedMeanStd && !feedPre.stdv.empty() && feedPre.stdv.size() != bandList.size() )
        throw RSOperatorError( ErrorCode::InvalidParameter,
                               "feed '" + feeds[f].name + "': preprocess.std declares "
                                 + std::to_string( feedPre.stdv.size() )
                                 + " channels but " + std::to_string( bandList.size() )
                                 + " bands are fed" );
      // The multi-feed window geometry has ONE pad; a per-input pad would be
      // recorded in provenance but never applied.
      if ( feedPre.pad != pre.pad )
        throw RSOperatorError(
          ErrorCode::InvalidParameter,
          "feed '" + feeds[f].name + "': inputs[].preprocess.pad (" +
            std::to_string( feedPre.pad ) + ") differs from the global pad (" +
            std::to_string( pre.pad ) +
            "); the multi-feed window geometry supports one declared pad" );
    }
    reader.bands = bandList;
    // #1044 (defense in depth): bands × declaredFrames feeds `channels` —
    // the stacked window's index math. The declaredFrames ceiling above is
    // the primary guard; this 64-bit re-check keeps the multiply honest even
    // if a future change widens the frame bound, and refuses anything above
    // the int channel budget before the resize instead of truncating.
    const std::optional<std::int64_t> channels64 =
      checkedMul( static_cast<std::int64_t>( bandList.size() ),
                  static_cast<std::int64_t>( declaredFrames ) );
    if ( !channels64 || *channels64 > std::numeric_limits<int>::max() )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feeds[f].name + "': bands × temporal_length = "
                               + std::to_string( bandList.size() ) + "×"
                               + std::to_string( declaredFrames )
                               + " exceeds the fed channel budget — the stacked per-tile "
                                 "window would overflow its index math" );
    reader.channels = static_cast<int>( *channels64 );
    // The stacked window is wrapped as CV_32FC(channels): the 9-bit channel
    // field wraps above 512 (bands × temporal_length), so the Mat would
    // stride garbage and the blob packer would index past the split vector.
    if ( reader.channels > CV_CN_MAX )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "feed '" + feeds[f].name + "': bands × temporal_length = "
                               + std::to_string( bandList.size() ) + "×"
                               + std::to_string( declaredFrames ) + " = "
                               + std::to_string( reader.channels )
                               + " channels exceeds the cv::Mat channel limit ("
                               + std::to_string( CV_CN_MAX ) + ") — narrow the band "
                                 "selection or the temporal length" );

    // Open all provided frames.
    reader.frames.resize( declaredFrames );
    for ( std::size_t t = 0; t < feeds[f].paths.size(); ++t )
    {
      auto frame = std::make_unique<GdalDatasetWrapper>();
      if ( !frame->open( QString::fromStdString( feeds[f].paths[t] ) ) )
        throw RSOperatorError( ErrorCode::GdalError,
                               "failed to open input raster: " + feeds[f].paths[t] );
      // The dtype probe ran against the FIRST path only; every later frame
      // must carry the same band types or it is silently fed as valid data.
      if ( expectedFrameDtype != GDT_Unknown )
        for ( int band : bandList )
          if ( frame->bandDataType( band ) != expectedFrameDtype )
            throw RSOperatorError(
              ErrorCode::InvalidInputData,
              "feed '" + feeds[f].name + "': temporal frame '" + feeds[f].paths[t] +
                "' band " + std::to_string( band ) + " has GDAL type " +
                std::to_string( frame->bandDataType( band ) ) +
                " but the feed contract requires " +
                std::to_string( expectedFrameDtype ) );
      // EVERY frame must sit on the primary grid — a mismatched later frame
      // would silently feed shifted/NaN windows instead of failing loudly.
      if ( frame->width() != rasterW || frame->height() != rasterH
           || [ & ]() {
                const std::array<double, 6> gt = frame->geoTransform();
                for ( int i = 0; i < 6; ++i )
                  if ( std::abs( gt[i] - primaryGt[i] ) > 1e-6 )
                    return true;
                return false;
              }() )
      {
        const std::array<double, 6> gt = frame->geoTransform();
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               gridMismatch( feeds[0].paths[0], rasterW, rasterH,
                                             primaryGt.data(), feeds[f].paths[t],
                                             frame->width(), frame->height(), gt.data() ) );
      }
      // Every frame is also CRS-checked: a temporal series acquired in one
      // CRS must never leak a reprojected member whose numbers happen to fit.
      if ( const std::string crs = crsMismatch( feeds[0].paths[0], primaryCrsRaw,
                                                feeds[f].paths[t],
                                                frame->projection().toStdString(),
                                                strictAlignment );
           !crs.empty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, crs );
      reader.frames[t] = std::move( frame );
    }
    // Platform 8.0 WP-D: open quality masks and verify each against the
    // primary grid (a mask that does not sit on the fed grid would silently
    // invalidate the wrong pixels — worse than no mask).
    reader.qualityMasks.resize( feeds[f].qualityMasks.size() );
    for ( std::size_t t = 0; t < feeds[f].qualityMasks.size(); ++t )
    {
      auto mask = std::make_unique<GdalDatasetWrapper>();
      if ( !mask->open( QString::fromStdString( feeds[f].qualityMasks[t] ) ) )
        throw RSOperatorError( ErrorCode::GdalError,
                               "failed to open quality mask: " + feeds[f].qualityMasks[t] );
      if ( mask->width() != rasterW || mask->height() != rasterH )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "quality mask '" + feeds[f].qualityMasks[t] + "' is "
                                 + std::to_string( mask->width() ) + "x"
                                 + std::to_string( mask->height() ) + " but the primary grid is "
                                 + std::to_string( rasterW ) + "x" + std::to_string( rasterH )
                                 + " — align the mask through the geospatial seam first" );
      // Dimensions alone do not prove the mask sits on the fed pixels: a
      // shifted geotransform silently masks the wrong cells.
      if ( mask->hasGeoTransform() )
      {
        const auto maskGt = mask->geoTransform();
        for ( std::size_t g = 0; g < maskGt.size(); ++g )
          if ( std::abs( maskGt[g] - primaryGt[g] ) > 1e-6 )
            throw RSOperatorError(
              ErrorCode::InvalidInputData,
              "quality mask '" + feeds[f].qualityMasks[t] +
                "' geotransform differs from the primary grid — align the mask "
                "through the geospatial seam first" );
      }
      if ( const std::string crs =
             crsMismatch( feeds[0].paths[0], primaryCrsRaw, feeds[f].qualityMasks[t],
                          mask->projection().toStdString(), strictAlignment );
           !crs.empty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, crs );
      if ( mask->bandCount() < 1 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "quality mask '" + feeds[f].qualityMasks[t]
                                 + "' carries no bands" );
      reader.qualityMasks[t] = std::move( mask );
    }

    // Per-band NoData sentinels from the first frame.
    reader.sentinel.assign( bandList.size(), 0.0f );
    reader.hasSentinel.assign( bandList.size(), false );
    if ( reader.frames[0] )
    {
      for ( std::size_t i = 0; i < bandList.size(); ++i )
      {
        bool has = false;
        const double nd = reader.frames[0]->bandNoDataValue( bandList[i], &has );
        if ( has && std::isfinite( nd ) )
        {
          reader.sentinel[i] = static_cast<float>( nd );
          reader.hasSentinel[i] = true;
        }
      }
    }
    // Sentinels were read from frame 0 only: a later frame declaring a
    // different (or absent) NoData value would be treated as real data.
    for ( std::size_t t = 1; t < reader.frames.size(); ++t )
    {
      if ( !reader.frames[t] )
        continue;
      for ( std::size_t i = 0; i < bandList.size(); ++i )
      {
        bool has = false;
        const double nd = reader.frames[t]->bandNoDataValue( bandList[i], &has );
        const bool finite = has && std::isfinite( nd );
        if ( finite != reader.hasSentinel[i]
             || ( finite && static_cast<float>( nd ) != reader.sentinel[i] ) )
          throw RSOperatorError(
            ErrorCode::InvalidInputData,
            "feed '" + feeds[f].name + "': temporal frame '" + feeds[f].paths[t] +
              "' declares an inconsistent NoData sentinel for band " +
              std::to_string( bandList[i] ) +
              " (frames must share one sentinel per fed band)" );
      }
    }

    // Platform 8.0 grid provenance for payload + sidecar: recorded only
    // after every check above passed, so a presence here IS the verdict.
    GridProvenance grid;
    grid.name = contract.name.empty() ? "input" + std::to_string( f + 1 ) : contract.name;
    grid.path = firstPath;
    grid.preparedFrom = feeds[f].preparedFrom; // per-frame origins, verbatim
    grid.crs = ( f == 0 ) ? primaryCrs : feedCrs;
    grid.crsVerified = ( f == 0 ) ? !grid.crs.empty()
                                  : ( !grid.crs.empty() && !primaryCrs.empty() );
    grid.width = rasterW;
    grid.height = rasterH;
    grid.frames = static_cast<int>( feeds[f].paths.size() );
    // Platform 9.0 (M3): the effective preprocess summary — WHAT normalized
    // this feed and with which parameters (compact, deterministic).
    {
      std::string note = feedPre.normalize.empty() ? "none" : feedPre.normalize;
      if ( feedPre.scale != 1.0 )
        note += "×" + std::to_string( feedPre.scale );
      if ( feedPre.pad > 0 )
        note += "+pad" + std::to_string( feedPre.pad );
      grid.preprocessNote = note;
    }
    // Platform 9.0 (M3): identity fingerprint (structure + bounded content).
    if ( options.computeFeedFingerprints )
      grid.fingerprint = feedFingerprint( firstPath, bandList,
                                          options.fingerprintContentMaxBytes );
    stats.inputGrids.push_back( std::move( grid ) );
  }

  // Tile geometry: primary grid authority; fed channels for the batch budget
  // come from the PRIMARY feed (the others scale linearly and the admission
  // seam already accounted the session).
  const int tileSize = std::min( effectiveTileSize( m_model ), std::max( rasterW, rasterH ) );
  const int halo = std::max( 0, effectiveHalo( m_model ) );
  const int pad = std::max( 0, pre.pad );
  // Budget on the SUM of the feeds' stacked channels: a pending batch holds
  // ONE window PER FEED (batchByFeed below), so sizing on the largest feed
  // alone under-counted a two-feed batch by 2x and an N-feed batch by N.
  // With per-feed temporal lengths the sum (not the max) is also the honest
  // worst case — a dynamic-T feed can dwarf the primary (R30-T02 WP07).
  // R1-8: int64 accumulation — an absurd manifest declaring many
  // high-channel feeds must not wrap the sum (each feed's own window
  // allocation is separately checked); saturating keeps the budget honest.
  std::int64_t totalFeedChannels64 = 0;
  for ( const FeedReader &reader : readers )
    totalFeedChannels64 += reader.channels;
  const int totalFeedChannels = static_cast<int>(
    std::min<std::int64_t>( totalFeedChannels64, std::numeric_limits<int>::max() ) );
  int batchSize = effectiveBatchSize( m_model, ModelRuntimeRegistry::instance().hardware(),
                                      tileSize, totalFeedChannels );
  if ( options.batchSizeOverride > 0 )
    batchSize = std::min( batchSize, options.batchSizeOverride );
  batchSize = std::max( 1, batchSize );
  const int maxWin = static_cast<int>( checkedWindowSide( tileSize, halo, pad ) );

  // R30-T02 (WP08): checked count + streaming tiles (see the single-input
  // engine — no whole-raster CoreTile materialization).
  const int totalTiles = checkedTileCount( rasterW, rasterH, tileSize );
  // R1-1: the grid axes are derived in int64 too — the int add
  // (rasterW + tileSize - 1) overflows before the division on a giant
  // single-axis raster, exactly the shape checkedTileCount guards. Safe to
  // narrow: totalTiles <= INT_MAX already bounds gridX (gridY >= 1).
  const int gridX = static_cast<int>(
    ( static_cast<std::int64_t>( rasterW ) + tileSize - 1 ) / tileSize );
  const auto coreTileAt = [ rasterW, rasterH, tileSize, gridX ]( int index ) {
    const int x = ( index % gridX ) * tileSize;
    const int y = ( index / gridX ) * tileSize;
    return CoreTile{ x, y, std::min( tileSize, rasterW - x ), std::min( tileSize, rasterH - y ) };
  };
  const double minCoverage = std::clamp( m_model.tiling.minValidCoverage, 0.0, 1.0 );

  stats.tileSize = tileSize;
  stats.halo = halo;
  stats.batchSize = batchSize;
  stats.tilesPlanned = totalTiles;
  stats.outWidth = rasterW;
  stats.outHeight = rasterH;

  // Reused per-feed window buffers (fed size incl. halo; pad applied after
  // preprocessing so the zero pad cannot be normalized over).
  for ( auto &reader : readers )
  {
    const std::string feedName =
      reader.contract && !reader.contract->name.empty() ? reader.contract->name : std::string();
    // The reused raw-feed window is bands wide; the DOMINANT per-tile
    // buffer is the stacked one — winH*winW*channels with
    // channels = bands × declared frames — so the temporal axis must
    // participate in the same window budget (review P1: a catalog-legal
    // bands × 1024-frame contract previously reached a multi-GB
    // std::vector with no typed gate). Both are refused in 64-bit here,
    // before the tile loop runs.
    const std::size_t windowFloats =
      checkedWindowFloats( maxWin, static_cast<std::int64_t>( reader.bands.size() ), feedName );
    checkedWindowFloats( maxWin, reader.channels, feedName );
    reader.window.assign( windowFloats, 0.0f );
  }

  // Pending batch across ALL feeds.
  std::vector<std::vector<cv::Mat>> batchByFeed( feeds.size() );
  std::vector<cv::Mat> batchMasks;
  std::vector<std::pair<int, int>> batchFedSize;
  std::vector<CoreTile> batchCores;
  std::vector<int> batchValidPixels;
  std::vector<CoreTile> deferredNoData;

  std::unique_ptr<GdalStreamingOutput> writer;
  // R29-T01 (WP07): under feather blending the accumulator owns ALL output
  // writing for the probability stack (one slot per output band, heads in
  // order plus the uncertainty band).
  std::unique_ptr<FeatherAccumulator> accumulator;
  // R29-T01 (WP07): true when the CURRENT flushBatch already committed
  // blended rows (finalize/add/mark). The OOM ladder replays a failed batch
  // tile-by-tile — legal before any commit (the realistic OOM site is the
  // forward pass, which precedes every add), but a replay AFTER committed
  // rows would double-add contributions into already-finalized pixels. The
  // guard turns that rare path into a typed refusal instead of a silently
  // corrupted blend (the stitched path replays harmlessly — writeTile
  // overwrites).
  bool lastFlushCommittedBlend = false;
  QString stagePath;
  int done = 0;
  int skipped = 0;

  // Preprocess one RAW window in place: sentinel→NaN, non-finite→0,
  // normalize, clamp. Channel-aware exactly like the single-input engine;
  // Platform 9.0 (M3): the contract is the FEED's effective preprocess, so a
  // per-input override (e.g. SAR vs optical normalization) applies per feed.
  auto preprocessWindow = [&]( FeedReader &reader, std::vector<float> &buffer, int winW,
                               int winH ) {
    const ModelPreprocessContract &pre = reader.preprocess;
    const bool meanStd = pre.normalize == "mean_std";
    const bool hasClamp = !std::isnan( pre.clampMin ) || !std::isnan( pre.clampMax );
    const std::size_t bandCount = reader.bands.size();
    const std::size_t totalFloats = static_cast<std::size_t>( winH ) * winW * bandCount;
    for ( std::size_t i = 0; i < totalFloats; ++i )
    {
      const std::size_t b = i % bandCount;
      if ( reader.hasSentinel[b] && buffer[i] == reader.sentinel[b] )
        buffer[i] = std::numeric_limits<float>::quiet_NaN();
      if ( !std::isfinite( buffer[i] ) )
        buffer[i] = 0.0f; // nodata_policy "zero"
    }
    if ( meanStd || ( pre.normalize == "linear" && ( pre.scale != 1.0 || pre.offset != 0.0 ) ) )
    {
      const double *meanArr = meanStd && !pre.mean.empty() ? pre.mean.data() : nullptr;
      const double *stdArr = meanStd && !pre.stdv.empty() ? pre.stdv.data() : nullptr;
      for ( std::size_t i = 0; i < totalFloats; ++i )
      {
        const std::size_t c = i % bandCount;
        double v = buffer[i];
        if ( meanStd )
        {
          if ( meanArr )
            v -= meanArr[c];
          if ( stdArr )
            {
              if ( !( stdArr[c] > 0.0 ) || !std::isfinite( stdArr[c] ) )
                throw RSOperatorError( ErrorCode::InvalidParameter,
                                       "preprocess.std must be finite and > 0 for every fed channel" );
              v /= stdArr[c];
            }
        }
        v = v * pre.scale + pre.offset; // Platform 10.0: additive offset, after scale
        if ( hasClamp )
        {
          if ( !std::isnan( pre.clampMin ) && v < pre.clampMin )
            v = pre.clampMin;
          if ( !std::isnan( pre.clampMax ) && v > pre.clampMax )
            v = pre.clampMax;
        }
        buffer[i] = static_cast<float>( v );
      }
    }
    else if ( hasClamp )
    {
      for ( std::size_t i = 0; i < totalFloats; ++i )
      {
        double v = buffer[i];
        if ( !std::isnan( pre.clampMin ) && v < pre.clampMin )
          v = pre.clampMin;
        if ( !std::isnan( pre.clampMax ) && v > pre.clampMax )
          v = pre.clampMax;
        buffer[i] = static_cast<float>( v );
      }
    }
  };

  // R29-T01 (WP07): defined BEFORE flushBatch so the blended path can mark
  // deferred all-nodata cores MID-RUN — under blending the accumulator owns
  // every written pixel, and a deferred tile's invalid marks must land
  // BEFORE later valid tiles advance the sliding window past its rows
  // (the single-input R18-B ordering; without it, neighbor halos would
  // finalize fabricated predictions over NoData ground). @p flushCeiling
  // caps the window advance at the current batch's first tile top mid-run;
  // the end-of-run tail passes the raster height.
  auto flushDeferredNoDataMulti = [&]( int currentTileIndex, int flushCeiling ) {
    if ( !writer || deferredNoData.empty() )
      return;
    if ( accumulator )
    {
      // A deferred all-nodata tile contributes no sums; its pixels end as
      // NoData wherever no neighbor covered them (finish() normalizes).
      // Counter convention mirrors the single-input blended seam: no
      // done/skip adjustment (the accumulator owns the accounting).
      for ( const CoreTile &dt : deferredNoData )
      {
        accumulator->flushThrough( std::min( dt.y, flushCeiling ), *writer );
        cv::Mat allInvalid( dt.h, dt.w, CV_8UC1, cv::Scalar( 1 ) );
        accumulator->addInvalidMask( allInvalid, dt, halo );
      }
      deferredNoData.clear();
      return;
    }
    while ( !deferredNoData.empty() )
    {
      const CoreTile &bt = deferredNoData.front();
      cv::Mat nanTile( bt.h, bt.w, CV_32F, std::numeric_limits<float>::quiet_NaN() );
      for ( int band = 1; band <= stats.outBands; ++band )
      {
        const GdalBlockStream::Tile writeTile{ bt.x, bt.y, bt.w, bt.h, 0, bt.w, bt.h,
                                               currentTileIndex, totalTiles };
        if ( !writer->writeTile( band, writeTile, nanTile.ptr<float>() ) )
          throw RSOperatorError( ErrorCode::FileNotWritable, "failed to write NoData tile" );
      }
      // Same accounting convention as the single-input engine: a deferred
      // tile moves from "skipped" back to "done" once its NoData rows are on
      // disk, so tilesProcessed covers the whole raster.
      --skipped;
      ++done;
      deferredNoData.erase( deferredNoData.begin() );
    }
  };

  // One forward pass + stitch + write for the pending batch. The OOM ladder
  // and the atomic publish share the single-input semantics exactly.
  auto flushBatch = [&]( int currentTileIndex ) {
    lastFlushCommittedBlend = false;
    context.throwIfCancelled();

    // Build one blob per feed. Channel-fold feeds (temporalCollapse
    // "channels") carry (B, T·C, H, W); sequence feeds carry an explicit
    // time axis (B, T, C, H, W) — rank 5, layout NCTHW (Platform 8.0 WP-D).
    const int B = static_cast<int>( batchCores.size() );
    const int fedW = batchFedSize[0].first;
    const int fedH = batchFedSize[0].second;
    std::vector<NamedTensor> inputs( feeds.size() );
    for ( std::size_t f = 0; f < feeds.size(); ++f )
    {
      FeedReader &reader = readers[f];
      const bool sequenceCollapse = reader.contract->temporalCollapse == "sequence";
      const int C = sequenceCollapse ? static_cast<int>( reader.bands.size() ) : reader.channels;
      std::vector<cv::Mat> &mats = batchByFeed[f];
      if ( sequenceCollapse )
      {
        const int T = static_cast<int>( reader.frames.size() );
        const int dims[5] = { B, T, C, fedH, fedW };
        cv::Mat blob( 5, dims, CV_32F );
        blob.setTo( 0 );
        for ( int b = 0; b < B; ++b )
        {
          const cv::Mat &tileMat = mats[static_cast<std::size_t>( b )]; // HWC, T·C channels
          std::vector<cv::Mat> channels;
          cv::split( tileMat, channels );
          for ( int t = 0; t < T; ++t )
            for ( int c = 0; c < C; ++c )
            {
              const cv::Mat &ch = channels[static_cast<std::size_t>( t * C + c )];
              // cv::Mat::ptr has no 4-index overload for 5-D mats — the blob
              // is continuous, so address the (b,t,c) plane arithmetically.
              float *dst =
                reinterpret_cast<float *>( blob.data )
                + ( ( static_cast<std::size_t>( b ) * T + t ) * C + c )
                    * static_cast<std::size_t>( fedH ) * fedW;
              for ( int y = 0; y < fedH; ++y )
                std::memcpy( dst + static_cast<std::size_t>( y ) * fedW, ch.ptr<float>( y ),
                             static_cast<std::size_t>( fedW ) * sizeof( float ) );
            }
        }
        inputs[f] = NamedTensor{ reader.contract->name, TensorBlob::fromMat( blob ) };
        continue;
      }
      const int dims[4] = { B, C, fedH, fedW };
      cv::Mat blob( 4, dims, CV_32F );
      blob.setTo( 0 );
      for ( int b = 0; b < B; ++b )
      {
        const cv::Mat &tileMat = mats[static_cast<std::size_t>( b )]; // HWC, C channels
        std::vector<cv::Mat> channels;
        cv::split( tileMat, channels );
        for ( int c = 0; c < C; ++c )
        {
          const cv::Mat &ch = channels[static_cast<std::size_t>( c )];
          float *dst = blob.ptr<float>( b, c, 0 );
          for ( int y = 0; y < fedH; ++y )
            std::memcpy( dst + static_cast<std::size_t>( y ) * fedW, ch.ptr<float>( y ),
                         static_cast<std::size_t>( fedW ) * sizeof( float ) );
        }
      }
      inputs[f] = NamedTensor{ reader.contract->name, TensorBlob::fromMat( blob ) };
    }

    // One named forward for the whole batch (named bind; all heads).
    std::vector<NamedTensor> outputs;
    try
    {
      outputs = m_runtime->inferNamed( inputs, headNames.front().empty() ? std::vector<std::string>{} : headNames );
    }
    catch ( const RSOperatorError & )
    {
      throw;
    }
    catch ( const std::exception &e )
    {
      throw RSOperatorError( ErrorCode::ComputationError,
                             std::string( "multi-input forward pass failed: " ) + e.what() );
    }

    // Head outputs: named results first, then graph order for unnamed ones.
    std::vector<cv::Mat> headOutputs;
    std::vector<std::string> resolvedHeadNames;
    for ( auto &nt : outputs )
    {
      if ( nt.second.rank() != 4 )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "model output '" + nt.first + "' is rank "
                                 + std::to_string( nt.second.rank() )
                                 + " — the raster writer stitches rank-4 heads" );
      cv::Mat mat;
      try
      {
        mat = nt.second.toMat();
      }
      catch ( const std::exception &e )
      {
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               std::string( "model output '" ) + nt.first
                                 + "' cannot cross the raster stitcher: " + e.what() );
      }
      if ( const std::string typeError = outputTypeMismatch( mat.type(), nt.first ); !typeError.empty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, typeError );
      if ( mat.size[1] <= 0 )
        throw RSOperatorError( ErrorCode::ComputationError, "model output has no channels" );
      // The stitcher reshapes (B, C, H, W) with B = the batch it packed; a
      // graph exported with a fixed batch-1 output against batch_size > 1
      // must refuse HERE (typed), not inside cv::Mat::reshape as a raw
      // cv::Exception — the single-input engine checks the same contract.
      if ( mat.size[0] != B )
        throw RSOperatorError( ErrorCode::InvalidInputData,
                               "model output '" + nt.first + "' carries batch dimension "
                                 + std::to_string( mat.size[0] ) + " but the run packed "
                                 + std::to_string( B )
                                 + " tiles per forward — export the graph with a dynamic "
                                   "batch axis or lower tiling.batch_size" );
      if ( const std::string classesError = classesChannelMismatch( m_model, mat.size[1], nt.first );
           !classesError.empty() )
        throw RSOperatorError( ErrorCode::InvalidInputData, classesError );
      headOutputs.push_back( std::move( mat ) );
      resolvedHeadNames.push_back( nt.first );
    }
    if ( headOutputs.empty() )
      throw RSOperatorError( ErrorCode::ComputationError, "model produced no usable output" );
    if ( resolvedHeadNames.size() < headNames.size() && !headNames.front().empty() )
      throw RSOperatorError( ErrorCode::InvalidInputData,
                             "model produced " + std::to_string( resolvedHeadNames.size() )
                               + " heads but the manifest declares "
                               + std::to_string( headNames.size() ) );

    // Band layout: identical to run() — all heads in order + one uncertainty
    // band after the first head with >= 2 channels.
    const bool addUncertainty = !uncertainty.empty();
    int totalBands = 0;
    std::vector<int> headChannelList( headOutputs.size() );
    int uncertaintyHeadIndex = -1;
    for ( std::size_t h = 0; h < headOutputs.size(); ++h )
    {
      headChannelList[h] = headOutputs[h].size[1];
      totalBands += headChannelList[h];
      if ( addUncertainty && uncertaintyHeadIndex < 0 && headChannelList[h] >= 2 )
        uncertaintyHeadIndex = static_cast<int>( h );
    }
    const int uncertaintyBandOffset = uncertaintyHeadIndex >= 0 ? totalBands : -1;
    // R20-02: same refusal as the single-input lane — a declared
    // output.uncertainty with no >= 2-channel head must fail loudly, not
    // publish without the declared band.
    if ( addUncertainty && uncertaintyHeadIndex < 0 )
      throw RSOperatorError(
        ErrorCode::InvalidParameter,
        "output.uncertainty '" + uncertainty
          + "' is declared but no model head has >= 2 channels — entropy/margin "
            "need a per-class distribution; fix the manifest or drop the "
            "uncertainty declaration" );
    if ( uncertaintyHeadIndex >= 0 )
      ++totalBands;

    if ( !writer )
    {
      const QFileInfo outFi( QString::fromStdString( outputPath ) );
      QDir().mkpath( outFi.absolutePath() );
      // R24-B: unique per attempt — see the single-input lane's note; the
      // staged-write window is not covered by the swap-time fence.
      sweepStaleStagePaths( QString::fromStdString( outputPath ) );
      stagePath = uniqueStagePath( QString::fromStdString( outputPath ) );
      writer = std::make_unique<GdalStreamingOutput>( stagePath, rasterW, rasterH, totalBands,
                                                      /*GDT_Float32*/ 6,
                                                      primary.geoTransform(), primary.projection() );
      if ( !writer->isOpen() )
        throw RSOperatorError( ErrorCode::FileNotWritable,
                               "failed to create output raster: " + outputPath );
      writer->setNoDataValue( std::numeric_limits<float>::quiet_NaN() );
      stats.outBands = totalBands;
      stats.headChannels = headChannelList;
      if ( uncertaintyHeadIndex >= 0 )
        stats.headChannels[static_cast<std::size_t>( uncertaintyHeadIndex )] += 1;
      QString layout;
      for ( std::size_t h = 0; h < resolvedHeadNames.size(); ++h )
      {
        if ( h )
          layout += QLatin1Char( ',' );
        const QString name = resolvedHeadNames[h].empty() ? QStringLiteral( "default" )
                                                          : QString::fromStdString( resolvedHeadNames[h] );
        layout += QString( "%1:%2" ).arg( name ).arg( headChannelList[h] );
      }
      if ( uncertaintyHeadIndex >= 0 )
        layout += QString( ",uncertainty:%1" ).arg( QString::fromStdString( uncertainty ) );
      writer->setMetadataItem( QStringLiteral( "SICNU_OUTPUT_HEADS" ), layout );
      // R29-T01 (WP07): the multi-input lane writes the probability stack
      // only, so the accumulator runs in Probability mode with one slot per
      // output band (slot s ↔ written band s+1, including the uncertainty
      // band). The blended Mask threshold default mirrors the single-input
      // seam (undeclared mask_threshold means 0.5, never the -1 sentinel).
      if ( blend == TileBlend::Feather )
      {
        const float blendedMaskThreshold =
          m_model.postprocess.maskThreshold >= 0.0
            ? static_cast<float>( m_model.postprocess.maskThreshold ) : 0.5f;
        accumulator = std::make_unique<FeatherAccumulator>(
          rasterW, rasterH, totalBands, tileSize, halo, RasterOutputMode::Probability,
          blendedMaskThreshold, m_model.postprocess.classMapping,
          std::numeric_limits<float>::quiet_NaN() );
      }
    }
    else if ( totalBands != stats.outBands )
    {
      throw RSOperatorError( ErrorCode::ComputationError,
                             "model output channel count changed mid-run (" +
                               std::to_string( stats.outBands ) + " → " + std::to_string( totalBands )
                               + ")" );
    }

    // R29-T01 (WP07): under blending, deferred all-nodata cores from earlier
    // batches must be marked BEFORE this batch's tiles advance the window
    // (single-input seam ordering). The stitched path keeps its historical
    // end-of-run flush — its tile writes are order-independent.
    if ( accumulator )
      flushDeferredNoDataMulti( currentTileIndex,
                                std::max( 0, batchCores.front().y - halo ) );

    // Stitch: per head, per tile, per channel — the same crop/resize/restore
    // math as the single-input engine (grid-preserving ⇒ crop halo+pad).
    // R32-T02 (WP01, #2086): TILE-OUTER / HEAD-INNER — the multi-input twin
    // of run()'s fix. The head-outer order advanced the sliding window per
    // (head, tile); a batch crossing tile rows finalized rows on head 0 that
    // heads 1..H-1 still had to blend (CV_Assert crash, NaN bands, dropped
    // invalid marks). Tile-outer flushes once per tile and blends that
    // tile's full head set in one window position; the core validity mark
    // is recorded once per tile.
    std::vector<int> headBandOffsets( headOutputs.size(), 0 );
    for ( std::size_t h = 1; h < headOutputs.size(); ++h )
      headBandOffsets[h] = headBandOffsets[h - 1] + headOutputs[h - 1].size[1];
    for ( int bi = 0; bi < B; ++bi )
    {
      const CoreTile &bt = batchCores[static_cast<std::size_t>( bi )];
      const int tileFedW = batchFedSize[static_cast<std::size_t>( bi )].first;
      const int tileFedH = batchFedSize[static_cast<std::size_t>( bi )].second;
      // R29-T01 (WP07): under blending the accumulator owns every written
      // pixel. Rows strictly above this tile's window top are final
      // (row-major tiles, every head of this tile lands below) — finalize
      // them; then record the tile's OWN core validity verdict (NoData wins
      // over neighbor halo predictions — the single-input A4 contract).
      if ( accumulator )
      {
        accumulator->flushThrough( std::max( 0, bt.y - halo ), *writer );
        accumulator->addInvalidMask( batchMasks[static_cast<std::size_t>( bi )], bt, halo );
        lastFlushCommittedBlend = true;
      }
      for ( std::size_t h = 0; h < headOutputs.size(); ++h )
      {
        const int bandOffset = headBandOffsets[h];
        const cv::Mat &output = headOutputs[h];
        const int outChannels = output.size[1];
        const int outH = output.size[2];
        const int outW = output.size[3];
        const bool isUncertaintyHead = ( uncertaintyHeadIndex == static_cast<int>( h ) );
        // resolvedHeadNames is sized to headOutputs (the runtime's ACTUAL
        // outputs); headNames is the manifest's request and may be shorter
        // (a manifest that declares no tensor_names asks for every graph
        // output) — indexing it here read out of bounds (review R2-F02).
        const std::string &resolvedHeadName = resolvedHeadNames[h];
        const bool thresholdableHead =
          headRoleIsThresholdable( m_model.output.heads, resolvedHeadName );
        const cv::Mat flat =
          output.reshape( 1, std::vector<int>{ B * outChannels, outH * outW } );
        // Blending REQUIRES grid-preserving heads (out == fed): the
        // accumulator averages the FULL window prediction, so a
        // strided/resized head has no blend geometry — a typed refusal,
        // never silent mixing (per-tile verdict, exactly like run()).
        const bool blendThisTile = accumulator && outW == tileFedW && outH == tileFedH;
        if ( accumulator && !blendThisTile )
          throw RSOperatorError(
            ErrorCode::InvalidParameter,
            "tiling.blend=feather requires grid-preserving heads: head '" + resolvedHeadName
              + "' produced " + std::to_string( outW ) + "x" + std::to_string( outH )
              + " against a " + std::to_string( tileFedW ) + "x" + std::to_string( tileFedH )
              + " fed window (strided export) — drop the blend contract or use a "
                "grid-preserving export" );
        std::vector<cv::Mat> headPlanes;
        if ( isUncertaintyHead )
          headPlanes.reserve( static_cast<std::size_t>( outChannels ) );
        for ( int c = 0; c < outChannels; ++c )
        {
          cv::Mat plane = flat.row( bi * outChannels + c ).reshape( 1, outH ).clone();
          // Under blending the FULL window prediction (core + halo — exactly
          // what the model saw) is what the accumulator averages, so the
          // crop/resize mapping is skipped and the plane stays fed-size.
          if ( !blendThisTile )
          {
            if ( outW == tileFedW && outH == tileFedH )
            {
              // Grid-preserving: crop halo+pad border away.
              const int margin = halo + pad;
              if ( margin > 0 )
                plane = plane( cv::Range( margin, margin + bt.h ), cv::Range( margin, margin + bt.w ) ).clone();
            }
            else
            {
              // Strided/interpolating head (out != fed): the output still
              // covers the fed window, and the core starts halo+pad pixels in
              // — crop the core rect through the window→output scale BEFORE
              // resampling (a straight window→core resize shifts every pixel
              // by margin·(core/fed) and leaks halo-only context into the
              // product; the single-input engine maps the same way). Honor the
              // declared interpolation, like every other output resample.
              const int outInterp =
                pre.interpolation == "nearest" ? cv::INTER_NEAREST : cv::INTER_LINEAR;
              const double sxF = static_cast<double>( outW ) / std::max( 1, tileFedW );
              const double syF = static_cast<double>( outH ) / std::max( 1, tileFedH );
              const int margin = halo + pad;
              int cx = static_cast<int>( std::lround( margin * sxF ) );
              int cy = static_cast<int>( std::lround( margin * syF ) );
              int cw = std::max( 1, static_cast<int>( std::lround( bt.w * sxF ) ) );
              int ch = std::max( 1, static_cast<int>( std::lround( bt.h * syF ) ) );
              cx = std::clamp( cx, 0, std::max( 0, outW - 1 ) );
              cy = std::clamp( cy, 0, std::max( 0, outH - 1 ) );
              cw = std::min( cw, outW - cx );
              ch = std::min( ch, outH - cy );
              plane = plane( cv::Range( cy, cy + ch ), cv::Range( cx, cx + cw ) ).clone();
              if ( plane.cols != bt.w || plane.rows != bt.h )
                cv::resize( plane, plane, cv::Size( bt.w, bt.h ), 0, 0, outInterp );
            }
            // The writer consumes a CONTIGUOUS bt.w × bt.h buffer: with uniform
            // fed windows the core sits at the window origin, so an uncropped
            // plane is still fed-sized — materialize the exact core rect.
            if ( plane.cols != bt.w || plane.rows != bt.h )
              plane = plane( cv::Range( 0, bt.h ), cv::Range( 0, bt.w ) ).clone();
          }
          if ( isUncertaintyHead )
            headPlanes.push_back( plane );
          // R29-T01 (WP09): same non-finite probability counter as the
          // single-input lane — before the threshold/NoData restore. The
          // plane is window-sized under blending, core-sized when stitched;
          // the counter measures the MODEL's output health either way.
          for ( int row = 0; row < plane.rows; ++row )
          {
            const float *rowPtr = plane.ptr<float>( row );
            for ( int col = 0; col < plane.cols; ++col )
              if ( !std::isfinite( rowPtr[col] ) )
                ++stats.nonFiniteOutputPixels;
          }
          if ( thresholdableHead && m_model.postprocess.maskThreshold >= 0.0 )
          {
            const float thr = static_cast<float>( m_model.postprocess.maskThreshold );
            cv::Mat mask = plane >= thr;
            cv::Mat thresholded;
            mask.convertTo( thresholded, CV_32F, 1.0 / 255.0 );
            plane = thresholded;
          }
          // Restore NoData where every feed's every band was invalid. Under
          // blending the plane is the FED window: the core sits halo px in
          // (pad is refused with feather above, so the offset is exactly the
          // halo).
          const cv::Mat &tileMask = batchMasks[static_cast<std::size_t>( bi )];
          const int coreOffset = blendThisTile ? halo : 0;
          for ( int row = 0; row < bt.h; ++row )
          {
            const uchar *maskRow = tileMask.ptr<uchar>( row );
            float *outRow = plane.ptr<float>( row + coreOffset );
            for ( int col = 0; col < bt.w; ++col )
              if ( maskRow[col] )
                outRow[col + coreOffset] = std::numeric_limits<float>::quiet_NaN();
          }
          if ( blendThisTile )
          {
            accumulator->add( bandOffset + c, plane, bt, halo, tileFedW, tileFedH );
          }
          else
          {
            const GdalBlockStream::Tile writeTile{ bt.x, bt.y, bt.w, bt.h, 0, bt.w, bt.h,
                                                   currentTileIndex, totalTiles };
            if ( !writer->writeTile( bandOffset + c + 1, writeTile, plane.ptr<float>() ) )
              throw RSOperatorError( ErrorCode::FileNotWritable,
                                     "failed to write output tile at (" + std::to_string( bt.x )
                                       + ", " + std::to_string( bt.y ) + ")" );
          }
        }
        if ( isUncertaintyHead && uncertaintyBandOffset >= 0 )
        {
          // Uncertainty is computed per pixel over this tile's planes —
          // window-size planes under blending, so the band blends exactly
          // like every other output band (the single-input contract).
          std::string headConfidence;
          for ( const ModelHeadContract &contractHead : m_model.output.heads )
            if ( contractHead.name == resolvedHeadNames[h] )
            {
              headConfidence = contractHead.confidence;
              break;
            }
          if ( headConfidence.empty() && h < m_model.output.heads.size() )
            headConfidence = m_model.output.heads[h].confidence;
          cv::Mat unc = headUncertainty( headPlanes, uncertainty,
                                         headConfidence != "logit" );
          // R20-02: same NoData restore as the class planes — entropy/margin
          // fold all-NaN planes to 0.0 = MAXIMUM confidence otherwise,
          // contradicting the NaN the class bands carry for those pixels.
          {
            const cv::Mat &tileMask = batchMasks[bi];
            const int coreOffset = blendThisTile ? halo : 0;
            for ( int row = 0; row < bt.h; ++row )
            {
              const uchar *maskRow = tileMask.ptr<uchar>( row );
              float *uncRow = unc.ptr<float>( row + coreOffset );
              for ( int col = 0; col < bt.w; ++col )
              {
                if ( maskRow[col] )
                  uncRow[col + coreOffset] = std::numeric_limits<float>::quiet_NaN();
              }
            }
          }
          if ( blendThisTile )
          {
            accumulator->add( uncertaintyBandOffset, unc, bt, halo, tileFedW, tileFedH );
          }
          else
          {
            const GdalBlockStream::Tile writeTile{ bt.x, bt.y, bt.w, bt.h, 0, bt.w, bt.h,
                                                   currentTileIndex, totalTiles };
            if ( !writer->writeTile( uncertaintyBandOffset + 1, writeTile, unc.ptr<float>() ) )
              throw RSOperatorError( ErrorCode::FileNotWritable, "failed to write uncertainty tile" );
          }
        }
      }
    }
    done += B;
    for ( auto &mats : batchByFeed )
      mats.clear();
    batchMasks.clear();
    batchFedSize.clear();
    batchCores.clear();
    batchValidPixels.clear();
    context.reportProgress( static_cast<double>( done + skipped ) / static_cast<double>( totalTiles ),
                            "Tiled multi-input inference: " + std::to_string( done + skipped ) + "/"
                              + std::to_string( totalTiles ) );
  };

  try
  {
    for ( int tileIndex = 0; tileIndex < totalTiles; ++tileIndex )
    {
      context.throwIfCancelled();
      const CoreTile t = coreTileAt( tileIndex );
      const int winX = t.x - halo;
      const int winY = t.y - halo;
      // Uniform fed window: EVERY tile reads the full tileSize window with
      // the core at [halo, halo+core). Edge tiles extend past the raster and
      // are NaN/zero-filled by the read — fed sizes stay constant so a
      // batch can never mix geometries (the single-input engine refuses
      // mixed batches; here the geometry makes mixed batches unreachable).
      const int winW = tileSize + 2 * halo;
      const int winH = tileSize + 2 * halo;

      // Per-feed window reads for this tile. A core pixel is VALID when any
      // feed sees a finite value in any channel — NoData is only what nothing
      // sees. The mask is rebuilt from the prepared tile mats so the
      // halo/pad layout has a single source of truth.
      cv::Mat invalidMask( t.h, t.w, CV_8UC1, cv::Scalar( 1 ) );
      int validPixels = 0;
      std::vector<cv::Mat> tileMats( feeds.size() );
      for ( std::size_t f = 0; f < feeds.size(); ++f )
      {
        FeedReader &reader = readers[f];
        const int bandCount = static_cast<int>( reader.bands.size() );
        const std::size_t declaredFrames = reader.frames.size();
        // Stacked HWC buffer: (frames × bands) channels, zeros for missing
        // frames (missing_timestep=zero) and preprocessed data otherwise.
        std::vector<float> stacked( static_cast<std::size_t>( winH ) * winW * reader.channels, 0.0f );
        for ( std::size_t frame = 0; frame < declaredFrames; ++frame )
        {
          GdalDatasetWrapper *ds = reader.frames[frame].get();
          if ( !ds )
            continue; // missing frame stays zero-filled
          if ( !readBipWindow( *ds, reader.bands, winX, winY, winW, winH, reader.window.data() ) )
            throw RSOperatorError( ErrorCode::GdalError,
                                   "failed to read tile window at (" + std::to_string( t.x ) + ", "
                                     + std::to_string( t.y ) + ") of feed '" + reader.contract->name
                                     + "'" );
          // Platform 8.0 WP-D quality mask: a 0 marks the pixel invalid for
          // THIS frame. Invalid pixels become NaN — exactly the NoData
          // convention — so they are excluded from the valid-coverage gate
          // AND zeroed for the forward by the shared preprocess path. The
          // pass covers the whole window (halo included) so context pixels
          // follow the same rule as core pixels.
          if ( frame < reader.qualityMasks.size() && reader.qualityMasks[frame] )
          {
            if ( reader.qualityWindow.size()
                 != static_cast<std::size_t>( winH ) * winW )
              reader.qualityWindow.assign( static_cast<std::size_t>( winH ) * winW, 1.0f );
            const std::vector<int> qualityBand{ 1 };
            if ( !readBipWindow( *reader.qualityMasks[frame], qualityBand, winX, winY, winW,
                                 winH, reader.qualityWindow.data() ) )
              throw RSOperatorError( ErrorCode::GdalError,
                                     "failed to read quality mask window at ("
                                       + std::to_string( t.x ) + ", " + std::to_string( t.y )
                                       + ") of feed '" + reader.contract->name + "'" );
            const std::size_t bandCountQ = reader.bands.size();
            float *windowData = reader.window.data();
            for ( int i = 0; i < winH * winW; ++i )
            {
              if ( reader.qualityWindow[static_cast<std::size_t>( i )] == 0.0f )
              {
                float *px = windowData + static_cast<std::size_t>( i ) * bandCountQ;
                for ( std::size_t c = 0; c < bandCountQ; ++c )
                  px[c] = std::numeric_limits<float>::quiet_NaN();
              }
            }
          }
          // Validity from the RAW window BEFORE preprocessing zero-fills it:
          // a core pixel is valid when any band of any frame of any feed sees
          // a finite non-sentinel value (NoData is only what nothing sees).
          {
            const std::size_t windowStride = static_cast<std::size_t>( winW ) * bandCount;
            for ( int row = 0; row < t.h; ++row )
            {
              const float *winRow = reader.window.data()
                                      + static_cast<std::size_t>( row + halo ) * windowStride
                                      + static_cast<std::size_t>( halo ) * bandCount;
              uchar *maskRow = invalidMask.ptr<uchar>( row );
              for ( int col = 0; col < t.w; ++col )
              {
                if ( !maskRow[col] )
                  continue;
                const float *px = winRow + static_cast<std::size_t>( col ) * bandCount;
                for ( int c = 0; c < bandCount; ++c )
                {
                  const float v = px[c];
                  if ( std::isfinite( v ) && !( reader.hasSentinel[static_cast<std::size_t>( c )]
                                                && v == reader.sentinel[static_cast<std::size_t>( c )] ) )
                  {
                    maskRow[col] = 0;
                    break;
                  }
                }
              }
            }
          }
          preprocessWindow( reader, reader.window, winW, winH );
          const std::size_t frameBase = frame * static_cast<std::size_t>( bandCount );
          for ( int row = 0; row < winH; ++row )
          {
            for ( int col = 0; col < winW; ++col )
            {
              for ( int c = 0; c < bandCount; ++c )
              {
                stacked[( static_cast<std::size_t>( row ) * winW + col ) * reader.channels
                        + frameBase + static_cast<std::size_t>( c )] =
                  reader.window[( static_cast<std::size_t>( row ) * winW + col ) * bandCount
                                 + static_cast<std::size_t>( c )];
              }
            }
          }
        }
        // Symmetric zero pad AFTER preprocessing (so the pad cannot be
        // normalized over): the fed window grows by pad on every side.
        cv::Mat stackedHwc( winH, winW, CV_32FC( reader.channels ), stacked.data() );
        cv::Mat fedMat = stackedHwc.clone();
        if ( pad > 0 )
        {
          cv::Mat padded( winH + 2 * pad, winW + 2 * pad, CV_32FC( reader.channels ),
                          cv::Scalar( 0.0 ) );
          stackedHwc.copyTo( padded( cv::Rect( pad, pad, winW, winH ) ) );
          fedMat = padded;
        }
        tileMats[f] = std::move( fedMat );
      }
      // Aggregate valid count for the coverage gate / all-nodata skip.
      for ( int row = 0; row < t.h; ++row )
      {
        const uchar *maskRow = invalidMask.ptr<uchar>( row );
        for ( int col = 0; col < t.w; ++col )
          if ( !maskRow[col] )
            ++validPixels;
      }

      // Per-tile coverage gate + all-nodata skip (Platform 7.0 / #705):
      // decided per TILE (a batch-level verdict would write valid output
      // tiles as NoData). Skipped tiles become NoData rows — never a
      // resolution change, never a model change.
      const double coverage =
        static_cast<double>( validPixels ) / static_cast<double>( std::max( 1, t.w * t.h ) );
      if ( validPixels == 0 || ( minCoverage > 0.0 && coverage < minCoverage ) )
      {
        // R32-T02 (#2086 family, R2 review Finding 2): flush the pending
        // batch BEFORE the deferral — same fix as the single-input lane.
        // Without it the next valid tile completes a batch STRADDLING the
        // deferred tile rows and the stitch's one-window-per-call flush can
        // never catch up across the skipped rows (CV_Assert crash, dropped
        // invalid marks).
        if ( !batchCores.empty() )
          flushBatch( tileIndex - 1 );
        deferredNoData.push_back( t );
        ++skipped;
        ++stats.tilesSkippedNoData;
        context.reportProgress(
          static_cast<double>( done + skipped ) / static_cast<double>( totalTiles ),
          "Tiled multi-input inference: " + std::to_string( done + skipped ) + "/"
            + std::to_string( totalTiles ) );
        continue;
      }

      for ( std::size_t f = 0; f < feeds.size(); ++f )
        batchByFeed[f].push_back( tileMats[f] );
      batchCores.push_back( t );
      batchMasks.push_back( invalidMask.clone() );
      batchFedSize.emplace_back( winW + 2 * pad, winH + 2 * pad );
      batchValidPixels.push_back( validPixels );

      const bool batchFull =
        static_cast<int>( batchCores.size() ) >= batchSize || tileIndex == totalTiles - 1;
      if ( !batchFull )
        continue;

      // OOM ladder: identical semantics — halve to serial, never shrink
      // tiles, never change the model.
      try
      {
        flushBatch( tileIndex );
      }
      catch ( const RSOperatorError &e )
      {
        if ( classifyInferenceError( e.what() ) != InferenceFailureKind::OutOfMemory )
          throw;
        // R29-T01 (WP07): a replay after committed blended rows would
        // double-add contributions into already-finalized pixels — the
        // stitched path replays harmlessly (writeTile overwrites), the
        // blended accumulator cannot. Fail closed instead of corrupting.
        if ( lastFlushCommittedBlend )
          throw RSOperatorError(
            ErrorCode::ComputationError,
            std::string( "inference ran out of memory after the blended output had already "
                         "committed rows — the batch ladder cannot replay a partially blended "
                         "run (re-running the request produces a fresh product). Original "
                         "error: " )
              + e.what() );
        if ( batchCores.size() <= 1 )
          throw RSOperatorError(
            ErrorCode::ComputationError,
            std::string( "inference ran out of memory even at batch=1 (tile " )
              + std::to_string( tileSize )
              + " px): free memory or use a smaller model - the engine never alters spatial "
                "resolution or model semantics to fit memory. Original error: "
              + e.what() );
        ++stats.batchReductions;
        const std::vector<std::vector<cv::Mat>> pending = std::move( batchByFeed );
        const std::vector<cv::Mat> pendingMasks = std::move( batchMasks );
        const std::vector<std::pair<int, int>> pendingFed = std::move( batchFedSize );
        const std::vector<CoreTile> pendingCores = std::move( batchCores );
        const std::vector<int> pendingValid = std::move( batchValidPixels );
        batchByFeed.assign( feeds.size(), {} );
        batchMasks.clear();
        batchFedSize.clear();
        batchCores.clear();
        batchValidPixels.clear();
        for ( std::size_t i = 0; i < pendingCores.size(); ++i )
        {
          for ( std::size_t f = 0; f < feeds.size(); ++f )
            batchByFeed[f].assign( 1, pending[f][i] );
          batchMasks.assign( 1, pendingMasks[i] );
          batchFedSize.assign( 1, pendingFed[i] );
          batchCores.assign( 1, pendingCores[i] );
          batchValidPixels.assign( 1, pendingValid[i] );
          try
          {
            flushBatch( tileIndex );
          }
          catch ( const RSOperatorError &inner )
          {
            if ( classifyInferenceError( inner.what() ) == InferenceFailureKind::OutOfMemory )
            {
              // R29-T01 (WP07): same committed-blend guard as the outer
              // ladder — name the actual condition when rows were already
              // committed (the batch=1 ladder itself did not fail).
              if ( lastFlushCommittedBlend )
                throw RSOperatorError(
                  ErrorCode::ComputationError,
                  "inference ran out of memory after the blended output had already "
                  "committed rows — the batch ladder cannot replay a partially blended "
                  "run (re-running the request produces a fresh product). Original "
                  "error: " + std::string( inner.what() ) );
              throw RSOperatorError(
                ErrorCode::ComputationError,
                "inference ran out of memory even at batch=1 (tile " + std::to_string( tileSize )
                  + " px): free memory or use a smaller model — the engine never alters spatial "
                    "resolution or model semantics to fit memory. Original error: "
                  + inner.what() );
            }
            throw;
          }
        }
      }
      context.reportProgress( static_cast<double>( done + skipped ) / static_cast<double>( totalTiles ),
                              "Tiled multi-input inference: " + std::to_string( done + skipped )
                                + "/" + std::to_string( totalTiles ) );
    }

    // R24-B (adversarial review, P1): a VALID tail batch could sit pending
    // — trailing all-NoData tiles `continue` past the batch-full check, and
    // this lane had no post-loop flush at all. Mirror the single-input fix.
    if ( !batchCores.empty() )
      flushBatch( totalTiles - 1 );

    if ( !deferredNoData.empty() && !writer )
    {
      // Whole-raster NoData: one zero probe establishes the output shape.
      const CoreTile probeTile = deferredNoData.front();
      deferredNoData.erase( deferredNoData.begin() );
      // Same skip-accounting rollback as the single-input lane: the probe
      // forwards this tile, so it must not stay counted as skipped.
      --skipped;
      --stats.tilesSkippedNoData;
      const int probeFedW = probeTile.w + 2 * halo + 2 * pad;
      const int probeFedH = probeTile.h + 2 * halo + 2 * pad;
      for ( std::size_t f = 0; f < feeds.size(); ++f )
        batchByFeed[f].push_back(
          cv::Mat( probeFedH, probeFedW, CV_32FC( readers[f].channels ), cv::Scalar( 0.0 ) ) );
      batchMasks.push_back( cv::Mat( probeTile.h, probeTile.w, CV_8UC1, cv::Scalar( 1 ) ) );
      batchFedSize.emplace_back( probeFedW, probeFedH );
      batchCores.push_back( probeTile );
      batchValidPixels.push_back( 0 );
      flushBatch( totalTiles - 1 );
    }
    flushDeferredNoDataMulti( totalTiles - 1, rasterH );
    // R29-T01 (WP07): blended rows finalize here — everything the sliding
    // window still holds (the single-input seam's finish contract).
    if ( accumulator )
      accumulator->finish( *writer );
  }
  catch ( ... )
  {
    // R30-T02 (WP05): see the single-input engine — a bridge-terminated
    // forward reports as Cancelled, with the staged output removed below.
    if ( context.isCancelled() )
    {
      if ( writer )
        writer->removeOutput();
      throw RSOperatorError( ErrorCode::Cancelled,
                             "inference cancelled during the forward pass" );
    }
    if ( writer )
      writer->removeOutput();
    throw;
  }

  QString writeError;
  if ( !writer || !writer->closeWithError( &writeError ) )
  {
    if ( writer )
      writer->removeOutput();
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "failed to finalize output raster: " + writeError.toStdString() );
  }
  const QString finalPath = QString::fromStdString( outputPath );
  // Same publish contract as the single-input site (ProductPublishGuard:
  // crash-orphan adoption, park-then-swap with rollback, sidecar parked with
  // the old product — see the single-input publish for the rationale).
  {
    ProductPublishGuard publishGuard( finalPath, QStringLiteral( ".prev~" ),
                                      "raster_multi.publish_park", stagePath );
    publishGuard.publishStaged( stagePath, "raster_multi.publish_swap",
                                "failed to publish output raster to: " + outputPath );
    stats.tilesProcessed = done; // counters finalized BEFORE the document build
    const Json::Value prov = buildProvenanceDocument( m_model, m_runtime, stats,
                                                      "multi_input_probability_stack", contract );
    std::string provError;
    if ( !publishProvenanceSidecar( finalPath, prov, "raster_multi.publish_sidecar", &provError ) )
      throw RSOperatorError( ErrorCode::FileNotWritable, provError );
    publishGuard.disarm();
  }

  context.reportProgressForced( 1.0, "Tiled multi-input inference complete" );
  stats.tilesProcessed = done;
  stats.eoPreflight = m_lastEoPreflight;
  return stats;
}


int TileInferenceEngine::declaredOutputChannels( const ModelInfo &model )
{
  // Same accounting as RsInferenceOperator::estimateExecution (#689): the
  // declared head channels a batched sample stages alongside its input blob.
  std::size_t channels = 0;
  if ( !model.output.classes.empty() )
    channels += model.output.classes.size()
                * std::max<std::size_t>( 1, model.output.tensorNames.size() );
  else if ( !model.output.tensorNames.empty() )
    channels = model.output.tensorNames.size();
  if ( model.output.uncertainty == "entropy" || model.output.uncertainty == "margin" )
    channels += 1;
  if ( channels == 0 || channels > static_cast<std::size_t>( std::numeric_limits<int>::max() ) )
    return 0; // nothing declared (or absurd): callers keep the disclosed bundle
  return static_cast<int>( channels );
}

int TileInferenceEngine::effectiveBatchSize( const ModelInfo &model,
                                             const ModelHardwareCapabilities &hw,
                                             int tilePx, int fedChannels )
{
  // Manifest request first; the budget can only lower it.
  //
  // R15-C C11 (F12, documented limitation): the ceiling is the ENV/per-device
  // VRAM budget (SICNU_MODEL_VRAM_MB), never the live ledger occupancy
  // (ModelRuntimeRegistry::vramLedger().freeMb(resolved device)). Two
  // concurrent tiled inferences on one card therefore each size their batch
  // for the full budget and can collectively over-commit — deliberately, so
  // the OOM ladder (batch→tile-by-tile, never a resolution change) stays the
  // single degradation authority instead of two engines bargaining over the
  // ledger mid-run. Callers that need ledger-aware sizing must resolve the
  // device first and pass a narrowed budget.
  int batch = std::max( 1, model.tiling.batchSize );
  const int tile = std::max( kMinTileSize, tilePx );
  const int halo = std::max( 0, effectiveHalo( model ) );
  // #1575: the per-sample blob is the FED window — tile + 2*halo per side,
  // not the bare core tile — and preprocess.resize="to_input" replaces that
  // geometry with the fixed graph input (both engines resize the halo window
  // to model.input.width/height before the forward pass). The RAM admission
  // estimate (#689, rs_inference_operator.cpp) counts exactly this; this
  // function must not contradict it. Estimate on the LARGER of the two
  // geometries so neither the halo window nor the fed tensor is under-counted
  // (a small tile_size with a large graph input under-estimated VRAM by 4x+).
  long long fedW = static_cast<long long>( tile ) + 2 * halo;
  long long fedH = fedW;
  if ( model.preprocess.resize == "to_input"
       && model.input.width > 0 && model.input.height > 0 )
  {
    fedW = std::max<long long>( fedW, model.input.width );
    fedH = std::max<long long>( fedH, model.input.height );
  }
  // Per-sample working set: input blob + OUTPUT planes + halo overhead.
  // R31-T01 WP17: the output term is the declared head channels (one plane
  // per class for a raster head), not a fixed multiple of the input
  // channels — a 1-band feed into a 21-class head stages ~22 planes per
  // sample, which the historical 4× input bundle under-counted by an order
  // of magnitude and admitted into a VRAM budget it could not fit. The
  // basis matches RsInferenceOperator::estimateExecution, so the enforced
  // gate and the TaskCenter RAM admission tell the same story. Heads that
  // declare no channels (detection/regression) keep the historical 4×
  // input bundle: no honest plane count exists there, and the VRAM ceiling
  // remains the enforced gate.
  // R2-F4: the product is computed in long double FIRST — a saturated
  // channels feed (int) at the max window side exceeds 2^64 in unsigned
  // long long and would wrap to a tiny perSampleBytes (an oversized batch,
  // backstopped only by the OOM ladder).
  const long double inPlanes = static_cast<long double>( std::max( 1, fedChannels ) );
  const int outChannels = declaredOutputChannels( model );
  const long double planes =
    outChannels > 0 ? inPlanes + static_cast<long double>( outChannels )
                    : inPlanes * 4.0L;
  const long double perSampleApprox =
    4.0L * static_cast<long double>( fedW ) * static_cast<long double>( fedH ) * planes;
  unsigned long long perSampleBytes = 0;
  if ( perSampleApprox >= 1.0e18L )
    perSampleBytes = std::numeric_limits<unsigned long long>::max(); // batch floors at 1
  else
    perSampleBytes = static_cast<unsigned long long>( perSampleApprox );
  // GPU VRAM budget (when reported via SICNU_MODEL_VRAM_MB) is the only
  // enforced ceiling here; CPU-side RAM admission is owned by TaskCenter's
  // resource budget fed by estimateExecution — this function deliberately
  // does not guess a RAM share.
  unsigned long long budgetBytes = 0;
  if ( hw.vramBudgetMb > 0 )
    budgetBytes = static_cast<unsigned long long>( hw.vramBudgetMb ) * 1024ULL * 1024ULL;
  if ( budgetBytes > 0 && perSampleBytes > 0 )
  {
    const int budgetBatch = static_cast<int>( std::max<unsigned long long>(
      1, budgetBytes / std::max<unsigned long long>( perSampleBytes, 1 ) ) );
    batch = std::min( batch, budgetBatch );
  }
  return std::max( 1, batch );
}

std::string TileInferenceEngine::uncertaintyMethod( const ModelInfo &model )
{
  const std::string &u = model.output.uncertainty;
  if ( u.empty() || u == "none" )
    return {};
  if ( u == "entropy" || u == "margin" )
    return u;
  return {}; // unknown tokens are rejected at manifest parse
}

RasterOutputMode TileInferenceEngine::rasterOutputMode( const ModelInfo &model )
{
  const std::string &f = model.output.format;
  if ( f.empty() || f == "probability" )
    return RasterOutputMode::Probability;
  if ( f == "labels" )
    return RasterOutputMode::Labels;
  if ( f == "mask" )
    return RasterOutputMode::Mask;
  if ( f == "confidence" )
    return RasterOutputMode::Confidence;
  // Unknown formats are rejected at manifest parse; this is defense in depth.
  throw RSOperatorError( ErrorCode::InvalidInputData,
                         "unsupported output.format '" + f
                           + "' (supported: probability, labels, mask, confidence)" );
}

cv::Mat TileInferenceEngine::headUncertainty( const std::vector<cv::Mat> &classPlanes,
                                              const std::string &method,
                                              bool inputsAreProbabilities )
{
  const int channels = static_cast<int>( classPlanes.size() );
  if ( channels < 2 || classPlanes.front().empty() )
    return cv::Mat();
  const int rows = classPlanes.front().rows;
  const int cols = classPlanes.front().cols;
  cv::Mat result( rows, cols, CV_32F );

  if ( method == "margin" )
  {
    // Probabilities via softmax first, then top1 − top2 gap.
    for ( int r = 0; r < rows; ++r )
    {
      float *outRow = result.ptr<float>( r );
      for ( int c = 0; c < cols; ++c )
      {
        float maxLogit = -std::numeric_limits<float>::infinity();
        for ( const cv::Mat &plane : classPlanes )
          maxLogit = std::max( maxLogit, plane.at<float>( r, c ) );
        double sum = 0.0;
        double top1 = 0.0;
        double top2 = 0.0;
        for ( const cv::Mat &plane : classPlanes )
        {
          const double p = inputsAreProbabilities
                             ? static_cast<double>( plane.at<float>( r, c ) )
                             : std::exp( static_cast<double>( plane.at<float>( r, c ) ) - maxLogit );
          sum += p;
        }
        for ( const cv::Mat &plane : classPlanes )
        {
          const double p = inputsAreProbabilities
                             ? static_cast<double>( plane.at<float>( r, c ) )
                             : std::exp( static_cast<double>( plane.at<float>( r, c ) ) - maxLogit ) / sum;
          if ( p > top1 )
          {
            top2 = top1;
            top1 = p;
          }
          else if ( p > top2 )
          {
            top2 = p;
          }
        }
        outRow[c] = static_cast<float>( top1 - top2 );
      }
    }
    return result;
  }

  // Default: entropy in [0, ln C] — softmax over logits, direct normalized
  // probabilities when the head already emits probabilities (a second
  // softmax distorted every entropy/margin value).
  const double logC = std::log( static_cast<double>( channels ) );
  for ( int r = 0; r < rows; ++r )
  {
    float *outRow = result.ptr<float>( r );
    for ( int c = 0; c < cols; ++c )
    {
      float maxLogit = -std::numeric_limits<float>::infinity();
      for ( const cv::Mat &plane : classPlanes )
        maxLogit = std::max( maxLogit, plane.at<float>( r, c ) );
      double sum = 0.0;
      for ( const cv::Mat &plane : classPlanes )
        sum += inputsAreProbabilities
                 ? static_cast<double>( plane.at<float>( r, c ) )
                 : std::exp( static_cast<double>( plane.at<float>( r, c ) ) - maxLogit );
      double entropy = 0.0;
      for ( const cv::Mat &plane : classPlanes )
      {
        const double p = inputsAreProbabilities
                           ? static_cast<double>( plane.at<float>( r, c ) )
                           : std::exp( static_cast<double>( plane.at<float>( r, c ) ) - maxLogit ) / sum;
        if ( p > 0.0 )
          entropy -= p * std::log( p );
      }
      outRow[c] = static_cast<float>( entropy / logC ); // normalized [0, 1]
    }
  }
  return result;
}

} // namespace sicnu::operators::runtime
