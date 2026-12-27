// src/processing/framework/tool_call_dispatcher_task_center.cpp
//
// Production wiring for the ToolCallDispatcher default constructor: the sink,
// the completion watcher and the sync await all ride the ExecutionPlane on top
// of TaskCenter/JobEngine.
//
// Issue #559 root cause, for the record: this file used to spawn a detached
// watcher thread per submission that fetched the terminal task and then
// unconditionally delivered the completion payload to m_commitBridge via
// QMetaObject::invokeMethod(..., Qt::QueuedConnection). A caller that invoked
// dispatchAndAwait() on the bridge's own thread blocked in a condition-variable
// wait WITHOUT running that thread's event loop, so the queued meta-call never
// executed, the condition variable was never notified, and the call hung until
// its (30-minute) timeout. It also leaked one detached thread per watch.
//
// The wiring below removes both defects structurally:
//   * the watcher registers a TaskCenter completion callback that fires on the
//     terminal-transition thread (a JobEngine worker) — no detached threads;
//   * async payload delivery still marshals onto the bridge thread via
//     QueuedConnection (Data Manager affinity), which is safe because async
//     consumers pump their event loops;
//   * dispatchAndAwait() uses the plane's event-loop-free await (setSyncAwait):
//     its wakeup rides the thread-safe completion channel and the transactional
//     payload commit runs on the calling thread — the Data Manager's owning
//     thread in every production caller — so a sync wait can never wedge a
//     queued delivery, and the commit happens exactly once.
#include "tool_call_dispatcher.h"
#include "data/data_manager.h"
#include "execution_plane.h"
#include "task_center.h"
#include "atomic_algorithm_registry.h"
#include "output_committer.h"
#include "sdk/exprs/path_policy.h"
#ifdef _WIN32
#include <windows.h>
#endif

#include <QCoreApplication>
#include <QObject>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QPointer>
#include <QThread>

