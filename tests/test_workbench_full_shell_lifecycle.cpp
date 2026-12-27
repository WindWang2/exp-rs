// test_workbench_full_shell_lifecycle.cpp — the full-shell/offscreen fixture
//
// The #1284 track delivered four component-level fixtures (session boundary,
// secondary view session, designer lifecycle, spatial tool registration) and
// recorded the full shell as future work: combined
// project+docks+editing+mission+lab+store state was never exercised by a
// test, and the window's own lifecycle entry points were unreachable because
// they sat behind QFileDialog. The shell now exposes dialog-free entry
// points (openProjectFrom / saveProjectAsTo) and read-only projections of
// the state whose binding IS the lifecycle contract (projectContext,
// secondaryMapSession, watchedMissionSidecars, lab recording getters).
//
// This suite drives the REAL QgisDesktopWindow offscreen through whole
// lifecycle stories:
//
//   1. open good A → probe-refused open of B → the session is still A's and
//      a save still targets A (the failed target can never be adopted, and
//      never gets overwritten);
//   2. A → new project → B: lab recording context, mission context and the
//      active map tool are reset at the story boundary, then re-bound to B;
//   3. Save As rebinds identity + governance store + mission sidecar
//      watcher; a failed Save As rolls identity/store/watcher back;
//   4. secondary view close→reopen keeps exactly one live engine view and a
//      fresh pixel-sync controller;
//   5. a layout designer left open retires when its layout dies at the
//      project clear;
//   6. close honours the shutdown policy: a refusing dirty bench aborts the
//      close; the unsaved-project prompt can abort or discard it.
//
// Modal QMessageBox calls inside these paths (open failure warning, unsaved
// prompt) are answered by a scheduled dismisser — dialog plumbing, not race
// timing: the nested exec() loop of the box runs the queued callbacks.
#include <catch2/catch_test_macros.hpp>
#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include "support/qt_lifecycle.h"
#include "support/qsettings_redirect.h"
#include "support/bounded_wait.h"

#include "main_window.h"
#include "app/design_tokens.h"
#include "dialogs/sicnu_algorithm_dialog.h"
#include "project_context.h"
#include "shell/secondary_map_view_session.h"
#include "workbench/workbench_host.h"
#include "workbench/inspector_host.h"
#include "workbench/dataset_experiment_panel.h"
#include "workbench/model_workbench_panel.h"
#include "workbench/temporal_workbench_panel.h"

#include <QApplication>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QVariant>
#include <QWidget>
#include <QtTest>

#include <layout/qgslayoutdesignerdialog.h>
#include <processing/qgsprocessingalgorithm.h>
#include <processing/qgsprocessingparameters.h>
#include <processing/qgsprocessingprovider.h>
#include <processing/qgsprocessingregistry.h>
#include <qgsapplication.h>
#include <qgsmapcanvas.h>
#include <qgsmaptool.h>
#include <qgsmaptoolpan.h>
#include <qgsproject.h>
#include <qgsrectangle.h>

CATCH_REGISTER_LISTENER( sicnu::test::qtlifecycle::TeardownListener )

namespace
{

int fake_argc = 1;
char fake_argv0[] = "test_workbench_full_shell_lifecycle";
char *fake_argv[] = { fake_argv0, nullptr };

QApplication *ensureApp()
{
  static exprs_test::QSettingsUserRootRedirect settingsRoot;
  if ( !QCoreApplication::instance() )
  {
    // The full shell needs widget platform support; CI hosts have none.
    qputenv( "QT_QPA_PLATFORM", "offscreen" );
    // Hermetic QSettings: the window saves/restores dock state and reads
    // preferences through the default QSettings constructor. A per-process
    // namespace keeps runs independent and never touches user config.
    QCoreApplication::setOrganizationName( QStringLiteral( "sicnu-selftest" ) );
    QCoreApplication::setApplicationName( QStringLiteral( "full-shell-lifecycle" ) );
    QSettings::setDefaultFormat( QSettings::IniFormat );
    QApplication *app = new QApplication( fake_argc, fake_argv );
    QSettings().clear(); // drop any state a previous run of this suite saved
    return app;
  }
  return static_cast<QApplication *>( QCoreApplication::instance() );
}

/// Dismiss up to @p budget modal QMessageBoxes as they appear, clicking
/// @p button when non-null (fallback: close). Each dismissal schedules the
/// next probe, so a chain covers a story that pops several dialogs.
void armModalAnswer( QMessageBox::StandardButton button, int budget = 6 )
{
  if ( budget <= 0 )
    return;
  QTimer::singleShot( 0, ensureApp(), [button, budget] {
    if ( QWidget *modal = QApplication::activeModalWidget() )
    {
      if ( QMessageBox *box = qobject_cast<QMessageBox *>( modal ) )
      {
        if ( button != QMessageBox::NoButton )
        {
          if ( QAbstractButton *target = box->button( button ) )
          {
            target->click();
          }
          else
          {
            box->close();
          }
        }
        else
        {
          box->close();
        }
      }
      else
      {
        modal->close();
      }
    }
    armModalAnswer( button, budget - 1 );
  } );
}

/// A well-formed project file the real parser accepts.
bool writeValidProject( const QString &path )
{
  QgsProject probe;
  return probe.write( path );
}

QByteArray readBytes( const QString &path )
{
  QFile f( path );
  if ( !f.open( QIODevice::ReadOnly ) )
    return QByteArray();
  return f.readAll();
}

/// A dirty bench that refuses close — the shutdown policy's first stage.
class RefusingBench : public QObject, public sicnu::app::IWorkbench
{
    Q_OBJECT
  public:
    RefusingBench() { setObjectName( QStringLiteral( "testRefusingBench" ) ); }
    QString id() const override { return QStringLiteral( "test-refusing" ); }
    QString title() const override { return QStringLiteral( "测试工作台" ); }
    QIcon icon() const override { return QIcon(); }
    QWidget *primaryWidget() override { return nullptr; }
    void activate() override {}
    bool isActive() const override { return false; }
    bool isDirty() const override { return m_dirty; }
    bool requestClose() override { return !m_refuse; }
    sicnu::app::WorkbenchFeatures features() const override
    {
      using F = sicnu::app::WorkbenchFeature;
      return F::ExternalWindow;
    }
    void setRefusing( bool refuse )
    {
      m_refuse = refuse;
      m_dirty = refuse;
    }

