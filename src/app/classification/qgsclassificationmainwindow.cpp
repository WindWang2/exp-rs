#include "qgsclassificationmainwindow.h"
#include "dialogs/dialog_help_catalog.h"

#include "data/raster/math_utils.h"
#include "processing/framework/task_center.h"
#include "core/sicnu_logging.h"
#include "rs_accuracy_dialog.h"
#include "rs_accuracy_panel.h"
#include "rs_class_def.h"
#include "rs_class_quick_list.h"
#include "rs_class_table_widget.h"
#include "rs_classification_project.h"
#include "rs_classification_split.h"
#include "rs_classification_pipeline.h"
#include "rs_classifier_kmeans.h"
#include "rs_post_process.h"
#include "rs_post_process_dialog.h"
#include "rs_post_process_task.h"
#include "rs_merge_classes_dialog.h"
#include "data/data_asset.h"
#include "data/data_manager.h"
#include "data/source_descriptor.h"
#include "rs_classifier_load_dialog.h"
#include "qgisinterface.h"
#include "rs_classifier_normalbayes.h"
#include "rs_classifier_setup_bar.h"
#include "rs_classifier_svm.h"
#include "rs_classify_session_state.h"
#include "rs_classify_step_host.h"
#include "rs_classify_stepper_bar.h"
#include "rs_classify_flowchart_widget.h"
#include "rs_classify_workflow_bridge.h"
#include "rs_classify_workflow_controller.h"
#include "rs_cross_validation.h"
#include "rs_training_data_extraction.h"
#include "rs_jm_matrix_widget.h"
#include "rs_jm_separability.h"
#include "rs_pixel_rasterizer.h"
#include "rs_pixel_window.h"
#include "rs_roi.h"
#include "rs_roi_collection.h"
#include "rs_roi_io.h"
#include "rs_roi_tool_base.h"
#include "rs_roi_tool_magicwand.h"
#include "rs_roi_tool_sam_prompt.h"
#include "rs_spectral_curve_widget.h"
#include "rs_feature_scaler.h"
#include "qgsadvanceddigitizingdockwidget.h"
#include "qgsapplication.h"
#include "qgscategorizedsymbolrenderer.h"
#include "qgscoordinatereferencesystem.h"
#include "qgsfeature.h"
#include "qgsfeatureid.h"
#include "qgsfeatureiterator.h"
#include "qgserror.h"
#include "qgsfeaturerequest.h"
#include "qgsfield.h"
#include "qgsfields.h"
#include "qgsfillsymbol.h"
#include "qgsgeometry.h"
#include "qgsmapcanvas.h"
#include "qgsmaplayer.h"
#include "qgsmapmouseevent.h"
#include "qgsmaptooldigitizefeature.h"
#include "qgsmaptoolpan.h"
#include "qgsmemoryproviderutils.h"
#include "qgsmessagelog.h"
#include "qgslayertreemodel.h"
#include "qgslayertreeview.h"
#include "qgspalettedrasterrenderer.h"
#include "qgsrasterlayer.h"
#include "qgssymbol.h"
#include "qgstaskmanager.h"
#include "qgsvectorlayer.h"
#include "qgis.h"

#include "shell/rs_session_map_workspace.h"
#include "jobs/job_types.h"
#include "operators/framework/rs_operator_context.h"
#include "operators/framework/rs_operator_error.h"
#include "geospatial/util/atomic_fs.h"
#include "geospatial/common.h"
#include "widgets/rs_scan_pool.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColor>
#include <QCoreApplication>
#include <QDateTime>
#include <QMetaObject>
#include <QPointer>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPair>
#include <QPushButton>
#include <QToolButton>
#include <QSet>
#include <QSizePolicy>
#include <QSpinBox>
#include <QScrollArea>
#include <QStatusBar>
#include <QStyle>
#include <QTableWidget>
#include <QTimer>
#include <QToolBar>
#include <QUuid>
#include <QVBoxLayout>
#include <QVector>
#include <QWidget>
#include <QWhatsThis>

#include <opencv2/ml.hpp>

#include "data/raster/gdal_dataset_wrapper.h"

#include <gdal_priv.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace
{

/// Click-select features on the sample vector layer (QGIS-like selection).
class SampleSelectTool : public QgsMapTool
{
  public:
    SampleSelectTool( QgsMapCanvas *canvas, QgsVectorLayer **layerRef )
      : QgsMapTool( canvas )
      , mLayerRef( layerRef )
    {
      setCursor( Qt::ArrowCursor );
      mToolName = QStringLiteral( "Select samples" );
    }

    void canvasReleaseEvent( QgsMapMouseEvent *e ) override
    {
      if ( !e || !mLayerRef || !*mLayerRef )
        return;
      QgsVectorLayer *vl = *mLayerRef;
      const QgsPointXY map = toMapCoordinates( e->pos() );
      // ~5 px search radius in map units
      const double mapUnitsPerPixel = canvas() && canvas()->mapUnitsPerPixel() > 0
                                        ? canvas()->mapUnitsPerPixel()
                                        : 1.0;
      const double tol = 5.0 * mapUnitsPerPixel;
      QgsRectangle search( map.x() - tol, map.y() - tol, map.x() + tol, map.y() + tol );
      QgsFeatureRequest req;
      req.setFilterRect( search );
      req.setFlags( Qgis::FeatureRequestFlag::ExactIntersect );
      QgsFeatureIterator it = vl->getFeatures( req );
      QgsFeature f;
      QgsFeatureIds ids;
      while ( it.nextFeature( f ) )
        ids.insert( f.id() );

      if ( e->modifiers() & Qt::ShiftModifier )
      {
        QgsFeatureIds cur = vl->selectedFeatureIds();
        for ( QgsFeatureId id : ids )
          cur.insert( id );
        vl->selectByIds( cur );
      }
      else if ( e->modifiers() & Qt::ControlModifier )
      {
        QgsFeatureIds cur = vl->selectedFeatureIds();
        for ( QgsFeatureId id : ids )
        {
          if ( cur.contains( id ) )
            cur.remove( id );
          else
            cur.insert( id );
        }
        vl->selectByIds( cur );
      }
      else
      {
        vl->selectByIds( ids );
      }
      if ( canvas() )
        canvas()->refresh();
    }

  private:
    QgsVectorLayer **mLayerRef = nullptr;
};

/// Fit a feature scaler on the train split and write scaled matrices +
/// the fitted scaler onto \a cfg. Returns false if fit fails.
bool fitScalerOntoConfig( const RsTrainTestSplit &split,
                          RsClassificationPipeline::Config &cfg )
{
  RsFeatureScaler scaler;
  if ( !scaler.fit( split.trainX ) )
    return false;
  cfg.trainX = scaler.transform( split.trainX );
  cfg.trainY = split.trainY;
  if ( !split.testX.empty() )
    cfg.testX = scaler.transform( split.testX );
  cfg.testY = split.testY;
  cfg.scaler = std::move( scaler );
  return true;
}

// Same admission ceiling as recomputeJmMatrix() / maxCandidates.
constexpr qint64 kRoiCandidateCeiling = 250000;
// RsTrainingDataExtraction::Options::rasterizerWindowPixels. Positive so a
// scene-sized geometry never allocates one burn mask for its whole bbox.
constexpr qint64 kRoiRasterWindowPixels = 16777216;

struct BurnedRoiPixels
{
  QVector<quint64> indices;
  qint64 pixelCount = 0;
  bool truncated = false;
};

/// Stream the burn. Indices stop at kRoiCandidateCeiling; at or under that
/// ceiling they are the same set rasterize() would return. pixelCount counts
/// every burned pixel in this pass — no second materialization.
BurnedRoiPixels burnRoiPixels( const QgsGeometry &geom,
                               const double gt[6],
                               int width,
                               int height )
{
  BurnedRoiPixels out;
  if ( width <= 0 || height <= 0 || geom.isEmpty() )
    return out;

  QSet<quint64> pixels;
  bool rasterOk = false;
  bool hitCap = false;
  const bool streamed = RsPixelRasterizer::rasterizeEach(
    geom, gt, width, height,
    [&]( quint64 pixel ) {
      if ( static_cast<qint64>( pixels.size() ) >= kRoiCandidateCeiling )
      {
        hitCap = true;
        return false;
      }
      pixels.insert( pixel );
      ++out.pixelCount;
      return true;
    },
    &rasterOk,
    std::function<bool()>(),
    nullptr,
    kRoiRasterWindowPixels,
    true );
  if ( !streamed || !rasterOk )
    return {};
  out.indices = QVector<quint64>( pixels.begin(), pixels.end() );
  out.truncated = hitCap;
  return out;
}

/// Pool workers must not copy or destroy a QPointer. The holder is created
/// on the GUI thread; this posts it back so the destructor runs there.
template <typename T>
struct GuiPointerHold
{
  std::shared_ptr<QPointer<T>> landing;
  ~GuiPointerHold()
  {
    if ( !landing )
      return;
    const auto hold = std::move( landing );
    QMetaObject::invokeMethod(
      qApp,
      [hold]() {
        if ( hold )
          static_cast<void>( hold->isNull() );
      },
      Qt::QueuedConnection );
  }
};

} // namespace

QgsClassificationMainWindow::QgsClassificationMainWindow( QgisInterface *iface, QWidget *parent )
  : QMainWindow( parent )
  , m_iface( iface )
{
  SICNU_LOG_INFO( SicnuLogTags::Classification, QStringLiteral( "Classification window opened" ) );
  setWindowTitle( tr( "Classification · Supervised" ) );
  setWhatsThis( SicnuDialogHelp::htmlForTool( QStringLiteral( "classification" ), windowTitle() ) );
  setToolTip( SicnuDialogHelp::shortForTool( QStringLiteral( "classification" ), windowTitle() ) );
  resize( 1280, 800 );

  m_rois = new RsRoiCollection( this );

  // Seed default 6 classes per UI/design.html ArtboardClassify spec.
  const QList<QPair<int, QPair<QString, QString>>> defaults = {
    { 1, { tr( "Forest" ), QStringLiteral( "#2da44e" ) } },
    { 2, { tr( "Grassland" ), QStringLiteral( "#a3e635" ) } },
    { 3, { tr( "Water" ), QStringLiteral( "#0969da" ) } },
    { 4, { tr( "Built-up Area" ), QStringLiteral( "#cf222e" ) } },
    { 5, { tr( "Cropland" ), QStringLiteral( "#d29922" ) } },
    { 6, { tr( "Bare Soil" ), QStringLiteral( "#8a92a0" ) } },
  };
  for ( const auto &d : defaults )
  {
    m_rois->setClassDef( RsClassDef( d.first, d.second.first, QColor( d.second.second ) ) );
  }

  m_canvas = new QgsMapCanvas( this );
  m_canvas->setObjectName( QStringLiteral( "rsClassifyCanvas" ) );
  m_canvas->setCanvasColor( Qt::white );
  setCentralWidget( m_canvas );

  m_sessionMap = new RsSessionMapWorkspace( m_canvas, this );

  setupLayerManager();
  setupMenus();
  setupToolbars();
  setupDocks();
  setupSampleVectorEditing();
  setupClassifierBar();
  setupWorkflowUi();
  setupStatusBar();

  // Phase 10A review patch — JM matrix recompute throttle. m_rois::changed
  // restarts the timer; on fire, recomputeJmMatrix runs once.
  m_jmRecomputeTimer = new QTimer( this );
  m_jmRecomputeTimer->setSingleShot( true );
  m_jmRecomputeTimer->setInterval( 500 );
  connect( m_jmRecomputeTimer, &QTimer::timeout,
           this, &QgsClassificationMainWindow::recomputeJmMatrix );

  m_spectralCurveTimer = new QTimer( this );
  m_spectralCurveTimer->setSingleShot( true );
  m_spectralCurveTimer->setInterval( 300 );
  connect( m_spectralCurveTimer, &QTimer::timeout,
           this, &QgsClassificationMainWindow::recomputeSpectralCurves );

  // Phase 10A review patch — feed dead controls.
  if ( m_rois )
  {
    connect( m_rois, &RsRoiCollection::changed,
             this, [this]() {
               if ( m_spectralCurveTimer )
                 m_spectralCurveTimer->start();
             } );
    connect( m_rois, &RsRoiCollection::changed,
             this, [this]() {
               if ( m_jmRecomputeTimer )
                 m_jmRecomputeTimer->start();
             } );
    // Classification v1.1 — mark session dirty on ROI / class changes.
    // Suppressed during load/save so those paths can clearDirty cleanly.
    connect( m_rois, &RsRoiCollection::changed, this, [this]() {
      if ( !mSuppressDirty )
        mSession.markDirty();
    } );
    // Workflow shell — keep soft-gate stats in sync with ROI / class edits.
    connect( m_rois, &RsRoiCollection::changed,
             this, &QgsClassificationMainWindow::syncWorkflowFromRois );
    connect( m_rois, &RsRoiCollection::classDefChanged,
             this, [this]( int ) { syncWorkflowFromRois(); } );
    connect( m_rois, &RsRoiCollection::changed,
             this, &QgsClassificationMainWindow::updateRoiStatusLabels );
    connect( m_rois, &RsRoiCollection::classDefChanged,
             this, [this]( int ) {
               applySampleLayerRenderer();
               applyPreviewLayerRenderer();
               syncWorkflowFromRois();
             } );
  }
  if ( m_classTableWidget && m_spectralCurve )
  {
    connect( m_classTableWidget, &RsClassTableWidget::currentClassChanged,
             m_spectralCurve, &RsSpectralCurveWidget::setSelectedClass );
  }

  // Restore window geometry + last workflow prefs (kind, ratio, paths).
  mSession.restoreWindow( this );
  applyWorkflowSnapshot( mSession.restoreWorkflow() );
  mSession.clearDirty();

  // Seed controller from default classes / empty ROIs after UI is up.
  syncWorkflowFromRois();
  refreshWorkflowUi();

  // Default tool: add polygon (editing already on for sample layer).
  if ( m_addPolygonAction )
    m_addPolygonAction->setChecked( true );
  updateRoiStatusLabels();
}

QgsClassificationMainWindow::~QgsClassificationMainWindow()
{
  // #1794: stop the in-flight spectral recompute read — the landing is
  // dropped by the QPointer anyway; this ends the work itself (#797).
  if ( m_spectralRecomputeScan )
    sicnu::app::RsScanPool::instance().cancel( m_spectralRecomputeScan, this );

  if ( m_workflowBridge )
    m_workflowBridge->close();

  // Tear down map interaction while canvas, CAD dock, and session layers are
  // still alive. Sibling docks (e.g. CAD) may be destroyed before the canvas;
  // ~QgsMapCanvas would then deactivate tools with a dangling CAD pointer.
  // Session store (on m_sessionMap) may also outlive or die before the canvas
  // depending on child order — drop canvas layer refs first.
  // Note: setMapTool(nullptr) is a no-op in QgsMapCanvas; use unsetMapTool.
  if ( m_canvas )
  {
    // WP-D settle-before-detach (#1389): stop the canvas render + every
    // registered external job (e.g. a compare snapshot) NOW, while the
    // session layers are alive — not implicitly via ~QgsMapCanvas, which
    // only precedes store-layer destruction if the canvas happens to be
    // created before the workspace.
    m_canvas->stopRenderingAndSettle();
    if ( QgsMapTool *tool = m_canvas->mapTool() )
      m_canvas->unsetMapTool( tool );
    m_canvas->setLayers( QList<QgsMapLayer *>() );
    m_canvas->setCurrentLayer( nullptr );
  }
}

RsClassifySessionState::WorkflowSnapshot
QgsClassificationMainWindow::captureWorkflowSnapshot() const
{
  RsClassifySessionState::WorkflowSnapshot s;
  s.lastSourcePath = m_sourceRasterPath;
  s.lastOutputPath = m_classifierBar ? m_classifierBar->outputPath() : QString();
  s.lastRoisPath = mSession.lastRoisPath();
  s.lastModelPath = mLastModelPath;
  s.classifierKind = m_classifierBar
                       ? static_cast<int>( m_classifierBar->currentKind() )
                       : 0;
  s.trainRatio = m_classifierBar ? m_classifierBar->trainRatio() : 0.7;
  s.wandTolerance = m_toolMagicWand ? m_toolMagicWand->tolerance() : 20.0;
  return s;
}

void QgsClassificationMainWindow::applyWorkflowSnapshot(
  const RsClassifySessionState::WorkflowSnapshot &s )
{
  if ( m_classifierBar )
  {
    m_classifierBar->setCurrentKind(
      static_cast<RsClassifierKind>( s.classifierKind ) );
    m_classifierBar->setTrainRatio( s.trainRatio );
    if ( !s.lastOutputPath.isEmpty() )
      m_classifierBar->setOutputPath( s.lastOutputPath );
  }
  if ( m_toolMagicWand )
    m_toolMagicWand->setTolerance( s.wandTolerance );
  if ( !s.lastRoisPath.isEmpty() )
    mSession.setLastRoisPath( s.lastRoisPath );
  mLastModelPath = s.lastModelPath;
  // lastSourcePath is remembered for the next open dialog start; auto-open
  // of the previous raster is intentionally not done (YAGNI / avoid surprise).
}

bool QgsClassificationMainWindow::saveRoisToPath( QString path )
{
  if ( !m_rois || m_rois->size() == 0 )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "No ROIs to export" ), 4000 );
    return false;
  }
  if ( path.isEmpty() )
    path = mSession.lastRoisPath();
  if ( path.isEmpty() )
  {
    path = QFileDialog::getSaveFileName(
      this, tr( "Export ROIs" ), QString(),
      tr( "ESRI Shapefile (*.shp)" ) );
  }
  if ( path.isEmpty() )
    return false;
  if ( !path.endsWith( QLatin1String( ".shp" ), Qt::CaseInsensitive ) )
    path += QStringLiteral( ".shp" );

  QgsCoordinateReferenceSystem crs;
  if ( m_sourceLayer )
    crs = m_sourceLayer->crs();

  mSuppressDirty = true;
  const bool ok = RsRoiIO::save( path, *m_rois, crs );
  mSuppressDirty = false;
  if ( ok )
  {
    mSession.setLastRoisPath( path );
    mSession.clearDirty();
    SICNU_LOG_INFO( SicnuLogTags::Classification,
                    QString( "ROIs exported: %1 (%2 ROIs)" )
                      .arg( QFileInfo( path ).fileName() )
                      .arg( m_rois->size() ) );
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "ROIs exported: %1" ).arg( QFileInfo( path ).fileName() ), 5000 );
  }
  else
  {
    SICNU_LOG_ERROR( SicnuLogTags::Classification,
                     QString( "ROI export failed: %1" ).arg( path ) );
    if ( statusBar() )
      statusBar()->showMessage( tr( "ROI export failed: %1" ).arg( path ), 5000 );
  }
  return ok;
}

void QgsClassificationMainWindow::closeEvent( QCloseEvent *e )
{
  // In-flight compute first: closing used to kill a running classification
  // silently (the job handle cancels in the destructor) with no chance to
  // keep an 80%-done run alive.
  if ( hasInFlightCompute() )
  {
    const auto runAns = QMessageBox::question(
      this, tr( "Task still running" ),
      tr( "A classification task is still running. Close the window and cancel it?" ),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
    if ( runAns != QMessageBox::Yes )
    {
      e->ignore();
      return;
    }
  }

  if ( mSession.isDirty() )
  {
    if ( m_rois && m_rois->size() > 0 )
    {
      const auto ans = QMessageBox::question(
        this, tr( "Unsaved ROIs" ),
        tr( "ROIs / classes have unsaved changes. Save them?" ),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save );
      if ( ans == QMessageBox::Cancel )
      {
        e->ignore();
        return;
      }
      if ( ans == QMessageBox::Save )
      {
        if ( !saveRoisToPath( mSession.lastRoisPath() ) )
        {
          // User cancelled dialog or write failed — keep window open.
          e->ignore();
          return;
        }
      }
    }
    else
    {
      // Dirty classes but zero ROIs: the Save branch can never succeed (ROI
      // export refuses empty sets) and used to wedge the window open. Offer
      // an honest discard-only choice instead.
      const auto ans = QMessageBox::question(
        this, tr( "Unsaved class changes" ),
        tr( "Class definitions changed but there are no ROIs to export. Discard the changes and close?" ),
        QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel );
      if ( ans != QMessageBox::Discard )
      {
        e->ignore();
        return;
      }
    }
  }

  mSession.saveWorkflow( captureWorkflowSnapshot() );
  mSession.saveWindow( this );
  e->accept();
}

void QgsClassificationMainWindow::setupMenus()
{
  auto *fileMenu = menuBar()->addMenu( tr( "File" ) );
  m_openRasterAction = fileMenu->addAction(
    tr( "Open source raster..." ), this,
    static_cast<bool ( QgsClassificationMainWindow::* )()>(
      &QgsClassificationMainWindow::openSourceRaster ) );
  m_openRasterAction->setObjectName( QStringLiteral( "rsClassifyOpenRasterAction" ) );
  fileMenu->addAction( tr( "Load classifier model..." ), this,
                       &QgsClassificationMainWindow::loadClassifierModel );
  fileMenu->addAction( tr( "Load ROIs..." ), this,
                       &QgsClassificationMainWindow::loadRois );
  fileMenu->addAction( tr( "Save ROIs..." ), this,
                       &QgsClassificationMainWindow::exportRois );
  fileMenu->addSeparator();
  fileMenu->addAction( tr( "Save classification project..." ), this, [this]() {
    saveClassificationProject();
  } );
  fileMenu->addAction( tr( "Load classification project..." ), this, [this]() {
    loadProjectFromFile();
  } );
  fileMenu->addSeparator();
  fileMenu->addAction( tr( "Close" ), this, &QWidget::close );

  menuBar()->addMenu( tr( "Edit" ) );

  auto *viewMenu = menuBar()->addMenu( tr( "View" ) );
  // Layer dock toggle filled after setupLayerManager / setupDocks — connect later if needed.

  auto *procMenu = menuBar()->addMenu( tr( "&Processing" ) );
  procMenu->setObjectName( QStringLiteral( "rsClassifyProcessingMenu" ) );

  auto *ppMenu = procMenu->addMenu( tr( "Post-Classification" ) );
  ppMenu->setObjectName( QStringLiteral( "rsClassifyPostProcessMenu" ) );
  ppMenu->setToolTip( tr( "One dialog per algorithm; results load into this window's layer management by default" ) );

  auto addPp = [this, ppMenu]( RsPostProcessDialog::Algorithm a ) {
    auto *act = ppMenu->addAction( RsPostProcessDialog::algorithmTitle( a ), this, [this, a]() {
      openPostProcessDialog( static_cast<int>( a ) );
    } );
    act->setObjectName( QStringLiteral( "rsClassifyPp_%1" ).arg( static_cast<int>( a ) ) );
  };
  addPp( RsPostProcessDialog::Algorithm::Sieve );
  addPp( RsPostProcessDialog::Algorithm::Majority );
  addPp( RsPostProcessDialog::Algorithm::Clump );
  addPp( RsPostProcessDialog::Algorithm::Recode );
  addPp( RsPostProcessDialog::Algorithm::Polygonize );

  procMenu->addSeparator();
  procMenu->addAction( tr( "Quick Preview" ), this, &QgsClassificationMainWindow::applyPreview );
  procMenu->addAction( tr( "Train and Classify..." ), this, &QgsClassificationMainWindow::applyClassification );
  procMenu->addAction( tr( "Cross-Validation" ), this, &QgsClassificationMainWindow::runCrossValidation );

  auto *helpMenu = menuBar()->addMenu( tr( "&Help" ) );
  helpMenu->addAction( tr( "Help Content" ), this, [this]() {
    SicnuDialogHelp::showToolHelp( this, QStringLiteral( "classification" ), windowTitle() );
  } );
  helpMenu->addAction( tr( "What's This? (Shift+F1)" ), this, []() {
    QWhatsThis::enterWhatsThisMode();
  } );
  helpMenu->addSeparator();
  helpMenu->addAction( tr( "About the Classification Window..." ), this, [this]() {
    QMessageBox::about( this, tr( "About the Classification Window" ),
                        tr( "Pixel-level supervised classification window\n\nDefine classes -> collect ROIs -> train -> preview/apply -> accuracy assessment." ) );
  } );
}

void QgsClassificationMainWindow::setupToolbars()
{
  // QGIS-style sample editing toolbar (same model as main-window vector edit).
  auto *roiBar = addToolBar( tr( "Sample Editing" ) );
  roiBar->setObjectName( QStringLiteral( "rsClassifyRoiBar" ) );
  roiBar->setMovable( false );
  roiBar->setToolTip( tr(
    "Same as main window vector editing: toggle editing → add polygon → double-click to finish;"
    "Selectable for deletion; samples show on the vector layer.")  );

  auto *toolPan = roiBar->addAction( tr( "Pan" ) );
  toolPan->setObjectName( QStringLiteral( "rsToolSamplePan" ) );
  toolPan->setCheckable( true );
  toolPan->setToolTip( tr( "Pan / drag the canvas" ) );

  auto *toolSelect = roiBar->addAction( tr( "Select Features" ) );
  toolSelect->setObjectName( QStringLiteral( "rsToolSampleSelect" ) );
  toolSelect->setCheckable( true );
  toolSelect->setToolTip( tr( "Click to select sample features (Shift adds, Ctrl toggles)" ) );

  roiBar->addSeparator();

  m_toggleEditAction = roiBar->addAction( tr( "Toggle Editing" ) );
  m_toggleEditAction->setObjectName( QStringLiteral( "rsToolSampleToggleEdit" ) );
  m_toggleEditAction->setCheckable( true );
  m_toggleEditAction->setChecked( true );
  m_toggleEditAction->setToolTip( tr( "Toggle editing of the sample vector layer (consistent with QGIS)" ) );

  m_addPolygonAction = roiBar->addAction( tr( "Add Polygon" ) );
  m_addPolygonAction->setObjectName( QStringLiteral( "rsToolSampleAddPolygon" ) );
  m_addPolygonAction->setCheckable( true );
  m_addPolygonAction->setToolTip( tr(
    "Digitize polygon samples: left-click adds points; right-click / double-click finishes."
    "The cls_id attribute takes the current class automatically.")  );

  m_deleteSelectedAction = roiBar->addAction( tr( "Delete Selected" ) );
  m_deleteSelectedAction->setObjectName( QStringLiteral( "rsToolSampleDelete" ) );
  m_deleteSelectedAction->setToolTip( tr( "Delete the selected sample features" ) );

  auto *toolMagic = roiBar->addAction( tr( "Magic Wand" ) );
  toolMagic->setObjectName( QStringLiteral( "rsToolRoiMagicWand" ) );
  toolMagic->setCheckable( true );
  toolMagic->setToolTip( tr( "Optional: write the tolerance-grown result into the sample vector layer (non-standard QGIS editing)" ) );

  auto *toolSam = roiBar->addAction( tr( "SAM Click/Box" ) );
  toolSam->setObjectName( QStringLiteral( "rsToolRoiSamPrompt" ) );
  toolSam->setCheckable( true );
  toolSam->setToolTip( tr( "Interactive SAM extraction: left-click positive point, Shift/right-click negative point, or drag box" ) );

  roiBar->addSeparator();
  m_trainRoleAction = roiBar->addAction( tr( "Training Samples" ) );
  m_trainRoleAction->setObjectName( QStringLiteral( "rsToolTrainRole" ) );
  m_trainRoleAction->setCheckable( true );
  m_trainRoleAction->setChecked( true );
  m_validRoleAction = roiBar->addAction( tr( "Validation Samples" ) );
  m_validRoleAction->setObjectName( QStringLiteral( "rsToolValidRole" ) );
  m_validRoleAction->setCheckable( true );
  auto *sampleRoleGroup = new QActionGroup( this );
  sampleRoleGroup->setExclusive( true );
  sampleRoleGroup->addAction( m_trainRoleAction );
  sampleRoleGroup->addAction( m_validRoleAction );
  connect( m_trainRoleAction, &QAction::triggered, this, [this]() {
    setActiveSampleRole( true );
  } );
  connect( m_validRoleAction, &QAction::triggered, this, [this]() {
    setActiveSampleRole( false );
  } );

  roiBar->addSeparator();
  auto *actSpectra = roiBar->addAction( tr( "Spectra" ) );
  actSpectra->setObjectName( QStringLiteral( "rsToolSpectra" ) );
  actSpectra->setCheckable( true );
  auto *actSeparability = roiBar->addAction( tr( "Separability" ) );
  actSeparability->setObjectName( QStringLiteral( "rsToolSeparability" ) );
  actSeparability->setCheckable( true );
  auto *actExport = roiBar->addAction( tr( "Export ROIs" ) );
  actExport->setObjectName( QStringLiteral( "rsToolExportRois" ) );

  auto *spacer = new QWidget( this );
  spacer->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );
  roiBar->addWidget( spacer );

  auto *preview = roiBar->addAction( tr( "Quick preview" ) );
  preview->setObjectName( QStringLiteral( "rsClassifyPreviewAction" ) );
  auto *apply = roiBar->addAction( tr( "Apply classification..." ) );
  apply->setObjectName( QStringLiteral( "rsClassifyApplyAction" ) );
}

