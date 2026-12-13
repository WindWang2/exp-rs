/***************************************************************************
 * exprs/plugin_manifest.cpp
 ***************************************************************************/
#include "exprs/plugin_manifest.h"

#include "platform/portable.h"

#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace exprs {

namespace {
std::string requireString( const Json::Value &object, const char *key, std::string &error )
{
    const Json::Value &value = object[key];
    if ( !value.isString() || value.asString().empty() )
    {
        if ( error.empty() )
            error = std::string( "field '" ) + key + "' must be a non-empty string";
        return {};
    }
    return value.asString();
}

/// Reads an optional top-level string field with a TYPE-CHECKED cast (issue
/// #1038): JsonCpp asString() throws LogicError on wrong-typed values, and
/// that exception used to escape discovery/startup instead of producing a
/// typed diagnostic. Absent fields leave @p target untouched.
bool readOptionalString( const Json::Value &object, const char *field, std::string &target,
                         PluginDiagnostic &error )
{
    if ( !object.isMember( field ) )
        return true;
    const Json::Value &value = object[ field ];
    if ( !value.isString() )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidField;
        error.field = field;
        error.message = std::string( "field '" ) + field + "' must be a string";
        return false;
    }
    target = value.asString();
    return true;
}

/// Optional boolean. Absent leaves @p target (the struct default) unchanged.
/// A present non-bool must not be read: asBool() throws LogicError on a
/// string, number, array, or object (same gate as "required").
bool readOptionalBool( const Json::Value &object, const char *field, bool &target,
                       std::string &error )
{
    if ( !object.isMember( field ) )
        return true;
    const Json::Value &value = object[ field ];
    if ( !value.isBool() )
    {
        error = std::string( "'" ) + field + "' must be a boolean";
        return false;
    }
    target = value.asBool();
    return true;
}
} // namespace

// ---------------------------------------------------------------------------
// ManifestPort
// ---------------------------------------------------------------------------
Json::Value ManifestPort::toJson() const
{
    Json::Value json( Json::objectValue );
    json["name"] = name;
    json["type"] = type;
    json["required"] = required;
    if ( !description.empty() )
        json["description"] = description;
    if ( !defaultValue.isNull() )
        json["default"] = defaultValue;
    if ( !enumOptions.isNull() )
        json["enum"] = enumOptions;
    if ( hasMin )
        json["min"] = minValue;
    if ( hasMax )
        json["max"] = maxValue;
    if ( !fileFormat.empty() )
        json["file_format"] = fileFormat;
    return json;
}

bool ManifestPort::fromJson( const Json::Value &json, ManifestPort &out, std::string &error )
{
    if ( !json.isObject() )
    {
        error = "port entry must be an object";
        return false;
    }
    out = ManifestPort();
    out.name = requireString( json, "name", error );
    if ( out.name.empty() )
        return false;
    if ( json.isMember( "type" ) && json["type"].isString() )
        out.type = json["type"].asString();
    // "required" is a BOOLEAN field. Type-checked BEFORE the cast (same class
    // as issue #1038): json.get(key, false).asBool() returns the present value
    // when the key exists, and asBool() throws on a string/array/object — a
    // manifest with "required": "yes" must be a typed field error, not an
    // exception out of the manifest reader.
    if ( json.isMember( "required" ) )
    {
        if ( !json["required"].isBool() )
        {
            error = "'required' must be a boolean";
            return false;
        }
        out.required = json["required"].asBool();
    }
    if ( json.isMember( "description" ) && json["description"].isString() )
        out.description = json["description"].asString();
    if ( json.isMember( "default" ) )
        out.defaultValue = json["default"];
    if ( json.isMember( "enum" ) && json["enum"].isArray() )
        out.enumOptions = json["enum"];
    if ( json.isMember( "min" ) && json["min"].isNumeric() )
    {
        out.hasMin = true;
        out.minValue = json["min"].asDouble();
    }
    if ( json.isMember( "max" ) && json["max"].isNumeric() )
    {
        out.hasMax = true;
        out.maxValue = json["max"].asDouble();
    }
    if ( json.isMember( "file_format" ) && json["file_format"].isString() )
        out.fileFormat = json["file_format"].asString();
    return true;
}

