// ADR 0019 slice S2 — RsClassificationPipeline tests.
//
// Crosses the module's seam directly (no QgsTask): fit → predict → write on
// small programmatically-built GeoTIFFs, dtype escalation, NoData →
// unclassified, held-out accuracy, KMeans Hungarian remap, model sidecar
// round-trip, and cancel mid-predict removing the partial output.
#include <catch2/catch_test_macros.hpp>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <gdal_priv.h>
#include <ogr_api.h>

#include <functional>
#include <type_traits>
#include <vector>

#include "rs_classification_pipeline.h"
#include "rs_classification_utils.h"
#include "rs_classifier_kmeans.h"
#include "rs_classifier_normalbayes.h"
#include "rs_cross_validation.h"

namespace
{

/// Write a Float32 GeoTIFF with 3 distinct spectral regions (like the e2e
/// task test): (r<H/2, c<W/2) → region 0 → band-0 ≈ 200, others ≈ 20;
/// (r<H/2, c>=W/2) → region 1 → band-1 high; (r>=H/2) → region 2 → band-2
/// high. When nodataRegion is set, region 0 pixels carry -9999 in all bands
/// and every band gets that NoData value.
void createThreeRegionRaster( const QString &path, int W, int H, bool nodataRegion = false )
{
  GDALAllRegister();
  GDALDriver *drv = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  REQUIRE( drv != nullptr );
  GDALDataset *ds = drv->Create( path.toUtf8().constData(),
                                 W, H, 3, GDT_Float32, nullptr );
  REQUIRE( ds != nullptr );

  std::vector<float> band( static_cast<size_t>( W ) * static_cast<size_t>( H ) );
  for ( int b = 0; b < 3; ++b )
  {
    for ( int r = 0; r < H; ++r )
    {
      for ( int c = 0; c < W; ++c )
      {
        const int region = ( r < H / 2 && c < W / 2 ) ? 0
                                                        : ( r < H / 2 ? 1 : 2 );
        float v = ( b == region ? 200.0f : 20.0f )
                  + static_cast<float>( ( r * 7 + c * 3 + b ) % 5 );
        if ( nodataRegion && region == 0 )
          v = -9999.0f;
        band[static_cast<size_t>( r * W + c )] = v;
      }
    }
    GDALRasterBand *rb = ds->GetRasterBand( b + 1 );
    rb->RasterIO( GF_Write, 0, 0, W, H, band.data(), W, H, GDT_Float32, 0, 0 );
    if ( nodataRegion )
      rb->SetNoDataValue( -9999.0 );
  }
  double gt[6] = { 0, 1, 0, static_cast<double>( H ), 0, -1 };
  ds->SetGeoTransform( gt );
  GDALClose( ds );
}

/// Create a three-feature GPKG whose polygons exactly cover the three spectral
/// regions of createThreeRegionRaster(32x32). The raster has no declared CRS,
/// so the vector layer deliberately has none either.
void createThreeRegionTrainingVector( const QString &path )
{
  GDALAllRegister();
  GDALDriverH drv = GDALGetDriverByName( "GPKG" );
  REQUIRE( drv != nullptr );
  GDALDatasetH ds = GDALCreate( drv, path.toUtf8().constData(),
                                0, 0, 0, GDT_Unknown, nullptr );
  REQUIRE( ds != nullptr );
  OGRLayerH lyr = GDALDatasetCreateLayer( ds, "training", nullptr,
                                          wkbPolygon, nullptr );
  REQUIRE( lyr != nullptr );

  OGRFieldDefnH fld = OGR_Fld_Create( "class_id", OFTInteger );
  REQUIRE( OGR_L_CreateField( lyr, fld, true ) == OGRERR_NONE );
  OGR_Fld_Destroy( fld );

  const auto addSquare = [&]( int classId, double x0, double y0, double x1, double y1 ) {
    OGRGeometryH ring = OGR_G_CreateGeometry( wkbLinearRing );
    OGR_G_AddPoint_2D( ring, x0, y0 );
    OGR_G_AddPoint_2D( ring, x1, y0 );
    OGR_G_AddPoint_2D( ring, x1, y1 );
    OGR_G_AddPoint_2D( ring, x0, y1 );
    OGR_G_AddPoint_2D( ring, x0, y0 );
    OGRGeometryH poly = OGR_G_CreateGeometry( wkbPolygon );
    REQUIRE( OGR_G_AddGeometryDirectly( poly, ring ) == OGRERR_NONE );

    OGRFeatureH feat = OGR_F_Create( OGR_L_GetLayerDefn( lyr ) );
    OGR_F_SetFieldInteger( feat, 0, classId );
    REQUIRE( OGR_F_SetGeometryDirectly( feat, poly ) == OGRERR_NONE );
    REQUIRE( OGR_L_CreateFeature( lyr, feat ) == OGRERR_NONE );
    OGR_F_Destroy( feat );
  };

  addSquare( 1, 0.0, 32.0, 16.0, 16.0 );  // top-left region
  addSquare( 2, 16.0, 32.0, 32.0, 16.0 ); // top-right region
  addSquare( 3, 0.0, 16.0, 32.0, 0.0 );   // bottom region
  GDALClose( ds );
}

/// 10 hand-labelled pixels per class; classIds default to 1/2/3 matching the
/// three synthetic regions.
void makeTraining( cv::Mat &X, cv::Mat &y, const QVector<int> &classIds = { 1, 2, 3 } )
{
  X = cv::Mat( 10 * classIds.size(), 3, CV_32F );
  y = cv::Mat( 10 * classIds.size(), 1, CV_32S );
  for ( int cls = 0; cls < classIds.size(); ++cls )
  {
    for ( int i = 0; i < 10; ++i )
    {
      const int row = cls * 10 + i;
      for ( int b = 0; b < 3; ++b )
        X.at<float>( row, b ) = ( b == cls ? 200.0f : 20.0f );
      y.at<int>( row, 0 ) = classIds[cls];
    }
  }
}

RsClassificationPipeline::Config baseConfig( const QString &src, const QString &out )
{
  RsClassificationPipeline::Config cfg;
  cfg.sourceRaster = src;
  cfg.outputRaster = out;
  cfg.bandIndices = { 1, 2, 3 };
  cfg.classColors[1] = QColor( "#cc0000" );
  cfg.classColors[2] = QColor( "#00cc00" );
  cfg.classColors[3] = QColor( "#0000cc" );
  cfg.methodName = QStringLiteral( "NormalBayes" );
  return cfg;
}

int readPixel( GDALDataset *ds, int x, int y )
{
  int v = -1;
  ds->GetRasterBand( 1 )->RasterIO( GF_Read, x, y, 1, 1, &v, 1, 1, GDT_Int32, 0, 0 );
  return v;
}

} // namespace

