/***************************************************************************
 * va_selection_hub.cpp — selection authority implementation
 ***************************************************************************/
#include "va_selection_hub.h"

#include "help/help_descriptor.h"

#include <qmath.h>

#include <algorithm>

namespace sicnu::app::va
{

namespace
{
QString clampText( const QString &text )
{
    // Same UTF-16-safe truncation as every help summary producer (#1522):
    // a cut landing between a high and a low surrogate orphans half a pair,
    // and the tail then renders as U+FFFD.
    return sicnu::help::truncateSummary( text, VaSelectionHub::kMaxTextChars );
}

QString clampCrsWkt( const QString &text )
{
    // CRS WKT is authority data, not a display summary. Real projected CRS
    // strings routinely exceed the 256-character text cap; keep enough room
    // for full WKT2 while retaining a memory/amplification bound.
    return sicnu::help::truncateSummary( text, 16384 );
}

bool finite( double v )
{
    return !std::isnan( v ) && !std::isinf( v );
}
} // namespace

VaSelectionHub::VaSelectionHub( QObject *parent )
    : QObject( parent )
{
    // Queued connections across threads stay possible for GUI-marshalled
    // consumers; the hub itself remains GUI-thread-only.
    qRegisterMetaType<VaSelectionSubject>( "sicnu::app::va::VaSelectionSubject" );
    qRegisterMetaType<VaSelectionEvent>( "sicnu::app::va::VaSelectionEvent" );
}

VaSelectionSubject VaSelectionHub::clampSubject( VaSelectionSubject subject )
{
    subject.viewId = clampText( subject.viewId );
    subject.layerId = clampText( subject.layerId );
    subject.assetId = clampText( subject.assetId );
    subject.crsWkt = clampCrsWkt( subject.crsWkt );
    subject.chartId = clampText( subject.chartId );
    return subject;
}

bool VaSelectionHub::isValidSubject( const VaSelectionSubject &subject )
{
    // Coordinate authority: every coordinate a subject carries must be
    // finite. Ranges/regions additionally require ordered bounds; pixels
    // require non-negative indices when present.
    if ( !finite( subject.x0 ) || !finite( subject.y0 ) || !finite( subject.x1 )
         || !finite( subject.y1 ) )
        return false;
    switch ( subject.kind )
    {
        case VaSelectionKind::ViewRegion:
            if ( subject.x1 < subject.x0 || subject.y1 < subject.y0 )
                return false;
            break;
        case VaSelectionKind::ChartRange:
            if ( subject.chartId.isEmpty() || subject.x1 < subject.x0 )
                return false;
            break;
        case VaSelectionKind::Pixel:
            if ( subject.layerId.isEmpty() || subject.row < 0 || subject.column < 0 )
                return false;
            break;
        case VaSelectionKind::Layer:
            if ( subject.layerId.isEmpty() )
                return false;
            break;
        case VaSelectionKind::Feature:
            if ( subject.layerId.isEmpty() || subject.featureId < 0 )
                return false;
            break;
        case VaSelectionKind::ChartPoint:
        case VaSelectionKind::ChartCategory:
            if ( subject.chartId.isEmpty() || subject.index < 0 )
                return false;
            break;
        default:
            break;
    }
    return true;
}

quint64 VaSelectionHub::publish( const VaSelectionSubject &subject, const QString &origin )
{
    // Loop suppression: a subscriber slot re-publishing under the ORIGIN
    // whose dispatch is on the stack is an echo of that dispatch — dropped
    // and counted. Cross-surface republication (a different origin) is
    // fresh intent. The outer dispatch context is saved and restored around
    // nested cross-origin dispatches, so after an inner relay unwinds, the
    // outer origin's echo protection is intact (no A↔B relay loop can
    // recurse unboundedly).
    if ( m_dispatchDepth > 0 && origin == m_dispatchOrigin )
    {
        ++m_stats.suppressedEchoes;
        return 0;
    }
    if ( !isValidSubject( subject ) )
    {
        ++m_stats.rejected;
        return 0;
    }

    VaSelectionEvent event;
    event.subject = clampSubject( subject );
    event.origin = clampText( origin );
    event.generation = ++m_generation;

    m_history.prepend( event );
    if ( m_history.size() > kHistoryCapacity )
        m_history.resize( kHistoryCapacity );

    ++m_stats.published;

    // Direct connections dispatch inline; the depth guard makes the echo
    // check above reentrancy-proof. Queued connections deliver later and
    // cannot re-enter this frame at all. Nested cross-origin dispatches
    // overwrite (and on return restore) the context below, so suppression
    // stays scoped to the origin actually on the stack.
    const QString prevOrigin = m_dispatchOrigin;
    const quint64 prevGeneration = m_dispatchGeneration;
    ++m_dispatchDepth;
    m_dispatchOrigin = event.origin;
    m_dispatchGeneration = event.generation;
    emit selectionPublished( event );
    --m_dispatchDepth;
    if ( m_dispatchDepth == 0 )
    {
        m_dispatchOrigin.clear();
        m_dispatchGeneration = 0;
    }
    else
    {
        m_dispatchOrigin = prevOrigin;
        m_dispatchGeneration = prevGeneration;
    }
    return event.generation;
}

} // namespace sicnu::app::va
