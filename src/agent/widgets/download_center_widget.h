// download_center_widget.h — Dock download center (Outputs management
// phase-3, GOAL 05 三期 / WP-D). Persistent export history: one row per
// completed export (time / destination / file count / size / status) with
// open-destination, re-run and copy-manifest-path actions. History
// persists as `sicnu.download-history/1` (rolling ≤ 500 entries) in the
// user's app-data dir; recording is event-driven — the results panel's
// exportRecorded signal feeds recordExport() (GOAL default 4), never
// polled.
#pragma once

#include <QWidget>

#include <QString>
#include <QStringList>
#include <QVector>

class QLabel;
class QPushButton;
class QTableWidget;

namespace sicnu::agent
{

/// One persisted history row (sicnu.download-history/1 entry).
struct DownloadHistoryEntry
{
    qint64 finishedAtMs = 0;
    QString destinationDir;
    QString manifestPath;
    int fileCount = 0;
    qint64 totalBytes = 0;
    /// "ok" | "partial"
    QString status;
    /// Asset ids of the exported selection — the re-run input.
    QStringList assetIds;
};

class DownloadCenterWidget : public QWidget
{
    Q_OBJECT

  public:
    explicit DownloadCenterWidget( QWidget *parent = nullptr );

    /// Records one completed export (event source: the results panel's
    /// exportRecorded). Prepends the row, rolls the persisted history to
    /// the ≤ 500 cap and saves. Failed exports (no destination) are never
    /// recorded — the caller only fires this on the success/partial path.
    void recordExport( const QString &destinationDir, const QString &manifestPath,
                       int fileCount, qint64 totalBytes, bool partial,
                       const QStringList &assetIds );

    /// Test seam: the live history (newest first).
    QVector<DownloadHistoryEntry> historyForTest() const { return m_history; }

    /// Test/action seam: the three row actions, exposed for offscreen tests
    /// (the buttons call the same methods).
    bool openTargetForRow( int row );
    bool rerunRow( int row );
    bool copyManifestForRow( int row );

    /// Test seam: reloads from the persisted store (round-trip check).
    bool reloadForTest();

  signals:
    /// Open destination: the default action opens the folder via
    /// QDesktopServices; the signal lets the shell observe/log it.
    void openTargetRequested( const QString &destinationDir );
    /// Re-run: the dock owns the record-resolution context, so the widget
    /// only requests — the dock resolves assetIds → records and starts the
    /// export again (same async path as the panel).
    void rerunRequested( const QStringList &assetIds, const QString &destinationDir );
    /// Copy manifest path: the default action writes the clipboard.
    void manifestCopied( const QString &manifestPath );

  private slots:
    void onOpenTarget();
    void onRerun();
    void onCopyManifest();

  private:
    void loadHistory();
    bool saveHistory();
    DownloadHistoryEntry *entryForRow( int row );
    void rebuildTable();

    QTableWidget *m_table = nullptr;
    QPushButton *m_openBtn = nullptr;
    QPushButton *m_rerunBtn = nullptr;
    QPushButton *m_copyManifestBtn = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QString m_storePath;
    QVector<DownloadHistoryEntry> m_history; ///< newest first
};

} // namespace sicnu::agent
