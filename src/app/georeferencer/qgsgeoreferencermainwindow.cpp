#include "qgsgeoreferencermainwindow.h"
#include "shell/rs_session_map_workspace.h"

#include <QAction>
#include <QCoreApplication>
#include <QFileDialog>
#include <QFileInfo>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QSplitter>
#include <QStatusBar>
#include <QThread>
#include <QToolBar>
#include <QWidget>

#include <memory>
#include <utility>

#include "core/sicnu_logging.h"
#include "dialogs/dialog_help_catalog.h"
#include "qgis.h"
#include "qgsapplication.h"
#include "qgscoordinatereferencesystem.h"
#include "qgsmapcanvas.h"
#include "qgsmessagelog.h"
#include "qgsrasterlayer.h"
#include "rs_sift_dialog.h"
#include "rs_sift_task.h"
#include "rs_template_match_dialog.h"
#include "rs_template_matcher.h"
#include "rs_twincanvas_sync_controller.h"

#include "jobs/job_types.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "processing/framework/task_center.h"

#include "qgsfeedback.h"
#include "qgsrasterchangecoords.h"
#include "qgsrectangle.h"
#include "app/sicnu_icons.h"

namespace
{

template <typename T>
std::shared_ptr<T> makeThreadSafeQObject( T *raw )
{
  return std::shared_ptr<T>( raw, []( T *obj ) {
    if ( !obj )
      return;
    if ( QThread::currentThread() == obj->thread() )
      delete obj;
    else
      obj->deleteLater();
  } );
}

} // namespace

QgsGeoreferencerMainWindow::~QgsGeoreferencerMainWindow()
{
  for ( const long taskId : std::as_const( mActiveMatchTaskIds ) )
  {
    if ( taskId >= 0 )
      sicnu::TaskCenter::instance().cancelTask( taskId );
  }
  mActiveMatchTaskIds.clear();
}

QgsGeoreferencerMainWindow::QgsGeoreferencerMainWindow( QgisInterface *iface, QWidget *parent )
  : QgsGeorefShellWindow( iface, parent )
{
  SICNU_LOG_INFO( SicnuLogTags::Georeferencing, QStringLiteral( "Image 2 Image georef window opened" ) );
  setWindowTitle( tr( "Image Registration · Image 2 Image" ) );
  resize( 1200, 800 );
  setWhatsThis( SicnuDialogHelp::htmlForTool( QStringLiteral( "georef_i2i" ), windowTitle() ) );
  setToolTip( SicnuDialogHelp::shortForTool( QStringLiteral( "georef_i2i" ), windowTitle() ) );

  setupMenus();
  setupToolbars();
  setupStatusBar( QStringLiteral( "rsGeorefCoordLabel" ),
                  QStringLiteral( "rsGeorefCrsLabel" ),
                  QStringLiteral( "rsGeorefRmsLabel" ) );
  setupCentralWidget();
  finishCommonSetup( RsGeorefParamsPanel::Profile::ImageToImage,
                     QStringLiteral( "rsGcpDock" ),
                     QStringLiteral( "rsParamDock" ) );
}

void QgsGeoreferencerMainWindow::setupCentralWidget()
{
  auto *split = new QSplitter( Qt::Horizontal, this );
  split->setObjectName( QStringLiteral( "rsGeorefSplitter" ) );

  mSrcCanvas = new QgsMapCanvas( this );
  mSrcCanvas->setObjectName( QStringLiteral( "rsSrcCanvas" ) );
  mSrcCanvas->setCanvasColor( Qt::white );
  mSrcCanvas->setToolTip( tr(
    "Source image canvas (SRC / Warp): loads the image to correct.\n"
    "When adding a GCP, click the source point here first, then the conjugate point on the REF side (no coordinate form pops up).")  );

  mDstCanvas = new QgsMapCanvas( this );
  mDstCanvas->setObjectName( QStringLiteral( "rsRefCanvas" ) );
  mDstCanvas->setCanvasColor( Qt::white );
  mDstCanvas->setToolTip( tr(
    "Reference image canvas (REF / Base): loads the registered reference image.\n"
    "When adding a GCP, click the conjugate position corresponding to the source point here to complete the control point pair.")  );

  QWidget *srcPanel = makeCanvasPanel(
    mSrcCanvas, &mSrcLayerLabel,
    tr( "Source (Warp)" ),
    QStringLiteral( "rsSrcCanvasPanel" ),
    QStringLiteral( "rsSrcLayerLabel" ) );
  QWidget *refPanel = makeCanvasPanel(
    mDstCanvas, &mDstLayerLabel,
    tr( "Base" ),
    QStringLiteral( "rsRefCanvasPanel" ),
    QStringLiteral( "rsRefLayerLabel" ) );
  // Role-specific empty captions (makeCanvasPanel used role as prefix once).
  updateSourceLayerCaption();
  updateDestLayerCaption( QString() );

  split->addWidget( srcPanel );
  split->addWidget( refPanel );
  split->setStretchFactor( 0, 1 );
  split->setStretchFactor( 1, 1 );
  setCentralWidget( split );

  mSyncCtl = new RsTwinCanvasSyncController( mSrcCanvas, mDstCanvas, this );
  // Default OFF: linking extents across different CRS/geotransforms corrupts
  // dual-canvas map picks (e.g. REF X becoming large negative).
  if ( mSyncCtl )
    mSyncCtl->setEnabled( false );
  if ( mSyncZoomAction )
  {
    mSyncZoomAction->setCheckable( true );
    mSyncZoomAction->setChecked( false );
    mSyncZoomAction->setToolTip( tr(
      "Sync zoom (off by default): use only when SRC and REF share a CRS and similar extents.\n"
      "Keep Sync zoom off for already-registered image pairs, otherwise picked coordinates scramble and residuals go wild.")  );
    connect( mSyncZoomAction, &QAction::toggled, this, [this]( bool on ) {
      if ( mSyncCtl )
        mSyncCtl->setEnabled( on );
      if ( on && statusBar() )
        statusBar()->showMessage(
          tr( "Sync zoom enabled — confirm both sides share the same CRS, otherwise GCP coordinates may be wrong" ), 6000 );
    } );
  }
}

