// stac_browser_dialog.h — STAC Catalog Browser Dialog
#pragma once

#include <QColor>
#include <QDialog>
#include <QHideEvent>
#include <QUrl>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVariantList>
#include <QVariantMap>

class QgsMapCanvas;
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
};