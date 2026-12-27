/***************************************************************************
  app/dialogs/run_history_dialog.cpp — see run_history_dialog.h.
 ***************************************************************************/

#include "app/dialogs/run_history_dialog.h"

#include "app/design_tokens.h"
#include "app/run_history/run_history_aggregate_model.h"
#include "app/run_history/run_history_delegate.h"
#include "app/run_history/run_history_model.h"
#include "app/session/recent_projects.h"
#include "app/session/session_paths.h"
#include "processing/framework/algorithm_descriptor.h"
#include "processing/framework/atomic_algorithm_registry.h"
#include "processing/framework/run_record_export.h"
#include "processing/framework/run_record_store.h"
#include "processing/framework/task_center.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSplitter>
#include <QTableView>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <optional>

#include <json/json.h>

namespace sicnu::app
{
using sicnu::run_history::RunRecordFilter;
using sicnu::run_history::RunRecordStore;

namespace
{

std::string metricsText( const Json::Value &metrics )
{
    if ( !metrics.isObject() || metrics.empty() )
        return {};
    return Json::writeString( Json::StreamWriterBuilder(), metrics );
}

QString algorithmComboText( const QString &id )
{
    return id.isEmpty() ? QObject::tr( "All algorithms" ) : id;
}

/// GOAL autonomy default 4: aggregation reads at most this many newest rows
/// per volume and at most this many volumes per refresh.
constexpr long long kAggregatePerVolumeLimit = 1000;
constexpr int kAggregateMaxVolumes = 30;

} // namespace

// Keep tr() fully qualified: moc uses the namespace-qualified class name as
// the runtime translation context, and whole-tree lupdate scans must extract
// the same context.
RunHistoryDialog::RunHistoryDialog( QWidget *parent )
    : QWidget( parent )
    , m_model( new RunHistoryModel( this ) )
    , m_aggregateModel( new RunHistoryAggregateModel( this ) )
    , m_delegate( new RunHistoryDelegate( this ) )
{
    auto *toolbarLayout = new QHBoxLayout();
    toolbarLayout->setContentsMargins( SicnuUi::Tokens::spacing( 2 ),
                                       SicnuUi::Tokens::spacing( 2 ),
                                       SicnuUi::Tokens::spacing( 2 ), 0 );

    m_allProjectsCheck = new QCheckBox( sicnu::app::RunHistoryDialog::tr( "All projects" ), this );
    m_allProjectsCheck->setObjectName( QStringLiteral( "runHistoryAllProjectsCheck" ) );
    m_allProjectsCheck->setToolTip(
        sicnu::app::RunHistoryDialog::tr( "Read-only view over every recent project's run history "
            "(the current project stays writable)" ) );
    toolbarLayout->addWidget( m_allProjectsCheck );

    m_searchEdit = new QLineEdit( this );
    m_searchEdit->setObjectName( QStringLiteral( "runHistorySearchEdit" ) );
    m_searchEdit->setPlaceholderText( sicnu::app::RunHistoryDialog::tr( "Search algorithm, execution or parameter…" ) );
    m_searchEdit->setClearButtonEnabled( true );
    toolbarLayout->addWidget( m_searchEdit, 1 );

    m_statusCombo = new QComboBox( this );
    m_statusCombo->setObjectName( QStringLiteral( "runHistoryStatusCombo" ) );
    m_statusCombo->addItem( sicnu::app::RunHistoryDialog::tr( "All statuses" ), QString() );
    m_statusCombo->addItem( sicnu::app::RunHistoryDialog::tr( "Finished" ), QStringLiteral( "completed" ) );
    m_statusCombo->addItem( sicnu::app::RunHistoryDialog::tr( "Failed" ), QStringLiteral( "failed" ) );
    m_statusCombo->addItem( sicnu::app::RunHistoryDialog::tr( "Cancelled" ), QStringLiteral( "canceled" ) );
    toolbarLayout->addWidget( m_statusCombo );

    m_algorithmCombo = new QComboBox( this );
    m_algorithmCombo->setObjectName( QStringLiteral( "runHistoryAlgorithmCombo" ) );
    toolbarLayout->addWidget( m_algorithmCombo );

    m_timeCombo = new QComboBox( this );
    m_timeCombo->setObjectName( QStringLiteral( "runHistoryTimeCombo" ) );
    m_timeCombo->addItem( sicnu::app::RunHistoryDialog::tr( "Any time" ), 0LL );
    m_timeCombo->addItem( sicnu::app::RunHistoryDialog::tr( "Last 24 hours" ), 24LL * 3600 * 1000 );
    m_timeCombo->addItem( sicnu::app::RunHistoryDialog::tr( "Last 7 days" ), 7LL * 24 * 3600 * 1000 );
    m_timeCombo->addItem( sicnu::app::RunHistoryDialog::tr( "Last 30 days" ), 30LL * 24 * 3600 * 1000 );
    toolbarLayout->addWidget( m_timeCombo );

    m_surfaceCombo = new QComboBox( this );
    m_surfaceCombo->setObjectName( QStringLiteral( "runHistorySurfaceCombo" ) );
    m_surfaceCombo->addItem( sicnu::app::RunHistoryDialog::tr( "All sources" ), QString() );
    m_surfaceCombo->addItem( QStringLiteral( "GUI" ), QStringLiteral( "gui" ) );
    m_surfaceCombo->addItem( QStringLiteral( "CLI" ), QStringLiteral( "cli" ) );
    m_surfaceCombo->addItem( QStringLiteral( "MCP" ), QStringLiteral( "mcp" ) );
    m_surfaceCombo->addItem( QStringLiteral( "Pi" ), QStringLiteral( "pi" ) );
    toolbarLayout->addWidget( m_surfaceCombo );

    m_countLabel = new QLabel( this );
    m_countLabel->setObjectName( QStringLiteral( "runHistoryCountLabel" ) );
    toolbarLayout->addWidget( m_countLabel );

    auto *splitter = new QSplitter( Qt::Horizontal, this );
    splitter->setObjectName( QStringLiteral( "runHistorySplitter" ) );

    m_table = new QTableView( splitter );
    m_table->setObjectName( QStringLiteral( "runHistoryTableView" ) );
    m_table->setModel( m_model );
    m_table->setItemDelegate( m_delegate );
    m_table->setSelectionBehavior( QAbstractItemView::SelectRows );
    m_table->setSelectionMode( QAbstractItemView::SingleSelection );
    m_table->setEditTriggers( QAbstractItemView::NoEditTriggers );
    m_table->setShowGrid( false );
    m_table->horizontalHeader()->setStretchLastSection( false );
    m_table->horizontalHeader()->setSectionResizeMode( 0, QHeaderView::Stretch );
    m_table->verticalHeader()->setVisible( false );
    m_table->verticalHeader()->setDefaultSectionSize(
        SicnuUi::Tokens::toolbarRowHeight( fontMetrics() ) );
    splitter->addWidget( m_table );

    auto *detailsPane = new QWidget( splitter );
    auto *detailsLayout = new QVBoxLayout( detailsPane );
    detailsLayout->setContentsMargins( SicnuUi::Tokens::spacing( 2 ), SicnuUi::Tokens::spacing( 2 ),
                                       SicnuUi::Tokens::spacing( 2 ), SicnuUi::Tokens::spacing( 2 ) );

    m_paramsTree = new QTreeWidget( detailsPane );
    m_paramsTree->setObjectName( QStringLiteral( "runHistoryParamsTree" ) );
    m_paramsTree->setHeaderLabels( { sicnu::app::RunHistoryDialog::tr( "Parameter" ),
                                     sicnu::app::RunHistoryDialog::tr( "Type" ),
                                     sicnu::app::RunHistoryDialog::tr( "Value" ) } );
    m_paramsTree->setRootIsDecorated( false );
    m_paramsTree->setColumnWidth( 0, 180 );
    m_paramsTree->setColumnWidth( 1, 80 );
    detailsLayout->addWidget( m_paramsTree, 2 );

    QLabel *logLabel = new QLabel( sicnu::app::RunHistoryDialog::tr( "Log tail (last 200 lines)" ), detailsPane );
    detailsLayout->addWidget( logLabel );
    m_logTail = new QPlainTextEdit( detailsPane );
    m_logTail->setObjectName( QStringLiteral( "runHistoryLogTail" ) );
    m_logTail->setReadOnly( true );
    m_logTail->setMaximumHeight( 160 );
    detailsLayout->addWidget( m_logTail );

    QLabel *metricsLabel = new QLabel( sicnu::app::RunHistoryDialog::tr( "Metrics" ), detailsPane );
    detailsLayout->addWidget( metricsLabel );
    m_metrics = new QPlainTextEdit( detailsPane );
    m_metrics->setObjectName( QStringLiteral( "runHistoryMetrics" ) );
    m_metrics->setReadOnly( true );
    m_metrics->setMaximumHeight( 120 );
    detailsLayout->addWidget( m_metrics );

    auto *detailsButtons = new QHBoxLayout();
    m_pinButton = new QPushButton( sicnu::app::RunHistoryDialog::tr( "Pin" ), detailsPane );
    m_pinButton->setObjectName( QStringLiteral( "runHistoryPinButton" ) );
    m_pinButton->setEnabled( false );
    detailsButtons->addWidget( m_pinButton );
    m_rerunButton = new QPushButton( sicnu::app::RunHistoryDialog::tr( "Rerun" ), detailsPane );
    m_rerunButton->setObjectName( QStringLiteral( "runHistoryRerunButton" ) );
    m_rerunButton->setEnabled( false );
    detailsButtons->addWidget( m_rerunButton );
    m_outputsButton = new QPushButton( sicnu::app::RunHistoryDialog::tr( "Show outputs" ), detailsPane );
    m_outputsButton->setObjectName( QStringLiteral( "runHistoryOutputsButton" ) );
    m_outputsButton->setEnabled( false );
    detailsButtons->addWidget( m_outputsButton );
    m_jumpButton = new QPushButton( sicnu::app::RunHistoryDialog::tr( "Go to project" ), detailsPane );
    m_jumpButton->setObjectName( QStringLiteral( "runHistoryJumpButton" ) );
    m_jumpButton->setEnabled( false );
    m_jumpButton->setVisible( false );
    detailsButtons->addWidget( m_jumpButton );
    m_exportButton = new QPushButton( sicnu::app::RunHistoryDialog::tr( "Export…" ), detailsPane );
    m_exportButton->setObjectName( QStringLiteral( "runHistoryExportButton" ) );
    detailsButtons->addWidget( m_exportButton );
    m_pruneButton = new QPushButton( sicnu::app::RunHistoryDialog::tr( "Clean up…" ), detailsPane );
    m_pruneButton->setObjectName( QStringLiteral( "runHistoryPruneButton" ) );
    detailsButtons->addWidget( m_pruneButton );
    detailsButtons->addStretch( 1 );
    detailsLayout->addLayout( detailsButtons );

    splitter->addWidget( detailsPane );
    splitter->setStretchFactor( 0, 3 );
    splitter->setStretchFactor( 1, 2 );

    auto *mainLayout = new QVBoxLayout( this );
    mainLayout->setContentsMargins( 0, 0, 0, 0 );
    mainLayout->addLayout( toolbarLayout );
    mainLayout->addWidget( splitter, 1 );

    connect( m_searchEdit, &QLineEdit::textChanged, this, [this] { applyFilters(); } );
    connect( m_statusCombo, &QComboBox::currentIndexChanged, this, [this] { applyFilters(); } );
    connect( m_algorithmCombo, &QComboBox::currentIndexChanged, this, [this] { applyFilters(); } );
    connect( m_timeCombo, &QComboBox::currentIndexChanged, this, [this] { applyFilters(); } );
    connect( m_surfaceCombo, &QComboBox::currentIndexChanged, this, [this] { applyFilters(); } );
    connect( m_allProjectsCheck, &QCheckBox::toggled, this,
             [this]
             {
                 // The aggregate view is a read-only snapshot: polling does
                 // not re-run it every tick (GOAL autonomy default 4 caps a
                 // refresh at ~2s); filters/toggles re-run it explicitly.
                 if ( m_allProjectsCheck->isChecked() )
                     m_refreshTimer->stop();
                 else if ( isVisible() )
                     m_refreshTimer->start();
                 refresh();
             } );
    connectTableSelection();
    connect( m_pinButton, &QPushButton::clicked, this, &RunHistoryDialog::togglePin );
    connect( m_rerunButton, &QPushButton::clicked, this, &RunHistoryDialog::rerun );
    connect( m_outputsButton, &QPushButton::clicked, this,
             [this]
             {
                 const QString executionId = selectedExecutionId();
                 if ( !executionId.isEmpty() )
                     emit showOutputsRequested( executionId );
             } );
    connect( m_jumpButton, &QPushButton::clicked, this,
             [this]
             {
                 const QModelIndex index = m_table->selectionModel()->currentIndex();
                 const sicnu::run_history::AggregateRunRecord *entry =
                     m_aggregateModel->recordAtRow( index.row() );
                 if ( entry )
                     emit jumpToProjectRequested(
                         QString::fromStdString( entry->projectPath ) );
             } );
    connect( m_exportButton, &QPushButton::clicked, this, &RunHistoryDialog::exportRuns );
    connect( m_pruneButton, &QPushButton::clicked, this, &RunHistoryDialog::pruneRuns );

    m_refreshTimer = new QTimer( this );
    m_refreshTimer->setInterval( 1000 );
    connect( m_refreshTimer, &QTimer::timeout, this, &RunHistoryDialog::refresh );

    refresh();
}

RunHistoryDialog::~RunHistoryDialog() = default;

void RunHistoryDialog::setStorePathProvider( std::function<std::string()> provider )
{
    m_storePathProvider = std::move( provider );
    refresh();
}

void RunHistoryDialog::setAggregateVolumesProvider(
    std::function<std::vector<sicnu::run_history::AggregateVolume>()> provider )
{
    m_aggregateVolumesProvider = std::move( provider );
    if ( m_allProjectsCheck->isChecked() )
        refresh();
}

void RunHistoryDialog::connectTableSelection()
{
    connect( m_table->selectionModel(), &QItemSelectionModel::selectionChanged,
             this, &RunHistoryDialog::onSelectionChanged );
    connect( m_table->selectionModel(), &QItemSelectionModel::currentRowChanged,
             this, [this] { populateDetails(); } );
}

void RunHistoryDialog::refreshForTests()
{
    refresh();
}

void RunHistoryDialog::refresh()
{
    if ( m_allProjectsCheck->isChecked() )
    {
        refreshAggregate();
        return;
    }
    refreshSingle();
}

void RunHistoryDialog::refreshSingle()
{
    // Returning from the aggregate view restores the interactive single-store
    // table (the selection model is replaced by the swap — reconnect).
    if ( m_table->model() != m_model )
    {
        m_table->setModel( m_model );
        connectTableSelection();
        m_jumpButton->setVisible( false );
    }

    // Re-open the store when the provider resolves a different governance DB
    // (project switch) — the notification center store-path pattern. The
    // latch is the last ATTEMPTED path, not the last succeeded one: a failed
    // switch must not re-attempt on every tick, and returning to the previous
    // workspace must re-open it (review 2-P1-4).
    std::string path;
    if ( m_storePathProvider )
        path = m_storePathProvider();
    RunRecordStore &store = RunRecordStore::instance();
    if ( path.empty() && !m_openStorePath.isEmpty() )
    {
        // Workspace closed (review R2-15 idiom in the notification center):
        // degrade to session-local instead of presenting the previous
        // workspace's rows as current history (UI3-01-F04).
        store.close();
        m_openStorePath.clear();
        m_attemptedStorePath.clear();
    }
    else if ( !path.empty() && path != m_attemptedStorePath.toStdString() )
    {
        m_attemptedStorePath = QString::fromStdString( path );
        const QString previousOpenPath = m_openStorePath;
        std::string error;
        if ( store.open( path, &error ) )
        {
            m_openStorePath = QString::fromStdString( path );
        }
        else
        {
            // open() swaps the connection only on success, so the rows still
            // come from previousOpenPath (or from memory when nothing was
            // open). Keep the label/export source honest about that file;
            // the latch above prevents a retry storm on every poll tick.
            if ( store.memoryOnly() )
                m_openStorePath.clear();
            else
                m_openStorePath = previousOpenPath;
            emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Run history stays session-local: %1" )
                                     .arg( QString::fromStdString( error ) ) );
        }
    }

