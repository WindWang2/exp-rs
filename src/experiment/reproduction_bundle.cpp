// reproduction_bundle.cpp — bundle export + reproduction validation.
#include "reproduction_bundle.h"

#include "platform/durable_sidecar.h"

#include "../dataset/dataset_manifest.h"
#include "../dataset/dataset_store.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QTextStream>

#include <cmath>
#include <map>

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
    // #2789: the checksum pass streams its members, but this load used to
    // readAll() them whole — a checksums-valid bundle with a GB-sized
    // run_config/environment member OOMed the validate/compare path. Apply
    // the same metadata budget as the importer: size precheck, read max+1,
    // refuse beyond the cap, and never parse unchecked bytes.
    if ( file.size() > kMaxBundleMetadataBytes )
    {
        *ok = false;
        return {};
    }
    const QByteArray raw = file.read( kMaxBundleMetadataBytes + 1 );
    if ( raw.size() > kMaxBundleMetadataBytes )
    {
        *ok = false;
        return {};
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson( raw, &parseError );
    if ( parseError.error != QJsonParseError::NoError || !doc.isObject() )
    {
        *ok = false;
        return {};
    }
    return doc.object();
}

/// Records a hard export failure in the typed errors channel while keeping
/// the legacy warnings superset intact for existing CLI/MCP consumers.
void appendExportFailure( ReproductionBundleReport &report, const QString &message )
{
    report.errors.append( message );
    report.warnings.append( message );
}

/// Stream-hash a local regular file in 1 MiB chunks (matching verifyBundleChecksums).
QString hashFileSha256( const QString &path, QString *errorOut )
{
    QFile f( path );
    if ( !f.open( QIODevice::ReadOnly ) )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot open payload %1: %2" ).arg( path, f.errorString() );
        return {};
    }
    QCryptographicHash hash( QCryptographicHash::Sha256 );
    constexpr qint64 kChunkSize = 1024 * 1024;
    while ( !f.atEnd() )
    {
        const QByteArray chunk = f.read( kChunkSize );
        if ( chunk.isEmpty() )
            break;
        hash.addData( chunk );
    }
    if ( f.error() != QFileDevice::NoError )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "error reading payload %1: %2" ).arg( path, f.errorString() );
        return {};
    }
    return QString::fromLatin1( hash.result().toHex() );
}

/// Flatten all numeric JSON leaves under @a obj into dot-separated keys.
void collectNumericLeaves( const QJsonObject &obj, const QString &prefix,
                           std::map<QString, double> &out )
{
    for ( auto it = obj.constBegin(); it != obj.constEnd(); ++it )
    {
        const QString key = prefix.isEmpty() ? it.key() : ( prefix + QLatin1Char( '.' ) + it.key() );
        if ( it.value().isDouble() )
        {
            out[key] = it.value().toDouble();
        }
        else if ( it.value().isObject() )
        {
            collectNumericLeaves( it.value().toObject(), key, out );
        }
    }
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
    json.insert( QStringLiteral( "payload_file_count" ), payloadFileCount );
    json.insert( QStringLiteral( "copied_bytes" ), copiedBytes );
    json.insert( QStringLiteral( "degraded_to_reference" ), degradedToReference );
    json.insert( QStringLiteral( "warnings" ), QJsonArray::fromStringList( warnings ) );
    return json;
}

QJsonObject ReplayMetricDiff::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "key" ), key );
    json.insert( QStringLiteral( "expected" ), expected );
    json.insert( QStringLiteral( "actual" ), actual );
    json.insert( QStringLiteral( "abs_diff" ), absDiff );
    json.insert( QStringLiteral( "within_tolerance" ), withinTolerance );
    return json;
}

