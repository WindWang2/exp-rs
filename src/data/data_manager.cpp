#include "data_manager.h"

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonDocument>
#include <QPointer>
#include <QStringList>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QSet>

#include "internal/catalog_record_store.h"
#include "internal/source_provider_registry.h"
#include "providers/data_source_probe.h"
#include "providers/gdal_raster_source_provider.h"
#include "providers/ogr_vector_source_provider.h"
#include "providers/tms_source_provider.h"
#include "providers/virtual_raster_source_provider.h"
#include "providers/wms_source_provider.h"
#include "providers/wmts_source_provider.h"
#include "providers/xyz_source_provider.h"
#include "virtual_raster_preflight.h"
#include "execution_fingerprint.h"
#include "platform/durable_sidecar.h"
#include "runtime/observability/fault_point.h"

namespace sicnu::data
{

namespace
{

Diagnostic wrongThreadDiagnostic()
{
  return Diagnostic{ QStringLiteral( "data.wrong_thread" ),
                     QStringLiteral( "Data Manager mutations must run on its owning thread" ),
                     DiagnosticSeverity::Error };
}

/// THREAD AFFINITY CONTRACT (#703/#800), superseded 9.0 (M2, #852
/// contract-ized) — TWO reader classes with different rules:
///  * Snapshot-served readers (asset/assets/findByPath/provenance/derived*/
///    temporalCollection/catalogGeneration) read the immutable
///    CatalogSnapshot published atomically on mutations: worker-safe by
///    design — the pre-9.0 off-affinity LOUD WARNING marked exactly these
///    now-sanctioned reads (JobEngine workers parsing temporal collections).
///  * Lease/record readers (leaseCount/leases/hasActiveEditLease/planUnload)
///    iterate the live containers with no lock: they stay OWNER-AFFINE and
///    keep the loud off-affinity warning — a torn read here is a real
///    hazard (review A-F2).
/// Mutations remain strictly owner-affine with wrong_thread diagnostics.

/// Loud, non-fatal off-affinity marker for the live-container readers.
/// Fires ONCE per process: these readers are polling APIs (leaseCount /
/// hasActiveEditLease / planUnload), so a repeated off-affinity poller must
/// not spam the log — the first occurrence carries the diagnostic, later
/// ones stay quiet. (#903 used a nonexistent qWarningOnce macro; this is
/// the same dedup semantics with QAtomicInt.)
void checkLeaseReaderAffinity( const QObject *manager, const char *container = "lease records" )
{
  if ( QThread::currentThread() == manager->thread() )
    return;
  static QAtomicInt s_fired;
  if ( s_fired.testAndSetOrdered( 0, 1 ) )
    qWarning( "DataManager: live-container reader called from thread %p off "
              "the manager's owning thread %p (%s are not "
              "snapshot-served; marshal to the owner thread, #703/A-F2)",
              static_cast<const void *>( QThread::currentThread() ),
              static_cast<const void *>( manager->thread() ), container );
}

/// Builds the diagnostics for refusing to remove a leased asset, shared by
/// unload() and reap(). `codePrefix` selects the per-operation code
/// ("unload" / "reap").
QVector<Diagnostic> leasedRefusalDiagnostics( const QString &codePrefix,
                                              const QVector<LeaseImpact> &impacts )
{
  Diagnostic block{ QStringLiteral( "%1.leased" ).arg( codePrefix ),
                    QStringLiteral( "The asset is referenced by %1 active lease(s)" )
                      .arg( impacts.size() ),
                    DiagnosticSeverity::Error };
  QVector<Diagnostic> diagnostics{ std::move( block ) };
  for ( const LeaseImpact &impact : impacts )
  {
    diagnostics.append(
      Diagnostic{ QStringLiteral( "%1.lease" ).arg( codePrefix ),
                  QStringLiteral( "Held by %1 lease" )
                    .arg( impact.lease.kind == LeaseKind::View
                            ? QStringLiteral( "a view" )
                            : impact.lease.kind == LeaseKind::Task
                                ? QStringLiteral( "a task" )
                                : QStringLiteral( "an edit" ) ),
                  DiagnosticSeverity::Info } );
  }
  return diagnostics;
}

} // namespace

namespace internal
{

struct AssetLeaseControl
{
  AssetId assetId;
  quint64 token = 0;
  LeaseKind kind = LeaseKind::View;
  QString purpose;
  QPointer<DataManager> manager;
  // Atomic: AssetLease::release() neutralizes the flag from a foreign
  // thread (the RAII holder's single release attempt must always consume
  // the lease) while the manager thread may be reading lease impacts.
  std::atomic<bool> active{ false };
};

} // namespace internal

struct DataManager::Impl
{
  /// One catalog record. The definition lives in the record store so the
  /// immutable shards can own it without the DataManager leaking its internals.
  using AssetRecord = internal::AssetRecord;

  struct LeaseRecord
  {
    std::shared_ptr<internal::AssetLeaseControl> control;
  };

  /// A Data Collection catalog node. Organizational only; groups child assets.
  struct CollectionRecord
  {
    CollectionId id;
    QString displayName;
    ProductMetadata metadata;
    QVector<AssetId> childAssetIds;
  };

  /// A TemporalCollection catalog record: identity + canonical descriptor
  /// document (the temporal layer's opaque schema, stored verbatim).
  struct TemporalCollectionRecord_
  {
    CollectionId id;
    QString displayName;
    QString descriptor;
    quint64 revision = 1;
    QDateTime createdAtUtc = QDateTime::currentDateTimeUtc();
    QDateTime updatedAtUtc = QDateTime::currentDateTimeUtc();
  };

  /// One strong-dependency edge: `dependent` consumes `input`. Edges form a
  /// DAG (cycle-checked at insertion). Kept as an insertion-ordered list — the
  /// graph is small (one edge per virtual-raster input) and queries are scans.
  struct DependencyEdge
  {
    AssetId dependent;
    AssetId input;
  };

  /// The published catalog state readers observe: an immutable view over the
  /// record store's shards (structurally shared, never copied per mutation)
  /// plus the temporal-collection records. `generation` is the mutation
  /// counter the snapshot was published at.
  struct CatalogSnapshot
  {
    internal::CatalogRecordStore::SnapshotView records;
    QVector<TemporalCollectionRecord_> temporalCollections;
    quint64 generation = 0;
  };

  mutable std::mutex snapshotMutex;
  std::shared_ptr<const CatalogSnapshot> currentSnapshot;

  /// Publishes the current live state as one immutable snapshot in O(1): the
  /// record store view aliases its shards by shared_ptr (two refcount bumps,
  /// no record is copied) and the temporal-collection vector is implicitly
  /// shared. The O(N^2)-per-population full-vector copy this replaced is what
  /// benchmarks/observatory/obs_dataset_register_scaling.json recorded
  /// (exponent ~2.25); the per-mutation cost is now bounded by the shard
  /// capacity, which CatalogScaleCounters makes provable.
  void publishSnapshot()
  {
    catalogGeneration++;
    auto snap = std::make_shared<CatalogSnapshot>();
    snap->records = records.captureView();
    snap->temporalCollections = temporalCollections;
    snap->generation = catalogGeneration;
    {
      std::lock_guard<std::mutex> lock( snapshotMutex );
      currentSnapshot = std::move( snap );
    }
    // Everything the snapshot now aliases becomes shared: the next mutation
    // must copy its target shard before writing (owner-thread-only state).
    records.markSharedWithSnapshot();
    internal::catalogScaleCounters().snapshotPublications.fetch_add(
      1, std::memory_order_relaxed );
  }

  std::shared_ptr<const CatalogSnapshot> getSnapshot() const
  {
    std::lock_guard<std::mutex> lock( snapshotMutex );
    return currentSnapshot;
  }

  explicit Impl( std::unique_ptr<internal::SourceProviderRegistry> sourceProviders )
    : providers( std::move( sourceProviders ) )
  {
    publishSnapshot();
  }

  std::unique_ptr<internal::SourceProviderRegistry> providers;
  /// Authoritative record container: immutable shards + a live tail, so
  /// publishing a snapshot is O(1) instead of copying every record (WP1).
  internal::CatalogRecordStore records;
  QVector<LeaseRecord> leases;
  QVector<CollectionRecord> collections;
  QVector<TemporalCollectionRecord_> temporalCollections;
  QVector<DependencyEdge> dependencyEdges;
  /// Managed scratch directory for generated virtual-raster artifacts. Lazily
  /// created by createVirtualRaster; the `.vrt` files inside are disposable
  /// build artifacts (the recipes are the identity).
  std::unique_ptr<QTemporaryDir> vrtScratchDir;
  quint64 catalogGeneration = 0;
  quint64 nextLeaseToken = 1;

  QVector<CollectionRecord>::iterator findCollection( CollectionId id )
  {
    return std::find_if(
      collections.begin(), collections.end(),
      [&]( const CollectionRecord &c ) { return c.id == id; } );
  }

  QVector<CollectionRecord>::const_iterator findCollection( CollectionId id ) const
  {
    return std::find_if(
      collections.begin(), collections.end(),
      [&]( const CollectionRecord &c ) { return c.id == id; } );
  }

  QVector<TemporalCollectionRecord_>::iterator findTemporalCollection( CollectionId id )
  {
    return std::find_if(
      temporalCollections.begin(), temporalCollections.end(),
      [&]( const TemporalCollectionRecord_ &c ) { return c.id == id; } );
  }

  QVector<TemporalCollectionRecord_>::const_iterator findTemporalCollection( CollectionId id ) const
  {
    return std::find_if(
      temporalCollections.begin(), temporalCollections.end(),
      [&]( const TemporalCollectionRecord_ &c ) { return c.id == id; } );
  }

