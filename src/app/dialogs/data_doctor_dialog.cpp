/***************************************************************************
  app/dialogs/data_doctor_dialog.cpp — Data Doctor desktop panel (track 02 WP A).
  Contract in the header.
 ***************************************************************************/

#include "app/dialogs/data_doctor_dialog.h"

#include "app/notification_store.h"  // GOAL 02 WP A
#include "agent/spatial_tools/governance_tools.h"  // GOAL 05 五期 WP D
#include "agent/workspace_state.h"  // AgentServices (五期 WP D)
#include "data/governance/workspace_service.h"  // 五期 WP D: WorkspaceService::storePath() 完整定义
#include "design_tokens.h"
#include "app/shell/gui_job_adapter.h"
#include "app/widgets/rs_scan_pool.h"
#include "app/workbench/marshal_ui.h"
#include "geospatial/doctor/data_doctor_audit.h"
#include "geospatial/doctor/data_doctor_batch.h"
#include "geospatial/doctor/data_doctor_report_render.h"
#include "operators/framework/rs_operator_registry.h"
#include "processing/framework/output_retention.h"  // GOAL 05 五期 WP D

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QSaveFile>
#include <QFileDialog>
#include <QDir>
#include <QMessageBox>
#include <QPointer>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTableWidget>
#include <QVBoxLayout>

#include <json/json.h>

#include <algorithm>
#include <string>

using sicnu::app::ui_callback::marshalTo;
using sicnu::geo::DoctorBatchItem;
using sicnu::geo::DoctorBatchOptions;

