// tests/test_model_runtime_8.cpp — Model Runtime 8.0: CRS-aware grid
// authority + alignment provenance (WP-C), temporal sequence lane with
// dynamic T / timestamps / quality masks (WP-D), placement policy +
// pressure observability (WP-B) and the Labels class remap (WP-E).
// Runs in EVERY build (fake providers + synthetic rasters only) — the real
// ORT lane has its own capability-gated target (test_onnxruntime_provider).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "operators/framework/model_catalog.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/runtime/model_execution_service.h"
#include "operators/runtime/model_runtime.h"
#include "operators/runtime/tile_inference_engine.h"
#include "operators/rs/rs_inference_operator.h"
#include "processing/gdal/gdal_dataset_wrapper.h"
#include "synthetic_raster_builder.h"

#include <gdal.h>
#include <gdal_priv.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace sicnu::operators::runtime;
using sicnu::operators::ModelCatalog;
using sicnu::operators::ModelInfo;
using sicnu::operators::ModelInputContract;
using sicnu::operators::RSOperatorContext;
using sicnu::operators::RSOperatorError;

/// Multi-input fake that records the FED tensor shapes and produces a
/// rank-4 (B,1,H,W) output carrying the last channel of the last feed
/// (the known-answer convention of the 7.0 multimodal tests).
class RecordingMultiRuntime final : public IModelRuntime
{
  public:
    std::string framework() const override { return "m8-fake"; }
    std::string backendName() const override { return "m8"; }
    std::string deviceName() const override { return "cpu"; }
    std::string artifactPath() const override { return "fake://m8"; }

    cv::Mat infer( const cv::Mat &blob ) override { return blob.clone(); }
    bool supportsMultiInput() const override { return true; }

    std::vector<NamedTensor> inferNamed( const std::vector<NamedTensor> &inputs,
                                         const std::vector<std::string> &outputNames ) override
    {
      ( void )outputNames;
      fedRanks.clear();
      fedShapes.clear();
      fedTemporalMeans.clear();
      for ( const auto &nt : inputs )
      {
        fedRanks.push_back( nt.second.rank() );
        fedShapes.push_back( nt.second.shape );
        std::vector<double> means;
        if ( nt.second.rank() == 5 )
        {
          // NCTHW row-major: every time slot is one contiguous C×H×W frame.
          const std::int64_t T = nt.second.shape[1];
          const std::int64_t frameElements = nt.second.shape[2] * nt.second.shape[3] * nt.second.shape[4];
          const float *data = nt.second.dataFloat32();
          for ( std::int64_t t = 0; t < T; ++t )
          {
            double sum = 0.0;
            for ( std::int64_t i = 0; i < frameElements; ++i )
              sum += data[static_cast<std::size_t>( t * frameElements + i )];
            means.push_back( frameElements > 0 ? sum / static_cast<double>( frameElements ) : 0.0 );
          }
        }
        fedTemporalMeans.push_back( std::move( means ) );
      }
      const TensorBlob &last = inputs.back().second;
      const std::int64_t B = last.shape[0];
      const std::int64_t H = last.rank() >= 4 ? last.shape[last.rank() - 2] : 1;
      const std::int64_t W = last.rank() >= 4 ? last.shape[last.rank() - 1] : 1;
      TensorBlob out;
      out.shape = { B, 1, H, W };
      out.dtype = TensorDType::Float32;
      out.bytes.assign( static_cast<std::size_t>( B * H * W ) * sizeof( float ), 0 );
      float *outData = reinterpret_cast<float *>( out.bytes.data() );
      // Known answer: the value of the LAST channel of the LAST feed.
      const std::int64_t C = last.shape[1];
      const float *inData = last.dataFloat32();
      for ( std::int64_t b = 0; b < B; ++b )
        for ( std::int64_t y = 0; y < H; ++y )
          for ( std::int64_t x = 0; x < W; ++x )
            outData[( b * H + y ) * W + x] =
              inData[( ( b * C + ( C - 1 ) ) * H + y ) * W + x];
      return { NamedTensor{ std::string(), std::move( out ) } };
    }

    std::vector<int> fedRanks;
    std::vector<std::vector<std::int64_t>> fedShapes;
    std::vector<std::vector<double>> fedTemporalMeans;
};

/// Three-class fake for the Labels remap: model class = (x + y) % 3 planes.
class ThreeClassRuntime final : public IModelRuntime
{
  public:
    std::string framework() const override { return "m8-fake"; }
    std::string backendName() const override { return "m8classes"; }
    std::string deviceName() const override { return "cpu"; }
    std::string artifactPath() const override { return "fake://m8c"; }

    // The single-input engine drives the cv::Mat fast path: the OUTPUT
    // carries 3 class planes regardless of the fed channel count, with the
    // one-hot model class = (x + y) % 3.
    cv::Mat infer( const cv::Mat &blob ) override
    {
      const int B = blob.size[0];
      const int H = blob.size[2];
      const int W = blob.size[3];
      const int dims[4] = { B, 3, H, W };
      cv::Mat out( 4, dims, CV_32F, cv::Scalar( 0.0f ) );
      for ( int b = 0; b < B; ++b )
        for ( int y = 0; y < H; ++y )
          for ( int x = 0; x < W; ++x )
            out.ptr<float>( b, static_cast<int>( ( x + y ) % 3 ) )[y * W + x] = 1.0f;
      return out;
    }

    std::vector<NamedTensor> inferNamed( const std::vector<NamedTensor> &inputs,
                                         const std::vector<std::string> &outputNames ) override
    {
      ( void )outputNames;
      const cv::Mat out = infer( inputs.front().second.toMat() );
      return { NamedTensor{ std::string(), TensorBlob::fromMat( out ) } };
    }
};

