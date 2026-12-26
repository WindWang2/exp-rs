// test_cli_outputs_crypto_dispatch.cpp — wiring follow-up (GOAL 01 WP A):
// `outputs pack` / `outputs unpack` are routed in cli_commands.cpp AND the
// command TU is compiled into the real binary; this suite drives the REAL
// sicnu_geo_rs_cli (not the test-only shim) so the e2e claim covers the
// dispatch hop and the link itself. Command-body semantics stay pinned by
// cli_outputs_crypto.py over the shim; the ADR 0211 exit-code table mirrors
// it (usage 6 / auth 3 / backend 5).
//
// Discovery contract (CLI 3.0 convention, docs/headless/README.md): a verb
// documents itself through the E-6 four-tuple — `outputs pack` with no
// arguments answers `error_details.expected = "usage: outputs pack <dir>
// --out=<vault> [--iterations=N]"`. `--help` is NOT part of this contract:
// any argv carrying a `--help*` token is answered by the global Unified
// Help 6.0 projection in main_cli.cpp BEFORE command dispatch, so it never
// reaches the family (DECISIONS D-13 in the track planning notes).
//
// Pattern: the popen()/WEXITSTATUS CLI-spawn fixture of
// test_cli_exit_codes_r4, plus per-run env overrides (the password comes
// from SICNU_EXPORT_VAULT_PASSWORD and never from argv).
#include <catch2/catch_test_macros.hpp>

#include <json/json.h>

#include "processing/framework/output_crypto.h"
#include "support/offline_probe.h"

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include <unistd.h>

#ifndef SICNU_TEST_CLI
#error "SICNU_TEST_CLI must point at sicnu_geo_rs_cli"
#endif

namespace
{

constexpr const char *kPasswordEnv = "SICNU_EXPORT_VAULT_PASSWORD";

struct RunResult
{
    int exitCode = -1;
    std::string output;     // stdout
    std::string stderrText; // stderr (captured only when a scratch dir is given)
    std::string allText;    // stdout + stderr (password-leak sweep)
    std::string invocation; // the CLI words that ran (diagnostics only)
};

std::string shellQuote( const std::string &text )
{
    REQUIRE( text.find( '\'' ) == std::string::npos );
    return "'" + text + "'";
}

/// Runs the real CLI. @p env holds NAME=value entries applied on top of the
/// inherited environment (each shell-quoted as one word). The password env
/// is pinned to empty unless @p env supplies it, so a developer shell that
/// happens to export SICNU_EXPORT_VAULT_PASSWORD cannot change the outcome.
/// stdin is /dev/null: the password prompt must take the non-interactive
/// E-6 path, never block on a terminal. Diagnostics record the invocation
/// without the env prefix, so no env VALUE — the password included — is
/// ever printed by a failing assertion.
RunResult runCli( const std::string &args, const std::vector<std::string> &env = {},
                  const std::filesystem::path &scratch = {}, const std::string &name = "run" )
{
    std::string command = "env " + shellQuote( std::string( kPasswordEnv ) + "=" );
    for ( const std::string &entry : env )
        command += " " + shellQuote( entry );
    const std::string invocation =
        shellQuote( SICNU_TEST_CLI ) + " " + args + " </dev/null"
        + ( scratch.empty()
                ? " 2>/dev/null"
                : " 2>" + shellQuote( ( scratch / ( name + ".stderr" ) ).string() ) );
    command += " " + invocation;
    FILE *pipe = ::popen( command.c_str(), "r" );
    REQUIRE( pipe != nullptr );
    char buffer[4096];
    size_t read = 0;
    RunResult result;
    while ( ( read = fread( buffer, 1, sizeof( buffer ), pipe ) ) > 0 )
        result.output.append( buffer, read );
    const int status = ::pclose( pipe );
    result.exitCode = WIFEXITED( status ) ? WEXITSTATUS( status ) : -1;
    if ( !scratch.empty() )
    {
        std::ifstream errFile( scratch / ( name + ".stderr" ), std::ios::binary );
        result.stderrText.assign( std::istreambuf_iterator<char>( errFile ),
                                  std::istreambuf_iterator<char>() );
    }
    result.allText = result.output + result.stderrText;
    result.invocation = invocation;
    return result;
}

/// The ADR 0211 envelope: the first stdout line that starts a JSON object
/// (anything the runtime prints before it is not part of the contract).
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

/// Runs `<args> --json`, requires @p expectedExit and a well-formed failure
/// envelope, and returns it (stdout + stderr are printed on mismatch).
Json::Value requireErrorEnvelope( const std::string &args, int expectedExit,
                                  const std::vector<std::string> &env = {},
                                  const std::filesystem::path &scratch = {} )
{
    const RunResult result = runCli( args + " --json", env, scratch, "err" );
    const Json::Value envelope = parseEnvelope( result.output );
    if ( result.exitCode != expectedExit || !envelope.isObject() )
        FAIL( "`" << args << "`: exit " << result.exitCode << " (expected " << expectedExit
                   << ")\ninvocation: " << result.invocation << "\nstdout: " << result.output
                   << "\nstderr: " << result.stderrText );
    REQUIRE( envelope.get( "ok", true ).asBool() == false );
    REQUIRE( envelope.get( "command", "" ).asString() == "outputs" );
    return envelope;
}

/// A minimal export-shaped tree: two payload files plus a valid
/// sicnu.output-manifest/1 (the same shape cli_outputs_crypto.py seeds), so
// unpack's restored-manifest chain check can verify. The digests come from
// the framework's own in-process SHA-256.
std::filesystem::path makeExportTree( const std::filesystem::path &root )
{
    const std::filesystem::path src = root / "export";
    std::filesystem::create_directories( src );
    const std::string files[] = { "result.tif", "extra.csv" };
    const std::string bodies[] = { "fake-tiff-payload", "a,b\n1,2\n" };
    Json::Value entries( Json::arrayValue );
    for ( int i = 0; i < 2; ++i )
    {
        { std::ofstream out( src / files[i], std::ios::binary ); out << bodies[i]; }
        uint8_t digest[32];
        sicnu::outputs::sha256Bytes( reinterpret_cast<const uint8_t *>( bodies[i].data() ),
                                     bodies[i].size(), digest );
        std::ostringstream hex;
        for ( const uint8_t byte : digest )
            hex << std::hex << std::setw( 2 ) << std::setfill( '0' ) << static_cast<int>( byte );
        Json::Value entry( Json::objectValue );
        entry["assetId"] = "asset-" + std::to_string( i );
        entry["executionId"] = "task-1";
        entry["file"] = files[i];
        entry["sourcePath"] = "/data/" + files[i];
        entry["bytes"] = static_cast<Json::Int64>( bodies[i].size() );
        entry["sha256"] = hex.str();
        entry["status"] = "ok";
        entries.append( entry );
    }
    Json::Value manifest( Json::objectValue );
    manifest["schema"] = "sicnu.output-manifest/1";
    manifest["destination"] = "export";
    manifest["entries"] = entries;
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    { std::ofstream out( src / "manifest.json", std::ios::binary );
      out << Json::writeString( builder, manifest ); }
    return src;
}

bool contains( const std::string &haystack, const std::string &needle )
{
    return haystack.find( needle ) != std::string::npos;
}

/// A scratch dir whose name carries the pid (concurrent runs cannot collide).
std::filesystem::path scratchDir( const char *name )
{
    const std::filesystem::path tmp = std::filesystem::temp_directory_path()
                                      / ( std::string( name ) + "-" + std::to_string( ::getpid() ) );
    std::filesystem::remove_all( tmp );
    std::filesystem::create_directories( tmp );
    return tmp;
}

} // namespace

