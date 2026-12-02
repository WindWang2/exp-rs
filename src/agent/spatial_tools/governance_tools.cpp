// governance_tools.cpp — see governance_tools.h for the contract.
#include "governance_tools.h"

#include "spatial_tool.h"

#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/governance/governance_store.h"
#include "data/governance/governance_types.h"
#include "data/governance/relink_service.h"
#include "data/governance/workspace_service.h"
#include "data/governance/workspace_validator.h"
#include "processing/framework/execution_id.h"
#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"
#include "workspace_state.h"

#include <qgsziputils.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVariantMap>

#include <json/json.h>
#include <json/reader.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <sstream>
#include <string>

namespace sicnu::agent::spatial_tools
{

using sicnu::agent::AgentServices;
using sicnu::workspace::GovernedAsset;
using sicnu::workspace::WorkspacePage;
using sicnu::workspace::WorkspaceQuery;
using sicnu::workspace::WorkspaceService;

namespace
{

constexpr int kMaxLimit = 100;

WorkspaceService *service()
{
    return AgentServices::instance().workspaceService();
}

SpatialToolResult unavailable()
{
    return SpatialToolResult::failure( "workspace governance service is unavailable",
                                       "WORKSPACE_UNAVAILABLE", "runtime", false );
}

int clampLimit( const Json::Value &input )
{
    const Json::Value limit = input.get( "limit", Json::Value( 50 ) );
    int raw = 50;
    if ( limit.isInt() )
        raw = limit.asInt();
    else if ( limit.isNumeric() )
    {
        const double d = limit.asDouble();
        if ( std::isfinite( d ) &&
             d >= static_cast<double>( std::numeric_limits<int>::min() ) &&
             d <= static_cast<double>( std::numeric_limits<int>::max() ) )
            raw = static_cast<int>( d );
    }
    return std::clamp( raw, 1, kMaxLimit );
}

qint64 clampOffset( const Json::Value &input )
{
    const Json::Value offset = input.get( "offset", Json::Value( 0 ) );
    if ( offset.isInt64() )
        return std::max<qint64>( 0, offset.asInt64() );
    if ( !offset.isNumeric() )
        return 0;
    const double d = offset.asDouble();
    // 2^63 is not representable as a signed 64-bit integer.
    if ( !std::isfinite( d ) || d < 0.0 || d >= 9223372036854775808.0 )
        return 0;
    return static_cast<qint64>( d );
}

Json::Value jsonFromQt( const QJsonObject &object )
{
    const QByteArray raw = QJsonDocument( object ).toJson( QJsonDocument::Compact );
    Json::Value parsed;
    Json::CharReaderBuilder builder;
    std::string errors;
    std::istringstream stream( raw.toStdString() );
    if ( Json::parseFromStream( builder, stream, &parsed, &errors ) )
        return parsed;
    return Json::Value( Json::objectValue );
}

Json::Value parseJsonText( const QJsonObject &object, const QString &key )
{
    const QJsonDocument doc = QJsonDocument::fromJson( object.value( key ).toString().toUtf8() );
    return doc.object().isEmpty() && doc.array().isEmpty()
               ? Json::Value( Json::objectValue )
               : Json::Value( doc.toJson( QJsonDocument::Compact ).toStdString() );
}

Json::Value rowToJson( const QVariantMap &row )
{
    Json::Value out( Json::objectValue );
    for ( auto it = row.constBegin(); it != row.constEnd(); ++it )
    {
        const QVariant &value = it.value();
        if ( value.typeId() == QMetaType::LongLong || value.typeId() == QMetaType::Int )
            out[it.key().toStdString()] = Json::Value( ( Json::Int64 ) value.toLongLong() );
        else
            out[it.key().toStdString()] = Json::Value( value.toString().toStdString() );
    }
    return out;
}

Json::Value pageToJson( const WorkspacePage &page )
{
    Json::Value out( Json::objectValue );
    out["total"] = ( Json::Int64 ) page.total;
    out["offsetReturned"] = ( Json::Int64 ) page.items.size();
    Json::Value items( Json::arrayValue );
    for ( const QVariantMap &row : page.items )
        items.append( rowToJson( row ) );
    out["items"] = items;
    return out;
}

Json::Value schemaForObject( const std::vector<std::pair<std::string, std::string>> &properties,
                            const std::vector<std::string> &required )
{
    Json::Value schema( Json::objectValue );
    schema["type"] = "object";
    Json::Value props( Json::objectValue );
    for ( const auto &prop : properties )
    {
        Json::Value p( Json::objectValue );
        p["type"] = prop.second;
        props[prop.first] = p;
    }
    schema["properties"] = props;
    Json::Value req( Json::arrayValue );
    for ( const std::string &r : required )
        req.append( r );
    schema["required"] = req;
    return schema;
}

// ---------------------------------------------------------------------------
// Tool implementations (thin service adapters)
// ---------------------------------------------------------------------------

/// Small adapter so the tool file does not need the full store header types.
class GovernanceStoreAuditAdapter
{
  public:
    struct Entry
    {
        QString action;
        QString entityKind;
        QString entityId;
        qint64 tsMs = 0;
    };
    static QVector<Entry> tail( WorkspaceService &ws, int limit )
    {
        QVector<Entry> out;
        for ( const auto &e : ws.auditTail( limit ) )
            out.append( Entry{ e.action, e.entityKind, e.entityId, e.tsMs } );
        return out;
    }
};

class ProjectSummaryTool final : public SpatialTool
{
  public:
    std::string name() const override { return "project:summary"; }
    std::string displayName() const override { return "Project Summary"; }
    std::string description() const override
    {
        return "Bounded overview of the governed workspace: asset/dataset/result/run counts, "
               "asset kind and state facets, and the most recent audit entries. Use this first "
               "to orient before any search.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "summary" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "auditLimit", "integer" } }, {} );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "counts", "object" }, { "facets", "object" } }, {} );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();

        Json::Value out( Json::objectValue );
        // Real COUNT(*) totals (issue #758-3): page-bounded listing sizes
        // clamped at the page size and misreported a 100k-entity workspace
        // as "500".
        const sicnu::workspace::GovernanceStore::EntityCounts totals = ws->store().entityCounts();
        Json::Value counts( Json::objectValue );
        counts["assets"] = ( Json::Int64 ) totals.assets;
        counts["datasets"] = ( Json::Int64 ) totals.datasets;
        counts["results"] = ( Json::Int64 ) totals.results;
        counts["runs"] = ( Json::Int64 ) totals.runs;
        counts["experiments"] = ( Json::Int64 ) totals.experiments;
        counts["smartCollections"] = ( Json::Int64 ) totals.smartCollections;
        counts["orphanResults"] = ( Json::Int64 ) totals.orphanResults;
        out["counts"] = counts;

        Json::Value facets( Json::objectValue );
        for ( const QString &field : { QStringLiteral( "kind" ), QStringLiteral( "state" ), QStringLiteral( "sensor" ) } )
        {
            WorkspaceQuery query;
            query.set = sicnu::workspace::EntitySet::Assets;
            const WorkspacePage facet = ws->query( query, field );
            Json::Value arr( Json::arrayValue );
            for ( const auto &fc : facet.facets )
            {
                Json::Value entry( Json::objectValue );
                entry["value"] = fc.value.toStdString();
                entry["count"] = ( Json::Int64 ) fc.count;
                arr.append( entry );
            }
            facets[field.toStdString()] = arr;
        }
        out["facets"] = facets;

        const int auditLimit = std::clamp( input.get( "auditLimit", Json::Value( 10 ) ).asInt(), 1, 50 );
        Json::Value audit( Json::arrayValue );
        for ( const GovernanceStoreAuditAdapter::Entry &entry : GovernanceStoreAuditAdapter::tail( *ws, auditLimit ) )
        {
            Json::Value a( Json::objectValue );
            a["action"] = entry.action.toStdString();
            a["entityKind"] = entry.entityKind.toStdString();
            a["entityId"] = entry.entityId.toStdString();
            a["tsMs"] = ( Json::Int64 ) entry.tsMs;
            audit.append( a );
        }
        out["recentAudit"] = audit;
        return SpatialToolResult::ok( out );
    }
};

class ProjectSearchTool final : public SpatialTool
{
  public:
    std::string name() const override { return "project:search"; }
    std::string displayName() const override { return "Project Search"; }
    std::string description() const override
    {
        return "Paged, filtered search over governed workspace entities. Set=assets|results|runs|datasets. "
               "Filters: text, kind, state, sensor, modality, crs, tag, runId; acquiredFromMs/acquiredToMs for "
               "assets. Returns total + one page (offset/limit, limit<=100). Facet a field via facetField.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "search" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject(
            { { "set", "string" }, { "text", "string" }, { "kind", "string" }, { "state", "string" },
              { "sensor", "string" }, { "modality", "string" }, { "crs", "string" }, { "tag", "string" },
              { "runId", "string" }, { "offset", "integer" }, { "limit", "integer" }, { "facetField", "string" },
              { "sortBy", "string" } },
            {} );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "total", "integer" }, { "items", "array" } }, {} );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();

        WorkspaceQuery query;
        const std::string set = input.get( "set", Json::Value( "assets" ) ).asString();
        if ( set == "results" ) query.set = sicnu::workspace::EntitySet::Results;
        else if ( set == "runs" ) query.set = sicnu::workspace::EntitySet::Runs;
        else if ( set == "datasets" ) query.set = sicnu::workspace::EntitySet::Datasets;
        else query.set = sicnu::workspace::EntitySet::Assets;

        for ( const char *field : { "text", "kind", "state", "sensor", "modality", "crs", "tag", "runId", "sortBy" } )
        {
            if ( input.isMember( field ) && input[field].isString() )
            {
                const QString value = QString::fromStdString( input[field].asString() );
                if ( !value.isEmpty() )
                {
                    if ( std::string( field ) == "text" ) query.text = value;
                    else if ( std::string( field ) == "kind" ) query.kind = value;
                    else if ( std::string( field ) == "state" ) query.state = value;
                    else if ( std::string( field ) == "sensor" ) query.sensor = value;
                    else if ( std::string( field ) == "modality" ) query.modality = value;
                    else if ( std::string( field ) == "crs" ) query.crs = value;
                    else if ( std::string( field ) == "tag" ) query.tag = value;
                    else if ( std::string( field ) == "runId" ) query.runId = value;
                    else query.sortBy = value;
                }
            }
        }
        query.offset = clampOffset( input );
        query.limit = clampLimit( input );

        QString facetField;
        if ( input.isMember( "facetField" ) && input["facetField"].isString() )
            facetField = QString::fromStdString( input["facetField"].asString() );

        return SpatialToolResult::ok( pageToJson( ws->query( query, facetField ) ) );
    }
};

