// test_object_hierarchy.cpp — Hierarchical OBIA V1 unit tests (#16–#21).
// Pure analysis: no OTB binary required, no QWidget.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "analysis/segmentation/rs_parent_link.h"
#include "analysis/segmentation/rs_object_hierarchy.h"
#include "analysis/segmentation/rs_segmenter_port.h"
#include "analysis/segmentation/rs_hierarchy_features.h"
#include "analysis/segmentation/rs_class_raster.h"
#include "analysis/segmentation/rs_object_classify.h"
#include "analysis/segmentation/rs_segment_features.h"
#include "analysis/segmentation/rs_segment_map.h"
#include "analysis/segmentation/rs_otb_segmenter.h"
#include "analysis/segmentation/rs_majority_vote.h"
#include "analysis/segmentation/rs_roi_labeler.h"
#include "analysis/classification/rs_pixel_rasterizer.h"
#include "operators/framework/tool_path_manager.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <gdal.h>
#include <gdal_priv.h>
#include <ogr_api.h>
#include <ogr_spatialref.h>
#include <cpl_conv.h>
#include <cstdint>
#include <limits>

using Catch::Approx;

// ---------------------------------------------------------------------------
// Fixtures
// ---------------------------------------------------------------------------

// 4x4 fine:
//  1 1 2 2
//  1 1 2 2
//  3 3 4 4
//  3 3 4 4
static RsSegmentMap makeFineMap()
{
    QVector<quint32> labels = {
        1, 1, 2, 2,
        1, 1, 2, 2,
        3, 3, 4, 4,
        3, 3, 4, 4
    };
    return RsSegmentMap( labels, 4, 4 );
}

// 4x4 coarse majority parents:
//  10 10 10 10
//  10 10 10 10
//  20 20 20 20
//  20 20 20 20
// fine 1,2 → 10; fine 3,4 → 20
static RsSegmentMap makeCoarseMap()
{
    QVector<quint32> labels = {
        10, 10, 10, 10,
        10, 10, 10, 10,
        20, 20, 20, 20,
        20, 20, 20, 20
    };
    return RsSegmentMap( labels, 4, 4 );
}

// ---------------------------------------------------------------------------
// #16 Parent-link
// ---------------------------------------------------------------------------

TEST_CASE( "ParentLink majority maps fine to coarse", "[hierarchy][parentlink]" )
{
    RsPixelMajorityParentLink linker;
    const auto fine = makeFineMap();
    const auto coarse = makeCoarseMap();

    RsParentTable t = linker.link( fine, coarse );
    REQUIRE( t.ok );
    REQUIRE( t.fineToParent.value( 1 ) == 10 );
    REQUIRE( t.fineToParent.value( 2 ) == 10 );
    REQUIRE( t.fineToParent.value( 3 ) == 20 );
    REQUIRE( t.fineToParent.value( 4 ) == 20 );
    REQUIRE( t.fineToParent.size() == 4 );
}

TEST_CASE( "ParentLink tie breaks to smaller coarse id", "[hierarchy][parentlink]" )
{
    // 2x2 fine all id 1; coarse half 5 half 7 (equal votes) → parent 5
    QVector<quint32> fineL = { 1, 1, 1, 1 };
    QVector<quint32> coarseL = { 7, 5, 7, 5 };
    RsSegmentMap fine( fineL, 2, 2 );
    RsSegmentMap coarse( coarseL, 2, 2 );

    RsPixelMajorityParentLink linker;
    RsParentTable t = linker.link( fine, coarse );
    REQUIRE( t.ok );
    REQUIRE( t.fineToParent.value( 1 ) == 5 );
}

TEST_CASE( "ParentLink orphan when no valid coarse votes", "[hierarchy][parentlink]" )
{
    // fine 1 over coarse 0 only → parent 0
    QVector<quint32> fineL = { 1, 1, 1, 1 };
    QVector<quint32> coarseL = { 0, 0, 0, 0 };
    RsSegmentMap fine( fineL, 2, 2 );
    RsSegmentMap coarse( coarseL, 2, 2 );

    RsPixelMajorityParentLink linker;
    RsParentTable t = linker.link( fine, coarse );
    REQUIRE( t.ok );
    REQUIRE( t.fineToParent.value( 1 ) == 0 );
}

TEST_CASE( "ParentLink skips label 0 and size mismatch fails", "[hierarchy][parentlink]" )
{
    QVector<quint32> fineL = {
        0, 1, 1, 0,
        0, 1, 1, 0
    };
    QVector<quint32> coarseL = {
        0, 9, 9, 0,
        0, 9, 9, 0
    };
    RsSegmentMap fine( fineL, 4, 2 );
    RsSegmentMap coarse( coarseL, 4, 2 );

    RsPixelMajorityParentLink linker;
    RsParentTable t = linker.link( fine, coarse );
    REQUIRE( t.ok );
    REQUIRE( t.fineToParent.contains( 1 ) );
    REQUIRE( !t.fineToParent.contains( 0 ) );
    REQUIRE( t.fineToParent.value( 1 ) == 9 );

    // Size mismatch
    RsSegmentMap wrong( QVector<quint32>( 9, 1 ), 3, 3 );
    RsParentTable bad = linker.link( fine, wrong );
    REQUIRE( !bad.ok );
    REQUIRE( bad.errorMessage.contains( QStringLiteral( "mismatch" ), Qt::CaseInsensitive ) );
}

TEST_CASE( "ParentLink visits every pixel on a wide index", "[hierarchy][parentlink]" )
{
    // #2735: the scan index is qsizetype (labels().size() is qsizetype),
    // and the vote counter is int64_t. An int bound goes negative above
    // INT_MAX, the vote loop does not run, and every fine id is stored
    // with parent 0 while table.ok stays true. Allocating past INT_MAX is
    // not practical; this modest map still calls link(), and the last pixel
    // must be visited — a short or negative bound would skip it.
    QVector<quint32> fineL( 6, 0 );
    fineL[0] = 1;
    fineL[5] = 2;
    QVector<quint32> coarseL = { 10, 0, 0, 0, 0, 20 };
    RsSegmentMap fine( fineL, 3, 2 );
    RsSegmentMap coarse( coarseL, 3, 2 );

    RsPixelMajorityParentLink linker;
    const RsParentTable t = linker.link( fine, coarse );
    REQUIRE( t.ok );
    REQUIRE( t.fineToParent.value( 1 ) == 10 );
    REQUIRE( t.fineToParent.value( 2 ) == 20 );
    REQUIRE( t.fineToParent.size() == 2 );
}

// ---------------------------------------------------------------------------
// #16 Hierarchy store
// ---------------------------------------------------------------------------

TEST_CASE( "Hierarchy stores levels and parent/children queries", "[hierarchy]" )
{
    auto fine = makeFineMap();
    auto coarse = makeCoarseMap();
    RsPixelMajorityParentLink linker;
    RsParentTable edge = linker.link( fine, coarse );
    REQUIRE( edge.ok );

    RsObjectHierarchy h;
    QString err;
    REQUIRE( h.setLevels( { fine, coarse }, { edge }, &err ) );
    REQUIRE( h.levelCount() == 2 );
    REQUIRE( h.level( 0 ).segmentCount() == 4 );
    REQUIRE( h.level( 1 ).segmentCount() == 2 );

    REQUIRE( h.parentOf( 0, 1 ) == 10 );
    REQUIRE( h.parentOf( 0, 3 ) == 20 );
    REQUIRE( h.parentOf( 0, 99 ) == 0 );

    auto kids10 = h.childrenOf( 1, 10 );
    REQUIRE( kids10.size() == 2 );
    REQUIRE( kids10.contains( 1 ) );
    REQUIRE( kids10.contains( 2 ) );

    REQUIRE( h.childCount( 1, 10 ) == 2 );
    REQUIRE( h.childCount( 0, 1 ) == 0 ); // finest has no children

    // area fine1 = 4, parent10 = 8 → 0.5
    REQUIRE( h.areaRatioToParent( 0, 1 ) == Approx( 0.5 ) );
    REQUIRE( h.areaRatioToParent( 1, 10 ) == Approx( 0.0 ) ); // coarsest: no parent
}

