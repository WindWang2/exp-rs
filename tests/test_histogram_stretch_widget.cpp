// Histogram Stretch Widget tests — verify UI controls and layer interaction
#include <memory>
#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <QApplication>
#include <QSignalSpy>
#include <QComboBox>
#include <QFile>
#include <QList>
#include <QDoubleSpinBox>
#include <QTemporaryDir>
#include <QMap>
#include <QDockWidget>
#include <QLabel>
#include <QMainWindow>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTranslator>
#include <QElapsedTimer>
#include <QThread>

#include <vector>
#include <cmath>
#include <gdal.h>
#include <cpl_conv.h>

#include <qgsrasterlayer.h>
#include <qgsrasterdataprovider.h>
#include <qgsmultibandcolorrenderer.h>
#include <qgscontrastenhancement.h>
#include <qgsrasterblock.h>
#include <qgsmapsettings.h>
#include <qgsmaprenderersequentialjob.h>

#include "app/widgets/histogram_stretch_widget.h"
#include "app/widgets/histogram_widget.h"

namespace {

// Synthesise a small GeoTIFF (or ENVI pair for CCD1.dat) per distinct sample
// `name` and cache it for the process lifetime, so the test does not depend on
// committed sample rasters under data/samples/. Returns a real on-disk path so
// QgsRasterLayer can open it; multi-band variants are produced for the Landsat
// sample and the 3-band CCD1 product.
QString syntheticSample( const QString &name )
{
    static QTemporaryDir dir;
    static QMap<QString, QString> cache;
    auto it = cache.constFind( name );
    if ( it != cache.constEnd() )
        return it.value();

    GDALAllRegister();
    // CCD1 is an ENVI product (.dat + .hdr pair); the GDAL ENVI driver writes
    // the .hdr automatically when the dataset is created with a .dat name.
    const bool ccd1 = name == QLatin1String( "CCD1.dat" );
    const QString path = dir.path() + QLatin1Char('/') +
                         ( ccd1 ? QStringLiteral( "CCD1.tif" )
                                : QString::number( cache.size() ) + QStringLiteral( ".tif" ) );
    GDALDriverH driver = GDALGetDriverByName( "GTiff" );
    REQUIRE(driver != nullptr);
    // landsat_sample.tif is multiband in production; mimic 7 bands so band-based
    // tests exercise multiband paths. CCD1 is a 3-band change-detection product.
    // Others default to single band.
    const int nBands = ccd1 ? 3 : ( name.contains(QLatin1String("landsat")) ? 7 : 1 );
    constexpr int W = 16, H = 16;
    GDALDatasetH ds = GDALCreate(driver, path.toUtf8().constData(), W, H, nBands, GDT_Float32, nullptr);
    REQUIRE(ds != nullptr);
    double gt[6] = {0.0, 1.0, 0.0, static_cast<double>(H), 0.0, -1.0};
    GDALSetGeoTransform(ds, gt);
    GDALSetProjection(
        ds, "GEOGCS[\"WGS 84\",DATUM[\"WGS_1984\",SPHEROID[\"WGS 84\",6378137,298.257223563]],"
            "PRIMEM[\"Greenwich\",0],UNIT[\"degree\",0.0174532925199433]]");
    for (int b = 1; b <= nBands; ++b) {
        GDALRasterBandH band = GDALGetRasterBand(ds, b);
        std::vector<float> line(W);
        for (int row = 0; row < H; ++row) {
            for (int col = 0; col < W; ++col)
            {
                if ( ccd1 )
                {
                    // Right-skewed low-DN distribution (deterministic
                    // exponential, mean 27) so the CCD1 stretch checks hold:
                    // 2% cumulative-clip maximum ≈ 98th percentile ≈ 106 < 200,
                    // two-sigma maximum = mean + 2σ = 81 ∈ (70, 90), and the
                    // histogram is far from uniform so equalization differs
                    // from the linear stretch.
                    const double u =
                        std::fmod( ( row * W + col ) * 0.6180339887498949 + b, 1.0 );
                    const double v = -27.0 * std::log( 1.0 - u );
                    line[col] = static_cast<float>( std::min( 255.0, v ) );
                }
                else
                {
                    // Per-band gradient over a 0..255 range so each band has
                    // real min/max and a midpoint near 128 (the stretch widget
                    // tests rely on a non-degenerate distribution). Bands are
                    // offset from each other so band-specific stats differ,
                    // mirroring real multispectral imagery.
                    line[col] = static_cast<float>(((row * W + col) % 256) + 1000 * b);
                }
            }
            GDALRasterIO(band, GF_Write, 0, row, W, 1, line.data(), W, 1, GDT_Float32, 0, 0);
        }
    }
    GDALClose(ds);
    cache.insert(name, path);
    return path;
}

template <typename Predicate>
bool pumpUntil( Predicate predicate, int timeoutMs = 5000 )
{
    QElapsedTimer timer;
    timer.start();
    while ( !predicate() && timer.elapsed() < timeoutMs )
    {
        // TE-07-F12: pure bounded event-loop pump (processEvents with a
        // 20 ms budget already yields for events/timers) — no fixed msleep.
        QCoreApplication::processEvents( QEventLoop::AllEvents, 20 );
    }
    return predicate();
}

QString samplePath( const char *name )
{
    const QString qname = QString::fromUtf8( name );
    // Committed sample rasters (dem/landsat/CCD1) are no longer in VCS —
    // synthesise them all.
    if ( qname == QLatin1String( "dem_sample.tif" ) ||
         qname == QLatin1String( "landsat_sample.tif" ) ||
         qname == QLatin1String( "CCD1.dat" ) )
    {
        return syntheticSample( qname );
    }
    // Try cwd and common repo-relative locations (tests often run from build/).
    // ctest runs these tests from build/tests/, so repo-root data needs
    // two levels up ("../../data").
    const QStringList candidates = {
        QStringLiteral( "data/samples/%1" ).arg( qname ),
        QStringLiteral( "../data/samples/%1" ).arg( qname ),
        QStringLiteral( "../../data/samples/%1" ).arg( qname ),
        QStringLiteral( "data/%1" ).arg( qname ),
        QStringLiteral( "../data/%1" ).arg( qname ),
        QStringLiteral( "../../data/%1" ).arg( qname ),
    };
    for ( const QString &p : candidates )
    {
        if ( QFile::exists( p ) )
            return p;
    }
    return candidates.first();
}

// Helper to ensure single QApplication instance
static QApplication *ensureApp()
{
    if (!qApp) {
        static int argc = 1;
        static char appName[] = "test_runner";
        static char *argv[] = { appName, nullptr };
        new QApplication(argc, argv);
    }
    return static_cast<QApplication*>(qApp);
}

} // namespace