    // Polling refresh and combo/search filtering share one filter path — a
    // filtered view must never revert to the full list on the tick
    // (review 2-P1-2).
    const RunRecordFilter filter = buildFilter();
    const QVector<sicnu::run_history::RunRecord> records =
        [&store, &filter]
        {
            QVector<sicnu::run_history::RunRecord> result;
            const std::vector<sicnu::run_history::RunRecord> rows = store.list( filter );
            result.reserve( rows.size() );
            for ( const sicnu::run_history::RunRecord &row : rows )
                result.append( row );
            return result;
        }();

    // Selection survives the model reset by identity (§17 R29 pattern); an
    // identity gone from the model is honestly dropped — fall back to the
    // newest row so the details pane never shows a stale selection.
    const QString previousIdentity = selectedExecutionId();
    m_model->setRecords( records );

    // Rebuild the algorithm filter, preserving the current selection.
    const QString previous = currentAlgorithmFilter();
    QSignalBlocker blocker( m_algorithmCombo );
    m_algorithmCombo->clear();
    m_algorithmCombo->addItem( algorithmComboText( QString() ), QString() );
    const QStringList algorithms = m_model->distinctAlgorithms();
    for ( const QString &id : algorithms )
        m_algorithmCombo->addItem( id, id );
    const int previousIndex = m_algorithmCombo->findData( previous );
    m_algorithmCombo->setCurrentIndex( previousIndex >= 0 ? previousIndex : 0 );
    blocker.unblock();

