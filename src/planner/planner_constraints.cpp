// src/planner/planner_constraints.cpp
#include "planner/planner_constraints.h"

#include <algorithm>

namespace sicnu::planner {

bool isOperatorForbidden( const PlanningContext &context, const std::string &operatorId )
{
    return std::find( context.constraints.forbiddenOperators.begin(),
                      context.constraints.forbiddenOperators.end(),
                      operatorId )
           != context.constraints.forbiddenOperators.end();
}

bool satisfiesDeterminismRequirement( const PlanningContext &context,
                                      const PlannerCapability &capability )
{
    return !context.constraints.requiredDeterminism || capability.deterministic;
}

bool satisfiesFamilyAllowlist( const PlanningContext &context, const std::string &family )
{
    return context.constraints.allowedFamilies.empty()
           || std::find( context.constraints.allowedFamilies.begin(),
                         context.constraints.allowedFamilies.end(), family )
                  != context.constraints.allowedFamilies.end();
}

bool isLawfulCandidate( const PlanningContext &context, const PlannerCapability &capability )
{
    return !isOperatorForbidden( context, capability.operatorId )
           && satisfiesDeterminismRequirement( context, capability )
           && satisfiesFamilyAllowlist( context, capability.family );
}

namespace {

/// The THREE budget verdicts, evaluated once — applyResourceBudget and
/// budgetExceeded used to restate the same three predicates in parallel
/// (twice here, a third time in the proposal validator's own wording), so
/// any budget-semantics fix had to be made in triplicate or the surfaces
/// drifted. One authority now answers; the consumers only decide what to
/// DO with the answer.
struct BudgetVerdict
{
    int maxSteps = 0;
    long long maxRamMb = 0;
    std::string maxCostClass;
    bool stepsExceeded = false;
    bool ramExceeded = false;
    bool costClassExceeded = false;
};

BudgetVerdict evaluateResourceBudget( const PlanningContext &context, const ScientificPlan &plan )
{
    BudgetVerdict verdict;
    verdict.maxSteps = context.resourceBudget.maxSteps > 0
                           ? context.resourceBudget.maxSteps
                           : ( context.constraints.maxSteps > 0 ? context.constraints.maxSteps : 0 );
    verdict.maxRamMb = context.resourceBudget.maxEstimatedRamMb;
    verdict.maxCostClass = context.resourceBudget.maxCostClass;
    verdict.stepsExceeded =
        verdict.maxSteps > 0 && static_cast<int>( plan.steps.size() ) > verdict.maxSteps;
    verdict.ramExceeded =
        verdict.maxRamMb > 0 && plan.cost.totalEstimatedRamMb > verdict.maxRamMb;
    verdict.costClassExceeded =
        !verdict.maxCostClass.empty()
        && costClassRank( plan.cost.aggregateCostClass ) > costClassRank( verdict.maxCostClass );
    return verdict;
}

} // namespace

void applyResourceBudget( const PlanningContext &context, ScientificPlan &plan )
{
    const int stepCount = static_cast<int>( plan.steps.size() );
    const BudgetVerdict budget = evaluateResourceBudget( context, plan );
    const int maxSteps = budget.maxSteps;
    const long long maxRam = budget.maxRamMb;

    if ( budget.stepsExceeded )
    {
        plan.risks.push_back(
            PlanRisk{ "resource_over_budget",
                      "plan needs " + std::to_string( stepCount )
                          + " steps but the budget allows " + std::to_string( maxSteps ),
                      "" } );
        plan.openQuestions.push_back( PlanOpenQuestion{
            "", "decision_required", true,
            "plan exceeds the step budget (" + std::to_string( stepCount ) + " > "
                + std::to_string( maxSteps ) + "); the full plan is shown but must be accepted "
                "explicitly",
            "raise the budget or accept the over-budget plan" } );
    }
    if ( budget.ramExceeded )
    {
        plan.risks.push_back(
            PlanRisk{ "resource_over_budget",
                      "estimated RAM " + std::to_string( plan.cost.totalEstimatedRamMb )
                          + " MB exceeds the budget of " + std::to_string( maxRam ) + " MB",
                      "" } );
        plan.openQuestions.push_back( PlanOpenQuestion{
            "", "decision_required", true,
            "plan exceeds the RAM budget (" + std::to_string( plan.cost.totalEstimatedRamMb )
                + " > " + std::to_string( maxRam ) + " MB); the full plan is shown but must be "
                "accepted explicitly",
            "raise the budget or choose a lighter candidate" } );
    }
    if ( budget.costClassExceeded )
    {
        plan.risks.push_back(
            PlanRisk{ "resource_over_budget",
                      "aggregate cost class " + plan.cost.aggregateCostClass
                          + " exceeds the budget of " + context.resourceBudget.maxCostClass,
                      "" } );
        plan.openQuestions.push_back( PlanOpenQuestion{
            "", "decision_required", true,
            "plan exceeds the cost-class budget (" + plan.cost.aggregateCostClass + " > "
                + context.resourceBudget.maxCostClass + "); the full plan is shown but must be "
                "accepted explicitly",
            "raise the budget or choose a cheaper candidate" } );
    }
    // A plan that only gained non-blocking questions keeps feasible_with_gaps;
    // blocking budget questions must not sit under a bare "feasible".
    if ( plan.verdict == "feasible" )
    {
        const bool blocking =
            std::any_of( plan.openQuestions.begin(), plan.openQuestions.end(),
                         []( const PlanOpenQuestion &q ) { return q.blocking; } );
        if ( blocking )
            plan.verdict = "feasible_with_gaps";
    }
}

bool budgetExceeded( const PlanningContext &context, const ScientificPlan &plan )
{
    const BudgetVerdict budget = evaluateResourceBudget( context, plan );
    return budget.stepsExceeded || budget.ramExceeded || budget.costClassExceeded;
}

} // namespace sicnu::planner
