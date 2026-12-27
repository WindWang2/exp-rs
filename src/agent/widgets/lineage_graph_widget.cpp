/***************************************************************************
  agent/widgets/lineage_graph_widget.cpp — see the header contract.
 ***************************************************************************/

#include "lineage_graph_widget.h"

#include "agent/spatial_tools/governance_tools.h"
#include "agent/workspace_state.h"
#include "data/data_manager.h"
#include "data/governance/governance_store.h"
#include "data/governance/workspace_service.h"
#include "processing/framework/execution_id.h"
#include "processing/framework/output_catalog.h"
#include "processing/framework/output_retention.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <limits>
#include <map>

namespace sicnu::agent
{

namespace
{

using sicnu::outputs::OutputRecord;

constexpr int kNodeWidth = 168;
constexpr int kNodeHeight = 40;
constexpr int kColumnGap = 72;
constexpr int kRowGap = 14;
constexpr int kMargin = 24;

int columnFor( LineageGraphNode::Kind kind )
{
    switch ( kind )
    {
        case LineageGraphNode::Kind::Input:
            return 0;
        case LineageGraphNode::Kind::Run:
            return 1;
        case LineageGraphNode::Kind::Output:
            return 2;
        case LineageGraphNode::Kind::DownstreamRun:
            return 3;
    }
    return 2;
}

/// Normalizes a provenance taskReference to the Execution wire form
/// ("42" bare or "task-42" — never hand-built).
QString executionWireFor( const QString &taskReference )
{
    if ( taskReference.isEmpty() )
        return {};
    if ( const auto wire = sicnu::processing::ExecutionId::fromWire( taskReference ) )
        return wire->toWire();
    bool ok = false;
    const long taskId = taskReference.toLong( &ok );
    if ( ok && taskId > 0 )
        return sicnu::processing::ExecutionId::fromTaskId( taskId ).toWire();
    return {};
}

} // namespace

LineageGraphData buildLineageGraphData( const sicnu::data::DataManager *dataManager,
                                        const sicnu::workspace::WorkspaceService *workspace,
                                        const QString &executionId,
                                        int maxNodes )
{
    LineageGraphData data;
    if ( maxNodes <= 0 )
        maxNodes = kMaxLineageNodes;
    if ( !workspace || !workspace->isStoreOpen() )
        return data;

    bool truncated = false;
    QVector<OutputRecord> snapshot =
        sicnu::agent::spatial_tools::collectOutputRecords( dataManager, workspace, &truncated );
    sicnu::outputs::ArchiveLedger ledger;
    if ( sicnu::outputs::loadArchiveLedgerNearStore( workspace->storePath().toStdString(), ledger ) &&
         !ledger.entries.empty() )
    {
        const std::vector<OutputRecord> projected = sicnu::outputs::applyArchiveOverlay(
            std::vector<OutputRecord>( snapshot.cbegin(), snapshot.cend() ), ledger );
        snapshot = QVector<OutputRecord>( projected.cbegin(), projected.cend() );
    }

    // Resolve the run: the requested one, or the most recent run.
    QString runId = executionId;
    QVector<OutputRecord> runOutputs;
    if ( runId.isEmpty() )
    {
        // Most recent run: the execution owning the record with the
        // largest completion timestamp (catalog ordering contract).
        long long bestMs = std::numeric_limits<long long>::min();
        QString bestRun;
        for ( const OutputRecord &record : snapshot )
        {
            if ( record.completedAtMs > bestMs )
            {
                bestMs = record.completedAtMs;
                bestRun = QString::fromStdString( record.executionId );
            }
        }
        runId = bestRun;
    }
    for ( const OutputRecord &record : snapshot )
        if ( record.executionId == runId )
            runOutputs.push_back( record );
    if ( runId.isEmpty() || runOutputs.empty() )
    {
        data.note = QObject::tr( "no generated outputs for this selection" );
        return data;
    }
    data.executionId = runId;
    data.totalOutputs = static_cast<int>( runOutputs.size() );

    // Cheap ID lists first (dedup, cycle-safe), materialize within budget.
    QStringList inputIds;
    QStringList downstreamRunIds;
    {
        std::map<QString, bool> seenInput;
        for ( const OutputRecord &record : runOutputs )
        {
            const QString assetId = QString::fromStdString( record.assetId );
            const QVector<QVariantMap> upstream =
                workspace->lineageUpstream( assetId, /*maxDepth=*/1 );
            for ( const QVariantMap &node : upstream )
            {
                const QString id = node.value( QStringLiteral( "assetId" ) ).toString();
                if ( !id.isEmpty() && !seenInput.count( id ) )
                {
                    seenInput.emplace( id, true );
                    inputIds << id;
                }
            }
        }
        std::map<QString, bool> seenRun;
        seenRun.emplace( runId, true );
        for ( const OutputRecord &record : runOutputs )
        {
            const QString assetId = QString::fromStdString( record.assetId );
            const QVector<QVariantMap> downstream =
                workspace->lineageDownstream( assetId, /*maxDepth=*/1 );
            for ( const QVariantMap &node : downstream )
            {
                const QString id = node.value( QStringLiteral( "assetId" ) ).toString();
                if ( id.isEmpty() )
                    continue;
                QString owningRun;
                if ( dataManager )
                {
                    const auto asset = sicnu::data::AssetId::fromString( id );
                    if ( asset )
                    {
                        const std::optional<sicnu::data::DerivationRecord> provenance =
                            dataManager->provenance( *asset );
                        if ( provenance )
                            owningRun = executionWireFor( provenance->taskReference );
                    }
                }
                if ( owningRun.isEmpty() || seenRun.count( owningRun ) )
                    continue;
                seenRun.emplace( owningRun, true );
                downstreamRunIds << owningRun;
            }
        }
    }

    // Budget: run node + inputs + downstream runs first; outputs fold
    // (the foldable class per GOAL) when they would exceed the ceiling.
    int budget = maxNodes - 1; // the run node
    const int inputCount = std::min<int>( inputIds.size(), std::max( 0, budget / 2 ) );
    const int downstreamCount =
        std::min<int>( downstreamRunIds.size(), std::max( 0, budget - inputCount ) );
    int outputBudget = budget - inputCount - downstreamCount;
    if ( outputBudget < 0 )
        outputBudget = 0;
    // The fold summary node itself occupies a slot — folding exists to stay
    // under the ceiling, so the reserve happens BEFORE the fold decision.
    if ( static_cast<int>( runOutputs.size() ) > outputBudget && outputBudget > 0 )
        outputBudget--;

    const int runIndex = data.nodes.size();
    {
        LineageGraphNode runNode;
        runNode.kind = LineageGraphNode::Kind::Run;
        runNode.executionId = runId;
        runNode.label = runId;
        data.nodes.push_back( runNode );
    }

    const int outputFold = std::max( 0, static_cast<int>( runOutputs.size() ) - outputBudget );
    int addedOutputs = 0;
    for ( const OutputRecord &record : runOutputs )
    {
        if ( addedOutputs >= outputBudget )
            break;
        LineageGraphNode node;
        node.kind = LineageGraphNode::Kind::Output;
        node.assetId = QString::fromStdString( record.assetId );
        node.executionId = runId;
        node.label = QString::fromStdString(
            record.displayName.empty() ? record.assetId : record.displayName );
        const int index = data.nodes.size();
        data.nodes.push_back( node );
        data.edges.push_back( { runIndex, index } );
        addedOutputs++;
    }
    // The fold node exists to stay UNDER the ceiling — when the outputs got
    // zero slots (inputs + downstream runs consumed the whole budget), a
    // fold summary would exceed it instead; disclose truncation only.
    if ( outputFold > 0 && outputBudget > 0 )
    {
        LineageGraphNode folded;
        folded.kind = LineageGraphNode::Kind::Output;
        folded.executionId = runId;
        folded.folded = true;
        folded.foldedCount = outputFold;
        folded.label = QObject::tr( "+%1 more outputs" ).arg( outputFold );
        const int index = data.nodes.size();
        data.nodes.push_back( folded );
        data.edges.push_back( { runIndex, index } );
        data.note = QObject::tr( "%1 outputs folded into a summary node (node ceiling %2)." )
                        .arg( outputFold )
                        .arg( maxNodes );
    }

    for ( int i = 0; i < inputCount; ++i )
    {
        LineageGraphNode node;
        node.kind = LineageGraphNode::Kind::Input;
        node.assetId = inputIds.at( i );
        QString label = inputIds.at( i );
        if ( const auto row = workspace->store().assetById( inputIds.at( i ) ) )
            label = row->displayName.isEmpty() ? label : row->displayName;
        node.label = label;
        const int index = data.nodes.size();
        data.nodes.push_back( node );
        data.edges.push_back( { index, runIndex } ); // input → run
    }
    if ( inputIds.size() > inputCount )
        data.note += QObject::tr( " %1 inputs truncated (node ceiling)." )
                         .arg( inputIds.size() - inputCount );
    if ( outputFold > 0 && outputBudget == 0 )
        data.note += QObject::tr( " %1 outputs truncated (node ceiling)." ).arg( outputFold );

    for ( int i = 0; i < downstreamCount; ++i )
    {
        LineageGraphNode node;
        node.kind = LineageGraphNode::Kind::DownstreamRun;
        node.executionId = downstreamRunIds.at( i );
        node.label = downstreamRunIds.at( i );
        const int index = data.nodes.size();
        data.nodes.push_back( node );
        data.edges.push_back( { runIndex, index } ); // run → downstream run
    }
    if ( downstreamRunIds.size() > downstreamCount )
        data.note += QObject::tr( " %1 downstream runs truncated (node ceiling)." )
                         .arg( downstreamRunIds.size() - downstreamCount );

    return data;
}

LineageGraphWidget::LineageGraphWidget( QWidget *parent )
    : QWidget( parent )
{
    setObjectName( QStringLiteral( "LineageGraphWidget" ) );
    setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Expanding );
}