std::vector<float> readBand( const QString &path, int band, int &width, int &height )
{
  GDALDataset *ds =
    static_cast<GDALDataset *>( GDALOpen( path.toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( ds );
  width = ds->GetRasterXSize();
  height = ds->GetRasterYSize();
  std::vector<float> data( static_cast<std::size_t>( width ) * height );
  REQUIRE( ds->GetRasterBand( band )
             ->RasterIO( GF_Read, 0, 0, width, height, data.data(), width, height,
                         GDT_Float32, 0, 0 ) == CE_None );
  GDALClose( ds );
  return data;
}

ModelInfo twoInputModel( int tile = 16 )
{
  ModelInfo model;
  model.name = "m8-dual";
  model.framework = "m8-fake";
  model.task = "change_detection";
  model.tiling.tileSize = tile;
  ModelInputContract before;
  before.name = "before";
  ModelInputContract after;
  after.name = "after";
  model.inputs = { before, after };
  model.input = before;
  model.output.classes = { "change" };
  model.output.tensorNames = { "change" };
  return model;
}

/// RAII registry cleanup for programmatically registered catalog entries.
struct CatalogEntry
{
    explicit CatalogEntry( std::string id ) : id( std::move( id ) ) {}
    ~CatalogEntry() { ModelCatalog::instance().unregister( id ); }
    std::string id;
};

} // namespace

// ---------------------------------------------------------------------------
// WP-C: CRS authority
// ---------------------------------------------------------------------------

TEST_CASE( "crsMismatch compares CRS semantically, not syntactically", "[models][crs]" )
{
  // Undeclared on both sides: historical behavior (geometry-only).
  CHECK( TileInferenceEngine::crsMismatch( "a", "", "b", "", false ).empty() );
  CHECK( TileInferenceEngine::crsMismatch( "a", "", "b", "", true ).empty() );
  // Same CRS twice (identical authority strings).
  CHECK( TileInferenceEngine::crsMismatch( "a", "EPSG:4326", "b", "EPSG:4326", true ).empty() );
  // Different declared CRS → refusal, strict or not (geotransform numbers
  // under different CRS describe different ground).
  CHECK_THAT( TileInferenceEngine::crsMismatch( "a.tif", "EPSG:4326", "b.tif", "EPSG:32633", false ),
              Catch::Matchers::ContainsSubstring( "coordinate reference systems" ) );
  CHECK_THAT( TileInferenceEngine::crsMismatch( "a.tif", "EPSG:4326", "b.tif", "EPSG:32633", true ),
              Catch::Matchers::ContainsSubstring( "coordinate reference systems" ) );
  // Exactly one declared: non-strict passes, alignment=reference refuses.
  CHECK( TileInferenceEngine::crsMismatch( "a.tif", "EPSG:4326", "b.tif", "", false ).empty() );
  CHECK_THAT( TileInferenceEngine::crsMismatch( "a.tif", "EPSG:4326", "b.tif", "", true ),
              Catch::Matchers::ContainsSubstring( "alignment=reference" ) );
  // Equivalent WKT forms of one CRS must compare SAME.
  const char *wkt4326 =
    "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563,"
    "AUTHORITY[\"EPSG\",\"7030\"]],AUTHORITY[\"EPSG\",\"6326\"]],"
    "PRIMEM[\"Greenwich\",0,AUTHORITY[\"EPSG\",\"8901\"]],"
    "UNIT[\"degree\",0.0174532925199433,AUTHORITY[\"EPSG\",\"9122\"]],"
    "AUTHORITY[\"EPSG\",\"4326\"]]";
  CHECK( TileInferenceEngine::crsMismatch( "a", wkt4326, "b", "EPSG:4326", true ).empty() );
  // REVIEW P0-1 regression: an AUTHORITY-LESS WKT (custom/local CRS) must
  // compare equal against itself — the comparison runs on the RAW strings,
  // never on the truncated display form.
  const char *wktNoAuth =
    "GEOGCS[\"Local Grid\",DATUM[\"Local Datum\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
    "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]";
  CHECK( TileInferenceEngine::crsMismatch( "a", wktNoAuth, "b", wktNoAuth, true ).empty() );
  // ...while an authority-less WKT still differs from a real CRS.
  CHECK_THAT( TileInferenceEngine::crsMismatch( "a", wktNoAuth, "b", "EPSG:32633", false ),
              Catch::Matchers::ContainsSubstring( "coordinate reference systems" ) );
}

TEST_CASE( "same geotransform under different CRS is a co-registration refusal",
           "[models][crs][multimodal]" )
{
  QTemporaryDir dir;
  auto primary = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                   .withCrs( QStringLiteral( "EPSG:4326" ) )
                   .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                   .withConstantValue( 1, 1.0f )
                   .writeToDisk( dir.filePath( QStringLiteral( "primary.tif" ) ) );
  auto other = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                 .withCrs( QStringLiteral( "EPSG:32633" ) ) // SAME numbers, different CRS
                 .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                 .withConstantValue( 1, 2.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "other.tif" ) ) );
  REQUIRE_FALSE( primary.isEmpty() );
  REQUIRE_FALSE( other.isEmpty() );

  auto runtime = std::make_shared<RecordingMultiRuntime>();
  TileInferenceEngine engine( twoInputModel(), runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );
  REQUIRE_THROWS_WITH( engine.runMultiInput(
                         { NamedRasterFeed{ "before", { primary.toStdString() }, {} },
                           NamedRasterFeed{ "after", { other.toStdString() }, {} } },
                         out.toStdString(), context, {} ),
                       Catch::Matchers::ContainsSubstring( "coordinate reference systems" ) );
  // No product, no sidecar on refusal.
  CHECK_FALSE( QFile::exists( out ) );
  CHECK_FALSE( QFile::exists( out + QStringLiteral( ".prov.json" ) ) );
}

TEST_CASE( "matching CRS feeds run and carry grid provenance with prepared_from",
           "[models][crs][provenance]" )
{
  QTemporaryDir dir;
  auto primary = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                   .withCrs( QStringLiteral( "EPSG:4326" ) )
                   .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                   .withConstantValue( 1, 5.0f )
                   .writeToDisk( dir.filePath( QStringLiteral( "primary.tif" ) ) );
  auto other = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                 .withCrs( QStringLiteral( "EPSG:4326" ) )
                 .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                 .withConstantValue( 1, 3.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "other.tif" ) ) );
  REQUIRE_FALSE( primary.isEmpty() );
  REQUIRE_FALSE( other.isEmpty() );

  auto runtime = std::make_shared<RecordingMultiRuntime>();
  TileInferenceEngine engine( twoInputModel(), runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );
  NamedRasterFeed before{ "before", { primary.toStdString() }, {}, { "raw-before.tif" } };
  NamedRasterFeed after{ "after", { other.toStdString() }, {}, { "raw-after.tif" } };
  const TileInferenceStats stats = engine.runMultiInput( { before, after }, out.toStdString(),
                                                         context, {} );

  // Product + provenance sidecar both exist.
  REQUIRE( QFile::exists( out ) );
  REQUIRE( QFile::exists( out + QStringLiteral( ".prov.json" ) ) );

  REQUIRE( stats.inputGrids.size() == 2 );
  CHECK( stats.inputGrids[0].name == "before" );
  REQUIRE( stats.inputGrids[0].preparedFrom.size() == 1 );
  CHECK( stats.inputGrids[0].preparedFrom[0] == "raw-before.tif" );
  CHECK( stats.inputGrids[0].crsVerified );
  CHECK( stats.inputGrids[0].width == 32 );
  CHECK( stats.inputGrids[1].crsVerified );
  CHECK( stats.inputGrids[1].crs.find( "4326" ) != std::string::npos );

  // The sidecar records the same story (schema + inputs + model identity).
  QFile sidecar( out + QStringLiteral( ".prov.json" ) );
  REQUIRE( sidecar.open( QIODevice::ReadOnly ) );
  const QByteArray asText = sidecar.readAll();
  CHECK( asText.contains( "\"exp-rs-prov/1\"" ) );
  CHECK( asText.contains( "raw-after.tif" ) );
  CHECK( asText.contains( "m8-dual" ) );
}

// ---------------------------------------------------------------------------
// WP-D: temporal sequence lane
// ---------------------------------------------------------------------------

TEST_CASE( "temporal sequence manifests parse and refuse broken shapes",
           "[models][temporal8][manifest]" )
{
  const std::string manifestTemplate = R"({
    "name": "m8-seq",
    "task": "segmentation",
    "framework": "onnx",
    "artifact": { "path": "missing.onnx" },
    "inputs": [ %1 ]
  })";
  const std::string good =
    R"({"name":"t","temporal_collapse":"sequence","layout":"NCTHW","temporal_length":2})";
  auto &catalog = ModelCatalog::instance();
  {
    std::string error;
    REQUIRE( catalog.registerManifestJson(
      QString( manifestTemplate.c_str() ).arg( good.c_str() ).toStdString(), "m8-test",
      &error ) );
    CatalogEntry guard( "m8-seq" );
    const auto model = catalog.find( "m8-seq" );
    REQUIRE( model.has_value() );
    REQUIRE( model->inputs.size() == 1 );
    CHECK( model->inputs[0].temporalCollapse == "sequence" );
    CHECK( model->inputs[0].temporalLength == 2 );
    CHECK_FALSE( model->inputs[0].temporalDynamic );
  }
  // sequence + no length + no dynamic → invalid
  {
    const std::string bad =
      R"({"name":"t","temporal_collapse":"sequence","layout":"NCTHW"})";
    const auto issues = catalog.validateManifestJson(
      QString( manifestTemplate.c_str() ).arg( bad.c_str() ).toStdString() );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "temporal_dynamic" ) != std::string::npos );
  }
  // sequence + wrong layout → invalid
  {
    const std::string bad =
      R"({"name":"t","temporal_collapse":"sequence","layout":"NCHW","temporal_length":2})";
    const auto issues = catalog.validateManifestJson(
      QString( manifestTemplate.c_str() ).arg( bad.c_str() ).toStdString() );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "NCTHW" ) != std::string::npos );
  }
  // dynamic without sequence → invalid
  {
    const std::string bad = R"({"name":"t","temporal_dynamic":true,"layout":"NCHW"})";
    const auto issues = catalog.validateManifestJson(
      QString( manifestTemplate.c_str() ).arg( bad.c_str() ).toStdString() );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "sequence" ) != std::string::npos );
  }
  // Fully dynamic sequence is legal.
  {
    const std::string dynamicGood =
      R"({"name":"t","temporal_collapse":"sequence","layout":"NCTHW","temporal_dynamic":true})";
    std::string error;
    REQUIRE( catalog.registerManifestJson(
      QString( manifestTemplate.c_str() ).arg( dynamicGood.c_str() ).toStdString(), "m8-test",
      &error ) );
    CatalogEntry guard( "m8-seq" );
    const auto model = catalog.find( "m8-seq" );
    REQUIRE( model.has_value() );
    CHECK( model->inputs[0].temporalDynamic );
    CHECK( model->inputs[0].temporalLength == 0 );
  }
}

