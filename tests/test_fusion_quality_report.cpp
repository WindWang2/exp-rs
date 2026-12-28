// tests/test_fusion_quality_report.cpp — F15 Package F oracle tests.
//
// Independent truths: identical bands give Q=1, ratios 1, ERGAS=0, RASE=0;
// a constant additive distortion shifts the mean ratio by offset/mean; a
// linear contrast stretch scales the std ratio — all hand-derivable.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "processing/algorithms/fusion_quality_report.h"

#include <json/json.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>
#include <csignal>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#if defined( Q_OS_UNIX )
#include <sys/resource.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace rs::fusion;
using Catch::Approx;

namespace {

struct Bands
{
    std::vector<std::vector<float>> storage;
    std::vector<const float *> ptrs;

    const float *add( const std::vector<float> &v )
    {
        storage.push_back( v );
        ptrs.push_back( storage.back().data() );
        return storage.back().data();
    }
};

std::vector<float> ramp( int n, double a, double b )
{
    std::vector<float> v( static_cast<size_t>( n ) );
    for ( int i = 0; i < n; ++i )
        v[static_cast<size_t>( i )] = static_cast<float>( a + ( b - a ) * i / std::max( 1, n - 1 ) );
    return v;
}

Json::Value parse( const std::string &json )
{
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errs;
    std::istringstream stream( json );
    REQUIRE( Json::parseFromStream( builder, stream, &root, &errs ) );
    return root;
}

} // namespace

TEST_CASE( "FusionQuality: identical bands pass with unit indices",
           "[processing][mosaic][fusion-quality]" )
{
    const int n = 64;
    Bands ref;
    ref.add( ramp( n, 0.0, 100.0 ) );
    Bands fus;
    fus.add( ramp( n, 0.0, 100.0 ) );

    FusionQualityThresholds t;
    const auto report = evaluateFusionQuality( fus.ptrs, ref.ptrs, n, 1, 1.0, t );
    CHECK( report.qIndex == Approx( 1.0 ).margin( 1e-9 ) );
    CHECK( report.ergas == Approx( 0.0 ).margin( 1e-9 ) );
    CHECK( report.rase == Approx( 0.0 ).margin( 1e-9 ) );
    CHECK( report.meanRatio[0] == Approx( 1.0 ).margin( 1e-9 ) );
    CHECK( report.stdRatio[0] == Approx( 1.0 ).margin( 1e-9 ) );
    CHECK( report.meanCc == Approx( 1.0 ).margin( 1e-9 ) );
    CHECK( report.passed );
    CHECK( report.violations.empty() );
}

TEST_CASE( "FusionQuality: additive distortion shifts the mean ratio and fails the guard",
           "[processing][mosaic][fusion-quality]" )
{
    const int n = 128;
    Bands ref;
    const auto r = ramp( n, 20.0, 120.0 );
    ref.add( r );
    Bands fus;
    fus.add( ramp( n, 25.0, 125.0 ) ); // constant +5 distortion

    const auto report = evaluateFusionQuality( fus.ptrs, ref.ptrs, n, 1, 1.0 );
    // mean(degraded) = mean(ref) + 5 -> ratio = 1 + 5/70.
    CHECK( report.meanRatio[0] == Approx( 1.0 + 5.0 / 70.0 ).margin( 1e-6 ) );
    // Std identical under a pure offset.
    CHECK( report.stdRatio[0] == Approx( 1.0 ).margin( 1e-6 ) );
    CHECK_FALSE( report.passed );
    REQUIRE_FALSE( report.violations.empty() );
    bool hasMeanRatioViolation = false;
    for ( const std::string &v : report.violations )
        if ( v.find( "mean ratio" ) != std::string::npos )
            hasMeanRatioViolation = true;
    CHECK( hasMeanRatioViolation );
}

TEST_CASE( "FusionQuality: contrast stretch scales the std ratio",
           "[processing][mosaic][fusion-quality]" )
{
    const int n = 256;
    Bands ref;
    ref.add( ramp( n, 0.0, 80.0 ) );
    Bands fus;
    fus.add( ramp( n, 0.0, 96.0 ) ); // ×1.2 stretch -> std ratio 1.2

    const auto report = evaluateFusionQuality( fus.ptrs, ref.ptrs, n, 1, 1.0 );
    CHECK( report.stdRatio[0] == Approx( 1.2 ).margin( 1e-6 ) );
    CHECK( report.meanRatio[0] == Approx( 1.2 ).margin( 1e-6 ) );
    CHECK_FALSE( report.passed );
}