  private:
    bool m_refuse = true;
    bool m_dirty = true;
};


struct ShellFixture
{
  QgisDesktopWindow window;

  ShellFixture()
  {
    window.show();
    QTest::qWaitForWindowExposed( &window );
  }

  ~ShellFixture()
  {
    // Containment for the pre-existing InspectorHost teardown UAF (#2808):
    // QWidget's base destructor deletes child sections after the host's
    // m_sections member is gone, so registerSection's destroyed callback
    // mutates a dead QList (flaky SIGABRT / heap corruption in teardown).
    // The product fix (d714693bf2) rides PR #2863, which owns inspector_host.*;
    // delete the sections while the host is alive (sixth-wave containment
    // precedent, see test_session_window_wiring.cpp).
    for ( sicnu::app::InspectorHost *host : window.findChildren<sicnu::app::InspectorHost *>() )
      for ( sicnu::app::InspectorSection *section : host->sections() )
        delete section;
  }
};

/// Two sibling projects in Unicode directories — the combined lifecycle
/// must hold on non-ASCII paths (Save As targets, sidecars, stores).
struct ProjectPair
{
  QTemporaryDir tmp;
  QString dirA;
  QString dirB;
  QString pathA;
  QString pathB;

  ProjectPair()
  {
    REQUIRE( tmp.isValid() );
    dirA = tmp.filePath( QStringLiteral( "项目甲" ) );
    dirB = tmp.filePath( QStringLiteral( "项目乙" ) );
    REQUIRE( QDir().mkpath( dirA ) );
    REQUIRE( QDir().mkpath( dirB ) );
    pathA = QDir( dirA ).filePath( QStringLiteral( "工程A.qgs" ) );
    pathB = QDir( dirB ).filePath( QStringLiteral( "工程B.qgs" ) );
    REQUIRE( writeValidProject( pathA ) );
    REQUIRE( writeValidProject( pathB ) );
  }

  QString sidecarA() const { return QDir( dirA ).filePath( QStringLiteral( "工程A.mission.json" ) ); }
  QString sidecarB() const { return QDir( dirB ).filePath( QStringLiteral( "工程B.mission.json" ) ); }
  QString storeA() const { return QDir( dirA ).filePath( QStringLiteral( "工程A.governance.db" ) ); }
  QString storeB() const { return QDir( dirB ).filePath( QStringLiteral( "工程B.governance.db" ) ); }
};

} // namespace

TEST_CASE( "Full shell: probe-refused open leaves the live session and its save target untouched",
           "[app][full_shell][open_fail]" )
{
  ensureApp();
  ShellFixture fx;
  ProjectPair projects;

  REQUIRE( fx.window.openProjectFrom( projects.pathA ) );
  CHECK( fx.window.windowTitle().contains( QStringLiteral( "工程A" ) ) );
  CHECK( QgsProject::instance()->fileName() == projects.pathA );
  REQUIRE( fx.window.projectContext() );
  CHECK( fx.window.projectContext()->workspaceService().isStoreOpen() );
  CHECK( QFile::exists( projects.storeA() ) );

  // A corrupt target next door: the probe refuses it, the live session
  // (identity, store, title) must not budge.
  const QString corrupt = projects.tmp.filePath( QStringLiteral( "损坏.qgs" ) );
  {
    QFile f( corrupt );
    REQUIRE( f.open( QIODevice::WriteOnly | QIODevice::Truncate ) );
    f.write( "this is not a project document\n" );
  }
  const QByteArray corruptBefore = readBytes( corrupt );

  armModalAnswer( QMessageBox::Ok );
  CHECK( !fx.window.openProjectFrom( corrupt ) );

  CHECK( fx.window.windowTitle().contains( QStringLiteral( "工程A" ) ) );
  CHECK( QgsProject::instance()->fileName() == projects.pathA );
  CHECK( fx.window.projectContext()->workspaceService().isStoreOpen() );
  CHECK( readBytes( corrupt ) == corruptBefore );

  // The point of the old-or-new contract: a save after the failed open
  // writes THE OPEN PROJECT, never the refused target.
  armModalAnswer( QMessageBox::Ok );
  fx.window.saveProject();
  CHECK( QgsProject::instance()->fileName() == projects.pathA );
  CHECK( QFile::exists( projects.pathA ) );
  CHECK( readBytes( corrupt ) == corruptBefore );
}

