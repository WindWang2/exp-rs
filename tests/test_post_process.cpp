// Classification post-process pure operator tests.
#include <catch2/catch_test_macros.hpp>

#include "rs_post_process.h"

#include <QColor>
#include <QTemporaryDir>

#include <gdal_priv.h>

#include <opencv2/core.hpp>
#include <cstring>

#include <limits>
#include <vector>

TEST_CASE( "PostProcess: recode maps ids", "[classify][post]" )
{
  cv::Mat src( 2, 2, CV_32S );
  { const int vals[] = { 1, 1, 2, 2 };
    std::memcpy( src.data, vals, sizeof( vals ) ); }
  cv::Mat dst;
  QMap<int, int> m;
  m[1] = 10;
  m[2] = 20;
  REQUIRE( RsPostProcess::recode( src, dst, m, nullptr ) );
  REQUIRE( dst.at<int>( 0, 0 ) == 10 );
  REQUIRE( dst.at<int>( 1, 1 ) == 20 );
}

TEST_CASE( "PostProcess: majority 3x3 smooths single speck", "[classify][post]" )
{
  cv::Mat src( 5, 5, CV_32S, cv::Scalar( 1 ) );
  src.at<int>( 2, 2 ) = 9; // speck
  cv::Mat dst;
  REQUIRE( RsPostProcess::majorityFilter( src, dst, 3, nullptr ) );
  REQUIRE( dst.at<int>( 2, 2 ) == 1 );
}

TEST_CASE( "PostProcess: sieve removes small component", "[classify][post]" )
{
  cv::Mat src( 10, 10, CV_32S, cv::Scalar( 1 ) );
  src.at<int>( 0, 0 ) = 2; // 1-pixel class 2
  cv::Mat dst;
  REQUIRE( RsPostProcess::sieve( src, dst, 2, 8, nullptr ) );
  REQUIRE( dst.at<int>( 0, 0 ) != 2 ); // replaced
}

TEST_CASE( "PostProcess: sieve preserves isolated component when no border neighbors (#430)", "[classify][post]" )
{
  // Small 2x2 image where all pixels belong to class 5, area 4 < threshold 10.
  // With no border neighbors of other classes (freq is empty), sieve preserves original class 5.
  cv::Mat src( 2, 2, CV_32S, cv::Scalar( 5 ) );
  cv::Mat dst;
  REQUIRE( RsPostProcess::sieve( src, dst, 10, 8, nullptr ) );
  REQUIRE( dst.at<int>( 0, 0 ) == 5 );
  REQUIRE( dst.at<int>( 0, 1 ) == 5 );
  REQUIRE( dst.at<int>( 1, 0 ) == 5 );
  REQUIRE( dst.at<int>( 1, 1 ) == 5 );
}

