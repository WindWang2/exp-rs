// test_simple_segmenter.cpp — Phase 10B Task 10B.3
//
// Tests for the fallback segmenter (Gaussian + quantize + connected components).
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "analysis/segmentation/rs_simple_segmenter.h"

#include <cmath>
#include <limits>

using Catch::Approx;

TEST_CASE( "SimpleSegmenter: uniform image produces single segment", "[segmentation][simple]" )
{
    // 8x8 image, all values = 100.0
    const int w = 8, h = 8;
    QVector<float> data( w * h, 100.0f );

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 16;
    params.minRegionSize = 10;

    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    REQUIRE( segMap.width() == w );
    REQUIRE( segMap.height() == h );
    // Uniform image → 1 segment
    REQUIRE( segMap.segmentCount() == 1 );
}

TEST_CASE( "SimpleSegmenter: checkerboard produces multiple segments", "[segmentation][simple]" )
{
    // 8x8 checkerboard: alternating 0 and 255
    const int w = 8, h = 8;
    QVector<float> data( w * h );
    for ( int r = 0; r < h; ++r )
        for ( int c = 0; c < w; ++c )
            data[r * w + c] = ( ( r + c ) % 2 == 0 ) ? 0.0f : 255.0f;

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3; // small kernel preserves checkerboard
    params.quantizeBins = 2;
    params.minRegionSize = 1; // don't merge

    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    // With small smoothing, should see more than 1 segment
    REQUIRE( segMap.segmentCount() > 1 );
}

TEST_CASE( "SimpleSegmenter: minRegionSize merges small regions", "[segmentation][simple]" )
{
    // Create image with one large region and one tiny region
    const int w = 10, h = 10;
    QVector<float> data( w * h, 100.0f );
    // Small 2x2 block with different value
    data[0] = 200.0f; data[1] = 200.0f;
    data[10] = 200.0f; data[11] = 200.0f;

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 2;   // coarse quantization preserves uniform regions
    params.minRegionSize = 50; // merge regions < 50 pixels

    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    // With high minRegionSize, small block should be merged → 1 segment
    REQUIRE( segMap.segmentCount() == 1 );
}

TEST_CASE( "SimpleSegmenter: nodata handling", "[segmentation][simple]" )
{
    const int w = 6, h = 6;
    QVector<float> data( w * h, 100.0f );
    // Set some pixels to nodata
    data[0] = -9999.0f;
    data[1] = -9999.0f;

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 8;
    params.minRegionSize = 5;

    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    // Nodata pixels should have label 0
    REQUIRE( segMap.labelAt( 0, 0 ) == 0 );
    REQUIRE( segMap.labelAt( 0, 1 ) == 0 );
    // Non-nodata pixels should have a segment
    REQUIRE( segMap.labelAt( 1, 1 ) != 0 );
}

TEST_CASE( "SimpleSegmenter: nodata boundary does not bleed into valid dynamic range (#336)", "[segmentation][simple]" )
{
    // 20x20 scene with two distinct valid regions (value 10 and value 200)
    // plus a border of -9999.0f nodata pixels.
    const int w = 20, h = 20;
    QVector<float> data( w * h, -9999.0f );
    for ( int r = 2; r < 18; ++r )
    {
        for ( int c = 2; c < 18; ++c )
        {
            data[r * w + c] = ( c < 10 ) ? 10.0f : 200.0f;
        }
    }

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 5;
    params.quantizeBins = 16;
    params.minRegionSize = 20;

    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    // Nodata border pixels must be labeled 0
    REQUIRE( segMap.labelAt( 0, 0 ) == 0 );
    REQUIRE( segMap.labelAt( 19, 19 ) == 0 );

    // Valid interior must resolve two distinct segments
    quint32 leftLabel = segMap.labelAt( 5, 5 );
    quint32 rightLabel = segMap.labelAt( 5, 15 );
    REQUIRE( leftLabel != 0 );
    REQUIRE( rightLabel != 0 );
    REQUIRE( leftLabel != rightLabel );
    REQUIRE( segMap.segmentCount() == 2 );
}

