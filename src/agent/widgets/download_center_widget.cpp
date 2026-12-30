// download_center_widget.cpp — see download_center_widget.h for the contract.
#include "agent/widgets/download_center_widget.h"

#include "processing/framework/output_export.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QUrl>

namespace sicnu::agent
{

namespace
{

inline constexpr const char *kDownloadHistorySchema = "sicnu.download-history/1";
/// Restore-point record kind (五期 WP-B; GOAL default 1 — additive field,
/// rows without it stay plain export records).
inline constexpr const char *kRestorePointKind = "restore-point";
/// Rolling cap (GOAL 三期 autonomy default 1): newest 500 entries survive.
inline constexpr int kMaxHistoryEntries = 500;
/// The export core's staging directory prefix (output_export.cpp) — the
/// product marker that identifies an interrupted export's leftovers.
inline constexpr const char *kStagingPrefix = ".exp-rs-export-";

/// The user-local store (QStandardPaths::AppLocalDataLocation +
/// download-history.json). Overridable through SICNU_DOWNLOAD_HISTORY for
/// tests (offscreen runs must not pollute the developer's real history).
QString historyStorePath()
{
    if ( const QString overridePath = qEnvironmentVariable( "SICNU_DOWNLOAD_HISTORY" ); !overridePath.isEmpty() )
        return overridePath;
    const QString base = QStandardPaths::writableLocation( QStandardPaths::AppLocalDataLocation );
    return base.isEmpty() ? QString() : base + QStringLiteral( "/download-history.json" );
}

QString humanSize( qint64 bytes )
{
    if ( bytes <= 0 )
        return QStringLiteral( "0 B" );
    const qint64 kib = bytes / 1024;
    if ( kib < 1024 )
        return QStringLiteral( "%1 KiB" ).arg( kib );
    return QStringLiteral( "%1 MiB" ).arg( bytes / ( 1024 * 1024 ) );
}

DownloadHistoryEntry entryFromJson( const QJsonObject &row )
{
    DownloadHistoryEntry entry;
    entry.finishedAtMs = static_cast<qint64>( row.value( QStringLiteral( "finishedAtMs" ) ).toDouble( 0 ) );
    entry.destinationDir = row.value( QStringLiteral( "destinationDir" ) ).toString();
    entry.manifestPath = row.value( QStringLiteral( "manifestPath" ) ).toString();
    entry.fileCount = row.value( QStringLiteral( "fileCount" ) ).toInt( 0 );
    entry.totalBytes = static_cast<qint64>( row.value( QStringLiteral( "totalBytes" ) ).toDouble( 0 ) );
    entry.status = row.value( QStringLiteral( "status" ) ).toString();
    const QJsonArray assets = row.value( QStringLiteral( "assetIds" ) ).toArray();
    for ( const QJsonValue &value : assets )
        entry.assetIds << value.toString();
    // 五期 WP-B: additive fields — absent on pre-phase-5 rows ("" default).
    entry.kind = row.value( QStringLiteral( "kind" ) ).toString();
    entry.error = row.value( QStringLiteral( "error" ) ).toString();
    return entry;
}

QJsonObject entryToJson( const DownloadHistoryEntry &entry )
{
    QJsonObject row;
    row.insert( QStringLiteral( "finishedAtMs" ), static_cast<double>( entry.finishedAtMs ) );
    row.insert( QStringLiteral( "destinationDir" ), entry.destinationDir );
    row.insert( QStringLiteral( "manifestPath" ), entry.manifestPath );
    row.insert( QStringLiteral( "fileCount" ), entry.fileCount );
    row.insert( QStringLiteral( "totalBytes" ), static_cast<double>( entry.totalBytes ) );
    row.insert( QStringLiteral( "status" ), entry.status );
    QJsonArray assets;
    for ( const QString &assetId : entry.assetIds )
        assets.append( assetId );
    row.insert( QStringLiteral( "assetIds" ), assets );
    // 五期 WP-B: written only when set — pre-phase-5 documents stay
    // byte-compatible and old readers ignore unknown keys.
    if ( !entry.kind.isEmpty() )
        row.insert( QStringLiteral( "kind" ), entry.kind );
    if ( !entry.error.isEmpty() )
        row.insert( QStringLiteral( "error" ), entry.error );
    return row;
}

/// Shared store reader (instance and instance-free recorder paths).
QVector<DownloadHistoryEntry> loadHistoryFrom( const QString &storePath )
{
    QVector<DownloadHistoryEntry> history;
    QFile file( storePath );
    if ( !file.open( QIODevice::ReadOnly ) )
        return history; // no history yet — a fresh store, not an error
    // the store path is user-overridable — a corrupted/replaced/redirected
    // file must not be slurped unbounded into memory
    constexpr qint64 kMaxHistoryBytes = 16 * 1024 * 1024;
    if ( file.size() > kMaxHistoryBytes )
        return history;
    const QJsonDocument doc = QJsonDocument::fromJson( file.readAll() );
    file.close();
    const QJsonObject root = doc.object();
    if ( root.value( QStringLiteral( "schema" ) ).toString() != QLatin1String( kDownloadHistorySchema ) )
        return history; // foreign schema: fail closed to an empty history
    const QJsonArray rows = root.value( QStringLiteral( "entries" ) ).toArray();
    for ( const QJsonValue &value : rows )
        history << entryFromJson( value.toObject() );
    while ( history.size() > kMaxHistoryEntries )
        history.removeLast();
    return history;
}

/// Shared store writer (atomic QSaveFile), newest entry first.
bool saveHistoryTo( const QString &storePath, const QVector<DownloadHistoryEntry> &history )
{
    if ( storePath.isEmpty() )
        return false;
    QDir().mkpath( QFileInfo( storePath ).absolutePath() );
    QJsonObject root;
    root.insert( QStringLiteral( "schema" ), QString::fromLatin1( kDownloadHistorySchema ) );
    root.insert( QStringLiteral( "savedAtMs" ), static_cast<double>( QDateTime::currentMSecsSinceEpoch() ) );
    QJsonArray rows;
    for ( const DownloadHistoryEntry &entry : history )
        rows.append( entryToJson( entry ) );
    root.insert( QStringLiteral( "entries" ), rows );
    QSaveFile file( storePath );
    if ( !file.open( QIODevice::WriteOnly ) )
        return false;
    file.write( QJsonDocument( root ).toJson( QJsonDocument::Compact ) );
    return file.commit();
}

/// True when @p fileName is declared by @p manifest as an ok entry.
bool manifestDeclares( const QJsonObject &manifest, const QString &fileName )
{
    const QJsonArray entries = manifest.value( QStringLiteral( "entries" ) ).toArray();
    for ( const QJsonValue &value : entries )
    {
        const QJsonObject row = value.toObject();
        if ( row.value( QStringLiteral( "file" ) ).toString() == fileName &&
             row.value( QStringLiteral( "status" ) ).toString() == QLatin1String( "ok" ) )
            return true;
    }
    return false;
}

/// Parses @p dir/manifest.json as sicnu.output-manifest/1; an empty object
/// when absent/foreign/malformed. Guarded like the store loader: regular
/// non-symlink file only, bounded size (a giant or special-file manifest
/// must not hang or OOM a GUI-thread button handler).
QJsonObject parseExportManifest( const QString &dir )
{
    const QFileInfo info( dir + QStringLiteral( "/manifest.json" ) );
    if ( !info.exists() || info.isSymLink() || !info.isFile() )
        return QJsonObject();
    constexpr qint64 kMaxManifestBytes = 16 * 1024 * 1024;
    if ( info.size() > kMaxManifestBytes || info.size() < 0 )
        return QJsonObject();
    QFile file( info.absoluteFilePath() );
    if ( !file.open( QIODevice::ReadOnly ) )
        return QJsonObject();
    const QJsonObject root = QJsonDocument::fromJson( file.readAll() ).object();
    if ( root.value( QStringLiteral( "schema" ) ).toString() != QLatin1String( "sicnu.output-manifest/1" ) )
        return QJsonObject();
    return root;
}

} // namespace

DownloadCenterWidget::DownloadCenterWidget( QWidget *parent )
    : QWidget( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 4, 4, 4, 4 );

