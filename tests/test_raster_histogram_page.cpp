// tests/test_raster_histogram_page.cpp
// VD-07-F03: QPainter raster histogram page — numeric, lifecycle and theme
// seams, exercised through RsRasterHistogramWidget's public interface and the
// raster properties dialog page contract.
#include <catch2/catch_session.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QEventLoop>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTimer>

#include "gui/raster/qgsrasterlayerproperties.h"
#include "gui/raster/rsrasterhistogramwidget.h"

#include <gdal.h>

#include <qgsapplication.h>
#include <qgsmapcanvas.h>
#include <qgsrasterlayer.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <set>
#include <vector>

namespace {

int fakeArgc = 1;
char fakeArg0[] = "test_raster_histogram_page";
char *fakeArgv[] = { fakeArg0, nullptr };

class TestableRasterLayerProperties : public QgsRasterLayerProperties
{
  public:
    TestableRasterLayerProperties( QgsMapLayer *lyr, QgsMapCanvas *canvas, QWidget *parent = nullptr )
      : QgsRasterLayerProperties( lyr, canvas, parent ) {}

    QStackedWidget *stack() const { return mOptStackedWidget; }
};

//! Value generator: returns the cell value for (x, y); values >= nodataMark
//! sentinel are written through the nodata callback instead.
struct RasterPattern
{
    std::function<double( int x, int y )> value;
    std::function<bool( int x, int y )> nodata = []( int, int ) { return false; };
};

//! Independent oracle: single row-major double pass over the same pattern.
struct ExpectedStats
{
    double minimum = std::numeric_limits<double>::max();
    double maximum = std::numeric_limits<double>::lowest();
    double mean = 0.0;
    double stdDev = 0.0;
    qlonglong count = 0;

    void add( double v )
    {
      minimum = std::min( minimum, v );
      maximum = std::max( maximum, v );
      mean += v;
      count++;
    }
    void finish()
    {
      if ( count <= 0 )
        return;
      const double m = mean / count;
      mean = m;
      double sumSq = 0.0;
      for ( const double s : squaredDiffs )
        sumSq += ( s - m ) * ( s - m );
      stdDev = std::sqrt( sumSq / count );
    }
    std::vector<double> squaredDiffs;
};

ExpectedStats oracle( int width, int height, const RasterPattern &pattern )
{
  ExpectedStats stats;
  for ( int y = 0; y < height; ++y )
  {
    for ( int x = 0; x < width; ++x )
    {
      if ( pattern.nodata( x, y ) )
        continue;
      const double v = pattern.value( x, y );
      stats.add( v );
      stats.squaredDiffs.push_back( v );
    }
  }
  stats.finish();
  return stats;
}

std::unique_ptr<QgsRasterLayer> writeAndLoadByteRaster( const QTemporaryDir &dir, int width, int height,
    int bandCount, const std::vector<RasterPattern> &patterns, int nodataValue )
{
  const QString path = dir.filePath( QStringLiteral( "byte.tif" ) );
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver );
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), width, height, bandCount, GDT_Byte, nullptr );
  REQUIRE( ds );
  double transform[] = { 0, 1, 0, static_cast<double>( height ), 0, -1 };
  REQUIRE( GDALSetGeoTransform( ds, transform ) == CE_None );
  for ( int band = 1; band <= bandCount; ++band )
  {
    GDALRasterBandH hBand = GDALGetRasterBand( ds, band );
    REQUIRE( GDALSetRasterNoDataValue( hBand, nodataValue ) == CE_None );
    std::vector<unsigned char> row( static_cast<size_t>( width ) );
    for ( int y = 0; y < height; ++y )
    {
      for ( int x = 0; x < width; ++x )
      {
        row[static_cast<size_t>( x )] = patterns[static_cast<size_t>( band - 1 )].nodata( x, y )
                                        ? static_cast<unsigned char>( nodataValue )
                                        : static_cast<unsigned char>( patterns[static_cast<size_t>( band - 1 )].value( x, y ) );
      }
      REQUIRE( GDALRasterIO( hBand, GF_Write, 0, y, width, 1, row.data(), width, 1, GDT_Byte, 0, 0 ) == CE_None );
    }
  }
  GDALClose( ds );
  auto layer = std::make_unique<QgsRasterLayer>( path, QStringLiteral( "byte" ), QStringLiteral( "gdal" ) );
  REQUIRE( layer->isValid() );
  return layer;
}

