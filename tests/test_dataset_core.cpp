// test_dataset_core.cpp — Foundation 5.0 dataset core tests (ADR 0134):
// strong ids, vocabulary round-trips, manifest canonical serialization,
// fingerprint stability + self-verification, version lifecycle (draft →
// stage → commit → deprecate), immutability after commit, diff, store
// forward-compat guard, lineage edges, and corruption handling.
#include <catch2/catch_test_macros.hpp>

#include "dataset/annotation.h"
#include "dataset/dataset_fingerprint.h"
#include "dataset/dataset_ids.h"
#include "dataset/dataset_manifest.h"
#include "dataset/dataset_store.h"
#include "dataset/dataset_types.h"
#include "dataset/dataset_version.h"
#include "dataset/sample.h"
#include "dataset/wkt.h"

#include "data/query_cursor.h"

#include <QJsonArray>
#include <string>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <QFile>

#include <sqlite3.h>

#include <type_traits>
#include <thread>
#include <atomic>

using namespace sicnu::dataset;

namespace
{

template <typename T>
std::string diagInfo( const T &r )
{
    if constexpr ( requires { r.diagnostics(); } )
    {
        std::string s;
        for ( const auto &d : r.diagnostics() )
            s += d.code.toStdString() + ": " + d.message.toStdString() + " | ";
        return s.empty() ? std::string( "(no diagnostics)" ) : s;
    }
    else
    {
        return {};
    }
}

DatasetManifest makeManifest( const QString &datasetId, const QString &versionId,
                              const QString &entryRef = QStringLiteral( "11111111-2222-4333-8444-5555555555a1" ) )
{
    DatasetManifest manifest;
    manifest.setDatasetId( datasetId );
    manifest.setVersionId( versionId );
    manifest.setName( QStringLiteral( "Test Optical Dataset" ) );
    manifest.setCreatedAtUtc( QDateTime::fromString(
        QStringLiteral( "2026-09-07T00:00:00.000Z" ), Qt::ISODateWithMs ) );

    SourceAssetRef source;
    source.assetId = QStringLiteral( "0a0a0a0a-1111-4222-8333-444444444444" );
    source.revision = 3;
    source.role = QStringLiteral( "image" );
    manifest.sourceAssets().append( source );

    DatasetEntry entry;
    entry.kind = QStringLiteral( "asset" );
    entry.refId = entryRef;
    entry.role = QStringLiteral( "image" );
    manifest.entries().append( entry );

    manifest.schema().modality = QStringLiteral( "optical" );
    manifest.schema().crs = QStringLiteral( "EPSG:32650" );
    manifest.schema().resolutionX = 10.0;
    manifest.schema().resolutionY = 10.0;
    manifest.schema().resolutionUnit = QStringLiteral( "m" );
    manifest.spatialExtent().valid = true;
    manifest.spatialExtent().minimumX = 500000.0;
    manifest.spatialExtent().minimumY = 4000000.0;
    manifest.spatialExtent().maximumX = 510000.0;
    manifest.spatialExtent().maximumY = 4010000.0;
    return manifest;
}

/// RAII close for the raw sqlite handles used in direct DB surgery: a failing
/// REQUIRE mid-surgery must not leak the handle.
struct SqliteCloser
{
    SqliteCloser() = default;
    ~SqliteCloser() { if ( db ) sqlite3_close( db ); }
    SqliteCloser( const SqliteCloser & ) = delete;
    SqliteCloser &operator=( const SqliteCloser & ) = delete;
    sqlite3 *db = nullptr;
};

/// Runs one surgery statement, REQUIREing success and always releasing the
/// sqlite error-message buffer. A silently-failing surgery would otherwise
/// leave the database uncorrupted and the assertions below it meaningless.
void execSurgery( sqlite3 *db, const std::string &sql )
{
    char *error = nullptr;
    const int rc = sqlite3_exec( db, sql.c_str(), nullptr, nullptr, &error );
    const std::string message = error ? error : std::string();
    if ( error )
        sqlite3_free( error );
    INFO( "sqlite surgery failed: " << message );
    REQUIRE( rc == SQLITE_OK );
}

} // namespace

TEST_CASE( "dataset ids round-trip strictly", "[dataset][core]" )
{
    const DatasetId generated = DatasetId::generate();
    REQUIRE( !generated.isNull() );
    const auto parsed = DatasetId::fromString( generated.toString() );
    {
      INFO( diagInfo( parsed ) );
      REQUIRE( parsed.has_value() );
    }
    CHECK( *parsed == generated );

    // Malformed text is a parse failure, never a silent null id.
    CHECK( DatasetId::fromString( QStringLiteral( "not-a-uuid" ) ) == std::nullopt );
    CHECK( DatasetId::fromString( QString() ) == std::nullopt );

    // Case/brace differences normalize to one canonical identity.
    const auto braced =
        DatasetId::fromString( QStringLiteral( "{%1}" ).arg( generated.toString().toUpper() ) );
    REQUIRE( braced.has_value() );
    CHECK( *braced == generated );

    // Each id type is a distinct type: strong identity, no cross-assignment.
    static_assert( !std::is_same_v<DatasetId, DatasetVersionId> );
    const auto versionId = DatasetVersionId::generate();
    REQUIRE( versionId != DatasetVersionId{} );
}

TEST_CASE( "dataset vocabularies round-trip", "[dataset][core]" )
{
    CHECK( sampleKindFromString( sampleKindToString( SampleKind::Patch ) ) == SampleKind::Patch );
    CHECK( splitMethodFromString( splitMethodToString( SplitMethod::SpatialBlock ) ) ==
           SplitMethod::SpatialBlock );
    CHECK( leakageKindFromString( leakageKindToString( LeakageKind::PrePostPairLeakage ) ) ==
           LeakageKind::PrePostPairLeakage );
    // Unknown vocabulary is a parse failure, not a default.
    CHECK( sampleKindFromString( QStringLiteral( "voxel" ) ) == std::nullopt );
    CHECK( datasetVersionStatusFromString( QStringLiteral( "frozen" ) ) == std::nullopt );
}

TEST_CASE( "manifest serializes canonically and validates strictly", "[dataset][manifest]" )
{
    const DatasetId datasetId = DatasetId::generate();
    const DatasetVersionId versionId = DatasetVersionId::generate();
    DatasetManifest manifest = makeManifest( datasetId.toString(), versionId.toString() );

    const QJsonObject json = manifest.toJson();
    CHECK( json.value( QStringLiteral( "schema_version" ) ).toInteger() ==
           kDatasetManifestSerializationVersion );

    const auto parsed = DatasetManifest::fromJson( json );
    INFO( diagInfo( parsed ) );
    {
      INFO( diagInfo( parsed ) );
      REQUIRE( parsed.has_value() );
    }
    CHECK( parsed.value() == manifest );

    // Foreign schema version is rejected loudly, not coerced.
    QJsonObject foreign = json;
    foreign.insert( QStringLiteral( "schema_version" ), 999 );
    const auto rejected = DatasetManifest::fromJson( foreign );
    CHECK( !rejected.has_value() );
    CHECK( rejected.diagnostics().first().code == QStringLiteral( "dataset.manifest_version" ) );

    // Missing identity fails validation.
    QJsonObject anonymous = json;
    anonymous.remove( QStringLiteral( "dataset_id" ) );
    CHECK( !DatasetManifest::fromJson( anonymous ).has_value() );

    // Unknown fields are tolerated (forward compatibility within a version).
    QJsonObject extended = json;
    extended.insert( QStringLiteral( "future_field" ), QStringLiteral( "ignored" ) );
    const auto tolerant = DatasetManifest::fromJson( extended );
    REQUIRE( tolerant.has_value() );
    CHECK( tolerant.value() == manifest );
}