    // 五期 (WP-C): the history / restore-point view toggle ("恢复点 /
    // Restore points", GOAL default 3).
    auto *viewRow = new QHBoxLayout();
    m_historyBtn = new QPushButton( tr( "History" ), this );
    m_restoreBtn = new QPushButton( tr( "Restore points" ), this );
    for ( QPushButton *button : { m_historyBtn, m_restoreBtn } )
    {
        button->setCheckable( true );
        viewRow->addWidget( button );
    }
    viewRow->addStretch( 1 );
    layout->addLayout( viewRow );

    m_summaryLabel = new QLabel( this );
    layout->addWidget( m_summaryLabel );

    m_table = new QTableWidget( 0, 5, this );
    m_table->setObjectName( QStringLiteral( "downloadHistoryTable" ) );
    m_table->setHorizontalHeaderLabels( { tr( "Time" ), tr( "Destination" ),
                                          tr( "Files" ), tr( "Size" ), tr( "Status" ) } );
    m_table->horizontalHeader()->setSectionResizeMode( 1, QHeaderView::Stretch );
    m_table->setSelectionBehavior( QAbstractItemView::SelectRows );
    m_table->setSelectionMode( QAbstractItemView::SingleSelection );
    m_table->setEditTriggers( QAbstractItemView::NoEditTriggers );
    layout->addWidget( m_table, 1 );

