#include "pipeline_scene.h"
#include "workflow_definition.h"

#include <QDebug>
#include <QGraphicsSceneMouseEvent>
#include <QPainter>
#include <QVarLengthArray>
#include <cmath>
#include <algorithm>

namespace sicnu::workflow::gui {

PipelineScene::PipelineScene( QObject *parent )
  : QGraphicsScene( parent )
{
  setSceneRect( -2000, -2000, 4000, 4000 );
}

PipelineScene::~PipelineScene()
{
  // QGraphicsScene::clear() deletes items in insertion order; nodes (and their
  // child ports) would be destroyed before connections, whose destructor
  // unregisters itself from its (then-freed) ports. Tear connections down
  // first so no port vector is touched after its owner is gone.
  for ( PipelineConnectionItem *conn : mConnections )
    delete conn;
  mConnections.clear();
  if ( mTempConnection )
  {
    delete mTempConnection;
    mTempConnection = nullptr;
  }
}

void PipelineScene::notifyWorkflowChanged()
{
  if ( !mBulkUpdating )
  {
    emit workflowChanged();
  }
}

void PipelineScene::cancelTempConnection()
{
  if ( mTempConnection )
  {
    removeItem( mTempConnection );
    delete mTempConnection;
    mTempConnection = nullptr;
    mDragSourcePort = nullptr;
  }
}

PipelineNodeItem *PipelineScene::addNode( const StepDef &stepDef )
{
  if ( findNode( QString::fromStdString( stepDef.id ) ) )
    return nullptr;

  auto *node = new PipelineNodeItem( stepDef );
  addItem( node );
  mNodes[stepDef.id] = node;

  connect( node, &PipelineNodeItem::positionChanged, this, &PipelineScene::onNodePositionChanged );
  connect( node, &PipelineNodeItem::nodeDoubleClicked, this, [this]( PipelineNodeItem *n ) {
    emit nodeDoubleClicked( n->stepId() );
  } );

  // Default input/output ports based on operator/kind if none provided
  if ( stepDef.inputs.empty() )
  {
    node->addInputPort( "input", "Raster" );
  }
  else
  {
    for ( const auto &conn : stepDef.inputs )
    {
      QString toPortName = QString::fromStdString( conn.toPort.empty() ? "input" : conn.toPort );
      if ( !node->findInputPort( toPortName ) )
      {
        node->addInputPort( toPortName, "Raster" );
      }
    }
  }

  QString outPortName = QString::fromStdString( stepDef.artifactOnSuccess.empty() ? "output" : stepDef.artifactOnSuccess );
  auto *outPort = node->addOutputPort( outPortName, "Raster" );

  connect( outPort, &PipelinePortItem::connectionDragStarted, this, &PipelineScene::onPortDragStarted );
  connect( outPort, &PipelinePortItem::addToMapToggled, this, [this, stepDef]( PipelinePortItem *p, bool enabled ) {
    emit portAddToMapToggled( QString::fromStdString( stepDef.id ), p->portName(), enabled );
  } );

  for ( auto *inPort : node->inputPorts() )
  {
    connect( inPort, &PipelinePortItem::connectionDragStarted, this, &PipelineScene::onPortDragStarted );
  }

  notifyWorkflowChanged();
  return node;
}

PipelineNodeItem *PipelineScene::findNode( const QString &stepId ) const
{
  auto it = mNodes.find( stepId.toStdString() );
  if ( it != mNodes.end() )
    return it->second;
  return nullptr;
}

bool PipelineScene::removeNode( const QString &stepId )
{
  auto *node = findNode( stepId );
  if ( !node )
    return false;

  // An in-flight connection drag owns a temp item that is registered on the
  // drag source port only. Drop it before touching that port's connection
  // list, otherwise the temp item outlives its port and the next mouse move
  // dereferences freed scene geometry.
  cancelTempConnection();

  // Delete only connections incident to this node directly from its ports (O(deg(v)))
  std::vector<PipelineConnectionItem *> toDelete;
  for ( auto *inPort : node->inputPorts() )
  {
    if ( inPort )
    {
      for ( auto *conn : inPort->connections() )
      {
        if ( conn )
          toDelete.push_back( conn );
      }
    }
  }
  for ( auto *outPort : node->outputPorts() )
  {
    if ( outPort )
    {
      for ( auto *conn : outPort->connections() )
      {
        if ( conn )
          toDelete.push_back( conn );
      }
    }
  }

  // Deduplicate in case of multi-referenced edges
  std::sort( toDelete.begin(), toDelete.end() );
  toDelete.erase( std::unique( toDelete.begin(), toDelete.end() ), toDelete.end() );

  for ( auto *conn : toDelete )
  {
    removeConnection( conn );
  }

  mNodes.erase( stepId.toStdString() );
  removeItem( node );
  delete node;

  notifyWorkflowChanged();
  return true;
}

PipelineConnectionItem *PipelineScene::addConnection( const QString &fromStepId,
                                                        const QString &fromPort,
                                                        const QString &toStepId,
                                                        const QString &toPort )
{
  if ( fromStepId == toStepId )
    return nullptr;

  auto *srcNode = findNode( fromStepId );
  auto *dstNode = findNode( toStepId );
  if ( !srcNode || !dstNode )
    return nullptr;

  // No silent port fallback: wiring a connection onto the FIRST output or
  // the catch-all "input" when the document names a port the node does not
  // have quietly redraws the user's graph into a different pipeline (and the
  // export then serializes the rewired version as if nothing happened). An
  // unknown port refuses the connection; the load path counts and reports
  // the refusal instead.
  auto *srcPort = srcNode->findOutputPort( fromPort );
  auto *dstPort = dstNode->findInputPort( toPort );

  if ( !srcPort || !dstPort )
    return nullptr;

  // Prevent duplicate connections between the same pair of ports
  for ( auto *existing : dstPort->connections() )
  {
    if ( existing && existing->sourcePort() == srcPort )
    {
      return existing;
    }
  }

  auto *conn = new PipelineConnectionItem( srcPort, dstPort );
  addItem( conn );
  mConnections.insert( conn );

  emit connectionCreated( fromStepId, srcPort->portName(), toStepId, dstPort->portName() );
  notifyWorkflowChanged();
  return conn;
}

bool PipelineScene::removeConnection( PipelineConnectionItem *conn )
{
  if ( !conn )
    return false;

  auto it = mConnections.find( conn );
  if ( it == mConnections.end() )
    return false;

  QString fromStep = conn->sourcePort() ? conn->sourcePort()->nodeItem()->stepId() : "";
  QString fromPort = conn->sourcePort() ? conn->sourcePort()->portName() : "";
  QString toStep = conn->targetPort() ? conn->targetPort()->nodeItem()->stepId() : "";
  QString toPort = conn->targetPort() ? conn->targetPort()->portName() : "";

  mConnections.erase( it );
  removeItem( conn );
  delete conn;

  emit connectionRemoved( fromStep, fromPort, toStep, toPort );
  notifyWorkflowChanged();
  return true;
}

void PipelineScene::clearWorkflow()
{
  cancelTempConnection();

  for ( auto *conn : mConnections )
  {
    removeItem( conn );
    delete conn;
  }
  mConnections.clear();

  for ( const auto &[id, node] : mNodes )
  {
    removeItem( node );
    delete node;
  }
  mNodes.clear();

  // swarm-review APP-R-1: a cleared canvas has no backing definition left, so
  // drop the export backfill source with it (stale params must not leak into
  // a freshly built workflow that happens to reuse step ids).
  mLastLoadedDef = WorkflowDefinition{};

  notifyWorkflowChanged();
}

void PipelineScene::loadWorkflowDefinition( const WorkflowDefinition &def )
{
  mBulkUpdating = true;
  clearWorkflow();

  // swarm-review APP-R-1: keep the loaded document as the source of truth for
  // the fields node items cannot represent (params / gates / resource estimate
  // / verification policy). Set AFTER clearWorkflow() — its reset must not
  // drop the document being loaded.
  mLastLoadedDef = def;

  for ( const auto &stepDef : def.steps )
  {
    auto *node = addNode( stepDef );
    if ( node )
    {
      for ( const auto &[pName, enabled] : stepDef.uiMeta.portAddToMap )
      {
        auto *outPort = node->findOutputPort( QString::fromStdString( pName ) );
        if ( outPort )
        {
          outPort->setAddToMap( enabled );
        }
      }
    }
  }

  int droppedConnections = 0;
  for ( const auto &stepDef : def.steps )
  {
    for ( const auto &conn : stepDef.inputs )
    {
      if ( !conn.fromStepId.empty() )
      {
        auto *created = addConnection( QString::fromStdString( conn.fromStepId ),
                       QString::fromStdString( conn.fromPort ),
                       QString::fromStdString( stepDef.id ),
                       QString::fromStdString( conn.toPort ) );
        if ( !created )
        {
          // A refused connection (dangling step, self-loop, unknown port)
          // must be VISIBLE: the canvas used to drop it silently, so the
          // exported document no longer matched the file the user opened.
          ++droppedConnections;
          qWarning() << "PipelineScene: dropped connection" << QString::fromStdString( conn.fromStepId )
                     << QString::fromStdString( conn.fromPort ) << "->"
                     << QString::fromStdString( stepDef.id )
                     << QString::fromStdString( conn.toPort )
                     << "(dangling, self-loop or unknown port)";
        }
      }
    }
  }
  if ( droppedConnections > 0 )
    qWarning() << "PipelineScene: load dropped" << droppedConnections
               << "connection(s) — the canvas does NOT match the document; "
                  "run Check (workflow:preflight) for the typed issue list";

  mBulkUpdating = false;
  emit workflowChanged();
}

WorkflowDefinition PipelineScene::exportWorkflowDefinition( const WorkflowDefinition &baseDef ) const
{
  WorkflowDefinition outDef = baseDef;
  outDef.steps.clear();

  // swarm-review APP-R-1: backfill the invisible step fields from the last
  // loaded definition. PipelineNodeItem holds only the visible projection
  // (id/title/operator/kind/ports/position), so rebuilding StepDefs from an
  // empty base silently dropped params, gates, resourceEstimateMb and
  // verificationPolicy — reopening the exported workflow reverted every step
  // to operator defaults (a silent scientific error). Same document-as-truth
  // discipline as src/app/pipeline/pipeline_canvas_widget.cpp.
  std::unordered_map<std::string, const StepDef *> loadedSteps;
  for ( const auto &step : mLastLoadedDef.steps )
    loadedSteps.emplace( step.id, &step );

  for ( const auto &[id, node] : mNodes )
  {
    StepDef step;
    step.id = node->stepId().toStdString();
    step.title = node->title().toStdString();
    step.operatorId = node->operatorId().toStdString();
    step.kind = node->stepKind();

    step.uiMeta.x = node->pos().x();
    step.uiMeta.y = node->pos().y();

    for ( const auto *outPort : node->outputPorts() )
    {
      if ( outPort && outPort->addToMap() )
      {
        step.uiMeta.portAddToMap[outPort->portName().toStdString()] = true;
      }
    }

    if ( !node->outputPorts().empty() )
    {
      step.artifactOnSuccess = node->outputPorts().front()->portName().toStdString();
    }

    if ( auto it = loadedSteps.find( step.id ); it != loadedSteps.end() )
    {
      const StepDef &loaded = *it->second;
      step.gates = loaded.gates;
      step.params = loaded.params;
      step.resourceEstimateMb = loaded.resourceEstimateMb;
      step.verificationPolicy = loaded.verificationPolicy;
    }

    // Collect incoming connections directly from node input ports in O(V + E)
    for ( const auto *inPort : node->inputPorts() )
    {
      if ( !inPort )
        continue;
      for ( const auto *conn : inPort->connections() )
      {
        if ( conn && conn->sourcePort() && conn->sourcePort()->nodeItem() )
        {
          StepConnection inConn;
          inConn.fromStepId = conn->sourcePort()->nodeItem()->stepId().toStdString();
          inConn.fromPort = conn->sourcePort()->portName().toStdString();
          inConn.toPort = inPort->portName().toStdString();
          step.inputs.push_back( inConn );
        }
      }
    }

    outDef.steps.push_back( step );
  }

  // mNodes is an unordered_map — emit steps in a stable id order so the same
  // graph always serializes identically (undo-history equality checks and
  // saved-file diffs both depend on it; execution order is derived from the
  // graph topology, not from this array).
  std::sort( outDef.steps.begin(), outDef.steps.end(),
             []( const StepDef &a, const StepDef &b ) { return a.id < b.id; } );

  return outDef;
}

void PipelineScene::onPortDragStarted( PipelinePortItem *port, const QPointF &scenePos )
{
  if ( !port || !port->isOutput() )
    return;

  // A second drag starting while one is still in flight used to overwrite
  // mTempConnection outright — the orphaned temp item leaked on the scene
  // (and kept dangling port pointers alive). Cancel the in-flight drag first.
  cancelTempConnection();

  mDragSourcePort = port;
  mTempConnection = new PipelineConnectionItem( port );
  mTempConnection->setTempEndPoint( scenePos );
  addItem( mTempConnection );
}

void PipelineScene::onNodePositionChanged( PipelineNodeItem *node, const QPointF &newPos )
{
  if ( node )
  {
    emit nodePositionChanged( node->stepId(), newPos.x(), newPos.y() );
  }
}

void PipelineScene::mouseMoveEvent( QGraphicsSceneMouseEvent *event )
{
  if ( mTempConnection && mDragSourcePort )
  {
    mTempConnection->setTempEndPoint( event->scenePos() );
    event->accept();
    return;
  }
  QGraphicsScene::mouseMoveEvent( event );
}

void PipelineScene::mouseReleaseEvent( QGraphicsSceneMouseEvent *event )
{
  if ( mTempConnection && mDragSourcePort )
  {
    QGraphicsItem *targetItem = itemAt( event->scenePos(), QTransform() );
    PipelinePortItem *targetPort = dynamic_cast<PipelinePortItem *>( targetItem );

    if ( targetPort && targetPort->isInput() && targetPort->nodeItem() != mDragSourcePort->nodeItem() )
    {
      std::string srcType = mDragSourcePort->portType().toStdString();
      std::string dstType = targetPort->portType().toStdString();

      bool alreadyConnected = false;
      for ( auto *existing : targetPort->connections() )
      {
        if ( existing && existing->sourcePort() == mDragSourcePort )
        {
          alreadyConnected = true;
          break;
        }
      }

      if ( !alreadyConnected && validatePortConnection( srcType, dstType ) )
      {
        mTempConnection->setTargetPort( targetPort );
        mConnections.insert( mTempConnection );

        emit connectionCreated( mDragSourcePort->nodeItem()->stepId(),
                                mDragSourcePort->portName(),
                                targetPort->nodeItem()->stepId(),
                                targetPort->portName() );
        notifyWorkflowChanged();

        mTempConnection = nullptr;
        mDragSourcePort = nullptr;
        event->accept();
        return;
      }
    }

    // Invalid connection or dropped in empty space -> cancel temp connection
    cancelTempConnection();
    event->accept();
    return;
  }
  QGraphicsScene::mouseReleaseEvent( event );
}

void PipelineScene::drawBackground( QPainter *painter, const QRectF &rect )
{
  static const QColor bgColor( "#0f172a" ); // Deep slate background
  static const QPen minorPen( QColor( 255, 255, 255, 12 ), 1.0 );
  static const QPen majorPen( QColor( 255, 255, 255, 28 ), 1.0 );

  painter->fillRect( rect, bgColor );

  constexpr qreal gridStep = 25.0;
  const qreal left = std::floor( rect.left() / gridStep ) * gridStep;
  const qreal top = std::floor( rect.top() / gridStep ) * gridStep;

  QVarLengthArray<QLineF, 128> minorLines;
  QVarLengthArray<QLineF, 32> majorLines;

  for ( qreal x = left; x < rect.right(); x += gridStep )
  {
    int ix = static_cast<int>( std::round( x ) );
    QLineF line( x, rect.top(), x, rect.bottom() );
    if ( ix % 100 == 0 )
      majorLines.append( line );
    else
      minorLines.append( line );
  }

  for ( qreal y = top; y < rect.bottom(); y += gridStep )
  {
    int iy = static_cast<int>( std::round( y ) );
    QLineF line( rect.left(), y, rect.right(), y );
    if ( iy % 100 == 0 )
      majorLines.append( line );
    else
      minorLines.append( line );
  }

  if ( !minorLines.isEmpty() )
  {
    painter->setPen( minorPen );
    painter->drawLines( minorLines.data(), minorLines.size() );
  }
  if ( !majorLines.isEmpty() )
  {
    painter->setPen( majorPen );
    painter->drawLines( majorLines.data(), majorLines.size() );
  }

  // Draw empty state watermark placeholder when scene has 0 nodes
  if ( mNodes.empty() )
  {
    painter->setPen( QColor( 148, 163, 184, 110 ) );
    painter->setFont( QFont( QStringLiteral( "IBM Plex Sans" ), 12, QFont::DemiBold ) );
    QRectF hintRect( -250, -50, 500, 100 );
    painter->drawText( hintRect, Qt::AlignCenter, tr( "The workflow canvas is empty\nPick a preset template on the right or build a pipeline with the toolbar" ) );
  }
}

} // namespace sicnu::workflow::gui
