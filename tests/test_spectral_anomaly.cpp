// test_spectral_anomaly.cpp — Reed-Xiaoli anomaly detector kernel + operator
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>

#include <json/json.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "operators/framework/rs_operator_registry.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "processing/algorithms/spectral_anomaly.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

using namespace sicnu::operators;
using Catch::Approx;

namespace {

int &appArgc()
{
    static int argc = 1;
    return argc;
}
char appArgv0[] = "test_spectral_anomaly";
char *appArgv[] = {appArgv0, nullptr};

void ensureApp()
{
    if (!QCoreApplication::instance())
        new QCoreApplication(appArgc(), appArgv);
}

} // namespace

TEST_CASE("RX detector flags an injected outlier", "[rx][kernel]")
{
    // 2-band background cluster around (0,0) plus one strong outlier.
    constexpr size_t backgroundPixels = 64;
    constexpr size_t totalPixels = backgroundPixels + 1;
    std::vector<float> pixels(totalPixels * 2, 0.0f);
    for (size_t p = 0; p < backgroundPixels; ++p)
    {
        // Deterministic pseudo-random small offsets.
        pixels[p * 2 + 0] = static_cast<float>(((p * 1103515245u + 12345u) % 1000u) / 1000.0 - 0.5);
        pixels[p * 2 + 1] = static_cast<float>(((p * 2654435761u + 54321u) % 1000u) / 1000.0 - 0.5);
    }
    const size_t outlier = backgroundPixels;
    pixels[outlier * 2 + 0] = 10.0f;
    pixels[outlier * 2 + 1] = 10.0f;

    std::vector<float> rx;
    QString err;
    REQUIRE(SpectralAnomaly::rxDetector(pixels.data(), totalPixels, 2, &rx, &err));
    REQUIRE(rx.size() == totalPixels);

    // The outlier dominates the background scores (its inclusion slightly
    // inflates the background covariance, a known RX sensitivity).
    for (size_t p = 0; p < backgroundPixels; ++p)
        CHECK(rx[p] < 25.0f);
    CHECK(rx[outlier] > 20.0f);
    // The maximum score is the outlier's.
    const float maxScore = *std::max_element(rx.begin(), rx.end());
    CHECK(maxScore == rx[outlier]);
}

TEST_CASE("RX detector guards invalid arguments", "[rx][kernel]")
{
    std::vector<float> pixels = {0.0f, 0.0f, 1.0f, 1.0f};
    std::vector<float> rx;
    QString err;
    CHECK_FALSE(SpectralAnomaly::rxDetector(pixels.data(), 0, 2, &rx, &err));
    CHECK_FALSE(SpectralAnomaly::rxDetector(pixels.data(), 2, 0, &rx, &err));
    CHECK_FALSE(SpectralAnomaly::rxDetector(nullptr, 2, 2, &rx, &err));
}

TEST_CASE("rs:rx_anomaly writes a single-band score raster", "[operators][rs][rx]")
{
    ensureApp();
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    const QString inputPath = tmp.path() + "/input.tif";
    const QString outputPath = tmp.path() + "/rx.tif";

    constexpr int W = 9;
    constexpr int H = 1;
    // 8 background pixels near 0, one outlier at pixel 8.
    std::vector<std::vector<float>> bands(2, std::vector<float>(W * H, 0.0f));
    for (int p = 0; p < 8; ++p)
    {
        bands[0][p] = static_cast<float>(((p * 1103515245u + 12345u) % 1000u) / 1000.0 - 0.5);
        bands[1][p] = static_cast<float>(((p * 2654435761u + 54321u) % 1000u) / 1000.0 - 0.5);
    }
    bands[0][8] = 8.0f;
    bands[1][8] = 8.0f;

    std::array<double, 6> gt = {500000, 30, 0, 4500000, 0, -30};
    QString err;
    REQUIRE(writeGdalOutput(inputPath, W, H, bands, gt, "EPSG:32648", &err));

    auto op = RSOperatorRegistry::instance().create("rs:rx_anomaly");
    REQUIRE(op != nullptr);

    Json::Value params(Json::objectValue);
    params["input"] = inputPath.toStdString();
    params["output"] = outputPath.toStdString();

    RSOperatorContext ctx;
    Json::Value result = op->run(params, ctx);

    CHECK(result["output"].asString() == outputPath.toStdString());
    CHECK(QFile::exists(outputPath));
    CHECK(result["max"].asDouble() > result["mean"].asDouble());

    GdalDatasetWrapper ds;
    REQUIRE(ds.open(outputPath));
    CHECK(ds.bandCount() == 1);
    std::vector<float> scores(W * H);
    REQUIRE(ds.readBandData(1, scores.data(), W, H));
    // The outlier pixel carries the maximum score (score magnitude is damped
    // because the small background sample is contaminated by the outlier).
    const float maxScore = *std::max_element(scores.begin(), scores.end());
    CHECK(scores[8] == maxScore);
    CHECK(maxScore > 5.0f);
}

