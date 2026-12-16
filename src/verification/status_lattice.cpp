// status_lattice.cpp — see status_lattice.h for the rules this encodes.
//
// Each rule below is covered by tests/test_verifier_core_14.cpp, including one
// mutation per rule (see .planning/RS14-10-unified-verifier/progress.md) so the
// gates are proven to be able to fail.

#include "verification/status_lattice.h"

// #2319: the verdict algebra lives in result_lattice.h. This module keeps
// its wire spelling ("pass"/"fail"/"indeterminate") and its nouns, and maps
// through the shared lattice instead of carrying a private copy of the rules.
#include "verification/result_lattice.h"

#include <algorithm>

namespace sicnu::verification
{

namespace {

LatticeVerdict toLatticeVerdict( CheckStatus status )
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

CheckStatus fromLatticeVerdict( LatticeVerdict verdict )
{
    switch ( verdict )
    {
        case LatticeVerdict::Pass:
            return CheckStatus::Pass;
        case LatticeVerdict::Fail:
            return CheckStatus::Fail;
        case LatticeVerdict::Indeterminate:
            return CheckStatus::Indeterminate;
    }
    return CheckStatus::Indeterminate;
}

} // namespace

int statusSeverity( CheckStatus status )
{
    switch ( status )
    {
        case CheckStatus::Pass:
            return 0;
        case CheckStatus::Indeterminate:
            return 1;
        case CheckStatus::Fail:
            return 2;
    }
    // Unreachable, but MSVC /W4 must not see a missing return.
    return 2;
}

const char *statusToWire( CheckStatus status )
{
    switch ( status )
    {
        case CheckStatus::Pass:
            return "pass";
        case CheckStatus::Fail:
            return "fail";
        case CheckStatus::Indeterminate:
            return "indeterminate";
    }
    return "indeterminate";
}

bool statusFromWire( const std::string &wire, CheckStatus &out )
{
    if ( wire == "pass" )
    {
        out = CheckStatus::Pass;
        return true;
    }
    if ( wire == "fail" )
    {
        out = CheckStatus::Fail;
        return true;
    }
    if ( wire == "indeterminate" )
    {
        out = CheckStatus::Indeterminate;
        return true;
    }
    return false;
}

CheckStatus combineStatus( CheckStatus left, CheckStatus right )
{
    return fromLatticeVerdict(
        latticeCombine( { toLatticeVerdict( left ), toLatticeVerdict( right ) } ) );
}

CheckStatus combineAll( const std::vector<CheckStatus> &statuses )
{
    // Empty is the important case: no evidence, therefore Indeterminate. The
    // shared lattice owns that rule now (result_lattice.h, #2319): this
    // roll-up maps into it and back — Fail still dominates, a lone Pass is
    // never swallowed, and an empty vector is Indeterminate.
    std::vector<LatticeVerdict> latticeInputs;
    latticeInputs.reserve( statuses.size() );
    for ( CheckStatus status : statuses )
        latticeInputs.push_back( toLatticeVerdict( status ) );
    return fromLatticeVerdict(
        latticeCombine( latticeInputs.begin(), latticeInputs.end() ) );
}

RollupResult rollUp( const std::vector<std::pair<std::string, CheckStatus>> &labelled,
                     IndeterminatePolicy policy )
{
    RollupResult result;
    if ( labelled.empty() )
    {
        result.status = CheckStatus::Indeterminate;
        return result;
    }

    CheckStatus accumulated = labelled.front().second;
    for ( std::size_t i = 1; i < labelled.size(); ++i )
    {
        accumulated = combineStatus( accumulated, labelled[ i ].second );
    }

    if ( policy == IndeterminatePolicy::Fail && accumulated == CheckStatus::Indeterminate )
    {
        for ( const auto &entry : labelled )
        {
            if ( entry.second == CheckStatus::Indeterminate )
            {
                result.promoted.push_back( entry.first );
            }
        }
        std::sort( result.promoted.begin(), result.promoted.end() );
        // Only promote when there is actually someone to promote. An empty
        // input has NO indeterminate check to blame, so it stays
        // Indeterminate: inventing a failure here would be the same category
        // of dishonesty as inventing a pass.
        if ( !result.promoted.empty() )
        {
            result.status = CheckStatus::Fail;
            return result;
        }
    }

    result.status = accumulated;
    return result;
}

} // namespace sicnu::verification
