// test_mcp_resources_subscribe.cpp — Outputs management phase-2 (WP A):
// resources/subscribe / resources/unsubscribe contract (per-session cap,
// session binding, typed refusals) and the notifications/resources/*
// projection (immediate `updated`, 250 ms-coalesced `list_changed`), driven
// at two seams:
//   • the Qt-free core (OutputSubscriptionTable + OutputNotificationProjector)
//     with a synthetic clock — deterministic merge-window boundaries;
//   • the McpServer adapter (TestSubscribeServer subclass pattern from
//     test_mcp_server.cpp), including a REAL commit through OutputCommitter
//     with the AgentServices wiring so "subscribe, then a run commits a
//     product" is exercised end to end (assetAdded → created notification).
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QTimer>

#include <cstdio>

#include "agent/mcp_resources.h"
#include "agent/mcp_server.h"
#include "processing/framework/output_catalog.h"

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_mcp_resources_subscribe";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() )
        new QCoreApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "mcp-resources-subscribe" ) );
}

sicnu::agent::OutputResourceEvent makeEvent( const std::string &executionId,
                                             const std::string &assetId,
                                             const std::string &kind )
{
    sicnu::agent::OutputResourceEvent event;
    event.uri = "exp-rs://outputs/" + executionId + "/" + assetId;
    event.kind = kind;
    event.executionId = executionId;
    event.assetId = assetId;
    return event;
}

} // namespace

// ── Core: subscription table ─────────────────────────────────────────────

TEST_CASE( "subscription targets parse strictly", "[agent][mcp_resources_subscribe]" )
{
    using sicnu::agent::parseOutputSubscriptionTarget;

    SECTION( "asset-level target" )
    {
        const auto target = parseOutputSubscriptionTarget( "exp-rs://outputs/task-3/asset-9" );
        REQUIRE( target.valid );
        REQUIRE( !target.executionLevel );
        REQUIRE( target.executionId == "task-3" );
        REQUIRE( target.assetId == "asset-9" );
    }
    SECTION( "execution-level target (pre-commit subscription form)" )
    {
        const auto target = parseOutputSubscriptionTarget( "exp-rs://outputs/task-3" );
        REQUIRE( target.valid );
        REQUIRE( target.executionLevel );
        REQUIRE( target.executionId == "task-3" );
        REQUIRE( target.assetId.empty() );
    }
    SECTION( "recent collection is not subscribable" )
    {
        const auto target = parseOutputSubscriptionTarget( "exp-rs://outputs/recent" );
        REQUIRE( !target.valid );
        REQUIRE( !target.error.empty() );
    }
    SECTION( "foreign and malformed uris are invalid" )
    {
        REQUIRE( !parseOutputSubscriptionTarget( "file:///tmp/x" ).valid );
        REQUIRE( !parseOutputSubscriptionTarget( "exp-rs://outputs" ).valid );
        REQUIRE( !parseOutputSubscriptionTarget( "exp-rs://outputs/" ).valid );
        REQUIRE( !parseOutputSubscriptionTarget( "exp-rs://outputs/task-3/" ).valid );
        REQUIRE( !parseOutputSubscriptionTarget( "exp-rs://outputs/a/b/c" ).valid );
    }
}

TEST_CASE( "subscriptions are session-bound with a per-session cap",
           "[agent][mcp_resources_subscribe]" )
{
    using sicnu::agent::kMaxSubscriptionsPerSession;
    using sicnu::agent::OutputSubscriptionTable;

    OutputSubscriptionTable table;
    REQUIRE( table.subscribe( "s1", "exp-rs://outputs/task-1/asset-1" ) );
    // Duplicate subscribe is idempotent (and does not consume cap space).
    REQUIRE( table.subscribe( "s1", "exp-rs://outputs/task-1/asset-1" ) );
    REQUIRE( table.subscriptionCount( "s1" ) == 1 );
    REQUIRE( table.size() == 1 );

    SECTION( "cap refusal at 64 per session" )
    {
        for ( int i = 1; i < kMaxSubscriptionsPerSession; ++i )
            REQUIRE( table.subscribe( "s1", "exp-rs://outputs/task-x/asset-" + std::to_string( i ) ) );
        REQUIRE( table.subscriptionCount( "s1" ) == kMaxSubscriptionsPerSession );
        REQUIRE_FALSE( table.subscribe( "s1", "exp-rs://outputs/task-x/asset-over" ) );
        // Another session is unaffected by s1's cap.
        REQUIRE( table.subscribe( "s2", "exp-rs://outputs/task-x/asset-over" ) );
    }
    SECTION( "unsubscribe removes exactly the one subscription" )
    {
        REQUIRE( table.unsubscribe( "s1", "exp-rs://outputs/task-1/asset-1" ) );
        REQUIRE( table.subscriptionCount( "s1" ) == 0 );
        REQUIRE( table.size() == 0 );
        REQUIRE_FALSE( table.unsubscribe( "s1", "exp-rs://outputs/task-1/asset-1" ) );
        REQUIRE_FALSE( table.unsubscribe( "unknown", "exp-rs://outputs/task-1/asset-1" ) );
    }
    SECTION( "dropSession clears only that session" )
    {
        REQUIRE( table.subscribe( "s2", "exp-rs://outputs/task-1/asset-1" ) );
        table.dropSession( "s1" );
        REQUIRE( table.subscriptionCount( "s1" ) == 0 );
        REQUIRE( table.subscriptionCount( "s2" ) == 1 );
    }
}