TEST_CASE(
  "Classification pipeline: 32x32 raster + 3 classes produces valid GeoTIFF",
  "[classify][pipeline]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;

  double lastFraction = 0.0;
  const RsClassificationPipelineResult res = RsClassificationPipeline::run(
    std::move( cfg ),
    [&lastFraction]( double fraction, const QString & )
    {
      lastFraction = fraction;
      return true;
    } );

  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::None );
  REQUIRE( res.totalPixels == 32 * 32 );
  REQUIRE( res.durationMs >= 0 );
  REQUIRE( lastFraction == 1.0 );
  REQUIRE( QFile::exists( tmp.path() + "/out.tif" ) );

  GDALDataset *outDs = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( outDs != nullptr );
  REQUIRE( outDs->GetRasterBand( 1 )->GetRasterDataType() == GDT_Byte );
  REQUIRE( readPixel( outDs, 2, 2 ) == 1 );
  REQUIRE( readPixel( outDs, 28, 2 ) == 2 );
  REQUIRE( readPixel( outDs, 16, 28 ) == 3 );
  REQUIRE( outDs->GetRasterBand( 1 )->GetColorTable() != nullptr );
  GDALClose( outDs );
}

TEST_CASE(
  "Classification pipeline: class ids > 255 escalate output to UInt16 without clamping",
  "[classify][pipeline][dtype]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y, { 1, 2, 300 } );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.classColors[300] = QColor( "#0000cc" );

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );

  GDALDataset *outDs = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( outDs != nullptr );
  // No silent clamp into Byte: band escalates to UInt16.
  REQUIRE( outDs->GetRasterBand( 1 )->GetRasterDataType() == GDT_UInt16 );
  REQUIRE( readPixel( outDs, 2, 2 ) == 1 );
  REQUIRE( readPixel( outDs, 28, 2 ) == 2 );
  REQUIRE( readPixel( outDs, 16, 28 ) == 300 );
  GDALClose( outDs );
}

TEST_CASE(
  "Classification pipeline: negative unclassified/class id escalates output to signed Int32",
  "[classify][pipeline][dtype]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y, { 1, 2, 3 } );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.ignoreOptions.writeOutputNodata = true;
  cfg.ignoreOptions.unclassifiedValue = -1;

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );

  GDALDataset *outDs = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( outDs != nullptr );
  REQUIRE( outDs->GetRasterBand( 1 )->GetRasterDataType() == GDT_Int32 );
  GDALClose( outDs );

  // Even if writeOutputNodata is false, negative unclassified value must still
  // widen to GDT_Int32 to prevent unclassified pixels from wrapping into 255.
  RsClassificationPipeline::Config cfgNoNodata = baseConfig( srcPath, tmp.path() + "/out_no_nodata.tif" );
  cfgNoNodata.backend.reset( new RsClassifierNormalBayes );
  cfgNoNodata.trainX = X;
  cfgNoNodata.trainY = y;
  cfgNoNodata.ignoreOptions.writeOutputNodata = false;
  cfgNoNodata.ignoreOptions.unclassifiedValue = -1;

  const RsClassificationPipelineResult resNoNodata = RsClassificationPipeline::run( std::move( cfgNoNodata ) );
  INFO( resNoNodata.errorMessage.toStdString() );
  REQUIRE( resNoNodata.ok );

  GDALDataset *outDsNoNodata = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out_no_nodata.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( outDsNoNodata != nullptr );
  REQUIRE( outDsNoNodata->GetRasterBand( 1 )->GetRasterDataType() == GDT_Int32 );
  GDALClose( outDsNoNodata );
}

namespace
{
class MockOverflowClassifier final : public RsClassifierBackend
{
  public:
    explicit MockOverflowClassifier( int predClassId ) : mPredClassId( predClassId ) {}
    bool fit( const cv::Mat &, const cv::Mat & ) override { return true; }
    cv::Mat predict( const cv::Mat &X ) const override
    {
      cv::Mat out( X.rows, 1, CV_32S );
      out.setTo( mPredClassId );
      return out;
    }
    QString name() const override { return QStringLiteral( "MockOverflow" ); }
    bool isFitted() const override { return true; }
  private:
    int mPredClassId = 300;
};
} // namespace

TEST_CASE(
  "Classification pipeline: outType capacity overflow is refused fail-closed without silent clamping",
  "[classify][pipeline][dtype][overflow]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new MockOverflowClassifier( 300 ) );
  cfg.classColors[1] = QColor( "#ff0000" );
  cfg.classColors[2] = QColor( "#00ff00" );

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::PredictionFailed );
  REQUIRE( res.errorMessage.contains( "exceeds output raster data type capacity" ) );
  REQUIRE( !QFile::exists( tmp.path() + "/out.tif" ) );
}

