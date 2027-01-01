// src/app/workbench/classification_studio_widget.cpp — D15 Package G + F12
// studio intelligence panels.
#include "classification_studio_widget.h"

#include "analysis/classification/rs_magic_wand.h"

#include "qgsrasterlayer.h"

#include <QComboBox>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QSlider>
#include <QTableWidget>
#include <QVBoxLayout>

#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace rs::app
{

// ---------------------------------------------------------------------------
// RsRoiMagicWandTool
// ---------------------------------------------------------------------------

RsRoiMagicWandTool::RsRoiMagicWandTool( QObject *parent )
    : QObject( parent )
{
}

namespace
{
  // Thin widget-side bridge to the Qt-free growing core (UI3-03-F04): the
  // similarity metric, traversal and NoData policy now live in
  // sicnu::analysis::growMagicWandRegion; this seam only adapts the layer.
  sicnu::analysis::MagicWandRegion growWandRegion( const QPoint &seedPixel,
                                                   const QgsRasterLayer *rasterLayer,
                                                   double spectralTolerance,
                                                   int maxPixels,
                                                   int connectivity )
  {
    if ( !rasterLayer || !rasterLayer->isValid() )
      return {};
    sicnu::analysis::RasterLayerMagicWandSource source( rasterLayer );
    sicnu::analysis::MagicWandParams params;
    params.seedX = seedPixel.x();
    params.seedY = seedPixel.y();
    params.spectralTolerance = spectralTolerance;
    params.maxPixels = maxPixels;
    params.connectivity = connectivity;
    return sicnu::analysis::growMagicWandRegion( source, params );
  }

  // Directed crack edges around the mask union; interior stays on the
  // left.  Vertices at integer lattice corners.  A saddle vertex carries
  // two outgoing edges — both are kept.
  struct Edge
  {
      int x1, y1, x2, y2;
  };

  std::vector<QPolygonF> maskOutlines( const std::vector<uint8_t> &mask, int width, int height )
  {
    const auto inside = [&]( int x, int y )
    {
      return x >= 0 && x < width && y >= 0 && y < height && mask[static_cast<size_t>( y ) * width + x] != 0;
    };
    std::map<std::pair<int64_t, int64_t>, std::vector<Edge>> edgeMap;
    const auto key = []( int x, int y )
    { return std::make_pair( static_cast<int64_t>( x ), static_cast<int64_t>( y ) ); };
    const auto addEdge = [&]( const Edge &e )
    { edgeMap[key( e.x1, e.y1 )].push_back( e ); };

    for ( int y = 0; y < height; ++y )
      for ( int x = 0; x < width; ++x )
      {
        if ( !inside( x, y ) )
          continue;
        // Screen coordinates: +x right, +y down.  Keeping the mask cell on
        // the LEFT of travel direction:
        if ( !inside( x, y - 1 ) )
          addEdge( { x, y, x + 1, y } );               // top: left->right
        if ( !inside( x + 1, y ) )
          addEdge( { x + 1, y, x + 1, y + 1 } );       // right: up->down
        if ( !inside( x, y + 1 ) )
          addEdge( { x + 1, y + 1, x, y + 1 } );       // bottom: right->left
        if ( !inside( x - 1, y ) )
          addEdge( { x, y + 1, x, y } );               // left: down->up
      }

    std::vector<QPolygonF> loops;
    while ( !edgeMap.empty() )
    {
      // Pick the first vertex that still owns an unconsumed edge; buckets
      // drained by the walk below are erased on the spot, so no empty
      // bucket can ever be dereferenced here.
      Edge first { 0, 0, 0, 0 };
      bool foundStart = false;
      for ( auto it = edgeMap.begin(); it != edgeMap.end() && !foundStart; )
      {
        if ( it->second.empty() )
          it = edgeMap.erase( it );
        else
        {
          first = it->second.front();
          it->second.erase( it->second.begin() );
          foundStart = true;
        }
      }
      if ( !foundStart )
        break;
      QPolygonF loop;
      loop.append( QPointF( first.x1, first.y1 ) );
      int cx = first.x2, cy = first.y2;
      int px = first.x1, py = first.y1;
      while ( ( cx != first.x1 || cy != first.y1 ) && !edgeMap.empty() )
      {
        loop.append( QPointF( cx, cy ) );
        // Prefer the sharpest right turn when a saddle vertex offers two
        // outgoing edges (keeps loops consistent through checker corners).
        auto bucketIt = edgeMap.find( key( cx, cy ) );
        if ( bucketIt == edgeMap.end() || bucketIt->second.empty() )
          break; // broken chain (should not happen for closed masks)
        Edge chosen = bucketIt->second.front();
        size_t chosenIndex = 0;
        int bestTurn = -1;
        const int inX = cx - px, inY = cy - py;
        for ( size_t i = 0; i < bucketIt->second.size(); ++i )
        {
          const Edge &e = bucketIt->second[i];
          const int outX = e.x2 - e.x1, outY = e.y2 - e.y1;
          // cross > 0: right turn in screen coords (y down).
          const int cross = inX * outY - inY * outX;
          const int turn = cross > 0 ? 2 : ( cross < 0 ? 0 : 1 );
          if ( turn > bestTurn )
          {
            bestTurn = turn;
            chosen = e;
            chosenIndex = i;
          }
        }
        bucketIt->second.erase( bucketIt->second.begin() + static_cast<std::ptrdiff_t>( chosenIndex ) );
        if ( bucketIt->second.empty() )
          edgeMap.erase( bucketIt );
        px = cx;
        py = cy;
        cx = chosen.x2;
        cy = chosen.y2;
      }
      loop.append( QPointF( first.x1, first.y1 ) ); // close
      if ( loop.size() >= 4 )
        loops.push_back( loop );
    }
    // Longest loop first: the outer boundary dominates.
    std::sort( loops.begin(), loops.end(), []( const QPolygonF &a, const QPolygonF &b )
               { return a.boundingRect().width() * a.boundingRect().height() > b.boundingRect().width() * b.boundingRect().height(); } );
    return loops;
  }
} // namespace

namespace
{
  QPainterPath wandRegionPath( const std::vector<QPolygonF> &loops )
  {
    QPainterPath path;
    for ( const QPolygonF &loop : loops )
      if ( loop.size() >= 4 )
        path.addPolygon( loop );
    // Every boundary loop toggles interior state. Interior rings therefore
    // remain outside the ROI instead of being flattened into the outer ring.
    path.setFillRule( Qt::OddEvenFill );
    return path;
  }
} // namespace

QPainterPath RsRoiMagicWandTool::extractRegionPath( const QPoint &seedPixel,
                                                    const QgsRasterLayer *rasterLayer,
                                                    double spectralTolerance,
                                                    int maxPixels,
                                                    int connectivity )
{
  const sicnu::analysis::MagicWandRegion region =
    growWandRegion( seedPixel, rasterLayer, spectralTolerance, maxPixels, connectivity );
  const std::vector<QPolygonF> loops = maskOutlines( region.mask, region.width, region.height );
  return wandRegionPath( loops );
}

QPolygonF RsRoiMagicWandTool::extractRegion( const QPoint &seedPixel,
                                             const QgsRasterLayer *rasterLayer,
                                             double spectralTolerance,
                                             int maxPixels,
                                             int connectivity )
{
  QPolygonF polygon;
  const sicnu::analysis::MagicWandRegion region =
    growWandRegion( seedPixel, rasterLayer, spectralTolerance, maxPixels, connectivity );
  const std::vector<QPolygonF> loops = maskOutlines( region.mask, region.width, region.height );
  if ( !loops.empty() )
    polygon = loops.front();
  return polygon;
}

// ---------------------------------------------------------------------------
// FeatureScatterWidget
// ---------------------------------------------------------------------------

namespace
{
  QColor densityColor( double t )
  {
    // 5-stop viridis-like LUT: dark violet -> blue -> teal -> green -> yellow.
    static const int stops[5][3] = {
      { 68, 1, 84 }, { 59, 82, 139 }, { 33, 145, 140 }, { 94, 201, 98 }, { 253, 231, 37 } };
    t = std::clamp( t, 0.0, 1.0 ) * 4.0;
    const int i = std::min( 3, static_cast<int>( t ) );
    const double f = t - i;
    const auto mix = [&]( int c )
    { return static_cast<int>( std::lround( stops[i][c] * ( 1.0 - f ) + stops[i + 1][c] * f ) ); };
    return QColor( mix( 0 ), mix( 1 ), mix( 2 ) );
  }
} // namespace

FeatureScatterWidget::FeatureScatterWidget( QWidget *parent )
    : QWidget( parent )
{
  setMinimumSize( 120, 90 );
}

void FeatureScatterWidget::setGridBinning( int binsX, int binsY )
{
  mBinsX = std::clamp( binsX, 1, 200 );
  mBinsY = std::clamp( binsY, 1, 200 );
  mDirty = true;
  update();
}

void FeatureScatterWidget::setData( std::span<const float> xFeatures,
                                    std::span<const float> yFeatures,
                                    std::span<const int> labels,
                                    const QString &xLabel,
                                    const QString &yLabel )
{
  const size_t n = std::min( xFeatures.size(), yFeatures.size() );
  mX.assign( xFeatures.begin(), xFeatures.begin() + n );
  mY.assign( yFeatures.begin(), yFeatures.begin() + n );
  mLabels.assign( labels.begin(), labels.begin() + std::min<size_t>( labels.size(), n ) );

  // Ranges derive only from finite samples. A leading NaN/Inf must not
  // poison minmax and collapse every valid point into bin zero.
  bool haveFinite = false;
  float xMin = 0.0f, xMax = 1.0f, yMin = 0.0f, yMax = 1.0f;
  for ( size_t i = 0; i < mX.size(); ++i )
  {
    if ( !std::isfinite( mX[i] ) || !std::isfinite( mY[i] ) )
      continue;
    if ( !haveFinite )
    {
      xMin = xMax = mX[i];
      yMin = yMax = mY[i];
      haveFinite = true;
    }
    else
    {
      xMin = std::min( xMin, mX[i] );
      xMax = std::max( xMax, mX[i] );
      yMin = std::min( yMin, mY[i] );
      yMax = std::max( yMax, mY[i] );
    }
  }
  if ( haveFinite )
  {
    mXMin = xMin;
    mXMax = xMax;
    mYMin = yMin;
    mYMax = yMax;
    if ( mXMax <= mXMin )
      mXMax = mXMin + 1.0f;
    if ( mYMax <= mYMin )
      mYMax = mYMin + 1.0f;
  }
  else
  {
    mXMin = 0.0f;
    mXMax = 1.0f;
    mYMin = 0.0f;
    mYMax = 1.0f;
  }
  ( void ) xLabel; // axis labels are drawn by the host's chrome, not the thumbnail
  ( void ) yLabel;
  mDirty = true;
  update();
}

void FeatureScatterWidget::rebuildImage() const
{
  if ( !mDirty && !mCache.isNull() )
    return;
  if ( mX.empty() )
  {
    mCache = QImage();
    mDirty = false;
    return;
  }
  std::vector<uint32_t> bins( static_cast<size_t>( mBinsX ) * mBinsY, 0 );
  const double sx = static_cast<double>( mBinsX ) / ( mXMax - mXMin );
  const double sy = static_cast<double>( mBinsY ) / ( mYMax - mYMin );
  uint32_t maxCount = 1;
  for ( size_t i = 0; i < mX.size(); ++i )
  {
    if ( !std::isfinite( mX[i] ) || !std::isfinite( mY[i] ) )
      continue; // NaN/inf never reach the float->int bin cast (UB guard)
    const int bx = std::clamp( static_cast<int>( ( mX[i] - mXMin ) * sx ), 0, mBinsX - 1 );
    const int by = std::clamp( static_cast<int>( ( mYMax - mY[i] ) * sy ), 0, mBinsY - 1 ); // y flipped (screen)
    const uint32_t c = ++bins[static_cast<size_t>( by ) * mBinsX + bx];
    maxCount = std::max( maxCount, c );
  }
  mCache = QImage( mBinsX, mBinsY, QImage::Format_RGB32 );
  const double logMax = std::log1p( static_cast<double>( maxCount ) );
  for ( int y = 0; y < mBinsY; ++y )
    for ( int x = 0; x < mBinsX; ++x )
    {
      const uint32_t c = bins[static_cast<size_t>( y ) * mBinsX + x];
      const double t = c == 0 ? 0.0 : std::log1p( static_cast<double>( c ) ) / logMax;
      mCache.setPixel( x, y, c == 0 ? QColor( 12, 12, 16 ).rgb() : densityColor( t ).rgb() );
    }
  mDirty = false;
}

QImage FeatureScatterWidget::renderDensityThumbnail() const
{
  rebuildImage();
  return mCache;
}

void FeatureScatterWidget::paintEvent( QPaintEvent *event )
{
  ( void ) event;
  rebuildImage();
  QPainter p( this );
  p.fillRect( rect(), QColor( 12, 12, 16 ) );
  if ( !mCache.isNull() )
    p.drawImage( rect(), mCache );
}

// ---------------------------------------------------------------------------
// F12 studio intelligence panels (pure-data painters)
// ---------------------------------------------------------------------------

namespace
{
  // Shared filter: keeps only positions where every input series holds a
  // finite value (length mismatch truncates to the shortest series).
  void filterFiniteRows( QVector<double> &a, QVector<double> &b, QVector<int> &c )
  {
    const int n = std::min( { a.size(), b.size(), c.size() } );
    QVector<double> fa, fb;
    QVector<int> fc;
    fa.reserve( n );
    fb.reserve( n );
    fc.reserve( n );
    for ( int i = 0; i < n; ++i )
    {
      if ( !std::isfinite( a[i] ) || !std::isfinite( b[i] ) )
        continue;
      fa.append( a[i] );
      fb.append( b[i] );
      fc.append( c[i] );
    }
    a = fa;
    b = fb;
    c = fc;
  }
} // namespace

RsProbabilityPanel::RsProbabilityPanel( QWidget *parent )
    : QWidget( parent )
{
  setMinimumSize( 140, 60 );
}

void RsProbabilityPanel::setProbabilityRow( const QVector<int> &classIds,
                                            const QVector<double> &probs,
                                            int predictedClass )
{
  const int n = std::min( classIds.size(), probs.size() );
  QVector<int> ids;
  QVector<double> p;
  ids.reserve( n );
  p.reserve( n );
  for ( int i = 0; i < n; ++i )
  {
    if ( !std::isfinite( probs[i] ) || probs[i] < 0.0 )
      continue;
    ids.append( classIds[i] );
    p.append( std::clamp( probs[i], 0.0, 1.0 ) );
  }
  mClassIds = ids;
  mProbs = p;
  mPredictedClass = predictedClass;
  update();
}

void RsProbabilityPanel::clear()
{
  mClassIds.clear();
  mProbs.clear();
  mPredictedClass = -1;
  update();
}

void RsProbabilityPanel::paintEvent( QPaintEvent *event )
{
  ( void ) event;
  QPainter painter( this );
  painter.fillRect( rect(), QColor( 12, 12, 16 ) );
  if ( mClassIds.isEmpty() )
    return;
  const int rowH = std::max( 12, height() / std::max( 1, static_cast<int>( mClassIds.size() ) ) );
  int y = 0;
  for ( int i = 0; i < mClassIds.size(); ++i )
  {
    const bool predicted = mClassIds[i] == mPredictedClass;
    const int barW = static_cast<int>( ( width() - 34 ) * std::clamp( mProbs[i], 0.0, 1.0 ) );
    painter.setPen( predicted ? QColor( 120, 220, 120 ) : QColor( 160, 160, 170 ) );
    painter.drawText( QRect( 0, y, 30, rowH ), Qt::AlignVCenter | Qt::AlignRight,
                      QString::number( mClassIds[i] ) );
    painter.fillRect( 34, y + 1, std::max( 0, width() - 36 ), rowH - 3,
                      QColor( 30, 30, 36 ) );
    painter.fillRect( 34, y + 1, barW, rowH - 3,
                      predicted ? QColor( 94, 201, 98 ) : QColor( 59, 82, 139 ) );
    painter.setPen( QColor( 200, 200, 205 ) );
    painter.drawText( QRect( 36, y, width() - 38, rowH ), Qt::AlignVCenter,
                      QString::number( mProbs[i], 'f', 3 ) );
    y += rowH;
  }
}

RsReliabilityWidget::RsReliabilityWidget( QWidget *parent )
    : QWidget( parent )
{
  setMinimumSize( 120, 120 );
}

void RsReliabilityWidget::setSeries( const QVector<double> &binConfidence,
                                     const QVector<double> &binAccuracy,
                                     const QVector<int> &binCounts,
                                     bool calibrated )
{
  QVector<double> conf = binConfidence;
  QVector<double> acc = binAccuracy;
  QVector<int> counts = binCounts;
  filterFiniteRows( conf, acc, counts );
  if ( calibrated )
    mCalibrated = Series { conf, acc, counts };
  else
    mRaw = Series { conf, acc, counts };
  update();
}

void RsReliabilityWidget::clear()
{
  mRaw = Series();
  mCalibrated = Series();
  update();
}

void RsReliabilityWidget::paintEvent( QPaintEvent *event )
{
  ( void ) event;
  QPainter painter( this );
  painter.fillRect( rect(), QColor( 12, 12, 16 ) );
  const int pad = 18;
  const int plotW = width() - 2 * pad;
  const int plotH = height() - 2 * pad;
  if ( plotW <= 0 || plotH <= 0 )
    return;
  painter.setPen( QColor( 60, 60, 70 ) );
  painter.drawRect( pad, pad, plotW, plotH );
  // Perfect-calibration diagonal.
  painter.drawLine( QPointF( pad, pad + plotH ), QPointF( pad + plotW, pad ) );
  const auto drawSeries = [&]( const Series &s, const QColor &color ) {
    int maxCount = 1;
    for ( int c : s.counts )
      maxCount = std::max( maxCount, c );
    for ( int i = 0; i < s.confidence.size(); ++i )
    {
      if ( s.counts[i] <= 0 )
        continue;
      const double cx = pad + std::clamp( s.confidence[i], 0.0, 1.0 ) * plotW;
      const double cy = pad + plotH - std::clamp( s.accuracy[i], 0.0, 1.0 ) * plotH;
      const double r = 2.0 + 6.0 * std::sqrt( static_cast<double>( s.counts[i] ) / maxCount );
      painter.setBrush( color );
      painter.setPen( Qt::NoPen );
      painter.drawEllipse( QPointF( cx, cy ), r, r );
    }
    painter.setBrush( Qt::NoBrush );
  };
  drawSeries( mRaw, QColor( 200, 200, 210, 160 ) );
  drawSeries( mCalibrated, QColor( 94, 201, 98, 200 ) );
  // Legend.
  painter.setPen( QColor( 200, 200, 210 ) );
  painter.drawText( QRect( pad, 0, plotW, pad - 2 ), Qt::AlignVCenter,
                    tr( "grey=raw  green=calibrated" ) );
}

RsConfusionPairsWidget::RsConfusionPairsWidget( QWidget *parent )
    : QWidget( parent )
{
  setMinimumSize( 140, 70 );
}

void RsConfusionPairsWidget::setPairs( const QVector<int> &trueIds,
                                       const QVector<int> &predictedIds,
                                       const QVector<int> &counts )
{
  const int n = std::min( { trueIds.size(), predictedIds.size(), counts.size() } );
  QVector<int> t, p, c;
  t.reserve( n );
  p.reserve( n );
  c.reserve( n );
  for ( int i = 0; i < n; ++i )
  {
    if ( counts[i] < 0 )
      continue;
    t.append( trueIds[i] );
    p.append( predictedIds[i] );
    c.append( counts[i] );
  }
  mTrueIds = t;
  mPredictedIds = p;
  mCounts = c;
  update();
}

void RsConfusionPairsWidget::clear()
{
  mTrueIds.clear();
  mPredictedIds.clear();
  mCounts.clear();
  update();
}

void RsConfusionPairsWidget::paintEvent( QPaintEvent *event )
{
  ( void ) event;
  QPainter painter( this );
  painter.fillRect( rect(), QColor( 12, 12, 16 ) );
  if ( mCounts.isEmpty() )
    return;
  int maxCount = 1;
  for ( int c : mCounts )
    maxCount = std::max( maxCount, c );
  const int rowH = std::max( 12, height() / std::max( 1, static_cast<int>( mCounts.size() ) ) );
  int y = 0;
  for ( int i = 0; i < mCounts.size(); ++i )
  {
    const int barW = static_cast<int>( ( width() - 74 ) *
                                       ( static_cast<double>( mCounts[i] ) / maxCount ) );
    painter.setPen( QColor( 220, 140, 140 ) );
    painter.drawText( QRect( 0, y, 64, rowH ), Qt::AlignVCenter,
                      QStringLiteral( "%1→%2" ).arg( mTrueIds[i] ).arg( mPredictedIds[i] ) );
    painter.fillRect( 68, y + 1, std::max( 0, width() - 70 ), rowH - 3, QColor( 30, 30, 36 ) );
    painter.fillRect( 68, y + 1, std::max( 0, barW ), rowH - 3, QColor( 190, 90, 90 ) );
    painter.setPen( QColor( 200, 200, 205 ) );
    painter.drawText( QRect( 70, y, width() - 72, rowH ), Qt::AlignVCenter,
                      QString::number( mCounts[i] ) );
    y += rowH;
  }
}

RsFeatureImportanceWidget::RsFeatureImportanceWidget( QWidget *parent )
    : QWidget( parent )
{
  setMinimumSize( 140, 70 );
}

void RsFeatureImportanceWidget::setImportances( const QVector<QString> &featureNames,
                                                const QVector<double> &importances )
{
  const int n = std::min( featureNames.size(), importances.size() );
  QVector<QString> names;
  QVector<double> values;
  names.reserve( n );
  values.reserve( n );
  for ( int i = 0; i < n; ++i )
  {
    if ( !std::isfinite( importances[i] ) || importances[i] < 0.0 )
      continue;
    names.append( featureNames[i] );
    values.append( importances[i] );
  }
  mNames = names;
  mImportances = values;
  update();
}

void RsFeatureImportanceWidget::clear()
{
  mNames.clear();
  mImportances.clear();
  update();
}

void RsFeatureImportanceWidget::paintEvent( QPaintEvent *event )
{
  ( void ) event;
  QPainter painter( this );
  painter.fillRect( rect(), QColor( 12, 12, 16 ) );
  if ( mImportances.isEmpty() )
    return;
  double maxV = 0.0;
  for ( double v : mImportances )
    maxV = std::max( maxV, v );
  if ( maxV <= 0.0 )
    maxV = 1.0;
  const int rowH = std::max( 12, height() / std::max( 1, static_cast<int>( mImportances.size() ) ) );
  int y = 0;
  for ( int i = 0; i < mImportances.size(); ++i )
  {
    const int barW = static_cast<int>( ( width() - 74 ) * ( mImportances[i] / maxV ) );
    painter.setPen( QColor( 180, 180, 190 ) );
    painter.drawText( QRect( 0, y, 66, rowH ), Qt::AlignVCenter | Qt::AlignRight,
                      mNames[i] );
    painter.fillRect( 70, y + 1, std::max( 0, width() - 72 ), rowH - 3, QColor( 30, 30, 36 ) );
    painter.fillRect( 70, y + 1, std::max( 0, barW ), rowH - 3, QColor( 59, 82, 139 ) );
    painter.setPen( QColor( 200, 200, 205 ) );
    painter.drawText( QRect( 72, y, width() - 74, rowH ), Qt::AlignVCenter,
                      QString::number( mImportances[i], 'f', 3 ) );
    y += rowH;
  }
}

// ---------------------------------------------------------------------------
// ClassificationStudioWidget
// ---------------------------------------------------------------------------

ClassificationStudioWidget::ClassificationStudioWidget( QWidget *parent )
    : QWidget( parent )
    , mWand( new RsRoiMagicWandTool( this ) )
{
  auto *layout = new QVBoxLayout( this );
  mAlgoCombo = new QComboBox( this );
  mAlgoCombo->addItem( QStringLiteral( "Random Forest" ), static_cast<int>( 0 ) );
  mAlgoCombo->addItem( QStringLiteral( "SVM" ), static_cast<int>( 1 ) );
  mAlgoCombo->addItem( QStringLiteral( "KMeans" ), static_cast<int>( 2 ) );
  mAlgoCombo->addItem( QStringLiteral( "ISODATA" ), static_cast<int>( 3 ) );
  mAlgoCombo->addItem( QStringLiteral( "Normal Bayes" ), static_cast<int>( 4 ) );
  layout->addWidget( mAlgoCombo );

  mClassTable = new QTableWidget( 0, 3, this );
  mClassTable->setHorizontalHeaderLabels( { tr( "ID" ), tr( "Class" ), tr( "Color" ) } );
  mClassTable->horizontalHeader()->setStretchLastSection( true );
  layout->addWidget( mClassTable );

  mSwipeSlider = new QSlider( Qt::Horizontal, this );
  mSwipeSlider->setRange( 0, 100 );
  layout->addWidget( mSwipeSlider );

  // F12 intelligence panels: probability / confidence / reliability /
  // confusion pairs / feature importance (pure-data painters above).
  mConfidenceLabel = new QLabel( this );
  mConfidenceLabel->setTextFormat( Qt::RichText );
  layout->addWidget( mConfidenceLabel );
  mProbabilityPanel = new RsProbabilityPanel( this );
  layout->addWidget( mProbabilityPanel );
  mReliabilityWidget = new RsReliabilityWidget( this );
  layout->addWidget( mReliabilityWidget );
  mConfusionPairsWidget = new RsConfusionPairsWidget( this );
  layout->addWidget( mConfusionPairsWidget );
  mFeatureImportanceWidget = new RsFeatureImportanceWidget( this );
  layout->addWidget( mFeatureImportanceWidget );

  connect( mSwipeSlider, &QSlider::valueChanged, this, [this]( int value )
           { emit swipeOffsetChanged( value / 100.0f ); } );
  connect( mAlgoCombo, &QComboBox::currentIndexChanged, this, [this]( int index )
           {
             if ( index >= 0 )
               emit classificationRequested( mAlgoCombo->itemData( index ).toInt() );
           } );
  connect( mClassTable, &QTableWidget::currentCellChanged, this,
           [this]( int currentRow, int, int, int ) {
             if ( currentRow >= 0 )
               if ( const QTableWidgetItem *idItem = mClassTable->item( currentRow, 0 ) )
                 mCurrentClassId = idItem->text().toInt();
           } );
}

void ClassificationStudioWidget::setConfidenceSummary( double meanConfidence )
{
  if ( !mConfidenceLabel )
    return;
  if ( !std::isfinite( meanConfidence ) )
    return;
  mConfidenceLabel->setText(
    tr( "Mean best-class confidence: <b>%1%</b>" )
      .arg( QString::number( std::clamp( meanConfidence, 0.0, 1.0 ) * 100.0, 'f', 1 ) ) );
}

void ClassificationStudioWidget::bindInputLayer( QgsRasterLayer *layer )
{
  mLayer = layer;
}

void ClassificationStudioWidget::setMissionInputRef( const sicnu::app::WorkbenchObjectRef &ref )
{
  mMissionInput = ref;
}

void ClassificationStudioWidget::setMissionResultRef( const sicnu::app::WorkbenchObjectRef &ref )
{
  mMissionResult = ref;
}

void ClassificationStudioWidget::acceptProductPath( const QString &path, int algoType )
{
  if ( path.isEmpty() )
    return;
  const int algo = algoType >= 0 ? algoType
                                 : ( mAlgoCombo ? mAlgoCombo->itemData( mAlgoCombo->currentIndex() ).toInt()
                                                : -1 );
  emit classificationProductReady( path, algo );
}

void ClassificationStudioWidget::setClassPalette( const std::vector<int> &classIds,
                                                  const std::vector<QString> &names,
                                                  const std::vector<uint32_t> &argbColors )
{
  const size_t n = std::min( { classIds.size(), names.size(), argbColors.size() } );
  mClassTable->setRowCount( static_cast<int>( n ) );
  for ( size_t i = 0; i < n; ++i )
  {
    const auto row = static_cast<int>( i );
    mClassTable->setItem( row, 0, new QTableWidgetItem( QString::number( classIds[i] ) ) );
    mClassTable->setItem( row, 1, new QTableWidgetItem( names[i] ) );
    QTableWidgetItem *colorItem = new QTableWidgetItem();
    colorItem->setBackground( QColor( QColor::fromRgba( argbColors[i] ) ) );
    mClassTable->setItem( row, 2, colorItem );
    if ( row == 0 )
      mCurrentClassId = classIds[i];
  }
  mClassTable->selectRow( 0 );
  if ( mClassTable->currentRow() >= 0 && mClassTable->item( mClassTable->currentRow(), 0 ) )
    mCurrentClassId = mClassTable->item( mClassTable->currentRow(), 0 )->text().toInt();
}

void ClassificationStudioWidget::runMagicWandAt( const QPoint &seedPixel, double spectralTolerance )
{
  if ( mLayer.isNull() || !mClassTable || mClassTable->currentRow() < 0 )
    return;
  const QTableWidgetItem *idItem = mClassTable->item( mClassTable->currentRow(), 0 );
  if ( !idItem )
    return;
  mCurrentClassId = idItem->text().toInt();
  const QPolygonF polygon = mWand->extractRegion( seedPixel, mLayer, spectralTolerance );
  if ( polygon.isEmpty() )
    return;
  emit roiExtracted( mCurrentClassId, polygon );
  if ( receivers( SIGNAL( roiPathExtracted( int, QPainterPath ) ) ) > 0 )
  {
    const QPainterPath exact = mWand->extractRegionPath( seedPixel, mLayer, spectralTolerance );
    if ( !exact.isEmpty() )
      emit roiPathExtracted( mCurrentClassId, exact );
  }
}

void ClassificationStudioWidget::acceptMagicWandRegion( const std::vector<uint8_t> &mask,
                                                        int width, int height )
{
  if ( mask.empty() || width <= 0 || height <= 0
       || mask.size() != static_cast<size_t>( width ) * height )
    return;
  if ( !mClassTable || mClassTable->currentRow() < 0 )
    return;
  const QTableWidgetItem *idItem = mClassTable->item( mClassTable->currentRow(), 0 );
  if ( !idItem )
    return;
  mCurrentClassId = idItem->text().toInt();
  const std::vector<QPolygonF> loops = maskOutlines( mask, width, height );
  if ( loops.empty() )
    return;
  emit roiExtracted( mCurrentClassId, loops.front() );
  if ( receivers( SIGNAL( roiPathExtracted( int, QPainterPath ) ) ) > 0 )
  {
    const QPainterPath exact = wandRegionPath( loops );
    if ( !exact.isEmpty() )
      emit roiPathExtracted( mCurrentClassId, exact );
  }
}

} // namespace rs::app
