// rs_magic_wand_tool.h — click-to-grow magic-wand ROI map tool (UI3-03-F04).
//
// One canvas click = one Task Center-tracked background growth job: the seed
// pixel is resolved on the main thread, sicnu::analysis::growMagicWandRegion
// runs on a JobEngine worker over a worker-owned GDAL dataset opened by path
// (the roi-spectrum tool's by-path worker pattern — a layer removed or
// destroyed mid-growth has no lifetime coupling to the job), and the grown
// mask is handed to the classification studio widget on the main thread,
// which turns it into the ROI signals. Progress goes through the operator
// context (Task Center progress); cancellation goes through the task cancel
// hook — deactivate() and tool destruction cancel any in-flight job, and the
// result is dropped when cancelGrowth() has invalidated the run (including
// an already-finished task) or the tool, target widget, or layer is gone.
#pragma once

#include <qgsmaptool.h>

#include <QPointer>

#include <memory>

class QgsMapCanvas;
class QgsRasterLayer;
namespace sicnu::app
{
  class GuiJobHandle;
}
namespace rs::app
{
  class ClassificationStudioWidget;
}

class RsMagicWandTool : public QgsMapTool
{
    Q_OBJECT

  public:
    /// @p studio receives the grown region (acceptMagicWandRegion). The
    /// tool reads the layer's file source at click time; the layer must be
    /// valid at that moment.
    RsMagicWandTool( QgsMapCanvas *canvas, QgsRasterLayer *rasterLayer,
                     rs::app::ClassificationStudioWidget *studio );
    ~RsMagicWandTool() override;

    /// True while a background growth job is in flight (clicks are ignored).
    bool busy() const { return mBusy; }

    /// Task Center id of the most recent growth job (-1 when none was ever
    /// submitted) — captured at submit time so it stays observable after the
    /// task reaches a terminal state (the handle resets its own id then).
    long lastTaskId() const;

    /// Spectral tolerance bound for the growth (mean-per-band squared
    /// distance to the seed spectrum). Default 5.0 — the studio widget's
    /// runMagicWandAt default domain.
    void setSpectralTolerance( double tolerance ) { mSpectralTolerance = tolerance; }
    double spectralTolerance() const { return mSpectralTolerance; }

  protected:
    void deactivate() override;
    void canvasReleaseEvent( QgsMapMouseEvent *e ) override;

  private:
    void startGrowth( const QPoint &seedPixel, const QString &layerSource );
    void cancelGrowth();

    QPointer<QgsRasterLayer> mRasterLayer;
    QPointer<rs::app::ClassificationStudioWidget> mStudio;
    sicnu::app::GuiJobHandle *mJob = nullptr;
    double mSpectralTolerance = 5.0;
    bool mBusy = false;
    long mLastTaskId = -1;
    // Bumped by cancelGrowth() before cancel(), which can replay success
    // while this tool is still the canvas map tool.
    int mAcceptGeneration = 0;
};