TEST_CASE( "PostProcess: sieve does not let label 0 (NoData) win the border vote (#1590)",
           "[classify][post][post_process][1590]" )
{
  // Label 0 is the segmenters' NoData and does not vote — the same policy
  // modeOfWindow legislates for the majority filter (#612/#700). Counting it
  // in the border majority let sieve rewrite classified pixels as the NoData
  // sentinel, and the smaller-id tie-break made 0 a stable winner on ties.
  SECTION( "NoData outnumbers the valid class" )
  {
    // Class-2 speck (area 4 < threshold 5) borders 0:6 vs 1:3; only the
    // valid class 1 may win.
    cv::Mat src( 5, 5, CV_32S );
  { const int vals[] = { 2, 2, 2, 0, 0, 2, 0, 1, 1, 1, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    std::memcpy( src.data, vals, sizeof( vals ) ); }
    cv::Mat dst;
    REQUIRE( RsPostProcess::sieve( src, dst, 5, 8, nullptr ) );
    CHECK( dst.at<int>( 0, 0 ) == 1 );
    CHECK( dst.at<int>( 0, 1 ) == 1 );
    CHECK( dst.at<int>( 0, 2 ) == 1 );
    CHECK( dst.at<int>( 1, 0 ) == 1 );
    // Large NoData and class-1 regions survive the sieve untouched.
    CHECK( dst.at<int>( 1, 1 ) == 0 );
    CHECK( dst.at<int>( 3, 0 ) == 0 );
    CHECK( dst.at<int>( 4, 4 ) == 0 );
    CHECK( dst.at<int>( 1, 2 ) == 1 );
    CHECK( dst.at<int>( 2, 4 ) == 1 );
  }

  SECTION( "NoData ties the valid class — tie-break must not favor 0" )
  {
    // Lone class-2 pixel whose 8 neighbors are exactly four NoData (0) and
    // four class-1 pixels: equal counts, so the old smaller-id rule
    // deterministically picked 0 whichever way the map iterated.
    cv::Mat src( 3, 3, CV_32S );
  { const int vals[] = { 0, 1, 0, 1, 2, 1, 0, 1, 0 };
    std::memcpy( src.data, vals, sizeof( vals ) ); }
    cv::Mat dst;
    REQUIRE( RsPostProcess::sieve( src, dst, 2, 8, nullptr ) );
    CHECK( dst.at<int>( 1, 1 ) == 1 );
  }
}

namespace
{

/// Write \a labels via saveLabelRaster, reopen and return the band dtype.
GDALDataType writeAndReopen( const QString &path, const cv::Mat &labels,
                             double nodataValue, GDALDatasetH &out )
{
  double gt[6] = { 0, 1, 0, static_cast<double>( labels.rows ), 0, -1 };
  if ( !RsPostProcess::saveLabelRaster( path, labels, gt, QString(),
                                        QVector<QRgb>(), QStringList(),
                                        nodataValue, nullptr ) )
    return GDT_Unknown;
  out = GDALOpenEx( path.toUtf8().constData(), GDAL_OF_RASTER,
                    nullptr, nullptr, nullptr );
  REQUIRE( out != nullptr );
  return GDALGetRasterDataType( GDALGetRasterBand( out, 1 ) );
}

} // namespace

// ADR 0055: saveLabelRaster is the canonical class-map writer — it owns the
// ADR 0019 S4 dtype escalation (Byte <= 255, UInt16 <= 65535, Int32 beyond),
// attaches a palette only when one is given, and sets the NoData marker only
// when asked (NaN = none).
TEST_CASE( "PostProcess: saveLabelRaster dtype escalation + no-palette", "[classify][post]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  SECTION( "labels <= 255 → Byte, no palette, NoData marker set" )
  {
    cv::Mat labels( 2, 2, CV_32S );
    labels.setTo( 0 );
    labels.at<int>( 0, 0 ) = 1;
    labels.at<int>( 1, 1 ) = 200;

    GDALDatasetH ds = nullptr;
    const GDALDataType dt = writeAndReopen( tmp.path() + "/byte.tif", labels, 0.0, ds );
    CHECK( dt == GDT_Byte );
    // No palette requested → band must not be palette-indexed.
    CHECK( GDALGetRasterColorInterpretation( GDALGetRasterBand( ds, 1 ) )
           != GCI_PaletteIndex );
    int success = 0;
    CHECK( GDALGetRasterNoDataValue( GDALGetRasterBand( ds, 1 ), &success ) == 0.0 );
    CHECK( success == 1 );
    GDALClose( ds );
  }

  SECTION( "labels in 256..65535 → UInt16" )
  {
    cv::Mat labels( 1, 2, CV_32S );
    labels.at<int>( 0, 0 ) = 255;
    labels.at<int>( 0, 1 ) = 300;

    GDALDatasetH ds = nullptr;
    const GDALDataType dt = writeAndReopen( tmp.path() + "/u16.tif", labels,
                                            std::numeric_limits<double>::quiet_NaN(), ds );
    CHECK( dt == GDT_UInt16 );
    std::vector<int> px( 2 );
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Read, 0, 0, 2, 1,
                           px.data(), 2, 1, GDT_Int32, 0, 0 ) == CE_None );
    CHECK( px[0] == 255 );
    CHECK( px[1] == 300 ); // escalated, never clamped
    GDALClose( ds );
  }

  SECTION( "labels > 65535 → Int32" )
  {
    cv::Mat labels( 1, 2, CV_32S );
    labels.at<int>( 0, 0 ) = 70000;
    labels.at<int>( 0, 1 ) = -1; // negative forces Int32 too

    GDALDatasetH ds = nullptr;
    const GDALDataType dt = writeAndReopen( tmp.path() + "/i32.tif", labels,
                                            std::numeric_limits<double>::quiet_NaN(), ds );
    CHECK( dt == GDT_Int32 );
    GDALClose( ds );
  }

  SECTION( "negative labels without large positives → Int32 and exact values" )
  {
    // Independent negative-branch oracle: pairing -1 with 70000 would let a
    // writer that ignored minV<0 escalate for the large positive alone, while
    // silently Byte-clamping every purely negative class map.
    cv::Mat labels( 1, 2, CV_32S );
    labels.at<int>( 0, 0 ) = 0;
    labels.at<int>( 0, 1 ) = -1;

    GDALDatasetH ds = nullptr;
    const GDALDataType dt = writeAndReopen( tmp.path() + "/negative-i32.tif", labels,
                                            std::numeric_limits<double>::quiet_NaN(), ds );
    CHECK( dt == GDT_Int32 );
    std::vector<int> px( 2 );
    REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Read, 0, 0, 2, 1,
                           px.data(), 2, 1, GDT_Int32, 0, 0 ) == CE_None );
    CHECK( px[0] == 0 );
    CHECK( px[1] == -1 );
    GDALClose( ds );
  }

  SECTION( "NaN nodataValue → no NoData marker" )
  {
    cv::Mat labels( 1, 1, CV_32S, cv::Scalar( 7 ) );

    GDALDatasetH ds = nullptr;
    const GDALDataType dt = writeAndReopen( tmp.path() + "/nond.tif", labels,
                                            std::numeric_limits<double>::quiet_NaN(), ds );
    CHECK( dt == GDT_Byte );
    int success = 0;
    GDALGetRasterNoDataValue( GDALGetRasterBand( ds, 1 ), &success );
    CHECK( success == 0 );
    GDALClose( ds );
  }
}