class ProjectHealthTool final : public SpatialTool
{
  public:
    std::string name() const override { return "project:health"; }
    std::string displayName() const override { return "Project Health"; }
    std::string description() const override
    {
        return "Validates the whole workspace (missing files, changed content, broken references, orphan "
               "results) and returns a bounded machine-readable findings list with repair suggestions. "
               "Set fingerprints=true to recompute content digests (slower).";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "health" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "fingerprints", "boolean" }, { "maxDiagnostics", "integer" } }, {} );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "errors", "integer" }, { "warnings", "integer" } }, {} );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();
        sicnu::data::DataManager *manager = AgentServices::instance().dataManager();
        if ( !manager )
            return SpatialToolResult::failure( "data manager is unavailable", "WORKSPACE_UNAVAILABLE",
                                               "runtime", false );

        sicnu::workspace::ValidationOptions options;
        options.verifyFingerprints = input.get( "fingerprints", Json::Value( false ) ).asBool();
        options.maxDiagnostics =
            std::clamp( input.get( "maxDiagnostics", Json::Value( 200 ) ).asInt(), 1, 1000 );
        const sicnu::workspace::WorkspaceValidator validator( *manager, *ws );
        const sicnu::workspace::ValidationReport report = validator.validateProject( options );

        Json::Value out = jsonFromQt( report.toJson() );
        out["ok"] = report.ok();
        return SpatialToolResult::ok( out );
    }
};