void QgsClassificationMainWindow::setupLayerManager()
{
  // Dock + view only; store/tree/model/bridge live on m_sessionMap.
  m_layerTreeDock = new QDockWidget( tr( "Layer" ), this );
  m_layerTreeDock->setObjectName( QStringLiteral( "rsClassifyLayerTreeDock" ) );
  m_layerTreeView = new QgsLayerTreeView( m_layerTreeDock );
  m_layerTreeView->setObjectName( QStringLiteral( "rsClassifyLayerTreeView" ) );
  if ( m_sessionMap && m_sessionMap->layerTreeModel() )
  {
    m_layerTreeView->setModel( m_sessionMap->layerTreeModel() );
    m_layerTreeView->setLayerTreeModel( m_sessionMap->layerTreeModel() );
  }
  m_layerTreeDock->setWidget( m_layerTreeView );
  addDockWidget( Qt::LeftDockWidgetArea, m_layerTreeDock );
}

void QgsClassificationMainWindow::addSessionLayer( QgsMapLayer *layer, bool insertOnTop )
{
  if ( !m_sessionMap )
    return;
  m_sessionMap->addLayer( layer, insertOnTop );
  if ( m_layerTreeView )
    m_layerTreeView->expandAll();
}

void QgsClassificationMainWindow::removeSessionLayer( QgsMapLayer *layer )
{
  if ( !m_sessionMap )
    return;
  m_sessionMap->removeLayer( layer );
}

void QgsClassificationMainWindow::replacePreviewLayer( QgsRasterLayer *layer )
{
  if ( m_previewLayer )
  {
    // Workspace removal settles any in-flight canvas render before the
    // delete; the session canvas cannot still be drawing the old preview.
    const QString oldSource = m_previewLayer->source();
    removeSessionLayer( m_previewLayer );
    delete m_previewLayer;
    m_previewLayer = nullptr;
    // Quick previews are per-instance temporary artifacts. Remove only the
    // UUID names generated by applyPreview(); never delete user/result data
    // merely because it is displayed in the preview slot.
    if ( QFileInfo( oldSource ).fileName().startsWith( QStringLiteral( "classify_preview_" ) )
         && oldSource.endsWith( QLatin1String( ".tif" ), Qt::CaseInsensitive )
         && QFileInfo( oldSource ).absolutePath() == QDir::temp().absolutePath() )
      QFile::remove( oldSource );
  }
  m_previewLayer = layer;
}

void QgsClassificationMainWindow::setupDocks()
{
  // View menu: layer dock toggle
  if ( QMenu *viewMenu = menuBar()->findChild<QMenu *>( QString(), Qt::FindDirectChildrenOnly ) )
  {
    // Prefer the View menu we just created by title scan
  }
  for ( QAction *a : menuBar()->actions() )
  {
    if ( a->menu() && a->text().contains( tr( "View" ) ) )
    {
      if ( m_layerTreeDock )
        a->menu()->addAction( m_layerTreeDock->toggleViewAction() );
      break;
    }
  }

  m_classListDock = new QDockWidget( tr( "Class Management" ), this );
  m_classListDock->setObjectName( QStringLiteral( "rsClassListDock" ) );
  auto *classListHost = new QWidget( m_classListDock );
  auto *classListLay = new QVBoxLayout( classListHost );
  classListLay->setContentsMargins( 0, 0, 0, 0 );
  classListLay->setSpacing( 0 );
  m_classTableWidget = new RsClassTableWidget( classListHost );
  m_classTableWidget->setRoiCollection( m_rois );
  classListLay->addWidget( m_classTableWidget );

  // Multi-select merge entry point (action shared by button + context menu).
  m_mergeClassesAction = new QAction( tr( "Merge Selected Classes..." ), this );
  m_mergeClassesAction->setObjectName( QStringLiteral( "rsMergeClassesAction" ) );
  m_mergeClassesAction->setEnabled( false );
  auto *mergeBtn = new QToolButton( classListHost );
  mergeBtn->setText( tr( "Merge Selected Classes..." ) );
  mergeBtn->setObjectName( QStringLiteral( "rsMergeClassesBtn" ) );
  mergeBtn->setToolButtonStyle( Qt::ToolButtonTextOnly );
  mergeBtn->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
  mergeBtn->setDefaultAction( m_mergeClassesAction );
  classListLay->addWidget( mergeBtn );

  m_classListDock->setWidget( classListHost );
  addDockWidget( Qt::RightDockWidgetArea, m_classListDock );
  m_classListDock->resize( 380, m_classListDock->height() );

  m_classQuickListDock = new QDockWidget( tr( "Class Quick List" ), this );
  m_classQuickListDock->setObjectName( QStringLiteral( "rsClassQuickListDock" ) );
  m_classQuickListWidget = new RsClassQuickList( m_classQuickListDock );
  m_classQuickListWidget->setRoiCollection( m_rois );
  m_classQuickListDock->setWidget( m_classQuickListWidget );
  addDockWidget( Qt::LeftDockWidgetArea, m_classQuickListDock );

  m_jmDock = new QDockWidget( tr( "Jeffries–Matusita Distance" ), this );
  m_jmDock->setObjectName( QStringLiteral( "rsClassJmDock" ) );
  m_jmMatrix = new RsJmMatrixWidget();
  auto *jmScroll = new QScrollArea( m_jmDock );
  jmScroll->setObjectName( QStringLiteral( "rsJmMatrixScroll" ) );
  jmScroll->setWidgetResizable( true );
  jmScroll->setWidget( m_jmMatrix );
  m_jmDock->setWidget( jmScroll );
  addDockWidget( Qt::RightDockWidgetArea, m_jmDock );

  m_spectralDock = new QDockWidget( tr( "Spectral Curve" ), this );
  m_spectralDock->setObjectName( QStringLiteral( "rsClassSpectralDock" ) );
  m_spectralCurve = new RsSpectralCurveWidget( m_spectralDock );
  m_spectralDock->setWidget( m_spectralCurve );
  addDockWidget( Qt::BottomDockWidgetArea, m_spectralDock );
}

void QgsClassificationMainWindow::setupStatusBar()
{
  auto *crsLabel = new QLabel( tr( "CRS: —" ), this );
  crsLabel->setObjectName( QStringLiteral( "rsClassifyCrsLabel" ) );
  auto *roiCountLabel = new QLabel( tr( "Total ROIs: 0, pixels: 0" ), this );
  roiCountLabel->setObjectName( QStringLiteral( "rsClassifyRoiCountLabel" ) );
  statusBar()->addPermanentWidget( crsLabel );
  statusBar()->addPermanentWidget( roiCountLabel );
}

void QgsClassificationMainWindow::setupSampleVectorEditing()
{
  ensureSampleLayer();

  // CAD dock is required by QgsMapToolDigitizeFeature (Q_ASSERT).
  m_cadDock = new QgsAdvancedDigitizingDockWidget( m_canvas, this );
  m_cadDock->setObjectName( QStringLiteral( "rsClassifyCadDock" ) );
  addDockWidget( Qt::LeftDockWidgetArea, m_cadDock );
  m_cadDock->hide();

  m_toolPan = new QgsMapToolPan( m_canvas );
  m_toolSelect = new SampleSelectTool( m_canvas, &m_sampleLayer );
  m_toolAddPolygon = new QgsMapToolDigitizeFeature(
    m_canvas, m_cadDock, QgsMapToolCapture::CapturePolygon );
  m_toolAddPolygon->setLayer( m_sampleLayer );
  connect( m_toolAddPolygon, &QgsMapToolDigitizeFeature::digitizingCompleted,
           this, &QgsClassificationMainWindow::onSampleDigitized );

  m_toolMagicWand = new RsRoiToolMagicWand( m_canvas );
  m_toolMagicWand->setSourceData( m_sourceRasterPath );
  connect( m_toolMagicWand, &RsRoiToolBase::roiDrawn,
           this, &QgsClassificationMainWindow::onMagicWandRoi );
  connect( m_toolMagicWand, &RsRoiToolMagicWand::regionClipped, this, [this]()
  {
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "The magic-wand selection touched the 513×513 search window boundary and was truncated; use the rectangle ROI tool for larger regions" ),
        5000 );
  } );

  m_toolSamPrompt = new RsRoiToolSamPrompt( m_canvas );
  m_toolSamPrompt->setSourceData( m_sourceRasterPath );
  connect( m_toolSamPrompt, &RsRoiToolBase::roiDrawn,
           this, &QgsClassificationMainWindow::onMagicWandRoi );
  connect( m_toolSamPrompt, &RsRoiToolSamPrompt::roiRevised,
           this, &QgsClassificationMainWindow::onSamRoiRevised );

  auto *group = new QActionGroup( this );
  group->setExclusive( true );

  auto bindTool = [this, group]( const QString &objName, QgsMapTool *tool ) {
    QAction *a = findChild<QAction *>( objName );
    if ( !a || !tool )
      return;
    a->setCheckable( true );
    group->addAction( a );
    connect( a, &QAction::toggled, this, [this, tool]( bool on ) {
      if ( !m_canvas )
        return;
      if ( on )
        m_canvas->setMapTool( tool );
      else if ( m_canvas->mapTool() == tool )
        m_canvas->unsetMapTool( tool );
    } );
  };
  bindTool( QStringLiteral( "rsToolSamplePan" ), m_toolPan );
  bindTool( QStringLiteral( "rsToolSampleSelect" ), m_toolSelect );
  bindTool( QStringLiteral( "rsToolSampleAddPolygon" ), m_toolAddPolygon );
  bindTool( QStringLiteral( "rsToolRoiMagicWand" ), m_toolMagicWand );
  bindTool( QStringLiteral( "rsToolRoiSamPrompt" ), m_toolSamPrompt );

  if ( m_toggleEditAction )
  {
    connect( m_toggleEditAction, &QAction::toggled,
             this, &QgsClassificationMainWindow::onToggleEditing );
  }
  if ( m_deleteSelectedAction )
  {
    connect( m_deleteSelectedAction, &QAction::triggered,
             this, &QgsClassificationMainWindow::deleteSelectedSamples );
  }

  if ( m_classTableWidget )
  {
    connect( m_classTableWidget, &RsClassTableWidget::currentClassChanged,
             this, &QgsClassificationMainWindow::onCurrentClassChanged );
    connect( m_classTableWidget, &RsClassTableWidget::currentClassChanged,
             this, [this]( int ) { updateMergeActionEnabled(); } );
    connect( m_classTableWidget, &RsClassTableWidget::mergeClassesRequested,
             this, &QgsClassificationMainWindow::onMergeClassesRequested );
    // Right-click the class table to merge the selected rows.
    m_classTableWidget->setContextMenuPolicy( Qt::ActionsContextMenu );
    if ( m_mergeClassesAction )
    {
      connect( m_mergeClassesAction, &QAction::triggered, this, [this]() {
        if ( !m_classTableWidget || !m_rois )
          return;
        const QList<int> sel = m_classTableWidget->selectedClassIds();
        if ( sel.size() < 2 )
          return;
        // Suggest the first selected class as the merge target.
        const QHash<int, RsClassDef> defs = m_rois->classDefs();
        const RsClassDef d = defs.value( sel.first() );
        m_classTableWidget->mergeSelectedClasses(
          sel.first(),
          defs.contains( sel.first() ) ? d.name() : QString(),
          defs.contains( sel.first() ) ? d.color() : QColor() );
      } );
      m_classTableWidget->addAction( m_mergeClassesAction );
    }
    updateMergeActionEnabled();
  }
  if ( m_classQuickListWidget )
  {
    connect( m_classQuickListWidget, &RsClassQuickList::currentClassChanged,
             this, &QgsClassificationMainWindow::onCurrentClassChanged );
  }

  ensureSampleLayerEditing( true );
  if ( m_sessionMap )
    m_sessionMap->setCurrentLayer( m_sampleLayer );
}

void QgsClassificationMainWindow::ensureSampleLayer()
{
  if ( m_sampleLayer )
    return;

  QgsFields fields;
  fields.append( QgsField( QStringLiteral( "cls_id" ), QMetaType::Type::Int ) );
  fields.append( QgsField( QStringLiteral( "cls_name" ), QMetaType::Type::QString ) );
  fields.append( QgsField( QStringLiteral( "px_count" ), QMetaType::Type::LongLong ) );

  QgsCoordinateReferenceSystem crs;
  if ( m_sourceLayer && m_sourceLayer->crs().isValid() )
    crs = m_sourceLayer->crs();
  else
    crs = QgsCoordinateReferenceSystem::fromEpsgId( 4326 );

  m_sampleLayer = QgsMemoryProviderUtils::createMemoryLayer(
    tr( "Training Samples" ), fields, Qgis::WkbType::Polygon, crs );
  m_sampleLayer->setObjectName( QStringLiteral( "rsClassifySampleLayer" ) );
  applySampleLayerRenderer();
  addSessionLayer( m_sampleLayer, true );

  connect( m_sampleLayer, &QgsVectorLayer::featureAdded,
           this, [this]( QgsFeatureId ) { onSampleLayerEdited(); } );
  connect( m_sampleLayer, &QgsVectorLayer::featureDeleted,
           this, [this]( QgsFeatureId ) { onSampleLayerEdited(); } );
  connect( m_sampleLayer, &QgsVectorLayer::geometryChanged,
           this, [this]( QgsFeatureId, const QgsGeometry & ) { onSampleLayerEdited(); } );
  connect( m_sampleLayer, &QgsVectorLayer::committedFeaturesAdded,
           this, [this]( const QString &, const QgsFeatureList & ) { onSampleLayerEdited(); } );
  connect( m_sampleLayer, &QgsVectorLayer::committedFeaturesRemoved,
           this, [this]( const QString &, const QgsFeatureIds & ) { onSampleLayerEdited(); } );
  connect( m_sampleLayer, &QgsVectorLayer::editingStopped,
           this, &QgsClassificationMainWindow::onSampleLayerEdited );
}

void QgsClassificationMainWindow::applySampleLayerRenderer()
{
  if ( !m_sampleLayer || !m_rois )
    return;

  QgsCategoryList cats;
  const QHash<int, RsClassDef> defs = m_rois->classDefs();
  QList<int> ids = defs.keys();
  std::sort( ids.begin(), ids.end() );
  for ( int id : ids )
  {
    const RsClassDef d = defs.value( id );
    std::unique_ptr<QgsSymbol> sym(
      QgsSymbol::defaultSymbol( Qgis::GeometryType::Polygon ) );
    if ( !sym )
      continue;
    QColor c = d.color();
    c.setAlpha( 110 );
    sym->setColor( c );
    if ( auto *fill = dynamic_cast<QgsFillSymbol *>( sym.get() ) )
    {
      fill->setColor( c );
    }
    cats.append( QgsRendererCategory( id, sym.release(), d.name() ) );
  }
  auto *renderer = new QgsCategorizedSymbolRenderer( QStringLiteral( "cls_id" ), cats );
  m_sampleLayer->setRenderer( renderer );
  m_sampleLayer->triggerRepaint();
  if ( m_canvas )
    m_canvas->refresh();
}

void QgsClassificationMainWindow::applyPreviewLayerRenderer()
{
  // Live palette update on the result raster. Only meaningful for paletted
  // (Byte-with-color-table) output; silently skipped otherwise.
  if ( !m_previewLayer || !m_rois )
    return;

  auto *old = dynamic_cast<QgsPalettedRasterRenderer *>( m_previewLayer->renderer() );
  if ( !old )
    return;

  // Rebuild class data from the existing renderer classes (preserves every
  // pixel value present in the raster, including any not in m_rois), then
  // overlay the current name/color for ids that have a class definition.
  QgsPalettedRasterRenderer::ClassData classes = old->classes();
  const QHash<int, RsClassDef> defs = m_rois->classDefs();
  for ( auto &cls : classes )
  {
    const auto it = defs.find( static_cast<int>( cls.value ) );
    if ( it == defs.end() )
      continue;
    cls.color = it.value().color();
    cls.label = it.value().name();
  }

  auto *renderer = new QgsPalettedRasterRenderer(
    m_previewLayer->dataProvider(), 1, classes );
  m_previewLayer->setRenderer( renderer );
  m_previewLayer->triggerRepaint();
  if ( m_canvas )
    m_canvas->refresh();
}

void QgsClassificationMainWindow::writeClassMetadataSidecar( const QString &rasterPath ) const
{
  if ( rasterPath.isEmpty() || !m_rois )
    return;
  const QHash<int, RsClassDef> defs = m_rois->classDefs();
  if ( defs.isEmpty() )
    return;
  QString err;
  if ( !RsPostProcess::saveClassMetaData( rasterPath, defs, &err ) )
  {
    SICNU_LOG_WARN( SicnuLogTags::Classification,
                    QStringLiteral( "Failed to write class metadata sidecar for %1: %2" )
                      .arg( rasterPath, err ) );
  }
}

void QgsClassificationMainWindow::registerOutputInDataManager( const QString &rasterPath )
{
  if ( !m_dataManager || rasterPath.isEmpty() )
    return;

  sicnu::data::SourceDescriptor source;
  source.providerKey = QStringLiteral( "gdal" );
  source.canonicalSource = rasterPath;

  const sicnu::data::RegisterResult registered =
    m_dataManager->registerSource( sicnu::data::RegisterRequest{ std::move( source ) } );
  if ( registered.assetId.isNull() )
  {
    SICNU_LOG_WARN( SicnuLogTags::Classification,
                    QStringLiteral( "Failed to register merged raster in DataManager: %1" )
                      .arg( rasterPath ) );
  }
}

void QgsClassificationMainWindow::updateMergeActionEnabled()
{
  if ( m_mergeClassesAction )
    m_mergeClassesAction->setEnabled( m_classTableWidget
                                      && m_classTableWidget->selectedClassIds().size() >= 2 );
}

void QgsClassificationMainWindow::onMergeClassesRequested( const QList<int> &sourceClassIds,
                                                           int /*targetClassId*/,
                                                           const QString &suggestedName,
                                                           const QColor &suggestedColor )
{
  if ( sourceClassIds.size() < 2 )
    return;

  RsMergeClassesDialog dlg( this );
  dlg.setSourceClassIds( sourceClassIds, suggestedName, suggestedColor );
  if ( dlg.exec() != QDialog::Accepted )
    return;

  runMergeClasses( sourceClassIds, dlg.targetClassId(),
                   dlg.targetName(), dlg.targetColor() );
}

bool QgsClassificationMainWindow::applyPendingClassMerge()
{
  if ( !m_pendingClassMerge.active )
    return true;

  const QList<int> sources = m_pendingClassMerge.sources;
  const int targetId = m_pendingClassMerge.targetId;
  const QString targetName = m_pendingClassMerge.targetName;
  const QColor targetColor = m_pendingClassMerge.targetColor;
  m_pendingClassMerge = {};

  // The recode raster is already published. Relabel samples first, and only
  // drop the source class definitions after that commit sticks (#1746). A
  // failed commit returns with the definitions untouched so the caller can
  // discard the raster instead of pairing it with the old table (#2722).
  const QSet<int> sourceSet( sources.cbegin(), sources.cend() );
  if ( m_sampleLayer && m_sampleLayer->featureCount() > 0 )
  {
    const bool wasEditable = m_sampleLayer->isEditable();
    if ( !wasEditable && !m_sampleLayer->startEditing() )
    {
      if ( statusBar() )
        statusBar()->showMessage(
          tr( "Cannot start editing the sample layer to relabel merged samples" ), 5000 );
      return false;
    }
    const int fieldIdx = m_sampleLayer->fields().indexOf( QStringLiteral( "cls_id" ) );
    if ( fieldIdx >= 0 )
    {
      QgsFeatureIterator it = m_sampleLayer->getFeatures();
      QgsFeature f;
      while ( it.nextFeature( f ) )
      {
        if ( sourceSet.contains( f.attribute( QStringLiteral( "cls_id" ) ).toInt() ) )
        {
          QgsAttributeMap attr;
          attr.insert( fieldIdx, QVariant( targetId ) );
          m_sampleLayer->changeAttributeValues( f.id(), attr );
        }
      }
    }
    if ( !wasEditable )
    {
      // commitChanges() fires editingStopped → onSampleLayerEdited → one
      // rebuild. If it fails, no editingStopped arrives and the explicit
      // rebuild below is the only safety net.
      const bool committed = m_sampleLayer->commitChanges();
      if ( committed )
      {
        rebuildRoisFromSampleLayer();
      }
      else
      {
        // Transactional merge (#1746): the relabel rolled back, so the
        // sample layer still carries the source classes. Dropping their
        // definitions here would orphan every remaining ROI of those
        // classes. The caller must not adopt the recoded raster either.
        m_sampleLayer->rollBack();
        if ( statusBar() )
          statusBar()->showMessage(
            tr( "Cannot commit the merged sample relabels — merge aborted, "
                "classes and samples are unchanged" ),
            6000 );
        return false;
      }
    }
    // When the layer was already in an editing session the buffer holds the
    // relabels but no editingStopped fires — rebuild explicitly so m_rois
    // never keeps stale absorbed-class ROIs.
    if ( wasEditable )
      rebuildRoisFromSampleLayer();
  }
  if ( m_rois && targetId > 0 )
  {
    QHash<int, RsClassDef> defs = m_rois->classDefs();
    for ( int srcId : sources )
      defs.remove( srcId );
    defs.insert( targetId, RsClassDef( targetId, targetName, targetColor ) );
    m_rois->setClassDefs( defs );  // single changed emission
  }
  return true;
}

