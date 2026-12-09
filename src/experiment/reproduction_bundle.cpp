// reproduction_bundle.cpp — bundle export + reproduction validation.
#include "reproduction_bundle.h"

#include "platform/durable_sidecar.h"

#include "../dataset/dataset_manifest.h"
#include "../dataset/dataset_store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTextStream>

namespace sicnu::experiment
{

using dataset::DatasetStore;

namespace
{

// (bundleError was removed: its last caller was the metrics redaction that
// round 2 replaced with byte-identical record export — the compiler flagged
// it unused.)

/// Writes one bundle file + returns its checksum line content.
/// Crash-durable (#1386): the member lands through the platform sidecar
/// authority (temp + fsync + atomic rename), so a crash mid-write can
/// never leave a truncated member in the bundle — the codebase's capsule
/// export already follows this doctrine ("a failed write must leave the
/// previous file intact"), and a bundle whose checksums.txt then verifies
/// is recoverable instead of corrupt.
bool writeFileWithChecksum( const QString &path, const QByteArray &content, QString *errorOut,
                            QStringList *checksumLines, const QString &relativeName )
{
    // R6: the single sidecar write authority — temp + fsync + atomic publish
    // (the QSaveFile lane was rename-atomic but never fsynced; a power loss
    // could commit the directory entry for bytes still in cache).
    const sicnu::platform::sidecar::WriteResult result =
      sicnu::platform::sidecar::write(
        { path.toUtf8().constData(),
          std::string( content.constData(), static_cast<std::size_t>( content.size() ) ),
          "" } );
    if ( !result )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot publish %1: %2" )
                            .arg( path, QString::fromUtf8( result.error.c_str() ) );
        return false;
    }
    checksumLines->append( QString::fromUtf8(
                               QCryptographicHash::hash( content, QCryptographicHash::Sha256 )
                                   .toHex() ) +
                           QStringLiteral( "  " ) + relativeName );
    return true;
}

QJsonObject loadBundleJson( const QString &bundleDir, const QString &name, bool *ok )
{
    QFile file( QDir( bundleDir ).filePath( name ) );
    *ok = file.open( QIODevice::ReadOnly );
    if ( !*ok )
        return {};
    return QJsonDocument::fromJson( file.readAll() ).object();
}

/// Records a hard export failure in the typed errors channel while keeping
/// the legacy warnings superset intact for existing CLI/MCP consumers.
void appendExportFailure( ReproductionBundleReport &report, const QString &message )
{
    report.errors.append( message );
    report.warnings.append( message );
}

} // namespace

