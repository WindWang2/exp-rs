// sicnu_algorithm_dialog.h — Concrete processing algorithm dialog that uses
// the full QGIS widget wrapper system (QgsProcessingGuiRegistry).
//
// Run path submits through Task Center (processing: prefix / per-job callable)
// so toolbox algorithms appear in the unified task list with the rest of the queue.
#pragma once

#include <atomic>

#include <gui/processing/qgsprocessingalgorithmdialogbase.h>
#include <gui/processing/qgsprocessingwidgetwrapper.h>

#include <QString>
#include <QVector>
#include <QVariantMap>

#include <memory>

#include <qgsprocessingcontext.h>

#include "processing/framework/task_center.h"
#include "shell/gui_job_adapter.h"

class QCheckBox;
class QPlainTextEdit;
class QGroupBox;
class QgsProcessingFeedback;
class QgsProcessingParametersWidget;
class QgsProcessingAlgorithm;

/**
 * Shared state for one Task Center-backed processing run.
 * prepare() on GUI thread; runPrepared() on worker; postProcess() on GUI.
 */
struct SicnuProcessingRunState
{
  SicnuProcessingRunState();
  ~SicnuProcessingRunState(); // out-of-line: QgsProcessingAlgorithm incomplete here

  std::unique_ptr<QgsProcessingAlgorithm> algorithm;
  QVariantMap parameters;
  QVariantMap results;
  /** Worker-owned context (fixes #339: dialog's mContext may be destroyed mid-run).
      QgsProcessingContext is non-copyable, so the worker owns a fresh instance
      seeded from the dialog's context. */
  std::unique_ptr<QgsProcessingContext> context;
  /** Co-owned feedback (UI-06-F02 / #2339): outlives dialog destruction so
      runPrepared() and cancel callbacks never dereference a freed mFeedback. */
  std::shared_ptr<QgsProcessingFeedback> feedback;
  /** Set by ~SicnuAlgorithmDialog() so a worker dispatched after dialog
      destruction exits cleanly as cancelled before entering runPrepared(). */
  std::atomic<bool> dialogClosed{ false };
  /** True once the worker entered runPrepared (postProcess required). */
  /// Written on the worker thread, read on the GUI thread by the close
  /// gate — atomic: a stale false read would race with close gating (R2-1).
  std::atomic<bool> workerStarted{ false };
};

class SicnuAlgorithmDialog : public QgsProcessingAlgorithmDialogBase
{
    Q_OBJECT
  public:
    explicit SicnuAlgorithmDialog( QWidget *parent = nullptr );
    ~SicnuAlgorithmDialog() override;

    /// Esc/button-box close shares the #339/#1560 close gate with closeEvent.
    void reject() override;

    // QgsProcessingParametersGenerator interface
    QVariantMap createProcessingParameters( Flags flags = Flags() ) override;

    // QgsProcessingContextGenerator interface
    QgsProcessingContext *processingContext() override;

    // Called when user clicks "Run" — submits via Task Center
    void runAlgorithm() override;

    // Called by the main window to set up the parameter UI
    void buildParameterWidgets();

  protected slots:
    void algExecuted( bool successful, const QVariantMap &results ) override;
    void updateCommandPreview();

  protected:
    void finished( bool successful, const QVariantMap &result,
                   QgsProcessingContext &context, QgsProcessingFeedback *feedback ) override;

    /** Stay alive while a Task Center job is in flight (no mAlgorithmTask). */
    bool isFinalized() override;

    void closeEvent( QCloseEvent *event ) override;

    /// Shared close/cancel gate: true when the dialog can be destroyed safely.
    bool canCloseSafely();

  private:
    QgsProcessingContext mContext;
    QgsProcessingParametersWidget *mParamWidget = nullptr;
    QVector<QgsAbstractProcessingParameterWidgetWrapper *> mWrappers;
    qint64 mStartTime = 0;
    QVariantMap mHistoryDetails;
    long long mHistoryLogId = -1;
    QCheckBox *mLoadResultsCheck = nullptr;
    std::shared_ptr<QgsProcessingFeedback> mFeedback;
    QGroupBox *mCommandGroup = nullptr;
    QPlainTextEdit *mCommandPreview = nullptr;

    std::shared_ptr<SicnuProcessingRunState> mRunState;
    sicnu::app::GuiJobHandle mJobHandle{ this };
};