void LineageGraphWidget::setGraph( const LineageGraphData &data )
{
    m_data = data;
    updateGeometry();
    update();
}

void LineageGraphWidget::clear()
{
    m_data = LineageGraphData{};
    updateGeometry();
    update();
}

QVector<QRect> LineageGraphWidget::nodeRects() const
{
    QVector<QRect> rects;
    rects.reserve( m_data.nodes.size() );

    // Column occupancy: nodes stack top-down inside their layer.
    int counts[4] = { 0, 0, 0, 0 };
    for ( const LineageGraphNode &node : m_data.nodes )
        counts[columnFor( node.kind )]++;

    const int columns = 4;
    const int totalWidth =
        kMargin * 2 + columns * kNodeWidth + ( columns - 1 ) * kColumnGap;
    const int rows = *std::max_element( counts, counts + columns );
    const int totalHeight = kMargin * 2 + rows * kNodeHeight +
                            std::max( 0, rows - 1 ) * kRowGap;
    // The layout spreads over the widget's viewport; a scroll area in the
    // host handles overflow. On very narrow widgets, squeeze the gap.
    const int viewportWidth = std::max( width(), totalWidth );
    const int viewportHeight = std::max( height(), totalHeight );

    int next[4] = { 0, 0, 0, 0 };
    for ( const LineageGraphNode &node : m_data.nodes )
    {
        const int column = columnFor( node.kind );
        const int row = next[column]++;
        const int x = kMargin + column * ( kNodeWidth + kColumnGap ) +
                      ( viewportWidth - totalWidth ) / 2;
        const int y = kMargin + row * ( kNodeHeight + kRowGap ) +
                      ( viewportHeight - totalHeight ) / 2;
        rects.push_back( QRect( x, y, kNodeWidth, kNodeHeight ) );
    }
    return rects;
}

