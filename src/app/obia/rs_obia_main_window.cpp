// rs_obia_main_window.cpp — OBIA window: thin operator client (#663).
//
// Every processing flow dispatches a real operator id through the Task
// Center seam (rs:obia_segment / rs:obia_features / rs:obia_label /
// rs:obia_classify / rs:obia_hierarchy / gdal:polygonize). In-memory state
// is presentation cache rehydrated from operator file outputs. The old
// the legacy GUI executor lambdas (direct RsOtbSegmenter /
// RsSimpleSegmenter / RsSegmentFeatures / RsObjectClassify / RsClassRaster
// calls under pseudo algorithm ids) are gone — see ADR 0126.
#include "rs_obia_main_window.h"
#include "dialogs/dialog_help_catalog.h"
#include "sicnu_logging.h"

#include "rs_hierarchy_class_consolidator.h"
#include "classification/rs_accuracy_dialog.h"
#include "shell/rs_session_map_workspace.h"

#include "jobs/job_types.h"
#include "operators/framework/rs_operator_registry.h"
#include "processing/framework/task_center.h"
#include "data/tool_path_manager.h"

#include <qgsapplication.h>
#include <qgslayertree.h>
#include <qgstaskmanager.h>
#include <qgslayertreemodel.h>
#include <qgslayertreeview.h>
#include <qgsmapcanvas.h>
#include <qgsrasterlayer.h>
#include <qgsproject.h>
#include <qgsdockwidget.h>

#include <QAbstractTableModel>
#include <QAction>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QGuiApplication>
#include <QFileDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QSpinBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QProgressDialog>
#include <QtConcurrent>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <memory>
#include <map>
#include <vector>
#include <gdal.h>

namespace
{

/// Operator schema default lookup — the single source of truth for widget
/// initial values (GUI defaults = operator defaults, #663).
int schemaIntDefault( const char *operatorId, const char *param, int fallback )
{
    auto op = sicnu::operators::RSOperatorRegistry::instance().create( operatorId );
    if ( !op )
        return fallback;
    const Json::Value schema = op->schema();
    const Json::Value &value = schema["properties"][param]["default"];
    return value.isInt() ? value.asInt() : fallback;
}

double schemaDoubleDefault( const char *operatorId, const char *param, double fallback )
{
    auto op = sicnu::operators::RSOperatorRegistry::instance().create( operatorId );
    if ( !op )
        return fallback;
    const Json::Value schema = op->schema();
    const Json::Value &value = schema["properties"][param]["default"];
    return value.isNumeric() ? value.asDouble() : fallback;
}

/// Segment list for the OBIA dock. Stores the sorted id list only; cell text
/// is formatted in data() so a large segmentation does not allocate three
/// QTableWidgetItems per object. No proxy: the dock never enabled column sort,
/// it only displays ids in ascending order.
class RsSegmentTableModel : public QAbstractTableModel
{
  public:
    explicit RsSegmentTableModel( QObject *parent = nullptr )
        : QAbstractTableModel( parent )
    {
    }

    int rowCount( const QModelIndex &parent = QModelIndex() ) const override
    {
        return parent.isValid() ? 0 : static_cast<int>( mIds.size() );
    }

    int columnCount( const QModelIndex &parent = QModelIndex() ) const override
    {
        return parent.isValid() ? 0 : 3;
    }

    QVariant headerData( int section, Qt::Orientation orientation, int role ) const override
    {
        if ( orientation != Qt::Horizontal || role != Qt::DisplayRole )
            return {};
        switch ( section )
        {
            case 0: return RsObiaMainWindow::tr( "ID" );
            case 1: return RsObiaMainWindow::tr( "Pixels" );
            case 2: return RsObiaMainWindow::tr( "Class" );
            default: return {};
        }
    }

    QVariant data( const QModelIndex &index, int role = Qt::DisplayRole ) const override
    {
        if ( role != Qt::DisplayRole || !index.isValid() )
            return {};
        if ( index.row() < 0 || index.row() >= mIds.size() )
            return {};
        const quint32 segId = mIds.at( index.row() );
        switch ( index.column() )
        {
            case 0: return QString::number( segId );
            case 1:
                return mSegMap ? QString::number( mSegMap->pixelCount( segId ) ) : QVariant();
            case 2: return classText( segId );
            default: return {};
        }
    }

    Qt::ItemFlags flags( const QModelIndex &index ) const override
    {
        if ( !index.isValid() || index.row() < 0 || index.row() >= mIds.size()
             || index.column() < 0 || index.column() >= 3 )
            return Qt::NoItemFlags;
        return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
    }

    void resetSegments( QVector<quint32> sortedIds, const RsSegmentMap *segMap,
                        const QMap<quint32, int> *labels, bool labelsApply )
    {
        beginResetModel();
        mIds = std::move( sortedIds );
        mSegMap = segMap;
        mLabels = labels;
        mLabelsApply = labelsApply;
        endResetModel();
    }

    /// One class cell. False when the id is absent or labels no longer apply
    /// the same way — the caller rebuilds instead of notifying every row.
    bool refreshClass( quint32 segId, bool labelsApply )
    {
        if ( labelsApply != mLabelsApply || !mLabels )
            return false;
        const auto it = std::lower_bound( mIds.cbegin(), mIds.cend(), segId );
        if ( it == mIds.cend() || *it != segId )
            return false;
        const int row = static_cast<int>( std::distance( mIds.cbegin(), it ) );
        const QModelIndex cell = index( row, 2 );
        emit dataChanged( cell, cell, { Qt::DisplayRole } );
        return true;
    }

    quint32 segmentIdAt( int row ) const
    {
        if ( row < 0 || row >= mIds.size() )
            return 0;
        return mIds.at( row );
    }

  private:
    QString classText( quint32 segId ) const
    {
        if ( !mLabelsApply || !mLabels )
            return RsObiaMainWindow::tr( "-" );
        const int classId = mLabels->value( segId, 0 );
        return classId > 0 ? QString::number( classId ) : RsObiaMainWindow::tr( "-" );
    }

    QVector<quint32> mIds;
    const RsSegmentMap *mSegMap = nullptr;
    const QMap<quint32, int> *mLabels = nullptr;
    bool mLabelsApply = false;
};

RsSegmentTableModel *segmentModelOf( QTableView *view )
{
    return view ? static_cast<RsSegmentTableModel *>( view->model() ) : nullptr;
}

} // namespace

// ---------------------------------------------------------------------------
// Default class definitions (same as Phase 10A)
// ---------------------------------------------------------------------------
static QVector<RsObiaMainWindow::ClassDef> defaultClassDefs()
{
    return {
        { 1, QObject::tr( "Forest" ), QColor( 34, 139, 34 ) },
        { 2, QObject::tr( "Grassland" ), QColor( 144, 238, 144 ) },
        { 3, QObject::tr( "Water" ), QColor( 30, 144, 255 ) },
        { 4, QObject::tr( "Built-up" ), QColor( 255, 99, 71 ) },
        { 5, QObject::tr( "Cropland" ), QColor( 255, 215, 0 ) },
        { 6, QObject::tr( "Bare Soil" ), QColor( 210, 180, 140 ) },
    };
}

// ---------------------------------------------------------------------------
// Construction / Destruction
// ---------------------------------------------------------------------------

RsObiaMainWindow::RsObiaMainWindow( QWidget *parent )
    : QMainWindow( parent )
    , mClassDefs( defaultClassDefs() )
{
    setWindowTitle( tr( "OBIA — Object-Based Classification" ) );
  setWhatsThis( SicnuDialogHelp::htmlForTool( QStringLiteral( "obia" ), windowTitle() ) );
  setToolTip( SicnuDialogHelp::shortForTool( QStringLiteral( "obia" ), windowTitle() ) );
    resize( 1200, 800 );

    setupUi();
    setupToolbar();
    setupDocks();
    setupMapCanvas();
    updateStatusLabel();

    connect( &sicnu::TaskCenter::instance(), &sicnu::TaskCenter::taskUpdated,
             this, &RsObiaMainWindow::onObiaTaskUpdated );
}

void RsObiaMainWindow::pushWaitCursor()
{
    QGuiApplication::setOverrideCursor( Qt::WaitCursor );
    ++m_overrideCursorDepth;
}

void RsObiaMainWindow::popWaitCursor()
{
    if ( m_overrideCursorDepth <= 0 )
        return;
    QGuiApplication::restoreOverrideCursor();
    --m_overrideCursorDepth;
}

void RsObiaMainWindow::popAllWaitCursors()
{
    while ( m_overrideCursorDepth > 0 )
        popWaitCursor();
}

RsObiaMainWindow::~RsObiaMainWindow()
{
  // #650: the app-global WaitCursor override installed by the task launchers
  // was only restored from finishPendingUi() (via the taskUpdated signal).
  // Closing this non-modal window mid-run dropped that connection and left
  // the WaitCursor overridden for the whole application session while the
  // task silently ran to completion. cancelActiveTask() cancels the task and
  // restores the cursor before member teardown destroys the progress dialog.
  // Rehydration clears m_pendingTaskId before the pool read finishes, so
  // cancel returns without finishPendingUi() and any WaitCursor it pushed
  // is still on the stack. Pop every cursor this window pushed.
  cancelActiveTask();
  popAllWaitCursors();

  // WP-D settle-before-detach (#1389): wind down the canvas render and any
  // registered external job while the session layers are still alive, so
  // store-layer destruction below never races a render thread — independent
  // of Qt child destruction order.
  if ( mCanvas )
    mCanvas->stopRenderingAndSettle();
}

// ---------------------------------------------------------------------------
// UI setup
// ---------------------------------------------------------------------------

void RsObiaMainWindow::setupUi()
{
    // Central widget: map canvas in a frame
    mCanvas = new QgsMapCanvas( this );
    SicnuDialogHelp::tip( mCanvas, tr( "Map canvas: shows the image, segmentation boundaries and classification results. Use the 'Select Objects' tool to inspect/label objects." ) );
    setCentralWidget( mCanvas );
}