    if ( !m_openStorePath.isEmpty() )
        m_countLabel->setText( store.memoryOnly()
                                   ? sicnu::app::RunHistoryDialog::tr( "%1 runs (session-local)" )
                                         .arg( m_model->rowCount() )
                               : sicnu::app::RunHistoryDialog::tr( "%1 runs" ).arg( m_model->rowCount() ) );
    else
        m_countLabel->setText( sicnu::app::RunHistoryDialog::tr( "%1 runs (session-local)" ).arg( m_model->rowCount() ) );

    int reselect = previousIdentity.isEmpty() ? -1 : m_model->rowForIdentity( previousIdentity );
    if ( reselect < 0 && m_model->rowCount() > 0 )
        reselect = 0;
    if ( reselect >= 0 )
        m_table->selectRow( reselect );
    populateDetails();
}

void RunHistoryDialog::refreshAggregate()
{
    // Read-only by construction: volumes come from the injected provider or
    // the session's recent projects, every volume is opened read-only by the
    // aggregation core, and nothing here touches a project database
    // (GOAL Mission; DECISIONS D-4/D-6).
    std::vector<sicnu::run_history::AggregateVolume> volumes =
        m_aggregateVolumesProvider
            ? m_aggregateVolumesProvider()
            : defaultAggregateVolumes(
                  sicnu::app::session::sessionDataDir().toStdString(),
                  m_openStorePath.toStdString() );
    sicnu::run_history::AggregateOptions options;
    options.filter = buildFilter(); // per-volume limit is overridden below
    options.perVolumeLimit = kAggregatePerVolumeLimit;
    options.maxVolumes = kAggregateMaxVolumes;
    const sicnu::run_history::AggregateResult result =
        sicnu::run_history::aggregateRunHistory( volumes, options );

    QVector<sicnu::run_history::AggregateRunRecord> rows;
    rows.reserve( static_cast<qsizetype>( result.merged.size() ) );
    for ( const sicnu::run_history::AggregateRunRecord &entry : result.merged )
        rows.append( entry );

    // Selection survives the model reset by identity (the single-view rule).
    const QString previousIdentity = selectedExecutionId();
    if ( m_table->model() != m_aggregateModel )
    {
        m_table->setModel( m_aggregateModel );
        connectTableSelection();
        m_jumpButton->setVisible( true );
    }
    m_aggregateModel->setAggregates( rows );

    // Rebuild the algorithm filter, preserving the current selection.
    const QString previous = currentAlgorithmFilter();
    QSignalBlocker blocker( m_algorithmCombo );
    m_algorithmCombo->clear();
    m_algorithmCombo->addItem( algorithmComboText( QString() ), QString() );
    const QStringList algorithms = m_aggregateModel->distinctAlgorithms();
    for ( const QString &id : algorithms )
        m_algorithmCombo->addItem( id, id );
    const int previousIndex = m_algorithmCombo->findData( previous );
    m_algorithmCombo->setCurrentIndex( previousIndex >= 0 ? previousIndex : 0 );
    blocker.unblock();

    const int unreadable = result.unreadableCount();
    m_countLabel->setText( unreadable > 0
                               ? sicnu::app::RunHistoryDialog::tr( "%1 runs · %n project(s) unreadable", nullptr, unreadable )
                                     .arg( m_aggregateModel->rowCount() )
                               : sicnu::app::RunHistoryDialog::tr( "%1 runs · %n project(s)", nullptr,
                                     static_cast<int>( result.volumes.size() ) )
                                     .arg( m_aggregateModel->rowCount() ) );

    int reselect =
        previousIdentity.isEmpty() ? -1 : m_aggregateModel->rowForIdentity( previousIdentity );
    if ( reselect < 0 && m_aggregateModel->rowCount() > 0 )
        reselect = 0;
    if ( reselect >= 0 )
        m_table->selectRow( reselect );
    populateDetails();
}

