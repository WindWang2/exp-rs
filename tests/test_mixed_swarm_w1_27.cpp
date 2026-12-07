/***************************************************************************
  tests/test_mixed_swarm_w1_27.cpp — Cluster W1-27 regression cases.

  Covers runtime-plane and planner honesty:
    * classifyScene packs the HWC scene into the 4-D NCHW contract and
      reduces a 4-D head without ambiguous ptr(n,c) indexing;
    * an all-NoData scene refuses classification instead of publishing a
      confident label from zero evidence;
    * feather blending + mask_threshold refuses (per-tile binary masks would
      be averaged into fractional probabilities);
    * mean_std normalization refuses a non-positive declared std;
    * the multi-feed lane refuses a per-input pad that differs from the
      global pad, a quality mask on a shifted geotransform, and a temporal
      frame whose dtype differs from the feed contract;
    * the planner's alignment step feeds calibration (no orphaned stage) and
      a calibrated-domain analysis consumes calibrated output only;
    * goal quantity breaks candidate ties inside one cost class.
 ***************************************************************************/

#include "support/r4_operator_fixtures.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <contracts/scientific_contract.h>
#include <operators/framework/model_catalog.h>
#include <operators/framework/rs_operator_context.h>
#include <operators/framework/rs_operator_error.h>
#include <operators/runtime/model_runtime.h>
#include <operators/runtime/tile_inference_engine.h>
#include <planner/planner_core.h>

#include <gdal.h>
#include <gdal_priv.h>

#include <QTemporaryDir>

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace r4fixtures;
using namespace sicnu::operators;
using namespace sicnu::operators::runtime;

namespace
{

// ---------------------------------------------------------------------------
// Engine fixtures
// ---------------------------------------------------------------------------

/// Two-class segmentation fake: class 0 = 1-v, class 1 = v from the first
/// fed channel. Also answers inferNamed so the multi-input lane can run.
class TwoClassRuntime final : public IModelRuntime
{
  public:
    std::string framework() const override { return "w1-27-fake"; }
    std::string backendName() const override { return "w1_27"; }
    std::string deviceName() const override { return "cpu"; }
    std::string artifactPath() const override { return "w1-27-weights"; }
    bool supportsMultiInput() const override { return true; }

    cv::Mat infer( const cv::Mat &nchw ) override
    {
      const int B = nchw.size[0];
      const int H = nchw.size[2];
      const int W = nchw.size[3];
      int dims[4] = { B, 2, H, W };
      cv::Mat out( 4, dims, CV_32F );
      for ( int b = 0; b < B; ++b )
        for ( int y = 0; y < H; ++y )
          for ( int x = 0; x < W; ++x )
          {
            const float v = nchw.ptr<float>( b, 0 )[y * W + x];
            out.ptr<float>( b, 0 )[y * W + x] = 1.0f - v;
            out.ptr<float>( b, 1 )[y * W + x] = v;
          }
      return out;
    }

    std::vector<NamedTensor> inferNamed( const std::vector<NamedTensor> &inputs,
                                         const std::vector<std::string> & ) override
    {
      return { NamedTensor{ std::string(),
                            TensorBlob::fromMat( infer( inputs.front().second.toMat() ) ) } };
    }
};

/// Scene-classification fake: records the fed tensor and returns constant
/// class planes 0.2 / 0.5 / 0.3.
class SceneCaptureRuntime final : public IModelRuntime
{
  public:
    cv::Mat captured;

    std::string framework() const override { return "w1-27-scene"; }
    std::string backendName() const override { return "w1_27_scene"; }
    std::string deviceName() const override { return "cpu"; }
    std::string artifactPath() const override { return "w1-27-scene-weights"; }

