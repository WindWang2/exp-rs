// test_recovery_dialog.cpp — GOAL 02 WP-B: the startup recovery dialog's
// three choices (恢复 / 丢弃 / 查看诊断) each exercised against real sidecar
// and crash-record state; the save-as sub-path for a vanished source project
// (GOAL default 2). Drives the REAL RecoveryDialog offscreen through its
// button seams (chooseSaveAsPath overridden for the native-dialog path).
#include <vector>
#include "support/exprs_test_env.h"
#include <catch2/catch_test_macros.hpp>

#include "session/recovery_dialog.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTextEdit>
#include <QTimer>

#include <filesystem>
#include <fstream>
#include <string>
#include "support/sicnu_test_portability.h"

namespace
{

QApplication *ensureApp()
{
  static QApplication *app = nullptr;
  if ( !QCoreApplication::instance() )
  {
    int fake_argc = 1;
    char fake_argv_0[] = "test_recovery_dialog";
    char *fake_argv[] = { fake_argv_0, nullptr };
    app = new QApplication( fake_argc, fake_argv );
  }
  return static_cast<QApplication *>( QCoreApplication::instance() );
}

std::filesystem::path makeTempDir( const char *tag )
{
  static std::atomic<int> counter{ 0 };
  const auto base = std::filesystem::temp_directory_path() / "sicnu-recovery-tests";
  std::filesystem::create_directories( base );
  const auto dir = base / ( tag + std::to_string( sicnu_test::pid() ) + "-" +
                            std::to_string( counter.fetch_add( 1 ) ) );
  std::filesystem::create_directories( dir );
  // TE-16-F10: remove every temp directory created by this run at exit.
  struct Registry
  {
    std::vector<std::filesystem::path> dirs;
    std::filesystem::path baseDir;
    ~Registry()
    {
      std::error_code ec;
      for ( const auto &d : dirs )
        std::filesystem::remove_all( d, ec );
      std::filesystem::remove( baseDir, ec );
    }
  };
  static Registry registry;
  registry.baseDir = base;
  registry.dirs.push_back( dir );
  return dir;
}

using namespace sicnu::app::session;

/// Test seam subclass: the native save dialog becomes a fixed target path.
class TestableRecoveryDialog : public RecoveryDialog
{
  public:
    using RecoveryDialog::RecoveryDialog;
    QString saveAsTarget;
    int chooseCount = 0;

  protected:
    QString chooseSaveAsPath() override
    {
      ++chooseCount;
      return saveAsTarget;
    }
};

RecoveryContext makeContext( CrashRecord::StartupState state,
                             const std::string &projectPath )
{
  RecoveryContext context;
  context.state = state;
  if ( state == CrashRecord::StartupState::Crashed )
  {
    context.record.valid = true;
    context.record.buildId = "test-build";
    context.record.signal = "SIGSEGV";
    context.record.crashedAtMs = 1700000000000LL;
  }
  context.sidecarProjectPath = projectPath;
  if ( !projectPath.empty() )
    context.sidecar = AutosaveStore::readSidecar( projectPath );
  return context;
}

QPushButton *button( QDialog &dialog, const char *objectName )
{
  QPushButton *found = dialog.findChild<QPushButton *>( objectName );
  REQUIRE( found );
  return found;
}

} // namespace

TEST_CASE( "recovery dialog: 恢复 copies the sidecar onto the original and opens that path", "[recovery_dialog]" )
{
  ensureApp();
  const auto dir = makeTempDir( "recover" );
  const std::string project = ( dir / "survey.qgs" ).string();
  { std::ofstream out( project, std::ios::binary ); out << "<source/>"; }

  AutosaveSummary summary;
  summary.savedAtMs = 1700000000000LL;
  summary.sourceProjectPath = project;
  summary.summary = "2 图层";
  REQUIRE( AutosaveStore::writeSidecar( project, "<qgis/>", summary ).ok );

  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Crashed, project ) );
  REQUIRE( button( dialog, "sessionRecoveryRecoverButton" )->isEnabled() );

  button( dialog, "sessionRecoveryRecoverButton" )->click();
  REQUIRE( dialog.result() == static_cast<int>( QDialog::Accepted ) );
  REQUIRE( dialog.action() == RecoveryAction::Recover );
  // Next save follows the opened path, so recover must hand back the
  // original project — not the sidecar copy.
  REQUIRE( dialog.recoveryProjectPath().toStdString() == project );
  {
    std::ifstream in( project, std::ios::binary );
    std::ostringstream buffer;
    buffer << in.rdbuf();
    REQUIRE( buffer.str() == "<qgis/>" );
  }
  // The copy and marker survive the choice — the record is consumed by the
  // caller's archive step, never by the dialog. A failed open can still
  // recover from the sidecar.
  REQUIRE( AutosaveStore::sidecarExists( project ) );
  REQUIRE( std::filesystem::exists( AutosaveStore::sidecarProjectPathFor( project ) ) );
}