TEST_CASE( "areaRatioToParent divides 64-bit pixel counts", "[hierarchy]" )
{
    // #2736: pixelCount() stays the 32-bit API. The ratio must use
    // pixelCount64, so an area above INT_MAX does not truncate to <= 0
    // and return 0. The INT_MAX map is too large to allocate; this modest
    // map checks the call. The two counters agree only because it is small.
    auto fine = makeFineMap();
    auto coarse = makeCoarseMap();
    RsPixelMajorityParentLink linker;
    const RsParentTable edge = linker.link( fine, coarse );
    REQUIRE( edge.ok );

    RsObjectHierarchy h;
    REQUIRE( h.setLevels( { fine, coarse }, { edge } ) );

    const int64_t child = h.level( 0 ).pixelCount64( 1 );
    const int64_t parent = h.level( 1 ).pixelCount64( 10 );
    REQUIRE( child > 0 );
    REQUIRE( parent > child );
    REQUIRE( h.areaRatioToParent( 0, 1 )
             == Approx( static_cast<double>( child ) / static_cast<double>( parent ) ) );
}

TEST_CASE( "Hierarchy setLevels rejects grid size mismatch", "[hierarchy]" )
{
    RsSegmentMap a( QVector<quint32>( 4, 1 ), 2, 2 );
    RsSegmentMap b( QVector<quint32>( 9, 1 ), 3, 3 );
    RsParentTable emptyTable;
    emptyTable.ok = true;

    RsObjectHierarchy h;
    QString err;
    REQUIRE_FALSE( h.setLevels( { a, b }, { emptyTable }, &err ) );
    REQUIRE( h.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "mismatch" ), Qt::CaseInsensitive ) );
}

// ---------------------------------------------------------------------------
// #17 buildLevels with fake segmenter
// ---------------------------------------------------------------------------

class FakeSegmenter : public RsSegmenterPort
{
  public:
    QVector<RsSegmentMap> maps;
    QVector<RsLevelSpec> seenSpecs;
    int callCount = 0;
    int failAt = -1;

    RsSegmenterResult segment( const QString &rasterPath,
                               const RsLevelSpec &spec,
                               const std::function<bool()> & ) override
    {
        Q_UNUSED( rasterPath );
        seenSpecs.append( spec );
        RsSegmenterResult r;
        if ( failAt >= 0 && callCount == failAt )
        {
            r.errorMessage = QStringLiteral( "fake fail at %1" ).arg( callCount );
            ++callCount;
            return r;
        }
        if ( callCount >= maps.size() )
        {
            r.errorMessage = QStringLiteral( "no more maps" );
            ++callCount;
            return r;
        }
        r.segMap = maps[callCount];
        r.ok = true;
        ++callCount;
        return r;
    }
};

TEST_CASE( "buildLevels segments then links with injected fake", "[hierarchy][buildLevels]" )
{
    FakeSegmenter fake;
    fake.maps = { makeFineMap(), makeCoarseMap() };

    RsLevelSpec fineSpec;
    fineSpec.filter = RsLevelSpec::Filter::MeanShift;
    fineSpec.spatialRadius = 3;
    fineSpec.name = QStringLiteral( "fine" );

    RsLevelSpec coarseSpec;
    coarseSpec.filter = RsLevelSpec::Filter::Watershed;
    coarseSpec.watershedThreshold = 0.05;
    coarseSpec.name = QStringLiteral( "coarse" );

    RsObjectHierarchy h;
    RsPixelMajorityParentLink linker;
    QString err;
    const bool ok = h.buildLevels( QStringLiteral( "/tmp/dummy.tif" ),
                                   { fineSpec, coarseSpec }, fake, linker, &err );
    INFO( "buildLevels err=" << err.toStdString()
                             << " callCount=" << fake.callCount );
    REQUIRE( ok );
    REQUIRE( fake.callCount == 2 );
    REQUIRE( fake.seenSpecs.size() == 2 );
    REQUIRE( fake.seenSpecs[0].filter == RsLevelSpec::Filter::MeanShift );
    REQUIRE( fake.seenSpecs[1].filter == RsLevelSpec::Filter::Watershed );

    REQUIRE( h.levelCount() == 2 );
    REQUIRE( h.parentOf( 0, 1 ) == 10 );
    REQUIRE( h.childrenOf( 1, 20 ).contains( 4 ) );
}

TEST_CASE( "buildLevels fails clearly when a level fails", "[hierarchy][buildLevels]" )
{
    FakeSegmenter fake;
    fake.maps = { makeFineMap(), makeCoarseMap() };
    fake.failAt = 1;

    RsObjectHierarchy h;
    RsPixelMajorityParentLink linker;
    QString err;
    REQUIRE_FALSE( h.buildLevels( QStringLiteral( "/tmp/dummy.tif" ),
                                   { RsLevelSpec{}, RsLevelSpec{} },
                                   fake, linker, &err ) );
    REQUIRE( h.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "Level 1" ) ) );
}

TEST_CASE( "relinkEdgesTouching only refreshes adjacent edges", "[hierarchy]" )
{
    auto fine = makeFineMap();
    auto coarse = makeCoarseMap();
    RsPixelMajorityParentLink linker;
    auto edge = linker.link( fine, coarse );

    RsObjectHierarchy h;
    REQUIRE( h.setLevels( { fine, coarse }, { edge } ) );

    // Replace coarse with inverted parents for re-link demo:
    // top half 20, bottom half 10 → fine 1,2→20; 3,4→10
    QVector<quint32> newCoarse = {
        20, 20, 20, 20,
        20, 20, 20, 20,
        10, 10, 10, 10,
        10, 10, 10, 10
    };
    // Directly poke level via rebuild: setLevels again with same fine
    RsSegmentMap coarse2( newCoarse, 4, 4 );
    auto edge2 = linker.link( fine, coarse2 );
    REQUIRE( h.setLevels( { fine, coarse2 }, { edge2 } ) );
    REQUIRE( h.parentOf( 0, 1 ) == 20 );

    // relink after set should be idempotent
    QString err;
    REQUIRE( h.relinkEdgesTouching( 1, linker, &err ) );
    REQUIRE( h.parentOf( 0, 1 ) == 20 );
}

// ---------------------------------------------------------------------------
// #18 OTB availability (no live OTB required)
// ---------------------------------------------------------------------------

TEST_CASE( "OtbSegmenter reports clear error when OTB missing or bad path", "[hierarchy][otb]" )
{
    RsOtbSegmenter seg;
    RsLevelSpec spec;
    spec.filter = RsLevelSpec::Filter::MeanShift;

    // Nonexistent raster always fails clearly
    auto r = seg.segment( QStringLiteral( "/nonexistent/raster.tif" ), spec );
    REQUIRE_FALSE( r.ok );
    REQUIRE( r.errorMessage.contains( QStringLiteral( "/nonexistent/raster.tif" ) ) );

    // isAvailable is a pure probe (true or false depending on environment):
    // repeated probes in one process must agree rather than being discarded.
    const bool available = RsOtbSegmenter::isAvailable();
    CHECK( RsOtbSegmenter::isAvailable() == available );
}