TEST_CASE("HistogramStretchWidget creation and defaults", "[gui][histogram]") {
    ensureApp();

    HistogramStretchWidget widget;
    CHECK(widget.rasterLayer() == nullptr);
    CHECK(widget.band() == 1);
    CHECK(widget.algorithm() == HistogramStretchWidget::StretchAlgorithm::PiecewiseLinear);
}

TEST_CASE( "Histogram stretch controls stay inside a compact tabbed dock",
           "[gui][histogram][layout]" )
{
    ensureApp();
    const bool chinese = GENERATE( false, true );
    const int fontPoints = GENERATE( 10, 16 );
    CAPTURE( chinese, fontPoints );
    QTranslator translator;
    if ( chinese )
    {
        REQUIRE( translator.load( QStringLiteral( SICNU_TEST_TRANSLATIONS_DIR "/sicnu_zh_CN.qm" ) ) );
        REQUIRE( qApp->installTranslator( &translator ) );
    }

    QMainWindow window;
    QFont font = window.font();
    font.setPointSize( fontPoints );
    window.setFont( font );
    window.setCentralWidget( new QWidget( &window ) );
    auto *tasks = new QDockWidget( QStringLiteral( "Tasks" ), &window );
    tasks->setWidget( new QLabel( QStringLiteral( "Other panel content" ), tasks ) );
    window.addDockWidget( Qt::RightDockWidgetArea, tasks );
    auto *dock = new QDockWidget( QStringLiteral( "Display Stretch" ), &window );
    auto *stretch = new HistogramStretchWidget( dock );
    dock->setWidget( stretch );
    window.addDockWidget( Qt::RightDockWidgetArea, dock );
    window.tabifyDockWidget( tasks, dock );
    auto *bottom = new QDockWidget( QStringLiteral( "Task Center" ), &window );
    bottom->setWidget( new QLabel( QStringLiteral( "Bottom panel content" ), bottom ) );
    bottom->setMinimumHeight( 120 );
    window.addDockWidget( Qt::BottomDockWidgetArea, bottom );
    window.setFixedSize( 1000, 640 );
    window.show();
    dock->raise();
    QApplication::processEvents();

    // A tall, wrapped form must not impose its full content height on the
    // dock: Qt otherwise places its children across the dock tabs/bottom pane.
    CHECK( stretch->minimumSizeHint().height() <= dock->height() );
    CHECK( dock->rect().contains( stretch->geometry() ) );
    CHECK_FALSE( dock->geometry().intersects( bottom->geometry() ) );

    auto *scroll = stretch->findChild<QScrollArea *>();
    REQUIRE( scroll );
    REQUIRE( scroll->widget() );
    CHECK( stretch->rect().contains( scroll->geometry() ) );
    CHECK( scroll->verticalScrollBar()->maximum() > 0 );
    CHECK( scroll->horizontalScrollBar()->maximum() == 0 );
    for ( QWidget *control : stretch->findChildren<QWidget *>() )
    {
        if ( !qobject_cast<QComboBox *>( control ) && !qobject_cast<QDoubleSpinBox *>( control )
             && !qobject_cast<QPushButton *>( control ) )
            continue;
        // ensureWidgetVisible follows a spinbox's input cursor, which does
        // not guarantee that its arrows and frame are fully on screen.
        // Exercise the scrollbar range needed for the whole control instead.
        QRect targetRect;
        bool layoutSettled = false;
        // A scrollbar change can queue a height-for-width relayout. Observe
        // its new destination before scrolling again, and reject oscillation.
        for ( int attempt = 0; attempt < 3; ++attempt )
        {
            targetRect = QRect( control->mapTo( scroll->widget(), QPoint() ), control->size() );
            scroll->horizontalScrollBar()->setValue( targetRect.left() );
            scroll->verticalScrollBar()->setValue( targetRect.top() );
            QApplication::processEvents();
            const QRect refreshedRect( control->mapTo( scroll->widget(), QPoint() ), control->size() );
            if ( refreshedRect == targetRect )
            {
                layoutSettled = true;
                break;
            }
        }
        const QRect visibleControl( control->mapTo( scroll->viewport(), QPoint() ), control->size() );
        INFO( control->metaObject()->className() );
        INFO( "control rect=" << visibleControl.x() << ',' << visibleControl.y() << ' '
              << visibleControl.width() << 'x' << visibleControl.height()
              << "; viewport=" << scroll->viewport()->width() << 'x' << scroll->viewport()->height()
              << "; content=" << scroll->widget()->width() << 'x' << scroll->widget()->height()
              << "; horizontal scroll=" << scroll->horizontalScrollBar()->value() << '/'
              << scroll->horizontalScrollBar()->maximum()
              << "; visible=" << control->isVisible()
              << "; target=" << targetRect.x() << ',' << targetRect.y()
              << "; vertical scroll=" << scroll->verticalScrollBar()->value() );
        CHECK( layoutSettled );
        CHECK( control->isVisible() );
        CHECK( control->width() <= scroll->viewport()->width() );
        CHECK( scroll->viewport()->rect().contains( visibleControl ) );
    }
}

