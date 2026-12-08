// tests/test_agent_swarm_w4_12.cpp
//
// Regression corpus for code-review cluster W4-12 (module: agent).
// One TEST_CASE per fixed finding where a deterministic unit seam exists.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "agent/layout_tools/layout_service.h"
#include "agent/mapspec/mapspec.h"
#include "agent/mapspec/mapspec_compiler.h"
#include "agent/mapspec/series_planner.h"

#include <qgsapplication.h>
#include <qgslayoutitemlabel.h>
#include <qgsprintlayout.h>
#include <qgsproject.h>

#include <QCoreApplication>
#include <QString>

#include <string>
#include <vector>

namespace
{

/// This binary uses Catch2WithMain, so unlike test_mapspec it has no
/// QgsApplication harness. Layout/compiler cases need one; create it once
/// and keep it alive for the process (same pattern as the other swarm tests).
QgsApplication *ensureW412App()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QgsApplication *>( QCoreApplication::instance() );

  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "agent-swarm-w4-12" ) );

  static int argc = 1;
  static char arg0[] = "test_agent_swarm_w4_12";
  static char *argv[] = { arg0, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  return app;
}

Json::Value rectItem( const std::string &id, double x, double y, double width, double height )
{
  Json::Value item( Json::objectValue );
  item["id"] = id;
  Json::Value rect( Json::arrayValue );
  rect.append( x );
  rect.append( y );
  rect.append( width );
  rect.append( height );
  item["rect_mm"] = rect;
  return item;
}

bool hasProblemContaining( const std::vector<std::string> &problems, const std::string &needle )
{
  for ( const std::string &problem : problems )
  {
    if ( problem.find( needle ) != std::string::npos )
      return true;
  }
  return false;
}

} // namespace

TEST_CASE( "mapspec compiler: source note expressions are compiled, not silently dropped "
           "[F-S-agent-mapspec-01-02]",
           "[agent][swarm_w4_12][mapspec]" )
{
  ensureW412App();
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec(
    "w4-12-expression-source-note", Json::Value() );
  Json::Value note = rectItem( "note-1", 10.0, 180.0, 80.0, 8.0 );
  note["expression"] = "1 +";
  spec["source_notes"].append( note );

  QString error;
  QgsPrintLayout *layout = sicnu::agent::mapspec::MapSpecCompiler::compile( spec, &error );

  // Red: the source-note branch never passed through textWithExpression, so the
  // invalid expression was ignored and compile succeeded with empty static text.
  CHECK( layout == nullptr );
  CHECK( error.contains( QStringLiteral( "invalid expression" ) ) );
}

TEST_CASE( "mapspec validation: constraint edge and direction use closed vocabularies "
           "[F-S-agent-mapspec-01-04]",
           "[agent][swarm_w4_12][mapspec]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec(
    "w4-12-constraint-vocabulary", Json::Value() );
  const std::string first = sicnu::agent::mapspec::appendMapSpecItem(
    spec, "titles", rectItem( "", 10.0, 10.0, 50.0, 8.0 ) );
  const std::string second = sicnu::agent::mapspec::appendMapSpecItem(
    spec, "titles", rectItem( "", 10.0, 24.0, 50.0, 8.0 ) );
  REQUIRE( first == "title-1" );
  REQUIRE( second == "title-2" );

  const auto addConstraint = [ & ]( const std::string &id, const std::string &kind,
                                    const std::string &member, const std::string &value ) {
    Json::Value constraint( Json::objectValue );
    constraint["id"] = id;
    constraint["kind"] = kind;
    constraint["items"].append( first );
    constraint["items"].append( second );
    constraint[member] = value;
    spec["constraints"].append( constraint );
  };
  addConstraint( "c-align", "align", "edge", "tops" );
  addConstraint( "c-stack", "stack", "direction", "downwards" );
  addConstraint( "c-distribute", "distribute", "direction", "sideways" );

  const std::vector<std::string> problems = sicnu::agent::mapspec::validateMapSpec( spec );

  // Red: validation required only a string, so all three misspelled closed-set
  // values passed and the solver later failed with an opaque unknown-direction
  // residual instead of a document validation problem.
  CHECK( hasProblemContaining( problems, "c-align: align constraint needs edge" ) );
  CHECK( hasProblemContaining( problems, "c-stack: stack constraint needs direction" ) );
  CHECK( hasProblemContaining( problems, "c-distribute: distribute constraint needs direction" ) );
}

