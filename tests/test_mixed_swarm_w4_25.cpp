// tests/test_mixed_swarm_w4_25.cpp — W4-25 contracts/core regression lanes.
//
// The cases are deliberately split into direct API oracles (where the owned
// seam is callable) and static source pins (where the defect is in a scanner,
// CLI wiring path, or an already-fixed production expression). Every case
// names the finding id whose failure it keeps visible.
#include "platform/portable.h"
#include <catch2/catch_test_macros.hpp>

#include "contracts/contract_descriptor.h"
#include "contracts/determinism_census.h"
#include "contracts/graph_assembly.h"
#include "contracts/operator_param_scanner.h"
#include "contracts/scientific_contract.h"
#include "contracts/snapshot_diff.h"
#include "contracts/text_scan.h"
#include "core/radiometric_state.h"
#include "core/spatial_split.h"

#include <operators/framework/rs_operator_registry.h>
#include <operators/rs/rs_operators_init.h>

#include <json/json.h>

#include <QString>
#include <QTemporaryDir>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{

std::string readRepoText( const std::string &relativePath )
{
    std::ifstream in( ( std::filesystem::path( CMAKE_SOURCE_DIR ) / relativePath ).string(),
                      std::ios::binary );
    if ( !in )
    {
        // X-TE-01-F01: fail closed — an unreadable repo file must not pass
        // negative-assertion pins as an empty string.
        FAIL( "readRepoText cannot open repo file: " + relativePath );
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

bool parseJsonText( const std::string &text, Json::Value &out )
{
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream input( text );
    return Json::parseFromStream( builder, input, &out, &errors );
}

size_t countOccurrences( const std::string &text, const std::string &needle )
{
    size_t count = 0;
    size_t pos = 0;
    while ( ( pos = text.find( needle, pos ) ) != std::string::npos )
    {
        ++count;
        pos += needle.size();
    }
    return count;
}

sicnu::contracts::AssemblyResult assembleLive()
{
    sicnu::operators::rs::initBuiltinRsOperators();
    sicnu::operators::RSOperatorRegistry::instance();
    return sicnu::contracts::buildLiveGraph( CMAKE_SOURCE_DIR );
}

const sicnu::contracts::AssemblyResult &liveAssembly()
{
    static const sicnu::contracts::AssemblyResult assembled = assembleLive();
    return assembled;
}

const sicnu::contracts::ContractNode *findNode(
    const sicnu::contracts::ContractGraph &graph, const std::string &kind,
    const std::string &id )
{
    for ( const auto &node : graph.nodes() )
        if ( node.kind == kind && node.id == id )
            return &node;
    return nullptr;
}

void writeText( const std::filesystem::path &path, const std::string &text )
{
    std::ofstream out( path, std::ios::binary | std::ios::trunc );
    REQUIRE( out.good() );
    out << text;
}

} // namespace

TEST_CASE( "contract descriptor: one-sided numeric ranges stay one-sided [F-S-contracts-01-05]",
           "[mixed][w4_25][contracts]" )
{
    Json::Value schema( Json::objectValue );
    schema["properties"]["loading"]["type"] = "number";
    schema["properties"]["loading"]["minimum"] = 1e-3;

    sicnu::contracts::ContractDescriptor descriptor;
    std::string error;
    REQUIRE( sicnu::contracts::ContractDescriptor::fromOperatorSchema(
        "rs:test", schema, descriptor, error ) );
    REQUIRE( descriptor.params.size() == 1 );
    CHECK( descriptor.params[0].hasRange );
    CHECK( descriptor.params[0].hasMinimum );
    CHECK_FALSE( descriptor.params[0].hasMaximum );
    CHECK( descriptor.params[0].minimum == 1e-3 );

    const Json::Value canonical = descriptor.toJson();
    CHECK( canonical["params"][0].isMember( "minimum" ) );
    CHECK_FALSE( canonical["params"][0].isMember( "maximum" ) );

    sicnu::contracts::ContractDescriptor roundTrip;
    REQUIRE( sicnu::contracts::ContractDescriptor::fromCanonicalJson(
        canonical, roundTrip, error ) );
    REQUIRE( roundTrip.params.size() == 1 );
    CHECK( roundTrip.params[0].hasMinimum );
    CHECK_FALSE( roundTrip.params[0].hasMaximum );

    schema["properties"]["loading"]["maximum"] = 0.0;
    REQUIRE( sicnu::contracts::ContractDescriptor::fromOperatorSchema(
        "rs:test", schema, descriptor, error ) );
    CHECK( descriptor.params[0].hasMaximum );
    CHECK( descriptor.params[0].maximum == 0.0 );
    CHECK( descriptor.toJson()["params"][0].isMember( "maximum" ) );

    schema["properties"]["loading"].removeMember( "minimum" );
    REQUIRE( sicnu::contracts::ContractDescriptor::fromOperatorSchema(
        "rs:test", schema, descriptor, error ) );
    CHECK_FALSE( descriptor.params[0].hasMinimum );
    CHECK( descriptor.params[0].hasMaximum );
    CHECK_FALSE( descriptor.toJson()["params"][0].isMember( "minimum" ) );
    CHECK( descriptor.toJson()["params"][0]["maximum"].asDouble() == 0.0 );
}

TEST_CASE( "contract exemptions: a present document requires the exemptions array [R1-_longtail-P3-21]",
           "[mixed][w4_25][contracts]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    // TE-08-F02: build fs::path from UTF-8 via pathFromUtf8 (narrow path(std::string)
    // is ACP on MSVC) and pass UTF-8 strings to the project loader.
    const std::filesystem::path root = sicnu::portable::pathFromUtf8( dir.path().toStdString() );
    const std::filesystem::path contractsDir = root / "data" / "contracts";
    std::filesystem::create_directories( contractsDir );
    const std::filesystem::path file = contractsDir / "contract_exemptions.json";

    writeText( file, R"({"schema":"exp.contract_exemptions.v1"})" );
    std::string error;
    auto exemptions = sicnu::contracts::loadContractExemptions( sicnu::portable::pathToUtf8( root ), error );
    CHECK( exemptions.empty() );
    CHECK( error.find( "exemptions" ) != std::string::npos );

    writeText( file, R"({"schema":"exp.contract_exemptions.v1","exemptions":[]})" );
    error.clear();
    exemptions = sicnu::contracts::loadContractExemptions( sicnu::portable::pathToUtf8( root ), error );
    CHECK( exemptions.empty() );
    CHECK( error.empty() );

    writeText( file,
               R"({"schema":"exp.contract_exemptions.v1","exemptions":[{"operatorId":"gdal:x","reason":4,"evidence":"e"}]})" );
    error.clear();
    exemptions = sicnu::contracts::loadContractExemptions( sicnu::portable::pathToUtf8( root ), error );
    CHECK( exemptions.empty() );
    CHECK( error.find( "reason" ) != std::string::npos );
}

TEST_CASE( "graph assembly: scientific contract nodes carry the complete canonical record [F-S-contracts-01-04]",
           "[mixed][w4_25][contracts]" )
{
    const sicnu::contracts::ScientificContract *contract =
        sicnu::contracts::findScientificContract( "rs:ndvi" );
    REQUIRE( contract != nullptr );
    const sicnu::contracts::ContractNode *node =
        findNode( liveAssembly().graph, "scientific_contract", "rs:ndvi" );
    REQUIRE( node != nullptr );
    REQUIRE( node->attributes.size() == 1 );

    Json::StreamWriterBuilder compact;
    compact["indentation"] = "";
    CHECK( node->attributes.front()
           == Json::writeString( compact, sicnu::contracts::scientificContractToJson( *contract ) ) );

    Json::Value payload;
    REQUIRE( parseJsonText( node->attributes.front(), payload ) );
    for ( const char *field : { "schema", "operator_id", "input_domain", "output_domain",
                                "scale_offset", "no_data_policy", "categorical_encoding",
                                "time_alignment", "wavelength_policy", "seed_policy",
                                "cancellation_granularity", "atomic_publication",
                                "provenance", "refusal_codes", "evidence" } )
        CHECK( payload.isMember( field ) );
}

TEST_CASE( "graph assembly: harness error-code nodes keep their true source origin [F-S-contracts-01-06]",
           "[mixed][w4_25][contracts]" )
{
    const auto &graph = liveAssembly().graph;
    const auto *dataset = findNode( graph, "error_code", "harness/DATASET_NOT_FOUND" );
    const auto *autonomy = findNode( graph, "error_code", "harness/AUTONOMY_UNKNOWN_CAPABILITY" );
    const auto *orbit = findNode( graph, "error_code", "harness/ORBIT_SEGMENT_INVALID" );
    REQUIRE( dataset != nullptr );
    REQUIRE( autonomy != nullptr );
    REQUIRE( orbit != nullptr );
    CHECK( dataset->origin == "src/agent/harness/harness_error.h" );
    CHECK( autonomy->origin == "src/agent/autonomy/autonomy_decision.h" );
    CHECK( orbit->origin == "src/agent/harness/harness_error.cpp" );
}

TEST_CASE( "operator scanner: lambda-registered inline cartography operators are indexed [F-S-contracts-01-03]",
           "[mixed][w4_25][contracts]" )
{
    const std::string source = R"CPP(
class InlineCartographyLike final : public RSOperator {
public:
    Json::Value schema() const override {
        Json::Value schema;
        Json::Value props;
        props["mapspec"]["type"] = "string";
        props["directory"]["type"] = "string";
        schema["properties"] = props;
        return schema;
    }
    Json::Value run( const Json::Value &params, RSOperatorContext & ) override {
        Json::Value out;
        out["mapspec"] = params["mapspec"];
        out["directory"] = params["directory"];
        return out;
    }
};
void init() {
    add( "cartography:test_inline", [] { return std::make_unique<InlineCartographyLike>(); } );
}
)CPP";

    const sicnu::contracts::OperatorParamScanner scanner( CMAKE_SOURCE_DIR );
    const auto results = scanner.scanSource( source, "synthetic/cartography_operators.cpp" );
    REQUIRE( results.size() == 1 );
    const auto &result = results.front();
    CHECK( result.operatorId == "cartography:test_inline" );
    CHECK( result.className == "InlineCartographyLike" );
    CHECK( result.schemaFound );
    CHECK( result.runFound );
    CHECK( result.declaredParams.count( "mapspec" ) == 1 );
    CHECK( result.declaredParams.count( "directory" ) == 1 );
    CHECK( result.readParams.count( "mapspec" ) == 1 );
    CHECK( result.readParams.count( "directory" ) == 1 );
}

