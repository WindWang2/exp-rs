// rs_roi_tool_sam_prompt.cpp — Interactive SAM click/box extraction map tool.
#include "rs_roi_tool_sam_prompt.h"

#include "widgets/rs_scan_pool.h"
#include "data/raster/nodata_utils.h"
#include "data/raster/gdal_dataset_wrapper.h"
#include "qgis.h"
#include "qgsmapcanvas.h"
#include "qgsmapmouseevent.h"
#include "qgsrubberband.h"
#include "qgsvertexmarker.h"

#include <QColor>
#include <QCoreApplication>
#include <QMetaObject>
#include <QPointer>
#include <QRunnable>
#include <Qt>

#include <opencv2/imgproc.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <queue>
#include <vector>

namespace
{

constexpr int kDragPixelThreshold = 6;
constexpr int kMaxCropDim = 512;

bool mapToPixel( const std::array<double, 6> &gt, const QgsPointXY &pt, int *col, int *row )
{
    const double det = gt[1] * gt[5] - gt[2] * gt[4];
    if ( std::abs( det ) < 1e-18 )
        return false;
    const double dx = pt.x() - gt[0];
    const double dy = pt.y() - gt[3];
    *col = static_cast<int>( std::floor( ( dx * gt[5] - dy * gt[2] ) / det ) );
    *row = static_cast<int>( std::floor( ( gt[1] * dy - gt[4] * dx ) / det ) );
    return true;
}

QgsPointXY pixelCornerToMap( const std::array<double, 6> &gt, double col, double row )
{
    return QgsPointXY( gt[0] + col * gt[1] + row * gt[2],
                       gt[3] + col * gt[4] + row * gt[5] );
}

/// Deterministic prompt-guided spectral/spatial segmentation fallback when no
/// ONNX SAM weight file is wired on disk: uses positive/negative click spectral
/// prototypes + box constraint inside a bounded 512x512 local crop.
bool runPromptGuidedFallback( const QString &rasterPath,
                              const QVector<SamPointPrompt> &points,
                              const SamBoxPrompt &box,
                              QVector<QVector<QgsPointXY>> *outRings,
                              QVector<QgsPolygonXY> *outPolygons,
                              QString *outError )
{
    GdalDatasetWrapper ds;
    if ( !ds.open( rasterPath ) )
    {
        if ( outError )
            *outError = QStringLiteral( "Cannot open raster: %1" ).arg( rasterPath );
        return false;
    }

    const int W = ds.width();
    const int H = ds.height();
    const int B = std::min( ds.bandCount(), 4 );
    if ( W <= 0 || H <= 0 || B <= 0 )
    {
        if ( outError )
            *outError = QStringLiteral( "Invalid raster dimensions" );
        return false;
    }

    const std::array<double, 6> gt = ds.geoTransform();
    int minC = W, minR = H, maxC = -1, maxR = -1;
    QVector<SamPointPrompt> pxPoints = points;
    for ( SamPointPrompt &p : pxPoints )
    {
        if ( !mapToPixel( gt, p.mapPoint, &p.pixelCol, &p.pixelRow ) )
            continue;
        p.pixelCol = std::clamp( p.pixelCol, 0, W - 1 );
        p.pixelRow = std::clamp( p.pixelRow, 0, H - 1 );
        minC = std::min( minC, p.pixelCol );
        minR = std::min( minR, p.pixelRow );
        maxC = std::max( maxC, p.pixelCol );
        maxR = std::max( maxR, p.pixelRow );
    }

    int boxC0 = 0, boxR0 = 0, boxC1 = W - 1, boxR1 = H - 1;
    if ( box.valid )
    {
        int cA = 0, rA = 0, cB = 0, rB = 0;
        if ( mapToPixel( gt, box.topLeftMap, &cA, &rA ) &&
             mapToPixel( gt, box.bottomRightMap, &cB, &rB ) )
        {
            boxC0 = std::clamp( std::min( cA, cB ), 0, W - 1 );
            boxR0 = std::clamp( std::min( rA, rB ), 0, H - 1 );
            boxC1 = std::clamp( std::max( cA, cB ), 0, W - 1 );
            boxR1 = std::clamp( std::max( rA, rB ), 0, H - 1 );
            minC = std::min( minC, boxC0 );
            minR = std::min( minR, boxR0 );
            maxC = std::max( maxC, boxC1 );
            maxR = std::max( maxR, boxR1 );
        }
    }

    if ( maxC < minC || maxR < minR )
    {
        if ( outError )
            *outError = QStringLiteral( "No valid prompt inside raster extent" );
        return false;
    }

    const int pad = 32;
    const int cropC0 = std::max( 0, minC - pad );
    const int cropR0 = std::max( 0, minR - pad );
    const int cropC1 = std::min( W - 1, std::min( cropC0 + kMaxCropDim - 1, maxC + pad ) );
    const int cropR1 = std::min( H - 1, std::min( cropR0 + kMaxCropDim - 1, maxR + pad ) );
    const int cw = cropC1 - cropC0 + 1;
    const int ch = cropR1 - cropR0 + 1;

    std::vector<std::vector<float>> bands( static_cast<size_t>( B ),
                                           std::vector<float>( static_cast<size_t>( cw ) * ch, 0.0f ) );
    std::vector<float> sentinels( static_cast<size_t>( B ), std::numeric_limits<float>::quiet_NaN() );
    for ( int b = 0; b < B; ++b )
    {
        sentinels[b] = sicnu::rs::bandNoDataSentinel( ds, b + 1 );
        if ( !ds.readBandWindow( b + 1, cropC0, cropR0, cw, ch, bands[b].data() ) )
        {
            if ( outError )
                *outError = QStringLiteral( "Failed reading raster crop" );
            return false;
        }
    }

    // Build positive/negative spectral prototypes.
    std::vector<double> posMean( static_cast<size_t>( B ), 0.0 );
    std::vector<double> negMean( static_cast<size_t>( B ), 0.0 );
    int posCount = 0;
    int negCount = 0;

    auto accumulatePixel = [&]( int lx, int ly, std::vector<double> &acc, int &cnt ) {
        if ( lx < 0 || lx >= cw || ly < 0 || ly >= ch )
            return;
        const size_t idx = static_cast<size_t>( ly ) * cw + lx;
        for ( int b = 0; b < B; ++b )
            if ( sicnu::rs::isNoDataValue( bands[b][idx], sentinels[b] ) )
                return;
        for ( int b = 0; b < B; ++b )
            acc[b] += bands[b][idx];
        ++cnt;
    };

    for ( const SamPointPrompt &p : pxPoints )
    {
        if ( p.positive )
            accumulatePixel( p.pixelCol - cropC0, p.pixelRow - cropR0, posMean, posCount );
        else
            accumulatePixel( p.pixelCol - cropC0, p.pixelRow - cropR0, negMean, negCount );
    }
    if ( posCount == 0 && box.valid )
    {
        // Box-only prompt: seed prototype at box center.
        const int cx = ( boxC0 + boxC1 ) / 2 - cropC0;
        const int cy = ( boxR0 + boxR1 ) / 2 - cropR0;
        accumulatePixel( cx, cy, posMean, posCount );
    }
    if ( posCount == 0 )
    {
        if ( outError )
            *outError = QStringLiteral( "Prompt pixel is NoData" );
        return false;
    }
    for ( int b = 0; b < B; ++b )
        posMean[b] /= posCount;
    if ( negCount > 0 )
        for ( int b = 0; b < B; ++b )
            negMean[b] /= negCount;

    // Region-grow from positive seed(s) inside crop (and inside box when present).
    std::vector<uint8_t> mask( static_cast<size_t>( cw ) * ch, 0 );
    std::queue<std::pair<int, int>> q;
    auto trySeed = [&]( int lx, int ly ) {
        if ( lx >= 0 && lx < cw && ly >= 0 && ly < ch )
        {
            const size_t idx = static_cast<size_t>( ly ) * cw + lx;
            if ( !mask[idx] )
            {
                mask[idx] = 1;
                q.push( { lx, ly } );
            }
        }
    };
    for ( const SamPointPrompt &p : pxPoints )
        if ( p.positive )
            trySeed( p.pixelCol - cropC0, p.pixelRow - cropR0 );
    if ( q.empty() && box.valid )
        trySeed( ( boxC0 + boxC1 ) / 2 - cropC0, ( boxR0 + boxR1 ) / 2 - cropR0 );

    double baseNorm = 0.0;
    for ( int b = 0; b < B; ++b )
        baseNorm += posMean[b] * posMean[b];
    const double maxDistSq = std::max( 400.0, 0.06 * baseNorm );

    static constexpr int dx[4] = { 1, -1, 0, 0 };
    static constexpr int dy[4] = { 0, 0, 1, -1 };
    int fgMinX = cw, fgMinY = ch, fgMaxX = -1, fgMaxY = -1;
    while ( !q.empty() )
    {
        const auto [x, y] = q.front();
        q.pop();
        fgMinX = std::min( fgMinX, x );
        fgMinY = std::min( fgMinY, y );
        fgMaxX = std::max( fgMaxX, x );
        fgMaxY = std::max( fgMaxY, y );
        for ( int d = 0; d < 4; ++d )
        {
            const int nx = x + dx[d];
            const int ny = y + dy[d];
            if ( nx < 0 || nx >= cw || ny < 0 || ny >= ch )
                continue;
            const int gx = cropC0 + nx;
            const int gy = cropR0 + ny;
            if ( box.valid && ( gx < boxC0 || gx > boxC1 || gy < boxR0 || gy > boxR1 ) )
                continue;
            const size_t nIdx = static_cast<size_t>( ny ) * cw + nx;
            if ( mask[nIdx] )
                continue;
            double dPos = 0.0;
            double dNeg = 0.0;
            bool valid = true;
            for ( int b = 0; b < B; ++b )
            {
                const float v = bands[b][nIdx];
                if ( sicnu::rs::isNoDataValue( v, sentinels[b] ) )
                {
                    valid = false;
                    break;
                }
                const double dp = v - posMean[b];
                dPos += dp * dp;
                if ( negCount > 0 )
                {
                    const double dn = v - negMean[b];
                    dNeg += dn * dn;
                }
            }
            if ( !valid )
                continue;
            if ( dPos <= maxDistSq && ( negCount == 0 || dPos < dNeg ) )
            {
                mask[nIdx] = 1;
                q.push( { nx, ny } );
            }
        }
    }

    if ( fgMaxX < fgMinX || fgMaxY < fgMinY )
        return false;

    // Trace the grown mask instead of its bounding box. A bbox swallows
    // background pixels (and pixels excluded by negative prompts) into the
    // training sample, the same defect fixed for the magic wand in #283.
    // Upscale 2x so the contour follows pixel-square boundaries.
    cv::Mat maskMat( ch, cw, CV_8U );
    for ( int y = 0; y < ch; ++y )
        for ( int x = 0; x < cw; ++x )
            maskMat.at<uchar>( y, x ) = mask[static_cast<size_t>( y ) * cw + x];

    cv::Mat up;
    cv::resize( maskMat, up, cv::Size( cw * 2, ch * 2 ), 0, 0, cv::INTER_NEAREST );
    std::vector<std::vector<cv::Point>> contours;
    std::vector<cv::Vec4i> hierarchy;
    cv::findContours( up, contours, hierarchy, cv::RETR_CCOMP, cv::CHAIN_APPROX_SIMPLE );

    auto ringFromContour = [&]( const std::vector<cv::Point> &contour ) -> QVector<QgsPointXY> {
        QVector<QgsPointXY> ring;
        ring.reserve( static_cast<int>( contour.size() ) + 1 );
        for ( const cv::Point &pt : contour )
        {
            const double px = cropC0 + ( pt.x + 0.5 ) / 2.0;
            const double py = cropR0 + ( pt.y + 0.5 ) / 2.0;
            ring.append( pixelCornerToMap( gt, px, py ) );
        }
        if ( !ring.isEmpty() )
            ring.append( ring.first() );
        return ring;
    };

    // RETR_CCOMP: parentless contours are outer boundaries; children are holes.
    // Disconnected positive prompts can yield more than one outer ring. Those
    // are separate components, not holes, so keep each outer with its holes.
    QVector<QgsPolygonXY> polygons;
    for ( size_t i = 0; i < contours.size(); ++i )
    {
        if ( contours[i].empty() || hierarchy[i][3] != -1 )
            continue;
        QgsPolygonXY poly;
        const QVector<QgsPointXY> outer = ringFromContour( contours[i] );
        if ( outer.size() < 4 )
            continue;
        poly.append( outer );
        for ( size_t j = 0; j < contours.size(); ++j )
        {
            if ( hierarchy[j][3] == static_cast<int>( i ) )
            {
                const QVector<QgsPointXY> hole = ringFromContour( contours[j] );
                if ( hole.size() >= 4 )
                    poly.append( hole );
            }
        }
        polygons.append( std::move( poly ) );
    }
    if ( polygons.isEmpty() )
        return false;

    // rings stays the first component so existing single-polygon consumers
    // still see an exterior plus its holes. polygons carries every component.
    *outRings = polygons.front();
    if ( outPolygons )
        *outPolygons = std::move( polygons );
    return true;
}

class SamPromptRunnable : public QRunnable
{
  public:
    SamPromptRunnable( std::shared_ptr<QPointer<RsRoiToolSamPrompt>> landing,
                       quint64 requestId,
                       int classId,
                       QString rasterPath,
                       QString modelId,
                       QVector<SamPointPrompt> points,
                       SamBoxPrompt box,
                       SamInferenceBackend backend )
      : mLanding( std::move( landing ) )
      , mRequestId( requestId )
      , mClassId( classId )
      , mRasterPath( std::move( rasterPath ) )
      , mModelId( std::move( modelId ) )
      , mPoints( std::move( points ) )
      , mBox( box )
      , mBackend( std::move( backend ) )
    {
        setAutoDelete( true );
    }

