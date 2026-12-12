#include "qgsgeoref_shell_window.h"
#include "rs_georef_crs_pick.h"
#include "rs_georef_flowchart_widget.h"
#include <QMainWindow>

#include "shell/rs_session_map_workspace.h"
#include "qgsmaptoolpan.h"
#include "qgsmaptoolzoom.h"
#include "qgsmapcanvas.h"
#include "qgsrectangle.h"

#include <QAction>
#include <QActionGroup>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QKeySequence>
#include <QMenu>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QIcon>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaEnum>
#include <QMetaMethod>
#include <QStringList>
#include <QSet>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QVector>
#include <QWhatsThis>
#include <QWidget>
#include <cmath>
#include <functional>
#include <optional>

namespace
{
  void tipAction( QAction *a, const QString &text )
  {
    if ( !a )
      return;
    a->setToolTip( text );
    a->setStatusTip( text );
    a->setWhatsThis( text );
  }

  void tipWidget( QWidget *w, const QString &text )
  {
    if ( !w )
      return;
    w->setToolTip( text );
    w->setStatusTip( text );
    w->setWhatsThis( text );
  }
}

#include "dialogs/dialog_help_catalog.h"
#include "qgis.h"
#include "qgsapplication.h"
#include "qgscoordinatereferencesystem.h"
#include "qgscoordinatetransformcontext.h"
#include "qgsgcplist.h"
#include "qgsgcplistmodel.h"
#include "qgsgcplistwidget.h"
#include "qgsgcppoint.h"
#include "qgsgeorefdatapoint.h"
#include "qgsgeoreftooladdpoint.h"
#include "qgsgeoreftooldeletepoint.h"
#include "qgsgeoreftoolmovepoint.h"
#include "qgsgeoreftransform.h"
#include "qgscoordinatetransform.h"
#include "qgsmapcanvas.h"
#include "qgsmapcoordsdialog.h"
#include "qgsmaplayerstore.h"
#include "qgisinterface.h"
#include "qgsmaptool.h"
#include "qgsproject.h"
#include "qgsrasterchangecoords.h"
#include "qgsrasterlayer.h"
#include "qgsrectangle.h"
#include "qgstaskmanager.h"
#include "rs_georef_task_list.h"
#include "rs_warp_task.h"

namespace
{
const double *sourceGeoTransformForPath( const QString &path, double *gtStorage )
{
  if ( path.isEmpty() || !gtStorage )
    return nullptr;
  QgsRasterChangeCoords coords;
  coords.loadRaster( path );
  if ( coords.getGeoTransform( gtStorage ) )
    return gtStorage;
  return nullptr;
}
}

QgsGeorefShellWindow::QgsGeorefShellWindow( QgisInterface *iface, QWidget *parent )
  : QMainWindow( parent )
  , mIface( iface )
{
  // ADR 0020 S2: the Georeferencing Session owns the GCP list; any mutation
  // marks the window dirty (unless suppressed during .points load).
  connect( &mGeorefSession, &RsGeoreferencingSession::gcpsChanged, this, [this]() {
    if ( !mSuppressDirtyFromList )
      mGeorefSession.markDirty();
  } );
  // Prefer session map stores (setupSessionMaps); keep legacy store for early paths.
  mLayerStore = new QgsMapLayerStore( this );
}

QgsGeorefShellWindow::~QgsGeorefShellWindow()
{
  // WP-D settle-before-detach (#1389): settle both canvases (own render +
  // registered external jobs) while the session layers are alive, so store
  // destruction can't race a render thread regardless of child order.
  if ( mSrcCanvas )
    mSrcCanvas->stopRenderingAndSettle();
  if ( mDstCanvas )
    mDstCanvas->stopRenderingAndSettle();

  // #1093a: map-coords dialogs own a QgsGeorefDataPoint whose SRC marker lives
  // in mSrcCanvas's scene. QObject tears down children in creation order, so
  // canvases die first and free the marker; the dialog then deletes the data
  // point and double-frees. Close those dialogs here while canvases still live.
  const auto coordDialogs = findChildren<QgsMapCoordsDialog *>();
  for ( QgsMapCoordsDialog *dlg : coordDialogs )
    delete dlg;

  // #650: releases the raw, unparented mPendingGcpPick point object - the
  // destructor used to leak it whenever the window closed while a GCP pick
  // was armed.
  clearPendingGcpPick();
  qDeleteAll( mDataPoints );
  mDataPoints.clear();
  qDeleteAll( mGcpViewPoints );
  mGcpViewPoints.clear();
}

void QgsGeorefShellWindow::setupSessionMaps()
{
  if ( mSrcCanvas && !mSrcSession )
    mSrcSession = new RsSessionMapWorkspace( mSrcCanvas, this );
  if ( mDstCanvas && !mDstSession )
    mDstSession = new RsSessionMapWorkspace( mDstCanvas, this );
}

void QgsGeorefShellWindow::finishCommonSetup( RsGeorefParamsPanel::Profile profile,
                                              const QString &gcpDockObjectName,
                                              const QString &paramDockObjectName )
{
  // Subclass has created canvases; wire session stacks before loading layers.
  setupSessionMaps();

  mGcpDock = new QDockWidget( tr( "GCP Table" ), this );
  mGcpDock->setObjectName( gcpDockObjectName );
  mGcpDock->setAllowedAreas( Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea );
  tipWidget( mGcpDock, SicnuDialogHelp::shortForTool(
               QStringLiteral( "georef_gcp_table" ), tr( "GCP Table" ) ) );
  mGcpDock->setWhatsThis( SicnuDialogHelp::htmlForTool(
                            QStringLiteral( "georef_gcp_table" ), tr( "GCP Table" ) ) );
  mGcpTable = new QgsGCPListWidget( mGcpDock );
  mGcpTable->setGcpsSource( &mGeorefSession );
  tipWidget( mGcpTable, SicnuDialogHelp::shortForTool(
               QStringLiteral( "georef_gcp_table" ), tr( "GCP Table" ) )
             + QLatin1Char( '\n' )
             + tr( "Right-click: locate / enable-disable / edit / delete. Delete removes the row." ) );
  mGcpTable->setWhatsThis( SicnuDialogHelp::htmlForTool(
    QStringLiteral( "georef_gcp_table" ), tr( "GCP Table" ) ) );
  mGcpDock->setWidget( mGcpTable );
  connect( mGcpTable, &QgsGCPListWidget::deleteRowsRequested,
           this, &QgsGeorefShellWindow::deleteGcpRows );
  connect( mGcpTable, &QgsGCPListWidget::zoomToSourceRequested,
           this, &QgsGeorefShellWindow::zoomToGcpSource );
  connect( mGcpTable, &QgsGCPListWidget::zoomToDestRequested,
           this, &QgsGeorefShellWindow::zoomToGcpDest );
  connect( mGcpTable, &QgsGCPListWidget::zoomToBothRequested,
           this, &QgsGeorefShellWindow::zoomToGcpBoth );
  connect( mGcpTable, &QgsGCPListWidget::currentGcpRowChanged,
           this, &QgsGeorefShellWindow::onGcpTableRowChanged );
  addDockWidget( Qt::BottomDockWidgetArea, mGcpDock );

  // Task list dock — Apply/Run enqueues warp jobs here.
  mTaskDock = new QDockWidget( tr( "Correction Task" ), this );
  mTaskDock->setObjectName( gcpDockObjectName + QStringLiteral( "_tasks" ) );
  mTaskDock->setAllowedAreas( Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea );
  tipWidget( mTaskDock, SicnuDialogHelp::shortForTool(
               QStringLiteral( "georef_tasks" ), tr( "Correction Task List" ) ) );
  mTaskDock->setWhatsThis( SicnuDialogHelp::htmlForTool(
                             QStringLiteral( "georef_tasks" ), tr( "Correction Task List" ) ) );
  mTaskList = new RsGeorefTaskList( mTaskDock );
  mTaskList->setObjectName( QStringLiteral( "rsGeorefTaskList" ) );
  mTaskList->setWhatsThis( SicnuDialogHelp::htmlForTool(
    QStringLiteral( "georef_tasks" ), tr( "Correction Task List" ) ) );
  mTaskDock->setWidget( mTaskList );
  addDockWidget( Qt::BottomDockWidgetArea, mTaskDock );
  tabifyDockWidget( mGcpDock, mTaskDock );
  mGcpDock->raise();
  resizeDocks( { mGcpDock, mTaskDock }, { 220, 180 }, Qt::Vertical );

  connect( mTaskList, &RsGeorefTaskList::openOutputRequested, this,
           [this]( const QString &path ) {
             if ( statusBar() )
               statusBar()->showMessage( tr( "Output: %1" ).arg( path ), 5000 );
           } );
  connect( mTaskList, &RsGeorefTaskList::loadOutputRequested, this,
           [this]( const QString &path ) {
             loadWarpOutputToProject( path );
             if ( mFlowchartWidget )
               mFlowchartWidget->setOutputInfo( path, true );
           } );
  connect( mTaskList, &RsGeorefTaskList::cancelTaskRequested, this,
           &QgsGeorefShellWindow::cancelWarpTask );

  mParamDock = new QDockWidget( tr( "Correction Parameters" ), this );
  mParamDock->setObjectName( paramDockObjectName );
  mParamDock->setAllowedAreas( Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea );
  tipWidget( mParamDock, SicnuDialogHelp::shortForTool(
               QStringLiteral( "georef_params" ), tr( "Correction Parameters Panel" ) ) );
  mParamDock->setWhatsThis( SicnuDialogHelp::htmlForTool(
                              QStringLiteral( "georef_params" ), tr( "Correction Parameters Panel" ) ) );
  mParamsPanel = new RsGeorefParamsPanel( mParamDock );
  mParamsPanel->setProfile( profile );
  if ( profile == RsGeorefParamsPanel::Profile::ImageToImage )
    mParamsPanel->setRpcMode( false );
  mParamDock->setWidget( mParamsPanel );
  addDockWidget( Qt::RightDockWidgetArea, mParamDock );

  // Interactive Flowchart panel
  mFlowchartWidget = new RsGeorefFlowchartWidget( this );
  mFlowchartWidget->bindSession( &mGeorefSession );
  mFlowchartDock = new QDockWidget( tr( "Correction Flowchart" ), this );
  mFlowchartDock->setObjectName( QStringLiteral( "rsGeorefFlowchartDock" ) );
  mFlowchartDock->setAllowedAreas( Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea );
  mFlowchartDock->setWidget( mFlowchartWidget );
  addDockWidget( Qt::RightDockWidgetArea, mFlowchartDock );
  tabifyDockWidget( mParamDock, mFlowchartDock );

  resizeDocks( { mParamDock, mFlowchartDock }, { 340, 340 }, Qt::Horizontal );

  // Flowchart interactive signals
  connect( mFlowchartWidget, &RsGeorefFlowchartWidget::openSourceRequested, this,
           &QgsGeorefShellWindow::openSourceFromProjectLayer );
  connect( mFlowchartWidget, &RsGeorefFlowchartWidget::collectGcpsRequested, this, [this]() {
    if ( mAddPointAction )
      mAddPointAction->trigger();
    if ( mGcpDock )
    {
      mGcpDock->show();
      mGcpDock->raise();
    }
  } );
  connect( mFlowchartWidget, &RsGeorefFlowchartWidget::selectModelRequested, this, [this]() {
    if ( mParamDock )
    {
      mParamDock->show();
      mParamDock->raise();
    }
  } );
  connect( mFlowchartWidget, &RsGeorefFlowchartWidget::checkResidualsRequested, this, [this]() {
    if ( mGcpDock )
    {
      mGcpDock->show();
      mGcpDock->raise();
    }
  } );
  connect( mFlowchartWidget, &RsGeorefFlowchartWidget::configWarpRequested, this, [this]() {
    if ( mParamDock )
    {
      mParamDock->show();
      mParamDock->raise();
    }
  } );
  connect( mFlowchartWidget, &RsGeorefFlowchartWidget::executeWarpRequested, this,
           &QgsGeorefShellWindow::applyTransform );
  connect( mFlowchartWidget, &RsGeorefFlowchartWidget::loadResultRequested, this, [this]() {
    if ( mTaskDock )
    {
      mTaskDock->show();
      mTaskDock->raise();
    }
  } );

  connect( &mGeorefSession, &RsGeoreferencingSession::gcpsChanged,
           this, &QgsGeorefShellWindow::onPointsChanged );
  connect( &mGeorefSession, &RsGeoreferencingSession::fitChanged,
           this, &QgsGeorefShellWindow::onSessionFitChanged );
  connect( mParamsPanel, &RsGeorefParamsPanel::transformMethodChanged,
           this, &QgsGeorefShellWindow::onTransformMethodChanged );
  connect( mParamsPanel, &RsGeorefParamsPanel::outputPathChanged, this,
           [this]( const QString & ) { updateApplyEnabled(); } );
  connect( mParamsPanel, &RsGeorefParamsPanel::destCrsChanged,
           this, &QgsGeorefShellWindow::refreshFit );
  connect( mParamsPanel, &RsGeorefParamsPanel::demZOffsetChanged,
           this, &QgsGeorefShellWindow::refreshFit );

  createMapTools();
  wireMapToolActions();

  // Canvas UX: smooth render, wheel zoom, context menus
  for ( QgsMapCanvas *c : { mSrcCanvas, mDstCanvas } )
  {
    if ( !c )
      continue;
    c->enableAntiAliasing( true );
    c->setWheelFactor( 2.0 );
    c->setCachingEnabled( true );
  }
  installCanvasContextMenu( mSrcCanvas, true );
  installCanvasContextMenu( mDstCanvas, false );

  mParamsPanel->setActualGcpCount( 0 );
  onTransformMethodChanged();
  refreshFit();

  mGeorefSession.restoreWindow( this, shellId() );
  applyWorkflowSnapshot( mGeorefSession.restoreWorkflow( shellId() == QLatin1String( "i2i" ) ? 1 : 0 ) );
  mParamsPanel->setProfile( profile );
  if ( profile == RsGeorefParamsPanel::Profile::ImageToImage )
    mParamsPanel->setRpcMode( false );
  onTransformMethodChanged();
  updateToolAvailability();

  addViewMenu();

  // Default tool: pan (browse first, then switch to Add GCP)
  if ( mPanAction )
    mPanAction->setChecked( true );

  connect( &mGeorefSession, &RsGeoreferencingSession::warpFinished, this,
           [this]( long taskCenterId, bool success, const QString &errorMessage,
                   const QString &outputPath ) {
             Q_UNUSED( taskCenterId );
             // Single in-flight warp (Apply is gated while one runs); the
             // session owns the Task Center id, the shell owns the task-list row.
             if ( mActiveWarpTaskListId < 0 )
               return;
             const int listId = mActiveWarpTaskListId;
             mActiveWarpTaskListId = -1;
             mWarpInProgress = false;
             updateApplyEnabled();

             if ( mFlowchartWidget )
               mFlowchartWidget->setWarpExecutionInfo( false, success ? tr( "Correction finished" )
                                                                      : tr( "Correction failed or was cancelled" ) );
             if ( success )
             {
               if ( mTaskList )
                 mTaskList->finishSuccess( listId, 0, 0 );
               statusBar()->showMessage(
                 tr( "Task #%1 finished: %2 — double-click to load into the main project" )
                   .arg( listId )
                   .arg( QFileInfo( outputPath ).fileName() ),
                 6000 );
             }
             else if ( errorMessage.contains( QStringLiteral( "ancel" ), Qt::CaseInsensitive ) )
             {
               if ( mTaskList )
                 mTaskList->finishCancelled( listId, 0 );
               statusBar()->showMessage( tr( "Task #%1 cancelled" ).arg( listId ), 4000 );
             }
             else
             {
               if ( mTaskList )
                 mTaskList->finishFailed( listId, errorMessage, 0 );
               statusBar()->showMessage(
                 tr( "Task #%1 failed: %2" ).arg( listId ).arg( errorMessage ), 6000 );
             }
           } );
}