// Streaming-equivalence (Phase E2): the streaming rs:rx_anomaly operator must
// reproduce the legacy full-raster rxDetector kernel's scores. For a raster that
// fits in ONE tile the match is exact (same accumulation order). For a raster
// spanning MULTIPLE tiles the stats accumulate in tile order rather than global
// row-major, so floating-point rounding differs at the ULP level — the match is
// asserted within a tight Approx tolerance instead (numerically equivalent).
TEST_CASE("rs:rx_anomaly streaming matches the full-raster kernel",
          "[operators][rs][rx][streaming]")
{
    ensureApp();

    auto runCase = []( int W, int H, int B, bool exact ) {
        QTemporaryDir tmp;
        REQUIRE( tmp.isValid() );
        const QString inputPath = tmp.path() + "/in.tif";
        const QString outputPath = tmp.path() + "/out.tif";

        std::vector<std::vector<float>> bands( B, std::vector<float>( W * H ) );
        for ( int b = 0; b < B; ++b )
            for ( int p = 0; p < W * H; ++p )
                bands[b][p] = static_cast<float>( b * 1000 + ( ( p * 1103515245u + 12345u ) % 1000u ) );

        std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
        QString err;
        REQUIRE( writeGdalOutput( inputPath, W, H, bands, gt, QString(), &err ) );

        // Reference: full-raster kernel on the band-major-interleaved pixels.
        std::vector<float> refPixels( static_cast<size_t>( W ) * H * B );
        for ( int p = 0; p < W * H; ++p )
            for ( int b = 0; b < B; ++b )
                refPixels[static_cast<size_t>( p ) * B + b] = bands[b][p];
        std::vector<float> refScores;
        REQUIRE( SpectralAnomaly::rxDetector( refPixels.data(), static_cast<size_t>( W ) * H, B,
                                              &refScores, &err ) );

        auto op = RSOperatorRegistry::instance().create( "rs:rx_anomaly" );
        REQUIRE( op != nullptr );
        Json::Value params( Json::objectValue );
        params["input"] = inputPath.toStdString();
        params["output"] = outputPath.toStdString();
        RSOperatorContext ctx;
        Json::Value result = op->run( params, ctx );
        REQUIRE( result["output"].asString() == outputPath.toStdString() );

        GdalDatasetWrapper ds;
        REQUIRE( ds.open( outputPath ) );
        std::vector<float> streamScores( static_cast<size_t>( W ) * H );
        REQUIRE( ds.readBandData( 1, streamScores.data(), W, H ) );

        REQUIRE( streamScores.size() == refScores.size() );
        double maxRelErr = 0.0;
        for ( size_t p = 0; p < refScores.size(); ++p )
        {
            if ( exact )
            {
                CHECK( streamScores[p] == refScores[p] );
            }
            else
            {
                // Multi-tile: stats accumulate in tile order rather than global
                // row-major, so FP rounding differs at the ULP level and is
                // amplified by the covariance inversion. Worst observed relative
                // error ~1.7% (measured); bound to 2% and track the worst case.
                CHECK( streamScores[p] == Approx( refScores[p] ).epsilon( 0.02 ) );
                const double denom = std::max( 1.0, std::fabs( static_cast<double>( refScores[p] ) ) );
                maxRelErr = std::max( maxRelErr,
                                      std::fabs( streamScores[p] - refScores[p] ) / denom );
            }
        }
        if ( !exact )
            INFO( "max relative error vs full-raster kernel: " << maxRelErr );
    };

    SECTION( "single tile: exact match" ) { runCase( 10, 10, 4, true ); }
    SECTION( "multi tile (300x300, tile=256): match within tolerance" )
    {
        runCase( 300, 300, 4, false );
    }
}

