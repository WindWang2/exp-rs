// test_output_retention_archive.cpp — Outputs management phase-3 (WP C):
// the production archive/restore actions over `output_retention` — per-file
// atomic move, batch rollback on a mid-batch failure (the deterministic
// trigger: a pre-created regular file blocks the second target directory),
// lineage-referenced refusal (+ --force), budget refusals on metadata,
// ledger round trip, cold manifest in the export-manifest vocabulary
// (`outputs verify` compatibility), restore with traversal guard, and the
// archived overlay keeping lineage + reverse-index queries answering.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"
#include "runtime/observability/fault_registry.h"

#include <QFile>
#include <QTemporaryDir>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

namespace
{

sicnu::outputs::OutputRecord makeRecord( const QTemporaryDir &dir,
                                         const std::string &executionId,
                                         const std::string &assetId,
                                         const std::string &fileName,
                                         const QByteArray &content,
                                         sicnu::outputs::OutputState state =
                                             sicnu::outputs::OutputState::Committed,
                                         bool referenced = false )
{
    const QString path = dir.filePath( QString::fromStdString( fileName ) );
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly ) );
    REQUIRE( file.write( content ) == content.size() );
    file.close();
    sicnu::outputs::OutputRecord record;
    record.executionId = executionId;
    record.assetId = assetId;
    record.path = path.toStdString();
    record.displayName = fileName;
    record.kind = "raster";
    record.state = state;
    record.sizeBytes = content.size();
    record.completedAtMs = 1000;
    record.lineageReferenced = referenced;
    return record;
}

sicnu::outputs::ArchiveRequest makeRequest( const QTemporaryDir &dir, bool force = false,
                                            bool dryRun = false )
{
    sicnu::outputs::ArchiveRequest request;
    request.coldDir = ( dir.filePath( "cold" ) ).toStdString();
    request.nowMs = 7 * 24LL * 60 * 60 * 1000;
    request.force = force;
    request.dryRun = dryRun;
    return request;
}

std::string ledgerPathFor( const QTemporaryDir &dir )
{
    return dir.filePath( "project.output-archive.json" ).toStdString();
}

} // namespace

TEST_CASE( "archive moves committed files into the cold dir and writes ledger + manifest",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records.push_back( makeRecord( dir, "task-2", "asset-b", "b.tif", "BBBB" ) );

    const std::string ledgerPath = ledgerPathFor( dir );
    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPath );
    REQUIRE( result.ok );
    REQUIRE( result.errorCode.empty() );
    REQUIRE( result.archived.size() == 2 );
    REQUIRE( result.rolledBack == 0 );
    REQUIRE( result.manifestSha256.size() == 64 );

    // Originals are gone; the cold copies exist with identical bytes.
    REQUIRE( !fs::exists( fs::path( records[0].path ) ) );
    REQUIRE( !fs::exists( fs::path( records[1].path ) ) );
    const std::string coldA = result.manifestPath.substr( 0, result.manifestPath.find_last_of( "/\\" ) ) +
                              "/" + result.archived[0].coldRelativePath;
    QFile coldFile( QString::fromStdString( coldA ) );
    REQUIRE( coldFile.open( QIODevice::ReadOnly ) );
    REQUIRE( coldFile.readAll() == QByteArray( "AAA" ) );
    coldFile.close();

    // Ledger round trip: rows for both assets with the GOAL-mandated fields.
    sicnu::outputs::ArchiveLedger ledger;
    REQUIRE( sicnu::outputs::loadArchiveLedger( ledgerPath, ledger ) );
    REQUIRE( ledger.schema == "sicnu.output-archive/1" );
    REQUIRE( ledger.entries.size() == 2 );
    REQUIRE( ledger.entries[0].assetId == "asset-a" );
    REQUIRE( ledger.entries[0].executionId == "task-1" );
    REQUIRE( ledger.entries[0].originalPath == records[0].path );
    REQUIRE( ledger.entries[0].archivedAtMs == 7 * 24LL * 60 * 60 * 1000 );
    REQUIRE( ledger.entries[0].manifestSha256 == result.manifestSha256 );
    REQUIRE( !ledger.entries[0].coldRelativePath.empty() );
    REQUIRE( ledger.entries[0].coldRelativePath.find( ".." ) == std::string::npos );

    // The cold manifest uses the export-manifest vocabulary: `outputs
    // verify` accepts the cold dir unchanged.
    REQUIRE( sicnu::outputs::verifyExportedTree( result.manifestPath ).empty() );
}