std::unique_ptr<QgsRasterLayer> writeAndLoadFloatRaster( const QTemporaryDir &dir, int width, int height,
    const RasterPattern &pattern, double nodataValue )
{
  const QString path = dir.filePath( QStringLiteral( "float.tif" ) );
  GDALAllRegister();
  GDALDriverH driver = GDALGetDriverByName( "GTiff" );
  REQUIRE( driver );
  GDALDatasetH ds = GDALCreate( driver, path.toUtf8().constData(), width, height, 1, GDT_Float32, nullptr );
  REQUIRE( ds );
  double transform[] = { 0, 1, 0, static_cast<double>( height ), 0, -1 };
  REQUIRE( GDALSetGeoTransform( ds, transform ) == CE_None );
  GDALRasterBandH hBand = GDALGetRasterBand( ds, 1 );
  REQUIRE( GDALSetRasterNoDataValue( hBand, nodataValue ) == CE_None );
  std::vector<float> row( static_cast<size_t>( width ) );
  for ( int y = 0; y < height; ++y )
  {
    for ( int x = 0; x < width; ++x )
    {
      row[static_cast<size_t>( x )] = static_cast<float>( pattern.nodata( x, y ) ? nodataValue : pattern.value( x, y ) );
    }
    REQUIRE( GDALRasterIO( hBand, GF_Write, 0, y, width, 1, row.data(), width, 1, GDT_Float32, 0, 0 ) == CE_None );
  }
  GDALClose( ds );
  auto layer = std::make_unique<QgsRasterLayer>( path, QStringLiteral( "float" ), QStringLiteral( "gdal" ) );
  REQUIRE( layer->isValid() );
  return layer;
}

bool waitForStatistics( RsRasterHistogramWidget *widget, int timeoutMs = 10000 )
{
  if ( widget->summary().valid )
    return true;
  QEventLoop loop;
  QObject::connect( widget, &RsRasterHistogramWidget::statisticsUpdated, &loop, &QEventLoop::quit );
  QTimer timeout;
  timeout.setSingleShot( true );
  QObject::connect( &timeout, &QTimer::timeout, &loop, &QEventLoop::quit );
  timeout.start( timeoutMs );
  loop.exec();
  return widget->summary().valid;
}

qlonglong sumOfBins( const RsRasterHistogramSummary &summary )
{
  qlonglong total = 0;
  for ( const int count : summary.bins )
    total += count;
  return total;
}

} // namespace

int main( int argc, char *argv[] )
{
  QCoreApplication::setOrganizationName( "QGIS" );
  QCoreApplication::setApplicationName( "QGIS" );
  QgsApplication application( fakeArgc, fakeArgv, true );
  QgsApplication::initQgis();
  const int result = Catch::Session().run( argc, argv );
  return result;
}

TEST_CASE( "bin counts sum to the valid pixel count", "[gui][raster][histogram]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  // Two bands: band 1 carries NoData cells (value 200 sentinel over a checker
  // mask), band 2 is fully valid. Band 2's value range avoids the nodata
  // value so every band-2 cell is non-null.
  const int width = 512;
  const int height = 512;
  const int nodata = 200;
  RasterPattern band1;
  band1.value = []( int x, int y ) { return ( x + y ) % 100; };
  band1.nodata = []( int x, int y ) { return ( ( x / 32 + y / 32 ) % 2 ) == 0; };
  RasterPattern band2;
  band2.value = []( int x, int y ) { return ( x * 7 + y * 3 ) % 199; };

  auto layer = writeAndLoadByteRaster( dir, width, height, 2, { band1, band2 }, nodata );
  RsRasterHistogramWidget widget( layer.get() );
  const int band = GENERATE( 1, 2 );
  widget.setBand( band );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );

  const RsRasterHistogramSummary summary = widget.summary();
  REQUIRE( summary.valid );
  REQUIRE( summary.bandNumber == band );
  REQUIRE( summary.binCount == 64 );
  REQUIRE( summary.bins.count() == 64 );
  const qlonglong expectedValid = static_cast<qlonglong>( oracle( width, height, band == 1 ? band1 : band2 ).count );
  REQUIRE( sumOfBins( summary ) == expectedValid );
  REQUIRE( summary.validCellCount == expectedValid );
}

