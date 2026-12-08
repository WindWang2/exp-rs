// tests/test_agent_swarm_w4_07.cpp
//
// Regression corpus for code-review cluster W4-07 (module: agent/autonomy).
// One TEST_CASE per fixed finding; each case fails on the pre-fix code.
//
// Pure value-object suite like the other autonomy tests: no Qt, no QGIS,
// no network (model test: test_autonomy_audit, Catch2WithMain +
// Sicnu::autonomy only).

#include <catch2/catch_test_macros.hpp>

#include "agent/autonomy/autonomy_audit.h"
#include "agent/autonomy/autonomy_capability.h"
#include "agent/autonomy/autonomy_decision.h"
#include "agent/autonomy/autonomy_policy.h"

#include <string>

using namespace sicnu::agent::autonomy;

namespace {

AutonomyPolicy w407PracticePolicy( const std::string &level )
{
    const AutonomyPolicyParseResult parsed = parseAutonomyPolicyJson(
        std::string( R"({"schema":"sicnu.autonomy-policy/1","level":")" ) + level +
        R"(","mode":"practice"})" );
    REQUIRE( parsed.ok );
    return parsed.policy;
}

AutonomyRequest w407LabRequest( const std::string &role, const std::string &capability )
{
    AutonomyRequest request;
    request.domain = "lab";
    request.role = role;
    request.capability = capability;
    return request;
}

} // namespace

TEST_CASE( "audit: toJson discloses eviction as an explicit fact [F-S-agent-autonomy-01-04]",
           "[autonomy][audit][w4-07]" )
{
    AutonomyAuditLog &log = AutonomyAuditLog::instance();
    log.clear();

    const AutonomyPolicy policy = w407PracticePolicy( "L3" );
    const AutonomyRequest request =
        w407LabRequest( "student", assistance_capabilities::kConceptHint );
    const AutonomyDecision decision = decideAutonomy( policy, request );

    // Below the cap nothing is truncated: evicted is a present, explicit zero.
    log.record( request, policy, decision );
    const Json::Value untruncated = log.toJson();
    REQUIRE( untruncated.isMember( "evicted" ) );
    REQUIRE( untruncated.isMember( "oldest_sequence" ) );
    CHECK( untruncated["evicted"].asUInt64() == 0 );
    CHECK( untruncated["oldest_sequence"].asUInt64() == 1 );
    log.clear();

    // Past the cap the document itself says how much history was dropped and
    // where the retained tail starts — an auditor no longer infers truncation
    // from knowing kMaxRecords.
    const int total = static_cast<int>( AutonomyAuditLog::kMaxRecords ) + 5;
    for ( int index = 0; index < total; ++index )
        log.record( request, policy, decision );
    const Json::Value truncated = log.toJson();
    CHECK( truncated["count"].asUInt64() == AutonomyAuditLog::kMaxRecords );
    CHECK( truncated["evicted"].asUInt64() == 5 );
    CHECK( truncated["oldest_sequence"].asUInt64() == 6 );
    log.clear();

    // An empty log reports oldest_sequence 0 (sequences start at 1).
    const Json::Value empty = log.toJson();
    CHECK( empty["evicted"].asUInt64() == 0 );
    CHECK( empty["oldest_sequence"].asUInt64() == 0 );
}

TEST_CASE( "decision: a malformed override decision fails closed [F-S-agent-autonomy-01-02]",
           "[autonomy][decision][w4-07]" )
{
    // Programmatic policies bypass the JSON parser's closed vocabulary, so
    // the engine itself must fail closed on anything but exactly
    // allow/deny — and must not let a deny carry an unknown or
    // contradictory reason into the audit trail.
    const auto policyWithOverride = []( const std::string &decisionText,
                                        const std::string &reasonCode ) {
        AutonomyPolicy policy;
        policy.hasLevel = true;
        policy.level = AutonomyLevel::L5;
        policy.mode = autonomy_modes::kInstructor;
        policy.overrides.emplace_back( assistance_capabilities::kConceptHint,
                                       AutonomyCapabilityOverride{ decisionText, reasonCode, 0 } );
        return policy;
    };
    const AutonomyRequest request =
        w407LabRequest( "teacher", assistance_capabilities::kConceptHint );

    // At L5/instructor the level matrix alone would ALLOW concept_hint, so
    // each deny below can only come from the override path.
    for ( const std::string &malformed : { std::string( "DENY" ), std::string( "alow" ),
                                           std::string( "deny " ), std::string( "maybe" ) } )
    {
        const AutonomyDecision decision =
            decideAutonomy( policyWithOverride( malformed, "" ), request );
        INFO( "override decision spelling: '" << malformed << "'" );
        CHECK( decision.kind == AutonomyDecisionKind::Deny );
        CHECK( decision.reasonCode == autonomy_reason_codes::kOverrideDenied );
    }

    // A deny carrying the contradictory allow-flavoured — or an unknown —
    // reason is reported with the typed deny code instead.
    for ( const std::string &badReason : { std::string( autonomy_reason_codes::kAllowed ),
                                           std::string( "AUTONOMY_BOGUS" ) } )
    {
        const AutonomyDecision decision =
            decideAutonomy( policyWithOverride( "deny", badReason ), request );
        INFO( "override reason: '" << badReason << "'" );
        CHECK( decision.kind == AutonomyDecisionKind::Deny );
        CHECK( decision.reasonCode == autonomy_reason_codes::kOverrideDenied );
    }

    // Legitimate overrides are untouched: a known deny reason passes through
    // verbatim and a well-formed allow still allows.
    const AutonomyDecision typed =
        decideAutonomy( policyWithOverride( "deny", autonomy_reason_codes::kCourseCap ), request );
    CHECK( typed.kind == AutonomyDecisionKind::Deny );
    CHECK( typed.reasonCode == autonomy_reason_codes::kCourseCap );
    const AutonomyDecision allowed =
        decideAutonomy( policyWithOverride( "allow", "" ), request );
    CHECK( allowed.kind == AutonomyDecisionKind::Allow );
    CHECK( allowed.reasonCode == autonomy_reason_codes::kAllowed );
}