    auto *actions = new QHBoxLayout();
    m_openBtn = new QPushButton( tr( "Open destination folder" ), this );
    m_rerunBtn = new QPushButton( tr( "Re-run export" ), this );
    m_copyManifestBtn = new QPushButton( tr( "Copy manifest path" ), this );
    actions->addWidget( m_openBtn );
    actions->addWidget( m_rerunBtn );
    actions->addWidget( m_copyManifestBtn );
    actions->addStretch( 1 );
    layout->addLayout( actions );

    // 五期 (WP-C): restore-point actions (visible in restore mode only).
    auto *restoreActions = new QHBoxLayout();
    m_verifyBtn = new QPushButton( tr( "Verify export" ), this );
    m_reexportBtn = new QPushButton( tr( "Re-export to same destination" ), this );
    m_cleanupBtn = new QPushButton( tr( "Clean up interrupted exports" ), this );
    restoreActions->addWidget( m_verifyBtn );
    restoreActions->addWidget( m_reexportBtn );
    restoreActions->addWidget( m_cleanupBtn );
    restoreActions->addStretch( 1 );
    layout->addLayout( restoreActions );

    m_actionLabel = new QLabel( this );
    m_actionLabel->setWordWrap( true );
    layout->addWidget( m_actionLabel );

    connect( m_historyBtn, &QPushButton::clicked, this,
             [this] { setRestorePointsVisible( false ); } );
    connect( m_restoreBtn, &QPushButton::clicked, this,
             [this] { setRestorePointsVisible( true ); } );
    connect( m_openBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onOpenTarget );
    connect( m_rerunBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onRerun );
    connect( m_copyManifestBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onCopyManifest );
    connect( m_verifyBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onVerifyExport );
    connect( m_reexportBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onReexport );
    connect( m_cleanupBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onCleanupInterrupted );

    m_storePath = historyStorePath();
    loadHistory();
    setRestorePointsVisible( false );
}

