/***************************************************************************
  app/dialogs/runtime_observability_dialog.h — runtime observability panel
  (track 02 WP C).

  Thin read-only projection over the observability kernels:
  * GPU inventory      — sicnu::operators::runtime::NvidiaInventory::probe()
  * model session pool — ModelRuntimeRegistry::instance().poolStats()
  * agent.run.metrics  — Trace sink snapshot (sicnu.agent-metrics/1 events)
  * fault registry     — fault::armedFaultCount() + armedFaults() snapshot

  Contract:
  * strictly read-only: the panel never arms/disarms faults, never touches
    session lifecycles, never clears telemetry or trace sinks
  * polls at 1000 ms while visible; the timer stops on hide and on teardown
  * an absent kernel surface renders 不可用：<reason> instead of inventing data
 ***************************************************************************/

#ifndef SICNU_APP_RUNTIME_OBSERVABILITY_DIALOG_H
#define SICNU_APP_RUNTIME_OBSERVABILITY_DIALOG_H

#include <QWidget>

#include <deque>
#include <utility>

#include <QStringList>

class QLabel;
class QPushButton;
class QTableWidget;
class QTimer;

namespace sicnu::app
{

class RuntimeObservabilityDialog : public QWidget
{
    Q_OBJECT
  public:
    explicit RuntimeObservabilityDialog( QWidget *parent = nullptr );

    // ── read-only projections (tests + status consumers) ────────────────
    int gpuRowCount() const;
    int poolRowCount() const;
    int metricsRowCount() const;
    int faultRowCount() const;
    QString sectionText( int sectionIndex ) const;
    /// One poll cycle, synchronous (tests; production polls on the timer).
    void refreshForTests();
    bool pollingForTests() const;

    // ── phase-2 WP C: metrics export + threshold alerts (still read-only:
    // both write ONLY to the operator-chosen export file / status bar) ───
    /// Writes the most recent @p limit agent.run.metrics records as
    /// "observability-metrics/1" JSON (@p format "json") or RFC 4180 CSV
    /// (@p format "csv"). False (nothing written) when no ring sink is
    /// installed or the file cannot be opened. Tests call this directly;
    /// the buttons route a file dialog through the same path.
    bool exportMetrics( const QString &filePath, const QString &format, int limit );
    /// The alerts fired by the latest threshold evaluation (""-free list of
    /// "code: message" strings; empty when everything sits below threshold).
    QStringList activeAlertsForTests() const;

  signals:
    /// Emitted per firing threshold after each poll cycle. The panel also
    /// forwards the message to the host window's status bar when one exists.
    void observabilityAlertRaised( const QString &code, const QString &message );

  protected:
    void showEvent( QShowEvent *event ) override;
    void hideEvent( QHideEvent *event ) override;

  private:
    void refreshGpuSection();
    void refreshPoolSection();
    void refreshMetricsSection();
    void refreshFaultSection();
    void evaluateAlerts();

    QLabel *m_gpuSummary = nullptr;
    QTableWidget *m_gpuTable = nullptr;
    QLabel *m_poolSummary = nullptr;
    QLabel *m_metricsSummary = nullptr;
    QTableWidget *m_metricsTable = nullptr;
    QLabel *m_faultSummary = nullptr;
    QTableWidget *m_faultTable = nullptr;
    QLabel *m_alertSummary = nullptr;
    QPushButton *m_exportCsvButton = nullptr;
    QPushButton *m_exportJsonButton = nullptr;
    QTimer *m_pollTimer = nullptr;

    // Threshold bookkeeping between polls (GUI thread only — the poll timer
    // is the sole writer): last-seen pool numbers and the fault-registry
    // additions window.
    int m_poolCached = 0;
    int m_poolMax = 0;
    QStringList m_knownFaultNames;
    std::deque<std::pair<qint64, QStringList>> m_faultWindow;
    QStringList m_activeAlerts;
    QString m_lastAlertKey;  ///< edge detection: notify only on set changes
};

} // namespace sicnu::app

#endif // SICNU_APP_RUNTIME_OBSERVABILITY_DIALOG_H
