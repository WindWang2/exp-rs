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

class QLabel;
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

  protected:
    void showEvent( QShowEvent *event ) override;
    void hideEvent( QHideEvent *event ) override;

  private:
    void refreshGpuSection();
    void refreshPoolSection();
    void refreshMetricsSection();
    void refreshFaultSection();

    QLabel *m_gpuSummary = nullptr;
    QTableWidget *m_gpuTable = nullptr;
    QLabel *m_poolSummary = nullptr;
    QLabel *m_metricsSummary = nullptr;
    QTableWidget *m_metricsTable = nullptr;
    QLabel *m_faultSummary = nullptr;
    QTableWidget *m_faultTable = nullptr;
    QTimer *m_pollTimer = nullptr;
};

} // namespace sicnu::app

#endif // SICNU_APP_RUNTIME_OBSERVABILITY_DIALOG_H