    cv::Mat infer( const cv::Mat &blob ) override
    {
      captured = blob.clone();
      const int H = blob.size[2];
      const int W = blob.size[3];
      int dims[4] = { 1, 3, H, W };
      cv::Mat out( 4, dims, CV_32F );
      const float values[3] = { 0.2f, 0.5f, 0.3f };
      for ( int c = 0; c < 3; ++c )
        std::fill_n( out.ptr<float>( 0, c ), static_cast<std::size_t>( H ) * W, values[c] );
      return out;
    }
};

ModelInfo twoClassModel()
{
  ModelInfo model;
  model.name = "w1-27-rt";
  model.framework = "w1-27-fake";
  model.task = "segmentation";
  model.tiling.tileSize = 16;
  model.output.classes = { "background", "foreground" };
  return model;
}

ModelInfo sceneModel()
{
  ModelInfo model;
  model.name = "w1-27-scene";
  model.framework = "w1-27-scene";
  model.task = "scene_classification";
  model.tiling.tileSize = 16;
  model.output.classes = { "water", "land", "cloud" };
  return model;
}

QString writeUniform( const QTemporaryDir &dir, const QString &name, int w, int h,
                      int bands, float value, bool hasNoData = false,
                      double nodata = 0.0 )
{
  std::vector<std::vector<float>> values(
    static_cast<std::size_t>( bands ), std::vector<float>( static_cast<std::size_t>( w ) * h,
                                                           value ) );
  return writeFloatRaster( dir.filePath( name ), w, h, values, hasNoData, nodata );
}

/// Byte mask whose geotransform is shifted one cell east of the primary grid.
QString writeShiftedMask( const QTemporaryDir &dir, const QString &name, int w, int h )
{
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver != nullptr );
  GDALDatasetH ds =
    GDALCreate( driver, dir.filePath( name ).toUtf8().constData(), w, h, 1, GDT_Byte, nullptr );
  REQUIRE( ds != nullptr );
  double gt[6] = { 1.0, 1.0, 0.0, static_cast<double>( h ), 0.0, -1.0 };
  REQUIRE( GDALSetGeoTransform( ds, gt ) == CE_None );
  REQUIRE( GDALSetProjection( ds, wgs84Wkt() ) == CE_None );
  std::vector<uint8_t> mask( static_cast<std::size_t>( w ) * h, 1 );
  REQUIRE( GDALRasterIO( GDALGetRasterBand( ds, 1 ), GF_Write, 0, 0, w, h, mask.data(), w, h,
                         GDT_Byte, 0, 0 )
           == CE_None );
  GDALClose( ds );
  return dir.filePath( name );
}

// ---------------------------------------------------------------------------
// Planner fixtures (real operator ids so the linked contracts gate every fact)
// ---------------------------------------------------------------------------

class FakeProvider : public sicnu::planner::CapabilityProvider
{
  public:
    void add( const std::string &family, sicnu::planner::PlannerCapability capability )
    {
      capability.family = family;
      byFamily_[family].push_back( std::move( capability ) );
    }

    std::vector<sicnu::planner::PlannerCapability>
    capabilitiesForFamily( const std::string &family ) const override
    {
      auto it = byFamily_.find( family );
      return it == byFamily_.end() ? std::vector<sicnu::planner::PlannerCapability>{}
                                   : it->second;
    }

  private:
    std::map<std::string, std::vector<sicnu::planner::PlannerCapability>> byFamily_;
};

sicnu::planner::PlannerCapability capability( const std::string &operatorId,
                                              const std::string &costClass,
                                              const std::string &inputDomain,
                                              const std::string &outputDomain )
{
  sicnu::planner::PlannerCapability capability;
  capability.operatorId = operatorId;
  capability.costClass = costClass;
  capability.inputDomain = inputDomain;
  capability.outputDomain = outputDomain;
  return capability;
}

sicnu::planner::ScientificGoal changeGoal()
{
  sicnu::planner::ScientificGoal goal;
  goal.goalId = "goal-w1-27";
  goal.kind = "change";
  goal.subject = "water change";
  return goal;
}

sicnu::planner::PlannerAssetFacts asset( const std::string &ref, const std::string &crs,
                                         const std::string &domain )
{
  sicnu::planner::PlannerAssetFacts facts;
  facts.ref = ref;
  facts.kind = "raster";
  facts.modality = "optical";
  facts.numericDomain = domain;
  facts.crs = crs;
  facts.resolutionM = 10.0;
  facts.dates = { "2024-01-10" };
  facts.state = "ready";
  facts.bandRoles = { "green", "nir" };
  return facts;
}

sicnu::planner::PlanningContext twoAssetContext( const std::string &crsB )
{
  sicnu::planner::PlanningContext context;
  context.assets = { asset( "asset-a", "EPSG:32648", "reflectance" ),
                     asset( "asset-b", crsB, "reflectance" ) };
  context.mode = sicnu::planner::ModePolicy{ "agent", "full", false };
  return context;
}

