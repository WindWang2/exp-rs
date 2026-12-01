// src/operators/rs/rs_temporal_smooth_operator.cpp
#include "rs_temporal_smooth_operator.h"

#include "operators/framework/rs_json_params.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_schema.h"
#include "operators/rs/rs_temporal_collection_input.h"
#include "operators/rs/rs_temporal_output.h"
#include "processing/algorithms/temporal/temporal_fit.h"
#include "processing/algorithms/temporal/temporal_irregular.h"
#include "processing/algorithms/temporal/temporal_stream.h"
#include "processing/framework/resource_estimation.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <gdal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

namespace sicnu::operators::rs
{

using namespace params;
using temporal::TemporalTileReader;

namespace
{
constexpr int kDefaultTileSize = 256;
constexpr int kDefaultWindow = 7;
constexpr int kDefaultDegree = 2;
constexpr double kDefaultLambda = 10.0;
constexpr int kDefaultMovingAverageWindow = 3;
constexpr int kTypicalSceneEstimate = 8;
constexpr float kNan = std::numeric_limits<float>::quiet_NaN();

enum class Method
{
  SavitzkyGolay,
  Whittaker,
  WhittakerRobust,
  MovingAverage,
  // Day-axis variants (Temporal Phenology 12.0, WP2): windows/penalties are
  // measured in days on the real acquisition-time axis, so irregular
  // cadence is handled exactly. They require strictly increasing scene
  // times — keep_all duplicate instants are a typed error here.
  SavitzkyGolayDays,
  WhittakerDays,
  WhittakerRobustDays,
  MovingAverageDays
};

bool isDayAxisMethod( Method m )
{
  return m == Method::SavitzkyGolayDays || m == Method::WhittakerDays ||
         m == Method::WhittakerRobustDays || m == Method::MovingAverageDays;
}

/// Centered boxcar average over the valid (finite) samples inside a window of
/// half-width window/2; NaN when the window holds no valid sample. Double
/// accumulation keeps the result independent of summation splits.
void movingAverage( const std::vector<float> &y, int window, std::vector<float> *out )
{
  const int half = window / 2;
  const int n = static_cast<int>( y.size() );
  for ( int i = 0; i < n; ++i )
  {
    double sum = 0.0;
    int count = 0;
    for ( int k = std::max( 0, i - half ); k <= std::min( n - 1, i + half ); ++k )
    {
      const float v = y[static_cast<size_t>( k )];
      if ( std::isfinite( v ) )
      {
        sum += v;
        ++count;
      }
    }
    ( *out )[static_cast<size_t>( i )] = count > 0 ? static_cast<float>( sum / count ) : kNan;
  }
}

/// "YYYY-MM-DD" tag for band names; falls back to the chronological index
/// when a scene carries no parsable date (preflight normally rejects those).
QString sceneTag( const temporal::TemporalSceneRef &scene, int index )
{
  const QString d = scene.time.dateString();
  return d.isEmpty() ? QStringLiteral( "scene%1" ).arg( index + 1 ) : d;
}
} // namespace

std::string RsTemporalSmoothOperator::description() const
{
  return "Quality-aware smoothing (Savitzky–Golay, Whittaker or moving "
         "average) of a per-pixel time series across a multi-date collection. "
         "NaN samples are treated as absent; one output band per scene date, "
         "same order, so the result stays stackable with acquisition metadata.";
}

Json::Value RsTemporalSmoothOperator::schema() const
{
  using namespace schema;
  Json::Value props( Json::objectValue );
  Json::Value scenes = makeStringParam( "scenes",
                                        "Scenes: array of {path, time?, bands?} or bare paths" );
  scenes["type"] = "array";
  scenes["items"] = Json::Value( Json::objectValue );
  scenes["items"]["type"] = "string";
  props["scenes"] = scenes;
  props["collection"] = makeStringParam( "collection",
                                         "...or path to a temporal collection descriptor JSON", "" );
  props["input"] = makeStringParam(
      "input", "Derived temporal raster (one band per acquisition date, with "
               "SICNU_ACQUISITION_DATE per band), e.g. rs:temporal_index_series "
               "or rs:temporal_smooth output. Mutually exclusive with collection, "
               "scenes, band, band_role and bands. Values are already dimensionless "
               "derived samples: QA masking and scale/offset are not re-applied" );
  props["band"] = makeIntegerParam( "band", "Explicit analysis band (1-based)", 0 );
  props["band_role"] = makeEnumParam( "band_role", "Analysis band role",
                                      { "blue", "green", "red", "red_edge", "nir", "swir1",
                                        "swir2", "vv", "vh" },
                                      "" );
  props["duplicate_policy"] = makeEnumParam( "duplicate_policy", "Duplicate acquisition instants",
                                             { "keep_all", "reject" }, "keep_all" );
  props["apply_qa_masking"] = makeBooleanParam( "apply_qa_masking", "Exclude QA/cloud-masked samples", true );
  props["method"] = makeEnumParam( "method",
                                   "savitzky_golay: local polynomial fit (needs degree+1 valid "
                                   "samples per window); whittaker: penalty smoother "
                                   "Σ(y−z)²+λΣ(Δ²z)²; whittaker_robust: whittaker with IRLS "
                                   "Cauchy reweighting (damps spikes); moving_average: "
                                   "centered boxcar of valid samples. The *_days variants "
                                   "(savitzky_golay_days, whittaker_days, whittaker_robust_days, "
                                   "moving_average_days) measure windows/penalties in days on the "
                                   "real acquisition-time axis — use them on irregularly sampled "
                                   "collections; they require strictly increasing scene times",
                                   { "savitzky_golay", "whittaker", "whittaker_robust", "moving_average",
                                     "savitzky_golay_days", "whittaker_days",
                                     "whittaker_robust_days", "moving_average_days" },
                                   "savitzky_golay" );
  Json::Value window = makeIntegerParam(
      "window", "Savitzky–Golay window length (odd number of samples)", kDefaultWindow );
  setRange( window, 3, 31 );
  props["window"] = window;
  Json::Value degree = makeIntegerParam( "degree", "Savitzky–Golay polynomial degree", kDefaultDegree );
  setRange( degree, 1, 4 );
  props["degree"] = degree;
  Json::Value lambda = makeNumberParam(
      "lambda", "Whittaker smoothing penalty λ (larger = smoother; λ → huge "
                "approaches a straight line)",
      kDefaultLambda );
  setRange( lambda, 1e-9, 1e12 );
  props["lambda"] = lambda;
  Json::Value robustIterations = makeIntegerParam(
      "robust_iterations", "whittaker_robust IRLS iterations (1-10)", 3 );
  setRange( robustIterations, 1, 10 );
  props["robust_iterations"] = robustIterations;
  Json::Value maWindow = makeIntegerParam(
      "moving_average_window", "Moving-average window length (samples)", kDefaultMovingAverageWindow );
  setRange( maWindow, 3, 31 );
  props["moving_average_window"] = maWindow;
  Json::Value windowDays = makeNumberParam(
      "window_days", "Window width in days for the *_days methods "
                     "(savitzky_golay_days, moving_average_days)", 32.0 );
  setRange( windowDays, 1e-6, 36525.0 );
  props["window_days"] = windowDays;
  props["tile_size"] = makeIntegerParam( "tile_size", "Streaming tile size (pixels)", kDefaultTileSize );
  // #1167: gap-fill provenance channel — code-2 (interpolated) samples are
  // excluded from the statistics (n, CIs, MK S never see synthetic samples).
  Json::Value provenanceParam = makeStringParam(
      "provenance",
      "Gap-fill provenance channel from rs:temporal_gap_fill: the provenance_output artifact path passed once (multi-band, prov_<date> band per scene), or an array of per-scene rasters in acquisition-time-sorted order; pixel 1 = observed keeps the sample, 0/2 = excluded", "" );
  provenanceParam["type"] = "array";
  props["provenance"] = provenanceParam;
  props["output"] = makeOutputParam( "output",
                                     "Smoothed GeoTIFF (one band per scene date: smoothed_<date>)",
                                     "tif" );

  Json::Value outputs( Json::objectValue );
  outputs["output"] = makeOutputParam( "output", "Smoothed GeoTIFF", "tif" );
  outputs["sceneCount"] = makeIntegerParam( "sceneCount", "Scenes in the series", 0 );
  outputs["method"] = makeStringParam( "method", "Smoothing method applied", "" );
  outputs["bands"] = makeIntegerParam( "bands", "Output band count (= sceneCount)", 0 );
  outputs["timeStart"] = makeStringParam( "timeStart", "First acquisition date in the series (ISO)", "" );
  outputs["timeEnd"] = makeStringParam( "timeEnd", "Last acquisition date in the series (ISO)", "" );
  Json::Value memory = makeStringParam( "memory", "Streaming working-set summary (tile size and estimated bytes)" );
  memory["type"] = "object";
  outputs["memory"] = memory;
  Json::Value root = makeRootSchema( displayName(), description(), props, outputs );
  root["required"] = makeRequired( { "output" } );
  return root;
}

Json::Value RsTemporalSmoothOperator::metadata() const
{
  Json::Value meta( Json::objectValue );
  meta["group"] = group();
  meta["provider"] = "rs";
  Json::Value tags( Json::arrayValue );
  tags.append( "temporal" );
  tags.append( "smoothing" );
  tags.append( "savitzky-golay" );
  meta["tags"] = tags;
  meta["purpose"] = "Suppress residual noise in per-pixel time series (cloud/brdf jitter) before "
                    "trend, phenology or anomaly analysis";
  meta["prerequisites"] = "Common grid, acquisition times, consistent radiometric state "
                          "(temporal preflight); at least 3 scenes";
  meta["memoryPolicy"] = memoryPolicyName( memoryPolicy() );
  // tolerance-grade: deterministic flag stays false so the execution
  // cache never serves these artifacts (task_center cache gate).
  meta["supportsCancellation"] = true;
  meta["largeRasterSafe"] = true;
  meta["costClass"] = "O(tile × scenes × window²)";
  meta["workflowHints"] = "Run after rs:temporal_gap_fill on cloudy series; feed the smoothed "
                          "bands into rs:temporal_trend or phenology tools; start with "
                          "method=savitzky_golay window=7 degree=2 and compare against "
                          "method=moving_average";
  meta["limitations"] = "Savitzky–Golay boundary fits shrink the window (shrink-at-boundary) and "
                        "need degree+1 valid samples inside a window; Whittaker solves a banded "
                        "system to a documented 1e-5 relative tolerance — hence grade "
                        "'tolerance'; NaN gaps stay NaN unless the fit can bridge them; the "
                        "working set is O(tile × scenes), not O(tile)";
  return meta;
}

Json::Value RsTemporalSmoothOperator::executionEstimate() const
{
  // 1 read tile + one column-major series tile per scene (typical input).
  return sicnu::processing::makeStreamingEstimate( kDefaultTileSize, kDefaultTileSize, 1, 4,
                                                   1 + kTypicalSceneEstimate, 0,
                                                   2 * 1024 * 1024 );
}

Json::Value RsTemporalSmoothOperator::estimateExecution( const Json::Value &params ) const
{
  const int tileSize = std::clamp( getInt( params, "tile_size", kDefaultTileSize ), 16, 4096 );
  int scenes = kTypicalSceneEstimate;
  if ( params.isMember( "scenes" ) && params["scenes"].isArray() )
    scenes = std::max<int>( 1, static_cast<int>( params["scenes"].size() ) );
  // 1 read tile + one series tile per scene date.
  return sicnu::processing::makeStreamingEstimate( tileSize, tileSize, 1, 4,
                                                   1 + static_cast<std::uint64_t>( scenes ), 0,
                                                   2 * 1024 * 1024 );
}

Json::Value RsTemporalSmoothOperator::run( const Json::Value &params, RSOperatorContext &context )
{
  const std::string outputPath = requireString( params, "output" );
  const QString methodToken = QString::fromStdString(
      getEnum( params, "method",
               { "savitzky_golay", "whittaker", "whittaker_robust", "moving_average",
                 "savitzky_golay_days", "whittaker_days", "whittaker_robust_days",
                 "moving_average_days" },
               "savitzky_golay" ) );
  const Method method =
      methodToken == QLatin1String( "whittaker" )             ? Method::Whittaker
      : methodToken == QLatin1String( "whittaker_robust" )    ? Method::WhittakerRobust
      : methodToken == QLatin1String( "moving_average" )      ? Method::MovingAverage
      : methodToken == QLatin1String( "savitzky_golay_days" ) ? Method::SavitzkyGolayDays
      : methodToken == QLatin1String( "whittaker_days" )      ? Method::WhittakerDays
      : methodToken == QLatin1String( "whittaker_robust_days" )
                                                              ? Method::WhittakerRobustDays
      : methodToken == QLatin1String( "moving_average_days" ) ? Method::MovingAverageDays
                                                              : Method::SavitzkyGolay;
  const int window = getInt( params, "window", kDefaultWindow );
  if ( method == Method::SavitzkyGolay &&
       ( window < 3 || window > 31 || window % 2 == 0 ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "window must be an odd integer in [3, 31] (got " +
                               std::to_string( window ) + ")" );
  const int degree = getInt( params, "degree", kDefaultDegree );
  if ( ( method == Method::SavitzkyGolay || method == Method::SavitzkyGolayDays ) &&
       ( degree < 1 || degree > 4 ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "degree must be in [1, 4] (got " + std::to_string( degree ) + ")" );
  const double lambda = getDouble( params, "lambda", kDefaultLambda );
  const int robustIterations =
      std::clamp( getInt( params, "robust_iterations", 3 ), 1, 10 );
  if ( ( method == Method::Whittaker || method == Method::WhittakerRobust ||
         method == Method::WhittakerDays || method == Method::WhittakerRobustDays ) &&
       !( lambda > 0.0 ) )
    throw RSOperatorError( ErrorCode::InvalidParameter, "lambda must be > 0" );
  const int maWindow = getInt( params, "moving_average_window", kDefaultMovingAverageWindow );
  if ( method == Method::MovingAverage && ( maWindow < 3 || maWindow > 31 ) )
    throw RSOperatorError( ErrorCode::InvalidParameter,
                           "moving_average_window must be in [3, 31] (got " +
                               std::to_string( maWindow ) + ")" );
  const double windowDays = getDouble( params, "window_days", 32.0 );
  if ( isDayAxisMethod( method ) && !( windowDays > 0.0 ) )
    throw RSOperatorError( ErrorCode::InvalidParameter, "window_days must be > 0" );

  const bool applyQaMasking = getBool( params, "apply_qa_masking", true );
  const int tileSize = std::clamp( getInt( params, "tile_size", kDefaultTileSize ), 16, 4096 );
  const QString bandRole = QString::fromStdString( getString( params, "band_role", "" ) );
  const int bandOverride = getInt( params, "band", 0 );

  auto prepared = temporal_input::prepareTemporalRun( params, context, {}, bandRole, bandOverride );
  const int sceneCount = prepared.collection.sceneCount();
  if ( sceneCount < 3 )
    throw RSOperatorError( ErrorCode::InvalidInputData,
                           "temporal smoothing needs at least 3 scenes (got " +
                               std::to_string( sceneCount ) + ")" );

  temporal::TemporalStreamOptions streamOptions;
  streamOptions.tileWidth = tileSize;
  streamOptions.tileHeight = tileSize;
  streamOptions.applyQaMasking = applyQaMasking;

  QString readerError;
  TemporalTileReader reader( prepared.collection, prepared.preflight, streamOptions, &readerError );
  if ( !readerError.isEmpty() )
    throw RSOperatorError( ErrorCode::GdalError, readerError.toStdString() );

  // #1167: optional per-scene provenance channel (rs:temporal_gap_fill's
  // provenance output) — interpolated/unavailable samples are EXCLUDED from
  // the statistics instead of inflating n and tightening the CIs.
  std::unique_ptr<temporal_input::ProvenanceChannel> provenance =
      temporal_input::ProvenanceChannel::parse(
          params, prepared.collection, reader.width(), reader.height() );

  std::vector<int> analysisBands( sceneCount, 1 );
  bool anyFallback = false;
  for ( int s = 0; s < sceneCount; ++s )
  {
    bool fallback = false;
    const int band = reader.bandForRole( s, bandRole, bandOverride, &fallback );
    // documented default: explicit band > role > positional fallback > band 1
    // An EXPLICIT band_role that resolves nowhere is a caller error: silently
    // falling back to band 1 would analyze a different band than requested
    // (e.g. "vh" advertised but absent → VV analyzed instead).
    if ( band <= 0 && !bandRole.isEmpty() && bandOverride <= 0 )
      throw RSOperatorError( ErrorCode::InvalidParameter,
                             "band_role '" + bandRole.toStdString() +
                                 "' cannot be resolved in scene " +
                                 prepared.collection.scenes().at( s ).path.toStdString() +
                                 "; pass an explicit band or fix the scene metadata" );
    analysisBands[s] = band > 0 ? band : 1;
    anyFallback = anyFallback || fallback;
  }
  if ( anyFallback )
    context.logWarning( "Analysis band resolved by positional fallback for at least one scene; "
                        "pass 'band' or 'bands' to pin it." );

  // Day-axis methods need the real acquisition-time axis, strictly
  // increasing — duplicate instants (duplicate_policy=keep_all) make the
  // day metric degenerate. Validated once on the collection, before any
  // output is created (fail fast, typed error).
  std::vector<double> tDays;
  if ( isDayAxisMethod( method ) )
  {
    tDays.resize( static_cast<size_t>( sceneCount ) );
    for ( int s = 0; s < sceneCount; ++s )
      tDays[static_cast<size_t>( s )] = reader.sceneDayOffset( s );
    for ( int s = 0; s < sceneCount; ++s )
    {
      if ( !std::isfinite( tDays[static_cast<size_t>( s )] ) )
        throw RSOperatorError(
            ErrorCode::InvalidInputData,
            "method '" + methodToken.toStdString() +
                "' requires a fully timed collection; scene " +
                prepared.collection.scenes().at( s ).path.toStdString() +
                " has no acquisition time" );
      if ( s > 0 && !( tDays[static_cast<size_t>( s )] >
                       tDays[static_cast<size_t>( s - 1 )] ) )
        // The violation at s is against s-1 — report that pair (1-based
        // labels), not (s, s+1) which can point past the last scene
        // (R24-A R1 review P2-1).
        throw RSOperatorError(
            ErrorCode::InvalidInputData,
            "method '" + methodToken.toStdString() +
                "' requires strictly increasing scene times; scenes " +
                std::to_string( s ) + " and " + std::to_string( s + 1 ) +
                " have a duplicate or out-of-order instant — use "
                "duplicate_policy=reject or run rs:temporal_regularize first" );
    }
  }

  const int width = reader.width();
  const int height = reader.height();

  context.reportProgress( 0.05, "Creating smoothing output" );
  std::vector<QString> bandNames( sceneCount );
  for ( int s = 0; s < sceneCount; ++s )
    bandNames[s] = QStringLiteral( "smoothed_%1" ).arg(
        sceneTag( prepared.collection.scenes().at( s ), s ) );

  GdalDatasetWrapper out;
  QString outErr;
  temporal_output::TemporalOutputGuard guard;
  guard.manage( &out, QString::fromStdString( outputPath ) );
  if ( !out.create( QString::fromStdString( outputPath ), width, height, sceneCount,
                    static_cast<int>( GDT_Float32 ), reader.geoTransform(), reader.projection(),
                    &outErr ) )
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "failed to create output: " + outErr.toStdString() );
  for ( int s = 0; s < sceneCount; ++s )
  {
    out.setBandNoDataValue( s + 1, std::numeric_limits<double>::quiet_NaN() );
    GDALSetDescription( GDALGetRasterBand( static_cast<GDALDatasetH>( out.dataset() ), s + 1 ),
                        bandNames[s].toUtf8().constData() );
  }

  const int tiles = reader.totalTileCount();
  // Guard against a nominal tile_size parameter pretending the working set is
  // bounded: allocations size the LARGEST CLAMPED tile rect (edge tiles are
  // smaller), and a series gathering that would exceed ~2 GB is rejected up
  // front with guidance instead of being attempted (OOM guard).
  const size_t maxTilePixels =
      static_cast<size_t>( std::min( tileSize, width ) ) *
      static_cast<size_t>( std::min( tileSize, height ) );
  constexpr size_t kMaxSeriesBytes = 2ULL * 1024ULL * 1024ULL * 1024ULL;
  if ( static_cast<size_t>( sceneCount ) * maxTilePixels * sizeof( float ) >
       kMaxSeriesBytes )
    throw RSOperatorError(
        ErrorCode::InvalidParameter,
        "tile_size " + std::to_string( tileSize ) + " x " +
            std::to_string( sceneCount ) +
            " scenes exceeds the 2 GiB series-gathering budget; reduce tile_size "
        "(or scene count)" );
  const size_t tilePixels = maxTilePixels;

  // Column-major per-pixel series: series[s * tilePixels + i] — the smoothed
  // values are written back in place, so no second T-tile buffer is needed.
  std::vector<float> series( tilePixels * static_cast<size_t>( sceneCount ) );
  std::vector<float> tile( tilePixels );
  std::vector<std::uint8_t> keepMask;  // #1167 provenance keep-mask tile
  std::vector<float> pixelSeries( static_cast<size_t>( sceneCount ) );
  std::vector<float> smoothed( static_cast<size_t>( sceneCount ), kNan );

  int tileDone = 0;
  for ( int t = 0; t < tiles; ++t )
  {
    int x = 0, y = 0, w = 0, h = 0;
    reader.tileRect( t, &x, &y, &w, &h );
    const size_t pixels = static_cast<size_t>( w ) * h;
    if ( provenance )
      keepMask.assign( pixels, 1 );

    for ( int s = 0; s < sceneCount; ++s )
    {
      if ( !reader.readSceneBandTile( s, analysisBands[s], t, tile.data() ) )
        throw RSOperatorError( ErrorCode::GdalError,
                               "failed reading scene " +
                                   prepared.collection.scenes().at( s ).path.toStdString() );
      if ( provenance )
      {
        if ( !provenance->readKeepMask( s, x, y, w, h, keepMask.data() ) )
          throw RSOperatorError( ErrorCode::GdalError,
                                 "failed reading provenance mask for scene " +
                                     std::to_string( s ) );
        for ( size_t i = 0; i < pixels; ++i )
          if ( !keepMask[i] )
            tile[i] = std::numeric_limits<float>::quiet_NaN();
      }
      std::copy( tile.begin(), tile.begin() + static_cast<std::ptrdiff_t>( pixels ),
                 series.begin() + static_cast<std::ptrdiff_t>( s * tilePixels ) );
      context.throwIfCancelled();
    }

    for ( size_t i = 0; i < pixels; ++i )
    {
      for ( int s = 0; s < sceneCount; ++s )
        pixelSeries[static_cast<size_t>( s )] = series[s * tilePixels + i];
      if ( method == Method::SavitzkyGolay )
        smoothed = temporal::savitzkyGolay( pixelSeries, window, degree );
      else if ( method == Method::Whittaker )
        smoothed = temporal::whittakerSmooth( pixelSeries, {}, lambda );
      else if ( method == Method::WhittakerRobust )
        smoothed = temporal::whittakerSmoothRobust( pixelSeries, {}, lambda, robustIterations );
      else if ( method == Method::SavitzkyGolayDays )
        smoothed = temporal::savitzkyGolayDays( pixelSeries, tDays, windowDays, degree );
      else if ( method == Method::WhittakerDays )
        smoothed = temporal::whittakerSmoothTime( pixelSeries, tDays, {}, lambda );
      else if ( method == Method::WhittakerRobustDays )
        smoothed = temporal::whittakerSmoothTimeRobust( pixelSeries, tDays, {},
                                                        lambda, robustIterations );
      else if ( method == Method::MovingAverageDays )
        smoothed = temporal::movingAverageDays( pixelSeries, tDays, windowDays );
      else
        movingAverage( pixelSeries, maWindow, &smoothed );
      for ( int s = 0; s < sceneCount; ++s )
        series[s * tilePixels + i] = smoothed[static_cast<size_t>( s )];
    }

    for ( int s = 0; s < sceneCount; ++s )
    {
      if ( !out.writeBandWindow( s + 1, x, y, w, h, series.data() + s * tilePixels ) )
        throw RSOperatorError( ErrorCode::GdalError, "failed writing smoothed band" );
    }

    ++tileDone;
    context.reportProgress( 0.05 + 0.93 * ( static_cast<double>( tileDone ) / tiles ),
                            "Smoothing tiles " + std::to_string( tileDone ) + "/" +
                                std::to_string( tiles ) );
  }

  for ( int s = 0; s < sceneCount; ++s )
  {
    temporal_output::writeBandAcquisitionMetadata( out, s + 1,
                                                   prepared.collection.scenes().at( s ),
                                                   QStringLiteral( "smoothed" ) );
    // writeBandAcquisitionMetadata appends the date to the description; pin
    // the exact "smoothed_<date>" band name on top.
    GDALSetDescription( GDALGetRasterBand( static_cast<GDALDatasetH>( out.dataset() ), s + 1 ),
                        bandNames[s].toUtf8().constData() );
  }
  temporal_output::writeTemporalDatasetMetadata(
    out, prepared.collection, "rs:temporal_smooth",
    QStringLiteral( "method=%1 window=%2 degree=%3 lambda=%4 ma_window=%5 "
                    "robust_iterations=%6 window_days=%7" )
        .arg( methodToken )
        .arg( window )
        .arg( degree )
        .arg( lambda )
        .arg( maWindow )
        .arg( robustIterations )
        .arg( windowDays ) );
  if ( !prepared.preflight.commonRadiometricState.isEmpty() )
    GDALSetMetadataItem( static_cast<GDALDatasetH>( out.dataset() ), "SICNU_RADIOMETRIC_STATE",
                         prepared.preflight.commonRadiometricState.toUtf8().constData(), nullptr );

  QString closeErr;
  if ( !out.closeWithError( &closeErr ) )
    throw RSOperatorError( ErrorCode::FileNotWritable,
                           "output flush failed (disk full?): " + closeErr.toStdString() );
  guard.commit();

  Json::Value result( Json::objectValue );
  result["output"] = outputPath;
  result["sceneCount"] = sceneCount;
  result["method"] = methodToken.toStdString();
  result["bands"] = sceneCount;
  if ( !prepared.collection.timeRangeStartIso().isEmpty() )
  {
    result["timeStart"] = prepared.collection.timeRangeStartIso().toStdString();
    result["timeEnd"] = prepared.collection.timeRangeEndIso().toStdString();
  }
  Json::Value memory( Json::objectValue );
  memory["tileWidth"] = tileSize;
  memory["tileHeight"] = tileSize;
  // 1 read tile + one column-major series tile per scene date.
  memory["workingSetEstimateBytes"] = Json::Value::UInt64(
    TemporalTileReader::estimateWorkingSetBytes( tileSize, tileSize,
                                                 1 + static_cast<std::uint64_t>( sceneCount ), 0 ) );
  result["memory"] = memory;
  context.reportProgress( 1.0, "Temporal smoothing complete" );
  return result;
}

} // namespace sicnu::operators::rs
