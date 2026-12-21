// results_panel_widget.h — Dock outputs panel (Outputs management track,
// GOAL 05 / WP-C). Lists generated outputs grouped by run with the five
// actions: show on map (relayed via the dock's existing signal), open
// folder, export/download, copy path and discard (disabled for
// lineage-referenced artifacts). Refresh is event-driven (run terminal
// states + asset commit events wire it in the dock) — never polled.
#pragma once

#include <QWidget>

#include "processing/framework/output_catalog.h"
#include "processing/framework/output_export.h"

#include <QPointer>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <memory>

class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTreeView;

namespace sicnu::agent
{

class OutputPreviewWidget;
class ResultsPanelModel;

class ResultsPanelWidget : public QWidget
{
  Q_OBJECT

  public:
    explicit ResultsPanelWidget( QWidget *parent = nullptr );

    /// Recollects the snapshot from the authoritative stores (governance
    /// mirror + provenance). Synchronous and safe to call repeatedly.
    void refresh();

    /// Coalescing entry point for EVENT sources (run terminal states, asset
    /// commits): bursts of assetAdded/assetChanged signals — up to two per
    /// committed asset — collapse into one collection pass after the burst
    /// settles, instead of one full rescan per signal on the GUI thread.
    /// The Refresh button bypasses the debounce (explicit user intent).
    void scheduleRefresh();

    /// Test seam: installs a snapshot directly (no services required).
    void setRecordsForTest( QVector<sicnu::outputs::OutputRecord> records );

    /// True when the current selection's artifact is referenced by
    /// downstream lineage (discard disabled). Exposed for tests.
    bool selectionIsLineageReferenced() const;

    // ── 四期 (WP D): lineage click-through ────────────────────────────────
    /// Selects the output row for `assetId` and makes it current — the
    /// normal selection path then drives preview + action states. Returns
    /// false when no row matches.
    bool focusAsset( const QString &assetId );
    /// Selects the first output row of run `executionId` (the run group row
    /// itself carries no record). Returns false when no row matches.
    bool focusExecution( const QString &executionId );

    // ── Phase-2 (WP D): preview + drag-drop export seams ─────────────────
    /// Starts an export of `records` into `destDir` exactly like a drop does
    /// (worker thread, cooperative cancel, per-entry progress list). Returns
    /// false when an export is already running. The destination must be an
    /// explicit path outside the governed tree — the export core refuses
    /// overlap (InvalidDestination) and the UI surfaces the refusal.
    bool startExportToDirectory( const QVector<sicnu::outputs::OutputRecord> &records,
                                 const QString &destDir );
    /// Test seams: the drag/drop zone frame, the progress list and the
    /// preview pane.
    QWidget *exportDropZoneForTest() const;
    QWidget *exportProgressListForTest() const;
    OutputPreviewWidget *previewWidgetForTest() const;
    bool exportRunningForTest() const { return m_exportRunning; }

  signals:
    /// The dock relays this through its existing showResultOnMapRequested.
    void showOnMapRequested( const QString &assetId );
    /// Fired after a completed export so the shell can surface the folder.
    void exportFinished( const QString &destinationDir, bool partial, const QString &error );
    /// 三期 (WP D): fired (next to exportFinished) on the success/partial
    /// path with the summary the Download Center records. Failed exports
    /// with no destination never fire it. The asset ids ride along so a
    /// re-run can resolve the same selection later.
    void exportRecorded( const QString &destinationDir, const QString &manifestPath,
                         int fileCount, qint64 totalBytes, bool partial,
                         const QStringList &assetIds );

  private slots:
    void onSelectionChanged();
    void onShowOnMap();
    void onOpenFolder();
    void onExport();
    void onExportFinished();
    void onCopyPath();
    void onDiscard();

  protected:
    /// Phase-2 (WP D): intercepts DragEnter/Drop on the export drop zone
    /// (drag from the tree with kOutputRecordsMimeType or a folder URL from
    /// the file manager). Off-root drops are refused with a message.
    bool eventFilter( QObject *watched, QEvent *event ) override;

  private:
    QVector<sicnu::outputs::OutputRecord> collectRecords() const;
    const sicnu::outputs::OutputRecord *selectedRecord() const;
    /// Shared lineage click-through target scan (role is
    /// ResultsPanelModel::AssetIdRole / ExecutionIdRole).
    bool selectRowFor( int role, const QString &value );
    void updateActionStates();
    /// Shared worker entry: fails fast while a run is active; the worker
    /// holds records BY VALUE (review rule: async paths never capture bare
    /// pointers) and reports back through the queued watcher. Phase-4
    /// (WP B): `format` is the delivery format (dialog path offers the
    /// choice gated by the linked GDAL; the drop path stays Native).
    bool launchExport( const QVector<sicnu::outputs::OutputRecord> &records,
                       const QString &dest, bool fromDrop,
                       sicnu::outputs::ExportFormat format = sicnu::outputs::ExportFormat::Native );
    void setProgressRows( const QVector<sicnu::outputs::OutputRecord> &records );
    void updateProgressFromResult( const sicnu::outputs::ExportResult &result );

    ResultsPanelModel *m_model = nullptr;
    QPointer<QTreeView> m_tree;
    QPointer<QLineEdit> m_filterEdit;
    QPointer<QComboBox> m_stateCombo;
    QPointer<QPushButton> m_refreshBtn;
    QPointer<QPushButton> m_showOnMapBtn;
    QPointer<QPushButton> m_openFolderBtn;
    QPointer<QPushButton> m_exportBtn;
    QPointer<QPushButton> m_copyPathBtn;
    QPointer<QPushButton> m_discardBtn;
    QPointer<QLabel> m_summaryLabel;
    /// Phase-2 (WP D): preview pane, export drop zone + progress list.
    OutputPreviewWidget *m_preview = nullptr;
    QPointer<QFrame> m_dropZone;
    QPointer<QLabel> m_dropZoneLabel;
    QPointer<QListWidget> m_progressList;
    QPointer<QLabel> m_exportStatusLabel;
    QPointer<QPushButton> m_cancelExportBtn;
    class QTimer *m_refreshDebounce = nullptr;
    QVector<sicnu::outputs::OutputRecord> m_lastRecords;
    /// Export worker state: one run at a time; the cancel flag is cooperative
    /// (checked between files by output_export). Results return through a
    /// queued connection so no GUI touch happens off the GUI thread.
    std::shared_ptr<std::atomic_bool> m_exportCancel;
    bool m_exportRunning = false;
    /// True when the running export was started by a drop/startExportToDirectory
    /// call: its outcome surfaces ONLY in the inline status label — modal
    /// message boxes would block unattended/headless flows and the drop
    /// gesture already carries an inline report surface.
    bool m_exportFromDrop = false;
    /// 三期 (WP D): the selection of the running/completed export — the
    /// asset ids recorded into the Download Center history (re-run input).
    QVector<sicnu::outputs::OutputRecord> m_exportRecords;
};

} // namespace sicnu::agent
