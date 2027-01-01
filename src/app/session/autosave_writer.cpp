// autosave_writer.cpp — see autosave_writer.h for the contract. The worker
// stage is deliberately Qt-thread-quiet: QFile/QDomDocument on locally owned
// instances only, AutosaveStore primitives for every sidecar write, and one
// queued callback back to the window.
#include "session/autosave_writer.h"

#include <QObject>

#include <QDomDocument>
#include <QFile>
#include <QString>

#include <atomic>
#include <chrono>
#include <exception>

namespace sicnu::app::session
{

namespace
{

// Test hooks (GOAL default 2): production default zero / never incremented
// by anything but real publishes; both are process-wide because the writer
// is a window member and tests need cross-instance evidence.
std::atomic<long long> &writeDelayMs()
{
  static std::atomic<long long> value{ 0 };
  return value;
}

std::atomic<long long> &publishCount()
{
  static std::atomic<long long> value{ 0 };
  return value;
}

QByteArray readAllBytes( const std::string &path )
{
  if ( path.empty() )
    return QByteArray();
  QFile file( QString::fromStdString( path ) );
  if ( !file.open( QIODevice::ReadOnly ) )
    return QByteArray();
  return file.readAll();
}

bool removeFileQuiet( const std::string &path )
{
  if ( path.empty() )
    return true;
  return QFile::remove( QString::fromStdString( path ) );
}

void removeAllStaging( const AutosavePublishJob &job )
{
  removeFileQuiet( job.stagingCopyPath );
  removeFileQuiet( job.stagingAttachmentsPath );
}

QDomElement childPropertyElement( const QDomElement &parent, const QString &name )
{
  const QDomNodeList children = parent.childNodes();
  for ( int i = 0; i < children.count(); ++i )
  {
    const QDomElement child = children.at( i ).toElement();
    if ( child.isNull() || child.tagName() != QLatin1String( "properties" ) )
      continue;
    if ( child.attribute( QLatin1String( "name" ) ) == name )
      return child;
  }
  return QDomElement();
}

// Reverts the Paths/Absolute entry the staged write forced (D-2): the staged
// bytes carry Absolute=true so layer sources stay resolvable from anywhere,
// but the entry itself must not leak into the recovered project's future
// saves. The published bytes therefore carry the project's ORIGINAL entry
// state (absent → node removed; explicit "false" → text restored); the
// absolute SOURCES stay — a listed, recovery-safe difference (ADR 0226).
QByteArray repairAbsoluteEntry( const QByteArray &bytes, const AutosavePublishJob &job, std::string &error )
{
  // Nothing to repair when the project already stored absolute paths: the
  // staging write did not change the entry.
  if ( job.hasOriginalAbsoluteEntry && job.originalAbsoluteEntry == "true" )
    return bytes;

  QDomDocument doc;
  if ( !doc.setContent( bytes ) )
  {
    error = "cannot parse the staged autosave document for the path-mode repair";
    return QByteArray();
  }

  QDomElement properties = doc.documentElement().firstChildElement( QStringLiteral( "properties" ) );
  if ( properties.isNull() )
  {
    // No properties scope at all can only mean the staged write never
    // changed the entry (it writes it before I/O) — publish the staged
    // bytes unchanged.
    return bytes;
  }

  QDomElement paths = childPropertyElement( properties, QStringLiteral( "Paths" ) );
  if ( paths.isNull() )
  {
    error = "the staged autosave document lacks the Paths scope the staging write created";
    return QByteArray();
  }

  QDomElement absolute = childPropertyElement( paths, QStringLiteral( "Absolute" ) );
  if ( job.hasOriginalAbsoluteEntry )
  {
    // Original explicit "false" (the "true" case returned above): restore it.
    if ( absolute.isNull() )
    {
      error = "the staged autosave document lacks the Absolute entry to repair";
      return QByteArray();
    }
    const QDomNodeList valueChildren = absolute.childNodes();
    for ( int i = 0; i < valueChildren.count(); ++i )
      absolute.removeChild( valueChildren.at( i ) );
    absolute.appendChild( doc.createTextNode( QString::fromStdString( job.originalAbsoluteEntry ) ) );
  }
  else
  {
    // Original ABSENT: remove the node; an emptied Paths scope goes too,
    // mirroring a project that never carried the entry.
    if ( !absolute.isNull() )
    {
      paths.removeChild( absolute );
      if ( paths.childNodes().isEmpty() )
        properties.removeChild( paths );
    }
  }

  return doc.toByteArray( 2 );
}

// The publish stage proper: the crash-or-valid marker protocol (read
// previous → invalidate → copy (+attachments) → marker LAST), all under the
// publish mutex — both the worker and the synchronous fallback call it
// exactly this way. On a copy-publish failure the previous copy is untouched
// (atomic primitive), so the previous marker bytes are restored and the last
// good autosave stays recoverable.
AutosavePublishResult runPublishStage( const AutosavePublishJob &job, const QByteArray &bytes )
{
  AutosavePublishResult result;
  const std::string copyPath = AutosaveStore::sidecarProjectPathFor( job.projectPath );
  const std::string statePath = AutosaveStore::sidecarStatePathFor( job.projectPath );

  // Mirror the sync write's fail-closed marker read (review R2-P3-5): an
  // EXISTING marker that cannot be read must abort BEFORE the invalidation,
  // or a read-fail + invalidate-success + copy-fail sequence would degrade a
  // last-good autosave into an unrecoverable sidecar. A readAllBytes() here
  // could not distinguish "no marker" from "unreadable marker".
  QByteArray previousMarker;
  bool hadRecoverableMarker = false;
  if ( !statePath.empty() )
  {
    QFile markerFile( QString::fromStdString( statePath ) );
    if ( markerFile.exists() )
    {
      if ( !markerFile.open( QIODevice::ReadOnly ) )
      {
        result.status = AutosavePublishResult::Status::CopyFailed;
        result.error = "cannot read the existing autosave marker before rewrite: " + statePath;
        return result;
      }
      previousMarker = markerFile.readAll();
      hadRecoverableMarker = true;
    }
  }
  const AutosaveWriteResult invalidated = AutosaveStore::invalidateSidecar( job.projectPath );
  if ( !invalidated.ok )
  {
    result.status = AutosavePublishResult::Status::CopyFailed;
    result.error = "cannot invalidate the autosave marker: " + invalidated.error;
    return result;
  }

  const std::string copyBytes( bytes.constData(), static_cast<std::size_t>( bytes.size() ) );
  if ( !writeFileSyncAtomic( copyPath, copyBytes ) )
  {
    result.status = AutosavePublishResult::Status::CopyFailed;
    result.error = "atomic publish of the autosave copy failed: " + copyPath;
    if ( hadRecoverableMarker && !statePath.empty() )
    {
      const std::string previous( previousMarker.constData(),
                                  static_cast<std::size_t>( previousMarker.size() ) );
      if ( !writeFileSyncAtomic( statePath, previous ) )
        result.error += "; restoring the previous autosave marker failed";
    }
    return result;
  }

  if ( !job.stagingAttachmentsPath.empty() && !job.sidecarAttachmentsPath.empty() )
  {
    const QByteArray attachments = readAllBytes( job.stagingAttachmentsPath );
    if ( attachments.isEmpty() )
    {
      result.status = AutosavePublishResult::Status::MarkerFailed;
      result.error = "cannot read the staged attachments archive: " + job.stagingAttachmentsPath;
      return result;
    }
    const std::string attachmentsBytes( attachments.constData(), static_cast<std::size_t>( attachments.size() ) );
    if ( !writeFileSyncAtomic( job.sidecarAttachmentsPath, attachmentsBytes ) )
    {
      // Mirrors the sync write: an attachments failure fails the whole save
      // AFTER the copy stage, so no Ok marker is published.
      result.status = AutosavePublishResult::Status::MarkerFailed;
      result.error = "cannot publish the autosave attachments archive: " + job.sidecarAttachmentsPath;
      return result;
    }
  }

  const AutosaveWriteResult marked = AutosaveStore::writeSidecarState( job.projectPath, job.summary );
  if ( !marked.ok )
  {
    result.status = AutosavePublishResult::Status::MarkerFailed;
    result.error = "cannot write the autosave marker: " + marked.error;
    return result;
  }

  result.status = AutosavePublishResult::Status::Ok;
  return result;
}

} // namespace

AutosaveWriter::~AutosaveWriter()
{
  {
    std::lock_guard<std::mutex> lock( m_mutex );
    m_abandoned = true;
  }
  if ( m_thread.joinable() )
    m_thread.join();
}

void AutosaveWriter::setWriteDelayForTesting( long long delayMs )
{
  writeDelayMs().store( delayMs, std::memory_order_relaxed );
}

long long AutosaveWriter::publishCountForTesting()
{
  return publishCount().load( std::memory_order_relaxed );
}

bool AutosaveWriter::start( const AutosavePublishJob &job, QObject *receiver,
                            std::function<void( const AutosavePublishJob &, const AutosavePublishResult & )> onComplete )
{
  std::unique_lock<std::mutex> lock( m_mutex );
  if ( m_thread.joinable() )
  {
    if ( !m_finished )
      return false; // in flight — the caller merges instead of queuing
    lock.unlock();
    joinFinishedWorker();
    lock.lock();
  }
  m_job = job;
  m_receiver = receiver;
  m_onComplete = std::move( onComplete );
  m_finished = false;
  m_abandoned = false;
  m_thread = std::thread( [this] { runJob(); } );
  return true;
}

bool AutosaveWriter::busy() const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_thread.joinable() && !m_finished;
}