void DownloadCenterWidget::recordExport( const QString &destinationDir, const QString &manifestPath,
                                         int fileCount, qint64 totalBytes, bool partial,
                                         const QStringList &assetIds )
{
    // Reload before prepend: the export worker persists restore-point rows
    // through the instance-free recorder while this in-memory list may still
    // predate them — saving the stale list whole would ERASE those rows
    // (adversarial review 2-3). Same read-modify-write discipline as the
    // static recorder.
    m_history = loadHistoryFrom( m_storePath );
    DownloadHistoryEntry entry;
    entry.finishedAtMs = QDateTime::currentMSecsSinceEpoch();
    entry.destinationDir = destinationDir;
    entry.manifestPath = manifestPath;
    entry.fileCount = fileCount;
    entry.totalBytes = totalBytes;
    entry.status = partial ? QStringLiteral( "partial" ) : QStringLiteral( "ok" );
    entry.assetIds = assetIds;
    m_history.prepend( entry );
    while ( m_history.size() > kMaxHistoryEntries )
        m_history.removeLast();
    rebuildTable();
    saveHistory();
}

void DownloadCenterWidget::recordRestorePoint( const QString &status, const QString &destinationDir,
                                               const QString &manifestPath, int fileCount,
                                               qint64 totalBytes, const QString &error,
                                               const QStringList &assetIds )
{
    // Same discipline as recordExport: never save a stale list over rows
    // another writer just persisted.
    m_history = loadHistoryFrom( m_storePath );
    DownloadHistoryEntry entry;
    entry.finishedAtMs = QDateTime::currentMSecsSinceEpoch();
    entry.kind = QString::fromLatin1( kRestorePointKind );
    entry.status = status;
    entry.destinationDir = destinationDir;
    entry.manifestPath = manifestPath;
    entry.fileCount = fileCount;
    entry.totalBytes = totalBytes;
    entry.error = error;
    entry.assetIds = assetIds;
    m_history.prepend( entry );
    while ( m_history.size() > kMaxHistoryEntries )
        m_history.removeLast();
    rebuildTable();
    saveHistory();
}

bool DownloadCenterWidget::appendRestorePointRecord( const QString &status,
                                                     const QString &destinationDir,
                                                     const QString &manifestPath, int fileCount,
                                                     qint64 totalBytes, const QString &error,
                                                     const QStringList &assetIds )
{
    // Instance-free by contract: the export worker thread calls this — file
    // IO only, no QWidget. Single-writer is guaranteed by the panel's
    // one-export-at-a-time gate; the atomic QSaveFile keeps a torn write
    // from corrupting the store even if that ever changes.
    const QString storePath = historyStorePath();
    QVector<DownloadHistoryEntry> history = loadHistoryFrom( storePath );
    DownloadHistoryEntry entry;
    entry.finishedAtMs = QDateTime::currentMSecsSinceEpoch();
    entry.kind = QString::fromLatin1( kRestorePointKind );
    entry.status = status;
    entry.destinationDir = destinationDir;
    entry.manifestPath = manifestPath;
    entry.fileCount = fileCount;
    entry.totalBytes = totalBytes;
    entry.error = error;
    entry.assetIds = assetIds;
    history.prepend( entry );
    while ( history.size() > kMaxHistoryEntries )
        history.removeLast();
    return saveHistoryTo( storePath, history );
}

bool DownloadCenterWidget::openTargetForRow( int row )
{
    const DownloadHistoryEntry *entry = entryForRow( row );
    if ( !entry || entry->destinationDir.isEmpty() )
        return false;
    emit openTargetRequested( entry->destinationDir );
    // The row action is the dispatch; whether a desktop window actually
    // opens is platform behavior (headless/offscreen sessions have no
    // desktop service — the attempt stays best-effort and non-fatal).
    QDesktopServices::openUrl( QUrl::fromLocalFile( entry->destinationDir ) );
    return true;
}

bool DownloadCenterWidget::rerunRow( int row )
{
    const DownloadHistoryEntry *entry = entryForRow( row );
    if ( !entry || entry->assetIds.isEmpty() )
        return false;
    emit rerunRequested( entry->assetIds, entry->destinationDir );
    return true;
}

