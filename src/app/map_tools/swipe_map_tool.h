/***************************************************************************
 * swipe_map_tool.h  —  Swipe (curtain) comparison map tool
 ***************************************************************************/
#pragma once

#include <qgsmaptool.h>
#include <qgspointxy.h>
#include <qgsmaplayer.h>

#include <QPointer>

class QgsMapCanvas;
class QgsMapLayer;
class QgsMapCanvasItem;
class QgsMapRendererParallelJob;
class QSlider;
class QTimer;

/**
 * \brief Map tool that renders a swipe/curtain comparison between two layers.
 *
 * The tool draws a vertical or horizontal divider across the canvas.  One
 * side displays the base layer (rendered normally by the canvas) and the
 * other side displays a snapshot of the comparison layer, clipped to the
 * divider.  The divider follows the mouse or can be set programmatically.
 *
 * This is intended for quick visual QA of before/after processing results.
 */
class SwipeMapTool : public QgsMapTool
{
    Q_OBJECT

  public:
    enum class Direction
    {
        Vertical,   //!< Left/right split
        Horizontal  //!< Top/bottom split
    };

    explicit SwipeMapTool( QgsMapCanvas *canvas );
    ~SwipeMapTool() override;

    /**
     * Set the layer rendered by the map canvas on one side of the divider.
     */
    void setBaseLayer( QgsMapLayer *layer );

    /**
     * Set the layer rendered as a snapshot on the other side of the divider.
     */
    void setCompareLayer( QgsMapLayer *layer );

    QgsMapLayer *baseLayer() const { return m_baseLayer; }
    QgsMapLayer *compareLayer() const { return m_compareLayer; }

    /**
     * Divider position as a fraction [0.0, 1.0] across the canvas.
     */
    void setSwipePosition( double fraction );
    double swipePosition() const { return m_swipePosition; }

    /**
     * Split direction.
     */
    void setDirection( Direction direction );
    Direction direction() const { return m_direction; }

    /**
     * Enable/disable mouse-follow mode.  When enabled the divider tracks
     * the mouse position; when disabled it stays at the current position.
     */
    void setMouseFollow( bool follow ) { m_mouseFollow = follow; }
    bool mouseFollow() const { return m_mouseFollow; }

    //! TRUE while a compare-snapshot render job is registered/live
    //! (settlement oracle for tests and teardown asserts).
    bool hasPendingCompareRender() const { return m_renderJob != nullptr; }

    void canvasMoveEvent( QgsMapMouseEvent *e ) override;
    void canvasPressEvent( QgsMapMouseEvent *e ) override;
    void canvasReleaseEvent( QgsMapMouseEvent *e ) override;
    void keyPressEvent( QKeyEvent *e ) override;
    void activate() override;
    void deactivate() override;

  signals:
    void swipePositionChanged( double fraction );
    void directionChanged( Direction direction );

  private:
    void updateSwipeItem();
    void renderCompareSnapshot();
    /// Coalesces extentsChanged renders. The timer only starts the snapshot
    /// job; cancel of a previous job stays inside renderCompareSnapshot.
    void scheduleCompareRender();
    void cancelRenderJob();
    //! Blocking cancel: joins the compare-render's background threads before
    //! returning (a parallel job's cancel() emits finished() synchronously on
    //! the calling thread, which drops m_renderJob via our handler).
    void settleRenderJob();
    void onBaseLayerWillBeDeleted();
    void onCompareLayerWillBeDeleted();

    QPointer<QgsMapLayer> m_baseLayer;
    QPointer<QgsMapLayer> m_compareLayer;

    //! Layer-deletion tripwires: any deletion path that reaches a raster or
    //! vector layer (the types whose destructors emit willBeDeleted — store
    //! removal, project clear, preview overwrite, direct delete) settles
    //! this tool's in-flight compare render first, or a render thread
    //! dereferences the dying layer (#1389). Mesh/point-cloud layers do not
    //! emit the signal in this vendored tree; those rely on the canvas
    //! external-job registry alone.
    QMetaObject::Connection m_baseDeletionConn;
    QMetaObject::Connection m_compareDeletionConn;

    double m_swipePosition = 0.5;
    Direction m_direction = Direction::Vertical;
    bool m_mouseFollow = true;

    class QgsMapCanvasItem *m_swipeItem = nullptr;
    QImage m_compareSnapshot;
    bool m_snapshotDirty = true;

    //! Async compare-layer render (avoids blocking the UI thread).
    QgsMapRendererParallelJob *m_renderJob = nullptr;
    //! 50 ms single-shot. extentsChanged restarts it; the timeout is the
    //! only path that starts a compare render for an extent change.
    QTimer *m_compareRenderTimer = nullptr;
};
