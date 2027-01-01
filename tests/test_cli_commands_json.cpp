// tests/test_cli_commands_json.cpp — CLI machine-readable contract smoke:
// envelope shape, api_version stamp, and stable exit codes (Phase L).
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "support/http_range_server.h"
#include "support/offline_probe.h"

#include <cstdio>
#include <filesystem>
#include <system_error>

#ifndef _WIN32
#include <sys/wait.h>
#endif

#include "support/exprs_test_env.h"
#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#ifndef SICNU_TEST_CLI
#error "SICNU_TEST_CLI must point at sicnu_geo_rs_cli"
#endif

namespace {

struct RunResult
{
    int exitCode = -1;
    std::string output;
    std::string stderrOutput;
};

RunResult runCli( const std::string &args )
{
    // stderr discard spelling is shell-dependent: popen uses /bin/sh on
    // POSIX (2>/dev/null) and cmd.exe on Windows (2>NUL) — the POSIX spelling
    // under cmd.exe would swallow the merge of stderr into the parsed output.
#if defined( _WIN32 )
    std::string command = std::string( SICNU_TEST_CLI ) + " " + args + " 2>NUL";
#else
    std::string command = std::string( SICNU_TEST_CLI ) + " " + args + " 2>/dev/null";
#endif
#if defined( _WIN32 )
    FILE *pipe = ::_popen( command.c_str(), "r" );
#else
    FILE *pipe = ::popen( command.c_str(), "r" );
#endif
    REQUIRE( pipe != nullptr );
    char buffer[4096];
    size_t read = 0;
    RunResult result;
    while ( ( read = fread( buffer, 1, sizeof( buffer ), pipe ) ) > 0 )
        result.output.append( buffer, read );
#if defined( _WIN32 )
    // _pclose returns the command's exit code, not a POSIX wait status.
    result.exitCode = ::_pclose( pipe );
#else
    const int status = ::pclose( pipe );
    result.exitCode = WIFEXITED( status ) ? WEXITSTATUS( status ) : -1;
#endif
    return result;
}

// R15-B (#1505 T11): the CLI's remote entry points refuse private-network
// origins by default. The cases below drive an in-test LOOPBACK fixture, so
// they opt in explicitly through this one helper (never a global switch).
RunResult runCliLoopback( const std::string &args )
{
    return runCli( args + " --allow-private-network" );
}

RunResult runCliWithStderr( const std::string &args )
{
    const std::filesystem::path stderrPath =
        std::filesystem::temp_directory_path()
        / ( "sicnu_cli_json_stderr_" + std::to_string( std::random_device{}() ) + ".log" );
    std::string command =
        std::string( SICNU_TEST_CLI ) + " " + args + " 2>\"" + stderrPath.string() + "\"";
#if defined( _WIN32 )
    FILE *pipe = ::_popen( command.c_str(), "r" );
#else
    FILE *pipe = ::popen( command.c_str(), "r" );
#endif
    REQUIRE( pipe != nullptr );
    char buffer[4096];
    size_t read = 0;
    RunResult result;
    while ( ( read = fread( buffer, 1, sizeof( buffer ), pipe ) ) > 0 )
        result.output.append( buffer, read );
#if defined( _WIN32 )
    result.exitCode = ::_pclose( pipe );
#else
    const int status = ::pclose( pipe );
    result.exitCode = WIFEXITED( status ) ? WEXITSTATUS( status ) : -1;
#endif
    {
        std::ifstream errStream( stderrPath, std::ios::binary );
        if ( errStream.is_open() )
        {
            std::ostringstream oss;
            oss << errStream.rdbuf();
            result.stderrOutput = oss.str();
        }
    }
    std::error_code ec;
    std::filesystem::remove( stderrPath, ec );
    return result;
}

RunResult runCliLoopbackWithStderr( const std::string &args )
{
    return runCliWithStderr( args + " --allow-private-network" );
}

Json::Value parseEnvelope( const std::string &text )
{
    Json::Value root;
    Json::Reader reader;
    reader.parse( text, root, false );
    return root;
}

std::vector<unsigned char> fixtureBytes( const std::string &relativePath )
{
    const std::filesystem::path path = std::filesystem::path( CMAKE_SOURCE_DIR ) / relativePath;
    std::ifstream in( path, std::ios::binary );
    REQUIRE( in.is_open() );
    std::ostringstream bytes;
    bytes << in.rdbuf();
    const std::string text = bytes.str();
    return { text.begin(), text.end() };
}

bool hasFinding( const Json::Value &report, const std::string &check, const std::string &severity )
{
    if ( !report["findings"].isArray() )
        return false;
    for ( const Json::Value &finding : report["findings"] )
    {
        if ( finding["check"].asString() == check && finding["severity"].asString() == severity )
            return true;
    }
    return false;
}
} // namespace

