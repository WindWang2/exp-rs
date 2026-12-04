// results_panel_model.h — Dock outputs panel model (Outputs management track,
// GOAL 05 / WP-C). Two-level Qt model over the Qt-free OutputRecord seam:
// root rows are runs (executionId wire form), child rows are the run's
// generated outputs. Filtering (execution/name substring + state) is applied
// against the last `setRecords` snapshot — the authoritative stores stay
// outside the model.
#pragma once

#include <QAbstractItemModel>

#include "processing/framework/output_catalog.h"

#include <QVector>

namespace sicnu::agent
{

class ResultsPanelModel : public QAbstractItemModel
{
  Q_OBJECT

  public:
    enum Column
    {
      ColumnName = 0,
      ColumnExecution,
      ColumnState,
      ColumnSize,
      ColumnTime,
      ColumnCount,
    };

    /// Roles surfaced for actions (Discard availability, map display, paths).
    enum Role
    {
      AssetIdRole = Qt::UserRole + 1,
      ExecutionIdRole,
      PathRole,
      StateRole,
      LineageReferencedRole,
    };

    explicit ResultsPanelModel( QObject *parent = nullptr );
    ~ResultsPanelModel() override;

    /// Replaces the snapshot and re-applies the current filter.
    void setRecords( QVector<sicnu::outputs::OutputRecord> records );

    /// Filters by substring (name/path/execution, case-insensitive) and
    /// lowercase state ("", "temp", "committed", "archived", "orphaned").
    void applyFilter( const QString &text, const QString &state );

    int rowCount( const QModelIndex &parent = QModelIndex() ) const override;
    int columnCount( const QModelIndex &parent = QModelIndex() ) const override;
    QVariant data( const QModelIndex &index, int role = Qt::DisplayRole ) const override;
    QVariant headerData( int section, Qt::Orientation orientation,
                         int role = Qt::DisplayRole ) const override;
    QModelIndex index( int row, int column, const QModelIndex &parent = QModelIndex() ) const override;
    QModelIndex parent( const QModelIndex &child ) const override;
    Qt::ItemFlags flags( const QModelIndex &index ) const override;

  private:
    struct Group
    {
      QString executionId;
      QVector<sicnu::outputs::OutputRecord> outputs; // filtered view
    };

    const sicnu::outputs::OutputRecord *recordFor( const QModelIndex &index ) const;
    const Group *groupFor( const QModelIndex &index ) const;
    void rebuild();

    QVector<sicnu::outputs::OutputRecord> m_records;
    QVector<Group> m_groups;
    QString m_filterText;
    QString m_filterState;
};

} // namespace sicnu::agent
