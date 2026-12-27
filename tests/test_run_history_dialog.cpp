/***************************************************************************
  tests/test_run_history_dialog.cpp — Run History offscreen suite (GOAL 04
  WP B).

  Seams under test (public surface only):
  * the table projects the store history newest-first with the seven columns
  * incremental search narrows the projection
  * the four filters (status / algorithm / time window / surface) narrow it
  * a selection populates the details pane (params / log tail / metrics)
  * pin toggles the store row and survives a refresh
  * the output link is enabled by committed outputs and emits
    showOutputsRequested(executionId)
 ***************************************************************************/

#include <catch2/catch_test_macros.hpp>

#include <QAbstractItemModel>
#include <QApplication>
#include <QComboBox>
#include <QItemSelectionModel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTableView>
#include <QTreeWidget>

#include <filesystem>
#include <string>

#include "app/dialogs/run_history_dialog.h"
#include "processing/framework/run_record_store.h"

namespace
{

void ensureApplication()
{
    if ( QApplication::instance() )
        return;
    static int argc = 1;
    static char applicationName[] = "test_run_history_dialog";
    static char *argv[] = { applicationName, nullptr };
    static QApplication application( argc, argv );
    ( void ) application;
}

QPushButton *buttonByName( QWidget &dialog, const char *name )
{
    return dialog.findChild<QPushButton *>( QLatin1String( name ) );
}

/// RAII singleton hygiene — every test ends provider-less with a closed store.
class InstanceGuard
{
  public:
    ~InstanceGuard()
    {
        sicnu::run_history::setRunRecordWarningSink( {} );
        sicnu::run_history::setRunRecordStorePathProvider( {} );
        sicnu::run_history::RunRecordStore::instance().close();
        sicnu::run_history::RunRecordStore::instance().resetOpenState();
    }
};

sicnu::run_history::RunRecord makeRecord( const std::string &executionId,
                                          const std::string &algorithmId,
                                          const std::string &status,
                                          long long finishedAtMs,
                                          sicnu::run_history::RunSurface surface,
                                          long long outputCount = 0 )
{
    sicnu::run_history::RunRecord record;
    record.executionId = executionId;
    record.algorithmId = algorithmId;
    record.status = status;
    record.startedAtMs = finishedAtMs - 5000;
    record.finishedAtMs = finishedAtMs;
    record.surface = surface;
    record.outputCount = outputCount;
    record.paramSummary = {
        { "input", "string", "scene.tif" },
        { "threshold", "number", "0.35" },
    };
    record.logTail = "started\nsucceeded";
    record.metrics = Json::Value( Json::objectValue );
    record.metrics["elapsedMs"] = 5.0;
    return record;
}

} // namespace