void LineageGraphWidget::paintEvent( QPaintEvent *event )
{
    QPainter painter( this );
    painter.setRenderHint( QPainter::Antialiasing );
    const QPalette::ColorRole windowRole = QPalette::Window;
    painter.fillRect( rect(), palette().color( windowRole ) );
    // Palette-neutral: every pen/brush derives from the active theme
    // palette (sibling agent widgets carry no hard-coded colors either —
    // DECISIONS D-4-3), so light and dark themes render correctly by
    // construction.
    const QColor baseText = palette().color( QPalette::WindowText );
    const QColor midMarker = palette().color( QPalette::Mid );
    const QColor buttonBase = palette().color( QPalette::Button );
    const QColor windowBorder = palette().color( QPalette::Window ).lightness() < 128
                                    ? palette().color( QPalette::Light )
                                    : palette().color( QPalette::Dark );
    // At the 2,000-node ceiling the layout stacks far past the viewport —
    // cull everything the dirty rect cannot show instead of stroking 2k
    // beziers per frame.
    const QRect visible = event->rect();

    if ( m_data.nodes.empty() )
    {
        painter.setPen( midMarker );
        painter.drawText( rect(), Qt::AlignCenter,
                          m_data.note.isEmpty() ? tr( "No lineage to display" ) : m_data.note );
        return;
    }

    const QVector<QRect> rects = nodeRects();

    // Edges: cubic bezier, right side of `from` → left side of `to`.
    QPen edgePen( midMarker );
    edgePen.setWidthF( 1.4 );
    painter.setPen( edgePen );
    painter.setBrush( Qt::NoBrush );
    for ( const LineageGraphEdge &edge : m_data.edges )
    {
        if ( edge.fromNode < 0 || edge.toNode < 0 || edge.fromNode >= rects.size() ||
             edge.toNode >= rects.size() )
            continue;
        const QRect &from = rects.at( edge.fromNode );
        const QRect &to = rects.at( edge.toNode );
        if ( !from.intersects( visible ) && !to.intersects( visible ) )
            continue;
        const QPointF start( from.right(), from.center().y() );
        const QPointF end( to.left(), to.center().y() );
        QPainterPath path;
        path.moveTo( start );
        const QPointF ctrl1( ( start.x() + end.x() ) / 2, start.y() );
        const QPointF ctrl2( ( start.x() + end.x() ) / 2, end.y() );
        path.cubicTo( ctrl1, ctrl2, end );
        painter.drawPath( path );
    }

    // Nodes.
    QFont nodeFont = font();
    nodeFont.setPointSizeF( std::max( 8.0, font().pointSizeF() ) );
    painter.setFont( nodeFont );
    for ( int i = 0; i < m_data.nodes.size() && i < rects.size(); ++i )
    {
        const LineageGraphNode &node = m_data.nodes.at( i );
        const QRect &rect = rects.at( i );
        if ( !rect.intersects( visible ) )
            continue;
        painter.setPen( windowBorder );
        painter.setBrush( buttonBase );
        painter.drawRoundedRect( rect, 6, 6 );

        painter.setPen( baseText );
        QRect textRect = rect.adjusted( 8, 4, -8, -4 );
        painter.drawText( textRect, Qt::AlignVCenter | Qt::AlignLeft,
                          painter.fontMetrics().elidedText( node.label, Qt::ElideRight,
                                                            textRect.width() ) );
        painter.setPen( midMarker );
        QString kindLabel;
        switch ( node.kind )
        {
            case LineageGraphNode::Kind::Input:
                kindLabel = tr( "input" );
                break;
            case LineageGraphNode::Kind::Run:
                kindLabel = tr( "run" );
                break;
            case LineageGraphNode::Kind::Output:
                kindLabel = node.folded ? tr( "+%1 folded" ).arg( node.foldedCount )
                                        : tr( "output" );
                break;
            case LineageGraphNode::Kind::DownstreamRun:
                kindLabel = tr( "downstream run" );
                break;
        }
        painter.drawText( textRect, Qt::AlignBottom | Qt::AlignRight, kindLabel );
    }

    // Folding disclosure at the bottom.
    if ( !m_data.note.isEmpty() )
    {
        painter.setPen( midMarker );
        painter.drawText( QRect( 0, height() - kMargin, width(), kMargin ),
                          Qt::AlignHCenter | Qt::AlignVCenter, m_data.note );
    }
}

void LineageGraphWidget::mousePressEvent( QMouseEvent *event )
{
    const QVector<QRect> rects = nodeRects();
    const QPoint pos = event->pos();
    for ( int i = 0; i < m_data.nodes.size() && i < rects.size(); ++i )
    {
        if ( rects.at( i ).contains( pos ) )
        {
            const LineageGraphNode &node = m_data.nodes.at( i );
            emit nodeActivated( static_cast<int>( node.kind ), node.executionId, node.assetId );
            return;
        }
    }
    QWidget::mousePressEvent( event );
}

QSize LineageGraphWidget::sizeHint() const
{
    return QSize( 900, 560 );
}

} // namespace sicnu::agent
