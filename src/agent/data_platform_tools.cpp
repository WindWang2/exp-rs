// data_platform_tools.cpp — implementations for the dataset:/experiment:/
// reproducibility: MCP surface. See data_platform_tools.h for the contract.
#include "data_platform_tools.h"

#include "dataset/annotation.h"
#include "dataset/dataset_qa_report.h"
#include "dataset/dataset_quality.h"
#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/dataset_version.h"
#include "dataset/foundry_service.h"
#include "dataset/label_schema.h"
#include "dataset/leakage_audit.h"
#include "dataset/sample.h"
#include "dataset/sample_catalog.h"
#include "dataset/split.h"
#include "dataset/wkt.h"
#include "experiment/benchmark_compare.h"
#include "experiment/benchmark_definition.h"
#include "experiment/benchmark_service.h"
#include "experiment/comparison_ext.h"
#include "experiment/experiment_store.h"
#include "experiment/experiment_types.h"
#include "experiment/replay_readiness.h"
#include "experiment/reproduction_bundle.h"
// RS14 suitability tools: the adapter lives INSIDE sicnu_suitability so it is
// testable without linking the agent library; this file only registers and
// dispatches (see suitability/suitability_agent_adapter.h for the contract).
#include "suitability/suitability_agent_adapter.h"
#include "science_context/agent_adapter.h"
#include "science_context/capability_facts.h"
// Live capability authorities for the science tools (single store per kind):
#include "agent/harness/capability_knowledge.h"
#include "recipes/recipe_registry.h"
#include "science_context/gdal_asset_source.h"
#include "science_context/live_asset_resolver.h"
#include "agent/spatial_tools/spatial_tool.h"
#include "operators/framework/rs_operator_registry.h"
// Track 04 preflight live integration: preflight:check is a THIN shell over
// the Qt-free engine adapter — facts via the passport projection, capability
// via the harness knowledge, temporal via the workspace catalog.
#include "preflight/runtime_adapter.h"
#include "preflight/asset_state_adapter.h"
#include "processing/algorithms/temporal/temporal_workspace.h"
#include "processing/algorithms/temporal/temporal_collection.h"
#include "data/data_manager.h"
#include "data/collection_types.h"
#include "scientific_state/asset_state_json.h"
#include <json/json.h>
#include <memory>
#include <optional>
#include <QJsonDocument>
#include <QByteArray>
// Workspace containment authority (surfacePathOutsideWorkspace): store and
// bundle paths must honour the SAME SICNU_MCP_WORKSPACE rule the MCP gate
// validates with (#1033 containment contract for this surface).
#include "tool_catalog/surface_registry.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>
#include <stdexcept>

namespace sicnu::agent
{

using namespace sicnu::dataset;
// The D19 benchmark wrappers reach sicnu::experiment names; every use in
// this TU is qualified today, so this single directive is the whole
// dependency. It used to be stacked three times next to three
// using-declarations of BenchmarkService, each comment claiming to be THE
// build-unblock fix — a using-directive is idempotent, so one copy covers
// every use; keep it here and nowhere else.
using namespace sicnu::experiment;

namespace
{

constexpr int kDefaultLimit = 50;
constexpr int kMaxLimit = 500;
constexpr int kMaxGroupBuckets = 100;   // dataset:stats by_group cap
constexpr int kMaxVersionsListed = 1000;

QVariantMap toVariant( const QJsonObject &json ) { return json.toVariantMap(); }

int pageLimit( const QVariant &value )
{
    bool ok = false;
    int limit = value.toInt( &ok );
    if ( !ok || limit <= 0 )
        limit = kDefaultLimit;
    return qMin( limit, kMaxLimit );
}

qint64 pageCursor( const QVariant &value )
{
    const qint64 cursor = value.toLongLong();
    return cursor > 0 ? cursor : 0;
}

[[noreturn]] void fail( const QString &message ) { throw std::runtime_error( message.toStdString() ); }

/// Anchors a caller-supplied filesystem path to the SICNU_MCP_WORKSPACE root
/// exactly the way the MCP gate (surfacePathOutsideWorkspace) classifies it:
/// a relative path is resolved against the workspace BEFORE a store/bundle is
/// opened, so the location that gets opened IS the location that was
/// validated — a relative dataset_db with CWD != workspace used to slip past
/// the gate (validated <workspace>/<path>, opened <cwd>/<path>: fail-open).
/// Absolute, home-relative (~), and URL/vsi-scheme references are returned
/// unchanged: the gate either approved those as-is or rejected them. With the
/// env unset this is the identity (CWD-relative behavior unchanged).
/// Classification and joining both use the RAW argument — trimming here would
/// class " /abs/x" as absolute (it is relative to the gate) and re-open the
/// workspace escape the gate had closed.
QString anchoredWorkspacePath( const QString &raw )
{
    const QString workspace = qEnvironmentVariable( "SICNU_MCP_WORKSPACE" );
    if ( workspace.isEmpty() || raw.isEmpty() )
        return raw;
    if ( QFileInfo( raw ).isAbsolute() || raw.startsWith( QLatin1Char( '~' ) ) )
        return raw;
    const QString lowered = raw.toLower();
    if ( lowered.startsWith( QStringLiteral( "http://" ) )
         || lowered.startsWith( QStringLiteral( "https://" ) )
         || lowered.startsWith( QStringLiteral( "file://" ) )
         || lowered.startsWith( QStringLiteral( "/vsi" ) ) )
        return raw;
    // Join the RAW string, byte-for-byte the gate's relative branch: the gate
    // validated QDir(workspace).filePath(raw), so that exact path is opened.
    return QDir( workspace ).filePath( raw );
}

/// artifactAvailable oracle with the workspace containment applied: a
/// recorded artifact path that resolves outside the configured sandbox is
/// reported UNAVAILABLE instead of stat()-probing it — recorded paths come
/// from database rows (never from the argument tree), so the argument-level
/// gate never saw them, and existence/size of sandbox-external files must
/// not leak through this surface. With no sandbox configured, behavior is
/// unchanged.
std::function<bool( const QString &path, qint64 sizeBytes )> containedArtifactChecker()
{
    return []( const QString &path, qint64 sizeBytes ) {
        const QString workspace = qEnvironmentVariable( "SICNU_MCP_WORKSPACE" );
        if ( workspace.isEmpty() )
        {
            // No sandbox configured: master behavior (probe the recorded path).
            const QFileInfo info( path );
            return info.exists() && ( sizeBytes <= 0 || info.size() == sizeBytes );
        }
        // Resolve FIRST, then classify and stat the SAME resolved path: a
        // bare relative artifact name recorded in a bundle is
        // workspace-relative for the gate but was CWD-relative for the probe,
        // which leaked existence/size of <cwd> files into the report.
        const QString resolved = anchoredWorkspacePath( path );
        if ( sicnu::agent::tool_catalog::surfacePathOutsideWorkspace( resolved, workspace ) )
            return false;
        const QFileInfo info( resolved );
        return info.exists() && ( sizeBytes <= 0 || info.size() == sizeBytes );
    };
}

std::unique_ptr<DatasetStore> openDatasetStore( const QVariantMap &args )
{
    const QString dbPath = args.value( QStringLiteral( "dataset_db" ) ).toString();
    if ( dbPath.isEmpty() )
        fail( QStringLiteral( "dataset_db is required" ) );
    const QString anchored = anchoredWorkspacePath( dbPath );
    auto store = std::make_unique<DatasetStore>();
    QString error;
    if ( !store->open( anchored, &error ) )
        fail( QStringLiteral( "cannot open dataset_db at '%1'%2" )
                  .arg( anchored, error.isEmpty() ? QString() : QStringLiteral( ": " ) + error ) );
    return store;
}

std::unique_ptr<sicnu::experiment::ExperimentStore> openExperimentStore( const QVariantMap &args )
{
    const QString dbPath = args.value( QStringLiteral( "experiment_db" ) ).toString();
    if ( dbPath.isEmpty() )
        fail( QStringLiteral( "experiment_db is required" ) );
    const QString anchored = anchoredWorkspacePath( dbPath );
    auto store = std::make_unique<sicnu::experiment::ExperimentStore>();
    QString error;
    if ( !store->open( anchored, &error ) )
        fail( QStringLiteral( "cannot open experiment_db at '%1'%2" )
                  .arg( anchored, error.isEmpty() ? QString() : QStringLiteral( ": " ) + error ) );
    return store;
}

DatasetVersionId parseVersionId( const QVariantMap &args, const char *key = "version" )
{
    const QString text = args.value( QLatin1String( key ) ).toString();
    const auto id = DatasetVersionId::fromString( text );
    if ( !id )
        fail( QStringLiteral( "%1 is not a valid dataset version id: '%2'" ).arg( QLatin1String( key ), text ) );
    return id.value();
}

QJsonArray diagnosticsArray( const QVector<sicnu::data::Diagnostic> &diagnostics )
{
    QJsonArray array;
    for ( const auto &diagnostic : diagnostics )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "code" ), diagnostic.code );
        item.insert( QStringLiteral( "message" ), diagnostic.message );
        item.insert( QStringLiteral( "severity" ),
                     diagnostic.severity == sicnu::data::DiagnosticSeverity::Error
                         ? QStringLiteral( "error" )
                         : ( diagnostic.severity == sicnu::data::DiagnosticSeverity::Warning
                                 ? QStringLiteral( "warning" )
                                 : QStringLiteral( "info" ) ) );
        array.append( item );
    }
    return array;
}

QJsonObject versionSummary( const DatasetVersionRecord &record )
{
    QJsonObject json;
    json.insert( QStringLiteral( "version_id" ), record.versionId() );
    json.insert( QStringLiteral( "dataset_id" ), record.datasetId() );
    json.insert( QStringLiteral( "parent_version_id" ), record.parentVersionId() );
    json.insert( QStringLiteral( "status" ), datasetVersionStatusToString( record.status() ) );
    json.insert( QStringLiteral( "quality_level" ),
                 datasetQualityLevelToString( record.qualityLevel() ) );
    json.insert( QStringLiteral( "fingerprint" ), record.fingerprint() );
    json.insert( QStringLiteral( "note" ), record.note() );
    json.insert( QStringLiteral( "created_at_utc" ), record.createdAtUtc().toString( Qt::ISODate ) );
    if ( record.committedAtUtc().isValid() )
        json.insert( QStringLiteral( "committed_at_utc" ),
                     record.committedAtUtc().toString( Qt::ISODate ) );
    return json;
}

QJsonObject runSummary( const sicnu::experiment::ExperimentRun &run )
{
    QJsonObject json;
    json.insert( QStringLiteral( "run_id" ), run.runId() );
    json.insert( QStringLiteral( "experiment_id" ), run.experimentId() );
    json.insert( QStringLiteral( "status" ), runStatusToString( run.status() ) );
    json.insert( QStringLiteral( "algorithm_id" ), run.algorithmId() );
    json.insert( QStringLiteral( "algorithm_version" ), run.algorithmVersion() );
    json.insert( QStringLiteral( "dataset_version_id" ), run.datasetVersionId() );
    json.insert( QStringLiteral( "dataset_fingerprint" ), run.datasetFingerprint() );
    json.insert( QStringLiteral( "split_manifest_id" ), run.splitManifestId() );
    json.insert( QStringLiteral( "split_fingerprint" ), run.splitFingerprint() );
    json.insert( QStringLiteral( "model_id" ), run.modelId() );
    json.insert( QStringLiteral( "model_digest" ), run.modelDigest() );
    json.insert( QStringLiteral( "seed" ), qint64( run.seed() ) );
    json.insert( QStringLiteral( "determinism" ), determinismGradeToString( run.determinism() ) );
    json.insert( QStringLiteral( "created_at_utc" ), run.createdAtUtc().toString( Qt::ISODate ) );
    json.insert( QStringLiteral( "finished_at_utc" ), run.finishedAtUtc().toString( Qt::ISODate ) );
    return json;
}

QJsonObject runDetail( const sicnu::experiment::ExperimentRun &run )
{
    QJsonObject json = runSummary( run );
    // Full identity detail for an inspected run.
    json.insert( QStringLiteral( "parameters" ),
                 sicnu::experiment::RunEnvironment::redactSecretKeys( run.parameters() ) );
    json.insert( QStringLiteral( "config_hash" ), run.configHash() );
    json.insert( QStringLiteral( "execution_fingerprint" ),
                 sicnu::experiment::runExecutionFingerprint( run.executionIdentity() ) );
    json.insert( QStringLiteral( "result_fingerprint" ), run.resultFingerprint() );
    json.insert( QStringLiteral( "determinism_note" ), run.determinismNote() );
    json.insert( QStringLiteral( "software_revision" ), run.softwareRevision() );
    json.insert( QStringLiteral( "execution_ref" ), run.executionRef() );
    json.insert( QStringLiteral( "started_at_utc" ), run.startedAtUtc().toString( Qt::ISODate ) );
    json.insert( QStringLiteral( "metrics" ),
                 sicnu::experiment::RunEnvironment::redactSecretKeys( run.metrics() ) );
    json.insert( QStringLiteral( "environment" ),
                 sicnu::experiment::RunEnvironment::redactSecretKeys( run.environment().redacted().toJson() ) );
    QJsonArray artifacts;
    for ( const auto &artifact : run.artifacts() )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "path" ), artifact.path );
        item.insert( QStringLiteral( "role" ), artifact.role );
        item.insert( QStringLiteral( "digest" ), artifact.digest );
        item.insert( QStringLiteral( "size_bytes" ), artifact.sizeBytes );
        artifacts.append( item );
    }
    json.insert( QStringLiteral( "artifacts" ), artifacts );
    return json;
}

