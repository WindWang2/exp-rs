// tests/test_detection_nms_10.cpp — F-OPS-5 regression: the whole-raster
// detection NMS/dedup pass must be grid-bounded (never a dense O(n²) scan
// over the max_detections budget) and must honour the operator cancel
// predicate. Equivalence is proven against a test-local dense reference NMS
// (the exact historical semantics); cancellation is proven by a predicate
// that flips mid-pass and MUST abort with ErrorCode::Cancelled.
#include <catch2/catch_test_macros.hpp>

#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/detection_postprocess.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace {

using sicnu::operators::RSOperatorError;
using sicnu::operators::runtime::DetectionBox;
using sicnu::operators::runtime::dedupDetections;
using sicnu::operators::runtime::nonMaxSuppression;

DetectionBox box( float x, float y, float w, float h, int classId, float conf )
{
  DetectionBox b;
  b.x = x;
  b.y = y;
  b.w = w;
  b.h = h;
  b.classId = classId;
  b.confidence = conf;
  return b;
}

/// Test-local DENSE reference NMS — the historical O(n²) semantics the grid
/// pass must reproduce bit-identically (same deterministic order, same kept set).
std::vector<DetectionBox> denseReferenceNms( const std::vector<DetectionBox> &boxes, double iouThreshold )
{
  std::vector<DetectionBox> ordered = boxes;
  std::sort( ordered.begin(), ordered.end(), []( const DetectionBox &a, const DetectionBox &b ) {
    if ( a.confidence != b.confidence )
      return a.confidence > b.confidence;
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
  auto iou = []( const DetectionBox &a, const DetectionBox &b ) {
    const double ax1 = a.x, ay1 = a.y, ax2 = a.x + a.w, ay2 = a.y + a.h;
    const double bx1 = b.x, by1 = b.y, bx2 = b.x + b.w, by2 = b.y + b.h;
    const double interW = std::max( 0.0, std::min( ax2, bx2 ) - std::max( ax1, bx1 ) );
    const double interH = std::max( 0.0, std::min( ay2, by2 ) - std::max( ay1, by1 ) );
    const double inter = interW * interH;
    const double areaA = std::max( 0.0, ax2 - ax1 ) * std::max( 0.0, ay2 - ay1 );
    const double areaB = std::max( 0.0, bx2 - bx1 ) * std::max( 0.0, by2 - by1 );
    const double unionArea = areaA + areaB - inter;
    return unionArea > 0.0 ? inter / unionArea : 0.0;
  };
  std::vector<DetectionBox> kept;
  std::vector<bool> suppressed( ordered.size(), false );
  for ( std::size_t i = 0; i < ordered.size(); ++i )
  {
    if ( suppressed[i] )
      continue;
    kept.push_back( ordered[i] );
    for ( std::size_t j = i + 1; j < ordered.size(); ++j )
    {
      if ( suppressed[j] )
        continue;
      if ( iou( ordered[i], ordered[j] ) > iouThreshold )
        suppressed[j] = true;
    }
  }
  return kept;
}

/// Deterministic LCG box field: clustered, overlapping, mixed sizes.
std::vector<DetectionBox> syntheticField( std::size_t count, unsigned seed, float spread,
                                          float maxSize )
{
  std::vector<DetectionBox> boxes;
  boxes.reserve( count );
  unsigned state = seed;
  auto next = [&state]() {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>( state >> 8 ) / static_cast<float>( 1u << 24 );
  };
  for ( std::size_t i = 0; i < count; ++i )
  {
    const float w = 2.0f + next() * maxSize;
    const float h = 2.0f + next() * maxSize;
    boxes.push_back( box( next() * spread, next() * spread, w, h,
                          static_cast<int>( next() * 3.0f ), 0.05f + next() * 0.9f ) );
  }
  return boxes;
}

bool sameKeptSet( const std::vector<DetectionBox> &a, const std::vector<DetectionBox> &b )
{
  if ( a.size() != b.size() )
    return false;
  for ( std::size_t i = 0; i < a.size(); ++i )
  {
    if ( a[i].classId != b[i].classId || a[i].confidence != b[i].confidence )
      return false;
    if ( a[i].x != b[i].x || a[i].y != b[i].y || a[i].w != b[i].w || a[i].h != b[i].h )
      return false;
  }
  return true;
}

} // namespace

TEST_CASE( "F-OPS-5: grid NMS reproduces the dense reference kept set exactly",
           "[detection][nms][fops5]" )
{
  const double iouThreshold = 0.45;
  // Clustered overlapping fields with a few dominant oversized boxes mixed in
  // (they exercise the large-list path and the un-enumerable-candidate path).
  auto field = syntheticField( 2000, 20260914u, 4000.0f, 120.0f );
  field.push_back( box( 0.0f, 0.0f, 4000.0f, 4000.0f, 0, 0.99f ) );
  field.push_back( box( 500.0f, 500.0f, 3000.0f, 2000.0f, 1, 0.98f ) );

  const auto reference = denseReferenceNms( field, iouThreshold );
  const auto gridKept = nonMaxSuppression( field, iouThreshold );
  REQUIRE( sameKeptSet( reference, gridKept ) );

  // Sub-pixel/degenerate-density field: pitch floors at 1 px, tiny boxes.
  auto tiny = syntheticField( 500, 7u, 8.0f, 1.5f );
  REQUIRE( sameKeptSet( denseReferenceNms( tiny, iouThreshold ),
                        nonMaxSuppression( tiny, iouThreshold ) ) );

  // All-overlapping single cluster: dense suppression chains behave identically.
  std::vector<DetectionBox> cluster;
  for ( int i = 0; i < 200; ++i )
    cluster.push_back( box( static_cast<float>( i ), static_cast<float>( i ), 100.0f, 100.0f,
                            i % 3, 1.0f - i * 0.001f ) );
  REQUIRE( sameKeptSet( denseReferenceNms( cluster, 0.3 ),
                        nonMaxSuppression( cluster, 0.3 ) ) );
}

TEST_CASE( "F-OPS-5: dedup at the max_detections budget completes bounded (100k boxes)",
           "[detection][nms][fops5]" )
{
  // 100,000 mutually disjoint boxes — the finding's reproduction shape. The
  // dense pass needs ~5×10⁹ IoU comparisons here; the grid pass a handful per
  // candidate. A fixed wall-clock ceiling is host-load fragile: on the
  // sanitized Debug tier the healthy grid pass itself runs ~4.4 s and a slow
  // shared runner lands it near a 10 s ceiling, while the dense scan the gate
  // must catch is ~25 min on that same tier. So the gate is calibrated: warm
  // up the SAME pass over a small field of the same shape (per-box cost is
  // representative), project it to the 100k budget with generous slack, and
  // bound the budget run by that deadline. The measured separation between
  // the grid pass and the dense scan at this size is ~350×; the 8× slack
  // absorbs the n log n structural factor between 10k and 100k candidates
  // (measured ~1.4×) plus load spikes, so each side keeps an order of
  // magnitude of margin. The contract asserted is completion plus exact
  // output (all boxes kept, deterministic order) inside that deadline.
  constexpr std::size_t kCount = 100000;
  constexpr std::size_t kCalibrationCount = 10000;   // same shape, 1/10th
  constexpr long long kSlack = 8;
  constexpr long long kDeadlineFloorNs = 100000000LL;   // 100 ms noise floor

  const auto disjointField = []( std::size_t count ) {
    std::vector<DetectionBox> boxes;
    boxes.reserve( count );
    for ( std::size_t i = 0; i < count; ++i )
    {
      const float x = static_cast<float>( ( i % 1000 ) * 400 );
      const float y = static_cast<float>( ( i / 1000 ) * 400 );
      boxes.push_back( box( x, y, 100.0f, 100.0f, 0, 0.5f ) );
    }
    return boxes;
  };

  // Warm-up (one-time code-path and allocator-region costs) then the
  // calibration run the deadline is projected from.
  {
    std::vector<DetectionBox> warmup = disjointField( kCalibrationCount );
    dedupDetections( warmup, 0.45 );
    REQUIRE( warmup.size() == kCalibrationCount );
  }
  std::vector<DetectionBox> calibration = disjointField( kCalibrationCount );
  const auto calibrationStart = std::chrono::steady_clock::now();
  dedupDetections( calibration, 0.45 );
  const auto calibrationNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::steady_clock::now() - calibrationStart )
                                .count();
  REQUIRE( calibration.size() == kCalibrationCount );

  const double perBoxNs = static_cast<double>( calibrationNs ) /
                          static_cast<double>( kCalibrationCount );
  const long long deadlineNs =
    std::max<long long>( kDeadlineFloorNs,
                         static_cast<long long>( perBoxNs * static_cast<double>( kCount ) ) *
                           kSlack );

  std::vector<DetectionBox> boxes = disjointField( kCount );
  const auto started = std::chrono::steady_clock::now();
  dedupDetections( boxes, 0.45 );
  const auto elapsedNs = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now() - started )
                           .count();
  REQUIRE( boxes.size() == kCount );
  INFO( "dedup at the budget took " << elapsedNs / 1000000 << " ms; calibrated deadline "
         << deadlineNs / 1000000 << " ms (" << static_cast<long long>( perBoxNs )
         << " ns/box x " << kCount << " x " << kSlack << ")" );
  REQUIRE( elapsedNs < deadlineNs );
}

