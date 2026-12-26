// tests/test_verify_core_unification.cpp
//
// ADR 0218 — verification-core merge pin.
//
// There is ONE authoritative verification core: src/verification (target
// sicnu_verification). src/verify keeps forwarding headers plus the compat
// link target sicnu_verification, so every existing consumer compiles unchanged.
// This suite pins what the merge must not change, and exercises the verify
// side THROUGH the forwarding layer:
//
//   1. one verdict algebra, three spellings — sicnu::verify::aggregateStatus,
//      sicnu::verification::combineAll and sicnu::verification::latticeCombine
//      agree on every multiset of size 0..3 over Pass / Fail / Indeterminate,
//      including "empty evidence is Indeterminate" (vacuous truth is not
//      success); both wire spellings are the same closed lowercase set;
//   2. the engine stays fail-closed — unknown kind and missing provider are
//      Indeterminate, an invalid / unsealable / empty spec is one synthetic
//      spec.valid Fail, and a real observation still separates Pass / Fail /
//      Indeterminate with its typed codes;
//   3. pack composition keeps its rejection semantics — a duplicate specId is
//      a conflict, never silently overridden — and its order-independent
//      canonical digest;
//   4. both digest seams ride the single digest (platform/digest).
//
// Light target: links sicnu_verification + Catch2 + jsoncpp only.

#include <json/json.h>

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

// The compat layer — every header below is a forwarding header in src/verify.
#include "verification/verify_context.h"
#include "verification/verify_engine.h"
#include "verification/verify_error_codes.h"
#include "verification/verify_pack.h"
#include "verification/verify_sha256.h"
#include "verification/verify_status.h"
#include "verification/verify_types.h"

// The authority side, directly.
#include "verification/digest.h"
#include "verification/result_lattice.h"
#include "verification/status_lattice.h"

namespace
{

using sicnu::verification::CheckStatus;
using sicnu::verification::LatticeVerdict;
using sicnu::verify::VerificationCheckResult;
using sicnu::verify::VerificationCheckSpec;
using sicnu::verify::VerificationContext;
using sicnu::verify::VerificationReport;
using sicnu::verify::VerificationSpec;
using sicnu::verify::VerificationStatus;

// Index-aligned: the same three states in the three spellings.
constexpr LatticeVerdict kLattice[3] = { LatticeVerdict::Pass, LatticeVerdict::Fail,
                                          LatticeVerdict::Indeterminate };
constexpr VerificationStatus kVerify[3] = { VerificationStatus::Pass, VerificationStatus::Fail,
                                             VerificationStatus::Indeterminate };
constexpr CheckStatus kCheck[3] = { CheckStatus::Pass, CheckStatus::Fail, CheckStatus::Indeterminate };

LatticeVerdict latticeOf( VerificationStatus status )
{
    switch ( status )
    {
        case VerificationStatus::Pass:
            return LatticeVerdict::Pass;
        case VerificationStatus::Fail:
            return LatticeVerdict::Fail;
        case VerificationStatus::Indeterminate:
            return LatticeVerdict::Indeterminate;
    }
    return LatticeVerdict::Indeterminate;
}

LatticeVerdict latticeOf( CheckStatus status )
{
    switch ( status )
    {
        case CheckStatus::Pass:
            return LatticeVerdict::Pass;
        case CheckStatus::Fail:
            return LatticeVerdict::Fail;
        case CheckStatus::Indeterminate:
            return LatticeVerdict::Indeterminate;
    }
    return LatticeVerdict::Indeterminate;
}

VerificationCheckSpec makeCheck( const std::string &id, const std::string &kind )
{
    VerificationCheckSpec check;
    check.checkId = id;
    check.kind = kind;
    check.params = Json::Value( Json::objectValue );
    return check;
}

/// A well-formed spec: one artifact.exists check with concrete params.
VerificationSpec validSpec( const std::string &specId )
{
    VerificationSpec spec;
    spec.specId = specId;
    spec.scope = "node";
    VerificationCheckSpec check = makeCheck( "ex", "artifact.exists" );
    check.params["path"] = "out.tif";
    spec.checks.push_back( check );
    return spec;
}

class FakeArtifactProbe : public sicnu::verify::IArtifactProbe
{
  public:
    std::map<std::string, sicnu::verify::ArtifactInfo> artifacts;

    std::optional<sicnu::verify::ArtifactInfo> probe( const std::string &path ) override
    {
        const auto found = artifacts.find( path );
        if ( found == artifacts.end() )
            return std::nullopt; // cannot answer -> unreadable gap
        return found->second;
    }
    std::optional<Json::Value> readJson( const std::string & ) override { return std::nullopt; }
};

bool isLowercaseHex( const std::string &text, std::size_t length )
{
    if ( text.size() != length )
        return false;
    for ( const char c : text )
    {
        const bool ok = ( c >= '0' && c <= '9' ) || ( c >= 'a' && c <= 'f' );
        if ( !ok )
            return false;
    }
    return true;
}

} // namespace

