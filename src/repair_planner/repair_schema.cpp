// src/repair_planner/repair_schema.cpp
#include "repair_schema.h"

#include "platform/digest.h" // former repair_planner digest wrapper (removed by standing-gates-green)

#include <set>

namespace sicnu::repair {

namespace {

const std::set<std::string> &riskClasses()
{
    static const std::set<std::string> kSet = { repair_risk::kShapePreserving,
                                                repair_risk::kRadiometric,
                                                repair_risk::kScienceChanging };
    return kSet;
}

const std::set<std::string> &actionKinds()
{
    static const std::set<std::string> kSet = { action_kind::kCapabilityRef,
                                                action_kind::kDeclarativeTransform,
                                                action_kind::kDecision };
    return kSet;
}

const std::set<std::string> &planStatuses()
{
    static const std::set<std::string> kSet = { plan_status::kPlanned,
                                                plan_status::kNoSafeRepair,
                                                plan_status::kInvalidInput };
    return kSet;
}

const std::set<std::string> &riskSeverities()
{
    static const std::set<std::string> kSet = { "low", "medium", "high" };
    return kSet;
}

/// Harness closed action-table keys (mirrored from harness_actions.cpp; the
/// leaf library cannot include the harness). This is the schema vocabulary
/// for action_key — broader than the auto-executable preparation whitelist.
const std::set<std::string> &actionKeys()
{
    static const std::set<std::string> kSet = {
        "check_dataset", "reinspect_dataset", "check_training", "inspect_bands",
        "select_model", "check_collection", "select_matching_polarization",
        "calibrate_consistently", "reproject_to_reference", "align_to_reference",
        "normalize_radiometry", "fix_input_path", "fix_schema", "break_cycle",
        "fill_params", "rename_output", "add_source_note", "add_title",
        "snap_align", "balance_whitespace", "rename_input", "rename_step",
        "set_operator", "search_capabilities", "fix_wiring", "fix_outputs",
        "fix_pins", "set_verification", "set_role", "set_cleanup",
        "harness.plan", "harness.preflight", "harness.recipe_search",
        "harness:plan", "resume_run", "spatial.understand",
        "temporal.preflight_collection", "project.search",
        "spatial.workspace_summary",
    };
    return kSet;
}

/// Closed rule ids. Current producers use requirement_kind::*; the schema's
/// compatibility vocabulary also accepts harness action keys because early
/// repair-plan documents used the preparation action as the rule id. Membership
/// remains closed either way — arbitrary caller-invented rules fail closed.
const std::set<std::string> &ruleIds()
{
    static const std::set<std::string> kSet = [] {
        std::set<std::string> out = actionKeys();
        out.insert( { "crs_align", "grid_align", "radiometric_state", "calibration_domain",
                      "polarization_select", "modality_check", "band_role", "temporal_align",
                      "model_contract", "training_data", "dataset_substitution",
                      "categorical_check", "quality_mask", "unsupported" } );
        return out;
    }();
    return kSet;
}

/// Documented refusal vocabulary. The first two are planner-generated;
/// band_physically_absent is the schema's compatibility refusal for an input
/// channel that cannot physically exist.
const std::set<std::string> &refusalCauses()
{
    static const std::set<std::string> kSet = { "unknown_capability", "cost_unknown",
                                                "band_physically_absent" };
    return kSet;
}

Json::StreamWriterBuilder compactBuilder()
{
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    builder["commentStyle"] = "None";
    return builder;
}

/// Hostile-shape discipline: a reader must answer typed errors, never throw.
/// Scalar accessors return the type's neutral value when the document carries
/// a different JSON type, so callers that require presence validate the
/// result instead of catching exceptions.
std::string stringMemberOr( const Json::Value &doc, const char *key )
{
    const Json::Value &value = doc[key];
    return value.isString() ? value.asString() : std::string();
}

int intMemberOr( const Json::Value &doc, const char *key, int fallback )
{
    const Json::Value &value = doc[key];
    return value.isInt() ? value.asInt() : fallback;
}

bool boolMemberOr( const Json::Value &doc, const char *key, bool fallback )
{
    const Json::Value &value = doc[key];
    return value.isBool() ? value.asBool() : fallback;
}

const Json::Value &objectMemberOrEmpty( const Json::Value &doc, const char *key )
{
    static const Json::Value kEmpty( Json::objectValue );
    const Json::Value &value = doc[key];
    return value.isObject() ? value : kEmpty;
}

const Json::Value &arrayMemberOrEmpty( const Json::Value &doc, const char *key )
{
    static const Json::Value kEmpty( Json::arrayValue );
    const Json::Value &value = doc[key];
    return value.isArray() ? value : kEmpty;
}

std::vector<std::string> stringArrayFromJson( const Json::Value &doc, const char *key )
{
    std::vector<std::string> out;
    const Json::Value &array = doc[key];
    if ( array.isArray() )
    {
        for ( const Json::Value &entry : array )
        {
            if ( entry.isString() )
                out.push_back( entry.asString() );
        }
    }
    return out;
}

} // namespace

bool isKnownRiskClass( const std::string &riskClass )
{
    return riskClasses().count( riskClass ) > 0;
}

bool isKnownActionKind( const std::string &kind )
{
    return actionKinds().count( kind ) > 0;
}

bool isKnownPlanStatus( const std::string &status )
{
    return planStatuses().count( status ) > 0;
}

std::string jsonToString( const Json::Value &doc )
{
    return Json::writeString( compactBuilder(), doc );
}

Json::Value repairActionToJson( const RepairAction &action )
{
    Json::Value doc( Json::objectValue );
    doc["id"] = action.id;
    doc["rule_id"] = action.ruleId;
    doc["kind"] = action.kind;
    if ( !action.operatorId.empty() )
        doc["operator_id"] = action.operatorId;
    if ( !action.actionKey.empty() )
        doc["action_key"] = action.actionKey;
    doc["params"] = action.params;
    doc["risk_class"] = action.riskClass;
    doc["before_state"] = action.beforeState;
    doc["after_state"] = action.afterState;

    Json::Value informationLoss( Json::arrayValue );
    for ( const std::string &loss : action.informationLoss )
        informationLoss.append( loss );
    doc["information_loss"] = informationLoss;

    Json::Value assumptions( Json::arrayValue );
    for ( const std::string &assumption : action.assumptions )
        assumptions.append( assumption );
    doc["assumptions"] = assumptions;

    Json::Value cost( Json::objectValue );
    cost["rank"] = action.cost.rank;
    if ( !action.cost.costClass.empty() )
        cost["cost_class"] = action.cost.costClass;
    if ( !action.cost.notes.empty() )
        cost["notes"] = action.cost.notes;
    doc["cost"] = cost;

    Json::Value risk( Json::objectValue );
    risk["risk_class"] = action.risk.riskClass;
    risk["severity"] = action.risk.severity;
    risk["irreversible"] = action.risk.irreversible;
    if ( !action.risk.notes.empty() )
        risk["notes"] = action.risk.notes;
    doc["risk"] = risk;

    doc["facts_sufficient"] = action.factsSufficient;
    if ( !action.refusalCause.empty() )
        doc["refusal_cause"] = action.refusalCause;
    doc["source_finding"] = action.sourceFinding;
    doc["facts_used"] = action.factsUsed;
    doc["missing_facts"] = action.missingFacts;
    return doc;
}

bool repairActionFromJson( const Json::Value &doc, RepairAction &action, RepairError &error )
{
    if ( !doc.isObject() )
    {
        error = RepairError{ "invalid_action", "action document must be an object" };
        return false;
    }
    action = RepairAction{};
    action.id = stringMemberOr( doc, "id" );
    action.ruleId = stringMemberOr( doc, "rule_id" );
    action.kind = stringMemberOr( doc, "kind" );
    action.operatorId = stringMemberOr( doc, "operator_id" );
    action.actionKey = stringMemberOr( doc, "action_key" );
    action.params = objectMemberOrEmpty( doc, "params" );
    action.riskClass = stringMemberOr( doc, "risk_class" );
    action.beforeState = objectMemberOrEmpty( doc, "before_state" );
    action.afterState = objectMemberOrEmpty( doc, "after_state" );
    action.informationLoss = stringArrayFromJson( doc, "information_loss" );
    action.assumptions = stringArrayFromJson( doc, "assumptions" );
    const Json::Value &cost = doc["cost"];
    action.cost.rank = cost.isObject() ? intMemberOr( cost, "rank", 0 ) : 0;
    action.cost.costClass = cost.isObject() ? stringMemberOr( cost, "cost_class" ) : "";
    action.cost.notes = cost.isObject() ? stringMemberOr( cost, "notes" ) : "";
    const Json::Value &risk = doc["risk"];
    action.risk.riskClass = risk.isObject() ? stringMemberOr( risk, "risk_class" ) : "";
    action.risk.severity = risk.isObject() ? stringMemberOr( risk, "severity" ) : "";
    action.risk.irreversible =
        risk.isObject() ? boolMemberOr( risk, "irreversible", false ) : false;
    action.risk.notes = risk.isObject() ? stringMemberOr( risk, "notes" ) : "";
    action.factsSufficient = boolMemberOr( doc, "facts_sufficient", true );
    action.refusalCause = stringMemberOr( doc, "refusal_cause" );
    action.sourceFinding = objectMemberOrEmpty( doc, "source_finding" );
    action.factsUsed = objectMemberOrEmpty( doc, "facts_used" );
    action.missingFacts = arrayMemberOrEmpty( doc, "missing_facts" );
    return validateRepairAction( action, error );
}

bool validateRepairAction( const RepairAction &action, RepairError &error )
{
    if ( action.id.empty() )
    {
        error = RepairError{ "invalid_action", "action id must not be empty" };
        return false;
    }
    if ( !isKnownActionKind( action.kind ) )
    {
        error = RepairError{ "invalid_action", "unknown action kind: " + action.kind };
        return false;
    }
    if ( action.kind == action_kind::kCapabilityRef && action.operatorId.empty() )
    {
        error = RepairError{ "invalid_action",
                             "capability_ref actions must carry a non-empty operator id "
                             "(existence is verified by the caller's registry/provider)" };
        return false;
    }
    if ( !action.ruleId.empty() && !ruleIds().count( action.ruleId ) )
    {
        error = RepairError{ "invalid_action", "unknown repair rule id: " + action.ruleId };
        return false;
    }
    if ( !action.refusalCause.empty() && !refusalCauses().count( action.refusalCause ) )
    {
        error = RepairError{ "invalid_action", "unknown refusal cause: " + action.refusalCause };
        return false;
    }
    if ( !action.actionKey.empty() && !actionKeys().count( action.actionKey ) )
    {
        error = RepairError{ "invalid_action", "unknown action key: " + action.actionKey };
        return false;
    }
    if ( !isKnownRiskClass( action.riskClass ) )
    {
        error = RepairError{ "invalid_action", "unknown risk class: " + action.riskClass };
        return false;
    }
    if ( !isKnownRiskClass( action.risk.riskClass ) )
    {
        error = RepairError{ "invalid_action",
                             "unknown risk block class: " + action.risk.riskClass };
        return false;
    }
    if ( !riskSeverities().count( action.risk.severity ) )
    {
        error = RepairError{ "invalid_action", "unknown risk severity: " + action.risk.severity };
        return false;
    }
    // Cost convention: 1..9 for offerable candidates; 0 legal only on a
    // documented refusal (nothing to schedule -> nothing to cost).
    const bool isRefusal = !action.refusalCause.empty();
    if ( isRefusal )
    {
        if ( action.cost.rank != 0 && ( action.cost.rank < 1 || action.cost.rank > 9 ) )
        {
            error = RepairError{ "invalid_action", "cost rank must be 0 (unset) or 1..9" };
            return false;
        }
    }
    else if ( action.cost.rank < 1 || action.cost.rank > 9 )
    {
        error = RepairError{ "invalid_action", "offerable candidates need a cost rank of 1..9" };
        return false;
    }
    if ( !action.factsSufficient && action.missingFacts.empty() )
    {
        error = RepairError{ "invalid_action",
                             "insufficient-facts candidates must list their missing facts" };
        return false;
    }
    return true;
}

namespace {

/// Canonical scientific content for fingerprinting: everything except the
/// assigned identity. Mirrors the agent_plan planFingerprint discipline
/// (content addressing; identity, not science, is excluded).
Json::Value fingerprintContent( const RepairPlan &plan )
{
    Json::Value content( Json::objectValue );
    content["intent"] = plan.intent;
    content["subject"] = plan.subject;
    content["status"] = plan.status;
    content["resolves_all_blockers"] = plan.resolvesAllBlockers;

    Json::Value selected( Json::arrayValue );
    for ( const RepairAction &action : plan.selected )
    {
        Json::Value entry = repairActionToJson( action );
        entry.removeMember( "id" ); // ids encode selection order; the ordered array already carries it
        selected.append( entry );
    }
    content["selected"] = selected;

    Json::Value unresolved( Json::arrayValue );
    for ( const Json::Value &entry : plan.unresolved )
        unresolved.append( entry );
    content["unresolved"] = unresolved;

    content["requirements"] = plan.requirements;
    content["alternatives"] = plan.alternatives;
    content["policy"] = plan.policy;
    content["bounds"] = plan.bounds;
    content["provenance"] = plan.provenance;
    if ( plan.noSafeRepair.isObject() )
        content["no_safe_repair"] = plan.noSafeRepair;
    return content;
}

} // namespace

std::string repairPlanFingerprint( const RepairPlan &plan )
{
    const std::string serialized = jsonToString( fingerprintContent( plan ) );
    std::string hex = sicnu::digest::sha256Hex( serialized );
    hex.resize( 16 );
    return hex;
}

std::string assignRepairPlanIdentity( RepairPlan &plan )
{
    plan.planId = "srp-" + repairPlanFingerprint( plan );
    return plan.planId;
}

Json::Value repairPlanToJson( const RepairPlan &plan )
{
    Json::Value doc( Json::objectValue );
    doc["kind"] = kKind;
    doc["schema_version"] = kSchemaVersion;
    doc["plan_id"] = plan.planId;
    doc["intent"] = plan.intent;
    doc["subject"] = plan.subject;
    doc["status"] = plan.status;
    doc["resolves_all_blockers"] = plan.resolvesAllBlockers;

    Json::Value selected( Json::arrayValue );
    for ( const RepairAction &action : plan.selected )
        selected.append( repairActionToJson( action ) );
    doc["selected"] = selected;

    Json::Value unresolved( Json::arrayValue );
    for ( const Json::Value &entry : plan.unresolved )
        unresolved.append( entry );
    doc["unresolved"] = unresolved;

    doc["requirements"] = plan.requirements;
    doc["alternatives"] = plan.alternatives;
    doc["policy"] = plan.policy;
    doc["bounds"] = plan.bounds;
    doc["provenance"] = plan.provenance;
    if ( plan.noSafeRepair.isObject() )
        doc["no_safe_repair"] = plan.noSafeRepair;
    return doc;
}

namespace
{

bool readRepairPlanImpl( const Json::Value &doc, RepairPlan &plan, RepairError &error,
                         bool enforceContentAddress )
{
    if ( !doc.isObject() )
    {
        error = RepairError{ "invalid_document", "repair plan must be a JSON object" };
        return false;
    }
    const std::string kind = stringMemberOr( doc, "kind" );
    if ( kind != kKind )
    {
        error = RepairError{ "invalid_document",
                             std::string( "envelope kind must be '" ) + kKind + "'" };
        return false;
    }
    if ( doc.isMember( "schema_version" ) && !doc["schema_version"].isString() )
    {
        error = RepairError{ "invalid_document", "schema_version must be a string" };
        return false;
    }
    const std::string version = stringMemberOr( doc, "schema_version" );
    if ( version != kSchemaVersion )
    {
        error = RepairError{ "unsupported_version",
                             "unsupported repair_plan schema version: " + version };
        return false;
    }
    for ( const char *key : { "plan_id", "intent", "subject", "status" } )
    {
        if ( doc.isMember( key ) && !doc[key].isString() )
        {
            error = RepairError{ "invalid_document",
                                 std::string( "repair plan field '" ) + key + "' must be a string" };
            return false;
        }
    }
    if ( doc.isMember( "resolves_all_blockers" ) && !doc["resolves_all_blockers"].isBool() )
    {
        error = RepairError{ "invalid_document",
                             "repair plan field 'resolves_all_blockers' must be a bool" };
        return false;
    }
    plan = RepairPlan{};
    plan.planId = stringMemberOr( doc, "plan_id" );
    plan.intent = stringMemberOr( doc, "intent" );
    plan.subject = stringMemberOr( doc, "subject" );
    plan.status = stringMemberOr( doc, "status" );
    plan.resolvesAllBlockers = boolMemberOr( doc, "resolves_all_blockers", false );

    const Json::Value &selected = arrayMemberOrEmpty( doc, "selected" );
    {
        for ( const Json::Value &entry : selected )
        {
            RepairAction action;
            if ( !repairActionFromJson( entry, action, error ) )
                return false;
            plan.selected.push_back( action );
        }
    }
    const Json::Value &unresolved = arrayMemberOrEmpty( doc, "unresolved" );
    {
        for ( const Json::Value &entry : unresolved )
            plan.unresolved.push_back( entry );
    }
    plan.requirements = arrayMemberOrEmpty( doc, "requirements" );
    plan.alternatives = arrayMemberOrEmpty( doc, "alternatives" );
    // Alternatives are full repair-action documents plus a requirement_id
    // linkage annotation. Validate the same closed action vocabularies there
    // too; otherwise an unsafe candidate could bypass the fail-closed reader
    // merely by sitting outside `selected`.
    for ( const Json::Value &alternative : plan.alternatives )
    {
        Json::Value actionDoc = alternative;
        actionDoc.removeMember( "requirement_id" );
        RepairAction action;
        if ( !repairActionFromJson( actionDoc, action, error ) )
            return false;
    }
    plan.policy = objectMemberOrEmpty( doc, "policy" );
    plan.bounds = objectMemberOrEmpty( doc, "bounds" );
    plan.provenance = objectMemberOrEmpty( doc, "provenance" );
    if ( doc.isMember( "no_safe_repair" ) && doc["no_safe_repair"].isObject() )
        plan.noSafeRepair = doc["no_safe_repair"];
    if ( enforceContentAddress )
    {
        const std::string expectedId = "srp-" + repairPlanFingerprint( plan );
        if ( plan.planId != expectedId )
        {
            error = RepairError{ "invalid_document",
                                 "plan_id is not the content address of the repair plan" };
            return false;
        }
    }
    return true;
}

} // namespace

bool readRepairPlan( const Json::Value &doc, RepairPlan &plan, RepairError &error )
{
    return readRepairPlanImpl( doc, plan, error, true );
}

bool readRepairPlanForVerification( const Json::Value &doc, RepairPlan &plan,
                                    RepairError &error )
{
    return readRepairPlanImpl( doc, plan, error, false );
}

} // namespace sicnu::repair