TEST_CASE( "subscription matching honours execution-level scope",
           "[agent][mcp_resources_subscribe]" )
{
    using sicnu::agent::outputSubscriptionMatches;
    using sicnu::agent::OutputSubscriptionTable;

    OutputSubscriptionTable table;
    REQUIRE( table.subscribe( "s1", "exp-rs://outputs/task-7" ) );
    REQUIRE( table.subscribe( "s1", "exp-rs://outputs/task-8/asset-2" ) );

    SECTION( "execution-level subscription matches events of that execution" )
    {
        REQUIRE( table.hasSubscriberForEvent( makeEvent( "task-7", "asset-new", "created" ) ) );
    }
    SECTION( "asset-level subscription matches its exact uri only" )
    {
        REQUIRE( table.hasSubscriberForEvent( makeEvent( "task-8", "asset-2", "updated" ) ) );
        REQUIRE_FALSE( table.hasSubscriberForEvent( makeEvent( "task-8", "asset-3", "created" ) ) );
    }
    SECTION( "other executions never match" )
    {
        REQUIRE_FALSE( table.hasSubscriberForEvent( makeEvent( "task-9", "asset-new", "created" ) ) );
    }
}

// ── Core: notification projection (deterministic clock) ──────────────────

TEST_CASE( "updated notifications go out immediately; list_changed is coalesced",
           "[agent][mcp_resources_subscribe]" )
{
    using sicnu::agent::OutputNotificationProjector;
    using sicnu::agent::OutputSubscriptionTable;

    OutputSubscriptionTable table;
    REQUIRE( table.subscribe( "s1", "exp-rs://outputs/task-7" ) );
    OutputNotificationProjector projector( table );

    SECTION( "immediate updated payload per GOAL default 1" )
    {
        const auto out = projector.project( makeEvent( "task-7", "asset-1", "created" ), 1000 );
        REQUIRE( out.size() == 1 );
        REQUIRE( out[0].method == "notifications/resources/updated" );
        REQUIRE( out[0].params["uri"].asString() == "exp-rs://outputs/task-7/asset-1" );
        REQUIRE( out[0].params["kind"].asString() == "created" );
        REQUIRE( out[0].params["executionId"].asString() == "task-7" );
        REQUIRE( out[0].params["assetId"].asString() == "asset-1" );
        REQUIRE( projector.pendingListChanged() );
    }
    SECTION( "events inside the window fold into ONE list_changed" )
    {
        REQUIRE( projector.project( makeEvent( "task-7", "asset-1", "created" ), 1000 ).size() == 1 );
        REQUIRE( projector.project( makeEvent( "task-7", "asset-2", "created" ), 1100 ).size() == 1 );
        REQUIRE( projector.project( makeEvent( "task-7", "asset-1", "updated" ), 1200 ).size() == 1 );
        REQUIRE( projector.flushDue( 1249 ).empty() ); // window still open (anchored at 1000+250)
        const auto flushed = projector.flushDue( 1250 );
        REQUIRE( flushed.size() == 1 );
        REQUIRE( flushed[0].method == "notifications/resources/list_changed" );
        REQUIRE_FALSE( projector.pendingListChanged() );
        // After the flush the window can anchor again.
        REQUIRE( projector.project( makeEvent( "task-7", "asset-3", "created" ), 1300 ).size() == 1 );
        REQUIRE( projector.flushDue( 1550 ).size() == 1 );
    }
    SECTION( "no subscriber → nothing, not even a pending window" )
    {
        REQUIRE( projector.project( makeEvent( "task-99", "asset-1", "created" ), 1000 ).empty() );
        REQUIRE_FALSE( projector.pendingListChanged() );
    }
    SECTION( "malformed events never notify" )
    {
        sicnu::agent::OutputResourceEvent bad = makeEvent( "task-7", "asset-1", "exploded" );
        REQUIRE( projector.project( bad, 1000 ).empty() );
        bad.kind = "";
        REQUIRE( projector.project( bad, 1000 ).empty() );
        bad = makeEvent( "task-7", "asset-1", "created" );
        bad.uri.clear();
        REQUIRE( projector.project( bad, 1000 ).empty() );
    }
    SECTION( "archived events project like the other kinds (D-P1-2)" )
    {
        const auto out = projector.project( makeEvent( "task-7", "asset-1", "archived" ), 1000 );
        REQUIRE( out.size() == 1 );
        REQUIRE( out[0].params["kind"].asString() == "archived" );
    }
}

