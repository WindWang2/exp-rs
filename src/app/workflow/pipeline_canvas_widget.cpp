// src/app/workflow/pipeline_canvas_widget.cpp
#include "pipeline_canvas_widget.h"

#include <QContextMenuEvent>
#include <QGraphicsItem>
#include <QMouseEvent>
#include <QScrollBar>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

namespace sicnu::workflow::gui {

PipelineCanvasWidget::PipelineCanvasWidget( QWidget *parent )
  : QGraphicsView( parent )
  , mScene( new PipelineScene( this ) )
{
  setScene( mScene );
  setRenderHint( QPainter::Antialiasing, true );
  setRenderHint( QPainter::SmoothPixmapTransform, true );
  setViewportUpdateMode( QGraphicsView::SmartViewportUpdate );

  setHorizontalScrollBarPolicy( Qt::ScrollBarAsNeeded );
  setVerticalScrollBarPolicy( Qt::ScrollBarAsNeeded );
  setTransformationAnchor( QGraphicsView::AnchorUnderMouse );
  setResizeAnchor( QGraphicsView::AnchorUnderMouse );
  setDragMode( QGraphicsView::RubberBandDrag );

  connect( mScene, &PipelineScene::workflowChanged, this, &PipelineCanvasWidget::workflowChanged );
  // R28-T04 (WP05): the node→form seam. nodeSelected was connected by the
  // session controller since Workbench 10.0 but never EMITTED by this
  // widget — the seam was dead code. Double-click forwards directly; a
  // single-node selection (what a mouse click produces) forwards too.
  connect( mScene, &PipelineScene::nodeDoubleClicked, this, &PipelineCanvasWidget::nodeSelected );
  connect( mScene, &QGraphicsScene::selectionChanged, this, [this]() {
    const QList<QGraphicsItem *> selected = mScene->selectedItems();
    if ( selected.size() != 1 )
      return;
    auto *node = dynamic_cast<PipelineNodeItem *>( selected.first() );
    if ( node )
      emit nodeSelected( node->stepId() );
  } );
}

void PipelineCanvasWidget::loadWorkflowDefinition( const WorkflowDefinition &def )
{
  mScene->loadWorkflowDefinition( def );
  zoomToFit();
}

WorkflowDefinition PipelineCanvasWidget::exportWorkflowDefinition( const WorkflowDefinition &baseDef ) const
{
  return mScene->exportWorkflowDefinition( baseDef );
}

void PipelineCanvasWidget::updateStepStatus( const QString &stepId, const QString &statusStr )
{
  auto *node = mScene->findNode( stepId );
  if ( node )
  {
    node->setStatusFromString( statusStr );
  }
}

void PipelineCanvasWidget::zoomIn()
{
  if ( mZoomFactor < MAX_ZOOM )
  {
    // Clamp the RESULTING factor, not the pre-step one: checking before the
    // multiply let mZoomFactor overshoot MAX_ZOOM by up to one whole 15%
    // step (the applied scale and the bookkeeping then disagreed with the
    // published bounds).
    const double next = std::min( mZoomFactor * 1.15, MAX_ZOOM );
    const double step = next / mZoomFactor;
    scale( step, step );
    mZoomFactor = next;
  }
}

void PipelineCanvasWidget::zoomOut()
{
  if ( mZoomFactor > MIN_ZOOM )
  {
    const double next = std::max( mZoomFactor / 1.15, MIN_ZOOM );
    const double step = next / mZoomFactor;
    scale( step, step );
    mZoomFactor = next;
  }
}

void PipelineCanvasWidget::resetZoom()
{
  resetTransform();
  mZoomFactor = 1.0;
}

void PipelineCanvasWidget::zoomToFit()
{
  QRectF bounds = mScene->itemsBoundingRect();
  if ( !bounds.isEmpty() )
  {
    bounds.adjust( -50, -50, 50, 50 );
    fitInView( bounds, Qt::KeepAspectRatio );
    mZoomFactor = transform().m11();
  }
}

void PipelineCanvasWidget::deleteSelected()
{
  auto selected = mScene->selectedItems();
  std::vector<PipelineConnectionItem *> connsToDelete;
  std::vector<PipelineNodeItem *> nodesToDelete;

  for ( auto *item : selected )
  {
    if ( auto *conn = dynamic_cast<PipelineConnectionItem *>( item ) )
    {
      connsToDelete.push_back( conn );
    }
    else if ( auto *node = dynamic_cast<PipelineNodeItem *>( item ) )
    {
      nodesToDelete.push_back( node );
    }
  }

  if ( connsToDelete.empty() && nodesToDelete.empty() )
    return;

  mScene->beginBulkUpdate();
  for ( auto *conn : connsToDelete )
  {
    mScene->removeConnection( conn );
  }

  for ( auto *node : nodesToDelete )
  {
    mScene->removeNode( node->stepId() );
  }
  mScene->endBulkUpdate();
}

void PipelineCanvasWidget::keyPressEvent( QKeyEvent *event )
{
  if ( event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace )
  {
    deleteSelected();
    event->accept();
    return;
  }
  if ( ( event->modifiers() & Qt::ControlModifier ) && event->key() == Qt::Key_A )
  {
    for ( auto *item : mScene->items() )
    {
      item->setSelected( true );
    }
    event->accept();
    return;
  }
  if ( event->key() == Qt::Key_Escape )
  {
    mScene->cancelTempConnection();
    mScene->clearSelection();
    event->accept();
    return;
  }

  QGraphicsView::keyPressEvent( event );
}

void PipelineCanvasWidget::wheelEvent( QWheelEvent *event )
{
  if ( event->modifiers() & Qt::ControlModifier )
  {
    if ( event->angleDelta().y() > 0 )
      zoomIn();
    else
      zoomOut();
    event->accept();
  }
  else
  {
    QGraphicsView::wheelEvent( event );
  }
}

void PipelineCanvasWidget::mousePressEvent( QMouseEvent *event )
{
  if ( event->button() == Qt::MiddleButton || ( event->button() == Qt::LeftButton && event->modifiers() & Qt::AltModifier ) )
  {
    mIsPanning = true;
    mPanStartPos = event->pos();
    setCursor( Qt::ClosedHandCursor );
    event->accept();
    return;
  }
  QGraphicsView::mousePressEvent( event );
}

void PipelineCanvasWidget::mouseMoveEvent( QMouseEvent *event )
{
  if ( mIsPanning )
  {
    QPoint delta = event->pos() - mPanStartPos;
    mPanStartPos = event->pos();
    horizontalScrollBar()->setValue( horizontalScrollBar()->value() - delta.x() );
    verticalScrollBar()->setValue( verticalScrollBar()->value() - delta.y() );
    event->accept();
    return;
  }
  QGraphicsView::mouseMoveEvent( event );
}

void PipelineCanvasWidget::mouseReleaseEvent( QMouseEvent *event )
{
  if ( mIsPanning && ( event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton ) )
  {
    mIsPanning = false;
    setCursor( Qt::ArrowCursor );
    event->accept();
    return;
  }
  QGraphicsView::mouseReleaseEvent( event );
}

void PipelineCanvasWidget::contextMenuEvent( QContextMenuEvent *event )
{
  QPointF scenePos = mapToScene( event->pos() );
  QGraphicsItem *item = mScene->itemAt( scenePos, QTransform() );

  PipelineNodeItem *node = dynamic_cast<PipelineNodeItem *>( item );
  if ( !node && item && item->parentItem() )
  {
    node = dynamic_cast<PipelineNodeItem *>( item->parentItem() );
  }

  PipelineConnectionItem *conn = dynamic_cast<PipelineConnectionItem *>( item );

  QMenu menu( this );
  if ( node )
  {
    QString stepId = node->stepId();
    QAction *runUpToAct = menu.addAction( QIcon::fromTheme( QStringLiteral( "media-playback-start" ), QIcon( QStringLiteral( ":/icons/media-playback-start" ) ) ), tr( "Run up to node '%1'" ).arg( node->title() ) );
    QAction *viewLogsAct = menu.addAction( QIcon::fromTheme( QStringLiteral( "text-x-generic" ), QIcon( QStringLiteral( ":/icons/text-x-generic" ) ) ), tr( "View Live Execution Log" ) );
    menu.addSeparator();
    QAction *deleteNodeAct = menu.addAction( QIcon::fromTheme( QStringLiteral( "edit-delete" ), QIcon( QStringLiteral( ":/icons/edit-delete" ) ) ), tr( "Delete Node" ) );

    QAction *selectedAct = menu.exec( event->globalPos() );
    if ( selectedAct == runUpToAct )
    {
      emit runUpToNodeRequested( stepId );
    }
    else if ( selectedAct == viewLogsAct )
    {
      emit viewNodeLogsRequested( stepId );
    }
    else if ( selectedAct == deleteNodeAct )
    {
      mScene->removeNode( stepId );
    }
  }
  else if ( conn )
  {
    QAction *deleteConnAct = menu.addAction( QIcon::fromTheme( QStringLiteral( "edit-delete" ), QIcon( QStringLiteral( ":/icons/edit-delete" ) ) ), tr( "Delete Link" ) );
    QAction *selectedAct = menu.exec( event->globalPos() );
    if ( selectedAct == deleteConnAct )
    {
      mScene->removeConnection( conn );
    }
  }
  else
  {
    QAction *zoomFitAct = menu.addAction( QIcon::fromTheme( QStringLiteral( "zoom-fit-best" ), QIcon( QStringLiteral( ":/icons/zoom-fit-best" ) ) ), tr( "Fit in Window" ) );
    QAction *resetZoomAct = menu.addAction( QIcon::fromTheme( QStringLiteral( "zoom-original" ), QIcon( QStringLiteral( ":/icons/zoom-original" ) ) ), tr( "100% View" ) );

    QAction *selectedAct = menu.exec( event->globalPos() );
    if ( selectedAct == zoomFitAct )
    {
      zoomToFit();
    }
    else if ( selectedAct == resetZoomAct )
    {
      resetZoom();
    }
  }
}

} // namespace sicnu::workflow::gui
