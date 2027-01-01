// sicnu_algorithm_dialog.cpp — Phase: Processing Toolbox overhaul
#include "sicnu_algorithm_dialog.h"
#include "dialog_help_catalog.h"
#include "dialog_utils.h"
#include "main_window.h"
#include "shell/processing_job_adapter.h"
#include "widgets/control_chrome.h"

#include "jobs/job_types.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "processing/framework/task_center.h"

#include <gui/processing/qgsprocessingguiregistry.h>
#include <gui/processing/qgsprocessingwidgetwrapper.h>
#include <gui/qgsgui.h>

#include <qgsprocessingfeedback.h>
#include <qgsprocessingcontext.h>
#include <qgsprocessingalgorithm.h>
#include <qgsexception.h>
#include <qgsprocessingparameters.h>
#include <qgsprocessingprovider.h>
#include <qgsproject.h>
#include <qgsmapcanvas.h>
#include <qgslayertree.h>
#include <qgslayertreegroup.h>
#include <qgsrasterlayer.h>
#include <qgsvectorlayer.h>
#include <gui/history/qgshistoryproviderregistry.h>
#include <gui/processing/qgsprocessingrecentalgorithmlog.h>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScrollArea>
#include <QSizePolicy>
#include <QGroupBox>
#include <QLabel>
#include <QDateTime>
#include <QFileInfo>
#include <QFont>
#include <QSettings>
#include <QThread>
#include <QVBoxLayout>

#include "providers/gdal_tools/gdal_tool_wrapper.h"
#include "providers/otb_tools/otb_tool_wrapper.h"
#include "providers/generic_cli/generic_cli_algorithm.h"
#include "app/sicnu_icons.h"


namespace
{

std::shared_ptr<QgsProcessingFeedback> makeThreadSafeFeedback( QgsProcessingFeedback *raw )
{
  return std::shared_ptr<QgsProcessingFeedback>( raw, []( QgsProcessingFeedback *fb ) {
    if ( !fb )
      return;
    if ( QThread::currentThread() == fb->thread() )
      delete fb;
    else
      fb->deleteLater();
  } );
}

QString outputPathFromVariant( const QVariant &value )
{
  if ( value.userType() == qMetaTypeId<QgsProcessingOutputLayerDefinition>() )
    return value.value<QgsProcessingOutputLayerDefinition>().sink.staticValue().toString();
  return value.toString();
}

bool isLoadableDestinationType( const QString &type )
{
  return type == QgsProcessingParameterRasterDestination::typeName()
         || type == QgsProcessingParameterVectorDestination::typeName()
         || type == QgsProcessingParameterFeatureSink::typeName();
}

QString findSiblingTempOutput( const QString &reportedPath )
{
  if ( reportedPath.isEmpty() )
    return {};
  const QFileInfo fi( reportedPath );
  const QString baseName = fi.fileName();
  if ( baseName.isEmpty() )
    return {};
  const QDir runDir = fi.dir();
  QDir rootDir = runDir;
  if ( !rootDir.cdUp() )
    return {};
  if ( !rootDir.dirName().startsWith( QStringLiteral( "processing_" ) ) )
    return {};
  const QFileInfoList subdirs = rootDir.entryInfoList( QDir::Dirs | QDir::NoDotAndDotDot );
  QString bestPath;
  qint64 bestSize = -1;
  for ( const QFileInfo &sub : subdirs )
  {
    const QString candidate = sub.absoluteFilePath() + QLatin1Char( '/' ) + baseName;
    const QFileInfo cfi( candidate );
    if ( !cfi.exists() || !cfi.isFile() )
      continue;
    if ( cfi.size() > bestSize )
    {
      bestSize = cfi.size();
      bestPath = cfi.canonicalFilePath();
    }
  }
  return bestPath;
}

QString resolvedResultPath(
  const QgsProcessingParameterDefinition *param,
  const QVariant &value,
  QgsProcessingContext &context )
{
  const QString direct = outputPathFromVariant( value );
  if ( !direct.isEmpty() && QFileInfo::exists( direct ) )
    return direct;
  if ( !direct.isEmpty() )
  {
    const QString sibling = findSiblingTempOutput( direct );
    if ( !sibling.isEmpty() )
      return sibling;
  }
  if ( param )
  {
    const QString resolved = QgsProcessingParameters::parameterAsOutputLayer(
                               param, value, context, true );
    if ( !resolved.isEmpty() && QFileInfo::exists( resolved ) )
      return resolved;
    if ( !resolved.isEmpty() )
    {
      const QString sibling = findSiblingTempOutput( resolved );
      if ( !sibling.isEmpty() )
        return sibling;
    }
  }
  return direct;
}

// Report destination paths to the processing log without double-loading layers.
// Layers are loaded via the TaskCenter autoLoad path; this only surfaces
// preflight/file-not-found/type warnings so non-agent runs keep user-visible
// feedback (P1 lean regression).
void reportResultDestinations(
  const QgsProcessingAlgorithm *algorithm,
  const QVariantMap &result,
  QgsProcessingContext &context,
  QgsProcessingFeedback *feedback )
{
  if ( !algorithm || !feedback )
    return;
  for ( const QgsProcessingParameterDefinition *param : algorithm->parameterDefinitions() )
  {
    if ( !param || !result.contains( param->name() ) )
      continue;
    if ( !param->isDestination() )
      continue;
    const QString type = param->type();
    if ( !isLoadableDestinationType( type ) )
    {
      feedback->pushWarning(
        QObject::tr( "Skipping auto-load for unsupported output type '%1' (%2)." )
          .arg( type, param->name() ) );
      continue;
    }
    const QString path = resolvedResultPath( param, result.value( param->name() ), context );
    if ( path.isEmpty() )
      continue;
    if ( !QFileInfo::exists( path ) )
    {
      feedback->reportError(
        QObject::tr( "Output file not found: %1" ).arg( path ) );
      continue;
    }
    feedback->pushInfo( QObject::tr( "Result ready: %1" ).arg( path ) );
  }
}

} // namespace