QJsonObject ReplayComparisonReport::toJson() const
{
    QJsonObject json;
    json.insert( QStringLiteral( "ok" ), ok );
    json.insert( QStringLiteral( "bundle_path" ), bundlePath );
    json.insert( QStringLiteral( "expected_run_id" ), expectedRunId );
    json.insert( QStringLiteral( "actual_run_id" ), actualRunId );
    json.insert( QStringLiteral( "tolerance" ), tolerance );
    json.insert( QStringLiteral( "matched_count" ), matchedCount );
    json.insert( QStringLiteral( "mismatched_count" ), mismatchedCount );
    json.insert( QStringLiteral( "missing_keys" ), QJsonArray::fromStringList( missingKeys ) );
    QJsonArray diffArray;
    for ( const ReplayMetricDiff &d : diffs )
        diffArray.append( d.toJson() );
    json.insert( QStringLiteral( "diffs" ), diffArray );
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
    const auto runRecord = m_experimentStore.runById( runId );
    if ( !runRecord )
    {
        appendExportFailure( report, QStringLiteral( "run %1 not found" ).arg( runId ) );
        return report;
    }
    const ExperimentRun &run = *runRecord;

    ReproductionBundleOptions::Mode effectiveMode = options.mode;
    if ( effectiveMode == ReproductionBundleOptions::Mode::Portable && options.portableMaxBytes < 0 )
    {
        appendExportFailure(
            report, QStringLiteral( "portableMaxBytes (%1) must be non-negative" ).arg( options.portableMaxBytes ) );
        return report;
    }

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
    const QJsonObject redactedParameters = RunEnvironment::redactSecretKeys( run.parameters() );
    runConfig.insert( QStringLiteral( "parameters" ), redactedParameters );
    // Identity pins the validator (and any consumer) needs at minimum.
    runConfig.insert( QStringLiteral( "dataset_version_id" ), run.datasetVersionId() );
    runConfig.insert( QStringLiteral( "dataset_fingerprint" ), run.datasetFingerprint() );
    runConfig.insert( QStringLiteral( "split_manifest_id" ), run.splitManifestId() );
    runConfig.insert( QStringLiteral( "split_fingerprint" ), run.splitFingerprint() );
    // #2788: the hashes must bind what the bundle actually CONTAINS. Hashing
    // the unredacted parameters while exporting the redacted ones made every
    // secret-bearing run unimportable — the importer faithfully recomputes
    // over the redacted set and the fingerprints never matched. These hashes
    // are integrity pins, not signatures (the algorithm is public and the
    // inputs ride along), so deriving them from the exported redacted
    // parameters costs no verification strength.
    runConfig.insert( QStringLiteral( "config_hash" ), runConfigHash( redactedParameters ) );
    RunExecutionIdentity exportedIdentity = run.executionIdentity();
    exportedIdentity.parameters = redactedParameters;
    runConfig.insert(
        QStringLiteral( "execution_fingerprint" ),
        runExecutionFingerprint( exportedIdentity ) );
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
    else if ( !run.metrics().isEmpty() )
        metrics.insert( QStringLiteral( "metrics" ),
                        RunEnvironment::redactSecretKeys( run.metrics() ) );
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
    // Preserve truncation truth flags: otherwise provenance.json can look
    // like a complete graph when it is only a prefix of the lineage feeds.
    const bool experimentSourceTruncated = graph.experimentSourceTruncated();
    const bool datasetSourceIncomplete = graph.datasetSourceIncomplete();
    provenance.insert( QStringLiteral( "experiment_source_truncated" ), experimentSourceTruncated );
    provenance.insert( QStringLiteral( "dataset_source_incomplete" ), datasetSourceIncomplete );
    if ( experimentSourceTruncated )
        report.warnings.append(
            QStringLiteral( "experiment lineage feed was truncated; provenance.json is a prefix" ) );
    if ( datasetSourceIncomplete )
        report.warnings.append(
            QStringLiteral( "dataset lineage feed is incomplete; provenance.json may omit ancestry" ) );
    if ( !writeJson( QStringLiteral( "provenance.json" ), provenance ) )
        return report;

    // Split pin (from the lineage edge if present; reference only).
    QJsonObject splitPin;
    splitPin.insert( QStringLiteral( "split_manifest_id" ), run.splitManifestId() );
    splitPin.insert( QStringLiteral( "split_fingerprint" ), run.splitFingerprint() );
    if ( !writeJson( QStringLiteral( "split.json" ), splitPin ) )
        return report;

    // Portable mode: capped payload copy into data/<sha256>.<ext> (mirroring
    // data/governance/repro_bundle.cpp's budget policy). Regular local files
    // referenced by run.artifacts() and file-valued run.parameters() are
    // stream-hashed, deduplicated by content digest, copied into data/, and
    // covered by checksums.txt so ReproductionBundleImporter can relocate them
    // safely on another machine.
    QJsonArray portablePayloads;
    if ( effectiveMode == ReproductionBundleOptions::Mode::Portable )
    {
        struct CandidatePayload
        {
            QString role;
            QString path;
        };
        QVector<CandidatePayload> candidates;
        QSet<QString> seenPaths;
        auto addCandidate = [&]( const QString &role, const QString &rawPath ) {
            if ( rawPath.isEmpty() )
                return;
            // EN-27-F05: a dropped RUN ARTIFACT must be named — a portable
            // bundle that silently omits the run's primary output looks
            // complete on the receiving machine. (Silent param-file skips
            // keep their quieter semantics.)
            const bool isRunArtifact = role.startsWith( QLatin1String( "artifact:" ) );
            const QFileInfo fi( rawPath );
            if ( !fi.exists() )
            {
                if ( isRunArtifact )
                    report.warnings.append(
                        QStringLiteral( "portable export: run artifact %1 (%2) does not exist" )
                            .arg( role, rawPath ) );
                return;
            }
            if ( fi.isSymLink() )
            {
                if ( isRunArtifact )
                    report.warnings.append(
                        QStringLiteral( "portable export: run artifact %1 (%2) is a symlink; refused" )
                            .arg( role, rawPath ) );
                return;
            }
            if ( !fi.isFile() )
            {
                if ( isRunArtifact )
                    report.warnings.append(
                        QStringLiteral( "portable export: run artifact %1 (%2) is not a regular file" )
                            .arg( role, rawPath ) );
                return;
            }
            const QString canon = fi.canonicalFilePath();
            if ( canon.isEmpty() || seenPaths.contains( canon ) )
                return;
            if ( options.payloadPathAllowed && !options.payloadPathAllowed( canon ) )
            {
                report.warnings.append(
                    QStringLiteral( "portable payload outside allowed boundary skipped (%1)" )
                        .arg( role ) );
                return;
            }
            seenPaths.insert( canon );
            candidates.append( { role, canon } );
        };
        for ( const ExperimentRun::Artifact &art : run.artifacts() )
            addCandidate( QStringLiteral( "artifact:%1" ).arg( art.role.isEmpty() ? QStringLiteral( "primary" ) : art.role ),
                          art.path );
        const QJsonObject sanitizedParams = RunEnvironment::redactSecretKeys( run.parameters() );
        for ( auto it = sanitizedParams.constBegin(); it != sanitizedParams.constEnd(); ++it )
        {
            if ( it.value().isString() )
                addCandidate( QStringLiteral( "param:%1" ).arg( it.key() ), it.value().toString() );
        }

        QDir dataDir( dir.filePath( QStringLiteral( "data" ) ) );
        const bool hadPreexistingDataDir = dataDir.exists();
        QSet<QString> copiedRelPaths;
        QHash<QString, QString> copiedDigestByRelPath; // EN-27-F06: digest of the COPY
        QStringList newlyCopiedRelPaths;
        QStringList payloadChecksums;
        qint64 copiedBytes = 0;
        bool budgetExceeded = false;

        for ( const CandidatePayload &cand : candidates )
        {
            const QFileInfo fi( cand.path );
            const qint64 sz = fi.size();
            if ( sz < 0 )
                continue;
            QString hashErr;
            const QString digest = hashFileSha256( cand.path, &hashErr );
            if ( digest.isEmpty() )
            {
                // EN-27-F05: the failure names the payload and its role.
                report.warnings.append(
                    QStringLiteral( "portable export: cannot hash %1 (%2): %3" )
                        .arg( cand.role, cand.path, hashErr ) );
                continue;
            }
            const QString suffix = fi.suffix();
            const QString fileName =
                QStringLiteral( "%1.%2" ).arg( digest, suffix.isEmpty() ? QStringLiteral( "bin" ) : suffix );
            const QString relPath = QStringLiteral( "data/" ) + fileName;

            if ( !copiedRelPaths.contains( relPath ) )
            {
                if ( copiedBytes + sz > options.portableMaxBytes )
                {
                    budgetExceeded = true;
                    report.warnings.append(
                        QStringLiteral( "portable payload budget exceeded (%1 + %2 > %3 bytes); "
                                        "degrading bundle mode to reference" )
                            .arg( copiedBytes )
                            .arg( sz )
                            .arg( options.portableMaxBytes ) );
                    break;
                }
                if ( !dataDir.exists() && !dir.mkpath( QStringLiteral( "data" ) ) )
                {
                    report.warnings.append( QStringLiteral( "cannot create data/ directory in bundle" ) );
                    budgetExceeded = true;
                    break;
                }
                const QString dstPath = dir.filePath( relPath );
                if ( QFile::exists( dstPath ) )
                    QFile::remove( dstPath );
                if ( !QFile::copy( cand.path, dstPath ) )
                {
                    report.warnings.append(
                        QStringLiteral( "cannot copy portable payload %1 into bundle" ).arg( cand.path ) );
                    continue;
                }
                // EN-27-F06: the source can change between the hash above
                // and this copy (another writer), which would put bytes into
                // the bundle that checksums.txt does not describe. Re-hash
                // the COPY and pin the bundle to what it actually contains.
                QString copyHashErr;
                const QString copiedDigest = hashFileSha256( dstPath, &copyHashErr );
                if ( copiedDigest.isEmpty() )
                {
                    report.warnings.append(
                        QStringLiteral( "cannot verify copied payload %1: %2" )
                            .arg( dstPath, copyHashErr ) );
                    QFile::remove( dstPath );
                    continue;
                }
                if ( copiedDigest != digest )
                {
                    report.warnings.append(
                        QStringLiteral( "portable payload %1 changed during export;"
                                        " the bundle pins the copied bytes" )
                            .arg( cand.path ) );
                }
                copiedRelPaths.insert( relPath );
                copiedDigestByRelPath.insert( relPath, copiedDigest );
                newlyCopiedRelPaths.append( relPath );
                // The budget and metadata pin the COPY (the source may have
                // changed size mid-export — EN-27-F06).
                copiedBytes += QFileInfo( dstPath ).size();
                payloadChecksums.append( copiedDigest + QStringLiteral( "  " ) + relPath );
                ++report.payloadFileCount;
                ++report.fileCount;
            }

            QJsonObject entry;
            entry.insert( QStringLiteral( "role" ), cand.role );
            entry.insert( QStringLiteral( "original_path" ), cand.path );
            entry.insert( QStringLiteral( "bundle_path" ), relPath );
            // EN-27-F06: a copied payload is pinned by the digest of the bytes
            // actually in the bundle (they may differ from the source hash
            // when the source changed mid-export); only a de-duplicated
            // candidate that was never re-copied falls back to its own hash,
            // which is the content-addressed name it shares.
            entry.insert( QStringLiteral( "sha256" ),
                          copiedDigestByRelPath.value( relPath, digest ) );
            // The metadata pins the copy's actual size (EN-27-F06).
            entry.insert( QStringLiteral( "size_bytes" ),
                          copiedRelPaths.contains( relPath )
                              ? QFileInfo( dir.filePath( relPath ) ).size()
                              : sz );
            portablePayloads.append( entry );
        }

        if ( budgetExceeded )
        {
            // Remove only the payload files copied during this export; never
            // recursively delete a pre-existing data/ directory.
            for ( const QString &rel : newlyCopiedRelPaths )
                QFile::remove( dir.filePath( rel ) );
            if ( !hadPreexistingDataDir && dataDir.exists() )
                dir.rmdir( QStringLiteral( "data" ) );
            report.fileCount -= report.payloadFileCount;
            report.payloadFileCount = 0;
            report.copiedBytes = 0;
            report.degradedToReference = true;
            portablePayloads = QJsonArray();
            effectiveMode = ReproductionBundleOptions::Mode::Reference;
        }
        else
        {
            report.copiedBytes = copiedBytes;
            checksums.append( payloadChecksums );
        }
    }

    // README + checksums + manifest last (checksums cover everything else).
    const QString readme = QStringLiteral(
        "# Reproduction Bundle\n\n"
        "This bundle pins one experiment run: dataset version, split, canonical\n"
        "parameters, seed, model digest, allowlisted environment and metrics.\n"
        "Validate with `sicnu_geo_rs_cli reproduce validate --bundle <dir>`.\n"
        "Compare a replayed run with `sicnu_geo_rs_cli reproduce compare --bundle <dir> --run <id>`.\n"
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
    manifest.insert( QStringLiteral( "mode" ), effectiveMode == ReproductionBundleOptions::Mode::Portable
                                                    ? QStringLiteral( "portable" )
                                                    : QStringLiteral( "reference" ) );
    // file_count is the total number of files materialized in the bundle
    // directory. At this point report.fileCount excludes manifest.json and
    // checksums.txt, which are written below.
    manifest.insert( QStringLiteral( "file_count" ), report.fileCount + 2 );
    if ( effectiveMode == ReproductionBundleOptions::Mode::Portable )
    {
        manifest.insert( QStringLiteral( "portable_max_bytes" ), options.portableMaxBytes );
        manifest.insert( QStringLiteral( "portable_bytes_copied" ), report.copiedBytes );
        manifest.insert( QStringLiteral( "portable_payloads" ), portablePayloads );
    }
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

    // Reaching this point means the integrity root was published. Lawful
    // evidence degradation is disclosed in warnings; hard failures use errors.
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
    // EN-27-F04: an unwired algorithm-availability hook is checked-nothing
    // — it must keep the verdict out of Exact exactly like an unwired
    // artifact hook (the header contract: unwired hooks never fabricate
    // Exact).
    bool algorithmChecked = algorithmId.isEmpty();
    if ( !algorithmId.isEmpty() )
    {
        if ( hooks.algorithmAvailable )
        {
            algorithmChecked = true;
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
         && algorithmChecked && provenancePinned && fingerprintPinned )
        validation.level = dataset::ReproductionLevel::Exact;
    else if ( artifactsOk && modelChecked && fingerprintPinned )
        validation.level = dataset::ReproductionLevel::Compatible;
    else
        validation.level = dataset::ReproductionLevel::BestEffort;
    return validation;
}

ReplayComparisonReport ReproductionBundleExporter::compareBundleWithRun(
    const QString &bundleDir, const QString &actualRunId, double tolerance ) const
{
    ReplayComparisonReport report;
    report.bundlePath = QDir( bundleDir ).absolutePath();
    report.actualRunId = actualRunId;
    report.tolerance = tolerance;

    if ( !std::isfinite( tolerance ) || tolerance < 0.0 )
    {
        report.warnings.append( QStringLiteral( "tolerance must be finite and non-negative" ) );
        return report;
    }

    // 0. Integrity first: refuse tampered bundles before reading metrics.json.
    QStringList checksumReasons;
    if ( !verifyBundleChecksums( bundleDir, &checksumReasons ) )
    {
        report.warnings.append( checksumReasons );
        return report;
    }

    bool ok = false;
    const QJsonObject manifest =
        loadBundleJson( bundleDir, QStringLiteral( "manifest.json" ), &ok );
    if ( ok )
        report.expectedRunId = manifest.value( QStringLiteral( "run_id" ) ).toString();

    const QJsonObject bundleMetricsDoc =
        loadBundleJson( bundleDir, QStringLiteral( "metrics.json" ), &ok );
    if ( !ok )
    {
        report.warnings.append( QStringLiteral( "metrics.json missing in bundle" ) );
        return report;
    }

    const auto actualRun = m_experimentStore.runById( actualRunId );
    if ( !actualRun )
    {
        report.warnings.append( QStringLiteral( "actual run %1 not found in store" ).arg( actualRunId ) );
        return report;
    }

    // EN-27-F03: identical numeric metrics on DIFFERENT inputs are not a
    // reproduction — the identity pins come before the numbers. run B may
    // use another dataset, algorithm, version, split, or parameters and
    // still match every metric value; the compare used to report ok.
    bool okConfig = false;
    const QJsonObject bundleRunConfig =
        loadBundleJson( bundleDir, QStringLiteral( "run_config.json" ), &okConfig );
    if ( !okConfig )
    {
        report.warnings.append( QStringLiteral( "run_config.json missing in bundle" ) );
        return report;
    }
    const QString redactedParamsHash =
        runConfigHash( RunEnvironment::redactSecretKeys( actualRun->parameters() ) );
    const bool identityMatches =
        bundleRunConfig.value( QStringLiteral( "algorithm_id" ) ).toString()
            == actualRun->algorithmId()
        && bundleRunConfig.value( QStringLiteral( "algorithm_version" ) ).toString()
            == actualRun->algorithmVersion()
        && bundleRunConfig.value( QStringLiteral( "dataset_version_id" ) ).toString()
            == actualRun->datasetVersionId()
        && bundleRunConfig.value( QStringLiteral( "dataset_fingerprint" ) ).toString()
            == actualRun->datasetFingerprint()
        && bundleRunConfig.value( QStringLiteral( "split_manifest_id" ) ).toString()
            == actualRun->splitManifestId()
        && bundleRunConfig.value( QStringLiteral( "split_fingerprint" ) ).toString()
            == actualRun->splitFingerprint()
        && bundleRunConfig.value( QStringLiteral( "config_hash" ) ).toString()
            == redactedParamsHash;
    if ( !identityMatches )
    {
        report.warnings.append(
            QStringLiteral( "identity pins differ between the bundle and run %1"
                            " (algorithm/dataset/split/parameters); the metric values"
                            " are not a reproduction" )
                .arg( actualRunId ) );
        return report;
    }

    QJsonObject expectedSource = bundleMetricsDoc.contains( QStringLiteral( "metrics" ) )
                                     ? bundleMetricsDoc.value( QStringLiteral( "metrics" ) ).toObject()
                                     : bundleMetricsDoc;
    QJsonObject actualSource;
    const auto actualMetricRec = m_experimentStore.metricRecordForRun( actualRunId );
    if ( actualMetricRec )
        actualSource = actualMetricRec->metrics;
    else
        actualSource = actualRun->metrics();

    std::map<QString, double> expectedLeaves;
    std::map<QString, double> actualLeaves;
    collectNumericLeaves( expectedSource, QString(), expectedLeaves );
    collectNumericLeaves( actualSource, QString(), actualLeaves );

    if ( expectedLeaves.empty() )
    {
        report.warnings.append( QStringLiteral( "bundle metrics.json contains no numeric metrics to compare" ) );
        return report;
    }

    for ( const auto &[key, expVal] : expectedLeaves )
    {
        const auto it = actualLeaves.find( key );
        if ( it == actualLeaves.end() )
        {
            report.missingKeys.append( key );
            continue;
        }
        const double actVal = it->second;
        const bool finiteBoth = std::isfinite( expVal ) && std::isfinite( actVal );
        const double diff = finiteBoth ? std::fabs( actVal - expVal )
                                       : std::numeric_limits<double>::infinity();
        const bool within = finiteBoth && diff <= tolerance;
        ReplayMetricDiff item;
        item.key = key;
        item.expected = expVal;
        item.actual = actVal;
        item.absDiff = diff;
        item.withinTolerance = within;
        report.diffs.append( item );
        if ( within )
            ++report.matchedCount;
        else
            ++report.mismatchedCount;
    }

    report.ok = report.warnings.isEmpty() && report.missingKeys.isEmpty() && report.mismatchedCount == 0;
    return report;
}

} // namespace sicnu::experiment
