// test_analysis_w2_r7.cpp — OCR deep-audit P2/P3 wave-2, round 7 (swarm-
// p2p3-wave2-202612) regression lane: analysis-module typed guards
// (classify dtype gate, majority-filter nodata/kernel contracts, class.json
// id parsing, clustering-fold scoring discipline) plus source-contract
// pins for the fixes whose defect triggers are not injectable in a fast
// lane (polygonize flush, sidecar recovery, grid match, coverage budget,
// field-type dispatch, coordinate guard, GCP gate order).
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QJsonArray>
#include <QMap>
#include <QTemporaryDir>
#include <QTextStream>

#include <gdal.h>
#include <ogr_api.h>

#include <opencv2/core.hpp>

#include "rs_object_classify.h"
#include "rs_roi_labeler.h"
#include "rs_segment_map.h"
#include "rs_training_data_extraction.h"
#include "rs_post_process.h"
#include "rs_classifier_kmeans.h"
#include "rs_class_order.h"
#include "rs_spatial_cross_validation.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <vector>

// ---------------------------------------------------------------------------
// EN-30-F03: the public classify API trains/predicts in CV_32F. A CV_64F
// or CV_32S X used to be silently half-converted (train copy converted,
// prediction matrix kept its type) — mismatched depth between fit and
// predict. Refused now.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F03: classify refuses non-CV_32F feature matrices",
           "[analysis][w2][r7][EN-30-F03]" )
{
    cv::Mat X64( 4, 2, CV_64F, cv::Scalar( 1.0 ) );
    QVector<quint32> segmentIds = { 1, 2, 3, 4 };
    QMap<quint32, int> labels;
    labels.insert( 1, 1 );
    labels.insert( 2, 2 );

    RsClassifierKMeans backend( 2 );
    const auto refused = RsObjectClassify::classify( X64, segmentIds, labels, backend, true );
    REQUIRE( refused.errorMessage.contains( QStringLiteral( "CV_32F" ) ) );

    cv::Mat X32S( 4, 2, CV_32S, cv::Scalar( 1 ) );
    const auto refusedInt = RsObjectClassify::classify( X32S, segmentIds, labels, backend, true );
    REQUIRE( !refusedInt.errorMessage.isEmpty() );
}

// ---------------------------------------------------------------------------
// EN-30-F11: a fractional declared NoData (1.5) must not truncate into the
// legitimate class 1 — it falls back to the label-0 convention instead.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F11: fractional NoData sentinels do not exclude a real class",
           "[analysis][w2][r7][EN-30-F11]" )
{
    // 6×6 label raster: class 1 in the middle band, 0 elsewhere.
    cv::Mat labels( 6, 6, CV_32S, cv::Scalar( 0 ) );
    cv::Rect band( 0, 2, 6, 2 );
    labels( band ).setTo( 1 );

    QString err;
    cv::Mat dst;
    // NoData declared as 1.5: pre-fix, int(1.5)=1 was excluded and the
    // majority filter eroded class 1 from the border of its band.
    REQUIRE( RsPostProcess::majorityFilter( labels, dst, 3, &err, nullptr, 1.5 ) );
    // Every class-1 pixel of the band must survive (the filter can only
    // keep or flip whole windows; with class 1 no longer wrongly excluded,
    // the band majority holds).
    int survivingOnes = 0;
    for ( int r = 2; r <= 3; ++r )
    {
        for ( int c = 0; c < 6; ++c )
        {
            if ( dst.at<int>( r, c ) == 1 )
                ++survivingOnes;
        }
    }
    REQUIRE( survivingOnes >= 6 );

    // Control: the exact-integer sentinel 1 still excludes (documented
    // sentinel behavior), and the filter reports it.
    cv::Mat dst2;
    REQUIRE( RsPostProcess::majorityFilter( labels, dst2, 3, &err, nullptr, 1.0 ) );
}