// ---------------------------------------------------------------------------
// Run-state (unique_ptr needs complete QgsProcessingAlgorithm in this TU)
// ---------------------------------------------------------------------------

SicnuProcessingRunState::SicnuProcessingRunState() = default;
SicnuProcessingRunState::~SicnuProcessingRunState() = default;

// ---------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------

SicnuAlgorithmDialog::SicnuAlgorithmDialog( QWidget *parent )
  : QgsProcessingAlgorithmDialogBase( parent )
{
  runButton()->setIcon( QIcon( SicnuIcons::kQuickRun ) );
  SicnuUi::markPrimary( runButton() );
  SicnuUi::styleActionButton( *cancelButton(), SicnuUi::ActionTone::Danger,
                              QIcon( SicnuIcons::kTaskCancel ) );
  for ( QPushButton *button : { changeParametersButton(), buttonBox()->button( QDialogButtonBox::Close ) } )
    SicnuUi::markSecondary( button );
  SicnuUi::adaptToolButtonBox( buttonBox() );

  if ( QgsProject *project = QgsProject::instance() )
  {
    mContext.setProject( project );
    mContext.setTransformContext( project->transformContext() );
  }
}

SicnuAlgorithmDialog::~SicnuAlgorithmDialog()
{
  // UI-06-F02 (#2339): mark the run state closed and release only the dialog's
  // handle on mFeedback. If a worker is already inside runPrepared(), its
  // state->feedback shared_ptr keeps QgsProcessingFeedback alive until return,
  // avoiding a raw-pointer UAF on parent destruction or close-gate races.
  if ( mRunState )
    mRunState->dialogClosed.store( true, std::memory_order_release );
  if ( mJobHandle.isRunning() )
  {
    mJobHandle.cancel();
  }
  // Wrappers may have been parented to widgets in the form layout.
  // Only delete those that are still orphan (no parent).
  for ( auto *wrapper : mWrappers )
  {
    if ( wrapper && !wrapper->parent() )
      delete wrapper;
  }
  mRunState.reset();
  mFeedback.reset();
}

// ---------------------------------------------------------------------------
// Build parameter widgets using QGIS wrapper system
// ---------------------------------------------------------------------------