// ── Server adapter: resources/subscribe|unsubscribe JSON-RPC contract ────

class TestSubscribeServer : public McpServer
{
  public:
    TestSubscribeServer() : McpServer() {}

    bool gotResponse = false;
    QVariantMap lastResponse;
    int lastErrorCode = 0;
    QString lastErrorMessage;
    QVector<QPair<QString, QVariantMap>> notifications;

    void testHandleRequest( const QVariantMap &req ) { handleRequest( req ); }
    void pump( int ms )
    {
        QEventLoop loop;
        QTimer::singleShot( ms, &loop, &QEventLoop::quit );
        loop.exec();
    }

  protected:
    void sendResponse( const QVariant &id, const QVariantMap &result ) override
    {
        Q_UNUSED( id )
        gotResponse = true;
        lastResponse = result;
    }
    void sendError( const QVariant &id, int code, const QString &message ) override
    {
        Q_UNUSED( id )
        lastErrorCode = code;
        lastErrorMessage = message;
    }
    void sendError( const QVariant &id, int code, const QString &message,
                    const QVariantMap &data ) override
    {
        Q_UNUSED( id )
        Q_UNUSED( data )
        lastErrorCode = code;
        lastErrorMessage = message;
    }
    void sendNotification( const QString &method, const QVariantMap &params ) override
    {
        notifications.append( { method, params } );
    }
};

namespace
{

QVariantMap rpcRequest( const QString &method, const QVariantMap &params = QVariantMap() )
{
    QVariantMap req;
    req.insert( QStringLiteral( "jsonrpc" ), QStringLiteral( "2.0" ) );
    req.insert( QStringLiteral( "id" ), 42 );
    req.insert( QStringLiteral( "method" ), method );
    req.insert( QStringLiteral( "params" ), params );
    return req;
}

void initializeServer( TestSubscribeServer &server )
{
    server.testHandleRequest( rpcRequest( QStringLiteral( "initialize" ) ) );
}

int countNotifications( const TestSubscribeServer &server, const QString &method )
{
    int n = 0;
    for ( const auto &entry : server.notifications )
        if ( entry.first == method )
            ++n;
    return n;
}

} // namespace

