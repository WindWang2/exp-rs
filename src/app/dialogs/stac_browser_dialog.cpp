// stac_browser_dialog.cpp — STAC Catalog Browser Dialog
#include "stac_browser_dialog.h"
#include <gdal.h>
#include <QPointer>
#include <QApplication>
#include "dialog_help_catalog.h"
#include "dialog_utils.h"
#include "stac_client.h"
#include "widgets/rs_scan_pool.h"           // track 02 WP D: bounded UI-scan pool
#include "app/workbench/marshal_ui.h"
#include "geospatial/cog/cog_batch.h"       // phase-2 WP D: add-only batch entry
#include "geospatial/cog/cog_remote.h"
#include "geospatial/remote/process_network_policy.h"
#include "geospatial/remote/safe_remote_open.h"
#include "design_tokens.h"

#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QFrame>
#include <QFileDialog>
#include <QFile>
#include <QSaveFile>
#include <QLabel>
#include <QHeaderView>
#include <QMessageBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>

#include <qgsmapcanvas.h>
#include <qgsrasterlayer.h>
#include <qgsproject.h>

StacBrowserDialog::StacBrowserDialog( QgsMapCanvas *canvas, QWidget *parent )
  : QDialog( parent )
  , m_canvas( canvas )
  , m_stacClient( new StacClient( this ) )
{
  setWindowTitle( tr( "STAC Data Browser" ) );
  SicnuUi::polishDialog( this, 720 );
  SicnuDialogHelp::applyDialogChrome( this, QStringLiteral( "stac_browser" ) );
  resize( 820, 620 );
  setupUi();
  connect( m_stacClient, &StacClient::searchCompleted,
           this, &StacBrowserDialog::onSearchCompleted );
  // #1789: a searchNext() that cannot continue terminates HERE (the client
  // never emits searchCompleted for it) — settle the pending More state so
  // the button can never stay disabled forever.
  connect( m_stacClient, &StacClient::searchNextUnavailable, this,
           [this]( const QString & ) {
             m_awaitingAppend = false;
             m_moreButton->setEnabled( false );
             m_moreButton->hide();
           } );
  // A dropped delivery (superseded generation, dialog hidden mid-fetch)
  // also terminates any pending append — a later landing must replace, not
  // append into the superseded query's rows. The button is settled too
  // (R1 S3: reopen-with-dropped-fetch left More visible-disabled).
  connect( m_stacClient, &StacClient::searchDropped, this,
           [this]( const QString & ) {
             m_awaitingAppend = false;
             m_moreButton->setEnabled( false );
           } );
}

void StacBrowserDialog::hideEvent( QHideEvent *event )
{
  // F-04 (ui-backend-state-parity-r4): the dialog leaving view ends its
  // queries logically — hideEvent (not closeEvent) because Esc/reject()/done()
  // hide a QDialog without ever delivering a close event, and a closed dialog
  // hides too. Replies landing afterwards are dropped by the client's
  // generation check (searchDropped trace) instead of mutating hidden state.
  m_stacClient->cancelInFlight();
  // Track 02 WP D: hiding marks the page's COG validation generation stale.
  // Workers stop at their next kernel phase boundary via options.cancelled
  // and the landing is dropped — a hidden panel never starts NEW network
  // work or keeps one past the boundary; reads already in flight stay
  // bounded by the transport's per-request timeouts.
  sicnu::app::RsScanPool::instance().cancel( m_cogGeneration, this );
  // The phase-2 batch shares the same generation discipline.
  cancelCogBatch();
  QDialog::hideEvent( event );
}

