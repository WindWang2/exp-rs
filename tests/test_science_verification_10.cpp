/***************************************************************************
 * test_science_verification_10.cpp — Verification Platform 10.0 lanes
 *
 * Scientific verification that goes beyond known answers:
 *
 *   1. metamorphic invariants — relationships that must hold for ANY input,
 *      not just golden fixtures (NDVI band-scale invariance);
 *   2. reproducibility replay — the same input through the same operator
 *      twice must produce byte-identical output (deterministic-grade claim,
 *      made testable);
 *   3. seed determinism — the deterministic-seeded clustering variant
 *      (isodata) produces identical class maps across runs; plain kmeans is
 *      deliberately NOT pinned (cv::kmeans permutes labels across runs), and
 *      the scientific contract registry records that honestly;
 *   4. bounded CRS refusal fuzz — malformed CRS strings through the warp
 *      seam are always typed refusals, never crashes, never silent output
 *      (deterministic PRNG, offline, no public network);
 *   5. provenance verification — the qa_mask output carries its declared
 *      SICNU_* provenance metadata on every run.
 *
 * Every lane is offline and bounded; wall-clock is asserted nowhere.
 ***************************************************************************/
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_registry.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "synthetic_raster_builder.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <gdal.h>
#include <gdal_priv.h>

#include <QFile>
#include <QTemporaryDir>

#include <random>
#include <tuple>
#include <string>
#include <vector>

using namespace sicnu::operators;

namespace
{

std::unique_ptr<RSOperator> create( const std::string &id )
{
    auto op = RSOperatorRegistry::instance().create( id );
    REQUIRE( op != nullptr );
    return op;
}

std::vector<float> readBand( const QString &path, int band, int &width, int &height )
{
    // RAII: a failed REQUIRE must still close the dataset, and the wrapper
    // performs the null-band/raster-size checks instead of dereferencing
    // GetRasterBand(band) blind.
    GdalDatasetWrapper ds;
    REQUIRE( ds.open( path ) );
    width = ds.width();
    height = ds.height();
    std::vector<float> data( static_cast<std::size_t>( width ) * height );
    REQUIRE( ds.readBandData( band, data.data(), width, height ) );
    return data;
}

/// EPSG authority code of a published raster's projection, or an empty
/// string when the output has no readable EPSG authority. RAII on both the
/// dataset and the SRS object lifetime (OGRSpatialReference is scoped).
std::string publishedEpsgCode( const QString &path )
{
    GdalDatasetWrapper ds;
    REQUIRE( ds.open( path ) );
    const std::string wkt = ds.projection().toStdString();
    REQUIRE_FALSE( wkt.empty() );
    OGRSpatialReference srs;
    REQUIRE( srs.importFromWkt( wkt.c_str() ) == OGRERR_NONE );
    const char *authority = srs.GetAuthorityName( nullptr );
    const char *code = srs.GetAuthorityCode( nullptr );
    REQUIRE( authority != nullptr );
    REQUIRE( code != nullptr );
    REQUIRE( std::string( authority ) == "EPSG" );
    return code;
}

bool canonicalEpsgDigits( const std::string &text, unsigned long &code )
{
    if ( text.rfind( "EPSG:", 0 ) != 0 || text.size() == 5 )
        return false;
    for ( std::size_t i = 5; i < text.size(); ++i )
    {
        if ( text[i] < '0' || text[i] > '9' )
            return false;
    }
    code = std::stoul( text.substr( 5 ) );
    return true;
}

} // namespace