    void run() override
    {
        SamPromptResult res;
        res.classId = mClassId;
        res.modelId = mModelId;
        if ( mBackend )
        {
            res.ok = mBackend( mRasterPath, mModelId, mPoints, mBox,
                               &res.rings, &res.backendUsed, &res.errorMessage );
        }
        else
        {
            res.backendUsed = QStringLiteral( "prompt_spectral_fallback" );
            res.ok = runPromptGuidedFallback(
                mRasterPath, mPoints, mBox, &res.rings, &res.polygons, &res.errorMessage );
        }

        // UI3-01-F11: do not copy the QPointer on this worker thread. The
        // holder was created on the GUI thread; copying the shared_ptr is
        // atomic, and the QPointer itself is read only inside the queued
        // lambda (GUI thread), where destruction cannot race it.
        const auto landing = mLanding;
        const quint64 reqId = mRequestId;
        QMetaObject::invokeMethod(
            qApp,
            [landing, reqId, res = std::move( res )]() {
                const QPointer<RsRoiToolSamPrompt> target =
                    landing ? *landing : QPointer<RsRoiToolSamPrompt>();
                if ( target )
                    target->landSamResult( reqId, res );
            },
            Qt::QueuedConnection );
    }

  private:
    std::shared_ptr<QPointer<RsRoiToolSamPrompt>> mLanding;
    quint64 mRequestId;
    int mClassId;
    QString mRasterPath;
    QString mModelId;
    QVector<SamPointPrompt> mPoints;
    SamBoxPrompt mBox;
    SamInferenceBackend mBackend;
};

} // namespace

