// output_preview_widget.cpp — see output_preview_widget.h for the contract.
#include "output_preview_widget.h"

#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QLabel>
#include <QPixmap>
#include <limits>
#include <QPlainTextEdit>
#include <QVBoxLayout>

#include <QFutureWatcher>
#include <QThreadPool>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

#include <gdal.h>

namespace sicnu::agent
{

namespace
{

/// Process-wide GDAL lock: driver registration + probing is NOT thread-safe
/// under concurrent first use (the QtConcurrent preview pool can run several
/// thumbnails at once; a racing GDALOpenEx aborts inside libgdal). Thumbnails
/// are rare and bounded, so serializing them is the honest fix.
std::mutex &gdalMutex()
{
    static std::mutex mutex;
    return mutex;
}

// Bounded thumbnail worker pool (#2348): the sanctioned pattern for UI-side
// read-only scans (same shape as spectral_profile_widget's samplingPool,
// architecture doc §4 "GUI 预览池") — never QThreadPool::globalInstance(),
// which one multi-GB raster read can saturate at the expense of canvas
// rendering. maxThreadCount 1 matches the gdalMutex serialization above:
// thumbnails are rare and bounded.
QThreadPool &thumbnailPool()
{
    static struct Pool
    {
        QThreadPool pool;
        Pool() { pool.setMaxThreadCount( 1 ); }
    } instance;
    return instance.pool;
}

QString lowerSuffix( const std::string &path )
{
    const QString suffix = QFileInfo( QString::fromStdString( path ) ).suffix().toLower();
    return suffix;
}

/// GDAL downsampled read → grayscale QImage ≤ kThumbnailMaxEdge on the long
/// side. Returns a null QImage on any failure (the caller shows a
/// placeholder). Runs on a worker thread.
QImage renderRasterThumbnail( const QString &path, int maxEdge )
{
    const std::lock_guard<std::mutex> gdalLock( gdalMutex() );
    GDALAllRegister();
    GDALDatasetH dataset = GDALOpenEx( path.toUtf8().constData(),
                                       GDAL_OF_RASTER | GDAL_OF_READONLY,
                                       nullptr, nullptr, nullptr );
    if ( !dataset )
        return {};
    const int width = GDALGetRasterXSize( dataset );
    const int height = GDALGetRasterYSize( dataset );
    GDALRasterBandH band = width > 0 && height > 0 ? GDALGetRasterBand( dataset, 1 ) : nullptr;
    if ( !band )
    {
        GDALClose( dataset );
        return {};
    }
    const double scale = std::min( 1.0, static_cast<double>( maxEdge ) / std::max( width, height ) );
    const int targetWidth = std::max( 1, static_cast<int>( width * scale ) );
    const int targetHeight = std::max( 1, static_cast<int>( height * scale ) );
    std::vector<float> samples( static_cast<size_t>( targetWidth ) * targetHeight );
    const CPLErr readError = GDALRasterIO( band, GF_Read, 0, 0, width, height,
                                           samples.data(), targetWidth, targetHeight,
                                           GDT_Float32, 0, 0 );
    GDALClose( dataset );
    if ( readError != CE_None )
        return {};

    // Contrast stretch on the downsampled window (robust for both Byte and
    // Float rasters); a flat band renders mid-gray.
    // seeding from samples[0] poisons the stretch when that first pixel is
    // NaN/Inf (corner NoData is common) — seed with neutral infinities and
    // let the finite scan below establish the real range
    float minValue = std::numeric_limits<float>::infinity();
    float maxValue = -std::numeric_limits<float>::infinity();
    for ( const float value : samples )
    {
        if ( !std::isfinite( value ) )
            continue;
        minValue = std::min( minValue, value );
        maxValue = std::max( maxValue, value );
    }
    const float span = maxValue - minValue;
    QImage image( targetWidth, targetHeight, QImage::Format_Grayscale8 );
    for ( int y = 0; y < targetHeight; ++y )
    {
        uchar *line = image.scanLine( y );
        for ( int x = 0; x < targetWidth; ++x )
        {
            const float value = samples[static_cast<size_t>( y ) * targetWidth + x];
            const double stretched =
                !std::isfinite( value ) ? 0.0
                : span > 0.0f ? ( value - minValue ) / span
                              : 0.5;
            line[x] = static_cast<uchar>( std::clamp( stretched, 0.0, 1.0 ) * 255.0 );
        }
    }
    return image;
}

} // namespace

OutputPreviewWidget::OutputPreviewWidget( QWidget *parent )
    : QWidget( parent )
{
    setObjectName( QStringLiteral( "outputsPreview" ) );
    auto *layout = new QVBoxLayout( this );
    layout->setContentsMargins( 2, 2, 2, 2 );
    layout->setSpacing( 2 );

    m_caption = new QLabel( this );
    m_caption->setObjectName( QStringLiteral( "outputsPreviewCaption" ) );
    m_caption->setWordWrap( true );
    layout->addWidget( m_caption );

    m_imageLabel = new QLabel( this );
    m_imageLabel->setObjectName( QStringLiteral( "outputsPreviewImage" ) );
    // #2945: no hard pixel minimum — the centered pixmap is clipped when the
    // pane is smaller, so narrow docks / splitter panes can always shrink the
    // preview instead of being wedged open at 160x120.
    m_imageLabel->setSizePolicy( QSizePolicy::Ignored, QSizePolicy::Ignored );
    m_imageLabel->setAlignment( Qt::AlignCenter );
    m_imageLabel->setScaledContents( false );
    layout->addWidget( m_imageLabel, 1 );

    m_textEdit = new QPlainTextEdit( this );
    m_textEdit->setObjectName( QStringLiteral( "outputsPreviewText" ) );
    m_textEdit->setReadOnly( true );
    m_textEdit->setLineWrapMode( QPlainTextEdit::NoWrap );
    layout->addWidget( m_textEdit, 1 );

    m_placeholder = new QLabel( this );
    m_placeholder->setObjectName( QStringLiteral( "outputsPreviewPlaceholder" ) );
    m_placeholder->setWordWrap( true );
    m_placeholder->setAlignment( Qt::AlignCenter );
    layout->addWidget( m_placeholder, 1 );

    clear();
}

OutputPreviewWidget::~OutputPreviewWidget()
{
    // Drain outstanding thumbnail jobs: a QtConcurrent GDAL call still
    // running while the process tears down static state crashed libgdal at
    // exit (observed as exit-139 after a green test run). Waiting here is
    // bounded by the per-file thumbnail budget.
    const auto watchers = findChildren<QFutureWatcherBase *>();
    for ( QFutureWatcherBase *watcher : watchers )
        watcher->waitForFinished();
}

bool OutputPreviewWidget::isRasterPreview( const sicnu::outputs::OutputRecord &record )
{
    if ( record.kind == "raster" )
        return true;
    const QString suffix = lowerSuffix( record.path );
    return suffix == QLatin1String( "tif" ) || suffix == QLatin1String( "tiff" ) ||
           suffix == QLatin1String( "img" ) || suffix == QLatin1String( "vrt" ) ||
           suffix == QLatin1String( "png" ) || suffix == QLatin1String( "jpg" ) ||
           suffix == QLatin1String( "jpeg" );
}

bool OutputPreviewWidget::isTextPreview( const sicnu::outputs::OutputRecord &record )
{
    if ( record.kind == "report" || record.kind == "text" || record.kind == "json" )
        return true;
    const QString suffix = lowerSuffix( record.path );
    return suffix == QLatin1String( "json" ) || suffix == QLatin1String( "geojson" ) ||
           suffix == QLatin1String( "txt" ) || suffix == QLatin1String( "csv" ) ||
           suffix == QLatin1String( "md" );
}

void OutputPreviewWidget::clear()
{
    ++*m_generation;
    m_caption->clear();
    applyPlaceholder( tr( "Select an output to preview it." ) );
}

void OutputPreviewWidget::setRecord( sicnu::outputs::OutputRecord record )
{
    const int generation = ++*m_generation;
    m_caption->setText( QString::fromStdString( record.displayName ) );

    if ( isRasterPreview( record ) )
    {
        applyPlaceholder( tr( "Generating thumbnail…" ) );
        const QString path = QString::fromStdString( record.path );
        // QtConcurrent + a watcher PARENTED to this widget: the worker only
        // produces a QImage (path + limits by value — no widget access off
        // the GUI thread), and the watcher dies with the widget, so a late
        // result can never touch a destroyed object (detached std::thread +
        // invokeMethod(this) crashed at teardown).
        auto *watcher = new QFutureWatcher<QImage>( this );
        connect( watcher, &QFutureWatcher<QImage>::finished, this,
                 [this, watcher, generation]() {
                     watcher->deleteLater();
                     if ( *m_generation != generation )
                         return; // selection moved on — drop the stale result
                     const QImage image = watcher->result();
                     if ( image.isNull() )
                         applyPlaceholder( tr( "Thumbnail unavailable for this raster." ) );
                     else
                         applyThumbnail( image );
                 } );
        watcher->setFuture( QtConcurrent::run( &thumbnailPool(),
            [path]() { return renderRasterThumbnail( path, kThumbnailMaxEdge ); } ) );
        return;
    }

    if ( isTextPreview( record ) )
    {
        QFile file( QString::fromStdString( record.path ) );
        if ( !file.open( QIODevice::ReadOnly ) )
        {
            applyPlaceholder( tr( "Preview file is not readable." ) );
            return;
        }
        const QByteArray bytes = file.read( kMaxPreviewTextBytes );
        QString text = QString::fromUtf8( bytes );
        if ( file.size() > kMaxPreviewTextBytes )
            text += QStringLiteral( "\n…" ) + tr( "(preview truncated at %1 KiB)" )
                        .arg( kMaxPreviewTextBytes / 1024 );
        applyText( text );
        return;
    }

    applyPlaceholder( tr( "No preview for this output kind (%1)." )
                          .arg( QString::fromStdString( record.kind ) ) );
}

void OutputPreviewWidget::applyThumbnail( const QImage &image )
{
    m_textEdit->hide();
    m_placeholder->hide();
    m_imageLabel->setPixmap( QPixmap::fromImage( image ) );
    m_imageLabel->show();
}

void OutputPreviewWidget::applyText( const QString &text )
{
    m_imageLabel->hide();
    m_placeholder->hide();
    m_textEdit->setPlainText( text );
    m_textEdit->show();
}

void OutputPreviewWidget::applyPlaceholder( const QString &reason )
{
    m_imageLabel->hide();
    m_textEdit->hide();
    m_placeholder->setText( reason );
    m_placeholder->show();
}

QPixmap OutputPreviewWidget::thumbnailForTest() const
{
    return m_imageLabel->pixmap();
}

QString OutputPreviewWidget::textContentForTest() const
{
    return m_textEdit->toPlainText();
}

QString OutputPreviewWidget::placeholderTextForTest() const
{
    return m_placeholder->text();
}

} // namespace sicnu::agent