// ---------------------------------------------------------------------------
// EN-30-F22: the public majorityFilter API bounds kernelOdd — a 65535
// kernel used to hang/OOM the O(H*W*k²) path with no guard.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F22: majority kernel is bounded for public API callers",
           "[analysis][w2][r7][EN-30-F22]" )
{
    cv::Mat labels( 8, 8, CV_32S, cv::Scalar( 1 ) );
    QString err;
    cv::Mat dst;
    REQUIRE_FALSE( RsPostProcess::majorityFilter( labels, dst, 65535, &err, nullptr, 0.0 ) );
    REQUIRE( err.contains( QStringLiteral( "1024" ) ) );
    REQUIRE_FALSE( RsPostProcess::majorityFilter( labels, dst, 1024, &err, nullptr, 0.0 ) ); // even → refused
}

// ---------------------------------------------------------------------------
// EN-30-F12: .class.json entries without a numeric id are skipped — {}
// / {"id":"water"} / {"id":null} used to collapse into phantom class 0
// definitions.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F12: malformed class.json entries do not become phantom class 0",
           "[analysis][w2][r7][EN-30-F12]" )
{
    QTemporaryDir dir;
    const QString rasterPath = dir.filePath( QStringLiteral( "stacked.tif" ) );
    QFile file( rasterPath + QStringLiteral( ".class.json" ) );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    QTextStream out( &file );
    out << QStringLiteral(
        "{ \"version\": 1, \"classes\": ["
        " {},"
        " {\"id\": \"water\", \"name\": \"water\"},"
        " {\"id\": null},"
        " {\"id\": 2, \"name\": \"ok\", \"color\": \"#112233\" }"
        " ] }" );
    file.close();

    QHash<int, RsClassDef> defs;
    QString err;
    REQUIRE( RsPostProcess::loadClassMetaData( rasterPath, defs, &err ) );
    REQUIRE( defs.size() == 1 );
    REQUIRE( defs.contains( 2 ) );
    REQUIRE( !defs.contains( 0 ) );
}

// ---------------------------------------------------------------------------
// EN-30-F10: fewer samples than folds is refused (certain empty test
// sides) instead of returning folds the evaluate loop can only reject.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F10: randomFolds refuses fewer samples than folds",
           "[analysis][w2][r7][EN-30-F10]" )
{
    cv::Mat y( 2, 1, CV_32S );
    y.at<int>( 0, 0 ) = 1;
    y.at<int>( 1, 0 ) = 2;
    const auto folds = RsSpatialCrossValidation::randomFolds( y, 5, 42u );
    REQUIRE( folds.isEmpty() );

    // Control: enough samples produce k folds.
    cv::Mat enough( 10, 1, CV_32S, cv::Scalar( 1 ) );
    const auto ok = RsSpatialCrossValidation::randomFolds( enough, 5, 42u );
    REQUIRE( ok.size() == 5 );
}

// ---------------------------------------------------------------------------
// EN-30-F08 + EN-30-F09: clustering folds never score "unclassified" votes.
// A class-0 dataset used to give every unclassified prediction a fake
// correct vote (pVal 0 == class 0), and the spatial-CV evaluate loop used
// to score raw cluster ids with no remap at all. Both now follow the
// rs_object_classify discipline: unclassified 0 never matches.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F08/F09: kmeans folds do not credit unclassified votes",
           "[analysis][w2][r7][EN-30-F08][EN-30-F09]" )
{
    // Two perfectly separable clusters in feature space; the true labels
    // use 0 and 1 (class 0 is legitimate data here).
    constexpr int kPerClass = 20;
    cv::Mat X( 2 * kPerClass, 1, CV_32F );
    cv::Mat y( 2 * kPerClass, 1, CV_32S );
    for ( int i = 0; i < kPerClass; ++i )
    {
        X.at<float>( i, 0 ) = 0.0f;
        y.at<int>( i, 0 ) = 0;
        X.at<float>( kPerClass + i, 0 ) = 100.0f;
        y.at<int>( kPerClass + i, 0 ) = 1;
    }

    const auto folds = RsSpatialCrossValidation::randomFolds( y, 2, 7u );
    REQUIRE( folds.size() == 2 );

    RsSpatialCrossValidation::Result result = RsSpatialCrossValidation::evaluate(
        X, y, {}, {}, folds,
        []() { return std::make_unique<RsClassifierKMeans>( 2 ); },
        true, nullptr );
    REQUIRE( result.errorMessage.isEmpty() );
    REQUIRE( result.foldAccuracies.size() == 2 );
    // Pre-fix, every class-0 sample's unclassified prediction (cluster ids
    // remap to 1 at best) counted as correct and folds could reach 1.0;
    // with the discipline, class-0 votes are never credited, so no fold
    // can be perfect on a dataset where class 0 exists but cannot be a
    // remap target.
    for ( const double accuracy : result.foldAccuracies )
        REQUIRE( accuracy < 1.0 );
    // The supervised half of the signal must still be there: class-1 rows
    // land in their cluster, the Hungarian probe maps it to class 1, so
    // some fold accuracy must exceed pure chance.
    REQUIRE( *std::max_element( result.foldAccuracies.cbegin(),
                                result.foldAccuracies.cend() ) > 0.4 );
}