TEST_CASE( "a mid-batch failure rolls every move back", "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records.push_back( makeRecord( dir, "task-2", "asset-b", "b.tif", "BBB" ) );

    // Deterministic second-move failure: the second record's cold target
    // path exists as a DIRECTORY — rename(file -> dir) fails with EISDIR
    // after the first move succeeded (the cross-volume rename failure
    // class, same rollback path; a target FILE would be silently
    // overwritten by rename on POSIX, so it must be a directory).
    {
        REQUIRE( fs::create_directories( fs::path( coldDir ) ) );
        REQUIRE( fs::create_directories( fs::path( coldDir ) / "asset-b-b.tif" ) );
    }

    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    REQUIRE( !result.ok );
    REQUIRE( result.errorCode == "io" );
    REQUIRE( result.rolledBack == 1 );

    // Full rollback: both originals restored, no cold copies left.
    REQUIRE( fs::exists( fs::path( records[0].path ) ) );
    REQUIRE( fs::exists( fs::path( records[1].path ) ) );
    QFile restored( QString::fromStdString( records[0].path ) );
    REQUIRE( restored.open( QIODevice::ReadOnly ) );
    REQUIRE( restored.readAll() == QByteArray( "AAA" ) );
    restored.close();
    // The ledger was never written (no entries → missing file semantics).
    sicnu::outputs::ArchiveLedger ledger;
    REQUIRE( sicnu::outputs::loadArchiveLedger( ledgerPathFor( dir ), ledger ) );
    REQUIRE( ledger.entries.empty() );
}

TEST_CASE( "an archive rollback failure retains the recovery journal",
           "[outputs][retention_archive][fault]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records.push_back( makeRecord( dir, "task-2", "asset-b", "b.tif", "BBB" ) );
    REQUIRE( fs::create_directories( fs::path( coldDir ) ) );
    REQUIRE( fs::create_directories( fs::path( coldDir ) / "asset-b-b.tif" ) );

    sicnu::outputs::ArchiveResult result;
    {
        const sicnu::runtime::observability::fault::ArmedFault fault(
            { "output_retention.rollbackRename", sicnu::runtime::observability::fault::Mode::NextN, 1, {} } );
        result = sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    }

    REQUIRE( !result.ok );
    CHECK( result.rolledBack == 0 );
    CHECK( result.error.find( "transaction journal retained for recovery" ) != std::string::npos );
    CHECK( fs::exists( fs::path( coldDir ) / ".archive-journal.json" ) );
    // The injected reverse-rename failure leaves the first file on the cold
    // side; the journal is the only durable evidence needed to reconcile it.
    CHECK_FALSE( fs::exists( fs::path( records[0].path ) ) );
    CHECK( fs::exists( fs::path( coldDir ) / "asset-a-a.tif" ) );
}

TEST_CASE( "a restore rollback failure retains the recovery journal",
           "[outputs][retention_archive][fault]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records.push_back( makeRecord( dir, "task-1", "asset-b", "b.tif", "BBB" ) );
    const std::string ledgerPath = ledgerPathFor( dir );
    const sicnu::outputs::ArchiveResult archived =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPath );
    REQUIRE( archived.ok );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();

    // Remove the second cold payload out-of-band: the restore moves asset-a,
    // then fails on asset-b and must roll asset-a back. The armed fault makes
    // that reverse rename fail through the production rollback branch.
    fs::remove( fs::path( coldDir ) / "asset-b-b.tif" );
    sicnu::outputs::RestoreResult result;
    {
        const sicnu::runtime::observability::fault::ArmedFault fault(
            { "output_retention.rollbackRename", sicnu::runtime::observability::fault::Mode::NextN, 1, {} } );
        result = sicnu::outputs::restoreOutputs( { "asset-a", "asset-b" }, ledgerPath,
                                                 sicnu::outputs::RestoreRequest{} );
    }

    REQUIRE( !result.ok );
    CHECK( result.rolledBack == 0 );
    CHECK( result.error.find( "transaction journal retained for recovery" ) != std::string::npos );
    CHECK( fs::exists( fs::path( coldDir ) / ".archive-journal.json" ) );
    CHECK( fs::exists( fs::path( records[0].path ) ) );
}

TEST_CASE( "lineage-referenced outputs refuse archive unless forced",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-ref", "ref.tif", "RRR",
                                   sicnu::outputs::OutputState::Committed, /*referenced=*/true ) );

    const sicnu::outputs::ArchiveResult refused =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    REQUIRE( !refused.ok );
    REQUIRE( refused.errorCode == "referenced" );
    REQUIRE( fs::exists( fs::path( records[0].path ) ) ); // untouched

    const sicnu::outputs::ArchiveResult forced =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir, /*force=*/true ),
                                        ledgerPathFor( dir ) );
    REQUIRE( forced.ok );
    REQUIRE( !fs::exists( fs::path( records[0].path ) ) );
}

