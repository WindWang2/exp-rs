// artifact_store.cpp — SQLite-backed implementation of artifact identity
// bookkeeping. See artifact_store.h for the contract.
#include "artifact_store.h"

#include "runtime/observability/fault_point.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QUuid>
#include <QVector>

#include <sqlite3.h>

#include <mutex>

namespace sicnu::data
{
namespace
{
// Macro (not constexpr pointer) so it can join with adjacent string literals.
#define SICNU_ARTIFACT_STORE_SCHEMA_VERSION "1"
constexpr const char *kCurrentSchemaVersion = "1";

Diagnostic diag( QString code, QString message )
{
    return Diagnostic{ std::move( code ), std::move( message ), DiagnosticSeverity::Error };
}

qint64 nowMs()
{
    return QDateTime::currentMSecsSinceEpoch();
}

QString jsonToCompact( const QJsonObject &obj )
{
    return obj.isEmpty() ? QString() : QString::fromUtf8( QJsonDocument( obj ).toJson( QJsonDocument::Compact ) );
}

QJsonObject jsonFromCompact( const QString &text )
{
    if ( text.isEmpty() )
        return QJsonObject{};
    return QJsonDocument::fromJson( text.toUtf8() ).object();
}

bool parseSchemaVersion( const QString &text, int *versionOut )
{
    bool ok = false;
    const int version = text.toInt( &ok );
    if ( !ok )
        return false;
    if ( versionOut )
        *versionOut = version;
    return true;
}

int currentSchemaVersion()
{
    return QString( kCurrentSchemaVersion ).toInt();
}

// Minimal sqlite3 helpers; every call site checks for SQLITE_OK / SQLITE_DONE.
class Stmt
{
  public:
    Stmt( sqlite3 *db, const char *sql, QString *errorOut = nullptr )
        : m_db( db )
    {
        if ( sqlite3_prepare_v2( db, sql, -1, &m_stmt, nullptr ) != SQLITE_OK )
        {
            if ( errorOut )
                *errorOut = QString::fromUtf8( sqlite3_errmsg( db ) );
            m_stmt = nullptr;
        }
    }
    Stmt( sqlite3 *db, const QString &sql, QString *errorOut = nullptr )
        : Stmt( db, sql.toUtf8().constData(), errorOut ) {}
    ~Stmt()
    {
        if ( m_stmt )
            sqlite3_finalize( m_stmt );
    }
    explicit operator bool() const { return m_stmt != nullptr; }
    sqlite3_stmt *get() const { return m_stmt; }

    bool step() const
    {
        m_lastRc = sqlite3_step( m_stmt );
        return m_lastRc == SQLITE_DONE;
    }
    bool stepRow() const
    {
        m_lastRc = sqlite3_step( m_stmt );
        return m_lastRc == SQLITE_ROW;
    }
    bool stepFailed() const
    {
        return m_lastRc != SQLITE_ROW && m_lastRc != SQLITE_DONE && m_lastRc != SQLITE_OK;
    }
    int lastRc() const { return m_lastRc; }
    QString error() const
    {
        return m_db ? QString::fromUtf8( sqlite3_errmsg( m_db ) ) : QString();
    }
    void reset()
    {
        sqlite3_reset( m_stmt );
        sqlite3_clear_bindings( m_stmt );
        m_lastRc = SQLITE_OK;
    }

    void bind( int idx, const QString &v ) const
    {
        sqlite3_bind_text( m_stmt, idx, v.toUtf8().constData(), -1, SQLITE_TRANSIENT );
    }
    void bind( int idx, qint64 v ) const { sqlite3_bind_int64( m_stmt, idx, v ); }
    void bind( int idx, int v ) const { sqlite3_bind_int( m_stmt, idx, v ); }
    void bindOpt( int idx, const QString &v ) const
    {
        if ( v.isEmpty() )
            sqlite3_bind_null( m_stmt, idx );
        else
            sqlite3_bind_text( m_stmt, idx, v.toUtf8().constData(), -1, SQLITE_TRANSIENT );
    }

    QString text( int col ) const
    {
        const unsigned char *p = sqlite3_column_text( m_stmt, col );
        return p ? QString::fromUtf8( reinterpret_cast<const char *>( p ) ) : QString();
    }
    qint64 i64( int col ) const { return sqlite3_column_int64( m_stmt, col ); }
    int i( int col ) const { return sqlite3_column_int( m_stmt, col ); }
    bool isNull( int col ) const { return sqlite3_column_type( m_stmt, col ) == SQLITE_NULL; }

