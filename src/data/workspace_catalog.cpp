// workspace_catalog.cpp — see workspace_catalog.h for the contract.
#include <QReadWriteLock>
#include "workspace_catalog.h"
#include "governance/secret_locator_store.h"

#include "runtime/observability/fault_point.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>

#include <sqlite3.h>

#include <algorithm>
#include <mutex>

namespace sicnu::data
{
namespace
{
#define SICNU_CATALOG_SCHEMA_VERSION "1"
#define SICNU_CATALOG_ASSET_COLS \
    "asset_id, source_key, canonical_source, kind, state, persistence," \
    " display_name, parent_collection_id, acquisition_ms, revision, metadata_json"

Diagnostic catalogDiag( QString code, QString message,
                        DiagnosticSeverity severity = DiagnosticSeverity::Error )
{
    return Diagnostic{ std::move( code ), std::move( message ), severity };
}

class Stmt
{
  public:
    Stmt( sqlite3 *db, const char *sql )
        : m_db( db )
    {
        if ( sqlite3_prepare_v2( db, sql, -1, &m_stmt, nullptr ) != SQLITE_OK )
            m_stmt = nullptr;
    }
    Stmt( sqlite3 *db, const QString &sql )
        : Stmt( db, sql.toUtf8().constData() ) {}
    ~Stmt() { if ( m_stmt ) sqlite3_finalize( m_stmt ); }
    explicit operator bool() const { return m_stmt != nullptr; }
    sqlite3_stmt *get() const { return m_stmt; }
    bool step() const { return ( m_lastRc = sqlite3_step( m_stmt ) ) == SQLITE_DONE; }
    bool stepRow() const { return ( m_lastRc = sqlite3_step( m_stmt ) ) == SQLITE_ROW; }
    /// True when the last step()/stepRow() ended in an ERROR (not DONE/ROW):
    /// a mid-scan CORRUPT/IOERR otherwise folds into "no more rows" and
    /// readers answer from a silently partial result (#1448/#1457 — same
    /// contract as DatasetStore::StoreStmt).
    bool stepFailed() const
    {
        return m_lastRc != SQLITE_ROW && m_lastRc != SQLITE_DONE && m_lastRc != SQLITE_OK;
    }
    QString error() const { return QString::fromUtf8( sqlite3_errmsg( m_db ) ); }
    void reset() { sqlite3_reset( m_stmt ); sqlite3_clear_bindings( m_stmt ); }
    void bind( int idx, const QString &v ) const
    {
        sqlite3_bind_text( m_stmt, idx, v.toUtf8().constData(), -1, SQLITE_TRANSIENT );
    }
    void bind( int idx, qint64 v ) const { sqlite3_bind_int64( m_stmt, idx, v ); }
    void bindEmptyNull( int idx ) const { sqlite3_bind_null( m_stmt, idx ); }
    QString text( int col ) const
    {
        const unsigned char *p = sqlite3_column_text( m_stmt, col );
        return p ? QString::fromUtf8( reinterpret_cast<const char *>( p ) ) : QString();
    }
    qint64 i64( int col ) const { return sqlite3_column_int64( m_stmt, col ); }

  private:
    sqlite3 *m_db = nullptr;
    sqlite3_stmt *m_stmt = nullptr;
    mutable int m_lastRc = SQLITE_OK;
};
} // namespace

struct WorkspaceCatalog::Impl
{
    sqlite3 *db = nullptr;

    mutable std::mutex mutex;
    QString schemaVersion;

    bool exec( const char *sql ) const
    {
        char *err = nullptr;
        if ( sqlite3_exec( db, sql, nullptr, nullptr, &err ) != SQLITE_OK )
        {
            sqlite3_free( err );
            return false;
        }
        return true;
    }

