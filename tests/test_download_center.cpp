// test_download_center.cpp — Outputs management phase-3 (GOAL 05 三期 /
// WP-D): the DownloadCenterWidget contract — history recording (time /
// destination / files / size / status), persistence round trip through
// sicnu.download-history/1 with the ≤ 500 rolling cap, the three row
// actions (open destination / re-run / copy manifest path) and the
// rerun-request signal payload the dock resolves against the live stores.
// Offscreen (QT_QPA_PLATFORM=offscreen is set by the test env); the widget
// needs no services — only its own store path (redirected via
// SICNU_DOWNLOAD_HISTORY into a per-test temp dir).
#include <catch2/catch_test_macros.hpp>

#include "agent/widgets/download_center_widget.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <cstdio>

using sicnu::agent::DownloadCenterWidget;
using sicnu::agent::DownloadHistoryEntry;

namespace
{

void ensureApp()
{
    static int argc = 1;
    static char name[] = "test_download_center";
    static char *argv[] = { name, nullptr };
    if ( !QApplication::instance() )
        new QApplication( argc, argv );
    QApplication::setOrganizationName( QStringLiteral( "sicnu-tests" ) );
    QApplication::setApplicationName( QStringLiteral( "download-center" ) );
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
    QString storePath() const { return m_dir.filePath( "history.json" ); }

  private:
    QTemporaryDir m_dir;
    QString m_saved;
};

} // namespace

