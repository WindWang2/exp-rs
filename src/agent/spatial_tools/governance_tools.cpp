// governance_tools.cpp — see governance_tools.h for the contract.
#include "geospatial/util/atomic_fs.h"
#include "platform/jsonio.h"
#include "geospatial/util/url_redaction.h"
#include "governance_tools.h"

#include "mcp_resources.h"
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
#include "processing/framework/output_retention.h"
#include "tool_catalog/workspace_containment.h"
#include "workspace_state.h"

#include <qgsziputils.h>

#include <QCoreApplication>
#include <QDateTime>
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
#include <filesystem>
#include <limits>
#include <set>
#include <sstream>
#include <string>

#include "platform/portable.h"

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
    // bounded parse even though the bytes come from Qt's own serializer —
    // the object graph they encode may originate in a deep hand-edited file
    if ( sicnu::jsonio::parseBounded( std::string_view( raw.constData(), static_cast<std::size_t>( raw.size() ) ), parsed, nullptr ) )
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

Json::Value pageToJson( const WorkspacePage &page, qint64 offset = 0 )
{
    Json::Value out( Json::objectValue );
    out["total"] = ( Json::Int64 ) page.total;
    out["offset"] = ( Json::Int64 ) offset;
    out["offsetReturned"] = ( Json::Int64 ) page.items.size();
    out["limited"] = page.items.size() < page.total;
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

/// Phase-4 (WP A): the archive ledger for the CURRENT workspace, loaded
/// next to the project (candidates derived from the workspace store path).
/// False when no ledger applies — the normal phase-1..3 case; a ledger
/// that exists but is malformed fails closed inside the loader.
bool loadWorkspaceArchiveLedger( const sicnu::workspace::WorkspaceService *workspace,
                                 sicnu::outputs::ArchiveLedger &ledger )
{
    if ( !workspace || !workspace->isStoreOpen() )
        return false;
    return sicnu::outputs::loadArchiveLedgerNearStore( workspace->storePath().toStdString(),
                                                       ledger );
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

        return SpatialToolResult::ok( pageToJson( ws->query( query, facetField ), query.offset ) );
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
        // The store resolves sicnu-ref rows back to credential-bearing
        // locators in memory so the application can open the asset. Tool JSON
        // leaves the process (and may be copied into agent transcripts), so
        // the outward form stays credential-redacted — but as a locator,
        // not the human display form: agents pass this field back to other
        // tools, so percent-encoding must survive (display() would decode
        // "%23" into a literal '#' and corrupt the path into a fragment).
        out["locator"] = sicnu::url::redactLocator( row->canonicalSource.toStdString() );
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
            const qint64 offset = clampOffset( input );
            const WorkspacePage page = ws->evaluateSmartCollection(
                QString::fromStdString( input["smartCollectionId"].asString() ), offset,
                clampLimit( input ) );
            out["members"] = pageToJson( page, offset );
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
               "size, state (temp/committed/archived/archived-missing/orphaned) and completion time. "
               "Archived outputs list their cold-dir copy. Filters: executionId, "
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
        Json::Value schema = schemaForObject(
            { { "total", "integer" }, { "nextCursor", "integer" }, { "count", "integer" },
              { "outputs", "array" } },
            {} );
        // Phase-4 (WP A): the per-row state facet — the archive overlay can
        // project `archived`, and a gone cold copy reads `archived-missing`
        // (phase-4 autonomy default 2).
        Json::Value state( Json::objectValue );
        state["type"] = "string";
        Json::Value stateEnum( Json::arrayValue );
        for ( const char *value :
              { "temp", "committed", "archived", "archived-missing", "orphaned" } )
            stateEnum.append( value );
        state["enum"] = stateEnum;
        Json::Value itemProps( Json::objectValue );
        itemProps["state"] = state;
        Json::Value items( Json::objectValue );
        items["type"] = "object";
        items["properties"] = itemProps;
        schema["properties"]["outputs"]["items"] = items;
        return schema;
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
        bool truncated = false;
        QVector<sicnu::outputs::OutputRecord> snapshot = collectOutputRecords( manager, ws, &truncated );
        // Phase-4 (WP A): project the archive ledger — an asset whose live
        // file moved into the cold dir surfaces as state=archived with the
        // cold path (the same overlay the CLI applies for `outputs list`).
        sicnu::outputs::ArchiveLedger ledger;
        if ( loadWorkspaceArchiveLedger( ws, ledger ) && !ledger.entries.empty() )
        {
            const std::vector<sicnu::outputs::OutputRecord> projected = sicnu::outputs::applyArchiveOverlay(
                std::vector<sicnu::outputs::OutputRecord>( snapshot.cbegin(), snapshot.cend() ),
                ledger );
            snapshot = QVector<sicnu::outputs::OutputRecord>( projected.cbegin(), projected.cend() );
        }
        catalog.replaceRecords( std::vector<sicnu::outputs::OutputRecord>( snapshot.cbegin(), snapshot.cend() ) );
        // The catalog cursor is an int: clamp instead of a narrowing cast —
        // an offset past INT_MAX would wrap negative and read as "empty page".
        const long long offset =
            std::min( clampOffset( input ), static_cast<qint64>( std::numeric_limits<int>::max() ) );
        const sicnu::outputs::OutputPage page = catalog.query( query, clampLimit( input ),
                                                               static_cast<int>( offset ) );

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
            // Phase-4 (WP A): archived rows whose cold copy is gone read
            // "archived-missing"; every other state keeps its wire name.
            r["state"] = sicnu::outputs::archivedListState( record, ledger );
            r["sizeBytes"] = ( Json::Int64 ) record.sizeBytes;
            r["completedAtMs"] = ( Json::Int64 ) record.completedAtMs;
            outputs.append( r );
        }
        out["outputs"] = outputs;
        out["count"] = ( Json::Int64 ) page.records.size();
        out["total"] = ( Json::Int64 ) page.total;
        out["nextCursor"] = page.nextCursor;
        if ( truncated )
            out["truncated"] = true;
        return SpatialToolResult::ok( out );
    }
};

