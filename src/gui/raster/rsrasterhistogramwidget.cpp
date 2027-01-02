/***************************************************************************
                         rsrasterhistogramwidget.cpp
                         ---------------------------
    begin                : January 2027
    copyright            : (C) 2027 by the SICNU GEO RS project
    email                : dev@example.invalid
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "rsrasterhistogramwidget.h"

#include "qgsrasterdataprovider.h"
#include "qgsrasterlayer.h"

#include <QComboBox>
#include <QFontMetrics>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPainter>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <utility>

// ------------------------------ RsRasterHistogramChart ------------------------------

/**
 * \brief Internal chart surface for RsRasterHistogramWidget: draws the
 * histogram bars and axes of the current summary with QPainter, using palette
 * roles only (theme follows the application stylesheet in light and dark
 * mode). Defined at global scope to match the header's forward declaration;
 * only referenced by this translation unit.
 */
class RsRasterHistogramChart : public QWidget
{
  public:
    explicit RsRasterHistogramChart( QWidget *parent = nullptr )
      : QWidget( parent )
    {
      setMinimumHeight( 160 );
    }

    void setSummary( const RsRasterHistogramSummary &summary )
    {
      mSummary = summary;
      update();
    }

    void setPlaceholderText( const QString &text )
    {
      mPlaceholder = text;
      update();
    }

  protected:
    void paintEvent( QPaintEvent * ) override
    {
      QPainter painter( this );
      painter.setRenderHint( QPainter::Antialiasing, false );

      const QRect area = rect().adjusted( 8, 8, -12, -8 );
      if ( area.isEmpty() )
        return;

      const QPalette &pal = palette();
      const QColor text = pal.color( QPalette::WindowText );
      const QColor grid = pal.color( QPalette::Mid );

      if ( !mSummary.valid || mSummary.bins.isEmpty() )
      {
        painter.setPen( text );
        painter.drawText( rect(), Qt::AlignCenter, mPlaceholder );
        return;
      }

      constexpr int kMarginLeft = 56;
      constexpr int kMarginBottom = 26;
      const int plotWidth = area.width() - kMarginLeft;
      const int plotHeight = area.height() - kMarginBottom;
      if ( plotWidth <= 10 || plotHeight <= 10 )
        return;

      const int maxCount = *std::max_element( mSummary.bins.constBegin(), mSummary.bins.constEnd() );
      const double binWidth = static_cast<double>( plotWidth ) / mSummary.bins.count();

      // grid + bars
      painter.setPen( grid );
      painter.drawLine( area.left() + kMarginLeft, area.top(), area.left() + kMarginLeft, area.top() + plotHeight );
      painter.drawLine( area.left() + kMarginLeft, area.top() + plotHeight, area.left() + plotWidth, area.top() + plotHeight );

      painter.setPen( Qt::NoPen );
      painter.setBrush( pal.color( QPalette::Highlight ) );
      for ( int i = 0; i < mSummary.bins.count(); ++i )
      {
        const int count = mSummary.bins.at( i );
        if ( count <= 0 )
          continue;
        const double barHeight = static_cast<double>( count ) * plotHeight / maxCount;
        const QRectF bar( area.left() + kMarginLeft + i * binWidth + 0.5,
                          area.top() + plotHeight - barHeight,
                          std::max( 1.0, binWidth - 1.0 ),
                          barHeight );
        painter.drawRect( bar );
      }

      // axis labels drawn with the text role so QSS themes restyle them
      painter.setPen( text );
      const QFontMetrics fm( font() );
      painter.drawText( area.left() + kMarginLeft, area.top() + plotHeight + fm.ascent() + 2,
                        QString::number( mSummary.histogramMinimum, 'g', 6 ) );
      const QString maxX = QString::number( mSummary.histogramMaximum, 'g', 6 );
      painter.drawText( area.left() + plotWidth - fm.horizontalAdvance( maxX ), area.top() + plotHeight + fm.ascent() + 2, maxX );
      painter.drawText( area.left() + kMarginLeft, area.top() + fm.ascent(), QString::number( maxCount ) );
    }