TEST_CASE(
  "Classification pipeline: source NoData pixels map to unclassified class 0",
  "[classify][pipeline][nodata]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32, /*nodataRegion=*/true );

  cv::Mat X, y;
  makeTraining( X, y );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );

  GDALDataset *outDs = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( outDs != nullptr );
  // Region 0 is entirely NoData → unclassified 0; other regions classify.
  REQUIRE( readPixel( outDs, 2, 2 ) == 0 );
  REQUIRE( readPixel( outDs, 28, 2 ) == 2 );
  REQUIRE( readPixel( outDs, 16, 28 ) == 3 );
  // Output band carries the unclassified value as GDAL NoData.
  int success = 0;
  const double nd = outDs->GetRasterBand( 1 )->GetNoDataValue( &success );
  REQUIRE( success != 0 );
  REQUIRE( nd == 0.0 );
  GDALClose( outDs );
}

TEST_CASE(
  "Classification pipeline: held-out split populates accuracy assessment",
  "[classify][pipeline][accuracy]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.testX = X.clone();
  cfg.testY = y.clone();

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );
  // Perfectly separable training data scored on itself → perfect accuracy.
  REQUIRE( res.accuracy.classIds == QVector<int>( { 1, 2, 3 } ) );
  REQUIRE( res.accuracy.overallAccuracy == 1.0 );
  REQUIRE( res.accuracy.kappa == 1.0 );
  REQUIRE( res.accuracy.confusion.rows == 3 );
  REQUIRE( res.accuracy.confusion.cols == 3 );
}

TEST_CASE(
  "Classification pipeline: KMeans cluster IDs are Hungarian-remapped for accuracy",
  "[classify][pipeline][kmeans]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  // Two well-separated clusters; true labels 1 (low DN) and 2 (high DN).
  cv::Mat X( 40, 3, CV_32F ), y( 40, 1, CV_32S );
  for ( int i = 0; i < 40; ++i )
  {
    const bool high = i >= 20;
    for ( int b = 0; b < 3; ++b )
      X.at<float>( i, b ) = ( high ? 200.0f : 20.0f )
                            + static_cast<float>( ( i * 3 + b ) % 5 );
    y.at<int>( i, 0 ) = high ? 2 : 1;
  }

  RsClassificationPipeline::Config cfg;
  cfg.sourceRaster = srcPath;
  cfg.outputRaster = tmp.path() + "/out.tif";
  cfg.bandIndices = { 1, 2, 3 };
  cfg.backend.reset( new RsClassifierKMeans( 2 ) );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.testX = X.clone();
  cfg.testY = y.clone();
  cfg.methodName = QStringLiteral( "KMeans" );

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );
  // Cluster IDs (1..K) are arbitrary; after Hungarian remapping the held-out
  // accuracy must align with the true labels on these separable blobs.
  REQUIRE( res.accuracy.classIds.size() == 2 );
  REQUIRE( res.accuracy.overallAccuracy >= 0.95 );
}

TEST_CASE(
  "Classification pipeline: KMeans remap is backend-driven (lowercase methodName still remaps permuted labels)",
  "[classify][pipeline][kmeans][remap]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  // Non-contiguous training labels 5/9 (band-0-high ↔ 5, band-1-high ↔ 9):
  // the Hungarian remap must map the arbitrary cluster ids onto the TRAINING
  // labels — in the accuracy path and in the written class map — and must do
  // so regardless of the methodName spelling (no "KMeans" magic string).
  cv::Mat X, y;
  makeTraining( X, y, { 5, 9 } );

  RsClassificationPipeline::Config cfg;
  cfg.sourceRaster = srcPath;
  cfg.outputRaster = tmp.path() + "/out.tif";
  cfg.bandIndices = { 1, 2, 3 };
  cfg.backend.reset( new RsClassifierKMeans( 2 ) );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.testX = X.clone();
  cfg.testY = y.clone();
  cfg.methodName = QStringLiteral( "kmeans" ); // lowercase — metadata only
  cfg.classColors[5] = QColor( "#cc0000" );
  cfg.classColors[9] = QColor( "#0000cc" );

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );
  // Predictions align with the training labels, not with raw cluster ids 1/2.
  REQUIRE( res.accuracy.classIds == QVector<int>( { 5, 9 } ) );
  REQUIRE( res.accuracy.overallAccuracy == 1.0 );
  REQUIRE( res.accuracy.kappa == 1.0 );

  // Tile path: region 0 (band-0 high) → 5, region 1 (band-1 high) → 9.
  GDALDataset *outDs = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( outDs != nullptr );
  REQUIRE( readPixel( outDs, 2, 2 ) == 5 );
  REQUIRE( readPixel( outDs, 28, 2 ) == 9 );
  GDALClose( outDs );
}

