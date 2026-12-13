/***************************************************************************
 * test_contract_cross_surface_11.cpp — Cross-Surface Drift gates
 * (Platform 11.0, package F)
 *
 * Platform 10.0 bound schema↔sidecar and LabSpec↔registry. 11.0 closes the
 * remaining documentation/knowledge seams against the live registry:
 *
 *   X1 help ↔ registry      — every operator documented under data/help
 *                             resolves in the live registry (anti-phantom:
 *                             a renamed/removed operator must break help);
 *   X2 agent ↔ registry     — every prefixed id in the agent capability
 *                             knowledge resolves live (the knowledge layer
 *                             may not invent operators);
 *   X3 registry ↔ help      — help coverage of the live rs: surface is
 *                             monotone: the count may only grow; the exact
 *                             missing set is reported on failure so docs
 *                             debt stays visible and converging;
 *   X4 contract graph ↔ registry — operator nodes in the committed graph
 *                             snapshot resolve live, and every first-party
 *                             contract record appears in the snapshot with
 *                             its scientific_contract edge (conscious-diff
 *                             ritual: regenerating the snapshot is the only
 *                             way to change it).
 *
 * Offline, deterministic, bounded.
 ***************************************************************************/
#include "contracts/determinism_census.h"
#include "contracts/scientific_contract.h"

#include "agent/cartography/cartography_operators.h"
#include "operators/framework/rs_operator_registry.h"
#include "operators/rs/rs_operators_init.h"

#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include <algorithm>
#include <cstddef>
#include <regex>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

using namespace sicnu::contracts;

namespace
{
const std::string &sourceRoot()
{
    static const std::string root = CMAKE_SOURCE_DIR;
    return root;
}

bool readJsonFile( const std::string &path, Json::Value &out )
{
    std::ifstream in( path, std::ios::binary );
    if ( !in )
        return false;
    std::string text{ std::istreambuf_iterator<char>( in ),
                      std::istreambuf_iterator<char>() };
    if ( text.empty() )
        return false;
    Json::CharReaderBuilder b;
    std::string errs;
    std::istringstream is( text );
    return Json::parseFromStream( b, is, &out, &errs );
}

/// Live registry, all families.
std::set<std::string> liveIds()
{
    sicnu::operators::rs::initBuiltinRsOperators();
    // The cartography agents register through the agent-library seam after
    // the registry's call_once chain (cartography_operators.h).
    sicnu::agent::cartography::initCartographyOperators();
    std::set<std::string> ids;
    for ( const std::string &id :
          sicnu::operators::RSOperatorRegistry::instance().operatorNames() )
        ids.insert( id );
    return ids;
}

/// "operator.rs.band_math" → "rs:band_math"; non-operator keys skipped.
bool helpKeyToOperatorId( const std::string &key, std::string &out )
{
    if ( key.rfind( "operator.", 0 ) != 0 )
        return false;
    std::string rest = key.substr( 9 ); // after "operator."
    const auto dot = rest.find( '.' );
    if ( dot == std::string::npos || dot == 0 )
        return false;
    out = rest.substr( 0, dot ) + ":" + rest.substr( dot + 1 );
    return true;
}

std::vector<std::string> helpOperatorFiles()
{
    std::vector<std::string> out;
    const fs::path dir = fs::path( sourceRoot() ) / "data" / "help" / "operators";
    std::error_code ec;
    for ( const auto &entry : fs::directory_iterator( dir, ec ) )
        if ( entry.path().extension() == ".json" )
            out.push_back( entry.path().string() );
    std::sort( out.begin(), out.end() );
    return out;
}
} // namespace

/// Collect the operator ids a help document exposes. Two committed shapes
/// exist: an object keyed "operator.<family>.<name>", and a plain array of
/// topics whose keys/ids may embed the operator id.
void collectHelpIds( const Json::Value &doc, std::set<std::string> &out )
{
    if ( doc.isObject() )
    {
        for ( const auto &key : doc.getMemberNames() )
        {
            std::string id;
            if ( helpKeyToOperatorId( key, id ) )
            {
                out.insert( id );
                continue;
            }
            // Array-shaped files carry the "operator.<family>.<name>" token
            // as the VALUE of an "id" member.
            if ( doc[key].isString() && helpKeyToOperatorId( doc[key].asString(), id ) )
                out.insert( id );
            else if ( doc[key].isObject() || doc[key].isArray() )
                collectHelpIds( doc[key], out );
        }
    }
    else if ( doc.isArray() )
    {
        for ( const Json::Value &item : doc )
            collectHelpIds( item, out );
    }
    else if ( doc.isString() )
    {
        std::string id;
        if ( helpKeyToOperatorId( doc.asString(), id ) )
            out.insert( id );
    }
}