  QVector<LeaseImpact> leaseImpacts( AssetId id ) const
  {
    QVector<LeaseImpact> impacts;
    for ( const LeaseRecord &lease : leases )
    {
      // Only ACTIVE leases count (#703): a cross-thread AssetLease::release()
      // neutralizes the control immediately and queues the record removal for
      // the manager's thread. Until that queued call runs, the dead record
      // must not block unload/reap (mirroring the Edit-lease conflict check,
      // which already filtered on active).
      if ( lease.control->assetId == id && lease.control->active )
      {
        impacts.append( LeaseImpact{ LeaseRef{ lease.control->assetId,
                                               lease.control->token,
                                               lease.control->kind },
                                     lease.control->purpose } );
      }
    }
    return impacts;
  }
};

std::unique_ptr<internal::SourceProviderRegistry> DataManager::defaultProviders()
{
  return defaultProviders( nullptr );
}

std::unique_ptr<internal::SourceProviderRegistry>
DataManager::defaultProviders( const internal::NetworkProbe *probe )
{
  auto registry = std::make_unique<internal::SourceProviderRegistry>();
  registry->add( std::make_unique<providers::GdalRasterSourceProvider>() );
  registry->add( std::make_unique<providers::OgrVectorSourceProvider>() );
  // The four remote-map providers take a NetworkProbe*; a null probe (the
  // defaultProviders() case) yields the NoNetworkProbe fallback so an asset
  // still records (resolving Offline) when the host has not injected a real
  // HTTP probe. The real Qt-Network-backed probe lives in src/app (the
  // network-free invariant for src/data) and is host-injected (#66). Tests
  // inject a stub probe.
  registry->add( std::make_unique<providers::XyzSourceProvider>( probe ) );
  // WMS/WMTS/TMS share the XYZ shape (spec #63); each claims its own provider
  // key and probes through the same NetworkProbe seam.
  registry->add( std::make_unique<providers::WmsSourceProvider>( probe ) );
  registry->add( std::make_unique<providers::WmtsSourceProvider>( probe ) );
  registry->add( std::make_unique<providers::TmsSourceProvider>( probe ) );
  return registry;
}

DataManager::DataManager( QObject *parent )
  : DataManager( defaultProviders(), parent )
{
  // The virtual-raster provider needs the owning DataManager to look up input
  // snapshots when realizing a recipe; bind it here (internal seam - the
  // public interface never exposes it). Both live as long as the DataManager.
  m_impl->providers->add(
    std::make_unique<providers::VirtualRasterSourceProvider>(
      [this]( AssetId id ) { return asset( id ); } ) );
}

DataManager::DataManager( const internal::NetworkProbe *probe, QObject *parent )
  : DataManager( defaultProviders( probe ), parent )
{
  // Same virtual-raster bind as the public constructor; only the remote-map
  // providers differ (they received `probe`). This is the host-injection seam
  // for #66 — private/friend-gated so no public API widens.
  m_impl->providers->add(
    std::make_unique<providers::VirtualRasterSourceProvider>(
      [this]( AssetId id ) { return asset( id ); } ) );
}

DataManager::DataManager( std::unique_ptr<internal::SourceProviderRegistry> providers,
                          QObject *parent )
  : QObject( parent )
  , m_impl( std::make_unique<Impl>( std::move( providers ) ) )
{
}

DataManager::~DataManager() = default;

// --- external content watcher (issue #749) ------------------------------------

void DataManager::ensureContentWatcher()
{
  if ( m_contentWatcher )
    return;
  m_contentWatcher = new QFileSystemWatcher( this );
  connect( m_contentWatcher, &QFileSystemWatcher::fileChanged, this,
           &DataManager::onSourceFileChanged );
}

void DataManager::watchAssetSource( const QString &canonicalPath )
{
  if ( canonicalPath.isEmpty() || !QFileInfo( canonicalPath ).isFile() )
    return; // remote/virtual sources use validator identity, not file watching
  if ( m_watchedContentStats.contains( canonicalPath ) )
    return;
  static const qint64 watchLimit = []() {
    bool ok = false;
    const qint64 fromEnv = qEnvironmentVariableIntValue( "SICNU_DATA_WATCH_LIMIT", &ok );
    return ( ok && fromEnv > 0 ) ? fromEnv : 4096;
  }();
  if ( m_watchedContentStats.size() >= watchLimit )
    return; // bounded: very large catalogs fall back to stat-guarded caching
  ensureContentWatcher();
  if ( !m_contentWatcher->addPath( canonicalPath ) )
    return; // do not spend the bounded stat budget on a path not being watched
  const QFileInfo info( canonicalPath );
  m_watchedContentStats.insert( canonicalPath,
                                qMakePair( info.size(), info.lastModified().toMSecsSinceEpoch() ) );
}

void DataManager::unwatchAssetSource( const QString &canonicalPath )
{
  if ( !m_watchedContentStats.remove( canonicalPath ) )
    return;
  if ( m_contentWatcher )
    m_contentWatcher->removePath( canonicalPath );
}

void DataManager::onSourceFileChanged( const QString &path )
{
  auto it = m_watchedContentStats.find( path );
  if ( it == m_watchedContentStats.end() )
    return;
  // QFileSystemWatcher drops REPLACED files: re-arm the watch on every fire.
  // addPath returns false both when the path is still watched (an in-place
  // write never dropped it — the normal case) and when arming genuinely
  // failed, so the authoritative check is the watcher's own file list; a
  // path that is neither watched nor re-armable gets bounded retries
  // (issue #749 follow-up review).
  if ( m_contentWatcher && !m_contentWatcher->files().contains( path ) )
  {
    if ( !m_contentWatcher->addPath( path ) || !QFileInfo( path ).isFile() )
    {
      scheduleWatchRearm( path );
      return;
    }
  }
  if ( !QFileInfo( path ).isFile() )
  {
    scheduleWatchRearm( path );
    return;
  }
  const QFileInfo info( path );
  const std::pair<qint64, qint64> observed{ info.size(), info.lastModified().toMSecsSinceEpoch() };
  if ( observed == it.value() )
    return; // redundant fire-up: identity unchanged
  it.value() = observed;
  // Deferred so a synchronous assetChanged handler cannot re-enter (and
  // mutate) the QFileSystemWatcher mid-emission.
  if ( const auto snapshot = findByPath( path ) )
  {
    const AssetId id = snapshot->id();
    QMetaObject::invokeMethod(
      this,
      [ this, id ]() { notifyExternalContentChange( id ); },
      Qt::QueuedConnection );
  }
}

void DataManager::scheduleWatchRearm( const QString &path )
{
  const int attempt = m_watchRearmAttempts.value( path, 0 ) + 1;
  m_watchRearmAttempts.insert( path, attempt );
  if ( attempt > 60 )
  {
    // ~1 minute without the file coming back: give up and drop the stale
    // entry so the bounded watch budget is not burned on a dead path (the
    // asset re-watches on its next registration/relocation).
    m_watchRearmAttempts.remove( path );
    unwatchAssetSource( path );
    return;
  }
  if ( !m_watchRearmTimer )
  {
    m_watchRearmTimer = new QTimer( this );
    m_watchRearmTimer->setSingleShot( true );
    connect( m_watchRearmTimer, &QTimer::timeout, this, [ this ]() {
      const QStringList pending = m_watchRearmPending.values();
      m_watchRearmPending.clear();
      for ( const QString &path : pending )
        onSourceFileChanged( path );
    } );
  }
  m_watchRearmPending.insert( path );
  if ( !m_watchRearmTimer->isActive() )
    m_watchRearmTimer->start( 1000 );
}

RegisterResult DataManager::registerSource( const RegisterRequest &request )
{
  return registerSourceInternal( request, std::nullopt );
}

RegisterResult DataManager::registerSourceInternal(
  const RegisterRequest &request,
  const std::optional<VirtualRasterRecipe> &virtualRecipe )
{
  if ( QThread::currentThread() != thread() )
    return RegisterResult{ {}, false, { wrongThreadDiagnostic() } };

  // Resolve first so providers can normalize the canonical identity (e.g. GDAL
  // rewrites an ENVI `.hdr` sidecar to its paired binary data file, and follows
  // symlinks). Deduplication is then keyed on that normalized identity rather
  // than the caller's raw string.
  const Result<internal::ResolvedSource> resolved =
    m_impl->providers->resolve( request.source, request.preparationProgress );
  if ( !resolved )
    return RegisterResult{ {}, false, resolved.diagnostics() };

  const internal::ResolvedSource &source = resolved.value();

  SourceDescriptor normalizedDescriptor = request.source;
  if ( !source.canonicalSource.isEmpty() )
    normalizedDescriptor.canonicalSource = source.canonicalSource;
  if ( !source.canonicalProviderKey.isEmpty() )
    normalizedDescriptor.providerKey = source.canonicalProviderKey;

  const SourceKey sourceKey = normalizedDescriptor.sourceKey();
  {
    // Dedup lookup. The common case (a NEW asset) must not copy any shard, so
    // the scan goes through the live-side source-identity index; only a hit
    // resolves the record (and, for the update path, takes mutable access,
    // which copies that one shard).
    const std::optional<AssetId> dedupOwner = m_impl->records.sourceKeyOwner( normalizedDescriptor );

    if ( dedupOwner )
    {
      const Impl::AssetRecord *dedupRecord = m_impl->records.find( *dedupOwner );
      if ( dedupRecord )
      {
        // Dedup hit. The bytes behind the stable path may still have changed:
        // OutputCommitter's publish-then-swap replaces them, and a source file
        // can be mutated externally. Reuse silently would leave the snapshot
        // (and any displayed layer) stale while the content moved under it
        // (#687).
        const AssetId dedupId = dedupRecord->snapshot.id();
        const bool structureDiffers = dedupRecord->snapshot.structure() != source.structure;
        // #726 revision convergence: a re-publication whose producing execution
        // is unchanged (same execution fingerprint on the existing derivation)
        // and whose structure snapshot still matches IS the same artifact —
        // advancing the revision would fabricate a change that downstream
        // fingerprints then chase forever. Any real difference (structure
        // changed, fingerprint different/absent) keeps the #687 update
        // semantics.
        const bool sameExecutionRepublished =
          !structureDiffers && !request.executionFingerprint.isEmpty()
          && dedupRecord->derivation.has_value()
          && dedupRecord->derivation->executionFingerprint == request.executionFingerprint;
        if ( sameExecutionRepublished ||
             ( !request.notifyUpdateOnReuse && !structureDiffers ) )
        {
          watchAssetSource( dedupRecord->snapshot.source().canonicalSource );
          return RegisterResult{ dedupId, true, {} };
        }

        // Treat the asset as updated: refresh the snapshot from the fresh
        // resolution, advance the revision one step (mirroring relocate), and
        // emit assetChanged so displays reload. The descriptor is preserved —
        // the re-registration carries a bare provider/path descriptor and must
        // not drop the stored dataOptions (which also key the identity).
        Impl::AssetRecord *record = m_impl->records.findMutable( dedupId );
        if ( record )
        {
          const QString updatedSource = record->snapshot.source().canonicalSource;
          AssetSnapshot fresh{ dedupId,
                               record->snapshot.revision().next(),
                               record->snapshot.source(),
                               source.kind,
                               source.state,
                               record->snapshot.capabilities() | source.capabilities
                                 | request.additionalCapabilities,
                               record->snapshot.persistence(),
                               source.storageKind,
                               source.displayName,
                               source.structure,
                               record->snapshot.acquisitionTime(),
                               record->snapshot.parentCollectionId() };
          record->snapshot = std::move( fresh );
          // The descriptor is preserved, so both identity indexes are
          // unchanged; no resync is required.
          m_impl->publishSnapshot();
          emit assetChanged( dedupId );
          watchAssetSource( updatedSource );
          return RegisterResult{ dedupId, true, resolved.diagnostics() };
        }
        // A DirectConnection slot re-entered and removed the asset between the
        // lookup and the update: fall through to a fresh registration.
      }
    }
  }

  const AssetId id = AssetId::generate();
  const AssetCapabilities capabilities =
    source.capabilities | request.additionalCapabilities;
  AssetSnapshot snapshot{ id,
                          AssetRevision::initial(),
                          normalizedDescriptor,
                          source.kind,
                          source.state,
                          capabilities,
                          request.persistence,
                          source.storageKind,
                          source.displayName,
                          source.structure,
                          request.acquisitionTime };
  Impl::AssetRecord record{ sourceKey, std::move( snapshot ) };
  record.virtualRecipe = virtualRecipe;
  m_impl->records.append( std::move( record ) );
  m_impl->publishSnapshot();

  emit assetAdded( id );
  watchAssetSource( normalizedDescriptor.canonicalSource );
  return RegisterResult{ id, false, resolved.diagnostics() };
}

Result<AssetId> DataManager::restoreSource( const RestoreRequest &request )
{
  if ( QThread::currentThread() != thread() )
    return Result<AssetId>::failure( wrongThreadDiagnostic() );

  if ( request.id.isNull() )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "restore.invalid_asset_id" ),
                  QStringLiteral( "A persisted Data Asset requires a valid id" ),
                  DiagnosticSeverity::Error } );
  }

  const Result<internal::ResolvedSource> resolved =
    m_impl->providers->resolve( request.source );
  if ( !resolved )
    return Result<AssetId>::failure( resolved.diagnostics() );

  const internal::ResolvedSource &source = resolved.value();
  SourceDescriptor normalizedDescriptor = request.source;
  if ( !source.canonicalSource.isEmpty() )
    normalizedDescriptor.canonicalSource = source.canonicalSource;
  if ( !source.canonicalProviderKey.isEmpty() )
    normalizedDescriptor.providerKey = source.canonicalProviderKey;
  const SourceKey sourceKey = normalizedDescriptor.sourceKey();

  const Impl::AssetRecord *existingId = m_impl->records.find( request.id );
  if ( existingId )
  {
    if ( existingId->sourceKey == sourceKey )
      return Result<AssetId>::success( request.id, resolved.diagnostics() );
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "restore.asset_id_conflict" ),
                  QStringLiteral( "The persisted Asset ID is already bound to another source" ),
                  DiagnosticSeverity::Error } );
  }

  if ( m_impl->records.sourceKeyOwner( normalizedDescriptor ) )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "restore.source_conflict" ),
                  QStringLiteral( "The persisted source is already bound to another Asset ID" ),
                  DiagnosticSeverity::Error } );
  }

  const AssetRevision revision =
    request.revision.isValid() ? request.revision : AssetRevision::initial();
  AssetSnapshot snapshot{ request.id,
                          revision,
                          normalizedDescriptor,
                          source.kind,
                          source.state,
                          source.capabilities,
                          request.persistence,
                          source.storageKind,
                          source.displayName,
                          source.structure,
                          request.acquisitionTime };
  m_impl->records.append(
    Impl::AssetRecord{ sourceKey, std::move( snapshot ) } );
  m_impl->publishSnapshot();
  emit assetAdded( request.id );
  watchAssetSource( normalizedDescriptor.canonicalSource );
  return Result<AssetId>::success( request.id, resolved.diagnostics() );
}