    bool createSchema()
    {
        const char *schema =
            "PRAGMA journal_mode=WAL;"
            "PRAGMA synchronous=NORMAL;"
            // Same writer-contention budget as the other stores (issue #752
            // precedent): a concurrent reader/writer waits 5s instead of
            // failing the write with SQLITE_BUSY immediately.
            "PRAGMA busy_timeout=5000;"
            "BEGIN;"
            "CREATE TABLE IF NOT EXISTS catalog_meta("
            "  key TEXT PRIMARY KEY, value TEXT NOT NULL);"
            "CREATE TABLE IF NOT EXISTS assets("
            "  asset_id TEXT PRIMARY KEY,"
            "  source_key TEXT NOT NULL DEFAULT '',"
            "  canonical_source TEXT NOT NULL DEFAULT '',"
            "  kind TEXT NOT NULL DEFAULT '',"
            "  state TEXT NOT NULL DEFAULT '',"
            "  persistence TEXT NOT NULL DEFAULT '',"
            "  display_name TEXT NOT NULL DEFAULT '',"
            "  parent_collection_id TEXT NOT NULL DEFAULT '',"
            "  acquisition_ms INTEGER NOT NULL DEFAULT 0,"
            "  revision INTEGER NOT NULL DEFAULT 1,"
            "  metadata_json TEXT NOT NULL DEFAULT '',"
            "  updated_ms INTEGER NOT NULL DEFAULT 0);"
            "CREATE INDEX IF NOT EXISTS idx_assets_kind_state ON assets(kind, state);"
            "CREATE INDEX IF NOT EXISTS idx_assets_collection ON assets(parent_collection_id);"
            "CREATE INDEX IF NOT EXISTS idx_assets_name ON assets(display_name);"
            // The default listing is ORDER BY updated_ms DESC, asset_id; without
            // this index every page() sorts the whole table (O(N log N) per call),
            // which is what tipped the 100k paging gate over budget on loaded
            // CI runners. createSchema() re-runs on every open (idempotent), so
            // existing catalogs gain the index on next open — no migration needed.
            "CREATE INDEX IF NOT EXISTS idx_assets_updated ON assets(updated_ms DESC, asset_id);"
            "CREATE TABLE IF NOT EXISTS aliases("
            "  path TEXT PRIMARY KEY,"
            "  asset_id TEXT NOT NULL);"
            "CREATE INDEX IF NOT EXISTS idx_aliases_asset ON aliases(asset_id);"
            "CREATE TABLE IF NOT EXISTS tags("
            "  asset_id TEXT NOT NULL,"
            "  tag TEXT NOT NULL,"
            "  PRIMARY KEY(asset_id, tag));"
            "CREATE INDEX IF NOT EXISTS idx_tags_tag ON tags(tag);"
            "COMMIT;";
        if ( !exec( schema ) )
            return false;
        // Risk A4 (same doctrine as ArtifactStore): the version stamp is
        // write-once. INSERT OR REPLACE would rewrite an EXISTING stamp —
        // harmless while "1" is the only version, migration-skipping the
        // day a v2 exists. Stamp only catalogs that have no version row.
        {
            Stmt existing( db,
                           QStringLiteral( "SELECT value FROM catalog_meta WHERE key='schema_version'" ) );
            if ( existing && existing.stepRow() )
            {
                bool numeric = false;
                existing.text( 0 ).toInt( &numeric );
                return numeric; // existing stamp is authoritative only when readable
            }
        }
        // INSERT OR IGNORE: two concurrent first-opens can both observe "no
        // stamp" and both reach this INSERT. The PK loser must NOT fail
        // open() — the winner's stamp is on disk and valid, which is the
        // state this call exists to establish (review R1-F5/R2-F04).
        Stmt stamp( db, QStringLiteral(
            "INSERT OR IGNORE INTO catalog_meta(key,value) VALUES('schema_version','" SICNU_CATALOG_SCHEMA_VERSION "')" ) );
        return stamp && stamp.step();
    }