TEST_CASE( "mapspec validation: output formats include managed svg delivery "
           "[F-S-agent-mapspec-01-05]",
           "[agent][swarm_w4_12][mapspec]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec(
    "w4-12-output-svg", Json::Value() );
  spec["output"]["formats"].append( "svg" );

  // Red: svg was rejected even though the governed export surface implements it.
  CHECK( sicnu::agent::mapspec::validateMapSpec( spec ).empty() );

  spec["output"]["formats"].append( "tiff" );
  CHECK( hasProblemContaining( sicnu::agent::mapspec::validateMapSpec( spec ),
                               "output.formats entries" ) );
}

TEST_CASE( "mapspec conditions: page pruning removes dependent constraints "
           "[R1-agent-P3-73]",
           "[agent][swarm_w4_12][mapspec]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec(
    "w4-12-page-if-constraints", Json::Value() );
  spec["page"]["page_if"] = "has(mode) and mode == 'dark'";
  const std::string first = sicnu::agent::mapspec::appendMapSpecItem(
    spec, "titles", rectItem( "", 10.0, 10.0, 50.0, 8.0 ) );
  const std::string second = sicnu::agent::mapspec::appendMapSpecItem(
    spec, "titles", rectItem( "", 10.0, 24.0, 50.0, 8.0 ) );

  Json::Value constraint( Json::objectValue );
  constraint["id"] = "c-align";
  constraint["kind"] = "align";
  constraint["edge"] = "top";
  constraint["items"].append( first );
  constraint["items"].append( second );
  spec["constraints"].append( constraint );

  Json::Value context( Json::objectValue );
  std::vector<std::string> errors;
  sicnu::agent::mapspec::resolveMapSpecConditions( spec, context, &errors );

  // Red: the page-0 titles were removed while the document-level align
  // constraint remained behind as a dangling reference, failing validation.
  CHECK( spec["titles"].size() == 0 );
  CHECK( spec["constraints"].size() == 0 );
  CHECK( sicnu::agent::mapspec::validateMapSpec( spec ).empty() );
}

TEST_CASE( "mapspec compiler: failed vector chart binding leaves a visible error label "
           "[F-S-agent-mapspec-01-03]",
           "[agent][swarm_w4_12][mapspec]" )
{
  ensureW412App();
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec(
    "w4-12-chart-binding-error", Json::Value() );
  Json::Value item = rectItem( "chart-1", 10.0, 30.0, 80.0, 50.0 );
  item["chart"]["kind"] = "bar";
  item["chart"]["binding"]["mode"] = "vector_expression";
  item["chart"]["binding"]["layer"] = "w4-12-missing-vector-layer";
  item["chart"]["binding"]["x_expression"] = "\"x\"";
  item["chart"]["binding"]["y_expression"] = "\"y\"";
  spec["charts"].append( item );

  QString error;
  QgsPrintLayout *layout = sicnu::agent::mapspec::MapSpecCompiler::compile( spec, &error );
  REQUIRE( layout != nullptr );

  auto &layouts = sicnu::agent::layout_tools::LayoutService::instance();
  QgsLayoutItem *compiled = layouts.findItem( layout, QStringLiteral( "chart-1" ) );
  auto *label = qobject_cast<QgsLayoutItemLabel *>( compiled );

  // Red: the original unbound native chart kept the id and a path-less picture
  // placeholder was added instead, so the label cast and text assertion failed.
  REQUIRE( label != nullptr );
  CHECK( label->text().contains( QStringLiteral( "[chart error:" ) ) );
  CHECK( layouts.findItem( layout, QStringLiteral( "chart-1-placeholder" ) ) == nullptr );
  layouts.deleteLayout( QStringLiteral( "w4-12-chart-binding-error" ) );
}

TEST_CASE( "series planner: table rows reject degenerate extents like vector rows "
           "[R1-agent-P3-78]",
           "[agent][swarm_w4_12][mapspec]" )
{
  Json::Value definition( Json::objectValue );
  definition["type"] = "table";
  Json::Value row( Json::objectValue );
  row["extent"].append( 10.0 );
  row["extent"].append( 20.0 );
  row["extent"].append( 10.0 );
  row["extent"].append( 21.0 );
  definition["rows"].append( row );

  std::vector<std::string> problems;
  const Json::Value rows = sicnu::agent::mapspec::seriesDefinitionToRows( definition, &problems );

  // Red: the table parser accepted xmin == xmax and only validateMapSpec failed later.
  CHECK( rows.isNull() );
  CHECK( hasProblemContaining( problems, "xmin < xmax" ) );
}
