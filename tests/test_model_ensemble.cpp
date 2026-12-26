// tests/test_model_ensemble.cpp — manifest-defined model ensembles: contract
// parsing/validation, member resolution, weighted_mean / weighted_vote
// combination semantics against hand-computed answers, uncertainty bands,
// provenance sidecar membership, atomic failure (no partial output) and the
// surface exclusions (detection/scene-classify/multi-feed ensembles refuse).
// Uses counting fake providers (scale semantics) over the committed identity
// ONNX fixture and tiny synthetic rasters (<= 64 px).
//
// Manifest documents are built through jsoncpp (not string concatenation) so
// the declared contracts stay readable and the payloads cannot drift from
// the code that intends them.
#include <thread>
#include <chrono>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <json/json.h>

#include "operators/framework/model_catalog.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/model_ensemble.h"
#include "operators/runtime/model_execution_service.h"
#include "operators/runtime/model_runtime.h"
#include "operators/runtime/provenance_verify.h"
#include "synthetic_raster_builder.h"

#include <gdal_priv.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QStringList>

#include <cmath>
#include <iostream>
#include <atomic>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using sicnu::operators::ModelCatalog;
using sicnu::operators::ModelInfo;
using sicnu::operators::ModelReadiness;
using sicnu::operators::RSOperatorContext;
using sicnu::operators::RSOperatorError;
using sicnu::operators::runtime::IModelRuntime;
using sicnu::operators::runtime::ModelExecutionRequest;
using sicnu::operators::runtime::ModelExecutionResult;
using sicnu::operators::runtime::ModelHardwareCapabilities;
using sicnu::operators::runtime::ModelRuntimePtr;
using sicnu::operators::runtime::ModelRuntimeRegistry;
using sicnu::operators::runtime::NamedRasterFeed;
using sicnu::operators::runtime::RasterOutputMode;
using sicnu::operators::runtime::verifyProductAgainstModel;

QString identityModelPath()
{
  return qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/test_infer_identity.onnx" );
}

/// Synchronization counter used to make one member's forward passes strictly
/// precede another member's first forward in the concurrency regression test.
struct InferenceOrderGate
{
    std::atomic<int> completedInferences{ 0 };

    void completeInference()
    {
      completedInferences.fetch_add( 1, std::memory_order_release );
      completedInferences.notify_all();
    }

    void waitForInferenceCount( int count, int timeoutMs = 10000 )
    {
      // TE-09-F07: atomic::wait had no deadline — if a peer member threw before
      // completing `count` forwards, this worker stayed blocked forever while
      // runMembersBounded joined it. Use a deadline; on expiry throw inside
      // infer() (runMembersBounded catches infer exceptions, just like the
      // injected member failures below) so the case fails cleanly.
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds( timeoutMs );
      int observed = completedInferences.load( std::memory_order_acquire );
      while ( observed < count && std::chrono::steady_clock::now() < deadline )
      {
        std::this_thread::sleep_for( std::chrono::milliseconds( 1 ) );
        observed = completedInferences.load( std::memory_order_acquire );
      }
      if ( observed < count )
        throw std::runtime_error( "InferenceOrderGate timed out waiting for peer inferences" );
    }
};

/// Scale provider: NCHW in → NCHW out × scale (per-framework id), so member
/// outputs are exact, hand-checkable multiples of the constant input.
class ScaleRuntime final : public IModelRuntime
{
  public:
    ScaleRuntime( std::string artifact, std::string framework, double scale,
                  std::shared_ptr<InferenceOrderGate> orderGate = nullptr,
                  int waitForInferences = 0, bool publishInference = false )
        : m_artifact( std::move( artifact ) ), m_framework( std::move( framework ) ),
          m_scale( scale ), m_orderGate( std::move( orderGate ) ),
          m_waitForInferences( waitForInferences ), m_publishInference( publishInference ) {}

    std::string framework() const override { return m_framework; }
    std::string backendName() const override { return "scale_backend"; }
    std::string deviceName() const override { return "cpu"; }
    std::string artifactPath() const override { return m_artifact; }

    cv::Mat infer( const cv::Mat &blob ) override
    {
      if ( m_orderGate && m_waitForInferences > 0 )
        m_orderGate->waitForInferenceCount( m_waitForInferences );
      cv::Mat out = blob.clone();
      out.convertTo( out, CV_32F, m_scale );
      if ( m_orderGate && m_publishInference )
        m_orderGate->completeInference();
      return out;
    }

  private:
    std::string m_artifact;
    std::string m_framework;
    double m_scale;
    std::shared_ptr<InferenceOrderGate> m_orderGate;
    int m_waitForInferences;
    bool m_publishInference;
};

/// Registers a scale provider factory for one framework id.
struct ScaleProviderGuard
{
    ScaleProviderGuard( const std::string &framework, double scale,
                        std::shared_ptr<InferenceOrderGate> orderGate = nullptr,
                        int waitForInferences = 0, bool publishInference = false )
    {
      ModelRuntimeRegistry::instance().registerProvider(
        framework,
        [ framework, scale, orderGate = std::move( orderGate ), waitForInferences,
          publishInference ]( const ModelInfo &model, const ModelHardwareCapabilities &,
                              std::string *error ) -> ModelRuntimePtr {
          if ( model.resolvedArtifactPath.empty() )
          {
            if ( error )
              *error = "no resolved artifact";
            return nullptr;
          }
          return std::make_shared<ScaleRuntime>( model.resolvedArtifactPath, framework, scale,
                                                 orderGate, waitForInferences, publishInference );
        } );
    }
};

struct RegistryReset
{
    RegistryReset()
    {
      ModelRuntimeRegistry::instance().releaseAll();
      ModelRuntimeRegistry::instance().resetLoadCount();
      ModelRuntimeRegistry::instance().setMaxCachedSessions( 8 );
      ModelRuntimeRegistry::instance().setIdleEvictionMs( 0 );
    }
    ~RegistryReset() { ModelRuntimeRegistry::instance().releaseAll(); }
};

/// Restore an environment variable even when an assertion or exception
/// unwinds the case; leakage otherwise changes later tests' block geometry.
struct EnvVarGuard
{
    explicit EnvVarGuard( const char *name, const char *value )
        : m_name( name ), m_hadValue( qEnvironmentVariableIsSet( name ) ),
          m_oldValue( qgetenv( name ) )
    {
      qputenv( name, value );
    }
    ~EnvVarGuard()
    {
      if ( m_hadValue )
        qputenv( m_name.constData(), m_oldValue );
      else
        qputenv( m_name.constData(), "" );
    }
    QByteArray m_name;
    bool m_hadValue;
    QByteArray m_oldValue;
};

/// Single-member manifest document (artifact = the committed fixture).
Json::Value memberManifest( const std::string &name, const std::string &framework )
{
  Json::Value json( Json::objectValue );
  json["name"] = name;
  json["task"] = "segmentation";
  json["framework"] = framework;
  json["artifact"]["path"] = identityModelPath().toStdString();
  return json;
}

/// Registers one member through the programmatic registry. Fails the test
/// with the rejection reason when the catalog refuses it.
void registerMember( const std::string &name, const std::string &framework,
                     const QTemporaryDir &dir )
{
  const Json::Value json = memberManifest( name, framework );
  std::string error;
  const bool ok = ModelCatalog::instance().registerManifestJson(
    Json::writeString( Json::StreamWriterBuilder(), json ),
    dir.filePath( QString::fromStdString( name ) + QStringLiteral( "/model.json" ) ).toStdString(),
    &error );
  if ( !ok )
    FAIL( "member '" + name + "' rejected: " + error );
}