    CatalogAsset readAsset( const Stmt &s )
    {
        CatalogAsset a;
        a.assetId = s.text( 0 );
        a.sourceKey = s.text( 1 );
        {
            const QString persisted = s.text( 2 );
            const QString resolved = sicnu::data::secretlocator::resolveLocator( persisted );
            // Keep the in-memory pair consistent: when the canonical locator
            // resolves, the sourceKey's redacted suffix resolves with it, so
            // consumers comparing providerKey|canonicalSource never mismatch.
            if ( resolved != persisted && a.sourceKey.endsWith( persisted ) )
            {
                a.sourceKey.chop( persisted.size() );
                a.sourceKey += resolved;
            }
            a.canonicalSource = resolved;
        }
        a.kind = s.text( 3 );
        a.state = s.text( 4 );
        a.persistence = s.text( 5 );
        a.displayName = s.text( 6 );
        a.parentCollectionId = s.text( 7 );
        a.acquisitionMs = s.i64( 8 );
        a.revision = static_cast<quint64>( s.i64( 9 ) );
        a.metadataJson = s.text( 10 );
        // Hydrate aliases and tags (small indexed lookups per asset).
        {
            Stmt al( db, "SELECT path FROM aliases WHERE asset_id=?" );
            al.bind( 1, a.assetId );
            while ( al.stepRow() )
                a.aliases.append( al.text( 0 ) );
            // Partial alias/tag hydration must be visible, not silent
            // (#1448/#1457): identity decisions read these lists.
            if ( al.stepFailed() )
                qWarning( "catalog.alias_scan_failed: asset %s aliases are a SUBSET"
                          " after sqlite error (%s)",
                          qUtf8Printable( a.assetId ), qUtf8Printable( al.error() ) );
            Stmt tg( db, "SELECT tag FROM tags WHERE asset_id=?" );
            tg.bind( 1, a.assetId );
            while ( tg.stepRow() )
                a.tags.append( tg.text( 0 ) );
            if ( tg.stepFailed() )
                qWarning( "catalog.tag_scan_failed: asset %s tags are a SUBSET after"
                          " sqlite error (%s)",
                          qUtf8Printable( a.assetId ), qUtf8Printable( tg.error() ) );
        }
        return a;
    }

};

WorkspaceCatalog::~WorkspaceCatalog()
{
    close();
}

bool WorkspaceCatalog::open( const QString &dbPath, QString *errorOut )
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    close();
    m_impl = new Impl;
    if ( sqlite3_open_v2( dbPath.toUtf8().constData(), &m_impl->db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr ) != SQLITE_OK )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot open catalog %1" ).arg( dbPath );
        close();
        return false;
    }
    // Forward-compat guard like the ArtifactStore.
    {
        Stmt v( m_impl->db, "SELECT value FROM catalog_meta WHERE key='schema_version'" );
        if ( v && v.stepRow() )
        {
            bool numeric = false;
            const int version = v.text( 0 ).toInt( &numeric );
            if ( !numeric )
            {
                if ( errorOut )
                    *errorOut = QStringLiteral( "catalog schema version unreadable" );
                close();
                return false;
            }
            if ( version > 1 )
            {
                if ( errorOut )
                    *errorOut = QStringLiteral( "catalog schema %1 is newer than supported" )
                                    .arg( v.text( 0 ) );
                close();
                return false;
            }
        }
        // A failed schema probe must not fall through to createSchema():
        // the version is UNKNOWN, and writing an older schema into a
        // possibly-newer database corrupts it — fail closed instead
        // (#1448/#1457: an unreadable store is an error, never a blank one).
        if ( v && v.stepFailed() )
        {
            if ( errorOut )
                *errorOut = QStringLiteral( "cannot read catalog schema version (%1)" )
                                .arg( v.error() );
            close();
            return false;
        }
    }
    if ( !m_impl->createSchema() )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot create catalog schema" );
        close();
        return false;
    }
    // Report the catalog's OWN stamp (write-once: an older stamp survives
    // open and is reported honestly, never silently upgraded).
    {
        Stmt v( m_impl->db, "SELECT value FROM catalog_meta WHERE key='schema_version'" );
        if ( v && v.stepRow() )
            m_impl->schemaVersion = v.text( 0 );
    }
    return true;
}

void WorkspaceCatalog::close()
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return;
    {
        std::lock_guard<std::mutex> lock( m_impl->mutex );
        if ( m_impl->db )
            sqlite3_close_v2( m_impl->db );
    }
    delete m_impl;
    m_impl = nullptr;
}

Result<void> WorkspaceCatalog::upsertAsset( const CatalogAsset &asset )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return upsertAssets( { asset } );
}

