#include "measure_tool.h"
#include "core/sicnu_logging.h"

#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <qgsrubberband.h>
#include <qgscoordinatereferencesystem.h>
#include <qgscoordinatetransform.h>
#include <qgsexception.h> // QgsCsException
#include <qgsproject.h>
#include <qgspointxy.h>
#include <qgis.h>
#include <qgsunittypes.h>

#include <QMessageBox>
#include <QKeyEvent>

MeasureTool::MeasureTool( QgsMapCanvas *canvas, MeasureMode mode, QObject *parent )
    : QgsMapTool( canvas )
    , mMode( mode )
{
    Q_UNUSED( parent );

    SICNU_LOG_INFO( SicnuLogTags::MapTools, QString( "Measure tool created: mode=%1" )
        .arg( mode == Distance ? "Distance" : "Area" ) );

    mRubberBand = new QgsRubberBand( canvas,
        mMode == Area ? Qgis::GeometryType::Polygon : Qgis::GeometryType::Line );
    mRubberBand->setColor( QColor( 255, 0, 0, 180 ) );
    mRubberBand->setWidth( 2 );
    mRubberBand->show();

    // Configure distance area for geodesic calculations
    updateDistanceArea();

    if ( canvas )
    {
        connect( canvas, &QgsMapCanvas::destinationCrsChanged, this, &MeasureTool::destinationCrsChanged );
    }
    if ( QgsProject *project = QgsProject::instance() )
    {
        connect( project, &QgsProject::crsChanged, this, &MeasureTool::updateDistanceArea );
        connect( project, &QgsProject::ellipsoidChanged, this, &MeasureTool::updateDistanceArea );
    }
}

QgsCoordinateReferenceSystem MeasureTool::currentCrs() const
{
    if ( canvas() && canvas()->mapSettings().destinationCrs().isValid() )
        return canvas()->mapSettings().destinationCrs();
    if ( QgsProject *project = QgsProject::instance() )
        if ( project->crs().isValid() )
            return project->crs();
    return QgsCoordinateReferenceSystem();
}

void MeasureTool::destinationCrsChanged()
{
    updateDistanceArea();

    // X-UI-05-F01: mPoints are coordinates of the CRS they were captured in.
    // Measuring them after the canvas switched CRS silently reports values
    // off by orders of magnitude (degrees read as meters or vice versa), with
    // the stale rubber band "corroborating" the wrong number. Reproject the
    // committed points instead; a point the transform cannot express fails
    // closed to an empty measurement rather than a fabricated one.
    const QgsCoordinateReferenceSystem newCrs = currentCrs();
    if ( mPoints.isEmpty() || !mPointsCrs.isValid() || !newCrs.isValid() || newCrs == mPointsCrs )
        return;

    QgsCoordinateTransform transform( mPointsCrs, newCrs, QgsProject::instance() );
    QVector<QgsPointXY> reprojected;
    reprojected.reserve( mPoints.size() );
    for ( const QgsPointXY &point : std::as_const( mPoints ) )
    {
        try
        {
            reprojected.append( transform.transform( point ) );
        }
        catch ( const QgsCsException & )
        {
            reset();
            return;
        }
    }
    mPoints = reprojected;
    mPointsCrs = newCrs;
    if ( mRubberBand )
    {
        mRubberBand->reset( mMode == Area ? Qgis::GeometryType::Polygon : Qgis::GeometryType::Line );
        for ( const QgsPointXY &point : std::as_const( mPoints ) )
            mRubberBand->addPoint( point );
    }
}

void MeasureTool::updateDistanceArea()
{
    QgsProject *project = QgsProject::instance();
    const QgsCoordinateReferenceSystem crs = currentCrs();

    if ( crs.isValid() )
    {
        // Points already captured are MAP coordinates in the previous canvas
        // CRS. Reinterpreting them under a different CRS yields measurements
        // off by orders of magnitude (degrees read as meters and vice versa),
        // and the rubber band would draw the same wrong shape — the user
        // cannot tell. Abandon the in-progress measurement instead.
        if ( mMeasuredCrs.isValid() && mMeasuredCrs != crs && !mPoints.isEmpty() )
            reset();
        mMeasuredCrs = crs;
        mDistanceArea.setSourceCrs( crs, project ? project->transformContext() : QgsCoordinateTransformContext() );
    }
    if ( project )
    {
        mDistanceArea.setEllipsoid( project->ellipsoid() );
    }
}