void StacBrowserDialog::setupUi()
{
  auto *mainLayout = SicnuUi::makeDialogRootLayout( this );
  mainLayout->addWidget( SicnuUi::makeHintLabel(
    this, tr( "Workflow: fill in the catalog and spatio-temporal filters → search → select results → load assets into the project." ) ) );

  QFrame *querySec = SicnuUi::makeSection( this, tr( "Search Criteria" ) );
  auto *formLayout = new QFormLayout();
  formLayout->setContentsMargins( 0, 0, 0, 0 );
  formLayout->setHorizontalSpacing( 12 );
  formLayout->setVerticalSpacing( 8 );
  m_endpointEdit = new QLineEdit( QStringLiteral( "https://earth-search.aws.element84.com/v1" ), querySec );
  m_collectionEdit = new QLineEdit( QStringLiteral( "sentinel-2-l2a" ), querySec );
  m_datetimeEdit = new QLineEdit( querySec );
  m_bboxEdit = new QLineEdit( querySec );
  m_bboxEdit->setPlaceholderText( tr( "min_lon,min_lat,max_lon,max_lat" ) );
  m_moreButton = new QPushButton( tr( "More Results" ), querySec );
  m_moreButton->setToolTip( tr( "Load the next page of search results." ) );
  m_moreButton->hide();
  connect( m_moreButton, &QPushButton::clicked, this, [this]() {
      m_moreButton->setEnabled( false );
      // The completion of THIS click appends (#1788); a terminal
      // searchNextUnavailable settles it even when no page comes back.
      m_awaitingAppend = true;
      m_stacClient->searchNext();
  } );
  SicnuDialogHelp::tip( m_endpointEdit, tr( "STAC API root URL." ) );
  SicnuDialogHelp::tip( m_collectionEdit, tr( "Collection ID, e.g. sentinel-2-l2a." ) );
  SicnuDialogHelp::tip( m_datetimeEdit, tr( "Time filter (ISO)." ) );
  SicnuDialogHelp::tip( m_bboxEdit, tr( "Spatial extent." ) );
  formLayout->addRow( tr( "Endpoint" ), m_endpointEdit );
  formLayout->addRow( tr( "Collection" ), m_collectionEdit );
  formLayout->addRow( tr( "Time (Datetime)" ), m_datetimeEdit );
  formLayout->addRow( tr( "Bounding Box" ), m_bboxEdit );
  qobject_cast<QVBoxLayout *>( querySec->layout() )->addLayout( formLayout );

  m_searchButton = new QPushButton( tr( "Search" ), querySec );
  SicnuUi::markPrimary( m_searchButton );
  SicnuDialogHelp::tip( m_searchButton, tr( "Search STAC items with filters." ) );
  connect( m_searchButton, &QPushButton::clicked, this, &StacBrowserDialog::searchCatalog );
  SicnuUi::markSecondary( m_moreButton );
  auto *searchRow = new QWidget( querySec );
  auto *searchRowLayout = new QHBoxLayout( searchRow );
  searchRowLayout->setContentsMargins( 0, 0, 0, 0 );
  searchRowLayout->addWidget( m_searchButton, 1 );
  searchRowLayout->addWidget( m_moreButton );
  qobject_cast<QVBoxLayout *>( querySec->layout() )->addWidget( searchRow );
  mainLayout->addWidget( querySec );

  QFrame *resSec = SicnuUi::makeSection( this, tr( "Search Results" ) );
  m_resultsTable = new QTableWidget( resSec );
  m_resultsTable->setColumnCount( 5 );
  m_resultsTable->setHorizontalHeaderLabels(
    { tr( "ID" ), tr( "Collections" ), tr( "Time" ), tr( "Assets" ), tr( "COG" ) } );
  m_resultsTable->horizontalHeader()->setStretchLastSection( true );
  m_resultsTable->setSelectionBehavior( QAbstractItemView::SelectRows );
  m_resultsTable->setSelectionMode( QAbstractItemView::SingleSelection );
  m_resultsTable->setMinimumHeight( 200 );
  SicnuDialogHelp::tip( m_resultsTable, tr( "Search results. Select a row to load the assets." ) );
  qobject_cast<QVBoxLayout *>( resSec->layout() )->addWidget(  m_resultsTable );

  auto *actRow = new QHBoxLayout();
  m_loadButton = new QPushButton( tr( "Load Selected Assets" ), resSec );
  m_loadButton->setEnabled( false );
  SicnuUi::markPrimary( m_loadButton );
  SicnuDialogHelp::tip( m_loadButton, tr( "Loads into the current project (network required)." ) );
  connect( m_loadButton, &QPushButton::clicked, this, &StacBrowserDialog::loadSelectedAsset );
  actRow->addWidget( m_loadButton );
  actRow->addStretch();
  auto *helpBtn = new QPushButton( tr( "Help" ), resSec );
  SicnuUi::markSecondary( helpBtn );
  connect( helpBtn, &QPushButton::clicked, this, [this]() {
    SicnuDialogHelp::showToolHelp( this, QStringLiteral( "stac_browser" ), windowTitle() );
  } );
  actRow->addWidget( helpBtn );
  qobject_cast<QVBoxLayout *>( resSec->layout() )->addLayout( actRow );

  // Phase-2 WP D: batch COG validation row (whole page / whole item), its
  // progress line + cancel, and the JSON export of the latest batch result.
  auto *batchRow = new QHBoxLayout();
  m_batchPageButton = new QPushButton( tr( "Validate Page COGs" ), resSec );
  m_batchPageButton->setObjectName( QStringLiteral( "stacBatchPage" ) );
  SicnuUi::markSecondary( m_batchPageButton );
  connect( m_batchPageButton, &QPushButton::clicked, this,
           &StacBrowserDialog::validatePageCogs );
  m_batchItemButton = new QPushButton( tr( "Validate Item COGs" ), resSec );
  m_batchItemButton->setObjectName( QStringLiteral( "stacBatchItem" ) );
  SicnuUi::markSecondary( m_batchItemButton );
  connect( m_batchItemButton, &QPushButton::clicked, this, [this]() {
    validateSelectedItemCogs();
  } );
  m_batchCancelButton = new QPushButton( tr( "Cancel COG Batch" ), resSec );
  m_batchCancelButton->setObjectName( QStringLiteral( "stacBatchCancel" ) );
  m_batchCancelButton->hide();
  connect( m_batchCancelButton, &QPushButton::clicked, this,
           &StacBrowserDialog::cancelCogBatch );
  m_batchExportButton = new QPushButton( tr( "Export Batch Report (JSON)…" ), resSec );
  m_batchExportButton->setObjectName( QStringLiteral( "stacBatchExport" ) );
  m_batchExportButton->setEnabled( false );
  connect( m_batchExportButton, &QPushButton::clicked, this, [this]() {
    const QString file = QFileDialog::getSaveFileName(
      this, tr( "Export Batch Report (JSON)…" ), QStringLiteral( "cog-batch-report.json" ),
      tr( "JSON report (*.json)" ) );
    if ( file.isEmpty() )
      return;
    if ( !exportCogBatchReport( file ) )
      QMessageBox::warning( this, tr( "Error" ),
                            tr( "Failed to write the batch report." ) );
  } );
  m_batchProgressLabel = new QLabel( resSec );
  m_batchProgressLabel->setWordWrap( true );
  batchRow->addWidget( m_batchPageButton );
  batchRow->addWidget( m_batchItemButton );
  batchRow->addWidget( m_batchCancelButton );
  batchRow->addWidget( m_batchExportButton );
  batchRow->addStretch();
  qobject_cast<QVBoxLayout *>( resSec->layout() )->addLayout( batchRow );
  qobject_cast<QVBoxLayout *>( resSec->layout() )->addWidget( m_batchProgressLabel );
  mainLayout->addWidget( resSec, 1 );
}