static QString writeTinyUInt32Label( const QString &path )
{
    GDALAllRegister();
    GDALDriverH drv = GDALGetDriverByName( "GTiff" );
    if ( !drv )
        return {};
    GDALDatasetH ds = GDALCreate( drv, path.toUtf8().constData(), 2, 2, 1, GDT_UInt32, nullptr );
    if ( !ds )
        return {};
    quint32 pixels[4] = { 1, 1, 1, 1 };
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    const CPLErr err = GDALRasterIO( band, GF_Write, 0, 0, 2, 2, pixels, 2, 2, GDT_UInt32, 0, 0 );
    GDALClose( ds );
    return err == CE_None ? path : QString();
}

static QString writeTinyFloatRaster( const QString &path )
{
    GDALAllRegister();
    GDALDriverH drv = GDALGetDriverByName( "GTiff" );
    if ( !drv )
        return {};
    GDALDatasetH ds = GDALCreate( drv, path.toUtf8().constData(), 2, 2, 1, GDT_Float32, nullptr );
    if ( !ds )
        return {};
    float pixels[4] = { 1.f, 1.f, 1.f, 1.f };
    GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
    const CPLErr err = GDALRasterIO( band, GF_Write, 0, 0, 2, 2, pixels, 2, 2, GDT_Float32, 0, 0 );
    GDALClose( ds );
    return err == CE_None ? path : QString();
}

TEST_CASE( "OtbSegmenter treats CrashExit as failure even when a label GeoTIFF exists",
           "[hierarchy][otb]" )
{
#ifndef Q_OS_UNIX
    SKIP( "signal-killed QProcess CrashExit is a POSIX contract" );
#endif
    // #2737: exitCode()==0 with CrashExit used to load a label GeoTIFF the
    // tool wrote before it died and set result.ok. Cancel is returned
    // earlier and is not this path.
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    const QString label = writeTinyUInt32Label( dir.filePath( QStringLiteral( "labels.tif" ) ) );
    const QString input = writeTinyFloatRaster( dir.filePath( QStringLiteral( "in.tif" ) ) );
    REQUIRE_FALSE( label.isEmpty() );
    REQUIRE_FALSE( input.isEmpty() );
    REQUIRE_FALSE( RsSegmentMap::fromGeoTIFF( label ).isEmpty() );

    const QString scriptPath = dir.filePath( QStringLiteral( "otbcli_Segmentation" ) );
    {
        QFile script( scriptPath );
        REQUIRE( script.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        const QString body = QStringLiteral(
            "#!/bin/sh\n"
            "out=\"\"\n"
            "while [ $# -gt 0 ]; do\n"
            "  if [ \"$1\" = \"-mode.raster.out\" ]; then\n"
            "    out=\"$2\"\n"
            "    shift 2\n"
            "  else\n"
            "    shift\n"
            "  fi\n"
            "done\n"
            "if [ -n \"$out\" ] && [ -n \"$SICNU_TEST_OTB_LABEL\" ]; then\n"
            "  cp \"$SICNU_TEST_OTB_LABEL\" \"$out\"\n"
            "fi\n"
            "if [ \"$SICNU_TEST_OTB_MODE\" = \"exit\" ]; then\n"
            "  exit 1\n"
            "fi\n"
            "kill -9 $$\n" );
        REQUIRE( script.write( body.toUtf8() ) == static_cast<qint64>( body.toUtf8().size() ) );
        script.close();
        REQUIRE( QFile::setPermissions( scriptPath,
                                        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner
                                          | QFileDevice::ReadGroup | QFileDevice::ExeGroup
                                          | QFileDevice::ReadOther | QFileDevice::ExeOther ) );
    }

    struct EnvReset
    {
        ~EnvReset()
        {
            qunsetenv( "SICNU_TEST_OTB_LABEL" );
            qunsetenv( "SICNU_TEST_OTB_MODE" );
        }
    } envReset;
    qputenv( "SICNU_TEST_OTB_LABEL", label.toUtf8() );
    ToolPathManager::instance().setOtbPath( dir.path() );
    struct PathReset
    {
        ~PathReset() { ToolPathManager::instance().setOtbPath( QString() ); }
    } pathReset;

    RsOtbSegmenter seg;
    RsLevelSpec spec;
    spec.filter = RsLevelSpec::Filter::MeanShift;

    qputenv( "SICNU_TEST_OTB_MODE", "crash" );
    const RsSegmenterResult crashed = seg.segment( input, spec );
    INFO( crashed.errorMessage.toStdString() );
    REQUIRE_FALSE( crashed.ok );
    REQUIRE( crashed.segMap.isEmpty() );
    CHECK( crashed.errorMessage.contains( QStringLiteral( "crash" ), Qt::CaseInsensitive ) );

    qputenv( "SICNU_TEST_OTB_MODE", "exit" );
    const RsSegmenterResult failed = seg.segment( input, spec );
    INFO( failed.errorMessage.toStdString() );
    REQUIRE_FALSE( failed.ok );
    REQUIRE( failed.segMap.isEmpty() );
    CHECK( failed.errorMessage.contains( QStringLiteral( "exit 1" ) ) );
}

// ---------------------------------------------------------------------------
// #20 F2a inter-level columns (fixture hierarchy, no raster extract)
// ---------------------------------------------------------------------------

#ifdef SICNU_HAS_OPENCV
TEST_CASE( "F2a appendInterLevelFeatures childCount and areaRatio", "[hierarchy][features]" )
{
    auto fine = makeFineMap();
    auto coarse = makeCoarseMap();
    RsPixelMajorityParentLink linker;
    auto edge = linker.link( fine, coarse );
    RsObjectHierarchy h;
    REQUIRE( h.setLevels( { fine, coarse }, { edge } ) );

    // Synthetic flat matrix: 4 fine segments × 3 base features
    QVector<quint32> ids = { 1, 2, 3, 4 };
    cv::Mat flat( 4, 3, CV_32F );
    for ( int r = 0; r < 4; ++r )
        for ( int c = 0; c < 3; ++c )
            flat.at<float>( r, c ) = static_cast<float>( r * 10 + c );

    auto mat = RsHierarchyFeatures::appendInterLevelFeatures( flat, ids, h, /*level*/ 0 );
    REQUIRE( mat.ok );
    REQUIRE( mat.X.cols == 5 ); // 3 + childCount + areaRatio
    REQUIRE( mat.spectralShapeCols == 3 );
    REQUIRE( mat.meta.segmentIds.size() == 4 );
    REQUIRE( mat.meta.parentIds[0] == 10 );
    REQUIRE( mat.meta.parentIds[2] == 20 );

    // Level 0: childCount always 0
    REQUIRE( mat.X.at<float>( 0, 3 ) == Approx( 0.0f ) );
    // areaRatio 4/8 = 0.5
    REQUIRE( mat.X.at<float>( 0, 4 ) == Approx( 0.5f ) );

    // Coarse level: childCount for 10 is 2, areaRatio 0 (no parent)
    QVector<quint32> coarseIds = { 10, 20 };
    cv::Mat flatC( 2, 2, CV_32F, cv::Scalar( 1.0f ) );
    auto matC = RsHierarchyFeatures::appendInterLevelFeatures( flatC, coarseIds, h, 1 );
    REQUIRE( matC.ok );
    REQUIRE( matC.X.at<float>( 0, 2 ) == Approx( 2.0f ) ); // childCount
    REQUIRE( matC.X.at<float>( 0, 3 ) == Approx( 0.0f ) ); // areaRatio
    REQUIRE( matC.meta.parentIds[0] == 0 );
}

TEST_CASE( "F2a orphan zeros areaRatio and keeps row", "[hierarchy][features]" )
{
    // Fine with orphan (coarse all 0 under segment 2 region only) —
    // Use mixed coarse: segment 1 has parent, segment 2 is over nodata.
    QVector<quint32> fineL = {
        1, 1, 2, 2,
        1, 1, 2, 2
    };
    QVector<quint32> coarseL = {
        9, 9, 0, 0,
        9, 9, 0, 0
    };
    RsSegmentMap fine( fineL, 4, 2 );
    RsSegmentMap coarse( coarseL, 4, 2 );
    RsPixelMajorityParentLink linker;
    auto edge = linker.link( fine, coarse );
    REQUIRE( edge.fineToParent.value( 1 ) == 9 );
    REQUIRE( edge.fineToParent.value( 2 ) == 0 );

    RsObjectHierarchy h;
    REQUIRE( h.setLevels( { fine, coarse }, { edge } ) );

    QVector<quint32> ids = { 1, 2 };
    cv::Mat flat( 2, 1, CV_32F );
    flat.at<float>( 0, 0 ) = 1.0f;
    flat.at<float>( 1, 0 ) = 2.0f;

    auto mat = RsHierarchyFeatures::appendInterLevelFeatures( flat, ids, h, 0 );
    REQUIRE( mat.ok );
    REQUIRE( mat.meta.parentIds[1] == 0 );
    REQUIRE( mat.X.at<float>( 1, 2 ) == Approx( 0.0f ) ); // orphan areaRatio
    REQUIRE( mat.X.rows == 2 ); // orphan row kept
}
#endif

// ---------------------------------------------------------------------------
// #21 paint class raster from known labels (no OTB)
// ---------------------------------------------------------------------------

static QString writeTinyRefRaster( const QString &dir )
{
    const QString path = dir + QStringLiteral( "/ref.tif" );
    GDALAllRegister();
    GDALDriverH drv = GDALGetDriverByName( "GTiff" );
    GDALDatasetH ds = GDALCreate( drv, path.toUtf8().constData(), 4, 4, 1, GDT_Byte, nullptr );
    REQUIRE( ds );
    double gt[6] = { 100.0, 1.0, 0.0, 200.0, 0.0, -1.0 };
    GDALSetGeoTransform( ds, gt );
    QVector<quint8> buf( 16, 42 );
    GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, 4, 4,
                  buf.data(), 4, 4, GDT_Byte, 0, 0 );
    GDALClose( ds );
    return path;
}