/// Registers the standard two-member ensemble (member scale semantics come
/// from the caller's provider guards).
void registerEnsemble( const QTemporaryDir &dir, const std::string &ensembleName,
                       double weightA = 1.0, double weightB = 1.0,
                       const std::string &combination = std::string(),
                       const std::string &uncertainty = std::string(),
                       int maxConcurrentMembers = 0 )
{
  Json::Value json( Json::objectValue );
  json["name"] = ensembleName;
  json["task"] = "segmentation";
  json["framework"] = "onnx";
  Json::Value &ensemble = json["ensemble"] = Json::Value( Json::objectValue );
  Json::Value members( Json::arrayValue );
  Json::Value a( Json::objectValue );
  a["model"] = "member-a";
  a["weight"] = weightA;
  members.append( a );
  Json::Value b( Json::objectValue );
  b["model"] = "member-b";
  b["weight"] = weightB;
  members.append( b );
  ensemble["members"] = members;
  if ( !combination.empty() )
    ensemble["combination"] = combination;
  if ( !uncertainty.empty() )
    ensemble["uncertainty"] = uncertainty;
  if ( maxConcurrentMembers > 0 )
    ensemble["max_concurrent_members"] = maxConcurrentMembers;

  std::string error;
  const bool ok = ModelCatalog::instance().registerManifestJson(
    Json::writeString( Json::StreamWriterBuilder(), json ),
    dir.filePath( QStringLiteral( "ens/model.json" ) ).toStdString(), &error );
  if ( !ok )
    FAIL( "ensemble '" + ensembleName + "' rejected: " + error );
}

/// Returns every staged member/final-output residue for @p outputPath. Member
/// stages carry a per-attempt token in production, so fixed-name probes cannot
/// prove the cleanup contract.
QStringList ensembleStageResidue( const QString &outputPath )
{
  const QFileInfo outputInfo( outputPath );
  const QString outputName = outputInfo.fileName();
  const QStringList filters{
    QStringLiteral( "." ) + outputName + QStringLiteral( "*ensemble-member*" ),
    outputName + QStringLiteral( "*.tmp~" )
  };
  return outputInfo.absoluteDir().entryList( filters, QDir::Files | QDir::Hidden, QDir::Name );
}

/// Writes a constant float raster with @p bands channels of value @p value.
QString writeConstantRaster( const QTemporaryDir &dir, const QString &name, int size,
                             int bands, float value )
{
  const QString path = dir.filePath( name );
  sicnu::testing::RsSyntheticRasterBuilder builder( size, size, bands, GDT_Float32 );
  for ( int b = 1; b <= bands; ++b )
    builder.withConstantValue( b, value );
  builder.withCrs( QStringLiteral( "EPSG:4326" ) ).writeToDisk( path );
  return path;
}

int rasterBandCount( const QString &path )
{
  GDALDataset *ds = GDALDataset::Open( path.toUtf8().constData(), GA_ReadOnly );
  if ( !ds )
    return -1;
  const int bands = ds->GetRasterCount();
  GDALClose( ds );
  return bands;
}

/// Reads one value from a raster as float32.
float readPixel( const QString &path, int band, int x, int y, bool *ok )
{
  GDALDataset *ds = GDALDataset::Open( path.toUtf8().constData(), GA_ReadOnly );
  if ( !ds )
  {
    if ( ok )
      *ok = false;
    return 0.0f;
  }
  float value = 0.0f;
  const bool read = ds->GetRasterBand( band )->RasterIO( GF_Read, x, y, 1, 1, &value, 1, 1,
                                                         GDT_Float32, 0, 0 ) == CE_None;
  GDALClose( ds );
  if ( ok )
    *ok = read;
  return value;
}


/// Forward-counting identity provider (hardening 15/20): counts infer() calls
/// into a shared atomic (members may run concurrently) and returns the blob
/// unchanged, so the run would succeed if it were allowed to reach members.
class CountingRuntime final : public IModelRuntime
{
  public:
    CountingRuntime( std::string artifact, std::string framework,
                     std::shared_ptr<std::atomic<int>> forwards )
        : m_artifact( std::move( artifact ) ), m_framework( std::move( framework ) ),
          m_forwards( std::move( forwards ) )
    {
    }
    std::string framework() const override { return m_framework; }
    std::string backendName() const override { return "counting_backend"; }
    std::string deviceName() const override { return "cpu"; }
    std::string artifactPath() const override { return m_artifact; }
    cv::Mat infer( const cv::Mat &blob ) override
    {
      m_forwards->fetch_add( 1 );
      return blob.clone();
    }

  private:
    std::string m_artifact;
    std::string m_framework;
    std::shared_ptr<std::atomic<int>> m_forwards;
};

struct CountingProviderGuard
{
    std::shared_ptr<std::atomic<int>> forwards;
    explicit CountingProviderGuard( const std::string &framework )
        : forwards( std::make_shared<std::atomic<int>>( 0 ) )
    {
      ModelRuntimeRegistry::instance().registerProvider(
        framework,
        [ framework, forwards = forwards ]( const ModelInfo &model,
                                            const ModelHardwareCapabilities &,
                                            std::string *error ) -> ModelRuntimePtr {
          if ( model.resolvedArtifactPath.empty() )
          {
            if ( error )
              *error = "no resolved artifact";
            return nullptr;
          }
          return std::make_shared<CountingRuntime>( model.resolvedArtifactPath, framework,
                                                    forwards );
        } );
    }
};

ModelExecutionRequest rasterRequest( const std::string &input, const std::string &output,
                                     const std::string &modelRef )
{
  ModelExecutionRequest request;
  request.inputPath = input;
  request.outputPath = output;
  request.modelReference = modelRef;
  return request;
}

} // namespace

TEST_CASE( "ensemble manifests parse with the contract vocabulary",
           "[models][ensemble][manifest]" )
{
  RegistryReset reset;

  auto issuesFor = []( const Json::Value &json ) {
    return ModelCatalog::instance().validateManifestJson(
      Json::writeString( Json::StreamWriterBuilder(), json ) );
  };

  SECTION( "member shorthand, combination and uncertainty tokens are legal" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-ok";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    json["ensemble"]["members"] = Json::Value( Json::arrayValue );
    json["ensemble"]["members"].append( "m1" );
    json["ensemble"]["members"].append( "m2" );
    json["ensemble"]["combination"] = "weighted_vote";
    json["ensemble"]["uncertainty"] = "agreement";
    CHECK( issuesFor( json ).empty() );
  }

  SECTION( "fewer than two members is refused" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-one";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    json["ensemble"]["members"].append( "m1" );
    const std::vector<std::string> issues = issuesFor( json );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "at least 2 members" ) != std::string::npos );
  }

  SECTION( "duplicate member references are refused" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-dup";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    json["ensemble"]["members"].append( "m1" );
    json["ensemble"]["members"].append( "m1" );
    const std::vector<std::string> issues = issuesFor( json );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "twice" ) != std::string::npos );
  }

  SECTION( "seventeen members exceed the bounded member axis" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-big";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    for ( int i = 0; i < 17; ++i )
      json["ensemble"]["members"].append( "m" + std::to_string( i ) );
    const std::vector<std::string> issues = issuesFor( json );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "maximum is 16" ) != std::string::npos );
  }

  SECTION( "contradicting uncertainty/combination pairs are refused" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-unc";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    json["ensemble"]["members"].append( "m1" );
    json["ensemble"]["members"].append( "m2" );
    json["ensemble"]["combination"] = "weighted_vote";
    json["ensemble"]["uncertainty"] = "variance";
    const std::vector<std::string> issues = issuesFor( json );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "contradicts" ) != std::string::npos );
  }

  SECTION( "an ensemble manifest with its own artifact is refused" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-artifact";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    json["artifact"]["path"] = "weights.onnx";
    json["ensemble"]["members"].append( "m1" );
    json["ensemble"]["members"].append( "m2" );
    const std::vector<std::string> issues = issuesFor( json );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "no weights of its own" ) != std::string::npos );
  }

  SECTION( "infinite weights are refused" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-weight";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    Json::Value a( Json::objectValue );
    a["model"] = "m1";
    a["weight"] = 1e300;
    json["ensemble"]["members"].append( a );
    Json::Value b( Json::objectValue );
    b["model"] = "m2";
    b["weight"] = 1.0;
    json["ensemble"]["members"].append( b );
    const std::vector<std::string> issues = issuesFor( json );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "weight" ) != std::string::npos );

    // The finite-value guard itself needs a genuinely non-finite weight;
    // 1e300 above is finite and only exercises the upper-bound branch.
    sicnu::operators::ModelEnsembleContract direct;
    direct.members = { { "m1", std::numeric_limits<double>::infinity() },
                       { "m2", 1.0 } };
    const std::string directIssue = direct.validate();
    CHECK( directIssue.find( "finite value" ) != std::string::npos );
  }

  SECTION( "unknown ensemble keys are refused (closed vocabulary)" )
  {
    Json::Value json( Json::objectValue );
    json["name"] = "ens-unknown";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    json["ensemble"]["members"].append( "m1" );
    json["ensemble"]["members"].append( "m2" );
    json["ensemble"]["stratgey"] = "typo";
    const std::vector<std::string> issues = issuesFor( json );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "ensemble." ) != std::string::npos );
  }
}