TEST_CASE( "Full shell: new project resets story state, open re-binds it",
           "[app][full_shell][story_boundary]" )
{
  ensureApp();
  ShellFixture fx;
  ProjectPair projects;

  REQUIRE( fx.window.openProjectFrom( projects.pathA ) );
  // Auto lab recording (opt-out default) binds A's experiment db.
  CHECK( fx.window.labExperimentDbPath()
         == QDir( projects.dirA ).filePath( QStringLiteral( ".sicnu/lab/experiments.db" ) ) );
  CHECK( fx.window.labExperimentId() == QStringLiteral( "lab-工程A" ) );
  // Simulate the live mission a studio/agent session left behind.
  fx.window.missionContext().missionId = QStringLiteral( "mission-from-A" );
  // And a non-pan active tool: the session owns an interaction context.
  fx.window.selectFeatures();
  QgsMapTool *active = fx.window.mapCanvas()->mapTool();
  REQUIRE( active );
  CHECK( QLatin1String( active->metaObject()->className() )
         != QLatin1String( "QgsMapToolPan" ) );

  // A fresh open can already carry the modified marker (CRS/serializer
  // restoration re-stamps state during the read), so New Project legitimately
  // runs the unsaved-changes prompt: answer with Discard — the interactive
  // equivalent of dropping A's story.
  armModalAnswer( QMessageBox::Discard );
  fx.window.newProject();

  // The empty session owns no story and no tool context.
  CHECK( fx.window.labExperimentDbPath().isEmpty() );
  CHECK( fx.window.labExperimentId().isEmpty() );
  CHECK( fx.window.labWorkspaceRoot().isEmpty() );
  CHECK( fx.window.missionContext().missionId.isEmpty() );
  CHECK( qobject_cast<QgsMapToolPan *>( fx.window.mapCanvas()->mapTool() ) );
  CHECK( QgsProject::instance()->fileName().isEmpty() );
  CHECK( fx.window.windowTitle().contains( QStringLiteral( "Untitled Project" ) ) );

  // Opening B re-binds the story to B — nothing from A leaks in.
  REQUIRE( fx.window.openProjectFrom( projects.pathB ) );
  CHECK( QgsProject::instance()->fileName() == projects.pathB );
  CHECK( fx.window.labExperimentDbPath()
         == QDir( projects.dirB ).filePath( QStringLiteral( ".sicnu/lab/experiments.db" ) ) );
  CHECK( fx.window.labExperimentId() == QStringLiteral( "lab-工程B" ) );
  CHECK( fx.window.missionContext().missionId != QStringLiteral( "mission-from-A" ) );
}

TEST_CASE( "Full shell: a new project cannot export the previous experiment's runs",
           "[app][full_shell][story_boundary][report]" )
{
  ensureApp();
  ShellFixture fx;
  ProjectPair projects;
  REQUIRE( fx.window.openProjectFrom( projects.pathA ) );
  {
    sicnu::experiment::ExperimentStore store;
    REQUIRE( store.open( fx.window.labExperimentDbPath() ) );
    sicnu::experiment::ExperimentRun run;
    run.setRunId( QStringLiteral( "report-from-A" ) );
    run.setExperimentId( fx.window.labExperimentId() );
    run.setAlgorithmId( QStringLiteral( "rs:test" ) );
    REQUIRE( store.upsertRun( run ).has_value() );
  }

  // Stop at the first dialog. A run available for export prompts for a
  // student; the empty session must instead explain there is no experiment.
  auto exportPromptsForStudent = [&] {
    bool prompted = false;
    QTimer dismiss;
    dismiss.setSingleShot( true );
    QObject::connect( &dismiss, &QTimer::timeout, [&] {
      auto *dialog = qobject_cast<QDialog *>( QApplication::activeModalWidget() );
      if ( dialog )
      {
        prompted = qobject_cast<QInputDialog *>( dialog ) != nullptr;
        dialog->reject();
      }
    } );
    dismiss.start( 0 );
    fx.window.exportLabReport();
    return prompted;
  };
  REQUIRE( exportPromptsForStudent() );
  QgsProject::instance()->setDirty( false );
  fx.window.newProject();
  REQUIRE( fx.window.labExperimentId().isEmpty() );
  CHECK_FALSE( exportPromptsForStudent() );
}

TEST_CASE( "Full shell: Save As rebinds store and mission watcher, failed Save As rolls identity back",
           "[app][full_shell][save_as]" )
{
  ensureApp();
  ShellFixture fx;
  ProjectPair projects;

  REQUIRE( fx.window.openProjectFrom( projects.pathA ) );
  auto &workspace = fx.window.projectContext()->workspaceService();
  const QString datasetName = QStringLiteral( "save-as-regression-training" );
  const auto dataset = workspace.createDataset( datasetName, sicnu::workspace::DatasetKind::Training );
  REQUIRE_FALSE( dataset.isNull() );
  // First save publishes the mission sidecar next to A (first publication).
  armModalAnswer( QMessageBox::Ok );
  fx.window.saveProject();
  CHECK( QFile::exists( projects.sidecarA() ) );

  // Save As to the Unicode sibling: identity, governance store, mission
  // authority ref and the out-of-process watcher must all move to the new
  // file. A stale projectRef is not cosmetic — mission reconciliation
  // refuses to run while it differs from the open file.
  REQUIRE( fx.window.saveProjectAsTo( projects.pathB ) );
  CHECK( QgsProject::instance()->fileName() == projects.pathB );
  CHECK( fx.window.windowTitle().contains( QStringLiteral( "工程B" ) ) );
  CHECK( fx.window.projectContext()->workspaceService().isStoreOpen() );
  CHECK( fx.window.missionContext().projectRef == projects.pathB );
  CHECK( QFile::exists( projects.storeB() ) );
  CHECK( QFile::exists( projects.sidecarB() ) );
  CHECK( fx.window.watchedMissionSidecars()
         == QStringList{ projects.sidecarB() } );
  REQUIRE( workspace.dataset( dataset.toString() ).has_value() );
  fx.window.saveProject();
  CHECK( readBytes( projects.pathB ).contains( datasetName.toUtf8() ) );

  // Failed Save As: the target is an existing DIRECTORY, so the write must
  // refuse before the transaction mutates anything. Identity, store binding,
  // mission ref and watcher stay on B — and B's bytes are exactly what
  // they were.
  const QString dirTarget = projects.tmp.filePath( QStringLiteral( "目标目录" ) );
  REQUIRE( QDir().mkpath( dirTarget ) );
  const QByteArray projectBBefore = readBytes( projects.pathB );
  armModalAnswer( QMessageBox::Ok );
  CHECK( !fx.window.saveProjectAsTo( dirTarget ) );
  CHECK( QgsProject::instance()->fileName() == projects.pathB );
  CHECK( fx.window.windowTitle().contains( QStringLiteral( "工程B" ) ) );
  CHECK( fx.window.projectContext()->workspaceService().isStoreOpen() );
  CHECK( fx.window.missionContext().projectRef == projects.pathB );
  CHECK( fx.window.missionRuntime().context.projectRef == projects.pathB );
  CHECK( fx.window.watchedMissionSidecars()
         == QStringList{ projects.sidecarB() } );
  CHECK( readBytes( projects.pathB ) == projectBBefore );

  // A DOOMED write: QgsProject::write emits writeProject (running the
  // mission publication into the live runtime context) BEFORE it touches
  // the target. A non-directory parent fails the write only afterwards — every
  // re-homed ref, including m_missionRuntime.context.projectRef, must roll
  // back, and no orphan sidecar may survive beside the refused target.
  // Permission bits on directories do not prevent writes on Windows (or
  // when running as root). A regular file in the parent path fails reliably.
  const QString roDir = projects.tmp.filePath( QStringLiteral( "非目录文件" ) );
  QFile blockedParent( roDir );
  REQUIRE( blockedParent.open( QIODevice::WriteOnly ) );
  blockedParent.close();
  armModalAnswer( QMessageBox::Ok, 4 );
  CHECK( !fx.window.saveProjectAsTo(
      QDir( roDir ).filePath( QStringLiteral( "只读工程.qgs" ) ) ) );
  CHECK( QgsProject::instance()->fileName() == projects.pathB );
  CHECK( fx.window.missionContext().projectRef == projects.pathB );
  CHECK( fx.window.missionRuntime().context.projectRef == projects.pathB );
  CHECK( fx.window.watchedMissionSidecars()
         == QStringList{ projects.sidecarB() } );
  // No orphan sidecar may survive the rollback. Note the path under roDir is
  // NOT a meaningful oracle: its parent component is a regular file, so no
  // implementation could ever create anything there and the check would pass
  // vacuously. The physically possible drop sites for a misrouted
  // publication are beside the current project and in the scratch root —
  // those must genuinely stay clean.
  CHECK( !QFile::exists(
      QDir( projects.dirB ).filePath( QStringLiteral( "只读工程.mission.json" ) ) ) );
  CHECK( !QFile::exists(
      projects.tmp.filePath( QStringLiteral( "只读工程.mission.json" ) ) ) );
  CHECK( readBytes( projects.pathB ) == projectBBefore );
}