  private:
    sqlite3 *m_db = nullptr;
    sqlite3_stmt *m_stmt = nullptr;
    mutable int m_lastRc = SQLITE_OK;
};

QString lastError( sqlite3 *db )
{
    return QString::fromUtf8( sqlite3_errmsg( db ) );
}

// Column list for reading a full ArtifactRecord (order must match readRecord).
std::string recordSelectSql( const char *tail )
{
    return std::string( "SELECT artifact_id, logical_key, version, producer_fingerprint,"
                        " content_digest, storage_path, kind, size_bytes, mtime_ms,"
                        " metadata_json, lineage_json, state, created_at_ms, last_touch_ms"
                        " FROM artifacts " ) + tail;
}

} // namespace

QString artifactContentDigest( const QString &path, QString *errorOut )
{
    QFile file( path );
    if ( !file.open( QIODevice::ReadOnly ) )
    {
        if ( errorOut )
            *errorOut = QStringLiteral( "cannot open %1 for digest" ).arg( path );
        return {};
    }
    QCryptographicHash hash( QCryptographicHash::Sha256 );
    constexpr qint64 kChunk = 1 << 20;
    // A failed read returns empty while atEnd() stays false, which spun
    // forever. Fail the digest instead of hashing a prefix as success.
    while ( !file.atEnd() )
    {
        const QByteArray chunk = file.read( kChunk );
        if ( chunk.isEmpty() )
        {
            if ( errorOut )
                *errorOut = QStringLiteral( "cannot read %1 for digest" ).arg( path );
            return {};
        }
        hash.addData( chunk );
    }
    return QString::fromLatin1( hash.result().toHex() );
}

struct ArtifactStore::Impl
{
    sqlite3 *db = nullptr;
    // Recursive: public entry points (registerArtifact → artifactById) nest
    // their lock acquisition.
    mutable std::recursive_mutex mutex;
    QString schemaVersion;
    mutable bool stepFailed = false;

    bool exec( const char *sql, QString *errorOut ) const
    {
        char *err = nullptr;
        if ( sqlite3_exec( db, sql, nullptr, nullptr, &err ) != SQLITE_OK )
        {
            if ( errorOut )
                *errorOut = err ? QString::fromUtf8( err ) : lastError( db );
            sqlite3_free( err );
            return false;
        }
        return true;
    }

