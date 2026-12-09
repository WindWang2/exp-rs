// test_output_export_split_resume.cpp — Outputs management phase-2 (WP C):
// split-volume export (<name>.partNN + <name>.manifest.json with volume
// order, per-volume sha256, total size) and interrupted-export resume
// (already-written bytes validated by size + streamed sha256 prefix;
// mismatched parts restart as "resume-rejected"). Qt-free — same recipe as
// test_output_catalog (Catch2 + jsoncpp, framework TUs compiled directly).
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"

#include <QFile>
#include <QTemporaryDir>

#include <json/json.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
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

/// Writes `bytes` pseudo-random-but-deterministic bytes (LCG) to `path`.
std::string writeBlob( const fs::path &path, long long bytes, unsigned seed = 42 )
{
    std::string content;
    content.reserve( static_cast<size_t>( bytes ) );
    for ( long long i = 0; i < bytes; ++i )
    {
        seed = seed * 1103515245u + 12345u;
        content.push_back( static_cast<char>( ( seed >> 16 ) & 0xFF ) );
    }
    std::ofstream out( path, std::ios::binary );
    out.write( content.data(), static_cast<std::streamsize>( content.size() ) );
    return content;
}

std::string readFile( const fs::path &path )
{
    std::ifstream in( path, std::ios::binary );
    std::string content( ( std::istreambuf_iterator<char>( in ) ),
                         std::istreambuf_iterator<char>() );
    return content;
}

fs::path uniqueRoot()
{
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    return fs::temp_directory_path() / ( "exp-rs-split-" + std::to_string( tick ) );
}

sicnu::outputs::ExportOptions splitOptions( long long splitBytes, bool resume = false,
                                            std::function<bool()> shouldStop = nullptr )
{
    sicnu::outputs::ExportOptions options;
    options.splitSizeBytes = splitBytes;
    options.resume = resume;
    if ( shouldStop )
        options.shouldStop = shouldStop;
    return options;
}

} // namespace

TEST_CASE( "split export writes volumes + per-name manifest and reassembles bit-identically",
           "[outputs][output_export_split_resume]" )
{
    const fs::path root = uniqueRoot();
    fs::create_directories( root );
    const fs::path sourceDir = root / "src";
    fs::create_directories( sourceDir );
    const std::string content = writeBlob( sourceDir / "big.tif", 5 * 1024 * 1024 + 77 );

    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( { makeRecord( "task-1", "asset-1", sourceDir / "big.tif",
                                          static_cast<long long>( content.size() ) ) } );
    const sicnu::outputs::OutputRecord record = catalog.records().front();

    const fs::path dest = root / "out";
    const sicnu::outputs::ExportResult result = sicnu::outputs::exportOutputsToDirectory(
        { record }, dest.string(), splitOptions( 1024 * 1024 ) );
    REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
    REQUIRE( result.copied == 1 );

    // Volume naming per GOAL autonomy default 1: <name>.partNN.
    // 5 MiB + 77 bytes at 1 MiB parts → 6 volumes (the last one 77 bytes).
    const fs::path vol1 = dest / "big.tif.part01";
    REQUIRE( fs::file_size( vol1 ) == 1024 * 1024 );
    REQUIRE( fs::file_size( dest / "big.tif.part06" ) == 77 );
    REQUIRE_FALSE( fs::exists( dest / "big.tif.part07" ) );
    REQUIRE_FALSE( fs::exists( dest / "big.tif" ) ); // no plain file in split mode

    // Per-name manifest: schema, volume order, per-volume sha256, total size.
    const auto manifest = sicnu::outputs::parseSplitManifestJson(
        readFile( dest / "big.tif.manifest.json" ) );
    REQUIRE( manifest.has_value() );
    REQUIRE( manifest->schema == "sicnu.output-split-manifest/1" );
    REQUIRE( manifest->name == "big.tif" );
    REQUIRE( manifest->totalBytes == static_cast<long long>( content.size() ) );
    REQUIRE( manifest->parts.size() == 6 );
    for ( size_t i = 0; i < manifest->parts.size(); ++i )
    {
        REQUIRE( manifest->parts[i].index == static_cast<int>( i + 1 ) );
        REQUIRE( manifest->parts[i].sha256 ==
                 sicnu::outputs::sha256HexFile( ( dest / manifest->parts[i].file ).string() ) );
    }

    // Reassembly is bit-identical to the source.
    std::string reassembled;
    for ( const auto &part : manifest->parts )
        reassembled += readFile( dest / part.file );
    REQUIRE( reassembled == content );
    REQUIRE( sicnu::outputs::sha256HexBytes( reassembled.data(), reassembled.size() ) ==
             sicnu::outputs::sha256HexBytes( content.data(), content.size() ) );

    // The run manifest carries the volume manifest reference and the tree
    // verifies (volume-aware).
    const std::string verifyError = sicnu::outputs::verifyExportedTree( result.manifestPath );
    INFO( verifyError );
    REQUIRE( verifyError.empty() );
    fs::remove_all( root );
}

