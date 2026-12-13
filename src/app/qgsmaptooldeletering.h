/***************************************************************************
    qgsmaptooldeletering.h  - delete a ring from polygon
    ---------------------
    begin                : April 2009
    copyright            : (C) 2009 by Richard Kostecky
    email                : csf dot kostej at mail dot com
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef QGSMAPTOOLDELETERING_H
#define QGSMAPTOOLDELETERING_H

#include "qgis_app.h"
#include <QPointer>
#include "qgsfeatureid.h"
#include "qgsgeometry.h"
#include "qgsmaptooledit.h"

class QgsVertexMarker;
//! Map tool to delete vertices from line/polygon features

class APP_EXPORT QgsMapToolDeleteRing : public QgsMapToolEdit
{
    Q_OBJECT

  public:
    QgsMapToolDeleteRing( QgsMapCanvas *canvas );
    ~QgsMapToolDeleteRing() override;

    void canvasMoveEvent( QgsMapMouseEvent *e ) override;

    void canvasPressEvent( QgsMapMouseEvent *e ) override;

    void canvasReleaseEvent( QgsMapMouseEvent *e ) override;

    //! called when map tool is being deactivated
    void deactivate() override;

  private:
    QPointer<QgsVectorLayer> vlayer; // #2316: self-nulling across the press/release interaction

    /**
     * Returns the geometry of the ring under the point p and sets fid to the feature id,
     * partNum to the part number in the feature and ringNum to the ring number in the part
     */
    QgsGeometry ringUnderPoint( const QgsPointXY &p, QgsFeatureId &fid, int &partNum, int &ringNum );

    /* Rubberband that shows the ring being deleted*/
    QgsRubberBand *mRubberBand = nullptr;

    //The feature, part and ring the mouse was pressed in, to  check we are still in the same ring at release
    // #2316 UI-03-F04: sentinel-initialized — 0 is a VALID fid/part/ring, so
    // a release without a preceding press must read as "nothing captured".
    QgsFeatureId mPressedFid = -1;
    int mPressedPartNum = -1;
    int mPressedRingNum = -1;
};

#endif
