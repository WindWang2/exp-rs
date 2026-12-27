// JSON I/O defense-in-depth (#2862): per-site parse equivalence + depth-bomb
// typed rejection for the agent-module CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded. Equivalence uses the committed corpus as the
// independent truth source; the depth-bomb cases assert typed rejection
// (recorded problem, document skipped) instead of a crash or an escaping
// Json::Exception.
#include <catch2/catch_test_macros.hpp>

#include "agent/cartography/solution_registry.h"
#include "agent/cartography/style_spec.h"
#include "agent/autonomy/autonomy_policy.h"
#include "agent/copilot_tool_gate.h"
#include "agent/spatial_tools/temporal_workspace_tools.h"
#include "agent/spatial_tools/vector_inspect_tool.h"
#include "data/data_manager.h"
#include "processing/algorithms/temporal/temporal_workspace.h"

#include <QDir>
#include <QFile>
#include <QString>
#include <QCoreApplication>
#include <QTemporaryDir>

#include <cpl_vsi.h>
#include <gdal_priv.h>
#include <ogrsf_frmts.h>
#include <ogr_spatialref.h>

#include <json/json.h>
#include <string>

namespace
{

// Copies a committed corpus document into the registry scan directory.
void plantCorpusDoc( const QString &dirPath, const QString &sourcePath, const QString &name )
{
  QFile source( sourcePath );
  REQUIRE( source.open( QIODevice::ReadOnly ) );
  QFile planted( QDir( dirPath ).filePath( name ) );
  REQUIRE( planted.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  planted.write( source.readAll() );
}

void plantText( const QString &dirPath, const QString &name, const std::string &text )
{
  QFile planted( QDir( dirPath ).filePath( name ) );
  REQUIRE( planted.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  planted.write( text.data(), static_cast<qint64>( text.size() ) );
}

// A nesting bomb is small but deep: depth 500 exceeds every pin this repo
// uses (128/256) while staying far below the byte budgets.
std::string deepNestedArray( int depth )
{
  std::string text;
  for ( int i = 0; i < depth; ++i )
    text += '[';
  text += '1';
  for ( int i = 0; i < depth; ++i )
    text += ']';
  return text;
}

} // namespace

TEST_CASE( "SolutionRegistry parse pipeline is content-equivalent for a committed solution document",
           "[agent][jsonio_sites][solution_registry]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/agent/solutions/solution.accuracy.assessment.json",
                  QStringLiteral( "solution.probe-equivalence.json" ) );

  auto &registry = sicnu::agent::cartography::SolutionRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  // The document the loader stored must carry the corpus facts (parse did not
  // drift), and the parse must not surface as a load problem.
  const Json::Value doc = registry.find( QStringLiteral( "solution.accuracy.assessment" ) );
  REQUIRE( doc.isObject() );
  REQUIRE( doc["id"].asString() == "solution.accuracy.assessment" );
  REQUIRE( doc["title"].asString() == "Classification accuracy assessment" );

  bool mentionsProbe = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "solution.probe-equivalence" ) )
      mentionsProbe = true;
  REQUIRE_FALSE( mentionsProbe );
}

TEST_CASE( "SolutionRegistry rejects a depth bomb with a recorded load problem instead of crashing",
           "[agent][jsonio_sites][solution_registry]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/agent/solutions/solution.accuracy.assessment.json",
                  QStringLiteral( "solution.accuracy.assessment.json" ) );
  plantText( dir.path(), "solution.probe-depthbomb.json", deepNestedArray( 500 ) );

  auto &registry = sicnu::agent::cartography::SolutionRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  bool depthBombReported = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "solution.probe-depthbomb" ) )
      depthBombReported = true;
  REQUIRE( depthBombReported );
  // The good document in the same directory still loads: the bomb is rejected,
  // never fatal.
  REQUIRE( registry.find( QStringLiteral( "solution.accuracy.assessment" ) ).isObject() );
  // A skipped document is not retrievable.
  REQUIRE( registry.find( QStringLiteral( "solution.probe-depthbomb" ) ).isNull() );
}

TEST_CASE( "StyleRegistry parse pipeline is content-equivalent for a committed style document",
           "[agent][jsonio_sites][style_spec]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/cartography/styles/style.aoi-boundary.json",
                  QStringLiteral( "style.probe-equivalence.json" ) );

  auto &registry = sicnu::agent::cartography::StyleRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  const Json::Value doc = registry.find( QStringLiteral( "style.aoi-boundary" ) );
  REQUIRE( doc.isObject() );
  REQUIRE( doc["id"].asString() == "style.aoi-boundary" );
  REQUIRE( doc["applies_to"].asString() == "vector" );

  bool mentionsProbe = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "style.probe-equivalence" ) )
      mentionsProbe = true;
  REQUIRE_FALSE( mentionsProbe );
}

