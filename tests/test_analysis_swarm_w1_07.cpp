// tests/test_analysis_swarm_w1_07.cpp — regression tests for cluster W1-07
// (analysis: classification / georeferencing / segmentation).
//
// One TEST_CASE per fixed finding; the finding id is the trailing tag so the
// ledger and the case stay attached.
#include <catch2/catch_test_macros.hpp>

#include <QByteArray>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QSet>
#include <QTemporaryDir>
#include <QVector>

#include <cmath>
#include <limits>
#include <memory>
#include <vector>

#include <gdal.h>
#include <gdal_priv.h>

#include <opencv2/core.hpp>
#include <cstring>

#include "analysis/classification/rs_classifier_backend.h"
#include "analysis/classification/rs_cross_validation.h"
#include "analysis/classification/rs_pixel_ignore_options.h"
#include "analysis/classification/rs_post_process.h"
#include "analysis/segmentation/rs_class_raster.h"
#include "analysis/segmentation/rs_segment_map.h"

#include "qgsgcptransformer.h"
#include "qgsrpcgcptransformer.h"

#include "warper_test_helpers.h"

#ifdef SICNU_HAS_OPENCV
#include "analysis/classification/rs_classifier_labels_sidecar.h"
#include "analysis/classification/rs_classifier_mlp.h"
#include "analysis/classification/rs_classifier_svm.h"
#include "analysis/segmentation/rs_object_classify.h"
#endif

namespace
{

#ifdef SICNU_HAS_OPENCV
/// Minimal backend that records what each fold trained on and how many test
/// rows it saw, optionally refusing fit() for one instance. Used to observe
/// the cross-validation split contract through the public entry point.
class SwarmRecordingBackend : public RsClassifierBackend
{
  public:
    struct Log
    {
      QVector<QSet<int>> trainLabels;
      QVector<int> testRows;
    };

    SwarmRecordingBackend( Log *log, int instanceIndex, int failingInstance )
      : mLog( log ), mInstanceIndex( instanceIndex ), mFailingInstance( failingInstance )
    {}

    bool fit( const cv::Mat &, const cv::Mat &y ) override
    {
      QSet<int> labels;
      for ( int i = 0; i < y.rows; ++i )
        labels.insert( y.at<int>( i, 0 ) );
      mLog->trainLabels.append( labels );
      return mInstanceIndex != mFailingInstance;
    }

    cv::Mat predict( const cv::Mat &X ) const override
    {
      mLog->testRows.append( X.rows );
      return cv::Mat( X.rows, 1, CV_32S, cv::Scalar( 1 ) );
    }

    QString name() const override { return QStringLiteral( "swarm-recording" ); }

  private:
    Log *mLog = nullptr;
    int mInstanceIndex = 0;
    int mFailingInstance = -1;
};
#endif

} // namespace