QVariantMap finishPage( QJsonObject data, qint64 total, qint64 offset, int limit )
{
    const qint64 next = offset + limit;
    data.insert( QStringLiteral( "total" ), total );
    data.insert( QStringLiteral( "next_cursor" ), next < total ? next : -1 );
    return toVariant( data );
}

// --- dataset:* -----------------------------------------------------------

QVariantMap datasetList( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const int limit = pageLimit( args.value( QStringLiteral( "limit" ) ) );
    const qint64 cursor = pageCursor( args.value( QStringLiteral( "cursor" ) ) );
    const auto page = store->listDatasets( cursor, limit );
    if ( !page )
        fail( QStringLiteral( "dataset listing failed: %1" )
                  .arg( page.diagnostics().isEmpty()
                            ? QStringLiteral( "unknown error" )
                            : page.diagnostics().first().message ) );
    QJsonArray rows;
    for ( const QVariantMap &row : page.value().second )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "id" ), row.value( QStringLiteral( "id" ) ).toString() );
        item.insert( QStringLiteral( "name" ), row.value( QStringLiteral( "name" ) ).toString() );
        item.insert( QStringLiteral( "description" ),
                     row.value( QStringLiteral( "description" ) ).toString() );
        rows.append( item );
    }
    QJsonObject data;
    data.insert( QStringLiteral( "datasets" ), rows );
    return finishPage( data, page.value().first, cursor, limit );
}

QJsonObject manifestOfVersion( DatasetStore &store, const DatasetVersionId &versionId )
{
    const auto record = store.versionById( versionId );
    if ( !record )
        fail( QStringLiteral( "dataset version not found: %1" ).arg( versionId.toString() ) );
    const auto manifest =
        DatasetManifest::fromJson( QJsonDocument::fromJson( record->manifestJson().toUtf8() ).object() );
    if ( !manifest )
        fail( QStringLiteral( "stored manifest of %1 does not parse" ).arg( versionId.toString() ) );
    return manifest->toJson();
}

QVariantMap datasetInspect( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const QString datasetText = args.value( QStringLiteral( "dataset" ) ).toString();
    const bool hasVersion = args.contains( QStringLiteral( "version" ) ) &&
                            !args.value( QStringLiteral( "version" ) ).toString().isEmpty();
    if ( hasVersion )
    {
        const auto versionId = parseVersionId( args );
        const auto record = store->versionById( versionId );
        if ( !record )
            fail( QStringLiteral( "dataset version not found: %1" ).arg( versionId.toString() ) );
        QJsonObject data = versionSummary( record.value() );
        data.insert( QStringLiteral( "manifest" ), manifestOfVersion( *store, versionId ) );
        data.insert( QStringLiteral( "sample_count" ), store->sampleCount( versionId ) );
        QJsonArray splits;
        for ( const auto &manifest : store->splitManifestsForVersion( versionId ) )
        {
            QJsonObject item;
            item.insert( QStringLiteral( "manifest_id" ), manifest.manifestId() );
            item.insert( QStringLiteral( "method" ),
                         splitMethodToString( manifest.config().method ) );
            item.insert( QStringLiteral( "fingerprint" ), manifest.fingerprint() );
            splits.append( item );
        }
        data.insert( QStringLiteral( "split_manifests" ), splits );
        return toVariant( data );
    }
    if ( datasetText.isEmpty() )
        fail( QStringLiteral( "dataset or version is required" ) );
    const auto datasetId = DatasetId::fromString( datasetText );
    if ( !datasetId )
        fail( QStringLiteral( "dataset is not a valid id: '%1'" ).arg( datasetText ) );
    const auto record = store->datasetById( datasetId.value() );
    if ( !record )
        fail( QStringLiteral( "dataset not found: %1" ).arg( datasetText ) );
    QJsonObject data = QJsonObject::fromVariantMap( record.value() );
    const auto versions = store->versionsOfDataset( datasetId.value() );
    QJsonArray rows;
    int count = 0;
    for ( const auto &entry : versions )
    {
        if ( ++count > kMaxVersionsListed )
            break;
        rows.append( versionSummary( entry ) );
    }
    data.insert( QStringLiteral( "versions" ), rows );
    data.insert( QStringLiteral( "versions_truncated" ), versions.size() > kMaxVersionsListed );
    return toVariant( data );
}

QVariantMap datasetVersionList( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const QString datasetText = args.value( QStringLiteral( "dataset" ) ).toString();
    const auto datasetId = DatasetId::fromString( datasetText );
    if ( !datasetId )
        fail( QStringLiteral( "dataset is not a valid id: '%1'" ).arg( datasetText ) );
    const auto versions = store->versionsOfDataset( datasetId.value() );
    QJsonArray rows;
    int count = 0;
    for ( const auto &entry : versions )
    {
        if ( ++count > kMaxVersionsListed )
            break;
        rows.append( versionSummary( entry ) );
    }
    QJsonObject data;
    data.insert( QStringLiteral( "dataset_id" ), datasetText );
    data.insert( QStringLiteral( "versions" ), rows );
    data.insert( QStringLiteral( "total" ), qint64( versions.size() ) );
    data.insert( QStringLiteral( "truncated" ), versions.size() > kMaxVersionsListed );
    return toVariant( data );
}

QVariantMap datasetDiff( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const auto load = [&]( const char *key ) -> DatasetManifest {
        const auto versionId = parseVersionId( args, key );
        const auto record = store->versionById( versionId );
        if ( !record )
            fail( QStringLiteral( "dataset version not found: %1" ).arg( versionId.toString() ) );
        const auto manifest = DatasetManifest::fromJson(
            QJsonDocument::fromJson( record->manifestJson().toUtf8() ).object() );
        if ( !manifest )
            fail( QStringLiteral( "stored manifest of %1 does not parse" ).arg( versionId.toString() ) );
        return manifest.value();
    };
    const auto from = load( "from" );
    const auto to = load( "to" );
    const auto diff = diffManifests( from, to );
    if ( !diff )
        fail( QStringLiteral( "diff failed: %1" )
                  .arg( diff.diagnostics().isEmpty() ? QStringLiteral( "unknown error" )
                                                     : diff.diagnostics().first().message ) );
    QJsonObject data;
    data.insert( QStringLiteral( "diff" ), diff.value().toJson() );
    return toVariant( data );
}

QVariantMap datasetStats( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const auto versionId = parseVersionId( args );
    QHash<QString, qint64> byKind;
    QHash<QString, qint64> byGroup;
    qint64 total = 0;
    bool groupsTruncated = false;
    // #1184 / R1-agent-P2-08: keyset paging — OFFSET paging re-reads O(offset)
    // rows per page, so a large version was O(n²) and stalled the tool.
    QString cursor;
    while ( true )
    {
        const auto page = store->samplesPageCursor( versionId, cursor, DatasetStore::kMaxPageSize );
        if ( !page )
        {
            const QString detail = page.diagnostics().isEmpty()
                                       ? QStringLiteral( "unknown store error" )
                                       : page.diagnostics().first().message;
            fail( QStringLiteral( "sample page failed: %1" ).arg( detail ) );
        }
        if ( page.value().samples.isEmpty() )
            break;
        for ( const auto &sample : page.value().samples )
        {
            ++total;
            ++byKind[sampleKindToString( sample.kind() )];
            const QString group = sample.groupId().isEmpty() ? QStringLiteral( "(ungrouped)" )
                                                             : sample.groupId();
            if ( byGroup.contains( group ) )
                ++byGroup[group];
            else if ( byGroup.size() < kMaxGroupBuckets )
                byGroup[group] = 1;
            else
                groupsTruncated = true;
        }
        if ( page.value().nextCursor.isEmpty() )
            break;
        cursor = page.value().nextCursor;
    }
    QJsonObject byKindJson;
    for ( auto it = byKind.constBegin(); it != byKind.constEnd(); ++it )
        byKindJson.insert( it.key(), it.value() );
    // Buckets sorted by descending count, ties by name — deterministic output.
    QList<QPair<QString, qint64>> groupBuckets;
    for ( auto it = byGroup.constBegin(); it != byGroup.constEnd(); ++it )
        groupBuckets.append( qMakePair( it.key(), it.value() ) );
    std::sort( groupBuckets.begin(), groupBuckets.end(),
               []( const QPair<QString, qint64> &a, const QPair<QString, qint64> &b ) {
                   if ( a.second != b.second )
                       return a.second > b.second;
                   return a.first < b.first;
               } );
    QJsonObject byGroupJson;
    for ( const auto &bucket : groupBuckets )
        byGroupJson.insert( bucket.first, bucket.second );
    QJsonObject data;
    data.insert( QStringLiteral( "version" ), args.value( QStringLiteral( "version" ) ).toString() );
    data.insert( QStringLiteral( "sample_count" ), total );
    data.insert( QStringLiteral( "by_kind" ), byKindJson );
    data.insert( QStringLiteral( "by_group" ), byGroupJson );
    data.insert( QStringLiteral( "by_group_truncated" ), groupsTruncated );
    return toVariant( data );
}

QVariantMap datasetValidate( const QVariantMap &args )
{
    // READ-ONLY validation: the stored manifest is checked under exactly the
    // strict reader contract consumers use. No staging (staging is a state
    // change and belongs to the management CLI's `dataset validate`).
    auto store = openDatasetStore( args );
    const auto versionId = parseVersionId( args );
    const auto record = store->versionById( versionId );
    if ( !record )
        fail( QStringLiteral( "dataset version not found: %1" ).arg( versionId.toString() ) );
    const auto parsed = DatasetManifest::fromJson(
        QJsonDocument::fromJson( record->manifestJson().toUtf8() ).object() );
    QJsonObject data;
    data.insert( QStringLiteral( "version" ), versionId.toString() );
    data.insert( QStringLiteral( "status" ),
                 datasetVersionStatusToString( record->status() ) );
    data.insert( QStringLiteral( "valid" ), parsed.has_value() );
    if ( parsed )
        data.insert( QStringLiteral( "fingerprint" ), record->fingerprint() );
    else
        data.insert( QStringLiteral( "diagnostics" ),
                     diagnosticsArray( parsed.diagnostics() ) );
    // Truthful: an invalid manifest is a completed inspection with a false
    // flag, NOT a thrown tool error — the caller asked "is this valid?".
    return toVariant( data );
}

QVariantMap datasetLabelSchema( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const QString schemaId = args.value( QStringLiteral( "schema_id" ) ).toString();
    if ( schemaId.isEmpty() )
        fail( QStringLiteral( "schema_id is required" ) );
    QJsonObject data;
    if ( args.contains( QStringLiteral( "schema_version" ) ) )
    {
        const quint64 version = args.value( QStringLiteral( "schema_version" ) ).toULongLong();
        const auto schema = store->labelSchema( schemaId, version );
        if ( !schema )
            fail( QStringLiteral( "label schema not found: %1@%2" ).arg( schemaId ).arg( version ) );
        data.insert( QStringLiteral( "schema" ), schema->toJson() );
    }
    else
    {
        const auto versions = store->labelSchemaVersions( schemaId );
        QJsonArray rows;
        for ( const auto &entry : versions )
        {
            QJsonObject item;
            item.insert( QStringLiteral( "version" ), qint64( entry.first ) );
            item.insert( QStringLiteral( "fingerprint" ), entry.second );
            rows.append( item );
        }
        data.insert( QStringLiteral( "schema_id" ), schemaId );
        data.insert( QStringLiteral( "versions" ), rows );
    }
    return toVariant( data );
}

