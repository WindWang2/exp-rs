// src/app/map_tools/rs_roi_spectrum_tool.cpp — polygon ROI mean-spectrum tool
#include "rs_roi_spectrum_tool.h"

#include "processing/algorithms/spectral_roi.h"
#include "data/raster/gdal_dataset_wrapper.h"

#include <qgscoordinatetransform.h>
#include <qgsmapcanvas.h>
#include <qgsmapmouseevent.h>
#include <qgsmaptopixel.h>
#include <qgsproject.h>
#include <qgsrasterlayer.h>

#include <QtConcurrent/QtConcurrent>
#include <QFutureWatcher>
#include <cmath>

namespace {
struct SpectrumTaskResult {
  bool success = false;
  QString errorMessage;
  QVector<double> values;
  QVector<double> wavelengths;
  QVector<QString> labels;
  QString layerName;
};
} // namespace

RsRoiSpectrumTool::RsRoiSpectrumTool( QgsMapCanvas *canvas, QgsRasterLayer *rasterLayer,
                                      ResultCallback onResult )
  : QgsMapTool( canvas )
  , m_rasterLayer( rasterLayer )
  , m_onResult( std::move( onResult ) )
{
  m_rubberBand = new QgsRubberBand( canvas, Qgis::GeometryType::Polygon );
  m_rubberBand->setColor( QColor( 255, 120, 0, 100 ) );
  m_rubberBand->setWidth( 2 );
}

RsRoiSpectrumTool::~RsRoiSpectrumTool()
{
  // The canvas scene owns every rubber band. QgsMapCanvas::~QgsMapCanvas
  // qDeleteAll( scene items ) before ~QObject destroys its tool children and
  // nulls our mCanvas on the way out, so a null canvas pointer means the item
  // has already been freed — deleting it here would double free.
  QgsRubberBand *band = m_rubberBand;
  // Release the state first: a virtual call that arrives after the derived
  // destructor ran (unsetMapTool from ~QgsMapTool) must not touch it.
  m_rubberBand = nullptr;
  m_finished = true;
  if ( mCanvas )
    delete band;
}

void RsRoiSpectrumTool::deactivate()
{
  // Invalidate an in-flight compute before any re-entrant callback. The
  // watcher must not call onResult — that is what forces the identify tool.
  ++m_runToken;

  // Abandoned polygon: drop the highlight so it is not painted forever, and
  // release the tool when nobody finishes the polygon on our behalf.
  if ( m_rubberBand )
  {
    m_rubberBand->reset( Qgis::GeometryType::Polygon );
    m_rubberBand->hide();
  }
  if ( !m_finished )
  {
    m_polygon.clear();
    deleteLater();
  }
  QgsMapTool::deactivate();
}

void RsRoiSpectrumTool::canvasPressEvent( QgsMapMouseEvent *e )
{
  if ( e->button() != Qt::LeftButton )
  {
    if ( e->button() == Qt::RightButton && m_polygon.size() >= 3 )
      finishPolygon();
    return;
  }
  if ( m_polygon.isEmpty() )
  {
    m_rubberBand->reset( Qgis::GeometryType::Polygon );
  }
  const QgsPointXY mapPoint = toMapCoordinates( e->pos() );
  m_polygon << QPointF( mapPoint.x(), mapPoint.y() );
  m_rubberBand->addPoint( mapPoint );
}

void RsRoiSpectrumTool::canvasMoveEvent( QgsMapMouseEvent *e )
{
  if ( !m_polygon.isEmpty() )
    m_rubberBand->movePoint( toMapCoordinates( e->pos() ) );
}

void RsRoiSpectrumTool::canvasReleaseEvent( QgsMapMouseEvent *e )
{
  Q_UNUSED( e )
}

void RsRoiSpectrumTool::canvasDoubleClickEvent( QgsMapMouseEvent *e )
{
  Q_UNUSED( e )
  if ( m_polygon.size() >= 3 )
    finishPolygon();
}