void SicnuAlgorithmDialog::buildParameterWidgets()
{
  if ( !algorithm() )
    return;

  QgsProcessingParameterWidgetContext widgetContext;
  widgetContext.registerProcessingContextGenerator( this );

  if ( QgsProject *project = QgsProject::instance() )
  {
    widgetContext.setProject( project );
    mContext.setProject( project );
    mContext.setTransformContext( project->transformContext() );
  }

  // Resolve the canvas explicitly from the hosting desktop window. A blind
  // findChild() search depends on object-tree order and can bind parameter
  // defaults to a secondary view in multi-view sessions; the processing
  // toolbox is hosted by the primary window and uses its canonical canvas.
  QgsMapCanvas *canvas = nullptr;
  QWidget *w = parentWidget();
  while ( w && !canvas )
  {
    // inherits() + static_cast rather than qobject_cast: identical runtime
    // semantics, but the qobject_cast machinery references
    // QgisDesktopWindow::staticMetaObject — a link dependency on the app
    // shell that standalone dialog-test targets cannot satisfy.
    if ( w->inherits( "QgisDesktopWindow" ) )
      canvas = static_cast<QgisDesktopWindow *>( w )->mapCanvas();
    w = w->parentWidget();
  }
  if ( !canvas )
  {
    // Test and embedding seams may host the dialog outside QgisDesktopWindow;
    // retain the old local-search behavior only as a fallback.
    w = parentWidget();
    while ( w && !canvas )
    {
      canvas = w->findChild<QgsMapCanvas *>();
      w = w->parentWidget();
    }
  }
  if ( canvas )
  {
    widgetContext.setMapCanvas( canvas );
    widgetContext.setActiveLayer( canvas->currentLayer() );
  }

  auto *container = new QWidget();
  auto *formLayout = SicnuUi::makeFormLayout( container );
  formLayout->setFormAlignment( Qt::AlignTop );
  formLayout->setContentsMargins( SicnuUi::Tokens::spacing( 3 ), SicnuUi::Tokens::spacing( 2 ),
                                  SicnuUi::Tokens::spacing( 3 ), SicnuUi::Tokens::spacing( 2 ) );

  auto *advancedGroup = SicnuUi::makeGroup( container, tr( "Advanced Parameters" ) );
  auto *advancedLayout = SicnuUi::makeFormLayout( advancedGroup );

  auto *heading = SicnuUi::makeHintLabel( container, algorithm()->displayName() );
  heading->setObjectName( QStringLiteral( "rsDialogSectionTitle" ) );
  heading->setTextFormat( Qt::PlainText );
  formLayout->addRow( heading );

  const auto paramDefs = algorithm()->parameterDefinitions();
  for ( const QgsProcessingParameterDefinition *param : paramDefs )
  {
    if ( !param )
      continue;

    // Include destinations so OUTPUT paths are collected and loadable.
    QgsAbstractProcessingParameterWidgetWrapper *wrapper =
      QgsGui::processingGuiRegistry()->createParameterWidgetWrapper(
        param, Qgis::ProcessingMode::Standard );

    if ( !wrapper )
      continue;

    wrapper->setWidgetContext( widgetContext );
    wrapper->registerProcessingContextGenerator( this );
    wrapper->registerProcessingParametersGenerator( this );
    QWidget *widget = wrapper->createWrappedWidget( mContext );
    if ( !widget )
    {
      delete wrapper;
      continue;
    }

    const QString paramTip = param->toolTip().isEmpty()
                               ? param->description()
                               : param->toolTip();
    widget->setToolTip( paramTip );
    widget->setWhatsThis( paramTip );
    widget->setStatusTip( paramTip );

    auto *target = param->flags() & Qgis::ProcessingParameterFlag::Advanced ? advancedLayout : formLayout;
    if ( auto *check = qobject_cast<QCheckBox *>( widget ); check && !check->text().isEmpty() )
    {
      target->addRow( SicnuUi::makeToolCheckRow( check ) );
    }
    else
    {
      auto *label = SicnuUi::makeToolFieldLabel( param->description(), widget );
      label->setToolTip( paramTip );
      label->setWhatsThis( paramTip );
      label->setStatusTip( paramTip );
      target->addRow( label, widget );
    }

    mWrappers.append( wrapper );

    connect( wrapper, &QgsAbstractProcessingParameterWidgetWrapper::widgetValueHasChanged,
             this, [this]( QgsAbstractProcessingParameterWidgetWrapper * ) {
               updateCommandPreview();
             } );
  }

  if ( advancedLayout->rowCount() > 0 )
    formLayout->addRow( advancedGroup );
  else
    advancedGroup->hide();

  QSettings settings;
  mLoadResultsCheck = new QCheckBox( tr( "Load the result layers into the project when finished" ) );
  mLoadResultsCheck->setChecked(
    settings.value( QStringLiteral( "processing/loadResultsToLayers" ), true ).toBool() );
  mLoadResultsCheck->setToolTip(
    tr( "When enabled, result rasters or vector layers produced by an algorithm are added to the layer tree on the left and shown on the map automatically." ) );
  formLayout->addRow( SicnuUi::makeToolCheckRow( mLoadResultsCheck ) );

  // GDAL / OTB / Generic CLI: live command-line preview from current parameters.
  mCommandGroup = new QGroupBox( tr( "Preview via Command Line" ) );
  mCommandGroup->setObjectName( QStringLiteral( "rsAlgCommandPreviewGroup" ) );
  mCommandGroup->setToolTip( tr(
    "The external command line generated live from the parameters above. Copy it to a terminal to run manually (paths and temporary outputs may differ slightly from the actual run).")  );
  auto *cmdLayout = new QVBoxLayout( mCommandGroup );
  cmdLayout->setContentsMargins( 8, 8, 8, 8 );
  mCommandPreview = new QPlainTextEdit( mCommandGroup );
  mCommandPreview->setObjectName( QStringLiteral( "rsAlgCommandPreview" ) );
  mCommandPreview->setReadOnly( true );
  mCommandPreview->setLineWrapMode( QPlainTextEdit::WidgetWidth );
  mCommandPreview->setMaximumBlockCount( 50 );
  mCommandPreview->setMinimumHeight( 72 );
  mCommandPreview->setMaximumHeight( 140 );
  QFont mono = mCommandPreview->font();
  mono.setFamily( QStringLiteral( "monospace" ) );
  mono.setStyleHint( QFont::Monospace );
  mCommandPreview->setFont( mono );
  mCommandPreview->setPlaceholderText( tr( "(command line generated from parameters...)" ) );
  mCommandPreview->setToolTip( mCommandGroup->toolTip() );
  cmdLayout->addWidget( mCommandPreview );
  formLayout->addRow( mCommandGroup );

  const bool isCli =
    dynamic_cast<const GdalToolWrapper *>( algorithm() )
    || dynamic_cast<const OtbToolWrapper *>( algorithm() )
    || dynamic_cast<const GenericCliAlgorithm *>( algorithm() );
  mCommandGroup->setVisible( isCli );

  auto *panelWidget = new QgsPanelWidget();
  auto *panelLayout = new QVBoxLayout( panelWidget );
  panelLayout->setContentsMargins( 0, 0, 0, 0 );
  panelLayout->addWidget( SicnuUi::makeToolFormScroll( container ) );

  setMainWidget( panelWidget );
  moveShortHelpToTab( tr( "Guide" ) );

  if ( isCli )
    updateCommandPreview();

  SicnuDialogHelp::applyDialogChrome( this, QStringLiteral( "processing_algorithm" ) );
  // Append algorithm-specific short help into window WhatsThis
  if ( algorithm() )
  {
    const QString algHelp = algorithm()->shortHelpString().isEmpty()
                              ? algorithm()->shortDescription()
                              : algorithm()->shortHelpString();
    if ( !algHelp.isEmpty() )
    {
      setWhatsThis( SicnuDialogHelp::htmlForTool(
                      QStringLiteral( "processing_algorithm" ), algorithm()->displayName() )
                    + QStringLiteral( "<hr/>" ) + algHelp );
      setToolTip( algorithm()->shortDescription().isEmpty()
                    ? algorithm()->displayName()
                    : algorithm()->shortDescription() );
    }
  }
}

