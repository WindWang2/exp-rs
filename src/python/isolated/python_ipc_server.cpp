// src/python/isolated/python_ipc_server.cpp
#include "python_ipc_server.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <algorithm>
#include <QEventLoop>
#include <QJsonArray>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>

#include <chrono>
#include <memory>

namespace sicnu::python::isolated
{

namespace
{
  /// Hardening bounds for the trusted local worker channel: the protocol is
  /// newline-framed JSON, so a peer that never terminates a line (or streams
  /// unbounded messages) must not be able to grow the buffer without limit.
  constexpr int kMaxBufferBytes = 4 * 1024 * 1024;
  constexpr int kMaxLineBytes = 1 * 1024 * 1024;
} // namespace

PythonIpcServer::PythonIpcServer( QObject *parent )
  : QObject( parent )
{
  m_server = new QLocalServer( this );
  connect( m_server, &QLocalServer::newConnection, this, &PythonIpcServer::onNewConnection );
}

PythonIpcServer::~PythonIpcServer()
{
  close();
}

bool PythonIpcServer::listen( const QString &serverName )
{
  QLocalServer::removeServer( serverName );
  m_server->setSocketOptions( QLocalServer::UserAccessOption );
  return m_server->listen( serverName );
}

void PythonIpcServer::close()
{
  if ( m_socket )
  {
    m_socket->disconnect();
    m_socket->close();
    m_socket->deleteLater();
    m_socket = nullptr;
  }
  if ( m_server && m_server->isListening() )
  {
    m_server->close();
  }
}

bool PythonIpcServer::isListening() const
{
  return m_server && m_server->isListening();
}

bool PythonIpcServer::hasClient() const
{
  return m_socket && m_socket->state() == QLocalSocket::ConnectedState;
}

QString PythonIpcServer::serverName() const
{
  return m_server ? m_server->serverName() : QString();
}

void PythonIpcServer::onNewConnection()
{
  if ( m_socket && m_socket->state() == QLocalSocket::ConnectedState )
  {
    // DATAPY-8: fail-closed — reject second connection while a worker is
    // attached. Otherwise a same-user impostor kills the daemon (DoS) and
    // gains the data./canvas./ui. RPC surface.
    QLocalSocket *pending = m_server->nextPendingConnection();
    if ( pending )
    {
      pending->close();
      pending->deleteLater();
    }
    return;
  }
  if ( m_socket )
  {
    m_socket->disconnect();
    m_socket->close();
    m_socket->deleteLater();
    m_socket = nullptr;
  }

  m_socket = m_server->nextPendingConnection();
  if ( m_socket )
  {
    connect( m_socket, &QLocalSocket::readyRead, this, &PythonIpcServer::onReadyRead );
    connect( m_socket, &QLocalSocket::disconnected, this, &PythonIpcServer::onSocketDisconnected );
    emit clientConnected();
  }
}

void PythonIpcServer::onSocketDisconnected()
{
  if ( m_socket )
  {
    // The peer may have written final answers immediately before dying:
    // give them one parse pass BEFORE the teardown, or a request whose
    // response raced the disconnect is answered by nobody (the death
    // notification and the data notification are unordered). The parse may
    // re-enter close() (oversized line / callback closing the server) and
    // null m_socket — re-check before touching it again.
    drainBufferedResponses();
    if ( m_socket )
    {
      m_socket->deleteLater();
      m_socket = nullptr;
    }
  }
  emit clientDisconnected();
}

void PythonIpcServer::drainBufferedResponses()
{
  if ( !m_socket )
    return;
  // bytesAvailable() only counts what Qt already pulled into its internal
  // buffer — on the death path the kernel may still hold the peer's final
  // writes, so force one bounded kernel read (waitForReadyRead returns
  // quickly when data is already pending; the readyRead signal then parses
  // through the normal path) and give whatever arrived one parse pass.
  // readyRead is dispatched synchronously inside waitForReadyRead and its
  // handlers may close() this server — re-check m_socket afterwards.
  if ( m_socket->bytesAvailable() > 0 )
    onReadyRead();
  else if ( m_socket->waitForReadyRead( 50 ) )
  {
    if ( m_socket && m_socket->bytesAvailable() > 0 )
      onReadyRead();
  }
}

void PythonIpcServer::onReadyRead()
{
  if ( !m_socket )
    return;

  m_buffer.append( m_socket->readAll() );

  if ( m_buffer.size() > kMaxBufferBytes )
  {
    m_buffer.clear();
    // Closing the socket does not run request callbacks. Callers that only
    // wait on the callback (the algorithm path's 300s timeout) would
    // otherwise never hear that the buffer was rejected. Snapshot first:
    // a callback may re-enter this server.
    std::vector<std::function<void( const QJsonObject &, bool )>> callbacks;
    callbacks.reserve( m_callbacks.size() );
    for ( auto &entry : m_callbacks )
    {
      if ( entry.second )
        callbacks.push_back( std::move( entry.second ) );
    }
    m_callbacks.clear();
    m_inFlight.clear();
    // Our own slots are detached first so the close() below cannot re-enter
    // this handler through onSocketDisconnected.
    if ( m_socket )
    {
      m_socket->disconnect();
      m_socket->close();
      m_socket->deleteLater();
      m_socket = nullptr;
    }
    QJsonObject err;
    err[QStringLiteral( "code" )] = -32001;
    err[QStringLiteral( "message" )] = QStringLiteral(
                                          "IPC buffer exceeded the %1-byte limit; "
                                          "the worker connection was closed" )
                                          .arg( kMaxBufferBytes );
    const QPointer<PythonIpcServer> self( this );
    for ( const auto &callback : callbacks )
    {
      callback( err, true );
      if ( !self )
        return;
    }
    emit clientDisconnected();
    return;
  }

  while ( true )
  {
    int newlineIdx = m_buffer.indexOf( '\n' );
    if ( newlineIdx == -1 )
      break;

    if ( newlineIdx > kMaxLineBytes )
    {
      // #1692: an oversized line used to be discarded silently even when it
      // carried the RESPONSE to a pending request — the callback never fired
      // and the caller sat out its full timeout (300 s on the algorithm
      // path) with an error that pointed nowhere near the real cause; above
      // kMaxBufferBytes the whole worker was even treated as crashed and
      // replayed. Salvage the request id from a bounded prefix of the line
      // (the daemon serializes "id" as the second JSON key, well inside the
      // first bytes) and fail that request IMMEDIATELY with a typed error.
      // If the id does not map to a pending request (or the line was not a
      // response), the discard simply stays silent as before.
      const QByteArray prefix = m_buffer.left( qMin( newlineIdx, 256 ) );
      // R1-F4: anchor to the daemon's RESPONSE shape ("jsonrpc" key first,
      // "id" second — the fixed key order serialized by sendResponse/worker
      // daemon) so a giant daemon->host REQUEST line that merely embeds a
      // colliding "id": N cannot retire an innocent in-flight request; and
      // parse the id overflow-safely (toInt() failure would fall back to 0,
      // which IS a live request id).
      static const QRegularExpression kResponseId(
          QStringLiteral( "^\\s*\\{\\s*\"jsonrpc\"\\s*:\\s*\"[^\"]*\"\\s*,\\s*\"id\"\\s*:\\s*(-?\\d+)" ) );
      const auto idMatch = kResponseId.match( QString::fromLatin1( prefix ) );
      if ( idMatch.hasMatch() )
      {
        bool idOk = false;
        const qint64 parsedId = idMatch.captured( 1 ).toLongLong( &idOk );
        if ( idOk && parsedId >= INT_MIN && parsedId <= INT_MAX )
        {
          const int salvagedId = static_cast<int>( parsedId );
          auto it = m_callbacks.find( salvagedId );
          if ( it != m_callbacks.end() )
          {
            QJsonObject err;
            err[QStringLiteral( "code" )] = -32001;
            err[QStringLiteral( "message" )] = QStringLiteral(
                                                  "response exceeds the %1-byte IPC line limit; "
                                                  "return large results via a file/shared-memory "
                                                  "reference" )
                                                .arg( kMaxLineBytes );
            // Erase BEFORE invoking (#624): the callback may re-enter.
            auto callback = std::move( it->second );
            m_callbacks.erase( it );
            callback( err, true );
          }
          dropInFlight( salvagedId );
        }
      }
      m_buffer.remove( 0, newlineIdx + 1 );
      continue;
    }

    QByteArray line = m_buffer.left( newlineIdx ).trimmed();
    m_buffer.remove( 0, newlineIdx + 1 );

    if ( line.isEmpty() )
      continue;

    QJsonDocument doc = QJsonDocument::fromJson( line );
    if ( doc.isObject() )
      {
        QJsonObject msg = doc.object();
        if ( msg.contains( QStringLiteral( "id" ) ) && ( msg.contains( QStringLiteral( "result" ) ) || msg.contains( QStringLiteral( "error" ) ) ) )
        {
          int id = msg[QStringLiteral( "id" )].toInt();
          auto it = m_callbacks.find( id );
          if ( it != m_callbacks.end() )
          {
            bool isErr = msg.contains( QStringLiteral( "error" ) );
            QJsonObject res = isErr ? msg[QStringLiteral( "error" )].toObject() : msg[QStringLiteral( "result" )].toObject();
            // Erase BEFORE invoking (#624): the callback may re-enter
            // sendRequest (rehash -> iterator invalidation) or call
            // takeInFlightRequests (erasing this id) - erasing afterwards
            // with the stale iterator was UB.
            auto callback = std::move( it->second );
            m_callbacks.erase( it );
            callback( res, isErr );
          }
          dropInFlight( id );
        }

        emit messageReceived( msg );
      }
      else
      {
        // EN-23-F04: a non-empty line that will not parse is protocol
        // corruption, not noise — dropping it silently left the matching
        // pending request hanging until its timeout. Salvage the response id
        // when the bytes allow it (same anchored shape as the oversized-line
        // salvage above); when the id is unreadable, fail the OLDEST
        // in-flight request — the daemon answers in order on this socket —
        // so the caller gets a typed error and can retry immediately.
        static const QRegularExpression kMalformedResponseId(
            QStringLiteral( "^\\s*\\{\\s*\"jsonrpc\"\\s*:\\s*\"[^\"]*\"\\s*,\\s*\"id\"\\s*:\\s*(-?\\d+)" ) );
        bool delivered = false;
        const auto idMatch = kMalformedResponseId.match( QString::fromLatin1( line ) );
        if ( idMatch.hasMatch() )
        {
          bool idOk = false;
          const qint64 parsedId = idMatch.captured( 1 ).toLongLong( &idOk );
          if ( idOk && parsedId >= INT_MIN && parsedId <= INT_MAX )
          {
            const int salvagedId = static_cast<int>( parsedId );
            auto it = m_callbacks.find( salvagedId );
            if ( it != m_callbacks.end() )
            {
              QJsonObject err;
              err[QStringLiteral( "code" )] = -32700;
              err[QStringLiteral( "message" )] =
                QStringLiteral( "worker sent a malformed response line" );
              // Erase BEFORE invoking (#624): the callback may re-enter.
              auto callback = std::move( it->second );
              m_callbacks.erase( it );
              callback( err, true );
              delivered = true;
            }
            dropInFlight( salvagedId );
          }
        }
        if ( !delivered && !m_inFlight.empty() )
        {
          const int oldestId = m_inFlight.front().id;
          auto it = m_callbacks.find( oldestId );
          if ( it != m_callbacks.end() )
          {
            QJsonObject err;
            err[QStringLiteral( "code" )] = -32700;
            err[QStringLiteral( "message" )] =
              QStringLiteral( "worker sent a malformed response line" );
            auto callback = std::move( it->second );
            m_callbacks.erase( it );
            callback( err, true );
          }
          dropInFlight( oldestId );
        }
        qWarning() << "python ipc: dropped a malformed response line ("
                   << line.size() << " bytes)";
      }
  }
}

int PythonIpcServer::sendRequest( const QString &method, const QJsonObject &params,
                                  std::function<void( const QJsonObject &, bool )> callback,
                                  int retriesLeft )
{
  return sendRequestInternal( method, params, std::move( callback ), retriesLeft, true );
}

int PythonIpcServer::sendRequestInternal( const QString &method, const QJsonObject &params,
                                          std::function<void( const QJsonObject &, bool )> callback,
                                          int retriesLeft, bool trackInFlight )
{
  if ( !m_socket || m_socket->state() != QLocalSocket::ConnectedState )
    return -1;

  int reqId;
  {
    QMutexLocker lock( &m_requestIdMutex );
    reqId = m_nextRequestId++;
  }
  if ( callback )
  {
    m_callbacks[reqId] = callback;
    if ( trackInFlight )
    {
      PendingRequest p;
      p.id = reqId;
      p.method = method;
      p.params = params;
      p.callback = callback;
      p.retriesLeft = retriesLeft;
      m_inFlight.push_back( std::move( p ) );
    }
  }

  QJsonObject req;
  req[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
  req[QStringLiteral( "method" )] = method;
  req[QStringLiteral( "params" )] = params;
  req[QStringLiteral( "id" )] = reqId;

  QByteArray data = QJsonDocument( req ).toJson( QJsonDocument::Compact );
  data.append( '\n' );
  m_socket->write( data );
  m_socket->flush();
  return reqId;
}

void PythonIpcServer::dropInFlight( int id )
{
  for ( auto it = m_inFlight.begin(); it != m_inFlight.end(); ++it )
  {
    if ( it->id == id )
    {
      m_inFlight.erase( it );
      return;
    }
  }
}

std::vector<PythonIpcServer::PendingRequest> PythonIpcServer::takeInFlightRequests()
{
  std::vector<PendingRequest> taken;
  taken.swap( m_inFlight );
  for ( const PendingRequest &p : taken )
    m_callbacks.erase( p.id );
  return taken;
}

bool PythonIpcServer::cancelInFlight( int id )
{
  // #1384: the caller abandoned this request (timeout). dropInFlight alone
  // is not enough — the response dispatch would still fire the registered
  // callback, and a worker crash before the late answer would replay the
  // request into a fresh worker.
  bool erasedPending = false;
  for ( auto it = m_inFlight.begin(); it != m_inFlight.end(); ++it )
  {
    if ( it->id == id )
    {
      m_inFlight.erase( it );
      erasedPending = true;
      break;
    }
  }
  const bool erasedCallback = m_callbacks.erase( id ) > 0;
  return erasedPending || erasedCallback;
}

AwaitStatus PythonIpcServer::sendRequestAndAwait( const QString &method, const QJsonObject &params,
                                                  QJsonObject &result, bool &isError, int timeoutMs )
{
  result = QJsonObject();
  isError = false;
  if ( !hasClient() )
  {
    return AwaitStatus::NoClient;
  }

  QEventLoop loop;
  QTimer timeoutTimer;
  timeoutTimer.setSingleShot( true );

  bool disconnected = false;

  QMetaObject::Connection disconnectConn =
    connect( this, &PythonIpcServer::clientDisconnected, &loop, [&disconnected, &loop]() {
      disconnected = true;
      loop.quit();
    } );

  struct AwaitContext
  {
    bool responded = false;
    QJsonObject result;
    bool isError = false;
    QPointer<QEventLoop> loop;
  };
  auto ctx = std::make_shared<AwaitContext>();
  ctx->loop = &loop;

  // Blocking path: the callback captures shared context rather than stack locals,
  // and is explicitly erased if timeout/disconnect fires before response.
  const int reqId = sendRequestInternal( method, params, [ctx]( const QJsonObject &response, bool responseIsError ) {
    ctx->responded = true;
    ctx->result = response;
    ctx->isError = responseIsError;
    if ( ctx->loop )
      ctx->loop->quit();
  }, 1, false );

  if ( reqId < 0 )
  {
    disconnect( disconnectConn );
    return AwaitStatus::NoClient;
  }

  connect( &timeoutTimer, &QTimer::timeout, &loop, &QEventLoop::quit );
  timeoutTimer.start( timeoutMs );
  loop.exec();

  disconnect( disconnectConn );
  ctx->loop = nullptr; // decouple loop before stack frame exits

  if ( !ctx->responded )
  {
    m_callbacks.erase( reqId );
  }

  if ( disconnected && !ctx->responded )
  {
    return AwaitStatus::Disconnected;
  }
  if ( !ctx->responded )
  {
    return AwaitStatus::Timeout;
  }
  result = ctx->result;
  isError = ctx->isError;
  return AwaitStatus::Ok;
}

AwaitStatus PythonIpcServer::sendRequestSync( const QString &method, const QJsonObject &params,
                                              QJsonObject &result, bool &isError, int timeoutMs,
                                              const std::function<bool()> &cancelPredicate )
{
  result = QJsonObject();
  isError = false;
  if ( QThread::currentThread() == thread() )
  {
    // Home thread: reading the socket here is same-thread access, so the
    // fast no-client pre-check is sound.
    if ( !hasClient() )
    {
      return AwaitStatus::NoClient;
    }
    return sendRequestAndAwait( method, params, result, isError, timeoutMs );
  }
  // X-EN-05-F04: worker threads must NOT pre-read hasClient() — m_socket is
  // a home-thread object and the cross-thread read raced its destruction.
  // The client-presence decision is made inside the marshalled send below,
  // on the home thread where the read is defined.

  // Worker thread (#649): only the SEND is marshalled onto the server's home
  // thread (the socket is a home-thread object and the marshalled lambda is
  // quick and non-blocking). The worker then blocks on a QWaitCondition that
  // the response/disconnect handlers wake. The previous implementation queued
  // the whole sendRequestAndAwait onto the home thread, which ran a nested
  // QEventLoop there for up to timeoutMs - a GUI-thread re-entrancy window
  // per py: call, despite the header contract claiming a QEventLoop-free
  // synchronous wait.
  struct SyncContext
  {
    QMutex mutex;
    QWaitCondition waitCond;
    bool done = false;
    bool responded = false;
    bool disconnected = false;
    bool noClient = false; // home thread found no connected client at send time
    int reqId = -1; // valid (>= 0) once the home thread has sent the request
    bool cancelled = false;
    QJsonObject result;
    bool isError = false;
    std::function<bool()> cancelPredicate;
  };
  auto ctx = std::make_shared<SyncContext>();
  ctx->cancelPredicate = cancelPredicate;

  QPointer<PythonIpcServer> weakServer( this );

  // Sends on the home thread; wakes the worker when the request could not be
  // sent at all (no client at send time).
  QMetaObject::invokeMethod( this, [weakServer, method, params, ctx]() {
    if ( !weakServer )
    {
      QMutexLocker lock( &ctx->mutex );
      ctx->done = true;
      ctx->disconnected = true;
      ctx->waitCond.wakeAll();
      return;
    }
    if ( !weakServer->hasClient() )
    {
      QMutexLocker lock( &ctx->mutex );
      ctx->noClient = true;
      ctx->done = true;
      ctx->waitCond.wakeAll();
      return;
    }
    const int reqId = weakServer->sendRequestInternal(
      method, params,
      [ctx]( const QJsonObject &response, bool responseIsError ) {
        // Runs on the home thread when the worker's response arrives.
        QMutexLocker lock( &ctx->mutex );
        ctx->responded = true;
        ctx->result = response;
        ctx->isError = responseIsError;
        ctx->done = true;
        ctx->waitCond.wakeAll();
      },
      1, false );
    QMutexLocker lock( &ctx->mutex );
    ctx->reqId = reqId;
    if ( reqId < 0 )
    {
      ctx->done = true;
      ctx->waitCond.wakeAll();
    }
  }, Qt::QueuedConnection );

  // Wake the worker on disconnect as well (otherwise it sits out the full
  // timeout after the client died).
  QMetaObject::Connection disconnectConn =
    connect( this, &PythonIpcServer::clientDisconnected, this, [ctx]() {
      QMutexLocker lock( &ctx->mutex );
      ctx->disconnected = true;
      ctx->done = true;
      ctx->waitCond.wakeAll();
    }, Qt::QueuedConnection );

  bool timedOut = false;
  {
    QMutexLocker lock( &ctx->mutex );
    QElapsedTimer deadline;
    deadline.start();
    while ( !ctx->done )
    {
      // Poll the cancellation predicate in bounded slices so a cancel wakes
      // this wait within ~250 ms instead of sitting out the full timeout
      // (spurious wakeups are handled by the while loop).
      if ( ctx->cancelPredicate && ctx->cancelPredicate() )
      {
        ctx->cancelled = true;
        ctx->done = true;
        break;
      }
      const qint64 remaining = timeoutMs - deadline.elapsed();
      if ( remaining <= 0 )
      {
        timedOut = true;
        break;
      }
      if ( !ctx->waitCond.wait( &ctx->mutex, std::min<qint64>( remaining, 250 ) ) )
        continue; // re-check done/cancel/timeout under the lock
    }
  }
  disconnect( disconnectConn );

  // X-EN-05-F05: snapshot under the mutex. The home-thread response callback
  // writes ctx->responded/result/isError under the same lock and can still
  // fire until the erase below lands — the unlocked reads here used to race
  // those writes.
  bool snappedResponded = false;
  bool snappedIsError = false;
  bool snappedNoClient = false;
  int reqId = -1;
  QJsonObject snappedResult;
  {
    QMutexLocker lock( &ctx->mutex );
    snappedResponded = ctx->responded;
    snappedIsError = ctx->isError;
    snappedNoClient = ctx->noClient;
    snappedResult = ctx->result;
    reqId = ctx->reqId;
  }
  const bool eraseCallback = !snappedResponded && reqId >= 0;
  if ( eraseCallback )
  {
    // m_callbacks lives on the home thread; marshal the erase (fire-and-
    // forget - a late response then resolves into an abandoned context).
    QMetaObject::invokeMethod( this, [this, reqId]() {
      m_callbacks.erase( reqId );
    }, Qt::QueuedConnection );
  }

  AwaitStatus status = AwaitStatus::Ok;
  if ( snappedResponded )
  {
    result = snappedResult;
    isError = snappedIsError;
    status = AwaitStatus::Ok;
  }
  else if ( ctx->cancelled )
  {
    status = AwaitStatus::Cancelled;
  }
  else if ( timedOut )
  {
    status = AwaitStatus::Timeout;
  }
  else if ( snappedNoClient )
  {
    status = AwaitStatus::NoClient;
  }
  else
  {
    status = AwaitStatus::Disconnected;
  }
  return status;
}

void PythonIpcServer::sendResponse( int id, const QJsonObject &result )
{
  if ( !m_socket || m_socket->state() != QLocalSocket::ConnectedState )
    return;

  QJsonObject resp;
  resp[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
  resp[QStringLiteral( "id" )] = id;
  resp[QStringLiteral( "result" )] = result;

  QByteArray data = QJsonDocument( resp ).toJson( QJsonDocument::Compact );
  data.append( '\n' );
  m_socket->write( data );
  m_socket->flush();
}

void PythonIpcServer::sendError( int id, const QString &errorMessage )
{
  if ( !m_socket || m_socket->state() != QLocalSocket::ConnectedState )
    return;

  QJsonObject errObj;
  errObj[QStringLiteral( "message" )] = errorMessage;

  QJsonObject resp;
  resp[QStringLiteral( "jsonrpc" )] = QStringLiteral( "2.0" );
  resp[QStringLiteral( "id" )] = id;
  resp[QStringLiteral( "error" )] = errObj;

  QByteArray data = QJsonDocument( resp ).toJson( QJsonDocument::Compact );
  data.append( '\n' );
  m_socket->write( data );
  m_socket->flush();
}

} // namespace sicnu::python::isolated
