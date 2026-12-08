// tests/test_analysis_swarm_w4_14.cpp — regression tests for cluster W4-14
// (analysis: classification / georeferencing / segmentation).
//
// One TEST_CASE per fixed finding; the finding id is the trailing tag so the
// ledger and the case stay attached. Registration model: test_analysis_swarm_w1_07.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include <QJsonArray>
#include <QMap>
#include <QString>
#include <QVector>

#include <memory>
#include <vector>

#include <opencv2/core.hpp>

#include "analysis/classification/rs_class_order.h"
#include "analysis/classification/rs_classifier_backend.h"
#include "analysis/classification/rs_spatial_cross_validation.h"
#include "analysis/segmentation/rs_multires_segmenter.h"

#ifdef SICNU_HAS_OPENCV
#include "analysis/classification/rs_classifier_backend_factory.h"
#include "analysis/classification/rs_classifier_normalbayes.h"
#include "analysis/segmentation/rs_object_classify.h"
#endif

TEST_CASE( "class order: a partially invalid JSON array clears the output, no partial prefix [F-S-analysis-02-01]",
           "[analysis][w4-14][classification]" )
{
  // Mixed-validity array: elements before the first bad one must NOT survive
  // as a partial prefix — the pipeline gates validity on isEmpty(), so a
  // prefix would be misread as a complete (wrong) class order.
  QJsonArray arr;
  arr.append( 3.0 );
  arr.append( 1.0 );
  arr.append( QStringLiteral( "bad" ) );
  arr.append( 2.0 );

  QVector<int> classIds = { 99, 98 }; // pre-filled: must not survive either
  const bool ok = RsClassOrder::fromJsonArray( arr, classIds );
  REQUIRE( !ok );
  REQUIRE( classIds.isEmpty() );

  // Non-integral doubles are rejected the same way.
  QJsonArray frac;
  frac.append( 1.5 );
  QVector<int> ids2;
  REQUIRE( !RsClassOrder::fromJsonArray( frac, ids2 ) );
  REQUIRE( ids2.isEmpty() );

  // Positive control: a valid integral array parses completely.
  QJsonArray good;
  good.append( 1.0 );
  good.append( 2.0 );
  good.append( 3.0 );
  QVector<int> ids3;
  REQUIRE( RsClassOrder::fromJsonArray( good, ids3 ) );
  REQUIRE( ids3 == QVector<int>( { 1, 2, 3 } ) );
}

TEST_CASE( "multires params: explicit colorWeight drives the effective shape weight [F-S-analysis-06-05]",
           "[analysis][w4-14][segmentation]" )
{
  // Untouched defaults: the legacy shape weight resolution is unchanged.
  RsMultiresParams def;
  REQUIRE( def.effectiveShapeWeight() == Catch::Approx( 0.2 ) );

  // An explicitly changed shapeWeight wins, exactly as before the fix.
  RsMultiresParams shaped;
  shaped.shapeWeight = 0.5;
  REQUIRE( shaped.effectiveShapeWeight() == Catch::Approx( 0.5 ) );

  // THE regression: colorWeight deviating from its default while shapeWeight
  // does not — before the fix this still resolved 0.2, silently ignoring the
  // caller. Now wShape = 1 - colorWeight.
  RsMultiresParams colored;
  colored.colorWeight = 0.9;
  REQUIRE( colored.effectiveShapeWeight() == Catch::Approx( 0.1 ) );

  // Both deviating: documented precedence gives it to shapeWeight.
  RsMultiresParams both;
  both.shapeWeight = 0.4;
  both.colorWeight = 0.9;
  REQUIRE( both.effectiveShapeWeight() == Catch::Approx( 0.4 ) );
}

#ifdef SICNU_HAS_OPENCV

TEST_CASE( "backend factory: substring lookalikes do not resolve to random forest [R1-analysis-P3-05]",
           "[analysis][w4-14][classification]" )
{
  // "rf" is the canonical operator token; names merely CONTAINING it must
  // not resolve — before the fix "mrf"/"crf" substring-matched RandomForest.
  REQUIRE( RsClassifierBackendFactory::create( QStringLiteral( "rf" ) ) != nullptr );
  for ( const char *lookalike : { "mrf", "crf", "surf" } )
  {
    const auto backend = RsClassifierBackendFactory::create( QString::fromLatin1( lookalike ) );
    REQUIRE( backend != nullptr );
    CHECK( backend->name() != QStringLiteral( "RandomForest (随机森林)" ) );
  }
}