void SicnuAlgorithmDialog::updateCommandPreview()
{
  if ( !mCommandPreview || !mCommandGroup || mCommandGroup->isHidden() || !algorithm() )
    return;

  const QVariantMap params = createProcessingParameters();
  QString cmd;

  if ( auto *gdal = dynamic_cast<GdalToolWrapper *>(
         const_cast<QgsProcessingAlgorithm *>( algorithm() ) ) )
  {
    cmd = gdal->commandLinePreview( params, mContext );
  }
  else if ( auto *otb = dynamic_cast<OtbToolWrapper *>(
              const_cast<QgsProcessingAlgorithm *>( algorithm() ) ) )
  {
    cmd = otb->commandLinePreview( params, mContext );
  }
  else if ( auto *cli = dynamic_cast<const GenericCliAlgorithm *>( algorithm() ) )
  {
    cmd = cli->commandLinePreview( params, mContext );
  }
  else
  {
    cmd = tr( "# This algorithm is built in; no external CLI command" );
  }

  // Avoid resetting cursor if unchanged
  if ( mCommandPreview->toPlainText() != cmd )
    mCommandPreview->setPlainText( cmd );
}

// ---------------------------------------------------------------------------
// createProcessingParameters — collect values from all wrappers
// ---------------------------------------------------------------------------