void QgsGeorefShellWindow::setupStatusBar( const QString &coordObj, const QString &crsObj, const QString &rmsObj )
{
  mCoordLabel = new QLabel( tr( "—" ), this );
  mCoordLabel->setObjectName( coordObj );
  tipWidget( mCoordLabel, tr( "Tips and coordinate information." ) );
  mCrsLabel = new QLabel( tr( "CRS: —" ), this );
  mCrsLabel->setObjectName( crsObj );
  tipWidget( mCrsLabel, tr( "Summary of the relevant coordinate systems." ) );
  mRmsLabel = new QLabel( tr( "RMS: —" ), this );
  mRmsLabel->setObjectName( rmsObj );
  tipWidget( mRmsLabel, tr( "Total RMS of the current fit. Shows — when points are insufficient or not fitted." ) );
  statusBar()->addWidget( mCoordLabel, 1 );
  statusBar()->addPermanentWidget( mCrsLabel );
  statusBar()->addPermanentWidget( mRmsLabel );
  statusBar()->showMessage( tr( "Ready — open a source image, pick GCPs, set the output and press 'Run'" ), 8000 );
}

QWidget *QgsGeorefShellWindow::makeCanvasPanel( QgsMapCanvas *canvas,
                                                QLabel **labelOut,
                                                const QString &roleTitle,
                                                const QString &panelObjectName,
                                                const QString &labelObjectName )
{
  auto *panel = new QWidget( this );
  panel->setObjectName( panelObjectName );
  auto *layout = new QVBoxLayout( panel );
  layout->setContentsMargins( 0, 0, 0, 0 );
  layout->setSpacing( 0 );

  auto *caption = new QLabel( roleTitle + QStringLiteral( ": —" ), panel );
  caption->setObjectName( labelObjectName );
  caption->setMargin( 4 );
  caption->setWordWrap( false );
  caption->setTextInteractionFlags( Qt::TextSelectableByMouse );
  QFont f = caption->font();
  f.setBold( true );
  f.setPointSize( (std::max)( 9, f.pointSize() ) );
  caption->setFont( f );
  caption->setProperty( "rsSurface", QStringLiteral( "caption" ) );
  tipWidget( caption, tr(
    "Layer / file name of the current canvas. Hover to see the full path.")  );

  layout->addWidget( caption );
  layout->addWidget( canvas, 1 );

  if ( labelOut )
    *labelOut = caption;
  return panel;
}

void QgsGeorefShellWindow::updateSourceLayerCaption()
{
  if ( !mSrcLayerLabel )
    return;

  QString name;
  QString path = mSourceRasterPath;
  if ( mSrcRaster && mSrcRaster->isValid() )
  {
    name = mSrcRaster->name();
    if ( path.isEmpty() )
      path = mSrcRaster->source();
  }
  else if ( !path.isEmpty() )
  {
    name = QFileInfo( path ).fileName();
  }

  if ( name.isEmpty() )
  {
    mSrcLayerLabel->setText( tr( "Source (Warp): —" ) );
    mSrcLayerLabel->setToolTip( tr( "No source image (to be corrected / Warp) open yet. File → Open source raster..." ) );
    return;
  }

  mSrcLayerLabel->setText( tr( "Source (Warp): %1" ).arg( name ) );
  mSrcLayerLabel->setToolTip(
    tr( "Source image (to be corrected / Warp)\nLayer: %1\nPath: %2" )
      .arg( name, path.isEmpty() ? tr( "—" ) : path ) );
}

void QgsGeorefShellWindow::updateDestLayerCaption( const QString &displayName,
                                                   const QString &fullPathOrTip )
{
  if ( !mDstLayerLabel )
    return;

  if ( displayName.isEmpty() )
  {
    mDstLayerLabel->setText( tr( "Base: —" ) );
    mDstLayerLabel->setToolTip( tr( "No base (reference image or map layer) has been set yet." ) );
    return;
  }

  mDstLayerLabel->setText( tr( "Base: %1" ).arg( displayName ) );
  if ( !fullPathOrTip.isEmpty() )
    mDstLayerLabel->setToolTip( fullPathOrTip );
  else
    mDstLayerLabel->setToolTip( tr( "Base / reference layer: %1" ).arg( displayName ) );
}

QMenu *QgsGeorefShellWindow::createFileMenu()
{
  auto *fileMenu = menuBar()->addMenu( tr( "&File" ) );
  mOpenSourceFileAction = fileMenu->addAction(
    QIcon( QStringLiteral( ":/icons/o_en" ) ),
    tr( "Open Source Image from File..." ),
    this, &QgsGeorefShellWindow::openSourceRaster );
  tipAction( mOpenSourceFileAction, tr(
    "Opens the source image to correct (SRC / Warp) from a file. Shown on the source canvas; the path is used to write the warp.")  );
  mOpenSourceLayerAction = fileMenu->addAction(
    QIcon( QStringLiteral( ":/icons/r_ster" ) ),
    tr( "Open Source Image from Project Layer..." ),
    this, &QgsGeorefShellWindow::openSourceFromProjectLayer );
  tipAction( mOpenSourceLayerAction, tr(
    "Chooses a raster from the main project layer list as the source image (Warp); no file picker needed.")  );
  return fileMenu;
}

void QgsGeorefShellWindow::addStandardMenuBar()
{
  // View menu is filled by addViewMenu() after toolbar actions exist.
  menuBar()->addMenu( tr( "&Settings" ) );
  auto *helpMenu = menuBar()->addMenu( tr( "&Help" ) );
  auto *about = helpMenu->addAction( tr( "About This Window..." ), this, [this]() {
    QMessageBox::information( this, tr( "Geometric Correction Help" ), windowHelpText() );
  } );
  tipAction( about, tr( "Shows this window's workflow and panel explanations." ) );
  auto *whats = helpMenu->addAction( tr( "What's This? (Shift+F1)" ), this, [this]() {
    QWhatsThis::enterWhatsThisMode();
  } );
  tipAction( whats, tr( "Enter 'What's This?' mode, then click a widget for its explanation." ) );
}

QString QgsGeorefShellWindow::windowHelpText() const
{
  return tr(
    "<b>Image Registration / Geometric Correction</b><br><br>"
    "1. Open the source image (File)<br>"
    "2. Collect GCPs on the SRC and target canvases<br>"
    "3. Set the transform method, target CRS and output path on the right<br>"
    "4. Check residuals; once point counts and the method are satisfied, press 'Run' on the toolbar<br>"
    "5. Track progress under 'Correction Task'; double-click a finished task to load its result<br><br>"
    "Tip: hover over tool buttons or parameter widgets for detailed explanations." );
}

QActionGroup *QgsGeorefShellWindow::mapToolActionGroup()
{
  if ( !mMapToolActionGroup )
  {
    mMapToolActionGroup = new QActionGroup( this );
    mMapToolActionGroup->setExclusive( true );
  }
  return mMapToolActionGroup;
}

void QgsGeorefShellWindow::addCanvasNavigationActions( QToolBar *bar, const QString &objectNamePrefix )
{
  if ( !bar )
    return;

  QActionGroup *group = mapToolActionGroup();

  mPanAction = bar->addAction( QIcon( QStringLiteral( ":/icons/p_n" ) ), tr( "Pan" ) );
  mPanAction->setObjectName( objectNamePrefix + QStringLiteral( "PanAction" ) );
  mPanAction->setCheckable( true );
  mPanAction->setShortcut( QKeySequence( Qt::Key_Space ) );
  mPanAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mPanAction, tr(
    "Pan (Space): drag to browse the source and reference / map canvases. Mutually exclusive with the point-adding tools.")  );
  group->addAction( mPanAction );
  addAction( mPanAction );

  mZoomInAction = bar->addAction( QIcon( QStringLiteral( ":/icons/zoo_in" ) ), tr( "Zoom In" ) );
  mZoomInAction->setObjectName( objectNamePrefix + QStringLiteral( "ZoomInAction" ) );
  mZoomInAction->setCheckable( true );
  mZoomInAction->setShortcut( QKeySequence::ZoomIn );
  mZoomInAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mZoomInAction, tr(
    "Zoom in (Ctrl++): drag a rectangle or click. Works on both canvases; the wheel zooms too.")  );
  group->addAction( mZoomInAction );
  addAction( mZoomInAction );

  mZoomOutAction = bar->addAction( QIcon( QStringLiteral( ":/icons/zoo_out" ) ), tr( "Zoom Out" ) );
  mZoomOutAction->setObjectName( objectNamePrefix + QStringLiteral( "ZoomOutAction" ) );
  mZoomOutAction->setCheckable( true );
  mZoomOutAction->setShortcut( QKeySequence::ZoomOut );
  mZoomOutAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mZoomOutAction, tr(
    "Zoom out (Ctrl+-): drag a rectangle or click. Works on both canvases.")  );
  group->addAction( mZoomOutAction );
  addAction( mZoomOutAction );

  bar->addSeparator();

  mFitSrcAction = bar->addAction(
    QIcon( QStringLiteral( ":/icons/full_extent" ) ), tr( "Fit Source" ),
    this, &QgsGeorefShellWindow::fitSourceExtent );
  mFitSrcAction->setObjectName( objectNamePrefix + QStringLiteral( "FitSrcAction" ) );
  mFitSrcAction->setShortcut( QKeySequence( QStringLiteral( "F" ) ) );
  mFitSrcAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mFitSrcAction, tr(
    "Fit source (F): zooms the source image canvas to full extent.")  );
  addAction( mFitSrcAction );

  const QString fitDstLabel = ( shellId() == QLatin1String( "i2i" ) )
                                ? tr( "Fit Reference" )
                                : tr( "Fit Map" );
  mFitDstAction = bar->addAction(
    QIcon( QStringLiteral( ":/icons/full_extent" ) ), fitDstLabel,
    this, &QgsGeorefShellWindow::fitDestExtent );
  mFitDstAction->setObjectName( objectNamePrefix + QStringLiteral( "FitDstAction" ) );
  mFitDstAction->setShortcut( QKeySequence( QStringLiteral( "Shift+F" ) ) );
  mFitDstAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mFitDstAction, tr(
    "Fit reference / map (Shift+F): zooms the target canvas to full extent.")  );
  addAction( mFitDstAction );

  mFitBothAction = bar->addAction(
    QIcon( QStringLiteral( ":/icons/full_extent" ) ), tr( "Fit Both" ),
    this, &QgsGeorefShellWindow::fitBothExtents );
  mFitBothAction->setObjectName( objectNamePrefix + QStringLiteral( "FitBothAction" ) );
  mFitBothAction->setShortcut( QKeySequence( QStringLiteral( "Ctrl+Shift+F" ) ) );
  mFitBothAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mFitBothAction, tr(
    "Fit both (Ctrl+Shift+F): zooms the source and target canvases to full extent.")  );
  addAction( mFitBothAction );

  bar->addSeparator();

  mZoomPrevAction = bar->addAction(
    QIcon( QStringLiteral( ":/icons/refresh_view" ) ), tr( "Previous Extent" ),
    this, &QgsGeorefShellWindow::zoomPreviousBoth );
  mZoomPrevAction->setObjectName( objectNamePrefix + QStringLiteral( "ZoomPrevAction" ) );
  mZoomPrevAction->setShortcut( QKeySequence( QStringLiteral( "Alt+Left" ) ) );
  mZoomPrevAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mZoomPrevAction, tr(
    "Previous extent (Alt+←): both canvases go back to the previous view extent.")  );
  addAction( mZoomPrevAction );

  mZoomNextAction = bar->addAction(
    QIcon( QStringLiteral( ":/icons/refresh_view" ) ), tr( "Next Extent" ),
    this, &QgsGeorefShellWindow::zoomNextBoth );
  mZoomNextAction->setObjectName( objectNamePrefix + QStringLiteral( "ZoomNextAction" ) );
  mZoomNextAction->setShortcut( QKeySequence( QStringLiteral( "Alt+Right" ) ) );
  mZoomNextAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mZoomNextAction, tr(
    "Next extent (Alt+→): both canvases advance to the next view extent.")  );
  addAction( mZoomNextAction );
}

