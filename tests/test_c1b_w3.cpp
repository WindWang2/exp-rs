// test_c1b_w3.cpp — OCR deep-audit wave 3, C1 operators-lane behavioral pins.
//
// Same light recipe as the R4 operator-oracle suites: the registry/run seam
// plus r4 fixtures. Each TEST_CASE carries its list-item ID. The integer
// narrowing items (X-EN-02-F05/F06, EN-14-F04) were fixed by earlier batches
// without ledgering — the fractional-input cases pin the refusal contract;
// X-IO-01-F05 pins the bounded regions-file read.
#include <catch2/catch_test_macros.hpp>

#include "support/r4_operator_fixtures.h"

#include <QFile>
#include <QTemporaryDir>

#include <json/json.h>

#include <fstream>
#include <string>
#include <vector>

using namespace r4fixtures;
using sicnu::operators::ErrorCode;
using sicnu::operators::RSOperatorError;

namespace
{

/// Expect a typed RSOperatorError whose message contains @p needle; the
/// throw is REQUIRED (a silent success would be the defect).
/// Source text of a tracked file (source-contract pins).
std::string sourceOf( const std::string &relative )
{
    const std::string path = std::string( CMAKE_SOURCE_DIR ) + "/" + relative;
    QFile file( QString::fromStdString( path ) );
    REQUIRE( file.open( QIODevice::ReadOnly ) );
    return QString::fromUtf8( file.readAll() ).toStdString();
}

void expectTypedError( const std::string &opId, const Json::Value &params,
                       const std::string &workDir, ErrorCode code,
                       const std::string &needle )
{
    bool threw = false;
    try
    {
        (void)runOperator( opId, params, workDir );
    }
    catch ( const RSOperatorError &e )
    {
        threw = true;
        INFO( "message: " << e.message() );
        REQUIRE( e.code() == code );
        REQUIRE( e.message().find( needle ) != std::string::npos );
    }
    REQUIRE( threw );
}

} // namespace

TEST_CASE( "X-EN-02-F05 + EN-14-F04: rs:zonal_stats refuses fractional band "
           "indices instead of truncating onto the wrong band",
           "[c1_w3][zonal_stats]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::vector<float> band1( 100, 1.0f );
    const std::vector<float> band2( 100, 2.0f );
    const QString raster = writeFloatRaster( dir.filePath( "grid.tif" ), 10, 10,
                                             { band1, band2 }, true, kSentinel );
    const QString zones = writeZoneGeoJson( dir.filePath( "zones.geojson" ), "zone" );

    Json::Value params;
    params["input"] = raster.toStdString();
    params["vector"] = zones.toStdString();
    params["output"] = dir.filePath( "z.csv" ).toStdString();
    Json::Value fractional( Json::arrayValue );
    fractional.append( 1.9 );
    params["bands"] = fractional;
    expectTypedError( "rs:zonal_stats", params, dir.path().toStdString(),
                      ErrorCode::InvalidParameter, "integers" );

    // Positive control: an integer band list still runs the pipeline.
    Json::Value ok = params;
    ok["bands"] = Json::Value( Json::arrayValue );
    ok["bands"].append( 1 );
    ok["bands"].append( 2 );
    const Json::Value result = runOperator( "rs:zonal_stats", ok, dir.path().toStdString() );
    (void)result;
    SUCCEED( "integer band list accepted" );
}

TEST_CASE( "X-EN-02-F06: rs:feature_select refuses fractional band indices "
           "instead of truncating onto the wrong band",
           "[c1_w3][feature_select]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::vector<float> band1( 100, 1.0f );
    const std::vector<float> band2( 100, 2.0f );
    const QString raster = writeFloatRaster( dir.filePath( "stack.tif" ), 10, 10,
                                             { band1, band2 }, true, kSentinel );

    Json::Value params;
    params["input"] = raster.toStdString();
    params["output"] = dir.filePath( "subset.tif" ).toStdString();
    Json::Value fractional( Json::arrayValue );
    fractional.append( 1.9 );
    params["indices"] = fractional;
    expectTypedError( "rs:feature_select", params, dir.path().toStdString(),
                      ErrorCode::TypeMismatch, "band indices" );

    // Positive control: integer indices are accepted.
    Json::Value ok = params;
    ok["indices"] = Json::Value( Json::arrayValue );
    ok["indices"].append( 1 );
    (void)runOperator( "rs:feature_select", ok, dir.path().toStdString() );
    SUCCEED( "integer index list accepted" );
}

TEST_CASE( "X-IO-01-F05: rs:temporal_extract_regions bounds the regions_file "
           "read and parse before the max_regions guard",
           "[c1_w3][temporal_extract_regions]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    // Oversized file: the READ is bounded at 64 MiB, so a 65 MiB file is
    // refused by size without ever slurping it whole or parsing it.
    const QString huge = dir.filePath( "huge_regions.json" );
    {
        QFile file( huge );
        REQUIRE( file.open( QIODevice::WriteOnly ) );
        const QByteArray chunk( 1024 * 1024, ' ' );
        for ( int i = 0; i < 65; ++i )
            REQUIRE( file.write( chunk ) == chunk.size() );
    }
    Json::Value hugeParams;
    hugeParams["output"] = dir.filePath( "out.csv" ).toStdString();
    hugeParams["regions_file"] = huge.toStdString();
    expectTypedError( "rs:temporal_extract_regions", hugeParams, dir.path().toStdString(),
                      ErrorCode::InvalidParameter, "64 MiB" );

    // Deep nesting: the bounded parse refuses past the depth pin instead of
    // recursing to a stack overflow.
    const QString deep = dir.filePath( "deep_regions.json" );
    {
        std::ofstream out( deep.toStdString() );
        REQUIRE( out.is_open() );
        std::string text;
        for ( int i = 0; i < 300; ++i )
            text += "[";
        text += "1";
        for ( int i = 0; i < 300; ++i )
            text += "]";
        out << text;
    }
    Json::Value deepParams;
    deepParams["output"] = dir.filePath( "out.csv" ).toStdString();
    deepParams["regions_file"] = deep.toStdString();
    expectTypedError( "rs:temporal_extract_regions", deepParams, dir.path().toStdString(),
                      ErrorCode::InvalidParameter, "JSON" );
}

TEST_CASE( "X-EN-01-F01: the morphology window-budget refusal rides "
           "failMorphology so the .morph~ stage never strands (source contract)",
           "[c1_w3][tile_inference]" )
{
    // The budget branch fires AFTER GDALCreate staged the .morph~ intermediate
    // — the bare throw it used to hold bypassed failMorphology and stranded
    // the file plus the open dataset handle. Driving the refusal needs a
    // width×kernel combination beyond allocatable rasters, so the pin is the
    // source contract: the refusal text is launched through the failMorphology
    // cleanup (red pre-fix: origin/master's branch held a bare
    // `throw RSOperatorError` — see BASELINE row 6).
    const std::string text =
        sourceOf( "src/operators/runtime/tile_inference_engine.cpp" );
    CHECK( text.find( "failMorphology(\n      ErrorCode::InvalidInputData,\n"
                      "      \"raster width \"" ) != std::string::npos );
    // The cleanup closure itself stays the single launch point for every
    // post-create failure exit.
    CHECK( text.find( "auto failMorphology = [ & ]( ErrorCode code, const std::string &what )" )
           != std::string::npos );
}