TEST_CASE( "budget refusals happen on metadata before any disk effect",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    for ( int i = 0; i <= sicnu::outputs::kMaxArchiveFiles; ++i )
    {
        sicnu::outputs::OutputRecord record;
        record.executionId = "task-x";
        record.assetId = "asset-" + std::to_string( i );
        record.path = dir.filePath( QString::fromStdString( record.assetId ) ).toStdString();
        record.state = sicnu::outputs::OutputState::Committed;
        record.sizeBytes = 1;
        record.completedAtMs = 1000;
        records.push_back( record );
    }
    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    REQUIRE( !result.ok );
    REQUIRE( result.errorCode == "budget" );

    std::vector<sicnu::outputs::OutputRecord> huge;
    sicnu::outputs::OutputRecord record;
    record.executionId = "task-x";
    record.assetId = "asset-huge";
    record.path = "/dev/null-bytes";
    record.state = sicnu::outputs::OutputState::Committed;
    record.sizeBytes = sicnu::outputs::kMaxArchiveTotalBytes + 1;
    record.completedAtMs = 1000;
    huge.push_back( record );
    const sicnu::outputs::ArchiveResult oversized =
        sicnu::outputs::archiveOutputs( huge, makeRequest( dir ), ledgerPathFor( dir ) );
    REQUIRE( !oversized.ok );
    REQUIRE( oversized.errorCode == "budget" );
}

TEST_CASE( "restore moves files back and clears the ledger rows",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records.push_back( makeRecord( dir, "task-1", "asset-b", "b.tif", "BBB" ) );
    const std::string ledgerPath = ledgerPathFor( dir );
    const sicnu::outputs::ArchiveResult archived =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPath );
    REQUIRE( archived.ok );

    // Restore only asset-a.
    sicnu::outputs::RestoreRequest request;
    const sicnu::outputs::RestoreResult result = sicnu::outputs::restoreOutputs(
        { "asset-a" }, ledgerPath, request );
    REQUIRE( result.ok );
    REQUIRE( result.restored.size() == 1 );
    REQUIRE( result.restored[0].assetId == "asset-a" );
    REQUIRE( result.rolledBack == 0 );

    // Back at the original path with identical bytes.
    QFile original( QString::fromStdString( records[0].path ) );
    REQUIRE( original.open( QIODevice::ReadOnly ) );
    REQUIRE( original.readAll() == QByteArray( "AAA" ) );
    original.close();

    // Ledger keeps only asset-b; the cold manifest was rewritten accordingly
    // and still verifies.
    sicnu::outputs::ArchiveLedger ledger;
    REQUIRE( sicnu::outputs::loadArchiveLedger( ledgerPath, ledger ) );
    REQUIRE( ledger.entries.size() == 1 );
    REQUIRE( ledger.entries[0].assetId == "asset-b" );
    REQUIRE( sicnu::outputs::verifyExportedTree( archived.manifestPath ).empty() );

    // Unknown assets fail typed before any move.
    const sicnu::outputs::RestoreResult unknown = sicnu::outputs::restoreOutputs(
        { "asset-ghost", "asset-b" }, ledgerPath, request );
    REQUIRE( !unknown.ok );
    REQUIRE( unknown.errorCode == "unknown-asset" );
    REQUIRE( fs::exists( fs::path( records[1].path ) ) == false ); // b still archived, untouched
}

TEST_CASE( "restore refuses ledger paths escaping the cold dir",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    const std::string outside = dir.filePath( "escaped.tif" ).toStdString();
    {
        std::ofstream f( outside, std::ios::binary );
        f << "EVIL";
    }
    REQUIRE( fs::create_directories( coldDir ) ); // ofstream never creates parents
    { std::ofstream f( ( fs::path( coldDir ) / "inside.tif" ).string(), std::ios::binary ); f << "OK"; }

    // Hand-crafted traversal ledger (the malformed-ledger attack shape).
    sicnu::outputs::ArchiveLedger ledger;
    ledger.coldDir = coldDir;
    sicnu::outputs::ArchiveLedgerEntry traversal;
    traversal.assetId = "asset-evil";
    traversal.executionId = "task-1";
    traversal.originalPath = dir.filePath( "restored.tif" ).toStdString();
    traversal.coldRelativePath = "../escaped.tif";
    traversal.archivedAtMs = 1000;
    ledger.entries.push_back( traversal );
    sicnu::outputs::ArchiveLedgerEntry legit;
    legit.assetId = "asset-ok";
    legit.executionId = "task-1";
    legit.originalPath = dir.filePath( "legit.tif" ).toStdString();
    legit.coldRelativePath = "inside.tif";
    legit.archivedAtMs = 1000;
    ledger.entries.push_back( legit );
    const std::string ledgerPath = ledgerPathFor( dir );
    REQUIRE( sicnu::outputs::saveArchiveLedger( ledgerPath, ledger ) );

    // Asking for BOTH must refuse BEFORE any move: the evil entry's source
    // resolves outside the cold dir.
    sicnu::outputs::RestoreRequest request;
    const sicnu::outputs::RestoreResult result =
        sicnu::outputs::restoreOutputs( { "asset-evil", "asset-ok" }, ledgerPath, request );
    REQUIRE( !result.ok );
    REQUIRE( result.errorCode == "invalid-path" );
    REQUIRE( result.rolledBack == 0 );
    REQUIRE( fs::exists( fs::path( outside ) ) ); // never moved

    // The clean entry alone restores fine (file sits directly in coldDir).
    const sicnu::outputs::RestoreResult clean =
        sicnu::outputs::restoreOutputs( { "asset-ok" }, ledgerPath, request );
    INFO( "restore error: " << clean.errorCode << " / " << clean.error );
    REQUIRE( clean.ok );
    REQUIRE( fs::exists( fs::path( legit.originalPath ) ) );
}