TEST_CASE( "ClassRaster paint from known segment classes", "[hierarchy][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString out = tmp.path() + QStringLiteral( "/class.tif" );

    auto fine = makeFineMap();
    QMap<quint32, int> classes;
    classes[1] = 1;
    classes[2] = 1;
    classes[3] = 2;
    classes[4] = 2;

    QHash<int, QColor> colors;
    colors[1] = QColor( 0, 255, 0 );
    colors[2] = QColor( 0, 0, 255 );

    auto r = RsClassRaster::paint( fine, classes, ref, out, colors );
    REQUIRE( r.ok );
    REQUIRE( r.totalPixels == 16 );
    REQUIRE( QFile::exists( out ) );

    RsSegmentMap painted = RsSegmentMap::fromGeoTIFF( out );
    REQUIRE( painted.width() == 4 );
    REQUIRE( painted.labelAt( 0, 0 ) == 1 ); // seg 1 → class 1
    REQUIRE( painted.labelAt( 3, 3 ) == 2 ); // seg 4 → class 2

    // NoData must be set to 0
    GDALDatasetH ds = GDALOpen( out.toUtf8().constData(), GA_ReadOnly );
    REQUIRE( ds );
    int success = 0;
    const double nd = GDALGetRasterNoDataValue( GDALGetRasterBand( ds, 1 ), &success );
    GDALClose( ds );
    REQUIRE( success );
    REQUIRE( nd == Approx( 0.0 ) );
}

TEST_CASE( "ClassRaster paint partial classes leave unlabeled as 0", "[hierarchy][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString out = tmp.path() + QStringLiteral( "/partial.tif" );

    auto fine = makeFineMap();
    QMap<quint32, int> classes;
    classes[1] = 1; // only segment 1 labeled
    auto r = RsClassRaster::paint( fine, classes, ref, out );
    REQUIRE( r.ok );
    REQUIRE( r.totalPixels == 4 ); // only seg 1 (4 px)

    RsSegmentMap painted = RsSegmentMap::fromGeoTIFF( out );
    REQUIRE( painted.labelAt( 0, 0 ) == 1 );
    REQUIRE( painted.labelAt( 0, 2 ) == 0 ); // seg 2 unlabeled
    REQUIRE( painted.labelAt( 3, 3 ) == 0 ); // seg 4 unlabeled
}

TEST_CASE( "ClassRaster paint writes NoData for class id 0 and rejects negatives",
           "[hierarchy][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    auto fine = makeFineMap();

    // Class id 0 is the documented unclassified/NoData value (KMeans clusters
    // without a Hungarian assignment, segments absent from segmentClasses):
    // paint must SUCCEED and write 0 for that segment — not refuse.
    QMap<quint32, int> withUnclassified;
    withUnclassified[1] = 0;
    withUnclassified[2] = 3;
    const QString zeroPath = tmp.path() + QStringLiteral( "/zero.tif" );
    auto r0 = RsClassRaster::paint( fine, withUnclassified, ref, zeroPath );
    REQUIRE( r0.ok );
    RsSegmentMap zeroMap = RsSegmentMap::fromGeoTIFF( zeroPath );
    // Segment 1's pixels read back as 0 (NoData); segment 2's as class 3.
    REQUIRE( zeroMap.labelAt( 0, 0 ) == 0 );
    bool sawThree = false;
    for ( int64_t r = 0; r < zeroMap.height(); ++r )
        for ( int64_t c = 0; c < zeroMap.width(); ++c )
            if ( zeroMap.labelAt( r, c ) == 3 )
                sawThree = true;
    REQUIRE( sawThree );

    // Negative ids are still refused (not representable in Byte/UInt16).
    QMap<quint32, int> negative;
    negative[1] = -2;
    auto rNeg = RsClassRaster::paint( fine, negative, ref,
                                      tmp.path() + QStringLiteral( "/neg.tif" ) );
    REQUIRE_FALSE( rNeg.ok );
    REQUIRE( rNeg.errorMessage.contains( QStringLiteral( ">= 0" ) ) );

    // Wrong-size reference
    GDALAllRegister();
    const QString badRef = tmp.path() + QStringLiteral( "/badref.tif" );
    GDALDriverH drv = GDALGetDriverByName( "GTiff" );
    GDALDatasetH ds = GDALCreate( drv, badRef.toUtf8().constData(), 2, 2, 1, GDT_Byte, nullptr );
    REQUIRE( ds );
    GDALClose( ds );
    QMap<quint32, int> okCls;
    okCls[1] = 1;
    const QString mmOut = tmp.path() + QStringLiteral( "/mm.tif" );
    auto r1 = RsClassRaster::paint( fine, okCls, badRef, mmOut );
    REQUIRE_FALSE( r1.ok );
    REQUIRE( r1.errorMessage.contains( QStringLiteral( "size" ), Qt::CaseInsensitive ) );
    // Incomplete GeoTIFF from GDALCreate must be removed on size-mismatch fail.
    REQUIRE_FALSE( QFile::exists( mmOut ) );
}

TEST_CASE( "ClassRaster paint UInt16 path for class id > 255", "[hierarchy][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString out = tmp.path() + QStringLiteral( "/u16.tif" );

    auto fine = makeFineMap();
    QMap<quint32, int> classes;
    classes[1] = 300;
    classes[2] = 300;
    classes[3] = 400;
    classes[4] = 400;

    auto r = RsClassRaster::paint( fine, classes, ref, out );
    REQUIRE( r.ok );
    REQUIRE( r.totalPixels == 16 );

    GDALDatasetH ds = GDALOpen( out.toUtf8().constData(), GA_ReadOnly );
    REQUIRE( ds );
    REQUIRE( GDALGetRasterDataType( GDALGetRasterBand( ds, 1 ) ) == GDT_UInt16 );
    quint16 v = 0;
    GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Read, 0, 0, 1, 1, &v, 1, 1, GDT_UInt16, 0, 0 );
    GDALClose( ds );
    REQUIRE( v == 300 );
}