// ADR 0146: never die by timeout when the loopback transport is missing —
// report `sicnu-skip: <reason>` + exit 77 instead.
SICNU_OFFLINE_GUARD()


TEST_CASE( "algorithms list produces the documented envelope", "[cli][json]" )
{
    const auto result = runCli( "algorithms list --json" );
    REQUIRE( result.exitCode == 0 );
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE( envelope.isObject() );
    REQUIRE( envelope.get( "ok", false ).asBool() );
    REQUIRE( envelope.get( "command", "" ).asString() == "algorithms" );
    REQUIRE( envelope["data"].isArray() );
    REQUIRE( envelope.get( "api_version", "" ).asString() == "3.0" );
}

TEST_CASE( "unknown algorithms map to the missing-dependency exit code", "[cli][json]" )
{
    const auto result = runCli( "algorithms schema no:such_operator --json" );
    REQUIRE( result.exitCode == 5 ); // exprs::ExitCode::MissingDependency
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE_FALSE( envelope.get( "ok", true ).asBool() );
}

TEST_CASE( "workflow validate enforces the public schema", "[cli][json]" )
{
    // Write an invalid workflow and validate it through the CLI. Pid-unique
    // path (#1392 WP-J): the fixed /tmp name is shared by every parallel
    // one-case-per-process invocation of this binary.
    const std::string path =
        std::filesystem::temp_directory_path()
        / ( "exprs_cli_test_workflow."
            + std::to_string( exprs_test::localPid() ) + ".json" );
    {
        std::ofstream output( path, std::ios::trunc );
        output << R"({"schema_version": 1, "id": "t", "steps": []})";
    }
    struct FileCleanup {
        const std::string &p;
        std::error_code ec;
        ~FileCleanup() { std::filesystem::remove( p, ec ); }
    } fileCleanup{ path };
    const auto result = runCli( std::string( "workflow validate " ) + path );
    REQUIRE( result.exitCode == 2 ); // exprs::ExitCode::ValidationFailure
}

TEST_CASE( "workflow validate survives a depth bomb without crashing", "[cli][json]" )
{
    // #2315 acceptance: the deprecated Json::Reader here recursed without a
    // depth bound — a file of '[' bytes overflowed the stack and killed the
    // CLI outright. The bounded reader must return a typed invalid-input
    // refusal instead.
    const std::string path =
        std::filesystem::temp_directory_path()
        / ( "exprs_cli_test_bomb." + std::to_string( exprs_test::localPid() ) + ".json" );
    {
        std::ofstream output( path, std::ios::trunc );
        // 4000 open brackets: past every stackLimit pin, deep enough to have
        // crashed the legacy recursive reader outright.
        output << std::string( 4000, '[' ) << std::string( 4000, ']' );
    }
    struct FileCleanup {
        const std::string &p;
        std::error_code ec;
        ~FileCleanup() { std::filesystem::remove( p, ec ); }
    } fileCleanup{ path };
    const auto result = runCli( std::string( "workflow validate " ) + path );
    // A crash yields no structured output and a signal exit; a typed refusal
    // is InvalidInput (6) or ValidationFailure (2) — never a signal.
    INFO( "output: " + result.output );
    REQUIRE( result.exitCode >= 0 ); // process exited rather than signalled
    CHECK( ( result.exitCode == 6 || result.exitCode == 2 ) );
}