  private:
    RsRasterHistogramSummary mSummary;
    QString mPlaceholder;
};

// ------------------------------ RsRasterHistogramWidget ------------------------------

QgsRasterLayer *RsRasterHistogramWidget::layer() const
{
  return mLayer.data();
}

RsRasterHistogramWidget::RsRasterHistogramWidget( QgsRasterLayer *layer, QWidget *parent )
  : QWidget( parent )
  , mLayer( layer )
{
  setObjectName( QStringLiteral( "RsRasterHistogramWidget" ) );
  buildGui();

  if ( mLayer )
  {
    // Layer deletion emits willBeDeleted() before the provider (owned by the
    // pipe) is released, so joining the worker here keeps the raw provider
    // pointer the worker captured valid until it stops touching it.
    connect( mLayer, &QgsMapLayer::willBeDeleted, this, &RsRasterHistogramWidget::cancelCompute );
  }
}

RsRasterHistogramWidget::~RsRasterHistogramWidget()
{
  cancelCompute();
}

void RsRasterHistogramWidget::buildGui()
{
  mWatcher = std::make_unique<QFutureWatcher<RsRasterHistogramSummary>>( this );
  connect( mWatcher.get(), &QFutureWatcher<RsRasterHistogramSummary>::finished,
           this, &RsRasterHistogramWidget::jobFinished );

  auto *vLayout = new QVBoxLayout( this );
  vLayout->setContentsMargins( 8, 8, 8, 8 );

  auto *topRow = new QHBoxLayout();
  topRow->addWidget( new QLabel( tr( "Band" ), this ) );
  mBandCombo = new QComboBox( this );
  topRow->addWidget( mBandCombo );
  topRow->addSpacing( 16 );
  topRow->addWidget( new QLabel( tr( "Bins" ), this ) );
  mBinCountCombo = new QComboBox( this );
  for ( const int bins : { 16, 32, 64, 128, 256 } )
  {
    mBinCountCombo->addItem( QString::number( bins ), bins );
  }
  mBinCountCombo->setCurrentIndex( mBinCountCombo->findData( mBinCount ) );
  topRow->addWidget( mBinCountCombo );
  topRow->addStretch( 1 );
  mStatusLabel = new QLabel( this );
  mStatusLabel->hide();
  topRow->addWidget( mStatusLabel );
  vLayout->addLayout( topRow );

  mChart = new RsRasterHistogramChart( this );
  mChart->setPlaceholderText( tr( "Select a band to display its histogram." ) );
  vLayout->addWidget( mChart, 1 );

  mStatsTable = new QTableWidget( 5, 2, this );
  mStatsTable->setHorizontalHeaderLabels( { tr( "Statistic" ), tr( "Value" ) } );
  mStatsTable->verticalHeader()->setVisible( false );
  mStatsTable->horizontalHeader()->setStretchLastSection( true );
  mStatsTable->setEditTriggers( QAbstractItemView::NoEditTriggers );
  mStatsTable->setMaximumHeight( 160 );
  const QStringList rows
  {
    tr( "Minimum" ),
    tr( "Maximum" ),
    tr( "Mean" ),
    tr( "Standard deviation" ),
    tr( "Valid pixels" ),
  };
  for ( int i = 0; i < rows.count(); ++i )
  {
    mStatsTable->setVerticalHeaderItem( i, new QTableWidgetItem() );
    mStatsTable->setItem( i, 0, new QTableWidgetItem( rows.at( i ) ) );
    mStatsTable->setItem( i, 1, new QTableWidgetItem() );
  }
  vLayout->addWidget( mStatsTable );

  populateBandCombo();

  connect( mBandCombo, static_cast<void ( QComboBox::* )( int )>( &QComboBox::currentIndexChanged ),
           this, [this]
  {
    const int band = mBandCombo->currentData().toInt();
    if ( band > 0 && band != mBand )
    {
      mBand = band;
      mSummary = RsRasterHistogramSummary();
      mChart->setSummary( mSummary );
      populateStatsTable();
      refresh();
    }
  } );
  connect( mBinCountCombo, static_cast<void ( QComboBox::* )( int )>( &QComboBox::currentIndexChanged ),
           this, [this]
  {
    const int bins = mBinCountCombo->currentData().toInt();
    if ( bins > 0 && bins != mBinCount )
    {
      setBinCount( bins );
    }
  } );
}