TEST_CASE( "NDVI is invariant under band scaling (metamorphic)", "[science10][metamorphic]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    // Base scene: red = ramp, NIR = 2x the red ramp (NDVI = 1/3 everywhere).
    // Scaled scene: BOTH bands x4. NDVI = (NIR-R)/(NIR+R) is scale-invariant,
    // so the two outputs must agree within float tolerance — for ANY input,
    // not a golden fixture.
    const int w = 16;
    const int h = 16;
    sicnu::testing::RsSyntheticRasterBuilder base( w, h, 2, GDT_Float32 );
    sicnu::testing::RsSyntheticRasterBuilder scaled( w, h, 2, GDT_Float32 );
    for ( int band = 1; band <= 2; ++band )
    {
        base.withRampPattern( band, 0.1f * band, 0.9f * band );
        scaled.withRampPattern( band, 0.4f * band, 3.6f * band );
    }
    auto baseRaster = base.writeToDisk( dir.filePath( QStringLiteral( "base.tif" ) ) );
    auto scaledRaster = scaled.writeToDisk( dir.filePath( QStringLiteral( "scaled.tif" ) ) );
    REQUIRE_FALSE( baseRaster.isEmpty() );
    REQUIRE_FALSE( scaledRaster.isEmpty() );

    auto op = create( "rs:spectral_index" );
    const QString outBase = dir.filePath( QStringLiteral( "ndvi_base.tif" ) );
    const QString outScaled = dir.filePath( QStringLiteral( "ndvi_scaled.tif" ) );

    RSOperatorContext context;
    const std::vector<std::pair<QString, QString>> runs = {
        { baseRaster, outBase },
        { scaledRaster, outScaled },
    };
    for ( const auto &[input, output] : runs )
    {
        Json::Value params;
        params["input"] = input.toStdString();
        params["output"] = output.toStdString();
        params["index"] = "NDVI";
        params["red"] = 1;
        params["nir"] = 2;
        op->run( params, context );
    }

    int w1 = 0, h1 = 0, w2 = 0, h2 = 0;
    const auto ndviBase = readBand( outBase, 1, w1, h1 );
    const auto ndviScaled = readBand( outScaled, 1, w2, h2 );
    REQUIRE( w1 == w2 );
    REQUIRE( h1 == h2 );
    REQUIRE( ndviBase.size() == ndviScaled.size() );
    for ( std::size_t i = 0; i < ndviBase.size(); ++i )
    {
        INFO( "pixel " << i );
        CHECK( ndviBase[i] == Catch::Approx( ndviScaled[i] ).margin( 1e-6 ) );
    }
    // The metamorphic pair alone would pass a constant-output operator; pin
    // the closed-form value too: nir = 2*red gives NDVI = 1/3 (review R-B3b).
    CHECK( ndviBase[0] == Catch::Approx( 1.0f / 3.0f ).margin( 1e-5 ) );
}

TEST_CASE( "operator outputs replay byte-identically (reproducibility)",
           "[science10][replay]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    // The determinism-grade contract is only provable by replay: the same
    // input through the same operator twice must produce byte-identical
    // rasters. rs:band_ratio is pure arithmetic on a fixed input.
    auto raster = sicnu::testing::RsSyntheticRasterBuilder( 12, 12, 2, GDT_Float32 )
                    .withRampPattern( 1, 0.05f, 0.8f )
                    .withConstantValue( 2, 0.4f )
                    .writeToDisk( dir.filePath( QStringLiteral( "in.tif" ) ) );
    REQUIRE_FALSE( raster.isEmpty() );

    auto op = create( "rs:band_ratio" );
    const QString first = dir.filePath( QStringLiteral( "ratio_a.tif" ) );
    const QString second = dir.filePath( QStringLiteral( "ratio_b.tif" ) );
    RSOperatorContext context;
    for ( const QString &output : { first, second } )
    {
        Json::Value params;
        params["input"] = raster.toStdString();
        params["output"] = output.toStdString();
        params["numeratorBand"] = 1;
        params["denominatorBand"] = 2;
        op->run( params, context );
    }

    int w = 0, h = 0;
    const auto a = readBand( first, 1, w, h );
    const auto b = readBand( second, 1, w, h );
    REQUIRE( a.size() == b.size() );
    for ( std::size_t i = 0; i < a.size(); ++i )
        CHECK( a[i] == b[i] ); // bitwise, not approximately
}

