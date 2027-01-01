// src/app/dialogs/product_import_dialog.cpp
#include "product_import_dialog.h"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <QtConcurrent>

#include "data/data_manager.h"
#include "dialog_help_catalog.h"
#include "dialog_utils.h"
#include "operators/framework/rs_operator_error.h"
#include "operators/rs/rs_product_import_plan.h"

using sicnu::ChildCandidate;
using sicnu::CollectionImportService;
using sicnu::CommitImportRequest;
using sicnu::CommitImportResult;
using sicnu::SatelliteProductsDiscoverer;
using sicnu::data::CollectionId;
using sicnu::data::DataManager;
using sicnu::data::PersistencePolicy;
using sicnu::data::Result;

namespace
{

/// Human-readable product family name for labels ("Landsat", "Sentinel-2",
/// "MODIS", or "遥感产品" for auto).
QString familyDisplayName( const QString &family )
{
  if ( family == QLatin1String( "landsat" ) )
    return QStringLiteral( "Landsat" );
  if ( family == QLatin1String( "sentinel2" ) )
    return QStringLiteral( "Sentinel-2" );
  if ( family == QLatin1String( "modis" ) )
    return QStringLiteral( "MODIS" );
  if ( family == QLatin1String( "cn" ) )
    return QObject::tr( "Chinese Satellite (GF/ZY-3/ZY-1/HJ)" );
  return QObject::tr("Remote-Sensing Products" );
}

/// CN preflight text for `family` / `source`. Same strings as the dialog
/// method; safe to call off the GUI thread (file walk + capped hash only).
QString cnDryRunText( const QString &family, const QString &source )
{
  if ( family != QLatin1String( "cn" ) )
    return QString();
  if ( source.isEmpty() )
    return QString();
  try
  {
    // Bounded preflight budget. Browse and the Probe button run this off the
    // GUI thread; headless probe() and commit still call it inline, so the
    // cap stays far below the CLI/agent default (the summary labels the
    // scope, so a capped digest is never mistaken for a full one).
    const qint64 kDialogPreflightHashBudget = 8 * 1024 * 1024;
    const sicnu::operators::rs::ProductImportDryRun dryRun =
      sicnu::operators::rs::dryRunCnProductImport( source.toStdString(), nullptr,
                                                   kDialogPreflightHashBudget );
    QStringList rows;
    rows << ProductImportDialog::tr( "CN preflight: %1" )
              .arg( QString::fromLatin1(
                sicnu::geo::productCompletenessName( dryRun.plan.completeness ) ) );
    for ( const sicnu::operators::rs::ConstituentReport &constituent : dryRun.constituents )
    {
      const QString state = constituent.readable
                              ? ProductImportDialog::tr( "readable (%1 bytes)" ).arg( constituent.bytes )
                              : constituent.exists ? ProductImportDialog::tr( "unreadable" )
                                                   : ProductImportDialog::tr( "missing" );
      rows << QStringLiteral( "  %1: %2 — %3" )
                  .arg( constituent.role,
                        QDir::toNativeSeparators( constituent.path ), state );
    }
    for ( const QString &missing : dryRun.plan.missingConstituents )
      rows << ProductImportDialog::tr( "  missing: %1" ).arg( missing );
    const QString newline = QStringLiteral( "\n" );
    return newline + rows.join( newline );
  }
  catch ( const sicnu::operators::RSOperatorError &error )
  {
    return ProductImportDialog::tr( "\nCN preflight unavailable: %1" )
      .arg( QString::fromUtf8( error.what() ) );
  }
  catch ( const std::exception &error )
  {
    return ProductImportDialog::tr( "\nCN preflight unavailable: %1" )
      .arg( QString::fromUtf8( error.what() ) );
  }
}

struct ProbePayload
{
  bool ok = false;
  QString error;
  sicnu::ImportPreview preview;
  QString cnSummary;
};

ProbePayload runProbeOffThread( sicnu::data::DataManager *dataManager,
                                const QString &source, const QString &family )
{
  ProbePayload payload;
  // probe() is read-only: it discovers the product and does not touch the
  // catalog. The service is created and destroyed on this worker.
  CollectionImportService service( dataManager );
  const Result<sicnu::ImportPreview> result = service.probe( source );
  if ( !result )
  {
    payload.error = result.diagnostics().isEmpty()
                      ? ProductImportDialog::tr( "Product detection failed." )
                      : result.diagnostics().first().message;
    return payload;
  }
  payload.ok = true;
  payload.preview = result.value();
  payload.cnSummary = cnDryRunText( family, source );
  return payload;
}

} // namespace