TEST_CASE("HistogramStretchWidget setRasterLayer", "[gui][histogram]") {
    ensureApp();

    HistogramStretchWidget widget;

    auto *layer = new QgsRasterLayer(samplePath("dem_sample.tif"), QStringLiteral("dem"));
    // #656: fail loudly on a missing deterministic fixture instead of
    // silently skipping the regression coverage.
    REQUIRE(layer->isValid());
    widget.setRasterLayer(layer);
    CHECK(widget.rasterLayer() == layer);
    CHECK(widget.band() == 1);

    delete layer;
    // QPointer must clear after layer destruction (no use-after-free on next apply).
    CHECK(widget.rasterLayer() == nullptr);
    widget.applyStretch(); // must not crash
    widget.resetStretch();
}

TEST_CASE("HistogramStretchWidget algorithm switching", "[gui][histogram]") {
    ensureApp();

    HistogramStretchWidget widget;

    auto *layer = new QgsRasterLayer(samplePath("dem_sample.tif"), QStringLiteral("dem"));
    // #656: fail loudly on a missing deterministic fixture instead of
    // silently skipping the regression coverage.
    REQUIRE(layer->isValid());
    widget.setRasterLayer(layer);

    QSignalSpy spy(&widget, &HistogramStretchWidget::stretchApplied);
    REQUIRE(spy.isValid());

    // Find the stretch algorithm combo (not channel/band).
    QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
    REQUIRE(combos.size() >= 3);
    QComboBox *algorithmCombo = combos.at(2); // channel, band, algorithm

    // Switch through all stretch algorithms — regression for crash on 增强/算法切换.
    for ( int i = 0; i < algorithmCombo->count(); ++i )
    {
        algorithmCombo->setCurrentIndex( i );
        widget.applyStretch();
        CHECK( layer->isValid() );
        CHECK( layer->renderer() != nullptr );
    }
    CHECK( spy.count() >= algorithmCombo->count() );

    delete layer;
    CHECK(widget.rasterLayer() == nullptr);
    widget.applyStretch(); // must not crash with dangling layer cleared
}

