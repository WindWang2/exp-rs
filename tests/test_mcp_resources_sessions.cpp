// test_mcp_resources_sessions.cpp — Outputs management phase-3 (WP B):
// subscription session-key isolation. The completion gate asks for two
// proofs: dual instances never cross-talk, and one session's
// unsubscribe/drop leaves the other intact. Driven at two seams (same
// recipe as test_mcp_resources_subscribe.cpp):
//   • the McpServer adapter — per-instance generated session keys
//     (stdio-<pid>-<seq>, dual-instance collision guard), the
//     resources/subscribe|unsubscribe branches keyed by the CURRENT
//     connection (setResourcesSessionId is the multi-session transport
//     seam), the 64-cap per session, and scoped dropResourcesSession;
//   • the Qt-free core table — the same isolation facts without a server.
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>
#include <QVariant>
#include <QVariantMap>

#include "agent/mcp_resources.h"
#include "agent/mcp_server.h"

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_mcp_resources_sessions";
    static char *argv[] = { name, nullptr };
    if ( !QCoreApplication::instance() )
        new QCoreApplication( argc, argv );
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "mcp-resources-sessions" ) );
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

QVariantMap rpcRequest( const QString &method, const QVariantMap &params = QVariantMap() )
{
    QVariantMap req;
    req.insert( QStringLiteral( "jsonrpc" ), QStringLiteral( "2.0" ) );
    req.insert( QStringLiteral( "id" ), 42 );
    req.insert( QStringLiteral( "method" ), method );
    if ( !params.isEmpty() )
        req.insert( QStringLiteral( "params" ), params );
    return req;
}

/// Same subclass pattern as test_mcp_resources_subscribe.cpp: capture the
/// JSON-RPC outcomes instead of writing them to stdout.
class TestSessionServer : public McpServer
{
  public:
    TestSessionServer() : McpServer() {}

    bool gotResponse = false;
    int lastErrorCode = 0;
    QString lastErrorMessage;
    QVector<QPair<QString, QVariantMap>> notifications;

    void testHandleRequest( const QVariantMap &req ) { handleRequest( req ); }

