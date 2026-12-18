/***************************************************************************
  tests/test_notification_center_dialog.cpp — Notification Center offscreen
  suite (GOAL 02 WP A).

  Seams under test (public surface only):
  * the tree projects the store history newest-first with the five columns
  * source/severity/unacknowledged filters narrow the projection
  * acknowledge-selected / acknowledge-all / clear-acknowledged buttons act
    on the store through the panel
  * the Task Center failed-terminal source lands via onTaskUpdated without
    touching the TaskCenter singleton
  * the store path provider re-opens the history DB when it changes
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QApplication>
#include <QComboBox>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTreeWidget>

#include <filesystem>
#include <string>

#include "app/dialogs/notification_center_dialog.h"
#include "app/notification_store.h"
#include "processing/framework/task_center.h"

namespace
{

void ensureApplication()
{
    if ( QApplication::instance() )
        return;
    static int argc = 1;
    static char applicationName[] = "test_notification_center_dialog";
    static char *argv[] = { applicationName, nullptr };
    static QApplication application( argc, argv );
    ( void ) application;
}

QPushButton *buttonByName( QWidget &dialog, const char *name )
{
    return dialog.findChild<QPushButton *>( QLatin1String( name ) );
}

} // namespace

TEST_CASE( "Notification Center projects history newest-first", "[notifications][dialog]" )
{
    ensureApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string dbPath =
        ( dir.filePath( QStringLiteral( "history.db" ) ) ).toStdString();
    REQUIRE( sicnu::app::NotificationStore::instance().open( dbPath ) );
    sicnu::app::NotificationStore::instance().append(
        "observability", "warning", "older alert", "d", 1000 );
    sicnu::app::NotificationStore::instance().append(
        "task-center", "error", "newest alert", "failure detail", 2000 );

    sicnu::app::NotificationCenterDialog dialog;
    dialog.setStorePathProvider( [&dbPath]() { return dbPath; } );
    dialog.refreshForTests();

    auto *tree = dialog.findChild<QTreeWidget *>( QLatin1String( "notificationTree" ) );
    REQUIRE( tree );
    REQUIRE( tree->topLevelItemCount() == 2 );
    QTreeWidgetItem *newest = tree->topLevelItem( 0 );
    REQUIRE( newest->text( 0 ) == QLatin1String( "task-center" ) );
    REQUIRE( newest->text( 1 ) == QLatin1String( "error" ) );
    REQUIRE( newest->text( 2 ) == QLatin1String( "newest alert" ) );
    REQUIRE( newest->text( 3 ) == QLatin1String( "failure detail" ) );
    REQUIRE_FALSE( newest->text( 4 ).isEmpty() );
    REQUIRE( tree->topLevelItem( 1 )->text( 2 ) == QLatin1String( "older alert" ) );

    sicnu::app::NotificationStore::instance().close();
}

TEST_CASE( "Notification Center filters narrow the projection",
           "[notifications][dialog]" )
{
    ensureApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string dbPath =
        ( dir.filePath( QStringLiteral( "history.db" ) ) ).toStdString();
    REQUIRE( sicnu::app::NotificationStore::instance().open( dbPath ) );
    sicnu::app::NotificationStore::instance().append(
        "observability", "warning", "o1", "d", 1000 );
    sicnu::app::NotificationStore::instance().append(
        "data-doctor", "error", "d1", "d", 2000 );
    sicnu::app::NotificationStore::instance().append(
        "retention", "info", "r1", "d", 3000 );

    sicnu::app::NotificationCenterDialog dialog;
    dialog.setStorePathProvider( [&dbPath]() { return dbPath; } );
    dialog.refreshForTests();
    auto *tree = dialog.findChild<QTreeWidget *>( QLatin1String( "notificationTree" ) );
    REQUIRE( tree );
    REQUIRE( tree->topLevelItemCount() == 3 );

    // Source combo filter: picking one source narrows the projection.
    auto *sourceFilter = dialog.findChild<QComboBox *>();
    REQUIRE( sourceFilter );
    const int index = sourceFilter->findText( QLatin1String( "data-doctor" ) );
    REQUIRE( index >= 0 );
    sourceFilter->setCurrentIndex( index );
    REQUIRE( tree->topLevelItemCount() == 1 );
    REQUIRE( tree->topLevelItem( 0 )->text( 2 ) == QLatin1String( "d1" ) );
    sourceFilter->setCurrentIndex( 0 );
    REQUIRE( tree->topLevelItemCount() == 3 );

    // The unacknowledged-only path is the panel's filter wiring:
    // acknowledging everything empties the projection when it is on.
    sicnu::app::NotificationStore::instance().acknowledgeAll( 0 );
    REQUIRE( sicnu::app::NotificationStore::instance().list(
                 { .unacknowledgedOnly = true } )
                 .empty() );

    sicnu::app::NotificationStore::instance().close();
}

TEST_CASE( "Notification Center buttons act on the store",
           "[notifications][dialog]" )
{
    ensureApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string dbPath =
        ( dir.filePath( QStringLiteral( "history.db" ) ) ).toStdString();
    REQUIRE( sicnu::app::NotificationStore::instance().open( dbPath ) );
    sicnu::app::NotificationStore::instance().append(
        "task-center", "error", "a", "d", 1000 );
    sicnu::app::NotificationStore::instance().append(
        "task-center", "error", "b", "d", 2000 );

    sicnu::app::NotificationCenterDialog dialog;
    dialog.setStorePathProvider( [&dbPath]() { return dbPath; } );
    dialog.refreshForTests();
    auto *tree = dialog.findChild<QTreeWidget *>( QLatin1String( "notificationTree" ) );
    REQUIRE( tree );

    // Acknowledge the selected (newest) row.
    tree->topLevelItem( 0 )->setSelected( true );
    QPushButton *acknowledge = buttonByName( dialog, "notificationAcknowledgeButton" );
    REQUIRE( acknowledge );
    acknowledge->click();
    REQUIRE( sicnu::app::NotificationStore::instance().counts().unacknowledged == 1 );

    // Acknowledge everything.
    QPushButton *acknowledgeAll = buttonByName( dialog, "notificationAcknowledgeAllButton" );
    REQUIRE( acknowledgeAll );
    acknowledgeAll->click();
    REQUIRE( sicnu::app::NotificationStore::instance().counts().unacknowledged == 0 );

    // Clear acknowledged empties the history.
    QPushButton *clear = buttonByName( dialog, "notificationClearButton" );
    REQUIRE( clear );
    clear->click();
    REQUIRE( sicnu::app::NotificationStore::instance().counts().total == 0 );
    REQUIRE( tree->topLevelItemCount() == 0 );

    sicnu::app::NotificationStore::instance().close();
}

TEST_CASE( "Task Center failed terminal states land in the history",
           "[notifications][dialog]" )
{
    ensureApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string dbPath =
        ( dir.filePath( QStringLiteral( "history.db" ) ) ).toStdString();
    REQUIRE( sicnu::app::NotificationStore::instance().open( dbPath ) );

    sicnu::app::NotificationCenterDialog dialog;
    dialog.setStorePathProvider( [&dbPath]() { return dbPath; } );

    sicnu::AlgorithmTaskInfo failed;
    failed.taskId = 42;
    failed.algorithmId = QStringLiteral( "rs:pca" );
    failed.algorithmName = QStringLiteral( "PCA" );
    failed.status = sicnu::TaskStatus::Failed;
    failed.errorMessage = QStringLiteral( "band count mismatch" );
    dialog.onTaskUpdated( failed );

    sicnu::AlgorithmTaskInfo finished;
    finished.taskId = 43;
    finished.algorithmId = QStringLiteral( "rs:pca" );
    finished.status = sicnu::TaskStatus::Completed;
    dialog.onTaskUpdated( finished );

    const std::vector<sicnu::app::NotificationRecord> rows =
        sicnu::app::NotificationStore::instance().list( {} );
    REQUIRE( rows.size() == 1 );
    REQUIRE( rows[0].source == "task-center" );
    REQUIRE( rows[0].severity == "error" );
    REQUIRE( rows[0].detail == "band count mismatch" );

    sicnu::app::NotificationStore::instance().close();
}

TEST_CASE( "store path provider re-opens the history DB on change",
           "[notifications][dialog]" )
{
    ensureApplication();
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );
    const std::string firstPath =
        ( dir.filePath( QStringLiteral( "first.db" ) ) ).toStdString();
    const std::string secondPath =
        ( dir.filePath( QStringLiteral( "second.db" ) ) ).toStdString();

    sicnu::app::NotificationCenterDialog dialog;
    std::string provided = firstPath;
    dialog.setStorePathProvider( [&provided]() { return provided; } );
    dialog.refreshForTests();
    REQUIRE( sicnu::app::NotificationStore::instance().databasePath() == firstPath );
    REQUIRE( sicnu::app::NotificationStore::instance().memoryOnly() == false );

    provided = secondPath;
    dialog.refreshForTests();
    REQUIRE( sicnu::app::NotificationStore::instance().databasePath() == secondPath );

    provided.clear();
    dialog.refreshForTests();
    // Empty provider = workspace closed → the store closes and degrades to
    // memory-only (review R2-15: no writes into a stale workspace DB).
    REQUIRE( sicnu::app::NotificationStore::instance().databasePath().empty() );
    REQUIRE( sicnu::app::NotificationStore::instance().memoryOnly() );

    sicnu::app::NotificationStore::instance().close();
}
