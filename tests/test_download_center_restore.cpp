// test_download_center_restore.cpp — Outputs phase-5 (GOAL 05 五期 /
// WP-B + WP-C): the restore-point contract.
//
// Part 1 (WP-B, gate 3): the export core's restore-point hook fires at the
// three time points for the three endings — completed (ok), interrupted
// (failed) and interrupted (cancelled, split staging retained) — and the
// instance-free recorder lands them in the sicnu.download-history/1 store
// as `kind: restore-point` rows (backward-compatible store).
//
// Part 2 (WP-C, gate 4): the restore-point view actions — verify an
// existing export against its manifest (pass + missing-file failure),
// re-export to the same destination (never over foreign files; in-place
// only for a fully-ours directory) and cleanup of interrupted export
// staging directories (`.exp-rs-export-` marker only; foreign directories
// refused).
//
// Offscreen (QT_QPA_PLATFORM=offscreen from the test env); the store is
// redirected via SICNU_DOWNLOAD_HISTORY into a per-test temp dir.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "agent/widgets/download_center_widget.h"
#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <atomic>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using sicnu::agent::DownloadCenterWidget;
using sicnu::outputs::ExportOptions;
using sicnu::outputs::ExportResult;
using sicnu::outputs::OutputRecord;
using sicnu::outputs::RestorePointEvent;
using Catch::Matchers::ContainsSubstring;

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_download_center_restore";
    static char *argv[] = { name, nullptr };
    if ( !QApplication::instance() )
        new QApplication( argc, argv );
    QApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QApplication::setApplicationName( QStringLiteral( "download-center-restore" ) );
}

/// Redirects the persisted store into a fresh temp dir for the test.
class HistoryStoreScope
{
  public:
    HistoryStoreScope()
    {
        REQUIRE( m_dir.isValid() );
        m_saved = qEnvironmentVariable( "SICNU_DOWNLOAD_HISTORY" );
        qputenv( "SICNU_DOWNLOAD_HISTORY", m_dir.filePath( "history.json" ).toUtf8() );
    }
    ~HistoryStoreScope()
    {
        if ( m_saved.isEmpty() )
            qunsetenv( "SICNU_DOWNLOAD_HISTORY" );
        else
            qputenv( "SICNU_DOWNLOAD_HISTORY", m_saved.toUtf8() );
    }
    QString storePath() const { return m_dir.filePath( QStringLiteral( "history.json" ) ); }

  private:
    QTemporaryDir m_dir;
    QString m_saved;
};

