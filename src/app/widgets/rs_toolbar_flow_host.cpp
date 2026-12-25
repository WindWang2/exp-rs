#include "widgets/rs_toolbar_flow_host.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QSettings>
#include <QStyle>
#include <QStyleOption>
#include <QToolBar>

#include <algorithm>

RsToolbarFlowHost::RsToolbarFlowHost( QWidget *parent )
  : QWidget( parent )
{
  setObjectName( QStringLiteral( "rsToolbarFlowHost" ) );
  setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
  setMinimumHeight( 0 );
  m_lastRowHeight = rowHeight();
  setMaximumHeight( kMaxRows * m_lastRowHeight );
  setMouseTracking( true );
}

void RsToolbarFlowHost::setProductToolbars( const QList<QToolBar *> &bars )
{
  // Keep existing width/order when possible.
  QHash<QString, Chip> prev;
  for ( const Chip &c : m_chips )
  {
    if ( c.tb )
      prev.insert( c.tb->objectName(), c );
  }

  // Tear down old frames (keep toolbars).
  for ( Chip &c : m_chips )
  {
    if ( c.tb )
      c.tb->setParent( this );
    if ( c.frame )
    {
      c.frame->hide();
      c.frame->deleteLater();
    }
    c.frame = nullptr;
    c.dragGrip = nullptr;
    c.resizeGrip = nullptr;
  }
  m_chips.clear();

  // m_chips stores chips by value, so any drag/resize pointer into the old
  // storage dangles: drop an in-flight interaction instead of dereferencing it
  // from the (newly allocated) chip list later on.
  m_dragChip = nullptr;
  m_resizeChip = nullptr;
  m_dragging = false;
  m_resizing = false;

  int i = 0;
  for ( QToolBar *tb : bars )
  {
    if ( !tb )
      continue;
    Chip c;
    c.tb = tb;
    c.order = i++;
    c.width = kDefaultBarW;
    if ( prev.contains( tb->objectName() ) )
    {
      c.width = prev.value( tb->objectName() ).width;
      c.order = prev.value( tb->objectName() ).order;
    }
    m_chips.append( c );
  }

  loadSettings();
  ensureChips();
  reflow();
}

void RsToolbarFlowHost::applyVisibility( const QHash<QToolBar *, bool> &wantByBar )
{
  ensureChips();
  // Preserve each toggleViewAction's check state across frame visibility and
  // reflow: QToolBar syncs spontaneous Show/visibility changes into its
  // toggleViewAction, while the flow host's contract is hands-off on actions
  // (restoring via setChecked does not re-hide the toolbar).
  QHash<QAction *, bool> savedToggleStates;
  for ( Chip &c : m_chips )
  {
    if ( c.tb && c.tb->toggleViewAction() )
      savedToggleStates.insert( c.tb->toggleViewAction(),
                                c.tb->toggleViewAction()->isChecked() );
  }
  for ( Chip &c : m_chips )
  {
    if ( !c.tb )
      continue;
    c.visible = wantByBar.value( c.tb, false );
    if ( c.frame )
      c.frame->setVisible( c.visible );
  }
  reflow();
  for ( auto it = savedToggleStates.begin(); it != savedToggleStates.end(); ++it )
    it.key()->setChecked( it.value() );
}

