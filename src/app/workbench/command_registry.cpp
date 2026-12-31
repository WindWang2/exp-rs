/***************************************************************************
 * command_registry.cpp — registration, projection actions, refresh
 ***************************************************************************/
#include "command_registry.h"

#include <QAction>
#include <QIcon>
#include <QtDebug>
#include <QTimer>

namespace sicnu::app
{

CommandRegistry::CommandRegistry( QObject *parent )
    : QObject( parent )
{
}

bool CommandRegistry::registerCommand( CommandDefinition definition )
{
    if ( definition.id.isEmpty() || !definition.handler )
    {
        qWarning() << "CommandRegistry: rejected (id/handler required):" << definition.id;
        return false;
    }
    if ( m_commands.contains( definition.id ) )
    {
        qWarning() << "CommandRegistry: duplicate command id rejected:" << definition.id;
        return false;
    }
    if ( !definition.shortcut.isEmpty() )
    {
        const QString key = definition.shortcut.toString( QKeySequence::PortableText );
        if ( m_shortcuts.contains( key ) )
        {
            qWarning() << "CommandRegistry: duplicate shortcut rejected:" << key
                       << "for" << definition.id;
            return false;
        }
        m_shortcuts.insert( key );
    }
    const QString id = definition.id;
    m_commands.insert( id, std::move( definition ) );
    emit commandRegistered( id );
    return true;
}

const CommandDefinition *CommandRegistry::definition( const QString &id ) const
{
    const auto it = m_commands.constFind( id );
    return it != m_commands.constEnd() ? &it.value() : nullptr;
}

QList<const CommandDefinition *> CommandRegistry::definitions() const
{
    QList<const CommandDefinition *> list;
    list.reserve( m_commands.size() );
    for ( auto it = m_commands.constBegin(); it != m_commands.constEnd(); ++it )
        list.append( &it.value() );
    return list;
}

QStringList CommandRegistry::commandIds() const
{
    return m_commands.keys();
}

int CommandRegistry::unregisterCommandsMatching( const QString &prefix )
{
    QStringList doomed;
    for ( auto it = m_commands.constBegin(); it != m_commands.constEnd(); ++it )
    {
        if ( it.key().startsWith( prefix ) )
            doomed.append( it.key() );
    }
    QStringList doomedShortcutKeys;
    for ( const QString &id : doomed )
    {
        const CommandDefinition &def = m_commands[ id ];
        if ( !def.shortcut.isEmpty() )
            doomedShortcutKeys.append( def.shortcut.toString( QKeySequence::PortableText ) );
    }
    for ( const QString &id : doomed )
    {
        if ( QAction *act = m_actions.take( id ) )
            act->deleteLater();
        m_shortcutOwners.remove( id );
        m_commands.remove( id );
    }
    // Release the dropped definitions' shortcut reservations, keeping any key
    // a surviving command still owns — the plugin reload contract ("drop the
    // previous generation first") requires the same canonical shortcut to be
    // re-registrable, while a key owned outside the prefix stays reserved.
    for ( const QString &key : doomedShortcutKeys )
    {
        bool stillOwned = false;
        for ( auto it = m_commands.constBegin(); it != m_commands.constEnd(); ++it )
        {
            if ( it.value().shortcut.toString( QKeySequence::PortableText ) == key )
            {
                stillOwned = true;
                break;
            }
        }
        if ( !stillOwned )
            m_shortcuts.remove( key );
    }
    if ( !doomed.isEmpty() )
        refreshAll();
    return doomed.size();
}

QAction *CommandRegistry::action( const QString &id, bool installShortcut )
{
    if ( !m_commands.contains( id ) )
        return nullptr;

    const CommandDefinition &def = m_commands[id];
    QAction *act = m_actions.value( id, nullptr );
    if ( !act )
    {
        act = new QAction( def.title, this );
        act->setObjectName( QStringLiteral( "cmd_%1" ).arg( id ) );
        act->setToolTip( def.description );
        act->setStatusTip( def.description );
        act->setWhatsThis( def.description );
        act->setCheckable( def.checkable );
        if ( !def.iconName.isEmpty() )
            act->setIcon( QIcon( QStringLiteral( ":/icons/" ) + def.iconName ) );
        connect( act, &QAction::triggered, this, [this, id] {
            const CommandDefinition *d = definition( id );
            if ( !d )
                return;
            const SelectionContextSnapshot snap = currentSnapshot();
            if ( d->availability && !d->availability( snap ) )
                return; // stale click between refreshes — never run unavailable
            d->handler();
        } );
        m_actions.insert( id, act );
        updateAction( id );
    }

    if ( installShortcut )
    {
        // #792: one installation per command — enforced per-id without ever
        // aborting the process. This deliberately runs for cached actions too:
        // shortcut ownership is a property of the requested projection, not of
        // whichever surface happened to materialize the QAction first.
        if ( !def.shortcut.isEmpty() && !m_shortcutOwners.contains( id ) )
        {
            act->setShortcut( def.shortcut );
            m_shortcutOwners.insert( id );
        }
    }
    return act;
}

void CommandRegistry::refreshAll()
{
    for ( auto it = m_actions.constBegin(); it != m_actions.constEnd(); ++it )
        updateAction( it.key() );
    emit availabilityChanged();
    // CommandSurfaceSeam equivalent of the signal above: the help controller
    // registers a callback because it depends on the seam, not on this class.
    if ( m_availabilityCallback )
        m_availabilityCallback();
}

void CommandRegistry::setAvailabilityCallback( std::function<void()> callback )
{
    m_availabilityCallback = std::move( callback );
}

QString CommandRegistry::unavailabilityReason( const QString &id ) const
{
    // Computed on demand so palette / tooltips can query reasons for commands
    // that have no materialized projection action yet.
    const CommandDefinition *d = definition( id );
    if ( !d )
        return QString();
    const SelectionContextSnapshot snap = currentSnapshot();
    if ( !d->availability || d->availability( snap ) )
        return QString();
    const QString reason = d->explain ? d->explain( snap ) : ContextRules::unavailabilityReason( snap, id );
    // availability=false is itself an authoritative fact. A missing/empty
    // explanation must degrade to a generic refusal, never to the empty string
    // that palette and tooltip code interpret as "available".
    return reason.isEmpty() ? QObject::tr( "This command is currently unavailable." ) : reason;
}

bool CommandRegistry::trigger( const QString &id )
{
    const CommandDefinition *d = definition( id );
    if ( !d )
        return false;
    const SelectionContextSnapshot snap = currentSnapshot();
    if ( d->availability && !d->availability( snap ) )
        return false;
    d->handler();
    return true;
}

void CommandRegistry::setSnapshotProvider( std::function<SelectionContextSnapshot()> provider )
{
    m_snapshotProvider = std::move( provider );
    refreshAll();
}

SelectionContextSnapshot CommandRegistry::currentSnapshot() const
{
    static const SelectionContextSnapshot empty;
    return m_snapshotProvider ? m_snapshotProvider() : empty;
}

void CommandRegistry::updateAction( const QString &id )
{
    QAction *act = m_actions.value( id, nullptr );
    const CommandDefinition *def = definition( id );
    if ( !act || !def )
        return;
    const SelectionContextSnapshot snap = currentSnapshot();
    const bool available = !def->availability || def->availability( snap );
    act->setEnabled( available );
    if ( def->checkable && def->checkedState )
        act->setChecked( def->checkedState( snap ) );
}

void registerMagicWandCommand( CommandRegistry *registry,
                               const std::function<void()> &activate,
                               const std::function<bool()> &active )
{
  if ( !registry || !activate )
    return;
  CommandDefinition d;
  d.id = QStringLiteral( "classification.magic_wand" );
  d.title = QObject::tr( "Magic Wand Selection" );
  d.description =
    QObject::tr( "Click the map to grow a spectrally homogeneous region and hand it to the "
                 "classification studio as an ROI (background job, cancellable)." );
  d.iconName = QStringLiteral( "sel_tool" );
  d.category = QObject::tr( "Classification" );
  d.checkable = true;
  d.checkedState = [active]( const SelectionContextSnapshot & ) { return active && active(); };
  d.handler = activate;
  registry->registerCommand( d );
}

} // namespace sicnu::app