    bool createSchema( QString *errorOut ) const
    {
        const char *schema =
            "PRAGMA journal_mode=WAL;"
            "PRAGMA synchronous=NORMAL;"
            // Same writer-contention budget as the other stores (issue #752
            // precedent): a concurrent reader/writer waits 5s instead of
            // failing the write with SQLITE_BUSY immediately.
            "PRAGMA busy_timeout=5000;"
            "PRAGMA foreign_keys=ON;"
            "BEGIN;"
            "CREATE TABLE IF NOT EXISTS store_meta("
            "  key TEXT PRIMARY KEY,"
            "  value TEXT NOT NULL);"
            "CREATE TABLE IF NOT EXISTS artifacts("
            "  artifact_id TEXT NOT NULL,"
            "  logical_key TEXT NOT NULL,"
            "  version INTEGER NOT NULL,"
            "  producer_fingerprint TEXT,"
            "  content_digest TEXT,"
            "  storage_path TEXT NOT NULL,"
            "  kind TEXT NOT NULL,"
            "  size_bytes INTEGER NOT NULL,"
            "  mtime_ms INTEGER NOT NULL,"
            "  metadata_json TEXT,"
            "  lineage_json TEXT,"
            "  state TEXT NOT NULL CHECK(state IN ('live','retained','trash')),"
            "  created_at_ms INTEGER NOT NULL,"
            "  last_touch_ms INTEGER NOT NULL,"
            "  PRIMARY KEY(logical_key, version));"
            "CREATE INDEX IF NOT EXISTS idx_artifacts_id ON artifacts(artifact_id);"
            "CREATE INDEX IF NOT EXISTS idx_artifacts_digest ON artifacts(content_digest);"
            "CREATE INDEX IF NOT EXISTS idx_artifacts_fp ON artifacts(producer_fingerprint);"
            "CREATE INDEX IF NOT EXISTS idx_artifacts_path ON artifacts(storage_path);"
            "CREATE TABLE IF NOT EXISTS artifact_refs("
            "  artifact_id TEXT NOT NULL,"
            "  ref_kind TEXT NOT NULL,"
            "  ref_id TEXT NOT NULL,"
            "  created_at_ms INTEGER NOT NULL,"
            "  PRIMARY KEY(artifact_id, ref_kind, ref_id));"
            "CREATE INDEX IF NOT EXISTS idx_refs_ref ON artifact_refs(ref_kind, ref_id);"
            "COMMIT;";
        if ( !exec( schema, errorOut ) )
            return false;
        // Risk A4: the schema stamp is write-once. The pre-check probe in
        // open() can FAIL (locked pages, transient IO) on an existing store,
        // and a blanket INSERT OR REPLACE then overwrote the recorded
        // version — masking a newer-than-supported store (and, once
        // migrations exist, skipping them). Stamp ONLY a store that has no
        // version row yet, and re-check a newer existing stamp inside the
        // same transaction that would write: fail-closed, never stamp over.
        QString stamped;
        bool stampPresent = false;
        {
            Stmt existing( db,
                           QStringLiteral( "SELECT value FROM store_meta WHERE key='schema_version'" ) );
            if ( existing && existing.stepRow() )
            {
                stampPresent = true;
                stamped = existing.text( 0 );
            }
        }
        if ( stampPresent )
        {
            int stampedVersion = 0;
            if ( !parseSchemaVersion( stamped, &stampedVersion ) )
            {
                if ( errorOut )
                    *errorOut = QStringLiteral( "artifact store schema version unreadable: %1" ).arg( stamped );
                return false;
            }
            if ( stampedVersion > currentSchemaVersion() )
            {
                if ( errorOut )
                    *errorOut = QStringLiteral( "artifact store schema %1 is newer than supported %2" )
                                    .arg( stamped, QStringLiteral( SICNU_ARTIFACT_STORE_SCHEMA_VERSION ) );
                return false;
            }
            return true; // existing stamp is authoritative, never rewritten
        }
        // INSERT OR IGNORE: two concurrent first-opens can both observe "no
        // stamp" and both reach this INSERT. The PK loser must NOT fail
        // open() — the winner's stamp is on disk and valid, which is the
        // state this call exists to establish (review R1-F5).
        Stmt stamp( db, QStringLiteral(
            "INSERT OR IGNORE INTO store_meta(key,value) VALUES('schema_version','" SICNU_ARTIFACT_STORE_SCHEMA_VERSION "')" ) );
        if ( !stamp )
        {
            if ( errorOut )
                *errorOut = stamp.error();
            return false;
        }
        return stamp.step();
    }

