// test_dataset_w2_r7.cpp — OCR deep-audit P2/P3 wave-2, round 7 (swarm-
// p2p3-wave2-202612) regression lane: leakage-report audited-check names
// are validated on read, split-manifest fold domains are method-conditional,
// the EN-39-F03 role-change diff probe, and the loud corrupt-row contract
// of leakageReportsForSplit.
#include <catch2/catch_test_macros.hpp>

#include "dataset/dataset_ids.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/dataset_version.h"
#include "dataset/leakage_audit.h"
#include "dataset/split.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QtGlobal>

#include <sqlite3.h>

using namespace sicnu::dataset;

namespace
{

DatasetManifest makeManifest( const QString &datasetId, const QString &versionId,
                              const QString &sourceRole )
{
    DatasetManifest manifest;
    manifest.setDatasetId( datasetId );
    manifest.setVersionId( versionId );
    manifest.setName( QStringLiteral( "Wave-2 R7 Diff Probe" ) );
    manifest.setCreatedAtUtc( QDateTime::fromString(
        QStringLiteral( "2026-12-29T00:00:00.000Z" ), Qt::ISODateWithMs ) );

    SourceAssetRef source;
    source.assetId = QStringLiteral( "0a0a0a0a-1111-4222-8333-444444444444" );
    source.revision = 3;
    source.role = sourceRole;
    manifest.sourceAssets().append( source );

    DatasetEntry entry;
    entry.kind = QStringLiteral( "asset" );
    entry.refId = QStringLiteral( "11111111-2222-4333-8444-5555555555a1" );
    entry.role = QStringLiteral( "image" );
    manifest.entries().append( entry );

    manifest.schema().modality = QStringLiteral( "optical" );
    manifest.schema().crs = QStringLiteral( "EPSG:32650" );
    manifest.schema().resolutionX = 10.0;
    manifest.schema().resolutionY = 10.0;
    return manifest;
}

SplitManifest makeFoldManifest()
{
    SplitManifest manifest;
    manifest.setManifestId( QStringLiteral( "11111111-2222-4333-8444-5555555555f1" ) );
    manifest.setDatasetVersionId( QStringLiteral( "22222222-3333-4444-8555-6666666666v1" ) );
    SplitConfig config;
    config.method = SplitMethod::SpatialKFold;
    config.foldCount = 5;
    config.blockSizeX = 10.0;
    config.blockSizeY = 10.0;
    config.seed = 1;
    manifest.setConfig( config );
    manifest.setDeterminism( DeterminismGrade::Strict );

    QVector<SplitAssignment> assignments;
    SplitAssignment a;
    a.sampleId = QStringLiteral( "s1" );
    a.fold = 0;
    assignments.append( a );
    SplitAssignment b;
    b.sampleId = QStringLiteral( "s2" );
    b.fold = 1;
    assignments.append( b );
    manifest.assignments() = assignments;
    return manifest;
}

} // namespace

// ---------------------------------------------------------------------------
// EN-25-F09: audited_checks claims which checks produced a report. A
// hand-built report claiming "bogus" used to parse and feed
// verdictFromLeakageReport — the verdict rested on checks that never
// existed. Unknown names are refused on read.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F09: leakage reports claiming unknown audited checks are refused",
           "[dataset][w2][r7][EN-25-F09]" )
{
    LeakageReport report;
    report.setDatasetVersionId( QStringLiteral( "v" ) );
    report.setAuditedChecks( QStringList{ QStringLiteral( "exact_duplicate" ) } );
    report.setSampleCount( 1 );

    const QJsonObject honest = report.toJson();
    REQUIRE( LeakageReport::fromJson( honest ).has_value() );

    QJsonObject bogus = honest;
    bogus.insert( QStringLiteral( "audited_checks" ),
                  QJsonArray{ QStringLiteral( "bogus" ) } );
    const auto refused = LeakageReport::fromJson( bogus );
    REQUIRE( !refused.has_value() );
    REQUIRE( refused.diagnostics().first().code ==
             QStringLiteral( "dataset.leakage_report_invalid" ) );
}