void RunHistoryDialog::applyFilters()
{
    refresh();
}

sicnu::run_history::RunRecordFilter RunHistoryDialog::buildFilter() const
{
    RunRecordFilter filter;
    filter.limit = RunHistoryModel::kMaxRows;
    filter.search = m_searchEdit->text().toStdString();
    const QString status = currentStatusFilter();
    if ( !status.isEmpty() )
        filter.statuses = { status.toStdString() };
    const QString surface = currentSurfaceFilter();
    if ( !surface.isEmpty() )
        filter.surfaces = { surface.toStdString() };
    const QString algorithm = currentAlgorithmFilter();
    if ( !algorithm.isEmpty() )
        filter.algorithms = { algorithm.toStdString() };
    filter.fromMs = currentFromMs();
    return filter;
}

void RunHistoryDialog::onSelectionChanged()
{
    populateDetails();
}

QString RunHistoryDialog::selectedExecutionId() const
{
    const QModelIndex index = m_table->selectionModel()->currentIndex();
    if ( !index.isValid() )
        return QString();
    if ( m_table->model() == m_aggregateModel )
        return m_aggregateModel->identityAtRow( index.row() );
    return m_model->identityAtRow( index.row() );
}

QString RunHistoryDialog::currentStatusFilter() const
{
    return m_statusCombo->currentData().toString();
}