TEST_CASE( "operator scanner: helper-call extraction requires a real bounded call token [R1-_longtail-P3-24]",
           "[mixed][w4_25][contracts]" )
{
    const std::string source = R"CPP(
REGISTER_RS_OPERATOR( BoundedCallOp, "rs:bounded_call" )
class BoundedCallOp final : public RSOperator {
public:
    Json::Value schema() const override {
        Json::Value wrongProps;
        wrongProps["wrong"]["type"] = "string";
        Json::Value commentedProps;
        commentedProps["commented"]["type"] = "string";
        Json::Value realProps;
        realProps["actual"]["type"] = "string";
        // makeRootSchema( "ignored", "object", commentedProps );
        notmakeRootSchema( "ignored", "object", wrongProps );
        return makeRootSchema( "real", "object", realProps );
    }
    Json::Value run( const Json::Value &params, RSOperatorContext & ) override {
        return params["actual"];
    }
};
)CPP";

    const sicnu::contracts::OperatorParamScanner scanner( CMAKE_SOURCE_DIR );
    const auto results = scanner.scanSource( source, "synthetic/bounded_call.cpp" );
    REQUIRE( results.size() == 1 );
    CHECK( results.front().declaredParams.count( "actual" ) == 1 );
    CHECK( results.front().declaredParams.count( "wrong" ) == 0 );
    CHECK( results.front().declaredParams.count( "commented" ) == 0 );
}