TEST_CASE( "recovery dialog: 丢弃 deletes the sidecar", "[recovery_dialog]" )
{
  ensureApp();
  const auto dir = makeTempDir( "discard" );
  const std::string project = ( dir / "gone.qgs" ).string();
  AutosaveSummary summary;
  summary.sourceProjectPath = project;
  REQUIRE( AutosaveStore::writeSidecar( project, "<qgis/>", summary ).ok );

  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Crashed, project ) );
  button( dialog, "sessionRecoveryDiscardButton" )->click();
  REQUIRE( dialog.action() == RecoveryAction::Discard );
  REQUIRE_FALSE( AutosaveStore::sidecarExists( project ) );
  REQUIRE_FALSE( std::filesystem::exists( AutosaveStore::sidecarDirFor( project ) ) );
}

TEST_CASE( "recovery dialog: 查看诊断 shows the record read-only", "[recovery_dialog]" )
{
  ensureApp();
  const auto dir = makeTempDir( "diagnostics" );
  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Crashed, "" ) );
  dialog.show();

  auto *view = dialog.findChild<QTextEdit *>( "sessionRecoveryDiagnostics" );
  REQUIRE( view );
  REQUIRE( view->isReadOnly() );
  REQUIRE_FALSE( view->isVisible() );

  button( dialog, "sessionRecoveryDiagnosticsButton" )->click();
  REQUIRE( view->isVisible() );
  REQUIRE( view->toPlainText().contains( QStringLiteral( "SIGSEGV" ) ) );
  REQUIRE( dialog.action() == RecoveryAction::ViewDiagnosticsOnly );

  // Toggling again hides it.
  button( dialog, "sessionRecoveryDiagnosticsButton" )->click();
  REQUIRE_FALSE( view->isVisible() );
}

TEST_CASE( "recovery dialog: vanished source offers ONLY 另存为新工程", "[recovery_dialog]" )
{
  ensureApp();
  const auto dir = makeTempDir( "vanished" );
  const std::string project = ( dir / "moved.qgs" ).string();
  AutosaveSummary summary;
  summary.savedAtMs = 1700000000000LL;
  summary.sourceProjectPath = project; // file itself never created
  REQUIRE( AutosaveStore::writeSidecar( project, "<qgis-copy/>", summary ).ok );

  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Unclean, project ) );
  REQUIRE_FALSE( button( dialog, "sessionRecoveryRecoverButton" )->isEnabled() );
  REQUIRE( button( dialog, "sessionRecoverySaveAsButton" )->isEnabled() );

  const std::string targetPath = ( dir / "restored.qgs" ).string();
  dialog.saveAsTarget = QString::fromStdString( targetPath );
  button( dialog, "sessionRecoverySaveAsButton" )->click();
  REQUIRE( dialog.chooseCount == 1 );
  REQUIRE( dialog.action() == RecoveryAction::Recover );
  REQUIRE( dialog.recoveryProjectPath() == dialog.saveAsTarget );
  REQUIRE( QFile::exists( dialog.saveAsTarget ) );
  // The sidecar stays: the copy session has not saved yet.
  REQUIRE( AutosaveStore::sidecarExists( project ) );
}

TEST_CASE( "recovery dialog: dismissal (reject) preserves the sidecar", "[recovery_dialog]" )
{
  // X / Escape → QDialog::reject → action None. The review contract: the
  // sidecar SURVIVES (the caller still archives the crash record, so the
  // prompt never re-appears, but nothing is destroyed by a dismissal).
  ensureApp();
  const auto dir = makeTempDir( "reject" );
  const std::string project = ( dir / "kept.qgs" ).string();
  AutosaveSummary summary;
  summary.sourceProjectPath = project;
  REQUIRE( AutosaveStore::writeSidecar( project, "<qgis/>", summary ).ok );

  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Crashed, project ) );
  dialog.reject();
  REQUIRE( dialog.action() == RecoveryAction::None );
  REQUIRE( AutosaveStore::sidecarExists( project ) );
}

TEST_CASE( "recovery dialog: save-as over an existing target succeeds", "[recovery_dialog]" )
{
  // The native chooser already confirmed the overwrite — QFile::copy's
  // refuse-to-overwrite must not turn the user's choice into an error
  // (review #2 F-07).
  ensureApp();
  const auto dir = makeTempDir( "overwrite" );
  const std::string project = ( dir / "moved.qgs" ).string();
  AutosaveSummary summary;
  summary.savedAtMs = 1700000000000LL;
  summary.sourceProjectPath = project;
  REQUIRE( AutosaveStore::writeSidecar( project, "<qgs-copy/>", summary ).ok );

  const QString existingTarget = QString::fromStdString(
    ( dir / "existing.qgs" ).string() );
  { std::ofstream out( existingTarget.toStdString(), std::ios::binary ); out << "<old/>"; }

  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Unclean, project ) );
  dialog.saveAsTarget = existingTarget;
  button( dialog, "sessionRecoverySaveAsButton" )->click();
  REQUIRE( dialog.action() == RecoveryAction::Recover );
  REQUIRE( dialog.recoveryProjectPath() == existingTarget );
  // The copy replaced the old content (the read-back is the proof).
  std::ifstream in( existingTarget.toStdString(), std::ios::binary );
  std::ostringstream buffer;
  buffer << in.rdbuf();
  REQUIRE( buffer.str() == "<qgs-copy/>" );
}