TEST_CASE( "outputs pack/unpack usage errors carry the verb usage over the real CLI",
           "[cli][outputs][crypto][dispatch]" )
{
    const std::filesystem::path tmp = scratchDir( "cli-outputs-crypto-dispatch-usage" );
    const std::filesystem::path src = makeExportTree( tmp );
    const std::string vault = ( tmp / "export.vault" ).string();

    // No arguments → E-6, and the four-tuple names the verb's usage: this is
    // how the routed pair is discoverable from the real binary.
    {
        const Json::Value pack = requireErrorEnvelope( "outputs pack", 6, {}, tmp );
        REQUIRE( pack["error_details"].get( "code", "" ).asString() == "E-6:INVALID_INPUT" );
        REQUIRE( contains( pack["error_details"].get( "expected", "" ).asString(),
                           "outputs pack <dir> --out=<vault>" ) );
    }
    {
        const Json::Value unpack = requireErrorEnvelope( "outputs unpack", 6, {}, tmp );
        REQUIRE( unpack["error_details"].get( "code", "" ).asString() == "E-6:INVALID_INPUT" );
        REQUIRE( contains( unpack["error_details"].get( "expected", "" ).asString(),
                           "outputs unpack <vault> --dest=<dir>" ) );
    }

    // Missing option / unreadable input → E-6.
    REQUIRE( requireErrorEnvelope( "outputs pack '" + src.string() + "'", 6, {}, tmp ).isObject() );
    REQUIRE( requireErrorEnvelope( "outputs pack '" + ( tmp / "no-such" ).string() + "' --out='" + vault
                                   + "'", 6, {}, tmp ).isObject() );
    REQUIRE( requireErrorEnvelope( "outputs unpack '" + ( tmp / "missing.vault" ).string() + "' --dest='"
                                   + ( tmp / "dest" ).string() + "'", 6, {}, tmp ).isObject() );

    // No password source and stdin is not a terminal → E-6 (never a hang).
    REQUIRE( requireErrorEnvelope( "outputs pack '" + src.string() + "' --out='" + vault + "'", 6, {},
                                   tmp ).isObject() );

    // Nothing above may have created the vault: usage errors have no side effects.
    REQUIRE( !std::filesystem::exists( vault ) );

    std::filesystem::remove_all( tmp );
}

