// test_output_archived_read.cpp — Outputs management phase 4 (WP A):
// archived outputs stay readable. The `sicnu.output-archive/1` ledger
// locates the cold copy; the cold-dir query interface verifies it (size +
// sha256 against the cold batch manifest, traversal + symlink refused);
// resources/read serves verified cold bytes (`archived=true`) and answers
// typed `resource missing` when the cold copy is gone or fails
// verification. Live files always win — no behavior change when the
// original is still present.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/mcp_resources.h"
#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"

#include <QFile>
#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <system_error>

namespace fs = std::filesystem;
using namespace sicnu::outputs;
using Catch::Matchers::ContainsSubstring;

namespace
{

struct Fixture
{
    QTemporaryDir dir;
    std::string storePath;
    std::string ledgerPath;
    std::string coldDir;
    std::string liveDir;

    Fixture()
        : storePath( ( dir.filePath( "proj.governance.db" ) ).toStdString() ),
          ledgerPath( ( dir.filePath( "proj.qgz.output-archive.json" ) ).toStdString() ),
          coldDir( ( dir.filePath( "cold" ) ).toStdString() ),
          liveDir( ( dir.filePath( "live" ) ).toStdString() )
    {
        fs::create_directories( fs::path( liveDir ) );
    }

    static void writeFile( const std::string &path, const std::string &content )
    {
        QFile file( QString::fromStdString( path ) );
        REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
        REQUIRE( file.write( content.data(), static_cast<qint64>( content.size() ) ) ==
                 static_cast<qint64>( content.size() ) );
    }

    static std::string readFile( const std::string &path )
    {
        QFile file( QString::fromStdString( path ) );
        REQUIRE( file.open( QIODevice::ReadOnly ) );
        return file.readAll().toStdString();
    }

    /// Commits one real artifact and archives it through the PRODUCTION
    /// action (the fixture never hand-builds state the ship code writes).
    /// Returns the record with its ORIGINAL (now-vanished) path + Orphaned
    /// state — the exact shape the shared collector produces after an
    /// archive.
    OutputRecord makeArchivedRecord( const std::string &assetId, const std::string &content )
    {
        const std::string original = ( fs::path( liveDir ) / ( assetId + ".tif" ) ).string();
        writeFile( original, content );
        OutputRecord record;
        record.executionId = "task-1";
        record.assetId = assetId;
        record.path = original;
        record.displayName = assetId + ".tif";
        record.kind = "raster";
        record.format = "GTiff";
        record.state = OutputState::Committed;
        record.sizeBytes = static_cast<long long>( content.size() );
        record.completedAtMs = 1700000000000LL;
        const ArchiveResult archived = archiveOutputs( { record },
                                                       ArchiveRequest{ coldDir, 1700000500000LL, false, false },
                                                       ledgerPath );
        REQUIRE( archived.ok );
        record.state = OutputState::Orphaned;
        return record;
    }

    ArchiveLedger loadLedger()
    {
        ArchiveLedger ledger;
        REQUIRE( loadArchiveLedger( ledgerPath, ledger ) );
        return ledger;
    }
};

} // namespace

namespace
{
void makeDirSymlinkOrSkip( const std::filesystem::path &target, const std::filesystem::path &link )
{
    std::error_code ec;
    std::filesystem::create_directory_symlink( target, link, ec );
    if ( ec )
    {
        if ( ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted
             || ec == std::errc::not_supported )
            SKIP( "symlink creation privilege unavailable on this host" );
        FAIL( "unexpected directory symlink creation error" );
    }
}
void makeFileSymlinkOrSkip( const std::filesystem::path &target, const std::filesystem::path &link )
{
    std::error_code ec;
    std::filesystem::create_symlink( target, link, ec );
    if ( ec )
    {
        if ( ec == std::errc::permission_denied || ec == std::errc::operation_not_permitted
             || ec == std::errc::not_supported )
            SKIP( "symlink creation privilege unavailable on this host" );
        FAIL( "unexpected file symlink creation error" );
    }
}
} // namespace

TEST_CASE( "archive ledger paths derive from the workspace store path",
           "[outputs][archived]" )
{
    const std::string store = "/data/runs/proj.governance.db";
    const auto paths = archiveLedgerPathsForStore( store );
    REQUIRE( paths.size() == 2 );
    CHECK( paths[0] == "/data/runs/proj.qgz.output-archive.json" );
    CHECK( paths[1] == "/data/runs/proj.qgs.output-archive.json" );
}