TEST_CASE( "Full shell: secondary view reopen keeps one engine view and a live sync",
           "[app][full_shell][secondary_view]" )
{
  ensureApp();
  ShellFixture fx;
  ProjectPair projects;
  REQUIRE( fx.window.openProjectFrom( projects.pathA ) );
  REQUIRE( fx.window.projectContext() );

  for ( int cycle = 1; cycle <= 3; ++cycle )
  {
    INFO( "reopen cycle " << cycle );
    fx.window.openSecondaryMapView();
    SecondaryMapSession *session = fx.window.secondaryMapSession();
    REQUIRE( session );
    REQUIRE( session->isOpen() );
    // The pixel-sync controller must exist on EVERY open (the B2 contract).
    CHECK( session->syncController() );
    // Main + exactly one live secondary engine view — never an accumulation.
    CHECK( fx.window.projectContext()->views().size() == 2 );

    // The secondary follows the primary's extent center.
    fx.window.mapCanvas()->setExtent(
        QgsRectangle( 100, 100, 200, 200 ), false );
    fx.window.mapCanvas()->refresh();
    QTest::qWait( 60 );

    fx.window.closeSecondaryMapView();
    CHECK( !session->isOpen() );
    CHECK( fx.window.projectContext()->views().size() == 1 );
  }

  // After the last close the session must be fully re-openable.
  fx.window.openSecondaryMapView();
  CHECK( fx.window.secondaryMapSession()->syncController() );
  fx.window.closeSecondaryMapView();
}

TEST_CASE( "Full shell: designer left open retires when the project clears its layout",
           "[app][full_shell][designer]" )
{
  ensureApp();
  ShellFixture fx;
  ProjectPair projects;
  REQUIRE( fx.window.openProjectFrom( projects.pathA ) );

  fx.window.newLayout();
  QPointer<QgsLayoutDesignerDialog> designer =
      fx.window.findChild<QgsLayoutDesignerDialog *>();
  REQUIRE( !designer.isNull() );

  // The clear removes the layout through the manager; the designer's
  // QObject-destroyed defense must retire it instead of dangling. The
  // unsaved-changes prompt may legitimately appear for the fresh open —
  // discard A's story.
  armModalAnswer( QMessageBox::Discard );
  fx.window.newProject();
  CHECK( sicnu_test::waitUntil(
      [&designer]() {
          QTest::qWait( 5 );
          return designer.isNull();
      },
      5000, [] { return "layout designer retires after the window is replaced"; } ) );
  CHECK( designer.isNull() );
}