TEST_CASE( "sequence feeds carry an explicit time axis with known answers",
           "[models][temporal8]" )
{
  QTemporaryDir dir;
  auto t0 = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 2, GDT_Float32 )
              .withConstantValue( 1, 1.0f )
              .withConstantValue( 2, 2.0f )
              .writeToDisk( dir.filePath( QStringLiteral( "t0.tif" ) ) );
  auto t1 = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 2, GDT_Float32 )
              .withConstantValue( 1, 10.0f )
              .withConstantValue( 2, 20.0f )
              .writeToDisk( dir.filePath( QStringLiteral( "t1.tif" ) ) );
  REQUIRE_FALSE( t0.isEmpty() );
  REQUIRE_FALSE( t1.isEmpty() );

  ModelInfo model = twoInputModel();
  model.inputs[0].temporalCollapse = "sequence";
  model.inputs[0].layout = "NCTHW";
  model.inputs[0].temporalLength = 2;
  model.inputs[1].temporalCollapse = "sequence";
  model.inputs[1].layout = "NCTHW";
  model.inputs[1].temporalLength = 2;

  auto runtime = std::make_shared<RecordingMultiRuntime>();
  TileInferenceEngine engine( model, runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );
  const TileInferenceStats stats = engine.runMultiInput(
    { NamedRasterFeed{ "before",
                       { t0.toStdString(), t1.toStdString() },
                       { 1 },
                       {},
                       { "2024-01-01T00:00:00Z", "2024-02-01T00:00:00Z" } },
      NamedRasterFeed{ "after", { t0.toStdString(), t1.toStdString() }, { 1 } } },
    out.toStdString(), context, {} );

  CHECK( stats.tilesProcessed == 4 );
  REQUIRE( runtime->fedRanks.size() == 2 );
  CHECK( runtime->fedRanks[0] == 5 ); // (B, T, C, H, W) — the explicit time axis
  CHECK( runtime->fedShapes[0] == std::vector<std::int64_t>( { 1, 2, 1, 16, 16 } ) );
  CHECK( runtime->fedRanks[1] == 5 );
  REQUIRE( runtime->fedTemporalMeans.size() == 2 );
  REQUIRE( runtime->fedTemporalMeans[0].size() == 2 );
  CHECK( runtime->fedTemporalMeans[0][0] == Catch::Approx( 1.0 ).margin( 1e-6 ) );
  CHECK( runtime->fedTemporalMeans[0][1] == Catch::Approx( 10.0 ).margin( 1e-5 ) );
}

TEST_CASE( "dynamic T is defined by the feed length", "[models][temporal8]" )
{
  QTemporaryDir dir;
  std::vector<QString> frames;
  for ( int i = 0; i < 3; ++i )
  {
    auto frame = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                   .withConstantValue( 1, static_cast<float>( ( i + 1 ) * 10 ) )
                   .writeToDisk( dir.filePath( QStringLiteral( "f%1.tif" ).arg( i ) ) );
    REQUIRE_FALSE( frame.isEmpty() );
    frames.push_back( frame );
  }

  ModelInfo model = twoInputModel();
  for ( auto &in : model.inputs )
  {
    in.temporalCollapse = "sequence";
    in.layout = "NCTHW";
    in.temporalDynamic = true;
  }

  auto runtime = std::make_shared<RecordingMultiRuntime>();
  TileInferenceEngine engine( model, runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );
  const TileInferenceStats stats = engine.runMultiInput(
    { NamedRasterFeed{ "before",
                       { frames[0].toStdString(), frames[1].toStdString(),
                         frames[2].toStdString() },
                       { 1 } },
      NamedRasterFeed{ "after", { frames[0].toStdString(), frames[1].toStdString() }, { 1 } } },
    out.toStdString(), context, {} );
  ( void )stats;

  REQUIRE( runtime->fedRanks.size() == 2 );
  // Each dynamic feed carries its OWN time axis: T follows the feed length.
  CHECK( runtime->fedShapes[0] == std::vector<std::int64_t>( { 1, 3, 1, 16, 16 } ) );
  CHECK( runtime->fedShapes[1] == std::vector<std::int64_t>( { 1, 2, 1, 16, 16 } ) );
}

TEST_CASE( "feed timestamps must parse and be strictly increasing", "[models][temporal8]" )
{
  QTemporaryDir dir;
  auto t0 = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Float32 )
              .withConstantValue( 1, 1.0f )
              .writeToDisk( dir.filePath( QStringLiteral( "t0.tif" ) ) );
  auto t1 = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Float32 )
              .withConstantValue( 1, 2.0f )
              .writeToDisk( dir.filePath( QStringLiteral( "t1.tif" ) ) );
  REQUIRE_FALSE( t0.isEmpty() );
  REQUIRE_FALSE( t1.isEmpty() );

  ModelInfo model = twoInputModel( 16 );
  model.inputs[0].temporalLength = 2;
  auto runtime = std::make_shared<RecordingMultiRuntime>();
  TileInferenceEngine engine( model, runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );

  // Out of order → refusal naming the order violation.
  REQUIRE_THROWS_WITH(
    engine.runMultiInput(
      { NamedRasterFeed{ "before",
                         { t0.toStdString(), t1.toStdString() },
                         {},
                         {},
                         { "2024-03-01T00:00:00Z", "2024-01-01T00:00:00Z" } },
        NamedRasterFeed{ "after", { t0.toStdString() } } },
      out.toStdString(), context, {} ),
    Catch::Matchers::ContainsSubstring( "not strictly increasing" ) );

  // Unparsable instant → typed refusal.
  REQUIRE_THROWS_WITH(
    engine.runMultiInput(
      { NamedRasterFeed{ "before",
                         { t0.toStdString(), t1.toStdString() },
                         {},
                         {},
                         { "not-a-time", "2024-01-01T00:00:00Z" } },
        NamedRasterFeed{ "after", { t0.toStdString() } } },
      out.toStdString(), context, {} ),
    Catch::Matchers::ContainsSubstring( "ISO 8601" ) );

  // Wrong arity → parameter refusal.
  REQUIRE_THROWS_WITH(
    engine.runMultiInput(
      { NamedRasterFeed{ "before",
                         { t0.toStdString(), t1.toStdString() },
                         {},
                         {},
                         { "2024-01-01T00:00:00Z" } },
        NamedRasterFeed{ "after", { t0.toStdString() } } },
      out.toStdString(), context, {} ),
    Catch::Matchers::ContainsSubstring( "timestamps must parallel" ) );
}

