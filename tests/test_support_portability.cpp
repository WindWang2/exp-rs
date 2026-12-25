// tests/test_support_portability.cpp — self-test of the test-side
// portability seam (GOAL 05 WP A, Completion gate 1). The layer exists so
// test targets never call POSIX process/environment APIs directly; these
// cases pin the seam's own contract on the host that runs them.
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>

#include "support/sicnu_test_portability.h"

#include <cstdlib>
#include <string>

TEST_CASE( "portability seam: pid is positive and stable", "[support_portability]" )
{
    const long first = sicnu_test::pid();
    REQUIRE( first > 0 );
    REQUIRE( sicnu_test::pid() == first );
}

TEST_CASE( "portability seam: setEnv/unsetEnv round-trip through getenv", "[support_portability]" )
{
    const std::string name = "SICNU_TEST_PORTABILITY_PROBE";
    sicnu_test::unsetEnv( name );

    REQUIRE( sicnu_test::setEnv( name, "alpha" ) );
    REQUIRE( ::getenv( name.c_str() ) != nullptr );
    REQUIRE( std::string( ::getenv( name.c_str() ) ) == "alpha" );

    // overwrite=1 semantics: a second set replaces the value.
    REQUIRE( sicnu_test::setEnv( name, "beta" ) );
    REQUIRE( std::string( ::getenv( name.c_str() ) ) == "beta" );

    REQUIRE( sicnu_test::unsetEnv( name ) );
    REQUIRE( ::getenv( name.c_str() ) == nullptr );
    // Unsetting an already-absent name stays a success (idempotent).
    REQUIRE( sicnu_test::unsetEnv( name ) );
}

TEST_CASE( "portability seam: ScopedEnv restores the prior environment", "[support_portability]" )
{
    const std::string name = "SICNU_TEST_PORTABILITY_SCOPED";
    sicnu_test::unsetEnv( name );

    {
        const sicnu_test::ScopedEnv scoped( name, "temporary" );
        REQUIRE( ::getenv( name.c_str() ) != nullptr );
        REQUIRE( std::string( ::getenv( name.c_str() ) ) == "temporary" );
    }
    // Was absent before the scope: absent again afterwards.
    REQUIRE( ::getenv( name.c_str() ) == nullptr );

    REQUIRE( sicnu_test::setEnv( name, "original" ) );
    {
        const sicnu_test::ScopedEnv scoped( name, "temporary" );
        REQUIRE( std::string( ::getenv( name.c_str() ) ) == "temporary" );
    }
    // Had a value before the scope: that exact value is back.
    REQUIRE( std::string( ::getenv( name.c_str() ) ) == "original" );
    REQUIRE( sicnu_test::unsetEnv( name ) );
}
