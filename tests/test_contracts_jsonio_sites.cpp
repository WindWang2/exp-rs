// JSON I/O defense-in-depth (#2862): per-site parse equivalence + depth-bomb
// typed rejection for the contracts-module CharReaderBuilder sites migrated
// to sicnu::jsonio::parseBounded.
//
// Sites covered here:
//   - contract_descriptor.cpp paramToJson (default-value JSON strings) —
//     via ContractDescriptor::toJson, whose documented fallback on an
//     unparseable default keeps the raw string.
//   - graph_assembly.cpp readJson — via buildLiveGraph on a synthetic source
//     root (help documents carry distinctive probe ids into the graph).
//   - contract_inventory_main.cpp parseJsonDocument — via the built tool
//     binary in --out/--check mode on a recorded snapshot.
#include <catch2/catch_test_macros.hpp>

#include "contracts/contract_descriptor.h"
#include "contracts/graph_assembly.h"

#include <QProcess>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <json/json.h>
#include <string>

#ifndef SICNU_CONTRACT_INVENTORY_BINARY
#error "SICNU_CONTRACT_INVENTORY_BINARY must point at the contract_inventory target"
#endif

namespace
{

void writeFile( const std::filesystem::path &path, const std::string &text )
{
  std::ofstream out( path, std::ios::binary | std::ios::trunc );
  REQUIRE( static_cast<bool>( out ) );
  out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
}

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

std::string readFileText( const std::filesystem::path &path )
{
  std::ifstream in( path, std::ios::binary );
  std::ostringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

} // namespace

TEST_CASE( "ContractDescriptor::toJson parses well-formed param defaults into JSON values",
           "[contracts][jsonio_sites][contract_descriptor]" )
{
  sicnu::contracts::ContractDescriptor descriptor;
  descriptor.id = "probe.operator";
  descriptor.title = "probe";
  sicnu::contracts::ContractParam param;
  param.name = "threshold";
  param.type = "number";
  param.hasDefault = true;
  param.defaultValue = "{\"mode\": \"otsu\", \"levels\": 4}";
  descriptor.params.push_back( param );

  const Json::Value projected = descriptor.toJson();
  REQUIRE( projected.isObject() );
  const Json::Value &params = projected["params"];
  REQUIRE( params.isArray() );
  REQUIRE( params.size() == 1 );
  const Json::Value &projectedDefault = params[0]["default"];
  REQUIRE( projectedDefault.isObject() );
  REQUIRE( projectedDefault["mode"].asString() == "otsu" );
  REQUIRE( projectedDefault["levels"].asInt() == 4 );
}

TEST_CASE( "ContractDescriptor::toJson keeps an unparseable deep default as the raw string, without throwing",
           "[contracts][jsonio_sites][contract_descriptor]" )
{
  sicnu::contracts::ContractDescriptor descriptor;
  descriptor.id = "probe.operator";
  descriptor.title = "probe";
  sicnu::contracts::ContractParam param;
  param.name = "threshold";
  param.type = "number";
  param.hasDefault = true;
  param.defaultValue = deepNestedArray( 500 );
  descriptor.params.push_back( param );

  // Depth bombs are rejected at the parse site (typed fallback), never
  // propagated as an escaping Json::Exception out of toJson().
  Json::Value projected;
  REQUIRE_NOTHROW( projected = descriptor.toJson() );
  REQUIRE( projected["params"][0]["default"].isString() );
  REQUIRE( projected["params"][0]["default"].asString() == param.defaultValue );
}

TEST_CASE( "buildLiveGraph parses a valid help document into the graph",
           "[contracts][jsonio_sites][graph_assembly]" )
{
  QTemporaryDir root;
  REQUIRE( root.isValid() );
  const std::filesystem::path helpDir = std::filesystem::path( root.path().toStdString() ) / "data" / "help";
  std::filesystem::create_directories( helpDir );
  writeFile( helpDir / "probe.json",
             "[{\"id\": \"command.zzz_jsonio_probe\", \"title\": \"probe\"}]" );

  const sicnu::contracts::AssemblyResult result = sicnu::contracts::buildLiveGraph( root.path().toStdString() );
  // The probe document was parsed, not recorded as unreadable.
  bool unreadableProbe = false;
  for ( const std::string &note : result.notes )
    if ( note.find( "unreadable help file" ) != std::string::npos &&
         note.find( "probe.json" ) != std::string::npos )
      unreadableProbe = true;
  REQUIRE_FALSE( unreadableProbe );
  REQUIRE( result.graph.hasNode( "help_topic", "command.zzz_jsonio_probe" ) );
}

TEST_CASE( "buildLiveGraph records a depth bomb as an unreadable-help-file note instead of crashing",
           "[contracts][jsonio_sites][graph_assembly]" )
{
  QTemporaryDir root;
  REQUIRE( root.isValid() );
  const std::filesystem::path helpDir = std::filesystem::path( root.path().toStdString() ) / "data" / "help";
  std::filesystem::create_directories( helpDir );
  writeFile( helpDir / "probe.json",
             "[{\"id\": \"command.zzz_jsonio_probe\", \"title\": \"probe\"}]" );
  writeFile( helpDir / "depthbomb.json", "[ " + deepNestedArray( 500 ) + " ]" );

  // The bomb is a typed rejection (unreadable note) and never poisons the
  // whole assembly: the valid probe document in the same directory still
  // lands in the graph.
  sicnu::contracts::AssemblyResult result;
  REQUIRE_NOTHROW( result = sicnu::contracts::buildLiveGraph( root.path().toStdString() ) );
  bool depthBombReported = false;
  for ( const std::string &note : result.notes )
    if ( note.find( "unreadable help file" ) != std::string::npos &&
         note.find( "depthbomb.json" ) != std::string::npos )
      depthBombReported = true;
  REQUIRE( depthBombReported );
  REQUIRE( result.graph.hasNode( "help_topic", "command.zzz_jsonio_probe" ) );
}

TEST_CASE( "contract_inventory --out succeeds on a synthetic source root",
           "[contracts][jsonio_sites][contract_inventory]" )
{
  QTemporaryDir root;
  REQUIRE( root.isValid() );
  const std::filesystem::path helpDir = std::filesystem::path( root.path().toStdString() ) / "data" / "help";
  std::filesystem::create_directories( helpDir );
  writeFile( helpDir / "probe.json",
             "[{\"id\": \"command.zzz_jsonio_probe\", \"title\": \"probe\"}]" );
  const std::filesystem::path snapshot =
      std::filesystem::path( root.path().toStdString() ) / "contract-graph.snap.json";

  QProcess process;
  process.start( SICNU_CONTRACT_INVENTORY_BINARY,
                 { QStringLiteral( "--source-root" ), root.path(),
                   QStringLiteral( "--out" ), QString::fromStdString( snapshot.string() ) } );
  REQUIRE( process.waitForFinished( 120000 ) );
  REQUIRE( process.exitStatus() == QProcess::NormalExit );
  INFO( process.readAllStandardError().toStdString() );
  // --out writes the snapshot, then exits 0/1 depending on graph findings; a
  // synthetic root (no operator registry, no command sources) always has
  // findings, so exit code 1 with a written snapshot is the healthy shape.
  REQUIRE( ( process.exitCode() == 0 || process.exitCode() == 1 ) );
  REQUIRE( std::filesystem::file_size( snapshot ) > 0 );
  // The parsed probe document reached the snapshot.
  REQUIRE( readFileText( snapshot ).find( "command.zzz_jsonio_probe" ) != std::string::npos );
}

TEST_CASE( "contract_inventory --check rejects a depth-bombed snapshot gracefully",
           "[contracts][jsonio_sites][contract_inventory]" )
{
  QTemporaryDir root;
  REQUIRE( root.isValid() );
  const std::filesystem::path snapshot =
      std::filesystem::path( root.path().toStdString() ) / "contract-graph.snap.json";
  // A recorded snapshot is parsed by the tool's own parseJsonDocument; a
  // depth-bombed snapshot must come back as a typed refusal, not a crash.
  writeFile( snapshot, deepNestedArray( 500 ) );

  QProcess process;
  process.start( SICNU_CONTRACT_INVENTORY_BINARY,
                 { QStringLiteral( "--source-root" ), root.path(),
                   QStringLiteral( "--check" ), QString::fromStdString( snapshot.string() ) } );
  REQUIRE( process.waitForFinished( 120000 ) );
  // Not killed by a signal: the tool answered, however it worded the refusal.
  REQUIRE( process.exitStatus() == QProcess::NormalExit );
}