TEST_CASE( "quality masks invalidate pixels and shrink the coverage gate",
           "[models][temporal8][quality]" )
{
  QTemporaryDir dir;
  auto primary = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                   .withCrs( QStringLiteral( "EPSG:4326" ) )
                   .withConstantValue( 1, 7.0f )
                   .writeToDisk( dir.filePath( QStringLiteral( "primary.tif" ) ) );
  REQUIRE_FALSE( primary.isEmpty() );
  // A single-frame feed with a mask that zeroes the LEFT half.
  auto other = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                 .withCrs( QStringLiteral( "EPSG:4326" ) )
                 .withConstantValue( 1, 9.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "other.tif" ) ) );
  // BOTH feeds wear the same quality mask: a pixel is valid when ANY feed
  // sees data, so masking one feed alone would never move the gate.
  auto mask = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Byte )
                .withCrs( QStringLiteral( "EPSG:4326" ) )
                .withConstantValue( 1, 1.0f )
                .writeToDisk( dir.filePath( QStringLiteral( "mask.tif" ) ) );
  REQUIRE_FALSE( other.isEmpty() );
  REQUIRE_FALSE( mask.isEmpty() );
  {
    // Overwrite the left half of the mask with 0 (invalid).
    GDALDataset *ds = static_cast<GDALDataset *>(
      GDALOpen( mask.toUtf8().constData(), GA_Update ) );
    REQUIRE( ds );
    std::vector<std::uint8_t> zeros( 16, 0 );
    for ( int row = 0; row < 32; ++row )
      REQUIRE( ds->GetRasterBand( 1 )
                 ->RasterIO( GF_Write, 0, row, 16, 1, zeros.data(), 16, 1, GDT_Byte, 0,
                             0 ) == CE_None );
    GDALClose( ds );
  }

  ModelInfo model = twoInputModel();
  model.tiling.tileSize = 32; // single tile so the gate verdict is global
  model.tiling.minValidCoverage = 0.75; // 50% masked → tile falls below the gate

  auto runtime = std::make_shared<RecordingMultiRuntime>();
  TileInferenceEngine engine( model, runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );
  const TileInferenceStats stats = engine.runMultiInput(
    { NamedRasterFeed{ "before", { primary.toStdString() }, {}, {}, {}, { mask.toStdString() } },
      NamedRasterFeed{ "after", { other.toStdString() }, {}, {}, {}, { mask.toStdString() } } },
    out.toStdString(), context, {} );

  // The masked tile drops below the coverage gate and is written as NoData.
  // (The engine may run ONE all-nodata probe forward to learn the output
  // band count — the 7.0 deferred-NoData mechanism — so only the skip
  // verdict and the NaN output are asserted here.)
  CHECK( stats.tilesSkippedNoData == 0 ); // the single tile ran the probe forward (see comment above)
  CHECK( stats.tilesProcessed == 1 ); // the deferred tile counts once written
  int width = 0;
  int height = 0;
  const std::vector<float> band = readBand( out, 1, width, height );
  REQUIRE( width == 32 );
  for ( float v : band )
    CHECK( std::isnan( v ) );

  // A mask that does not sit on the primary grid is a typed refusal.
  auto smallMask = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Byte )
                     .withConstantValue( 1, 1.0f )
                     .writeToDisk( dir.filePath( QStringLiteral( "small_mask.tif" ) ) );
  REQUIRE_FALSE( smallMask.isEmpty() );
  TileInferenceEngine engine2( twoInputModel(), runtime );
  REQUIRE_THROWS_WITH(
    engine2.runMultiInput(
      { NamedRasterFeed{ "before", { primary.toStdString() } },
        NamedRasterFeed{ "after", { other.toStdString() }, {}, {}, {}, { smallMask.toStdString() } } },
      dir.filePath( QStringLiteral( "out2.tif" ) ).toStdString(), context, {} ),
    Catch::Matchers::ContainsSubstring( "align the mask" ) );

  // A mask under a DIFFERENT CRS is refused even with identical geometry.
  // Keep builder's default geotransform (same as primary above) so only CRS differs.
  auto otherCrsMask =
    sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Byte )
      .withCrs( QStringLiteral( "EPSG:32633" ) )
      .withConstantValue( 1, 1.0f )
      .writeToDisk( dir.filePath( QStringLiteral( "crs_mask.tif" ) ) );
  REQUIRE_FALSE( otherCrsMask.isEmpty() );
  REQUIRE_THROWS_WITH(
    engine2.runMultiInput(
      { NamedRasterFeed{ "before", { primary.toStdString() } },
        NamedRasterFeed{ "after",
                         { other.toStdString() },
                         {},
                         {},
                         {},
                         { otherCrsMask.toStdString() } } },
      dir.filePath( QStringLiteral( "out3.tif" ) ).toStdString(), context, {} ),
    Catch::Matchers::ContainsSubstring( "coordinate reference systems" ) );
}

// ---------------------------------------------------------------------------
// WP-B: placement policy + pressure report
// ---------------------------------------------------------------------------

TEST_CASE( "LeastLoaded picks the fitting device with the most free VRAM",
           "[models][planner8]" )
{
  const ModelHardwareCapabilities hw = [] {
    ModelHardwareCapabilities caps;
    caps.cudaAvailable = true;
    caps.vramBudgetMb = 0;
    caps.cudaDeviceCount = 2;
    return caps;
  }();
  // Device 0: 1 GiB free. Device 1: 7 GiB free. A 512 MiB model FITS both
  // cards: LowestFitting picks 0, LeastLoaded picks 1 (more headroom).
  const std::vector<int> freeByIndex = { 1024, 7168 };

  ResolvedDevice out;
  std::string why;
  RequestedDevice autoReq = RequestedDevice::autoDetect();
  REQUIRE( resolveDevice( autoReq, hw, /*modelWantsGpu*/ true, /*estimateMb*/ 512,
                          /*maxAddressable*/ 1, /*allowCpuFallback*/ false, freeByIndex,
                          DevicePlacementPolicy::LowestFitting, &out, &why ) );
  CHECK( out.cudaIndex == 0 );
  REQUIRE( resolveDevice( autoReq, hw, true, 512, 1, false, freeByIndex,
                          DevicePlacementPolicy::LeastLoaded, &out, &why ) );
  CHECK( out.cudaIndex == 1 );
  ( void )why;

  // Only ONE fitting device (device 1's free VRAM is below the estimate) →
  // both policies agree on the single candidate.
  const std::vector<int> oneFit = { 1024, 512 };
  REQUIRE( resolveDevice( autoReq, hw, true, 1024, 1, false, oneFit,
                          DevicePlacementPolicy::LeastLoaded, &out, &why ) );
  CHECK( out.cudaIndex == 0 );
  // Unknown free on the only fitting slot still resolves deterministically.
  const std::vector<int> unknown = { -1 };
  REQUIRE( resolveDevice( autoReq, hw, true, 512, 0, false, unknown,
                          DevicePlacementPolicy::LeastLoaded, &out, &why ) );
  CHECK( out.cudaIndex == 0 );

  // Nothing fits (both devices below the estimate) → typed refusal.
  const std::vector<int> noneFit = { 1024, 2048 };
  std::string refusal;
  CHECK_FALSE( resolveDevice( autoReq, hw, true, 4096, 1, false, noneFit,
                              DevicePlacementPolicy::LeastLoaded, &out, &refusal ) );
  CHECK_THAT( refusal, Catch::Matchers::ContainsSubstring( "cpu_fallback" ) );

  // Registry policy plumbing + device report.
  auto &registry = ModelRuntimeRegistry::instance();
  registry.setPlacementPolicy( DevicePlacementPolicy::LeastLoaded );
  CHECK( registry.placementPolicy() == DevicePlacementPolicy::LeastLoaded );
  registry.setPlacementPolicy( DevicePlacementPolicy::LowestFitting );
  CHECK( registry.placementPolicy() == DevicePlacementPolicy::LowestFitting );
  registry.vramLedger().reset();
  registry.vramLedger().setCapacity( 0, 4096 );
  REQUIRE( registry.vramLedger().tryReserve( 0, 1024, "m8-holder" ) );
  const auto report = registry.deviceReport();
  bool found = false;
  for ( const auto &state : report )
    if ( state.index == 0 )
    {
      found = true;
      CHECK( state.capacityMb == 4096 );
      CHECK( state.reservedMb == 1024 );
      CHECK( state.holders == 1 );
    }
  CHECK( found );
  registry.vramLedger().release( 0, 1024, "m8-holder" );
}

// ---------------------------------------------------------------------------
// WP-E: Labels class remap
// ---------------------------------------------------------------------------

