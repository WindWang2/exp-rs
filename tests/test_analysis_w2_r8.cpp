// test_analysis_w2_r8.cpp — OCR deep-audit P2/P3 wave-2, round 8
// (swarm-p2p3-wave2-202612) regression lane: analysis numeric/JSON guards
// (calibration coefficient typing, pixel-window cast domain, segment-map
// uint32 float bound) plus source-contract pins.
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include <gdal_priv.h>

#include "rs_probability_calibration.h"
#include "rs_pixel_window.h"
#include "rs_segment_map.h"

#include <cmath>

// ---------------------------------------------------------------------------
// EN-40-F04: calibration sidecars with string/bool/null coefficients are
// malformed — they used to coerce to 0.0 and flatten every probability to
// 0.5 through a sigmoid(0·x+0).
// ---------------------------------------------------------------------------

TEST_CASE( "EN-40-F04: non-number calibration coefficients reject the model",
           "[analysis][w2][r8][EN-40-F04]" )
{
    // Schema: version 1, method "platt", classIds, platt.a/platt.b arrays.
    QJsonArray classIds;
    classIds.append( 1 );
    classIds.append( 2 );
    QJsonArray aBad;
    aBad.append( 1.5 );
    aBad.append( QStringLiteral( "not-a-number" ) );
    QJsonArray bArr;
    bArr.append( 0.5 );
    bArr.append( 0.5 );
    QJsonObject platt;
    platt.insert( QStringLiteral( "a" ), aBad );
    platt.insert( QStringLiteral( "b" ), bArr );
    QJsonObject root;
    root.insert( QStringLiteral( "version" ), 1 );
    root.insert( QStringLiteral( "method" ), QStringLiteral( "platt" ) );
    root.insert( QStringLiteral( "classIds" ), classIds );
    root.insert( QStringLiteral( "platt" ), platt );

    RsCalibrationModel model;
    // A string coefficient must not coerce into an (all-zero) model: the
    // fromJson contract is false + reset.
    REQUIRE_FALSE( model.fromJson( root ) );

    // Control: numeric coefficients parse.
    QJsonArray aGood;
    aGood.append( 1.5 );
    aGood.append( 2.5 );
    QJsonObject numericPlatt;
    numericPlatt.insert( QStringLiteral( "a" ), aGood );
    numericPlatt.insert( QStringLiteral( "b" ), bArr );
    root.insert( QStringLiteral( "platt" ), numericPlatt );
    REQUIRE( model.fromJson( root ) );
}

// ---------------------------------------------------------------------------
// EN-40-F05: extreme extents / tiny pixel sizes push the inverted corners
// out of the int domain — the window is refused instead of wrapping.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-40-F05: out-of-int pixel windows are clamped in the double domain, not wrapped",
           "[analysis][w2][r8][EN-40-F05]" )
{
    // 1e-9 m pixels over a huge extent: inverted corners land far beyond
    // 2^31 in pixel space. The extent covers the whole raster, so the
    // double-domain clamp yields exactly the raster window — never a
    // wrapped bogus window, and never a silently dropped overlap.
    double gt[6] = { 0.0, 1e-9, 0.0, 0.0, 0.0, 1e-9 };
    QgsRectangle extent( 0.0, 0.0, 1.0e12, 1.0e12 );
    const RsPixelWindow window = rsMapExtentToPixelWindow( extent, gt, 1000, 1000 );
    REQUIRE( window.valid );
    REQUIRE( window.x0 == 0 );
    REQUIRE( window.y0 == 0 );
    REQUIRE( window.x1 == 1000 );
    REQUIRE( window.y1 == 1000 );

    // A finite extent entirely off the raster clamps to an empty window.
    QgsRectangle offRaster( -5.0e9, -5.0e9, -4.0e9, -4.0e9 );
    REQUIRE_FALSE( rsMapExtentToPixelWindow( offRaster, gt, 1000, 1000 ).valid );

    // Control: a sane extent/window still produces a valid, clamped window.
    double sane[6] = { 500000.0, 10.0, 0.0, 4000000.0, 0.0, -10.0 };
    QgsRectangle normal( 500000.0, 3990000.0, 501000.0, 4000000.0 );
    const RsPixelWindow ok = rsMapExtentToPixelWindow( normal, sane, 1000, 1000 );
    REQUIRE( ok.valid );
}

