#include "conversation_checkpoint_store.h"

#include "agent_ops/secret_redactor.h"
#include "platform/durable_sidecar.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QLockFile>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QUuid>

#include <algorithm>
#include <cmath>

#include <utility>

namespace sicnu::agent::runtime
{
namespace
{
using Store = ConversationCheckpointStore;
using Binding = ConversationCheckpointBinding;
using WriteResult = ConversationCheckpointWriteResult;
using ExecutionRef = ConversationExecutionReference;

struct State
{
  bool found = false;
  QJsonObject checkpoint;
  QByteArray checkpointJson;
  QString checkpointSha256;
  QString restoreMode;
  QString migratedFrom;
  QString interruptedRunId;
  QList<ExecutionRef> executionRefs;
  QString error;
};

// Version admission table (GOAL default): the pinned runtime restores fully,
// the previous product release downgrades to history-only display data, a
// newer semantic version is refused as produced-by-newer-runtime and every
// other value is refused as unsupported. Keep these two literals the only
// version knowledge in this store; the pinned value must move together with
// src/agent/runtime/pi_process.cpp and the vendor lock.
constexpr auto kPinnedPiVersion = "1.12.0";
constexpr auto kLegacyPiVersion = "1.11.0";

bool parseSemanticVersion( const QString &value, int (&parts)[3] )
{
  const QStringList segments = value.split( QLatin1Char( '.' ) );
  if ( segments.size() != 3 ) return false;
  for ( int index = 0; index < 3; ++index )
  {
    const QString &segment = segments[index];
    if ( segment.isEmpty() || segment.size() > 9 ) return false;
    for ( const QChar character : segment )
      if ( character < QLatin1Char( '0' ) || character > QLatin1Char( '9' ) ) return false;
    parts[index] = segment.toInt();
  }
  return true;
}

bool isSemanticVersionNewerThan( const QString &version, const char *baseline )
{
  int parsed[3] = {};
  int base[3] = {};
  if ( !parseSemanticVersion( version, parsed ) || !parseSemanticVersion( QLatin1String( baseline ), base ) ) return false;
  return parsed[0] != base[0] ? parsed[0] > base[0]
       : parsed[1] != base[1] ? parsed[1] > base[1]
       : parsed[2] > base[2];
}

QString restoreModeFor( const QString &version )
{
  if ( version == QLatin1String( kPinnedPiVersion ) ) return QStringLiteral( "full" );
  if ( version == QLatin1String( kLegacyPiVersion ) ) return QStringLiteral( "history-only" );
  return {};
}

QString sha256( const QByteArray &bytes )
{
  return QString::fromLatin1( QCryptographicHash::hash( bytes, QCryptographicHash::Sha256 ).toHex() );
}

bool identity( const QString &value )
{
  if ( value.isEmpty() || value.toUtf8().size() > 256 ) return false;
  for ( const QChar character : value )
    if ( character.unicode() < 0x20 || character.unicode() == 0x7f ) return false;
  return true;
}

bool digest( const QString &value )
{
  if ( value.size() != 64 ) return false;
  for ( const QChar character : value )
    if ( !( character >= QLatin1Char( '0' ) && character <= QLatin1Char( '9' ) )
         && !( character >= QLatin1Char( 'a' ) && character <= QLatin1Char( 'f' ) ) ) return false;
  return true;
}

bool validBinding( const Binding &binding )
{
  return identity( binding.projectId ) && identity( binding.conversationId ) && identity( binding.toolRevision )
    && digest( binding.sdkReceiptSha256 ) && digest( binding.systemPromptSha256 );
}

bool safeJobId( const QString &value )
{
  if ( value.isEmpty() ) return true;
  if ( !identity( value ) ) return false;
  for ( const QChar character : value )
    if ( !character.isLetterOrNumber() && character != QLatin1Char( '-' ) && character != QLatin1Char( '_' )
         && character != QLatin1Char( '.' ) && character != QLatin1Char( ':' ) ) return false;
  return true;
}

bool validRef( const ExecutionRef &ref )
{
  const QUuid boot( ref.processBootId );
  return ( ref.kind == ExecutionRef::Kind::Task || ref.kind == ExecutionRef::Kind::Pipeline )
    && ref.nativeId > 0 && ref.nativeId <= 9007199254740991LL && safeJobId( ref.jobId )
    && !boot.isNull() && boot.toString( QUuid::WithoutBraces ) == ref.processBootId
    && ( ref.kind == ExecutionRef::Kind::Task || ref.jobId.isEmpty() );
}

QJsonArray refsToJson( const QList<ExecutionRef> &refs )
{
  QJsonArray array;
  for ( const auto &ref : refs )
    array.append( QJsonObject{ { QStringLiteral( "kind" ), ref.kind == ExecutionRef::Kind::Task ? QStringLiteral( "task" ) : QStringLiteral( "pipeline" ) },
      { QStringLiteral( "nativeId" ), ref.nativeId }, { QStringLiteral( "jobId" ), ref.jobId }, { QStringLiteral( "processBootId" ), ref.processBootId } } );
  return array;
}

bool exactKeys( const QJsonObject &object, const QSet<QString> &keys, const QSet<QString> &optional = {} )
{
  if ( object.size() < keys.size() || object.size() > keys.size() + optional.size() ) return false;
  for ( auto it = object.begin(); it != object.end(); ++it )
    if ( !keys.contains( it.key() ) && !optional.contains( it.key() ) ) return false;
  return true;
}

QString parseObject( const QByteArray &bytes, QJsonObject &object )
{
  QStringDecoder decoder( QStringDecoder::Utf8, QStringDecoder::Flag::Stateless );
  const QString decoded = decoder.decode( bytes );
  if ( decoder.hasError() || decoded.toUtf8() != bytes ) return QStringLiteral( "checkpoint_invalid_json" );
  QJsonParseError error;
  const auto document = QJsonDocument::fromJson( bytes, &error );
  if ( error.error != QJsonParseError::NoError || !document.isObject() ) return QStringLiteral( "checkpoint_invalid_json" );
  object = document.object();
  return {};
}

QString validateCheckpoint( const Binding &binding, const QByteArray &bytes,
                            QJsonObject &checkpoint, QByteArray &compact, QString &restoreMode )
{
  if ( bytes.size() > Store::kMaxCheckpointBytes ) return QStringLiteral( "checkpoint_too_large" );
  if ( const QString error = parseObject( bytes, checkpoint ); !error.isEmpty() ) return error;
  const QSet<QString> keys{ QStringLiteral( "schema" ), QStringLiteral( "piVersion" ), QStringLiteral( "checkpointId" ),
    QStringLiteral( "conversationId" ), QStringLiteral( "projectId" ), QStringLiteral( "completedRunId" ),
    QStringLiteral( "toolRevision" ), QStringLiteral( "sdkReceiptSha256" ), QStringLiteral( "systemPromptSha256" ),
    QStringLiteral( "status" ), QStringLiteral( "header" ), QStringLiteral( "entries" ), QStringLiteral( "leafId" ) };
  if ( !exactKeys( checkpoint, keys ) ) return QStringLiteral( "checkpoint_invalid" );
  if ( checkpoint.value( QStringLiteral( "schema" ) ).toString() != QLatin1String( "sicnu.pi-checkpoint/1" ) )
    return QStringLiteral( "checkpoint_invalid" );
  const QString piVersion = checkpoint.value( QStringLiteral( "piVersion" ) ).toString();
  const QString mode = restoreModeFor( piVersion );
  if ( mode.isEmpty() && isSemanticVersionNewerThan( piVersion, kPinnedPiVersion ) )
    return QStringLiteral( "checkpoint-newer-than-runtime" );
  if ( mode.isEmpty() ) return QStringLiteral( "checkpoint-unsupported-version" );
  restoreMode = mode;
  if ( checkpoint.value( QStringLiteral( "status" ) ).toString() != QLatin1String( "completed" ) )
    return QStringLiteral( "checkpoint_not_completed" );
  for ( const QString &key : { QStringLiteral( "checkpointId" ), QStringLiteral( "conversationId" ), QStringLiteral( "projectId" ),
                              QStringLiteral( "completedRunId" ), QStringLiteral( "toolRevision" ) } )
    if ( !checkpoint.value( key ).isString() || !identity( checkpoint.value( key ).toString() ) )
      return QStringLiteral( "checkpoint_invalid" );
  // Runtime-dependent facts (SDK receipt hash, tool catalog revision, system
  // prompt hash) legitimately change across an SDK upgrade: a genuine legacy
  // record stores that release's values and can never match the pinned
  // admission table therefore binds history-only records to the stable
  // identities (project + conversation) and keeps the strict five-way binding
  // only for full restores. The digest fields stay structurally validated.
  const bool historyOnly = mode == QLatin1String( "history-only" );
  for ( const QString &key : { QStringLiteral( "sdkReceiptSha256" ), QStringLiteral( "systemPromptSha256" ) } )
    if ( !checkpoint.value( key ).isString() || !digest( checkpoint.value( key ).toString() ) )
      return QStringLiteral( "checkpoint_invalid" );
  if ( checkpoint.value( QStringLiteral( "projectId" ) ).toString() != binding.projectId
       || checkpoint.value( QStringLiteral( "conversationId" ) ).toString() != binding.conversationId )
    return QStringLiteral( "checkpoint_binding_mismatch" );
  if ( !historyOnly
       && ( checkpoint.value( QStringLiteral( "sdkReceiptSha256" ) ).toString() != binding.sdkReceiptSha256
            || checkpoint.value( QStringLiteral( "toolRevision" ) ).toString() != binding.toolRevision
            || checkpoint.value( QStringLiteral( "systemPromptSha256" ) ).toString() != binding.systemPromptSha256 ) )
    return QStringLiteral( "checkpoint_binding_mismatch" );
  // SDK entry/tree/tool-pair validation remains in the Node module. Do not
  // create a second implementation of that versioned format in this store.
  const auto header = checkpoint.value( QStringLiteral( "header" ) ).toObject();
  if ( !checkpoint.value( QStringLiteral( "header" ) ).isObject()
       || header.value( QStringLiteral( "type" ) ).toString() != QLatin1String( "session" )
       || header.value( QStringLiteral( "version" ) ).toDouble( -1 ) != 3
       || !header.value( QStringLiteral( "id" ) ).isString() || !identity( header.value( QStringLiteral( "id" ) ).toString() )
       || !checkpoint.value( QStringLiteral( "entries" ) ).isArray() || checkpoint.value( QStringLiteral( "entries" ) ).toArray().isEmpty()
       || !checkpoint.value( QStringLiteral( "leafId" ) ).isString() || !identity( checkpoint.value( QStringLiteral( "leafId" ) ).toString() ) )
    return QStringLiteral( "checkpoint_invalid" );
  compact = QJsonDocument( checkpoint ).toJson( QJsonDocument::Compact );
  if ( compact.size() > Store::kMaxCheckpointBytes ) return QStringLiteral( "checkpoint_too_large" );
  return {};
}

QString storagePath( const QString &directory, const Binding &binding )
{
  const QJsonArray ids{ binding.projectId, binding.conversationId };
  return QDir( directory ).filePath( sha256( QJsonDocument( ids ).toJson( QJsonDocument::Compact ) ) + QStringLiteral( ".conversation.json" ) );
}

QString checkDirectory( const QString &directory, bool create )
{
  if ( !QDir::isAbsolutePath( directory ) || directory.contains( QChar::Null ) || directory.toUtf8().size() > 32768 )
    return QStringLiteral( "checkpoint_store_directory_invalid" );
  QFileInfo info( directory );
  if ( info.isSymLink() ) return QStringLiteral( "checkpoint_store_path_refused" );
  if ( !info.exists() )
  {
    if ( !create ) return {};
    if ( !QDir().mkpath( directory ) ) return QStringLiteral( "checkpoint_store_unavailable" );
    info.refresh();
  }
  if ( !info.isDir() ) return QStringLiteral( "checkpoint_store_path_refused" );
  return {};
}

QString checkFile( const QString &path )
{
  const QFileInfo info( path );
  if ( info.isSymLink() || ( info.exists() && !info.isFile() ) ) return QStringLiteral( "checkpoint_store_path_refused" );
  return {};
}

State readState( const QString &path, const Binding &binding )
{
  State state;
  if ( const QString error = checkFile( path ); !error.isEmpty() ) { state.error = error; return state; }
  const auto loaded = platform::sidecar::read( path.toUtf8().toStdString(), {}, Store::kMaxStoreBytes );
  if ( loaded.source == platform::sidecar::ReadSource::Missing ) return state;
  if ( loaded.source != platform::sidecar::ReadSource::Main )
  { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  state.found = true;
  QJsonObject envelope;
  const QByteArray bytes( loaded.bytes.data(), static_cast<qsizetype>( loaded.bytes.size() ) );
  if ( !parseObject( bytes, envelope ).isEmpty() ) { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  const QSet<QString> keys{ QStringLiteral( "schema" ), QStringLiteral( "projectId" ), QStringLiteral( "conversationId" ),
    QStringLiteral( "checkpoint" ), QStringLiteral( "checkpointSha256" ), QStringLiteral( "incompleteRunId" ), QStringLiteral( "executionRefs" ) };
  // restoreMode/migratedFrom are written by this version of the store and are
  // derived from the checkpoint when an older envelope omits them. A recorded
  // mode that contradicts the payload version is corruption, not metadata.
  const QSet<QString> optionalKeys{ QStringLiteral( "restoreMode" ), QStringLiteral( "migratedFrom" ) };
  if ( !exactKeys( envelope, keys, optionalKeys ) ) { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  for ( const QString &key : optionalKeys )
    if ( envelope.contains( key ) && !envelope.value( key ).isString() )
    { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  if ( envelope.value( QStringLiteral( "schema" ) ).toString() != QLatin1String( "sicnu.pi-conversation-store/1" ) )
  { state.error = QStringLiteral( "checkpoint_store_version_unsupported" ); return state; }
  if ( envelope.value( QStringLiteral( "projectId" ) ).toString() != binding.projectId
       || envelope.value( QStringLiteral( "conversationId" ) ).toString() != binding.conversationId )
  { state.error = QStringLiteral( "checkpoint_binding_mismatch" ); return state; }
  if ( !envelope.value( QStringLiteral( "incompleteRunId" ) ).isString()
       || !envelope.value( QStringLiteral( "checkpointSha256" ) ).isString() )
  { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  state.interruptedRunId = envelope.value( QStringLiteral( "incompleteRunId" ) ).toString();
  if ( !state.interruptedRunId.isEmpty() && !identity( state.interruptedRunId ) )
  { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  if ( !envelope.value( QStringLiteral( "executionRefs" ) ).isArray()
       || envelope.value( QStringLiteral( "executionRefs" ) ).toArray().size() > Store::kMaxExecutionRefs )
  { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  QSet<QString> seenRefs;
  for ( const auto &value : envelope.value( QStringLiteral( "executionRefs" ) ).toArray() )
  {
    const QJsonObject object = value.toObject();
    if ( !value.isObject() || !exactKeys( object, { QStringLiteral( "kind" ), QStringLiteral( "nativeId" ), QStringLiteral( "jobId" ), QStringLiteral( "processBootId" ) } )
         || !object.value( QStringLiteral( "nativeId" ) ).isDouble() || !object.value( QStringLiteral( "jobId" ) ).isString()
         || !object.value( QStringLiteral( "processBootId" ) ).isString() )
    { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
    const QString kind = object.value( QStringLiteral( "kind" ) ).toString();
    const double nativeId = object.value( QStringLiteral( "nativeId" ) ).toDouble();
    if ( ( kind != QLatin1String( "task" ) && kind != QLatin1String( "pipeline" ) )
         || !std::isfinite( nativeId ) || nativeId < 1 || nativeId > 9007199254740991.0 || std::floor( nativeId ) != nativeId )
    { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
    const ExecutionRef ref{ kind == QLatin1String( "task" ) ? ExecutionRef::Kind::Task : ExecutionRef::Kind::Pipeline,
      static_cast<qint64>( nativeId ), object.value( QStringLiteral( "jobId" ) ).toString(), object.value( QStringLiteral( "processBootId" ) ).toString() };
    const QString refKey = kind + QLatin1Char( ':' ) + QString::number( ref.nativeId ) + QLatin1Char( ':' ) + ref.processBootId;
    if ( !validRef( ref ) || seenRefs.contains( refKey ) || state.interruptedRunId.isEmpty() )
    { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
    seenRefs.insert( refKey );
    state.executionRefs.append( ref );
  }
  state.checkpointSha256 = envelope.value( QStringLiteral( "checkpointSha256" ) ).toString();
  const auto payload = envelope.value( QStringLiteral( "checkpoint" ) );
  if ( payload.isNull() )
  {
    if ( !state.checkpointSha256.isEmpty() ) state.error = QStringLiteral( "checkpoint_store_corrupt" );
    return state;
  }
  if ( !payload.isObject() ) { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
  QString mode;
  state.error = validateCheckpoint( binding, QJsonDocument( payload.toObject() ).toJson( QJsonDocument::Compact ),
                                    state.checkpoint, state.checkpointJson, mode );
  if ( state.error.isEmpty() )
  {
    const QString recordedMode = envelope.value( QStringLiteral( "restoreMode" ) ).toString();
    if ( !recordedMode.isEmpty() && recordedMode != mode )
    { state.error = QStringLiteral( "checkpoint_store_corrupt" ); return state; }
    state.restoreMode = mode;
    const QString recordedFrom = envelope.value( QStringLiteral( "migratedFrom" ) ).toString();
    state.migratedFrom = mode == QLatin1String( "history-only" )
      ? ( recordedFrom.isEmpty() ? state.checkpoint.value( QStringLiteral( "piVersion" ) ).toString() : recordedFrom )
      : recordedFrom;
  }
  if ( state.error.isEmpty() && ( !digest( state.checkpointSha256 ) || sha256( state.checkpointJson ) != state.checkpointSha256 ) )
    state.error = QStringLiteral( "checkpoint_store_corrupt" );
  return state;
}

/// Bearer / sk- tokens inside message text. Key-name redaction does not see
/// them. Returns the original value when nothing changes so a clean
/// checkpoint keeps its bytes and digest.
QJsonValue scrubTokenValues( const QJsonValue &value, bool *changed )
{
  if ( value.isArray() )
  {
    const QJsonArray source = value.toArray();
    QJsonArray array;
    bool any = false;
    for ( const QJsonValue &item : source )
    {
      bool itemChanged = false;
      array.append( scrubTokenValues( item, &itemChanged ) );
      any = any || itemChanged;
    }
    if ( !any )
      return value;
    if ( changed )
      *changed = true;
    return array;
  }
  if ( value.isObject() )
  {
    const QJsonObject source = value.toObject();
    QJsonObject object;
    bool any = false;
    for ( auto it = source.begin(); it != source.end(); ++it )
    {
      bool itemChanged = false;
      object.insert( it.key(), scrubTokenValues( it.value(), &itemChanged ) );
      any = any || itemChanged;
    }
    if ( !any )
      return value;
    if ( changed )
      *changed = true;
    return object;
  }
  if ( value.isString() )
  {
    const QString original = value.toString();
    const QString scrubbed = QString::fromStdString(
      sicnu::agent_ops::redactSecretText( original.toStdString() ) );
    if ( scrubbed == original )
      return value;
    if ( changed )
      *changed = true;
    return scrubbed;
  }
  return value;
}

WriteResult publish( const QString &path, const Binding &binding, const State &state )
{
  QJsonValue checkpointValue = state.checkpoint.isEmpty() ? QJsonValue( QJsonValue::Null )
                                                          : QJsonValue( state.checkpoint );
  QString checkpointSha = state.checkpointSha256;
  if ( !state.checkpoint.isEmpty() )
  {
    bool changed = false;
    const QJsonValue scrubbed = scrubTokenValues( state.checkpoint, &changed );
    if ( changed && scrubbed.isObject() )
    {
      checkpointValue = scrubbed;
      checkpointSha = sha256( QJsonDocument( scrubbed.toObject() ).toJson( QJsonDocument::Compact ) );
    }
  }
  const QJsonObject envelope{ { QStringLiteral( "schema" ), QStringLiteral( "sicnu.pi-conversation-store/1" ) },
    { QStringLiteral( "projectId" ), binding.projectId }, { QStringLiteral( "conversationId" ), binding.conversationId },
    { QStringLiteral( "checkpoint" ), checkpointValue },
    { QStringLiteral( "checkpointSha256" ), checkpointSha }, { QStringLiteral( "incompleteRunId" ), state.interruptedRunId },
    { QStringLiteral( "executionRefs" ), refsToJson( state.executionRefs ) },
    { QStringLiteral( "restoreMode" ), state.restoreMode }, { QStringLiteral( "migratedFrom" ), state.migratedFrom } };
  const QByteArray bytes = QJsonDocument( envelope ).toJson( QJsonDocument::Compact );
  if ( bytes.size() > Store::kMaxStoreBytes ) return { false, QStringLiteral( "checkpoint_too_large" ) };
  platform::sidecar::WriteRequest request;
  request.targetPath = path.toUtf8().toStdString();
  request.bytes.assign( bytes.constData(), static_cast<std::size_t>( bytes.size() ) );
  request.lastGoodSuffix.clear();
  request.maxBytes = Store::kMaxStoreBytes;
  const auto written = platform::sidecar::write( request );
  if ( written ) return { true, {} };
  if ( written.status == platform::sidecar::WriteStatus::VerifyFailed )
    return { true, QStringLiteral( "checkpoint_store_verify_failed" ) };
  return { false, QStringLiteral( "checkpoint_store_write_failed" ) };
}

template <typename Mutation>
WriteResult mutate( const QString &directory, const Binding &binding, Mutation mutation )
{
  if ( !validBinding( binding ) ) return { false, QStringLiteral( "checkpoint_store_invalid_binding" ) };
  if ( const QString error = checkDirectory( directory, true ); !error.isEmpty() ) return { false, error };
  const QString path = storagePath( directory, binding );
  if ( const QString error = checkFile( path ); !error.isEmpty() ) return { false, error };
  if ( const QString error = checkFile( path + QStringLiteral( ".lock" ) ); !error.isEmpty() ) return { false, error };
  QLockFile lock( path + QStringLiteral( ".lock" ) );
  if ( !lock.tryLock( 0 ) ) return { false, QStringLiteral( "checkpoint_store_busy" ) };
  State state = readState( path, binding );
  if ( !state.error.isEmpty() ) return { false, state.error };
  if ( const QString error = mutation( state ); !error.isEmpty() ) return { false, error };
  return publish( path, binding, state );
}
} // namespace

ConversationCheckpointStore::ConversationCheckpointStore( const QString &absoluteDirectory )
  : m_directory( QDir::cleanPath( absoluteDirectory ) )
{
}

ConversationCheckpointWriteResult ConversationCheckpointStore::saveCompleted(
  const ConversationCheckpointBinding &binding, const QByteArray &checkpointJson ) const
{
  if ( !validBinding( binding ) ) return { false, QStringLiteral( "checkpoint_store_invalid_binding" ) };
  QJsonObject checkpoint;
  QByteArray compact;
  QString restoreMode;
  if ( const QString error = validateCheckpoint( binding, checkpointJson, checkpoint, compact, restoreMode ); !error.isEmpty() )
    return { false, error };
  return mutate( m_directory, binding, [&checkpoint, &compact, &restoreMode]( State &state ) -> QString {
    if ( !state.interruptedRunId.isEmpty()
         && state.interruptedRunId != checkpoint.value( QStringLiteral( "completedRunId" ) ).toString() )
      return QStringLiteral( "checkpoint_stale_run" );
    state.checkpoint = checkpoint;
    state.checkpointJson = compact;
    state.checkpointSha256 = sha256( compact );
    state.restoreMode = restoreMode;
    state.migratedFrom = restoreMode == QLatin1String( "history-only" )
      ? checkpoint.value( QStringLiteral( "piVersion" ) ).toString() : QString();
    state.interruptedRunId.clear();
    state.executionRefs.clear();
    return {};
  } );
}

ConversationCheckpointWriteResult ConversationCheckpointStore::markRunStarted(
  const ConversationCheckpointBinding &binding, const QString &runId ) const
{
  if ( !identity( runId ) ) return { false, QStringLiteral( "checkpoint_invalid_run" ) };
  return mutate( m_directory, binding, [&runId]( State &state ) -> QString {
    if ( !state.interruptedRunId.isEmpty() && state.interruptedRunId != runId ) return QStringLiteral( "checkpoint_interruption_pending" );
    if ( state.checkpoint.value( QStringLiteral( "completedRunId" ) ).toString() == runId ) return QStringLiteral( "checkpoint_run_reused" );
    if ( state.interruptedRunId.isEmpty() ) state.executionRefs.clear();
    state.interruptedRunId = runId;
    return {};
  } );
}

ConversationCheckpointWriteResult ConversationCheckpointStore::recordOwnedExecutions(
  const ConversationCheckpointBinding &binding, const QString &runId,
  const QList<ConversationExecutionReference> &refs ) const
{
  if ( !identity( runId ) ) return { false, QStringLiteral( "checkpoint_invalid_run" ) };
  if ( refs.size() > kMaxExecutionRefs ) return { false, QStringLiteral( "checkpoint_execution_refs_too_large" ) };
  for ( const auto &ref : refs ) if ( !validRef( ref ) ) return { false, QStringLiteral( "checkpoint_execution_ref_invalid" ) };
  return mutate( m_directory, binding, [&runId, &refs]( State &state ) -> QString {
    if ( state.interruptedRunId != runId ) return QStringLiteral( "checkpoint_stale_run" );
    for ( const auto &ref : refs )
    {
      auto found = std::find_if( state.executionRefs.begin(), state.executionRefs.end(), [&ref]( const ExecutionRef &old ) {
        return old.kind == ref.kind && old.nativeId == ref.nativeId && old.processBootId == ref.processBootId;
      } );
      if ( found == state.executionRefs.end() ) state.executionRefs.append( ref );
      else if ( !found->jobId.isEmpty() && !ref.jobId.isEmpty() && found->jobId != ref.jobId ) return QStringLiteral( "checkpoint_execution_identity_conflict" );
      else if ( !ref.jobId.isEmpty() ) found->jobId = ref.jobId;
    }
    if ( state.executionRefs.size() > Store::kMaxExecutionRefs ) return QStringLiteral( "checkpoint_execution_refs_too_large" );
    return {};
  } );
}

ConversationCheckpointWriteResult ConversationCheckpointStore::acknowledgeInterruption(
  const ConversationCheckpointBinding &binding, const QString &runId ) const
{
  if ( !identity( runId ) ) return { false, QStringLiteral( "checkpoint_invalid_run" ) };
  return mutate( m_directory, binding, [&runId]( State &state ) -> QString {
    if ( state.interruptedRunId != runId ) return QStringLiteral( "checkpoint_interruption_mismatch" );
    state.interruptedRunId.clear();
    state.executionRefs.clear();
    return {};
  } );
}

ConversationCheckpointLoadResult ConversationCheckpointStore::load( const ConversationCheckpointBinding &binding ) const
{
  if ( !validBinding( binding ) )
    return { false, {}, {}, {}, {}, {}, {}, QStringLiteral( "checkpoint_store_invalid_binding" ) };
  if ( const QString error = checkDirectory( m_directory, false ); !error.isEmpty() )
    return { false, {}, {}, {}, {}, {}, {}, error };
  const State state = readState( storagePath( m_directory, binding ), binding );
  if ( !state.error.isEmpty() ) return { state.found, {}, {}, {}, {}, {}, {}, state.error };
  return { state.found, state.checkpointJson, state.checkpointSha256, state.restoreMode, state.migratedFrom,
    state.interruptedRunId, state.executionRefs, {} };
}

// ── Conversation workbench (GOAL 04 WP D) ─────────────────────────────────
namespace
{

constexpr qsizetype kMaxListEntries = 512;

/// Light envelope parse shared by listing / fork / export: envelope-facts
/// only (the closed sicnu.pi-conversation-store/1 shape), never a second
/// implementation of the SDK entry semantics. Returns an empty object and
/// @p error set on refusal.
QJsonObject readEnvelopeLight( const QString &path, QString *error )
{
    if ( const QString fileError = checkFile( path ); !fileError.isEmpty() )
    {
        if ( error ) *error = fileError;
        return {};
    }
    const auto loaded = platform::sidecar::read( path.toUtf8().toStdString(), {}, Store::kMaxStoreBytes );
    if ( loaded.source == platform::sidecar::ReadSource::Missing )
    {
        if ( error ) *error = QStringLiteral( "checkpoint_not_found" );
        return {};
    }
    if ( loaded.source != platform::sidecar::ReadSource::Main )
    {
        if ( error ) *error = QStringLiteral( "checkpoint_store_corrupt" );
        return {};
    }
    const QByteArray bytes( loaded.bytes.data(), static_cast<qsizetype>( loaded.bytes.size() ) );
    QJsonObject envelope;
    if ( !parseObject( bytes, envelope ).isEmpty() )
    {
        if ( error ) *error = QStringLiteral( "checkpoint_store_corrupt" );
        return {};
    }
    if ( envelope.value( QStringLiteral( "schema" ) ).toString()
         != QLatin1String( "sicnu.pi-conversation-store/1" ) )
    {
        if ( error ) *error = QStringLiteral( "checkpoint_store_version_unsupported" );
        return {};
    }
    return envelope;
}

bool isCredentialLikeKey( const QString &key )
{
    static const char *kStems[] = {
        "password", "passwd", "pwd", "token", "secret", "apikey",
        "credential", "authorization", "privatekey", "accesskey",
    };
    // Separator/case-insensitive: "privateKey" and "PRIVATE-KEY" hit the
    // same stems as "private_key" (review 2-P2-1).
    QString normalized;
    normalized.reserve( key.size() );
    for ( const QChar c : key )
    {
        if ( c == QLatin1Char( '-' ) || c == QLatin1Char( '_' ) )
            continue;
        normalized.append( c.toLower() );
    }
    for ( const char *stem : kStems )
        if ( normalized.contains( QLatin1String( stem ) ) )
            return true;
    return false;
}

/// Machine-absolute path scrub (GOAL gate 4): whole-value absolute paths and
/// embedded POSIX/Windows path tokens reduce to their basename. A candidate
/// must start a "token" — string start or after whitespace/quote/open
/// bracket — so URL path segments ("https://host/data/scene.tif", where the
/// candidate "/data/…" is preceded by the host text) are never mangled
/// (review 2-P2-3); the whole-value URL keeps its nested path.
QString scrubPaths( const QString &value )
{
    static const QRegularExpression embeddedPosix(
        QStringLiteral( R"((?:^|(?<=[\s("'\[<{]))/(?:[\w.@+-]+/)+[\w.@+-]+)" ),
        QRegularExpression::DotMatchesEverythingOption |
            QRegularExpression::MultilineOption );
    static const QRegularExpression embeddedWindows(
        QStringLiteral( R"((?:^|(?<=[\s("'\[<{]))[A-Za-z]:\\(?:[\w.@+-]+\\)+[\w.@+-]+)" ),
        QRegularExpression::MultilineOption );
    QString result = value;
    QRegularExpressionMatchIterator it = embeddedPosix.globalMatch( result );
    while ( it.hasNext() )
    {
        const QRegularExpressionMatch match = it.next();
        const QString captured = match.captured( 0 );
        const qsizetype lastSlash = captured.lastIndexOf( QLatin1Char( '/' ) );
        result.replace( captured, captured.mid( lastSlash + 1 ) );
    }
    it = embeddedWindows.globalMatch( result );
    while ( it.hasNext() )
    {
        const QRegularExpressionMatch match = it.next();
        const QString captured = match.captured( 0 );
        const qsizetype lastSlash = captured.lastIndexOf( QLatin1Char( '\\' ) );
        result.replace( captured, captured.mid( lastSlash + 1 ) );
    }
    return result;
}

QJsonValue redactValue( const QJsonValue &value )
{
    if ( value.isArray() )
    {
        QJsonArray array;
        for ( const QJsonValue &item : value.toArray() )
            array.append( redactValue( item ) );
        return array;
    }
    if ( value.isObject() )
    {
        // Materialize first: iterating a temporary's begin()/end() leaves
        // the iterators dangling at the end of the for-init statement.
        const QJsonObject source = value.toObject();
        QJsonObject object;
        for ( auto it = source.begin(); it != source.end(); ++it )
        {
            if ( isCredentialLikeKey( it.key() ) )
                object.insert( it.key(), QStringLiteral( "[redacted]" ) );
            else
                object.insert( it.key(), redactValue( it.value() ) );
        }
        return object;
    }
    if ( value.isString() )
        return QString::fromStdString( sicnu::agent_ops::redactSecretText(
          scrubPaths( value.toString() ).toStdString() ) );
    return value;
}

QString messageText( const QJsonObject &message )
{
    const QJsonValue content = message.value( QStringLiteral( "content" ) );
    if ( content.isString() )
        return content.toString();
    QString text;
    for ( const QJsonValue &part : content.toArray() )
    {
        const QJsonObject block = part.toObject();
        if ( block.value( QStringLiteral( "type" ) ).toString() == QLatin1String( "text" ) )
            text += block.value( QStringLiteral( "text" ) ).toString();
    }
    return text;
}

/// Message bodies are data, not Markdown structure. A fence longer than any
/// backtick run in the body keeps headings/code fences inside the message
/// from forging the export document (review #2 P3).
QString fencedMessageText( const QString &text )
{
    int longestRun = 0;
    int run = 0;
    for ( const QChar c : text )
    {
        run = c == QLatin1Char( '`' ) ? run + 1 : 0;
        longestRun = std::max( longestRun, run );
    }
    const QString fence( std::max( 3, longestRun + 1 ), QLatin1Char( '`' ) );
    return fence + QStringLiteral( "\n" ) + text + QStringLiteral( "\n" ) + fence;
}

/// The leaf→root walk shared by listing, message-anchored forks and export.
/// A cycle/missing parent simply ends the chain; callers that require a
/// selected anchor validate membership before using it.
QList<QJsonObject> messageChain( const QJsonObject &checkpoint )
{
    QHash<QString, QJsonObject> byId;
    for ( const QJsonValue &value : checkpoint.value( QStringLiteral( "entries" ) ).toArray() )
    {
        const QJsonObject entry = value.toObject();
        byId.insert( entry.value( QStringLiteral( "id" ) ).toString(), entry );
    }
    QList<QJsonObject> messages;
    QSet<QString> visited;
    QString id = checkpoint.value( QStringLiteral( "leafId" ) ).toString();
    while ( !id.isEmpty() && byId.contains( id ) && !visited.contains( id )
            && visited.size() < 16384 )
    {
        visited.insert( id );
        const QJsonObject entry = byId.value( id );
        if ( entry.value( QStringLiteral( "type" ) ).toString() == QLatin1String( "message" ) )
            messages.prepend( entry.value( QStringLiteral( "message" ) ).toObject() );
        id = entry.value( QStringLiteral( "parentId" ) ).toString();
    }
    return messages;
}

} // namespace

QList<ConversationSummary> ConversationCheckpointStore::listConversations(
    const QString &projectId ) const
{
    QList<ConversationSummary> summaries;
    if ( const QString error = checkDirectory( m_directory, false ); !error.isEmpty() )
        return summaries;
    const QFileInfoList files =
        QDir( m_directory )
            .entryInfoList( { QStringLiteral( "*.conversation.json" ) }, QDir::Files,
                            QDir::Time | QDir::Reversed );
    for ( const QFileInfo &info : files )
    {
        if ( summaries.size() >= kMaxListEntries )
            break;
        QString error;
        const QJsonObject envelope = readEnvelopeLight( info.absoluteFilePath(), &error );
        if ( !error.isEmpty() || envelope.isEmpty() )
            continue; // corrupt/foreign files are skipped, never reset
        ConversationSummary summary;
        summary.projectId = envelope.value( QStringLiteral( "projectId" ) ).toString();
        summary.conversationId = envelope.value( QStringLiteral( "conversationId" ) ).toString();
        if ( summary.projectId.isEmpty() || summary.conversationId.isEmpty() )
            continue;
        if ( !projectId.isEmpty() && summary.projectId != projectId )
            continue;
        const QJsonObject checkpoint =
            envelope.value( QStringLiteral( "checkpoint" ) ).toObject();
        summary.status = checkpoint.value( QStringLiteral( "status" ) ).toString();
        summary.piVersion = checkpoint.value( QStringLiteral( "piVersion" ) ).toString();
        summary.restoreMode = envelope.value( QStringLiteral( "restoreMode" ) ).toString();
        if ( summary.restoreMode.isEmpty() )
            summary.restoreMode = restoreModeFor( summary.piVersion );
        summary.sizeBytes = info.size();
        summary.savedAtMs = info.lastModified().toMSecsSinceEpoch();
        summaries.append( summary );
    }
    return summaries;
}

QList<ConversationMessageSummary> ConversationCheckpointStore::listMessages(
    const QString &projectId, const QString &conversationId ) const
{
    QList<ConversationMessageSummary> messages;
    if ( !identity( projectId ) || !identity( conversationId ) )
        return messages;
    if ( const QString error = checkDirectory( m_directory, false ); !error.isEmpty() )
        return messages;
    const QString path = storagePath( m_directory, { projectId, conversationId, {}, {}, {} } );
    QLockFile lock( path + QStringLiteral( ".lock" ) );
    if ( !lock.tryLock( 0 ) )
        return messages;
    QString error;
    const QJsonObject envelope = readEnvelopeLight( path, &error );
    if ( !error.isEmpty() || envelope.isEmpty() )
        return messages;
    if ( envelope.value( QStringLiteral( "projectId" ) ).toString() != projectId
         || envelope.value( QStringLiteral( "conversationId" ) ).toString() != conversationId )
        return messages;
    const QJsonObject checkpoint = envelope.value( QStringLiteral( "checkpoint" ) ).toObject();
    if ( checkpoint.isEmpty()
         || checkpoint.value( QStringLiteral( "schema" ) ).toString()
                != QLatin1String( "sicnu.pi-checkpoint/1" )
         || checkpoint.value( QStringLiteral( "status" ) ).toString()
                != QLatin1String( "completed" ) )
        return messages;

    // The selector shows display text only, but it still re-redacts on read
    // exactly like export — legacy/corrupt captures must not leak a secret
    // into the workbench preview.
    const QJsonObject redacted = redactValue( checkpoint ).toObject();
    QHash<QString, QJsonObject> entries;
    for ( const QJsonValue &value : redacted.value( QStringLiteral( "entries" ) ).toArray() )
    {
        const QJsonObject entry = value.toObject();
        entries.insert( entry.value( QStringLiteral( "id" ) ).toString(), entry );
    }
    QSet<QString> ancestors;
    QString id = redacted.value( QStringLiteral( "leafId" ) ).toString();
    while ( !id.isEmpty() && entries.contains( id ) && !ancestors.contains( id )
            && ancestors.size() < 16384 )
    {
        ancestors.insert( id );
        id = entries.value( id ).value( QStringLiteral( "parentId" ) ).toString();
    }
    for ( const QJsonValue &value : redacted.value( QStringLiteral( "entries" ) ).toArray() )
    {
        const QJsonObject entry = value.toObject();
        const QString entryId = entry.value( QStringLiteral( "id" ) ).toString();
        if ( !ancestors.contains( entryId )
             || entry.value( QStringLiteral( "type" ) ).toString() != QLatin1String( "message" ) )
            continue;
        const QJsonObject message = entry.value( QStringLiteral( "message" ) ).toObject();
        QString preview = messageText( message );
        if ( preview.size() > 96 )
            preview = preview.left( 93 ) + QStringLiteral( "..." );
        preview.replace( QLatin1Char( '\n' ), QLatin1Char( ' ' ) );
        messages.append( { entryId, message.value( QStringLiteral( "role" ) ).toString(), preview } );
    }
    return messages;
}

ConversationForkResult ConversationCheckpointStore::forkConversation(
    const QString &projectId, const QString &sourceConversationId,
    const QString &newConversationId, const QString &messageId ) const
{
    if ( !identity( projectId ) || !identity( sourceConversationId )
         || !identity( newConversationId ) )
        return { false, {}, QStringLiteral( "checkpoint_store_invalid_binding" ) };
    if ( newConversationId == sourceConversationId )
        return { false, {}, QStringLiteral( "checkpoint_fork_same_conversation" ) };
    if ( const QString error = checkDirectory( m_directory, false ); !error.isEmpty() )
        return { false, {}, error };

    const QString sourcePath = storagePath(
        m_directory, { projectId, sourceConversationId, {}, {}, {} } );
    QLockFile sourceLock( sourcePath + QStringLiteral( ".lock" ) );
    if ( !sourceLock.tryLock( 0 ) )
        return { false, {}, QStringLiteral( "checkpoint_store_busy" ) };

    QString error;
    const QJsonObject envelope = readEnvelopeLight( sourcePath, &error );
    if ( !error.isEmpty() || envelope.isEmpty() )
        return { false, {}, error.isEmpty() ? QStringLiteral( "checkpoint_not_found" ) : error };
    if ( envelope.value( QStringLiteral( "projectId" ) ).toString() != projectId
         || envelope.value( QStringLiteral( "conversationId" ) ).toString()
                != sourceConversationId )
        return { false, {}, QStringLiteral( "checkpoint_binding_mismatch" ) };
    const QJsonObject sourceCheckpoint =
        envelope.value( QStringLiteral( "checkpoint" ) ).toObject();
    if ( sourceCheckpoint.isEmpty()
         || sourceCheckpoint.value( QStringLiteral( "schema" ) ).toString()
                != QLatin1String( "sicnu.pi-checkpoint/1" )
         || sourceCheckpoint.value( QStringLiteral( "status" ) ).toString()
                != QLatin1String( "completed" )
         || restoreModeFor(
                sourceCheckpoint.value( QStringLiteral( "piVersion" ) ).toString() )
                .isEmpty() )
        return { false, {}, QStringLiteral( "checkpoint_invalid" ) };
    // GOAL default 2: an interrupted/unacknowledged marker refuses the fork —
    // branch from the most recent valid checkpoint instead.
    if ( !envelope.value( QStringLiteral( "incompleteRunId" ) ).toString().isEmpty() )
        return { false, {}, QStringLiteral( "checkpoint_interruption_pending" ) };

    // The fork shares the history but is a NEW conversation: the checkpoint's
    // conversation identity is rewritten, the digest fields travel with the
    // history so the derived file passes its own binding validation.
    QJsonObject forkedCheckpoint = sourceCheckpoint;
    if ( !messageId.isEmpty() )
    {
        // Message-anchored fork: retain exactly the selected message's
        // ancestor chain and make that message the derived leaf. The source
        // checkpoint is never modified; an invalid/off-chain anchor refuses
        // and the UI points back to the most recent valid checkpoint.
        QHash<QString, QJsonObject> entries;
        for ( const QJsonValue &value : sourceCheckpoint.value( QStringLiteral( "entries" ) ).toArray() )
        {
            const QJsonObject entry = value.toObject();
            entries.insert( entry.value( QStringLiteral( "id" ) ).toString(), entry );
        }
        // The selector only offers the current leaf chain; enforce the same
        // invariant at the store seam so a caller cannot fork a stale side
        // branch that is no longer reachable from the checkpoint leaf.
        QSet<QString> leafAncestors;
        QString leaf = sourceCheckpoint.value( QStringLiteral( "leafId" ) ).toString();
        while ( !leaf.isEmpty() && entries.contains( leaf ) && !leafAncestors.contains( leaf )
                && leafAncestors.size() < 16384 )
        {
            leafAncestors.insert( leaf );
            leaf = entries.value( leaf ).value( QStringLiteral( "parentId" ) ).toString();
        }
        if ( !leaf.isEmpty() || !leafAncestors.contains( messageId ) )
            return { false, {}, QStringLiteral( "checkpoint_fork_message_invalid" ) };
        QSet<QString> ancestors;
        QString id = messageId;
        bool valid = entries.contains( id )
                     && entries.value( id ).value( QStringLiteral( "type" ) ).toString()
                            == QLatin1String( "message" );
        while ( valid && !id.isEmpty() && entries.contains( id ) && !ancestors.contains( id )
                && ancestors.size() < 16384 )
        {
            ancestors.insert( id );
            id = entries.value( id ).value( QStringLiteral( "parentId" ) ).toString();
        }
        if ( !valid || !id.isEmpty() )
            return { false, {}, QStringLiteral( "checkpoint_fork_message_invalid" ) };
        QJsonArray kept;
        for ( const QJsonValue &value : sourceCheckpoint.value( QStringLiteral( "entries" ) ).toArray() )
        {
            const QJsonObject entry = value.toObject();
            if ( ancestors.contains( entry.value( QStringLiteral( "id" ) ).toString() ) )
                kept.append( entry );
        }
        forkedCheckpoint.insert( QStringLiteral( "entries" ), kept );
        forkedCheckpoint.insert( QStringLiteral( "leafId" ), messageId );
    }
    forkedCheckpoint.insert( QStringLiteral( "conversationId" ), newConversationId );
    const ConversationCheckpointBinding forkBinding{
        projectId, newConversationId,
        sourceCheckpoint.value( QStringLiteral( "sdkReceiptSha256" ) ).toString(),
        sourceCheckpoint.value( QStringLiteral( "toolRevision" ) ).toString(),
        sourceCheckpoint.value( QStringLiteral( "systemPromptSha256" ) ).toString() };
    const QByteArray forkedJson =
        QJsonDocument( forkedCheckpoint ).toJson( QJsonDocument::Compact );
    // saveCompleted owns the derived file's sidecar durability and lock.
    const ConversationCheckpointWriteResult saved =
        saveCompleted( forkBinding, forkedJson );
    if ( !saved )
        return { false, {}, saved.error };
    return { true, newConversationId, {} };
}

ConversationExportResult ConversationCheckpointStore::exportConversation(
    const QString &projectId, const QString &conversationId, bool markdown ) const
{
    if ( !identity( projectId ) || !identity( conversationId ) )
        return { false, {}, QStringLiteral( "checkpoint_store_invalid_binding" ) };
    if ( const QString error = checkDirectory( m_directory, false ); !error.isEmpty() )
        return { false, {}, error };

    const QString path = storagePath( m_directory, { projectId, conversationId, {}, {}, {} } );
    QLockFile lock( path + QStringLiteral( ".lock" ) );
    if ( !lock.tryLock( 0 ) )
        return { false, {}, QStringLiteral( "checkpoint_store_busy" ) };

    QString error;
    const QJsonObject envelope = readEnvelopeLight( path, &error );
    if ( !error.isEmpty() || envelope.isEmpty() )
        return { false, {}, error.isEmpty() ? QStringLiteral( "checkpoint_not_found" ) : error };
    if ( envelope.value( QStringLiteral( "projectId" ) ).toString() != projectId
         || envelope.value( QStringLiteral( "conversationId" ) ).toString() != conversationId )
        return { false, {}, QStringLiteral( "checkpoint_binding_mismatch" ) };
    const QJsonObject checkpoint =
        envelope.value( QStringLiteral( "checkpoint" ) ).toObject();
    if ( checkpoint.isEmpty() )
        return { false, {}, QStringLiteral( "checkpoint_not_found" ) };

    // Redact first: nothing unredacted can leak through either form.
    const QJsonValue redactedCheckpoint = redactValue( checkpoint );
    const QJsonObject redacted = redactedCheckpoint.toObject();

    const QByteArray payload = [&]
    {
        if ( !markdown )
        {
            QJsonObject document{ { QStringLiteral( "schema" ),
                                    QStringLiteral( "sicnu.conversation-export/1" ) },
                { QStringLiteral( "format" ), QStringLiteral( "json" ) },
                { QStringLiteral( "projectId" ), projectId },
                { QStringLiteral( "conversationId" ), conversationId },
                { QStringLiteral( "exportedAtMs" ),
                  static_cast<qint64>( QDateTime::currentMSecsSinceEpoch() ) },
                { QStringLiteral( "checkpoint" ), redacted } };
            return QJsonDocument( document ).toJson( QJsonDocument::Indented );
        }

        // Markdown: walk the history chain from the leaf (the same entry /
        // parentId walk the dock's restore rendering performs), then render
        // each message's role + fenced text.
        const QList<QJsonObject> messages = messageChain( redacted );
        QString markdownText;
        markdownText += QStringLiteral( "# Conversation export\n\n" );
        markdownText += QStringLiteral( "- schema: sicnu.conversation-export/1\n" );
        markdownText += QStringLiteral( "- project: %1\n" ).arg( projectId );
        markdownText += QStringLiteral( "- conversation: %1\n" ).arg( conversationId );
        markdownText += QStringLiteral( "- exportedAtMs: %1\n" )
                            .arg( QDateTime::currentMSecsSinceEpoch() );
        markdownText += QStringLiteral( "- piVersion: %1\n" )
                            .arg( redacted.value( QStringLiteral( "piVersion" ) ).toString() );
        markdownText += QStringLiteral( "- messages: %1\n\n" ).arg( messages.size() );
        for ( const QJsonObject &message : messages )
        {
            markdownText += QStringLiteral( "## %1\n\n" )
                                .arg( message.value( QStringLiteral( "role" ) ).toString() );
            markdownText += fencedMessageText( messageText( message ) ) + QStringLiteral( "\n\n" );
        }
        return markdownText.toUtf8();
    }();
    if ( payload.isEmpty() )
        return { false, {}, QStringLiteral( "checkpoint_invalid" ) };
    return { true, payload, {} };
}

} // namespace sicnu::agent::runtime