void QgsClassificationMainWindow::runMergeClasses( const QList<int> &sources,
                                                   int targetId,
                                                   const QString &targetName,
                                                   const QColor &targetColor )
{
  const QString input = !m_lastPostRasterPath.isEmpty()
                          ? m_lastPostRasterPath
                          : m_lastClassifyPath;
  if ( input.isEmpty() )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "No classification result rasters to merge" ), 5000 );
    return;
  }

  // A merge while a post-process/classify job runs is refused: the recode
  // would be dropped (startPostProcessTask returns under busy) and a staged
  // relabel would have nothing to apply against.
  if ( m_classifyBusy )
  {
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "A classification task is running — wait for it to finish before merging classes" ),
        5000 );
    return;
  }

  // The relabel is applied only after the recode succeeds. Probe editability
  // now so a layer that cannot be edited never starts a raster we would then
  // have to throw away. The empty session is rolled back; committed labels
  // stay put until the success callback.
  if ( m_sampleLayer && m_sampleLayer->featureCount() > 0 )
  {
    const bool wasEditable = m_sampleLayer->isEditable();
    if ( !wasEditable && !m_sampleLayer->startEditing() )
    {
      if ( statusBar() )
        statusBar()->showMessage(
          tr( "Cannot start editing the sample layer to relabel merged samples" ), 5000 );
      return;
    }
    if ( !wasEditable )
      m_sampleLayer->rollBack();
  }

  m_pendingClassMerge.active = true;
  m_pendingClassMerge.sources = sources;
  m_pendingClassMerge.targetId = targetId;
  m_pendingClassMerge.targetName = targetName;
  m_pendingClassMerge.targetColor = targetColor;

  RsPostProcessConfig cfg;
  cfg.inputPath = input;
  cfg.runRecode = true;
  cfg.recodeMap = buildRecodeMap( sources, targetId );

  const QFileInfo fi( input );
  cfg.outputRasterPath =
    fi.absolutePath() + QLatin1Char( '/' ) + fi.completeBaseName()
    + QStringLiteral( "_merged.tif" );

  m_lastMergeOutputPath = cfg.outputRasterPath;
  const long taskId = startPostProcessTask(
    cfg, /*loadToLayers=*/true, tr( "Merge Classes" ),
    QStringLiteral( "module:classify:postprocess:recode" ) );
  // Busy refusal returns before any callback. A scheduler refusal invokes the
  // failure callback, which also drops the pending merge. Either way a task
  // that never started must not leave a staged relabel behind.
  if ( taskId < 0 )
  {
    m_pendingClassMerge = {};
    m_lastMergeOutputPath.clear();
  }
}



void QgsClassificationMainWindow::ensureSampleLayerEditing( bool on )
{
  ensureSampleLayer();
  if ( !m_sampleLayer )
    return;
  if ( on )
  {
    if ( !m_sampleLayer->isEditable() )
      m_sampleLayer->startEditing();
  }
  else if ( m_sampleLayer->isEditable() )
  {
    m_sampleLayer->commitChanges();
  }
  if ( m_toggleEditAction )
    m_toggleEditAction->setChecked( m_sampleLayer->isEditable() );
}

void QgsClassificationMainWindow::onToggleEditing( bool on )
{
  ensureSampleLayerEditing( on );
  if ( statusBar() )
  {
    statusBar()->showMessage(
      on ? tr( "Sample layer editing enabled" ) : tr( "Sample layer editing closed (committed)" ), 2500 );
  }
}

void QgsClassificationMainWindow::deleteSelectedSamples()
{
  ensureSampleLayer();
  if ( !m_sampleLayer )
    return;
  if ( !m_sampleLayer->isEditable() )
    ensureSampleLayerEditing( true );
  if ( m_sampleLayer->selectedFeatureIds().isEmpty() )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "No sample features selected" ), 2500 );
    return;
  }
  m_sampleLayer->beginEditCommand( tr( "Delete Sample" ) );
  m_sampleLayer->deleteSelectedFeatures();
  m_sampleLayer->endEditCommand();
  m_sampleLayer->triggerRepaint();
  onSampleLayerEdited();
  if ( m_canvas )
    m_canvas->refresh();
}

void QgsClassificationMainWindow::rebuildRoisFromSampleLayer()
{
  if ( !m_rois || !m_sampleLayer || mSuppressSampleSync )
    return;

  mSuppressSampleSync = true;
  // Keep class defs; replace geometries.
  const QHash<int, RsClassDef> defs = m_rois->classDefs();
  m_rois->clear();
  for ( auto it = defs.constBegin(); it != defs.constEnd(); ++it )
    m_rois->setClassDef( it.value() );

  // Geometry is required for rasterization; construct the default request once.
  const QgsFeatureRequest req;

  // Identity gate (#1746): the sample layer is user-editable, so cls_id can
  // name a class that no longer exists (hand-edited, or a merge that dropped
  // the definition). Such an ROI must never reach recomputeSpectralCurves —
  // its classId has no band accumulator and used to write out of bounds.
  int skippedUnknownClass = 0;
  bool capped = false;
  QgsFeatureIterator it = m_sampleLayer->getFeatures( req );
  QgsFeature f;
  while ( it.nextFeature( f ) )
  {
    if ( !f.hasGeometry() || f.geometry().isEmpty() )
      continue;
    const int classId = f.attribute( QStringLiteral( "cls_id" ) ).toInt();
    if ( classId <= 0 )
      continue;
    if ( !defs.contains( classId ) )
    {
      ++skippedUnknownClass;
      continue;
    }
    BurnedRoiPixels burned;
    if ( m_sourceWidth > 0 && m_sourceHeight > 0 )
    {
      burned = burnRoiPixels(
        f.geometry(), m_sourceGt, m_sourceWidth, m_sourceHeight );
    }
    capped = capped || burned.truncated;
    m_rois->appendRoi( RsRoi( classId, f.geometry(), burned.indices ) );
  }
  m_roiCandidateCapped = capped;
  mSuppressSampleSync = false;
  if ( skippedUnknownClass > 0 && statusBar() )
  {
    statusBar()->showMessage(
      tr( "%1 sample feature(s) reference an unknown class id and were skipped "
          "(create the class, then re-add the samples)" )
        .arg( skippedUnknownClass ),
      6000 );
  }
  updateRoiStatusLabels();
}

void QgsClassificationMainWindow::syncSampleLayerFromRois( const QVector<qint64> &pixelCounts )
{
  ensureSampleLayer();
  if ( !m_sampleLayer || !m_rois )
    return;

  mSuppressSampleSync = true;
  const bool wasEditable = m_sampleLayer->isEditable();
  if ( !wasEditable )
    m_sampleLayer->startEditing();

  // Clear all features
  QgsFeatureIds all;
  QgsFeatureIterator it = m_sampleLayer->getFeatures( QgsFeatureRequest().setNoAttributes() );
  QgsFeature f;
  while ( it.nextFeature( f ) )
    all.insert( f.id() );
  if ( !all.isEmpty() )
    m_sampleLayer->deleteFeatures( all );

  int roiIndex = 0;
  for ( const RsRoi &roi : m_rois->rois() )
  {
    const int countIndex = roiIndex++;
    if ( roi.geometry().isEmpty() )
      continue;
    QgsFeature nf( m_sampleLayer->fields() );
    nf.setGeometry( roi.geometry() );
    nf.setAttribute( QStringLiteral( "cls_id" ), roi.classId() );
    QString name;
    if ( m_rois->classDefs().contains( roi.classId() ) )
      name = m_rois->classDef( roi.classId() ).name();
    nf.setAttribute( QStringLiteral( "cls_name" ), name );
    qint64 pxCount = static_cast<qint64>( roi.pixelIndices().size() );
    if ( countIndex < pixelCounts.size() )
      pxCount = pixelCounts.at( countIndex );
    nf.setAttribute( QStringLiteral( "px_count" ), pxCount );
    m_sampleLayer->addFeature( nf );
  }

  if ( !wasEditable )
    m_sampleLayer->commitChanges();
  else
    m_sampleLayer->triggerRepaint();

  applySampleLayerRenderer();
  mSuppressSampleSync = false;
  if ( m_canvas )
    m_canvas->refresh();
  updateRoiStatusLabels();
}

void QgsClassificationMainWindow::onSampleLayerEdited()
{
  if ( mSuppressSampleSync )
    return;
  rebuildRoisFromSampleLayer();
}


bool QgsClassificationMainWindow::insertSampleGeometry( const QgsFeature &feature,
                                                        QgsFeatureId *outId,
                                                        qint64 *outPixelCount )
{
  ensureSampleLayer();
  if ( !m_sampleLayer )
    return false;

  const int classId = resolveActiveClassId();
  if ( classId <= 0 )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Select a class in the class table first" ), 3000 );
    return false;
  }
  if ( !feature.hasGeometry() || feature.geometry().isEmpty() )
    return false;

  if ( !m_sampleLayer->isEditable() )
    ensureSampleLayerEditing( true );

  // The sample layer is Polygon, so disconnected SAM components stored as a
  // multipolygon become one feature per part.
  QVector<QgsGeometry> parts;
  const QgsGeometry geom = feature.geometry();
  if ( geom.isMultipart() )
  {
    const QgsMultiPolygonXY multi = geom.asMultiPolygon();
    for ( const QgsPolygonXY &poly : multi )
      parts.append( QgsGeometry::fromPolygonXY( poly ) );
  }
  if ( parts.isEmpty() )
    parts.append( geom );

  QString name;
  if ( m_rois && m_rois->classDefs().contains( classId ) )
    name = m_rois->classDef( classId ).name();

  m_lastInsertedSampleIds.clear();
  QgsFeatureId firstId = -1;
  qint64 totalPixels = 0;
  int inserted = 0;
  m_sampleLayer->beginEditCommand( tr( "Add Training Samples" ) );
  for ( const QgsGeometry &part : parts )
  {
    if ( part.isEmpty() )
      continue;
    QgsFeature feat( m_sampleLayer->fields() );
    feat.setGeometry( part );
    feat.setAttribute( QStringLiteral( "cls_id" ), classId );
    feat.setAttribute( QStringLiteral( "cls_name" ), name );
    BurnedRoiPixels burned;
    if ( m_sourceWidth > 0 && m_sourceHeight > 0 )
    {
      burned = burnRoiPixels(
        part, m_sourceGt, m_sourceWidth, m_sourceHeight );
    }
    feat.setAttribute( QStringLiteral( "px_count" ), burned.pixelCount );
    if ( !m_sampleLayer->addFeature( feat ) )
      continue;
    if ( firstId < 0 )
      firstId = feat.id();
    m_lastInsertedSampleIds.append( feat.id() );
    totalPixels += burned.pixelCount;
    ++inserted;
  }
  m_sampleLayer->endEditCommand();
  if ( inserted == 0 )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Failed to add sample" ), 3000 );
    return false;
  }
  if ( outId )
    *outId = firstId;
  if ( outPixelCount )
    *outPixelCount = totalPixels;
  m_sampleLayer->triggerRepaint();
  if ( m_canvas )
    m_canvas->refresh();
  if ( statusBar() )
  {
    statusBar()->showMessage(
      tr( "Added sample → %1 (%2 pixels)" ).arg( name ).arg( totalPixels ), 3000 );
  }
  return true;
}

void QgsClassificationMainWindow::onSampleDigitized( const QgsFeature &feature )
{
  ensureSampleLayer();
  if ( !m_sampleLayer )
    return;

  const int classId = resolveActiveClassId();
  if ( classId <= 0 )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Select a class in the class table first" ), 3000 );
    return;
  }
  if ( !feature.hasGeometry() || feature.geometry().isEmpty() )
    return;

  if ( !m_sampleLayer->isEditable() )
    ensureSampleLayerEditing( true );

  QgsFeature feat( m_sampleLayer->fields() );
  feat.setGeometry( feature.geometry() );
  QString name;
  if ( m_rois && m_rois->classDefs().contains( classId ) )
    name = m_rois->classDef( classId ).name();
  feat.setAttribute( QStringLiteral( "cls_id" ), classId );
  feat.setAttribute( QStringLiteral( "cls_name" ), name );

  BurnedRoiPixels burned;
  if ( m_sourceWidth > 0 && m_sourceHeight > 0 )
  {
    burned = burnRoiPixels(
      feature.geometry(), m_sourceGt, m_sourceWidth, m_sourceHeight );
  }
  feat.setAttribute( QStringLiteral( "px_count" ), burned.pixelCount );

  m_sampleLayer->beginEditCommand( tr( "Add Training Samples" ) );
  const bool ok = m_sampleLayer->addFeature( feat );
  m_sampleLayer->endEditCommand();
  if ( !ok )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Failed to add sample" ), 3000 );
    return;
  }
  m_sampleLayer->triggerRepaint();
  if ( m_canvas )
    m_canvas->refresh();
  // featureAdded signal rebuilds collection
  if ( statusBar() )
  {
    statusBar()->showMessage(
      tr( "Added sample → %1 (%2 pixels)" ).arg( name ).arg( burned.pixelCount ), 3000 );
  }
}

void QgsClassificationMainWindow::onMagicWandRoi( const QgsGeometry &geom, int classId )
{
  // Reuse digitize path: inject geometry as a completed feature.
  QgsFeature f;
  f.setGeometry( geom );
  if ( classId > 0 && m_toolMagicWand )
    m_toolMagicWand->setCurrentClassId( classId );
  // Temporarily force class if tool had 0
  if ( classId <= 0 )
    classId = resolveActiveClassId();
  if ( classId > 0 && m_classTableWidget && m_classTableWidget->currentClassId() != classId )
    m_classTableWidget->setCurrentClassId( classId );

  // Track SAM-generated features: a subsequent roiRevised refinement replaces this
  // feature instead of appending a duplicate sample that still contains the
  // pixels the user just excluded with a negative prompt.
  const bool isSamSource =
    ( m_canvas && m_toolSamPrompt && m_canvas->mapTool() == m_toolSamPrompt );
  QgsFeatureId insertedId = -1;
  if ( isSamSource )
  {
    if ( insertSampleGeometry( f, &insertedId, nullptr ) )
    {
      m_activeSamFeatureId = insertedId;
      m_activeSamFeatureIds = m_lastInsertedSampleIds;
    }
  }
  else
  {
    insertSampleGeometry( f, nullptr, nullptr );
  }
}

void QgsClassificationMainWindow::onSamRoiRevised( const QgsGeometry &geom, int classId )
{
  if ( !geom.isGeosValid() || geom.isEmpty() )
    return;
  if ( classId <= 0 )
    classId = resolveActiveClassId();
  if ( classId > 0 && m_classTableWidget && m_classTableWidget->currentClassId() != classId )
    m_classTableWidget->setCurrentClassId( classId );

  ensureSampleLayer();
  if ( !m_sampleLayer )
    return;
  if ( !m_sampleLayer->isEditable() )
    ensureSampleLayerEditing( true );

  // Drop every feature from the previous SAM generation, including extra
  // parts of disconnected components, then insert the refined geometry so
  // px_count matches the new shape and excluded pixels are not left behind.
  if ( !m_activeSamFeatureIds.isEmpty() && m_sampleLayer->isEditable() )
  {
    m_sampleLayer->beginEditCommand( tr( "Refine SAM Sample" ) );
    for ( const QgsFeatureId id : m_activeSamFeatureIds )
      m_sampleLayer->deleteFeature( id );
    m_sampleLayer->endEditCommand();
    m_activeSamFeatureIds.clear();
    m_activeSamFeatureId = -1;
  }

  QgsFeature f;
  f.setGeometry( geom );
  QgsFeatureId insertedId = -1;
  if ( insertSampleGeometry( f, &insertedId, nullptr ) )
  {
    m_activeSamFeatureId = insertedId;
    m_activeSamFeatureIds = m_lastInsertedSampleIds;
    if ( statusBar() )
      statusBar()->showMessage( tr( "Refined SAM sample geometry" ), 3000 );
  }
}

void QgsClassificationMainWindow::onCurrentClassChanged( int classId )
{
  if ( classId <= 0 )
    return;
  if ( m_toolMagicWand )
    m_toolMagicWand->setCurrentClassId( classId );
  if ( m_toolSamPrompt )
  {
    if ( m_toolSamPrompt->currentClassId() != classId )
    {
      m_toolSamPrompt->clearPrompts();
      m_activeSamFeatureId = -1;
      m_activeSamFeatureIds.clear();
    }
    m_toolSamPrompt->setCurrentClassId( classId );
  }
  if ( m_classTableWidget && m_classTableWidget->currentClassId() != classId )
    m_classTableWidget->setCurrentClassId( classId );
  if ( m_classQuickListWidget && m_classQuickListWidget->currentClassId() != classId )
    m_classQuickListWidget->setCurrentClassId( classId );
  if ( m_spectralCurve )
    m_spectralCurve->setSelectedClass( classId );
}

int QgsClassificationMainWindow::resolveActiveClassId( int preferred ) const
{
  if ( preferred > 0 )
    return preferred;
  if ( m_classTableWidget )
  {
    const int id = m_classTableWidget->currentClassId();
    if ( id > 0 )
      return id;
  }
  if ( m_classQuickListWidget )
  {
    const int id = m_classQuickListWidget->currentClassId();
    if ( id > 0 )
      return id;
  }
  return 0;
}

void QgsClassificationMainWindow::updateRoiStatusLabels()
{
  auto *roiCountLabel = findChild<QLabel *>( QStringLiteral( "rsClassifyRoiCountLabel" ) );
  if ( !roiCountLabel )
    return;
  int roiN = 0;
  quint64 pxN = 0;
  if ( m_rois )
  {
    roiN = m_rois->size();
    for ( const RsRoi &r : m_rois->rois() )
      pxN += static_cast<quint64>( r.pixelIndices().size() );
  }
  roiCountLabel->setText( tr( "Total samples: %1, pixels: %2" ).arg( roiN ).arg( pxN ) );

  auto *crsLabel = findChild<QLabel *>( QStringLiteral( "rsClassifyCrsLabel" ) );
  if ( crsLabel )
  {
    QString crsText = tr( "CRS: —" );
    if ( m_sampleLayer && m_sampleLayer->crs().isValid() )
      crsText = tr( "CRS: %1" ).arg( m_sampleLayer->crs().authid() );
    else if ( m_sourceLayer && m_sourceLayer->crs().isValid() )
      crsText = tr( "CRS: %1" ).arg( m_sourceLayer->crs().authid() );
    crsLabel->setText( crsText );
  }
}

void QgsClassificationMainWindow::setupClassifierBar()
{
  auto *bar = addToolBar( tr( "Classifier" ) );
  bar->setObjectName( QStringLiteral( "rsClassifierBar" ) );
  bar->setMovable( false );

  m_classifierBar = new RsClassifierSetupBar( bar );
  m_classifierBar->setObjectName( QStringLiteral( "rsClassifierSetupBar" ) );
  bar->addWidget( m_classifierBar );
  addToolBar( Qt::BottomToolBarArea, bar );

  connect( m_classifierBar, &RsClassifierSetupBar::applyRequested,
           this, &QgsClassificationMainWindow::applyClassification );
  // Phase 10A review patch — bar preview / cross-validate signals.
  connect( m_classifierBar, &RsClassifierSetupBar::previewRequested,
           this, &QgsClassificationMainWindow::applyPreview );
  connect( m_classifierBar, &RsClassifierSetupBar::crossValidateRequested,
           this, &QgsClassificationMainWindow::runCrossValidation );

  // The toolbar Apply action (from Task 10.2) routes to the same slot.
  if ( auto *apply = findChild<QAction *>(
         QStringLiteral( "rsClassifyApplyAction" ) ) )
  {
    m_applyAction = apply;
    connect( apply, &QAction::triggered,
             this, &QgsClassificationMainWindow::applyClassification );
  }
  // Phase 10A review patch — toolbar Quick preview routes to applyPreview.
  if ( auto *preview = findChild<QAction *>(
         QStringLiteral( "rsClassifyPreviewAction" ) ) )
  {
    connect( preview, &QAction::triggered,
             this, &QgsClassificationMainWindow::applyPreview );
  }
  // Phase 10A review patch — Spectra/Separability toggle dock visibility,
  // Export ROIs saves to a shapefile via RsRoiIO.
  if ( auto *actSpectra = findChild<QAction *>( QStringLiteral( "rsToolSpectra" ) ) )
  {
    if ( m_spectralDock )
      actSpectra->setChecked( m_spectralDock->isVisible() );
    connect( actSpectra, &QAction::toggled, this, [this]( bool on ) {
      if ( m_spectralDock )
        m_spectralDock->setVisible( on );
    } );
    if ( m_spectralDock )
    {
      connect( m_spectralDock, &QDockWidget::visibilityChanged,
               actSpectra, &QAction::setChecked );
    }
  }
  if ( auto *actSep = findChild<QAction *>( QStringLiteral( "rsToolSeparability" ) ) )
  {
    if ( m_jmDock )
      actSep->setChecked( m_jmDock->isVisible() );
    connect( actSep, &QAction::toggled, this, [this]( bool on ) {
      if ( m_jmDock )
        m_jmDock->setVisible( on );
    } );
    if ( m_jmDock )
    {
      connect( m_jmDock, &QDockWidget::visibilityChanged,
               actSep, &QAction::setChecked );
    }
  }
  if ( auto *actExport = findChild<QAction *>( QStringLiteral( "rsToolExportRois" ) ) )
  {
    connect( actExport, &QAction::triggered,
             this, &QgsClassificationMainWindow::exportRois );
  }
}