// ---------------------------------------------------------------------------
// EN-40-F01: a Float32 segment raster carrying 2^32 loads with that pixel
// mapped to label 0 — the old bound (static_cast<float>(UINT32_MAX) - 1.0f)
// rounded right back to 2^32 and let the value into a UB cast.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-40-F01: 2^32 float labels load as label 0 without UB",
           "[analysis][w2][r8][EN-40-F01]" )
{
    GDALAllRegister();
    QTemporaryDir dir;
    const QString path = dir.filePath( QStringLiteral( "labels.tif" ) );

    GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GTiff" );
    REQUIRE( driver != nullptr );
    GDALDataset *ds = driver->Create( path.toUtf8().constData(), 4, 1, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    float row[4] = { 1.0f, 2.0f, 4294967296.0f /* 2^32 */, -3.0f };
    ds->GetRasterBand( 1 )->RasterIO( GF_Write, 0, 0, 4, 1, row, 4, 1, GDT_Float32, 0, 0 );
    GDALClose( ds );

    const RsSegmentMap map = RsSegmentMap::fromGeoTIFF( path );
    REQUIRE( map.width() == 4 );
    REQUIRE( map.height() == 1 );
    // 1 and 2 keep their labels; 2^32 and the negative value map to 0.
    REQUIRE( map.labelAt( 0, 0 ) == 1 );
    REQUIRE( map.labelAt( 0, 1 ) == 2 );
    REQUIRE( map.labelAt( 0, 2 ) == 0 );
    REQUIRE( map.labelAt( 0, 3 ) == 0 );
}

// ---------------------------------------------------------------------------
// R8 source-contract pins — fixes whose defect triggers are not injectable
// in a fast lane. Each pin fails if the guard is removed.
// ---------------------------------------------------------------------------

TEST_CASE( "wave-2 R8 source contracts: analysis guards stay in place",
           "[analysis][w2][r8][contract]" )
{
    auto readSource = []( const char *relative ) {
        QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        return QString::fromUtf8( file.readAll() );
    };

    // EN-30-F23: the GCP list is RAII-owned (no hand-rolled new[]/delete[]).
    const QString gcpTransformer = readSource( "/src/analysis/georeferencing/qgsgcptransformer.cpp" );
    REQUIRE( gcpTransformer.contains( QStringLiteral( "std::vector<GDAL_GCP> gcpList" ) ) );
    REQUIRE( !gcpTransformer.contains( QStringLiteral( "new GDAL_GCP[n]" ) ) );

    // EN-31-F04 / X-EN-02-F02 (already-fixed, pinned): the quantize scale
    // guard keeps extreme-but-finite ranges out of the float->int UB.
    const QString segmenter = readSource( "/src/analysis/segmentation/rs_simple_segmenter.cpp" );
    REQUIRE( segmenter.contains( QStringLiteral( "X-EN-02-F02" ) ) );

    // EN-40-F01: the segment-map uint32 bound is the largest float below 2^32.
    const QString segmentMap = readSource( "/src/analysis/segmentation/rs_segment_map.cpp" );
    REQUIRE( segmentMap.contains( QStringLiteral( "4294967040.0f" ) ) );

    // X-EN-04-F17 / X-EN-04-F24 (already-fixed, pinned): atomic project and
    // scaler saves through QSaveFile.
    const QString project = readSource( "/src/analysis/classification/rs_classification_project.cpp" );
    REQUIRE( project.contains( QStringLiteral( "QSaveFile" ) ) );
    const QString scaler = readSource( "/src/analysis/classification/rs_feature_scaler.cpp" );
    REQUIRE( scaler.contains( QStringLiteral( "QSaveFile" ) ) );

    // X-IO-02-F11 (already-fixed, pinned): supervised KMeans remap failure
    // refuses the run instead of publishing raw cluster ids.
    const QString pipeline = readSource( "/src/analysis/classification/rs_classification_pipeline.cpp" );
    REQUIRE( pipeline.contains( QStringLiteral( "refusing to publish raw cluster IDs" ) ) );

    // EN-26-F10 (already-fixed, pinned): Welford accumulation in the matrix.
    const QString matrix = readSource( "/src/experiment/experiment_matrix.cpp" );
    REQUIRE( matrix.contains( QStringLiteral( "EN-26-F10" ) ) );
}
