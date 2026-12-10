// Workbench 10.0 — cartography operator family (goal WP-B, C-1)
//
// Runs inside the test_mapspec harness (same main(): QgsApplication + the
// shipped data/cartography catalog) and proves the operator adapters expose
// the SAME engine semantics agents get: registry registration (idempotent),
// validate/preflight/repair headless behavior, compose compiling a real
// layout and export delivering sha256 evidence — every result shaped so a
// workflow node can chain it.
#include <catch2/catch_test_macros.hpp>

#include "agent/cartography/cartography_operators.h"
#include "agent/mapspec/mapspec.h"
#include "agent/mapspec/mapspec_conditions.h"

#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/framework/rs_operator_registry.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

using namespace sicnu::agent::mapspec;

namespace
{

Json::Value frameSpec( const std::string &layoutName )
{
    Json::Value spec = makeMapSpec( layoutName, Json::Value() );
    appendMapSpecItem( spec, "map_frames", Json::Value() );
    Json::Value &frame = spec["map_frames"][0];
    Json::Value rect( Json::arrayValue );
    rect.append( 12 );
    rect.append( 24 );
    rect.append( 190 );
    rect.append( 160 );
    frame["rect_mm"] = rect;
    Json::Value extent( Json::arrayValue );
    extent.append( 116.0 );
    extent.append( 39.0 );
    extent.append( 117.0 );
    extent.append( 40.0 );
    frame["extent"] = extent;
    return spec;
}

Json::Value runOperator( const std::string &id, const Json::Value &params )
{
    auto op = sicnu::operators::RSOperatorRegistry::instance().create( id );
    REQUIRE( op != nullptr );
    sicnu::operators::RSOperatorContext context;
    return op->run( params, context );
}

} // namespace

TEST_CASE( "cartography operator family registers idempotently", "[cartography10][operators]" )
{
    sicnu::agent::cartography::initCartographyOperators();
    auto &registry = sicnu::operators::RSOperatorRegistry::instance();
    for ( const char *id : { "cartography:compose", "cartography:preflight",
                             "cartography:validate", "cartography:repair",
                             "cartography:export" } )
    {
        INFO( id );
        CHECK( registry.hasOperator( id ) );
        // Idempotent: a second init keeps factories alive and usable.
        CHECK( registry.create( id ) != nullptr );
    }
    sicnu::agent::cartography::initCartographyOperators();
    CHECK( registry.create( "cartography:validate" ) != nullptr );
}

TEST_CASE( "cartography:validate is pure and matches the engine", "[cartography10][operators]" )
{
    Json::Value params( Json::objectValue );
    Json::Value spec = makeMapSpec( "validate-good", Json::Value() );
    params["mapspec"] = spec;
    const Json::Value out = runOperator( "cartography:validate", params );
    CHECK( out["valid"].asBool() );
    CHECK( out["problems"].empty() );

    Json::Value bad( Json::objectValue );
    bad["kind"] = "map_spec"; // missing collections entirely
    bad["spec_version"] = 1;
    Json::Value badParams( Json::objectValue );
    badParams["mapspec"] = bad;
    const Json::Value badOut = runOperator( "cartography:validate", badParams );
    CHECK_FALSE( badOut["valid"].asBool() );
    CHECK( badOut["problems"].isArray() );
    CHECK( badOut["problems"].size() > 0 );
}

TEST_CASE( "cartography:preflight returns the quality report", "[cartography10][operators]" )
{
    Json::Value params( Json::objectValue );
    params["mapspec"] = frameSpec( "preflight-op-map" );
    const Json::Value out = runOperator( "cartography:preflight", params );
    // Tool-identical shape: the report IS the output and echoes the resolved
    // document as its `mapspec` member.
    CHECK( out.isMember( "quality_score" ) );
    CHECK( out["mapspec"].isObject() );
}