TEST_CASE( "loadArchiveLedgerNearStore finds the sidecar ledger and fails closed",
           "[outputs][archived]" )
{
    Fixture fx;
    const OutputRecord record = fx.makeArchivedRecord( "assetA", "cold-bytes" );
    REQUIRE_FALSE( QFile::exists( QString::fromStdString( record.path ) ) ); // moved

    ArchiveLedger ledger;
    std::string loadedPath;
    REQUIRE( loadArchiveLedgerNearStore( fx.storePath, ledger, &loadedPath ) );
    CHECK( loadedPath == fx.ledgerPath );
    REQUIRE( ledger.entries.size() == 1 );
    CHECK( ledger.entries[0].assetId == "assetA" );
    CHECK( ledger.coldDir == fx.coldDir );

    // No ledger anywhere: empty ledger, still true (the no-archive case is
    // normal — every phase-1..3 behavior must keep working).
    Fixture bare;
    ArchiveLedger empty;
    std::string barePath;
    REQUIRE( loadArchiveLedgerNearStore( bare.storePath, empty, &barePath ) );
    CHECK( barePath.empty() );
    CHECK( empty.entries.empty() );
}

TEST_CASE( "findArchiveEntry matches on execution + asset id", "[outputs][archived]" )
{
    Fixture fx;
    fx.makeArchivedRecord( "assetA", "cold-bytes" );
    const ArchiveLedger ledger = fx.loadLedger();

    const auto hit = findArchiveEntry( ledger, "task-1", "assetA" );
    REQUIRE( hit.has_value() );
    CHECK( hit->executionId == "task-1" );
    CHECK_FALSE( hit->coldRelativePath.empty() );

    CHECK_FALSE( findArchiveEntry( ledger, "task-1", "unknown" ).has_value() );
    CHECK_FALSE( findArchiveEntry( ledger, "task-9", "assetA" ).has_value() );
}

TEST_CASE( "verifyColdCopy validates the cold copy against the cold manifest",
           "[outputs][archived]" )
{
    const std::string content = "ndvi-product-bytes-0123456789";
    Fixture fx;
    fx.makeArchivedRecord( "assetA", content );
    const ArchiveLedger ledger = fx.loadLedger();
    const auto entry = findArchiveEntry( ledger, "task-1", "assetA" );
    REQUIRE( entry.has_value() );

    CAPTURE( entry->coldRelativePath );

    SECTION( "intact copy verifies" )
    {
        const ColdCopyStatus status = verifyColdCopy( ledger, *entry );
        INFO( "presence error: " << status.error );
        INFO( "coldPath candidate: " << fx.coldDir << "/" << entry->coldRelativePath );
        REQUIRE( status.present );
        INFO( "verification error: " << status.error );
        REQUIRE( status.verified );
        CHECK( status.sizeBytes == static_cast<long long>( content.size() ) );
        CHECK( status.sha256 == sha256HexFile( status.coldPath ) );
    }
    SECTION( "missing cold copy is present=false" )
    {
        REQUIRE( QFile::remove( QString::fromStdString(
            ( fs::path( fx.coldDir ) / entry->coldRelativePath ).string() ) ) );
        const ColdCopyStatus status = verifyColdCopy( ledger, *entry );
        CHECK_FALSE( status.present );
        CHECK_FALSE( status.verified );
        CHECK_FALSE( status.error.empty() );
    }
    SECTION( "corrupted bytes fail verification" )
    {
        // SAME byte count as the original (29): the digest must be the
        // failing check here, not the size gate.
        fx.writeFile( ( fs::path( fx.coldDir ) / entry->coldRelativePath ).string(),
                      "ndvi-product-bytes-XXXXXXXXXX" );
        const ColdCopyStatus status = verifyColdCopy( ledger, *entry );
        REQUIRE( status.present );
        CHECK_FALSE( status.verified );
        CHECK_THAT( status.error, ContainsSubstring( "sha256" ) );
    }
    SECTION( "truncated copy fails on size" )
    {
        fx.writeFile( ( fs::path( fx.coldDir ) / entry->coldRelativePath ).string(),
                      "short" );
        const ColdCopyStatus status = verifyColdCopy( ledger, *entry );
        REQUIRE( status.present );
        CHECK_FALSE( status.verified );
        CHECK_THAT( status.error, ContainsSubstring( "size" ) );
    }
    SECTION( "symlink at the cold path is refused" )
    {
        const fs::path cold = fs::path( fx.coldDir ) / entry->coldRelativePath;
        const fs::path decoy = fs::path( fx.dir.filePath( "decoy.tif" ).toStdString() );
        fx.writeFile( decoy.string(), "decoy-with-right-length?" );
        fs::remove( cold );
        makeFileSymlinkOrSkip( decoy, cold );
        const ColdCopyStatus status = verifyColdCopy( ledger, *entry );
        CHECK_FALSE( status.present );
        CHECK_THAT( status.error, ContainsSubstring( "symlink" ) );
    }
    SECTION( "missing cold manifest fails closed" )
    {
        REQUIRE( QFile::remove( QString::fromStdString(
            ( fs::path( fx.coldDir ) / "manifest.json" ).string() ) ) );
        const ColdCopyStatus status = verifyColdCopy( ledger, *entry );
        REQUIRE( status.present );
        CHECK_FALSE( status.verified );
        CHECK_THAT( status.error, ContainsSubstring( "manifest" ) );
    }
    SECTION( "ledger relative path escaping the cold dir is refused" )
    {
        ArchiveLedger crafted = ledger;
        crafted.entries[0].coldRelativePath = "../escape.tif";
        const ColdCopyStatus status = verifyColdCopy( crafted, crafted.entries[0] );
        CHECK_FALSE( status.present );
        CHECK_THAT( status.error, ContainsSubstring( "cold dir" ) );
    }
}