const sicnu::planner::PlannerStep *findStep( const sicnu::planner::ScientificPlan &plan,
                                             const std::string &family )
{
  for ( const auto &step : plan.steps )
    if ( step.family == family )
      return &step;
  return nullptr;
}

} // namespace

// ---------------------------------------------------------------------------
// classifyScene: NCHW contract + 4-D reduction
// ---------------------------------------------------------------------------

TEST_CASE( "classifyScene feeds 4-D NCHW and reduces the 4-D head",
           "[mixed][w1_27][scene]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input =
    writeFloatRaster( dir.filePath( QStringLiteral( "scene.tif" ) ), 8, 8,
                      { std::vector<float>( 64, 1.0f ), std::vector<float>( 64, 2.0f ) },
                      false, 0.0 );

  auto runtime = std::make_shared<SceneCaptureRuntime>();
  TileInferenceEngine engine( sceneModel(), runtime );
  RSOperatorContext context;

  const SceneClassificationResult result =
    engine.classifyScene( input.toStdString(), {}, context );

  // The default backend contract is NCHW: the historical HWC 2-D Mat made
  // every provider refuse (or misread the batch axis).
  REQUIRE( runtime->captured.dims == 4 );
  REQUIRE( runtime->captured.size[0] == 1 );
  REQUIRE( runtime->captured.size[1] == 2 );
  REQUIRE( runtime->captured.size[2] == 8 );
  REQUIRE( runtime->captured.size[3] == 8 );
  CHECK( runtime->captured.ptr<float>( 0, 0 )[0] == 1.0f );
  CHECK( runtime->captured.ptr<float>( 0, 1 )[0] == 2.0f );

  REQUIRE( result.probabilities.size() == 3 );
  CHECK( result.probabilities[0] == Catch::Approx( 0.2 ) );
  CHECK( result.probabilities[1] == Catch::Approx( 0.5 ) );
  CHECK( result.probabilities[2] == Catch::Approx( 0.3 ) );
  CHECK( result.validSamples == 8u * 8u * 2u );
  CHECK( result.totalSamples == 8u * 8u * 2u );
}

TEST_CASE( "classifyScene refuses an all-NoData scene",
           "[mixed][w1_27][scene]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input =
    writeUniform( dir, QStringLiteral( "empty.tif" ), 8, 8, 1, -9999.0f, true, -9999.0 );

  auto runtime = std::make_shared<SceneCaptureRuntime>();
  TileInferenceEngine engine( sceneModel(), runtime );
  RSOperatorContext context;

  REQUIRE_THROWS_WITH( engine.classifyScene( input.toStdString(), {}, context ),
                       Catch::Matchers::ContainsSubstring( "no valid samples" ) );
  CHECK( runtime->captured.empty() ); // never forwarded
}

// ---------------------------------------------------------------------------
// run(): undefined postprocess combinations and normalization declarations
// ---------------------------------------------------------------------------

TEST_CASE( "single-input run records the feed fingerprint when requested",
           "[mixed][w1_27][provenance]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeUniform( dir, QStringLiteral( "in.tif" ), 8, 8, 1, 1.0f );

  ModelInfo model = twoClassModel();
  TileInferenceEngine engine( model, std::make_shared<TwoClassRuntime>() );
  RSOperatorContext context;

  TileInferenceRunOptions withFingerprint;
  const TileInferenceStats recorded = engine.run(
    input.toStdString(), {}, dir.filePath( QStringLiteral( "a.tif" ) ).toStdString(), context,
    withFingerprint );
  REQUIRE_FALSE( recorded.inputGrids.empty() );
  CHECK_FALSE( recorded.inputGrids[0].fingerprint.isNull() );

  TileInferenceRunOptions withoutFingerprint;
  withoutFingerprint.computeFeedFingerprints = false;
  const TileInferenceStats skipped = engine.run(
    input.toStdString(), {}, dir.filePath( QStringLiteral( "b.tif" ) ).toStdString(), context,
    withoutFingerprint );
  REQUIRE_FALSE( skipped.inputGrids.empty() );
  CHECK( skipped.inputGrids[0].fingerprint.isNull() );
}

