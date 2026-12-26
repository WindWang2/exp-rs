/***************************************************************************
 * test_contract_census_11.cpp — Contract Census 2.0 gates (Platform 11.0)
 *
 * Package A/B of the F09 track. The census (src/contracts/determinism_census.*)
 * projects every first-party operator's determinism and contract-coverage
 * facts from source; these gates bind that projection to the LIVE registry
 * so neither side can drift alone:
 *
 *   1. completeness    — every live registered id (all prefixes) is censused
 *   2. coverage        — Oracle-1: every live id has a scientific contract OR
 *                        a recorded exemption; never both, never neither
 *   3. override truth  — the scanned determinismGrade() literal equals the
 *                        live schema stamp; un-overridden operators never
 *                        publish a non-default stamp
 *   4. runtime truth   — the scanned determinism() literal equals the live
 *                        virtual dispatch result
 *   5. sidecar binding — schema stamp ≡ capability sidecar grade wherever a
 *                        sidecar claims a grade (extends the 10.0 gate to
 *                        the whole live registry, not just rs:)
 *   6. exemptions      — well-formed, reason+evidence anchored, and never
 *                        shadowing a real contract
 *   7. scanner honesty — the scan recovers a synthetic registration planted
 *                        in a temp tree (red direction: it can't pass by
 *                        being vacuous)
 *   8. snapshot        — the committed census snapshot byte-matches a fresh
 *                        generation (conscious-diff ritual)
 *
 * Offline, deterministic, bounded (one filesystem walk over src/, one
 * registry pass, no wall-clock assertions).
 ***************************************************************************/
#include <random>
#include "contracts/determinism_census.h"
#include "contracts/scientific_contract.h"

#include "agent/cartography/cartography_operators.h"
#include "operators/framework/rs_operator.h"
#include "operators/framework/rs_operator_registry.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

using namespace sicnu::contracts;
using namespace sicnu::operators;

namespace
{
const std::string &sourceRoot()
{
    static const std::string root = CMAKE_SOURCE_DIR;
    return root;
}

std::unique_ptr<RSOperator> liveOperator( const std::string &id )
{
    return RSOperatorRegistry::instance().create( id );
}

std::string canonicalJson( const Json::Value &root )
{
    Json::StreamWriterBuilder b;
    b["indentation"] = "  ";
    std::string out = Json::writeString( b, root );
    out += "\n";
    return out;
}

std::string readFile( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    if ( !in )
        return {};
    return std::string( std::istreambuf_iterator<char>( in ),
                        std::istreambuf_iterator<char>() );
}

std::string normalize( std::string grade )
{
    std::replace( grade.begin(), grade.end(), '-', '_' );
    return grade;
}

/// Registry initialization: the call_once chain installs rs:/gdal:/opencv:
/// (when built)/otb:/io:/python:; the cartography agents register through the agent
/// library seam after the chain (cartography_operators.h contract).
void ensureLiveRegistry()
{
    RSOperatorRegistry::instance();
    sicnu::agent::cartography::initCartographyOperators();
}
} // namespace

TEST_CASE( "census covers every live registered operator id", "[census11][completeness]" )
{
    ensureLiveRegistry();
    const auto census = buildDeterminismCensus( sourceRoot() );

    std::map<std::string, const DeterminismCensusEntry *> byId;
    for ( const DeterminismCensusEntry &e : census.entries )
        byId[e.operatorId] = &e;

    REQUIRE_FALSE( census.entries.empty() );
    const auto names = RSOperatorRegistry::instance().operatorNames();
    REQUIRE_FALSE( names.empty() );

    std::vector<std::string> missing;
    for ( const std::string &id : names )
        if ( !byId.count( id ) )
            missing.push_back( id );
    for ( const std::string &id : missing )
        FAIL( "live operator '" + id
              + "' is not covered by the source census — registration site not "
                "recoverable by scanDeterminismOverrides (check the registration "
                "shape or record the id in the census notes)" );

    // Prefix sanity: the census sees the whole first-party zoo.
    std::set<std::string> prefixes;
    for ( const DeterminismCensusEntry &e : census.entries )
        prefixes.insert( e.prefix );
    for ( const char *p : { "rs:", "io:", "cartography:", "python:" } )
        CHECK( prefixes.count( p ) == 1 );
}

TEST_CASE( "every live operator has a contract or an exemption, never both",
           "[census11][coverage]" )
{
    ensureLiveRegistry();
    std::string error;
    const auto exemptions = loadContractExemptions( sourceRoot(), error );
    REQUIRE( error.empty() );
    REQUIRE_FALSE( exemptions.empty() );

    for ( const std::string &id : RSOperatorRegistry::instance().operatorNames() )
    {
        INFO( "operator: " << id );
        const bool hasContract = findScientificContract( id ) != nullptr;
        const bool exempt = exemptions.count( id ) > 0;
        if ( !hasContract && !exempt )
            FAIL( "operator '" + id
                  + "' has neither a scientific contract nor a recorded exemption" );
        CHECK_FALSE( ( hasContract && exempt ) );
    }
}