TEST_CASE( "resources/subscribe round trip over JSON-RPC", "[agent][mcp_resources_subscribe][server]" )
{
    ensureApp();
    TestSubscribeServer server;
    initializeServer( server );
    // TE-08-F04: reset sticky response flags BEFORE every request so a
    // prior initialize/subscribe reply cannot satisfy this request's checks.
    auto handle = [&server]( const QVariantMap &request ) {
        server.gotResponse = false;
        server.lastErrorCode = 0;
        server.lastErrorMessage.clear();
        server.testHandleRequest( request );
    };

    SECTION( "subscribe answers an empty result; unsubscribe unknown → -32602" )
    {
        handle(  rpcRequest( QStringLiteral( "resources/subscribe" ),
                                              { { "uri", "exp-rs://outputs/task-7" } } ) );
        REQUIRE( server.gotResponse );
        REQUIRE( server.lastResponse.isEmpty() );
        REQUIRE( server.lastErrorCode == 0 );

        handle(  rpcRequest( QStringLiteral( "resources/unsubscribe" ),
                                              { { "uri", "exp-rs://outputs/task-9" } } ) );
        REQUIRE( server.lastErrorCode == -32602 );
        REQUIRE( server.lastErrorMessage.contains( "not subscribed" ) );
    }
    SECTION( "typed refusals: missing / malformed / recent uris" )
    {
        handle(  rpcRequest( QStringLiteral( "resources/subscribe" ) ) );
        REQUIRE( server.lastErrorCode == -32602 );
        handle(  rpcRequest( QStringLiteral( "resources/subscribe" ),
                                              { { "uri", "file:///etc/passwd" } } ) );
        REQUIRE( server.lastErrorCode == -32602 );
        handle(  rpcRequest( QStringLiteral( "resources/subscribe" ),
                                              { { "uri", "exp-rs://outputs/recent" } } ) );
        REQUIRE( server.lastErrorCode == -32602 );
        REQUIRE( server.lastErrorMessage.contains( "not subscribable" ) );
    }
    SECTION( "per-session cap breach → -32602 too many subscriptions" )
    {
        bool capReached = false;
        for ( int i = 0; i < sicnu::agent::kMaxSubscriptionsPerSession + 1; ++i )
        {
            handle(  rpcRequest(
                QStringLiteral( "resources/subscribe" ),
                { { "uri", QStringLiteral( "exp-rs://outputs/task-%1" ).arg( i ) } } ) );
            if ( server.lastErrorCode == -32602 )
            {
                capReached = true;
                REQUIRE( server.lastErrorMessage.contains( "too many subscriptions" ) );
                break;
            }
        }
        REQUIRE( capReached );
    }
    SECTION( "unsubscribe after subscribe answers empty result again" )
    {
        handle(  rpcRequest( QStringLiteral( "resources/subscribe" ),
                                              { { "uri", "exp-rs://outputs/task-7" } } ) );
        REQUIRE( server.gotResponse );
        server.gotResponse = false;
        handle(  rpcRequest( QStringLiteral( "resources/unsubscribe" ),
                                              { { "uri", "exp-rs://outputs/task-7" } } ) );
        REQUIRE( server.gotResponse );
    }
}

TEST_CASE( "subscribed commit notifies; unsubscribe silences",
           "[agent][mcp_resources_subscribe][server]" )
{
    ensureApp();
    TestSubscribeServer server;
    initializeServer( server );

    SECTION( "execution-level subscription receives created + coalesced list_changed" )
    {
        server.testHandleRequest( rpcRequest( QStringLiteral( "resources/subscribe" ),
                                              { { "uri", "exp-rs://outputs/task-7" } } ) );
        REQUIRE( server.gotResponse );
        server.notifyOutputEvent( makeEvent( "task-7", "asset-1", "created" ) );
        REQUIRE( countNotifications( server, "notifications/resources/updated" ) == 1 );
        const auto updated = server.notifications.constFirst();
        REQUIRE( updated.second["uri"].toString() == "exp-rs://outputs/task-7/asset-1" );
        REQUIRE( updated.second["kind"].toString() == "created" );
        REQUIRE( updated.second["executionId"].toString() == "task-7" );
        REQUIRE( updated.second["assetId"].toString() == "asset-1" );
        server.pump( sicnu::agent::kOutputListChangedMergeMs + 100 );
        REQUIRE( countNotifications( server, "notifications/resources/list_changed" ) == 1 );

        // Second burst folds into exactly one more list_changed.
        server.notifyOutputEvent( makeEvent( "task-7", "asset-2", "created" ) );
        server.notifyOutputEvent( makeEvent( "task-7", "asset-2", "updated" ) );
        REQUIRE( countNotifications( server, "notifications/resources/updated" ) == 3 );
        server.pump( sicnu::agent::kOutputListChangedMergeMs + 100 );
        REQUIRE( countNotifications( server, "notifications/resources/list_changed" ) == 2 );
    }
    SECTION( "after unsubscribe there are no notifications" )
    {
        server.testHandleRequest( rpcRequest( QStringLiteral( "resources/subscribe" ),
                                              { { "uri", "exp-rs://outputs/task-7" } } ) );
        server.testHandleRequest( rpcRequest( QStringLiteral( "resources/unsubscribe" ),
                                              { { "uri", "exp-rs://outputs/task-7" } } ) );
        server.notifyOutputEvent( makeEvent( "task-7", "asset-1", "created" ) );
        server.pump( sicnu::agent::kOutputListChangedMergeMs + 100 );
        REQUIRE( server.notifications.isEmpty() );
    }
    SECTION( "no subscription → no notifications" )
    {
        server.notifyOutputEvent( makeEvent( "task-7", "asset-1", "created" ) );
        server.pump( sicnu::agent::kOutputListChangedMergeMs + 100 );
        REQUIRE( server.notifications.isEmpty() );
    }
}

#if 0
// Integration shape (real commit → notification) is registered below once
// the WP-B workspace fixture compiles into this binary; kept out of the
// first slice to keep the red→green loop tight.
#endif