TEST_CASE( "Run History projects the store newest-first and filters narrow it",
           "[run_history][dialog]" )
{
    ensureApplication();
    InstanceGuard guard;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    const long long now = sicnu::run_history::runRecordNowMs();
    sicnu::run_history::RunRecordStore::instance().open(
        ( dir.filePath( QStringLiteral( "gov.db" ) ) ).toStdString() );
    auto &store = sicnu::run_history::RunRecordStore::instance();
    REQUIRE( store.append( makeRecord( "task-1", "rs:ndvi", "completed",
                                       now - 8LL * 24 * 3600 * 1000,
                                       sicnu::run_history::RunSurface::Gui ) ) > 0 );
    REQUIRE( store.append( makeRecord( "task-2", "rs:pca", "failed", now - 3600 * 1000,
                                       sicnu::run_history::RunSurface::Cli ) ) > 0 );
    REQUIRE( store.append( makeRecord( "task-3", "rs:kmeans", "completed", now - 1000,
                                       sicnu::run_history::RunSurface::Mcp, 2 ) ) > 0 );

    sicnu::app::RunHistoryDialog dialog;
    dialog.setStorePathProvider(
        [&dir] { return dir.filePath( QStringLiteral( "gov.db" ) ).toStdString(); } );
    dialog.refreshForTests();

    auto *table = dialog.findChild<QTableView *>( QLatin1String( "runHistoryTableView" ) );
    auto *search = dialog.findChild<QLineEdit *>( QLatin1String( "runHistorySearchEdit" ) );
    auto *statusCombo = dialog.findChild<QComboBox *>( QLatin1String( "runHistoryStatusCombo" ) );
    auto *algorithmCombo = dialog.findChild<QComboBox *>( QLatin1String( "runHistoryAlgorithmCombo" ) );
    auto *timeCombo = dialog.findChild<QComboBox *>( QLatin1String( "runHistoryTimeCombo" ) );
    auto *surfaceCombo = dialog.findChild<QComboBox *>( QLatin1String( "runHistorySurfaceCombo" ) );
    auto *paramsTree = dialog.findChild<QTreeWidget *>( QLatin1String( "runHistoryParamsTree" ) );
    REQUIRE( table );
    REQUIRE( search );
    REQUIRE( statusCombo );
    REQUIRE( algorithmCombo );
    REQUIRE( timeCombo );
    REQUIRE( surfaceCombo );
    REQUIRE( paramsTree );

    // Newest-first projection: model rows via the table's model.
    const QAbstractItemModel *model = table->model();
    REQUIRE( model->rowCount() == 3 );
    REQUIRE( model->index( 0, 0 ).data().toString() == QStringLiteral( "rs:kmeans" ) );
    REQUIRE( model->index( 2, 0 ).data().toString() == QStringLiteral( "rs:ndvi" ) );

    // Search narrows.
    search->setText( QStringLiteral( "PCA" ) );
    REQUIRE( model->rowCount() == 1 );
    REQUIRE( model->index( 0, 0 ).data().toString() == QStringLiteral( "rs:pca" ) );
    search->setText( QString() );
    REQUIRE( model->rowCount() == 3 );

    // Status filter.
    statusCombo->setCurrentIndex( statusCombo->findData( QStringLiteral( "completed" ) ) );
    REQUIRE( model->rowCount() == 2 );
    statusCombo->setCurrentIndex( statusCombo->findData( QStringLiteral( "failed" ) ) );
    REQUIRE( model->rowCount() == 1 );
    statusCombo->setCurrentIndex( 0 );

    // Algorithm filter (rebuilt on refresh — All + distinct ids).
    const int pcaIndex = algorithmCombo->findData( QStringLiteral( "rs:pca" ) );
    REQUIRE( pcaIndex > 0 );
    algorithmCombo->setCurrentIndex( pcaIndex );
    REQUIRE( model->rowCount() == 1 );
    algorithmCombo->setCurrentIndex( 0 );

    // Time window filter: 24 h excludes the 8-day-old run.
    timeCombo->setCurrentIndex( timeCombo->findData( QVariant::fromValue( 24LL * 3600 * 1000 ) ) );
    REQUIRE( model->rowCount() == 2 );
    timeCombo->setCurrentIndex( 0 );
    REQUIRE( model->rowCount() == 3 );

    // Surface filter.
    surfaceCombo->setCurrentIndex( surfaceCombo->findData( QStringLiteral( "mcp" ) ) );
    REQUIRE( model->rowCount() == 1 );
    REQUIRE( model->index( 0, 0 ).data().toString() == QStringLiteral( "rs:kmeans" ) );
    surfaceCombo->setCurrentIndex( 0 );
}