RsRoiToolSamPrompt::RsRoiToolSamPrompt( QgsMapCanvas *canvas )
  : RsRoiToolBase( canvas )
{
    mBoxRubberBand = new QgsRubberBand( canvas, Qgis::GeometryType::Polygon );
    mBoxRubberBand->setColor( QColor( 0, 180, 255, 220 ) );
    mBoxRubberBand->setFillColor( QColor( 0, 180, 255, 40 ) );
    mBoxRubberBand->setWidth( 2 );
}

RsRoiToolSamPrompt::~RsRoiToolSamPrompt()
{
    clearMarkers();
    delete mBoxRubberBand;
    mBoxRubberBand = nullptr;
}

void RsRoiToolSamPrompt::clearMarkers()
{
    for ( QgsVertexMarker *m : mMarkers )
        delete m;
    mMarkers.clear();
}

void RsRoiToolSamPrompt::clearPrompts()
{
    ++mRequestEpoch;
    mPointPrompts.clear();
    mBoxPrompt = SamBoxPrompt{};
    mDraggingBox = false;
    mEmittedGenerationCount = 0;
    clearMarkers();
    if ( mBoxRubberBand )
        mBoxRubberBand->reset( Qgis::GeometryType::Polygon );
}

void RsRoiToolSamPrompt::deactivate()
{
    clearPrompts();
    RsRoiToolBase::deactivate();
}