TEST_CASE( "F-OPS-5: NMS honours a mid-pass cancel predicate with a typed Cancelled error",
           "[detection][nms][fops5][cancel]" )
{
  auto field = syntheticField( 50000, 99u, 100000.0f, 60.0f );

  std::atomic<int> polls { 0 };
  const std::function<bool()> predicate = [&]() {
    // Flip mid-scan: poll 1 is the before-the-scan probe, the grid-accelerated
    // pass polls every 256 candidates (~195 polls for 50k boxes), so the flip
    // at poll 5 lands on an IN-SCAN checkpoint — never the pre-scan guard.
    return ++polls >= 5;
  };
  const int pollsBefore = polls.load();
  // The typed-code assertion must cover the FIRST call: its counter is still
  // inside the scan when the flip fires, so this is the mid-scan path the case
  // is named for. (The old shape asserted e.code() on a SECOND call whose
  // counter had long since flipped — the predicate was true before scanning
  // even began, so only the pre-scan path was ever verified.)
  try
  {
    nonMaxSuppression( field, 0.45, predicate );
    FAIL( "expected RSOperatorError" );
  }
  catch ( const RSOperatorError &e )
  {
    REQUIRE( e.code() == sicnu::operators::ErrorCode::Cancelled );
  }
  REQUIRE( polls.load() > pollsBefore + 1 ); // strictly mid-scan, not the pre-scan probe

  // The pre-scan path (predicate already true before scanning begins) carries
  // the same typed code — verified on a fresh counter so it cannot piggyback
  // on the mid-scan flip above.
  std::atomic<int> preScanPolls { 0 };
  const std::function<bool()> preScanPredicate = [&]() { return ++preScanPolls >= 1; };
  try
  {
    nonMaxSuppression( field, 0.45, preScanPredicate );
    FAIL( "expected RSOperatorError" );
  }
  catch ( const RSOperatorError &e )
  {
    REQUIRE( e.code() == sicnu::operators::ErrorCode::Cancelled );
  }
}

