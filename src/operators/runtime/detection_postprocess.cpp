// src/operators/runtime/detection_postprocess.cpp
#include "detection_postprocess.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <utility>

namespace sicnu::operators::runtime {

namespace {

/// IoU of two raster-pixel boxes (corner + size form).
double iou( const DetectionBox &a, const DetectionBox &b )
{
  const double ax1 = a.x, ay1 = a.y, ax2 = a.x + a.w, ay2 = a.y + a.h;
  const double bx1 = b.x, by1 = b.y, bx2 = b.x + b.w, by2 = b.y + b.h;
  const double interW = std::max( 0.0, std::min( ax2, bx2 ) - std::max( ax1, bx1 ) );
  const double interH = std::max( 0.0, std::min( ay2, by2 ) - std::max( ay1, by1 ) );
  const double inter = interW * interH;
  const double areaA = std::max( 0.0, ax2 - ax1 ) * std::max( 0.0, ay2 - ay1 );
  const double areaB = std::max( 0.0, bx2 - bx1 ) * std::max( 0.0, by2 - by1 );
  const double unionArea = areaA + areaB - inter;
  return unionArea > 0.0 ? inter / unionArea : 0.0;
}

/// Key a box edge into the exact-duplicate pass. EN-14-F05: the pass must
/// collapse EXACT duplicates only — the old llround(v*100) quantization
/// merged boxes that merely quantize alike (x=0 and x=0.001 collided, their
/// IoU is strictly below 1, and the NMS phase the collapse feeds would have
/// kept both). The key is now the float's bit pattern: identical bits mean
/// an identical coordinate; -0.0f folds onto +0.0f (equal coordinates, one
/// key). The caller gates non-finite geometry before this call, and the
/// same absurd-coordinate ceiling as cellOf() stays defensive here.
bool dedupKeyComponent( float v, long long *out )
{
  if ( !std::isfinite( v ) || std::abs( v ) > 1e15 )
    return false;
  if ( v == 0.0f )
    v = +0.0f; // -0.0f folds onto +0.0f (assignment, not a no-op: fixes the sign bit)
  static_assert( sizeof( std::uint32_t ) == sizeof( v ), "float must be 32-bit" );
  std::uint32_t bits = 0;
  std::memcpy( &bits, &v, sizeof( bits ) );
  *out = static_cast<long long>( bits );
  return true;
}

/// Channels one candidate occupies under a layout vocabulary.
int channelCountFor( const DetectionDecodeContract &contract, int classCount )
{
  return contract.layout == "xywh_objectness" ? 5 + classCount : 4 + classCount;
}

} // namespace

std::string decodeDetections( const cv::Mat &output, const DetectionDecodeContract &contract,
                              int tileX, int tileY, double scaleX, double scaleY,
                              int rasterW, int rasterH,
                              std::vector<DetectionBox> &out )
{
  if ( output.empty() || output.dims != 3 )
    return "detection head output must be a 3-D tensor (1, C, N) or (1, N, C), got dims="
             + std::to_string( output.dims );
  if ( output.size[0] != 1 )
    return "detection head output must carry batch dimension 1, got "
             + std::to_string( output.size[0] ) + " samples (slice per-sample before decoding)";
  if ( output.type() != CV_32F )
    return "detection head output must be float32";
  // #1056: the flat read below indexes with continuous (C, N) strides. A
  // strided tensor (an ROI view, or a provider that returns plane strides)
  // would silently decode wrong values — normalize with one clone.
  const cv::Mat continuous = output.isContinuous() ? output : output.clone();

  int C = output.size[1];
  int N = output.size[2];
  bool channelsFirst = true;
  if ( contract.tensorLayout == "channels_last" )
    channelsFirst = false;
  else if ( contract.tensorLayout == "auto" )
  {
    if ( C == N )
      return "detection head is square (" + std::to_string( C ) + "x" + std::to_string( N )
               + ") and output.detection.tensor_layout is 'auto' — the channel axis is "
                 "ambiguous, declare channels_first or channels_last";
    // Deterministic heuristic: the class axis is the SMALL one (a detection
    // head has 5..~100 channels vs hundreds..thousands of candidates).
    channelsFirst = C < N;
  }
  if ( !channelsFirst )
    std::swap( C, N );

  const bool withObjectness = contract.layout == "xywh_objectness";
  const int classCount = static_cast<int>( contract.classes.size() );
  const int expectedChannels = channelCountFor( contract, classCount );
  if ( classCount == 0 )
    return "detection contracts must declare output.detection.classes (the decode maps "
           "class channels to names)";
  if ( C != expectedChannels )
    return "detection head has " + std::to_string( C ) + " channels but the contract expects "
             + std::to_string( expectedChannels ) + " (layout '" + contract.layout + "' with "
             + std::to_string( classCount ) + " classes)";

  const float *data = continuous.ptr<float>( 0 );
  auto at = [&]( int channel, int candidate ) {
    return channelsFirst ? data[static_cast<std::size_t>( channel ) * N + candidate]
                         : data[static_cast<std::size_t>( candidate ) * C + channel];
  };

  for ( int n = 0; n < N; ++n )
  {
    // 1) class scores (and objectness gate).
    const float objectness = withObjectness ? at( 4, n ) : 1.0f;
    int bestClass = 0;
    float bestScore = -std::numeric_limits<float>::infinity();
    for ( int c = 0; c < classCount; ++c )
    {
      const float score = at( ( withObjectness ? 5 : 4 ) + c, n );
      if ( score > bestScore )
      {
        bestScore = score;
        bestClass = c;
      }
    }
    const float confidence = withObjectness ? objectness * bestScore : bestScore;
    if ( !( confidence >= contract.confThreshold ) ) // NaN-safe gate
      continue;

    // 2) center/size (fed pixels) → corner/size (raster pixels). The tile
    // origin maps fed pixel (0,0); fedPx * scale = rasterPx because resize
    // to_input scaled the core+halo window uniformly.
    const float cx = at( 0, n );
    const float cy = at( 1, n );
    const float w = at( 2, n );
    const float h = at( 3, n );
    // NaN geometry is clamp-transparent (std::clamp returns NaN) and slips
    // past the `<= 0` degenerate drop; downstream it breaks the NMS sort's
    // strict weak ordering (UB) and lround(NaN) is UB. +Inf already clamps
    // correctly — only NaN needs the explicit gate.
    if ( !std::isfinite( cx ) || !std::isfinite( cy ) || !std::isfinite( w )
         || !std::isfinite( h ) )
      continue;
    DetectionBox box;
    box.x = static_cast<float>( tileX + ( cx - w * 0.5f ) * scaleX );
    box.y = static_cast<float>( tileY + ( cy - h * 0.5f ) * scaleY );
    box.w = static_cast<float>( w * scaleX );
    box.h = static_cast<float>( h * scaleY );
    box.classId = bestClass;
    box.confidence = confidence;

    // 3) clamp into the raster; degenerate boxes (outside or empty) drop.
    const float x1 = std::clamp( box.x, 0.0f, static_cast<float>( rasterW ) );
    const float y1 = std::clamp( box.y, 0.0f, static_cast<float>( rasterH ) );
    const float x2 = std::clamp( box.x + box.w, 0.0f, static_cast<float>( rasterW ) );
    const float y2 = std::clamp( box.y + box.h, 0.0f, static_cast<float>( rasterH ) );
    box.x = x1;
    box.y = y1;
    box.w = x2 - x1;
    box.h = y2 - y1;
    if ( box.w <= 0.0f || box.h <= 0.0f )
      continue;

    out.push_back( box );
  }
  return {};
}

std::vector<DetectionBox> nonMaxSuppression( const std::vector<DetectionBox> &boxes,
                                             double iouThreshold, const CancelProbe &cancelled )
{
  std::vector<DetectionBox> ordered = boxes;
  // Public API: producers other than decodeDetections can hand NaN geometry
  // through (a NaN coordinate compares unequal to everything — it breaks the
  // strict weak ordering std::sort requires, which is UB). NaN boxes are
  // un-suppressible garbage (IoU collapses to 0); drop them before sorting.
  ordered.erase( std::remove_if( ordered.begin(), ordered.end(),
                                 []( const DetectionBox &b ) {
                                   return !std::isfinite( b.x ) || !std::isfinite( b.y )
                                          || !std::isfinite( b.w ) || !std::isfinite( b.h )
                                          || !std::isfinite( b.confidence );
                                 } ),
                 ordered.end() );
  std::sort( ordered.begin(), ordered.end(), []( const DetectionBox &a, const DetectionBox &b ) {
    if ( a.confidence != b.confidence )
      return a.confidence > b.confidence;
    // Deterministic tie-break: never depend on input order or addresses.
    if ( a.classId != b.classId )
      return a.classId < b.classId;
    if ( a.x != b.x )
      return a.x < b.x;
    if ( a.y != b.y )
      return a.y < b.y;
    if ( a.w != b.w )
      return a.w < b.w;
    return a.h < b.h;
  } );

  // F-OPS-5: a negative threshold suppresses every pair regardless of
  // geometry — no bucket domain can prune that, so keep the dense pass.
  if ( iouThreshold < 0.0 )
  {
    std::vector<DetectionBox> keptDense;
    std::vector<bool> suppressed( ordered.size(), false );
    for ( std::size_t i = 0; i < ordered.size(); ++i )
    {
      if ( cancelled )
        cancelled();
      if ( suppressed[i] )
        continue;
      keptDense.push_back( ordered[i] );
      for ( std::size_t j = i + 1; j < ordered.size(); ++j )
      {
        if ( !suppressed[j] && iou( ordered[i], ordered[j] ) > iouThreshold )
          suppressed[j] = true;
      }
    }
    return keptDense;
  }

  // F-OPS-5: bucket the boxes on a uniform grid with cell size >= the largest
  // box extent. IoU > threshold (>0) requires overlapping AABBs, and two
  // AABBs of length <= cellSize that intersect fall within one cell of each
  // other per axis — so comparing each kept box only against kept boxes in
  // its 3x3 cell neighbourhood reproduces the O(n^2) kept set EXACTLY while
  // touching O(n) pairs for realistic distributions. Ties and output order
  // are unchanged: candidates are still visited in the deterministic sort
  // order and suppression decisions are identical.
  double cellSize = 1.0;
  for ( const DetectionBox &b : ordered )
    cellSize = std::max( cellSize, std::max( static_cast<double>( b.w ), static_cast<double>( b.h ) ) );
  // One raster-spanning box collapses the grid to ~1 cell and this pass
  // degrades to the dense O(n^2) — never WORSE than the status quo ante, and
  // bounded now by the cancellation probe. Realistic candidate sets (tile
  // decode outputs) have bounded extents and stay near-linear.

  auto cellOf = [cellSize]( double v ) -> long long {
    // Non-finite geometry never suppresses (iou == 0); park it. Absurd-but-
    // finite coordinates are parked too: the cast to long long is only
    // defined within the integer range, and no real raster coordinate
    // approaches 1e15 pixels (public API — decodeDetections clamps to int
    // dims, but this function is callable directly, review R-B7).
    if ( !std::isfinite( v ) || std::abs( v ) > 1e15 )
      return 0;
    return static_cast<long long>( std::floor( v / cellSize ) );
  };

  // cell -> indices of KEPT boxes anchored there (a kept box is registered in
  // every cell its AABB spans, so neighbourhood queries are complete).
  std::map<std::pair<long long, long long>, std::vector<std::size_t>> keptByCell;
  std::vector<DetectionBox> kept;
  kept.reserve( ordered.size() );
  for ( std::size_t i = 0; i < ordered.size(); ++i )
  {
    if ( cancelled && ( i % 256 == 0 ) )
      cancelled();
    const DetectionBox &candidate = ordered[i];
    const long long cx0 = cellOf( candidate.x );
    const long long cx1 = cellOf( static_cast<double>( candidate.x ) + candidate.w );
    const long long cy0 = cellOf( candidate.y );
    const long long cy1 = cellOf( static_cast<double>( candidate.y ) + candidate.h );
    bool suppressed = false;
    for ( long long cy = cy0 - 1; cy <= cy1 + 1 && !suppressed; ++cy )
    {
      for ( long long cx = cx0 - 1; cx <= cx1 + 1 && !suppressed; ++cx )
      {
        const auto cellIt = keptByCell.find( { cx, cy } );
        if ( cellIt == keptByCell.end() )
          continue;
        for ( const std::size_t keptIdx : cellIt->second )
        {
          if ( iou( kept[keptIdx], candidate ) > iouThreshold )
          {
            suppressed = true;
            break;
          }
        }
      }
    }
    if ( suppressed )
      continue;
    kept.push_back( candidate );
    const std::size_t keptIdx = kept.size() - 1;
    for ( long long cy = cy0; cy <= cy1; ++cy )
      for ( long long cx = cx0; cx <= cx1; ++cx )
        keptByCell[{ cx, cy }].push_back( keptIdx );
  }
  return kept;
}

void dedupDetections( std::vector<DetectionBox> &boxes, double iouThreshold, const CancelProbe &cancelled )
{
  // Exact-duplicate collapse: overlap seams re-detect the identical object
  // with bit-equal geometry (same tile math); a set keyed on the geometry
  // removes those even below the NMS threshold... NMS already removes them
  // (IoU 1 > threshold), so the collapse is an O(n) pre-pass that keeps the
  // NMS input smaller; correctness does not depend on it.
  // R15-C C08: the key components are long long via llround over DOUBLE
  // products. The historical int/lround(float) form wrapped (UB) for
  // coordinates beyond ~2.1e7 px — the key of one far-apart box could
  // collide with another's and delete a real detection — and lost
  // precision from ~1.6e7 px on. DetectionBox stores float, so boxes that
  // differ below the float resolution are already bit-equal; the wider key
  // only removes the wrap, never merges distinct geometry.
  std::set<std::tuple<long long, long long, long long, long long, int, float>> seen;
  std::vector<DetectionBox> collapsed;
  collapsed.reserve( boxes.size() );
  for ( std::size_t idx = 0; idx < boxes.size(); ++idx )
  {
    if ( cancelled && ( idx % 4096 == 0 ) )
      cancelled();
    const DetectionBox &b = boxes[idx];
    // Non-finite geometry must not reach lround() (domain error, UB) nor the
    // NMS sort — and a NaN CONFIDENCE breaks the sort's strict weak ordering
    // exactly like a NaN coordinate (it compares unequal to everything).
    // The same gate decodeDetections applies at its own seam.
    if ( !std::isfinite( b.x ) || !std::isfinite( b.y ) || !std::isfinite( b.w )
         || !std::isfinite( b.h ) || !std::isfinite( b.confidence ) )
      continue;
    long long kx = 0, ky = 0, kw = 0, kh = 0;
    if ( !dedupKeyComponent( b.x, &kx ) || !dedupKeyComponent( b.y, &ky )
         || !dedupKeyComponent( b.w, &kw ) || !dedupKeyComponent( b.h, &kh ) )
      continue;
    const auto key = std::make_tuple( kx, ky, kw, kh, b.classId, b.confidence );
    if ( seen.insert( key ).second )
      collapsed.push_back( b );
  }
  boxes = nonMaxSuppression( collapsed, iouThreshold, cancelled );
}

// --- Cancellation-aware overloads (declared in the header; the probe form
// above throws through the caller's probe, the predicate form aborts itself).
// Kept-set semantics are IDENTICAL to the two-argument form — the probe only
// decides WHEN the pass stops, never WHAT it keeps.

std::vector<DetectionBox> nonMaxSuppression( const std::vector<DetectionBox> &boxes,
                                             double iouThreshold,
                                             const std::function<bool()> &cancelled )
{
  return nonMaxSuppression( boxes, iouThreshold, CancelProbe( [ &cancelled ]() {
    if ( cancelled && cancelled() )
      throw RSOperatorError( ErrorCode::Cancelled, "detection NMS cancelled" );
  } ) );
}

void dedupDetections( std::vector<DetectionBox> &boxes, double iouThreshold,
                      const std::function<bool()> &cancelled )
{
  dedupDetections( boxes, iouThreshold, CancelProbe( [ &cancelled ]() {
    if ( cancelled && cancelled() )
      throw RSOperatorError( ErrorCode::Cancelled, "detection dedup cancelled" );
  } ) );
}

} // namespace sicnu::operators::runtime