namespace
{

/// Tri-state outcome of the governed-tree overlap comparison. Comparison
/// runs on the weakly-canonical form via the containment authority
/// (workspace_containment.h is THE sandbox implementation): symlinks are
/// resolved per OS on the deepest existing ancestor, so a `link/..`-shaped
/// path cannot fold lexically the way QFileInfo::absoluteFilePath() would,
/// and case sensitivity follows the platform filesystem.
enum class Overlap
{
    No,
    Yes,
    /// Either path could not be classified safely (dangling symlink, ".."
    /// below the existing root, ...). The caller MUST refuse closed —
    /// absence of proof is not proof of absence.
    Unknown,
};

Overlap pathsOverlap( const QString &a, const QString &b )
{
    namespace containment = sicnu::agent::tool_catalog::containment;
    const QString ca = containment::weaklyCanonicalPath( a );
    const QString cb = containment::weaklyCanonicalPath( b );
    if ( ca.isEmpty() || cb.isEmpty() )
        return Overlap::Unknown;
    if ( containment::canonicalPathWithin( ca, cb ) || containment::canonicalPathWithin( cb, ca ) )
        return Overlap::Yes;
    return Overlap::No;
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

    // Background-export track: execute() composes the three split stages on
    // ONE thread (see prepareAssetExportStage / runAssetExportStage /
    // commitAssetExportStage) so the inline path — MCP standalone, CLI,
    // existing tests — keeps producing identical envelopes and error codes,
    // while the copilot host runs the same stages across threads.
    SpatialToolResult execute( const Json::Value &input ) override
    {
        SpatialToolResult inlineResult;
        const std::optional<AssetExportStage> stage = prepareAssetExportStage( input, &inlineResult );
        if ( !stage.has_value() )
            return inlineResult;
        const AssetExportOutcome outcome = runAssetExportStage( *stage );
        if ( outcome.cancelled )
            return SpatialToolResult::failure( "export cancelled", "EXPORT_CANCELLED", "io", true );
        return commitAssetExportStage( *stage, outcome );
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
        // entire discard is rejected (no skip-and-continue). Orphaned records
        // (file already gone) are NOT exempt: lineage edges live in the
        // workspace store independent of file existence, and reap prunes
        // dependency edges — discarding a referenced orphan would silently
        // destroy downstream provenance targets.
        QVector<sicnu::outputs::OutputRecord> referenced( selected.cbegin(), selected.cend() );
        applyLineageReferences( referenced, ws );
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
            {
                // "Discarded" must never overstate: the catalog entry is
                // gone, but the source file may survive (deletion failure,
                // non-deletable persistence). Surface it per record.
                Json::Value entry( Json::objectValue );
                entry["assetId"] = record.assetId;
                entry["fileDeleted"] = reaped.sourceDeleted;
                if ( !reaped.sourceDeleted )
                {
                    QStringList warnings;
                    for ( const sicnu::data::Diagnostic &diagnostic : reaped.diagnostics )
                        if ( diagnostic.severity != sicnu::data::DiagnosticSeverity::Info )
                            warnings << diagnostic.message;
                    entry["warning"] = ( warnings.isEmpty()
                                             ? QStringLiteral( "source file was not deleted" )
                                             : warnings.join( QStringLiteral( "; " ) ) )
                                           .toStdString();
                }
                discarded.append( entry );
            }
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

namespace {

/// Unique staging destination sibling of the requested destination (same
/// parent so the commit rename is a same-filesystem atomic move; the export
/// kernel's own internal staging dir lives beside it with a different
/// prefix).
QString copilotStagingPath( const QString &destPathQt )
{
    return QFileInfo( destPathQt ).absolutePath() + QStringLiteral( "/.exp-rs-copilot-%1-%2" )
                                                  .arg( QCoreApplication::applicationPid() )
                                                  .arg( QDateTime::currentMSecsSinceEpoch() );
}

} // namespace

void abandonAssetExportStaging( const AssetExportStage &stage )
{
    std::error_code rmEc;
    std::filesystem::remove_all( sicnu::portable::pathFromUtf8( stage.stagingDestPath ), rmEc );
    QFile::remove( QString::fromStdString( stage.stagingZipPath ) );
}

std::optional<AssetExportStage> prepareAssetExportStage( const Json::Value &input,
                                                         SpatialToolResult *inlineResult )
{
    const auto fail = [inlineResult]( SpatialToolResult refusal ) -> std::optional<AssetExportStage> {
        if ( inlineResult )
            *inlineResult = refusal;
        return std::nullopt;
    };

    WorkspaceService *ws = service();
    sicnu::data::DataManager *manager = AgentServices::instance().dataManager();
    if ( !ws || !ws->isStoreOpen() || !manager )
        return fail( unavailable() );
    std::string error;
    const QString destPath = requireStringField( input, "destPath", &error );
    if ( !error.empty() )
        return fail( SpatialToolResult::failure( error, "INVALID_PARAMETER", "validation", false ) );

    QVector<sicnu::outputs::OutputRecord> all = collectOutputRecords( manager, ws );

    // Phase-4 (WP A): archived sources export from the cold dir — the
    // overlay rewrites the record path to the cold copy and marks the
    // state; exportOutputsToDirectory then verifies it against the cold
    // manifest before copying (options.archiveLedger below), so an
    // unproven cold copy ends as a typed failed entry, never shipped.
    sicnu::outputs::ArchiveLedger archiveLedger;
    const bool haveArchiveLedger =
        loadWorkspaceArchiveLedger( ws, archiveLedger ) && !archiveLedger.entries.empty();
    if ( haveArchiveLedger )
    {
        const std::vector<sicnu::outputs::OutputRecord> projected = sicnu::outputs::applyArchiveOverlay(
            std::vector<sicnu::outputs::OutputRecord>( all.cbegin(), all.cend() ), archiveLedger );
        all = QVector<sicnu::outputs::OutputRecord>( projected.cbegin(), projected.cend() );
    }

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
                return fail( SpatialToolResult::failure(
                    QStringLiteral( "unknown assetIds: %1" ).arg( unknown.join( QStringLiteral( ", " ) ) )
                        .toStdString(),
                    "NOT_FOUND", "validation", false ) );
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
            return fail( SpatialToolResult::failure( "no outputs for execution " + executionId, "NOT_FOUND",
                                                     "validation", false ) );
        all = selected;
        haveSelection = true;
    }
    if ( !haveSelection )
        return fail( SpatialToolResult::failure( "assetIds or executionId is required (unbounded export is "
                                                 "refused)",
                                                 "INVALID_PARAMETER", "validation", false ) );

    // The destination must not sit inside the governed tree and must not
    // swallow governed sources: refuse when the destination contains (or
    // equals) any selected source, or when a source contains the
    // destination (exporting into an artifact's own directory). An
    // unresolvable path also refuses — absence of proof is not proof of
    // absence. (The export kernel re-checks the same invariant on the
    // staging destination; this loop names the offending record.)
    // A CUSTOM zipPath must additionally not land inside a governed
    // directory; the default <dest>.zip sits beside the already-cleared
    // destination and inherits its clearance.
    const bool wantZip = input.isMember( "zip" ) && input["zip"].isBool() && input["zip"].asBool();
    QString customZipParent;
    if ( wantZip && input.isMember( "zipPath" ) && input["zipPath"].isString() &&
         !input["zipPath"].asString().empty() )
        customZipParent =
            QFileInfo( QString::fromStdString( input["zipPath"].asString() ) ).absolutePath();
    for ( const sicnu::outputs::OutputRecord &record : all )
    {
        const QString sourceDir = QFileInfo( QString::fromStdString( record.path ) ).absolutePath();
        const Overlap overlap = pathsOverlap( sourceDir, destPath );
        Overlap zipOverlap = Overlap::No;
        if ( !customZipParent.isEmpty() )
        {
            // One direction only: the zip is a FILE — it must not be
            // placed inside a governed directory, but a governed
            // directory beside or below the zip's parent is untouched.
            namespace containment = sicnu::agent::tool_catalog::containment;
            const QString sourceCanon = containment::weaklyCanonicalPath( sourceDir );
            const QString zipCanon = containment::weaklyCanonicalPath( customZipParent );
            if ( sourceCanon.isEmpty() || zipCanon.isEmpty() )
                zipOverlap = Overlap::Unknown;
            else
                zipOverlap = containment::canonicalPathWithin( zipCanon, sourceCanon ) ? Overlap::Yes
                                                                                       : Overlap::No;
        }
        if ( overlap == Overlap::Unknown || zipOverlap == Overlap::Unknown )
            return fail( SpatialToolResult::failure(
                QStringLiteral( "destination cannot be resolved safely (refusing closed): %1" )
                    .arg( destPath )
                    .toStdString(),
                "EXPORT_DEST_INVALID", "validation", false ) );
        if ( overlap == Overlap::Yes || zipOverlap == Overlap::Yes )
            return fail( SpatialToolResult::failure(
                QStringLiteral( "destination %1 overlaps the governed asset tree of %2" )
                    .arg( destPath, QString::fromStdString( record.path ) )
                    .toStdString(),
                "EXPORT_DEST_INVALID", "validation", false ) );
    }

    // Kernel parity (order included): inside the kernel the empty- and
    // already-exists destination refusals are the first destination checks —
    // they run AFTER the execute-level selection/overlap refusals. The split
    // path targets a staging destination, so both checks move to this stage
    // with the exact kernel envelopes (message text, code, category,
    // retryable unchanged) and keep master's refusal precedence.
    if ( destPath.isEmpty() )
        return fail( SpatialToolResult::failure(
            "destination is empty",
            sicnu::outputs::exportStatusToString( sicnu::outputs::ExportStatus::InvalidDestination ),
            "io", false ) );
    {
        std::error_code existsEc;
        if ( std::filesystem::exists( sicnu::portable::pathFromUtf8( destPath.toStdString() ), existsEc ) )
            return fail( SpatialToolResult::failure(
                "destination already exists: " + destPath.toStdString(),
                sicnu::outputs::exportStatusToString( sicnu::outputs::ExportStatus::InvalidDestination ),
                "io", false ) );
    }

    AssetExportStage stage;
    stage.records.assign( all.cbegin(), all.cend() );
    if ( haveArchiveLedger )
    {
        stage.archiveLedger = archiveLedger;
        stage.haveArchiveLedger = true;
    }
    stage.destPath = destPath.toStdString();
    stage.destPathQt = destPath;
    stage.wantZip = wantZip;
    if ( wantZip )
        // Master parity: a string zipPath is used verbatim (an empty one
        // fails the zip attempt into the zipFailed envelope exactly like the
        // inline path); a non-string falls back to <dest>.zip.
        stage.zipPath = ( input.isMember( "zipPath" ) && input["zipPath"].isString() )
                            ? input["zipPath"].asString()
                            : ( destPath + QStringLiteral( ".zip" ) ).toStdString();
    stage.verify = input.isMember( "verify" ) && input["verify"].isBool() && input["verify"].asBool();
    stage.stagingDestPath = copilotStagingPath( destPath ).toStdString();
    if ( stage.wantZip )
        stage.stagingZipPath =
            ( QString::fromStdString( stage.stagingDestPath ) + QStringLiteral( ".zip" ) ).toStdString();
    return stage;
}

AssetExportOutcome runAssetExportStage( const AssetExportStage &stage,
                                        const std::function<bool()> &shouldStop )
{
    AssetExportOutcome outcome;
    sicnu::outputs::ExportOptions options;
    if ( stage.haveArchiveLedger )
        options.archiveLedger = &stage.archiveLedger;
    options.shouldStop = shouldStop;
    const sicnu::outputs::ExportResult result = sicnu::outputs::exportOutputsToDirectory(
        stage.records, stage.stagingDestPath, options );

    if ( result.status == sicnu::outputs::ExportStatus::InvalidDestination ||
         result.status == sicnu::outputs::ExportStatus::IoError )
    {
        outcome.result = SpatialToolResult::failure( result.error,
                                                     sicnu::outputs::exportStatusToString( result.status ),
                                                     "io", false );
        return outcome;
    }
    outcome.kernelOk = result.status == sicnu::outputs::ExportStatus::Success
                       || result.status == sicnu::outputs::ExportStatus::Partial;
    outcome.stagedManifest = result.manifestPath;

    // Cancellation: the kernel recorded the uncopied entries honestly, but
    // a cancelled copilot delivery must leave the destination untouched and
    // no residue — remove the staged tree and report the typed mark. The
    // post-run flag poll also covers the race where the flag was set after
    // the copy loop finished (nothing published either way).
    if ( shouldStop && shouldStop() )
    {
        abandonAssetExportStaging( stage );
        outcome.cancelled = true;
        outcome.kernelOk = false;
        outcome.stagedManifest.clear();
        outcome.stagedZip.clear();
        return outcome;
    }

    Json::Value out( Json::objectValue );
    out["status"] = sicnu::outputs::exportStatusToString( result.status );
    out["manifestPath"] = result.manifestPath;
    out["copied"] = result.copied;
    out["missing"] = result.missing;
    out["failed"] = result.failed;
    out["totalBytes"] = ( Json::Int64 ) result.totalBytes;
    out["destination"] = stage.destPath;

    // Optional zip deliverable (Qt-side adapter; the export itself stays a
    // directory + manifest on disk). The zip is built over the STAGED tree
    // and lands at the staging zip path; the commit stage renames it onto
    // the final zip path. When the kernel produced no tree (budget
    // refusal), the fast-fail zip attempt targets the requested destination
    // directly so the error text matches the inline path verbatim.
    if ( stage.wantZip )
    {
        const QString zipSourceDir = outcome.kernelOk
                                         ? QString::fromStdString( stage.stagingDestPath )
                                         : stage.destPathQt;
        QString zipError;
        if ( !zipExportedDirectory( zipSourceDir, QString::fromStdString( stage.stagingZipPath ), &zipError ) )
        {
            out["zipFailed"] = true;
            out["zipError"] = zipError.toStdString();
        }
        else
            outcome.stagedZip = stage.stagingZipPath;
    }

    // Optional verification pass against the (staged) manifest — the bytes
    // the commit publishes are exactly these.
    if ( stage.verify )
    {
        const std::string mismatch = sicnu::outputs::verifyExportedTree( result.manifestPath );
        out["verified"] = mismatch.empty();
        if ( !mismatch.empty() )
            out["verifyError"] = mismatch;
    }
    // Post-delivery re-poll: a cancel landing after the post-kernel poll but
    // during the zip/verify tail would strand the staged tree/zip — the host
    // drops such outcomes (run already cancelling) without committing, so
    // the worker removes its own staging here as well (D19).
    if ( shouldStop && shouldStop() )
    {
        abandonAssetExportStaging( stage );
        outcome.cancelled = true;
        outcome.kernelOk = false;
        outcome.stagedManifest.clear();
        outcome.stagedZip.clear();
        return outcome;
    }
    outcome.result = SpatialToolResult::ok( out );
    return outcome;
}

SpatialToolResult commitAssetExportStage( const AssetExportStage &stage,
                                          const AssetExportOutcome &outcome )
{
    if ( outcome.cancelled )
    {
        // Defensive: hosts drop cancelled outcomes before committing (the
        // staging tree was already removed by the run stage).
        return SpatialToolResult::failure( "export cancelled", "EXPORT_CANCELLED", "io", true );
    }
    if ( !outcome.kernelOk )
        return outcome.result; // typed kernel refusal or the zero envelope — nothing staged

    namespace fs = std::filesystem;
    const fs::path staged = sicnu::portable::pathFromUtf8( stage.stagingDestPath );
    const fs::path dest = sicnu::portable::pathFromUtf8( stage.destPath );
    std::error_code ec;
    fs::rename( staged, dest, ec );
    if ( ec )
    {
        // Kernel parity: a destination that appeared between the pre-flight
        // check and this rename FAILS CLOSED — never merge staged files
        // into a tree someone else created. Transient rename failures retry
        // once; a recursive copy fallback would risk exactly the
        // half-populated / merged-destination outcomes the contract forbids.
        std::error_code existsEc;
        if ( fs::exists( dest, existsEc ) )
        {
            abandonAssetExportStaging( stage );
            return SpatialToolResult::failure( "destination appeared concurrently: " + stage.destPath,
                                               sicnu::outputs::exportStatusToString(
                                                   sicnu::outputs::ExportStatus::InvalidDestination ),
                                               "io", false );
        }
        ec.clear();
        fs::rename( staged, dest, ec );
        if ( ec )
        {
            abandonAssetExportStaging( stage );
            return SpatialToolResult::failure( "publish failed: " + ec.message(),
                                               sicnu::outputs::exportStatusToString(
                                                   sicnu::outputs::ExportStatus::IoError ),
                                               "io", false );
        }
    }

    SpatialToolResult finalResult = outcome.result;
    Json::Value &out = finalResult.output;
    // The staged manifest moved with the rename — repoint at its published
    // location (computed on the requested path exactly like the kernel does).
    out["manifestPath"] = sicnu::portable::pathToUtf8( sicnu::portable::pathFromUtf8( stage.destPath ) / "manifest.json" );

    // Zip publish: staged zip → final zip path (atomic replace, X-EN-04-F16).
    if ( stage.wantZip && !outcome.stagedZip.empty() )
    {
        if ( !sicnu::geo::atomic_fs::renameReplaceQuiet( outcome.stagedZip, stage.zipPath ) )
        {
            // A failed publish never destroys a previous deliverable; the
            // caller can still read the directory export's envelope, with
            // zipFailed marking the delivery (same shape as the inline zip
            // failure).
            out["zipFailed"] = true;
            out["zipError"] = QStringLiteral( "cannot publish zip %1 (fresh archive kept at %2)" )
                                  .arg( QString::fromStdString( stage.zipPath ),
                                        QString::fromStdString( outcome.stagedZip ) )
                                  .toStdString();
        }
        else
            out["zipPath"] = stage.zipPath;
    }
    return finalResult;
}

QVector<sicnu::outputs::OutputRecord> collectOutputRecords( const sicnu::data::DataManager *dataManager,
                                                            const sicnu::workspace::WorkspaceService *workspace,
                                                            bool *truncatedOut )
{
    QVector<sicnu::outputs::OutputRecord> records;
    if ( truncatedOut )
        *truncatedOut = false;
    if ( !workspace || !workspace->isStoreOpen() )
        return records;

    const QVector<GovernedAsset> rows = workspace->store().allAssets( kMaxOutputScanRows );
    // The mirror hit the scan cap: assets past it are invisible to this
    // snapshot — disclose, never silently hide.
    if ( truncatedOut )
        *truncatedOut = rows.size() >= kMaxOutputScanRows;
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
    // Publish atomically: zip to a unique temp path first, then move over
    // the target. Zipping straight onto the target would destroy the
    // previous deliverable on failure, and (overwrite=false being ZIP_CREATE
    // without ZIP_EXCL) silently APPEND duplicate entries to a stale archive
    // that could not be removed.
    const QString tempZip = QStringLiteral( "%1.tmp-%2-%3" )
                                .arg( zipPath )
                                .arg( QCoreApplication::applicationPid() )
                                .arg( QDateTime::currentMSecsSinceEpoch() );
    if ( !QgsZipUtils::zip( tempZip, files, /*overwrite=*/false ) )
    {
        QFile::remove( tempZip );
        if ( error )
            *error = QStringLiteral( "zip failed for %1" ).arg( zipPath );
        return false;
    }
    // Atomic replace (X-EN-04-F16): publishing the fresh archive must never
    // pass through a state where the previous deliverable is already deleted
    // — renameReplaceQuiet is rename(2)/MoveFileExW(REPLACE_EXISTING).
    if ( !sicnu::geo::atomic_fs::renameReplaceQuiet( tempZip.toUtf8().toStdString(),
                                                     zipPath.toUtf8().toStdString() ) )
    {
        if ( error )
            *error = QStringLiteral( "cannot publish zip %1 (fresh archive kept at %2)" )
                         .arg( zipPath, tempZip );
        return false;
    }
    return true;
}

void registerGovernanceTools()
{
    // Phase-4 (WP A): archived outputs stay readable through MCP
    // resources/read as well. Tool registration is the one seam every host
    // (GUI shell and --mcp main) already runs, so the resources/read ledger
    // resolver rides here — the protocol dispatch (mcp_server.cpp) stays
    // untouched for this track.
    sicnu::agent::setArchiveLedgerResolver(
        []( sicnu::outputs::ArchiveLedger &ledger )
        {
            const auto &services = AgentServices::instance();
            return loadWorkspaceArchiveLedger( services.workspaceService(), ledger );
        } );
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