ProductImportDialog::ProductImportDialog( QWidget *parent )
  : QDialog( parent )
{
  setObjectName( QStringLiteral( "productImportDialog" ) );
  setWindowTitle( familyTitle() );
  resize( 600, 480 );
  setupUi();
  setWhatsThis( SicnuDialogHelp::htmlForTool( helpTool(), windowTitle() ) );
  setToolTip( SicnuDialogHelp::shortForTool( helpTool(), windowTitle() ) );
}

void ProductImportDialog::setDataManager( DataManager *dataManager )
{
  m_dataManager = dataManager;
  // Without a Data Manager there is no catalog to register into.
  m_importButton->setEnabled( m_dataManager != nullptr && previewCount() > 0 );
}

void ProductImportDialog::setProductFamily( const QString &family )
{
  m_productFamily = family;
  setWindowTitle( familyTitle() );
  const QString display = familyDisplayName( family );
  m_pathEdit->setPlaceholderText( tr( "%1 product directory (Landsat: *_MTL.txt; Sentinel-2: .SAFE)" ).arg( display ) );
  SicnuDialogHelp::tip( m_pathEdit, tr( "%1 product directory (product type auto-detected)." ).arg( display ) );
  SicnuDialogHelp::tip( m_browseButton, tr( "Browse and choose the %1 product directory." ).arg( display ) );
  SicnuDialogHelp::tip( m_probeButton, tr( "Parses the product metadata and lists importable sub-items and bands." ) );
  setWhatsThis( SicnuDialogHelp::htmlForTool( helpTool(), windowTitle() ) );
  setToolTip( SicnuDialogHelp::shortForTool( helpTool(), windowTitle() ) );
}

void ProductImportDialog::setSourcePath( const QString &path, bool autoProbe )
{
  m_pathEdit->setText( path );
  if ( autoProbe )
    probe();
}