TEST_CASE( "FusionQuality: degenerate inputs produce violations, not exceptions",
           "[processing][mosaic][fusion-quality]" )
{
    Bands a, b;
    a.add( ramp( 16, 0, 1 ) );
    b.add( ramp( 16, 0, 1 ) );
    b.add( ramp( 16, 0, 1 ) );
    auto report = evaluateFusionQuality( a.ptrs, b.ptrs, 16, 1, 1.0 );
    CHECK_FALSE( report.passed );
    CHECK( report.violations[0].find( "band count" ) != std::string::npos );

    Bands empty;
    report = evaluateFusionQuality( {}, empty.ptrs, 16, 1, 1.0 );
    CHECK_FALSE( report.passed );
    CHECK( report.violations[0].find( "no bands" ) != std::string::npos );

    report = evaluateFusionQuality( a.ptrs, a.ptrs, 0, 10, 1.0 );
    CHECK_FALSE( report.passed );
    CHECK( report.violations[0].find( "dimensions" ) != std::string::npos );
}

TEST_CASE( "FusionQuality: Q index is sensitive to structural change",
           "[processing][mosaic][fusion-quality]" )
{
    const int n = 128;
    Bands ref;
    ref.add( ramp( n, 0.0, 50.0 ) );
    Bands fus;
    // Half-amplitude copy: correlated but not identical -> 0 < Q < 1.
    const auto half = ramp( n, 0.0, 25.0 );
    fus.add( half );
    const auto report = evaluateFusionQuality( fus.ptrs, ref.ptrs, n, 1, 1.0 );
    CHECK( report.qIndex > 0.1 );
    CHECK( report.qIndex < 0.999 );
}

TEST_CASE( "FusionQuality: identical constant bands have neutral contrast",
           "[processing][mosaic][fusion-quality]" )
{
    const std::vector<float> constant( 64, 300.0f );

    FusionQualityAccumulator acc;
    acc.beginBand( 300.0 );
    acc.addWindow( constant.data(), constant.data(), 8, 8 );
    acc.endBand();

    const auto report = acc.finalize( 1, 8, 8, 1.0 );
    CHECK( report.stdRatio[0] == Approx( 1.0 ).margin( 1e-9 ) );
    CHECK( report.meanRatio[0] == Approx( 1.0 ).margin( 1e-9 ) );
    CHECK( report.passed );
    CHECK( report.violations.empty() );
}

TEST_CASE( "FusionQuality: streaming Q is invariant to 8-aligned tiling",
           "[processing][mosaic][fusion-quality]" )
{
    constexpr int w = 16;
    constexpr int h = 16;
    std::vector<float> ref( static_cast<size_t>( w ) * h, 2.0f );
    std::vector<float> fused( ref.size(), 2.0f );
    for ( int y = 0; y < h; ++y )
    {
        for ( int x = 0; x < w; ++x )
        {
            const size_t i = static_cast<size_t>( y ) * w + x;
            ref[i] = 2.0f + 0.03f * static_cast<float>( ( x * 7 + y * 11 ) % 13 );
            fused[i] = ref[i] + 0.02f * static_cast<float>( ( x * 5 + y * 3 ) % 7 ) - 0.06f;
        }
    }
    // One high-dynamic-range pixel in the bottom-right tile. Q's stabilizers
    // must use that whole-band reference range even when the report is fed in
    // tiles; otherwise the top-left tile is scored with a different scale.
    ref[static_cast<size_t>( 15 ) * w + 15] = 100.0f;
    fused[static_cast<size_t>( 15 ) * w + 15] = 98.0f;

    FusionQualityAccumulator whole;
    whole.beginBand( 100.0 );
    whole.addWindow( fused.data(), ref.data(), w, h );
    whole.endBand();
    const auto wholeReport = whole.finalize( 1, w, h, 1.0 );

    FusionQualityAccumulator tiled;
    tiled.beginBand( 100.0 );
    for ( int ty = 0; ty < h; ty += 8 )
    {
        for ( int tx = 0; tx < w; tx += 8 )
        {
            std::vector<float> rt( 64 ), ft( 64 );
            for ( int y = 0; y < 8; ++y )
                for ( int x = 0; x < 8; ++x )
                {
                    const size_t src = static_cast<size_t>( ty + y ) * w + tx + x;
                    const size_t dst = static_cast<size_t>( y ) * 8 + x;
                    rt[dst] = ref[src];
                    ft[dst] = fused[src];
                }
            tiled.addWindow( ft.data(), rt.data(), 8, 8 );
        }
    }
    tiled.endBand();
    const auto tiledReport = tiled.finalize( 1, w, h, 1.0 );

    CHECK( tiledReport.qIndex == Approx( wholeReport.qIndex ).margin( 1e-12 ) );
}