QJsonObject splitSummaryJson( const SplitManifest &manifest )
{
    QJsonObject json;
    json.insert( QStringLiteral( "manifest_id" ), manifest.manifestId() );
    json.insert( QStringLiteral( "dataset_version_id" ), manifest.datasetVersionId() );
    json.insert( QStringLiteral( "config" ), manifest.config().toJson() );
    json.insert( QStringLiteral( "determinism" ), determinismGradeToString( manifest.determinism() ) );
    if ( !manifest.determinismNote().isEmpty() )
        json.insert( QStringLiteral( "determinism_note" ), manifest.determinismNote() );
    json.insert( QStringLiteral( "fingerprint" ), manifest.fingerprint() );
    json.insert( QStringLiteral( "note" ), manifest.note() );
    json.insert( QStringLiteral( "created_at_utc" ),
                 manifest.createdAtUtc().toString( Qt::ISODate ) );
    json.insert( QStringLiteral( "leakage_summary" ), manifest.leakageSummary() );
    // Role/fold distribution — the shape a consumer needs before materializing.
    QHash<QString, qint64> roleCounts;
    QHash<int, qint64> foldCounts;
    for ( const auto &assignment : manifest.assignments() )
    {
        ++roleCounts[splitRoleToString( assignment.role )];
        if ( assignment.fold >= 0 )
            ++foldCounts[assignment.fold];
    }
    QJsonObject roles;
    for ( auto it = roleCounts.constBegin(); it != roleCounts.constEnd(); ++it )
        roles.insert( it.key(), it.value() );
    json.insert( QStringLiteral( "role_counts" ), roles );
    if ( !foldCounts.isEmpty() )
    {
        QJsonObject folds;
        for ( auto it = foldCounts.constBegin(); it != foldCounts.constEnd(); ++it )
            folds.insert( QString::number( it.key() ), it.value() );
        json.insert( QStringLiteral( "fold_counts" ), folds );
    }
    return json;
}

QVariantMap splitInspect( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const QString manifestId = args.value( QStringLiteral( "split_manifest_id" ) ).toString();
    if ( manifestId.isEmpty() )
    {
        const auto versionId = parseVersionId( args );
        const auto manifests = store->splitManifestsForVersion( versionId );
        QJsonArray rows;
        for ( const auto &manifest : manifests )
            rows.append( splitSummaryJson( manifest ) );
        QJsonObject data;
        data.insert( QStringLiteral( "manifests" ), rows );
        data.insert( QStringLiteral( "total" ), qint64( manifests.size() ) );
        return toVariant( data );
    }
    const auto manifest = store->splitManifestById( manifestId );
    if ( !manifest )
        fail( QStringLiteral( "split manifest not found: %1" ).arg( manifestId ) );
    QJsonObject data = splitSummaryJson( manifest.value() );
    // Optional assignments page (bounded; the full manifest may be 100k+ rows).
    if ( args.contains( QStringLiteral( "limit" ) ) )
    {
        const int limit = pageLimit( args.value( QStringLiteral( "limit" ) ) );
        const qint64 cursor = pageCursor( args.value( QStringLiteral( "cursor" ) ) );
        const auto &assignments = manifest->assignments();
        QJsonArray rows;
        const qint64 end = qMin( qint64( assignments.size() ), cursor + limit );
        for ( qint64 i = cursor; i < end; ++i )
        {
            QJsonObject item;
            item.insert( QStringLiteral( "sample_id" ), assignments[int( i )].sampleId );
            item.insert( QStringLiteral( "role" ),
                         splitRoleToString( assignments[int( i )].role ) );
            item.insert( QStringLiteral( "fold" ), assignments[int( i )].fold );
            rows.append( item );
        }
        data.insert( QStringLiteral( "assignments" ), rows );
        data.insert( QStringLiteral( "assignment_total" ), qint64( assignments.size() ) );
        data.insert( QStringLiteral( "next_cursor" ),
                     end < qint64( assignments.size() ) ? end : qint64( -1 ) );
    }
    return toVariant( data );
}

/// Assembles the flat audit view for one version from paged samples + tip
/// annotations. Evidence keys on the sample provenance document (see header).
/// Returns (samples, boundsUnknownCount).
QVector<AuditSample> assembleAuditSamples( DatasetStore &store,
                                           const DatasetVersionId &versionId,
                                           const SplitManifest &manifest,
                                           int *boundsUnknownOut, bool *scanCappedOut = nullptr )
{
    // Tip class per sample: latest annotation revision wins.
    QHash<QString, QString> classBySample;
    QVector<SampleRecord> samples;
    // R1-agent-P2-08: keyset paging (the OFFSET walk was O(n²) on a large
    // version and stalled dataset:leakage_audit mode=run).
    // #2312 AG-02-F03: the walk still needs a row ceiling — without one a
    // large version hangs the single-threaded MCP service for minutes and
    // the audit's memory grows unbounded. Same contract as the catalog
    // scan: cap and surface scan_capped honestly.
    constexpr qint64 kMaxAuditScan = 10000;
    bool capped = false;
    QString cursor;
    while ( static_cast<qint64>( samples.size() ) < kMaxAuditScan )
    {
        const qint64 pageLimit = qMin<qint64>(
            DatasetStore::kMaxPageSize, kMaxAuditScan - static_cast<qint64>( samples.size() ) );
        const auto page = store.samplesPageCursor( versionId, cursor, pageLimit );
        if ( !page )
        {
            const QString detail = page.diagnostics().isEmpty()
                                       ? QStringLiteral( "unknown store error" )
                                       : page.diagnostics().first().message;
            fail( QStringLiteral( "sample page failed: %1" ).arg( detail ) );
        }
        if ( page.value().samples.isEmpty() )
            break;
        for ( const auto &sample : page.value().samples )
        {
            samples.append( sample );
            // #2784: version-scoped — the audit walks one version's samples;
            // an unscoped query would let a newer version's labels into this
            // version's class table.
            const auto annotations = store.annotationsOfSample(
                sample.sampleId(), 1000, nullptr, sample.datasetVersionId() );
            for ( const auto &annotation : annotations )
            {
                if ( !annotation.classCode().isEmpty() )
                    classBySample[sample.sampleId()] = annotation.classCode();
            }
        }
        if ( page.value().nextCursor.isEmpty() )
            break;
        cursor = page.value().nextCursor;
    }
    if ( static_cast<qint64>( samples.size() ) >= kMaxAuditScan )
    {
        // A full page at the ceiling means more rows may exist; the audit
        // grades a truncation, not the version.
        capped = true;
    }
    if ( scanCappedOut )
        *scanCappedOut = capped;

    // Fold placements by sample id (fold manifests carry role Unassigned).
    QHash<QString, QPair<SplitRole, int>> placement;
    for ( const auto &assignment : manifest.assignments() )
        placement[assignment.sampleId] = qMakePair( assignment.role, assignment.fold );

    QVector<AuditSample> audit;
    audit.reserve( samples.size() );
    int boundsUnknown = 0;
    for ( const auto &sample : samples )
    {
        AuditSample item;
        item.input.sampleId = sample.sampleId();
        item.input.groupId = sample.groupId();
        item.input.classCode = classBySample.value( sample.sampleId() );
        item.input.timeMs = sample.timeUtc().isValid() ? sample.timeUtc().toMSecsSinceEpoch() : 0;
        const auto placementIt = placement.constFind( sample.sampleId() );
        if ( placementIt != placement.constEnd() )
        {
            item.role = placementIt->first;
            item.fold = placementIt->second;
        }
        const QJsonObject provenance = sample.provenance();
        item.sceneId = provenance.value( QStringLiteral( "scene_id" ) ).toString();
        if ( item.sceneId.isEmpty() )
            item.sceneId = sample.groupId(); // split.h fallback contract
        item.input.sceneId = item.sceneId;
        item.parentPolygonId = provenance.value( QStringLiteral( "parent_polygon_id" ) ).toString();
        item.sourceObjectId = provenance.value( QStringLiteral( "source_object_id" ) ).toString();
        item.parentSampleId = provenance.value( QStringLiteral( "parent_sample_id" ) ).toString();
        item.pseudoDerived = provenance.value( QStringLiteral( "pseudo_derived" ) ).toBool();
        item.eventGroup = provenance.value( QStringLiteral( "event_group" ) ).toString();
        item.input.eventGroup = item.eventGroup;
        item.contentDigest = provenance.value( QStringLiteral( "content_digest" ) ).toString();
        item.input.year = provenance.value( QStringLiteral( "year" ) ).toInt();

        // Bounds from the payload footprint (window/patch/polygon stored WKT)
        // or a point's ground coordinates. PixelSample carries only grid
        // column/row; without a geotransform it correctly stays unknown.
        QString footprint;
        double width = 0.0;
        double height = 0.0;
        double pointX = 0.0;
        double pointY = 0.0;
        bool hasPointBounds = false;
        struct PayloadVisitor
        {
            QString *footprint;
            double *width;
            double *height;
            double *pointX;
            double *pointY;
            bool *hasPointBounds;
            void operator()( const PointSample &point ) const
            {
                if ( std::isfinite( point.x ) && std::isfinite( point.y ) )
                {
                    *pointX = point.x;
                    *pointY = point.y;
                    *hasPointBounds = true;
                }
            }
            void operator()( const PixelSample & ) const {}
            void operator()( const WindowSample &window )
            {
                if ( !window.groundFootprintWkt.isEmpty() )
                    *footprint = window.groundFootprintWkt;
                *width = window.window.width;
                *height = window.window.height;
            }
            void operator()( const PatchSample &patch )
            {
                if ( !patch.groundFootprintWkt.isEmpty() )
                    *footprint = patch.groundFootprintWkt;
                *width = patch.window.width;
                *height = patch.window.height;
            }
            void operator()( const PolygonSample &polygon ) { *footprint = polygon.wkt; }
            void operator()( const ObjectSample & ) {}
            void operator()( const PairSample & ) {}
            void operator()( const TemporalSample & ) {}
            void operator()( const MultiModalSample & ) {}
            void operator()( const std::monostate & ) {}
        };
        std::visit( PayloadVisitor{ &footprint, &width, &height, &pointX, &pointY, &hasPointBounds },
                    sample.payload() );
        item.windowWidth = width;
        item.windowHeight = height;
        if ( hasPointBounds )
        {
            item.input.minX = item.input.maxX = pointX;
            item.input.minY = item.input.maxY = pointY;
            item.input.validBounds = true;
        }
        else if ( !footprint.isEmpty() )
        {
            const auto bounds = parseWktBounds( footprint );
            if ( bounds && bounds.value().size() == 4 )
            {
                item.input.minX = bounds.value()[0];
                item.input.minY = bounds.value()[1];
                item.input.maxX = bounds.value()[2];
                item.input.maxY = bounds.value()[3];
                item.input.validBounds = true;
            }
        }
        if ( !item.input.validBounds )
            ++boundsUnknown;
        audit.append( item );
    }
    if ( boundsUnknownOut )
        *boundsUnknownOut = boundsUnknown;
    return audit;
}

QVariantMap leakageAudit( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const QString manifestId = args.value( QStringLiteral( "split_manifest_id" ) ).toString();
    if ( manifestId.isEmpty() )
        fail( QStringLiteral( "split_manifest_id is required" ) );
    const QString mode = args.value( QStringLiteral( "mode" ) ).toString().isEmpty()
                             ? QStringLiteral( "stored" )
                             : args.value( QStringLiteral( "mode" ) ).toString();

    if ( mode == QLatin1String( "stored" ) )
    {
        const auto report = store->latestLeakageReport( manifestId );
        if ( !report )
            fail( QStringLiteral( "no stored leakage report for split manifest %1" )
                      .arg( manifestId ) );
        QJsonObject data;
        data.insert( QStringLiteral( "mode" ), QStringLiteral( "stored" ) );
        data.insert( QStringLiteral( "report" ), report->toJson() );
        return toVariant( data );
    }
    if ( mode != QLatin1String( "run" ) )
        fail( QStringLiteral( "mode must be 'stored' or 'run'" ) );

    const auto manifest = store->splitManifestById( manifestId );
    if ( !manifest )
        fail( QStringLiteral( "split manifest not found: %1" ).arg( manifestId ) );

    LeakageAuditConfig config;
    if ( args.contains( QStringLiteral( "checks" ) ) )
    {
        const QStringList checks =
            args.value( QStringLiteral( "checks" ) ).toString().split( ',', Qt::SkipEmptyParts );
        for ( QString check : checks )
            config.checks.append( check.trimmed() );
    }
    const auto numericThreshold = [ & ]( const char *key ) {
        const QString name = QString::fromLatin1( key );
        bool ok = false;
        const double value = args.value( name ).toDouble( &ok );
        if ( !ok )
            fail( QStringLiteral( "%1 must be a number" ).arg( name ) );
        // #2312 AG-02-F02: a negative distance/overlap threshold is not a
        // strict audit — it is a vacuous one. No pair can sit within a
        // negative distance, so the scan finds nothing and the audit passes
        // without evidence. Refuse it typed.
        if ( value < 0.0 )
            fail( QStringLiteral( "%1 must not be negative" ).arg( name ) );
        return value;
    };
    if ( args.contains( QStringLiteral( "distance_threshold" ) ) )
        config.distanceThreshold = numericThreshold( "distance_threshold" );
    if ( args.contains( QStringLiteral( "overlap_fraction_threshold" ) ) )
        config.overlapFractionThreshold = numericThreshold( "overlap_fraction_threshold" );
    if ( args.contains( QStringLiteral( "buffer_distance" ) ) )
        config.bufferDistance = numericThreshold( "buffer_distance" );

    int boundsUnknown = 0;
    const auto auditVersionId =
        DatasetVersionId::fromString( manifest->datasetVersionId() );
    if ( !auditVersionId )
        fail( QStringLiteral( "split manifest carries an invalid dataset version id" ) );
    bool scanCapped = false;
    const auto samples =
        assembleAuditSamples( *store, auditVersionId.value(), manifest.value(), &boundsUnknown,
                              &scanCapped );
    const auto report =
        LeakageAuditor::audit( manifest->datasetVersionId(), manifestId, samples, config );
    if ( !report )
        fail( QStringLiteral( "audit failed: %1" )
                  .arg( report.diagnostics().isEmpty() ? QStringLiteral( "unknown error" )
                                                       : report.diagnostics().first().message ) );
    // Persist the evidence the report cites (append-only; see store
    // contract). A persist failure FAILS the tool: an unpersisted report
    // would cite evidence the store cannot resolve.
    const auto saved = store->saveLeakageReport( report.value() );
    if ( !saved )
        fail( QStringLiteral( "audit evidence persistence failed: %1" )
                  .arg( saved.diagnostics().isEmpty()
                            ? QStringLiteral( "unknown error" )
                            : saved.diagnostics().first().message ) );

    QJsonObject data;
    data.insert( QStringLiteral( "mode" ), QStringLiteral( "run" ) );
    data.insert( QStringLiteral( "report" ), report.value().toJson() );
    data.insert( QStringLiteral( "bounds_unknown_count" ), boundsUnknown );
    data.insert( QStringLiteral( "scan_capped" ), scanCapped );
    data.insert( QStringLiteral( "scanned_samples" ), qint64( samples.size() ) );
    data.insert( QStringLiteral( "persisted" ), true );
    return toVariant( data );
}