TEST_CASE( "cartography:repair reports an applied/still_reported ledger",
           "[cartography10][operators]" )
{
    Json::Value params( Json::objectValue );
    Json::Value spec = frameSpec( "repair-op-map" );
    // A title genuinely off the 297x210 page gives the repair pass something
    // honest to do (a rect-less title never trips MAP_OFF_PAGE, so a no-op
    // repair pass used to pass this test).
    Json::Value title( Json::objectValue );
    title["text"] = "Repair me";
    Json::Value offPageRect( Json::arrayValue );
    offPageRect.append( 500 );
    offPageRect.append( 400 );
    offPageRect.append( 60 );
    offPageRect.append( 12 );
    title["rect_mm"] = offPageRect;
    const std::string titleId = appendMapSpecItem( spec, "titles", title );
    REQUIRE( titleId == "title-1" );

    // Premise: preflight must actually report the off-page title before the
    // repair — otherwise the assertions below prove nothing.
    Json::Value preflightParams( Json::objectValue );
    preflightParams["mapspec"] = spec;
    const Json::Value before = runOperator( "cartography:preflight", preflightParams );
    bool reportedBefore = false;
    for ( const Json::Value &issue : before["issues"] )
        if ( issue["code"].asString() == "MAP_OFF_PAGE" &&
             issue["item_id"].asString() == titleId )
            reportedBefore = true;
    REQUIRE( reportedBefore );

    params["mapspec"] = spec;
    const Json::Value out = runOperator( "cartography:repair", params );
    // Tool-identical contract: bounded loop with per-pass ledger.
    CHECK( out.isMember( "repairs_applied" ) );
    CHECK( out.isMember( "iterations" ) );
    CHECK( out["repair_ledger"].isArray() );
    CHECK( out.isMember( "quality" ) );
    CHECK( out["mapspec"].isObject() );
    CHECK( out["iterations"].asInt() >= 0 );

    // The repair must have acted, not just looped: at least one repair
    // applied, and the ledger attributes an "applied" outcome to this
    // title's MAP_OFF_PAGE finding.
    CHECK( out["repairs_applied"].asInt() >= 1 );
    bool ledgerApplied = false;
    for ( const Json::Value &record : out["repair_ledger"] )
        if ( record["outcome"].asString() == "applied" &&
             record["item_id"].asString() == titleId &&
             record["code"].asString() == "MAP_OFF_PAGE" )
            ledgerApplied = true;
    CHECK( ledgerApplied );

    // And the repaired document must no longer report the same finding —
    // the repair moved the rect, it did not just count itself.
    Json::Value afterParams( Json::objectValue );
    afterParams["mapspec"] = out["mapspec"];
    const Json::Value after = runOperator( "cartography:preflight", afterParams );
    for ( const Json::Value &issue : after["issues"] )
        CHECK_FALSE( ( issue["code"].asString() == "MAP_OFF_PAGE" &&
                     issue["item_id"].asString() == titleId ) );
}

TEST_CASE( "cartography:compose compiles a layout and names it",
           "[cartography10][operators][compose]" )
{
    Json::Value params( Json::objectValue );
    params["mapspec"] = frameSpec( "compose-op-map" );
    const Json::Value out = runOperator( "cartography:compose", params );
    CHECK( out["compiled"].asBool() );
    CHECK( out["layout_name"].asString() == "compose-op-map" );
    CHECK( out["output"].asString() == "compose-op-map" );
    CHECK( out.isMember( "quality" ) );
    CHECK( out.isMember( "structural_digest" ) );
}

TEST_CASE( "cartography:export refuses unknown layouts and delivers evidence",
           "[cartography10][operators][export]" )
{
    sicnu::operators::RSOperatorContext context;

    // Unknown layout → typed failure, never a partial file.
    {
        auto op = sicnu::operators::RSOperatorRegistry::instance().create( "cartography:export" );
        REQUIRE( op );
        Json::Value params( Json::objectValue );
        params["layout"] = "no-such-layout-10";
        params["format"] = "png";
        QTemporaryDir dir;
        REQUIRE( dir.isValid() );
        params["directory"] = dir.path().toStdString();
        bool typed = false;
        try
        {
            op->run( params, context );
        }
        catch ( const sicnu::operators::RSOperatorError &e )
        {
            typed = e.code() != sicnu::operators::ErrorCode::Success;
            // The typed failure must be the unknown-layout refusal itself,
            // not any non-Success code an unrelated breakage could raise.
            CHECK( e.code() == sicnu::operators::ErrorCode::InvalidInputData );
        }
        CHECK( typed );
        // "Never a partial file" is only proven by inspecting the delivery
        // directory: an implementation that wrote a file before throwing
        // would leave it behind.
        CHECK( QDir( dir.path() ).entryList( QDir::Files | QDir::NoDotAndDotDot ).isEmpty() );
    }

    // Known layout (composed above) → atomic export with digest + "output".
    {
        Json::Value composeParams( Json::objectValue );
        composeParams["mapspec"] = frameSpec( "export-op-map" );
        runOperator( "cartography:compose", composeParams );

        QTemporaryDir dir;
        Json::Value params( Json::objectValue );
        params["layout"] = "export-op-map";
        params["format"] = "png";
        params["directory"] = dir.path().toStdString();
        params["dpi"] = 72;
        const Json::Value out = runOperator( "cartography:export", params );
        const std::string path = out["path"].asString();
        CHECK_FALSE( path.empty() );
        CHECK( out["output"].asString() == path );
        CHECK( QFile::exists( QString::fromStdString( path ) ) );
        CHECK( out["sha256"].asString().size() == 64 );
    }
}