TEST_CASE( "spatial CV audit: unaudited runs are never reported spatially clean [F-S-analysis-04-08]",
           "[analysis][w4-14][classification]" )
{
  // Two well-separated clusters, two classes.
  cv::Mat X( 8, 2, CV_32F );
  cv::Mat y( 8, 1, CV_32S );
  for ( int i = 0; i < 4; ++i )
  {
    X.at<float>( i, 0 ) = 0.0f + 0.01f * static_cast<float>( i );
    X.at<float>( i, 1 ) = 0.0f;
    y.at<int>( i, 0 ) = 1;
    X.at<float>( 4 + i, 0 ) = 10.0f + 0.01f * static_cast<float>( i );
    X.at<float>( 4 + i, 1 ) = 10.0f;
    y.at<int>( 4 + i, 0 ) = 2;
  }
  std::vector<double> coords;
  std::vector<int> groups;
  for ( int i = 0; i < 4; ++i )
  {
    coords.push_back( 0.0 + 0.5 * i );
    coords.push_back( 0.0 );
    groups.push_back( 1 );
  }
  for ( int i = 0; i < 4; ++i )
  {
    coords.push_back( 100.0 + 0.5 * i );
    coords.push_back( 100.0 );
    groups.push_back( 2 );
  }

  const auto folds = RsSpatialCrossValidation::randomFolds( y, 2, 42u );
  auto factory = []() -> std::unique_ptr<RsClassifierBackend> {
    return std::make_unique<RsClassifierNormalBayes>();
  };

  // THE regression: neither coords nor groupIds supplied — nothing was
  // measured, yet before the fix spatiallyClean() vacuously returned true.
  const auto unaudited = RsSpatialCrossValidation::evaluate(
    X, y, {}, {}, folds, factory );
  REQUIRE( unaudited.ok() );
  REQUIRE( !unaudited.audit.audited );
  REQUIRE( !unaudited.audit.spatiallyClean() );

  // Positive control: supplying the dimensions marks the run audited.
  const auto audited = RsSpatialCrossValidation::evaluate(
    X, y, coords, groups, folds, factory );
  REQUIRE( audited.ok() );
  REQUIRE( audited.audit.audited );

  // Size-mismatched (but non-empty) audit inputs are a typed failure now,
  // not a silent vacuous audit.
  std::vector<double> shortCoords = { 0.0, 0.0 };
  const auto mismatched = RsSpatialCrossValidation::evaluate(
    X, y, shortCoords, {}, folds, factory );
  REQUIRE( !mismatched.ok() );
}

namespace
{
/// needsLabelRemap backend whose re-prediction yields nothing usable:
/// fit succeeds, but predict always returns an empty matrix, so the
/// Hungarian remap can never be built.
class FailingRemapBackend : public RsClassifierBackend
{
  public:
    bool fit( const cv::Mat &, const cv::Mat & ) override
    {
      mFitted = true;
      return true;
    }
    cv::Mat predict( const cv::Mat & ) const override { return cv::Mat(); }
    bool isFitted() const override { return mFitted; }
    bool needsLabelRemap() const override { return true; }
    QString name() const override { return QStringLiteral( "failing-remap" ); }

  private:
    bool mFitted = false;
};
} // namespace

TEST_CASE( "object classify: kmeans remap failure is a hard typed error, not raw cluster ids [F-S-analysis-06-03]",
           "[analysis][w4-14][segmentation]" )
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

  FailingRemapBackend backend;
  const RsObjectClassifyResult r =
    RsObjectClassify::classify( X, ids, train, backend, /*enableScaling=*/false );
  // Before the fix the swallowed remap failure fell through and raw cluster
  // ids were emitted with ok=true.
  REQUIRE( !r.ok );
  REQUIRE( r.errorMessage.contains( QStringLiteral( "remap" ) ) );
}

#endif // SICNU_HAS_OPENCV
