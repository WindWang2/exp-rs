// src/agent_loop/session_seams.cpp
#include "session_seams.h"

// #2319: the artifact-verdict roll-up runs through the shared lattice; only
// the wire spellings ("PASS"/"PASS_WITH_WARNINGS"/"FAIL"/sentinel) stay here.
#include "verification/result_lattice.h"

namespace sicnu::agent_loop {

Json::Value AssetFact::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc[ "slot" ] = slot;
    doc[ "ref" ] = ref;
    doc[ "kind" ] = kind;
    doc[ "resolved" ] = resolved;
    doc[ "facts" ] = facts;
    if ( !resolutionError.empty() )
        doc[ "resolution_error" ] = resolutionError;
    return doc;
}

Json::Value DataStateSnapshot::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc[ "schema_version" ] = schemaVersion;
    Json::Value assets( Json::arrayValue );
    for ( const AssetFact &asset : this->assets )
        assets.append( asset.toJson() );
    doc[ "assets" ] = assets;
    doc[ "summary" ] = summary;
    return doc;
}

std::optional< DataStateSnapshot > DataStateSnapshot::fromJson( const Json::Value &doc,
                                                                std::string *error )
{
    auto fail = [ &error ]( const std::string &message ) {
        if ( error )
            *error = message;
        return std::optional< DataStateSnapshot >{};
    };

    if ( !doc.isObject() )
        return fail( "data state snapshot is not an object" );
    std::string version;
    if ( !doc.isMember( "schema_version" ) || !doc[ "schema_version" ].isString() )
        return fail( "data state snapshot: missing schema_version" );
    version = doc[ "schema_version" ].asString();
    if ( version != "1.0" )
        return fail( "data state snapshot: unsupported schema_version '" + version + "'" );

    if ( !doc.isMember( "assets" ) || !doc[ "assets" ].isArray() )
        return fail( "data state snapshot: missing assets array" );

    DataStateSnapshot snapshot;
    snapshot.schemaVersion = version;
    for ( const Json::Value &assetDoc : doc[ "assets" ] )
    {
        if ( !assetDoc.isObject() )
            return fail( "data state snapshot: asset is not an object" );
        // Type-check every present leaf before reading it: a wrong-typed
        // leaf otherwise either throws Json::LogicError (asBool on a string)
        // or silently coerces (asString on a number turns slot:1 into "1"),
        // both violating this function's optional+error contract.
        const auto stringLeaf = [ &fail ]( const Json::Value &obj, const char *name,
                                         std::string *out ) -> bool {
            if ( obj.isMember( name ) && !obj[ name ].isNull() )
            {
                if ( !obj[ name ].isString() )
                {
                    fail( std::string( "data state snapshot: asset '" ) + name
                          + "' must be a string" );
                    return false;
                }
                *out = obj[ name ].asString();
            }
            return true;
        };
        AssetFact asset;
        if ( !stringLeaf( assetDoc, "slot", &asset.slot )
             || !stringLeaf( assetDoc, "ref", &asset.ref )
             || !stringLeaf( assetDoc, "kind", &asset.kind )
             || !stringLeaf( assetDoc, "resolution_error", &asset.resolutionError ) )
            return std::optional< DataStateSnapshot >{};
        if ( assetDoc.isMember( "resolved" ) && !assetDoc[ "resolved" ].isNull() )
        {
            if ( !assetDoc[ "resolved" ].isBool() )
                return fail( "data state snapshot: asset 'resolved' must be a bool" );
            asset.resolved = assetDoc[ "resolved" ].asBool();
        }
        asset.facts = assetDoc.get( "facts", Json::Value( Json::objectValue ) );
        snapshot.assets.push_back( asset );
    }
    snapshot.summary = doc.get( "summary", Json::Value( Json::objectValue ) );
    return snapshot;
}

long PlanDraft::totalRamMb() const
{
    long total = 0;
    for ( const PlanEstimate &estimate : estimates )
        total += estimate.ramMb;
    return total;
}

Json::Value PlanDraft::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc[ "plan_id" ] = planId;
    doc[ "intent" ] = intent;
    doc[ "attempt" ] = attempt;
    doc[ "steps" ] = steps;
    doc[ "outputs" ] = outputs;
    doc[ "fingerprint" ] = fingerprint;
    doc[ "identity" ] = identity;
    doc[ "missing_facts" ] = missingFacts;
    if ( !bindings.isNull() )
        doc[ "bindings" ] = bindings;
    Json::Value estimatesDoc( Json::arrayValue );
    for ( const PlanEstimate &estimate : estimates )
    {
        Json::Value entry( Json::objectValue );
        entry[ "step_id" ] = estimate.stepId;
        entry[ "ram_mb" ] = static_cast< Json::Int64 >( estimate.ramMb );
        estimatesDoc.append( entry );
    }
    doc[ "estimates" ] = estimatesDoc;
    Json::Value dropped( Json::arrayValue );
    for ( const DecisionAlternative &alt : droppedAlternatives )
    {
        Json::Value entry( Json::objectValue );
        entry[ "id" ] = alt.id;
        entry[ "description" ] = alt.description;
        entry[ "why_not" ] = alt.whyNot;
        dropped.append( entry );
    }
    doc[ "dropped_alternatives" ] = dropped;
    doc[ "valid" ] = valid;
    if ( !error.empty() )
        doc[ "error" ] = error;
    return doc;
}