TEST_CASE( "recovery dialog: corrupted sidecar is refused but reported", "[recovery_dialog]" )
{
  ensureApp();
  const auto dir = makeTempDir( "corrupt" );
  const std::string project = ( dir / "torn.qgs" ).string();
  const auto sidecarDir = std::filesystem::path( AutosaveStore::sidecarDirFor( project ) );
  std::filesystem::create_directories( sidecarDir );
  { std::ofstream out( sidecarDir / "state.json", std::ios::binary ); out << "{ broken"; }

  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Crashed, project ) );
  REQUIRE_FALSE( button( dialog, "sessionRecoveryRecoverButton" )->isEnabled() );
  REQUIRE_FALSE( button( dialog, "sessionRecoverySaveAsButton" )->isEnabled() );

  auto *summary = dialog.findChild<QLabel *>( "sessionRecoverySummary" );
  REQUIRE( summary );
  // Crash summary rendered above; the sidecar card must name the corruption.
  bool corruptionMentioned = false;
  for ( QLabel *label : dialog.findChildren<QLabel *>() )
  {
    if ( label->text().contains( QStringLiteral( "autosave copy is corrupted" ) ) )
      corruptionMentioned = true;
  }
  REQUIRE( corruptionMentioned );
  // Files kept on disk (GOAL default 2).
  REQUIRE( std::filesystem::exists( sidecarDir / "state.json" ) );
}

TEST_CASE( "recovery dialog: Unclean state without sidecar disables recovery", "[recovery_dialog]" )
{
  ensureApp();
  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Unclean, "" ) );
  REQUIRE_FALSE( button( dialog, "sessionRecoveryRecoverButton" )->isEnabled() );
  REQUIRE_FALSE( button( dialog, "sessionRecoverySaveAsButton" )->isEnabled() );
  REQUIRE( button( dialog, "sessionRecoveryContinueButton" )->isEnabled() );

  button( dialog, "sessionRecoveryContinueButton" )->click();
  REQUIRE( dialog.action() == RecoveryAction::None );
}

#if !defined( Q_OS_WIN )
// UI3-02-F16: a sidecar that cannot be removed must NOT be reported as
// "discarded" — the copy would reappear as a recovery offer at the next
// start, the click having silently done nothing. The failure is named and
// the dialog stays open.
TEST_CASE( "recovery dialog: 丢弃 that cannot delete the sidecar is refused",
           "[recovery_dialog][w2-r10]" )
{
  ensureApp();
  const auto dir = makeTempDir( "discard-locked" );
  const std::string project = ( dir / "locked.qgs" ).string();
  AutosaveSummary summary;
  summary.sourceProjectPath = project;
  REQUIRE( AutosaveStore::writeSidecar( project, "<qgis/>", summary ).ok );
  const auto sidecarDir = std::filesystem::path( AutosaveStore::sidecarDirFor( project ) );

  // Make the sidecar's entries undeletable: no write permission on their
  // directory. Restored on every exit path so the temp registry can clean up.
  struct PermissionGuard
  {
    std::filesystem::path dir;
    explicit PermissionGuard( std::filesystem::path p ) : dir( std::move( p ) )
    {
      std::filesystem::permissions( dir, std::filesystem::perms::owner_write,
                                    std::filesystem::perm_options::remove );
    }
    ~PermissionGuard()
    {
      std::error_code ec;
      std::filesystem::permissions( dir, std::filesystem::perms::owner_write,
                                    std::filesystem::perm_options::add, ec );
    }
  } lock( sidecarDir );
  if ( AutosaveStore::clearSidecar( project ) )
    SKIP( "root (or an ACL) bypasses the permission denial: scenario cannot be built here" );

  TestableRecoveryDialog dialog( makeContext( CrashRecord::StartupState::Crashed, project ) );

  // Dismiss the modal warning from inside its nested event loop and record
  // that it was shown.
  bool warned = false;
  QTimer dismiss;
  dismiss.setSingleShot( true );
  QObject::connect( &dismiss, &QTimer::timeout, &dialog, [ &warned ] {
    for ( QWidget *w : QApplication::topLevelWidgets() )
    {
      if ( auto *box = qobject_cast<QMessageBox *>( w ); box && box->isVisible() )
      {
        warned = true;
        box->accept();
      }
    }
  } );
  dismiss.start( 50 );
  button( dialog, "sessionRecoveryDiscardButton" )->click();
  dismiss.stop();

  REQUIRE( warned );
  REQUIRE( dialog.action() == RecoveryAction::None );
  REQUIRE( dialog.result() != QDialog::Accepted );
  REQUIRE( AutosaveStore::sidecarExists( project ) );
}
#endif