namespace sicnu::processing {

namespace {
sicnu::data::AssetKind assetKindForSuffix( const QString &suffix )
{
  const QString s = suffix.toLower();
  if ( s == QStringLiteral( "shp" ) || s == QStringLiteral( "geojson" )
       || s == QStringLiteral( "gpkg" ) || s == QStringLiteral( "kml" )
       || s == QStringLiteral( "csv" ) || s == QStringLiteral( "tsv" )
       || s == QStringLiteral( "json" ) || s == QStringLiteral( "xml" ) )
  {
    return sicnu::data::AssetKind::Vector;
  }
  return sicnu::data::AssetKind::Raster;
}

/// Resolves the asset kind for a tool-call output path.  When the path has a
/// recognised suffix we trust it; otherwise we consult the algorithm descriptor
/// so that vector outputs without an extension are not misclassified as raster.
/// Falls back to raster when no hint is available.

sicnu::data::AssetKind assetKindForOutputPath( const QString &path, const QString &algorithmId )
{
  const QString suffix = QFileInfo( path ).suffix();
  if ( !suffix.isEmpty() )
    return assetKindForSuffix( suffix );

  const auto adapter = AtomicAlgorithmRegistry::instance().findAdapter( algorithmId.toStdString() );
  if ( adapter )
  {
    for ( const auto &port : adapter->descriptor().outputs )
    {
      if ( port.type == DataType::Vector )
        return sicnu::data::AssetKind::Vector;
      if ( port.type == DataType::Raster )
        return sicnu::data::AssetKind::Raster;
    }
  }
  return sicnu::data::AssetKind::Raster;
}


bool linkedPath( const QFileInfo &info )
{
  if ( info.isSymLink() || info.isJunction() )
    return true;
#if defined( Q_OS_WIN )
  const DWORD attributes = ::GetFileAttributesW( reinterpret_cast<LPCWSTR>( info.absoluteFilePath().utf16() ) );
  return attributes == INVALID_FILE_ATTRIBUTES || ( attributes & FILE_ATTRIBUTE_REPARSE_POINT ) != 0;
#else
  return false;
#endif
}

bool unlinkedAncestors( QString path )
{
  for ( ;; )
  {
    const QFileInfo info( path );
    if ( !info.isDir() || linkedPath( info ) )
      return false;
    const QString parent = info.absolutePath();
    if ( parent == info.absoluteFilePath() )
      return true;
    path = parent;
  }
}

bool unlinkedTree( const QString &path )
{
  QStringList pending{ path };
  while ( !pending.isEmpty() )
  {
    const QDir directory( pending.takeLast() );
    if ( !directory.isReadable() )
      return false;
    const QString canonical = directory.canonicalPath();
    if ( canonical.isEmpty() )
      return false;
    const auto entries = directory.entryInfoList( QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot );
    for ( const auto &entry : entries )
    {
      if ( linkedPath( entry ) || entry.canonicalPath() != canonical )
        return false;
      if ( entry.isDir() )
        pending.append( entry.absoluteFilePath() );
      else if ( !entry.isFile() )
        return false;
    }
  }
  return true;
}

bool pythonDestination( const sicnu::AlgorithmTaskInfo &info, QString &stablePath )
{
  if ( info.algorithmId != QStringLiteral( "python:run_script" ) || !info.resultPayload.isObject() )
    return false;
  const QString declared = info.parameterMap.value( QStringLiteral( "output" ) ).toString();
  if ( declared.isEmpty() || declared.contains( QChar::Null ) || !QDir::isAbsolutePath( declared )
       || !info.resultPayload["output"].isString() )
    return false;
  stablePath = QDir::cleanPath( QFileInfo( declared ).absoluteFilePath() );
  if ( QString::fromStdString( info.resultPayload["output"].asString() ) != stablePath )
    return false;
  const QString suffix = QFileInfo( stablePath ).suffix().toLower();
  if ( suffix != QStringLiteral( "tif" ) && suffix != QStringLiteral( "tiff" ) )
    return false;
  if ( !qEnvironmentVariable( "SICNU_MCP_WORKSPACE" ).isEmpty() )
  {
    const std::string workspace = exprs::PathPolicy::workspaceRoot();
    if ( workspace.empty() || !exprs::PathPolicy::resolvesInsideRoot( workspace, stablePath.toUtf8().toStdString() ) )
      return false;
  }
  return true;
}

bool ownedPythonStage( const sicnu::AlgorithmTaskInfo &info, const QString &stablePath,
                       QString &tempPath, QString &stagePath, bool strictDiscard = false )
{
  if ( !info.resultPayload["staged_output"].isString() || !info.resultPayload["staging_directory"].isString() )
    return false;
  tempPath = QString::fromStdString( info.resultPayload["staged_output"].asString() );
  stagePath = QString::fromStdString( info.resultPayload["staging_directory"].asString() );
  if ( tempPath.contains( QChar::Null ) || stagePath.contains( QChar::Null )
       || !QDir::isAbsolutePath( tempPath ) || !QDir::isAbsolutePath( stagePath )
       || QDir::cleanPath( stagePath ) != QDir::fromNativeSeparators( stagePath )
       || QDir::cleanPath( tempPath ) != QDir::fromNativeSeparators( tempPath ) )
    return false;
  const QFileInfo destination( stablePath );
  const QFileInfo stage( stagePath );
  const QFileInfo staged( tempPath );
  if ( destination.exists() || destination.isSymLink() || destination.isJunction()
       || !stage.isDir() || stage.isSymLink() || stage.isJunction() || !stage.fileName().startsWith( QStringLiteral( ".exprs-python-" ) )
       || !staged.isFile() || staged.isSymLink() || staged.fileName() != QStringLiteral( "output.tif" )
       || QDir::cleanPath( tempPath ) != QDir( stage.absoluteFilePath() ).filePath( QStringLiteral( "output.tif" ) )
       || staged.canonicalPath() != stage.canonicalFilePath()
       || QFileInfo( stage.absolutePath() ).canonicalFilePath() != QFileInfo( destination.absolutePath() ).canonicalFilePath() )
    return false;
  if ( strictDiscard && ( linkedPath( stage ) || linkedPath( staged )
       || !unlinkedAncestors( stage.absolutePath() ) || !unlinkedAncestors( destination.absolutePath() )
       || !unlinkedTree( stage.absoluteFilePath() ) ) )
    return false;
  stagePath = stage.absoluteFilePath();
  return true;
}


} // namespace

bool ToolCallDispatcher::discardUncommittedPythonOutput( const sicnu::AlgorithmTaskInfo &info )
{
  QString stablePath, tempPath, stagePath;
  return info.taskId > 0 && sicnu::isTerminalStatus( info.status ) && pythonDestination( info, stablePath )
         && ownedPythonStage( info, stablePath, tempPath, stagePath, true ) && QDir( stagePath ).removeRecursively();
}


void ToolCallDispatcher::setDataManager( sicnu::data::DataManager *dataManager )
{
  mDataManager = dataManager;
  if ( dataManager )
  {
    QPointer<sicnu::data::DataManager> managerGuard( dataManager );
    mOutputCommitterHandler = [managerGuard]( const sicnu::AlgorithmTaskInfo &info,
                                              std::string &outCommittedPath,
                                              std::string &outCommitError,
                                              std::string &outAssetId ) -> bool {
      if ( !managerGuard )
      {
        outCommitError = "DataManager was destroyed before the output could be committed";
        return false;
      }
      sicnu::OutputCommitter committer( managerGuard );
      const QFileInfo outInfo( info.outputLayerPath );
      const QString suffix = outInfo.suffix();
      const QString stableSuffix = suffix.isEmpty() ? QStringLiteral( "tif" ) : suffix;
      QString stablePath = outInfo.absolutePath() + QStringLiteral( "/" )
                                 + outInfo.completeBaseName() + QStringLiteral( "_committed." ) + stableSuffix;
      QString tempPath = info.outputLayerPath;
      QString pythonStage;
      QJsonObject pythonIdentity;
      const bool pythonScript = info.algorithmId == QStringLiteral( "python:run_script" );
      if ( pythonScript )
      {
        if ( QThread::currentThread() != managerGuard->thread() )
        {
          outCommitError = "Python output publication requires the DataManager owner thread";
          return false;
        }
        if ( !pythonDestination( info, stablePath ) )
        {
          outCommitError = "Python output does not match its declared destination";
          return false;
        }
        for ( const char *key : { "script_sha256", "environment_sha256", "lock_sha256", "python_version", "profile_id" } )
        {
          if ( !info.resultPayload[key].isString() || info.resultPayload[key].asString().empty() )
          {
            outCommitError = "Python output lacks its native execution identity";
            return false;
          }
          pythonIdentity.insert( QString::fromLatin1( key ), QString::fromStdString( info.resultPayload[key].asString() ) );
        }
        // A later status query may outlive the bounded commit-once cache.
        // The catalog's provenance remains the authority for this delivery.
        const auto standing = managerGuard->findByPath( stablePath );
        if ( standing )
        {
          const auto provenance = managerGuard->provenance( standing->id() );
          if ( provenance && provenance->taskReference == QString::number( info.taskId )
               && provenance->algorithmId == info.algorithmId
               && provenance->parameters.value( QStringLiteral( "python_execution" ) ).toObject() == pythonIdentity )
          {
            outCommittedPath = stablePath.toStdString();
            outAssetId = standing->id().toString().toStdString();
            return true;
          }
        }
        if ( !ownedPythonStage( info, stablePath, tempPath, pythonStage ) )
        {
          outCommitError = "Python output is not inside its owned staging directory";
          return false;
        }
      }

      sicnu::AlgorithmOutputRequest request;
      request.kind = assetKindForOutputPath( info.outputLayerPath, info.algorithmId );
      request.tempPath = tempPath;
      request.stablePath = stablePath;
      request.persistence = sicnu::data::PersistencePolicy::TaskTemporary;
      request.autoLoad = false;
      // Input lineage (#698, #725): parameter-aware resolution resolves
      // file paths, temporal collections (collectionId + revision), and
      // constituent scene revisions so the derivation record carries true
      // lineage edges.
      const bool isCacheHit = info.resultPayload.isObject()
                              && info.resultPayload.isMember( "cache" )
                              && info.resultPayload["cache"].asString() == "hit";

      QVariantMap lineageParameters = info.parameterMap;
      if ( pythonScript )
      {
        lineageParameters.remove( QStringLiteral( "script" ) );
        lineageParameters.remove( QStringLiteral( "script_path" ) );
      }
      const sicnu::data::InputLineage lineage = sicnu::data::resolveInputLineageForParams(
        managerGuard.data(),
        lineageParameters,
        { info.outputLayerPath } );

      request.derivation = sicnu::data::makeTaskDerivation(
        info.algorithmId,
        QJsonObject::fromVariantMap( info.parameterMap ),
        QString::number( info.taskId ),
        lineage.inputs,
        lineage.unresolvedPaths,
        lineage.collectionId,
        lineage.collectionRevision,
        isCacheHit );
      if ( pythonScript )
      {
        request.derivation.parameters.remove( QStringLiteral( "script" ) );
        request.derivation.parameters.insert( QStringLiteral( "python_execution" ), pythonIdentity );
      }

      // A second task may have completed while this script was running.
      // Serial owner-thread publication must never overwrite that delivery.
      if ( pythonScript )
      {
        QStringList destinations{ stablePath };
        const QFileInfo destination( stablePath );
        const auto files = QDir( pythonStage ).entryInfoList(
          { QStringLiteral( "output.*" ) }, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden );
        for ( const QFileInfo &file : files )
        {
          if ( file.fileName() == QStringLiteral( "output.tif" ) )
            continue;
          if ( !file.isFile() || file.isSymLink() || file.isJunction() )
          {
            outCommitError = "Python output sidecar is not a regular file";
            return false;
          }
          const QString target = file.fileName().startsWith( QStringLiteral( "output.tif." ) )
            ? stablePath + file.fileName().mid( 10 )
            : QDir( destination.absolutePath() ).filePath( destination.completeBaseName() + file.fileName().mid( 6 ) );
          destinations.append( target );
        }
        for ( const QString &target : destinations )
          for ( const QString &candidate : { target, target + QStringLiteral( ".new" ), target + QStringLiteral( ".old" ) } )
            if ( QFileInfo::exists( candidate ) || QFileInfo( candidate ).isSymLink() )
            {
              outCommitError = "Python output destination or publication sidecar already exists; nothing was published";
              return false;
            }
      }

      const auto commitResult = committer.commit( request );

      if ( commitResult )
      {
        outCommittedPath = stablePath.toStdString();
        outAssetId = commitResult.value().toString().toStdString();
        if ( pythonScript )
          QDir( pythonStage ).removeRecursively();
        return true;
      }
      else
      {
        outCommitError = commitResult.diagnostics().isEmpty()
                           ? "OutputCommitter refused the tool-call output."
                           : commitResult.diagnostics().first().message.toStdString();
        return false;
      }
    };
  }
  else
  {
    mOutputCommitterHandler = nullptr;
  }
}



ToolCallDispatcher::ToolCallDispatcher()
  : mSink( [this]( const QString &algorithmId, const QVariantMap &params ) -> long {
      ExecutionRequest request;
      request.algorithmId = algorithmId;
      request.params = params;
      // The committed stable asset is auto-displayed via DataManager::assetAdded /
      // QgisDisplayManager. Leaving autoLoad=true would also emit
      // TaskCenter::layerAutoLoadRequested with the temp path, producing a
      // duplicate layer or a layer pointing at a moved-away temp file (P0-L1).
      request.autoLoad = false;
      request.source = mSourceTag;
      return ExecutionPlane::instance().submit( request ).taskId();
    } )
  , mWatcher( [this]( long taskId, CompletionCallback onComplete ) {
      // Handlers (and the rollback manager) are snapshotted as plain values so
      // the queued delivery survives the dispatcher being destroyed mid-flight;
      // the plane builder applies the verification rollback (#1042) inside its
      // publication gate, before the payload is cached or handed to the callback.
      // The manager rides a QPointer: like the committer handler below, the
      // rollback must never touch a DataManager that died after the commit.
      OutputCommitterHandler committerHandler = mOutputCommitterHandler;
      OutputVerificationHandler verificationHandler = mOutputVerificationHandler;
      QPointer<sicnu::data::DataManager> rollbackManager = mDataManager;
      std::shared_ptr<QObject> bridge = m_commitBridge;
      // deliver runs on the bridge (Data Manager owner) thread whenever
      // needed; buildCommittedResultPayload applies the transactional commit
      // exactly once per task, so a null callback still yields the committed
      // asset (MCP relies on this side effect) and copilot-style duplicate
      // builders reuse the cached payload instead of racing the commit.
      ExecutionPlane::instance().watch(
        taskId,
        [bridge, cb = std::move( onComplete ), committerHandler = std::move( committerHandler ),
         verificationHandler = std::move( verificationHandler ),
         rollbackManager]( const sicnu::AlgorithmTaskInfo &info ) mutable {
          ExecutionPlane::deliverOnAffinity(
            bridge.get(),
            [info, cb = std::move( cb ), committerHandler = std::move( committerHandler ),
             verificationHandler = std::move( verificationHandler ),
             rollbackManager]() mutable {
              const Json::Value payload = ExecutionPlane::instance().buildCommittedResultPayload(
                info, committerHandler, verificationHandler,
                [rollbackManager]( Json::Value &p ) {
                  ToolCallDispatcher::rollbackVerificationFailure( p, rollbackManager );
                } );
              if ( cb )
                cb( payload );
            } );
        },
        /*affinityContext=*/bridge.get() );
    } )
  , m_commitBridge( std::make_shared<QObject>() )
{
  std::shared_ptr<QObject> bridge = m_commitBridge;
  mSyncAwait = [this, bridge]( long taskId, std::chrono::milliseconds timeout ) -> Json::Value {
    // The handler is read at await time (setDataManager may run after the
    // constructor); the commit then runs on the calling thread — the Data
    // Manager's owning thread for every production caller of the sync path.
    // The plane's awaitResult applies the verification rollback (#1042) on
    // both commit exits; the affinity-starvation exit returns a structured
    // commit_delivery_timeout error instead of the raw temp output (#1056).
    return ExecutionPlane::instance().awaitResult(
      taskId, timeout, mOutputCommitterHandler, bridge.get(), /*cancelOnTimeout=*/true,
      mOutputVerificationHandler, [this]( Json::Value &payload ) { rollbackVerificationFailure( payload ); } );
  };
}

Json::Value ToolCallDispatcher::buildCommittedResultPayload( const sicnu::AlgorithmTaskInfo &info ) const
{
  // The plane builder is the single publication gate: commit exactly once,
  // then verification rollback before the payload is cached or returned
  // (#1042). No second rollback here — repeated reaps are idempotent, but the
  // responsibility lives in exactly one layer.
  return ExecutionPlane::instance().buildCommittedResultPayload(
    info, mOutputCommitterHandler, mOutputVerificationHandler,
    [this]( Json::Value &payload ) { rollbackVerificationFailure( payload ); } );
}

Json::Value ToolCallDispatcher::buildTaskResultPayload( const sicnu::AlgorithmTaskInfo &info,
                                              const OutputCommitterHandler &committerHandler,
                                              const OutputVerificationHandler &verificationHandler )
{
  Json::Value payload = info.resultPayload.isNull() ? Json::Value( Json::objectValue ) : info.resultPayload;
  payload["algorithmId"] = info.algorithmId.toStdString();
  payload["taskId"] = static_cast<Json::Int64>( info.taskId );

  if ( info.status == sicnu::TaskStatus::Completed )
  {
    // An operator may declare its own status inside the result payload
    // (rs:register_images reports status=low_confidence plus a reason for
    // matches it does not trust). Keep that value under its own key before
    // the task-level marker overwrites "status", or the quality signal is
    // lost and every consumer reads a plain success (#2195).
    if ( payload.isMember( "status" ) )
      payload["operatorStatus"] = payload["status"];
    payload["status"] = "success";
    if ( !info.outputLayerPath.isEmpty() && payload.isObject() && committerHandler )
    {
      // Always commit the produced output when a committer is wired — rs:
      // operators report their own "output" in the result payload, but the
      // task's output layer still needs transactional promotion to a stable
      // asset (asset_id / lineage). The committed stable path replaces any
      // operator-reported path so the result and the asset agree.
      std::string committedPath;
      std::string commitError;
      std::string assetId;
      if ( committerHandler( info, committedPath, commitError, assetId ) )
      {
        payload["output"] = committedPath;
        if ( info.algorithmId == QStringLiteral( "python:run_script" ) )
        {
          payload.removeMember( "staged_output" );
          payload.removeMember( "staging_directory" );
        }
        if ( !assetId.empty() )
        {
          payload["assetId"] = assetId;
        }
        payload["assetKind"] = assetKindLabel( info.outputLayerPath, info.algorithmId ).toStdString();

        if ( verificationHandler )
        {
          const Json::Value verification = verificationHandler( QString::fromStdString( committedPath ),
                                                                  assetKindLabel( info.outputLayerPath, info.algorithmId ) );
          payload["verification"] = verification.isObject() ? verification : Json::Value( Json::objectValue );
          const bool verified = payload["verification"].isMember( "ok" ) && payload["verification"]["ok"].asBool();
          payload["verified"] = verified;
          if ( !verified )
          {
            payload["status"] = "error";
            Json::Value issues( Json::arrayValue );
            if ( payload["verification"].isMember( "issues" ) && payload["verification"]["issues"].isArray() )
            {
              for ( const auto &issue : payload["verification"]["issues"] )
                issues.append( issue );
            }
            else
            {
              issues.append( "Output verification failed" );
            }
            payload["verificationIssues"] = issues;
            if ( !payload.isMember( "errorMessage" ) )
              payload["errorMessage"] = "Output verification failed";
          }
        }
      }
      else
      {
        const std::string message = commitError.empty() ? "OutputCommitter refused the tool-call output." : commitError;
        payload["status"] = "error";
        payload["commitError"] = message;
        payload["errorMessage"] = message;
        payload["output"] = info.outputLayerPath.toStdString();
        qWarning() << "ToolCallDispatcher: output commit failed for task" << info.taskId
                   << "-" << QString::fromStdString( message );
      }
    }
    else if ( !info.outputLayerPath.isEmpty() && payload.isObject() && !payload.isMember( "output" ) )
    {
      payload["output"] = info.outputLayerPath.toStdString();
    }
  }
  else
  {
    payload["status"] = "error";
    payload["errorMessage"] = info.errorMessage.toStdString();
  }
  return payload;
}


} // namespace sicnu::processing