namespace
{

/// Same persistence-time secret separation as the governance store (#2849):
/// redact credential-bearing locators, file the real bytes in the secure
/// store, keep sourceKey consistent. Fail-closed.
[[nodiscard]] bool sanitizeCatalogAssetSecrets( CatalogAsset &asset, QString *error )
{
    using namespace sicnu::data::secretlocator;
    if ( !locatorHasEmbeddedSecret( asset.canonicalSource ) )
        return true;
    QString storeKey;
    const QString redacted = redactLocator( asset.canonicalSource, &storeKey );
    if ( storeKey.isEmpty() || !storeSecret( storeKey, asset.canonicalSource ) )
    {
        if ( error )
            *error = QStringLiteral( "secure store unavailable — refusing to persist a credential-bearing locator" );
        return false;
    }
    if ( asset.sourceKey.endsWith( asset.canonicalSource ) )
    {
        asset.sourceKey.chop( asset.canonicalSource.size() );
        asset.sourceKey += redacted;
    }
    asset.canonicalSource = redacted;
    return true;
}

} // namespace

Result<void> WorkspaceCatalog::upsertAssets( const QVector<CatalogAsset> &requested )
{
    QVector<CatalogAsset> assets = requested;
    for ( CatalogAsset &asset : assets )
    {
        QString sanitizeError;
        if ( !sanitizeCatalogAssetSecrets( asset, &sanitizeError ) )
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.secret_store" ), sanitizeError ) );
    }

    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.closed" ),
                                                   QStringLiteral( "catalog not open" ) ) );
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    QVector<Diagnostic> collisions;
    if ( SICNU_FAULT_POINT( "workspace_catalog.begin" ) || !m_impl->exec( "BEGIN IMMEDIATE" ) )
        return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.transaction" ),
                                                   QStringLiteral( "cannot begin transaction" ) ) );
    {
        Stmt up( m_impl->db,
            "INSERT INTO assets(asset_id, source_key, canonical_source, kind, state,"
            " persistence, display_name, parent_collection_id, acquisition_ms, revision,"
            " metadata_json, updated_ms) VALUES(?,?,?,?,?,?,?,?,?,?,?,?)"
            " ON CONFLICT(asset_id) DO UPDATE SET"
            "  source_key=excluded.source_key, canonical_source=excluded.canonical_source,"
            "  kind=excluded.kind, state=excluded.state, persistence=excluded.persistence,"
            "  display_name=excluded.display_name,"
            "  parent_collection_id=excluded.parent_collection_id,"
            "  acquisition_ms=excluded.acquisition_ms, revision=excluded.revision,"
            "  metadata_json=excluded.metadata_json, updated_ms=excluded.updated_ms" );
        Stmt delAlias( m_impl->db, "DELETE FROM aliases WHERE asset_id=?" );
        Stmt insAlias( m_impl->db, "INSERT OR REPLACE INTO aliases(path, asset_id) VALUES(?,?)" );
        Stmt owner( m_impl->db, "SELECT asset_id FROM aliases WHERE path=?" );
        Stmt delTag( m_impl->db, "DELETE FROM tags WHERE asset_id=?" );
        Stmt insTag( m_impl->db, "INSERT OR IGNORE INTO tags(asset_id, tag) VALUES(?,?)" );
        if ( !up || !delAlias || !insAlias || !owner || !delTag || !insTag )
        {
            m_impl->exec( "ROLLBACK" );
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.prepare" ),
                                                       QStringLiteral( "statement prepare failed" ) ) );
        }
        auto insertAlias = [ & ]( const QString &path, const QString &assetId ) -> bool
        {
            // Alias ownership is single-writer (symmetry with GovernanceStore
            // #758-2): a collision keeps the existing owner and surfaces a
            // diagnostic instead of a silent INSERT OR REPLACE steal that
            // would make the previous owner unreachable by path. A probe
            // step ERROR fails closed (an alias write failure), never as
            // "unowned".
            owner.reset();
            owner.bind( 1, path );
            const int probeRc = sqlite3_step( owner.get() );
            if ( probeRc == SQLITE_ROW && owner.text( 0 ) != assetId )
            {
                collisions.append( catalogDiag(
                    QStringLiteral( "catalog.alias_collision" ),
                    QStringLiteral( "%1 is already owned by asset %2; ownership was kept for %2" )
                        .arg( path, owner.text( 0 ) ),
                    DiagnosticSeverity::Warning ) );
                return true;  // skip the insert, keep the batch going
            }
            if ( probeRc != SQLITE_ROW && probeRc != SQLITE_DONE )
                return false;
            insAlias.reset();
            insAlias.bind( 1, path );
            insAlias.bind( 2, assetId );
            return insAlias.step();
        };
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        // Two-phase batch: every asset's row, alias release and tags are
        // written BEFORE any new alias claim is probed, so a same-batch path
        // move (A hands /p to B in one call) resolves by the batch's final
        // state instead of by row order.
        for ( const CatalogAsset &asset : assets )
        {
            up.reset();
            up.bind( 1, asset.assetId );
            up.bind( 2, asset.sourceKey );
            up.bind( 3, asset.canonicalSource );
            up.bind( 4, asset.kind );
            up.bind( 5, asset.state );
            up.bind( 6, asset.persistence );
            up.bind( 7, asset.displayName );
            up.bind( 8, asset.parentCollectionId );
            up.bind( 9, asset.acquisitionMs );
            up.bind( 10, static_cast<qint64>( asset.revision ) );
            up.bind( 11, asset.metadataJson );
            up.bind( 12, now );
            if ( !up.step() )
            {
                m_impl->exec( "ROLLBACK" );
                return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.upsert" ),
                                                           QStringLiteral( "asset %1 failed" ).arg( asset.assetId ) ) );
            }
            delAlias.reset();
            delAlias.bind( 1, asset.assetId );
            if ( !delAlias.step() )
            {
                m_impl->exec( "ROLLBACK" );
                return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.upsert" ),
                                                           QStringLiteral( "alias delete failed for asset %1" ).arg( asset.assetId ) ) );
            }
            delTag.reset();
            delTag.bind( 1, asset.assetId );
            if ( !delTag.step() )
            {
                m_impl->exec( "ROLLBACK" );
                return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.upsert" ),
                                                           QStringLiteral( "tag delete failed for asset %1" ).arg( asset.assetId ) ) );
            }
            for ( const QString &tag : asset.tags )
            {
                insTag.reset();
                insTag.bind( 1, asset.assetId );
                insTag.bind( 2, tag );
                if ( !insTag.step() )
                {
                    m_impl->exec( "ROLLBACK" );
                    return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.upsert" ),
                                                               QStringLiteral( "tag insert failed for asset %1" ).arg( asset.assetId ) ) );
                }
            }
        }
        for ( const CatalogAsset &asset : assets )
        {
            if ( !asset.canonicalSource.isEmpty()
                 && !insertAlias( asset.canonicalSource, asset.assetId ) )
            {
                m_impl->exec( "ROLLBACK" );
                return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.upsert" ),
                                                           QStringLiteral( "alias insert failed for asset %1" ).arg( asset.assetId ) ) );
            }
            for ( const QString &alias : asset.aliases )
            {
                if ( alias == asset.canonicalSource || alias.isEmpty() )
                    continue;
                if ( !insertAlias( alias, asset.assetId ) )
                {
                    m_impl->exec( "ROLLBACK" );
                    return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.upsert" ),
                                                               QStringLiteral( "alias insert failed for asset %1" ).arg( asset.assetId ) ) );
                }
            }
        }
    }
    if ( SICNU_FAULT_POINT( "workspace_catalog.commit" ) || !m_impl->exec( "COMMIT" ) )
    {
        // A failed COMMIT can leave the transaction active (e.g. SQLITE_BUSY):
        // roll back so the connection never leaks its write lock.
        m_impl->exec( "ROLLBACK" );
        return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.commit" ),
                                                   QStringLiteral( "commit failed" ) ) );
    }
    return Result<void>::success( collisions );
}