TEST_CASE( "SimpleSegmenter: multi-band segmentation", "[segmentation][simple]" )
{
    const int w = 6, h = 6, nBands = 3;
    QVector<float> band0( w * h, 50.0f );
    QVector<float> band1( w * h, 100.0f );
    QVector<float> band2( w * h, 150.0f );
    const float *bands[] = { band0.data(), band1.data(), band2.data() };

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 8;
    params.minRegionSize = 5;

    auto segMap = RsSimpleSegmenter::segmentMultiBand( bands, nBands, w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    // Uniform across all bands → 1 segment
    REQUIRE( segMap.segmentCount() == 1 );
}

TEST_CASE( "SimpleSegmenter: empty input returns empty map", "[segmentation][simple]" )
{
    RsSimpleSegmenter::Params params;
    auto segMap = RsSimpleSegmenter::segment( nullptr, 0, 0, -9999.0f, params );
    REQUIRE( segMap.isEmpty() );
}

// ADR 0060 — operator callers drive cancel/progress through RSOperatorContext
// hooks; the segmenter must honor them.

TEST_CASE( "SimpleSegmenter: cancel before work returns empty map", "[segmentation][simple]" )
{
    const int w = 8, h = 8;
    QVector<float> data( w * h, 100.0f );

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 16;
    params.minRegionSize = 10;

    bool cancel = true;
    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params,
                                              [&cancel]() { return cancel; } );
    REQUIRE( segMap.isEmpty() );
}

TEST_CASE( "SimpleSegmenter: cancel after quantization returns empty map", "[segmentation][simple]" )
{
    const int w = 512, h = 512;
    QVector<float> data( w * h );
    for ( int i = 0; i < data.size(); ++i )
        data[i] = ( i % 2 == 0 ) ? 0.0f : 255.0f;

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 2;
    params.minRegionSize = 1;

    // Polls: start (1), after smoothing (2), after quantization/masking (3).
    int polls = 0;
    auto segMap = RsSimpleSegmenter::segment(
        data.data(), w, h, -9999.0f, params,
        [&polls]() { return ++polls >= 3; } );
    REQUIRE( segMap.isEmpty() );
    REQUIRE( polls == 3 );
}

TEST_CASE( "SimpleSegmenter: cancel during connected components returns empty map", "[segmentation][simple]" )
{
    // 512x512 checkerboard — enough work that the connected-components scan
    // reaches its first fine-grained cancellation poll.
    const int w = 512, h = 512;
    QVector<float> data( w * h );
    for ( int i = 0; i < data.size(); ++i )
        data[i] = ( i % 2 == 0 ) ? 0.0f : 255.0f;

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 2;
    params.minRegionSize = 1;

    // The fourth poll is the first one inside connected-components labeling.
    int polls = 0;
    auto segMap = RsSimpleSegmenter::segment(
        data.data(), w, h, -9999.0f, params,
        [&polls]() { return ++polls >= 4; } );
    REQUIRE( segMap.isEmpty() );
    REQUIRE( polls == 4 );
}

TEST_CASE( "SimpleSegmenter: progress hook covers the full range", "[segmentation][simple]" )
{
    const int w = 8, h = 8;
    QVector<float> data( w * h, 100.0f );

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 16;
    params.minRegionSize = 10;

    float first = -1.0f, last = -1.0f;
    int calls = 0;
    auto segMap = RsSimpleSegmenter::segment(
        data.data(), w, h, -9999.0f, params, {},
        [&]( float f ) {
            if ( calls == 0 )
                first = f;
            last = f;
            ++calls;
        } );
    REQUIRE( !segMap.isEmpty() );
    REQUIRE( calls >= 2 );
    REQUIRE( first == Approx( 0.0f ) );
    REQUIRE( last == Approx( 1.0f ) );
}