void StacBrowserDialog::searchCatalog()
{
    const QString endpoint = m_endpointEdit->text().trimmed();
    if (endpoint.isEmpty()) {
        QMessageBox::warning(this, tr("Error"), tr("STAC endpoint is required."));
        return;
    }

    QStringList bbox;
    const QString bboxText = m_bboxEdit->text().trimmed();
    if (!bboxText.isEmpty())
        bbox = bboxText.split(QLatin1Char(','));

    m_searchButton->setEnabled(false);
    m_searchButton->setText(tr("Searching..."));
    // A fresh search replaces the listing (#1788) — even if its completion
    // races a More click's landing, the newest user intent wins.
    m_awaitingAppend = false;
    m_stacClient->search(endpoint, m_collectionEdit->text().trimmed(),
                         m_datetimeEdit->text().trimmed(), bbox);
}

void StacBrowserDialog::onSearchCompleted(const QVariantList &features, const QString &error,
                                          const QUrl &nextPage)
{
    m_searchButton->setEnabled(true);
    m_searchButton->setText(tr("Search"));

    if (!error.isEmpty()) {
        // A failed search terminates its pending append (#1789). A failed
        // NEXT page keeps the current rows and lets More retry (the current
        // page's continuation is still valid); a failed fresh search has no
        // continuation at all — hide More so it can never fire a stranded
        // no-op click.
        if (m_awaitingAppend) {
            m_awaitingAppend = false;
            m_moreButton->setEnabled(true);
            m_moreButton->show();
        } else {
            m_moreButton->setEnabled(false);
            m_moreButton->hide();
        }
        QMessageBox::warning(this, tr("Search Failed"), error);
        return;
    }

    // #1788: a More click lands as an APPEND — the earlier pages stay in
    // the table; a fresh search replaces the listing.
    const bool append = m_awaitingAppend;
    m_awaitingAppend = false;
    populateResults(features, append);

    // STAC pagination (#634): offer the next page when the server provides
    // a `next` link - the fixed limit previously hid everything past page 1.
    m_moreButton->setEnabled( nextPage.isValid() && !nextPage.isEmpty() );
    m_moreButton->setVisible( nextPage.isValid() && !nextPage.isEmpty() );
}