TEST_CASE( "the archived overlay projects state and keeps lineage + index queries answering",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records[0].lineageReferenced = true;
    const std::string ledgerPath = ledgerPathFor( dir );
    // The record is lineage-referenced: archived WITH --force (that is the
    // exact scenario the overlay must cover — the lineage fact survives).
    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir, /*force=*/true ), ledgerPath );
    INFO( "archive error: " << result.errorCode << " / " << result.error );
    REQUIRE( result.ok );

    // The collector's view after the move: original gone → Orphaned.
    sicnu::outputs::OutputRecord collected = records[0];
    collected.state = sicnu::outputs::OutputState::Orphaned;

    sicnu::outputs::ArchiveLedger ledger;
    REQUIRE( sicnu::outputs::loadArchiveLedger( ledgerPath, ledger ) );
    std::vector<sicnu::outputs::OutputRecord> overlaid =
        sicnu::outputs::applyArchiveOverlay( { collected }, ledger );
    REQUIRE( overlaid.size() == 1 );
    REQUIRE( overlaid[0].state == sicnu::outputs::OutputState::Archived );
    REQUIRE( overlaid[0].path == ledger.coldDir + "/" + ledger.entries[0].coldRelativePath );
    // Lineage fact and identity survive the projection.
    REQUIRE( overlaid[0].lineageReferenced );
    REQUIRE( overlaid[0].assetId == "asset-a" );

    // The reverse index keeps answering for the archived record.
    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( overlaid );
    const sicnu::outputs::OutputPage page = catalog.queryByExecution( "task-1", 100, 0 );
    REQUIRE( page.records.size() == 1 );
    REQUIRE( page.records[0].state == sicnu::outputs::OutputState::Archived );
}

TEST_CASE( "dry-run plans without touching anything", "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir, false, /*dryRun=*/true ),
                                        ledgerPathFor( dir ) );
    REQUIRE( result.ok );
    REQUIRE( result.archived.size() == 1 );
    REQUIRE( result.totalBytes == 3 );
    REQUIRE( fs::exists( fs::path( records[0].path ) ) ); // untouched
    sicnu::outputs::ArchiveLedger ledger;
    REQUIRE( sicnu::outputs::loadArchiveLedger( ledgerPathFor( dir ), ledger ) );
    REQUIRE( ledger.entries.empty() ); // nothing written
}

// ── Phase-7 hardening (adversarial review R2-1/2/3/7) ────────────────────

TEST_CASE( "archive refuses a pre-existing data file at the cold target",
           "[outputs][retention_archive][hardening]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );

    // A foreign file at the exact cold target path: POSIX rename would
    // silently destroy it — the archive must refuse BEFORE any move.
    REQUIRE( fs::create_directories( dir.filePath( "cold" ).toStdString() ) );
    const std::string foreign = ( fs::path( dir.filePath( "cold" ).toStdString() ) / "asset-a-a.tif" ).string();
    {
        std::ofstream f( foreign, std::ios::binary );
        f << "FOREIGN DATA";
    }

    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    INFO( "archive error: " << result.errorCode << " / " << result.error );
    REQUIRE( !result.ok );
    REQUIRE( result.errorCode == "invalid-state" );
    REQUIRE( result.error.find( "cold target already exists" ) != std::string::npos );
    // The original output is untouched and the foreign bytes survive.
    REQUIRE( fs::exists( fs::path( records[0].path ) ) );
    QFile foreignFile( QString::fromStdString( foreign ) );
    REQUIRE( foreignFile.open( QIODevice::ReadOnly ) );
    REQUIRE( foreignFile.readAll() == QByteArray( "FOREIGN DATA" ) );
}