Result<RelocateResult> DataManager::relocate( const RelocateRequest &request )
{
  if ( QThread::currentThread() != thread() )
    return Result<RelocateResult>::failure( wrongThreadDiagnostic() );

  // Read-only access first: every refusal below (unknown asset, kind or
  // structure mismatch, source conflict) must not pay the shard copy that
  // mutable access performs.
  const Impl::AssetRecord *recordIt = m_impl->records.find( request.id );
  if ( !recordIt )
  {
    return Result<RelocateResult>::failure(
      Diagnostic{ QStringLiteral( "relocate.unknown_asset" ),
                  QStringLiteral( "No registered asset matches the requested id" ),
                  DiagnosticSeverity::Error } );
  }

  const AssetSnapshot &current = recordIt->snapshot;

  // Resolve the replacement through the provider seam so its canonical identity
  // and structural metadata are computed the same way as a fresh registration.
  const Result<internal::ResolvedSource> resolved =
    m_impl->providers->resolve( request.replacement );
  if ( !resolved )
    return Result<RelocateResult>::failure( resolved.diagnostics() );

  const internal::ResolvedSource &replacement = resolved.value();

  // Relocation cannot change what the asset is. The replacement must be the
  // same kind of data.
  if ( replacement.kind != current.kind() )
  {
    return Result<RelocateResult>::failure(
      Diagnostic{ QStringLiteral( "relocate.kind_mismatch" ),
                  QStringLiteral( "The replacement source is a different kind of data" ),
                  DiagnosticSeverity::Error } );
  }

  // Validate the replacement's structure before mutating the catalog, so a
  // moved source cannot silently swap in an incompatible dataset under the
  // existing Asset ID.
  if ( !structuresCompatible( current.structure(), replacement.structure ) )
  {
    return Result<RelocateResult>::failure(
      Diagnostic{ QStringLiteral( "relocate.structure_mismatch" ),
                  QStringLiteral( "The replacement source has an incompatible structure" ),
                  DiagnosticSeverity::Error } );
  }

  SourceDescriptor normalizedDescriptor = request.replacement;
  if ( !replacement.canonicalSource.isEmpty() )
    normalizedDescriptor.canonicalSource = replacement.canonicalSource;
  if ( !replacement.canonicalProviderKey.isEmpty() )
    normalizedDescriptor.providerKey = replacement.canonicalProviderKey;
  const SourceKey newSourceKey = normalizedDescriptor.sourceKey();

  // The relocated source must not collide with another registered asset.
  if ( const std::optional<AssetId> owner =
           m_impl->records.sourceKeyOwner( normalizedDescriptor );
       owner && *owner != request.id )
  {
    return Result<RelocateResult>::failure(
      Diagnostic{ QStringLiteral( "relocate.source_conflict" ),
                  QStringLiteral( "The replacement source is already bound to another Asset ID" ),
                  DiagnosticSeverity::Error } );
  }

  // Recompute the SourceKey index in place — the same Asset ID is preserved.
  const AssetRevision newRevision = current.revision().next();
  AssetSnapshot updated{ current.id(),
                         newRevision,
                         normalizedDescriptor,
                         replacement.kind,
                         replacement.state,
                         replacement.capabilities,
                         current.persistence(),
                         replacement.storageKind,
                         replacement.displayName,
                         replacement.structure,
                         current.acquisitionTime(),
                         current.parentCollectionId() };
  // Validation passed: take mutable access now (this copies the owning shard
  // once) and apply the relocation.
  Impl::AssetRecord *mutableRecord = m_impl->records.findMutable( request.id );
  if ( !mutableRecord )
  {
    return Result<RelocateResult>::failure(
      Diagnostic{ QStringLiteral( "relocate.unknown_asset" ),
                  QStringLiteral( "No registered asset matches the requested id" ),
                  DiagnosticSeverity::Error } );
  }
  // Swap the source-identity index entry BEFORE the snapshot is replaced: the
  // store derives the previous identity from the record itself.
  m_impl->records.reindexSourceKey( request.id, normalizedDescriptor );
  const QString previousSource = current.source().canonicalSource;
  mutableRecord->sourceKey = newSourceKey;
  mutableRecord->snapshot = std::move( updated );
  // The canonical source moved: refresh this record's identity keys so the
  // path index neither keeps the old spelling nor misses the new one.
  m_impl->records.resyncKeys( request.id );
  m_impl->publishSnapshot();
  unwatchAssetSource( previousSource );
  watchAssetSource( normalizedDescriptor.canonicalSource );

  // Regenerate dependent virtual rasters: their recipes reference this asset
  // by AssetId, so a relocation must rewrite the generated VRT against the new
  // canonical source. The artifact path is unchanged; each dependent's
  // structure is unchanged (relocation validated it), but its file content
  // changed - report the change so displays reload.
  QVector<Diagnostic> relocateDiagnostics = resolved.diagnostics();
  for ( const AssetId &dependentId : strongDependentsOf( request.id ) )
    rewriteDependentVirtualRaster( dependentId, relocateDiagnostics );

  emit assetChanged( request.id );
  return Result<RelocateResult>::success(
    RelocateResult{ request.id, newRevision, std::move( relocateDiagnostics ) } );
}

std::optional<AssetSnapshot> DataManager::asset( AssetId id ) const
{
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return std::nullopt;
  const Impl::AssetRecord *record = snap->records.find( id );
  if ( !record )
    return std::nullopt;
  return record->snapshot;
}

QVector<AssetSnapshot> DataManager::assets( const AssetQuery &query, bool *hasMore ) const
{
  if ( hasMore )
    *hasMore = false;
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return {};
  const int limit = query.limit;
  QVector<AssetSnapshot> snapshots;
  if ( limit > 0 )
  {
    const quint64 capped = std::min( snap->records.size(), static_cast<quint64>( limit ) );
    snapshots.reserve( static_cast<int>( capped ) );
  }
  else
  {
    snapshots.reserve( static_cast<int>( snap->records.size() ) );
  }

  // Insertion order matches SnapshotView::forEach (sealed shards, then tail).
  // forEach cannot cancel, so this walk stops once a match past `limit`
  // proves hasMore. That further snapshot is not copied.
  bool truncated = false;
  auto consider = [&]( const Impl::AssetRecord &record ) -> bool {
    if ( query.kind && record.snapshot.kind() != *query.kind )
      return true;
    if ( query.state && record.snapshot.state() != *query.state )
      return true;
    if ( query.persistence && record.snapshot.persistence() != *query.persistence )
      return true;
    if ( limit > 0 && snapshots.size() >= limit )
    {
      truncated = true;
      return false;
    }
    snapshots.push_back( record.snapshot );
    return true;
  };
  auto walk = [&]( const std::shared_ptr<const internal::RecordShard> &shard ) -> bool {
    if ( !shard )
      return true;
    for ( const Impl::AssetRecord &record : shard->records )
    {
      internal::catalogScaleCounters().recordVisits.fetch_add( 1, std::memory_order_relaxed );
      if ( !consider( record ) )
        return false;
    }
    return true;
  };

  const internal::CatalogRecordStore::SnapshotView &view = snap->records;
  bool keep = true;
  if ( view.sealed )
  {
    for ( const auto &shard : *view.sealed )
    {
      if ( !walk( shard ) )
      {
        keep = false;
        break;
      }
    }
  }
  if ( keep )
    walk( view.tail );

  if ( hasMore )
    *hasMore = truncated;
  return snapshots;
}

std::optional<AssetSnapshot> DataManager::findByPath( const QString &path ) const
{
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return std::nullopt;

  // The published snapshot carries the generation-scoped path index: one
  // lookup resolves the QUERY's identity spellings and probes the shard key
  // maps. No per-record aliasing, no per-record filesystem canonicalization —
  // the O(N)-syscall scan this replaced is recorded in
  // benchmarks/observatory/obs_dataset_find_by_path_hotspot.json. Semantics
  // (alias/string identity first, then raw/canonical/absolute path tiers for
  // non-virtual spellings on both sides, first match in insertion order) match
  // the previous scan for every static-filesystem case and are pinned by the
  // equivalence oracle in tests/test_data_scale.cpp. The one documented
  // difference: a record's canonical identity is resolved at registration /
  // relocation time rather than per probe (see the header's contract note), so
  // a path retargeted AFTER registration is not observed until it re-registers.
  const Impl::AssetRecord *record = snap->records.probe( path );
  if ( !record )
    return std::nullopt;
  return record->snapshot;
}

quint64 DataManager::catalogGeneration() const
{
  // Review A-F2: read the generation through the atomically-published
  // snapshot, never the plain (mutation-owned) counter — this accessor is
  // worker-safe by contract. The snapshot is published at construction, so
  // the fallback is unreachable; return 0 rather than race a raw read.
  const auto snap = m_impl->getSnapshot();
  return snap ? snap->generation : 0;
}

std::optional<DerivationRecord> DataManager::provenance( AssetId id ) const
{
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return std::nullopt;
  const Impl::AssetRecord *record = snap->records.find( id );
  if ( !record )
    return std::nullopt;
  return record->derivation;
}

QVector<AssetId> DataManager::derivedFrom( AssetId id ) const
{
  QVector<AssetId> result;
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return result;
  const Impl::AssetRecord *record = snap->records.find( id );
  if ( !record || !record->derivation )
    return result;
  for ( const DerivationInput &input : record->derivation->inputs )
    result.append( input.assetId );
  return result;
}

QVector<AssetId> DataManager::derivedOutputsOf( AssetId id ) const
{
  QVector<AssetId> result;
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return result;
  snap->records.forEach( [&]( const Impl::AssetRecord &record ) {
    if ( !record.derivation )
      return;
    for ( const DerivationInput &input : record.derivation->inputs )
    {
      if ( input.assetId == id )
      {
        result.append( record.snapshot.id() );
        break;
      }
    }
  } );
  return result;
}

QVector<AssetId> DataManager::derivedOutputsOfCollection( CollectionId id ) const
{
  QVector<AssetId> result;
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return result;
  const auto colAssetId = AssetId::fromString( id.toString() );
  snap->records.forEach( [&]( const Impl::AssetRecord &record ) {
    if ( !record.derivation )
      return;
    if ( record.derivation->collectionId && *record.derivation->collectionId == id )
    {
      result.append( record.snapshot.id() );
      return;
    }
    if ( colAssetId )
    {
      for ( const DerivationInput &input : record.derivation->inputs )
      {
        if ( input.assetId == *colAssetId )
        {
          result.append( record.snapshot.id() );
          break;
        }
      }
    }
  } );
  return result;
}

Result<void> DataManager::attachDerivationRecord( AssetId id,
                                                  const DerivationRecord &derivation )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  Impl::AssetRecord *it = m_impl->records.findMutable( id );
  if ( !it )
  {
    return Result<void>::failure(
      { QStringLiteral( "data.asset.unknown" ),
        QStringLiteral( "Cannot attach a Derivation Record to an unregistered asset" ) } );
  }

  DerivationRecord stamped = derivation;
  stamped.outputAssetId = id;
  // Replacing an existing derivation (#687): a re-commit over the same stable
  // path rewrites provenance under an unchanged asset identity. Emit one
  // assetChanged so observers refresh, mirroring the revision bump emitted by
  // the registerSource update path. A first attach stays silent — registration
  // already emitted assetAdded for the fresh asset.
  const bool replaced = it->derivation.has_value();
  it->derivation = stamped;
  m_impl->publishSnapshot();
  if ( replaced )
    emit assetChanged( id );
  return Result<void>::success();
}

Result<AssetLease> DataManager::acquire( const AssetRef &asset, const AssetUse &use )
{
  if ( QThread::currentThread() != thread() )
    return Result<AssetLease>::failure( wrongThreadDiagnostic() );

  const Impl::AssetRecord *recordIt = m_impl->records.find( asset.id );
  if ( !recordIt )
  {
    return Result<AssetLease>::failure(
      Diagnostic{ QStringLiteral( "asset.unknown" ),
                  QStringLiteral( "No registered asset matches the requested id" ),
                  DiagnosticSeverity::Error } );
  }

  if ( asset.expectedRevision.isValid() && recordIt->snapshot.revision() != asset.expectedRevision )
  {
    return Result<AssetLease>::failure(
      Diagnostic{ QStringLiteral( "asset.stale_revision" ),
                  QStringLiteral( "The asset revision no longer matches the expected revision" ),
                  DiagnosticSeverity::Error } );
  }

  // One Vector Asset may grant at most one Edit Lease at a time. View and Task
  // leases are unconstrained; editing is exclusive so that uncommitted QGIS
  // edit buffers never become a cross-view collaboration mechanism.
  if ( use.kind == LeaseKind::Edit )
  {
    for ( const Impl::LeaseRecord &lease : m_impl->leases )
    {
      if ( lease.control->assetId == asset.id && lease.control->active &&
           lease.control->kind == LeaseKind::Edit )
      {
        return Result<AssetLease>::failure(
          Diagnostic{ QStringLiteral( "asset.edit_lease_conflict" ),
                      QStringLiteral( "The asset is already being edited; commit or "
                                      "roll back the current edit session first" ),
                      DiagnosticSeverity::Error } );
      }
    }
  }

  const quint64 token = m_impl->nextLeaseToken++;
  // The control holds a std::atomic flag, so it is built in place rather
  // than move-constructed from a temporary.
  auto control = std::make_shared<internal::AssetLeaseControl>();
  control->assetId = asset.id;
  control->token = token;
  control->kind = use.kind;
  control->purpose = use.purpose;
  control->manager = this;
  control->active.store( true, std::memory_order_release );
  m_impl->leases.push_back( Impl::LeaseRecord{ control } );
  m_impl->publishSnapshot();

  return Result<AssetLease>::success( AssetLease{ std::move( control ) } );
}