void ProductImportDialog::setupUi()
{
  // #2928 dropped the hard-coded setMinimumWidth(560) app-wide on the
  // understanding that the design system supplies the floor; this dialog
  // never went through polishDialog, so it was left with no minimum at all
  // (minimumWidth() == 0, test_m2_dialog_stress "ProductImportDialog").
  SicnuUi::polishDialog( this, 560 );
  auto *layout = new QVBoxLayout( this );
  layout->setContentsMargins( 12, 12, 12, 12 );
  layout->setSpacing( 10 );

  // Source directory group
  auto *sourceGroup = new QGroupBox( tr( "Product Data Source Directory" ), this );
  sourceGroup->setObjectName( QStringLiteral( "rsDialogGroup" ) );
  sourceGroup->setToolTip( tr( "Specify the root directory containing the satellite metadata and per-band rasters." ) );
  auto *sourceLayout = new QVBoxLayout( sourceGroup );
  sourceLayout->setContentsMargins( 10, 8, 10, 8 );
  sourceLayout->setSpacing( 8 );

  auto *pathRow = new QHBoxLayout;
  pathRow->setSpacing( 8 );
  m_pathEdit = new QLineEdit( sourceGroup );
  m_pathEdit->setPlaceholderText( tr( "Product directory (Landsat / Sentinel-2 / MODIS auto-detected)" ) );
  m_browseButton = new QPushButton( tr( "Browse..." ), sourceGroup );
  m_browseButton->setProperty( "sicnuSecondary", true );
  m_probeButton = new QPushButton( tr( "Detection and Identification" ), sourceGroup );
  m_probeButton->setProperty( "sicnuPrimary", true );
  pathRow->addWidget( m_pathEdit, 1 );
  pathRow->addWidget( m_browseButton );
  pathRow->addWidget( m_probeButton );
  sourceLayout->addLayout( pathRow );
  layout->addWidget( sourceGroup );

  // Preview tree group
  auto *previewGroup = new QGroupBox( tr( "Discovered Data Sub-items and Band Preview" ), this );
  previewGroup->setObjectName( QStringLiteral( "rsDialogGroup" ) );
  previewGroup->setToolTip( tr( "Tick the sub-items and bands to import into the project asset manager." ) );
  auto *previewLayout = new QVBoxLayout( previewGroup );
  previewLayout->setContentsMargins( 10, 8, 10, 8 );
  previewLayout->setSpacing( 8 );

  m_previewTree = new QTreeWidget( previewGroup );
  m_previewTree->setObjectName( QStringLiteral( "productPreviewTree" ) );
  m_previewTree->setColumnCount( 2 );
  m_previewTree->setHeaderLabels( { tr( "Sub-items (grid groups)" ), tr( "Included Bands" ) } );
  m_previewTree->setRootIsDecorated( false );
  m_previewTree->setAlternatingRowColors( true );
  m_previewTree->header()->setSectionResizeMode( 0, QHeaderView::Stretch );
  SicnuDialogHelp::tip( m_previewTree, tr( "Preview the discovered sub-items (grid groups) and bands; tick the bands to import." ) );
  previewLayout->addWidget( m_previewTree, 1 );
  layout->addWidget( previewGroup, 1 );

  // Status label.
  m_statusLabel = new QLabel( this );
  m_statusLabel->setObjectName( QStringLiteral( "rsDialogHint" ) );
  m_statusLabel->setWordWrap( true );
  layout->addWidget( m_statusLabel );

  // Import / Cancel / Help buttons.
  auto *buttonRow = new QHBoxLayout;
  buttonRow->setSpacing( 8 );
  auto *helpButton = new QPushButton( tr( "Help" ), this );
  helpButton->setProperty( "sicnuSecondary", true );
  connect( helpButton, &QPushButton::clicked, this, [this]() {
    SicnuDialogHelp::showToolHelp( this, helpTool(), windowTitle() );
  } );
  buttonRow->addWidget( helpButton );
  buttonRow->addStretch( 1 );
  m_importButton = new QPushButton( tr( "Import Selected" ), this );
  m_importButton->setProperty( "sicnuPrimary", true );
  m_importButton->setDefault( true );
  m_importButton->setEnabled( false );
  SicnuDialogHelp::tip( m_importButton, tr( "Imports the selected bands into the project (available after successful detection)." ) );
  m_cancelButton = new QPushButton( tr( "Cancel" ), this );
  m_cancelButton->setProperty( "sicnuSecondary", true );
  SicnuDialogHelp::tip( m_cancelButton, tr( "Closes the dialog without importing." ) );
  buttonRow->addWidget( m_importButton );
  buttonRow->addWidget( m_cancelButton );
  layout->addLayout( buttonRow );

  // A path edit invalidates the probe: drop the stale preview and disable
  // Import until the new path has been detected (otherwise Import would
  // commit the previous directory's product under the new path).
  connect( m_pathEdit, &QLineEdit::textChanged, this, [this]( const QString &text ) {
    if ( text.trimmed() == m_previewSource )
      return;
    // A path edit invalidates an in-flight probe of the previous directory.
    const bool inFlight = m_probeWatcher != nullptr;
    retireInFlightProbe();
    if ( inFlight )
      m_statusLabel->setText( QString() );
    m_preview = sicnu::ImportPreview();
    m_previewSource.clear();
    populatePreview();
  } );
  connect( m_browseButton, &QPushButton::clicked, this,
           &ProductImportDialog::onBrowse );
  connect( m_probeButton, &QPushButton::clicked, this,
           &ProductImportDialog::onProbe );
  connect( m_importButton, &QPushButton::clicked, this,
           &ProductImportDialog::onImport );
  connect( m_cancelButton, &QPushButton::clicked, this, &QDialog::reject );
}

void ProductImportDialog::onBrowse()
{
  const QString dir = QFileDialog::getExistingDirectory(
    this, tr( "Choose the %1 product directory" ).arg( familyDisplayName( m_productFamily ) ),
    m_pathEdit->text() );
  if ( dir.isEmpty() )
    return;
  m_pathEdit->setText( dir );
  // Auto-probe on directory confirm. The walk and the capped hash run off
  // the GUI thread; a newer directory supersedes this one.
  beginAsyncProbe();
}

void ProductImportDialog::onProbe()
{
  beginAsyncProbe();
}

void ProductImportDialog::onImport()
{
  const CollectionId collectionId = commitSelection();
  if ( !collectionId.isNull() )
  {
    // The collection is committed; the dialog closes accepted. The Data
    // Manager panel refreshes via collectionAdded/assetAdded.
    accept();
  }
  else
  {
    QMessageBox::warning( this, tr( "Import Failed" ), m_lastError );
  }
}

bool ProductImportDialog::probe()
{
  // Headless callers and commitSelection stay synchronous. Drop any browse
  // probe first so its late result cannot overwrite this one.
  retireInFlightProbe();
  m_lastError.clear();
  m_committedCollectionId = CollectionId();
  m_preview = sicnu::ImportPreview();
  m_previewSource.clear();

  if ( !m_dataManager )
  {
    m_lastError = tr( "The data manager is unavailable; cannot probe." );
    m_statusLabel->setText( m_lastError );
    return false;
  }

  const QString source = m_pathEdit->text().trimmed();
  if ( source.isEmpty() )
  {
    m_lastError = tr( "Choose the product directory first." );
    m_statusLabel->setText( m_lastError );
    return false;
  }

  CollectionImportService service( m_dataManager );
  const Result<sicnu::ImportPreview> result = service.probe( source );

  if ( !result )
  {
    const QString error = result.diagnostics().isEmpty()
      ? tr( "Product detection failed." )
      : result.diagnostics().first().message;
    return publishProbe( source, false, error, sicnu::ImportPreview(), QString() );
  }

  return publishProbe( source, true, QString(), result.value(), cnDryRunSummary() );
}