void writeFile( const QString &path, const QByteArray &content )
{
    QFile file( path );
    REQUIRE( file.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    file.write( content );
    file.close();
}

OutputRecord makeRecord( const QString &path, const QString &assetId, qint64 size )
{
    OutputRecord record;
    record.executionId = "task-1";
    record.assetId = assetId.toStdString();
    record.path = path.toStdString();
    record.displayName = assetId.toStdString();
    record.kind = "raster";
    record.state = sicnu::outputs::OutputState::Committed;
    record.sizeBytes = size;
    record.completedAtMs = 1700000000000LL;
    return record;
}

/// Reads the persisted store back through the widget's own loader path.
QJsonArray readStoreEntries( const QString &storePath )
{
    QFile file( storePath );
    if ( !file.open( QIODevice::ReadOnly ) )
        return {};
    return QJsonDocument::fromJson( file.readAll() ).object()
        .value( QStringLiteral( "entries" ) )
        .toArray();
}

/// One exported row's `kind` values in the store.
QStringList storeKinds( const QString &storePath )
{
    QStringList kinds;
    for ( const QJsonValue &value : readStoreEntries( storePath ) )
        kinds << value.toObject().value( QStringLiteral( "kind" ) ).toString();
    return kinds;
}

/// Writes a manifest (sicnu.output-manifest/1) declaring each file in @p dir
/// with its real size + sha256 — the same shape the export core produces.
void writeManifest( const QString &dir, const QStringList &files )
{
    QJsonArray entries;
    for ( const QString &name : files )
    {
        const QString path = dir + QStringLiteral( "/" ) + name;
        QJsonObject row;
        row.insert( QStringLiteral( "assetId" ), name );
        row.insert( QStringLiteral( "executionId" ), QStringLiteral( "task-1" ) );
        row.insert( QStringLiteral( "file" ), name );
        row.insert( QStringLiteral( "sourcePath" ), path );
        row.insert( QStringLiteral( "bytes" ), static_cast<double>( QFileInfo( path ).size() ) );
        row.insert( QStringLiteral( "sha256" ),
                    QString::fromStdString( sicnu::outputs::sha256HexFile( path.toStdString() ) ) );
        row.insert( QStringLiteral( "status" ), QStringLiteral( "ok" ) );
        entries.append( row );
    }
    QJsonObject root;
    root.insert( QStringLiteral( "schema" ), QStringLiteral( "sicnu.output-manifest/1" ) );
    root.insert( QStringLiteral( "destination" ), dir );
    root.insert( QStringLiteral( "entries" ), entries );
    writeFile( dir + QStringLiteral( "/manifest.json" ),
               QJsonDocument( root ).toJson( QJsonDocument::Compact ) );
}

/// Ages a directory's mtime beyond the cleanup freshness window (a
/// just-created staging dir reads as a possibly-RUNNING export and must be
/// skipped — adversarial review 2-4; the Qt-free harness has no running
/// export, so tests age their residue explicitly).
void ageDir( const QString &path )
{
    std::error_code ec;
    fs::last_write_time( path.toStdString(),
                         fs::file_time_type::clock::now() - std::chrono::hours( 24 ), ec );
    REQUIRE_FALSE( ec );
}

} // namespace