TEST_CASE( "ensemble member references are validated against the catalog",
           "[models][ensemble][members]" )
{
  RegistryReset reset;
  QTemporaryDir dir;

  auto registerNamed = [ & ]( const std::string &name, const Json::Value &ensemble ) {
    Json::Value json( Json::objectValue );
    json["name"] = name;
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    json["ensemble"] = ensemble;
    std::string error;
    return ModelCatalog::instance().registerManifestJson(
      Json::writeString( Json::StreamWriterBuilder(), json ),
      dir.filePath( QString::fromStdString( name ) + QStringLiteral( "/model.json" ) ).toStdString(),
      &error );
  };

  SECTION( "a missing member makes the ensemble invalid, not silent" )
  {
    Json::Value ensemble( Json::objectValue );
    ensemble["members"].append( "ghost-a" );
    ensemble["members"].append( "ghost-b" );
    REQUIRE( registerNamed( "ens-missing", ensemble ) );
    const auto model = ModelCatalog::instance().find( "ens-missing" );
    REQUIRE( model.has_value() );
    CHECK( model->readiness == ModelReadiness::InvalidManifest );
    CHECK( model->readinessReason.find( "resolves to no catalog model" ) != std::string::npos );
  }

  SECTION( "a self-referencing ensemble is refused" )
  {
    Json::Value ensemble( Json::objectValue );
    ensemble["members"].append( "ens-self" );
    ensemble["members"].append( "member-b" );
    REQUIRE( registerNamed( "ens-self", ensemble ) );
    const auto model = ModelCatalog::instance().find( "ens-self" );
    REQUIRE( model.has_value() );
    CHECK( model->readiness == ModelReadiness::InvalidManifest );
    CHECK( model->readinessReason.find( "the ensemble itself" ) != std::string::npos );
  }
}

TEST_CASE( "weighted_mean combines member probability stacks with weights",
           "[models][ensemble][run]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 );
  const ScaleProviderGuard guardB( "ensfw-b", 0.5 );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerEnsemble( dir, "ens-test" );

  const QString input = writeConstantRaster( dir, "input.tif", 32, 2, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "mean.tif" ) );

  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-test" );
  RSOperatorContext context;
  ModelExecutionResult result;
  REQUIRE_NOTHROW( result = sicnu::operators::runtime::runModelInference( request, context ) );

  // Member A: 10×2 = 20; member B: 10×0.5 = 5; equal weights → mean 12.5.
  bool ok = false;
  const float v = readPixel( output, 1, 5, 5, &ok );
  REQUIRE( ok );
  CHECK( v == Catch::Approx( 12.5f ).margin( 1e-4f ) );
  CHECK( result.rasterStats.outBands == 3 ); // 2 class planes + variance band
  CHECK( result.payload["combination"].asString() == "weighted_mean" );
  CHECK( result.payload["ensemble_members"].size() == 2 );
  CHECK( result.payload["backend"].asString() == "ensemble(weighted_mean)" );

  // Uncertainty (auto → variance): members at 12.5±7.5 → variance 56.25.
  const float unc = readPixel( output, 3, 5, 5, &ok );
  REQUIRE( ok );
  CHECK( unc == Catch::Approx( 56.25f ).margin( 1e-3f ) );

  // The provenance sidecar carries the member identities and passes the
  // consumer-side verification against the ensemble reference.
  const auto verdict = verifyProductAgainstModel( output.toStdString(), "ens-test" );
  CHECK( verdict.state == sicnu::operators::runtime::ProvenanceVerdict::State::Ok );
  REQUIRE( verdict.provenance["ensemble"].isObject() );
  CHECK( verdict.provenance["ensemble"]["members"].size() == 2 );
  CHECK( verdict.provenance["ensemble"]["combination"].asString() == "weighted_mean" );
  CHECK( verdict.provenance["ensemble"]["members"][0]["backend"].asString() == "scale_backend" );
}

TEST_CASE( "explicit weights shift the weighted mean", "[models][ensemble][run]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 );
  const ScaleProviderGuard guardB( "ensfw-b", 0.5 );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  // weights 3:1 → (20×3 + 5×1) / 4 = 16.25 on the constant-10 input.
  registerEnsemble( dir, "ens-test", 3.0, 1.0, std::string(), "none" );

  const QString input = writeConstantRaster( dir, "input.tif", 16, 1, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "weighted.tif" ) );
  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-test" );
  RSOperatorContext context;
  REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( request, context ) );

  bool ok = false;
  const float v = readPixel( output, 1, 3, 3, &ok );
  REQUIRE( ok );
  CHECK( v == Catch::Approx( 16.25f ).margin( 1e-4f ) );
}