bool verifyBundleChecksums( const QString &bundleDir, QStringList *reasons )
{
    const QDir dir( bundleDir );
    QFile checksumFile( dir.filePath( QStringLiteral( "checksums.txt" ) ) );
    if ( !checksumFile.open( QIODevice::ReadOnly ) )
    {
        if ( reasons )
            reasons->append( QStringLiteral( "checksums.txt missing" ) );
        return false;
    }
    // Keep the read bounded even if the file grows after the size check.
    const bool oversized = checksumFile.size() > kMaxBundleMetadataBytes;
    const QByteArray table = oversized ? QByteArray() : checksumFile.read( kMaxBundleMetadataBytes + 1 );
    if ( oversized || table.size() > kMaxBundleMetadataBytes )
    {
        if ( reasons )
            reasons->append(
                QStringLiteral( "checksums.txt exceeds the %1 MiB metadata budget — refusing" )
                    .arg( kMaxBundleMetadataBytes / ( 1024 * 1024 ) ) );
        return false;
    }
    if ( checksumFile.error() != QFileDevice::NoError )
    {
        if ( reasons )
            reasons->append( QStringLiteral( "cannot read checksums.txt: %1" ).arg( checksumFile.errorString() ) );
        return false;
    }
    const QStringList lines = QString::fromUtf8( table )
                                  .split( QLatin1Char( '\n' ), Qt::SkipEmptyParts );
    QSet<QString> listed;
    QSet<QString> hashedMembers;
    const QString canonicalDir = QFileInfo( bundleDir ).canonicalFilePath();
#if defined( Q_OS_WIN ) || defined( Q_OS_MACOS )
    constexpr auto pathCase = Qt::CaseInsensitive;
#else
    constexpr auto pathCase = Qt::CaseSensitive;
#endif
    for ( QString line : lines )
    {
        // R15-B (item 7): tolerate CRLF line endings (a checksums.txt that
        // went through a Windows checkout / autocrlf). Only ONE trailing CR
        // is stripped; the digests themselves are unaffected, so integrity
        // is not weakened — before this, every name kept a trailing '\r'
        // and an intact bundle was refused as "checksum mismatch".
        if ( line.endsWith( QLatin1Char( '\r' ) ) )
            line.chop( 1 );
        if ( line.isEmpty() )
            continue;
        const int split = line.indexOf( QStringLiteral( "  " ) );
        if ( split != 64 )
        {
            // A line that cannot be parsed is an integrity signal, not noise:
            // skipping it would let a truncated or edited table pass while
            // only pretending to verify the bundle. Strict 64-char hex required.
            if ( reasons )
                reasons->append( QStringLiteral( "malformed checksum line: %1" ).arg( line ) );
            return false;
        }
        const QString digest = line.left( 64 );
        for ( const QChar &ch : digest )
        {
            const char c = ch.toLatin1();
            if ( !( ( c >= '0' && c <= '9' ) || ( c >= 'a' && c <= 'f' ) || ( c >= 'A' && c <= 'F' ) ) )
            {
                if ( reasons )
                    reasons->append( QStringLiteral( "malformed checksum line: %1" ).arg( line ) );
                return false;
            }
        }
        const QString name = line.mid( 66 );

        // B08-BundleTraversal: Cross-platform path traversal guard
        const bool hasDriveLetter = ( name.length() >= 2 && name.at( 1 ) == QLatin1Char( ':' ) &&
                                      name.at( 0 ).isLetter() );
        const bool isUncOrBackslash = name.startsWith( QLatin1String( "//" ) ) ||
                                      name.startsWith( QLatin1String( "\\\\" ) ) ||
                                      name.contains( QLatin1Char( '\\' ) );
        if ( name.isEmpty() || name.startsWith( QLatin1Char( '/' ) ) ||
             name.contains( QLatin1String( ".." ) ) || hasDriveLetter || isUncOrBackslash )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "unsafe checksum entry: %1" ).arg( name ) );
            return false;
        }

        const QFileInfo memberInfo( dir.filePath( name ) );
        if ( !memberInfo.exists() )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "checksum mismatch: %1" ).arg( name ) );
            return false;
        }
        const QString canonicalMember = memberInfo.canonicalFilePath();
        if ( canonicalDir.isEmpty() || canonicalMember.isEmpty() ||
             !canonicalMember.startsWith( canonicalDir + QLatin1Char( '/' ), pathCase ) )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "unsafe checksum entry: %1" ).arg( name ) );
            return false;
        }

        // Alternate paths or symlinks can name a member already hashed.
        const QString memberKey = pathCase == Qt::CaseInsensitive ? canonicalMember.toCaseFolded()
                                                                  : canonicalMember;
        if ( hashedMembers.contains( memberKey ) )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "duplicate checksum entry: %1" ).arg( name ) );
            return false;
        }
        hashedMembers.insert( memberKey );
        listed.insert( name );

        // B08-BundleChunkedHash: Stream in 1 MiB chunks to eliminate multi-GB raster OOM
        QFile member( dir.filePath( name ) );
        if ( !member.open( QIODevice::ReadOnly ) )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "checksum mismatch: %1" ).arg( name ) );
            return false;
        }
        QCryptographicHash hash( QCryptographicHash::Sha256 );
        constexpr qint64 kChunkSize = 1024 * 1024;
        while ( !member.atEnd() )
        {
            const QByteArray chunk = member.read( kChunkSize );
            if ( chunk.isEmpty() )
                break;
            hash.addData( chunk );
        }
        if ( QString::fromLatin1( hash.result().toHex() ) != digest )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "checksum mismatch: %1" ).arg( name ) );
            return false;
        }
    }
    for ( const char *member : kRequiredBundleMembers )
    {
        if ( !listed.contains( QLatin1String( member ) ) )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "missing required member: checksums.txt does not cover %1" )
                                     .arg( QLatin1String( member ) ) );
            return false;
        }
    }
    // Coverage is directional in both ways: every checksums.txt line must
    // hash-match a file, AND every file in the bundle must be covered —
    // an uncovered member (metrics.json with its checksum line stripped, a
    // stray document) is exactly the tamper shape the gate exists for.
    // checksums.txt cannot list itself.
    const QFileInfoList bundleFiles =
        dir.entryInfoList( QDir::Files, QDir::Name | QDir::IgnoreCase );
    for ( const QFileInfo &entry : bundleFiles )
    {
        const QString name = entry.fileName();
        if ( name == QLatin1String( "checksums.txt" ) )
            continue;
        if ( !listed.contains( name ) )
        {
            if ( reasons )
                reasons->append( QStringLiteral( "checksums.txt does not cover %1" ).arg( name ) );
            return false;
        }
    }
    return true;
}

