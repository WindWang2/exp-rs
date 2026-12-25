// JSON I/O defense-in-depth (#2862): parse equivalence + depth-bomb typed
// rejection for the processing-module CharReaderBuilder sites migrated to
// sicnu::jsonio::parseBounded. OutputCatalog::loadIndex documents its own
// contract as "must answer stale, never throw" — the depth-bomb case pins
// exactly that.
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/output_catalog.h"

#include <QtGlobal>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{

sicnu::outputs::OutputRecord makeRecord( const std::string &executionId, const std::string &assetId,
                                        qint64 completedAtMs )
{
    sicnu::outputs::OutputRecord record;
    record.executionId = executionId;
    record.assetId = assetId;
    record.path = "/data/" + executionId + "/" + assetId;
    record.displayName = assetId;
    record.kind = "raster";
    record.format = "GTiff";
    record.state = sicnu::outputs::OutputState::Committed;
    record.sizeBytes = 1024;
    record.completedAtMs = completedAtMs;
    return record;
}

std::filesystem::path tempPath( const char *tag )
{
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           ( "exp-rs-jsonio-sites-" + std::string( tag ) + "-" + std::to_string( tick ) + ".json" );
}

void writeFile( const std::filesystem::path &path, const std::string &text )
{
    std::ofstream out( path, std::ios::binary | std::ios::trunc );
    REQUIRE( static_cast<bool>( out ) );
    out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
}

std::string deepNestedArray( int depth )
{
    std::string text;
    for ( int i = 0; i < depth; ++i )
        text += '[';
    text += '1';
    for ( int i = 0; i < depth; ++i )
        text += ']';
    return text;
}

} // namespace

TEST_CASE( "loadIndex restores a saved index verbatim (parse equivalence through the round trip)",
           "[processing][jsonio_sites][output_catalog]" )
{
    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( { makeRecord( "task-11", "asset-a", 3000 ),
                              makeRecord( "task-12", "asset-c", 1000 ) } );
    const std::filesystem::path path = tempPath( "equivalence" );
    REQUIRE( catalog.saveIndex( path.string() ) );

    sicnu::outputs::OutputCatalog loaded;
    // The index is a directory over the record snapshot: adopting it requires
    // the same records in the loading catalog (test_output_catalog_index.cpp
    // "fast path" usage).
    loaded.replaceRecords( { makeRecord( "task-11", "asset-a", 3000 ),
                             makeRecord( "task-12", "asset-c", 1000 ) } );
    REQUIRE( loaded.loadIndex( path.string() ) );
    const sicnu::outputs::OutputPage page = loaded.queryByExecution( "task-11", 100, 0 );
    REQUIRE( page.total == 1 );
    REQUIRE( page.records.size() == 1 );
    REQUIRE( page.records[0].assetId == "asset-a" );
    std::error_code ignored;
    std::filesystem::remove( path, ignored );
}

TEST_CASE( "loadIndex answers stale (false) for a depth-bombed index and never throws",
           "[processing][jsonio_sites][output_catalog]" )
{
    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( { makeRecord( "task-11", "asset-a", 3000 ) } );
    const std::filesystem::path path = tempPath( "depthbomb" );
    writeFile( path, deepNestedArray( 500 ) );

    bool loaded = true;
    REQUIRE_NOTHROW( loaded = catalog.loadIndex( path.string() ) );
    REQUIRE_FALSE( loaded );
    std::error_code ignored;
    std::filesystem::remove( path, ignored );
}

TEST_CASE( "loadIndex answers stale (false) for a truncated index file",
           "[processing][jsonio_sites][output_catalog]" )
{
    sicnu::outputs::OutputCatalog catalog;
    const std::filesystem::path path = tempPath( "truncated" );
    writeFile( path, "{\"schema\": \"sicnu.output-index/1\", \"entries\": [ {\"executionId\"" );

    bool loaded = true;
    REQUIRE_NOTHROW( loaded = catalog.loadIndex( path.string() ) );
    REQUIRE_FALSE( loaded );
    std::error_code ignored;
    std::filesystem::remove( path, ignored );
}