TEST_CASE( "fingerprint is canonical-content identity", "[dataset][fingerprint]" )
{
    const DatasetId datasetId = DatasetId::generate();
    const DatasetVersionId versionId = DatasetVersionId::generate();
    DatasetManifest manifest = makeManifest( datasetId.toString(), versionId.toString() );
    const QJsonObject json = manifest.toJson();

    const DatasetFingerprint fingerprint = makeDatasetFingerprint( json );
    REQUIRE( fingerprint.isValid() );
    CHECK( fingerprint.toHex().size() == 64 );

    // Same content → same fingerprint, regardless of key insertion order.
    QJsonObject reordered = json;
    const QStringList keys = json.keys();
    QJsonObject rebuilt;
    for ( auto it = keys.rbegin(); it != keys.rend(); ++it )
        rebuilt.insert( *it, json.value( *it ) );
    reordered = rebuilt;
    CHECK( makeDatasetFingerprint( reordered ).toHex() == fingerprint.toHex() );

    // Any content change → different fingerprint.
    QJsonObject changed = json;
    changed.insert( QStringLiteral( "name" ), QStringLiteral( "Renamed" ) );
    CHECK( makeDatasetFingerprint( changed ).toHex() != fingerprint.toHex() );

    // The recorded fingerprint field does not perturb the hash and can be
    // self-verified.
    QJsonObject stamped = json;
    stamped.insert( QStringLiteral( "fingerprint" ), fingerprint.toHex() );
    CHECK( makeDatasetFingerprint( stamped ).toHex() == fingerprint.toHex() );
    CHECK( manifestFingerprintMatches( stamped ) );
    CHECK( !manifestFingerprintMatches( json ) );
}

TEST_CASE( "version lifecycle: draft → stage → commit is atomic and immutable",
           "[dataset][store][version]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );
    REQUIRE( store.schemaVersion() == QLatin1String( kDatasetStoreSchemaVersion ) );

    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "landcover" ) ).has_value() );

    // Duplicate dataset creation is a conflict, not a silent reuse.
    const auto conflict = store.createDataset( datasetId, QStringLiteral( "again" ) );
    CHECK( !conflict.has_value() );
    CHECK( conflict.diagnostics().first().code == QStringLiteral( "dataset.conflict" ) );

    const DatasetVersionId versionId = DatasetVersionId::generate();
    const auto draft = store.createDraftVersion(
        makeManifest( datasetId.toString(), versionId.toString() ),
        QStringLiteral( "initial import" ) );
    REQUIRE( draft.has_value() );
    CHECK( draft.value().status() == DatasetVersionStatus::Draft );
    CHECK( draft.value().isMutable() );

    // Committing an unstaged-but-draft version is legal only after the
    // manifest parses; our draft manifest is valid, but the CONTRACT under
    // test here is stage→commit.
    const auto staged = store.stageVersion( versionId );
    {
      INFO( diagInfo( staged ) );
      REQUIRE( staged.has_value() );
    }

    const auto committed = store.commitVersion( versionId );
    REQUIRE( committed.has_value() );
    CHECK( committed.value().status() == DatasetVersionStatus::Committed );
    CHECK( !committed.value().fingerprint().isEmpty() );
    CHECK( committed.value().manifestJson().contains( QStringLiteral( "fingerprint" ) ) );

    // Committed manifest self-verifies against its own fingerprint.
    const QJsonObject committedJson =
        QJsonDocument::fromJson( committed.value().manifestJson().toUtf8() ).object();
    REQUIRE( manifestFingerprintMatches( committedJson ) );

    // Immutability: staging and committing a committed version both fail.
    const auto restage = store.stageVersion( versionId );
    CHECK( !restage.has_value() );
    CHECK( restage.diagnostics().first().code == QStringLiteral( "dataset.not_draft" ) );
    const auto recommit = store.commitVersion( versionId );
    CHECK( !recommit.has_value() );

    // Latest committed lookup + version list.
    const auto latest = store.latestCommittedVersion( datasetId );
    REQUIRE( latest.has_value() );
    CHECK( latest->versionId() == committed.value().versionId() );
    CHECK( store.versionsOfDataset( datasetId ).size() == 1 );

    // Deprecation marks, never deletes.
    const auto deprecated = store.deprecateVersion( versionId );
    REQUIRE( deprecated.has_value() );
    CHECK( deprecated.value().status() == DatasetVersionStatus::Deprecated );
    const auto stillThere = store.versionById( versionId );
    REQUIRE( stillThere.has_value() );

    // Drafts are not deprecable.
    const auto draft2 = DatasetVersionId::generate();
    REQUIRE( store
                 .createDraftVersion(
                     makeManifest( datasetId.toString(), draft2.toString() ) )
                 .has_value() );
    const auto refuse = store.deprecateVersion( draft2 );
    CHECK( !refuse.has_value() );
    CHECK( refuse.diagnostics().first().code == QStringLiteral( "dataset.not_committed" ) );
}

TEST_CASE( "committed versions are immutable but child drafts carry lineage",
           "[dataset][store][version]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "pairs" ) ).has_value() );

    const auto v1Id = DatasetVersionId::generate();
    REQUIRE( store.createDraftVersion( makeManifest( datasetId.toString(), v1Id.toString() ) ).has_value() );
    {
      const auto stageRes1 = store.stageVersion( v1Id );
      INFO( diagInfo( stageRes1 ) );
      REQUIRE( stageRes1.has_value() );
    }
    REQUIRE( store.commitVersion( v1Id ).has_value() );

    // Edit = new draft child version with parent link (never in-place).
    DatasetManifest v2 = makeManifest( datasetId.toString(), DatasetVersionId::generate().toString() );
    v2.setParentVersionId( v1Id.toString() );
    v2.entries().first().refId = QStringLiteral( "11111111-2222-4333-8444-5555555555b1" );
    const auto v2Draft = store.createDraftVersion( v2, QStringLiteral( "relabel ROI 7" ) );
    REQUIRE( v2Draft.has_value() );
    CHECK( v2Draft.value().parentVersionId() == v1Id.toString() );

    // Diff v1 → v2 shows the changed entry, not a wholesale rewrite.
    const auto v1Manifest =
        DatasetManifest::fromJson(
            QJsonDocument::fromJson( store.versionById( v1Id )->manifestJson().toUtf8() ).object() );
    REQUIRE( v1Manifest.has_value() );
    const auto diff = diffManifests( v1Manifest.value(), v2 );
    REQUIRE( diff.has_value() );
    CHECK( diff.value().addedEntries.size() == 1 );
    CHECK( diff.value().removedEntries.size() == 1 );
    CHECK( !diff.value().isEmpty() );

    // Cross-dataset diffs are refused.
    DatasetManifest other = makeManifest( DatasetId::generate().toString(),
                                          DatasetVersionId::generate().toString() );
    const auto mismatch = diffManifests( v1Manifest.value(), other );
    CHECK( !mismatch.has_value() );
    CHECK( mismatch.diagnostics().first().code == QStringLiteral( "dataset.diff_dataset_mismatch" ) );

    // Deleting a dataset with committed versions is refused; deprecate instead.
    const auto refused = store.deleteDataset( datasetId );
    CHECK( !refused.has_value() );
    CHECK( refused.diagnostics().first().code == QStringLiteral( "dataset.delete_refused" ) );

    // Issue #774: Draft-only dataset can be deleted and commits its transaction.
    const auto draftDatasetId = DatasetId::generate();
    REQUIRE( store.createDataset( draftDatasetId, QStringLiteral( "draft_only" ) ).has_value() );
    const auto draftVersion = store.createDraftVersion(
        makeManifest( draftDatasetId.toString(), DatasetVersionId::generate().toString() ) );
    REQUIRE( draftVersion.has_value() );
    const auto deleted = store.deleteDataset( draftDatasetId );
    REQUIRE( deleted.has_value() );
    // Subsequent operations must succeed without SQLite transaction lock errors
    const auto nextDatasetId = DatasetId::generate();
    REQUIRE( store.createDataset( nextDatasetId, QStringLiteral( "after_delete" ) ).has_value() );
    CHECK( store.datasetById( draftDatasetId ) == std::nullopt );
}