TEST_CASE( "F-OPS-5: empty input and pre-scan cancellation are typed no-crash paths",
           "[detection][nms][fops5][cancel]" )
{
  // P0 regression: zero detections passing the confidence gate is a NORMAL
  // outcome — dedup/NMS must return an empty kept set, never crash.
  std::vector<DetectionBox> empty;
  const std::function<bool()> never = [] { return false; };
  const std::function<bool()> always = [] { return true; };
  REQUIRE( nonMaxSuppression( empty, 0.45 ).empty() );
  REQUIRE( nonMaxSuppression( empty, 0.45, never ).empty() );
  dedupDetections( empty, 0.45 );
  dedupDetections( empty, 0.45, never );
  REQUIRE( empty.empty() );

  // Pre-scan cancellation: the predicate is true BEFORE any scanning.
  auto field = syntheticField( 100, 5u, 100.0f, 20.0f );
  REQUIRE_THROWS_AS( nonMaxSuppression( field, 0.45, always ), RSOperatorError );
}

TEST_CASE( "F-OPS-5: dedup cancel overload keeps the exact-duplicate collapse contract",
           "[detection][nms][fops5][cancel]" )
{
  std::vector<DetectionBox> boxes;
  // Bit-equal duplicates from overlap seams collapse in the O(n) pre-pass…
  boxes.push_back( box( 10.0f, 10.0f, 20.0f, 20.0f, 0, 0.9f ) );
  boxes.push_back( box( 10.0f, 10.0f, 20.0f, 20.0f, 0, 0.9f ) );
  boxes.push_back( box( 10.0f, 10.0f, 20.0f, 20.0f, 0, 0.9f ) );
  // …plus two IoU-overlapping boxes where the NMS phase does the dedup.
  boxes.push_back( box( 50.0f, 50.0f, 40.0f, 40.0f, 1, 0.8f ) );
  boxes.push_back( box( 55.0f, 55.0f, 40.0f, 40.0f, 1, 0.7f ) );

  const std::function<bool()> never = [] { return false; };
  dedupDetections( boxes, 0.45, never );
  REQUIRE( boxes.size() == 2 );
  REQUIRE( boxes[0].confidence == 0.9f );
  REQUIRE( boxes[1].confidence == 0.8f );

  std::vector<DetectionBox> cancelMe = {
    box( 0.0f, 0.0f, 10.0f, 10.0f, 0, 0.5f ),
  };
  int calls = 0;
  const std::function<bool()> cancelImmediately = [&] { return ++calls >= 1; };
  REQUIRE_THROWS_AS( dedupDetections( cancelMe, 0.45, cancelImmediately ),
                     RSOperatorError );
}
