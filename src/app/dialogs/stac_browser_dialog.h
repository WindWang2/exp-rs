// stac_browser_dialog.h — STAC Catalog Browser Dialog
#pragma once

#include <QColor>
#include <QDialog>
#include <QHideEvent>
#include <QUrl>
#include <QLineEdit>
#include <QStringList>
#include <QPushButton>
#include <QTableWidget>
#include <QVariantList>
#include <QVariantMap>

class QgsMapCanvas;
class QLabel;
class StacClient;

class StacBrowserDialog : public QDialog
{
    Q_OBJECT

public:
    explicit StacBrowserDialog(QgsMapCanvas *canvas, QWidget *parent = nullptr);

    // Track 02 WP D — COG badge column projections (tests + status consumers).
    /// Badge text for one row: "checking" / "pass" / "fail: reason" /
    /// "not-applicable" / "unreachable: reason" ("" beyond the table).
    QString cogBadgeForRow(int row) const;
    /// Number of COG validations still in flight (0 when quiescent).
    int cogValidationsInFlight() const { return m_cogValidationsInFlight; }

    // Phase-2 WP D — batch COG validation (whole page / whole item) over the
    // Qt-free cog_batch kernel, plus JSON export of the latest batch result.
    /// The plain origin COG-asset URLs of every row on the current page, in
    /// row order (rows without a COG-like asset contribute nothing).
    QStringList collectPageCogUrls() const;
    /// Every COG-like asset URL declared by item @p row (ALL its assets, not
    /// just the first .tif one), in asset order.
    QStringList collectItemCogUrls(int row) const;
    /// Launches a batch validation over the current page (one kernel pass,
    /// concurrency 4, per-asset 20 s budget). No-op while a batch is running
    /// or the page is empty.
    void validatePageCogs();
    /// Launches a batch validation over EVERY COG-like asset of the selected
    /// item. No-op while a batch is running or nothing is selected.
    void validateSelectedItemCogs();
    /// Stops the running batch at the kernel's next phase boundaries
    /// (cooperative; in-flight reads stay transport-bounded).
    void cancelCogBatch();
    /// True between a batch launch and its completion landing.
    bool cogBatchRunning() const { return m_cogBatchRunning; }
    /// Writes the latest batch result as one JSON document (kind
    /// "cog_batch"). False when no batch has landed yet.
    bool exportCogBatchReport(const QString &filePath) const;

signals:
    /// Emitted once per landed batch with its honest counters.
    void cogBatchFinished(int total, int pass, int fail, int notApplicable,
                          int unreachable, int cancelled);

protected:
    void hideEvent(QHideEvent *event) override;

private slots:
    void searchCatalog();
    void onSearchCompleted(const QVariantList &features, const QString &error,
                           const QUrl &nextPage = QUrl());
    void loadSelectedAsset();

private:
    void setupUi();
    /// Renders one page of features. @p append keeps the existing rows and
    /// feature data (#1788: "More Results" appends the next page instead of
    /// replacing the table); a fresh search passes append=false.
    void populateResults(const QVariantList &features, bool append);

    QgsMapCanvas *m_canvas = nullptr;
    QLineEdit *m_endpointEdit = nullptr;
    QLineEdit *m_collectionEdit = nullptr;
    QLineEdit *m_datetimeEdit = nullptr;
    QLineEdit *m_bboxEdit = nullptr;
    QTableWidget *m_resultsTable = nullptr;
    QPushButton *m_searchButton = nullptr;
    QPushButton *m_moreButton = nullptr;  // STAC pagination (#634)
    QPushButton *m_loadButton = nullptr;
    QPushButton *m_batchPageButton = nullptr;
    QPushButton *m_batchItemButton = nullptr;
    QPushButton *m_batchCancelButton = nullptr;
    QPushButton *m_batchExportButton = nullptr;
    QLabel *m_batchProgressLabel = nullptr;
    StacClient *m_stacClient = nullptr;
    QList<QVariantMap> m_featureData;
    /// True between a More click and its completion: the landing page
    /// APPENDS instead of replacing (#1788).
    bool m_awaitingAppend = false;

    // Track 02 WP D — bounded COG badge validation over the sanctioned
    // UI-scan pool (generation-stamped; hidden dialog cancels in-flight work).
    void scheduleCogValidationForRow(int row, quint64 generation);
    void setCogBadge(int row, const QString &text, const QColor &color);
    quint64 m_cogGeneration = 0;
    int m_cogValidationsInFlight = 0;

    // Phase-2 WP D — batch state (GUI-thread only: launched/landed via the
    // scan pool + marshal, so no extra locking is needed for these members).
    void launchCogBatch(const QStringList &urls);
    void deliverCogBatch(const QByteArray &batchJson);
    /// Honest terminal state when the pool task body itself unwinds (review
    /// A-2): resets the running state instead of a silent stuck panel.
    void deliverCogBatchInternalError();
    bool m_cogBatchRunning = false;
    quint64 m_cogBatchGeneration = 0;
    QVariantMap m_lastCogBatchReport;  // parsed kind "cog_batch" document
    QStringList m_batchUrls;           // batch order → m_lastCogBatchReport.items order
    int m_batchBadgeRow = -1;          // item mode: the row whose badge reflects the batch
};