void QgsClassificationMainWindow::setupWorkflowUi()
{
  m_workflow = new RsClassifyWorkflowController( this );

  // Runtime session for lab.classify.supervised — mirrors step/complete only.
  // Soft classify-specific gates remain on m_workflow (controller authority).
  m_workflowBridge = std::make_unique<RsClassifyWorkflowBridge>( this );
  if ( m_workflow )
    m_workflowBridge->bindController( m_workflow );

  m_stepper = new RsClassifyStepperBar( this );
  addToolBarBreak();
  auto *wfBar = addToolBar( tr( "Workflow" ) );
  wfBar->setObjectName( QStringLiteral( "rsClassifyWorkflowBar" ) );
  wfBar->setMovable( false );
  wfBar->addWidget( m_stepper );

  m_stepHost = new RsClassifyStepHost( this );
  m_workflowDock = new QDockWidget( tr( "Workflow Steps" ), this );
  m_workflowDock->setObjectName( QStringLiteral( "ClassifyWorkflowDock" ) );
  m_workflowDock->setWidget( m_stepHost );
  addDockWidget( Qt::RightDockWidgetArea, m_workflowDock );

  // Dedicated interactive flowchart panel
  m_flowchartWidget = new RsClassifyFlowchartWidget( this );
  m_flowchartWidget->bindController( m_workflow );
  m_flowchartDock = new QDockWidget( tr( "Classification Flowchart" ), this );
  m_flowchartDock->setObjectName( QStringLiteral( "ClassifyFlowchartDock" ) );
  m_flowchartDock->setWidget( m_flowchartWidget );
  addDockWidget( Qt::RightDockWidgetArea, m_flowchartDock );

  // Prefer the step host as the primary right-side panel, tabify with flowchart and class list.
  if ( m_classListDock )
    tabifyDockWidget( m_classListDock, m_workflowDock );
  tabifyDockWidget( m_workflowDock, m_flowchartDock );
  m_workflowDock->raise();

  // Flowchart interactive signals
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::stepClicked, this,
           [this]( RsClassifyFlowchartWidget::FlowStep s ) {
             if ( !m_workflow )
               return;
             if ( s == RsClassifyFlowchartWidget::FlowStep::SourceRaster )
             {
               // #2305: the card also emits openSourceRequested for this
               // step. Opening here as well showed two file dialogs.
             }
             else
             {
               const int stepIdx = static_cast<int>( s ) - 1;
               if ( stepIdx >= 0 && stepIdx < static_cast<int>( RsClassifyStep::Count ) )
                 m_workflow->setCurrentStep( static_cast<RsClassifyStep>( stepIdx ) );
             }
           } );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::openSourceRequested, this,
           static_cast<bool ( QgsClassificationMainWindow::* )()>( &QgsClassificationMainWindow::openSourceRaster ) );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::manageClassesRequested, this, [this]() {
    if ( m_classListDock )
    {
      m_classListDock->show();
      m_classListDock->raise();
    }
  } );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::collectSamplesRequested, this, [this]() {
    if ( m_classQuickListDock )
    {
      m_classQuickListDock->show();
      m_classQuickListDock->raise();
    }
  } );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::evaluateRequested, this, [this]() {
    if ( m_jmDock )
    {
      m_jmDock->show();
      m_jmDock->raise();
    }
    if ( m_spectralDock )
    {
      m_spectralDock->show();
      m_spectralDock->raise();
    }
  } );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::classifyRequested, this,
           &QgsClassificationMainWindow::applyClassification );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::accuracyRequested, this, [this]() {
    if ( m_workflow )
      m_workflow->setCurrentStep( RsClassifyStep::Accuracy );
  } );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::postProcessRequested, this, [this]() {
    if ( m_workflow )
      m_workflow->setCurrentStep( RsClassifyStep::PostProcess );
  } );
  connect( m_flowchartWidget, &RsClassifyFlowchartWidget::exportRequested, this, [this]() {
    if ( m_workflow )
      m_workflow->setCurrentStep( RsClassifyStep::Export );
  } );

  connect( m_stepper, &RsClassifyStepperBar::stepClicked, this,
           [this]( RsClassifyStep s ) {
             if ( m_workflow )
               m_workflow->setCurrentStep( s );
           } );

  connect( m_workflow, &RsClassifyWorkflowController::currentStepChanged, this,
           [this]( RsClassifyStep s ) {
             if ( m_stepper )
               m_stepper->setCurrentStep( s );
             if ( m_stepHost )
               m_stepHost->setCurrentStep( s );
             refreshWorkflowUi();
           } );

  connect( m_stepper, &RsClassifyStepperBar::modeToggled,
           m_workflow, &RsClassifyWorkflowController::setMode );

  connect( m_workflow, &RsClassifyWorkflowController::modeChanged, this,
           [this]( RsClassifyUiMode m ) {
             if ( m_stepper )
               m_stepper->setMode( m );
             refreshWorkflowUi();
           } );

  connect( m_workflow, &RsClassifyWorkflowController::completionChanged, this, [this]() {
    refreshWorkflowUi();
  } );

  connect( m_stepHost, &RsClassifyStepHost::prevClicked, this, [this]() {
    if ( !m_workflow )
      return;
    const int cur = static_cast<int>( m_workflow->currentStep() );
    if ( cur > 0 )
      m_workflow->setCurrentStep( static_cast<RsClassifyStep>( cur - 1 ) );
  } );
  connect( m_stepHost, &RsClassifyStepHost::nextClicked, this, [this]() {
    if ( !m_workflow )
      return;
    const int cur = static_cast<int>( m_workflow->currentStep() );
    const int last = static_cast<int>( RsClassifyStep::Count ) - 1;
    if ( cur < last )
      m_workflow->setCurrentStep( static_cast<RsClassifyStep>( cur + 1 ) );
  } );

  populateStepPanels();
}

void QgsClassificationMainWindow::populateStepPanels()
{
  if ( !m_stepHost )
    return;

  // --- Step 1: ClassSystem -------------------------------------------------
  if ( QWidget *body = m_stepHost->body( RsClassifyStep::ClassSystem ) )
  {
    auto *lay = qobject_cast<QVBoxLayout *>( body->layout() );
    if ( !lay )
    {
      lay = new QVBoxLayout( body );
      lay->setContentsMargins( 0, 4, 0, 4 );
      lay->setSpacing( 8 );
    }

    auto *btnOpen = new QPushButton( tr( "Open Source Image..." ), body );
    btnOpen->setObjectName( QStringLiteral( "classifyStep1OpenRaster" ) );
    btnOpen->setToolTip( tr( "Select the raster image to classify as source data." ) );
    connect( btnOpen, &QPushButton::clicked, this,
             static_cast<bool ( QgsClassificationMainWindow::* )()>(
               &QgsClassificationMainWindow::openSourceRaster ) );
    lay->addWidget( btnOpen );

    m_stepClassCountLabel = new QLabel( body );
    m_stepClassCountLabel->setObjectName( QStringLiteral( "classifyStep1ClassCount" ) );
    m_stepClassCountLabel->setWordWrap( true );
    lay->addWidget( m_stepClassCountLabel );

    auto *btnDefaults = new QPushButton( tr( "Add Default 6 Classes" ), body );
    btnDefaults->setObjectName( QStringLiteral( "classifyStep1DefaultClasses" ) );
    btnDefaults->setToolTip( tr( "Quickly adds the 6 default classes (water / vegetation / built-up / bare soil / road / shadow)." ) );
    connect( btnDefaults, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::ensureDefaultClasses );
    lay->addWidget( btnDefaults );

    auto *btnClasses = new QPushButton( tr( "Open Class Management" ), body );
    btnClasses->setObjectName( QStringLiteral( "classifyStep1OpenClassTable" ) );
    btnClasses->setToolTip( tr( "Opens the class table panel to edit class names and colors." ) );
    connect( btnClasses, &QPushButton::clicked, this, [this]() {
      if ( !m_classListDock )
        return;
      m_classListDock->show();
      m_classListDock->raise();
      m_classListDock->activateWindow();
    } );
    lay->addWidget( btnClasses );

    auto *help = new QLabel(
      tr( "Edit names and colors in class management; at least 2 classes are needed to continue." ), body );
    help->setWordWrap( true );
    help->setObjectName( QStringLiteral( "rsDialogHint" ) );
    lay->addWidget( help );
    lay->addStretch( 1 );
  }

  // --- Step 2: Samples -----------------------------------------------------
  if ( QWidget *body = m_stepHost->body( RsClassifyStep::Samples ) )
  {
    auto *lay = qobject_cast<QVBoxLayout *>( body->layout() );
    if ( !lay )
    {
      lay = new QVBoxLayout( body );
      lay->setContentsMargins( 0, 4, 0, 4 );
      lay->setSpacing( 8 );
    }

    auto *roleRow = new QHBoxLayout;
    m_stepTrainRoleBtn = new QPushButton( tr( "Training Samples" ), body );
    m_stepTrainRoleBtn->setObjectName( QStringLiteral( "classifyStep2TrainRole" ) );
    m_stepTrainRoleBtn->setToolTip( tr( "Switch to the training role: newly collected ROIs train the classifier." ) );
    m_stepTrainRoleBtn->setCheckable( true );
    m_stepValidRoleBtn = new QPushButton( tr( "Validation Samples" ), body );
    m_stepValidRoleBtn->setObjectName( QStringLiteral( "classifyStep2ValidRole" ) );
    m_stepValidRoleBtn->setToolTip( tr( "Switch to the validation role: newly collected ROIs are used for accuracy validation." ) );
    m_stepValidRoleBtn->setCheckable( true );
    auto *roleGroup = new QButtonGroup( body );
    roleGroup->setExclusive( true );
    roleGroup->addButton( m_stepTrainRoleBtn );
    roleGroup->addButton( m_stepValidRoleBtn );
    m_stepTrainRoleBtn->setChecked( true );
    connect( m_stepTrainRoleBtn, &QPushButton::clicked, this, [this]() {
      setActiveSampleRole( true );
    } );
    connect( m_stepValidRoleBtn, &QPushButton::clicked, this, [this]() {
      setActiveSampleRole( false );
    } );
    roleRow->addWidget( m_stepTrainRoleBtn );
    roleRow->addWidget( m_stepValidRoleBtn );
    lay->addLayout( roleRow );

    m_stepSampleStatsLabel = new QLabel( body );
    m_stepSampleStatsLabel->setObjectName( QStringLiteral( "classifyStep2Stats" ) );
    m_stepSampleStatsLabel->setWordWrap( true );
    lay->addWidget( m_stepSampleStatsLabel );

    auto *roiRow = new QHBoxLayout;
    auto *btnExport = new QPushButton( tr( "Export ROIs..." ), body );
    btnExport->setObjectName( QStringLiteral( "classifyStep2ExportRois" ) );
    btnExport->setToolTip( tr( "Exports the current ROI samples as a Shapefile." ) );
    connect( btnExport, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::exportRois );
    auto *btnLoad = new QPushButton( tr( "Load ROI..." ), body );
    btnLoad->setObjectName( QStringLiteral( "classifyStep2LoadRois" ) );
    btnLoad->setToolTip( tr( "Load ROIs from a Shapefile (replaces current samples)." ) );
    connect( btnLoad, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::loadRois );
    roiRow->addWidget( btnExport );
    roiRow->addWidget( btnLoad );
    lay->addLayout( roiRow );

    auto *note = new QLabel(
      tr( "The digitizing tools (point / rectangle / polygon / freehand / magic wand) are in the toolbar above;"
          "Select a class in the class quick list before digitizing." ),
      body );
    note->setWordWrap( true );
    note->setProperty( "rsTone", QStringLiteral( "muted" ) );
    lay->addWidget( note );
    lay->addStretch( 1 );
  }

  // --- Step 3: Evaluate ----------------------------------------------------
  if ( QWidget *body = m_stepHost->body( RsClassifyStep::Evaluate ) )
  {
    auto *lay = qobject_cast<QVBoxLayout *>( body->layout() );
    if ( !lay )
    {
      lay = new QVBoxLayout( body );
      lay->setContentsMargins( 0, 4, 0, 4 );
      lay->setSpacing( 8 );
    }

    auto *btnSpectral = new QPushButton( tr( "Recompute Spectral Curves" ), body );
    btnSpectral->setObjectName( QStringLiteral( "classifyStep3RecomputeSpectral" ) );
    btnSpectral->setToolTip( tr( "Recomputes per-class mean spectral curves from the current samples." ) );
    connect( btnSpectral, &QPushButton::clicked, this, [this]() {
      recomputeSpectralCurves();
      if ( m_spectralDock )
      {
        m_spectralDock->show();
        m_spectralDock->raise();
      }
    } );
    lay->addWidget( btnSpectral );

    auto *btnJm = new QPushButton( tr( "Recompute JM Separability" ), body );
    btnJm->setObjectName( QStringLiteral( "classifyStep3RecomputeJm" ) );
    btnJm->setToolTip( tr( "Computes the Jeffries–Matusita separability matrix between class pairs." ) );
    connect( btnJm, &QPushButton::clicked, this, [this]() {
      recomputeJmMatrix();
      if ( m_jmDock )
      {
        m_jmDock->show();
        m_jmDock->raise();
      }
    } );
    lay->addWidget( btnJm );

    auto *btnRaiseSpectral = new QPushButton( tr( "Open the Spectral Curve Panel" ), body );
    btnRaiseSpectral->setObjectName( QStringLiteral( "classifyStep3RaiseSpectral" ) );
    btnRaiseSpectral->setToolTip( tr( "Shows and raises the spectral curve panel." ) );
    connect( btnRaiseSpectral, &QPushButton::clicked, this, [this]() {
      if ( m_spectralDock )
      {
        m_spectralDock->show();
        m_spectralDock->raise();
      }
    } );
    lay->addWidget( btnRaiseSpectral );

    auto *btnRaiseJm = new QPushButton( tr( "Open the JM Panel" ), body );
    btnRaiseJm->setObjectName( QStringLiteral( "classifyStep3RaiseJm" ) );
    btnRaiseJm->setToolTip( tr( "Shows and raises the JM separability matrix panel." ) );
    connect( btnRaiseJm, &QPushButton::clicked, this, [this]() {
      if ( m_jmDock )
      {
        m_jmDock->show();
        m_jmDock->raise();
      }
    } );
    lay->addWidget( btnRaiseJm );

    auto *btnReviewed = new QPushButton( tr( "Mark as Reviewed" ), body );
    btnReviewed->setObjectName( QStringLiteral( "classifyStep3MarkReviewed" ) );
    btnReviewed->setToolTip( tr( "Confirm separability has been checked and mark this step done." ) );
    connect( btnReviewed, &QPushButton::clicked, this, [this]() {
      if ( m_workflow )
        m_workflow->setEvaluateReviewed( true );
      refreshWorkflowUi();
    } );
    lay->addWidget( btnReviewed );

    auto *hint = new QLabel(
      tr( "After checking JM and spectral separability, press 'Mark as Reviewed' to finish this step." ), body );
    hint->setWordWrap( true );
    hint->setProperty( "rsTone", QStringLiteral( "muted" ) );
    lay->addWidget( hint );
    lay->addStretch( 1 );
  }

  // --- Step 4: TrainClassify -----------------------------------------------
  if ( QWidget *body = m_stepHost->body( RsClassifyStep::TrainClassify ) )
  {
    auto *lay = qobject_cast<QVBoxLayout *>( body->layout() );
    if ( !lay )
    {
      lay = new QVBoxLayout( body );
      lay->setContentsMargins( 0, 4, 0, 4 );
      lay->setSpacing( 8 );
    }

    auto *note = new QLabel(
      tr( "Classifier type, bands and training ratio are set in the Classifier toolbar at the bottom." ), body );
    note->setWordWrap( true );
    note->setProperty( "rsTone", QStringLiteral( "muted" ) );
    lay->addWidget( note );

    m_stepCvBtn = new QPushButton( tr( "Cross-Validation (CV)" ), body );
    m_stepCvBtn->setObjectName( QStringLiteral( "classifyStep4Cv" ) );
    m_stepCvBtn->setToolTip( tr( "Runs K-fold cross-validation on the current samples to assess generalization accuracy." ) );
    connect( m_stepCvBtn, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::runCrossValidation );
    lay->addWidget( m_stepCvBtn );

    m_stepPreviewBtn = new QPushButton( tr( "Quick Preview" ), body );
    m_stepPreviewBtn->setObjectName( QStringLiteral( "classifyStep4Preview" ) );
    m_stepPreviewBtn->setToolTip( tr( "Classify preview for the current viewport only (no file is written)." ) );
    connect( m_stepPreviewBtn, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::applyPreview );
    lay->addWidget( m_stepPreviewBtn );

    m_stepApplyBtn = new QPushButton( tr( "Apply Classification..." ), body );
    m_stepApplyBtn->setObjectName( QStringLiteral( "classifyStep4Apply" ) );
    m_stepApplyBtn->setToolTip( tr( "Applies the classification to the whole image and writes the result raster." ) );
    connect( m_stepApplyBtn, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::applyClassification );
    lay->addWidget( m_stepApplyBtn );

    auto *tip = new QLabel(
      tr( "The preview covers the current viewport only and does not count as step completion; accuracy assessment follows the full-image Apply." ),
      body );
    tip->setWordWrap( true );
    tip->setProperty( "rsTone", QStringLiteral( "muted" ) );
    lay->addWidget( tip );
    lay->addStretch( 1 );
  }

  // --- Step 5: Accuracy ----------------------------------------------------
  if ( QWidget *body = m_stepHost->body( RsClassifyStep::Accuracy ) )
  {
    auto *lay = qobject_cast<QVBoxLayout *>( body->layout() );
    if ( !lay )
    {
      lay = new QVBoxLayout( body );
      lay->setContentsMargins( 0, 4, 0, 4 );
      lay->setSpacing( 8 );
    }

    m_accuracyPanel = new RsAccuracyPanel( body );
    m_accuracyPanel->setObjectName( QStringLiteral( "classifyStep5AccuracyPanel" ) );
    lay->addWidget( m_accuracyPanel, 1 );

    m_stepAccuracyPopupBtn = new QPushButton( tr( "Pop Out Full Window" ), body );
    m_stepAccuracyPopupBtn->setObjectName( QStringLiteral( "classifyStep5Popup" ) );
    m_stepAccuracyPopupBtn->setEnabled( false );
    connect( m_stepAccuracyPopupBtn, &QPushButton::clicked, this, [this]() {
      if ( !m_accuracyPanel || !m_accuracyPanel->hasResult() )
        return;
      auto *dlg = new RsAccuracyDialog(
        m_accuracyPanel->result(), m_accuracyPanel->classNames(), this );
      dlg->setAttribute( Qt::WA_DeleteOnClose );
      dlg->show();
    } );
    lay->addWidget( m_stepAccuracyPopupBtn );

    auto *hint = new QLabel(
      tr( "Accuracy comes from the holdout / validation split of the full-image Apply; export as CSV or open the enlarged view." ),
      body );
    hint->setWordWrap( true );
    hint->setProperty( "rsTone", QStringLiteral( "muted" ) );
    lay->addWidget( hint );
  }

  // --- Step 6: PostProcess (dialog-driven; panel is a thin entry) ---------
  if ( QWidget *body = m_stepHost->body( RsClassifyStep::PostProcess ) )
  {
    auto *lay = qobject_cast<QVBoxLayout *>( body->layout() );
    if ( !lay )
    {
      lay = new QVBoxLayout( body );
      lay->setContentsMargins( 0, 4, 0, 4 );
      lay->setSpacing( 8 );
    }

    auto *hint = new QLabel(
      tr( "Post-processing uses one dialog per algorithm. Use the buttons below or the menu 'Processing → Post-Classification'.\n"
          "By default results load into this window's layer management on the left; you can also skip this step and go to output." ),
      body );
    hint->setWordWrap( true );
    hint->setProperty( "rsTone", QStringLiteral( "muted" ) );
    lay->addWidget( hint );

    auto addAlgoBtn = [this, body, lay]( RsPostProcessDialog::Algorithm a ) {
      auto *btn = new QPushButton( RsPostProcessDialog::algorithmTitle( a ), body );
      btn->setObjectName( QStringLiteral( "classifyStep6Algo_%1" ).arg( static_cast<int>( a ) ) );
      connect( btn, &QPushButton::clicked, this, [this, a]() {
        openPostProcessDialog( static_cast<int>( a ) );
      } );
      lay->addWidget( btn );
    };
    addAlgoBtn( RsPostProcessDialog::Algorithm::Sieve );
    addAlgoBtn( RsPostProcessDialog::Algorithm::Majority );
    addAlgoBtn( RsPostProcessDialog::Algorithm::Clump );
    addAlgoBtn( RsPostProcessDialog::Algorithm::Recode );
    addAlgoBtn( RsPostProcessDialog::Algorithm::Polygonize );

    auto *btnSkip = new QPushButton( tr( "Skip Post-Processing" ), body );
    btnSkip->setObjectName( QStringLiteral( "classifyStep6Skip" ) );
    connect( btnSkip, &QPushButton::clicked, this, [this]() {
      if ( m_workflow )
        m_workflow->setPostProcessSkipped( true );
      if ( statusBar() )
        statusBar()->showMessage( tr( "Post-processing skipped" ), 3000 );
      refreshWorkflowUi();
    } );
    lay->addWidget( btnSkip );
    lay->addStretch( 1 );
  }

  // --- Step 7: Export ------------------------------------------------------
  if ( QWidget *body = m_stepHost->body( RsClassifyStep::Export ) )
  {
    auto *lay = qobject_cast<QVBoxLayout *>( body->layout() );
    if ( !lay )
    {
      lay = new QVBoxLayout( body );
      lay->setContentsMargins( 0, 4, 0, 4 );
      lay->setSpacing( 8 );
    }

    auto *listBox = new QGroupBox( tr( "Export Selected Artifacts" ), body );
    listBox->setObjectName( QStringLiteral( "classifyStep7ExportBox" ) );
    auto *listLay = new QVBoxLayout( listBox );

    m_exportClassifiedCb = new QCheckBox( tr( "Classified GeoTIFF" ), listBox );
    m_exportClassifiedCb->setObjectName( QStringLiteral( "classifyStep7Classified" ) );
    m_exportClassifiedCb->setChecked( true );
    listLay->addWidget( m_exportClassifiedCb );

    m_exportPostRasterCb = new QCheckBox( tr( "Post-Processing Raster" ), listBox );
    m_exportPostRasterCb->setObjectName( QStringLiteral( "classifyStep7PostRaster" ) );
    listLay->addWidget( m_exportPostRasterCb );

    m_exportPostVectorCb = new QCheckBox( tr( "Post-Processing Vector" ), listBox );
    m_exportPostVectorCb->setObjectName( QStringLiteral( "classifyStep7PostVector" ) );
    listLay->addWidget( m_exportPostVectorCb );

    m_exportRoiCb = new QCheckBox( tr( "ROI" ), listBox );
    m_exportRoiCb->setObjectName( QStringLiteral( "classifyStep7Roi" ) );
    listLay->addWidget( m_exportRoiCb );

    m_exportAccuracyCsvCb = new QCheckBox( tr( "Accuracy CSV" ), listBox );
    m_exportAccuracyCsvCb->setObjectName( QStringLiteral( "classifyStep7AccuracyCsv" ) );
    listLay->addWidget( m_exportAccuracyCsvCb );

    m_exportProjectCb = new QCheckBox( tr( "Classification Project .rscproj" ), listBox );
    m_exportProjectCb->setObjectName( QStringLiteral( "classifyStep7Project" ) );
    m_exportProjectCb->setChecked( true );
    listLay->addWidget( m_exportProjectCb );

    lay->addWidget( listBox );

    m_exportSelectedBtn = new QPushButton( tr( "Export Selected" ), body );
    m_exportSelectedBtn->setObjectName( QStringLiteral( "classifyStep7ExportSelected" ) );
    connect( m_exportSelectedBtn, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::exportSelectedStep7 );
    lay->addWidget( m_exportSelectedBtn );

    m_exportLoadToMainBtn = new QPushButton( tr( "Load Classification Result into Main Window" ), body );
    m_exportLoadToMainBtn->setObjectName( QStringLiteral( "classifyStep7LoadToMain" ) );
    connect( m_exportLoadToMainBtn, &QPushButton::clicked, this,
             &QgsClassificationMainWindow::loadClassificationResultToMain );
    lay->addWidget( m_exportLoadToMainBtn );

    auto *hint = new QLabel(
      tr( "Tick artifacts and press 'Export Selected'; classification / post-processing rasters can be loaded into the main window layer tree."
          "Any successful export or load completes this step." ),
      body );
    hint->setWordWrap( true );
    hint->setProperty( "rsTone", QStringLiteral( "muted" ) );
    lay->addWidget( hint );
    lay->addStretch( 1 );
  }
}

void QgsClassificationMainWindow::ensureDefaultClasses()
{
  if ( !m_rois )
    return;
  if ( !m_rois->classDefs().isEmpty() )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "The class scheme already exists and was not overwritten" ), 3000 );
    if ( m_classListDock )
    {
      m_classListDock->show();
      m_classListDock->raise();
    }
    return;
  }

  const QList<QPair<int, QPair<QString, QString>>> defaults = {
    { 1, { tr( "Forest" ), QStringLiteral( "#2da44e" ) } },
    { 2, { tr( "Grassland" ), QStringLiteral( "#a3e635" ) } },
    { 3, { tr( "Water" ), QStringLiteral( "#0969da" ) } },
    { 4, { tr( "Built-up Area" ), QStringLiteral( "#cf222e" ) } },
    { 5, { tr( "Cropland" ), QStringLiteral( "#d29922" ) } },
    { 6, { tr( "Bare Soil" ), QStringLiteral( "#8a92a0" ) } },
  };
  for ( const auto &d : defaults )
  {
    m_rois->setClassDef( RsClassDef( d.first, d.second.first, QColor( d.second.second ) ) );
  }
  if ( statusBar() )
    statusBar()->showMessage( tr( "Added the 6 default classes" ), 3000 );
  if ( m_classListDock )
  {
    m_classListDock->show();
    m_classListDock->raise();
  }
  syncWorkflowFromRois();
  refreshWorkflowUi();
}

void QgsClassificationMainWindow::setActiveSampleRole( bool trainRole )
{
  m_trainSampleRole = trainRole;
  if ( m_stepTrainRoleBtn )
    m_stepTrainRoleBtn->setChecked( trainRole );
  if ( m_stepValidRoleBtn )
    m_stepValidRoleBtn->setChecked( !trainRole );
  if ( m_trainRoleAction )
    m_trainRoleAction->setChecked( trainRole );
  if ( m_validRoleAction )
    m_validRoleAction->setChecked( !trainRole );
  if ( statusBar() )
  {
    statusBar()->showMessage(
      trainRole ? tr( "Current role: training samples (digitizing tools write to the training set)" )
                : tr( "Current role: validation samples (UI marker; ROIs still share the collection)" ),
      4000 );
  }
  refreshWorkflowUi();
}

void QgsClassificationMainWindow::setClassifyBusy( bool busy )
{
  if ( m_classifyBusy == busy )
    return;
  m_classifyBusy = busy;
  refreshWorkflowUi();
}