// ---------------------------------------------------------------------------
// 1. One lattice, three spellings
// ---------------------------------------------------------------------------

TEST_CASE( "verify core: empty evidence is Indeterminate on every spelling",
           "[verify][unification][lattice]" )
{
    REQUIRE( sicnu::verify::aggregateStatus( {} ) == VerificationStatus::Indeterminate );
    REQUIRE( sicnu::verification::combineAll( {} ) == CheckStatus::Indeterminate );
    REQUIRE( sicnu::verification::latticeCombine( kLattice, kLattice ) == LatticeVerdict::Indeterminate );
}

TEST_CASE( "verify core: aggregateStatus, combineAll and latticeCombine agree on every multiset",
           "[verify][unification][lattice]" )
{
    // Exhaustive over all tuples of length 1..3 (every multiset of that size
    // appears among them). The authority is latticeCombine; both module
    // spellings must map into it and back without drift.
    for ( const std::size_t length : { 1u, 2u, 3u } )
    {
        std::size_t tuples = 1;
        for ( std::size_t k = 0; k < length; ++k )
            tuples *= 3;
        for ( std::size_t t = 0; t < tuples; ++t )
        {
            std::vector<VerificationStatus> verifyInputs;
            std::vector<CheckStatus> checkInputs;
            std::vector<LatticeVerdict> latticeInputs;
            std::size_t x = t;
            for ( std::size_t k = 0; k < length; ++k )
            {
                verifyInputs.push_back( kVerify[x % 3] );
                checkInputs.push_back( kCheck[x % 3] );
                latticeInputs.push_back( kLattice[x % 3] );
                x /= 3;
            }
            CAPTURE( length, t );
            const LatticeVerdict expected =
                sicnu::verification::latticeCombine( latticeInputs.begin(), latticeInputs.end() );
            REQUIRE( latticeOf( sicnu::verify::aggregateStatus( verifyInputs ) ) == expected );
            REQUIRE( latticeOf( sicnu::verification::combineAll( checkInputs ) ) == expected );
        }
    }

    // The pairwise form used by check_runner roll-ups agrees as well.
    for ( const CheckStatus left : kCheck )
        for ( const CheckStatus right : kCheck )
        {
            const LatticeVerdict pair[2] = { latticeOf( left ), latticeOf( right ) };
            CAPTURE( static_cast<int>( left ), static_cast<int>( right ) );
            REQUIRE( latticeOf( sicnu::verification::combineStatus( left, right ) ) ==
                     sicnu::verification::latticeCombine( pair, pair + 2 ) );
        }

    // The named rules, stated once in words.
    REQUIRE( sicnu::verify::aggregateStatus( { VerificationStatus::Pass } ) == VerificationStatus::Pass );
    REQUIRE( sicnu::verify::aggregateStatus( { VerificationStatus::Pass, VerificationStatus::Fail } ) ==
             VerificationStatus::Fail );
    REQUIRE( sicnu::verify::aggregateStatus( { VerificationStatus::Indeterminate, VerificationStatus::Fail } ) ==
             VerificationStatus::Fail );
    REQUIRE( sicnu::verify::aggregateStatus( { VerificationStatus::Pass, VerificationStatus::Indeterminate } ) ==
             VerificationStatus::Indeterminate );
}

TEST_CASE( "verify core: wire spellings are one closed lowercase set on both sides",
           "[verify][unification][lattice]" )
{
    for ( std::size_t i = 0; i < 3; ++i )
        REQUIRE( std::string( sicnu::verify::statusToWire( kVerify[i] ) ) ==
                 std::string( sicnu::verification::statusToWire( kCheck[i] ) ) );
    REQUIRE( std::string( sicnu::verification::statusToWire( CheckStatus::Pass ) ) == "pass" );
    REQUIRE( std::string( sicnu::verification::statusToWire( CheckStatus::Fail ) ) == "fail" );
    REQUIRE( std::string( sicnu::verification::statusToWire( CheckStatus::Indeterminate ) ) ==
             "indeterminate" );

    // Look-alikes are refused, never mapped.
    for ( const char *lookAlike : { "passed", "PASS", "", "unknown" } )
    {
        CheckStatus out = CheckStatus::Pass;
        CAPTURE( lookAlike );
        REQUIRE_FALSE( sicnu::verification::statusFromWire( lookAlike, out ) );
    }
}