  protected:
    void sendResponse( const QVariant &id, const QVariantMap &result ) override
    {
        Q_UNUSED( id )
        Q_UNUSED( result )
        gotResponse = true;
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

void initializeServer( TestSessionServer &server )
{
    server.testHandleRequest( rpcRequest( QStringLiteral( "initialize" ) ) );
}

void subscribeOk( TestSessionServer &server, const QString &uri )
{
    server.gotResponse = false;
    server.lastErrorCode = 0;
    QVariantMap params;
    params.insert( QStringLiteral( "uri" ), uri );
    server.testHandleRequest( rpcRequest( QStringLiteral( "resources/subscribe" ), params ) );
    REQUIRE( server.gotResponse );
    REQUIRE( server.lastErrorCode == 0 );
}

int updatedCount( const TestSessionServer &server )
{
    int n = 0;
    for ( const auto &entry : server.notifications )
        if ( entry.first == QStringLiteral( "notifications/resources/updated" ) )
            ++n;
    return n;
}

} // namespace

// ── Dual instances: distinct keys, no cross-talk ─────────────────────────

TEST_CASE( "dual server instances hold distinct session keys and never cross-notify",
           "[agent][mcp_resources_sessions]" )
{
    ensureApp();
    TestSessionServer serverA;
    TestSessionServer serverB;
    initializeServer( serverA );
    initializeServer( serverB );
    REQUIRE( serverA.resourcesSessionId() != serverB.resourcesSessionId() );
    REQUIRE( serverA.resourcesSessionId().startsWith( QLatin1String( "stdio-" ) ) );
    REQUIRE( serverB.resourcesSessionId().startsWith( QLatin1String( "stdio-" ) ) );

    // A subscribes to one execution; B holds no subscription.
    subscribeOk( serverA, QStringLiteral( "exp-rs://outputs/task-7" ) );

    const auto event = makeEvent( "task-7", "asset-1", "created" );
    serverA.notifyOutputEvent( event );
    REQUIRE( updatedCount( serverA ) == 1 );
    REQUIRE( serverB.notifications.isEmpty() );

    // B's own event loop: without subscriptions it notifies nobody — the
    // instances share neither table nor session key.
    serverB.notifyOutputEvent( event );
    REQUIRE( serverB.notifications.isEmpty() );
    REQUIRE( updatedCount( serverA ) == 1 );
}

// ── One server, two connections: isolation under key switching ───────────

TEST_CASE( "one session's unsubscribe and drop leave the other session intact",
           "[agent][mcp_resources_sessions]" )
{
    ensureApp();
    TestSessionServer server;
    initializeServer( server );
    const QString uri = QStringLiteral( "exp-rs://outputs/task-9/asset-2" );

    server.setResourcesSessionId( QStringLiteral( "session-A" ) );
    subscribeOk( server, uri );
    server.setResourcesSessionId( QStringLiteral( "session-B" ) );
    subscribeOk( server, uri );

    // B unsubscribes: A's entry must survive.
    server.gotResponse = false;
    server.lastErrorCode = 0;
    QVariantMap params;
    params.insert( QStringLiteral( "uri" ), uri );
    server.setResourcesSessionId( QStringLiteral( "session-B" ) );
    server.testHandleRequest( rpcRequest( QStringLiteral( "resources/unsubscribe" ), params ) );
    REQUIRE( server.gotResponse );
    REQUIRE( server.lastErrorCode == 0 );

    // A still receives events for the same uri.
    server.notifyOutputEvent( makeEvent( "task-9", "asset-2", "updated" ) );
    REQUIRE( updatedCount( server ) == 1 );

    // A unsubscribes its own entry — now the event notifies nobody.
    server.setResourcesSessionId( QStringLiteral( "session-A" ) );
    server.testHandleRequest( rpcRequest( QStringLiteral( "resources/unsubscribe" ), params ) );
    REQUIRE( server.gotResponse );
    REQUIRE( server.lastErrorCode == 0 );
    server.notifyOutputEvent( makeEvent( "task-9", "asset-2", "updated" ) );
    REQUIRE( updatedCount( server ) == 1 );

    // The scoped drop: A's session is already empty; dropping it must not
    // resurrect or remove anything of B's later subscriptions.
    server.setResourcesSessionId( QStringLiteral( "session-B" ) );
    subscribeOk( server, uri );
    server.setResourcesSessionId( QStringLiteral( "session-A" ) );
    // TE-08-F05: give A a LIVE subscription before dropping — previously A's
    // session was already empty, so making dropResourcesSession() a no-op
    // still passed! Prove A's subscription is live, drop it, prove it is gone.
    const QString uriA = QStringLiteral( "exp-rs://outputs/task-10/asset-3" );
    subscribeOk( server, uriA );
    server.notifyOutputEvent( makeEvent( "task-10", "asset-3", "updated" ) );
    REQUIRE( updatedCount( server ) == 2 ); // pre-drop: A's uriA delivered (1 old + 1)

    server.dropResourcesSession();
    server.notifyOutputEvent( makeEvent( "task-10", "asset-3", "updated" ) );
    REQUIRE( updatedCount( server ) == 2 ); // A's uriA must NOT deliver after drop

    server.notifyOutputEvent( makeEvent( "task-9", "asset-2", "updated" ) );
    REQUIRE( updatedCount( server ) == 3 ); // B's subscription still active (+1)
}

TEST_CASE( "the per-session cap is keyed by the current connection",
           "[agent][mcp_resources_sessions]" )
{
    ensureApp();
    TestSessionServer server;
    initializeServer( server );

    server.setResourcesSessionId( QStringLiteral( "session-A" ) );
    for ( int i = 0; i < sicnu::agent::kMaxSubscriptionsPerSession; ++i )
        subscribeOk( server, QStringLiteral( "exp-rs://outputs/task-cap-%1/asset-%2" ).arg( i ).arg( i ) );

    // The 65th subscription of session A refuses typed.
    server.gotResponse = false;
    server.lastErrorCode = 0;
    QVariantMap params;
    params.insert( QStringLiteral( "uri" ), QStringLiteral( "exp-rs://outputs/task-cap-x/asset-x" ) );
    server.testHandleRequest( rpcRequest( QStringLiteral( "resources/subscribe" ), params ) );
    REQUIRE( !server.gotResponse );
    REQUIRE( server.lastErrorCode == -32602 );
    REQUIRE( server.lastErrorMessage.contains( QLatin1String( "too many subscriptions" ) ) );

    // Session B is unaffected by A's cap.
    server.setResourcesSessionId( QStringLiteral( "session-B" ) );
    subscribeOk( server, QStringLiteral( "exp-rs://outputs/task-cap-x/asset-x" ) );
}

TEST_CASE( "destructor teardown drops only the instance's own session",
           "[agent][mcp_resources_sessions]" )
{
    ensureApp();
    // The destructor dropSession is scoped; a sibling instance's separate
    // table is untouched by construction — this pins that the destructor
    // path does not throw on an empty session and that a second instance
    // keeps notifying after the first dies.
    sicnu::agent::OutputResourceEvent event;
    {
        TestSessionServer server;
        initializeServer( server );
        subscribeOk( server, QStringLiteral( "exp-rs://outputs/task-3" ) );
        server.notifyOutputEvent( makeEvent( "task-3", "asset-1", "created" ) );
        event = makeEvent( "task-3", "asset-1", "created" );
        REQUIRE( updatedCount( server ) == 1 );
    }
    TestSessionServer survivor;
    initializeServer( survivor );
    survivor.notifyOutputEvent( event );
    REQUIRE( survivor.notifications.isEmpty() ); // separate table, no subscriptions
    subscribeOk( survivor, QStringLiteral( "exp-rs://outputs/task-3" ) );
    survivor.notifyOutputEvent( event );
    REQUIRE( updatedCount( survivor ) == 1 );
}

// ── Qt-free core: the same isolation facts on the table ──────────────────

TEST_CASE( "table: single-session unsubscribe does not affect the other session",
           "[agent][mcp_resources_sessions][core]" )
{
    using sicnu::agent::OutputSubscriptionTable;
    using sicnu::agent::OutputResourceEvent;

    OutputSubscriptionTable table;
    const std::string uri = "exp-rs://outputs/task-5/asset-7";
    REQUIRE( table.subscribe( "s1", uri ) );
    REQUIRE( table.subscribe( "s2", uri ) );
    REQUIRE( table.subscribe( "s2", "exp-rs://outputs/task-5" ) );

    OutputResourceEvent event;
    event.uri = uri;
    event.kind = "updated";
    event.executionId = "task-5";
    event.assetId = "asset-7";

    REQUIRE( table.hasSubscriberForEvent( event ) );
    REQUIRE( table.unsubscribe( "s1", uri ) );
    // s2 still matches exactly AND execution-level.
    REQUIRE( table.hasSubscriberForEvent( event ) );
    REQUIRE( table.subscriptionCount( "s2" ) == 2 );
    REQUIRE( table.subscriptionCount( "s1" ) == 0 );

    table.dropSession( "s2" );
    REQUIRE( table.subscriptionCount( "s2" ) == 0 );
    REQUIRE( !table.hasSubscriberForEvent( event ) );
    REQUIRE( table.size() == 0 );

    // Duplicate subscribe is idempotent per session; the 64-cap is per
    // session, so s3 is never blocked by another session's entries.
    REQUIRE( table.subscribe( "s3", uri ) );
    REQUIRE( table.subscribe( "s3", uri ) );
    REQUIRE( table.subscriptionCount( "s3" ) == 1 );
    for ( int i = 0; i < sicnu::agent::kMaxSubscriptionsPerSession - 1; ++i )
        REQUIRE( table.subscribe( "s3", "exp-rs://outputs/task-full-" + std::to_string( i ) ) );
    REQUIRE( !table.subscribe( "s3", "exp-rs://outputs/task-over/asset" ) );
    REQUIRE( table.subscribe( "s4", "exp-rs://outputs/task-over/asset" ) );
}