void RsToolbarFlowHost::ensureChips()
{
  for ( Chip &c : m_chips )
  {
    if ( !c.tb || c.frame )
      continue;

    auto *frame = new QWidget( this );
    frame->setObjectName( QStringLiteral( "rsToolbarChip" ) );
    frame->setFixedHeight( rowHeight() );
    frame->setSizePolicy( QSizePolicy::Fixed, QSizePolicy::Fixed );

    auto *lay = new QHBoxLayout( frame );
    lay->setContentsMargins( 0, 0, 0, 0 );
    lay->setSpacing( 0 );

    auto *drag = new QWidget( frame );
    drag->setObjectName( QStringLiteral( "rsToolbarDragGrip" ) );
    drag->setFixedWidth( kGripW );
    drag->setCursor( Qt::SizeAllCursor );
    drag->setToolTip( tr( "Drag to arrange toolbars (place them on the same row or a second row)" ) );
    drag->installEventFilter( this );

    c.tb->setParent( frame, Qt::Widget );
    c.tb->setWindowFlags( Qt::Widget );
    c.tb->setMovable( false );
    c.tb->setFloatable( false );
    c.tb->setAllowedAreas( {} );
    c.tb->setFixedHeight( rowHeight() );
    c.tb->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
    c.tb->setMinimumWidth( 0 );

    auto *resize = new QWidget( frame );
    resize->setObjectName( QStringLiteral( "rsToolbarResizeGrip" ) );
    resize->setFixedWidth( kResizeW );
    resize->setCursor( Qt::SizeHorCursor );
    resize->setToolTip( tr( "Drag to resize the toolbar and reveal more icons" ) );
    resize->installEventFilter( this );

    lay->addWidget( drag );
    lay->addWidget( c.tb, 1 );
    // Shown once at chip creation; thereafter visibility is driven by the
    // chip frame only so toggleViewAction check state is never rewritten.
    c.tb->show();
    lay->addWidget( resize );

    c.frame = frame;
    c.dragGrip = drag;
    c.resizeGrip = resize;
    frame->hide();
  }
}

void RsToolbarFlowHost::loadSettings()
{
  QSettings s;
  for ( Chip &c : m_chips )
  {
    if ( !c.tb )
      continue;
    const QString name = c.tb->objectName();
    if ( name.isEmpty() )
      continue;
    c.width = s.value( QStringLiteral( "mainwindow/toolbarFlow/width/%1" ).arg( name ),
                       kDefaultBarW )
                .toInt();
    c.width = qBound( kMinBarW, c.width, 1600 );
    c.order = s.value( QStringLiteral( "mainwindow/toolbarFlow/order/%1" ).arg( name ), c.order )
                .toInt();
  }
}

void RsToolbarFlowHost::saveSettings() const
{
  QSettings s;
  for ( const Chip &c : m_chips )
  {
    if ( !c.tb )
      continue;
    const QString name = c.tb->objectName();
    if ( name.isEmpty() )
      continue;
    s.setValue( QStringLiteral( "mainwindow/toolbarFlow/width/%1" ).arg( name ), c.width );
    s.setValue( QStringLiteral( "mainwindow/toolbarFlow/order/%1" ).arg( name ), c.order );
  }
}

RsToolbarFlowHost::Chip *RsToolbarFlowHost::chipFor( QToolBar *tb )
{
  for ( Chip &c : m_chips )
  {
    if ( c.tb == tb )
      return &c;
  }
  return nullptr;
}

RsToolbarFlowHost::Chip *RsToolbarFlowHost::chipForFrame( QWidget *frame )
{
  for ( Chip &c : m_chips )
  {
    if ( c.frame == frame || c.dragGrip == frame || c.resizeGrip == frame )
      return &c;
  }
  return nullptr;
}

QList<RsToolbarFlowHost::Chip *> RsToolbarFlowHost::visibleChipsSorted()
{
  QList<Chip *> out;
  for ( Chip &c : m_chips )
  {
    if ( c.visible && c.frame )
      out.append( &c );
  }
  std::sort( out.begin(), out.end(), []( const Chip *a, const Chip *b ) {
    if ( a->order != b->order )
      return a->order < b->order;
    return a->tb->objectName() < b->tb->objectName();
  } );
  return out;
}

void RsToolbarFlowHost::changeEvent( QEvent *event )
{
  QWidget::changeEvent( event );
  // qApp->setFont() sends ApplicationFontChange to every widget, while a
  // stylesheet/direct font change sends FontChange. Widgets with an explicit
  // font only get the former (#1817 follow-up), so handle both — but reflow
  // only when the row height actually changed, deduplicating the pair.
  if ( event && ( event->type() == QEvent::FontChange
                  || event->type() == QEvent::ApplicationFontChange ) )
  {
    const int h = rowHeight();
    if ( h == m_lastRowHeight )
      return;
    m_lastRowHeight = h;
    setMaximumHeight( kMaxRows * h );
    for ( Chip &chip : m_chips )
    {
      if ( chip.frame )
        chip.frame->setFixedHeight( h );
      if ( chip.tb )
        chip.tb->setFixedHeight( h );
    }
    reflow();
  }
}

