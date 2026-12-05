// test_processing_swarm_p2_cli.cpp — regression cases for the CLI-provider P2
// findings (issue #2160, goal-01 R3):
//   F-S-processing-08-03 — gdal2xyz SRCWIN / ogr2ogr SPAT / gdal_retile
//                     TILE_SIZE silently ignore malformed values and run the
//                     WHOLE-image default as success; they must refuse.
//   F-S-processing-10-02 — GenericCliAlgorithm drops any argument that
//                     contains both '{' and '}' after placeholder expansion,
//                     so literal tool arguments like --format={a,b} vanish
//                     with only a warning.
#include <catch2/catch_test_macros.hpp>

#include "processing/providers/gdal_tools/algorithms/gdal2xyz.h"
#include "processing/providers/gdal_tools/algorithms/gdal_retile.h"
#include "processing/providers/gdal_tools/algorithms/gdal_warp.h"
#include "processing/providers/gdal_tools/algorithms/ogr2ogr.h"
#include "processing/providers/generic_cli/generic_cli_algorithm.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QVariantMap>

#include <processing/qgsprocessingcontext.h>
#include <qgsexception.h>

namespace
{

class TestableGdal2xyz : public Gdal2XyzAlgorithm
{
  public:
    TestableGdal2xyz() { initAlgorithm(); }
    QStringList args( const QVariantMap &parameters )
    {
        QgsProcessingContext context;
        return buildArgs( parameters, context, nullptr );
    }
};

class TestableOgr2ogr : public Ogr2OgrAlgorithm
{
  public:
    TestableOgr2ogr() { initAlgorithm(); }
    QStringList args( const QVariantMap &parameters )
    {
        QgsProcessingContext context;
        return buildArgs( parameters, context, nullptr );
    }
};

class TestableGdalRetile : public GdalRetileAlgorithm
{
  public:
    TestableGdalRetile() { initAlgorithm(); }
    QStringList args( const QVariantMap &parameters )
    {
        QgsProcessingContext context;
        return buildArgs( parameters, context, nullptr );
    }
};

class TestableGdalWarp : public GdalWarpAlgorithm
{
  public:
    TestableGdalWarp() { initAlgorithm(); }
    QStringList args( const QVariantMap &parameters )
    {
        QgsProcessingContext context;
        return buildArgs( parameters, context, nullptr );
    }
};

} // namespace