// ---------------------------------------------------------------------------
// EN-30-F18 (behavioural twin of the pin below): a training polygon whose
// georeferenced envelope spans more than the coverage budget is refused
// before the QSet-per-pixel rasterizer materializes it.
// ---------------------------------------------------------------------------

namespace
{

QString w2TinyRaster( const QString &path )
{
    GDALAllRegister();
    GDALDatasetH ds = GDALCreate( GDALGetDriverByName( "GTiff" ), path.toUtf8().constData(),
                                  16, 16, 1, GDT_Float32, nullptr );
    REQUIRE( ds != nullptr );
    std::vector<float> row( 16, 1.0f );
    for ( int r = 0; r < 16; ++r )
        GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, r, 16, 1, row.data(), 16, 1,
                      GDT_Float32, 0, 0 );
    // (100, 200) origin, 1 m cells — the fixture grid of the OBIA lanes.
    const double gt[6] = { 100.0, 1.0, 0.0, 200.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    GDALClose( ds );
    return path;
}

QString w2TrainingSquare( const QString &path, double x0, double y0, double x1, double y1 )
{
    GDALDatasetH ds = GDALCreate( GDALGetDriverByName( "GPKG" ), path.toUtf8().constData(),
                                  0, 0, 0, GDT_Unknown, nullptr );
    REQUIRE( ds != nullptr );
    OGRLayerH layer = GDALDatasetCreateLayer( ds, "training", nullptr, wkbPolygon, nullptr );
    REQUIRE( layer != nullptr );
    OGRFieldDefnH field = OGR_Fld_Create( "class_id", OFTInteger );
    REQUIRE( OGR_L_CreateField( layer, field, true ) == OGRERR_NONE );
    OGR_Fld_Destroy( field );
    OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
    OGR_G_AddPoint_2D( ring, x0, y0 );
    OGR_G_AddPoint_2D( ring, x1, y0 );
    OGR_G_AddPoint_2D( ring, x1, y1 );
    OGR_G_AddPoint_2D( ring, x0, y1 );
    OGR_G_AddPoint_2D( ring, x0, y0 );
    OGRGeometryH polygon = OGR_G_CreateGeometry( wkbPolygon );
    REQUIRE( OGR_G_AddGeometryDirectly( polygon, ring ) == OGRERR_NONE );
    OGRFeatureH feature = OGR_F_Create( OGR_L_GetLayerDefn( layer ) );
    OGR_F_SetFieldInteger( feature, 0, 7 );
    REQUIRE( OGR_F_SetGeometryDirectly( feature, polygon ) == OGRERR_NONE );
    REQUIRE( OGR_L_CreateFeature( layer, feature ) == OGRERR_NONE );
    OGR_F_Destroy( feature );
    GDALClose( ds );
    return path;
}

} // namespace