class AssetInspectTool final : public SpatialTool
{
  public:
    std::string name() const override { return "asset:inspect"; }
    std::string displayName() const override { return "Asset Inspect"; }
    std::string description() const override
    {
        return "Full governed record for one asset: locator, kind/state, enrichment (fingerprint, sensor, "
               "modality, CRS, bands), tags, lineage summary and dependent results.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "asset" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "assetId", "string" } }, { "assetId" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "assetId", "string" } }, { "assetId" } );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();
        std::string error;
        const QString assetId = requireStringField( input, "assetId", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );

        const std::optional<GovernedAsset> row = ws->store().assetById( assetId );
        if ( !row )
            return SpatialToolResult::failure( "unknown asset " + assetId.toStdString(), "NOT_FOUND",
                                               "validation", false );
        Json::Value out( Json::objectValue );
        out["assetId"] = assetId.toStdString();
        out["displayName"] = row->displayName.toStdString();
        out["locator"] = row->canonicalSource.toStdString();
        out["kind"] = row->kind.toStdString();
        out["state"] = row->state.toStdString();
        out["persistence"] = row->persistence.toStdString();
        out["revision"] = ( Json::Int64 ) row->revision;
        out["fingerprint"] = row->contentFingerprint.toStdString();
        out["sizeBytes"] = ( Json::Int64 ) row->sizeBytes;
        out["sensor"] = row->sensor.toStdString();
        out["modality"] = row->modality.toStdString();
        out["crsWkt"] = row->crs.toStdString();
        out["bandCount"] = ( Json::Int64 ) row->bandCount;
        out["availability"] = row->availability.toStdString();
        Json::Value tags( Json::arrayValue );
        for ( const QString &tag : row->tags )
            tags.append( tag.toStdString() );
        out["tags"] = tags;

        Json::Value upstream( Json::arrayValue );
        for ( const QVariantMap &u : ws->lineageUpstream( assetId, 1 ) )
            upstream.append( rowToJson( u ) );
        out["immediateInputs"] = upstream;
        Json::Value results( Json::arrayValue );
        for ( const sicnu::workspace::ResultRecord &result : ws->resultsDependingOnAsset( assetId ) )
            results.append( result.id.toString().toStdString() );
        out["dependentResults"] = results;
        return SpatialToolResult::ok( out );
    }
};

class AssetValidateTool final : public SpatialTool
{
  public:
    std::string name() const override { return "asset:validate"; }
    std::string displayName() const override { return "Asset Validate"; }
    std::string description() const override
    {
        return "Integrity validation for one asset (existence, size/mtime drift, optional digest, CRS, "
               "band-count stability). Returns bounded machine-readable diagnostics.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "asset" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "assetId", "string" }, { "fingerprints", "boolean" } },
                                             { "assetId" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "ok", "boolean" } }, { "ok" } );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        sicnu::data::DataManager *manager = AgentServices::instance().dataManager();
        if ( !ws || !ws->isStoreOpen() || !manager )
            return unavailable();
        std::string error;
        const QString assetId = requireStringField( input, "assetId", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );

        sicnu::workspace::ValidationOptions options;
        options.verifyFingerprints = input.get( "fingerprints", Json::Value( false ) ).asBool();
        const sicnu::workspace::WorkspaceValidator validator( *manager, *ws );
        const sicnu::workspace::ValidationReport report = validator.validateAsset( assetId, options );
        Json::Value out = jsonFromQt( report.toJson() );
        out["ok"] = report.ok();
        return SpatialToolResult::ok( out );
    }
};

class AssetRelinkTool final : public SpatialTool
{
  public:
    std::string name() const override { return "asset:relink"; }
    std::string displayName() const override { return "Asset Relink"; }
    std::string description() const override
    {
        return "Relink one asset to a new locator (identity is preserved; structure compatibility is "
               "enforced by the data manager). Optionally verify the target content fingerprint first.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "asset" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject(
            { { "assetId", "string" }, { "newPath", "string" }, { "verifyFingerprint", "boolean" } },
            { "assetId", "newPath" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "relinked", "boolean" } }, { "relinked" } );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        sicnu::data::DataManager *manager = AgentServices::instance().dataManager();
        if ( !ws || !ws->isStoreOpen() || !manager )
            return unavailable();
        std::string error;
        const QString assetId = requireStringField( input, "assetId", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );
        const QString newPath = requireStringField( input, "newPath", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );

        sicnu::workspace::RelinkService relink( *manager, *ws );
        QVector<sicnu::data::Diagnostic> diagnostics;
        const bool verifyFingerprint = input.isMember( "verifyFingerprint" ) &&
                                       input["verifyFingerprint"].isBool() &&
                                       input["verifyFingerprint"].asBool();
        const bool relinked = relink.relinkAsset( assetId, newPath, &diagnostics, verifyFingerprint );
        Json::Value out( Json::objectValue );
        out["relinked"] = relinked;
        Json::Value diags( Json::arrayValue );
        for ( const sicnu::data::Diagnostic &d : diagnostics )
        {
            Json::Value dj( Json::objectValue );
            dj["code"] = d.code.toStdString();
            dj["message"] = d.message.toStdString();
            diags.append( dj );
        }
        out["diagnostics"] = diags;
        if ( !relinked )
            return SpatialToolResult::failure( "relink rejected; see diagnostics", "RELINK_REJECTED",
                                               "runtime", true );
        return SpatialToolResult::ok( out );
    }
};