    ArtifactRecord readRecord( const Stmt &s ) const
    {
        ArtifactRecord r;
        r.artifactId = s.text( 0 );
        r.logicalKey = s.text( 1 );
        r.version = s.i( 2 );
        r.producerFingerprint = s.isNull( 3 ) ? QString() : s.text( 3 );
        r.contentDigest = s.isNull( 4 ) ? QString() : s.text( 4 );
        r.storagePath = s.text( 5 );
        r.kind = s.text( 6 );
        r.sizeBytes = s.i64( 7 );
        r.mtimeMs = s.i64( 8 );
        r.metadata = jsonFromCompact( s.isNull( 9 ) ? QString() : s.text( 9 ) );
        r.lineage = jsonFromCompact( s.isNull( 10 ) ? QString() : s.text( 10 ) );
        r.state = s.text( 11 );
        r.createdAtMs = s.i64( 12 );
        r.lastTouchMs = s.i64( 13 );
        return r;
    }
};

ArtifactStore::~ArtifactStore()
{
    close();
}

bool ArtifactStore::open( const QString &dbPath, QString *errorOut )
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    close();
    m_impl = new Impl;
    if ( sqlite3_open_v2( dbPath.toUtf8().constData(), &m_impl->db,
                          SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr ) != SQLITE_OK )
    {
        if ( errorOut )
            *errorOut = m_impl->db ? lastError( m_impl->db ) : QStringLiteral( "cannot open %1" ).arg( dbPath );
        close();
        return false;
    }
    // Forward-compat guard: refuse a database written by a NEWER schema.
    {
        // A fresh database has no store_meta yet — that is not an error, so
        // the probe does not own errorOut: a failed prepare here must not
        // leak "no such table" into the diagnostic of a SUCCESSFUL open.
        Stmt v( m_impl->db, "SELECT value FROM store_meta WHERE key='schema_version'" );
        if ( v && v.stepRow() )
        {
            const QString stamped = v.text( 0 );
            int stampedVersion = 0;
            if ( !parseSchemaVersion( stamped, &stampedVersion ) )
            {
                if ( errorOut )
                    *errorOut = QStringLiteral( "artifact store schema version unreadable: %1" ).arg( stamped );
                close();
                return false;
            }
            if ( stampedVersion > currentSchemaVersion() )
            {
                if ( errorOut )
                    *errorOut = QStringLiteral( "artifact store schema %1 is newer than supported %2" )
                                    .arg( stamped, QString( kCurrentSchemaVersion ) );
                close();
                return false;
            }
        }
        // A failed schema probe must not fall through to createSchema():
        // the version is UNKNOWN, and writing into a possibly-newer database
        // corrupts it — fail closed instead (#1448/#1457 doctrine, same as
        // WorkspaceCatalog).
        if ( v && v.stepFailed() )
        {
            if ( errorOut )
                *errorOut = QStringLiteral( "cannot read artifact store schema version (%1)" )
                                .arg( v.error() );
            close();
            return false;
        }
    }
    if ( !m_impl->createSchema( errorOut ) )
    {
        close();
        return false;
    }
    // Report the store's OWN stamp (an older stamp preserved by the
    // write-once rule above), not blindly the current build's version.
    {
        Stmt v( m_impl->db, "SELECT value FROM store_meta WHERE key='schema_version'" );
        if ( v && v.stepRow() )
            m_impl->schemaVersion = v.text( 0 );
        else
            m_impl->schemaVersion = QString( kCurrentSchemaVersion );
    }
    return true;
}

void ArtifactStore::close()
{
    QWriteLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !m_impl )
        return;
    {
        std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
        if ( m_impl->db )
            sqlite3_close_v2( m_impl->db );
    }
    delete m_impl;
    m_impl = nullptr;
}

bool ArtifactStore::stepFailed() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    return m_impl ? m_impl->stepFailed : false;
}

bool ArtifactStore::isOpen() const
{
    // swarm-review DAT-7: R15-B (#1449) lifecycle lock, same as the
    // GovernanceStore / DatasetStore / WorkspaceCatalog siblings — the check
    // and the Impl dereference it guards must not straddle a concurrent
    // close(). A non-null Impl always carries a live connection: open() only
    // publishes m_impl after sqlite3_open_v2 succeeded (failures go through
    // close()), and every early-return path nulls it again.
    QReadLocker lifecycleGuard( &m_lifecycle );
    return m_impl != nullptr;
}

