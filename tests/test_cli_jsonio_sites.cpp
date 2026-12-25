// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the cli-module parseRefs site (cli_agent_ops_commands.cpp)
// migrated to sicnu::jsonio::parseBounded. The parse function is file-local;
// the seam is the exported commandAgentSession flag loop, whose
// "--refs must be a JSON object" typed refusal is the parse-failure shape.
// Harness mirrors test_cli_agent_ops.cpp (local CliIO mirror capturing the
// JSON envelope).
//
// NOTE: the agent_loop/agent_ops headers come FIRST — Qt's `slots` macro
// would break FakeScenario's `slots` member otherwise (see
// test_cli_agent_ops.cpp).
#include "agent_loop/fake_seams.h"
#include "agent_ops/ops_driver.h"

#include <catch2/catch_test_macros.hpp>

#include "cli/cli_agent_ops_commands.h"
#include "cli/cli_commands.h"

#include <json/json.h>
#include <json/writer.h>
#include "exprs/version.h"

#include <QStringList>

#include <string>

using namespace sicnu::agent_ops;
using namespace sicnu::agent_loop;

/// The real CliIO methods live in the CLI executable; tests link a faithful
/// local mirror (same envelope shape) that captures the JSON document.
namespace sicnu::cli {
thread_local std::string g_lastEnvelope;

int CliIO::finish( bool ok, const std::string &command, Json::Value data, int exitCode,
                   const Json::Value &diagnostics, const std::string &errorMessage,
                   const CliErrorDetails *errorDetails ) const
{
    Json::Value envelope( Json::objectValue );
    envelope["ok"] = ok;
    envelope["command"] = command;
    envelope["data"] = std::move( data );
    if ( !ok && !errorMessage.empty() )
        envelope["error"] = errorMessage;
    if ( !ok && errorMessage.empty() )
        envelope["error"] = "request failed";
    if ( errorDetails )
        envelope["error_details"] = errorDetails->toJson();
    envelope["api_version"] = std::string( EXP_RS_PLUGIN_API_VERSION );
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    g_lastEnvelope = Json::writeString( builder, envelope );
    return exitCode;
}

void CliIO::reportProgress( int, int, double, const std::string & ) const {}
void CliIO::reportLog( const std::string &, const std::string & ) const {}
} // namespace sicnu::cli

namespace
{

struct CliRun
{
    int exitCode = -1;
    Json::Value envelope;
};

CliRun runSessionWith( const QStringList &arguments, OpsDriver *driver )
{
    CliRun run;
    sicnu::cli::CliIO io;
    io.json = true;
    run.exitCode = sicnu::cli::commandAgentSession( arguments, io, driver );
    const std::string &out = sicnu::cli::g_lastEnvelope;
    if ( !out.empty() )
    {
        Json::CharReaderBuilder builder;
        std::string error;
        Json::CharReader *reader = builder.newCharReader();
        reader->parse( out.data(), out.data() + out.size(), &run.envelope, &error );
        delete reader;
    }
    return run;
}

OpsDriver::Options wiredOptions( FakeSeams &seams )
{
    OpsDriver::Options options;
    options.deps.seams = { &seams.dataProvider(), &seams.planner(), &seams.preflight(),
                           &seams.executor(), &seams.verifier(), &seams.diagnoser() };
    return options;
}

std::string deepNestedArray( int depth )
{
    std::string text;
    for ( int i = 0; i < depth; ++i )
        text += '[';
    text += '1';
    for ( int i = 0; i < depth; ++i )
        text += ']';
    return text;
}

} // namespace

TEST_CASE( "agent session --refs rejects a depth bomb with the typed InvalidInput refusal",
           "[cli][jsonio_sites][parse_refs]" )
{
    const CliRun run = runSessionWith( { QStringLiteral( "status" ), QStringLiteral( "--refs" ),
                                         QString::fromStdString( deepNestedArray( 500 ) ) },
                                       nullptr );
    REQUIRE( run.exitCode == 6 ); // exprs ExitCode::InvalidInput
    REQUIRE( run.envelope["error"].asString().find( "--refs must be a JSON object" ) !=
             std::string::npos );
}

TEST_CASE( "agent session --refs parses a well-formed refs object through the bounded reader",
           "[cli][jsonio_sites][parse_refs]" )
{
    // A wired driver keeps the flow past flag parsing alive once the refs
    // object parses (the status action answers through the fake seams).
    FakeScenario scenario;
    FakeSeams seams( scenario );
    OpsDriver driver( wiredOptions( seams ) );
    const CliRun run = runSessionWith( { QStringLiteral( "status" ), QStringLiteral( "--refs" ),
                                         QStringLiteral( "{\"dataset\":\"probe\"}" ) },
                                       &driver );
    // The parse succeeded: the refusal is NOT the refs shape error (whatever
    // the status action answers downstream without a live session).
    REQUIRE( run.envelope["error"].asString().find( "--refs must be a JSON object" ) ==
             std::string::npos );
}