Result<void> WorkspaceCatalog::removeAsset( const QString &assetId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.closed" ),
                                                   QStringLiteral( "catalog not open" ) ) );
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    {
        Stmt a( m_impl->db, "DELETE FROM assets WHERE asset_id=?" );
        Stmt al( m_impl->db, "DELETE FROM aliases WHERE asset_id=?" );
        Stmt t( m_impl->db, "DELETE FROM tags WHERE asset_id=?" );
        if ( !a || !al || !t )
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.prepare" ),
                                                       QStringLiteral( "prepare failed" ) ) );
        if ( !m_impl->exec( "BEGIN IMMEDIATE" ) )
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.transaction" ),
                                                       QStringLiteral( "cannot begin transaction" ) ) );
        a.bind( 1, assetId );
        if ( !a.step() )
        {
            m_impl->exec( "ROLLBACK" );
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.remove" ),
                                                       QStringLiteral( "asset delete failed for %1" ).arg( assetId ) ) );
        }
        const bool removed = sqlite3_changes( m_impl->db ) > 0;
        al.bind( 1, assetId );
        if ( !al.step() )
        {
            m_impl->exec( "ROLLBACK" );
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.remove" ),
                                                       QStringLiteral( "alias delete failed for %1" ).arg( assetId ) ) );
        }
        t.bind( 1, assetId );
        if ( !t.step() )
        {
            m_impl->exec( "ROLLBACK" );
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.remove" ),
                                                       QStringLiteral( "tag delete failed for %1" ).arg( assetId ) ) );
        }
        if ( !m_impl->exec( "COMMIT" ) )
        {
            m_impl->exec( "ROLLBACK" );
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.commit" ),
                                                       QStringLiteral( "commit failed" ) ) );
        }
        if ( !removed )
            return Result<void>::failure( catalogDiag( QStringLiteral( "catalog.unknown" ),
                                                       QStringLiteral( "no asset %1" ).arg( assetId ) ) );
    }
    return Result<void>::success();
}