TEST_CASE( "StyleRegistry rejects a depth bomb with a recorded load problem instead of crashing",
           "[agent][jsonio_sites][style_spec]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  plantCorpusDoc( dir.path(),
                  QString( CMAKE_SOURCE_DIR ) + "/data/cartography/styles/style.aoi-boundary.json",
                  QStringLiteral( "style.aoi-boundary.json" ) );
  plantText( dir.path(), "style.probe-depthbomb.json", deepNestedArray( 500 ) );

  auto &registry = sicnu::agent::cartography::StyleRegistry::instance();
  registry.setDirectory( dir.path() );
  registry.reload();

  bool depthBombReported = false;
  for ( const QString &problem : registry.loadProblems() )
    if ( problem.contains( "style.probe-depthbomb" ) )
      depthBombReported = true;
  REQUIRE( depthBombReported );
  REQUIRE( registry.find( QStringLiteral( "style.aoi-boundary" ) ).isObject() );
  REQUIRE( registry.find( QStringLiteral( "style.probe-depthbomb" ) ).isNull() );
}

namespace
{

void ensureGdalDrivers()
{
  static const bool kRegistered = [] {
    GDALAllRegister();
    OGRRegisterAll();
    return true;
  }();
  ( void )kRegistered;
}

// Same recipe as test_spatial_tools.cpp's createTestVector: a small EPSG:4326
// point layer whose per-feature geometry goes through the tool's GeoJSON
// embed path (the migrated parse site in vector_inspect_tool.cpp).
std::string createJsonioProbeVector( const QString &path )
{
  ensureGdalDrivers();
  GDALDriver *driver = GetGDALDriverManager()->GetDriverByName( "GeoJSON" );
  REQUIRE( driver != nullptr );
  GDALDataset *ds = driver->Create( path.toUtf8().constData(), 0, 0, 0, GDT_Unknown, nullptr );
  REQUIRE( ds != nullptr );

  OGRSpatialReference srs;
  srs.importFromEPSG( 4326 );
  OGRLayer *layer = ds->CreateLayer( "points", &srs, wkbPoint, nullptr );
  REQUIRE( layer != nullptr );

  OGRFieldDefn nameField( "name", OFTString );
  layer->CreateField( &nameField );

  OGRFeature *feature = OGRFeature::CreateFeature( layer->GetLayerDefn() );
  feature->SetField( "name", "probe" );
  OGRPoint point( 116.0, 39.0 );
  feature->SetGeometry( &point );
  REQUIRE( layer->CreateFeature( feature ) == OGRERR_NONE );
  OGRFeature::DestroyFeature( feature );

  GDALClose( ds );
  return path.toStdString();
}

void plantTextDoc( const QString &dirPath, const QString &name, const std::string &text )
{
  QFile planted( QDir( dirPath ).filePath( name ) );
  REQUIRE( planted.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  planted.write( text.data(), static_cast<qint64>( text.size() ) );
}

} // namespace

TEST_CASE( "VectorInspectTool embeds GDAL geometry through the bounded reader",
           "[agent][jsonio_sites][vector_inspect]" )
{
  QTemporaryDir dir;
  const std::string path = createJsonioProbeVector( dir.filePath( "probe.geojson" ) );

  sicnu::agent::spatial_tools::VectorInspectTool tool;
  Json::Value input( Json::objectValue );
  input["path"] = path;
  input["max_features"] = 1;

  const auto result = tool.execute( input );
  REQUIRE( result.success );
  REQUIRE( result.output["layers"].isArray() );
  const Json::Value layer = result.output["layers"][0];
  REQUIRE( layer["sampleFeatures"].isArray() );
  REQUIRE( layer["sampleFeatures"].size() == 1 );
  // The geometry was parsed (embedded as an object, not the raw-string
  // fallback) — the migrated bounded parse accepts real GDAL GeoJSON.
  CHECK( layer["sampleFeatures"][0]["geometry"].isObject() );
  CHECK( layer["sampleFeatures"][0]["geometry"]["type"].asString() == "Point" );
}

TEST_CASE( "TemporalIngestStacTool rejects a depth-bombed STAC result with a typed failure",
           "[agent][jsonio_sites][temporal_ingest]" )
{
  if ( !QCoreApplication::instance() )
  {
    static int argc = 1;
    static char appArg[] = "test_agent_jsonio_sites";
    static char *argv[] = { appArg };
    static QCoreApplication app( argc, argv );
  }
  QTemporaryDir dir;
  plantTextDoc( dir.path(), "deep.json",
                std::string( 500, '[' ) + "1" + std::string( 500, ']' ) );

  sicnu::data::DataManager dm;
  sicnu::temporal::setWorkspaceCatalog( &dm );
  struct WorkspaceCatalogReset
  {
    ~WorkspaceCatalogReset() { sicnu::temporal::setWorkspaceCatalog( nullptr ); }
  } workspaceCatalogReset;

  sicnu::agent::spatial_tools::TemporalIngestStacTool tool;
  Json::Value input( Json::objectValue );
  input["result"] = QDir( dir.path() ).filePath( "deep.json" ).toStdString();
  input["name"] = "probe";

  // Depth 500 exceeds the pinned 64: the parse is a typed refusal (this was
  // already true before the parseBounded migration — preservation test).
  const auto result = tool.execute( input );
  REQUIRE_FALSE( result.success );
  CHECK( result.errorCode == "INVALID_PARAMETER" );
  CHECK( result.error.rfind( "invalid STAC result JSON", 0 ) == 0 );
}

TEST_CASE( "TemporalIngestStacTool parses a well-formed STAC result file through the bounded reader",
           "[agent][jsonio_sites][temporal_ingest]" )
{
  if ( !QCoreApplication::instance() )
  {
    static int argc = 1;
    static char appArg[] = "test_agent_jsonio_sites";
    static char *argv[] = { appArg };
    static QCoreApplication app( argc, argv );
  }
  QTemporaryDir dir;
  plantTextDoc( dir.path(), "empty.json", R"({"type":"FeatureCollection","features":[]})" );

  sicnu::data::DataManager dm;
  sicnu::temporal::setWorkspaceCatalog( &dm );
  struct WorkspaceCatalogReset
  {
    ~WorkspaceCatalogReset() { sicnu::temporal::setWorkspaceCatalog( nullptr ); }
  } workspaceCatalogReset;

  sicnu::agent::spatial_tools::TemporalIngestStacTool tool;
  Json::Value input( Json::objectValue );
  input["result"] = QDir( dir.path() ).filePath( "empty.json" ).toStdString();
  input["name"] = "probe";

  const auto result = tool.execute( input );
  // The parse itself succeeded: the tool moved past the reader into STAC
  // validation (an empty features array is a validation refusal, not a
  // parse refusal).
  REQUIRE_FALSE( result.success );
  CHECK( result.error.rfind( "invalid STAC result JSON", 0 ) != 0 );
}

TEST_CASE( "copilot gate decodes a string-encoded argument blob through the bounded reader",
           "[agent][jsonio_sites][copilot_tool_gate]" )
{
  Json::Value arguments( Json::Value( "{\"mode\": \"otsu\", \"levels\": 4}" ) );
  const Json::Value decoded = sicnu::agent::copilot_gate::decodeStringArguments( arguments );
  CHECK( decoded.isObject() );
  CHECK( decoded["mode"].asString() == "otsu" );
  CHECK( decoded["levels"].asInt() == 4 );
}

TEST_CASE( "copilot gate degrades a depth-bombed argument blob to the unexpanded string",
           "[agent][jsonio_sites][copilot_tool_gate]" )
{
  const std::string bomb = deepNestedArray( 500 );
  const Json::Value arguments{ Json::Value{ bomb } };
  Json::Value decoded;
  REQUIRE_NOTHROW( decoded = sicnu::agent::copilot_gate::decodeStringArguments( arguments ) );
  // The model-controlled text degrades to the unexpanded string form, never
  // an escaping exception. (Braced init: the parenthesized form is a vexing
  // parse — GCC declares a function, and the function-to-pointer-to-bool
  // conversion then feeds the gate Json::Value(true) instead of the blob.)
  CHECK( decoded.isString() );
  CHECK( decoded.asString() == bomb );
}

TEST_CASE( "parseAutonomyPolicyJson projects a minimal policy document through the bounded reader",
           "[agent][jsonio_sites][autonomy_policy]" )
{
  const std::string doc = R"({"schema": "sicnu.autonomy-policy/1"})";
  const sicnu::agent::autonomy::AutonomyPolicyParseResult ok = sicnu::agent::autonomy::parseAutonomyPolicyJson( doc );
  // The parse succeeded: no parse-failure marker among the typed errors.
  bool parseFailed = false;
  for ( const std::string &e : ok.errors )
    if ( e == "policy.json.parse_failed" )
      parseFailed = true;
  CHECK_FALSE( parseFailed );
}

TEST_CASE( "parseAutonomyPolicyJson turns a depth bomb into the typed parse-failure marker",
           "[agent][jsonio_sites][autonomy_policy]" )
{
  const std::string bomb = deepNestedArray( 500 );
  const sicnu::agent::autonomy::AutonomyPolicyParseResult result =
      sicnu::agent::autonomy::parseAutonomyPolicyJson( bomb );
  REQUIRE_FALSE( result.errors.empty() );
  CHECK( result.errors.front() == "policy.json.parse_failed" );
}