TEST_CASE( "deleteDataset commits its transaction; the store stays writable",
           "[dataset][store][delete]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    // Draft-only dataset: the deletable case.
    const DatasetId draftId = DatasetId::generate();
    REQUIRE( store.createDataset( draftId, QStringLiteral( "temp" ) ).has_value() );
    REQUIRE( store
                 .createDraftVersion(
                     makeManifest( draftId.toString(), DatasetVersionId::generate().toString() ) )
                 .has_value() );

    REQUIRE( store.deleteDataset( draftId ).has_value() );

    // #774 regression: the deletion must have COMMITTED. With the write
    // transaction left open (the baseline leaked the SQLite write lock),
    // the next store write failed to BEGIN its own transaction.
    const DatasetId nextId = DatasetId::generate();
    const auto next = store.createDataset( nextId, QStringLiteral( "after-delete" ) );
    REQUIRE( next.has_value() );

    // The deleted dataset is really gone.
    CHECK( store.versionsOfDataset( draftId ).isEmpty() );
}

TEST_CASE( "store refuses writes on a newer schema (forward tolerance)",
           "[dataset][store][migration]" )
{
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "future.db" ) );
    {
        DatasetStore store;
        REQUIRE( store.open( dbPath ) );
    }
    // Simulate a future schema stamp directly.
    {
        SqliteCloser raw;
        REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw.db,
                                  SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK );
        execSurgery( raw.db,
                     "INSERT OR REPLACE INTO ds_meta(key,value) VALUES('schema_version','999')" );
    }
    DatasetStore store;
    REQUIRE( store.open( dbPath ) );
    CHECK( store.isReadOnly() );
    const auto refused = store.createDataset( DatasetId::generate(), QStringLiteral( "x" ) );
    CHECK( !refused.has_value() );
    CHECK( refused.diagnostics().first().code == QStringLiteral( "dataset.store_read_only" ) );
}

TEST_CASE( "concurrent createDataset/createDraftVersion races map to conflict, never write-failure",
           "[dataset][store][concurrency]" )
{
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "race.db" ) );

    DatasetStore storeA;
    REQUIRE( storeA.open( dbPath ) );
    DatasetStore storeB;
    REQUIRE( storeB.open( dbPath ) );

    // Two connections, one file. Each round both stores pass the duplicate
    // pre-check SELECT before either INSERT commits, so the losing INSERT
    // surfaces as a PK constraint violation. The store must translate that
    // into the SAME dataset.conflict diagnostic the sequential loser gets —
    // an opaque store_write_failed here misleads callers into retry/report
    // logic meant for real IO errors (risk A6).
    constexpr int kRounds = 40;
    int wrongCodes = 0;
    int conflicts = 0;
    for ( int round = 0; round < kRounds; ++round )
    {
        const DatasetId shared = DatasetId::generate();
        std::atomic<int> arrived{ 0 };
        std::atomic<bool> aOk{ false };
        std::atomic<bool> bOk{ false };
        QString aCode( QStringLiteral( "none" ) );
        QString bCode( QStringLiteral( "none" ) );

        auto racer = []( DatasetStore *store, const DatasetId &id, std::atomic<int> &gate,
                         std::atomic<bool> *ok, QString *code )
        {
            ++gate;
            while ( gate.load() < 2 )
                std::this_thread::yield();
            const auto result = store->createDataset( id, QStringLiteral( "racer" ) );
            *ok = result.has_value();
            if ( !result.has_value() )
                *code = result.diagnostics().first().code;
        };

        std::thread ta( racer, &storeA, shared, std::ref( arrived ), &aOk, &aCode );
        std::thread tb( racer, &storeB, shared, std::ref( arrived ), &bOk, &bCode );
        ta.join();
        tb.join();

        // Exactly one insert may win.
        REQUIRE( aOk.load() != bOk.load() );
        const QString &loserCode = aOk.load() ? bCode : aCode;
        if ( loserCode == QLatin1String( "dataset.conflict" ) )
            ++conflicts;
        else
            ++wrongCodes;
    }
    CHECK( wrongCodes == 0 );
    CHECK( conflicts == kRounds );

    // Same contract on the version lane: concurrent drafts with one version
    // id across two connections.
    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( storeA.createDataset( datasetId, QStringLiteral( "drafts" ) ).has_value() );
    int versionConflicts = 0;
    int versionWrong = 0;
    for ( int round = 0; round < kRounds; ++round )
    {
        const DatasetVersionId shared = DatasetVersionId::generate();
        std::atomic<int> arrived{ 0 };
        std::atomic<bool> aOk{ false };
        std::atomic<bool> bOk{ false };
        QString aCode( QStringLiteral( "none" ) );
        QString bCode( QStringLiteral( "none" ) );

        auto racer = [&shared, &datasetId]( DatasetStore *store, std::atomic<int> &gate,
                                            std::atomic<bool> *ok, QString *code )
        {
            ++gate;
            while ( gate.load() < 2 )
                std::this_thread::yield();
            const auto result = store->createDraftVersion(
                makeManifest( datasetId.toString(), shared.toString() ),
                QStringLiteral( "racer" ) );
            *ok = result.has_value();
            if ( !result.has_value() )
                *code = result.diagnostics().first().code;
        };

        std::thread ta( racer, &storeA, std::ref( arrived ), &aOk, &aCode );
        std::thread tb( racer, &storeB, std::ref( arrived ), &bOk, &bCode );
        ta.join();
        tb.join();

        REQUIRE( aOk.load() != bOk.load() );
        const QString &loserCode = aOk.load() ? bCode : aCode;
        if ( loserCode == QLatin1String( "dataset.conflict" ) )
            ++versionConflicts;
        else
            ++versionWrong;
    }
    CHECK( versionWrong == 0 );
    CHECK( versionConflicts == kRounds );
}