TEST_CASE( "weighted_vote resolves ties to the lowest class and honors weights",
           "[models][ensemble][vote]" )
{
  RegistryReset reset;
  // Member A (×1) on the two-band input [1, 3] → argmax class 1.
  // Member B (×-1) negates to [-1, -3] → argmax class 0.
  const ScaleProviderGuard guardA( "ensfw-a", 1.0 );
  const ScaleProviderGuard guardB( "ensfw-b", -1.0 );
  QTemporaryDir dir;
  registerMember( "vote-a", "ensfw-a", dir );
  registerMember( "vote-b", "ensfw-b", dir );

  Json::Value json( Json::objectValue );
  json["name"] = "ens-vote";
  json["task"] = "segmentation";
  json["framework"] = "onnx";
  json["output"]["classes"].append( "bg" );
  json["output"]["classes"].append( "fore" );
  Json::Value &ensemble = json["ensemble"] = Json::Value( Json::objectValue );
  Json::Value members( Json::arrayValue );
  Json::Value a( Json::objectValue );
  a["model"] = "vote-a";
  a["weight"] = 3.0;
  members.append( a );
  Json::Value b( Json::objectValue );
  b["model"] = "vote-b";
  b["weight"] = 1.0;
  members.append( b );
  ensemble["members"] = members;
  ensemble["combination"] = "weighted_vote";
  ensemble["uncertainty"] = "agreement";
  std::string error;
  REQUIRE( ModelCatalog::instance().registerManifestJson(
    Json::writeString( Json::StreamWriterBuilder(), json ),
    dir.filePath( QStringLiteral( "vote/model.json" ) ).toStdString(), &error ) );

  Json::Value tieJson = json;
  tieJson["name"] = "ens-vote-tie";
  tieJson["ensemble"]["members"][0]["weight"] = 1.0;
  tieJson["ensemble"]["members"][1]["weight"] = 1.0;
  REQUIRE( ModelCatalog::instance().registerManifestJson(
    Json::writeString( Json::StreamWriterBuilder(), tieJson ),
    dir.filePath( QStringLiteral( "vote-tie/model.json" ) ).toStdString(), &error ) );

  // Two-band raster: most pixels are [1,3] (members vote opposite classes);
  // the top-left block is [1,1] (both members resolve their internal tie to
  // class 0, a single-win agreement=1.0 pixel).
  const QString input = dir.filePath( QStringLiteral( "vote_input.tif" ) );
  sicnu::testing::RsSyntheticRasterBuilder builder( 16, 16, 2, GDT_Float32 );
  builder.withConstantValue( 1, 1.0f ).withConstantValue( 2, 3.0f );
  builder.withRect( 1, 0, 0, 4, 4, 1.0f );
  builder.withRect( 2, 0, 0, 4, 4, 1.0f );
  builder.withCrs( QStringLiteral( "EPSG:4326" ) ).writeToDisk( input );
  const QString output = dir.filePath( QStringLiteral( "vote_out.tif" ) );

  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-vote" );
  RSOperatorContext context;
  REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( request, context ) );

  bool ok = false;
  // Votes: class1 (member A) weight 3 vs class0 (member B) weight 1 → label 1.
  const float label = readPixel( output, 1, 4, 4, &ok );
  REQUIRE( ok );
  CHECK( label == 1.0f );
  // Agreement = winning vote share 3/4 = 0.75, quantized to Byte with the
  // sentinel excluded: round(0.75 × 254) = 191.
  const float agreement = readPixel( output, 2, 4, 4, &ok );
  REQUIRE( ok );
  CHECK( agreement == Catch::Approx( 191.0f ).margin( 1e-3f ) );
  CHECK( rasterBandCount( output ) == 2 );

  // Equal weights make the opposing votes a true ensemble tie: the lowest
  // class wins. The [1,1] block makes both members pick class 0, exposing the
  // agreement=1.0 quantization as 254 (never the 255 NoData sentinel).
  const QString tieOutput = dir.filePath( QStringLiteral( "vote_tie_out.tif" ) );
  ModelExecutionRequest tieRequest =
    rasterRequest( input.toStdString(), tieOutput.toStdString(), "ens-vote-tie" );
  REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( tieRequest, context ) );
  const float tieLabel = readPixel( tieOutput, 1, 8, 8, &ok );
  REQUIRE( ok );
  CHECK( tieLabel == 0.0f );
  const float tieAgreement = readPixel( tieOutput, 2, 8, 8, &ok );
  REQUIRE( ok );
  CHECK( tieAgreement == Catch::Approx( 127.0f ).margin( 1e-3f ) );
  const float unanimousLabel = readPixel( tieOutput, 1, 2, 2, &ok );
  REQUIRE( ok );
  CHECK( unanimousLabel == 0.0f );
  const float unanimousAgreement = readPixel( tieOutput, 2, 2, 2, &ok );
  REQUIRE( ok );
  CHECK( unanimousAgreement == Catch::Approx( 254.0f ).margin( 1e-3f ) );
}

TEST_CASE( "weighted_vote writes the NoData sentinel into the agreement band",
           "[models][ensemble][vote][r15-c]" )
{
  // R15-C C09: the agreement band's NoData pixels must carry the documented
  // sentinel (255 in the Byte label domain). The quantizer used to gate on
  // std::isnan(agreement) — dead code, because NoData is the FINITE sentinel
  // — so a NoData pixel was quantized as floor(255×254+0.5)=64770: a value
  // outside the band's dtype that GDAL's Float32→Byte conversion then clamps
  // (masking the bug) or wraps (turning NoData into a plausible agreement).
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 1.0 );
  const ScaleProviderGuard guardB( "ensfw-b", -1.0 );
  QTemporaryDir dir;
  registerMember( "vote-a", "ensfw-a", dir );
  registerMember( "vote-b", "ensfw-b", dir );

  Json::Value json( Json::objectValue );
  json["name"] = "ens-vote-nd";
  json["task"] = "segmentation";
  json["framework"] = "onnx";
  json["output"]["classes"].append( "bg" );
  json["output"]["classes"].append( "fore" );
  Json::Value &ensemble = json["ensemble"] = Json::Value( Json::objectValue );
  Json::Value members( Json::arrayValue );
  Json::Value a( Json::objectValue );
  a["model"] = "vote-a";
  a["weight"] = 3.0;
  members.append( a );
  Json::Value b( Json::objectValue );
  b["model"] = "vote-b";
  b["weight"] = 1.0;
  members.append( b );
  ensemble["members"] = members;
  ensemble["combination"] = "weighted_vote";
  ensemble["uncertainty"] = "agreement";
  std::string error;
  REQUIRE( ModelCatalog::instance().registerManifestJson(
    Json::writeString( Json::StreamWriterBuilder(), json ),
    dir.filePath( QStringLiteral( "vote-nd/model.json" ) ).toStdString(), &error ) );

  // Two-band raster (band 1 = 1, band 2 = 3) with a 4x4 NoData block in the
  // top-left corner (declared sentinel on both bands).
  const QString input = dir.filePath( QStringLiteral( "vote_nd_input.tif" ) );
  sicnu::testing::RsSyntheticRasterBuilder builder( 16, 16, 2, GDT_Float32 );
  builder.withConstantValue( 1, 1.0f ).withConstantValue( 2, 3.0f );
  builder.withNoData( -9999.0 );
  builder.withRect( 1, 0, 0, 4, 4, -9999.0f );
  builder.withRect( 2, 0, 0, 4, 4, -9999.0f );
  builder.withCrs( QStringLiteral( "EPSG:4326" ) ).writeToDisk( input );
  const QString output = dir.filePath( QStringLiteral( "vote_nd_out.tif" ) );

  ModelExecutionRequest request =
    rasterRequest( input.toStdString(), output.toStdString(), "ens-vote-nd" );
  RSOperatorContext context;
  REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( request, context ) );

  bool ok = false;
  // A valid pixel still quantizes its winning share (3/4 → 191).
  const float agreementValid = readPixel( output, 2, 8, 8, &ok );
  REQUIRE( ok );
  CHECK( agreementValid == Catch::Approx( 191.0f ).margin( 1e-3f ) );
  // THE ORACLE: the NoData pixel carries the sentinel, never the quantized
  // out-of-range value.
  const float labelNoData = readPixel( output, 1, 2, 2, &ok );
  REQUIRE( ok );
  CHECK( labelNoData == 255.0f );
  const float agreementNoData = readPixel( output, 2, 2, 2, &ok );
  REQUIRE( ok );
  CHECK( agreementNoData == 255.0f );
}