void QgsClassificationMainWindow::syncWorkflowFromRois()
{
  if ( !m_workflow || !m_rois )
    return;

  m_workflow->setClassCount( m_rois->classDefs().size() );

  QSet<int> classesWithPixels;
  qint64 trainPixelsWide = 0;
  for ( const RsRoi &roi : m_rois->rois() )
  {
    const qint64 n = roi.pixelIndices().size();
    if ( n <= 0 )
      continue;
    trainPixelsWide += n;
    if ( roi.classId() > 0 )
      classesWithPixels.insert( roi.classId() );
  }
  // The workflow/flowchart contracts are int-based. Saturate at INT_MAX
  // rather than letting a huge ROI set wrap negative before those gates see it.
  const int trainPixels = static_cast<int>( std::min<qint64>(
    trainPixelsWide, std::numeric_limits<int>::max() ) );
  m_workflow->setTrainingClassCountWithPixels( classesWithPixels.size() );
  m_workflow->setTrainingPixelCount( trainPixels );

  if ( m_flowchartWidget )
  {
    m_flowchartWidget->setClassCountInfo( m_rois->classDefs().size() );
    m_flowchartWidget->setSampleInfo( m_rois->size(), trainPixels );
  }
}

void QgsClassificationMainWindow::refreshWorkflowUi()
{
  if ( !m_workflow )
    return;

  // Stepper completion ticks.
  if ( m_stepper )
  {
    for ( int i = 0; i < static_cast<int>( RsClassifyStep::Count ); ++i )
    {
      const auto step = static_cast<RsClassifyStep>( i );
      m_stepper->setStepComplete( step, m_workflow->isStepComplete( step ) );
    }
    m_stepper->setCurrentStep( m_workflow->currentStep() );
    m_stepper->setMode( m_workflow->mode() );
  }

  if ( m_stepHost )
    m_stepHost->setCurrentStep( m_workflow->currentStep() );

  // Gate labels for each panel from missingRequirements.
  if ( m_stepHost )
  {
    for ( int i = 0; i < static_cast<int>( RsClassifyStep::Count ); ++i )
    {
      const auto step = static_cast<RsClassifyStep>( i );
      if ( QLabel *gate = m_stepHost->gateLabel( step ) )
      {
        const QStringList miss = m_workflow->missingRequirements( step );
        if ( miss.isEmpty() )
        {
          if ( m_workflow->isStepComplete( step ) )
            gate->setText( tr( "Finished" ) );
          else
            gate->setText( tr( "Main Operation Available" ) );
          gate->setProperty( "rsTone", QStringLiteral( "ok" ) );
          gate->style()->unpolish( gate );
          gate->style()->polish( gate );
        }
        else
        {
          gate->setText( tr( "Still needed: %1" ).arg( miss.join( QStringLiteral( "; " ) ) ) );
          gate->setProperty( "rsTone", QStringLiteral( "warn" ) );
          gate->style()->unpolish( gate );
          gate->style()->polish( gate );
        }
      }
    }
  }

  // Step 1: class count label.
  if ( m_stepClassCountLabel )
  {
    const int n = m_rois ? m_rois->classDefs().size() : 0;
    const QString src = m_sourceRasterPath.isEmpty()
                          ? tr( "No source image open" )
                          : tr( "Source image: %1" ).arg( QFileInfo( m_sourceRasterPath ).fileName() );
    m_stepClassCountLabel->setText(
      tr( "%1\nNumber of classes: %2" ).arg( src ).arg( n ) );
  }

  // Step 2: ROI / pixel stats.
  if ( m_stepSampleStatsLabel && m_rois )
  {
    int roiCount = m_rois->size();
    int pixelCount = 0;
    QSet<int> classesWithPixels;
    for ( const RsRoi &roi : m_rois->rois() )
    {
      const int n = roi.pixelIndices().size();
      pixelCount += n;
      if ( n > 0 && roi.classId() > 0 )
        classesWithPixels.insert( roi.classId() );
    }
    const QString role = m_trainSampleRole ? tr( "Train" ) : tr( "Validation" );
    m_stepSampleStatsLabel->setText(
      tr( "Current role: %1\nROIs: %2 · pixels: %3 · classes with pixels: %4" )
        .arg( role )
        .arg( roiCount )
        .arg( pixelCount )
        .arg( classesWithPixels.size() ) );
  }
  else if ( m_stepSampleStatsLabel )
  {
    m_stepSampleStatsLabel->setText( tr( "No sample collection" ) );
  }

  // Step 5: popup enabled only when panel has metrics.
  if ( m_stepAccuracyPopupBtn )
    m_stepAccuracyPopupBtn->setEnabled( m_accuracyPanel && m_accuracyPanel->hasResult() );

  // Soft-gate Apply / Preview from canTrainOrClassify; also block while busy.
  const bool canTrain = m_workflow->canTrainOrClassify() && !m_classifyBusy;
  QString trainTip;
  if ( m_classifyBusy )
    trainTip = tr( "Classification task running..." );
  else if ( !m_workflow->canTrainOrClassify() )
    trainTip = tr( "Still needed: %1" ).arg(
      m_workflow->missingRequirements( RsClassifyStep::TrainClassify )
        .join( QStringLiteral( "; " ) ) );
  if ( m_applyAction )
  {
    m_applyAction->setEnabled( canTrain );
    m_applyAction->setToolTip( trainTip );
  }
  if ( auto *preview = findChild<QAction *>( QStringLiteral( "rsClassifyPreviewAction" ) ) )
  {
    preview->setEnabled( canTrain );
    preview->setToolTip( trainTip );
  }
  if ( m_classifierBar )
  {
    if ( auto *btnApply = m_classifierBar->findChild<QPushButton *>(
           QStringLiteral( "rsClassifierBtnApply" ) ) )
    {
      btnApply->setEnabled( canTrain );
      btnApply->setToolTip( trainTip );
    }
    if ( auto *btnPreview = m_classifierBar->findChild<QPushButton *>(
           QStringLiteral( "rsClassifierBtnPreview" ) ) )
    {
      btnPreview->setEnabled( canTrain );
      btnPreview->setToolTip( trainTip );
    }
    if ( auto *btnCv = m_classifierBar->findChild<QPushButton *>(
           QStringLiteral( "rsClassifierBtnCv" ) ) )
    {
      btnCv->setEnabled( canTrain );
      btnCv->setToolTip( trainTip );
    }
  }
  if ( m_stepApplyBtn )
  {
    m_stepApplyBtn->setEnabled( canTrain );
    m_stepApplyBtn->setToolTip( trainTip );
  }
  if ( m_stepPreviewBtn )
  {
    m_stepPreviewBtn->setEnabled( canTrain );
    m_stepPreviewBtn->setToolTip( trainTip );
  }
  if ( m_stepCvBtn )
  {
    m_stepCvBtn->setEnabled( canTrain );
    m_stepCvBtn->setToolTip( trainTip );
  }
  // Wizard: soft-hide JM / spectral unless Evaluate step; expert: show all.
  const bool expert = m_workflow->mode() == RsClassifyUiMode::Expert;
  const bool onEval = m_workflow->currentStep() == RsClassifyStep::Evaluate;
  if ( expert )
  {
    if ( m_jmDock )
      m_jmDock->show();
    if ( m_spectralDock )
      m_spectralDock->show();
    if ( m_classListDock )
      m_classListDock->show();
    if ( m_classQuickListDock )
      m_classQuickListDock->show();
  }
  else
  {
    if ( m_jmDock )
      m_jmDock->setVisible( onEval );
    if ( m_spectralDock )
      m_spectralDock->setVisible( onEval );
  }

  // Status bar soft-gate hint for the current step (non-sticky).
  if ( statusBar() )
  {
    const QStringList miss =
      m_workflow->missingRequirements( m_workflow->currentStep() );
    if ( !miss.isEmpty() )
    {
      statusBar()->showMessage(
        tr( "Soft gate: %1 more needed" ).arg( miss.join( QStringLiteral( "; " ) ) ),
        4000 );
    }
  }
}

bool QgsClassificationMainWindow::openSourceRaster()
{
  // UI-11-F02 (#2310): an in-flight classification/training completes
  // against the OLD image but writes its output path, layer and accuracy
  // into state the new-image open flow just cleared — the workflow then
  // claims the new image already has a full classify result. Refuse the
  // switch while compute is in flight.
  if ( m_classifyBusy )
  {
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "A classification run is in progress — wait for it to finish before opening a new image" ),
        5000 );
    return false;
  }
  // Switching images clears every collected sample ROI (geometries from
  // another CRS/extent cannot be re-rasterized onto the new image, #407):
  // the clear itself is required, this guard makes the destructive
  // consequence explicit instead of silent data loss after the file dialog.
  if ( m_sampleLayer && m_sampleLayer->featureCount() > 0 )
  {
    const auto ans = QMessageBox::question(
      this, tr( "Discard sample ROIs?" ),
      tr( "Opening a new image clears the %1 sample ROI(s) collected for the "
          "current image. They cannot be reused on another image. Open a new "
          "image anyway?" )
        .arg( m_sampleLayer->featureCount() ),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
    if ( ans != QMessageBox::Yes )
      return false;
  }
  const QString path = QFileDialog::getOpenFileName(
    this, tr( "Open source raster" ), QString(),
    tr( "Raster (*.tif *.tiff *.img *.jp2);;All files (*)" ) );
  if ( path.isEmpty() )
    return false;
  return openSourceRaster( path );
}

bool QgsClassificationMainWindow::openSourceRaster( const QString &path )
{
  // UI-11-F02 (#2310): enforcement point for the in-flight guard — direct
  // callers (project reload) bypass the dialog entry's early check.
  if ( m_classifyBusy )
  {
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "A classification run is in progress — wait for it to finish before opening a new image" ),
        5000 );
    return false;
  }
  ensureGdalInit();
  GDALDataset *ds = static_cast<GDALDataset *>(
    GDALOpen( path.toUtf8().constData(), GA_ReadOnly ) );
  if ( !ds )
  {
    SICNU_LOG_ERROR( SicnuLogTags::Classification, QString( "Failed to open source raster: %1" ).arg( path ) );
    if ( statusBar() )
      statusBar()->showMessage( tr( "Failed to open raster: %1" ).arg( path ),
                                5000 );
    return false;
  }

  const int sourceWidth = ds->GetRasterXSize();
  const int sourceHeight = ds->GetRasterYSize();
  const int sourceBandCount = ds->GetRasterCount();
  double sourceGt[6] = { 0.0, 1.0, 0.0, 0.0, 0.0, -1.0 };
  if ( ds->GetGeoTransform( sourceGt ) != CE_None )
  {
    // GDAL reports an unreferenced image with a positive-y identity transform.
    // Pixel-space rasterization in this studio uses the image row convention
    // (top-left origin, rows advance downward), so keep the explicit -1 Y
    // pixel size instead of letting that fallback vertically flip ROIs.
    sourceGt[0] = 0.0; sourceGt[1] = 1.0; sourceGt[2] = 0.0;
    sourceGt[3] = 0.0; sourceGt[4] = 0.0; sourceGt[5] = -1.0;
  }
  GDALClose( ds );

  auto *layer = new QgsRasterLayer( path, QFileInfo( path ).baseName(),
                                    QStringLiteral( "gdal" ) );
  if ( !layer->isValid() )
  {
    const QString error = layer->error().message( QgsErrorMessage::Text );
    delete layer;
    SICNU_LOG_ERROR( SicnuLogTags::Classification,
                     QStringLiteral( "Failed to load source raster layer: %1 (%2)" )
                       .arg( path, error ) );
    if ( statusBar() )
      statusBar()->showMessage( tr( "Failed to load raster layer: %1" ).arg( path ), 6000 );
    return false;
  }

  // Before the new image or its sample layer is shown. A queued landing
  // compares this epoch and returns without emitting roiDrawn.
  if ( m_toolMagicWand )
    m_toolMagicWand->supersedeInFlightFill();

  // Drop the previous image's sample features BEFORE publishing the new
  // georeference. A failed start/delete/commit must not rebuild those
  // features against the new GeoTransform, and must not report success.
  // Sync is suppressed so featureDeleted cannot rebuild mid-clear.
  if ( m_sampleLayer && m_sampleLayer->featureCount() > 0 )
  {
    const bool wasEditable = m_sampleLayer->isEditable();
    if ( !wasEditable && !m_sampleLayer->startEditing() )
    {
      delete layer;
      SICNU_LOG_ERROR( SicnuLogTags::Classification,
                       QStringLiteral( "Cannot start editing to clear sample ROIs for %1" ).arg( path ) );
      if ( statusBar() )
        statusBar()->showMessage(
          tr( "Cannot clear sample ROIs from the previous image; the new image was not opened" ),
          6000 );
      return false;
    }
    QgsFeatureIds allIds;
    QgsFeatureIterator clearIt = m_sampleLayer->getFeatures( QgsFeatureRequest().setNoAttributes() );
    QgsFeature clearF;
    while ( clearIt.nextFeature( clearF ) )
      allIds.insert( clearF.id() );
    mSuppressSampleSync = true;
    const bool deleted = allIds.isEmpty() || m_sampleLayer->deleteFeatures( allIds );
    const bool committed = deleted && ( wasEditable || m_sampleLayer->commitChanges() );
    if ( !deleted || !committed )
    {
      if ( !wasEditable && m_sampleLayer->isEditable() )
        m_sampleLayer->rollBack();
      mSuppressSampleSync = false;
      delete layer;
      SICNU_LOG_ERROR( SicnuLogTags::Classification,
                       QStringLiteral( "Cannot clear sample ROIs for %1" ).arg( path ) );
      if ( statusBar() )
        statusBar()->showMessage(
          tr( "Cannot clear sample ROIs from the previous image; the new image was not opened" ),
          6000 );
      return false;
    }
    mSuppressSampleSync = false;
  }

  // Publish metadata only after both GDAL and the Qt/QGIS layer accepted the
  // source. Otherwise a failed open used to replace the still-valid old
  // image's path/geotransform and report success.
  m_sourceRasterPath = path;
  m_sourceWidth = sourceWidth;
  m_sourceHeight = sourceHeight;
  m_sourceBandCount = sourceBandCount;
  std::copy( sourceGt, sourceGt + 6, m_sourceGt );
  if ( m_toolMagicWand )
    m_toolMagicWand->setSourceData( m_sourceRasterPath );

  {
    if ( m_sourceLayer )
    {
      // R2 take transfers ownership out of the store — delete on replace.
      removeSessionLayer( m_sourceLayer );
      delete m_sourceLayer;
      m_sourceLayer = nullptr;
    }
    m_sourceLayer = layer;
    // Source under samples: insert at bottom of stack (not top)
    addSessionLayer( layer, /*insertOnTop=*/false );
    ensureSampleLayer();
    // Samples were cleared before this georeference was published (#407).
    // setCrs() only mutates the layer CRS tag without reprojecting feature
    // geometries, so any leftover polygons would be re-rasterized against the
    // new raster's GeoTransform.
    if ( m_rois )
      m_rois->clear();
    if ( m_sampleLayer && layer->crs().isValid() )
      m_sampleLayer->setCrs( layer->crs() );
    applySampleLayerRenderer();
    // Ensure sample sits above source
    if ( m_sampleLayer )
    {
      removeSessionLayer( m_sampleLayer );
      addSessionLayer( m_sampleLayer, true );
    }
    rebuildRoisFromSampleLayer();
    if ( m_sessionMap )
    {
      m_sessionMap->zoomToLayer( layer );
      if ( m_sampleLayer )
        m_sessionMap->setCurrentLayer( m_sampleLayer );
    }
  }

  if ( m_canvas && layer->crs().isValid() )
  {
    // ROI tools receive canvas map coordinates. Pin this session canvas to the
    // raster CRS so those coordinates are the same space the inverse
    // geotransform/rasterizer expects; otherwise a project that changed the
    // canvas CRS silently shifted or dropped samples.
    m_canvas->setDestinationCrs( layer->crs() );
  }

  if ( m_toolSamPrompt )
  {
    m_toolSamPrompt->setSourceData( m_sourceRasterPath );
    m_toolSamPrompt->clearPrompts();
  }
  m_activeSamFeatureId = -1;
  m_activeSamFeatureIds.clear();
  if ( m_classifierBar )
    m_classifierBar->setSourceBands( m_sourceBandCount );

  // --- Invalidate downstream classification state from previous image (#406) ---
  // Remove stale preview layer
  replacePreviewLayer( nullptr );
  // Reset pre-loaded model backend, scaler, and path to prevent stale model reuse on new raster (#428)
  m_loadedBackend.reset();
  m_loadedScaler = RsFeatureScaler();
  m_loadedModelPath.clear();
  // Clear result paths so post-processing doesn't operate on old outputs
  m_lastClassifyPath.clear();
  m_lastPostRasterPath.clear();
  m_lastPostVectorPath.clear();
  m_lastMergeOutputPath.clear();
  m_pendingClassMerge = {};
  // Clear accuracy metrics
  if ( m_accuracyPanel )
    m_accuracyPanel->clear();
  m_accuracySource.clear();
  // Reset workflow step completion flags
  if ( m_workflow )
  {
    m_workflow->setHasSourceRaster( true );
    m_workflow->setHasFullClassifyResult( false );
    m_workflow->setHasAccuracyMetrics( false );
    m_workflow->setHasPostProcessResult( false );
    m_workflow->setPostProcessSkipped( false );
    m_workflow->setHasExportedOrLoadedToMain( false );
    m_workflow->setEvaluateReviewed( false );
  }
  if ( m_workflowBridge )
    m_workflowBridge->setSourceRasterArtifact( path.toStdString() );

  if ( m_flowchartWidget )
  {
    m_flowchartWidget->setSourceRasterInfo(
      QFileInfo( path ).fileName(), m_sourceWidth, m_sourceHeight, m_sourceBandCount,
      m_sourceLayer ? m_sourceLayer->crs().userFriendlyIdentifier() : QString() );
  }

  SICNU_LOG_INFO( SicnuLogTags::Classification, QString( "Source raster loaded: %1 (%2x%3, %4 bands)" )
    .arg( QFileInfo( path ).fileName() ).arg( m_sourceWidth ).arg( m_sourceHeight ).arg( m_sourceBandCount ) );
  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Loaded source image: %1 (%2×%3, %4 bands)" )
        .arg( QFileInfo( path ).fileName() )
        .arg( m_sourceWidth )
        .arg( m_sourceHeight )
        .arg( m_sourceBandCount ),
      4000 );
  return true;
}

bool QgsClassificationMainWindow::buildTrainingData( const QVector<int> &bands,
                                                     cv::Mat &X,
                                                     cv::Mat &y,
                                                     std::vector<int> *groupIds,
                                                     QString *errorMessage ) const
{
  if ( errorMessage )
    errorMessage->clear();
  if ( !m_rois || bands.isEmpty() || m_sourceRasterPath.isEmpty() )
  {
    if ( errorMessage )
      *errorMessage = tr( "No source raster or no bands selected" );
    return false;
  }
  if ( m_sourceWidth <= 0 || m_sourceHeight <= 0 )
  {
    if ( errorMessage )
      *errorMessage = tr( "Source raster is not loaded" );
    return false;
  }

  RsTrainingDataExtraction::Options options;
  options.ignore = currentIgnoreOptions();
  options.minSamples = 10;
  options.maxSamplesPerClass = 5000;
  options.maxCandidates = kRoiCandidateCeiling; // fail closed before a huge ROI set materializes
  if ( m_roiCandidateCapped )
  {
    // Cached indices are only a prefix. extract would treat that prefix as
    // the whole ROI and then read it; report the budget error instead.
    if ( errorMessage )
    {
      *errorMessage = QStringLiteral(
        "Training ROI set exceeds the candidate-pixel budget (%1)" )
                        .arg( options.maxCandidates );
    }
    return false;
  }

  QVector<RsTrainingGeometry> geometries;
  geometries.reserve( m_rois->rois().size() );
  for ( const RsRoi &roi : m_rois->rois() )
  {
    RsTrainingGeometry tg;
    tg.classId = roi.classId();
    tg.geometry = roi.geometry();
    tg.pixelIndices = roi.pixelIndices();
    geometries.push_back( tg );
  }

  const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
    m_sourceRasterPath, bands, geometries, options );
  if ( !res.ok )
  {
    if ( errorMessage )
      *errorMessage = res.errorMessage;
    return false;
  }
  X = res.X;
  y = res.y;
  if ( groupIds )
    *groupIds = res.sampleGroupIds;
  return true;
}

RsPixelIgnoreOptions QgsClassificationMainWindow::currentIgnoreOptions() const
{
  RsPixelIgnoreOptions opt;
  if ( !m_classifierBar )
    return opt;
  opt.useSourceNodata = m_classifierBar->useSourceNodata();
  opt.setIgnoreValuesFromText( m_classifierBar->ignoreValuesText() );
  opt.mode = ( m_classifierBar->ignoreMatchMode() == 1 )
               ? RsPixelIgnoreOptions::Mode::AllBands
               : RsPixelIgnoreOptions::Mode::AnyBand;
  return opt;
}