#ifdef SICNU_HAS_OPENCV
TEST_CASE( "MLP: a labels sidecar shorter than the network output is refused [F-S-analysis-03-03]",
           "[analysis][w1-07][mlp]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString modelPath = tmp.path() + QStringLiteral( "/mlp.yml" );

  RsMlpBackend trained;
  cv::Mat X( 40, 2, CV_32F );
  cv::Mat y( 40, 1, CV_32S );
  for ( int i = 0; i < 20; ++i )
  {
    X.at<float>( i, 0 ) = 0.1f;
    X.at<float>( i, 1 ) = 0.1f;
    y.at<int>( i, 0 ) = 1;
  }
  for ( int i = 20; i < 40; ++i )
  {
    X.at<float>( i, 0 ) = 0.9f;
    X.at<float>( i, 1 ) = 0.9f;
    y.at<int>( i, 0 ) = 2;
  }

  if ( !trained.fit( X, y ) )
  {
    // Known OpenCV 5.0.0 ANN_MLP all-NaN model: fit() refuses. Nothing to save,
    // but the refusal itself must hold the backend's contract: unfitted after
    // a refused fit (TE-02-F02 — never a bare SUCCEED).
    CHECK_FALSE( trained.isFitted() );
    SKIP( "fit() refused the model and backend is reported unfitted" );
    return;
  }
  REQUIRE( trained.save( modelPath ) );

  // Replace the sidecar with a single id while the network has two outputs:
  // a stale/hand-paired sidecar. predict() would index column 1 past its end.
  QFile sidecar( sicnu::classification::labels_sidecar::sidecarPath( modelPath ) );
  REQUIRE( sidecar.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  const QByteArray shorter( "[1]" );
  REQUIRE( sidecar.write( shorter ) == shorter.size() );
  sidecar.close();

  RsMlpBackend reloaded;
  REQUIRE_FALSE( reloaded.load( modelPath ) );
  REQUIRE_FALSE( reloaded.isFitted() );
}
#endif

TEST_CASE( "CrossValidation: classes with fewer than k samples stay in every train fold [F-S-analysis-03-01]",
           "[analysis][w1-07][cv]" )
{
#ifdef SICNU_HAS_OPENCV
  // 10 samples of class 1, 3 samples of class 2, k = 5: class 2 is below the
  // fold count, so its samples may never supply a test fold.
  cv::Mat X( 13, 2, CV_32F );
  cv::Mat y( 13, 1, CV_32S );
  for ( int i = 0; i < 10; ++i )
  {
    X.at<float>( i, 0 ) = static_cast<float>( i );
    X.at<float>( i, 1 ) = 0.0f;
    y.at<int>( i, 0 ) = 1;
  }
  for ( int i = 10; i < 13; ++i )
  {
    X.at<float>( i, 0 ) = static_cast<float>( i );
    X.at<float>( i, 1 ) = 10.0f;
    y.at<int>( i, 0 ) = 2;
  }

  SwarmRecordingBackend::Log log;
  int instance = 0;
  auto factory = [&log, &instance]() -> std::unique_ptr<RsClassifierBackend> {
    return std::make_unique<SwarmRecordingBackend>( &log, instance++, -1 );
  };
  const auto r = RsCrossValidation::kFold( X, y, factory, 5, /*scaleFeatures=*/false );
  REQUIRE( r.ok() );
  REQUIRE( log.trainLabels.size() == 5 );

  int testRows = 0;
  for ( const QSet<int> &labels : log.trainLabels )
  {
    // Every fold trains on both classes; the rare class never leaves train.
    CHECK( labels.contains( 1 ) );
    CHECK( labels.contains( 2 ) );
  }
  for ( int n : log.testRows )
    testRows += n;
  // Only the 10 class-1 samples rotate into the test halves (2 per fold).
  CHECK( testRows == 10 );
#else
  SKIP( "OpenCV backend stack unavailable" );
#endif
}

TEST_CASE( "CrossValidation: a fold whose backend fails is reported instead of silently dropped [F-S-analysis-03-02]",
           "[analysis][w1-07][cv]" )
{
#ifdef SICNU_HAS_OPENCV
  cv::Mat X( 20, 2, CV_32F );
  cv::Mat y( 20, 1, CV_32S );
  for ( int i = 0; i < 20; ++i )
  {
    X.at<float>( i, 0 ) = static_cast<float>( i );
    X.at<float>( i, 1 ) = ( i % 2 == 0 ) ? 0.0f : 10.0f;
    y.at<int>( i, 0 ) = 1 + ( i % 2 );
  }

  // The second fold's backend (instance index 1) refuses to train.
  SwarmRecordingBackend::Log log;
  int instance = 0;
  auto factory = [&log, &instance]() -> std::unique_ptr<RsClassifierBackend> {
    return std::make_unique<SwarmRecordingBackend>( &log, instance++, 1 );
  };
  const auto r = RsCrossValidation::kFold( X, y, factory, 5, /*scaleFeatures=*/false );

  // Partial results must not masquerade as a successful 5-fold run.
  REQUIRE_FALSE( r.ok() );
  CHECK( r.errorMessage.contains( QStringLiteral( "Fold 2" ) ) );
#else
  SKIP( "OpenCV backend stack unavailable" );
#endif
}

TEST_CASE( "rsCollectBandNodata: a sentinel beyond float range is not recorded (no match-all inf) [F-S-analysis-03-04]",
           "[analysis][w1-07][ignore]" )
{
  GDALAllRegister();
  GDALDriverH mem = GDALGetDriverByName( "MEM" );
  REQUIRE( mem != nullptr );
  GDALDataset *ds = static_cast<GDALDataset *>(
    GDALCreate( mem, "", 2, 2, 1, GDT_Byte, nullptr ) );
  REQUIRE( ds != nullptr );

  RsPixelIgnoreOptions opt;
  std::vector<bool> hasNodata;
  std::vector<float> nodata;

  // A double sentinel above FLT_MAX used to narrow to +Inf; nearlyEqual then
  // matched every finite value (|v - Inf| <= Inf), voiding the whole raster.
  GDALSetRasterNoDataValue( ds->GetRasterBand( 1 ), 1e300 );
  rsCollectBandNodata( ds, { 1 }, opt, hasNodata, nodata );
  REQUIRE( hasNodata.size() == 1 );
  CHECK_FALSE( hasNodata[0] );
  CHECK_FALSE( opt.isIgnoreScalar( 42.0, hasNodata[0], nodata[0] ) );

  // An ordinary, float-representable sentinel is still honoured.
  GDALSetRasterNoDataValue( ds->GetRasterBand( 1 ), -9999.0 );
  rsCollectBandNodata( ds, { 1 }, opt, hasNodata, nodata );
  REQUIRE( hasNodata.size() == 1 );
  CHECK( hasNodata[0] );
  CHECK( nodata[0] == -9999.0f );
  CHECK( opt.isIgnoreScalar( -9999.0, hasNodata[0], nodata[0] ) );

  GDALClose( ds );
}

TEST_CASE( "RsPostProcess: the declared NoData sentinel neither votes nor is rewritten [F-S-analysis-04-01]",
           "[analysis][w1-07][post]" )
{
  SECTION( "majorityFilter: 255 dominates the window but cannot win" )
  {
    cv::Mat src( 3, 3, CV_32S );
  { const int vals[] = { 255, 255, 255, 255, 2, 255, 255, 255, 255 };
    std::memcpy( src.data, vals, sizeof( vals ) ); }
    cv::Mat dst;
    REQUIRE( RsPostProcess::majorityFilter( src, dst, 3, nullptr, nullptr, 255.0 ) );
    CHECK( dst.at<int>( 1, 1 ) == 2 );
  }

  SECTION( "sieve: a small declared-NoData component survives" )
  {
    cv::Mat src( 3, 3, CV_32S );
  { const int vals[] = { 1, 1, 1, 1, 255, 1, 1, 1, 1 };
    std::memcpy( src.data, vals, sizeof( vals ) ); }
    cv::Mat dst;
    REQUIRE( RsPostProcess::sieve( src, dst, 2, 4, nullptr, nullptr, 255.0 ) );
    CHECK( dst.at<int>( 1, 1 ) == 255 );
  }
}

TEST_CASE( "RpcTransformer: a configured but missing DEM fails the fit [F-S-analysis-05-02]",
           "[analysis][w1-07][georef]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString src = makeSyntheticRpcRaster( tmp.path() );
  REQUIRE_FALSE( src.isEmpty() );

  // Baseline: the same RPC raster fits without a DEM.
  QgsRpcGcpTransformer noDem( src );
  REQUIRE( noDem.updateParametersFromGcps( {}, {}, false ) );
  REQUIRE( noDem.isValid() );

  // A configured DEM that does not exist must not be silently skipped: the
  // fit must fail instead of reporting a height-free model as success.
  QgsRpcGcpTransformer missingDem( src );
  missingDem.setDemPath( tmp.path() + QStringLiteral( "/missing_dem.tif" ) );
  REQUIRE_FALSE( missingDem.updateParametersFromGcps( {}, {}, false ) );
  REQUIRE_FALSE( missingDem.isValid() );
}

TEST_CASE( "RsClassRaster: paint fails when the reference raster cannot be opened [F-S-analysis-05-01]",
           "[analysis][w1-07][segmentation]" )
{
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );

  QVector<quint32> labels( 16, 1 );
  const RsSegmentMap map( labels, 4, 4 );
  QMap<quint32, int> classes;
  classes[1] = 1;
  const QString out = tmp.path() + QStringLiteral( "/paint.tif" );

  const RsClassRasterResult result = RsClassRaster::paint(
    map, classes, tmp.path() + QStringLiteral( "/missing_ref.tif" ), out );
  CHECK_FALSE( result.ok );
  CHECK( result.errorMessage.contains( QStringLiteral( "reference" ), Qt::CaseInsensitive ) );
  CHECK_FALSE( QFile::exists( out ) );
}