void QgsGeorefShellWindow::addGcpEditActions( QToolBar *bar, const QString &objectNamePrefix )
{
  if ( !bar )
    return;

  const QIcon ic( QStringLiteral( ":/icons/r_ster_calc" ) );
  const QIcon icSelect( QStringLiteral( ":/icons/select" ) );
  const QIcon icMove( QStringLiteral( ":/icons/mActionMoveFeature" ) );
  const QIcon icDel( QStringLiteral( ":/icons/mActionDeleteSelectedFeatures" ) );
  tipWidget( bar, tr( "Registration toolbar: navigation, add / move / delete GCPs, import/export control points, run correction." ) );

  mAddPointAction = bar->addAction( icSelect.isNull() ? ic : icSelect, tr( "Add Control Point" ) );
  mAddPointAction->setObjectName( objectNamePrefix + QStringLiteral( "AddPointAction" ) );
  mAddPointAction->setCheckable( true );
  mAddPointAction->setShortcut( QKeySequence( QStringLiteral( "A" ) ) );
  mAddPointAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mAddPointAction, tr(
    "Add control point (A):\n"
    "1. Click the source point on the source image (SRC)\n"
    "2. Click the conjugate target point on the reference / map\n"
    "Right-click cancels an unfinished source point. Points should be evenly spread.")  );
  addAction( mAddPointAction );

  mMovePointAction = bar->addAction( icMove.isNull() ? ic : icMove, tr( "Move Control Point" ) );
  mMovePointAction->setObjectName( objectNamePrefix + QStringLiteral( "MovePointAction" ) );
  mMovePointAction->setCheckable( true );
  mMovePointAction->setShortcut( QKeySequence( QStringLiteral( "M" ) ) );
  mMovePointAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mMovePointAction, tr(
    "Move control point (M): drag an existing GCP marker to fine-tune; residuals recompute automatically.")  );
  addAction( mMovePointAction );

  mDeletePointAction = bar->addAction( icDel.isNull() ? ic : icDel, tr( "Delete Control Point" ) );
  mDeletePointAction->setObjectName( objectNamePrefix + QStringLiteral( "DeletePointAction" ) );
  mDeletePointAction->setCheckable( true );
  mDeletePointAction->setShortcut( QKeySequence( QStringLiteral( "D" ) ) );
  mDeletePointAction->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  tipAction( mDeletePointAction, tr(
    "Delete control point (D): click a marker to delete it, or delete the row in the GCP table.")  );
  addAction( mDeletePointAction );

  QActionGroup *group = mapToolActionGroup();
  group->addAction( mAddPointAction );
  group->addAction( mMovePointAction );
  group->addAction( mDeletePointAction );

  mLoadGcpAction = bar->addAction( QIcon( QStringLiteral( ":/icons/o_en" ) ), tr( "Load Control Points" ),
                                   this, &QgsGeorefShellWindow::loadPoints );
  tipAction( mLoadGcpAction, tr( "Load control points from a .points / .gcp file." ) );
  mSaveGcpAction = bar->addAction( QIcon( QStringLiteral( ":/icons/s_ve" ) ), tr( "Export Control Points" ),
                                   this, &QgsGeorefShellWindow::savePoints );
  tipAction( mSaveGcpAction, tr( "Exports control points as a .points file." ) );
}

void QgsGeorefShellWindow::addApplyAction( QToolBar *bar, const QString &objectName )
{
  if ( !bar )
    return;

  auto *spacer = new QWidget( this );
  spacer->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );
  bar->addWidget( spacer );

  mApplyAction = bar->addAction(
    QIcon( QStringLiteral( ":/icons/quick_run" ) ),
    tr( "Run" ), this, &QgsGeorefShellWindow::applyTransform );
  mApplyAction->setObjectName( objectName );
  tipAction( mApplyAction, tr(
    "Runs the geometric correction: after validating GCPs / the output path, the task joins the 'Correction Task' list and the warp executes in the background.\n"
    "Multiple runs create multiple tasks; running ones can be cancelled in the task list.")  );
  mApplyAction->setEnabled( false );
}

void QgsGeorefShellWindow::createMapTools()
{
  if ( !mSrcCanvas )
    return;

  // Dual-canvas GCP (I2I): SRC → source, REF → destination.
  // Map-coords dialog mode (I2M): only SRC tools; destination via table or main map.
  // IMPORTANT: do NOT setAction() on dual-canvas add tools (shared QAction race).
  mAddPointTool = new QgsGeorefToolAddPoint( mSrcCanvas );
  mAddPointTool->setParent( this );
  connect( mAddPointTool, &QgsGeorefToolAddPoint::pointPicked,
           this, &QgsGeorefShellWindow::onSourcePointPicked );
  connect( mAddPointTool, &QgsGeorefToolAddPoint::canceled, this, [this]() {
    if ( !mHasPendingSource )
      return;
    clearPendingGcpPick();
    if ( statusBar() )
      statusBar()->showMessage( tr( "Cancelled the unfinished source point" ), 3000 );
  } );

  if ( mDstCanvas && !usesMapCoordsDialogForGcp() )
  {
    mAddPointToolDst = new QgsGeorefToolAddPoint( mDstCanvas );
    mAddPointToolDst->setParent( this );
    connect( mAddPointToolDst, &QgsGeorefToolAddPoint::pointPicked,
             this, &QgsGeorefShellWindow::onDestPointPicked );
    connect( mAddPointToolDst, &QgsGeorefToolAddPoint::canceled, this, [this]() {
      if ( !mHasPendingSource )
        return;
      clearPendingGcpPick();
      if ( statusBar() )
        statusBar()->showMessage( tr( "Cancelled the unfinished source point" ), 3000 );
    } );
  }

  mToolMoveSrc = new QgsGeorefToolMovePoint( mSrcCanvas );
  mToolMoveSrc->setParent( this );
  connect( mToolMoveSrc, &QgsGeorefToolMovePoint::pointBeginMove, this, &QgsGeorefShellWindow::selectPoint );
  connect( mToolMoveSrc, &QgsGeorefToolMovePoint::pointMoving, this, &QgsGeorefShellWindow::movePoint );
  connect( mToolMoveSrc, &QgsGeorefToolMovePoint::pointEndMove, this, &QgsGeorefShellWindow::releasePoint );
  connect( mToolMoveSrc, &QgsGeorefToolMovePoint::pointCancelMove, this, &QgsGeorefShellWindow::cancelPoint );

  if ( mDstCanvas )
  {
    mToolMoveDst = new QgsGeorefToolMovePoint( mDstCanvas );
    mToolMoveDst->setParent( this );
    connect( mToolMoveDst, &QgsGeorefToolMovePoint::pointBeginMove, this, &QgsGeorefShellWindow::selectPoint );
    connect( mToolMoveDst, &QgsGeorefToolMovePoint::pointMoving, this, &QgsGeorefShellWindow::movePoint );
    connect( mToolMoveDst, &QgsGeorefToolMovePoint::pointEndMove, this, &QgsGeorefShellWindow::releasePoint );
    connect( mToolMoveDst, &QgsGeorefToolMovePoint::pointCancelMove, this, &QgsGeorefShellWindow::cancelPoint );
  }

  const auto clearMoveHover = [this]() {
    mMovingPoint = nullptr;
    if ( mHoveredPoint )
    {
      mHoveredPoint->setHovered( false );
      mHoveredPoint = nullptr;
    }
  };
  connect( mToolMoveSrc, &QgsMapTool::deactivated, this, clearMoveHover );
  if ( mToolMoveDst )
    connect( mToolMoveDst, &QgsMapTool::deactivated, this, clearMoveHover );

  mToolDeleteSrc = new QgsGeorefToolDeletePoint( mSrcCanvas );
  mToolDeleteSrc->setParent( this );
  connect( mToolDeleteSrc, &QgsGeorefToolDeletePoint::deletePoint, this, &QgsGeorefShellWindow::deletePointAt );
  connect( mToolDeleteSrc, &QgsGeorefToolDeletePoint::hoverPoint, this, &QgsGeorefShellWindow::hoverPoint );

  if ( mDstCanvas )
  {
    mToolDeleteDst = new QgsGeorefToolDeletePoint( mDstCanvas );
    mToolDeleteDst->setParent( this );
    connect( mToolDeleteDst, &QgsGeorefToolDeletePoint::deletePoint, this, &QgsGeorefShellWindow::deletePointAt );
    connect( mToolDeleteDst, &QgsGeorefToolDeletePoint::hoverPoint, this, &QgsGeorefShellWindow::hoverPoint );
  }

  const auto clearDeleteHover = [this]() {
    if ( mHoveredPoint )
    {
      mHoveredPoint->setHovered( false );
      mHoveredPoint = nullptr;
    }
  };
  connect( mToolDeleteSrc, &QgsMapTool::deactivated, this, clearDeleteHover );
  if ( mToolDeleteDst )
    connect( mToolDeleteDst, &QgsMapTool::deactivated, this, clearDeleteHover );

  // Navigation tools (SRC always; dest only when dual-canvas)
  mPanSrc = new QgsMapToolPan( mSrcCanvas );
  mPanSrc->setParent( this );
  mZoomInSrc = new QgsMapToolZoom( mSrcCanvas, false /* zoom in */ );
  mZoomInSrc->setParent( this );
  mZoomOutSrc = new QgsMapToolZoom( mSrcCanvas, true /* zoom out */ );
  mZoomOutSrc->setParent( this );

  if ( mDstCanvas )
  {
    mPanDst = new QgsMapToolPan( mDstCanvas );
    mPanDst->setParent( this );
    mZoomInDst = new QgsMapToolZoom( mDstCanvas, false );
    mZoomInDst->setParent( this );
    mZoomOutDst = new QgsMapToolZoom( mDstCanvas, true );
    mZoomOutDst->setParent( this );
  }
}

void QgsGeorefShellWindow::rearmAddPointTools()
{
  if ( !mAddPointAction || !mAddPointAction->isChecked() )
    return;
  if ( mSrcCanvas && mAddPointTool )
    mSrcCanvas->setMapTool( mAddPointTool );
  if ( mDstCanvas && mAddPointToolDst )
    mDstCanvas->setMapTool( mAddPointToolDst );
}

std::optional<QgsPointXY> QgsGeorefShellWindow::mapPickToLayerCrs( QgsMapCanvas *canvas, QgsRasterLayer *layer,
                                                                    const QgsPointXY &canvasMapPt ) const
{
  if ( !canvas || !layer || !layer->isValid() )
    return std::nullopt;

  const QgsCoordinateReferenceSystem canvasCrs = canvas->mapSettings().destinationCrs();
  const QgsCoordinateReferenceSystem layerCrs = layer->crs();
  return rsGeorefTransformPickBetweenCrs(
    canvasCrs, layerCrs,
    QgsProject::instance() ? QgsProject::instance()->transformContext()
                           : QgsCoordinateTransformContext(),
    canvasMapPt );
}