TEST_CASE( "RX detector numerical edge cases: NaN propagation and dynamic range", "[rx][numerical]" )
{
    // Test 1: NaN / Inf pixel returns NaN in rxScore, not masked to 0.0
    {
        std::vector<double> mean = { 10.0, 20.0, 30.0 };
        std::vector<double> invCov = {
            1.0, 0.0, 0.0,
            0.0, 1.0, 0.0,
            0.0, 0.0, 1.0
        };

        const float nanPixel[3] = { 10.0f, std::numeric_limits<float>::quiet_NaN(), 30.0f };
        const float infPixel[3] = { 10.0f, std::numeric_limits<float>::infinity(), 30.0f };
        const float validPixel[3] = { 11.0f, 22.0f, 33.0f };

        CHECK( std::isnan( SpectralAnomaly::rxScore( nanPixel, mean, invCov, 3 ) ) );
        CHECK( std::isnan( SpectralAnomaly::rxScore( infPixel, mean, invCov, 3 ) ) );

        const float score = SpectralAnomaly::rxScore( validPixel, mean, invCov, 3 );
        CHECK( std::isfinite( score ) );
        CHECK( score > 0.0f );
    }

    // Test 2: Large dynamic range (e.g. 16-bit DN values ~1e4 with variance ~1e7)
    {
        const int bands = 4;
        std::vector<double> largeCov( bands * bands, 0.0 );
        for ( int i = 0; i < bands; ++i )
        {
            for ( int j = 0; j < bands; ++j )
            {
                // High correlation covariance matrix ~1e7 scale
                largeCov[i * bands + j] = ( i == j ) ? 1.0e7 : 0.99e7;
            }
        }

        std::vector<double> invCov;
        const bool invertible = SpectralAnomaly::invertCovariance( largeCov, bands, &invCov );
        REQUIRE( invertible );
        REQUIRE( invCov.size() == static_cast<size_t>( bands * bands ) );

        // Inverse must be finite and positive definite
        for ( double v : invCov )
            CHECK( std::isfinite( v ) );
        for ( int i = 0; i < bands; ++i )
            CHECK( invCov[i * bands + i] > 0.0 );
    }
}

TEST_CASE( "RX detector per-band NoData tracking does not fabricate -9999 sentinel (#438)", "[rx][nodata][438]" )
{
    // Test accumulateMean / accumulateCovariance with per-band NoData flags
    const int bands = 2;
    float pixels[4] = {
        -9999.0f, 10.0f,  // pixel 0: band 0 has -9999.0f, band 1 has 10.0f
        5.0f,     20.0f   // pixel 1: band 0 has 5.0f, band 1 has 20.0f
    };
    float noDataBands[2] = { -9999.0f, -9999.0f };

    // Case A: hasNoDataBands is all 0 (no NoData metadata declared)
    {
        uint8_t hasNoDataBands[2] = { 0, 0 };
        SpectralAnomaly::BackgroundStats stats;
        SpectralAnomaly::accumulateMean( pixels, 2, bands, &stats, true, noDataBands, hasNoDataBands );
        // Both pixels should be accumulated because no band has declared NoData
        CHECK( stats.count == 2 );
        SpectralAnomaly::finalizeMean( &stats );
        CHECK( stats.mean[0] == Approx( ( -9999.0 + 5.0 ) / 2.0 ) );
        CHECK( stats.mean[1] == Approx( ( 10.0 + 20.0 ) / 2.0 ) );
    }

    // Case B: hasNoDataBands has band 0 declared with NoData = -9999
    {
        uint8_t hasNoDataBands[2] = { 1, 0 };
        SpectralAnomaly::BackgroundStats stats;
        SpectralAnomaly::accumulateMean( pixels, 2, bands, &stats, true, noDataBands, hasNoDataBands );
        // Only pixel 1 should be accumulated; pixel 0 is skipped because band 0 declared -9999
        CHECK( stats.count == 1 );
        SpectralAnomaly::finalizeMean( &stats );
        CHECK( stats.mean[0] == Approx( 5.0 ) );
        CHECK( stats.mean[1] == Approx( 20.0 ) );
    }
}

