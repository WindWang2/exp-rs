// workspace_browser_panel.h — Workspace Governance 3.0 browser dock
// (Platform 3.0 Phase S).
//
// High-performance model/view browser over the governance index: paged
// (fetchMore) catalog queries with text/facet filters. Never creates one
// widget per asset — 100k+ assets stay virtualized through the model.
#pragma once

#include "data/governance/governance_types.h"
#include "data/governance/import_center.h"

#include <QAbstractTableModel>
#include <QWidget>

class QTimer;
class QLabel;
class QLineEdit;
class QComboBox;
class QTableView;
class QTextEdit;
class QPushButton;

namespace sicnu::workspace
{
class WorkspaceService;
}

namespace sicnu::app
{

/// Paged table model over GovernanceStore::query(). fetchMore pulls the next
/// bounded page; memory stays O(pageSize), not O(assetCount).
class WorkspaceGovernanceModel : public QAbstractTableModel
{
    Q_OBJECT

  public:
    static constexpr int kPageSize = 200;

    explicit WorkspaceGovernanceModel( QObject *parent = nullptr );

    void setWorkspaceService( sicnu::workspace::WorkspaceService *service );
    void applyFilters( const QString &text, const QString &entitySet, const QString &kind,
                       const QString &state, const QString &sensor );

    int rowCount( const QModelIndex &parent = QModelIndex() ) const override;
    int columnCount( const QModelIndex &parent = QModelIndex() ) const override;
    QVariant data( const QModelIndex &index, int role = Qt::DisplayRole ) const override;
    QVariant headerData( int section, Qt::Orientation orientation, int role ) const override;
    bool canFetchMore( const QModelIndex &parent = QModelIndex() ) const override;
    void fetchMore( const QModelIndex &parent = QModelIndex() ) override;

    /// Entity id (assetId/resultId/...) of a row, empty when out of range.
    QString entityId( int row ) const;
    /// Entity family of a row: asset, result, run, dataset (empty when unknown).
    QString entityKind( int row ) const;

  private:
    void resetQuery();

    sicnu::workspace::WorkspaceService *m_service = nullptr;
    sicnu::workspace::WorkspaceQuery m_query;
    QVector<QVariantMap> m_rows;
    /// Row total reported by the store for the FIRST page (real COUNT(*));
    /// continuation pages do not rescan for a count. Retained as the walk's
    /// provenance (the status line reports loaded rows, not this).
    qint64 m_total = 0;
    /// Keyset continuation for the next page (Data Scale 13.0). Empty when the
    /// walk is exhausted. Replaces offset arithmetic so a deep page is a seek
    /// instead of a rescan of every row before it. The termination signal for
    /// canFetchMore()/fetchMore().
    QString m_nextCursor;
};

/// The dock body: filters + paged table + health summary.
class WorkspaceBrowserPanel : public QWidget
{
    Q_OBJECT

  public:
    explicit WorkspaceBrowserPanel( QWidget *parent = nullptr );
    void setWorkspaceService( sicnu::workspace::WorkspaceService *service );
    /// Re-queries the governance index (shell calls this after a project's
    /// store is opened/reopened; mutations refresh via entityChanged).
    void refresh();

  signals:
    /**
     * User asked to open a governed artifact (asset row, result artifact).
     * Carries the canonical path — the shell routes it through
     * ActiveViewHost so the Data/Display seam stays intact.
     */
    void openPathRequested( const QString &path );
    /// Governed-entity row selection changed (Workbench 5.0 SelectionContext
    /// source). Ids are GovernanceStore entity ids (assets/results).
    void entitySelectionChanged( const QStringList &entityIds );

  private slots:
    void refreshSensorFacet();
    void runHealthCheck();
    void showDetails( const QModelIndex &index );
    void scanFolder();
    void importRemoteUrls();

  private:
    void emitEntitySelection();

  private:
    sicnu::workspace::WorkspaceService *m_service = nullptr;
    QLineEdit *m_search = nullptr;
    QComboBox *m_entitySet = nullptr;
    QComboBox *m_kind = nullptr;
    QComboBox *m_state = nullptr;
    QComboBox *m_sensor = nullptr;
    QTableView *m_table = nullptr;
    WorkspaceGovernanceModel *m_model = nullptr;
    QTextEdit *m_details = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_healthButton = nullptr;
    QTimer *m_refreshCoalescer = nullptr;
    QPushButton *m_scanButton = nullptr;
    QPushButton *m_remoteButton = nullptr;
    sicnu::workspace::ImportCenter *m_importCenter = nullptr;
};

} // namespace sicnu::app