// --- experiment:* -----------------------------------------------------------

QVariantMap experimentList( const QVariantMap &args )
{
    auto store = openExperimentStore( args );
    const int limit = pageLimit( args.value( QStringLiteral( "limit" ) ) );
    const qint64 cursor = pageCursor( args.value( QStringLiteral( "cursor" ) ) );
    const auto page = store->listExperiments( cursor, limit );
    if ( !page )
        fail( QStringLiteral( "experiment listing failed" ) );
    QJsonArray rows;
    for ( const auto &experiment : page.value().second )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "experiment_id" ), experiment.experimentId() );
        item.insert( QStringLiteral( "name" ), experiment.name() );
        item.insert( QStringLiteral( "objective" ), experiment.objective() );
        item.insert( QStringLiteral( "tags" ),
                     QJsonArray::fromStringList( experiment.tags() ) );
        item.insert( QStringLiteral( "run_count" ), qint64( experiment.runIds().size() ) );
        item.insert( QStringLiteral( "created_at_utc" ),
                     experiment.createdAtUtc().toString( Qt::ISODate ) );
        rows.append( item );
    }
    QJsonObject data;
    data.insert( QStringLiteral( "experiments" ), rows );
    return finishPage( data, page.value().first, cursor, limit );
}

QVariantMap experimentInspect( const QVariantMap &args )
{
    auto store = openExperimentStore( args );
    const QString runId = args.value( QStringLiteral( "run" ) ).toString();
    if ( !runId.isEmpty() )
    {
        const auto run = store->runById( runId );
        if ( !run )
            fail( QStringLiteral( "run not found: %1" ).arg( runId ) );
        QJsonObject data = runDetail( run.value() );
        const auto metricRecord = store->metricRecordForRun( runId );
        if ( metricRecord )
        {
            data.insert( QStringLiteral( "protocol" ), metricRecord->protocol.toJson() );
            data.insert( QStringLiteral( "metrics_record" ),
                         sicnu::experiment::RunEnvironment::redactSecretKeys( metricRecord->metrics ) );
        }
        return toVariant( data );
    }
    const QString experimentId = args.value( QStringLiteral( "experiment" ) ).toString();
    if ( experimentId.isEmpty() )
        fail( QStringLiteral( "experiment or run is required" ) );
    const auto experiment = store->experimentById( experimentId );
    if ( !experiment )
        fail( QStringLiteral( "experiment not found: %1" ).arg( experimentId ) );
    QJsonObject data = experiment->toJson();
    const auto runPage = store->listRuns( experimentId, QString(), QString(), 0,
                                         sicnu::experiment::ExperimentStore::kMaxPageSize );
    if ( !runPage )
    {
        const QString detail = runPage.diagnostics().isEmpty()
                                   ? QStringLiteral( "unknown store error" )
                                   : runPage.diagnostics().first().message;
        fail( QStringLiteral( "run listing failed: %1" ).arg( detail ) );
    }
    QJsonArray rows;
    for ( const auto &run : runPage.value().second )
        rows.append( runSummary( run ) );
    data.insert( QStringLiteral( "runs" ), rows );
    data.insert( QStringLiteral( "run_total" ), runPage.value().first );
    return toVariant( data );
}

QVariantMap experimentCompare( const QVariantMap &args )
{
    auto store = openExperimentStore( args );
    const QString runA = args.value( QStringLiteral( "a" ) ).toString();
    const QString runB = args.value( QStringLiteral( "b" ) ).toString();
    if ( runA.isEmpty() || runB.isEmpty() )
        fail( QStringLiteral( "a and b (run ids) are required" ) );
    const auto a = store->runById( runA );
    const auto b = store->runById( runB );
    if ( !a || !b )
        fail( QStringLiteral( "run not found: %1" ).arg( !a ? runA : runB ) );
    const auto comparison = sicnu::experiment::RunComparison::compare( a.value(), b.value() );
    QJsonObject data = comparison.toJson();
    data.insert( QStringLiteral( "metric_diff" ), comparison.metricDiff( a.value(), b.value() ) );

    // Experiment identity + tags (goal 8.0 §F): baseline/treatment grouping
    // context. Comparing runs from DIFFERENT experiments is legal (same pins)
    // but must be visible, not hidden.
    {
        QJsonObject experimentContext;
        const std::pair<const char *, const sicnu::experiment::ExperimentRun *> sides[] = {
            { "a", &a.value() }, { "b", &b.value() } };
        for ( const auto &[side, runPtr] : sides )
        {
            const auto &run = *runPtr;
            const auto experiment = store->experimentById( run.experimentId() );
            QJsonObject entry;
            entry.insert( QStringLiteral( "experiment_id" ), run.experimentId() );
            if ( experiment )
            {
                entry.insert( QStringLiteral( "name" ), experiment->name() );
                QJsonArray tags;
                for ( const QString &tag : experiment->tags() )
                    tags.append( tag );
                entry.insert( QStringLiteral( "tags" ), tags );
            }
            experimentContext.insert( side, entry );
        }
        data.insert( QStringLiteral( "experiment_context" ), experimentContext );
    }

    // Protocol compatibility from the stored metric records (when both runs
    // were evaluated); class-schema compatibility when the dataset pins
    // resolve against dataset_db.
    const auto metricA = store->metricRecordForRun( runA );
    const auto metricB = store->metricRecordForRun( runB );
    if ( metricA && metricB )
    {
        const auto protocolCompat =
            sicnu::experiment::compareProtocols( metricA->protocol, metricB->protocol );
        data.insert( QStringLiteral( "protocol_compatibility" ), protocolCompat.toJson() );
        const QString datasetDb = args.value( QStringLiteral( "dataset_db" ) ).toString();
        if ( !datasetDb.isEmpty() )
        {
            auto schemaStore = openDatasetStore( args );
            const auto loadSchema = [ & ]( const QString &versionText )
                -> std::optional<sicnu::dataset::LabelSchema> {
                const auto versionId =
                    sicnu::dataset::DatasetVersionId::fromString( versionText );
                if ( !versionId )
                    return std::nullopt;
                const auto record = schemaStore->versionById( versionId.value() );
                if ( !record )
                    return std::nullopt;
                const auto manifest = sicnu::dataset::DatasetManifest::fromJson(
                    QJsonDocument::fromJson( record->manifestJson().toUtf8() ).object() );
                if ( !manifest || manifest.value().labelSchema().isNull() )
                    return std::nullopt;
                const auto schemaRef = manifest.value().labelSchema();
                return schemaStore->labelSchema( schemaRef.schemaId, schemaRef.version );
            };
            const auto schemaA = loadSchema( a->datasetVersionId() );
            const auto schemaB = loadSchema( b->datasetVersionId() );
            if ( schemaA && schemaB )
            {
                const auto schemaCompat = sicnu::experiment::compareLabelSchemas(
                    schemaA.value(), schemaB.value() );
                data.insert( QStringLiteral( "schema_compatibility" ), schemaCompat.toJson() );
                const auto paired = sicnu::experiment::pairedRunComparison(
                    metricA.value(), metricB.value(), &schemaCompat );
                data.insert( QStringLiteral( "paired_summary" ), paired.toJson() );
            }
        }
    }
    return toVariant( data );
}

// --- reproducibility:* --------------------------------------------------------

QVariantMap reproducibilityInspect( const QVariantMap &args )
{
    auto datasetStore = openDatasetStore( args );
    auto experimentStore = openExperimentStore( args );
    const QString runId = args.value( QStringLiteral( "run" ) ).toString();
    if ( runId.isEmpty() )
        fail( QStringLiteral( "run is required" ) );
    const auto run = experimentStore->runById( runId );
    if ( !run )
        fail( QStringLiteral( "run not found: %1" ).arg( runId ) );

    sicnu::experiment::ReproductionHooks hooks;
    hooks.artifactAvailable = containedArtifactChecker();
    auto report = sicnu::experiment::ReplayReadiness::assess( run.value(), datasetStore.get(), hooks );
    const auto fingerprint =
        sicnu::experiment::runExecutionFingerprint( run->executionIdentity() );
    const auto equivalent = sicnu::experiment::ReplayReadiness::equivalentRuns(
        *experimentStore, fingerprint, runId );
    // #R33-T04/WP16: a failed run query is an error, not an empty
    // equivalent set — the tool must not report a false "first occurrence".
    if ( !equivalent )
        fail( QStringLiteral( "equivalent run query failed" ) );
    QJsonObject data = report.toJson();
    data.insert( QStringLiteral( "run_id" ), runId );
    data.insert( QStringLiteral( "execution_fingerprint" ), fingerprint );
    data.insert( QStringLiteral( "equivalent_runs" ),
                 QJsonArray::fromStringList( equivalent.value() ) );
    data.insert( QStringLiteral( "software_revision_recorded" ), run->softwareRevision() );
    data.insert( QStringLiteral( "determinism" ),
                 determinismGradeToString( run->determinism() ) );
    return toVariant( data );
}

QVariantMap reproducibilityExport( const QVariantMap &args )
{
    auto datasetStore = openDatasetStore( args );
    auto experimentStore = openExperimentStore( args );
    const QString runId = args.value( QStringLiteral( "run" ) ).toString();
    const QString outputDir = args.value( QStringLiteral( "out" ) ).toString();
    if ( runId.isEmpty() || outputDir.isEmpty() )
        fail( QStringLiteral( "run and out are required" ) );
    sicnu::experiment::ReproductionBundleExporter exporter( *experimentStore, *datasetStore );
    sicnu::experiment::ReproductionBundleOptions options;
    options.outputDir = anchoredWorkspacePath( outputDir );
    const QString portable = args.value( QStringLiteral( "mode" ) ).toString();
    if ( portable == QLatin1String( "portable" ) )
        options.mode = sicnu::experiment::ReproductionBundleOptions::Mode::Portable;
    const QString workspace = qEnvironmentVariable( "SICNU_MCP_WORKSPACE" );
    if ( !workspace.isEmpty() )
    {
        options.payloadPathAllowed = [workspace]( const QString &canonPath ) {
            return !sicnu::agent::tool_catalog::surfacePathOutsideWorkspace( canonPath, workspace );
        };
    }
    options.currentSoftwareRevision =
        qEnvironmentVariable( "SICNU_SOFTWARE_REVISION" );
    const auto report = exporter.exportRun( runId, options );
    QJsonObject data = report.toJson();
    if ( !report.ok && report.fileCount == 0 )
        fail( QStringLiteral( "bundle export failed for run %1" ).arg( runId ) );
    return toVariant( data );
}