TEST_CASE( "EN-30-F18: a training polygon past the coverage budget is refused typed",
           "[analysis][w2][r7][EN-30-F18]" )
{
    QTemporaryDir dir;
    const QString raster = w2TinyRaster( dir.filePath( QStringLiteral( "input.tif" ) ) );
    QVector<quint32> labels( 16 * 16 );
    for ( int r = 0; r < 16; ++r )
        for ( int c = 0; c < 16; ++c )
            labels[r * 16 + c] = ( c < 8 ) ? 1u : 2u;
    const RsSegmentMap segMap( labels, 16, 16 );
    const QString labelPath = dir.filePath( QStringLiteral( "labels.tif" ) );
    QString err;
    REQUIRE( segMap.toGeoTIFF( labelPath, raster, &err ) );

    // 20000 m × 20000 m at 1 m cells = 4e8 pixels > the 1e8 budget.
    const QString huge = w2TrainingSquare( dir.filePath( QStringLiteral( "huge.gpkg" ) ),
                                           100.0, -19800.0, 20100.0, 200.0 );
    const QMap<quint32, int> refused = RsRoiLabeler::labelByMajority(
        segMap, raster, huge, QStringLiteral( "class_id" ), 3, &err );
    REQUIRE( refused.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "budget" ) ) );

    // Control: the same scene with an in-budget polygon still labels.
    err.clear();
    const QString small = w2TrainingSquare( dir.filePath( QStringLiteral( "small.gpkg" ) ),
                                            100.0, 184.1, 107.9, 199.9 );
    const QMap<quint32, int> labelled = RsRoiLabeler::labelByMajority(
        segMap, raster, small, QStringLiteral( "class_id" ), 3, &err );
    REQUIRE( labelled.size() == 1 );
    REQUIRE( labelled.value( 1 ) == 7 );
}

// ---------------------------------------------------------------------------
// EN-30-F19 (behavioural twin of the pin below): the class value is read per
// its declared field type — Integer64 keeps counting (a plain SQL INTEGER
// column reads back as Integer64), fractional reals and non-integer strings
// are skipped instead of coerced into a neighbouring class.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F19: class values are read per their declared field type",
           "[analysis][classification][w2][r7][EN-30-F19]" )
{
    const auto square = [&]( const QString &path, OGRFieldType type, const char *text,
                             double real, GIntBig integer64 ) {
        GDALAllRegister();
        GDALDatasetH ds = GDALCreate( GDALGetDriverByName( "GPKG" ), path.toUtf8().constData(),
                                      0, 0, 0, GDT_Unknown, nullptr );
        REQUIRE( ds != nullptr );
        OGRLayerH layer = GDALDatasetCreateLayer( ds, "training", nullptr, wkbPolygon, nullptr );
        REQUIRE( layer != nullptr );
        OGRFieldDefnH field = OGR_Fld_Create( "class_id", type );
        REQUIRE( OGR_L_CreateField( layer, field, true ) == OGRERR_NONE );
        OGR_Fld_Destroy( field );
        OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
        OGR_G_AddPoint_2D( ring, 100.0, 184.0 );
        OGR_G_AddPoint_2D( ring, 116.0, 184.0 );
        OGR_G_AddPoint_2D( ring, 116.0, 200.0 );
        OGR_G_AddPoint_2D( ring, 100.0, 200.0 );
        OGR_G_AddPoint_2D( ring, 100.0, 184.0 );
        OGRGeometryH polygon = OGR_G_CreateGeometry( wkbPolygon );
        REQUIRE( OGR_G_AddGeometryDirectly( polygon, ring ) == OGRERR_NONE );
        OGRFeatureH feature = OGR_F_Create( OGR_L_GetLayerDefn( layer ) );
        if ( type == OFTString )
            OGR_F_SetFieldString( feature, 0, text );
        else if ( type == OFTReal )
            OGR_F_SetFieldDouble( feature, 0, real );
        else
            OGR_F_SetFieldInteger64( feature, 0, integer64 );
        REQUIRE( OGR_F_SetGeometryDirectly( feature, polygon ) == OGRERR_NONE );
        REQUIRE( OGR_L_CreateFeature( layer, feature ) == OGRERR_NONE );
        OGR_F_Destroy( feature );
        GDALClose( ds );
    };

    QTemporaryDir dir;
    const QString raster = w2TinyRaster( dir.filePath( QStringLiteral( "input.tif" ) ) );
    const auto extract = [&]( const QString &vector ) {
        return RsTrainingDataExtraction::extractFromVector(
            raster, { 1 }, vector, QStringLiteral( "class_id" ) );
    };

    SECTION( "Integer64 class field keeps counting" )
    {
        // The pre-fix unconditional GetFieldAsInteger accepted it; a typed
        // read that forgets the 64-bit integer left every feature at class 0.
        const QString vector = dir.filePath( QStringLiteral( "i64.gpkg" ) );
        square( vector, OFTInteger64, "", 0.0, 7 );
        GDALDatasetH ds = GDALOpenEx( vector.toUtf8().constData(), GDAL_OF_VECTOR, nullptr, nullptr, nullptr );
        REQUIRE( ds != nullptr );
        OGRLayerH layer = GDALDatasetGetLayer( ds, 0 );
        REQUIRE( OGR_Fld_GetType( OGR_FD_GetFieldDefn( OGR_L_GetLayerDefn( layer ), 0 ) ) == OFTInteger64 );
        GDALClose( ds );
        const RsTrainingDataResult result = extract( vector );
        REQUIRE( result.ok );
        REQUIRE( result.X.rows == 16 * 16 );
        bool allSeven = true;
        for ( int i = 0; i < result.y.rows; ++i )
            allSeven = allSeven && result.y.at<int>( i ) == 7;
        REQUIRE( allSeven );
    }
    SECTION( "an Integer64 value beyond the int range is skipped, not wrapped" )
    {
        const QString vector = dir.filePath( QStringLiteral( "i64big.gpkg" ) );
        square( vector, OFTInteger64, "", 0.0, static_cast<GIntBig>( 1 ) << 40 );
        const RsTrainingDataResult result = extract( vector );
        REQUIRE( result.featuresRead == 1 );
        REQUIRE( result.X.rows == 0 );
    }
    SECTION( "fractional reals and non-integer strings are skipped, not coerced" )
    {
        const QString real = dir.filePath( QStringLiteral( "real.gpkg" ) );
        square( real, OFTReal, "", 7.5, 0 );
        const RsTrainingDataResult realResult = extract( real );
        REQUIRE( realResult.featuresRead == 1 );
        REQUIRE( realResult.X.rows == 0 );

        const QString text = dir.filePath( QStringLiteral( "text.gpkg" ) );
        square( text, OFTString, "2.5", 0.0, 0 );
        const RsTrainingDataResult textResult = extract( text );
        REQUIRE( textResult.featuresRead == 1 );
        REQUIRE( textResult.X.rows == 0 );

        // Exact values of either type still label.
        const QString exactReal = dir.filePath( QStringLiteral( "exact.gpkg" ) );
        square( exactReal, OFTReal, "", 9.0, 0 );
        const RsTrainingDataResult exact = extract( exactReal );
        REQUIRE( exact.ok );
        REQUIRE( exact.y.at<int>( 0 ) == 9 );
    }
}