void StacBrowserDialog::populateResults(const QVariantList &features, bool append)
{
    if (!append) {
        m_resultsTable->setRowCount(0);
        m_featureData.clear();
        // A fresh page invalidates the row mapping an in-flight batch would
        // land against (review A-4): stop the batch and supersede its
        // generation so a late landing can never paint stale verdicts onto
        // same-URL rows of the new page.
        cancelCogBatch();
        m_cogBatchGeneration = sicnu::app::RsScanPool::instance().nextGeneration(this);
        if (m_cogBatchRunning) {
            m_cogBatchRunning = false;
            m_batchCancelButton->hide();
            m_batchPageButton->setEnabled(true);
            m_batchItemButton->setEnabled(true);
            m_batchProgressLabel->setText(tr("COG batch superseded by a new search."));
        }
    }
    const int startRow = m_featureData.size();
    m_resultsTable->setRowCount(startRow + features.size());

    for (int i = 0; i < features.size(); ++i) {
        const int row = startRow + i;
        const QVariantMap feature = features[i].toMap();
        m_featureData.append(feature);

        const QString id = feature.value(QStringLiteral("id")).toString();
        const QVariantMap props = feature.value(QStringLiteral("properties")).toMap();
        const QString datetime = props.value(QStringLiteral("datetime")).toString();
        const QVariantMap assets = feature.value(QStringLiteral("assets")).toMap();

        m_resultsTable->setItem(row, 0, new QTableWidgetItem(id));
        const QString collection = feature.value(QStringLiteral("collection")).toString();
        m_resultsTable->setItem(row, 1, new QTableWidgetItem(
          collection.isEmpty() ? m_collectionEdit->text() : collection));
        m_resultsTable->setItem(row, 2, new QTableWidgetItem(datetime));
        m_resultsTable->setItem(row, 3, new QTableWidgetItem(QString::number(assets.size())));
        m_resultsTable->setItem(row, 4, new QTableWidgetItem(tr("checking")));
        m_resultsTable->item(row, 4)->setForeground(
            SicnuUi::Tokens::themeIsDark(this) ? SicnuUi::Tokens::Dark::inkSecondary
                                               : SicnuUi::Tokens::Light::inkSecondary);
    }

    m_loadButton->setEnabled(!m_featureData.isEmpty());

    // Track 02 WP D: async COG validation per row — concurrency is bounded
    // by the sanctioned scan pool's workers (2, inside the GOAL cap of 4
    // concurrent validations); per-asset probe budget 20 s inside the kernel
    // entry. ONE generation per page: rows share it, so a landing after the
    // next page (or after hide) reads stale instead of superseding its
    // siblings' in-flight work.
    sicnu::app::RsScanPool &pool = sicnu::app::RsScanPool::instance();
    m_cogGeneration = pool.nextGeneration(this);
    for (int i = 0; i < features.size(); ++i)
        scheduleCogValidationForRow(startRow + i, m_cogGeneration);
}

void StacBrowserDialog::scheduleCogValidationForRow(int row, quint64 generation)
{
    if (row < 0 || row >= m_featureData.size())
        return;
    if ( QTableWidgetItem *badge = m_resultsTable->item( row, 4 ) )
        badge->setData( Qt::UserRole + 1, static_cast<qulonglong>( generation ) );

    const QString vsicurl =
        StacClient::selectCogHref(QJsonObject::fromVariantMap(m_featureData[row]));
    if (vsicurl.isEmpty())
    {
        // No COG-like asset in the item: honest badge, no network work.
        setCogBadge(row, tr("not-applicable"),
                    SicnuUi::Tokens::themeIsDark(this) ? SicnuUi::Tokens::Dark::inkSecondary
                                                       : SicnuUi::Tokens::Light::inkSecondary);
        return;
    }

    ++m_cogValidationsInFlight;
    QPointer<StacBrowserDialog> self(this);
    // selectCogHref returns the LOAD path (/vsicurl/<href>); the validator
    // entry takes the plain origin URL and applies /vsicurl/ itself.
    const QString originUrl = vsicurl.startsWith(QStringLiteral("/vsicurl/"))
                                  ? vsicurl.mid(QStringLiteral("/vsicurl/").size())
                                  : vsicurl;
    const std::string urlStd = originUrl.toStdString();
    // Owner key captured on the GUI thread (review-S3 discipline — the pool's
    // isStale map is keyed by raw address; reading QPointer internals on a
    // worker thread would race with GUI-thread destruction).
    const void *cogOwnerKey = static_cast<const void *>( this );
    sicnu::app::RsScanPool::instance().pool().start(
      [self, generation, cogOwnerKey, urlStd, row]() {
        sicnu::geo::CogRemoteOptions options;
        options.timeoutSeconds = 20; // probe budget: 20 s (ADR 0139 typed probe)
        // OCR-D-003: follow the process private-network policy (desktop engages
        // it at startup). Explicit true keeps badges fail-closed even if a
        // host forgot to engage the process flag.
        options.blockPrivateNetworks =
          sicnu::geo::network_policy::processPrivateNetworkBlockingEngaged();
        // A canceled/superseded generation frees its worker at the next
        // kernel boundary instead of running every remaining phase; reads
        // already in flight stay bounded by per-request transport timeouts.
        options.cancelled = [generation, cogOwnerKey]() {
            return sicnu::app::RsScanPool::instance().isStale(generation, cogOwnerKey);
        };
        const sicnu::geo::CogRemoteReport report =
            sicnu::geo::validateCogRemote(urlStd, options);
        // R2-02: marshal to qApp instead of dereferencing the QPointer on
        // this pool thread; the queued lambda runs on the GUI thread where
        // its `if (!self)` guard is synchronized with destruction.
        sicnu::app::ui_callback::marshalTo(qApp, [self, generation, row, report]() {
            if (!self)
                return;
            // The in-flight count is bookkept on the GUI thread only: every
            // delivered-or-stale landing decrements exactly once.
            --self->m_cogValidationsInFlight;
            if (sicnu::app::RsScanPool::instance().isStale(generation, self.data()))
            {
                // Superseded page or hidden dialog: the row must never sit
                // at "checking" forever — a stale landing is still a
                // terminal answer ("no verdict was produced for this row").
                // Write it only while the row still belongs to this generation;
                // after a newer search the same row number is a different item.
                const QTableWidgetItem *badge =
                    row >= 0 && row < self->m_resultsTable->rowCount()
                        ? self->m_resultsTable->item( row, 4 )
                        : nullptr;
                if ( badge && badge->data( Qt::UserRole + 1 ).toULongLong() == generation )
                {
                    self->setCogBadge(row, QStringLiteral("—"),
                                      SicnuUi::Tokens::themeIsDark(self.data())
                                          ? SicnuUi::Tokens::Dark::inkSecondary
                                          : SicnuUi::Tokens::Light::inkSecondary);
                }
                return;
            }
            const bool dark = SicnuUi::Tokens::themeIsDark(self.data());
            if (report.state == "pass")
            {
                self->setCogBadge(row, StacBrowserDialog::tr("pass"), SicnuUi::Tokens::statusOk(dark));
            }
            else if (report.state == "fail")
            {
                self->setCogBadge(row, StacBrowserDialog::tr("fail: %1")
                                          .arg(QString::fromStdString(report.reason)),
                                  SicnuUi::Tokens::statusError(dark));
            }
            else if (report.state == "not-applicable")
            {
                self->setCogBadge(row, StacBrowserDialog::tr("not-applicable"),
                                  dark ? SicnuUi::Tokens::Dark::inkSecondary
                                       : SicnuUi::Tokens::Light::inkSecondary);
            }
            else
            {
                self->setCogBadge(row, StacBrowserDialog::tr("unreachable: %1")
                                          .arg(QString::fromStdString(report.reason)),
                                  SicnuUi::Tokens::statusError(dark));
            }
        });
    });
}