QVariantMap reproducibilityValidate( const QVariantMap &args )
{
    auto datasetStore = openDatasetStore( args );
    auto experimentStore = openExperimentStore( args );
    const QString bundleDir = args.value( QStringLiteral( "bundle" ) ).toString();
    if ( bundleDir.isEmpty() )
        fail( QStringLiteral( "bundle is required" ) );
    const QString anchoredBundleDir = anchoredWorkspacePath( bundleDir );
    sicnu::experiment::ReproductionBundleExporter exporter( *experimentStore, *datasetStore );
    sicnu::experiment::ReproductionHooks hooks;
    // Explicit caller-declared availability (headless MCP has no registries).
    // The VALUE matters: false wires a hook that answers false - declaring a
    // dependency unavailable can never be read as available.
    if ( args.contains( QStringLiteral( "model_available" ) ) )
    {
        const bool available = args.value( QStringLiteral( "model_available" ) ).toBool();
        hooks.modelAvailable = [ available ]( const QString &, const QString & ) { return available; };
    }
    if ( args.contains( QStringLiteral( "algorithm_available" ) ) )
    {
        const bool available = args.value( QStringLiteral( "algorithm_available" ) ).toBool();
        hooks.algorithmAvailable = [ available ]( const QString & ) { return available; };
    }
    hooks.artifactAvailable = containedArtifactChecker();
    const auto validation = exporter.validateBundle( anchoredBundleDir, hooks );
    QJsonObject data;
    data.insert( QStringLiteral( "level" ),
                 reproductionLevelToString( validation.level ) );
    data.insert( QStringLiteral( "reasons" ),
                 QJsonArray::fromStringList( validation.reasons ) );
    return toVariant( data );
}


// --- D19 foundry / catalog / QA / benchmark ---------------------------------

constexpr qint64 kMaxCatalogScan = 10000;

/// #2180: content-digest coverage over one catalog scan window. Provenance
/// evidence lives in the per-sample `content_digest`, which the flat
/// SampleCatalogRow deliberately does not carry — the scan reports it here.
struct SampleDigestCoverage
{
    qint64 scanned = 0;
    qint64 withDigest = 0;
};

QVector<SampleCatalogRow> loadCatalogRows( DatasetStore &store, const DatasetVersionId &versionId,
                                           SampleDigestCoverage *digestCoverage = nullptr,
                                           qint64 maxRows = kMaxCatalogScan )
{
    // #1184: walk with samplesPageCursor (keyset) — OFFSET paging re-read
    // O(offset) rows per page and silently stalled large catalogs. The scan
    // still caps at kMaxCatalogScan; callers must surface scan_capped.
    QVector<SampleCatalogRow> rows;
    QString cursor;
    while ( static_cast<qint64>( rows.size() ) < maxRows )
    {
        const qint64 pageLimit = qMin<qint64>(
            DatasetStore::kMaxPageSize, maxRows - static_cast<qint64>( rows.size() ) );
        const auto page = store.samplesPageCursor( versionId, cursor, pageLimit );
        if ( !page )
        {
            // F-S-agent-02-01 (#2163): a failed page is NOT end-of-scan.
            // Breaking here presented a partial catalog as complete evidence
            // (scan_capped=false) in dataset:qa / dataset:sample_query.
            const QString detail = page.diagnostics().isEmpty()
                                       ? QStringLiteral( "unknown store error" )
                                       : page.diagnostics().first().message;
            fail( QStringLiteral( "catalog scan failed: %1" ).arg( detail ) );
        }
        if ( page.value().samples.isEmpty() )
            break;
        for ( const SampleRecord &sample : page.value().samples )
        {
            SampleCatalogRow row;
            row.sampleId = sample.sampleId();
            row.kind = sample.kind();
            row.groupId = sample.groupId();
            const QJsonObject &prov = sample.provenance();
            row.sensor = prov.value( QStringLiteral( "sensor" ) ).toString();
            row.region = prov.value( QStringLiteral( "region" ) ).toString();
            row.modality = prov.value( QStringLiteral( "modality" ) ).toString();
            row.year = prov.value( QStringLiteral( "year" ) ).toInt();
            row.quality = prov.value( QStringLiteral( "quality" ) ).toString();
            const std::optional<AnnotationRecord> tip =
                // #2784: version-scoped tip (see annotationsOfSample note).
                store.latestAnnotationTip( sample.sampleId(), nullptr,
                                           sample.datasetVersionId() );
            if ( tip )
            {
                row.labelSource = tip->sourceType();
                row.hasPseudoLabel =
                    tip->sourceType() == AnnotationSourceType::Pseudo ||
                    tip->sourceType() == AnnotationSourceType::Weak ||
                    tip->sourceType() == AnnotationSourceType::ModelAssisted;
                row.classCode = tip->classCode();
            }
            row.crs = sample.crs();
            if ( digestCoverage )
            {
                ++digestCoverage->scanned;
                if ( !prov.value( QStringLiteral( "content_digest" ) ).toString().isEmpty() )
                    ++digestCoverage->withDigest;
            }
            rows.append( row );
        }
        if ( page.value().nextCursor.isEmpty() )
            break;
        cursor = page.value().nextCursor;
    }
    return rows;
}


QVariantMap datasetQa( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const auto versionId = parseVersionId( args );
    const auto record = store->versionById( versionId );
    if ( !record )
        fail( QStringLiteral( "dataset version not found: %1" ).arg( versionId.toString() ) );

    DatasetFoundryService foundry( store.get() );
    DatasetQaInputs inputs;
    inputs.datasetVersionId = versionId.toString();
    inputs.versionFrozen = record->status() == DatasetVersionStatus::Committed ||
                           record->status() == DatasetVersionStatus::Deprecated;
    // Label QA is a separate audit; do not claim Pass from empty findings.
    inputs.labelsAudited = false;

    SampleDigestCoverage digests;
    const QVector<SampleCatalogRow> catalogRows =
        loadCatalogRows( *store, versionId, &digests );
    inputs.catalogSummary = foundry.summarizeSamples( catalogRows );

    // #1004: the scan window bounds the uniqueness evidence — report it so
    // identity never claims Pass beyond what was scanned.
    inputs.scannedSamples = static_cast<qint64>( catalogRows.size() );
    inputs.totalSamples = store->sampleCount( versionId );
    inputs.scanCapped = inputs.scannedSamples >= kMaxCatalogScan;

    // #1007: schema CRS from the manifest + distinct sample CRS in evidence.
    // #2180: the same manifest carries the provenance evidence — the upstream
    // assets the version was built from.
    bool hasSourceAssets = false;
    {
        const QJsonObject manifestJson =
            QJsonDocument::fromJson( record->manifestJson().toUtf8() ).object();
        const auto manifest = sicnu::dataset::DatasetManifest::fromJson( manifestJson );
        if ( manifest.has_value() )
        {
            inputs.schemaCrs = manifest.value().schema().crs;
            hasSourceAssets = !manifest.value().sourceAssets().isEmpty();
        }
        QSet<QString> distinct;
        for ( const SampleCatalogRow &row : catalogRows )
            if ( !row.crs.isEmpty() )
                distinct.insert( row.crs );
        inputs.distinctSampleCrs = distinct.values();
        std::sort( inputs.distinctSampleCrs.begin(), inputs.distinctSampleCrs.end() );
    }

    // #2180: provenance is evidence, not the version fingerprint. The commit
    // path always stamps a fingerprint (dataset_store.cpp commit), so
    // `!fingerprint().isEmpty()` was a constant true that Passed the category
    // even with no source assets and no sample digests. Require the manifest
    // to pin its upstream assets AND every sample in a complete scan window
    // to carry a content digest; a capped window is partial evidence.
    {
        const bool completeWindow =
            inputs.totalSamples > 0 && digests.scanned >= inputs.totalSamples;
        inputs.provenanceComplete =
            hasSourceAssets && completeWindow && digests.withDigest == digests.scanned;
    }

    // Identity uniqueness over the scanned evidence (honest for the scan window).
    {
        QHash<QString, int> idCounts;
        idCounts.reserve( catalogRows.size() );
        for ( const SampleCatalogRow &row : catalogRows )
            ++idCounts[row.sampleId];
        qint64 duplicates = 0;
        for ( auto it = idCounts.constBegin(); it != idCounts.constEnd(); ++it )
        {
            if ( it.value() > 1 )
                duplicates += static_cast<qint64>( it.value() - 1 );
        }
        inputs.duplicateSampleIds = duplicates;
    }

    QVector<CompositionRow> compositionRows;
    compositionRows.reserve( catalogRows.size() );
    for ( const SampleCatalogRow &row : catalogRows )
    {
        CompositionRow c;
        c.classCode = row.classCode;
        c.sensor = row.sensor;
        c.region = row.region;
        c.modality = row.modality;
        c.year = row.year;
        compositionRows.append( c );
    }
    inputs.composition = computeComposition( compositionRows );
    inputs.imbalances = imbalanceFindings( inputs.composition );

    const QString splitId = args.value( QStringLiteral( "split_manifest_id" ) ).toString();
    if ( !splitId.isEmpty() )
    {
        inputs.splitManifestId = splitId;
        if ( const auto leakage = store->latestLeakageReport( splitId ) )
            inputs.leakage = leakage;
    }

    const DatasetQaReport report = foundry.runQa( inputs );
    QJsonObject json = report.toJson();
    json.insert( QStringLiteral( "scanned" ), inputs.scannedSamples );
    json.insert( QStringLiteral( "scan_capped" ), inputs.scanCapped );
    json.insert( QStringLiteral( "sample_count" ), inputs.totalSamples );
    // #1030: a declared schema CRS with zero sample CRS in evidence is Unknown
    // (not Pass) — surface the evidence count so the verdict is auditable.
    json.insert( QStringLiteral( "distinct_sample_crs" ), int( inputs.distinctSampleCrs.size() ) );
    return toVariant( json );
}

QVariantMap datasetSampleQuery( const QVariantMap &args )
{
    auto store = openDatasetStore( args );
    const auto versionId = parseVersionId( args );
    DatasetFoundryService foundry( store.get() );
    QVector<SampleCatalogRow> rows = loadCatalogRows( *store, versionId );

    // F-S-agent-02-03 (#2163): split_role filtering/output requires the role
    // from the split manifest — loadCatalogRows never carried it, so the
    // advertised filter matched nothing and every item's role was empty.
    const QString splitManifestId =
        args.value( QStringLiteral( "split_manifest_id" ) ).toString();
    if ( !splitManifestId.isEmpty() )
    {
        const auto manifest = store->splitManifestById( splitManifestId );
        if ( !manifest )
            fail( QStringLiteral( "split manifest not found: %1" ).arg( splitManifestId ) );
        QHash<QString, QString> roleBySample;
        roleBySample.reserve( manifest->assignments().size() );
        for ( const SplitAssignment &assignment : manifest->assignments() )
            roleBySample.insert( assignment.sampleId, splitRoleToString( assignment.role ) );
        for ( SampleCatalogRow &row : rows )
            row.splitRole = roleBySample.value( row.sampleId );
    }

    SampleCatalogFilter filter;
    auto fillList = [&]( const char *key, QStringList &target ) {
        const QVariant value = args.value( QLatin1String( key ) );
        // F-S-agent-02-02 (#2163): QVariant::canConvert<QStringList>() is true
        // for a plain QString (it becomes a ONE-element list), so the
        // comma-split branch used to be dead code. Branch on the actual type.
        if ( value.metaType().id() == QMetaType::QStringList )
            target = value.toStringList();
        else if ( !value.toString().isEmpty() )
            target = value.toString().split( QLatin1Char( ',' ), Qt::SkipEmptyParts );
    };
    fillList( "class", filter.classCodes );
    fillList( "sensor", filter.sensors );
    fillList( "region", filter.regions );
    fillList( "modality", filter.modalities );
    fillList( "split_role", filter.splitRoles );
    fillList( "quality", filter.qualities );
    if ( args.contains( QStringLiteral( "pseudo" ) ) )
        filter.pseudoLabelsOnly = args.value( QStringLiteral( "pseudo" ) ).toBool();
    if ( args.contains( QStringLiteral( "year" ) ) )
    {
        bool ok = false;
        const int year = args.value( QStringLiteral( "year" ) ).toInt( &ok );
        if ( ok )
            filter.years.append( year );
    }

    const int limit = pageLimit( args.value( QStringLiteral( "limit" ) ) );
    const qint64 cursor = pageCursor( args.value( QStringLiteral( "cursor" ) ) );
    const SampleCatalogPage page = foundry.querySamples( rows, filter, cursor, limit );
    const SampleCatalogSummary summary = foundry.summarizeSamples( rows, filter );

    QJsonArray items;
    for ( const SampleCatalogRow &row : page.rows )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "sample_id" ), row.sampleId );
        item.insert( QStringLiteral( "kind" ), sampleKindToString( row.kind ) );
        item.insert( QStringLiteral( "class" ), row.classCode );
        item.insert( QStringLiteral( "sensor" ), row.sensor );
        item.insert( QStringLiteral( "region" ), row.region );
        item.insert( QStringLiteral( "modality" ), row.modality );
        item.insert( QStringLiteral( "year" ), row.year );
        item.insert( QStringLiteral( "split_role" ), row.splitRole );
        item.insert( QStringLiteral( "quality" ), row.quality );
        item.insert( QStringLiteral( "label_source" ),
                     annotationSourceTypeToString( row.labelSource ) );
        item.insert( QStringLiteral( "pseudo" ), row.hasPseudoLabel );
        items.append( item );
    }
    QJsonObject byClass;
    for ( auto it = summary.byClass.constBegin(); it != summary.byClass.constEnd(); ++it )
        byClass.insert( it.key(), it.value() );
    QJsonObject data;
    data.insert( QStringLiteral( "version" ), versionId.toString() );
    data.insert( QStringLiteral( "items" ), items );
    data.insert( QStringLiteral( "matched" ), page.totalMatched );
    data.insert( QStringLiteral( "scanned" ), qint64( rows.size() ) );
    data.insert( QStringLiteral( "scan_capped" ), qint64( rows.size() ) >= kMaxCatalogScan );
    data.insert( QStringLiteral( "truncated" ), qint64( rows.size() ) >= kMaxCatalogScan );
    data.insert( QStringLiteral( "universe_total" ), store->sampleCount( versionId ) );
    data.insert( QStringLiteral( "summary_by_class" ), byClass );
    data.insert( QStringLiteral( "pseudo_label_count" ), summary.pseudoLabelCount );
    return finishPage( data, page.totalMatched, cursor, limit );
}

