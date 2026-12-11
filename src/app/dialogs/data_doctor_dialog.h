/***************************************************************************
  app/dialogs/data_doctor_dialog.h — Data Doctor desktop panel (track 02 WP A).

  Thin client over the Qt-free doctor kernel (sicnu::geo::runBatch):
  * 输入 → 发现表 → 修复动作, with repair submissions routed through the
    Task Center seam (GuiJobHandle → JobRequest) — never executed inline.
  * Batch runs on the sanctioned RsScanPool with generation-token
    cancellation (ui-architecture §12.6); completion marshals to the GUI
    thread via ui_callback::marshalTo.
  * Read-only diagnostics: the dialog never writes metadata, builds
    overviews, or converts anything by itself — the only writes are the
    operator tasks the user explicitly submits.
 ***************************************************************************/

#ifndef SICNU_APP_DATA_DOCTOR_DIALOG_H
#define SICNU_APP_DATA_DOCTOR_DIALOG_H

#include <QWidget>

#include <memory>
#include <vector>

class QListWidget;
class QLabel;
class QPushButton;
class QTableWidget;

namespace sicnu::geo
{
struct DoctorBatchItem;
}

namespace sicnu::app
{

class GuiJobHandle;

class DataDoctorDialog : public QWidget
{
    Q_OBJECT
  public:
    explicit DataDoctorDialog( QWidget *parent = nullptr );
    ~DataDoctorDialog() override;

    /// Input surface (also the programmatic path for tests).
    void addPath( const QString &path );
    QStringList paths() const;

    // ── read-only projections (tests + status consumers) ────────────────
    int findingCount() const;
    /// "path | check | severity | message" for one findings-table row.
    QString findingText( int row ) const;
    /// Advice of the remediation behind the current selection ("" when none).
    QString selectedRemediationAdvice() const;
    /// Registered operator the selected remediation maps to ("" when the
    /// advice names none that this build can execute).
    QString selectedRepairOperator() const;
    bool examinationBusy() const;
    QString lastSummary() const;
    /// Generation token of the examination the dialog currently considers
    /// authoritative — a batch landing with any other token is stale.
    quint64 activeGeneration() const { return m_generation; }

    // ── phase-2 WP A: report export + repair audit trail ────────────────
    /// Writes the latest examination result as a "sicnu.doctor-report/1"
    /// JSON document (@p format "json") or its escaped HTML rendering
    /// (@p format "html"). False (nothing written) when nothing has been
    /// examined yet or the file cannot be opened. The buttons use a file
    /// dialog; tests call this directly with a path.
    bool exportReport( const QString &filePath, const QString &format );
    /// Repair-submission audit trail location (JSON lines). Empty resets to
    /// the per-user default under AppLocalDataLocation.
    void setAuditPath( const QString &path );
    QString auditPath() const;

  public slots:
    void startExamination();
    void cancelExamination();
    void submitSelectedRepair();

  signals:
    void examinationFinished( int completed, int cancelled, int timedOut );
    /// Emitted after a repair task was accepted by the Task Center seam.
    void repairTaskSubmitted( const QString &operatorId, const QString &path );

  protected:
    void keyPressEvent( QKeyEvent *event ) override;

  private:
    void deliverResult( std::vector<sicnu::geo::DoctorBatchItem> items );
    /// Honest terminal state when the pool task body itself unwinds: resets
    /// the busy state and reports the failure instead of a silent stuck panel.
    void deliverExaminationInternalError();
    void populateFindings( const std::vector<sicnu::geo::DoctorBatchItem> &items );
    void selectFindingRow( int row );
    void updateButtons();

    QListWidget *m_pathList = nullptr;
    QTableWidget *m_findingsTable = nullptr;
    QLabel *m_remediationLabel = nullptr;
    QLabel *m_summaryLabel = nullptr;
    QPushButton *m_runButton = nullptr;
    QPushButton *m_cancelButton = nullptr;
    QPushButton *m_repairButton = nullptr;
    QPushButton *m_exportJsonButton = nullptr;
    QPushButton *m_exportHtmlButton = nullptr;
    QString m_auditPath;

    // Row → owning item index / remediation index for the advice + repair
    // mapping. Rebuilt on every populateFindings.
    std::vector<sicnu::geo::DoctorBatchItem> m_items;
    std::vector<int> m_rowItem;
    std::vector<int> m_rowRemediation;

    std::unique_ptr<GuiJobHandle> m_jobHandle;
    quint64 m_generation = 0;
    bool m_busy = false;
    QString m_summary;
};

} // namespace sicnu::app

#endif // SICNU_APP_DATA_DOCTOR_DIALOG_H