TEST_CASE( "Full shell: close honours the shutdown policy and the unsaved prompt",
           "[app][full_shell][shutdown]" )
{
  ensureApp();
  ShellFixture fx;
  ProjectPair projects;
  REQUIRE( fx.window.openProjectFrom( projects.pathA ) );

  RefusingBench bench;
  REQUIRE( fx.window.workbenchHost()->registerWorkbench( &bench ) );

  // Stage 1 of the shutdown policy: a dirty bench that refuses to close
  // aborts the quit before any project-level prompt.
  bench.setRefusing( true );
  fx.window.close();
  CHECK( fx.window.isVisible() );

  bench.setRefusing( false );
  // The next close proceeds without a prompt ONLY because the project is
  // clean. That precondition was previously assumed, not asserted: if a
  // regression ever dirties the project here, close() enters the unsaved-
  // changes prompt's nested exec with no armed answer and the test hangs
  // instead of failing. Pin the precondition so the failure is legible.
  REQUIRE_FALSE( QgsProject::instance()->isDirty() );
  fx.window.close();
  CHECK( !fx.window.isVisible() );

  // Reopen the shell story: an unsaved project close must ask, and Cancel
  // must keep the window up.
  QgisDesktopWindow window2;
  window2.show();
  QTest::qWaitForWindowExposed( &window2 );
  REQUIRE( window2.openProjectFrom( projects.pathA ) );
  QgsProject::instance()->setDirty( true );

  // The armed answer fires inside the prompt's own nested exec loop.
  armModalAnswer( QMessageBox::Cancel, 1 );
  window2.close();
  CHECK( sicnu_test::waitUntil(
      [ &window2 ] { return window2.isVisible(); }, 1000,
      [] { return "window stays visible after cancelling the discard prompt"; } ) );

  // Second close: discard the changes → the window really goes away.
  armModalAnswer( QMessageBox::Discard, 1 );
  window2.close();
  CHECK( sicnu_test::waitUntil(
      [&window2]() {
          QTest::qWait( 5 );
          return !window2.isVisible();
      },
      5000, [] { return "window closes after discarding unsaved changes"; } ) );
  CHECK( !window2.isVisible() );
}

TEST_CASE( "Full shell: saved layout state that cannot be restored is dropped, not retried forever",
           "[app][full_shell][restore_state][b12]" )
{
  ensureApp();
  {
    QSettings settings;
    settings.clear();
    // A same-version but corrupt state blob: restoreState() refuses it.
    // Pre-B12 the return value was ignored and the blob came back on every
    // launch; the contract now is drop-once so the next savePanelState
    // rewrites real state.
    settings.setValue( QStringLiteral( "mainwindow/shellLayoutVersion" ), 11 );
    settings.setValue( QStringLiteral( "mainwindow/state" ),
                       QByteArray( "not-a-valid-qmainwindow-state-blob" ) );
    // Geometry: garbage bytes must be dropped too. (No leading NUL: a
    // QByteArray literal truncates there and the poison would become an
    // empty — skipped — entry.)
    settings.setValue( QStringLiteral( "mainwindow/geometry" ),
                       QByteArray( "junk-that-is-not-window-geometry" ) );
  }

  ShellFixture fx;

  QSettings settings;
  CHECK( !settings.contains( QStringLiteral( "mainwindow/state" ) ) );
  CHECK( !settings.contains( QStringLiteral( "mainwindow/geometry" ) ) );
  // The constructor's restore path re-stamps the contract version it
  // accepts (a ShellFixture ctor ran with the corrupt entries present, so
  // the version key itself is untouched state — still 11).
  CHECK( settings.value( QStringLiteral( "mainwindow/shellLayoutVersion" ) )
             .toInt() == 11 );

  // A state saved by a NEWER shell must be neither interpreted nor
  // destroyed by this older binary: version and state stay exactly as the
  // newer shell wrote them (an alternating-version user keeps the newer
  // layout).
  {
    QSettings newer;
    newer.setValue( QStringLiteral( "mainwindow/shellLayoutVersion" ), 99 );
    newer.setValue( QStringLiteral( "mainwindow/state" ),
                    QByteArray( "future-layout-state" ) );
  }
  {
    ShellFixture fx2;
    fx2.window.close();
    QSettings after;
    CHECK( after.value( QStringLiteral( "mainwindow/state" ) ).toByteArray()
           == QByteArray( "future-layout-state" ) );
    CHECK( after.value( QStringLiteral( "mainwindow/shellLayoutVersion" ) )
               .toInt() == 99 );
  }
}

TEST_CASE( "Full shell: right workbenches share tabs and temporal summary is managed",
           "[app][full_shell][workbench_layout]" )
{
  ensureApp();
  ShellFixture fx;
  auto *temporal = fx.window.findChild<sicnu::app::TemporalWorkbenchPanel *>(
      QStringLiteral( "rsTemporalWorkbenchDock" ) );
  auto *model = fx.window.findChild<sicnu::app::ModelWorkbenchPanel *>(
      QStringLiteral( "rsModelWorkbenchDock" ) );
  auto *dataset = fx.window.findChild<sicnu::app::DatasetExperimentPanel *>(
      QStringLiteral( "rsDatasetExperimentDock" ) );
  REQUIRE( temporal != nullptr );
  REQUIRE( model != nullptr );
  REQUIRE( dataset != nullptr );

  fx.window.showTemporalWorkbench();
  fx.window.showModelBench();
  fx.window.showDatasetExperimentBench();
  const auto tabs = fx.window.tabifiedDockWidgets( temporal );
  CHECK( tabs.contains( model ) );
  CHECK( tabs.contains( dataset ) );

  auto *summary = temporal->findChild<QLineEdit *>(
      QStringLiteral( "rsTemporalCollectionSummary" ) );
  REQUIRE( summary != nullptr );
  REQUIRE( summary->parentWidget()->layout() != nullptr );
  CHECK( summary->parentWidget()->layout()->indexOf( summary ) >= 0 );
  CHECK( temporal->findChild<QPushButton *>(
             QStringLiteral( "rsTemporalCreateCollection" ) ) != nullptr );
}

