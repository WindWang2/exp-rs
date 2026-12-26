// test_notification_store.cpp — GOAL 02 WP-A: `sicnu.notification/1` store
// semantics: append/list round trip across the four alert sources, the
// 250 ms merge window (latest occurrence wins, same id), acknowledge /
// acknowledge-all / clear-acknowledged, the 1,000-record rolling cap
// (oldest acknowledged dropped first), persistence across reopen and the
// memory-only fallback when no governance DB is open.
#include <thread>
#include <atomic>
#include <catch2/catch_test_macros.hpp>

#include "app/notification_store.h"

#include <json/json.h>

#include "platform/portable.h"

#include <filesystem>
#include <string>
#include <vector>

namespace
{

int g_dbCounter = 0;

std::string uniqueDbPath()
{
    return ( std::filesystem::temp_directory_path()
             / ( "sicnu-notification-test-"
                 + std::to_string( sicnu::portable::pid() ) + "-"
                 + std::to_string( g_dbCounter++ ) + ".db" ) )
        .string();
}

} // namespace

TEST_CASE( "append and list round trip across the four alert sources",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    const long long idA = store.append( "observability", "warning",
                                        "GPU session pool usage high",
                                        "usage 92% >= threshold 90%", 1000 );
    const long long idB = store.append( "data-doctor", "error",
                                        "Batch examination found failures",
                                        "2 of 5 inputs failed", 2000 );
    const long long idC = store.append( "retention", "info",
                                        "Retention dry-run plan ready",
                                        "3 purge candidates, 12 MiB", 3000 );
    const long long idD = store.append( "task-center", "error",
                                        "Task failed", "rs:pca exited 3", 4000 );
    REQUIRE( idA != idB );
    REQUIRE( idB != idC );
    REQUIRE( idC != idD );

    const std::vector<sicnu::app::NotificationRecord> rows = store.list( {} );
    REQUIRE( rows.size() == 4 );
    // newest first
    REQUIRE( rows[0].id == idD );
    REQUIRE( rows[3].id == idA );

    const sicnu::app::NotificationRecord &row = rows[2]; // third newest
    REQUIRE( row.id == idB );
    REQUIRE( row.source == "data-doctor" );
    REQUIRE( row.severity == "error" );
    REQUIRE( row.title == "Batch examination found failures" );
    REQUIRE( row.detail == "2 of 5 inputs failed" );
    REQUIRE( row.createdAtMs == 2000 );
    REQUIRE( row.acknowledgedAtMs == 0 );
}

TEST_CASE( "record JSON carries exactly the sicnu.notification/1 fields",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    store.append( "retention", "info", "title-x", "detail-y", 7788 );
    REQUIRE( store.list( {} ).size() == 1 );

    const Json::Value json = store.list( {} ).front().toJson();
    REQUIRE( json.isMember( "id" ) );
    REQUIRE( json.isMember( "source" ) );
    REQUIRE( json.isMember( "severity" ) );
    REQUIRE( json.isMember( "title" ) );
    REQUIRE( json.isMember( "detail" ) );
    REQUIRE( json.isMember( "createdAtMs" ) );
    REQUIRE( json.isMember( "acknowledgedAtMs" ) );
    REQUIRE( json.size() == 7 );
    REQUIRE( json["source"].asString() == "retention" );
    REQUIRE( json["severity"].asString() == "info" );
    REQUIRE( json["title"].asString() == "title-x" );
    REQUIRE( json["detail"].asString() == "detail-y" );
    REQUIRE( json["createdAtMs"].asInt64() == 7788 );
    REQUIRE( json["acknowledgedAtMs"].asInt64() == 0 );
    REQUIRE( sicnu::app::NotificationStore::kSchema == "sicnu.notification/1" );
}

TEST_CASE( "merge window collapses identical alerts within 250 ms (latest wins)",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    const long long id1 = store.append( "observability", "warning",
                                        "GPU session pool usage high", "90%", 1000 );
    // 249 ms later, same source+severity+title → collapse onto the same row
    const long long id2 = store.append( "observability", "warning",
                                        "GPU session pool usage high", "95%", 1249 );
    REQUIRE( id2 == id1 );
    std::vector<sicnu::app::NotificationRecord> rows = store.list( {} );
    REQUIRE( rows.size() == 1 );
    // merged row accumulates the distinct occurrences (review R2-7):
    // createdAt reflects the latest, detail keeps both messages bounded.
    REQUIRE( rows[0].createdAtMs == 1249 );
    REQUIRE( rows[0].detail.find( "90%" ) != std::string::npos );
    REQUIRE( rows[0].detail.find( "95%" ) != std::string::npos );

    // 2 ms past the window from the latest occurrence → a new row
    const long long id3 = store.append( "observability", "warning",
                                        "GPU session pool usage high", "98%", 1500 );
    REQUIRE( id3 != id1 );
    REQUIRE( store.list( {} ).size() == 2 );

    // a different severity never merges
    const long long id4 = store.append( "observability", "error",
                                        "GPU session pool usage high", "99%", 1550 );
    REQUIRE( id4 != id3 );
    REQUIRE( store.list( {} ).size() == 3 );
}