bool DownloadCenterWidget::copyManifestForRow( int row )
{
    const DownloadHistoryEntry *entry = entryForRow( row );
    if ( !entry || entry->manifestPath.isEmpty() )
        return false;
    QGuiApplication::clipboard()->setText( entry->manifestPath );
    emit manifestCopied( entry->manifestPath );
    return true;
}

void DownloadCenterWidget::setRestorePointsVisible( bool restorePoints )
{
    m_restoreMode = restorePoints;
    m_historyBtn->setChecked( !restorePoints );
    m_restoreBtn->setChecked( restorePoints );
    // Each view shows its own action set; the table is re-filtered.
    m_openBtn->setVisible( !restorePoints );
    m_rerunBtn->setVisible( !restorePoints );
    m_copyManifestBtn->setVisible( !restorePoints );
    m_verifyBtn->setVisible( restorePoints );
    m_reexportBtn->setVisible( restorePoints );
    m_cleanupBtn->setVisible( restorePoints );
    rebuildTable();
}

bool DownloadCenterWidget::verifyExportForRow( int row )
{
    const DownloadHistoryEntry *entry = entryForRow( row );
    if ( !entry || entry->manifestPath.isEmpty() )
    {
        m_actionStatus = tr( "No manifest recorded for this row — nothing to verify." );
        m_actionLabel->setText( m_actionStatus );
        return false;
    }
    // Widget-side bound before the core verifier (which slurps the whole
    // document, unbounded, on this GUI thread): regular non-symlink file,
    // ≤ 16 MiB — the same bound the store loader applies.
    const QFileInfo manifestInfo( entry->manifestPath );
    constexpr qint64 kMaxManifestBytes = 16 * 1024 * 1024;
    if ( !manifestInfo.isFile() || manifestInfo.isSymLink() ||
         manifestInfo.size() > kMaxManifestBytes )
    {
        m_actionStatus = tr( "Manifest is missing, not a regular file, or beyond the 16 MiB bound — refusing to verify." );
        m_actionLabel->setText( m_actionStatus );
        return false;
    }
    // The existing export verification chain (output_export): size + sha256
    // per ok entry, bare-filename manifest guard, split volumes included.
    const std::string verdict =
        sicnu::outputs::verifyExportedTree( entry->manifestPath.toStdString() );
    if ( verdict.empty() )
    {
        m_actionStatus = tr( "Verification passed: every file matches the manifest." );
        m_actionLabel->setText( m_actionStatus );
        return true;
    }
    m_actionStatus = tr( "Verification failed: %1" ).arg( QString::fromStdString( verdict ) );
    m_actionLabel->setText( m_actionStatus );
    return false;
}

