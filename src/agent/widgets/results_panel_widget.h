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
#include <QVector>

#include <atomic>
#include <memory>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeView;

namespace sicnu::agent
{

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

  signals:
    /// The dock relays this through its existing showResultOnMapRequested.
    void showOnMapRequested( const QString &assetId );
    /// Fired after a completed export so the shell can surface the folder.
    void exportFinished( const QString &destinationDir, bool partial, const QString &error );

  private slots:
    void onSelectionChanged();
    void onShowOnMap();
    void onOpenFolder();
    void onExport();
    void onExportFinished();
    void onCopyPath();
    void onDiscard();

  private:
    QVector<sicnu::outputs::OutputRecord> collectRecords() const;
    const sicnu::outputs::OutputRecord *selectedRecord() const;
    void updateActionStates();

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
    class QTimer *m_refreshDebounce = nullptr;
    QVector<sicnu::outputs::OutputRecord> m_lastRecords;
    /// Export worker state: one run at a time; the cancel flag is cooperative
    /// (checked between files by output_export). Results return through a
    /// queued connection so no GUI touch happens off the GUI thread.
    std::shared_ptr<std::atomic_bool> m_exportCancel;
    bool m_exportRunning = false;
};

} // namespace sicnu::agent