void RsObiaMainWindow::setupToolbar()
{
    mToolbar = addToolBar( tr( "OBIA" ) );
    mToolbar->setObjectName( "obiaToolbar" );

    auto *loadAct = mToolbar->addAction( tr( "Load Raster" ), this, &RsObiaMainWindow::loadRaster );
    SicnuDialogHelp::tip( loadAct, tr( "Load the raster image to be segmented / classified." ) );

    mToolbar->addSeparator();

    // Segmentation params — initial values come from the rs:obia_segment
    // schema (single source of truth with the operator contract, #663).
    mToolbar->addWidget( new QLabel( tr( " Segments:" ) ) );
    auto *kernelSpin = new QSpinBox;
    kernelSpin->setRange( 3, 21 );
    kernelSpin->setSingleStep( 2 ); // smoothKernel must be odd (simple engine)
    kernelSpin->setValue( schemaIntDefault( "rs:obia_segment", "smoothKernel", 5 ) );
    SicnuDialogHelp::tip( kernelSpin, tr(
      "Smoothing kernel size (rs:obia_segment.smoothKernel, odd; also used as the OTB spatialRadius). Larger values give coarser boundaries and fewer small patches.")  );
    kernelSpin->setObjectName( "kernelSpin" );
    mToolbar->addWidget( kernelSpin );

    auto *binsSpin = new QSpinBox;
    binsSpin->setRange( 2, 128 );
    binsSpin->setValue( schemaIntDefault( "rs:obia_segment", "quantizeBins", 32 ) );
    SicnuDialogHelp::tip( binsSpin, tr(
      "Quantization levels (rs:obia_segment.quantizeBins, built-in segmentation fallback). More levels mean more detail and finer objects.")  );
    binsSpin->setObjectName( "binsSpin" );
    mToolbar->addWidget( binsSpin );

    auto *rangeSpin = new QDoubleSpinBox;
    rangeSpin->setRange( 0.1, 1000.0 );
    rangeSpin->setDecimals( 1 );
    rangeSpin->setSingleStep( 0.5 );
    rangeSpin->setValue( schemaDoubleDefault( "rs:obia_segment", "rangeRadius", 15.0 ) );
    SicnuDialogHelp::tip( rangeSpin, tr(
      "MeanShift range radius (rs:obia_segment.rangeRadius, spectral distance).")  );
    rangeSpin->setObjectName( "rangeSpin" );
    mToolbar->addWidget( rangeSpin );

    auto *minRegionSpin = new QSpinBox;
    minRegionSpin->setRange( 10, 10000 );
    minRegionSpin->setValue( schemaIntDefault( "rs:obia_segment", "minRegionSize", 50 ) );
    SicnuDialogHelp::tip( minRegionSpin, tr(
      "Minimum object pixel count (rs:obia_segment.minRegionSize). Regions below it are merged, suppressing small patches.")  );
    minRegionSpin->setObjectName( "minRegionSpin" );
    mToolbar->addWidget( minRegionSpin );

    auto *segAct = mToolbar->addAction( tr( "Segment" ), this, &RsObiaMainWindow::runSegmentation );
    SicnuDialogHelp::tip( segAct, tr( "Runs single-level image segmentation (rs:obia_segment; prefers OTB MeanShift, falls back to the built-in segmentation)." ) );

    auto *hierAct = mToolbar->addAction( tr( "Hierarchy" ), this, &RsObiaMainWindow::runHierarchicalSegmentation );
    SicnuDialogHelp::tip( hierAct, tr(
      "Two-level hierarchical segmentation: fine MeanShift + coarse Watershed + parent links (rs:obia_hierarchy; needs OTB).")  );

    mToolbar->addWidget( new QLabel( tr( " View L:" ) ) );
    auto *levelSpin = new QSpinBox;
    levelSpin->setRange( 0, 1 );
    levelSpin->setValue( 0 );
    levelSpin->setObjectName( "levelSpin" );
    SicnuDialogHelp::tip( levelSpin, tr( "Active display level (0 = finest). Object ids are numbered per level." ) );
    mToolbar->addWidget( levelSpin );
    connect( levelSpin, QOverload<int>::of( &QSpinBox::valueChanged ),
             this, &RsObiaMainWindow::onActiveLevelChanged );

    mToolbar->addSeparator();

    // Classifier selection
    mToolbar->addWidget( new QLabel( tr( " Classifier:" ) ) );
    auto *classifierCombo = new QComboBox;
    classifierCombo->addItems( { "NormalBayes", "SVM", "RandomForest", "KMeans", "MLP" } );
    SicnuDialogHelp::tip( classifierCombo, tr(
      "Object-level classifier (rs:obia_classify.method): Normal Bayes / SVM / Random Forest / K-means / MLP.")  );
    classifierCombo->setObjectName( "classifierCombo" );
    mToolbar->addWidget( classifierCombo );

    mToolbar->addWidget( new QLabel( tr( " Cls L:" ) ) );
    auto *classifyLevelSpin = new QSpinBox;
    classifyLevelSpin->setRange( 0, 1 );
    classifyLevelSpin->setValue( 0 );
    classifyLevelSpin->setObjectName( "classifyLevelSpin" );
    SicnuDialogHelp::tip( classifyLevelSpin, tr(
      "Classification level, 0 (finest) by default. Training labels bind to objects of this level.")  );
    mToolbar->addWidget( classifyLevelSpin );
    connect( classifyLevelSpin, QOverload<int>::of( &QSpinBox::valueChanged ),
             this, &RsObiaMainWindow::onClassifyLevelChanged );

    auto *clsAct = mToolbar->addAction( tr( "Classify" ), this, &RsObiaMainWindow::runClassification );
    SicnuDialogHelp::tip( clsAct, tr( "Classifies objects at the selected level (rs:obia_classify / rs:obia_hierarchy)." ) );

    auto *cfgAct = mToolbar->addAction( tr( "Params" ), this, &RsObiaMainWindow::showClassifierConfigDialog );
    SicnuDialogHelp::tip( cfgAct, tr( "Configure hyperparameters of the selected classifier (rfNumTrees / mlpHiddenLayerSize of rs:obia_classify, etc.)." ) );

    auto *roiAct = mToolbar->addAction( tr( "Import ROI" ), this, &RsObiaMainWindow::importRoiLabels );
    SicnuDialogHelp::tip( roiAct, tr(
      "Labels objects from training polygons by majority vote (rs:obia_label); click labels written later override and are reported.")  );

    auto *consAct = mToolbar->addAction( tr( "Consolidate" ), this, &RsObiaMainWindow::runHierarchyConsolidation );
    SicnuDialogHelp::tip( consAct, tr( "Resolves classification conflicts across scale levels (bottom-up majority vote / top-down integration)." ) );

    mToolbar->addSeparator();
    auto *accAct = mToolbar->addAction( tr( "Accuracy Assessment" ), this, &RsObiaMainWindow::showAccuracyAssessment );
    SicnuDialogHelp::tip( accAct, tr( "View the training-sample accuracy of the last object classification (confusion matrix / OA / Kappa)." ) );

    auto *toMainAct = mToolbar->addAction( tr( "Load to Main View" ), this, &RsObiaMainWindow::loadResultToMainMap );
    SicnuDialogHelp::tip( toMainAct, tr( "Loads the classification result raster into the main window map." ) );

    mToolbar->addSeparator();
    auto *expAct = mToolbar->addAction( tr( "Export" ), this, &RsObiaMainWindow::exportResult );
    SicnuDialogHelp::tip( expAct, tr( "Exports the classification raster (with optional gdal:polygonize vectorization)." ) );
}

void RsObiaMainWindow::setupDocks()
{
    // Left dock: class assignment
    mClassDock = new QDockWidget( tr( "Classes" ), this );
    mClassDock->setObjectName( "obiaClassDock" );
    SicnuDialogHelp::tip( mClassDock, tr( "Class table: ID, name and display color; used for the object classification legend and labeling." ) );
    mClassTable = new QTableWidget;
    mClassTable->setColumnCount( 3 );
    mClassTable->setHorizontalHeaderLabels( { tr( "ID" ), tr( "Name" ), tr( "Color" ) } );
    SicnuDialogHelp::tip( mClassTable, tr( "Class definitions. IDs correspond to classification raster pixel values. Right-click to edit name/color or insert/delete classes." ) );
    mClassTable->horizontalHeader()->setStretchLastSection( true );
    mClassTable->setSelectionBehavior( QAbstractItemView::SelectRows );
    mClassTable->setSelectionMode( QAbstractItemView::SingleSelection );
    mClassTable->setContextMenuPolicy( Qt::CustomContextMenu );
    mClassTable->setMinimumWidth( 180 );

    // Populate class table
    mClassTable->setRowCount( mClassDefs.size() );
    for ( int i = 0; i < mClassDefs.size(); ++i )
    {
        auto *idItem = new QTableWidgetItem( QString::number( mClassDefs[i].id ) );
        idItem->setFlags( idItem->flags() & ~Qt::ItemIsEditable ); // ID maps to pixel value; keep read-only
        mClassTable->setItem( i, 0, idItem );
        // Name/color write back through the context menu (edit name -> mClassDefs);
        // inline editing here would silently drop the edit.
        auto *nameItem = new QTableWidgetItem( mClassDefs[i].name );
        nameItem->setFlags( nameItem->flags() & ~Qt::ItemIsEditable );
        mClassTable->setItem( i, 1, nameItem );
        auto *colorItem = new QTableWidgetItem;
        colorItem->setFlags( colorItem->flags() & ~Qt::ItemIsEditable ); // edited via context menu color picker
        colorItem->setBackground( mClassDefs[i].color );
        mClassTable->setItem( i, 2, colorItem );
    }
    connect( mClassTable, &QTableWidget::cellClicked, this, [this]( int row, int ) {
        if ( row >= 0 && row < mClassDefs.size() )
            mCurrentClassId = mClassDefs[row].id;
    });
    connect( mClassTable, &QTableWidget::customContextMenuRequested,
             this, &RsObiaMainWindow::onClassTableContextMenu );

    // Assign button
    auto *assignBtn = new QPushButton( tr( "Assign to Selected Segment" ) );
    SicnuDialogHelp::tip( assignBtn, tr( "Assigns the current class (selected row) to the objects selected on the canvas." ) );
    connect( assignBtn, &QPushButton::clicked, this, &RsObiaMainWindow::onAssignClass );

    auto *classWidget = new QWidget;
    auto *classLayout = new QVBoxLayout( classWidget );
    classLayout->addWidget( mClassTable );
    classLayout->addWidget( assignBtn );
    classLayout->setContentsMargins( 0, 0, 0, 0 );
    mClassDock->setWidget( classWidget );
    addDockWidget( Qt::LeftDockWidgetArea, mClassDock );

    // Bottom dock: segment info
    mInfoDock = new RsSegmentInfoDock( this );
    SicnuDialogHelp::tip( mInfoDock, tr( "Object info: shape, spectral and hierarchy statistics of the selected object (read-only)." ) );
    mInfoDock->setWhatsThis( SicnuDialogHelp::htmlForTool(
        QStringLiteral( "obia_segment_info" ), mInfoDock->windowTitle() ) );
    addDockWidget( Qt::BottomDockWidgetArea, mInfoDock );

    // Right dock: segment list
    mSegmentDock = new QDockWidget( tr( "Segments" ), this );
    mSegmentDock->setObjectName( "obiaSegmentDock" );
    SicnuDialogHelp::tip( mSegmentDock, tr( "Object list: all segmented objects at the current level. Right-click to assign a class, view info or copy the ID." ) );
    // Model, not one QTableWidgetItem per cell: that allocation froze the
    // dock when a segmentation produced tens of thousands of objects.
    mSegmentTable = new QTableView;
    mSegmentTable->setModel( new RsSegmentTableModel( mSegmentTable ) );
    mSegmentTable->horizontalHeader()->setStretchLastSection( true );
    mSegmentTable->setSelectionBehavior( QAbstractItemView::SelectRows );
    mSegmentTable->setSelectionMode( QAbstractItemView::SingleSelection );
    mSegmentTable->setContextMenuPolicy( Qt::CustomContextMenu );
    mSegmentTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
    mSegmentTable->setWordWrap( false );
    SicnuDialogHelp::tip( mSegmentTable, tr( "Object list (ID / pixel count / class). Right-click to assign the current class, view info or copy the ID." ) );
    mSegmentDock->setWidget( mSegmentTable );
    addDockWidget( Qt::RightDockWidgetArea, mSegmentDock );
    connect( mSegmentTable, &QTableView::customContextMenuRequested,
             this, &RsObiaMainWindow::onSegmentTableContextMenu );

    // Active learning uncertainty dock
    mUncertaintyDock = new QDockWidget( tr( "Uncertainty Candidates (Active Learning)" ), this );
    mUncertaintyDock->setObjectName( "obiaUncertaintyDock" );
    mUncertaintyTable = new QTableWidget;
    mUncertaintyTable->setColumnCount( 3 );
    mUncertaintyTable->setHorizontalHeaderLabels( { tr( "Seg ID" ), tr( "Entropy (H)" ), tr( "Predicted Class" ) } );
    mUncertaintyTable->horizontalHeader()->setStretchLastSection( true );
    mUncertaintyTable->setSelectionBehavior( QAbstractItemView::SelectRows );
    mUncertaintyTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
    connect( mUncertaintyTable, &QTableWidget::cellDoubleClicked,
             this, &RsObiaMainWindow::onUncertaintySegmentDoubleClicked );
    mUncertaintyDock->setWidget( mUncertaintyTable );
    addDockWidget( Qt::RightDockWidgetArea, mUncertaintyDock );
    mUncertaintyDock->hide();

    // Left dock: Feature selection tree
    mFeatureDock = new QDockWidget( tr( "Feature Tree" ), this );
    mFeatureDock->setObjectName( "obiaFeatureDock" );
    mFeatureTree = new QTreeWidget;
    mFeatureTree->setHeaderHidden( true );

    auto *spectralRoot = new QTreeWidgetItem( mFeatureTree, { tr( "Spectral Features" ) } );
    spectralRoot->setFlags( spectralRoot->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate );
    spectralRoot->setCheckState( 0, Qt::Checked );

    auto *itemMean = new QTreeWidgetItem( spectralRoot, { tr( "Band Mean" ) } );
    itemMean->setFlags( itemMean->flags() | Qt::ItemIsUserCheckable );
    itemMean->setCheckState( 0, Qt::Checked );
    itemMean->setData( 0, Qt::UserRole, "mean" );

    auto *itemStd = new QTreeWidgetItem( spectralRoot, { tr( "Band StdDev" ) } );
    itemStd->setFlags( itemStd->flags() | Qt::ItemIsUserCheckable );
    itemStd->setCheckState( 0, Qt::Checked );
    itemStd->setData( 0, Qt::UserRole, "stddev" );

    auto *itemMin = new QTreeWidgetItem( spectralRoot, { tr( "Band Min" ) } );
    itemMin->setFlags( itemMin->flags() | Qt::ItemIsUserCheckable );
    itemMin->setCheckState( 0, Qt::Checked );
    itemMin->setData( 0, Qt::UserRole, "min" );

    auto *itemMax = new QTreeWidgetItem( spectralRoot, { tr( "Band Max" ) } );
    itemMax->setFlags( itemMax->flags() | Qt::ItemIsUserCheckable );
    itemMax->setCheckState( 0, Qt::Checked );
    itemMax->setData( 0, Qt::UserRole, "max" );

    auto *textureRoot = new QTreeWidgetItem( mFeatureTree, { tr( "Texture Features (GLCM)" ) } );
    textureRoot->setFlags( textureRoot->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate );
    textureRoot->setCheckState( 0, Qt::Checked );

    auto *itemContrast = new QTreeWidgetItem( textureRoot, { tr( "GLCM Contrast" ) } );
    itemContrast->setFlags( itemContrast->flags() | Qt::ItemIsUserCheckable );
    itemContrast->setCheckState( 0, Qt::Checked );
    itemContrast->setData( 0, Qt::UserRole, "contrast" );

    auto *itemCorr = new QTreeWidgetItem( textureRoot, { tr( "GLCM Correlation" ) } );
    itemCorr->setFlags( itemCorr->flags() | Qt::ItemIsUserCheckable );
    itemCorr->setCheckState( 0, Qt::Checked );
    itemCorr->setData( 0, Qt::UserRole, "correlation" );

    auto *itemEnergy = new QTreeWidgetItem( textureRoot, { tr( "GLCM Energy" ) } );
    itemEnergy->setFlags( itemEnergy->flags() | Qt::ItemIsUserCheckable );
    itemEnergy->setCheckState( 0, Qt::Checked );
    itemEnergy->setData( 0, Qt::UserRole, "energy" );

    auto *itemHomog = new QTreeWidgetItem( textureRoot, { tr( "GLCM Homogeneity" ) } );
    itemHomog->setFlags( itemHomog->flags() | Qt::ItemIsUserCheckable );
    itemHomog->setCheckState( 0, Qt::Checked );
    itemHomog->setData( 0, Qt::UserRole, "homogeneity" );

    auto *shapeRoot = new QTreeWidgetItem( mFeatureTree, { tr( "Shape Features" ) } );
    shapeRoot->setFlags( shapeRoot->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsAutoTristate );
    shapeRoot->setCheckState( 0, Qt::Checked );

    auto *itemArea = new QTreeWidgetItem( shapeRoot, { tr( "Area (pixel area)" ) } );
    itemArea->setFlags( itemArea->flags() | Qt::ItemIsUserCheckable );
    itemArea->setCheckState( 0, Qt::Checked );
    itemArea->setData( 0, Qt::UserRole, "area" );

    auto *itemPerimeter = new QTreeWidgetItem( shapeRoot, { tr( "Perimeter" ) } );
    itemPerimeter->setFlags( itemPerimeter->flags() | Qt::ItemIsUserCheckable );
    itemPerimeter->setCheckState( 0, Qt::Checked );
    itemPerimeter->setData( 0, Qt::UserRole, "perimeter" );

    auto *itemShapeIdx = new QTreeWidgetItem( shapeRoot, { tr( "Shape Index" ) } );
    itemShapeIdx->setFlags( itemShapeIdx->flags() | Qt::ItemIsUserCheckable );
    itemShapeIdx->setCheckState( 0, Qt::Checked );
    itemShapeIdx->setData( 0, Qt::UserRole, "shapeIndex" );

    auto *itemCompactness = new QTreeWidgetItem( shapeRoot, { tr( "Compactness" ) } );
    itemCompactness->setFlags( itemCompactness->flags() | Qt::ItemIsUserCheckable );
    itemCompactness->setCheckState( 0, Qt::Checked );
    itemCompactness->setData( 0, Qt::UserRole, "compactness" );

    auto *itemRect = new QTreeWidgetItem( shapeRoot, { tr( "Rectangularity" ) } );
    itemRect->setFlags( itemRect->flags() | Qt::ItemIsUserCheckable );
    itemRect->setCheckState( 0, Qt::Checked );
    itemRect->setData( 0, Qt::UserRole, "rectangularity" );

    auto *itemAspect = new QTreeWidgetItem( shapeRoot, { tr( "Aspect Ratio" ) } );
    itemAspect->setFlags( itemAspect->flags() | Qt::ItemIsUserCheckable );
    itemAspect->setCheckState( 0, Qt::Checked );
    itemAspect->setData( 0, Qt::UserRole, "aspectRatio" );

    mFeatureTree->expandAll();
    mFeatureDock->setWidget( mFeatureTree );
    addDockWidget( Qt::LeftDockWidgetArea, mFeatureDock );
}

