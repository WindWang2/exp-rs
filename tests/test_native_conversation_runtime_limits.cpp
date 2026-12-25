// tests/test_native_conversation_runtime_limits.cpp
// #2847: NativeConversationRuntime bounds every single model response by an
// aggregate content/reasoning byte budget and a total wall-clock deadline.
// A hostile endpoint that keeps the stream alive with tiny legal SSE lines
// (each under the transport's per-line bound, gaps under the inactivity
// timeout) must end in a typed failure instead of unbounded memory growth or
// a run that never settles; a legitimate long response must not be truncated.
// The per-response budgets carry the documented SICNU_NATIVE_RESPONSE_* env
// overrides so these regression cases can use tight, fast budgets.
#include <QJsonArray>
#include <QJsonObject>
#include <catch2/catch_test_macros.hpp>

#include "agent/runtime/native_conversation_runtime.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHostAddress>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTimer>

#include <functional>
#include <memory>

using sicnu::agent::runtime::ConversationConfig;
using sicnu::agent::runtime::NativeConversationRuntime;

namespace
{
void application()
{
  qputenv( "SICNU_LLM_KEYCHAIN", "0" );
  static int argc = 1;
  static char name[] = "test_native_conversation_runtime_limits";
  static char *argv[] = { name, nullptr };
  if ( !QCoreApplication::instance() ) new QCoreApplication( argc, argv );
  QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
  QCoreApplication::setApplicationName( QStringLiteral( "native-conversation-runtime-limits" ) );
}

bool until( const std::function<bool()> &predicate, int timeoutMs = 10000 )
{
  QElapsedTimer timer;
  timer.start();
  while ( !predicate() && timer.elapsed() < timeoutMs )
  {
    QCoreApplication::processEvents( QEventLoop::AllEvents, 10 );
    QThread::msleep( 1 );
  }
  return predicate();
}

QByteArray deltaLine( const QJsonObject &delta, const QString &finish = {} )
{
  QJsonObject frame{ { QStringLiteral( "choices" ), QJsonArray{ QJsonObject{
    { QStringLiteral( "delta" ), delta } } } } };
  if ( !finish.isEmpty() ) frame[QStringLiteral( "finish_reason" )] = finish;
  return "data: " + QJsonDocument( frame ).toJson( QJsonDocument::Compact ) + "\n\n";
}

const QByteArray kDone = "data: [DONE]\n\n";

// Budget overrides for one test case; the previous value is always restored.
class BudgetOverride
{
  public:
    BudgetOverride( const char *name, const QByteArray &value ) : m_name( name )
    {
      m_previous = qEnvironmentVariable( m_name ).toUtf8();
      qputenv( m_name, value );
    }
    ~BudgetOverride() { if ( m_previous.isEmpty() ) qunsetenv( m_name ); else qputenv( m_name, m_previous ); }
    BudgetOverride( const BudgetOverride & ) = delete;
    BudgetOverride &operator=( const BudgetOverride & ) = delete;

  private:
    const char *m_name;
    QByteArray m_previous;
};

ConversationConfig fixtureConfig( quint16 port )
{
  ConversationConfig config;
  config.sessionId = QStringLiteral( "limits-session" );
  config.systemPrompt = QStringLiteral( "Local deterministic fixture" );
  config.toolRevision = QStringLiteral( "fixture-revision" );
  config.profile.baseUrl = QStringLiteral( "http://127.0.0.1:%1/v1" ).arg( port );
  config.profile.modelName = QStringLiteral( "fixture" );
  config.tools = {};
  return config;
}

// The shared base of the existing runtime fixture: real loopback HTTP/SSE,
// full-body answers with a Content-Length, then close.
class BodyServer : public QTcpServer
{
  public:
    std::function<QByteArray()> body;

