/***************************************************************************
 * exprs/workflow_schema.cpp
 ***************************************************************************/
#include "exprs/workflow_schema.h"

#include <set>

namespace exprs {

namespace {

void addError( PluginDiagnosticLog &log, PluginDiagnosticCode code, const std::string &message,
               const std::string &field )
{
    PluginDiagnostic diagnostic;
    diagnostic.code = code;
    diagnostic.severity = PluginDiagnosticSeverity::Error;
    diagnostic.message = message;
    diagnostic.field = field;
    log.add( diagnostic );
}

bool isValidStepKind( const std::string &kind )
{
    return kind.empty() || kind == "operator" || kind == "interactive" || kind == "review"
           || kind == "composite";
}

} // namespace

int workflowSchemaVersion( const Json::Value &document, PluginDiagnosticLog &diagnostics )
{
    if ( !document.isObject() )
    {
        addError( diagnostics, PluginDiagnosticCode::ManifestInvalidJson,
                  "workflow document root must be an object", "" );
        return 0;
    }
    if ( !document.isMember( "schema_version" ) )
        return 1;
    const Json::Value &version = document["schema_version"];
    // isInt(), not isIntegral(): isIntegral() is true for values above
    // INT_MAX, and asInt() then throws or truncates. Those are not a
    // supported schema version — refuse them before the cast.
    if ( !version.isInt() || version.asInt() < 1 )
    {
        addError( diagnostics, PluginDiagnosticCode::ManifestUnknownVersion, "schema_version",
                  "'schema_version' must be a positive integer" );
        return 0;
    }
    return version.asInt();
}

bool validateWorkflowDocument( const Json::Value &document, PluginDiagnosticLog &diagnostics )
{
    if ( !document.isObject() )
    {
        addError( diagnostics, PluginDiagnosticCode::ManifestInvalidJson,
                  "workflow document root must be an object", "" );
        return false;
    }

    const int version = workflowSchemaVersion( document, diagnostics );
    if ( version == 0 )
        return false;
    if ( version > kWorkflowSchemaVersion )
    {
        addError( diagnostics, PluginDiagnosticCode::ManifestUnknownVersion,
                  "workflow schema_version " + std::to_string( version )
                      + " is newer than the supported version "
                      + std::to_string( kWorkflowSchemaVersion )
                      + "; migrate the document before use",
                  "schema_version" );
        return false;
    }

    bool ok = true;
    // #2110: a present-but-mistyped identity member is corruption, not a
    // defaultable absence — validate must refuse it (exit ValidationFailure)
    // so run never reaches an unguarded asString() on the raw member.
    for ( const char *field : { "id", "title", "name" } )
    {
        if ( document.isMember( field ) && !document[field].isNull()
             && !document[field].isString() )
        {
            addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                      std::string( "'" ) + field + "' must be a string when present", field );
            ok = false;
        }
    }
    if ( !document.isMember( "steps" ) || !document["steps"].isArray() || document["steps"].empty() )
    {
        addError( diagnostics, PluginDiagnosticCode::ManifestMissingField,
                  "workflow document requires a non-empty 'steps' array", "steps" );
        return false;
    }