TEST_CASE( "ensemble failures are atomic — no partial output, no residue",
           "[models][ensemble][failure]" )
{
  RegistryReset reset;
  // Member B fails inside infer(), after member A has produced a staged stack.
  // The one-member execution budget makes that staging order deterministic.
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 );
  ModelRuntimeRegistry::instance().registerProvider(
    "ensfw-b",
    []( const ModelInfo &model, const ModelHardwareCapabilities &, std::string * ) -> ModelRuntimePtr {
      const std::string artifact = model.resolvedArtifactPath;
      struct Throwing final : IModelRuntime
      {
        explicit Throwing( std::string artifact ) : m_artifact( std::move( artifact ) ) {}
        cv::Mat infer( const cv::Mat & ) override
        {
          throw std::runtime_error( "member-b inference failure (injected)" );
        }
        std::string framework() const override { return "ensfw-b"; }
        std::string backendName() const override { return "throwing"; }
        std::string deviceName() const override { return "cpu"; }
        std::string artifactPath() const override { return m_artifact; }
        std::string m_artifact;
      };
      return std::make_shared<Throwing>( artifact );
    } );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerEnsemble( dir, "ens-fail", 1.0, 1.0, std::string(), "none", 1 );

  const QString input = writeConstantRaster( dir, "input.tif", 16, 2, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "never.tif" ) );
  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-fail" );
  RSOperatorContext context;
  REQUIRE_THROWS_AS( sicnu::operators::runtime::runModelInference( request, context ),
                     RSOperatorError );

  CHECK_FALSE( QFile::exists( output ) );
  CHECK_FALSE( QFile::exists( output + QStringLiteral( ".prov.json" ) ) );
  // No member/final-stage residue either — including the per-attempt token in
  // the production stage names and every member provenance sidecar.
  const QStringList residue = ensembleStageResidue( output );
  INFO( residue.join( QStringLiteral( "," ) ).toStdString() );
  CHECK( residue.isEmpty() );
}

TEST_CASE( "ensemble channel-count disagreement is a typed refusal",
           "[models][ensemble][failure]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 );
  // Member B emits one channel fewer than it receives — the stacks disagree
  // post-run, which must be a typed refusal, never a partial combination.
  ModelRuntimeRegistry::instance().registerProvider(
    "ensfw-b",
    []( const ModelInfo &model, const ModelHardwareCapabilities &, std::string * ) -> ModelRuntimePtr {
      const std::string artifact = model.resolvedArtifactPath;
      struct Dropping final : IModelRuntime
      {
        Dropping( std::string artifact ) : m_artifact( std::move( artifact ) ) {}
        cv::Mat infer( const cv::Mat &blob ) override
        {
          std::vector<int> shape( static_cast<std::size_t>( blob.dims ), 0 );
          for ( int d = 0; d < blob.dims; ++d )
            shape[static_cast<std::size_t>( d )] = blob.size[d];
          shape[1] = std::max( 1, blob.size[1] - 1 );
          return cv::Mat( blob.dims, shape.data(), CV_32F, cv::Scalar( 1.0f ) ).clone();
        }
        std::string framework() const override { return "ensfw-b"; }
        std::string backendName() const override { return "dropping"; }
        std::string deviceName() const override { return "cpu"; }
        std::string artifactPath() const override { return m_artifact; }
        std::string m_artifact;
      };
      return std::make_shared<Dropping>( artifact );
    } );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerEnsemble( dir, "ens-channels", 1.0, 1.0, std::string(), "none" );

  const QString input = writeConstantRaster( dir, "input.tif", 16, 2, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "channels.tif" ) );
  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-channels" );
  RSOperatorContext context;
  REQUIRE_THROWS_AS( sicnu::operators::runtime::runModelInference( request, context ),
                     RSOperatorError );
  CHECK_FALSE( QFile::exists( output ) );
}

TEST_CASE( "ensemble surface exclusions refuse loudly", "[models][ensemble][refusal]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 );
  const ScaleProviderGuard guardB( "ensfw-b", 0.5 );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerEnsemble( dir, "ens-refuse", 1.0, 1.0, std::string(), "none" );

  const QString input = writeConstantRaster( dir, "input.tif", 16, 2, 10.0f );
  RSOperatorContext context;

  // Platform 13.0: detection decode now HAS a defined combination ("wbf").
  // A detection request on a probability-combination ensemble is still a
  // typed refusal — the combination token states the product semantics.
  SECTION( "detection decode on a non-wbf ensemble" )
  {
    ModelExecutionRequest request =
      rasterRequest( input.toStdString(), dir.filePath( QStringLiteral( "d.tif" ) ).toStdString(), "ens-refuse" );
    request.asDetection = true;
    REQUIRE_THROWS_WITH( sicnu::operators::runtime::runModelInference( request, context ),
                         Catch::Matchers::ContainsSubstring( "requires combination 'wbf'" ) );
  }

  // Platform 13.0: scene classification now HAS a defined combination over
  // per-class probability vectors. These members declare no output.classes,
  // so the shared-vocabulary contract still refuses — loudly.
  SECTION( "scene classification without a class vocabulary" )
  {
    ModelExecutionRequest request =
      rasterRequest( input.toStdString(), dir.filePath( QStringLiteral( "c.json" ) ).toStdString(), "ens-refuse" );
    request.asSceneClassification = true;
    REQUIRE_THROWS_WITH( sicnu::operators::runtime::runModelInference( request, context ),
                         Catch::Matchers::ContainsSubstring( "no output.classes" ) );
  }

  // Platform 13.0: request-level derived modes are defined over the
  // weighted MEAN (argmax/top-1/threshold). Over weighted VOTES they stay
  // refused — the vote product IS the label product.
  SECTION( "derived output mode on a vote ensemble" )
  {
    Json::Value voteEnsemble( Json::objectValue );
    voteEnsemble["name"] = "ens-refuse-vote";
    voteEnsemble["task"] = "segmentation";
    voteEnsemble["framework"] = "onnx";
    Json::Value voteMembers( Json::arrayValue );
    voteMembers.append( "member-a" );
    voteMembers.append( "member-b" );
    voteEnsemble["ensemble"]["members"] = voteMembers;
    voteEnsemble["ensemble"]["combination"] = "weighted_vote";
    voteEnsemble["ensemble"]["uncertainty"] = "agreement";
    std::string voteError;
    REQUIRE( ModelCatalog::instance().registerManifestJson(
      Json::writeString( Json::StreamWriterBuilder(), voteEnsemble ),
      dir.filePath( QStringLiteral( "refuse-vote/model.json" ) ).toStdString(), &voteError ) );

    ModelExecutionRequest request =
      rasterRequest( input.toStdString(), dir.filePath( QStringLiteral( "l.tif" ) ).toStdString(), "ens-refuse-vote" );
    request.outputMode = RasterOutputMode::Mask;
    REQUIRE_THROWS_WITH( sicnu::operators::runtime::runModelInference( request, context ),
                         Catch::Matchers::ContainsSubstring( "undefined over weighted votes" ) );
  }

  SECTION( "multi-feed request" )
  {
    ModelExecutionRequest request =
      rasterRequest( input.toStdString(), dir.filePath( QStringLiteral( "m.tif" ) ).toStdString(), "ens-refuse" );
    NamedRasterFeed feed;
    feed.name = "x";
    feed.paths = { input.toStdString() };
    request.namedInputs = { feed };
    REQUIRE_THROWS_WITH( sicnu::operators::runtime::runModelInference( request, context ),
                         Catch::Matchers::ContainsSubstring( "multi-feed" ) );
  }
}