TEST_CASE( "ClassRaster polygonize smoke masks background", "[hierarchy][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString classPath = tmp.path() + QStringLiteral( "/class.tif" );
    const QString shpPath = tmp.path() + QStringLiteral( "/classes.shp" );

    auto fine = makeFineMap();
    QMap<quint32, int> classes;
    classes[1] = 1;
    classes[2] = 1;
    // leave 3,4 unlabeled → 0
    REQUIRE( RsClassRaster::paint( fine, classes, ref, classPath ).ok );

    auto poly = RsClassRaster::polygonize( classPath, shpPath );
    REQUIRE( poly.ok );
    REQUIRE( QFile::exists( shpPath ) );
}

// ---------------------------------------------------------------------------
// ADR 0054 SegmentMap write side: toGeoTIFF
// ---------------------------------------------------------------------------

TEST_CASE( "SegmentMap toGeoTIFF round-trips ids and georeferencing", "[segmentmap][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString out = tmp.path() + QStringLiteral( "/labels.tif" );

    auto fine = makeFineMap(); // 4x4, ids 1..4 (two 2x2 blocks each)
    QString err;
    REQUIRE( fine.toGeoTIFF( out, ref, &err ) );

    // UInt32 output with reference grid size
    GDALDatasetH ds = GDALOpen( out.toUtf8().constData(), GA_ReadOnly );
    REQUIRE( ds );
    REQUIRE( GDALGetRasterXSize( ds ) == 4 );
    REQUIRE( GDALGetRasterYSize( ds ) == 4 );
    REQUIRE( GDALGetRasterDataType( GDALGetRasterBand( ds, 1 ) ) == GDT_UInt32 );

    // Geotransform copied from the reference raster
    double gt[6] = { 0, 0, 0, 0, 0, 0 };
    REQUIRE( GDALGetGeoTransform( ds, gt ) == CE_None );
    REQUIRE( gt[0] == Approx( 100.0 ) );
    REQUIRE( gt[1] == Approx( 1.0 ) );
    REQUIRE( gt[5] == Approx( -1.0 ) );

    // NoData must be 0
    int success = 0;
    const double nd = GDALGetRasterNoDataValue( GDALGetRasterBand( ds, 1 ), &success );
    GDALClose( ds );
    REQUIRE( success );
    REQUIRE( nd == Approx( 0.0 ) );

    // Round-trip through fromGeoTIFF preserves ids (independent literals)
    RsSegmentMap loaded = RsSegmentMap::fromGeoTIFF( out );
    REQUIRE( loaded.width() == 4 );
    REQUIRE( loaded.height() == 4 );
    REQUIRE( loaded.segmentCount() == 4 );
    REQUIRE( loaded.labelAt( 0, 0 ) == 1 );
    REQUIRE( loaded.labelAt( 0, 3 ) == 2 );
    REQUIRE( loaded.labelAt( 2, 0 ) == 3 );
    REQUIRE( loaded.labelAt( 3, 3 ) == 4 );
}

TEST_CASE( "SegmentMap toGeoTIFF fails closed without reference raster", "[segmentmap][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString out = tmp.path() + QStringLiteral( "/nolabels.tif" );

    auto fine = makeFineMap();
    QString err;
    REQUIRE_FALSE( fine.toGeoTIFF( out, tmp.path() + QStringLiteral( "/missing.tif" ), &err ) );
    REQUIRE( !err.isEmpty() );
    // Incomplete GeoTIFF from GDALCreate must be removed on failure.
    REQUIRE_FALSE( QFile::exists( out ) );
}

TEST_CASE( "SegmentMap toGeoTIFF fails on grid size mismatch", "[segmentmap][writeback]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    GDALAllRegister();
    const QString badRef = tmp.path() + QStringLiteral( "/badref.tif" );
    GDALDriverH drv = GDALGetDriverByName( "GTiff" );
    GDALDatasetH ds = GDALCreate( drv, badRef.toUtf8().constData(), 2, 2, 1, GDT_Byte, nullptr );
    REQUIRE( ds );
    GDALClose( ds );

    const QString out = tmp.path() + QStringLiteral( "/mismatch.tif" );
    auto fine = makeFineMap(); // 4x4
    QString err;
    REQUIRE_FALSE( fine.toGeoTIFF( out, badRef, &err ) );
    REQUIRE( err.contains( QStringLiteral( "size" ), Qt::CaseInsensitive ) );
    REQUIRE_FALSE( QFile::exists( out ) );
}

TEST_CASE( "buildLevels parent-link failure clears hierarchy", "[hierarchy][buildLevels]" )
{
    class FailingLinker : public RsParentLinkStrategy
    {
      public:
        RsParentTable link( const RsSegmentMap &, const RsSegmentMap & ) const override
        {
            RsParentTable t;
            t.ok = false;
            t.errorMessage = QStringLiteral( "forced parent-link failure" );
            return t;
        }
    };

    FakeSegmenter fake;
    fake.maps = { makeFineMap(), makeCoarseMap() };
    RsObjectHierarchy h;
    // Pre-fill to prove clear on fail
    {
        auto fine = makeFineMap();
        auto coarse = makeCoarseMap();
        RsPixelMajorityParentLink okLinker;
        auto edge = okLinker.link( fine, coarse );
        REQUIRE( h.setLevels( { fine, coarse }, { edge } ) );
        REQUIRE( !h.isEmpty() );
    }

    FailingLinker linker;
    QString err;
    REQUIRE_FALSE( h.buildLevels( QStringLiteral( "/tmp/dummy.tif" ),
                                   { RsLevelSpec{}, RsLevelSpec{} },
                                   fake, linker, &err ) );
    REQUIRE( h.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "forced parent-link" ) ) );
}

TEST_CASE( "buildLevels rejects all-zero label map", "[hierarchy][buildLevels]" )
{
    FakeSegmenter fake;
    fake.maps = {
        RsSegmentMap( QVector<quint32>( 16, 0 ), 4, 4 ), // all nodata
        makeCoarseMap()
    };
    RsObjectHierarchy h;
    RsPixelMajorityParentLink linker;
    QString err;
    REQUIRE_FALSE( h.buildLevels( QStringLiteral( "/tmp/dummy.tif" ),
                                   { RsLevelSpec{}, RsLevelSpec{} },
                                   fake, linker, &err ) );
    REQUIRE( h.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "no objects" ), Qt::CaseInsensitive ) );
}

TEST_CASE( "setLevels rejects parentTables size mismatch", "[hierarchy]" )
{
    auto fine = makeFineMap();
    auto coarse = makeCoarseMap();
    RsObjectHierarchy h;
    QString err;
    REQUIRE_FALSE( h.setLevels( { fine, coarse }, {}, &err ) ); // need 1 table
    REQUIRE( err.contains( QStringLiteral( "parentTables" ), Qt::CaseInsensitive ) );
    REQUIRE( h.isEmpty() );
}

TEST_CASE( "buildLevels cancel path clears hierarchy", "[hierarchy][buildLevels]" )
{
    FakeSegmenter fake;
    fake.maps = { makeFineMap(), makeCoarseMap() };
    RsObjectHierarchy h;
    RsPixelMajorityParentLink linker;
    QString err;
    int calls = 0;
    auto cancelAfterFirst = [&]() {
        ++calls;
        return calls > 1; // cancel before second level / during second
    };
    // Cancel on second segmenter call: isCanceled checked at start of each level
    // After first segment, callCount=1, next loop iteration cancels.
    REQUIRE_FALSE( h.buildLevels( QStringLiteral( "/tmp/dummy.tif" ),
                                   { RsLevelSpec{}, RsLevelSpec{} },
                                   fake, linker, &err, cancelAfterFirst ) );
    REQUIRE( h.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "cancel" ), Qt::CaseInsensitive ) );
}