Result<void> DataManager::commitEdit( AssetId id )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  Impl::AssetRecord *recordIt = m_impl->records.findMutable( id );
  if ( !recordIt )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "asset.unknown" ),
                  QStringLiteral( "No registered asset matches the requested id" ),
                  DiagnosticSeverity::Error } );
  }

  const auto leaseIt =
    std::find_if( m_impl->leases.begin(), m_impl->leases.end(),
                  [&]( const Impl::LeaseRecord &lease ) {
                    return lease.control->assetId == id && lease.control->active &&
                           lease.control->kind == LeaseKind::Edit;
                  } );
  if ( leaseIt == m_impl->leases.end() )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "asset.no_edit_lease" ),
                  QStringLiteral( "The asset has no active Edit Lease to commit" ),
                  DiagnosticSeverity::Error } );
  }

  // A successful commit advances the Asset Revision and refreshes other Display
  // Layers via assetChanged.
  const AssetRevision newRevision = recordIt->snapshot.revision().next();
  recordIt->snapshot = AssetSnapshot{ recordIt->snapshot.id(),
                                      newRevision,
                                      recordIt->snapshot.source(),
                                      recordIt->snapshot.kind(),
                                      recordIt->snapshot.state(),
                                      recordIt->snapshot.capabilities(),
                                      recordIt->snapshot.persistence(),
                                      recordIt->snapshot.storageKind(),
                                      recordIt->snapshot.displayName(),
                                      recordIt->snapshot.structure(),
                                      recordIt->snapshot.acquisitionTime(),
                                      recordIt->snapshot.parentCollectionId() };

  ( *leaseIt ).control->active = false;
  ( *leaseIt ).control->manager.clear();
  m_impl->leases.erase( leaseIt );
  m_impl->publishSnapshot();

  emit assetChanged( id );
  return Result<void>::success();
}

Result<void> DataManager::notifyExternalContentChange( AssetId id )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  const Impl::AssetRecord *current = m_impl->records.find( id );
  if ( !current )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "asset.unknown" ),
                  QStringLiteral( "No registered asset matches the requested id" ),
                  DiagnosticSeverity::Error } );
  }

  // R15-B (B06): the bytes changed, so the metadata facts derived from them
  // (structure: size/bands/CRS; state; capabilities) are invalid too. Keeping
  // the old snapshot under a NEW revision served stale facts as current (a
  // re-published raster with a different band count kept advertising the old
  // one). Re-derive them through the provider seam — the same resolution
  // registerSource's #687 update path uses. When the new content does not
  // resolve, the asset is flagged unusable (state Error) instead of staying
  // Ready on facts that no longer describe its bytes. Virtual rasters
  // (recipe-derived structure) and remote maps keep their snapshot.
  AssetState state = current->snapshot.state();
  AssetCapabilities capabilities = current->snapshot.capabilities();
  AssetKind kind = current->snapshot.kind();
  StorageKind storageKind = current->snapshot.storageKind();
  AssetStructure structure = current->snapshot.structure();
  QVector<Diagnostic> diagnostics;
  if ( !current->virtualRecipe.has_value() && kind != AssetKind::RemoteMap )
  {
    const Result<internal::ResolvedSource> resolved =
      m_impl->providers->resolve( current->snapshot.source() );
    if ( resolved )
    {
      state = resolved.value().state;
      capabilities = capabilities | resolved.value().capabilities;
      kind = resolved.value().kind;
      storageKind = resolved.value().storageKind;
      structure = resolved.value().structure;
      diagnostics = resolved.diagnostics();
    }
    else
    {
      state = AssetState::Error;
      diagnostics.append(
        Diagnostic{ QStringLiteral( "asset.content_unreadable" ),
                    QStringLiteral( "The changed source content no longer resolves; the asset is"
                                    " marked unusable until it does" ),
                    DiagnosticSeverity::Warning } );
      for ( const Diagnostic &cause : resolved.diagnostics() )
        diagnostics.append( Diagnostic{ cause.code, cause.message, DiagnosticSeverity::Warning } );
    }
  }

  // The provider call cannot touch the record store, but take mutable access
  // only now (it copies the owning shard) and re-check the record exists.
  Impl::AssetRecord *recordIt = m_impl->records.findMutable( id );
  if ( !recordIt )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "asset.unknown" ),
                  QStringLiteral( "No registered asset matches the requested id" ),
                  DiagnosticSeverity::Error } );
  }
  const AssetRevision newRevision = recordIt->snapshot.revision().next();
  recordIt->snapshot = AssetSnapshot{ recordIt->snapshot.id(),
                                      newRevision,
                                      recordIt->snapshot.source(),
                                      kind,
                                      state,
                                      capabilities,
                                      recordIt->snapshot.persistence(),
                                      storageKind,
                                      recordIt->snapshot.displayName(),
                                      structure,
                                      recordIt->snapshot.acquisitionTime(),
                                      recordIt->snapshot.parentCollectionId() };

  m_impl->publishSnapshot();
  emit assetChanged( id );

  // R30-T03 WP08: the input's bytes changed, so every recipe-dependent
  // virtual raster's on-disk artifact is now derived from stale inputs.
  // Regenerate each dependent through the SAME layout→publish→sweep
  // authority resolve() uses (never "refreshed" without recomputing); a
  // dependent whose inputs can no longer regenerate the artifact is flagged
  // Error with a typed diagnostic instead of staying Ready on stale facts.
  // One level deep: a dependent-of-dependent refreshes when its own input
  // (the direct dependent) changes and fires this same pass.
  for ( const AssetId &dependentId : strongDependentsOf( id ) )
    rewriteDependentVirtualRaster( dependentId, diagnostics );

  return Result<void>::success( diagnostics );
}

bool DataManager::rewriteDependentVirtualRaster(
  AssetId dependentId, QVector<Diagnostic> &diagnostics )
{
  Impl::AssetRecord *dependentIt = m_impl->records.findMutable( dependentId );
  if ( !dependentIt || !dependentIt->virtualRecipe.has_value() )
    return false;
  const QString vrtPath = dependentIt->snapshot.source().canonicalSource;

  // A regeneration that cannot run leaves the dependent honestly stale:
  // state Error (typed diagnostic), assetChanged so displays stop serving
  // the old artifact as current. The structure snapshot is kept for
  // diagnosis; the recipe stays for a later successful regeneration.
  const auto flagStale = [this, &dependentIt, &diagnostics](
                           const QString &code, const QString &message ) {
    diagnostics.append( Diagnostic{ code, message, DiagnosticSeverity::Error } );
    dependentIt->snapshot = AssetSnapshot{ dependentIt->snapshot.id(),
                                           dependentIt->snapshot.revision().next(),
                                           dependentIt->snapshot.source(),
                                           dependentIt->snapshot.kind(),
                                           AssetState::Error,
                                           dependentIt->snapshot.capabilities(),
                                           dependentIt->snapshot.persistence(),
                                           dependentIt->snapshot.storageKind(),
                                           dependentIt->snapshot.displayName(),
                                           dependentIt->snapshot.structure(),
                                           dependentIt->snapshot.acquisitionTime(),
                                           dependentIt->snapshot.parentCollectionId() };
    m_impl->publishSnapshot();
    emit assetChanged( dependentIt->snapshot.id() );
  };

  // R30-T03 WP08 / R1 review P2-3: ONE provider resolution owns the whole
  // regeneration — layout, warp staging, sidecar publish, post-commit sweep
  // and the fresh structure — so there is no second publish and no silent
  // refresh-failure window between "artifact changed" and "record updated".
  const Result<internal::ResolvedSource> resolved =
    m_impl->providers->resolve( dependentIt->snapshot.source() );
  if ( !resolved )
  {
    const QVector<Diagnostic> causes = resolved.diagnostics();
    const QString code =
      causes.isEmpty() ? QStringLiteral( "virtual_raster.dependent_regenerate_failed" )
                       : causes.first().code;
    // Pre-publish failures keep the old target intact: no reload, warning
    // only (the frozen relocate vocabulary, #1473 review) — every other
    // failure (missing inputs, warp failure, cancellation) flags the
    // dependent honestly stale instead of leaving it Ready on facts that no
    // longer describe the artifact.
    if ( code == QLatin1String( "virtual_raster.write_failed" ) )
    {
      diagnostics.append( Diagnostic{
        QStringLiteral( "relocate.dependent_vrt_write_failed" ),
        QStringLiteral( "Failed to rewrite dependent virtual raster VRT atomically: %1" )
          .arg( vrtPath ),
        DiagnosticSeverity::Warning } );
      return false;
    }
    if ( code == QLatin1String( "virtual_raster.verify_failed" ) )
    {
      // A REAL post-commit read-back failure takes the same frozen branch as
      // the injected seam below (R2 review N2): bytes are committed but
      // suspect — reload displays, surface the frozen Error code, and keep
      // the record on its previous facts (which at worst describe the
      // previous generation, never fabricated ones).
      emit assetChanged( dependentId );
      diagnostics.append( Diagnostic{
        QStringLiteral( "relocate.dependent_vrt_verify_failed" ),
        QStringLiteral( "Dependent virtual raster VRT published but read-back verification "
                        "failed — the target holds suspect bytes: %1" )
          .arg( vrtPath ),
        DiagnosticSeverity::Error } );
      return true;
    }
    QString message = QStringLiteral( "Regenerating dependent virtual raster %1 failed" )
                        .arg( vrtPath );
    for ( const Diagnostic &cause : causes )
      message += QStringLiteral( ": %1" ).arg( cause.message );
    flagStale( code, message );
    return true;
  }

  // Test-only seam (#1473 review): convert a real Ok resolution into the
  // typed post-publish VerifyFailed state so the suspect-bytes branch is
  // exercised deterministically (the provider's own read-back verify needs
  // silent corruption to fail). Observable behavior is IDENTICAL to the
  // real verify-failure branch above — same frozen code, same single
  // assetChanged, same record handling.
  const bool injectedVerifyFault =
    SICNU_FAULT_POINT( "data_manager.dependent_vrt_verify" );
  if ( resolved.value().state == AssetState::Ready && !injectedVerifyFault )
  {
    // Self-heal: the record now describes the regenerated artifact (a
    // dependent previously flagged Error by a failed drift pass comes back
    // Ready on fresh facts).
    dependentIt->snapshot = AssetSnapshot{
      dependentIt->snapshot.id(),
      dependentIt->snapshot.revision().next(),
      dependentIt->snapshot.source(),
      resolved.value().kind,
      resolved.value().state,
      dependentIt->snapshot.capabilities() | resolved.value().capabilities,
      dependentIt->snapshot.persistence(),
      resolved.value().storageKind,
      dependentIt->snapshot.displayName(),
      resolved.value().structure,
      dependentIt->snapshot.acquisitionTime(),
      dependentIt->snapshot.parentCollectionId() };
    m_impl->publishSnapshot();
  }
  // VerifyFailed (real or injected): the rename already committed, the
  // target holds suspect bytes — reload displays and surface the frozen
  // Error diagnostic; the record keeps its previous (pre-swap) facts, which
  // at worst describe the previous generation, never fabricated ones.
  if ( injectedVerifyFault )
  {
    emit assetChanged( dependentId );
    diagnostics.append( Diagnostic{
      QStringLiteral( "relocate.dependent_vrt_verify_failed" ),
      QStringLiteral( "Dependent virtual raster VRT published but read-back verification "
                      "failed — the target holds suspect bytes: %1" )
        .arg( vrtPath ),
      DiagnosticSeverity::Error } );
    return true;
  }
  if ( resolved.value().state != AssetState::Ready )
  {
    // The provider resolved to a non-Ready state (e.g. unreadable): the
    // dependent is honestly stale.
    flagStale( QStringLiteral( "virtual_raster.dependent_regenerate_failed" ),
               QStringLiteral( "Dependent virtual raster %1 did not regenerate to a "
                               "usable state" )
                 .arg( vrtPath ) );
    return true;
  }
  emit assetChanged( dependentId );
  return true;
}