#ifdef SICNU_HAS_OPENCV
TEST_CASE( "RsObjectClassify: missing probabilities yield unknown uncertainty, not zero [F-S-analysis-06-01]",
           "[analysis][w1-07][segmentation]" )
{
  cv::Mat X( 4, 2, CV_32F );
  X.at<float>( 0, 0 ) = 0.0f;  X.at<float>( 0, 1 ) = 0.0f;
  X.at<float>( 1, 0 ) = 0.1f;  X.at<float>( 1, 1 ) = 0.1f;
  X.at<float>( 2, 0 ) = 10.0f; X.at<float>( 2, 1 ) = 10.0f;
  X.at<float>( 3, 0 ) = 10.1f; X.at<float>( 3, 1 ) = 9.9f;
  const QVector<quint32> ids = { 1, 2, 3, 4 };
  QMap<quint32, int> train;
  train[1] = 1;
  train[3] = 2;

  RsClassifierSvm backend; // no probability output
  const RsObjectClassifyResult r =
    RsObjectClassify::classify( X, ids, train, backend, /*enableScaling=*/true );
  REQUIRE( r.ok );
  // Entropy 0.0 means "certain"; without probabilities the value is unknown.
  REQUIRE( r.segmentUncertainties.size() == 4 );
  for ( auto it = r.segmentUncertainties.constBegin();
        it != r.segmentUncertainties.constEnd(); ++it )
    CHECK( std::isnan( it.value() ) );
}
#endif