void StacBrowserDialog::setCogBadge(int row, const QString &text, const QColor &color)
{
    if (row < 0 || row >= m_resultsTable->rowCount())
        return;
    QTableWidgetItem *item = m_resultsTable->item(row, 4);
    if (!item)
    {
        item = new QTableWidgetItem(text);
        m_resultsTable->setItem(row, 4, item);
    }
    else
    {
        item->setText(text);
    }
    item->setForeground(color);
}

QString StacBrowserDialog::cogBadgeForRow(int row) const
{
    if (row < 0 || row >= m_resultsTable->rowCount())
        return QString();
    const QTableWidgetItem *item = m_resultsTable->item(row, 4);
    return item ? item->text() : QString();
}

void StacBrowserDialog::loadSelectedAsset()
{
    const int row = m_resultsTable->currentRow();
    if (row < 0 || row >= m_featureData.size()) {
        QMessageBox::warning(this, tr("Error"), tr("Select a STAC item first."));
        return;
    }

    const QVariantMap feature = m_featureData[row];
    const QString vsicurl = StacClient::selectCogHref(QJsonObject::fromVariantMap(feature));

    if (vsicurl.isEmpty()) {
        QMessageBox::warning(this, tr("Error"), tr("No COG asset found in selected item."));
        return;
    }

    // Route through main shell Data/Display seam (ADR 0010 Wave B) — no raw addMapLayer.
    // The COG VALIDATION open happens OFF the GUI thread (#634): a
    // /vsicurl/ source on a cold cache did synchronous network round trips
    // inside the click slot. The worker pre-opens the dataset (validates
    // + warms GDAL caches); registration still runs on the GUI thread
    // (DataManager is thread-affine).
    if ( auto *mw = parentWidget() )
    {
        QApplication::setOverrideCursor( Qt::WaitCursor );
        setEnabled( false );
        QPointer<QWidget> safeMw( mw );
        QPointer<StacBrowserDialog> safeSelf( this );
        // Sanctioned-pool contract (#2311 X-UI-04-F01): one-shot asset
        // loads go through the same bounded RsScanPool as the validation
        // probes, not the unbounded global pool.
        sicnu::app::RsScanPool::instance().pool().start( [safeSelf, safeMw, vsicurl]() {
            // OCR-D-002: never raw-open /vsicurl/ — go through the guarded
            // safeRemoteRasterPath authority (range cache + egress).
            sicnu::geo::network_policy::ensureGuardedRangeCacheInstalled();
            const auto safe =
              sicnu::geo::remote::safeRemoteRasterPath( vsicurl.toStdString() );
            QString openPath;
            QString refusal;
            bool openable = false;
            if ( !safe.ok() )
            {
                refusal = QStringLiteral( "%1: %2" )
                            .arg( QString::fromUtf8( safe.code() ),
                                  QString::fromStdString( safe.message ) );
            }
            else
            {
                openPath = QString::fromStdString( safe.path );
                GDALAllRegister();
                GDALDatasetH ds = GDALOpenEx( openPath.toUtf8().constData(),
                                              GDAL_OF_RASTER | GDAL_OF_READONLY,
                                              nullptr, nullptr, nullptr );
                openable = ds != nullptr;
                if ( ds )
                    GDALClose( ds );
                if ( !openable )
                    refusal = QStringLiteral( "Failed to load COG from STAC asset." );
            }
            QMetaObject::invokeMethod( qApp, [safeSelf, safeMw, openPath, openable, refusal]() {
                QApplication::restoreOverrideCursor();
                if ( !safeSelf || !safeMw )
                    return;
                safeSelf->setEnabled( true );
                if ( !openable )
                {
                    QMessageBox::warning( safeSelf, safeSelf->tr( "Error" ),
                                          refusal.isEmpty()
                                            ? safeSelf->tr( "Failed to load COG from STAC asset." )
                                            : refusal );
                    return;
                }
                bool ok = false;
                if ( !QMetaObject::invokeMethod( safeMw.data(), "loadDataLayer", Qt::DirectConnection,
                                                 Q_RETURN_ARG( bool, ok ),
                                                 Q_ARG( QString, openPath ) ) || !ok )
                {
                    QMessageBox::warning( safeSelf, safeSelf->tr( "Error" ),
                                          safeSelf->tr( "Failed to register/display STAC COG via Data Manager." ) );
                    return;
                }
                if ( safeSelf->m_canvas )
                    safeSelf->m_canvas->zoomToFullExtent();
                safeSelf->accept();
            } );
        } );
        return;
    }

    // Headless / no main window: best-effort open via the same safe path.
    sicnu::geo::network_policy::ensureGuardedRangeCacheInstalled();
    const auto safeHeadless =
      sicnu::geo::remote::safeRemoteRasterPath( vsicurl.toStdString() );
    if ( !safeHeadless.ok() )
    {
        QMessageBox::warning(
          this, tr( "Error" ),
          tr( "%1: %2" )
            .arg( QString::fromUtf8( safeHeadless.code() ),
                  QString::fromStdString( safeHeadless.message ) ) );
        return;
    }
    const QString openPath = QString::fromStdString( safeHeadless.path );
    auto *layer = new QgsRasterLayer( openPath, feature.value( QStringLiteral( "id" ) ).toString() );
    if ( !layer->isValid() )
    {
        delete layer;
        QMessageBox::warning( this, tr( "Error" ), tr( "Failed to load COG from STAC asset." ) );
        return;
    }
    QgsProject::instance()->addMapLayer( layer );
    if ( m_canvas )
        m_canvas->setExtent( layer->extent() );
    accept();
}
// ── phase-2 WP D: batch COG validation (whole page / whole item) ────────────