TEST_CASE( "NoData cells are excluded from histogram and statistics", "[gui][raster][histogram]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  // GDAL band NoData is a VALUE mask: every cell equal to the nodata value is
  // null. The nodata value 200 therefore sits OUTSIDE the value range
  // (x + y) % 100 and only the masked region (x < 64) is nulled.
  const int width = 512;
  const int height = 512;
  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return ( x + y ) % 100; };
  pattern.nodata = []( int x, int y ) { return x < 64; };

  auto layer = writeAndLoadByteRaster( dir, width, height, 1, { pattern }, 200 );
  RsRasterHistogramWidget widget( layer.get() );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );

  const RsRasterHistogramSummary summary = widget.summary();
  REQUIRE( summary.valid );
  const ExpectedStats expected = oracle( width, height, pattern );
  REQUIRE( sumOfBins( summary ) == expected.count );
  REQUIRE( summary.validCellCount == expected.count );
  REQUIRE( qgsDoubleNear( summary.minimumValue, expected.minimum, 1e-9 ) );
  REQUIRE( qgsDoubleNear( summary.maximumValue, expected.maximum, 1e-9 ) );
  REQUIRE( qgsDoubleNear( summary.mean, expected.mean, 1e-4 ) );
  REQUIRE( qgsDoubleNear( summary.stdDev, expected.stdDev, 1e-4 ) );
}

TEST_CASE( "band statistics match the provider and an independent oracle", "[gui][raster][histogram]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const int width = 256;
  const int height = 256;
  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return ( x * 13 + y * 29 ) % 251; };

  auto layer = writeAndLoadByteRaster( dir, width, height, 1, { pattern }, 255 );
  QgsRasterDataProvider *provider = layer->dataProvider();
  REQUIRE( provider );

  RsRasterHistogramWidget widget( layer.get() );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );

  const RsRasterHistogramSummary summary = widget.summary();
  REQUIRE( summary.valid );

  // NOTE on tolerances: these fixtures take the GDAL provider's statistics
  // fast path (source nodata, full extent, sampleSize=0), which is exact —
  // bApproxOK=false, population stdDev — so the independent row-major oracle
  // agrees well within the 1e-4 tolerance. The generic QgsRasterInterface
  // fallback computes a SAMPLE stdDev (n-1) instead; a routing change that
  // pushed these fixtures onto the fallback would need the tolerance
  // revisited (review R4).
  const QgsRasterBandStats stats = provider->bandStatistics( 1,
      Qgis::RasterBandStatistic::Min | Qgis::RasterBandStatistic::Max
      | Qgis::RasterBandStatistic::Mean | Qgis::RasterBandStatistic::StdDev,
      layer->extent(), 0 );
  REQUIRE( summary.minimumValue == stats.minimumValue );
  REQUIRE( summary.maximumValue == stats.maximumValue );
  REQUIRE( summary.mean == stats.mean );
  REQUIRE( summary.stdDev == stats.stdDev );
  // The GDAL provider's bandStatistics cannot deliver elementCount ("not
  // available via gdal" — hardcoded 0 on its fast path), so the valid pixel
  // count comes from the provider histogram's nonNullCount; compare against
  // the independent oracle instead of stats.elementCount.
  const ExpectedStats expected = oracle( width, height, pattern );
  REQUIRE( summary.validCellCount == expected.count );

  REQUIRE( qgsDoubleNear( summary.minimumValue, expected.minimum, 1e-9 ) );
  REQUIRE( qgsDoubleNear( summary.maximumValue, expected.maximum, 1e-9 ) );
  REQUIRE( qgsDoubleNear( summary.mean, expected.mean, 1e-4 ) );
  REQUIRE( qgsDoubleNear( summary.stdDev, expected.stdDev, 1e-4 ) );
}

TEST_CASE( "bin count switch takes effect", "[gui][raster][histogram]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return ( x + y ) % 100; };
  auto layer = writeAndLoadByteRaster( dir, 128, 128, 1, { pattern }, 200 );
  RsRasterHistogramWidget widget( layer.get() );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );
  REQUIRE( widget.summary().bins.count() == 64 );

  const int bins = GENERATE( 16, 32, 128, 256 );
  widget.setBinCount( bins );
  REQUIRE( widget.binCount() == bins );
  REQUIRE( waitForStatistics( &widget ) );
  REQUIRE( widget.summary().valid );
  REQUIRE( widget.summary().bins.count() == bins );
  REQUIRE( sumOfBins( widget.summary() ) == static_cast<qlonglong>( 128 * 128 ) );
}