TEST_CASE( "help operator ids resolve in the live registry", "[crosssurface11]" )
{
    const auto live = liveIds();
    std::set<std::string> helpIds;
    for ( const std::string &file : helpOperatorFiles() )
    {
        Json::Value doc;
        REQUIRE( readJsonFile( file, doc ) );
        collectHelpIds( doc, helpIds );
    }
    CHECK( helpIds.size() >= 100 ); // live binding, not a vacuous directory scan
    for ( const std::string &id : helpIds )
    {
        INFO( "help id: " << id );
        CHECK( live.count( id ) == 1 );
    }
}

/// Remove C++ comments while preserving string/character literals. Keeping the
/// literals (rather than dropping the whole line) lets the implementation probe
/// match registration strings while preventing a commented-out or explanatory
/// mention of an id from masquerading as an implementation.
std::string stripCppComments( const std::string &text )
{
    enum class State { Normal, String, Character, LineComment, BlockComment };
    State state = State::Normal;
    std::string out;
    out.reserve( text.size() );
    for ( std::size_t i = 0; i < text.size(); ++i )
    {
        const char c = text[i];
        const char next = i + 1 < text.size() ? text[i + 1] : '\0';
        switch ( state )
        {
        case State::Normal:
            if ( c == '/' && next == '/' )
            {
                out.push_back( ' ' );
                out.push_back( ' ' );
                ++i;
                state = State::LineComment;
            }
            else if ( c == '/' && next == '*' )
            {
                out.push_back( ' ' );
                out.push_back( ' ' );
                ++i;
                state = State::BlockComment;
            }
            else
            {
                out.push_back( c );
                if ( c == '"' )
                    state = State::String;
                else if ( c == '\'' )
                    state = State::Character;
            }
            break;
        case State::String:
            out.push_back( c );
            if ( c == '\\' && i + 1 < text.size() )
                out.push_back( text[++i] );
            else if ( c == '"' )
                state = State::Normal;
            break;
        case State::Character:
            out.push_back( c );
            if ( c == '\\' && i + 1 < text.size() )
                out.push_back( text[++i] );
            else if ( c == '\'' )
                state = State::Normal;
            break;
        case State::LineComment:
            if ( c == '\n' )
            {
                out.push_back( c );
                state = State::Normal;
            }
            else
                out.push_back( ' ' );
            break;
        case State::BlockComment:
            if ( c == '*' && next == '/' )
            {
                out.push_back( ' ' );
                out.push_back( ' ' );
                ++i;
                state = State::Normal;
            }
            else
                out.push_back( c == '\n' ? '\n' : ' ' );
            break;
        }
    }
    return out;
}

/// Concatenated, comment-stripped agent sources. The scan is intentionally
/// cached: capability binding checks many ids, and re-walking/re-reading the
/// tree for each id makes the gate quadratic in the size of the taxonomy.
const std::string &agentSourceCorpus()
{
    static const std::string corpus = [] {
        std::string combined;
        std::error_code ec;
        const fs::path root = fs::path( sourceRoot() ) / "src" / "agent";
        std::filesystem::recursive_directory_iterator it(
            root, fs::directory_options::skip_permission_denied, ec );
        std::filesystem::recursive_directory_iterator end;
        while ( !ec && it != end )
        {
            std::error_code fileEc;
            const auto &p = it->path();
            const auto ext = p.extension().string();
            if ( it->is_regular_file( fileEc ) && ( ext == ".h" || ext == ".cpp" ) )
            {
                std::ifstream in( p.string(), std::ios::binary );
                const std::string text{ std::istreambuf_iterator<char>( in ),
                                        std::istreambuf_iterator<char>() };
                combined += stripCppComments( text );
                combined.push_back( '\n' );
            }
            it.increment( ec );
        }
        return combined;
    }();
    return corpus;
}

bool toolIdImplementedInAgentSources( const std::string &id )
{
    return agentSourceCorpus().find( "\"" + id + "\"" ) != std::string::npos;
}