bool AutosaveWriter::busyForProject( const std::string &projectPath ) const
{
  std::lock_guard<std::mutex> lock( m_mutex );
  return m_thread.joinable() && !m_finished && m_job.projectPath == projectPath;
}

bool AutosaveWriter::waitForIdle( int timeoutMs )
{
  std::unique_lock<std::mutex> lock( m_mutex );
  if ( !m_thread.joinable() )
    return true;
  if ( !m_doneCv.wait_for( lock, std::chrono::milliseconds( timeoutMs ),
                           [this] { return m_finished; } ) )
  {
    m_abandoned = true;
    return false;
  }
  lock.unlock();
  joinFinishedWorker();
  return true;
}

std::unique_lock<std::mutex> AutosaveWriter::acquirePublishLock()
{
  return std::unique_lock<std::mutex>( m_mutex );
}

void AutosaveWriter::runJob()
{
  // Self-contained locals: the thread never dereferences job/callback state
  // that start() could replace, only the mutex-guarded lifecycle flags.
  const AutosavePublishJob job = m_job;
  QObject *receiver = m_receiver;
  auto onComplete = m_onComplete;
  const auto started = std::chrono::steady_clock::now();

  AutosavePublishResult result;
  bool stageAOk = true;
  std::string stageAError;

  const long long delayMs = writeDelayMs().load( std::memory_order_relaxed );
  if ( delayMs > 0 )
    std::this_thread::sleep_for( std::chrono::milliseconds( delayMs ) );

  QByteArray bytes = readAllBytes( job.stagingCopyPath );
  if ( bytes.isEmpty() )
  {
    stageAOk = false;
    stageAError = "cannot read the staged autosave bytes: " + job.stagingCopyPath;
  }
  else
  {
    bytes = repairAbsoluteEntry( bytes, job, stageAError );
    if ( bytes.isEmpty() )
      stageAOk = false;
  }

  {
    std::unique_lock<std::mutex> lock( m_mutex );
    // An exception escaping the thread functor would std::terminate the
    // process (review R2-P3-8): map any publish-stage failure to the typed
    // CopyFailed outcome instead — the sidecar then reads with the previous
    // marker semantics exactly like a reported copy failure.
    try
    {
      if ( m_abandoned )
      {
        result.status = AutosavePublishResult::Status::Abandoned;
      }
      else if ( !stageAOk )
      {
        result.status = AutosavePublishResult::Status::CopyFailed;
        result.error = stageAError;
      }
      else
      {
        publishCount().fetch_add( 1, std::memory_order_relaxed );
        result = runPublishStage( job, bytes );
      }
    }
    catch ( const std::exception &e )
    {
      result.status = AutosavePublishResult::Status::CopyFailed;
      result.error = std::string( "background autosave publish failed: " ) + e.what();
    }
    catch ( ... )
    {
      result.status = AutosavePublishResult::Status::CopyFailed;
      result.error = "background autosave publish failed (unknown exception)";
    }
    removeAllStaging( job );
    result.backgroundMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - started )
                            .count();
    m_finished = true;
    m_doneCv.notify_all();
  }

  if ( receiver && onComplete )
  {
    QMetaObject::invokeMethod(
      receiver,
      [job, result, onComplete] { onComplete( job, result ); },
      Qt::QueuedConnection );
  }
}

void AutosaveWriter::joinFinishedWorker()
{
  // Only called after m_finished was observed (waitForIdle success) or by
  // start() before relaunching, always WITHOUT the lock held: the worker has
  // released m_mutex for good. join() synchronizes with the thread end; the
  // flag rewrite happens under the mutex like every other access to these
  // flags (review R2-P3-3).
  if ( m_thread.joinable() )
    m_thread.join();
  std::lock_guard<std::mutex> lock( m_mutex );
  m_finished = true;
  m_abandoned = false;
}

} // namespace sicnu::app::session