class CollectionQueryTool final : public SpatialTool
{
  public:
    std::string name() const override { return "collection:query"; }
    std::string displayName() const override { return "Collection Query"; }
    std::string description() const override
    {
        return "Lists governed datasets and smart collections, or evaluates one smart collection "
               "(dynamic predicate membership; paged).";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "collection" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "smartCollectionId", "string" }, { "offset", "integer" },
                                               { "limit", "integer" } }, {} );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "datasets", "array" }, { "smartCollections", "array" } }, {} );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();

        Json::Value out( Json::objectValue );
        if ( input.isMember( "smartCollectionId" ) && input["smartCollectionId"].isString() )
        {
            const WorkspacePage page = ws->evaluateSmartCollection(
                QString::fromStdString( input["smartCollectionId"].asString() ), clampOffset( input ),
                clampLimit( input ) );
            out["members"] = pageToJson( page );
            return SpatialToolResult::ok( out );
        }

        Json::Value datasets( Json::arrayValue );
        for ( const sicnu::workspace::DatasetRecord &dataset : ws->datasets() )
        {
            Json::Value d( Json::objectValue );
            d["id"] = dataset.id.toString().toStdString();
            d["name"] = dataset.header.name.toStdString();
            d["kind"] = sicnu::workspace::datasetKindToString( dataset.kind ).toStdString();
            d["memberCount"] = ( Json::Int64 ) dataset.memberAssetIds.size();
            datasets.append( d );
        }
        out["datasets"] = datasets;
        Json::Value smart( Json::arrayValue );
        for ( const sicnu::workspace::SmartCollectionRecord &collection : ws->smartCollections() )
        {
            Json::Value c( Json::objectValue );
            c["id"] = collection.id.toString().toStdString();
            c["name"] = collection.header.name.toStdString();
            c["predicates"] = ( Json::Int64 ) collection.predicates.size();
            smart.append( c );
        }
        out["smartCollections"] = smart;
        return SpatialToolResult::ok( out );
    }
};

class LineageToolBase : public SpatialTool
{
  public:
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "assetId", "string" }, { "maxDepth", "integer" } },
                                             { "assetId" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "nodes", "array" } }, { "nodes" } );
    }
    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();
        std::string error;
        const QString assetId = requireStringField( input, "assetId", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );
        const int maxDepth = std::clamp( input.get( "maxDepth", Json::Value( 25 ) ).asInt(), 1, 64 );

        const QVector<QVariantMap> nodes = direction() == Direction::Upstream
                                               ? ws->lineageUpstream( assetId, maxDepth )
                                               : ws->lineageDownstream( assetId, maxDepth );
        Json::Value out( Json::objectValue );
        out["assetId"] = assetId.toStdString();
        Json::Value arr( Json::arrayValue );
        for ( const QVariantMap &node : nodes )
            arr.append( rowToJson( node ) );
        out["nodes"] = arr;
        out["count"] = ( Json::Int64 ) nodes.size();
        return SpatialToolResult::ok( out );
    }

  protected:
    enum class Direction
    {
        Upstream,
        Downstream
    };
    virtual Direction direction() const = 0;
};

class LineageUpstreamTool final : public LineageToolBase
{
  public:
    std::string name() const override { return "lineage:upstream"; }
    std::string displayName() const override { return "Lineage Upstream"; }
    std::string description() const override
    {
        return "Transitive inputs of an asset (where did this come from?). Returns depth-ordered nodes; "
               "cycle-safe, depth-bounded.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "lineage" }; }

  protected:
    Direction direction() const override { return Direction::Upstream; }
};

class LineageDownstreamTool final : public LineageToolBase
{
  public:
    std::string name() const override { return "lineage:downstream"; }
    std::string displayName() const override { return "Lineage Downstream"; }
    std::string description() const override
    {
        return "Impact analysis seeds: transitive dependents of an asset (what is affected if this "
               "changes?). Cycle-safe, depth-bounded.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "lineage" }; }

  protected:
    Direction direction() const override { return Direction::Downstream; }
};

class ResultInspectTool final : public SpatialTool
{
  public:
    std::string name() const override { return "result:inspect"; }
    std::string displayName() const override { return "Result Inspect"; }
    std::string description() const override
    {
        return "Full governed record for one result: semantic type, lifecycle status, producer "
               "(operator/run), inputs with revisions, artifacts with digests, metrics and quality.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "result" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "resultId", "string" } }, { "resultId" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "resultId", "string" } }, { "resultId" } );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();
        std::string error;
        const QString resultId = requireStringField( input, "resultId", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );

        const std::optional<sicnu::workspace::ResultRecord> record = ws->result( resultId );
        if ( !record )
            return SpatialToolResult::failure( "unknown result " + resultId.toStdString(), "NOT_FOUND",
                                               "validation", false );
        Json::Value out( Json::objectValue );
        out["resultId"] = resultId.toStdString();
        out["name"] = record->header.name.toStdString();
        out["semanticType"] =
            sicnu::workspace::resultSemanticTypeToString( record->semanticType ).toStdString();
        out["status"] = sicnu::workspace::resultStatusToString( record->status ).toStdString();
        out["revision"] = ( Json::Int64 ) record->header.revision;
        out["producer"] = jsonFromQt( record->producer );
        out["metrics"] = jsonFromQt( record->metrics );
        out["quality"] = jsonFromQt( record->quality );
        out["validationNotes"] = record->validationNotes.toStdString();
        Json::Value inputs( Json::arrayValue );
        for ( const sicnu::workspace::ResultInput &in : record->inputs )
        {
            Json::Value i( Json::objectValue );
            i["assetId"] = in.assetId.toStdString();
            i["revision"] = ( Json::Int64 ) in.revision;
            i["role"] = in.role.toStdString();
            inputs.append( i );
        }
        out["inputs"] = inputs;
        Json::Value artifacts( Json::arrayValue );
        for ( const sicnu::workspace::ResultArtifact &artifact : record->artifacts )
        {
            Json::Value a( Json::objectValue );
            a["path"] = artifact.path.toStdString();
            a["role"] = artifact.role.toStdString();
            a["digest"] = artifact.contentDigest.toStdString();
            artifacts.append( a );
        }
        out["artifacts"] = artifacts;
        return SpatialToolResult::ok( out );
    }
};

class RunCompareTool final : public SpatialTool
{
  public:
    std::string name() const override { return "run:compare"; }
    std::string displayName() const override { return "Run Compare"; }
    std::string description() const override
    {
        return "Compares two workflow runs side by side: state, timing, workflow ids and output asset "
               "counts. Use result:inspect on each run's results for metric-level comparison.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "run" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject( { { "runIdA", "string" }, { "runIdB", "string" } },
                                             { "runIdA", "runIdB" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "runA", "object" }, { "runB", "object" } }, {} );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        if ( !ws || !ws->isStoreOpen() )
            return unavailable();
        std::string error;
        const QString runIdA = requireStringField( input, "runIdA", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );
        const QString runIdB = requireStringField( input, "runIdB", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );

