/***************************************************************************
  app/run_history/run_history_aggregate_model.h — "All projects" projection
  over the per-project governance-DB volumes (GOAL 05 WP A).

  The RunHistoryModel columns stay 0-6 so the shared RunHistoryDelegate
  paints unchanged on the same table; the trailing Project column carries
  the volume label (tooltip = project path). Read-only by construction —
  the aggregate never writes any volume (DECISIONS D-4).

  defaultAggregateVolumes is the default enumeration source: the session's
  recent projects, each resolved to its <project>.governance.db, plus the
  current store path when not already among them.
 ***************************************************************************/

#ifndef SICNU_APP_RUN_HISTORY_RUN_HISTORY_AGGREGATE_MODEL_H
#define SICNU_APP_RUN_HISTORY_RUN_HISTORY_AGGREGATE_MODEL_H

#include <QAbstractTableModel>
#include <QString>
#include <QVector>

#include "processing/framework/run_record_export.h"

#include <string>
#include <vector>

namespace sicnu::app
{

class RunHistoryAggregateModel : public QAbstractTableModel
{
    Q_OBJECT

  public:
    enum Column
    {
        Algorithm = 0,
        Status,
        Surface,
        Finished,
        Duration,
        Outputs,
        Pinned,
        Project,
        ColumnCount
    };

    /// Same bounded-view contract as RunHistoryModel: the aggregation core
    /// caps per volume and the volume count; this caps the visible rows.
    static constexpr int kMaxRows = 10000;

    explicit RunHistoryAggregateModel( QObject *parent = nullptr );

    /// Full bounded replace (newest first — the aggregation's merged order).
    void setAggregates(
        const QVector<sicnu::run_history::AggregateRunRecord> &records );

    /// Row projection accessor for actions (nullptr when out of range).
    const sicnu::run_history::AggregateRunRecord *recordAtRow( int row ) const;

    /// Stable identity of the row ("task-<id>").
    QString identityAtRow( int row ) const;
    /// Visible row holding @p executionId, or -1.
    int rowForIdentity( const QString &executionId ) const;

    /// Distinct algorithm ids (sorted) for the algorithm filter combo.
    QStringList distinctAlgorithms() const;

    // QAbstractTableModel
    int rowCount( const QModelIndex &parent = QModelIndex() ) const override;
    int columnCount( const QModelIndex &parent = QModelIndex() ) const override;
    QVariant data( const QModelIndex &index, int role = Qt::DisplayRole ) const override;
    QVariant headerData( int section, Qt::Orientation orientation,
                         int role = Qt::DisplayRole ) const override;

  private:
    QVector<sicnu::run_history::AggregateRunRecord> m_records; ///< newest first
};

/// Volume list for the aggregate view: the recent projects recorded under
/// @p sessionDir (newest first), each derived to its governance DB through
/// WorkspaceService::defaultStorePathFor, plus @p currentStorePath when it
/// is not already among them. Pure mapping — unreadable volumes are the
/// aggregation's per-volume skip, not the caller's problem.
std::vector<sicnu::run_history::AggregateVolume> defaultAggregateVolumes(
    const std::string &sessionDir, const std::string &currentStorePath );

} // namespace sicnu::app

#endif // SICNU_APP_RUN_HISTORY_RUN_HISTORY_AGGREGATE_MODEL_H
