#include "output_committer.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <chrono>

#include <cpl_conv.h>
#include <gdal.h>
#include <ogr_api.h>

#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/source_descriptor.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "geospatial/util/atomic_fs.h"
#include "runtime/observability/fault_point.h"
#include "runtime/observability/trace.h"

using namespace sicnu::data;

namespace sicnu
{

namespace
{

Diagnostic diagnostic( const QString &code, const QString &message )
{
  return Diagnostic{ code, message, DiagnosticSeverity::Error };
}

/// Provider key a registered source uses for `kind`. A single point that maps
/// AssetKind to its registration key, so the kind cannot be dispatched
/// inconsistently across the committer.
QString providerKeyFor( AssetKind kind )
{
  switch ( kind )
  {
    case AssetKind::Raster:
    case AssetKind::VirtualRaster:
    case AssetKind::RemoteMap:
      return QStringLiteral( "gdal" );
    case AssetKind::Vector:
      return QStringLiteral( "ogr" );
  }
  Q_UNREACHABLE();
}

/// Human-readable kind label for diagnostics.
QString kindLabel( AssetKind kind )
{
  return kind == AssetKind::Vector ? QStringLiteral( "vector" )
                                   : QStringLiteral( "raster" );
}

/// GDAL open flags for validating `kind`.
unsigned int openFlagsFor( AssetKind kind )
{
  const bool isVector = kind == AssetKind::Vector;
  return GDAL_OF_READONLY | ( isVector ? GDAL_OF_VECTOR : GDAL_OF_RASTER );
}

/// Opens `path` with GDAL as a raster (OF_RASTER) or vector (OF_VECTOR)
/// dataset and reports whether it is a structurally valid, complete output.
bool isStructurallyOpenable( AssetKind kind, const QString &path )
{
  ensureGdalInit();

  GDALDatasetH dataset = GDALOpenEx( path.toUtf8().constData(), openFlagsFor( kind ),
                                     nullptr, nullptr, nullptr );
  if ( !dataset )
    return false;
  GDALClose( dataset );
  return true;
}

} // namespace

OutputCommitter::OutputCommitter( DataManager *dataManager, QObject *parent )
  : QObject( parent )
  , m_dataManager( dataManager )
{
  Q_ASSERT( m_dataManager != nullptr );
}

CommitResult OutputCommitter::commit( const AlgorithmOutputRequest &request )
{
  // Unified-trace adapter (Verification Platform 8.0): one record per commit
  // attempt carrying the registered AssetId (or the first failure code) and
  // the commit duration. Disabled path = one relaxed atomic load; the string
  // building below only runs when a sink is installed.
  if ( !sicnu::runtime::observability::trace::Trace::enabled() )
    return commitImpl( request );
  const auto started = std::chrono::steady_clock::now();
  const CommitResult result = commitImpl( request );
  const auto elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
    std::chrono::steady_clock::now() - started ).count();

  sicnu::runtime::observability::trace::TraceEvent trace;
  trace.event = "commit";
  trace.phase = "end";
  trace.durationUs = static_cast<long long>( elapsedUs );
  trace.detail = request.stablePath.toStdString();
  if ( result )
  {
    trace.status = "ok";
    trace.artifact = result.value().toString().toStdString();
  }
  else
  {
    trace.status = "error";
    const auto &diagnostics = result.diagnostics();
    if ( !diagnostics.isEmpty() )
      trace.detail = diagnostics.first().code.toStdString() + ": " + trace.detail;
  }
  sicnu::runtime::observability::trace::Trace::publish( trace );
  return result;
}