void RsRoiSpectrumTool::finishPolygon()
{
  if ( m_finished )
    return;
  m_finished = true;

  if ( m_rasterLayer.isNull() || !m_rasterLayer->isValid()
       || m_polygon.size() < 3 )
  {
    if ( m_onResult )
      m_onResult( {}, {}, {},
                  tr( "An ROI needs at least 3 points and a valid raster layer." ) );
    return;
  }

  QPolygonF roi = m_polygon;
  auto onResult = m_onResult;
  const QgsCoordinateReferenceSystem canvasCrs =
    mCanvas ? mCanvas->mapSettings().destinationCrs() : QgsCoordinateReferenceSystem();
  if ( canvasCrs.isValid() && canvasCrs != m_rasterLayer->crs() )
  {
    // QgsCoordinateTransform throws QgsCsException out of the event path: a
    // failed transform must surface as the error callback, never terminate.
    try
    {
      const QgsCoordinateTransform transform( canvasCrs, m_rasterLayer->crs(),
                                              QgsProject::instance()->transformContext() );
      QPolygonF transformed;
      for ( const QPointF &p : m_polygon )
        transformed << transform.transform( QgsPointXY( p.x(), p.y() ) ).toQPointF();
      roi = transformed;
    }
    catch ( const QgsCsException & )
    {
      if ( onResult )
        onResult( {}, {}, {},
                  tr( "Cannot reproject the ROI to the raster CRS." ) );
      return;
    }
  }

  const QString rasterSource = m_rasterLayer->source();
  const QString rasterName = m_rasterLayer->name();
  const unsigned token = ++m_runToken;

  auto *watcher = new QFutureWatcher<SpectrumTaskResult>( this );
  QObject::connect( watcher, &QFutureWatcher<SpectrumTaskResult>::finished, this, [this, watcher, onResult, token]() {
    SpectrumTaskResult res = watcher->result();
    watcher->deleteLater();
    // A null canvas tool is not a switch (the tool can be driven directly).
    // Some other tool, a bumped token, or a dead layer drops the result.
    const bool switchedAway = mCanvas && mCanvas->mapTool() && mCanvas->mapTool() != this;
    if ( token != m_runToken || m_rasterLayer.isNull() || switchedAway )
      return;
    if ( onResult )
    {
      if ( res.success )
        onResult( res.values, res.wavelengths, res.labels, res.layerName );
      else
        onResult( {}, {}, {}, res.errorMessage );
    }
  } );

  watcher->setFuture( QtConcurrent::run( [rasterSource, rasterName, roi]() -> SpectrumTaskResult {
    SpectrumTaskResult res;
    res.layerName = rasterName;

    SpectralRoiProfile::RoiProfileResult profileResult;
    QString errorMessage;
    if ( !SpectralRoiProfile::meanSpectrum( rasterSource, roi, &profileResult, &errorMessage ) )
    {
      res.success = false;
      res.errorMessage = errorMessage;
      return res;
    }
    if ( profileResult.pixelCount == 0 )
    {
      // The kernel represents an empty ROI as NaN vectors, but this tool's
      // callback contract reserves success for an actual measurement.
      res.success = false;
      res.errorMessage = tr( "The ROI covers no raster pixels" );
      return res;
    }

    res.values.reserve( profileResult.mean.size() );
    for ( float v : profileResult.mean )
      res.values.append( v );

    res.wavelengths.reserve( profileResult.wavelengths.size() );
    for ( float w : profileResult.wavelengths )
      res.wavelengths.append( w );

    // Per-band labels: band description when present, else "波段 N".
    GdalDatasetWrapper ds;
    const bool hasDs = ds.open( rasterSource );
    for ( int b = 1; b <= res.values.size(); ++b )
    {
      QString label;
      if ( hasDs )
        label = ds.bandDescription( b );
      if ( label.isEmpty() )
        label = RsRoiSpectrumTool::tr( "Band %1" ).arg( b );
      res.labels.append( label );
    }

    res.success = true;
    return res;
  } ) );
}