QVariantMap SicnuAlgorithmDialog::createProcessingParameters( Flags )
{
  QVariantMap params;
  const bool loadResults = mLoadResultsCheck && mLoadResultsCheck->isChecked();
  QgsProject *destProject = loadResults ? QgsProject::instance() : nullptr;

  for ( const QgsAbstractProcessingParameterWidgetWrapper *wrapper : mWrappers )
  {
    if ( !wrapper || !wrapper->parameterDefinition() )
      continue;

    const QString paramName = wrapper->parameterDefinition()->name();
    QVariant value = wrapper->parameterValue();

    if ( value.userType() == qMetaTypeId<QgsProcessingOutputLayerDefinition>() )
    {
      QgsProcessingOutputLayerDefinition def = value.value<QgsProcessingOutputLayerDefinition>();
      def.destinationProject = loadResults ? destProject : nullptr;
      value = QVariant::fromValue( def );
    }

    params[paramName] = value;
  }

  return params;
}

// ---------------------------------------------------------------------------
// processingContext
// ---------------------------------------------------------------------------

QgsProcessingContext *SicnuAlgorithmDialog::processingContext()
{
  return &mContext;
}

// ---------------------------------------------------------------------------
// runAlgorithm — Task Center-backed async execution
// prepare() on GUI thread; runPrepared() on worker; postProcess() on GUI.
// ---------------------------------------------------------------------------

bool SicnuAlgorithmDialog::isFinalized()
{
  // Keep the dialog alive while a Task Center job is outstanding (no QgsTask).
  if ( mJobHandle.isRunning() )
    return false;
  return QgsProcessingAlgorithmDialogBase::isFinalized();
}

bool SicnuAlgorithmDialog::canCloseSafely()
{
  if ( !mJobHandle.isRunning() )
    return true; // idle (or terminal already processed)
  // #339: while the worker is executing, runPrepared() dereferences this
  // dialog's mFeedback RAW — a WA_DeleteOnClose close would free it
  // underneath the worker thread. Cancel and refuse; the user can retry
  // once the terminal record lands.
  if ( !sicnu::app::jobCancelInFlight( mJobHandle ) )
  {
    mJobHandle.cancel();
    if ( mFeedback )
      mFeedback->pushInfo( tr( "Cancel requested — please wait for the task to finish." ) );
    return false;
  }
  // Cancel armed. If the worker already started, it is inside
  // runPrepared() with the raw feedback pointer — still refuse (#339).
  // workerStarted is atomic: a stale false read here would re-open the UAF
  // window (R2-1).
  if ( mRunState && mRunState->workerStarted )
    return false;
  // Cancel armed and the worker never started: the task will observe the
  // cancel before touching the feedback (the executor rejects a nulled
  // feedback guard), so closing no longer dangles anything (#1560 escape
  // hatch, same as the raster dialogs).
  return true;
}

void SicnuAlgorithmDialog::closeEvent( QCloseEvent *event )
{
  if ( !canCloseSafely() )
  {
    event->ignore();
    return;
  }
  QgsProcessingAlgorithmDialogBase::closeEvent( event );
}

