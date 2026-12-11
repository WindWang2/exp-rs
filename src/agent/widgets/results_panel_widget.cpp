// results_panel_widget.cpp — see results_panel_widget.h for the contract.
#include "results_panel_widget.h"

#include "results_panel_model.h"

#include "agent/spatial_tools/governance_tools.h"
#include "agent/workspace_state.h"
#include "data/data_manager.h"
#include "data/governance/workspace_service.h"
#include "processing/framework/output_export.h"

#include <QClipboard>
#include <QComboBox>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QTreeView>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

#include <QtConcurrent/QtConcurrentRun>

namespace sicnu::agent
{

ResultsPanelWidget::ResultsPanelWidget( QWidget *parent )
    : QWidget( parent )
{
    setObjectName( QStringLiteral( "OutputsTab" ) );
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 4, 4, 4, 4 );
    layout->setSpacing( 4 );

    // Toolbar: filter + state + refresh (event-driven refresh support).
    auto *toolbar = new QHBoxLayout();
    toolbar->setSpacing( 4 );
    m_filterEdit = new QLineEdit( this );
    m_filterEdit->setObjectName( QStringLiteral( "outputsFilterEdit" ) );
    m_filterEdit->setPlaceholderText( tr( "Filter by name, path or execution…" ) );
    m_filterEdit->setClearButtonEnabled( true );
    m_stateCombo = new QComboBox( this );
    m_stateCombo->setObjectName( QStringLiteral( "outputsStateCombo" ) );
    m_stateCombo->addItem( tr( "All states" ), QString() );
    m_stateCombo->addItem( QStringLiteral( "temp" ), QStringLiteral( "temp" ) );
    m_stateCombo->addItem( QStringLiteral( "committed" ), QStringLiteral( "committed" ) );
    m_stateCombo->addItem( QStringLiteral( "archived" ), QStringLiteral( "archived" ) );
    m_stateCombo->addItem( QStringLiteral( "orphaned" ), QStringLiteral( "orphaned" ) );
    m_refreshBtn = new QPushButton( tr( "Refresh" ), this );
    m_refreshBtn->setObjectName( QStringLiteral( "outputsRefreshBtn" ) );
    toolbar->addWidget( m_filterEdit, 1 );
    toolbar->addWidget( m_stateCombo );
    toolbar->addWidget( m_refreshBtn );
    layout->addLayout( toolbar );

    m_tree = new QTreeView( this );
    m_tree->setObjectName( QStringLiteral( "outputsTree" ) );
    m_model = new ResultsPanelModel( this );
    m_tree->setModel( m_model );
    m_tree->setHeaderHidden( false );
    m_tree->expandAll();
    m_tree->header()->setSectionResizeMode( 0, QHeaderView::Stretch );
    for ( int column = 1; column < ResultsPanelModel::ColumnCount; ++column )
        m_tree->header()->setSectionResizeMode( column, QHeaderView::ResizeToContents );
    m_tree->setSelectionMode( QAbstractItemView::SingleSelection );
    layout->addWidget( m_tree, 1 );

    // Action row: the five actions.
    auto *actions = new QHBoxLayout();
    actions->setSpacing( 4 );
    m_showOnMapBtn = new QPushButton( tr( "Show on map" ), this );
    m_showOnMapBtn->setObjectName( QStringLiteral( "outputsShowOnMapBtn" ) );
    m_openFolderBtn = new QPushButton( tr( "Open folder" ), this );
    m_openFolderBtn->setObjectName( QStringLiteral( "outputsOpenFolderBtn" ) );
    m_exportBtn = new QPushButton( tr( "Export / download…" ), this );
    m_exportBtn->setObjectName( QStringLiteral( "outputsExportBtn" ) );
    m_copyPathBtn = new QPushButton( tr( "Copy path" ), this );
    m_copyPathBtn->setObjectName( QStringLiteral( "outputsCopyPathBtn" ) );
    m_discardBtn = new QPushButton( tr( "Discard" ), this );
    m_discardBtn->setObjectName( QStringLiteral( "outputsDiscardBtn" ) );
    actions->addWidget( m_showOnMapBtn );
    actions->addWidget( m_openFolderBtn );
    actions->addWidget( m_exportBtn );
    actions->addWidget( m_copyPathBtn );
    actions->addWidget( m_discardBtn );
    actions->addStretch();
    layout->addLayout( actions );