// ---------------------------------------------------------------------------
// 8.0 — data identity / data cache check (Data Fabric track, pkg I): the CLI
// projection of the remote-identity contract over a live loopback origin.
// ---------------------------------------------------------------------------

TEST_CASE( "data identity reports a redacted, provable remote identity",
           "[cli][json][identity][utc8]" )
{
    sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 4096, 0x11 ) );
    server.setEtag( "\"cli-identity-1\"" );

    // A SIGNED URL: the credential-shaped query value must never appear in
    // the output — this is the redaction contract, made falsifiable.
    const std::string secret = "srv1signature9f2cSECRETvalue";
    const std::string signedUrl = server.url() + "?X-Goog-Signature=" + secret;
    const auto result = runCliLoopbackWithStderr( "data identity --json " + signedUrl );
    REQUIRE( result.exitCode == 0 );
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE( envelope.get( "ok", false ).asBool() );
    REQUIRE( envelope.get( "command", "" ).asString() == "data" );
    const Json::Value &identity = envelope["data"]["identity"];
    REQUIRE( identity.isObject() );
    CHECK( identity.get( "state", "" ).asString() == "fresh" );
    CHECK( envelope["data"]["token_provable"].asBool() );
    // The query string is stripped from the identity basis — the token stays
    // provable AND the secret is absent from every emitted byte (stdout + stderr).
    CHECK( result.output.find( secret ) == std::string::npos );
    CHECK( result.stderrOutput.find( secret ) == std::string::npos );
}

TEST_CASE( "data identity folds offline origins into an honest state",
           "[cli][json][identity][utc8]" )
{
    // Port 1 on loopback: nothing listens there; the probe must answer with
    // an offline identity, not a crash or a fabricated fresh state.
    const auto result = runCliLoopback( "data identity --json http://127.0.0.1:1/offline.tif" );
    REQUIRE( result.exitCode == 0 );
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE( envelope.get( "ok", false ).asBool() );
    CHECK( envelope["data"]["identity"].get( "state", "" ).asString() == "offline" );
    CHECK_FALSE( envelope["data"]["token_provable"].asBool() );
}

TEST_CASE( "data doctor exposes remote origin probing",
           "[cli][json][doctor][utc8]" )
{
    sicnu::geo::testsupport::HttpRangeServer server(
        fixtureBytes( "tests/fixtures/lab/terrain_slope_reference.tif" ) );
    server.setEtag( "\"cli-doctor-probe\"" );

    const auto withoutProbe = runCliLoopback( "data doctor --json " + server.url() );
    REQUIRE( withoutProbe.exitCode == 0 );
    const Json::Value withoutEnvelope = parseEnvelope( withoutProbe.output );
    REQUIRE( withoutEnvelope.get( "ok", false ).asBool() );
    CHECK_FALSE( hasFinding( withoutEnvelope["data"], "cacheability", "ok" ) );

    const auto withProbe = runCliLoopback( "data doctor --json " + server.url() + " --remote-probe" );
    INFO( "output: " + withProbe.output );
    REQUIRE( withProbe.exitCode == 0 );
    const Json::Value withEnvelope = parseEnvelope( withProbe.output );
    REQUIRE( withEnvelope.get( "ok", false ).asBool() );
    CHECK( withEnvelope["data"].get( "readable", false ).asBool() );
    CHECK( hasFinding( withEnvelope["data"], "cacheability", "ok" ) );
}