namespace
{
/// Every COG-like asset href declared by one STAC item: http/https only
/// (the shared egress policy via validateAssetHref), COG-ish media (.tif/
/// .tiff name or a tiff media type). Order = the item's asset-key order.
QStringList cogAssetHrefs( const QVariantMap &feature )
{
    QStringList urls;
    const QVariantMap assets = feature.value( QStringLiteral( "assets" ) ).toMap();
    for ( auto it = assets.constBegin(); it != assets.constEnd(); ++it )
    {
        const QVariantMap asset = it.value().toMap();
        const QString href = asset.value( QStringLiteral( "href" ) ).toString();
        if ( href.isEmpty() || !StacClient::validateAssetHref( href ).isEmpty() )
            continue;
        const QString type = asset.value( QStringLiteral( "type" ) ).toString();
        const bool tifish = href.endsWith( QLatin1String( ".tif" ), Qt::CaseInsensitive ) ||
                            href.endsWith( QLatin1String( ".tiff" ), Qt::CaseInsensitive ) ||
                            type.contains( QLatin1String( "tiff" ), Qt::CaseInsensitive );
        if ( !tifish )
            continue;
        urls << href;
    }
    return urls;
}

/// The plain origin form of a selectCogHref/asset href (the kernel applies
/// /vsicurl/ itself).
QString originUrl( const QString &href )
{
    return href.startsWith( QStringLiteral( "/vsicurl/" ) )
               ? href.mid( QStringLiteral( "/vsicurl/" ).size() )
               : href;
}
} // namespace

QStringList StacBrowserDialog::collectPageCogUrls() const
{
    QStringList urls;
    for ( const QVariantMap &feature : m_featureData )
    {
        const QStringList hrefs = cogAssetHrefs( feature );
        if ( !hrefs.isEmpty() )
            urls << originUrl( StacClient::selectCogHref(
                QJsonObject::fromVariantMap( feature ) ) );
    }
    return urls;
}

QStringList StacBrowserDialog::collectItemCogUrls( int row ) const
{
    if ( row < 0 || row >= m_featureData.size() )
        return {};
    QStringList urls;
    for ( const QString &href : cogAssetHrefs( m_featureData[row] ) )
        urls << originUrl( href );
    return urls;
}

void StacBrowserDialog::validatePageCogs()
{
    // The GOAL's cap of 4 concurrent COG validations covers the batch AND the
    // automatic per-row checks together (review A-3): a launch during
    // in-flight per-row work would stack 4 batch workers on top of them.
    if ( m_cogBatchRunning || m_cogValidationsInFlight > 0 )
    {
        m_batchProgressLabel->setText(
            tr( "COG checks are still running — start the batch once they finish." ) );
        return;
    }
    launchCogBatch( collectPageCogUrls() );
}

