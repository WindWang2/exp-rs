// tests/test_agent_swarm_w4_08.cpp
//
// Regression corpus for code-review cluster W4-08 (module: agent/cartography).
// One TEST_CASE per fixed finding; each case fails on the pre-fix code.

#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "agent/cartography/cartography_tools.h"
#include "agent/cartography/chart_registry.h"
#include "agent/cartography/composition.h"
#include "agent/cartography/design_tokens.h"
#include "agent/cartography/export.h"
#include "agent/cartography/produce.h"
#include "agent/cartography/quality.h"
#include "agent/cartography/registry.h"
#include "agent/cartography/solution_registry.h"
#include "agent/cartography/typography.h"
#include "agent/mapspec/mapspec.h"
#include "agent/spatial_tools/spatial_tool.h"

#include <QString>

#include <string>
#include <vector>

namespace {

sicnu::agent::spatial_tools::SpatialToolPtr cartographyTool( const std::string &name )
{
  sicnu::agent::cartography::registerCartographyTools();
  const auto tool = sicnu::agent::spatial_tools::SpatialToolRegistry::instance().find( name );
  REQUIRE( tool.has_value() );
  return *tool;
}

bool schemaRequires( const Json::Value &schema, const std::string &property )
{
  if ( !schema.isObject() || !schema.isMember( "required" ) || !schema["required"].isArray() )
    return false;
  for ( const auto &required : schema["required"] )
    if ( required.isString() && required.asString() == property )
      return true;
  return false;
}

Json::Value w408RectItem( const std::string &id, double x, double y, double width, double height )
{
  Json::Value item( Json::objectValue );
  item["id"] = id;
  item["rect_mm"].append( x );
  item["rect_mm"].append( y );
  item["rect_mm"].append( width );
  item["rect_mm"].append( height );
  return item;
}

Json::Value w408Constraint( const std::string &kind, const std::vector<std::string> &ids )
{
  Json::Value constraint( Json::objectValue );
  constraint["kind"] = kind;
  for ( const auto &id : ids )
    constraint["items"].append( id );
  return constraint;
}

Json::Value w408RectOf( const Json::Value &spec, const char *collection, const std::string &id )
{
  for ( const auto &item : spec[collection] )
    if ( item.isObject() && item.get( "id", "" ).asString() == id )
      return item["rect_mm"];
  return Json::Value();
}

} // namespace

TEST_CASE( "cartography explain: item_id is required by the advertised schema [F-S-agent-cartography-01-04]",
           "[cartography][w4-08]" )
{
  const auto tool = cartographyTool( "cartography:explain" );
  CHECK( schemaRequires( tool->inputSchema(), "mapspec" ) );
  CHECK( schemaRequires( tool->inputSchema(), "item_id" ) );
  CHECK( tool->description().find( "item_id?" ) == std::string::npos );
}

TEST_CASE( "template preview: conditions resolve through the composition pass [F-S-agent-cartography-01-05]",
           "[cartography][w4-08]" )
{
  Json::Value rect( Json::arrayValue );
  rect.append( 15.0 );
  rect.append( 15.0 );
  rect.append( 120.0 );
  rect.append( 12.0 );
  Json::Value content( Json::objectValue );
  content["text"] = "conditional";
  content["visible_if"] = "has(statistics)";
  Json::Value slot( Json::objectValue );
  slot["role"] = "title.main";
  slot["accepts"] = "titles";
  slot["rect_mm"] = rect;
  slot["content"] = content;
  Json::Value descriptor( Json::objectValue );
  descriptor["id"] = "w4-08-condition-preview";
  descriptor["version"] = 2;
  descriptor["page"]["width_mm"] = 210.0;
  descriptor["page"]["height_mm"] = 297.0;
  descriptor["slots"].append( slot );
  QString registerError;
  REQUIRE( sicnu::agent::cartography::TemplateRegistry::instance().registerTemplate(
    descriptor, &registerError ) );

  Json::Value input( Json::objectValue );
  input["template"] = "w4-08-condition-preview";
  input["condition_context"] = Json::Value( Json::objectValue );
  const auto result = cartographyTool( "template:preview" )->execute( input );
  REQUIRE( result.success );
  REQUIRE( result.output["mapspec"]["titles"].isArray() );
  CHECK( result.output["mapspec"]["titles"].empty() );
}