TEST_CASE( "Polling refresh keeps the active filter", "[run_history][dialog][refresh]" )
{
    ensureApplication();
    InstanceGuard guard;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    const long long now = sicnu::run_history::runRecordNowMs();
    sicnu::run_history::RunRecordStore::instance().open(
        dir.filePath( QStringLiteral( "gov.db" ) ).toStdString() );
    auto &store = sicnu::run_history::RunRecordStore::instance();
    REQUIRE( store.append( makeRecord( "task-20", "rs:ndvi", "completed", now - 2000,
                                       sicnu::run_history::RunSurface::Gui ) ) > 0 );
    REQUIRE( store.append( makeRecord( "task-21", "rs:pca", "failed", now - 1000,
                                       sicnu::run_history::RunSurface::Cli ) ) > 0 );

    sicnu::app::RunHistoryDialog dialog;
    dialog.setStorePathProvider(
        [&dir] { return dir.filePath( QStringLiteral( "gov.db" ) ).toStdString(); } );
    dialog.refreshForTests();

    auto *table = dialog.findChild<QTableView *>( QLatin1String( "runHistoryTableView" ) );
    auto *statusCombo = dialog.findChild<QComboBox *>( QLatin1String( "runHistoryStatusCombo" ) );
    REQUIRE( table );
    REQUIRE( statusCombo );
    const QAbstractItemModel *model = table->model();

    // A failed status filter — the 1 s tick (refreshForTests is the same
    // slot) must keep the filtered view, never revert to the full list
    // (review 2-P1-2).
    statusCombo->setCurrentIndex( statusCombo->findData( QStringLiteral( "failed" ) ) );
    REQUIRE( model->rowCount() == 1 );
    dialog.refreshForTests();
    REQUIRE( model->rowCount() == 1 );
    REQUIRE( model->index( 0, 0 ).data().toString() == QStringLiteral( "rs:pca" ) );

    // Search keeps filtering across the tick too.
    auto *search = dialog.findChild<QLineEdit *>( QLatin1String( "runHistorySearchEdit" ) );
    REQUIRE( search );
    statusCombo->setCurrentIndex( 0 );
    search->setText( QStringLiteral( "ndvi" ) );
    dialog.refreshForTests();
    REQUIRE( model->rowCount() == 1 );
    REQUIRE( model->index( 0, 0 ).data().toString() == QStringLiteral( "rs:ndvi" ) );
}

// UI3-01-F04: a failed workspace switch must keep showing the previous
// workspace's rows under their true source (never relabel them with the
// failed path), and a closed workspace must degrade to session-local
// instead of presenting stale rows as current history.
TEST_CASE( "Workspace switch failure and close degrade honestly",
           "[run_history][dialog][lifecycle]" )
{
    ensureApplication();
    InstanceGuard guard;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    const long long now = sicnu::run_history::runRecordNowMs();
    auto &store = sicnu::run_history::RunRecordStore::instance();
    REQUIRE( store.open( dir.filePath( QStringLiteral( "gov.db" ) ).toStdString() ) );
    REQUIRE( store.append( makeRecord( "task-30", "rs:ndvi", "completed", now - 1000,
                                       sicnu::run_history::RunSurface::Gui ) ) > 0 );

    sicnu::app::RunHistoryDialog dialog;
    QString feedback;
    QObject::connect( &dialog, &sicnu::app::RunHistoryDialog::actionFeedback,
                      [&]( const QString &message ) { feedback = message; } );
    const QString goodDb = dir.filePath( QStringLiteral( "gov.db" ) );
    dialog.setStorePathProvider(
        [&goodDb] { return goodDb.toStdString(); } );
    dialog.refreshForTests();

    auto *table = dialog.findChild<QTableView *>( QLatin1String( "runHistoryTableView" ) );
    REQUIRE( table );
    const QAbstractItemModel *model = table->model();
    REQUIRE( model->rowCount() == 1 );
    REQUIRE( feedback.isEmpty() );
    REQUIRE_FALSE( store.memoryOnly() );

    // Switch to a workspace whose governance DB cannot be opened (parent
    // directory missing): the rows stay on screen, the failure is reported,
    // and the store keeps the previous workspace's connection.
    const QString brokenDb =
        dir.filePath( QStringLiteral( "missing-dir/gov2.db" ) );
    dialog.setStorePathProvider(
        [&brokenDb] { return brokenDb.toStdString(); } );
    REQUIRE( model->rowCount() == 1 );
    REQUIRE( !feedback.isEmpty() );
    REQUIRE_FALSE( store.memoryOnly() );

    // Workspace closed: the provider returns empty → session-local, showing
    // only records recorded session-locally (none here → empty table).
    dialog.setStorePathProvider( [] { return std::string(); } );
    REQUIRE( store.memoryOnly() );
    REQUIRE( model->rowCount() == 0 );
}

