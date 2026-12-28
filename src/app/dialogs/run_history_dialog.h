/***************************************************************************
  app/dialogs/run_history_dialog.h — Run History panel (GOAL 04 WP B).

  Thin Qt shell over the Qt-free RunRecordStore (sicnu.run-record/1):
  * one row per execution (algorithm · status · surface · finished ·
    duration · outputs · pinned), newest first;
  * incremental search plus the four filters (status / algorithm / time
    window / surface — GOAL completion gate 2);
  * a details pane with the sanitized parameter summary, the ≤200-line log
    tail and the captured metrics (all read-only plain text — no rich-text
    injection surface, ui-architecture §5.1 rule);
  * pin/unpin (pinned rows survive the store's rolling cap) and the output
    link that jumps to the copilot 产物 Outputs tab for the same execution;
  * the read-only "All projects" view (GOAL 05 WP A): aggregation across the
    per-project governance-DB volumes, a trailing Project column, the
    unreadable-volume annotation, disabled write actions and the
    jump-to-project seam.

  The only writes are pin flags the user produced — no kernel state
  (ui-architecture §2 panel ownership). Polls only while visible
  (hidden panels cost nothing, §36/§38 precedent).
 ***************************************************************************/

#ifndef SICNU_APP_DIALOGS_RUN_HISTORY_DIALOG_H
#define SICNU_APP_DIALOGS_RUN_HISTORY_DIALOG_H

#include <QWidget>

#include <QStyledItemDelegate>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QTableView;
class QTimer;
class QTreeWidget;

namespace sicnu::processing
{
struct AlgorithmDescriptor;
}

namespace sicnu::run_history
{
struct RunRecord;
struct RunRecordFilter;
struct AggregateVolume;
}

namespace sicnu::app
{

class RunHistoryAggregateModel;
class RunHistoryModel;

class RunHistoryDialog : public QWidget
{
    Q_OBJECT

  public:
    explicit RunHistoryDialog( QWidget *parent = nullptr );
    ~RunHistoryDialog() override;

    /// Resolves the governance DB path the history should follow (called on
    /// every refresh; empty = keep the current store). Wired by the dock
    /// creator so the panel stays decoupled from ProjectContext.
    void setStorePathProvider( std::function<std::string()> provider );

    /// Re-reads the store path (re-opens when it changed) and repopulates
    /// the list. Public for the offscreen dialog test, like the
    /// notification center's refreshForTests().
    void refreshForTests();

    // ── Cross-project "All projects" view (GOAL 05 WP A) ─────────────────
    /// Overrides where the aggregate volumes come from (tests inject their
    /// own; the default derives the session's recent projects plus the
    /// current store — defaultAggregateVolumes). Read-only: the aggregate
    /// never writes any volume.
    void setAggregateVolumesProvider(
        std::function<std::vector<sicnu::run_history::AggregateVolume>()> provider );

    // ── One-click rerun (GOAL 04 WP C) ──────────────────────────────────
    /// Parameters reconstructed from the sanitized summary (numbers/booleans
    /// by recorded type, everything else as text). Static for tests.
    static QVariantMap rerunParams( const sicnu::run_history::RunRecord &record );
    /// Schema-drift list between the recorded summary and the algorithm's
    /// CURRENT descriptor (GOAL autonomy default 2): unregistered algorithm,
    /// missing required input ports, drifted port value types. Static for
    /// tests. @p descriptor may be nullptr (unregistered).
    static QStringList rerunDrifts( const sicnu::run_history::RunRecord &record,
                                    const sicnu::processing::AlgorithmDescriptor *descriptor );
    /// Resubmits @p record through TaskCenter::enqueueTask with the
    /// reconstructed parameters — the same seam as the original submission,
    /// tagged surface "gui" (no new execution path; the approval gates of
    /// the normal submission path apply unchanged). Public so the offscreen
    /// test can drive it without the confirmation dialog. Returns the new
    /// taskId, or -1 when the submission was rejected.
    long submitRerun( const sicnu::run_history::RunRecord &record );