TEST_CASE( "restore refuses to overwrite a regenerated file at the original path",
           "[outputs][retention_archive][hardening]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    const std::string ledgerPath = ledgerPathFor( dir );
    REQUIRE( sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPath ).ok );

    // The same job re-ran and re-created the output at the original path.
    {
        QFile regenerated( QString::fromStdString( records[0].path ) );
        REQUIRE( regenerated.open( QIODevice::WriteOnly ) );
        REQUIRE( regenerated.write( "REGENERATED" ) == 11 );
    }

    sicnu::outputs::RestoreRequest request;
    const sicnu::outputs::RestoreResult refused =
        sicnu::outputs::restoreOutputs( { "asset-a" }, ledgerPath, request );
    INFO( "restore error: " << refused.errorCode << " / " << refused.error );
    REQUIRE( !refused.ok );
    REQUIRE( refused.errorCode == "invalid-state" );
    REQUIRE( refused.error.find( "restore target already exists" ) != std::string::npos );
    // The regenerated bytes survive untouched.
    QFile stillThere( QString::fromStdString( records[0].path ) );
    REQUIRE( stillThere.open( QIODevice::ReadOnly ) );
    REQUIRE( stillThere.readAll() == QByteArray( "REGENERATED" ) );
}

TEST_CASE( "the cold manifest merges across batches and stays verifiable",
           "[outputs][retention_archive][hardening]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    const std::string ledgerPath = ledgerPathFor( dir );

    sicnu::outputs::ArchiveRequest first = makeRequest( dir );
    first.coldDir = coldDir;
    std::vector<sicnu::outputs::OutputRecord> batch1;
    batch1.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    const sicnu::outputs::ArchiveResult r1 =
        sicnu::outputs::archiveOutputs( batch1, first, ledgerPath );
    REQUIRE( r1.ok );

    std::vector<sicnu::outputs::OutputRecord> batch2;
    batch2.push_back( makeRecord( dir, "task-2", "asset-b", "b.tif", "BBB" ) );
    const sicnu::outputs::ArchiveResult r2 =
        sicnu::outputs::archiveOutputs( batch2, first, ledgerPath );
    REQUIRE( r2.ok );

    // The merged manifest verifies BOTH batches' cold bytes.
    REQUIRE( sicnu::outputs::verifyExportedTree( r2.manifestPath ).empty() );

    // A ledger failure after the manifest write restores the previous
    // manifest bytes: simulate by making the ledger un-SAVABLE while still
    // loadable-as-empty (parent path is a regular file → load sees
    // "missing", save cannot create the temp next to it) in a THIRD batch
    // whose move succeeds and then rolls back.
    std::vector<sicnu::outputs::OutputRecord> batch3;
    batch3.push_back( makeRecord( dir, "task-3", "asset-c", "c.tif", "CCC" ) );
    sicnu::outputs::ArchiveRequest broken = first;
    const fs::path blocker( coldDir );
    const fs::path blockerFile = blocker / "ledger-blocker";
    {
        std::ofstream touch( blockerFile, std::ios::binary | std::ios::trunc );
        REQUIRE( static_cast<bool>( touch ) );
    }
    const std::string brokenLedger = ( blockerFile / "ledger.json" ).string();
    const sicnu::outputs::ArchiveResult r3 =
        sicnu::outputs::archiveOutputs( batch3, broken, brokenLedger );
    REQUIRE( !r3.ok );
    REQUIRE( r3.rolledBack == 1 );
    REQUIRE( fs::exists( fs::path( batch3[0].path ) ) ); // moved back
    // The two-batch manifest survived the rollback byte-exact.
    REQUIRE( sicnu::outputs::verifyExportedTree( r2.manifestPath ).empty() );
}

TEST_CASE( "a second archive bound to a different cold dir refuses typed",
           "[outputs][retention_archive][hardening]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> batch1;
    batch1.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    const std::string ledgerPath = ledgerPathFor( dir );
    REQUIRE( sicnu::outputs::archiveOutputs( batch1, makeRequest( dir ), ledgerPath ).ok );

    std::vector<sicnu::outputs::OutputRecord> batch2;
    batch2.push_back( makeRecord( dir, "task-2", "asset-b", "b.tif", "BBB" ) );
    sicnu::outputs::ArchiveRequest elsewhere = makeRequest( dir );
    elsewhere.coldDir = dir.filePath( "other-cold" ).toStdString();
    const sicnu::outputs::ArchiveResult refused =
        sicnu::outputs::archiveOutputs( batch2, elsewhere, ledgerPath );
    INFO( "archive error: " << refused.errorCode << " / " << refused.error );
    REQUIRE( !refused.ok );
    REQUIRE( refused.errorCode == "invalid-state" );
    REQUIRE( refused.error.find( "ledger already bound" ) != std::string::npos );
    REQUIRE( fs::exists( fs::path( batch2[0].path ) ) ); // untouched
}