TEST_CASE( "scientific contract domains: RX relabeling must synchronize planner consumers [F-S-contracts-02-04]",
           "[mixed][w4_25][contracts]" )
{
    const std::string contracts = readRepoText( "src/contracts/scientific_contract.cpp" );
    const std::string planner = readRepoText( "src/planner/plan_ir_projection.cpp" );
    const std::string rxHeader = readRepoText( "src/operators/rs/rs_rx_anomaly_operator.h" );
    REQUIRE_FALSE( contracts.empty() );
    REQUIRE_FALSE( planner.empty() );
    REQUIRE_FALSE( rxHeader.empty() );

    // Cross-file ownership pin: while the RX rows remain probability-labelled,
    // the planner must still carry its explicit probability projection. If a
    // future owner introduces an unbounded score domain, both sides must move
    // together rather than this cluster silently relabeling one side.
    CHECK( contracts.find( "c.operatorId = \"rs:rx_anomaly\"" ) != std::string::npos );
    CHECK( contracts.find( "c.outputDomain = \"probability\"" ) != std::string::npos );
    CHECK( planner.find( "\"probability\"" ) != std::string::npos );
    CHECK( rxHeader.find( "Mahalanobis distance" ) != std::string::npos );
    if ( contracts.find( "c.outputDomain = \"score\"" ) != std::string::npos )
        CHECK( planner.find( "\"score\"" ) != std::string::npos );
}