QString RunHistoryDialog::currentSurfaceFilter() const
{
    return m_surfaceCombo->currentData().toString();
}

long long RunHistoryDialog::currentFromMs() const
{
    const long long window = m_timeCombo->currentData().toLongLong();
    return window > 0 ? sicnu::run_history::runRecordNowMs() - window : 0;
}

QString RunHistoryDialog::currentAlgorithmFilter() const
{
    return m_algorithmCombo->currentData().toString();
}

void RunHistoryDialog::populateDetails()
{
    const QString executionId = selectedExecutionId();
    if ( m_allProjectsCheck->isChecked() )
    {
        // Aggregate rows are read-only (DECISIONS D-4): details render from
        // the row itself — never from a store lookup — and the write actions
        // stay disabled while the jump link carries the owning project.
        m_paramsTree->clear();
        m_logTail->clear();
        m_metrics->clear();
        const QModelIndex index = m_table->selectionModel()->currentIndex();
        const sicnu::run_history::AggregateRunRecord *entry =
            index.isValid() ? m_aggregateModel->recordAtRow( index.row() ) : nullptr;
        if ( !entry )
        {
            m_jumpButton->setEnabled( false );
            return;
        }
        for ( const sicnu::run_history::RunParamValue &param : entry->record.paramSummary )
        {
            new QTreeWidgetItem( m_paramsTree,
                                 QStringList{ QString::fromStdString( param.name ),
                                              QString::fromStdString( param.type ),
                                              QString::fromStdString( param.value ) } );
        }
        m_logTail->setPlainText( QString::fromStdString( entry->record.logTail ) );
        m_metrics->setPlainText( QString::fromStdString( metricsText( entry->record.metrics ) ) );
        m_pinButton->setEnabled( false );
        m_pinButton->setText( sicnu::app::RunHistoryDialog::tr( "Pin" ) );
        m_rerunButton->setEnabled( false );
        m_outputsButton->setEnabled( false );
        m_pruneButton->setEnabled( false ); // aggregate stays read-only (D-4)
        m_exportButton->setEnabled( true ); // export is a read too
        m_jumpButton->setEnabled( !entry->projectPath.empty() );
        return;
    }
    m_jumpButton->setVisible( false );
    m_pruneButton->setEnabled( !m_openStorePath.isEmpty() );
    m_exportButton->setEnabled( true );
    const std::optional<sicnu::run_history::RunRecord> record =
        executionId.isEmpty()
            ? std::nullopt
            : RunRecordStore::instance().find( executionId.toStdString() );
    m_paramsTree->clear();
    m_logTail->clear();
    m_metrics->clear();
    if ( !record.has_value() )
    {
        m_pinButton->setEnabled( false );
        m_rerunButton->setEnabled( false );
        m_outputsButton->setEnabled( false );
        m_pinButton->setText( sicnu::app::RunHistoryDialog::tr( "Pin" ) );
        return;
    }
    for ( const sicnu::run_history::RunParamValue &param : record->paramSummary )
    {
        new QTreeWidgetItem( m_paramsTree,
                             QStringList{ QString::fromStdString( param.name ),
                                          QString::fromStdString( param.type ),
                                          QString::fromStdString( param.value ) } );
    }
    m_logTail->setPlainText( QString::fromStdString( record->logTail ) );
    m_metrics->setPlainText( QString::fromStdString( metricsText( record->metrics ) ) );
    m_pinButton->setEnabled( true );
    m_pinButton->setText( record->pinnedAtMs > 0
                              ? sicnu::app::RunHistoryDialog::tr( "Unpin" )
                              : sicnu::app::RunHistoryDialog::tr( "Pin" ) );
    m_rerunButton->setEnabled( true );
    m_outputsButton->setEnabled( record->outputCount > 0 );
}