void QgsGeoreferencerMainWindow::setupMenus()
{
  QMenu *fileMenu = createFileMenu();
  fileMenu->addSeparator();
  mOpenRefFileAction = fileMenu->addAction(
    tr( "Load reference raster from file..." ),
    this, QOverload<>::of( &QgsGeoreferencerMainWindow::loadReferenceRaster ) );
  mOpenRefFileAction->setToolTip( tr(
    "Opens the reference image from a file into the right REF (Base) side, as the GCP target and alignment base.")  );
  mOpenRefFileAction->setStatusTip( mOpenRefFileAction->toolTip() );
  mOpenRefLayerAction = fileMenu->addAction(
    tr( "Load reference from project layer..." ),
    this, &QgsGeoreferencerMainWindow::loadReferenceFromProjectLayer );
  mOpenRefLayerAction->setToolTip( tr(
    "Chooses a raster from the main project layer list as the reference image (Base).")  );
  mOpenRefLayerAction->setStatusTip( mOpenRefLayerAction->toolTip() );
  fileMenu->addSeparator();
  auto *loadPts = fileMenu->addAction( tr( "Load .points..." ), this, &QgsGeorefShellWindow::loadPoints );
  loadPts->setToolTip( tr( "Import a saved control point file." ) );
  auto *savePts = fileMenu->addAction( tr( "Save .points..." ), this, &QgsGeorefShellWindow::savePoints );
  savePts->setToolTip( tr( "Exports the current control points; unsaved changes are flagged before the window closes." ) );
  fileMenu->addSeparator();
  fileMenu->addAction( tr( "Close" ), this, &QWidget::close )->setToolTip( tr( "Closes this window (does not affect Image to Map)." ) );
  addStandardMenuBar();
}

void QgsGeoreferencerMainWindow::setupToolbars()
{
  mToolBar = addToolBar( tr( "Tools" ) );
  mToolBar->setObjectName( QStringLiteral( "rsGeorefToolBar" ) );
  mToolBar->setMovable( false );
  mToolBar->setToolTip( tr( "Image-to-Image tool: navigation, two-image registration, SIFT and run." ) );

  addCanvasNavigationActions( mToolBar, QStringLiteral( "rsGeoref" ) );
  mToolBar->addSeparator();
  addGcpEditActions( mToolBar, QStringLiteral( "rsGeoref" ) );
  mToolBar->addSeparator();

  mSyncZoomAction = mToolBar->addAction(
    QIcon( SicnuIcons::kRSterCLc ), tr( "Sync Zoom" ) );
  mSyncZoomAction->setObjectName( QStringLiteral( "rsGeorefSyncZoomAction" ) );
  mSyncZoomAction->setToolTip( tr(
    "Sync zoom (off by default): enable only when both sides share a CRS and similar extents.\n"
    "With different CRSs, linking scrambles picked coordinates.")  );
  mSyncZoomAction->setStatusTip( mSyncZoomAction->toolTip() );
  mSyncZoomAction->setWhatsThis( mSyncZoomAction->toolTip() );

  mSiftAction = mToolBar->addAction(
    QIcon( SicnuIcons::kRSterCLc ),
    tr( "SIFT Auto Matching" ),
    this, &QgsGeoreferencerMainWindow::runSiftMatch );
  mSiftAction->setObjectName( QStringLiteral( "rsGeorefSiftAction" ) );
  mSiftAction->setToolTip( tr(
    "SIFT auto-matching: SRC and the reference image must be open. After feature extraction and inlier filtering, GCPs can be added in batch.\n"
    "Needs OpenCV; provided by Image to Image only.")  );
  mSiftAction->setStatusTip( mSiftAction->toolTip() );
  mSiftAction->setWhatsThis( mSiftAction->toolTip() );

  mTemplateMatchAction = mToolBar->addAction(
    QIcon( SicnuIcons::kSelect ),
    tr( "Template Matching" ),
    this, &QgsGeoreferencerMainWindow::runTemplateMatch );
  mTemplateMatchAction->setObjectName( QStringLiteral( "rsGeorefTemplateMatchAction" ) );
  mTemplateMatchAction->setToolTip( tr(
    "Template matching (NCC): predicts the reference search area from the source image's initial geocoordinates, then runs correlation matching.\n"
    "Suits remote-sensing imagery with approximate coordinates; grid sampling or existing rough GCPs serve as seeds. Needs OpenCV.")  );
  mTemplateMatchAction->setStatusTip( mTemplateMatchAction->toolTip() );
  mTemplateMatchAction->setWhatsThis( mTemplateMatchAction->toolTip() );

  addApplyAction( mToolBar, QStringLiteral( "rsGeorefApplyAction" ) );
}