bool DownloadCenterWidget::exportDirectoryIsFullyOurs( const QString &dir, QString *reason )
{
    const QFileInfo info( dir );
    if ( !info.isDir() )
    {
        if ( reason )
            *reason = QObject::tr( "destination is not a directory" );
        return false;
    }
    // A symlinked destination is never replaced in place — the link itself
    // may point anywhere (adversarial-review guard).
    if ( info.isSymLink() )
    {
        if ( reason )
            *reason = QObject::tr( "destination is a symbolic link" );
        return false;
    }
    const QJsonObject manifest = parseExportManifest( dir );
    if ( manifest.isEmpty() )
    {
        if ( reason )
            *reason = QObject::tr( "no readable sicnu.output-manifest/1 manifest.json" );
        return false;
    }
    // The manifest's recorded destination must agree (best-effort — a
    // moved/renamed tree reads as foreign and falls through to the sibling
    // path, never deleted).
    const QString recordedDestination =
        manifest.value( QStringLiteral( "destination" ) ).toString();
    if ( !recordedDestination.isEmpty() &&
         QFileInfo( recordedDestination ).canonicalFilePath() !=
             info.canonicalFilePath() )
    {
        if ( reason )
            *reason = QObject::tr( "manifest records a different destination" );
        return false;
    }
    // Every regular file under the dir must be manifest-declared; symlinks
    // count as foreign without being followed. QDir::Hidden is load-bearing:
    // without it dot-files (.DS_Store, editor lock files, user notes) would
    // bypass the guard here yet still be deleted by removeRecursively —
    // exactly the files the guard exists to protect.
    QDirIterator it( dir, QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot,
                     QDirIterator::Subdirectories );
    while ( it.hasNext() )
    {
        const QString path = it.next();
        const QFileInfo entryInfo( path );
        if ( entryInfo.isSymLink() )
        {
            if ( reason )
                *reason = QObject::tr( "symbolic link inside the export: %1" ).arg( path );
            return false;
        }
        if ( !entryInfo.isDir() )
        {
            // Relative to the EXPORT dir — QFileInfo::dir() is the PARENT
            // directory of @p dir, so a manifest inside a recorded
            // subdirectory read as "delivered/manifest.json", never matched
            // the bare "manifest.json" skip below, and every fully-ours
            // destination was classified foreign (the re-export
            // "replace in place" and staging-cleanup actions silently
            // degraded to the sibling path; surfaced by the same change's
            // regression tests once they ran). QDir(dir) resolves against
            // the export dir itself.
            const QString relative = QDir( dir ).relativeFilePath( path );
            if ( relative == QLatin1String( "manifest.json" ) )
                continue; // the manifest itself is ours
            if ( !manifestDeclares( manifest, relative ) )
            {
                if ( reason )
                    *reason = QObject::tr( "file outside the manifest: %1" ).arg( relative );
                return false;
            }
        }
    }
    return true;
}

bool DownloadCenterWidget::reexportForRow( int row )
{
    const DownloadHistoryEntry *entry = entryForRow( row );
    if ( !entry || entry->assetIds.isEmpty() )
    {
        m_actionStatus = tr( "This row has no recorded selection to re-export." );
        m_actionLabel->setText( m_actionStatus );
        return false;
    }
    if ( entry->destinationDir.isEmpty() )
    {
        m_actionStatus = tr( "This row has no recorded destination." );
        m_actionLabel->setText( m_actionStatus );
        return false;
    }
    if ( QFileInfo::exists( entry->destinationDir ) )
    {
        QString reason;
        if ( exportDirectoryIsFullyOurs( entry->destinationDir, &reason ) )
        {
            // 100% our export (manifest + every file declared): replace in
            // place so the re-export lands on the SAME path. Word the
            // message from the ACTUAL removal result — a partially-failed
            // removal leaves the dir in place and the dock would then
            // derive a sibling instead (review 2-12: never name the wrong
            // target).
            const bool removed = QDir( entry->destinationDir ).removeRecursively();
            if ( removed )
            {
                m_actionStatus = tr( "Re-exporting to the same destination: %1" )
                                     .arg( entry->destinationDir );
            }
            else
            {
                m_actionStatus =
                    tr( "Destination was not overwritten (%1); exporting to a new timestamped sibling instead." )
                        .arg( tr( "the old directory could not be fully removed" ) );
            }
        }
        else
        {
            // Foreign content: never overwrite — the dock's re-run handler
            // derives a fresh timestamped sibling for an existing target.
            m_actionStatus =
                tr( "Destination was not overwritten (%1); exporting to a new timestamped sibling instead." )
                    .arg( reason );
        }
    }
    else
    {
        m_actionStatus = tr( "Re-exporting to %1" ).arg( entry->destinationDir );
    }
    m_actionLabel->setText( m_actionStatus );
    emit rerunRequested( entry->assetIds, entry->destinationDir );
    return true;
}