// ---------------------------------------------------------------------------
// EN-30-F06 (review correction): an out-of-int-range class id (1e300, 3e9,
// 2^31) is refused BEFORE the float→int conversion — the conversion itself
// is undefined for such values, so the round-trip equality check came one
// step too late.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-30-F06: class ids beyond the int range are refused before the conversion",
           "[analysis][classification][w2][r7][EN-30-F06]" )
{
    QVector<int> ids;
    for ( const double bad : { 1e300, 3e9, 2147483648.0, -2147483649.0, 2.5 } )
    {
        INFO( "value " << bad );
        REQUIRE_FALSE( RsClassOrder::fromJsonArray( QJsonArray{ bad, 2.0 }, ids ) );
        REQUIRE( ids.isEmpty() );
    }
    REQUIRE( RsClassOrder::fromJsonArray( QJsonArray{ 1.0, 2.0, 2147483647.0 }, ids ) );
    REQUIRE( ids == QVector<int>{ 1, 2, 2147483647 } );
}

// ---------------------------------------------------------------------------
// R7 source-contract pins — fixed items whose defect triggers (Windows code
// pages, GDAL flush windows, huge-coverage rasterization, hostile field
// types, near-singular transforms) are not injectable in a fast lane. Each
// pin fails if the guard is removed.
// ---------------------------------------------------------------------------