TEST_CASE( "isodata class maps are identical across runs (seed determinism)",
           "[science10][seed]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    auto raster = sicnu::testing::RsSyntheticRasterBuilder( 24, 24, 2, GDT_Float32 )
                    .withRampPattern( 1, 0.0f, 1.0f )
                    .withRampPattern( 2, 1.0f, 0.0f )
                    .writeToDisk( dir.filePath( QStringLiteral( "in.tif" ) ) );
    REQUIRE_FALSE( raster.isEmpty() );

    // The deterministic-seeded variant (isodata: classic discard/split/merge
    // with deterministic even-row seeding) must replay byte-identically.
    // Plain kmeans is NOT pinned: cv::kmeans runs best-of-3 attempts on the
    // advancing thread-local RNG, so cluster ids may permute across runs —
    // recorded as seedPolicy=none in the scientific contract registry.
    auto op = create( "rs:kmeans_classification" );
    const QString first = dir.filePath( QStringLiteral( "kmeans_a.tif" ) );
    const QString second = dir.filePath( QStringLiteral( "kmeans_b.tif" ) );
    for ( const QString &output : { first, second } )
    {
        Json::Value params;
        params["input"] = raster.toStdString();
        params["output"] = output.toStdString();
        params["k"] = 3;
        params["algorithm"] = "isodata";
        RSOperatorContext context;
        op->run( params, context );
    }

    int w = 0, h = 0;
    const auto a = readBand( first, 1, w, h );
    const auto b = readBand( second, 1, w, h );
    REQUIRE( a.size() == b.size() );
    for ( std::size_t i = 0; i < a.size(); ++i )
        CHECK( a[i] == b[i] ); // the deterministic even-row seed policy
}

TEST_CASE( "malformed CRS strings through the warp seam are typed refusals (fuzz)",
           "[science10][fuzz]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    auto raster = sicnu::testing::RsSyntheticRasterBuilder( 4, 4, 1, GDT_Float32 )
                    .withConstantValue( 1, 1.0f )
                    .withCrs( QStringLiteral( "EPSG:4326" ) )
                    .writeToDisk( dir.filePath( QStringLiteral( "in.tif" ) ) );
    REQUIRE_FALSE( raster.isEmpty() );
    // srcCrsOverride is lawful only on a CRS-less input. Feeding the fuzz
    // through the georeferenced raster above would make every reproject run
    // fail at the override contradiction gate before the CRS parser — the
    // exact vacuous lane this fuzz exists to close.
    auto crslessRaster = sicnu::testing::RsSyntheticRasterBuilder( 4, 4, 1, GDT_Float32 )
                           .withConstantValue( 1, 1.0f )
                           .withCrs( QString() )
                           .writeToDisk( dir.filePath( QStringLiteral( "in_crsless.tif" ) ) );
    REQUIRE_FALSE( crslessRaster.isEmpty() );

    // Deterministic corpus: hand-picked malformations + seeded mutations of
    // a valid WKT1 authority string. Every one must be REFUSED with the
    // operator's typed error — never a crash, never a published output.
    // Both CRS-bearing parameters are fuzzed: targetCrs AND the F-OPS-4
    // srcCrsOverride plumbing (review R-A2).
    std::vector<std::string> corpus = {
        "",          " ",   "EPSG:",  ":4326",   "EPSG:0",   "EPSG:-1",  "EPSG:999999999",
        "NOT_A_CRS", "4326", "EPSG:4 32633", "EPSG:\x01", "urn:ogc:def:crs:", "EPSG:32633 ",
        "+proj=unknown +foo=1", "GEOGCS[", "WKT:garbage",
    };
    const std::size_t handPickedCount = corpus.size();
    std::mt19937 rng( 20260913 );
    const std::string alphabet = "EPSG:0123456789 abc+/_-[]\"";
    for ( int i = 0; i < 64; ++i )
    {
        std::string mutation = "EPSG:32633";
        const int flips = 1 + static_cast<int>( rng() % 4 );
        for ( int f = 0; f < flips && !mutation.empty(); ++f )
            mutation[static_cast<std::size_t>( rng() ) % mutation.size()] =
              alphabet[rng() % alphabet.size()];
        corpus.push_back( mutation );
    }

    auto warp = create( "io:warp" );
    auto reproject = create( "io:reproject" );
    int refused = 0;
    int handpickedRefused = 0;
    int published = 0;
    for ( std::size_t corpusIndex = 0; corpusIndex < corpus.size(); ++corpusIndex )
    {
        const std::string &crs = corpus[corpusIndex];
        const bool handPicked = corpusIndex < handPickedCount;
        for ( const auto &[operatorId, op, useOverride] :
              std::vector<std::tuple<const char *, RSOperator *, bool>>{
                { "io:warp", warp.get(), false },
                { "io:reproject", reproject.get(), true },
              } )
        {
            const QString output = dir.filePath( QStringLiteral( "warp_fuzz_out.tif" ) );
            QFile::remove( output );
            Json::Value params;
            params["input"] = ( useOverride ? crslessRaster : raster ).toStdString();
            params["output"] = output.toStdString();
            params["targetCrs"] = "EPSG:32633";
            if ( useOverride )
                params["srcCrsOverride"] = crs;
            else
                params["targetCrs"] = crs;
            RSOperatorContext context;
            bool accepted = false;
            try
            {
                op->run( params, context );
                accepted = true;
            }
            catch ( const RSOperatorError & )
            {
                ++refused;
                if ( handPicked )
                    ++handpickedRefused;
            }

            INFO( operatorId << " CRS: " << crs );
            if ( handPicked )
            {
                // Every entry in the hand-picked prefix is malformed under
                // the repository CRS contract. Aggregate counts cannot hide
                // one of these slipping through while another garbage string
                // is rejected.
                CHECK_FALSE( accepted );
                CHECK_FALSE( QFile::exists( output ) );
                continue;
            }

            if ( !accepted )
            {
                // A refusal must not leave an output behind (atomic publication).
                CHECK_FALSE( QFile::exists( output ) );
                continue;
            }

            // Seeded mutations can occasionally round back to a valid EPSG
            // spelling. Acceptance is allowed ONLY for that canonical case;
            // a malformed-but-parseable spelling must never be silently
            // canonicalized into a publish.
            ++published;
            REQUIRE( QFile::exists( output ) );
            const std::string publishedCode = publishedEpsgCode( output );
            if ( useOverride )
            {
                // The fuzzed CRS declares the source in this lane; the output
                // must still be the fixed target CRS, never the override.
                CHECK( publishedCode == "32633" );
            }
            else
            {
                unsigned long requestedCode = 0;
                REQUIRE( canonicalEpsgDigits( crs, requestedCode ) );
                // Authority comparison is numeric: EPSG:00032633 and
                // EPSG:32633 are the same authority code, while a publish in
                // any other CRS fails exactly here.
                CHECK( publishedCode == std::to_string( requestedCode ) );
            }
        }
    }
    // Non-vacuity after the per-entry oracle: both lanes must have rejected
    // every hand-picked malformed string. The count alone is not the oracle
    // (the per-entry CHECKs above are); it only proves this lane did not
    // silently stop exercising the prefix.
    CHECK( handpickedRefused == 2 * static_cast<int>( handPickedCount ) );
    CHECK( refused >= handpickedRefused );
    (void)published; // valid mutations may legitimately publish, but count is not the oracle
}