void QgsGeorefShellWindow::updateGcpTableRasterPaths()
{
  if ( !mGcpTable || !mGcpTable->gcpModel() )
    return;
  // ADR 0020 S3: the GCP table model is presentation-only. The GDAL
  // geotransform reads happen here in the shell and are injected into the
  // model as plain pixel-converter callables.
  std::function<QgsPointXY( const QgsPointXY & )> srcToPixel;
  std::function<QgsPointXY( const QgsPointXY & )> dstToPixel;
  if ( !mSourceRasterPath.isEmpty() )
  {
    QgsRasterChangeCoords srcCoords;
    srcCoords.loadRaster( mSourceRasterPath );
    if ( srcCoords.hasExistingGeoreference() )
      srcToPixel = [srcCoords]( const QgsPointXY &p ) { return srcCoords.toColumnLine( p ); };
  }
  if ( !mDestRasterPath.isEmpty() )
  {
    QgsRasterChangeCoords dstCoords;
    dstCoords.loadRaster( mDestRasterPath );
    if ( dstCoords.hasExistingGeoreference() )
      dstToPixel = [dstCoords]( const QgsPointXY &p ) { return dstCoords.toColumnLine( p ); };
  }
  mGcpTable->gcpModel()->setPixelConverters( srcToPixel, dstToPixel );
}

void QgsGeorefShellWindow::wireMapToolActions()
{
  if ( mAddPointAction )
  {
    connect( mAddPointAction, &QAction::toggled, this, [this]( bool on ) {
      if ( !on )
      {
        clearPendingGcpPick();
        if ( mSrcCanvas && mAddPointTool && mSrcCanvas->mapTool() == mAddPointTool )
          mSrcCanvas->unsetMapTool( mAddPointTool );
        if ( mDstCanvas && mAddPointToolDst && mDstCanvas->mapTool() == mAddPointToolDst )
          mDstCanvas->unsetMapTool( mAddPointToolDst );
        return;
      }
      rearmAddPointTools();
      if ( statusBar() )
      {
        if ( usesMapCoordsDialogForGcp() )
          statusBar()->showMessage(
            tr( "Add a GCP: click an image point on the source image, then enter map coordinates in the dialog or pick them from the main window map" ), 8000 );
        else
          statusBar()->showMessage(
            tr( "Add a GCP: click the source point on the source canvas, then the same location on the reference image (right-click to cancel)" ), 8000 );
      }
    } );
  }
  if ( mMovePointAction )
  {
    connect( mMovePointAction, &QAction::toggled, this, [this]( bool on ) {
      if ( !on )
        return;
      clearPendingGcpPick();
      if ( mSrcCanvas )
        mSrcCanvas->setMapTool( mToolMoveSrc );
      if ( mDstCanvas )
        mDstCanvas->setMapTool( mToolMoveDst );
    } );
  }
  if ( mDeletePointAction )
  {
    connect( mDeletePointAction, &QAction::toggled, this, [this]( bool on ) {
      if ( !on )
        return;
      clearPendingGcpPick();
      if ( mSrcCanvas )
        mSrcCanvas->setMapTool( mToolDeleteSrc );
      if ( mDstCanvas )
        mDstCanvas->setMapTool( mToolDeleteDst );
    } );
  }
  if ( mPanAction )
  {
    connect( mPanAction, &QAction::toggled, this, [this]( bool on ) {
      if ( !on )
        return;
      clearPendingGcpPick();
      if ( mSrcCanvas && mPanSrc )
        mSrcCanvas->setMapTool( mPanSrc );
      if ( mDstCanvas && mPanDst )
        mDstCanvas->setMapTool( mPanDst );
      if ( statusBar() )
        statusBar()->showMessage( tr( "Pan: drag the canvas to browse. Both canvases are active." ), 4000 );
    } );
  }
  if ( mZoomInAction )
  {
    connect( mZoomInAction, &QAction::toggled, this, [this]( bool on ) {
      if ( !on )
        return;
      clearPendingGcpPick();
      if ( mSrcCanvas && mZoomInSrc )
        mSrcCanvas->setMapTool( mZoomInSrc );
      if ( mDstCanvas && mZoomInDst )
        mDstCanvas->setMapTool( mZoomInDst );
      if ( statusBar() )
        statusBar()->showMessage( tr( "Zoom in: click or drag a rectangle." ), 4000 );
    } );
  }
  if ( mZoomOutAction )
  {
    connect( mZoomOutAction, &QAction::toggled, this, [this]( bool on ) {
      if ( !on )
        return;
      clearPendingGcpPick();
      if ( mSrcCanvas && mZoomOutSrc )
        mSrcCanvas->setMapTool( mZoomOutSrc );
      if ( mDstCanvas && mZoomOutDst )
        mDstCanvas->setMapTool( mZoomOutDst );
      if ( statusBar() )
        statusBar()->showMessage( tr( "Zoom out: click or drag a rectangle." ), 4000 );
    } );
  }
}

void QgsGeorefShellWindow::fitSourceExtent()
{
  if ( !mSrcCanvas )
    return;
  if ( mSrcRaster && mSrcRaster->isValid() )
  {
    QgsRectangle e = mSrcRaster->extent();
    e.scale( 1.02 ); // slight margin
    mSrcCanvas->setExtent( e );
    mSrcCanvas->refresh();
  }
  else
  {
    mSrcCanvas->zoomToFullExtent();
  }
  if ( statusBar() )
    statusBar()->showMessage( tr( "Source canvas zoomed to full extent" ), 2500 );
}

void QgsGeorefShellWindow::fitDestExtent()
{
  if ( !mDstCanvas )
    return;
  if ( mDstRaster && mDstRaster->isValid() )
  {
    QgsRectangle e = mDstRaster->extent();
    e.scale( 1.02 );
    mDstCanvas->setExtent( e );
    mDstCanvas->refresh();
  }
  else
  {
    // I2M: full extent of currently set map layers
    mDstCanvas->zoomToFullExtent();
  }
  if ( statusBar() )
    statusBar()->showMessage(
      ( shellId() == QLatin1String( "i2i" ) )
        ? tr( "Reference canvas zoomed to full extent" )
        : tr( "Map canvas zoomed to full extent" ),
      2500 );
}

void QgsGeorefShellWindow::fitBothExtents()
{
  fitSourceExtent();
  fitDestExtent();
}

void QgsGeorefShellWindow::zoomSourceIn()
{
  if ( mSrcCanvas )
    mSrcCanvas->zoomIn();
}

void QgsGeorefShellWindow::zoomSourceOut()
{
  if ( mSrcCanvas )
    mSrcCanvas->zoomOut();
}

void QgsGeorefShellWindow::zoomPreviousSource()
{
  if ( mSrcCanvas )
    mSrcCanvas->zoomToPreviousExtent();
}

void QgsGeorefShellWindow::zoomNextSource()
{
  if ( mSrcCanvas )
    mSrcCanvas->zoomToNextExtent();
}

void QgsGeorefShellWindow::zoomPreviousDest()
{
  if ( mDstCanvas )
    mDstCanvas->zoomToPreviousExtent();
}

void QgsGeorefShellWindow::zoomNextDest()
{
  if ( mDstCanvas )
    mDstCanvas->zoomToNextExtent();
}

void QgsGeorefShellWindow::zoomPreviousBoth()
{
  zoomPreviousSource();
  zoomPreviousDest();
  if ( statusBar() )
    statusBar()->showMessage( tr( "Returned to the previous view extent" ), 2000 );
}

void QgsGeorefShellWindow::zoomNextBoth()
{
  zoomNextSource();
  zoomNextDest();
  if ( statusBar() )
    statusBar()->showMessage( tr( "Advanced to the next view extent" ), 2000 );
}

void QgsGeorefShellWindow::addViewMenu()
{
  // Insert View before Settings/Help if present
  QMenu *viewMenu = nullptr;
  for ( QAction *a : menuBar()->actions() )
  {
    if ( a->menu() && a->text().contains( tr( "View" ) ) )
    {
      viewMenu = a->menu();
      break;
    }
  }
  if ( !viewMenu )
    viewMenu = menuBar()->addMenu( tr( "&View" ) );
  viewMenu->clear();
  viewMenu->setToolTipsVisible( true );
  if ( mPanAction )
    viewMenu->addAction( mPanAction );
  if ( mZoomInAction )
    viewMenu->addAction( mZoomInAction );
  if ( mZoomOutAction )
    viewMenu->addAction( mZoomOutAction );
  viewMenu->addSeparator();
  if ( mFitSrcAction )
    viewMenu->addAction( mFitSrcAction );
  if ( mFitDstAction )
    viewMenu->addAction( mFitDstAction );
  if ( mFitBothAction )
    viewMenu->addAction( mFitBothAction );
  viewMenu->addSeparator();
  if ( mZoomPrevAction )
    viewMenu->addAction( mZoomPrevAction );
  if ( mZoomNextAction )
    viewMenu->addAction( mZoomNextAction );

  // One-shot zoom steps (both canvases)
  auto *zin = viewMenu->addAction( tr( "Zoom In One Level" ), this, [this]() {
    zoomSourceIn();
    zoomDestIn();
  } );
  zin->setShortcut( QKeySequence( QStringLiteral( "+" ) ) );
  zin->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  addAction( zin );
  auto *zout = viewMenu->addAction( tr( "Zoom Out One Level" ), this, [this]() {
    zoomSourceOut();
    zoomDestOut();
  } );
  zout->setShortcut( QKeySequence( QStringLiteral( "-" ) ) );
  zout->setShortcutContext( Qt::WidgetWithChildrenShortcut );
  addAction( zout );
}

void QgsGeorefShellWindow::installCanvasContextMenu( QgsMapCanvas *canvas, bool isSource )
{
  if ( !canvas )
    return;

  canvas->setContextMenuPolicy( Qt::CustomContextMenu );
  connect( canvas, &QWidget::customContextMenuRequested, this,
           [this, canvas, isSource]( const QPoint &pos ) {
             // Don't steal right-click while placing GCP (cancel pending) or delete mode
             if ( mAddPointAction && mAddPointAction->isChecked() )
               return;
             if ( mDeletePointAction && mDeletePointAction->isChecked() )
               return;

             QMenu menu( canvas );
             if ( isSource )
             {
               menu.addAction( tr( "Zoom Source to Full Extent" ), this, &QgsGeorefShellWindow::fitSourceExtent );
               menu.addAction( tr( "Zoom In One Level" ), this, &QgsGeorefShellWindow::zoomSourceIn );
               menu.addAction( tr( "Zoom Out One Level" ), this, &QgsGeorefShellWindow::zoomSourceOut );
               menu.addSeparator();
               menu.addAction( tr( "Previous Extent" ), this, &QgsGeorefShellWindow::zoomPreviousSource );
               menu.addAction( tr( "Next Extent" ), this, &QgsGeorefShellWindow::zoomNextSource );
             }
             else
             {
               menu.addAction( shellId() == QLatin1String( "i2i" )
                                 ? tr( "Zoom Reference to Full Extent" )
                                 : tr( "Zoom Map to Full Extent" ),
                               this, &QgsGeorefShellWindow::fitDestExtent );
               menu.addAction( tr( "Zoom In One Level" ), this, &QgsGeorefShellWindow::zoomDestIn );
               menu.addAction( tr( "Zoom Out One Level" ), this, &QgsGeorefShellWindow::zoomDestOut );
               menu.addSeparator();
               menu.addAction( tr( "Previous Extent" ), this, &QgsGeorefShellWindow::zoomPreviousDest );
               menu.addAction( tr( "Next Extent" ), this, &QgsGeorefShellWindow::zoomNextDest );
             }
             menu.addSeparator();
             menu.addAction( tr( "Fit Both" ), this, &QgsGeorefShellWindow::fitBothExtents );
             if ( mPanAction )
               menu.addAction( mPanAction );
             menu.exec( canvas->mapToGlobal( pos ) );
           } );
}

void QgsGeorefShellWindow::zoomDestIn()
{
  if ( mDstCanvas )
    mDstCanvas->zoomIn();
}

void QgsGeorefShellWindow::zoomDestOut()
{
  if ( mDstCanvas )
    mDstCanvas->zoomOut();
}

void QgsGeorefShellWindow::onTransformMethodChanged()
{
  onTransformMethodChangedExtra();
  if ( mFlowchartWidget && mParamsPanel )
  {
    mFlowchartWidget->setModelInfo(
      QgsGcpTransformerInterface::methodToString( mParamsPanel->transformMethod() ),
      QgsGeorefTransform::minimumGcpCountFor( mParamsPanel->transformMethod() ) );
  }
  refreshFit();
}