// ---------------------------------------------------------------------------
// 2. Engine verdicts through the forwarding headers
// ---------------------------------------------------------------------------

TEST_CASE( "verify core: engine verdicts are unchanged through the forwarding layer",
           "[verify][unification][engine]" )
{
    using namespace sicnu::verify;

    SECTION( "the vocabulary-engine interlock holds" )
    {
        for ( const std::string &kind : kCheckKinds )
            REQUIRE( hasEvaluator( kind ) );
        REQUIRE_FALSE( hasEvaluator( "artifact.vibes" ) );
        REQUIRE_FALSE( hasEvaluator( "" ) );
    }

    SECTION( "an unknown kind is Indeterminate — never a pass, never a fail" )
    {
        const VerificationCheckResult forged = evaluateCheck( makeCheck( "forged", "kind.nobody.implements" ),
                                                              VerificationContext{} );
        REQUIRE( forged.status == VerificationStatus::Indeterminate );
        REQUIRE( forged.code == kCodeProviderMissing );
    }

    SECTION( "a missing provider is Indeterminate across the whole report" )
    {
        const VerificationReport report = evaluate( validSpec( "spec.no.providers" ), VerificationContext{} );
        REQUIRE( report.overall == VerificationStatus::Indeterminate );
        REQUIRE( report.checks.size() == 1 );
        REQUIRE( report.checks.front().status == VerificationStatus::Indeterminate );
        REQUIRE( report.checks.front().code == kCodeProviderMissing );
    }

    SECTION( "a real observation separates Pass, Fail and Indeterminate with typed codes" )
    {
        FakeArtifactProbe artifacts;
        sicnu::verify::ArtifactInfo present;
        present.exists = true;
        present.kind = "raster";
        present.sizeBytes = 100;
        artifacts.artifacts["out.tif"] = present;
        sicnu::verify::ArtifactInfo absent;
        absent.exists = false;
        artifacts.artifacts["ghost.tif"] = absent;
        const VerificationContext context{ &artifacts, nullptr, nullptr, nullptr, nullptr };

        const auto exists = [ & ]( const std::string &path, bool withMinBytes = false, int minBytes = 0 ) {
            VerificationCheckSpec check = makeCheck( "ex", "artifact.exists" );
            check.params["path"] = path;
            if ( withMinBytes )
                check.params["minBytes"] = minBytes;
            return evaluateCheck( check, context );
        };

        REQUIRE( exists( "out.tif" ).status == VerificationStatus::Pass );
        REQUIRE( exists( "out.tif", true, 100 ).status == VerificationStatus::Pass );
        REQUIRE( exists( "out.tif", true, 101 ).status == VerificationStatus::Fail );
        REQUIRE( exists( "out.tif", true, 101 ).code == kCodeArtifactTooSmall );
        REQUIRE( exists( "ghost.tif" ).status == VerificationStatus::Fail );
        REQUIRE( exists( "ghost.tif" ).code == kCodeArtifactMissing );
        REQUIRE( exists( "locked.tif" ).status == VerificationStatus::Indeterminate );
        REQUIRE( exists( "locked.tif" ).code == kCodeArtifactUnreadable );

        // And the report rolls those verdicts up through the same lattice.
        const VerificationReport report = evaluate( validSpec( "spec.observed" ), context );
        REQUIRE( report.overall == VerificationStatus::Pass );
    }

    SECTION( "an invalid spec is one synthetic spec.valid Fail" )
    {
        VerificationSpec spec;
        spec.specId = "spec.bad";
        spec.scope = "node";
        spec.checks.push_back( makeCheck( "v", "metric.range" ) ); // vacuous
        REQUIRE_FALSE( validateSpec( spec ).empty() );

        const VerificationReport report = evaluate( spec, VerificationContext{} );
        REQUIRE( report.checks.size() == 1 );
        REQUIRE( report.checks.front().checkId == "spec.valid" );
        REQUIRE( report.checks.front().status == VerificationStatus::Fail );
        REQUIRE( report.checks.front().code == kCodeInvalidSpec );
        REQUIRE( report.overall == VerificationStatus::Fail );
    }

    SECTION( "an unsealable spec (non-finite in-memory value) is refused by the engine" )
    {
        VerificationSpec spec;
        spec.specId = "spec.nan";
        spec.scope = "node";
        VerificationCheckSpec check = makeCheck( "st", "state.invariant" );
        Json::Value expectations( Json::arrayValue );
        Json::Value e( Json::objectValue );
        e["key"] = "k";
        e["op"] = "eq";
        e["value"] = std::nan( "" ); // not expressible in JSON text; smuggled in memory
        expectations.append( e );
        check.params["expectations"] = expectations;
        spec.checks.push_back( check );
        REQUIRE( validateSpec( spec ).empty() ); // the seal gate is the honest refusal

        const VerificationReport report = evaluate( spec, VerificationContext{} );
        REQUIRE( report.checks.size() == 1 );
        REQUIRE( report.checks.front().checkId == "spec.valid" );
        REQUIRE( report.checks.front().status == VerificationStatus::Fail );
        REQUIRE( report.checks.front().code == kCodeInvalidSpec );
    }

    SECTION( "an empty spec refuses rather than judging nothing" )
    {
        const VerificationReport report = evaluate( VerificationSpec{}, VerificationContext{} );
        REQUIRE( report.checks.size() == 1 );
        REQUIRE( report.checks.front().status == VerificationStatus::Fail );
        REQUIRE( report.overall == VerificationStatus::Fail );
    }
}

