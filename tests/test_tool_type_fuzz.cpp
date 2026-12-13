// tests/test_tool_type_fuzz.cpp
//
// #2315 acceptance: every tool entry in the SpatialToolRegistry survives
// type-confused input. For each declared input property the tool is fed
// wrong-typed values (object / array / wrong scalar / oversized number /
// string-boolean) while the remaining properties hold schema-valid dummies.
// The contract under test:
//   1. execute() never lets an exception escape — jsoncpp typed getters
//      throw Json::LogicError on wrong kinds, and an escaped throw becomes
//      std::terminate on a GUI slot or an untyped boundary error in the
//      MCP/host surfaces;
//   2. a failure is always typed — non-empty error message;
//   3. a wrong-typed REQUIRED parameter never silently succeeds.
//
// The registry contract is "fast and read-only" (spatial_tool.h); the few
// mutating entries (layout:*, temporal collections) operate on in-memory or
// workspace state that does not exist in a fresh test process, so dummy
// inputs cannot damage anything.

#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <json/json.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <QApplication>

#include <qgsapplication.h>
#include <qgsproject.h>

#include "agent/spatial_tools/spatial_tool.h"
#include "support/qt_lifecycle.h"

using sicnu::agent::spatial_tools::SpatialToolRegistry;
using sicnu::agent::spatial_tools::SpatialToolResult;

// The registry hosts entries that touch QgsProject/QgsLayout internals
// (layout:create instantiates a QgsPrintLayout); without a QgsApplication
// those paths segfault inside qgis_core — an environment artifact, not a
// type-confusion defect. Mirror the test_layout_tools setup: heap-owned
// application, initQgis, ordered teardown through the shared listener.
CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace {

void ensureQgisApplication()
{
  if ( QApplication::instance() )
    return;
  static int argc = 1;
  static char applicationName[] = "test_tool_type_fuzz";
  static char *argv[] = { applicationName, nullptr };
  static auto *application = new QgsApplication( argc, argv, true );
  ( void ) application;
  QgsApplication::initQgis();
}

} // namespace

namespace {

/// Schema-valid dummy for a declared JSON Schema type. Object/array dummies
/// stay empty: tools that require inner structure fail validation, which is
/// fine — the fuzz subjects are the TYPE gates, not semantic validation.
Json::Value dummyFor( const std::string &type )
{
  if ( type == "string" )
    return Json::Value( "x" );
  if ( type == "integer" )
    return Json::Value( 1 );
  if ( type == "number" )
    return Json::Value( 1.0 );
  if ( type == "boolean" )
    return Json::Value( true );
  if ( type == "array" )
    return Json::Value( Json::arrayValue );
  if ( type == "object" )
    return Json::Value( Json::objectValue );
  return Json::Value();
}

/// Wrong-typed values for a declared type: the type-confusion matrix the
//  issue names (object / array / oversized integer / string boolean).
std::vector<Json::Value> wrongValuesFor( const std::string &type )
{
  Json::Value objectValue( Json::objectValue );
  objectValue["nested"] = 1;
  Json::Value arrayValue( Json::arrayValue );
  arrayValue.append( 1 );
  const Json::Value stringValue( "x" );
  const Json::Value stringBool( "true" );
  const Json::Value intValue( 5 );
  // 2^62 fits neither int32 nor uint32 and exposes asInt() overflow throws.
  const Json::Value hugeInt = Json::Value( static_cast<Json::Int64>( 1LL << 62 ) );
  const Json::Value doubleValue( 1e300 );
  const Json::Value boolValue( true );

  if ( type == "string" )
    return { objectValue, arrayValue, intValue, boolValue };
  if ( type == "integer" )
    return { objectValue, arrayValue, stringValue, doubleValue };
  if ( type == "number" )
    return { objectValue, arrayValue, stringValue, boolValue };
  if ( type == "boolean" )
    return { objectValue, arrayValue, stringBool, intValue };
  if ( type == "array" )
    return { objectValue, stringValue, intValue, boolValue };
  if ( type == "object" )
    return { arrayValue, stringValue, intValue, boolValue };
  return {};
}

std::string typeNameOf( const Json::Value &value )
{
  if ( value.isObject() )
    return "object";
  if ( value.isArray() )
    return "array";
  if ( value.isString() )
    return "string";
  if ( value.isBool() )
    return "boolean";
  if ( value.isNumeric() )
    return "number";
  return "null";
}

} // namespace