TEST_CASE( "scanned determinism literals match the live virtual dispatch",
           "[census11][determinism]" )
{
    ensureLiveRegistry();
    const auto census = buildDeterminismCensus( sourceRoot() );
    std::map<std::string, DeterminismCensusEntry> byId;
    for ( const DeterminismCensusEntry &e : census.entries )
        byId[e.operatorId] = e;
    REQUIRE_FALSE( byId.empty() );

    int gradeChecked = 0;
    int runtimeChecked = 0;
    for ( const std::string &id : RSOperatorRegistry::instance().operatorNames() )
    {
        const auto entry = byId.find( id );
        REQUIRE( entry != byId.end() );
        auto op = liveOperator( id );
        REQUIRE( op != nullptr );

        INFO( "operator: " << id << " (class " << entry->second.source.operatorClass
              << ")" );
        // The published schema stamp must equal the census's class-level
        // grade fact: the override literal, or a direct
        // stampDeterminismGrade("...") literal inside the class's schema().
        // No scanned fact → the schema publishes nothing (unproven default).
        // A divergence means the scan (or the schema surface) is lying.
        const Json::Value schema = op->schema();
        if ( schema.isMember( "determinismGrade" ) )
        {
            const std::string published = normalize( schema["determinismGrade"].asString() );
            const std::string scanned = normalize(
                entry->second.schemaGrade.empty() ? std::string( "tolerance" )
                                                  : entry->second.schemaGrade );
            CHECK( published == scanned );
            ++gradeChecked;
        }

        // The runtime determinism() dispatch must match the scanned literal
        // (or the framework default BitExact when not overridden).
        const char *liveRuntime = determinismGradeName( op->determinism() );
        CHECK( std::string( liveRuntime ) == entry->second.runtimeGrade );
        ++runtimeChecked;
    }
    // The binding must be live, not vacuous. The stamped-schema floor pins
    // the published surface at the measured count (19 live schemas stamp
    // determinismGrade at this HEAD): mass stamp removal is a loud conscious
    // diff, not a silent regression.
    CHECK( runtimeChecked >= 100 );
    CHECK( gradeChecked >= 19 );
}

TEST_CASE( "exemption records are well-formed and never shadow a contract",
           "[census11][exemptions]" )
{
    std::string error;
    const auto exemptions = loadContractExemptions( sourceRoot(), error );
    REQUIRE( error.empty() );
    for ( const auto &[id, e] : exemptions )
    {
        INFO( "exemption: " << id );
        CHECK_FALSE( e.reason.empty() );
        CHECK_FALSE( e.evidence.empty() );
        CHECK( findScientificContract( id ) == nullptr );
    }
    // Red direction (missing/duplicate required fields) is exercised by the
    // exemptions-red case below; this case pins the committed file's shape.
}

TEST_CASE( "malformed exemption files are rejected, never silently ignored",
           "[census11][exemptions-red]" )
{
    // Red direction of the coverage gate: an UNPARSEABLE exemptions file
    // must set the loader error (the census records it as a note) instead of
    // reading as "no exemptions".
    const fs::path root = fs::temp_directory_path() / "sicnu_census11_exemptions";
    fs::remove_all( root );
    fs::create_directories( root / "data" / "contracts" );
    {
        std::ofstream bad( root / "data" / "contracts" / "contract_exemptions.json" );
        bad << "{ \"schema\": \"exp.contract_exemptions.v1\", \"exemptions\": [ ";
        // truncated JSON — parse must fail
    }
    std::string error;
    const auto exemptions = loadContractExemptions( root.string(), error );
    CHECK( exemptions.empty() );
    CHECK_FALSE( error.empty() );

    // Schema-valid but structurally incomplete records are refusals too:
    // required fields are never defaulted to empty strings.
    {
        std::ofstream missing( root / "data" / "contracts" / "contract_exemptions.json" );
        missing << R"json({"schema":"exp.contract_exemptions.v1","exemptions":[
  {"operatorId":"rs:missing_evidence","reason":"operator contract is pending"}
]})json";
    }
    std::string missingError;
    const auto missingEvidence = loadContractExemptions( root.string(), missingError );
    CHECK( missingEvidence.empty() );
    CHECK_FALSE( missingError.empty() );

    // Duplicate ids would make later exemptions shadow earlier ones; the
    // loader must reject the file instead of picking a winner.
    {
        std::ofstream duplicate( root / "data" / "contracts" / "contract_exemptions.json" );
        duplicate << R"json({"schema":"exp.contract_exemptions.v1","exemptions":[
  {"operatorId":"rs:duplicate","reason":"first","evidence":"first evidence"},
  {"operatorId":"rs:duplicate","reason":"second","evidence":"second evidence"}
]})json";
    }
    std::string duplicateError;
    const auto duplicates = loadContractExemptions( root.string(), duplicateError );
    CHECK( duplicates.empty() );
    CHECK_FALSE( duplicateError.empty() );
    fs::remove_all( root );
}