QString QgsGeoreferencerMainWindow::windowHelpText() const
{
  return tr(
    "<b>Image Registration · Image 2 Image</b><br>"
    "Two-image registration: source image (Warp) on the left, reference image (Base) on the right.<br><br>"
    "<b>Typical Workflow</b><br>"
    "1. Open the source image: from a file or a main project layer<br>"
    "2. Open the reference image: from a file or a main project layer<br>"
    "3. Add / Move / Delete GCP become available once both sides are open<br>"
    "4. Navigation: pan / zoom in / zoom out; fit source / fit reference / fit both<br>"
    "5. Press Add GCP: SRC first, then REF (right-click to cancel an unfinished source point)<br>"
    "6. Optionally: template matching (needs SRC initial coordinates) / SIFT, Sync zoom → set output → run<br><br>"
    "No RPC (use Image to Map for RPC)." );
}

void QgsGeoreferencerMainWindow::runSiftMatch()
{
#ifndef SICNU_HAS_OPENCV
  statusBar()->showMessage( tr( "OpenCV unavailable — SIFT disabled" ), 5000 );
  return;
#else
  if ( !mRefRaster )
  {
    statusBar()->showMessage( tr( "First use File → Load reference raster..." ), 5000 );
    return;
  }
  if ( mSourceRasterPath.isEmpty() )
  {
    statusBar()->showMessage( tr( "Open the SRC image first" ), 5000 );
    return;
  }
  RsSiftDialog dlg( this );
  if ( dlg.exec() != QDialog::Accepted )
    return;

  // Freeze the image identity and source pixel->map mapping this run refers
  // to. The completion callback used to read the live SRC path / REF layer,
  // so switching either image while the task ran mapped the old raster's
  // pixels through the new image's geotransform and attached the new CRS
  // (F-S-app-georeferencer-03-01).
  const QString siftSrcPath = mSourceRasterPath;
  const QString siftRefPath = mRefRaster->source();
  const QgsCoordinateReferenceSystem siftPointCrs =
    ( mRefRaster->isValid() && mRefRaster->crs().isValid() )
      ? mRefRaster->crs()
      : ( mParamsPanel ? mParamsPanel->destCrs() : QgsCoordinateReferenceSystem() );
  QgsRasterChangeCoords siftSrcCoords;
  siftSrcCoords.loadRaster( siftSrcPath );
  const bool siftSrcHasGeo = siftSrcCoords.hasExistingGeoreference();
  const QgsRectangle siftSrcExtent =
    ( mSrcRaster && mSrcRaster->isValid() ) ? mSrcRaster->extent() : QgsRectangle();
  const int siftSrcWidth = mSrcRaster ? mSrcRaster->width() : 0;
  const int siftSrcHeight = mSrcRaster ? mSrcRaster->height() : 0;

  // UI-08-F07 (#2339): co-own RsSiftTask via thread-safe shared_ptr so neither
  // window destruction, immediate completion before connect(), nor app teardown
  // without a terminal signal can leak or UAF the task.
  auto task = makeThreadSafeQObject( new RsSiftTask( siftSrcPath,
                                                     siftRefPath,
                                                     siftPointCrs,
                                                     dlg.params() ) );

  sicnu::jobs::JobRequest req;
  req.algorithmId = "module:georef:sift";
  req.title = tr( "SIFT Matching" ).toStdString();
  req.source = "module";
  req.exclusive = true;

  const long taskId = sicnu::TaskCenter::instance().submitJob(
    req,
    [task]( const sicnu::jobs::JobRequest &,
            sicnu::operators::RSOperatorContext &ctx ) {
      ctx.logInfo( "Running SIFT matching" );
      ctx.reportProgress( 0.0, "SIFT" );
      const bool ok = task->run();
      if ( ctx.isCancelled() || !ok )
      {
        if ( ctx.isCancelled() || task->result().errorMessage.contains( QStringLiteral( "cancel" ), Qt::CaseInsensitive ) )
        {
          throw sicnu::operators::RSOperatorError(
            sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
        }
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::ComputationError,
          task->result().errorMessage.isEmpty()
            ? "SIFT failed"
            : task->result().errorMessage.toStdString() );
      }
      Json::Value result( Json::objectValue );
      result["totalMatches"] = task->result().totalMatches;
      result["inliers"] = static_cast<int>( task->result().inliers.size() );
      result["inlierRatio"] = task->result().inlierRatio;
      return result;
    },
    [task]() { task->cancel(); },
    /*autoLoad=*/false );

  // submitJob fails (shutdown / queue full) without ever running the job or
  // emitting taskUpdated: shared_ptr cleans up task automatically.
  if ( taskId < 0 )
  {
    statusBar()->showMessage( tr( "SIFT matching could not be scheduled" ), 5000 );
    return;
  }

  mActiveMatchTaskIds.append( taskId );

  auto conn = std::make_shared<QMetaObject::Connection>();
  auto handled = std::make_shared<bool>( false );
  QPointer<QgsGeoreferencerMainWindow> self( this );
  auto finishSift =
    [self, task, taskId, conn, handled, siftSrcPath, siftRefPath, siftPointCrs,
     siftSrcCoords, siftSrcHasGeo, siftSrcExtent, siftSrcWidth, siftSrcHeight]( const sicnu::AlgorithmTaskInfo &info ) {
      if ( info.taskId != taskId )
        return;
      if ( !sicnu::isTerminalStatus( info.status ) )
        return;
      if ( *handled )
        return;
      *handled = true;

      // Copy state before disconnecting: disconnect() may destroy this slot
      // closure once Qt drops the connection.
      const auto r = task->result();
      const QPointer<QgsGeoreferencerMainWindow> win = self;
      const QString srcPathCopy = siftSrcPath;
      const QString refPathCopy = siftRefPath;
      const QgsCoordinateReferenceSystem pointCrs = siftPointCrs;
      const QgsRasterChangeCoords srcCoordsCopy = siftSrcCoords;
      const bool srcHasGeoCopy = siftSrcHasGeo;
      const QgsRectangle srcExtentCopy = siftSrcExtent;
      const int srcWidthCopy = siftSrcWidth;
      const int srcHeightCopy = siftSrcHeight;

      if ( *conn )
      {
        const QMetaObject::Connection toDisconnect = *conn;
        *conn = QMetaObject::Connection();
        QObject::disconnect( toDisconnect );
      }

      if ( !win )
        return; // window closed: results are moot, shared_ptr frees resources
      win->mActiveMatchTaskIds.removeAll( taskId );

      if ( win->mSourceRasterPath != srcPathCopy
           || !win->mRefRaster || win->mRefRaster->source() != refPathCopy )
      {
        win->statusBar()->showMessage(
          tr( "SIFT results discarded: the source or reference image changed while matching" ), 6000 );
        return;
      }

      if ( info.status == sicnu::TaskStatus::Canceled )
      {
        win->statusBar()->showMessage( tr( "SIFT cancelled" ), 3000 );
        return;
      }
      if ( info.status != sicnu::TaskStatus::Completed || !r.ok() )
      {
        win->statusBar()->showMessage(
          tr( "SIFT failed: %1" )
            .arg( r.errorMessage.isEmpty()
                    ? ( !info.errorMessage.isEmpty() ? info.errorMessage
                                                    : tr( "Unknown error" ) )
                    : r.errorMessage ),
          5000 );
        return;
      }

      const QString msg = tr( "Found %1 matches, %2 inliers (%3%). Accept all of them?" )
                            .arg( r.totalMatches )
                            .arg( r.inliers.size() )
                            .arg( int( r.inlierRatio * 100 ) );
      if ( QMessageBox::question( win.data(), tr( "SIFT Matching Results" ), msg ) != QMessageBox::Yes )
        return;
      if ( !win )
        return;
      QVector<QgsGcpPoint> pairs;
      pairs.reserve( r.inliers.size() );
      auto srcPxToMap = [srcCoordsCopy, srcHasGeoCopy, srcExtentCopy, srcWidthCopy, srcHeightCopy]( const QgsPointXY &px ) -> QgsPointXY {
        if ( srcHasGeoCopy )
          return srcCoordsCopy.toXY( px );
        if ( srcWidthCopy > 0 && srcHeightCopy > 0 && srcExtentCopy.width() > 0 && srcExtentCopy.height() > 0 )
        {
          const double resX = srcExtentCopy.width() / srcWidthCopy;
          const double resY = srcExtentCopy.height() / srcHeightCopy;
          return QgsPointXY( srcExtentCopy.xMinimum() + px.x() * resX,
                             srcExtentCopy.yMaximum() - px.y() * resY );
        }
        return QgsPointXY( px.x(), -px.y() );
      };
      for ( const auto &m : r.inliers )
      {
        pairs.append( QgsGcpPoint( srcPxToMap( m.srcPx ), m.dstWorld, pointCrs, true ) );
      }
      // Accepted matches go straight into the session (sole GCP owner).
      win->georefSession().appendGcps( pairs );
      QJsonObject o {
        { QStringLiteral( "event" ),        QStringLiteral( "sift_match" ) },
        { QStringLiteral( "matches" ),      r.totalMatches },
        { QStringLiteral( "inliers" ),      int( r.inliers.size() ) },
        { QStringLiteral( "inlier_ratio" ), r.inlierRatio },
      };
      QgsMessageLog::logMessage(
        QString::fromUtf8( QJsonDocument( o ).toJson( QJsonDocument::Compact ) ),
        QStringLiteral( "Georeferencer" ),
        Qgis::MessageLevel::Info );
    };

  *conn = connect( &sicnu::TaskCenter::instance(), &sicnu::TaskCenter::taskUpdated,
                   QCoreApplication::instance(), finishSift );
  // Defend against a task reaching a terminal state before connect() ran.
  const sicnu::AlgorithmTaskInfo currentInfo = sicnu::TaskCenter::instance().getTaskInfo( taskId );
  if ( currentInfo.taskId == taskId && sicnu::isTerminalStatus( currentInfo.status ) )
    finishSift( currentInfo );

  statusBar()->showMessage( tr( "SIFT matching..." ), 3000 );
#endif
}

