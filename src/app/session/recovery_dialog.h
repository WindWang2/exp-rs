// recovery_dialog.h — startup recovery dialog (GOAL 02 WP-B,
// session-resilience track). Three choices after an unclean exit:
//   恢复      open the autosave sidecar copy (or, when the source project is
//             gone, save the copy to a user-chosen path — GOAL default 2)
//   丢弃      delete the sidecar + crash markers
//   查看诊断  read-only view of the crash record (the record itself is also
//             a diagnostics-bundle member)
// Recovery NEVER replays work: it only opens state that is already on disk
// (pi-product-agent P3 precedent).
#ifndef SICNU_APP_SESSION_RECOVERY_DIALOG_H
#define SICNU_APP_SESSION_RECOVERY_DIALOG_H

#include <QDialog>

#include "app/session/autosave_store.h"
#include "app/session/crash_record.h"

class QLabel;
class QPushButton;
class QTextEdit;

namespace sicnu::app::session
{

/// Inputs the startup wiring collects before the dialog exists.
struct RecoveryContext
{
  /// Crashed (crash record present) or Unclean (liveness marker only).
  CrashRecord::StartupState state = CrashRecord::StartupState::Clean;
  /// Parsed record when state == Crashed (invalid otherwise).
  CrashRecordData record;
  /// Project that owned the autosave sidecar; empty when none.
  std::string sidecarProjectPath;
  /// sidecar read result for @p sidecarProjectPath.
  AutosaveReadResult sidecar;
};

/// Outcome the window/main.cpp act on.
enum class RecoveryAction
{
  None,        ///< dialog dismissed (treated as 丢弃-light: markers cleared,
               ///  sidecar kept for a later manual recovery from disk).
  Recover,     ///< open the sidecar copy (context sidecarProjectPath names it).
  Discard,     ///< sidecar deleted (markers already cleared by the dialog).
  ViewDiagnosticsOnly, ///< user inspected the record and chose to continue.
};

class RecoveryDialog : public QDialog
{
  public:
    Q_OBJECT

  public:
    explicit RecoveryDialog( const RecoveryContext &context, QWidget *parent = nullptr );

    RecoveryAction action() const { return m_action; }
    /// The autosave copy to open when action() == Recover. Empty in the
    /// "save as new project" sub-path (the dialog drove the save itself).
    QString recoveryProjectPath() const { return m_recoveryProjectPath; }

  private slots:
    void onRecover();
    void onDiscard();
    void onViewDiagnostics();

  protected:
    /// The 副本另存为新工程 target chooser. Virtual so offscreen tests can
    /// drive the save-as path without a native file dialog.
    virtual QString chooseSaveAsPath();

  private:
    RecoveryContext m_context;
    RecoveryAction m_action = RecoveryAction::None;
    QString m_recoveryProjectPath;

    QLabel *m_summaryLabel = nullptr;
    QPushButton *m_recoverButton = nullptr;
    QPushButton *m_saveAsButton = nullptr;
    QPushButton *m_discardButton = nullptr;
    QPushButton *m_diagnosticsButton = nullptr;
    QPushButton *m_continueButton = nullptr;
    QTextEdit *m_diagnosticsView = nullptr;
};

} // namespace sicnu::app::session

#endif // SICNU_APP_SESSION_RECOVERY_DIALOG_H
