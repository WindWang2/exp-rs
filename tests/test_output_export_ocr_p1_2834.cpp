// test_output_export_ocr_p1_2834.cpp — regression for #2834: the split
// branch bypasses the delivery-format conversion, so `splitSizeBytes > 0`
// combined with `format != Native` would silently publish native volumes
// under a cog/pngw/kmz label. The contract is now a typed refusal
// (ExportStatus::SplitFormatConflict / EXPORT_SPLIT_FORMAT_CONFLICT) at the
// export seam BEFORE any filesystem work — NOTHING is created. Qt-free,
// same recipe as test_output_export_split_resume (framework TUs compiled
// directly).
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"
#include "processing/framework/output_retention.h"

#include <QTemporaryDir>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{

namespace fs = std::filesystem;

sicnu::outputs::OutputRecord makeRecord( const std::string &executionId,
                                         const std::string &assetId,
                                         const fs::path &path,
                                         long long sizeBytes )
{
    sicnu::outputs::OutputRecord record;
    record.executionId = executionId;
    record.assetId = assetId;
    record.path = path.string();
    record.displayName = path.filename().string();
    record.kind = "raster";
    record.format = "GTiff";
    record.state = sicnu::outputs::OutputState::Committed;
    record.sizeBytes = sizeBytes;
    record.completedAtMs = 1000;
    return record;
}

void writeBlob( const fs::path &path, long long bytes )
{
    std::string content;
    content.reserve( static_cast<size_t>( bytes ) );
    unsigned seed = 42;
    for ( long long i = 0; i < bytes; ++i )
    {
        seed = seed * 1103515245u + 12345u;
        content.push_back( static_cast<char>( ( seed >> 16 ) & 0xFF ) );
    }
    std::ofstream out( path, std::ios::binary );
    out.write( content.data(), static_cast<std::streamsize>( content.size() ) );
}

} // namespace

TEST_CASE( "split export refuses non-native delivery formats (typed, nothing created)",
           "[outputs][export][ocr_p1_2834]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const fs::path sourceDir = fs::path( tmp.path().toStdString() ) / "source_dir";
    fs::create_directories( sourceDir );
    const fs::path source = sourceDir / "source.tif";
    writeBlob( source, 4096 );

    const sicnu::outputs::OutputRecord record =
        makeRecord( "exec-2834", "asset-2834", source, 4096 );

    for ( const sicnu::outputs::ExportFormat format :
          { sicnu::outputs::ExportFormat::Cog, sicnu::outputs::ExportFormat::Pngw,
            sicnu::outputs::ExportFormat::Kmz } )
    {
        SECTION( "format " + sicnu::outputs::exportFormatToString( format ) )
        {
            const fs::path dest = fs::path( tmp.path().toStdString() )
                                  / ( "dest_" + sicnu::outputs::exportFormatToString( format ) );
            sicnu::outputs::ExportOptions options;
            options.format = format;
            options.splitSizeBytes = 1024; // split mode armed

            const sicnu::outputs::ExportResult result =
                sicnu::outputs::exportOutputsToDirectory(
                    std::vector<sicnu::outputs::OutputRecord>{ record },
                    dest.string(), options );

            // Typed refusal: the combination can never deliver what the
            // format label promises.
            REQUIRE( result.status == sicnu::outputs::ExportStatus::SplitFormatConflict );
            REQUIRE( sicnu::outputs::exportStatusToString( result.status )
                     == "EXPORT_SPLIT_FORMAT_CONFLICT" );
            REQUIRE( result.error.find( "native" ) != std::string::npos );
            REQUIRE( result.copied == 0 );
            // NOTHING is created — not even the staging/destination tree.
            REQUIRE( fs::exists( dest ) == false );
            REQUIRE( result.manifestPath.empty() );
        }
    }

    SECTION( "split + native stays legal (the raw-volume contract)" )
    {
        const fs::path dest = fs::path( tmp.path().toStdString() ) / "dest_native";
        sicnu::outputs::ExportOptions options;
        options.format = sicnu::outputs::ExportFormat::Native;
        options.splitSizeBytes = 1024;

        const sicnu::outputs::ExportResult result =
            sicnu::outputs::exportOutputsToDirectory(
                std::vector<sicnu::outputs::OutputRecord>{ record },
                dest.string(), options );
        INFO( "export error: " << result.error << " (status " << static_cast<int>( result.status ) << ")" );
        REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
        REQUIRE( result.copied == 1 );
        REQUIRE( fs::exists( dest ) );
    }

    SECTION( "plain native export without split stays legal" )
    {
        // The refusal must not leak into non-split runs (conversion with a
        // delivery format is the phase-4 path, covered by
        // test_output_export_convert; this pins the no-split baseline).
        const fs::path dest = fs::path( tmp.path().toStdString() ) / "dest_convert";
        sicnu::outputs::ExportOptions options;
        options.format = sicnu::outputs::ExportFormat::Native;
        options.splitSizeBytes = 0;
        const sicnu::outputs::ExportResult result =
            sicnu::outputs::exportOutputsToDirectory(
                std::vector<sicnu::outputs::OutputRecord>{ record },
                dest.string(), options );
        INFO( "export error: " << result.error << " (status " << static_cast<int>( result.status ) << ")" );
        REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
        REQUIRE( fs::exists( dest ) );
    }
}

