// src/verify/verify_status.cpp — status lattice (fail-closed aggregation)
#include "verify_status.h"

#include "verification/result_lattice.h"

namespace sicnu::verify
{

const char *statusToWire( VerificationStatus status )
{
    switch ( status )
    {
    case VerificationStatus::Pass:
        return "pass";
    case VerificationStatus::Fail:
        return "fail";
    case VerificationStatus::Indeterminate:
        return "indeterminate";
    }
    return "indeterminate";
}

const char *statusToString( VerificationStatus status )
{
    switch ( status )
    {
    case VerificationStatus::Pass:
        return "Pass";
    case VerificationStatus::Fail:
        return "Fail";
    case VerificationStatus::Indeterminate:
        return "Indeterminate";
    }
    return "Indeterminate";
}

VerificationStatus aggregateStatus( const std::vector<VerificationStatus> &statuses )
{
    // Algebra delegated to the shared result lattice (#2319): fail dominates,
    // otherwise indeterminate dominates, an EMPTY input is indeterminate —
    // "nothing verified" must never aggregate to pass. VerificationStatus is
    // this module's wire-stable spelling of the same three states; the enum
    // stays because reports persist it, the AGGREGATION is what converges.
    std::vector<verification::LatticeVerdict> latticeInputs;
    latticeInputs.reserve( statuses.size() );
    for ( const VerificationStatus status : statuses )
    {
        switch ( status )
        {
        case VerificationStatus::Pass:
            latticeInputs.push_back( verification::LatticeVerdict::Pass );
            break;
        case VerificationStatus::Fail:
            latticeInputs.push_back( verification::LatticeVerdict::Fail );
            break;
        case VerificationStatus::Indeterminate:
            latticeInputs.push_back( verification::LatticeVerdict::Indeterminate );
            break;
        }
    }
    switch ( verification::latticeCombine( latticeInputs.begin(), latticeInputs.end() ) )
    {
    case verification::LatticeVerdict::Fail:
        return VerificationStatus::Fail;
    case verification::LatticeVerdict::Indeterminate:
        return VerificationStatus::Indeterminate;
    case verification::LatticeVerdict::Pass:
        return VerificationStatus::Pass;
    }
    return VerificationStatus::Indeterminate;
}

} // namespace sicnu::verify