TEST_CASE( "combine pass handles multi-block and tail blocks with an identical product",
           "[models][ensemble][run][blocks]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 );
  const ScaleProviderGuard guardB( "ensfw-b", 0.5 );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerEnsemble( dir, "ens-blocks", 1.0, 1.0, std::string(), "variance" );

  // 16x16 ramp raster; the shrunken budget forces rowsPerBlock=1, so the
  // pass runs 16 single-row blocks and the row-band channel offsets are
  // exercised on every iteration (the last block is the tail).
  const QString input = dir.filePath( QStringLiteral( "input.tif" ) );
  sicnu::testing::RsSyntheticRasterBuilder builder( 16, 16, 2, GDT_Float32 );
  builder.withRampPattern( 1, 1.0f, 2.0f );
  builder.withRampPattern( 2, 101.0f, 102.0f );
  builder.withCrs( QStringLiteral( "EPSG:4326" ) ).writeToDisk( input );
  const QString output = dir.filePath( QStringLiteral( "blocks.tif" ) );

  const EnvVarGuard blockBudget( "SICNU_ENSEMBLE_BLOCK_VALUES", "8" ); // 8 floats << members*channels*width
  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-blocks" );
  RSOperatorContext context;
  ModelExecutionResult result;
  REQUIRE_NOTHROW( result = sicnu::operators::runtime::runModelInference( request, context ) );

  const auto ramp = []( float minValue, float maxValue, int x, int y ) {
    const float t = static_cast<float>( y * 16 + x ) / 255.0f;
    return minValue + t * ( maxValue - minValue );
  };
  const auto expectedMean = [&ramp]( float minValue, float maxValue, int x, int y ) {
    const float inputValue = ramp( minValue, maxValue, x, y );
    return ( inputValue * 2.0f + inputValue * 0.5f ) / 2.0f;
  };
  bool ok = false;
  CHECK( readPixel( output, 1, 2, 15, &ok ) == Catch::Approx( expectedMean( 1.0f, 2.0f, 2, 15 ) ).margin( 1e-4f ) );
  REQUIRE( ok );
  CHECK( readPixel( output, 2, 2, 15, &ok ) == Catch::Approx( expectedMean( 101.0f, 102.0f, 2, 15 ) ).margin( 1e-3f ) );
  REQUIRE( ok );
  CHECK( readPixel( output, 1, 9, 7, &ok ) == Catch::Approx( expectedMean( 1.0f, 2.0f, 9, 7 ) ).margin( 1e-4f ) );
  REQUIRE( ok );
  CHECK( readPixel( output, 2, 9, 7, &ok ) == Catch::Approx( expectedMean( 101.0f, 102.0f, 9, 7 ) ).margin( 1e-3f ) );
  REQUIRE( ok );
  // Ensemble variance band is the mean per-channel variance (model_ensemble.cpp
  // "Mean per-class variance"): for member scales 2 and 0.5 with equal weights,
  // each channel's variance is 0.5625*v^2, averaged over the 2 channels.
  // (needs-contract-review: test previously expected channel-1 variance only.)
  const float varianceInput = ramp( 1.0f, 2.0f, 2, 15 );
  const float varianceInput2 = ramp( 101.0f, 102.0f, 2, 15 );
  CHECK( readPixel( output, 3, 2, 15, &ok )
         == Catch::Approx( 0.5f * 0.5625f * ( varianceInput * varianceInput
                                              + varianceInput2 * varianceInput2 ) ).margin( 1e-2f ) );
  REQUIRE( ok );
  CHECK( result.rasterStats.outHeight == 16 );
}

TEST_CASE( "member NaN poisons the combined pixel across every band",
           "[models][ensemble][nodata]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 1.0 );
  // Member B NaNs out exactly one pixel (2,2) of every channel plane.
  ModelRuntimeRegistry::instance().registerProvider(
    "ensfw-b",
    []( const ModelInfo &model, const ModelHardwareCapabilities &, std::string * ) -> ModelRuntimePtr {
      const std::string artifact = model.resolvedArtifactPath;
      struct SparseNaN final : IModelRuntime
      {
        SparseNaN( std::string artifact ) : m_artifact( std::move( artifact ) ) {}
        cv::Mat infer( const cv::Mat &blob ) override
        {
          cv::Mat out = blob.clone();
          // Continuous (1, C, H, W): flat NCHW indexing — row-pointer math
          // does not apply to rank-4 Mats.
          const int channels = blob.size[1];
          const int h = blob.size[2];
          const int w = blob.size[3];
          float *data = reinterpret_cast<float *>( out.data );
          for ( int c = 0; c < channels; ++c )
            data[static_cast<std::size_t>( c ) * h * w + 2 * w + 2] =
              std::numeric_limits<float>::quiet_NaN();
          return out;
        }
        std::string framework() const override { return "ensfw-b"; }
        std::string backendName() const override { return "sparse_nan"; }
        std::string deviceName() const override { return "cpu"; }
        std::string artifactPath() const override { return m_artifact; }
        std::string m_artifact;
      };
      return std::make_shared<SparseNaN>( artifact );
    } );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerEnsemble( dir, "ens-nan", 1.0, 1.0, std::string(), "variance" );

  const QString input = writeConstantRaster( dir, "input.tif", 8, 2, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "nan.tif" ) );
  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-nan" );
  RSOperatorContext context;
  REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( request, context ) );

  bool ok = false;
  const float poisoned = readPixel( output, 1, 2, 2, &ok );
  REQUIRE( ok );
  CHECK( std::isnan( poisoned ) );
  const float poisonedUnc = readPixel( output, 3, 2, 2, &ok );
  REQUIRE( ok );
  CHECK( std::isnan( poisonedUnc ) );
  // Neighbours stay clean.
  const float clean = readPixel( output, 1, 3, 2, &ok );
  REQUIRE( ok );
  CHECK( clean == Catch::Approx( 10.0f ).margin( 1e-4f ) );
}

TEST_CASE( "a successful ensemble run leaves no member residue behind",
           "[models][ensemble][failure]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 );
  const ScaleProviderGuard guardB( "ensfw-b", 0.5 );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerEnsemble( dir, "ens-clean", 1.0, 1.0, std::string(), "none" );

  const QString input = writeConstantRaster( dir, "input.tif", 16, 2, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "clean.tif" ) );
  ModelExecutionRequest request = rasterRequest( input.toStdString(), output.toStdString(), "ens-clean" );
  RSOperatorContext context;
  REQUIRE_NOTHROW( sicnu::operators::runtime::runModelInference( request, context ) );
  REQUIRE( QFile::exists( output ) );

  // The success path must clean up every staged member stack, its provenance
  // sidecar and the final output stage, whatever per-attempt token was used.
  const QStringList residue = ensembleStageResidue( output );
  INFO( residue.join( QStringLiteral( "," ) ).toStdString() );
  CHECK( residue.isEmpty() );
}