TEST_CASE( "outputs pack/unpack roundtrip over the real CLI",
           "[cli][outputs][crypto][dispatch]" )
{
    const std::filesystem::path tmp = scratchDir( "cli-outputs-crypto-dispatch-roundtrip" );
    const std::filesystem::path src = makeExportTree( tmp );
    const std::string vault = ( tmp / "export.vault" ).string();
    const std::string dest = ( tmp / "restored" ).string();
    const std::string password = "correct horse battery staple";
    const std::vector<std::string> withPassword = { std::string( kPasswordEnv ) + "=" + password };

    // pack success: envelope, entry count, and no password in argv/stdout/stderr.
    {
        const RunResult pack = runCli( "outputs pack '" + src.string() + "' --out='" + vault
                                       + "' --iterations=1000 --json",
                                       withPassword, tmp, "pack" );
        const Json::Value envelope = parseEnvelope( pack.output );
        if ( pack.exitCode != 0 || !envelope.isObject() )
            FAIL( "pack: exit " << pack.exitCode << "\nstdout: " << pack.output << "\nstderr: "
                                << pack.stderrText );
        REQUIRE( envelope.get( "ok", false ).asBool() == true );
        REQUIRE( envelope.get( "command", "" ).asString() == "outputs" );
        REQUIRE( envelope["data"].get( "entries", 0 ).asInt64() == 3 ); // 2 payload files + manifest
        REQUIRE( std::filesystem::exists( vault ) );
        REQUIRE( contains( pack.allText, password ) == false );
    }

    // Wrong password → typed E-3 (AUTH_FAILED is deliberately
    // indistinguishable from tampering), and no plaintext byte is written.
    {
        const Json::Value bad = requireErrorEnvelope(
            "outputs unpack '" + vault + "' --dest='" + dest + "'", 3,
            { std::string( kPasswordEnv ) + "=wrong-password" }, tmp );
        REQUIRE( bad["error_details"].get( "code", "" ).asString() == "E-3:EXECUTION_FAILURE" );
        REQUIRE( !std::filesystem::exists( dest ) );
    }

    // unpack success: the restored tree re-enters the pre-existing verify chain.
    {
        const RunResult unpack = runCli( "outputs unpack '" + vault + "' --dest='" + dest + "' --json",
                                         withPassword, tmp, "unpack" );
        const Json::Value envelope = parseEnvelope( unpack.output );
        if ( unpack.exitCode != 0 || !envelope.isObject() )
            FAIL( "unpack: exit " << unpack.exitCode << "\nstdout: " << unpack.output << "\nstderr: "
                                  << unpack.stderrText );
        REQUIRE( envelope.get( "ok", false ).asBool() == true );
        REQUIRE( envelope["data"].get( "manifestChecked", false ).asBool() == true );
        REQUIRE( envelope["data"].get( "manifestVerdict", "" ).asString() == "ok" );
        REQUIRE( contains( unpack.allText, password ) == false );
        REQUIRE( std::filesystem::exists( dest + "/manifest.json" ) );
        REQUIRE( std::filesystem::exists( dest + "/result.tif" ) );
        REQUIRE( std::filesystem::exists( dest + "/extra.csv" ) );

        const RunResult verify = runCli( "outputs verify '" + dest + "' --json" );
        const Json::Value verifyEnvelope = parseEnvelope( verify.output );
        if ( verify.exitCode != 0 || !verifyEnvelope.isObject() )
            FAIL( "verify: exit " << verify.exitCode << "\nstdout: " << verify.output );
        REQUIRE( verifyEnvelope["data"].get( "verified", false ).asBool() == true );
    }

    std::filesystem::remove_all( tmp );
}

TEST_CASE( "outputs pack without the cipher backend is typed MISSING_DEPENDENCY over the real CLI",
           "[cli][outputs][crypto][dispatch]" )
{
    const std::filesystem::path tmp = scratchDir( "cli-outputs-crypto-dispatch-nobackend" );
    const std::filesystem::path src = makeExportTree( tmp );
    const std::string vault = ( tmp / "export.vault" ).string();

    // The default backend drives the system `openssl` tool through PATH; an
    // empty PATH makes it unavailable → the command must refuse typed (E-5),
    // never fall back to home-grown crypto and never write the vault.
    const Json::Value envelope = requireErrorEnvelope(
        "outputs pack '" + src.string() + "' --out='" + vault + "' --iterations=1000", 5,
        { "PATH=", std::string( kPasswordEnv ) + "=correct horse battery staple" }, tmp );
    REQUIRE( envelope["error_details"].get( "code", "" ).asString() == "E-5:MISSING_DEPENDENCY" );
    REQUIRE( !std::filesystem::exists( vault ) );

    std::filesystem::remove_all( tmp );
}