int DownloadCenterWidget::cleanupStagingDirs( const QString &rootDir, QStringList *removed,
                                              QString *refusal )
{
    int removedCount = 0;
    const QFileInfo rootInfo( rootDir );
    if ( !rootInfo.isDir() )
    {
        if ( refusal )
            *refusal = QObject::tr( "Destination parent is not a directory — nothing was cleaned." );
        return 0;
    }
    bool sawCandidate = false;
    // Staging dirs are dot-prefixed → QDir::Hidden is REQUIRED for the
    // listing to see them on Unix (adversarial review 2-1). A candidate
    // modified within the freshness window is treated as an export that may
    // still be RUNNING (the staging manifest only appears at the very end,
    // so an active export is indistinguishable from crash residue): skip it
    // rather than pull the rug out from under a live export (review 2-4).
    constexpr int kMaxCandidates = 200;
    constexpr qint64 kActiveWindowMs = 10 * 60 * 1000;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    const QDir root( rootDir );
    const QFileInfoList candidates =
        root.entryInfoList( QStringList() << QStringLiteral( "%1*" ).arg( QLatin1String( kStagingPrefix ) ),
                            QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot, QDir::Name );
    int scanned = 0;
    for ( const QFileInfo &candidate : candidates )
    {
        if ( ++scanned > kMaxCandidates )
            break;
        if ( candidate.isSymLink() || !candidate.isDir() )
            continue;
        if ( !candidate.fileName().startsWith( QLatin1String( kStagingPrefix ) ) )
            continue; // paranoia: the wildcard already guarantees this
        sawCandidate = true;
        if ( nowMs - candidate.lastModified().toMSecsSinceEpoch() < kActiveWindowMs )
        {
            if ( refusal )
                *refusal = QObject::tr( "%1 was modified within the last 10 minutes — it may belong to a running export and was left untouched." )
                               .arg( candidate.absoluteFilePath() );
            continue;
        }
        // A staging dir WITH a manifest is only deletable when every file in
        // it is manifest-declared; one WITHOUT a manifest is crash residue —
        // the product's staging marker (this prefix exists nowhere else in
        // the product) is the judgment basis (GOAL 五期 default 2).
        if ( !parseExportManifest( candidate.absoluteFilePath() ).isEmpty() )
        {
            QString foreignReason;
            if ( !exportDirectoryIsFullyOurs( candidate.absoluteFilePath(), &foreignReason ) )
            {
                // Someone (or something) put undeclared content inside a
                // retained staging dir: never delete on a name match alone.
                if ( refusal )
                    *refusal = QObject::tr( "%1 holds files outside its export manifest (%2) — it was left untouched." )
                                   .arg( candidate.absoluteFilePath(), foreignReason );
                continue;
            }
        }
        if ( QDir( candidate.absoluteFilePath() ).removeRecursively() )
        {
            ++removedCount;
            if ( removed )
                removed->append( candidate.absoluteFilePath() );
        }
        else if ( refusal )
        {
            *refusal = QObject::tr( "Failed to remove %1" ).arg( candidate.absoluteFilePath() );
        }
    }
    if ( removedCount == 0 && refusal && refusal->isEmpty() )
    {
        // GOAL 五期 autonomy default 2: nothing with our manifest or staging
        // marker → refuse with the honest reason.
        *refusal = sawCandidate
                       ? QObject::tr( "No interrupted export directory qualified for cleanup." )
                       : QObject::tr( "This directory was not created by an export — nothing was cleaned." );
    }
    return removedCount;
}

bool DownloadCenterWidget::cleanupInterruptedForRow( int row )
{
    const DownloadHistoryEntry *entry = entryForRow( row );
    if ( !entry || entry->destinationDir.isEmpty() )
    {
        m_actionStatus = tr( "This row has no recorded destination to clean up against." );
        m_actionLabel->setText( m_actionStatus );
        return false;
    }
    const QString rootDir = QFileInfo( entry->destinationDir ).absolutePath();
    QStringList removed;
    QString refusal;
    const int count = cleanupStagingDirs( rootDir, &removed, &refusal );
    if ( count > 0 )
    {
        m_actionStatus = tr( "Cleaned %1 interrupted export director(y/ies)." ).arg( count );
        m_actionLabel->setText( m_actionStatus );
        return true;
    }
    m_actionStatus = refusal.isEmpty()
                         ? tr( "No interrupted export directory found." )
                         : refusal;
    m_actionLabel->setText( m_actionStatus );
    return false;
}