TEST_CASE( "feather blending refuses mask_threshold",
           "[mixed][w1_27][feather]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeUniform( dir, QStringLiteral( "step.tif" ), 16, 16, 1, 0.5f );

  ModelInfo model = twoClassModel();
  model.tiling.halo = 4;
  model.tiling.blend = "feather";
  model.postprocess.maskThreshold = 0.5f;

  TileInferenceEngine engine( model, std::make_shared<TwoClassRuntime>() );
  RSOperatorContext context;
  TileInferenceRunOptions options;
  options.blend = TileBlend::Feather;

  REQUIRE_THROWS_WITH(
    engine.run( input.toStdString(), {},
                dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(), context, options ),
    Catch::Matchers::ContainsSubstring( "mask_threshold with feather blending is undefined" ) );
}

TEST_CASE( "mean_std refuses a non-positive declared std",
           "[mixed][w1_27][normalize]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeUniform( dir, QStringLiteral( "in.tif" ), 8, 8, 1, 1.0f );

  ModelInfo model = twoClassModel();
  model.preprocess.normalize = "mean_std";
  model.preprocess.mean = { 0.0 };
  model.preprocess.stdv = { 0.0 }; // declared normalization the engine cannot execute

  TileInferenceEngine engine( model, std::make_shared<TwoClassRuntime>() );
  RSOperatorContext context;

  REQUIRE_THROWS_WITH( engine.run( input.toStdString(), {},
                                   dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(),
                                   context ),
                       Catch::Matchers::ContainsSubstring( "preprocess.std must be finite and > 0" ) );
}

// ---------------------------------------------------------------------------
// runMultiInput: per-feed geometry and grid honesty
// ---------------------------------------------------------------------------

TEST_CASE( "multi-feed lane refuses a per-input pad different from the global pad",
           "[mixed][w1_27][multi]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeUniform( dir, QStringLiteral( "feed.tif" ), 8, 8, 1, 1.0f );

  ModelInfo model = twoClassModel();
  model.preprocess.pad = 0;
  ModelInputContract a;
  a.name = "A";
  ModelInputContract b;
  b.name = "B";
  b.preprocessDeclared = true;
  b.preprocess.pad = 2;
  model.inputs = { a, b };

  TileInferenceEngine engine( model, std::make_shared<TwoClassRuntime>() );
  RSOperatorContext context;
  const std::vector<NamedRasterFeed> feeds = {
    NamedRasterFeed{ "A", { input.toStdString() }, {}, {}, {}, {} },
    NamedRasterFeed{ "B", { input.toStdString() }, {}, {}, {}, {} },
  };

  REQUIRE_THROWS_WITH(
    engine.runMultiInput( feeds,
                          dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(), context ),
    Catch::Matchers::ContainsSubstring( "differs from the global pad" ) );
}

TEST_CASE( "quality mask with a shifted geotransform refuses",
           "[mixed][w1_27][multi]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input = writeUniform( dir, QStringLiteral( "feed.tif" ), 8, 8, 1, 1.0f );
  const QString mask = writeShiftedMask( dir, QStringLiteral( "mask.tif" ), 8, 8 );

  ModelInfo model = twoClassModel();
  ModelInputContract only;
  model.inputs = { only };

  TileInferenceEngine engine( model, std::make_shared<TwoClassRuntime>() );
  RSOperatorContext context;
  NamedRasterFeed feed;
  feed.paths = { input.toStdString() };
  feed.qualityMasks = { mask.toStdString() };

  REQUIRE_THROWS_WITH(
    engine.runMultiInput( { feed },
                          dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(), context ),
    Catch::Matchers::ContainsSubstring( "geotransform differs from the primary grid" ) );
}

TEST_CASE( "temporal frames with inconsistent NoData sentinels refuse",
           "[mixed][w1_27][multi]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString frame0 =
    writeUniform( dir, QStringLiteral( "s0.tif" ), 8, 8, 1, 1.0f, true, -9999.0 );
  const QString frame1 =
    writeUniform( dir, QStringLiteral( "s1.tif" ), 8, 8, 1, 1.0f, true, -32768.0 );

  ModelInfo model = twoClassModel();
  ModelInputContract sequence;
  sequence.dtype = "float32";
  sequence.temporalLength = 2;
  model.inputs = { sequence };

  TileInferenceEngine engine( model, std::make_shared<TwoClassRuntime>() );
  RSOperatorContext context;
  NamedRasterFeed feed;
  feed.paths = { frame0.toStdString(), frame1.toStdString() };

  REQUIRE_THROWS_WITH(
    engine.runMultiInput( { feed },
                          dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(), context ),
    Catch::Matchers::ContainsSubstring( "inconsistent NoData sentinel" ) );
}