TEST_CASE(
  "Classification pipeline: model + superset sidecar round-trip reproduces the class map",
  "[classify][pipeline][sidecar]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  // Train on scaled features so the sidecar scaler actually matters.
  RsFeatureScaler scaler;
  REQUIRE( scaler.fit( X ) );
  const cv::Mat scaledX = scaler.transform( X );
  REQUIRE( !scaledX.empty() );

  const QString modelPath = tmp.path() + "/model.yml";

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out1.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = scaledX;
  cfg.trainY = y;
  cfg.scaler = scaler;
  cfg.modelSavePath = modelPath;

  const RsClassificationPipelineResult res1 = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res1.errorMessage.toStdString() );
  REQUIRE( res1.ok );

  // Superset sidecar written; legacy .scale.json sidecar is gone for good.
  const QString metaPath = RsClassificationPipeline::sidecarPathForModel( modelPath );
  REQUIRE( metaPath == tmp.path() + "/model.meta.json" );
  REQUIRE( QFile::exists( metaPath ) );
  REQUIRE( !QFile::exists( tmp.path() + "/model.scale.json" ) );

  // Sidecar carries method + fitted scaler + class metadata + feature schema
  // + version.
  QString method;
  RsFeatureScaler loadedScaler;
  QHash<int, QColor> loadedColors;
  QVector<int> loadedFeatures;
  RsAccuracyAssessment::Result loadedAccuracy;
  QHash<int, int> loadedRemap;
  REQUIRE( RsClassificationPipeline::loadModelSidecar(
    modelPath, method, loadedScaler, loadedColors, loadedFeatures, loadedAccuracy, loadedRemap ) );
  REQUIRE( method == QStringLiteral( "NormalBayes" ) );
  REQUIRE( loadedScaler.isFitted() );
  REQUIRE( loadedScaler.bandCount() == 3 );
  REQUIRE( loadedColors.value( 1 ) == QColor( "#cc0000" ) );
  REQUIRE( loadedColors.value( 3 ) == QColor( "#0000cc" ) );
  // Feature schema records the training band selection (1-based).
  REQUIRE( loadedFeatures == QVector<int>( { 1, 2, 3 } ) );

  // Predict-only run: backend loaded from YAML, scaler from the sidecar,
  // no training data supplied.
  auto loadedBackend = std::make_unique<RsClassifierNormalBayes>();
  REQUIRE( loadedBackend->load( modelPath ) );
  REQUIRE( loadedBackend->isFitted() );

  RsClassificationPipeline::Config cfg2 = baseConfig( srcPath, tmp.path() + "/out2.tif" );
  cfg2.backend = std::move( loadedBackend );
  cfg2.scaler = loadedScaler;

  const RsClassificationPipelineResult res2 = RsClassificationPipeline::run( std::move( cfg2 ) );
  INFO( res2.errorMessage.toStdString() );
  REQUIRE( res2.ok );

  // Identical class maps.
  GDALDataset *ds1 = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out1.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  GDALDataset *ds2 = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out2.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( ds1 != nullptr );
  REQUIRE( ds2 != nullptr );
  std::vector<uint8_t> map1( 32 * 32 ), map2( 32 * 32 );
  ds1->GetRasterBand( 1 )->RasterIO( GF_Read, 0, 0, 32, 32, map1.data(), 32, 32, GDT_Byte, 0, 0 );
  ds2->GetRasterBand( 1 )->RasterIO( GF_Read, 0, 0, 32, 32, map2.data(), 32, 32, GDT_Byte, 0, 0 );
  GDALClose( ds1 );
  GDALClose( ds2 );
  REQUIRE( map1 == map2 );
}

TEST_CASE(
  "Classification pipeline: cancel mid-predict removes the partial output",
  "[classify][pipeline][cancel]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  // 300x300 → 4 tiles of 256 → several tile-progress reports.
  createThreeRegionRaster( srcPath, 300, 300 );

  cv::Mat X, y;
  makeTraining( X, y );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;

  // Accept the post-training 0.30 report, cancel on the first tile report.
  const RsClassificationPipelineResult res = RsClassificationPipeline::run(
    std::move( cfg ),
    []( double fraction, const QString & ) { return fraction <= 0.30; } );

  REQUIRE( !res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::Cancelled );
  REQUIRE( res.errorMessage == QStringLiteral( "Cancelled" ) );
  REQUIRE( !QFile::exists( tmp.path() + "/out.tif" ) );
}

TEST_CASE(
  "Classification pipeline: backend without training data fails with typed error",
  "[classify][pipeline][errors]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::NotFittedNoTrainingData );
  REQUIRE( res.errorMessage == QStringLiteral( "Backend not fitted and no training data supplied" ) );
  REQUIRE( !QFile::exists( tmp.path() + "/out.tif" ) );
}

TEST_CASE(
  "Classification pipeline: invalid vector file reports typed VectorOpenFailed error",
  "[classify][pipeline][vector][errors]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainingVector = tmp.path() + "/nonexistent.shp";

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::VectorOpenFailed );
  REQUIRE( !QFile::exists( tmp.path() + "/out.tif" ) );
}

TEST_CASE(
  "Classification pipeline: fitScaler and testSplit parameters operate during run()",
  "[classify][pipeline][scaler][split]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );
  const QString vectorPath = tmp.path() + "/training.gpkg";
  createThreeRegionTrainingVector( vectorPath );

  const QString modelPath = tmp.path() + "/model.yaml";
  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainingVector = vectorPath;
  cfg.fitScaler = true;
  cfg.testSplit = 0.3;
  cfg.modelSavePath = modelPath;
  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::None );
  REQUIRE( QFile::exists( tmp.path() + "/out.tif" ) );

  // The extraction branch is the only path that applies fitScaler/testSplit.
  // A populated holdout confusion matrix proves the split ran; the persisted
  // sidecar must carry the scaler fitted on the training split.
  REQUIRE( !res.accuracy.confusion.empty() );
  REQUIRE( res.accuracy.classIds == QVector<int>( { 1, 2, 3 } ) );

  RsClassificationPipeline::SidecarData sidecar;
  REQUIRE( RsClassificationPipeline::loadModelSidecarFull( modelPath, sidecar ) );
  REQUIRE( sidecar.scaler.isFitted() );
  REQUIRE( sidecar.scaler.bandCount() == 3 );
  REQUIRE( sidecar.accuracy.classIds == QVector<int>( { 1, 2, 3 } ) );
}