// ---------------------------------------------------------------------------
// 3. Pack composition
// ---------------------------------------------------------------------------

TEST_CASE( "verify core: pack rejection and composition are unchanged through the forwarding layer",
           "[verify][unification][packs]" )
{
    using namespace sicnu::verify;

    VerifierPack first;
    first.packId = "pack.first";
    first.specs.push_back( validSpec( "spec.a" ) );
    VerifierPack second;
    second.packId = "pack.second";
    second.specs.push_back( validSpec( "spec.a" ) ); // same specId as `first`
    VerifierPack third;
    third.packId = "pack.third";
    third.specs.push_back( validSpec( "spec.b" ) );

    REQUIRE( validatePack( first ).empty() );

    SECTION( "a duplicate specId inside one pack is a structural violation" )
    {
        VerifierPack duplicated = first;
        duplicated.specs.push_back( validSpec( "spec.a" ) );
        REQUIRE_FALSE( validatePack( duplicated ).empty() );
    }

    SECTION( "composePacks refuses a specId conflict and never picks a winner" )
    {
        VerifierPack composed;
        std::string error;
        REQUIRE_FALSE( composePacks( "pack.composed", { first, second }, composed, error ) );
        REQUIRE_FALSE( error.empty() );
        REQUIRE_FALSE( composePacks( "pack.composed", { third, third }, composed, error ) );
        REQUIRE_FALSE( composePacks( "pack.composed", {}, composed, error ) );
        REQUIRE_FALSE( composePacks( "", { third }, composed, error ) );
    }

    SECTION( "a clean merge is order-independent and digest-stable" )
    {
        VerifierPack composed;
        VerifierPack reversed;
        std::string error;
        REQUIRE( composePacks( "pack.composed", { first, third }, composed, error ) );
        REQUIRE( composePacks( "pack.composed", { third, first }, reversed, error ) );
        REQUIRE( composed.specs.size() == 2 );
        REQUIRE( composed.specs.front().specId == "spec.a" ); // ordered by specId
        REQUIRE( packDigest( composed ) == packDigest( reversed ) );
        REQUIRE( isLowercaseHex( packDigest( composed ), 64 ) );
    }

    SECTION( "the pack digest survives a strict serde round-trip" )
    {
        VerifierPack parsed;
        std::string error;
        REQUIRE( packFromJson( packToJson( first ), parsed, error ) );
        REQUIRE( parsed.specs.size() == 1 );
        REQUIRE( packDigest( parsed ) == packDigest( first ) );
    }
}

// ---------------------------------------------------------------------------
// 4. Digest seams
// ---------------------------------------------------------------------------

TEST_CASE( "verify core: both digest seams ride the single digest",
           "[verify][unification][digest]" )
{
    constexpr const char *kAbc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    REQUIRE( sicnu::verify::sha256Hex( "abc" ) == kAbc );
    REQUIRE( sicnu::verification::digestSha256Hex( "abc" ) == kAbc );

    // Canonical digests are member-order insensitive and refuse the
    // un-canonicalizable instead of hashing something that could drift.
    Json::Value a( Json::objectValue );
    a["b"] = 2;
    a["a"] = 1;
    Json::Value b( Json::objectValue );
    b["a"] = 1;
    b["b"] = 2;
    std::string error;
    const std::string da = sicnu::verification::canonicalDigestSha256( a, error );
    REQUIRE( error.empty() );
    REQUIRE( da == sicnu::verification::canonicalDigestSha256( b, error ) );
    REQUIRE( isLowercaseHex( da, 64 ) );

    Json::Value nonFinite( Json::objectValue );
    nonFinite["v"] = std::nan( "" );
    const std::string refused = sicnu::verification::canonicalDigestSha256( nonFinite, error );
    REQUIRE( refused.empty() ); // an empty digest is never a valid identity
    REQUIRE_FALSE( error.empty() );
}