    m_summaryLabel = new QLabel( this );
    m_summaryLabel->setObjectName( QStringLiteral( "outputsSummaryLabel" ) );
    layout->addWidget( m_summaryLabel );

    connect( m_filterEdit, &QLineEdit::textChanged, this, [this]( const QString &text ) {
        m_model->applyFilter( text, m_stateCombo->currentData().toString() );
    } );
    connect( m_stateCombo, &QComboBox::currentIndexChanged, this, [this] {
        m_model->applyFilter( m_filterEdit->text(), m_stateCombo->currentData().toString() );
    } );
    connect( m_refreshBtn, &QPushButton::clicked, this, &ResultsPanelWidget::refresh );
    connect( m_tree->selectionModel(), &QItemSelectionModel::selectionChanged,
             this, &ResultsPanelWidget::onSelectionChanged );
    connect( m_showOnMapBtn, &QPushButton::clicked, this, &ResultsPanelWidget::onShowOnMap );
    connect( m_openFolderBtn, &QPushButton::clicked, this, &ResultsPanelWidget::onOpenFolder );
    connect( m_exportBtn, &QPushButton::clicked, this, &ResultsPanelWidget::onExport );
    connect( m_copyPathBtn, &QPushButton::clicked, this, &ResultsPanelWidget::onCopyPath );
    connect( m_discardBtn, &QPushButton::clicked, this, &ResultsPanelWidget::onDiscard );
    updateActionStates();
}

QVector<sicnu::outputs::OutputRecord> ResultsPanelWidget::collectRecords() const
{
    const auto &services = AgentServices::instance();
    return sicnu::agent::spatial_tools::collectOutputRecords( services.dataManager(),
                                                              services.workspaceService() );
}

void ResultsPanelWidget::refresh()
{
    m_lastRecords = collectRecords();
    m_model->setRecords( m_lastRecords );
    m_tree->expandAll();
    m_summaryLabel->setText( tr( "%1 outputs in %2 runs" )
                                 .arg( m_lastRecords.size() )
                                 .arg( m_model->rowCount() ) );
    updateActionStates();
}

void ResultsPanelWidget::scheduleRefresh()
{
    // Event-driven refresh coalescing (GOAL: event-driven, never polled).
    // Each committed asset can fire assetAdded AND assetChanged; each event
    // here collapses into one bounded collection pass 250 ms after the last
    // event instead of one full rescan per signal on the GUI thread.
    if ( !m_refreshDebounce )
    {
        m_refreshDebounce = new QTimer( this );
        m_refreshDebounce->setSingleShot( true );
        m_refreshDebounce->setInterval( 250 );
        connect( m_refreshDebounce, &QTimer::timeout, this, &ResultsPanelWidget::refresh );
    }
    m_refreshDebounce->start();
}

void ResultsPanelWidget::setRecordsForTest( QVector<sicnu::outputs::OutputRecord> records )
{
    m_lastRecords = std::move( records );
    m_model->setRecords( m_lastRecords );
    m_tree->expandAll();
    m_summaryLabel->setText( tr( "%1 outputs in %2 runs" )
                                 .arg( m_lastRecords.size() )
                                 .arg( m_model->rowCount() ) );
    updateActionStates();
}

const sicnu::outputs::OutputRecord *ResultsPanelWidget::selectedRecord() const
{
    const QModelIndex current = m_tree ? m_tree->currentIndex() : QModelIndex();
    if ( !current.isValid() || current.parent().isValid() == false )
        return nullptr;
    const QModelIndex column0 = current.siblingAtColumn( 0 );
    const QString assetId = m_model->data( column0, ResultsPanelModel::AssetIdRole ).toString();
    for ( const sicnu::outputs::OutputRecord &record : m_lastRecords )
        if ( record.assetId == assetId.toStdString() )
            return &record;
    return nullptr;
}

bool ResultsPanelWidget::selectionIsLineageReferenced() const
{
    const sicnu::outputs::OutputRecord *record = selectedRecord();
    return record && record->lineageReferenced;
}