#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_registry.h"
#include <QFile>

TEST_CASE( "RsMajorityFilterOperator and RsRecodeOperator end-to-end execution", "[classify][post][operators]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString inputPath = tmp.path() + "/test_labels.tif";
  const QString majPath = tmp.path() + "/test_maj.tif";
  const QString recodePath = tmp.path() + "/test_recode.tif";

  // Create a 5x5 label raster with a speckle pixel at (2,2)
  cv::Mat labels( 5, 5, CV_32S, cv::Scalar( 1 ) );
  labels.at<int>( 2, 2 ) = 9;

  double gt[6] = { 0, 1, 0, 5, 0, -1 };
  QString err;
  REQUIRE( RsPostProcess::saveLabelRaster( inputPath, labels, gt, QString(),
                                           QVector<QRgb>(), QStringList(),
                                           std::numeric_limits<double>::quiet_NaN(), &err ) );

  auto &registry = sicnu::operators::RSOperatorRegistry::instance();
  REQUIRE( registry.hasOperator( "rs:majority_filter" ) );
  REQUIRE( registry.hasOperator( "rs:recode" ) );

  // 1. Run Majority Filter Operator
  auto majOp = registry.create( "rs:majority_filter" );
  REQUIRE( majOp != nullptr );

  Json::Value majParams( Json::objectValue );
  majParams["input"] = inputPath.toStdString();
  majParams["output"] = majPath.toStdString();
  majParams["kernel"] = 3;

  sicnu::operators::RSOperatorContext ctx;
  Json::Value majResult = majOp->run( majParams, ctx );
  REQUIRE( majResult.isMember( "output" ) );
  REQUIRE( QFile::exists( majPath ) );

  // Verify majority filter smoothed out the speckle pixel at (2,2)
  cv::Mat filteredLabels;
  double outGt[6];
  QString outWkt;
  REQUIRE( RsPostProcess::loadLabelRaster( majPath, filteredLabels, outGt, outWkt, &err ) );
  CHECK( filteredLabels.at<int>( 2, 2 ) == 1 );

  // 2. Run Recode Operator (remap label 1 to label 10)
  auto recodeOp = registry.create( "rs:recode" );
  REQUIRE( recodeOp != nullptr );

  Json::Value recodeParams( Json::objectValue );
  recodeParams["input"] = majPath.toStdString();
  recodeParams["output"] = recodePath.toStdString();
  Json::Value map( Json::objectValue );
  map["1"] = 10;
  recodeParams["recode_map"] = map;

  Json::Value recodeResult = recodeOp->run( recodeParams, ctx );
  REQUIRE( recodeResult.isMember( "output" ) );
  REQUIRE( QFile::exists( recodePath ) );

  cv::Mat recodedLabels;
  REQUIRE( RsPostProcess::loadLabelRaster( recodePath, recodedLabels, outGt, outWkt, &err ) );
  CHECK( recodedLabels.at<int>( 0, 0 ) == 10 );
  CHECK( recodedLabels.at<int>( 2, 2 ) == 10 );
}