TEST_CASE( "float band bins span min to max", "[gui][raster][histogram]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const int width = 256;
  const int height = 256;
  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return 100.0 + ( x % 32 ) * 0.25; };
  pattern.nodata = []( int x, int y ) { return x < 16; };

  auto layer = writeAndLoadFloatRaster( dir, width, height, pattern, -9999.0 );
  RsRasterHistogramWidget widget( layer.get() );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );

  const RsRasterHistogramSummary summary = widget.summary();
  REQUIRE( summary.valid );
  const ExpectedStats expected = oracle( width, height, pattern );
  REQUIRE( sumOfBins( summary ) == expected.count );
  REQUIRE( qgsDoubleNear( summary.minimumValue, 100.0, 1e-6 ) );
  REQUIRE( qgsDoubleNear( summary.maximumValue, 107.75, 1e-6 ) );
  // bins cover the whole value span: the minimum lands in the first bin's
  // range and the maximum inside the last one
  REQUIRE( summary.bins.front() > 0 );
  REQUIRE( summary.bins.back() > 0 );
}

TEST_CASE( "integer band with two distinct values lands in first and last bin", "[gui][raster][histogram]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const int width = 512;
  const int height = 512;
  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return ( ( x + y ) % 2 ) ? 15.0 : 0.0; };

  auto layer = writeAndLoadByteRaster( dir, width, height, 1, { pattern }, 255 );
  RsRasterHistogramWidget widget( layer.get() );
  widget.setBinCount( 64 );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );

  const RsRasterHistogramSummary summary = widget.summary();
  REQUIRE( summary.valid );
  const qlonglong half = static_cast<qlonglong>( width ) * height / 2;
  REQUIRE( sumOfBins( summary ) == 2 * half );
  REQUIRE( summary.bins.front() == half );
  REQUIRE( summary.bins.back() == half );
  qlonglong middle = 0;
  for ( int i = 1; i < summary.bins.count() - 1; ++i )
    middle += summary.bins.at( i );
  REQUIRE( middle == 0 );
}

TEST_CASE( "constant band keeps a valid histogram", "[gui][raster][histogram]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  const int width = 128;
  const int height = 128;
  RasterPattern pattern;
  pattern.value = []( int, int ) { return 7.0; };
  pattern.nodata = []( int x, int y ) { return x < 4 && y < 4; };

  auto layer = writeAndLoadByteRaster( dir, width, height, 1, { pattern }, 0 );
  RsRasterHistogramWidget widget( layer.get() );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );

  const RsRasterHistogramSummary summary = widget.summary();
  REQUIRE( summary.valid );
  REQUIRE( qgsDoubleNear( summary.minimumValue, 7.0, 1e-9 ) );
  REQUIRE( qgsDoubleNear( summary.maximumValue, 7.0, 1e-9 ) );
  REQUIRE( summary.validCellCount == static_cast<qlonglong>( width ) * height - 16 );
  REQUIRE( sumOfBins( summary ) == summary.validCellCount );
}

TEST_CASE( "properties dialog shows an enabled histogram page", "[gui][raster][histogram][properties]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return ( x + y ) % 100; };
  auto layer = writeAndLoadByteRaster( dir, 128, 128, 1, { pattern }, 200 );

  auto canvas = std::make_unique<QgsMapCanvas>();
  TestableRasterLayerProperties props( layer.get(), canvas.get() );

  QWidget *page = props.findChild<QWidget *>( QStringLiteral( "mOptsPage_Histogram" ) );
  REQUIRE( page );
  REQUIRE( page->isEnabled() );

  RsRasterHistogramWidget *histogramWidget = page->findChild<RsRasterHistogramWidget *>();
  REQUIRE( histogramWidget );
  QStackedWidget *histogramStack = props.findChild<QStackedWidget *>( QStringLiteral( "mHistogramStackedWidget" ) );
  REQUIRE( histogramStack );
  REQUIRE( histogramStack->count() >= 1 );
  REQUIRE( histogramStack->widget( 0 ) == histogramWidget );

  // page switch drives setActive(): the page becomes visible and the compute
  // starts and completes without touching the GUI thread. (Pages other than
  // the current one always report isHidden() == true — that is the stacked
  // widget's own bookkeeping, not a disabled page.)
  QStackedWidget *stack = props.stack();
  REQUIRE( stack );
  const int pageIndex = stack->indexOf( page );
  REQUIRE( pageIndex >= 0 );
  // drive the real stacked widget so currentChanged fires and the dialog's
  // setActive() wiring runs
  stack->setCurrentIndex( pageIndex );
  // the dialog itself is never show()n, so judge visibility relative to it
  REQUIRE( page->isVisibleTo( &props ) );
  REQUIRE( waitForStatistics( histogramWidget ) );
  REQUIRE( histogramWidget->summary().valid );

  // leaving and re-entering the page stays safe
  stack->setCurrentIndex( 0 );
  stack->setCurrentIndex( pageIndex );
  REQUIRE( histogramWidget->summary().valid );
}