TEST_CASE( "a file smaller than the split size still exports as one volume",
           "[outputs][output_export_split_resume]" )
{
    const fs::path root = uniqueRoot();
    fs::create_directories( root / "src" );
    const std::string content = writeBlob( root / "src" / "small.tif", 4096 );
    sicnu::outputs::OutputRecord record =
        makeRecord( "task-1", "asset-1", root / "src" / "small.tif", 4096 );

    const fs::path dest = root / "out";
    const sicnu::outputs::ExportResult result = sicnu::outputs::exportOutputsToDirectory(
        { record }, dest.string(), splitOptions( 1024 * 1024 ) );
    REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
    REQUIRE( fs::file_size( dest / "small.tif.part01" ) == 4096 );
    const auto manifest = sicnu::outputs::parseSplitManifestJson(
        readFile( dest / "small.tif.manifest.json" ) );
    REQUIRE( manifest.has_value() );
    REQUIRE( manifest->parts.size() == 1 );
    REQUIRE( readFile( dest / "small.tif.part01" ) == content );
    fs::remove_all( root );
}

TEST_CASE( "cancellation between volumes leaves complete volumes; resume finishes the run",
           "[outputs][output_export_split_resume]" )
{
    const fs::path root = uniqueRoot();
    fs::create_directories( root / "src" );
    const std::string content = writeBlob( root / "src" / "big.tif", 4 * 1024 * 1024 );
    sicnu::outputs::OutputRecord record =
        makeRecord( "task-1", "asset-1", root / "src" / "big.tif", 4 * 1024 * 1024 );

    const fs::path dest = root / "out";
    // Cancel after the first volume completes.
    int volumesCopied = 0;
    sicnu::outputs::ExportOptions options =
        splitOptions( 1024 * 1024, false, [&volumesCopied]() { return ++volumesCopied > 1; } );
    const sicnu::outputs::ExportResult interrupted =
        sicnu::outputs::exportOutputsToDirectory( { record }, dest.string(), options );
    REQUIRE( interrupted.status == sicnu::outputs::ExportStatus::Partial );
    REQUIRE( interrupted.copied == 0 );
    // Destination not created, staging retained with complete volumes.
    REQUIRE_FALSE( fs::exists( dest ) );

    const sicnu::outputs::ExportResult resumed = sicnu::outputs::exportOutputsToDirectory(
        { record }, dest.string(), splitOptions( 1024 * 1024, /*resume=*/true ) );
    REQUIRE( resumed.status == sicnu::outputs::ExportStatus::Success );
    REQUIRE( resumed.resumedParts >= 1 ); // the first volume was reused
    REQUIRE( resumed.notes.empty() );     // nothing needed rejection

    std::string reassembled;
    for ( int i = 1; i <= 4; ++i )
    {
        char name[32];
        std::snprintf( name, sizeof( name ), "big.tif.part%02d", i );
        reassembled += readFile( dest / name );
    }
    REQUIRE( reassembled == content );
    fs::remove_all( root );
}