TEST_CASE(
  "Classification pipeline: modelLoadPath automatically loads model and sidecar for predict-only mode",
  "[classify][pipeline][predict_only]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  const QString modelPath = tmp.path() + "/model.yml";

  // Step 1: Train & save model
  RsClassificationPipeline::Config trainCfg = baseConfig( srcPath, tmp.path() + "/out1.tif" );
  trainCfg.backend.reset( new RsClassifierNormalBayes );
  trainCfg.trainX = X;
  trainCfg.trainY = y;
  trainCfg.modelSavePath = modelPath;

  const RsClassificationPipelineResult trainRes = RsClassificationPipeline::run( std::move( trainCfg ) );
  REQUIRE( trainRes.ok );
  REQUIRE( QFile::exists( modelPath ) );

  // Step 2: Predict-only via modelLoadPath (no backend or trainX/trainY supplied)
  RsClassificationPipeline::Config predictCfg = baseConfig( srcPath, tmp.path() + "/out2.tif" );
  predictCfg.modelLoadPath = modelPath;

  const RsClassificationPipelineResult predictRes = RsClassificationPipeline::run( std::move( predictCfg ) );
  INFO( predictRes.errorMessage.toStdString() );
  REQUIRE( predictRes.ok );
  REQUIRE( predictRes.error == RsClassificationPipelineResult::Error::None );
  REQUIRE( QFile::exists( tmp.path() + "/out2.tif" ) );
}



TEST_CASE(
  "Classification pipeline: applying a model to a different band count fails with a typed error",
  "[classify][pipeline][sidecar][compat]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  const QString modelPath = tmp.path() + "/model.yml";

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.modelSavePath = modelPath;
  const RsClassificationPipelineResult res1 = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res1.errorMessage.toStdString() );
  REQUIRE( res1.ok );

  // Predict-only with a band selection that does NOT match the model's
  // training schema (sidecar records features [1,2,3]).
  auto loadedBackend = std::make_unique<RsClassifierNormalBayes>();
  REQUIRE( loadedBackend->load( modelPath ) );

  RsClassificationPipeline::Config cfg2 = baseConfig( srcPath, tmp.path() + "/out2.tif" );
  cfg2.backend = std::move( loadedBackend );
  cfg2.bandIndices = { 1, 2 };
  cfg2.modelLoadPath = modelPath;

  const RsClassificationPipelineResult res2 = RsClassificationPipeline::run( std::move( cfg2 ) );
  CHECK_FALSE( res2.ok );
  CHECK( res2.error == RsClassificationPipelineResult::Error::InvalidBand );
  CHECK( res2.errorMessage.contains( QStringLiteral( "trained on 3 features" ) ) );
  CHECK_FALSE( QFile::exists( tmp.path() + "/out2.tif" ) );
}

TEST_CASE(
  "Classification pipeline: predict-only mode fails when sidecar is missing",
  "[classify][pipeline][sidecar]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  const QString modelPath = tmp.path() + "/model.yml";

  RsClassificationPipeline::Config cfg1 = baseConfig( srcPath, tmp.path() + "/out1.tif" );
  cfg1.backend.reset( new RsClassifierNormalBayes );
  cfg1.trainX = X;
  cfg1.trainY = y;
  cfg1.modelSavePath = modelPath;
  const RsClassificationPipelineResult res1 = RsClassificationPipeline::run( std::move( cfg1 ) );
  REQUIRE( res1.ok );

  // Delete the generated sidecar's MAIN file
  const QString sidecarPath = RsClassificationPipeline::sidecarPathForModel( modelPath );
  const QString lastGoodPath = sidecarPath + QStringLiteral( ".last-good" );
  REQUIRE( QFile::exists( sidecarPath ) );
  REQUIRE( QFile::remove( sidecarPath ) );

  // EN-30-F05: the sidecar read resolves main -> .last-good, so a deleted
  // main with a LIVE rotated generation is NOT "missing" — predict-only
  // loads it (scaled features, class colors intact) instead of refusing.
  if ( QFile::exists( lastGoodPath ) )
  {
    RsClassificationPipeline::Config cfgRecovered =
      baseConfig( srcPath, tmp.path() + "/out_recovered.tif" );
    cfgRecovered.modelLoadPath = modelPath;
    const RsClassificationPipelineResult recovered =
      RsClassificationPipeline::run( std::move( cfgRecovered ) );
    INFO( recovered.errorMessage.toStdString() );
    CHECK( recovered.ok );
    CHECK( QFile::exists( tmp.path() + "/out_recovered.tif" ) );
    REQUIRE( QFile::remove( lastGoodPath ) );
  }

  // Predict-only mode with the sidecar missing (main AND last-good) must
  // fail with ModelSidecarMissing
  RsClassificationPipeline::Config cfg2 = baseConfig( srcPath, tmp.path() + "/out2.tif" );
  cfg2.modelLoadPath = modelPath;

  const RsClassificationPipelineResult res2 = RsClassificationPipeline::run( std::move( cfg2 ) );
  CHECK_FALSE( res2.ok );
  CHECK( res2.error == RsClassificationPipelineResult::Error::ModelSidecarMissing );
  CHECK_FALSE( QFile::exists( tmp.path() + "/out2.tif" ) );
}

TEST_CASE(
  "Classification pipeline: predict-only mode succeeds when pre-loaded backend is provided without sidecar (#403)",
  "[classify][pipeline][sidecar]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  const QString modelPath = tmp.path() + "/model.yml";

  RsClassificationPipeline::Config cfg1 = baseConfig( srcPath, tmp.path() + "/out1.tif" );
  cfg1.backend.reset( new RsClassifierNormalBayes );
  cfg1.trainX = X;
  cfg1.trainY = y;
  cfg1.modelSavePath = modelPath;
  const RsClassificationPipelineResult res1 = RsClassificationPipeline::run( std::move( cfg1 ) );
  REQUIRE( res1.ok );

  // Delete the generated sidecar
  const QString sidecarPath = RsClassificationPipeline::sidecarPathForModel( modelPath );
  REQUIRE( QFile::exists( sidecarPath ) );
  REQUIRE( QFile::remove( sidecarPath ) );

  // Pre-load the backend directly (as done by QgsClassificationMainWindow::loadClassifierModel)
  auto loadedBackend = std::make_unique<RsClassifierNormalBayes>();
  REQUIRE( loadedBackend->load( modelPath ) );

  // Predict-only mode with pre-loaded backend should succeed despite missing sidecar
  RsClassificationPipeline::Config cfg2 = baseConfig( srcPath, tmp.path() + "/out2.tif" );
  cfg2.backend = std::move( loadedBackend );
  cfg2.modelLoadPath = modelPath;

  const RsClassificationPipelineResult res2 = RsClassificationPipeline::run( std::move( cfg2 ) );
  INFO( res2.errorMessage.toStdString() );
  CHECK( res2.ok );
  CHECK( res2.error == RsClassificationPipelineResult::Error::None );
  CHECK( QFile::exists( tmp.path() + "/out2.tif" ) );
}