// ---------------------------------------------------------------------------
// EN-25-F10: the fold domain is method-conditional — a fold-method manifest
// must name a real fold, and no fold may reach the config's fold count. A
// missing fold key (defaulting to -1) and an INT_MAX fold used to pass.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F10: fold-method manifests keep their fold domain",
           "[dataset][w2][r7][EN-25-F10]" )
{
    const QJsonObject base = makeFoldManifest().toJson();

    // Missing fold key on a fold-method manifest → refuse.
    {
        QJsonObject json = base;
        QJsonArray assignments = json.value( QStringLiteral( "assignments" ) ).toArray();
        QJsonObject first = assignments.at( 0 ).toObject();
        first.remove( QStringLiteral( "fold" ) );
        assignments.replace( 0, first );
        json.insert( QStringLiteral( "assignments" ), assignments );
        const auto refused = SplitManifest::fromJson( json );
        REQUIRE( !refused.has_value() );
        REQUIRE( refused.diagnostics().first().message ==
                 QStringLiteral( "assignment fold out of domain" ) );
    }
    // fold = INT_MAX → refuse.
    {
        QJsonObject json = base;
        QJsonArray assignments = json.value( QStringLiteral( "assignments" ) ).toArray();
        QJsonObject first = assignments.at( 0 ).toObject();
        first.insert( QStringLiteral( "fold" ), 2147483647 );
        assignments.replace( 0, first );
        json.insert( QStringLiteral( "assignments" ), assignments );
        const auto refused = SplitManifest::fromJson( json );
        REQUIRE( !refused.has_value() );
    }
    // fold >= foldCount → refuse.
    {
        QJsonObject json = base;
        QJsonArray assignments = json.value( QStringLiteral( "assignments" ) ).toArray();
        QJsonObject first = assignments.at( 0 ).toObject();
        first.insert( QStringLiteral( "fold" ), 5 );
        assignments.replace( 0, first );
        json.insert( QStringLiteral( "assignments" ), assignments );
        REQUIRE( !SplitManifest::fromJson( json ).has_value() );
    }
    // X-DATA-01-F16 (fixed earlier, pinned): duplicate sample id → refuse.
    {
        QJsonObject json = base;
        QJsonArray assignments = json.value( QStringLiteral( "assignments" ) ).toArray();
        QJsonObject second = assignments.at( 1 ).toObject();
        second.insert( QStringLiteral( "sample_id" ), QStringLiteral( "s1" ) );
        assignments.replace( 1, second );
        json.insert( QStringLiteral( "assignments" ), assignments );
        REQUIRE( !SplitManifest::fromJson( json ).has_value() );
    }
    // In-domain folds still parse.
    REQUIRE( SplitManifest::fromJson( base ).has_value() );
}

// ---------------------------------------------------------------------------
// EN-25-F10 (review correction): the leave-one-*-out family numbers one fold
// per distinct grouping key and never touches foldCount — six scenes yield
// folds 0..5 with the default foldCount of 5. The config-derived ceiling
// used to refuse those manifests as "assignment fold out of domain", so every
// persisted leave-one-out split read back as a corrupt row.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-25-F10: leave-one-out manifests number folds past foldCount",
           "[dataset][w2][r7][EN-25-F10]" )
{
    SplitConfig config;
    config.method = SplitMethod::LeaveOneSceneOut;
    QVector<SplitInput> inputs;
    for ( int i = 0; i < 6; ++i )
    {
        SplitInput in;
        in.sampleId = QStringLiteral( "s%1" ).arg( i );
        in.sceneId = QStringLiteral( "scene-%1" ).arg( i );
        inputs.append( in );
    }
    const auto generated = SplitEngine::generate( config, QStringLiteral( "version-1" ), inputs );
    REQUIRE( generated.has_value() );
    REQUIRE( generated->config().foldCount == 5 );
    QSet<int> folds;
    for ( const SplitAssignment &assignment : generated->assignments() )
        folds.insert( assignment.fold );
    REQUIRE( folds.size() == 6 );

    // The engine's own output must read back (dataset_store_splits persists
    // manifests through toJson/fromJson).
    const auto reread = SplitManifest::fromJson( generated->toJson() );
    REQUIRE( reread.has_value() );
    REQUIRE( reread->assignments().size() == 6 );

    // The ceiling for this family is the assignment count: a fold that names
    // no key is still out of domain.
    QJsonObject json = generated->toJson();
    QJsonArray assignments = json.value( QStringLiteral( "assignments" ) ).toArray();
    QJsonObject first = assignments.at( 0 ).toObject();
    first.insert( QStringLiteral( "fold" ), 6 );
    assignments.replace( 0, first );
    json.insert( QStringLiteral( "assignments" ), assignments );
    const auto refused = SplitManifest::fromJson( json );
    REQUIRE( !refused.has_value() );
    REQUIRE( refused.diagnostics().first().message ==
             QStringLiteral( "assignment fold out of domain" ) );
}