QJsonObject ReproductionBundleReport::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "ok" ), ok );
    json.insert( QStringLiteral( "bundle_path" ), bundlePath );
    json.insert( QStringLiteral( "file_count" ), fileCount );
    json.insert( QStringLiteral( "errors" ), QJsonArray::fromStringList( errors ) );
    json.insert( QStringLiteral( "warnings" ), QJsonArray::fromStringList( warnings ) );
    return json;
}

QJsonObject ReproductionValidation::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "level" ),
                 dataset::reproductionLevelToString( level ) );
    json.insert( QStringLiteral( "reasons" ), QJsonArray::fromStringList( reasons ) );
    return json;
}

ReproductionBundleExporter::ReproductionBundleExporter( const ExperimentStore &experimentStore,
                                                        const DatasetStore &datasetStore )
  : m_experimentStore( experimentStore )
  , m_datasetStore( datasetStore )
{
}

ReproductionBundleReport ReproductionBundleExporter::exportRun(
    const QString &runId, const ReproductionBundleOptions &options ) const
{
    ReproductionBundleReport report;
    if ( options.mode == ReproductionBundleOptions::Mode::Portable )
    {
        // Portable (capped payload copy into data/) is not implemented; a
        // reference bundle stamped mode=portable would lie to the import side,
        // which treats that manifest as a promise of bundled bytes. Refuse
        // typed instead (#1450).
        appendExportFailure(
            report, QStringLiteral( "portable mode is not implemented; refusing to export a "
                                    "reference bundle stamped portable" ) );
        return report;
    }
    const auto runRecord = m_experimentStore.runById( runId );
    if ( !runRecord )
    {
        appendExportFailure( report, QStringLiteral( "run %1 not found" ).arg( runId ) );
        return report;
    }
    const ExperimentRun &run = *runRecord;

    QDir dir( options.outputDir );
    if ( !dir.mkpath( QStringLiteral( "." ) ) )
    {
        appendExportFailure( report, QStringLiteral( "cannot create %1" ).arg( options.outputDir ) );
        return report;
    }
    report.bundlePath = dir.absolutePath();

    QString error;
    QStringList checksums;
    auto writeJson = [&]( const QString &name, const QJsonObject &json ) {
        const QByteArray content = QJsonDocument( json ).toJson( QJsonDocument::Indented );
        if ( !writeFileWithChecksum( dir.filePath( name ), content, &error, &checksums, name ) )
        {
            appendExportFailure( report, error );
            return false;
        }
        ++report.fileCount;
        return true;
    };

    // Run config + identity (the config hash is recomputable from the
    // exported parameters by any consumer).
    // #789: the export boundary re-applies the secret filters — parameters
    // with credential-shaped keys are masked, never serialized verbatim.
    QJsonObject runConfig;
    runConfig.insert( QStringLiteral( "run_id" ), run.runId() );
    runConfig.insert( QStringLiteral( "experiment_id" ), run.experimentId() );
    runConfig.insert( QStringLiteral( "algorithm_id" ), run.algorithmId() );
    runConfig.insert( QStringLiteral( "algorithm_version" ), run.algorithmVersion() );
    runConfig.insert( QStringLiteral( "parameters" ),
                      RunEnvironment::redactSecretKeys( run.parameters() ) );
    // Identity pins the validator (and any consumer) needs at minimum.
    runConfig.insert( QStringLiteral( "dataset_version_id" ), run.datasetVersionId() );
    runConfig.insert( QStringLiteral( "dataset_fingerprint" ), run.datasetFingerprint() );
    runConfig.insert( QStringLiteral( "split_manifest_id" ), run.splitManifestId() );
    runConfig.insert( QStringLiteral( "split_fingerprint" ), run.splitFingerprint() );
    runConfig.insert( QStringLiteral( "config_hash" ), run.configHash() );
    runConfig.insert(
        QStringLiteral( "execution_fingerprint" ),
        runExecutionFingerprint( run.executionIdentity() ) );
    runConfig.insert( QStringLiteral( "result_fingerprint" ), run.resultFingerprint() );
    runConfig.insert( QStringLiteral( "seed" ), qint64( run.seed() ) );
    // Lossless seed pin for consumers: JSON numbers only round-trip through
    // a double below 2^53, and seeds are 64-bit (run-bridge RunPins set the
    // precedent with seed_hex).
    runConfig.insert( QStringLiteral( "seed_hex" ), QString::number( run.seed(), 16 ) );
    runConfig.insert( QStringLiteral( "determinism" ),
                      dataset::determinismGradeToString( run.determinism() ) );
    if ( !run.determinismNote().isEmpty() )
        runConfig.insert( QStringLiteral( "determinism_note" ), run.determinismNote() );
    if ( !writeJson( QStringLiteral( "run_config.json" ), runConfig ) )
        return report;

    // Dataset pin.
    QJsonObject datasetRefs;
    datasetRefs.insert( QStringLiteral( "dataset_version_id" ), run.datasetVersionId() );
    datasetRefs.insert( QStringLiteral( "dataset_fingerprint" ), run.datasetFingerprint() );
    if ( !run.datasetVersionId().isEmpty() )
    {
        const auto version = m_datasetStore.versionById(
            dataset::DatasetVersionId::fromString( run.datasetVersionId() )
                .value_or( dataset::DatasetVersionId{} ) );
        if ( version )
        {
            datasetRefs.insert( QStringLiteral( "status" ),
                                dataset::datasetVersionStatusToString( version->status() ) );
            const auto parsed = dataset::DatasetManifest::fromJson(
                QJsonDocument::fromJson( version->manifestJson().toUtf8() ).object() );
            if ( parsed.has_value() )
            {
                // Every other export member goes through the secret filters
                // at this boundary (#789); embedding the RAW store manifest
                // text would be a scrub bypass through the one member nobody
                // re-serialized. Persist the REDACTED document instead — the
                // authoritative raw manifest stays in the dataset store.
                const QJsonObject redactedManifest = RunEnvironment::redactSecretKeys(
                    parsed.value().toJson() );
                // Stay string-typed (schema v1 contract): older consumers
                // read manifest_json as the manifest TEXT.
                datasetRefs.insert(
                    QStringLiteral( "manifest_json" ),
                    QString::fromUtf8(
                        QJsonDocument( redactedManifest )
                            .toJson( QJsonDocument::Compact ) ) );
                QJsonArray sourceAssets;
                for ( const dataset::SourceAssetRef &ref : parsed.value().sourceAssets() )
                {
                    QJsonObject item;
                    item.insert( QStringLiteral( "asset_id" ), ref.assetId );
                    item.insert( QStringLiteral( "revision" ), qint64( ref.revision ) );
                    item.insert( QStringLiteral( "role" ), ref.role );
                    sourceAssets.append( item );
                }
                datasetRefs.insert( QStringLiteral( "source_assets" ), sourceAssets );
            }
            else
            {
                // Never fall back to the raw store text — export pins without
                // the manifest copy and names the gap instead.
                report.warnings.append(
                    QStringLiteral( "dataset manifest for %1 does not parse;"
                                    " exporting pins without the manifest copy" )
                        .arg( run.datasetVersionId() ) );
            }
        }
        else
        {
            report.warnings.append(
                QStringLiteral( "dataset version %1 not resolvable in store" )
                    .arg( run.datasetVersionId() ) );
        }
    }
    if ( !writeJson( QStringLiteral( "dataset_refs.json" ), datasetRefs ) )
        return report;

    // Environment — denylist re-applied AT THE EXPORT BOUNDARY (#789): a run
    // record assembled before the denylist existed, or through a
    // non-filtering path, must not leak through serialization.
    if ( !writeJson( QStringLiteral( "environment.json" ),
                     run.environment().redacted().toJson() ) )
        return report;

    // Software.
    QJsonObject software;
    software.insert( QStringLiteral( "software_revision" ), run.softwareRevision() );
    software.insert( QStringLiteral( "exported_by_revision" ), options.currentSoftwareRevision );
    if ( !writeJson( QStringLiteral( "software.json" ), software ) )
        return report;

    // Model pin.
    QJsonObject modelRefs;
    if ( !run.modelId().isEmpty() || !run.modelDigest().isEmpty() )
    {
        modelRefs.insert( QStringLiteral( "model_id" ), run.modelId() );
        modelRefs.insert( QStringLiteral( "model_digest" ), run.modelDigest() );
    }
    if ( !writeJson( QStringLiteral( "model_refs.json" ), modelRefs ) )
        return report;

    // Metrics + protocol (#789 review: metrics serialize through the same
    // secret-key pass as parameters — a credential-shaped metric key must
    // not leak either).
    // The metric record is recorded evidence, not a credential carrier: it
    // was scrubbed AT INGESTION (run_recorder), and the persisted
    // metrics_hash binds the stored content. Re-running the denylist here
    // would rewrite legitimate secret-SHAPED metric keys (e.g.
    // "token_accuracy") into "***", breaking the hash round-trip on
    // re-import — so the record goes out byte-identical to the store.
    QJsonObject metrics;
    const auto metricRecord = m_experimentStore.metricRecordForRun( run.runId() );
    if ( metricRecord )
        metrics = metricRecord->toJson();
    if ( !writeJson( QStringLiteral( "metrics.json" ), metrics ) )
        return report;

    // Lineage slice (direct edges of the run node). R24-B (#1581 residual):
    // items are DIRECTION-PRESERVING (from_*/to_* node pairs) so import can
    // re-attach them; the legacy other_kind/other_id keys stay for old
    // readers. The direction predicate compares (kind,id) — an id-only test
    // misdirects any edge whose far endpoint merely shares the run id string.
    LineageGraph graph( m_datasetStore, m_experimentStore );
    LineageNodeId runNode{ QStringLiteral( "run" ), run.runId() };
    QJsonObject provenance;
    QJsonArray edges;
    for ( const LineageEdgeRecord &edge : graph.edgesOf( runNode ) )
    {
        const bool runIsFrom =
            edge.from.kind == runNode.kind && edge.from.id == run.runId();
        QJsonObject item;
        item.insert( QStringLiteral( "edge" ), edge.edgeKind );
        item.insert( QStringLiteral( "from_kind" ), edge.from.kind );
        item.insert( QStringLiteral( "from_id" ), edge.from.id );
        item.insert( QStringLiteral( "to_kind" ), edge.to.kind );
        item.insert( QStringLiteral( "to_id" ), edge.to.id );
        item.insert( QStringLiteral( "other_kind" ),
                     runIsFrom ? edge.to.kind : edge.from.kind );
        item.insert( QStringLiteral( "other_id" ),
                     runIsFrom ? edge.to.id : edge.from.id );
        edges.append( item );
    }
    provenance.insert( QStringLiteral( "run_edges" ), edges );
    // The graph assembly feeds can be knowingly incomplete (paged scan cap
    // or a dataset-side read failure). Preserve those truth flags in the
    // exported evidence instead of letting provenance.json look like a
    // complete graph when it is only a prefix.
    const bool experimentSourceTruncated = graph.experimentSourceTruncated();
    const bool datasetSourceIncomplete = graph.datasetSourceIncomplete();
    provenance.insert( QStringLiteral( "experiment_source_truncated" ),
                       experimentSourceTruncated );
    provenance.insert( QStringLiteral( "dataset_source_incomplete" ),
                       datasetSourceIncomplete );
    if ( experimentSourceTruncated )
    {
        report.warnings.append(
            QStringLiteral( "experiment lineage feed was truncated; provenance.json is a prefix" ) );
    }
    if ( datasetSourceIncomplete )
    {
        report.warnings.append(
            QStringLiteral( "dataset lineage feed is incomplete; provenance.json may omit ancestry" ) );
    }
    if ( !writeJson( QStringLiteral( "provenance.json" ), provenance ) )
        return report;

    // Split pin (from the lineage edge if present; reference only).
    QJsonObject splitPin;
    splitPin.insert( QStringLiteral( "split_manifest_id" ), run.splitManifestId() );
    splitPin.insert( QStringLiteral( "split_fingerprint" ), run.splitFingerprint() );
    if ( !writeJson( QStringLiteral( "split.json" ), splitPin ) )
        return report;

    // README + checksums + manifest last (checksums cover everything else).
    const QString readme = QStringLiteral(
        "# Reproduction Bundle\n\n"
        "This bundle pins one experiment run: dataset version, split, canonical\n"
        "parameters, seed, model digest, allowlisted environment and metrics.\n"
        "Validate with `sicnu_geo_rs_cli reproduce validate --bundle <dir>`.\n"
        "checksums.txt lists the SHA-256 of every file in this directory.\n" );
    if ( !writeFileWithChecksum( dir.filePath( QStringLiteral( "README.md" ) ),
                                 readme.toUtf8(), &error, &checksums, QStringLiteral( "README.md" ) ) )
    {
        appendExportFailure( report, error );
        return report;
    }
    ++report.fileCount;

    QJsonObject manifest;
    manifest.insert( QStringLiteral( "schema_version" ),
                     QString::fromLatin1( kReproductionBundleSchemaVersion ) );
    manifest.insert( QStringLiteral( "run_id" ), run.runId() );
    manifest.insert( QStringLiteral( "mode" ), options.mode == ReproductionBundleOptions::Mode::Portable
                                                    ? QStringLiteral( "portable" )
                                                    : QStringLiteral( "reference" ) );
    // file_count is the total number of files materialized in the bundle
    // directory. At this point report.fileCount excludes the two members
    // written below: manifest.json itself and checksums.txt.
    manifest.insert( QStringLiteral( "file_count" ), report.fileCount + 2 );
    if ( !writeJson( QStringLiteral( "manifest.json" ), manifest ) )
        return report;

    // checksums.txt is the bundle's integrity root: written through
    // atomic publish LAST (#1386; now with a real fsync — QFile::flush() only drains
    // Qt's buffer to the OS, so the previous in-place write could leave a
    // truncated table after a crash, failing the whole bundle on verify.
    {
        const QByteArray checksumBytes = checksums.join( QLatin1Char( '\n' ) ).toUtf8() + "\n";
        // R6: the integrity root publishes through the sidecar authority
        // (temp + fsync + atomic publish) — still written LAST, after every
        // member, exactly as #1386 ordered.
        const sicnu::platform::sidecar::WriteResult checksumResult =
          sicnu::platform::sidecar::write(
            { dir.filePath( QStringLiteral( "checksums.txt" ) ).toUtf8().constData(),
              std::string( checksumBytes.constData(),
                           static_cast<std::size_t>( checksumBytes.size() ) ),
              "" } );
        if ( !checksumResult )
        {
            appendExportFailure(
                report, QStringLiteral( "cannot write checksums.txt atomically: %1" )
                            .arg( QString::fromUtf8( checksumResult.error.c_str() ) ) );
            report.ok = false;
            return report;
        }
    }
    ++report.fileCount;

    // Reaching this point means the integrity root was published after every
    // member: the export succeeded even when warnings disclose lawful evidence
    // degradation. Hard failures never reach here and are separated in errors.
    report.ok = report.errors.isEmpty();
    return report;
}