TEST_CASE(
  "Classification pipeline: predict-only without class colors never clamps large class ids (#1461)",
  "[classify][pipeline][predict_only][dtype]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y, { 1, 2, 300 } );

  const QString modelPath = tmp.path() + "/model.yml";
  RsClassificationPipeline::Config cfg1 = baseConfig( srcPath, tmp.path() + "/out1.tif" );
  cfg1.backend.reset( new RsClassifierNormalBayes );
  cfg1.trainX = X;
  cfg1.trainY = y;
  cfg1.classColors[300] = QColor( "#0000cc" );
  cfg1.modelSavePath = modelPath;
  const RsClassificationPipelineResult res1 = RsClassificationPipeline::run( std::move( cfg1 ) );
  INFO( res1.errorMessage.toStdString() );
  REQUIRE( res1.ok );

  // Predict-only with a pre-loaded backend and NO class colors: the output
  // dtype must come from the model's persisted label space (the labels
  // sidecar bound), not from an unknown maxClassId default of Byte.
  {
    const QString sidecarPath = RsClassificationPipeline::sidecarPathForModel( modelPath );
    REQUIRE( QFile::exists( sidecarPath ) );
    REQUIRE( QFile::remove( sidecarPath ) );
    // EN-30-F05: the read resolves main -> .last-good, so "no sidecar"
    // means the rotated generation is gone too.
    const QString lastGoodPath = sidecarPath + QStringLiteral( ".last-good" );
    if ( QFile::exists( lastGoodPath ) )
      REQUIRE( QFile::remove( lastGoodPath ) );

    auto loadedBackend = std::make_unique<RsClassifierNormalBayes>();
    REQUIRE( loadedBackend->load( modelPath ) );

    RsClassificationPipeline::Config cfg2 = baseConfig( srcPath, tmp.path() + "/out2.tif" );
    cfg2.classColors.clear();
    cfg2.backend = std::move( loadedBackend );
    cfg2.modelLoadPath = modelPath;

    const RsClassificationPipelineResult res2 = RsClassificationPipeline::run( std::move( cfg2 ) );
    INFO( res2.errorMessage.toStdString() );
    REQUIRE( res2.ok );

    GDALDataset *ds = static_cast<GDALDataset *>(
      GDALOpen( ( tmp.path() + "/out2.tif" ).toUtf8().constData(), GA_ReadOnly ) );
    REQUIRE( ds != nullptr );
    // The model's label space {1, 2, 300} bounds the dtype: UInt16, no clamp.
    REQUIRE( ds->GetRasterBand( 1 )->GetRasterDataType() == GDT_UInt16 );
    REQUIRE( readPixel( ds, 16, 28 ) == 300 );
    GDALClose( ds );
  }

  // With the labels sidecar gone too (legacy model), even that bound is
  // unknown: the output must widen to Int32 instead of risking a silent
  // >255 clamp into Byte.
  {
    const QString labelsPath = modelPath + QStringLiteral( ".labels.json" );
    const QString stampPath = modelPath + QStringLiteral( ".labels.required" );
    REQUIRE( QFile::exists( labelsPath ) );
    REQUIRE( QFile::remove( labelsPath ) );
    REQUIRE( QFile::remove( stampPath ) );

    auto loadedBackend = std::make_unique<RsClassifierNormalBayes>();
    REQUIRE( loadedBackend->load( modelPath ) );

    RsClassificationPipeline::Config cfg3 = baseConfig( srcPath, tmp.path() + "/out3.tif" );
    cfg3.classColors.clear();
    cfg3.backend = std::move( loadedBackend );
    cfg3.modelLoadPath = modelPath;

    const RsClassificationPipelineResult res3 = RsClassificationPipeline::run( std::move( cfg3 ) );
    INFO( res3.errorMessage.toStdString() );
    REQUIRE( res3.ok );

    GDALDataset *ds = static_cast<GDALDataset *>(
      GDALOpen( ( tmp.path() + "/out3.tif" ).toUtf8().constData(), GA_ReadOnly ) );
    REQUIRE( ds != nullptr );
    REQUIRE( ds->GetRasterBand( 1 )->GetRasterDataType() == GDT_Int32 );
    REQUIRE( readPixel( ds, 16, 28 ) == 300 );
    GDALClose( ds );
  }
}