TEST_CASE( "qa_mask output carries its declared provenance metadata",
           "[science10][provenance]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    auto raster = sicnu::testing::RsSyntheticRasterBuilder( 4, 4, 1, GDT_Float32 )
                    .withConstantValue( 1, 8.0f ) // Landsat QA word: cloud
                    .writeToDisk( dir.filePath( QStringLiteral( "qa.tif" ) ) );
    REQUIRE_FALSE( raster.isEmpty() );

    const QString output = dir.filePath( QStringLiteral( "mask.tif" ) );
    Json::Value params;
    params["input"] = raster.toStdString();
    params["output"] = output.toStdString();
    params["qa_band"] = 1;
    params["source"] = "landsat_qa_pixel";
    params["mask"] = "cloud";
    RSOperatorContext context;
    create( "rs:qa_mask" )->run( params, context );

    // The provenance contract: the mask declares HOW it was derived
    // (dataset level, GdalStreamingOutput::setMetadataItem), so a downstream
    // consumer or an audit replay can verify it.
    GDALDataset *published =
      static_cast<GDALDataset *>( GDALOpen( output.toUtf8().constData(), GA_ReadOnly ) );
    REQUIRE( published );
    const char *source = published->GetMetadataItem( "SICNU_QA_MASK_SOURCE" );
    const char *selection = published->GetMetadataItem( "SICNU_QA_MASK_SELECTION" );
    REQUIRE( source != nullptr );
    REQUIRE( selection != nullptr );
    CHECK( std::string( source ) == "landsat_qa_pixel" );
    CHECK( std::string( selection ) == "cloud" );
    GDALClose( published );
}