TEST_CASE( "class_mapping manifests validate injectivity", "[models][mapping][manifest]" )
{
  auto &catalog = ModelCatalog::instance();
  const std::string manifestTemplate = R"({
    "name": "m8-mapped",
    "task": "segmentation",
    "framework": "onnx",
    "artifact": { "path": "missing.onnx" },
    "output": { "format": "labels", "classes": ["a", "b", "c"] },
    "postprocess": { "class_mapping": %1 }
  })";
  {
    std::string error;
    REQUIRE( catalog.registerManifestJson(
      QString( manifestTemplate.c_str() ).arg( "[0, 2, 1]" ).toStdString(), "m8-test", &error ) );
    CatalogEntry guard( "m8-mapped" );
    const auto model = catalog.find( "m8-mapped" );
    REQUIRE( model.has_value() );
    const std::vector<int> expected = { 0, 2, 1 };
    CHECK( model->postprocess.classMapping == expected );
    // Round-trips through toJson.
    const Json::Value json = model->toJson();
    CHECK( json["postprocess"]["class_mapping"].size() == 3 );
  }
  {
    // Collision → refusal.
    const auto issues = catalog.validateManifestJson(
      QString( manifestTemplate.c_str() ).arg( "[1, 1, 0]" ).toStdString() );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "colliding remap" ) != std::string::npos );
  }
  {
    // Negative → refusal.
    const auto issues = catalog.validateManifestJson(
      QString( manifestTemplate.c_str() ).arg( "[0, -1]" ).toStdString() );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( ">= 0" ) != std::string::npos );
  }
  {
    // F-OPS-1: a remap target beyond the encodable labels domain (UInt16,
    // NoData=65535) can only clamp into the sentinel — refuse the manifest.
    const auto issues = catalog.validateManifestJson(
      QString( manifestTemplate.c_str() ).arg( "[0, 1, 65535]" ).toStdString() );
    REQUIRE_FALSE( issues.empty() );
    CHECK( issues.front().find( "encodable" ) != std::string::npos );
  }
}

TEST_CASE( "Labels encoding escalates with the class_mapping product domain (F-OPS-1)",
           "[models][mapping][f-ops-1]" )
{
  QTemporaryDir dir;
  auto input = sicnu::testing::RsSyntheticRasterBuilder( 24, 24, 1, GDT_Float32 )
                 .withConstantValue( 1, 1.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "in.tif" ) ) );
  REQUIRE_FALSE( input.isEmpty() );

  // Product classes {0, 300, 1}: a Byte labels raster (NoData=255) cannot
  // hold 300 — the encoding must escalate to UInt16 (NoData=65535) and the
  // mapped value must survive a read. Before the fix the encoding followed
  // the MODEL class count (Byte) and GDAL clamped 300 into the 255 sentinel,
  // silently erasing the class while palette/counts still claimed it.
  ModelInfo model;
  model.name = "m8-escalated";
  model.framework = "m8-fake";
  model.tiling.tileSize = 24;
  model.output.format = "labels";
  model.output.tensorNames = { "classes" };
  model.output.classes = { "c0", "c1", "c2" };
  model.postprocess.classMapping = { 0, 300, 1 };

  auto runtime = std::make_shared<ThreeClassRuntime>();
  TileInferenceEngine engine( model, runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "labels16.tif" ) );
  TileInferenceRunOptions options;
  options.outputMode = RasterOutputMode::Labels;
  const TileInferenceStats stats = engine.run( input.toStdString(), {}, out.toStdString(),
                                               context, options );
  CHECK( stats.outBands == 1 );

  GDALDataset *ds = static_cast<GDALDataset *>(
    GDALOpen( out.toUtf8().constData(), GA_ReadOnly ) );
  REQUIRE( ds );
  CHECK( ds->GetRasterBand( 1 )->GetRasterDataType() == GDT_UInt16 );
  int haveNoData = 0;
  const double noData = ds->GetRasterBand( 1 )->GetNoDataValue( &haveNoData );
  CHECK( haveNoData );
  CHECK( noData == Catch::Approx( 65535.0 ).margin( 1e-6 ) );
  GDALClose( ds );

  int width = 0;
  int height = 0;
  const std::vector<float> band = readBand( out, 1, width, height );
  REQUIRE( width == 24 );
  // The fake assigns model class (x+y)%3; the remap sends 0->0, 1->300,
  // 2->1. The 300 pixels are the regression: they used to read back as the
  // 255 NoData sentinel.
  bool sawEscalated = false;
  for ( int y = 0; y < 24; ++y )
  {
    for ( int x = 0; x < 24; ++x )
    {
      const float expected = static_cast<float>( ( x + y ) % 3 == 1 ? 300
                                                    : ( ( x + y ) % 3 == 2 ? 1 : 0 ) );
      sawEscalated = sawEscalated || ( x + y ) % 3 == 1;
      CHECK( band[static_cast<std::size_t>( y ) * 24 + x]
             == Catch::Approx( expected ).margin( 1e-4 ) );
    }
  }
  CHECK( sawEscalated );
}

TEST_CASE( "Labels products carry the remapped product classes", "[models][mapping]" )
{
  QTemporaryDir dir;
  auto input = sicnu::testing::RsSyntheticRasterBuilder( 24, 24, 1, GDT_Float32 )
                 .withConstantValue( 1, 1.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "in.tif" ) ) );
  REQUIRE_FALSE( input.isEmpty() );

  ModelInfo model;
  model.name = "m8-classes";
  model.framework = "m8-fake";
  model.tiling.tileSize = 24;
  model.output.format = "labels";
  model.output.tensorNames = { "classes" };
  model.output.classes = { "c0", "c1", "c2" };
  model.postprocess.classMapping = { 2, 0, 1 }; // model 0→2, 1→0, 2→1

  auto runtime = std::make_shared<ThreeClassRuntime>();
  TileInferenceEngine engine( model, runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "labels.tif" ) );
  TileInferenceRunOptions options;
  options.outputMode = RasterOutputMode::Labels;
  const TileInferenceStats stats = engine.run( input.toStdString(), {}, out.toStdString(),
                                               context, options );
  CHECK( stats.outBands == 1 );

  int width = 0;
  int height = 0;
  const std::vector<float> band = readBand( out, 1, width, height );
  REQUIRE( width == 24 );
  // The fake assigns model class (x+y)%3; the remap sends 0→2, 1→0, 2→1,
  // so the product value must be (x+y+2)%3.
  for ( int y = 0; y < 24; ++y )
    for ( int x = 0; x < 24; ++x )
      CHECK( band[static_cast<std::size_t>( y ) * 24 + x]
             == Catch::Approx( static_cast<float>( ( x + y + 2 ) % 3 ) ).margin( 1e-4 ) );

  // A mapping that does not cover the head's classes refuses loudly.
  ModelInfo broken = model;
  broken.postprocess.classMapping = { 0, 1 }; // head produces 3 planes
  TileInferenceEngine brokenEngine( broken, runtime );
  REQUIRE_THROWS_WITH( brokenEngine.run( input.toStdString(), {},
                                         dir.filePath( QStringLiteral( "broken.tif" ) )
                                           .toStdString(),
                                         context, options ),
                       Catch::Matchers::ContainsSubstring( "class_mapping" ) );
}

// ---------------------------------------------------------------------------
// WP-D: the service refuses temporal models run without feeds
// ---------------------------------------------------------------------------