TEST_CASE( "FusionQuality: streaming Q skips windows with no valid pixels",
           "[processing][mosaic][fusion-quality]" )
{
    const std::vector<float> valid = ramp( 128, 20.0, 120.0 );
    const std::vector<float> noData( 128, std::numeric_limits<float>::quiet_NaN() );

    FusionQualityAccumulator acc;
    acc.beginBand( 120.0 );
    acc.addWindow( valid.data(), valid.data(), 16, 8 );
    acc.addWindow( noData.data(), noData.data(), 16, 8 );
    acc.endBand();

    const auto report = acc.finalize( 1, 16, 16, 1.0 );
    CHECK( report.qIndex == Approx( 1.0 ).margin( 1e-6 ) );
    CHECK( report.passed );
}

TEST_CASE( "FusionQuality: JSON artifact has fixed schema and round-trips",
           "[processing][mosaic][fusion-quality]" )
{
    const int n = 64;
    Bands ref;
    ref.add( ramp( n, 0.0, 100.0 ) );
    Bands fus;
    fus.add( ramp( n, 0.0, 100.0 ) );
    const auto report = evaluateFusionQuality( fus.ptrs, ref.ptrs, n, 1, 1.0 );

    const std::string json = report.toJson();
    const Json::Value root = parse( json );
    CHECK( root["schema"].asString() == "exp-rs/fusion-quality-report@1" );
    CHECK( root["wald"].isMember( "ergas" ) );
    CHECK( root["indices"].isMember( "q" ) );
    CHECK( root["spectralDistortion"]["meanRatio"].size() == 1u );
    CHECK( root["verdict"]["passed"].asBool() );

    // Field order is deterministic: two serializations are byte-identical.
    CHECK( json == report.toJson() );
}

TEST_CASE( "FusionQuality: atomic report write never leaves a truncated file",
           "[processing][mosaic][fusion-quality]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string path = dir.filePath( QStringLiteral( "report.json" ) ).toStdString();

    std::string err;
    REQUIRE( writeTextFileAtomic( path, "{\"a\":1}", &err ) );
    {
        QFile f( QString::fromStdString( path ) );
        REQUIRE( f.open( QIODevice::ReadOnly ) );
        CHECK( f.readAll() == QByteArray( "{\"a\":1}" ) );
        f.close();
    }

    // Overwrite with longer content: readers must see the full new file.
    REQUIRE( writeTextFileAtomic( path, std::string( 5000, 'x' ), &err ) );
    {
        QFile f( QString::fromStdString( path ) );
        REQUIRE( f.open( QIODevice::ReadOnly ) );
        CHECK( f.size() == 5000 );
        CHECK( f.read( 4 ) == QByteArray( "xxxx" ) );
        f.close();
    }

    // Unwritable directory fails with a message.
    CHECK_FALSE( writeTextFileAtomic( "/nonexistent-dir-xyz/report.json", "{}", &err ) );
    CHECK_FALSE( err.empty() );

#if defined( Q_OS_UNIX )
    // Inject a real mid-write failure in a child process: RLIMIT_FSIZE makes
    // the 5 KiB payload impossible after the stable 16-byte artifact exists.
    // A truncate+write implementation can return false but still leaves the
    // target truncated; the atomic contract must preserve the old bytes and
    // clean the sibling temporary file.
    const std::string stableBytes( "{\"stable\":true}" );
    REQUIRE( writeTextFileAtomic( path, stableBytes, &err ) );
    const pid_t child = fork();
    REQUIRE( child >= 0 );
    if ( child == 0 )
    {
        // POSIX otherwise kills the writer with SIGXFSZ before the short-write
        // error path can run; ignore it in the child so this tests cleanup,
        // not signal disposition.
        std::signal( SIGXFSZ, SIG_IGN );
        // TE-06-F06: after fork() with Qt/QGIS background threads the child
        // may inherit held locks and deadlock inside non-async-signal-safe
        // code. SIGALRM's default disposition kills the process without
        // running any user code -> parent waitpid never hangs forever, and
        // WIFEXITED below fails the test cleanly.
        ::alarm( 10 );
        rlimit limit{};
        limit.rlim_cur = 1024;
        limit.rlim_max = 1024;
        if ( setrlimit( RLIMIT_FSIZE, &limit ) != 0 )
            _exit( 90 );
        std::string childError;
        const bool wrote = writeTextFileAtomic( path, std::string( 5000, 'y' ), &childError );
        _exit( wrote ? 91 : 0 );
    }
    int childStatus = 0;
    REQUIRE( waitpid( child, &childStatus, 0 ) == child );
    REQUIRE( WIFEXITED( childStatus ) );
    CHECK( WEXITSTATUS( childStatus ) == 0 );

    QFile after( QString::fromStdString( path ) );
    REQUIRE( after.open( QIODevice::ReadOnly ) );
    CHECK( after.readAll().toStdString() == stableBytes );
    after.close();
    CHECK_FALSE( QFile::exists( QString::fromStdString( path + ".tmp" ) ) );
#endif
}