TEST_CASE( "restore-point hook fires for completed, failed and cancelled exports",
           "[download_center_restore][restore_hook]" )
{
    HistoryStoreScope store;

    QTemporaryDir src;
    REQUIRE( src.isValid() );
    writeFile( src.filePath( "a.tif" ), QByteArray( 120, 'A' ) );
    std::vector<sicnu::outputs::OutputRecord> records;
    records.push_back( makeRecord( src.filePath( "a.tif" ), QStringLiteral( "asset-a" ), 120 ) );

    SECTION( "completed export records running + ok" )
    {
        QTemporaryDir destRoot;
        REQUIRE( destRoot.isValid() );
        const QString dest = destRoot.filePath( QStringLiteral( "delivered" ) );
        std::vector<RestorePointEvent> events;
        ExportOptions options;
        options.onRestorePoint = [&]( const RestorePointEvent &event ) { events.push_back( event ); };
        const ExportResult result = sicnu::outputs::exportOutputsToDirectory(
            records, dest.toStdString(), options );
        REQUIRE( result.status == sicnu::outputs::ExportStatus::Success );
        REQUIRE( events.size() == 2 );
        REQUIRE( events[0].phase == RestorePointEvent::Phase::Started );
        REQUIRE( events[0].status == "running" );
        REQUIRE( events[0].destinationDir == dest.toStdString() );
        REQUIRE( events[1].phase == RestorePointEvent::Phase::Completed );
        REQUIRE( events[1].status == "ok" );
        REQUIRE( events[1].manifestPath == result.manifestPath );
        REQUIRE( events[1].fileCount == 1 );
        // The instance-free recorder turns the ending into a store row with
        // kind: restore-point (and plain rows keep no kind — backward compat).
        REQUIRE( DownloadCenterWidget::appendRestorePointRecord(
            QString::fromStdString( events[1].status ), dest,
            QString::fromStdString( events[1].manifestPath ), events[1].fileCount,
            events[1].totalBytes, QString(), QStringList{ QStringLiteral( "asset-a" ) } ) );
        const QStringList kinds = storeKinds( store.storePath() );
        REQUIRE( kinds.size() == 1 );
        REQUIRE( kinds.first() == QLatin1String( "restore-point" ) );
        const QJsonObject row =
            readStoreEntries( store.storePath() ).first().toObject();
        REQUIRE( row.value( QStringLiteral( "status" ) ).toString() == QLatin1String( "ok" ) );
        REQUIRE( row.value( QStringLiteral( "manifestPath" ) ).toString() == dest + QStringLiteral( "/manifest.json" ) );
    }

    SECTION( "failed export (destination already exists) records failed" )
    {
        QTemporaryDir destRoot;
        REQUIRE( destRoot.isValid() );
        const QString dest = destRoot.filePath( QStringLiteral( "taken" ) );
        REQUIRE( QDir().mkpath( dest ) );
        std::vector<RestorePointEvent> events;
        ExportOptions options;
        options.onRestorePoint = [&]( const RestorePointEvent &event ) { events.push_back( event ); };
        const ExportResult result =
            sicnu::outputs::exportOutputsToDirectory( records, dest.toStdString(), options );
        REQUIRE( result.status == sicnu::outputs::ExportStatus::InvalidDestination );
        REQUIRE( events.size() == 2 );
        REQUIRE( events[1].phase == RestorePointEvent::Phase::Interrupted );
        REQUIRE( events[1].status == "failed" );
        REQUIRE( events[1].manifestPath.empty() );
        REQUIRE( DownloadCenterWidget::appendRestorePointRecord(
            QString::fromStdString( events[1].status ), dest, QString(), 0, 0,
            QString::fromStdString( events[1].error ), QStringList{ QStringLiteral( "asset-a" ) } ) );
        const QJsonObject row = readStoreEntries( store.storePath() ).first().toObject();
        REQUIRE( row.value( QStringLiteral( "status" ) ).toString() == QLatin1String( "failed" ) );
        REQUIRE( row.value( QStringLiteral( "kind" ) ).toString() == QLatin1String( "restore-point" ) );
    }

    SECTION( "cancelled split export records cancelled and keeps the staging dir" )
    {
        QTemporaryDir destRoot;
        REQUIRE( destRoot.isValid() );
        const QString dest = destRoot.filePath( QStringLiteral( "split-delivery" ) );
        std::vector<RestorePointEvent> events;
        ExportOptions options;
        options.splitSizeBytes = 32;
        std::atomic<int> stopAfter{ 1 }; // let volume 1 finish, stop before 2
        options.shouldStop = [&stopAfter]() {
            return stopAfter.fetch_sub( 1 ) <= 0;
        };
        options.onRestorePoint = [&]( const RestorePointEvent &event ) { events.push_back( event ); };
        const ExportResult result =
            sicnu::outputs::exportOutputsToDirectory( records, dest.toStdString(), options );
        REQUIRE( result.status == sicnu::outputs::ExportStatus::Partial );
        REQUIRE( result.error == "cancelled" );
        REQUIRE( events.size() == 2 );
        REQUIRE( events[1].phase == RestorePointEvent::Phase::Interrupted );
        REQUIRE( events[1].status == "cancelled" );
        // The retained staging manifest is the resumable handle.
        REQUIRE( QString::fromStdString( events[1].manifestPath ).contains( QStringLiteral( ".exp-rs-export-" ) ) );
        REQUIRE( QFile::exists( QString::fromStdString( events[1].manifestPath ) ) );
        REQUIRE_FALSE( QFile::exists( dest ) ); // never published
    }
}