Result<void> DataManager::rollbackEdit( AssetId id )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  const Impl::AssetRecord *recordIt = m_impl->records.find( id );
  if ( !recordIt )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "asset.unknown" ),
                  QStringLiteral( "No registered asset matches the requested id" ),
                  DiagnosticSeverity::Error } );
  }

  const auto leaseIt =
    std::find_if( m_impl->leases.begin(), m_impl->leases.end(),
                  [&]( const Impl::LeaseRecord &lease ) {
                    return lease.control->assetId == id && lease.control->active &&
                           lease.control->kind == LeaseKind::Edit;
                  } );
  if ( leaseIt == m_impl->leases.end() )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "asset.no_edit_lease" ),
                  QStringLiteral( "The asset has no active Edit Lease to roll back" ),
                  DiagnosticSeverity::Error } );
  }

  // Rollback releases the Edit Lease without advancing the revision.
  ( *leaseIt ).control->active = false;
  ( *leaseIt ).control->manager.clear();
  m_impl->leases.erase( leaseIt );
  m_impl->publishSnapshot();

  return Result<void>::success();
}

int DataManager::leaseCount( AssetId id ) const
{
  checkLeaseReaderAffinity( this );
  return static_cast<int>(
    std::count_if( m_impl->leases.begin(), m_impl->leases.end(),
                   [&]( const Impl::LeaseRecord &lease ) {
                     // Active leases only (#703): see Impl::leaseImpacts.
                     return lease.control->assetId == id && lease.control->active;
                   } ) );
}

QVector<LeaseRef> DataManager::leases( AssetId id ) const
{
  checkLeaseReaderAffinity( this );
  QVector<LeaseRef> result;
  for ( const Impl::LeaseRecord &lease : m_impl->leases )
  {
    // Active leases only (#703): see Impl::leaseImpacts.
    if ( lease.control->assetId == id && lease.control->active )
    {
      result.append(
        LeaseRef{ lease.control->assetId, lease.control->token, lease.control->kind } );
    }
  }
  return result;
}

bool DataManager::hasActiveEditLease( AssetId id ) const
{
  checkLeaseReaderAffinity( this );
  for ( const Impl::LeaseRecord &lease : m_impl->leases )
  {
    if ( lease.control->assetId == id && lease.control->active &&
         lease.control->kind == LeaseKind::Edit )
      return true;
  }
  return false;
}

UnloadPlan DataManager::planUnload( AssetId id ) const
{
  checkLeaseReaderAffinity( this );
  AssetRevision revision;
  if ( const Impl::AssetRecord *record = m_impl->records.find( id ) )
    revision = record->snapshot.revision();

  return UnloadPlan{
    id, revision, m_impl->catalogGeneration, m_impl->leaseImpacts( id ),
    strongDependentsOf( id ) };
}

Result<void> DataManager::addStrongDependency( AssetId dependent, AssetId input )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  if ( dependent == input )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "dependency.cycle" ),
                  QStringLiteral( "An asset cannot strongly depend on itself" ),
                  DiagnosticSeverity::Error } );
  }

  if ( !m_impl->records.find( dependent ) || !m_impl->records.find( input ) )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "dependency.unknown_asset" ),
                  QStringLiteral( "Both assets must be registered to record a "
                                  "strong dependency" ),
                  DiagnosticSeverity::Error } );
  }

  // Duplicate edge: successful no-op.
  for ( const Impl::DependencyEdge &edge : m_impl->dependencyEdges )
  {
    if ( edge.dependent == dependent && edge.input == input )
      return Result<void>::success();
  }

  // Cycle check: adding dependent -> input closes a cycle exactly when
  // `dependent` is reachable from `input` following existing edges (i.e. the
  // input already depends on the dependent, transitively).
  {
    QVector<AssetId> stack{ input };
    QVector<AssetId> visited;
    while ( !stack.isEmpty() )
    {
      const AssetId current = stack.takeLast();
      if ( current == dependent )
      {
        return Result<void>::failure(
          Diagnostic{ QStringLiteral( "dependency.cycle" ),
                      QStringLiteral( "Adding this dependency would close a cycle "
                                      "in the strong-dependency graph" ),
                      DiagnosticSeverity::Error } );
      }
      if ( visited.contains( current ) )
        continue;
      visited.append( current );
      for ( const Impl::DependencyEdge &edge : m_impl->dependencyEdges )
      {
        if ( edge.dependent == current )
          stack.append( edge.input );
      }
    }
  }

  m_impl->dependencyEdges.append( Impl::DependencyEdge{ dependent, input } );
  // The edge changes the catalog's dependency state: any UnloadPlan captured
  // before this point is stale (its strongDependents impact is out of date),
  // exactly as with any other catalog mutation.
  m_impl->publishSnapshot();
  return Result<void>::success();
}

QVector<AssetId> DataManager::strongDependenciesOf( AssetId id ) const
{
  // Live-container reader (#703/A-F2 shape): the release-noop Q_ASSERT left
  // off-affinity calls racing dependencyEdges silently; warn through the same
  // once-only channel the lease readers use so the violation is visible in
  // release builds too (#1457).
  checkLeaseReaderAffinity( this, "dependency edges" );
  QVector<AssetId> inputs;
  for ( const Impl::DependencyEdge &edge : m_impl->dependencyEdges )
  {
    if ( edge.dependent == id )
      inputs.append( edge.input );
  }
  return inputs;
}

QVector<AssetId> DataManager::strongDependentsOf( AssetId id ) const
{
  checkLeaseReaderAffinity( this, "dependency edges" );
  QVector<AssetId> dependents;
  for ( const Impl::DependencyEdge &edge : m_impl->dependencyEdges )
  {
    if ( edge.input == id )
      dependents.append( edge.dependent );
  }
  return dependents;
}

Result<AssetId> DataManager::createVirtualRaster(
  const VirtualRasterRecipe &recipe, PersistencePolicy persistence,
  sicnu::geo::ConvertProgress *preparationProgress )
{
  if ( QThread::currentThread() != thread() )
    return Result<AssetId>::failure( wrongThreadDiagnostic() );

  // Preflight first: a hard-failure verdict registers nothing.
  const PreflightResult preflight = preflightVirtualRaster( recipe, *this );
  if ( !preflight.canCreate )
    return Result<AssetId>::failure( preflight.diagnostics );

  // RequiresReprojection used to be refused here ("warped VRTs are a
  // follow-up"). R29-T02 WP06 delivered the warp: the provider reprojects
  // each CRS-differing/rotated input onto the target grid through the
  // geospatial warp seam and composes the VRT over the warped intermediates,
  // so the verdict now creates for real — canCreate (preflight) already
  // gates the unresolved shapes (no target CRS / cross-CRS without a target
  // resolution).

  // The recipe hash keys both dedup (via the descriptor) and the scratch
  // artifact path: same recipe -> same path -> same SourceKey -> reuse.
  // RFC 8785 canonical JSON + SHA-256 (Issue #1450, ADR 0178).
  const QByteArray canonicalRecipe = canonicalizeJsonRfc8785( recipe.toJson() );
  const QString recipeHash = QString::fromUtf8(
    QCryptographicHash::hash( canonicalRecipe, QCryptographicHash::Sha256 ).toHex() );

  if ( !m_impl->vrtScratchDir || !m_impl->vrtScratchDir->isValid() )
    m_impl->vrtScratchDir = std::make_unique<QTemporaryDir>();
  if ( !m_impl->vrtScratchDir->isValid() )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "virtual_raster.scratch_dir_unavailable" ),
                  QStringLiteral( "Failed to create scratch directory for virtual raster" ),
                  DiagnosticSeverity::Error } );
  }
  const QString vrtPath = QStringLiteral( "%1/vrt_%2.vrt" )
                            .arg( m_impl->vrtScratchDir->path(), recipeHash );

  SourceDescriptor source;
  source.providerKey = QStringLiteral( "vrt" );
  source.canonicalSource = vrtPath;
  source.dataOptions.insert( QStringLiteral( "recipe" ),
                             QString::fromUtf8( canonicalRecipe ) );

  RegisterRequest request;
  request.source = source;
  request.persistence = persistence;
  request.preparationProgress = preparationProgress;
  const RegisterResult registered =
    registerSourceInternal( request, std::optional<VirtualRasterRecipe>( recipe ) );
  if ( registered.assetId.isNull() )
    return Result<AssetId>::failure( registered.diagnostics );

  // A dedup hit already carries the recipe and its edges.
  if ( registered.reusedExisting )
    return Result<AssetId>::success( registered.assetId );

  // registerSource emitted assetAdded before returning; a DirectConnection
  // slot may have re-entered and unloaded/reaped the just-registered asset.
  Impl::AssetRecord *recordIt = m_impl->records.findMutable( registered.assetId );
  if ( !recordIt )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "virtual_raster.vanished" ),
                  QStringLiteral( "The virtual raster was unloaded while being created" ),
                  DiagnosticSeverity::Error } );
  }
  recordIt->virtualRecipe = recipe;

  // One edge per DISTINCT input asset (a recipe may reference one asset in
  // several bands). On a cycle (a recipe consuming its own dependents), roll
  // the registration back so nothing partial remains.
  QVector<AssetId> distinctInputs;
  for ( const BandRef &bandRef : recipe.inputs )
  {
    if ( !distinctInputs.contains( bandRef.asset ) )
      distinctInputs.append( bandRef.asset );
  }
  for ( const AssetId &input : distinctInputs )
  {
    const Result<void> edge = addStrongDependency( registered.assetId, input );
    if ( !edge )
    {
      // Compensating rollback. A FAILED unload must not vanish: it would
      // leave a partially-registered virtual asset (missing edges) behind a
      // reported failure (#703). Surface the unload diagnostics alongside the
      // triggering ones so the caller sees both the cause and the leftovers.
      const UnloadPlan plan = planUnload( registered.assetId ).confirmedCascade();
      const Result<void> rollback = unload( plan );
      QVector<Diagnostic> diagnostics = edge.diagnostics();
      if ( !rollback )
        diagnostics.append( rollback.diagnostics() );
      return Result<AssetId>::failure( diagnostics );
    }
  }

  return Result<AssetId>::success( registered.assetId );
}

std::optional<VirtualRasterRecipe> DataManager::virtualRasterRecipe(
  AssetId id ) const
{
  Q_ASSERT( QThread::currentThread() == thread() );
  const Impl::AssetRecord *record = m_impl->records.find( id );
  if ( !record )
    return std::nullopt;
  return record->virtualRecipe;
}