TEST_CASE( "FusionQuality: streaming finalize refuses a non-finite scale ratio (EN-01-F17)",
           "[processing][mosaic][fusion-quality]" )
{
    std::vector<float> ref( 64, 2.0f );
    std::vector<float> fused( 64, 2.1f );
    FusionQualityAccumulator acc;
    acc.beginBand( 10.0 );
    acc.addWindow( fused.data(), ref.data(), 8, 8 );
    acc.endBand();

    // evaluateFusionQuality already gates its own scaleRatio; finalize() is
    // the streaming entry and must apply the same gate — a NaN ratio would
    // otherwise make ERGAS compare false against every threshold.
    const double nan = std::numeric_limits<double>::quiet_NaN();
    auto report = acc.finalize( 1, 8, 8, nan );
    CHECK_FALSE( report.passed );
    bool hasScaleViolation = false;
    for ( const std::string &v : report.violations )
        if ( v.find( "scale ratio" ) != std::string::npos )
            hasScaleViolation = true;
    CHECK( hasScaleViolation );

    auto reportZero = acc.finalize( 1, 8, 8, 0.0 );
    CHECK_FALSE( reportZero.passed );
}

TEST_CASE( "FusionQuality: a degenerate aggregate reference mean fails RASE explicitly (EN-01-F17)",
           "[processing][mosaic][fusion-quality]" )
{
    // Two bands whose reference means cancel (+m / -m): none is exactly 0, so
    // the per-band mean-ratio guard never fires, but the aggregate reference
    // mean is 0 and RASE stays at its default 0 — a perfect score produced
    // from no information. The finalize must flag it.
    constexpr int n = 64;
    std::vector<float> refA( n ), fusedA( n ), refB( n ), fusedB( n );
    for ( int i = 0; i < n; ++i )
    {
        const float v = static_cast<float>( i );
        refA[static_cast<size_t>( i )] = 10.0f + v * 0.01f;
        fusedA[static_cast<size_t>( i )] = refA[static_cast<size_t>( i )] + 0.1f;
        refB[static_cast<size_t>( i )] = -10.0f - v * 0.01f;
        fusedB[static_cast<size_t>( i )] = refB[static_cast<size_t>( i )] + 0.1f;
    }
    FusionQualityAccumulator acc;
    acc.beginBand( 11.0 );
    acc.addWindow( fusedA.data(), refA.data(), 8, 8 );
    acc.endBand();
    acc.beginBand( 11.0 );
    acc.addWindow( fusedB.data(), refB.data(), 8, 8 );
    acc.endBand();

    auto report = acc.finalize( 2, 8, 8, 1.0 );
    CHECK_FALSE( report.passed );
    bool hasRaseViolation = false;
    for ( const std::string &v : report.violations )
        if ( v.find( "RASE undefined" ) != std::string::npos )
            hasRaseViolation = true;
    CHECK( hasRaseViolation );
}