TEST_CASE( "restore-point view filters rows and keeps the plain history intact",
           "[download_center_restore][view]" )
{
    ensureApp();
    HistoryStoreScope store;

    DownloadCenterWidget widget;
    widget.recordExport( QStringLiteral( "/tmp/plain-export" ), QStringLiteral( "/tmp/plain-export/manifest.json" ),
                         3, 900, false, QStringList{ QStringLiteral( "asset-x" ) } );
    widget.recordRestorePoint( QStringLiteral( "running" ), QStringLiteral( "/tmp/live-export" ),
                               QString(), 0, 0, QString(), QStringList{ QStringLiteral( "asset-y" ) } );
    widget.recordRestorePoint( QStringLiteral( "cancelled" ), QStringLiteral( "/tmp/interrupted" ),
                               QStringLiteral( "/tmp/.exp-rs-export-interrupted/manifest.json" ),
                               1, 120, QStringLiteral( "cancelled" ),
                               QStringList{ QStringLiteral( "asset-y" ) } );

    widget.setRestorePointsVisible( true );
    REQUIRE( widget.restorePointsVisibleForTest() );
    // Restore view shows ONLY restore-point rows (newest first).
    QVector<sicnu::agent::DownloadHistoryEntry> history = widget.historyForTest();
    REQUIRE( history.size() == 3 );
    REQUIRE( history[0].status == QLatin1String( "cancelled" ) );

    widget.setRestorePointsVisible( false );
    REQUIRE_FALSE( widget.restorePointsVisibleForTest() );

    // Round trip: the persisted store carries the additive fields and the
    // widget reloads them with kind intact (backward-compatible doc).
    widget.reloadForTest();
    history = widget.historyForTest();
    REQUIRE( history.size() == 3 );
    REQUIRE( history[0].kind == QLatin1String( "restore-point" ) );
    REQUIRE( history[2].kind.isEmpty() ); // plain export row: no kind key
}

TEST_CASE( "verify action answers pass and missing-file verdicts",
           "[download_center_restore][verify]" )
{
    ensureApp();
    HistoryStoreScope store;

    QTemporaryDir exportDir;
    REQUIRE( exportDir.isValid() );
    const QString dir = exportDir.filePath( QStringLiteral( "delivered" ) );
    REQUIRE( QDir().mkpath( dir ) );
    writeFile( dir + QStringLiteral( "/a.tif" ), QByteArray( 64, 'Z' ) );
    writeManifest( dir, QStringList{ QStringLiteral( "a.tif" ) } );

    DownloadCenterWidget widget;
    widget.recordRestorePoint( QStringLiteral( "ok" ), dir, dir + QStringLiteral( "/manifest.json" ),
                               1, 64, QString(), QStringList{ QStringLiteral( "asset-a" ) } );
    widget.setRestorePointsVisible( true );

    SECTION( "intact export verifies" )
    {
        REQUIRE( widget.verifyExportForRow( 0 ) );
        REQUIRE( widget.actionStatusForTest().contains( QStringLiteral( "passed" ), Qt::CaseInsensitive ) );
    }

    SECTION( "missing file is reported as a failed verification" )
    {
        REQUIRE( QFile::remove( dir + QStringLiteral( "/a.tif" ) ) );
        REQUIRE_FALSE( widget.verifyExportForRow( 0 ) );
        REQUIRE( widget.actionStatusForTest().contains( QStringLiteral( "failed" ), Qt::CaseInsensitive ) );
    }

    SECTION( "a row without a manifest refuses honestly" )
    {
        widget.recordRestorePoint( QStringLiteral( "failed" ), dir, QString(), 0, 0,
                                   QStringLiteral( "destination already exists" ), {} );
        widget.reloadForTest();
        REQUIRE_FALSE( widget.verifyExportForRow( 0 ) );
        REQUIRE( widget.actionStatusForTest().contains( QStringLiteral( "manifest" ), Qt::CaseInsensitive ) );
    }
}