    BodyServer()
    {
      connect( this, &QTcpServer::newConnection, this, [this] {
        while ( hasPendingConnections() )
        {
          QTcpSocket *socket = nextPendingConnection();
          auto buffer = std::make_shared<QByteArray>();
          auto handled = std::make_shared<bool>( false );
          connect( socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled] {
            *buffer += socket->readAll();
            if ( *handled ) return;
            const qsizetype headerEnd = buffer->indexOf( "\r\n\r\n" );
            if ( headerEnd < 0 ) return;
            qint64 length = -1;
            for ( const QByteArray &line : buffer->left( headerEnd ).split( '\n' ) )
              if ( line.toLower().startsWith( "content-length:" ) ) length = line.mid( 15 ).trimmed().toLongLong();
            if ( length < 0 || buffer->size() < headerEnd + 4 + length ) return;
            *handled = true;
            ++requests;
            const QByteArray payload = body();
            socket->write( "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nContent-Length: "
                           + QByteArray::number( payload.size() ) + "\r\nConnection: close\r\n\r\n" + payload );
            socket->disconnectFromHost();
          } );
        }
      } );
    }

    int requests = 0;
};

// A server that opens the SSE stream, sends a few deltas and then stalls with
// the connection open — the inactivity timeout of the transport alone would
// wait minutes, so only the response deadline can end this run promptly.
class StallingServer : public QTcpServer
{
  public:
    StallingServer()
    {
      connect( this, &QTcpServer::newConnection, this, [this] {
        while ( hasPendingConnections() )
        {
          QTcpSocket *socket = nextPendingConnection();
          auto buffer = std::make_shared<QByteArray>();
          auto handled = std::make_shared<bool>( false );
          connect( socket, &QTcpSocket::readyRead, this, [this, socket, buffer, handled] {
            *buffer += socket->readAll();
            if ( *handled ) return;
            const qsizetype headerEnd = buffer->indexOf( "\r\n\r\n" );
            if ( headerEnd < 0 ) return;
            for ( const QByteArray &line : buffer->left( headerEnd ).split( '\n' ) )
              if ( line.toLower().startsWith( "content-length:" ) ) length = line.mid( 15 ).trimmed().toLongLong();
            if ( length < 0 || buffer->size() < headerEnd + 4 + length ) return;
            *handled = true;
            ++requests;
            const QByteArray preamble = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                        "Content-Length: " + QByteArray::number( length )
                                        + "\r\nConnection: close\r\n\r\n";
            socket->write( preamble );
            // Send roughly half of the promised stream, then stall forever.
            const QByteArray partial = deltaLine( { { QStringLiteral( "content" ), QStringLiteral( "partial-before-stall" ) } } );
            socket->write( partial );
          } );
        }
      } );
    }

    int requests = 0;
    qint64 length = -1;
};
}

TEST_CASE( "A legitimate long native response is delivered in full, not truncated",
           "[agent][runtime][native][limits]" )
{
  application();
  BodyServer server;
  REQUIRE( server.listen( QHostAddress::LocalHost, 0 ) );
  // Roughly 2 MiB of content streamed in ~120-byte deltas: under the default
  // 16 MiB aggregate budget, so the run must settle completed with every byte.
  const QByteArray chunk( 96, 'x' );
  QByteArray stream;
  for ( int i = 0; i < 20000; ++i )
    stream += deltaLine( { { QStringLiteral( "content" ), QString::fromUtf8( chunk ) } } );
  stream += deltaLine( { { QStringLiteral( "content" ), QStringLiteral( "tail" ) } }, QStringLiteral( "stop" ) );
  stream += kDone;
  server.body = [&stream] { return stream; };

  NativeConversationRuntime runtime;
  int terminals = 0;
  qint64 contentBytes = 0;
  bool aborted = true;
  QString error = QStringLiteral( "unset" );
  QObject::connect( &runtime, &NativeConversationRuntime::contentDelta,
                    [&]( const QString &, const QString &text ) { contentBytes += static_cast<qint64>( text.toUtf8().size() ); } );
  QObject::connect( &runtime, &NativeConversationRuntime::settled,
                    [&]( const QString &, bool runAborted, const QString &reason ) {
      ++terminals; aborted = runAborted; error = reason;
    } );
  runtime.startSession( fixtureConfig( server.serverPort() ) );
  REQUIRE( runtime.submitPrompt( QStringLiteral( "run" ), QStringLiteral( "Deliver a long answer" ) ) );
  REQUIRE( until( [&] { return terminals != 0; } ) );
  CHECK( terminals == 1 );
  CHECK_FALSE( aborted );
  CHECK( error.isEmpty() );
  CHECK( contentBytes == 96 * 20000 + 4 );
  CHECK( server.requests == 1 );
}