// ── PR-watch review hardening: restore rollback + separator-agnostic guards ──

namespace
{

std::string readAllBytes( const std::string &path )
{
    std::ifstream in( path, std::ios::binary );
    return std::string( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
}

} // namespace

TEST_CASE( "restore rollback restores the cold manifest when the ledger save fails",
           "[outputs][retention_archive][hardening][prwatch]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    const std::string manifestPath = ( fs::path( coldDir ) / "manifest.json" ).string();

    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records.push_back( makeRecord( dir, "task-2", "asset-b", "b.tif", "BBB" ) );
    REQUIRE( sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) ).ok );
    const std::string manifestBefore = readAllBytes( manifestPath );
    REQUIRE( !manifestBefore.empty() );

    // Ledger in its own directory so that directory can be made read-only:
    // the ledger stays loadable, but the atomic save (temp file + rename in
    // the same directory) fails AFTER the files moved and the cold manifest
    // was rewritten.
    const fs::path ledgerDir = fs::path( dir.path().toStdString() ) / "ledger-dir";
    REQUIRE( fs::create_directories( ledgerDir ) );
    const std::string ledgerPath = ( ledgerDir / "project.output-archive.json" ).string();
    fs::copy_file( ledgerPathFor( dir ), ledgerPath );

    fs::permissions( ledgerDir, fs::perms::owner_read | fs::perms::owner_exec,
                     fs::perm_options::replace );
    {
        std::ofstream probe( ledgerDir / "probe", std::ios::binary );
        if ( probe )
        {
            probe.close();
            fs::permissions( ledgerDir, fs::perms::owner_all, fs::perm_options::replace );
            SKIP( "directory permissions are not enforced for this user" );
        }
    }

    sicnu::outputs::RestoreRequest request;
    const sicnu::outputs::RestoreResult result =
        sicnu::outputs::restoreOutputs( { "asset-a" }, ledgerPath, request );
    fs::permissions( ledgerDir, fs::perms::owner_all, fs::perm_options::replace );

    INFO( "restore error: " << result.errorCode << " / " << result.error );
    REQUIRE( !result.ok );
    REQUIRE( result.errorCode == "ledger" );
    REQUIRE( result.rolledBack == 1 );
    // Files are back where the failed restore found them.
    REQUIRE( !fs::exists( fs::path( records[0].path ) ) );
    REQUIRE( fs::exists( fs::path( coldDir ) / "asset-a-a.tif" ) );
    REQUIRE( fs::exists( fs::path( coldDir ) / "asset-b-b.tif" ) );
    // The cold manifest describes the rolled-back cold dir again, byte-exact.
    REQUIRE( readAllBytes( manifestPath ) == manifestBefore );
    REQUIRE( sicnu::outputs::verifyExportedTree( manifestPath ).empty() );
    // The ledger on disk still lists both assets.
    sicnu::outputs::ArchiveLedger ledger;
    REQUIRE( sicnu::outputs::loadArchiveLedger( ledgerPath, ledger ) );
    REQUIRE( ledger.entries.size() == 2 );
}

TEST_CASE( "restore accepts native-separator and trailing-separator cold dir spellings",
           "[outputs][retention_archive][hardening][prwatch]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    records.push_back( makeRecord( dir, "task-2", "asset-b", "b.tif", "BBB" ) );
    REQUIRE( sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) ).ok );

    sicnu::outputs::ArchiveLedger ledger;
    REQUIRE( sicnu::outputs::loadArchiveLedger( ledgerPathFor( dir ), ledger ) );
    const std::string coldDir = ledger.coldDir;

    SECTION( "trailing separator" )
    {
        ledger.coldDir = coldDir + "/";
    }
    SECTION( "native separator spelling" )
    {
        ledger.coldDir = fs::path( coldDir ).make_preferred().string();
    }
    REQUIRE( sicnu::outputs::saveArchiveLedger( ledgerPathFor( dir ), ledger ) );

    sicnu::outputs::RestoreRequest request;
    const sicnu::outputs::RestoreResult result =
        sicnu::outputs::restoreOutputs( { "asset-a" }, ledgerPathFor( dir ), request );
    INFO( "restore error: " << result.errorCode << " / " << result.error );
    REQUIRE( result.ok );
    REQUIRE( fs::exists( fs::path( records[0].path ) ) );
}