TEST_CASE( "lineage edges are queryable in both directions", "[dataset][store][lineage]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    const QString datasetId = DatasetId::generate().toString();
    const QString versionId = DatasetVersionId::generate().toString();
    REQUIRE( store.addLineageEdge( QStringLiteral( "asset" ),
                                   QStringLiteral( "asset-1" ),
                                   QStringLiteral( "derived_from" ),
                                   QStringLiteral( "dataset_version" ), versionId )
                 .has_value() );
    REQUIRE( store.addLineageEdge( QStringLiteral( "dataset_version" ), versionId,
                                   QStringLiteral( "snapshot_of" ),
                                   QStringLiteral( "dataset" ), datasetId )
                 .has_value() );

    CHECK( store.outgoingEdges( QStringLiteral( "asset" ), QStringLiteral( "asset-1" ) ).size() == 1 );
    CHECK( store.incomingEdges( QStringLiteral( "dataset" ), datasetId ).size() == 1 );
    CHECK( store.incomingEdges( QStringLiteral( "dataset_version" ), versionId ).size() == 1 );
    CHECK( store.lineageEdgeCount() == 2 );

    // Duplicate edges are idempotent.
    REQUIRE( store.addLineageEdge( QStringLiteral( "asset" ),
                                   QStringLiteral( "asset-1" ),
                                   QStringLiteral( "derived_from" ),
                                   QStringLiteral( "dataset_version" ), versionId )
                 .has_value() );
    CHECK( store.lineageEdgeCount() == 2 );

    // Empty endpoints are rejected.
    const auto invalid =
        store.addLineageEdge( QString(), QStringLiteral( "x" ), QStringLiteral( "e" ),
                              QStringLiteral( "dataset" ), datasetId );
    CHECK( !invalid.has_value() );
}

TEST_CASE( "interrupted staging is reported by staleStagedDrafts", "[dataset][store][recovery]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "crashy" ) ).has_value() );

    const auto stagedId = DatasetVersionId::generate();
    REQUIRE( store.createDraftVersion( makeManifest( datasetId.toString(), stagedId.toString() ) ).has_value() );
    {
      const auto stageRes2 = store.stageVersion( stagedId );
      INFO( diagInfo( stageRes2 ) );
      REQUIRE( stageRes2.has_value() );
    }

    const auto draftId = DatasetVersionId::generate();
    REQUIRE( store.createDraftVersion( makeManifest( datasetId.toString(), draftId.toString() ) ).has_value() );

    const auto stale = store.staleStagedDrafts();
    REQUIRE( stale.size() == 1 );
    CHECK( stale.first().versionId() == stagedId.toString() );
    CHECK( stale.first().status() == DatasetVersionStatus::Draft );
}

TEST_CASE( "corrupt rows surface as absent/typed failures, never fake data",
           "[dataset][store][corruption]" )
{
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "corrupt.db" ) );
    QString versionId;
    QString datasetId;
    {
        DatasetStore store;
        REQUIRE( store.open( dbPath ) );
        const DatasetId id = DatasetId::generate();
        REQUIRE( store.createDataset( id, QStringLiteral( "corrupt" ) ).has_value() );
        datasetId = id.toString();
        const auto draft = store.createDraftVersion(
            makeManifest( datasetId, DatasetVersionId::generate().toString() ) );
        REQUIRE( draft.has_value() );
        versionId = draft.value().versionId();
    }
    // Direct DB surgery: corrupt the status vocabulary of one version row.
    {
        SqliteCloser raw;
        REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw.db,
                                  SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK );
        const std::string corruptSql =
            "UPDATE dataset_versions SET status='bogus' WHERE id='" +
            versionId.toStdString() + "'";
        execSurgery( raw.db, corruptSql );
    }
    DatasetStore store;
    REQUIRE( store.open( dbPath ) );
    // A corrupt version is NOT rewritten into a fake draft: it surfaces as
    // absent for lookups, missing from listings.
    const auto looked = store.versionById(
        DatasetVersionId::fromString( versionId ).value_or( DatasetVersionId{} ) );
    CHECK( !looked.has_value() );
    CHECK( store.versionCount() == 1 ); // the row is still there (honest count)
    // The listing skips the unreadable row instead of fabricating a draft.
    CHECK( store.versionsOfDataset(
               DatasetId::fromString( datasetId ).value_or( DatasetId{} ) )
               .isEmpty() );
}

TEST_CASE( "paged dataset listing never exceeds the page budget", "[dataset][store][catalog]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    constexpr int kCount = 25;
    for ( int i = kCount; i >= 1; --i )
    {
        INFO( i );
        const auto created = store.createDataset(
            DatasetId::generate(), QStringLiteral( "ds-%1" ).arg( i, 3, 10, QLatin1Char( '0' ) ) );
        REQUIRE( created.has_value() );
    }
    CHECK( store.datasetCount() == kCount );

    qint64 seen = 0;
    qint64 offset = 0;
    while ( true )
    {
        const auto page = store.listDatasets( offset, 10 );
        REQUIRE( page.has_value() );
        CHECK( page.value().first == kCount );
        CHECK( page.value().second.size() <= 10 );
        seen += page.value().second.size();
        if ( page.value().second.isEmpty() )
            break;
        offset += page.value().second.size();
        if ( offset > kCount * 2 )
            FAIL( "pagination did not terminate" );
    }
    CHECK( seen == kCount );
    // Ordered by name: first page starts at ds-001.
    const auto first = store.listDatasets( 0, 1 );
    REQUIRE( first.has_value() );
    CHECK( first.value().second.first().value( QStringLiteral( "name" ) ).toString() ==
           QStringLiteral( "ds-001" ) );
}