        const auto runA = ws->run( runIdA );
        const auto runB = ws->run( runIdB );
        if ( !runA )
            return SpatialToolResult::failure( "unknown run " + runIdA.toStdString(), "NOT_FOUND",
                                               "validation", false );
        if ( !runB )
            return SpatialToolResult::failure( "unknown run " + runIdB.toStdString(), "NOT_FOUND",
                                               "validation", false );

        auto describe = []( const sicnu::workspace::RunRecord &run ) {
            Json::Value r( Json::objectValue );
            r["runId"] = run.id.toStdString();
            r["workflowId"] = run.workflowId.toStdString();
            r["state"] = run.state.toStdString();
            r["startedMs"] = ( Json::Int64 ) run.startedMs;
            r["finishedMs"] = ( Json::Int64 ) run.finishedMs;
            r["durationMs"] = ( Json::Int64 ) qMax<qint64>( 0, run.finishedMs - run.startedMs );
            r["outputCount"] = ( Json::Int64 ) run.outputAssetIds.size();
            return r;
        };
        Json::Value out( Json::objectValue );
        out["runA"] = describe( *runA );
        out["runB"] = describe( *runB );
        return SpatialToolResult::ok( out );
    }
};

class AssetListOutputsTool final : public SpatialTool
{
  public:
    std::string name() const override { return "asset:list_outputs"; }
    std::string displayName() const override { return "Asset List Outputs"; }
    std::string description() const override
    {
        return "List generated outputs (artifacts committed by runs) with execution id, asset id, path, "
               "size, state (temp/committed/archived/orphaned) and completion time. Filters: executionId, "
               "time window (fromMs/toMs), state, kind. Paginated (limit <= 100).";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "asset", "outputs" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject(
            { { "executionId", "string" }, { "fromMs", "integer" }, { "toMs", "integer" },
              { "state", "string" }, { "kind", "string" }, { "limit", "integer" }, { "cursor", "integer" } },
            {} );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "total", "integer" }, { "nextCursor", "integer" } }, {} );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        sicnu::data::DataManager *manager = AgentServices::instance().dataManager();
        if ( !ws || !ws->isStoreOpen() || !manager )
            return unavailable();

        sicnu::outputs::OutputQuery query;
        if ( input.isMember( "executionId" ) && input["executionId"].isString() )
            query.executionId = input["executionId"].asString();
        if ( input.isMember( "fromMs" ) && input["fromMs"].isNumeric() )
            query.fromMs = input["fromMs"].asInt64();
        if ( input.isMember( "toMs" ) && input["toMs"].isNumeric() )
            query.toMs = input["toMs"].asInt64();
        if ( input.isMember( "state" ) && input["state"].isString() )
            query.state = input["state"].asString();
        if ( input.isMember( "kind" ) && input["kind"].isString() )
            query.kind = input["kind"].asString();
        if ( !query.state.empty() && !sicnu::outputs::outputStateFromString( query.state ) )
            return SpatialToolResult::failure( "unknown state '" + query.state +
                                                   "' (valid: temp|committed|archived|orphaned)",
                                               "INVALID_PARAMETER", "validation", false );

        sicnu::outputs::OutputCatalog catalog;
                const QVector<sicnu::outputs::OutputRecord> snapshot = collectOutputRecords( manager, ws );
        catalog.replaceRecords( std::vector<sicnu::outputs::OutputRecord>( snapshot.cbegin(), snapshot.cend() ) );
        const sicnu::outputs::OutputPage page = catalog.query( query, clampLimit( input ),
                                                               static_cast<int>( clampOffset( input ) ) );

        Json::Value out( Json::objectValue );
        Json::Value outputs( Json::arrayValue );
        for ( const sicnu::outputs::OutputRecord &record : page.records )
        {
            Json::Value r( Json::objectValue );
            r["executionId"] = record.executionId;
            r["assetId"] = record.assetId;
            r["path"] = record.path;
            r["displayName"] = record.displayName;
            r["kind"] = record.kind;
            r["format"] = record.format;
            r["state"] = sicnu::outputs::outputStateToString( record.state );
            r["sizeBytes"] = ( Json::Int64 ) record.sizeBytes;
            r["completedAtMs"] = ( Json::Int64 ) record.completedAtMs;
            outputs.append( r );
        }
        out["outputs"] = outputs;
        out["count"] = ( Json::Int64 ) page.records.size();
        out["total"] = ( Json::Int64 ) page.total;
        out["nextCursor"] = page.nextCursor;
        return SpatialToolResult::ok( out );
    }
};