Result<AssetId> DataManager::restoreVirtualRaster(
  const RestoreVirtualRasterRequest &request )
{
  if ( QThread::currentThread() != thread() )
    return Result<AssetId>::failure( wrongThreadDiagnostic() );

  if ( request.id.isNull() )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "restore.invalid_asset_id" ),
                  QStringLiteral( "A persisted virtual raster requires a valid id" ),
                  DiagnosticSeverity::Error } );
  }
  if ( request.recipe.inputs.isEmpty() )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "recipe.invalid" ),
                  QStringLiteral( "A persisted virtual raster recipe has no inputs" ),
                  DiagnosticSeverity::Error } );
  }

  // The recipe hash keys the descriptor and the deterministic scratch path,
  // exactly as createVirtualRaster derives them - same recipe -> same path ->
  // same SourceKey -> dedup across save/restore.
  // RFC 8785 canonical JSON + SHA-256 (Issue #1450, ADR 0178).
  const QByteArray canonicalRecipe = canonicalizeJsonRfc8785( request.recipe.toJson() );
  const QString recipeHash = QString::fromUtf8(
    QCryptographicHash::hash( canonicalRecipe, QCryptographicHash::Sha256 ).toHex() );

  if ( !m_impl->vrtScratchDir || !m_impl->vrtScratchDir->isValid() )
    m_impl->vrtScratchDir = std::make_unique<QTemporaryDir>();
  if ( !m_impl->vrtScratchDir->isValid() )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "virtual_raster.scratch_dir_unavailable" ),
                  QStringLiteral( "Failed to create scratch directory for virtual raster" ),
                  DiagnosticSeverity::Error } );
  }
  const QString vrtPath = QStringLiteral( "%1/vrt_%2.vrt" )
                            .arg( m_impl->vrtScratchDir->path(), recipeHash );

  SourceDescriptor descriptor;
  descriptor.providerKey = QStringLiteral( "vrt" );
  descriptor.canonicalSource = vrtPath;
  descriptor.dataOptions.insert( QStringLiteral( "recipe" ),
                                 QString::fromUtf8( canonicalRecipe ) );
  const SourceKey sourceKey = descriptor.sourceKey();

  // Conflict guards mirror restoreSource: an id already bound to a different
  // source, or this source already bound to a different id, are both refused.
  const Impl::AssetRecord *existing = m_impl->records.find( request.id );
  if ( existing )
  {
    if ( existing->sourceKey == sourceKey )
    {
      // Idempotent re-restore of the same virtual asset: re-bind any missing
      // edges whose inputs have since appeared, then return.
      QVector<Diagnostic> edgeDiagnostics;
      restoreVirtualRasterEdges( request, edgeDiagnostics );
      return Result<AssetId>::success( request.id, std::move( edgeDiagnostics ) );
    }
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "restore.asset_id_conflict" ),
                  QStringLiteral( "The persisted Asset ID is already bound to "
                                  "another source" ),
                  DiagnosticSeverity::Error } );
  }
  if ( m_impl->records.sourceKeyOwner( descriptor ) )
  {
    return Result<AssetId>::failure(
      Diagnostic{ QStringLiteral( "restore.source_conflict" ),
                  QStringLiteral( "The persisted source is already bound to "
                                  "another Asset ID" ),
                  DiagnosticSeverity::Error } );
  }

  QVector<Diagnostic> diagnostics;

  // Resolve through the provider. The provider looks up each input via the
  // bound AssetLookup; a missing input fails with virtual_raster.input_unavailable,
  // which we treat as a non-dropping Warning: the asset is still recorded in a
  // non-Ready state and its dependency edges are skipped.
  const Result<internal::ResolvedSource> resolved =
    m_impl->providers->resolve( descriptor, request.preparationProgress );
  const bool inputsPresent = bool( resolved );

  AssetSnapshot snapshot{ request.id,
                          request.revision.isValid() ? request.revision
                                                     : AssetRevision::initial(),
                          descriptor,
                          AssetKind::VirtualRaster,
                          inputsPresent ? resolved.value().state
                                        : AssetState::UnavailableSource,
                          // A non-Ready virtual raster with absent inputs cannot
                          // honor relocation (the relocate path re-resolves
                          // inputs); advertise no capabilities until the inputs
                          // return and the asset re-resolves to Ready.
                          inputsPresent ? resolved.value().capabilities
                                        : AssetCapability::None,
                          request.persistence,
                          StorageKind::File,
                          inputsPresent ? resolved.value().displayName
                                        : QStringLiteral( "VRT(unavailable)" ),
                          inputsPresent ? resolved.value().structure : AssetStructure{} };
  if ( resolved )
    diagnostics += resolved.diagnostics();

  Impl::AssetRecord record{ sourceKey, std::move( snapshot ) };
  record.virtualRecipe = request.recipe;
  m_impl->records.append( std::move( record ) );
  m_impl->publishSnapshot();
  emit assetAdded( request.id );

  restoreVirtualRasterEdges( request, diagnostics );

  return Result<AssetId>::success( request.id, std::move( diagnostics ) );
}

void DataManager::restoreVirtualRasterEdges(
  const RestoreVirtualRasterRequest &request, QVector<Diagnostic> &diagnostics )
{
  QVector<AssetId> distinctInputs;
  for ( const BandRef &bandRef : request.recipe.inputs )
  {
    if ( !distinctInputs.contains( bandRef.asset ) )
      distinctInputs.append( bandRef.asset );
  }
  for ( const AssetId &input : distinctInputs )
  {
    if ( !m_impl->records.find( input ) )
    {
      // A missing input is not a dropping condition: record a Warning and skip
      // the edge. The recipe still references the (persisted) AssetId, so a
      // future restore of that input can re-bind via idempotent re-restore.
      diagnostics.append(
        Diagnostic{ QStringLiteral( "virtual_raster.missing_input" ),
                    QStringLiteral( "A virtual raster input (%1) is missing from "
                                    "the restored project; its dependency edge "
                                    "is skipped" )
                      .arg( input.toString() ),
                    DiagnosticSeverity::Warning } );
      continue;
    }
    const Result<void> edge = addStrongDependency( request.id, input );
    if ( !edge )
      diagnostics += edge.diagnostics();
  }
}

void DataManager::pruneDependencyEdgesOf( AssetId id )
{
  m_impl->dependencyEdges.erase(
    std::remove_if( m_impl->dependencyEdges.begin(), m_impl->dependencyEdges.end(),
                    [&]( const Impl::DependencyEdge &edge ) {
                      return edge.dependent == id || edge.input == id;
                    } ),
    m_impl->dependencyEdges.end() );
}

Result<void> DataManager::unload( const UnloadPlan &confirmedPlan )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  const Impl::AssetRecord *recordIt = m_impl->records.find( confirmedPlan.assetId() );
  if ( !recordIt )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "unload.unknown_asset" ),
                  QStringLiteral( "The asset is no longer registered" ),
                  DiagnosticSeverity::Error } );
  }

  if ( confirmedPlan.catalogGeneration() != m_impl->catalogGeneration )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "unload.stale_plan" ),
                  QStringLiteral( "The unload plan was produced against an outdated catalog" ),
                  DiagnosticSeverity::Error } );
  }

  if ( confirmedPlan.revision() != recordIt->snapshot.revision() )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "unload.stale_revision" ),
                  QStringLiteral( "The asset revision no longer matches the unload plan" ),
                  DiagnosticSeverity::Error } );
  }

  const QVector<LeaseImpact> liveLeaseImpacts =
    m_impl->leaseImpacts( confirmedPlan.assetId() );

  // Normal unload is rejected while any active lease exists. A confirmed cascade
  // plan revokes those leases atomically rather than silently dropping them.
  if ( !confirmedPlan.cascade() && !liveLeaseImpacts.isEmpty() )
  {
    return Result<void>::failure( leasedRefusalDiagnostics( QStringLiteral( "unload" ),
                                                            liveLeaseImpacts ) );
  }

  // Normal unload is likewise rejected while any strong dependent consumes
  // this asset: unloading the input would silently break the dependent (e.g. a
  // Virtual Raster Asset's composition). A confirmed cascade removes the
  // dependents transitively, deepest-first, before this asset.
  const QVector<AssetId> dependents = strongDependentsOf( confirmedPlan.assetId() );
  if ( !confirmedPlan.cascade() && !dependents.isEmpty() )
  {
    QVector<Diagnostic> diagnostics;
    for ( const AssetId &dependent : dependents )
    {
      diagnostics.append(
        Diagnostic{ QStringLiteral( "unload.has_dependents" ),
                    QStringLiteral( "The asset cannot be unloaded: it is a strong "
                                    "dependency of asset %1; confirm a cascade to "
                                    "remove the dependent as well" )
                      .arg( dependent.toString() ),
                    DiagnosticSeverity::Error } );
    }
    return Result<void>::failure( diagnostics );
  }

  if ( confirmedPlan.cascade() )
  {
    // Remove every transitive dependent, deepest-first (post-order), so a
    // dependent is always removed before the assets it consumes. Leases on
    // dependents (e.g. their display layers) are revoked just like the main
    // asset's below.
    QVector<AssetId> removalOrder;
    QVector<AssetId> visited;
    // The collection pass runs entirely before any mutation, so iterating the
    // live edge list is safe; `visited` guards diamonds (a dependent reachable
    // through two paths is collected once).
    const std::function<void( AssetId )> collectDependents = [&]( AssetId id ) {
      for ( const Impl::DependencyEdge &edge : m_impl->dependencyEdges )
      {
        if ( edge.input != id || visited.contains( edge.dependent ) )
          continue;
        visited.append( edge.dependent );
        collectDependents( edge.dependent );
        removalOrder.append( edge.dependent );
      }
    };
    collectDependents( confirmedPlan.assetId() );

    for ( const AssetId &dependentId : removalOrder )
    {
      // Emit before locating: a connected slot may re-enter the manager and
      // mutate the records (mirroring the main-erase revalidation below).
      emit assetAboutToUnload( dependentId );
      const Impl::AssetRecord *dependentIt = m_impl->records.find( dependentId );
      if ( !dependentIt )
        continue;
      for ( const LeaseImpact &impact : m_impl->leaseImpacts( dependentId ) )
        revokeLease( impact.lease );
      unwatchAssetSource( dependentIt->snapshot.source().canonicalSource );
      m_impl->records.erase( dependentId );
      pruneChildFromCollections( dependentId );
      pruneDependencyEdgesOf( dependentId );
      m_impl->publishSnapshot();
      emit assetRemoved( dependentId );
    }
  }

  emit assetAboutToUnload( confirmedPlan.assetId() );

  // DATAPY-7: re-validate leaseImpacts after emit — a slot may have re-entered
  // and acquired a new lease which is not in liveLeaseImpacts (captured before
  // emit). A cascade revokes the fresh list (prevents a dangling LeaseRecord on
  // an erased asset); a non-cascade unload refuses instead, matching the
  // pre-emit lease-safety rule above.
  {
    const QVector<LeaseImpact> freshImpacts = m_impl->leaseImpacts( confirmedPlan.assetId() );
    if ( confirmedPlan.cascade() )
    {
      for ( const LeaseImpact &impact : freshImpacts )
        revokeLease( impact.lease );
    }
    else if ( !freshImpacts.isEmpty() )
    {
      return Result<void>::failure( leasedRefusalDiagnostics( QStringLiteral( "unload" ),
                                                              freshImpacts ) );
    }
  }

  // Re-locate the record: the cascade dependent removals above erased records,
  // invalidating the earlier pointer.
  const Impl::AssetRecord *eraseIt = m_impl->records.find( confirmedPlan.assetId() );
  if ( !eraseIt )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "unload.unknown_asset" ),
                  QStringLiteral( "The asset is no longer registered" ),
                  DiagnosticSeverity::Error } );
  }
  const QString unloadedSourcePath = eraseIt->snapshot.source().canonicalSource;
  m_impl->records.erase( confirmedPlan.assetId() );
  unwatchAssetSource( unloadedSourcePath );
  pruneChildFromCollections( confirmedPlan.assetId() );
  pruneDependencyEdgesOf( confirmedPlan.assetId() );
  m_impl->publishSnapshot();

  emit assetRemoved( confirmedPlan.assetId() );
  return Result<void>::success();
}