namespace sicnu::app
{
namespace
{
// Column slots for the findings table.
constexpr int kColPath = 0;
constexpr int kColCheck = 1;
constexpr int kColSeverity = 2;
constexpr int kColMessage = 3;

QColor severityColor( const QString &severity, const QWidget *widget )
{
  const bool dark = SicnuUi::Tokens::themeIsDark( widget );
  if ( severity == QLatin1String( "error" ) )
    return SicnuUi::Tokens::statusError( dark );
  if ( severity == QLatin1String( "warning" ) )
    return SicnuUi::Tokens::statusWarn( dark );
  return SicnuUi::Tokens::statusOk( dark );
}

/// The repair mapping is honest by construction: only an operator id the
/// remediation advice itself names, and only when THIS build registered it.
/// Anything else stays advice-only (the doctor never auto-fixes).
QString repairOperatorForAdvice( const QString &advice )
{
  static const QRegularExpression pattern(
    QStringLiteral( "\\b[a-z]+:[a-z][a-z0-9_]*\\b" ) );
  auto it = pattern.globalMatch( advice );
  auto &registry = sicnu::operators::RSOperatorRegistry::instance();
  while ( it.hasNext() )
  {
    const QString candidate = it.next().captured( 0 );
    if ( registry.hasOperator( candidate.toStdString() ) )
      return candidate;
  }
  return QString();
}

sicnu::jobs::JobRequest repairRequest( const QString &operatorId, const QString &path )
{
  sicnu::jobs::JobRequest req;
  req.algorithmId = operatorId.toStdString();
  Json::Value params( Json::objectValue );
  params["input"] = path.toStdString();
  req.params = params;
  req.title = "Data Doctor repair";
  req.source = "dialog";
  return req;
}

// ── GOAL 05 五期 (WP D): the recoverable-temp-products hint ────────────────

/// GUI-thread handoff only: the pool task computes the hint off-thread and
/// the marshalTo lambda stores it here right before deliverResult() folds it
/// into the summary. Never touched from any other thread.
struct RecoverableTempHint
{
  QString line;
  /// True when the evaluation finished WITHIN the 5 s budget and wants its
  /// timestamp stamped into the sidecar. The stamp is performed by
  /// deliverResult ON THE GUI THREAD only when this summary actually lands
  /// (a superseded generation or a timed-out evaluation persists nothing —
  /// adversarial review 2-6).
  bool saveState = false;
  std::string statePath;
  long long lastEvaluatedAtMs = 0;
};
RecoverableTempHint g_pendingRetentionHint;

/// The "可回收的临时产物" hint line (五期 WP D): pure dry-run evaluation over
/// the governed output records (default rule 7 days / quota off — the
/// evaluator NEVER deletes), plus the new-since-last-evaluation delta.
/// Budget ≤ 5 s (GOAL default 2): an evaluation over budget reports the
/// timeout and persists NOTHING (the stamping is deliverResult's job, on the
/// landed summary only). Runs on the examination pool thread; only
/// AgentServices singletons are touched there (the same objects the MCP
/// tools read from job threads).
RecoverableTempHint computeRecoverableTempHint()
{
  QElapsedTimer timer;
  timer.start();
  RecoverableTempHint hint;
  try
  {
    auto &services = sicnu::agent::AgentServices::instance();
    if ( !services.dataManager() )
    {
      hint.line = DataDoctorDialog::tr( "Recoverable temp products: 0 item(s) / 0 MiB" ); // no governed store tracked in this process
      return hint;
    }
    const QVector<sicnu::outputs::OutputRecord> collected =
        sicnu::agent::spatial_tools::collectOutputRecords( services.dataManager(),
                                                           services.workspaceService() );
    const std::vector<sicnu::outputs::OutputRecord> records( collected.cbegin(),
                                                             collected.cend() );
    sicnu::outputs::RetentionRule rule; // defaults: 7 days, quota off
    const sicnu::outputs::RetentionPlan plan = sicnu::outputs::evaluateRetention(
        records, rule, QDateTime::currentMSecsSinceEpoch(), /*dryRun=*/true );
    const sicnu::outputs::RetentionTempStats stats = sicnu::outputs::retentionTempStats( plan );
    hint.line = DataDoctorDialog::tr( "Recoverable temp products: %1 item(s) / %2 MiB" )
                    .arg( stats.recoverableCount )
                    .arg( ( stats.recoverableBytes + ( 1024 * 1024 ) - 1 ) / ( 1024 * 1024 ) );
    const std::string storePath =
        services.workspaceService() ? services.workspaceService()->storePath().toStdString()
                                    : std::string();
    if ( !storePath.empty() )
    {
      hint.statePath = storePath + ".retention-eval-state.json";
      sicnu::outputs::RetentionEvalState state;
      if ( sicnu::outputs::loadRetentionEvalState( hint.statePath, state ) )
      {
        const sicnu::outputs::RetentionEvalDelta delta =
            sicnu::outputs::retentionEvalDelta( records, state );
        if ( delta.newTempCount > 0 )
          hint.line += DataDoctorDialog::tr( " — %1 new since the last evaluation" ).arg( delta.newTempCount );
        hint.saveState = true; // stamping itself happens on the landed summary
        hint.lastEvaluatedAtMs = QDateTime::currentMSecsSinceEpoch();
      }
    }
  }
  catch ( ... )
  {
    hint = RecoverableTempHint{};
    hint.line = DataDoctorDialog::tr( "Recoverable temp products: evaluation failed" );
    return hint;
  }
  if ( timer.elapsed() > 5000 )
  {
    // Over budget: report honestly and persist NOTHING.
    return RecoverableTempHint{ DataDoctorDialog::tr( "Recoverable temp products: evaluation timed out" ),
                                false, std::string(), 0 };
  }
  return hint;
}
} // namespace

// Out-of-line: members hold forward-declared DoctorBatchItem / GuiJobHandle.
DataDoctorDialog::~DataDoctorDialog() = default;

DataDoctorDialog::DataDoctorDialog( QWidget *parent )
  : QWidget( parent )
  , m_jobHandle( std::make_unique<GuiJobHandle>( this ) )
{
  auto *layout = new QVBoxLayout( this );
  layout->setContentsMargins( SicnuUi::Tokens::spacing( 2 ), SicnuUi::Tokens::spacing( 2 ),
                              SicnuUi::Tokens::spacing( 2 ), SicnuUi::Tokens::spacing( 2 ) );
  layout->setSpacing( SicnuUi::Tokens::spacing( 2 ) );

  // ── input surface ────────────────────────────────────────────────────────
  m_pathList = new QListWidget( this );
  m_pathList->setObjectName( QStringLiteral( "dataDoctorPathList" ) );
  m_pathList->setSelectionMode( QAbstractItemView::ExtendedSelection );
  layout->addWidget( new QLabel( tr( "Datasets to examine" ), this ), 0 );
  layout->addWidget( m_pathList, 2 );

  auto *inputButtons = new QHBoxLayout();
  auto *addFilesButton = new QPushButton( tr( "Add Files…" ), this );
  addFilesButton->setObjectName( QStringLiteral( "dataDoctorAddFiles" ) );
  connect( addFilesButton, &QPushButton::clicked, this, [this] {
    const QStringList files = QFileDialog::getOpenFileNames(
      this, tr( "Select datasets" ) );
    for ( const QString &file : files )
      addPath( file );
  } );
  auto *addPathButton = new QPushButton( tr( "Add Path…" ), this );
  addPathButton->setObjectName( QStringLiteral( "dataDoctorAddPath" ) );
  connect( addPathButton, &QPushButton::clicked, this, [this] {
    const QString path = QInputDialog::getText(
      this, tr( "Add Path…" ), tr( "Dataset path or URL" ) );
    if ( !path.trimmed().isEmpty() )
      addPath( path.trimmed() );
  } );
  auto *removeSelectedButton = new QPushButton( tr( "Remove Selected" ), this );
  connect( removeSelectedButton, &QPushButton::clicked, this, [this] {
    const QList<QListWidgetItem *> selected = m_pathList->selectedItems();
    for ( QListWidgetItem *item : selected )
      delete item;
    updateButtons();
  } );
  inputButtons->addWidget( addFilesButton );
  inputButtons->addWidget( addPathButton );
  inputButtons->addWidget( removeSelectedButton );
  inputButtons->addStretch( 1 );
  layout->addLayout( inputButtons, 0 );

  // ── findings table ───────────────────────────────────────────────────────
  m_findingsTable = new QTableWidget( 0, 4, this );
  m_findingsTable->setObjectName( QStringLiteral( "dataDoctorFindingsTable" ) );
  m_findingsTable->setHorizontalHeaderLabels( { tr( "Dataset" ), tr( "Check" ),
                                                tr( "Severity" ), tr( "Message" ) } );
  m_findingsTable->horizontalHeader()->setSectionResizeMode( kColMessage, QHeaderView::Stretch );
  m_findingsTable->horizontalHeader()->setSectionResizeMode( kColPath, QHeaderView::ResizeToContents );
  m_findingsTable->horizontalHeader()->setSectionResizeMode( kColCheck, QHeaderView::ResizeToContents );
  m_findingsTable->horizontalHeader()->setSectionResizeMode( kColSeverity, QHeaderView::ResizeToContents );
  m_findingsTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
  m_findingsTable->setSelectionBehavior( QAbstractItemView::SelectRows );
  m_findingsTable->verticalHeader()->setVisible( false );
  m_findingsTable->setAccessibleName( tr( "Doctor findings" ) );
  layout->addWidget( m_findingsTable, 4 );
  connect( m_findingsTable, &QTableWidget::currentCellChanged, this,
           [this]( int row, int, int, int ) { selectFindingRow( row ); } );

  // ── remediation pane ─────────────────────────────────────────────────────
  m_remediationLabel = new QLabel( this );
  m_remediationLabel->setWordWrap( true );
  m_remediationLabel->setAccessibleName( tr( "Remediation advice" ) );
  layout->addWidget( m_remediationLabel, 0 );

  auto *actionRow = new QHBoxLayout();
  m_runButton = new QPushButton( tr( "Examine" ), this );
  m_runButton->setObjectName( QStringLiteral( "dataDoctorRun" ) );
  connect( m_runButton, &QPushButton::clicked, this, &DataDoctorDialog::startExamination );
  m_cancelButton = new QPushButton( tr( "Cancel Examination" ), this );
  m_cancelButton->setObjectName( QStringLiteral( "dataDoctorCancel" ) );
  connect( m_cancelButton, &QPushButton::clicked, this, &DataDoctorDialog::cancelExamination );
  m_repairButton = new QPushButton( tr( "Repair via Task Center" ), this );
  m_repairButton->setObjectName( QStringLiteral( "dataDoctorRepair" ) );
  connect( m_repairButton, &QPushButton::clicked, this, &DataDoctorDialog::submitSelectedRepair );
  // Phase-2 WP A: report export (sicnu.doctor-report/1 JSON + escaped HTML).
  m_exportJsonButton = new QPushButton( tr( "Export Report (JSON)…" ), this );
  m_exportJsonButton->setObjectName( QStringLiteral( "dataDoctorExportJson" ) );
  m_exportHtmlButton = new QPushButton( tr( "Export Report (HTML)…" ), this );
  m_exportHtmlButton->setObjectName( QStringLiteral( "dataDoctorExportHtml" ) );
  connect( m_exportJsonButton, &QPushButton::clicked, this, [this] {
    const QString file = QFileDialog::getSaveFileName(
      this, tr( "Export Report (JSON)…" ), QStringLiteral( "doctor-report.json" ),
      tr( "JSON report (*.json)" ) );
    if ( !file.isEmpty() && !exportReport( file, QStringLiteral( "json" ) ) )
      QMessageBox::warning( this, tr( "Error" ),
                            tr( "Failed to write the report." ) );
  } );
  connect( m_exportHtmlButton, &QPushButton::clicked, this, [this] {
    const QString file = QFileDialog::getSaveFileName(
      this, tr( "Export Report (HTML)…" ), QStringLiteral( "doctor-report.html" ),
      tr( "HTML report (*.html)" ) );
    if ( !file.isEmpty() && !exportReport( file, QStringLiteral( "html" ) ) )
      QMessageBox::warning( this, tr( "Error" ),
                            tr( "Failed to write the report." ) );
  } );
  actionRow->addWidget( m_runButton );
  actionRow->addWidget( m_cancelButton );
  actionRow->addWidget( m_repairButton );
  actionRow->addWidget( m_exportJsonButton );
  actionRow->addWidget( m_exportHtmlButton );
  actionRow->addStretch( 1 );
  layout->addLayout( actionRow, 0 );

  m_summaryLabel = new QLabel( this );
  m_summaryLabel->setWordWrap( true );
  m_summaryLabel->setAccessibleName( tr( "Examination summary" ) );
  layout->addWidget( m_summaryLabel, 0 );

  updateButtons();
}

void DataDoctorDialog::addPath( const QString &path )
{
  if ( path.trimmed().isEmpty() )
    return;
  for ( int i = 0; i < m_pathList->count(); ++i )
    if ( m_pathList->item( i )->text() == path )
      return; // no duplicate inputs
  m_pathList->addItem( path );
  updateButtons();
}

QStringList DataDoctorDialog::paths() const
{
  QStringList result;
  for ( int i = 0; i < m_pathList->count(); ++i )
    result << m_pathList->item( i )->text();
  return result;
}

int DataDoctorDialog::findingCount() const
{
  return m_findingsTable->rowCount();
}

QString DataDoctorDialog::findingText( int row ) const
{
  if ( row < 0 || row >= m_findingsTable->rowCount() )
    return QString();
  return QStringList{ m_findingsTable->item( row, kColPath )->text(),
                      m_findingsTable->item( row, kColCheck )->text(),
                      m_findingsTable->item( row, kColSeverity )->text(),
                      m_findingsTable->item( row, kColMessage )->text() }
    .join( QStringLiteral( " | " ) );
}

QString DataDoctorDialog::selectedRemediationAdvice() const
{
  const int row = m_findingsTable->currentRow();
  if ( row < 0 || row >= static_cast<int>( m_rowRemediation.size() ) )
    return QString();
  const int remediationIndex = m_rowRemediation[static_cast<std::size_t>( row )];
  if ( remediationIndex < 0 )
    return QString();
  const int itemIndex = m_rowItem[static_cast<std::size_t>( row )];
  const DoctorBatchItem &item = m_items[static_cast<std::size_t>( itemIndex )];
  if ( remediationIndex >= static_cast<int>( item.report.remediation.size() ) )
    return QString();
  return QString::fromStdString( item.report.remediation[static_cast<std::size_t>( remediationIndex )].advice );
}

QString DataDoctorDialog::selectedRepairOperator() const
{
  return repairOperatorForAdvice( selectedRemediationAdvice() );
}

bool DataDoctorDialog::examinationBusy() const
{
  return m_busy;
}

QString DataDoctorDialog::lastSummary() const
{
  return m_summary;
}

void DataDoctorDialog::setAuditPath( const QString &path )
{
  m_auditPath = path;
}

QString DataDoctorDialog::auditPath() const
{
  if ( !m_auditPath.isEmpty() )
    return m_auditPath;
  // Per-user default: an audit file next to the app's other local data.
  return QDir( QStandardPaths::writableLocation( QStandardPaths::AppLocalDataLocation ) )
    .absoluteFilePath( QStringLiteral( "doctor-audit.jsonl" ) );
}

bool DataDoctorDialog::exportReport( const QString &filePath, const QString &format )
{
  if ( m_items.empty() || filePath.isEmpty() )
    return false;
  // Closed format set: an unknown format refuses honestly instead of
  // falling back to JSON under the wrong extension.
  if ( format != QLatin1String( "json" ) && format != QLatin1String( "html" ) )
    return false;
  const std::string document = format == QLatin1String( "html" )
                                 ? sicnu::geo::renderDoctorReportHtml( m_items )
                                 : Json::writeString( Json::StreamWriterBuilder(),
                                                      sicnu::geo::renderDoctorReportJson( m_items ) );
  // QFile takes the QString path (UTF-16 on Windows). ofstream(toStdString())
  // opens through the narrow ANSI code page and drops non-ASCII paths.
  // QSaveFile stages the bytes and commits with a rename (X-EN-04 idiom): a
  // write/flush failure (disk full, quota, device error) must not leave a
  // torn report where a complete previous one existed.
  QSaveFile out( filePath );
  if ( !out.open( QIODevice::WriteOnly ) )
    return false;
  const qint64 size = static_cast<qint64>( document.size() );
  if ( out.write( document.data(), size ) != size || out.error() != QFileDevice::NoError )
  {
    out.cancelWriting();
    return false;
  }
  if ( !out.flush() || out.error() != QFileDevice::NoError )
  {
    out.cancelWriting();
    return false;
  }
  return out.commit();
}

void DataDoctorDialog::startExamination()
{
  if ( m_busy )
    return;
  const QStringList inputPaths = paths();
  if ( inputPaths.isEmpty() )
    return;

  std::vector<std::string> stdPaths;
  stdPaths.reserve( inputPaths.size() );
  for ( const QString &path : inputPaths )
    stdPaths.push_back( path.toStdString() );

  m_busy = true;
  m_summary.clear();
  m_summaryLabel->setText( tr( "Examining %1 dataset(s)…" ).arg( inputPaths.size() ) );
  updateButtons();

  // Bounded UI-scan pool + generation token (ui-architecture §12.6); the
  // dialog object is the generation owner, so a destroyed dialog makes an
  // in-flight batch read stale and stop instead of outliving it.
  RsScanPool &pool = RsScanPool::instance();
  m_generation = pool.nextGeneration( this );
  // GOAL budget: one dataset ≤ 30 s, two concurrent examinations — enforced
  // at the kernel's phase boundaries, now also inside the per-band / per-layer
  // sections (a phase in flight finishes under its transport's per-request
  // timeouts; see data_doctor_batch.h's disclosure). isStale is
  // mutex-protected, which is what the concurrent runner's shared predicate
  // requires.
  const int timeoutSeconds = 30;
  DoctorBatchOptions options;
  options.perFileTimeoutSeconds = timeoutSeconds;

  // va_source reviewed form: the MARSHAL target is re-derived from a QPointer
  // on the pool thread; the queued lambda re-checks liveness + staleness so a
  // destroyed or superseded dialog drops the result.
  QPointer<DataDoctorDialog> self( this );
  // Owner key captured on the GUI thread: isStale's owner map is keyed by
  // raw address — reading the QPointer's internals off-thread would race
  // with GUI-thread destruction (same idiom as qgsclassificationmainwindow).
  const void *ownerKey = static_cast<const void *>( this );
  const quint64 generation = m_generation;
  pool.pool().start( [self, ownerKey, generation, stdPaths = std::move( stdPaths ), options]() {
    // va_source discipline: the task body must ALWAYS land something — a
    // dead examination must never leave m_busy stuck true with the buttons
    // disabled and no error reported (review A-2).
    try
    {
      const std::vector<DoctorBatchItem> items = sicnu::geo::runBatchConcurrent(
        stdPaths, options,
        [generation, ownerKey]( const std::string & ) {
          // Address-only use: isStale reads the pool's owner record, which the
          // pool erases through its destroyed hook when this dialog dies.
          return RsScanPool::instance().isStale( generation, ownerKey );
        },
        2 );
      // GOAL 05 五期 (WP D): the recoverable-temp-products hint computes on
      // this pool thread (pure dry-run evaluation + the singleton reads the
      // MCP tools already do from job threads) and lands with the batch.
      const RecoverableTempHint retentionHint = computeRecoverableTempHint();
      // R2-02: marshal to qApp instead of dereferencing the QPointer on this
      // pool thread (self.data() off the GUI thread). The queued lambda always
      // runs on the GUI thread, where its `if (!self)` guard is synchronized
      // with destruction — the discard this marshalTo target used to provide
      // happens through that guard instead.
      marshalTo( qApp, [self, generation, items, retentionHint]() {
        if ( !self )
          return;
        // A CANCELED generation's landing IS the honest final report (partial
        // items marked cancelled); only a superseded generation's landing is
        // dropped. isStale() cannot distinguish those two — it treats a
        // canceled generation as stale — so compare generation tokens instead.
        if ( generation != self->activeGeneration() )
          return;
        g_pendingRetentionHint = retentionHint;
        self->deliverResult( items );
      } );
    }
    catch ( ... )
    {
      // Same R2-02 marshal target as the success path: never dereference the
      // QPointer on this pool thread.
      marshalTo( qApp, [self, generation]() {
        if ( !self || generation != self->activeGeneration() )
          return;
        self->deliverExaminationInternalError();
      } );
    }
  } );
}

void DataDoctorDialog::cancelExamination()
{
  if ( !m_busy )
    return;
  m_cancelButton->setEnabled( false );
  // Cooperative: the in-flight batch stops at its next phase boundary and
  // unstarted files report state "cancelled" via the kernel contract.
  RsScanPool::instance().cancel( m_generation, this );
}

void DataDoctorDialog::submitSelectedRepair()
{
  const int row = m_findingsTable->currentRow();
  if ( row < 0 || row >= static_cast<int>( m_rowItem.size() ) )
    return;
  const QString operatorId = selectedRepairOperator();
  if ( operatorId.isEmpty() || m_jobHandle->isRunning() )
    return;
  const QString path = m_findingsTable->item( row, kColPath )->text();
  // submitJob returns -1 when the handle is busy or the scheduler rejects.
  // A rejected submission is not a repair: do not audit it and do not emit
  // repairTaskSubmitted.
  if ( m_jobHandle->submitJob(
         repairRequest( operatorId, path ),
         [this]( const QString &, const Json::Value & ) {
           m_summaryLabel->setText( tr( "Repair task completed" ) );
         },
         [this]( const QString &error, bool ) {
           m_summaryLabel->setText( tr( "Repair task failed: %1" ).arg( error ) );
         } )
       < 0 )
  {
    m_summaryLabel->setText(
      tr( "Repair task failed: the scheduler rejected the submission" ) );
    return;
  }
  // Phase-2 WP A: the submission itself is the audited action (recorded
  // before the signal so a listener sees the trail already written). An
  // audit write failure never blocks the repair.
  sicnu::geo::DoctorAuditRecord audit;
  audit.operatorId = operatorId.toStdString();
  audit.path = path.toStdString();
  audit.source = "data_doctor_dialog";
  sicnu::geo::appendDoctorAuditRecord( auditPath().toStdString(), audit );
  emit repairTaskSubmitted( operatorId, path );
}

void DataDoctorDialog::keyPressEvent( QKeyEvent *event )
{
  if ( event->key() == Qt::Key_Escape && m_busy )
  {
    cancelExamination();
    return;
  }
  QWidget::keyPressEvent( event );
}

void DataDoctorDialog::deliverResult( std::vector<DoctorBatchItem> items )
{
  m_busy = false;
  m_items = std::move( items );
  populateFindings( m_items );

  int completed = 0;
  int cancelledCount = 0;
  int timedOut = 0;
  int errors = 0;
  int warnings = 0;
  for ( const DoctorBatchItem &item : m_items )
  {
    if ( item.state == "completed" )
      ++completed;
    else if ( item.state == "cancelled" )
      ++cancelledCount;
    else
      ++timedOut;
    errors += item.report.errorCount;
    warnings += item.report.warningCount;
  }
  m_summary = tr( "%1 dataset(s): %2 completed, %3 cancelled, %4 timed out — %5 error(s), %6 warning(s)" )
                .arg( m_items.size() )
                .arg( completed )
                .arg( cancelledCount )
                .arg( timedOut )
                .arg( errors )
                .arg( warnings );
  // GOAL 05 五期 (WP D): the recoverable-temp-products hint rides the
  // examination summary. The examination's pool task normally pre-computes
  // it (the marshal hop sets the handoff); a direct deliverResult call
  // (tests / programmatic refresh) computes inline — same bounded dry-run,
  // same 5 s honesty rule. The sidecar stamp happens HERE, on the landed
  // summary only (a timed-out or superseded evaluation persists nothing);
  // consume-and-clear so a hint can never leak into a later summary.
  if ( g_pendingRetentionHint.line.isEmpty() )
    g_pendingRetentionHint = computeRecoverableTempHint();
  m_summary += QStringLiteral( "\n" ) + g_pendingRetentionHint.line;
  if ( g_pendingRetentionHint.saveState )
  {
    sicnu::outputs::RetentionEvalState state;
    if ( sicnu::outputs::loadRetentionEvalState( g_pendingRetentionHint.statePath, state ) )
    {
      state.lastEvaluatedAtMs = g_pendingRetentionHint.lastEvaluatedAtMs;
      sicnu::outputs::saveRetentionEvalState( g_pendingRetentionHint.statePath, state );
    }
  }
  g_pendingRetentionHint = RecoverableTempHint{};
  m_summaryLabel->setText( m_summary );
  // GOAL 02 WP A: the batch verdict lands in the notification center
  // history — one aggregated row, worst severity wins.
  // #2817: a batch with cancelled or timed-out items is INCOMPLETE evidence —
  // it must never aggregate to "passed"/info no matter how clean the finished
  // items were. Incomplete outranks clean but not genuine findings.
  const bool incomplete = cancelledCount > 0 || timedOut > 0;
  const char *severity = "info";
  QString title;
  if ( errors > 0 )
  {
    severity = "error";
    title = tr( "Data Doctor batch found errors" );
  }
  else if ( warnings > 0 )
  {
    severity = "warning";
    title = tr( "Data Doctor batch found warnings" );
  }
  else if ( incomplete )
  {
    severity = "warning";
    title = tr( "Data Doctor batch incomplete" );
  }
  else
  {
    title = tr( "Data Doctor batch passed" );
  }
  NotificationStore::instance().append(
      "data-doctor",
      severity,
      title.toStdString(),
      m_summary.toStdString() );
  updateButtons();
  emit examinationFinished( completed, cancelledCount, timedOut );
}

void DataDoctorDialog::deliverExaminationInternalError()
{
  m_busy = false;
  m_summaryLabel->setText( tr( "Examination failed: an internal error ended the batch. "
                               "No verdicts were produced." ) );
  NotificationStore::instance().append(
      "data-doctor", "error",
      tr( "Data Doctor examination failed" ).toStdString(),
      m_summaryLabel->text().toStdString() );
  updateButtons();
  emit examinationFinished( 0, 0, 0 );
}

void DataDoctorDialog::populateFindings( const std::vector<DoctorBatchItem> &items )
{
  m_findingsTable->setRowCount( 0 );
  m_rowItem.clear();
  m_rowRemediation.clear();

  for ( std::size_t itemIndex = 0; itemIndex < items.size(); ++itemIndex )
  {
    const DoctorBatchItem &item = items[itemIndex];
    const QString path = QString::fromStdString( item.path );
    const QString state = QString::fromStdString( item.state );

    if ( item.state != "completed" && item.report.findings.empty() )
    {
      // Honest row for an item the kernel could not even start.
      const int row = m_findingsTable->rowCount();
      m_findingsTable->insertRow( row );
      m_findingsTable->setItem( row, kColPath, new QTableWidgetItem( path ) );
      m_findingsTable->setItem( row, kColCheck, new QTableWidgetItem( state ) );
      // The severity column carries the item's real state — a timeout row
      // must not masquerade as a cancellation.
      m_findingsTable->setItem(
        row, kColSeverity,
        new QTableWidgetItem( state == "timeout" ? tr( "timeout" ) : tr( "cancelled" ) ) );
      m_findingsTable->setItem( row, kColMessage, new QTableWidgetItem( QString::fromStdString( item.detail ) ) );
      m_rowItem.push_back( static_cast<int>( itemIndex ) );
      m_rowRemediation.push_back( -1 );
      continue;
    }

    // R2-09: a non-completed item WITH partial findings renders its findings,
    // but the user must also see that this report is incomplete — the first
    // row repeats the state (and detail, when the kernel recorded one).
    const bool itemPartial = item.state != "completed";
    for ( Json::ArrayIndex i = 0; i < item.report.findings.size(); ++i )
    {
      const Json::Value &finding = item.report.findings[i];
      const QString severity = QString::fromStdString( finding["severity"].asString() );
      const int row = m_findingsTable->rowCount();
      const bool firstRowOfItem = i == 0;
      QString message = QString::fromStdString( finding["message"].asString() );
      // Take the color from the RAW severity: the decorated label below is
      // an exact-match key for severityColor, and "warning (cancelled)"
      // would fall back to the neutral color (review #3, §6-2).
      const QColor severityTint = severityColor( severity, this );
      QString severityLabel = severity;
      if ( itemPartial && firstRowOfItem )
      {
        severityLabel = QStringLiteral( "%1 (%2)" ).arg( severity, state );
        if ( !item.detail.empty() )
          message += QStringLiteral( " — " ) + QString::fromStdString( item.detail );
      }
      m_findingsTable->insertRow( row );
      m_findingsTable->setItem( row, kColPath, new QTableWidgetItem( path ) );
      m_findingsTable->setItem( row, kColCheck,
                                new QTableWidgetItem( QString::fromStdString( finding["check"].asString() ) ) );
      m_findingsTable->setItem( row, kColSeverity, new QTableWidgetItem( severityLabel ) );
      m_findingsTable->setItem( row, kColMessage, new QTableWidgetItem( message ) );
      m_findingsTable->item( row, kColSeverity )->setForeground( severityTint );

      // Findings with remediation advice carry the remediation index; the
      // first row of each item also repeats the state when it is partial.
      int remediationIndex = -1;
      for ( std::size_t r = 0; r < item.report.remediation.size(); ++r )
      {
        if ( item.report.remediation[r].check == finding["check"].asString() )
        {
          remediationIndex = static_cast<int>( r );
          break;
        }
      }
      m_rowItem.push_back( static_cast<int>( itemIndex ) );
      m_rowRemediation.push_back( remediationIndex );
    }
  }
  selectFindingRow( m_findingsTable->rowCount() > 0 ? 0 : -1 );
}

void DataDoctorDialog::selectFindingRow( int row )
{
  // Keep the table's current row and the advice pane in lockstep through the
  // single signal path: the programmatic selection re-enters this handler via
  // currentCellChanged (this time with the row already current).
  if ( row >= 0 && m_findingsTable->currentRow() != row )
  {
    m_findingsTable->setCurrentCell( row, 0 );
    return;
  }
  if ( row < 0 || row >= static_cast<int>( m_rowRemediation.size() ) ||
       m_rowRemediation[static_cast<std::size_t>( row )] < 0 )
  {
    m_remediationLabel->setText( tr( "Select a finding to see its remediation advice." ) );
    m_repairButton->setEnabled( false );
    m_repairButton->setToolTip( tr( "No remediation selected" ) );
    return;
  }
  const QString advice = selectedRemediationAdvice();
  const QString operatorId = selectedRepairOperator();
  m_remediationLabel->setText( advice );
  if ( operatorId.isEmpty() )
  {
    // Advice-only finding: the doctor contract (auto_fixable always false)
    // leaves the execution decision to other tools.
    m_repairButton->setEnabled( false );
    m_repairButton->setToolTip( tr( "Advice only — this build has no registered repair operator for it" ) );
  }
  else
  {
    m_repairButton->setEnabled( !m_jobHandle->isRunning() );
    m_repairButton->setToolTip( tr( "Submit %1 for this dataset through the Task Center" ).arg( operatorId ) );
  }
}

void DataDoctorDialog::updateButtons()
{
  m_runButton->setEnabled( !m_busy && m_pathList->count() > 0 );
  m_cancelButton->setEnabled( m_busy );
  // Export needs a landed examination result (the honest "nothing yet" state).
  const bool exportable = !m_busy && !m_items.empty();
  m_exportJsonButton->setEnabled( exportable );
  m_exportHtmlButton->setEnabled( exportable );
}

} // namespace sicnu::app
