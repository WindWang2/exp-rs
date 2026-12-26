// test_cli_history_dispatch.cpp — wiring follow-up (GOAL 01 WP B):
// `history export` / `history prune` are routed in cli_commands.cpp; this
// suite drives the REAL sicnu_geo_rs_cli binary so the e2e claim covers the
// dispatch hop itself (the command bodies stay pinned by
// cli_history_export.py through the fixture driver). The store is seeded
// through the REAL store API via cli_history_export_fixture `seed` — the
// same four shapes as the fixture e2e: old completed, old pinned, recent
// completed, recent failed.
//
// Discovery contract (CLI 3.0 convention, docs/headless/README.md): an
// unknown subcommand answers E-6 with the full family vocabulary in
// `error_details.expected`. `--help` is NOT part of this contract: any argv
// carrying a `--help*` token is answered by the global Unified Help 6.0
// projection in main_cli.cpp BEFORE command dispatch (DECISIONS D-13 in the
// track planning notes).
//
// Pattern: the popen()/WEXITSTATUS CLI-spawn fixture of
// test_cli_exit_codes_r4. POSIX-only (popen), like that family.
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "support/offline_probe.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <system_error>

#include <unistd.h>

#ifndef SICNU_TEST_CLI
#error "SICNU_TEST_CLI must point at sicnu_geo_rs_cli"
#endif
#ifndef SICNU_TEST_HISTORY_FIXTURE
#error "SICNU_TEST_HISTORY_FIXTURE must point at cli_history_export_fixture"
#endif

namespace
{

struct RunResult
{
    int exitCode = -1;
    std::string output;  // stdout
    std::string allText; // stdout + stderr
};

std::string shellQuote( const std::string &text )
{
    REQUIRE( text.find( '\'' ) == std::string::npos );
    return "'" + text + "'";
}

int runCommand( const std::string &command, std::string *output )
{
    FILE *pipe = ::popen( ( command + " </dev/null" ).c_str(), "r" );
    REQUIRE( pipe != nullptr );
    char buffer[4096];
    size_t read = 0;
    while ( ( read = fread( buffer, 1, sizeof( buffer ), pipe ) ) > 0 )
    {
        if ( output )
            output->append( buffer, read );
    }
    const int status = ::pclose( pipe );
    return WIFEXITED( status ) ? WEXITSTATUS( status ) : -1;
}

/// Runs the real CLI with stderr merged into the captured text (the text
/// mode four-tuple lands on stderr).
RunResult runCli( const std::string &args, const std::filesystem::path &scratch )
{
    const std::string captured = ( scratch / "capture.txt" ).string();
    RunResult result;
    result.exitCode = runCommand( shellQuote( SICNU_TEST_CLI ) + " " + args + " >"
                                      + shellQuote( captured ) + " 2>&1",
                                  nullptr );
    std::ifstream file( captured, std::ios::binary );
    result.allText.assign( std::istreambuf_iterator<char>( file ), std::istreambuf_iterator<char>() );
    return result;
}

/// The ADR 0211 envelope: the first captured line that starts a JSON object.
Json::Value parseEnvelope( const std::string &text )
{
    std::istringstream stream( text );
    std::string line;
    while ( std::getline( stream, line ) )
    {
        const size_t braceAt = line.find( '{' );
        if ( braceAt == std::string::npos )
            continue;
        Json::Value root;
        Json::Reader reader;
        if ( reader.parse( line.substr( braceAt ), root, false ) && root.isObject() )
            return root;
    }
    return Json::Value( Json::nullValue );
}

/// Runs `<args> --json`, requires @p expectedExit and a well-formed envelope
/// (ok must match the exit code), and returns it.
Json::Value runEnvelope( const std::string &args, int expectedExit,
                         const std::filesystem::path &scratch )
{
    const RunResult result = runCli( args + " --json", scratch );
    const Json::Value envelope = parseEnvelope( result.allText );
    if ( result.exitCode != expectedExit || !envelope.isObject() )
        FAIL( "`" << args << "`: exit " << result.exitCode << " (expected " << expectedExit
                   << ")\noutput:\n" << result.allText );
    REQUIRE( envelope.get( "ok", !expectedExit ).asBool() == ( expectedExit == 0 ) );
    REQUIRE( envelope.get( "command", "" ).asString() == "history" );
    return envelope;
}

/// A fresh scratch dir holding a seeded four-record store (real store API).
/// The dir name carries the pid, so concurrent runs cannot collide; the seed
/// outcome is checked by the test body, not here — an assertion inside a
/// constructor would skip the destructor and leak the dir.
struct SeededStore
{
    std::filesystem::path dir;
    std::string db;
    int seedExit = -1;

    explicit SeededStore( const char *name )
        : dir( std::filesystem::temp_directory_path()
               / ( std::string( name ) + "-" + std::to_string( ::getpid() ) ) )
    {
        std::filesystem::remove_all( dir );
        std::filesystem::create_directories( dir );
        db = ( dir / "dispatch.governance.db" ).string();
        seedExit = runCommand( shellQuote( SICNU_TEST_HISTORY_FIXTURE ) + " seed "
                                   + shellQuote( db ),
                               nullptr );
    }
    ~SeededStore() { std::error_code ec; std::filesystem::remove_all( dir, ec ); }
};

int listCount( const SeededStore &store )
{
    const Json::Value envelope =
        runEnvelope( "history list " + shellQuote( store.db ), 0, store.dir );
    return envelope["data"].get( "count", -1 ).asInt();
}

std::string fileText( const std::string &path )
{
    std::ifstream file( path, std::ios::binary );
    return std::string( std::istreambuf_iterator<char>( file ), std::istreambuf_iterator<char>() );
}

} // namespace

