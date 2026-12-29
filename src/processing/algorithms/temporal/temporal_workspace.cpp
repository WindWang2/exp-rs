// src/processing/algorithms/temporal/temporal_workspace.cpp
#include "platform/jsonio.h"
#include "operators/algorithms/temporal/temporal_workspace.h"

#include "data/data_manager.h"
#include "data/derivation_record.h"
#include "data/artifact_store.h"
#include "data/execution_identity_resolver.h"
#include "data/execution_fingerprint.h"
#include "data/providers/gdal_raster_source_provider.h"

#include <qgsdatasourceresolver.h>

#include <QFileInfo>
#include <QThread>
#include <QUuid>

#include <functional>
#include <sstream>

namespace sicnu::temporal
{

namespace
{

QString descriptorToJsonText( const Json::Value &v )
{
  Json::StreamWriterBuilder builder;
  builder["indentation"] = ""; // canonical, compact — the document is data, not UI
  std::ostringstream oss;
  std::unique_ptr<Json::StreamWriter> writer( builder.newStreamWriter() );
  writer->write( v, &oss );
  return QString::fromStdString( oss.str() );
}

bool descriptorFromJsonText( const QString &text, Json::Value *out, QString *error )
{
  const QByteArray raw = text.toUtf8();
  // #2759: bounded parse — depth pin + byte cap.
  Json::Value v;
  std::string parseErr;
  if ( !sicnu::jsonio::parseBounded( std::string_view( raw.constData(), static_cast<std::size_t>( raw.size() ) ), v, &parseErr, 128, 64 * 1024 * 1024 ) )
  {
    if ( error )
      *error = QStringLiteral( "invalid collection descriptor JSON: %1" )
                 .arg( QString::fromStdString( parseErr ) );
    return false;
  }
  if ( out )
    *out = std::move( v );
  return true;
}

} // namespace

namespace
{
// Set once by the host at startup; read-only afterwards, so no locking
// beyond the startup race (which the startup sequence excludes).
sicnu::data::DataManager *s_workspaceCatalog = nullptr;
} // namespace

void setWorkspaceCatalog( sicnu::data::DataManager *catalog )
{
  s_workspaceCatalog = catalog;
}

sicnu::data::DataManager *workspaceCatalog()
{
  return s_workspaceCatalog;
}

QString collectionDescriptorText( const TemporalCollection &collection )
{
  return descriptorToJsonText( collection.toJson() );
}

bool collectionFromDescriptorText( const QString &descriptor, TemporalCollection *out,
                                   QString *error )
{
  Json::Value v;
  if ( !descriptorFromJsonText( descriptor, &v, error ) )
    return false;
  return TemporalCollection::fromJson( v, out, error );
}

int bindCollectionAssets( TemporalCollection &collection, sicnu::data::DataManager *dataManager )
{
  if ( !dataManager )
    return 0;
  int bound = 0;
  for ( TemporalSceneRef &scene : collection.scenes() )
  {
    const QString lookup =
      sicnu::data::providers::GdalRasterSourceProvider::normalizeRemoteRasterSource( scene.path );
    auto snapshot = dataManager->findByPath( lookup );
    if ( !snapshot && lookup != scene.path )
      snapshot = dataManager->findByPath( scene.path );
    if ( !snapshot )
    {
      scene.assetId.clear();
      scene.assetRevision.clear();
      continue;
    }
    scene.assetId = snapshot->id().toString();
    scene.assetRevision = QString::number( snapshot->revision().value() );
    ++bound;
  }
  return bound;
}

sicnu::data::CollectionId saveCollectionToWorkspace( sicnu::data::DataManager &dataManager,
                                                     const QString &displayName,
                                                     const TemporalCollection &collection,
                                                     const sicnu::data::CollectionId &existingId,
                                                     QString *error,
                                                     bool *reusedExisting )
{
  TemporalCollection bound = collection;
  if ( !displayName.isEmpty() )
    bound.setName( displayName );
  bindCollectionAssets( bound, &dataManager );

  const sicnu::data::TemporalCollectionCreateRequest request{
    displayName, collectionDescriptorText( bound ) };

  if ( !existingId.isNull() )
  {
    const auto updated = dataManager.updateTemporalCollection( existingId, request );
    if ( !updated )
    {
      if ( error )
        *error = updated.diagnostics().isEmpty()
                   ? QStringLiteral( "cannot update temporal collection record" )
                   : updated.diagnostics().front().message;
      return sicnu::data::CollectionId();
    }
    return existingId;
  }

  const auto created = dataManager.createTemporalCollection( request );
  if ( created.collectionId.isNull() )
  {
    if ( error )
      *error = created.diagnostics.isEmpty()
                 ? QStringLiteral( "cannot create temporal collection record" )
                 : created.diagnostics.front().message;
    return sicnu::data::CollectionId();
  }
  if ( reusedExisting )
    *reusedExisting = created.reusedExisting;
  return created.collectionId;
}

bool loadCollectionFromWorkspace( sicnu::data::DataManager &dataManager, const sicnu::data::CollectionId &id,
                                  TemporalCollection *out, QString *error )
{
  const auto record = dataManager.temporalCollection( id );
  if ( !record )
  {
    if ( error )
      *error = QStringLiteral( "no temporal collection record with this id" );
    return false;
  }
  TemporalCollection collection;
  if ( !collectionFromDescriptorText( record->descriptor, &collection, error ) )
    return false;
  if ( out )
    *out = std::move( collection );
  return true;
}

bool collectionFingerprintInputs( sicnu::data::DataManager &dataManager, const sicnu::data::CollectionId &id,
                                  const TemporalCollection &collection,
                                  QVector<sicnu::data::TaggedDerivationInput> *out )
{
  if ( !out || id.isNull() )
    return false;
  const auto record = dataManager.temporalCollection( id );
  if ( !record )
    return false;

  // Collection-level identity: record id @ record revision. Bumping the
  // record (a scene re-bind, a rename that changes the document, an explicit
  // update) invalidates every cached step that consumed the collection.
  const auto collectionAssetId = sicnu::data::AssetId::fromString( id.toString() );
  if ( !collectionAssetId )
    return false;

  QVector<sicnu::data::TaggedDerivationInput> inputs;
  sicnu::data::TaggedDerivationInput collectionInput;
  collectionInput.assetId = *collectionAssetId;
  collectionInput.revision = sicnu::data::AssetRevision::fromValue( record->revision );
  collectionInput.toPort = QStringLiteral( "collection" );
  collectionInput.valueDomain = QStringLiteral( "temporal_collection" );
  inputs.append( collectionInput );

  // Scene identity: the scene's CURRENT asset revision, resolved live — a
  // scene re-commit (revision bump) must invalidate the cached step even
  // when the stored descriptor still carries the old revision.
  for ( const TemporalSceneRef &scene : collection.scenes() )
  {
    const auto snapshot = dataManager.findByPath( scene.path );
    if ( !snapshot )
      return false; // unbound scene: no provable data identity → uncacheable
    sicnu::data::TaggedDerivationInput sceneInput;
    sceneInput.assetId = snapshot->id();
    sceneInput.revision = snapshot->revision();
    sceneInput.toPort = QStringLiteral( "scene" );
    sceneInput.valueDomain = QStringLiteral( "raster" );
    inputs.append( sceneInput );
  }

  // APPEND, never replace: callers pass a shared output list that already
  // holds the step's other raster inputs; overwriting it dropped their cache
  // fingerprints (a stale cached result could then match).
  for ( auto &input : inputs )
    out->append( std::move( input ) );
  return true;
}

bool fingerprintInputsForCollectionParam( sicnu::data::DataManager *dataManager, const QString &collectionParam,
                                          QVector<sicnu::data::TaggedDerivationInput> *out,
                                          QString *reason )
{
  auto fail = [reason]( const QString &message ) {
    if ( reason )
      *reason = message;
    return false;
  };
  if ( !dataManager )
    return fail( QStringLiteral( "no DataManager wired" ) );
  if ( collectionParam.trimmed().isEmpty() )
    return fail( QStringLiteral( "empty collection parameter" ) );

  TemporalCollection collection;
  // CollectionId::fromString IS the QUuid parse (same constructor, same
  // acceptance); probing with a raw QUuid first and then re-parsing inside the
  // branch parsed the text twice and made the "malformed collection id" guard
  // unreachable. One parse decides the shape: a UUID-shaped parameter is an
  // identity reference and never falls through to the file path below.
  const auto id = sicnu::data::CollectionId::fromString( collectionParam.trimmed() );
  if ( id )
  {
    if ( !loadCollectionFromWorkspace( *dataManager, *id, &collection, nullptr ) )
      return fail( QStringLiteral( "collection id does not address a workspace record" ) );
    if ( !collectionFingerprintInputs( *dataManager, *id, collection, out ) )
      return fail( QStringLiteral( "collection has unbound (path-only) scenes" ) );
    return true;
  }

  // Descriptor file path: only cacheable when the descriptor is identical to
  // a registered workspace record (so a revision-aware identity exists).
  const auto records = dataManager->temporalCollections();
  if ( records.isEmpty() )
    return fail( QStringLiteral( "no workspace records registered" ) );
  TemporalCollection fromFile;
  if ( !TemporalCollection::load( collectionParam, &fromFile, nullptr ) )
    return fail( QStringLiteral( "collection descriptor file cannot be loaded" ) );
  const QString fileDescriptor = collectionDescriptorText( fromFile );
  for ( const auto &record : records )
  {
    if ( record.descriptor != fileDescriptor )
      continue;
    if ( !collectionFingerprintInputs( *dataManager, record.id, fromFile, out ) )
      return fail( QStringLiteral( "collection has unbound (path-only) scenes" ) );
    return true;
  }
  return fail( QStringLiteral( "descriptor does not match any workspace record" ) );
}

namespace
{
/// Fingerprint-side datasource collector (#726). Unlike the LINEAGE
/// collector (findInputPathsInParams) this does NOT lose remote inputs:
///  - an existing local file is a candidate (must resolve to a registered
///    asset, or the step is uncacheable);
///  - a remote / VSI / OGR-classified value is ALWAYS a candidate even
///    though QFileInfo says it is no file — /vsicurl/, /vsis3/, https://,
///    PG: connection strings are exactly what a plain existence gate used
///    to drop, and a dropped input is how false hits are born;
///  - anything else (thresholds, band names, mode strings) is a scientific
///    parameter, not a datasource.
/// Placeholder references ($step.port) are in-pipeline producer edges: the
/// caller resolves them into chained producer fingerprints.
/// True for strings shaped like a GDAL/OGR datasource that
/// QgsDataSourceResolver does not classify away: subdataset / driver
/// connection syntax carries an identifier prefix and a colon —
/// `HDF5:"/d/f.h5"://band`, `netcdf:/d/f.nc:band`, `GTIFF_DIR:1:/d`,
/// `file:///d/x.tif`. Scientific values do not ("NDVI", "3", "mean" have no
/// colon; ISO datetimes fail the letter-prefix test). The classifier's
/// LocalFile fallback must never silently swallow these: an input that
/// escapes identity is how false hits are born (#726 review P0).
bool looksLikeHiddenDatasource( const QString &value )
{
  const qsizetype colon = value.indexOf( ':' );
  if ( colon <= 0 )
    return false;
  const QString prefix = value.left( colon );
  if ( prefix.isEmpty() || !prefix.at( 0 ).isLetter() )
    return false;
  for ( const QChar &c : prefix )
  {
    if ( !c.isLetterOrNumber() && c != QLatin1Char( '_' )
         && c != QLatin1Char( '-' ) && c != QLatin1Char( '.' ) )
      return false;
  }
  return true;
}

void collectIdentityPathCandidates( const QVariantMap &params,
                                    const QStringList &skipKeys, QStringList &out )
{
  std::function<void( const QVariant & )> collect =
    [&]( const QVariant &value ) {
      if ( value.userType() == QMetaType::QStringList )
      {
        for ( const QString &entry : value.toStringList() )
          collect( entry );
      }
      else if ( value.userType() == QMetaType::QVariantList )
      {
        for ( const QVariant &item : value.toList() )
          collect( item );
      }
      else if ( value.userType() == QMetaType::QVariantMap )
      {
        const QVariantMap nested = value.toMap();
        for ( auto it = nested.begin(); it != nested.end(); ++it )
        {
          if ( sicnu::data::isOutputVocabularyKey( it.key() ) )
            continue;
          collect( it.value() );
        }
      }
      else if ( value.userType() == QMetaType::QString )
      {
        const QString trimmed = value.toString().trimmed();
        if ( trimmed.isEmpty() || trimmed.startsWith( QLatin1Char( '$' ) ) )
          return;
        const bool existingFile = QFileInfo( trimmed ).isFile();
        const bool nonLocalDatasource =
          QgsDataSourceResolver::classify( trimmed ) != QgsDataSourceKind::LocalFile;
        const bool hiddenDatasource =
          !existingFile && !nonLocalDatasource && looksLikeHiddenDatasource( trimmed );
        if ( ( existingFile || nonLocalDatasource || hiddenDatasource )
             && !out.contains( trimmed ) )
          out.append( trimmed );
      }
    };

  for ( auto it = params.begin(); it != params.end(); ++it )
  {
    if ( sicnu::data::isOutputVocabularyKey( it.key() ) )
      continue; // destination vocabulary — never an input identity
    if ( skipKeys.contains( it.key() ) )
      continue; // in-pipeline producer edge — keyed by the producer's fingerprint
    collect( it.value() );
  }
}
} // namespace

namespace
{

// External-mutation guard (issue #749): registered (non-chained) inputs get
// a store-time stat binding so a lookup refuses a cached entry whose input
// bytes changed out-of-band. These helpers are shared by the input scan.
void recordInputStat( const QString &path, QMap<QString, qint64> *inputSizes,
                      QMap<QString, qint64> *inputMsecs )
{
  if ( !inputSizes || !inputMsecs || path.isEmpty() )
    return;
  const QFileInfo info( path );
  if ( !info.isFile() )
    return;
  inputSizes->insert( path, info.size() );
  inputMsecs->insert( path, info.lastModified().toMSecsSinceEpoch() );
}

// Content identity for registered inputs within a cost budget: small local
// files are digested and the digest enters the fingerprint (contract v2
// `lazyContentDigest` field), so a same-size/same-mtime rewrite within the
// filesystem timestamp granularity still invalidates. Large files stay on
// stat identity + the DataManager external-change watcher. 0 disables.
qint64 inputDigestBudgetBytes()
{
  static const qint64 budget = []() {
    const QString raw = qEnvironmentVariable( "SICNU_CACHE_INPUT_DIGEST_MAX_MB" );
    if ( raw.isEmpty() )
      return 64LL * 1024 * 1024;
    bool ok = false;
    const qint64 mb = raw.toLongLong( &ok );
    return ( ok && mb >= 0 ) ? mb * 1024 * 1024 : 64LL * 1024 * 1024;
  }();
  return budget;
}

void applyContentIdentity( const QString &lookupPath, sicnu::data::TaggedDerivationInput *input,
                           QMap<QString, qint64> *inputSizes, QMap<QString, qint64> *inputMsecs )
{
  recordInputStat( lookupPath, inputSizes, inputMsecs );
  if ( !input || lookupPath.isEmpty() )
    return;
  static const qint64 budget = inputDigestBudgetBytes();
  if ( budget <= 0 )
    return;
  const QFileInfo info( lookupPath );
  if ( !info.isFile() || info.size() > budget )
    return;
  input->lazyContentDigest = sicnu::data::artifactContentDigest( lookupPath );
}
} // namespace

bool fingerprintInputsForOperatorParams( sicnu::data::DataManager *dataManager,
                                         const QVariantMap &params,
                                         QVector<sicnu::data::TaggedDerivationInput> *out,
                                         QString *reason,
                                         const QStringList &chainedProducerKeys,
                                         QMap<QString, qint64> *inputSizes,
                                         QMap<QString, qint64> *inputMsecs )
{
  auto fail = [reason]( const QString &message ) {
    if ( reason )
      *reason = message;
    return false;
  };
  if ( !dataManager )
    return fail( QStringLiteral( "no catalog wired" ) );

  const QString collectionParam = params.value( QStringLiteral( "collection" ) ).toString();

  // Inline scene lists ("scenes": [path | {path, ...}, ...]) are explicit
  // inputs in both shapes; the generic string-path scan below cannot see
  // paths nested in objects.
  QStringList scenePaths;
  const QVariant scenesValue = params.value( QStringLiteral( "scenes" ) );
  const std::function<void( const QVariant & )> collectScene =
    [&]( const QVariant &entry ) {
      if ( entry.userType() == QMetaType::QString )
      {
        scenePaths.append( entry.toString() );
      }
      else if ( entry.userType() == QMetaType::QVariantMap )
      {
        scenePaths.append( entry.toMap().value( QStringLiteral( "path" ) ).toString() );
      }
      else if ( entry.userType() == QMetaType::QVariantList )
      {
        for ( const QVariant &item : entry.toList() )
          collectScene( item );
      }
    };
  if ( scenesValue.userType() == QMetaType::QVariantList )
  {
    for ( const QVariant &item : scenesValue.toList() )
      collectScene( item );
  }
  scenePaths.removeAll( QString() );

  // The collection parameter is resolved through the workspace records below
  // and the scene paths explicitly; both must not double-resolve in the
  // generic scan. The destination is NOT excluded by value (#726): its key
  // is output vocabulary (skipped above by the collector), so an in-place
  // run {input:x, output:x} keeps x's revision in its identity.
  QStringList exclude;
  if ( !collectionParam.isEmpty() )
    exclude.append( collectionParam.trimmed() );
  exclude.append( scenePaths );

  // 1) Generic datasource parameters — every candidate must resolve to a
  //    registered asset, or the step is not cacheable. Classification goes
  //    through QgsDataSourceResolver: a local file must exist and be
  //    registered; a remote / VSI / OGR datasource resolves through its
  //    registered canonical source or FAILS — it is never omitted.
  QStringList candidates;
  {
    QVariantMap scanned = params;
    scanned.remove( QStringLiteral( "scenes" ) );
    if ( !collectionParam.isEmpty() )
      scanned.remove( QStringLiteral( "collection" ) );
    collectIdentityPathCandidates( scanned, chainedProducerKeys, candidates );
  }
  for ( QString path : candidates )
  {
    if ( exclude.contains( path ) )
      continue;
    const QgsDataSourceKind kind = QgsDataSourceResolver::classify( path );
    // file:// inputs resolve through their local mapping before the
    // existence check — classify() answers LocalFile for them, but
    // QFileInfo on the raw URL always fails and used to end the step with
    // "unidentifiable local input" (#1472 review; the same mapping the
    // scenes loop below applies). Identity for every other spelling.
    QString lookupPath = QgsDataSourceResolver::localPath( path );
    if ( kind == QgsDataSourceKind::LocalFile )
    {
      if ( !QFileInfo( lookupPath ).isFile() )
        return fail( QStringLiteral( "unidentifiable local input (missing file): %1" )
                       .arg( lookupPath ) );
      // Registered assets store a canonicalized source; compare canonically
      // so a symlinked/relative spelling still resolves (as lineage does).
      const QString canonical = QFileInfo( lookupPath ).canonicalFilePath();
      if ( !canonical.isEmpty() )
        lookupPath = canonical;
    }
    const auto snapshot = dataManager->findByPath( lookupPath );
    if ( !snapshot )
    {
      // Data Fabric 8.0 / Execution Plane 8.0: an unregistered remote input
      // may still carry a provable identity through the installed execution
      // identity resolver (geospatial remote identity — fail-closed, strong-ETag
      // only). A token becomes the input's content identity; "" keeps the
      // conservative uncacheable verdict below.
      if ( kind != QgsDataSourceKind::LocalFile && sicnu::data::executionIdentityResolver() )
      {
        const QString token = ( *sicnu::data::executionIdentityResolver() )( lookupPath );
        if ( !token.isEmpty() )
        {
          sicnu::data::TaggedDerivationInput input;
          input.revision = sicnu::data::AssetRevision::initial();
          input.lazyContentDigest = token;
          input.remoteIdentity = token;
          input.toPort = QStringLiteral( "input" );
          input.valueDomain = QStringLiteral( "remote_identity" );
          out->append( input );
          continue;
        }
      }
      return fail( QStringLiteral( "unresolved input (%1): %2" )
                     .arg( QgsDataSourceResolver::kindToString( kind ), path ) );
    }
    sicnu::data::TaggedDerivationInput input;
    input.assetId = snapshot->id();
    input.revision = snapshot->revision();
    input.toPort = QStringLiteral( "input" );
    input.valueDomain = QStringLiteral( "raster" );
    applyContentIdentity( lookupPath, &input, inputSizes, inputMsecs );
    out->append( input );
  }

  // 2) Inline scene entries — same rule (local files; a remote scene must be
  //    registered or identity-resolvable to be identifiable).
  for ( QString path : scenePaths )
  {
    if ( path.trimmed().isEmpty() )
      continue;
    // file:// scene inputs resolve through their local mapping (#1467).
    QString lookupPath = QgsDataSourceResolver::localPath( path.trimmed() );
    const bool localScene = QgsDataSourceResolver::requiresLocalExistenceCheck( lookupPath );
    if ( localScene )
    {
      if ( !QFileInfo( lookupPath ).isFile() )
        return fail( QStringLiteral( "unidentifiable scene input (missing file): %1" ).arg( lookupPath ) );
      const QString canonical = QFileInfo( lookupPath ).canonicalFilePath();
      if ( !canonical.isEmpty() )
        lookupPath = canonical;
    }
    const auto snapshot = dataManager->findByPath( lookupPath );
    if ( !snapshot )
    {
      // Same remote-identity bridge as generic inputs (Data Fabric 8.0 / Execution Plane 8.0).
      if ( !localScene && sicnu::data::executionIdentityResolver() )
      {
        const QString token = ( *sicnu::data::executionIdentityResolver() )( lookupPath );
        if ( !token.isEmpty() )
        {
          sicnu::data::TaggedDerivationInput input;
          input.revision = sicnu::data::AssetRevision::initial();
          input.lazyContentDigest = token;
          input.remoteIdentity = token;
          input.toPort = QStringLiteral( "scene" );
          input.valueDomain = QStringLiteral( "remote_identity" );
          out->append( input );
          continue;
        }
      }
      return fail( QStringLiteral( "unresolved scene input: %1" ).arg( lookupPath ) );
    }
    sicnu::data::TaggedDerivationInput input;
    input.assetId = snapshot->id();
    input.revision = snapshot->revision();
    input.toPort = QStringLiteral( "scene" );
    input.valueDomain = QStringLiteral( "raster" );
    applyContentIdentity( lookupPath, &input, inputSizes, inputMsecs );
    out->append( input );
  }

  // 3) Workspace-bound temporal collection.
  if ( !collectionParam.isEmpty() &&
       !fingerprintInputsForCollectionParam( dataManager, collectionParam, out, reason ) )
  {
    if ( reason && reason->isEmpty() )
      *reason = QStringLiteral( "collection is not revision-identifiable" );
    return false;
  }
  return true;
}

void warmExecutionIdentityCache( sicnu::data::DataManager *dataManager,
                                 const QVariantMap &params )
{
  // Network I/O must never run under the scheduler mutex (review P1): the
  // collector consults the resolver under TaskCenter::m_mutex, so this
  // pre-pass runs on the submitting thread BEFORE that lock and performs the
  // (potentially slow) probes lock-free. The consult under the mutex then
  // hits the resolver's recent session entry (TTL) — pure bookkeeping.
  if ( !sicnu::data::ExecutionResultCache::instance().isEnabled() )
    return;
  if ( !dataManager )
    return;
  if ( !sicnu::data::executionIdentityResolver() )
    return;
  if ( QThread::currentThread() != dataManager->thread() )
    return; // same affinity contract as submission-time fingerprinting

  const QString collectionParam = params.value( QStringLiteral( "collection" ) ).toString();
  QStringList scenePaths;
  const QVariant scenesValue = params.value( QStringLiteral( "scenes" ) );
  const std::function<void( const QVariant & )> collectScene =
    [&]( const QVariant &entry ) {
      if ( entry.userType() == QMetaType::QString )
        scenePaths.append( entry.toString() );
      else if ( entry.userType() == QMetaType::QVariantMap )
        scenePaths.append( entry.toMap().value( QStringLiteral( "path" ) ).toString() );
      else if ( entry.userType() == QMetaType::QVariantList )
      {
        for ( const QVariant &item : entry.toList() )
          collectScene( item );
      }
    };
  if ( scenesValue.userType() == QMetaType::QVariantList )
  {
    for ( const QVariant &item : scenesValue.toList() )
      collectScene( item );
  }
  scenePaths.removeAll( QString() );

  QStringList candidates;
  {
    QVariantMap scanned = params;
    scanned.remove( QStringLiteral( "scenes" ) );
    if ( !collectionParam.isEmpty() )
      scanned.remove( QStringLiteral( "collection" ) );
    collectIdentityPathCandidates( scanned, QStringList(), candidates );
  }

  QStringList toWarm = scenePaths;
  for ( QString path : candidates )
  {
    if ( !collectionParam.isEmpty() && path.trimmed() == collectionParam.trimmed() )
      continue;
    if ( scenePaths.contains( path ) )
      continue;
    toWarm.append( path );
  }

  for ( const QString &path : toWarm )
  {
    if ( path.trimmed().isEmpty() )
      continue;
    const QgsDataSourceKind kind = QgsDataSourceResolver::classify( path );
    if ( kind == QgsDataSourceKind::LocalFile )
      continue; // local identity never consults the resolver
    QString lookupPath = path.trimmed();
    if ( QgsDataSourceResolver::requiresLocalExistenceCheck( lookupPath ) )
    {
      // file:// inputs canonicalize through their local mapping (#1467).
      lookupPath = QgsDataSourceResolver::localPath( lookupPath );
      const QString canonical = QFileInfo( lookupPath ).canonicalFilePath();
      if ( !canonical.isEmpty() )
        lookupPath = canonical;
    }
    if ( dataManager->findByPath( lookupPath ) || dataManager->findByPath( path.trimmed() ) )
      continue; // catalog-resolved: the collector never consults the resolver
    ( *sicnu::data::executionIdentityResolver() )( path.trimmed() ); // probe lock-free
  }
}

} // namespace sicnu::temporal