std::optional<CatalogAsset> WorkspaceCatalog::byId( const QString &assetId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || assetId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT " SICNU_CATALOG_ASSET_COLS " FROM assets WHERE asset_id=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, assetId );
    if ( !s.stepRow() )
    {
        // "Not found" and "store broken" share the nullopt channel here —
        // the difference must at least be visible (#1448/#1457).
        if ( s.stepFailed() )
            qWarning( "catalog.by_id_scan_failed: asset %s lookup ended with sqlite"
                      " error (%s)",
                      qUtf8Printable( assetId ), qUtf8Printable( s.error() ) );
        return std::nullopt;
    }
    return m_impl->readAsset( s );
}

std::optional<CatalogAsset> WorkspaceCatalog::byPath( const QString &path ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl || path.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    // Qualified columns: asset_id exists in BOTH joined tables, so the
    // unqualified SELECT list of SICNU_CATALOG_ASSET_COLS would be ambiguous.
    Stmt s( m_impl->db,
            "SELECT a.asset_id, a.source_key, a.canonical_source, a.kind, a.state,"
            " a.persistence, a.display_name, a.parent_collection_id, a.acquisition_ms,"
            " a.revision, a.metadata_json FROM assets a"
            " JOIN aliases al ON al.asset_id=a.asset_id WHERE al.path=?" );
    if ( !s )
        return std::nullopt;
    s.bind( 1, path );
    if ( !s.stepRow() )
    {
        if ( s.stepFailed() )
            qWarning( "catalog.by_path_scan_failed: path %s lookup ended with sqlite"
                      " error (%s)",
                      qUtf8Printable( path ), qUtf8Printable( s.error() ) );
        return std::nullopt;
    }
    return m_impl->readAsset( s );
}