TEST_CASE( "Full shell: model device filters are truthful and status is prominent",
           "[app][full_shell][model_filter]" )
{
  ensureApp();
  ShellFixture fx;
  auto *panel = fx.window.findChild<sicnu::app::ModelWorkbenchPanel *>(
      QStringLiteral( "rsModelWorkbenchDock" ) );
  REQUIRE( panel != nullptr );
  auto *filter = panel->findChild<QComboBox *>( QStringLiteral( "rsModelDeviceFilter" ) );
  auto *table = panel->findChild<QTableWidget *>( QStringLiteral( "rsModelTable" ) );
  REQUIRE( filter != nullptr );
  REQUIRE( table != nullptr );
  REQUIRE( table->columnCount() == 6 );
  // item()/horizontalHeaderItem() return nullptr for unset cells — a null
  // dereference crashes the binary instead of reporting the failed lookup.
  REQUIRE( table->horizontalHeaderItem( 1 ) != nullptr );
  CHECK( table->horizontalHeaderItem( 1 )->text().contains( QStringLiteral( "Status" ) ) );

  filter->setCurrentIndex( 1 ); // CPU Only
  const int cpuRows = table->rowCount();
  REQUIRE( cpuRows > 0 );
  for ( int row = 0; row < cpuRows; ++row )
  {
    REQUIRE( table->item( row, 1 ) != nullptr ); // readiness is now column 1
    REQUIRE( table->item( row, 4 ) != nullptr );
    CHECK( table->item( row, 4 )->text() == QStringLiteral( "CPU" ) );
  }
  filter->setCurrentIndex( 0 ); // All Devices
  CHECK( table->rowCount() >= cpuRows );
}

TEST_CASE( "Dataset, experiment and run catalogs page beyond the first 500 rows",
           "[app][full_shell][catalog_paging]" )
{
  ensureApp();
  ShellFixture fx;
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );
  const QString datasetPath = dir.filePath( QStringLiteral( "datasets.db" ) );
  {
    sicnu::dataset::DatasetStore store;
    REQUIRE( store.open( datasetPath ) );
    for ( int i = 0; i < 501; ++i )
      REQUIRE( store.createDataset( sicnu::dataset::DatasetId::generate(),
                                    QStringLiteral( "dataset-%1" ).arg( i ) ).has_value() );
  }

  sicnu::app::DatasetExperimentPanel panel;
  REQUIRE( panel.openDatasetStoreAtPath( datasetPath ) );
  auto *datasets = panel.findChild<QComboBox *>( QStringLiteral( "rsDatasetCombo" ) );
  auto *nextDataset = panel.findChild<QPushButton *>( QStringLiteral( "rsDatasetNextPage" ) );
  auto *prevDataset = panel.findChild<QPushButton *>( QStringLiteral( "rsDatasetPrevPage" ) );
  REQUIRE( datasets != nullptr );
  REQUIRE( nextDataset != nullptr );
  REQUIRE( prevDataset != nullptr );
  CHECK( datasets->count() == 500 );
  REQUIRE( nextDataset->isEnabled() );
  nextDataset->click();
  CHECK( datasets->count() == 1 );
  CHECK( prevDataset->isEnabled() );
  prevDataset->click();
  CHECK( datasets->count() == 500 );

  const QString experimentPath = dir.filePath( QStringLiteral( "experiments.db" ) );
  {
    sicnu::experiment::ExperimentStore store;
    REQUIRE( store.open( experimentPath ) );
    for ( int i = 0; i < 501; ++i )
    {
      sicnu::experiment::Experiment experiment;
      experiment.setExperimentId( QStringLiteral( "experiment-%1" ).arg( i ) );
      experiment.setName( QStringLiteral( "Experiment %1" ).arg( i ) );
      experiment.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
      REQUIRE( store.upsertExperiment( experiment ).has_value() );
    }
    sicnu::experiment::Experiment experiment;
    experiment.setExperimentId( QStringLiteral( "experiment-with-runs" ) );
    experiment.setName( QStringLiteral( "Experiment with runs" ) );
    experiment.setCreatedAtUtc( QDateTime::currentDateTimeUtc() );
    REQUIRE( store.upsertExperiment( experiment ).has_value() );
    QVector<sicnu::experiment::ExperimentRun> runs;
    runs.reserve( 501 );
    for ( int i = 0; i < 501; ++i )
    {
      sicnu::experiment::ExperimentRun run;
      run.setRunId( QStringLiteral( "run-%1" ).arg( i ) );
      run.setExperimentId( experiment.experimentId() );
      run.setAlgorithmId( QStringLiteral( "rs:test" ) );
      runs.append( run );
    }
    REQUIRE( store.upsertRunsBatch( runs ).has_value() );
  }

  REQUIRE( panel.openExperimentStoreAtPath( experimentPath ) );
  auto *experiments = panel.findChild<QComboBox *>( QStringLiteral( "rsExperimentCombo" ) );
  auto *nextExperiment = panel.findChild<QPushButton *>( QStringLiteral( "rsExperimentNextPage" ) );
  REQUIRE( experiments != nullptr );
  REQUIRE( nextExperiment != nullptr );
  CHECK( experiments->count() == 500 );
  REQUIRE( nextExperiment->isEnabled() );
  nextExperiment->click();
  CHECK( experiments->count() == 2 );
  const int withRunsIndex = experiments->findData( QStringLiteral( "experiment-with-runs" ) );
  REQUIRE( withRunsIndex >= 0 );
  experiments->setCurrentIndex( withRunsIndex );
  auto *runsTable = panel.findChild<QTableWidget *>( QStringLiteral( "rsExperimentRunsTable" ) );
  auto *nextRun = panel.findChild<QPushButton *>( QStringLiteral( "rsRunNextPage" ) );
  auto *prevRun = panel.findChild<QPushButton *>( QStringLiteral( "rsRunPrevPage" ) );
  REQUIRE( runsTable != nullptr );
  REQUIRE( nextRun != nullptr );
  REQUIRE( prevRun != nullptr );
  CHECK( runsTable->rowCount() == 500 );
  REQUIRE( nextRun->isEnabled() );
  nextRun->click();
  CHECK( runsTable->rowCount() == 1 );
  CHECK( prevRun->isEnabled() );
}