TEST_CASE( "archived list state marks archived-missing without hashing",
           "[outputs][archived]" )
{
    Fixture fx;
    const OutputRecord record = fx.makeArchivedRecord( "assetA", "cold-bytes" );
    const ArchiveLedger ledger = fx.loadLedger();

    std::vector<OutputRecord> snapshot{ record };
    const std::vector<OutputRecord> overlaid = applyArchiveOverlay( snapshot, ledger );
    REQUIRE( overlaid.size() == 1 );
    CHECK( overlaid[0].state == OutputState::Archived );
    CHECK( archivedListState( overlaid[0], ledger ) == "archived" );

    // Gone from the cold dir → the listing must disclose it.
    const auto entry = findArchiveEntry( ledger, "task-1", "assetA" );
    REQUIRE( entry.has_value() );
    REQUIRE( QFile::remove( QString::fromStdString(
        ( fs::path( fx.coldDir ) / entry->coldRelativePath ).string() ) ) );
    CHECK( archivedListState( overlaid[0], ledger ) == "archived-missing" );

    // Non-archived records keep their plain wire name untouched.
    OutputRecord live = record;
    live.state = OutputState::Committed;
    live.path = fx.liveDir + "/assetA.tif";
    CHECK( archivedListState( live, ledger ) == "committed" );
}

TEST_CASE( "resources/read serves verified cold copies for archived assets",
           "[agent][mcp_resources][archived]" )
{
    const std::string content = "archived-raster-payload";
    Fixture fx;
    const OutputRecord record = fx.makeArchivedRecord( "assetA", content );
    const ArchiveLedger ledger = fx.loadLedger();

    const std::string uri = "exp-rs://outputs/task-1/assetA";

    SECTION( "live file intact keeps the historical behavior" )
    {
        fx.writeFile( record.path, content );
        OutputRecord live = record;
        live.state = OutputState::Committed;
        const sicnu::agent::OutputResourceRead read =
            sicnu::agent::readOutputResourceWithLedger( { live }, uri, &ledger );
        REQUIRE( read.ok );
        CHECK_FALSE( read.archived );
    }
    SECTION( "archived asset reads from the verified cold copy" )
    {
        const sicnu::agent::OutputResourceRead read =
            sicnu::agent::readOutputResourceWithLedger( { record }, uri, &ledger );
        REQUIRE( read.ok );
        CHECK( read.archived );
        CHECK( read.blob );
        const std::string decoded = QByteArray::fromBase64(
            QByteArray::fromStdString( read.blobBase64 ) ).toStdString();
        CHECK( decoded == content );
        CHECK( read.sha256 == sha256HexBytes( content.data(), content.size() ) );
        CHECK( read.sizeBytes == static_cast<long long>( content.size() ) );
    }
    SECTION( "missing cold copy answers resource missing" )
    {
        const auto entry = findArchiveEntry( ledger, "task-1", "assetA" );
        REQUIRE( entry.has_value() );
        REQUIRE( QFile::remove( QString::fromStdString(
            ( fs::path( fx.coldDir ) / entry->coldRelativePath ).string() ) ) );
        const sicnu::agent::OutputResourceRead read =
            sicnu::agent::readOutputResourceWithLedger( { record }, uri, &ledger );
        CHECK_FALSE( read.ok );
        CHECK( read.errorCode == -32001 );
        CHECK_THAT( read.errorMessage, ContainsSubstring( "resource missing" ) );
    }
    SECTION( "verification failure refuses the bytes" )
    {
        const auto entry = findArchiveEntry( ledger, "task-1", "assetA" );
        REQUIRE( entry.has_value() );
        fx.writeFile( ( fs::path( fx.coldDir ) / entry->coldRelativePath ).string(),
                      "tampered-cold-bytes" );
        const sicnu::agent::OutputResourceRead read =
            sicnu::agent::readOutputResourceWithLedger( { record }, uri, &ledger );
        CHECK_FALSE( read.ok );
        CHECK( read.errorCode == -32001 );
        CHECK_THAT( read.errorMessage, ContainsSubstring( "verification" ) );
    }
    SECTION( "no ledger entry keeps the historical refusal" )
    {
        OutputRecord stranger = record;
        stranger.assetId = "neverArchived";
        stranger.path = fx.liveDir + "/gone.tif";
        const sicnu::agent::OutputResourceRead read = sicnu::agent::readOutputResourceWithLedger(
            { stranger }, "exp-rs://outputs/task-1/neverArchived", &ledger );
        CHECK_FALSE( read.ok );
        CHECK( read.errorCode == -32001 );
    }
    SECTION( "null ledger keeps the historical refusal" )
    {
        const sicnu::agent::OutputResourceRead read = sicnu::agent::readOutputResourceWithLedger( { record }, uri, nullptr );
        CHECK_FALSE( read.ok );
        CHECK( read.errorCode == -32001 );
    }
    SECTION( "unknown URI still answers invalid parameter" )
    {
        const sicnu::agent::OutputResourceRead read =
            sicnu::agent::readOutputResourceWithLedger( { record }, "exp-rs://outputs/nope", &ledger );
        CHECK_FALSE( read.ok );
        CHECK( read.errorCode == -32602 );
    }
}