void SicnuAlgorithmDialog::reject()
{
  // Esc / button-box Close bypass closeEvent (QDialog::done() deletes a
  // WA_DeleteOnClose dialog without a close event) — apply the same gate
  // (#339/#1560) or the hardening is only half-installed (R2-2).
  if ( !canCloseSafely() )
    return;
  QgsProcessingAlgorithmDialogBase::reject();
}

void SicnuAlgorithmDialog::runAlgorithm()
{
  if ( !algorithm() )
    return;

  if ( mJobHandle.isRunning() )
    return;

  if ( mLoadResultsCheck )
  {
    QSettings settings;
    settings.setValue( QStringLiteral( "processing/loadResultsToLayers" ),
                       mLoadResultsCheck->isChecked() );
  }

  QVariantMap params = createProcessingParameters();
  params = algorithm()->preprocessParameters( params );

  QString errorMsg;
  if ( !algorithm()->checkParameterValues( params, mContext, &errorMsg ) )
  {
    QMessageBox::warning( this, tr( "Invalid Parameters" ), errorMsg );
    return;
  }

  mFeedback = makeThreadSafeFeedback( createFeedback() );
  QgsProcessingFeedback *feedback = mFeedback.get();

  applyContextOverrides( &mContext );
  // Result layer loading is handled by the TaskCenter autoLoad path (see
  // submitJob below). Clear any framework-level completion layers so a stale
  // destinationProject does not introduce a second load.
  mContext.setLayersToLoadOnCompletion( {} );

  blockControlsWhileRunning();
  setExecutedAnyResult( true );
  cancelButton()->setEnabled(
    algorithm()->flags() & Qgis::ProcessingAlgorithmFlag::CanCancel );
  showLog();

  feedback->pushVersionInfo( algorithm()->provider() );
  if ( algorithm()->provider() )
  {
    const QString warn = algorithm()->provider()->warningMessage();
    if ( !warn.isEmpty() )
      feedback->reportError( warn );
  }

  mStartTime = QDateTime::currentMSecsSinceEpoch();
  feedback->pushInfo( tr( "Algorithm started at: %1" )
                        .arg( QDateTime::currentDateTime().toString( Qt::ISODate ) ) );
  feedback->setProgressText( tr( "<b>Algorithm '%1' starting&hellip;</b>" )
                               .arg( algorithm()->displayName() ) );

  feedback->pushInfo( tr( "Input parameters:" ) );
  QStringList paramParts;
  const auto paramDefs = algorithm()->parameterDefinitions();
  for ( const QgsProcessingParameterDefinition *param : paramDefs )
  {
    if ( !param || !params.contains( param->name() ) )
      continue;
    bool ok = false;
    const QString valStr = param->valueAsString( params.value( param->name() ), mContext, ok );
    paramParts.append( QStringLiteral( "'%1' : %2" )
                         .arg( param->name(), ok ? valStr : params.value( param->name() ).toString() ) );
  }
  feedback->pushCommandInfo( QStringLiteral( "{ %1 }" ).arg( paramParts.join( QStringLiteral( ", " ) ) ) );
  feedback->pushInfo( QString() );

  QVariantMap historyDetails;
  historyDetails[QStringLiteral( "algorithm_id" )] = algorithm()->id();
  historyDetails[QStringLiteral( "parameters" )] = algorithm()->asMap( params, mContext );
  const QString pythonCmd = algorithm()->asPythonCommand( params, mContext );
  if ( !pythonCmd.isEmpty() )
    historyDetails[QStringLiteral( "python_command" )] = pythonCmd;

  bool historyOk = false;
  mHistoryLogId = QgsGui::historyProviderRegistry()->addEntry(
    QStringLiteral( "processing" ), historyDetails, historyOk );
  mHistoryDetails = historyDetails;

  QgsGui::processingRecentAlgorithmLog()->push( algorithm()->id() );

  // prepare on GUI thread (context affinity), then Task Center runs runPrepared.
  auto state = std::make_shared<SicnuProcessingRunState>();
  state->parameters = params;
  state->algorithm.reset( algorithm()->create() );
  if ( !state->algorithm )
  {
    feedback->reportError( tr( "Failed to create algorithm instance." ) );
    resetGui();
    mFeedback.reset();
    return;
  }

  try
  {
    if ( !state->algorithm->prepare( params, mContext, feedback ) )
    {
      feedback->reportError( tr( "Algorithm prepare() failed." ) );
      resetGui();
      mFeedback.reset();
      mRunState.reset();
      return;
    }
  }
  catch ( const QgsProcessingException &e )
  {
    feedback->reportError( e.what() );
    resetGui();
    mFeedback.reset();
    mRunState.reset();
    return;
  }

  // #339: worker owns its own context so dialog's mContext can be destroyed safely.
  // Copy every thread-safe semantic setting (not merely the project pointer):
  // transform context, expression context, units, geometry-validation policy,
  // preferred formats, and provider overrides must match the GUI-thread
  // checkParameterValues()/prepare() context or the worker can execute with
  // different interpretation rules than validation used.
  state->context = std::make_unique<QgsProcessingContext>();
  state->context->copyThreadSafeSettings( mContext );
  state->feedback = mFeedback;
  mRunState = state;

  sicnu::jobs::JobRequest req;
  req.algorithmId = ProcessingJobAdapter::processingAlgorithmId( algorithm()->id() );
  req.title = algorithm()->displayName().toStdString();
  req.source = "toolbox";

  const bool autoLoad = !mLoadResultsCheck || mLoadResultsCheck->isChecked();

  const long taskId = mJobHandle.submitJob(
    req,
    [state]( const sicnu::jobs::JobRequest &,
             sicnu::operators::RSOperatorContext &ctx ) mutable {
      ctx.logInfo( "Running QgsProcessingAlgorithm (runPrepared)" );
      if ( state->feedback && state->feedback->isCanceled() )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
      }
      ctx.throwIfCancelled();

      state->workerStarted.store( true, std::memory_order_release );

      // The dialog may be gone if it closed after arming cancel and before
      // dispatch — treat as cancelled rather than starting work for a gone
      // dialog. If the dialog is destroyed after this check, state->feedback
      // co-owns the QgsProcessingFeedback across threads (UI-06-F02 / #2339).
      if ( state->dialogClosed.load( std::memory_order_acquire ) || !state->feedback )
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::Cancelled,
          "Dialog closed before execution started" );

      try
      {
        QgsProcessingFeedback *fb = state->feedback.get();
        state->results = state->algorithm->runPrepared(
          state->parameters, *state->context, fb );
      }
      catch ( const QgsProcessingException &e )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::QgisProcessingError, e.what().toStdString() );
      }

      if ( ( state->feedback && state->feedback->isCanceled() ) || ctx.isCancelled() )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
      }

      return ProcessingJobAdapter::resultsToJson( state->results );
    },
    [state]() mutable {
      if ( state->feedback )
        state->feedback->cancel();
    },
    autoLoad,
    [this]( const QString &, const Json::Value & ) {
      bool successful = true;
      QVariantMap results;
      if ( mRunState && mRunState->algorithm && mRunState->workerStarted )
      {
        try
        {
          // postProcess() catches QgsProcessingException, reportError()s, and
          // returns {}. The default success path also returns {} and does not
          // report, so only an error raised during this call is a real failure.
          bool postProcessReportedError = false;
          QMetaObject::Connection postProcessErrorConn;
          if ( auto *dialogFeedback =
                 dynamic_cast<QgsProcessingAlgorithmDialogFeedback *>( mFeedback.get() ) )
          {
            postProcessErrorConn = QObject::connect(
              dialogFeedback, &QgsProcessingAlgorithmDialogFeedback::errorReported,
              [&postProcessReportedError]( const QString &, bool ) {
                postProcessReportedError = true;
              } );
          }
          const QVariantMap pp = mRunState->algorithm->postProcess(
            mContext, mFeedback.get(), successful );
          QObject::disconnect( postProcessErrorConn );
          if ( postProcessReportedError && pp.isEmpty() )
          {
            successful = false;
            results = mRunState->results;
          }
          else
          {
            results = !pp.isEmpty() ? pp : mRunState->results;
          }
        }
        catch ( const QgsProcessingException &e )
        {
          if ( mFeedback )
            mFeedback->reportError( e.what() );
          successful = false;
          results = mRunState->results;
        }
      }
      else if ( mRunState )
      {
        results = mRunState->results;
      }
      algExecuted( successful, results );
      mRunState.reset();
    },
    [this]( const QString &err, bool ) {
      bool successful = false;
      QVariantMap results = mRunState ? mRunState->results : QVariantMap();
      if ( mRunState && mRunState->algorithm && mRunState->workerStarted )
      {
        try
        {
          const QVariantMap pp = mRunState->algorithm->postProcess(
            mContext, mFeedback.get(), successful );
          if ( !pp.isEmpty() )
            results = pp;
        }
        catch ( const QgsProcessingException &e )
        {
          if ( mFeedback )
            mFeedback->reportError( e.what() );
        }
      }
      if ( mFeedback && !err.isEmpty() && mFeedback->textLog().isEmpty() )
      {
        mFeedback->reportError( err );
      }
      algExecuted( successful, results );
      mRunState.reset();
    }
  );

  if ( feedback && taskId > 0 )
  {
    connect( feedback, &QgsFeedback::progressChanged, this, [taskId]( double progress ) {
      sicnu::TaskCenter::instance().updateTaskProgress( taskId, progress / 100.0 );
    } );
  }

  if ( feedback && taskId > 0 )
  {
    feedback->pushInfo( tr( "Submitted as task %1" ).arg( taskId ) );
  }
}