TEST_CASE( "layer deletion during computation is safe", "[gui][raster][histogram][lifecycle]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return std::fmod( x * 0.37 + y * 0.11, 91.0 ); };
  auto layer = writeAndLoadFloatRaster( dir, 2048, 2048, pattern, -9999.0 );

  RsRasterHistogramWidget widget( layer.get() );
  bool updated = false;
  QObject::connect( &widget, &RsRasterHistogramWidget::statisticsUpdated, [&updated] { updated = true; } );

  widget.refresh();
  {
    QEventLoop spin;
    QTimer::singleShot( 20, &spin, &QEventLoop::quit );
    spin.exec();
  }
  const bool wasReadyBeforeDeletion = updated;

  layer.reset(); // willBeDeleted() joins the worker before the provider dies
  {
    QEventLoop spin;
    QTimer::singleShot( 300, &spin, &QEventLoop::quit );
    spin.exec();
  }

  REQUIRE( wasReadyBeforeDeletion == updated ); // no writeback after removal
  widget.cancelCompute(); // must be a no-op now
}

TEST_CASE( "widget destruction during computation is safe", "[gui][raster][histogram][lifecycle]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return std::fmod( y * 0.23 + x * 0.07, 61.0 ); };
  auto layer = writeAndLoadFloatRaster( dir, 2048, 2048, pattern, -9999.0 );

  {
    RsRasterHistogramWidget widget( layer.get() );
    widget.refresh();
    QEventLoop spin;
    QTimer::singleShot( 20, &spin, &QEventLoop::quit );
    spin.exec();
    // widget destroyed mid-computation: the destructor cancels and joins the
    // worker before the provider pointer can dangle
  }

  {
    QEventLoop spin;
    QTimer::singleShot( 200, &spin, &QEventLoop::quit );
    spin.exec();
  }
  REQUIRE( layer->isValid() );
  layer.reset();
}

TEST_CASE( "zero millisecond timers keep firing during computation", "[gui][raster][histogram][lifecycle]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return std::fmod( x * 0.19 + y * 0.29, 83.0 ); };
  auto layer = writeAndLoadFloatRaster( dir, 2048, 2048, pattern, -9999.0 );

  RsRasterHistogramWidget widget( layer.get() );
  widget.refresh();

  qint64 ticks = 0;
  QTimer tickTimer;
  QObject::connect( &tickTimer, &QTimer::timeout, [&ticks] { ticks++; } );
  tickTimer.start( 0 );

  QEventLoop loop;
  QObject::connect( &widget, &RsRasterHistogramWidget::statisticsUpdated, &loop, &QEventLoop::quit );
  QTimer timeout;
  timeout.setSingleShot( true );
  QObject::connect( &timeout, &QTimer::timeout, &loop, &QEventLoop::quit );
  timeout.start( 5000 );
  loop.exec();

  REQUIRE( widget.summary().valid );
  REQUIRE( ticks > 5 );
}

TEST_CASE( "chart paints under light and dark palettes", "[gui][raster][histogram][theme]" )
{
  QTemporaryDir dir;
  REQUIRE( dir.isValid() );

  RasterPattern pattern;
  pattern.value = []( int x, int y ) { return ( x + y ) % 100; };
  auto layer = writeAndLoadByteRaster( dir, 128, 128, 1, { pattern }, 200 );

  RsRasterHistogramWidget widget( layer.get() );
  widget.resize( 600, 400 );
  widget.refresh();
  REQUIRE( waitForStatistics( &widget ) );

  QPixmap light = widget.grab();
  REQUIRE( !light.isNull() );

  QPalette dark = widget.palette();
  dark.setColor( QPalette::Window, QColor( 37, 37, 37 ) );
  dark.setColor( QPalette::WindowText, QColor( 240, 240, 240 ) );
  dark.setColor( QPalette::Mid, QColor( 90, 90, 90 ) );
  dark.setColor( QPalette::Highlight, QColor( 70, 130, 200 ) );
  widget.setPalette( dark );
  QPixmap darkPixmap = widget.grab();
  REQUIRE( !darkPixmap.isNull() );

  // the ready chart actually drew bars: more than one distinct color in the
  // plot region
  const QImage image = darkPixmap.toImage();
  std::set<QRgb> colors;
  for ( int y = image.height() / 4; y < image.height() / 2; ++y )
  {
    for ( int x = image.width() / 4; x < image.width() / 2; ++x )
    {
      colors.insert( image.pixel( x, y ) );
    }
  }
  REQUIRE( colors.size() > 1 );
}