TEST_CASE( "accuracy summary: non-string labels are typed input errors [F-S-agent-cartography-02-05]",
           "[cartography][w4-08]" )
{
  Json::Value binding( Json::objectValue );
  binding["matrix"]["labels"].append( "water" );
  binding["matrix"]["labels"].append( Json::Value( Json::objectValue ) );
  Json::Value first( Json::arrayValue );
  first.append( 8.0 );
  first.append( 2.0 );
  Json::Value second( Json::arrayValue );
  second.append( 1.0 );
  second.append( 9.0 );
  binding["matrix"]["rows"].append( first );
  binding["matrix"]["rows"].append( second );

  QString error;
  const auto rows = sicnu::agent::cartography::deriveAccuracySummaryRows( binding, &error );
  CHECK( rows.empty() );
  CHECK( error.contains( "labels must be strings" ) );
}

TEST_CASE( "accuracy summary: a perfect degenerate matrix does not report random-level kappa [F-S-agent-cartography-02-08]",
           "[cartography][w4-08]" )
{
  Json::Value binding( Json::objectValue );
  binding["matrix"]["labels"].append( "water" );
  Json::Value row( Json::arrayValue );
  row.append( 12.0 );
  binding["matrix"]["rows"].append( row );

  QString error;
  const auto rows = sicnu::agent::cartography::deriveAccuracySummaryRows( binding, &error );
  REQUIRE( rows.size() == 4 );
  CHECK( error.isEmpty() );
  CHECK( rows[0].second == 1.0 );
  CHECK( rows[1].first == QStringLiteral( "Kappa" ) );
  CHECK( rows[1].second == 1.0 );
}

TEST_CASE( "composition: non-convergence rollback is not overwritten by soft constraints [F-S-agent-cartography-02-06]",
           "[cartography][w4-08]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec( "w4-08-rollback", Json::Value() );
  spec["map_frames"].append( w408RectItem( "c1", 10.0, 10.0, 80.0, 60.0 ) );
  spec["map_frames"].append( w408RectItem( "c2", 150.0, 10.0, 80.0, 60.0 ) );
  spec["titles"].append( w408RectItem( "x", 70.0, 35.0, 20.0, 20.0 ) );
  Json::Value pullLeft = w408Constraint( "inside", { "c1", "x" } );
  pullLeft["id"] = "pull-left";
  Json::Value pullRight = w408Constraint( "inside", { "c2", "x" } );
  pullRight["id"] = "pull-right";
  Json::Value soft = w408Constraint( "below", { "c1", "x" } );
  soft["id"] = "soft-below";
  soft["gap_mm"] = 2.0;
  soft["hardness"] = "soft";
  soft["priority"] = 50;
  soft["weight"] = 1.0;
  spec["constraints"].append( pullLeft );
  spec["constraints"].append( pullRight );
  spec["constraints"].append( soft );

  const Json::Value preSolve = w408RectOf( spec, "titles", "x" );
  const sicnu::agent::cartography::CompositionResult result =
    sicnu::agent::cartography::resolveComposition( spec, 12.0 );
  REQUIRE_FALSE( result.converged );
  CHECK( w408RectOf( spec, "titles", "x" ) == preSolve );
}

TEST_CASE( "composition: relative placement refuses page overflow [F-S-agent-cartography-02-07]",
           "[cartography][w4-08]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec( "w4-08-overflow", Json::Value() );
  spec["map_frames"].append( w408RectItem( "ref", 10.0, 180.0, 50.0, 20.0 ) );
  spec["titles"].append( w408RectItem( "follower", 10.0, 10.0, 50.0, 10.0 ) );
  Json::Value below = w408Constraint( "below", { "ref", "follower" } );
  below["id"] = "below-overflow";
  below["gap_mm"] = 2.0;
  spec["constraints"].append( below );

  const Json::Value preSolve = w408RectOf( spec, "titles", "follower" );
  const sicnu::agent::cartography::CompositionResult result =
    sicnu::agent::cartography::resolveComposition( spec, 12.0 );
  CHECK( w408RectOf( spec, "titles", "follower" ) == preSolve );
  bool pageOverflow = false;
  for ( const auto &violation : result.violated )
    pageOverflow = pageOverflow || violation.reason.find( "page_overflow" ) != std::string::npos;
  CHECK( pageOverflow );
}

