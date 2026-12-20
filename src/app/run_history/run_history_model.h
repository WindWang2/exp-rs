/***************************************************************************
  app/run_history/run_history_model.h — table model over persisted run
  records (GOAL 04 WP B).

  A bounded, value-typed projection of RunRecordStore::list() — the store is
  the only owner of history state (already capped at 10,000 records there),
  the model never re-derives results, and no widget exists per row
  (QTableView renders it; ui-architecture §17 bounded-model contract).
  Status/pin cells are painted by RunHistoryDelegate with SicnuUi::Tokens.
 ***************************************************************************/

#ifndef SICNU_APP_RUN_HISTORY_RUN_HISTORY_MODEL_H
#define SICNU_APP_RUN_HISTORY_RUN_HISTORY_MODEL_H

#include <QAbstractTableModel>
#include <QString>
#include <QVector>

#include "processing/framework/run_record.h"

namespace sicnu::app
{

class RunHistoryModel : public QAbstractTableModel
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
        ColumnCount
    };

    /// Mirrors RunRecordStore::kMaxRecords — the store already caps history,
    /// so the model can never grow beyond it (bounded paint cost, §17).
    static constexpr int kMaxRows = 10000;

    explicit RunHistoryModel( QObject *parent = nullptr );

    /// Full bounded replace (newest first — the store's list order).
    void setRecords( const QVector<sicnu::run_history::RunRecord> &records );

    /// Row projection accessor for actions (nullptr when out of range).
    const sicnu::run_history::RunRecord *recordAtRow( int row ) const;

    /// Stable identity of the row ("task-<id>") — selection survives model
    /// resets; an identity gone from the model means honestly dropped.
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
    QVector<sicnu::run_history::RunRecord> m_records; ///< newest first
};

} // namespace sicnu::app

#endif // SICNU_APP_RUN_HISTORY_RUN_HISTORY_MODEL_H