void RsToolbarFlowHost::reflow()
{
  const QList<Chip *> items = visibleChipsSorted();
  if ( items.isEmpty() )
  {
    m_usedRows = 0;
    setFixedHeight( 0 );
    emit geometryChanged();
    return;
  }

  const int avail = qMax( kMinBarW + kGripW + kResizeW, width() - 2 * kMargin );
  int row = 0;
  int x = kMargin;
  int maxRow = 0;

  for ( Chip *c : items )
  {
    if ( !c || !c->frame )
      continue;

    // Total chip width includes grips.
    const int chipW = qBound( kMinBarW + kGripW + kResizeW, c->width + kGripW + kResizeW, avail );

    // Wrap to next row if needed (max 2 rows).
    if ( x > kMargin && x + chipW > kMargin + avail && row < kMaxRows - 1 )
    {
      ++row;
      x = kMargin;
    }

    // If still overflowing on last row, clamp width so it stays in area.
    int placeW = chipW;
    if ( x + placeW > kMargin + avail )
      placeW = qMax( kMinBarW + kGripW + kResizeW, kMargin + avail - x );

    c->frame->setFixedWidth( placeW );
    c->frame->setGeometry( x, row * rowHeight(), placeW, rowHeight() );
    c->frame->show();
    c->frame->raise();


    x += placeW + kSpacing;
    maxRow = qMax( maxRow, row );
  }

  // Hide non-visible frames.
  for ( Chip &c : m_chips )
  {
    if ( !c.visible && c.frame )
      c.frame->hide();
  }

  m_usedRows = maxRow + 1;
  setFixedHeight( m_usedRows * rowHeight() );
  emit geometryChanged();
}

int RsToolbarFlowHost::insertIndexAt( const QPoint &posInHost ) const
{
  // Order slots are reading-order positions, but the drop target is
  // two-dimensional: y first selects the visual row, x then selects the
  // insertion edge nearest a chip centre on that row. This keeps releases in
  // the spacing between chips (or past the row edge) from falling through to
  // the end of the whole order.
  QList<const Chip *> items;
  for ( const Chip &c : m_chips )
  {
    if ( c.visible && c.frame && ( !m_dragging || &c != m_dragChip ) )
      items.append( &c );
  }
  std::sort( items.begin(), items.end(), []( const Chip *a, const Chip *b ) {
    if ( a->order != b->order )
      return a->order < b->order;
    return a->tb->objectName() < b->tb->objectName();
  } );

  if ( items.isEmpty() )
    return 0;

  const int rowH = qMax( 1, rowHeight() );
  const int targetRow = qBound( 0, posInHost.y() / rowH, kMaxRows - 1 );
  QList<int> rowIndices[kMaxRows];
  for ( int i = 0; i < items.size(); ++i )
  {
    const int itemRow = qBound( 0, items.at( i )->frame->geometry().y() / rowH, kMaxRows - 1 );
    rowIndices[itemRow].append( i );
  }

  const QList<int> &targetRowIndices = rowIndices[targetRow];
  if ( targetRowIndices.isEmpty() )
  {
    // The flow remains adaptive (width still decides whether a second row is
    // needed), but a release in an unoccupied lower row means "after the
    // current row content" rather than an arbitrary hit-test miss.
    return targetRow == 0 ? 0 : items.size();
  }

  for ( const int index : targetRowIndices )
  {
    if ( posInHost.x() < items.at( index )->frame->geometry().center().x() )
      return index;
  }
  return targetRowIndices.last() + 1;
}

void RsToolbarFlowHost::resizeEvent( QResizeEvent *event )
{
  QWidget::resizeEvent( event );
  reflow();
}

void RsToolbarFlowHost::paintEvent( QPaintEvent *event )
{
  QWidget::paintEvent( event );
  // Subtle row separators when two rows are used.
  if ( m_usedRows > 1 )
  {
    QPainter p( this );
    p.setPen( palette().color( QPalette::Mid ) );
    p.drawLine( 0, rowHeight(), width(), rowHeight() );
  }
}

