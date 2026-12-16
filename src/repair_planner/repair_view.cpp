// src/repair_planner/repair_view.cpp
#include "repair_view.h"

namespace sicnu::repair {

namespace {

/// The closed executable-key vocabulary: everything that names or parameterizes
/// a runnable surface. This covers the planner's own candidate fields AND the
/// harness's executable wire shape ({action, arguments, tool,
/// workbench_command}, suggestedAction/preparations), which producers may
/// embed in pass-through payloads such as finding evidence. Everything else
/// (risk, cost, before/after semantics, assumptions, information loss,
/// refusal causes) stays visible.
const char *const kExecutableKeys[] = {
    "params",           "operator_id",   "operatorId",  "operator",
    "action_key",       "actionKey",     "arguments",   "suggested_action",
    "suggestedAction",  "action",        "tool",        "workbench_command",
    "recipe",           "recipe_id",     "recipeId",    "preparations",
    "workflow",         "steps",         "command",     "script",
};

// The stripping walk is recursive while the document is caller-controlled.
// Keep the same order-of-magnitude depth budget as the repo's bounded JSON
// readers; a deeper document is refused as a whole instead of recursing into
// the UI/CLI projection stack.
constexpr int kMaxStripDepth = 64;

bool stripExecutableKeys( const Json::Value &node, Json::Value &out, int depth = 0 )
{
    if ( depth > kMaxStripDepth )
        return false;
    if ( node.isObject() )
    {
        out = Json::Value( Json::objectValue );
        for ( const std::string &key : node.getMemberNames() )
        {
            bool executable = false;
            for ( const char *executableKey : kExecutableKeys )
            {
                if ( key == executableKey )
                {
                    executable = true;
                    break;
                }
            }
            if ( executable )
                continue;
            Json::Value child;
            if ( !stripExecutableKeys( node[key], child, depth + 1 ) )
                return false;
            out[key] = child;
        }
        return true;
    }
    if ( node.isArray() )
    {
        out = Json::Value( Json::arrayValue );
        for ( const Json::Value &entry : node )
        {
            Json::Value child;
            if ( !stripExecutableKeys( entry, child, depth + 1 ) )
                return false;
            out.append( child );
        }
        return true;
    }
    out = node;
    return true;
}

bool isRepairPlanEnvelope( const Json::Value &doc, RepairError &error )
{
    if ( !doc.isObject() )
    {
        error = RepairError{ "invalid_document", "repair plan must be a JSON object" };
        return false;
    }
    if ( !doc["kind"].isString() || doc["kind"].asString() != kKind )
    {
        error = RepairError{ "invalid_document",
                             std::string( "envelope kind must be '" ) + kKind + "'" };
        return false;
    }
    if ( !doc["schema_version"].isString() )
    {
        error = RepairError{ "invalid_document", "schema_version must be a string" };
        return false;
    }
    if ( doc["schema_version"].asString() != kSchemaVersion )
    {
        error = RepairError{ "unsupported_version",
                             "unsupported repair_plan schema version" };
        return false;
    }
    return true;
}

Json::Value viewEnvelope( Json::Value view, const char *viewName )
{
    view["view"] = viewName;
    view["planning_only"] = true;
    return view;
}

} // namespace

bool teachingRepairView( const Json::Value &planDoc, Json::Value &view, RepairError &error )
{
    if ( !isRepairPlanEnvelope( planDoc, error ) )
        return false;
    Json::Value stripped;
    if ( !stripExecutableKeys( planDoc, stripped ) )
    {
        error = RepairError{ "invalid_document",
                             "repair plan exceeds the teaching-view depth budget" };
        return false;
    }
    view = viewEnvelope( std::move( stripped ), "teaching" );
    return true;
}

bool agentRepairView( const Json::Value &planDoc, Json::Value &view, RepairError &error )
{
    if ( !isRepairPlanEnvelope( planDoc, error ) )
        return false;
    view = viewEnvelope( planDoc, "agent" );
    return true;
}

} // namespace sicnu::repair