CatalogPage WorkspaceCatalog::page( const CatalogQuery &query, qint64 offset, qint64 limit ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    CatalogPage out;
    if ( !m_impl )
        return out;
    std::lock_guard<std::mutex> lock( m_impl->mutex );

    QString where = " WHERE 1=1";
    if ( !query.kind.isEmpty() )
        where += " AND kind=?";
    if ( !query.state.isEmpty() )
        where += " AND state=?";
    if ( !query.parentCollectionId.isEmpty() )
        where += " AND parent_collection_id=?";
    if ( !query.textPrefix.isEmpty() )
        where += " AND (display_name LIKE ? ESCAPE '\\' OR asset_id IN (SELECT asset_id FROM aliases WHERE path LIKE ? ESCAPE '\\'))";

    // Build bound LIKE prefixes safely (escape % and _).
    const QString prefix = query.textPrefix.isEmpty()
                               ? QString()
                               : QString( query.textPrefix )
                                     .replace( QLatin1Char( '\\' ), QLatin1String( "\\\\" ) )
                                     .replace( QLatin1Char( '%' ), QLatin1String( "\\%" ) )
                                     .replace( QLatin1Char( '_' ), QLatin1String( "\\_" ) ) + "%";

    const qint64 clampedLimit = std::clamp<qint64>( limit, 1, kMaxPageSize );
    const qint64 clampedOffset = std::max<qint64>( offset, 0 );

    // Total count (for paging UI).
    {
        Stmt s( m_impl->db, ( "SELECT COUNT(*) FROM assets" + where ).toUtf8().constData() );
        if ( !s )
            return out;
        int idx = 1;
        if ( !query.kind.isEmpty() ) s.bind( idx++, query.kind );
        if ( !query.state.isEmpty() ) s.bind( idx++, query.state );
        if ( !query.parentCollectionId.isEmpty() ) s.bind( idx++, query.parentCollectionId );
        if ( !query.textPrefix.isEmpty() ) { s.bind( idx++, prefix ); s.bind( idx++, prefix ); }
        if ( s.stepRow() )
            out.total = s.i64( 0 );
        else if ( s.stepFailed() )
        {
            // Loud-subset contract (#1448/#1457): CatalogPage carries no
            // error channel, so a failed COUNT or a mid-scan ERROR must not
            // read as an empty/complete page without a trace.
            qWarning( "catalog.page_count_failed: total stays 0 after sqlite error (%s)",
                      qUtf8Printable( s.error() ) );
        }
    }
    {
        Stmt s( m_impl->db, ( QString( "SELECT " SICNU_CATALOG_ASSET_COLS " FROM assets" ) + where +
                              " ORDER BY updated_ms DESC, asset_id LIMIT ? OFFSET ?" ).toUtf8().constData() );
        if ( !s )
            return out;
        int idx = 1;
        if ( !query.kind.isEmpty() ) s.bind( idx++, query.kind );
        if ( !query.state.isEmpty() ) s.bind( idx++, query.state );
        if ( !query.parentCollectionId.isEmpty() ) s.bind( idx++, query.parentCollectionId );
        if ( !query.textPrefix.isEmpty() ) { s.bind( idx++, prefix ); s.bind( idx++, prefix ); }
        s.bind( idx++, clampedLimit );
        s.bind( idx++, clampedOffset );
        while ( s.stepRow() )
            out.items.append( m_impl->readAsset( s ) );
        // A mid-scan sqlite ERROR ends stepRow() exactly like exhaustion:
        // without this the page reads as complete (#1448/#1457).
        if ( s.stepFailed() )
        {
            qWarning( "catalog.page_scan_failed: page items are a SUBSET after sqlite"
                      " error (%s)",
                      qUtf8Printable( s.error() ) );
        }
    }
    return out;
}

qint64 WorkspaceCatalog::count() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    if ( !m_impl )
        return 0;
    std::lock_guard<std::mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT COUNT(*) FROM assets" );
    if ( s.stepRow() )
        return s.i64( 0 );
    // A broken count must not masquerade as an empty catalog (#1448/#1457).
    if ( s.stepFailed() )
        qWarning( "catalog.count_failed: count stays 0 after sqlite error (%s)",
                  qUtf8Printable( s.error() ) );
    return 0;
}

QString WorkspaceCatalog::schemaVersion() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // R15-B (#1449): no close() under a live call
    return m_impl ? m_impl->schemaVersion : QString();
}

Result<void> DataManagerCatalogBridge::mirrorUpsert( const CatalogAsset &asset )
{
    return m_catalog.upsertAsset( asset );
}

Result<void> DataManagerCatalogBridge::mirrorRemove( const QString &assetId )
{
    return m_catalog.removeAsset( assetId );
}

} // namespace sicnu::data
