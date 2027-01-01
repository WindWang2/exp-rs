// test_c3_w3.cpp — OCR deep-audit wave 3, C3 (engine EN-14 shard, operators
// runtime). EN-14-F02/F05 are fixed in this track (tests first); EN-14-F06/F07
// are source-contract pins for earlier fixes. EN-14-F03 rides
// test_provider_http.cpp (delay-mode loopback fixture lives there);
// EN-14-F04 rides test_c1b_w3.cpp (the zonal fractional-band case names both
// IDs). Every TEST_CASE name carries its list-item ID.
#include <catch2/catch_test_macros.hpp>

#include <QFile>

#include <limits>
#include <string>
#include <vector>

#include "operators/runtime/detection_postprocess.h"
#include "operators/runtime/device_planner.h"

using sicnu::operators::runtime::DetectionBox;
using sicnu::operators::runtime::VramLedger;
using sicnu::operators::runtime::dedupDetections;

namespace
{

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

std::string sourceOf( const std::string &relative )
{
    const std::string path = std::string( CMAKE_SOURCE_DIR ) + "/" + relative;
    QFile file( QString::fromStdString( path ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QString::fromUtf8( file.readAll() ).toStdString();
}

} // namespace

TEST_CASE( "EN-14-F02: the unenforced VramLedger refuses estimates that would "
           "wrap the int reservation ledger",
           "[c3_w3][device_planner]" )
{
    // Capacity 0 = unenforced: admission is never refused for CAPACITY
    // reasons, but an estimate near INT_MAX must still be refused before the
    // int accumulation wraps — otherwise the occupancy ledger itself breaks
    // (reservedMb going negative / releases clamping at 0 while holders pile
    // up).
    sicnu::operators::runtime::VramLedger ledger;

    std::string why;
    const int huge = std::numeric_limits<int>::max();
    REQUIRE( ledger.tryReserve( 0, huge, "session-a", &why ) );
    CHECK( ledger.reservedMb( 0 ) == huge );

    // A second INT_MAX holder cannot be accounted in an int ledger — typed
    // refusal, ledger untouched.
    CHECK_FALSE( ledger.tryReserve( 0, huge, "session-b", &why ) );
    CHECK( ledger.reservedMb( 0 ) == huge );
    CHECK( why.find( "2147483647" ) != std::string::npos );

    // With INT_MAX already accounted, ANY further positive reservation
    // exceeds the int ledger's capacity — typed refusal, ledger untouched.
    CHECK_FALSE( ledger.tryReserve( 0, 64, "session-c", &why ) );
    CHECK( ledger.reservedMb( 0 ) == huge );

    // The honest ledger still releases exactly what it booked.
    ledger.release( 0, huge, "session-a" );
    CHECK( ledger.reservedMb( 0 ) == 0 );
    CHECK( ledger.tryReserve( 0, 64, "session-c", &why ) );
    CHECK( ledger.reservedMb( 0 ) == 64 );
}

TEST_CASE( "EN-14-F05: dedup keeps two distinct boxes whose quantized key "
           "collides (x=0 vs x=0.001) under an IoU threshold of 1.0",
           "[c3_w3][detection]" )
{
    // x=0.001 quantized to the dedup key equals x=0 (llround(0.1) == 0), but
    // their IoU is strictly below 1 — the NMS phase the collapse pass feeds
    // would keep BOTH. The collapse pass must only merge boxes that are
    // genuinely identical, never neighbors that merely quantize alike.
    std::vector<DetectionBox> boxes;
    boxes.push_back( box( 0.0f, 50.0f, 10.0f, 10.0f, 3, 0.9f ) );
    boxes.push_back( box( 0.001f, 50.0f, 10.0f, 10.0f, 3, 0.9f ) );
    dedupDetections( boxes, 1.0 );
    REQUIRE( boxes.size() == 2 );   // pre-fix: 1 (the near neighbor was dropped)

    // The exact-duplicate contract stays: bit-equal boxes still collapse.
    std::vector<DetectionBox> dupes;
    dupes.push_back( box( 10.0f, 10.0f, 20.0f, 20.0f, 0, 0.9f ) );
    dupes.push_back( box( 10.0f, 10.0f, 20.0f, 20.0f, 0, 0.9f ) );
    dedupDetections( dupes, 1.0 );
    CHECK( dupes.size() == 1 );
}

TEST_CASE( "EN-14-F06: multi-feed VRAM accounting feeds both the plan "
           "estimate and the engine admission (source contract)",
           "[c3_w3][inference_plan]" )
{
    // The planning fields exist to mirror the engine's admission math: the
    // plan derives batchWorkingSetMiB from the fed channel count and the
    // DECLARED output channels, and the engine's estimateExecution admits on
    // the same fed-channels basis (long double inPlanes). The pin holds the
    // two halves of that single vocabulary in place.
    const std::string plan =
        sourceOf( "src/operators/runtime/inference_plan.cpp" );
    CHECK( plan.find( "plan.batchWorkingSetMiB = plan.batchSize * windowBytes" )
           != std::string::npos );
    CHECK( plan.find( "TileInferenceEngine::declaredOutputChannels( model )" )
           != std::string::npos );
    CHECK( plan.find( "workingSetChannels" ) != std::string::npos );

    const std::string engine =
        sourceOf( "src/operators/runtime/tile_inference_engine.cpp" );
    CHECK( engine.find( "int fedChannels )" ) != std::string::npos );
    CHECK( engine.find( "long double inPlanes" ) != std::string::npos );
}

TEST_CASE( "EN-14-F07: HTTP session identity pins url, timeout and body "
           "limits (source contract)",
           "[c3_w3][model_runtime]" )
{
    // Two models with identical artifact bytes must NOT share a cached HTTP
    // session when their endpoint/timeout/body limits differ: the loading
    // contract identity folds exactly these knobs in (userinfo fingerprinted,
    // never observable).
    const std::string text =
        sourceOf( "src/operators/runtime/http_provider.cpp" );
    CHECK( text.find( "loadContractIdentity" ) != std::string::npos );
    CHECK( text.find( "|t:" ) != std::string::npos );
    CHECK( text.find( "|b:" ) != std::string::npos );
    CHECK( text.find( "userinfoFingerprint" ) != std::string::npos );
}