TEST_CASE( "composition pass: condition evaluation errors are reported [R1-agent-P3-07]",
           "[cartography][w4-08]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec( "w4-08-condition-error", Json::Value() );
  Json::Value title = w408RectItem( "title", 10.0, 10.0, 80.0, 10.0 );
  title["text"] = "kept on errors";
  title["visible_if"] = "has(";
  spec["titles"].append( title );
  spec["condition_context"] = Json::Value( Json::objectValue );

  const Json::Value composition = sicnu::agent::cartography::resolveCompositionPass( spec );
  REQUIRE( composition.isMember( "condition_errors" ) );
  REQUIRE( composition["condition_errors"].isArray() );
  REQUIRE_FALSE( composition["condition_errors"].empty() );
  CHECK( composition["condition_errors"][0].asString().find( "visible_if" ) != std::string::npos );
}

TEST_CASE( "composition: repeated soft writes record one application decision [R1-agent-P3-09]",
           "[cartography][w4-08]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec( "w4-08-soft-ledger", Json::Value() );
  Json::Value source = w408RectItem( "source", 10.0, 10.0, 100.0, 10.0 );
  source["text"] = "aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa aa";
  source["font"]["size_pt"] = 10.0;
  spec["labels"].append( source );
  Json::Value target = w408RectItem( "target", 10.0, 30.0, 10.0, 5.0 );
  target["min_size_mm"].append( 50.0 );
  target["min_size_mm"].append( 1.0 );
  spec["titles"].append( target );
  Json::Value fit = w408Constraint( "fit_content", { "target" } );
  fit["id"] = "fit-soft";
  fit["text_ref"] = "source";
  fit["hardness"] = "soft";
  fit["priority"] = 50;
  fit["weight"] = 1.0;
  spec["constraints"].append( fit );

  const sicnu::agent::cartography::CompositionResult result =
    sicnu::agent::cartography::resolveComposition( spec, 12.0 );
  int applied = 0;
  for ( const auto &decision : result.decisions )
    applied += decision.cid == "fit-soft" && decision.outcome == "applied" ? 1 : 0;
  CHECK( applied == 1 );
}

TEST_CASE( "design tokens: caller-supplied resolved metadata cannot break resolution [F-S-agent-cartography-03-05]",
           "[cartography][w4-08]" )
{
  Json::Value style( Json::objectValue );
  style["overrides"]["resolved"] = "caller-supplied scalar";
  const Json::Value tokens = sicnu::agent::cartography::resolveTokenSet( style );
  REQUIRE( tokens["resolved"].isObject() );
  CHECK( tokens["resolved"].isMember( "token_set" ) );
  CHECK( tokens["resolved"].isMember( "medium" ) );
}

TEST_CASE( "export json: projection carries the exact page files and cancellation state [F-S-agent-cartography-03-03]",
           "[cartography][w4-08]" )
{
  sicnu::agent::cartography::MapExportResult result;
  result.ok = true;
  result.path = "/tmp/page-1.png";
  result.pagePaths = { "/tmp/page-1.png", "/tmp/page-2.png" };
  const Json::Value out = sicnu::agent::cartography::mapExportResultToJson( result );
  REQUIRE( out["page_paths"].isArray() );
  CHECK( out["page_paths"].size() == 2 );
  CHECK( out["page_paths"][1].asString() == "/tmp/page-2.png" );
  CHECK( out.isMember( "cancelled" ) );
  CHECK_FALSE( out["cancelled"].asBool() );
}

