// test_start_page_dialog.cpp — GOAL 02 WP-C: the start page's four entries
// (新建 / 打开 / 最近 / 快速体检) each fire exactly their signal; the recent
// list renders the store's read-time missing marks and pinned-first order;
// missing entries cannot be activated. Uses a redirected session dir via
// the store path seam (the dialog reads RecentProjects::list(sessionDataDir())
// — the test redirects QSettings-free AppDataLocation through the
// QStandardPaths test override).
#include "support/exprs_test_env.h"
#include <catch2/catch_test_macros.hpp>

#include "session/start_page_dialog.h"
#include "session/session_paths.h"

#include <QApplication>
#include <QCoreApplication>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalSpy>
#include <QStandardPaths>

#include <atomic>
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
    char fake_argv_0[] = "test_start_page_dialog";
    char *fake_argv[] = { fake_argv_0, nullptr };
    // Cross-platform profile isolation (#2816): XDG_DATA_HOME is read by the
    // Linux implementation only — Windows/macOS would keep writing the real
    // user profile. Test mode redirects every platform's AppDataLocation,
    // and the pid-unique org keeps parallel ctest processes out of each
    // other's stores. The dialog derives its session dir from the same
    // org/app + QStandardPaths the production code queries.
    QCoreApplication::setOrganizationName(
        QStringLiteral( "SICNU-startpage-%1" ).arg( QCoreApplication::applicationPid() ) );
    QCoreApplication::setApplicationName( QStringLiteral( "SICNU GEO RS" ) );
    QStandardPaths::setTestModeEnabled( true );
    app = new QApplication( fake_argc, fake_argv );
  }
  return static_cast<QApplication *>( QCoreApplication::instance() );
}


/// Session dir as the dialog computes it — test mode + unique org make this
/// an isolated per-process location on every platform.
std::string testSessionDir()
{
  return ( std::filesystem::path(
               QStandardPaths::writableLocation( QStandardPaths::AppDataLocation ).toStdString() )
           / "session" )
      .string();
}

std::filesystem::path makeTempDir( const char *tag )
{
  static std::atomic<int> counter{ 0 };
  const auto base = std::filesystem::temp_directory_path() / "sicnu-start-page-tests";
  std::filesystem::create_directories( base );
  const auto dir = base / ( tag + std::to_string( sicnu_test::pid() ) + "-" +
                            std::to_string( counter.fetch_add( 1 ) ) );
  std::filesystem::create_directories( dir );
  return dir;
}

std::string makeProjectFile( const std::filesystem::path &dir, const char *name )
{
  const auto file = dir / name;
  { std::ofstream out( file, std::ios::binary ); out << "<qgis/>"; }
  return file.string();
}

} // namespace

using namespace sicnu::app::session;

TEST_CASE( "start page: all four entries fire their signals", "[start_page]" )
{
  ensureApp();
  // Profile isolation is process-wide (test mode + unique org in ensureApp).
  SECTION( "新建工程" )
  {
    StartPageDialog dialog;
    QSignalSpy newSpy( &dialog, &StartPageDialog::newProjectRequested );
    auto *button = dialog.findChild<QPushButton *>( "startPageNewButton" );
    REQUIRE( button );
    button->click();
    REQUIRE( newSpy.count() == 1 );
    REQUIRE( dialog.result() == static_cast<int>( QDialog::Accepted ) );
    REQUIRE( dialog.chosenProjectPath().isEmpty() );
  }

  SECTION( "打开工程" )
  {
    StartPageDialog dialog;
    QSignalSpy openSpy( &dialog, &StartPageDialog::openProjectRequested );
    auto *button = dialog.findChild<QPushButton *>( "startPageOpenButton" );
    REQUIRE( button );
    button->click();
    REQUIRE( openSpy.count() == 1 );
    REQUIRE( dialog.chosenProjectPath().isEmpty() );
  }

  SECTION( "快速体检" )
  {
    StartPageDialog dialog;
    QSignalSpy checkupSpy( &dialog, &StartPageDialog::quickCheckupRequested );
    auto *button = dialog.findChild<QPushButton *>( "startPageCheckupButton" );
    REQUIRE( button );
    button->click();
    REQUIRE( checkupSpy.count() == 1 );
  }
}