void RsRasterHistogramWidget::populateBandCombo()
{
  if ( !mBandCombo )
    return;

  QSignalBlocker blocker( mBandCombo );
  mBandCombo->clear();
  if ( !mLayer )
    return;

  const int bandCount = mLayer->bandCount();
  for ( int band = 1; band <= bandCount; ++band )
  {
    mBandCombo->addItem( mLayer->bandName( band ), band );
  }
  mBandCombo->setCurrentIndex( mBandCombo->findData( mBand ) );
}

void RsRasterHistogramWidget::setBand( int bandNumber )
{
  if ( bandNumber < 1 || !mLayer || bandNumber > mLayer->bandCount() || bandNumber == mBand )
    return;

  mBand = bandNumber;
  mSummary = RsRasterHistogramSummary();
  mChart->setSummary( mSummary );
  populateStatsTable();
  populateBandCombo();
  refresh();
}

void RsRasterHistogramWidget::setBinCount( int binCount )
{
  const int clamped = std::clamp( binCount, 16, 256 );
  if ( clamped == mBinCount )
    return;

  mBinCount = clamped;
  if ( mBinCountCombo )
  {
    const int index = mBinCountCombo->findData( mBinCount );
    if ( index >= 0 )
    {
      QSignalBlocker blocker( mBinCountCombo );
      mBinCountCombo->setCurrentIndex( index );
    }
  }
  refresh();
}

void RsRasterHistogramWidget::setActive( bool active )
{
  if ( active )
  {
    if ( !mSummary.valid )
    {
      refresh();
    }
  }
  else
  {
    cancelCompute();
  }
}

void RsRasterHistogramWidget::setRendererWidget( const QString &name, QgsRasterRendererWidget *rendererWidget )
{
  // context kept out deliberately: the histogram page does not write min/max
  // back into the renderer (interactive stretch lives in the app layer)
  Q_UNUSED( name )
  Q_UNUSED( rendererWidget )
}

void RsRasterHistogramWidget::cancelCompute()
{
  if ( mJob )
  {
    mJob->canceled = true;
  }
  if ( mFeedback )
  {
    mFeedback->cancel();
  }
  if ( mWatcher && mWatcher->isRunning() )
  {
    // bounded by one provider block read: the provider loop checks the
    // feedback between blocks
    mWatcher->waitForFinished();
  }
  delete mFeedback;
  mFeedback = nullptr;
  mJob.reset();
}