ReproductionValidation ReproductionBundleExporter::validateBundle(
    const QString &bundleDir, const ReproductionHooks &hooks ) const
{
    ReproductionValidation validation;
    // The struct default is Impossible, so an early exit must assign the
    // verdict EXPLICITLY before returning — every bail-out below sets
    // validation.level = Impossible (or appends its reason and lets the
    // terminal logic decide); reaching the end is what upgrades the verdict
    // to Exact/Partial. The default never counts as a decided verdict.

    // 0. Integrity first: verify checksums.txt against the bundle contents
    // BEFORE trusting any of the documents below (a tampered bundle must
    // not be able to talk its way into a better verdict). An empty or
    // partially-readable table fails here instead of passing vacuously.
    {
        QStringList checksumReasons;
        if ( !verifyBundleChecksums( bundleDir, &checksumReasons ) )
        {
            validation.reasons.append( checksumReasons );
            validation.level = dataset::ReproductionLevel::Impossible;
            return validation;
        }
    }

    bool ok = false;
    const QJsonObject runConfig =
        loadBundleJson( bundleDir, QStringLiteral( "run_config.json" ), &ok );
    if ( !ok )
    {
        validation.level = dataset::ReproductionLevel::Impossible;
        validation.reasons.append( QStringLiteral( "run_config.json missing" ) );
        return validation;
    }

    // 1. Dataset availability + fingerprint match.
    const QString datasetVersionId =
        runConfig.value( QStringLiteral( "dataset_version_id" ) ).toString();
    const QString expectedFingerprint =
        runConfig.value( QStringLiteral( "dataset_fingerprint" ) ).toString();
    if ( datasetVersionId.isEmpty() )
    {
        validation.reasons.append( QStringLiteral( "run has no dataset pin" ) );
        validation.level = dataset::ReproductionLevel::Impossible;
        return validation;
    }
    const auto version = m_datasetStore.versionById(
        dataset::DatasetVersionId::fromString( datasetVersionId ).value_or( dataset::DatasetVersionId{} ) );
    if ( !version )
    {
        validation.reasons.append( QStringLiteral( "dataset version %1 not available" )
                                       .arg( datasetVersionId ) );
        validation.level = dataset::ReproductionLevel::Impossible;
        return validation;
    }
    const QString actualFingerprint = version->fingerprint();
    // An empty recorded fingerprint is MISSING evidence, not a match
    // (F-S-experiment-07-04): the bundle used to append "fingerprint match"
    // unconditionally while comparing nothing, so Exact was reachable with an
    // unbound content identity. Cap the verdict at BestEffort and name the gap.
    const bool fingerprintPinned = !expectedFingerprint.isEmpty();
    if ( fingerprintPinned && actualFingerprint != expectedFingerprint )
    {
        validation.reasons.append( QStringLiteral( "dataset fingerprint mismatch" ) );
        validation.level = dataset::ReproductionLevel::Impossible;
        return validation;
    }
    if ( !fingerprintPinned )
        validation.reasons.append(
            QStringLiteral( "bundle has no dataset fingerprint: content identity is not bound" ) );
    // #1386: the fingerprint binds the manifest BYTES, and a manifest whose
    // source assets carry revision == 0 ("not pinned") can have identical
    // bytes at different upstream revisions — the identity is not bound to
    // a provenance point. Track it: Exact below requires every source
    // revision pinned.
    bool provenancePinned = true;
    {
        const QJsonObject manifestJson =
            QJsonDocument::fromJson( version->manifestJson().toUtf8() ).object();
        for ( const auto &asset :
              manifestJson.value( QStringLiteral( "source_assets" ) ).toArray() )
        {
            if ( asset.toObject().value( QStringLiteral( "revision" ) ).toInteger() <= 0 )
            {
                provenancePinned = false;
                break;
            }
        }
        if ( !provenancePinned )
            validation.reasons.append(
                QStringLiteral( "source revision not pinned (revision = 0): identical working "
                                "bytes at different upstream revisions share this identity" ) );
    }
    validation.reasons.append( QStringLiteral( "dataset version available, fingerprint match" ) );

    // 2. Model digest.
    bool modelChecked = false;
    {
        bool modelOk = false;
        const QJsonObject modelRefs =
            loadBundleJson( bundleDir, QStringLiteral( "model_refs.json" ), &modelOk );
        if ( modelOk && !modelRefs.isEmpty() )
        {
            const QString modelId = modelRefs.value( QStringLiteral( "model_id" ) ).toString();
            const QString modelDigest =
                modelRefs.value( QStringLiteral( "model_digest" ) ).toString();
            if ( hooks.modelAvailable )
            {
                modelChecked = true;
                if ( hooks.modelAvailable( modelId, modelDigest ) )
                    validation.reasons.append( QStringLiteral( "model digest match" ) );
                else
                {
                    validation.reasons.append( QStringLiteral( "model not resolvable at pinned digest" ) );
                    validation.level = dataset::ReproductionLevel::Impossible;
                    return validation;
                }
            }
            else
            {
                validation.reasons.append( QStringLiteral( "model availability not checkable" ) );
            }
        }
    }

    // 3. Algorithm availability.
    const QString algorithmId = runConfig.value( QStringLiteral( "algorithm_id" ) ).toString();
    if ( !algorithmId.isEmpty() )
    {
        if ( hooks.algorithmAvailable )
        {
            if ( hooks.algorithmAvailable( algorithmId ) )
                validation.reasons.append( QStringLiteral( "algorithm available" ) );
            else
            {
                validation.reasons.append( QStringLiteral( "algorithm %1 unavailable" ).arg( algorithmId ) );
                validation.level = dataset::ReproductionLevel::Impossible;
                return validation;
            }
        }
        else
            validation.reasons.append( QStringLiteral( "algorithm availability not checkable" ) );
    }

    // 4. Workflow validity (when the algorithm is a workflow).
    if ( hooks.workflowValid && algorithmId.startsWith( QLatin1String( "workflow" ) ) )
    {
        if ( hooks.workflowValid( algorithmId ) )
            validation.reasons.append( QStringLiteral( "workflow valid" ) );
        else
        {
            validation.reasons.append( QStringLiteral( "workflow invalid for current engine" ) );
            validation.level = dataset::ReproductionLevel::Impossible;
            return validation;
        }
    }

    // 5. Artifacts present — an UNWIRED artifact hook is a checked-nothing
    // outcome and caps the verdict at BestEffort (the header contract: unwired
    // hooks never fabricate Exact).
    bool artifactsOk = true;
    bool artifactsChecked = false;
    {
        const auto runRecord = m_experimentStore.runById(
            runConfig.value( QStringLiteral( "run_id" ) ).toString() );
        if ( runRecord && hooks.artifactAvailable )
        {
            artifactsChecked = true;
            for ( const ExperimentRun::Artifact &artifact : runRecord->artifacts() )
            {
                if ( !hooks.artifactAvailable( artifact.path, artifact.sizeBytes ) )
                {
                    artifactsOk = false;
                    validation.reasons.append(
                        QStringLiteral( "artifact missing: %1" ).arg( artifact.path ) );
                }
            }
        }
    }

    // 6. Environment compatibility: the honest check compares the recorded
    // run environment against the CURRENT machine, not against itself.
    bool environmentIdentical = false;
    {
        const auto runRecord = m_experimentStore.runById(
            runConfig.value( QStringLiteral( "run_id" ) ).toString() );
        bool envOk = false;
        const QJsonObject environmentJson =
            loadBundleJson( bundleDir, QStringLiteral( "environment.json" ), &envOk );
        if ( runRecord && envOk )
        {
            // environment.json was written from the REDACTED snapshot at the
            // export boundary. Compare like with like: evaluating the
            // unredacted in-store object here makes a correctly redacted
            // bundle look different from its own record whenever a legacy or
            // hand-assembled run still carries a filtered variable.
            const RunEnvironment recordedRedacted = runRecord->environment().redacted();
            environmentIdentical =
                environmentJson == recordedRedacted.toJson() &&
                recordedRedacted == RunEnvironment::captureCurrent().redacted();
            validation.reasons.append( environmentIdentical
                                           ? QStringLiteral( "environment identical to this machine"
                                                             " and the recording run" )
                                           : QStringLiteral( "environment differs from this machine"
                                                             " or the recording run" ) );
        }
    }

    const bool strictRun = runConfig.value( QStringLiteral( "determinism" ) ).toString() ==
                           QStringLiteral( "strict" );
    // Exact demands pinned provenance (#1386): unpinned source revisions
    // mean the identity is not bound to an upstream point, so byte-identical
    // replay is not actually guaranteed — the honest ceiling is Compatible.
    if ( artifactsOk && artifactsChecked && environmentIdentical && strictRun && modelChecked
         && provenancePinned && fingerprintPinned )
        validation.level = dataset::ReproductionLevel::Exact;
    else if ( artifactsOk && modelChecked && fingerprintPinned )
        validation.level = dataset::ReproductionLevel::Compatible;
    else
        validation.level = dataset::ReproductionLevel::BestEffort;
    return validation;
}

} // namespace sicnu::experiment
