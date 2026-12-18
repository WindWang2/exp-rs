// tests/test_verification_wave4_lattice.cpp
//
// Regression corpus for #2319 (shared result lattice). The header
// src/verification/result_lattice.h is the ONE verdict algebra; every
// system connected in this track keeps its wire spelling but must roll up
// through the lattice with the same three answers:
//   empty evidence -> Indeterminate, failure dominates, unknown -> Indeterminate.
// One TEST_CASE per connected seam plus the vacuous-grading refusal at the
// lab kernel boundary.

#include <catch2/catch_test_macros.hpp>

#include "agent/lab_grader_kernels.h"
#include "agent_loop/session_seams.h"
#include "geospatial/raster/raster_reader.h"
#include "verification/result_lattice.h"
#include "verification/status_lattice.h"

#include <QString>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

using sicnu::verification::LatticeVerdict;
using sicnu::verification::latticeCombine;
using sicnu::verification::latticeFromCheck;

namespace
{

LatticeVerdict toLattice( sicnu::verification::CheckStatus status )
{
    switch ( status )
    {
        case sicnu::verification::CheckStatus::Pass:
            return LatticeVerdict::Pass;
        case sicnu::verification::CheckStatus::Fail:
            return LatticeVerdict::Fail;
        case sicnu::verification::CheckStatus::Indeterminate:
            return LatticeVerdict::Indeterminate;
    }
    return LatticeVerdict::Indeterminate;
}

} // namespace

TEST_CASE( "latticeCombine: empty evidence is Indeterminate, never a pass [#2319]",
           "[wave4-lattice][verification]" )
{
    const std::vector<LatticeVerdict> empty;
    REQUIRE( latticeCombine( empty.begin(), empty.end() ) == LatticeVerdict::Indeterminate );
}

TEST_CASE( "latticeCombine: failure dominates any mixture [#2319]",
           "[wave4-lattice][verification]" )
{
    REQUIRE( latticeCombine( { LatticeVerdict::Pass, LatticeVerdict::Fail } )
             == LatticeVerdict::Fail );
    REQUIRE( latticeCombine( { LatticeVerdict::Fail, LatticeVerdict::Indeterminate } )
             == LatticeVerdict::Fail );
    REQUIRE( latticeCombine( { LatticeVerdict::Pass, LatticeVerdict::Indeterminate,
                               LatticeVerdict::Fail } )
             == LatticeVerdict::Fail );
}

TEST_CASE( "latticeCombine: partial evidence downgrades a would-be pass [#2319]",
           "[wave4-lattice][verification]" )
{
    REQUIRE( latticeCombine( { LatticeVerdict::Pass, LatticeVerdict::Indeterminate } )
             == LatticeVerdict::Indeterminate );
    REQUIRE( latticeCombine( { LatticeVerdict::Pass } ) == LatticeVerdict::Pass );
}

TEST_CASE( "latticeFromCheck: info-severity failure is Indeterminate, error severity is Fail",
           "[wave4-lattice][verification]" )
{
    REQUIRE( latticeFromCheck( true, false ) == LatticeVerdict::Pass );
    REQUIRE( latticeFromCheck( false, true ) == LatticeVerdict::Fail );
    REQUIRE( latticeFromCheck( false, false ) == LatticeVerdict::Indeterminate );
}

TEST_CASE( "status_lattice combineAll rolls up through the shared lattice (same algebra, one copy)",
           "[wave4-lattice][verification]" )
{
    // The RS14-10 private copy of the algebra now delegates to
    // result_lattice.h; pin the equivalence at every combination of the
    // three statuses so the delegation cannot drift.
    const sicnu::verification::CheckStatus all[] = {
        sicnu::verification::CheckStatus::Pass,
        sicnu::verification::CheckStatus::Fail,
        sicnu::verification::CheckStatus::Indeterminate,
    };
    for ( const auto a : all )
        for ( const auto b : all )
            for ( const auto c : all )
            {
                const sicnu::verification::CheckStatus combined =
                    sicnu::verification::combineAll( { a, b, c } );
                const LatticeVerdict viaLattice = latticeCombine(
                    { toLattice( a ), toLattice( b ), toLattice( c ) } );
                REQUIRE( toLattice( combined ) == viaLattice );
            }
    // The empty-aggregate rule both systems share: no evidence is never a pass.
    REQUIRE( sicnu::verification::combineAll( {} )
             == sicnu::verification::CheckStatus::Indeterminate );
}