void QgsGeorefShellWindow::onPointsChanged()
{
  // Session is the sole owner of the GCP list — reconcile view rows/markers.
  const QVector<QgsGcpPoint> &gcps = mGeorefSession.gcps();

  if ( mFlowchartWidget )
  {
    const int enabled = QgsGeorefTransform::enabledGcpCount( gcps );
    mFlowchartWidget->setGcpInfo( gcps.size(), enabled );
  }

  if ( mSaveGcpAction )
    mSaveGcpAction->setEnabled( hasSourceReady() && !gcps.isEmpty() );

  // Shrink rows beyond the session list.
  while ( mDataPoints.size() > gcps.size() )
  {
    QgsGeorefDataPoint *dp = mDataPoints.takeLast();
    if ( mMovingPoint == dp )
      mMovingPoint = nullptr;
    if ( mHoveredPoint == dp )
      mHoveredPoint = nullptr;
    delete dp;
    delete mGcpViewPoints.takeLast();
  }
  // Grow new rows; 1-based ids on canvas badges.
  while ( mDataPoints.size() < gcps.size() )
  {
    const QgsGcpPoint &pair = gcps.at( mDataPoints.size() );
    // Carry the per-point destination CRS, not the panel/current CRS: the
    // marker transform in QgsGeorefDataPoint is point CRS -> canvas CRS, and
    // relabeling a loaded point under a different CRS draws it in the wrong
    // place (F-S-app-georeferencer-02-01).
    auto *pt = new QgsGcpPoint( pair.sourcePoint(), pair.destinationPoint(),
                                pair.destinationPointCrs(), pair.isEnabled() );
    pt->setPointType( pair.pointType() );
    auto *dp = new QgsGeorefDataPoint( mSrcCanvas, mDstCanvas, pt );
    dp->setParent( this );
    mGcpViewPoints.append( pt );
    mDataPoints.append( dp );
  }
  // Sync every view row from the session (session → view direction only).
  for ( int i = 0; i < gcps.size(); ++i )
  {
    const QgsGcpPoint &pair = gcps.at( i );
    QgsGcpPoint *pt = mGcpViewPoints.at( i );
    pt->setSourcePoint( pair.sourcePoint() );
    pt->setDestinationPoint( pair.destinationPoint() );
    pt->setDestinationPointCrs( pair.destinationPointCrs() );
    pt->setEnabled( pair.isEnabled() );
    pt->setPointType( pair.pointType() );
    QgsGeorefDataPoint *dp = mDataPoints.at( i );
    dp->setId( i + 1 );
    dp->updateMarkers();
  }

  if ( mSrcCanvas )
    mSrcCanvas->refresh();
  if ( mDstCanvas )
    mDstCanvas->refresh();
}

void QgsGeorefShellWindow::syncAllMarkers()
{
  for ( QgsGeorefDataPoint *dp : mDataPoints )
  {
    if ( dp )
      dp->updateMarkers();
  }
  if ( mSrcCanvas )
    mSrcCanvas->update();
  if ( mDstCanvas )
    mDstCanvas->update();
}

void QgsGeorefShellWindow::panCanvasToPoint( QgsMapCanvas *canvas, const QgsPointXY &mapPoint )
{
  if ( !canvas )
    return;
  QgsRectangle extent = canvas->extent();
  if ( extent.isEmpty() || !extent.isFinite() )
  {
    constexpr double half = 50.0;
    extent = QgsRectangle( mapPoint.x() - half, mapPoint.y() - half,
                           mapPoint.x() + half, mapPoint.y() + half );
  }
  else
  {
    const double w = extent.width();
    const double h = extent.height();
    extent = QgsRectangle( mapPoint.x() - w / 2.0, mapPoint.y() - h / 2.0,
                           mapPoint.x() + w / 2.0, mapPoint.y() + h / 2.0 );
  }
  canvas->setExtent( extent );
  canvas->refresh();
}

void QgsGeorefShellWindow::setSelectedGcpRow( int row )
{
  for ( int r = 0; r < mDataPoints.size(); ++r )
  {
    QgsGeorefDataPoint *dp = mDataPoints.at( r );
    if ( dp )
      dp->setSelected( r == row );
  }
  if ( mSrcCanvas )
    mSrcCanvas->update();
  if ( mDstCanvas )
    mDstCanvas->update();
}

void QgsGeorefShellWindow::zoomToGcpSource( int row )
{
  if ( row < 0 || row >= mGeorefSession.gcps().size() )
    return;
  setSelectedGcpRow( row );
  panCanvasToPoint( mSrcCanvas, mGeorefSession.gcps().at( row ).sourcePoint() );
  if ( statusBar() )
    statusBar()->showMessage( tr( "Located source point #%1" ).arg( row + 1 ), 3000 );
}

void QgsGeorefShellWindow::zoomToGcpDest( int row )
{
  if ( row < 0 || row >= mGeorefSession.gcps().size() )
    return;
  setSelectedGcpRow( row );
  QgsGeorefDataPoint *dp = mDataPoints.value( row, nullptr );
  const std::optional<QgsPointXY> dest = dp ? dp->destinationDisplayPoint()
                                            : std::optional<QgsPointXY>( mGeorefSession.gcps().at( row ).destinationPoint() );
  if ( !dest )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Cannot locate target point #%1: CRS transformation failed" ).arg( row + 1 ), 4000 );
    return;
  }
  if ( mDstCanvas )
  {
    panCanvasToPoint( mDstCanvas, *dest );
  }
  else if ( usesMapCoordsDialogForGcp() )
  {
    // I2M: locate destination on the main application map.
    QgsMapCanvas *mainMap = mainApplicationMapCanvas();
    if ( mainMap )
    {
      panCanvasToPoint( mainMap, *dest );
      if ( QWidget *w = mainMap->window() )
      {
        w->raise();
        w->activateWindow();
      }
    }
  }
  if ( statusBar() )
    statusBar()->showMessage( tr( "Located target point #%1" ).arg( row + 1 ), 3000 );
}

void QgsGeorefShellWindow::zoomToGcpBoth( int row )
{
  zoomToGcpSource( row );
  zoomToGcpDest( row );
  if ( statusBar() )
    statusBar()->showMessage( tr( "GCP #%1 located on both sides" ).arg( row + 1 ), 3000 );
}

void QgsGeorefShellWindow::onGcpTableRowChanged( int row )
{
  setSelectedGcpRow( row );
}

void QgsGeorefShellWindow::refreshFit()
{
  if ( mCrsLabel )
  {
    const QString srcCrs = ( mSrcRaster && mSrcRaster->crs().isValid() )
                             ? mSrcRaster->crs().authid()
                             : tr( "pixel" );
    const QString dstCrs = ( mParamsPanel && mParamsPanel->destCrs().isValid() )
                             ? mParamsPanel->destCrs().authid()
                             : tr( "not set" );
    mCrsLabel->setText( tr( "CRS: SRC %1 → DST %2" ).arg( srcCrs, dstCrs ) );
  }
  if ( !mParamsPanel )
    return;

  // Push panel config into the session, then refit — the session is the only
  // place a fit is computed (ADR 0020 S2). fitChanged drives the UI update.
  // #1052: projecting panel state is not an unsaved edit, so the push runs
  // inside a configuration-sync scope (no spurious born-dirty window).
  mGeorefSession.beginConfigurationSync();
  mGeorefSession.setSourceRasterPath( mSourceRasterPath );
  mGeorefSession.setTransformMethod( mParamsPanel->transformMethod() );
  mGeorefSession.setDemPath( mParamsPanel->demPath() );
  mGeorefSession.setDemZOffset( mParamsPanel->demZOffset() );
  mGeorefSession.endConfigurationSync();
  mGeorefSession.refit();
}

void QgsGeorefShellWindow::onSessionFitChanged( const RsGeorefFitResult &fit )
{
  if ( !mParamsPanel )
    return;

  const QVector<QgsGcpPoint> &gcps = mGeorefSession.gcps();

  mParamsPanel->setMinimumGcpCount( fit.minimumGcpCount );
  mParamsPanel->setActualGcpCount( fit.enabledGcpCount );

  // Prefer dest canvas CRS for residual display (REF/Map image coords).
  QgsCoordinateReferenceSystem dstCrs = mParamsPanel->destCrs();
  if ( mDstCanvas && mDstCanvas->mapSettings().destinationCrs().isValid() )
  {
    if ( !dstCrs.isValid() )
      dstCrs = mDstCanvas->mapSettings().destinationCrs();
  }
  const QgsCoordinateTransformContext transformContext =
    QgsProject::instance() ? QgsProject::instance()->transformContext()
                           : QgsCoordinateTransformContext();

  // Keep GCP table in sync: col/row display mode + residual unit labels.
  if ( mGcpTable && mGcpTable->gcpModel() )
  {
    mGcpTable->gcpModel()->setCoordinateDisplayMode(
      mGcpTable->gcpModel()->sourceHasExistingGeoreference(),
      /*residualIsMap=*/false,
      dstCrs.isValid() ? dstCrs.authid() : QString() );
    mGcpTable->gcpModel()->setTargetCrs( dstCrs, transformContext );
  }

  // RPC refinement diagnostic (ported from recomputeFit): show before/after
  // only when the session produced both values.
  if ( fit.ready && fit.refinementRmsBefore >= 0.0 && fit.rms >= 0.0 )
    mParamsPanel->setRefinementRms( fit.refinementRmsBefore, fit.rms );
  else
    mParamsPanel->clearRefinementRms();

  double xSq = 0.0, ySq = 0.0, maxMag = 0.0;
  int maxRow = -1;
  int included = 0;
  QVector<QPointF> scatter;

  if ( fit.ready )
  {
    scatter.reserve( fit.enabledGcpCount );
    for ( int i = 0; i < gcps.size() && i < fit.residuals.size(); ++i )
    {
      if ( !gcps.at( i ).isEnabled() )
        continue;
      const QPointF r = fit.residuals.at( i );
      if ( !rsGeorefResidualIsValid( r ) )
        continue;
      scatter.push_back( r );
      const double mag = std::hypot( r.x(), r.y() );
      xSq += r.x() * r.x();
      ySq += r.y() * r.y();
      if ( mag > maxMag ) { maxMag = mag; maxRow = i; }
      ++included;
    }
  }

  if ( fit.ready && included > 0 )
  {
    mParamsPanel->setRmsValues( gcps.size(), fit.enabledGcpCount, fit.rms,
                                std::sqrt( xSq / included ), std::sqrt( ySq / included ),
                                maxMag, maxRow );
  }
  else
  {
    mParamsPanel->setRmsValues( gcps.size(), fit.enabledGcpCount, 0, 0, 0, 0, -1 );
  }

  // Push residuals into the per-row view models (markers). Mirrors the old
  // updateResiduals/clearResiduals semantics: on a failed fit every row goes
  // to (0,0); on a good fit disabled rows keep their previous residual.
  // Residuals now live on QgsGeorefDataPoint (ADR 0056) — QgsGcpPoint no
  // longer carries them.
  for ( int i = 0; i < mDataPoints.size(); ++i )
  {
    QgsGeorefDataPoint *dp = mDataPoints.at( i );
    if ( !dp )
      continue;
    if ( !fit.ready )
    {
      dp->setResidual( QPointF() );
    }
    else if ( i < gcps.size() && gcps.at( i ).isEnabled()
              && i < fit.residuals.size() && rsGeorefResidualIsValid( fit.residuals.at( i ) ) )
    {
      dp->setResidual( fit.residuals.at( i ) );
    }
  }

  // Always push residual / position to canvas badges after fit.
  syncAllMarkers();
  if ( mGcpTable && mGcpTable->gcpModel() )
    mGcpTable->gcpModel()->refreshAll();

  mParamsPanel->setResidualScatter( scatter );
  if ( mRmsLabel )
  {
    if ( fit.ready )
      mRmsLabel->setText( tr( "RMS: %1 px" ).arg( QString::number( fit.rms, 'f', 3 ) ) );
    else if ( !fit.errorMessage.isEmpty() )
      mRmsLabel->setText( tr( "Fit error: %1" ).arg( fit.errorMessage ) );
    else
      mRmsLabel->setText( tr( "RMS: —" ) );
  }
  if ( !fit.ready && !fit.errorMessage.isEmpty() && statusBar() )
  {
    statusBar()->showMessage( fit.errorMessage, 5000 );
  }

  if ( mFlowchartWidget )
  {
    mFlowchartWidget->setResidualInfo( fit.rms, fit.ready, fit.errorMessage );
    mFlowchartWidget->setGcpInfo( gcps.size(), fit.enabledGcpCount );
    const QMetaEnum resamplingEnum = QMetaEnum::fromType<QgsImageWarper::ResamplingMethod>();
    const char *resamplingKey = resamplingEnum.valueToKey( static_cast<int>( mParamsPanel->resamplingMethod() ) );
    mFlowchartWidget->setWarpConfigInfo( mParamsPanel->destCrs().authid(),
                                         QString::fromUtf8( resamplingKey ? resamplingKey : "" ),
                                         mParamsPanel->outputPixelSize() );
    mFlowchartWidget->refreshState();
  }

  updateApplyEnabled();
}

