// tests/test_mixed_swarm_w4_52.cpp
//
// Deterministic regression cases for issue-sweep cluster W4-52.

#include <json/json.h>

#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#include <map>
#include <optional>
#include <string>

#include "verification/verify_engine.h"
#include "verification/verify_error_codes.h"
#include "verification/verify_types.h"
#include "verify_adapters/bounded_io.h"
#include "workflow/pipeline_run_coordinator.h"
#include "workflow/workflow_checkpoint.h"
#include "workflow/workflow_run_coordinator.h"

namespace
{

using sicnu::verify::ArtifactInfo;
using sicnu::verify::IArtifactProbe;
using sicnu::verify::IStateView;
using sicnu::verify::VerificationCheckSpec;
using sicnu::verify::VerificationContext;
using sicnu::verify::VerificationStatus;

VerificationCheckSpec makeCheck( const std::string &id, const std::string &kind,
                                 const Json::Value &params )
{
    VerificationCheckSpec check;
    check.checkId = id;
    check.kind = kind;
    check.params = params;
    return check;
}

class FakeStateView final : public IStateView
{
  public:
    std::map<std::string, Json::Value> values;

    std::optional<Json::Value> state( const std::string &key ) override
    {
        const auto found = values.find( key );
        if ( found == values.end() )
            return std::nullopt;
        return found->second;
    }
};

class FakeArtifactProbe final : public IArtifactProbe
{
  public:
    std::map<std::string, ArtifactInfo> artifacts;

    std::optional<ArtifactInfo> probe( const std::string &path ) override
    {
        const auto found = artifacts.find( path );
        if ( found == artifacts.end() )
            return std::nullopt;
        return found->second;
    }

    std::optional<Json::Value> readJson( const std::string & ) override
    {
        return std::nullopt;
    }
};

bool writeTextFile( const QString &path, const QByteArray &text )
{
    QFile file( path );
    if ( !file.open( QIODevice::WriteOnly | QIODevice::Truncate ) )
        return false;
    return file.write( text ) == text.size();
}

} // namespace

TEST_CASE( "state invariant: cross-family equality pins are invalid [F-S-verify-01-02]",
           "[verify][w4-52]" )
{
    FakeStateView state;
    state.values["count"] = Json::UInt64( 5 );

    Json::Value expectation( Json::objectValue );
    expectation["key"] = "count";
    expectation["op"] = "ne";
    expectation["value"] = "5";
    Json::Value params( Json::objectValue );
    params["expectations"].append( expectation );

    VerificationContext context;
    context.stateView = &state;
    const auto result = sicnu::verify::evaluateCheck(
        makeCheck( "state", "state.invariant", params ), context );

    REQUIRE( result.status == VerificationStatus::Fail );
    REQUIRE( result.code == sicnu::verify::kCodeInvalidSpec );
}

TEST_CASE( "verifier validation: inert tolerance pins are rejected [F-S-verify-01-05]",
           "[verify][w4-52]" )
{
    Json::Value relation( Json::objectValue );
    relation["left"] = "left";
    relation["right"] = "right";
    relation["op"] = "lt";
    relation["tolerance"] = 0.25;
    Json::Value relationParams( Json::objectValue );
    relationParams["relations"].append( relation );
    const auto relationErrors = sicnu::verify::validateCheckParams(
        makeCheck( "rel", "relational.consistency", relationParams ) );
    REQUIRE( relationErrors.size() == 1 );
    REQUIRE( relationErrors.front().find( "must not carry a tolerance" ) != std::string::npos );

    Json::Value outputA( Json::objectValue );
    outputA["path"] = "a.tif";
    Json::Value outputB( Json::objectValue );
    outputB["path"] = "b.tif";
    Json::Value cross( Json::objectValue );
    cross["outputs"].append( outputA );
    cross["outputs"].append( outputB );
    cross["sameGrid"] = true;
    cross["tolerance"] = 0.25;
    const auto crossErrors = sicnu::verify::validateCheckParams(
        makeCheck( "cross", "cross.output.consistency", cross ) );
    REQUIRE( crossErrors.size() == 1 );
    REQUIRE( crossErrors.front().find( "not defined for exact cross-output comparisons" ) != std::string::npos );
}

TEST_CASE( "reproducibility digest pins must be lowercase hex [F-S-verify-01-04]",
           "[verify][w4-52]" )
{
    Json::Value params( Json::objectValue );
    params["path"] = "artifact.bin";
    params["expectedDigest"] = std::string( 64, 'A' );
    REQUIRE_FALSE( sicnu::verify::validateCheckParams(
        makeCheck( "digest", "reproducibility.digest", params ) ).empty() );

    params["expectedDigest"] = std::string( 64, 'a' );
    REQUIRE( sicnu::verify::validateCheckParams(
        makeCheck( "digest", "reproducibility.digest", params ) ).empty() );
}