TEST_CASE( "PostProcess: failed save does not destroy the previous output (#285)",
           "[classify][post]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString path = tmp.path() + "/out.tif";
  cv::Mat labels( 4, 4, CV_32S );
  labels.setTo( 0 );
  labels.at<int>( 0, 0 ) = 1;
  labels.at<int>( 3, 3 ) = 2;
  double gt[6] = { 0, 1, 0, 4, 0, -1 };

  // 1. A valid first output exists.
  REQUIRE( RsPostProcess::saveLabelRaster( path, labels, gt, QString(),
                                           QVector<QRgb>(), QStringList(),
                                           std::numeric_limits<double>::quiet_NaN(), nullptr ) );

  // 2. A failing re-run (unwritable directory) must leave it intact.
  const QString unwritable = tmp.path() + "/no_such_dir/out.tif";
  QString err;
  REQUIRE_FALSE( RsPostProcess::saveLabelRaster( unwritable, labels, gt, QString(),
                                                 QVector<QRgb>(), QStringList(),
                                                 std::numeric_limits<double>::quiet_NaN(), &err ) );
  REQUIRE_FALSE( err.isEmpty() );

  // 3. The original file still reads back with the same values.
  GDALDatasetH ds = GDALOpenEx( path.toUtf8().constData(), GDAL_OF_RASTER,
                                nullptr, nullptr, nullptr );
  REQUIRE( ds != nullptr );
  int vals[16] = { 0 };
  GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
  REQUIRE( GDALRasterIO( band, GF_Read, 0, 0, 4, 4, vals, 4, 4, GDT_Int32, 0, 0 ) == CE_None );
  GDALClose( ds );
  REQUIRE( vals[0] == 1 );
  REQUIRE( vals[15] == 2 );

  // 4. A successful overwrite replaces the file (and leaves no .tmp~ behind).
  labels.at<int>( 3, 3 ) = 9;
  REQUIRE( RsPostProcess::saveLabelRaster( path, labels, gt, QString(),
                                           QVector<QRgb>(), QStringList(),
                                           std::numeric_limits<double>::quiet_NaN(), nullptr ) );
  REQUIRE_FALSE( QFileInfo::exists( path + QLatin1String( ".tmp~" ) ) );
  ds = GDALOpenEx( path.toUtf8().constData(), GDAL_OF_RASTER, nullptr, nullptr, nullptr );
  REQUIRE( ds != nullptr );
  REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Read, 0, 0, 4, 4, vals, 4, 4, GDT_Int32, 0, 0 ) == CE_None );
  GDALClose( ds );
  REQUIRE( vals[15] == 9 );
}

TEST_CASE( "PostProcess: polygonize successfully overwrites existing destination (#404)",
           "[classify][post]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  GDALAllRegister();

  const QString rasterPath = tmp.path() + "/label.tif";
  const QString shpPath = tmp.path() + "/poly.shp";

  cv::Mat labels( 4, 4, CV_32S );
  labels.setTo( 1 );
  labels.at<int>( 0, 0 ) = 2;
  double gt[6] = { 0, 1, 0, 4, 0, -1 };
  REQUIRE( RsPostProcess::saveLabelRaster( rasterPath, labels, gt, QString(),
                                           QVector<QRgb>(), QStringList(),
                                           std::numeric_limits<double>::quiet_NaN(), nullptr ) );

  // 1. Initial polygonization to shpPath
  QString err;
  REQUIRE( RsPostProcess::polygonize( rasterPath, shpPath, QStringLiteral( "DN" ), &err ) );
  REQUIRE( QFile::exists( shpPath ) );
  REQUIRE_FALSE( QFile::exists( tmp.path() + QStringLiteral( "/poly.tmp~.shp" ) ) );
  REQUIRE_FALSE( QFile::exists( shpPath + QLatin1String( ".tmp~" ) ) );

  // 2. Second polygonization overwriting existing shpPath
  REQUIRE( RsPostProcess::polygonize( rasterPath, shpPath, QStringLiteral( "DN" ), &err ) );
  REQUIRE( QFile::exists( shpPath ) );
  REQUIRE_FALSE( QFile::exists( tmp.path() + QStringLiteral( "/poly.tmp~.shp" ) ) );
  REQUIRE_FALSE( QFile::exists( shpPath + QLatin1String( ".tmp~" ) ) );
}