TEST_CASE( "history family vocabulary names export and prune over the real CLI",
           "[cli][history][dispatch]" )
{
    SeededStore store( "cli-history-dispatch-vocab" );
    REQUIRE( store.seedExit == 0 );

    // Unknown subcommand → E-6 whose `expected` carries the whole family
    // usage (the CLI 3.0 discovery surface for subcommands).
    const Json::Value envelope = runEnvelope(
        "history frobnicate " + shellQuote( store.db ), 6, store.dir );
    REQUIRE( envelope["error_details"].get( "code", "" ).asString() == "E-6:INVALID_INPUT" );
    const std::string expected = envelope["error_details"].get( "expected", "" ).asString();
    REQUIRE( expected.find( "history export" ) != std::string::npos );
    REQUIRE( expected.find( "history prune" ) != std::string::npos );
    REQUIRE( expected.find( "<list|show|export|prune>" ) != std::string::npos );

    REQUIRE( listCount( store ) == 4 ); // the seeded shapes, readable through list
}

TEST_CASE( "history export over the real CLI: both formats are the same sanitized record set",
           "[cli][history][dispatch]" )
{
    SeededStore store( "cli-history-dispatch-export" );
    REQUIRE( store.seedExit == 0 );
    const std::string qdb = shellQuote( store.db );

    // Usage errors → E-6 (ADR 0211).
    REQUIRE( runEnvelope( "history export " + qdb, 6, store.dir ).isObject() ); // no --format
    REQUIRE( runEnvelope( "history export " + qdb + " --format=xml --out="
                          + shellQuote( ( store.dir / "x" ).string() ), 6, store.dir ).isObject() );
    REQUIRE( runEnvelope( "history export " + qdb + " --format=json", 6, store.dir ).isObject() );
    REQUIRE( runEnvelope( "history export --format=json --out="
                          + shellQuote( ( store.dir / "x" ).string() ), 6, store.dir ).isObject() );
    REQUIRE( runEnvelope( "history export " + shellQuote( ( store.dir / "no-such.db" ).string() )
                              + " --format=json --out=" + shellQuote( ( store.dir / "x" ).string() ),
                          6, store.dir ).isObject() );

    // Both formats export the same record set.
    for ( const std::string format : { "json", "csv" } )
    {
        const std::string out = ( store.dir / ( "runs." + format ) ).string();
        const Json::Value envelope =
            runEnvelope( "history export " + qdb + " --format=" + format + " --out="
                             + shellQuote( out ), 0, store.dir );
        REQUIRE( envelope["data"].get( "format", "" ).asString() == format );
        REQUIRE( envelope["data"].get( "rows", -1 ).asInt64() == 4 );
        REQUIRE( envelope["data"].get( "bytes", 0 ).asInt64() > 0 );
        REQUIRE( static_cast<Json::Int64>( std::filesystem::file_size( out ) )
                 == envelope["data"].get( "bytes", 0 ).asInt64() );

        // Sanitized export: credential params never widen, path params stay
        // basename-reduced.
        const std::string text = fileText( out );
        REQUIRE( text.find( "hunter2" ) == std::string::npos );
        REQUIRE( text.find( "/data/fixtures" ) == std::string::npos );
    }

    // export never writes to the store.
    REQUIRE( listCount( store ) == 4 );
}

TEST_CASE( "history prune over the real CLI: dry-run by default, --apply is explicit",
           "[cli][history][dispatch]" )
{
    SeededStore store( "cli-history-dispatch-prune" );
    REQUIRE( store.seedExit == 0 );
    const std::string qdb = shellQuote( store.db );
    REQUIRE( listCount( store ) == 4 );

    // No mode flag at all → a plan, and nothing is deleted.
    {
        const Json::Value dry = runEnvelope( "history prune " + qdb, 0, store.dir );
        REQUIRE( dry["data"].get( "mode", "" ).asString() == "dry-run" );
        REQUIRE( dry["data"].get( "candidate_count", -1 ).asInt64() == 1 ); // old, unpinned only
        REQUIRE( dry["data"].get( "pinned", -1 ).asInt64() == 1 );
        REQUIRE( listCount( store ) == 4 );
    }
    // Explicit --dry-run: the same plan, still nothing deleted.
    {
        const Json::Value dry = runEnvelope( "history prune " + qdb + " --dry-run", 0, store.dir );
        REQUIRE( dry["data"].get( "mode", "" ).asString() == "dry-run" );
        REQUIRE( listCount( store ) == 4 );
    }
    // The two modes are mutually exclusive; a non-positive window is E-6.
    REQUIRE( runEnvelope( "history prune " + qdb + " --apply --dry-run", 6, store.dir ).isObject() );
    REQUIRE( runEnvelope( "history prune " + qdb + " --older-than=0", 6, store.dir ).isObject() );
    REQUIRE( listCount( store ) == 4 );

    // --apply executes the plan in one transaction; the pinned record survives.
    {
        const Json::Value apply = runEnvelope( "history prune " + qdb + " --apply", 0, store.dir );
        REQUIRE( apply["data"].get( "mode", "" ).asString() == "apply" );
        REQUIRE( apply["data"].get( "deleted", -1 ).asInt64() == 1 );
        REQUIRE( listCount( store ) == 3 );
        const Json::Value show = runEnvelope( "history show " + qdb + " --execution=task-old-pinned",
                                              0, store.dir );
        REQUIRE( show["data"]["record"].get( "executionId", "" ).asString() == "task-old-pinned" );
    }
}