TEST_CASE( "ROI majority tie prefers smaller class id", "[hierarchy][roi]" )
{
    // ADR 0060: the rule previously inlined here (and re-implemented in
    // rs_parent_link.cpp plus both operator labelers) now delegates to the
    // single analysis-layer owner, majorityKeyWithTieBreak.
    QHash<int, int> votes;
    votes[7] = 3;
    votes[5] = 3; // equal votes
    votes[9] = 1;

    REQUIRE( majorityKeyWithTieBreak( votes ) == 5 );
}

// ---------------------------------------------------------------------------
// ADR 0060 — single owner of the pixel-majority tie-break rule
// ---------------------------------------------------------------------------

TEST_CASE( "Majority vote kernel picks the clear majority", "[hierarchy][roi][majority]" )
{
    QHash<int, int> votes;
    votes[1] = 5;
    votes[2] = 2;
    votes[3] = 9;
    REQUIRE( majorityKeyWithTieBreak( votes ) == 3 );
}

TEST_CASE( "Majority vote kernel empty and single-key inputs", "[hierarchy][roi][majority]" )
{
    QHash<quint32, int> empty;
    REQUIRE( majorityKeyWithTieBreak( empty ) == 0 );

    QHash<quint32, int> single;
    single[42] = 7;
    REQUIRE( majorityKeyWithTieBreak( single ) == 42 );

    // Parent-link shape: quint32 keys, tie → smaller coarse id.
    QHash<quint32, int> parentShape;
    parentShape[20] = 2;
    parentShape[10] = 2;
    parentShape[30] = 1;
    REQUIRE( majorityKeyWithTieBreak( parentShape ) == 10 );
}

TEST_CASE( "Majority vote kernel keeps counts past INT_MAX", "[hierarchy][majority]" )
{
    // #2735/#2736: an int counter wraps a segment larger than INT_MAX to a
    // negative weight. The kernel ignores non-positive counts (bestCount
    // starts at 0), so the true majority would lose. Tie-break is unchanged:
    // equal counts → smaller id.
    const int64_t over = static_cast<int64_t>( std::numeric_limits<int>::max() ) + 10;
    QHash<quint32, int64_t> votes;
    votes[4] = over;
    votes[9] = static_cast<int64_t>( std::numeric_limits<int>::max() );
    REQUIRE( majorityKeyWithTieBreak( votes ) == 4 );

    QHash<quint32, int64_t> tie;
    tie[20] = over;
    tie[10] = over;
    REQUIRE( majorityKeyWithTieBreak( tie ) == 10 );

    // A genuinely negative count still loses to any positive count.
    QHash<int, int64_t> negative;
    negative[1] = -5;
    negative[2] = 1;
    REQUIRE( majorityKeyWithTieBreak( negative ) == 2 );

    // Key 0 still wins a tie (R26-S7) when the count is wide.
    QHash<int, int64_t> zeroKey;
    zeroKey[0] = over;
    zeroKey[5] = over;
    REQUIRE( majorityKeyWithTieBreak( zeroKey ) == 0 );
}

// ---------------------------------------------------------------------------
// ADR 0060 — RsRoiLabeler (canonical ROI-majority segment labeling)
// ---------------------------------------------------------------------------

static QString writeTinyRefRasterWithSrs( const QString &dir, int epsg )
{
    const QString path = dir + QStringLiteral( "/ref_proj.tif" );
    GDALAllRegister();
    GDALDriverH drv = GDALGetDriverByName( "GTiff" );
    GDALDatasetH ds = GDALCreate( drv, path.toUtf8().constData(), 4, 4, 1, GDT_Byte, nullptr );
    REQUIRE( ds );
    // In UTM 33N (EPSG:32633), (500000, 0) is lon 15.0, lat 0.0
    double gt[6] = { 500000.0, 10.0, 0.0, 100.0, 0.0, -10.0 };
    GDALSetGeoTransform( ds, gt );
    OGRSpatialReferenceH srs = OSRNewSpatialReference( nullptr );
    OSRImportFromEPSG( srs, epsg );
    OSRSetAxisMappingStrategy( srs, OAMS_TRADITIONAL_GIS_ORDER );
    char *wkt = nullptr;
    OSRExportToWkt( srs, &wkt );
    GDALSetProjection( ds, wkt );
    CPLFree( wkt );
    OSRDestroySpatialReference( srs );
    QVector<quint8> buf( 16, 42 );
    GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, 4, 4,
                  buf.data(), 4, 4, GDT_Byte, 0, 0 );
    GDALClose( ds );
    return path;
}

/// Single-layer GPKG with one integer field and one axis-aligned square.
/// Coordinates are map units of the 4x4 ref raster GT {100,1,0,200,0,-1}:
/// pixel (col,row) center = (100 + col + 0.5, 200 - row - 0.5).
static void writeTrainingSquare( const QString &path, const QString &fieldName,
                                 int classId, double x0, double y0, double x1, double y1,
                                 bool append = false, int epsg = 0 )
{
    GDALAllRegister();
    OGRRegisterAll();
    GDALDriverH drv = GDALGetDriverByName( "GPKG" );
    REQUIRE( drv != nullptr );
    GDALDatasetH ds = append
        ? GDALOpenEx( path.toUtf8().constData(), GDAL_OF_VECTOR | GDAL_OF_UPDATE,
                      nullptr, nullptr, nullptr )
        : GDALCreate( drv, path.toUtf8().constData(), 0, 0, 0, GDT_Unknown, nullptr );
    REQUIRE( ds != nullptr );
    OGRSpatialReferenceH srs = nullptr;
    if ( !append && epsg > 0 )
    {
        srs = OSRNewSpatialReference( nullptr );
        OSRImportFromEPSG( srs, epsg );
        OSRSetAxisMappingStrategy( srs, OAMS_TRADITIONAL_GIS_ORDER );
    }
    OGRLayerH lyr = append
        ? GDALDatasetGetLayer( ds, 0 )
        : GDALDatasetCreateLayer( ds, "training", srs, wkbPolygon, nullptr );
    if ( srs )
        OSRDestroySpatialReference( srs );
    REQUIRE( lyr != nullptr );
    int fieldIdx = 0;
    if ( !append )
    {
        OGRFieldDefnH fld = OGR_Fld_Create( fieldName.toUtf8().constData(), OFTInteger );
        REQUIRE( OGR_L_CreateField( lyr, fld, true ) == OGRERR_NONE );
        OGR_Fld_Destroy( fld );
    }
    OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
    OGR_G_AddPoint_2D( ring, x0, y0 );
    OGR_G_AddPoint_2D( ring, x1, y0 );
    OGR_G_AddPoint_2D( ring, x1, y1 );
    OGR_G_AddPoint_2D( ring, x0, y1 );
    OGR_G_AddPoint_2D( ring, x0, y0 );
    OGRGeometryH poly = OGR_G_CreateGeometry( wkbPolygon );
    REQUIRE( OGR_G_AddGeometryDirectly( poly, ring ) == OGRERR_NONE );
    OGRFeatureH feat = OGR_F_Create( OGR_L_GetLayerDefn( lyr ) );
    OGR_F_SetFieldInteger( feat, fieldIdx, classId );
    REQUIRE( OGR_F_SetGeometryDirectly( feat, poly ) == OGRERR_NONE );
    REQUIRE( OGR_L_CreateFeature( lyr, feat ) == OGRERR_NONE );
    OGR_F_Destroy( feat );
    GDALClose( ds );
}