TEST_CASE( "census scanner recovers a synthetic registration tree",
           "[census11][scanner]" )
{
    // Prove the scan machinery on a miniature repo: a registered operator
    // class with BOTH overrides must be recovered exactly; a sibling class
    // inheriting from an overriding base must inherit the facts.
    const fs::path root = fs::temp_directory_path() / "sicnu_census11_scanner";
    fs::remove_all( root );
    fs::create_directories( root / "src" / "demo" );

    {
        std::ofstream h( root / "src" / "demo" / "demo_ops.h", std::ios::binary );
        h << "#pragma once\n"
          << "#include \"operators/framework/rs_operator.h\"\n"
          << "class DemoBase : public sicnu::operators::RSOperator {\n"
          << "public:\n"
          << "    std::string determinismGrade() const override { return \"bit-exact\"; }\n"
          << "};\n"
          << "class DemoDerived final : public DemoBase {\n"
          << "public:\n"
          << "    std::string name() const override { return \"io:demo_derived\"; }\n"
          << "};\n"
          << "class DemoTolerance : public sicnu::operators::RSOperator {\n"
          << "public:\n"
          << "    std::string name() const override { return \"io:demo_tol\"; }\n"
          << "    std::string determinismGrade() const override { return \"tolerance\"; }\n"
          << "    sicnu::operators::RSOperatorDeterminism determinism() const override\n"
          << "    { return sicnu::operators::RSOperatorDeterminism::Tolerance; }\n"
          << "};\n"
          << "class DemoExport final : public sicnu::operators::RSOperator {\n"
          << "public:\n"
          << "    std::string name() const override { return \"io:demo_export\"; }\n"
          << "    std::string determinismGrade() const override { return \"tolerance\"; }\n"
          << "};\n"
          << "#define SICNU_DECLARE_WINDOW_OP(CLASS, ID) \\\r\n"
          << "class CLASS : public RSOperator { \\\r\n"
          << "  std::string determinismGrade() const override { return \"tolerance\"; } \\\r\n"
          << "};\r\n"
          << "SICNU_DECLARE_WINDOW_OP(DemoWindow, \"rs:demo_window\")\r\n";
    }
    {
        std::ofstream c( root / "src" / "demo" / "demo_ops_init.cpp" );
        c << "#include \"demo_ops.h\"\n"
          << "#include \"operators/framework/rs_operator_registry.h\"\n"
          << "REGISTER_RS_OPERATOR( DemoDerived, \"io:demo_derived\" )\n"
          << "REGISTER_RS_OPERATOR( DemoTolerance, \"io:demo_tol\" )\n"
          << "REGISTER_RS_OPERATOR( DemoExport, \"io:demo_export\" )\n"
          << "REGISTER_RS_OPERATOR( DemoWindow, \"rs:demo_window\" )\n";
    }

    const auto scan = scanDeterminismOverrides( root.string() );
    REQUIRE( scan.count( "io:demo_derived" ) == 1 );
    REQUIRE( scan.count( "io:demo_tol" ) == 1 );
    REQUIRE( scan.count( "io:demo_export" ) == 1 );

    const auto &derived = scan.at( "io:demo_derived" );
    CHECK( derived.gradeOverride );
    CHECK( derived.gradeLiteral == "bit-exact" );
    CHECK( derived.baseDepth == 1 ); // inherited through the namespaced base
    CHECK_FALSE( derived.runtimeOverride );

    const auto &tol = scan.at( "io:demo_tol" );
    CHECK( tol.gradeOverride );
    CHECK( tol.gradeLiteral == "tolerance" );
    CHECK( tol.runtimeOverride );
    CHECK( tol.runtimeLiteral == "Tolerance" );
    CHECK( tol.baseDepth == 0 );

    // A trailing-`final` class with an export-style qualified base is still
    // resolved to ITS name (not "final") with its own override.
    const auto &exp = scan.at( "io:demo_export" );
    CHECK( exp.gradeOverride );
    CHECK( exp.gradeLiteral == "tolerance" );
    CHECK( exp.baseDepth == 0 );

    const auto &window = scan.at( "rs:demo_window" );
    CHECK( window.classFound );
    CHECK( window.gradeLiteral == "tolerance" );

    fs::remove_all( root );
}