TEST_CASE( "Full shell: icon resources are linked into the shared shell", "[app][full_shell][resources]" )
{
  ensureApp();
  ShellFixture fx;
  REQUIRE( QFile::exists( QStringLiteral( ":/icons/p_n" ) ) );
  REQUIRE( QFile::exists( QStringLiteral( ":/icons/zoo_in" ) ) );
  int icons = 0;
  for ( const QAction *action : fx.window.findChildren<QAction *>() )
  {
    if ( !action->icon().isNull() )
      ++icons;
  }
  CHECK( icons >= 3 );
}

TEST_CASE( "Full shell: startup resource registration precedes window construction", "[app][full_shell][resources]" )
{
  ensureApp();
  // Exactly what main.cpp does before reading ":/icons/app_icon" — no window
  // is needed. Guards the startup path that the post-construction resource
  // check below cannot see (#1816).
  initShellResources();
  REQUIRE( QFile::exists( QStringLiteral( ":/icons/app_icon" ) ) );
  REQUIRE_FALSE( QIcon( QStringLiteral( ":/icons/app_icon" ) ).isNull() );
}

namespace
{
class PanelTestAlgorithm : public QgsProcessingAlgorithm
{
public:
  QString name() const override { return QStringLiteral( "panel_test_algorithm" ); }
  QString displayName() const override { return QStringLiteral( "Panel Test Algorithm" ); }
  QString group() const override { return QStringLiteral( "Panel Test" ); }
  QString groupId() const override { return QStringLiteral( "panel_test" ); }
  PanelTestAlgorithm *createInstance() const override { return new PanelTestAlgorithm; }
  void initAlgorithm( const QVariantMap & ) override
  {
    addParameter( new QgsProcessingParameterFeatureSource( QStringLiteral( "INPUT" ),
      QStringLiteral( "Input features" ) ) );
    addParameter( new QgsProcessingParameterString( QStringLiteral( "DETAIL" ),
      QStringLiteral( "Descriptive layer title used to identify the selected features in the processing report" ) ) );
    auto *advanced = new QgsProcessingParameterBoolean( QStringLiteral( "ADVANCED" ),
      QStringLiteral( "Include the extended diagnostic information for each feature in the processing report" ) );
    advanced->setFlags( advanced->flags() | Qgis::ProcessingParameterFlag::Advanced );
    addParameter( advanced );
  }
  QString shortHelpString() const override { return QStringLiteral( "Help for the parameter layout fixture." ); }
  QVariantMap processAlgorithm( const QVariantMap &, QgsProcessingContext &, QgsProcessingFeedback * ) override { return {}; }
};

class PanelTestProvider : public QgsProcessingProvider
{
public:
  QString id() const override { return QStringLiteral( "panel_test_provider" ); }
  QString name() const override { return QStringLiteral( "Panel Test Provider" ); }
  void loadAlgorithms() override { addAlgorithm( new PanelTestAlgorithm ); }
};
}

TEST_CASE( "Full shell: work panels share control sizing and toolbox actions follow selection",
           "[app][full_shell][panel_chrome]" )
{
  ensureApp();
  // Match application startup before constructing widgets whose icon sizes
  // depend on font metrics; offscreen platforms may have no system fonts.
  static const int fontId = QFontDatabase::addApplicationFont(
      QDir( qEnvironmentVariable( "SICNU_SOURCE_DIR" ) + QStringLiteral( "/tests" ) )
          .filePath( QStringLiteral( "../resources/fonts/IBMPlexSans.ttf" ) ) );
  REQUIRE( fontId >= 0 );
  auto *registry = QgsApplication::processingRegistry();
  auto *provider = new PanelTestProvider;
  REQUIRE( registry->addProvider( provider ) );
  const auto removeProvider = qScopeGuard( [registry, provider] { registry->removeProvider( provider ); } );
  ShellFixture fx;
  const QSize treeIcon( SicnuUi::Tokens::kIconPanelTree, SicnuUi::Tokens::kIconPanelTree );
  for ( const QString &name : { QStringLiteral( "rsLayerTree" ), QStringLiteral( "rsToolboxTree" ),
                               QStringLiteral( "rsJobTree" ) } )
  {
    auto *tree = fx.window.findChild<QTreeView *>( name );
    REQUIRE( tree );
    CHECK( tree->property( "rsPanelTree" ).toBool() );
    CHECK( tree->iconSize() == treeIcon );
    CHECK( tree->alternatingRowColors() );
  }

  auto *layers = fx.window.findChild<QDockWidget *>( QStringLiteral( "layersDock" ) );
  REQUIRE( layers );
  const QSize actionIcon( SicnuUi::Tokens::kIconInline, SicnuUi::Tokens::kIconInline );
  int layerActions = 0;
  for ( auto *button : layers->findChildren<QToolButton *>() )
  {
    if ( !button->property( "rsPanelToolButton" ).toBool() )
      continue;
    ++layerActions;
    CHECK( button->iconSize() == actionIcon );
    CHECK_FALSE( button->accessibleName().isEmpty() );
    CHECK_FALSE( button->icon().isNull() );
  }
  CHECK( layerActions == 3 );

  auto *search = fx.window.findChild<QLineEdit *>( QStringLiteral( "rsToolboxSearch" ) );
  auto *run = fx.window.findChild<QPushButton *>( QStringLiteral( "rsToolboxRun" ) );
  REQUIRE( search );
  REQUIRE( run );
  CHECK( run->property( "primary" ).toBool() );
  CHECK( run->iconSize() == actionIcon );
  CHECK_FALSE( run->isEnabled() );
  search->setText( PanelTestAlgorithm().displayName() );
  CHECK( run->isEnabled() );
  QTest::keyClick( search, Qt::Key_Return );
  auto *dialog = fx.window.findChild<SicnuAlgorithmDialog *>();
  REQUIRE( dialog );
  REQUIRE( dialog->algorithm() );
  CHECK( dialog->algorithm()->name() == PanelTestAlgorithm().name() );

  dialog->setStyleSheet( QStringLiteral( "QWidget { font-size: 26px; }" ) );
  auto *scroll = dialog->findChild<QScrollArea *>( QStringLiteral( "rsToolFormScroll" ) );
  auto *tabs = dialog->findChild<QTabWidget *>( QStringLiteral( "mTabWidget" ) );
  REQUIRE( scroll );
  REQUIRE( tabs );
  REQUIRE( tabs->count() == 3 );
  for ( int width : { 400, 680, 980 } )
  {
    CAPTURE( width );
    dialog->resize( width, 450 );
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    CHECK( dialog->width() == width );
    CHECK( scroll->horizontalScrollBar()->maximum() == 0 );
    int longLabels = 0;
    for ( auto *label : scroll->widget()->findChildren<QLabel *>() )
    {
      if ( label->text().size() < 70 )
        continue;
      ++longLabels;
      CHECK( label->isVisible() );
      CHECK( label->font().pixelSize() == 26 );
      CHECK( label->wordWrap() );
      CHECK( label->height() >= label->heightForWidth( label->width() ) );
      CHECK( label->width() >= scroll->viewport()->width() / 2 );
    }
    CHECK( longLabels == 2 );
  }
  tabs->setCurrentIndex( 2 );
  CHECK_FALSE( scroll->isVisible() );
  tabs->setCurrentIndex( 0 );
  CHECK( scroll->isVisible() );
  dialog->close();
  search->setText( QStringLiteral( "no-algorithm-has-this-name-8c39c2" ) );
  CHECK_FALSE( run->isEnabled() );
}