void RunHistoryDialog::togglePin()
{
    const QString executionId = selectedExecutionId();
    if ( executionId.isEmpty() )
        return;
    RunRecordStore &store = RunRecordStore::instance();
    const std::optional<sicnu::run_history::RunRecord> record =
        store.find( executionId.toStdString() );
    const bool pinned = record.has_value() && record->pinnedAtMs > 0;
    const bool ok = pinned ? store.unpin( executionId.toStdString() )
                           : store.pin( executionId.toStdString() );
    if ( ok )
        emit actionFeedback( pinned ? sicnu::app::RunHistoryDialog::tr( "Unpinned %1" ).arg( executionId )
                                    : sicnu::app::RunHistoryDialog::tr( "Pinned %1" ).arg( executionId ) );
    populateDetails();
    refresh();
}

QVariantMap RunHistoryDialog::rerunParams( const sicnu::run_history::RunRecord &record )
{
    QVariantMap params;
    for ( const sicnu::run_history::RunParamValue &entry : record.paramSummary )
    {
        // Placeholders and redacted values are not reproducible parameters —
        // they are omitted here and listed by rerunDrifts for confirmation
        // (review 2-P2-5): submitting "(null)"/"[object]"/"[redacted]" as a
        // value would silently feed garbage to the adapter.
        if ( entry.type == "null" || entry.type == "array" || entry.type == "object" )
            continue;
        if ( entry.value == "[redacted]" )
            continue;
        const QString name = QString::fromStdString( entry.name );
        if ( entry.type == "number" )
        {
            bool ok = false;
            const double value = QString::fromStdString( entry.value ).toDouble( &ok );
            params[name] = ok ? QVariant( value )
                              : QVariant( QString::fromStdString( entry.value ) );
        }
        else if ( entry.type == "boolean" )
        {
            params[name] = entry.value == "true";
        }
        else
        {
            // String values resubmit as recorded — a pathReduced entry carries
            // the basename only, which rerunDrifts surfaces for confirmation
            // (review 2-P1-1).
            params[name] = QString::fromStdString( entry.value );
        }
    }
    return params;
}

