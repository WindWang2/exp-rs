// src/agent/harness/harness_tools.cpp
#include "harness_tools.h"

#include "agent/tool_catalog/agent_tool_catalog.h"
#include "contracts/spatial_contracts.h"
#include "harness_error.h"
#include "tool_manifest.h"
#include "tool_taxonomy.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace sicnu::agent::harness {

using namespace sicnu::agent::spatial_tools;

namespace {

Json::Value objectSchema( Json::Value properties, Json::Value required )
{
  Json::Value schema( Json::objectValue );
  schema["type"] = "object";
  schema["properties"] = std::move( properties );
  if ( required.isArray() && !required.empty() )
    schema["required"] = std::move( required );
  return schema;
}

// asInt() throws when a numeric value is outside [INT_MIN, INT_MAX].
// isInt() is the safe guard. An in-range fraction is not isInt(); asInt()
// truncates it toward zero.
bool fitsTruncatedInt( const Json::Value &value, int &out )
{
  if ( value.isInt() )
  {
    out = value.asInt();
    return true;
  }
  if ( !value.isNumeric() )
    return false;
  const double number = value.asDouble();
  if ( !std::isfinite( number )
       || number < static_cast<double>( std::numeric_limits<int>::min() )
       || number > static_cast<double>( std::numeric_limits<int>::max() ) )
    return false;
  out = value.asInt();
  return true;
}

/// manifestForToolId enriched with the catalog entry's AgentMetadata when the
/// id belongs to a Processing tool — operators declare their resources in
/// code, and this is where those declarations reach the agent surface.
ToolManifest manifestForCatalogTool( const std::string &toolId )
{
  ToolManifest manifest = manifestForToolId( toolId );
  const auto tool = sicnu::agent::tool_catalog::AgentToolCatalog::instance().findTool( toolId );
  if ( !tool )
    return manifest;

  const auto &meta = tool->agentMetadata;
  if ( !meta.memoryPolicy.empty() )
    manifest.memoryPolicy = meta.memoryPolicy;
  if ( !meta.determinismGrade.empty() )
    manifest.determinismGrade = meta.determinismGrade;
  if ( !meta.costClass.empty() )
    manifest.costClass = meta.costClass;
  manifest.largeRasterSafe = meta.largeRasterSafe;
  manifest.gpuAccelerated = meta.gpuAccelerated;
  manifest.producesProvenance = manifest.producesProvenance || meta.producesProvenance;
  manifest.cancellable = manifest.cancellable || meta.supportsCancellation;
  manifest.sideEffects = manifest.sideEffects || meta.sideEffects;
  manifest.idempotent = !manifest.sideEffects && meta.idempotent;
  for ( const std::string &prerequisite : meta.prerequisites )
    manifest.preconditions.push_back( { "declared", prerequisite } );
  return manifest;
}

class ToolManifestTool final : public SpatialTool
{
  public:
    std::string name() const override { return "harness:tool_manifest"; }
    std::string displayName() const override { return "Harness Tool Manifest"; }
    std::string description() const override
    {
      return "Returns the canonical harness manifest for catalog tools: taxonomy "
             "classification (domain.action), risk class, side effects, resource "
             "hints, cancellability, preconditions, and expected artifacts. One "
             "page per call (default 50, max 100); pass tool_id for a single tool. "
             "Staged discovery contract: search_tools -> get_tool_schema -> "
             "harness:tool_manifest -> invoke.";
    }
    std::vector<std::string> tags() const override { return { "harness", "catalog", "risk", "taxonomy" }; }

    Json::Value inputSchema() const override
    {
      Json::Value props( Json::objectValue );
      Json::Value toolId( Json::objectValue );
      toolId["type"] = "string";
      toolId["description"] = "Exact tool id (e.g. rs:ndvi, spatial:raster_inspect).";
      props["tool_id"] = toolId;
      Json::Value limit( Json::objectValue );
      limit["type"] = "integer";
      limit["description"] = "Page size for catalog-wide listing (default 50, max 100).";
      props["limit"] = limit;
      Json::Value offset( Json::objectValue );
      offset["type"] = "integer";
      offset["description"] = "Pagination offset.";
      props["offset"] = offset;
      Json::Value required( Json::arrayValue );
      return objectSchema( std::move( props ), std::move( required ) );
    }

