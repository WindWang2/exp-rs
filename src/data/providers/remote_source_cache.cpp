// remote_source_cache.cpp — see remote_source_cache.h for the contract.
#include "remote_source_cache.h"
#include "data/offline_mode.h"
#include "geospatial/remote/safe_remote_open.h"
#include "geospatial/util/resource_uri.h"

#include <QDateTime>
#include <QDir>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <map>
#include <thread>
#include <vector>

#include "cpl_port.h"
#include "gdal_priv.h"

namespace sicnu::data
{
namespace
{
/// Sets a GDAL config option only when the user has not set it themselves.
void setDefaultConfig( const char *key, const char *value )
{
    if ( !CPLGetConfigOption( key, nullptr ) )
        CPLSetConfigOption( key, value );
}

/// True when @p source identifies a network open. Container VSI handlers
/// (/vsizip/, /vsitar/, /vsigzip/, /vsirangecache/) are unwrapped first: GDAL
/// resolves their inner path with the same VSI rules, so
/// `/vsizip//vsicurl/https://…` is a network source even though its outermost
/// prefix is local. offline::isRemoteTarget only classifies that outermost
/// prefix, so the pool's offline/egress gates must not use it alone — an
/// unwrapped remote spelling would otherwise be handed to GDALOpenEx raw.
bool isRemoteOpenTarget( const QString &source )
{
    static const char *const kWrapperVsi[] = {
        "/vsizip/", "/vsitar/", "/vsigzip/", "/vsirangecache/",
    };
    QString current = source;
    // Bounded unwrap: nested containers are legal, a cyclic spelling is not.
    for ( int depth = 0; depth < 8; ++depth )
    {
        if ( offline::isRemoteTarget( current ) )
            return true;
        bool unwrapped = false;
        for ( const char *prefix : kWrapperVsi )
        {
            if ( current.startsWith( QLatin1String( prefix ), Qt::CaseInsensitive ) )
            {
                current = current.mid( static_cast<int>( std::strlen( prefix ) ) );
                unwrapped = true;
                break;
            }
        }
        if ( !unwrapped )
            return false;
    }
    return false;
}
} // namespace

void configureRemoteCachingDefaults()
{
    static const bool applied = [] {
        // /vsicurl/ block cache: the process-wide cache GDAL keeps for remote
        // range reads. Bounded; default 128 MiB when untuned.
        setDefaultConfig( "CPL_VSIL_CURL_CACHE_SIZE", "134217728" );
        // Per-handle in-memory block cache for VSI reads.
        setDefaultConfig( "VSI_CACHE", "TRUE" );
        setDefaultConfig( "VSI_CACHE_SIZE", "10485760" );
        // Retry policy for transient remote failures (bounded, with backoff).
        setDefaultConfig( "GDAL_HTTP_MAX_RETRY", "3" );
        setDefaultConfig( "GDAL_HTTP_RETRY_DELAY", "1" );
        setDefaultConfig( "GDAL_HTTP_CONNECT_TIMEOUT", "10" );
        setDefaultConfig( "GDAL_HTTP_TIMEOUT", "30" );
        return true;
    }();
    Q_UNUSED( applied );
}

// ---------------------------------------------------------------------------
// RemoteDatasetPool
// ---------------------------------------------------------------------------

struct RemoteDatasetPool::Impl
{
    /// Reads the per-URL bound once, before the Impl is published to any
    /// other thread, so no reader can observe a half-configured pool.
    static size_t configuredHandlesPerUrl()
    {
        const char *env = std::getenv( "SICNU_REMOTE_POOL_HANDLES" );
        if ( !env )
            return 2;
        const long parsed = std::strtol( env, nullptr, 10 );
        return static_cast<size_t>( std::clamp<long>( parsed, 1, 8 ) );
    }