TEST_CASE( "produce json: validation failure keeps the problems array [F-S-agent-cartography-03-02]",
           "[cartography][w4-08]" )
{
  sicnu::agent::cartography::ProduceResult result;
  result.error_code = "VALIDATION_FAILED";
  result.error = "MapSpec validation failed (see problems)";
  result.quality.append( "page missing" );
  const Json::Value out = sicnu::agent::cartography::produceResultToJson( result );
  REQUIRE( out["problems"].isArray() );
  REQUIRE( out["problems"].size() == 1 );
  CHECK( out["problems"][0].asString() == "page missing" );
}

TEST_CASE( "quality: legend columns repair is not counted when already applied [F-S-agent-cartography-04-02]",
           "[cartography][w4-08]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec( "w4-08-legend-density", Json::Value() );
  Json::Value legend = w408RectItem( "legend-1", 200.0, 180.0, 66.0, 20.0 ); // page-bound: growing down is impossible
  legend["max_entries"] = 10;
  legend["columns"] = 3; // target the repair would compute: ceil((8+10*4.5)/20) = 3
  spec["legends"].append( legend );

  Json::Value report( Json::objectValue );
  Json::Value entry( Json::objectValue );
  entry["code"] = "MAP_LEGEND_DENSITY";
  entry["repairable"] = true;
  entry["item_id"] = "legend-1";
  report["issues"].append( entry );
  CHECK( sicnu::agent::cartography::repairMapSpec( spec, report ) == 0 );
}

TEST_CASE( "quality: explicit page:0 charts are repositioned, never laundered into overlay_on [F-S-agent-cartography-04-05]",
           "[cartography][w4-08]" )
{
  Json::Value spec = sicnu::agent::mapspec::makeMapSpec( "w4-08-overlay", Json::Value() );
  spec["map_frames"].append( w408RectItem( "main", 12.0, 12.0, 200.0, 100.0 ) );
  Json::Value chart = w408RectItem( "chart-1", 30.0, 30.0, 40.0, 30.0 );
  chart["page"] = 0; // explicit page 0 must not disqualify the move repair
  spec["charts"].append( chart );

  Json::Value report( Json::objectValue );
  Json::Value entry( Json::objectValue );
  entry["code"] = "MAP_CHART_OVER_MAP";
  entry["repairable"] = true;
  entry["item_id"] = "chart-1";
  report["issues"].append( entry );
  CHECK( sicnu::agent::cartography::repairMapSpec( spec, report ) == 1 );
  const Json::Value moved = w408RectOf( spec, "charts", "chart-1" );
  CHECK( moved[1].asDouble() + 30.0 > 112.0 ); // moved below the frame
  CHECK_FALSE( spec["charts"][0].isMember( "overlay_on" ) );
}

TEST_CASE( "quality: measuring a page-less spec does not mutate it [R1-agent-P3-08]",
           "[cartography][w4-08]" )
{
  Json::Value spec( Json::objectValue );
  spec["layout_name"] = "w4-08-pageless";
  Json::Value report( Json::objectValue );
  report["issues"] = Json::Value( Json::arrayValue );
  CHECK( sicnu::agent::cartography::repairMapSpec( spec, report ) == 0 );
  CHECK_FALSE( spec.isMember( "page" ) );
}

TEST_CASE( "registry: template summary truncation never severs a UTF-8 sequence [F-S-agent-cartography-05-06]",
           "[cartography][w4-08]" )
{
  Json::Value descriptor( Json::objectValue );
  descriptor["id"] = "tmpl-utf8";
  // 60 ASCII bytes then a run of 3-byte CJK glyphs straddling the 157-byte cut.
  std::string description( 155, 'x' );
  description += "\xe4\xb8\xad\xe5\x9b\xbd"; // 中国 — the cut lands inside 国
  descriptor["description"] = description;
  const Json::Value summary = sicnu::agent::cartography::compactTemplateSummary( descriptor );
  const std::string out = summary["description"].asString();
  REQUIRE( out.size() <= 160 );
  // A severed sequence ends with a dangling lead/continuation byte; a clean
  // truncation ends on the ellipsis or a complete glyph boundary.
  const unsigned char tail = static_cast<unsigned char>( out[out.size() - 4] ); // before "..."
  CHECK( ( tail & 0x80 ) == 0 ); // 155 x's then no partial glyph survives
}