TEST_CASE(
  "Classification pipeline: KMeans model sidecar persists and restores clusterRemap for predict-only mode (#410)",
  "[classify][pipeline][kmeans][sidecar]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  // Train with user class IDs 10, 20, 30
  makeTraining( X, y, { 10, 20, 30 } );

  const QString modelPath = tmp.path() + "/kmeans_model.xml";

  RsClassificationPipeline::Config cfg1 = baseConfig( srcPath, tmp.path() + "/out1.tif" );
  cfg1.backend.reset( new RsClassifierKMeans( 3 ) );
  cfg1.methodName = QStringLiteral( "KMeans" );
  cfg1.trainX = X;
  cfg1.trainY = y;
  cfg1.classColors.clear();
  cfg1.classColors[10] = QColor( "#ff0000" );
  cfg1.classColors[20] = QColor( "#00ff00" );
  cfg1.classColors[30] = QColor( "#0000ff" );
  cfg1.modelSavePath = modelPath;
  const RsClassificationPipelineResult res1 = RsClassificationPipeline::run( std::move( cfg1 ) );
  REQUIRE( res1.ok );

  // Verify sidecar exists and has clusterRemap
  const QString sidecarPath = RsClassificationPipeline::sidecarPathForModel( modelPath );
  REQUIRE( QFile::exists( sidecarPath ) );

  // Now run predict-only using the saved model without providing training data
  RsClassificationPipeline::Config cfg2 = baseConfig( srcPath, tmp.path() + "/out2.tif" );
  cfg2.modelLoadPath = modelPath;
  const RsClassificationPipelineResult res2 = RsClassificationPipeline::run( std::move( cfg2 ) );
  INFO( res2.errorMessage.toStdString() );
  REQUIRE( res2.ok );

  GDALDataset *ds = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out2.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( ds != nullptr );
  // Sample pixels from the three regions should be in {10, 20, 30}, not raw cluster IDs {1, 2, 3}
  const int p0 = readPixel( ds, 2, 2 );
  const int p1 = readPixel( ds, 20, 2 );
  const int p2 = readPixel( ds, 16, 20 );
  GDALClose( ds );

  // Exact remap pins: accepting any permutation of {10,20,30} would also
  // pass a sidecar that stored the mapping scrambled — the whole point of
  // the round-trip is that each region keeps ITS user class id.
  CHECK( p0 == 10 );
  CHECK( p1 == 20 );
  CHECK( p2 == 30 );
}

