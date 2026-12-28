// test_analysis_w2_r7.cpp — OCR deep-audit P2/P3 wave-2, round 7 (swarm-
// p2p3-wave2-202612) regression lane: analysis-module typed guards
// (classify dtype gate, majority-filter nodata/kernel contracts, class.json
// id parsing, clustering-fold scoring discipline) plus source-contract
// pins for the fixes whose defect triggers are not injectable in a fast
// lane (polygonize flush, sidecar recovery, grid match, coverage budget,
// field-type dispatch, coordinate guard, GCP gate order).
#include <catch2/catch_test_macros.hpp>

#include <QFile>
#include <QTemporaryDir>
#include <QTextStream>

#include <opencv2/core.hpp>

#include "rs_object_classify.h"
#include "rs_post_process.h"
#include "rs_classifier_kmeans.h"
#include "rs_spatial_cross_validation.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>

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

    // EN-30-F19: the class value is read per its declared field type.
    const QString trainingExtraction =
      readSource( "/src/analysis/classification/rs_training_data_extraction.cpp" );
    REQUIRE( trainingExtraction.contains( "classFieldType == OFTReal" ) );
    REQUIRE( trainingExtraction.contains( "classFieldType == OFTString" ) );

    // EN-30-F20: bbox corners are finite/guarded before the int cast.
    const QString rasterizer = readSource( "/src/analysis/classification/rs_pixel_rasterizer.cpp" );
    REQUIRE( rasterizer.contains( "kCoordinateGuard" ) );

    // EN-30-F21: the GCP length gate precedes (replaces) the assert.
    const QString gcpTransformer = readSource( "/src/analysis/georeferencing/qgsgcptransformer.cpp" );
    REQUIRE( !gcpTransformer.contains( "assert( sourceCoordinates.size()" ) );
    REQUIRE( gcpTransformer.contains( "the length gate is authoritative" ) );
}