    Json::Value outputSchema() const override
    {
      Json::Value props( Json::objectValue );
      props["tools"] = Json::Value( Json::arrayValue );
      props["total"] = Json::Value( Json::objectValue );
      return objectSchema( std::move( props ), Json::Value() );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
      const auto &catalog = sicnu::agent::tool_catalog::AgentToolCatalog::instance();
      if ( input.isMember( "tool_id" ) )
      {
        if ( !input["tool_id"].isString() )
          return SpatialToolResult::failure( "tool_id must be a string",
                                             error_codes::kInvalidParameter, "validation" );
        const std::string toolId = input["tool_id"].asString();
        if ( !catalog.findTool( toolId ) )
        {
          return SpatialToolResult::failure( "Unknown tool id: " + toolId,
                                             error_codes::kToolNotFound, "validation" );
        }
        Json::Value out( Json::objectValue );
        out["tool"] = manifestForCatalogTool( toolId ).toJson();
        return SpatialToolResult::ok( std::move( out ) );
      }

      auto tools = catalog.listTools();
      std::sort( tools.begin(), tools.end(),
                 []( const auto &a, const auto &b ) { return a.name < b.name; } );
      Json::Value items( Json::arrayValue );
      for ( const auto &tool : tools )
      {
        Json::Value entry( Json::objectValue );
        entry["tool_id"] = tool.name;
        items.append( std::move( entry ) );
      }
      int limit = 50;
      if ( input.isMember( "limit" ) && input["limit"].isNumeric() )
      {
        int parsed = 0;
        if ( fitsTruncatedInt( input["limit"], parsed ) )
          limit = std::clamp( parsed, 1, 100 );
      }
      int offset = 0;
      if ( input.isMember( "offset" ) && input["offset"].isNumeric() )
      {
        int parsed = 0;
        if ( fitsTruncatedInt( input["offset"], parsed ) )
          offset = std::max( 0, parsed );
      }

      // F-S-agent-harness-04-01 (#2163): the list used to be sliced by offset
      // here AND by paginate() again — offset>0 pages came back empty and
      // total was the page size. Build the bounded full manifest list (the
      // catalog is the registered tool set, dozens of entries) and paginate
      // exactly once so total/next_offset describe the whole catalog.
      Json::Value manifests( Json::arrayValue );
      for ( const auto &tool : tools )
      {
        Json::Value entry( Json::objectValue );
        entry["tool_id"] = tool.name;
        entry["manifest"] = manifestForCatalogTool( tool.name ).toJson();
        manifests.append( std::move( entry ) );
      }
      Json::Value out = sicnu::agent::contracts::paginate( manifests, offset, limit );
      return SpatialToolResult::ok( std::move( out ) );
    }
};

class ErrorCodesTool final : public SpatialTool
{
  public:
    std::string name() const override { return "harness:error_codes"; }
    std::string displayName() const override { return "Harness Error Taxonomy"; }
    std::string description() const override
    {
      return "Lists the stable harness error taxonomy: every code with its "
             "category, retry class, recoverability, and the closed risk-class "
             "vocabulary. Read this once to interpret any harness failure "
             "without parsing log text.";
    }
    std::vector<std::string> tags() const override { return { "harness", "errors", "contract" }; }

    Json::Value inputSchema() const override { return objectSchema( Json::Value( Json::objectValue ), Json::Value() ); }
    Json::Value outputSchema() const override
    {
      Json::Value props( Json::objectValue );
      props["codes"] = Json::Value( Json::arrayValue );
      props["risk_classes"] = Json::Value( Json::arrayValue );
      return objectSchema( std::move( props ), Json::Value() );
    }

    SpatialToolResult execute( const Json::Value & ) override
    {
      // Derived from the authoritative table (harness_error allErrorCodes) —
      // a hardcoded copy here had drifted behind the taxonomy (D9 fix).
      Json::Value codes( Json::arrayValue );
      for ( const std::string &code : allErrorCodes() )
      {
        Json::Value entry( Json::objectValue );
        entry["code"] = code;
        entry["category"] = errorCategoryForCode( code );
        entry["retry_class"] = retryClassToString( retryClassForCode( code ) );
        codes.append( entry );
      }
      Json::Value risks( Json::arrayValue );
      for ( const char *risk : { risk_classes::kReadOnly, risk_classes::kModifiesDisplay,
                                 risk_classes::kCreatesArtifact, risk_classes::kModifiesProject,
                                 risk_classes::kDestructive, risk_classes::kExternalProcess,
                                 risk_classes::kNetwork } )
      {
        risks.append( risk );
      }
      Json::Value out( Json::objectValue );
      out["codes"] = std::move( codes );
      out["risk_classes"] = std::move( risks );
      return SpatialToolResult::ok( std::move( out ) );
    }
};

} // namespace

void registerHarnessTools()
{
  // Plain registration: registerTool() rejects duplicates, so this is
  // idempotent — and re-registers correctly after registry reset().
  auto &registry = SpatialToolRegistry::instance();
  registry.registerTool( std::make_shared<ToolManifestTool>() );
  registry.registerTool( std::make_shared<ErrorCodesTool>() );
}

} // namespace sicnu::agent::harness