TEST_CASE( "reproducibility digest evidence tags unavailable digests [R1-_longtail-P3-14]",
           "[verify][w4-52]" )
{
    FakeArtifactProbe probe;
    ArtifactInfo artifact;
    artifact.exists = true;
    artifact.digest.clear();
    probe.artifacts["artifact.bin"] = artifact;

    Json::Value params( Json::objectValue );
    params["path"] = "artifact.bin";
    params["expectedDigest"] = std::string( 64, 'a' );

    VerificationContext context;
    context.artifactProbe = &probe;
    const auto result = sicnu::verify::evaluateCheck(
        makeCheck( "digest", "reproducibility.digest", params ), context );

    REQUIRE( result.status == VerificationStatus::Indeterminate );
    REQUIRE( result.code == sicnu::verify::kCodeDigestUnavailable );
    REQUIRE( result.evidence.has_value() );
    const Json::Value actual = result.evidence->observed["digests"]["actual"];
    REQUIRE( actual.isObject() );
    REQUIRE( actual["path"].asString() == "artifact.bin" );
    REQUIRE( actual["available"].asBool() == false );
    REQUIRE_FALSE( actual.isMember( "hex" ) );
}

#if defined( Q_OS_LINUX )
TEST_CASE( "bounded reads refuse content appearing after stat [F-S-verify-adapters-01-02]",
           "[verify][adapters][w4-52]" )
{
    // procfs reports a zero stat size but generates bytes at read time. That
    // is the same stat-then-read shape as a file growing after stat: filling
    // the one-byte sentinel request can never be a complete stable snapshot.
    const auto result = sicnu::verify_adapters::readFileBounded( "/proc/self/cmdline", 128 );
    REQUIRE( result.failure == sicnu::verify_adapters::IoFailure::OverCap );
}
#endif

TEST_CASE( "pipeline document validation rejects duplicate output paths [F-S-workflow-01-02]",
           "[workflow][w4-52]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    sicnu::workflow::WorkflowDocument document;
    document.workflowId = "duplicate-output-regression";
    for ( const QString nodeId : { QStringLiteral( "a" ), QStringLiteral( "b" ) } )
    {
        sicnu::workflow::NodeFact node;
        node.nodeId = nodeId;
        node.operatorId = QStringLiteral( "rs:unbound" );
        node.parameters.insert( QStringLiteral( "output" ), QStringLiteral( "same.tif" ) );
        document.nodes.append( node );
    }

    sicnu::workflow::PipelineRunCoordinator coordinator;
    QString error;
    REQUIRE_FALSE( coordinator.startRun( document, dir.path(), &error ) );
    REQUIRE( error.contains( QStringLiteral( "ir2.duplicate_output" ) ) );

    for ( sicnu::workflow::NodeFact &node : document.nodes )
    {
        node.parameters.remove( QStringLiteral( "output" ) );
        node.parameters.insert( QStringLiteral( "output_path" ), QStringLiteral( "same.tif" ) );
    }
    error.clear();
    REQUIRE_FALSE( coordinator.startRun( document, dir.path(), &error ) );
    REQUIRE( error.contains( QStringLiteral( "ir2.duplicate_output" ) ) );
}

TEST_CASE( "checkpoint election quarantines a terminal resume ghost [F-S-workflow-02-02]",
           "[workflow][w4-52]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    const QByteArray original = R"({"version":2,"runId":"original","state":"Running"})";
    const QByteArray ghost =
        R"({"version":2,"runId":"original_resume","state":"Failed","resumeOf":"original"})";
    const QString originalPath = dir.filePath( QStringLiteral( "checkpoint_original.json" ) );
    const QString ghostPath = dir.filePath( QStringLiteral( "checkpoint_original_resume.json" ) );
    REQUIRE( writeTextFile( originalPath, original ) );
    REQUIRE( writeTextFile( ghostPath, ghost ) );

    REQUIRE( sicnu::workflow::WorkflowCheckpointManager::electCheckpoints( dir.path() ) == 1 );
    REQUIRE( QFile::exists( originalPath ) );
    REQUIRE_FALSE( QFile::exists( ghostPath ) );
    REQUIRE( QFile::exists( ghostPath + QStringLiteral( ".orphaned" ) ) );
}

TEST_CASE( "workflow coordinator rejects path-shaped run ids [F-S-workflow-03-03]",
           "[workflow][w4-52]" )
{
    if ( !QCoreApplication::instance() )
    {
        int argc = 1;
        static char arg0[] = "test_mixed_swarm_w4_52";
        char *argv[] = { arg0, nullptr };
        new QCoreApplication( argc, argv ); // process-lifetime test app, same pattern as coordinator suites
    }
    auto &coordinator = sicnu::workflow::WorkflowRunCoordinator::instance();
    const std::string hostile = "../outside";

    REQUIRE( coordinator.pipelineIdForRun( hostile ) == -1 );
    REQUIRE( coordinator.runForRunIdReadOnly( hostile ) == nullptr );
    REQUIRE_FALSE( coordinator.hasCheckpointFor( hostile ) );

    QString error;
    REQUIRE( coordinator.resumeRun( hostile, &error ) == -1 );
    REQUIRE( error == QStringLiteral( "Invalid run id" ) );
}