    const size_t handlesPerUrl = configuredHandlesPerUrl();
    std::mutex mutex;
    std::condition_variable cv;
    std::map<QString, std::vector<std::shared_ptr<PooledRemoteHandle>>> handles;
    /// Per-URL GDALOpen calls in flight (reserved before releasing the pool
    /// mutex for network I/O, so the per-URL bound can never be overshot).
    std::map<QString, size_t> opening;
};

RemoteDatasetPool &RemoteDatasetPool::instance()
{
    static RemoteDatasetPool pool;
    return pool;
}

RemoteDatasetPool::Impl &RemoteDatasetPool::impl()
{
    // Function-local static: initialized exactly once, thread-safely; every
    // later call synchronizes-with the completed construction. This replaces
    // the racy `if ( !m_impl ) m_impl = new Impl;` pattern (#1047): no double
    // allocation, no leak, no divergent mutex domains.
    static Impl pool;
    return pool;
}

RemoteDatasetLease::RemoteDatasetLease( std::shared_ptr<PooledRemoteHandle> handle,
                                        std::unique_lock<std::mutex> &&lock )
    : m_handle( std::move( handle ) ), m_lock( std::move( lock ) )
{
}

RemoteDatasetLease::~RemoteDatasetLease() = default;

RemoteDatasetLease::RemoteDatasetLease( RemoteDatasetLease &&other ) noexcept
    : m_handle( std::move( other.m_handle ) ),
      m_lock( std::move( other.m_lock ) )
{
}

RemoteDatasetLease &RemoteDatasetLease::operator=( RemoteDatasetLease &&other ) noexcept
{
    if ( this != &other )
    {
        if ( m_lock )
            m_lock->unlock();
        m_lock.reset();
        m_handle = std::move( other.m_handle );
        m_lock = std::move( other.m_lock );
    }
    return *this;
}

RemoteDatasetLease RemoteDatasetPool::acquire( const QString &url, unsigned int oflag )
{
    // Offline gate (goal D7): refuse before GDALOpenEx can touch the network.
    // The caller sees the same empty lease as a failed open; the typed
    // refusal surfaces from the resolve layer's diagnostic.
    if ( offline::enabled() && isRemoteOpenTarget( url ) )
        return RemoteDatasetLease{};

    // Egress gate (#1803 RIO-6 / #1765): a REMOTE url may only reach the
    // network through the guarded range-cache transport — scheme, private
    // network and cache-installation are judged fail-closed by the single
    // safe-open authority. Local paths keep the direct open. Composite
    // container spellings are remote too (see isRemoteOpenTarget): the gate
    // refuses them instead of handing an unguarded inner URL to GDAL.
    QString openPath = url;
    if ( isRemoteOpenTarget( url ) )
    {
        const auto safe = sicnu::geo::remote::safeRemoteRasterPath( url.toStdString() );
        if ( !safe.ok() )
            return RemoteDatasetLease{}; // typed refusal: safe.code()/message
        openPath = QString::fromStdString( safe.path );
    }

    configureRemoteCachingDefaults();

    Impl &pool = impl();
    std::unique_lock<std::mutex> lock( pool.mutex );
    while ( true )
    {
        std::vector<std::shared_ptr<PooledRemoteHandle>> &bucket = pool.handles[url];
        for ( auto &handle : bucket )
        {
            std::unique_lock<std::mutex> handleLock( handle->mutex, std::try_to_lock );
            if ( handleLock.owns_lock() )
                return RemoteDatasetLease( handle, std::move( handleLock ) );
        }
        const size_t inFlight = pool.opening[url];
        if ( bucket.size() + inFlight < pool.handlesPerUrl )
        {
            // Reserve a slot, then open OUTSIDE the pool mutex: GDALOpen on
            // /vsicurl/ does network I/O (bounded by the configured connect/
            // transfer timeouts), so never hold the global lock across it.
            pool.opening[url] = inFlight + 1;
            // Roll back the reservation if anything before the successful
            // publish throws. Allocation failure otherwise permanently lowers
            // the per-URL bound and wedges clear()'s in-flight drain.
            struct OpeningRollback
            {
                Impl &pool;
                std::unique_lock<std::mutex> &lock;
                QString url;
                bool active = true;
                ~OpeningRollback()
                {
                    if ( !active )
                        return;
                    if ( !lock.owns_lock() )
                        lock.lock();
                    auto it = pool.opening.find( url );
                    if ( it != pool.opening.end() && --it->second == 0 )
                        pool.opening.erase( it );
                    auto hit = pool.handles.find( url );
                    if ( hit != pool.handles.end() && hit->second.empty() )
                        pool.handles.erase( hit );
                }
            } rollback{ pool, lock, url };
            auto handle = std::make_shared<PooledRemoteHandle>();
            handle->url = url;
            const QByteArray utf8 = openPath.toUtf8();
            lock.unlock();
            GDALDatasetH dataset = nullptr;
            dataset = GDALOpenEx( utf8.constData(), oflag, nullptr,
                                  nullptr, nullptr );
            m_openCount.fetch_add( 1, std::memory_order_relaxed );
            lock.lock();
            pool.opening[url] -= 1;
            // The reservation has been released; later cleanup is owned by
            // the normal failure/push paths, not by the rollback guard.
            rollback.active = false;
            if ( !dataset )
            {
                // #1097: operator[] left empty map nodes for every failed URL;
                // drop idle buckets so STAC churn cannot grow unbounded.
                if ( pool.opening[url] == 0 )
                    pool.opening.erase( url );
                if ( pool.handles[url].empty() )
                    pool.handles.erase( url );
                return RemoteDatasetLease{};
            }
            handle->dataset = dataset;
            try
            {
                pool.handles[url].push_back( handle );
            }
            catch ( ... )
            {
                // Nothing references the open dataset once the shared_ptr
                // goes out of scope here, so close it before rethrowing.
                GDALClose( dataset );
                throw;
            }
            // #1097: bound distinct URL keys; evict idle (no in-flight, all
            // handles unlocked) entries when the map grows too large.
            constexpr size_t kMaxUrlEntries = 512;
            while ( pool.handles.size() > kMaxUrlEntries )
            {
                bool evicted = false;
                for ( auto it = pool.handles.begin(); it != pool.handles.end(); )
                {
                    if ( it->first == url )
                    {
                        ++it;
                        continue;
                    }
                    const auto openIt = pool.opening.find( it->first );
                    const size_t inflight = openIt == pool.opening.end() ? 0 : openIt->second;
                    if ( inflight != 0 )
                    {
                        ++it;
                        continue;
                    }
                    // Two-phase eviction: acquire EVERY handle lock first and
                    // close nothing until all are held. The old single pass
                    // closed the lockable handles before discovering a busy
                    // one and then kept the bucket — leaving a
                    // `dataset == nullptr` handle that acquire() later handed
                    // out as a truthy lease with get() == nullptr, poisoning
                    // that URL forever.
                    std::vector<std::unique_lock<std::mutex>> handleLocks;
                    handleLocks.reserve( it->second.size() );
                    bool busy = false;
                    for ( auto &h : it->second )
                    {
                        std::unique_lock<std::mutex> hl( h->mutex, std::try_to_lock );
                        if ( !hl.owns_lock() )
                        {
                            busy = true;
                            break;
                        }
                        handleLocks.push_back( std::move( hl ) );
                    }
                    if ( busy )
                    {
                        // handleLocks releases the locks it did take; no
                        // dataset was closed, so the bucket stays usable.
                        ++it;
                        continue;
                    }
                    for ( auto &h : it->second )
                    {
                        if ( h->dataset )
                        {
                            GDALClose( h->dataset );
                            h->dataset = nullptr;
                        }
                    }
                    // Release the handle locks before erasing: the bucket is
                    // the last owner (a lease would have held its mutex), and
                    // destroying a locked mutex is undefined behavior. The
                    // pool mutex still excludes every acquirer meanwhile.
                    handleLocks.clear();
                    pool.opening.erase( it->first );
                    it = pool.handles.erase( it );
                    evicted = true;
                    break;
                }
                if ( !evicted )
                    break;
            }
            std::unique_lock<std::mutex> handleLock( handle->mutex );
            return RemoteDatasetLease( handle, std::move( handleLock ) );
        }
        // All handles busy and the bound reached: wait for a return. Leases
        // do not know the pool, so wake on a short poll — checkout cost is
        // dominated by remote I/O anyway.
        pool.cv.wait_for( lock, std::chrono::milliseconds( 20 ) );
    }
}

void RemoteDatasetPool::clear()
{
    Impl &pool = impl();
    std::unique_lock<std::mutex> lock( pool.mutex );
    // Wait until no open is in flight and all leases have returned (every
    // handle must be lockable), then close. Retry loop keeps it simple and
    // bounded by lease lifetimes / the configured GDAL timeouts.
    auto noOpenInFlight = []( const std::map<QString, size_t> &opening ) {
        // Entries can stay in the map with a zero count (acquire reserves via
        // operator[]), so emptiness is not a valid in-flight predicate.
        return std::all_of( opening.begin(), opening.end(),
                            []( const auto &slot ) { return slot.second == 0; } );
    };
    bool allFree = false;
    while ( !allFree )
    {
        allFree = noOpenInFlight( pool.opening );
        if ( allFree )
        {
            for ( const auto &[url, bucket] : pool.handles )
            {
                Q_UNUSED( url );
                for ( const auto &handle : bucket )
                {
                    std::unique_lock<std::mutex> handleLock( handle->mutex,
                                                             std::try_to_lock );
                    if ( !handleLock.owns_lock() )
                    {
                        allFree = false;
                        break;
                    }
                }
                if ( !allFree )
                    break;
            }
        }
        if ( !allFree )
        {
            lock.unlock();
            std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
            lock.lock();
        }
    }
    // Mutex held: acquire cannot hand out or add handles while we close, so
    // no handle cached at entry survives this sweep.
    for ( const auto &[url, bucket] : pool.handles )
    {
        Q_UNUSED( url );
        for ( const auto &handle : bucket )
            if ( handle->dataset )
                GDALClose( handle->dataset );
    }
    pool.handles.clear();
    pool.cv.notify_all();
}

// ---------------------------------------------------------------------------
// RemoteSourceCache
// ---------------------------------------------------------------------------

namespace
{
/// R15-B (B15): the resource identity of a remote URL for validator
/// bookkeeping — the URL minus its signing material. A presigned URL
/// (S3 SigV4, GCS signed, Azure SAS, token query) names the SAME object under
/// every re-signing; keying on the raw URL (a) persisted the signature /
/// credential / session token in the artifact store and (b) started a fresh,
/// never-validated record per rotation, so isStale() could never fire for
/// signed sources. Userinfo is dropped for the same reason. Non-signing
/// query parameters are kept: they can select different content.
/// A URL with nothing to strip is returned verbatim (no key churn).
QString resourceIdentity( const QString &url )
{
    QUrl parsed( url, QUrl::StrictMode );
    if ( !parsed.isValid() || parsed.scheme().isEmpty() || parsed.host().isEmpty() )
        return url;
    bool changed = false;
    if ( !parsed.userInfo().isEmpty() )
    {
        parsed.setUserInfo( QString() );
        changed = true;
    }
    if ( parsed.hasQuery() )
    {
        const QUrlQuery query( parsed );
        const auto items = query.queryItems( QUrl::FullyEncoded );
        // X-EN-06-F12: keys arrive percent-encoded under FullyEncoded — a
        // presigner emitting "%74oken" or "X-Amz%2DSignature" would sail
        // past the matcher. Decode before comparing.
        const auto decodedKey = []( const QString &encoded ) -> QString
        {
            return QUrl::fromPercentEncoding( encoded.toUtf8() );
        };
        bool signedUrl = false;
        for ( const auto &item : items )
            signedUrl = signedUrl || sicnu::geo::isCredentialQueryKey( decodedKey( item.first ).toStdString() );
        // Companions of a signature that rotate with it (expiry/date/scope);
        // stripped only when the URL is actually signed.
        static const QSet<QString> kSigningCompanions = {
            QStringLiteral( "expires" ), QStringLiteral( "se" ), QStringLiteral( "st" ),
            QStringLiteral( "sp" ), QStringLiteral( "sv" ), QStringLiteral( "spr" ),
            QStringLiteral( "sr" ), QStringLiteral( "ss" ), QStringLiteral( "srt" ),
            QStringLiteral( "skoid" ), QStringLiteral( "sktid" ), QStringLiteral( "skt" ),
            QStringLiteral( "ske" ), QStringLiteral( "sks" ), QStringLiteral( "skv" ),
        };
        QUrlQuery kept;
        for ( const auto &item : items )
        {
            const QString lower = decodedKey( item.first ).toLower();
            const bool drop = sicnu::geo::isCredentialQueryKey( decodedKey( item.first ).toStdString() ) ||
                              ( signedUrl && ( lower.startsWith( QLatin1String( "x-amz-" ) ) ||
                                               lower.startsWith( QLatin1String( "x-goog-" ) ) ||
                                               kSigningCompanions.contains( lower ) ) );
            if ( drop )
                changed = true;
            else
                kept.addQueryItem( item.first, item.second );
        }
        if ( changed )
        {
            if ( kept.isEmpty() )
                parsed.setQuery( QString() );
            else
                parsed.setQuery( kept.query( QUrl::FullyEncoded ), QUrl::StrictMode );
        }
    }
    return changed ? parsed.toString( QUrl::FullyEncoded ) : url;
}

QString validatorKey( const QString &url )
{
    // One logical record per resource; the digest-free logical key keeps
    // versions monotonic when a source's token legitimately changes.
    return QStringLiteral( "remote-source/%1" ).arg( resourceIdentity( url ) );
}
} // namespace

bool RemoteSourceCache::recordKnownGood( const QString &url, const QString &tokenArg )
{
    if ( url.isEmpty() )
        return false;
    // X-EN-06-F12: the token is persisted verbatim — when a caller derives it
    // from the (possibly presigned) URL, signing material would land in the
    // artifact store. Sanitize up front so the churn comparison and the
    // persisted value share one canonical form.
    const QString token = tokenArg.contains( QStringLiteral( "://" ) )
        ? resourceIdentity( tokenArg )
        : tokenArg;
    const QString key = validatorKey( url );
    if ( const auto existing = m_store.latestByLogicalKey( key ) )
    {
        // Same token: do not fabricate version churn for repeated validations.
        const QString recorded =
            existing->metadata.value( QStringLiteral( "validatorToken" ) ).toString();
        if ( recorded == token )
            return m_store.touch( existing->artifactId );
    }
    ArtifactRegistration reg;
    reg.logicalKey = key;
    // Payload bookkeeping rows need no real payload; point them at the URL.
    reg.requireExistingPayload = false;
    // R15-B (B15): never persist the signing material of a presigned URL.
    reg.storagePath = resourceIdentity( url );
    reg.kind = QStringLiteral( "remote_source" );
    reg.metadata = QJsonObject{
        { QStringLiteral( "validatorToken" ), token },
        { QStringLiteral( "recordedAt" ),
          QDateTime::currentDateTimeUtc().toString( Qt::ISODate ) },
    };
    return m_store.registerArtifact( reg ).isOk();
}

QString RemoteSourceCache::recordedToken( const QString &url ) const
{
    const auto record = m_store.latestByLogicalKey( validatorKey( url ) );
    if ( !record )
        return QString();
    return record->metadata.value( QStringLiteral( "validatorToken" ) ).toString();
}

bool RemoteSourceCache::isStale( const QString &url )
{
    if ( !m_validator )
        return false; // conservative: no validator ⇒ never falsely stale
    const QString recorded = recordedToken( url );
    if ( recorded.isEmpty() )
        return false; // never validated: give the source the benefit of the doubt
    const QString current = m_validator->currentValidatorToken( url );
    if ( current.isEmpty() )
        return false; // offline / unknown: assume unchanged (offline fallback)
    return current != recorded;
}

void RemoteSourceCache::forget( const QString &url )
{
    const auto record = m_store.latestByLogicalKey( validatorKey( url ) );
    if ( record )
        m_store.forget( record->artifactId );
}

} // namespace sicnu::data
