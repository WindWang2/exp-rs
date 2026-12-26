// W4-18 regression: app editing/tool contracts hardened in the P3 sweep.
#include <catch2/catch_test_macros.hpp>

#include "editing/rs_annotation_controller.h"
#include "editing/rs_edit_agent_tool.h"
#include "editing/rs_edit_index.h"
#include "editing/rs_roi_semantics.h"
#include "analysis/classification/rs_pixel_rasterizer.h"
#include "processing/gdal/gdal_dataset_wrapper.h"

#include <QApplication>
#include <QTemporaryDir>

#include <qgsapplication.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgsmapcanvas.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>

#include <gdal.h>

namespace
{

struct W418Fixture
{
    W418Fixture()
    {
        if ( !QgsApplication::instance() )
        {
            static int argc = 1;
            static char arg0[] = "test_app_swarm_w4_18";
            static char arg1[] = "--quiet";
            static char *argv[] = { arg0, arg1, nullptr };
            new QgsApplication( argc, argv, false );
        }
        QgsApplication::initQgis();
        QgsProject::instance()->clear();
    }
    ~W418Fixture() { QgsProject::instance()->clear(); }
};

bool forcedRasterizeFailure()
{
    return true;
}

QString writeTwoBandRaster( const QString &path )
{
    ensureGdalInit();
    const std::array<double, 6> gt = { 0.0, 1.0, 0.0, 1.0, 0.0, -1.0 };
    GDALDatasetH ds = createOutputTiff( path, 2, 1, 2, GDT_Float32, gt,
                                        QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ).toWkt() );
    if ( !ds )
        return QStringLiteral( "create failed" );
    GDALSetRasterNoDataValue( GDALGetRasterBand( ds, 1 ), -9999.0 );
    GDALSetRasterNoDataValue( GDALGetRasterBand( ds, 2 ), -9999.0 );
    const float band1[2] = { 10.0f, -9999.0f };
    const float band2[2] = { -9999.0f, 20.0f };
    if ( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, 2, 1,
                       const_cast<float *>( band1 ), 2, 1, GDT_Float32, 0, 0 ) != CE_None
         || GDALRasterIO( GDALGetRasterBand( ds, 2 ), GF_Write, 0, 0, 2, 1,
                          const_cast<float *>( band2 ), 2, 1, GDT_Float32, 0, 0 ) != CE_None )
    {
        GDALClose( ds );
        return QStringLiteral( "write failed" );
    }
    GDALClose( ds );
    return {};
}

QgsGeometry fullRasterRoi()
{
    return QgsGeometry::fromRect( QgsRectangle( -0.5, -0.5, 2.5, 1.5 ) );
}

} // namespace

TEST_CASE( "annotation interactive tools refuse a missing CAD dock [F-S-app-editing-01-05]",
           "[w4-18][editing][annotation]" )
{
    W418Fixture fx;
    QgsMapCanvas canvas;
    RsAnnotationController controller( QgsProject::instance() );
    CHECK( controller.modifyTool( &canvas, nullptr ) == nullptr );
    CHECK( controller.selectTool( &canvas, nullptr ) == nullptr );
}

TEST_CASE( "editing state schema declares dirty as a schema object [F-S-app-editing-01-06]",
           "[w4-18][editing][agent]" )
{
    W418Fixture fx;
    RsEditAgentTool tool( RsEditAgentTool::Sources{} );
    const Json::Value dirty = tool.outputSchema()["properties"]["editing"]["properties"]["dirty"];
    REQUIRE( dirty.isObject() );
    CHECK( dirty["type"].asString() == "boolean" );
}

TEST_CASE( "edit index drops an entry whose geometry becomes empty [F-S-app-editing-01-03]",
           "[w4-18][editing][index]" )
{
    W418Fixture fx;
    QgsVectorLayer layer( QStringLiteral( "Point?crs=EPSG:4326" ),
                          QStringLiteral( "index-live" ), QStringLiteral( "memory" ) );
    REQUIRE( layer.isValid() );
    QgsFeature f( layer.fields() );
    f.setGeometry( QgsGeometry::fromPointXY( QgsPointXY( 3, 4 ) ) );
    REQUIRE( layer.dataProvider()->addFeature( f ) );
    layer.updateFields();

    RsEditIndex index;
    QString error;
    REQUIRE( index.attach( &layer, &error ) );
    REQUIRE( index.size() == 1 );
    REQUIRE( layer.startEditing() );
    QgsGeometry emptyGeometry;
    REQUIRE( layer.changeGeometry( f.id(), emptyGeometry ) );
    CHECK( index.size() == 0 );
    CHECK( index.intersects( QgsRectangle( 0, 0, 10, 10 ) ).isEmpty() );
}

TEST_CASE( "ROI statistics distinguish rasterize failure from empty coverage [F-S-app-editing-01-04]",
           "[w4-18][editing][roi]" )
{
    W418Fixture fx;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString rasterPath = dir.filePath( QStringLiteral( "two-band.tif" ) );
    REQUIRE( writeTwoBandRaster( rasterPath ).isEmpty() );
    QgsRasterLayer raster( rasterPath, QStringLiteral( "two-band" ), QStringLiteral( "gdal" ) );
    REQUIRE( raster.isValid() );

    struct HookRestoreGuard
    {
        using HookSlot = decltype( &RsPixelRasterizer::sForceRasterizeGeometriesFailure );
        using HookVal = decltype( RsPixelRasterizer::sForceRasterizeGeometriesFailure );
        HookSlot slot;
        HookVal prev;
        ~HookRestoreGuard() { *slot = prev; }
    } hookGuard{ &RsPixelRasterizer::sForceRasterizeGeometriesFailure,
                 RsPixelRasterizer::sForceRasterizeGeometriesFailure };
    RsPixelRasterizer::sForceRasterizeGeometriesFailure = &forcedRasterizeFailure;
    const RsRoiStatsResult failed = RsRoiSemantics::bandStatsPreview(
      &raster, fullRasterRoi(), raster.crs(), {} );

    CHECK_FALSE( failed.ok );
    CHECK( failed.error.contains( QStringLiteral( "rasterization failed" ) ) );
    CHECK_FALSE( failed.error.contains( QStringLiteral( "no pixel centers" ) ) );
}

TEST_CASE( "multi-band valid count is the true intersection of valid pixels [R1-app-P3-27]",
           "[w4-18][editing][roi]" )
{
    W418Fixture fx;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const QString rasterPath = dir.filePath( QStringLiteral( "intersection.tif" ) );
    REQUIRE( writeTwoBandRaster( rasterPath ).isEmpty() );
    QgsRasterLayer raster( rasterPath, QStringLiteral( "intersection" ), QStringLiteral( "gdal" ) );
    REQUIRE( raster.isValid() );

    const RsRoiStatsResult stats = RsRoiSemantics::bandStatsPreview(
      &raster, fullRasterRoi(), raster.crs(), {}, RsRoiSemantics::kDefaultMaxPixels, QVector<int>{ 1, 2 } );
    REQUIRE( stats.ok );
    CHECK( stats.pixelCount == 2 );
    REQUIRE( stats.bands.size() == 2 );
    CHECK( stats.bands[0].validPixelCount == 1 );
    CHECK( stats.bands[1].validPixelCount == 1 );
    CHECK( stats.validPixelCount == 0 );
}