void ResultsPanelWidget::onSelectionChanged()
{
    // The discard gate needs the lineage fact only for the single selected
    // artifact — one bounded query, never per-row scans.
    if ( sicnu::outputs::OutputRecord *record =
             const_cast<sicnu::outputs::OutputRecord *>( selectedRecord() ) )
    {
        const auto &services = AgentServices::instance();
        if ( services.workspaceService() && services.workspaceService()->isStoreOpen() )
        {
            QVector<sicnu::outputs::OutputRecord> one{ *record };
            sicnu::agent::spatial_tools::applyLineageReferences( one, services.workspaceService() );
            *record = one.first();
        }
    }
    updateActionStates();
}

void ResultsPanelWidget::updateActionStates()
{
    const sicnu::outputs::OutputRecord *record = selectedRecord();
    const bool hasRecord = record != nullptr;
    m_showOnMapBtn->setEnabled( hasRecord );
    m_openFolderBtn->setEnabled( hasRecord );
    m_exportBtn->setEnabled( hasRecord );
    m_copyPathBtn->setEnabled( hasRecord );
    // GOAL 05: the discard action is DISABLED for lineage-referenced
    // artifacts (not merely refused after the fact).
    m_discardBtn->setEnabled( hasRecord && !selectionIsLineageReferenced() );
}

void ResultsPanelWidget::onShowOnMap()
{
    if ( const sicnu::outputs::OutputRecord *record = selectedRecord() )
        emit showOnMapRequested( QString::fromStdString( record->assetId ) );
}

void ResultsPanelWidget::onOpenFolder()
{
    if ( const sicnu::outputs::OutputRecord *record = selectedRecord() )
    {
        const QString path = QString::fromStdString( record->path );
        const QString dir = QFileInfo( path ).absolutePath();
        if ( !QDesktopServices::openUrl( QUrl::fromLocalFile( dir ) ) )
            QMessageBox::warning( this, tr( "Open folder" ),
                                  tr( "Could not open %1" ).arg( dir ) );
    }
}

void ResultsPanelWidget::onExport()
{
    // A running export's button acts as Cancel (cooperative — checked
    // between files by output_export).
    if ( m_exportRunning )
    {
        if ( m_exportCancel )
            m_exportCancel->store( true );
        return;
    }

    const sicnu::outputs::OutputRecord *selected = selectedRecord();
    if ( !selected )
        return;
    // R2-01: the modal dialogs below pump nested event loops, and a dock
    // refresh() (assetAdded/assetChanged → 250 ms debounce) can reallocate
    // m_lastRecords underneath this call. Hold the record BY VALUE across the
    // dialog; only the copy is touched afterwards.
    const sicnu::outputs::OutputRecord record = *selected;
    // The destination must be explicitly user-given and outside the
    // governed tree; the export itself enforces the overlap rule.
    const QString defaultDir =
        QSettings().value( QStringLiteral( "preferences/outputs/defaultDownloadDir" ) ).toString();
    const QString dest = QFileDialog::getExistingDirectory(
        this, tr( "Choose export destination" ), defaultDir );
    if ( dest.isEmpty() )
        return;

    // Worker thread: the export is Qt-free filesystem work. Cancellation is
    // cooperative via the shared atomic flag; the result lands back here
    // through a queued connection (no GUI access off the GUI thread).
    m_exportCancel = std::make_shared<std::atomic_bool>( false );
    m_exportRunning = true;
    m_exportBtn->setText( tr( "Cancel export" ) );

    QVector<sicnu::outputs::OutputRecord> exportSelection{ record };
    auto cancel = m_exportCancel;
    auto *watcher = new QFutureWatcher<sicnu::outputs::ExportResult>( this );
    connect( watcher, &QFutureWatcher<sicnu::outputs::ExportResult>::finished, this,
             &ResultsPanelWidget::onExportFinished );
    watcher->setFuture( QtConcurrent::run(
        [exportSelection, dest, cancel]() {
            sicnu::outputs::ExportOptions options;
            options.shouldStop = [cancel]() { return cancel->load(); };
            return sicnu::outputs::exportOutputsToDirectory( std::vector<sicnu::outputs::OutputRecord>( exportSelection.cbegin(), exportSelection.cend() ),
                                                             dest.toStdString(), options );
        } ) );
}