TEST_CASE( "RsRoiLabeler labels segments by ROI pixel majority", "[hierarchy][roi][labeler]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString vec = tmp.path() + QStringLiteral( "/train.gpkg" );

    auto fine = makeFineMap(); // segs 1,2 top row; 3,4 bottom row
    // Class 7 over the left column pair (segs 1 + 3), class 9 over the
    // top-right 2x2 (seg 2); seg 4 stays unlabeled.
    writeTrainingSquare( vec, QStringLiteral( "class_id" ), 7, 100.0, 196.1, 101.9, 199.9 );
    writeTrainingSquare( vec, QStringLiteral( "class_id" ), 9, 102.0, 198.1, 103.9, 199.9, true );

    QString err;
    QMap<quint32, int> labels = RsRoiLabeler::labelByMajority(
        fine, ref, vec, QStringLiteral( "class_id" ), 1, &err );
    REQUIRE( err.isEmpty() );
    REQUIRE( labels.value( 1 ) == 7 );
    REQUIRE( labels.value( 2 ) == 9 );
    REQUIRE( labels.value( 3 ) == 7 );
    REQUIRE( !labels.contains( 4 ) );
}

TEST_CASE( "RsRoiLabeler tie breaks to the smaller class id", "[hierarchy][roi][labeler]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString vec = tmp.path() + QStringLiteral( "/tie.gpkg" );

    auto fine = makeFineMap();
    // Two polygons covering exactly seg 1 (4 px) with different class ids.
    writeTrainingSquare( vec, QStringLiteral( "class_id" ), 11, 100.0, 198.1, 101.9, 199.9 );
    writeTrainingSquare( vec, QStringLiteral( "class_id" ), 13, 100.0, 198.1, 101.9, 199.9, true );

    QString err;
    QMap<quint32, int> labels = RsRoiLabeler::labelByMajority(
        fine, ref, vec, QStringLiteral( "class_id" ), 4, &err );
    REQUIRE( err.isEmpty() );
    REQUIRE( labels.value( 1 ) == 11 );
}

TEST_CASE( "RsRoiLabeler applies minLabelPixels and classField fallback", "[hierarchy][roi][labeler]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString vec = tmp.path() + QStringLiteral( "/fallback.gpkg" );

    auto fine = makeFineMap();
    // Field is "id" — requesting "class_id" must fall back (classField →
    // "class" → "id"). Two pixels of seg 2 only (col 2, rows 0-1).
    writeTrainingSquare( vec, QStringLiteral( "id" ), 17, 102.0, 198.1, 102.9, 199.9 );

    QString err;
    QMap<quint32, int> labels = RsRoiLabeler::labelByMajority(
        fine, ref, vec, QStringLiteral( "class_id" ), 5, &err );
    REQUIRE( err.isEmpty() );
    // 2 ROI pixels < minLabelPixels 5 → no segment labeled.
    REQUIRE( labels.isEmpty() );
}

TEST_CASE( "RsRoiLabeler fails closed on bad inputs and honors cancel", "[hierarchy][roi][labeler]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString ref = writeTinyRefRaster( tmp.path() );
    const QString vec = tmp.path() + QStringLiteral( "/ok.gpkg" );
    writeTrainingSquare( vec, QStringLiteral( "class_id" ), 1, 100.0, 198.1, 101.9, 199.9 );

    auto fine = makeFineMap();

    // Missing training file → empty + error.
    QString err;
    QMap<quint32, int> missing = RsRoiLabeler::labelByMajority(
        fine, ref, tmp.path() + QStringLiteral( "/nope.gpkg" ),
        QStringLiteral( "class_id" ), 1, &err );
    REQUIRE( missing.isEmpty() );
    REQUIRE( !err.isEmpty() );

    // Missing reference raster → empty + error (fail closed, like toGeoTIFF).
    err.clear();
    QMap<quint32, int> noRef = RsRoiLabeler::labelByMajority(
        fine, tmp.path() + QStringLiteral( "/nope.tif" ), vec,
        QStringLiteral( "class_id" ), 1, &err );
    REQUIRE( noRef.isEmpty() );
    REQUIRE( !err.isEmpty() );

    // Unknown class field with no fallback → empty + error.
    err.clear();
    QMap<quint32, int> badField = RsRoiLabeler::labelByMajority(
        fine, ref, vec, QStringLiteral( "nope" ), 1, &err );
    REQUIRE( badField.isEmpty() );
    REQUIRE( !err.isEmpty() );

    // Cancellation → empty + error, polled before any feature work.
    err.clear();
    bool cancel = true;
    QMap<quint32, int> canceled = RsRoiLabeler::labelByMajority(
        fine, ref, vec, QStringLiteral( "class_id" ), 1, &err,
        [&cancel]() { return cancel; } );
    REQUIRE( canceled.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "cancel" ), Qt::CaseInsensitive ) );
}

TEST_CASE( "RsRoiLabeler transforms geometries across differing CRS (#433)", "[hierarchy][roi][labeler]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    // Reference raster in UTM Zone 33N (EPSG:32633), origin at (500000, 100), 10m pixels
    // Covers X: [500000..500040], Y: [60..100]
    // Fine seg 1 is top-left 2x2: X in [500000..500020], Y in [80..100], center (500010, 90)
    const QString ref = writeTinyRefRasterWithSrs( tmp.path(), 32633 );
    const QString vec = tmp.path() + QStringLiteral( "/train_wgs84.gpkg" );

    // Training polygon in WGS 84 (EPSG:4326), coordinates in lon/lat
    // (lon 15.00001, lat 0.00075) -> UTM ~ (500001.1, 82.9)
    // (lon 15.00015, lat 0.00088) -> UTM ~ (500016.7, 97.3)
    // which falls inside seg 1
    writeTrainingSquare( vec, QStringLiteral( "class_id" ), 42,
                        15.00001, 0.00075, 15.00015, 0.00088, false, 4326 );

    auto fine = makeFineMap();
    QString err;
    QMap<quint32, int> labels = RsRoiLabeler::labelByMajority(
        fine, ref, vec, QStringLiteral( "class_id" ), 1, &err );
    REQUIRE( err.isEmpty() );
    REQUIRE( labels.value( 1 ) == 42 );
    REQUIRE( !labels.contains( 2 ) );
    REQUIRE( !labels.contains( 3 ) );
    REQUIRE( !labels.contains( 4 ) );
}