Result<ArtifactRecord> ArtifactStore::registerArtifact( const ArtifactRegistration &reg )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || reg.logicalKey.isEmpty() || reg.storagePath.isEmpty() || reg.kind.isEmpty() )
        return Result<ArtifactRecord>::failure( diag( QStringLiteral( "artifact.invalid" ),
                                                      QStringLiteral( "store closed or registration missing identity/payload/kind" ) ) );

    qint64 size = reg.sizeBytes;
    qint64 mtime = reg.mtimeMs;
    if ( size <= 0 || mtime <= 0 )
    {
        const QFileInfo info( reg.storagePath );
        if ( !info.exists() )
        {
            if ( reg.requireExistingPayload )
                return Result<ArtifactRecord>::failure(
                    diag( QStringLiteral( "artifact.payload_missing" ),
                          QStringLiteral( "payload %1 does not exist" ).arg( reg.storagePath ) ) );
            size = 0;
            mtime = 0;
        }
        else
        {
            if ( size <= 0 )
                size = info.size();
            if ( mtime <= 0 )
                mtime = info.lastModified().toMSecsSinceEpoch();
        }
    }

    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    QString *errorOut = nullptr;

    // The mutex is recursive: a caller may already hold an open transaction
    // (nested register). A failed BEGIN here means we must not run the INSERT
    // (it would join the caller's transaction) nor COMMIT it away.
    if ( SICNU_FAULT_POINT( "artifact_store.begin" ) || !m_impl->exec( "BEGIN IMMEDIATE", nullptr ) )
        return Result<ArtifactRecord>::failure(
            diag( QStringLiteral( "artifact.transaction" ), lastError( m_impl->db ) ) );

    // Find the logical artifact's current head (artifact_id + version) INSIDE
    // the write transaction. swarm-review DAT-7: read outside BEGIN IMMEDIATE,
    // two concurrent registrations of the same logical key could both observe
    // the same MAX(version) and collide on PRIMARY KEY(logical_key, version) —
    // one registration lost, or two rows claiming the same head version.
    QString artifactId;
    int nextVersion = 1;
    {
        Stmt s( m_impl->db,
                "SELECT artifact_id, MAX(version) FROM artifacts WHERE logical_key=?", errorOut );
        if ( !s )
        {
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<ArtifactRecord>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
        }
        s.bind( 1, reg.logicalKey );
        if ( s.stepRow() && !s.isNull( 0 ) )
        {
            artifactId = s.text( 0 );
            nextVersion = s.i( 1 ) + 1;
        }
        else if ( s.stepFailed() )
        {
            if ( m_impl )
                m_impl->stepFailed = true;
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<ArtifactRecord>::failure( diag( QStringLiteral( "artifact.db" ), s.error() ) );
        }
    }
    if ( artifactId.isEmpty() )
        artifactId = QUuid::createUuid().toString( QUuid::WithoutBraces );

    const qint64 ts = nowMs();
    {
        Stmt s( m_impl->db,
                "INSERT INTO artifacts(artifact_id, logical_key, version, producer_fingerprint,"
                " content_digest, storage_path, kind, size_bytes, mtime_ms, metadata_json,"
                " lineage_json, state, created_at_ms, last_touch_ms)"
                " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
                errorOut );
        if ( !s )
        {
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<ArtifactRecord>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
        }
        s.bind( 1, artifactId );
        s.bind( 2, reg.logicalKey );
        s.bind( 3, nextVersion );
        s.bindOpt( 4, reg.producerFingerprint );
        s.bindOpt( 5, reg.contentDigest );
        s.bind( 6, reg.storagePath );
        s.bind( 7, reg.kind );
        s.bind( 8, size );
        s.bind( 9, mtime );
        s.bindOpt( 10, jsonToCompact( reg.metadata ) );
        s.bindOpt( 11, jsonToCompact( reg.lineage ) );
        s.bind( 12, QStringLiteral( "live" ) );
        s.bind( 13, ts );
        s.bind( 14, ts );
        if ( SICNU_FAULT_POINT( "artifact_store.step" ) || !s.step() )
        {
            const QString err = lastError( m_impl->db );
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<ArtifactRecord>::failure( diag( QStringLiteral( "artifact.db" ), err ) );
        }
    }
    if ( SICNU_FAULT_POINT( "artifact_store.commit" ) || !m_impl->exec( "COMMIT", nullptr ) )
    {
        // A failed COMMIT can leave the transaction active (e.g. SQLITE_BUSY):
        // roll back so the connection never leaks its write lock.
        m_impl->exec( "ROLLBACK", nullptr );
        return Result<ArtifactRecord>::failure( diag( QStringLiteral( "artifact.commit" ),
                                                      lastError( m_impl->db ) ) );
    }

    // COMMIT success means the row exists. Build the returned record from the
    // exact values just written rather than doing a post-commit readback: a
    // readback error must not misreport a committed registration as failed.
    ArtifactRecord rec;
    rec.artifactId = artifactId;
    rec.logicalKey = reg.logicalKey;
    rec.version = nextVersion;
    rec.producerFingerprint = reg.producerFingerprint;
    rec.contentDigest = reg.contentDigest;
    rec.storagePath = reg.storagePath;
    rec.kind = reg.kind;
    rec.sizeBytes = size;
    rec.mtimeMs = mtime;
    rec.metadata = reg.metadata;
    rec.lineage = reg.lineage;
    rec.state = QStringLiteral( "live" );
    rec.createdAtMs = ts;
    rec.lastTouchMs = ts;
    return Result<ArtifactRecord>::success( rec );
}

Result<void> ArtifactStore::updateContentDigest( const QString &artifactId, const QString &digest )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || artifactId.isEmpty() || digest.isEmpty() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.invalid" ), QStringLiteral( "missing id/digest" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    // Latest version only: artifact_id is shared across versions, and only
    // the head may claim the freshly computed digest.
    Stmt s( m_impl->db,
            "UPDATE artifacts SET content_digest=? WHERE artifact_id=?"
            " AND version=(SELECT MAX(version) FROM artifacts WHERE artifact_id=?)",
            nullptr );
    if ( !s )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    s.bind( 1, digest );
    s.bind( 2, artifactId );
    s.bind( 3, artifactId );
    if ( !s.step() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    if ( sqlite3_changes( m_impl->db ) == 0 )
        return Result<void>::failure( diag( QStringLiteral( "artifact.unknown" ),
                                            QStringLiteral( "no artifact %1" ).arg( artifactId ) ) );
    return Result<void>::success();
}