TEST_CASE( "resume validates already-written bytes; a corrupted part is restartd as resume-rejected",
           "[outputs][output_export_split_resume]" )
{
    const fs::path root = uniqueRoot();
    fs::create_directories( root / "src" );
    const std::string content = writeBlob( root / "src" / "big.tif", 3 * 1024 * 1024 );
    sicnu::outputs::OutputRecord record =
        makeRecord( "task-1", "asset-1", root / "src" / "big.tif", 3 * 1024 * 1024 );

    const fs::path dest = root / "out";
    // Interrupt after volume 1 (same trick as above).
    int volumesCopied = 0;
    sicnu::outputs::ExportOptions stopper =
        splitOptions( 1024 * 1024, false, [&volumesCopied]() { return ++volumesCopied > 1; } );
    sicnu::outputs::exportOutputsToDirectory( { record }, dest.string(), stopper );

    // Corrupt the retained staging volume: flip one byte.
    fs::path staging;
    for ( const auto &entry : fs::directory_iterator( root ) )
        if ( entry.path().filename().string().rfind( ".exp-rs-export-", 0 ) == 0 )
            staging = entry.path();
    REQUIRE( !staging.empty() );
    const fs::path part1 = staging / "big.tif.part01";
    {
        std::string bytes = readFile( part1 );
        REQUIRE( !bytes.empty() );
        bytes[0] = static_cast<char>( bytes[0] ^ 0xFF );
        std::ofstream out( part1, std::ios::binary | std::ios::trunc );
        out.write( bytes.data(), static_cast<std::streamsize>( bytes.size() ) );
    }

    const sicnu::outputs::ExportResult resumed = sicnu::outputs::exportOutputsToDirectory(
        { record }, dest.string(), splitOptions( 1024 * 1024, /*resume=*/true ) );
    REQUIRE( resumed.status == sicnu::outputs::ExportStatus::Success );
    REQUIRE( resumed.rejectedParts == 1 );
    bool sawResumeRejected = false;
    for ( const std::string &note : resumed.notes )
        if ( note.find( "resume-rejected" ) != std::string::npos )
            sawResumeRejected = true;
    REQUIRE( sawResumeRejected );

    // Despite the rejection the reassembled tree is bit-identical.
    std::string reassembled;
    for ( int i = 1; i <= 3; ++i )
    {
        char name[32];
        std::snprintf( name, sizeof( name ), "big.tif.part%02d", i );
        reassembled += readFile( dest / name );
    }
    REQUIRE( reassembled == content );
    fs::remove_all( root );
}

TEST_CASE( "a source that changed between the interruption and the resume restarts cleanly",
           "[outputs][output_export_split_resume]" )
{
    const fs::path root = uniqueRoot();
    fs::create_directories( root / "src" );
    const std::string original = writeBlob( root / "src" / "big.tif", 2 * 1024 * 1024, 7 );
    sicnu::outputs::OutputRecord record =
        makeRecord( "task-1", "asset-1", root / "src" / "big.tif", 2 * 1024 * 1024 );

    const fs::path dest = root / "out";
    int volumesCopied = 0;
    sicnu::outputs::ExportOptions stopper =
        splitOptions( 1024 * 1024, false, [&volumesCopied]() { return ++volumesCopied > 1; } );
    sicnu::outputs::exportOutputsToDirectory( { record }, dest.string(), stopper );

    // The source grows under the same path (an external-content event).
    writeBlob( root / "src" / "big.tif", 2 * 1024 * 1024 + 11, 9 );
    record.sizeBytes = 2 * 1024 * 1024 + 11;

    const sicnu::outputs::ExportResult resumed = sicnu::outputs::exportOutputsToDirectory(
        { record }, dest.string(), splitOptions( 1024 * 1024, /*resume=*/true ) );
    REQUIRE( resumed.status == sicnu::outputs::ExportStatus::Success );
    REQUIRE( resumed.rejectedParts >= 1 );

    std::string reassembled;
    for ( int i = 1; i <= 3; ++i )
    {
        char name[32];
        std::snprintf( name, sizeof( name ), "big.tif.part%02d", i );
        reassembled += readFile( dest / name );
    }
    REQUIRE( reassembled == readFile( root / "src" / "big.tif" ) );
    fs::remove_all( root );
}

