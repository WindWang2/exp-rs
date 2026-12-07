/***************************************************************************
  tests/test_operators_swarm_w1_26.cpp — Cluster W1-26 regression cases.

  Covers runtime-plane honesty:
    * detection dedup filters finite-but-huge coordinates instead of
      reaching an undefined llround;
    * the inference plan's dtype gate checks exactly the FED bands (mixed-
      dtype VRT, sparse selection);
    * the plan mirrors runMultiInput's feed-count and dynamic-sequence frame
      arity refusals.
 ***************************************************************************/

#include "support/r4_operator_fixtures.h"

#include <catch2/catch_test_macros.hpp>

#include <operators/framework/model_catalog.h>
#include <operators/runtime/detection_postprocess.h>
#include <operators/runtime/inference_plan.h>
#include <operators/runtime/model_execution_service.h>
#include <operators/runtime/model_runtime.h>

#include <QTemporaryDir>

#include <QFile>
#include <QTextStream>

#include <cmath>
#include <string>
#include <vector>

using namespace r4fixtures;
using namespace sicnu::operators;
using sicnu::operators::runtime::dedupDetections;
using sicnu::operators::runtime::DetectionBox;
using sicnu::operators::runtime::InferencePlan;
using sicnu::operators::runtime::ModelExecutionRequest;
using sicnu::operators::runtime::planModelInference;
using sicnu::operators::runtime::RasterOutputMode;

namespace
{

/// The plan's runtime gate checks provider AVAILABILITY; a registered stub is
/// enough for the plan (it never acquires a session).
class NoopRuntime : public sicnu::operators::runtime::IModelRuntime
{
  public:
    std::string framework() const override { return "w1-26-plan"; }
    std::string backendName() const override { return "w1_26_noop"; }
    std::string deviceName() const override { return "cpu"; }
    std::string artifactPath() const override { return "w1-26-weights"; }
    cv::Mat infer( const cv::Mat & ) override { return cv::Mat(); }
};

struct ProviderGuard
{
  ProviderGuard()
  {
    sicnu::operators::runtime::ModelRuntimeRegistry::instance().releaseAll();
    sicnu::operators::runtime::ModelRuntimeRegistry::instance().registerProvider(
      "w1-26-plan",
      []( const ModelInfo &, const sicnu::operators::runtime::ModelHardwareCapabilities &,
          std::string * ) -> sicnu::operators::runtime::ModelRuntimePtr {
        return std::make_shared<NoopRuntime>();
      } );
  }
  ~ProviderGuard()
  {
    sicnu::operators::runtime::ModelRuntimeRegistry::instance().releaseAll();
  }
};

ModelInfo planningModel( const std::string &dtype )
{
  ModelInfo info;
  info.name = "w1-26-plan";
  info.task = "segmentation";
  info.framework = "w1-26-plan";
  info.readiness = ModelReadiness::Ready;
  info.tiling.tileSize = 16;
  info.output.classes = { "a", "b", "c" };
  info.output.format = "labels";
  info.resolvedArtifactPath = "w1-26-weights";
  info.input.dtype = dtype;
  return info;
}

/// 4x4 VRT with three bands: Float32, Byte, Float32 (per-band dtypes mix in
/// a VRT, which is exactly the plan dtype gate's edge).
QString writeMixedVrt( const QString &path, const QString &floatSource,
                       const QString &byteSource )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Text ) );
  QTextStream out( &file );
  out << R"(<VRTDataset rasterXSize="4" rasterYSize="4">)"
      << "\n<SRS>EPSG:4326</SRS>\n<GeoTransform>0,1,0,4,0,-1</GeoTransform>\n";
  const auto band = [ &out ]( int index, const char *type, const char *source ) {
    out << "<VRTRasterBand dataType=\"" << type << "\" band=\"" << index << "\">\n"
        << "  <SimpleSource><SourceFilename relativeToVRT=\"1\">" << source
        << "</SourceFilename><SourceBand>1</SourceBand>"
        << "<SrcRect xOff=\"0\" yOff=\"0\" xSize=\"4\" ySize=\"4\"/>"
        << "<DstRect xOff=\"0\" yOff=\"0\" xSize=\"4\" ySize=\"4\"/></SimpleSource>\n"
        << "</VRTRasterBand>\n";
  };
  band( 1, "Float32", floatSource.toUtf8().constData() );
  band( 2, "Byte", byteSource.toUtf8().constData() );
  band( 3, "Float32", floatSource.toUtf8().constData() );
  out << "</VRTDataset>\n";
  file.close();
  return path;
}