Json::Value PreflightReport::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc[ "verdict" ] = verdict;
    Json::Value issuesDoc( Json::arrayValue );
    for ( const PreflightIssue &issue : issues )
    {
        Json::Value entry( Json::objectValue );
        entry[ "code" ] = issue.code;
        entry[ "severity" ] = issue.severity;
        entry[ "message" ] = issue.message;
        issuesDoc.append( entry );
    }
    doc[ "issues" ] = issuesDoc;
    Json::Value proposalsDoc( Json::arrayValue );
    for ( const RepairProposal &proposal : proposals )
    {
        Json::Value entry( Json::objectValue );
        entry[ "rule_id" ] = proposal.ruleId;
        entry[ "risk_class" ] = proposal.riskClass;
        entry[ "operator_id" ] = proposal.operatorId;
        entry[ "arguments" ] = proposal.arguments;
        entry[ "rationale" ] = proposal.rationale;
        proposalsDoc.append( entry );
    }
    doc[ "proposals" ] = proposalsDoc;
    doc[ "checks" ] = checks;
    return doc;
}

Json::Value ArtifactVerificationReport::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc[ "path" ] = path;
    doc[ "verdict" ] = verdict;
    Json::Value warningsDoc( Json::arrayValue );
    for ( const std::string &warning : warnings )
        warningsDoc.append( warning );
    doc[ "warnings" ] = warningsDoc;
    return doc;
}

std::string VerificationReport::aggregate( const std::vector< ArtifactVerificationReport > &artifacts )
{
    // #2319: map the closed wire vocabulary into the shared lattice and let
    // it answer the three roll-up questions (empty -> Indeterminate, failure
    // dominance, unknown -> Indeterminate). The warning tier stays a
    // pass-family refinement tracked beside the lattice, since the wire has
    // no fourth state for it here.
    using sicnu::verification::LatticeVerdict;
    std::vector< LatticeVerdict > latticeInputs;
    latticeInputs.reserve( artifacts.size() );
    bool warning = false;
    for ( const ArtifactVerificationReport &artifact : artifacts )
    {
        if ( artifact.verdict == "PASS" )
        {
            latticeInputs.push_back( LatticeVerdict::Pass );
        }
        else if ( artifact.verdict == "PASS_WITH_WARNINGS" )
        {
            latticeInputs.push_back( LatticeVerdict::Pass );
            warning = true;
        }
        else if ( artifact.verdict == "FAIL" )
        {
            // FAIL dominates everything, including unknown verdicts (a known
            // failure is stronger evidence than an unknown).
            latticeInputs.push_back( LatticeVerdict::Fail );
        }
        else
        {
            // R28-T03 (WP06): a verdict outside the closed vocabulary — empty,
            // differently-cased, or outright unknown — is "not verified". Only
            // an EXPLICIT verdict may raise the aggregate to a pass-family
            // value; anything else fails closed to the indeterminate sentinel
            // so a garbage verdict can never ride along a PASS upgrade.
            latticeInputs.push_back( LatticeVerdict::Indeterminate );
        }
    }
    switch ( sicnu::verification::latticeCombine( latticeInputs.begin(),
                                                  latticeInputs.end() ) )
    {
        case LatticeVerdict::Fail:
            return "FAIL";
        case LatticeVerdict::Indeterminate:
            // swarm-review LT2-3: an empty artifact list is "nothing verified" —
            // it must never aggregate to PASS (zero artifacts is not evidence of
            // success). Fail closed to the indeterminate sentinel, mirroring the
            // sicnu::verify lattice (aggregateStatus: empty → Indeterminate).
            return kVerificationIndeterminate;
        case LatticeVerdict::Pass:
            return warning ? "PASS_WITH_WARNINGS" : "PASS";
    }
    return kVerificationIndeterminate;
}

Json::Value VerificationReport::toJson() const
{
    Json::Value doc( Json::objectValue );
    Json::Value artifactsDoc( Json::arrayValue );
    for ( const ArtifactVerificationReport &artifact : artifacts )
        artifactsDoc.append( artifact.toJson() );
    doc[ "artifacts" ] = artifactsDoc;
    doc[ "verdict" ] = verdictValue;
    return doc;
}

Json::Value Diagnosis::toJson() const
{
    Json::Value doc( Json::objectValue );
    doc[ "root_cause_code" ] = rootCauseCode;
    doc[ "summary" ] = summary;
    doc[ "evidence" ] = evidence;
    Json::Value proposalsDoc( Json::arrayValue );
    for ( const RepairProposal &proposal : proposals )
    {
        Json::Value entry( Json::objectValue );
        entry[ "rule_id" ] = proposal.ruleId;
        entry[ "risk_class" ] = proposal.riskClass;
        entry[ "operator_id" ] = proposal.operatorId;
        entry[ "arguments" ] = proposal.arguments;
        entry[ "rationale" ] = proposal.rationale;
        proposalsDoc.append( entry );
    }
    doc[ "proposals" ] = proposalsDoc;
    return doc;
}

} // namespace sicnu::agent_loop