void QgsGeorefShellWindow::updateApplyEnabled()
{
  if ( !mApplyAction || !mParamsPanel )
    return;
  const RsGeorefFitResult &fit = mGeorefSession.lastFit();
  mApplyAction->setEnabled( fit.ready && fit.enabledGcpCount >= fit.minimumGcpCount
                            && !mParamsPanel->outputPath().isEmpty()
                            && !mWarpInProgress
                            && hasSourceReady() && hasDestReady() );
}

void QgsGeorefShellWindow::applyTransform()
{
  if ( !mParamsPanel || !mTaskList )
    return;
  if ( mWarpInProgress )
  {
    statusBar()->showMessage( tr( "A correction task is already running" ), 3000 );
    return;
  }

  const auto method = mParamsPanel->transformMethod();
  // Counts via the fit engine (ADR 0057) — same seam createWarpSnapshot uses.
  const int minN = QgsGeorefTransform::minimumGcpCountFor( method );
  const int enabled = QgsGeorefTransform::enabledGcpCount( mGeorefSession.gcps() );

  if ( enabled < minN )
  {
    statusBar()->showMessage( tr( "Not enough GCPs (need %1, got %2)" ).arg( minN ).arg( enabled ), 3000 );
    return;
  }
  if ( mParamsPanel->outputPath().isEmpty() )
  {
    statusBar()->showMessage( tr( "Enter the output path" ), 3000 );
    return;
  }
  if ( mSourceRasterPath.isEmpty() )
  {
    statusBar()->showMessage( tr( "No source raster path specified" ), 3000 );
    return;
  }
  if ( !mGeorefSession.lastFit().ready )
  {
    statusBar()->showMessage( tr( "The transformation has not been fitted yet" ), 3000 );
    return;
  }

  // Freeze GCP + method + paths into an immutable session snapshot (#32),
  // then run the warp through the session's Task Center executor so later
  // panel edits cannot affect it. The session already holds the live GCP
  // list and fit (ADR 0020 S2) — no re-push needed here.
  const QString sourcePath = mSourceRasterPath;
  const QString outputPath = mParamsPanel->outputPath();
  const double rmsAtStart = mGeorefSession.lastFit().rms;
  const auto resampling = mParamsPanel->resamplingMethod();
  const auto destCrs = mParamsPanel->destCrs();
  const double pixelSize = mParamsPanel->outputPixelSize();

  auto snapOpt = mGeorefSession.createWarpSnapshot(
    outputPath, resampling, destCrs, pixelSize );
  if ( !snapOpt.has_value() )
  {
    statusBar()->showMessage( tr( "Cannot create the correction snapshot" ), 3000 );
    return;
  }
  snapOpt->backgroundValue = mParamsPanel ? mParamsPanel->backgroundValue() : 0;

  QString methodLabel;
  {
    const QMetaEnum me = QMetaEnum::fromType<QgsGcpTransformerInterface::TransformMethod>();
    const char *key = me.valueToKey( static_cast<int>( method ) );
    methodLabel = QString::fromUtf8( key ? key : "?" );
  }

  const RsGeorefTaskList::Kind kind =
    ( shellId() == QLatin1String( "i2m" ) )
      ? RsGeorefTaskList::Kind::WarpI2M
      : RsGeorefTaskList::Kind::WarpI2I;

  const QString title = tr( "%1 → %2" )
                          .arg( QFileInfo( sourcePath ).fileName() )
                          .arg( QFileInfo( outputPath ).fileName() );

  const int taskId = mTaskList->beginTask( kind, title, methodLabel,
                                           sourcePath, outputPath,
                                           enabled, rmsAtStart );

  if ( mTaskDock )
  {
    mTaskDock->show();
    mTaskDock->raise();
  }

  const auto startResult = mGeorefSession.startWarpTaskDetailed( *snapOpt );
  const long tcId = startResult.taskCenterId;
  if ( tcId < 0 )
  {
    const QString reason = startResult.errorMessage.isEmpty()
                             ? tr( "Cannot submit the correction task" )
                             : startResult.errorMessage;
    if ( mTaskList )
      mTaskList->finishFailed( taskId, reason, 0 );
    statusBar()->showMessage( reason, 3000 );
    return;
  }

  mActiveWarpTaskListId = taskId;
  if ( mFlowchartWidget )
    mFlowchartWidget->setWarpExecutionInfo( true, QString() );
  mWarpInProgress = true;
  updateApplyEnabled();
  statusBar()->showMessage( tr( "Added to the task list as #%1 and started..." ).arg( taskId ), 3000 );
}

void QgsGeorefShellWindow::cancelWarpTask( int taskId )
{
  if ( taskId < 0 || taskId != mActiveWarpTaskListId )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Task #%1 is no longer running" ).arg( taskId ), 3000 );
    return;
  }
  mGeorefSession.cancelWarpTask( mGeorefSession.pendingWarpTaskId() );
  if ( statusBar() )
    statusBar()->showMessage( tr( "Cancelling task #%1..." ).arg( taskId ), 3000 );
}

void QgsGeorefShellWindow::loadWarpOutputToProject( const QString &path )
{
  if ( path.isEmpty() )
    return;

  // Wave E: prefer signal so main can route through loadDataLayer once.
  const QMetaMethod loadSig =
      QMetaMethod::fromSignal( &QgsGeorefShellWindow::requestLoadToMainMap );
  if ( isSignalConnected( loadSig ) )
  {
    emit requestLoadToMainMap( path );
  }
  else
  {
    // No shell host (tests / standalone): try parent slot, then QgsProject.
    bool loaded = false;
    QWidget *w = parentWidget();
    while ( w )
    {
      if ( QMetaObject::invokeMethod( w, "loadRasterLayer", Q_ARG( QString, path ) ) ||
           QMetaObject::invokeMethod( w, "loadDataLayer", Q_ARG( QString, path ) ) )
      {
        loaded = true;
        break;
      }
      w = w->parentWidget();
    }
    if ( !loaded )
    {
      auto *layer = new QgsRasterLayer( path, QFileInfo( path ).baseName(),
                                        QStringLiteral( "gdal" ) );
      if ( !layer->isValid() )
      {
        delete layer;
        if ( statusBar() )
          statusBar()->showMessage( tr( "Cannot load results: %1" ).arg( path ), 5000 );
        return;
      }
      QgsProject::instance()->addMapLayer( layer );
    }
  }

  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Requested to load into the main project: %1" ).arg( QFileInfo( path ).fileName() ), 5000 );
}


void QgsGeorefShellWindow::setWarpInProgressForTest( bool on )
{
  mWarpInProgress = on;
  if ( mGcpTable )
    mGcpTable->setEnabled( !on );
  if ( on )
  {
    if ( mApplyAction )
      mApplyAction->setEnabled( false );
  }
  else
  {
    updateApplyEnabled(); // restores Apply when fit + output path allow
  }
}

bool QgsGeorefShellWindow::isDirtyForTest() const { return mGeorefSession.isDirty(); }
void QgsGeorefShellWindow::markDirtyForTest() { mGeorefSession.markDirty(); }

void QgsGeorefShellWindow::setSourceRasterPath( const QString &p )
{
  mSourceRasterPath = p;
  mGeorefSession.setSourceRasterPath( p );
}

int QgsGeorefShellWindow::gcpCountForTest() const
{
  return mGeorefSession.gcps().size();
}

RsGeoreferencingSession::WorkflowSnapshot QgsGeorefShellWindow::captureWorkflowSnapshot() const
{
  RsGeoreferencingSession::WorkflowSnapshot s;
  if ( mParamsPanel )
  {
    s.transformMethod = static_cast<int>( mParamsPanel->transformMethod() );
    s.resamplingMethod = static_cast<int>( mParamsPanel->resamplingMethod() );
    s.lastOutputPath = mParamsPanel->outputPath();
    s.lastDemPath = mParamsPanel->demPath();
    s.lastDestCrsAuthId = mParamsPanel->destCrs().authid();
    s.demZOffset = mParamsPanel->demZOffset();
  }
  s.lastSourcePath = mSourceRasterPath;
  s.lastPointsPath = mGeorefSession.lastPointsPath();
  captureShellSpecific( s );
  return s;
}

void QgsGeorefShellWindow::applyWorkflowSnapshot( const RsGeoreferencingSession::WorkflowSnapshot &s )
{
  if ( mParamsPanel )
  {
    const QSignalBlocker panelBlocker( mParamsPanel );
    mParamsPanel->setTransformMethod(
      static_cast<QgsGcpTransformerInterface::TransformMethod>( s.transformMethod ) );
    mParamsPanel->setResamplingMethod(
      static_cast<QgsImageWarper::ResamplingMethod>( s.resamplingMethod ) );
    if ( !s.lastOutputPath.isEmpty() )
      mParamsPanel->setOutputPath( s.lastOutputPath );
    if ( !s.lastDemPath.isEmpty() )
      mParamsPanel->setDemPath( s.lastDemPath );
    if ( !s.lastDestCrsAuthId.isEmpty() )
    {
      const QgsCoordinateReferenceSystem crs( s.lastDestCrsAuthId );
      if ( crs.isValid() )
        mParamsPanel->setDestCrs( crs );
    }
    mParamsPanel->setDemZOffset( s.demZOffset );
  }
  // #1052: restoring a saved snapshot is a configuration projection, not an
  // unsaved edit — it must not leave the window born dirty.
  mGeorefSession.beginConfigurationSync();
  if ( !s.lastSourcePath.isEmpty() )
    setSourceRasterPath( s.lastSourcePath );
  applyShellSpecific( s );
  updateSourceLayerCaption();
  updateGcpTableRasterPaths();
  refreshFit();
  mGeorefSession.endConfigurationSync();
}

void QgsGeorefShellWindow::clearPendingGcpPick()
{
  mHasPendingSource = false;
  mPendingSource = QgsPointXY();
  delete mPendingDataPoint;
  mPendingDataPoint = nullptr;
  delete mPendingGcp;
  mPendingGcp = nullptr;
}

void QgsGeorefShellWindow::beginPendingSourcePick( const QgsPointXY &sourceMap )
{
  clearPendingGcpPick();
  mPendingSource = sourceMap;
  mHasPendingSource = true;
  mPendingGcp = new QgsGcpPoint( sourceMap, QgsPointXY(), QgsCoordinateReferenceSystem(), true );
  mPendingDataPoint = new QgsGeorefDataPoint( mSrcCanvas, mDstCanvas, mPendingGcp );
  mPendingDataPoint->setParent( this );
  // Keep both tools armed after the click (canvas may steal focus / tool).
  rearmAddPointTools();
  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Source point selected (%1, %2) — click the same location on the reference / map canvas (right-click to cancel)" )
        .arg( sourceMap.x(), 0, 'f', 3 )
        .arg( sourceMap.y(), 0, 'f', 3 ),
      0 );
}

void QgsGeorefShellWindow::commitGcpPair( const QgsPointXY &sourceMap, const QgsPointXY &destMap )
{
  // Snapshot before clear — never re-read mPendingSource after clearPending.
  const QgsPointXY &src = sourceMap;
  const QgsPointXY &dst = destMap;

  clearPendingGcpPick();

  // Guard against the (0,0)/(0,0) bug that left SRC column all zeros.
  if ( qgsDoubleNear( src.x(), 0.0 ) && qgsDoubleNear( src.y(), 0.0 )
       && !( qgsDoubleNear( dst.x(), 0.0 ) && qgsDoubleNear( dst.y(), 0.0 ) ) )
  {
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "Source point is invalid (0,0). Pick it again on the source canvas, then click the target position." ), 6000 );
    rearmAddPointTools();
    return;
  }

  // I2I map-map sanity: same-name features in one projected CRS should be close.
  // Huge separation usually means Sync zoom or mismatched CRS on the two canvases.
  QString warn;
  const double srcMag = std::hypot( src.x(), src.y() );
  const double dstMag = std::hypot( dst.x(), dst.y() );
  if ( srcMag > 1000.0 && dstMag > 1000.0 )
  {
    const double sep = std::hypot( src.x() - dst.x(), src.y() - dst.y() );
    if ( sep > 50000.0 )
    {
      warn = tr( " ⚠ Source and reference are about %1 km apart — turn off Sync zoom, confirm both CRS match, then resample." )
               .arg( sep / 1000.0, 0, 'f', 1 );
    }
  }

  // Session GCPs are QgsGcpPoint values; capture the destination CRS at add
  // time so .points saves round-trip it (ADR 0056). The dst coordinate from
  // onDestPointPicked is in the REF raster's layer CRS — transform to the
  // panel's target CRS so label and coordinate are consistent (GEOREF-9).
  const QgsCoordinateReferenceSystem destCrs =
    mParamsPanel ? mParamsPanel->destCrs() : QgsCoordinateReferenceSystem();
  // #1030 F-1030-P1-gcp: fail closed. The old empty catch kept the pick in the
  // raster layer CRS and stored it under the panel CRS label, then reported
  // "Added GCP #...".
  const RsGeorefGcpDestination normalized =
    rsGeorefNormalizeGcpDestination(
      dst,
      mDstRaster ? mDstRaster->crs() : QgsCoordinateReferenceSystem(),
      destCrs,
      QgsProject::instance() ? QgsProject::instance()->transformContext()
                             : QgsCoordinateTransformContext() );
  if ( normalized.refuse )
  {
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "Cannot transform the target point into the destination CRS — GCP not added" ), 6000 );
    rearmAddPointTools();
    return;
  }
  mGeorefSession.addGcp( QgsGcpPoint( src, normalized.point, destCrs, true ) );
  rearmAddPointTools();
  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Added GCP #%1: source (%2, %3) → target (%4, %5)%6" )
        .arg( mGeorefSession.gcps().size() )
        .arg( src.x(), 0, 'f', 2 )
        .arg( src.y(), 0, 'f', 2 )
        .arg( dst.x(), 0, 'f', 2 )
        .arg( dst.y(), 0, 'f', 2 )
        .arg( warn ),
      warn.isEmpty() ? 5000 : 10000 );
}