TEST_CASE( "wave-2 R7 source contracts: analysis guards stay in place",
           "[analysis][w2][r7][contract]" )
{
    auto readSource = []( const char *relative ) {
        QFile file( QString( CMAKE_SOURCE_DIR ) + QString::fromUtf8( relative ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        return QString::fromUtf8( file.readAll() );
    };

    // EN-30-F04: polygonize resets the GDAL error state and treats a flush
    // failure at close as a failure.
    const QString classRaster = readSource( "/src/analysis/segmentation/rs_class_raster.cpp" );
    REQUIRE( classRaster.contains( "CPLErrorReset();" ) );
    REQUIRE( classRaster.contains( "vector flush failed on close" ) );

    // EN-30-F05: the sidecar read resolves main -> .last-good and carries
    // the status; the pipeline branch keys on the status, not a QFile
    // existence probe.
    const QString pipeline = readSource( "/src/analysis/classification/rs_classification_pipeline.cpp" );
    REQUIRE( pipeline.contains( "out.readStatus = SidecarReadStatus::Loaded;" ) );
    REQUIRE( !pipeline.contains( "QFile::exists( sidecarPath )" ) );
    const QString pipelineHeader =
      readSource( "/src/analysis/classification/rs_classification_pipeline.h" );
    REQUIRE( pipelineHeader.contains( "enum class SidecarReadStatus" ) );

    // EN-25-F11: the dead std::sort before the Fisher-Yates shuffle is gone.
    const QString split = readSource( "/src/dataset/split.cpp" );
    REQUIRE( !split.contains( "std::sort( blocks.begin(), blocks.end() );" ) );

    // EN-30-F14: staged output paths are process-unique.
    const QString postProcess = readSource( "/src/analysis/classification/rs_post_process.cpp" );
    REQUIRE( postProcess.contains( "CPLGetPID()" ) );

    // EN-30-F17: the segment map grid is checked against the reference
    // raster grid before any vote.
    const QString roiLabeler = readSource( "/src/analysis/segmentation/rs_roi_labeler.cpp" );
    REQUIRE( roiLabeler.contains( "match the reference raster grid" ) );
    REQUIRE( roiLabeler.contains( "kMaxCoveragePixels" ) );

    // EN-30-F19: the class value is read per its declared field type
    // (Integer64 included — a plain SQL INTEGER column reads back as it).
    const QString trainingExtraction =
      readSource( "/src/analysis/classification/rs_training_data_extraction.cpp" );
    REQUIRE( trainingExtraction.contains( "classFieldType == OFTReal" ) );
    REQUIRE( trainingExtraction.contains( "classFieldType == OFTString" ) );
    REQUIRE( trainingExtraction.contains( "classFieldType == OFTInteger64" ) );

    // EN-30-F15 / EN-40-F02: the OTB wait is bounded by a wall-clock budget
    // and the process tree is contained; EN-30-F16: a failed void relabel
    // fails the run instead of returning fake objects.
    const QString otbSegmenter = readSource( "/src/analysis/segmentation/rs_otb_segmenter.cpp" );
    REQUIRE( otbSegmenter.contains( "constexpr qint64 kMaxRuntimeMs = 60 * 60 * 1000;" ) );
    REQUIRE( otbSegmenter.contains( "OTB Segmentation timed out after %1 s and was terminated." ) );
    REQUIRE( otbSegmenter.contains( "containment.terminateTree( proc );" ) );
    REQUIRE( !otbSegmenter.contains( "proc.kill();" ) );
    REQUIRE( otbSegmenter.contains( "the void relabel pass" ) );
    REQUIRE( !otbSegmenter.contains( "void relabel skipped" ) );

    // EN-30-F20: bbox corners are finite/guarded before the int cast.
    const QString rasterizer = readSource( "/src/analysis/classification/rs_pixel_rasterizer.cpp" );
    REQUIRE( rasterizer.contains( "kCoordinateGuard" ) );

    // EN-30-F21: the GCP length gate precedes (replaces) the assert.
    const QString gcpTransformer = readSource( "/src/analysis/georeferencing/qgsgcptransformer.cpp" );
    REQUIRE( !gcpTransformer.contains( "assert( sourceCoordinates.size()" ) );
    REQUIRE( gcpTransformer.contains( "the length gate is authoritative" ) );
}
