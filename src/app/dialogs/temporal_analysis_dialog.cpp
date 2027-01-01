// src/app/dialogs/temporal_analysis_dialog.cpp
#include "temporal_analysis_dialog.h"

#include "dialog_help_catalog.h"
#include "dialog_utils.h"

#include "processing/algorithms/temporal/spatiotemporal_contracts.h"
#include "operators/algorithms/temporal/temporal_collection.h"
#include "data/raster/gdal_grid_compat.h"
#include "data/raster_grid_compat.h"
#include "operators/algorithms/temporal/temporal_preflight.h"
#include "operators/algorithms/temporal/temporal_workspace.h"
#include "data/data_manager.h"
#include "data/raster/gdal_dataset_wrapper.h"

#include <QDateTime>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <QtConcurrent>

#include <algorithm>
#include <functional>
#include <vector>

namespace
{

struct AlgorithmEntry
{
    const char *id;
    const char *label;
};

const AlgorithmEntry kAlgorithms[] = {
    { "rs:temporal_summary", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Time series statistics (mean / min-max / std dev / count)" ) },
    { "rs:temporal_composite", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Temporal compositing (best pixel / mean / median)" ) },
    { "rs:temporal_index_series", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Index time series (per-date NDVI/EVI/... stack)" ) },
    { "rs:temporal_trend", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Linear trend (slope / intercept / R²)" ) },
    { "rs:temporal_anomaly", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Time series anomalies (z-score / difference)" ) },
    { "rs:temporal_extract_series", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Point/ROI time series extraction (CSV)" ) },
    { "rs:temporal_seasonal_breaks", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Seasonal-component breaks with attribution (+ optional CI)" ) },
    { "rs:temporal_model_select", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Model selection (harmonic order / breaks by AICc / BIC / CV)" ) },
    { "rs:temporal_phenology_multi", QT_TRANSLATE_NOOP( "TemporalAnalysisDialog", "Phenology 2.0 (automatic cycles, cross-year, quality flags)" ) },
};

enum SceneColumns
{
    ColPath = 0,
    ColTime,
    ColPlatform,
    ColModality,
    ColStatus,
    ColCount
};

struct SceneStatusInput
{
    QString path;
    QString timeText;
};

// Same open/compare as the old GUI-thread loop. Strings are produced here so
// the caller thread only paints them. Row 0 is the grid reference; a failed
// open of that row leaves every later scene as "Grid unknown".
QStringList sceneStatusTexts( const std::vector<SceneStatusInput> &inputs )
{
  QStringList texts;
  texts.reserve( static_cast<int>( inputs.size() ) );
  int refW = 0;
  int refH = 0;
  GdalDatasetWrapper refDsHolder;
  const GdalDatasetWrapper *refDs = nullptr;
  for ( int row = 0; row < static_cast<int>( inputs.size() ); ++row )
  {
    GdalDatasetWrapper ds;
    if ( !ds.open( inputs[static_cast<size_t>( row )].path ) )
    {
      texts << TemporalAnalysisDialog::tr( "Cannot Open" );
      continue;
    }
    if ( row == 0 )
    {
      refW = ds.width();
      refH = ds.height();
      if ( refDsHolder.open( inputs[static_cast<size_t>( row )].path ) )
        refDs = &refDsHolder;
    }
    if ( !refDs )
    {
      texts << TemporalAnalysisDialog::tr( "Grid unknown" );
      continue;
    }
    QStringList status;
    const sicnu::data::RasterGrid grid = sicnu::processing::gridFromDataset( ds );
    const sicnu::data::RasterGrid refGrid = sicnu::processing::gridFromDataset( *refDs );
    const bool gridOk = ds.width() == refW && ds.height() == refH &&
                        sicnu::data::compareGrids( refGrid, grid ).compatible();
    status << ( gridOk ? TemporalAnalysisDialog::tr( "Grids consistent" )
                       : TemporalAnalysisDialog::tr( "Grids inconsistent" ) );
    if ( inputs[static_cast<size_t>( row )].timeText.isEmpty() )
      status << TemporalAnalysisDialog::tr( "Missing time" );
    bool hasQa = false;
    for ( int b = 1; b <= ds.bandCount() && !hasQa; ++b )
    {
      const QString role = ds.bandMetadataItem( b, "SICNU_BAND_ROLE" );
      if ( role == QLatin1String( "qa" ) || role == QLatin1String( "scene_classification" ) )
        hasQa = true;
    }
    if ( hasQa )
      status << TemporalAnalysisDialog::tr( "QA✓" );
    texts << status.join( QStringLiteral( " · " ) );
  }
  return texts;
}

} // namespace

TemporalAnalysisDialog::TemporalAnalysisDialog( QWidget *parent )
  : RasterProcessingDialogBase( parent )
{
  setWindowTitle( dialogTitle() );
  setupUi();
}

void TemporalAnalysisDialog::setupUi()
{
  auto *mainLayout = SicnuUi::makeDialogRootLayout( this );
  setupHelpBanner( mainLayout );

  // ---- input scenes ----
  QGroupBox *inputGroup = setupInputGroup( mainLayout, tr( "Epoch Scenes" ) );
  inputGroup->setToolTip( tr( "Multitemporal raster list. Times are parsed from product metadata / file names and can be edited; sorted by time before running." ) );
  auto *groupLayout = static_cast<QVBoxLayout *>( inputGroup->layout() );

  m_sceneTable = new QTableWidget( 0, ColCount, inputGroup );
  m_sceneTable->setObjectName( QStringLiteral( "temporalSceneTable" ) );
  m_sceneTable->setHorizontalHeaderLabels( { tr( "Files" ), tr( "Time (ISO)" ), tr( "Platform" ), tr( "Modality" ), tr( "Status" ) } );
  m_sceneTable->horizontalHeader()->setSectionResizeMode( ColPath, QHeaderView::Interactive );
  m_sceneTable->horizontalHeader()->resizeSection( ColPath, 180 );
  m_sceneTable->horizontalHeader()->setSectionResizeMode( ColTime, QHeaderView::ResizeToContents );
  m_sceneTable->horizontalHeader()->setSectionResizeMode( ColPlatform, QHeaderView::ResizeToContents );
  m_sceneTable->horizontalHeader()->setSectionResizeMode( ColModality, QHeaderView::ResizeToContents );
  m_sceneTable->horizontalHeader()->setSectionResizeMode( ColStatus, QHeaderView::ResizeToContents );
  m_sceneTable->setMinimumHeight( 160 );
  m_sceneTable->setAlternatingRowColors( true );
  SicnuDialogHelp::tip( m_sceneTable, tr( "Epoch list: the time column is editable (YYYY-MM-DD or a full timestamp); the status column shows grid consistency and QA bands." ) );
  groupLayout->addWidget( m_sceneTable );

  auto *btnRow = new QVBoxLayout();
  btnRow->setSpacing( 8 );
  auto *addBtn = new QPushButton( tr( "Add Epochs..." ), inputGroup );
  SicnuUi::markSecondary( addBtn );
  SicnuDialogHelp::tip( addBtn, tr( "Adds one or more epoch raster files (acquisition times parsed automatically)." ) );
  connect( addBtn, &QPushButton::clicked, this, &TemporalAnalysisDialog::addScenes );
  btnRow->addWidget( addBtn );

  auto *removeBtn = new QPushButton( tr( "Remove Selected" ), inputGroup );
  SicnuUi::markSecondary( removeBtn );
  SicnuDialogHelp::tip( removeBtn, tr( "Removes the selected rasters from the epoch list." ) );
  connect( removeBtn, &QPushButton::clicked, this, &TemporalAnalysisDialog::removeSelectedScenes );
  btnRow->addWidget( removeBtn );

  auto *preflightBtn = new QPushButton( tr( "Precheck" ), inputGroup );
  SicnuDialogHelp::tip( preflightBtn,
                        tr( "Runs time / grid / band-role / radiometric consistency checks without any computation." ) );
  connect( preflightBtn, &QPushButton::clicked, this, &TemporalAnalysisDialog::runPreflight );
  btnRow->addWidget( preflightBtn );
  groupLayout->addLayout( btnRow );

  auto *filterRow = SicnuUi::makeFormLayout();
  filterRow->setContentsMargins( 0, 0, 0, 0 );
  m_filterEdit = new QLineEdit( inputGroup );
  m_filterEdit->setObjectName( QStringLiteral( "temporalFilterEdit" ) );
  m_filterEdit->setPlaceholderText( tr( "e.g. 2025-04 (filters the display by the time column; does not affect computation)" ) );
  SicnuDialogHelp::tip( m_filterEdit, tr( "Filters the list display only; all non-removed epochs take part in the computation." ) );
  connect( m_filterEdit, &QLineEdit::textChanged, this, &TemporalAnalysisDialog::filterChanged );
  filterRow->addRow( tr( "Date filter:" ), m_filterEdit );
  groupLayout->addLayout( filterRow );

  m_preflightLabel = SicnuUi::makeHintLabel( inputGroup, tr( "Not prechecked yet: press 'Precheck' to verify time / grid / radiometric consistency." ) );
  groupLayout->addWidget( m_preflightLabel );

  // ---- algorithm + parameters ----
  QGroupBox *paramGroup = setupParamGroup( mainLayout, tr( "Analysis and Parameters" ) );
  auto *paramLayout = static_cast<QVBoxLayout *>( paramGroup->layout() );

  auto *algRow = SicnuUi::makeFormLayout();
  algRow->setContentsMargins( 0, 0, 0, 0 );
  m_algorithmCombo = new QComboBox( paramGroup );
  m_algorithmCombo->setObjectName( QStringLiteral( "temporalAlgorithmCombo" ) );
  for ( const auto &entry : kAlgorithms )
    m_algorithmCombo->addItem( tr( entry.label ), QString::fromLatin1( entry.id ) );
  SicnuDialogHelp::tip( m_algorithmCombo, tr( "Time series analysis algorithms (executed via the processing registry; reusable in the toolbox / Agent)." ) );
  connect( m_algorithmCombo, &QComboBox::currentIndexChanged, this, &TemporalAnalysisDialog::algorithmChanged );
  algRow->addRow( tr( "Analysis:" ), m_algorithmCombo );
  m_bandRoleCombo = new QComboBox( paramGroup );
  m_bandRoleCombo->setObjectName( QStringLiteral( "temporalBandRoleCombo" ) );
  m_bandRoleCombo->addItem( tr( "Band 1" ), QString() );
  m_bandRoleCombo->addItem( QStringLiteral( "blue" ), QStringLiteral( "blue" ) );
  m_bandRoleCombo->addItem( QStringLiteral( "green" ), QStringLiteral( "green" ) );
  m_bandRoleCombo->addItem( QStringLiteral( "red" ), QStringLiteral( "red" ) );
  m_bandRoleCombo->addItem( QStringLiteral( "red_edge" ), QStringLiteral( "red_edge" ) );
  m_bandRoleCombo->addItem( QStringLiteral( "nir" ), QStringLiteral( "nir" ) );
  m_bandRoleCombo->addItem( QStringLiteral( "swir1" ), QStringLiteral( "swir1" ) );
  m_bandRoleCombo->addItem( QStringLiteral( "swir2" ), QStringLiteral( "swir2" ) );
  SicnuDialogHelp::tip( m_bandRoleCombo, tr( "Analysis bands are resolved by semantic role (metadata first; falls back to the conventional order with a warning when absent)." ) );
  algRow->addRow( tr( "Band roles:" ), m_bandRoleCombo );
  paramLayout->addLayout( algRow );

  // per-algorithm parameter pages
  m_paramStack = new QStackedWidget( paramGroup );
  m_paramStack->setObjectName( QStringLiteral( "temporalParamStack" ) );

  // page: summary
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    lay->addRow( SicnuUi::makeHintLabel(
      page, tr( "Output bands: count / valid_count / mean / min / max / stddev. When median is ticked, tile size shrinks automatically to fit the memory budget (exact values, not approximate)." ) ) );
    m_medianCheck = new QCheckBox( tr( "Includes median" ), page );
    m_medianCheck->setObjectName( QStringLiteral( "temporalMedianCheck" ) );
    SicnuDialogHelp::tip( m_medianCheck, tr( "Exact per-pixel median; tile size shrinks automatically for long series to respect the memory budget." ) );
    lay->addRow( SicnuUi::makeToolCheckRow( m_medianCheck ) );
    m_paramStack->addWidget( page );
  }
  // page: composite
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    m_compositeMethodCombo = new QComboBox( page );
    m_compositeMethodCombo->setObjectName( QStringLiteral( "temporalCompositeMethod" ) );
    m_compositeMethodCombo->addItem( tr( "Best Pixel" ), QStringLiteral( "best_pixel" ) );
    m_compositeMethodCombo->addItem( tr( "Mean" ), QStringLiteral( "mean" ) );
    m_compositeMethodCombo->addItem( tr( "Median" ), QStringLiteral( "median" ) );
    SicnuDialogHelp::tip( m_compositeMethodCombo,
                          tr( "Best pixel: highest quality score among valid observations (ties broken by closeness to the target date, then by the earlier epoch);"
                              "The output includes valid-observation count and quality score bands." ) );
    lay->addRow( tr( "Method:" ), m_compositeMethodCombo );
    m_periodCombo = new QComboBox( page );
    m_periodCombo->setObjectName( QStringLiteral( "temporalPeriodCombo" ) );
    m_periodCombo->addItem( tr( "All" ), QStringLiteral( "all" ) );
    m_periodCombo->addItem( tr( "Monthly" ), QStringLiteral( "month" ) );
    m_periodCombo->addItem( tr( "Seasonally" ), QStringLiteral( "quarter" ) );
    m_periodCombo->addItem( tr( "Season" ), QStringLiteral( "season" ) );
    m_periodCombo->addItem( tr( "Yearly" ), QStringLiteral( "year" ) );
    SicnuDialogHelp::tip( m_periodCombo, tr( "When grouped by period, one file is written per period (suffix = start date)." ) );
    lay->addRow( tr( "Period:" ), m_periodCombo );
    m_paramStack->addWidget( page );
  }
  // page: index series
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    m_indexCombo = new QComboBox( page );
    m_indexCombo->setObjectName( QStringLiteral( "temporalIndexCombo" ) );
    for ( const char *idx : { "NDVI", "EVI", "SAVI", "NDWI", "NDBI", "MNDWI", "NBR", "NDRE", "NDSI", "NDTI" } )
      m_indexCombo->addItem( QString::fromLatin1( idx ), QString::fromLatin1( idx ) );
    SicnuDialogHelp::tip( m_indexCombo,
                          tr( "Same kernel as the single-scene spectral index; output is a stack with one band per date (acquisition-time metadata preserved)." ) );
    lay->addRow( tr( "Index:" ), m_indexCombo );
    m_paramStack->addWidget( page );
  }
  // page: trend
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    lay->addRow( SicnuUi::makeHintLabel(
      page, tr( "Outputs: slope (per day) / intercept / R² / n / RMSE. The regression uses real acquisition-time intervals; slope × 365.25 = annual change rate." ) ) );
    m_paramStack->addWidget( page );
  }
  // page: anomaly
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    m_anomalyMethodCombo = new QComboBox( page );
    m_anomalyMethodCombo->setObjectName( QStringLiteral( "temporalAnomalyMethod" ) );
    m_anomalyMethodCombo->addItem( tr( "z-score" ), QStringLiteral( "zscore" ) );
    m_anomalyMethodCombo->addItem( tr( "Difference from baseline mean" ), QStringLiteral( "difference" ) );
    SicnuDialogHelp::tip( m_anomalyMethodCombo,
                          tr( "The baseline defaults to all epochs except the target; narrow it with the baseline_start/end parameters." ) );
    lay->addRow( tr( "Method:" ), m_anomalyMethodCombo );
    m_paramStack->addWidget( page );
  }
  // page: extract series
  {
    auto *page = new QFrame( m_paramStack );
    auto *grid = SicnuUi::makeFormLayout( page );
    grid->setContentsMargins( 0, 0, 0, 0 );
    m_pointEdit = new QLineEdit( page );
    m_pointEdit->setObjectName( QStringLiteral( "temporalPointEdit" ) );
    m_pointEdit->setPlaceholderText( tr( "Map coordinates, e.g. 460000.5, 3390020.25 (alternative to point/polygon)" ) );
    SicnuDialogHelp::tip( m_pointEdit, tr( "The point coordinates must share the epoch collection's CRS." ) );
    grid->addRow( tr( "Point (x, y):" ), m_pointEdit );
    m_polygonEdit = new QLineEdit( page );
    m_polygonEdit->setObjectName( QStringLiteral( "temporalPolygonEdit" ) );
    m_polygonEdit->setPlaceholderText( tr( "Vertex list x1,y1;x2,y2;x3,y3;... (closed ring; the bounding box is scanned only)" ) );
    SicnuDialogHelp::tip( m_polygonEdit, tr( "ROI statistics: mean/median/min/max/stddev/valid_count, exported as CSV per date." ) );
    grid->addRow( tr( "Polygon ROIs:" ), m_polygonEdit );
    m_paramStack->addWidget( page );
  }
  // page: seasonal breaks (Temporal Intelligence 11.0)
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    m_seasonalHarmonicsSpin = new QSpinBox( page );
    m_seasonalHarmonicsSpin->setObjectName( QStringLiteral( "temporalSeasonalHarmonics" ) );
    m_seasonalHarmonicsSpin->setRange( 1, 3 );
    m_seasonalHarmonicsSpin->setValue( 2 );
    SicnuDialogHelp::tip( m_seasonalHarmonicsSpin, tr( "Seasonal sin/cos pairs per segment (must match the segmentation basis)." ) );
    lay->addRow( tr( "Harmonics:" ), m_seasonalHarmonicsSpin );
    m_seasonalBreaksSpin = new QSpinBox( page );
    m_seasonalBreaksSpin->setObjectName( QStringLiteral( "temporalSeasonalMaxBreaks" ) );
    m_seasonalBreaksSpin->setRange( 0, 8 );
    m_seasonalBreaksSpin->setValue( 3 );
    lay->addRow( tr( "Max breaks:" ), m_seasonalBreaksSpin );
    m_seasonalAlphaSpin = new QDoubleSpinBox( page );
    m_seasonalAlphaSpin->setObjectName( QStringLiteral( "temporalSeasonalAlpha" ) );
    m_seasonalAlphaSpin->setRange( 0.001, 0.5 );
    m_seasonalAlphaSpin->setSingleStep( 0.01 );
    m_seasonalAlphaSpin->setValue( 0.05 );
    SicnuDialogHelp::tip( m_seasonalAlphaSpin, tr( "Significance level for the nested F tests: each break is attributed to trend, seasonal, both, or neither." ) );
    lay->addRow( tr( "Alpha:" ), m_seasonalAlphaSpin );
    m_seasonalCiCheck = new QCheckBox( tr( "Bootstrap CI" ), page );
    m_seasonalCiCheck->setObjectName( QStringLiteral( "temporalSeasonalCi" ) );
    SicnuDialogHelp::tip( m_seasonalCiCheck, tr( "Adds seeded residual-bootstrap confidence intervals on break magnitudes (slower; refused — NaN — when too few refits succeed)." ) );
    lay->addRow( SicnuUi::makeToolCheckRow( m_seasonalCiCheck ) );
    m_paramStack->addWidget( page );
  }
  // page: model select (Temporal Intelligence 11.0)
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    m_selectHarmonicsSpin = new QSpinBox( page );
    m_selectHarmonicsSpin->setObjectName( QStringLiteral( "temporalSelectHarmonics" ) );
    m_selectHarmonicsSpin->setRange( 0, 3 );
    m_selectHarmonicsSpin->setValue( 2 );
    lay->addRow( tr( "Max harmonics:" ), m_selectHarmonicsSpin );
    m_selectBreaksSpin = new QSpinBox( page );
    m_selectBreaksSpin->setObjectName( QStringLiteral( "temporalSelectBreaks" ) );
    m_selectBreaksSpin->setRange( 0, 4 );
    m_selectBreaksSpin->setValue( 2 );
    lay->addRow( tr( "Max breaks:" ), m_selectBreaksSpin );
    m_selectPenaltyCombo = new QComboBox( page );
    m_selectPenaltyCombo->setObjectName( QStringLiteral( "temporalSelectPenalty" ) );
    m_selectPenaltyCombo->addItem( tr( "AICc" ), QStringLiteral( "aicc" ) );
    m_selectPenaltyCombo->addItem( tr( "BIC" ), QStringLiteral( "bic" ) );
    m_selectPenaltyCombo->addItem( tr( "Block CV" ), QStringLiteral( "block_cv" ) );
    SicnuDialogHelp::tip( m_selectPenaltyCombo, tr( "AICc/BIC assume Gaussian residuals; Block CV refits on deterministic contiguous folds (slower). Ties resolve to the smallest model." ) );
    lay->addRow( tr( "Penalty:" ), m_selectPenaltyCombo );
    m_selectCvFoldsSpin = new QSpinBox( page );
    m_selectCvFoldsSpin->setObjectName( QStringLiteral( "temporalSelectCvFolds" ) );
    m_selectCvFoldsSpin->setRange( 2, 10 );
    m_selectCvFoldsSpin->setValue( 4 );
    lay->addRow( tr( "CV folds:" ), m_selectCvFoldsSpin );
    m_paramStack->addWidget( page );
  }
  // page: phenology multi (Temporal Intelligence 11.0)
  {
    auto *page = new QFrame( m_paramStack );
    auto *lay = SicnuUi::makeFormLayout( page );
    lay->setContentsMargins( 0, 0, 0, 0 );
    m_phenoCyclesSpin = new QSpinBox( page );
    m_phenoCyclesSpin->setObjectName( QStringLiteral( "temporalPhenoCycles" ) );
    m_phenoCyclesSpin->setRange( 1, 4 );
    m_phenoCyclesSpin->setValue( 3 );
    lay->addRow( tr( "Max cycles/yr:" ), m_phenoCyclesSpin );
    m_phenoCrossingSpin = new QDoubleSpinBox( page );
    m_phenoCrossingSpin->setObjectName( QStringLiteral( "temporalPhenoCrossing" ) );
    m_phenoCrossingSpin->setRange( 0.01, 1.0 );
    m_phenoCrossingSpin->setSingleStep( 0.05 );
    m_phenoCrossingSpin->setValue( 0.5 );
    lay->addRow( tr( "Crossing:" ), m_phenoCrossingSpin );
    m_phenoMinValidSpin = new QSpinBox( page );
    m_phenoMinValidSpin->setObjectName( QStringLiteral( "temporalPhenoMinValid" ) );
    m_phenoMinValidSpin->setRange( 3, 100 );
    m_phenoMinValidSpin->setValue( 6 );
    SicnuDialogHelp::tip( m_phenoMinValidSpin, tr( "Windows below this sample count are refused (no metrics) instead of guessed; wrapped windows count toward the harvest year." ) );
    lay->addRow( tr( "Min valid/season:" ), m_phenoMinValidSpin );
    m_phenoMaxGapSpin = new QDoubleSpinBox( page );
    m_phenoMaxGapSpin->setObjectName( QStringLiteral( "temporalPhenoMaxGap" ) );
    m_phenoMaxGapSpin->setRange( 0.05, 1.0 );
    m_phenoMaxGapSpin->setSingleStep( 0.05 );
    m_phenoMaxGapSpin->setValue( 0.5 );
    lay->addRow( tr( "Max gap fraction:" ), m_phenoMaxGapSpin );
    m_paramStack->addWidget( page );
  }
  paramLayout->addWidget( m_paramStack );

  setupOutputRow( mainLayout );
  setupButtonBar( mainLayout );
  mainLayout->addStretch( 1 );

  algorithmChanged();
}

void TemporalAnalysisDialog::addScenes()
{
  const QStringList paths = QFileDialog::getOpenFileNames(
    this, tr( "Add Epoch Rasters" ), QString(),
    tr( "Rasters (*.tif *.tiff *.img *.asc);;All Files (*)" ) );
  if ( paths.isEmpty() )
    return;

  for ( const QString &path : paths )
  {
    sicnu::temporal::TemporalSceneRef scene;
    QString err;
    sicnu::temporal::inspectScene( path, QString(), &scene, &err );

    const int row = m_sceneTable->rowCount();
    m_sceneTable->insertRow( row );
    auto *pathItem = new QTableWidgetItem( path );
    pathItem->setFlags( pathItem->flags() & ~Qt::ItemIsEditable );
    m_sceneTable->setItem( row, ColPath, pathItem );
    auto *timeItem = new QTableWidgetItem( scene.time.valid ? scene.time.iso : QString() );
    timeItem->setToolTip( tr( "Editable: YYYY-MM-DD or ISO timestamp; empty means unknown (the precheck will reject it)." ) );
    m_sceneTable->setItem( row, ColTime, timeItem );
    auto *platformItem = new QTableWidgetItem( scene.platform );
    platformItem->setFlags( platformItem->flags() & ~Qt::ItemIsEditable );
    m_sceneTable->setItem( row, ColPlatform, platformItem );
    // Platform 3.0: show the observation modality (declared or inferred) so
    // mixed-modality mistakes are visible before the preflight runs.
    const auto contract = sicnu::temporal::ObservationContract::fromSceneRef( scene );
    const QString modalityText = contract.modality == sicnu::temporal::Modality::Unknown
                                   ? QString()
                                   : sicnu::temporal::modalityToString( contract.modality );
    auto *modalityItem = new QTableWidgetItem( modalityText );
    modalityItem->setFlags( modalityItem->flags() & ~Qt::ItemIsEditable );
    m_sceneTable->setItem( row, ColModality, modalityItem );
    auto *statusItem = new QTableWidgetItem( err.isEmpty() ? QString() : tr( "Inspect: %1" ).arg( err ) );
    statusItem->setFlags( statusItem->flags() & ~Qt::ItemIsEditable );
    m_sceneTable->setItem( row, ColStatus, statusItem );
    // remember the automatically resolved time source for status display
    statusItem->setData( Qt::UserRole, scene.timeSource );
  }
  // keep chronological order (deterministic: time, then insertion order)
  m_sceneTable->sortItems( ColTime, Qt::AscendingOrder );
  refreshStatusColumn();
}

void TemporalAnalysisDialog::removeSelectedScenes()
{
  const auto selected = m_sceneTable->selectionModel()->selectedRows();
  // Remove in DESCENDING row order: removeRow() shifts every row below it, so
  // a forward pass over the pre-removal indices deletes the wrong scenes (and
  // a tail index past the shrinking end is a silent no-op that leaves a
  // selected scene in the table feeding the run).
  QList<int> rows;
  rows.reserve( selected.size() );
  for ( const QModelIndex &idx : selected )
    rows.append( idx.row() );
  std::sort( rows.begin(), rows.end(), std::greater<int>() );
  for ( int row : rows )
    m_sceneTable->removeRow( row );
  refreshStatusColumn();
}

void TemporalAnalysisDialog::refreshStatusColumn()
{
  // Opening every scene blocked the caller (loadCollection runs before
  // exec()). Snapshot the rows here, paint "Checking…" immediately, and open
  // off the GUI thread. A newer refresh supersedes an older one.
  const quint64 generation = ++m_statusGeneration;
  if ( m_statusWatcher )
  {
    m_statusWatcher->disconnect();
    m_statusWatcher->deleteLater();
    m_statusWatcher = nullptr;
  }

  std::vector<SceneStatusInput> inputs;
  inputs.reserve( static_cast<size_t>( m_sceneTable->rowCount() ) );
  for ( int row = 0; row < m_sceneTable->rowCount(); ++row )
  {
    SceneStatusInput input;
    const QTableWidgetItem *pathItem = m_sceneTable->item( row, ColPath );
    const QTableWidgetItem *timeItem = m_sceneTable->item( row, ColTime );
    input.path = pathItem ? pathItem->text() : QString();
    input.timeText = timeItem ? timeItem->text().trimmed() : QString();
    inputs.push_back( input );
    if ( QTableWidgetItem *statusItem = m_sceneTable->item( row, ColStatus ) )
      statusItem->setText( tr( "Checking…" ) );
  }
  if ( inputs.empty() )
    return;

  auto *watcher = new QFutureWatcher<QStringList>( this );
  m_statusWatcher = watcher;
  const QPointer<TemporalAnalysisDialog> guard( this );
  connect( watcher, &QFutureWatcher<QStringList>::finished, this,
           [guard, watcher, generation]()
  {
    if ( !guard )
      return; // dialog already destroyed; do not touch its widgets
    const bool current = generation == guard->m_statusGeneration
                         && guard->m_statusWatcher == watcher;
    if ( guard->m_statusWatcher == watcher )
      guard->m_statusWatcher = nullptr;
    if ( !current )
    {
      watcher->deleteLater();
      return; // a newer refresh owns the column
    }
    const QStringList texts = watcher->result();
    watcher->deleteLater();
    guard->applyStatusTexts( texts );
  } );
  watcher->setFuture( QtConcurrent::run( [inputs]()
  {
    return sceneStatusTexts( inputs );
  } ) );
}

void TemporalAnalysisDialog::applyStatusTexts( const QStringList &texts )
{
  const int rows = m_sceneTable->rowCount();
  for ( int row = 0; row < rows && row < texts.size(); ++row )
  {
    if ( QTableWidgetItem *item = m_sceneTable->item( row, ColStatus ) )
      item->setText( texts.at( row ) );
  }
}

void TemporalAnalysisDialog::filterChanged( const QString &text )
{
  const QString needle = text.trimmed();
  for ( int row = 0; row < m_sceneTable->rowCount(); ++row )
  {
    const bool match = needle.isEmpty() ||
                       m_sceneTable->item( row, ColTime )->text().contains( needle, Qt::CaseInsensitive );
    m_sceneTable->setRowHidden( row, !match );
  }
}

void TemporalAnalysisDialog::algorithmChanged()
{
  const QString id = m_algorithmCombo->currentData().toString();
  int page = 0;
  if ( id == QLatin1String( "rs:temporal_composite" ) )
    page = 1;
  else if ( id == QLatin1String( "rs:temporal_index_series" ) )
    page = 2;
  else if ( id == QLatin1String( "rs:temporal_trend" ) )
    page = 3;
  else if ( id == QLatin1String( "rs:temporal_anomaly" ) )
    page = 4;
  else if ( id == QLatin1String( "rs:temporal_extract_series" ) )
    page = 5;
  else if ( id == QLatin1String( "rs:temporal_seasonal_breaks" ) )
    page = 6;
  else if ( id == QLatin1String( "rs:temporal_model_select" ) )
    page = 7;
  else if ( id == QLatin1String( "rs:temporal_phenology_multi" ) )
    page = 8;
  // Page order mirrors kAlgorithms order (pages are appended per entry);
  // every combo entry must map to its own page or the study silently runs
  // with defaults the user cannot see or change.
  m_paramStack->setCurrentIndex( page );
}

QStringList TemporalAnalysisDialog::scenePaths() const
{
  QStringList paths;
  for ( int row = 0; row < m_sceneTable->rowCount(); ++row )
    paths << m_sceneTable->item( row, ColPath )->text();
  return paths;
}

Json::Value TemporalAnalysisDialog::buildScenesJson() const
{
  Json::Value scenes( Json::arrayValue );
  for ( int row = 0; row < m_sceneTable->rowCount(); ++row )
  {
    Json::Value entry( Json::objectValue );
    entry["path"] = m_sceneTable->item( row, ColPath )->text().toStdString();
    const QString time = m_sceneTable->item( row, ColTime )->text().trimmed();
    if ( !time.isEmpty() )
      entry["time"] = time.toStdString();
    scenes.append( entry );
  }
  return scenes;
}

void TemporalAnalysisDialog::runPreflight()
{
  if ( m_sceneTable->rowCount() == 0 )
  {
    QMessageBox::warning( this, dialogTitle(), tr( "Add epoch scenes first." ) );
    return;
  }
  const QStringList paths = scenePaths();
  QStringList times;
  for ( int row = 0; row < m_sceneTable->rowCount(); ++row )
    times << m_sceneTable->item( row, ColTime )->text().trimmed();

  auto collection = sicnu::temporal::TemporalCollection::fromScenePaths( paths, times );
  sicnu::temporal::PreflightOptions options;
  const auto report = sicnu::temporal::runPreflight( collection, options );

  QStringList summary;
  summary << tr( "Epoch: %1" ).arg( report.sceneCount );
  if ( !collection.timeRangeStartIso().isEmpty() )
    summary << tr( "Range: %1 → %2" )
                   .arg( collection.timeRangeStartIso(), collection.timeRangeEndIso() );
  summary << ( report.gridCompatible ? tr( "Grid: consistent" ) : tr( "Grid: inconsistent" ) );
  summary << tr( "Radiometric state: %1" )
                 .arg( report.commonRadiometricState.isEmpty()
                           ? tr( "Unknown (warning)" )
                           : report.commonRadiometricState );
  int blocking = 0;
  for ( const auto &issue : report.issues )
    if ( issue.blocking )
      ++blocking;
  summary << ( blocking == 0 ? tr( "Precheck Passed" )
                             : tr( "Precheck failed: %1 blocking issues" ).arg( blocking ) );
  m_preflightLabel->setText( summary.join( QStringLiteral( "  |  " ) ) );

  if ( !report.ok() )
  {
    QStringList lines;
    for ( const auto &issue : report.issues )
      if ( issue.blocking )
        lines << QStringLiteral( "[%1] %2" ).arg( issue.code, issue.message );
    QMessageBox::warning( this, tr( "Time Series Precheck" ),
                          lines.join( QLatin1Char( '\n' ) ).left( 2000 ) );
  }
}

bool TemporalAnalysisDialog::validateInputs()
{
  if ( m_sceneTable->rowCount() < 2 )
  {
    QMessageBox::warning( this, dialogTitle(), tr( "Time series analysis needs at least 2 epochs." ) );
    return false;
  }
  for ( int row = 0; row < m_sceneTable->rowCount(); ++row )
  {
    const QString timeText = m_sceneTable->item( row, ColTime )->text().trimmed();
    if ( timeText.isEmpty() )
    {
      QMessageBox::warning( this, dialogTitle(),
                            tr( "Row %1 is missing an acquisition time (not parsed from product metadata / file name; enter it manually)." ).arg( row + 1 ) );
      return false;
    }
    if ( !sicnu::temporal::parseAcquisitionTime( timeText ).valid )
    {
      QMessageBox::warning( this, dialogTitle(),
                            tr( "Row %1 has an unparsable acquisition time: %2" ).arg( row + 1 ).arg( timeText ) );
      return false;
    }
  }
  if ( outputPath().isEmpty() )
  {
    QMessageBox::warning( this, dialogTitle(), tr( "Specify the output file path." ) );
    return false;
  }
  const QString id = m_algorithmCombo->currentData().toString();
  if ( id == QLatin1String( "rs:temporal_extract_series" ) )
  {
    const bool hasPoint = !m_pointEdit->text().trimmed().isEmpty();
    const bool hasPoly = !m_polygonEdit->text().trimmed().isEmpty();
    if ( hasPoint == hasPoly )
    {
      QMessageBox::warning( this, dialogTitle(), tr( "Series extraction requires exactly one of: a point or a polygon." ) );
      return false;
    }
  }
  return true;
}

sicnu::data::DataManager *TemporalAnalysisDialog::dataManager() const
{
  if ( m_dataManager )
    return m_dataManager;
  return sicnu::temporal::workspaceCatalog();
}

bool TemporalAnalysisDialog::loadCollection( const sicnu::data::CollectionId &id )
{
  auto *dm = dataManager();
  if ( !dm )
    return false;
  sicnu::temporal::TemporalCollection col;
  QString err;
  if ( !sicnu::temporal::loadCollectionFromWorkspace( *dm, id, &col, &err ) )
    return false;

  m_activeCollectionId = id;
  m_sceneTable->setRowCount( 0 );
  for ( const auto &scene : col.scenes() )
  {
    const int row = m_sceneTable->rowCount();
    m_sceneTable->insertRow( row );
    m_sceneTable->setItem( row, ColPath, new QTableWidgetItem( scene.path ) );
    m_sceneTable->setItem( row, ColTime, new QTableWidgetItem( scene.time.valid ? scene.time.iso : QString() ) );
    m_sceneTable->setItem( row, ColPlatform, new QTableWidgetItem( scene.platform ) );
    {
      const auto contract = sicnu::temporal::ObservationContract::fromSceneRef( scene );
      const QString modalityText = contract.modality == sicnu::temporal::Modality::Unknown
                                     ? QString()
                                     : sicnu::temporal::modalityToString( contract.modality );
      m_sceneTable->setItem( row, ColModality, new QTableWidgetItem( modalityText ) );
    }
    m_sceneTable->setItem( row, ColStatus, new QTableWidgetItem( tr( "Loaded" ) ) );
  }
  refreshStatusColumn();
  return true;
}

sicnu::temporal::TemporalCollection TemporalAnalysisDialog::buildCollectionFromUi() const
{
  sicnu::temporal::TemporalCollection col;
  for ( int row = 0; row < m_sceneTable->rowCount(); ++row )
  {
    const QString path = m_sceneTable->item( row, ColPath ) ? m_sceneTable->item( row, ColPath )->text().trimmed() : QString();
    if ( path.isEmpty() )
      continue;
    const QString timeStr = m_sceneTable->item( row, ColTime ) ? m_sceneTable->item( row, ColTime )->text().trimmed() : QString();
    const QString platform = m_sceneTable->item( row, ColPlatform ) ? m_sceneTable->item( row, ColPlatform )->text().trimmed() : QString();

    sicnu::temporal::TemporalSceneRef scene;
    scene.path = path;
    if ( !timeStr.isEmpty() )
    {
      scene.time = sicnu::temporal::parseAcquisitionTime( timeStr );
      scene.timeSource = QStringLiteral( "explicit" );
    }
    else
    {
      QString inspectErr;
      sicnu::temporal::inspectScene( path, QString(), &scene, &inspectErr );
    }
    if ( !platform.isEmpty() )
      scene.platform = platform;
    scene.originalIndex = row;
    col.scenes().push_back( std::move( scene ) );
  }
  col.sortScenes();
  return col;
}

void TemporalAnalysisDialog::onRun()
{
  Json::Value params( Json::objectValue );
  const QString id = m_algorithmCombo->currentData().toString();

  // Coordinate checks must run before any collection is saved: an invalid
  // x,y used to create a workspace collection and only then return.
  if ( id == QLatin1String( "rs:temporal_extract_series" ) )
  {
    const QStringList xy = m_pointEdit->text().split( QLatin1Char( ',' ) );
    if ( !m_pointEdit->text().trimmed().isEmpty() )
    {
      if ( xy.size() != 2 )
      {
        QMessageBox::warning( this, dialogTitle(), tr( "Point coordinates must be in x,y format." ) );
        return;
      }
      Json::Value point( Json::arrayValue );
      // swarm-review APP-D-5: toDouble() returns 0.0 on failure, so a typo
      // silently became the origin; check the conversion and refuse instead.
      bool xOk = false;
      bool yOk = false;
      const double pointX = xy.at( 0 ).trimmed().toDouble( &xOk );
      const double pointY = xy.at( 1 ).trimmed().toDouble( &yOk );
      if ( !xOk || !yOk )
      {
        QMessageBox::warning( this, dialogTitle(),
                              tr( "Point coordinates must be numeric x,y values." ) );
        return;
      }
      point.append( pointX );
      point.append( pointY );
      params["point"] = point;
    }
    else
    {
      Json::Value polygon( Json::arrayValue );
      const QStringList vertices = m_polygonEdit->text().split( QLatin1Char( ';' ) );
      for ( const QString &v : vertices )
      {
        const QStringList xyv = v.split( QLatin1Char( ',' ) );
        if ( xyv.size() != 2 )
        {
          QMessageBox::warning( this, dialogTitle(), tr( "Polygon vertices must be x,y pairs separated by semicolons." ) );
          return;
        }
        Json::Value vertex( Json::arrayValue );
        // swarm-review APP-D-5: reject non-numeric coordinates instead of
        // letting toDouble()'s 0.0 fallback shift the polygon.
        bool vxOk = false;
        bool vyOk = false;
        const double vertexX = xyv.at( 0 ).trimmed().toDouble( &vxOk );
        const double vertexY = xyv.at( 1 ).trimmed().toDouble( &vyOk );
        if ( !vxOk || !vyOk )
        {
          QMessageBox::warning( this, dialogTitle(),
                                tr( "Polygon vertices must be numeric x,y pairs separated by semicolons." ) );
          return;
        }
        vertex.append( vertexX );
        vertex.append( vertexY );
        polygon.append( vertex );
      }
      params["polygon"] = polygon;
    }
  }

  auto *dm = dataManager();
  const auto collection = buildCollectionFromUi();

  if ( dm && collection.sceneCount() > 0 )
  {
    QString colName = tr( "Time Series Analysis Collection %1" ).arg( QDateTime::currentDateTime().toString( QStringLiteral( "yyyy-MM-dd hh:mm" ) ) );
    sicnu::data::CollectionId existingId = m_activeCollectionId.value_or( sicnu::data::CollectionId() );
    QString saveErr;
    const sicnu::data::CollectionId colId = sicnu::temporal::saveCollectionToWorkspace( *dm, colName, collection, existingId, &saveErr );
    if ( !colId.isNull() )
    {
      m_activeCollectionId = colId;
      params["collection"] = colId.toString().toStdString();
    }
    else
    {
      params["scenes"] = buildScenesJson();
    }
  }
  else
  {
    params["scenes"] = buildScenesJson();
  }

  params["output"] = outputPath().toStdString();
  const QString role = m_bandRoleCombo->currentData().toString();
  if ( !role.isEmpty() )
    params["band_role"] = role.toStdString();

  if ( id == QLatin1String( "rs:temporal_summary" ) )
  {
    params["include_median"] = m_medianCheck->isChecked();
  }
  else if ( id == QLatin1String( "rs:temporal_composite" ) )
  {
    params["method"] = m_compositeMethodCombo->currentData().toString().toStdString();
    params["period"] = m_periodCombo->currentData().toString().toStdString();
  }
  else if ( id == QLatin1String( "rs:temporal_index_series" ) )
  {
    params["index"] = m_indexCombo->currentData().toString().toStdString();
  }
  else if ( id == QLatin1String( "rs:temporal_anomaly" ) )
  {
    params["method"] = m_anomalyMethodCombo->currentData().toString().toStdString();
  }
  else if ( id == QLatin1String( "rs:temporal_seasonal_breaks" ) )
  {
    params["harmonics"] = m_seasonalHarmonicsSpin->value();
    params["maxBreaks"] = m_seasonalBreaksSpin->value();
    params["alpha"] = m_seasonalAlphaSpin->value();
    params["compute_ci"] = m_seasonalCiCheck->isChecked();
  }
  else if ( id == QLatin1String( "rs:temporal_model_select" ) )
  {
    params["maxHarmonics"] = m_selectHarmonicsSpin->value();
    params["maxBreaks"] = m_selectBreaksSpin->value();
    params["penalty"] = m_selectPenaltyCombo->currentData().toString().toStdString();
    params["cvFolds"] = m_selectCvFoldsSpin->value();
  }
  else if ( id == QLatin1String( "rs:temporal_phenology_multi" ) )
  {
    params["maxCyclesPerYear"] = m_phenoCyclesSpin->value();
    params["crossingFraction"] = m_phenoCrossingSpin->value();
    params["minValidPerSeason"] = m_phenoMinValidSpin->value();
    params["maxGapFraction"] = m_phenoMaxGapSpin->value();
  }
  // Capture the operator's full result: grouped composites produce one file
  // per period and only the first lands in "output" — the shell must be able
  // to load every produced raster (#719).
  m_producedOutputs.clear();
  runOperatorTask( id, params, [this]( const Json::Value &result ) {
    collectProducedOutputs( result );
  } );
}

void TemporalAnalysisDialog::collectProducedOutputs( const Json::Value &result )
{
  const auto addPath = [this]( const std::string &path ) {
    if ( path.empty() )
      return;
    const QString qpath = QString::fromStdString( path );
    if ( !m_producedOutputs.contains( qpath ) )
      m_producedOutputs.append( qpath );
  };
  addPath( result["output"].asString() );
  const Json::Value &outputs = result["outputs"];
  if ( outputs.isArray() )
  {
    for ( const Json::Value &entry : outputs )
      addPath( entry["output"].asString() );
  }
}