TEST_CASE( "scientific contract JSON: schema, unknown members and value types fail closed [F-S-contracts-02-05]",
           "[mixed][w4_25][contracts]" )
{
    const sicnu::contracts::ScientificContract *baseline =
        sicnu::contracts::findScientificContract( "rs:ndvi" );
    REQUIRE( baseline != nullptr );
    const Json::Value valid = sicnu::contracts::scientificContractToJson( *baseline );

    sicnu::contracts::ScientificContract parsed;
    std::string error;
    REQUIRE( sicnu::contracts::scientificContractFromJson( valid, parsed, error ) );

    Json::Value wrongType = valid;
    wrongType["input_domain"] = 7;
    error.clear();
    CHECK_FALSE( sicnu::contracts::scientificContractFromJson( wrongType, parsed, error ) );
    CHECK( error.find( "input_domain" ) != std::string::npos );

    Json::Value wrongSchema = valid;
    wrongSchema["schema"] = "exp.other.v1";
    error.clear();
    CHECK_FALSE( sicnu::contracts::scientificContractFromJson( wrongSchema, parsed, error ) );
    CHECK( error.find( "schema" ) != std::string::npos );

    Json::Value missingSchema = valid;
    missingSchema.removeMember( "schema" );
    error.clear();
    CHECK_FALSE( sicnu::contracts::scientificContractFromJson( missingSchema, parsed, error ) );

    Json::Value unknown = valid;
    unknown["maintainer_note"] = "not contract data";
    error.clear();
    CHECK_FALSE( sicnu::contracts::scientificContractFromJson( unknown, parsed, error ) );
    CHECK( error.find( "unknown" ) != std::string::npos );

    Json::Value badCodes = valid;
    badCodes["refusal_codes"] = 42;
    error.clear();
    CHECK_FALSE( sicnu::contracts::scientificContractFromJson( badCodes, parsed, error ) );

    Json::Value badCodeElement = valid;
    badCodeElement["refusal_codes"] = Json::Value( Json::arrayValue );
    badCodeElement["refusal_codes"].append( 42 );
    error.clear();
    CHECK_FALSE( sicnu::contracts::scientificContractFromJson( badCodeElement, parsed, error ) );
}

TEST_CASE( "scientific contract JSON: parsing never mutates the input object [R1-_longtail-P3-25]",
           "[mixed][w4_25][contracts]" )
{
    Json::Value input( Json::objectValue );
    input["schema"] = "exp.scientific_contract.v1";
    input["operator_id"] = "rs:mutation_probe";
    input["input_domain"] = "any";
    input["output_domain"] = "features";
    input["scale_offset"] = "identity";
    input["no_data_policy"] = "propagate";
    input["categorical_encoding"] = "none";
    input["time_alignment"] = "single_scene";
    input["wavelength_policy"] = "not_applicable";
    input["seed_policy"] = "none";
    input["cancellation_granularity"] = "operator_level";
    input["atomic_publication"] = "no_partial_output";
    input["provenance"] = "none";
    input["evidence"] = "test:mutation-probe";
    // Deliberately omit refusal_codes and class_id_range: reading them must
    // not manufacture null members in this caller-owned object.
    const size_t memberCount = input.getMemberNames().size();

    sicnu::contracts::ScientificContract parsed;
    std::string error;
    REQUIRE( sicnu::contracts::scientificContractFromJson( input, parsed, error ) );
    CHECK( parsed.refusalCodes.empty() );
    CHECK( input.getMemberNames().size() == memberCount );
    CHECK_FALSE( input.isMember( "refusal_codes" ) );
    CHECK_FALSE( input.isMember( "class_id_range" ) );
}