CommitResult OutputCommitter::commitImpl( const AlgorithmOutputRequest &request )
{
  if ( !QFile::exists( request.tempPath ) )
  {
    return CommitResult::failure( diagnostic(
      QStringLiteral( "output.temp_missing" ),
      QStringLiteral( "Temporary output does not exist: %1" ).arg( request.tempPath ) ) );
  }

  if ( !isStructurallyOpenable( request.kind, request.tempPath ) )
  {
    return CommitResult::failure( diagnostic(
      QStringLiteral( "output.invalid" ),
      QStringLiteral( "Temporary output is not a structurally valid %1 dataset: %2" )
        .arg( kindLabel( request.kind ), request.tempPath ) ) );
  }

  // Atomically publish: remove any stale stable target, then move the validated
  // temp output into place. QFile::rename is atomic when source and destination
  // share a filesystem. Multi-file formats (shapefile .shx/.dbf/.prj/... sidecars
  // beside the primary) move with the primary so the published dataset keeps its
  // attributes and CRS (#462).
  const QFileInfo tempInfo( request.tempPath );
  const QFileInfo stableInfo( request.stablePath );
  QDir().mkpath( stableInfo.absolutePath() );

  // Collect the primary plus every same-stem sidecar that exists in the temp
  // directory (e.g. scratch.shx/.dbf/.prj/.cpg/.qix/.shp.xml for scratch.shp).
  struct PublishPair
  {
    QString from;
    QString to;
  };
  // #1174: dependents (sidecars) FIRST, primary LAST — presence of the primary
  // is the completeness marker (atomic_fs group contract). Publishing the
  // primary first left a crash window where new .shp sat beside stale .dbf/.shx.
  QVector<PublishPair> publishes;
  const QString tempBase = tempInfo.absolutePath() + QLatin1Char( '/' ) + tempInfo.completeBaseName();
  const QString stableBase = stableInfo.absolutePath() + QLatin1Char( '/' ) + stableInfo.completeBaseName();
  const QStringList sidecarSuffixes = { QStringLiteral( ".shx" ), QStringLiteral( ".dbf" ),
                                        QStringLiteral( ".prj" ), QStringLiteral( ".cpg" ),
                                        QStringLiteral( ".sbn" ), QStringLiteral( ".sbx" ),
                                        QStringLiteral( ".qix" ), QStringLiteral( ".shp.xml" ),
                                        QStringLiteral( ".tfw" ), QStringLiteral( ".aux" ) };
  for ( const QString &suffix : sidecarSuffixes )
  {
    const QString from = tempBase + suffix;
    if ( QFile::exists( from ) )
      publishes.append( { from, stableBase + suffix } );
  }
  // GDAL PAM rides the FULL name (out.tif.aux.xml), not the stem — statistics,
  // masks and metadata must follow the dataset or the published raster loses
  // them and the temp directory keeps an unconsumed sidecar (#462 family).
  const QString tempPam = request.tempPath + QStringLiteral( ".aux.xml" );
  if ( QFile::exists( tempPam ) )
    publishes.append( { tempPam, request.stablePath + QStringLiteral( ".aux.xml" ) } );
  publishes.append( { request.tempPath, request.stablePath } );

  // EN-06-F08: a sidecar present at the stable path but ABSENT from the new
  // temp is a leftover from the PREVIOUS dataset at this stable path — a
  // re-run whose output carries no .prj / PAM must not inherit the old
  // CRS/statistics (the swapped-in primary would render with the stale
  // sidecar's georeferencing). These stale sidecars get the same ".old"
  // backup treatment as the paired files: restored on any rollback, removed
  // once the whole commit succeeds.
  QStringList staleSidecars;
  for ( const QString &suffix : sidecarSuffixes )
  {
    const QString stableSidecar = stableBase + suffix;
    if ( QFile::exists( stableSidecar ) && !QFile::exists( tempBase + suffix ) )
      staleSidecars.append( stableSidecar );
  }
  const QString stablePam = request.stablePath + QStringLiteral( ".aux.xml" );
  if ( QFile::exists( stablePam ) && !QFile::exists( tempPam ) )
    staleSidecars.append( stablePam );

  // Stage the move: stale targets away first, then move/copy each file.
  // Supports cross-filesystem boundaries (QFile::rename fallback to copy+remove).
  // A failure midway rolls everything back to keep the stable tree free of
  // half-published datasets.
  // Always COPY into staging so a mid-group failure leaves the just-computed
  // temp in place for diagnosis (documented contract). Temps are removed only
  // after the full publish group succeeds.
  const bool isInPlace = ( request.tempPath == request.stablePath )
    || ( !request.tempPath.isEmpty() && QFile::exists( request.tempPath )
         && QFileInfo( request.tempPath ).canonicalFilePath() == QFileInfo( request.stablePath ).canonicalFilePath() );

  // Publish-then-swap (#617): each pair's previous stable file moves to
  // "<to>.old" and the replacement publishes in ONE atomic rename over the
  // stable path. The old sequence removed the previous stable file BEFORE
  // the replacement was in place, and its rollback deleted only the newly
  // published names - a failure on pair 2/3 (or a failed registerSource
  // after publish) destroyed the last good output entirely. On failure the
  // ".old" backups of the previous stable files are restored.
  QStringList published;
  QStringList stagedOld;
  if ( !isInPlace )
  {
    bool publishOk = true;
    // EN-06-F08: move the stale sidecars aside FIRST — they join the
    // stagedOld/published lists, so every rollback path below (publish
    // failure, registration failure) restores them with the same loop and
    // the success path deletes their backups with the others.
    for ( const QString &stale : staleSidecars )
    {
      const QString backup = stale + QStringLiteral( ".old" );
      QFile::remove( backup );
      if ( !QFile::rename( stale, backup ) )
      {
        publishOk = false;
        break;
      }
      stagedOld.append( backup );
      published.append( stale );
    }
    for ( const PublishPair &pair : publishes )
    {
      const QString backup = pair.to + QStringLiteral( ".old" );
      // A crash after renaming stable to .old leaves that backup as the only
      // good copy. Do not delete it while stable is absent — reconcile
      // restores it. A stale .old is removable only when stable exists.
      if ( QFile::exists( pair.to ) )
        QFile::remove( backup );
      if ( SICNU_FAULT_POINT( "output_committer.publish" ) )
      {
        // Injected publish failure (Verification 7.0 fault matrix, test-only
        // arming): take exactly the real mid-group failure path below —
        // nothing is published, the generic !publishOk rollback restores the
        // pre-commit state.
        publishOk = false;
        break;
      }
      if ( QFile::exists( pair.to ) && !QFile::rename( pair.to, backup ) )
      {
        publishOk = false;
        break;
      }
      // R6 durability fix on the #617 flow: the temp is first copied into
      // the STABLE directory ("<to>.new" — same volume as the target, so the
      // rename below can never cross a device) and the copied bytes are
      // fsynced BEFORE the one-step rename. The pre-R6 flow copied to
      // "<to>.new" and renamed it (atomic on both platforms) but never
      // fsynced: a power loss could commit the directory entry for bytes
      // still in cache. Calling atomic_fs::publishStagedFile on the temp
      // directly was rejected in review: on Windows its cross-volume
      // MOVEFILE_COPY_ALLOWED fallback is a non-atomic copy ONTO the live
      // target — after the .old rename above that would tear the stable
      // output with no healer. The .old backup and the !publishOk rollback
      // are unchanged (#617), as is the injected fault above.
      const QString staging = pair.to + QStringLiteral( ".new" );
      QFile::remove( staging );
      if ( !QFile::copy( pair.from, staging ) )
      {
        publishOk = false;
        // Restore this pair's previous stable file if it was moved aside.
        if ( QFile::exists( backup ) && !QFile::exists( pair.to ) )
          QFile::rename( backup, pair.to );
        break;
      }
      try
      {
        sicnu::geo::atomic_fs::fsyncFile( staging.toUtf8().constData() );
      }
      catch ( const sicnu::geo::GeoError & )
      {
        QFile::remove( staging );
        publishOk = false;
        if ( QFile::exists( backup ) && !QFile::exists( pair.to ) )
          QFile::rename( backup, pair.to );
        break;
      }
      if ( !QFile::rename( staging, pair.to ) )
      {
        // A failed rename can leave a partial "<to>.new" behind — remove it
        // so nothing half-written survives (#703.4).
        if ( QFile::exists( staging ) )
          QFile::remove( staging );
        publishOk = false;
        if ( QFile::exists( backup ) && !QFile::exists( pair.to ) )
          QFile::rename( backup, pair.to );
        break;
      }
      stagedOld.append( backup );
      published.append( pair.to );
    }
    if ( !publishOk )
    {
      // Roll back already-published pairs: remove the new file, restore the
      // .old backup - the pre-commit stable state survives intact. Temps that
      // were only copied (not renamed) remain for diagnosis.
      for ( int i = stagedOld.size() - 1; i >= 0; --i )
      {
        QFile::remove( published[i] );
        if ( QFile::exists( stagedOld[i] ) )
          QFile::rename( stagedOld[i], published[i] );
      }
      return CommitResult::failure( diagnostic(
        QStringLiteral( "output.publish_failed" ),
        QStringLiteral( "Failed to publish output to %1" )
          .arg( request.stablePath ) ) );
    }
    // Full publish succeeded. The COPY-mode temps are deliberately NOT
    // consumed yet (#1454): registration below can still fail, and the
    // header contract keeps the temp output in place for diagnosis on ANY
    // failure — deleting it here left a failed registration with nothing to
    // diagnose. They are removed after registration succeeds (see the
    // commit-succeeded block below); rename-mode temps are already gone.
  }

  SourceDescriptor source;
  source.providerKey = providerKeyFor( request.kind );
  source.canonicalSource = request.stablePath;

  RegisterRequest registration;
  registration.source = source;
  registration.persistence = request.persistence;
  // The committer owns the published stable path, so the resulting asset may
  // be reaped (catalog removal + file deletion). DeletableSource is the
  // capability that gates physical deletion at reap time.
  registration.additionalCapabilities = AssetCapability::DeletableSource;
  // The publish above replaced the bytes at the stable path. When that path is
  // already registered (#687: a re-run of the same operator/output param hits
  // the same stable path), the dedup hit must not silently reuse the stale
  // snapshot: the Data Manager refreshes the structure, advances the revision,
  // and emits assetChanged so displayed layers reload.
  registration.notifyUpdateOnReuse = true;

  // Deterministic fault seam (Verification 7.0 fault matrix, test-only
  // arming): an injected registration failure routes through the REAL
  // rollback branch below — the just-published files are removed and the
  // previous stable files are restored from their ".old" backups. The
  // point sits at the head of the failure condition, so the injected path
  // is the production failure path, never a bypass of error handling.
  const RegisterResult registered = SICNU_FAULT_POINT( "output_committer.register" )
    ? RegisterResult{}
    : m_dataManager->registerSource( registration );
  if ( registered.assetId.isNull() )
  {
    // Registration failed AFTER the atomic publish succeeded. To honour
    // "the catalog never holds an apparently-valid output from an incomplete
    // task", roll the publish back: remove the just-published files (primary
    // + sidecars, #462) so there is no orphaned, apparently-valid output and
    // nothing is registered.
    if ( !isInPlace )
    {
      // Restore the pre-commit stable files (#617): the catalog registration
      // failed, but the user's previous good output must survive.
      for ( int i = stagedOld.size() - 1; i >= 0; --i )
      {
        QFile::remove( published[i] );
        if ( QFile::exists( stagedOld[i] ) )
          QFile::rename( stagedOld[i], published[i] );
      }
    }

    const QVector<Diagnostic> detail = registered.diagnostics.isEmpty()
      ? QVector<Diagnostic>{ diagnostic(
          QStringLiteral( "output.register_failed" ),
          QStringLiteral( "Registering the output as a Data Asset failed; the "
                          "publish was rolled back" ) ) }
      : registered.diagnostics;
    return CommitResult::failure( detail );
  }

  QVector<Diagnostic> warnings;
  // Registration emitted `assetAdded` once (registerSource guarantees it).
  // Provenance is the final step: surface an attach failure as a warning
  // diagnostic alongside the otherwise-successful registration, so provenance
  // can't vanish silently.
  const Result<void> attached =
    m_dataManager->attachDerivationRecord( registered.assetId, request.derivation );
  if ( !attached )
  {
    warnings.append( Diagnostic{ QStringLiteral( "output.provenance_missing" ),
                                 QStringLiteral( "Output was registered but its "
                                                 "Derivation Record could not be "
                                                 "attached" ),
                                 DiagnosticSeverity::Warning } );
  }

  // Commit succeeded: the pre-commit backups are no longer needed.
  for ( const QString &backup : stagedOld )
    QFile::remove( backup );

  // Commit succeeded — NOW consume the COPY-mode temps left behind by the
  // publish (#1454): every failure path (publish, registration) is past and
  // kept its temps for diagnosis, so only success may clean them up. The
  // rename-mode pairs' temps no longer exist. In-place commits never
  // published (their "temp" IS the stable output) and are excluded.
  if ( !isInPlace )
  {
    for ( const PublishPair &pair : publishes )
    {
      if ( QFile::exists( pair.from ) )
        QFile::remove( pair.from );
    }
  }

  if ( request.autoLoad )
    emit displayRequested( registered.assetId );

  // Phase-2 (WP B): index-invalidation hook (success path only — carries no
  // transaction weight; a slot that ignores it loses index freshness only).
  emit outputCommitted( request.derivation.taskReference, registered.assetId.toString() );

  return CommitResult::success( registered.assetId, warnings );
}