void QgsClassificationMainWindow::applyClassification()
{
  if ( m_classifyBusy )
  {
    // #704: the same entry doubles as Stop while a classification runs —
    // cancel used to be reachable only through the hidden job panel. The
    // executor observes the cooperative flag mid-tile; the busy state clears
    // when the terminal record lands (see the failure callback).
    if ( m_jobHandle.isRunning() )
    {
      statusBar()->showMessage( tr( "Cancelling classification..." ), 5000 );
      m_jobHandle.cancel();
    }
    return;
  }
  if ( m_sourceRasterPath.isEmpty() )
  {
    statusBar()->showMessage( tr( "First use File → Open source raster..." ), 5000 );
    return;
  }
  if ( !m_classifierBar )
    return;
  // UI-11-F04 (#2310): the bar's contract requires callers to refuse the
  // run on partially-invalid input instead of falling back to defaults.
  if ( !m_classifierBar->ensureBandsValid() )
    return;

  QVector<int> bands = m_classifierBar->selectedBands();
  if ( bands.isEmpty() )
  {
    // Default to the first min(3, sourceBands) bands.
    const int n = std::min( 3, m_sourceBandCount );
    for ( int i = 1; i <= n; ++i )
      bands.push_back( i );
  }
  if ( bands.isEmpty() )
  {
    statusBar()->showMessage( tr( "No bands available" ), 5000 );
    return;
  }

  QString outPath = m_classifierBar->outputPath();
  if ( outPath.isEmpty() )
  {
    outPath = QFileDialog::getSaveFileName(
      this, tr( "Output classified raster" ), QString(),
      tr( "GeoTIFF (*.tif)" ) );
    if ( outPath.isEmpty() )
      return;
    m_classifierBar->setOutputPath( outPath );
  }

  RsClassificationPipeline::Config cfg;
  cfg.sourceRaster = m_sourceRasterPath;
  cfg.outputRaster = outPath;
  cfg.bandIndices = bands;
  cfg.ignoreOptions = currentIgnoreOptions();

  // Phase 10A.1.3 — class colour table is always built from the current ROI
  // collection so the output GTiff palette stays consistent across both the
  // train-from-ROIs flow and the load-from-disk flow.
  const QHash<int, RsClassDef> classDefs = m_rois ? m_rois->classDefs()
                                                 : QHash<int, RsClassDef>();
  for ( auto it = classDefs.constBegin(); it != classDefs.constEnd(); ++it )
    cfg.classColors[it.key()] = it.value().color();

  if ( m_loadedBackend )
  {
    // Phase 10A.1.3 — a model was loaded from disk via File → "Load
    // classifier model...". Consume it (one-shot) and skip training.
    // testX/testY left empty so the pipeline run() skips accuracy.
    cfg.methodName = QStringLiteral( "Loaded (%1)" ).arg( m_loadedBackend->name() );
    cfg.backend = std::move( m_loadedBackend );
    // Let pipeline own sidecar validation (band/ scaler checks) even when
    // backend is pre-loaded — setting modelLoadPath triggers the hardened
    // branch at pipeline:194 which validates the sidecar before prediction.
    cfg.modelLoadPath = m_loadedModelPath;
    m_loadedModelPath.clear();
    // Apply sidecar scaler so tile features match training feature space
    // (pipeline will overwrite with sidecar scaler if validation succeeds).
    cfg.scaler = m_loadedScaler;
    m_loadedScaler = RsFeatureScaler();
    if ( statusBar() )
      statusBar()->showMessage( tr( "Use Loaded Model (skip training)" ), 3000 );
  }
  else
  {
    cv::Mat X, y;
    std::vector<int> groupIds;
    QString extractError;
    if ( !buildTrainingData( bands, X, y, &groupIds, &extractError ) )
    {
      statusBar()->showMessage( extractError, 6000 );
      return;
    }
    if ( X.rows < 10 )
    {
      statusBar()->showMessage(
        tr( "Not enough training samples (< 10 pixels) — draw ROIs or load saved samples first" ), 6000 );
      return;
    }

    const auto split = RsClassificationSplit::stratifiedSplit(
      X, y, m_classifierBar->trainRatio(), 42u, groupIds );
    if ( !fitScalerOntoConfig( split, cfg ) )
    {
      statusBar()->showMessage( tr( "Feature normalization failed" ), 5000 );
      return;
    }

    switch ( m_classifierBar->currentKind() )
    {
      case RsClassifierKind::NormalBayes:
        cfg.backend.reset( new RsClassifierNormalBayes );
        cfg.methodName = QStringLiteral( "NormalBayes" );
        break;
      case RsClassifierKind::SvmRbf:
        cfg.backend.reset( new RsClassifierSvm );
        cfg.methodName = QStringLiteral( "SVM_RBF" );
        break;
      case RsClassifierKind::KMeans:
      {
        QSet<int> uniqueLabels;
        for ( int i = 0; i < y.rows; ++i )
          uniqueLabels.insert( y.at<int>( i, 0 ) );
        cfg.backend.reset( new RsClassifierKMeans(
          std::max( 2, static_cast<int>( uniqueLabels.size() ) ) ) );
        cfg.methodName = QStringLiteral( "KMeans" );
        break;
      }
    }

    if ( m_classifierBar->currentKind() != RsClassifierKind::KMeans )
    {
      QString modelPath = QFileDialog::getSaveFileName(
        this, tr( "Save classifier model (optional)" ), QString(),
        tr( "OpenCV YAML (*.yml *.yaml);;All files (*)" ) );
      if ( !modelPath.isEmpty() )
      {
        if ( !modelPath.endsWith( QLatin1String( ".yml" ), Qt::CaseInsensitive )
             && !modelPath.endsWith( QLatin1String( ".yaml" ), Qt::CaseInsensitive )
             && !modelPath.endsWith( QLatin1String( ".xml" ), Qt::CaseInsensitive ) )
        {
          modelPath += QStringLiteral( ".yml" );
        }
        cfg.modelSavePath = modelPath;
        mLastModelPath = modelPath;
      }
    }
  }

  const QString algoForLog = cfg.methodName;
  QString outForLog = outPath;
  SICNU_LOG_INFO( SicnuLogTags::Classification, QString( "Classification started: algo=%1, bands=%2, output=%3" )
    .arg( cfg.methodName ).arg( cfg.bandIndices.size() ).arg( QFileInfo( outPath ).fileName() ) );
  setClassifyBusy( true );

  sicnu::jobs::JobRequest req;
  req.algorithmId = "module:classify:apply";
  req.title = QStringLiteral( "Classification: %1" ).arg( algoForLog ).toStdString();
  req.source = "module";
  req.exclusive = true;
  req.params["output"] = outForLog.toStdString();

  auto cfgPtr = std::make_shared<RsClassificationPipeline::Config>( std::move( cfg ) );
  auto accuracyPtr = std::make_shared<RsAccuracyAssessment::Result>();

  m_jobHandle.submitJob(
    req,
    [cfgPtr, accuracyPtr]( const sicnu::jobs::JobRequest &request,
                           sicnu::operators::RSOperatorContext &ctx ) {
      ctx.logInfo( "Running supervised classification apply" );
      ctx.reportProgress( 0.0, "Classifying" );

      const auto res = RsClassificationPipeline::run(
        std::move( *cfgPtr ),
        [&ctx]( double fraction, const QString &msg ) {
          ctx.reportProgress( fraction, msg.toStdString() );
          return !ctx.isCancelled();
        } );

      if ( ctx.isCancelled() || res.error == RsClassificationPipelineResult::Error::Cancelled )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
      }
      if ( !res.ok )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::ComputationError,
          res.errorMessage.toStdString() );
      }
      *accuracyPtr = res.accuracy;
      Json::Value result( Json::objectValue );
      result["output"] = request.params.get( "output", "" ).asString();
      // qint64 → Json::Value is ambiguous under GCC 16's jsoncpp headers; the
      // explicit Int64 keeps the value identical on every toolchain.
      result["totalPixels"] = Json::Value( static_cast<Json::Int64>( res.totalPixels ) );
      result["durationMs"] = Json::Value( static_cast<Json::Int64>( res.durationMs ) );
      if ( !res.accuracy.classIds.isEmpty() )
      {
        result["overallAccuracy"] = res.accuracy.overallAccuracy;
        result["kappa"] = res.accuracy.kappa;
      }
      return result;
    },
    /*cancelCallback=*/nullptr,
    /*autoLoad=*/false,
    [this, outForLog, algoForLog, accuracyPtr]( const QString &, const Json::Value &payload ) {
      setClassifyBusy( false );

      auto *classLayer = new QgsRasterLayer(
        outForLog,
        QFileInfo( outForLog ).baseName() + tr( " (classification)" ),
        QStringLiteral( "gdal" ) );
      if ( !classLayer->isValid() )
      {
        const QString detail = classLayer->error().message( QgsErrorMessage::Text );
        delete classLayer;
        if ( m_workflow )
          m_workflow->setHasFullClassifyResult( false );
        const QString message = detail.isEmpty()
          ? tr( "Classification failed: the result raster is not a valid layer" )
          : tr( "Classification failed: the result raster is not a valid layer (%1)" ).arg( detail );
        SICNU_LOG_ERROR( SicnuLogTags::Classification, message );
        if ( statusBar() )
          statusBar()->showMessage( message, 6000 );
        refreshWorkflowUi();
        return;
      }

      m_lastClassifyPath = outForLog;
      writeClassMetadataSidecar( outForLog );

      if ( m_workflow )
        m_workflow->setHasFullClassifyResult( true );
      if ( m_flowchartWidget )
        m_flowchartWidget->setClassificationInfo( algoForLog, 0 );

      if ( m_accuracyPanel && !accuracyPtr->classIds.isEmpty() )
      {
        QHash<int, QString> names;
        if ( m_rois )
        {
          const auto defs = m_rois->classDefs();
          for ( auto it = defs.constBegin(); it != defs.constEnd(); ++it )
            names[it.key()] = it.value().name();
        }
        m_accuracyPanel->setResult( *accuracyPtr, names );
        if ( m_workflow )
          m_workflow->setHasAccuracyMetrics( true );
        // UI-11-F05 (#2310): the flowchart accuracy badge must reflect the
        // real metrics instead of the permanent "not assessed" placeholder.
        if ( m_flowchartWidget )
          m_flowchartWidget->setAccuracyInfo( accuracyPtr->overallAccuracy, accuracyPtr->kappa );
      }

      replacePreviewLayer( classLayer );
      addSessionLayer( classLayer, true );
      if ( m_workflowBridge )
        m_workflowBridge->setClassifiedOutputArtifact( outForLog.toStdString() );

      const int totalPixels = payload.get( "totalPixels", 0 ).asInt();
      const int durationMs = payload.get( "durationMs", 0 ).asInt();

      QJsonObject obj{
        { QStringLiteral( "event" ), QStringLiteral( "classify_finished" ) },
        { QStringLiteral( "algo" ), algoForLog },
        { QStringLiteral( "total_pixels" ), totalPixels },
        { QStringLiteral( "duration_ms" ), durationMs },
        { QStringLiteral( "status" ), QStringLiteral( "ok" ) }
      };
      if ( payload.isMember( "overallAccuracy" ) )
      {
        obj.insert( QStringLiteral( "overall_accuracy" ), payload["overallAccuracy"].asDouble() );
        obj.insert( QStringLiteral( "kappa" ), payload["kappa"].asDouble() );
      }
      if ( statusBar() )
        statusBar()->showMessage(
          tr( "Classification finished: %1 (%2 ms)" )
            .arg( QFileInfo( outForLog ).fileName() )
            .arg( durationMs ),
          6000 );
      refreshWorkflowUi();
    },
    [this]( const QString &err, bool isCanceled ) {
      setClassifyBusy( false );
      if ( isCanceled )
      {
        SICNU_LOG_WARN( SicnuLogTags::Classification, QStringLiteral( "Classification cancelled" ) );
        if ( statusBar() )
          statusBar()->showMessage( tr( "Classification cancelled" ), 3000 );
      }
      else
      {
        SICNU_LOG_ERROR( SicnuLogTags::Classification, QString( "Classification failed: %1" ).arg( err ) );
        if ( statusBar() )
          statusBar()->showMessage( tr( "Classification failed: %1" ).arg( err ), 6000 );
      }
    }
  );

  if ( statusBar() )
    statusBar()->showMessage( tr( "Classifying..." ), 3000 );
}

void QgsClassificationMainWindow::applyPreview()
{
  if ( m_classifyBusy )
    return;
  if ( m_sourceRasterPath.isEmpty() )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "First use File → Open source raster..." ), 5000 );
    return;
  }
  if ( !m_classifierBar )
    return;
  // UI-11-F04 (#2310): the bar's contract requires callers to refuse the
  // run on partially-invalid input instead of falling back to defaults.
  if ( !m_classifierBar->ensureBandsValid() )
    return;

  QVector<int> bands = m_classifierBar->selectedBands();
  if ( bands.isEmpty() )
  {
    const int n = std::min( 3, m_sourceBandCount );
    for ( int i = 1; i <= n; ++i )
      bands.push_back( i );
  }
  if ( bands.isEmpty() )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "No bands available" ), 5000 );
    return;
  }

  cv::Mat X, y;
  std::vector<int> previewGroupIds;
  QString previewExtractError;
  if ( !buildTrainingData( bands, X, y, &previewGroupIds, &previewExtractError ) )
  {
    if ( statusBar() )
      statusBar()->showMessage( previewExtractError, 6000 );
    return;
  }
  if ( X.rows < 10 )
  {
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "Not enough training samples (< 10 pixels) — draw ROIs or load saved samples first" ), 6000 );
    return;
  }

  // Viewport-cropped preview: only classify the current canvas extent.
  if ( !m_canvas )
    return;
  const RsPixelWindow win = rsMapExtentToPixelWindow(
    m_canvas->extent(), m_sourceGt, m_sourceWidth, m_sourceHeight );
  if ( !win.valid )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "The viewport is outside the image extent" ), 5000 );
    return;
  }

  const QString outPath = QDir::temp().filePath(
    QStringLiteral( "classify_preview_%1.tif" )
      .arg( QUuid::createUuid().toString( QUuid::WithoutBraces ) ) );

  RsClassificationPipeline::Config cfg;
  cfg.sourceRaster = m_sourceRasterPath;
  cfg.outputRaster = outPath;
  cfg.bandIndices = bands;
  cfg.ignoreOptions = currentIgnoreOptions();
  cfg.cropToWindow = true;
  cfg.window = win;
  const auto split = RsClassificationSplit::stratifiedSplit(
    X, y, m_classifierBar->trainRatio(), 42u, previewGroupIds );
  if ( !fitScalerOntoConfig( split, cfg ) )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Feature normalization failed" ), 5000 );
    return;
  }

  const QHash<int, RsClassDef> classDefs = m_rois ? m_rois->classDefs()
                                                 : QHash<int, RsClassDef>();
  for ( auto it = classDefs.constBegin(); it != classDefs.constEnd(); ++it )
    cfg.classColors[it.key()] = it.value().color();

  switch ( m_classifierBar->currentKind() )
  {
    case RsClassifierKind::NormalBayes:
      cfg.backend.reset( new RsClassifierNormalBayes );
      cfg.methodName = QStringLiteral( "NormalBayes" );
      break;
    case RsClassifierKind::SvmRbf:
      cfg.backend.reset( new RsClassifierSvm );
      cfg.methodName = QStringLiteral( "SVM_RBF" );
      break;
    case RsClassifierKind::KMeans:
    {
      QSet<int> uniqueLabels;
      for ( int i = 0; i < y.rows; ++i )
        uniqueLabels.insert( y.at<int>( i, 0 ) );
      cfg.backend.reset( new RsClassifierKMeans(
        std::max( 2, static_cast<int>( uniqueLabels.size() ) ) ) );
      cfg.methodName = QStringLiteral( "KMeans" );
      break;
    }
  }

  auto cfgPtr = std::make_shared<RsClassificationPipeline::Config>( std::move( cfg ) );
  QString outForLog = outPath;
  setClassifyBusy( true );

  sicnu::jobs::JobRequest req;
  req.algorithmId = "module:classify:preview";
  req.title = QStringLiteral( "Classification preview" ).toStdString();
  req.source = "module";
  req.exclusive = false;
  req.params["output"] = outForLog.toStdString();

  m_jobHandle.submitJob(
    req,
    [cfgPtr]( const sicnu::jobs::JobRequest &request,
              sicnu::operators::RSOperatorContext &ctx ) {
      ctx.logInfo( "Running classification preview" );
      const auto res = RsClassificationPipeline::run(
        std::move( *cfgPtr ),
        [&ctx]( double fraction, const QString &msg ) {
          ctx.reportProgress( fraction, msg.toStdString() );
          return !ctx.isCancelled();
        } );

      if ( ctx.isCancelled() || res.error == RsClassificationPipelineResult::Error::Cancelled )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
      }
      if ( !res.ok )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::ComputationError,
          res.errorMessage.toStdString() );
      }
      Json::Value result( Json::objectValue );
      result["output"] = request.params.get( "output", "" ).asString();
      result["durationMs"] = res.durationMs;
      return result;
    },
    /*cancelCallback=*/nullptr,
    /*autoLoad=*/false,
    [this, outForLog]( const QString &, const Json::Value &payload ) {
      setClassifyBusy( false );
      auto *previewLayer = new QgsRasterLayer(
        outForLog, QStringLiteral( "classify_preview" ),
        QStringLiteral( "gdal" ) );
      if ( !previewLayer->isValid() )
      {
        // Leave the previous preview in place and do not report success.
        const QString detail = previewLayer->error().message( QgsErrorMessage::Text );
        delete previewLayer;
        const QString message = detail.isEmpty()
          ? tr( "Preview failed: the result raster is not a valid layer" )
          : tr( "Preview failed: the result raster is not a valid layer (%1)" ).arg( detail );
        SICNU_LOG_ERROR( SicnuLogTags::Classification, message );
        if ( statusBar() )
          statusBar()->showMessage( message, 6000 );
        return;
      }
      replacePreviewLayer( previewLayer );
      addSessionLayer( previewLayer, true );
      const int durationMs = payload.get( "durationMs", 0 ).asInt();
      if ( statusBar() )
        statusBar()->showMessage( tr( "Preview finished (%1 ms)" ).arg( durationMs ), 5000 );
    },
    [this]( const QString &err, bool isCanceled ) {
      setClassifyBusy( false );
      if ( statusBar() )
        statusBar()->showMessage( isCanceled ? tr( "Preview cancelled" ) : tr( "Preview failed: %1" ).arg( err ), 6000 );
    }
  );

  if ( statusBar() )
    statusBar()->showMessage( tr( "Previewing..." ), 3000 );
}

void QgsClassificationMainWindow::openPostProcessDialog( int algorithm )
{
  if ( m_classifyBusy )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "A task is currently running; please wait" ), 3000 );
    return;
  }

  const auto algo = static_cast<RsPostProcessDialog::Algorithm>( algorithm );
  RsPostProcessDialog dlg( algo, this );

  // Prefer last classify result as input; else last post-process raster.
  QString defIn = m_lastClassifyPath;
  if ( defIn.isEmpty() )
    defIn = m_lastPostRasterPath;
  dlg.setDefaultInputPath( defIn );
  if ( !defIn.isEmpty() )
  {
    const QFileInfo fi( defIn );
    QString suffix;
    switch ( algo )
    {
      case RsPostProcessDialog::Algorithm::Sieve:
        suffix = QStringLiteral( "_sieve.tif" );
        break;
      case RsPostProcessDialog::Algorithm::Majority:
        suffix = QStringLiteral( "_majority.tif" );
        break;
      case RsPostProcessDialog::Algorithm::Clump:
        suffix = QStringLiteral( "_clump.tif" );
        break;
      case RsPostProcessDialog::Algorithm::Recode:
        suffix = QStringLiteral( "_recode.tif" );
        break;
      case RsPostProcessDialog::Algorithm::Polygonize:
        suffix = QStringLiteral( "_poly.gpkg" );
        break;
    }
    dlg.setDefaultOutputPath(
      fi.absolutePath() + QLatin1Char( '/' ) + fi.completeBaseName() + suffix );
  }

  if ( dlg.exec() != QDialog::Accepted )
    return;

  RsPostProcessConfig cfg;
  QString err;
  if ( !dlg.buildConfig( cfg, &err ) )
  {
    QMessageBox::warning( this, RsPostProcessDialog::algorithmTitle( algo ), err );
    return;
  }
  runPostProcess( cfg, dlg.loadToLayerTree(),
                  RsPostProcessDialog::algorithmTitle( algo ),
                  RsPostProcessDialog::algorithmId( algo ) );
}

void QgsClassificationMainWindow::runPostProcess( const RsPostProcessConfig &cfgIn,
                                                  bool loadToLayers,
                                                  const QString &jobTitle,
                                                  const QString &algorithmId )
{
  startPostProcessTask( cfgIn, loadToLayers, jobTitle, algorithmId );
}

long QgsClassificationMainWindow::startPostProcessTask(
  const RsPostProcessConfig &cfgIn,
  bool loadToLayers,
  const QString &jobTitle,
  const QString &algorithmId )
{
  if ( m_classifyBusy )
    return -1;

  const RsPostProcessConfig &cfg = cfgIn;
  const QString outRaster = cfg.outputRasterPath;
  const QString outVector = cfg.outputVectorPath;
  const bool doPoly = cfg.runPolygonize;
  const bool polygonizeIntermediate = doPoly
                                      && QFileInfo( outRaster ).fileName().startsWith( QStringLiteral( "sicnu_polygonize_labels_" ) )
                                      && QFileInfo( outRaster ).absolutePath() == QDir::temp().absolutePath();
  // A merge sets m_lastMergeOutputPath before submitting; every other entry
  // clears it so the success callback only registers merges in DataManager
  // and does not apply a staged relabel to an unrelated output.
  if ( m_lastMergeOutputPath != outRaster )
  {
    m_lastMergeOutputPath.clear();
    m_pendingClassMerge = {};
  }
  setClassifyBusy( true );

  sicnu::jobs::JobRequest req;
  req.algorithmId = algorithmId.isEmpty()
                      ? "module:classify:postprocess"
                      : algorithmId.toStdString();
  req.title = ( jobTitle.isEmpty() ? tr( "Post-Classification" ) : jobTitle ).toStdString();
  req.source = "module";
  req.exclusive = true;
  req.params["input"] = cfgIn.inputPath.toStdString();
  if ( !outRaster.isEmpty() )
    req.params["output"] = outRaster.toStdString();
  if ( !outVector.isEmpty() )
    req.params["outputVector"] = outVector.toStdString();
  req.params["loadOutputsToMain"] = loadToLayers;

  const long taskId = m_jobHandle.submitJob(
    req,
    [cfg]( const sicnu::jobs::JobRequest &,
           sicnu::operators::RSOperatorContext &ctx ) {
      ctx.logInfo( "Running classification post-process" );
      ctx.reportProgress( 0.0, "Post-process" );
      // R32-T06: this task runs on the stack and never enters QgsTaskManager,
      // so its QgsFeedback is never cancelled — without forwarding the job's
      // own cancel predicate the in-stage polls (sieve/majority/clump) would
      // answer "not cancelled" for the whole scan and a cancelled run would
      // still publish its raster. ctx outlives task.run(), so the reference is
      // valid for the whole call.
      RsPostProcessConfig taskCfg = cfg;
      taskCfg.isCanceled = [&ctx]() { return ctx.isCancelled(); };
      RsPostProcessTask task( taskCfg );
      const bool ok = task.run();
      if ( ctx.isCancelled()
           || ( !ok && task.result().errorMessage == QStringLiteral( "Cancelled" ) ) )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
      }
      if ( !ok )
      {
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::ComputationError,
          task.result().errorMessage.toStdString() );
      }
      Json::Value result( Json::objectValue );
      result["durationMs"] = task.result().durationMs;
      if ( !task.config().outputRasterPath.isEmpty() )
        result["output"] = task.config().outputRasterPath.toStdString();
      if ( !task.config().outputVectorPath.isEmpty() )
        result["outputVector"] = task.config().outputVectorPath.toStdString();
      return result;
    },
    /*cancelCallback=*/nullptr,
    /*autoLoad=*/false,
    [this, outRaster, outVector, doPoly, polygonizeIntermediate, loadToLayers]( const QString &, const Json::Value &payload ) {
      // Samples and class defs change only once this recode has published.
      // A failed commit leaves both untouched, so the raster must not be
      // adopted either (#2722).
      if ( m_pendingClassMerge.active && m_lastMergeOutputPath == outRaster )
      {
        if ( !applyPendingClassMerge() )
        {
          setClassifyBusy( false );
          QFile::remove( outRaster );
          m_lastMergeOutputPath.clear();
          return;
        }
      }
      setClassifyBusy( false );

      // A requested output that is not a valid layer is a failure, same as
      // preview and full classify: do not record the step or say finished.
      const bool wantRasterLayer = loadToLayers && !doPoly && !outRaster.isEmpty();
      const bool wantVectorLayer = loadToLayers && doPoly && !outVector.isEmpty();
      QgsRasterLayer *resultLayer = nullptr;
      QgsVectorLayer *vectorLayer = nullptr;
      const auto failInvalid = [&]( const QString &message ) {
        delete resultLayer;
        resultLayer = nullptr;
        delete vectorLayer;
        vectorLayer = nullptr;
        if ( polygonizeIntermediate )
          QFile::remove( outRaster );
        m_lastMergeOutputPath.clear();
        if ( m_workflow )
          m_workflow->setHasPostProcessResult( false );
        SICNU_LOG_ERROR( SicnuLogTags::Classification, message );
        if ( statusBar() )
          statusBar()->showMessage( message, 6000 );
        refreshWorkflowUi();
      };
      if ( wantRasterLayer )
      {
        resultLayer = new QgsRasterLayer(
          outRaster, QFileInfo( outRaster ).baseName() + tr( " (post-processing)" ),
          QStringLiteral( "gdal" ) );
        if ( !resultLayer->isValid() )
        {
          const QString detail = resultLayer->error().message( QgsErrorMessage::Text );
          const QString message = detail.isEmpty()
            ? tr( "Post-processing failed: the result raster is not a valid layer" )
            : tr( "Post-processing failed: the result raster is not a valid layer (%1)" ).arg( detail );
          failInvalid( message );
          return;
        }
      }
      if ( wantVectorLayer )
      {
        vectorLayer = new QgsVectorLayer(
          outVector, QFileInfo( outVector ).baseName() + tr( " (vector)" ),
          QStringLiteral( "ogr" ) );
        if ( !vectorLayer->isValid() )
        {
          const QString detail = vectorLayer->error().message( QgsErrorMessage::Text );
          const QString message = detail.isEmpty()
            ? tr( "Post-processing failed: the result vector is not a valid layer" )
            : tr( "Post-processing failed: the result vector is not a valid layer (%1)" ).arg( detail );
          failInvalid( message );
          return;
        }
      }

      if ( m_workflow )
        m_workflow->setHasPostProcessResult( true );
      if ( m_flowchartWidget )
        m_flowchartWidget->setPostProcessInfo(
          outRaster.isEmpty() ? QString() : QFileInfo( outRaster ).fileName() );

      if ( !outRaster.isEmpty() && !polygonizeIntermediate )
      {
        m_lastPostRasterPath = outRaster;
        writeClassMetadataSidecar( outRaster );
        // Merge outputs are also registered in the shell Data Manager; every
        // other post-process op only adds a session layer.
        if ( m_lastMergeOutputPath == outRaster )
        {
          registerOutputInDataManager( outRaster );
          m_lastMergeOutputPath.clear();
        }
      }
      if ( doPoly && !outVector.isEmpty() )
        m_lastPostVectorPath = outVector;
      if ( polygonizeIntermediate )
        QFile::remove( outRaster );

      bool loadedIntoLayers = false;
      if ( resultLayer )
      {
        replacePreviewLayer( resultLayer );
        addSessionLayer( resultLayer, true );
        loadedIntoLayers = true;
      }
      if ( vectorLayer )
      {
        addSessionLayer( vectorLayer, true );
        loadedIntoLayers = true;
      }

      const int durationMs = payload.get( "durationMs", 0 ).asInt();
      if ( statusBar() )
      {
        QString msg = tr( "Post-processing finished (%1 ms)" ).arg( durationMs );
        if ( !outRaster.isEmpty() )
          msg += QStringLiteral( ": " ) + QFileInfo( outRaster ).fileName();
        if ( doPoly && !outVector.isEmpty() )
          msg += tr( "; vectors %1" ).arg( QFileInfo( outVector ).fileName() );
        if ( loadedIntoLayers )
          msg += tr( "(loaded into layers)" );
        statusBar()->showMessage( msg, 6000 );
      }
      refreshWorkflowUi();
    },
    [this, outRaster, polygonizeIntermediate]( const QString &err, bool isCanceled ) {
      setClassifyBusy( false );
      if ( polygonizeIntermediate )
        QFile::remove( outRaster );
      // The recode did not become the session result. Drop the staged
      // relabel so the class table and sample labels stay as they were.
      m_pendingClassMerge = {};
      m_lastMergeOutputPath.clear();
      if ( isCanceled )
      {
        if ( statusBar() )
          statusBar()->showMessage( tr( "Post-processing cancelled" ), 3000 );
      }
      else
      {
        SICNU_LOG_ERROR( SicnuLogTags::Classification,
                         QStringLiteral( "Post-process failed: %1" ).arg( err ) );
        if ( statusBar() )
          statusBar()->showMessage( tr( "Post-processing failed: %1" ).arg( err ), 6000 );
      }
    }
  );

  if ( statusBar() )
    statusBar()->showMessage( tr( "Post-processing..." ), 3000 );
  return taskId;
}