  protected:
    /// Poll only while visible — hidden panels cost nothing (§36/§38).
    void showEvent( QShowEvent *event ) override;
    void hideEvent( QHideEvent *event ) override;

  signals:
    /// The output link was activated for @p executionId — the dock creator
    /// routes it to the copilot 产物 Outputs tab.
    void showOutputsRequested( const QString &executionId );
    /// Emitted after pin/unpin (or a failed store re-open) so the dock
    /// creator can surface it on the status bar.
    void actionFeedback( const QString &message );
    /// The jump link was activated for an aggregate row — the dock creator
    /// routes it to opening the row's owning project.
    void jumpToProjectRequested( const QString &projectPath );

  private slots:
    void refresh();
    void onSelectionChanged();
    void togglePin();
    /// One-click rerun: computes the schema-drift list and — when it is
    /// non-empty — shows the difference list for confirmation before
    /// delegating to submitRerun() (GOAL autonomy default 2).
    void rerun();
    /// Exports the currently projected records (single view: the store under
    /// the active filter; aggregate view: the aggregated rows) to an
    /// operator-chosen path as CSV or JSON (GOAL 05 WP B).
    void exportRuns();
    /// Builds the prune plan for the current store (dry-run), shows it for
    /// confirmation with cancel as default, and applies it only on explicit
    /// acceptance. Aggregate mode refuses: cross-project deletion is outside
    /// the read-only aggregation boundary (DECISIONS D-4).
    void pruneRuns();

  private:
    void applyFilters();
    /// The one filter construction shared by the polling refresh and the
    /// combo/search handlers — a filtered view must never revert on a tick.
    sicnu::run_history::RunRecordFilter buildFilter() const;
    void populateDetails();
    QString selectedExecutionId() const;
    QString currentStatusFilter() const;
    QString currentSurfaceFilter() const;
    long long currentFromMs() const;
    QString currentAlgorithmFilter() const;
    /// The single-project refresh (the pre-aggregate refresh body).
    void refreshSingle();
    /// The read-only cross-project refresh ("All projects" checked).
    void refreshAggregate();
    /// The table's selection model is replaced on every model swap — the
    /// selection/details connections are (re)established here.
    void connectTableSelection();

    QCheckBox *m_allProjectsCheck = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QComboBox *m_statusCombo = nullptr;
    QComboBox *m_algorithmCombo = nullptr;
    QComboBox *m_timeCombo = nullptr;
    QComboBox *m_surfaceCombo = nullptr;
    QLabel *m_countLabel = nullptr;
    QTableView *m_table = nullptr;
    RunHistoryModel *m_model = nullptr;
    RunHistoryAggregateModel *m_aggregateModel = nullptr;
    QTreeWidget *m_paramsTree = nullptr;
    QPlainTextEdit *m_logTail = nullptr;
    QPlainTextEdit *m_metrics = nullptr;
    QPushButton *m_pinButton = nullptr;
    QPushButton *m_rerunButton = nullptr;
    QPushButton *m_outputsButton = nullptr;
    QPushButton *m_exportButton = nullptr;
    QPushButton *m_pruneButton = nullptr;
    QPushButton *m_jumpButton = nullptr;
    QTimer *m_refreshTimer = nullptr;
    std::function<std::string()> m_storePathProvider;
    std::function<std::vector<sicnu::run_history::AggregateVolume>()>
        m_aggregateVolumesProvider;
    QString m_openStorePath;
    /// Last path an open() was ATTEMPTED on — the retry latch. Kept separate
    /// from m_openStorePath (the path whose rows are actually shown) so a
    /// failed switch neither relabels the old workspace's rows nor retries
    /// every poll tick (UI3-01-F04).
    QString m_attemptedStorePath;
    QStyledItemDelegate *m_delegate = nullptr;
};

} // namespace sicnu::app

#endif // SICNU_APP_DIALOGS_RUN_HISTORY_DIALOG_H