QVariantMap benchmarkList( const QVariantMap &args )
{
    auto store = openExperimentStore( args );
    sicnu::experiment::BenchmarkService service( store.get() );
    const auto hydrated = service.hydrateFromStore();
    if ( !hydrated )
        fail( QStringLiteral( "benchmark hydrate failed: %1" )
                  .arg( hydrated.diagnostics().isEmpty()
                            ? QStringLiteral( "unknown" )
                            : hydrated.diagnostics().first().message ) );
    const int limit = pageLimit( args.value( QStringLiteral( "limit" ) ) );
    const qint64 cursor = pageCursor( args.value( QStringLiteral( "cursor" ) ) );
    const auto page = store->listBenchmarkDefinitions( cursor, limit );
    if ( !page )
        fail( QStringLiteral( "benchmark list failed" ) );
    QJsonArray rows;
    for ( const auto &definition : page.value().second )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "benchmark_id" ), definition.benchmarkId() );
        item.insert( QStringLiteral( "benchmark_version" ),
                     qint64( definition.benchmarkVersion() ) );
        item.insert( QStringLiteral( "name" ), definition.name() );
        item.insert( QStringLiteral( "task_family" ),
                     benchmarkTaskFamilyToString( definition.taskFamily() ) );
        item.insert( QStringLiteral( "dataset_version_id" ), definition.datasetVersionId() );
        item.insert( QStringLiteral( "split_manifest_id" ), definition.splitManifestId() );
        item.insert( QStringLiteral( "content_digest" ), definition.contentDigest() );
        item.insert( QStringLiteral( "refuse_pseudo_labels_in_test" ),
                     definition.refusePseudoLabelsInTest() );
        rows.append( item );
    }
    QJsonObject data;
    data.insert( QStringLiteral( "benchmarks" ), rows );
    return finishPage( data, page.value().first, cursor, limit );
}

QVariantMap benchmarkInspect( const QVariantMap &args )
{
    auto store = openExperimentStore( args );
    sicnu::experiment::BenchmarkService service( store.get() );
    (void) service.hydrateFromStore();

    const QString resultId = args.value( QStringLiteral( "result" ) ).toString();
    if ( !resultId.isEmpty() )
    {
        const auto result = service.resultById( resultId );
        if ( !result )
            fail( QStringLiteral( "benchmark result not found: %1" ).arg( resultId ) );
        return toVariant( result->toJson() );
    }

    const QString benchmarkId = args.value( QStringLiteral( "benchmark" ) ).toString();
    if ( benchmarkId.isEmpty() )
        fail( QStringLiteral( "benchmark or result is required" ) );
    bool ok = false;
    const quint64 version =
        quint64( args.value( QStringLiteral( "benchmark_version" ) ).toULongLong( &ok ) );
    const quint64 useVersion = ok && version > 0 ? version : 1;
    const auto definition = service.definition( benchmarkId, useVersion );
    if ( !definition )
        fail( QStringLiteral( "benchmark definition not found: %1@%2" )
                  .arg( benchmarkId )
                  .arg( useVersion ) );
    QJsonObject data = definition->toJson();
    QJsonArray results;
    for ( const auto &result : service.resultsFor( benchmarkId, pageLimit( args.value( QStringLiteral( "limit" ) ) ) ) )
    {
        QJsonObject item;
        item.insert( QStringLiteral( "result_id" ), result.resultId() );
        item.insert( QStringLiteral( "status" ), sicnu::experiment::benchmarkRunStatusToString( result.status() ) );
        item.insert( QStringLiteral( "model_id" ), result.modelId() );
        item.insert( QStringLiteral( "seed" ), qint64( result.seed() ) );
        item.insert( QStringLiteral( "reproducibility_complete" ),
                     result.reproducibilityComplete() );
        results.append( item );
    }
    data.insert( QStringLiteral( "results" ), results );
    return toVariant( data );
}

QVariantMap benchmarkCompare( const QVariantMap &args )
{
    auto store = openExperimentStore( args );
    sicnu::experiment::BenchmarkService service( store.get() );
    (void) service.hydrateFromStore();
    const QString a = args.value( QStringLiteral( "a" ) ).toString();
    const QString b = args.value( QStringLiteral( "b" ) ).toString();
    if ( a.isEmpty() || b.isEmpty() )
        fail( QStringLiteral( "a and b result ids are required" ) );
    return toVariant( service.compare( a, b ).toJson() );
}

} // namespace


namespace {
QVariantMap scienceContextJsonToVariant( const Json::Value &value )
{
    Json::StreamWriterBuilder builder;
    builder["indentation"] = "";
    builder["emitUTF8"] = true;
    const std::string raw = Json::writeString( builder, value );
    const QJsonDocument doc = QJsonDocument::fromJson( QByteArray::fromStdString( raw ) );
    if ( !doc.isObject() )
        return {};
    return doc.object().toVariantMap();
}

// Explicit recipe-pack invalidation: hosts (or an agent call) pass
// refresh_recipes=true after a known pack change; the registry rescan is
// fail-closed and clears the broker's derived projections. (The
// ensureScienceContextAuthorities declaration lives in this file's header
// since R28-T03 — the session seam adapter shares the ONE broker wiring.)
void refreshScienceRecipesIfRequested( const QVariantMap &arguments )
{
    if ( arguments.value( QStringLiteral( "refresh_recipes" ) ).toBool() )
    {
        ensureScienceContextAuthorities();
        sicnu::science_context::agent_adapter::sharedBroker().refreshRecipes();
    }
}

// Production half of the broker's invalidation chain — the seams broker.h
// declares ("Mutation seams: invalidate projections derived from mutated
// authority": invalidateAsset / invalidateAllAssets / notifyProjectSwitch).
// They used to fire only from tests, so a passport mutated after its first
// resolve kept serving the cached projection for the rest of the session:
// AssetStateProvider's cache is keyed by assetKey alone and, once resolved,
// never re-consulted the authority. The workspace catalog IS the mutation
// authority the passport resolver reads through, so every science-context
// consumption syncs it into the broker BEFORE resolving:
//   * a replaced catalog (project switch) is a full invalidation —
//     notifyProjectSwitch(), because a fresh DataManager can report a
//     generation the previous one already passed (a generation compare
//     alone would miss the switch);
//   * a bumped generation on the same catalog (re-import, removal, record
//     edit) drops the stale passport entries and re-keys the bundle cache —
//     setCatalogGeneration clears the provider cache and the broker's cache
//     key embeds the generation.
void syncWorkspaceCatalogInvalidation()
{
    auto *broker = &sicnu::science_context::agent_adapter::sharedBroker();
    sicnu::data::DataManager *catalog = sicnu::temporal::workspaceCatalog();
    static std::mutex syncMutex;
    std::lock_guard<std::mutex> lock( syncMutex );
    static sicnu::data::DataManager *lastCatalog = nullptr;
    static std::uint64_t lastGeneration = 0;
    if ( catalog != lastCatalog )
    {
        if ( lastCatalog != nullptr )
            broker->notifyProjectSwitch();
        lastCatalog = catalog;
        lastGeneration = 0;
    }
    if ( !catalog )
        return;
    const auto generation = static_cast<std::uint64_t>( catalog->catalogGeneration() );
    if ( generation == lastGeneration )
        return;
    lastGeneration = generation;
    broker->assets().setCatalogGeneration( generation );
}

} // namespace

// Install the live authorities on the shared science broker once: capability
// facts (with the live content revision) from harness CapabilityKnowledge,
// operator/tool presence from the registries those surfaces dispatch through,
// recipes from the ScientificRecipeRegistry, and passports from
// scientific_state over a read-only GDAL open. Without this the broker runs
// on its labelled builtin fallback with no recipes and no asset resolver.
// (R28-T03: namespace scope — the session seam adapter declares this in
// data_platform_tools.h so it shares the ONE broker wiring.)
void ensureScienceContextAuthorities()
{
    using sicnu::science_context::CapabilityFactsLookup;
    using sicnu::science_context::OperatorPresence;
    static const bool wired = [] {
        CapabilityFactsLookup lookup;
        lookup.authority = "harness.capability_knowledge";
        // Candidate + revision semantics live IN the authority (one fact,
        // one source): base entries declaring the intent plus every variant
        // that declares it, and the content revision that invalidates cached
        // bundles when the knowledge pack is reloaded/reinstalled.
        lookup.entriesForIntent = []( const std::string &intent )
            -> std::vector<Json::Value> {
            return sicnu::agent::harness::CapabilityKnowledge::instance()
                .factSetsForIntent( intent );
        };
        lookup.revision = []() -> std::uint64_t {
            return sicnu::agent::harness::CapabilityKnowledge::instance().revision();
        };
        lookup.presence = []( const std::string &capabilityId,
                              const std::string &surface ) -> OperatorPresence {
            if ( capabilityId.empty() )
                return OperatorPresence::Unknown;
            if ( surface.empty() || surface == "operator" )
                return sicnu::operators::RSOperatorRegistry::instance().hasOperator( capabilityId )
                           ? OperatorPresence::Present
                           : OperatorPresence::Absent;
            if ( surface == "data_platform_tool" )
            {
                for ( const auto &def : dataPlatformToolDefs() )
                {
                    if ( capabilityId == def.name )
                        return OperatorPresence::Present;
                }
                return OperatorPresence::Absent;
            }
            if ( surface == "spatial_tool" )
                return sicnu::agent::spatial_tools::SpatialToolRegistry::instance()
                                   .find( capabilityId )
                               ? OperatorPresence::Present
                               : OperatorPresence::Absent;
            return OperatorPresence::Unknown;
        };
        sicnu::science_context::agent_adapter::sharedBroker().setCapabilityFacts(
            std::move( lookup ) );

        // Recipe authority: the shared broker's default projection already
        // owns the ScientificRecipeRegistry instance (see agent_adapter); a
        // fresh rescan here makes a mid-session pack change visible.
        sicnu::science_context::agent_adapter::sharedBroker().refreshRecipes();

        // Live passports: scientific_state over a read-only GDAL open. Typed
        // GDAL failure reasons (gdal_open_failed vs asset_not_found) travel
        // with the resolver outcome into the bundle problem channel.
        sicnu::science_context::AssetFactSources sources;
        sources.dataset = sicnu::science_context::gdalDatasetFactsCollector();
        auto &broker = sicnu::science_context::agent_adapter::sharedBroker();
        broker.assets().setResolver(
            sicnu::science_context::makeFactsBasedResolver( std::move( sources ) ) );
        broker.assets().setResolverAuthority( "scientific_state.resolve_asset_state+gdal" );
        return true;
    }();
    (void)wired;
    // The one-time wire above must not become a one-time invalidation: sync
    // the workspace catalog's mutation state on EVERY call so re-imported
    // passports are re-resolved instead of answered from the pre-mutation
    // cache entry (the invalidation chain broker.h declares).
    syncWorkspaceCatalogInvalidation();
}

