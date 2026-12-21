// src/processing/framework/tool_call_dispatcher.cpp
#include "tool_call_dispatcher.h"

#include "algorithm_descriptor.h"
#include "atomic_algorithm_registry.h"
#include "json_params_converter.h"
#include "schema_validator.h"
#include "task_center.h"
#include "run_record_store.h"

#include "output_committer.h"
#include "data/data_manager.h"
#include "exprs/path_policy.h"
#include "agent/harness/jsonio.h"
#include <QCoreApplication>
#include <QDir>
#include <QPointer>
#include <QDateTime>
#include <QDebug>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonObject>
#include <QThread>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>

#if defined( Q_OS_WIN )
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace sicnu::processing {

namespace {

/// Parses a JSON string into @a out; false on malformed input.
bool parseJsonString( const std::string &jsonStr, Json::Value &out )
{
  // #2272: an unpinned reader throws Json::Exception on a deep arguments
  // string, and this parse sits on the GUI call chain with no handler.
  return sicnu::jsonio::parseBounded( jsonStr, out, nullptr, 64, 1024 * 1024 );
}

/// Maps an output file suffix to the asset kind the committer validates and
/// registers. Kept in sync with the descriptor outputs: statistics-only and
/// multi-output operators must not be committed as raster assets (their CSV /
/// vector outputs open structurally as OGR datasets).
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

QString assetKindLabelImpl( const QString &path, const QString &algorithmId )
{
  switch ( assetKindForOutputPath( path, algorithmId ) )
  {
    case sicnu::data::AssetKind::Vector:
      return QStringLiteral( "vector" );
    default:
      return QStringLiteral( "raster" );
  }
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

QString ToolCallDispatcher::assetKindLabel( const QString &path, const QString &algorithmId )
{
  return assetKindLabelImpl( path, algorithmId );
}

bool ToolCallDispatcher::discardUncommittedPythonOutput( const sicnu::AlgorithmTaskInfo &info )
{
  QString stablePath, tempPath, stagePath;
  return info.taskId > 0 && sicnu::isTerminalStatus( info.status ) && pythonDestination( info, stablePath )
         && ownedPythonStage( info, stablePath, tempPath, stagePath, true ) && QDir( stagePath ).removeRecursively();
}

ToolCallDispatcher::ToolCallDispatcher( SubmissionSink sink, CompletionWatcher watcher )
  : mSink( std::move( sink ) )
  , mWatcher( std::move( watcher ) )
{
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

ToolCallDispatcher::ParsedEnvelope ToolCallDispatcher::parseEnvelope( const Json::Value &envelope )
{
  ParsedEnvelope parsed;
  if ( !envelope.isObject() )
    return parsed;

  Json::Value argsNode;

  if ( envelope.isMember( "function" ) && envelope["function"].isObject() )
  {
    // Shape: {function:{name, arguments}} — arguments may be a JSON string or an object.
    const Json::Value &funcObj = envelope["function"];
    if ( !( funcObj.isMember( "name" ) && funcObj["name"].isString() ) )
      return parsed;

    parsed.name = funcObj["name"].asString();
    if ( funcObj.isMember( "arguments" ) )
      argsNode = funcObj["arguments"];
  }
  else
  {
    // Shapes: {name, parameters} / {name, arguments} / {name, params}.
    if ( !( envelope.isMember( "name" ) && envelope["name"].isString() ) )
      return parsed;

    parsed.name = envelope["name"].asString();
    if ( envelope.isMember( "parameters" ) )
      argsNode = envelope["parameters"];
    else if ( envelope.isMember( "arguments" ) )
      argsNode = envelope["arguments"];
    else if ( envelope.isMember( "params" ) )
      argsNode = envelope["params"];
  }

  if ( argsNode.isNull() )
  {
    // No arguments member: an envelope with just a name is a call with empty params.
    parsed.arguments = Json::Value( Json::objectValue );
  }
  else if ( argsNode.isObject() )
  {
    parsed.arguments = argsNode;
  }
  else if ( argsNode.isString() )
  {
    Json::Value parsedArgs;
    if ( !parseJsonString( argsNode.asString(), parsedArgs ) || !parsedArgs.isObject() )
      return ParsedEnvelope{}; // unparseable arguments → invalid
    parsed.arguments = parsedArgs;
  }
  else
  {
    // Arguments must be an object or a JSON string.
    return ParsedEnvelope{};
  }

  parsed.valid = true;
  return parsed;
}

Json::Value ToolCallDispatcher::argumentsFor( const Json::Value &envelope )
{
  return parseEnvelope( envelope ).arguments;
}

std::string ToolCallDispatcher::resolveAlgorithmId( const std::string &rawName )
{
  auto &registry = AtomicAlgorithmRegistry::instance();
  if ( registry.findAdapter( rawName ) )
    return rawName;

  const auto underscorePos = rawName.find( '_' );
  if ( underscorePos != std::string::npos )
  {
    // LLMs emit rs_kmeans_classification for rs:kmeans_classification because
    // OpenAI tool names forbid ':'. Only the first underscore is rewritten.
    std::string altId = rawName;
    altId[underscorePos] = ':';
    if ( registry.findAdapter( altId ) || isInteractionAction( altId ) )
      return altId;
  }
  return rawName;
}

bool ToolCallDispatcher::isCanvasAction( const std::string &name )
{
  return ( name.size() > 7 && name.compare( 0, 7, "canvas:" ) == 0 ) ||
         ( name.size() > 7 && name.compare( 0, 7, "canvas_" ) == 0 );
}

bool ToolCallDispatcher::isInteractionAction( const std::string &name )
{
  if ( isCanvasAction( name ) )
    return true;
  if ( ( name.size() > 5 && name.compare( 0, 5, "view:" ) == 0 ) ||
       ( name.size() > 5 && name.compare( 0, 5, "view_" ) == 0 ) )
    return true;
  if ( ( name.size() > 4 && name.compare( 0, 4, "roi:" ) == 0 ) ||
       ( name.size() > 4 && name.compare( 0, 4, "roi_" ) == 0 ) )
    return true;
  if ( ( name.size() > 6 && name.compare( 0, 6, "layer:" ) == 0 ) ||
       ( name.size() > 6 && name.compare( 0, 6, "layer_" ) == 0 ) )
    return true;
  if ( ( name.size() > 7 && name.compare( 0, 7, "raster:" ) == 0 ) ||
       ( name.size() > 7 && name.compare( 0, 7, "raster_" ) == 0 ) )
    return true;
  if ( ( name.size() > 5 && name.compare( 0, 5, "data:" ) == 0 ) ||
       ( name.size() > 5 && name.compare( 0, 5, "data_" ) == 0 ) )
    return true;
  return false;
}

bool ToolCallDispatcher::isPlanRequest( const ParsedEnvelope &parsed )
{
  return parsed.arguments.isObject()
         && parsed.arguments.isMember( "steps" )
         && parsed.arguments["steps"].isArray();
}

QString ToolCallDispatcher::rejectionReasonFor( const ParsedEnvelope &parsed ) const
{
  if ( !parsed.valid )
  {
    return QStringLiteral(
      "Tool call envelope is malformed: expected {name, parameters}, "
      "{function:{name, arguments}} (arguments as object or JSON string), "
      "{name, arguments} or {name, params}." );
  }

  // Plan requests are never dispatched as single tool calls.
  if ( isPlanRequest( parsed ) )
  {
    return QStringLiteral(
      "Envelope contains a 'steps' array and must be routed through plan "
      "approval, not dispatched as a single tool call." );
  }

  // Interaction actions (view:, roi:, canvas:, layer:) bypass the algorithm registry
  // and Task Center entirely: they route to InteractionActionHandler or CanvasActionHandler.
  if ( isInteractionAction( parsed.name ) )
  {
    if ( !mInteractionActionHandler && !( isCanvasAction( parsed.name ) && mCanvasActionHandler ) )
    {
      if ( isCanvasAction( parsed.name ) )
      {
        return QString( QStringLiteral(
          "Canvas action '%1' has no handler wired (setCanvasActionHandler)." ) )
          .arg( QString::fromStdString( parsed.name ) );
      }
      return QString( QStringLiteral(
        "Interaction action '%1' has no handler wired (setInteractionActionHandler)." ) )
        .arg( QString::fromStdString( parsed.name ) );
    }
    return QString();
  }

  const std::string algorithmId = resolveAlgorithmId( parsed.name );
  if ( algorithmId == "python:run_script" && !mDataManager )
    return QStringLiteral( "Python script tasks require a DataManager for transactional asset delivery." );
  const auto adapter = AtomicAlgorithmRegistry::instance().findAdapter( algorithmId );
  if ( !adapter )
  {
    return QString( QStringLiteral( "Algorithm not registered: %1" ) )
      .arg( QString::fromStdString( parsed.name ) );
  }

  // Shared JSON-schema validation (type / enum / range / array / shape),
  // single implementation for every agent-facing surface. Unknown parameters
  // are reported as warnings (not hard errors) so legacy callers that pass
  // extra fields keep working; required/type/enum/range violations reject.
  const AlgorithmDescriptor descriptor = adapter->descriptor();
  const ParameterValidationResult validation =
    validateParameters( parsed.arguments, descriptor, UnknownParameterPolicy::Warn );
  if ( !validation.ok() )
  {
    return QString::fromStdString( validation.errors.front().message );
  }
  return QString();
}

Json::Value ToolCallDispatcher::validateCall( const Json::Value &envelope ) const
{
  Json::Value result( Json::objectValue );

  const ParsedEnvelope parsed = parseEnvelope( envelope );
  if ( !parsed.valid )
  {
    result["valid"] = false;
    Json::Value errs( Json::arrayValue );
    Json::Value err( Json::objectValue );
    err["code"] = "malformed_envelope";
    err["parameter"] = "";
    err["message"] = "Tool call envelope is malformed: expected {name, parameters}, "
                     "{function:{name, arguments}}, {name, arguments} or {name, params}.";
    errs.append( err );
    result["errors"] = errs;
    result["warnings"] = Json::Value( Json::arrayValue );
    return result;
  }

  if ( isPlanRequest( parsed ) )
  {
    result["valid"] = false;
    Json::Value errs( Json::arrayValue );
    Json::Value err( Json::objectValue );
    err["code"] = "plan_request";
    err["parameter"] = "steps";
    err["message"] = "Envelope contains a 'steps' array and must be routed through plan "
                     "approval, not dispatched as a single tool call.";
    errs.append( err );
    result["errors"] = errs;
    result["warnings"] = Json::Value( Json::arrayValue );
    return result;
  }

  // Interaction actions bypass algorithm validation — parameter shape is the
  // handler's responsibility.
  if ( isInteractionAction( parsed.name ) )
  {
    result["valid"] = true;
    result["errors"] = Json::Value( Json::arrayValue );
    result["warnings"] = Json::Value( Json::arrayValue );
    return result;
  }

  const std::string algorithmId = resolveAlgorithmId( parsed.name );
  const auto adapter = AtomicAlgorithmRegistry::instance().findAdapter( algorithmId );
  if ( !adapter )
  {
    result["valid"] = false;
    Json::Value errs( Json::arrayValue );
    Json::Value err( Json::objectValue );
    err["code"] = "algorithm_not_registered";
    err["parameter"] = "";
    err["message"] = "Algorithm not registered: " + parsed.name;
    errs.append( err );
    result["errors"] = errs;
    result["warnings"] = Json::Value( Json::arrayValue );
    return result;
  }

  const ParameterValidationResult validation =
    validateParameters( parsed.arguments, adapter->descriptor(), UnknownParameterPolicy::Warn );
  result["valid"] = validation.ok();
  Json::Value errs( Json::arrayValue );
  for ( const auto &e : validation.errors ) errs.append( e.toJson() );
  result["errors"] = errs;
  Json::Value warns( Json::arrayValue );
  for ( const auto &w : validation.warnings ) warns.append( w.toJson() );
  result["warnings"] = warns;
  return result;
}

ToolCallClassification ToolCallDispatcher::classify( const Json::Value &envelope ) const
{
  const ParsedEnvelope parsed = parseEnvelope( envelope );
  if ( !parsed.valid )
    return ToolCallClassification::Invalid;

  // PlanRequest wins over name resolution: an envelope whose arguments carry a
  // top-level `steps` array is a multi-step plan, whatever the name says.
  if ( isPlanRequest( parsed ) )
    return ToolCallClassification::PlanRequest;

  // Interaction actions (view:, roi:, canvas:, layer:) classify as ToolCall when
  // an interaction action handler or canvas action handler is wired.
  if ( isInteractionAction( parsed.name ) )
  {
    if ( mInteractionActionHandler )
      return ToolCallClassification::ToolCall;
    if ( isCanvasAction( parsed.name ) && mCanvasActionHandler )
      return ToolCallClassification::ToolCall;
    return ToolCallClassification::Invalid;
  }

  if ( AtomicAlgorithmRegistry::instance().findAdapter( resolveAlgorithmId( parsed.name ) ) )
    return ToolCallClassification::ToolCall;

  return ToolCallClassification::Invalid;
}

QString ToolCallDispatcher::rejectionReason( const Json::Value &envelope ) const
{
  return rejectionReasonFor( parseEnvelope( envelope ) );
}

bool ToolCallDispatcher::submit( const Json::Value &envelope, CompletionCallback onComplete,
                                 QString *errorOut, long *taskIdOut )
{
  return submitParsed( parseEnvelope( envelope ), std::move( onComplete ), errorOut, taskIdOut,
                       /*allowWatcher=*/true );
}

bool ToolCallDispatcher::submitParsed( const ParsedEnvelope &parsed, CompletionCallback onComplete,
                                       QString *errorOut, long *taskIdOut, bool allowWatcher )
{
  const QString reason = rejectionReasonFor( parsed );
  if ( !reason.isEmpty() )
  {
    if ( errorOut )
      *errorOut = reason;
    return false;
  }

  // Interaction / canvas actions run synchronously in-process via their handler — no
  // task id, no Task Center submission, no completion watcher. The handler's result is
  // delivered through the same CompletionCallback so dispatchAndAwait()'s await
  // loop works uniformly. The caller (dispatchAndAwait) re-enters from the same
  // thread, so onComplete fires inline.
  if ( isInteractionAction( parsed.name ) )
  {
    Json::Value result;
    if ( mInteractionActionHandler )
    {
      result = mInteractionActionHandler( parsed.name, parsed.arguments );
    }
    else if ( isCanvasAction( parsed.name ) && mCanvasActionHandler )
    {
      const std::string action = parsed.name.substr( 7 ); // strip "canvas:"
      result = mCanvasActionHandler( action, parsed.arguments );
    }

    if ( onComplete )
      onComplete( result );

    if ( taskIdOut )
      *taskIdOut = 9000001; // reserved sentinel for interaction tools
    return true;
  }

  const std::string algorithmId = resolveAlgorithmId( parsed.name );
  const long taskId = mSink ? mSink( QString::fromStdString( algorithmId ), jsonParamsToVariantMap( parsed.arguments ) ) : -1;
  if ( taskId <= 0 )
  {
    if ( errorOut )
    {
      *errorOut = QStringLiteral( "Submission sink rejected the tool call (invalid task id)." );
    }
    return false;
  }

  if ( taskIdOut )
    *taskIdOut = taskId;

  // GOAL 04 (run history): record this dispatcher-mediated flow's surface
  // provenance ("mcp"/"agent"/…) — the terminal record written by
  // TaskCenter::fireTaskCompletionCallbacks uses the note over the generic
  // task source tag (DECISIONS D-07).
  sicnu::run_history::noteTaskSurface( taskId, mSourceTag.toStdString() );

  if ( allowWatcher && mWatcher )
  {
    mWatcher( taskId, std::move( onComplete ) );
  }
  return true;
}

Json::Value ToolCallDispatcher::dispatchAndAwait( const Json::Value &envelope, std::chrono::milliseconds timeout )
{
  const ParsedEnvelope parsed = parseEnvelope( envelope );

  // Production wiring (Task Center flavor) provides an event-loop-free sync
  // await on the ExecutionPlane: the wakeup rides a thread-safe completion
  // channel and the payload commit runs on this (owning) thread, so blocking
  // here can never wedge a queued delivery (#559). The watcher is NOT
  // registered on this path — the commit is owned by the sync await, exactly
  // once.
  if ( mSyncAwait )
  {
    // Interaction actions deliver their payload inline through this callback;
    // algorithm tasks ignore it (taskId > 0 ≠ sentinel) and await below.
    auto inlineResult = std::make_shared<Json::Value>();
    long taskId = -1;
    QString error;
    if ( !submitParsed( parsed,
                        [inlineResult]( const Json::Value &payload ) { *inlineResult = payload; },
                        &error, &taskId, /*allowWatcher=*/false ) )
    {
      Json::Value errorResult( Json::objectValue );
      errorResult["status"] = "error";
      errorResult["errorMessage"] = error.toStdString();
      return errorResult;
    }
    if ( taskId == 9000001 )
      return *inlineResult; // interaction action: already delivered synchronously
    return mSyncAwait( taskId, timeout );
  }

  struct AwaitState
  {
    std::mutex mutex;
    std::condition_variable cv;
    bool done = false;
    Json::Value captured;
  };

  auto state = std::make_shared<AwaitState>();

  QString error;
  const bool submitted = submitParsed( parsed, [state]( const Json::Value &resultPayload ) {
    {
      std::lock_guard<std::mutex> lock( state->mutex );
      state->captured = resultPayload;
      state->done = true;
    }
    state->cv.notify_all();
  }, &error, nullptr, /*allowWatcher=*/true );

  if ( !submitted )
  {
    Json::Value errorResult( Json::objectValue );
    errorResult["status"] = "error";
    errorResult["errorMessage"] = error.toStdString();
    return errorResult;
  }

  if ( QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread() )
  {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    while ( true )
    {
      {
        std::lock_guard<std::mutex> lock( state->mutex );
        if ( state->done )
          return state->captured;
      }
      if ( std::chrono::steady_clock::now() >= deadline )
        break;
      // ExcludeUserInputEvents: pumping AllEvents here let a user click
      // (menu → dispatch another tool call) re-enter this await loop while
      // the first dispatch is still live. Timers and network delivers — what
      // the awaited task actually needs — are still serviced (#634).
      QCoreApplication::processEvents( QEventLoop::ExcludeUserInputEvents, 50 );
      std::unique_lock<std::mutex> lock( state->mutex );
      state->cv.wait_for( lock, std::chrono::milliseconds( 10 ), [state]() { return state->done; } );
      if ( state->done )
        return state->captured;
    }
    Json::Value errorResult( Json::objectValue );
    errorResult["status"] = "error";
    errorResult["errorMessage"] = "Tool call timed out";
    return errorResult;
  }

  std::unique_lock<std::mutex> lock( state->mutex );
  if ( !state->cv.wait_for( lock, timeout, [state]() { return state->done; } ) )
  {
    Json::Value errorResult( Json::objectValue );
    errorResult["status"] = "error";
    errorResult["errorMessage"] = "Tool call timed out";
    return errorResult;
  }
  return state->captured;
}

Json::Value ToolCallDispatcher::submitBlocking( const Json::Value &envelope, std::chrono::milliseconds timeout )
{
  return dispatchAndAwait( envelope, timeout );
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
        payload["assetKind"] = assetKindLabelImpl( info.outputLayerPath, info.algorithmId ).toStdString();

        if ( verificationHandler )
        {
          const Json::Value verification = verificationHandler( QString::fromStdString( committedPath ),
                                                                  assetKindLabelImpl( info.outputLayerPath, info.algorithmId ) );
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

void ToolCallDispatcher::rollbackVerificationFailure( Json::Value &payload ) const
{
  rollbackVerificationFailure( payload, mDataManager );
}

void ToolCallDispatcher::rollbackVerificationFailure( Json::Value &payload, sicnu::data::DataManager *manager )
{
  if ( !manager )
    return;
  // Only roll back when we actually committed (assetId present) and verification
  // downgraded the payload to error with verified == false.
  const bool hasAsset = payload.isMember( "assetId" ) && payload["assetId"].isString()
                        && !payload["assetId"].asString().empty();
  const bool verifiedFailed = payload.isMember( "verified" ) && !payload["verified"].asBool()
                              && payload.isMember( "status" ) && payload["status"].asString() == "error";
  if ( !hasAsset || !verifiedFailed )
    return;
  const QString assetIdStr = QString::fromStdString( payload["assetId"].asString() );
  const auto assetIdOpt = sicnu::data::AssetId::fromString( assetIdStr );
  if ( !assetIdOpt.has_value() || assetIdOpt->isNull() )
    return;
  const sicnu::data::AssetId assetId = *assetIdOpt;
  // Must run on DataManager owning thread; our production callers (ExecutionPlane
  // watch bridge / sync waiter) are on that thread (see tool_call_dispatcher_task_center).
  if ( QThread::currentThread() != manager->thread() )
  {
    // Best-effort: schedule removal; do not block. The insulator guarantee is
    // still met — the asset will be gone before the next event-loop turn.
    QMetaObject::invokeMethod( manager,
                              [manager, assetId]() {
                                if ( !manager || assetId.isNull() )
                                  return;
                                if ( manager->asset( assetId ).has_value() )
                                {
                                  // TaskTemporary assets from commits are deletable;
                                  // reap removes catalog entry and deletes the file.
                                  const auto result = manager->reap( sicnu::data::ReapRequest{ assetId } );
                                  if ( !result.unloaded && !result.diagnostics.isEmpty() )
                                  {
                                    // Fallback: try cascade unload if reap refused due to lease
                                    const auto plan = manager->planUnload( assetId ).confirmedCascade();
                                    const auto unloadResult = manager->unload( plan );
                                    // Deferred path: no payload left to annotate; log the
                                    // failures instead of discarding them silently (#703).
                                    if ( !unloadResult )
                                    {
                                      for ( const auto &diagnostic : result.diagnostics )
                                        qWarning() << "ToolCallDispatcher: rollback reap refused:"
                                                   << diagnostic.message;
                                      for ( const auto &diagnostic : unloadResult.diagnostics() )
                                        qWarning() << "ToolCallDispatcher: rollback unload failed:"
                                                   << diagnostic.message;
                                    }
                                  }
                                }
                              },
                              Qt::QueuedConnection );
    return;
  }
  if ( manager->asset( assetId ).has_value() )
  {
    const auto result = manager->reap( sicnu::data::ReapRequest{ assetId } );
    if ( !result.unloaded && !result.diagnostics.isEmpty() )
    {
      const auto plan = manager->planUnload( assetId ).confirmedCascade();
      const auto unloadResult = manager->unload( plan );
      // Surface the rollback failures in the returned payload (#703) instead
      // of (void)-discarding them: the caller sees WHY the asset survived.
      Json::Value rollbackErrors( Json::arrayValue );
      for ( const auto &diagnostic : result.diagnostics )
        rollbackErrors.append( QStringLiteral( "rollback reap: %1" )
                                 .arg( diagnostic.message ).toStdString() );
      if ( !unloadResult )
      {
        for ( const auto &diagnostic : unloadResult.diagnostics() )
          rollbackErrors.append( QStringLiteral( "rollback unload: %1" )
                                   .arg( diagnostic.message ).toStdString() );
      }
      if ( !rollbackErrors.empty() )
        payload["rollbackErrors"] = rollbackErrors;
    }
  }
}

} // namespace sicnu::processing