void QgsClassificationMainWindow::runCrossValidation()
{
  if ( m_classifyBusy )
    return;
  if ( m_sourceRasterPath.isEmpty() )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Open the source raster first" ), 5000 );
    return;
  }
  if ( !m_classifierBar )
    return;
  // UI-11-F04 (#2310): the bar's contract requires callers to refuse the
  // run on partially-invalid input instead of falling back to defaults.
  if ( !m_classifierBar->ensureBandsValid() )
    return;

  QVector<int> bands = m_classifierBar->selectedBands();
  if ( bands.isEmpty() )
  {
    const int n = std::min( 3, m_sourceBandCount );
    for ( int i = 1; i <= n; ++i )
      bands.push_back( i );
  }
  cv::Mat X, y;
  QString cvExtractError;
  if ( !buildTrainingData( bands, X, y, nullptr, &cvExtractError ) )
  {
    if ( statusBar() )
      statusBar()->showMessage( cvExtractError, 6000 );
    return;
  }
  if ( X.rows < 25 )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "CV requires ≥ 25 pixels" ), 5000 );
    return;
  }

  const auto kind = m_classifierBar->currentKind();
  if ( kind == RsClassifierKind::KMeans )
  {
    QMessageBox::information(
      this, tr( "K-Means CV" ),
      tr( "K-means cross-validation is not applicable (cluster ↔ class labels do not align).\n"
          "Use Normal Bayes or SVM." ) );
    return;
  }
  auto factory = [kind]() -> std::unique_ptr<RsClassifierBackend>
  {
    switch ( kind )
    {
      case RsClassifierKind::NormalBayes:
        return std::make_unique<RsClassifierNormalBayes>();
      case RsClassifierKind::SvmRbf:
        return std::make_unique<RsClassifierSvm>();
      default:
        return nullptr;
    }
  };

  startCrossValidationTask( X, y, std::move( factory ) );
}

long QgsClassificationMainWindow::startCrossValidationTask(
  const cv::Mat &X,
  const cv::Mat &y,
  std::function<std::unique_ptr<RsClassifierBackend>()> factory )
{
  if ( m_classifyBusy )
    return -1;

  setClassifyBusy( true );

  sicnu::jobs::JobRequest req;
  req.algorithmId = "module:classify:cv";
  req.title = tr( "5-fold Cross-Validation" ).toStdString();
  req.source = "module";
  req.exclusive = false;

  const long taskId = m_jobHandle.submitJob(
    req,
    [X, y, factory]( const sicnu::jobs::JobRequest &,
                     sicnu::operators::RSOperatorContext &ctx ) {
      ctx.logInfo( "Running 5-fold cross validation" );
      ctx.reportProgress( 0.0, "CV" );
      // Port of the deleted pipeline CV pass-through (ADR 0053): the
      // between-fold cancel check reports a fixed 0.5 progress fraction, so
      // the UI sits at 50% during the run.
      const auto res = RsCrossValidation::kFold(
        X, y, factory, 5, /*scaleFeatures=*/true,
        [&ctx]() {
          ctx.reportProgress( 0.5,
                              QStringLiteral( "Cross validation running..." ).toStdString() );
          return ctx.isCancelled();
        } );

      if ( ctx.isCancelled() || !res.ok() )
      {
        if ( ctx.isCancelled() )
        {
          throw sicnu::operators::RSOperatorError(
            sicnu::operators::ErrorCode::Cancelled, "Cancelled" );
        }
        throw sicnu::operators::RSOperatorError(
          sicnu::operators::ErrorCode::ComputationError,
          res.errorMessage.isEmpty()
            ? "Cross validation failed"
            : res.errorMessage.toStdString() );
      }
      Json::Value result( Json::objectValue );
      result["meanAccuracy"] = res.meanAccuracy;
      result["stdAccuracy"] = res.stdAccuracy;
      Json::Value folds( Json::arrayValue );
      for ( double acc : res.foldAccuracies )
        folds.append( acc );
      result["foldAccuracies"] = folds;
      return result;
    },
    /*cancelCallback=*/nullptr,
    /*autoLoad=*/false,
    [this]( const QString &, const Json::Value &payload ) {
      setClassifyBusy( false );
      const double meanAcc = payload.get( "meanAccuracy", 0.0 ).asDouble();
      const double stdAcc = payload.get( "stdAccuracy", 0.0 ).asDouble();
      QStringList lines;
      const Json::Value &folds = payload["foldAccuracies"];
      for ( Json::ArrayIndex i = 0; i < folds.size(); ++i )
        lines << tr( "Fold %1: %2%" ).arg( i + 1 ).arg( folds[i].asDouble() * 100, 0, 'f', 1 );
      lines << QString();
      lines << tr( "Mean accuracy: %1% ± %2%" )
                  .arg( meanAcc * 100, 0, 'f', 1 )
                  .arg( stdAcc * 100, 0, 'f', 1 );
      QMessageBox::information(
        this, tr( "5-fold Cross Validation" ),
        lines.join( QStringLiteral( "\n" ) ) );
      if ( statusBar() )
        statusBar()->showMessage( tr( "Cross-validation finished" ), 3000 );
    },
    [this]( const QString &err, bool isCanceled ) {
      setClassifyBusy( false );
      if ( statusBar() )
        statusBar()->showMessage( isCanceled ? tr( "Cross-validation cancelled" ) : tr( "Cross-validation failed: %1" ).arg( err ), 5000 );
    }
  );

  if ( statusBar() )
    statusBar()->showMessage( tr( "5-fold CV running..." ), 3000 );
  return taskId;
}

void QgsClassificationMainWindow::recomputeSpectralCurves()
{
  // Every exit supersedes in-flight work: an early clear/return without
  // this bump would let a dispatched worker land afterwards and repaint
  // stale curves over the cleared state (review S2).
  ++m_spectralRecomputeEpoch;
  if ( !m_spectralCurve )
    return;
  if ( m_sourceRasterPath.isEmpty() || !m_rois )
  {
    m_spectralCurve->setClassCurves( {} );
    return;
  }
  if ( m_sourceWidth <= 0 || m_sourceHeight <= 0 )
    return;

  // Pick bands: use ClassifierBar selection if available; otherwise the
  // first min(6, m_sourceBandCount) bands.
  // UI-11-F04 (#2310): refuse partially-invalid band input rather than
  // silently substituting default bands.
  if ( m_classifierBar && !m_classifierBar->ensureBandsValid() )
    return;
  QVector<int> bands = m_classifierBar ? m_classifierBar->selectedBands()
                                      : QVector<int>{};
  if ( bands.isEmpty() )
  {
    const int n = std::min( 6, m_sourceBandCount );
    for ( int i = 1; i <= n; ++i )
      bands.push_back( i );
  }
  if ( bands.isEmpty() )
    return;

  // #1794: the raster read + accumulation used to run inline in this slot —
  // a full-scanline GDAL re-read per ROI row x band on every ROI change,
  // ON THE GUI THREAD, freezing the studio on large rasters. The GUI side
  // now only snapshots PLAIN inputs (per-class pixel indices — rasterizing
  // geometry for ROIs without cached indices happens here, bounded by the
  // pixel set) and the whole read/accumulate pass runs on the bounded scan
  // pool (#797). Curves land through the event loop; a newer recompute (or
  // window death) drops the stale landing.
  ensureGdalInit();
  const int W = m_sourceWidth;
  const int H = m_sourceHeight;

  // Identity gate (#1746): only classes present in classDefs may accumulate —
  // an orphan classId would default-insert an empty per-band vector and the
  // first [bi] += write would be an out-of-bounds heap write.
  const QHash<int, RsClassDef> classDefs = m_rois->classDefs();
  QHash<int, QVector<quint64>> idxByClass;
  int orphanRoiCount = 0;
  for ( const RsRoi &roi : m_rois->rois() )
  {
    if ( roi.classId() <= 0 )
      continue;
    if ( !classDefs.contains( roi.classId() ) )
    {
      ++orphanRoiCount;
      continue;
    }
    QVector<quint64> idx = roi.pixelIndices();
    if ( idx.isEmpty() )
    {
      const BurnedRoiPixels burned = burnRoiPixels( roi.geometry(), m_sourceGt, W, H );
      idx = burned.indices;
    }
    auto &bucket = idxByClass[roi.classId()];
    for ( quint64 i : idx )
    {
      if ( i < static_cast<quint64>( W ) * H )
        bucket.push_back( i );
    }
  }

  // Plain class metadata for the worker (color/name are value types).
  struct ClassMeta
  {
    int classId;
    QColor color;
    QString name;
  };
  QVector<ClassMeta> classList;
  classList.reserve( classDefs.size() );
  for ( auto it = classDefs.constBegin(); it != classDefs.constEnd(); ++it )
    classList.append( { it.key(), it.value().color(), it.value().name() } );

  const QString rasterPath = m_sourceRasterPath;
  // Snapshot the NoData / user-ignore rules on the GUI thread (#1794): the
  // worker used to accumulate raw DN, so a -9999 border or a declared ignore
  // value polluted every class mean and sigma.
  const RsPixelIgnoreOptions ignore = currentIgnoreOptions();
  const quint64 requestEpoch = ++m_spectralRecomputeEpoch;
  const quint64 scanGeneration =
    sicnu::app::RsScanPool::instance().nextGeneration( this );
  m_spectralRecomputeScan = scanGeneration;
  // Created on the GUI thread. The pool only copies this shared_ptr; the
  // QPointer is read inside the queued lambda (UI3-01-F11).
  const auto landing = std::make_shared<QPointer<QgsClassificationMainWindow>>( this );
  // Owner key captured on the GUI thread: isStale's owner map is keyed by
  // raw address — reading the QPointer's internals off-thread would race
  // with GUI-thread destruction (review S3).
  const void *ownerKey = static_cast<const void *>( this );

  sicnu::app::RsScanPool::instance().pool().start(
    [landing, ownerKey, rasterPath, bands, idxByClass, classList, ignore, W, H, requestEpoch, scanGeneration]() {
      [[maybe_unused]] GuiPointerHold<QgsClassificationMainWindow> hold{ landing };
      QVector<RsSpectralCurveWidget::Curve> curves;
      if ( sicnu::app::RsScanPool::instance().isStale( scanGeneration, ownerKey ) )
        return;

      GDALDataset *ds = static_cast<GDALDataset *>(
        GDALOpen( rasterPath.toUtf8().constData(), GA_ReadOnly ) );
      if ( !ds )
        return;
      const int dsW = ds->GetRasterXSize();
      const int dsH = ds->GetRasterYSize();
      const int nBands = ds->GetRasterCount();
      bool bandOk = true;
      for ( int b : bands )
      {
        if ( b < 1 || b > nBands )
        {
          bandOk = false;
          break;
        }
      }
      if ( !bandOk || dsW <= 0 || dsH <= 0 )
      {
        GDALClose( ds );
        return;
      }

      // Read only ROI pixel values per band (much less memory than full raster)
      QHash<int, std::vector<double>> bandSums;   // classId -> per-band sum
      QHash<int, std::vector<double>> bandSumSq;  // classId -> per-band sum of squares
      // classId -> per-band count of valid (non-NoData / non-ignored) pixels.
      // A pixel can be valid in one band and ignored in another, so the mean
      // and sigma of each band divide by their own count.
      QHash<int, std::vector<int>> bandPixelCount;

      for ( const auto &meta : classList )
      {
        bandSums[meta.classId].resize( bands.size(), 0.0 );
        bandSumSq[meta.classId].resize( bands.size(), 0.0 );
        bandPixelCount[meta.classId].assign( bands.size(), 0 );
      }

      std::vector<bool> bandHasNodata;
      std::vector<float> bandNodata;
      rsCollectBandNodata( ds, bands, ignore, bandHasNodata, bandNodata );

      // Group sample pixels by row so each unique row is read once per band (scanline)
      QHash<int, QVector<QPair<int, int>>> pixelsByRow;
      for ( auto it = idxByClass.constBegin(); it != idxByClass.constEnd(); ++it )
      {
        const int classId = it.key();
        const QVector<quint64> &px = it.value();
        for ( quint64 i : px )
        {
          const int row = static_cast<int>( i / static_cast<quint64>( W ) );
          const int col = static_cast<int>( i % static_cast<quint64>( W ) );
          if ( row < 0 || row >= dsH || col < 0 || col >= dsW )
            continue;
          pixelsByRow[row].push_back( qMakePair( classId, col ) );
        }
      }

      std::vector<float> rowBuf( static_cast<size_t>( dsW ) );
      for ( int bi = 0; bi < bands.size(); ++bi )
      {
        GDALRasterBandH band = ds->GetRasterBand( bands[bi] );
        if ( !band ) continue;

        for ( auto it = pixelsByRow.constBegin(); it != pixelsByRow.constEnd(); ++it )
        {
          const int row = it.key();
          const CPLErr err = GDALRasterIO( band, GF_Read, 0, row, dsW, 1, rowBuf.data(), dsW, 1, GDT_Float32, 0, 0 );
          if ( err != CE_None )
            continue;

          const bool hasNodata =
            bi < static_cast<int>( bandHasNodata.size() )
            && bandHasNodata[static_cast<size_t>( bi )];
          const float nodata =
            bi < static_cast<int>( bandNodata.size() )
              ? bandNodata[static_cast<size_t>( bi )]
              : 0.f;

          const auto &pxList = it.value();
          for ( const auto &pair : pxList )
          {
            const int classId = pair.first;
            const int col = pair.second;
            // Defense in depth (#1746): idxByClass is already gated on
            // classDefs, but QHash::operator[] would silently re-open the
            // out-of-bounds window if any future path leaks an orphan id in.
            if ( !bandSums.contains( classId ) )
              continue;
            const float val = rowBuf[static_cast<size_t>( col )];
            // Honor the same NoData / user-ignore rules as the classify
            // and JM paths; an ignored sample contributes to no statistic.
            if ( ignore.isIgnoreScalar( val, hasNodata, nodata ) )
              continue;
            bandSums[classId][bi] += val;
            bandSumSq[classId][bi] += static_cast<double>( val ) * val;
            ++bandPixelCount[classId][static_cast<size_t>( bi )];
          }
          // Cooperative cancellation between scanlines: a newer recompute
          // or window death stops the read instead of finishing stale work.
          if ( sicnu::app::RsScanPool::instance().isStale( scanGeneration, ownerKey ) )
          {
            GDALClose( ds );
            return;
          }
        }
      }
      GDALClose( ds );

      // Compute curves
      curves.reserve( classList.size() );
      for ( const auto &meta : classList )
      {
        const int classId = meta.classId;
        const std::vector<int> bandCounts = bandPixelCount.value( classId );
        int totalValid = 0;
        for ( int c : bandCounts )
          totalValid += c;
        // Every sample pixel was NoData in every band: drawing a flat zero
        // curve would claim a real spectrum, so drop the class instead.
        if ( totalValid == 0 ) continue;

        RsSpectralCurveWidget::Curve curve;
        curve.classId = classId;
        curve.color = meta.color;
        curve.name = meta.name;
        curve.bandMeans.resize( bands.size() );
        curve.bandStds.resize( bands.size() );

        for ( int bi = 0; bi < bands.size(); ++bi )
        {
          const int n = bi < static_cast<int>( bandCounts.size() )
                          ? bandCounts[static_cast<size_t>( bi )]
                          : 0;
          if ( n <= 0 )
          {
            // UI3-01-F12: this band has no valid sample. Zero was drawn as a
            // measured spectrum. NaN is "no measurement"; the curve widget
            // breaks the polyline there instead of plotting a fake zero.
            curve.bandMeans[bi] = std::numeric_limits<double>::quiet_NaN();
            curve.bandStds[bi] = std::numeric_limits<double>::quiet_NaN();
            continue;
          }
          MathUtils::AccumulatorStats accStats;
          accStats.count = n;
          accStats.sum = bandSums[classId][bi];
          accStats.sumSq = bandSumSq[classId][bi];
          accStats.min = 0;
          accStats.max = 0;
          MathUtils::Stats s = MathUtils::computeStatsFromAccumulators( accStats );
          curve.bandMeans[bi] = s.mean;
          curve.bandStds[bi] = s.stddev;
        }
        curves.push_back( curve );
      }

      // One marshalled hop onto the GUI thread; dropped when the window (or
      // its request) is already gone.
      QMetaObject::invokeMethod(
        qApp,
        [landing, requestEpoch, curves]() {
          const QPointer<QgsClassificationMainWindow> self =
            landing ? *landing : QPointer<QgsClassificationMainWindow>();
          if ( !self || self->m_spectralRecomputeEpoch != requestEpoch || !self->m_spectralCurve )
            return;
          self->m_spectralCurve->setClassCurves( curves );
        },
        Qt::QueuedConnection );
    } );

  if ( orphanRoiCount > 0 && statusBar() )
  {
    // Explicit state over silent divergence (#1746): skipped ROIs still live
    // in the sample layer; the user can create the missing class and re-add.
    statusBar()->showMessage(
      tr( "Spectral curves: skipped %1 ROI(s) whose class no longer exists" )
        .arg( orphanRoiCount ),
      6000 );
  }
}

void QgsClassificationMainWindow::recomputeJmMatrix()
{
  // Every call supersedes the previous extraction, including early exits.
  // The header is outside this cluster's ownership, so the epoch is carried
  // as QObject-local state rather than as a new member.
  const quint64 requestEpoch = property( "_jmRecomputeEpoch" ).toULongLong() + 1;
  setProperty( "_jmRecomputeEpoch", requestEpoch );

  if ( !m_jmMatrix || !m_rois )
    return;
  if ( m_sourceRasterPath.isEmpty() )
    return;
  if ( m_sourceWidth <= 0 || m_sourceHeight <= 0 )
    return;

  // Same band set as the spectral curve dock for consistency.
  // UI-11-F04 (#2310): refuse partially-invalid band input rather than
  // silently substituting default bands.
  if ( m_classifierBar && !m_classifierBar->ensureBandsValid() )
    return;
  QVector<int> bands = m_classifierBar ? m_classifierBar->selectedBands()
                                      : QVector<int>{};
  if ( bands.isEmpty() )
  {
    const int n = std::min( 6, m_sourceBandCount );
    for ( int i = 1; i <= n; ++i )
      bands.push_back( i );
  }
  if ( bands.isEmpty() )
    return;

  // Snapshot all worker inputs on the GUI thread. Raster scanline reads,
  // per-class capping and JM covariance computation are potentially large and
  // must not run inside the ROI-edit signal handler.
  QVector<RsTrainingGeometry> geometries;
  geometries.reserve( m_rois->rois().size() );
  for ( const RsRoi &roi : m_rois->rois() )
  {
    RsTrainingGeometry tg;
    tg.classId = roi.classId();
    tg.geometry = roi.geometry();
    tg.pixelIndices = roi.pixelIndices();
    geometries.push_back( tg );
  }

  QVector<RsJmMatrixWidget::ClassEntry> classes;
  const QHash<int, RsClassDef> classDefs = m_rois->classDefs();
  QList<int> defIds = classDefs.keys();
  std::sort( defIds.begin(), defIds.end() );
  for ( int id : defIds )
  {
    const RsClassDef d = classDefs.value( id );
    classes.push_back( { d.id(), d.name(), d.color() } );
  }

  RsTrainingDataExtraction::Options options;
  options.ignore = currentIgnoreOptions();
  options.maxSamplesPerClass = 5000; // same bound as buildTrainingData()
  options.maxCandidates = 250000;    // fail closed before a huge ROI set materializes

  const QString rasterPath = m_sourceRasterPath;
  // Use the JM matrix as the scan owner: the window itself already owns the
  // spectral-curve generation. Sharing that key would make whichever analysis
  // started last cancel the other even though both results are independent.
  const quint64 scanGeneration =
    sicnu::app::RsScanPool::instance().nextGeneration( m_jmMatrix );
  // Created on the GUI thread. The pool only copies this shared_ptr; the
  // QPointer is read inside the queued lambda (UI3-01-F11).
  const auto landing = std::make_shared<QPointer<QgsClassificationMainWindow>>( this );
  const void *ownerKey = static_cast<const void *>( m_jmMatrix );

  sicnu::app::RsScanPool::instance().pool().start(
    [landing, ownerKey, rasterPath, bands, geometries, options, classes, requestEpoch, scanGeneration]() {
      [[maybe_unused]] GuiPointerHold<QgsClassificationMainWindow> hold{ landing };
      if ( sicnu::app::RsScanPool::instance().isStale( scanGeneration, ownerKey ) )
        return;

      const RsTrainingDataResult res = RsTrainingDataExtraction::extract(
        rasterPath, bands, geometries, options,
        [scanGeneration, ownerKey]( double, const QString & ) {
          return !sicnu::app::RsScanPool::instance().isStale( scanGeneration, ownerKey );
        } );
      if ( !res.ok )
        return;

      const QHash<QPair<int, int>, double> jm = RsJmSeparability::computeAll(
        res.X, res.y );

      QMetaObject::invokeMethod(
        qApp,
        [landing, requestEpoch, classes, jm]() {
          const QPointer<QgsClassificationMainWindow> self =
            landing ? *landing : QPointer<QgsClassificationMainWindow>();
          if ( !self || !self->m_jmMatrix
               || self->property( "_jmRecomputeEpoch" ).toULongLong() != requestEpoch )
            return;
          self->m_jmMatrix->setData( classes, jm );
        },
        Qt::QueuedConnection );
    } );
}

void QgsClassificationMainWindow::exportRois()
{
  // Always prompt for path from the menu (last path is for dirty-close Save).
  const QString path = QFileDialog::getSaveFileName(
    this, tr( "Export ROIs" ), mSession.lastRoisPath(),
    tr( "ESRI Shapefile (*.shp)" ) );
  if ( path.isEmpty() )
    return;
  saveRoisToPath( path );
}