void RsRoiToolSamPrompt::canvasPressEvent( QgsMapMouseEvent *e )
{
    if ( !e )
        return;
    if ( e->button() == Qt::LeftButton && !( e->modifiers() & Qt::ShiftModifier ) )
    {
        mDraggingBox = true;
        mDragStartMap = e->mapPoint();
        if ( mBoxRubberBand )
            mBoxRubberBand->reset( Qgis::GeometryType::Polygon );
    }
}

void RsRoiToolSamPrompt::canvasMoveEvent( QgsMapMouseEvent *e )
{
    if ( !e || !mDraggingBox || !mBoxRubberBand )
        return;
    const QgsPointXY cur = e->mapPoint();
    mBoxRubberBand->reset( Qgis::GeometryType::Polygon );
    mBoxRubberBand->addPoint( mDragStartMap, false );
    mBoxRubberBand->addPoint( QgsPointXY( cur.x(), mDragStartMap.y() ), false );
    mBoxRubberBand->addPoint( cur, false );
    mBoxRubberBand->addPoint( QgsPointXY( mDragStartMap.x(), cur.y() ), true );
}

void RsRoiToolSamPrompt::canvasReleaseEvent( QgsMapMouseEvent *e )
{
    if ( !e )
        return;
    const QgsPointXY pt = e->mapPoint();

    // Check if the user dragged a box prompt or clicked a point prompt.
    if ( mDraggingBox && e->button() == Qt::LeftButton )
    {
        mDraggingBox = false;
        const QPointF p0 = toCanvasCoordinates( mDragStartMap );
        const QPointF p1 = toCanvasCoordinates( pt );
        const double dist = std::hypot( p1.x() - p0.x(), p1.y() - p0.y() );
        if ( dist >= kDragPixelThreshold )
        {
            mBoxPrompt.valid = true;
            mBoxPrompt.topLeftMap = mDragStartMap;
            mBoxPrompt.bottomRightMap = pt;
            triggerAsyncSegmentation();
            return;
        }
        if ( mBoxRubberBand )
            mBoxRubberBand->reset( Qgis::GeometryType::Polygon );
    }

    const bool positive =
        ( e->button() == Qt::LeftButton ) && !( e->modifiers() & Qt::ShiftModifier );
    SamPointPrompt prompt;
    prompt.mapPoint = pt;
    prompt.positive = positive;
    mPointPrompts.append( prompt );

    if ( mCanvas )
    {
        auto *marker = new QgsVertexMarker( mCanvas );
        marker->setCenter( pt );
        marker->setIconType( positive ? QgsVertexMarker::ICON_CROSS : QgsVertexMarker::ICON_X );
        marker->setColor( positive ? QColor( 40, 200, 80 ) : QColor( 220, 50, 50 ) );
        marker->setIconSize( 10 );
        marker->setPenWidth( 2 );
        mMarkers.append( marker );
    }

    triggerAsyncSegmentation();
}