TEST_CASE( "version tags pin committed content without touching fingerprints",
           "[dataset][store][tag]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "landcover" ) ).has_value() );

    const DatasetVersionId v1 = DatasetVersionId::generate();
    REQUIRE( store
                 .createDraftVersion(
                     makeManifest( datasetId.toString(), v1.toString() ),
                     QStringLiteral( "initial import" ) )
                 .has_value() );
    {
      const auto stageRes3 = store.stageVersion( v1 );
      INFO( diagInfo( stageRes3 ) );
      REQUIRE( stageRes3.has_value() );
    }
    const auto committedV1 = store.commitVersion( v1 );
    REQUIRE( committedV1.has_value() );
    const QString fingerprintV1 = committedV1->fingerprint();
    const QString manifestV1 = committedV1->manifestJson();

    // A tag must resolve to pinned content: drafts are refused.
    const DatasetVersionId draft = DatasetVersionId::generate();
    REQUIRE( store
                 .createDraftVersion(
                     makeManifest( datasetId.toString(), draft.toString() ) )
                 .has_value() );
    const auto draftTag = store.addVersionTag( datasetId, QStringLiteral( "wip" ), draft );
    CHECK( !draftTag.has_value() );
    CHECK( draftTag.diagnostics().first().code == QStringLiteral( "dataset.not_committed" ) );

    // A version of ANOTHER dataset is not taggable through this dataset.
    const DatasetId otherDataset = DatasetId::generate();
    REQUIRE( store.createDataset( otherDataset, QStringLiteral( "other" ) ).has_value() );
    const auto crossTag = store.addVersionTag( otherDataset, QStringLiteral( "stolen" ), v1 );
    CHECK( !crossTag.has_value() );
    CHECK( crossTag.diagnostics().first().code == QStringLiteral( "dataset.not_found" ) );

    // Malformed names are refused before any store write.
    const auto emptyTag = store.addVersionTag( datasetId, QString(), v1 );
    CHECK( !emptyTag.has_value() );
    CHECK( emptyTag.diagnostics().first().code == QStringLiteral( "dataset.tag_invalid" ) );
    const auto paddedTag = store.addVersionTag( datasetId, QStringLiteral( " padded " ), v1 );
    CHECK( !paddedTag.has_value() );
    const auto controlTag =
        store.addVersionTag( datasetId, QStringLiteral( "bad\nname" ), v1 );
    CHECK( !controlTag.has_value() );
    const auto longTag = store.addVersionTag( datasetId, QString( 129, QLatin1Char( 'x' ) ), v1 );
    CHECK( !longTag.has_value() );

    // Pin + resolve.
    REQUIRE( store.addVersionTag( datasetId, QStringLiteral( "baseline" ), v1 ).has_value() );
    const auto resolved = store.versionByTag( datasetId, QStringLiteral( "baseline" ) );
    REQUIRE( resolved.has_value() );
    CHECK( resolved->toString() == v1.toString() );

    // Tags are immutable pointers: re-pinning the name conflicts even when it
    // would point at the same version.
    const auto repin = store.addVersionTag( datasetId, QStringLiteral( "baseline" ), v1 );
    CHECK( !repin.has_value() );
    CHECK( repin.diagnostics().first().code == QStringLiteral( "dataset.tag_conflict" ) );

    // Tag writes never mutate the pinned version (12.0 contract: tags live in
    // the store, not in the fingerprinted manifest).
    const auto afterTag = store.versionById( v1 );
    REQUIRE( afterTag.has_value() );
    CHECK( afterTag->fingerprint() == fingerprintV1 );
    CHECK( afterTag->manifestJson() == manifestV1 );

    // Listing is tag-ascending and complete.
    const DatasetVersionId v2 = DatasetVersionId::generate();
    DatasetManifest v2Manifest = makeManifest( datasetId.toString(), v2.toString() );
    v2Manifest.setParentVersionId( v1.toString() );
    REQUIRE( store.createDraftVersion( v2Manifest ).has_value() );
    {
      const auto stageRes4 = store.stageVersion( v2 );
      INFO( diagInfo( stageRes4 ) );
      REQUIRE( stageRes4.has_value() );
    }
    REQUIRE( store.commitVersion( v2 ).has_value() );
    REQUIRE( store.addVersionTag( datasetId, QStringLiteral( "release-1" ), v2 ).has_value() );
    const auto tags = store.versionTags( datasetId );
    REQUIRE( tags.size() == 2 );
    CHECK( tags.at( 0 ).tag == QStringLiteral( "baseline" ) );
    CHECK( tags.at( 1 ).tag == QStringLiteral( "release-1" ) );
    CHECK( tags.at( 1 ).versionId.toString() == v2.toString() );

    // Removal is explicit; removing a second time is dataset.not_found, and
    // the freed name becomes reusable.
    REQUIRE( store.removeVersionTag( datasetId, QStringLiteral( "baseline" ) ).has_value() );
    const auto removeAgain = store.removeVersionTag( datasetId, QStringLiteral( "baseline" ) );
    CHECK( !removeAgain.has_value() );
    CHECK( removeAgain.diagnostics().first().code == QStringLiteral( "dataset.not_found" ) );
    CHECK( store.versionByTag( datasetId, QStringLiteral( "baseline" ) ) == std::nullopt );
    REQUIRE( store.addVersionTag( datasetId, QStringLiteral( "baseline" ), v2 ).has_value() );

    // Unknown tags on known datasets resolve to nothing.
    CHECK( store.versionByTag( datasetId, QStringLiteral( "nope" ) ) == std::nullopt );
}

TEST_CASE( "fingerprint separates annotations from content across stores",
           "[dataset][fingerprint][tag]" )
{
    // The store note is an annotation: two stores committing the SAME
    // manifest under DIFFERENT notes must produce the same version
    // fingerprint. Any manifest content change must not.
    QTemporaryDir dirA;
    QTemporaryDir dirB;
    DatasetStore storeA;
    DatasetStore storeB;
    REQUIRE( storeA.open( dirA.filePath( QStringLiteral( "a.db" ) ) ) );
    REQUIRE( storeB.open( dirB.filePath( QStringLiteral( "b.db" ) ) ) );

    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( storeA.createDataset( datasetId, QStringLiteral( "landcover" ) ).has_value() );
    REQUIRE( storeB.createDataset( datasetId, QStringLiteral( "landcover" ) ).has_value() );

    const DatasetVersionId sharedVersion = DatasetVersionId::generate();
    REQUIRE( storeA
                 .createDraftVersion(
                     makeManifest( datasetId.toString(), sharedVersion.toString() ),
                     QStringLiteral( "import batch 1" ) )
                 .has_value() );
    REQUIRE( storeB
                 .createDraftVersion(
                     makeManifest( datasetId.toString(), sharedVersion.toString() ),
                     QStringLiteral( "import batch 1 (re-imported, annotated zh)" ) )
                 .has_value() );
    REQUIRE( storeA.stageVersion( sharedVersion ).has_value() );
    REQUIRE( storeB.stageVersion( sharedVersion ).has_value() );
    const auto committedA = storeA.commitVersion( sharedVersion );
    const auto committedB = storeB.commitVersion( sharedVersion );
    REQUIRE( committedA.has_value() );
    REQUIRE( committedB.has_value() );
    CHECK( committedA->fingerprint() == committedB->fingerprint() );

    // Tag churn in storeA leaves the pinned version byte-stable.
    REQUIRE( storeA.addVersionTag( datasetId, QStringLiteral( "baseline" ), sharedVersion ).has_value() );
    const auto afterTag = storeA.versionById( sharedVersion );
    REQUIRE( afterTag.has_value() );
    CHECK( afterTag->fingerprint() == committedA->fingerprint() );

    // Content change (entry role) → different fingerprint, and the diff
    // carries the semantic flag, not a wholesale rewrite.
    const DatasetVersionId changedVersion = DatasetVersionId::generate();
    DatasetManifest changed =
        makeManifest( datasetId.toString(), changedVersion.toString() );
    changed.setParentVersionId( sharedVersion.toString() );
    changed.entries().first().role = QStringLiteral( "label" );
    REQUIRE( storeA.createDraftVersion( changed ).has_value() );
    REQUIRE( storeA.stageVersion( changedVersion ).has_value() );
    const auto committedChanged = storeA.commitVersion( changedVersion );
    REQUIRE( committedChanged.has_value() );
    CHECK( committedChanged->fingerprint() != committedA->fingerprint() );

    const auto baseManifest = DatasetManifest::fromJson(
        QJsonDocument::fromJson( afterTag->manifestJson().toUtf8() ).object() );
    REQUIRE( baseManifest.has_value() );
    const auto diff = diffManifests( baseManifest.value(), changed );
    REQUIRE( diff.has_value() );
    CHECK( diff.value().changedEntries.size() == 1 );
    CHECK( !diff.value().schemaChanged );
    CHECK( !diff.value().metadataChanged );

    // A schema change surfaces as schemaChanged.
    const DatasetVersionId crsVersion = DatasetVersionId::generate();
    DatasetManifest crsChanged =
        makeManifest( datasetId.toString(), crsVersion.toString() );
    crsChanged.setParentVersionId( sharedVersion.toString() );
    crsChanged.schema().crs = QStringLiteral( "EPSG:4326" );
    const auto schemaDiff = diffManifests( baseManifest.value(), crsChanged );
    REQUIRE( schemaDiff.has_value() );
    CHECK( schemaDiff.value().schemaChanged );
}