MeasureTool::~MeasureTool()
{
    reset();
    delete mRubberBand;
    mRubberBand = nullptr;
}

void MeasureTool::canvasPressEvent( QgsMapMouseEvent *e )
{
    if ( e->button() == Qt::RightButton )
    {
        finishMeasurement();
        return;
    }

    if ( e->button() == Qt::LeftButton )
    {
        // The rubber band carries committed points plus at most one trailing
        // cursor point. Remove that temporary vertex before committing so it
        // cannot become a real vertex or reorder the committed polyline.
        if ( mRubberBand->numberOfVertices() > mPoints.size() )
            mRubberBand->removeLastPoint( 0, false );
        const QgsPointXY point = e->mapPoint();
        mPoints.append( point );
        mPointsCrs = currentCrs();
        mRubberBand->addPoint( point, true );
    }
}

void MeasureTool::canvasMoveEvent( QgsMapMouseEvent *e )
{
    if ( mPoints.isEmpty() )
        return;

    // Update the rubber band to follow the cursor
    if ( mMode == Area )
    {
        if ( mRubberBand->numberOfVertices() > mPoints.size() )
            mRubberBand->removeLastPoint( 0, false );
        mRubberBand->addPoint( e->mapPoint(), true );
    }
    else
    {
        if ( mRubberBand->numberOfVertices() > mPoints.size() )
            mRubberBand->movePoint( e->mapPoint() );
        else
            mRubberBand->addPoint( e->mapPoint(), true );
    }
}

void MeasureTool::canvasReleaseEvent( QgsMapMouseEvent *e )
{
    Q_UNUSED( e );
    // Points are added on press; nothing to do on release
}

void MeasureTool::canvasDoubleClickEvent( QgsMapMouseEvent *e )
{
    // Qt dispatches a second press before the double-click. That press is
    // part of the finishing gesture, not a request for another vertex; when
    // it duplicated the previous committed point, drop it before measuring.
    if ( mPoints.size() >= 2 && mPoints.constLast() == mPoints.at( mPoints.size() - 2 ) )
        mPoints.removeLast();
    Q_UNUSED( e );
    finishMeasurement();
}

void MeasureTool::keyPressEvent( QKeyEvent *e )
{
    if ( e->key() == Qt::Key_Escape )
    {
        reset();
        return;
    }
    QgsMapTool::keyPressEvent( e );
}

void MeasureTool::activate()
{
    updateDistanceArea();
    QgsMapTool::activate();
    reset();
}

void MeasureTool::deactivate()
{
    reset();
    QgsMapTool::deactivate();
}

void MeasureTool::finishMeasurement()
{
    if ( mPoints.size() < 2 )
    {
        reset();
        return;
    }

    updateDistanceArea();

    // A CRS change since the last vertex abandons the measurement inside
    // updateDistanceArea(); never emit a number computed on cleared points.
    if ( mPoints.size() < 2 )
        return;

    SICNU_LOG_INFO( SicnuLogTags::MapTools, QString( "Finishing measurement: %1 points, mode=%2" )
        .arg( mPoints.size() ).arg( mMode == Distance ? "Distance" : "Area" ) );

    double value = 0;
    QString unit;

    if ( mMode == Distance )
    {
        value = mDistanceArea.measureLine( mPoints );
        unit = QgsUnitTypes::toAbbreviatedString( mDistanceArea.lengthUnits() );
    }
    else
    {
        if ( mPoints.size() < 3 )
        {
            reset();
            return;
        }
        value = mDistanceArea.measurePolygon( mPoints );
        unit = QgsUnitTypes::toAbbreviatedString( mDistanceArea.areaUnits() );
    }

    emit measurementComplete( value, unit );

    // Format and display result
    QString label;
    if ( mMode == Distance )
        label = tr( "Distance: %1 %2" ).arg( value, 0, 'f', 2 ).arg( unit );
    else
        label = tr( "Area: %1 %2" ).arg( value, 0, 'f', 2 ).arg( unit );

    QMessageBox::information( canvas(), tr( "Measurement Result" ), label );

    reset();
}

void MeasureTool::reset()
{
    mPoints.clear();
    mPointsCrs = QgsCoordinateReferenceSystem();
    if ( mRubberBand )
    {
        mRubberBand->reset( mMode == Area ? Qgis::GeometryType::Polygon : Qgis::GeometryType::Line );
    }
}