bool RsToolbarFlowHost::eventFilter( QObject *watched, QEvent *event )
{
  auto *w = qobject_cast<QWidget *>( watched );
  if ( !w )
    return QWidget::eventFilter( watched, event );

  Chip *chip = chipForFrame( w );
  if ( !chip )
    return QWidget::eventFilter( watched, event );

  const bool isDrag = ( w == chip->dragGrip );
  const bool isResize = ( w == chip->resizeGrip );

  switch ( event->type() )
  {
    case QEvent::MouseButtonPress:
    {
      auto *me = static_cast<QMouseEvent *>( event );
      if ( me->button() != Qt::LeftButton )
        break;
      if ( isDrag )
      {
        m_dragging = true;
        m_dragChip = chip;
        m_dragPressGlobal = me->globalPosition().toPoint();
        m_dragOffset = chip->frame ? chip->frame->mapFromGlobal( m_dragPressGlobal )
                                   : QPoint( kGripW / 2, rowHeight() / 2 );
        if ( chip->frame )
          chip->frame->raise();
        return true;
      }
      if ( isResize )
      {
        m_resizing = true;
        m_resizeChip = chip;
        m_resizeStartW = chip->width;
        m_resizeStartX = me->globalPosition().toPoint().x();
        return true;
      }
      break;
    }
    case QEvent::MouseMove:
    {
      auto *me = static_cast<QMouseEvent *>( event );
      if ( m_resizing && m_resizeChip && ( me->buttons() & Qt::LeftButton ) )
      {
        const int dx = me->globalPosition().toPoint().x() - m_resizeStartX;
        m_resizeChip->width = qBound( kMinBarW, m_resizeStartW + dx, qMax( kMinBarW, width() - 2 * kMargin ) );
        reflow();
        return true;
      }
      if ( m_dragging && m_dragChip && m_dragChip->frame && ( me->buttons() & Qt::LeftButton ) )
      {
        // Follow the cursor within host bounds while preserving the exact
        // pointer-to-frame offset captured at press (visual feedback only).
        const QPoint local = mapFromGlobal( me->globalPosition().toPoint() );
        int nx = qBound( 0, local.x() - m_dragOffset.x(), qMax( 0, width() - m_dragChip->frame->width() ) );
        int ny = qBound( 0, local.y() - m_dragOffset.y(), qMax( 0, ( kMaxRows - 1 ) * rowHeight() ) );
        // Snap y to row
        ny = ( ny >= rowHeight() / 2 ) ? rowHeight() : 0;
        m_dragChip->frame->move( nx, ny );
        m_dragChip->frame->raise();
        return true;
      }
      break;
    }
    case QEvent::MouseButtonRelease:
    {
      auto *me = static_cast<QMouseEvent *>( event );
      if ( me->button() != Qt::LeftButton )
        break;
      if ( m_resizing )
      {
        m_resizing = false;
        m_resizeChip = nullptr;
        saveSettings();
        reflow();
        return true;
      }
      if ( m_dragging && m_dragChip )
      {
        const QPoint releaseGlobal = me->globalPosition().toPoint();
        const bool draggedFarEnough =
          ( releaseGlobal - m_dragPressGlobal ).manhattanLength() >= QApplication::startDragDistance();
        if ( !draggedFarEnough )
        {
          // A press/release on the grip is a click, not a request to move the
          // chip to the fallback end slot. reflow() also restores any small
          // visual-follow displacement that happened before the release.
          m_dragging = false;
          m_dragChip = nullptr;
          reflow();
          return true;
        }

        const QPoint local = mapFromGlobal( releaseGlobal );
        const int insertAt = insertIndexAt( local );

        // Rebuild order indices among visible chips.
        QList<Chip *> vis = visibleChipsSorted();
        vis.removeAll( m_dragChip );
        const int idx = qBound( 0, insertAt, vis.size() );
        vis.insert( idx, m_dragChip );
        for ( int i = 0; i < vis.size(); ++i )
          vis[i]->order = i;

        // Assign remaining (hidden) orders after visible ones.
        int next = vis.size();
        for ( Chip &c : m_chips )
        {
          if ( !c.visible )
            c.order = next++;
        }

        m_dragging = false;
        m_dragChip = nullptr;
        saveSettings();
        reflow();
        return true;
      }
      break;
    }
    default:
      break;
  }
  return QWidget::eventFilter( watched, event );
}