TEST_CASE( "F-S-processing-08-03: malformed window/filter/tile parameters are refused",
           "[processing][swarm_p2][cli]" )
{
    TestableGdal2xyz xyz;
    QVariantMap xyzParams;
    xyzParams.insert( QStringLiteral( "INPUT" ), QStringLiteral( "/tmp/in.tif" ) );
    xyzParams.insert( QStringLiteral( "OUTPUT" ), QStringLiteral( "/tmp/out.xyz" ) );
    xyzParams.insert( QStringLiteral( "SRCWIN" ), QStringLiteral( "1 2" ) ); // needs four
    // Master behavior (red): the malformed SRCWIN is dropped and the whole
    // raster is converted — no exception. Fixed: refused loudly.
    CHECK_THROWS_AS( xyz.args( xyzParams ), QgsProcessingException );

    xyzParams.insert( QStringLiteral( "SRCWIN" ), QStringLiteral( "1 2 3 4" ) );
    CHECK_NOTHROW( xyz.args( xyzParams ) );

    TestableOgr2ogr ogr;
    QVariantMap ogrParams;
    ogrParams.insert( QStringLiteral( "INPUT" ), QStringLiteral( "/tmp/in.shp" ) );
    ogrParams.insert( QStringLiteral( "OUTPUT" ), QStringLiteral( "/tmp/out.shp" ) );
    ogrParams.insert( QStringLiteral( "SPAT" ), QStringLiteral( "a,b,c,d" ) );
    CHECK_THROWS_AS( ogr.args( ogrParams ), QgsProcessingException );
    ogrParams.insert( QStringLiteral( "SPAT" ), QStringLiteral( "0,0,10,10" ) );
    CHECK_NOTHROW( ogr.args( ogrParams ) );

    TestableGdalRetile retile;
    QVariantMap retileParams;
    retileParams.insert( QStringLiteral( "INPUT" ), QStringLiteral( "/tmp/in.tif" ) );
    retileParams.insert( QStringLiteral( "OUTPUT_DIR" ), QStringLiteral( "/tmp/tiles" ) );
    retileParams.insert( QStringLiteral( "TILE_SIZE" ), QStringLiteral( "256" ) ); // needs WxH
    CHECK_THROWS_AS( retile.args( retileParams ), QgsProcessingException );
    retileParams.insert( QStringLiteral( "TILE_SIZE" ), QStringLiteral( "256x256" ) );
    CHECK_NOTHROW( retile.args( retileParams ) );

    TestableGdalWarp warp;
    QVariantMap warpParams;
    warpParams.insert( QStringLiteral( "INPUT" ), QStringLiteral( "/tmp/in.tif" ) );
    warpParams.insert( QStringLiteral( "OUTPUT" ), QStringLiteral( "/tmp/out.tif" ) );
    warpParams.insert( QStringLiteral( "EXTENT" ), QStringLiteral( "1,2" ) );
    CHECK_THROWS_AS( warp.args( warpParams ), QgsProcessingException );
    warpParams.insert( QStringLiteral( "EXTENT" ), QStringLiteral( "a,b,c,d" ) );
    CHECK_THROWS_AS( warp.args( warpParams ), QgsProcessingException );

    warpParams.insert( QStringLiteral( "EXTENT" ), QString() );
    QStringList noExtent = warp.args( warpParams );
    CHECK_FALSE( noExtent.contains( QStringLiteral( "-te" ) ) );
    warpParams.remove( QStringLiteral( "EXTENT" ) );
    CHECK_FALSE( warp.args( warpParams ).contains( QStringLiteral( "-te" ) ) );

    // xmin,xmax,ymin,ymax → -te xmin ymin xmax ymax
    warpParams.insert( QStringLiteral( "EXTENT" ), QStringLiteral( "10, 20, 30, 40" ) );
    const QStringList warped = warp.args( warpParams );
    const int te = warped.indexOf( QStringLiteral( "-te" ) );
    REQUIRE( te >= 0 );
    REQUIRE( warped.size() >= te + 5 );
    CHECK( warped.at( te + 1 ) == QStringLiteral( "10" ) );
    CHECK( warped.at( te + 2 ) == QStringLiteral( "30" ) );
    CHECK( warped.at( te + 3 ) == QStringLiteral( "20" ) );
    CHECK( warped.at( te + 4 ) == QStringLiteral( "40" ) );
}

TEST_CASE( "F-S-processing-10-02: literal braces in a tool argument survive expansion",
           "[processing][swarm_p2][cli]" )
{
    QJsonObject config;
    config.insert( QStringLiteral( "command" ), QStringLiteral( "tool" ) );
    QJsonArray argTemplate;
    argTemplate.append( QStringLiteral( "--count" ) );
    argTemplate.append( QStringLiteral( "{COUNT}" ) );
    argTemplate.append( QStringLiteral( "--format={a,b}" ) );
    argTemplate.append( QStringLiteral( "--json={\"k\":1}" ) );
    argTemplate.append( QStringLiteral( "--unresolved={NOT_A_PARAM}" ) );
    config.insert( QStringLiteral( "args" ), argTemplate );

    GenericCliAlgorithm algorithm( config, QStringLiteral( "test" ) );
    QVariantMap parameters;
    parameters.insert( QStringLiteral( "COUNT" ), 3 );
    QgsProcessingContext context;

    const QString preview = algorithm.commandLinePreview( parameters, context );
    INFO( "preview = " << preview.toStdString() );

    // Substituted placeholder resolves.
    CHECK( preview.contains( QStringLiteral( "3" ) ) );
    // Master behavior (red): both literal-brace arguments contain '{' and
    // '}' and are skipped entirely. Fixed: literal braces are not
    // placeholders — only an unresolved {IDENT} token is dropped.
    CHECK( preview.contains( QStringLiteral( "--format={a,b}" ) ) );
    CHECK( preview.contains( QStringLiteral( "--json={\"k\":1}" ) ) );
    CHECK_FALSE( preview.contains( QStringLiteral( "{NOT_A_PARAM}" ) ) );
}