// ---------------------------------------------------------------------------
// EN-39-F03 probe: a role-only source-asset change must be visible in the
// diff (sourceAssetsChanged). Defaulted SourceAssetRef equality includes
// the role, so the current diff already detects it — this pin keeps it
// that way.
// ---------------------------------------------------------------------------

TEST_CASE( "EN-39-F03: source-asset role changes are visible in diffManifests",
           "[dataset][w2][r7][EN-39-F03]" )
{
    const DatasetId datasetId = DatasetId::generate();
    const DatasetVersionId versionId = DatasetVersionId::generate();
    const DatasetManifest from = makeManifest( datasetId.toString(), versionId.toString(),
                                               QStringLiteral( "image" ) );
    const DatasetManifest to = makeManifest( datasetId.toString(), versionId.toString(),
                                             QStringLiteral( "label" ) );
    const auto diff = diffManifests( from, to );
    REQUIRE( diff.has_value() );
    REQUIRE( diff.value().sourceAssetsChanged );
    REQUIRE( !diff.value().isEmpty() );
}

// ---------------------------------------------------------------------------
// EN-39-F08: leakageReportsForSplit names its corrupt rows (loud-subset
// contract) instead of silently shrinking the split's audit evidence.
// ---------------------------------------------------------------------------

namespace
{
QString g_r7LastWarning;
void r7WarningHandler( QtMsgType type, const QMessageLogContext &, const QString &message )
{
    if ( type == QtWarningMsg )
        g_r7LastWarning = message;
}
} // namespace

TEST_CASE( "EN-39-F08: unreadable leakage report rows are named, not silent",
           "[dataset][w2][r7][EN-39-F08]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    // saveLeakageReport attaches to a STORED split manifest — create the
    // dataset/draft/manifest chain first.
    const DatasetId datasetId = DatasetId::generate();
    const DatasetVersionId versionId = DatasetVersionId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "r7" ) ).has_value() );
    REQUIRE( store.createDraftVersion(
                 makeManifest( datasetId.toString(), versionId.toString(),
                               QStringLiteral( "image" ) ),
                 QStringLiteral( "initial" ) )
                 .has_value() );
    SplitManifest splitManifest = makeFoldManifest();
    splitManifest.setDatasetVersionId( versionId.toString() );
    REQUIRE( store.saveSplitManifest( splitManifest ).has_value() );
    const QString splitId = splitManifest.manifestId();

    LeakageReport good;
    good.setDatasetVersionId( versionId.toString() );
    good.setSplitManifestId( splitId );
    good.setAuditedChecks( QStringList{ QStringLiteral( "exact_duplicate" ) } );
    good.setSampleCount( 1 );
    REQUIRE( store.saveLeakageReport( good ).has_value() );

    // Corrupt the stored row out-of-band (multi-connection sqlite, same as
    // a crashed writer would have left behind).
    sqlite3 *raw = nullptr;
    REQUIRE( sqlite3_open( dir.filePath( QStringLiteral( "datasets.db" ) )
                             .toUtf8().constData(),
                           &raw ) == SQLITE_OK );
    REQUIRE( sqlite3_exec( raw,
                           QStringLiteral(
                               "UPDATE leakage_reports SET json='{ torn' WHERE"
                               " split_manifest_id='%1'" )
                             .arg( splitId )
                             .toUtf8()
                             .constData(),
                           nullptr, nullptr, nullptr ) == SQLITE_OK );
    sqlite3_close( raw );

    QtMessageHandler previous = qInstallMessageHandler( r7WarningHandler );
    const QVector<LeakageReport> reports = store.leakageReportsForSplit( splitId );
    qInstallMessageHandler( previous );

    // The corrupt row is skipped BUT named; the caller is not left
    // wondering why the evidence list shrank.
    REQUIRE( reports.isEmpty() );
    REQUIRE( g_r7LastWarning.contains( QStringLiteral( "dataset.leakage_report_corrupt_skipped" ) ) );
}
