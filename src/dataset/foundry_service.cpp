// foundry_service.cpp — Dataset Foundry façade.
#include "foundry_service.h"

#include "dataset_manifest.h"
#include "split.h"

#include <QJsonArray>
#include <QJsonDocument>

namespace sicnu::dataset
{

DatasetFoundryService::DatasetFoundryService( DatasetStore *store )
  : m_store( store )
{
}

sicnu::data::Result<QPair<qint64, QVector<QVariantMap>>> DatasetFoundryService::listDatasets(
    qint64 offset, qint64 limit ) const
{
    using Result = sicnu::data::Result<QPair<qint64, QVector<QVariantMap>>>;
    if ( !m_store || !m_store->isOpen() )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.store_closed" ),
            QStringLiteral( "dataset store is not open" ),
            DiagnosticSeverity::Error,
        } );
    }
    return m_store->listDatasets( offset, limit );
}

sicnu::data::Result<QJsonObject> DatasetFoundryService::inspectVersion(
    const DatasetVersionId &versionId ) const
{
    using Result = sicnu::data::Result<QJsonObject>;
    if ( !m_store || !m_store->isOpen() )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.store_closed" ),
            QStringLiteral( "dataset store is not open" ),
            DiagnosticSeverity::Error,
        } );
    }
    const auto record = m_store->versionById( versionId );
    if ( !record )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.version_not_found" ),
            QStringLiteral( "version not found: %1" ).arg( versionId.toString() ),
            DiagnosticSeverity::Error,
        } );
    }

    QJsonObject json;
    json.insert( QStringLiteral( "version_id" ), record->versionId() );
    json.insert( QStringLiteral( "dataset_id" ), record->datasetId() );
    json.insert( QStringLiteral( "parent_version_id" ), record->parentVersionId() );
    json.insert( QStringLiteral( "status" ),
                 datasetVersionStatusToString( record->status() ) );
    json.insert( QStringLiteral( "quality_level" ),
                 datasetQualityLevelToString( record->qualityLevel() ) );
    json.insert( QStringLiteral( "fingerprint" ), record->fingerprint() );
    json.insert( QStringLiteral( "note" ), record->note() );

    // A failed count is not "zero samples": the scan error is a store
    // failure, and folding it into 0 would report fake evidence to the
    // inspector (same rule as samplesPageCursor callers).
    QString scanError;
    const qint64 sampleCount = m_store->sampleCount( versionId, &scanError );
    if ( !scanError.isEmpty() )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.store_query_failed" ),
            QStringLiteral( "sample count for version %1 failed: %2" )
                .arg( versionId.toString(), scanError ),
            DiagnosticSeverity::Error,
        } );
    }
    json.insert( QStringLiteral( "sample_count" ), sampleCount );

    const auto parsed = DatasetManifest::fromJson(
        QJsonDocument::fromJson( record->manifestJson().toUtf8() ).object() );
    if ( !parsed )
    {
        // A version whose manifest no longer parses is corrupt content, not
        // a version with defaulted role/schema/splits: the inspector must
        // fail loudly instead of returning a partial "success" that reads as
        // an empty-but-valid manifest.
        const QString detail =
            parsed.diagnostics().isEmpty() ? QStringLiteral( "unknown parse error" )
                                           : parsed.diagnostics().first().message;
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.corrupt_manifest" ),
            QStringLiteral( "manifest of version %1 does not parse: %2" )
                .arg( versionId.toString(), detail ),
            DiagnosticSeverity::Error,
        } );
    }
    json.insert( QStringLiteral( "role" ), datasetRoleToString( parsed->role() ) );
    json.insert( QStringLiteral( "name" ), parsed->name() );
    json.insert( QStringLiteral( "modality" ), parsed->schema().modality );
    json.insert( QStringLiteral( "sensor" ), parsed->schema().sensor );
    if ( !parsed->labelSchema().isNull() )
    {
        QJsonObject label;
        label.insert( QStringLiteral( "schema_id" ), parsed->labelSchema().schemaId );
        label.insert( QStringLiteral( "version" ), qint64( parsed->labelSchema().version ) );
        json.insert( QStringLiteral( "label_schema" ), label );
    }
    json.insert( QStringLiteral( "split_manifests" ),
                 QJsonArray::fromStringList( parsed->splitManifestIds() ) );

    const QVector<SplitManifest> splits = m_store->splitManifestsForVersion( versionId );
    QJsonArray splitIds;
    for ( const SplitManifest &split : splits )
        splitIds.append( split.manifestId() );
    json.insert( QStringLiteral( "stored_split_ids" ), splitIds );

    return Result::success( json );
}

sicnu::data::Result<QVector<DatasetVersionRecord>> DatasetFoundryService::versionLineage(
    const DatasetVersionId &versionId ) const
{
    using Result = sicnu::data::Result<QVector<DatasetVersionRecord>>;
    if ( !m_store || !m_store->isOpen() )
    {
        return Result::failure( Diagnostic{
            QStringLiteral( "dataset.store_closed" ),
            QStringLiteral( "dataset store is not open" ),
            DiagnosticSeverity::Error,
        } );
    }
    return m_store->versionAncestors( versionId );
}

DatasetQaReport DatasetFoundryService::runQa( const DatasetQaInputs &inputs ) const
{
    return buildDatasetQaReport( inputs );
}

SampleCatalogPage DatasetFoundryService::querySamples( const QVector<SampleCatalogRow> &rows,
                                                       const SampleCatalogFilter &filter,
                                                       qint64 offset, qint64 limit ) const
{
    return querySampleCatalog( rows, filter, offset, limit );
}

SampleCatalogSummary DatasetFoundryService::summarizeSamples(
    const QVector<SampleCatalogRow> &rows, const SampleCatalogFilter &filter ) const
{
    return summarizeSampleCatalog( rows, filter );
}

FeatureJoinResult DatasetFoundryService::joinFeatures(
    const FeatureSet &featureSet, const QVector<FeatureRow> &rows,
    const QStringList &expectedSampleIds, const QString &expectedInputVersionId ) const
{
    return joinFeaturesBySampleId( featureSet, rows, expectedSampleIds, expectedInputVersionId );
}

} // namespace sicnu::dataset