TEST_CASE( "restore traversal guard still refuses escapes and sibling-prefix cold dirs",
           "[outputs][retention_archive][hardening][prwatch]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    REQUIRE( fs::create_directories( coldDir ) );
    // A sibling directory sharing the cold dir's name as a string prefix.
    const std::string siblingDir = coldDir + "-evil";
    REQUIRE( fs::create_directories( siblingDir ) );
    {
        std::ofstream outside( dir.filePath( "outside.tif" ).toStdString(), std::ios::binary );
        outside << "OUTSIDE";
        std::ofstream sibling( fs::path( siblingDir ) / "s.tif", std::ios::binary );
        sibling << "SIBLING";
    }

    sicnu::outputs::ArchiveLedger ledger;
    ledger.coldDir = coldDir;
    sicnu::outputs::ArchiveLedgerEntry escape;
    escape.assetId = "asset-escape";
    escape.originalPath = dir.filePath( "restored-escape.tif" ).toStdString();
    escape.coldRelativePath = "../outside.tif";
    ledger.entries.push_back( escape );
    sicnu::outputs::ArchiveLedgerEntry absolute;
    absolute.assetId = "asset-absolute";
    absolute.originalPath = dir.filePath( "restored-absolute.tif" ).toStdString();
    absolute.coldRelativePath = ( fs::path( siblingDir ) / "s.tif" ).string();
    ledger.entries.push_back( absolute );
    REQUIRE( sicnu::outputs::saveArchiveLedger( ledgerPathFor( dir ), ledger ) );

    sicnu::outputs::RestoreRequest request;
    for ( const char *asset : { "asset-escape", "asset-absolute" } )
    {
        const sicnu::outputs::RestoreResult refused =
            sicnu::outputs::restoreOutputs( { asset }, ledgerPathFor( dir ), request );
        INFO( asset << " restore error: " << refused.errorCode << " / " << refused.error );
        REQUIRE( !refused.ok );
        REQUIRE( refused.errorCode == "invalid-path" );
    }
    REQUIRE( fs::exists( dir.filePath( "outside.tif" ).toStdString() ) );
    REQUIRE( fs::exists( fs::path( siblingDir ) / "s.tif" ) );
    REQUIRE( !fs::exists( dir.filePath( "restored-escape.tif" ).toStdString() ) );
    REQUIRE( !fs::exists( dir.filePath( "restored-absolute.tif" ).toStdString() ) );
}

TEST_CASE( "archive refuses originals that live inside the cold dir (self-archival guard)",
           "[outputs][retention_archive][hardening][prwatch]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    REQUIRE( fs::create_directories( fs::path( coldDir ) / "nested" ) );
    sicnu::outputs::OutputRecord inside =
        makeRecord( dir, "task-1", "asset-in", "cold/nested/in.tif", "IN" );

    sicnu::outputs::ArchiveRequest request = makeRequest( dir );
    request.coldDir = fs::path( coldDir ).make_preferred().string() +
                      std::string( 1, fs::path::preferred_separator );
    const sicnu::outputs::ArchiveResult refused =
        sicnu::outputs::archiveOutputs( { inside }, request, ledgerPathFor( dir ) );
    INFO( "archive error: " << refused.errorCode << " / " << refused.error );
    REQUIRE( !refused.ok );
    REQUIRE( refused.errorCode == "invalid-path" );
    REQUIRE( fs::exists( fs::path( inside.path ) ) );
}

TEST_CASE( "a surviving archive journal rolls stranded cold files back before the next batch",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    // Craft the exact post-crash state: the file was moved into the cold
    // dir, the journal naming the move survives, but the ledger never
    // committed (no ledger entry for it).
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    fs::create_directories( coldDir + "/exec-crash" );
    {
        std::ofstream stranded( coldDir + "/exec-crash/stranded.tif" );
        stranded << "cold bytes";
    }
    REQUIRE( !fs::exists( dir.filePath( "stranded.tif" ).toStdString() ) );
    {
        std::ofstream journal( coldDir + "/.archive-journal.json" );
        journal << "{\"schema\":\"sicnu.archive-journal/1\",\"direction\":\"archive\","
                   "\"rows\":[{\"original\":\"" << dir.filePath( "stranded.tif" ).toStdString()
                << "\",\"target\":\"" << coldDir << "/exec-crash/stranded.tif\"}]}";
    }

    // A fresh archive batch must first resolve the crash state.
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "exec-new", "asset-new", "new.tif", "fresh" ) );
    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );

    REQUIRE( result.ok );
    // Recovery moved the stranded file back home (pre-transaction state).
    REQUIRE( fs::exists( dir.filePath( "stranded.tif" ).toStdString() ) );
    REQUIRE( !fs::exists( coldDir + "/exec-crash/stranded.tif" ) );
    // The journal is gone — resolved state must not linger.
    REQUIRE( !fs::exists( coldDir + "/.archive-journal.json" ) );
    // And the new batch itself completed normally.
    REQUIRE( result.archived.size() == 1 );
}