TEST_CASE( "majorityFilter handles more than 64 distinct labels in a 9x9 window (#612)", "[post_process]" )
{
  // A 9x9 window centered on label 1 surrounded by 80 distinct other labels:
  // previously the fixed 64-entry table dropped labels beyond the 64th, and
  // label 0 (NoData) could win. Label 1 is the ONLY repeated label, so the
  // mode must be 1 under the corrected vote table.
  cv::Mat src( 9, 9, CV_32SC1 );
  int v = 2;
  for ( int r = 0; r < 9; ++r )
    for ( int c = 0; c < 9; ++c )
    {
      if ( r == 4 && c == 4 )
        src.at<int>( r, c ) = 1;
      else if ( r == 4 && c == 3 )
        src.at<int>( r, c ) = 1; // second vote for label 1
      else
        src.at<int>( r, c ) = v++;
    }
  cv::Mat dst;
  REQUIRE( RsPostProcess::majorityFilter( src, dst, 9, nullptr ) );
  REQUIRE( dst.at<int>( 4, 4 ) == 1 );
}

TEST_CASE( "majorityFilter does not let label 0 (NoData) win (#612)", "[post_process]" )
{
  // Center pixel is valid label 7; most of the window is 0 (NoData). The
  // mode of the VALID votes must win; NoData must not grow into the center.
  cv::Mat src( 5, 5, CV_32SC1, cv::Scalar( 0 ) );
  src.at<int>( 2, 2 ) = 7;
  src.at<int>( 2, 1 ) = 7;
  src.at<int>( 1, 2 ) = 7;
  cv::Mat dst;
  REQUIRE( RsPostProcess::majorityFilter( src, dst, 5, nullptr ) );
  REQUIRE( dst.at<int>( 2, 2 ) == 7 );
}

TEST_CASE( "majorityFilter keeps a NoData (label 0) center as NoData (#700)", "[post_process][700]" )
{
  // The center pixel is NoData (label 0) surrounded by a uniform class 5.
  // The filter must not grow class 5 into the NoData center; only VALID
  // centers are replaced by the window mode.
  cv::Mat src( 5, 5, CV_32SC1, cv::Scalar( 5 ) );
  src.at<int>( 2, 2 ) = 0;
  cv::Mat dst;
  REQUIRE( RsPostProcess::majorityFilter( src, dst, 3, nullptr ) );
  REQUIRE( dst.at<int>( 2, 2 ) == 0 );
  // Valid centers are still smoothed to the window mode.
  REQUIRE( dst.at<int>( 0, 0 ) == 5 );
}

TEST_CASE( "RsPostProcess::sieve does not swap labels of adjacent small patches (R10-A/AN-2)", "[postprocess][sieve][r10a]" )
{
  // Two adjacent 1-px patches of different classes: each patch's majority
  // border neighbour is the OTHER patch. Replacement values must be computed
  // on a working copy (gdal_sieve discipline) — frozen-original reads make
  // the pair silently SWAP classes, which preserves per-class totals while
  // corrupting the actual pixels (and every downstream polygon attribute).
  cv::Mat src( 5, 5, CV_32SC1, cv::Scalar( 0 ) );
  src.at<int>( 2, 2 ) = 1;
  src.at<int>( 2, 3 ) = 2;
  cv::Mat dst;
  REQUIRE( RsPostProcess::sieve( src, dst, 4, 8 ) );
  const int a = dst.at<int>( 2, 2 );
  const int b = dst.at<int>( 2, 3 );
  // No swap (a==b), AND the pair must land on a real class — NoData (0)
  // eating both patches would also make them equal, but that silently
  // deletes classified pixels (AN-3 semantics).
  REQUIRE( a == b );
  REQUIRE( ( a == 1 || a == 2 ) );
}