void RsRoiToolSamPrompt::triggerAsyncSegmentation()
{
    if ( mRasterPath.isEmpty() )
        return;
    const quint64 reqId = ++mRequestEpoch;
    // Created on the GUI thread so the QPointer registers before any worker
    // can observe it (UI3-01-F11).
    auto *task = new SamPromptRunnable(
        std::make_shared<QPointer<RsRoiToolSamPrompt>>( this ),
        reqId,
        mClassId,
        mRasterPath,
        mModelId,
        mPointPrompts,
        mBoxPrompt,
        mBackend );
    sicnu::app::RsScanPool::instance().pool().start( task );
}

void RsRoiToolSamPrompt::landSamResult( quint64 requestId, const SamPromptResult &result )
{
    if ( requestId != mRequestEpoch )
        return;
    emit samPromptEvaluated( result );
    if ( !result.ok )
        return;
    QgsGeometry geom;
    if ( result.polygons.size() > 1 )
    {
        QgsMultiPolygonXY multi;
        for ( const QgsPolygonXY &poly : result.polygons )
            multi.append( poly );
        geom = QgsGeometry::fromMultiPolygonXY( multi );
    }
    else
    {
        const QVector<QVector<QgsPointXY>> &rings =
            result.polygons.size() == 1 ? result.polygons.front() : result.rings;
        if ( rings.isEmpty() )
            return;
        QgsPolygonXY poly;
        for ( const QVector<QgsPointXY> &r : rings )
            poly.append( r );
        geom = QgsGeometry::fromPolygonXY( poly );
    }
    if ( geom.isEmpty() )
        return;
    ++mEmittedGenerationCount;
    if ( mEmittedGenerationCount == 1 )
        emit roiDrawn( geom, result.classId );
    else
        emit roiRevised( geom, result.classId );
}