TEST_CASE( "all-zero-weight ensembles refuse before any member forward (hardening 15/20)",
           "[models][ensemble][weights][p15]" )
{
  RegistryReset reset;
  const CountingProviderGuard guardA( "cntfw-a" );
  const CountingProviderGuard guardB( "cntfw-b" );
  QTemporaryDir dir;
  registerMember( "cnt-a", "cntfw-a", dir );
  registerMember( "cnt-b", "cntfw-b", dir );
  // Hand-built manifest: the shared registerEnsemble() helper references the
  // hardcoded members "member-a"/"member-b", which would make the ensemble
  // unresolvable and refuse BEFORE the weight gate for an unrelated reason.
  {
    Json::Value json( Json::objectValue );
    json["name"] = "cnt-ens-zero";
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    Json::Value &ensemble = json["ensemble"] = Json::Value( Json::objectValue );
    Json::Value members( Json::arrayValue );
    Json::Value a( Json::objectValue );
    a["model"] = "cnt-a";
    a["weight"] = 0.0;
    members.append( a );
    Json::Value b( Json::objectValue );
    b["model"] = "cnt-b";
    b["weight"] = 0.0;
    members.append( b );
    ensemble["members"] = members;
    std::string error;
    const bool ok = ModelCatalog::instance().registerManifestJson(
      Json::writeString( Json::StreamWriterBuilder(), json ),
      dir.filePath( QStringLiteral( "cnt-ens-zero/model.json" ) ).toStdString(), &error );
    if ( !ok )
      FAIL( "ensemble rejected: " + error );
  }

  const QString input = writeConstantRaster( dir, "input.tif", 16, 2, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "zero.tif" ) );
  RSOperatorContext context;
  // Statically undefined manifest: the typed refusal must fire BEFORE any
  // member session is acquired or run — the members used to be fully
  // executed (VRAM reserved, full raster passes) before the combine pass
  // noticed the zero weight sum.
  // Pin the ACTUAL refusal (not any earlier static failure): the message
  // must be the weight-sum verdict, so the oracle cannot pass vacuously if
  // some other pre-member gate starts refusing first.
  bool refusedForWeights = false;
  try
  {
    ( void )sicnu::operators::runtime::runModelInference(
      rasterRequest( input.toStdString(), output.toStdString(), "cnt-ens-zero" ), context );
    FAIL( "zero-weight ensemble did not refuse" );
  }
  catch ( const RSOperatorError &e )
  {
    refusedForWeights = e.message().find( "weights sum to zero" ) != std::string::npos;
  }
  CHECK( refusedForWeights );
  CHECK( guardA.forwards->load() == 0 );
  CHECK( guardB.forwards->load() == 0 );
  CHECK_FALSE( QFile::exists( output ) );
  CHECK_FALSE( QFile::exists( output + QStringLiteral( ".prov.json" ) ) );
}

namespace {

/// Registers an ordered two-member ensemble with EXPLICIT weights — the
/// declaration order is the semantic position: weight i pairs with member i.
void registerOrderedEnsemble( const QTemporaryDir &dir, const std::string &ensembleName,
                              const std::string &firstModel, const std::string &firstFramework,
                              double firstWeight, const std::string &secondModel,
                              const std::string &secondFramework, double secondWeight,
                              int maxConcurrentMembers = 0 )
{
  Json::Value json( Json::objectValue );
  json[ "name" ] = ensembleName;
  json[ "task" ] = "segmentation";
  json[ "framework" ] = "onnx";
  Json::Value &ensemble = json[ "ensemble" ] = Json::Value( Json::objectValue );
  Json::Value members( Json::arrayValue );
  Json::Value a( Json::objectValue );
  a[ "model" ] = firstModel;
  a[ "weight" ] = firstWeight;
  members.append( a );
  Json::Value b( Json::objectValue );
  b[ "model" ] = secondModel;
  b[ "weight" ] = secondWeight;
  members.append( b );
  ensemble[ "members" ] = members;
  ensemble[ "uncertainty" ] = "none";
  if ( maxConcurrentMembers > 0 )
    ensemble[ "max_concurrent_members" ] = maxConcurrentMembers;

  std::string error;
  const bool ok = ModelCatalog::instance().registerManifestJson(
    Json::writeString( Json::StreamWriterBuilder(), json ),
    dir.filePath( QString::fromStdString( ensembleName ) + QStringLiteral( "/model.json" ) )
      .toStdString(),
    &error );
  if ( !ok )
    FAIL( "ensemble '" + ensembleName + "' rejected: " + error );
}

} // namespace

// Track 13: the member list is an ORDERED contract — weight i pairs with
// member i, combination accumulates in declaration order, and the
// provenance member array records the declared order (never the concurrent
// completion order). A mutation that sorts members, pairs weights by model
// id, or records completion order changes the product semantics and must
// be caught here.
TEST_CASE( "ensemble member order is semantic: declaration order pairs weights "
           "and drives the provenance member array",
           "[models][ensemble][order][reproducibility]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "ensfw-a", 2.0 ); // member-a: 10 → 20
  const ScaleProviderGuard guardB( "ensfw-b", 0.5 ); // member-b: 10 → 5
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );

  const QString input = writeConstantRaster( dir, "input.tif", 16, 2, 10.0f );
  RSOperatorContext context;

  // Order A-first with weights 3:1 → (20×3 + 5×1) / 4 = 16.25.
  registerOrderedEnsemble( dir, "ens-ordered-ab", "member-a", "ensfw-a", 3.0,
                           "member-b", "ensfw-b", 1.0 );
  const QString outputAB = dir.filePath( QStringLiteral( "ab.tif" ) );
  ModelExecutionRequest requestAB =
    rasterRequest( input.toStdString(), outputAB.toStdString(), "ens-ordered-ab" );
  ModelExecutionResult resultAB;
  REQUIRE_NOTHROW( resultAB = sicnu::operators::runtime::runModelInference( requestAB, context ) );
  bool ok = false;
  const float vAB = readPixel( outputAB, 1, 3, 3, &ok );
  REQUIRE( ok );
  CHECK( vAB == Catch::Approx( 16.25f ).margin( 1e-4f ) );

  // The SAME members and weights, declared REVERSED: weights pair with the
  // other member → (5×3 + 20×1) / 4 = 8.75. The product is a different
  // product — order is part of the ensemble identity.
  registerOrderedEnsemble( dir, "ens-ordered-ba", "member-b", "ensfw-b", 3.0,
                           "member-a", "ensfw-a", 1.0 );
  const QString outputBA = dir.filePath( QStringLiteral( "ba.tif" ) );
  ModelExecutionRequest requestBA =
    rasterRequest( input.toStdString(), outputBA.toStdString(), "ens-ordered-ba" );
  ModelExecutionResult resultBA;
  REQUIRE_NOTHROW( resultBA = sicnu::operators::runtime::runModelInference( requestBA, context ) );
  const float vBA = readPixel( outputBA, 1, 3, 3, &ok );
  REQUIRE( ok );
  CHECK( vBA == Catch::Approx( 8.75f ).margin( 1e-4f ) );
  CHECK( vBA != Catch::Approx( vAB ).margin( 1e-4f ) );

  // Provenance member arrays follow the DECLARED order, positionally
  // paired with the declared weights.
  const auto verdictAB = verifyProductAgainstModel( outputAB.toStdString(), "ens-ordered-ab" );
  REQUIRE( verdictAB.state == sicnu::operators::runtime::ProvenanceVerdict::State::Ok );
  const Json::Value &membersAB = verdictAB.provenance[ "ensemble" ][ "members" ];
  REQUIRE( membersAB.size() == 2 );
  CHECK( membersAB[ 0 ][ "identity_tag" ].asString().find( "member-a" ) == 0 );
  CHECK( membersAB[ 1 ][ "identity_tag" ].asString().find( "member-b" ) == 0 );
  CHECK( membersAB[ 0 ][ "weight" ].asDouble() == Catch::Approx( 3.0 ) );
  CHECK( membersAB[ 1 ][ "weight" ].asDouble() == Catch::Approx( 1.0 ) );

  const auto verdictBA = verifyProductAgainstModel( outputBA.toStdString(), "ens-ordered-ba" );
  REQUIRE( verdictBA.state == sicnu::operators::runtime::ProvenanceVerdict::State::Ok );
  const Json::Value &membersBA = verdictBA.provenance[ "ensemble" ][ "members" ];
  REQUIRE( membersBA.size() == 2 );
  CHECK( membersBA[ 0 ][ "identity_tag" ].asString().find( "member-b" ) == 0 );
  CHECK( membersBA[ 1 ][ "identity_tag" ].asString().find( "member-a" ) == 0 );
}