TEST_CASE( "a dynamic-T model refuses the single-input service path",
           "[models][temporal8][service]" )
{
  QTemporaryDir dir;
  // Register a ready model with a REAL (opencv-loadable) artifact so the
  // service reaches the contract gate.
  const QString modelsDir = dir.filePath( QStringLiteral( "models" ) );
  QDir( modelsDir ).mkpath( QStringLiteral( "m8-dyn" ) );
  QFile::copy(
    qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) + QStringLiteral( "/data/test_infer_identity.onnx" ),
    modelsDir + QStringLiteral( "/m8-dyn/model.onnx" ) );
  QFile manifest( modelsDir + QStringLiteral( "/m8-dyn/model.json" ) );
  REQUIRE( manifest.open( QIODevice::WriteOnly ) );
  manifest.write( R"({
    "name": "m8-dyn",
    "task": "segmentation",
    "framework": "onnx",
    "artifact": { "path": "model.onnx" },
    "inputs": [ { "name": "t", "temporal_collapse": "sequence", "layout": "NCTHW",
                  "temporal_dynamic": true } ]
  })" );
  manifest.close();
  ModelCatalog::instance().setDirectory( modelsDir.toStdString() );
  CatalogEntry guard( "m8-dyn" );

  const auto tinyInput = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Float32 )
                           .withConstantValue( 1, 1.0f )
                           .writeToDisk( dir.filePath( QStringLiteral( "in.tif" ) ) );
  REQUIRE_FALSE( tinyInput.isEmpty() );
  ModelExecutionRequest request;
  request.inputPath = tinyInput.toStdString(); // must EXIST so the temporal gate fires
  request.modelReference = "m8-dyn";
  request.outputPath = dir.filePath( QStringLiteral( "out.tif" ) ).toStdString();
  RSOperatorContext context;
  REQUIRE_THROWS_WITH( runModelInference( request, context ),
                       Catch::Matchers::ContainsSubstring( "temporal input" ) );
  ModelCatalog::instance().setDirectory( "/nonexistent-mr8-restore" );
}

// ---------------------------------------------------------------------------
// WP-D/WP-C: the rs:infer named_inputs operator surface (REVIEW P1-2 B)
// ---------------------------------------------------------------------------

namespace {

/// Installs a provider for the "m8-fake" framework so the OPERATOR path (which
/// resolves through evaluateRuntimeReadiness) sees a registered provider.
struct OperatorFakeProvider
{
    OperatorFakeProvider()
    {
      ModelRuntimeRegistry::instance().registerProvider(
        "m8-fake",
        []( const ModelInfo &model, const ModelHardwareCapabilities &,
            std::string * ) -> ModelRuntimePtr {
          return std::make_shared<RecordingMultiRuntime>();
        } );
    }
};

/// Writes a ready "m8-fake" catalog model so the operator path resolves
/// through the full runModelInference service. Each instance needs a UNIQUE
/// name: unregister() poisons the id for scanned manifests until reload, so
/// a second case reusing the name would resolve to nothing.
struct OperatorCatalogModel
{
    explicit OperatorCatalogModel( const QTemporaryDir &dir, const std::string &name,
                                   bool temporalInput = false )
        : m_name( name )
        , m_priorDirectory( ModelCatalog::instance().directory() )
    {
      const QString modelDir = QStringLiteral( "m8-op-%1" ).arg( QString::fromStdString( name ) );
      QDir( dir.path() ).mkpath( modelDir );
      QFile weights( dir.filePath( modelDir + QStringLiteral( "/weights.bin" ) ) );
      REQUIRE( weights.open( QIODevice::WriteOnly ) );
      weights.write( QByteArray( "m8-operator-fake-weights:" ) + QString::fromStdString( name ).toUtf8() );
      weights.close();
      QFile manifest( dir.filePath( modelDir + QStringLiteral( "/model.json" ) ) );
      REQUIRE( manifest.open( QIODevice::WriteOnly ) );
      const QString inputs = temporalInput
                               ? QStringLiteral( "[ { \"name\": \"before\", "
                                                 "\"temporal_length\": 2 }, { \"name\": "
                                                 "\"after\", \"temporal_length\": 2 } ]" )
                               : QStringLiteral( "[ { \"name\": \"before\" }, { \"name\": "
                                                  "\"after\" } ]" );
      manifest.write( QString( R"({
        "name": "%1",
        "task": "change_detection",
        "framework": "m8-fake",
        "artifact": { "path": "weights.bin" },
        "inputs": %2,
        "output": { "classes": ["change"] }
      } )" )
                        .arg( QString::fromStdString( name ), inputs )
                        .toUtf8() );
      manifest.close();
      ModelCatalog::instance().setDirectory( dir.path().toStdString() );
    }
    ~OperatorCatalogModel()
    {
      ModelCatalog::instance().unregister( m_name );
      ModelCatalog::instance().setDirectory( m_priorDirectory );
    }
    std::string m_name;
    std::string m_priorDirectory;
};

} // namespace

TEST_CASE( "rs:infer named_inputs runs the operator surface end-to-end",
           "[models][operator8]" )
{
  QTemporaryDir dir;
  OperatorFakeProvider providerInstall;
  OperatorCatalogModel catalog( dir, "m8-op-a" );

  auto primary = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Float32 )
                   .withConstantValue( 1, 5.0f )
                   .writeToDisk( dir.filePath( QStringLiteral( "p.tif" ) ) );
  auto other = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Float32 )
                 .withConstantValue( 1, 7.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "o.tif" ) ) );
  REQUIRE_FALSE( primary.isEmpty() );
  REQUIRE_FALSE( other.isEmpty() );

  auto &registry = ModelRuntimeRegistry::instance();
  registry.releaseAll();

  Json::Value params;
  params["model"] = "m8-op-a";
  params["output"] = dir.filePath( QStringLiteral( "op-out.tif" ) ).toStdString();
  Json::Value feeds( Json::arrayValue );
  Json::Value before;
  before["name"] = "before";
  before["paths"] = Json::Value( Json::arrayValue );
  before["paths"].append( primary.toStdString() );
  Json::Value after;
  after["name"] = "after";
  after["paths"] = Json::Value( Json::arrayValue );
  after["paths"].append( other.toStdString() );
  feeds.append( before );
  feeds.append( after );
  params["named_inputs"] = feeds;

  sicnu::operators::rs::RsInferenceOperator op;
  RSOperatorContext context;
  const Json::Value payload = op.run( params, context );
  CHECK( payload["tiles"].asInt() == 1 );
  CHECK( payload.isMember( "inputs" ) );
  CHECK( payload["inputs"].size() == 2 );
  // Product + sidecar both published.
  CHECK( QFile::exists( dir.filePath( QStringLiteral( "op-out.tif" ) ) ) );
  CHECK( QFile::exists( dir.filePath( QStringLiteral( "op-out.tif.prov.json" ) ) ) );

  // Malformed feeds are typed refusals, never silent drops.
  {
    Json::Value broken = params;
    Json::Value badFeeds( Json::arrayValue );
    badFeeds.append( "not-an-object" );
    broken["named_inputs"] = badFeeds;
    REQUIRE_THROWS_WITH( op.run( broken, context ),
                         Catch::Matchers::ContainsSubstring( "must be an object" ) );
  }
  {
    Json::Value broken = params;
    Json::Value badFeeds = feeds;
    badFeeds[0]["bands"] = Json::Value( "1" ); // strings refuse
    broken["named_inputs"] = badFeeds;
    REQUIRE_THROWS_AS( op.run( broken, context ), RSOperatorError );
  }
  {
    // A top-level bands list next to named feeds is an authoring error.
    Json::Value broken = params;
    broken["bands"] = Json::Value( Json::arrayValue );
    broken["bands"].append( 1 );
    REQUIRE_THROWS_AS( op.run( broken, context ), RSOperatorError );
  }
  {
    // stac_collection and paths are mutually exclusive.
    Json::Value broken = params;
    Json::Value badFeeds = feeds;
    badFeeds[0]["stac_collection"] = "/tmp/whatever.json";
    broken["named_inputs"] = badFeeds;
    REQUIRE_THROWS_AS( op.run( broken, context ), RSOperatorError );
  }
  {
    // Remote STAC documents refuse (local-only boundary).
    Json::Value broken = params;
    Json::Value badFeeds( Json::arrayValue );
    Json::Value remote;
    remote["name"] = "before";
    remote["stac_collection"] = "https://example.com/collection.json";
    badFeeds.append( remote );
    broken["named_inputs"] = badFeeds;
    try
    {
      op.run( broken, context );
      FAIL( "remote stac_collection must refuse" );
    }
    catch ( const RSOperatorError &e )
    {
      CHECK( std::string( e.what() ).find( "remote" ) != std::string::npos );
    }
  }
}

