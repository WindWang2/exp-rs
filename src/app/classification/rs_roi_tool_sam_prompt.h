// rs_roi_tool_sam_prompt.h — Interactive SAM click/box extraction map tool.
//
// Lets the user click positive foreground points (left-click), negative
// background points (right-click or Shift+left-click), or drag a bounding box
// prompt over the active raster canvas, then executes prompt-guided
// segmentation asynchronously off the GUI thread (RsScanPool, mirroring
// RsRoiToolMagicWand) and emits roiDrawn(geom, classId) on completion.
#pragma once

#include "rs_roi_tool_base.h"

#include "qgsgeometry.h"
#include "qgspointxy.h"

#include <QString>
#include <QVector>
#include <cstdint>
#include <functional>

class QgsMapMouseEvent;
class QgsRubberBand;
class QgsVertexMarker;

struct SamPointPrompt
{
    QgsPointXY mapPoint;
    int pixelCol = 0;
    int pixelRow = 0;
    bool positive = true; ///< true=foreground (label 1), false=background (label 0)
};

struct SamBoxPrompt
{
    bool valid = false;
    QgsPointXY topLeftMap;
    QgsPointXY bottomRightMap;
    int col0 = 0;
    int row0 = 0;
    int col1 = 0;
    int row1 = 0;
};

struct SamPromptResult
{
    bool ok = false;
    int classId = 0;
    QString modelId;
    QString backendUsed; ///< "onnx" or "prompt_spectral_fallback"
    QVector<QVector<QgsPointXY>> rings;
    /// One polygon per connected component ([outer, holes...]). Empty when an
    /// injected backend only filled rings.
    QVector<QgsPolygonXY> polygons;
    QString errorMessage;
};

/// Injectable inference callback: takes (rasterPath, modelId, points, box, windowWidth, windowHeight)
/// and fills a binary mask (0/1) over the local crop window, returning the backend tag.
using SamInferenceBackend = std::function<bool(
    const QString &rasterPath,
    const QString &modelId,
    const QVector<SamPointPrompt> &points,
    const SamBoxPrompt &box,
    QVector<QVector<QgsPointXY>> *outRings,
    QString *outBackend,
    QString *outError )>;

class RsRoiToolSamPrompt : public RsRoiToolBase
{
    Q_OBJECT

  public:
    explicit RsRoiToolSamPrompt( QgsMapCanvas *canvas );
    ~RsRoiToolSamPrompt() override;

    void setSourceData( const QString &rasterPath ) { mRasterPath = rasterPath; }
    QString sourceData() const { return mRasterPath; }

    void setModelId( const QString &modelId ) { mModelId = modelId; }
    QString modelId() const { return mModelId; }

    void setInferenceBackend( SamInferenceBackend backend ) { mBackend = std::move( backend ); }

    const QVector<SamPointPrompt> &pointPrompts() const { return mPointPrompts; }
    const SamBoxPrompt &boxPrompt() const { return mBoxPrompt; }

    /// Clears all accumulated click/box prompts and canvas overlays.
    void clearPrompts();

    /// GUI-thread landing called by the async worker runnable.
    void landSamResult( quint64 requestId, const SamPromptResult &result );

    void canvasPressEvent( QgsMapMouseEvent *e ) override;
    void canvasMoveEvent( QgsMapMouseEvent *e ) override;
    void canvasReleaseEvent( QgsMapMouseEvent *e ) override;
    void deactivate() override;

  signals:
    void samPromptEvaluated( const SamPromptResult &result );
    /// Emitted when a prompt refinement supersedes a previously accepted geometry
    /// (e.g. adding a negative point after an initial positive segmentation).
    void roiRevised( const QgsGeometry &geom, int classId );

  private:
    void triggerAsyncSegmentation();
    void clearMarkers();

    QString mRasterPath;
    QString mModelId = QStringLiteral( "sam-building" );
    SamInferenceBackend mBackend;

    QVector<SamPointPrompt> mPointPrompts;
    SamBoxPrompt mBoxPrompt;
    bool mDraggingBox = false;
    QgsPointXY mDragStartMap;
    QgsRubberBand *mBoxRubberBand = nullptr;
    QVector<QgsVertexMarker *> mMarkers;
    quint64 mRequestEpoch = 0;
    int mEmittedGenerationCount = 0;
};