// Same contract under MEMBER CONCURRENCY: with a wider-than-member-count
// execution budget the completion order can scramble, but the provenance
// member array must still read in declaration order — a verifier diffing
// two runs of the same manifest sees identical sidecars.
TEST_CASE( "ensemble provenance member order is the declared order even when "
           "members execute concurrently",
           "[models][ensemble][order][reproducibility]" )
{
  RegistryReset reset;
  // 520 px over the 512 px default tile edge is four one-tile batches. Member
  // A cannot enter its first forward until member B has completed all four of
  // its forwards, so an implementation that records completion order sees B
  // first rather than accidentally preserving declaration order by scheduling.
  constexpr int memberForwardCount = 4;
  const auto orderGate = std::make_shared<InferenceOrderGate>();
  const ScaleProviderGuard guardA( "ensfw-a", 2.0, orderGate, memberForwardCount, false );
  const ScaleProviderGuard guardB( "ensfw-b", 0.5, orderGate, 0, true );
  QTemporaryDir dir;
  registerMember( "member-a", "ensfw-a", dir );
  registerMember( "member-b", "ensfw-b", dir );
  registerOrderedEnsemble( dir, "ens-parallel", "member-a", "ensfw-a", 3.0,
                           "member-b", "ensfw-b", 1.0,
                           /*maxConcurrentMembers*/ 2 );

  const QString input = writeConstantRaster( dir, "input.tif", 520, 2, 10.0f );
  const QString output = dir.filePath( QStringLiteral( "parallel.tif" ) );
  ModelExecutionRequest request =
    rasterRequest( input.toStdString(), output.toStdString(), "ens-parallel" );
  request.batchSizeOverride = 1;
  RSOperatorContext context;
  ModelExecutionResult result;
  REQUIRE_NOTHROW( result = sicnu::operators::runtime::runModelInference( request, context ) );

  bool ok = false;
  const float v = readPixel( output, 1, 3, 3, &ok );
  REQUIRE( ok );
  CHECK( v == Catch::Approx( 16.25f ).margin( 1e-4f ) );

  const auto verdict = verifyProductAgainstModel( output.toStdString(), "ens-parallel" );
  REQUIRE( verdict.state == sicnu::operators::runtime::ProvenanceVerdict::State::Ok );
  const Json::Value &members = verdict.provenance[ "ensemble" ][ "members" ];
  REQUIRE( members.size() == 2 );
  CHECK( members[ 0 ][ "identity_tag" ].asString().find( "member-a" ) == 0 );
  CHECK( members[ 1 ][ "identity_tag" ].asString().find( "member-b" ) == 0 );
  CHECK( verdict.provenance[ "ensemble" ][ "member_concurrency" ].asInt() == 2 );
}

// R23-B (R2 P2-2): the request-level derived collapse over the weighted
// mean must honor the ensemble product head's typed contract. Members run
// Probability mode, so the single-model engine gate never sees the derived
// request — the ensemble seam gates it before any member forward.
TEST_CASE( "ensemble derived collapse refuses non-class head contracts",
           "[models][ensemble][r23b]" )
{
  RegistryReset reset;
  const ScaleProviderGuard guardA( "enshc-a", 2.0 );
  const ScaleProviderGuard guardB( "enshc-b", 0.5 );
  QTemporaryDir dir;
  registerMember( "member-a", "enshc-a", dir );
  registerMember( "member-b", "enshc-b", dir );

  // Ensemble manifest with a typed output head carrying a non-class role —
  // same shape as registerEnsemble, plus output.heads[0].
  auto registerWithHead = [&]( const std::string &name, const std::string &role,
                               const std::string &confidence ) {
    Json::Value json( Json::objectValue );
    json["name"] = name;
    json["task"] = "segmentation";
    json["framework"] = "onnx";
    Json::Value &ensemble = json["ensemble"] = Json::Value( Json::objectValue );
    Json::Value members( Json::arrayValue );
    Json::Value a( Json::objectValue );
    a["model"] = "member-a";
    a["weight"] = 1.0;
    members.append( a );
    Json::Value b( Json::objectValue );
    b["model"] = "member-b";
    b["weight"] = 1.0;
    members.append( b );
    ensemble["members"] = members;
    Json::Value &output = json["output"] = Json::Value( Json::objectValue );
    Json::Value heads( Json::arrayValue );
    Json::Value head( Json::objectValue );
    head["name"] = "classes";
    head["role"] = role;
    head["confidence"] = confidence;
    heads.append( head );
    output["heads"] = heads;
    std::string error;
    if ( !ModelCatalog::instance().registerManifestJson(
           Json::writeString( Json::StreamWriterBuilder(), json ),
           dir.filePath( QStringLiteral( "ens/model.json" ) ).toStdString(), &error ) )
      FAIL( "ensemble '" + name + "' rejected: " + error );
  };

  const QString input = writeConstantRaster( dir, "input.tif", 32, 2, 10.0f );
  RSOperatorContext context;

  SECTION( "embedding role refuses before any member forward" )
  {
    // Replace the scale factories for this section: a refusal is only "before"
    // member execution when neither provider observes one infer() call.
    const CountingProviderGuard countingA( "enshc-a" );
    const CountingProviderGuard countingB( "enshc-b" );
    registerWithHead( "ens-role-emb", "embedding", "probability" );
    ModelExecutionRequest request =
      rasterRequest( input.toStdString(),
                     dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(), "ens-role-emb" );
    request.outputMode = RasterOutputMode::Labels;
    bool refused = false;
    try
    {
      sicnu::operators::runtime::runModelInference( request, context );
    }
    catch ( const RSOperatorError &error )
    {
      refused = error.code() == sicnu::operators::ErrorCode::InvalidInputData
                && std::string( error.message() ).find( "declares role 'embedding'" )
                     != std::string::npos;
    }
    CHECK( refused );
    CHECK( countingA.forwards->load() == 0 );
    CHECK( countingB.forwards->load() == 0 );
    CHECK( !QFile::exists( dir.filePath( QStringLiteral( "out.tif" ) ) ) );
  }

  SECTION( "a typed non-class head keeps the DEFAULT probability request running" )
  {
    // N1 regression pin (R2 confirmation): the gate is about the derived
    // collapse only — an embedding-headed ensemble writing its raw stack
    // is a legal request and must not be refused.
    registerWithHead( "ens-role-prob", "embedding", "distance" );
    ModelExecutionRequest request = rasterRequest(
      input.toStdString(), dir.filePath( QStringLiteral( "prob.tif" ) ).toStdString(),
      "ens-role-prob" );
    request.outputMode = RasterOutputMode::Probability;
    ModelExecutionResult result;
    REQUIRE_NOTHROW( result = sicnu::operators::runtime::runModelInference( request, context ) );
    CHECK( QFile::exists( dir.filePath( QStringLiteral( "prob.tif" ) ) ) );
  }

  SECTION( "segmentation head keeps the derived request running" )
  {
    registerWithHead( "ens-role-seg", "segmentation", "probability" );
    ModelExecutionRequest request = rasterRequest(
      input.toStdString(), dir.filePath( QStringLiteral( "out.tif" ) ).toStdString(),
      "ens-role-seg" );
    request.outputMode = RasterOutputMode::Labels;
    ModelExecutionResult result;
    REQUIRE_NOTHROW( result = sicnu::operators::runtime::runModelInference( request, context ) );
    CHECK( QFile::exists( dir.filePath( QStringLiteral( "out.tif" ) ) ) );
    CHECK( result.payload[ "combination" ].asString() == "weighted_mean" );
  }
}