void StacBrowserDialog::validateSelectedItemCogs()
{
    if ( m_cogBatchRunning || m_cogValidationsInFlight > 0 )
    {
        m_batchProgressLabel->setText(
            tr( "COG checks are still running — start the batch once they finish." ) );
        return;
    }
    const int row = m_resultsTable->currentRow();
    if ( row < 0 || row >= m_featureData.size() )
    {
        QMessageBox::warning( this, tr( "Error" ), tr( "Select a STAC item first." ) );
        return;
    }
    m_batchBadgeRow = row;
    launchCogBatch( collectItemCogUrls( row ) );
}

void StacBrowserDialog::cancelCogBatch()
{
    if ( !m_cogBatchRunning )
        return;
    // Cooperative: the batch's cancelled predicate (generation staleness)
    // stops each asset at its next kernel phase boundary; in-flight reads
    // stay bounded by the transport's per-request timeouts.
    sicnu::app::RsScanPool::instance().cancel( m_cogBatchGeneration, this );
}

bool StacBrowserDialog::exportCogBatchReport( const QString &filePath ) const
{
    if ( m_lastCogBatchReport.isEmpty() || filePath.isEmpty() )
        return false;
    // QSaveFile stages the bytes and commits with a rename (X-EN-04 idiom):
    // a disk-full/short-write/flush failure must neither silently report
    // success nor tear a report that already existed at the target path.
    QSaveFile out( filePath );
    if ( !out.open( QIODevice::WriteOnly ) )
        return false;
    const QByteArray bytes =
        QJsonDocument( QJsonObject::fromVariantMap( m_lastCogBatchReport ) ).toJson();
    if ( out.write( bytes ) != bytes.size() )
    {
        out.cancelWriting();
        return false;
    }
    return out.commit();
}

void StacBrowserDialog::launchCogBatch( const QStringList &urls )
{
    if ( urls.isEmpty() )
    {
        m_batchProgressLabel->setText( tr( "No COG-like assets to validate." ) );
        return;
    }

    m_cogBatchRunning = true;
    m_batchUrls = urls;
    m_lastCogBatchReport = QVariantMap();
    m_batchExportButton->setEnabled( false );
    m_batchPageButton->setEnabled( false );
    m_batchItemButton->setEnabled( false );
    m_batchCancelButton->show();
    m_batchProgressLabel->setText(
        tr( "Validating %1/%2 asset(s)…" ).arg( 0 ).arg( urls.size() ) );

    sicnu::app::RsScanPool &pool = sicnu::app::RsScanPool::instance();
    m_cogBatchGeneration = pool.nextGeneration( this );
    QPointer<StacBrowserDialog> self( this );
    const void *ownerKey = static_cast<const void *>( this );
    const quint64 generation = m_cogBatchGeneration;
    std::vector<std::string> stdUrls;
    stdUrls.reserve( urls.size() );
    for ( const QString &url : urls )
        stdUrls.push_back( url.toStdString() );

    pool.pool().start( [self, generation, ownerKey, stdUrls = std::move( stdUrls )]() {
        // va_source discipline: the task body must ALWAYS land something — a
        // dead batch must never leave m_cogBatchRunning stuck true with the
        // buttons disabled and no error reported (review A-2).
        try
        {
            sicnu::geo::CogBatchOptions options; // GOAL budgets: 4 workers, 20 s / asset
            options.perAsset.timeoutSeconds = 20;
            const std::vector<sicnu::geo::CogBatchItem> items = sicnu::geo::validateCogBatch(
                stdUrls, options,
                [generation, ownerKey]( const std::string & ) {
                    return sicnu::app::RsScanPool::instance().isStale( generation, ownerKey );
                },
                [self, generation]( int done, int total ) {
                    // R2-02: marshal to qApp. Do not dereference the QPointer
                    // on this worker thread; the queued lambda checks it.
                    sicnu::app::ui_callback::marshalTo(
                        qApp, [self, generation, done, total]() {
                            if ( !self || generation != self->m_cogBatchGeneration )
                                return;
                            self->m_batchProgressLabel->setText(
                                StacBrowserDialog::tr( "Validating %1/%2 asset(s)…" )
                                    .arg( done )
                                    .arg( total ) );
                        } );
                } );

            Json::Value doc = sicnu::geo::cogBatchReportToJson( items );
            Json::StreamWriterBuilder builder;
            builder["indentation"] = "";
            const QByteArray json(
                QString::fromStdString( Json::writeString( builder, doc ) ).toUtf8() );
            // R2-02: qApp, not self.data(), on this pool thread.
            sicnu::app::ui_callback::marshalTo(
                qApp, [self, generation, json]() {
                    if ( !self || generation != self->m_cogBatchGeneration )
                        return; // superseded by a newer batch or a hidden dialog
                    self->deliverCogBatch( json );
                } );
        }
        catch ( ... )
        {
            // R2-02: qApp, not self.data(), on this pool thread.
            sicnu::app::ui_callback::marshalTo(
                qApp, [self, generation]() {
                    if ( !self || generation != self->m_cogBatchGeneration )
                        return;
                    self->deliverCogBatchInternalError();
                } );
        }
    } );
}

