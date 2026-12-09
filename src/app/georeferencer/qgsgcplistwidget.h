/***************************************************************************
    qgsgcplistwidget.h - SICNU GCP table view (design.html ArtboardGeoref)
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
#ifndef QGS_GCP_LIST_WIDGET_H
#define QGS_GCP_LIST_WIDGET_H

#include <QTableView>

class QgsGCPListModel;
class RsGeoreferencingSession;
class QContextMenuEvent;
class QMouseEvent;

/**
 * \brief 14-column GCP table styled per design.html ArtboardGeoref.
 *
 * Columns mirror QgsGCPListModel::Column: enable, id, source map/pixel
 * coordinates, destination map/pixel coordinates, residual dx/dy/rms, type.
 *
 * Supports Delete key, right-click context menu (delete / enable / edit /
 * zoom), and double-click to locate on both canvases.
 */
class QgsGCPListWidget : public QTableView
{
    Q_OBJECT

  public:
    explicit QgsGCPListWidget( QWidget *parent = nullptr );

    /// Session-backed (ADR 0020): rows/edits go through the session.
    void setGcpsSource( RsGeoreferencingSession *session );

    QgsGCPListModel *gcpModel() const { return mModel; }

    /// Currently selected row indices (sorted ascending).
    QList<int> selectedRows() const;

  signals:
    /// Emitted when the user toggles a row's enable checkbox.
    void pointEnabled( int row, bool enabled );

    /// Emitted when the user changes a row's type label via the combobox.
    void pointTypeChanged( int row, const QString &type );

    /// Emitted when the user requests deletion of the given rows.
    void deleteRowsRequested( const QList<int> &rows );

    /// Zoom / locate requests (row is list index).
    void zoomToSourceRequested( int row );
    void zoomToDestRequested( int row );
    void zoomToBothRequested( int row );

    /// Row selection changed (for canvas marker highlight). -1 if none.
    void currentGcpRowChanged( int row );

  protected:
    void keyPressEvent( QKeyEvent *event ) override;
    void contextMenuEvent( QContextMenuEvent *event ) override;
    void mouseDoubleClickEvent( QMouseEvent *event ) override;

  private slots:
    void onModelDataChanged( const QModelIndex &topLeft, const QModelIndex &bottomRight, const QList<int> &roles );
    void onSelectionChanged();

  private:
    QgsGCPListModel *mModel = nullptr;
    RsGeoreferencingSession *mSession = nullptr;
};

#endif