TEST_CASE( "keyset sample cursor pages deep versions exactly once and fails "
           "typed on misuse",
           "[dataset][store][cursor]" )
{
    QTemporaryDir dir;
    DatasetStore store;
    REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );

    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "paged" ) ).has_value() );
    const DatasetVersionId versionId = DatasetVersionId::generate();
    DatasetManifest manifest;
    manifest.setDatasetId( datasetId.toString() );
    manifest.setVersionId( versionId.toString() );
    manifest.setName( QStringLiteral( "paged" ) );
    manifest.setCreatedAtUtc( QDateTime::fromString(
        QStringLiteral( "2026-09-20T00:00:00.000Z" ), Qt::ISODateWithMs ) );
    REQUIRE( store.createDraftVersion( manifest ).has_value() );

    constexpr int kSamples = 1250;
    QVector<SampleRecord> batch;
    batch.reserve( kSamples );
    for ( int i = 0; i < kSamples; ++i )
    {
        SampleRecord sample;
        sample.setSampleId( SampleId::generate().toString() );
        sample.setDatasetVersionId( versionId.toString() );
        sample.setKind( SampleKind::Point );
        PointSample point;
        point.x = i;
        point.y = 0;
        sample.payload() = point;
        batch.append( sample );
    }
    REQUIRE( store.addSamples( batch ).has_value() );

    // Full walk in pages of 500 → 500/500/250, every sample exactly once,
    // the same insertion order samplesPage reports.
    QVector<QString> viaCursor;
    QString cursor;
    while ( true )
    {
        const auto page = store.samplesPageCursor( versionId, cursor, 500 );
        REQUIRE( page.has_value() );
        CHECK( page->total == kSamples );
        for ( const SampleRecord &sample : page->samples )
            viaCursor.append( sample.sampleId() );
        if ( page->nextCursor.isEmpty() )
            break;
        cursor = page->nextCursor;
    }
    REQUIRE( viaCursor.size() == kSamples );
    CHECK( viaCursor.size() == QSet<QString>( viaCursor.cbegin(), viaCursor.cend() ).size() );
    QVector<QString> viaOffset;
    qint64 offset = 0;
    while ( true )
    {
        const auto page = store.samplesPage( versionId, offset, 500 );
        REQUIRE( page.has_value() );
        if ( page->second.isEmpty() )
            break;
        for ( const SampleRecord &sample : page->second )
            viaOffset.append( sample.sampleId() );
        offset += page->second.size();
    }
    CHECK( viaCursor == viaOffset );

    // A version-B cursor replayed against version A fails typed.
    const auto firstPage = store.samplesPageCursor( versionId, QString(), 500 );
    REQUIRE( firstPage.has_value() );
    const DatasetVersionId otherVersion = DatasetVersionId::generate();
    const auto mismatched =
        store.samplesPageCursor( otherVersion, firstPage->nextCursor, 500 );
    CHECK( !mismatched.has_value() );
    CHECK( mismatched.diagnostics().first().code ==
           QStringLiteral( "dataset.cursor_mismatch" ) );

    // Truncation is a typed refusal (which refusal depends on where the
    // base64 broke: version echo or keyset).
    const auto tampered = store.samplesPageCursor(
        versionId, firstPage->nextCursor.left( firstPage->nextCursor.size() / 2 ), 500 );
    CHECK( !tampered.has_value() );
    const QString truncatedCode = tampered.diagnostics().first().code;
    CHECK( ( truncatedCode == QStringLiteral( "data.cursor_invalid" ) ||
             truncatedCode == QStringLiteral( "dataset.cursor_mismatch" ) ) );

    // A well-formed cursor carrying a NON-NUMERIC keyset fails
    // data.cursor_invalid deterministically.
    const auto forged = store.samplesPageCursor(
        versionId, sicnu::data::QueryCursor::encode(
                       { versionId.toString(), QStringLiteral( "not-a-number" ),
                         QStringLiteral( "x" ) } ),
        500 );
    CHECK( !forged.has_value() );
    CHECK( forged.diagnostics().first().code == QStringLiteral( "data.cursor_invalid" ) );

    // Empty-cursor misuse: an unknown version pages to an empty, exhausted
    // result (total 0), never a fabricated cursor.
    const auto empty = store.samplesPageCursor( DatasetVersionId::generate(), QString(), 500 );
    REQUIRE( empty.has_value() );
    CHECK( empty->total == 0 );
    CHECK( empty->samples.isEmpty() );
    CHECK( empty->nextCursor.isEmpty() );
}

