/***************************************************************************
  tests/test_mixed_swarm_w1_38.cpp — Cluster W1-38 regression cases.

  Covers SDK/teaching honesty:
    * a manifest declaring an UNKNOWN runtime keeps its raw token across a
      toJson/fromJson round trip (the discovery index cache must not turn it
      into a legal in-process plugin);
    * quotas declaring 0 ("uncapped") inherit the host ceiling instead of
      bypassing it;
    * the LabSpec legal-top-key set is the union of the D2 loader/D3 schema
      and the repository labs (shipped labs are not unknown_field).
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include "exprs/plugin_manifest.h"
#include "exprs/plugin_quotas.h"
#include "teaching_admin/labspec_authoring.h"

#include <json/json.h>

#include <QSet>
#include <QString>

#include <memory>
#include <string>

using namespace exprs;

TEST_CASE( "an unknown runtime survives the manifest round trip",
           "[mixed][w1_38][manifest]" )
{
    const std::string json = R"({
        "manifest_version": 1,
        "id": "org.example.unknown-runtime",
        "name": "Unknown Runtime",
        "version": "1.0.0",
        "api_version": "1.0",
        "abi_version": 1,
        "capabilities": ["operator"],
        "entrypoint": "libunknown.so",
        "entrypoint_kind": "native",
        "runtime": "quantum-sandbox"
    })";
    PluginManifest manifest;
    Json::Value root;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
    REQUIRE( reader->parse( json.data(), json.data() + json.size(), &root, &errors ) );
    PluginDiagnostic error;
    REQUIRE( PluginManifest::fromJson( root, manifest, error ) );
    REQUIRE( manifest.runtimeUnknown );
    CHECK( manifest.runtimeDeclared == "quantum-sandbox" );

    // The cache round trip must preserve the DECLARED value, not rewrite it
    // to "in-process" (which made the validator accept it on the next scan).
    const Json::Value serialized = manifest.toJson();
    CHECK( serialized["runtime"].asString() == "quantum-sandbox" );

    PluginManifest reparsed;
    REQUIRE( PluginManifest::fromJson( serialized, reparsed, error ) );
    CHECK( reparsed.runtimeUnknown );
    CHECK( reparsed.runtimeDeclared == "quantum-sandbox" );
}

TEST_CASE( "quota zero inherits the host ceiling instead of bypassing it",
           "[mixed][w1_38][quota]" )
{
    PluginQuota ceilings;
    ceilings.workerCpuRatePercent = 50;
    ceilings.maxChildProcesses = 4;

    PluginQuota uncapped;
    uncapped.workerCpuRatePercent = 0; // manifest: "no plugin-level limit"
    uncapped.maxChildProcesses = 0;
    uncapped.clampTo( ceilings );
    CHECK( uncapped.workerCpuRatePercent == 50 );
    CHECK( uncapped.maxChildProcesses == 4 );

    PluginQuota explicitValues;
    explicitValues.workerCpuRatePercent = 20;
    explicitValues.maxChildProcesses = 10;
    explicitValues.clampTo( ceilings );
    CHECK( explicitValues.workerCpuRatePercent == 20 );
    CHECK( explicitValues.maxChildProcesses == 4 );
}

TEST_CASE( "the LabSpec legal keys cover the shipped labs and both schemas",
           "[mixed][w1_38][labspec]" )
{
    const QSet<QString> keys = sicnu::teaching_admin::legalLabspecTopKeys();
    // Repository lab01/lab02 keys that used to be rejected as unknown_field.
    CHECK( keys.contains( QStringLiteral( "objective" ) ) );
    CHECK( keys.contains( QStringLiteral( "objective_zh" ) ) );
    CHECK( keys.contains( QStringLiteral( "prerequisite_knowledge" ) ) );
    CHECK( keys.contains( QStringLiteral( "expected_artifacts" ) ) );
    CHECK( keys.contains( QStringLiteral( "grading_rules" ) ) );
    CHECK( keys.contains( QStringLiteral( "param_ranges" ) ) );
    CHECK( keys.contains( QStringLiteral( "thinking_questions" ) ) );
    // D3 schema properties.
    CHECK( keys.contains( QStringLiteral( "dependencies" ) ) );
    CHECK( keys.contains( QStringLiteral( "notes" ) ) );
    // Keys in neither authority were removed.
    CHECK_FALSE( keys.contains( QStringLiteral( "common_mistakes" ) ) );
    CHECK_FALSE( keys.contains( QStringLiteral( "human_only" ) ) );
}