    std::set<std::string> stepIds;
    const Json::Value &steps = document["steps"];
    for ( Json::ArrayIndex index = 0; index < steps.size(); ++index )
    {
        const Json::Value &step = steps[index];
        if ( !step.isObject() )
        {
            addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                      "step at index " + std::to_string( index ) + " must be an object",
                      "steps" );
            ok = false;
            continue;
        }
        // Type-checked before the cast (issue #1038): `{"steps":[{"id":{}}]}`
        // used to throw out of validateWorkflowDocument instead of returning
        // false with a typed diagnostic.
        if ( step.isMember( "id" ) && !step["id"].isString() )
        {
            addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                      "step at index " + std::to_string( index ) + " 'id' must be a string",
                      "steps[].id" );
            ok = false;
            continue;
        }
        const std::string stepId = step.get( "id", "" ).asString();
        if ( stepId.empty() )
        {
            addError( diagnostics, PluginDiagnosticCode::ManifestMissingField,
                      "step at index " + std::to_string( index ) + " is missing 'id'",
                      "steps[].id" );
            ok = false;
        }
        else if ( !stepIds.insert( stepId ).second )
        {
            addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                      "duplicate step id '" + stepId + "'", "steps[].id" );
            ok = false;
        }

        std::string kind = "operator";
        if ( step.isMember( "kind" ) )
        {
            if ( !step["kind"].isString() )
            {
                addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                          "step '" + stepId + "' 'kind' must be a string", "steps[].kind" );
                ok = false;
                continue;
            }
            kind = step["kind"].asString();
        }
        if ( !isValidStepKind( kind ) )
        {
            addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                      "step '" + stepId + "' has unknown kind '" + kind + "'", "steps[].kind" );
            ok = false;
        }
        if ( kind.empty() || kind == "operator" )
        {
            const auto readStringField = [&step]( const char *key ) -> std::string {
                return step.isMember( key ) && step[key].isString() ? step[key].asString()
                                                                    : std::string();
            };
            const std::string operatorId =
                readStringField( "operator" ).empty()
                    ? ( readStringField( "operatorId" ).empty() ? readStringField( "name" )
                                                                : readStringField( "operatorId" ) )
                    : readStringField( "operator" );
            if ( operatorId.empty() )
            {
                addError( diagnostics, PluginDiagnosticCode::ManifestMissingField,
                          "operator step '" + stepId + "' requires 'operator'",
                          "steps[].operator" );
                ok = false;
            }
        }
        if ( step.isMember( "params" ) && !step["params"].isObject() )
        {
            addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                      "step '" + stepId + "' 'params' must be an object", "steps[].params" );
            ok = false;
        }
        // #2110: both input dialects are type-checked here — the engine
        // shape ({fromStepId, fromPort, toPort}) already fails closed in
        // workflow_definition.cpp, but the UI shape ({port, source}) was
        // read by the CLI run conversion with a bare asString(). A member
        // present but non-string must be refused, never defaulted.
        if ( step.isMember( "inputs" ) )
        {
            const Json::Value &inputs = step["inputs"];
            if ( !inputs.isArray() )
            {
                addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                          "step '" + stepId + "' 'inputs' must be an array", "steps[].inputs" );
                ok = false;
            }
            else
            {
                Json::ArrayIndex inputIndex = 0;
                for ( const Json::Value &input : inputs )
                {
                    const std::string where = "step '" + stepId + "' input at index "
                                              + std::to_string( inputIndex );
                    if ( !input.isObject() )
                    {
                        addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                                  where + " must be an object", "steps[].inputs" );
                        ok = false;
                        ++inputIndex;
                        continue;
                    }
                    for ( const char *field : { "port", "source", "fromStepId", "fromPort",
                                                "toStepId", "toPort" } )
                    {
                        if ( input.isMember( field ) && !input[field].isNull()
                             && !input[field].isString() )
                        {
                            addError( diagnostics, PluginDiagnosticCode::ManifestInvalidField,
                                      where + " '" + field + "' must be a string when present",
                                      std::string( "steps[].inputs." ) + field );
                            ok = false;
                        }
                    }
                    ++inputIndex;
                }
            }
        }
    }
    return ok;
}

Json::Value migrateWorkflowDocument( const Json::Value &document, int targetVersion,
                                     PluginDiagnosticLog &diagnostics )
{
    const int currentVersion = workflowSchemaVersion( document, diagnostics );
    if ( currentVersion == 0 )
        return Json::Value( Json::nullValue );
    if ( currentVersion > targetVersion )
    {
        addError( diagnostics, PluginDiagnosticCode::ManifestUnknownVersion,
                  "cannot migrate workflow from schema_version "
                      + std::to_string( currentVersion ) + " down to "
                      + std::to_string( targetVersion ),
                  "schema_version" );
        return Json::Value( Json::nullValue );
    }
    // v1 is the baseline; upgrades append per-version steps here.
    Json::Value migrated = document;
    migrated["schema_version"] = targetVersion;
    return migrated;
}

void stampWorkflowSchemaVersion( Json::Value &document )
{
    if ( document.isObject() && !document.isMember( "schema_version" ) )
        document["schema_version"] = kWorkflowSchemaVersion;
}

} // namespace exprs