TEST_CASE( "status_lattice rollUp: strict policy promotes only blamable indeterminates",
           "[wave4-lattice][verification]" )
{
    using sicnu::verification::CheckStatus;
    using sicnu::verification::IndeterminatePolicy;
    const std::vector<std::pair<std::string, CheckStatus>> labelled = {
        { "a", CheckStatus::Pass },
        { "b", CheckStatus::Indeterminate },
    };
    const auto strict = sicnu::verification::rollUp( labelled, IndeterminatePolicy::Fail );
    REQUIRE( strict.status == CheckStatus::Fail );
    REQUIRE( strict.promoted == std::vector<std::string>{ "b" } );

    // Empty input has nobody to blame: it stays Indeterminate even under the
    // strict policy — inventing a failure would be the mirror fail-open.
    const auto empty = sicnu::verification::rollUp( {}, IndeterminatePolicy::Fail );
    REQUIRE( empty.status == CheckStatus::Indeterminate );
    REQUIRE( empty.promoted.empty() );
}

TEST_CASE( "agent_loop VerificationReport::aggregate: empty list is INDETERMINATE [#2319]",
           "[wave4-lattice][agent-loop]" )
{
    REQUIRE( sicnu::agent_loop::VerificationReport::aggregate( {} )
             == sicnu::agent_loop::kVerificationIndeterminate );
}

TEST_CASE( "agent_loop VerificationReport::aggregate: unknown verdict fails closed to INDETERMINATE",
           "[wave4-lattice][agent-loop]" )
{
    using sicnu::agent_loop::ArtifactVerificationReport;
    using sicnu::agent_loop::VerificationReport;
    ArtifactVerificationReport garbage;
    garbage.verdict = "pass"; // wrong case — outside the closed vocabulary
    REQUIRE( VerificationReport::aggregate( { garbage } )
             == sicnu::agent_loop::kVerificationIndeterminate );

    // One unknown verdict must poison a mixture that would otherwise pass.
    ArtifactVerificationReport good;
    good.verdict = "PASS";
    REQUIRE( VerificationReport::aggregate( { good, garbage } )
             == sicnu::agent_loop::kVerificationIndeterminate );
}

TEST_CASE( "agent_loop VerificationReport::aggregate: FAIL dominates warnings [#2319]",
           "[wave4-lattice][agent-loop]" )
{
    using sicnu::agent_loop::ArtifactVerificationReport;
    using sicnu::agent_loop::VerificationReport;
    ArtifactVerificationReport warned;
    warned.verdict = "PASS_WITH_WARNINGS";
    ArtifactVerificationReport failed;
    failed.verdict = "FAIL";
    REQUIRE( VerificationReport::aggregate( { warned, failed } ) == "FAIL" );
    REQUIRE( VerificationReport::aggregate( { warned } ) == "PASS_WITH_WARNINGS" );
    ArtifactVerificationReport good;
    good.verdict = "PASS";
    REQUIRE( VerificationReport::aggregate( { good, warned } ) == "PASS_WITH_WARNINGS" );
    REQUIRE( VerificationReport::aggregate( { good } ) == "PASS" );
}

TEST_CASE( "lab kernel walks: empty assertion list is a typed refusal, not a vacuous grade [#2319]",
           "[wave4-lattice][agent]" )
{
    // Zero declared assertions grades nothing; returning success here would
    // be the vacuous-acceptance shape #2319 forbids for every scoring kernel.
    sicnu::geo::RasterReader reader;
    std::map<QString, sicnu::agent::LabKernelOutcome> outcomes;
    bool usageClass = false;
    QString error;
    CHECK_FALSE( sicnu::agent::runLabKernelWalks( reader, {}, QString(), 0, outcomes,
                                                  &usageClass, &error ) );
    CHECK( usageClass );
    CHECK( error.contains( QStringLiteral( "zero grading assertions" ) ) );
    CHECK( outcomes.empty() );
}

TEST_CASE( "lab file checks: empty assertion list is a typed refusal [#2319]",
           "[wave4-lattice][agent]" )
{
    std::map<QString, sicnu::agent::LabKernelOutcome> outcomes;
    QString usageError;
    CHECK_FALSE( sicnu::agent::runLabFileChecks( QStringLiteral( "artifact.json" ), {},
                                                 QString(), outcomes, &usageError ) );
    CHECK( usageError.contains( QStringLiteral( "zero grading assertions" ) ) );
    CHECK( outcomes.empty() );
}
