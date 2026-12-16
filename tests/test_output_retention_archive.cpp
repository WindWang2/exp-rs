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

#include <QFile>
#include <QTemporaryDir>

#include <cstdio>
#include <filesystem>
#include <fstream>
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