TEST_CASE( "start page: recent list renders entries with missing marks", "[start_page]" )
{
  ensureApp();
  // testSessionDir() derives the same QStandardPaths location the dialog's
  // sessionDataDir() re-queries per call — redirected process-wide by test
  // mode + the unique org, on every platform.
  const auto home = makeTempDir( "home" );
  const std::string sessionDir = testSessionDir();
  std::filesystem::create_directories( sessionDir );
  // The portable seam is process-wide (test mode + org), so sibling cases
  // share one store — start from empty or counts accumulate across cases.
  RecentProjects::clear( sessionDir );

  const auto projects = home / "projects";
  std::filesystem::create_directories( projects );
  const std::string here = makeProjectFile( projects, "here.qgs" );
  const std::string vanished = ( projects / "vanished.qgs" ).string();
  REQUIRE( RecentProjects::recordOpen( sessionDir, here, 1000LL ) );
  REQUIRE( RecentProjects::recordOpen( sessionDir, vanished, 2000LL ) );

  StartPageDialog dialog;
  auto *list = dialog.findChild<QListWidget *>( "startPageRecentList" );
  REQUIRE( list );
  REQUIRE( list->count() == 2 );
  // Newest first; the vanished entry is disabled and carries the mark.
  REQUIRE( list->item( 0 )->data( Qt::UserRole ).toString() ==
           QString::fromStdString( vanished ) );
  REQUIRE_FALSE( list->item( 0 )->flags().testFlag( Qt::ItemIsEnabled ) );
  REQUIRE( list->item( 0 )->text().contains( QStringLiteral( "(missing)" ) ) );
  REQUIRE( list->item( 1 )->flags().testFlag( Qt::ItemIsEnabled ) );

  // Activating the enabled entry fires projectChosen with its path.
  QSignalSpy chosenSpy( &dialog, &StartPageDialog::projectChosen );
  emit list->itemActivated( list->item( 1 ) );
  REQUIRE( chosenSpy.count() == 1 );
  REQUIRE( dialog.chosenProjectPath() == QString::fromStdString( here ) );
}

TEST_CASE( "start page: pinned entries sort first and carry the star", "[start_page]" )
{
  ensureApp();
  const auto home = makeTempDir( "home2" );
  const std::string sessionDir = testSessionDir();
  std::filesystem::create_directories( sessionDir );
  RecentProjects::clear( sessionDir );

  const auto projects = home / "projects";
  std::filesystem::create_directories( projects );
  const std::string older = makeProjectFile( projects, "older.qgs" );
  const std::string newer = makeProjectFile( projects, "newer.qgs" );
  REQUIRE( RecentProjects::recordOpen( sessionDir, older, 1000LL ) );
  REQUIRE( RecentProjects::recordOpen( sessionDir, newer, 2000LL ) );
  REQUIRE( RecentProjects::setPinned( sessionDir, older, true ) );

  StartPageDialog dialog;
  auto *list = dialog.findChild<QListWidget *>( "startPageRecentList" );
  REQUIRE( list );
  REQUIRE( list->count() == 2 );
  // Pinned first despite the older timestamp; star marker on the label.
  REQUIRE( list->item( 0 )->data( Qt::UserRole ).toString() ==
           QString::fromStdString( older ) );
  REQUIRE( list->item( 0 )->text().startsWith( QStringLiteral( "★ " ) ) );
  REQUIRE( list->item( 1 )->data( Qt::UserRole ).toString() ==
           QString::fromStdString( newer ) );
}

TEST_CASE( "start page: empty recent list shows the hint", "[start_page]" )
{
  ensureApp();
  const std::string sessionDir = testSessionDir();
  std::filesystem::create_directories( sessionDir );
  RecentProjects::clear( sessionDir );

  StartPageDialog dialog;
  auto *list = dialog.findChild<QListWidget *>( "startPageRecentList" );
  auto *hint = dialog.findChild<QLabel *>( "startPageRecentHint" );
  REQUIRE( list );
  REQUIRE( hint );
  REQUIRE( list->count() == 0 );
  REQUIRE_FALSE( list->isEnabled() );
  REQUIRE_FALSE( hint->text().isEmpty() );
}