void ProductImportDialog::retireInFlightProbe()
{
  ++m_probeGeneration;
  if ( m_probeWatcher )
  {
    m_probeWatcher->disconnect();
    m_probeWatcher->deleteLater();
    m_probeWatcher = nullptr;
  }
  if ( m_probeProgress )
  {
    m_probeProgress->disconnect();
    m_probeProgress->deleteLater();
    m_probeProgress = nullptr;
  }
}

void ProductImportDialog::beginAsyncProbe()
{
  retireInFlightProbe();
  m_lastError.clear();
  m_committedCollectionId = CollectionId();
  m_preview = sicnu::ImportPreview();
  m_previewSource.clear();

  if ( !m_dataManager )
  {
    m_lastError = tr( "The data manager is unavailable; cannot probe." );
    m_statusLabel->setText( m_lastError );
    return;
  }

  const QString source = m_pathEdit->text().trimmed();
  if ( source.isEmpty() )
  {
    m_lastError = tr( "Choose the product directory first." );
    m_statusLabel->setText( m_lastError );
    return;
  }

  // Drop the previous preview immediately so Import cannot commit it while
  // the worker is still walking the new directory.
  populatePreview();
  m_statusLabel->setText( tr( "Checking…" ) );

  const quint64 generation = m_probeGeneration;
  const QString family = m_productFamily;
  sicnu::data::DataManager *dataManager = m_dataManager;

  auto *progress = new QProgressDialog( tr( "Checking…" ), tr( "Cancel" ), 0, 0, this );
  // Non-modal: the user can pick another directory without waiting. Cancel
  // abandons this attempt; the worker finishes unobserved.
  progress->setWindowModality( Qt::NonModal );
  progress->setMinimumDuration( 0 );
  progress->show();
  m_probeProgress = progress;

  auto *watcher = new QFutureWatcher<ProbePayload>( this );
  m_probeWatcher = watcher;
  const QPointer<ProductImportDialog> guard( this );
  const QPointer<QProgressDialog> progressGuard( progress );
  connect( progress, &QProgressDialog::canceled, this, [this, generation]()
  {
    if ( generation != m_probeGeneration )
      return;
    retireInFlightProbe();
    m_statusLabel->setText( QString() );
  } );
  connect( watcher, &QFutureWatcher<ProbePayload>::finished, this,
           [guard, watcher, progressGuard, generation, source]()
  {
    if ( !guard )
      return; // dialog already destroyed; do not touch its widgets
    const bool current = generation == guard->m_probeGeneration
                         && guard->m_pathEdit
                         && guard->m_pathEdit->text().trimmed() == source;
    if ( !current )
    {
      if ( guard->m_probeWatcher == watcher )
      {
        guard->m_probeWatcher = nullptr;
        watcher->deleteLater();
      }
      if ( progressGuard && guard->m_probeProgress == progressGuard.data() )
      {
        guard->m_probeProgress = nullptr;
        progressGuard->disconnect();
        progressGuard->deleteLater();
      }
      return; // Cancel, or the user picked another directory
    }
    const ProbePayload payload = watcher->result();
    if ( guard->m_probeWatcher == watcher )
      guard->m_probeWatcher = nullptr;
    watcher->deleteLater();
    if ( progressGuard )
    {
      if ( guard->m_probeProgress == progressGuard.data() )
        guard->m_probeProgress = nullptr;
      progressGuard->disconnect();
      progressGuard->deleteLater();
    }
    guard->publishProbe( source, payload.ok, payload.error, payload.preview, payload.cnSummary );
  } );
  watcher->setFuture( QtConcurrent::run( [dataManager, source, family]()
  {
    return runProbeOffThread( dataManager, source, family );
  } ) );
}

bool ProductImportDialog::publishProbe( const QString &source, bool ok, const QString &error,
                                        const sicnu::ImportPreview &preview, const QString &cnSummary )
{
  if ( !ok )
  {
    m_lastError = error;
    m_statusLabel->setText( m_lastError );
    populatePreview();
    return false;
  }

  m_preview = preview;
  m_previewSource = source;
  populatePreview();
  QString status = tr( "Found %1 bands / grid groups; tick the bands to import." )
                     .arg( m_preview.children.size() );
  status += cnSummary;
  m_statusLabel->setText( status );
  return true;
}