// commitTaskOutput is defined in output_committer_task_center.cpp (linked via
// sicnu_task_center) so sicnu_processing does not take a hard dependency on
// TaskCenter / JobEngine symbols.

CommitResult OutputCommitter::reconcilePublished( const AlgorithmOutputRequest &request )
{
  // Unified-trace adapter, same shape as commit(): one record per reconcile
  // attempt, the resolved AssetId (or the first failure code) and the
  // duration. Disabled path = one relaxed atomic load.
  if ( !sicnu::runtime::observability::trace::Trace::enabled() )
    return reconcilePublishedImpl( request );
  const auto started = std::chrono::steady_clock::now();
  const CommitResult result = reconcilePublishedImpl( request );
  const auto elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(
    std::chrono::steady_clock::now() - started ).count();

  sicnu::runtime::observability::trace::TraceEvent trace;
  trace.event = "reconcile";
  trace.phase = "end";
  trace.durationUs = static_cast<long long>( elapsedUs );
  trace.detail = request.stablePath.toStdString();
  if ( result )
  {
    trace.status = "ok";
    trace.artifact = result.value().toString().toStdString();
  }
  else
  {
    trace.status = "error";
    const auto &diagnostics = result.diagnostics();
    if ( !diagnostics.isEmpty() )
      trace.detail = diagnostics.first().code.toStdString() + ": " + trace.detail;
  }
  sicnu::runtime::observability::trace::Trace::publish( trace );
  return result;
}