// ---------------------------------------------------------------------------
// ManifestExternalTool
// ---------------------------------------------------------------------------
Json::Value ManifestExternalTool::toJson() const
{
    Json::Value json( Json::objectValue );
    Json::Value argvJson( Json::arrayValue );
    for ( const std::string &arg : argv )
        argvJson.append( arg );
    json["argv"] = argvJson;
    if ( !environment.isNull() && environment.isObject() )
        json["environment"] = environment;
    json["inherit_environment"] = inheritEnvironment;
    if ( !workingDirectoryParam.empty() )
        json["working_directory"] = workingDirectoryParam;
    json["timeout_seconds"] = timeoutSeconds;
    json["stdout_limit_bytes"] = stdoutLimitBytes;
    json["stderr_limit_bytes"] = stderrLimitBytes;
    return json;
}

bool ManifestExternalTool::fromJson( const Json::Value &json, ManifestExternalTool &out,
                                     std::string &error )
{
    if ( !json.isObject() )
    {
        error = "'external' must be an object";
        return false;
    }
    out = ManifestExternalTool();
    const Json::Value &argvJson = json["argv"];
    if ( !argvJson.isArray() || argvJson.empty() )
    {
        error = "'external.argv' must be a non-empty array";
        return false;
    }
    for ( const Json::Value &arg : argvJson )
    {
        if ( !arg.isString() )
        {
            error = "'external.argv' entries must be strings";
            return false;
        }
        out.argv.push_back( arg.asString() );
    }
    if ( json.isMember( "environment" ) )
    {
        const Json::Value &envJson = json["environment"];
        if ( !envJson.isObject() )
        {
            error = "'external.environment' must be an object";
            return false;
        }
        // #1690: validate at INGESTION what the external-process gate used
        // to catch only at spawn time — and then only by exact key match.
        // A key like "LD_PRELOAD=/x.so " splices into a different child
        // variable once the envp entry is assembled, so malformed names are
        // a typed manifest error here, not a runtime surprise. The charset
        // is the POSIX-portable env-name subset ([A-Za-z_][A-Za-z0-9_]*).
        for ( const std::string &key : envJson.getMemberNames() )
        {
            bool valid = !key.empty() && ( isalpha( static_cast<unsigned char>( key[0] ) )
                                           || key[0] == '_' );
            for ( std::size_t i = 1; valid && i < key.size(); ++i )
            {
                const char c = key[i];
                valid = isalnum( static_cast<unsigned char>( c ) ) || c == '_';
            }
            if ( !valid )
            {
                error = "'external.environment' key '" + key
                        + "' is not a valid environment variable name "
                          "([A-Za-z_][A-Za-z0-9_]*)";
                return false;
            }
        }
        out.environment = envJson;
    }
    if ( !readOptionalBool( json, "inherit_environment", out.inheritEnvironment, error ) )
        return false;
    if ( json.isMember( "working_directory" ) && json["working_directory"].isString() )
        out.workingDirectoryParam = json["working_directory"].asString();
    // swarm-review SDK-1 discipline (R28-T03 completion): isNumeric() +
    // asInt() lets a value above INT_MAX throw Json::LogicError out of the
    // sub-parser (only the whole-document catch sees it, unattributed) and
    // truncates non-integral values silently. Gate on the int domain with a
    // field-attributed message so the refusal names the offending field.
    for ( const char *field : { "timeout_seconds", "stdout_limit_bytes",
                                "stderr_limit_bytes" } )
    {
        if ( json.isMember( field ) && !json[field].isInt() )
        {
            error = std::string( "'external." ) + field + "' must be an integer";
            return false;
        }
    }
    if ( json.isMember( "timeout_seconds" ) )
    {
        out.timeoutSeconds = json["timeout_seconds"].asInt();
        // R1 consistency: a NEGATIVE declared timeout is a manifest error
        // (the old silent 3600 default masked it); absence keeps the
        // default. Zero is legal (no timeout) per external_process.
        if ( out.timeoutSeconds < 0 )
        {
            error = "'external.timeout_seconds' must not be negative";
            return false;
        }
    }
    if ( json.isMember( "stdout_limit_bytes" ) )
        out.stdoutLimitBytes = json["stdout_limit_bytes"].asInt();
    if ( json.isMember( "stderr_limit_bytes" ) )
        out.stderrLimitBytes = json["stderr_limit_bytes"].asInt();
    if ( out.stdoutLimitBytes < 0 )
        out.stdoutLimitBytes = 0;
    if ( out.stderrLimitBytes < 0 )
        out.stderrLimitBytes = 0;
    return true;
}