namespace {

/// Restores the process-wide theme knobs touched by the scale test. A REQUIRE
/// failure must not leak 200% text / stylesheet into later suites.
struct ThemeScope
{
  QSettings *settings;
  QVariant previousScale;
  QFont previousFont;
  QString previousStyle;

  explicit ThemeScope( QSettings *s )
    : settings( s )
    , previousScale( s->value( QStringLiteral( "preferences/uiScale" ) ) )
    , previousFont( QApplication::font() )
    , previousStyle( qApp->styleSheet() )
  {}

  ~ThemeScope()
  {
    if ( previousScale.isValid() )
      settings->setValue( QStringLiteral( "preferences/uiScale" ), previousScale );
    else
      settings->remove( QStringLiteral( "preferences/uiScale" ) );
    qApp->setFont( previousFont );
    qApp->setStyleSheet( previousStyle );
  }
};

} // namespace

TEST_CASE( "Full shell: UI scale drives ribbon and toolbar metrics", "[app][full_shell][a11y][scale]" )
{
  ensureApp();
  QSettings settings;
  ThemeScope scope( &settings );
  QPixmap baseline;

  // Build the real shell twice with different persisted uiScale values; the
  // constructor applies the scaled font + QSS through the production path.
  // This measures geometry instead of grepping source text (#1818).
  auto measure = []( int &ribbonHeight, int &toolbarMaxHeight, QPixmap *grab ) {
    ShellFixture fx;
    QCoreApplication::processEvents();
    QCoreApplication::processEvents(); // coalesced ribbon metrics timer
    auto *ribbon = fx.window.findChild<QWidget *>( QStringLiteral( "rsRibbonBar" ) );
    auto *toolbar = fx.window.findChild<QWidget *>( QStringLiteral( "rsToolbarFlowHost" ) );
    REQUIRE( ribbon != nullptr );
    REQUIRE( toolbar != nullptr );
    QToolButton *firstLarge = nullptr;
    QToolButton *firstCompact = nullptr;
    bool hasRegistryButton = false;
    for ( auto *button : ribbon->findChildren<QToolButton *>() )
    {
      if ( button->property( "ribbonLarge" ).toBool() )
      {
        if ( !firstLarge )
          firstLarge = button;
        CHECK( button->iconSize() == firstLarge->iconSize() );
        CHECK( button->minimumHeight() == firstLarge->minimumHeight() );
        hasRegistryButton |= button->objectName().startsWith( QLatin1String( "cmdBtn_" ) );
      }
      else if ( button->property( "ribbonCompact" ).toBool() )
      {
        if ( !firstCompact )
          firstCompact = button;
        CHECK( button->iconSize() == firstCompact->iconSize() );
        CHECK( button->minimumHeight() == firstCompact->minimumHeight() );
      }
    }
    REQUIRE( firstLarge );
    REQUIRE( firstCompact );
    CHECK( hasRegistryButton );
    CHECK( firstLarge->iconSize().width() > firstCompact->iconSize().width() );
    // setFixedHeight() pins both minimum and maximum, so minimumHeight is the
    // authoritative metric even when the offscreen dock layout clips it.
    ribbonHeight = ribbon->minimumHeight();
    toolbarMaxHeight = toolbar->maximumHeight();
    if ( grab )
      *grab = fx.window.grab();
  };

  int ribbon100 = 0, toolbar100 = 0;
  settings.setValue( QStringLiteral( "preferences/uiScale" ), 1.0 );
  measure( ribbon100, toolbar100, &baseline );
  // A non-empty offscreen render is the seed of the visual regression lane
  // requested by #1813: future changes can add pixel/geometry comparisons.
  CHECK_FALSE( baseline.isNull() );
  CHECK( baseline.width() > 0 );

  int ribbon200 = 0, toolbar200 = 0;
  settings.setValue( QStringLiteral( "preferences/uiScale" ), 2.0 );
  measure( ribbon200, toolbar200, nullptr );

  INFO( "ribbon " << ribbon100 << " -> " << ribbon200
        << ", toolbar max " << toolbar100 << " -> " << toolbar200 );
  CHECK( ribbon200 > ribbon100 );
  CHECK( toolbar200 > toolbar100 );
}

#include "test_workbench_full_shell_lifecycle.moc"
