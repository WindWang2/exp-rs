// test_shortcut_editor.cpp — GOAL 02 WP-D contract suite: modify + persist
// round trip, conflict detection, restore-to-factory, persistence injection
// safety (unknown object names and garbage sequences are inert). Uses a
// plain host widget with named QActions (the same population rule the
// editor applies) and a redirected QSettings scope.
#include <catch2/catch_test_macros.hpp>

#include "session/shortcut_editor_dialog.h"
#include "support/qsettings_redirect.h"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QWidget>

#include <QTemporaryDir>

namespace
{

QApplication *ensureApp()
{
  static exprs_test::QSettingsUserRootRedirect settingsRoot;
  static QApplication *app = nullptr;
  if ( !QCoreApplication::instance() )
  {
    int fake_argc = 1;
    char fake_argv_0[] = "test_shortcut_editor";
    char *fake_argv[] = { fake_argv_0, nullptr };
    QApplication *created = new QApplication( fake_argc, fake_argv );
    QSettings().clear(); // isolated INI per process (offscreen test store)
    app = created;
  }
  return static_cast<QApplication *>( QCoreApplication::instance() );
}

struct HostFixture
{
  QWidget window;
  QAction *first;
  QAction *second;
  QAction *third;

  HostFixture()
  {
    first = new QAction( QStringLiteral( "Alpha Action" ), &window );
    first->setObjectName( QStringLiteral( "actionAlpha" ) );
    first->setShortcut( QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
    window.addAction( first );
    second = new QAction( QStringLiteral( "Beta Action" ), &window );
    second->setObjectName( QStringLiteral( "actionBeta" ) );
    second->setShortcut( QKeySequence( QStringLiteral( "Ctrl+2" ) ) );
    window.addAction( second );
    // An unnamed action must never join the editor population.
    QAction *unnamed = new QAction( QStringLiteral( "Unnamed" ), &window );
    unnamed->setShortcut( QKeySequence( QStringLiteral( "Ctrl+3" ) ) );
    window.addAction( unnamed );
    third = nullptr;
  }
};

QKeySequenceEdit *editorFor( QDialog &dialog, const char *objectName )
{
  return dialog.findChild<QKeySequenceEdit *>( objectName );
}

QPushButton *buttonFor( QDialog &dialog, const char *objectName )
{
  // TE-17-F16: objectName drift must fail as a Catch2 assertion, not segfault
  // at buttonFor(...)->click().
  QPushButton *button = dialog.findChild<QPushButton *>( objectName );
  REQUIRE( button != nullptr );
  return button;
}

} // namespace

using namespace sicnu::app::session;

TEST_CASE( "shortcut editor: modify persists and applies to the live action",
           "[shortcut_editor]" )
{
  ensureApp();
  HostFixture fx;

  ShortcutEditorDialog dialog( &fx.window );
  QKeySequenceEdit *alphaEditor = editorFor( dialog, "shortcutEditorSequence_actionAlpha" );
  REQUIRE( alphaEditor );
  REQUIRE( alphaEditor->keySequence() == fx.first->shortcut() );

  alphaEditor->setKeySequence( QKeySequence( QStringLiteral( "Ctrl+9" ) ) );
  buttonFor( dialog, "shortcutEditorOkButton" )->click();

  // Live action rebound + persisted + readable back through the seam.
  REQUIRE( fx.first->shortcut() == QKeySequence( QStringLiteral( "Ctrl+9" ) ) );
  REQUIRE( ShortcutEditorDialog::persistedShortcut( QStringLiteral( "actionAlpha" ) )
             == QStringLiteral( "Ctrl+9" ) );

  // A fresh application of the persisted layer reproduces the override.
  fx.first->setShortcut( QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
  ShortcutEditorDialog::applyPersistedShortcuts( &fx.window );
  REQUIRE( fx.first->shortcut() == QKeySequence( QStringLiteral( "Ctrl+9" ) ) );

  // Restore: a fresh process starts from the factory binding; with the
  // persisted key removed, the startup layer leaves that binding intact.
  ShortcutEditorDialog::setPersistedShortcut( QStringLiteral( "actionAlpha" ), QString() );
  fx.first->setShortcut( QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
  ShortcutEditorDialog::applyPersistedShortcuts( &fx.window );
  REQUIRE( fx.first->shortcut() == QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
}

TEST_CASE( "shortcut editor: conflicts are flagged live", "[shortcut_editor]" )
{
  ensureApp();
  HostFixture fx;

  ShortcutEditorDialog dialog( &fx.window );
  REQUIRE( dialog.conflictCount() == 0 );

  // Rebind Beta onto Alpha's sequence → two rows share it.
  editorFor( dialog, "shortcutEditorSequence_actionBeta" )
    ->setKeySequence( QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
  REQUIRE( dialog.conflictCount() >= 1 );
  auto *label = dialog.findChild<QLabel *>( "shortcutEditorConflictLabel" );
  REQUIRE( label );
  REQUIRE_FALSE( label->text().contains( QStringLiteral( "No conflicts" ) ) );

  // Resolving it clears the flags.
  editorFor( dialog, "shortcutEditorSequence_actionBeta" )
    ->setKeySequence( QKeySequence( QStringLiteral( "Ctrl+2" ) ) );
  REQUIRE( dialog.conflictCount() == 0 );
}

TEST_CASE( "shortcut editor: restore-all returns factory sequences", "[shortcut_editor]" )
{
  ensureApp();
  HostFixture fx;

  ShortcutEditorDialog dialog( &fx.window );
  editorFor( dialog, "shortcutEditorSequence_actionAlpha" )
    ->setKeySequence( QKeySequence( QStringLiteral( "Ctrl+9" ) ) );
  editorFor( dialog, "shortcutEditorSequence_actionBeta" )
    ->setKeySequence( QKeySequence( QStringLiteral( "Ctrl+8" ) ) );
  buttonFor( dialog, "shortcutEditorRestoreAllButton" )->click();

  REQUIRE( editorFor( dialog, "shortcutEditorSequence_actionAlpha" )->keySequence()
           == QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
  REQUIRE( editorFor( dialog, "shortcutEditorSequence_actionBeta" )->keySequence()
           == QKeySequence( QStringLiteral( "Ctrl+2" ) ) );

  buttonFor( dialog, "shortcutEditorOkButton" )->click();
  // Factory-equal rows must not leave override rows behind.
  REQUIRE( ShortcutEditorDialog::persistedShortcut( QStringLiteral( "actionAlpha" ) )
             .isEmpty() );
  REQUIRE( ShortcutEditorDialog::persistedShortcut( QStringLiteral( "actionBeta" ) )
             .isEmpty() );
  REQUIRE( fx.first->shortcut() == QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
}

TEST_CASE( "shortcut editor: filter narrows the population", "[shortcut_editor]" )
{
  ensureApp();
  HostFixture fx;

  ShortcutEditorDialog dialog( &fx.window );
  auto *table = dialog.findChild<QTableWidget *>( "shortcutEditorTable" );
  auto *filter = dialog.findChild<QLineEdit *>( "shortcutEditorFilter" );
  REQUIRE( table );
  REQUIRE( filter );
  // Population: named shortcut-bearing actions of the host = exactly 2
  // (the unnamed action is excluded by rule).
  REQUIRE( table->rowCount() == 2 );

  filter->setText( QStringLiteral( "Beta" ) );
  int visible = 0;
  for ( int row = 0; row < table->rowCount(); ++row )
  {
    if ( !table->isRowHidden( row ) )
      ++visible;
  }
  REQUIRE( visible == 1 );
}

TEST_CASE( "shortcut editor: persisted state is injection-safe", "[shortcut_editor]" )
{
  ensureApp();
  HostFixture fx;

  // Unknown object names and garbage sequences must not crash or corrupt.
  ShortcutEditorDialog::setPersistedShortcut( QStringLiteral( "notAnAction" ),
                                              QStringLiteral( "Ctrl+7" ) );
  ShortcutEditorDialog::setPersistedShortcut( QStringLiteral( "actionAlpha" ),
                                              QStringLiteral( "not a real sequence %1" ) );
  ShortcutEditorDialog::applyPersistedShortcuts( &fx.window );
  // actionAlpha gets whatever the parser made of the garbage (empty →
  // cleared), the window survives, other actions keep factory bindings.
  REQUIRE( fx.second->shortcut() == QKeySequence( QStringLiteral( "Ctrl+2" ) ) );

  // Reset to a sane state for the next section, as a fresh process would.
  ShortcutEditorDialog::setPersistedShortcut( QStringLiteral( "actionAlpha" ), QString() );
  fx.first->setShortcut( QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
  ShortcutEditorDialog::applyPersistedShortcuts( &fx.window );
  REQUIRE( fx.first->shortcut() == QKeySequence( QStringLiteral( "Ctrl+1" ) ) );
}
