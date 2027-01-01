#include "rs_jm_matrix_widget.h"

#include <QFont>
#include <QPainter>
#include <QRect>
#include <QString>

#include <algorithm>

RsJmMatrixWidget::RsJmMatrixWidget( QWidget *parent )
  : QWidget( parent )
{
  setObjectName( QStringLiteral( "rsJmMatrix" ) );
  setMinimumSize( 280, 260 );
}

void RsJmMatrixWidget::setData( const QVector<ClassEntry> &classes,
                                const QHash<QPair<int, int>, double> &jm )
{
  mClasses = classes;
  mJm = jm;
  // Declare the full matrix extent to the enclosing scroll area. The painter
  // deliberately never squeezes below a legible 12 px cell; without this size
  // hint large class systems were simply clipped by the dock.
  constexpr int labelW = 60;
  constexpr int minCell = 12;
  const int extent = labelW + minCell * std::max( 1, static_cast<int>( mClasses.size() ) );
  setMinimumSize( std::max( 280, extent ), std::max( 260, extent ) );
  updateGeometry();
  update();
}

void RsJmMatrixWidget::paintEvent( QPaintEvent * )
{
  QPainter p( this );
  // X-UI-02-F04 (#2311): palette-driven colors so the matrix follows the
  // active theme instead of hardcoded white/black.
  p.fillRect( rect(), palette().base().color() );
  const int n = mClasses.size();
  if ( n == 0 )
    return;

  const int labelW = 60;
  int cell = std::min( ( width() - labelW ) / n, ( height() - labelW ) / n );
  if ( cell < 12 )
    cell = 12;
  const QPoint origin( labelW, labelW );
  // Font derives from the widget font so uiScale/theme apply; the family
  // fallback keeps the mono metrics where available.
  QFont cellFont = font();
  cellFont.setFamily( QStringLiteral( "IBM Plex Mono" ) );
  p.setFont( cellFont );

  // Color thresholds match the design.html ArtboardClassify swatches.
  auto colorFor = []( double jm ) -> QColor {
    if ( jm >= 1.9 )
      return QColor( QStringLiteral( "#2da44e" ) );
    if ( jm >= 1.5 )
      return QColor( QStringLiteral( "#a3e635" ) );
    if ( jm >= 1.0 )
      return QColor( QStringLiteral( "#d29922" ) );
    return QColor( QStringLiteral( "#cf222e" ) );
  };

  // Row labels (right-aligned) and rotated column labels.
  const QColor labelPen = palette().color( QPalette::Text );
  for ( int i = 0; i < n; ++i )
  {
    p.setPen( labelPen );
    p.drawText( QRect( 2, origin.y() + i * cell, labelW - 4, cell ),
                Qt::AlignVCenter | Qt::AlignRight, mClasses[i].name );
    p.save();
    p.translate( origin.x() + i * cell + cell / 2, labelW - 2 );
    p.rotate( -45 );
    p.drawText( QRect( -labelW, -8, labelW, 14 ),
                Qt::AlignVCenter | Qt::AlignRight, mClasses[i].name );
    p.restore();
  }

  for ( int r = 0; r < n; ++r )
  {
    for ( int c = 0; c < n; ++c )
    {
      const QRect cellRect( origin.x() + c * cell, origin.y() + r * cell, cell, cell );
      QColor fill;
      QString label;
      if ( r == c )
      {
        fill = QColor( QStringLiteral( "#f1f3f6" ) );
        label = QStringLiteral( "—" );
      }
      else
      {
        const int a = std::min( mClasses[r].id, mClasses[c].id );
        const int b = std::max( mClasses[r].id, mClasses[c].id );
        const double jm = mJm.value( qMakePair( a, b ), -1.0 );
        if ( jm < 0 )
        {
          // No data yet for this pair — render as a near-white placeholder.
          fill = QColor( QStringLiteral( "#fafbfc" ) );
        }
        else
        {
          fill = colorFor( jm );
          label = QString::number( jm, 'f', 2 );
        }
      }
      p.fillRect( cellRect, fill );
      if ( !label.isEmpty() )
      {
        // Fills are fixed swatches. Theme text is unreadable on them: dark
        // ink on the light cells, light ink on the dark red.
        const bool darkRed = fill.red() >= 180 && fill.green() < 80;
        p.setPen( darkRed ? QColor( QStringLiteral( "#f6f8fa" ) )
                          : QColor( QStringLiteral( "#1f2328" ) ) );
        p.drawText( cellRect, Qt::AlignCenter, label );
      }
      p.setPen( QColor( QStringLiteral( "#e6eaef" ) ) );
      p.drawRect( cellRect );
    }
  }
}