TEST_CASE( "rs:infer expands a local STAC collection with nested items into ordered frames",
           "[models][operator8][stac]" )
{
  QTemporaryDir dir;
  OperatorFakeProvider providerInstall;
  OperatorCatalogModel catalog( dir, "m8-op-b", /*temporalInput*/ true );
  // Standard self-contained layout: collection.json links to items/scene*.json;
  // each item's asset href is relative to the ITEM directory (review P1-3).
  QDir().mkpath( dir.filePath( QStringLiteral( "items" ) ) );
  QDir().mkpath( dir.filePath( QStringLiteral( "items/data" ) ) );

  const auto writeJson = [ & ]( const QString &path, const QByteArray &text ) {
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    file.write( text );
  };
  // rasters under items/data/
  auto t1 = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Float32 )
              .withConstantValue( 1, 1.0f )
              .writeToDisk( dir.filePath( QStringLiteral( "items/data/t1.tif" ) ) );
  auto t2 = sicnu::testing::RsSyntheticRasterBuilder( 16, 16, 1, GDT_Float32 )
              .withConstantValue( 1, 2.0f )
              .writeToDisk( dir.filePath( QStringLiteral( "items/data/t2.tif" ) ) );
  REQUIRE_FALSE( t1.isEmpty() );
  REQUIRE_FALSE( t2.isEmpty() );

  writeJson( dir.filePath( QStringLiteral( "items/scene2.json" ) ),
             QByteArray( R"({"type":"Feature","stac_version":"1.0.0",
               "properties":{"datetime":"2024-06-01T00:00:00Z"},
               "assets":{"data":{"href":"data/t2.tif"}}})" ) );
  writeJson( dir.filePath( QStringLiteral( "items/scene1.json" ) ),
             QByteArray( R"({"type":"Feature","stac_version":"1.0.0",
               "properties":{"datetime":"2024-01-01T00:00:00Z"},
               "assets":{"data":{"href":"data/t1.tif"}}})" ) );
  // Deliberately out of order in the links: expansion sorts by datetime.
  writeJson( dir.filePath( QStringLiteral( "collection.json" ) ),
             QByteArray( R"({"type":"Collection","stac_version":"1.0.0",
               "links":[
                 {"rel":"item","href":"items/scene2.json"},
                 {"rel":"item","href":"items/scene1.json"}
               ]})" ) );

  RSOperatorContext context;
  Json::Value params;
  params["model"] = "m8-op-b";
  params["output"] = dir.filePath( QStringLiteral( "stac-op-out.tif" ) ).toStdString();
  Json::Value feeds( Json::arrayValue );
  Json::Value before;
  before["name"] = "before";
  before["stac_collection"] = dir.filePath( QStringLiteral( "collection.json" ) ).toStdString();
  before["stac_asset"] = "data";
  feeds.append( before );
  params["named_inputs"] = feeds;

  // Expand through the operator's own path: a temporal feed needs BOTH
  // declared inputs fed; feed "after" with the same collection.
  Json::Value after;
  after["name"] = "after";
  after["stac_collection"] = dir.filePath( QStringLiteral( "collection.json" ) ).toStdString();
  feeds.append( after );
  params["named_inputs"] = feeds;

  sicnu::operators::rs::RsInferenceOperator op;
  const Json::Value payload = op.run( params, context );
  CHECK( payload.isMember( "inputs" ) );
  // Both feeds expanded to T=2 (the collection's two items), time-ordered.
  CHECK( payload["inputs"][0]["frames"].asInt() == 2 );
  CHECK( payload["inputs"][1]["frames"].asInt() == 2 );
  // The raster builder defaults to EPSG:4326: the CRS was declared, compared
  // equal across feeds, and is reported as verified.
  CHECK( payload["inputs"][0]["crs_verified"].asBool() == true );
  CHECK( payload["inputs"][0]["crs"].asString().find( "4326" ) != std::string::npos );
}

// ---------------------------------------------------------------------------
// #1044: allocation-math bounds at the engine boundary (hand-built ModelInfo
// bypasses the catalog ceilings — the engines are the last line of defense).
// ---------------------------------------------------------------------------

TEST_CASE( "runMultiInput typed-refuses an oversized declared temporal axis before any "
           "allocation (#1044)",
           "[models][multimodal][bounds]" )
{
  QTemporaryDir dir;
  auto primary = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                   .withCrs( QStringLiteral( "EPSG:4326" ) )
                   .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                   .withConstantValue( 1, 1.0f )
                   .writeToDisk( dir.filePath( QStringLiteral( "primary.tif" ) ) );
  auto other = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                 .withCrs( QStringLiteral( "EPSG:4326" ) )
                 .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                 .withConstantValue( 1, 2.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "other.tif" ) ) );
  REQUIRE_FALSE( primary.isEmpty() );
  REQUIRE_FALSE( other.isEmpty() );

  ModelInfo model = twoInputModel();
  // The #1044 repro shape: bands × temporal_length truncated to int by the
  // old static_cast (6 × 715827883 → 2) turned the scatter loop into an
  // OOB heap write. A hand-built contract must hit the same ceiling the
  // catalog enforces — before reader.frames.resize.
  model.inputs[0].temporalCollapse = "channels";
  model.inputs[0].temporalLength = 715827883;

  auto runtime = std::make_shared<RecordingMultiRuntime>();
  TileInferenceEngine engine( model, runtime );
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );
  REQUIRE_THROWS_WITH( engine.runMultiInput(
                         { NamedRasterFeed{ "before", { primary.toStdString() }, {} },
                           NamedRasterFeed{ "after", { other.toStdString() }, {} } },
                         out.toStdString(), context, {} ),
                       Catch::Matchers::ContainsSubstring( "temporal lane is bounded" ) );
  CHECK_FALSE( QFile::exists( out ) );
}

TEST_CASE( "tile engines typed-refuse a memory-unbounded tile+halo+pad window (#1044)",
           "[models][multimodal][bounds]" )
{
  QTemporaryDir dir;
  auto primary = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                   .withCrs( QStringLiteral( "EPSG:4326" ) )
                   .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                   .withConstantValue( 1, 1.0f )
                   .writeToDisk( dir.filePath( QStringLiteral( "primary.tif" ) ) );
  auto other = sicnu::testing::RsSyntheticRasterBuilder( 32, 32, 1, GDT_Float32 )
                 .withCrs( QStringLiteral( "EPSG:4326" ) )
                 .withGeoTransform( 10.0, 1.0, 50.0, -1.0 )
                 .withConstantValue( 1, 2.0f )
                 .writeToDisk( dir.filePath( QStringLiteral( "other.tif" ) ) );
  REQUIRE_FALSE( primary.isEmpty() );
  REQUIRE_FALSE( other.isEmpty() );

  auto runtime = std::make_shared<RecordingMultiRuntime>();
  RSOperatorContext context;
  const QString out = dir.filePath( QStringLiteral( "out.tif" ) );
  const std::vector<NamedRasterFeed> feeds = {
    NamedRasterFeed{ "before", { primary.toStdString() }, {} },
    NamedRasterFeed{ "after", { other.toStdString() }, {} } };

  // Unbounded halo: the old `tileSize + 2 * halo` int math overflows near
  // INT_MAX and the window buffer scales with its square.
  {
    ModelInfo model = twoInputModel();
    model.tiling.tileSize = 16;
    model.tiling.halo = 100000;
    TileInferenceEngine engine( model, runtime );
    REQUIRE_THROWS_WITH( engine.runMultiInput( feeds, out.toStdString(), context, {} ),
                         Catch::Matchers::ContainsSubstring( "window" ) );
  }
  // Unbounded pad: `2 * pad` signed overflow (UB) in the old maxWin math;
  // runMultiInput executes pad, so it must refuse it in int64 first.
  {
    ModelInfo model = twoInputModel();
    model.tiling.tileSize = 16;
    model.preprocess.pad = 2000000000;
    TileInferenceEngine engine( model, runtime );
    REQUIRE_THROWS_WITH( engine.runMultiInput( feeds, out.toStdString(), context, {} ),
                         Catch::Matchers::ContainsSubstring( "window" ) );
    CHECK_FALSE( QFile::exists( out ) );
  }
}