TEST_CASE( "acknowledge, acknowledgeAll(beforeMs) and clearAcknowledged",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    const long long idA = store.append( "observability", "warning", "t-a", "d", 1000 );
    const long long idB = store.append( "data-doctor", "error", "t-b", "d", 2000 );
    const long long idC = store.append( "task-center", "error", "t-c", "d", 3000 );

    REQUIRE( store.acknowledge( { idA }, 5000 ) );
    std::vector<sicnu::app::NotificationRecord> unack = store.list( { .unacknowledgedOnly = true } );
    REQUIRE( unack.size() == 2 );

    // acknowledge everything created at or before 2500 ms (A already done,
    // B joins; C at 3000 stays open)
    REQUIRE( store.acknowledgeAll( 2500 ) == 1 );
    unack = store.list( { .unacknowledgedOnly = true } );
    REQUIRE( unack.size() == 1 );
    REQUIRE( unack[0].id == idC );

    const auto counts = store.counts();
    REQUIRE( counts.total == 3 );
    REQUIRE( counts.unacknowledged == 1 );

    REQUIRE( store.clearAcknowledged() == 2 );
    const std::vector<sicnu::app::NotificationRecord> rows = store.list( {} );
    REQUIRE( rows.size() == 1 );
    REQUIRE( rows[0].id == idC );
    REQUIRE( rows[0].acknowledgedAtMs == 0 );
}

TEST_CASE( "rolling cap keeps 1000 records, dropping oldest acknowledged first",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    // 600 acknowledged task-center alerts (oldest)
    for ( int i = 0; i < 600; ++i )
    {
        const long long id = store.append( "task-center", "error",
                                           std::string( "t" ) + std::to_string( i ),
                                           "d", 1000 + i );
        REQUIRE( store.acknowledge( { id }, 5000 ) );
    }
    // 500 unacknowledged observability alerts (newer)
    for ( int i = 0; i < 500; ++i )
        store.append( "observability", "warning",
                      std::string( "u" ) + std::to_string( i ), "d", 10000 + i );

    const auto counts = store.counts();
    REQUIRE( counts.total == 1000 );
    // the 100 oldest acknowledged records were dropped
    REQUIRE( store.list( { .sources = { "task-center" } } ).size() == 500 );
    REQUIRE( store.list( { .sources = { "observability" } } ).size() == 500 );
    sicnu::app::NotificationFilter newest;
    newest.sources = { "task-center" };
    newest.limit = 1;
    REQUIRE( store.list( newest )[0].title == "t599" );

    // pushing 50 more unacknowledged records drops the next-oldest acknowledged
    for ( int i = 0; i < 50; ++i )
        store.append( "retention", "info",
                      std::string( "r" ) + std::to_string( i ), "d", 20000 + i );
    REQUIRE( store.counts().total == 1000 );
    REQUIRE( store.list( { .sources = { "task-center" } } ).size() == 450 );
    REQUIRE( store.list( { .sources = { "retention" } } ).size() == 50 );
}

TEST_CASE( "all-unacknowledged overflow drops the oldest records",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    // created timestamps start at 1 — 0 is reserved as "wall-clock now"
    for ( int i = 0; i < 1050; ++i )
        store.append( "observability", "warning",
                      std::string( "u" ) + std::to_string( i ), "d", i + 1 );
    REQUIRE( store.counts().total == 1000 );
    const std::vector<sicnu::app::NotificationRecord> rows = store.list( {} );
    REQUIRE( rows.front().title == "u1049" ); // newest first
    REQUIRE( rows.back().title == "u50" );    // u0..u49 dropped
}

TEST_CASE( "history persists across reopen of the same governance DB",
           "[notifications][store]" )
{
    const std::string path = uniqueDbPath();
    {
        sicnu::app::NotificationStore store;
        REQUIRE( store.open( path ) );
        REQUIRE_FALSE( store.memoryOnly() );
        store.append( "task-center", "error", "persisted", "d", 4242 );
    }
    {
        sicnu::app::NotificationStore store;
        REQUIRE( store.open( path ) );
        const std::vector<sicnu::app::NotificationRecord> rows = store.list( {} );
        REQUIRE( rows.size() == 1 );
        REQUIRE( rows[0].title == "persisted" );
        REQUIRE( rows[0].createdAtMs == 4242 );
        // acknowledged state persists too
        REQUIRE( store.acknowledgeAll( 99999 ) == 1 );
    }
    {
        sicnu::app::NotificationStore store;
        REQUIRE( store.open( path ) );
        REQUIRE( store.counts().unacknowledged == 0 );
        REQUIRE( store.counts().total == 1 );
    }
    std::filesystem::remove( path );
}