TEST_CASE( "a vestigial journal over a committed ledger is just cleaned up",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    // Complete a normal archive first.
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "exec-a", "asset-a", "a.tif", "aaa" ) );
    const sicnu::outputs::ArchiveResult first =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    REQUIRE( first.ok );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    const std::string coldFile = coldDir + "/" + first.archived.front().coldRelativePath;

    // Simulate the crash window: ledger committed, journal not yet deleted.
    {
        std::ofstream journal( coldDir + "/.archive-journal.json" );
        journal << "{\"schema\":\"sicnu.archive-journal/1\",\"direction\":\"archive\","
                   "\"rows\":[{\"original\":\"" << dir.filePath( "a.tif" ).toStdString()
                << "\",\"target\":\"" << coldFile << "\"}]}";
    }

    std::vector<sicnu::outputs::OutputRecord> records2;
    records2.push_back( makeRecord( dir, "exec-b", "asset-b", "b.tif", "bbb" ) );
    const sicnu::outputs::ArchiveResult second =
        sicnu::outputs::archiveOutputs( records2, makeRequest( dir ), ledgerPathFor( dir ) );

    REQUIRE( second.ok );
    // The committed file stays cold — recovery must NOT roll back a
    // transaction that actually completed.
    REQUIRE( fs::exists( coldFile ) );
    REQUIRE( !fs::exists( dir.filePath( "a.tif" ).toStdString() ) );
    REQUIRE( !fs::exists( coldDir + "/.archive-journal.json" ) );
}

TEST_CASE( "a surviving restore journal moves stranded originals back into the cold dir",
           "[outputs][retention_archive]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    // Archive normally, then craft the restore-crash state: the file is
    // back at its original path, the ledger still lists it cold, and a
    // restore journal survives.
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "exec-r", "asset-r", "r.tif", "rrr" ) );
    const sicnu::outputs::ArchiveResult first =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    REQUIRE( first.ok );
    const std::string coldDir = dir.filePath( "cold" ).toStdString();
    const std::string coldFile = coldDir + "/" + first.archived.front().coldRelativePath;

    fs::rename( coldFile, dir.filePath( "r.tif" ).toStdString() );
    {
        std::ofstream journal( coldDir + "/.archive-journal.json" );
        journal << "{\"schema\":\"sicnu.archive-journal/1\",\"direction\":\"restore\","
                   "\"rows\":[{\"original\":\"" << dir.filePath( "r.tif" ).toStdString()
                << "\",\"target\":\"" << coldFile << "\"}]}";
    }

    // Any archive/restore operation now triggers recovery: the stranded
    // original returns to the cold dir (the pre-restore state).
    std::vector<sicnu::outputs::OutputRecord> records2;
    records2.push_back( makeRecord( dir, "exec-r2", "asset-r2", "r2.tif", "r2" ) );
    const sicnu::outputs::ArchiveResult second =
        sicnu::outputs::archiveOutputs( records2, makeRequest( dir ), ledgerPathFor( dir ) );

    REQUIRE( second.ok );
    REQUIRE( fs::exists( coldFile ) );
    REQUIRE( !fs::exists( dir.filePath( "r.tif" ).toStdString() ) );
    REQUIRE( !fs::exists( coldDir + "/.archive-journal.json" ) );
}

// EN-06-F04: a record whose metadata size is unknown (sizeBytes <= 0) must
// contribute its REAL on-disk size — the plan reports the statted bytes in
// both totalBytes and the per-row result, and the batch budget sees them
// (the old code counted unknowns as zero, so a batch of unknown-size files
// could sail past the 2 GiB cap unseen).
TEST_CASE( "archive sizes unknown-size records from disk in the plan",
           "[outputs][retention_archive][w2-r11]" )
{
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( dir, "task-1", "asset-a", "a.tif", "AAA" ) );
    sicnu::outputs::OutputRecord unknown =
        makeRecord( dir, "task-2", "asset-b", "b.tif", "BBBBBB" );
    unknown.sizeBytes = 0; // metadata lost — the archive must stat the file
    records.push_back( unknown );

    const sicnu::outputs::ArchiveResult result =
        sicnu::outputs::archiveOutputs( records, makeRequest( dir ), ledgerPathFor( dir ) );
    REQUIRE( result.ok );
    REQUIRE( result.totalBytes == 9 ); // 3 known + 6 statted from disk
    REQUIRE( result.archived.size() == 2 );
    // The plan row carries the STATTED size, not a misleading 0.
    REQUIRE( result.archived[0].bytes == 3 );
    REQUIRE( result.archived[1].bytes == 6 );
}