void QgsGeoreferencerMainWindow::runTemplateMatch()
{
#ifndef SICNU_HAS_OPENCV
  statusBar()->showMessage( tr( "OpenCV unavailable — template matching disabled" ), 5000 );
  return;
#else
  if ( !mRefRaster )
  {
    statusBar()->showMessage( tr( "First use File → Load reference raster..." ), 5000 );
    return;
  }
  if ( mSourceRasterPath.isEmpty() )
  {
    statusBar()->showMessage( tr( "Open the SRC image first" ), 5000 );
    return;
  }

  RsTemplateMatchDialog dlg( this );
  if ( dlg.exec() != QDialog::Accepted )
    return;

  RsTemplateMatcher::Params params = dlg.params();
  QVector<QgsPointXY> seeds;
  if ( params.seedMode == RsTemplateMatcher::SeedMode::ExistingSeeds )
  {
    if ( georefSession().gcps().isEmpty() )
    {
      statusBar()->showMessage( tr( "Seed mode needs at least one existing GCP" ), 5000 );
      return;
    }
    // Enabled source points of the session's GCP list are the match seeds.
    // Convert session map coords -> pixel col/row via full geotransform (GEOREF-3).
    QgsRasterChangeCoords seedCoords;
    bool seedHasGeo = false;
    if ( !mSourceRasterPath.isEmpty() )
    {
      seedCoords.loadRaster( mSourceRasterPath );
      seedHasGeo = seedCoords.hasExistingGeoreference();
    }
    for ( const QgsGcpPoint &g : georefSession().gcps() )
    {
      if ( g.isEnabled() )
      {
        const QgsPointXY srcPt = g.sourcePoint();
        QgsPointXY srcPx;
        if ( seedHasGeo )
          srcPx = seedCoords.toColumnLine( srcPt );
        else if ( mSrcRaster && mSrcRaster->isValid() )
        {
          const auto extent = mSrcRaster->extent();
          const int w = mSrcRaster->width();
          const int h = mSrcRaster->height();
          if ( w > 0 && h > 0 && extent.width() > 0 && extent.height() > 0 )
          {
            const double resX = extent.width() / w;
            const double resY = extent.height() / h;
            const double col = ( srcPt.x() - extent.xMinimum() ) / resX;
            const double row = ( extent.yMaximum() - srcPt.y() ) / resY;
            srcPx = QgsPointXY( col, row );
          }
          else
          {
            srcPx = QgsPointXY( srcPt.x(), -srcPt.y() );
          }
        }
        else
        {
          srcPx = QgsPointXY( srcPt.x(), -srcPt.y() );
        }
        seeds.append( srcPx );
      }
    }
    if ( seeds.isEmpty() )
    {
      statusBar()->showMessage( tr( "No seed points available" ), 5000 );
      return;
    }
  }

  // UI-08-F07 (#2339): co-own result holder and feedback via shared_ptr so
  // window destruction, immediate completion before connect(), or app teardown
  // without a terminal signal can never leak or UAF them.
  auto resultHolder = std::make_shared<RsTemplateMatcher::Result>();
  auto fb = makeThreadSafeQObject( new QgsFeedback );
  auto paramsCopy = params;
  auto seedsCopy = seeds;
  const QString srcPath = mSourceRasterPath;
  const QString refPath = mRefRaster->source();
  const QgsCoordinateReferenceSystem destCrs = mParamsPanel ? mParamsPanel->destCrs() : QgsCoordinateReferenceSystem();
  // Freeze what the finished matches refer to: the SRC pixels were read from
  // srcPath and dstWorld is in the REF raster's CRS. Reading the live SRC /
  // REF in the completion callback mapped old pixels through a new
  // geotransform after an image switch (F-S-app-georeferencer-03-01).
  const QgsCoordinateReferenceSystem pointCrs =
    ( mRefRaster->isValid() && mRefRaster->crs().isValid() ) ? mRefRaster->crs() : destCrs;
  QgsRasterChangeCoords srcCoords;
  srcCoords.loadRaster( srcPath );
  const bool srcHasGeo = srcCoords.hasExistingGeoreference();
  const QgsRectangle srcExtent = ( mSrcRaster && mSrcRaster->isValid() ) ? mSrcRaster->extent() : QgsRectangle();
  const int srcWidth = mSrcRaster ? mSrcRaster->width() : 0;
  const int srcHeight = mSrcRaster ? mSrcRaster->height() : 0;

  sicnu::jobs::JobRequest req;
  req.algorithmId = "module:georef:template_match";
  req.title = tr( "Template Matching" ).toStdString();
  req.source = "module";
  req.exclusive = true;

  const long taskId = sicnu::TaskCenter::instance().submitJob(
    req,
    [resultHolder, fb, paramsCopy, seedsCopy, srcPath, refPath, destCrs](
      const sicnu::jobs::JobRequest &,
      sicnu::operators::RSOperatorContext &ctx ) {
      Q_UNUSED( destCrs );
      ctx.logInfo( "Running geo-initialized template matching (NCC)" );
      ctx.reportProgress( 0.0, "Template match" );
      RsTemplateMatcher matcher( fb.get() );
      *resultHolder = matcher.run( srcPath, refPath, destCrs, paramsCopy, seedsCopy );
      if ( ctx.isCancelled() || resultHolder->errorMessage == QStringLiteral( "cancelled" ) )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
      }
      if ( !resultHolder->ok() )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::ComputationError,
          resultHolder->errorMessage.toStdString() );
      }
      Json::Value result( Json::objectValue );
      result["accepted"] = resultHolder->accepted;
      result["attempted"] = resultHolder->attempted;
      return result;
    },
    [fb]() { fb->cancel(); },
    /*autoLoad=*/false );

  // submitJob fails (shutdown / queue full) without ever running the job or
  // emitting taskUpdated: shared_ptr cleans up resultHolder and fb automatically.
  if ( taskId < 0 )
  {
    statusBar()->showMessage( tr( "Template matching could not be scheduled" ), 5000 );
    return;
  }

  mActiveMatchTaskIds.append( taskId );

  auto conn = std::make_shared<QMetaObject::Connection>();
  auto handled = std::make_shared<bool>( false );
  QPointer<QgsGeoreferencerMainWindow> self( this );
  auto finishTemplate =
    [self, resultHolder, fb, taskId, conn, handled, srcPath, refPath, pointCrs,
     srcCoords, srcHasGeo, srcExtent, srcWidth, srcHeight]( const sicnu::AlgorithmTaskInfo &info ) {
      if ( info.taskId != taskId )
        return;
      if ( !sicnu::isTerminalStatus( info.status ) )
        return;
      if ( *handled )
        return;
      *handled = true;

      // Copy state before disconnecting: disconnect() may destroy this slot
      // closure once Qt drops the connection.
      const auto r = *resultHolder;
      const QPointer<QgsGeoreferencerMainWindow> win = self;
      const QString srcPathCopy = srcPath;
      const QString refPathCopy = refPath;
      const QgsCoordinateReferenceSystem pointCrsCopy = pointCrs;
      const QgsRasterChangeCoords srcCoordsCopy = srcCoords;
      const bool srcHasGeoCopy = srcHasGeo;
      const QgsRectangle srcExtentCopy = srcExtent;
      const int srcWidthCopy = srcWidth;
      const int srcHeightCopy = srcHeight;

      if ( *conn )
      {
        const QMetaObject::Connection toDisconnect = *conn;
        *conn = QMetaObject::Connection();
        QObject::disconnect( toDisconnect );
      }

      if ( !win )
        return; // window closed: results are moot, shared_ptr frees resources
      win->mActiveMatchTaskIds.removeAll( taskId );

      if ( win->mSourceRasterPath != srcPathCopy
           || !win->mRefRaster || win->mRefRaster->source() != refPathCopy )
      {
        win->statusBar()->showMessage(
          tr( "Template-matching results discarded: the source or reference image changed while matching" ), 6000 );
        return;
      }

      if ( info.status == sicnu::TaskStatus::Canceled )
      {
        win->statusBar()->showMessage( tr( "Template matching cancelled" ), 3000 );
        return;
      }
      if ( info.status != sicnu::TaskStatus::Completed || !r.ok() )
      {
        win->statusBar()->showMessage(
          tr( "Template matching failed: %1" )
            .arg( r.errorMessage.isEmpty()
                    ? ( !info.errorMessage.isEmpty() ? info.errorMessage
                                                    : tr( "Unknown error" ) )
                    : r.errorMessage ),
          6000 );
        return;
      }

      const QString msg = tr( "Tried %1 points, accepted %2 match pairs. Write them into the GCP list?" )
                            .arg( r.attempted )
                            .arg( r.accepted );
      if ( QMessageBox::question( win.data(), tr( "Template Matching Results" ), msg ) != QMessageBox::Yes )
        return;
      if ( !win )
        return;

      QVector<QgsGcpPoint> pairs;
      pairs.reserve( r.matches.size() );
      auto srcPxToMap = [srcCoordsCopy, srcHasGeoCopy, srcExtentCopy, srcWidthCopy, srcHeightCopy]( const QgsPointXY &px ) -> QgsPointXY {
        if ( srcHasGeoCopy )
          return srcCoordsCopy.toXY( px );
        if ( srcWidthCopy > 0 && srcHeightCopy > 0 && srcExtentCopy.width() > 0 && srcExtentCopy.height() > 0 )
        {
          const double resX = srcExtentCopy.width() / srcWidthCopy;
          const double resY = srcExtentCopy.height() / srcHeightCopy;
          return QgsPointXY( srcExtentCopy.xMinimum() + px.x() * resX,
                             srcExtentCopy.yMaximum() - px.y() * resY );
        }
        return QgsPointXY( px.x(), -px.y() );
      };
      for ( const auto &m : r.matches )
      {
        pairs.append( QgsGcpPoint( srcPxToMap( m.srcPx ), m.dstWorld, pointCrsCopy, true ) );
      }
      // Accepted matches go straight into the session (sole GCP owner).
      win->georefSession().appendGcps( pairs );

      QJsonObject o {
        { QStringLiteral( "event" ),     QStringLiteral( "template_match" ) },
        { QStringLiteral( "attempted" ), r.attempted },
        { QStringLiteral( "accepted" ),  r.accepted },
      };
      QgsMessageLog::logMessage(
        QString::fromUtf8( QJsonDocument( o ).toJson( QJsonDocument::Compact ) ),
        QStringLiteral( "Georeferencer" ),
        Qgis::MessageLevel::Info );
      win->statusBar()->showMessage(
        tr( "Added %1 template-matching GCPs" ).arg( r.accepted ), 5000 );
    };

  *conn = connect( &sicnu::TaskCenter::instance(), &sicnu::TaskCenter::taskUpdated,
                   QCoreApplication::instance(), finishTemplate );
  // Defend against a task reaching a terminal state before connect() ran.
  const sicnu::AlgorithmTaskInfo currentInfo = sicnu::TaskCenter::instance().getTaskInfo( taskId );
  if ( currentInfo.taskId == taskId && sicnu::isTerminalStatus( currentInfo.status ) )
    finishTemplate( currentInfo );

  statusBar()->showMessage( tr( "Template matching..." ), 3000 );