TEST_CASE( "registry: v1 upgrade derives required furniture from required_slots [F-S-agent-cartography-05-05]",
           "[cartography][w4-08]" )
{
  Json::Value descriptor( Json::objectValue );
  descriptor["id"] = "tmpl-v1";
  Json::Value slot( Json::objectValue );
  slot["role"] = "title.main";
  descriptor["required_slots"].append( slot );
  const Json::Value upgraded = sicnu::agent::cartography::upgradeTemplateDescriptor( descriptor );
  bool foundTitle = false;
  for ( const auto &required : upgraded["required_furniture"] )
    foundTitle = foundTitle ||
                 ( required.isObject() && required["role"].asString() == "title" );
  CHECK( foundTitle );
}

TEST_CASE( "solutions: registration resolves extends like the disk-load path [R1-agent-P3-13]",
           "[cartography][w4-08]" )
{
  const auto makeSolution = []( const char *id ) {
    Json::Value doc( Json::objectValue );
    doc["id"] = id;
    doc["version"] = 1;
    doc["kind"] = "solution_template";
    doc["title"] = id;
    doc["tasks"] = Json::Value( Json::arrayValue );
    doc["modalities"] = Json::Value( Json::arrayValue );
    doc["input_contracts"] = Json::Value( Json::arrayValue );
    doc["analysis_recipe"] = "recipe.x";
    doc["map_template"] = "tmpl.x";
    return doc;
  };
  auto &registry = sicnu::agent::cartography::SolutionRegistry::instance();
  Json::Value parent = makeSolution( "solution.w408.parent" );
  parent["quality_grade"] = "reviewed";
  parent["parent_only"] = "kept";
  REQUIRE( registry.registerSolution( parent ) );
  Json::Value child = makeSolution( "solution.w408.child" );
  child["extends"] = "solution.w408.parent";
  child["quality_grade"] = "experimental";
  REQUIRE( registry.registerSolution( child ) );
  const Json::Value found = registry.find( QStringLiteral( "solution.w408.child" ) );
  REQUIRE( found.isObject() );
  CHECK( found["parent_only"].asString() == "kept" );       // inherited field survives
  CHECK( found["quality_grade"].asString() == "experimental" ); // child wins
}

TEST_CASE( "typography: shrink_to_fit evaluates the floor and reports line-budget truncation [F-S-agent-cartography-06-04]",
           "[cartography][w4-08]" )
{
  // Floor-only fit: anything above 8pt wraps to two lines and blows the
  // 3.5mm height, so only the 8pt floor is representable.
  sicnu::agent::cartography::TextFitRequest floorOnly;
  floorOnly.text = "aaaa aaaa";
  floorOnly.boxWidthMm = 14.0;
  floorOnly.boxHeightMm = 3.53;
  floorOnly.fontPt = 20.0;
  floorOnly.fontPtMin = 8.0;
  floorOnly.policy = "shrink_to_fit";
  const auto floorReport = sicnu::agent::cartography::fitTextIntoBox( floorOnly );
  CHECK( floorReport.fits );
  CHECK( floorReport.fontPt <= 8.1 );

  // Line budget: 70 hard lines exceed kMaxWrappedLines even though the box
  // is generous — the report must carry truncated, never a clean fit.
  sicnu::agent::cartography::TextFitRequest budget;
  std::string manyLines;
  for ( int i = 0; i < 70; ++i )
    manyLines += "x\n";
  budget.text = manyLines;
  budget.boxWidthMm = 50.0;
  budget.boxHeightMm = 300.0;
  budget.fontPt = 9.0;
  budget.policy = "shrink_to_fit";
  const auto budgetReport = sicnu::agent::cartography::fitTextIntoBox( budget );
  CHECK( budgetReport.truncated );
  CHECK_FALSE( budgetReport.fits );
}