namespace
{

/// True when `child` equals or lives inside directory `parent` (canonical
/// comparison; either path missing canonically fails the check closed).
bool pathWithin( const QString &child, const QString &parent )
{
    const QFileInfo childInfo( child );
    const QFileInfo parentInfo( parent );
    const QString c = childInfo.exists() ? childInfo.canonicalFilePath() : childInfo.absoluteFilePath();
    QString p = parentInfo.exists() ? parentInfo.canonicalFilePath() : parentInfo.absoluteFilePath();
    if ( p.isEmpty() || c.isEmpty() )
        return false;
    if ( !p.endsWith( QLatin1Char( '/' ) ) )
        p += QLatin1Char( '/' );
    return c == p.left( p.size() - 1 ) || c.startsWith( p );
}

} // namespace

class AssetExportTool final : public SpatialTool
{
  public:
    std::string name() const override { return "asset:export"; }
    std::string displayName() const override { return "Asset Export"; }
    std::string description() const override
    {
        return "Deliver generated outputs into a user-named destination directory (optionally zipped): "
               "copies each artifact, writes manifest.json (schema sicnu.output-manifest/1) with sha256 "
               "digests. Budget: <= 2 GiB and <= 500 files per run. Select with assetIds or executionId.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "asset", "outputs" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject(
            { { "destPath", "string" }, { "assetIds", "array" }, { "executionId", "string" },
              { "zip", "boolean" }, { "zipPath", "string" }, { "verify", "boolean" } },
            { "destPath" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "status", "string" }, { "manifestPath", "string" } }, { "status" } );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        sicnu::data::DataManager *manager = AgentServices::instance().dataManager();
        if ( !ws || !ws->isStoreOpen() || !manager )
            return unavailable();
        std::string error;
        const QString destPath = requireStringField( input, "destPath", &error );
        if ( !error.empty() )
            return SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false );

        QVector<sicnu::outputs::OutputRecord> all = collectOutputRecords( manager, ws );

        // Selection: explicit assetIds win; otherwise executionId; never both
        // semantics at once, and never an unbounded whole-catalog export.
        bool haveSelection = false;
        if ( input.isMember( "assetIds" ) && input["assetIds"].isArray() )
        {
            std::set<std::string> wanted;
            for ( const Json::Value &id : input["assetIds"] )
                if ( id.isString() )
                    wanted.insert( id.asString() );
            if ( !wanted.empty() )
            {
                QVector<sicnu::outputs::OutputRecord> selected;
                for ( const sicnu::outputs::OutputRecord &record : all )
                    if ( wanted.count( record.assetId ) > 0 )
                        selected.push_back( record );
                QStringList unknown;
                for ( const std::string &id : wanted )
                    if ( std::none_of( selected.cbegin(), selected.cend(),
                                       [&]( const sicnu::outputs::OutputRecord &r ) { return r.assetId == id; } ) )
                        unknown << QString::fromStdString( id );
                if ( !unknown.isEmpty() )
                    return SpatialToolResult::failure(
                        QStringLiteral( "unknown assetIds: %1" ).arg( unknown.join( QStringLiteral( ", " ) ) )
                            .toStdString(),
                        "NOT_FOUND", "validation", false );
                all = selected;
                haveSelection = true;
            }
        }
        if ( !haveSelection && input.isMember( "executionId" ) && input["executionId"].isString() )
        {
            const std::string executionId = input["executionId"].asString();
            QVector<sicnu::outputs::OutputRecord> selected;
            for ( const sicnu::outputs::OutputRecord &record : all )
                if ( record.executionId == executionId )
                    selected.push_back( record );
            if ( selected.isEmpty() )
                return SpatialToolResult::failure( "no outputs for execution " + executionId, "NOT_FOUND",
                                                   "validation", false );
            all = selected;
            haveSelection = true;
        }
        if ( !haveSelection )
            return SpatialToolResult::failure( "assetIds or executionId is required (unbounded export is "
                                               "refused)",
                                               "INVALID_PARAMETER", "validation", false );

        // The destination must not sit inside the governed tree and must not
        // swallow governed sources: refuse when the destination contains (or
        // equals) any selected source, or when a source contains the
        // destination (exporting into an artifact's own directory).
        for ( const sicnu::outputs::OutputRecord &record : all )
        {
            const QString sourceDir = QFileInfo( QString::fromStdString( record.path ) ).absolutePath();
            if ( pathWithin( sourceDir, destPath ) || pathWithin( destPath, sourceDir ) )
                return SpatialToolResult::failure(
                    QStringLiteral( "destination %1 overlaps the governed asset tree of %2" )
                        .arg( destPath, record.path )
                        .toStdString(),
                    "EXPORT_DEST_INVALID", "validation", false );
        }

        sicnu::outputs::ExportOptions options;
        sicnu::outputs::ExportResult result =
            sicnu::outputs::exportOutputsToDirectory( std::vector<sicnu::outputs::OutputRecord>( all.cbegin(), all.cend() ),
                                      destPath.toStdString(), options );
        if ( result.status == sicnu::outputs::ExportStatus::InvalidDestination ||
             result.status == sicnu::outputs::ExportStatus::IoError )
        {
            return SpatialToolResult::failure( result.error, sicnu::outputs::exportStatusToString( result.status ),
                                               "io", false );
        }

        Json::Value out( Json::objectValue );
        out["status"] = sicnu::outputs::exportStatusToString( result.status );
        out["manifestPath"] = result.manifestPath;
        out["copied"] = result.copied;
        out["missing"] = result.missing;
        out["totalBytes"] = ( Json::Int64 ) result.totalBytes;
        out["destination"] = destPath.toStdString();

        // Optional zip deliverable (Qt-side adapter; the export itself stays
        // a directory + manifest on disk).
        const bool wantZip = input.isMember( "zip" ) && input["zip"].isBool() && input["zip"].asBool();
        if ( wantZip )
        {
            const QString zipPath = input.isMember( "zipPath" ) && input["zipPath"].isString()
                                        ? QString::fromStdString( input["zipPath"].asString() )
                                        : destPath + QStringLiteral( ".zip" );
            QString zipError;
            if ( !zipExportedDirectory( destPath, zipPath, &zipError ) )
                return SpatialToolResult::failure( zipError.toStdString(), "EXPORT_ZIP_FAILED", "io", false );
            out["zipPath"] = zipPath.toStdString();
        }

        // Optional verification pass against the written manifest.
        if ( input.isMember( "verify" ) && input["verify"].isBool() && input["verify"].asBool() )
        {
            const std::string mismatch = sicnu::outputs::verifyExportedTree( result.manifestPath );
            out["verified"] = mismatch.empty();
            if ( !mismatch.empty() )
                out["verifyError"] = mismatch;
        }
        return SpatialToolResult::ok( out );
    }
};