void QgsGeorefShellWindow::onSourcePointPicked( const QgsPointXY &sourceMap )
{
  // Normalize into the source layer CRS so stored map coords match the image.
  const std::optional<QgsPointXY> layerMap = mapPickToLayerCrs( mSrcCanvas, mSrcRaster, sourceMap );
  if ( !layerMap.has_value() )
  {
    // Fail closed (#1005): never turn an untransformable pick into a GCP.
    if ( statusBar() )
      statusBar()->showMessage( tr( "Cannot map the picked point into the layer CRS — GCP not added" ), 6000 );
    rearmAddPointTools();
    return;
  }
  if ( usesMapCoordsDialogForGcp() )
  {
    // QGIS-style I2M: dialog for typed map X/Y or pick from main window map.
    showCoordDialog( *layerMap );
    rearmAddPointTools();
    return;
  }
  beginPendingSourcePick( *layerMap );
}

void QgsGeorefShellWindow::onDestPointPicked( const QgsPointXY &destMap )
{
  if ( !mHasPendingSource )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Click the source point on the source image canvas first" ), 4000 );
    rearmAddPointTools();
    return;
  }
  // Normalize REF/Map pick into the destination raster CRS when available.
  const std::optional<QgsPointXY> layerMap = mapPickToLayerCrs( mDstCanvas, mDstRaster, destMap );
  if ( !layerMap.has_value() )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Cannot map the picked point into the layer CRS — GCP not added" ), 6000 );
    rearmAddPointTools();
    return;
  }
  const QgsPointXY src = mPendingSource;
  commitGcpPair( src, *layerMap );
}

QgsMapCanvas *QgsGeorefShellWindow::mainApplicationMapCanvas() const
{
  if ( mIface )
  {
    if ( QgsMapCanvas *c = mIface->mapCanvas() )
      return c;
  }
  // Walk parents for the main window canvas (iface is often null in this app).
  for ( QWidget *w = parentWidget(); w; w = w->parentWidget() )
  {
    const auto canvases = w->findChildren<QgsMapCanvas *>();
    for ( QgsMapCanvas *c : canvases )
    {
      if ( c && c != mSrcCanvas && c != mDstCanvas )
        return c;
    }
  }
  return nullptr;
}

void QgsGeorefShellWindow::showCoordDialog( const QgsPointXY &sourcePixel )
{
  // QGIS-style destination entry: type X/Y or pick from the main map canvas.
  QgsMapCanvas *mainMap = mainApplicationMapCanvas();

  if ( !mainMap )
  {
    // Fallback: seed a row so the user can fill dest X/Y in the GCP table.
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "Cannot connect to the main map canvas: enter target X/Y directly in the GCP table, or open the main window first." ), 6000 );
    const QgsCoordinateReferenceSystem destCrs =
      mParamsPanel ? mParamsPanel->destCrs() : QgsCoordinateReferenceSystem();
    mGeorefSession.addGcp( QgsGcpPoint( sourcePixel, QgsPointXY(), destCrs, true ) );
    return;
  }

  auto *tempGcp = new QgsGcpPoint( sourcePixel, QgsPointXY(), QgsCoordinateReferenceSystem(), true );
  auto *tempDataPoint = new QgsGeorefDataPoint( mSrcCanvas, nullptr, tempGcp );

  QgsCoordinateReferenceSystem rasterCrs = mParamsPanel
                                             ? mParamsPanel->destCrs()
                                             : mainMap->mapSettings().destinationCrs();
  if ( !rasterCrs.isValid() )
    rasterCrs = mainMap->mapSettings().destinationCrs();

  auto *dlg = new QgsMapCoordsDialog( mainMap, tempDataPoint, rasterCrs, this );
  dlg->setAttribute( Qt::WA_DeleteOnClose );
  tempDataPoint->setParent( dlg );
  dlg->updateSourceCoordinates( sourcePixel );

  connect( dlg, &QgsMapCoordsDialog::pointAdded, this,
           [this]( const QgsPointXY &srcCoord, const QgsPointXY &dstCoord,
                   const QgsCoordinateReferenceSystem &destCrs ) {
             mGeorefSession.addGcp( QgsGcpPoint( srcCoord, dstCoord, destCrs, true ) );
             if ( statusBar() )
               statusBar()->showMessage( tr( "Added GCP (source image point + map coordinates)" ), 4000 );
             rearmAddPointTools();
           } );
  connect( dlg, &QObject::destroyed, this, [tempGcp]() { delete tempGcp; } );
  dlg->show();
  dlg->raise();
  dlg->activateWindow();
}

void QgsGeorefShellWindow::openSourceRaster()
{
  const QString path = QFileDialog::getOpenFileName(
    this, tr( "Open source raster" ), QString(),
    tr( "Raster (*.tif *.tiff *.img *.jp2);;All files (*)" ) );
  if ( path.isEmpty() )
    return;
  loadSourceRaster( path );
}

void QgsGeorefShellWindow::openSourceFromProjectLayer()
{
  QgsRasterLayer *picked = pickProjectRasterLayer(
    tr( "Select Source Image from Main Project (Warp)" ) );
  if ( !picked )
    return;
  loadSourceRaster( picked->source(), picked->name() );
}

bool QgsGeorefShellWindow::loadSourceRaster( const QString &path, const QString &displayName )
{
  if ( path.isEmpty() )
    return false;

  const QString name = displayName.isEmpty()
                         ? QFileInfo( path ).completeBaseName()
                         : displayName;
  auto *layer = new QgsRasterLayer( path, name, QStringLiteral( "gdal" ) );
  if ( !layer->isValid() )
  {
    // Retry with default provider key empty for non-file sources (e.g. memory).
    delete layer;
    layer = new QgsRasterLayer( path, name );
  }
  if ( !layer->isValid() )
  {
    delete layer;
    if ( statusBar() )
      statusBar()->showMessage( tr( "Cannot open the source image: %1" ).arg( path ), 5000 );
    return false;
  }

  // #1052: choosing an image is a configuration change, not an unsaved GCP
  // edit — keep the "unsaved control points" prompt honest.
  mGeorefSession.beginConfigurationSync();
  setSourceRasterPath( path );
  mGeorefSession.endConfigurationSync();
  if ( mSrcSession )
  {
    if ( mSrcRaster )
    {
      // #1180 / #1050 residual: settle before freeing the previous source
      // layer (same contract as georef_dual_window).
      if ( mSrcCanvas )
        mSrcCanvas->stopRenderingAndSettle();
      mSrcSession->removeLayer( mSrcRaster );
      mSrcRaster->deleteLater();
      mSrcRaster = nullptr;
    }
    mSrcSession->addLayer( layer, true );
  }
  else if ( mLayerStore )
    mLayerStore->addMapLayer( layer );
  else
    layer->setParent( this );
  mSrcRaster = layer;
  if ( mSrcCanvas )
  {
    // Keep SRC canvas CRS aligned with the source layer so map picks are in
    // layer/map units (not an unrelated project CRS). Critical for dual pick.
    if ( layer->crs().isValid() )
      mSrcCanvas->setDestinationCrs( layer->crs() );
    if ( mSrcSession )
      mSrcSession->zoomToLayer( layer );
    else
    {
      mSrcCanvas->setLayers( { layer } );
      mSrcCanvas->setExtent( layer->extent() );
      mSrcCanvas->refresh();
    }
  }
  updateSourceLayerCaption();
  updateGcpTableRasterPaths();
  updateToolAvailability();
  if ( mFlowchartWidget && layer )
  {
    mFlowchartWidget->setSourceRasterInfo( path, layer->width(), layer->height(), layer->bandCount() );
  }
  refreshFit();
  mGeorefSession.saveWorkflow( captureWorkflowSnapshot() );
  if ( statusBar() )
    statusBar()->showMessage( tr( "Loaded source image (Warp): %1" ).arg( layer->name() ), 4000 );
  return true;
}

bool QgsGeorefShellWindow::hasSourceReady() const
{
  return mSrcRaster && mSrcRaster->isValid();
}

bool QgsGeorefShellWindow::hasDestReady() const
{
  // I2M: map canvas is always usable (even empty); I2I overrides for REF.
  return true;
}

void QgsGeorefShellWindow::updateToolAvailability()
{
  const bool srcOk = hasSourceReady();
  const bool destOk = hasDestReady();
  const bool gcpOk = srcOk && destOk;

  if ( mAddPointAction )
  {
    mAddPointAction->setEnabled( gcpOk );
    if ( !gcpOk && mAddPointAction->isChecked() )
      mAddPointAction->setChecked( false );
  }
  if ( mMovePointAction )
  {
    mMovePointAction->setEnabled( gcpOk );
    if ( !gcpOk && mMovePointAction->isChecked() )
      mMovePointAction->setChecked( false );
  }
  if ( mDeletePointAction )
  {
    mDeletePointAction->setEnabled( gcpOk );
    if ( !gcpOk && mDeletePointAction->isChecked() )
      mDeletePointAction->setChecked( false );
  }
  if ( mLoadGcpAction )
    mLoadGcpAction->setEnabled( srcOk );
  if ( mSaveGcpAction )
    mSaveGcpAction->setEnabled( srcOk && !mGeorefSession.gcps().isEmpty() );
  if ( mGcpTable )
    mGcpTable->setEnabled( gcpOk || !mGeorefSession.gcps().isEmpty() );

  if ( !gcpOk )
    clearPendingGcpPick();

  // Apply remains gated by the session fit (GCP count + output path + tools).
  refreshFit();
  if ( mApplyAction && !gcpOk )
    mApplyAction->setEnabled( false );
}

// Keep Export .gcp enabled state in sync when GCP list changes.
// (Hooked via existing gcpsChanged → onPointsChanged; also refresh save.)

QgsRasterLayer *QgsGeorefShellWindow::pickProjectRasterLayer( const QString &dialogTitle )
{
  QList<QgsRasterLayer *> rasters;
  const QMap<QString, QgsMapLayer *> layers = QgsProject::instance()->mapLayers();
  for ( auto it = layers.constBegin(); it != layers.constEnd(); ++it )
  {
    if ( auto *rl = qobject_cast<QgsRasterLayer *>( it.value() ) )
    {
      if ( rl->isValid() )
        rasters.append( rl );
    }
  }

  if ( rasters.isEmpty() )
  {
    QMessageBox::information(
      this, dialogTitle,
      tr( "No usable raster layer in the main project.\nLoad an image in the main window first, or use 'Open from File'." ) );
    return nullptr;
  }

  QStringList labels;
  labels.reserve( rasters.size() );
  for ( QgsRasterLayer *rl : rasters )
  {
    const QString src = rl->source();
    const QString shortSrc = src.size() > 60
                               ? ( QStringLiteral( "…" ) + src.right( 59 ) )
                               : src;
    labels << QStringLiteral( "%1  [%2]" ).arg( rl->name() ).arg( shortSrc );
  }

  bool ok = false;
  const QString chosen = QInputDialog::getItem(
    this, dialogTitle,
    tr( "Select raster layer:" ),
    labels, 0, false, &ok );
  if ( !ok || chosen.isEmpty() )
    return nullptr;

  const int idx = labels.indexOf( chosen );
  if ( idx < 0 || idx >= rasters.size() )
    return nullptr;
  return rasters.at( idx );
}