#ifdef SICNU_HAS_OPENCV
TEST_CASE( "labels sidecar: a stale model beside new labels fails closed (#2976)",
           "[analysis][w1-07][labels-sidecar][p3-2976]" )
{
  using namespace sicnu::classification::labels_sidecar;
  QTemporaryDir tmp;
  REQUIRE( tmp.isValid() );
  const QString modelPath = tmp.path() + QStringLiteral( "/model.yml" );

  const auto writeBytes = []( const QString &path, const QByteArray &bytes ) {
    QFile f( path );
    if ( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
      return false;
    return f.write( bytes ) == bytes.size();
  };

  QJsonArray labels;
  labels.append( QStringLiteral( "forest" ) );
  const QJsonDocument doc( labels );

  // Generation A commits cleanly: model bytes "gen-a", matching stamp hash.
  REQUIRE( writeModelAndPair( modelPath, doc, [&]( const QString &staged ) {
    return writeBytes( staged, QByteArrayLiteral( "gen-a" ) );
  } ) );
  QJsonArray out;
  REQUIRE( loadArray( modelPath, out ) == LoadStatus::Ok );
  QByteArray genAStamp;
  {
    QFile stampFile( modelPath + QStringLiteral( ".labels.required" ) );
    REQUIRE( stampFile.open( QIODevice::ReadOnly ) );
    genAStamp = stampFile.readAll();
  }

  // Simulate the crash window: generation B's labels+stamp published, but
  // the model rename never happened — the model file still holds gen-a
  // bytes while the stamp binds to gen-b. Publish order is side→stamp→model,
  // so reproduce it by hand: overwrite sidecar+stamp with gen-b bindings
  // while the model stays at gen-a.
  REQUIRE( writeModelAndPair( tmp.path() + QStringLiteral( "/decoy.yml" ), doc,
                              [&]( const QString &staged ) {
                                return writeBytes( staged, QByteArrayLiteral( "gen-b" ) );
                              } ) );
  REQUIRE( QFile::copy( tmp.path() + QStringLiteral( "/decoy.yml.labels.json" ),
                        tmp.path() + QStringLiteral( "/b-side" ) ) );
  REQUIRE( QFile::copy( tmp.path() + QStringLiteral( "/decoy.yml.labels.required" ),
                        tmp.path() + QStringLiteral( "/b-stamp" ) ) );
  QFile::remove( modelPath + QStringLiteral( ".labels.json" ) );
  QFile::remove( modelPath + QStringLiteral( ".labels.required" ) );
  REQUIRE( QFile::rename( tmp.path() + QStringLiteral( "/b-side" ),
                          modelPath + QStringLiteral( ".labels.json" ) ) );
  REQUIRE( QFile::rename( tmp.path() + QStringLiteral( "/b-stamp" ),
                          modelPath + QStringLiteral( ".labels.required" ) ) );

  // The generation mismatch must fail closed — before #2976 the mismatched
  // labels loaded silently against the stale model.
  out = QJsonArray();
  CHECK( loadArray( modelPath, out ) == LoadStatus::Failed );

  // The earlier crash window is subtler: the labels rename has landed but
  // the stamp rename has not, so the old stamp still matches the old model
  // while the labels are already gen-b. The uncommitted publish journal is
  // the only generation evidence in that window and must fail the load.
  REQUIRE( writeBytes( modelPath + QStringLiteral( ".labels.required" ), genAStamp ) );
  REQUIRE( writeBytes( modelPath + QStringLiteral( ".publish-journal" ),
                       QByteArrayLiteral( "{\"version\":1}" ) ) );
  out = QJsonArray();
  CHECK( loadArray( modelPath, out ) == LoadStatus::Failed );
  REQUIRE( QFile::remove( modelPath + QStringLiteral( ".publish-journal" ) ) );

  // Control: a consistent pair still loads.
  REQUIRE( writeModelAndPair( modelPath, doc, [&]( const QString &staged ) {
    return writeBytes( staged, QByteArrayLiteral( "gen-c" ) );
  } ) );
  out = QJsonArray();
  CHECK( loadArray( modelPath, out ) == LoadStatus::Ok );
  REQUIRE( out.size() == 1 );
}
#endif
