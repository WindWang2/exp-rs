// test_command_surface_seam.cpp — the app_help command-surface seam pin.
//
// The help layer no longer includes app/workbench/command_registry.h: it
// programs against app/help/command_surface_seam.h (read-only surface +
// availability callback), and the shell's CommandRegistry implements the
// seam by inheritance. This suite pins the real production pair end to end:
// the derived-to-base binding the shell's call sites rely on, the seam's
// read API over the live registry, the callback that replaced the
// availabilityChanged connect inside HelpSystemController, and the
// CommandHelpSource fact mapping that rides the seam. ( Catch2; Qt offscreen
// — the fixture compiles the real command_registry/selection_context TUs. )

#include <catch2/catch_test_macros.hpp>

#include "app/help/command_help_source.h"
#include "app/help/command_surface_seam.h"
#include "workbench/command_registry.h"
#include "workbench/selection_context.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QKeySequence>

namespace
{

QCoreApplication *ensureApp()
{
  static QApplication *app = nullptr;
  static int fake_argc = 1;
  static char fake_argv[] = "test_command_surface_seam";
  static char *fake_argv_ptr = fake_argv;
  // QApplication (not the core variant): projections construct QActions.
  if ( !app && !QCoreApplication::instance() )
    app = new QApplication( fake_argc, fake_argv_ptr );
  return QCoreApplication::instance();
}

sicnu::app::CommandDefinition definitionOf( const QString &id, bool available )
{
  sicnu::app::CommandDefinition def;
  def.id = id;
  def.title = QStringLiteral( "标题 %1" ).arg( id );
  def.description = QStringLiteral( "desc %1" ).arg( id );
  def.category = QStringLiteral( "测试" );
  def.keywords = QStringList{ QStringLiteral( "kw1" ), QStringLiteral( "kw2" ) };
  def.shortcut = QKeySequence( QStringLiteral( "Ctrl+Shift+%1" ).arg( id.right( 1 ) ) );
  def.checkable = true;
  def.destructive = false;
  def.availability = [available]( const sicnu::app::SelectionContextSnapshot & ) { return available; };
  def.handler = []() {};
  return def;
}

} // namespace

TEST_CASE( "CommandRegistry binds to CommandSurfaceSeam and serves the read API", "[command_surface_seam]" )
{
  REQUIRE( ensureApp() != nullptr );

  sicnu::app::CommandRegistry registry;
  // The derived-to-base conversion is the contract the shell's call sites
  // (HelpSystemController::compose / attachCommandRegistry) rely on.
  sicnu::app::CommandSurfaceSeam &seam = registry;

  REQUIRE( registry.registerCommand( definitionOf( QStringLiteral( "test.cmdA" ), true ) ) );
  REQUIRE( registry.registerCommand( definitionOf( QStringLiteral( "test.cmdB" ), false ) ) );

  CHECK( seam.commandIds().contains( QStringLiteral( "test.cmdA" ) ) );
  CHECK( seam.commandIds().size() == 2 );

  const sicnu::app::CommandDefinition *defA = seam.definition( QStringLiteral( "test.cmdA" ) );
  REQUIRE( defA != nullptr );
  CHECK( defA->title == QStringLiteral( "标题 test.cmdA" ) );
  CHECK( defA->category == QStringLiteral( "测试" ) );
  CHECK( defA->keywords.size() == 2 );
  CHECK( defA->checkable );
  CHECK( !defA->shortcut.isEmpty() );

  REQUIRE( seam.definitions().size() == 2 );
  // Sorted by id, per the registry contract the help source iterates.
  CHECK( seam.definitions()[0]->id == QStringLiteral( "test.cmdA" ) );
  CHECK( seam.definitions()[1]->id == QStringLiteral( "test.cmdB" ) );

  CHECK( seam.definition( QStringLiteral( "nope.missing" ) ) == nullptr );

  QAction *actionA = seam.action( QStringLiteral( "test.cmdA" ) );
  REQUIRE( actionA != nullptr );
  CHECK( actionA->isEnabled() );
  QAction *actionB = seam.action( QStringLiteral( "test.cmdB" ) );
  REQUIRE( actionB != nullptr );
  CHECK( !actionB->isEnabled() ); // availability predicate returned false
}

TEST_CASE( "availability callback fires exactly like the old availabilityChanged connect", "[command_surface_seam]" )
{
  REQUIRE( ensureApp() != nullptr );

  sicnu::app::CommandRegistry registry;
  sicnu::app::CommandSurfaceSeam &seam = registry;
  REQUIRE( registry.registerCommand( definitionOf( QStringLiteral( "test.cb" ), false ) ) );

  int fired = 0;
  seam.setAvailabilityCallback( [&fired]() { ++fired; } );
  registry.refreshAll();
  CHECK( fired == 1 );

  // The Qt signal keeps firing for shell-side listeners alongside the seam
  // callback (both derive from refreshAll).
  int signalFired = 0;
  QObject::connect( &registry, &sicnu::app::CommandRegistry::availabilityChanged,
                    [&signalFired]() { ++signalFired; } );
  registry.refreshAll();
  CHECK( fired == 2 );
  CHECK( signalFired == 1 );

  // Clearing (empty function) must not crash a later refresh.
  seam.setAvailabilityCallback( {} );
  registry.refreshAll();
  CHECK( fired == 2 );
}

TEST_CASE( "CommandHelpSource maps command facts over the seam", "[command_surface_seam]" )
{
  REQUIRE( ensureApp() != nullptr );

  sicnu::app::CommandRegistry registry;
  REQUIRE( registry.registerCommand( definitionOf( QStringLiteral( "test.fact" ), true ) ) );

  // Upcast at the call boundary — the help source only ever sees the seam.
  const sicnu::app::CommandHelpSource source( registry );
  const QVector<sicnu::help::CommandFact> facts = source.commands();
  REQUIRE( facts.size() == 1 );
  CHECK( facts[0].id == QStringLiteral( "test.fact" ) );
  CHECK( facts[0].title == QStringLiteral( "标题 test.fact" ) );
  CHECK( facts[0].category == QStringLiteral( "测试" ) );
  CHECK( facts[0].keywords == QStringList{ QStringLiteral( "kw1" ), QStringLiteral( "kw2" ) } );
  CHECK( facts[0].checkable );
  CHECK( !facts[0].shortcut.isEmpty() );
}
