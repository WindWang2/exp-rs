// test_grader_wave5_alternatives.cpp — SP-04-F01 (#2313) regression, wave-5.
//
// judgeStage unions a criterion's acceptedAlternatives into its any-of
// match; the sequencing-prereq and requiredStages probes (which ask the
// same "was this stage satisfied?" question) must see the same evidence
// set, or one bundle reads Earned to the criterion while the probes read
// "no stage evidence" from the same evidence document. Both probes route
// through satisfyingStageEvidence(); these cases pin the union on each.
#include <catch2/catch_test_macros.hpp>

#include "grader/grader_engine.h"
#include "grader/grader_matcher.h"
#include "grader/grader_types.h"

#include <string>
#include <vector>

using namespace sicnu::grader;

namespace
{

GradingRubric alternativesRubric()
{
    GradingRubric rubric;
    rubric.rubricId = "wave5-alternatives";
    rubric.revision = 1;
    rubric.title = "stage lab";
    rubric.totalPoints = 100.0;
    rubric.passingScore = 60.0;
    Dimension dim;
    dim.dimensionId = "process";
    dim.title = "Process";
    dim.weight = 100.0;
    Criterion deploy;
    deploy.criterionId = "proc-deploy";
    deploy.title = "Deploy stage completed";
    deploy.maxPoints = 100.0;
    deploy.kind = CriterionKind::Stage;
    deploy.evidenceKey = "deploy";
    deploy.stage.expectedState = "Completed";
    deploy.stage.acceptedAlternatives = { "ship-note" };
    dim.criteria.push_back( deploy );
    rubric.dimensions.push_back( dim );
    return rubric;
}

void addStage( GradeEvidence &evidence, const std::string &id, const std::string &key,
               const std::string &state, const std::string &recordedAt = std::string() )
{
    GradeEvidenceItem item;
    item.evidenceId = id;
    item.kind = EvidenceKind::Stage;
    item.key = key;
    item.state = state;
    item.recordedAtUtc = recordedAt;
    evidence.items.push_back( item );
}

} // namespace

TEST_CASE( "requiredStages probe honors a criterion's acceptedAlternatives (wave5)",
           "[grader][engine][alternatives][wave5]" )
{
    GradingRubric rubric = alternativesRubric();
    StageRequirement req;
    req.stageKey = "deploy";
    req.expectedState = "Completed";
    rubric.requiredStages.push_back( req );

    GradeEvidence onlyAlternative;
    addStage( onlyAlternative, "ev-ship", "ship-note", "Completed" );

    GradeOutcome outcome = grade( rubric, onlyAlternative );
    REQUIRE( outcome.ok );
    CHECK( outcome.report.dimensions[0].criteria[0].status == OutcomeStatus::Earned );
    REQUIRE( outcome.report.requiredStageOutcomes.size() == 1 );
    CHECK( outcome.report.requiredStageOutcomes[0].satisfied );
    CHECK( outcome.report.requiredStageOutcomes[0].evidenceIds ==
           std::vector<std::string>{ "ev-ship" } );
}

TEST_CASE( "orderedAfter prereq probe honors a criterion's acceptedAlternatives (wave5)",
           "[grader][engine][alternatives][wave5]" )
{
    GradingRubric rubric = alternativesRubric();
    // Two criteria on one dimension: rebalance so the weight invariant
    // (dimension weight == sum of criteria maxPoints) still validates.
    rubric.dimensions[0].criteria[0].maxPoints = 50.0;
    Criterion cleanup;
    cleanup.criterionId = "proc-cleanup";
    cleanup.maxPoints = 50.0;
    cleanup.kind = CriterionKind::Stage;
    cleanup.evidenceKey = "cleanup";
    cleanup.stage.expectedState = "Completed";
    cleanup.stage.orderedAfter = { "deploy" };
    rubric.dimensions[0].criteria.push_back( cleanup );

    GradeEvidence afterShip;
    addStage( afterShip, "ev-ship", "ship-note", "Completed", "2026-01-02T00:00:00Z" );
    addStage( afterShip, "ev-cleanup", "cleanup", "Completed", "2026-01-03T00:00:00Z" );

    GradeOutcome outcome = grade( rubric, afterShip );
    REQUIRE( outcome.ok );
    CHECK( outcome.report.dimensions[0].criteria[0].status == OutcomeStatus::Earned );
    CHECK( outcome.report.dimensions[0].criteria[1].status == OutcomeStatus::Earned );
}

TEST_CASE( "alternative evidence in the wrong state does not satisfy the probes (wave5)",
           "[grader][engine][alternatives][wave5]" )
{
    // Negative bite for the union's state filter: an alternative-key item
    // whose state does not match the declared expectation must leave both
    // the criterion and the requiredStages probe unsatisfied — dropping the
    // filter would make every state count and these checks would go red.
    GradingRubric rubric = alternativesRubric();
    StageRequirement req;
    req.stageKey = "deploy";
    req.expectedState = "Completed";
    rubric.requiredStages.push_back( req );

    GradeEvidence wrongState;
    addStage( wrongState, "ev-ship", "ship-note", "Aborted" );

    GradeOutcome outcome = grade( rubric, wrongState );
    REQUIRE( outcome.ok );
    CHECK( outcome.report.dimensions[0].criteria[0].status != OutcomeStatus::Earned );
    REQUIRE( outcome.report.requiredStageOutcomes.size() == 1 );
    CHECK_FALSE( outcome.report.requiredStageOutcomes[0].satisfied );
}