TEST_CASE( "snapshot diff explains check failures and compares full census rows [F-S-contracts-02-06]",
           "[mixed][w4_25][contracts]" )
{
    const std::string diff = readRepoText( "src/contracts/snapshot_diff.cpp" );
    const std::string tool = readRepoText( "src/contracts/tool/contract_inventory_main.cpp" );
    REQUIRE_FALSE( diff.empty() );
    REQUIRE_FALSE( tool.empty() );

    CHECK( diff.find( "payloadFields" ) != std::string::npos );
    CHECK( diff.find( "entryIdentity = { \"operatorId\" }" ) != std::string::npos );
    CHECK( diff.find( "flattenJsonValue" ) != std::string::npos );
    CHECK( diff.find( "line.field = field" ) != std::string::npos );
    CHECK( countOccurrences( tool, "printSnapshotDiffReport( actual, expected );" ) == 2 );
    CHECK( tool.find( "SNAPSHOT STALE:" ) != std::string::npos );
    CHECK( tool.find( "CENSUS SNAPSHOT STALE:" ) != std::string::npos );

    Json::Value recorded( Json::objectValue );
    recorded["schema"] = "exp.determinism_census.v1";
    recorded["entries"] = Json::Value( Json::arrayValue );
    Json::Value before( Json::objectValue );
    before["operatorId"] = "rs:probe";
    before["origin"] = "same.cpp";
    before["runtimeGrade"] = "bit_exact";
    before["sidecarStochastic"] = "false";
    recorded["entries"].append( before );
    Json::Value live = recorded;
    live["entries"][0]["runtimeGrade"] = "tolerance";

    sicnu::contracts::SnapshotDiffReport report;
    std::string diffError;
    REQUIRE( sicnu::contracts::diffContractSnapshot( recorded, live, report, diffError ) );
    REQUIRE( report.size() == 1 );
    CHECK( report.lines[0].change == "changed" );
    CHECK( report.lines[0].id == "rs:probe" );
    CHECK( report.lines[0].field == "runtimeGrade" );
    CHECK( report.lines[0].before.find( "bit_exact" ) != std::string::npos );
    CHECK( report.lines[0].after.find( "tolerance" ) != std::string::npos );
}

TEST_CASE( "text_scan classifies each distinct source once and reuses byte kinds [R1-_longtail-P3-23]",
           "[mixed][w4_25][contracts]" )
{
    const std::string text = readRepoText( "src/contracts/text_scan.cpp" );
    REQUIRE_FALSE( text.empty() );
    // Before the fix every public primitive called classify(src) directly.
    // The state machine now has exactly its definition plus one cache miss
    // call; every public helper enters through classificationFor(src).
    CHECK( countOccurrences( text, "classify(" ) == 2 );
    CHECK( text.find( "thread_local ClassificationCache" ) != std::string::npos );
    CHECK( countOccurrences( text, "classificationFor( src )" ) >= 8 );

    const std::string src = "int value = 1; // brace in comment { }\n";
    const sicnu::contracts::Span whole{ 0, src.size() };
    CHECK_FALSE( sicnu::contracts::insideLiteralOrComment( src, 0 ) );
    CHECK( sicnu::contracts::insideLiteralOrComment( src, src.find( "//" ) ) );
    CHECK( sicnu::contracts::codeOnly( src, whole ).find( "brace in comment" ) == std::string::npos );
}

TEST_CASE( "findMatches honours capture group selection without group-one fallback [R1-_longtail-P3-22]",
           "[mixed][w4_25][contracts]" )
{
    const std::string src = "// alpha(\"bad\",\"bad\")\nalpha(\"first\",\"second\");\n";
    const sicnu::contracts::Span all{ 0, src.size() };
    const std::string re = R"re((alpha)\("([a-z]+)","([a-z]+)"\))re";

    using sicnu::contracts::findMatches;
    CHECK( findMatches( src, all, re, 0 )
           == std::vector<std::string>{ "alpha(\"first\",\"second\")" } );
    CHECK( findMatches( src, all, re, 1 ) == std::vector<std::string>{ "alpha" } );
    CHECK( findMatches( src, all, re, 2 ) == std::vector<std::string>{ "first" } );
    CHECK( findMatches( src, all, re, 3 ) == std::vector<std::string>{ "second" } );
    CHECK( findMatches( src, all, re, 4 ).empty() );
    CHECK( findMatches( src, all, R"(alpha\s*\()", 1 )
           == std::vector<std::string>{ "alpha(" } );
}

TEST_CASE( "contract inventory verifies and cleans failed snapshot writes [F-S-contracts-03-01]",
           "[mixed][w4_25][contracts]" )
{
    const std::string tool = readRepoText( "src/contracts/tool/contract_inventory_main.cpp" );
    REQUIRE_FALSE( tool.empty() );
    CHECK( tool.find( "readFile( path ) != bytes" ) != std::string::npos );
    CHECK( tool.find( "std::filesystem::remove" ) != std::string::npos );
    CHECK( tool.find( "writeSnapshotFile( censusOutPath" ) != std::string::npos );
    CHECK( tool.find( "writeSnapshotFile( outPath, bytes, writeError )" ) != std::string::npos );
    CHECK( tool.find( "std::ofstream out( outPath" ) == std::string::npos );
}