TEST_CASE( "RsRoiLabeler fails closed when the vector CRS cannot reach the raster CRS (#2114)",
           "[hierarchy][roi][labeler][crs]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    // Well-formed WKT2 engineering CRS: parses, persists in GPKG and reopens,
    // but PROJ has no coordinate operation from an engineering datum to a
    // geodetic one — OCTNewCoordinateTransformation returns null. Before
    // #2114 that null handle silently meant "vote with the raw coordinates".
    const char engCrsWkt[] =
        "ENGCRS[\"Pseudo X-Y\",EDATUM[\"Arbitrary datum\"],CS[Cartesian,2],"
        "AXIS[\"x (X)\",east,ORDER[1]],AXIS[\"y (Y)\",north,ORDER[2]],"
        "LENGTHUNIT[\"metre\",1]]";
    const QString ref = writeTinyRefRasterWithSrs( tmp.path(), 32633 );
    const QString vec = tmp.path() + QStringLiteral( "/train_engcrs.gpkg" );

    GDALDriverH drv = GDALGetDriverByName( "GPKG" );
    REQUIRE( drv != nullptr );
    GDALDatasetH ds = GDALCreate( drv, vec.toUtf8().constData(), 0, 0, 0,
                                  GDT_Unknown, nullptr );
    REQUIRE( ds != nullptr );
    OGRSpatialReferenceH engSrs = OSRNewSpatialReference( nullptr );
    const char *engWkt = engCrsWkt;
    REQUIRE( OSRImportFromWkt( engSrs,
                               const_cast<char **>( &engWkt ) ) == OGRERR_NONE );
    OGRLayerH lyr = GDALDatasetCreateLayer( ds, "training", engSrs, wkbPolygon, nullptr );
    OSRDestroySpatialReference( engSrs );
    REQUIRE( lyr != nullptr );
    OGRFieldDefnH fld = OGR_Fld_Create( "class_id", OFTInteger );
    REQUIRE( OGR_L_CreateField( lyr, fld, true ) == OGRERR_NONE );
    OGR_Fld_Destroy( fld );
    // Raw engineering coordinates chosen to cover the whole reference
    // footprint — the old fail-open path would label every segment from
    // these fabricated positions.
    OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
    OGR_G_AddPoint_2D( ring, 500000.0, 60.0 );
    OGR_G_AddPoint_2D( ring, 500040.0, 60.0 );
    OGR_G_AddPoint_2D( ring, 500040.0, 100.0 );
    OGR_G_AddPoint_2D( ring, 500000.0, 100.0 );
    OGR_G_AddPoint_2D( ring, 500000.0, 60.0 );
    OGRGeometryH poly = OGR_G_CreateGeometry( wkbPolygon );
    REQUIRE( OGR_G_AddGeometryDirectly( poly, ring ) == OGRERR_NONE );
    OGRFeatureH feat = OGR_F_Create( OGR_L_GetLayerDefn( lyr ) );
    OGR_F_SetFieldInteger( feat, 0, 7 );
    OGR_F_SetGeometryDirectly( feat, poly );
    REQUIRE( OGR_L_CreateFeature( lyr, feat ) == OGRERR_NONE );
    OGR_F_Destroy( feat );
    GDALClose( ds );

    auto fine = makeFineMap();
    QString err;
    QMap<quint32, int> labels = RsRoiLabeler::labelByMajority(
        fine, ref, vec, QStringLiteral( "class_id" ), 1, &err );
    REQUIRE( labels.isEmpty() );
    REQUIRE( !err.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "coordinate operation" ) ) );
}

#ifdef SICNU_HAS_OPENCV
#include "analysis/classification/rs_classifier_svm.h"

TEST_CASE( "ObjectClassify trains and predicts on synthetic matrix", "[hierarchy][classify]" )
{
    // Two clusters in 2D feature space
    cv::Mat X( 4, 2, CV_32F );
    X.at<float>( 0, 0 ) = 0; X.at<float>( 0, 1 ) = 0;
    X.at<float>( 1, 0 ) = 0.1f; X.at<float>( 1, 1 ) = 0.1f;
    X.at<float>( 2, 0 ) = 10; X.at<float>( 2, 1 ) = 10;
    X.at<float>( 3, 0 ) = 10.1f; X.at<float>( 3, 1 ) = 9.9f;
    QVector<quint32> ids = { 1, 2, 3, 4 };
    QMap<quint32, int> train;
    train[1] = 1;
    train[3] = 2;

    RsClassifierSvm backend;
    auto r = RsObjectClassify::classify( X, ids, train, backend );
    REQUIRE( r.ok );
    REQUIRE( r.labeledCount == 2 );
    REQUIRE( r.segmentClasses.value( 1 ) == 1 );
    REQUIRE( r.segmentClasses.value( 3 ) == 2 );
    // Neighbors should follow labels
    REQUIRE( r.segmentClasses.value( 2 ) == 1 );
    REQUIRE( r.segmentClasses.value( 4 ) == 2 );
}

// ─── R8 (#1461 P2): the scaler fit failure must surface as itself ──────────
// A NaN in the TRAINING features used to be swallowed: scaler.fit returned
// false, the unchecked return degraded the pipeline into a misleading
// "backend training failed" (or worse, a backend fit on garbage transforms).
TEST_CASE( "ObjectClassify refuses non-finite training features at the scaler",
           "[hierarchy][classify][scaler]" )
{
    cv::Mat X( 4, 2, CV_32F );
    X.at<float>( 0, 0 ) = 0; X.at<float>( 0, 1 ) = 0;
    X.at<float>( 1, 0 ) = 0.1f; X.at<float>( 1, 1 ) = 0.1f;
    X.at<float>( 2, 0 ) = 10; X.at<float>( 2, 1 ) = std::numeric_limits<float>::quiet_NaN();
    X.at<float>( 3, 0 ) = 10.1f; X.at<float>( 3, 1 ) = 9.9f;
    QVector<quint32> ids = { 1, 2, 3, 4 };
    QMap<quint32, int> train;
    train[1] = 1;
    train[3] = 2; // the NaN row is a training row

    RsClassifierSvm backend;
    auto r = RsObjectClassify::classify( X, ids, train, backend, /*enableScaling*/ true );
    REQUIRE_FALSE( r.ok );
    REQUIRE( r.errorMessage.contains( QLatin1String( "scaler" ) ) );
    REQUIRE_FALSE( r.errorMessage.contains( QLatin1String( "backend training failed" ) ) );
}
#endif

// ---------------------------------------------------------------------------
// R8 (#1461 P2): feature-extraction failure cause must be observable.
// A bad band index / failed read used to return an empty map with no error
// channel — indistinguishable from cancellation and from "no segments".
// ---------------------------------------------------------------------------
TEST_CASE( "SegmentFeatures reports the failure cause via the error channel",
           "[hierarchy][features][error]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const QString raster = writeTinyRefRaster( tmp.path() );
    auto fine = makeFineMap();

    // Band 99 does not exist in the 1-band fixture: the typed cause must
    // name the band, not vanish into an empty result.
    QString err;
    const auto stats = RsSegmentFeatures::extract( raster, fine, { 1, 99 }, {}, {}, &err );
    REQUIRE( stats.isEmpty() );
    REQUIRE( err.contains( QStringLiteral( "band 99" ) ) );
    REQUIRE( err.contains( QStringLiteral( "does not exist" ) ) );

    // Cancellation keeps the sentinel contract: empty map, error untouched.
    QString cancelErr;
    const auto cancelled = RsSegmentFeatures::extract(
        raster, fine, { 1 }, [] { return true; }, {}, &cancelErr );
    REQUIRE( cancelled.isEmpty() );
    REQUIRE( cancelErr.isEmpty() );

    // The same cause flows through the public hierarchy feature-matrix seam.
    RsObjectHierarchy h;
    REQUIRE( h.setLevels( { fine }, {} ) );
    const auto r = RsHierarchyFeatures::buildFeatureMatrix( h, raster, 0, { 1, 99 } );
    REQUIRE_FALSE( r.ok );
    REQUIRE( r.errorMessage.contains( QStringLiteral( "band 99" ) ) );
    REQUIRE( r.errorMessage.contains( QStringLiteral( "does not exist" ) ) );
}

TEST_CASE( "RsRoiLabeler fails closed when rasterization infrastructure fails (R10-A/AN-7)",
           "[hierarchy][roi][labeler][r10a]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString ref = writeTinyRefRaster( tmp.path() );
  const QString vec = tmp.path() + QStringLiteral( "/train.gpkg" );
  writeTrainingSquare( vec, QStringLiteral( "class_id" ), 7, 100.0, 196.1, 101.9, 199.9 );

  auto fine = makeFineMap();

  // rs_pixel_rasterizer.h contract: "callers that train on the coverage MUST
  // pass \a ok and fail closed when it is false". A MEM-driver / rasterize
  // failure must surface as a typed error — never as "zero coverage" that
  // silently drops the polygon's votes (the #1056 failure mode, fixed on the
  // training-extraction path but not here).
  RsPixelRasterizer::sForceRasterizeGeometriesFailure = []() { return true; };
  QString err;
  QMap<quint32, int> labels = RsRoiLabeler::labelByMajority(
      fine, ref, vec, QStringLiteral( "class_id" ), 1, &err );
  RsPixelRasterizer::sForceRasterizeGeometriesFailure = nullptr;

  REQUIRE( labels.isEmpty() );
  REQUIRE( !err.isEmpty() );
}