TEST_CASE( "a corrupted sample page fails the scans typed, never a short page",
           "[dataset][store][corruption]" )
{
    // #1448/#1457 (dataset side): a mid-scan SQLITE_CORRUPT used to fold into
    // loop exit and return a short page as success; the count block used to
    // fold its failure into total=0. Both must now surface as
    // dataset.store_query_failed.
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "corrupt-scan.db" ) );
    DatasetVersionId versionId;
    {
        DatasetStore store;
        REQUIRE( store.open( dbPath ) );
        const DatasetId datasetId = DatasetId::generate();
        REQUIRE( store.createDataset( datasetId, QStringLiteral( "corrupt" ) ).has_value() );
        versionId = DatasetVersionId::generate();
        DatasetManifest manifest = makeManifest( datasetId.toString(), versionId.toString() );
        REQUIRE( store.createDraftVersion( manifest ).has_value() );

        // Enough payload mass that the samples table spans many pages, so a
        // poisoned page deep in the file belongs to sample storage (page 1
        // and the small catalog tables stay intact — the open path and the
        // datasets listing must keep working).
        constexpr int kSamples = 1500;
        QVector<SampleRecord> batch;
        batch.reserve( kSamples );
        for ( int i = 0; i < kSamples; ++i )
        {
            SampleRecord sample;
            sample.setSampleId( SampleId::generate().toString() );
            sample.setDatasetVersionId( versionId.toString() );
            sample.setKind( SampleKind::Point );
            PointSample point;
            point.x = i;
            point.y = -i;
            sample.payload() = point;
            batch.append( sample );
        }
        REQUIRE( store.addSamples( batch ).has_value() );
        // Fold the WAL so the main file carries every row (poisoning the -wal
        // instead would be a different failure than the one under test).
        REQUIRE( store.checkpointForBackup() );
    }

    // Overwrite the headers of a BAND of deep pages (60%..90% into the file,
    // page-aligned) with an invalid page type. A single poisoned page is
    // layout-dependent (row-width jitter from id length and timestamps moves
    // b-tree pages between runs): the band guarantees every walk through
    // that region — table pages and PK index pages alike — meets an invalid
    // page and fails with SQLITE_CORRUPT instead of returning its earlier
    // rows as a finished walk. Page 1 and the early catalog tables stay
    // intact so open() and listDatasets keep working. The page size is READ
    // from the database (PRAGMA page_size) instead of assuming 4096 so the
    // offsets stay aligned on any SQLite build.
    qint64 pageSize = 4096;
    {
        sqlite3 *raw = nullptr;
        REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw,
                                  SQLITE_OPEN_READONLY, nullptr ) == SQLITE_OK );
        sqlite3_stmt *pragma = nullptr;
        if ( sqlite3_prepare_v2( raw, "PRAGMA page_size", -1, &pragma, nullptr ) == SQLITE_OK
             && sqlite3_step( pragma ) == SQLITE_ROW )
        {
            pageSize = sqlite3_column_int64( pragma, 0 );
        }
        if ( pragma )
            sqlite3_finalize( pragma );
        sqlite3_close( raw );
    }
    QFile dbFile( dbPath );
    REQUIRE( dbFile.open( QIODevice::ReadWrite ) );
    const qint64 size = dbFile.size();
    REQUIRE( size > 5 * pageSize );
    const qint64 firstPage = ( ( size * 3 / 5 ) / pageSize ) * pageSize;
    const qint64 lastPage = ( size * 9 / 10 ) / pageSize * pageSize;
    for ( qint64 offset = firstPage; offset < lastPage; offset += pageSize )
    {
        REQUIRE( dbFile.seek( offset ) );
        REQUIRE( dbFile.write( QByteArray( 8, '\xff' ) ) == 8 );
    }
    dbFile.close();

    DatasetStore store;
    REQUIRE( store.open( dbPath ) );
    const auto cursorPage = store.samplesPageCursor( versionId, QString(), 500 );
    REQUIRE_FALSE( cursorPage.has_value() );
    CHECK( cursorPage.diagnostics().first().code ==
           QStringLiteral( "dataset.store_query_failed" ) );

    const auto offsetPage = store.samplesPage( versionId, 0, 500 );
    REQUIRE_FALSE( offsetPage.has_value() );
    CHECK( offsetPage.diagnostics().first().code ==
           QStringLiteral( "dataset.store_query_failed" ) );

    // The datasets catalog itself is intact: its listing (count + scan, both
    // now typed) still answers.
    const auto listing = store.listDatasets( 0, 50 );
    REQUIRE( listing.has_value() );
    CHECK( listing->first >= 1 );
}

TEST_CASE( "QA reports persist as append-only audit evidence",
           "[dataset][store][qa]" )
{
    QTemporaryDir dir;
    const QString dbPath = dir.filePath( QStringLiteral( "qa.db" ) );
    DatasetStore store;
    REQUIRE( store.open( dbPath ) );

    const DatasetId datasetId = DatasetId::generate();
    REQUIRE( store.createDataset( datasetId, QStringLiteral( "audited" ) ).has_value() );
    const DatasetVersionId versionId = DatasetVersionId::generate();
    REQUIRE( store.createDraftVersion(
                 makeManifest( datasetId.toString(), versionId.toString() ) )
                 .has_value() );

    auto makeReport = [ & ]( const QString &categoryName, AuditVerdict verdict )
    {
        DatasetQaReport report;
        report.setDatasetVersionId( versionId.toString() );
        DatasetQaCategory category;
        category.name = categoryName;
        category.verdict = verdict;
        category.summary = QStringLiteral( "evidence-backed %1" ).arg( categoryName );
        report.categories().append( category );
        return report;
    };

    // Malformed appends are typed refusals.
    DatasetQaReport anonymous;
    anonymous.setDatasetVersionId( QString() );
    CHECK( !store.saveQaReport( anonymous ).has_value() );
    DatasetQaReport orphan;
    orphan.setDatasetVersionId( DatasetVersionId::generate().toString() );
    const auto orphanSaved = store.saveQaReport( orphan );
    CHECK( !orphanSaved.has_value() );
    CHECK( orphanSaved.diagnostics().first().code == QStringLiteral( "dataset.not_found" ) );

    // Two reports append in order; the history is newest-first.
    REQUIRE( store.saveQaReport(
                 makeReport( QStringLiteral( "composition" ), AuditVerdict::Pass ) )
                 .has_value() );
    REQUIRE( store.saveQaReport( makeReport( QStringLiteral( "labels" ), AuditVerdict::Warn ) )
                 .has_value() );

    const auto history = store.qaReportsForVersion( versionId );
    REQUIRE( history.has_value() );
    REQUIRE( history->size() == 2 );
    CHECK( history->at( 0 ).id > history->at( 1 ).id );
    CHECK( history->at( 0 ).overallVerdict == QStringLiteral( "warn" ) );
    CHECK( history->at( 1 ).overallVerdict == QStringLiteral( "pass" ) );
    // Typed round-trip: category verdicts and summaries survive the store.
    REQUIRE( history->at( 1 ).report.categories().size() == 1 );
    CHECK( history->at( 1 ).report.categories().at( 0 ).name ==
           QStringLiteral( "composition" ) );
    CHECK( history->at( 1 ).report.categories().at( 0 ).verdict == AuditVerdict::Pass );
    const auto latest = store.latestQaReport( versionId );
    REQUIRE( latest.has_value() );          // store read succeeded
    REQUIRE( latest->has_value() );          // and the version was audited
    CHECK( latest.value()->id == history->at( 0 ).id );
    CHECK( latest.value()->report.categories().at( 0 ).verdict == AuditVerdict::Warn );

    // An unaudited version has no history (typed read, inner nullopt).
    const auto neverAudited = store.latestQaReport( DatasetVersionId::generate() );
    REQUIRE( neverAudited.has_value() );
    CHECK( neverAudited->has_value() == false );

    // Direct DB surgery: a corrupted evidence row poisons the typed history
    // read (fail-closed) while the row stays on disk for inspection.
    {
        store.close();
        SqliteCloser raw;
        REQUIRE( sqlite3_open_v2( dbPath.toUtf8().constData(), &raw.db,
                                  SQLITE_OPEN_READWRITE, nullptr ) == SQLITE_OK );
        execSurgery( raw.db,
                     "UPDATE qa_reports SET json='{\"schema_version\":99}'" );
        REQUIRE( store.open( dbPath ) );
    }
    const auto corrupted = store.qaReportsForVersion( versionId );
    CHECK( !corrupted.has_value() );
    CHECK( corrupted.diagnostics().first().code ==
           QStringLiteral( "dataset.corrupt_qa_report" ) );
}