// ---------------------------------------------------------------------------
// algExecuted — async task completed; invoke post-processing (layer load, etc.)
// ---------------------------------------------------------------------------

void SicnuAlgorithmDialog::algExecuted( bool successful, const QVariantMap &results )
{
  // Preserve user-visible diagnostics that the lean diff dropped: surface
  // unsupported-type warnings and missing-file errors in the log without
  // re-loading layers (TaskCenter autoLoad owns display, P0-L2).
  if ( mFeedback && algorithm() )
    reportResultDestinations( algorithm(), results, mContext, mFeedback.get() );

  // Ensure failures always surface an error even when the worker produced no
  // explicit message — the thin postProcess path can otherwise leave the log silent.
  if ( !successful && mFeedback && mFeedback->textLog().isEmpty() )
    mFeedback->reportError( tr( "Algorithm execution failed. See log for details." ) );

  if ( mFeedback )
    finished( successful, results, mContext, mFeedback.get() );

  QgsProcessingAlgorithmDialogBase::algExecuted( successful, results );

  resetGui();
  mFeedback.reset();
}

// ---------------------------------------------------------------------------
// finished — called after algorithm completes
// ---------------------------------------------------------------------------

void SicnuAlgorithmDialog::finished( bool successful, const QVariantMap &result,
                                     QgsProcessingContext &context, QgsProcessingFeedback *feedback )
{
  QgsProcessingAlgorithmDialogBase::finished( successful, result, context, feedback );

  if ( successful )
  {
    if ( feedback && mStartTime > 0 )
    {
      const double elapsed = ( QDateTime::currentMSecsSinceEpoch() - mStartTime ) / 1000.0;
      feedback->pushInfo( tr( "Execution completed in %1 seconds" ).arg( elapsed, 0, 'f', 2 ) );
    }

    if ( feedback )
      feedback->pushFormattedResults( algorithm(), context, result );
  }
  else if ( feedback )
  {
    if ( mStartTime > 0 )
    {
      const double elapsed = ( QDateTime::currentMSecsSinceEpoch() - mStartTime ) / 1000.0;
      feedback->reportError( tr( "Execution failed after %1 seconds" ).arg( elapsed, 0, 'f', 2 ) );
    }
    feedback->reportError( tr( "Algorithm failed." ) );
  }

  if ( mHistoryLogId >= 0 )
  {
    mHistoryDetails[QStringLiteral( "results" )] = result;
    if ( feedback )
      mHistoryDetails[QStringLiteral( "log" )] = feedback->htmlLog();
    QgsGui::historyProviderRegistry()->updateEntry( mHistoryLogId, mHistoryDetails );
  }
}