TEST_CASE( "local source classification rejects remote GDAL VSI filesystems [F-S-core-01-02]",
           "[mixed][w4_25][core]" )
{
    using exp_radiometric::local_source::isPlainLocalPath;
    CHECK( isPlainLocalPath( QStringLiteral( "/vsimem/scene.tif" ) ) );
    CHECK( isPlainLocalPath( QStringLiteral( "/vsisubfile/0,100,/data/scene.tif" ) ) );
    CHECK( isPlainLocalPath( QStringLiteral( "/vsizip/data/archive.zip/inside.tif" ) ) );
    CHECK( isPlainLocalPath( QStringLiteral( "/data/acq:2026.tif" ) ) );

    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsicurl/https://example.test/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsicurl_streaming/https://example.test/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsis3/bucket/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsigs/bucket/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsiaz/container/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsioss/bucket/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsirangecache//vsicurl/https://example.test/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsizip//vsicurl/https://example.test/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "/vsizip//vsifuture/objectstore/a.tif" ) ) );
    CHECK_FALSE( isPlainLocalPath( QStringLiteral( "https://example.test/a.tif" ) ) );
}

TEST_CASE( "spatial split rejects inconsistent train validation test ratios [F-S-core-01-05]",
           "[mixed][w4_25][core]" )
{
    std::vector<rs::core::SpatialSamplePoint> samples;
    for ( int i = 0; i < 8; ++i )
    {
        rs::core::SpatialSamplePoint point;
        point.id = i + 1;
        point.x = i * 1000.0;
        point.y = ( i % 2 ) * 1000.0;
        point.label = i % 2;
        point.features = { static_cast<float>( i ) };
        samples.push_back( point );
    }

    rs::core::SpatialBlockConfig config;
    config.blockWidth = 100.0;
    config.blockHeight = 100.0;
    config.bufferDistance = 0.0;
    config.trainRatio = 0.6;
    config.valRatio = 0.2;
    config.testRatio = 0.2;

    const rs::core::SpatialBlockPartitioner partitioner;
    const auto valid = partitioner.partition( samples, config );
    CHECK( valid.assignments.size() == samples.size() );

    config.testRatio = 0.5; // train+val+test = 1.3: the actual remainder is 0.2
    CHECK( partitioner.partition( samples, config ).assignments.empty() );

    config.testRatio = -0.1;
    CHECK( partitioner.partition( samples, config ).assignments.empty() );

    config.valRatio = 0.4;
    config.testRatio = 0.0; // train+val+test = 1.0 but validation consumes the rest
    CHECK( partitioner.partition( samples, config ).assignments.size() == samples.size() );
}

TEST_CASE( "temporal cube NoData comparisons use the typed band sentinel authority [F-S-core-01-03]",
           "[mixed][w4_25][core]" )
{
    const std::string cube = readRepoText( "src/core/temporal_cube.cpp" );
    const std::string metadata = readRepoText( "src/geospatial/raster/raster_reader.h" );
    REQUIRE_FALSE( cube.empty() );
    REQUIRE_FALSE( metadata.empty() );
    CHECK( cube.find( "sicnu::geo::bandSentinelMatches( scene.band, v )" ) != std::string::npos );
    CHECK( metadata.find( "bandSentinelMatches" ) != std::string::npos );
    CHECK( cube.find( "v == scene.noData" ) == std::string::npos );
}

TEST_CASE( "temporal cube open refuses unreadable scenes instead of throwing GeoError [F-S-core-01-04]",
           "[mixed][w4_25][core]" )
{
    const std::string cube = readRepoText( "src/core/temporal_cube.cpp" );
    REQUIRE_FALSE( cube.empty() );
    const size_t inspect = cube.find( "sicnu::geo::inspectRaster( path.toStdString() )" );
    const size_t tryPos = cube.rfind( "try", inspect );
    const size_t catchPos = cube.find( "catch ( const std::exception &e )", inspect );
    const size_t refusal = cube.find( "TemporalCube: cannot inspect scene", inspect );
    REQUIRE( inspect != std::string::npos );
    REQUIRE( tryPos != std::string::npos );
    REQUIRE( catchPos != std::string::npos );
    CHECK( tryPos < inspect );
    CHECK( inspect < catchPos );
    CHECK( refusal != std::string::npos );
}