CommitResult OutputCommitter::reconcilePublishedImpl( const AlgorithmOutputRequest &request )
{
  // Set when the lookup found a record whose snapshot no longer describes
  // the standing, openable file (state not Ready, or provenance missing):
  // the registration below then re-derives the snapshot under a stable
  // Asset ID instead of silently reusing the stale record.
  bool refreshRecordedSnapshot = false;

  // X-DATA-01-F03 / X-EN-04-F12: the publish-then-swap parks the previous
  // stable file at "<stable>.old" BEFORE the replacement rename lands, so a
  // crash inside that window leaves the stable path ABSENT with the
  // last-good bytes intact at the sibling. Sidecars are swapped first, so
  // the same crash can leave the new .tfw/.prj/.dbf (and the rest of the
  // publish vocabulary) beside that sibling while the previous sidecars sit
  // at "<sidecar>.old". Reconcile is the restart entry — heal the whole
  // dataset here instead of registering the old raster with the new sidecars.
  const QString stableBackup = request.stablePath + QStringLiteral( ".old" );
  if ( !QFile::exists( request.stablePath ) && QFile::exists( stableBackup ) )
  {
    // Restore sidecars before the main file so a failed sidecar move leaves
    // the main .old in place for a retry. A sidecar.old is the only copy
    // when the stable sidecar is missing — move it back, never delete it.
    // A present stable sidecar in this window is the crash replacement, not
    // the recovered good copy, so it must not drop its .old; the publish
    // path may drop a .old only once the stable file is that good copy.
    const QFileInfo stableInfo( request.stablePath );
    const QString stableBase = stableInfo.absolutePath() + QLatin1Char( '/' )
      + stableInfo.completeBaseName();
    const QStringList sidecarSuffixes = {
      QStringLiteral( ".shx" ), QStringLiteral( ".dbf" ), QStringLiteral( ".prj" ),
      QStringLiteral( ".cpg" ), QStringLiteral( ".sbn" ), QStringLiteral( ".sbx" ),
      QStringLiteral( ".qix" ), QStringLiteral( ".shp.xml" ), QStringLiteral( ".tfw" ),
      QStringLiteral( ".aux" ) };
    QStringList sidecars;
    sidecars.reserve( sidecarSuffixes.size() + 1 );
    for ( const QString &suffix : sidecarSuffixes )
      sidecars.append( stableBase + suffix );
    sidecars.append( request.stablePath + QStringLiteral( ".aux.xml" ) );
    for ( const QString &sidecar : sidecars )
    {
      const QString sidecarBackup = sidecar + QStringLiteral( ".old" );
      if ( !QFile::exists( sidecarBackup ) )
        continue;
      if ( QFile::exists( sidecar ) && !QFile::remove( sidecar ) )
      {
        return CommitResult::failure( diagnostic(
          QStringLiteral( "output.reconcile_missing" ),
          QStringLiteral( "Published output sidecar could not be restored from "
                          "its .old backup: %1" )
            .arg( sidecar ) ) );
      }
      // Stable sidecar is absent. sidecar.old is the only copy — rename it
      // back. Never delete the backup on this path.
      if ( QFile::exists( sidecar ) || !QFile::rename( sidecarBackup, sidecar ) )
      {
        return CommitResult::failure( diagnostic(
          QStringLiteral( "output.reconcile_missing" ),
          QStringLiteral( "Published output sidecar could not be restored from "
                          "its .old backup: %1" )
            .arg( sidecar ) ) );
      }
    }
    if ( !QFile::rename( stableBackup, request.stablePath ) )
    {
      return CommitResult::failure( diagnostic(
        QStringLiteral( "output.reconcile_missing" ),
        QStringLiteral( "Published output does not exist and its .old backup "
                        "could not be restored: %1" )
          .arg( request.stablePath ) ) );
    }
  }

  if ( !QFile::exists( request.stablePath ) )
  {
    return CommitResult::failure( diagnostic(
      QStringLiteral( "output.reconcile_missing" ),
      QStringLiteral( "Published output does not exist: %1" ).arg( request.stablePath ) ) );
  }

  if ( !isStructurallyOpenable( request.kind, request.stablePath ) )
  {
    return CommitResult::failure( diagnostic(
      QStringLiteral( "output.reconcile_invalid" ),
      QStringLiteral( "Published output is not a structurally valid %1 dataset: %2" )
        .arg( kindLabel( request.kind ), request.stablePath ) ) );
  }

  // Lookup-first (read-only, snapshot-served — safe from any thread): an
  // asset already registered for this exact stable path is the same
  // published artifact. When its record still describes the standing file
  // (Ready, same kind, provenance attached), the caller's identity proof
  // (chunked-run marker + content identity) already established the bytes
  // are current, so the hit is silent: no refresh, no revision advance, no
  // assetChanged, no re-display. A record that does NOT describe it takes
  // the refresh registration below instead of a silent reuse.
  if ( const std::optional<sicnu::data::AssetSnapshot> existing =
         m_dataManager->findByPath( request.stablePath );
       existing.has_value() )
  {
    // R31-T01 WP04: a standing, openable file does NOT imply the catalog
    // record still describes it. A record an earlier external-content event
    // left non-Ready (the file was deleted → Missing/Error, then the same
    // bytes were restored) would be handed back as a delivered output while
    // the Data Manager still flags it unusable — a cache hit that never
    // converges to the usable state a full commit() run produces. A record
    // whose kind disagrees with the standing file describes a DIFFERENT
    // dataset: refuse instead of forking a second asset onto one path. A
    // missing Derivation Record on an otherwise-Ready record is repaired in
    // place (below); a stale state is repaired by the refresh registration.
    if ( existing->kind() != request.kind )
    {
      return CommitResult::failure( diagnostic(
        QStringLiteral( "output.reconcile_kind_changed" ),
        QStringLiteral( "The asset registered at %1 is a %2 dataset, but this run "
                        "published a %3" )
          .arg( request.stablePath, kindLabel( existing->kind() ),
                kindLabel( request.kind ) ) ) );
    }
    const bool stateStale = existing->state() != sicnu::data::AssetState::Ready;
    const bool provenanceMissing =
      !m_dataManager->provenance( existing->id() ).has_value();
    if ( !stateStale && !provenanceMissing )
    {
      return CommitResult::success( existing->id(), {} );
    }
    if ( !stateStale )
    {
      // Provenance-only repair on a Ready record: the content facts did not
      // move, so a re-registration (revision advance + assetChanged) would
      // fabricate a change downstream consumers then chase. Attach the
      // record to the standing asset instead.
      QVector<Diagnostic> warnings;
      const Result<void> attached =
        m_dataManager->attachDerivationRecord( existing->id(), request.derivation );
      if ( !attached )
      {
        warnings.append( Diagnostic{ QStringLiteral( "output.provenance_missing" ),
                                     QStringLiteral( "Output is registered but its "
                                                     "Derivation Record could not be "
                                                     "attached" ),
                                     DiagnosticSeverity::Warning } );
      }
      return CommitResult::success( existing->id(), warnings );
    }
    // Fall through to the refresh registration below: the dedup by source
    // key keeps the Asset ID stable, notifyUpdateOnReuse re-derives the
    // snapshot from the standing bytes (state → Ready, structure → current)
    // and advances the revision — exactly the convergence commit() performs
    // on a full run. The #726 same-execution escape must NOT suppress this
    // repair, so no execution fingerprint is passed on this path.
    refreshRecordedSnapshot = true;
  }

  // Not registered — a fresh catalog (restart) or a lost registration.
  // Register the ALREADY-PUBLISHED stable path with the same registration
  // segment as commit(): no file moves (the artifact stands where it is).
  SourceDescriptor source;
  source.providerKey = providerKeyFor( request.kind );
  source.canonicalSource = request.stablePath;

  RegisterRequest registration;
  registration.source = source;
  registration.persistence = request.persistence;
  registration.additionalCapabilities = AssetCapability::DeletableSource;
  // A dedup hit here means either a concurrent registration landed between
  // the lookup and this call — reuse it without the update notification (the
  // content is unchanged) — or the lookup's own record was left non-Ready
  // and needs the refresh decided above: then the update branch re-derives
  // the snapshot under the SAME Asset ID (revision advance + assetChanged),
  // the convergence a full commit() run performs. A provenance-only gap
  // never reaches this point (it is repaired in place above), so a revision
  // advance here always means the content facts really moved.
  // EXCEPTION (R1 review P3): a dedup whose key matched but whose structure
  // DIFFERS (e.g. findByPath missed a spelling variant the sourceKey
  // resolved) still takes DataManager's #687 update branch regardless of the
  // flag — revision advance + assetChanged — which is the honest outcome for
  // bytes that actually changed under the path.
  registration.notifyUpdateOnReuse = refreshRecordedSnapshot;

  const RegisterResult registered = m_dataManager->registerSource( registration );
  if ( registered.assetId.isNull() )
  {
    const QVector<Diagnostic> detail = registered.diagnostics.isEmpty()
      ? QVector<Diagnostic>{ diagnostic(
          QStringLiteral( "output.reconcile_register_failed" ),
          QStringLiteral( "Registering the already-published output as a Data "
                          "Asset failed" ) ) }
      : registered.diagnostics;
    return CommitResult::failure( detail );
  }

  QVector<Diagnostic> warnings;
  // Provenance repair: attach when the record carries none. A record whose
  // derivation already exists keeps it untouched — re-attaching would
  // replace an identical record and emit a redundant assetChanged.
  const bool provenanceMissing =
    !m_dataManager->provenance( registered.assetId ).has_value();
  if ( provenanceMissing )
  {
    const Result<void> attached =
      m_dataManager->attachDerivationRecord( registered.assetId, request.derivation );
    if ( !attached )
    {
      warnings.append( Diagnostic{ QStringLiteral( "output.provenance_missing" ),
                                   QStringLiteral( "Output was registered but its "
                                                   "Derivation Record could not be "
                                                   "attached" ),
                                   DiagnosticSeverity::Warning } );
    }
  }

  if ( request.autoLoad )
    emit displayRequested( registered.assetId );

  // Phase-2 (WP B): reconcile registered/refreshed the record — invalidate
  // the index bucket like a commit does (the untouched/provenance-only
  // repairs above keep the record facts, so they return before this hook).
  emit outputCommitted( request.derivation.taskReference, registered.assetId.toString() );

  return CommitResult::success( registered.assetId, warnings );
}

void OutputCommitter::discardTemporary( const QString &tempPath )
{
  if ( !tempPath.isEmpty() )
  {
    QFile::remove( tempPath );
    const QFileInfo fi( tempPath );
    const QString base = fi.path() + QDir::separator() + fi.completeBaseName();
    const QStringList sidecarExts = {
      QStringLiteral( "shx" ),
      QStringLiteral( "dbf" ),
      QStringLiteral( "prj" ),
      QStringLiteral( "cpg" ),
      QStringLiteral( "sbn" ),
      QStringLiteral( "sbx" ),
      QStringLiteral( "qix" ),
      QStringLiteral( "shp.xml" ),
      QStringLiteral( "tfw" ),
      QStringLiteral( "aux" )
    };
    for ( const QString &ext : sidecarExts )
    {
      const QString sidecarPath = base + QStringLiteral( "." ) + ext;
      if ( QFile::exists( sidecarPath ) )
      {
        QFile::remove( sidecarPath );
      }
    }
    const QString auxXml = tempPath + QStringLiteral( ".aux.xml" );
    if ( QFile::exists( auxXml ) )
    {
      QFile::remove( auxXml );
    }
  }
}

} // namespace sicnu