TEST_CASE( "tool entries never throw on type-confused input", "[typefuzz]" )
{
  ensureQgisApplication();
  SpatialToolRegistry &registry = SpatialToolRegistry::instance();
  registry.registerBuiltinTools();
  const auto tools = registry.tools();
  REQUIRE( !tools.empty() );

  int executedCases = 0;
  int threwCount = 0;
  int untypedFailures = 0;
  int wrongRequiredAccepted = 0;
  std::vector<std::string> throwers;
  std::vector<std::string> untyped;
  std::vector<std::string> acceptedWrongRequired;

  for ( const auto &tool : tools )
  {
    const Json::Value schema = tool->inputSchema();
    if ( !schema.isObject() )
      continue;
    const Json::Value &properties = schema["properties"];
    if ( !properties.isObject() )
      continue;
    std::vector<std::string> required;
    for ( const Json::Value &entry : schema["required"] )
      if ( entry.isString() )
        required.push_back( entry.asString() );

    // Baseline: every property holds a schema-valid dummy.
    Json::Value baseline( Json::objectValue );
    for ( const std::string &key : properties.getMemberNames() )
    {
      const std::string type = properties[key].isObject() && properties[key]["type"].isString()
                                   ? properties[key]["type"].asString()
                                   : "";
      baseline[key] = dummyFor( type );
    }

    struct Case
    {
      std::string property;
      Json::Value input;
      bool wrongTypeOnRequired = false;
    };
    std::vector<Case> cases;

    for ( const std::string &key : properties.getMemberNames() )
    {
      if ( !properties[key].isObject() || !properties[key]["type"].isString() )
        continue;
      const std::string type = properties[key]["type"].asString();
      const bool isRequired =
        std::find( required.begin(), required.end(), key ) != required.end();
      for ( const Json::Value &wrong : wrongValuesFor( type ) )
      {
        Json::Value input = baseline;
        input[key] = wrong;
        cases.push_back( { key + " <-" + typeNameOf( wrong ), input, isRequired } );
      }
    }

    for ( const Case &testCase : cases )
    {
      ++executedCases;
      bool threw = false;
      std::string what;
      SpatialToolResult result;
      try
      {
        result = tool->execute( testCase.input );
      }
      catch ( const std::exception &exception )
      {
        threw = true;
        what = exception.what();
      }
      catch ( ... )
      {
        threw = true;
        what = "non-standard exception";
      }

      if ( threw )
      {
        ++threwCount;
        throwers.push_back( tool->name() + " [" + testCase.property + "]: " + what );
        continue;
      }
      if ( !result.success && result.error.empty() )
      {
        ++untypedFailures;
        untyped.push_back( tool->name() + " [" + testCase.property + "]" );
      }
      if ( testCase.wrongTypeOnRequired && result.success )
      {
        ++wrongRequiredAccepted;
        acceptedWrongRequired.push_back( tool->name() + " [" + testCase.property + "]" );
      }
    }
  }

  INFO( "executed fuzz cases: " + std::to_string( executedCases ) );
  // Violation details go straight to stderr: Catch2 collapses loop-generated
  // INFO messages, and a fuzz report is exactly where the details matter.
  for ( const std::string &entry : throwers )
    std::fprintf( stderr, "THROWS: %s\n", entry.c_str() );
  for ( const std::string &entry : untyped )
    std::fprintf( stderr, "UNTYPED FAILURE: %s\n", entry.c_str() );
  for ( const std::string &entry : acceptedWrongRequired )
    std::fprintf( stderr, "WRONG-TYPED REQUIRED ACCEPTED: %s\n", entry.c_str() );

  CHECK( executedCases > 100 );
  CHECK( threwCount == 0 );
  CHECK( untypedFailures == 0 );
  CHECK( wrongRequiredAccepted == 0 );
}
