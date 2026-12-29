// test_verify_forwarding_removed.cpp — pins the completion of ADR 0218's
// intermediate layer removal (arch-debt-layer2): the src/verify forwarding
// headers and the sicnu_verifier INTERFACE alias are gone, and the authority
// surface (src/verification, target sicnu_verification) is the only remaining
// include path. The behavioral contract of the unified core is pinned by
// tests/test_verify_core_unification.cpp; this file only asserts existence:
// the old paths must not resolve, the authority paths must.
//
// The header-existence half is compile-time on purpose: __has_include sees
// exactly what a caller would resolve through the same include roots as this
// target, so a resurrected forwarding header fails the build, not a runtime
// assertion.

#include <catch2/catch_test_macros.hpp>

// --- the eleven retired forwarding paths must not resolve -------------------

#if __has_include("verify/projections.h")
static_assert(false, "verify/projections.h is gone — include verification/projections.h");
#endif
#if __has_include("verify/verify_context.h")
static_assert(false, "verify/verify_context.h is gone — include verification/verify_context.h");
#endif
#if __has_include("verify/verify_engine.h")
static_assert(false, "verify/verify_engine.h is gone — include verification/verify_engine.h");
#endif
#if __has_include("verify/verify_error_codes.h")
static_assert(false, "verify/verify_error_codes.h is gone — include verification/verify_error_codes.h");
#endif
#if __has_include("verify/verify_levels.h")
static_assert(false, "verify/verify_levels.h is gone — include verification/verify_levels.h");
#endif
#if __has_include("verify/verify_locale.h")
static_assert(false, "verify/verify_locale.h is gone — include verification/verify_locale.h");
#endif
#if __has_include("verify/verify_pack.h")
static_assert(false, "verify/verify_pack.h is gone — include verification/verify_pack.h");
#endif
#if __has_include("verify/verify_render.h")
static_assert(false, "verify/verify_render.h is gone — include verification/verify_render.h");
#endif
#if __has_include("verify/verify_sha256.h")
static_assert(false, "verify/verify_sha256.h is gone — include verification/verify_sha256.h");
#endif
#if __has_include("verify/verify_status.h")
static_assert(false, "verify/verify_status.h is gone — include verification/verify_status.h");
#endif
#if __has_include("verify/verify_types.h")
static_assert(false, "verify/verify_types.h is gone — include verification/verify_types.h");
#endif

// --- the authority surface must resolve -------------------------------------

#include "verification/verify_engine.h"
#include "verification/verify_status.h"
#include "verification/verify_types.h"

#include <string>

TEST_CASE( "verification forwarding layer is removed; authority resolves",
           "[verify][unification][forwarding_removed]" )
{
  // The include-only proof is above (static_asserts). One reachability
  // REQUIRE keeps this a runtime test as well: the authority namespace
  // spelled through the surviving headers.
  REQUIRE( std::string{ sicnu::verify::statusToWire( sicnu::verify::VerificationStatus::Pass ) } ==
           "pass" );
}