// ---------------------------------------------------------------------------
// ManifestOperator
// ---------------------------------------------------------------------------
Json::Value ManifestOperator::toJson() const
{
    Json::Value json( Json::objectValue );
    json["id"] = id;
    json["display_name"] = displayName;
    if ( !group.empty() )
        json["group"] = group;
    if ( !description.empty() )
        json["description"] = description;
    json["memory_policy"] = memoryPolicy;
    json["determinism_grade"] = determinismGrade;
    json["supports_cancel"] = supportsCancel;
    if ( !schema.isNull() )
        json["schema"] = schema;
    Json::Value inputsJson( Json::arrayValue );
    for ( const ManifestPort &port : inputs )
        inputsJson.append( port.toJson() );
    json["inputs"] = inputsJson;
    Json::Value outputsJson( Json::arrayValue );
    for ( const ManifestPort &port : outputs )
        outputsJson.append( port.toJson() );
    json["outputs"] = outputsJson;
    if ( !metadata.isNull() )
        json["metadata"] = metadata;
    if ( hasExternalTool )
        json["external"] = external.toJson();
    return json;
}

bool ManifestOperator::fromJson( const Json::Value &json, ManifestOperator &out, std::string &error )
{
    if ( !json.isObject() )
    {
        error = "operator entry must be an object";
        return false;
    }
    out = ManifestOperator();
    out.id = requireString( json, "id", error );
    if ( out.id.empty() )
        return false;
    out.displayName = requireString( json, "display_name", error );
    if ( out.displayName.empty() )
        return false;
    if ( json.isMember( "group" ) && json["group"].isString() )
        out.group = json["group"].asString();
    if ( json.isMember( "description" ) && json["description"].isString() )
        out.description = json["description"].asString();
    if ( json.isMember( "memory_policy" ) && json["memory_policy"].isString() )
        out.memoryPolicy = json["memory_policy"].asString();
    if ( json.isMember( "determinism_grade" ) && json["determinism_grade"].isString() )
        out.determinismGrade = json["determinism_grade"].asString();
    if ( !readOptionalBool( json, "supports_cancel", out.supportsCancel, error ) )
        return false;
    if ( json.isMember( "schema" ) )
        out.schema = json["schema"];
    if ( json.isMember( "metadata" ) )
        out.metadata = json["metadata"];
    for ( const Json::Value &portJson : json["inputs"] )
    {
        ManifestPort port;
        if ( !ManifestPort::fromJson( portJson, port, error ) )
            return false;
        out.inputs.push_back( port );
    }
    for ( const Json::Value &portJson : json["outputs"] )
    {
        ManifestPort port;
        if ( !ManifestPort::fromJson( portJson, port, error ) )
            return false;
        out.outputs.push_back( port );
    }
    if ( json.isMember( "external" ) )
    {
        out.hasExternalTool = true;
        if ( !ManifestExternalTool::fromJson( json["external"], out.external, error ) )
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Simple section structs
// ---------------------------------------------------------------------------
Json::Value ManifestDataProvider::toJson() const
{
    Json::Value json( Json::objectValue );
    json["id"] = id;
    json["display_name"] = displayName;
    if ( !description.empty() )
        json["description"] = description;
    Json::Value schemesJson( Json::arrayValue );
    for ( const std::string &scheme : schemes )
        schemesJson.append( scheme );
    json["schemes"] = schemesJson;
    if ( !capabilities.isNull() )
        json["capabilities"] = capabilities;
    return json;
}

bool ManifestDataProvider::fromJson( const Json::Value &json, ManifestDataProvider &out,
                                     std::string &error )
{
    if ( !json.isObject() )
    {
        error = "data provider entry must be an object";
        return false;
    }
    out = ManifestDataProvider();
    out.id = requireString( json, "id", error );
    if ( out.id.empty() )
        return false;
    out.displayName = requireString( json, "display_name", error );
    if ( out.displayName.empty() )
        return false;
    if ( json.isMember( "description" ) && json["description"].isString() )
        out.description = json["description"].asString();
    for ( const Json::Value &scheme : json["schemes"] )
    {
        if ( scheme.isString() )
            out.schemes.push_back( scheme.asString() );
    }
    if ( json.isMember( "capabilities" ) )
        out.capabilities = json["capabilities"];
    return true;
}

Json::Value ManifestModelRuntime::toJson() const
{
    Json::Value json( Json::objectValue );
    json["framework"] = framework;
    json["display_name"] = displayName;
    if ( !description.empty() )
        json["description"] = description;
    json["gpu"] = gpu;
    return json;
}

bool ManifestModelRuntime::fromJson( const Json::Value &json, ManifestModelRuntime &out,
                                     std::string &error )
{
    if ( !json.isObject() )
    {
        error = "model runtime entry must be an object";
        return false;
    }
    out = ManifestModelRuntime();
    out.framework = requireString( json, "framework", error );
    if ( out.framework.empty() )
        return false;
    out.displayName = requireString( json, "display_name", error );
    if ( out.displayName.empty() )
        return false;
    if ( json.isMember( "description" ) && json["description"].isString() )
        out.description = json["description"].asString();
    if ( !readOptionalBool( json, "gpu", out.gpu, error ) )
        return false;
    return true;
}

Json::Value ManifestAgentTool::toJson() const
{
    Json::Value json( Json::objectValue );
    json["id"] = id;
    json["display_name"] = displayName;
    if ( !category.empty() )
        json["category"] = category;
    if ( !description.empty() )
        json["description"] = description;
    json["input_schema"] = inputSchema;
    if ( !outputSchema.isNull() )
        json["output_schema"] = outputSchema;
    return json;
}

bool ManifestAgentTool::fromJson( const Json::Value &json, ManifestAgentTool &out,
                                  std::string &error )
{
    if ( !json.isObject() )
    {
        error = "agent tool entry must be an object";
        return false;
    }
    out = ManifestAgentTool();
    out.id = requireString( json, "id", error );
    if ( out.id.empty() )
        return false;
    out.displayName = requireString( json, "display_name", error );
    if ( out.displayName.empty() )
        return false;
    if ( json.isMember( "category" ) && json["category"].isString() )
        out.category = json["category"].asString();
    if ( json.isMember( "description" ) && json["description"].isString() )
        out.description = json["description"].asString();
    if ( json.isMember( "input_schema" ) && json["input_schema"].isObject() )
        out.inputSchema = json["input_schema"];
    if ( json.isMember( "output_schema" ) && json["output_schema"].isObject() )
        out.outputSchema = json["output_schema"];
    if ( out.inputSchema.isNull() )
    {
        error = "agent tool '" + out.id + "' requires an object 'input_schema'";
        return false;
    }
    return true;
}

Json::Value ManifestUi::toJson() const
{
    Json::Value json( Json::objectValue );
    json["dock"] = dock;
    json["menu_actions"] = menuActions;
    json["settings_page"] = settingsPage;
    if ( !dockTitle.empty() )
        json["dock_title"] = dockTitle;
    if ( !settingsPageTitle.empty() )
        json["settings_page_title"] = settingsPageTitle;
    return json;
}

bool ManifestUi::fromJson( const Json::Value &json, ManifestUi &out, std::string &error )
{
    if ( !json.isObject() )
    {
        error = "'ui' must be an object";
        return false;
    }
    out = ManifestUi();
    if ( !readOptionalBool( json, "dock", out.dock, error )
         || !readOptionalBool( json, "menu_actions", out.menuActions, error )
         || !readOptionalBool( json, "settings_page", out.settingsPage, error ) )
        return false;
    if ( json.isMember( "dock_title" ) && json["dock_title"].isString() )
        out.dockTitle = json["dock_title"].asString();
    if ( json.isMember( "settings_page_title" ) && json["settings_page_title"].isString() )
        out.settingsPageTitle = json["settings_page_title"].asString();
    return true;
}

Json::Value ManifestCartography::toJson() const
{
    Json::Value json( Json::objectValue );
    json["layout_items"] = layoutItems;
    json["layout_item_ids"] = layoutItemIds;
    return json;
}

bool ManifestCartography::fromJson( const Json::Value &json, ManifestCartography &out,
                                    std::string &error )
{
    if ( !json.isObject() )
    {
        error = "'cartography' must be an object";
        return false;
    }
    out = ManifestCartography();
    if ( !readOptionalBool( json, "layout_items", out.layoutItems, error ) )
        return false;
    if ( json.isMember( "layout_item_ids" ) )
        out.layoutItemIds = json["layout_item_ids"];
    return true;
}

Json::Value ManifestPythonSection::toJson() const
{
    Json::Value json( Json::objectValue );
    json["module"] = module;
    if ( !package.empty() )
        json["package"] = package;
    return json;
}

bool ManifestPythonSection::fromJson( const Json::Value &json, ManifestPythonSection &out,
                                      std::string &error )
{
    if ( !json.isObject() )
    {
        error = "'python' must be an object";
        return false;
    }
    out = ManifestPythonSection();
    out.module = requireString( json, "module", error );
    if ( out.module.empty() )
        return false;
    if ( json.isMember( "package" ) && json["package"].isString() )
        out.package = json["package"].asString();
    return true;
}

// ---------------------------------------------------------------------------
// PluginManifest
// ---------------------------------------------------------------------------
std::string entrypointKindName( PluginEntrypointKind kind )
{
    switch ( kind )
    {
    case PluginEntrypointKind::Native:
        return "native";
    case PluginEntrypointKind::Python:
        return "python";
    case PluginEntrypointKind::Manifest:
        return "manifest";
    }
    return "native";
}

bool entrypointKindFromName( const std::string &name, PluginEntrypointKind &out )
{
    if ( name == "native" )
    {
        out = PluginEntrypointKind::Native;
        return true;
    }
    if ( name == "python" )
    {
        out = PluginEntrypointKind::Python;
        return true;
    }
    if ( name == "manifest" )
    {
        out = PluginEntrypointKind::Manifest;
        return true;
    }
    return false;
}

std::string pluginRuntimeKindName( PluginRuntimeKind kind )
{
    switch ( kind )
    {
    case PluginRuntimeKind::InProcess:
        return "in-process";
    case PluginRuntimeKind::HostProcess:
        return "host-process";
    }
    return "in-process";
}

bool pluginRuntimeKindFromName( const std::string &name, PluginRuntimeKind &out )
{
    if ( name == "in-process" )
        out = PluginRuntimeKind::InProcess;
    else if ( name == "host-process" )
        out = PluginRuntimeKind::HostProcess;
    else
        return false;
    return true;
}

bool PluginManifest::hasCapability( const std::string &capability ) const
{
    for ( const std::string &entry : capabilities )
    {
        if ( entry == capability )
            return true;
    }
    return false;
}

Json::Value PluginManifest::permissionsToJson() const
{
    Json::Value array( Json::arrayValue );
    for ( PluginPermission permission : permissions )
        array.append( pluginPermissionName( permission ) );
    return array;
}

Json::Value PluginManifest::toJson() const
{
    Json::Value json( Json::objectValue );
    json["manifest_version"] = manifestVersion;
    json["id"] = id;
    json["name"] = name;
    json["version"] = version;
    json["api_version"] = apiVersion;
    json["abi_version"] = abiVersion;
    if ( !minHostApi.empty() )
        json["min_host_api"] = minHostApi;
    if ( !maxHostApi.empty() )
        json["max_host_api"] = maxHostApi;
    // Structured declarations round-trip too: the discovery index, the
    // record snapshot and the host-process worker's load params all travel
    // through toJson(), and losing them silently disabled the capability
    // surfaces they carry (access/quotas, isolation 5.0+).
    if ( !access.isNull() )
        json["access"] = access;
    if ( !quotas.isNull() )
        json["quotas"] = quotas;
    if ( !conformance.isNull() )
        json["conformance"] = conformance;
    if ( !package.isNull() )
        json["package"] = package;
    if ( !description.empty() )
        json["description"] = description;
    if ( !vendor.empty() )
        json["vendor"] = vendor;
    if ( !license.empty() )
        json["license"] = license;
    if ( !platforms.empty() )
    {
        Json::Value platformsJson( Json::arrayValue );
        for ( const std::string &platform : platforms )
            platformsJson.append( platform );
        json["platforms"] = platformsJson;
    }
    if ( !entrypoint.empty() )
        json["entrypoint"] = entrypoint;
    json["entrypoint_kind"] = entrypointKindName( entrypointKind );
    // Round-trip the hosting strategy: the discovery index and the
    // host-process worker's load params serialize through this method; a
    // dropped "runtime" silently demoted host-process plugins to
    // in-process on every cache hit (the fixture crash-in-CLI bug class).
    json["runtime"] = ( runtimeUnknown && !runtimeDeclared.empty() )
                        ? runtimeDeclared
                        : pluginRuntimeKindName( runtime );
    // Project the python section whenever it carries content — the parser
    // reads it regardless of entrypoint kind, so a native plugin with an
    // auxiliary python payload must survive a round trip (found by the 9.0
    // completeness walk; the kind-only guard silently dropped it).
    if ( entrypointKind == PluginEntrypointKind::Python || !python.module.empty()
         || !python.package.empty() )
        json["python"] = python.toJson();
    Json::Value caps( Json::arrayValue );
    for ( const std::string &capability : capabilities )
        caps.append( capability );
    json["capabilities"] = caps;
    json["permissions"] = permissionsToJson();
    if ( !dependencies.empty() )
    {
        Json::Value deps( Json::arrayValue );
        for ( const std::string &dependency : dependencies )
            deps.append( dependency );
        json["dependencies"] = deps;
    }
    Json::Value operatorsJson( Json::arrayValue );
    for ( const ManifestOperator &op : operators )
        operatorsJson.append( op.toJson() );
    json["operators"] = operatorsJson;
    if ( !dataProviders.empty() )
    {
        Json::Value providers( Json::arrayValue );
        for ( const ManifestDataProvider &provider : dataProviders )
            providers.append( provider.toJson() );
        json["data_providers"] = providers;
    }
    if ( !modelRuntimes.empty() )
    {
        Json::Value runtimes( Json::arrayValue );
        for ( const ManifestModelRuntime &runtime : modelRuntimes )
            runtimes.append( runtime.toJson() );
        json["model_runtimes"] = runtimes;
    }
    if ( !agentTools.empty() )
    {
        Json::Value tools( Json::arrayValue );
        for ( const ManifestAgentTool &tool : agentTools )
            tools.append( tool.toJson() );
        json["agent_tools"] = tools;
    }
    if ( hasUi )
        json["ui"] = ui.toJson();
    if ( hasCartography )
        json["cartography"] = cartography.toJson();
    return json;
}

namespace {
/// Body of PluginManifest::fromJson, split out so the public entry point can
/// convert any residual JsonCpp type error into a typed diagnostic (issue
/// #1038: a malformed manifest must never throw through discovery/startup).
bool parsePluginManifestObject( const Json::Value &json, PluginManifest &out,
                                PluginDiagnostic &error )
{
    if ( !json.isObject() )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidJson;
        error.message = "manifest root must be a JSON object";
        return false;
    }
    out = PluginManifest();
    // Every top-level field is TYPE-CHECKED before its cast (issue #1038):
    // `"manifest_version": "1"` or `"id": [...]` used to throw out of
    // PluginDiscovery::scan() and kill the application at startup/refresh.
    // swarm-review SDK-1: isInt() — not just isIntegral() — is required before
    // asInt(): isIntegral() accepts values above INT_MAX (e.g. 4294967296), and
    // jsoncpp's asInt() THROWS Json::LogicError on those, escaping the catch
    // below (which only guards a sub-parser throwing) into discovery/startup.
    // The gate must sit on the int domain so both asInt() sites below are safe.
    if ( json.isMember( "manifest_version" ) && !json["manifest_version"].isInt() )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidField;
        error.field = "manifest_version";
        error.message = "manifest_version must be an integer";
        return false;
    }
    if ( json.isMember( "abi_version" ) && !json["abi_version"].isInt() )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidField;
        error.field = "abi_version";
        error.message = "abi_version must be an integer";
        return false;
    }
    out.manifestVersion = json.get( "manifest_version", 0 ).asInt();
    out.abiVersion = json.get( "abi_version", 0 ).asInt();
    if ( !readOptionalString( json, "id", out.id, error )
         || !readOptionalString( json, "name", out.name, error )
         || !readOptionalString( json, "version", out.version, error )
         || !readOptionalString( json, "api_version", out.apiVersion, error )
         || !readOptionalString( json, "min_host_api", out.minHostApi, error )
         || !readOptionalString( json, "max_host_api", out.maxHostApi, error )
         || !readOptionalString( json, "description", out.description, error )
         || !readOptionalString( json, "vendor", out.vendor, error )
         || !readOptionalString( json, "license", out.license, error )
         || !readOptionalString( json, "entrypoint", out.entrypoint, error ) )
        return false;
    for ( const Json::Value &platform : json["platforms"] )
    {
        if ( platform.isString() )
            out.platforms.push_back( platform.asString() );
    }
    std::string kindName = "native";
    if ( !readOptionalString( json, "entrypoint_kind", kindName, error ) )
        return false;
    if ( !entrypointKindFromName( kindName, out.entrypointKind ) )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidField;
        error.field = "entrypoint_kind";
        error.message = "unknown entrypoint_kind '" + kindName + "'";
        return false;
    }
    if ( json.isMember( "python" ) )
    {
        std::string pythonError;
        if ( !ManifestPythonSection::fromJson( json["python"], out.python, pythonError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidField;
            error.field = "python";
            error.message = pythonError;
            return false;
        }
    }
    for ( const Json::Value &capability : json["capabilities"] )
    {
        if ( capability.isString() )
            out.capabilities.push_back( capability.asString() );
    }
    std::string runtimeName = "in-process";
    if ( !readOptionalString( json, "runtime", runtimeName, error ) )
        return false;
    if ( !pluginRuntimeKindFromName( runtimeName, out.runtime ) )
    {
        // Lenient here (forward compatibility); the validator refuses unknown
        // runtime values strictly so a load never guesses.
        out.runtime = PluginRuntimeKind::InProcess;
        out.runtimeUnknown = true;
        out.runtimeDeclared = runtimeName;
        out.warnings.push_back( "unknown runtime '" + runtimeName + "'; loaded in-process" );
    }
    if ( json.isMember( "access" ) )
        out.access = json["access"];
    if ( json.isMember( "quotas" ) )
        out.quotas = json["quotas"];
    if ( json.isMember( "conformance" ) && json["conformance"].isObject() )
        out.conformance = json["conformance"];
    if ( json.isMember( "package" ) && json["package"].isObject() )
        out.package = json["package"];
    out.permissions = parsePermissions( json["permissions"], out.warnings );
    for ( const Json::Value &dependency : json["dependencies"] )
    {
        if ( dependency.isString() )
            out.dependencies.push_back( dependency.asString() );
    }
    for ( const Json::Value &opJson : json["operators"] )
    {
        std::string opError;
        ManifestOperator op;
        if ( !ManifestOperator::fromJson( opJson, op, opError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidField;
            error.field = "operators";
            error.message = opError;
            return false;
        }
        out.operators.push_back( std::move( op ) );
    }
    for ( const Json::Value &providerJson : json["data_providers"] )
    {
        std::string providerError;
        ManifestDataProvider provider;
        if ( !ManifestDataProvider::fromJson( providerJson, provider, providerError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidField;
            error.field = "data_providers";
            error.message = providerError;
            return false;
        }
        out.dataProviders.push_back( std::move( provider ) );
    }
    for ( const Json::Value &runtimeJson : json["model_runtimes"] )
    {
        std::string runtimeError;
        ManifestModelRuntime runtime;
        if ( !ManifestModelRuntime::fromJson( runtimeJson, runtime, runtimeError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidField;
            error.field = "model_runtimes";
            error.message = runtimeError;
            return false;
        }
        out.modelRuntimes.push_back( std::move( runtime ) );
    }
    for ( const Json::Value &toolJson : json["agent_tools"] )
    {
        std::string toolError;
        ManifestAgentTool tool;
        if ( !ManifestAgentTool::fromJson( toolJson, tool, toolError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidField;
            error.field = "agent_tools";
            error.message = toolError;
            return false;
        }
        out.agentTools.push_back( std::move( tool ) );
    }
    if ( json.isMember( "ui" ) )
    {
        std::string uiError;
        if ( !ManifestUi::fromJson( json["ui"], out.ui, uiError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidField;
            error.field = "ui";
            error.message = uiError;
            return false;
        }
        out.hasUi = true;
    }
    if ( json.isMember( "cartography" ) )
    {
        std::string cartographyError;
        if ( !ManifestCartography::fromJson( json["cartography"], out.cartography, cartographyError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidField;
            error.field = "cartography";
            error.message = cartographyError;
            return false;
        }
        out.hasCartography = true;
    }
    return true;
}
} // namespace

bool PluginManifest::fromJson( const Json::Value &json, PluginManifest &out,
                               PluginDiagnostic &error )
{
    // Totality boundary (issue #1038): every explicitly type-checked field
    // fails typed above; this catch converts any residual JsonCpp type error
    // (a sub-parser slipping on hostile input) into a typed diagnostic
    // instead of an exception escaping into discovery/startup.
    try
    {
        return parsePluginManifestObject( json, out, error );
    }
    catch ( const Json::Exception &exception )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidJson;
        error.message = std::string( "manifest value has the wrong type: " )
                        + exception.what();
        return false;
    }
}

bool loadManifestFromFile( const std::string &manifestPath, PluginManifest &out,
                           PluginDiagnostic &error )
{
    error = PluginDiagnostic{};
    error.file = manifestPath;
    // The whole document is untrusted input. Bound it before streaming into
    // memory; stackLimit alone only constrains nesting, not bad_alloc-size
    // payloads planted in a plugin directory.
    std::error_code sizeError;
    const std::uintmax_t manifestBytes =
        std::filesystem::file_size( sicnu::portable::pathFromUtf8( manifestPath ), sizeError );
    if ( sizeError || manifestBytes > 1024 * 1024 )
    {
        error.code = PluginDiagnosticCode::ManifestUnreadable;
        error.message = "manifest file is unreadable or exceeds 1 MiB";
        return false;
    }
    std::ifstream input( sicnu::portable::pathFromUtf8( manifestPath ) );
    if ( !input )
    {
        error.code = PluginDiagnosticCode::ManifestUnreadable;
        error.message = "cannot open manifest file";
        return false;
    }
    std::string document;
    char chunk[8192];
    while ( input && document.size() <= 1024 * 1024 )
    {
        input.read( chunk, sizeof( chunk ) );
        document.append( chunk, static_cast<size_t>( input.gcount() ) );
    }
    if ( input.bad() || document.size() > 1024 * 1024 )
    {
        error.code = PluginDiagnosticCode::ManifestUnreadable;
        error.message = "manifest file is unreadable or exceeds 1 MiB";
        return false;
    }
    Json::Value root;
    // The manifest is file content from a plugin package: untrusted. The
    // legacy Json::Reader cannot bound its own recursion (a ~40 KB manifest
    // nested 20k levels deep stack-overflows the caller), so the parse goes
    // through the bounded Char reader with an explicit stackLimit — the
    // manifest contract is shallow, so 64 levels is far above any real one.
    Json::CharReaderBuilder builder;
    // allowComments keeps the legacy Json::Reader grammar (manifests may
    // carry // comments); stackLimit closes the unbounded-recursion defect.
    builder[ "allowComments" ] = true;
    builder[ "stackLimit" ] = 128;
    std::string parseError;
    const std::unique_ptr<Json::CharReader> reader( builder.newCharReader() );
    // Guarded: the reader THROWS when the depth bound is exceeded, and a
    // manifest is untrusted file content — the refusal has to be typed.
    try
    {
        if ( !reader->parse( document.data(), document.data() + document.size(), &root,
                             &parseError ) )
        {
            error.code = PluginDiagnosticCode::ManifestInvalidJson;
            error.message = "invalid JSON: " + parseError;
            return false;
        }
    }
    catch ( const Json::Exception &exception )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidJson;
        error.message = std::string( "invalid JSON: " ) + exception.what();
        return false;
    }
    // A manifest root that is not an object (array, string, number, bool) is
    // a typed JSON error: jsoncpp's isMember()/find() THROW on non-object
    // roots, so the shape is checked before any member access (#1038's class),
    // and the check sits after the parse guard so the message stays coherent.
    if ( !root.isObject() )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidJson;
        error.message = "manifest root must be a JSON object";
        return false;
    }
    // Type-checked BEFORE the cast (issue #1038): a wrong-typed version must
    // be a typed field error, not an exception out of discovery.
    // swarm-review SDK-1: isInt() — not isIntegral() — so a manifest_version
    // above INT_MAX (e.g. 4294967296) is a typed field error instead of a
    // Json::LogicError thrown by the asInt() calls below (#1038 totality).
    if ( root.isMember( "manifest_version" ) && !root["manifest_version"].isInt() )
    {
        error.code = PluginDiagnosticCode::ManifestInvalidField;
        error.field = "manifest_version";
        error.message = "manifest_version must be an integer";
        return false;
    }
    if ( root.isMember( "manifest_version" ) && root["manifest_version"].asInt() != 1 )
    {
        error.code = PluginDiagnosticCode::ManifestUnknownVersion;
        error.field = "manifest_version";
        error.message = "unsupported manifest_version "
                        + std::to_string( root["manifest_version"].asInt() )
                        + " (this host understands 1)";
        return false;
    }
    if ( !PluginManifest::fromJson( root, out, error ) )
        return false;
    error.pluginId = out.id;
    return true;
}

} // namespace exprs