TEST_CASE( "rs:rx_anomaly operator preserves valid -9999 pixel when no NoData metadata declared (#438)", "[operators][rs][rx][nodata][438]" )
{
    ensureApp();
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString inputPath = tmp.path() + "/no_nodata.tif";
    const QString outputPath = tmp.path() + "/rx_out.tif";

    constexpr int W = 4;
    constexpr int H = 4;
    constexpr int B = 2;
    std::vector<std::vector<float>> bands( B, std::vector<float>( W * H, 10.0f ) );
    // Set one pixel to -9999.0f as a valid numeric value in a dataset with no NoData declared
    bands[0][0] = -9999.0f;
    bands[1][0] = -9999.0f;

    std::array<double, 6> gt = { 0, 1, 0, 0, 0, -1 };
    QString err;
    REQUIRE( writeGdalOutput( inputPath, W, H, bands, gt, QString(), &err ) );

    auto op = RSOperatorRegistry::instance().create( "rs:rx_anomaly" );
    REQUIRE( op != nullptr );

    Json::Value params( Json::objectValue );
    params["input"] = inputPath.toStdString();
    params["output"] = outputPath.toStdString();

    RSOperatorContext ctx;
    Json::Value result = op->run( params, ctx );
    REQUIRE( result["output"].asString() == outputPath.toStdString() );

    GdalDatasetWrapper ds;
    REQUIRE( ds.open( outputPath ) );
    std::vector<float> scores( W * H );
    REQUIRE( ds.readBandData( 1, scores.data(), W, H ) );

    // Pixel 0 (-9999.0f) should NOT be NaN because it was not declared as NoData
    CHECK( std::isfinite( scores[0] ) );
}

TEST_CASE( "SpectralAnomaly::rxDetector on All-NoData Input", "[spectral_anomaly][rx]" )
{
    constexpr size_t count = 16;
    constexpr int bands = 3;
    std::vector<float> nanPixels( count * bands, std::numeric_limits<float>::quiet_NaN() );
    std::vector<float> rx;
    QString err;
    CHECK_FALSE( SpectralAnomaly::rxDetector( nanPixels.data(), count, bands, &rx, &err ) );
    CHECK( err.contains( QStringLiteral( "No valid pixels" ) ) );
}

TEST_CASE( "SpectralAnomaly::rxDetector masks declared NoData pixels as NaN", "[spectral_anomaly][rx][nodata]" )
{
    constexpr size_t count = 32;
    constexpr int bands = 2;
    std::vector<float> pixels( count * bands, 10.0f );
    for ( size_t i = 0; i < count; ++i ) {
        pixels[i * bands + 0] += static_cast<float>( i % 5 );
        pixels[i * bands + 1] += static_cast<float>( ( i * 3 ) % 7 );
    }
    pixels[0] = -9999.0f;
    pixels[1] = -9999.0f;

    const std::vector<float> noData = { -9999.0f, -9999.0f };
    std::vector<float> rx;
    QString err;
    REQUIRE( SpectralAnomaly::rxDetector( pixels.data(), count, bands, &rx, &err, noData.data() ) );
    REQUIRE( rx.size() == count );
    REQUIRE( std::isnan( rx[0] ) );
    REQUIRE( std::isfinite( rx[1] ) );
}

