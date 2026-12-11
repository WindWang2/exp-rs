// src/workflow/workflow_dag_analyzer.cpp — Kahn tiers + DFS 3-color cycle path (D17)
#include "workflow/workflow_dag_analyzer.h"

#include <QHash>

#include <algorithm>
#include <functional>

namespace sicnu::workflow {
namespace {

QHash<QString, QVector<QString>> adjacency( const WorkflowDocument &def )
{
    QHash<QString, QVector<QString>> successors;
    for ( const NodeFact &node : def.nodes )
        successors.insert( node.nodeId, {} );
    for ( const EdgeFact &edge : def.edges )
    {
        // analyzeDag is a pure graph pass: it never invents nodes, and an
        // edge naming a ghost node would be a semantics error already
        // reported by WorkflowIR::validateSemantics.
        if ( successors.contains( edge.sourceNodeId ) && successors.contains( edge.targetNodeId ) )
            successors[edge.sourceNodeId].append( edge.targetNodeId );
    }
    // Deterministic traversal regardless of document edge order.
    for ( auto it = successors.begin(); it != successors.end(); ++it )
        std::sort( it->begin(), it->end() );
    return successors;
}

} // namespace

bool WorkflowDagAnalyzer::detectCycleDFS( const WorkflowDocument &def, QVector<QString> &outCyclePath )
{
    outCyclePath.clear();
    const QHash<QString, QVector<QString>> successors = adjacency( def );

    enum class Color : unsigned char
    {
        White,
        Gray,
        Black
    };
    QHash<QString, Color> color;
    for ( auto it = successors.cbegin(); it != successors.cend(); ++it )
        color.insert( it.key(), Color::White );

    // Iterative DFS with one-child-at-a-time frames (recursion depth on
    // hostile graphs is a caller problem, not a stack-overflow one). The old
    // form pushed ALL white children at once and then skipped children that
    // were already "on stack", so sibling edges (a->b, a->c, b<->c) were
    // never explored and a real cycle was reported as acyclic.
    struct Frame
    {
        QString node;
        int nextChild = 0;
    };
    QVector<Frame> stack;

    for ( const NodeFact &node : def.nodes )
    {
        if ( color[node.nodeId] != Color::White )
            continue;
        color[node.nodeId] = Color::Gray;
        stack.append( Frame{ node.nodeId, 0 } );

        while ( !stack.isEmpty() )
        {
            Frame &frame = stack.last();
            const QVector<QString> &next = successors[frame.node];
            if ( frame.nextChild < next.size() )
            {
                const QString child = next[frame.nextChild++];
                if ( color[child] == Color::Gray )
                {
                    // Back edge: the child is an ancestor still on the frame
                    // stack. Extract the ancestor chain child..current.
                    outCyclePath.clear();
                    int start = -1;
                    for ( int i = 0; i < stack.size(); ++i )
                        if ( stack[i].node == child )
                        {
                            start = i;
                            break;
                        }
                    if ( start < 0 )
                        start = 0;
                    for ( int i = start; i < stack.size(); ++i )
                        outCyclePath.append( stack[i].node );
                    outCyclePath.append( child );
                    return false;
                }
                if ( color[child] == Color::White )
                {
                    color[child] = Color::Gray;
                    stack.append( Frame{ child, 0 } );
                }
            }
            else
            {
                color[frame.node] = Color::Black;
                stack.removeLast();
            }
        }
    }
    return true;
}

QVector<ConcurrencyTier> WorkflowDagAnalyzer::computeConcurrencyTiers( const WorkflowDocument &def )
{
    const QHash<QString, QVector<QString>> successors = adjacency( def );

    QHash<QString, int> inDegree;
    QVector<QString> frontier;
    for ( auto it = successors.cbegin(); it != successors.cend(); ++it )
        inDegree.insert( it.key(), 0 );
    for ( const EdgeFact &edge : def.edges )
        if ( inDegree.contains( edge.targetNodeId ) && inDegree.contains( edge.sourceNodeId ) )
            inDegree[edge.targetNodeId]++;
    for ( auto it = inDegree.cbegin(); it != inDegree.cend(); ++it )
        if ( it.value() == 0 )
            frontier.append( it.key() );
    std::sort( frontier.begin(), frontier.end() );

    QVector<ConcurrencyTier> tiers;
    int processed = 0;
    while ( !frontier.isEmpty() )
    {
        ConcurrencyTier tier;
        tier.tierIndex = tiers.size();
        tier.nodeIds = frontier;
        std::sort( tier.nodeIds.begin(), tier.nodeIds.end() );
        processed += tier.nodeIds.size();

        QVector<QString> next;
        for ( const QString &node : frontier )
            for ( const QString &succ : successors[node] )
                if ( --inDegree[succ] == 0 )
                    next.append( succ );
        std::sort( next.begin(), next.end() );
        // Duplicates cannot occur: a node reaches zero once.
        frontier = next;
        tiers.append( tier );
    }

    // Cyclic residue: tiers only valid for DAGs.
    if ( processed != def.nodes.size() )
        return {};
    return tiers;
}

int WorkflowDagAnalyzer::calculateMaxParallelism( const QVector<ConcurrencyTier> &tiers )
{
    qsizetype widest = 0;
    for ( const ConcurrencyTier &tier : tiers )
        widest = std::max( widest, tier.nodeIds.size() );
    return static_cast<int>( widest );
}

DagAnalysisResult WorkflowDagAnalyzer::analyzeDag( const WorkflowDocument &def )
{
    DagAnalysisResult result;

    QVector<QString> cyclePath;
    result.isAcyclic = detectCycleDFS( def, cyclePath );
    if ( !result.isAcyclic )
    {
        result.cyclePath = cyclePath;
        QStringList loop = QStringList( cyclePath.cbegin(), cyclePath.cend() );
        result.errorMessage = QStringLiteral( "workflow graph is not a DAG: cycle %1" ).arg( loop.join( QStringLiteral( " -> " ) ) );
        return result;
    }

    result.executionTiers = computeConcurrencyTiers( def );
    for ( const ConcurrencyTier &tier : result.executionTiers )
        result.linearSchedule += tier.nodeIds;
    return result;
}

} // namespace sicnu::workflow