TEST_CASE( "data cache reports byte accounting through the range cache",
           "[cli][json][cache][utc8]" )
{
    sicnu::geo::testsupport::HttpRangeServer server( std::vector<unsigned char>( 8192, 0x22 ) );
    server.setEtag( "\"cli-cache-1\"" );

    const auto result = runCliLoopback( "data cache --json " + server.url() + " --bytes 2048" );
    REQUIRE( result.exitCode == 0 );
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE( envelope.get( "ok", false ).asBool() );
    const Json::Value &data = envelope["data"];
    REQUIRE( data.isObject() );
    CHECK( data.get( "bytes_read", Json::Value( 0 ) ).asUInt64() == 2048 );
    // The bytes served came from the origin once (bounded ranged GETs).
    CHECK( data["telemetry_delta"].get( "bytes_served", Json::Value( 0 ) ).asUInt64() == 2048 );
    CHECK( data["telemetry_delta"].get( "bytes_fetched", Json::Value( 0 ) ).asUInt64() >= 2048 );
    CHECK( data["config"].get( "stale_policy", "" ).asString() == "revalidate_on_open" );
}

TEST_CASE( "data cache status reports the process-local cache state",
           "[cli][json][cache][utc8]" )
{
    // Read-only contract: status must not install anything, so a fresh CLI
    // process honestly reports `installed: false` with no telemetry yet and
    // the effective default configuration.
    const auto result = runCli( "data cache status --json" );
    REQUIRE( result.exitCode == 0 );
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE( envelope.get( "ok", false ).asBool() );
    REQUIRE( envelope.get( "command", "" ).asString() == "data" );
    const Json::Value &data = envelope["data"];
    REQUIRE( data.isObject() );
    CHECK_FALSE( data.get( "installed", true ).asBool() );
    CHECK( data["config"].get( "stale_policy", "" ).asString() == "revalidate_on_open" );
    CHECK( data["config"].get( "block_size", Json::Value( 0 ) ).asUInt64() == 64 * 1024 );
    CHECK( data["telemetry"].isNull() );
    CHECK( data["disk"].isObject() );
    CHECK_FALSE( data["disk"].get( "enabled", true ).asBool() );
}

TEST_CASE( "data cache clear drops the process-local cache",
           "[cli][json][cache][utc8]" )
{
    const auto result = runCli( "data cache clear --json" );
    REQUIRE( result.exitCode == 0 );
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE( envelope.get( "ok", false ).asBool() );
    const Json::Value &data = envelope["data"];
    REQUIRE( data.isObject() );
    CHECK( data.get( "cleared", false ).asBool() );
    // The disk layer reports post-clear stats (disabled by default: an empty
    // directory means the process-local clear had nothing to unlink).
    CHECK( data["disk"].isObject() );
}

TEST_CASE( "data cache keeps the positional-URL grammar for multi-token forms",
           "[cli][json][cache][utc8]" )
{
    // F7 regression guard: `status`/`clear` are claimed only in the exact
    // single-argument form; with a further argument present, the first token
    // stays a positional path (here: an unopenable one) instead of a
    // subcommand.
    const auto result = runCli( "data cache status extra.tif --json" );
    REQUIRE( result.exitCode == 6 ); // exprs::ExitCode::InvalidInput
    const Json::Value envelope = parseEnvelope( result.output );
    REQUIRE_FALSE( envelope.get( "ok", true ).asBool() );
}


TEST_CASE( "cache prefetch requires a spec after consuming options", "[cli][json][p1]" )
{
    for ( const char *options : { "", "--max-bytes 100", "--allow-private-network",
                                  "--max-bytes 100 --allow-private-network" } )
    {
        const auto result = runCli( std::string( "data cache prefetch --json " ) + options );
        CHECK( result.exitCode == 6 ); // InvalidInput
        const Json::Value envelope = parseEnvelope( result.output );
        CHECK_FALSE( envelope.get( "ok", true ).asBool() );
        CHECK( result.output.find( "requires a spec.json path" ) != std::string::npos );
    }
}