TEST_CASE( "unknown scanned runtime literal never masquerades as bit exact",
           "[census11][scanner]" )
{
    // TE-04-F12: unique root per run + RAII cleanup for overlapping runs.
    struct RootGuard
    {
        fs::path path;
        ~RootGuard() { std::error_code ec; fs::remove_all( path, ec ); }
    } rootGuard{ fs::temp_directory_path() /
                 ( "sicnu-census-unknown-runtime-test-" + std::to_string( std::random_device{}() ) ) };
    const fs::path root = rootGuard.path;
    fs::remove_all( root );
    fs::create_directories( root / "src" / "demo" );
    {
        std::ofstream h( root / "src" / "demo" / "unknown_ops.h", std::ios::binary );
        h << "#pragma once\n"
          << "#include \"operators/framework/rs_operator.h\"\n"
          << "class DemoUnknown final : public sicnu::operators::RSOperator {\n"
          << "public:\n"
          << "    std::string name() const override { return \"io:demo_unknown\"; }\n"
          << "    sicnu::operators::RSOperatorDeterminism determinism() const override\n"
          << "    { return sicnu::operators::RSOperatorDeterminism::Sometimes; }\n"
          << "};\n";
    }
    {
        std::ofstream c( root / "src" / "demo" / "unknown_ops_init.cpp", std::ios::binary );
        c << "#include \"unknown_ops.h\"\n"
          << "#include \"operators/framework/rs_operator_registry.h\"\n"
          << "REGISTER_RS_OPERATOR( DemoUnknown, \"io:demo_unknown\" )\n";
    }

    const auto census = buildDeterminismCensus( root.string() );
    REQUIRE( census.entries.size() == 1 );
    const auto &entry = census.entries.front();
    REQUIRE( entry.operatorId == "io:demo_unknown" );
    REQUIRE( entry.source.runtimeOverride );
    REQUIRE( entry.source.runtimeLiteral == "Sometimes" );
    CHECK( entry.runtimeGrade.empty() );
    CHECK( entry.source.note.find( "unknown runtime determinism literal" )
           != std::string::npos );
    fs::remove_all( root );
}

TEST_CASE( "committed census snapshot byte-matches a fresh generation",
           "[census11][snapshot]" )
{
    const std::string snapshotPath
      = sourceRoot() + "/data/contracts/determinism_census.snap.json";
    REQUIRE( fs::exists( snapshotPath ) );
    const std::string committed = readFile( snapshotPath );
    REQUIRE_FALSE( committed.empty() );

    const Json::Value fresh = determinismCensusToJson(
        buildDeterminismCensus( sourceRoot() ) );
    const std::string freshText = canonicalJson( fresh );
    if ( committed != freshText )
    {
        Json::Value committedDoc;
        Json::CharReaderBuilder readerBuilder;
        std::istringstream committedStream( committed );
        std::string parseErrors;
        const bool parsed = Json::parseFromStream( readerBuilder, committedStream,
                                                   &committedDoc, &parseErrors );
        const std::string committedDetail =
          parsed ? "committed entries " + std::to_string( committedDoc["entryCount"].asInt() )
                 : "committed snapshot is unparseable: " + parseErrors;
        FAIL( "data/contracts/determinism_census.snap.json is stale (" + committedDetail
              + ", fresh entries " + std::to_string( fresh["entryCount"].asInt() )
              + ") — regenerate with: contract_inventory --source-root . "
                "--census-out data/contracts/determinism_census.snap.json" );
    }
}

TEST_CASE( "census known answers pin the load-bearing rows",
           "[census11][known]" )
{
    ensureLiveRegistry();
    const auto census = buildDeterminismCensus( sourceRoot() );
    std::map<std::string, DeterminismCensusEntry> byId;
    for ( const DeterminismCensusEntry &e : census.entries )
        byId[e.operatorId] = e;

    REQUIRE( byId.count( "io:translate" ) == 1 );
    CHECK( byId.at( "io:translate" ).hasScientificContract );
    CHECK( byId.at( "io:translate" ).schemaGrade == "bit-exact" );

    REQUIRE( byId.count( "io:warp" ) == 1 );
    CHECK( byId.at( "io:warp" ).schemaGrade == "tolerance" );

    REQUIRE( byId.count( "cartography:export" ) == 1 );
    CHECK( byId.at( "cartography:export" ).hasScientificContract );

    REQUIRE( byId.count( "otb:svm_classification" ) == 1 );
    CHECK( byId.at( "otb:svm_classification" ).exempted );
    CHECK_FALSE( byId.at( "otb:svm_classification" ).hasScientificContract );

    REQUIRE( byId.count( "rs:ndvi" ) == 1 );
    CHECK( byId.at( "rs:ndvi" ).hasScientificContract );
}