TEST_CASE( "An aggregate response over the byte budget fails typed without another request",
           "[agent][runtime][native][limits]" )
{
  application();
  // One KiB aggregate budget: mixed content + reasoning deltas of 100 bytes
  // each exceed it during the eleventh token, before any [DONE] frame.
  BudgetOverride bytes( "SICNU_NATIVE_RESPONSE_MAX_BYTES", "1024" );
  BodyServer server;
  REQUIRE( server.listen( QHostAddress::LocalHost, 0 ) );
  server.body = [] {
    QByteArray stream;
    for ( int i = 0; i < 200; ++i )
    {
      QJsonObject delta;
      if ( i % 2 == 1 ) delta[QStringLiteral( "reasoning_content" )] = QString( 99, QLatin1Char( 'r' ) );
      else delta[QStringLiteral( "content" )] = QString( 99, QLatin1Char( 'c' ) );
      stream += deltaLine( delta );
    }
    stream += kDone;
    return stream;
  };

  NativeConversationRuntime runtime;
  int terminals = 0, requests = 0;
  QString error;
  QObject::connect( &runtime, &NativeConversationRuntime::settled,
                    [&]( const QString &, bool aborted, const QString &reason ) {
      ++terminals; CHECK_FALSE( aborted ); error = reason;
    } );
  runtime.startSession( fixtureConfig( server.serverPort() ) );
  REQUIRE( runtime.submitPrompt( QStringLiteral( "run" ), QStringLiteral( "Runaway response" ) ) );
  REQUIRE( until( [&] { return terminals != 0; } ) );
  CHECK( terminals == 1 );
  CHECK( error.contains( QStringLiteral( "aggregate size limit" ) ) );
  CHECK( server.requests == 1 );
  // The typed terminal is a normal failure: the session stays usable and a
  // subsequent prompt runs against a fresh request.
  QObject::connect( &runtime, &NativeConversationRuntime::modelRequestStarted,
                    [&]( const QString & ) { ++requests; } );
  server.body = [] { return deltaLine( { { QStringLiteral( "content" ), QStringLiteral( "ok" ) } }, QStringLiteral( "stop" ) ) + kDone; };
  REQUIRE( runtime.submitPrompt( QStringLiteral( "run-2" ), QStringLiteral( "Recover" ) ) );
  REQUIRE( until( [&] { return requests != 0; } ) );
  CHECK( requests == 1 );
}

TEST_CASE( "The response deadline ends a stalled stream with a typed failure",
           "[agent][runtime][native][limits]" )
{
  application();
  BudgetOverride deadline( "SICNU_NATIVE_RESPONSE_DEADLINE_MS", "200" );
  StallingServer server;
  REQUIRE( server.listen( QHostAddress::LocalHost, 0 ) );

  NativeConversationRuntime runtime;
  int terminals = 0;
  bool aborted = false;
  QString error;
  QObject::connect( &runtime, &NativeConversationRuntime::settled,
                    [&]( const QString &, bool runAborted, const QString &reason ) {
      ++terminals; aborted = runAborted; error = reason;
    } );
  runtime.startSession( fixtureConfig( server.serverPort() ) );
  REQUIRE( runtime.submitPrompt( QStringLiteral( "run" ), QStringLiteral( "Stalled stream" ) ) );
  REQUIRE( until( [&] { return terminals != 0; }, 15000 ) );
  CHECK( terminals == 1 );
  CHECK_FALSE( aborted );
  CHECK( error.contains( QStringLiteral( "total time limit" ) ) );
  CHECK( server.requests == 1 );
}