QStringList RunHistoryDialog::rerunDrifts(
    const sicnu::run_history::RunRecord &record,
    const sicnu::processing::AlgorithmDescriptor *descriptor )
{
    QStringList drifts;
    if ( !descriptor )
    {
        drifts << QObject::tr( "Algorithm '%1' is no longer registered" )
                      .arg( QString::fromStdString( record.algorithmId ) );
        return drifts;
    }
    // Values that cannot be reproduced from the sanitized record are drift
    // entries too (reviews 2-P1-1 / 2-P2-5): the confirm dialog is what
    // keeps a non-reconstructible rerun honest.
    for ( const sicnu::run_history::RunParamValue &entry : record.paramSummary )
    {
        const QString name = QString::fromStdString( entry.name );
        if ( entry.type == "null" || entry.type == "array" || entry.type == "object" )
            drifts << QObject::tr( "Input '%1' was recorded as %2 — not reproducible; rerun omits it" )
                          .arg( name, QString::fromStdString( entry.value ) );
        else if ( entry.value == "[redacted]" )
            drifts << QObject::tr( "Input '%1' was recorded redacted; rerun omits it" ).arg( name );
        else if ( entry.pathReduced && entry.type == "string" )
            drifts << QObject::tr( "Input '%1' was recorded as the file name '%2' — confirm the data source in the current workspace" )
                          .arg( name, QString::fromStdString( entry.value ) );
    }
    // The descriptor's declared input ports are the authoritative drift
    // basis: required ports missing from the recorded summary, and recorded
    // port values whose type drifted away from the path/string form ports
    // take. Scalar keys the descriptor no longer mentions are additive
    // evolution, not a drift.
    std::map<std::string, std::string> recordedTypes;
    for ( const sicnu::run_history::RunParamValue &entry : record.paramSummary )
        recordedTypes[entry.name] = entry.type;
    for ( const sicnu::processing::PortDescriptor &port : descriptor->inputs )
    {
        const auto it = recordedTypes.find( port.name );
        if ( it == recordedTypes.end() )
        {
            if ( port.required )
                drifts << QObject::tr( "Missing required input '%1'" )
                              .arg( QString::fromStdString( port.name ) );
            continue;
        }
        // Port values are path strings; a numeric/boolean recording for a
        // port name means the algorithm changed what it consumes.
        if ( it->second != "string" && it->second != "null" )
            drifts << QObject::tr( "Input '%1' expects a path, recorded as %2" )
                          .arg( QString::fromStdString( port.name ),
                                QString::fromStdString( it->second ) );
    }
    return drifts;
}

long RunHistoryDialog::submitRerun( const sicnu::run_history::RunRecord &record )
{
    const QVariantMap params = rerunParams( record );
    // Same seam as the original GUI submission — enqueueTask with the
    // recorded algorithm id; approval gates apply unchanged (GOAL default 5).
    return sicnu::TaskCenter::instance().enqueueTask(
        QString::fromStdString( record.algorithmId ), params,
        /*autoLoad=*/false, sicnu::TaskPriority::Normal, {},
        /*autoDispatch=*/true, /*resourceEstimateOverrideMb=*/0,
        QStringLiteral( "gui" ) );
}

void RunHistoryDialog::rerun()
{
    const QString executionId = selectedExecutionId();
    if ( executionId.isEmpty() )
        return;
    const std::optional<sicnu::run_history::RunRecord> record =
        RunRecordStore::instance().find( executionId.toStdString() );
    if ( !record.has_value() )
        return;

    // Schema-drift gate (GOAL default 2): the difference list is shown for
    // confirmation before anything is resubmitted; cancel is the default.
    const auto adapter = sicnu::processing::AtomicAlgorithmRegistry::instance().findAdapter(
        record->algorithmId );
    sicnu::processing::AlgorithmDescriptor descriptor =
        adapter ? adapter->descriptor() : sicnu::processing::AlgorithmDescriptor{};
    const QStringList drifts = rerunDrifts( *record, adapter ? &descriptor : nullptr );
    if ( !drifts.isEmpty() )
    {
        QMessageBox box( this );
        box.setWindowTitle( sicnu::app::RunHistoryDialog::tr( "Algorithm schema changed" ) );
        box.setText( sicnu::app::RunHistoryDialog::tr( "The algorithm schema changed since this run. "
                         "Review the differences before resubmitting." ) );
        box.setDetailedText( drifts.join( QLatin1Char( '\n' ) ) );
        box.setStandardButtons( QMessageBox::Ok | QMessageBox::Cancel );
        box.setDefaultButton( QMessageBox::Cancel );
        if ( box.exec() != QMessageBox::Ok )
        {
            emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Rerun cancelled for %1" ).arg( executionId ) );
            return;
        }
    }

    const long taskId = submitRerun( *record );
    if ( taskId > 0 )
        emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Resubmitted %1 as task-%2" )
                                 .arg( executionId )
                                 .arg( taskId ) );
    else
        emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Rerun rejected for %1" ).arg( executionId ) );
}