namespace {

Json::Value variantArgsToJson( const QVariantMap &arguments )
{
    const QJsonDocument doc = QJsonDocument::fromVariant( arguments );
    Json::Value root;
    Json::CharReaderBuilder rb;
    rb["collectComments"] = false;
    rb["stackLimit"] = 64;
    std::string errs;
    const std::string raw = QString::fromUtf8( doc.toJson( QJsonDocument::Compact ) ).toStdString();
    std::unique_ptr<Json::CharReader> reader( rb.newCharReader() );
    bool parsed = false;
    try
    {
        parsed = reader->parse( raw.data(), raw.data() + raw.size(), &root, &errs );
    }
    catch ( const std::exception & )
    {
        // jsoncpp reports excessive depth by throwing; QVariant-controlled
        // tool arguments must stay a typed invalid-arguments failure.
    }
    if ( !parsed )
        throw std::runtime_error( "invalid tool arguments JSON" );
    return root;
}

// ---- preflight:check — thin adapter over the Scientific Preflight Engine ----
// This shell only resolves authorities and forwards JSON:
//   * facts   — per-input inline passports (same inline semantics as
//               data:asset_passport) or the shared broker's live passport
//               authority;
//   * temporal— the workspace catalog's temporal collections (scene counts
//               and declared dates; scenes without a parseable time are
//               COUNTED, never dropped silently);
//   * capability — the harness CapabilityKnowledge (the single capability
//               store); its merged entries flow into the engine verbatim.
// The PreflightEngine (sicnu_preflight) stays the ONLY evaluator; no policy,
// no repair decisions and no second capability merge live here.
Json::Value parseInlineJson( const Json::Value &value )
{
    if ( value.isObject() )
        return value;
    if ( !value.isString() )
        return Json::Value();
    const std::string raw = value.asString();
    Json::Value parsed;
    Json::CharReaderBuilder rb;
    rb["collectComments"] = false;
    rb["stackLimit"] = 64;
    std::unique_ptr<Json::CharReader> reader( rb.newCharReader() );
    std::string errs;
    bool ok = false;
    try
    {
        ok = reader->parse( raw.data(), raw.data() + raw.size(), &parsed, &errs );
    }
    catch ( const std::exception & )
    {
        // Excessive inline depth is invalid inline JSON, never an uncaught
        // jsoncpp exception escaping the preflight adapter.
    }
    if ( !ok )
        return Json::Value();
    return parsed;
}

std::map<std::string, sicnu::state::RemoteSensingAssetState>
inlinePassportsFromArgs( const Json::Value &args )
{
    std::map<std::string, sicnu::state::RemoteSensingAssetState> inlinePassports;
    if ( !args.isMember( "inputs" ) || !args["inputs"].isArray() )
        return inlinePassports;
    for ( const auto &input : args["inputs"] )
    {
        if ( !input.isObject() || !input["ref"].isString() )
            continue;
        // Fail closed on any PRESENT-but-unusable inline passport: silently
        // falling through to the broker would swap the caller's authority
        // for a different one without a trace. Same posture as
        // data:asset_passport's passport_invalid.
        const bool hasPassportKey = input.isMember( "passport" ) && !input["passport"].isNull();
        const bool hasPassportJsonKey =
            input.isMember( "passport_json" ) && !input["passport_json"].isNull();
        if ( !hasPassportKey && !hasPassportJsonKey )
            continue;
        if ( hasPassportKey && hasPassportJsonKey )
            fail( QStringLiteral( "preflight:check input '" ) +
                  QString::fromStdString( input["ref"].asString() ) +
                  QStringLiteral( "' declares both 'passport' and 'passport_json'" ) );
        if ( hasPassportKey && !input["passport"].isObject() )
            fail( QStringLiteral( "preflight:check input '" ) +
                  QString::fromStdString( input["ref"].asString() ) +
                  QStringLiteral( "' has a non-object 'passport' (use passport_json for "
                                  "JSON text)" ) );
        if ( hasPassportJsonKey &&
             ( !input["passport_json"].isString() || input["passport_json"].asString().empty() ) )
            fail( QStringLiteral( "preflight:check input '" ) +
                  QString::fromStdString( input["ref"].asString() ) +
                  QStringLiteral( "' has a non-string or empty 'passport_json'" ) );
        const Json::Value document = parseInlineJson(
            hasPassportKey ? input["passport"] : input["passport_json"] );
        if ( !document.isObject() )
            fail( QStringLiteral( "preflight:check inline passport does not parse for ref '" ) +
                  QString::fromStdString( input["ref"].asString() ) + QStringLiteral( "'" ) );
        sicnu::state::RemoteSensingAssetState state;
        sicnu::state::AssetStateError error;
        if ( !sicnu::state::assetStateFromJson( document, state, error ) )
            fail( QStringLiteral( "preflight:check inline passport is not a valid "
                                  "sicnu.asset_state.v1 document for ref '" ) +
                  QString::fromStdString( input["ref"].asString() ) + QStringLiteral( "': " ) +
                  QString::fromStdString( error.message ) );
        const std::string ref = input["ref"].asString();
        const auto existing = inlinePassports.find( ref );
        if ( existing != inlinePassports.end() )
        {
            if ( !( existing->second == state ) )
                fail( QStringLiteral( "preflight:check input '" ) +
                      QString::fromStdString( ref ) +
                      QStringLiteral( "' declares two different inline passports" ) );
            continue;
        }
        inlinePassports.emplace( ref, std::move( state ) );
    }
    return inlinePassports;
}

QVariantMap preflightCheck( const QVariantMap &arguments )
{
    const Json::Value args = variantArgsToJson( arguments );

    // preflight:check resolves its facts through the shared broker's live
    // passport resolver: sync the workspace catalog's invalidation state
    // FIRST so a re-imported/rewritten passport is re-resolved instead of
    // answered from the pre-mutation cache entry (the invalidation chain
    // broker.h declares).
    syncWorkspaceCatalogInvalidation();

    const std::map<std::string, sicnu::state::RemoteSensingAssetState> inlinePassports =
        inlinePassportsFromArgs( args );
    sicnu::preflight::StateAssetFactsProvider facts(
        [ &inlinePassports ]( const std::string &ref )
            -> std::optional<sicnu::state::RemoteSensingAssetState> {
            const auto it = inlinePassports.find( ref );
            if ( it != inlinePassports.end() )
                return it->second;
            auto &assets = sicnu::science_context::agent_adapter::sharedBroker().assets();
            if ( !assets.hasResolver() )
                return std::nullopt;
            sicnu::science_context::AssetResolveRequest request;
            request.assetKey = ref;
            request.allowAssumed = false;
            const sicnu::science_context::AssetResolveResult resolved = assets.resolve( request );
            if ( !resolved.ok )
                return std::nullopt;
            return resolved.state;
        } );

    auto &knowledge = sicnu::agent::harness::CapabilityKnowledge::instance();
    // entryForOperator lazy-loads on first query; force that load BEFORE
    // capturing loadProblems so a broken install is typed Unavailable
    // (SPF_CAPABILITY_MIRROR_UNAVAILABLE) from the very first check, not a
    // misleading Unknown.
    if ( !knowledge.loaded() )
        knowledge.reload();
    sicnu::preflight::AuthorityCapabilityProvider capability(
        [ &knowledge ]( const std::string &operatorId, const Json::Value &params ) {
            return knowledge.entryForOperator( operatorId, params );
        },
        knowledge.loadProblems() );

    // Temporal collections resolve only when a workspace catalog is wired;
    // otherwise the temporal facts stay the typed unknowns the engine reports.
    sicnu::preflight::TemporalFactsLookup temporal;
    if ( sicnu::temporal::workspaceCatalog() != nullptr )
    {
        temporal = []( const std::string &collectionIdText ) {
            sicnu::preflight::TemporalCollectionFacts out;
            sicnu::data::DataManager *dm = sicnu::temporal::workspaceCatalog();
            if ( dm == nullptr )
            {
                out.status = sicnu::preflight::FactStatus::Unavailable;
                out.detail = "no workspace catalog wired";
                return out;
            }
            const std::optional<sicnu::data::CollectionId> id =
                sicnu::data::CollectionId::fromString(
                    QString::fromStdString( collectionIdText ) );
            if ( !id )
            {
                out.status = sicnu::preflight::FactStatus::Unknown;
                out.detail = "invalid temporal collection id";
                return out;
            }
            const std::optional<sicnu::data::TemporalCollectionRecord> record =
                dm->temporalCollection( *id );
            if ( !record )
            {
                out.status = sicnu::preflight::FactStatus::Unknown;
                out.detail = "temporal collection is not registered in the workspace";
                return out;
            }
            sicnu::temporal::TemporalCollection collection;
            QString parseError;
            if ( !sicnu::temporal::collectionFromDescriptorText( record->descriptor, &collection,
                                                                 &parseError ) )
            {
                out.status = sicnu::preflight::FactStatus::Unavailable;
                out.detail = "stored temporal descriptor does not parse: " +
                             parseError.toStdString();
                return out;
            }
            out.status = sicnu::preflight::FactStatus::Available;
            out.sceneCount = collection.sceneCount();
            // Dates in COLLECTION order — the preflight rule judges ordering,
            // so this provider never sorts. Scenes without a parseable time
            // are counted (typed SPF_TEMPORAL_TIME_INCOMPLETE downstream);
            // the retained-date cap is loud (temporalTruncated).
            constexpr int kMaxDates = 512;
            for ( const auto &scene : collection.scenes() )
            {
                if ( !scene.time.valid )
                {
                    ++out.invalidTimeScenes;
                    continue;
                }
                if ( static_cast<int>( out.datesIso.size() ) >= kMaxDates )
                {
                    out.truncated = true;
                    continue;
                }
                out.datesIso.push_back( scene.time.dateString().toStdString() );
            }
            return out;
        };
    }
    const sicnu::preflight::TemporalFactsLookup *temporalPtr =
        temporal ? &temporal : nullptr;

    const Json::Value check =
        sicnu::preflight::preflightCheckJson( args, facts, capability, temporalPtr );
    // #2312 AG-02-P3-1: asString() throws Json::LogicError on a wrong-typed
    // member, and LogicError is not the runtime_error the MCP boundary
    // declares — type-guard before reading.
    if ( check.isMember( "kind" ) && check["kind"].isString()
         && check["kind"].asString() == "sicnu.preflight.check_error/1" )
        fail( QStringLiteral( "preflight:check rejected the arguments (" ) +
              QString::fromStdString( check["code"].isString() ? check["code"].asString() : std::string( "unknown" ) ) + QStringLiteral( "): " ) +
              QString::fromStdString( check["detail"].isString() ? check["detail"].asString() : std::string() ) );
    return scienceContextJsonToVariant( check );
}
} // namespace