// ---------------------------------------------------------------------------
// R10-A/PR-9: external STAC documents are hostile input (#1447 threat
// model). A PRESENT-but-nonstring field (datetime/href/rel) must surface as
// RSOperatorError(InvalidInputData) naming the field — never as a jsoncpp
// Json::LogicError escaping the operator seam, and never silently
// stringified into a garbage path.
// ---------------------------------------------------------------------------

namespace
{
void writeStacTextFile( const QString &path, const QByteArray &text )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly ) );
  REQUIRE( file.write( text ) == text.size() );
  file.close();
}
} // namespace

TEST_CASE( "rs:infer typed-refuses hostile STAC item and link fields (R10-A/PR-9)",
           "[models][operator8][stac][r10a]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  REQUIRE( QDir().mkpath( dir.filePath( QStringLiteral( "items" ) ) ) );

  // Runs the operator against a freshly written collection/item pair. The
  // hostile-field refusals below all fire during feed parsing — before any
  // model resolution — so a placeholder model id is sufficient.
  const auto runStac = [&dir]( const QByteArray &itemJson, const QByteArray &collectionJson ) {
    writeStacTextFile( dir.filePath( QStringLiteral( "items/scene.json" ) ), itemJson );
    writeStacTextFile( dir.filePath( QStringLiteral( "collection.json" ) ), collectionJson );
    sicnu::operators::rs::RsInferenceOperator op;
    RSOperatorContext context;
    Json::Value params;
    params["model"] = "r10a-placeholder-model";
    params["output"] = dir.filePath( QStringLiteral( "out.tif" ) ).toStdString();
    Json::Value feeds( Json::arrayValue );
    Json::Value feed;
    feed["name"] = "before";
    feed["stac_collection"] = dir.filePath( QStringLiteral( "collection.json" ) ).toStdString();
    feeds.append( feed );
    params["named_inputs"] = feeds;
    return op.run( params, context );
  };

  const QByteArray collection = QByteArray( R"({"type":"Collection","stac_version":"1.0.0",
    "links":[{"rel":"item","href":"items/scene.json"}]})" );

  // properties.datetime as an OBJECT → typed InvalidInputData naming
  // "datetime" (RED on master: Json::LogicError escapes asString()).
  {
    INFO( "datetime as object must be a typed refusal naming the field" );
    try
    {
      runStac( QByteArray( R"({"type":"Feature","stac_version":"1.0.0",
        "properties":{"datetime":{}},"assets":{"data":{"href":"x.tif"}}})" ),
               collection );
      FAIL( "object-valued STAC datetime must refuse" );
    }
    catch ( const RSOperatorError &e )
    {
      CHECK( e.code() == sicnu::operators::ErrorCode::InvalidInputData );
      CHECK( std::string( e.what() ).find( "datetime" ) != std::string::npos );
    }
  }

  // Asset href as an ARRAY (named-asset path) → typed refusal naming "href".
  {
    INFO( "asset href as array must be a typed refusal naming the field" );
    try
    {
      runStac( QByteArray( R"({"type":"Feature","stac_version":"1.0.0",
        "properties":{"datetime":"2024-01-01T00:00:00Z"},
        "assets":{"data":{"href":[]}}})" ),
               collection );
      FAIL( "array-valued STAC asset href must refuse" );
    }
    catch ( const RSOperatorError &e )
    {
      CHECK( e.code() == sicnu::operators::ErrorCode::InvalidInputData );
      CHECK( std::string( e.what() ).find( "href" ) != std::string::npos );
    }
  }

  // First-asset fallback href as an ARRAY (no COG/data/image key) → typed
  // refusal naming "href" (RED on master: LogicError at the fallback read).
  {
    INFO( "fallback asset href as array must be a typed refusal" );
    try
    {
      runStac( QByteArray( R"({"type":"Feature","stac_version":"1.0.0",
        "properties":{"datetime":"2024-01-01T00:00:00Z"},
        "assets":{"custom":{"href":[]}}})" ),
               collection );
      FAIL( "array-valued fallback href must refuse" );
    }
    catch ( const RSOperatorError &e )
    {
      CHECK( e.code() == sicnu::operators::ErrorCode::InvalidInputData );
      CHECK( std::string( e.what() ).find( "href" ) != std::string::npos );
    }
  }

  // Collection link "rel" as an OBJECT → typed refusal naming "rel".
  {
    INFO( "link rel as object must be a typed refusal naming the field" );
    try
    {
      runStac( QByteArray( R"({"type":"Feature","stac_version":"1.0.0",
        "properties":{"datetime":"2024-01-01T00:00:00Z"},
        "assets":{"data":{"href":"x.tif"}}})" ),
               QByteArray( R"({"type":"Collection","stac_version":"1.0.0",
                 "links":[{"rel":{},"href":"items/scene.json"}]})" ) );
      FAIL( "object-valued link rel must refuse" );
    }
    catch ( const RSOperatorError &e )
    {
      CHECK( e.code() == sicnu::operators::ErrorCode::InvalidInputData );
      CHECK( std::string( e.what() ).find( "rel" ) != std::string::npos );
    }
  }

  // Collection link "href" as an OBJECT → typed refusal naming "href".
  {
    INFO( "link href as object must be a typed refusal naming the field" );
    try
    {
      runStac( QByteArray( R"({"type":"Feature","stac_version":"1.0.0",
        "properties":{"datetime":"2024-01-01T00:00:00Z"},
        "assets":{"data":{"href":"x.tif"}}})" ),
               QByteArray( R"({"type":"Collection","stac_version":"1.0.0",
                 "links":[{"rel":"item","href":{}}]})" ) );
      FAIL( "object-valued link href must refuse" );
    }
    catch ( const RSOperatorError &e )
    {
      CHECK( e.code() == sicnu::operators::ErrorCode::InvalidInputData );
      CHECK( std::string( e.what() ).find( "href" ) != std::string::npos );
    }
  }
}

// ---------------------------------------------------------------------------
// R10-A/A1-D2: the rs:infer "bands" parameter is schema-declared as an
// ARRAY of 1-based indices. A scalar bands value used to fall through the
// isArray() fast paths and silently widen to all bands (the capability
// catalog even advertises bands as a scalar) — it must be a typed refusal
// on both the estimate and the run surfaces.
// ---------------------------------------------------------------------------

TEST_CASE( "rs:infer refuses scalar bands values - the contract is an array (R10-A/A1-D2)",
           "[models][operator8][r10a]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  auto raster = sicnu::testing::RsSyntheticRasterBuilder( 8, 8, 3, GDT_Float32 )
                  .withConstantValue( 1, 1.0f )
                  .writeToDisk( dir.filePath( QStringLiteral( "in.tif" ) ) );
  REQUIRE_FALSE( raster.isEmpty() );

  sicnu::operators::rs::RsInferenceOperator op;
  RSOperatorContext context;

  // estimateExecution surface: scalar bands must refuse typed, not silently
  // estimate an all-bands run.
  {
    Json::Value params;
    params["bands"] = 3;
    REQUIRE_THROWS_WITH( op.estimateExecution( params ),
                         Catch::Matchers::ContainsSubstring( "bands must be an array" ) );
  }

  // run() single-input surface: the refusal must fire during parameter
  // parsing (before any model resolution), naming the parameter contract.
  {
    Json::Value params;
    params["input"] = raster.toStdString();
    params["model"] = "r10a-placeholder-model";
    params["output"] = dir.filePath( QStringLiteral( "out.tif" ) ).toStdString();
    params["bands"] = "1,2";
    REQUIRE_THROWS_WITH( op.run( params, context ),
                         Catch::Matchers::ContainsSubstring( "bands must be an array" ) );
  }

  // Pin: an honest array still parses on the estimate surface.
  {
    Json::Value params;
    params["bands"] = Json::Value( Json::arrayValue );
    params["bands"].append( 1 );
    REQUIRE( op.estimateExecution( params ).isObject() );
  }
}