TEST_CASE( "re-export never overwrites foreign files and replaces only fully-ours directories",
           "[download_center_restore][reexport]" )
{
    ensureApp();
    HistoryStoreScope store;

    QTemporaryDir root;
    REQUIRE( root.isValid() );
    const QString dir = root.filePath( QStringLiteral( "delivered" ) );

    DownloadCenterWidget widget;
    const QStringList assetIds{ QStringLiteral( "asset-a" ) };

    SECTION( "foreign file in the destination: no overwrite, sibling path requested" )
    {
        REQUIRE( QDir().mkpath( dir ) );
        writeFile( dir + QStringLiteral( "/a.tif" ), QByteArray( 64, 'Z' ) );
        writeManifest( dir, QStringList{ QStringLiteral( "a.tif" ) } );
        writeFile( dir + QStringLiteral( "/user-note.txt" ), "mine" );
        widget.recordRestorePoint( QStringLiteral( "ok" ), dir,
                                   dir + QStringLiteral( "/manifest.json" ), 1, 64, QString(),
                                   assetIds );
        widget.setRestorePointsVisible( true );
        QSignalSpy rerun( &widget, &DownloadCenterWidget::rerunRequested );
        REQUIRE( widget.reexportForRow( 0 ) );
        REQUIRE( rerun.count() == 1 );
        // The recorded destination rides unchanged — the dock derives the
        // timestamped sibling for an existing target.
        REQUIRE( rerun.at( 0 ).at( 1 ).toString() == dir );
        // Nothing was deleted.
        REQUIRE( QFile::exists( dir + QStringLiteral( "/user-note.txt" ) ) );
        REQUIRE( QFile::exists( dir + QStringLiteral( "/a.tif" ) ) );
        REQUIRE( widget.actionStatusForTest().contains( QStringLiteral( "not overwritten" ), Qt::CaseInsensitive ) );
    }

    SECTION( "fully-ours destination: replaced in place" )
    {
        REQUIRE( QDir().mkpath( dir ) );
        writeFile( dir + QStringLiteral( "/a.tif" ), QByteArray( 64, 'Z' ) );
        writeManifest( dir, QStringList{ QStringLiteral( "a.tif" ) } );
        widget.recordRestorePoint( QStringLiteral( "ok" ), dir,
                                   dir + QStringLiteral( "/manifest.json" ), 1, 64, QString(),
                                   assetIds );
        widget.setRestorePointsVisible( true );
        QSignalSpy rerun( &widget, &DownloadCenterWidget::rerunRequested );
        REQUIRE( widget.reexportForRow( 0 ) );
        REQUIRE( rerun.count() == 1 );
        REQUIRE( rerun.at( 0 ).at( 1 ).toString() == dir );
        REQUIRE_FALSE( QFileInfo::exists( dir ) ); // the old tree is gone
        REQUIRE( widget.actionStatusForTest().contains( QStringLiteral( "same destination" ), Qt::CaseInsensitive ) );
    }

    SECTION( "symlinked destination is never replaced in place" )
    {
        REQUIRE( QDir().mkpath( dir ) );
        writeFile( dir + QStringLiteral( "/a.tif" ), QByteArray( 64, 'Z' ) );
        writeManifest( dir, QStringList{ QStringLiteral( "a.tif" ) } );
        const QString linkPath = root.filePath( QStringLiteral( "linked" ) );
        REQUIRE( QFile::link( dir, linkPath ) );
        widget.recordRestorePoint( QStringLiteral( "ok" ), linkPath,
                                   linkPath + QStringLiteral( "/manifest.json" ), 1, 64, QString(),
                                   assetIds );
        widget.setRestorePointsVisible( true );
        QSignalSpy rerun( &widget, &DownloadCenterWidget::rerunRequested );
        REQUIRE( widget.reexportForRow( 0 ) );
        REQUIRE( rerun.count() == 1 );
        REQUIRE( QFile::exists( linkPath ) ); // the link survives
        REQUIRE( widget.actionStatusForTest().contains( QStringLiteral( "not overwritten" ), Qt::CaseInsensitive ) );
    }
}