class AssetDiscardTool final : public SpatialTool
{
  public:
    std::string name() const override { return "asset:discard"; }
    std::string displayName() const override { return "Asset Discard"; }
    std::string description() const override
    {
        return "Discard generated outputs from a mistaken run: removes the asset from the catalog and "
               "deletes its source file. Requires confirm=true. WHOLE refusal when ANY selected artifact "
               "is referenced by downstream lineage (no partial discard). Select with assetIds or "
               "executionId.";
    }
    std::vector<std::string> tags() const override { return { "workspace", "governance", "asset", "outputs" }; }
    Json::Value inputSchema() const override
    {
        return schemaForObject(
            { { "assetIds", "array" }, { "executionId", "string" }, { "confirm", "boolean" } }, { "confirm" } );
    }
    Json::Value outputSchema() const override
    {
        return schemaForObject( { { "discarded", "array" } }, { "discarded" } );
    }

    SpatialToolResult execute( const Json::Value &input ) override
    {
        WorkspaceService *ws = service();
        sicnu::data::DataManager *manager = AgentServices::instance().dataManager();
        if ( !ws || !ws->isStoreOpen() || !manager )
            return unavailable();

        const bool confirm = input.isMember( "confirm" ) && input["confirm"].isBool() && input["confirm"].asBool();
        if ( !confirm )
            return SpatialToolResult::failure( "discard requires confirm=true", "CONFIRM_REQUIRED",
                                               "validation", false );

        const QVector<sicnu::outputs::OutputRecord> all = collectOutputRecords( manager, ws );

        std::vector<sicnu::outputs::OutputRecord> selected;
        bool haveSelection = false;
        if ( input.isMember( "assetIds" ) && input["assetIds"].isArray() )
        {
            std::set<std::string> wanted;
            for ( const Json::Value &id : input["assetIds"] )
                if ( id.isString() )
                    wanted.insert( id.asString() );
            if ( !wanted.empty() )
            {
                for ( const sicnu::outputs::OutputRecord &record : all )
                    if ( wanted.count( record.assetId ) > 0 )
                        selected.push_back( record );
                if ( selected.size() != wanted.size() )
                    return SpatialToolResult::failure( "some assetIds are not generated outputs of any run",
                                                       "NOT_FOUND", "validation", false );
                haveSelection = true;
            }
        }
        if ( !haveSelection && input.isMember( "executionId" ) && input["executionId"].isString() )
        {
            const std::string executionId = input["executionId"].asString();
            for ( const sicnu::outputs::OutputRecord &record : all )
                if ( record.executionId == executionId )
                    selected.push_back( record );
            if ( selected.empty() )
                return SpatialToolResult::failure( "no outputs for execution " + executionId, "NOT_FOUND",
                                                   "validation", false );
            haveSelection = true;
        }
        if ( !haveSelection )
            return SpatialToolResult::failure( "assetIds or executionId is required", "INVALID_PARAMETER",
                                               "validation", false );

        // Whole refusal: if ANY selected artifact is lineage-referenced, the
        // entire discard is rejected (no skip-and-continue). Orphaned
        // records (file already gone) have no lineage to protect and are
        // still discarded via their catalog entry.
        QVector<sicnu::outputs::OutputRecord> candidates;
        candidates.reserve( static_cast<qsizetype>( selected.size() ) );
        for ( const sicnu::outputs::OutputRecord &record : selected )
            if ( record.state != sicnu::outputs::OutputState::Orphaned )
                candidates.push_back( record );
        QVector<sicnu::outputs::OutputRecord> referenced;
        if ( !candidates.isEmpty() )
        {
            referenced = candidates;
            applyLineageReferences( referenced, ws );
        }
        Json::Value offenders( Json::arrayValue );
        for ( const sicnu::outputs::OutputRecord &record : referenced )
        {
            if ( record.lineageReferenced )
                offenders.append( record.assetId );
        }
        if ( !offenders.empty() )
        {
            QStringList ids;
            for ( const Json::Value &id : offenders )
                ids << QString::fromStdString( id.asString() );
            return SpatialToolResult::failure(
                QStringLiteral( "discard refused: artifacts referenced by downstream lineage: %1" )
                    .arg( ids.join( QStringLiteral( ", " ) ) )
                    .toStdString(),
                "LINEAGE_REFERENCED", "validation", false );
        }

        Json::Value discarded( Json::arrayValue );
        Json::Value failed( Json::arrayValue );
        for ( const sicnu::outputs::OutputRecord &record : selected )
        {
            const auto assetId = sicnu::data::AssetId::fromString( QString::fromStdString( record.assetId ) );
            if ( !assetId )
            {
                failed.append( record.assetId );
                continue;
            }
            const sicnu::data::ReapResult reaped = manager->reap( sicnu::data::ReapRequest{ *assetId } );
            if ( reaped.unloaded )
                discarded.append( record.assetId );
            else
                failed.append( record.assetId );
        }

        Json::Value out( Json::objectValue );
        out["discarded"] = discarded;
        out["failed"] = failed;
        out["count"] = ( Json::Int64 ) discarded.size();
        return SpatialToolResult::ok( out );
    }
};

} // namespace

