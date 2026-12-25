// tests/test_agent_ops_ocr_p1_2760.cpp
//
// OCR P1 #2760 — the ops session channel must not let a model-reachable wire
// domain (or an omitted one) re-scope the autonomy gate, and an installed
// course policy must bind the channel exactly like it binds the harness
// execution gate. The channel has no teacher credential, so its callers are
// uncredentialed; a teaching deployment enforces its execution limits through
// the AutonomyPolicyHolder's course layer.

#include <catch2/catch_test_macros.hpp>

#include "agent_loop/fake_seams.h"
#include "agent_loop/scientific_agent_session.h"
#include "agent_ops/operations_coordinator.h"
#include "agent/autonomy/autonomy_holder.h"
#include "agent/autonomy/autonomy_level.h"
#include "agent/autonomy/autonomy_policy.h"

#include <string>

using namespace sicnu::agent_ops;
using namespace sicnu::agent_loop;

namespace
{

ScientificAgentSession::Dependencies makeDeps( FakeSeams &seams )
{
    return { &seams.dataProvider(), &seams.planner(), &seams.preflight(), &seams.executor(),
             &seams.verifier(), &seams.diagnoser() };
}

SessionRunRequest ndviRequest()
{
    SessionRunRequest r;
    r.goal = "compute NDVI for the scene";
    r.intent = "ndvi";
    return r;
}

/// RAII course-policy install: every case leaves the process holder back at
/// the research default so sibling cases and binaries stay independent.
struct ScopedCoursePolicy
{
    explicit ScopedCoursePolicy( const std::string &json )
    {
        REQUIRE( sicnu::agent::autonomy::AutonomyPolicyHolder::instance().installCoursePolicyJson( json ) );
    }
    ~ScopedCoursePolicy()
    {
        sicnu::agent::autonomy::AutonomyPolicyHolder::instance().installCoursePolicy(
            sicnu::agent::autonomy::AutonomyPolicyHolder::researchDefaultPolicy() );
    }
};

OperationsCoordinator::Dependencies defaultDeps()
{
    // Production assembly never sets autonomyPolicy — the field keeps its
    // frozen researchDefaultPolicy() initializer. That is exactly the shape
    // the issue names as the bypass.
    OperationsCoordinator::Dependencies deps;
    static FakeScenario scenario;
    static FakeSeams seams( scenario );
    deps.seams = makeDeps( seams );
    return deps;
}

bool autonomyRefusal( const OpsRunResult &out )
{
    return !out.ok && out.error.find( "AUTONOMY" ) != std::string::npos;
}

} // namespace

TEST_CASE( "an installed restrictive course policy binds the ops session gate whatever the wire domain claims (#2760)",
           "[ocr_p1_2760]" )
{
    ScopedCoursePolicy course{ R"({"schema":"sicnu.autonomy-policy/1","level":"L0","mode":"exam"})" };
    OperationsCoordinator coord( defaultDeps() );

    // The exact bypass the issue describes: a lab student claiming (or just
    // omitting, which the driver defaults to) a research domain must NOT
    // pass the autonomy gate.
    for ( const char *wireDomain : { "research", "lab", "" } )
    {
        OpsRunRequest req;
        req.session = ndviRequest();
        req.domain = wireDomain;
        const auto out = coord.run( req );
        INFO( "wire domain = " << wireDomain );
        REQUIRE( autonomyRefusal( out ) );
    }
}

TEST_CASE( "the ops launch gate stays behavior-compatible for research hosts (#2760)",
           "[ocr_p1_2760]" )
{
    // No restrictive policy installed: the holder resolves to the research
    // default, so a research-domain session still launches (the pre-autonomy
    // flow contract).
    OperationsCoordinator coord( defaultDeps() );

    OpsRunRequest req;
    req.session = ndviRequest();
    req.domain = "research";
    const auto out = coord.run( req );
    REQUIRE( !autonomyRefusal( out ) );
}

TEST_CASE( "an explicitly injected Dependencies policy stays authoritative on the ops gate (#2760)",
           "[ocr_p1_2760]" )
{
    // Host seam set explicitly (the existing test contract): it outranks the
    // holder — here the holder carries the permissive research default while
    // the injection is restrictive, and the restrictive one must decide.
    OperationsCoordinator::Dependencies deps;
    static FakeScenario scenario;
    static FakeSeams seams( scenario );
    deps.seams = makeDeps( seams );

    sicnu::agent::autonomy::AutonomyPolicy restrictive =
        sicnu::agent::autonomy::AutonomyPolicyHolder::researchDefaultPolicy();
    restrictive.hasLevel = true;
    restrictive.level = sicnu::agent::autonomy::AutonomyLevel::L0;
    restrictive.mode = sicnu::agent::autonomy::autonomy_modes::kExam;
    deps.autonomyPolicy = restrictive;

    OperationsCoordinator coord( deps );
    OpsRunRequest req;
    req.session = ndviRequest();
    req.domain = "research";
    const auto out = coord.run( req );
    REQUIRE( autonomyRefusal( out ) );
}