std::optional<ArtifactRecord> ArtifactStore::artifactById( const QString &artifactId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || artifactId.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, recordSelectSql( "WHERE artifact_id=? ORDER BY version DESC LIMIT 1" ).c_str(), nullptr );
    if ( !s )
        return std::nullopt;
    s.bind( 1, artifactId );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readRecord( s );
}

std::optional<ArtifactRecord> ArtifactStore::latestByLogicalKey( const QString &logicalKey ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || logicalKey.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, recordSelectSql( "WHERE logical_key=? ORDER BY version DESC LIMIT 1" ).c_str(),
            nullptr );
    if ( !s )
        return std::nullopt;
    s.bind( 1, logicalKey );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readRecord( s );
}

std::optional<ArtifactRecord> ArtifactStore::latestByPath( const QString &storagePath ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || storagePath.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db,
            recordSelectSql( "WHERE storage_path=? ORDER BY created_at_ms DESC, rowid DESC LIMIT 1" )
                .c_str(),
            nullptr );
    if ( !s )
        return std::nullopt;
    s.bind( 1, storagePath );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readRecord( s );
}

QVector<ArtifactRecord> ArtifactStore::versionsByLogicalKey( const QString &logicalKey ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    QVector<ArtifactRecord> out;
    if ( !isOpen() || logicalKey.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, recordSelectSql( "WHERE logical_key=? ORDER BY version DESC" ).c_str(),
            nullptr );
    if ( !s )
        return out;
    s.bind( 1, logicalKey );
    while ( s.stepRow() )
        out.append( m_impl->readRecord( s ) );
    if ( s.stepFailed() )
    {
        m_impl->stepFailed = true;
        qWarning( "artifact_store.versions_failed: %s", qUtf8Printable( s.error() ) );
    }
    return out;
}

QVector<ArtifactRecord> ArtifactStore::byProducerFingerprint( const QString &fingerprint ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    QVector<ArtifactRecord> out;
    if ( !isOpen() || fingerprint.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, recordSelectSql( "WHERE producer_fingerprint=? AND state!='trash'"
                                        " ORDER BY version DESC" ).c_str(),
            nullptr );
    if ( !s )
        return out;
    s.bind( 1, fingerprint );
    while ( s.stepRow() )
        out.append( m_impl->readRecord( s ) );
    if ( s.stepFailed() )
    {
        m_impl->stepFailed = true;
        qWarning( "artifact_store.by_fingerprint_failed: %s", qUtf8Printable( s.error() ) );
    }
    return out;
}

std::optional<ArtifactRecord> ArtifactStore::liveByContentDigest( const QString &digest ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || digest.isEmpty() )
        return std::nullopt;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, recordSelectSql( "WHERE content_digest=? AND state='live' LIMIT 1" ).c_str(),
            nullptr );
    if ( !s )
        return std::nullopt;
    s.bind( 1, digest );
    if ( !s.stepRow() )
        return std::nullopt;
    return m_impl->readRecord( s );
}