TEST_CASE(
  "Classification pipeline: Class 0 is not marked as NoData in output GeoTIFF (#409)",
  "[classify][pipeline][nodata]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  // Train with class 0 included
  makeTraining( X, y, { 0, 1, 2 } );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out_cls0.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.classColors.clear();
  cfg.classColors[0] = QColor( "#ff0000" );
  cfg.classColors[1] = QColor( "#00ff00" );
  cfg.classColors[2] = QColor( "#0000ff" );
  cfg.ignoreOptions.writeOutputNodata = true;
  cfg.ignoreOptions.unclassifiedValue = 0;

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  REQUIRE( res.ok );

  GDALDataset *ds = static_cast<GDALDataset *>(
    GDALOpen( ( tmp.path() + "/out_cls0.tif" ).toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( ds != nullptr );
  int hasNoData = 0;
  ds->GetRasterBand( 1 )->GetNoDataValue( &hasNoData );
  // Since class 0 is a valid user class, NoData=0 should NOT be set
  CHECK( hasNoData == 0 );
  GDALClose( ds );
}

TEST_CASE(
  "Classification pipeline: unsupervised KMeans with dummy zero labels preserves all 1..k clusters without mapping cluster 1 to 0 (#411)",
  "[classify][pipeline][kmeans][unsupervised]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  // Train samples extracted from three distinct regions, but with dummy 0 labels (unsupervised KMeans operator)
  makeTraining( X, y, { 0, 0, 0 } );

  const QString outPath = tmp.path() + "/out_kmeans_unsupervised.tif";
  RsClassificationPipeline::Config cfg = baseConfig( srcPath, outPath );
  cfg.backend.reset( new RsClassifierKMeans( 3 ) );
  cfg.methodName = QStringLiteral( "kmeans" );
  cfg.trainX = X;
  cfg.trainY = y; // all zeros
  cfg.classColors.clear();
  for ( int id = 1; id <= 3; ++id )
    cfg.classColors[id] = rsSynthesizedClassColor( id );

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( res.ok );

  GDALDataset *ds = static_cast<GDALDataset *>(
    GDALOpen( outPath.toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( ds != nullptr );

  // Check that all 3 cluster IDs (1, 2, 3) are present in the output, and none were wiped to 0
  QSet<int> observedClasses;
  for ( int r = 0; r < 32; ++r )
  {
    for ( int c = 0; c < 32; ++c )
    {
      observedClasses.insert( readPixel( ds, c, r ) );
    }
  }
  GDALClose( ds );

  // Output must contain clusters 1, 2, 3 and NOT have cluster 1 mapped to 0
  CHECK( observedClasses.contains( 1 ) );
  CHECK( observedClasses.contains( 2 ) );
  CHECK( observedClasses.contains( 3 ) );
  CHECK_FALSE( observedClasses.contains( 0 ) );
}

TEST_CASE(
  "Cross-validation: kFold supports small sample count per class and KMeans cluster remap (#413)",
  "[classify][cv][kmeans]" )
{
  cv::Mat X( 15, 3, CV_32F );
  cv::Mat y( 15, 1, CV_32S );

  // 6, 6 and 3 samples for 3 classes (total 15 samples), testing 5-fold CV:
  // the 3-sample class is below k and therefore train-only (header contract),
  // while the two larger classes still supply every fold's test half.
  const int perClass[3] = { 6, 6, 3 };
  const float region[3][3] = { { 200.0f, 20.0f, 20.0f },
                               { 20.0f, 200.0f, 20.0f },
                               { 20.0f, 20.0f, 200.0f } };
  int row = 0;
  for ( int ci = 0; ci < 3; ++ci )
  {
    for ( int i = 0; i < perClass[ci]; ++i, ++row )
    {
      X.at<float>( row, 0 ) = region[ci][0];
      X.at<float>( row, 1 ) = region[ci][1];
      X.at<float>( row, 2 ) = region[ci][2];
      y.at<int>( row, 0 ) = 10 * ( ci + 1 );
    }
  }

  // 1. NormalBayes with small samples (< k=5) succeeds without "All folds failed"
  auto nbFactory = []() -> std::unique_ptr<RsClassifierBackend> {
    return std::make_unique<RsClassifierNormalBayes>();
  };
  const RsCrossValidation::Result resNb = RsCrossValidation::kFold( X, y, nbFactory, 5, false );
  REQUIRE( resNb.errorMessage.isEmpty() );
  CHECK( resNb.foldAccuracies.size() > 0 );
  CHECK( resNb.meanAccuracy > 0.8 );

  // 2. KMeans with Hungarian remap evaluates meaningful accuracy instead of 0%
  auto kmFactory = []() -> std::unique_ptr<RsClassifierBackend> {
    return std::make_unique<RsClassifierKMeans>( 3 );
  };
  const RsCrossValidation::Result resKm = RsCrossValidation::kFold( X, y, kmFactory, 3, false );
  REQUIRE( resKm.errorMessage.isEmpty() );
  CHECK( resKm.foldAccuracies.size() > 0 );
  CHECK( resKm.meanAccuracy > 0.8 );
}

// ---------------------------------------------------------------------------
// Publication integrity (#1052 / #1056): fail-closed finalize + overflow-safe
// pixel accounting.
// ---------------------------------------------------------------------------

TEST_CASE(
  "Classification pipeline: probability raster finalize failure fails the run",
  "[classify][pipeline][fail-closed]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  // The probability output path is a DIRECTORY: the temp GTiff next to it
  // creates fine, but the final rename onto the directory can never
  // succeed — exactly the false-success window #1052 reported.
  const QString probTarget = tmp.path() + "/prob";
  REQUIRE( QDir( tmp.path() ).mkpath( QStringLiteral( "prob" ) ) );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.probabilityOutput = probTarget;

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::OutputCreateFailed );
  REQUIRE( res.errorMessage.contains( QStringLiteral( "probability" ) ) );

  // The label raster was renamed before the probability failure — the run
  // must not leave it published either (a failed run publishes nothing).
  REQUIRE( !QFile::exists( tmp.path() + "/out.tif" ) );
  // No temp probability artifact is left behind.
  const QStringList leftovers = QDir( tmp.path() )
                                  .entryList( QStringList{ QStringLiteral( "prob.tmp~*" ) },
                                              QDir::Files );
  REQUIRE( leftovers.isEmpty() );
}

TEST_CASE(
  "Classification pipeline: uncertainty raster finalize failure fails the run",
  "[classify][pipeline][fail-closed]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  const QString uncTarget = tmp.path() + "/unc";
  REQUIRE( QDir( tmp.path() ).mkpath( QStringLiteral( "unc" ) ) );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.uncertaintyOutput = uncTarget;

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::OutputCreateFailed );
  REQUIRE( res.errorMessage.contains( QStringLiteral( "uncertainty" ) ) );

  // Label (and probability, when requested) outputs published before the
  // uncertainty failure are removed: a failed run publishes nothing.
  REQUIRE( !QFile::exists( tmp.path() + "/out.tif" ) );
  const QStringList leftovers = QDir( tmp.path() )
                                  .entryList( QStringList{ QStringLiteral( "unc.tmp~*" ) },
                                              QDir::Files );
  REQUIRE( leftovers.isEmpty() );
}

TEST_CASE(
  "Classification pipeline: windows beyond the int pixel range are rejected up front",
  "[classify][pipeline][overflow]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  // 46341 × 46341 > INT_MAX pixels (~2.15e9) — the smallest square that
  // overflows 32-bit pixel counts (#1056). The GeoTIFF is sparse: nothing
  // below the header is ever materialized, so the test stays fast and small.
  GDALAllRegister();
  GDALDriver *drv = GetGDALDriverManager()->GetDriverByName( "GTiff" );
  REQUIRE( drv != nullptr );
  const int kBig = 46341;
  const QString srcPath = tmp.path() + "/huge.tif";
  {
    GDALDataset *ds = drv->Create( srcPath.toUtf8().constData(), kBig, kBig, 3, GDT_Byte, nullptr );
    REQUIRE( ds != nullptr );
    double gt[6] = { 0, 1, 0, static_cast<double>( kBig ), 0, -1 };
    ds->SetGeoTransform( gt );
    GDALClose( ds );
  }

  cv::Mat X, y;
  makeTraining( X, y );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;
  cfg.probabilityOutput = tmp.path() + "/prob.tif";

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  INFO( res.errorMessage.toStdString() );
  REQUIRE( !res.ok );
  REQUIRE( res.error == RsClassificationPipelineResult::Error::RasterTooLarge );
  // Rejected before any output stage: neither the label nor the probability
  // output (or their temps) exists.
  REQUIRE( !QFile::exists( tmp.path() + "/out.tif" ) );
  REQUIRE( !QFile::exists( tmp.path() + "/prob.tif" ) );
  REQUIRE( QDir( tmp.path() ).entryList( QStringList{ QStringLiteral( "*.tmp~*" ) }, QDir::Files ).isEmpty() );
}

TEST_CASE(
  "Classification pipeline: totalPixels is 64-bit and exact",
  "[classify][pipeline][overflow]" )
{
  // Contract lock for #1056: the published count must be a 64-bit field so
  // no future refactor silently reintroduces the int product.
  static_assert( std::is_same<decltype( RsClassificationPipelineResult().totalPixels ), qint64>::value,
                 "RsClassificationPipelineResult::totalPixels must stay 64-bit" );

  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  const QString srcPath = tmp.path() + "/src.tif";
  createThreeRegionRaster( srcPath, 32, 32 );

  cv::Mat X, y;
  makeTraining( X, y );

  RsClassificationPipeline::Config cfg = baseConfig( srcPath, tmp.path() + "/out.tif" );
  cfg.backend.reset( new RsClassifierNormalBayes );
  cfg.trainX = X;
  cfg.trainY = y;

  const RsClassificationPipelineResult res = RsClassificationPipeline::run( std::move( cfg ) );
  REQUIRE( res.ok );
  REQUIRE( res.totalPixels == 32 * 32 );
}