/// CN families: read-only dry-run preflight through the standardized import
/// plan service (ADR 0159). Reports the constituent graph (sidecar / image /
/// RPC / sibling, presence + readability + size) and the completeness
/// verdict. The service is the single authority — this only renders it; a
/// non-CN source simply contributes no branch.
QString ProductImportDialog::cnDryRunSummary() const
{
  return cnDryRunText( m_productFamily, m_pathEdit->text().trimmed() );
}

void ProductImportDialog::populatePreview()
{
  m_previewTree->clear();
  for ( const ChildCandidate &child : m_preview.children )
  {
    auto *item = new QTreeWidgetItem( m_previewTree );
    item->setText( 0, child.displayName );
    QStringList bandNames;
    for ( const sicnu::ChildBandInfo &band : child.bands )
      bandNames.append( band.name );
    item->setText( 1, bandNames.join( QStringLiteral( ", " ) ) );
    item->setCheckState( 0, Qt::Checked );
    item->setFlags( item->flags() | Qt::ItemIsUserCheckable );
  }
  m_importButton->setEnabled( m_dataManager != nullptr && previewCount() > 0 );
}

int ProductImportDialog::previewCount() const
{
  return m_previewTree->topLevelItemCount();
}

bool ProductImportDialog::isChildChecked( int index ) const
{
  if ( index < 0 || index >= previewCount() )
    return false;
  return m_previewTree->topLevelItem( index )->checkState( 0 ) == Qt::Checked;
}

void ProductImportDialog::setChildChecked( int index, bool checked )
{
  if ( index < 0 || index >= previewCount() )
    return;
  m_previewTree->topLevelItem( index )->setCheckState(
    0, checked ? Qt::Checked : Qt::Unchecked );
}

QVector<int> ProductImportDialog::checkedChildIndices() const
{
  QVector<int> indices;
  for ( int i = 0; i < previewCount(); ++i )
  {
    if ( isChildChecked( i ) )
      indices.append( i );
  }
  return indices;
}

CollectionId ProductImportDialog::commitSelection()
{
  m_lastError.clear();

  if ( !m_dataManager )
  {
    m_lastError = tr( "The data manager is unavailable; cannot import." );
    return CollectionId();
  }

  // Probe a path that has not been detected (an edited line edit, or a
  // programmatic setSourcePath without autoProbe) instead of committing the
  // preview of whatever directory happened to be probed last.
  const QString source = m_pathEdit->text().trimmed();
  if ( source != m_previewSource && !probe() )
    return CollectionId();

  const QVector<int> selection = checkedChildIndices();
  if ( selection.isEmpty() )
  {
    m_lastError = tr( "Tick at least one band group before importing." );
    return CollectionId();
  }

  CommitImportRequest request;
  request.preview = m_preview;
  request.selectedChildIndices = selection;
  request.persistence = PersistencePolicy::ProjectPersistent;

  CollectionImportService service( m_dataManager );
  const CommitImportResult result = service.commit( request );

  if ( result.collectionId.isNull() )
  {
    m_lastError = result.diagnostics.isEmpty()
      ? tr( "Import failed." )
      : result.diagnostics.first().message;
    return CollectionId();
  }

  m_committedCollectionId = result.collectionId;
  m_statusLabel->setText(
    tr( "Imported %1 bands into collection \"%2\"." )
      .arg( result.childAssetIds.size() )
      .arg( m_preview.collectionDisplayName ) );
  return result.collectionId;
}

QString ProductImportDialog::lastError() const
{
  return m_lastError;
}

CollectionId ProductImportDialog::committedCollectionId() const
{
  return m_committedCollectionId;
}

QString ProductImportDialog::helpTool() const
{
  if ( m_productFamily == QLatin1String( "landsat" ) )
    return QStringLiteral( "landsat_import" );
  if ( m_productFamily == QLatin1String( "sentinel2" ) )
    return QStringLiteral( "sentinel2_import" );
  if ( m_productFamily == QLatin1String( "modis" ) )
    return QStringLiteral( "modis_import" );
  if ( m_productFamily == QLatin1String( "cn" ) )
    return QStringLiteral( "cn_product_import" );
  return QStringLiteral( "product_import" );
}

QString ProductImportDialog::familyTitle() const
{
  return tr( "Import %1" ).arg( familyDisplayName( m_productFamily ) );
}