// --- Generated-outputs collector (shared by tools / MCP / Dock / CLI) -----

namespace
{

constexpr int kMaxOutputScanRows = 10000;

/// Normalizes a provenance taskReference ("42" bare or "task-42" wire) to
/// the Execution Id wire form via ExecutionId — never hand-built "task-".
std::optional<sicnu::processing::ExecutionId> executionIdFromTaskReference( const QString &taskReference )
{
    if ( taskReference.isEmpty() )
        return std::nullopt;
    if ( const auto wire = sicnu::processing::ExecutionId::fromWire( taskReference ) )
        return wire;
    bool ok = false;
    const long taskId = taskReference.toLong( &ok );
    if ( ok && taskId > 0 )
        return sicnu::processing::ExecutionId::fromTaskId( taskId );
    return std::nullopt;
}

} // namespace

QVector<sicnu::outputs::OutputRecord> collectOutputRecords( const sicnu::data::DataManager *dataManager,
                                                            const sicnu::workspace::WorkspaceService *workspace )
{
    QVector<sicnu::outputs::OutputRecord> records;
    if ( !workspace || !workspace->isStoreOpen() )
        return records;

    const QVector<GovernedAsset> rows = workspace->store().allAssets( kMaxOutputScanRows );
    for ( const GovernedAsset &row : rows )
    {
        // Only algorithm-produced assets are generated outputs: the execution
        // identity comes from the provenance task reference.
        std::optional<sicnu::processing::ExecutionId> execution;
        qint64 completedAtMs = row.updatedAtMs;
        if ( dataManager )
        {
            const auto assetId = sicnu::data::AssetId::fromString( row.assetId );
            if ( assetId )
            {
                const std::optional<sicnu::data::DerivationRecord> provenance = dataManager->provenance( *assetId );
                if ( provenance )
                {
                    execution = executionIdFromTaskReference( provenance->taskReference );
                    if ( provenance->completedAtUtc.isValid() )
                        completedAtMs = provenance->completedAtUtc.toMSecsSinceEpoch();
                }
            }
        }
        if ( !execution )
            continue;

        sicnu::outputs::OutputRecord record;
        record.executionId = execution->toWire().toStdString();
        record.assetId = row.assetId.toStdString();
        record.path = row.canonicalSource.toStdString();
        record.displayName = row.displayName.toStdString();
        record.kind = row.kind.toStdString();
        record.format = row.format.toStdString();
        record.sizeBytes = row.sizeBytes;
        record.mtimeMs = row.mtimeMs;
        record.completedAtMs = completedAtMs;
        // Orphan detection at collection time: the retention evaluation uses
        // the same vocabulary (missing file → orphaned, record kept).
        if ( !QFile::exists( row.canonicalSource ) )
            record.state = sicnu::outputs::OutputState::Orphaned;
        else
            record.state = row.persistence == QStringLiteral( "TaskTemporary" )
                               ? sicnu::outputs::OutputState::Temp
                               : sicnu::outputs::OutputState::Committed;
        records.push_back( record );
    }
    return records;
}

void applyLineageReferences( QVector<sicnu::outputs::OutputRecord> &records,
                             const sicnu::workspace::WorkspaceService *workspace )
{
    if ( !workspace || !workspace->isStoreOpen() )
        return;
    for ( sicnu::outputs::OutputRecord &record : records )
        record.lineageReferenced =
            !workspace->lineageDownstream( QString::fromStdString( record.assetId ), 1 ).isEmpty();
}

bool zipExportedDirectory( const QString &dir, const QString &zipPath, QString *error )
{
    const QDir source( dir );
    if ( !source.exists() )
    {
        if ( error )
            *error = QStringLiteral( "export directory does not exist: %1" ).arg( dir );
        return false;
    }
    QStringList files;
    const QFileInfoList entries = source.entryInfoList( QDir::Files | QDir::NoDotAndDotDot );
    for ( const QFileInfo &entry : entries )
        files << entry.absoluteFilePath();
    if ( files.isEmpty() )
    {
        if ( error )
            *error = QStringLiteral( "export directory is empty: %1" ).arg( dir );
        return false;
    }
    // QgsZipUtils::zip refuses to overwrite; remove a stale target first.
    QFile::remove( zipPath );
    if ( !QgsZipUtils::zip( zipPath, files, /*overwrite=*/false ) )
    {
        if ( error )
            *error = QStringLiteral( "zip failed for %1" ).arg( zipPath );
        return false;
    }
    return true;
}

void registerGovernanceTools()
{
    static const std::vector<SpatialToolPtr> kTools = {
        std::make_shared<ProjectSummaryTool>(),
        std::make_shared<ProjectSearchTool>(),
        std::make_shared<ProjectHealthTool>(),
        std::make_shared<AssetInspectTool>(),
        std::make_shared<AssetValidateTool>(),
        std::make_shared<AssetRelinkTool>(),
        std::make_shared<AssetListOutputsTool>(),
        std::make_shared<AssetExportTool>(),
        std::make_shared<AssetDiscardTool>(),
        std::make_shared<CollectionQueryTool>(),
        std::make_shared<LineageUpstreamTool>(),
        std::make_shared<LineageDownstreamTool>(),
        std::make_shared<ResultInspectTool>(),
        std::make_shared<RunCompareTool>(),
    };
    for ( const SpatialToolPtr &tool : kTools )
        SpatialToolRegistry::instance().registerTool( tool );
}

} // namespace sicnu::agent::spatial_tools
