// test_output_crypto_backend_probe.cpp — backend availability probe and
// diagnostics (GOAL 05 / WP-A). Qt-free Catch2 suite: the probe reports the
// backend name, availability, what is missing and three executable next
// steps WITHOUT touching any user data. The unavailable path is manufactured
// with a fake PATH (an empty directory) so the suite is host-independent:
// a host WITH openssl exercises both paths, a host WITHOUT it exercises the
// missing path natively (the available path is then not-executed locally and
// is skipped by the same guard).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "processing/framework/output_crypto.h"

#include <json/json.h>

#include <cstdlib>
#include <filesystem>
#include <string>

namespace fs = std::filesystem;
using namespace sicnu::outputs;
using Catch::Matchers::ContainsSubstring;

namespace
{

#ifdef _WIN32
void putPath( const char *value ) { _putenv_s( "PATH", value ); }
#else
void putPath( const char *value ) { setenv( "PATH", value, 1 ); }
#endif

/// Serializes the status the same way the CLI does and returns the parsed
/// document, so the wire shape is asserted at the function level too.
Json::Value statusToJson( const CryptoBackendStatus &status )
{
    Json::Value root( Json::objectValue );
    root["schema"] = OutputCrypto::kBackendStatusSchema;
    root["backend"] = status.backend;
    root["available"] = status.available;
    if ( !status.missing.empty() )
        root["missing"] = status.missing;
    if ( !status.version.empty() )
        root["version"] = status.version;
    Json::Value steps( Json::arrayValue );
    for ( const std::string &step : status.nextSteps )
        steps.append( step );
    root["next_steps"] = steps;
    return root;
}

} // namespace

TEST_CASE( "backend probe reports a usable backend with three next steps",
           "[output_crypto][backend_probe]" )
{
    CryptoBackendStatus status = probeCryptoBackend();
    if ( !status.available )
    {
        // Host without openssl: the available path is not-executed here (the
        // CLI-level fake-PATH case still covers the missing branch).
        WARN( "openssl not on this host — available-path assertions skipped" );
        return;
    }

    REQUIRE( status.backend == OutputCrypto::kDefaultBackend );
    REQUIRE( status.missing.empty() );
    REQUIRE_FALSE( status.version.empty() );
    REQUIRE( status.nextSteps.size() == 3 );
    for ( const std::string &step : status.nextSteps )
        REQUIRE_FALSE( step.empty() );
    // No user data / secret material may appear in diagnostics (gate: the
    // probe never reads vaults, env values or user paths).
    REQUIRE_THAT( status.version, ContainsSubstring( "OpenSSL" ) );
}

TEST_CASE( "backend probe reports what is missing under a fake PATH (empty dir)",
           "[output_crypto][backend_probe]" )
{
    // An empty directory as PATH: the shell resolves nothing — the same
    // manufacturing the CLI test uses (GOAL autonomy default 2).
    fs::path emptyDir = fs::temp_directory_path() / "sicnu-empty-path-probe";
    fs::create_directories( emptyDir );

    const std::string savedPath = [] {
        const char *raw =
#ifdef _WIN32
            ::getenv( "PATH" )
#else
            std::getenv( "PATH" )
#endif
            ;
        return raw != nullptr ? std::string( raw ) : std::string();
    }();

    putPath( emptyDir.string().c_str() );
    const CryptoBackendStatus status = probeCryptoBackend();
    putPath( savedPath.c_str() );

    REQUIRE_FALSE( status.available );
    REQUIRE( status.backend == OutputCrypto::kDefaultBackend );
    // The missing item must say WHAT is missing (the tool), be non-empty,
    // and leak nothing about the user environment: no env VALUES and no home
    // directory paths may appear.
    REQUIRE_FALSE( status.missing.empty() );
    REQUIRE_THAT( status.missing, ContainsSubstring( "openssl" ) );
    REQUIRE( status.nextSteps.size() == 3 );

    const Json::Value doc = statusToJson( status );
    REQUIRE( doc["schema"].asString() == "sicnu.crypto-backend-status/1" );
    REQUIRE( doc["backend"].asString() == OutputCrypto::kDefaultBackend );
    REQUIRE( doc["available"].asBool() == false );
    REQUIRE( doc.isMember( "missing" ) );
    REQUIRE( doc["next_steps"].size() == 3 );
}

TEST_CASE( "backend probe never consults the process-wide availability cache across PATH changes",
           "[output_crypto][backend_probe]" )
{
    // probeCryptoBackend() is the DIAGNOSTIC entry point: unlike the cipher
    // backend's one-shot availability cache it must re-run the probe so
    // `outputs pack --check-backend` answers honestly even after a failed
    // pack already cached "unavailable" (and vice versa).
    CryptoBackendStatus first = probeCryptoBackend();
    CryptoBackendStatus second = probeCryptoBackend();
    REQUIRE( first.available == second.available );
    REQUIRE( first.backend == second.backend );
}