void ResultsPanelWidget::onExportFinished()
{
    auto *watcher = dynamic_cast<QFutureWatcher<sicnu::outputs::ExportResult> *>( sender() );
    if ( !watcher )
        return;
    watcher->deleteLater();
    m_exportRunning = false;
    m_exportBtn->setText( tr( "Export / download…" ) );
    const sicnu::outputs::ExportResult result = watcher->result();
    if ( result.status == sicnu::outputs::ExportStatus::InvalidDestination ||
         result.status == sicnu::outputs::ExportStatus::IoError ||
         result.status == sicnu::outputs::ExportStatus::TooLarge )
    {
        // TooLarge included: nothing was written (budget pre-check), so there
        // is no destination to announce — never shape this as a success.
        QMessageBox::warning( this, tr( "Export" ), QString::fromStdString( result.error ) );
        return;
    }
    const QString dest =
        QFileInfo( QString::fromStdString( result.manifestPath ) ).absolutePath();
    emit exportFinished( dest, result.status == sicnu::outputs::ExportStatus::Partial,
                         QString::fromStdString( result.error ) );
    if ( result.status == sicnu::outputs::ExportStatus::Partial )
    {
        const bool cancelled = std::any_of(
            result.entries.cbegin(), result.entries.cend(),
            []( const sicnu::outputs::ExportEntry &entry ) { return entry.error == "cancelled"; } );
        QMessageBox::information(
            this, tr( "Export" ),
            cancelled ? tr( "Export cancelled — already copied files are in the destination; see manifest.json." )
                      : tr( "Export finished with missing entries; see manifest.json." ) );
    }
}

void ResultsPanelWidget::onCopyPath()
{
    if ( const sicnu::outputs::OutputRecord *record = selectedRecord() )
        QGuiApplication::clipboard()->setText( QString::fromStdString( record->path ) );
}

void ResultsPanelWidget::onDiscard()
{
    const sicnu::outputs::OutputRecord *selected = selectedRecord();
    if ( !selected )
        return;
    // R2-01: the confirmation dialog below pumps a nested event loop in which
    // a dock refresh() may reallocate m_lastRecords. Copy the record up front;
    // nothing dereferences selectedRecord() storage after this point.
    const sicnu::outputs::OutputRecord record = *selected;
    auto &services = AgentServices::instance();
    sicnu::data::DataManager *manager = services.dataManager();
    if ( !manager )
        return;
    // Belt and braces: the button is disabled for referenced artifacts, but
    // the lineage fact can change under the selection — refuse closed.
    QVector<sicnu::outputs::OutputRecord> one{ record };
    if ( services.workspaceService() && services.workspaceService()->isStoreOpen() )
        sicnu::agent::spatial_tools::applyLineageReferences( one, services.workspaceService() );
    if ( one.first().lineageReferenced )
    {
        QMessageBox::warning( this, tr( "Discard" ),
                              tr( "This artifact is referenced by downstream lineage and cannot be discarded." ) );
        return;
    }
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, tr( "Discard output" ),
        tr( "Discard %1 and delete its file? This cannot be undone." )
            .arg( QString::fromStdString( record.displayName ) ),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
    if ( answer != QMessageBox::Yes )
        return;
    const auto assetId =
        sicnu::data::AssetId::fromString( QString::fromStdString( record.assetId ) );
    if ( !assetId )
        return;
    const sicnu::data::ReapResult result = manager->reap( sicnu::data::ReapRequest{ *assetId } );
    if ( !result.unloaded )
    {
        QMessageBox::warning( this, tr( "Discard" ),
                              tr( "Discard failed; see diagnostics for details." ) );
    }
    else if ( !result.sourceDeleted )
    {
        // The catalog entry is gone but the file survived (deletion failure
        // or non-deletable persistence) — never let "discarded" overstate.
        QString detail =
            tr( "The catalog entry was removed, but the source file remains on disk." );
        for ( const sicnu::data::Diagnostic &diagnostic : result.diagnostics )
            if ( diagnostic.severity != sicnu::data::DiagnosticSeverity::Info )
                detail += QStringLiteral( "\n" ) + diagnostic.message;
        QMessageBox::warning( this, tr( "Discard" ), detail );
    }
    refresh();
}

} // namespace sicnu::agent