TEST_CASE( "recordExport builds the history with the GOAL summary fields",
           "[agent][download_center]" )
{
    ensureApp();
    HistoryStoreScope scope;
    DownloadCenterWidget widget;

    QVERIFY( widget.historyForTest().isEmpty() );
    widget.recordExport( QStringLiteral( "/tmp/export-a" ), QStringLiteral( "/tmp/export-a/manifest.json" ),
                         3, 4096, false, { QStringLiteral( "asset-1" ), QStringLiteral( "asset-2" ) } );
    widget.recordExport( QStringLiteral( "/tmp/export-b" ), QStringLiteral( "/tmp/export-b/manifest.json" ),
                         1, 512, true, { QStringLiteral( "asset-3" ) } );

    const QVector<DownloadHistoryEntry> history = widget.historyForTest();
    REQUIRE( history.size() == 2 );
    // Newest first.
    REQUIRE( history[0].destinationDir == QStringLiteral( "/tmp/export-b" ) );
    REQUIRE( history[0].status == QStringLiteral( "partial" ) );
    REQUIRE( history[0].fileCount == 1 );
    REQUIRE( history[0].totalBytes == 512 );
    REQUIRE( history[0].assetIds == QStringList{ QStringLiteral( "asset-3" ) } );
    REQUIRE( history[0].manifestPath == QStringLiteral( "/tmp/export-b/manifest.json" ) );
    REQUIRE( history[1].status == QStringLiteral( "ok" ) );
    // The recorded timestamps are real epoch ms.
    REQUIRE( history[0].finishedAtMs <= QDateTime::currentMSecsSinceEpoch() );
    REQUIRE( history[0].finishedAtMs > QDateTime::currentMSecsSinceEpoch() - 60'000 );
}

TEST_CASE( "history persists as sicnu.download-history/1 and reloads",
           "[agent][download_center]" )
{
    ensureApp();
    HistoryStoreScope scope;
    {
        DownloadCenterWidget widget;
        widget.recordExport( QStringLiteral( "/tmp/export-a" ), QStringLiteral( "/tmp/export-a/manifest.json" ),
                             2, 2048, false, { QStringLiteral( "asset-1" ) } );
    }
    // The file carries the GOAL-mandated schema.
    QFile store( scope.storePath() );
    REQUIRE( store.open( QIODevice::ReadOnly ) );
    const QJsonObject root = QJsonDocument::fromJson( store.readAll() ).object();
    store.close();
    QCOMPARE( root.value( QStringLiteral( "schema" ) ).toString(),
              QStringLiteral( "sicnu.download-history/1" ) );
    REQUIRE( root.value( QStringLiteral( "entries" ) ).toArray().size() == 1 );

    // A fresh widget loads the persisted history (round trip).
    DownloadCenterWidget reloaded;
    REQUIRE( reloaded.reloadForTest() );
    REQUIRE( reloaded.historyForTest().size() == 1 );
    REQUIRE( reloaded.historyForTest()[0].destinationDir == QStringLiteral( "/tmp/export-a" ) );
    REQUIRE( reloaded.historyForTest()[0].assetIds == QStringList{ QStringLiteral( "asset-1" ) } );

    // The rolling cap keeps the newest 500.
    for ( int i = 0; i < 505; ++i )
    {
        reloaded.recordExport( QStringLiteral( "/tmp/roll-%1" ).arg( i ),
                               QStringLiteral( "/tmp/roll-%1/manifest.json" ).arg( i ),
                               1, 1, false, { QStringLiteral( "asset-roll" ) } );
    }
    REQUIRE( reloaded.historyForTest().size() == 500 );
    REQUIRE( reloaded.historyForTest()[0].destinationDir == QStringLiteral( "/tmp/roll-504" ) );
    DownloadCenterWidget capped;
    REQUIRE( capped.historyForTest().size() == 500 );
    REQUIRE( capped.historyForTest()[0].destinationDir == QStringLiteral( "/tmp/roll-504" ) );
}

TEST_CASE( "row actions open / request-rerun / copy with the recorded payload",
           "[agent][download_center]" )
{
    ensureApp();
    HistoryStoreScope scope;
    DownloadCenterWidget widget;
    widget.recordExport( QStringLiteral( "/tmp/export-a" ), QStringLiteral( "/tmp/export-a/manifest.json" ),
                         3, 4096, false, { QStringLiteral( "asset-1" ), QStringLiteral( "asset-2" ) } );
    widget.recordExport( QStringLiteral( "/tmp/export-b" ), QStringLiteral( "/tmp/export-b/manifest.json" ),
                         1, 512, true, { QStringLiteral( "asset-3" ) } );

    QSignalSpy opened( &widget, &DownloadCenterWidget::openTargetRequested );
    QSignalSpy rerun( &widget, &DownloadCenterWidget::rerunRequested );
    QSignalSpy copied( &widget, &DownloadCenterWidget::manifestCopied );
    REQUIRE( opened.isValid() );
    REQUIRE( rerun.isValid() );
    REQUIRE( copied.isValid() );

    // Row 0 = newest (export-b).
    REQUIRE( widget.openTargetForRow( 0 ) );
    REQUIRE( opened.count() == 1 );
    REQUIRE( opened.first().first().toString() == QStringLiteral( "/tmp/export-b" ) );

    REQUIRE( widget.rerunRow( 0 ) );
    REQUIRE( rerun.count() == 1 );
    REQUIRE( rerun.first().at( 0 ).toStringList() == QStringList{ QStringLiteral( "asset-3" ) } );
    REQUIRE( rerun.first().at( 1 ).toString() == QStringLiteral( "/tmp/export-b" ) );

    REQUIRE( widget.copyManifestForRow( 0 ) );
    REQUIRE( copied.count() == 1 );
    REQUIRE( copied.first().first().toString() == QStringLiteral( "/tmp/export-b/manifest.json" ) );
    REQUIRE( QGuiApplication::clipboard()->text() == QStringLiteral( "/tmp/export-b/manifest.json" ) );

    // Row 1 = export-a (two recorded assets ride the rerun request).
    REQUIRE( widget.rerunRow( 1 ) );
    REQUIRE( rerun.count() == 2 );
    REQUIRE( rerun.last().at( 0 ).toStringList() ==
             QStringList{ QStringLiteral( "asset-1" ), QStringLiteral( "asset-2" ) } );

    // Out-of-range rows are honest refusals, never crashes.
    QVERIFY( !widget.openTargetForRow( 7 ) );
    QVERIFY( !widget.rerunRow( -1 ) );
    QVERIFY( !widget.copyManifestForRow( 99 ) );
    REQUIRE( opened.count() == 1 );
    REQUIRE( rerun.count() == 2 );
    REQUIRE( copied.count() == 1 );
}