void QgsClassificationMainWindow::loadRois()
{
  if ( !m_rois )
  {
    m_rois = new RsRoiCollection( this );
  }

  const QString path = QFileDialog::getOpenFileName(
    this, tr( "Load ROIs" ), mSession.lastRoisPath(),
    tr( "ESRI Shapefile (*.shp)" ) );
  if ( path.isEmpty() )
    return;

  // The modal file dialog above runs a nested event loop, during which the
  // collection may have been destroyed; restore it before it is used below.
  if ( !m_rois )
  {
    m_rois = new RsRoiCollection( this );
  }

  // Safety-first: warn that existing samples will be replaced before staging.
  if ( m_rois && m_rois->size() > 0 )
  {
    const auto choice = QMessageBox::question(
      this, tr( "Load ROI" ),
      tr( "Loading new ROIs will replace the current %1 training samples. Continue?" ).arg( m_rois->size() ),
      QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
    if ( choice != QMessageBox::Yes )
      return;
  }

  QgsCoordinateReferenceSystem crs;
  if ( m_sourceLayer )
  {
    crs = m_sourceLayer->crs();
  }

  // Stage into a temporary collection so a failed load never wipes the UI.
  RsRoiCollection staging;
  const bool ok = RsRoiIO::load( path, staging, crs );
  if ( ok )
  {
    // The modal dialogs above pump the event loop; a slot may have dropped
    // the collection while this function was suspended (clang-analyzer).
    if ( !m_rois )
      return;
    mSuppressDirty = true;
    m_rois->clear();
    const auto defs = staging.classDefs();
    for ( auto it = defs.constBegin(); it != defs.constEnd(); ++it )
      m_rois->setClassDef( it.value() );
    bool capped = false;
    QVector<qint64> pixelCounts;
    pixelCounts.reserve( staging.size() );
    for ( int i = 0; i < staging.size(); ++i )
    {
      RsRoi roi = staging.at( i );
      qint64 pixelCount = static_cast<qint64>( roi.pixelIndices().size() );
      if ( m_sourceWidth > 0 && m_sourceHeight > 0 )
      {
        const BurnedRoiPixels burned = burnRoiPixels(
          roi.geometry(), m_sourceGt, m_sourceWidth, m_sourceHeight );
        roi.setPixelIndices( burned.indices );
        pixelCount = burned.pixelCount;
        capped = capped || burned.truncated;
      }
      pixelCounts.append( pixelCount );
      m_rois->appendRoi( roi );
    }
    m_roiCandidateCapped = capped;
    mSuppressDirty = false;
    syncSampleLayerFromRois( pixelCounts );
    applySampleLayerRenderer();
    mSession.setLastRoisPath( path );
    mSession.clearDirty();
    SICNU_LOG_INFO( SicnuLogTags::Classification,
                    QString( "ROIs loaded from %1" ).arg( path ) );
    if ( statusBar() )
      statusBar()->showMessage( tr( "Loaded %1 samples successfully" ).arg( m_rois->size() ), 5000 );
  }
  else
  {
    QMessageBox::critical(
      this, tr( "Error" ),
      tr( "Failed to load ROIs from %1" ).arg( path ) );
  }
}

// ---------------------------------------------------------------------------
// Phase 10A.1.3 — Load classifier model from disk.
// ---------------------------------------------------------------------------

void QgsClassificationMainWindow::loadClassifierModel()
{
  RsClassifierLoadDialog dlg( this );
  if ( dlg.exec() != QDialog::Accepted )
    return;

  std::unique_ptr<RsClassifierBackend> backend;
  switch ( dlg.selectedKind() )
  {
    case RsClassifierLoadDialog::BackendKind::NormalBayes:
      backend = std::make_unique<RsClassifierNormalBayes>();
      break;
    case RsClassifierLoadDialog::BackendKind::SvmRbf:
      backend = std::make_unique<RsClassifierSvm>();
      break;
  }

  if ( !backend || !backend->load( dlg.modelPath() ) )
  {
    QMessageBox::warning(
      this, tr( "Load failed" ),
      tr( "Cannot load the model: %1" ).arg( dlg.modelPath() ) );
    return;
  }
  m_loadedBackend = std::move( backend );
  m_loadedModelPath = dlg.modelPath();

  // ADR 0019 S2 — superset sidecar: <model-stem>.meta.json next to the
  // YAML/XML model (method + fitted scaler + class metadata). Replaces the
  // legacy .scale.json sidecar; there is no legacy read path.
  m_loadedScaler = RsFeatureScaler();
  const QString metaPath = RsClassificationPipeline::sidecarPathForModel( dlg.modelPath() );
  bool scaleMissing = false;
  {
    // EN-30-F05: the resolved read (main -> .last-good) decides, not a
    // QFile::exists probe on the main sidecar — a deleted main with a live
    // .last-good used to fall through to unscaled prediction.
    RsClassificationPipeline::SidecarData sidecarData;
    RsClassificationPipeline::SidecarReadStatus sidecarStatus =
      RsClassificationPipeline::SidecarReadStatus::Missing;
    const bool sidecarLoaded =
      RsClassificationPipeline::loadModelSidecarFull( dlg.modelPath(), sidecarData );
    sidecarStatus = sidecarLoaded ? RsClassificationPipeline::SidecarReadStatus::Loaded
                                  : sidecarData.readStatus;
    QString sidecarMethod = sidecarData.methodName;
    RsFeatureScaler sidecarScaler = sidecarData.scaler;
    QHash<int, QColor> sidecarColors = sidecarData.classColors;
    QVector<int> sidecarFeatures = sidecarData.bandIndices;
    RsAccuracyAssessment::Result sidecarAccuracy = sidecarData.accuracy;
    if ( sidecarStatus == RsClassificationPipeline::SidecarReadStatus::Corrupt )
    {
      // Corrupt sidecar is a hard error — refuse to predict silently
      // without scaling/band validation (regression of #292 hardening).
      m_loadedBackend.reset();
      m_loadedModelPath.clear();
      m_loadedScaler = RsFeatureScaler();
      SICNU_LOG_ERROR( SicnuLogTags::Classification,
                       QString( "meta.json present but failed to load: %1 — refusing loaded model" )
                         .arg( metaPath ) );
      QMessageBox::critical(
        this, tr( "Load failed" ),
        tr( "The model sidecar file is corrupt or incompatible: %1\nLoading refused; retry with a matching model and meta.json." ).arg( metaPath ) );
      if ( statusBar() )
        statusBar()->showMessage( tr( "Model loading failed: meta.json is corrupt" ), 6000 );
      return;
    }
    if ( sidecarStatus == RsClassificationPipeline::SidecarReadStatus::Loaded )
    {
      m_loadedScaler = sidecarScaler;
      if ( m_accuracyPanel && !sidecarAccuracy.classIds.isEmpty() )
      {
        QHash<int, QString> names;
        if ( m_rois )
        {
          const auto defs = m_rois->classDefs();
          for ( auto it = defs.constBegin(); it != defs.constEnd(); ++it )
            names[it.key()] = it.value().name();
        }
        m_accuracyPanel->setResult( sidecarAccuracy, names );
        if ( m_workflow )
          m_workflow->setHasAccuracyMetrics( true );
        if ( m_flowchartWidget )
          m_flowchartWidget->setAccuracyInfo( sidecarAccuracy.overallAccuracy, sidecarAccuracy.kappa );
      }
      SICNU_LOG_INFO( SicnuLogTags::Classification,
                      QString( "Loaded model sidecar: %1 (method=%2)" )
                        .arg( metaPath, sidecarMethod ) );
    }
    else
    {
      scaleMissing = true;
      SICNU_LOG_INFO( SicnuLogTags::Classification,
                      QString( "No meta.json sidecar at %1 — predicting without feature scaling" )
                        .arg( metaPath ) );
    }
  }

  SICNU_LOG_INFO( SicnuLogTags::Classification, QString( "Classifier model loaded: %1" ).arg( dlg.modelPath() ) );
  if ( statusBar() )
  {
    if ( scaleMissing )
      statusBar()->showMessage(
        tr( "Model loaded (no meta.json; features will not be scaled) — the next Apply skips training" ), 0 );
    else
      statusBar()->showMessage(
        tr( "Model loaded — the next Apply skips training and predicts directly" ), 0 );
  }
}

// ---------------------------------------------------------------------------
// Step 7 — export checklist + project persistence.
// ---------------------------------------------------------------------------

bool QgsClassificationMainWindow::copyPathWithDialog( const QString &srcPath,
                                                     const QString &title )
{
  if ( srcPath.isEmpty() || !QFileInfo::exists( srcPath ) )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Source file does not exist: %1" ).arg( srcPath ), 5000 );
    return false;
  }

  const QFileInfo fi( srcPath );
  const QString dest = QFileDialog::getSaveFileName(
    this, title, fi.fileName(),
    tr( "All files (*)" ) );
  if ( dest.isEmpty() )
    return false;
  return copyPathTo( srcPath, dest );
}

bool QgsClassificationMainWindow::copyPathTo( const QString &srcPath, const QString &dest )
{
  // #1792: dest == src used to remove the SOURCE file (QFile::remove before
  // copy). Canonicalise both sides (symlinks and .. resolved) and refuse.
  // R1 S2: canonicalFilePath() is empty for a not-yet-existing dest — a
  // dest through a symlinked DIRECTORY would slip the check and publish
  // over the source. Resolve the existing ancestor directory instead.
  const QFileInfo srcInfo( srcPath );
  const QFileInfo destInfo( dest );
  const QString canonicalSrc = srcInfo.canonicalFilePath();
  // Resolve dest WITHOUT requiring it to exist: existing-dest canonical, or
  // canonical parent dir + file name (an existing ancestor always exists —
  // the save dialog picked it). If even the parent does not canonicalise,
  // leave it empty and fall back to the exact-string compare below.
  QString destDirCanonical = destInfo.absoluteDir().canonicalPath();
  QString canonicalDest = destInfo.canonicalFilePath();
  if ( canonicalDest.isEmpty() && !destDirCanonical.isEmpty() )
    canonicalDest = destDirCanonical + QLatin1Char( '/' ) + destInfo.fileName();
  const QString srcExact = srcInfo.absoluteFilePath();
  const QString destExact = destInfo.absoluteFilePath();
  const bool sameFile = ( !canonicalDest.isEmpty() && canonicalDest == canonicalSrc )
                        || ( canonicalSrc.isEmpty() && srcExact == destExact );
  if ( sameFile )
  {
    QMessageBox::warning(
      this, tr( "Export" ),
      tr( "The destination is the source file:\n%1\nChoose a different name." ).arg( dest ) );
    return false;
  }

  // Staged copy + atomic publish (#1792, #1178 discipline): a failed copy
  // must leave any previous destination intact — never remove-then-copy.
  // The staged path lives in the SAME resolved directory as dest, so its
  // canonical form is derivable without creating it (R2: comparing the
  // canonical of a not-yet-existing file would always be empty — dead).
  const QString stagedName = QStringLiteral( "%1.tmp-%2-%3" )
                               .arg( destInfo.fileName() )
                               .arg( QCoreApplication::applicationPid() )
                               .arg( QDateTime::currentMSecsSinceEpoch() );
  const QString stagedDir = !destDirCanonical.isEmpty()
                              ? destDirCanonical
                              : destInfo.absolutePath();
  const QString staged = stagedDir + QLatin1Char( '/' ) + stagedName;
  // Pathological collision (src literally named like our staged file in the
  // same directory): the copy would land ON the source; refuse instead.
  if ( stagedDir == srcInfo.absoluteDir().canonicalPath()
       && stagedName == srcInfo.fileName() )
    return false;
  if ( !QFile::copy( srcPath, staged ) )
  {
    QFile::remove( staged );
    if ( statusBar() )
      statusBar()->showMessage( tr( "Copy failed: %1" ).arg( dest ), 5000 );
    return false;
  }
  try
  {
    sicnu::geo::atomic_fs::fsyncFile( staged.toStdString() );
    sicnu::geo::atomic_fs::publishStagedFile( staged.toStdString(), dest.toStdString() );
  }
  catch ( const sicnu::geo::GeoError &ex )
  {
    sicnu::geo::atomic_fs::discardStaged( staged.toStdString() );
    if ( statusBar() )
      statusBar()->showMessage(
        tr( "Could not publish export: %1" ).arg( QString::fromUtf8( ex.what() ) ), 5000 );
    return false;
  }
  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Exported: %1" ).arg( QFileInfo( dest ).fileName() ), 4000 );
  return true;
}

void QgsClassificationMainWindow::exportSelectedStep7()
{
  bool anySuccess = false;
  int attempted = 0;

  if ( m_exportClassifiedCb && m_exportClassifiedCb->isChecked() )
  {
    ++attempted;
    const QString src = m_lastClassifyPath;
    if ( copyPathWithDialog( src, tr( "Export Classified GeoTIFF" ) ) )
      anySuccess = true;
  }

  if ( m_exportPostRasterCb && m_exportPostRasterCb->isChecked() )
  {
    ++attempted;
    const QString src = m_lastPostRasterPath;
    if ( copyPathWithDialog( src, tr( "Export Post-Processing Raster" ) ) )
      anySuccess = true;
  }

  if ( m_exportPostVectorCb && m_exportPostVectorCb->isChecked() )
  {
    ++attempted;
    const QString src = m_lastPostVectorPath;
    if ( copyPathWithDialog( src, tr( "Export Post-Processing Vector" ) ) )
      anySuccess = true;
  }

  if ( m_exportRoiCb && m_exportRoiCb->isChecked() )
  {
    ++attempted;
    const QString path = QFileDialog::getSaveFileName(
      this, tr( "Export ROIs" ), mSession.lastRoisPath(),
      tr( "ESRI Shapefile (*.shp)" ) );
    if ( !path.isEmpty() && saveRoisToPath( path ) )
      anySuccess = true;
  }

  if ( m_exportAccuracyCsvCb && m_exportAccuracyCsvCb->isChecked() )
  {
    ++attempted;
    if ( m_accuracyPanel && m_accuracyPanel->hasResult()
         && m_accuracyPanel->exportCsv() )
      anySuccess = true;
    else if ( statusBar() )
      statusBar()->showMessage( tr( "No accuracy results to export" ), 4000 );
  }

  if ( m_exportProjectCb && m_exportProjectCb->isChecked() )
  {
    ++attempted;
    if ( saveClassificationProject() )
      anySuccess = true;
  }

  if ( attempted == 0 )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Tick at least one item to export" ), 4000 );
    return;
  }

  if ( anySuccess )
  {
    if ( m_workflow )
      m_workflow->setHasExportedOrLoadedToMain( true );
    if ( m_flowchartWidget )
      m_flowchartWidget->setExportInfo( tr( "Export finished" ) );
    refreshWorkflowUi();
    if ( statusBar() )
      statusBar()->showMessage( tr( "Export Selected Finished" ), 4000 );
  }
}

void QgsClassificationMainWindow::loadClassificationResultToMain()
{
  QString path = !m_lastPostRasterPath.isEmpty()
                   ? m_lastPostRasterPath
                   : m_lastClassifyPath;

  if ( path.isEmpty() || !QFileInfo::exists( path ) )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "No classification / post-processing raster paths available" ), 5000 );
    return;
  }

  // Wave E: never bypass Data Manager via QgisInterface::addRasterLayer.
  // Main shell connects requestLoadToMainMap → loadDataLayer (ActiveViewHost).
  const QString baseName = QFileInfo( path ).completeBaseName();
  emit requestLoadToMainMap( path );

  // requestLoadToMainMap is fire-and-forget: the shell has not yet accepted
  // (or rejected) the layer at this point. Do not certify the export/load
  // step on the request itself; a failed main-window load would otherwise be
  // indistinguishable from a completed one. Exporting a file can still complete
  // the step through exportSelectedStep7().
  refreshWorkflowUi();
  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Requested to load the result into the main view: %1 (completion unverified)" ).arg( baseName ), 5000 );
}

bool QgsClassificationMainWindow::saveClassificationProject( QString path )
{
  if ( path.isEmpty() )
  {
    path = QFileDialog::getSaveFileName(
      this, tr( "Save Classification Project" ), m_projectPath,
      tr( "Classification project (*.rscproj);;All files (*)" ) );
  }
  if ( path.isEmpty() )
    return false;
  if ( !path.endsWith( QLatin1String( ".rscproj" ), Qt::CaseInsensitive ) )
    path += QStringLiteral( ".rscproj" );

  RsClassificationProjectData data;
  data.version = 1;
  if ( m_workflow )
  {
    data.workflowStep = static_cast<int>( m_workflow->currentStep() );
    data.workflowMode =
      ( m_workflow->mode() == RsClassifyUiMode::Expert )
        ? QStringLiteral( "expert" )
        : QStringLiteral( "wizard" );
    data.evaluateReviewed = m_workflow->evaluateReviewed();
  }
  data.sourceRasterPath = m_sourceRasterPath;
  if ( !m_sourceRasterPath.isEmpty() && QFileInfo::exists( m_sourceRasterPath ) )
  {
    const QFileInfo fi( m_sourceRasterPath );
    data.sourceRasterSizeBytes = fi.size();
    data.sourceRasterMtime = fi.lastModified().toMSecsSinceEpoch();
  }
  data.roisPath = mSession.lastRoisPath();
  data.classifiedRasterPath = m_lastClassifyPath;
  data.postProcessRasterPath = m_lastPostRasterPath;
  data.postProcessVectorPath = m_lastPostVectorPath;
  data.accuracySource = m_accuracySource;
  if ( m_accuracyPanel && m_accuracyPanel->hasResult() )
  {
    data.overallAccuracy = m_accuracyPanel->result().overallAccuracy;
    data.kappa = m_accuracyPanel->result().kappa;
  }

  if ( !RsClassificationProject::save( path, data ) )
  {
    if ( statusBar() )
      statusBar()->showMessage( tr( "Saving project failed: %1" ).arg( path ), 5000 );
    return false;
  }

  m_projectPath = path;

  // Re-write class metadata sidecars so post-create rename/recolor edits
  // travel with the saved project's result rasters.
  writeClassMetadataSidecar( m_lastClassifyPath );
  writeClassMetadataSidecar( m_lastPostRasterPath );

  SICNU_LOG_INFO( SicnuLogTags::Classification,
                  QString( "Classification project saved: %1" ).arg( path ) );
  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Project saved: %1" ).arg( QFileInfo( path ).fileName() ), 5000 );
  return true;
}

bool QgsClassificationMainWindow::loadProjectFromFile( QString path )
{
  if ( path.isEmpty() )
  {
    path = QFileDialog::getOpenFileName(
      this, tr( "Load Classification Project" ), m_projectPath,
      tr( "Classification project (*.rscproj);;All files (*)" ) );
  }
  if ( path.isEmpty() )
    return false;

  RsClassificationProjectData data;
  if ( !RsClassificationProject::load( path, data ) )
  {
    QMessageBox::critical( this, tr( "Error" ),
                           tr( "Cannot load project: %1" ).arg( path ) );
    return false;
  }

  m_projectPath = path;


  // Validate source raster presence and integrity
  if ( !data.sourceRasterPath.isEmpty() )
  {
    if ( !QFileInfo::exists( data.sourceRasterPath ) )
    {
      SICNU_LOG_WARN( SicnuLogTags::Classification,
                      QString( "Source raster '%1' recorded in project does not exist." ).arg( data.sourceRasterPath ) );
    }
    else if ( data.sourceRasterMtime > 0 )
    {
      const QFileInfo fi( data.sourceRasterPath );
      if ( fi.lastModified().toMSecsSinceEpoch() != data.sourceRasterMtime || ( data.sourceRasterSizeBytes > 0 && fi.size() != data.sourceRasterSizeBytes ) )
      {
        SICNU_LOG_WARN( SicnuLogTags::Classification,
                        QString( "Source raster '%1' was modified or replaced since project was saved; ROI training samples will be re-derived from the current raster." ).arg( data.sourceRasterPath ) );
      }
    }
  }

  // Optionally restore source raster and ROIs when paths are present. The
  // project document itself may be valid while one referenced artifact is not;
  // keep that partial-restore state explicit instead of reporting a clean load.
  bool restoreFailed = false;
  if ( !data.sourceRasterPath.isEmpty()
       && QFileInfo::exists( data.sourceRasterPath )
       && data.sourceRasterPath != m_sourceRasterPath )
  {
    if ( !openSourceRaster( data.sourceRasterPath ) )
      restoreFailed = true;
  }
  else if ( !data.sourceRasterPath.isEmpty() && !QFileInfo::exists( data.sourceRasterPath ) )
  {
    restoreFailed = true;
  }
  if ( !data.roisPath.isEmpty() && QFileInfo::exists( data.roisPath ) && m_rois )
  {
    QgsCoordinateReferenceSystem crs;
    if ( m_sourceLayer )
      crs = m_sourceLayer->crs();
    RsRoiCollection staging;
    if ( RsRoiIO::load( data.roisPath, staging, crs ) )
    {
      mSuppressDirty = true;
      m_rois->clear();
      const auto defs = staging.classDefs();
      for ( auto it = defs.constBegin(); it != defs.constEnd(); ++it )
        m_rois->setClassDef( it.value() );
      bool capped = false;
      QVector<qint64> pixelCounts;
      pixelCounts.reserve( staging.size() );
      for ( int i = 0; i < staging.size(); ++i )
      {
        RsRoi roi = staging.at( i );
        qint64 pixelCount = static_cast<qint64>( roi.pixelIndices().size() );
        if ( m_sourceWidth > 0 && m_sourceHeight > 0 )
        {
          const BurnedRoiPixels burned = burnRoiPixels(
            roi.geometry(), m_sourceGt, m_sourceWidth, m_sourceHeight );
          roi.setPixelIndices( burned.indices );
          pixelCount = burned.pixelCount;
          capped = capped || burned.truncated;
        }
        pixelCounts.append( pixelCount );
        m_rois->appendRoi( roi );
      }
      m_roiCandidateCapped = capped;
      mSuppressDirty = false;
      syncSampleLayerFromRois( pixelCounts );
      applySampleLayerRenderer();
      mSession.setLastRoisPath( data.roisPath );
      mSession.clearDirty();
    }
    else
    {
      restoreFailed = true;
    }
  }
  else if ( !data.roisPath.isEmpty() && !QFileInfo::exists( data.roisPath ) )
  {
    restoreFailed = true;
  }

  // Fallback: if the ROI restore yielded no class definitions, repopulate
  // them from the result raster's <name>.class.json sidecar (if present),
  // preferring the post-process result over the base classification.
  if ( m_rois && m_rois->classDefs().isEmpty() )
  {
    const QString sidecarRaster = !m_lastPostRasterPath.isEmpty()
                                    ? m_lastPostRasterPath
                                    : m_lastClassifyPath;
    if ( !sidecarRaster.isEmpty() )
    {
      QHash<int, RsClassDef> loaded;
      QString err;
      if ( RsPostProcess::loadClassMetaData( sidecarRaster, loaded, &err ) && !loaded.isEmpty() )
      {
        mSuppressDirty = true;
        for ( auto it = loaded.constBegin(); it != loaded.constEnd(); ++it )
          m_rois->setClassDef( it.value() );
        mSuppressDirty = false;
        applySampleLayerRenderer();
        applyPreviewLayerRenderer();
      }
    }
  }

  // UI-11-F03 (#2310): restoring result paths BEFORE the source-raster open
  // was pointless — openSourceRaster clears them as stale state from the
  // previous image. Restore them now that the open/ROI sequence has settled,
  // so the workflow flags set below are backed by real paths.
  if ( !data.classifiedRasterPath.isEmpty() )
    m_lastClassifyPath = data.classifiedRasterPath;
  if ( !data.postProcessRasterPath.isEmpty() )
    m_lastPostRasterPath = data.postProcessRasterPath;
  if ( !data.postProcessVectorPath.isEmpty() )
    m_lastPostVectorPath = data.postProcessVectorPath;
  m_accuracySource = data.accuracySource;

  if ( m_workflow )
  {
    m_workflow->setEvaluateReviewed( data.evaluateReviewed );
    if ( !data.classifiedRasterPath.isEmpty()
         && QFileInfo::exists( data.classifiedRasterPath ) )
    {
      m_workflow->setHasFullClassifyResult( true );
      if ( m_workflowBridge )
        m_workflowBridge->setClassifiedOutputArtifact(
          data.classifiedRasterPath.toStdString() );
    }
    if ( !data.postProcessRasterPath.isEmpty()
         && QFileInfo::exists( data.postProcessRasterPath ) )
      m_workflow->setHasPostProcessResult( true );

    const RsClassifyUiMode mode =
      ( data.workflowMode == QLatin1String( "expert" ) )
        ? RsClassifyUiMode::Expert
        : RsClassifyUiMode::Wizard;
    m_workflow->setMode( mode );

    int step = data.workflowStep;
    if ( step < 0 )
      step = 0;
    if ( step >= static_cast<int>( RsClassifyStep::Count ) )
      step = static_cast<int>( RsClassifyStep::Count ) - 1;
    m_workflow->setCurrentStep( static_cast<RsClassifyStep>( step ) );

    if ( data.overallAccuracy >= 0.0 && m_accuracyPanel )
    {
      RsAccuracyAssessment::Result res;
      res.overallAccuracy = data.overallAccuracy;
      res.kappa = data.kappa;
      if ( m_rois )
      {
        const auto defs = m_rois->classDefs();
        for ( auto it = defs.constBegin(); it != defs.constEnd(); ++it )
          res.classIds.append( it.key() );
        std::sort( res.classIds.begin(), res.classIds.end() );
        QHash<int, QString> names;
        for ( auto it = defs.constBegin(); it != defs.constEnd(); ++it )
          names[it.key()] = it.value().name();
        m_accuracyPanel->setResult( res, names );
      }
      else
      {
        m_accuracyPanel->setResult( res, {} );
      }
      // The .rscproj format persists OA / Kappa only — no confusion matrix
      // and no per-class metrics. The panel renders those parts as "not
      // saved", so do not certify the accuracy step complete: doing so used
      // to let the workflow carry a full-looking result whose matrix and
      // P/U/F1 were fabricated zeros (and exportable as such).
      m_workflow->setHasAccuracyMetrics(
        !res.confusion.empty() || !res.producerAcc.isEmpty() );
    }
  }
  if ( m_workflowBridge && !m_sourceRasterPath.isEmpty() )
    m_workflowBridge->setSourceRasterArtifact( m_sourceRasterPath.toStdString() );

  syncWorkflowFromRois();
  refreshWorkflowUi();

  SICNU_LOG_INFO( SicnuLogTags::Classification,
                  QString( "Classification project loaded: %1 (step=%2 mode=%3)" )
                    .arg( path )
                    .arg( data.workflowStep )
                    .arg( data.workflowMode ) );
  if ( restoreFailed )
  {
    const QString message = tr( "Project %1 was only partially restored: the source raster or ROI file could not be opened. Check the missing paths and reload the project." )
                              .arg( QFileInfo( path ).fileName() );
    SICNU_LOG_WARN( SicnuLogTags::Classification, message );
    QMessageBox::warning( this, tr( "Project partially restored" ), message );
    if ( statusBar() )
      statusBar()->showMessage( message, 8000 );
    return false;
  }
  if ( statusBar() )
    statusBar()->showMessage(
      tr( "Project loaded: %1" ).arg( QFileInfo( path ).fileName() ), 5000 );
  return true;
}