TEST_CASE( "strict QA report JSON parsing rejects foreign schema and empty "
           "categories",
           "[dataset][qa]" )
{
    QJsonObject json;
    json.insert( QStringLiteral( "schema_version" ), 1 );
    json.insert( QStringLiteral( "dataset_version_id" ),
                 QStringLiteral( "11111111-1111-4111-8111-111111111111" ) );
    QJsonArray categories;
    QJsonObject category;
    category.insert( QStringLiteral( "name" ), QStringLiteral( "composition" ) );
    category.insert( QStringLiteral( "verdict" ), QStringLiteral( "pass" ) );
    categories.append( category );
    json.insert( QStringLiteral( "categories" ), categories );

    const auto parsed = DatasetQaReport::fromJson( json );
    {
      INFO( diagInfo( parsed ) );
      REQUIRE( parsed.has_value() );
    }
    CHECK( parsed->categories().at( 0 ).verdict == AuditVerdict::Pass );

    // Foreign schema version fails typed.
    QJsonObject foreign = json;
    foreign.insert( QStringLiteral( "schema_version" ), 99 );
    const auto refused = DatasetQaReport::fromJson( foreign );
    CHECK( !refused.has_value() );
    CHECK( refused.diagnostics().first().code == QStringLiteral( "dataset.qa_schema" ) );

    // Unknown verdict strings fail typed.
    QJsonObject badVerdict = json;
    QJsonArray badCategories;
    QJsonObject badCategory;
    badCategory.insert( QStringLiteral( "name" ), QStringLiteral( "labels" ) );
    badCategory.insert( QStringLiteral( "verdict" ), QStringLiteral( "mostly-fine" ) );
    badCategories.append( badCategory );
    badVerdict.insert( QStringLiteral( "categories" ), badCategories );
    const auto badParsed = DatasetQaReport::fromJson( badVerdict );
    CHECK( !badParsed.has_value() );
    CHECK( badParsed.diagnostics().first().code == QStringLiteral( "dataset.qa_invalid" ) );
}


TEST_CASE( "Multipolygon parsing selects the first exterior and reports every ring", "[functional]" )
{
  int rings = 0;
  const auto parsed = parseWktPolygon(
    "MULTIPOLYGON(((0 0, 4 0, 4 4, 0 0),(1 1, 2 1, 2 2, 1 1)),((10 10, 11 10, 11 11, 10 10)))", &rings );
  {
    INFO( diagInfo( parsed ) );
    REQUIRE( parsed.has_value() );
  }
  CHECK( rings == 3 );
  CHECK( parsed->ring.size() == 4 );
  CHECK( parsed->minX() == 0 );
  CHECK( parsed->maxX() == 4 );
  const auto polygon = parseWktPolygon( "POLYGON((0 0, 2 0, 2 2, 0 0))", &rings );
  REQUIRE( polygon.has_value() );
  CHECK( rings == 1 );
  CHECK_FALSE( parseWktPolygon( "MULTIPOLYGON(((broken)))" ).has_value() );
  const auto triangle = parseWktPolygon( "POLYGON((0 0, 2 0, 2 2))" );
  REQUIRE( triangle.has_value() );
  CHECK( triangle->ring.size() == 4 );
  CHECK( triangle->ring.first() == triangle->ring.last() );
}

TEST_CASE( "Multipolygon bounds cover every member exterior ring", "[dataset][wkt]" )
{
  const auto bounds = parseWktBounds(
    "MULTIPOLYGON(((0 0, 4 0, 4 4, 0 0),(1 1, 2 1, 2 2, 1 1)),((10 10, 11 10, 11 11, 10 10)))" );
  {
    INFO( diagInfo( bounds ) );
    REQUIRE( bounds.has_value() );
  }
  REQUIRE( bounds->size() == 4 );
  CHECK( bounds->at( 0 ) == 0.0 );
  CHECK( bounds->at( 1 ) == 0.0 );
  CHECK( bounds->at( 2 ) == 11.0 );
  CHECK( bounds->at( 3 ) == 11.0 );
}

TEST_CASE( "Polygon sample validation rejects an unreadable later member exterior", "[dataset][wkt]" )
{
  SampleRecord sample;
  sample.setSampleId( QStringLiteral( "sample-1" ) );
  sample.setDatasetVersionId( QStringLiteral( "version-1" ) );
  sample.setKind( SampleKind::Polygon );

  PolygonSample polygon;
  polygon.wkt = QStringLiteral(
    "MULTIPOLYGON(((0 0, 4 0, 4 4, 0 0)),((10 10, broken 10, 11 11, 10 10)))" );
  sample.payload() = polygon;

  const auto validated = validateSample( sample );
  REQUIRE_FALSE( validated.has_value() );
  CHECK( validated.diagnostics().first().code == QStringLiteral( "dataset.sample_invalid" ) );

  polygon.wkt = QStringLiteral(
    "MULTIPOLYGON(((0 0, 4 0, 4 4, 0 0)),((10 10, 11 10, 11 11, 10 10)))" );
  sample.payload() = polygon;
  CHECK( validateSample( sample ).has_value() );
}

TEST_CASE( "source asset dedup includes band references", "[dataset][store]" )
{
  QTemporaryDir dir;
  DatasetStore store;
  REQUIRE( store.open( dir.filePath( QStringLiteral( "datasets.db" ) ) ) );
  const DatasetId datasetId = DatasetId::generate();
  REQUIRE( store.createDataset( datasetId, QStringLiteral( "bands" ) ).has_value() );
  const DatasetVersionId versionId = DatasetVersionId::generate();
  REQUIRE( store.createDraftVersion(
    makeManifest( datasetId.toString(), versionId.toString() ) ).has_value() );
  const auto current = store.versionById( versionId );
  REQUIRE( current.has_value() );
  auto manifest = DatasetManifest::fromJson(
    QJsonDocument::fromJson( current->manifestJson().toUtf8() ).object() ).value();
  SourceAssetRef bands = manifest.sourceAssets().first();
  bands.bandReferences = QStringList{ QStringLiteral( "B02" ) };
  REQUIRE( store.addSourceAssetsToDraft( versionId, { bands } ).has_value() );
  REQUIRE( store.addSourceAssetsToDraft( versionId, { bands } ).has_value() );

  const auto stored = store.versionById( versionId );
  REQUIRE( stored.has_value() );
  manifest = DatasetManifest::fromJson(
    QJsonDocument::fromJson( stored->manifestJson().toUtf8() ).object() ).value();
  REQUIRE( manifest.sourceAssets().size() == 2 );
  CHECK( manifest.sourceAssets().at( 1 ).bandReferences == bands.bandReferences );
}

TEST_CASE( "annotation revision parsing refuses overflow and lossy values", "[dataset][annotation]" )
{
  AnnotationRecord record;
  record.setAnnotationId( QStringLiteral( "a" ) );
  record.setTargetSampleId( QStringLiteral( "s" ) );
  record.setDatasetVersionId( QStringLiteral( "v" ) );
  QJsonObject json = record.toJson();
  for ( const double revision : { -1.0, 1.5, 2147483648.0 } )
  {
    json.insert( QStringLiteral( "revision" ), revision );
    CHECK_FALSE( AnnotationRecord::fromJson( json ).has_value() );
  }
  json = record.toJson();
  json.insert( QStringLiteral( "parent_revision" ), 2147483648.0 );
  CHECK_FALSE( AnnotationRecord::fromJson( json ).has_value() );
}
