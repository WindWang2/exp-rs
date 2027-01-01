// rs_roi_spectrum_tool.h — polygon ROI mean-spectrum map tool
#pragma once

#include <qgsmaptool.h>
#include <qgsrubberband.h>

#include <QPointer>
#include <QPolygonF>
#include <QVector>

#include <functional>

class QgsMapCanvas;
class QgsRasterLayer;

/**
 * Polygon ROI spectrum tool: the user traces a polygon on the canvas; on
 * release the tool computes the ROI mean spectrum over the raster
 * (SpectralRoiProfile kernel, ADR-0084) and reports it through the callback.
 *
 * Callback contract: called when a finished run is still current — with
 * (values, wavelengths, labels, layerName) on success, or with empty values
 * and the error message in @p layerName on failure. Not called if the raster
 * QPointer has died or deactivate() invalidated the run (including an
 * in-flight compute); the caller must not force another map tool then. On
 * delivery the caller restores the previous map tool and deleteLater()s the
 * tool. A polygon abandoned before finish releases itself.
 */
class RsRoiSpectrumTool : public QgsMapTool
{
    Q_OBJECT

  public:
    using ResultCallback = std::function<void( const QVector<double> &values,
                                               const QVector<double> &wavelengths,
                                               const QVector<QString> &labels,
                                               const QString &layerName )>;

    RsRoiSpectrumTool( QgsMapCanvas *canvas, QgsRasterLayer *rasterLayer,
                       ResultCallback onResult );
    ~RsRoiSpectrumTool() override;

  protected:
    void deactivate() override;
    void canvasPressEvent( QgsMapMouseEvent *e ) override;
    void canvasMoveEvent( QgsMapMouseEvent *e ) override;
    void canvasReleaseEvent( QgsMapMouseEvent *e ) override;
    void canvasDoubleClickEvent( QgsMapMouseEvent *e ) override;

  private:
    void finishPolygon();

    QPointer<QgsRasterLayer> m_rasterLayer;
    ResultCallback m_onResult;
    QgsRubberBand *m_rubberBand = nullptr;
    QPolygonF m_polygon;
    bool m_finished = false;
    // Captured when a compute starts; deactivate() bumps it so that run cannot deliver.
    unsigned m_runToken = 0;
};