TEST_CASE( "temporal frame with a different dtype refuses",
           "[mixed][w1_27][multi]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString frame0 = writeUniform( dir, QStringLiteral( "t0.tif" ), 8, 8, 1, 1.0f );
  std::vector<uint8_t> byteValues( 64, 7 );
  const QString frame1 =
    writeByteMask( dir.filePath( QStringLiteral( "t1.tif" ) ), 8, 8, byteValues );

  ModelInfo model = twoClassModel();
  ModelInputContract sequence;
  sequence.dtype = "float32";
  sequence.temporalLength = 2;
  model.inputs = { sequence };

  TileInferenceEngine engine( model, std::make_shared<TwoClassRuntime>() );
  RSOperatorContext context;
  NamedRasterFeed feed;
  feed.paths = { frame0.toStdString(), frame1.toStdString() };

  REQUIRE_THROWS_WITH(
    engine.runMultiInput( { feed },
                          dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(), context ),
    Catch::Matchers::ContainsSubstring( "temporal frame" ) );
}

// ---------------------------------------------------------------------------
// planner: alignment feeds calibration; calibrated analysis consumes it
// ---------------------------------------------------------------------------

TEST_CASE( "planner alignment output feeds calibration instead of dangling",
           "[mixed][w1_27][planner]" )
{
  sicnu::planner::ScientificGoal goal = changeGoal();
  sicnu::planner::PlanningContext context = twoAssetContext( "EPSG:32647" ); // grid mismatch
  FakeProvider provider;
  provider.add( "data_import", capability( "rs:mosaic", "low", "", "" ) );
  provider.add( "alignment", capability( "rs:align", "low", "", "" ) );
  provider.add( "calibration",
                capability( "rs:band_math", "medium", "reflectance", "features" ) );
  provider.add( "analysis", capability( "rs:change", "high", "features", "none" ) );
  provider.add( "publication", capability( "io:translate", "low", "", "" ) );

  const sicnu::planner::PlanningResult result =
    sicnu::planner::planScientificWork( goal, context, sicnu::planner::PlannerProviders{ &provider } );
  REQUIRE( result.candidates.size() == 1 );
  const sicnu::planner::ScientificPlan &plan = *result.primary();

  const sicnu::planner::PlannerStep *alignStep = findStep( plan, "alignment" );
  const sicnu::planner::PlannerStep *calibStep = findStep( plan, "calibration" );
  REQUIRE( alignStep != nullptr );
  REQUIRE( calibStep != nullptr );
  // The bridge must consume the ALIGNED scene (the alignment output used to
  // have no consumer while the plan still claimed feasible).
  REQUIRE( calibStep->inputs.size() == 1 );
  CHECK( calibStep->inputs[0].fromStepId == alignStep->stepId );
  CHECK( calibStep->inputs[0].assetRef.empty() );

  const sicnu::planner::PlannerStep *analyzeStep = findStep( plan, "analysis" );
  REQUIRE( analyzeStep != nullptr );
  bool consumesCalibration = false;
  bool consumesRawAsset = false;
  bool consumesAlignment = false;
  for ( const auto &input : analyzeStep->inputs )
  {
    if ( input.fromStepId == calibStep->stepId )
      consumesCalibration = true;
    if ( input.fromStepId == alignStep->stepId )
      consumesAlignment = true;
    if ( !input.assetRef.empty() )
      consumesRawAsset = true;
  }
  CHECK( consumesCalibration );
  // Every asset was bridged, so the analysis step must NOT also read the
  // aligned-but-uncalibrated stream (mixed domains in one input).
  CHECK_FALSE( consumesAlignment );
  CHECK_FALSE( consumesRawAsset );
}

