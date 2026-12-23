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