TEST_CASE( "memory-only fallback when no DB is open (or open fails)",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore fresh;
    REQUIRE( fresh.memoryOnly() );
    fresh.append( "task-center", "error", "volatile", "d", 123 );
    REQUIRE( fresh.list( {} ).size() == 1 );
    REQUIRE( fresh.acknowledgeAll( 999 ) == 1 );
    REQUIRE( fresh.clearAcknowledged() == 1 );
    REQUIRE( fresh.counts().total == 0 );

    sicnu::app::NotificationStore failed;
    REQUIRE_FALSE( failed.open( "/nonexistent-dir/sicnu-notification/x.db" ) );
    REQUIRE( failed.memoryOnly() );
    failed.append( "observability", "warning", "still works", "d", 1 );
    REQUIRE( failed.list( {} ).size() == 1 );
}

TEST_CASE( "filters combine source, severity, unacknowledged and limit",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    store.append( "observability", "warning", "o-w", "d", 1000 );
    store.append( "observability", "error", "o-e", "d", 2000 );
    store.append( "data-doctor", "error", "d-e", "d", 3000 );
    store.append( "task-center", "error", "t-e", "d", 4000 );

    REQUIRE( store.list( { .sources = { "observability" } } ).size() == 2 );
    REQUIRE( store.list( { .severities = { "error" } } ).size() == 3 );
    REQUIRE( store.list( { .sources = { "observability", "task-center" } } ).size() == 3 );
    sicnu::app::NotificationFilter filter;
    filter.sources = { "observability" };
    filter.severities = { "error" };
    REQUIRE( store.list( filter ).size() == 1 );
    REQUIRE( store.list( filter ).front().title == "o-e" );

    const long long id = store.list( {} ).front().id;
    REQUIRE( store.acknowledge( { id }, 9000 ) );
    sicnu::app::NotificationFilter limited;
    limited.limit = 2;
    REQUIRE( store.list( limited ).size() == 2 );
    sicnu::app::NotificationFilter unack;
    unack.unacknowledgedOnly = true;
    REQUIRE( store.list( unack ).size() == 3 );
}

TEST_CASE( "instance() is a process-wide singleton", "[notifications][store]" )
{
    // TE-09-F11: &instance() == &instance() is an identity tautology; observe
    // from two independent threads and compare with the main-thread instance.
    std::atomic<const void *> pA{ nullptr }, pB{ nullptr };
    std::thread t1( [&pA] { pA.store( &sicnu::app::NotificationStore::instance() ); } );
    std::thread t2( [&pB] { pB.store( &sicnu::app::NotificationStore::instance() ); } );
    t1.join();
    t2.join();
    const void *mainPtr = &sicnu::app::NotificationStore::instance();
    REQUIRE( pA.load() != nullptr );
    REQUIRE( pA.load() == pB.load() );
    REQUIRE( pA.load() == mainPtr );
}

TEST_CASE( "createdAtMs = 0 means wall-clock now", "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    const long long before = sicnu::app::notificationNowMs();
    const long long id = store.append( "observability", "warning", "now", "d", 0 );
    const long long after = sicnu::app::notificationNowMs();
    const std::vector<sicnu::app::NotificationRecord> rows = store.list( {} );
    REQUIRE( rows.size() == 1 );
    REQUIRE( rows[0].id == id );
    REQUIRE( rows[0].createdAtMs >= before );
    REQUIRE( rows[0].createdAtMs <= after );
}

TEST_CASE( "merge guards: acknowledged rows and backwards times never merge",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    const long long id = store.append( "task-center", "error", "t", "first", 1000 );
    REQUIRE( store.acknowledge( { id }, 1500 ) );
    // a new occurrence within the window must land as a NEW visible row,
    // not resurrect the acknowledged one (review R2-11)
    const long long id2 = store.append( "task-center", "error", "t", "again", 1200 );
    REQUIRE( id2 != id );
    REQUIRE( store.counts().total == 2 );
    REQUIRE( store.counts().unacknowledged == 1 );

    // a backwards write must not rewind the newest row (review R2-11)
    sicnu::app::NotificationStore store2;
    store2.append( "task-center", "error", "t", "newest", 5000 );
    const long long older = store2.append( "task-center", "error", "t", "older", 4800 );
    REQUIRE( store2.list( {} ).size() == 2 );
    REQUIRE( store2.list( {} ).front().createdAtMs == 5000 );
    REQUIRE( older != store2.list( {} ).front().id );
}

TEST_CASE( "merge accumulates distinct details within a bounded budget",
           "[notifications][store]" )
{
    sicnu::app::NotificationStore store;
    const long long id = store.append( "task-center", "error", "t", "first", 1000 );
    store.append( "task-center", "error", "t", "second", 1100 );
    const auto rows = store.list( {} );
    REQUIRE( rows.size() == 1 );
    REQUIRE( rows[0].id == id );
    // both distinct messages survive (review R2-7)
    REQUIRE( rows[0].detail.find( "first" ) != std::string::npos );
    REQUIRE( rows[0].detail.find( "second" ) != std::string::npos );
    // repeats of an already-recorded message do not grow the detail
    const std::string detailBefore = store.list( {} )[0].detail;
    store.append( "task-center", "error", "t", "second", 1200 );
    REQUIRE( store.list( {} )[0].detail == detailBefore );
}
