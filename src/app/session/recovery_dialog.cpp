// recovery_dialog.cpp — startup recovery dialog (see recovery_dialog.h).
// Thin GUI adapter over the Qt-free session cores: all state it shows comes
// from CrashRecord / AutosaveStore; all mutations go back through them.
#include "recovery_dialog.h"

#include "design_tokens.h"
#include "dialogs/dialog_utils.h"
#include "notification_store.h"

#include "geospatial/util/atomic_fs.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTextEdit>
#include <QVBoxLayout>

namespace
{
constexpr int kDiagnosticsViewMaxChars = 64 * 1024;

QString formatMs( long long ms )
{
  return QDateTime::fromMSecsSinceEpoch( ms ).toString( QStringLiteral( "yyyy-MM-dd HH:mm:ss" ) );
}
} // namespace

namespace sicnu::app::session
{

RecoveryDialog::RecoveryDialog( const RecoveryContext &context, QWidget *parent )
  : QDialog( parent )
  , m_context( context )
{
  setWindowTitle( tr( "Recover Last Session" ) );
  setObjectName( QStringLiteral( "SessionRecoveryDialog" ) );
  SicnuUi::polishDialog( this, 480 );

  auto *layout = SicnuUi::makeDialogRootLayout( this );

  // ── Crash summary ────────────────────────────────────────────────────
  const bool dark = SicnuUi::Tokens::themeIsDark( this );
  QString summary;
  QColor stateColor;
  if ( m_context.state == CrashRecord::StartupState::Crashed && m_context.record.valid )
  {
    summary = tr( "The last session ended abnormally (%1).\nExit time: %2\nBuild: %3" )
                .arg( QString::fromStdString( m_context.record.signal ),
                      formatMs( m_context.record.crashedAtMs ),
                      QString::fromStdString( m_context.record.buildId ) );
    stateColor = SicnuUi::Tokens::statusError( dark );
  }
  else if ( m_context.state == CrashRecord::StartupState::Crashed )
  {
    // The record exists but is torn: the crash happened; details are lost.
    summary = tr( "The last session ended abnormally (the crash record is corrupted; details unreadable)." );
    stateColor = SicnuUi::Tokens::statusError( dark );
  }
  else
  {
    summary = tr( "The last session did not exit cleanly (the process was killed or the power was lost; no crash record exists)." );
    stateColor = SicnuUi::Tokens::statusWarn( dark );
  }

  auto *stateCard = SicnuUi::makeSection( this, tr( "Session recovery" ), QString() );
  m_summaryLabel = new QLabel( summary, stateCard );
  m_summaryLabel->setWordWrap( true );
  m_summaryLabel->setStyleSheet(
    QStringLiteral( "color: %1;" ).arg( stateColor.name() ) );
  {
    auto *cardLayout = qobject_cast<QVBoxLayout *>( stateCard->layout() );
    if ( cardLayout )
      cardLayout->addWidget( m_summaryLabel );
  }
  layout->addWidget( stateCard );

  // ── Autosave sidecar summary ─────────────────────────────────────────
  // state.json Ok is not a usable copy: project.qgs can be gone.
  const QString sidecarCopyPath = QString::fromStdString(
    AutosaveStore::sidecarProjectPathFor( m_context.sidecarProjectPath ) );
  const bool sidecarCopyExists = QFile::exists( sidecarCopyPath );

  QString sidecarText;
  switch ( m_context.sidecar.status )
  {
    case AutosaveReadStatus::Ok:
      if ( sidecarCopyExists )
      {
        sidecarText = tr( "An autosave copy is available.\nProject: %1\nSaved at: %2\n%3" )
                        .arg( QString::fromStdString( m_context.sidecarProjectPath ),
                              formatMs( m_context.sidecar.summary.savedAtMs ),
                              QString::fromStdString( m_context.sidecar.summary.summary ) );
        break;
      }
      sidecarText = tr( "No autosave copy is available (the last session had no unsaved project changes, or the project was never saved to disk)." );
      break;
    case AutosaveReadStatus::Corrupted:
      sidecarText = tr( "The autosave copy is corrupted and cannot be recovered (the files are kept in place for inspection).\nProject: %1\nReason: %2" )
                      .arg( QString::fromStdString( m_context.sidecarProjectPath ),
                            QString::fromStdString( m_context.sidecar.error ) );
      break;
    case AutosaveReadStatus::Missing:
    default:
      sidecarText = tr( "No autosave copy is available (the last session had no unsaved project changes, or the project was never saved to disk)." );
      break;
  }
  auto *sidecarCard = SicnuUi::makeSection( this, tr( "Autosave" ), QString() );
  auto *sidecarLabel = new QLabel( sidecarText, sidecarCard );
  sidecarLabel->setWordWrap( true );
  {
    auto *cardLayout = qobject_cast<QVBoxLayout *>( sidecarCard->layout() );
    if ( cardLayout )
      cardLayout->addWidget( sidecarLabel );
  }
  layout->addWidget( sidecarCard );

  // ── Read-only diagnostics view (hidden until 查看诊断) ────────────────
  m_diagnosticsView = new QTextEdit( this );
  m_diagnosticsView->setObjectName( QStringLiteral( "sessionRecoveryDiagnostics" ) );
  m_diagnosticsView->setAccessibleName( tr( "Crash diagnostics" ) );
  m_diagnosticsView->setReadOnly( true );
  m_diagnosticsView->setPlainText( tr( "Crash record unavailable." ) );
  m_diagnosticsView->hide();
  layout->addWidget( m_diagnosticsView, 1 );

  // ── Actions ──────────────────────────────────────────────────────────
  m_recoverButton = new QPushButton( tr( "Recover autosave copy" ), this );
  m_recoverButton->setObjectName( QStringLiteral( "sessionRecoveryRecoverButton" ) );
  m_saveAsButton = new QPushButton( tr( "Save copy as new project…" ), this );
  m_saveAsButton->setObjectName( QStringLiteral( "sessionRecoverySaveAsButton" ) );
  m_discardButton = new QPushButton( tr( "Discard autosave" ), this );
  m_discardButton->setObjectName( QStringLiteral( "sessionRecoveryDiscardButton" ) );
  m_diagnosticsButton = new QPushButton( tr( "View diagnostics" ), this );
  m_diagnosticsButton->setObjectName( QStringLiteral( "sessionRecoveryDiagnosticsButton" ) );
  m_continueButton = new QPushButton( tr( "Continue (no recovery)" ), this );
  m_continueButton->setObjectName( QStringLiteral( "sessionRecoveryContinueButton" ) );
  m_summaryLabel->setObjectName( QStringLiteral( "sessionRecoverySummary" ) );

  const bool sourceExists =
    m_context.sidecar.status == AutosaveReadStatus::Ok &&
    QFileInfo::exists( QString::fromStdString(
      m_context.sidecar.summary.sourceProjectPath ) );
  // A marker without project.qgs cannot be recovered or saved as a new
  // project — the same refusal the save-as click already makes.
  const bool hasSidecar =
    m_context.sidecar.status == AutosaveReadStatus::Ok && sidecarCopyExists;

  // GOAL default 2: a missing source project offers ONLY "save as new".
  m_recoverButton->setEnabled( hasSidecar && sourceExists );
  m_saveAsButton->setEnabled( hasSidecar );
  m_recoverButton->setToolTip(
    sourceExists
      ? tr( "Open the autosave copy (unsaved changes return to the canvas; save again to persist them)" )
      : tr( "The source project file no longer exists; only saving the copy as a new project is possible" ) );

  connect( m_recoverButton, &QPushButton::clicked, this, &RecoveryDialog::onRecover );
  connect( m_saveAsButton, &QPushButton::clicked, this, &RecoveryDialog::onRecover );
  connect( m_discardButton, &QPushButton::clicked, this, &RecoveryDialog::onDiscard );
  connect( m_diagnosticsButton, &QPushButton::clicked, this, &RecoveryDialog::onViewDiagnostics );
  connect( m_continueButton, &QPushButton::clicked, this, &QDialog::accept );

  {
    auto *actions = new QHBoxLayout();
    actions->addStretch( 1 );
    actions->addWidget( m_recoverButton );
    actions->addWidget( m_saveAsButton );
    actions->addWidget( m_discardButton );
    actions->addWidget( m_diagnosticsButton );
    actions->addWidget( m_continueButton );
    layout->addLayout( actions );
  }
  SicnuUi::markPrimary( m_recoverButton );
  SicnuUi::markSecondary( m_saveAsButton );
  SicnuUi::markSecondary( m_discardButton );
  SicnuUi::markSecondary( m_diagnosticsButton );
}

QString RecoveryDialog::chooseSaveAsPath()
{
  return QFileDialog::getSaveFileName(
    this, tr( "Save copy as new project" ),
    QStringLiteral( "recovered-project.qgs" ),
    tr( "QGIS Project Files (*.qgs);;All Files (*)" ) );
}

void RecoveryDialog::onRecover()
{
  const QString sidecarCopy = QString::fromStdString(
    AutosaveStore::sidecarProjectPathFor( m_context.sidecarProjectPath ) );

  QString target;
  if ( sender() == m_saveAsButton )
  {
    // Source gone (or explicit): copy the autosave project file to a
    // user-chosen location and open THAT — the sidecar stays untouched
    // until a successful save clears it.
    target = chooseSaveAsPath();
    if ( target.isEmpty() )
      return;
  }
  else
  {
    // In-place recover must open the user's project, not the sidecar.
    // openProjectFrom saves back to the path it was given, so opening the
    // sidecar project.qgs strands the recovered edits there. Copy onto the
    // original, then open that path. Do not remove the sidecar here: open
    // happens after the dialog, and a later successful save clears it.
    target = QString::fromStdString( m_context.sidecar.summary.sourceProjectPath );
    if ( target.isEmpty() )
      target = QString::fromStdString( m_context.sidecarProjectPath );
    if ( target.isEmpty() || !QFile::exists( target ) )
    {
      QMessageBox::warning(
        this, tr( "Session recovery" ),
        tr( "The source project file no longer exists; only saving the copy as a new project is possible" ) );
      return;
    }
  }
  // #2820: never delete the user's existing target before the copy
  // provably succeeds, and never treat a MISSING source as success
  // (the old `!QFile::exists(sidecarCopy) ||` arm did exactly that and
  // still reported "Autosave copy recovered"). Stage the copy beside the
  // target and publish atomically; any failure leaves the old target
  // untouched and keeps the dialog open. The sidecar file is not removed.
  if ( !QFile::exists( sidecarCopy ) )
  {
    QMessageBox::warning( this, tr( "Session recovery" ),
                          tr( "The autosave copy no longer exists:\n%1" ).arg( sidecarCopy ) );
    return;
  }
  const QString staged = QString::fromStdString(
    sicnu::geo::atomic_fs::reservedStagedPathFor( target.toStdString() ) );
  // UI3-02-F16: a leftover staged file on a read-only/locked path must be
  // reported, not silently leaked (the recovery target itself stays
  // untouched either way); a failed copy that left no file is silent.
  const auto dropStaged = [ &staged ] {
    if ( QFileInfo::exists( staged ) && !QFile::remove( staged ) )
      qWarning( "recovery: staged copy could not be removed: %s",
                qUtf8Printable( staged ) );
  };
  if ( !QFile::copy( sidecarCopy, staged ) )
  {
    dropStaged();
    QMessageBox::warning( this, tr( "Session recovery" ),
                          tr( "Cannot copy the autosave copy to:\n%1" ).arg( target ) );
    return;
  }
  try
  {
    sicnu::geo::atomic_fs::publishStagedFile( staged.toStdString(), target.toStdString() );
    m_recoveryProjectPath = target;
  }
  catch ( const std::exception &e )
  {
    dropStaged();
    QMessageBox::warning( this, tr( "Session recovery" ),
                          tr( "Cannot copy the autosave copy to:\n%1\n%2" )
                            .arg( target, QString::fromUtf8( e.what() ) ) );
    return;
  }
  m_action = RecoveryAction::Recover;
  sicnu::app::NotificationStore::instance().append(
    "session", "info", tr( "Session recovery" ).toStdString(),
    tr( "Autosave copy recovered: %1" ).arg( m_recoveryProjectPath ).toStdString() );
  accept();
}

void RecoveryDialog::onDiscard()
{
  // Destructive only after an explicit click; the markers go too (this
  // session continues normally).
  // UI3-02-F16: a sidecar that cannot be removed (directory read-only, file
  // held open on Windows) used to report "discarded" anyway — the copy then
  // reappeared as a recovery offer at the next start and the click had
  // silently done nothing. The failure is named and the dialog stays open,
  // the same contract as the failed-copy paths in onRecover().
  // clearSidecar returns true when the directory was already absent.
  // Claim "discarded" only when a sidecar directory was actually removed.
  const QString sidecarDir = QString::fromStdString(
    AutosaveStore::sidecarDirFor( m_context.sidecarProjectPath ) );
  const bool hadSidecar = !sidecarDir.isEmpty() && QFile::exists( sidecarDir );
  if ( hadSidecar
       && !AutosaveStore::clearSidecar( m_context.sidecarProjectPath ) )
  {
    QMessageBox::warning(
      this, tr( "Session recovery" ),
      tr( "Cannot discard the autosave copy:\n%1\nIt will be offered again at the next start." )
        .arg( QString::fromStdString( m_context.sidecarProjectPath ) ) );
    return;
  }
  m_action = RecoveryAction::Discard;
  if ( hadSidecar )
  {
    sicnu::app::NotificationStore::instance().append(
      "session", "warning", tr( "Session recovery" ).toStdString(),
      tr( "Autosave copy discarded: %1" )
        .arg( QString::fromStdString( m_context.sidecarProjectPath ) )
        .toStdString() );
  }
  accept();
}

void RecoveryDialog::onViewDiagnostics()
{
  if ( m_diagnosticsView->isVisible() )
  {
    m_diagnosticsView->hide();
    return;
  }
  QString text = tr( "Crash record unavailable." );
  if ( m_context.state == CrashRecord::StartupState::Crashed &&
       m_context.record.valid )
  {
    text = QStringLiteral( "signal: %1\ncrashedAtMs: %2\nbuildId: %3" )
             .arg( QString::fromStdString( m_context.record.signal ),
                   QString::number( m_context.record.crashedAtMs ),
                   QString::fromStdString( m_context.record.buildId ) );
    if ( m_context.record.notifications.isArray() )
    {
      text += tr( "\n\nRecent notifications (≤%1):\n" )
                .arg( m_context.record.notifications.size() );
      for ( const auto &note : m_context.record.notifications )
      {
        // #2822: a corrupted record can carry non-object entries or
        // wrong-typed fields — a bare asString() throws Json::LogicError
        // out of the GUI slot. Degrade to a placeholder, never crash.
        if ( !note.isObject() )
        {
          text += QStringLiteral( "- [?] %1\n" ).arg( tr( "unreadable notification entry" ) );
          continue;
        }
        const auto fieldText = []( const Json::Value &v ) -> QString {
          return v.isString() ? QString::fromStdString( v.asString() ) : QStringLiteral( "?" );
        };
        text += QStringLiteral( "- [%1] %2 %3\n" )
                  .arg( fieldText( note[ "severity" ] ),
                        fieldText( note[ "title" ] ),
                        fieldText( note[ "detail" ] ) );
      }
    }
    if ( m_context.record.tasks.isArray() )
    {
      text += tr( "\nRecent tasks (≤%1):\n" )
                .arg( m_context.record.tasks.size() );
      for ( const auto &task : m_context.record.tasks )
      {
        if ( !task.isObject() )
        {
          text += QStringLiteral( "- %1\n" ).arg( tr( "unreadable task entry" ) );
          continue;
        }
        const auto fieldText = []( const Json::Value &v ) -> QString {
          return v.isString() ? QString::fromStdString( v.asString() ) : QStringLiteral( "?" );
        };
        text += QStringLiteral( "- %1 (%2)\n" )
                  .arg( fieldText( task[ "name" ] ),
                        fieldText( task[ "status" ] ) );
      }
    }
  }
  else if ( m_context.state == CrashRecord::StartupState::Crashed )
  {
    text = tr( "Crash record corrupted: %1" ).arg( QString::fromStdString( m_context.record.error ) );
  }
  else
  {
    text = tr( "Unclean exit without a crash-signal record." );
  }
  if ( text.size() > kDiagnosticsViewMaxChars )
  {
    text.truncate( kDiagnosticsViewMaxChars );
    text += tr( "\n… (truncated; see the crash record file for the full content)" );
  }
  m_diagnosticsView->setPlainText( text );
  m_diagnosticsView->show();
  m_action = RecoveryAction::ViewDiagnosticsOnly;
}

} // namespace sicnu::app::session