Result<void> ArtifactStore::attachRef( const QString &artifactId, const QString &refKind,
                                       const QString &refId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || artifactId.isEmpty() || refKind.isEmpty() || refId.isEmpty() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.invalid" ), QStringLiteral( "missing ref identity" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->exec( "BEGIN IMMEDIATE", nullptr ) )
        return Result<void>::failure( diag( QStringLiteral( "artifact.transaction" ),
                                            lastError( m_impl->db ) ) );

    bool artifactExists = false;
    {
        Stmt exists( m_impl->db, "SELECT 1 FROM artifacts WHERE artifact_id=? LIMIT 1", nullptr );
        if ( !exists )
        {
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
        }
        exists.bind( 1, artifactId );
        if ( exists.stepRow() )
            artifactExists = true;
        else if ( exists.stepFailed() )
        {
            m_impl->stepFailed = true;
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), exists.error() ) );
        }
    }
    if ( !artifactExists )
    {
        m_impl->exec( "ROLLBACK", nullptr );
        return Result<void>::failure( diag( QStringLiteral( "artifact.unknown" ),
                                            QStringLiteral( "no artifact %1" ).arg( artifactId ) ) );
    }

    {
        Stmt s( m_impl->db, "INSERT OR IGNORE INTO artifact_refs(artifact_id, ref_kind, ref_id, created_at_ms)"
                            " VALUES(?,?,?,?)",
                nullptr );
        if ( !s )
        {
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
        }
        s.bind( 1, artifactId );
        s.bind( 2, refKind );
        s.bind( 3, refId );
        s.bind( 4, nowMs() );
        if ( !s.step() )
        {
            const QString err = lastError( m_impl->db );
            m_impl->exec( "ROLLBACK", nullptr );
            return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), err ) );
        }
    }
    if ( !m_impl->exec( "COMMIT", nullptr ) )
    {
        m_impl->exec( "ROLLBACK", nullptr );
        return Result<void>::failure( diag( QStringLiteral( "artifact.commit" ),
                                            lastError( m_impl->db ) ) );
    }
    return Result<void>::success();
}

Result<void> ArtifactStore::detachRef( const QString &artifactId, const QString &refKind,
                                       const QString &refId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || artifactId.isEmpty() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.invalid" ), QStringLiteral( "missing ref identity" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "DELETE FROM artifact_refs WHERE artifact_id=? AND ref_kind=? AND ref_id=?", nullptr );
    if ( !s )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    s.bind( 1, artifactId );
    s.bind( 2, refKind );
    s.bind( 3, refId );
    if ( !s.step() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    return Result<void>::success();
}

int ArtifactStore::refCount( const QString &artifactId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || artifactId.isEmpty() )
        return 0;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT COUNT(*) FROM artifact_refs WHERE artifact_id=?", nullptr );
    if ( !s )
        return 0;
    s.bind( 1, artifactId );
    return s.stepRow() ? s.i( 0 ) : 0;
}

QVector<ArtifactRef> ArtifactStore::refsOf( const QString &artifactId ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    QVector<ArtifactRef> out;
    if ( !isOpen() || artifactId.isEmpty() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT artifact_id, ref_kind, ref_id, created_at_ms FROM artifact_refs"
                        " WHERE artifact_id=? ORDER BY created_at_ms",
            nullptr );
    if ( !s )
        return out;
    s.bind( 1, artifactId );
    while ( s.stepRow() )
    {
        ArtifactRef r;
        r.artifactId = s.text( 0 );
        r.refKind = s.text( 1 );
        r.refId = s.text( 2 );
        r.createdAtMs = s.i64( 3 );
        out.append( r );
    }
    if ( s.stepFailed() )
    {
        m_impl->stepFailed = true;
        qWarning( "artifact_store.refs_failed: %s", qUtf8Printable( s.error() ) );
    }
    return out;
}

Result<void> ArtifactStore::retain( const QString &artifactId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.invalid" ), QStringLiteral( "store closed" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "UPDATE artifacts SET state='retained' WHERE artifact_id=? AND state='live'", nullptr );
    if ( !s )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    s.bind( 1, artifactId );
    if ( !s.step() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    if ( sqlite3_changes( m_impl->db ) == 0 )
        return Result<void>::failure( diag( QStringLiteral( "artifact.state" ),
                                            QStringLiteral( "artifact %1 is not live" ).arg( artifactId ) ) );
    return Result<void>::success();
}

Result<void> ArtifactStore::markTrash( const QString &artifactId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.invalid" ), QStringLiteral( "store closed" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "UPDATE artifacts SET state='trash' WHERE artifact_id=?", nullptr );
    if ( !s )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    s.bind( 1, artifactId );
    if ( !s.step() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
    if ( sqlite3_changes( m_impl->db ) == 0 )
        return Result<void>::failure( diag( QStringLiteral( "artifact.unknown" ),
                                            QStringLiteral( "no artifact %1" ).arg( artifactId ) ) );
    return Result<void>::success();
}

bool ArtifactStore::touch( const QString &artifactId )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || artifactId.isEmpty() )
        return false;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "UPDATE artifacts SET last_touch_ms=? WHERE artifact_id=?", nullptr );
    if ( !s )
        return false;
    s.bind( 1, nowMs() );
    s.bind( 2, artifactId );
    return s.step() && sqlite3_changes( m_impl->db ) > 0;
}

