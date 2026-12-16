// src/planner/planner_core.cpp — deterministic goal→plan baseline.
#include "planner/planner_core.h"

#include "contracts/scientific_contract.h"
#include "planner/json_util.h"
#include "planner/planner_constraints.h"
#include "planner/planner_rules.h"
#include "planner/sha256_util.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <map>
#include <optional>
#include <set>

namespace sicnu::planner {

namespace {

using ContractsContract = sicnu::contracts::ScientificContract;

std::string lowerCopy( std::string text )
{
    std::transform( text.begin(), text.end(), text.begin(),
                    []( unsigned char c ) { return static_cast<char>( std::tolower( c ) ); } );
    return text;
}

bool vocabularyAllows( const std::vector<std::string> &allowlist, const std::string &value )
{
    return allowlist.empty()
           || std::find( allowlist.begin(), allowlist.end(), value ) != allowlist.end();
}

/// Lowercased alphanumeric words of a goal text; tokens shorter than three
/// characters carry no intent signal and are dropped.
std::set<std::string> intentTokens( const std::string &text )
{
    std::set<std::string> tokens;
    std::string current;
    for ( const char ch : lowerCopy( text ) )
    {
        if ( std::isalnum( static_cast<unsigned char>( ch ) ) )
            current.push_back( ch );
        else if ( !current.empty() )
        {
            if ( current.size() >= 3 )
                tokens.insert( current );
            current.clear();
        }
    }
    if ( current.size() >= 3 )
        tokens.insert( current );
    return tokens;
}

/// Goal-intent hit count: quantity hits weigh double, subject hits single.
/// The operator id is compared in compact form (separators removed), so
/// "land surface temperature" matches rs:land_surface_temperature without
/// inventing synonyms.
int intentWeight( const PlannerCapability &candidate, const std::set<std::string> &quantity,
                  const std::set<std::string> &subject )
{
    std::string compact;
    for ( const char ch : lowerCopy( candidate.operatorId ) )
        if ( std::isalnum( static_cast<unsigned char>( ch ) ) )
            compact.push_back( ch );
    int weight = 0;
    for ( const std::string &token : quantity )
        if ( compact.find( token ) != std::string::npos )
            weight += 2;
    for ( const std::string &token : subject )
        if ( compact.find( token ) != std::string::npos )
            weight += 1;
    return weight;
}

/// Deterministic candidate ranking: cost class asc, then goal-intent hits
/// (quantity over subject), then operator id. Cost stays ahead of intent on
/// purpose: a token hit must not promote a costlier candidate whose inputs
/// need missing bridges over a cheaper clean one — the primary is what the
/// agent layer executes. Within one cost class the goal's quantity/subject
/// now decide between otherwise tied operators, which is where the intent
/// signal is free of feasibility side effects.
void rankCandidates( std::vector<PlannerCapability> &candidates,
                     const std::set<std::string> &quantityTokens,
                     const std::set<std::string> &subjectTokens )
{
    std::stable_sort( candidates.begin(), candidates.end(),
                      [ &quantityTokens, &subjectTokens ]( const PlannerCapability &a,
                                                           const PlannerCapability &b ) {
                          const int ra = costClassRank( a.costClass );
                          const int rb = costClassRank( b.costClass );
                          if ( ra != rb )
                              return ra < rb;
                          const int wa = intentWeight( a, quantityTokens, subjectTokens );
                          const int wb = intentWeight( b, quantityTokens, subjectTokens );
                          if ( wa != wb )
                              return wa > wb;
                          return a.operatorId < b.operatorId;
                      } );
    candidates.erase(
        std::unique( candidates.begin(), candidates.end(),
                     []( const PlannerCapability &a, const PlannerCapability &b ) {
                         return a.operatorId == b.operatorId && a.costClass == b.costClass;
                     } ),
        candidates.end() );
}

/// First contracts-verified capability of @p family, cheapest-operator order.
std::optional<PlannerCapability> firstVerifiableCapability(
    const CapabilityProvider &provider, const PlanningContext &context,
    const std::string &family )
{
    auto entries = provider.capabilitiesForFamily( family );
    const PlannerCapability *best = nullptr;
    for ( const auto &entry : entries )
    {
        if ( entry.family != family || entry.operatorId.empty() )
            continue;
        if ( !isLawfulCandidate( context, entry ) )
            continue; // forbidden operator / determinism / family allowlist
        if ( !isKnownCostClass( entry.costClass ) )
            continue;
        if ( !capabilityAgreesWithContracts( entry ) )
            continue;
        if ( !best
             || std::make_pair( costClassRank( entry.costClass ), entry.operatorId )
                    < std::make_pair( costClassRank( best->costClass ), best->operatorId ) )
            best = &entry;
    }
    if ( !best )
        return std::nullopt;
    return *best;
}

/// Deterministic question list: content-deduped, stable-sorted, typed ids.
void finalizeQuestions( std::vector<PlanOpenQuestion> &questions )
{
    std::vector<PlanOpenQuestion> deduped;
    for ( auto &question : questions )
    {
        bool seen = false;
        for ( const auto &existing : deduped )
        {
            if ( existing.kind == question.kind && existing.detail == question.detail )
            {
                seen = true;
                break;
            }
        }
        if ( !seen )
            deduped.push_back( question );
    }
    std::stable_sort( deduped.begin(), deduped.end(),
                      []( const PlanOpenQuestion &a, const PlanOpenQuestion &b ) {
                          if ( a.kind != b.kind )
                              return a.kind < b.kind;
                          if ( a.blocking != b.blocking )
                              return a.blocking > b.blocking;
                          return a.detail < b.detail;
                      } );
    int n = 1;
    for ( auto &question : deduped )
    {
        char buffer[24];
        std::snprintf( buffer, sizeof( buffer ), "q-%02d", n++ );
        question.questionId = std::string( buffer ) + "-" + question.kind;
    }
    questions = std::move( deduped );
}

struct AssetView
{
    const PlannerAssetFacts *facts = nullptr;
    bool consumable = false; // ready hard fact
};

/// Asset classification + typed asset-gap questions (integration.md §3:
/// only ready assets back hard preconditions; everything else is a question).
std::vector<AssetView> classifyAssets( const PlanningContext &context,
                                       std::vector<PlanOpenQuestion> &questions )
{
    std::vector<AssetView> views;
    for ( const auto &asset : context.assets )
    {
        AssetView view;
        view.facts = &asset;
        view.consumable = asset.kind == "raster" && isHardFactAssetState( asset.state );
        if ( !view.consumable && asset.kind == "raster" )
        {
            const std::string detail =
                "asset \"" + asset.ref + "\" is declared " + asset.state
                + " — it cannot back the plan as a hard fact";
            questions.push_back( PlanOpenQuestion{ "", "insufficient_data", true, detail,
                                                   "resolve the asset state and re-plan" } );
        }
        views.push_back( view );
    }
    return views;
}

/// Bridges one numeric-domain gap via contracts-verified calibration facts.
std::optional<PlannerCapability> findBridge( const CapabilityProvider &provider,
                                             const PlanningContext &context,
                                             const std::string &fromDomain,
                                             const std::string &toDomain,
                                             std::vector<PlanOpenQuestion> &questions )
{
    auto entries = provider.capabilitiesForFamily( "calibration" );
    const PlannerCapability *best = nullptr;
    bool sawAuthorityConflict = false;
    for ( const auto &entry : entries )
    {
        // An empty declared input domain is the seam's "unconstrained" form.
        const bool domainMatch = ( entry.inputDomain.empty() || entry.inputDomain == fromDomain )
                                 && entry.outputDomain == toDomain;
        if ( entry.family != "calibration" || !domainMatch )
            continue;
        if ( !isLawfulCandidate( context, entry ) )
            continue; // forbidden operator / determinism / family allowlist
        if ( !isKnownCostClass( entry.costClass ) )
            continue; // malformed provider fact: excluded, never planned over
        if ( !capabilityAgreesWithContracts( entry ) )
        {
            sawAuthorityConflict = true;
            continue;
        }
        if ( !best
             || std::make_pair( costClassRank( entry.costClass ), entry.operatorId )
                    < std::make_pair( costClassRank( best->costClass ), best->operatorId ) )
            best = &entry;
    }
    if ( sawAuthorityConflict && !best )
    {
        questions.push_back( PlanOpenQuestion{
            "", "ambiguity", false,
            "calibration candidates for " + fromDomain + "→" + toDomain
                + " contradict the contracts registry and were excluded",
            "fix the provider facts; contracts is the authority" } );
    }
    if ( !best )
        return std::nullopt;
    return *best;
}

/// Aggregated-overflow discipline shared by EVERY multi-asset input loop:
/// cap a step's asset inputs at kMaxInputsPerStep and raise a typed blocking
/// question for the remainder — never a silent truncation. @returns the
/// (sorted, capped) refs the step may consume.
std::vector<std::string> boundedAssetRefs( std::vector<std::string> refs,
                                           std::vector<PlanOpenQuestion> &questions,
                                           ScientificPlan &plan )
{
    std::sort( refs.begin(), refs.end() );
    if ( static_cast<int>( refs.size() ) <= PlanLimits::kMaxInputsPerStep )
        return refs;
    questions.push_back( PlanOpenQuestion{
        "", "decision_required", true,
        std::to_string( refs.size() ) + " assets exceed the "
            + std::to_string( PlanLimits::kMaxInputsPerStep )
            + "-input step bound; the step stages the first "
            + std::to_string( PlanLimits::kMaxInputsPerStep ) + " (sorted by ref)",
        "split the goal or mosaic the assets first" } );
    plan.verdict = "feasible_with_gaps";
    refs.resize( PlanLimits::kMaxInputsPerStep );
    return refs;
}

std::string stepIdFor( const std::string &role, int occurrence )
{
    char buffer[16];
    std::snprintf( buffer, sizeof( buffer ), "-%02d", occurrence );
    return "step-" + role + buffer;
}

/// One candidate plan around one analysis capability.
ScientificPlan buildCandidatePlan( const ScientificGoal &goal, const PlanningContext &context,
                                   const CapabilityProvider &provider,
                                   const PlannerCapability &analysis,
                                   const std::vector<AssetView> &assets,
                                   const std::vector<PlanOpenQuestion> &globalQuestions )
{
    ScientificPlan plan;
    plan.goalId = goal.goalId;
    plan.goalKind = goal.kind;
    plan.rulesRevision = kPlannerRulesRevision;
    plan.modeKind = context.mode.kind;
    plan.autonomy = context.mode.autonomy;
    plan.verdict = "feasible";
    std::vector<PlanOpenQuestion> questions = globalQuestions;

    const bool hasConsumable =
        std::any_of( assets.begin(), assets.end(),
                     []( const AssetView &view ) { return view.consumable; } );

    int occurrence = 0;
    std::string lastStepId;
    // swarm-review LT1-1: every calibration bridge is a producer the analysis
    // stage must converge on; bridgedRefs records which assets already flow
    // through a bridge (so the analysis wires them by step output, while the
    // assets that needed no bridge stay direct references).
    std::vector<std::string> calibStepIds;
    std::set<std::string> bridgedRefs;

    if ( !hasConsumable )
    {
        questions.push_back( PlanOpenQuestion{
            "", "insufficient_data", true,
            "no ready raster asset backs this plan"
                + std::string( context.assets.empty()
                                   ? " (the planning context declares no assets)"
                                   : "" ),
            "add a ready asset to the context or resolve the declared ones" } );
        plan.verdict = "feasible_with_gaps";
    }

    // ---- import stage (required when anything is consumable) ------------
    if ( hasConsumable )
    {
        auto importCapability = firstVerifiableCapability( provider, context, "data_import" );
        if ( importCapability )
        {
            PlannerStep importStep;
            importStep.role = "import";
            importStep.family = "data_import";
            importStep.operatorId = importCapability->operatorId;
            importStep.costClass = importCapability->costClass;
            importStep.estimatedRamMb = importCapability->estimatedRamMb;
            importStep.deterministic = importCapability->deterministic;
            importStep.stepId = stepIdFor( "import", ++occurrence );
            std::vector<std::string> importRefs;
            for ( const auto &view : assets )
            {
                if ( view.consumable )
                    importRefs.push_back( view.facts->ref );
            }
            for ( const auto &ref : boundedAssetRefs( std::move( importRefs ), questions, plan ) )
            {
                importStep.inputs.push_back( StepInput{ "", ref, "input" } );
                importStep.preconditions.push_back(
                    StepPrecondition{ "asset_state", ref, "", 0,
                                      "asset ready at plan time" } );
            }
            plan.steps.push_back( importStep );
            lastStepId = importStep.stepId;
        }
        else
        {
            questions.push_back( PlanOpenQuestion{
                "", "decision_required", true,
                "no data_import capability is available; assets cannot be staged lawfully",
                "provide an import capability or pre-imported ready assets" } );
            plan.verdict = "feasible_with_gaps";
        }
    }

    // Per-asset current numeric domain of the consumable assets.
    std::map<std::string, std::string> currentDomain;
    for ( const auto &view : assets )
    {
        if ( view.consumable )
            currentDomain[view.facts->ref] = view.facts->numericDomain;
    }

    // ---- grid alignment gate ---------------------------------------------
    std::set<std::string> crsSet;
    std::set<double> resolutionSet;
    std::vector<std::string> unknownCrsRefs;
    std::vector<std::string> unknownResolutionRefs;
    std::size_t consumableCount = 0;
    for ( const auto &view : assets )
    {
        if ( !view.consumable )
            continue;
        ++consumableCount;
        if ( view.facts->resolutionM < 0 )
            unknownResolutionRefs.push_back( view.facts->ref );
        if ( view.facts->crs.empty() )
        {
            // "" = unknown (planning_context.h). An unknown CRS must not
            // silently join the CRS set: skipping it made an ""+EPSG pair
            // read as "same grid" — a fabricated alignment fact.
            unknownCrsRefs.push_back( view.facts->ref );
            continue;
        }
        crsSet.insert( lowerCopy( view.facts->crs ) );
        if ( view.facts->resolutionM >= 0 )
            resolutionSet.insert( view.facts->resolutionM );
    }
    // A single consumable asset needs no cross-scene alignment, so an
    // unknown CRS on it is not a fabricated-fact hazard: the alignment
    // gate below only becomes meaningful with more than one consumable.
    if ( consumableCount > 1 && !unknownCrsRefs.empty() )
    {
        std::string refsJoined;
        for ( std::size_t i = 0; i < unknownCrsRefs.size() && i < 4; ++i )
            refsJoined += ( i ? ", " : "" ) + unknownCrsRefs[i];
        if ( unknownCrsRefs.size() > 4 )
            refsJoined += ", …";
        questions.push_back( PlanOpenQuestion{
            "", "insufficient_data", true,
            std::to_string( unknownCrsRefs.size() ) + " consumable asset(s) declare no CRS ("
                + refsJoined + "): grid alignment with the other consumable assets cannot be "
                  "verified, so the planner cannot claim a shared grid",
            "declare the CRS for these assets or pre-align them before planning" } );
        plan.verdict = "feasible_with_gaps";
    }
    if ( consumableCount > 1 && !unknownResolutionRefs.empty() )
    {
        std::string refsJoined;
        for ( std::size_t i = 0; i < unknownResolutionRefs.size() && i < 4; ++i )
            refsJoined += ( i ? ", " : "" ) + unknownResolutionRefs[i];
        if ( unknownResolutionRefs.size() > 4 )
            refsJoined += ", …";
        questions.push_back( PlanOpenQuestion{
            "", "insufficient_data", true,
            std::to_string( unknownResolutionRefs.size() ) +
                " consumable asset(s) declare no usable resolution ("
                + refsJoined + "): grid alignment with the other consumable assets cannot be "
                  "verified, so the planner cannot claim a shared grid",
            "declare the ground resolution for these assets or pre-align them before planning" } );
        plan.verdict = "feasible_with_gaps";
    }
    std::string alignmentStepId;
    if ( crsSet.size() > 1 || resolutionSet.size() > 1 )
    {
        auto alignment = firstVerifiableCapability( provider, context, "alignment" );
        if ( alignment )
        {
            PlannerStep alignStep;
            alignStep.role = "preprocess";
            alignStep.family = "alignment";
            alignStep.operatorId = alignment->operatorId;
            alignStep.costClass = alignment->costClass;
            alignStep.estimatedRamMb = alignment->estimatedRamMb;
            alignStep.deterministic = alignment->deterministic;
            alignStep.stepId = stepIdFor( "preprocess", ++occurrence );
            alignStep.preconditions.push_back( StepPrecondition{
                "grid", "", "", 0,
                "cross-scene grid mismatch (crs/resolution) must be resolved first" } );
            std::vector<std::string> alignRefs;
            for ( const auto &view : assets )
            {
                if ( view.consumable )
                    alignRefs.push_back( view.facts->ref );
            }
            for ( const auto &ref : boundedAssetRefs( std::move( alignRefs ), questions, plan ) )
                alignStep.inputs.push_back( StepInput{ "", ref, "input" } );
            plan.steps.push_back( alignStep );
            lastStepId = alignStep.stepId;
            alignmentStepId = alignStep.stepId;
        }
        else
        {
            questions.push_back( PlanOpenQuestion{
                "", "decision_required", true,
                "scenes sit on different grids (crs/resolution) and no alignment capability is "
                "available to the planner",
                "provide an alignment capability or pre-aligned scenes" } );
            plan.verdict = "feasible_with_gaps";
        }
    }

    // ---- calibration gate -------------------------------------------------
    const std::string requiredInput =
        analysis.inputDomain.empty() ? std::string( "any" ) : analysis.inputDomain;
    if ( requiredInput != "any" )
    {
        std::map<std::string, int> gaps; // fromDomain → affected asset count
        for ( const auto &[ref, domain] : currentDomain )
        {
            if ( domain != requiredInput )
                ++gaps[domain];
        }
        for ( const auto &[fromDomain, count] : gaps )
        {
            if ( fromDomain.empty() )
            {
                // "" = UNKNOWN numeric domain (planning_context.h), not a
                // gap to bridge: the planner cannot know whether a
                // calibration is needed at all, and findBridge treats ""
                // like any concrete domain — an unconstrained-input
                // calibration operator would silently be inserted to
                // "fix" a domain nobody measured. Surface the missing fact
                // as a typed blocking question instead; an unconstrained
                // bridge is never the honest answer to unknown data.
                questions.push_back( PlanOpenQuestion{
                    "", "insufficient_data", true,
                    std::to_string( count )
                        + " consumable asset(s) declare no numeric domain, so the planner "
                          "cannot verify whether the analysis input domain "
                        + requiredInput + " is satisfied",
                    "declare the numeric domain (dn/reflectance/radiance/…) for these "
                    "assets or calibrate them before planning" } );
                plan.verdict = "feasible_with_gaps";
                continue;
            }
            auto bridge = findBridge( provider, context, fromDomain, requiredInput, questions );
            if ( bridge )
            {
                PlannerStep calibStep;
                calibStep.role = "preprocess";
                calibStep.family = "calibration";
                calibStep.operatorId = bridge->operatorId;
                calibStep.costClass = bridge->costClass;
                calibStep.estimatedRamMb = bridge->estimatedRamMb;
                calibStep.deterministic = bridge->deterministic;
                calibStep.stepId = stepIdFor( "preprocess", ++occurrence );
                std::vector<std::string> bridgeRefs;
                for ( const auto &[ref, domain] : currentDomain )
                {
                    if ( domain == fromDomain )
                        bridgeRefs.push_back( ref );
                }
                if ( !alignmentStepId.empty() )
                {
                    // The bridge consumes the ALIGNED scene, not the raw
                    // asset: pointing it at the raw refs orphaned the
                    // alignment step (nothing consumed its output) while the
                    // plan still claimed feasible.
                    calibStep.inputs.push_back( StepInput{ alignmentStepId, "", "input" } );
                    for ( const auto &[ref, domain] : currentDomain )
                    {
                        if ( domain != fromDomain )
                            continue;
                        calibStep.expectedTransitions.push_back(
                            ExpectedTransition{ ref, fromDomain, requiredInput } );
                        currentDomain[ref] = requiredInput;
                        bridgedRefs.insert( ref );
                    }
                }
                else
                {
                    for ( const auto &ref :
                          boundedAssetRefs( std::move( bridgeRefs ), questions, plan ) )
                    {
                        calibStep.inputs.push_back( StepInput{ "", ref, "input" } );
                        calibStep.expectedTransitions.push_back(
                            ExpectedTransition{ ref, fromDomain, requiredInput } );
                        currentDomain[ref] = requiredInput;
                        bridgedRefs.insert( ref );
                    }
                }
                plan.steps.push_back( calibStep );
                lastStepId = calibStep.stepId;
                calibStepIds.push_back( calibStep.stepId );
            }
            else
            {
                questions.push_back( PlanOpenQuestion{
                    "", "insufficient_data", true,
                    "analysis requires " + requiredInput + " but " + std::to_string( count )
                        + " asset(s) are " + fromDomain
                        + " and no contracts-verified calibration maps " + fromDomain + "→"
                        + requiredInput,
                    "provide a calibration capability for this domain pair" } );
                plan.verdict = "feasible_with_gaps";
            }
        }
    }

    // ---- band-role fact gate -----------------------------------------------
    // The chosen analysis operator's contract may demand role-tagged bands
    // (wavelengthPolicy=band_roles). Without any declared band_roles facts
    // the planner cannot ground that demand: the harness science preflight
    // would refuse at execution time, so a plain "feasible" here is an
    // over-claim. Declared roles stay feasible — whether the SPECIFIC roles
    // satisfy the operator is the preflight's call, not a planner guess.
    if ( const ContractsContract *analysisContract =
           sicnu::contracts::findScientificContract( analysis.operatorId );
         analysisContract && analysisContract->wavelengthPolicy == "band_roles" )
    {
        bool anyRolesDeclared = false;
        for ( const auto &view : assets )
        {
            if ( view.consumable && !view.facts->bandRoles.empty() )
            {
                anyRolesDeclared = true;
                break;
            }
        }
        if ( !anyRolesDeclared )
        {
            questions.push_back( PlanOpenQuestion{
                "", "insufficient_data", true,
                "the analysis capability " + analysis.operatorId
                    + " requires role-tagged bands (contract wavelengthPolicy=band_roles) but no "
                      "consumable asset declares band_roles; the plan cannot be grounded",
                "declare band roles (e.g. nir/red) for the input assets or choose an operator "
                "that takes explicit band numbers" } );
            plan.verdict = "feasible_with_gaps";
        }
    }

    // ---- analysis stage -----------------------------------------------------
    std::string analysisStepId;
    {
        PlannerStep analyzeStep;
        analyzeStep.role = "analyze";
        analyzeStep.family = "analysis";
        analyzeStep.operatorId = analysis.operatorId;
        analyzeStep.costClass = analysis.costClass;
        analyzeStep.estimatedRamMb = analysis.estimatedRamMb;
        analyzeStep.deterministic = analysis.deterministic;
        analyzeStep.stepId = stepIdFor( "analyze", ++occurrence );
        analyzeStep.studentDecision = context.mode.kind == "teaching"
                                      && ( context.mode.autonomy != "full"
                                           || context.mode.studentDecisionDefault );
        if ( !calibStepIds.empty() )
        {
            // swarm-review LT1-1: after calibration the analysis step must
            // converge EVERY bridge output — hanging it off only the last
            // bridge orphaned earlier bridge outputs — plus a direct
            // reference to each asset that already sat in the required
            // domain (which no bridge consumed and would otherwise vanish
            // from the plan's data flow while its precondition stayed).
            for ( const auto &calibStepId : calibStepIds )
                analyzeStep.inputs.push_back( StepInput{ calibStepId, "", "input" } );
            std::vector<std::string> directRefs;
            for ( const auto &view : assets )
            {
                if ( view.consumable && !bridgedRefs.count( view.facts->ref )
                     && currentDomain[view.facts->ref] == requiredInput )
                    directRefs.push_back( view.facts->ref );
            }
            if ( !directRefs.empty() )
            {
                // Assets that needed no calibration still had to be aligned;
                // consume the alignment step's output rather than the raw
                // refs. When EVERY asset was bridged the alignment output is
                // already consumed by the bridge, and adding it here would
                // feed uncalibrated pixels to a calibrated-domain step.
                if ( !alignmentStepId.empty() )
                    analyzeStep.inputs.push_back( StepInput{ alignmentStepId, "", "input" } );
                else
                    for ( const auto &ref :
                          boundedAssetRefs( std::move( directRefs ), questions, plan ) )
                        analyzeStep.inputs.push_back( StepInput{ "", ref, "input" } );
            }
        }
        else if ( !lastStepId.empty() )
        {
            analyzeStep.inputs.push_back( StepInput{ lastStepId, "", "input" } );
        }
        else
        {
            std::vector<std::string> directRefs;
            for ( const auto &view : assets )
            {
                if ( view.consumable )
                    directRefs.push_back( view.facts->ref );
            }
            for ( const auto &ref : boundedAssetRefs( std::move( directRefs ), questions, plan ) )
                analyzeStep.inputs.push_back( StepInput{ "", ref, "input" } );
        }
        std::vector<std::string> analysisRefs;
        for ( const auto &[ref, domain] : currentDomain )
        {
            (void)domain;
            analysisRefs.push_back( ref );
        }
        for ( const auto &ref : boundedAssetRefs( std::move( analysisRefs ), questions, plan ) )
        {
            const std::string &domain = currentDomain[ref];
            analyzeStep.preconditions.push_back(
                StepPrecondition{ "numeric_domain", ref,
                                  requiredInput == "any" ? domain : requiredInput, 0,
                                  "analysis consumes the bridged data scale" } );
            if ( !analysis.outputDomain.empty() && analysis.outputDomain != domain )
                analyzeStep.expectedTransitions.push_back(
                    ExpectedTransition{ ref, domain, analysis.outputDomain } );
        }
        if ( !analysis.deterministic )
        {
            const ContractsContract *contract = contractForOperator( analysis.operatorId );
            analyzeStep.riskNotes.push_back(
                std::string( "stochastic operator; seed policy: " )
                + ( contract && !contract->seedPolicy.empty() ? contract->seedPolicy : "unknown" ) );
        }
        plan.steps.push_back( analyzeStep );
        analysisStepId = analyzeStep.stepId;
        lastStepId = analysisStepId;
    }

    // ---- verify stage ---------------------------------------------------------
    const bool needsVerification = !goal.acceptanceCriteria.empty()
                                   || context.quality.requireUncertainty
                                   || context.quality.requireValidationSplit
                                   || context.quality.minAccuracy >= 0;
    if ( needsVerification )
    {
        auto verification = firstVerifiableCapability( provider, context, "verification" );
        if ( verification )
        {
            PlannerStep verifyStep;
            verifyStep.role = "verify";
            verifyStep.family = "verification";
            verifyStep.operatorId = verification->operatorId;
            verifyStep.costClass = verification->costClass;
            verifyStep.estimatedRamMb = verification->estimatedRamMb;
            verifyStep.deterministic = verification->deterministic;
            verifyStep.stepId = stepIdFor( "verify", ++occurrence );
            verifyStep.inputs.push_back( StepInput{ analysisStepId, "", "input" } );
            for ( const auto &criterion : goal.acceptanceCriteria )
                verifyStep.verifierTargets.push_back(
                    VerifierTarget{ criterion.check, criterion.target } );
            if ( context.quality.minAccuracy >= 0 )
            {
                char accuracyBuffer[40];
                if ( const auto result = std::to_chars( accuracyBuffer,
                                                        accuracyBuffer + sizeof( accuracyBuffer ),
                                                        context.quality.minAccuracy );
                     result.ec == std::errc() )
                    verifyStep.verifierTargets.push_back( VerifierTarget{
                        "product accuracy",
                        "accuracy >= " + std::string( accuracyBuffer, result.ptr ) } );
            }
            if ( context.quality.requireValidationSplit )
                verifyStep.verifierTargets.push_back(
                    VerifierTarget{ "validation split held out from fitting", "" } );
            if ( context.quality.requireUncertainty )
                verifyStep.verifierTargets.push_back(
                    VerifierTarget{ "uncertainty estimate accompanies the product", "" } );
            plan.steps.push_back( verifyStep );
            lastStepId = verifyStep.stepId;
        }
        else
        {
            questions.push_back( PlanOpenQuestion{
                "", "decision_required", true,
                "goal declares acceptance criteria / quality requirements but no verification "
                "capability is available to the planner",
                "provide a verification capability or relax the quality block" } );
            plan.verdict = "feasible_with_gaps";
        }
    }

    // ---- publish stage ----------------------------------------------------------
    auto publication = firstVerifiableCapability( provider, context, "publication" );
    if ( publication )
    {
        PlannerStep publishStep;
        publishStep.role = "publish";
        publishStep.family = "publication";
        publishStep.operatorId = publication->operatorId;
        publishStep.costClass = publication->costClass;
        publishStep.estimatedRamMb = publication->estimatedRamMb;
        publishStep.deterministic = publication->deterministic;
        publishStep.stepId = stepIdFor( "publish", ++occurrence );
        publishStep.inputs.push_back(
            StepInput{ lastStepId.empty() ? analysisStepId : lastStepId, "", "input" } );
        plan.steps.push_back( publishStep );
    }
    else
    {
        questions.push_back( PlanOpenQuestion{
            "", "decision_required", true,
            "no publication capability is available; the plan cannot name how the product is "
            "published",
            "provide a publication capability" } );
        plan.verdict = "feasible_with_gaps";
    }

    // ---- costs + typed stochastic risks ------------------------------------------
    std::vector<std::string> costClasses;
    long long totalRam = 0;
    for ( const auto &step : plan.steps )
    {
        costClasses.push_back( step.costClass );
        totalRam += step.estimatedRamMb;
        if ( !step.deterministic )
        {
            plan.risks.push_back( PlanRisk{ "stochastic_operator",
                                            "step " + step.stepId
                                                + " uses stochastic operator " + step.operatorId,
                                            step.stepId } );
        }
    }
    plan.cost.aggregateCostClass = aggregateCostClass( costClasses );
    plan.cost.totalEstimatedRamMb = totalRam;

    finalizeQuestions( questions );
    plan.openQuestions = std::move( questions );
    if ( !plan.openQuestions.empty() && plan.verdict == "feasible" )
        plan.verdict = "feasible_with_gaps";
    return plan;
}

} // namespace

const ContractsContract *contractForOperator( const std::string &operatorId )
{
    return sicnu::contracts::findScientificContract( operatorId );
}

bool capabilityAgreesWithContracts( const PlannerCapability &capability )
{
    const ContractsContract *contract = contractForOperator( capability.operatorId );
    if ( !contract )
        return false;
    const std::string declaredInput =
        capability.inputDomain.empty() ? std::string( "any" ) : capability.inputDomain;
    const std::string contractInput =
        contract->inputDomain.empty() ? std::string( "any" ) : contract->inputDomain;
    if ( declaredInput != "any" && contractInput != "any" && declaredInput != contractInput )
        return false;
    if ( !capability.outputDomain.empty() && !contract->outputDomain.empty()
         && capability.outputDomain != contract->outputDomain )
        return false;
    return true;
}

PlanningResult planScientificWork( const ScientificGoal &goal, const PlanningContext &context,
                                   const PlannerProviders &providers )
{
    PlanningResult result;

    const auto goalProblems = validateScientificGoal( goal );

    ScientificPlan fallback;
    fallback.goalId = goal.goalId;
    fallback.goalKind = goal.kind;
    fallback.rulesRevision = kPlannerRulesRevision;
    fallback.modeKind = context.mode.kind;
    fallback.autonomy = context.mode.autonomy;
    fallback.cost = PlanCost{ "low", 0 };

    if ( !goalProblems.empty() || providers.capability == nullptr )
    {
        fallback.verdict = "infeasible";
        fallback.verdictReasons = goalProblems;
        if ( providers.capability == nullptr )
            fallback.verdictReasons.push_back(
                "fail-closed: capability provider seam is not wired" );
        fallback.planId = "plan-" + scientificPlanFingerprint( fallback );
        result.candidates.push_back( std::move( fallback ) );
        return result;
    }

    std::vector<PlanOpenQuestion> globalQuestions;
    const auto assetViews = classifyAssets( context, globalQuestions );
    if ( goal.temporalScope && goal.temporalScope->minScenes > 0 )
    {
        const int readyCount = static_cast<int>( std::count_if(
            assetViews.begin(), assetViews.end(),
            []( const AssetView &view ) { return view.consumable; } ) );
        if ( readyCount < goal.temporalScope->minScenes )
        {
            globalQuestions.push_back( PlanOpenQuestion{
                "", "insufficient_data", true,
                "goal declares min " + std::to_string( goal.temporalScope->minScenes )
                    + " scenes but only " + std::to_string( readyCount )
                    + " ready raster asset(s) are available",
                "add scenes or lower the declared minimum" } );
        }
    }

    // Analysis candidates: provider facts narrowed by the rule table and the
    // linked contracts authority.
    std::vector<PlannerCapability> analysisCandidates;
    std::vector<PlanOpenQuestion> constraintExclusions;
    const auto &allowedOutputs = allowedAnalysisOutputsForGoalKind( goal.kind );
    for ( const auto &entry : providers.capability->capabilitiesForFamily( "analysis" ) )
    {
        if ( entry.family != "analysis" || entry.operatorId.empty() )
            continue;
        if ( !isLawfulCandidate( context, entry ) )
        {
            constraintExclusions.push_back( PlanOpenQuestion{
                "", "decision_required", false,
                "analysis capability \"" + entry.operatorId
                    + "\" was excluded by constraints (forbidden operator / determinism "
                      "requirement / family allowlist)",
                "relax the constraint if this capability should be planable" } );
            continue;
        }
        if ( !isKnownCostClass( entry.costClass ) )
        {
            globalQuestions.push_back( PlanOpenQuestion{
                "", "ambiguity", false,
                "analysis capability \"" + entry.operatorId
                    + "\" carries an unknown cost class and was excluded",
                "fix the provider facts" } );
            continue;
        }
        if ( !capabilityAgreesWithContracts( entry ) )
        {
            globalQuestions.push_back( PlanOpenQuestion{
                "", "ambiguity", false,
                "analysis capability \"" + entry.operatorId
                    + "\" contradicts the contracts registry and was excluded",
                "fix the provider facts; contracts is the authority" } );
            continue;
        }
        if ( !vocabularyAllows( allowedOutputs, entry.outputDomain ) )
            continue;
        analysisCandidates.push_back( entry );
    }
    // Rank before same-operator dedupe: the surviving representative must be
    // the best fact the provider offered, not whichever duplicate happened to
    // appear first. rankCandidates is deterministic and already collapses
    // exact operator+cost duplicates.
    rankCandidates( analysisCandidates, intentTokens( goal.quantity ),
                    goal.quantity.empty() ? intentTokens( goal.subject )
                                          : std::set<std::string>() );
    // A provider listing the same operator twice in one family must not
    // mint two identical candidate plans.
    {
        std::set<std::string> seenOperators;
        std::vector<PlannerCapability> unique;
        for ( auto &candidate : analysisCandidates )
        {
            if ( seenOperators.insert( candidate.operatorId ).second )
                unique.push_back( candidate );
        }
        analysisCandidates = std::move( unique );
    }

    if ( analysisCandidates.empty() )
    {
        globalQuestions.push_back( PlanOpenQuestion{
            "", "insufficient_data", true,
            "no lawful analysis capability for goal kind \"" + goal.kind + "\"",
            "wire a capability provider that knows a suitable analysis operator" } );
        for ( auto &question : constraintExclusions )
            question.blocking = true; // no lawful sibling: someone must relax a constraint
        for ( const auto &question : constraintExclusions )
            globalQuestions.push_back( question );
        fallback.verdict = "infeasible";
        fallback.verdictReasons.push_back(
            "no analysis capability matches the goal kind's output contract" );
        fallback.openQuestions = std::move( globalQuestions );
        finalizeQuestions( fallback.openQuestions );
        fallback.planId = "plan-" + scientificPlanFingerprint( fallback );
        result.candidates.push_back( std::move( fallback ) );
        return result;
    }

    // Narrowing while a lawful sibling exists is silent by design (the
    // sibling IS the answer); exclusions surface as blocking decisions only
    // in the no-lawful-candidate path below.
    if ( static_cast<int>( analysisCandidates.size() ) > PlanLimits::kMaxCandidates )
    {
        globalQuestions.push_back( PlanOpenQuestion{
            "", "decision_required", false,
            std::to_string( analysisCandidates.size() )
                + " lawful analysis candidates exceed the "
                + std::to_string( PlanLimits::kMaxCandidates )
                + "-candidate bound; the plan ranks the best "
                + std::to_string( PlanLimits::kMaxCandidates ),
            "narrow the provider facts or constraints" } );
        analysisCandidates.resize( PlanLimits::kMaxCandidates );
    }
    for ( const auto &candidate : analysisCandidates )
    {
        result.candidates.push_back( buildCandidatePlan( goal, context, *providers.capability,
                                                         candidate, assetViews,
                                                         globalQuestions ) );
    }

    // The primary carries the merged DATA-question view so a consumer reading
    // one document still sees every typed gap. Sibling gaps are tagged and
    // DEMOTED to non-blocking: they describe another candidate, not the
    // primary, so they must not flip the primary's verdict. Budget questions
    // are applied AFTER the merge (candidate-local), and ids are finalized
    // after that so even budget questions carry deterministic identity.
    {
        auto &primary = result.candidates.front();
        std::vector<PlanOpenQuestion> merged = primary.openQuestions;
        for ( size_t i = 1; i < result.candidates.size(); ++i )
        {
            for ( auto question : result.candidates[i].openQuestions )
            {
                question.blocking = false;
                question.detail = "sibling candidate alt-" + std::to_string( i ) + ": "
                                  + question.detail;
                merged.push_back( question );
            }
        }
        finalizeQuestions( merged );
        primary.openQuestions = std::move( merged );
    }
    for ( auto &plan : result.candidates )
    {
        applyResourceBudget( context, plan );
        finalizeQuestions( plan.openQuestions ); // re-id: includes budget questions
    }

    // Alternatives on the primary (slice D): why the primary won, why each
    // sibling lost, candidateIndex into PlanningResult::candidates.
    if ( result.candidates.size() > 1 )
    {
        auto &primary = result.candidates.front();
        const int primaryRank = costClassRank( primary.cost.aggregateCostClass );
        for ( size_t i = 1; i < result.candidates.size(); ++i )
        {
            const auto &sibling = result.candidates[i];
            std::string siblingOperator;
            for ( const auto &step : sibling.steps )
            {
                if ( step.role == "analyze" )
                    siblingOperator = step.operatorId;
            }
            PlanAlternative alternative;
            alternative.alternativeId = "alt-" + std::to_string( i );
            alternative.summary = "analysis via " + siblingOperator;
            const int siblingRank = costClassRank( sibling.cost.aggregateCostClass );
            alternative.whyNot = siblingRank > primaryRank
                                     ? "higher aggregate cost class"
                                     : "ranked after the primary by deterministic tiebreak";
            alternative.candidateIndex = static_cast<int>( i );
            primary.alternatives.push_back( alternative );
        }
    }

    for ( auto &plan : result.candidates )
        plan.planId = "plan-" + scientificPlanFingerprint( plan );

    return result;
}

} // namespace sicnu::planner