TEST_CASE( "cleanup removes only product-marked staging directories",
           "[download_center_restore][cleanup]" )
{
    ensureApp();
    HistoryStoreScope store;

    QTemporaryDir root;
    REQUIRE( root.isValid() );
    const QString parent = root.filePath( QStringLiteral( "exports" ) );
    REQUIRE( QDir().mkpath( parent ) );

    DownloadCenterWidget widget;

    SECTION( "retained (manifest-bearing) staging dirs are removed by the row action" )
    {
        const QString staging = parent + QStringLiteral( "/.exp-rs-export-delivered" );
        REQUIRE( QDir().mkpath( staging ) );
        writeFile( staging + QStringLiteral( "/a.tif" ), QByteArray( 64, 'Z' ) );
        writeManifest( staging, QStringList{ QStringLiteral( "a.tif" ) } );
        const QString staging2 = parent + QStringLiteral( "/.exp-rs-export-second" );
        REQUIRE( QDir().mkpath( staging2 ) );
        writeFile( staging2 + QStringLiteral( "/part000.bin" ), QByteArray( 16, 'x' ) );
        ageDir( staging );
        ageDir( staging2 );
        REQUIRE( QDir().mkpath( parent + QStringLiteral( "/delivered-nosuch" ) ) );
        widget.recordRestorePoint( QStringLiteral( "cancelled" ), parent + QStringLiteral( "/delivered-nosuch" ),
                                   staging + QStringLiteral( "/manifest.json" ), 1, 64, QString(),
                                   QStringList{ QStringLiteral( "asset-a" ) } );
        widget.setRestorePointsVisible( true );
        REQUIRE( widget.cleanupInterruptedForRow( 0 ) );
        REQUIRE_FALSE( QFileInfo::exists( staging ) );
        REQUIRE_FALSE( QFileInfo::exists( staging2 ) );
        REQUIRE( QFileInfo::exists( parent + QStringLiteral( "/delivered-nosuch" ) ) );
        QStringList removed;
        REQUIRE( DownloadCenterWidget::cleanupStagingDirs( parent, &removed, nullptr ) == 0 );
    }

    SECTION( "a foreign directory (no marker, no manifest) is refused" )
    {
        const QString foreign = parent + QStringLiteral( "/my-precious-notes" );
        REQUIRE( QDir().mkpath( foreign ) );
        writeFile( foreign + QStringLiteral( "/keep.txt" ), "mine" );
        QStringList removed;
        QString refusal;
        REQUIRE( DownloadCenterWidget::cleanupStagingDirs( parent, &removed, &refusal ) == 0 );
        REQUIRE( removed.isEmpty() );
        REQUIRE( refusal.contains( QStringLiteral( "not created by an export" ), Qt::CaseInsensitive ) );
        REQUIRE( QFile::exists( foreign + QStringLiteral( "/keep.txt" ) ) );
    }

    SECTION( "a marker dir with foreign content is left untouched" )
    {
        const QString staging = parent + QStringLiteral( "/.exp-rs-export-weird" );
        REQUIRE( QDir().mkpath( staging ) );
        writeFile( staging + QStringLiteral( "/a.tif" ), QByteArray( 64, 'Z' ) );
        writeManifest( staging, QStringList{ QStringLiteral( "a.tif" ) } );
        writeFile( staging + QStringLiteral( "/user-file.txt" ), "mine" );
        ageDir( staging );
        QStringList removed;
        QString refusal;
        REQUIRE( DownloadCenterWidget::cleanupStagingDirs( parent, &removed, &refusal ) == 0 );
        REQUIRE( QFile::exists( staging + QStringLiteral( "/user-file.txt" ) ) );
        REQUIRE( refusal.contains( QStringLiteral( "left untouched" ), Qt::CaseInsensitive ) );
    }

    SECTION( "a fresh (possibly running) staging dir is left untouched" )
    {
        const QString staging = parent + QStringLiteral( "/.exp-rs-export-just-started" );
        REQUIRE( QDir().mkpath( staging ) );
        writeFile( staging + QStringLiteral( "/part000.bin" ), QByteArray( 16, 'x' ) );
        // NOT aged: mtime within the freshness window = possibly a running export.
        QStringList removed;
        QString refusal;
        REQUIRE( DownloadCenterWidget::cleanupStagingDirs( parent, &removed, &refusal ) == 0 );
        REQUIRE( QFileInfo::exists( staging ) );
        REQUIRE( refusal.contains( QStringLiteral( "10 minutes" ) ) );
    }

    SECTION( "a hidden foreign file defeats the manifest guard (review 2-2)" )
    {
        const QString ours = parent + QStringLiteral( "/.exp-rs-export-hiding" );
        REQUIRE( QDir().mkpath( ours ) );
        writeFile( ours + QStringLiteral( "/a.tif" ), QByteArray( 64, 'Z' ) );
        writeManifest( ours, QStringList{ QStringLiteral( "a.tif" ) } );
        writeFile( ours + QStringLiteral( "/.user-notes" ), "mine" );
        QString reason;
        REQUIRE_FALSE( DownloadCenterWidget::exportDirectoryIsFullyOurs( ours, &reason ) );
        REQUIRE( reason.contains( QStringLiteral( "outside the manifest" ) ) );
        QStringList removed;
        REQUIRE( DownloadCenterWidget::cleanupStagingDirs( parent, &removed, nullptr ) == 0 );
        REQUIRE( QFile::exists( ours + QStringLiteral( "/.user-notes" ) ) );
    }

    SECTION( "crash residue (staging marker, no manifest) is removed" )
    {
        const QString staging = parent + QStringLiteral( "/.exp-rs-export-crashed" );
        REQUIRE( QDir().mkpath( staging ) );
        writeFile( staging + QStringLiteral( "/part000.bin" ), QByteArray( 16, 'x' ) );
        ageDir( staging );
        QStringList removed;
        const int count = DownloadCenterWidget::cleanupStagingDirs( parent, &removed, nullptr );
        REQUIRE( count == 1 );
        REQUIRE_FALSE( QFileInfo::exists( staging ) );
    }
}

