// src/agent/tool_catalog/surface_registry.cpp

#include "surface_registry.h"

#include "meta_protocol_tools.h"
#include "agent_tool_catalog.h"
#include "data_platform_tools.h"
#include "interaction_tool_registry.h"
#include "workspace_containment.h"
#include "../env_flag.h"

#include <QDir>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>

namespace sicnu::agent::tool_catalog {

namespace {

/// The headless rule MCP tools/list has always applied (#701): GUI-only
/// interaction entries disappear when the process has no interaction
/// registry (or lacks the view:get_state probe tool).
bool headlessHidesGuiTools()
{
    auto &registry = sicnu::agent::InteractionToolRegistry::instance();
    return registry.toolCount() == 0 || registry.findTool( "view:get_state" ) == std::nullopt;
}

bool guiOnlyCatalogEntry( const AgentTool &tool )
{
    const std::string &id = tool.name;
    return id.rfind( "view:", 0 ) == 0 || id.rfind( "roi:", 0 ) == 0
        || id.rfind( "canvas:", 0 ) == 0 || id.rfind( "layer:", 0 ) == 0
        || id.rfind( "raster:", 0 ) == 0;
}

/// The MCP allow-prefix table: the single authority for which catalog
/// families the projection exposes and tools/call accepts. Both
/// surfaceIdAllowed (the enforcement) and surfaceAllowedPrefixes (the
/// rendering, e.g. the tools/call denial message) read THIS table so the
/// rendered policy cannot drift from the enforced one.
QStringList allowedPrefixTable()
{
    return {
        QStringLiteral( "rs:" ),
        QStringLiteral( "gdal:" ),
        QStringLiteral( "gdal_tools:" ),
        QStringLiteral( "io:" ),     // geospatial I/O foundation: convert/inspect/doctor (Foundation 4.0)
        QStringLiteral( "otb:" ),
        QStringLiteral( "otb_tools:" ),
        QStringLiteral( "qgis:" ),
        QStringLiteral( "qgis_algorithms:" ),
        QStringLiteral( "opencv:" ), // operator surface uses opencv: filters
        QStringLiteral( "python:" ), // managed Python environment and script tasks
        QStringLiteral( "view:" ),   // agent interaction view tools
        QStringLiteral( "roi:" ),    // agent interaction roi tools
        QStringLiteral( "canvas:" ), // agent interaction canvas tools
        QStringLiteral( "layer:" ),  // agent interaction layer tools
        QStringLiteral( "raster:" ), // agent raster display tools
        QStringLiteral( "data:" ),   // data manager tools
        QStringLiteral( "editing:" ), // read-only editing session facts (Platform 11.0)
        QStringLiteral( "spatial:" ), // spatial inspection/catalog tools (ADR 0122)
        QStringLiteral( "layout:" ),  // cartographic layout tools (Layout Studio)
        QStringLiteral( "temporal:" ), // temporal collection discovery/preflight tools
        QStringLiteral( "cartography:" ), // MapSpec compose/preflight/repair, components, charts (ADR 0127/0128)
        QStringLiteral( "style:" ),       // declarative StyleSpec list/describe/apply (cartography module)
        QStringLiteral( "template:" ),    // map template search/describe/validate/preview (cartography module)
        QStringLiteral( "solution:" ),    // Platform 5.0 solution knowledge: search/describe/validate/instantiate
        QStringLiteral( "symbology:" ),   // structured symbology apply/rollback (ADR 0128)
        QStringLiteral( "workflow:" ),    // static workflow preflight (ADR 0128)
        QStringLiteral( "workbench:" ),   // workbench context projection (read-only, 10.0)
        QStringLiteral( "workspace:" ),   // workspace command/undo tools (ADR 0128)
        QStringLiteral( "project:" ),     // workspace governance summary/search/health (Platform 3.0)
        QStringLiteral( "asset:" ),       // governed asset inspect/validate/relink (Platform 3.0)
        QStringLiteral( "collection:" ),  // governed datasets + smart collections (Platform 3.0)
        QStringLiteral( "lineage:" ),     // transitive lineage queries (Platform 3.0)
        QStringLiteral( "result:" ),      // governed result records (Platform 3.0)
        QStringLiteral( "run:" ),         // workflow run comparison (Platform 3.0)
        QStringLiteral( "harness:" ),     // Harness 4.0: taxonomy/manifest/preflight/plan/verify/recipe
        QStringLiteral( "mission:" ),     // mission context/timeline/advance (Workbench 12.0)
        QStringLiteral( "explain:" ),     // why-this-step explanations (RS14-15, exp.step_explanation.v1)
    };
}

} // namespace

std::vector<SurfaceTool> collectSurfaceTools( const SurfaceQuery &query )
{
    std::vector<SurfaceTool> tools;

    for ( const meta_protocol::MetaToolDef &def : meta_protocol::defs() )
    {
        SurfaceTool tool;
        tool.name = def.name;
        tool.description = def.description;
        tool.family = "meta";
        tool.source = SurfaceToolSource::MetaProtocol;
        tool.inputSchema = meta_protocol::schema( def );
        tools.push_back( std::move( tool ) );
    }

    for ( const auto &def : sicnu::agent::dataPlatformToolDefs() )
    {
        SurfaceTool tool;
        tool.name = def.name;
        tool.description = def.description;
        tool.family = surfaceToolFamily( def.name );
        tool.source = SurfaceToolSource::DataPlatform;
        Json::Value schema = Json::Value( Json::objectValue );
        schema["type"] = "object";
        Json::Value properties = Json::Value( Json::objectValue );
        Json::Value required = Json::Value( Json::arrayValue );
        for ( const auto &input : def.inputs )
        {
            Json::Value prop = Json::Value( Json::objectValue );
            prop["type"] = input.type;
            prop["description"] = input.description;
            properties[input.name] = prop;
            if ( input.required )
                required.append( input.name );
        }
        schema["properties"] = properties;
        if ( !required.empty() )
            schema["required"] = required;
        tool.inputSchema = std::move( schema );
        tools.push_back( std::move( tool ) );
    }

    // NOTE: the catalog singleton self-initializes in its constructor —
    // deliberately NOT re-initialized here: initializeDefaults() wipes
    // runtime custom tools, and the projection must be a read-only view.

    for ( const auto &catalogTool : AgentToolCatalog::instance().listTools() )
    {
        const QString id = QString::fromStdString( catalogTool.name );
        if ( !surfaceIdAllowed( id, nullptr ) )
            continue;
        if ( !query.includeGuiOnly && headlessHidesCatalogTool( catalogTool ) )
            continue;
        SurfaceTool tool;
        tool.name = catalogTool.name;
        tool.description = catalogTool.description;
        tool.family = surfaceToolFamily( catalogTool.name );
        tool.source = SurfaceToolSource::Catalog;
        // Same authority as get_tool_schema and the exports: the NORMALIZED
        // schema. Emitting the raw inputSchema here made tools/list disagree
        // with get_tool_schema for every tool whose registered schema wasn't
        // already in normalized shape (R18-C C01). Malformed registrations
        // keep the raw value — normalizedInputSchema() would throw, and the
        // projection is a read-only view that must not fail the listing.
        try
        {
            tool.inputSchema = catalogTool.normalizedInputSchema();
        }
        catch ( const std::invalid_argument & )
        {
            tool.inputSchema = catalogTool.inputSchema;
        }
        tools.push_back( std::move( tool ) );
    }
    return tools;
}

std::optional<SurfaceTool> findSurfaceTool( const std::string &name, const SurfaceQuery &query )
{
    for ( SurfaceTool &tool : collectSurfaceTools( query ) )
    {
        if ( tool.name == name )
            return tool;
    }
    return std::nullopt;
}

std::string surfaceToolFamily( const std::string &name )
{
    const auto colon = name.find( ':' );
    if ( colon == std::string::npos )
        return "meta";
    return name.substr( 0, colon );
}

std::vector<std::string> surfaceFamilies( const SurfaceQuery &query )
{
    std::vector<std::string> families;
    for ( const SurfaceTool &tool : collectSurfaceTools( query ) )
        families.push_back( tool.family );
    std::sort( families.begin(), families.end() );
    families.erase( std::unique( families.begin(), families.end() ), families.end() );
    return families;
}

bool surfaceIdAllowed( const QString &id, bool *isCustomTools )
{
    if ( isCustomTools )
        *isCustomTools = false;

    QString checkId = id;
    if ( checkId.startsWith( QStringLiteral( "processing:" ) ) )
    {
        checkId = checkId.mid( 11 );
    }

    static const QStringList kAllowed = allowedPrefixTable();
    for ( const QString &prefix : kAllowed )
    {
        if ( checkId.startsWith( prefix ) )
            return true;
    }
    if ( id.startsWith( QStringLiteral( "custom_tools:" ) ) )
    {
        if ( isCustomTools )
            *isCustomTools = true;
        return false;
    }
    return false;
}

QStringList surfaceAllowedPrefixes()
{
    return allowedPrefixTable();
}

bool headlessHidesCatalogTool( const AgentTool &tool )
{
    if ( !headlessHidesGuiTools() )
        return false;
    if ( tool.category != ToolCategory::Interaction )
        return false;
    if ( !guiOnlyCatalogEntry( tool ) )
        return false;
    return !sicnu::agent::InteractionToolRegistry::instance().hasTool( tool.name );
}

bool surfacePathOutsideWorkspace( const QString &pathValue, const QString &workspaceRoot,
                                  QString *detail )
{
    // The policy itself lives in workspace_containment.h so the CLI pipeline
    // runner (compiled without sicnu_agent) enforces byte-for-byte the same
    // rule: weakly-canonical symlink resolution, URL-scheme restriction and
    // fail-closed roots (review P1-3/P1-4).
    return containment::pathOutsideWorkspace( pathValue, workspaceRoot, detail );
}

} // namespace sicnu::agent::tool_catalog