#endif
}

void QgsGeoreferencerMainWindow::loadReferenceRaster()
{
  const QString path = QFileDialog::getOpenFileName(
    this, tr( "Load reference raster" ), QString(),
    tr( "Raster (*.tif *.tiff *.img *.jp2);;All files (*)" ) );
  if ( path.isEmpty() )
    return;
  loadReferenceRaster( path );
}

void QgsGeoreferencerMainWindow::loadReferenceFromProjectLayer()
{
  QgsRasterLayer *picked = pickProjectRasterLayer(
    tr( "Select Reference Image from Main Project (Base)" ) );
  if ( !picked )
    return;
  loadReferenceRaster( picked->source() );
  // Prefer project layer display name on caption if path load used basename.
  if ( mRefRaster && mRefRaster->isValid() && !picked->name().isEmpty() )
  {
    // Layer was created with file basename; caption already set — refresh name tip.
    updateDestLayerCaption(
      picked->name(),
      tr( "Reference image (Base) — from a main project layer\nLayer: %1\nPath: %2" )
        .arg( picked->name(), picked->source() ) );
  }
}

bool QgsGeoreferencerMainWindow::loadReferenceRaster( const QString &path )
{
  auto *layer = new QgsRasterLayer( path, QFileInfo( path ).completeBaseName(), QStringLiteral( "gdal" ) );
  if ( !layer->isValid() )
  {
    delete layer;
    layer = new QgsRasterLayer( path, QFileInfo( path ).completeBaseName() );
  }
  if ( !layer->isValid() )
  {
    SICNU_LOG_ERROR( SicnuLogTags::Georeferencing, QString( "Failed to open reference raster: %1" ).arg( path ) );
    delete layer;
    if ( statusBar() )
      statusBar()->showMessage( tr( "Cannot open the reference image: %1" ).arg( path ), 5000 );
    return false;
  }
  if ( mDstSession )
  {
    if ( mRefRaster )
    {
      // #1180 / #1050 residual: settle the canvas render job before freeing
      // the previous layer — removeLayer alone only syncs the layer list;
      // an in-flight parallel job still holds raw pointers into it.
      if ( mDstCanvas )
        mDstCanvas->stopRenderingAndSettle();
      mDstSession->removeLayer( mRefRaster );
      mRefRaster->deleteLater();
      mRefRaster = nullptr;
      mDstRaster = nullptr;
    }
    mDstSession->addLayer( layer, true );
  }
  else if ( mLayerStore )
    mLayerStore->addMapLayer( layer );
  mRefRaster = layer;
  mRefRasterPath = path;
  mDstRaster = layer;
  mDestRasterPath = path;

  if ( mDstCanvas )
  {
    // Always use the REF layer CRS as the canvas CRS so map picks are in
    // the image's native coordinates (not project CRS).
    if ( layer->crs().isValid() )
      mDstCanvas->setDestinationCrs( layer->crs() );
    if ( mDstSession )
      mDstSession->zoomToLayer( layer );
    else
    {
      mDstCanvas->setLayers( { layer } );
      mDstCanvas->setExtent( layer->extent() );
      mDstCanvas->refresh();
    }
  }
  // Align target CRS with reference image.
  if ( mParamsPanel && layer->crs().isValid() )
    mParamsPanel->setDestCrs( layer->crs() );

  updateDestLayerCaption(
    layer->name(),
    tr( "Reference image (Base)\nLayer: %1\nPath: %2\nCRS: %3" )
      .arg( layer->name(), path,
            layer->crs().isValid() ? layer->crs().authid() : tr( "—" ) ) );
  updateGcpTableRasterPaths();
  updateToolAvailability();
  refreshFit();
  mGeorefSession.saveWorkflow( captureWorkflowSnapshot() );
  if ( statusBar() )
    statusBar()->showMessage( tr( "Loaded reference image (Base): %1" ).arg( layer->name() ), 4000 );
  return true;
}