void QgsGeorefShellWindow::closeEvent( QCloseEvent *e )
{
  const bool busy = mWarpInProgress || ( mTaskList && mTaskList->hasRunning() );
  if ( busy )
  {
    const auto ans = QMessageBox::question(
      this, tr( "Geometric Correction" ), tr( "A correction task is still running. Close anyway?" ),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
    if ( ans != QMessageBox::Yes ) { e->ignore(); return; }
  }
  if ( mGeorefSession.isDirty() )
  {
    const auto ans = QMessageBox::question(
      this, tr( "Unsaved control points" ),
      tr( "The GCP list has unsaved changes. Save them?" ),
      QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save );
    if ( ans == QMessageBox::Cancel ) { e->ignore(); return; }
    if ( ans == QMessageBox::Save )
    {
      QString path = mGeorefSession.lastPointsPath();
      if ( path.isEmpty() )
      {
        path = QFileDialog::getSaveFileName(
          this, tr( "Save GCP points" ), QString(),
          tr( "GCP Points (*.points *.gcp);;All files (*)" ) );
        if ( path.isEmpty() ) { e->ignore(); return; }
        if ( QFileInfo( path ).suffix().isEmpty() )
          path += QStringLiteral( ".points" );
      }
      double srcGt[6];
      const double *gtPtr = sourceGeoTransformForPath( mSourceRasterPath, srcGt );
      if ( !rsSaveGcpPointsFile( path, mGeorefSession.gcps(), gtPtr ) )
      {
        QMessageBox::warning( this, tr( "Save GCPs" ), tr( "Saving failed; the window stays open." ) );
        e->ignore();
        return;
      }
      mGeorefSession.setLastPointsPath( path, shellId() );
      mGeorefSession.clearDirty();
    }
  }
  mGeorefSession.saveWorkflow( captureWorkflowSnapshot() );
  mGeorefSession.saveWindow( this, shellId() );
  e->accept();
}

void QgsGeorefShellWindow::loadPoints()
{
  const QString path = QFileDialog::getOpenFileName(
    this, tr( "Load GCP points" ), mGeorefSession.lastPointsPath(),
    tr( "GCP Points (*.points *.gcp);;All files (*)" ) );
  if ( path.isEmpty() ) return;
  const QgsCoordinateReferenceSystem destCrs =
    mParamsPanel ? mParamsPanel->destCrs() : QgsCoordinateReferenceSystem();
  QVector<QgsGcpPoint> loaded;
  double srcGt[6];
  const double *gtPtr = sourceGeoTransformForPath( mSourceRasterPath, srcGt );
  if ( !rsLoadGcpPointsFile( path, destCrs, loaded, gtPtr ) )
  {
    QMessageBox::warning( this, tr( "Load GCPs" ), tr( "Failed to load GCP points from %1" ).arg( path ) );
    return;
  }
  // #2290: a readable file with zero rows used to replace the session and
  // clearDirty(), dropping unsaved control points with no error.
  if ( loaded.isEmpty() )
  {
    QMessageBox::warning( this, tr( "Load GCPs" ),
                          tr( "%1 contains no ground control points. Existing points were kept." ).arg( path ) );
    return;
  }

  // Persistence codec only — the loaded rows become the session's GCP list.
  // Each point keeps its file-stored destination CRS (ADR 0056) with the
  // panel CRS as fallback for pre-CRS files.
  mSuppressDirtyFromList = true;
  mGeorefSession.setGcps( loaded );
  mSuppressDirtyFromList = false;
  mGeorefSession.refit();

  mGeorefSession.setLastPointsPath( path, shellId() );
  mGeorefSession.clearDirty();
}

void QgsGeorefShellWindow::savePoints()
{
  const QString path = QFileDialog::getSaveFileName(
    this, tr( "Save GCP points" ), mGeorefSession.lastPointsPath(),
    tr( "GCP Points (*.points *.gcp);;All files (*)" ) );
  if ( path.isEmpty() ) return;
  QString finalPath = path;
  if ( QFileInfo( finalPath ).suffix().isEmpty() )
    finalPath += QStringLiteral( ".points" );
  // Session GCPs are already QgsGcpPoint values carrying their destination
  // CRS (ADR 0056); the codec serializes it back into the file.
  double srcGt[6];
  const double *gtPtr = sourceGeoTransformForPath( mSourceRasterPath, srcGt );
  if ( !rsSaveGcpPointsFile( finalPath, mGeorefSession.gcps(), gtPtr ) )
    QMessageBox::warning( this, tr( "Save GCPs" ), tr( "Failed to save GCP points to %1" ).arg( finalPath ) );
  else
  {
    mGeorefSession.setLastPointsPath( finalPath, shellId() );
    mGeorefSession.clearDirty();
  }
}

void QgsGeorefShellWindow::deleteGcpRows( const QList<int> &rows )
{
  if ( rows.isEmpty() ) return;
  QList<int> sortedRows = rows;
  std::sort( sortedRows.begin(), sortedRows.end(), std::greater<int>() );
  for ( int row : sortedRows )
    mGeorefSession.removeGcpAt( row );
}

QgsGeorefDataPoint *QgsGeorefShellWindow::findDataPoint( const QgsPointXY &p, QgsGcpPoint::PointType type )
{
  QgsGeorefDataPoint *nearest = nullptr;
  double bestDistance = -1.0;
  for ( QgsGeorefDataPoint *dp : mDataPoints )
  {
    if ( !dp ) continue;
    double distance = 0.0;
    if ( dp->contains( p, type, distance ) )
    {
      if ( bestDistance < 0.0 || distance < bestDistance )
      {
        bestDistance = distance;
        nearest = dp;
      }
    }
  }
  return nearest;
}

void QgsGeorefShellWindow::selectPoint( const QgsPointXY &p )
{
  const bool isSrc = ( sender() == mToolMoveSrc );
  const auto type = isSrc ? QgsGcpPoint::PointType::Source : QgsGcpPoint::PointType::Destination;
  QgsGeorefToolMovePoint *tool = isSrc ? mToolMoveSrc : mToolMoveDst;
  mMovingPoint = findDataPoint( p, type );
  if ( !mMovingPoint || !tool ) return;
  if ( mHoveredPoint ) { mHoveredPoint->setHovered( false ); mHoveredPoint = nullptr; }
  mMoveOrigin = ( type == QgsGcpPoint::PointType::Source )
                  ? mMovingPoint->sourcePoint() : mMovingPoint->destinationPoint();
  tool->setStartPoint( mMoveOrigin );
}

void QgsGeorefShellWindow::movePoint( const QgsPointXY &p )
{
  const bool isSrc = ( sender() == mToolMoveSrc );
  const auto type = isSrc ? QgsGcpPoint::PointType::Source : QgsGcpPoint::PointType::Destination;
  if ( mMovingPoint ) { mMovingPoint->moveTo( p, type ); return; }
  QgsGeorefDataPoint *point = findDataPoint( p, type );
  if ( point ) point->setHovered( true );
  if ( mHoveredPoint && point != mHoveredPoint ) mHoveredPoint->setHovered( false );
  mHoveredPoint = point;
}

void QgsGeorefShellWindow::releasePoint( const QgsPointXY &p )
{
  const bool isSrc = ( sender() == mToolMoveSrc );
  const auto type = isSrc ? QgsGcpPoint::PointType::Source : QgsGcpPoint::PointType::Destination;
  QgsGeorefToolMovePoint *tool = isSrc ? mToolMoveSrc : mToolMoveDst;
  if ( tool ) tool->setStartPoint( QgsPointXY() );
  if ( mMovingPoint )
  {
    // Push the dragged row's new coordinates back to the session (owner).
    // #1093c: mirror commitGcpPair — canvas picks must be mapped into the
    // layer CRS and (for destinations) the panel target CRS before storage.
    const int row = mDataPoints.indexOf( mMovingPoint );
    if ( row >= 0 && row < mGcpViewPoints.size() )
    {
      bool accepted = true;
      if ( type == QgsGcpPoint::PointType::Source )
      {
        QgsPointXY srcPick = mGcpViewPoints.at( row )->sourcePoint();
        if ( mSrcRaster )
        {
          const std::optional<QgsPointXY> layerPt =
            mapPickToLayerCrs( mSrcCanvas, mSrcRaster, srcPick );
          if ( !layerPt.has_value() )
          {
            accepted = false;
            if ( statusBar() )
              statusBar()->showMessage(
                tr( "Cannot map the dragged source point into the layer CRS — move discarded" ), 6000 );
          }
          else
          {
            srcPick = *layerPt;
          }
        }
        if ( accepted )
          mGeorefSession.setGcpSource( row, srcPick );
      }
      else
      {
        QgsPointXY destPick = mGcpViewPoints.at( row )->destinationPoint();
        if ( mDstRaster )
        {
          const std::optional<QgsPointXY> layerPt =
            mapPickToLayerCrs( mDstCanvas, mDstRaster, destPick );
          if ( !layerPt.has_value() )
          {
            accepted = false;
            if ( statusBar() )
              statusBar()->showMessage(
                tr( "Cannot map the dragged target point into the layer CRS — move discarded" ), 6000 );
          }
          else
          {
            destPick = *layerPt;
          }
        }
        if ( accepted )
        {
          const QgsCoordinateReferenceSystem destCrs =
            mParamsPanel ? mParamsPanel->destCrs() : QgsCoordinateReferenceSystem();
          // The session stores a destination in the point's own CRS; a point
          // loaded from a .points file may carry a different CRS than the
          // panel target CRS, and storing target-CRS coordinates under it
          // would corrupt the fit (F-S-app-georeferencer-01-01). Normalize
          // the drag into the point's CRS instead.
          const QVector<QgsGcpPoint> &sessionGcps = mGeorefSession.gcps();
          const QgsCoordinateReferenceSystem storeCrs =
            ( row >= 0 && row < sessionGcps.size()
              && sessionGcps.at( row ).destinationPointCrs().isValid() )
              ? sessionGcps.at( row ).destinationPointCrs()
              : destCrs;
          const RsGeorefGcpDestination normalized =
            rsGeorefNormalizeGcpDestination(
              destPick,
              mDstRaster ? mDstRaster->crs() : QgsCoordinateReferenceSystem(),
              storeCrs,
              QgsProject::instance() ? QgsProject::instance()->transformContext()
                                     : QgsCoordinateTransformContext() );
          if ( normalized.refuse )
          {
            accepted = false;
            if ( statusBar() )
              statusBar()->showMessage(
                tr( "Cannot transform the dragged target point into the destination CRS — move discarded" ), 6000 );
          }
          else
          {
            mGeorefSession.setGcpDestination( row, normalized.point );
          }
        }
      }
      if ( !accepted )
        mMovingPoint->moveTo( mMoveOrigin, type );
    }
    mMovingPoint = nullptr;
  }
  QgsGeorefDataPoint *point = findDataPoint( p, type );
  if ( point ) point->setHovered( true );
  if ( mHoveredPoint && point != mHoveredPoint ) mHoveredPoint->setHovered( false );
  mHoveredPoint = point;
}

void QgsGeorefShellWindow::cancelPoint( const QgsPointXY &p )
{
  const bool isSrc = ( sender() == mToolMoveSrc );
  const auto type = isSrc ? QgsGcpPoint::PointType::Source : QgsGcpPoint::PointType::Destination;
  QgsGeorefToolMovePoint *tool = isSrc ? mToolMoveSrc : mToolMoveDst;
  if ( mMovingPoint )
  {
    const QgsPointXY origin = ( tool && !tool->startPoint().isEmpty() ) ? tool->startPoint() : mMoveOrigin;
    if ( type == QgsGcpPoint::PointType::Source ) mMovingPoint->setSourcePoint( origin );
    else mMovingPoint->setDestinationPoint( origin );
  }
  if ( tool ) tool->setStartPoint( QgsPointXY() );
  mMovingPoint = nullptr;
  QgsGeorefDataPoint *point = findDataPoint( p, type );
  if ( point ) point->setHovered( true );
  if ( mHoveredPoint && point != mHoveredPoint ) mHoveredPoint->setHovered( false );
  mHoveredPoint = point;
}

void QgsGeorefShellWindow::hoverPoint( const QgsPointXY &p )
{
  const auto type = ( sender() == mToolDeleteSrc )
                      ? QgsGcpPoint::PointType::Source : QgsGcpPoint::PointType::Destination;
  QgsGeorefDataPoint *point = findDataPoint( p, type );
  if ( point ) point->setHovered( true );
  if ( mHoveredPoint && point != mHoveredPoint ) mHoveredPoint->setHovered( false );
  mHoveredPoint = point;
}

void QgsGeorefShellWindow::deletePointAt( const QgsPointXY &p )
{
  const auto type = ( sender() == mToolDeleteSrc )
                      ? QgsGcpPoint::PointType::Source : QgsGcpPoint::PointType::Destination;
  QgsGeorefDataPoint *dp = findDataPoint( p, type );
  if ( !dp ) return;
  if ( mHoveredPoint == dp ) { mHoveredPoint->setHovered( false ); mHoveredPoint = nullptr; }
  if ( mMovingPoint == dp ) mMovingPoint = nullptr;
  mGeorefSession.removeGcpAt( mDataPoints.indexOf( dp ) );
}