ReapResult DataManager::reap( const ReapRequest &request )
{
  ReapResult result;

  if ( QThread::currentThread() != thread() )
  {
    result.diagnostics.append( wrongThreadDiagnostic() );
    return result;
  }

  const Impl::AssetRecord *recordIt = m_impl->records.find( request.id );
  if ( !recordIt )
  {
    result.diagnostics.append(
      Diagnostic{ QStringLiteral( "reap.unknown_asset" ),
                  QStringLiteral( "The asset is no longer registered" ),
                  DiagnosticSeverity::Error } );
    return result;
  }

  const AssetSnapshot &snapshot = recordIt->snapshot;

  // Reaping is the capability-limited deletion command for temporary assets
  // only. A persistent asset is never reaped - its source is not owned by the
  // Data Manager's lifecycle.
  if ( snapshot.persistence() == PersistencePolicy::ProjectPersistent )
  {
    result.diagnostics.append(
      Diagnostic{ QStringLiteral( "reap.persistent" ),
                  QStringLiteral( "A ProjectPersistent asset cannot be reaped; "
                                  "use unload to remove it from the catalog" ),
                  DiagnosticSeverity::Error } );
    return result;
  }

  // The lease is the "still in use" signal. Reaping a leased asset would
  // revoke leases out from under a viewer or processor; refuse instead.
  const QVector<LeaseImpact> liveLeaseImpacts = m_impl->leaseImpacts( request.id );
  if ( !liveLeaseImpacts.isEmpty() )
  {
    result.diagnostics = leasedRefusalDiagnostics( QStringLiteral( "reap" ), liveLeaseImpacts );
    return result;
  }

  // Reaping an asset that a strong dependent consumes would silently break the
  // dependent, exactly as unload would; refuse with the same rule.
  const QVector<AssetId> dependents = strongDependentsOf( request.id );
  if ( !dependents.isEmpty() )
  {
    for ( const AssetId &dependent : dependents )
    {
      result.diagnostics.append(
        Diagnostic{ QStringLiteral( "reap.has_dependents" ),
                    QStringLiteral( "The asset cannot be reaped: it is a strong "
                                    "dependency of asset %1" )
                      .arg( dependent.toString() ),
                    DiagnosticSeverity::Error } );
    }
    return result;
  }

  // Announce before mutation so the Display Manager removes the layer, exactly
  // as unload does.
  emit assetAboutToUnload( request.id );

  // The emit runs DirectConnection slots that may re-enter the manager and
  // mutate the catalog (unload/reap/register), invalidating recordIt and the
  // pre-emit snapshot reference (same reentrancy family as DATAPY-7, which
  // unload() already handles). Re-locate the record and re-read everything
  // from the fresh state before erasing.
  const Impl::AssetRecord *freshIt = m_impl->records.find( request.id );
  if ( !freshIt )
  {
    result.diagnostics.append(
      Diagnostic{ QStringLiteral( "reap.unknown_asset" ),
                  QStringLiteral( "The asset was removed while reaping was announced" ),
                  DiagnosticSeverity::Error } );
    return result;
  }

  // The pre-emit policy and dependency gates must be revalidated too: a
  // DirectConnection slot may have promoted the asset or attached a strong
  // dependent while the unload announcement was being delivered.
  if ( freshIt->snapshot.persistence() == PersistencePolicy::ProjectPersistent )
  {
    result.diagnostics.append(
      Diagnostic{ QStringLiteral( "reap.persistent" ),
                  QStringLiteral( "A ProjectPersistent asset cannot be reaped; "
                                  "use unload to remove it from the catalog" ),
                  DiagnosticSeverity::Error } );
    return result;
  }
  const QVector<AssetId> freshDependents = strongDependentsOf( request.id );
  if ( !freshDependents.isEmpty() )
  {
    for ( const AssetId &dependent : freshDependents )
    {
      result.diagnostics.append(
        Diagnostic{ QStringLiteral( "reap.has_dependents" ),
                    QStringLiteral( "The asset cannot be reaped: it is a strong "
                                    "dependency of asset %1" )
                      .arg( dependent.toString() ),
                    DiagnosticSeverity::Error } );
    }
    return result;
  }

  // A slot may also have acquired a fresh lease on the asset during the emit;
  // revoke it like unload() does so no LeaseRecord dangles on an erased asset.
  const QVector<LeaseImpact> freshImpacts = m_impl->leaseImpacts( request.id );
  for ( const LeaseImpact &impact : freshImpacts )
    revokeLease( impact.lease );

  const QString sourcePath = freshIt->snapshot.source().canonicalSource;
  const bool deletable =
    freshIt->snapshot.capabilities().testFlag( AssetCapability::DeletableSource );

  m_impl->records.erase( request.id );
  unwatchAssetSource( sourcePath );
  pruneChildFromCollections( request.id );
  pruneDependencyEdgesOf( request.id );
  m_impl->publishSnapshot();
  result.unloaded = true;

  // Physical deletion is gated by DeletableSource. A temporary asset the Data
  // Manager did not publish (e.g. an imported scratch file) is unloaded but
  // its file is left on disk. NOTE: this deletes the single canonical source
  // file; multi-file resource sets (ENVI .hdr/.dat pairs, Shapefile components)
  // are a known follow-up to route through a provider deleteSource seam.
  if ( deletable && !sourcePath.isEmpty() && QFile::exists( sourcePath ) )
  {
    if ( !QFile::remove( sourcePath ) )
    {
      // The catalog entry is already gone; surface the orphaned file rather
      // than hiding it. The catalog never points at a deleted file because the
      // record is already removed.
      result.diagnostics.append(
        Diagnostic{ QStringLiteral( "reap.delete_failed" ),
                    QStringLiteral( "The asset was removed from the catalog but its "
                                    "source file could not be deleted: %1" )
                      .arg( sourcePath ),
                    DiagnosticSeverity::Warning } );
    }
    else
    {
      result.sourceDeleted = true;
    }
  }

  emit assetRemoved( request.id );
  return result;
}

Result<void> DataManager::promote( AssetId id )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  Impl::AssetRecord *recordIt = m_impl->records.findMutable( id );
  if ( !recordIt )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "promote.unknown_asset" ),
                  QStringLiteral( "The asset is no longer registered" ),
                  DiagnosticSeverity::Error } );
  }

  // Promoting an already-persistent asset is a successful no-op: no catalog
  // mutation, no signal.
  if ( recordIt->snapshot.persistence() == PersistencePolicy::ProjectPersistent )
    return Result<void>::success();

  // Rebuild the snapshot with the policy flipped; identity, revision, source,
  // structure, capabilities, acquisition time, and provenance are all preserved.
  // AssetSnapshot is immutable, so a fresh instance replaces the record (the
  // same pattern commitEdit uses to advance a revision; provenance lives in a
  // separate optional on the record and is untouched here).
  const AssetSnapshot &current = recordIt->snapshot;
  AssetSnapshot promoted{ current.id(),
                          current.revision(),
                          current.source(),
                          current.kind(),
                          current.state(),
                          current.capabilities(),
                          PersistencePolicy::ProjectPersistent,
                          current.storageKind(),
                          current.displayName(),
                          current.structure(),
                          current.acquisitionTime(),
                          current.parentCollectionId() };
  recordIt->snapshot = std::move( promoted );
  m_impl->publishSnapshot();

  emit assetChanged( id );
  return Result<void>::success();
}

TemporaryReapResult DataManager::reapSessionTemporaries()
{
  return reapTemporaries( PersistencePolicy::SessionTemporary );
}

TemporaryReapResult DataManager::reapTaskTemporaries()
{
  return reapTemporaries( PersistencePolicy::TaskTemporary );
}

TemporaryReapResult DataManager::reapTemporaries( PersistencePolicy policy )
{
  TemporaryReapResult result;

  if ( QThread::currentThread() != thread() )
  {
    result.diagnostics.append( wrongThreadDiagnostic() );
    return result;
  }

  // Collect the matching temporary asset ids first; reaping mutates the
  // records vector, so we cannot iterate it while removing. Leased assets are
  // skipped and reported (not force-revoked); the host decides what to do. An
  // asset with strong dependents is likewise not idle - reaping it would be
  // refused, so classify it as skipped up front rather than misreporting a
  // dependent-blocked asset as leased.
  QVector<AssetId> idle;
  m_impl->records.forEach( [&]( const Impl::AssetRecord &record ) {
    if ( record.snapshot.persistence() != policy )
      return;
    if ( !m_impl->leaseImpacts( record.snapshot.id() ).isEmpty() ||
         !strongDependentsOf( record.snapshot.id() ).isEmpty() )
    {
      result.skippedLeased.append( record.snapshot.id() );
    }
    else
    {
      idle.append( record.snapshot.id() );
    }
  } );

  for ( const AssetId &id : idle )
  {
    const ReapResult one = reap( ReapRequest{ id } );
    if ( one.unloaded )
    {
      ++result.reapedCount;
    }
    else
    {
      // An asset that was idle at collect-time but became leased (or was
      // otherwise refused) by reap-time is reported as skipped so the result's
      // skipped set stays complete - the host sees every temporary of this
      // policy that remained in the catalog, not just the ones leased at
      // classification.
      result.skippedLeased.append( id );
    }
    result.diagnostics.append( one.diagnostics );
  }

  return result;
}

void DataManager::pruneChildFromCollections( AssetId childId )
{
  for ( Impl::CollectionRecord &collection : m_impl->collections )
    collection.childAssetIds.removeAll( childId );
}

LeaseOutcome DataManager::releaseLease( const LeaseRef &lease )
{
  if ( QThread::currentThread() != thread() )
    return LeaseOutcome::Invalid;

  const auto it =
    std::find_if( m_impl->leases.begin(), m_impl->leases.end(),
                  [&]( const Impl::LeaseRecord &record ) {
                    return record.control->token == lease.token &&
                           record.control->assetId == lease.assetId;
                  } );
  if ( it == m_impl->leases.end() )
    return LeaseOutcome::Invalid;

  ( *it ).control->active = false;
  ( *it ).control->manager.clear();
  m_impl->leases.erase( it );
  m_impl->publishSnapshot();
  return LeaseOutcome::Released;
}

void DataManager::revokeLease( const LeaseRef &lease )
{
  const auto it =
    std::find_if( m_impl->leases.begin(), m_impl->leases.end(),
                  [&]( const Impl::LeaseRecord &record ) {
                    return record.control->token == lease.token &&
                           record.control->assetId == lease.assetId;
                  } );
  if ( it != m_impl->leases.end() )
  {
    ( *it ).control->active = false;
    ( *it ).control->manager.clear();
    m_impl->leases.erase( it );
  }
}

AssetLease::AssetLease( std::shared_ptr<internal::AssetLeaseControl> control )
  : m_control( std::move( control ) )
{
}

AssetLease::AssetLease( AssetLease &&other ) noexcept
  : m_control( std::move( other.m_control ) )
{
}

AssetLease &AssetLease::operator=( AssetLease &&other ) noexcept
{
  if ( this == &other )
    return *this;

  release();
  m_control = std::move( other.m_control );
  return *this;
}

AssetLease::~AssetLease()
{
  release();
}

bool AssetLease::isValid() const
{
  return m_control && m_control->active && !m_control->manager.isNull();
}

const AssetId &AssetLease::assetId() const
{
  static const AssetId nullAssetId;
  return m_control ? m_control->assetId : nullAssetId;
}

quint64 AssetLease::token() const
{
  return m_control ? m_control->token : 0;
}

LeaseKind AssetLease::kind() const
{
  return m_control ? m_control->kind : LeaseKind::View;
}

const QString &AssetLease::purpose() const
{
  static const QString emptyPurpose;
  return m_control ? m_control->purpose : emptyPurpose;
}

LeaseRef AssetLease::toRef() const
{
  return LeaseRef{ assetId(), token(), kind() };
}

LeaseOutcome AssetLease::release()
{
  if ( !m_control || !m_control->active.load( std::memory_order_acquire ) )
    return LeaseOutcome::Invalid;

  // Snapshot the manager QPointer once: it may be destroyed concurrently
  // (app shutdown while a foreign-thread lease unwinds). Calling isValid()
  // and then reading .data() again is a TOCTOU window that would dereference
  // a null/dangling QObject below.
  DataManager *manager = m_control->manager.data();
  if ( !manager )
    return LeaseOutcome::Invalid;

  if ( QThread::currentThread() != manager->thread() )
  {
    // Cross-thread release: releaseLease() refuses to mutate the lease
    // table from a foreign thread, and this destructor-bound call is the
    // holder's ONLY release attempt - returning Invalid here would strand
    // the lease (blocking unload/reap of the asset) until process exit.
    // Neutralize the control immediately and marshal the actual record
    // removal to the manager's thread (the queued call is dropped safely
    // if the manager is destroyed first).
    m_control->active.store( false, std::memory_order_release );
    m_control->manager.clear();
    QMetaObject::invokeMethod(
      manager,
      [manager, ref = toRef()]() { manager->releaseLease( ref ); },
      Qt::QueuedConnection );
    return LeaseOutcome::Released;
  }

  const LeaseOutcome outcome = manager->releaseLease( toRef() );
  return outcome;
}

CollectionCreateResult DataManager::createCollection( const CollectionCreateRequest &request )
{
  return restoreCollection( CollectionId::generate(), request );
}

CollectionCreateResult
DataManager::restoreCollection( CollectionId id, const CollectionCreateRequest &request )
{
  if ( QThread::currentThread() != thread() )
    return CollectionCreateResult{ {}, { wrongThreadDiagnostic() } };

  // Guard against a duplicate id (e.g. a double-read or a stale extension),
  // mirroring restoreSource's id-conflict handling.
  if ( m_impl->findCollection( id ) != m_impl->collections.end() )
  {
    return CollectionCreateResult{ {}, { Diagnostic{
      QStringLiteral( "collection.duplicate_id" ),
      QStringLiteral( "A collection with this id is already registered" ),
      DiagnosticSeverity::Error } } };
  }

  Impl::CollectionRecord record;
  record.id = id;
  record.displayName = request.displayName;
  record.metadata = request.metadata;
  m_impl->collections.push_back( std::move( record ) );
  m_impl->publishSnapshot();
  emit collectionAdded( id );
  return CollectionCreateResult{ id, {} };
}

std::optional<CollectionSnapshot> DataManager::collection( CollectionId id ) const
{
  Q_ASSERT( QThread::currentThread() == thread() );
  const auto it = m_impl->findCollection( id );
  if ( it == m_impl->collections.end() )
    return std::nullopt;
  // Reflect only children that still exist (a child reaped independently is
  // removed from the persisted list lazily on read).
  CollectionSnapshot snapshot;
  snapshot.id = it->id;
  snapshot.displayName = it->displayName;
  snapshot.metadata = it->metadata;
  for ( const AssetId &childId : it->childAssetIds )
  {
    if ( m_impl->records.find( childId ) )
      snapshot.childAssetIds.append( childId );
  }
  return snapshot;
}

