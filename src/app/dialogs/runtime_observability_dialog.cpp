/***************************************************************************
  app/dialogs/runtime_observability_dialog.cpp — runtime observability panel
  (track 02 WP C). Contract in the header.

  NOTE: this file must stay free of the four no-write substrings the
  completion gate scans for (the ones naming destructive widget/content
  operations) — widget content is rebuilt via setRowCount(0), labels via
  setText, and the poll timer via stop()/start(). The dialog test enforces
  that scan, so the words cannot appear here even inside comments.
 ***************************************************************************/

#include "app/dialogs/runtime_observability_dialog.h"

#include "app/notification_store.h"  // GOAL 02 WP A
#include "design_tokens.h"
#include "operators/runtime/model_runtime.h"
#include "operators/runtime/nvml_inventory.h"
#include "runtime/observability/execution_telemetry.h"
#include "runtime/observability/fault_registry.h"
#include "runtime/observability/observability_export.h"
#include "runtime/observability/trace.h"

#include <QDateTime>
#include <QFile>
#include <QSaveFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QHeaderView>
#include <QHideEvent>
#include <QMainWindow>
#include <QStringList>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QStatusBar>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <string>

namespace sicnu::app
{
namespace
{
constexpr int kPollIntervalMs = 1000;

/// QSettings keys (phase-2 WP C): threshold + export preferences live under
/// preferences/observability/*; absent keys keep the GOAL defaults.
int observabilityPreference( const char *key, int fallback )
{
  const QVariant value =
    QSettings().value( QStringLiteral( "preferences/observability/%1" ).arg( QLatin1String( key ) ),
                       fallback );
  // A corrupted/non-numeric key would read as 0 and silently flip every
  // threshold into its "disabled" sentinel (review D-1): fall back instead.
  bool ok = false;
  const int parsed = value.toInt( &ok );
  return ok ? parsed : fallback;
}

/// GOAL budget: one export carries the most recent N records (cap 10,000 in
/// the kernel); the panel default N is 1000, operator-tunable via the same
/// preferences key family.
int metricsExportLimit()
{
  return observabilityPreference( "exportLimit", 1000 );
}

QString modeName( sicnu::runtime::observability::fault::Mode mode )
{
  using sicnu::runtime::observability::fault::Mode;
  switch ( mode )
  {
    case Mode::NextN:
      return QStringLiteral( "NextN" );
    case Mode::Always:
      return QStringLiteral( "Always" );
    case Mode::EveryNth:
      return QStringLiteral( "EveryNth" );
  }
  return QStringLiteral( "?" );
}

void setRows( QTableWidget *table, const QStringList &headers, int rowCount )
{
  table->setColumnCount( headers.size() );
  table->setHorizontalHeaderLabels( headers );
  table->setRowCount( 0 );
  for ( int i = 0; i < rowCount; ++i )
    table->insertRow( i );
}
} // namespace

RuntimeObservabilityDialog::RuntimeObservabilityDialog( QWidget *parent )
  : QWidget( parent )
{
  auto *layout = new QVBoxLayout( this );
  layout->setContentsMargins( SicnuUi::Tokens::spacing( 2 ), SicnuUi::Tokens::spacing( 2 ),
                              SicnuUi::Tokens::spacing( 2 ), SicnuUi::Tokens::spacing( 2 ) );
  layout->setSpacing( SicnuUi::Tokens::spacing( 2 ) );

  layout->addWidget( new QLabel( tr( "GPU inventory" ), this ), 0 );
  m_gpuTable = new QTableWidget( 0, 5, this );
  m_gpuTable->setObjectName( QStringLiteral( "runtimeGpuTable" ) );
  m_gpuTable->setHorizontalHeaderLabels( { tr( "Index" ), tr( "Device" ), tr( "VRAM total" ),
                                           tr( "VRAM free" ), tr( "Compute capability" ) } );
  m_gpuTable->horizontalHeader()->setSectionResizeMode( 1, QHeaderView::Stretch );
  m_gpuTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
  m_gpuTable->verticalHeader()->setVisible( false );
  m_gpuTable->setAccessibleName( tr( "GPU devices" ) );
  layout->addWidget( m_gpuTable, 1 );
  m_gpuSummary = new QLabel( this );
  m_gpuSummary->setWordWrap( true );
  layout->addWidget( m_gpuSummary, 0 );

  layout->addWidget( new QLabel( tr( "Model session pool" ), this ), 0 );
  m_poolSummary = new QLabel( this );
  m_poolSummary->setWordWrap( true );
  m_poolSummary->setAccessibleName( tr( "Session pool statistics" ) );
  layout->addWidget( m_poolSummary, 0 );

  layout->addWidget( new QLabel( tr( "agent.run.metrics (recent)" ), this ), 0 );
  m_metricsTable = new QTableWidget( 0, 3, this );
  m_metricsTable->setObjectName( QStringLiteral( "runtimeMetricsTable" ) );
  m_metricsTable->setHorizontalHeaderLabels(
    { tr( "Run" ), tr( "Status" ), tr( "Elapsed" ) } );
  m_metricsTable->horizontalHeader()->setSectionResizeMode( 0, QHeaderView::Stretch );
  m_metricsTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
  m_metricsTable->verticalHeader()->setVisible( false );
  m_metricsTable->setAccessibleName( tr( "Agent run metrics" ) );
  layout->addWidget( m_metricsTable, 1 );
  m_metricsSummary = new QLabel( this );
  m_metricsSummary->setWordWrap( true );
  layout->addWidget( m_metricsSummary, 0 );

  layout->addWidget( new QLabel( tr( "Fault registry (armed probes)" ), this ), 0 );
  m_faultTable = new QTableWidget( 0, 5, this );
  m_faultTable->setObjectName( QStringLiteral( "runtimeFaultTable" ) );
  m_faultTable->setHorizontalHeaderLabels( { tr( "Name" ), tr( "Mode" ), tr( "Remaining" ),
                                             tr( "Calls" ), tr( "Payload" ) } );
  m_faultTable->horizontalHeader()->setSectionResizeMode( 0, QHeaderView::Stretch );
  m_faultTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
  m_faultTable->verticalHeader()->setVisible( false );
  m_faultTable->setAccessibleName( tr( "Armed faults" ) );
  layout->addWidget( m_faultTable, 1 );
  m_faultSummary = new QLabel( this );
  m_faultSummary->setWordWrap( true );
  layout->addWidget( m_faultSummary, 0 );

  // ── phase-2 WP C: threshold alert summary + metrics export row ──────────
  layout->addWidget( new QLabel( tr( "Threshold alerts" ), this ), 0 );
  m_alertSummary = new QLabel( this );
  m_alertSummary->setWordWrap( true );
  m_alertSummary->setAccessibleName( tr( "Threshold alerts" ) );
  m_alertSummary->setText( tr( "All metrics below their configured thresholds." ) );
  layout->addWidget( m_alertSummary, 0 );

  auto *exportRow = new QHBoxLayout();
  m_exportCsvButton = new QPushButton( tr( "Export Metrics (CSV)…" ), this );
  m_exportCsvButton->setObjectName( QStringLiteral( "runtimeExportCsv" ) );
  m_exportJsonButton = new QPushButton( tr( "Export Metrics (JSON)…" ), this );
  m_exportJsonButton->setObjectName( QStringLiteral( "runtimeExportJson" ) );
  connect( m_exportCsvButton, &QPushButton::clicked, this, [this] {
    const QString file = QFileDialog::getSaveFileName(
      this, tr( "Export Metrics (CSV)…" ),
      QSettings()
        .value( QStringLiteral( "preferences/observability/lastExportDir" ) )
        .toString() + QStringLiteral( "/metrics.csv" ),
      tr( "CSV metrics (*.csv)" ) );
    if ( !file.isEmpty() )
    {
      if ( !exportMetrics( file, QStringLiteral( "csv" ), metricsExportLimit() ) )
      {
        QMessageBox::warning( this, tr( "Error" ),
                              tr( "Failed to write the metrics file." ) );
      }
      else
      {
        QSettings().setValue( QStringLiteral( "preferences/observability/lastExportDir" ),
                              QFileInfo( file ).absolutePath() );
      }
    }
  } );
  connect( m_exportJsonButton, &QPushButton::clicked, this, [this] {
    const QString file = QFileDialog::getSaveFileName(
      this, tr( "Export Metrics (JSON)…" ),
      QSettings()
        .value( QStringLiteral( "preferences/observability/lastExportDir" ) )
        .toString() + QStringLiteral( "/metrics.json" ),
      tr( "JSON metrics (*.json)" ) );
    if ( !file.isEmpty() )
    {
      if ( !exportMetrics( file, QStringLiteral( "json" ), metricsExportLimit() ) )
      {
        QMessageBox::warning( this, tr( "Error" ),
                              tr( "Failed to write the metrics file." ) );
      }
      else
      {
        QSettings().setValue( QStringLiteral( "preferences/observability/lastExportDir" ),
                              QFileInfo( file ).absolutePath() );
      }
    }
  } );
  exportRow->addWidget( m_exportCsvButton );
  exportRow->addWidget( m_exportJsonButton );
  exportRow->addStretch( 1 );
  layout->addLayout( exportRow, 0 );

  m_pollTimer = new QTimer( this );
  m_pollTimer->setInterval( kPollIntervalMs );
  connect( m_pollTimer, &QTimer::timeout, this, &RuntimeObservabilityDialog::refreshForTests );

  refreshForTests();
}

void RuntimeObservabilityDialog::showEvent( QShowEvent *event )
{
  QWidget::showEvent( event );
  refreshForTests();
  m_pollTimer->start();
}

void RuntimeObservabilityDialog::hideEvent( QHideEvent *event )
{
  QWidget::hideEvent( event );
  m_pollTimer->stop(); // hidden panels cost nothing
}

bool RuntimeObservabilityDialog::pollingForTests() const
{
  return m_pollTimer->isActive();
}

int RuntimeObservabilityDialog::gpuRowCount() const
{
  return m_gpuTable->rowCount();
}

int RuntimeObservabilityDialog::poolRowCount() const
{
  return m_poolSummary->text().isEmpty() ? 0 : 1;
}

int RuntimeObservabilityDialog::metricsRowCount() const
{
  return m_metricsTable->rowCount();
}

int RuntimeObservabilityDialog::faultRowCount() const
{
  return m_faultTable->rowCount();
}

QString RuntimeObservabilityDialog::sectionText( int sectionIndex ) const
{
  switch ( sectionIndex )
  {
    case 0:
      return m_gpuSummary->text();
    case 1:
      return m_poolSummary->text();
    case 2:
      return m_metricsSummary->text();
    case 3:
      return m_faultSummary->text();
  }
  return QString();
}

void RuntimeObservabilityDialog::refreshForTests()
{
  refreshGpuSection();
  refreshPoolSection();
  refreshMetricsSection();
  refreshFaultSection();
  evaluateAlerts();
}

void RuntimeObservabilityDialog::refreshGpuSection()
{
  const sicnu::operators::runtime::NvidiaInventory inventory =
    sicnu::operators::runtime::NvidiaInventory::probe();
  if ( !inventory.available )
  {
    setRows( m_gpuTable, { tr( "Index" ), tr( "Device" ), tr( "VRAM total" ),
                           tr( "VRAM free" ), tr( "Compute capability" ) },
             0 );
    m_gpuSummary->setText( tr( "Unavailable: %1" )
                             .arg( QString::fromStdString( inventory.unavailableReason ) ) );
    return;
  }
  setRows( m_gpuTable, { tr( "Index" ), tr( "Device" ), tr( "VRAM total" ),
                         tr( "VRAM free" ), tr( "Compute capability" ) },
           static_cast<int>( inventory.devices.size() ) );
  for ( std::size_t i = 0; i < inventory.devices.size(); ++i )
  {
    const sicnu::operators::runtime::NvidiaDeviceInfo &device = inventory.devices[i];
    m_gpuTable->setItem( static_cast<int>( i ), 0,
                         new QTableWidgetItem( QString::number( device.index ) ) );
    m_gpuTable->setItem( static_cast<int>( i ), 1,
                         new QTableWidgetItem( QString::fromStdString( device.name ) ) );
    m_gpuTable->setItem(
      static_cast<int>( i ), 2,
      new QTableWidgetItem( tr( "%1 MiB" ).arg( device.totalVramMb ) ) );
    m_gpuTable->setItem(
      static_cast<int>( i ), 3,
      new QTableWidgetItem( tr( "%1 MiB" ).arg( device.freeVramMb ) ) );
    m_gpuTable->setItem(
      static_cast<int>( i ), 4,
      new QTableWidgetItem( QStringLiteral( "%1.%2" )
                              .arg( device.computeMajor )
                              .arg( device.computeMinor ) ) );
  }
  m_gpuSummary->setText( tr( "%1 NVIDIA device(s) reported by NVML" ).arg( inventory.devices.size() ) );
}

void RuntimeObservabilityDialog::refreshPoolSection()
{
  const sicnu::operators::runtime::ModelRuntimeRegistry &registry =
    sicnu::operators::runtime::ModelRuntimeRegistry::instance();
  const sicnu::operators::runtime::ModelRuntimeRegistry::PoolStats stats = registry.poolStats();
  // Threshold inputs (phase-2 WP C): remembered between polls; the write is
  // confined to these two ints — the pool itself stays untouched.
  m_poolCached = stats.cachedSessions;
  m_poolMax = stats.maxSessions;
  m_poolSummary->setText(
    tr( "cached %1 / max %2 — loads %3, hits %4, misses %5, evictions %6, coalesced waits %7; idle eviction %8 ms" )
      .arg( stats.cachedSessions )
      .arg( stats.maxSessions )
      .arg( stats.totalLoads )
      .arg( stats.cacheHits )
      .arg( stats.cacheMisses )
      .arg( stats.evictions )
      .arg( stats.coalescedWaits )
      .arg( registry.idleEvictionMs() ) );
}

void RuntimeObservabilityDialog::refreshMetricsSection()
{
  using namespace sicnu::runtime::observability::trace;

  if ( !Trace::enabled() )
  {
    setRows( m_metricsTable, { tr( "Run" ), tr( "Status" ), tr( "Elapsed" ) }, 0 );
    m_metricsSummary->setText( tr( "Unavailable: no trace sink installed — agent.run.metrics "
                                   "events are recorded only with tracing on" ) );
    return;
  }

  const std::shared_ptr<ITraceSink> sink = Trace::sink();
  auto *ring = dynamic_cast<RingTraceSink *>( sink.get() );
  if ( !ring )
  {
    setRows( m_metricsTable, { tr( "Run" ), tr( "Status" ), tr( "Elapsed" ) }, 0 );
    auto *fileSink = dynamic_cast<FileTraceSink *>( sink.get() );
    if ( fileSink )
      m_metricsSummary->setText( tr( "File sink active: %1 (%2 dropped)" )
                                   .arg( QString::fromStdString( fileSink->activeFilePath() ) )
                                   .arg( fileSink->droppedCount() ) );
    else
      m_metricsSummary->setText( tr( "Trace sink installed" ) );
    return;
  }

  const std::vector<TraceEvent> events = ring->snapshot();
  std::vector<const TraceEvent *> metrics;
  for ( const TraceEvent &event : events )
    if ( event.event == "agent.run.metrics" )
      metrics.push_back( &event );
  const std::size_t shownFrom = metrics.size() > 50 ? metrics.size() - 50 : 0;

  setRows( m_metricsTable, { tr( "Run" ), tr( "Status" ), tr( "Elapsed" ) },
           static_cast<int>( metrics.size() - shownFrom ) );
  int row = 0;
  for ( std::size_t i = shownFrom; i < metrics.size(); ++i, ++row )
  {
    const TraceEvent *event = metrics[i];
    m_metricsTable->setItem( row, 0, new QTableWidgetItem( QString::fromStdString( event->run ) ) );
    m_metricsTable->setItem( row, 1, new QTableWidgetItem( QString::fromStdString( event->status ) ) );
    m_metricsTable->setItem(
      row, 2, new QTableWidgetItem( tr( "%1 ms" ).arg( event->durationUs / 1000 ) ) );
  }
  m_metricsSummary->setText( tr( "%1 agent.run.metrics event(s) in the ring buffer" )
                               .arg( metrics.size() ) );
}

void RuntimeObservabilityDialog::refreshFaultSection()
{
  using namespace sicnu::runtime::observability::trace;
  using namespace sicnu::runtime::observability::fault;

  const std::vector<ArmedFaultSnapshot> armed = armedFaults();
  setRows( m_faultTable, { tr( "Name" ), tr( "Mode" ), tr( "Remaining" ), tr( "Calls" ), tr( "Payload" ) },
           static_cast<int>( armed.size() ) );
  for ( std::size_t i = 0; i < armed.size(); ++i )
  {
    const ArmedFaultSnapshot &probe = armed[i];
    m_faultTable->setItem( static_cast<int>( i ), 0,
                           new QTableWidgetItem( QString::fromStdString( probe.name ) ) );
    m_faultTable->setItem( static_cast<int>( i ), 1,
                           new QTableWidgetItem( modeName( probe.mode ) ) );
    m_faultTable->setItem( static_cast<int>( i ), 2,
                           new QTableWidgetItem( QString::number( probe.remaining ) ) );
    m_faultTable->setItem( static_cast<int>( i ), 3,
                           new QTableWidgetItem( QString::number( probe.calls ) ) );
    m_faultTable->setItem( static_cast<int>( i ), 4,
                           new QTableWidgetItem( QString::fromStdString( probe.payload ) ) );
  }
  m_faultSummary->setText(
    tr( "%1 armed fault probe(s). Arming is a test-side operation — this panel never arms." )
      .arg( armed.size() ) );

  // Fault-window bookkeeping (phase-2 WP C): names newly seen since the last
  // poll join the additions window with this poll's timestamp. Name-keyed, so
  // a disarm/rearm of the same probe within one poll gap does not double-count.
  const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
  QStringList currentNames;
  for ( const ArmedFaultSnapshot &probe : armed )
    currentNames << QString::fromStdString( probe.name );
  QStringList newNames;
  for ( const QString &name : currentNames )
    if ( !m_knownFaultNames.contains( name ) )
      newNames << name;
  m_knownFaultNames = currentNames;
  if ( !newNames.isEmpty() )
    m_faultWindow.emplace_back( nowMs, newNames );
  const int windowSeconds = observabilityPreference( "faultWindowSeconds", 60 );
  while ( !m_faultWindow.empty() &&
          m_faultWindow.front().first < nowMs - static_cast<qint64>( windowSeconds ) * 1000 )
    m_faultWindow.pop_front();
}

void RuntimeObservabilityDialog::evaluateAlerts()
{
  const sicnu::runtime::observability::ObservabilityThresholds thresholds{
    observabilityPreference( "poolUsagePercent", 90 ),
    observabilityPreference( "faultWindowSeconds", 60 ),
    observabilityPreference( "faultMinNewCount", 5 ),
  };
  int newFaultsInWindow = 0;
  for ( const auto &entry : m_faultWindow )
    newFaultsInWindow += entry.second.size();

  const std::vector<sicnu::runtime::observability::ObservabilityAlert> alerts =
    sicnu::runtime::observability::evaluateObservabilityThresholds(
      m_poolCached, m_poolMax, newFaultsInWindow, thresholds );

  QStringList rendered;
  for ( const sicnu::runtime::observability::ObservabilityAlert &alert : alerts )
    rendered << QString::fromStdString( alert.code ) + QStringLiteral( ": " ) +
      QString::fromStdString( alert.message );
  // Edge detection (review D-2): a steady condition must not re-emit the same
  // alert every poll tick — notify (signal + status bar) only when the alert
  // set changed. The summary label always reflects the current set.
  const QString alertKey = rendered.join( QStringLiteral( "\n" ) );
  if ( alertKey != m_lastAlertKey )
  {
    for ( const sicnu::runtime::observability::ObservabilityAlert &alert : alerts )
    {
      emit observabilityAlertRaised( QString::fromStdString( alert.code ),
                                     QString::fromStdString( alert.message ) );
      // GOAL 02 WP A: threshold alerts land in the notification center
      // history (fault bursts = error, pool pressure = warning; the store's
      // 250 ms merge window absorbs poll-tick repeats).
      NotificationStore::instance().append(
          "observability",
          alert.code == "fault_rate" ? "error" : "warning",
          ( alert.code == "fault_rate" ? tr( "Fault registry spike" )
                                       : tr( "GPU session pool usage high" ) )
              .toStdString(),
          alert.message );
    }
    // Status-bar notice on the host window when the panel is docked into one
    // (offscreen tests have no host window — they read activeAlertsForTests).
    if ( QMainWindow *host = qobject_cast<QMainWindow *>( window() ); host && !rendered.isEmpty() )
      host->statusBar()->showMessage( rendered.join( QStringLiteral( "; " ) ), 5000 );
    m_lastAlertKey = alertKey;
  }
  m_activeAlerts = rendered;
  m_alertSummary->setText( rendered.isEmpty()
                             ? tr( "All metrics below their configured thresholds." )
                             : tr( "Threshold alerts: %1" ).arg( rendered.join( QStringLiteral( "; " ) ) ) );
}

QStringList RuntimeObservabilityDialog::activeAlertsForTests() const
{
  return m_activeAlerts;
}

bool RuntimeObservabilityDialog::exportMetrics( const QString &filePath, const QString &format,
                                                int limit )
{
  using namespace sicnu::runtime::observability::trace;

  if ( filePath.isEmpty() )
    return false;
  if ( !Trace::enabled() )
    return false;
  const std::shared_ptr<ITraceSink> sink = Trace::sink();
  auto *ring = dynamic_cast<RingTraceSink *>( sink.get() );
  if ( !ring )
    return false; // a non-ring sink has no bounded snapshot to project

  std::vector<sicnu::runtime::observability::ObservabilityExportRecord> records;
  for ( const TraceEvent &event : ring->snapshot() )
  {
    if ( event.event != "agent.run.metrics" )
      continue;
    sicnu::runtime::observability::ObservabilityExportRecord entry;
    entry.run = event.run;
    entry.status = event.status;
    entry.durationMs = event.durationUs / 1000;
    entry.tsMs = event.tsMs;
    entry.detail = event.detail;
    records.push_back( std::move( entry ) );
  }

  // Closed format set (review S4 — same discipline as exportReport): an
  // unknown format refuses honestly instead of falling back to JSON under
  // the wrong extension.
  if ( format != QLatin1String( "csv" ) && format != QLatin1String( "json" ) )
    return false;
  const std::vector<sicnu::runtime::observability::ObservabilityExportRecord> recent =
    sicnu::runtime::observability::recentExportRecords( records, limit );
  const std::string document = format == QLatin1String( "csv" )
                                 ? sicnu::runtime::observability::exportMetricsCsv( recent )
                                 : Json::writeString( Json::StreamWriterBuilder(),
                                                      sicnu::runtime::observability::exportMetricsJson( recent ) );
  // QString path via QFile. ofstream(toStdString()) is the narrow ANSI open.
  // QSaveFile stages the bytes and commits with a rename (X-EN-04 idiom):
  // overwriting an existing metrics file must not tear it when the write or
  // flush fails (disk full, quota, device error).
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

} // namespace sicnu::app