void StacBrowserDialog::deliverCogBatchInternalError()
{
    m_cogBatchRunning = false;
    m_batchCancelButton->hide();
    m_batchPageButton->setEnabled( true );
    m_batchItemButton->setEnabled( true );
    m_batchProgressLabel->setText(
        tr( "COG batch failed: an internal error ended the batch. No verdicts were produced." ) );
}

void StacBrowserDialog::deliverCogBatch( const QByteArray &batchJson )
{
    m_cogBatchRunning = false;
    m_batchCancelButton->hide();
    m_batchPageButton->setEnabled( true );
    m_batchItemButton->setEnabled( true );
    m_batchExportButton->setEnabled( true );

    const QJsonDocument document = QJsonDocument::fromJson( batchJson );
    m_lastCogBatchReport = document.object().toVariantMap();

    // Badge mapping: page mode maps each URL back to its row; item mode puts
    // the FIRST asset's verdict on the item's row (the badge column's
    // single-verdict contract is "the item's primary COG asset"; the other
    // assets' verdicts live in the exported batch document).
    const QJsonArray items = document.object().value( QStringLiteral( "items" ) ).toArray();
    const bool dark = SicnuUi::Tokens::themeIsDark( this );
    const bool itemMode = m_batchBadgeRow >= 0;
    for ( int i = 0; i < items.size(); ++i )
    {
        const QJsonObject item = items[i].toObject();
        const QString state = item.value( QStringLiteral( "state" ) ).toString();
        const QString reason = item.value( QStringLiteral( "reason" ) ).toString();
        int row = -1;
        if ( itemMode )
        {
            if ( i != 0 )
                continue; // first asset owns the badge; the rest live in the export
            row = m_batchBadgeRow;
        }
        else if ( i < m_batchUrls.size() )
        {
            const QString url = m_batchUrls[i];
            for ( int r = 0; r < m_featureData.size(); ++r )
            {
                if ( originUrl( StacClient::selectCogHref(
                         QJsonObject::fromVariantMap( m_featureData[r] ) ) ) == url )
                {
                    row = r;
                    break;
                }
            }
        }
        if ( row < 0 )
            continue;
        if ( state == QLatin1String( "pass" ) )
            setCogBadge( row, tr( "pass" ), SicnuUi::Tokens::statusOk( dark ) );
        else if ( state == QLatin1String( "fail" ) )
            setCogBadge( row, tr( "fail: %1" ).arg( reason ),
                         SicnuUi::Tokens::statusError( dark ) );
        else if ( state == QLatin1String( "not-applicable" ) )
            setCogBadge( row, tr( "not-applicable" ),
                         dark ? SicnuUi::Tokens::Dark::inkSecondary
                              : SicnuUi::Tokens::Light::inkSecondary );
        else if ( state == QLatin1String( "cancelled" ) )
            setCogBadge( row, tr( "cancelled" ),
                         dark ? SicnuUi::Tokens::Dark::inkSecondary
                              : SicnuUi::Tokens::Light::inkSecondary );
        else
            setCogBadge( row, tr( "unreachable: %1" ).arg( reason ),
                         SicnuUi::Tokens::statusError( dark ) );
    }
    m_batchBadgeRow = -1;

    const QJsonObject countsObj = document.object().value( QStringLiteral( "counts" ) ).toObject();
    m_batchProgressLabel->setText(
        tr( "Batch finished: %1 asset(s), %2 pass, %3 fail, %4 not-applicable, %5 unreachable, %6 cancelled." )
            .arg( countsObj.value( QStringLiteral( "total" ) ).toInt() )
            .arg( countsObj.value( QStringLiteral( "pass" ) ).toInt() )
            .arg( countsObj.value( QStringLiteral( "fail" ) ).toInt() )
            .arg( countsObj.value( QStringLiteral( "not_applicable" ) ).toInt() )
            .arg( countsObj.value( QStringLiteral( "unreachable" ) ).toInt() )
            .arg( countsObj.value( QStringLiteral( "cancelled" ) ).toInt() ) );

    emit cogBatchFinished(
        countsObj.value( QStringLiteral( "total" ) ).toInt(),
        countsObj.value( QStringLiteral( "pass" ) ).toInt(),
        countsObj.value( QStringLiteral( "fail" ) ).toInt(),
        countsObj.value( QStringLiteral( "not_applicable" ) ).toInt(),
        countsObj.value( QStringLiteral( "unreachable" ) ).toInt(),
        countsObj.value( QStringLiteral( "cancelled" ) ).toInt() );
}