const QList<DataPlatformToolDef> &dataPlatformToolDefs()
{
    static const QList<DataPlatformToolDef> defs = {
        { "dataset:list",
          "List datasets in the authoritative dataset store (paginated).",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "limit", "integer", "Page size 1-500 (default 50)", false },
            { "cursor", "integer", "Offset from the previous next_cursor", false } } },
        { "dataset:inspect",
          "Inspect one dataset version (manifest, sample count, splits) or one dataset with its versions.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "dataset", "string", "Dataset id (when no version given)", false },
            { "version", "string", "Dataset version id", false } } },
        { "dataset:version",
          "List versions of one dataset, oldest first.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "dataset", "string", "Dataset id", true } } },
        { "dataset:diff",
          "Semantic diff between two versions of one dataset.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "from", "string", "Source version id", true },
            { "to", "string", "Target version id", true } } },
        { "dataset:stats",
          "Composition statistics of one version: sample count, kind and group distribution (bounded).",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "version", "string", "Dataset version id", true } } },
        { "dataset:validate",
          "Read-only validation of one version's stored manifest under the strict reader contract. valid=false means INVALID. (Staging - a state change - remains a management-CLI operation.)",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "version", "string", "Dataset version id", true } } },
        { "dataset:label_schema",
          "Read a label schema document, or list its stored versions.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "schema_id", "string", "Label schema id", true },
            { "schema_version", "integer", "Exact schema version (omit to list versions)", false } } },
        { "dataset:split_inspect",
          "Inspect a stored split manifest (config, determinism, role/fold counts, leakage summary, optional assignment page) or list manifests of a version.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "split_manifest_id", "string", "Split manifest id", false },
            { "version", "string", "Dataset version id (list its manifests)", false },
            { "limit", "integer", "Assignment page size 1-500 (omit = no assignments)", false },
            { "cursor", "integer", "Assignment page offset", false } } },
        { "dataset:leakage_audit",
          "Read the stored leakage report of a split (mode=stored) or re-run the audit over store content and persist it (mode=run).",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "split_manifest_id", "string", "Split manifest id", true },
            { "mode", "string", "'stored' (default) or 'run'", false },
            { "checks", "string", "Comma-separated check names (run mode; default all)", false },
            { "distance_threshold", "number", "Center-distance threshold in CRS units (0=off)", false },
            { "overlap_fraction_threshold", "number", "Window overlap fraction threshold", false },
            { "buffer_distance", "number", "Buffer-expansion distance for buffer_overlap", false } } },
        { "dataset:qa",
          "Structured Dataset QA report (PASS/WARN/FAIL/UNKNOWN categories) via DatasetFoundryService.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "version", "string", "Dataset version id", true },
            { "split_manifest_id", "string", "Optional split id to include leakage category", false } } },
        { "dataset:sample_query",
          "Bounded sample catalog query/summary (filters + pagination; scan capped).",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "version", "string", "Dataset version id", true },
            { "class", "string", "Comma-separated class codes", false },
            { "sensor", "string", "Comma-separated sensors", false },
            { "region", "string", "Comma-separated regions", false },
            { "modality", "string", "Comma-separated modalities", false },
            { "year", "integer", "Filter year", false },
            { "split_manifest_id", "string", "Split manifest id whose assignments populate split_role (required for split_role filtering to match anything)", false },
            { "split_role", "string", "Comma-separated split roles", false },
            { "quality", "string", "Comma-separated quality buckets", false },
            { "pseudo", "boolean", "Filter pseudo/weak/model-assisted labels", false },
            { "limit", "integer", "Page size 1-500 (default 50)", false },
            { "cursor", "integer", "Offset from previous next_cursor", false } } },
        { "dataset:versions",
          "Alias of dataset:version — list versions of one dataset (GOAL naming).",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "dataset", "string", "Dataset id", true } } },
        { "dataset:splits",
          "Alias of dataset:split_inspect — inspect or list split manifests (GOAL naming).",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "split_manifest_id", "string", "Split manifest id", false },
            { "version", "string", "Dataset version id (list its manifests)", false },
            { "limit", "integer", "Assignment page size 1-500 (omit = no assignments)", false },
            { "cursor", "integer", "Assignment page offset", false } } },
        { "benchmark:list",
          "List persisted BenchmarkDefinition records in the experiment store (paginated).",
          { { "experiment_db", "string", "Path to the experiment store database", true },
            { "limit", "integer", "Page size 1-500 (default 50)", false },
            { "cursor", "integer", "Offset from previous next_cursor", false } } },
        { "benchmark:inspect",
          "Inspect one BenchmarkDefinition (+ recent results) or one BenchmarkResult by id.",
          { { "experiment_db", "string", "Path to the experiment store database", true },
            { "benchmark", "string", "Benchmark id", false },
            { "benchmark_version", "integer", "Benchmark version (default 1)", false },
            { "result", "string", "Result id (takes precedence)", false },
            { "limit", "integer", "Max result summaries when inspecting a definition", false } } },
        { "benchmark:compare",
          "Structured metric deltas between two persisted BenchmarkResult ids.",
          { { "experiment_db", "string", "Path to the experiment store database", true },
            { "a", "string", "First result id", true },
            { "b", "string", "Second result id", true } } },
        { "experiment:list",
          "List experiments in the authoritative experiment store (paginated).",
          { { "experiment_db", "string", "Path to the experiment store database", true },
            { "limit", "integer", "Page size 1-500 (default 50)", false },
            { "cursor", "integer", "Offset from the previous next_cursor", false } } },
        { "experiment:inspect",
          "Inspect an experiment (with run summaries) or one run (identity pins, artifacts, redacted environment, metrics, protocol).",
          { { "experiment_db", "string", "Path to the experiment store database", true },
            { "experiment", "string", "Experiment id", false },
            { "run", "string", "Run id (takes precedence)", false } } },
        { "experiment:compare",
          "Structural comparability verdict of two runs plus metric deltas (only meaningful within the verdict).",
          { { "experiment_db", "string", "Path to the experiment store database", true },
            { "a", "string", "First run id", true },
            { "b", "string", "Second run id", true },
            { "dataset_db", "string", "Optional dataset store database for label-schema compatibility", false } } },
        { "reproducibility:inspect",
          "Replay-readiness of one run: per-dependency status (dataset version, split, artifacts; model/algorithm stay unknown without registry hooks) and an overall Exact/BestEffort/Impossible level.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "experiment_db", "string", "Path to the experiment store database", true },
            { "run", "string", "Run id", true } } },
        { "reproducibility:export",
          "Export a reproduction bundle for one run (reference or portable mode; checksums + secret filtering included).",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "experiment_db", "string", "Path to the experiment store database", true },
            { "run", "string", "Run id", true },
            { "out", "string", "Output directory", true },
            { "mode", "string", "'reference' (default) or 'portable'", false } } },
        { "reproducibility:validate",
          "Validate an exported bundle directory; availability of model/algorithm may be declared by the caller.",
          { { "dataset_db", "string", "Path to the dataset store database", true },
            { "experiment_db", "string", "Path to the experiment store database", true },
            { "bundle", "string", "Bundle directory", true },
            { "model_available", "boolean", "Declare the recorded model resolvable", false },
            { "algorithm_available", "boolean", "Declare the recorded algorithm executable", false } } },
        { "suitability:assess",
          "Assess whether a dataset version and/or scene candidates fit an experiment goal BEFORE any compute is spent. Returns a versioned report (per-criterion levels, gaps, uncertainty sources) verbatim plus a content digest, derived gap list and teaching narrative.",
          { { "goal", "string", "Goal JSON document", true },
            { "dataset_db", "string", "Dataset store database path", false },
            { "dataset_version_id", "string", "Dataset version id to assess (requires dataset_db)", false },
            { "scenes", "string", "SceneCandidate JSON array", false } } },
        { "suitability:profiles",
          "List the built-in suitability task profiles and their default requirements (explicit goal values always override these).",
          { { "profile", "string", "one profile key; omit for all", false } } },
        { "scientific:context",
          "Synthesize a bounded exp.science_context.v1 bundle (passport + capabilities + recipes + planner projection). Read-only; never executes.",
          { { "goal", "string", "Goal text", false },
            { "intent", "string", "Closed intent override", false },
            { "passport_json", "string", "sicnu.asset_state.v1 JSON document", false },
            { "asset_id", "string", "Dataset path for live passport resolution", false },
            { "autonomy_level", "string", "L0..L5 (default L2)", false },
            { "offline", "boolean", "Offline constraints", false },
            { "max_bytes", "integer", "Context budget bytes", false },
            { "refresh_recipes", "boolean", "Re-scan the scientific recipe pack before answering", false } } },
        { "scientific:capabilities",
          "Route structural capability candidates for a goal/intent against observed passport state. Structural only — does not bypass the planner.",
          { { "goal", "string", "Goal text", false },
            { "intent", "string", "Closed intent", false },
            { "passport_json", "string", "sicnu.asset_state.v1 JSON", false },
            { "limit", "integer", "Max candidates", false } } },
        { "data:asset_passport",
          "Project a scientific passport summary (evidence buckets, band roles, radiometry). Paths are basename hints only.",
          { { "asset_id", "string", "Catalog asset id", false },
            { "passport_json", "string", "Inline sicnu.asset_state.v1 JSON", false },
            { "include_full", "boolean", "Include full passport document", false } } },
        { "recipe:search",
          "Deterministic top-K scientific recipe search by intent/modality. Never auto-executes.",
          { { "intent", "string", "Intent facet", false },
            { "modality", "string", "Modality filter", false },
            { "text", "string", "Free-text keywords", false },
            { "passport_json", "string", "Optional passport for modality filter", false },
            { "limit", "integer", "Top-K (default 5)", false },
            { "refresh_recipes", "boolean", "Re-scan the scientific recipe pack before answering", false } } },
        { "preflight:check",
          "Scientific preflight gate: judge operator/inputs against live facts and capability "
          "knowledge BEFORE running. Returns the deterministic report plus teaching/agent "
          "projections; a blocked verdict is a veto — never repair, execute or override here.",
          { { "operator", "string", "Capability entry id, e.g. rs:ndvi", true },
            { "inputs", "array", "Inputs: [{slot?, ref, passport?|passport_json?}]", true },
            { "operator_params", "object", "Variant selector, e.g. {\"index\": \"NDVI\"}", false },
            { "intent", "string", "Free intent tag (digested, not interpreted)", false },
            { "mode", "string", "teaching | agent (default agent)", false },
            { "human_operator_id", "string", "Who runs this (report operator_id)", false },
            { "acknowledgements", "array", "Finding codes the operator accepts", false },
            { "budgets", "object", "{max_rules, max_inputs, max_findings}", false } } },
    };
    return defs;
}

bool isDataPlatformTool( const QString &toolId )
{
    return toolId.startsWith( QLatin1String( "dataset:" ) ) ||
           toolId.startsWith( QLatin1String( "experiment:" ) ) ||
           toolId.startsWith( QLatin1String( "reproducibility:" ) ) ||
           toolId.startsWith( QLatin1String( "benchmark:" ) ) ||
           toolId.startsWith( QLatin1String( "suitability:" ) ) ||
           toolId.startsWith( QLatin1String( "scientific:" ) ) ||
           toolId.startsWith( QLatin1String( "recipe:" ) ) ||
           toolId == QLatin1String( "data:asset_passport" ) ||
           toolId == QLatin1String( "preflight:check" );
}

QVariantMap handleDataPlatformTool( const QString &toolId, const QVariantMap &arguments )
{
    if ( toolId == QLatin1String( "dataset:list" ) )
        return datasetList( arguments );
    if ( toolId == QLatin1String( "dataset:inspect" ) )
        return datasetInspect( arguments );
    if ( toolId == QLatin1String( "dataset:version" ) )
        return datasetVersionList( arguments );
    if ( toolId == QLatin1String( "dataset:diff" ) )
        return datasetDiff( arguments );
    if ( toolId == QLatin1String( "dataset:stats" ) )
        return datasetStats( arguments );
    if ( toolId == QLatin1String( "dataset:validate" ) )
        return datasetValidate( arguments );
    if ( toolId == QLatin1String( "dataset:label_schema" ) )
        return datasetLabelSchema( arguments );
    if ( toolId == QLatin1String( "dataset:split_inspect" ) )
        return splitInspect( arguments );
    if ( toolId == QLatin1String( "dataset:leakage_audit" ) )
        return leakageAudit( arguments );
    if ( toolId == QLatin1String( "dataset:qa" ) )
        return datasetQa( arguments );
    if ( toolId == QLatin1String( "dataset:sample_query" ) )
        return datasetSampleQuery( arguments );
    if ( toolId == QLatin1String( "dataset:versions" ) )
        return datasetVersionList( arguments );
    if ( toolId == QLatin1String( "dataset:splits" ) )
        return splitInspect( arguments );
    if ( toolId == QLatin1String( "benchmark:list" ) )
        return benchmarkList( arguments );
    if ( toolId == QLatin1String( "benchmark:inspect" ) )
        return benchmarkInspect( arguments );
    if ( toolId == QLatin1String( "benchmark:compare" ) )
        return benchmarkCompare( arguments );
    if ( toolId == QLatin1String( "experiment:list" ) )
        return experimentList( arguments );
    if ( toolId == QLatin1String( "experiment:inspect" ) )
        return experimentInspect( arguments );
    if ( toolId == QLatin1String( "experiment:compare" ) )
        return experimentCompare( arguments );
    if ( toolId == QLatin1String( "reproducibility:inspect" ) )
        return reproducibilityInspect( arguments );
    if ( toolId == QLatin1String( "reproducibility:export" ) )
        return reproducibilityExport( arguments );
    if ( toolId == QLatin1String( "reproducibility:validate" ) )
        return reproducibilityValidate( arguments );
    if ( toolId == QLatin1String( "suitability:assess" ) )
        return sicnu::suitability::agent_adapter::suitabilityAssess( arguments );
    if ( toolId == QLatin1String( "suitability:profiles" ) )
        return sicnu::suitability::agent_adapter::suitabilityProfiles( arguments );
    if ( toolId == QLatin1String( "scientific:context" ) )
    {
        ensureScienceContextAuthorities();
        refreshScienceRecipesIfRequested( arguments );
        return scienceContextJsonToVariant(
            sicnu::science_context::agent_adapter::scientificContext( variantArgsToJson( arguments ) ) );
    }
    if ( toolId == QLatin1String( "scientific:capabilities" ) )
    {
        ensureScienceContextAuthorities();
        return scienceContextJsonToVariant(
            sicnu::science_context::agent_adapter::scientificCapabilities( variantArgsToJson( arguments ) ) );
    }
    if ( toolId == QLatin1String( "data:asset_passport" ) )
    {
        ensureScienceContextAuthorities();
        return scienceContextJsonToVariant(
            sicnu::science_context::agent_adapter::dataAssetPassport( variantArgsToJson( arguments ) ) );
    }
    if ( toolId == QLatin1String( "preflight:check" ) )
        return preflightCheck( arguments );
    if ( toolId == QLatin1String( "recipe:search" ) )
    {
        ensureScienceContextAuthorities();
        refreshScienceRecipesIfRequested( arguments );
        return scienceContextJsonToVariant(
            sicnu::science_context::agent_adapter::recipeSearch( variantArgsToJson( arguments ) ) );
    }
    fail( QStringLiteral( "unknown data-platform tool: %1" ).arg( toolId ) );
}

} // namespace sicnu::agent