QVector<CollectionId> DataManager::collections() const
{
  Q_ASSERT( QThread::currentThread() == thread() );
  QVector<CollectionId> ids;
  ids.reserve( m_impl->collections.size() );
  for ( const Impl::CollectionRecord &c : m_impl->collections )
    ids.append( c.id );
  return ids;
}

TemporalCollectionCreateResult
DataManager::createTemporalCollection( const TemporalCollectionCreateRequest &request )
{
  // Affinity FIRST (like every other mutator): the dedup scan below reads
  // m_impl->temporalCollections, and a foreign-thread caller must get the
  // clean wrongThreadDiagnostic instead of racing the container (adversarial
  // review of #724; restoreTemporalCollection's own guard would only fire
  // after the scan).
  if ( QThread::currentThread() != thread() )
    return TemporalCollectionCreateResult{ {}, false, { wrongThreadDiagnostic() } };

  // Dedup: re-registering the same collection (e.g. an agent re-registering
  // the same descriptor) returns the existing record instead of spamming
  // identical entries into the workspace.
  for ( const Impl::TemporalCollectionRecord_ &existing : m_impl->temporalCollections )
  {
    if ( existing.displayName == request.displayName && existing.descriptor == request.descriptor )
    {
      TemporalCollectionCreateResult result;
      result.collectionId = existing.id;
      result.reusedExisting = true;
      return result;
    }
  }
  return restoreTemporalCollection( CollectionId::generate(), 1, request );
}

TemporalCollectionCreateResult
DataManager::restoreTemporalCollection( CollectionId id, quint64 revision,
                                        const TemporalCollectionCreateRequest &request )
{
  if ( QThread::currentThread() != thread() )
    return TemporalCollectionCreateResult{ {}, false, { wrongThreadDiagnostic() } };

  if ( request.descriptor.trimmed().isEmpty() )
  {
    return TemporalCollectionCreateResult{ {}, false, { Diagnostic{
      QStringLiteral( "temporal_collection.empty_descriptor" ),
      QStringLiteral( "The temporal collection descriptor is empty" ),
      DiagnosticSeverity::Error } } };
  }

  // Guard against a duplicate id (double project read, stale extension),
  // mirroring restoreCollection's id-conflict handling.
  if ( m_impl->findTemporalCollection( id ) != m_impl->temporalCollections.end() )
  {
    return TemporalCollectionCreateResult{ {}, false, { Diagnostic{
      QStringLiteral( "temporal_collection.duplicate_id" ),
      QStringLiteral( "A temporal collection with this id is already registered" ),
      DiagnosticSeverity::Error } } };
  }

  Impl::TemporalCollectionRecord_ record;
  record.id = id;
  record.displayName = request.displayName;
  record.descriptor = request.descriptor;
  record.revision = revision > 0 ? revision : 1;
  m_impl->temporalCollections.push_back( std::move( record ) );
  m_impl->publishSnapshot();
  emit temporalCollectionAdded( id );
  return TemporalCollectionCreateResult{ id, false, {} };
}

std::optional<TemporalCollectionRecord> DataManager::temporalCollection( CollectionId id ) const
{
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return std::nullopt;
  const auto it = std::find_if(
    snap->temporalCollections.begin(), snap->temporalCollections.end(),
    [&]( const Impl::TemporalCollectionRecord_ &c ) { return c.id == id; } );
  if ( it == snap->temporalCollections.end() )
    return std::nullopt;
  TemporalCollectionRecord snapshot;
  snapshot.id = it->id;
  snapshot.displayName = it->displayName;
  snapshot.descriptor = it->descriptor;
  snapshot.revision = it->revision;
  snapshot.createdAtUtc = it->createdAtUtc;
  snapshot.updatedAtUtc = it->updatedAtUtc;
  return snapshot;
}

QVector<TemporalCollectionRecord> DataManager::temporalCollections() const
{
  const auto snap = m_impl->getSnapshot();
  if ( !snap )
    return {};
  QVector<TemporalCollectionRecord> snapshots;
  snapshots.reserve( snap->temporalCollections.size() );
  for ( const Impl::TemporalCollectionRecord_ &c : snap->temporalCollections )
  {
    TemporalCollectionRecord snapshot;
    snapshot.id = c.id;
    snapshot.displayName = c.displayName;
    snapshot.descriptor = c.descriptor;
    snapshot.revision = c.revision;
    snapshot.createdAtUtc = c.createdAtUtc;
    snapshot.updatedAtUtc = c.updatedAtUtc;
    snapshots.append( snapshot );
  }
  return snapshots;
}

Result<TemporalCollectionRecord>
DataManager::updateTemporalCollection( CollectionId id, const TemporalCollectionCreateRequest &request )
{
  if ( QThread::currentThread() != thread() )
    return Result<TemporalCollectionRecord>::failure( wrongThreadDiagnostic() );

  const auto it = m_impl->findTemporalCollection( id );
  if ( it == m_impl->temporalCollections.end() )
  {
    return Result<TemporalCollectionRecord>::failure(
      Diagnostic{ QStringLiteral( "temporal_collection.unknown" ),
                  QStringLiteral( "The temporal collection is not registered" ),
                  DiagnosticSeverity::Error } );
  }
  if ( request.descriptor.trimmed().isEmpty() )
  {
    return Result<TemporalCollectionRecord>::failure(
      Diagnostic{ QStringLiteral( "temporal_collection.empty_descriptor" ),
                  QStringLiteral( "The temporal collection descriptor is empty" ),
                  DiagnosticSeverity::Error } );
  }

  it->displayName = request.displayName;
  it->descriptor = request.descriptor;
  it->revision += 1;
  it->updatedAtUtc = QDateTime::currentDateTimeUtc();
  m_impl->publishSnapshot();

  TemporalCollectionRecord snapshot;
  snapshot.id = it->id;
  snapshot.displayName = it->displayName;
  snapshot.descriptor = it->descriptor;
  snapshot.revision = it->revision;
  snapshot.createdAtUtc = it->createdAtUtc;
  snapshot.updatedAtUtc = it->updatedAtUtc;

  emit temporalCollectionChanged( id );
  return Result<TemporalCollectionRecord>::success( snapshot );
}

Result<void> DataManager::removeTemporalCollection( CollectionId id )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  const auto it = m_impl->findTemporalCollection( id );
  if ( it == m_impl->temporalCollections.end() )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "temporal_collection.unknown" ),
                  QStringLiteral( "The temporal collection is not registered" ),
                  DiagnosticSeverity::Error } );
  }
  m_impl->temporalCollections.erase( it );
  m_impl->publishSnapshot();
  emit temporalCollectionRemoved( id );
  return Result<void>::success( {} );
}

Result<void> DataManager::addChildToCollection( CollectionId collectionId,
                                                AssetId childAssetId )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  const auto collectionIt = m_impl->findCollection( collectionId );
  if ( collectionIt == m_impl->collections.end() )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "collection.unknown" ),
                  QStringLiteral( "The collection is not registered" ),
                  DiagnosticSeverity::Error } );
  }

  Impl::AssetRecord *assetIt = m_impl->records.findMutable( childAssetId );
  if ( !assetIt )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "collection.child_unknown" ),
                  QStringLiteral( "The child asset is not registered" ),
                  DiagnosticSeverity::Error } );
  }

  // A child has at most one parent collection (flat one-level pointer).
  // Reparenting would silently steal the child from its current collection and
  // leave a dangling entry there, so refuse instead.
  if ( assetIt->snapshot.parentCollectionId().has_value() &&
       assetIt->snapshot.parentCollectionId() != collectionId )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "collection.child_already_owned" ),
                  QStringLiteral( "The child asset already belongs to another collection" ),
                  DiagnosticSeverity::Error } );
  }

  // Duplicate child (#703): the serializer read-back re-adds persisted <child>
  // entries verbatim, so a duplicated persisted entry would append twice.
  // Re-adding a child already in THIS collection is a successful no-op.
  if ( collectionIt->childAssetIds.contains( childAssetId ) )
    return Result<void>::success();

  collectionIt->childAssetIds.append( childAssetId );
  assetIt->snapshot.m_parentCollectionId = collectionId;
  m_impl->publishSnapshot();
  return Result<void>::success();
}

Result<void> DataManager::unloadCollection( CollectionId id, bool cascade )
{
  if ( QThread::currentThread() != thread() )
    return Result<void>::failure( wrongThreadDiagnostic() );

  const auto collectionIt = m_impl->findCollection( id );
  if ( collectionIt == m_impl->collections.end() )
  {
    return Result<void>::failure(
      Diagnostic{ QStringLiteral( "collection.unknown" ),
                  QStringLiteral( "The collection is not registered" ),
                  DiagnosticSeverity::Error } );
  }

  if ( cascade )
  {
    // Refuse while any child holds an active lease, mirroring the asset
    // lease-safety rule. Reaped/already-removed children are skipped.
    for ( const AssetId &childId : collectionIt->childAssetIds )
    {
      if ( !m_impl->records.find( childId ) )
        continue;
      if ( !m_impl->leaseImpacts( childId ).isEmpty() )
      {
        return Result<void>::failure( leasedRefusalDiagnostics(
          QStringLiteral( "collection" ), m_impl->leaseImpacts( childId ) ) );
      }
    }

    // Refuse while any child is a strong-dependency INPUT consumed by a
    // dependent that lives OUTSIDE this collection. Cascading would erase the
    // child and prune the edge, silently orphaning the external dependent
    // (e.g. a Virtual Raster) - registered but broken. A dependent that is
    // itself a child of this collection is removed by the cascade below, so it
    // is internal and safe. (The inverse - a child that IS a dependent with
    // edges to external inputs - is also safe: pruning the edge is harmless.)
    const QVector<AssetId> children = collectionIt->childAssetIds;
    const auto isExternal = [&]( const AssetId &candidate ) {
      return !children.contains( candidate );
    };
    // Aggregate every external dependent across all children so a multi-child
    // refusal reports them all at once (mirrors unload.has_dependents), rather
    // than forcing a fix-and-retry cycle per dependent.
    QVector<Diagnostic> externalDependentDiagnostics;
    for ( const AssetId &childId : children )
    {
      if ( !m_impl->records.find( childId ) )
        continue;
      const QVector<AssetId> dependents = strongDependentsOf( childId );
      for ( const AssetId &dependent : dependents )
      {
        if ( isExternal( dependent ) )
        {
          externalDependentDiagnostics.append(
            Diagnostic{ QStringLiteral( "collection.has_external_dependents" ),
                        QStringLiteral( "The collection cannot be cascade-"
                                        "unloaded: child %1 is a strong "
                                        "dependency of %2 which lives outside "
                                        "the collection; unload the dependent "
                                        "first" )
                          .arg( childId.toString(), dependent.toString() ),
                        DiagnosticSeverity::Error } );
        }
      }
    }
    if ( !externalDependentDiagnostics.isEmpty() )
      return Result<void>::failure( externalDependentDiagnostics );

    // Cascade: unload each existing child first, then the collection node.
    // Emit before locating: a connected slot may re-enter the manager and
    // mutate the records (mirroring the DATAPY-7 revalidation in unload()).
    for ( const AssetId &childId : children )
    {
      emit assetAboutToUnload( childId );
      const Impl::AssetRecord *childIt = m_impl->records.find( childId );
      if ( !childIt )
        continue;
      // A slot may have acquired a lease during the emit; revoking the fresh
      // list prevents a dangling LeaseRecord on the erased asset.
      for ( const LeaseImpact &impact : m_impl->leaseImpacts( childId ) )
        revokeLease( impact.lease );
      unwatchAssetSource( childIt->snapshot.source().canonicalSource );
      m_impl->records.erase( childId );
      pruneChildFromCollections( childId );
      pruneDependencyEdgesOf( childId );
      m_impl->publishSnapshot();
      emit assetRemoved( childId );
    }
  }
  else
  {
    // Non-cascade: children become standalone (clear their parent pointer).
    for ( const AssetId &childId : collectionIt->childAssetIds )
    {
      if ( Impl::AssetRecord *childIt = m_impl->records.findMutable( childId ) )
        childIt->snapshot.m_parentCollectionId = std::nullopt;
    }
  }

  const auto freshCollectionIt = m_impl->findCollection( id );
  if ( freshCollectionIt != m_impl->collections.end() )
  {
    m_impl->collections.erase( freshCollectionIt );
  }
  m_impl->publishSnapshot();
  emit collectionRemoved( id );
  return Result<void>::success();
}

} // namespace sicnu::data