TEST_CASE( "SimpleSegmenter: multi-band progress is scaled to the whole call", "[segmentation][simple]" )
{
    const int w = 6, h = 6, nBands = 2;
    QVector<float> band0( w * h, 50.0f );
    QVector<float> band1( w * h, 150.0f );
    const float *bands[] = { band0.data(), band1.data() };

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 8;
    params.minRegionSize = 5;

    QVector<float> progress;
    auto segMap = RsSimpleSegmenter::segmentMultiBand(
        bands, nBands, w, h, -9999.0f, params, {},
        [&]( float f ) { progress.push_back( f ); } );
    REQUIRE( !segMap.isEmpty() );
    REQUIRE( progress.size() >= 4 );
    REQUIRE( progress.first() == Approx( 0.0f ) );
    REQUIRE( progress.last() == Approx( 1.0f ) );
    for ( int i = 1; i < progress.size(); ++i )
        REQUIRE( progress[i] >= progress[i - 1] );
    int firstBandEnd = -1;
    int secondBandEnd = -1;
    for ( int i = 0; i < progress.size(); ++i )
    {
        if ( firstBandEnd < 0 && progress[i] == Approx( 0.35f ) )
            firstBandEnd = i;
        if ( secondBandEnd < 0 && progress[i] == Approx( 0.6f ) )
            secondBandEnd = i;
    }
    REQUIRE( firstBandEnd > 0 );
    REQUIRE( secondBandEnd > firstBandEnd );
}

TEST_CASE( "SimpleSegmenter: a single +/-Inf pixel must not collapse the scene (Inf governance, R10-A/AN-5)", "[segmentation][simple][r10a]" )
{
    // Four 8-column staircases with one poisoned pixel: the +/-Inf sample must
    // be voided exactly like NaN (rs_multires_segmenter discipline). Today a
    // single +Inf folds into vmax, scale becomes 0, and the whole image
    // collapses into one segment — a silent, "valid-looking" output.
    const int w = 32, h = 32;
    QVector<float> data( w * h );
    for ( int r = 0; r < h; ++r )
        for ( int c = 0; c < w; ++c )
            data[r * w + c] = static_cast<float>( 10 + ( c / 8 ) * 40 );
    data[7 * w + 7] = std::numeric_limits<float>::infinity();

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 3;
    params.quantizeBins = 8;
    params.minRegionSize = 10;

    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    REQUIRE( segMap.segmentCount() >= 4 );
    REQUIRE( segMap.labelAt( 7, 7 ) == 0 );
}

TEST_CASE( "SimpleSegmenter: minRegionSize honors 8-connectivity for diagonal-only contact (R10-A/AN-6)", "[segmentation][simple][r10a]" )
{
    // Two 25-px blocks touching only diagonally; every orthogonal neighbour
    // is nodata. The CC phase is 8-connected, so the merge phase must be too,
    // or both regions survive below the promised minRegionSize and the
    // fixpoint loop burns 32 full-image passes for nothing. No smoothing
    // (kernel < 3 skips the filter): a smoothed corner blurs a grey bridge
    // between the blocks and merges them for the wrong reason.
    const int w = 12, h = 12;
    QVector<float> data( w * h, -9999.0f );
    for ( int r = 1; r <= 5; ++r )
        for ( int c = 1; c <= 5; ++c )
            data[r * w + c] = 10.0f;
    for ( int r = 6; r <= 10; ++r )
        for ( int c = 6; c <= 10; ++c )
            data[r * w + c] = 200.0f;

    RsSimpleSegmenter::Params params;
    params.smoothKernel = 0;
    params.quantizeBins = 2;
    params.minRegionSize = 26;

    auto segMap = RsSimpleSegmenter::segment( data.data(), w, h, -9999.0f, params );

    REQUIRE( !segMap.isEmpty() );
    for ( int r = 0; r < h; ++r )
        for ( int c = 0; c < w; ++c )
            if ( data[r * w + c] != -9999.0f )
            {
                const quint32 label = segMap.labelAt( r, c );
                CAPTURE( r, c, label );
                REQUIRE( segMap.pixelCount( label ) >= 26 );
            }
}
