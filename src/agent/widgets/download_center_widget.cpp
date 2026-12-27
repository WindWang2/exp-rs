// download_center_widget.cpp — see download_center_widget.h for the contract.
#include "agent/widgets/download_center_widget.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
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
/// Rolling cap (GOAL 三期 autonomy default 1): newest 500 entries survive.
inline constexpr int kMaxHistoryEntries = 500;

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
    return row;
}

} // namespace

DownloadCenterWidget::DownloadCenterWidget( QWidget *parent )
    : QWidget( parent )
{
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 4, 4, 4, 4 );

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

    connect( m_openBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onOpenTarget );
    connect( m_rerunBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onRerun );
    connect( m_copyManifestBtn, &QPushButton::clicked, this, &DownloadCenterWidget::onCopyManifest );

    m_storePath = historyStorePath();
    loadHistory();
    rebuildTable();
}

void DownloadCenterWidget::recordExport( const QString &destinationDir, const QString &manifestPath,
                                         int fileCount, qint64 totalBytes, bool partial,
                                         const QStringList &assetIds )
{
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

bool DownloadCenterWidget::reloadForTest()
{
    loadHistory();
    rebuildTable();
    return true;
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

DownloadHistoryEntry *DownloadCenterWidget::entryForRow( int row )
{
    if ( row < 0 || row >= m_history.size() )
        return nullptr;
    return &m_history[row];
}

void DownloadCenterWidget::rebuildTable()
{
    m_table->setRowCount( m_history.size() );
    for ( int row = 0; row < m_history.size(); ++row )
    {
        const DownloadHistoryEntry &entry = m_history.at( row );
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
        m_table->setItem( row, 4, new QTableWidgetItem( entry.status ) );
    }
    m_summaryLabel->setText( tr( "%1 exports recorded" ).arg( m_history.size() ) );
}

void DownloadCenterWidget::loadHistory()
{
    m_history.clear();
    QFile file( m_storePath );
    if ( !file.open( QIODevice::ReadOnly ) )
        return; // no history yet — a fresh store, not an error
    // the store path is user-overridable — a corrupted/replaced/redirected
    // file must not be slurped unbounded into memory
    constexpr qint64 kMaxHistoryBytes = 16 * 1024 * 1024;
    if ( file.size() > kMaxHistoryBytes )
        return;
    const QJsonDocument doc = QJsonDocument::fromJson( file.readAll() );
    file.close();
    const QJsonObject root = doc.object();
    if ( root.value( QStringLiteral( "schema" ) ).toString() != QLatin1String( kDownloadHistorySchema ) )
        return; // foreign schema: fail closed to an empty history
    const QJsonArray rows = root.value( QStringLiteral( "entries" ) ).toArray();
    for ( const QJsonValue &value : rows )
        m_history << entryFromJson( value.toObject() );
    while ( m_history.size() > kMaxHistoryEntries )
        m_history.removeLast();
}

bool DownloadCenterWidget::saveHistory()
{
    if ( m_storePath.isEmpty() )
        return false;
    QDir().mkpath( QFileInfo( m_storePath ).absolutePath() );
    QJsonObject root;
    root.insert( QStringLiteral( "schema" ), QString::fromLatin1( kDownloadHistorySchema ) );
    root.insert( QStringLiteral( "savedAtMs" ), static_cast<double>( QDateTime::currentMSecsSinceEpoch() ) );
    QJsonArray rows;
    for ( const DownloadHistoryEntry &entry : m_history )
        rows.append( entryToJson( entry ) );
    root.insert( QStringLiteral( "entries" ), rows );
    QSaveFile file( m_storePath );
    if ( !file.open( QIODevice::WriteOnly ) )
        return false;
    file.write( QJsonDocument( root ).toJson( QJsonDocument::Compact ) );
    return file.commit();
}

} // namespace sicnu::agent