bool hasFinding( const InferencePlan &plan, const char *code )
{
  return plan.findingCode( code ) != nullptr;
}

} // namespace

TEST_CASE( "dedup drops finite-but-huge coordinates without UB [R1-operators-P2-28]",
           "[mixed][w1_26]" )
{
  std::vector<DetectionBox> boxes;
  DetectionBox normal;
  normal.x = 1.0f;
  normal.y = 2.0f;
  normal.w = 3.0f;
  normal.h = 4.0f;
  normal.confidence = 0.9f;
  boxes.push_back( normal );

  DetectionBox absurd;
  absurd.x = 1.0e30f; // finite, far outside the llround domain
  absurd.y = 1.0e30f;
  absurd.w = 1.0f;
  absurd.h = 1.0f;
  absurd.confidence = 0.8f;
  boxes.push_back( absurd );

  dedupDetections( boxes, 0.5 );
  REQUIRE( boxes.size() == 1 );
  CHECK( boxes[0].x == normal.x );
}

TEST_CASE( "plan dtype gate checks exactly the fed bands [F-S-operators-runtime-02-03]",
           "[mixed][w1_26]" )
{
  ProviderGuard provider;
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString floatSource =
    writeFloatRaster( dir.filePath( "a.tif" ), 4, 4, { std::vector<float>( 16, 1.0f ) }, false, 0.0 );
  std::vector<uint8_t> byteValues( 16, 7 );
  const QString byteSource = writeByteMask( dir.filePath( "b.tif" ), 4, 4, byteValues );
  const QString vrt = writeMixedVrt( dir.filePath( "mixed.vrt" ), floatSource, byteSource );

  ModelExecutionRequest request;
  request.inputPath = vrt.toStdString();
  request.modelReference = "w1-26-plan";
  request.outputPath = dir.filePath( "out.tif" ).toStdString();
  request.outputMode = RasterOutputMode::Labels;
  request.bands = { 1, 3 }; // band 2 (Byte) is NOT fed

  const InferencePlan plan = planModelInference( request, planningModel( "float32" ) );
  CHECK_FALSE( hasFinding( plan, "plan.dtype_mismatch" ) );
  CHECK( plan.verdict == InferencePlan::Verdict::Ready );
}

TEST_CASE( "plan mirrors the multi-input feed-count refusal [F-S-operators-runtime-02-04]",
           "[mixed][w1_26]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input =
    writeFloatRaster( dir.filePath( "feed.tif" ), 4, 4, { std::vector<float>( 16, 1.0f ) }, false, 0.0 );

  ModelInfo model = planningModel( "float32" );
  ModelInputContract first;
  first.name = "a";
  first.dtype = "float32";
  ModelInputContract second;
  second.name = "b";
  second.dtype = "float32";
  model.inputs = { first, second };

  ModelExecutionRequest request;
  request.modelReference = "w1-26-plan";
  request.outputPath = dir.filePath( "out.tif" ).toStdString();
  request.outputMode = RasterOutputMode::Labels;
  sicnu::operators::runtime::NamedRasterFeed feed;
  feed.name = "a";
  feed.paths = { input.toStdString() };
  request.namedInputs = { feed }; // one feed for a two-input contract

  const InferencePlan plan = planModelInference( request, model );
  CHECK( hasFinding( plan, "plan.contract_unwired" ) );
}

TEST_CASE( "plan refuses a one-frame dynamic sequence feed [F-S-operators-runtime-02-04]",
           "[mixed][w1_26]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString input =
    writeFloatRaster( dir.filePath( "frame.tif" ), 4, 4, { std::vector<float>( 16, 1.0f ) }, false, 0.0 );

  ModelInfo model = planningModel( "float32" );
  ModelInputContract sequence;
  sequence.name = "seq";
  sequence.dtype = "float32";
  sequence.temporalCollapse = "sequence";
  sequence.temporalDynamic = true;
  model.inputs = { sequence };

  ModelExecutionRequest request;
  request.modelReference = "w1-26-plan";
  request.outputPath = dir.filePath( "out.tif" ).toStdString();
  request.outputMode = RasterOutputMode::Labels;
  sicnu::operators::runtime::NamedRasterFeed feed;
  feed.name = "seq";
  feed.paths = { input.toStdString() }; // dynamic sequence needs >= 2 frames
  request.namedInputs = { feed };

  const InferencePlan plan = planModelInference( request, model );
  CHECK( hasFinding( plan, "plan.feed_frame_arity" ) );
}
