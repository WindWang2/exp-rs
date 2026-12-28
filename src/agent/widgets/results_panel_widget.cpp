// results_panel_widget.cpp — see results_panel_widget.h for the contract.
#include "results_panel_widget.h"

#include "output_preview_widget.h"
#include "results_panel_model.h"

#include "agent/spatial_tools/governance_tools.h"
#include "agent/widgets/download_center_widget.h"
#include "agent/workspace_state.h"
#include "data/data_manager.h"
#include "data/governance/workspace_service.h"
#include "processing/framework/output_export.h"

#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFrame>
#include <QListWidget>
#include <QMimeData>
#include <QSplitter>
#include <QFileDialog>
#include <QInputDialog>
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
    // Phase-2 (WP D): rows drag out (file:// urls for the file manager +
    // the custom records payload for the in-app export drop zone).
    m_tree->setDragEnabled( true );
    m_tree->setDragDropMode( QAbstractItemView::DragOnly );
    auto *splitter = new QSplitter( Qt::Horizontal, this );
    splitter->setObjectName( QStringLiteral( "outputsSplitter" ) );
    splitter->addWidget( m_tree );
    m_preview = new OutputPreviewWidget( splitter );
    splitter->addWidget( m_preview );
    splitter->setStretchFactor( 0, 3 );
    splitter->setStretchFactor( 1, 2 );
    layout->addWidget( splitter, 1 );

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

    // Phase-2 (WP D): export-by-drag. Dropping a FOLDER onto this zone
    // exports the current selection (or every listed output when nothing is
    // selected) into it — the drop IS the explicit user-given path. A drop
    // inside the governed asset tree is refused by the export core and the
    // refusal surfaces right here.
    m_dropZone = new QFrame( this );
    m_dropZone->setObjectName( QStringLiteral( "outputsExportDropZone" ) );
    m_dropZone->setFrameShape( QFrame::StyledPanel );
    m_dropZone->setAcceptDrops( true );
    m_dropZone->installEventFilter( this );
    auto *dropLayout = new QVBoxLayout( m_dropZone );
    dropLayout->setContentsMargins( 6, 4, 6, 4 );
    m_dropZoneLabel = new QLabel(
        tr( "Drop a folder here to export the selection (rows also drag into your file manager)." ),
        m_dropZone );
    m_dropZoneLabel->setObjectName( QStringLiteral( "outputsDropZoneLabel" ) );
    m_dropZoneLabel->setWordWrap( true );
    dropLayout->addWidget( m_dropZoneLabel );
    layout->addWidget( m_dropZone );

    // Export progress: one row per artifact, live-status label, cancel.
    m_progressList = new QListWidget( this );
    m_progressList->setObjectName( QStringLiteral( "outputsExportProgress" ) );
    m_progressList->setMaximumHeight(
        m_progressList->fontMetrics().lineSpacing() * 6 + m_progressList->frameWidth() * 2 + 8 );
    m_progressList->setVisible( false );
    layout->addWidget( m_progressList );
    auto *exportStatusRow = new QHBoxLayout();
    m_exportStatusLabel = new QLabel( this );
    m_exportStatusLabel->setObjectName( QStringLiteral( "outputsExportStatus" ) );
    m_exportStatusLabel->setWordWrap( true );
    m_cancelExportBtn = new QPushButton( tr( "Cancel export" ), this );
    m_cancelExportBtn->setObjectName( QStringLiteral( "outputsCancelExportBtn" ) );
    m_cancelExportBtn->setVisible( false );
    exportStatusRow->addWidget( m_exportStatusLabel, 1 );
    exportStatusRow->addWidget( m_cancelExportBtn );
    layout->addLayout( exportStatusRow );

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
    connect( m_cancelExportBtn, &QPushButton::clicked, this, [this]() {
        if ( m_exportCancel )
            m_exportCancel->store( true );
    } );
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
    // Phase-2 (WP D): the preview follows the selection (records COPIED —
    // the async thumbnail must never borrow m_lastRecords storage).
    if ( const sicnu::outputs::OutputRecord *previewed = selectedRecord() )
        m_preview->setRecord( *previewed );
    else
        m_preview->clear();
    // The discard gate needs the lineage fact only for the single selected
    // artifact — one bounded query, never per-row scans.
    // Write through the vector index, never a const_cast pointer into
    // m_lastRecords storage (#2312 AG-03-P3-9): QVector is copy-on-write and
    // mutating through a borrowed pointer bypasses detach.
    if ( const sicnu::outputs::OutputRecord *record = selectedRecord() )
    {
        const auto &services = AgentServices::instance();
        if ( services.workspaceService() && services.workspaceService()->isStoreOpen() )
        {
            QVector<sicnu::outputs::OutputRecord> one{ *record };
            sicnu::agent::spatial_tools::applyLineageReferences( one, services.workspaceService() );
            const std::string assetId = record->assetId;
            for ( qsizetype i = 0; i < m_lastRecords.size(); ++i )
                if ( m_lastRecords[i].assetId == assetId )
                {
                    m_lastRecords[i] = one.first();
                    break;
                }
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

    // Phase-4 (WP B): the delivery format, gated by the LINKED GDAL (a
    // driver the build lacks is greyed out here — GOAL autonomy default 2;
    // the probe itself lives in output_export so the CLI shares the truth).
    QInputDialog formatDialog( this );
    formatDialog.setWindowTitle( tr( "Delivery format" ) );
    formatDialog.setLabelText( tr( "Deliver the artifacts as:" ) );
    QStringList formats;
    QList<sicnu::outputs::ExportFormat> formatValues;
    formats << tr( "Native copy (bit-exact)" );
    formatValues << sicnu::outputs::ExportFormat::Native;
    if ( sicnu::outputs::gdalDriverAvailable( "COG" ) )
    {
        formats << tr( "Cloud Optimized GeoTIFF (COG)" );
        formatValues << sicnu::outputs::ExportFormat::Cog;
    }
    if ( sicnu::outputs::gdalDriverAvailable( "PNG" ) )
    {
        formats << tr( "PNG + world file" );
        formatValues << sicnu::outputs::ExportFormat::Pngw;
    }
    if ( sicnu::outputs::gdalDriverAvailable( "KMLSUPEROVERLAY" ) )
    {
        formats << tr( "KMZ raster overlay (Google Earth)" );
        formatValues << sicnu::outputs::ExportFormat::Kmz;
    }
    formatDialog.setComboBoxItems( formats );
    formatDialog.setComboBoxEditable( false );
    formatDialog.resize( 420, formatDialog.sizeHint().height() );
    if ( formatDialog.exec() != QDialog::Accepted )
        return;
    // Qt6 QInputDialog has no public comboBox() accessor — find it.
    const QComboBox *const combo = formatDialog.findChild<const QComboBox *>();
    const int chosenRow = combo ? combo->currentIndex() : 0;
    const sicnu::outputs::ExportFormat format =
        chosenRow >= 0 && chosenRow < formatValues.size() ? formatValues.at( chosenRow )
                                                          : sicnu::outputs::ExportFormat::Native;

    launchExport( { record }, dest, /*fromDrop=*/false, format );
}

bool ResultsPanelWidget::launchExport( const QVector<sicnu::outputs::OutputRecord> &records,
                                       const QString &dest, bool fromDrop,
                                       sicnu::outputs::ExportFormat format )
{
    if ( m_exportRunning || records.isEmpty() )
        return false;
    m_exportFromDrop = fromDrop;
    // 三期 (WP D): remembered so the finished export can be recorded into
    // the Download Center history with its asset ids (re-run input).
    m_exportRecords = records;
    // Worker thread: the export is Qt-free filesystem work. Cancellation is
    // cooperative via the shared atomic flag; the result lands back here
    // through a queued connection (no GUI access off the GUI thread). The
    // worker captures records BY VALUE (review rule: async paths never
    // capture bare pointers into panel-owned storage).
    m_exportCancel = std::make_shared<std::atomic_bool>( false );
    m_exportRunning = true;
    m_exportBtn->setText( tr( "Cancel export" ) );
    m_cancelExportBtn->setVisible( true );
    setProgressRows( records );

    auto cancel = m_exportCancel;
    auto *watcher = new QFutureWatcher<sicnu::outputs::ExportResult>( this );
    connect( watcher, &QFutureWatcher<sicnu::outputs::ExportResult>::finished, this,
             &ResultsPanelWidget::onExportFinished );
    watcher->setFuture( QtConcurrent::run(
        [records, dest, cancel, format]() {
            sicnu::outputs::ExportOptions options;
            options.shouldStop = [cancel]() { return cancel->load(); };
            options.format = format;
            // 五期 (WP-B, D-4): the "导出并加密" entry is the single export
            // launch seam — its restore-point hook registers every ending
            // (running / ok / partial / failed / cancelled) as a
            // `kind: restore-point` Download Center record. Worker-thread
            // safe: DownloadCenterWidget::appendRestorePointRecord touches
            // only the persisted store, and the panel's one-export gate
            // (m_exportRunning) keeps this the single writer. Asset ids are
            // captured BY VALUE (async rule) so the re-run input rides along.
            QStringList assetIds;
            for ( const sicnu::outputs::OutputRecord &record : records )
                assetIds << QString::fromStdString( record.assetId );
            options.onRestorePoint =
                [dest, assetIds]( const sicnu::outputs::RestorePointEvent &event ) {
                    DownloadCenterWidget::appendRestorePointRecord(
                        QString::fromStdString( event.status ), dest,
                        QString::fromStdString( event.manifestPath ), event.fileCount,
                        event.totalBytes, QString::fromStdString( event.error ), assetIds );
                };
            return sicnu::outputs::exportOutputsToDirectory(
                std::vector<sicnu::outputs::OutputRecord>( records.cbegin(), records.cend() ),
                dest.toStdString(), options );
        } ) );
    return true;
}

bool ResultsPanelWidget::startExportToDirectory( const QVector<sicnu::outputs::OutputRecord> &records,
                                                 const QString &destDir )
{
    return launchExport( records, destDir, /*fromDrop=*/true );
}

void ResultsPanelWidget::setProgressRows( const QVector<sicnu::outputs::OutputRecord> &records )
{
    m_progressList->clear();
    for ( const sicnu::outputs::OutputRecord &record : records )
    {
        auto *item = new QListWidgetItem(
            tr( "%1 — waiting" ).arg( QString::fromStdString( record.displayName ) ),
            m_progressList );
        item->setData( Qt::UserRole, QString::fromStdString( record.assetId ) );
    }
    m_progressList->setVisible( true );
    m_exportStatusLabel->setText( tr( "Exporting %1 artifact(s)…" ).arg( records.size() ) );
}

void ResultsPanelWidget::updateProgressFromResult( const sicnu::outputs::ExportResult &result )
{
    for ( int row = 0; row < m_progressList->count(); ++row )
    {
        QListWidgetItem *item = m_progressList->item( row );
        const QString assetId = item->data( Qt::UserRole ).toString();
        for ( const sicnu::outputs::ExportEntry &entry : result.entries )
        {
            if ( QString::fromStdString( entry.assetId ) != assetId )
                continue;
            QString state;
            if ( entry.ok )
                state = tr( "exported (%1 bytes)" ).arg( entry.bytes );
            else if ( entry.error == "cancelled" )
                state = tr( "cancelled" );
            else
                state = tr( "failed: %1" ).arg( QString::fromStdString( entry.error ) );
            const QString base = item->text().section( QStringLiteral( " — " ), 0, 0 );
            item->setText( base + QStringLiteral( " — " ) + state );
            break;
        }
    }
    switch ( result.status )
    {
        case sicnu::outputs::ExportStatus::Success:
            m_exportStatusLabel->setText( tr( "Export finished: %1 copied." ).arg( result.copied ) );
            break;
        case sicnu::outputs::ExportStatus::Partial:
            m_exportStatusLabel->setText( tr( "Export partial: %1 copied, %2 missing." )
                                              .arg( result.copied )
                                              .arg( result.missing ) );
            break;
        default:
            m_exportStatusLabel->setText( tr( "Export failed: %1" )
                                              .arg( QString::fromStdString( result.error ) ) );
            break;
    }
}

bool ResultsPanelWidget::eventFilter( QObject *watched, QEvent *event )
{
    if ( m_dropZone && watched == m_dropZone )
    {
        if ( event->type() == QEvent::DragEnter )
        {
            auto *dragEvent = static_cast<QDragEnterEvent *>( event );
            const QMimeData *mime = dragEvent->mimeData();
            if ( mime && mime->hasUrls() && mime->urls().size() == 1 && mime->urls().first().isLocalFile() )
            {
                dragEvent->acceptProposedAction();
                return true;
            }
            if ( mime && mime->hasFormat( QString::fromLatin1( kOutputRecordsMimeType ) ) )
            {
                // Dragging outputs ONTO the zone has no destination folder —
                // guide instead of guessing one.
                m_dropZoneLabel->setText( tr( "Drag output rows OUT to your file manager; drop a FOLDER here to export into it." ) );
                dragEvent->ignore();
                return true;
            }
            return false;
        }
        if ( event->type() == QEvent::DragLeave )
        {
            m_dropZoneLabel->setText(
                tr( "Drop a folder here to export the selection (rows also drag into your file manager)." ) );
            return false;
        }
        if ( event->type() == QEvent::Drop )
        {
            auto *dropEvent = static_cast<QDropEvent *>( event );
            const QMimeData *mime = dropEvent->mimeData();
            m_dropZoneLabel->setText(
                tr( "Drop a folder here to export the selection (rows also drag into your file manager)." ) );
            if ( !mime || !mime->hasUrls() || mime->urls().size() != 1 || !mime->urls().first().isLocalFile() )
                return false;
            const QString target = mime->urls().first().toLocalFile();
            if ( !QFileInfo( target ).isDir() )
            {
                m_exportStatusLabel->setText( tr( "Drop target is not a folder: %1" ).arg( target ) );
                dropEvent->ignore();
                return true;
            }
            // The export publishes atomically via a staging-directory RENAME,
            // which requires the destination NOT to exist — a dropped folder
            // therefore receives a fresh child directory named after the
            // drop time. The child inherits the folder's containment, so a
            // drop inside the governed tree still refuses in the core.
            const QString exportDir =
                target + QStringLiteral( "/outputs-export-" ) +
                QDateTime::currentDateTime().toString( QStringLiteral( "yyyyMMdd-HHmmss" ) );
            QVector<sicnu::outputs::OutputRecord> records;
            if ( const sicnu::outputs::OutputRecord *record = selectedRecord() )
                records.push_back( *record );
            else
                records = m_lastRecords;
            if ( records.isEmpty() )
            {
                m_exportStatusLabel->setText( tr( "No outputs to export." ) );
                dropEvent->ignore();
                return true;
            }
            if ( !launchExport( records, exportDir, /*fromDrop=*/true ) )
            {
                m_exportStatusLabel->setText( tr( "An export is already running." ) );
                dropEvent->ignore();
                return true;
            }
            dropEvent->acceptProposedAction();
            return true;
        }
    }
    return QWidget::eventFilter( watched, event );
}

QWidget *ResultsPanelWidget::exportDropZoneForTest() const
{
    return m_dropZone;
}

QWidget *ResultsPanelWidget::exportProgressListForTest() const
{
    return m_progressList;
}

OutputPreviewWidget *ResultsPanelWidget::previewWidgetForTest() const
{
    return m_preview;
}

void ResultsPanelWidget::onExportFinished()
{
    auto *watcher = dynamic_cast<QFutureWatcher<sicnu::outputs::ExportResult> *>( sender() );
    if ( !watcher )
        return;
    watcher->deleteLater();
    m_exportRunning = false;
    m_exportBtn->setText( tr( "Export / download…" ) );
    if ( m_cancelExportBtn )
        m_cancelExportBtn->setVisible( false );
    const sicnu::outputs::ExportResult result = watcher->result();
    updateProgressFromResult( result );
    if ( result.status == sicnu::outputs::ExportStatus::InvalidDestination ||
         result.status == sicnu::outputs::ExportStatus::IoError ||
         result.status == sicnu::outputs::ExportStatus::TooLarge )
    {
        // TooLarge included: nothing was written (budget pre-check), so there
        // is no destination to announce — never shape this as a success.
        // Drop-initiated runs report inline only (m_exportFromDrop).
        if ( !m_exportFromDrop )
            QMessageBox::warning( this, tr( "Export" ), QString::fromStdString( result.error ) );
        return;
    }
    const QString dest =
        QFileInfo( QString::fromStdString( result.manifestPath ) ).absolutePath();
    emit exportFinished( dest, result.status == sicnu::outputs::ExportStatus::Partial,
                         QString::fromStdString( result.error ) );
    // 三期 (WP D): the Download Center records the completed export (time /
    // dest / files / size / status + the selection for re-run).
    {
        QStringList assetIds;
        for ( const sicnu::outputs::OutputRecord &record : m_exportRecords )
            assetIds << QString::fromStdString( record.assetId );
        emit exportRecorded( dest, QString::fromStdString( result.manifestPath ),
                             result.copied, result.totalBytes,
                             result.status == sicnu::outputs::ExportStatus::Partial, assetIds );
    }
    if ( result.status == sicnu::outputs::ExportStatus::Partial )
    {
        const bool cancelled = std::any_of(
            result.entries.cbegin(), result.entries.cend(),
            []( const sicnu::outputs::ExportEntry &entry ) { return entry.error == "cancelled"; } );
        if ( !m_exportFromDrop )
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

// 四期 (WP D): lineage click-through lands on a record row — run group rows
// themselves carry no record (selectedRecord returns nullptr for them), so
// focusExecution targets the run's first output row. Scrolling + selection
// go through the same tree the user drives; onSelectionChanged then runs the
// normal preview / action-state path.
bool ResultsPanelWidget::selectRowFor( int role, const QString &value )
{
    if ( !m_tree || !m_model || value.isEmpty() )
        return false;
    QItemSelectionModel *selection = m_tree->selectionModel();
    if ( !selection )
        return false;
    for ( int groupRow = 0; groupRow < m_model->rowCount(); ++groupRow )
    {
        const QModelIndex group = m_model->index( groupRow, 0 );
        for ( int childRow = 0; childRow < m_model->rowCount( group ); ++childRow )
        {
            const QModelIndex output = m_model->index( childRow, 0, group );
            if ( output.data( role ).toString() == value )
            {
                m_tree->scrollTo( output, QAbstractItemView::PositionAtCenter );
                selection->select( output,
                                   QItemSelectionModel::ClearAndSelect
                                       | QItemSelectionModel::Rows );
                m_tree->setCurrentIndex( output );
                return true;
            }
        }
    }
    return false;
}

bool ResultsPanelWidget::focusAsset( const QString &assetId )
{
    return selectRowFor( ResultsPanelModel::AssetIdRole, assetId );
}

bool ResultsPanelWidget::focusExecution( const QString &executionId )
{
    return selectRowFor( ResultsPanelModel::ExecutionIdRole, executionId );
}

} // namespace sicnu::agent
