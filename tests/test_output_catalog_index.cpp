// test_output_catalog_index.cpp — Outputs management phase-2 (WP B): the
// persistent reverse index (sicnu.output-index/1) over OutputCatalog —
// O(1) execution lookup, invalidation on mutation, stale fallback with
// same-frame rebuild, and the on-disk round trip. Qt-free (same recipe as
// test_output_catalog: Catch2 + jsoncpp, framework TUs compiled directly).
#include <catch2/catch_test_macros.hpp>

#include "processing/framework/output_catalog.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace
{

sicnu::outputs::OutputRecord makeRecord( const std::string &executionId,
                                         const std::string &assetId,
                                         long long completedAtMs,
                                         const std::string &kind = "raster" )
{
    sicnu::outputs::OutputRecord record;
    record.executionId = executionId;
    record.assetId = assetId;
    record.path = "/data/" + executionId + "/" + assetId;
    record.displayName = assetId;
    record.kind = kind;
    record.format = "GTiff";
    record.state = sicnu::outputs::OutputState::Committed;
    record.sizeBytes = 1024;
    record.completedAtMs = completedAtMs;
    return record;
}

std::vector<sicnu::outputs::OutputRecord> threeExecutions()
{
    return {
        makeRecord( "task-11", "asset-a", 3000 ),
        makeRecord( "task-11", "asset-b", 2000 ),
        makeRecord( "task-12", "asset-c", 1000 ),
    };
}

std::filesystem::path tempIndexPath( const char *tag )
{
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path() /
           ( "exp-rs-output-index-" + std::string( tag ) + "-" + std::to_string( tick ) + ".json" );
}

std::string readFileText( const std::filesystem::path &path )
{
    std::ifstream in( path );
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

} // namespace

TEST_CASE( "queryByExecution returns one execution's records in catalog order",
           "[outputs][output_catalog_index]" )
{
    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( threeExecutions() );

    const sicnu::outputs::OutputPage page = catalog.queryByExecution( "task-11", 100, 0 );
    REQUIRE( page.total == 2 );
    REQUIRE( page.records.size() == 2 );
    // Same ordering contract as query(): completedAtMs desc, assetId asc.
    REQUIRE( page.records[0].assetId == "asset-a" );
    REQUIRE( page.records[1].assetId == "asset-b" );
    REQUIRE_FALSE( page.indexStale );
    REQUIRE( page.nextCursor == 0 );
}

TEST_CASE( "queryByExecution paginates without reordering", "[outputs][output_catalog_index]" )
{
    sicnu::outputs::OutputCatalog catalog;
    std::vector<sicnu::outputs::OutputRecord> records;
    for ( int i = 0; i < 7; ++i )
        records.push_back( makeRecord( "task-1", "asset-" + std::to_string( i ), 7000 - i ) );
    catalog.replaceRecords( records );

    const sicnu::outputs::OutputPage first = catalog.queryByExecution( "task-1", 3, 0 );
    REQUIRE( first.total == 7 );
    REQUIRE( first.records.size() == 3 );
    REQUIRE( first.nextCursor == 3 );
    const sicnu::outputs::OutputPage second = catalog.queryByExecution( "task-1", 3, first.nextCursor );
    REQUIRE( second.records.size() == 3 );
    REQUIRE( second.nextCursor == 6 );
    const sicnu::outputs::OutputPage third = catalog.queryByExecution( "task-1", 3, second.nextCursor );
    REQUIRE( third.records.size() == 1 );
    REQUIRE( third.nextCursor == 0 );
    // No duplication across pages.
    REQUIRE( first.records[0].assetId != second.records[0].assetId );
    REQUIRE( third.records[0].assetId == "asset-6" );
}

TEST_CASE( "mutations invalidate the index and queries rebuild in the same frame",
           "[outputs][output_catalog_index]" )
{
    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( threeExecutions() );
    REQUIRE( catalog.queryByExecution( "task-11", 100, 0 ).total == 2 );

    SECTION( "removeRecords drops the discarded asset from the index" )
    {
        catalog.removeRecords( { { "task-11", "asset-a" } } );
        const sicnu::outputs::OutputPage page = catalog.queryByExecution( "task-11", 100, 0 );
        REQUIRE( page.total == 1 );
        REQUIRE( page.records[0].assetId == "asset-b" );
        REQUIRE_FALSE( page.indexStale );
    }
    SECTION( "addRecords extends the index" )
    {
        catalog.addRecords( { makeRecord( "task-12", "asset-d", 500 ) } );
        const sicnu::outputs::OutputPage page = catalog.queryByExecution( "task-12", 100, 0 );
        REQUIRE( page.total == 2 );
        REQUIRE( page.records[0].assetId == "asset-c" );
        REQUIRE( page.records[1].assetId == "asset-d" );
    }
    SECTION( "replaceRecords swaps the whole index" )
    {
        catalog.replaceRecords( { makeRecord( "task-13", "asset-e", 9000 ) } );
        REQUIRE( catalog.queryByExecution( "task-11", 100, 0 ).total == 0 );
        REQUIRE( catalog.queryByExecution( "task-13", 100, 0 ).total == 1 );
    }
    SECTION( "duplicate add keeps the first occurrence (existing contract)" )
    {
        catalog.addRecords( { makeRecord( "task-11", "asset-a", 9999 ) } );
        REQUIRE( catalog.queryByExecution( "task-11", 100, 0 ).total == 2 );
    }
}

TEST_CASE( "saveIndex writes sicnu.output-index/1 and loadIndex restores it",
           "[outputs][output_catalog_index]" )
{
    const auto path = tempIndexPath( "roundtrip" );
    {
        sicnu::outputs::OutputCatalog catalog;
        catalog.replaceRecords( threeExecutions() );
        REQUIRE( catalog.queryByExecution( "task-11", 100, 0 ).total == 2 );
        REQUIRE( catalog.saveIndex( path.string() ) );
    }
    // File shape per GOAL autonomy default 1: schema, builtAtMs (epoch ms),
    // entries executionId → assetIds[].
    {
        const std::string text = readFileText( path );
        const QJsonDocument doc = QJsonDocument::fromJson(
            QByteArray::fromStdString( text ) );
        REQUIRE( doc.isObject() );
        const QJsonObject root = doc.object();
        REQUIRE( root["schema"].toString() == "sicnu.output-index/1" );
        REQUIRE( root["builtAtMs"].toVariant().toLongLong() > 0 );
        const QJsonArray entries = root["entries"].toArray();
        REQUIRE( entries.size() == 2 );
    }
    SECTION( "a catalog holding the same snapshot adopts the index (fast path)" )
    {
        sicnu::outputs::OutputCatalog loaded;
        loaded.replaceRecords( threeExecutions() );
        REQUIRE( loaded.loadIndex( path.string() ) );
        REQUIRE( loaded.indexRecordCount() == 3 );
        const sicnu::outputs::OutputPage page = loaded.queryByExecution( "task-12", 100, 0 );
        REQUIRE( page.total == 1 );
        REQUIRE( page.records[0].assetId == "asset-c" );
        REQUIRE_FALSE( page.indexStale );
    }
    SECTION( "an empty catalog loads the mapping but holds no record values" )
    {
        // The index is a directory (execution → assetIds), not a record
        // store: without a record snapshot it answers empty pages and
        // reports stale so adapters know records must be collected.
        sicnu::outputs::OutputCatalog loaded;
        REQUIRE( loaded.loadIndex( path.string() ) );
        REQUIRE( loaded.indexRecordCount() == 3 );
        const sicnu::outputs::OutputPage page = loaded.queryByExecution( "task-12", 100, 0 );
        REQUIRE( page.total == 0 );
        REQUIRE( page.records.empty() );
        REQUIRE( page.indexStale );
    }
    std::filesystem::remove( path );
}

TEST_CASE( "missing or mismatched index file → stale fallback, same-frame rebuild",
           "[outputs][output_catalog_index]" )
{
    SECTION( "missing file" )
    {
        sicnu::outputs::OutputCatalog catalog;
        catalog.replaceRecords( threeExecutions() );
        REQUIRE_FALSE( catalog.loadIndex( tempIndexPath( "missing" ).string() ) );
        // Query still answers — via the linear fallback, marked stale — and
        // rebuilds the index in the same frame.
        const sicnu::outputs::OutputPage page = catalog.queryByExecution( "task-12", 100, 0 );
        REQUIRE( page.total == 1 );
        REQUIRE( page.indexStale );
        // Rebuilt: the following query is no longer stale.
        REQUIRE_FALSE( catalog.queryByExecution( "task-12", 100, 0 ).indexStale );
    }
    SECTION( "stale file (index does not match live records)" )
    {
        const auto path = tempIndexPath( "stale" );
        {
            sicnu::outputs::OutputCatalog persist;
            persist.replaceRecords( threeExecutions() );
            REQUIRE( persist.queryByExecution( "task-11", 100, 0 ).total == 2 );
            REQUIRE( persist.saveIndex( path.string() ) );
        }
        sicnu::outputs::OutputCatalog catalog;
        // Live records moved on since the file was written.
        catalog.replaceRecords( {
            makeRecord( "task-11", "asset-a", 3000 ),
            makeRecord( "task-14", "asset-f", 4000 ),
        } );
        REQUIRE_FALSE( catalog.loadIndex( path.string() ) ); // reported stale
        const sicnu::outputs::OutputPage page = catalog.queryByExecution( "task-14", 100, 0 );
        REQUIRE( page.total == 1 );
        REQUIRE( page.records[0].assetId == "asset-f" );
        REQUIRE( page.indexStale );
        REQUIRE_FALSE( catalog.queryByExecution( "task-14", 100, 0 ).indexStale );
        std::filesystem::remove( path );
    }
    SECTION( "malformed file is refused, not trusted" )
    {
        const auto path = tempIndexPath( "malformed" );
        {
            std::ofstream out( path );
            out << "{ not json at all";
        }
        sicnu::outputs::OutputCatalog catalog;
        catalog.replaceRecords( threeExecutions() );
        REQUIRE_FALSE( catalog.loadIndex( path.string() ) );
        REQUIRE( catalog.queryByExecution( "task-11", 100, 0 ).total == 2 );
        std::filesystem::remove( path );
    }
    SECTION( "foreign schema is refused" )
    {
        const auto path = tempIndexPath( "foreign" );
        {
            std::ofstream out( path );
            out << R"({"schema":"sicnu.output-index/999","builtAtMs":1,"entries":[]})";
        }
        sicnu::outputs::OutputCatalog catalog;
        catalog.replaceRecords( threeExecutions() );
        REQUIRE_FALSE( catalog.loadIndex( path.string() ) );
        std::filesystem::remove( path );
    }
}

TEST_CASE( "execution-filtered query() rides the index fast path",
           "[outputs][output_catalog_index]" )
{
    sicnu::outputs::OutputCatalog catalog;
    catalog.replaceRecords( threeExecutions() );
    REQUIRE( catalog.queryByExecution( "task-11", 100, 0 ).total == 2 ); // index built

    sicnu::outputs::OutputQuery query;
    query.executionId = "task-11";
    const sicnu::outputs::OutputPage page = catalog.query( query, 100, 0 );
    REQUIRE( page.total == 2 );
    REQUIRE( page.records[0].assetId == "asset-a" );
    REQUIRE_FALSE( page.indexStale );

    // Non-execution-only filters keep the linear path (no stale marking).
    sicnu::outputs::OutputQuery mixed = query;
    mixed.state = "committed";
    const sicnu::outputs::OutputPage mixedPage = catalog.query( mixed, 100, 0 );
    REQUIRE( mixedPage.total == 2 );
}

TEST_CASE( "index rebuild scales: 50,000 records rebuild well inside 5 s",
           "[outputs][output_catalog_index][scale]" )
{
    sicnu::outputs::OutputCatalog catalog;
    std::vector<sicnu::outputs::OutputRecord> records;
    records.reserve( 50000 );
    for ( int i = 0; i < 50000; ++i )
        records.push_back( makeRecord( "task-" + std::to_string( i / 10 ),
                                       "asset-" + std::to_string( i ),
                                       1000000 - i ) );
    const auto start = std::chrono::steady_clock::now();
    catalog.replaceRecords( records );
    const sicnu::outputs::OutputPage page = catalog.queryByExecution( "task-0", 100, 0 );
    const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                               std::chrono::steady_clock::now() - start )
                               .count();
    REQUIRE( page.total == 10 );
    REQUIRE( elapsedMs < 5000 );
}
