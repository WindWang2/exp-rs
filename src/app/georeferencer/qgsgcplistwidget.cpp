/***************************************************************************
    qgsgcplistwidget.cpp - SICNU GCP table view (design.html ArtboardGeoref)
     --------------------------------------
    Date                 : 2026-06-02 (SICNU port)
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/
#include "qgsgcplistwidget.h"

#include "qgsgcplistmodel.h"
#include "qgsgcppoint.h"
#include "qgsgeorefdelegates.h"
#include "rs_georeferencing_session.h"

#include <QAbstractItemModel>
#include <QAction>
#include <QContextMenuEvent>
#include <QFont>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QMenu>
#include <QMouseEvent>

#include <algorithm>
#include <cstddef>

namespace
{

constexpr int columnIndex( QgsGCPListModel::Column column )
{
  return static_cast<int>( column );
}

struct GcpColumnWidth
{
  QgsGCPListModel::Column column;
  int width;
};

// Keep widths in the same order as QgsGCPListModel::Column. The static_assert
// in the constructor makes a future column insertion fail loudly instead of
// silently falling back to positional integer drift.
constexpr GcpColumnWidth kGcpColumnWidths[] = {
  { QgsGCPListModel::Column::Enabled, 36 },
  { QgsGCPListModel::Column::ID, 32 },
  { QgsGCPListModel::Column::SourceMapX, 90 },
  { QgsGCPListModel::Column::SourceMapY, 90 },
  { QgsGCPListModel::Column::SourceCol, 70 },
  { QgsGCPListModel::Column::SourceRow, 70 },
  { QgsGCPListModel::Column::DestMapX, 90 },
  { QgsGCPListModel::Column::DestMapY, 90 },
  { QgsGCPListModel::Column::DestCol, 70 },
  { QgsGCPListModel::Column::DestRow, 70 },
  { QgsGCPListModel::Column::ResidualDx, 72 },
  { QgsGCPListModel::Column::ResidualDy, 72 },
  { QgsGCPListModel::Column::TotalResidual, 72 },
  { QgsGCPListModel::Column::PointType, 80 },
};

} // namespace

QgsGCPListWidget::QgsGCPListWidget( QWidget *parent )
  : QTableView( parent )
{
  setObjectName( QStringLiteral( "rsGcpTable" ) );

  mModel = new QgsGCPListModel( this );
  setModel( mModel );

  verticalHeader()->setVisible( false );
  verticalHeader()->setDefaultSectionSize( 26 );
  horizontalHeader()->setSectionResizeMode( QHeaderView::Interactive );
  horizontalHeader()->setStretchLastSection( true );

  setSelectionBehavior( QAbstractItemView::SelectRows );
  setSelectionMode( QAbstractItemView::ExtendedSelection );
  setAlternatingRowColors( true );
  setShowGrid( false );
  setContextMenuPolicy( Qt::DefaultContextMenu );
  setEditTriggers( QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                   | QAbstractItemView::SelectedClicked );

  QFont mono( QStringLiteral( "IBM Plex Mono" ), 10 );
  setFont( mono );
  horizontalHeader()->setFont( QFont( QStringLiteral( "IBM Plex Sans" ), 9, QFont::DemiBold ) );

  static_assert( sizeof( kGcpColumnWidths ) / sizeof( kGcpColumnWidths[0] )
                 == static_cast<std::size_t>( QgsGCPListModel::Column::LastColumn ) );
  for ( const GcpColumnWidth &columnWidth : kGcpColumnWidths )
    setColumnWidth( columnIndex( columnWidth.column ), columnWidth.width );

  setItemDelegateForColumn( columnIndex( QgsGCPListModel::Column::PointType ), new RsGcpTypeDelegate( this ) );

  connect( mModel, &QAbstractItemModel::dataChanged,
           this, &QgsGCPListWidget::onModelDataChanged );
  connect( selectionModel(), &QItemSelectionModel::selectionChanged,
           this, &QgsGCPListWidget::onSelectionChanged );
  connect( selectionModel(), &QItemSelectionModel::currentChanged,
           this, &QgsGCPListWidget::onSelectionChanged );
}

void QgsGCPListWidget::setGcpsSource( RsGeoreferencingSession *session )
{
  mSession = session;
  mModel->setGcpsSource( session );
}

QList<int> QgsGCPListWidget::selectedRows() const
{
  QList<int> rows;
  if ( !selectionModel() )
    return rows;
  const QModelIndexList selected = selectionModel()->selectedRows();
  rows.reserve( selected.size() );
  for ( const QModelIndex &idx : selected )
  {
    if ( idx.isValid() )
      rows.append( idx.row() );
  }
  std::sort( rows.begin(), rows.end() );
  rows.erase( std::unique( rows.begin(), rows.end() ), rows.end() );
  return rows;
}

void QgsGCPListWidget::onModelDataChanged( const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles )
{
  if ( !mSession || !topLeft.isValid() )
    return;
  // Only react to single-cell edits originating from the user; bulk residual
  // updates span multiple columns/rows and are ignored.
  if ( topLeft != bottomRight )
    return;

  const int row = topLeft.row();
  if ( row < 0 || row >= mModel->rowCount() )
    return;

  const int col = topLeft.column();
  if ( col == columnIndex( QgsGCPListModel::Column::Enabled )
       && ( roles.isEmpty() || roles.contains( Qt::CheckStateRole ) ) )
  {
    const bool enabled = mModel->data( mModel->index( row, columnIndex( QgsGCPListModel::Column::Enabled ) ), Qt::CheckStateRole ).toInt() == Qt::Checked;
    emit pointEnabled( row, enabled );
  }
  else if ( col == columnIndex( QgsGCPListModel::Column::PointType )
            && ( roles.isEmpty() || roles.contains( Qt::EditRole ) || roles.contains( Qt::DisplayRole ) ) )
  {
    emit pointTypeChanged( row, mModel->data( mModel->index( row, columnIndex( QgsGCPListModel::Column::PointType ) ), Qt::DisplayRole ).toString() );
  }
}

void QgsGCPListWidget::onSelectionChanged()
{
  const QList<int> rows = selectedRows();
  emit currentGcpRowChanged( rows.isEmpty() ? -1 : rows.first() );
}

void QgsGCPListWidget::keyPressEvent( QKeyEvent *event )
{
  if ( event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace )
  {
    const QList<int> rows = selectedRows();
    if ( !rows.isEmpty() )
    {
      emit deleteRowsRequested( rows );
      return;
    }
  }
  QTableView::keyPressEvent( event );
}

void QgsGCPListWidget::mouseDoubleClickEvent( QMouseEvent *event )
{
  const QModelIndex idx = indexAt( event->pos() );
  if ( idx.isValid() )
  {
    // ID / residual cols → locate both canvases.
    const int col = idx.column();
    if ( col == columnIndex( QgsGCPListModel::Column::ID )
         || col == columnIndex( QgsGCPListModel::Column::ResidualDx )
         || col == columnIndex( QgsGCPListModel::Column::ResidualDy )
         || col == columnIndex( QgsGCPListModel::Column::TotalResidual ) )
    {
      emit zoomToBothRequested( idx.row() );
      return;
    }
  }
  QTableView::mouseDoubleClickEvent( event );
}

void QgsGCPListWidget::contextMenuEvent( QContextMenuEvent *event )
{
  const QModelIndex idx = indexAt( event->pos() );
  if ( !idx.isValid() || !mSession || !mModel )
  {
    QTableView::contextMenuEvent( event );
    return;
  }

  if ( !selectionModel()->isSelected( idx ) )
    selectRow( idx.row() );

  const int row = idx.row();
  const QList<int> rows = selectedRows();

  QMenu menu( this );
  auto *zoomSrc = menu.addAction( tr( "Locate Source Point" ) );
  zoomSrc->setToolTip( tr( "Pan the source image canvas to this GCP's source position" ) );
  auto *zoomDst = menu.addAction( tr( "Locate Target Point" ) );
  zoomDst->setToolTip( tr( "Pan the reference / map canvas to this GCP's target position" ) );
  auto *zoomBoth = menu.addAction( tr( "Locate on Both Images" ) );
  zoomBoth->setToolTip( tr( "Locate this point on both the source and target canvases" ) );
  menu.addSeparator();

  const bool rowValid = row >= 0 && row < mModel->rowCount();
  const bool enabled = rowValid
                         && mModel->data( mModel->index( row, columnIndex( QgsGCPListModel::Column::Enabled ) ), Qt::CheckStateRole ).toInt() == Qt::Checked;
  auto *toggle = menu.addAction( rowValid && enabled ? tr( "Disable" ) : tr( "Enable" ) );
  auto *editSrc = menu.addAction( tr( "Edit Source Coordinates..." ) );
  auto *editDst = menu.addAction( tr( "Edit Target Coordinates..." ) );
  menu.addSeparator();
  auto *del = menu.addAction( rows.size() > 1
                                ? tr( "Delete the %1 selected points" ).arg( rows.size() )
                                : tr( "Delete" ) );
  del->setShortcut( QKeySequence::Delete );

  QAction *chosen = menu.exec( event->globalPos() );
  if ( !chosen )
    return;

  if ( chosen == zoomSrc )
    emit zoomToSourceRequested( row );
  else if ( chosen == zoomDst )
    emit zoomToDestRequested( row );
  else if ( chosen == zoomBoth )
    emit zoomToBothRequested( row );
  else if ( chosen == toggle && rowValid )
  {
    mModel->setData( mModel->index( row, columnIndex( QgsGCPListModel::Column::Enabled ) ),
                     enabled ? Qt::Unchecked : Qt::Checked,
                     Qt::CheckStateRole );
  }
  else if ( chosen == editSrc )
  {
    const QModelIndex editIdx = mModel->index( row, columnIndex( QgsGCPListModel::Column::SourceMapX ) );
    setCurrentIndex( editIdx );
    edit( editIdx );
  }
  else if ( chosen == editDst )
  {
    const QModelIndex editIdx = mModel->index( row, columnIndex( QgsGCPListModel::Column::DestMapX ) );
    setCurrentIndex( editIdx );
    edit( editIdx );
  }
  else if ( chosen == del )
    emit deleteRowsRequested( rows );
}
