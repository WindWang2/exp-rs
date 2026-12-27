#include "rs_rms_scatter_widget.h"

#include "app/design_tokens.h"

#include <QColor>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <cmath>

RsRmsScatterWidget::RsRmsScatterWidget( QWidget *parent )
  : QWidget( parent )
{
  setObjectName( QStringLiteral( "rsRmsScatter" ) );
  setMinimumSize( 150, 150 );
}

void RsRmsScatterWidget::setResiduals( const QVector<QPointF> &v )
{
  mPts = v;
  update();
}

void RsRmsScatterWidget::setWarnThreshold( double pixels )
{
  if ( pixels <= 0.0 )
    return;
  mWarnPx = pixels;
  update();
}

void RsRmsScatterWidget::paintEvent( QPaintEvent * )
{
  QPainter p( this );
  p.setRenderHint( QPainter::Antialiasing );

  const int W = width();
  const int H = height();
  const int cx = W / 2;
  const int cy = H / 2;
  const int R = (std::min)( W, H ) / 2 - 4;

  // Theme-aware canvas + grid (was light-theme-only white/grey, invisible
  // or clashing in the dark theme — X-UI-02-P3-7 family).
  p.fillRect( rect(), palette().color( QPalette::Base ) );

  QColor gridColor = palette().color( QPalette::Text );
  gridColor.setAlpha( 70 );
  p.setPen( QPen( gridColor, 1 ) );
  p.drawLine( 0, cy, W, cy );
  p.drawLine( cx, 0, cx, H );

  // Map residual magnitude in px to widget pixels so the warn-circle
  // sits well inside the viewport.
  const double scale = static_cast<double>( R ) / (std::max)( 1.5, mWarnPx * 1.4 );

  // Dashed warn-circle at threshold
  p.setPen( QPen( SicnuUi::Tokens::statusWarn( SicnuUi::Tokens::themeIsDark( this ) ), 1, Qt::DashLine ) );
  p.setBrush( Qt::NoBrush );
  const int warnR = (std::min)( R, static_cast<int>( mWarnPx * scale ) );
  p.drawEllipse( QPoint( cx, cy ), warnR, warnR );

  // Dots
  for ( const QPointF &pt : mPts )
  {
    const double r = std::hypot( pt.x(), pt.y() );
    const bool dark = SicnuUi::Tokens::themeIsDark( this );
    const QColor c = ( r >= mWarnPx ) ? SicnuUi::Tokens::statusWarn( dark ) : SicnuUi::Tokens::statusOk( dark );
    p.setBrush( c );
    p.setPen( Qt::NoPen );
    const int x = cx + static_cast<int>( pt.x() * scale );
    const int y = cy + static_cast<int>( pt.y() * scale );
    p.drawEllipse( QPoint( x, y ), 3, 3 );
  }
}
