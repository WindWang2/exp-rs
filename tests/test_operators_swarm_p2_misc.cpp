// test_operators_swarm_p2_misc.cpp — regression cases for two operators P2
// findings (issue #2159, goal-01 R4):
//   F-S-operators-gdal-01-02 — fmtDouble() formatted GDAL option values with
//                     locale-dependent snprintf("%.17g"): a comma-decimal
//                     locale corrupts every -tr/-te/-srcnodata value. The
//                     formatter must be locale-independent.
//   F-S-operators-rs-07-02 — rs:recode resized the palette to max(target)+1
//                     with no bound. The 0..65535 bound applies only when a
//                     color table is actually written. Int32 class ids with
//                     no palette must succeed; palette-path negatives still
//                     refuse.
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

bool createLabelRaster( const QString &path, bool withPalette = false )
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
    GDALRasterBand *band = ds->GetRasterBand( 1 );
    const bool ok = band->RasterIO( GF_Write, 0, 0, 4, 4, labels.data(), 4, 4,
                                    GDT_Byte, 0, 0 ) == CE_None;
    if ( ok && withPalette )
    {
        GDALColorTable table;
        GDALColorEntry entry{ 0, 0, 0, 255 };
        table.SetColorEntry( 0, &entry );
        entry = GDALColorEntry{ 255, 0, 0, 255 };
        table.SetColorEntry( 1, &entry );
        entry = GDALColorEntry{ 0, 255, 0, 255 };
        table.SetColorEntry( 2, &entry );
        band->SetColorTable( &table );
        band->SetColorInterpretation( GCI_PaletteIndex );
    }
    GDALClose( ds );
    return ok;
}

void expectLabel( const QString &path, GDALDataType dtype, int x, int expected, bool palette )
{
    GDALDataset *ds = static_cast<GDALDataset *>( GDALOpen( path.toUtf8().constData(), GA_ReadOnly ) );
    REQUIRE( ds != nullptr );
    GDALRasterBand *band = ds->GetRasterBand( 1 );
    REQUIRE( band != nullptr );
    CHECK( band->GetRasterDataType() == dtype );
    if ( palette )
        CHECK( band->GetColorTable() != nullptr );
    else
        CHECK( band->GetColorTable() == nullptr );
    int pixel = 0;
    REQUIRE( band->RasterIO( GF_Read, x, 0, 1, 1, &pixel, 1, 1, GDT_Int32, 0, 0 ) == CE_None );
    CHECK( pixel == expected );
    GDALClose( ds );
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
    map["1"] = 2147483647; // INT_MAX fits Int32; this raster has no palette
    params["recode_map"] = map;

    sicnu::operators::RSOperatorContext ctx;
    // No color table is written, so the 16-bit palette bound must not apply.
    // Pixel 0 stays class 2; pixel 1 (class 1) becomes INT_MAX.
    const Json::Value promoted = op->run( params, ctx );
    CHECK( promoted.isMember( "output" ) );
    expectLabel( tmp.filePath( QStringLiteral( "out.tif" ) ), GDT_Int32, 1, 2147483647, false );

    map["1"] = -4;
    params["recode_map"] = map;
    params["output"] = tmp.filePath( QStringLiteral( "neg.tif" ) ).toStdString();
    REQUIRE_NOTHROW( op->run( params, ctx ) );
    expectLabel( tmp.filePath( QStringLiteral( "neg.tif" ) ), GDT_Int32, 1, -4, false );

    // A sane map still recodes (regression guard).
    map["1"] = 2;
    params["recode_map"] = map;
    params["output"] = tmp.filePath( QStringLiteral( "sane.tif" ) ).toStdString();
    const Json::Value result = op->run( params, ctx );
    CHECK( !result.isNull() );
    expectLabel( tmp.filePath( QStringLiteral( "sane.tif" ) ), GDT_Byte, 1, 2, false );

    // Palette path: an unused target outside 0..65535 would resize the table.
    REQUIRE( createLabelRaster( tmp.filePath( QStringLiteral( "pal.tif" ) ), true ) );
    params["input"] = tmp.filePath( QStringLiteral( "pal.tif" ) ).toStdString();
    params["output"] = tmp.filePath( QStringLiteral( "pal_out.tif" ) ).toStdString();
    map = Json::Value( Json::objectValue );
    map["9"] = 70000; // class 9 is absent, so the output would stay Byte
    params["recode_map"] = map;
    REQUIRE_THROWS_WITH( op->run( params, ctx ),
                         ContainsSubstring( "outside the palette range" ) );

    map["9"] = -1;
    params["recode_map"] = map;
    REQUIRE_THROWS_WITH( op->run( params, ctx ),
                         ContainsSubstring( "outside the palette range" ) );

    // A present class above 65535 promotes to Int32 and writes no palette,
    // even when the input had a color table.
    map = Json::Value( Json::objectValue );
    map["1"] = 70000;
    params["recode_map"] = map;
    params["output"] = tmp.filePath( QStringLiteral( "pal_i32.tif" ) ).toStdString();
    REQUIRE_NOTHROW( op->run( params, ctx ) );
    expectLabel( tmp.filePath( QStringLiteral( "pal_i32.tif" ) ), GDT_Int32, 1, 70000, false );

    map["1"] = 2;
    params["recode_map"] = map;
    params["output"] = tmp.filePath( QStringLiteral( "pal_ok.tif" ) ).toStdString();
    REQUIRE_NOTHROW( op->run( params, ctx ) );
    expectLabel( tmp.filePath( QStringLiteral( "pal_ok.tif" ) ), GDT_Byte, 1, 2, true );
}