// EN-06-F06: export-name collisions are CASE-FOLDED — `a.tif` and `A.tif`
// are ONE name on Windows, and the case-sensitive set used to let the second
// copy silently overwrite the first. The second record must be
// disambiguated, and both originals must arrive.
TEST_CASE( "export disambiguates case-folded name collisions",
           "[outputs][export][w2-r11]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    const fs::path sourceDir = fs::path( tmp.path().toStdString() ) / "src";
    fs::create_directories( sourceDir );
    const fs::path lower = sourceDir / "a.tif";
    const fs::path upper = sourceDir / "A.tif";
    writeBlob( lower, 512 );
    writeBlob( upper, 768 );
    // On a case-insensitive host both names resolve to one file and the
    // scenario cannot exist — skip honestly instead of failing.
    std::error_code eqEc;
    if ( fs::equivalent( lower, upper, eqEc ) || eqEc )
        SKIP( "case-insensitive host: a.tif and A.tif resolve to one file" );

    const std::vector<sicnu::outputs::OutputRecord> records = {
        makeRecord( "exec-case-1", "asset-case-1", lower, 512 ),
        makeRecord( "exec-case-2", "asset-case-2", upper, 768 ),
    };

    const fs::path dest = fs::path( tmp.path().toStdString() ) / "dest_case";
    sicnu::outputs::ExportOptions options;
    const sicnu::outputs::ExportResult result =
        sicnu::outputs::exportOutputsToDirectory( records, dest.string(), options );
    INFO( "export error: " << result.error << " (status " << static_cast<int>( result.status ) << ")" );
    REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
    REQUIRE( result.copied == 2 );
    REQUIRE( result.entries.size() == 2 );
    // Two DISTINCT delivered names — the folded key saw the collision and
    // disambiguated the second record instead of letting it overwrite the
    // first; both originals' bytes arrived intact.
    REQUIRE( result.entries[0].fileName != result.entries[1].fileName );
    REQUIRE( result.entries[0].fileName == "a.tif" );
    REQUIRE( result.entries[1].fileName == "asset-case-2-A.tif" );
    REQUIRE( fs::file_size( dest / result.entries[0].fileName ) == 512 );
    REQUIRE( fs::file_size( dest / result.entries[1].fileName ) == 768 );
}

// EN-06-F09: an Archived record whose (executionId, assetId) has NO row in
// the supplied ledger is a typed per-entry FAILURE — the old fall-through
// exported record.path directly, shipping bytes nobody vouched for.
TEST_CASE( "archived record without a ledger row refuses to export",
           "[outputs][export][w2-r11]" )
{
    QTemporaryDir tmp;
    REQUIRE( tmp.isValid() );
    // Source in a sibling directory: a destination overlapping a source
    // directory is refused (InvalidDestination) before any record is read.
    const fs::path sourceDir = fs::path( tmp.path().toStdString() ) / "cold";
    fs::create_directories( sourceDir );
    const fs::path source = sourceDir / "cold_copy.tif";
    writeBlob( source, 512 );
    sicnu::outputs::OutputRecord record =
        makeRecord( "exec-ledger", "asset-ledger", source, 512 );
    record.state = sicnu::outputs::OutputState::Archived;

    sicnu::outputs::ArchiveLedger emptyLedger; // structurally valid, no rows
    const fs::path dest = fs::path( tmp.path().toStdString() ) / "dest_ledger";
    sicnu::outputs::ExportOptions options;
    options.archiveLedger = &emptyLedger;

    const sicnu::outputs::ExportResult result =
        sicnu::outputs::exportOutputsToDirectory(
            std::vector<sicnu::outputs::OutputRecord>{ record },
            dest.string(), options );
    REQUIRE( result.status == sicnu::outputs::ExportStatus::Partial );
    REQUIRE( result.failed == 1 );
    REQUIRE( result.entries.size() == 1 );
    REQUIRE( result.entries[0].status == "failed" );
    REQUIRE( result.entries[0].error.find( "no ledger entry" ) != std::string::npos );
}
