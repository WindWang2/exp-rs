// download_center_widget.h — Dock download center (Outputs management
// phase-3, GOAL 05 三期 / WP-D; phase-5 五期 adds restore points). Persistent
// export history: one row per completed export (time / destination / file
// count / size / status) with open-destination, re-run and copy-manifest-path
// actions, plus the 恢复点 / Restore points view (五期 WP-C): verify an
// existing export against its manifest, re-export to the same destination
// (never over foreign files), clean up interrupted export staging dirs.
// History persists as `sicnu.download-history/1` (rolling ≤ 500 entries) in
// the user's app-data dir; recording is event-driven — the results panel's
// exportRecorded signal feeds recordExport() (GOAL default 4), never polled;
// restore-point rows arrive through the export core's hook (WP-B) via the
// instance-free appendRestorePointRecord recorder.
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
    /// "ok" | "partial" for plain export rows; restore-point rows (五期
    /// WP-B) also use "running" | "failed" | "cancelled".
    QString status;
    /// Asset ids of the exported selection — the re-run input.
    QStringList assetIds;
    /// "" = plain export record (backward-compatible default, absent key);
    /// "restore-point" = 五期 WP-B lifecycle record.
    QString kind;
    /// Failure/cancel reason (restore-point rows only; "" / absent
    /// otherwise).
    QString error;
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

    /// 五期 (WP-B): instance-side restore-point recording — mirror of
    /// recordExport for `kind: restore-point` rows with the full status
    /// vocabulary (running / ok / partial / failed / cancelled).
    void recordRestorePoint( const QString &status, const QString &destinationDir,
                             const QString &manifestPath, int fileCount, qint64 totalBytes,
                             const QString &error, const QStringList &assetIds );

    /// 五期 (WP-B): instance-FREE recording for the export worker path. The
    /// core hook fires on the export thread, so the recorder touches no
    /// QWidget: it appends straight to the persisted store (same path rules
    /// — SICNU_DOWNLOAD_HISTORY override, ≤ 500 rolling cap, atomic save).
    /// True when the store was written.
    static bool appendRestorePointRecord( const QString &status, const QString &destinationDir,
                                          const QString &manifestPath, int fileCount,
                                          qint64 totalBytes, const QString &error,
                                          const QStringList &assetIds );

    /// Test seam: the live history (newest first).
    QVector<DownloadHistoryEntry> historyForTest() const { return m_history; }

    /// Test/action seam: the three row actions, exposed for offscreen tests
    /// (the buttons call the same methods).
    bool openTargetForRow( int row );
    bool rerunRow( int row );
    bool copyManifestForRow( int row );

    // ── 五期 (WP-C): restore-point view ──────────────────────────────────
    /// Switches between the plain export-history table and the restore-point
    /// view ("恢复点 / Restore points", GOAL default 3).
    void setRestorePointsVisible( bool restorePoints );
    bool restorePointsVisibleForTest() const { return m_restoreMode; }

    /// Restore-point row actions (exposed for offscreen tests; the buttons
    /// call the same methods). Verify: the exported tree against its
    /// manifest (size + sha256 per entry). Re-export: to the same
    /// destination — a destination that contains ANY file outside the
    /// recorded manifest is never overwritten; the re-run then goes through
    /// the dock's timestamped-sibling path. Cleanup: removes interrupted
    /// export staging directories (`.exp-rs-export-*` marker) under the
    /// row's destination parent; foreign directories are refused.
    bool verifyExportForRow( int row );
    bool reexportForRow( int row );
    bool cleanupInterruptedForRow( int row );

    /// Last action feedback line (verify verdict / re-export notice /
    /// cleanup refusal) — the visible status label text.
    QString actionStatusForTest() const { return m_actionStatus; }

    /// Static seam behind reexportForRow: true when @p dir is a directory
    /// (never a symlink) whose manifest.json parses as sicnu.output-manifest/1
    /// and whose ENTIRE content (recursive, symlinks = foreign) is
    /// manifest-declared — only such a directory may be replaced in place.
    /// Otherwise *reason says what is foreign.
    static bool exportDirectoryIsFullyOurs( const QString &dir, QString *reason );

    /// Static seam behind cleanupInterruptedForRow: removes the interrupted
    /// export staging directories (`.exp-rs-export-` product marker) under
    /// @p rootDir that contain only manifest-declared files (a staging dir
    /// without a manifest is crash residue — the marker alone identifies it).
    /// Returns the removed count; directories outside the marker (and
    /// marker dirs with foreign content) are never touched — the refusal
    /// text lands in *refusal.
    static int cleanupStagingDirs( const QString &rootDir, QStringList *removed,
                                   QString *refusal );

    /// Test seam: reloads from the persisted store (round-trip check).
    bool reloadForTest();

  signals:
    /// Open destination: the default action opens the folder via
    /// QDesktopServices; the signal lets the shell observe/log it.
    void openTargetRequested( const QString &destinationDir );
    /// Re-run: the dock owns the record-resolution context, so the widget
    /// only requests — the dock resolves assetIds → records and starts the
    /// export again (same async path as the panel). The restore-point
    /// view's re-export rides the SAME signal (五期 WP-C).
    void rerunRequested( const QStringList &assetIds, const QString &destinationDir );
    /// Copy manifest path: the default action writes the clipboard.
    void manifestCopied( const QString &manifestPath );

  protected:
    /// 五期 (WP-B): other surfaces (the export worker's static recorder)
    /// write the store without an instance — reload on show so the view is
    /// never stale, without any polling while hidden.
    void showEvent( QShowEvent *event ) override;

  private slots:
    void onOpenTarget();
    void onRerun();
    void onCopyManifest();
    void onVerifyExport();
    void onReexport();
    void onCleanupInterrupted();

  private:
    void loadHistory();
    bool saveHistory();
    DownloadHistoryEntry *entryForRow( int row );
    void rebuildTable();

    QTableWidget *m_table = nullptr;
    QPushButton *m_historyBtn = nullptr;
    QPushButton *m_restoreBtn = nullptr;
    QPushButton *m_openBtn = nullptr;
    QPushButton *m_rerunBtn = nullptr;
    QPushButton *m_copyManifestBtn = nullptr;
    QPushButton *m_verifyBtn = nullptr;
    QPushButton *m_reexportBtn = nullptr;
    QPushButton *m_cleanupBtn = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QLabel *m_actionLabel = nullptr;
    QString m_actionStatus;
    bool m_restoreMode = false;
    QString m_storePath;
    QVector<DownloadHistoryEntry> m_history; ///< newest first
};

} // namespace sicnu::agent