void RsRasterHistogramWidget::refresh()
{
  if ( !mLayer || !mLayer->dataProvider() )
    return;

  cancelCompute();

  QgsRasterDataProvider *provider = mLayer->dataProvider();
  const int band = mBand;
  const int bins = mBinCount;
  const QgsRectangle extent = mLayer->extent();
  auto job = std::make_shared<JobState>();
  mJob = job;
  mFeedback = new QgsRasterBlockFeedback();
  QgsRasterBlockFeedback *feedback = mFeedback;
  mSummary = RsRasterHistogramSummary();
  mChart->setSummary( mSummary );
  populateStatsTable();
  updateStatusLabel();

  mWatcher->setFuture( QtConcurrent::run( [provider, band, bins, extent, job, feedback]() -> RsRasterHistogramSummary
  {
    RsRasterHistogramSummary summary;
    summary.bandNumber = band;
    summary.binCount = bins;
    if ( job->canceled )
      return summary;

    const Qgis::RasterBandStatistics wanted = Qgis::RasterBandStatistic::Min
        | Qgis::RasterBandStatistic::Max
        | Qgis::RasterBandStatistic::Mean
        | Qgis::RasterBandStatistic::StdDev;
    const QgsRasterBandStats stats = provider->bandStatistics( band, wanted, extent, 0, feedback );
    if ( job->canceled || ( stats.statsGathered & wanted ) != wanted )
      return summary;

    summary.minimumValue = stats.minimumValue;
    summary.maximumValue = stats.maximumValue;
    summary.mean = stats.mean;
    summary.stdDev = stats.stdDev;
    // Valid pixel count: the GDAL provider's bandStatistics cannot supply
    // elementCount (it reports 0 — "not available via gdal"), so the count
    // comes from the provider histogram's nonNullCount once the histogram
    // finishes; stats.elementCount is only the fallback for providers that
    // never yield a histogram.
    summary.validCellCount = static_cast< qlonglong >( stats.elementCount );

    // The provider widens the bin range internally; a constant band would
    // produce a zero bin width (NaN bin index), so widen here first.
    double minimum = stats.minimumValue;
    double maximum = stats.maximumValue;
    if ( !std::isfinite( minimum ) || !std::isfinite( maximum ) )
    {
      // non-finite provider statistics: no meaningful bin range — leave the
      // summary invalid instead of handing NaN bounds to the provider
      // (floor(NaN) is UB in the generic binning path) (review R3)
      return summary;
    }
    if ( maximum < minimum )
    {
      std::swap( minimum, maximum );
    }
    if ( !( maximum > minimum ) )
    {
      minimum -= 0.5;
      maximum += 0.5;
    }
    summary.histogramMinimum = minimum;
    summary.histogramMaximum = maximum;

    const QgsRasterHistogram histogram = provider->histogram( band, bins, minimum, maximum, extent, 0, false, feedback );
    if ( job->canceled || !histogram.valid )
      return summary;

    summary.bins = histogram.histogramVector;
    summary.validCellCount = histogram.nonNullCount;
    summary.valid = true;
    return summary;
  } ) );
}

void RsRasterHistogramWidget::jobFinished()
{
  delete mFeedback;
  mFeedback = nullptr;

  const std::shared_ptr<JobState> job = mJob;
  mJob.reset();

  if ( !job || job->canceled )
  {
    updateStatusLabel(); // canceled jobs still clear the "Computing…" state
    return; // discarded result: canceled or widget is being destroyed
  }

  mSummary = mWatcher->result();
  mChart->setSummary( mSummary );
  populateStatsTable();
  updateStatusLabel();
  emit statisticsUpdated();
}

void RsRasterHistogramWidget::populateStatsTable()
{
  if ( !mStatsTable )
    return;

  auto setValue = [this]( int row, const QString &text )
  {
    mStatsTable->item( row, 1 )->setText( text );
  };

  if ( !mSummary.valid )
  {
    for ( int row = 0; row < 5; ++row )
      setValue( row, QStringLiteral( "—" ) );
    return;
  }

  setValue( 0, QString::number( mSummary.minimumValue, 'g', 10 ) );
  setValue( 1, QString::number( mSummary.maximumValue, 'g', 10 ) );
  setValue( 2, QString::number( mSummary.mean, 'g', 10 ) );
  setValue( 3, QString::number( mSummary.stdDev, 'g', 10 ) );
  setValue( 4, QString::number( mSummary.validCellCount ) );
}

void RsRasterHistogramWidget::updateStatusLabel()
{
  const bool computing = mJob != nullptr;
  mStatusLabel->setVisible( computing );
  mStatusLabel->setText( tr( "Computing histogram…" ) );
}