TEST_CASE( "worker-persisted restore-point rows survive a subsequent recordExport (review 2-3)",
           "[download_center_restore][recorder]" )
{
    ensureApp();
    HistoryStoreScope store;

    DownloadCenterWidget widget;
    widget.recordExport( QStringLiteral( "/tmp/old-export" ), QStringLiteral( "/tmp/old-export/manifest.json" ),
                         1, 10, false, QStringList{ QStringLiteral( "asset-old" ) } );
    // The export worker (static path) appends its two rows AFTER the plain
    // row was recorded — the in-memory list is now stale by two rows.
    REQUIRE( DownloadCenterWidget::appendRestorePointRecord(
        QStringLiteral( "running" ), QStringLiteral( "/tmp/new-export" ), QString(), 0, 0,
        QString(), QStringList{ QStringLiteral( "asset-new" ) } ) );
    REQUIRE( DownloadCenterWidget::appendRestorePointRecord(
        QStringLiteral( "ok" ), QStringLiteral( "/tmp/new-export" ),
        QStringLiteral( "/tmp/new-export/manifest.json" ), 1, 10, QString(),
        QStringList{ QStringLiteral( "asset-new" ) } ) );
    // The finished-export callback must NOT save the stale list over them.
    widget.recordExport( QStringLiteral( "/tmp/new-export" ), QStringLiteral( "/tmp/new-export/manifest.json" ),
                         1, 10, false, QStringList{ QStringLiteral( "asset-new" ) } );
    widget.reloadForTest();

    const QVector<sicnu::agent::DownloadHistoryEntry> history = widget.historyForTest();
    REQUIRE( history.size() == 4 );
    int restorePoints = 0;
    int plain = 0;
    for ( const auto &entry : history )
        ( entry.kind == QLatin1String( "restore-point" ) ? restorePoints : plain )++;
    REQUIRE( restorePoints == 2 );
    REQUIRE( plain == 2 );
    // Store round trip keeps every row's kind.
    const QStringList kinds = storeKinds( store.storePath() );
    REQUIRE( kinds.size() == 4 );
    REQUIRE( kinds.count( QLatin1String( "restore-point" ) ) == 2 );
}

