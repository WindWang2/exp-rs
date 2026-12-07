// tests/test_agent_swarm_w1_04.cpp
//
// Regression corpus for code-review cluster W1-04 (module: agent/cartography).
// One TEST_CASE per fixed finding; each case fails on the pre-fix code.
//
// Runs inside the test_mapspec binary (same harness main: QgsApplication,
// SICNU_CARTOGRAPHY_DIR pointing at the shipped catalogs).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "agent/cartography/chart_registry.h"
#include "agent/cartography/composition.h"
#include "agent/cartography/quality.h"
#include "agent/cartography/registry.h"
#include "agent/cartography/solution_registry.h"
#include "agent/cartography/style_compiler.h"
#include "agent/cartography/style_spec.h"
#include "agent/cartography/typography.h"
#include "agent/layout_tools/layout_service.h"
#include "agent/spatial_tools/spatial_tool.h"

#include <qgsapplication.h>
#include <qgslayoutitemchart.h>
#include <qgsmultibandcolorrenderer.h>
#include <qgsprintlayout.h>
#include <qgsproject.h>
#include <qgsvectorlayer.h>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace sicnu::agent::cartography;
using sicnu::agent::layout_tools::LayoutService;

namespace {

Json::Value w104RectItem( const std::string &id, double x, double y, double w, double h )
{
  Json::Value item( Json::objectValue );
  item["id"] = id;
  Json::Value rect( Json::arrayValue );
  rect.append( x );
  rect.append( y );
  rect.append( w );
  rect.append( h );
  item["rect_mm"] = rect;
  return item;
}

Json::Value w104Spec( double pageW, double pageH )
{
  Json::Value spec( Json::objectValue );
  spec["page"]["width_mm"] = pageW;
  spec["page"]["height_mm"] = pageH;
  return spec;
}

void w104WriteFile( const QString &path, const std::string &contents )
{
  QFile file( path );
  REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
  file.write( contents.c_str() );
  file.close();
}

/// This binary uses Catch2WithMain, so unlike test_mapspec it has no
/// QgsApplication harness. LayoutService/QgsProject/renderer cases need one;
/// create it once and keep it alive for the process (same pattern as the app
/// swarm binaries).
QgsApplication *w104EnsureApp()
{
  if ( QCoreApplication::instance() )
    return qobject_cast<QgsApplication *>( QCoreApplication::instance() );

  qputenv( "QT_QPA_PLATFORM", "offscreen" );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "agent-swarm-w1-04" ) );

  static int argc = 1;
  static char arg0[] = "test_agent_swarm_w1_04";
  static char *argv[] = { arg0, nullptr };
  auto *app = new QgsApplication( argc, argv, true );
  QgsApplication::initQgis();
  QgsProject::instance()->clear();
  return app;
}

} // namespace

