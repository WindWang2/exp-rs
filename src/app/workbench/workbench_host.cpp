/***************************************************************************
 * workbench_host.cpp — registry + switcher implementation
 ***************************************************************************/
#include "workbench_host.h"

#include "selection_context.h"

namespace sicnu::app
{

WorkbenchHost::WorkbenchHost( QObject *parent )
    : QObject( parent )
{
}

bool WorkbenchHost::registerWorkbench( IWorkbench *bench )
{
    if ( !bench || bench->id().isEmpty() )
        return false;
    for ( IWorkbench *existing : m_benches )
    {
        if ( existing->id() == bench->id() )
            return false; // duplicate id — contract test guards
    }
    m_benches.append( bench );
    emit workbenchRegistered( bench->id() );
    return true;
}

IWorkbench *WorkbenchHost::workbench( const QString &id ) const
{
    for ( IWorkbench *bench : m_benches )
    {
        if ( bench->id() == id )
            return bench;
    }
    return nullptr;
}

IWorkbench *WorkbenchHost::activeWorkbench() const
{
    return workbench( m_activeId );
}

QString WorkbenchHost::activeWorkbenchId() const
{
    return m_activeId;
}

QStringList WorkbenchHost::workbenchIds() const
{
    QStringList ids;
    ids.reserve( m_benches.size() );
    for ( IWorkbench *bench : m_benches )
        ids.append( bench->id() );
    return ids;
}

bool WorkbenchHost::activate( const QString &id )
{
    IWorkbench *next = workbench( id );
    if ( !next )
        return false;

    if ( id == m_activeId )
    {
        // Same-bench re-activation must NOT dead-end (#2304): an external
        // session window closed through its own [X] is merely hidden
        // (WA_DeleteOnClose=false) and the close never reaches this host,
        // so m_activeId alone cannot mean "visible". Re-invoke the bench's
        // own activate() — every opener is contractually an idempotent
        // show/raise — which is exactly the reopen path. No deactivate and
        // no activeWorkbenchChanged emission: the active bench did not change.
        next->activate();
        return true;
    }

    const QString previousId = m_activeId;
    if ( IWorkbench *current = activeWorkbench() )
        current->deactivate();

    m_activeId = id;
    next->activate();
    emit activeWorkbenchChanged( id, previousId );
    return true;
}

} // namespace sicnu::app