TEST_CASE( "invalid split sizes refuse closed", "[outputs][output_export_split_resume]" )
{
    const fs::path root = uniqueRoot();
    fs::create_directories( root / "src" );
    writeBlob( root / "src" / "f.tif", 10 );
    sicnu::outputs::OutputRecord record =
        makeRecord( "task-1", "asset-1", root / "src" / "f.tif", 10 );

    sicnu::outputs::ExportOptions bad = splitOptions( -1 );
    const sicnu::outputs::ExportResult result =
        sicnu::outputs::exportOutputsToDirectory( { record }, ( root / "out" ).string(), bad );
    REQUIRE( result.status == sicnu::outputs::ExportStatus::InvalidDestination );
    REQUIRE( result.error.find( "split size" ) != std::string::npos );
    REQUIRE_FALSE( fs::exists( root / "out" ) );
    fs::remove_all( root );
}

TEST_CASE( "pathological split sizes and crafted volume manifests are refused",
           "[outputs][output_export_split_resume]" )
{
    const fs::path root = uniqueRoot();
    fs::create_directories( root / "src" );
    // 200 KB at 1-byte parts would be 200,000 volumes — over the ordinal
    // bound every manifest consumer assumes (100,000).
    const std::string content = writeBlob( root / "src" / "many.tif", 200 * 1024 );
    sicnu::outputs::OutputRecord record =
        makeRecord( "task-1", "asset-1", root / "src" / "many.tif", static_cast<long long>( content.size() ) );
    const sicnu::outputs::ExportResult refused = sicnu::outputs::exportOutputsToDirectory(
        { record }, ( root / "out" ).string(), splitOptions( 1 ) );
    REQUIRE( refused.status == sicnu::outputs::ExportStatus::Partial );
    REQUIRE( refused.entries.size() == 1 );
    REQUIRE( refused.entries[0].error.find( "100000" ) != std::string::npos );

    SECTION( "a crafted manifest with repeated volume indices fails verification" )
    {
        const fs::path sourceDir = root / "src2";
        fs::create_directories( sourceDir );
        const std::string body = writeBlob( sourceDir / "two.tif", 2 * 1024 * 1024 );
        sicnu::outputs::OutputRecord big =
            makeRecord( "task-1", "asset-2", sourceDir / "two.tif", static_cast<long long>( body.size() ) );
        const fs::path dest = root / "out2";
        const sicnu::outputs::ExportResult exported = sicnu::outputs::exportOutputsToDirectory(
            { big }, dest.string(), splitOptions( 1024 * 1024 ) );
        REQUIRE( exported.status == sicnu::outputs::ExportStatus::Success );

        // Rewrite the volume manifest with a duplicated entry (index 1 twice,
        // then 2) — order validation must refuse it even though every listed
        // part file exists and hashes correctly.
        const fs::path volumeManifest = dest / "two.tif.manifest.json";
        const std::string tampered = readFile( volumeManifest );
        {
            Json::Value root;
            Json::Reader reader;
            REQUIRE( reader.parse( tampered, root ) );
            Json::Value parts = root["parts"];
            REQUIRE( parts.isArray() );
            REQUIRE( parts.size() == 2 );
            Json::Value duplicate = parts[0];
            Json::Value malformed( Json::arrayValue );
            malformed.append( parts[0] ); // index 1
            malformed.append( duplicate ); // index 1 again
            root["parts"] = malformed;
            std::ofstream out( volumeManifest, std::ios::binary | std::ios::trunc );
            out << root;
        }
        const std::string mismatch = sicnu::outputs::verifyExportedTree( exported.manifestPath );
        REQUIRE( mismatch.find( "volume order invalid" ) != std::string::npos );
    }
    fs::remove_all( root );
}