bool QgsGeoreferencerMainWindow::hasDestReady() const
{
  return mRefRaster && mRefRaster->isValid();
}

void QgsGeoreferencerMainWindow::updateToolAvailability()
{
  QgsGeorefShellWindow::updateToolAvailability();
  if ( mSiftAction )
    mSiftAction->setEnabled( hasSourceReady() && hasDestReady() );
  if ( mSyncZoomAction )
    mSyncZoomAction->setEnabled( hasSourceReady() && hasDestReady() );
}

void QgsGeoreferencerMainWindow::captureShellSpecific( RsGeoreferencingSession::WorkflowSnapshot &s ) const
{
  s.mode = static_cast<int>( RsGeorefModeToggle::ImageToImage );
  s.lastRefPath = mRefRasterPath;
  s.syncZoom = mSyncZoomAction ? mSyncZoomAction->isChecked() : false;
}

void QgsGeoreferencerMainWindow::applyShellSpecific( const RsGeoreferencingSession::WorkflowSnapshot &s )
{
  if ( !s.lastRefPath.isEmpty() )
  {
    mRefRasterPath = s.lastRefPath;
    // Caption only — full layer reload is user-driven if store was empty.
    updateDestLayerCaption(
      QFileInfo( s.lastRefPath ).fileName(),
      tr( "Reference image (Base)\nPath: %1" ).arg( s.lastRefPath ) );
  }
  if ( mSyncZoomAction )
    mSyncZoomAction->setChecked( s.syncZoom );
  updateSourceLayerCaption();
}