QVector<ArtifactRecord> ArtifactStore::reapable( qint64 lastTouchCutoffMs ) const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    QVector<ArtifactRecord> out;
    if ( !isOpen() )
        return out;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, recordSelectSql( "a WHERE a.state='trash' AND a.last_touch_ms<?"
                                        " AND NOT EXISTS (SELECT 1 FROM artifact_refs r"
                                        "                 WHERE r.artifact_id=a.artifact_id)" ).c_str(),
            nullptr );
    if ( !s )
        return out;
    s.bind( 1, lastTouchCutoffMs );
    while ( s.stepRow() )
        out.append( m_impl->readRecord( s ) );
    if ( s.stepFailed() )
    {
        m_impl->stepFailed = true;
        qWarning( "artifact_store.reapable_failed: %s", qUtf8Printable( s.error() ) );
        return {};
    }
    return out;
}

Result<void> ArtifactStore::forget( const QString &artifactId, ForgetItemPolicy policy )
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() || artifactId.isEmpty() )
        return Result<void>::failure( diag( QStringLiteral( "artifact.invalid" ), QStringLiteral( "missing id" ) ) );
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    if ( !m_impl->exec( "BEGIN IMMEDIATE", nullptr ) )
        return Result<void>::failure( diag( QStringLiteral( "artifact.transaction" ),
                                            lastError( m_impl->db ) ) );
    {
        // Reference guard (plan/execute equivalence with reapable()): checked
        // INSIDE the removal transaction, so a pin attached between the
        // caller's reapable() plan and this execute stops the drop instead of
        // silently pruning a referenced artifact.
        if ( policy == ForgetItemPolicy::Refuse )
        {
            Stmt r( m_impl->db, "SELECT 1 FROM artifact_refs WHERE artifact_id=? LIMIT 1", nullptr );
            if ( !r )
            {
                m_impl->exec( "ROLLBACK", nullptr );
                return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), lastError( m_impl->db ) ) );
            }
            r.bind( 1, artifactId );
            // A probe step ERROR must fail the removal, never read as
            // "unreferenced" — the guard is a guarantee, not best-effort.
            if ( r.stepRow() )
            {
                m_impl->exec( "ROLLBACK", nullptr );
                return Result<void>::failure( diag(
                    QStringLiteral( "artifact.referenced" ),
                    QStringLiteral( "artifact %1 still has references; resolve them or pass"
                                    " the cascade policy explicitly" )
                        .arg( artifactId ) ) );
            }
            if ( r.stepFailed() )
            {
                if ( m_impl )
                    m_impl->stepFailed = true;
                m_impl->exec( "ROLLBACK", nullptr );
                return Result<void>::failure( diag( QStringLiteral( "artifact.db" ), r.error() ) );
            }
        }
        Stmt d( m_impl->db, "DELETE FROM artifact_refs WHERE artifact_id=?", nullptr );
        Stmt a( m_impl->db, "DELETE FROM artifacts WHERE artifact_id=?", nullptr );
        if ( d && a )
        {
            d.bind( 1, artifactId );
            a.bind( 1, artifactId );
            const bool ok = d.step() && a.step();
            if ( ok && sqlite3_changes( m_impl->db ) > 0 )
            {
                if ( m_impl->exec( "COMMIT", nullptr ) )
                    return Result<void>::success();
                m_impl->exec( "ROLLBACK", nullptr );
                return Result<void>::failure( diag( QStringLiteral( "artifact.commit" ),
                                                    lastError( m_impl->db ) ) );
            }
        }
    }
    m_impl->exec( "ROLLBACK", nullptr );
    return Result<void>::failure( diag( QStringLiteral( "artifact.forget" ),
                                        QStringLiteral( "artifact %1 not removed" ).arg( artifactId ) ) );
}

qint64 ArtifactStore::count() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() )
        return 0;
    std::lock_guard<std::recursive_mutex> lock( m_impl->mutex );
    Stmt s( m_impl->db, "SELECT COUNT(*) FROM artifacts", nullptr );
    return s.stepRow() ? s.i64( 0 ) : 0;
}

QString ArtifactStore::schemaVersion() const
{
    QReadLocker lifecycleGuard( &m_lifecycle ); // swarm-review DAT-7: R15-B (#1449)
    if ( !isOpen() )
        return QString();
    return m_impl->schemaVersion;
}

} // namespace sicnu::data