TEST_CASE( "agent capability knowledge ids resolve in the live registry or the tool taxonomy",
           "[crosssurface11]" )
{
    const auto live = liveIds();
    int checked = 0;
    int boundToTools = 0;
    const fs::path dir = fs::path( sourceRoot() ) / "data" / "agent" / "capabilities";
    std::error_code ec;
    REQUIRE( fs::exists( dir ) );
    for ( const auto &entry : fs::directory_iterator( dir, ec ) )
    {
        if ( entry.path().extension() != ".json" )
            continue;
        Json::Value doc;
        REQUIRE( readJsonFile( entry.path().string(), doc ) );
        for ( const Json::Value &item : doc )
        {
            if ( !item.isObject() || !item.isMember( "id" ) )
                continue;
            const std::string id = item["id"].asString();
            if ( id.find( ':' ) == std::string::npos )
                continue; // family-less pseudo-entries
            if ( id.rfind( "family:", 0 ) == 0 )
                continue; // family_default pseudo-entries
            INFO( "agent capability id: " << id << " (" << entry.path().string() << ")" );
            // Operators bind to the live registry; agent tools bind to an
            // implementation anywhere under src/agent. Neither → phantom
            // knowledge.
            if ( live.count( id ) == 0 )
            {
                CHECK( toolIdImplementedInAgentSources( id ) );
                ++boundToTools;
            }
            ++checked;
        }
    }
    CHECK( checked >= 100 );
    CHECK( boundToTools >= 10 ); // the tool surface must be exercised, not vacuous
}

TEST_CASE( "help coverage of the live rs: surface is monotone", "[crosssurface11]" )
{
    const auto live = liveIds();
    std::set<std::string> helpIds;
    for ( const std::string &file : helpOperatorFiles() )
    {
        Json::Value doc;
        REQUIRE( readJsonFile( file, doc ) );
        collectHelpIds( doc, helpIds );
    }

    std::vector<std::string> missing;
    for ( const std::string &id : live )
        if ( id.rfind( "rs:", 0 ) == 0 && !helpIds.count( id ) )
            missing.push_back( id );

    // Monotone baseline: the 11.0 census counted the rs: help surface; the
    // number may only grow (docs debt must converge, never silently regress).
    // Count the rs: surface explicitly rather than helpIds.size(): future help
    // pages for other operator families must not mask an rs: regression.
    const std::size_t rsHelpCount = static_cast<std::size_t>( std::count_if(
        helpIds.begin(), helpIds.end(),
        []( const std::string &id ) { return id.rfind( "rs:", 0 ) == 0; } ) );
    CHECK( rsHelpCount >= 109 );

    if ( !missing.empty() )
    {
        std::string joined;
        for ( const std::string &id : missing )
            joined += "\n  - " + id;
        WARN( "rs: operators without a help page (" << missing.size() << "):" << joined );
    }
}

TEST_CASE( "committed contract graph snapshot mirrors the live surface",
           "[crosssurface11]" )
{
    const auto live = liveIds();
    Json::Value graph;
    REQUIRE( readJsonFile( sourceRoot() + "/data/contracts/contract_graph.snap.json",
                           graph ) );

    std::set<std::string> operatorNodes;
    for ( const Json::Value &node : graph["nodes"] )
        if ( node.isMember( "kind" ) && node["kind"].asString() == "operator"
             && node.isMember( "id" ) )
            operatorNodes.insert( node["id"].asString() );

    // Every snapshot operator node resolves live (no phantoms in the graph).
    int resolved = 0;
    for ( const std::string &id : operatorNodes )
    {
        INFO( "graph node: " << id );
        CHECK( live.count( id ) == 1 );
        ++resolved;
    }
    CHECK( resolved >= 100 );

    // Every first-party contract record appears in the snapshot as a node
    // (the conscious-diff ritual keeps the graph and the registry welded).
    int contractsInGraph = 0;
    std::vector<std::string> graphMissing;
    for ( const auto &[id, contract] : scientificContracts() )
    {
        ( void )contract;
        if ( operatorNodes.count( id ) == 0 )
        {
            graphMissing.push_back( id );
            continue;
        }
        ++contractsInGraph;
    }
    // Every rs: record must be welded into the graph snapshot (132 = the
    // 10.0 surface + the census-2.0 coverage sweep).
    CHECK( contractsInGraph >= 132 );
    // KNOWN scanner-scope gap (documented, platform-9-owned surface): the
    // graph's operator nodes come from OperatorParamScanner, which covers
    // src/operators only and does not parse lambda registrations / inline
    // schema bodies. The four io: fabric operators used to be absent for
    // this reason but are registered src/operators sources, so the graph
    // snapshot was regenerated with them (they are welded in now); the
    // remaining gap is the cartography: adapters, whose tools are registered
    // through lambdas / inline schema bodies the scanner does not parse.
    // cartography:produce joined the set on master: it carries a contract
    // record (determinism_census) but no operator node — the same
    // scanner-scope gap as the other cartography: adapters.
    // The missing set must be EXACTLY these six: growth means a new record
    // lost its graph node.
    std::set<std::string> expectedMissing = {
        "cartography:compose",  "cartography:preflight", "cartography:validate",
        "cartography:repair",   "cartography:export",    "cartography:produce",
    };
    for ( const std::string &id : graphMissing )
        CHECK( expectedMissing.erase( id ) == 1 );
    CHECK( expectedMissing.empty() );
}
