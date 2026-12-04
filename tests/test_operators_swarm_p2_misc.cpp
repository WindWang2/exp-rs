// test_operators_swarm_p2_misc.cpp — regression cases for two operators P2
// findings (issue #2159, goal-01 R4):
//   F-S-operators-gdal-01-02 — fmtDouble() formatted GDAL option values with
//                     locale-dependent snprintf("%.17g"): a comma-decimal
//                     locale corrupts every -tr/-te/-srcnodata value. The
//                     formatter must be locale-independent.
//   F-S-operators-rs-07-02 — rs:recode resized the palette to max(target)+1
//                     with no bound: a huge or INT_MAX target caused GB
//                     allocations / integer overflow. Out-of-range targets
//                     must refuse the mapping.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/gdal/gdal_operator_utils.h"

#include <gdal_priv.h>

#include <QTemporaryDir>

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

using Catch::Matchers::ContainsSubstring;

namespace
{

bool createLabelRaster( const QString &path )
{
    GDALAllRegister();
    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    if ( !driver )
        return false;
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 4, 4, 1, GDT_Byte, nullptr );
    if ( !ds )
        return false;
    double gt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
    ds->SetGeoTransform( gt );
    std::vector<unsigned char> labels( 16, 1 );
    labels[0] = 2;
    const bool ok = ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 4, 4, labels.data(), 4, 4,
                                                      GDT_Byte, 0, 0 ) == CE_None;
    GDALClose( ds );
    return ok;
}

} // namespace

TEST_CASE( "F-S-operators-gdal-01-02: GDAL option doubles are locale-independent",
           "[operators][swarm_p2][gdal]" )
{
    // Every formatted value must round-trip through a C-locale parser and
    // contain no decimal comma — a comma-decimal process locale must not be
    // able to reach GDAL's option parser.
    for ( const double value : { 1.5, -0.000001, 5000000.25, 1e-9, 42.0 } )
    {
        const std::string formatted = sicnu::operators::gdal::util::fmtDouble( value );
        INFO( "formatted " << value << " -> " << formatted );
        CHECK( formatted.find( ',' ) == std::string::npos );
        errno = 0;
        char *end = nullptr;
        const double parsed = std::strtod( formatted.c_str(), &end );
        REQUIRE( end != nullptr );
        CHECK( *end == '\0' );
        CHECK( parsed == value );
    }
}

TEST_CASE( "F-S-operators-rs-07-02: recode refuses palette targets outside 16-bit range",
           "[operators][swarm_p2][recode]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    REQUIRE( createLabelRaster( tmp.filePath( QStringLiteral( "labels.tif" ) ) ) );

    auto op = sicnu::operators::RSOperatorRegistry::instance().create( "rs:recode" );
    REQUIRE( op != nullptr );

    Json::Value params( Json::objectValue );
    params["input"] = tmp.filePath( QStringLiteral( "labels.tif" ) ).toStdString();
    params["output"] = tmp.filePath( QStringLiteral( "out.tif" ) ).toStdString();
    Json::Value map( Json::objectValue );
    map["1"] = 2147483647; // INT_MAX target: used to resize the palette to 2^31
    params["recode_map"] = map;

    sicnu::operators::RSOperatorContext ctx;
    // Master behavior (red): the map is accepted and the palette resize
    // overflows / allocates gigabytes. Fixed: typed refusal.
    REQUIRE_THROWS_WITH( op->run( params, ctx ),
                         ContainsSubstring( "outside the palette range" ) );

    // A sane map still recodes (regression guard).
    map["1"] = 2;
    params["recode_map"] = map;
    const Json::Value result = op->run( params, ctx );
    CHECK( !result.isNull() );
}