void RunHistoryDialog::exportRuns()
{
    // The projected records are the export source in BOTH modes — a filtered
    // export exports exactly what the panel shows (GOAL WP B). The aggregate
    // export carries per-row project provenance (review 2-P2) so a cross-
    // project export keeps rows distinguishable.
    std::vector<sicnu::run_history::RunRecord> records;
    std::vector<std::string> projectLabels;
    // Non-localized schema value: sicnu.run-history-export/1's source rides
    // the file, so it must not drift with the UI language.
    const std::string source =
        m_allProjectsCheck->isChecked() ? std::string( "all-projects" )
                                        : m_openStorePath.toStdString();
    if ( m_allProjectsCheck->isChecked() )
    {
        for ( int row = 0; row < m_aggregateModel->rowCount(); ++row )
        {
            if ( const sicnu::run_history::AggregateRunRecord *entry =
                     m_aggregateModel->recordAtRow( row ) )
            {
                records.push_back( entry->record );
                projectLabels.push_back( entry->projectLabel );
            }
        }
    }
    else
    {
        records = RunRecordStore::instance().list( buildFilter() );
    }

    QFileDialog dialog( this );
    dialog.setWindowTitle( sicnu::app::RunHistoryDialog::tr( "Export run history" ) );
    dialog.setAcceptMode( QFileDialog::AcceptSave );
    dialog.setNameFilters( { sicnu::app::RunHistoryDialog::tr( "JSON (*.json)" ),
                             sicnu::app::RunHistoryDialog::tr( "CSV (*.csv)" ) } );
    dialog.selectNameFilter( sicnu::app::RunHistoryDialog::tr( "JSON (*.json)" ) );
    if ( dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty() )
        return;
    const QString path = dialog.selectedFiles().first();
    // Extension decides when present; the selected filter is the fallback
    // for extension-less paths (review 2-P3).
    const QFileInfo pathInfo( path );
    std::string format;
    const QString suffix = pathInfo.suffix().toLower();
    if ( suffix == QLatin1String( "csv" ) )
        format = "csv";
    else if ( suffix == QLatin1String( "json" ) )
        format = "json";
    else
        format = dialog.selectedNameFilter().contains( QLatin1String( "CSV" ),
                                                       Qt::CaseInsensitive )
                     ? "csv"
                     : "json";

    const sicnu::run_history::RunHistoryExportResult result =
        sicnu::run_history::exportRunHistory(
            records, format, path.toStdString(), source,
            m_allProjectsCheck->isChecked() ? &projectLabels : nullptr );
    if ( !result.ok )
    {
        emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Export failed: %1" )
                                 .arg( QString::fromStdString( result.error ) ) );
        return;
    }
    emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Exported %1 runs to %2" ).arg( result.rows ).arg( path ) );
}

void RunHistoryDialog::pruneRuns()
{
    // Cross-project deletion is outside the read-only aggregation boundary
    // (DECISIONS D-4): the aggregate view keeps the button disabled, so this
    // only ever runs against the open store.
    if ( m_openStorePath.isEmpty() )
        return;

    bool ok = false;
    const int days = QInputDialog::getInt(
        this, sicnu::app::RunHistoryDialog::tr( "Clean up run history" ),
        sicnu::app::RunHistoryDialog::tr( "Delete unpinned runs finished longer than this many days ago:" ),
        static_cast<int>( sicnu::run_history::RunHistoryPrunePlan::kDefaultOlderThanDays ),
        /*min=*/1, /*max=*/3650, /*step=*/1, &ok );
    if ( !ok )
        return;

    const sicnu::run_history::RunHistoryPrunePlan plan =
        sicnu::run_history::planRunHistoryPrune(
            m_openStorePath.toStdString(), days,
            sicnu::run_history::runRecordNowMs() );
    if ( !plan.readable )
    {
        emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Prune plan failed: %1" )
                                 .arg( QString::fromStdString( plan.error ) ) );
        return;
    }

    QMessageBox box( this );
    box.setWindowTitle( sicnu::app::RunHistoryDialog::tr( "Clean up run history" ) );
    box.setText( sicnu::app::RunHistoryDialog::tr( "%1 run(s) match: finished before %2 and not pinned.\n"
                     "%3 pinned run(s) are always kept.\n"
                     "Delete these %1 run(s) from %4?" )
                     .arg( static_cast<qulonglong>( plan.candidates.size() ) )
                     .arg( QDateTime::fromMSecsSinceEpoch( plan.cutoffMs )
                               .toString( QStringLiteral( "yyyy-MM-dd HH:mm:ss" ) ) )
                     .arg( static_cast<qulonglong>( plan.pinned ) )
                     .arg( m_openStorePath ) );
    box.setStandardButtons( QMessageBox::Ok | QMessageBox::Cancel );
    box.setDefaultButton( QMessageBox::Cancel );
    if ( box.exec() != QMessageBox::Ok )
    {
        emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Cleanup cancelled" ) );
        return;
    }

    const sicnu::run_history::RunHistoryPruneResult result =
        sicnu::run_history::applyRunHistoryPrune( plan );
    if ( !result.ok )
    {
        emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Cleanup failed (rolled back): %1" )
                                 .arg( QString::fromStdString( result.error ) ) );
        return;
    }
    emit actionFeedback( sicnu::app::RunHistoryDialog::tr( "Deleted %1 run(s)" )
                             .arg( static_cast<qulonglong>( result.deleted ) ) );
    refresh();
}

void RunHistoryDialog::showEvent( QShowEvent *event )
{
    QWidget::showEvent( event );
    refresh();
    // The aggregate view is a snapshot, not a poll target (DECISIONS D-4
    // and the toggle handler): polling resumes for the single-store view.
    if ( !m_allProjectsCheck->isChecked() )
        m_refreshTimer->start();
}

void RunHistoryDialog::hideEvent( QHideEvent *event )
{
    QWidget::hideEvent( event );
    m_refreshTimer->stop();
}

} // namespace sicnu::app