TEST_CASE("HistogramStretchWidget band selection", "[gui][histogram]") {
    ensureApp();

    HistogramStretchWidget widget;

    auto *layer = new QgsRasterLayer(samplePath("landsat_sample.tif"), QStringLiteral("landsat"));
    if (layer->isValid() && layer->bandCount() >= 3) {
        widget.setRasterLayer(layer);
        widget.setBand(2);
        CHECK(widget.band() == 2);
        widget.setBand(3);
        CHECK(widget.band() == 3);
        widget.setRasterLayer(nullptr);
    } else {
        WARN("landsat_sample.tif not available, skipping band test");
    }

    delete layer;
}

TEST_CASE("HistogramStretchWidget normalizes a master piecewise curve per RGB band", "[gui][histogram]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("landsat_sample.tif"), QStringLiteral("landsat"));
    REQUIRE( layer->isValid() );
    REQUIRE( layer->bandCount() >= 3 );

    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));

    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);
    // The histogram scan is asynchronous. Wait until the piecewise anchor has
    // moved off the pre-scan 0..255 placeholder onto band 1's physical range;
    // otherwise the normalization check measures startup state, not the RGB
    // master-curve contract.
    REQUIRE( pumpUntil( [&widget] {
        const QVector<QPointF> points = widget.piecewisePoints();
        return points.size() >= 2 && points.front().x() > 500.0;
    } ) );
    widget.applyStretch();

    auto *renderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(renderer != nullptr);
    REQUIRE(renderer->blueContrastEnhancement() != nullptr);

    const QgsRasterBandStats blueStats = layer->dataProvider()->bandStatistics(
        3, Qgis::RasterBandStatistic::Min | Qgis::RasterBandStatistic::Max);
    CHECK(blueStats.minimumValue == Catch::Approx(3000.0).margin(0.5));
    CHECK(blueStats.maximumValue == Catch::Approx(3255.0).margin(0.5));
    const double blueMidpoint = (blueStats.minimumValue + blueStats.maximumValue) / 2.0;

    // The default master curve is a straight 0..255 line. It must use the
    // blue band's own physical range, not clamp values above band 1's maximum.
    auto *blueEnhancement = const_cast<QgsContrastEnhancement *>(renderer->blueContrastEnhancement());
    CHECK(blueEnhancement->enhanceContrast(blueMidpoint) ==
          Catch::Approx(128).margin(2));

    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget renders CCD1 piecewise output without a white fill", "[gui][histogram]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    REQUIRE( layer->isValid() );
    REQUIRE( layer->bandCount() >= 3 );

    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));
    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);

    // Approximate the curve shown in the reported screenshot: an early, bright
    // control point followed by the maximum endpoint.
    auto *histogram = widget.findChild<HistogramWidget *>();
    REQUIRE(histogram != nullptr);
    histogram->setPiecewisePoints({ QPointF(12.0, 0.0), QPointF(25.0, 200.0), QPointF(230.0, 255.0) });
    widget.applyStretch();

    std::unique_ptr<QgsRasterBlock> block(layer->renderer()->block(1, layer->extent(), 64, 64));
    REQUIRE(block != nullptr);
    REQUIRE(block->isValid());
    const QRgb *pixels = block->colorData();
    REQUIRE(pixels != nullptr);

    int whitePixels = 0;
    int totalIntensity = 0;
    constexpr int pixelCount = 64 * 64;
    for (int i = 0; i < pixelCount; ++i)
    {
        totalIntensity += qRed(pixels[i]) + qGreen(pixels[i]) + qBlue(pixels[i]);
        if (qRed(pixels[i]) == 255 && qGreen(pixels[i]) == 255 && qBlue(pixels[i]) == 255)
            ++whitePixels;
    }

    CHECK(whitePixels < pixelCount * 0.98);
    CHECK(totalIntensity / (pixelCount * 3.0) < 255.0);

    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("Custom enhancement survives the renderer clone used by map rendering", "[gui][histogram][renderer-clone]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    REQUIRE(layer->isValid());
    REQUIRE(layer->bandCount() >= 3);
    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));

    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);

    SECTION("piecewise linear")
    {
        auto *histogram = widget.findChild<HistogramWidget *>();
        REQUIRE(histogram != nullptr);
        histogram->setPiecewisePoints(
            { QPointF(12.0, 0.0), QPointF(25.0, 200.0), QPointF(230.0, 255.0) } );
        widget.applyStretch();
    }

    SECTION("histogram equalization")
    {
        const QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
        REQUIRE(combos.size() >= 3);
        combos.at(2)->setCurrentIndex(5);
    }

    auto *liveRenderer =
        dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(liveRenderer != nullptr);
    auto *liveEnhancement = const_cast<QgsContrastEnhancement *>(
        liveRenderer->redContrastEnhancement());
    REQUIRE(liveEnhancement != nullptr);
    REQUIRE(liveEnhancement->isValueInDisplayableRange(34.0));

    std::unique_ptr<QgsRasterRenderer> cloned(layer->renderer()->clone());
    auto *clonedRenderer =
        dynamic_cast<QgsMultiBandColorRenderer *>(cloned.get());
    REQUIRE(clonedRenderer != nullptr);
    auto *clonedEnhancement = const_cast<QgsContrastEnhancement *>(
        clonedRenderer->redContrastEnhancement());
    REQUIRE(clonedEnhancement != nullptr);

    CHECK(clonedEnhancement->isValueInDisplayableRange(34.0));
    CHECK(clonedEnhancement->enhanceContrast(34.0) ==
          liveEnhancement->enhanceContrast(34.0));

    const QColor background(QStringLiteral("#e9ecf0"));
    QgsMapSettings settings;
    settings.setLayers({layer});
    settings.setDestinationCrs(layer->crs());
    settings.setExtent(layer->extent());
    settings.setOutputSize(QSize(128, 128));
    settings.setBackgroundColor(background);

    QgsMapRendererSequentialJob renderJob(settings);
    renderJob.start();
    renderJob.waitForFinished();
    const QImage image =
        renderJob.renderedImage().convertToFormat(QImage::Format_ARGB32);
    REQUIRE_FALSE(image.isNull());

    int backgroundPixels = 0;
    for (int y = 0; y < image.height(); ++y)
    {
        const QRgb *line =
            reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
        {
            if (QColor::fromRgba(line[x]).rgb() == background.rgb())
                ++backgroundPixels;
        }
    }
    CAPTURE(backgroundPixels);
    CHECK(backgroundPixels < image.width() * image.height() * 0.98);

    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget applies Photoshop gamma", "[gui][histogram]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    REQUIRE(layer->isValid());
    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));

    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);
    const QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
    REQUIRE(combos.size() >= 3);
    combos.at(2)->setCurrentIndex(1); // Photoshop Levels

    QDoubleSpinBox *gammaSpin = nullptr;
    for (QDoubleSpinBox *spin : widget.findChildren<QDoubleSpinBox *>())
    {
        if (spin->minimum() == Catch::Approx(0.1) && spin->maximum() == Catch::Approx(10.0))
            gammaSpin = spin;
    }
    REQUIRE(gammaSpin != nullptr);
    gammaSpin->setValue(2.0);

    auto *renderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(renderer != nullptr);
    auto *enhancement = const_cast<QgsContrastEnhancement *>(renderer->redContrastEnhancement());
    REQUIRE(enhancement != nullptr);
    CHECK(enhancement->enhanceContrast(121.0) > 170);
    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget histogram equalization differs from linear stretch", "[gui][histogram]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    REQUIRE(layer->isValid());
    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));

    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);
    // Equalization must compare against the scanned physical range, not the
    // pre-scan 0..255 placeholder cutoffs.
    REQUIRE( pumpUntil( [&widget] { return widget.maxValue() < 250.0; } ) );
    const QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
    REQUIRE(combos.size() >= 3);
    QComboBox *algorithmCombo = combos.at(2);

    algorithmCombo->setCurrentIndex(4); // Linear Min-Max
    auto *linearRenderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(linearRenderer != nullptr);
    auto *linearEnhancement = const_cast<QgsContrastEnhancement *>(linearRenderer->redContrastEnhancement());
    REQUIRE(linearEnhancement != nullptr);
    const int linearValue = linearEnhancement->enhanceContrast(34.0);
    const double linearMinimum = linearEnhancement->minimumValue();
    const double linearMaximum = linearEnhancement->maximumValue();

    algorithmCombo->setCurrentIndex(5); // Histogram Equalization
    auto *equalizedRenderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(equalizedRenderer != nullptr);
    auto *equalizedEnhancement = const_cast<QgsContrastEnhancement *>(equalizedRenderer->redContrastEnhancement());
    REQUIRE(equalizedEnhancement != nullptr);

    // Independent CDF oracle over the deterministic fixture's red band: the
    // equalized output for 34 is the fraction of samples <= 34, scaled to the
    // 8-bit display range.  A linear/range stretch is far below this value.
    std::vector<float> samples(16 * 16, 0.0f);
    // TE-07-F13: own the returned block so it is freed on every exit path.
    const std::unique_ptr<QgsRasterBlock> probeBlock(layer->dataProvider()->block(1, layer->extent(), 16, 16));
    REQUIRE(probeBlock != nullptr);
    GDALDatasetH rawDs = GDALOpen(samplePath("CCD1.dat").toUtf8().constData(), GA_ReadOnly);
    REQUIRE(rawDs != nullptr);
    REQUIRE(GDALRasterIO(GDALGetRasterBand(rawDs, 1), GF_Read, 0, 0, 16, 16,
                         samples.data(), 16, 16, GDT_Float32, 0, 0) == CE_None);
    GDALClose(rawDs);
    int belowOrEqual = 0;
    for (const float value : samples)
        belowOrEqual += value <= 34.0f ? 1 : 0;
    const double expectedEqualized = 255.0 * belowOrEqual / samples.size();

    CHECK(equalizedEnhancement->enhanceContrast(34.0) ==
          Catch::Approx(expectedEqualized).margin(8.0));
    CHECK(equalizedEnhancement->minimumValue() == Catch::Approx(linearMinimum));
    CHECK(equalizedEnhancement->maximumValue() == Catch::Approx(linearMaximum).margin(0.01));
    CHECK(equalizedEnhancement->enhanceContrast(34.0) != linearValue);
    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget uses cumulative clipping and two sigma defaults", "[gui][histogram]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    REQUIRE(layer->isValid());
    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));

    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);
    const QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
    REQUIRE(combos.size() >= 3);
    QComboBox *algorithmCombo = combos.at(2);

    algorithmCombo->setCurrentIndex(2); // 2% cumulative clip
    auto *clipRenderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(clipRenderer != nullptr);
    const QgsContrastEnhancement *clip = clipRenderer->redContrastEnhancement();
    REQUIRE(clip != nullptr);
    CHECK(clip->minimumValue() > 0.0);
    CHECK(clip->minimumValue() < 3.0);
    CHECK(clip->maximumValue() > 100.0);
    CHECK(clip->maximumValue() < 125.0);

    algorithmCombo->setCurrentIndex(3); // 2 sigma
    auto *stdDevRenderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(stdDevRenderer != nullptr);
    const QgsContrastEnhancement *stdDev = stdDevRenderer->redContrastEnhancement();
    REQUIRE(stdDev != nullptr);
    CHECK(stdDev->maximumValue() > 70.0);
    CHECK(stdDev->maximumValue() < 90.0);
    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget reset removes stale piecewise points", "[gui][histogram]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    REQUIRE(layer->isValid());
    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);

    auto *histogram = widget.findChild<HistogramWidget *>();
    REQUIRE(histogram != nullptr);
    histogram->setPiecewisePoints({ QPointF(12.0, 255.0), QPointF(25.0, 255.0), QPointF(230.0, 255.0) });
    widget.resetStretch();

    const QVector<QPointF> points = widget.piecewisePoints();
    REQUIRE(points.size() == 2);
    CHECK(points.front().y() == Catch::Approx(0.0));
    CHECK(points.back().y() == Catch::Approx(255.0));
    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget red channel does not alter green and blue", "[gui][histogram]") {
    ensureApp();

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    REQUIRE(layer->isValid());
    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));

    HistogramStretchWidget widget;
    widget.setRasterLayer(layer);
    const QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
    REQUIRE(combos.size() >= 3);
    combos.at(0)->setCurrentIndex(1); // Red
    widget.applyStretch();

    auto *renderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(renderer != nullptr);
    REQUIRE(renderer->redContrastEnhancement() != nullptr);
    CHECK(renderer->greenContrastEnhancement() == nullptr);
    CHECK(renderer->blueContrastEnhancement() == nullptr);
    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget resetStretch", "[gui][histogram]") {
    ensureApp();

    HistogramStretchWidget widget;

    auto *layer = new QgsRasterLayer(samplePath("CCD1.dat"), QStringLiteral("CCD1"));
    // #656: fail loudly on a missing deterministic fixture instead of
    // silently skipping the regression coverage.
    REQUIRE(layer->isValid());
    REQUIRE(layer->bandCount() >= 3);
    layer->setRenderer(new QgsMultiBandColorRenderer(layer->dataProvider(), 1, 2, 3));
    widget.setRasterLayer(layer);

    const QgsRasterBandStats stats = layer->dataProvider()->bandStatistics(
        1, Qgis::RasterBandStatistic::Min | Qgis::RasterBandStatistic::Max);
    REQUIRE(stats.maximumValue > stats.minimumValue);

    const QList<QComboBox *> combos = widget.findChildren<QComboBox *>();
    REQUIRE(combos.size() >= 3);
    combos.at(2)->setCurrentIndex(4); // Linear Min-Max

    QDoubleSpinBox *minSpin = nullptr;
    QDoubleSpinBox *maxSpin = nullptr;
    for (QDoubleSpinBox *spin : widget.findChildren<QDoubleSpinBox *>())
    {
        if (spin->value() == widget.minValue())
            minSpin = spin;
        if (spin->value() == widget.maxValue())
            maxSpin = spin;
    }
    REQUIRE(minSpin != nullptr);
    REQUIRE(maxSpin != nullptr);

    const double range = stats.maximumValue - stats.minimumValue;
    const double narrowedMin = stats.minimumValue + range * 0.2;
    const double narrowedMax = stats.minimumValue + range * 0.8;
    minSpin->setValue(narrowedMin);
    maxSpin->setValue(narrowedMax);

    auto *narrowedRenderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(narrowedRenderer != nullptr);
    const QgsContrastEnhancement *narrowed = narrowedRenderer->redContrastEnhancement();
    REQUIRE(narrowed != nullptr);
    // Spin boxes have setDecimals(2): compare against the rounded spin values.
    REQUIRE(narrowed->minimumValue() == Catch::Approx(minSpin->value()));
    REQUIRE(narrowed->maximumValue() == Catch::Approx(maxSpin->value()));

    widget.resetStretch();

    auto *resetRenderer = dynamic_cast<QgsMultiBandColorRenderer *>(layer->renderer());
    REQUIRE(resetRenderer != nullptr);
    const QgsContrastEnhancement *reset = resetRenderer->redContrastEnhancement();
    REQUIRE(reset != nullptr);
    CHECK(reset->minimumValue() == Catch::Approx(stats.minimumValue));
    CHECK(reset->maximumValue() == Catch::Approx(stats.maximumValue));
    CHECK(widget.rasterLayer() == layer);

    widget.setRasterLayer(nullptr);
    delete layer;
}

TEST_CASE("HistogramStretchWidget survives deleted layer", "[gui][histogram]") {
    ensureApp();

    HistogramStretchWidget widget;
    auto *layer = new QgsRasterLayer(samplePath("dem_sample.tif"), QStringLiteral("dem"));
    // #656: fixture synthesis is deterministic - a missing fixture is
    // a harness failure and must fail loudly, not silently skip.
    REQUIRE( layer->isValid() );

    widget.setRasterLayer( layer );
    widget.applyStretch();

    // Simulate layer removal while panel still open (dangling-pointer crash path).
    delete layer;
    QApplication::processEvents();

    CHECK( widget.rasterLayer() == nullptr );
    widget.applyStretch();
    widget.resetStretch();
    // Emit-like path that previously crashed in applyPiecewiseEnhancement
    widget.applyStretch();
}
