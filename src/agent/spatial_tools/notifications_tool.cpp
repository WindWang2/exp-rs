// src/agent/spatial_tools/notifications_tool.cpp — GOAL 02 WP-C. See the
// header. In a GUI process the store is already open on the workspace
// governance DB (main_window_docks opens it); in the headless MCP process
// this tool resolves the same workspace path main.cpp uses for the
// governance store ($SICNU_MCP_WORKSPACE/.exp-rs-governance/
// mcp.governance.db, temp-dir fallback) because main.cpp sits outside this
// track's write scope.
#include "platform/portable.h"
#include "notifications_tool.h"

#include "app/notification_store.h"
#include "app/diagnostics_bundle.h"  // redactText — egress doctrine (review R2-9)

#include <json/json.h>

#include <cstdlib>
#include <filesystem>

namespace sicnu::agent::spatial_tools
{
namespace
{

/// Byte-for-byte the same resolution main.cpp performs for the headless
/// governance store (main.cpp sits outside this track's write scope, so the
/// seam is mirrored here — review R2-4): $SICNU_MCP_WORKSPACE/
/// .exp-rs-governance/mcp.governance.db, falling back to
/// <temp>/exp-rs-governance/mcp.governance.db (no dot — matches
/// QDir::temp().filePath("exp-rs-governance"); on Windows QDir::temp()
/// resolves via the same temp APIs as temp_directory_path).
std::string resolveNotificationsDbPath()
{
    // UTF-8 end to end (X-EN-04-F08): narrow getenv lossy-transcodes
    // non-ASCII workspace paths through the ANSI code page on Windows, and
    // fs::path::string() would re-encode them the same wrong way.
    const std::string workspace = sicnu::portable::envUtf8( "SICNU_MCP_WORKSPACE" );
    std::filesystem::path storeDir;
    if ( !workspace.empty() )
        storeDir = sicnu::portable::pathFromUtf8( workspace ) / ".exp-rs-governance";
    else
        storeDir = std::filesystem::temp_directory_path() / "exp-rs-governance";
    std::error_code ec;
    std::filesystem::create_directories( storeDir, ec ); // mkpath semantics
    return sicnu::portable::pathToUtf8( storeDir / "mcp.governance.db" );
}

} // namespace

std::string NotificationsTool::description() const
{
    return "List the notification center history (read-only): alerts from "
           "runtime observability thresholds, Data Doctor batch checks, "
           "retention dry-runs and Task Center failures. Supports source / "
           "severity / unacknowledged filters and a limit. Never appends, "
           "acknowledges or clears.";
}

std::vector<std::string> NotificationsTool::tags() const
{
    return { "context", "diagnostics", "notifications", "read-only" };
}

Json::Value NotificationsTool::inputSchema() const
{
    Json::Value schema;
    schema["type"] = "object";
    Json::Value properties( Json::objectValue );

    Json::Value sources;
    sources["type"] = "array";
    sources["items"]["type"] = "string";
    sources["description"] = "filter by alert source (observability, "
                             "data-doctor, retention, task-center); "
                             "empty = all";
    properties["sources"] = sources;

    Json::Value severities;
    severities["type"] = "array";
    severities["items"]["type"] = "string";
    severities["description"] = "filter by severity (info, warning, error); "
                                "empty = all";
    properties["severities"] = severities;

    Json::Value unacknowledgedOnly;
    unacknowledgedOnly["type"] = "boolean";
    unacknowledgedOnly["description"] = "only alerts not yet acknowledged";
    properties["unacknowledgedOnly"] = unacknowledgedOnly;

    Json::Value limit;
    limit["type"] = "integer";
    limit["minimum"] = 1;
    limit["maximum"] = 1000;
    limit["description"] = "most recent N alerts (default 100)";
    properties["limit"] = limit;

    schema["properties"] = properties;
    return schema;
}

Json::Value NotificationsTool::outputSchema() const
{
    Json::Value schema;
    schema["type"] = "object";
    schema["properties"]["schema"]["type"] = "string";
    schema["properties"]["store"]["type"] = "string";
    schema["properties"]["counts"]["type"] = "object";
    schema["properties"]["notifications"]["type"] = "array";
    return schema;
}

SpatialToolResult NotificationsTool::execute( const Json::Value &input )
{
    sicnu::app::NotificationStore &store = sicnu::app::NotificationStore::instance();
    if ( !store.isOpen() )
    {
        // Headless surface: follow the MCP workspace governance DB; on
        // failure the store degrades to its session memory — the listing
        // stays honest about which store served the read.
        store.open( resolveNotificationsDbPath() );
    }

    sicnu::app::NotificationFilter filter;
    if ( input.isMember( "sources" ) && input["sources"].isArray() )
    {
        for ( const Json::Value &source : input["sources"] )
            filter.sources.push_back( source.asString() );
    }
    if ( input.isMember( "severities" ) && input["severities"].isArray() )
    {
        for ( const Json::Value &severity : input["severities"] )
            filter.severities.push_back( severity.asString() );
    }
    if ( input.isMember( "unacknowledgedOnly" )
         && input["unacknowledgedOnly"].isBool() )
        filter.unacknowledgedOnly = input["unacknowledgedOnly"].asBool();
    filter.limit = 100;
    if ( input.isMember( "limit" ) )
    {
        if ( !input["limit"].isIntegral() )
            return SpatialToolResult::failure(
                "limit must be an integer in [1, 1000]", "INVALID_PARAMETER",
                "validation", false ); // review R2-19: no silent fallback
        const Json::Int64 requested = input["limit"].asInt64();
        if ( requested < 1 || requested > 1000 )
            return SpatialToolResult::failure(
                "limit must be an integer in [1, 1000]", "INVALID_PARAMETER",
                "validation", false );
        filter.limit = requested;
    }

    const std::vector<sicnu::app::NotificationRecord> rows = store.list( filter );
    const sicnu::app::NotificationStore::Counts counts = store.counts();

    Json::Value out;
    out["schema"] = "sicnu.notification-list/1";
    out["store"] = store.memoryOnly() ? "memory" : "governance-db";
    out["counts"]["total"] = static_cast<Json::Int64>( counts.total );
    out["counts"]["unacknowledged"] =
        static_cast<Json::Int64>( counts.unacknowledged );
    out["notifications"] = Json::Value( Json::arrayValue );
    for ( const sicnu::app::NotificationRecord &row : rows )
    {
        // Egress doctrine (review R2-9): the bundle redacts the same class
        // of content for humans; the agent surface — whose output can leave
        // the machine via a remote LLM — applies the identical rules.
        sicnu::app::NotificationRecord record = row;
        record.title = sicnu::app::bundle::redactText( record.title );
        record.detail = sicnu::app::bundle::redactText( record.detail );
        out["notifications"].append( record.toJson() );
    }
    return SpatialToolResult::ok( out );
}

} // namespace sicnu::agent::spatial_tools