bool DownloadCenterWidget::reloadForTest()
{
    loadHistory();
    rebuildTable();
    return true;
}

void DownloadCenterWidget::showEvent( QShowEvent *event )
{
    // The export worker records restore points through the instance-free
    // path — reload on show instead of polling while hidden.
    QWidget::showEvent( event );
    loadHistory();
    rebuildTable();
}

void DownloadCenterWidget::onOpenTarget()
{
    openTargetForRow( m_table->currentRow() );
}

void DownloadCenterWidget::onRerun()
{
    rerunRow( m_table->currentRow() );
}

void DownloadCenterWidget::onCopyManifest()
{
    copyManifestForRow( m_table->currentRow() );
}

void DownloadCenterWidget::onVerifyExport()
{
    verifyExportForRow( m_table->currentRow() );
}

void DownloadCenterWidget::onReexport()
{
    reexportForRow( m_table->currentRow() );
}

void DownloadCenterWidget::onCleanupInterrupted()
{
    cleanupInterruptedForRow( m_table->currentRow() );
}

DownloadHistoryEntry *DownloadCenterWidget::entryForRow( int row )
{
    if ( row < 0 || row >= m_history.size() )
        return nullptr;
    return &m_history[row];
}

void DownloadCenterWidget::rebuildTable()
{
    // History view: plain export rows. Restore-point view: WP-B records.
    QVector<int> visibleRows;
    for ( int row = 0; row < m_history.size(); ++row )
    {
        const bool isRestorePoint = m_history.at( row ).kind == QLatin1String( kRestorePointKind );
        if ( isRestorePoint == m_restoreMode )
            visibleRows.append( row );
    }

    m_table->setRowCount( visibleRows.size() );
    for ( int row = 0; row < visibleRows.size(); ++row )
    {
        const DownloadHistoryEntry &entry = m_history.at( visibleRows.at( row ) );
        const QString time =
            QDateTime::fromMSecsSinceEpoch( entry.finishedAtMs ).toString( QStringLiteral( "yyyy-MM-dd HH:mm" ) );
        m_table->setItem( row, 0, new QTableWidgetItem( time ) );
        // Middle-truncate long destinations so narrow columns stay honest
        // about dropping content (never a silent cut).
        QString dest = entry.destinationDir;
        if ( dest.size() > 80 )
            dest = dest.left( 40 ) + QStringLiteral( "…" ) + dest.right( 39 );
        m_table->setItem( row, 1, new QTableWidgetItem( dest ) );
        m_table->setItem( row, 2, new QTableWidgetItem( QString::number( entry.fileCount ) ) );
        m_table->setItem( row, 3, new QTableWidgetItem( humanSize( entry.totalBytes ) ) );
        QString status = entry.status;
        if ( !entry.error.isEmpty() )
        {
            status += QStringLiteral( " — " ) + entry.error;
        }
        m_table->setItem( row, 4, new QTableWidgetItem( status ) );
    }
    m_summaryLabel->setText( m_restoreMode
                                 ? tr( "%1 restore point(s) recorded" ).arg( visibleRows.size() )
                                 : tr( "%1 exports recorded" ).arg( visibleRows.size() ) );
}

void DownloadCenterWidget::loadHistory()
{
    m_history = loadHistoryFrom( m_storePath );
}

bool DownloadCenterWidget::saveHistory()
{
    return saveHistoryTo( m_storePath, m_history );
}

} // namespace sicnu::agent