// ---------------------------------------------------------------------------
// F-S-agent-cartography-01-02 — a non-integer pages entry is refused.
// ---------------------------------------------------------------------------
TEST_CASE( "export tool: a non-integer pages entry is refused, not dropped "
           "[F-S-agent-cartography-01-02]",
           "[w1-04][cartography][export]" )
{
  w104EnsureApp();
  auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();
  registry.registerBuiltinTools();
  const auto tool = registry.find( "cartography:export" );
  REQUIRE( tool.has_value() );

  LayoutService &layouts = LayoutService::instance();
  const QString name = QStringLiteral( "w1-04-export-pages" );
  layouts.deleteLayout( name );
  REQUIRE( layouts.createLayout( name ) != nullptr );

  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  Json::Value input( Json::objectValue );
  input["layout"] = name.toStdString();
  input["format"] = "png";
  input["directory"] = dir.path().toStdString();
  input["pages"].append( "1" ); // a string where an integer index is declared
  const auto result = ( *tool )->execute( input );
  layouts.deleteLayout( name );

  CHECK_FALSE( result.success );
  CHECK( result.errorCode == "INVALID_PARAMETER" );
  CHECK( result.error.find( "integers" ) != std::string::npos );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-01-03 — token and recipe references are live checks.
// ---------------------------------------------------------------------------
TEST_CASE( "lint catalog: token and recipe references are live checks "
           "[F-S-agent-cartography-01-03]",
           "[w1-04][cartography][lint]" )
{
  QTemporaryDir componentsDir;
  QTemporaryDir solutionsDir;
  REQUIRE( componentsDir.isValid() );
  REQUIRE( solutionsDir.isValid() );
  w104WriteFile( componentsDir.filePath( QStringLiteral( "dangling.json" ) ),
                 R"({"id":"test/w1-04-dangling","category":"text","version":1,)"
                 R"("style_tokens":["colors.does_not_exist"]})" );
  w104WriteFile( solutionsDir.filePath( QStringLiteral( "recipe.json" ) ),
                 R"({"id":"solution.test.w1-04","version":1,"kind":"solution_template",)"
                 R"("title":"t","tasks":["flood"],"modalities":["sar"],)"
                 R"("input_contracts":[{"name":"primary","kind":"raster","required":true}],)"
                 R"("analysis_recipe":"harness.does_not_exist","map_template":"water-flood-a4l"})" );

  auto &registry = sicnu::agent::spatial_tools::SpatialToolRegistry::instance();
  registry.registerBuiltinTools();
  const auto lint = registry.find( "cartography:lint_catalog" );
  REQUIRE( lint.has_value() );

  // Snapshot the registries' current catalog roots so the mutation below is
  // undone exactly (Catch2 randomizes case order).
  const QString previousComponents = ComponentRegistry::instance().directory();
  const QString previousSolutions = SolutionRegistry::instance().directory();
  ComponentRegistry::instance().setDirectory( componentsDir.path() );
  ComponentRegistry::instance().reload();
  SolutionRegistry::instance().setDirectory( solutionsDir.path() );
  SolutionRegistry::instance().reload();

  const auto result = ( *lint )->execute( Json::Value( Json::objectValue ) );

  ComponentRegistry::instance().setDirectory( previousComponents );
  ComponentRegistry::instance().reload();
  SolutionRegistry::instance().setDirectory( previousSolutions );
  SolutionRegistry::instance().reload();

  REQUIRE( result.success );
  bool tokenReported = false;
  bool recipeReported = false;
  for ( const auto &check : result.output["checks"] )
  {
    const std::string name = check.get( "check", "" ).asString();
    for ( const auto &problem : check["problems"] )
    {
      const std::string text = problem.asString();
      if ( name == "token_registry" &&
           text.find( "colors.does_not_exist" ) != std::string::npos )
        tokenReported = true;
      if ( name == "solution_references" &&
           text.find( "harness.does_not_exist" ) != std::string::npos )
        recipeReported = true;
    }
  }
  CHECK( tokenReported );
  CHECK( recipeReported );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-02-03 — inline points need finite numbers.
// ---------------------------------------------------------------------------
TEST_CASE( "charts: inline points need finite values [F-S-agent-cartography-02-03]",
           "[w1-04][cartography][chart]" )
{
  Json::Value chart( Json::objectValue );
  chart["kind"] = "pie";
  chart["binding"]["mode"] = "inline";
  Json::Value point( Json::objectValue );
  point["label"] = "a";
  chart["binding"]["data"].append( point ); // no value at all

  bool sawMissing = false;
  for ( const auto &problem : validateChartSpec( chart ) )
    sawMissing = sawMissing || problem.find( "needs a finite numeric value" ) != std::string::npos;
  CHECK( sawMissing );

  chart["binding"]["data"][0]["value"] = std::numeric_limits<double>::quiet_NaN();
  bool sawNonFinite = false;
  for ( const auto &problem : validateChartSpec( chart ) )
    sawNonFinite = sawNonFinite || problem.find( "value must be a finite number" ) != std::string::npos;
  CHECK( sawNonFinite );

  // Parts-based bars legitimately declare their numbers per part.
  Json::Value stacked( Json::objectValue );
  stacked["kind"] = "stacked_bar";
  stacked["binding"]["mode"] = "inline";
  stacked["binding"]["data"].append( Json::Value( Json::objectValue ) );
  stacked["binding"]["data"][0]["label"] = "b";
  stacked["binding"]["data"][0]["parts"].append( Json::Value( Json::objectValue ) );
  stacked["binding"]["data"][0]["parts"][0]["value"] = 2.5;
  CHECK( validateChartSpec( stacked ).empty() );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-02-04 — bindNativeChart refuses non-native kinds.
// ---------------------------------------------------------------------------
TEST_CASE( "bindNativeChart: non-native kinds are refused [F-S-agent-cartography-02-04]",
           "[w1-04][cartography][chart]" )
{
  w104EnsureApp();
  LayoutService &layouts = LayoutService::instance();
  const QString name = QStringLiteral( "w1-04-chart-binding" );
  layouts.deleteLayout( name );
  QgsPrintLayout *layout = layouts.createLayout( name );
  REQUIRE( layout != nullptr );
  auto *vector = new QgsVectorLayer( QStringLiteral( "Point?field=v:double" ),
                                     QStringLiteral( "w1-04-chart-layer" ), QStringLiteral( "memory" ) );
  REQUIRE( vector->isValid() );
  QgsProject::instance()->addMapLayer( vector );
  auto *chartItem = new QgsLayoutItemChart( layout );

  Json::Value chart( Json::objectValue );
  chart["kind"] = "table"; // not expressible by the native plot family
  chart["binding"]["mode"] = "vector_expression";
  chart["binding"]["layer"] = "w1-04-chart-layer";
  chart["binding"]["y_expression"] = "v";
  QString error;
  CHECK_FALSE( bindNativeChart( chartItem, chart, &error ) );
  CHECK( error.contains( QLatin1String( "bar|line|area|scatter|histogram" ) ) );

  chart["kind"] = "bar"; // a native kind binds
  error.clear();
  CHECK( bindNativeChart( chartItem, chart, &error ) );

  delete chartItem;
  layouts.deleteLayout( name );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-02-01 — malformed page dimensions are reported.
// ---------------------------------------------------------------------------
TEST_CASE( "composition: a non-numeric page dimension is reported, not thrown "
           "[F-S-agent-cartography-02-01]",
           "[w1-04][cartography][composition]" )
{
  Json::Value spec = w104Spec( 297.0, 210.0 );
  spec["page"]["width_mm"] = "297"; // string, not a number
  CompositionResult result;
  CHECK_NOTHROW( result = resolveComposition( spec, 12.0 ) );
  bool reported = false;
  for ( const std::string &note : result.unsatisfied )
    reported = reported || note.find( "must be finite numbers" ) != std::string::npos;
  CHECK( reported );

  // The scoped entry point follows the same contract.
  Json::Value scoped = w104Spec( 297.0, 210.0 );
  scoped["page"]["height_mm"] = Json::Value( Json::objectValue );
  CHECK_NOTHROW( resolveCompositionScoped( scoped, 12.0, {} ) );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-02-02 — a distribute that does not fit fails.
// ---------------------------------------------------------------------------
TEST_CASE( "composition: a distribute that does not fit fails instead of stacking "
           "[F-S-agent-cartography-02-02]",
           "[w1-04][cartography][composition]" )
{
  Json::Value spec = w104Spec( 300.0, 200.0 );
  spec["labels"].append( w104RectItem( "a", 10, 40, 20, 10 ) );
  spec["labels"].append( w104RectItem( "b", 40, 40, 60, 10 ) );
  spec["labels"].append( w104RectItem( "c", 60, 40, 30, 10 ) ); // span 60 < 20+60
  Json::Value constraint( Json::objectValue );
  constraint["kind"] = "distribute";
  constraint["direction"] = "horizontal";
  constraint["items"].append( "a" );
  constraint["items"].append( "b" );
  constraint["items"].append( "c" );
  spec["constraints"].append( constraint );

  const CompositionResult result = resolveComposition( spec, 12.0 );
  CHECK( result.constraintsSolved == 0 ); // not "solved" by piling b onto c
  CHECK( spec["labels"][1]["rect_mm"][0].asDouble() == Catch::Approx( 40.0 ) );
  bool reported = false;
  for ( const auto &violation : result.violated )
    reported = reported || violation.reason.find( "too small" ) != std::string::npos;
  CHECK( reported );
}

// ---------------------------------------------------------------------------
// R1-agent-P2-02 — jsoncpp type mismatches never escape as exceptions.
// ---------------------------------------------------------------------------
TEST_CASE( "json guards: non-string constraint text and non-numeric rects never throw "
           "[R1-agent-P2-02]",
           "[w1-04][cartography][json]" )
{
  Json::Value spec = w104Spec( 300.0, 200.0 );
  spec["labels"].append( w104RectItem( "a", 10, 40, 20, 10 ) );
  spec["labels"].append( w104RectItem( "b", 40, 40, 20, 10 ) );
  Json::Value below( Json::objectValue );
  below["kind"] = "below";
  below["items"].append( "a" );
  below["items"].append( "b" );
  below["edge"] = 3;      // numeric where a string is documented
  below["direction"] = 4; // ditto
  spec["constraints"].append( below );
  CHECK_NOTHROW( resolveComposition( spec, 12.0 ) );

  // structuralDigest reads page and rect components without type guards.
  Json::Value digestSpec = w104Spec( 297.0, 210.0 );
  digestSpec["page"]["width_mm"] = "297";
  digestSpec["labels"].append( w104RectItem( "a", 10, 40, 20, 10 ) );
  digestSpec["labels"][0]["rect_mm"][1] = "40";
  CHECK_NOTHROW( structuralDigest( digestSpec ) );
  CHECK( !structuralDigest( digestSpec ).empty() );
}

// ---------------------------------------------------------------------------
// R1-agent-P2-04 — a Blocked hard constraint does not veto soft applications.
// ---------------------------------------------------------------------------
TEST_CASE( "composition: a Blocked hard constraint does not veto soft applications "
           "[R1-agent-P2-04]",
           "[w1-04][cartography][composition]" )
{
  Json::Value spec = w104Spec( 300.0, 200.0 );
  spec["labels"].append( w104RectItem( "a", 10, 10, 20, 10 ) );
  Json::Value noRect( Json::objectValue ); // follower "b" has no rect: permanently Blocked
  noRect["id"] = "b";
  spec["labels"].append( noRect );
  spec["labels"].append( w104RectItem( "c", 10, 100, 20, 10 ) );
  spec["labels"].append( w104RectItem( "d", 120, 120, 20, 10 ) );
  Json::Value blocked( Json::objectValue );
  blocked["id"] = "blocked-hard";
  blocked["kind"] = "below";
  blocked["items"].append( "a" );
  blocked["items"].append( "b" );
  spec["constraints"].append( blocked );
  Json::Value soft( Json::objectValue );
  soft["id"] = "soft-move";
  soft["kind"] = "below";
  soft["hardness"] = "soft";
  soft["items"].append( "c" );
  soft["items"].append( "d" );
  spec["constraints"].append( soft );

  const CompositionResult result = resolveComposition( spec, 12.0 );
  CHECK( result.softSatisfied == 1 );
  CHECK( spec["labels"][3]["rect_mm"][1].asDouble() == Catch::Approx( 122.0 ) );
  for ( const auto &decision : result.decisions )
    CHECK_FALSE( decision.outcome == "rejected" );
}

// ---------------------------------------------------------------------------
// R1-agent-P2-05 — text repair uses the item's own sheet.
// ---------------------------------------------------------------------------
TEST_CASE( "quality: text repair respects the item's own sheet [R1-agent-P2-05]",
           "[w1-04][cartography][quality]" )
{
  Json::Value spec = w104Spec( 210.0, 297.0 );
  spec["pages"].append( Json::Value( Json::objectValue ) );
  spec["pages"][0]["width_mm"] = 100.0; // page 1 is much smaller than page 0
  spec["pages"][0]["height_mm"] = 80.0;
  spec["labels"].append( w104RectItem( "long", 5, 5, 40, 10 ) );
  spec["labels"][0]["page"] = 1;
  std::string text;
  while ( text.size() < 60 )
    text += "ABCDE";
  spec["labels"][0]["text"] = text;
  spec["labels"][0]["font"]["size_pt"] = 9;

  Json::Value report( Json::objectValue );
  report["issues"].append( Json::Value( Json::objectValue ) );
  report["issues"][0]["code"] = "MAP_TEXT_OVERFLOW";
  report["issues"][0]["item_id"] = "long";
  report["issues"][0]["repairable"] = true;

  repairMapSpec( spec, report );

  const Json::Value &rect = spec["labels"][0]["rect_mm"];
  CHECK( rect[0].asDouble() + rect[2].asDouble() <= 100.0 + 1e-6 );
  CHECK( rect[1].asDouble() + rect[3].asDouble() <= 80.0 + 1e-6 );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-05-02 — broken template files become load problems.
// ---------------------------------------------------------------------------
TEST_CASE( "template registry: broken template files are reported as load problems "
           "[F-S-agent-cartography-05-02]",
           "[w1-04][cartography][registry]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  w104WriteFile( dir.filePath( QStringLiteral( "broken.json" ) ), "{ not json" );
  w104WriteFile( dir.filePath( QStringLiteral( "noid.json" ) ), R"({"extends":"x"})" );

  TemplateRegistry &templates = TemplateRegistry::instance();
  const QString previous = templates.directory();
  templates.setDirectory( dir.path() );
  templates.reload();
  const QStringList problems = templates.loadProblems();
  templates.setDirectory( previous );
  templates.reload();

  int fileProblems = 0;
  for ( const QString &problem : problems )
    if ( problem.contains( QLatin1String( "broken.json" ) ) ||
         problem.contains( QLatin1String( "noid.json" ) ) )
      ++fileProblems;
  CHECK( fileProblems == 2 );
}

// ---------------------------------------------------------------------------
// R1-agent-P2-09 — multiband bands come from the declaration, range-checked.
// ---------------------------------------------------------------------------
TEST_CASE( "style compiler: multiband bands are declared and range-checked "
           "[R1-agent-P2-09]",
           "[w1-04][cartography][style]" )
{
  w104EnsureApp();
  Json::Value block( Json::objectValue );
  block["renderertype"] = "multiband_color";
  block["bands"]["red"] = 2;
  block["bands"]["green"] = 1;
  block["bands"]["blue"] = 1;
  QString error;
  QgsRasterRenderer *renderer = buildRasterRenderer( block, 3, &error );
  REQUIRE( renderer != nullptr );
  auto *multiband = dynamic_cast<QgsMultiBandColorRenderer *>( renderer );
  REQUIRE( multiband != nullptr );
  CHECK( multiband->redBand() == 2 );
  CHECK( multiband->greenBand() == 1 );
  CHECK( multiband->blueBand() == 1 );
  delete renderer;

  // Defaults 3,2,1 no longer fabricate a three-band render on a 2-band raster.
  Json::Value defaults( Json::objectValue );
  defaults["renderertype"] = "multiband_color";
  error.clear();
  renderer = buildRasterRenderer( defaults, 2, &error );
  CHECK( renderer == nullptr );
  CHECK( error.contains( QLatin1String( "out of range" ) ) );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-06-02 — malformed style fields are problems, not throws.
// ---------------------------------------------------------------------------
TEST_CASE( "style spec: malformed kind/resampling/blend_mode are problems "
           "[F-S-agent-cartography-06-02]",
           "[w1-04][cartography][style]" )
{
  Json::Value doc( Json::objectValue );
  doc["id"] = "style.test";
  doc["version"] = 1;
  doc["kind"] = 7; // non-string
  doc["raster"]["renderertype"] = "singleband_gray";
  doc["raster"]["resampling"] = 4; // non-string
  doc["vector"]["renderertype"] = "simple";
  doc["vector"]["blend_mode"] = true; // non-string

  std::vector<std::string> problems;
  CHECK_NOTHROW( problems = validateStyleSpec( doc ) );
  int saw = 0;
  for ( const std::string &problem : problems )
  {
    saw += problem.find( "kind must be" ) != std::string::npos;
    saw += problem.find( "resampling" ) != std::string::npos;
    saw += problem.find( "blend_mode" ) != std::string::npos;
  }
  CHECK( saw == 3 );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-06-03 — container token cycles stop at the budget.
// ---------------------------------------------------------------------------
TEST_CASE( "style spec: self-referential container tokens stop at the depth budget "
           "[F-S-agent-cartography-06-03]",
           "[w1-04][cartography][style]" )
{
  Json::Value tokens( Json::objectValue );
  tokens["a"]["x"] = "token:a"; // container-valued token referencing itself
  Json::Value spec( Json::objectValue );
  spec["ref"] = "token:a";

  std::vector<std::string> problems;
  Json::Value resolved;
  CHECK_NOTHROW( resolved = resolveStyleTokens( spec, tokens, &problems ) );
  CHECK( resolved.isObject() );
  CHECK_FALSE( problems.empty() );
}

// ---------------------------------------------------------------------------
// F-S-agent-cartography-06-01 (+ R1-agent-P2-10, same defect) — hard-break
// truncation past kMaxWrappedLines is reported.
// ---------------------------------------------------------------------------
TEST_CASE( "typography: more than 64 hard breaks are reported as truncated "
           "[F-S-agent-cartography-06-01]",
           "[w1-04][cartography][typography]" )
{
  std::string text;
  for ( int i = 0; i < 70; ++i )
  {
    text += "L" + std::to_string( i );
    if ( i < 69 )
      text += "\n";
  }
  bool lineBudgetHit = false;
  const std::vector<std::string> lines =
    wrapTextMmBudgeted( text, 1000.0, 9.0, &lineBudgetHit );
  CHECK( lineBudgetHit );
  CHECK( lines.size() <= static_cast<size_t>( kMaxWrappedLines ) );

  TextFitRequest request;
  request.text = text;
  request.boxWidthMm = 120.0;
  request.boxHeightMm = 300.0;
  request.fontPt = 9.0;
  request.policy = "overflow_report";
  const TextFitReport report = fitTextIntoBox( request );
  CHECK( report.truncated );
}