TEST_CASE( "Run History details pane, pin and output link act on the store",
           "[run_history][dialog][details]" )
{
    ensureApplication();
    InstanceGuard guard;
    QTemporaryDir dir;
    REQUIRE( dir.isValid() );

    const long long now = sicnu::run_history::runRecordNowMs();
    sicnu::run_history::RunRecordStore::instance().open(
        dir.filePath( QStringLiteral( "gov.db" ) ).toStdString() );
    auto &store = sicnu::run_history::RunRecordStore::instance();
    REQUIRE( store.append( makeRecord( "task-10", "rs:ndvi", "completed", now - 1000,
                                       sicnu::run_history::RunSurface::Gui, 2 ) ) > 0 );
    REQUIRE( store.append( makeRecord( "task-11", "rs:pca", "failed", now,
                                       sicnu::run_history::RunSurface::Cli ) ) > 0 );

    sicnu::app::RunHistoryDialog dialog;
    QString requestedExecution;
    QObject::connect( &dialog, &sicnu::app::RunHistoryDialog::showOutputsRequested,
                      [&]( const QString &executionId ) { requestedExecution = executionId; } );
    dialog.setStorePathProvider(
        [&dir] { return dir.filePath( QStringLiteral( "gov.db" ) ).toStdString(); } );
    dialog.refreshForTests();

    auto *table = dialog.findChild<QTableView *>( QLatin1String( "runHistoryTableView" ) );
    auto *paramsTree = dialog.findChild<QTreeWidget *>( QLatin1String( "runHistoryParamsTree" ) );
    auto *logTail = dialog.findChild<QPlainTextEdit *>( QLatin1String( "runHistoryLogTail" ) );
    auto *metrics = dialog.findChild<QPlainTextEdit *>( QLatin1String( "runHistoryMetrics" ) );
    auto *pinButton = buttonByName( dialog, "runHistoryPinButton" );
    auto *outputsButton = buttonByName( dialog, "runHistoryOutputsButton" );
    REQUIRE( table );
    REQUIRE( paramsTree );
    REQUIRE( logTail );
    REQUIRE( metrics );
    REQUIRE( pinButton );
    REQUIRE( outputsButton );
    REQUIRE( table->selectionModel() );

    // refreshForTests already aimed the current index at the newest row
    // (task-11, no outputs) via the identity-based reselect.
    REQUIRE( paramsTree->topLevelItemCount() == 2 ); // sanitized param summary rows
    REQUIRE( logTail->toPlainText() == QStringLiteral( "started\nsucceeded" ) );
    REQUIRE_FALSE( metrics->toPlainText().isEmpty() );
    REQUIRE_FALSE( outputsButton->isEnabled() ); // outputCount == 0
    REQUIRE( pinButton->isEnabled() );

    // Pin toggles the store row.
    pinButton->click();
    REQUIRE( store.find( "task-11" )->pinnedAtMs > 0 );
    REQUIRE( pinButton->text()
             == QCoreApplication::translate( "RunHistoryDialog", "Unpin" ) );
    pinButton->click();
    REQUIRE( store.find( "task-11" )->pinnedAtMs == 0 );

    // Selecting the run with committed outputs enables the link; clicking it
    // emits the execution id the dock creator routes to the Outputs tab.
    table->selectionModel()->setCurrentIndex(
        table->model()->index( 1, 0 ),
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows );
    REQUIRE( outputsButton->isEnabled() );
    outputsButton->click();
    REQUIRE( requestedExecution == QStringLiteral( "task-10" ) );
}