TEST_CASE( "large archived assets answer the manifest envelope from the cold copy",
           "[agent][mcp_resources][archived]" )
{
    // > kMaxResourceBlobBytes (8 MiB): the streamed manifest path, but from
    // the cold dir after verification.
    const long long big = 8LL * 1024 * 1024 + 1024;
    const std::string chunk( 4096, 'x' );
    std::string content;
    content.reserve( static_cast<size_t>( big ) );
    while ( static_cast<long long>( content.size() ) < big )
        content += chunk;

    Fixture fx;
    const OutputRecord record = fx.makeArchivedRecord( "bigAsset", content );
    const ArchiveLedger ledger = fx.loadLedger();

    const sicnu::agent::OutputResourceRead read = sicnu::agent::readOutputResourceWithLedger(
        { record }, "exp-rs://outputs/task-1/bigAsset", &ledger );
    REQUIRE( read.ok );
    CHECK( read.archived );
    CHECK_FALSE( read.blob );
    REQUIRE( read.asManifest );
    CHECK( read.manifestJson.isObject() );
    CHECK( read.sizeBytes == static_cast<long long>( content.size() ) );
}

TEST_CASE( "asset export verifies archived sources and reports failures typed",
           "[outputs][archived][export]" )
{
    const std::string content = "export-me-from-the-cold-dir";
    Fixture fx;
    const OutputRecord record = fx.makeArchivedRecord( "assetA", content );
    const ArchiveLedger ledger = fx.loadLedger();
    std::vector<OutputRecord> snapshot{ record };
    const std::vector<OutputRecord> overlaid = applyArchiveOverlay( snapshot, ledger );
    REQUIRE( overlaid[0].state == OutputState::Archived );

    const std::string dest = ( fs::path( fx.dir.path().toStdString() ) / "export-out" ).string();

    SECTION( "verified cold copy exports with the digest recorded" )
    {
        ExportOptions options;
        options.archiveLedger = &ledger;
        const ExportResult result = exportOutputsToDirectory( overlaid, dest, options );
        REQUIRE( result.status == ExportStatus::Success );
        REQUIRE( result.entries.size() == 1 );
        CHECK( result.entries[0].ok );
        CHECK( result.entries[0].sha256 == sha256HexBytes( content.data(), content.size() ) );
        CHECK( result.failed == 0 );
    }
    SECTION( "corrupted cold copy fails typed and skips the copy" )
    {
        const auto entry = findArchiveEntry( ledger, "task-1", "assetA" );
        REQUIRE( entry.has_value() );
        fx.writeFile( ( fs::path( fx.coldDir ) / entry->coldRelativePath ).string(),
                      "tampered" );
        ExportOptions options;
        options.archiveLedger = &ledger;
        const ExportResult result = exportOutputsToDirectory( overlaid, dest, options );
        CHECK( result.status == ExportStatus::Partial );
        REQUIRE( result.entries.size() == 1 );
        CHECK_FALSE( result.entries[0].ok );
        CHECK( result.entries[0].status == "failed" );
        CHECK_THAT( result.entries[0].error, ContainsSubstring( "verification" ) );
        CHECK( result.failed == 1 );
        CHECK( result.copied == 0 );
    }
}