TEST_CASE( "planner keeps an aligned direct asset on the alignment output",
           "[mixed][w1_27][planner]" )
{
  sicnu::planner::ScientificGoal goal = changeGoal();
  sicnu::planner::PlanningContext context = twoAssetContext( "EPSG:32647" );
  // asset-b already sits in the analysis domain: no bridge consumes it, so
  // its aligned stream must still reach analysis through the alignment step.
  context.assets[1].numericDomain = "features";
  FakeProvider provider;
  provider.add( "data_import", capability( "rs:mosaic", "low", "", "" ) );
  provider.add( "alignment", capability( "rs:align", "low", "", "" ) );
  provider.add( "calibration",
                capability( "rs:band_math", "medium", "reflectance", "features" ) );
  provider.add( "analysis", capability( "rs:change", "high", "features", "none" ) );
  provider.add( "publication", capability( "io:translate", "low", "", "" ) );

  const sicnu::planner::PlanningResult result =
    sicnu::planner::planScientificWork( goal, context, sicnu::planner::PlannerProviders{ &provider } );
  REQUIRE( result.candidates.size() == 1 );
  const sicnu::planner::ScientificPlan &plan = *result.primary();

  const sicnu::planner::PlannerStep *alignStep = findStep( plan, "alignment" );
  const sicnu::planner::PlannerStep *calibStep = findStep( plan, "calibration" );
  const sicnu::planner::PlannerStep *analyzeStep = findStep( plan, "analysis" );
  REQUIRE( alignStep != nullptr );
  REQUIRE( calibStep != nullptr );
  REQUIRE( analyzeStep != nullptr );

  bool consumesAlignment = false;
  bool consumesRawAsset = false;
  for ( const auto &input : analyzeStep->inputs )
  {
    if ( input.fromStepId == alignStep->stepId )
      consumesAlignment = true;
    if ( !input.assetRef.empty() )
      consumesRawAsset = true;
  }
  CHECK( consumesAlignment );
  CHECK_FALSE( consumesRawAsset );
}

// ---------------------------------------------------------------------------
// planner: goal quantity ranks inside a cost class, never above cost
// ---------------------------------------------------------------------------

TEST_CASE( "planner quantity breaks a same-cost candidate tie",
           "[mixed][w1_27][planner]" )
{
  sicnu::planner::ScientificGoal goal = changeGoal();
  goal.quantity = "evi";
  const sicnu::planner::PlanningContext context = twoAssetContext( "EPSG:32648" );
  FakeProvider provider;
  provider.add( "data_import", capability( "rs:mosaic", "low", "", "" ) );
  provider.add( "analysis", capability( "rs:mndwi", "low", "", "index" ) );
  provider.add( "analysis", capability( "rs:evi", "low", "", "index" ) );
  provider.add( "publication", capability( "io:translate", "low", "", "" ) );

  const sicnu::planner::PlanningResult result =
    sicnu::planner::planScientificWork( goal, context, sicnu::planner::PlannerProviders{ &provider } );
  REQUIRE( result.candidates.size() == 2 );
  // Same cost class, so the quantity token decides: rs:evi first, not the
  // id-lexicographic rs:mndwi.
  const auto *primaryStep = findStep( *result.primary(), "analysis" );
  const auto *siblingStep = findStep( result.candidates[1], "analysis" );
  REQUIRE( primaryStep != nullptr );
  REQUIRE( siblingStep != nullptr );
  CHECK( primaryStep->operatorId == "rs:evi" );
  CHECK( siblingStep->operatorId == "rs:mndwi" );
}

TEST_CASE( "planner intent never promotes a costlier candidate above cost",
           "[mixed][w1_27][planner]" )
{
  sicnu::planner::ScientificGoal goal = changeGoal();
  goal.quantity = "ndvi";
  const sicnu::planner::PlanningContext context = twoAssetContext( "EPSG:32648" );
  FakeProvider provider;
  provider.add( "data_import", capability( "rs:mosaic", "low", "", "" ) );
  provider.add( "analysis", capability( "rs:evi", "low", "", "index" ) );
  provider.add( "analysis", capability( "rs:ndvi", "high", "", "index" ) );
  provider.add( "publication", capability( "io:translate", "low", "", "" ) );

  const sicnu::planner::PlanningResult result =
    sicnu::planner::planScientificWork( goal, context, sicnu::planner::PlannerProviders{ &provider } );
  REQUIRE( result.candidates.size() == 2 );
  // A token hit must not promote the expensive operator: the cheap clean
  // candidate stays primary (its clean inputs are what the agent runs).
  const auto *primaryStep = findStep( *result.primary(), "analysis" );
  const auto *siblingStep = findStep( result.candidates[1], "analysis" );
  REQUIRE( primaryStep != nullptr );
  REQUIRE( siblingStep != nullptr );
  CHECK( primaryStep->operatorId == "rs:evi" );
  CHECK( siblingStep->operatorId == "rs:ndvi" );
}