void RsObiaMainWindow::setupMapCanvas()
{
    // Wave E: store + tree + bridge (local until ProjectContext registers a view).
    m_sessionMap = new RsSessionMapWorkspace( mCanvas, this );

    mCanvas->setLayers( {} );
    mCanvas->setDestinationCrs( QgsCoordinateReferenceSystem() );
    mCanvas->refresh();
}

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------

void RsObiaMainWindow::clearClassificationEvidence()
{
    mLastAccuracy = RsAccuracyAssessment::Result();
    mHasAccuracy = false;
    if ( mUncertaintyTable )
        mUncertaintyTable->setRowCount( 0 );
    if ( mUncertaintyDock )
        mUncertaintyDock->hide();
}

bool RsObiaMainWindow::confirmTrainingLabelReset( const QString &action )
{
    if ( mSegmentLabels.isEmpty() )
        return true;

    const auto choice = QMessageBox::question(
        this, tr( "OBIA" ),
        tr( "%1 will clear %2 training labels. Continue?" )
            .arg( action )
            .arg( mSegmentLabels.size() ),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
    return choice == QMessageBox::Yes;
}

void RsObiaMainWindow::updateFeatureTreeAvailability()
{
    if ( !mFeatureTree )
        return;

    const bool flatClassification = !mHasHierarchy;
    mFeatureTree->setEnabled( flatClassification );
    const QString tip = flatClassification
                          ? tr( "Feature families passed to flat object classification." )
                          : tr( "Feature selection is not supported by hierarchical classification; the full F2a hierarchy feature matrix is used." );
    mFeatureTree->setToolTip( tip );
    if ( mFeatureDock )
        mFeatureDock->setToolTip( tip );
}

bool RsObiaMainWindow::loadRasterFile( const QString &path )
{
    if ( path.isEmpty() )
        return false;

    SICNU_LOG_INFO( SicnuLogTags::OBIA, QString( "Loading raster: %1" ).arg( path ) );

    auto *layer = new QgsRasterLayer( path, QFileInfo( path ).baseName() );
    if ( !layer->isValid() )
    {
        SICNU_LOG_ERROR( SicnuLogTags::OBIA, QString( "Invalid raster: %1" ).arg( path ) );
        QMessageBox::warning( this, tr( "Error" ), tr( "Cannot open raster: %1" ).arg( path ) );
        delete layer;
        return false;
    }

    // Safety-first: warn that existing segmentation/classification results will be lost.
    const bool hasPriorWork = mRasterLayer || mClassifiedLayer
                              || !mSegMap.isEmpty() || mHasHierarchy;
    if ( hasPriorWork )
    {
        const auto choice = QMessageBox::question(
            this, tr( "OBIA" ),
            tr( "Loading a new image will clear the current segmentation and classification results. Continue?" ),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
        if ( choice != QMessageBox::Yes )
        {
            delete layer;
            return false;
        }
    }

    // An in-flight operator task still owns m_pendingTaskId. Bumping the
    // rehydrate generation does not stop its completion from calling
    // startRehydration on the path discardPendingScratch is about to delete.
    if ( m_pendingTaskId >= 0 )
        cancelActiveTask();
    else
        ++m_rehydrateGeneration;
    popAllWaitCursors();

    // Clear previous session display layers (store takes ownership after add).
    if ( m_sessionMap )
    {
        if ( mClassifiedLayer )
        {
            m_sessionMap->removeLayer( mClassifiedLayer );
            delete mClassifiedLayer;
            mClassifiedLayer = nullptr;
        }
        if ( mRasterLayer )
        {
            m_sessionMap->removeLayer( mRasterLayer );
            delete mRasterLayer;
            mRasterLayer = nullptr;
        }
        m_sessionMap->addLayer( layer, /*insertOnTop=*/false );
    }
    else
    {
        delete layer;
        return false;
    }

    mRasterLayer = layer;
    mRasterPath = path;
    mBandCount = layer->bandCount();
    // #1805 F13: read the geotransform ONCE per raster — the segment tools'
    // map-tool activations reuse the cache instead of GDALOpen per click.
    auto resetIdentity = [this]
    {
        mRasterGt[0] = 0; mRasterGt[1] = 1; mRasterGt[2] = 0;
        mRasterGt[3] = 0; mRasterGt[4] = 0; mRasterGt[5] = 1;
    };
    resetIdentity(); // never hand the tools a previous raster's transform
    if ( GDALDatasetH rds = GDALOpen( mRasterPath.toUtf8().constData(), GA_ReadOnly ) )
    {
        if ( GDALGetGeoTransform( rds, mRasterGt ) != CE_None )
            resetIdentity();
        GDALClose( rds );
    }
    m_sessionMap->zoomToLayer( layer );

    // Reset segmentation / hierarchy
    mSegMap = RsSegmentMap();
    mSegStats.clear();
    mSegmentLabels.clear();
    mHierarchy.clear();
    m_pendingHierarchy.clear();
    mHierarchyStats.clear();
    mHasHierarchy = false;
    updateFeatureTreeAvailability();
    mActiveLevel = 0;
    mClassifyLevel = 0;
    mLastClassRasterPath.clear();
    clearClassificationEvidence();
    m_segLabelsPath.clear();
    m_hierarchyFinePath.clear();
    m_hierarchyCoarsePath.clear();
    m_hierarchyParentsPath.clear();
    discardPendingScratch(); // a new raster invalidates any in-flight generation
    if ( auto *ls = findChild<QSpinBox *>( "levelSpin" ) )
        ls->setValue( 0 );
    if ( auto *cs = findChild<QSpinBox *>( "classifyLevelSpin" ) )
        cs->setValue( 0 );
    updateSegmentTable();
    updateStatusLabel();

    statusBar()->showMessage( tr( "Loaded: %1 (%2 bands)" ).arg( path ).arg( mBandCount ), 5000 );
    return true;
}

void RsObiaMainWindow::loadRaster()
{
    QString path = QFileDialog::getOpenFileName(
        this, tr( "Open Raster" ), QString(),
        tr( "Raster files (*.tif *.tiff *.img *.jp2 *.png);;All files (*)" ) );

    loadRasterFile( path );
}

void RsObiaMainWindow::runSegmentation()
{
    if ( mRasterPath.isEmpty() )
    {
        SICNU_LOG_WARN( SicnuLogTags::OBIA, "Segmentation requested with no raster loaded" );
        QMessageBox::information( this, tr( "OBIA" ), tr( "Load a raster first." ) );
        return;
    }

    SICNU_LOG_INFO( SicnuLogTags::OBIA, QString( "Starting segmentation: %1" ).arg( mRasterPath ) );

    SegmentOptions opts;
    opts.rasterPath = mRasterPath;
    opts.engine = QStringLiteral( "auto" ); // ADR 0058 policy, owned by the operator
    auto *kernelSpin = findChild<QSpinBox *>( "kernelSpin" );
    auto *binsSpin = findChild<QSpinBox *>( "binsSpin" );
    auto *rangeSpin = findChild<QDoubleSpinBox *>( "rangeSpin" );
    auto *minRegionSpin = findChild<QSpinBox *>( "minRegionSpin" );
    // QSpinBox singleStep does not constrain keyboard entry: snap an even
    // kernel to the odd value below it (the operator rejects even kernels,
    // and even engine=auto runs may take the teaching path).
    int smoothKernel = kernelSpin ? kernelSpin->value() : 5;
    if ( smoothKernel % 2 == 0 )
        smoothKernel -= 1;
    opts.smoothKernel = smoothKernel;
    opts.quantizeBins = binsSpin ? binsSpin->value() : opts.quantizeBins;
    opts.minRegionSize = minRegionSpin ? minRegionSpin->value() : opts.minRegionSize;
    // One spin feeds two engine params (existing UX): smoothKernel (odd) for
    // the teaching engine, spatialRadius for OTB — both default to 5.
    opts.spatialRadius = kernelSpin ? kernelSpin->value() : opts.spatialRadius;
    opts.rangeRadius = rangeSpin ? rangeSpin->value() : opts.rangeRadius;

    if ( startSegmentationTask( opts ) < 0 )
    {
        QMessageBox::information( this, tr( "OBIA" ),
                                  tr( "An OBIA task is already running." ) );
    }
}

long RsObiaMainWindow::startSegmentationTask( const SegmentOptions &opts )
{
    if ( isBusy() )
        return -1;

    m_pendingSegLabelsPath = scratchPath(
        QStringLiteral( "seg_labels_g%1.tif" ).arg( ++m_scratchSequence ) );
    Json::Value params = RsObiaOperatorAdapter::buildSegmentParams( opts );
    params["output"] = m_pendingSegLabelsPath.toStdString();

    auto *progress = new QProgressDialog(
        tr( "Segmenting (rs:obia_segment, engine=%1)..." ).arg( opts.engine ),
        tr( "Cancel" ), 0, 0, this );
    progress->setWindowModality( Qt::WindowModal );
    progress->setMinimumDuration( 0 );
    progress->setValue( 0 );
    progress->show();

    pushWaitCursor();
    statusBar()->showMessage( progress->labelText() );

    m_pendingOp = PendingOp::Segmentation;
    m_pendingProgress = progress;

    const long taskId = submitOperatorTask(
        QStringLiteral( "rs:obia_segment" ), params, tr( "OBIA segmentation" ) );
    return taskId;
}

long RsObiaMainWindow::submitOperatorTask( const QString &operatorId,
                                           const Json::Value &params,
                                           const QString &title )
{
    sicnu::jobs::JobRequest req;
    req.algorithmId = operatorId.toStdString();
    req.title = title.toStdString();
    req.source = "module";
    req.exclusive = true;
    req.params = params;

    // No executor: JobEngine resolves the real operator from the registry
    // (ADR 0062). autoLoad=false — session outputs load into the session
    // canvas explicitly, never the main project catalog (ADR 0010).
    const long taskId = sicnu::TaskCenter::instance().submitJob(
        req, {}, {}, /*autoLoad=*/false );

    if ( taskId < 0 )
    {
        // Admission failure: release the pending slot so the UI recovers.
        m_pendingOp = PendingOp::None;
        finishPendingUi();
        statusBar()->showMessage( tr( "Task rejected by the Task Center (%1)" ).arg( operatorId ), 5000 );
        return -1;
    }

    m_pendingTaskId = taskId;
    if ( m_pendingProgress )
        watchProgressDialog( m_pendingProgress, taskId );
    pollIfAlreadyTerminal( taskId );
    return taskId;
}

void RsObiaMainWindow::watchProgressDialog( QProgressDialog *progress, long taskId )
{
    connect( progress, &QProgressDialog::canceled, this, [this, taskId]() {
        sicnu::TaskCenter::instance().cancelTask( taskId );
    } );
}

void RsObiaMainWindow::pollIfAlreadyTerminal( long taskId )
{
    const auto info = sicnu::TaskCenter::instance().getTaskInfo( taskId );
    if ( info.status == sicnu::TaskStatus::Completed
         || info.status == sicnu::TaskStatus::Failed
         || info.status == sicnu::TaskStatus::Canceled )
    {
        onObiaTaskUpdated( info );
    }
}

void RsObiaMainWindow::adoptPendingScratch()
{
    // #2819: the confirmed generation becomes canonical; the replaced files
    // are removed so the scratch dir does not accumulate dead generations.
    const auto adopt = []( QString &canonical, QString &pending ) {
        if ( pending.isEmpty() )
            return;
        if ( !canonical.isEmpty() && canonical != pending )
            QFile::remove( canonical );
        canonical = pending;
        pending.clear();
    };
    adopt( m_segLabelsPath, m_pendingSegLabelsPath );
    adopt( m_hierarchyFinePath, m_pendingHierarchyFinePath );
    adopt( m_hierarchyCoarsePath, m_pendingHierarchyCoarsePath );
    adopt( m_hierarchyParentsPath, m_pendingHierarchyParentsPath );
}

void RsObiaMainWindow::discardPendingScratch()
{
    // #2819: a rejected/failed generation never becomes visible state.
    for ( QString *pending : { &m_pendingSegLabelsPath, &m_pendingHierarchyFinePath,
                               &m_pendingHierarchyCoarsePath, &m_pendingHierarchyParentsPath } )
    {
        if ( !pending->isEmpty() )
            QFile::remove( *pending );
        pending->clear();
    }
}

QString RsObiaMainWindow::scratchPath( const QString &fileName )
{
    if ( !m_scratch )
        m_scratch = std::make_unique<QTemporaryDir>(
            QDir::temp().absoluteFilePath( QStringLiteral( "obia_session_XXXXXX" ) ) );
    return QDir( m_scratch->path() ).absoluteFilePath( fileName );
}

QString RsObiaMainWindow::levelLabelsPath( int level ) const
{
    if ( mHasHierarchy )
    {
        if ( level <= 0 )
            return m_hierarchyFinePath;
        return m_hierarchyCoarsePath;
    }
    return m_segLabelsPath;
}

void RsObiaMainWindow::finishPendingUi()
{
    popWaitCursor();
    if ( m_pendingProgress )
    {
        m_pendingProgress->reset();
        m_pendingProgress->deleteLater();
        m_pendingProgress = nullptr;
    }
    if ( auto *ls = findChild<QSpinBox *>( "levelSpin" ) )
        ls->setEnabled( true );
}

bool RsObiaMainWindow::isBusy() const
{
    return m_pendingTaskId >= 0
           || ( m_rehydrateWatcher && m_rehydrateWatcher->isRunning() );
}

bool RsObiaMainWindow::startRehydration( PendingOp op, bool usedOtb )
{
    // UI-16-F03 (#2310): the rehydration reads (whole label rasters, feature
    // CSVs) run on a pool thread. The GUI thread shows a busy hint and only
    // marshals the parsed results in onRehydrateFinished().
    if ( m_rehydrateWatcher && m_rehydrateWatcher->isRunning() )
        return false; // one rehydration at a time; a second means chain corruption
    const quint64 generation = ++m_rehydrateGeneration;
    const QString segPath = op == PendingOp::Segmentation ? m_pendingSegLabelsPath
                                                          : m_segLabelsPath;
    const QString featuresCsv = m_pendingFeaturesCsv;
    const bool hierarchyInFlight = op == PendingOp::Hierarchy;
    const QString finePath = hierarchyInFlight ? m_pendingHierarchyFinePath : m_hierarchyFinePath;
    const QString coarsePath = hierarchyInFlight ? m_pendingHierarchyCoarsePath : m_hierarchyCoarsePath;
    const QString parentsPath = hierarchyInFlight ? m_pendingHierarchyParentsPath : m_hierarchyParentsPath;

    auto worker = [op, usedOtb, generation, segPath, featuresCsv,
                   finePath, coarsePath, parentsPath]() -> RehydrateResult {
        RehydrateResult result;
        result.op = op;
        result.usedOtb = usedOtb;
        result.generation = generation;
        switch ( op )
        {
            case PendingOp::Segmentation:
                result.segMap = RsSegmentMap::fromGeoTIFF( segPath );
                result.ok = !result.segMap.isEmpty();
                if ( !result.ok )
                    result.error = QObject::tr( "Segmentation output is unreadable: %1" ).arg( segPath );
                break;
            case PendingOp::Hierarchy:
            {
                QString error;
                result.ok = RsObiaOperatorAdapter::rehydrateHierarchy(
                    finePath, coarsePath, parentsPath, result.hierarchy, &error );
                result.error = error;
                break;
            }
            case PendingOp::SegmentFeatures:
            case PendingOp::HierarchyFeatures:
            {
                QString error;
                result.ok = RsObiaOperatorAdapter::parseFeaturesCsv( featuresCsv, result.stats, &error );
                result.error = error;
                break;
            }
            default:
                result.error = QStringLiteral( "unexpected rehydration op" );
                break;
        }
        return result;
    };

    if ( !m_rehydrateWatcher )
    {
        m_rehydrateWatcher = new QFutureWatcher<RehydrateResult>( this );
        connect( m_rehydrateWatcher, &QFutureWatcher<RehydrateResult>::finished,
                 this, &RsObiaMainWindow::onRehydrateFinished );
    }
    // Always push: a nested file-dialog loop may already hold a cursor,
    // and onRehydrateFinished restores exactly one.
    pushWaitCursor();
    m_rehydrateWatcher->setFuture( QtConcurrent::run( std::move( worker ) ) );
    statusBar()->showMessage( tr( "Loading operator outputs..." ), 3000 );
    return true;
}

void RsObiaMainWindow::onRehydrateFinished()
{
    if ( !m_rehydrateWatcher )
        return;
    RehydrateResult result = m_rehydrateWatcher->result();
    if ( result.generation != m_rehydrateGeneration )
        return; // cancelled/superseded — the cancel path already reset state
    popWaitCursor();
    if ( !result.ok )
    {
        discardPendingScratch();
        QMessageBox::warning( this, tr( "Error" ),
                              result.error.isEmpty() ? tr( "Failed to read operator outputs" ) : result.error );
        updateStatusLabel();
        return;
    }

    switch ( result.op )
    {
        case PendingOp::Segmentation:
        {
            m_pendingSegMap = result.segMap;
            m_pendingFeaturesLevel = 0;
            if ( startFeaturesTask( -1, /*afterHierarchyBuild=*/false ) < 0 )
            {
                const QString err = tr( "Could not start object-feature extraction on the segmentation labels." );
                SICNU_LOG_ERROR( SicnuLogTags::OBIA, err );
                QMessageBox::warning( this, tr( "Error" ), err );
                m_pendingSegMap = RsSegmentMap();
                discardPendingScratch();
                updateStatusLabel();
            }
            return;
        }
        case PendingOp::SegmentFeatures:
        {
            applySegmentationResult( m_pendingSegMap, m_pendingSegUsedOtb,
                                     std::move( result.stats ) );
            m_pendingSegMap = RsSegmentMap();
            m_pendingFeaturesCsv.clear();
            return;
        }
        case PendingOp::Hierarchy:
        {
            m_pendingHierarchy = result.hierarchy;
            m_pendingFeaturesLevel = 0;
            if ( startFeaturesTask( 0, /*afterHierarchyBuild=*/true ) < 0 )
            {
                const QString err = tr( "Could not start object-feature extraction on the hierarchy labels (%1)." )
                                        .arg( m_pendingHierarchyFinePath.isEmpty()
                                                  ? tr( "no fine labels raster" )
                                                  : m_pendingHierarchyFinePath );
                SICNU_LOG_ERROR( SicnuLogTags::OBIA, err );
                QMessageBox::warning( this, tr( "Error" ), err );
                m_pendingHierarchy.clear();
                discardPendingScratch();
                updateStatusLabel();
            }
            return;
        }
        case PendingOp::HierarchyFeatures:
        {
            const int level = m_pendingFeaturesLevel;
            const bool afterBuild = !m_pendingHierarchy.isEmpty();
            m_pendingFeaturesCsv.clear();
            if ( afterBuild )
            {
                applyHierarchyResult( std::move( m_pendingHierarchy ), 0,
                                      std::move( result.stats ) );
                m_pendingHierarchy.clear();
            }
            else
            {
                applyLevelFeaturesResult( level, std::move( result.stats ) );
            }
            return;
        }
        default:
            return;
    }
}

bool RsObiaMainWindow::loadClassifiedRaster( const QString &outputPath )
{
    // Session canvas only — do not inject into main QgsProject catalog (ADR 0010).
    // Main map load is explicit via requestLoadToMainMap → loadDataLayer.
    // Do not record the path until the raster is valid; an unreadable output
    // must not look like a finished classification.
    auto *resultLayer = new QgsRasterLayer(
        outputPath, QFileInfo( outputPath ).baseName(), QStringLiteral( "gdal" ) );
    if ( !resultLayer->isValid() )
    {
        delete resultLayer;
        statusBar()->showMessage( tr( "Invalid classification raster: %1" ).arg( outputPath ), 5000 );
        return false;
    }
    mLastClassRasterPath = outputPath;
    if ( !m_sessionMap )
    {
        delete resultLayer;
        return true;
    }
    if ( mClassifiedLayer )
    {
        m_sessionMap->removeLayer( mClassifiedLayer );
        delete mClassifiedLayer;
        mClassifiedLayer = nullptr;
    }
    m_sessionMap->addLayer( resultLayer, /*insertOnTop=*/true );
    mClassifiedLayer = resultLayer;
    return true;
}

void RsObiaMainWindow::rememberClassification( const QString &outputPath,
                                               const RsAccuracyAssessment::Result &accuracy )
{
    mLastClassRasterPath = outputPath;
    mLastAccuracy = accuracy;
    mHasAccuracy = !accuracy.classIds.isEmpty();
    emit classificationFinished( outputPath, accuracy );
}

QHash<int, QString> RsObiaMainWindow::classNameMap() const
{
    QHash<int, QString> names;
    for ( const ClassDef &c : mClassDefs )
        names.insert( c.id, c.name );
    return names;
}

void RsObiaMainWindow::showAccuracyAssessment()
{
    if ( !mHasAccuracy )
    {
        QMessageBox::information(
            this, tr( "Accuracy Assessment" ),
            tr( "No accuracy results yet. Finish object classification first (training accuracy is computed from labeled objects)." ) );
        return;
    }
    auto *dlg = new RsAccuracyDialog( mLastAccuracy, classNameMap(), this );
    dlg->setAttribute( Qt::WA_DeleteOnClose );
    dlg->setWindowTitle( tr( "OBIA Accuracy Assessment (training samples)" ) );
    dlg->show();
}

void RsObiaMainWindow::loadResultToMainMap()
{
    if ( mLastClassRasterPath.isEmpty() || !QFileInfo::exists( mLastClassRasterPath ) )
    {
        QMessageBox::information(
            this, tr( "Load to Main View" ),
            tr( "No classification results yet. Run Classify first." ) );
        return;
    }
    emit requestLoadToMainMap( mLastClassRasterPath );
    statusBar()->showMessage( tr( "Requested to load the result into the main view: %1" ).arg( mLastClassRasterPath ), 4000 );
}

void RsObiaMainWindow::cancelActiveTask()
{
    if ( m_pendingTaskId >= 0 )
    {
        const long taskId = m_pendingTaskId;
        // Clear the id before cancelTask. A synchronous terminal signal
        // must not match and call startRehydration on a discarded path.
        m_pendingTaskId = -1;
        m_pendingOp = PendingOp::None;
        sicnu::TaskCenter::instance().cancelTask( taskId );
        m_pendingSegMap = RsSegmentMap();
        m_pendingSegUsedOtb = false;
        m_pendingHierarchy.clear();
        m_pendingFeaturesCsv.clear();
        m_pendingUncertaintyCsv.clear();
        m_pendingRoiLabels.clear();
        discardPendingScratch(); // R2-13: cancel clears the pending path bookkeeping
        ++m_rehydrateGeneration; // invalidate any in-flight rehydration completion
        finishPendingUi();
        // The generation bump drops an in-flight rehydration result, so its
        // finish path will not pop. Clear every cursor this window pushed.
        popAllWaitCursors();
        statusBar()->showMessage( tr( "OBIA task cancelled" ), 3000 );
    }
}

void RsObiaMainWindow::onObiaTaskUpdated( const sicnu::AlgorithmTaskInfo &info )
{
    if ( info.taskId != m_pendingTaskId || m_pendingTaskId < 0 )
        return;
    if ( info.status != sicnu::TaskStatus::Completed
         && info.status != sicnu::TaskStatus::Failed
         && info.status != sicnu::TaskStatus::Canceled )
        return;

    const PendingOp op = m_pendingOp;
    const Json::Value payload = info.resultPayload;

    m_pendingTaskId = -1;
    m_pendingOp = PendingOp::None;
    if ( info.status != sicnu::TaskStatus::Completed )
    {
        // A canceled or failed chained step invalidates the staged
        // intermediate state it was going to consume/produce.
        m_pendingSegMap = RsSegmentMap();
        m_pendingSegUsedOtb = false;
        m_pendingHierarchy.clear();
        m_pendingFeaturesCsv.clear();
        m_pendingUncertaintyCsv.clear();
        discardPendingScratch();
    }
    finishPendingUi();

    if ( info.status == sicnu::TaskStatus::Canceled )
    {
        statusBar()->showMessage( tr( "OBIA task canceled" ), 3000 );
        updateStatusLabel();
        return;
    }
    if ( info.status != sicnu::TaskStatus::Completed )
    {
        const QString err = !info.errorMessage.isEmpty()
                              ? info.errorMessage
                              : tr( "Operator task failed (%1)" ).arg( info.algorithmId );
        SICNU_LOG_ERROR( SicnuLogTags::OBIA, err );
        QMessageBox::warning( this, tr( "Error" ), err );
        updateStatusLabel();
        return;
    }

    switch ( op )
    {
        case PendingOp::Segmentation:
        {
            // UI-16-F03: rehydration of the label raster happens on a pool
            // thread; the chain continues in onRehydrateFinished().
            m_pendingSegUsedOtb = payload.get( "engine", "" ).asString() == "otb";
            if ( !startRehydration( PendingOp::Segmentation, m_pendingSegUsedOtb ) )
            {
                SICNU_LOG_ERROR( SicnuLogTags::OBIA,
                                 tr( "Rehydration for %1 did not start; result chain dropped." ).arg( QStringLiteral( "Segmentation" ) ) );
                updateStatusLabel();
            }
            return;
        }

        case PendingOp::SegmentFeatures:
        {
            if ( !startRehydration( PendingOp::SegmentFeatures, false ) )
            {
                SICNU_LOG_ERROR( SicnuLogTags::OBIA,
                                 tr( "Rehydration for %1 did not start; result chain dropped." ).arg( QStringLiteral( "SegmentFeatures" ) ) );
                updateStatusLabel();
            }
            return;
        }

        case PendingOp::Hierarchy:
        {
            if ( !startRehydration( PendingOp::Hierarchy, false ) )
            {
                SICNU_LOG_ERROR( SicnuLogTags::OBIA,
                                 tr( "Rehydration for %1 did not start; result chain dropped." ).arg( QStringLiteral( "Hierarchy" ) ) );
                updateStatusLabel();
            }
            return;
        }

        case PendingOp::HierarchyFeatures:
        {
            if ( !startRehydration( PendingOp::HierarchyFeatures, false ) )
            {
                SICNU_LOG_ERROR( SicnuLogTags::OBIA,
                                 tr( "Rehydration for %1 did not start; result chain dropped." ).arg( QStringLiteral( "HierarchyFeatures" ) ) );
                updateStatusLabel();
            }
            return;
        }

        case PendingOp::FlatClassify:
        case PendingOp::HierarchyClassify:
        {
            const char *outputKey = op == PendingOp::HierarchyClassify ? "outputClass" : "output";
            const QString outputPath = QString::fromStdString( payload.get( outputKey, "" ).asString() );
            if ( outputPath.isEmpty() || !QFileInfo::exists( outputPath ) )
            {
                QMessageBox::warning( this, tr( "Error" ),
                                      tr( "Classification produced no output raster." ) );
                return;
            }

            RsAccuracyAssessment::Result accuracy;
            RsObiaOperatorAdapter::parseAccuracyJson( payload["accuracy"], accuracy );

            QMap<quint32, double> uncertainties;
            QMap<quint32, int> segmentClasses;
            if ( !m_pendingUncertaintyCsv.isEmpty() )
            {
                // UI3-02-F09: a sidecar that exists but is malformed (header
                // missing, truncated row, non-numeric cell) used to parse to
                // EMPTY tables without a word — the dock then showed "no
                // uncertain objects" for a supervised run. The parser's
                // typed refusal is surfaced instead; the classification
                // itself is unaffected.
                QString uncertaintyError;
                if ( !RsObiaOperatorAdapter::parseUncertaintyCsv( m_pendingUncertaintyCsv,
                                                                  uncertainties, segmentClasses,
                                                                  &uncertaintyError ) )
                {
                    uncertainties.clear();
                    segmentClasses.clear();
                    statusBar()->showMessage(
                        tr( "Uncertainty sidecar ignored (%1)" ).arg( uncertaintyError ), 10000 );
                    qWarning( "obia: uncertainty sidecar ignored: %s",
                              qUtf8Printable( uncertaintyError ) );
                }
            }
            else
            {
                statusBar()->showMessage( tr( "No uncertainty sidecar (unsupervised method)" ), 4000 );
            }
            populateUncertaintyTable( uncertainties, segmentClasses );
            m_pendingUncertaintyCsv.clear();

            if ( !loadClassifiedRaster( outputPath ) )
                return;

            rememberClassification( outputPath, accuracy );

            const QString accLine = mHasAccuracy
                                      ? tr( "\nOA=%1  Kappa=%2 (training samples)" )
                                            .arg( mLastAccuracy.overallAccuracy, 0, 'f', 3 )
                                            .arg( mLastAccuracy.kappa, 0, 'f', 3 )
                                      : QString();
            QMessageBox box( this );
            box.setIcon( QMessageBox::Information );
            box.setWindowTitle( tr( "OBIA Classification" ) );
            if ( op == PendingOp::HierarchyClassify )
                box.setText( tr( "Level %1 classification finished!\nOutput: %2%3" )
                                 .arg( payload.get( "classifyLevel", 0 ).asInt() )
                                 .arg( outputPath )
                                 .arg( accLine ) );
            else
                box.setText( tr( "Object classification finished!\nOutput: %1%2" ).arg( outputPath ).arg( accLine ) );
            auto *accBtn = box.addButton( tr( "Accuracy Assessment" ), QMessageBox::ActionRole );
            auto *mainBtn = box.addButton( tr( "Load to Main View" ), QMessageBox::ActionRole );
            box.addButton( QMessageBox::Ok );
            box.exec();
            if ( box.clickedButton() == accBtn )
                showAccuracyAssessment();
            else if ( box.clickedButton() == mainBtn )
                loadResultToMainMap();
            return;
        }

        case PendingOp::LabelImport:
        {
            QMap<quint32, int> imported;
            QString parseError;
            if ( !RsObiaOperatorAdapter::parseSegmentClassesCsv( m_pendingFeaturesCsv, imported, &parseError ) )
            {
                QMessageBox::warning( this, tr( "Import ROI" ), parseError );
                return;
            }
            m_pendingFeaturesCsv.clear();

            if ( imported.isEmpty() )
            {
                SICNU_LOG_WARN( SicnuLogTags::OBIA,
                                QStringLiteral( "rs:obia_label produced no labels (CRS overlap? class field?)" ) );
                statusBar()->showMessage(
                    tr( "ROI labeling finished, but no object received a label (check CRS coverage and the class field)." ), 6000 );
                updateStatusLabel();
                return;
            }
            int overwritten = 0;
            int newlyLabeled = 0;
            for ( auto it = imported.constBegin(); it != imported.constEnd(); ++it )
            {
                if ( mSegmentLabels.contains( it.key() ) && mSegmentLabels.value( it.key() ) != it.value() )
                    ++overwritten;
                else if ( !mSegmentLabels.contains( it.key() ) )
                    ++newlyLabeled;
                mSegmentLabels[it.key()] = it.value(); // last write wins
            }
            updateSegmentTable();
            updateStatusLabel();
            statusBar()->showMessage(
                tr( "ROI majority (rs:obia_label): +%1 new, %2 overwritten (last write wins)" )
                    .arg( newlyLabeled )
                    .arg( overwritten ),
                6000 );
            return;
        }

        case PendingOp::Export:
        {
            const QString vecOut = QString::fromStdString( payload.get( "output", "" ).asString() );
            QMessageBox::information(
                this, tr( "Export" ),
                tr( "Class raster: %1\nPolygons: %2" ).arg( mLastClassRasterPath ).arg( vecOut ) );
            return;
        }

        case PendingOp::None:
            return;
    }
}

void RsObiaMainWindow::applySegmentationResult(
    const RsSegmentMap &segMap,
    bool usedOtb,
    QMap<quint32, RsSegmentFeatures::SegmentStat> stats )
{
    if ( !confirmTrainingLabelReset( tr( "Applying a new segmentation" ) ) )
    {
        discardPendingScratch();
        statusBar()->showMessage( tr( "Segmentation result discarded; training labels kept" ), 5000 );
        return;
    }

    adoptPendingScratch();
    mSegMap = segMap;
    mSegStats = std::move( stats );
    mSegmentLabels.clear();
    clearClassificationEvidence();

    if ( !mSelectTool )
    {
        mSelectTool = new RsSegmentSelectTool( mCanvas );
        connect( mSelectTool, &RsSegmentSelectTool::segmentSelected,
                 this, &RsObiaMainWindow::onSegmentSelected );
        connect( mSelectTool, &RsSegmentSelectTool::selectionCleared,
                 this, &RsObiaMainWindow::onSelectionCleared );
    }
    mSelectTool->setSegmentMap( mSegMap );

    // #1805 F13: serve the map tool from the cache filled at raster open —
    // no GUI-thread GDALOpen per interaction.
    mSelectTool->setGeoTransform( mRasterGt );
    mCanvas->setMapTool( mSelectTool );

    updateSegmentTable();
    updateStatusLabel();

    mHasHierarchy = false;
    updateFeatureTreeAvailability();
    mHierarchy.clear();

    const QString method = usedOtb ? tr( "OTB MeanShift" ) : tr( "built-in segmenter" );
    statusBar()->showMessage(
        tr( "Segmentation complete (%1): %2 segments" ).arg( method ).arg( mSegMap.segmentCount() ), 5000 );

    QMessageBox::information( this, tr( "Segmentation" ),
                              tr( "Segmentation complete using %1: %2 segments" )
                                  .arg( method )
                                  .arg( mSegMap.segmentCount() ) );
}

QVector<int> RsObiaMainWindow::allBandIndices() const
{
    QVector<int> bandIndices;
    for ( int b = 1; b <= mBandCount; ++b )
        bandIndices.append( b );
    return bandIndices;
}

int RsObiaMainWindow::currentClassifyLevel() const
{
    if ( auto *cs = findChild<QSpinBox *>( "classifyLevelSpin" ) )
        return cs->value();
    return mClassifyLevel;
}

void RsObiaMainWindow::setActiveLevelMap( int level )
{
    if ( !mHasHierarchy || level < 0 || level >= mHierarchy.levelCount() )
        return;

    // If we have cached stats, apply immediately without blocking
    if ( mHierarchyStats.contains( level ) )
    {
        mActiveLevel = level;
        mSegMap = mHierarchy.level( level );
        mSegStats = mHierarchyStats.value( level );
        if ( mSelectTool )
            mSelectTool->setSegmentMap( mSegMap );
        updateSegmentTable();
        updateStatusLabel();
        return;
    }

    // Not cached: switch geometry immediately and dispatch async feature extraction
    mActiveLevel = level;
    mSegMap = mHierarchy.level( level );
    if ( mSelectTool )
        mSelectTool->setSegmentMap( mSegMap );
    updateSegmentTable();
    updateStatusLabel();
    // Async path — reuse TaskCenter, keep UI responsive. Cancellation reuses isBusy guard.
    if ( isBusy() )
    {
        // Nothing is queued here (no job is submitted): the user must re-select
        // this level once the current task finishes — keep the message honest.
        statusBar()->showMessage( tr( "Re-select level %1 after the current task finishes to extract features." ).arg( level ), 4000 );
        return;
    }
    startFeaturesTask( level, /*afterHierarchyBuild=*/false );
}

long RsObiaMainWindow::startFeaturesTask( int level, bool afterHierarchyBuild )
{
    if ( isBusy() )
        return -1;
    // level < 0 = flat segmentation labels. The hierarchy-build chain
    // calls this with afterHierarchyBuild=true before applyHierarchyResult
    // sets mHasHierarchy, so levelLabelsPath(0) would still return the
    // (possibly empty) flat seg_labels path — use the fine raster directly.
    // In the segmentation-build chain the new generation is still pending
    // adoption (applySegmentationResult runs only after features arrive), so
    // a flat in-flight extraction must read the pending raster, not the
    // canonical path of the previous generation.
    const QString labelsPath = afterHierarchyBuild
                                   ? m_pendingHierarchyFinePath
                                   : ( level < 0
                                           ? ( !m_pendingSegLabelsPath.isEmpty() ? m_pendingSegLabelsPath
                                                                                 : m_segLabelsPath )
                                           : levelLabelsPath( level ) );
    if ( labelsPath.isEmpty() || mRasterPath.isEmpty() )
        return -1;

    m_pendingFeaturesCsv = scratchPath( QStringLiteral( "features_L%1.csv" ).arg( qMax( level, 0 ) ) );
    m_pendingFeaturesLevel = qMax( level, 0 );
    m_pendingOp = afterHierarchyBuild || level >= 0 ? PendingOp::HierarchyFeatures
                                                    : PendingOp::SegmentFeatures;

    auto *progress = new QProgressDialog(
        tr( "Extracting object features (rs:obia_features)…" ), tr( "Cancel" ), 0, 0, this );
    progress->setWindowModality( Qt::WindowModal );
    progress->setMinimumDuration( 0 );
    progress->show();
    pushWaitCursor();
    statusBar()->showMessage( progress->labelText() );

    if ( afterHierarchyBuild )
    {
        if ( auto *ls = findChild<QSpinBox *>( "levelSpin" ) )
            ls->setEnabled( false );
    }

    const Json::Value params = RsObiaOperatorAdapter::buildFeaturesParams(
        mRasterPath, labelsPath, m_pendingFeaturesCsv );
    return submitOperatorTask( QStringLiteral( "rs:obia_features" ), params,
                               tr( "OBIA object features" ) );
}

void RsObiaMainWindow::applyLevelFeaturesResult( int level, QMap<quint32, RsSegmentFeatures::SegmentStat> stats )
{
    if ( !mHasHierarchy || level < 0 || level >= mHierarchy.levelCount() )
        return;
    mHierarchyStats[level] = stats;
    if ( mActiveLevel == level )
    {
        mSegStats = stats;
        updateSegmentTable();
        updateStatusLabel();
    }
    if ( auto *ls = findChild<QSpinBox *>( "levelSpin" ) )
        ls->setEnabled( true );
    statusBar()->showMessage( tr( "Level %1 features ready (%2 segments)" ).arg( level ).arg( stats.size() ), 4000 );
}

void RsObiaMainWindow::applyHierarchyResult( RsObjectHierarchy hierarchy,
                                             int activeLevel,
                                             QMap<quint32, RsSegmentFeatures::SegmentStat> stats )
{
    if ( !confirmTrainingLabelReset( tr( "Applying a new hierarchy" ) ) )
    {
        discardPendingScratch();
        statusBar()->showMessage( tr( "Hierarchy result discarded; training labels kept" ), 5000 );
        return;
    }

    adoptPendingScratch();
    mHierarchy = std::move( hierarchy );
    mHierarchyStats.clear();
    mHierarchyStats[activeLevel] = stats;
    mHasHierarchy = true;
    updateFeatureTreeAvailability();
    mActiveLevel = activeLevel;
    mClassifyLevel = 0;
    mSegMap = mHierarchy.level( activeLevel );
    mSegStats = std::move( stats );
    mSegmentLabels.clear();
    clearClassificationEvidence();

    if ( auto *ls = findChild<QSpinBox *>( "levelSpin" ) )
    {
        ls->setMaximum( (std::max)( 0, mHierarchy.levelCount() - 1 ) );
        ls->setValue( activeLevel );
        ls->setEnabled( true );
    }
    if ( auto *cs = findChild<QSpinBox *>( "classifyLevelSpin" ) )
    {
        cs->setMaximum( (std::max)( 0, mHierarchy.levelCount() - 1 ) );
        cs->setValue( 0 );
    }

    if ( !mSelectTool )
    {
        mSelectTool = new RsSegmentSelectTool( mCanvas );
        connect( mSelectTool, &RsSegmentSelectTool::segmentSelected,
                 this, &RsObiaMainWindow::onSegmentSelected );
        connect( mSelectTool, &RsSegmentSelectTool::selectionCleared,
                 this, &RsObiaMainWindow::onSelectionCleared );
    }
    mSelectTool->setSegmentMap( mSegMap );

    // #1805 F13: serve the map tool from the cache filled at raster open —
    // no GUI-thread GDALOpen per interaction.
    mSelectTool->setGeoTransform( mRasterGt );
    mCanvas->setMapTool( mSelectTool );

    updateSegmentTable();
    updateStatusLabel();

    statusBar()->showMessage(
        tr( "Hierarchy ready: %1 levels | viewing L%2 (%3 objects)" )
            .arg( mHierarchy.levelCount() )
            .arg( mActiveLevel )
            .arg( mSegMap.segmentCount() ),
        5000 );

    QMessageBox::information(
        this, tr( "Hierarchical Segmentation" ),
        tr( "Two-level hierarchy built.\nLevel 0 (fine): %1 objects\nLevel 1 (coarse): %2 objects\n"
            "Select an object to inspect parent / childCount / areaRatio.\n"
            "Segment ids are local per level." )
            .arg( mHierarchy.level( 0 ).segmentCount() )
            .arg( mHierarchy.levelCount() > 1 ? mHierarchy.level( 1 ).segmentCount() : 0 ) );
}

void RsObiaMainWindow::runHierarchicalSegmentation()
{
    if ( mRasterPath.isEmpty() )
    {
        QMessageBox::information( this, tr( "OBIA" ), tr( "Load a raster first." ) );
        return;
    }

    if ( ToolPathManager::instance().otbToolPath( QStringLiteral( "Segmentation" ) ).isEmpty() )
    {
        QMessageBox::warning(
            this, tr( "OTB required" ),
            tr( "Hierarchical OBIA requires OTB Segmentation CLI.\n"
                "Set SICNU_OTB_PATH or install OTB.\n"
                "No silent teaching fallback for the hierarchy path." ) );
        return;
    }

    auto *kernelSpin = findChild<QSpinBox *>( "kernelSpin" );
    auto *rangeSpin = findChild<QDoubleSpinBox *>( "rangeSpin" );
    auto *minRegionSpin = findChild<QSpinBox *>( "minRegionSpin" );
    const int spatialRadius = kernelSpin ? kernelSpin->value() : 5;
    const double rangeRadius = rangeSpin ? rangeSpin->value() : 15.0;
    const int minRegionSize = minRegionSpin ? minRegionSpin->value() : 100;

    if ( startHierarchyTask( spatialRadius, rangeRadius, minRegionSize ) < 0 )
    {
        QMessageBox::information( this, tr( "OBIA" ),
                                  tr( "An OBIA task is already running." ) );
    }
}

long RsObiaMainWindow::startHierarchyTask( int spatialRadius, double rangeRadius, int minRegionSize,
                                           double watershedThreshold )
{
    if ( isBusy() || mRasterPath.isEmpty() )
        return -1;

    const int generation = ++m_scratchSequence;
    m_pendingHierarchyFinePath = scratchPath( QStringLiteral( "hier_fine_g%1.tif" ).arg( generation ) );
    m_pendingHierarchyCoarsePath = scratchPath( QStringLiteral( "hier_coarse_g%1.tif" ).arg( generation ) );
    m_pendingHierarchyParentsPath = scratchPath( QStringLiteral( "hier_parents_g%1.csv" ).arg( generation ) );

    auto *progress = new QProgressDialog(
        tr( "Building 2-level hierarchy (rs:obia_hierarchy: MeanShift + Watershed)..." ),
        tr( "Cancel" ), 0, 0, this );
    progress->setWindowModality( Qt::WindowModal );
    progress->setMinimumDuration( 0 );
    progress->show();
    pushWaitCursor();
    statusBar()->showMessage( progress->labelText() );

    m_pendingOp = PendingOp::Hierarchy;
    m_pendingProgress = progress;

    const Json::Value params = RsObiaOperatorAdapter::buildHierarchyBuildParams(
        mRasterPath, m_pendingHierarchyFinePath, m_pendingHierarchyCoarsePath,
        m_pendingHierarchyParentsPath,
        spatialRadius, rangeRadius, minRegionSize, watershedThreshold );
    return submitOperatorTask( QStringLiteral( "rs:obia_hierarchy" ), params,
                               tr( "OBIA hierarchical segment" ) );
}

void RsObiaMainWindow::onActiveLevelChanged( int level )
{
    if ( !mHasHierarchy )
        return;
    if ( level == mActiveLevel )
        return;
    setActiveLevelMap( level );
    statusBar()->showMessage( tr( "Viewing level %1 (%2 objects, ids are level-local)" )
                                  .arg( level )
                                  .arg( mSegMap.segmentCount() ),
                              4000 );
}

void RsObiaMainWindow::onClassifyLevelChanged( int level )
{
    if ( level == mClassifyLevel )
        return;

    if ( !confirmTrainingLabelReset( tr( "Switching the classification level" ) ) )
    {
        if ( auto *cs = findChild<QSpinBox *>( "classifyLevelSpin" ) )
        {
            if ( cs->value() != mClassifyLevel )
            {
                const QSignalBlocker blocker( cs );
                cs->setValue( mClassifyLevel );
            }
        }
        statusBar()->showMessage( tr( "Classify level unchanged; training labels kept" ), 4000 );
        return;
    }

    mClassifyLevel = level;
    // Training labels are per classify-level object ids — clear on level switch to avoid id confusion.
    mSegmentLabels.clear();
    updateSegmentTable();
    statusBar()->showMessage(
        tr( "Classify level set to %1 — labels cleared (ids are level-local)" ).arg( level ), 4000 );
}

RsObiaOperatorAdapter::ClassifierOptions RsObiaMainWindow::classifierOptions() const
{
    RsObiaOperatorAdapter::ClassifierOptions opts;
    auto *combo = findChild<QComboBox *>( "classifierCombo" );
    const QString label = combo ? combo->currentText() : QStringLiteral( "NormalBayes" );
    opts.method = RsObiaOperatorAdapter::methodForClassifierLabel( label );
    opts.rfNumTrees = mRfNumTrees;
    opts.rfMaxDepth = mRfMaxDepth;
    opts.rfMinSampleCount = mRfMinSampleCount;
    opts.mlpHiddenLayerSize = mMlpHiddenLayerSize;
    opts.mlpMaxIter = mMlpMaxIter;
    return opts;
}

void RsObiaMainWindow::runClassification()
{
    if ( mSegMap.isEmpty() )
    {
        SICNU_LOG_WARN( SicnuLogTags::OBIA, "Classification requested without segmentation" );
        QMessageBox::information( this, tr( "OBIA" ), tr( "Run segmentation or hierarchy first." ) );
        return;
    }

    // swarm-review APP-R-3: the gate counted LABELED SEGMENTS, not classes —
    // a training set drawn from a single class passed and produced a
    // single-class classifier. Count the distinct class ids instead.
    const QSet<int> labelClasses( mSegmentLabels.values().begin(), mSegmentLabels.values().end() );
    if ( labelClasses.size() < 2 )
    {
        QMessageBox::information( this, tr( "OBIA" ),
                                  tr( "Label segments from at least 2 classes (click assign and/or Import ROI)." ) );
        return;
    }

    if ( isBusy() )
    {
        QMessageBox::information( this, tr( "OBIA" ),
                                  tr( "An OBIA task is already running." ) );
        return;
    }

    const RsObiaOperatorAdapter::ClassifierOptions classifier = classifierOptions();
    QHash<int, QColor> classColors;
    for ( const auto &cd : mClassDefs )
        classColors[cd.id] = cd.color;

    const QString defaultOut = QFileInfo( mRasterPath ).path() + QStringLiteral( "/obia_classified.tif" );
    const QString outputPath = QFileDialog::getSaveFileName(
        this, tr( "Save Classified Raster" ), defaultOut,
        tr( "GeoTIFF (*.tif *.tiff);;All files (*)" ) );
    if ( outputPath.isEmpty() )
        return;

    m_pendingUncertaintyCsv = scratchPath( QStringLiteral( "uncertainty.csv" ) );
    const int clsLevel = currentClassifyLevel();

    Json::Value params;
    QString operatorId;
    if ( mHasHierarchy && mHierarchy.levelCount() > 0 )
    {
        if ( clsLevel < 0 || clsLevel >= mHierarchy.levelCount() )
        {
            QMessageBox::warning( this, tr( "Error" ), tr( "Invalid classify level." ) );
            return;
        }
        operatorId = QStringLiteral( "rs:obia_hierarchy" );
        params = RsObiaOperatorAdapter::buildHierarchyClassifyParams(
            mRasterPath, m_hierarchyFinePath, m_hierarchyCoarsePath, m_hierarchyParentsPath,
            outputPath, clsLevel, mSegmentLabels, classifier, classColors,
            m_pendingUncertaintyCsv );
        m_pendingOp = PendingOp::HierarchyClassify;
    }
    else
    {
        if ( m_segLabelsPath.isEmpty() )
        {
            QMessageBox::warning( this, tr( "Error" ),
                                  tr( "No segment label raster in this session (re-run Segment)." ) );
            return;
        }
        operatorId = QStringLiteral( "rs:obia_classify" );
        params = RsObiaOperatorAdapter::buildFlatClassifyParams(
            mRasterPath, m_segLabelsPath, outputPath, mSegmentLabels, classifier,
            featureSelection(), classColors, m_pendingUncertaintyCsv );
        m_pendingOp = PendingOp::FlatClassify;
    }

    statusBar()->showMessage( tr( "Classifying objects (%1)..." ).arg( operatorId ) );
    pushWaitCursor();

    auto *progress = new QProgressDialog(
        tr( "Classifying objects (%1)..." ).arg( operatorId ), tr( "Cancel" ), 0, 0, this );
    progress->setWindowModality( Qt::WindowModal );
    progress->setMinimumDuration( 0 );
    progress->show();
    m_pendingProgress = progress;

    submitOperatorTask( operatorId, params,
                        tr( "OBIA classify: %1" ).arg( classifier.method ) );
}

void RsObiaMainWindow::importRoiLabels()
{
    if ( mSegMap.isEmpty() )
    {
        QMessageBox::information( this, tr( "Import ROI" ), tr( "Run segmentation or hierarchy first." ) );
        return;
    }
    if ( isBusy() )
    {
        QMessageBox::information( this, tr( "Import ROI" ), tr( "An OBIA task is already running." ) );
        return;
    }

    const int clsLevel = mHasHierarchy ? currentClassifyLevel() : 0;
    const QString labelsPath = levelLabelsPath( clsLevel );
    if ( labelsPath.isEmpty() || !QFileInfo::exists( labelsPath ) )
    {
        QMessageBox::warning( this, tr( "Import ROI" ),
                              tr( "No segment label raster for level %1 (re-run segmentation)." ).arg( clsLevel ) );
        return;
    }

    // When viewing a different level than classify level, switch view for
    // assign feedback BEFORE anything is submitted: the switch itself may
    // dispatch a level-features task, and the single-flight gate must never
    // be overwritten here (single submit per gate).
    if ( mHasHierarchy && mActiveLevel != clsLevel )
    {
        setActiveLevelMap( clsLevel );
        if ( isBusy() )
        {
            QMessageBox::information(
                this, tr( "Import ROI" ),
                tr( "Level %1 features are still being extracted; re-run Import ROI once finished." ).arg( clsLevel ) );
            return;
        }
    }

    const QString path = QFileDialog::getOpenFileName(
        this, tr( "Open training polygons" ), QString(),
        tr( "Vector (*.shp *.gpkg *.geojson);;All files (*)" ) );
    if ( path.isEmpty() )
        return;

    // Safety-first: warn that existing segment labels will be replaced.
    if ( !mSegmentLabels.isEmpty() )
    {
        const auto choice = QMessageBox::question(
            this, tr( "Import ROI" ),
            tr( "Importing new ROIs will replace the %1 currently labeled objects. Continue?" ).arg( mSegmentLabels.size() ),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
        if ( choice != QMessageBox::Yes )
            return;
    }

    m_pendingFeaturesCsv = scratchPath( QStringLiteral( "roi_labels.csv" ) );
    const Json::Value params = RsObiaOperatorAdapter::buildLabelParams(
        mRasterPath, labelsPath, path, /*classField=*/QString(),
        /*minLabelPixels=*/3 /* operator default, ADR 0060 */,
        m_pendingFeaturesCsv );
    m_pendingOp = PendingOp::LabelImport;

    auto *progress = new QProgressDialog(
        tr( "Labeling objects from ROI (rs:obia_label)…" ), tr( "Cancel" ), 0, 0, this );
    progress->setWindowModality( Qt::WindowModal );
    progress->setMinimumDuration( 0 );
    progress->show();
    pushWaitCursor();
    statusBar()->showMessage( progress->labelText() );

    submitOperatorTask( QStringLiteral( "rs:obia_label" ), params, tr( "OBIA ROI labeling" ) );
}

void RsObiaMainWindow::exportResult()
{
    if ( mLastClassRasterPath.isEmpty() || !QFileInfo::exists( mLastClassRasterPath ) )
    {
        QMessageBox::information(
            this, tr( "Export" ),
            tr( "Run Classify first to write a class raster, then Export can polygonize it." ) );
        return;
    }
    if ( isBusy() )
    {
        QMessageBox::information( this, tr( "Export" ), tr( "An OBIA task is already running." ) );
        return;
    }

    const QString vecOut = QFileDialog::getSaveFileName(
        this, tr( "Export class polygons" ),
        QFileInfo( mLastClassRasterPath ).path() + QStringLiteral( "/obia_classes.shp" ),
        tr( "Shapefile (*.shp);;All files (*)" ) );
    if ( vecOut.isEmpty() )
        return;

    const Json::Value params = RsObiaOperatorAdapter::buildPolygonizeParams(
        mLastClassRasterPath, vecOut );
    m_pendingOp = PendingOp::Export;
    submitOperatorTask( QStringLiteral( "gdal:polygonize" ), params, tr( "OBIA export polygons" ) );
}

void RsObiaMainWindow::onSegmentSelected( quint32 segmentId )
{
    auto it = mSegStats.find( segmentId );
    if ( it != mSegStats.end() )
    {
        const int classId = ( mActiveLevel == currentClassifyLevel() )
                              ? mSegmentLabels.value( segmentId, 0 )
                              : 0;
        if ( mHasHierarchy )
        {
            const quint32 parentId = mHierarchy.parentOf( mActiveLevel, segmentId );
            const int childCount = mHierarchy.childCount( mActiveLevel, segmentId );
            const double areaRatio = mHierarchy.areaRatioToParent( mActiveLevel, segmentId );
            mInfoDock->showSegmentInfo( segmentId, it.value(), classId,
                                        mActiveLevel, parentId, childCount, areaRatio );
        }
        else
        {
            mInfoDock->showSegmentInfo( segmentId, it.value(), classId );
        }
    }

    statusBar()->showMessage( tr( "Selected L%1 segment %2 (pixels: %3)" )
                                  .arg( mActiveLevel )
                                  .arg( segmentId )
                                  .arg( mSegMap.pixelCount( segmentId ) ) );
}

void RsObiaMainWindow::onSelectionCleared()
{
    mInfoDock->clearInfo();
    statusBar()->showMessage( tr( "Ready" ) );
}

void RsObiaMainWindow::onAssignClass()
{
    // Click-assign operates on classify level objects
    if ( mHasHierarchy && mActiveLevel != currentClassifyLevel() )
    {
        QMessageBox::information(
            this, tr( "OBIA" ),
            tr( "Switch View L to the classify level (%1) before assigning labels, "
                "or change Cls L to the active view level." )
                .arg( currentClassifyLevel() ) );
        return;
    }

    if ( mSelectTool && mSelectTool->selectedSegmentId() != 0 )
    {
        quint32 segId = mSelectTool->selectedSegmentId();
        const bool overwritten = mSegmentLabels.contains( segId )
                                 && mSegmentLabels.value( segId ) != mCurrentClassId;
        mSegmentLabels[segId] = mCurrentClassId; // last write wins
        // Incremental update avoids a full model reset on 100k+ segments (O2)
        const RsSegmentTableModel *model = segmentModelOf( mSegmentTable );
        if ( model && model->rowCount() == mSegMap.segmentCount() )
            updateSegmentTableRow( segId );
        else
            updateSegmentTable();

        auto it = mSegStats.find( segId );
        if ( it != mSegStats.end() )
        {
            if ( mHasHierarchy )
            {
                mInfoDock->showSegmentInfo(
                    segId, it.value(), mCurrentClassId, mActiveLevel,
                    mHierarchy.parentOf( mActiveLevel, segId ),
                    mHierarchy.childCount( mActiveLevel, segId ),
                    mHierarchy.areaRatioToParent( mActiveLevel, segId ) );
            }
            else
            {
                mInfoDock->showSegmentInfo( segId, it.value(), mCurrentClassId );
            }
        }

        statusBar()->showMessage(
            overwritten
                ? tr( "Segment %1 → Class %2 (overwrote previous label)" ).arg( segId ).arg( mCurrentClassId )
                : tr( "Segment %1 → Class %2" ).arg( segId ).arg( mCurrentClassId ),
            3000 );
    }
    else
    {
        QMessageBox::information( this, tr( "OBIA" ), tr( "Click a segment on the map first." ) );
    }
}

void RsObiaMainWindow::rebuildClassTable()
{
    mClassTable->setRowCount( mClassDefs.size() );
    for ( int i = 0; i < mClassDefs.size(); ++i )
    {
        auto *idItem = new QTableWidgetItem( QString::number( mClassDefs[i].id ) );
        idItem->setFlags( idItem->flags() & ~Qt::ItemIsEditable );
        mClassTable->setItem( i, 0, idItem );
        auto *nameItem = new QTableWidgetItem( mClassDefs[i].name );
        nameItem->setFlags( nameItem->flags() & ~Qt::ItemIsEditable );
        mClassTable->setItem( i, 1, nameItem );
        auto *colorItem = new QTableWidgetItem;
        colorItem->setFlags( colorItem->flags() & ~Qt::ItemIsEditable );
        colorItem->setBackground( mClassDefs[i].color );
        mClassTable->setItem( i, 2, colorItem );
    }
}

void RsObiaMainWindow::onClassTableContextMenu( const QPoint &pos )
{
    const int row = mClassTable->rowAt( pos.y() );
    QMenu menu( this );

    QAction *editNameAct = menu.addAction( tr( "Edit Name..." ) );
    editNameAct->setToolTip( tr( "Changes the display name of this class." ) );
    editNameAct->setEnabled( row >= 0 && row < mClassDefs.size() );

    QAction *editColorAct = menu.addAction( tr( "Change Color..." ) );
    editColorAct->setToolTip( tr( "Opens the color palette to pick a new class color." ) );
    editColorAct->setEnabled( row >= 0 && row < mClassDefs.size() );

    menu.addSeparator();

    QAction *insertAct = menu.addAction( tr( "Insert Class After This..." ) );
    insertAct->setToolTip( tr( "Appends a new class (ID automatically set to the current maximum + 1)." ) );
    insertAct->setEnabled( row >= 0 );

    QAction *deleteAct = menu.addAction( tr( "Delete Class..." ) );
    deleteAct->setToolTip( tr( "Deletes this class (a confirmation pops up). Object labels already assigned are not cleared automatically." ) );
    deleteAct->setEnabled( row >= 0 && row < mClassDefs.size() && mClassDefs.size() > 1 );

    menu.addSeparator();
    QAction *copyIdAct = menu.addAction( tr( "Copy Class ID" ) );
    copyIdAct->setToolTip( tr( "Copies this class's ID to the clipboard." ) );
    copyIdAct->setEnabled( row >= 0 && row < mClassDefs.size() );

    QAction *chosen = menu.exec( mClassTable->viewport()->mapToGlobal( pos ) );
    if ( !chosen )
        return;

    if ( chosen == editNameAct && row >= 0 && row < mClassDefs.size() )
    {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr( "Edit Class Name" ), tr( "Name:" ), QLineEdit::Normal,
            mClassDefs[row].name, &ok );
        if ( ok && !name.trimmed().isEmpty() )
        {
            mClassDefs[row].name = name.trimmed();
            mClassTable->item( row, 1 )->setText( mClassDefs[row].name );
            statusBar()->showMessage( tr( "Class %1 renamed to '%2'" )
                                          .arg( mClassDefs[row].id )
                                          .arg( mClassDefs[row].name ), 3000 );
        }
    }
    else if ( chosen == editColorAct && row >= 0 && row < mClassDefs.size() )
    {
        const QColor c = QColorDialog::getColor( mClassDefs[row].color, this, tr( "Choose Class Color" ) );
        if ( c.isValid() )
        {
            mClassDefs[row].color = c;
            mClassTable->item( row, 2 )->setBackground( c );
            statusBar()->showMessage( tr( "Class %1 color updated" ).arg( mClassDefs[row].id ), 3000 );
        }
    }
    else if ( chosen == insertAct && row >= 0 )
    {
        bool ok = false;
        const QString name = QInputDialog::getText(
            this, tr( "New Class Name" ), tr( "Name:" ), QLineEdit::Normal,
            tr( "New class" ), &ok );
        if ( !ok || name.trimmed().isEmpty() )
            return;
        int maxId = 0;
        for ( const ClassDef &cd : mClassDefs )
            maxId = std::max( maxId, cd.id );
        const int newId = maxId + 1;
        // Insert right after the current row in the definition vector.
        mClassDefs.insert( row + 1, ClassDef{ newId, name.trimmed(), QColor::fromHsv( ( newId * 67 ) % 360, 200, 220 ) } );
        rebuildClassTable();
        statusBar()->showMessage( tr( "Inserted class %1 '%2'" ).arg( newId ).arg( name.trimmed() ), 3000 );
    }
    else if ( chosen == deleteAct && row >= 0 && row < mClassDefs.size() && mClassDefs.size() > 1 )
    {
        const ClassDef cd = mClassDefs[row];
        // Safety-first: default button is No.
        const auto choice = QMessageBox::question(
            this, tr( "Delete Class" ),
            tr( "Delete class %1 '%2'?\nObject labels already assigned to this class are not cleared automatically and can be reassigned." )
                .arg( cd.id )
                .arg( cd.name ),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
        if ( choice != QMessageBox::Yes )
            return;
        mClassDefs.removeAt( row );
        if ( mCurrentClassId == cd.id )
            mCurrentClassId = mClassDefs.isEmpty() ? 0 : mClassDefs.first().id;
        rebuildClassTable();
        statusBar()->showMessage( tr( "Deleted class %1" ).arg( cd.id ), 3000 );
    }
    else if ( chosen == copyIdAct && row >= 0 && row < mClassDefs.size() )
    {
        if ( QClipboard *cb = QGuiApplication::clipboard() )
            cb->setText( QString::number( mClassDefs[row].id ) );
    }
}

void RsObiaMainWindow::onSegmentTableContextMenu( const QPoint &pos )
{
    const int row = mSegmentTable->rowAt( pos.y() );
    QMenu menu( this );

    const RsSegmentTableModel *model = segmentModelOf( mSegmentTable );
    const int tableRows = model ? model->rowCount() : 0;
    const bool hasData = tableRows > 0;
    const bool canAssign = hasData && row >= 0 && row < tableRows;

    QAction *assignAct = menu.addAction( tr( "Assign Current Class" ) );
    assignAct->setToolTip( tr( "Assigns the currently selected class (selected row in the Classes table) to this object." ) );
    assignAct->setEnabled( canAssign );

    QAction *infoAct = menu.addAction( tr( "View Object Info" ) );
    infoAct->setToolTip( tr( "Shows the object's shape/spectral/hierarchy statistics in the info panel below." ) );
    infoAct->setEnabled( canAssign );

    menu.addSeparator();
    QAction *copyIdAct = menu.addAction( tr( "Copy Object ID" ) );
    copyIdAct->setToolTip( tr( "Copies this object's ID to the clipboard." ) );
    copyIdAct->setEnabled( canAssign );

    if ( !hasData )
    {
        auto *hint = menu.addAction( tr( "(objects become available after segmentation)" ) );
        hint->setEnabled( false );
    }

    QAction *chosen = menu.exec( mSegmentTable->viewport()->mapToGlobal( pos ) );
    if ( !chosen || !canAssign )
        return;

    const quint32 segId = model ? model->segmentIdAt( row ) : 0;
    if ( segId == 0 )
        return;

    if ( chosen == assignAct )
    {
        // Mirror onAssignClass semantics (level-bound labels).
        if ( mHasHierarchy && mActiveLevel != currentClassifyLevel() )
        {
            QMessageBox::information(
                this, tr( "OBIA" ),
                tr( "Switch View L to the classification level (%1) before assigning labels, or make Cls L the current view level." )
                    .arg( currentClassifyLevel() ) );
            return;
        }
        mSegmentLabels[segId] = mCurrentClassId;
        if ( model && model->rowCount() == mSegMap.segmentCount() )
            updateSegmentTableRow( segId );
        else
            updateSegmentTable();
        statusBar()->showMessage( tr( "Object %1 → class %2" ).arg( segId ).arg( mCurrentClassId ), 3000 );
    }
    else if ( chosen == infoAct )
    {
        onSegmentSelected( segId );
    }
    else if ( chosen == copyIdAct )
    {
        if ( QClipboard *cb = QGuiApplication::clipboard() )
            cb->setText( QString::number( segId ) );
    }
}

// ---------------------------------------------------------------------------
// UI updates
// ---------------------------------------------------------------------------

void RsObiaMainWindow::updateSegmentTable()
{
    if ( !mSegmentTable )
        return;
    RsSegmentTableModel *model = segmentModelOf( mSegmentTable );
    if ( !model )
        return;

    QVector<quint32> segIds = mSegMap.uniqueLabels().values();
    std::sort( segIds.begin(), segIds.end() );
    // Labels are level-local and bind to classify level only — never show
    // classify-level class against a different view level's segment ids.
    const bool labelsApplyToView =
        !mHasHierarchy || ( mActiveLevel == currentClassifyLevel() );

    mSegmentTable->setUpdatesEnabled( false );
    model->resetSegments( std::move( segIds ), &mSegMap, &mSegmentLabels, labelsApplyToView );
    mSegmentTable->setUpdatesEnabled( true );
}

void RsObiaMainWindow::updateSegmentTableRow( quint32 segId )
{
    RsSegmentTableModel *model = segmentModelOf( mSegmentTable );
    if ( !model )
        return;
    const bool labelsApplyToView = !mHasHierarchy || ( mActiveLevel == currentClassifyLevel() );
    if ( !model->refreshClass( segId, labelsApplyToView ) )
    {
        // Row not found (e.g. new segment after hierarchy switch) — full rebuild fallback
        updateSegmentTable();
    }
}

void RsObiaMainWindow::updateStatusLabel()
{
    if ( !statusBar() )
        return;

    if ( mSegMap.isEmpty() )
        statusBar()->showMessage( tr( "Ready — Load a raster to begin" ) );
    else if ( mHasHierarchy )
        statusBar()->showMessage(
            tr( "Hierarchy L%1/%2 | %3 objects | %4 labeled | classify L%5" )
                .arg( mActiveLevel )
                .arg( mHierarchy.levelCount() - 1 )
                .arg( mSegMap.segmentCount() )
                .arg( mSegmentLabels.size() )
                .arg( currentClassifyLevel() ) );
    else
        statusBar()->showMessage( tr( "%1 segments | %2 labeled" )
                                      .arg( mSegMap.segmentCount() )
                                      .arg( mSegmentLabels.size() ) );
}

void RsObiaMainWindow::showClassifierConfigDialog()
{
    auto *combo = findChild<QComboBox *>( "classifierCombo" );
    QString algoName = combo ? combo->currentText() : QStringLiteral( "RandomForest" );

    bool ok = false;
    if ( algoName.contains( "MLP", Qt::CaseInsensitive ) || algoName.contains( "Neural", Qt::CaseInsensitive ) )
    {
        int hiddenSize = QInputDialog::getInt(
            this, tr( "MLP Config" ), tr( "Hidden Layer Neuron Count (mlpHiddenLayerSize):" ),
            mMlpHiddenLayerSize, 2, 512, 4, &ok );
        if ( ok )
        {
            mMlpHiddenLayerSize = hiddenSize;
            int maxIter = QInputDialog::getInt(
                this, tr( "MLP Config" ), tr( "Maximum Iterations (mlpMaxIter):" ),
                mMlpMaxIter, 10, 10000, 50, &ok );
            if ( ok )
                mMlpMaxIter = maxIter;
        }
    }
    else if ( algoName.contains( "RandomForest", Qt::CaseInsensitive ) || algoName.contains( "RF", Qt::CaseInsensitive ) )
    {
        int numTrees = QInputDialog::getInt(
            this, tr( "RandomForest Config" ), tr( "Number of Decision Trees (rfNumTrees):" ),
            mRfNumTrees, 10, 1000, 10, &ok );
        if ( ok )
        {
            mRfNumTrees = numTrees;
            int maxDepth = QInputDialog::getInt(
                this, tr( "RandomForest Config" ), tr( "Max Tree Depth (rfMaxDepth):" ),
                mRfMaxDepth, 2, 100, 1, &ok );
            if ( ok )
            {
                mRfMaxDepth = maxDepth;
                int minSamples = QInputDialog::getInt(
                    this, tr( "RandomForest Config" ), tr( "Min Sample Count per Node (rfMinSampleCount):" ),
                    mRfMinSampleCount, 1, 100, 1, &ok );
                if ( ok )
                    mRfMinSampleCount = minSamples;
            }
        }
    }
    else
    {
        QMessageBox::information(
            this, tr( "Classifier Config" ),
            tr( "No configurable hyperparameters for selected classifier backend." ) );
    }
}

void RsObiaMainWindow::runHierarchyConsolidation()
{
    if ( !mHasHierarchy || mHierarchy.levelCount() <= 1 )
    {
        QMessageBox::information(
            this, tr( "Hierarchy Consolidation" ),
            tr( "Hierarchy consolidation requires a multi-level RsObjectHierarchy structure." ) );
        return;
    }

    QStringList options = { tr( "Bottom-Up Majority Vote (parent decided by child majority)" ),
                            tr( "Area-Weighted Vote (parent decided by child pixel area)" ),
                            tr( "Top-Down Inheritance (parent class inherited directly)" ) };
    bool ok = false;
    QString choice = QInputDialog::getItem(
        this, tr( "Hierarchy Class Consolidator" ),
        tr( "Select Consolidation Strategy:" ), options, 0, false, &ok );
    if ( !ok )
        return;

    // UI-16-F05: resolve the strategy by the chosen row's POSITION in the
    // same list the dialog rendered — matching translated display strings
    // silently fell through to BottomUp whenever the translation/format
    // drifted. An out-of-range index is a cancelled/unknown choice.
    RsConsolidationMode mode = RsConsolidationMode::BottomUpMajorityVote;
    const int chosenIndex = options.indexOf( choice );
    if ( chosenIndex == 1 )
        mode = RsConsolidationMode::ProbabilityWeightedVote;
    else if ( chosenIndex == 2 )
        mode = RsConsolidationMode::TopDownInheritance;
    else if ( chosenIndex < 0 )
        return;

    QMap<int, QMap<quint32, int>> levelClasses;
    levelClasses[mClassifyLevel] = mSegmentLabels;

    // Interactive-only map operation (no operator equivalent yet — see ADR
    // 0126 "remaining debt"); operates on session label maps, no raster I/O.
    auto consolidated = RsHierarchyClassConsolidator::consolidate( mHierarchy, levelClasses, mode );

    // This window stores and displays labels for the classify level only, so
    // the consolidator's results for other levels have no consumer. The old
    // code discarded them and still announced "updated across hierarchy
    // levels", which was false (F-S-app-obia-01-02). Apply the classify-level
    // map and report what actually changed.
    const auto classifyIt = consolidated.constFind( mClassifyLevel );
    const bool classifyChanged = classifyIt != consolidated.constEnd()
                                 && classifyIt.value() != mSegmentLabels;
    if ( classifyChanged )
    {
        mSegmentLabels = classifyIt.value();
        updateSegmentTable();
        updateStatusLabel();
    }

    int otherLevelsWithLabels = 0;
    for ( auto it = consolidated.constBegin(); it != consolidated.constEnd(); ++it )
    {
        if ( it.key() != mClassifyLevel && !it.value().isEmpty() )
            ++otherLevelsWithLabels;
    }

    if ( !classifyChanged )
    {
        QMessageBox::information(
            this, tr( "Hierarchy Consolidation" ),
            otherLevelsWithLabels > 0
                ? tr( "No visible change: consolidation produced labels for %1 other hierarchy level(s), but this window stores and displays labels for the classify level (L%2) only." )
                      .arg( otherLevelsWithLabels )
                      .arg( mClassifyLevel )
                : tr( "No visible change: consolidation produced no new labels. Classify the active level first or choose another strategy." ) );
        return;
    }

    QMessageBox::information(
        this, tr( "Hierarchy Consolidation" ),
        tr( "Class labels updated at the classify level (L%1)." ).arg( mClassifyLevel ) );
}

void RsObiaMainWindow::onUncertaintySegmentDoubleClicked( int row, int )
{
    if ( !mUncertaintyTable || row < 0 || row >= mUncertaintyTable->rowCount() )
        return;

    auto *item = mUncertaintyTable->item( row, 0 );
    if ( !item )
        return;

    bool ok = false;
    quint32 segId = item->text().toUInt( &ok );
    if ( ok && segId > 0 )
    {
        onSegmentSelected( segId );
    }
}

RsFeatureSelection RsObiaMainWindow::featureSelection() const
{
    RsFeatureSelection sel;
    if ( !mFeatureTree )
        return sel;

    QList<QTreeWidgetItem *> items;
    for ( int i = 0; i < mFeatureTree->topLevelItemCount(); ++i )
    {
        auto *parent = mFeatureTree->topLevelItem( i );
        for ( int j = 0; j < parent->childCount(); ++j )
            items.append( parent->child( j ) );
    }

    for ( auto *item : items )
    {
        const QString key = item->data( 0, Qt::UserRole ).toString();
        const bool checked = ( item->checkState( 0 ) == Qt::Checked );
        if ( key == "mean" ) sel.useMean = checked;
        else if ( key == "stddev" ) sel.useStdDev = checked;
        else if ( key == "min" ) sel.useMin = checked;
        else if ( key == "max" ) sel.useMax = checked;
        else if ( key == "contrast" ) sel.useGlcmContrast = checked;
        else if ( key == "correlation" ) sel.useGlcmCorrelation = checked;
        else if ( key == "energy" ) sel.useGlcmEnergy = checked;
        else if ( key == "homogeneity" ) sel.useGlcmHomogeneity = checked;
        else if ( key == "area" ) sel.useArea = checked;
        else if ( key == "perimeter" ) sel.usePerimeter = checked;
        else if ( key == "shapeIndex" ) sel.useShapeIndex = checked;
        else if ( key == "compactness" ) sel.useCompactness = checked;
        else if ( key == "rectangularity" ) sel.useRectangularity = checked;
        else if ( key == "aspectRatio" ) sel.useAspectRatio = checked;
    }
    return sel;
}

void RsObiaMainWindow::populateUncertaintyTable( const QMap<quint32, double> &uncertainties,
                                                 const QMap<quint32, int> &classes )
{
    if ( !mUncertaintyTable || !mUncertaintyDock )
        return;

    struct Candidate
    {
        quint32 segId;
        double entropy;
        int predictedClass;
    };
    QList<Candidate> candidates;
    candidates.reserve( uncertainties.size() );
    for ( auto it = uncertainties.constBegin(); it != uncertainties.constEnd(); ++it )
    {
        const quint32 segId = it.key();
        const double entropy = it.value();
        const int predClass = classes.value( segId, 0 );
        candidates.append( { segId, entropy, predClass } );
    }

    std::sort( candidates.begin(), candidates.end(), []( const Candidate &a, const Candidate &b ) {
        return a.entropy > b.entropy;
    } );

    // Cap to top 100 candidates to keep UI responsive on 100k+ segments (O2)
    constexpr int kMaxUncertaintyRows = 100;
    const int rows = std::min<int>( candidates.size(), kMaxUncertaintyRows );
    mUncertaintyTable->setRowCount( rows );
    for ( int i = 0; i < rows; ++i )
    {
        const Candidate &c = candidates[i];
        auto *idItem = new QTableWidgetItem( QString::number( c.segId ) );
        auto *entropyItem = new QTableWidgetItem( QString::number( c.entropy, 'f', 4 ) );
        auto *classItem = new QTableWidgetItem( c.predictedClass > 0 ? QString::number( c.predictedClass ) : tr( "-" ) );

        mUncertaintyTable->setItem( i, 0, idItem );
        mUncertaintyTable->setItem( i, 1, entropyItem );
        mUncertaintyTable->setItem( i, 2, classItem );
    }

    if ( !candidates.isEmpty() )
        mUncertaintyDock->show();
}
