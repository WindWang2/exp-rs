/***************************************************************************
 * command_registry.h — Professional Workbench 5.0 command surface
 *
 * One definition per capability: id, labels, icon, shortcut owner, category,
 * keywords, availability/checked predicates and a single handler. The
 * registry is a UI *projection* layer only — it never executes business
 * logic itself; handlers forward to the existing shell slots/services.
 *
 * Surfaces (ribbon, hidden menu host, context menus, command palette)
 * consume the same definition via action()/definition lookup, so a
 * capability keeps one handler, one availability contract and one shortcut
 * owner no matter how many places expose it.
 ***************************************************************************/
#pragma once

#include <QKeySequence>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>

#include <functional>

#include "app/help/command_surface_seam.h" // CommandDefinition + read-only seam (help layer's contract)
#include "selection_context.h"

class QAction;

namespace sicnu::app
{

/**
 * Registry of CommandDefinitions with projection QActions whose enabled /
 * checked state follows the attached SelectionContext. Shortcut uniqueness
 * is enforced at registration (duplicate id or shortcut → rejected, warning
 * logged) — the machine-checkable form of the "no two actions claim one
 * binding" rule.
 *
 * Implements the help layer's CommandSurfaceSeam (see
 * app/help/command_surface_seam.h): the help system depends on the abstract
 * read-only surface, not on this header.
 */
class CommandRegistry : public QObject, public CommandSurfaceSeam
{
    Q_OBJECT
  public:
    explicit CommandRegistry( QObject *parent = nullptr );

    /// Registers a definition; rejects empty id/handler and duplicates.
    /// @return false (with qWarning) when rejected; contract tests assert.
    bool registerCommand( CommandDefinition definition );

    /// Workbench 9.0 M8 (review A3): remove every command whose id starts
    /// with @p prefix, together with its projections and shortcut-owner
    /// entries. Returns the number removed. Used for the reserved
    /// `plugin.` namespace so an unload clears the commands and a reload
    /// can re-register them.
    int unregisterCommandsMatching( const QString &prefix );

    const CommandDefinition *definition( const QString &id ) const;
    /// All definitions sorted by id (stable for tests/palette).
    QList<const CommandDefinition *> definitions() const;
    QStringList commandIds() const;
    int count() const { return m_commands.size(); }

    /// Projection QAction for @p id. Registry-owned and cached: repeated calls
    /// return the same action. Disabled/checked text follow the context.
    /// When @p installShortcut the canonical shortcut is set on the action —
    /// exactly ONE projection per registry may do this (enforced).
    QAction *action( const QString &id, bool installShortcut = false );

    /// Recompute enabled/checked for every projection (coalesced upstream by
    /// SelectionContext; surfaces may also call this after programmatic
    /// state changes that bypass the context).
    void refreshAll();

    /// Last unavailability reason computed for @p id (empty = available).
    QString unavailabilityReason( const QString &id ) const;

    /// Triggers @p id through its handler (palette / tests / agent surfaces).
    /// Returns false when the command is unknown or unavailable.
    bool trigger( const QString &id );

    /// Selection snapshot source; registry refreshes projections on change.
    void setSnapshotProvider( std::function<SelectionContextSnapshot()> provider );

    /// CommandSurfaceSeam: availability notification as a callback. Invoked
    /// from refreshAll() right after availabilityChanged() is emitted; the
    /// help controller registers here because it depends on the seam, not on
    /// this class. Replaces any previous callback.
    void setAvailabilityCallback( std::function<void()> callback ) override;

  signals:
    void commandRegistered( const QString &id );
    /// Emitted from refreshAll() so surfaces can update derived chrome.
    void availabilityChanged();

  private:
    SelectionContextSnapshot currentSnapshot() const;
    void updateAction( const QString &id );

    QMap<QString, CommandDefinition> m_commands; // sorted by id
    QMap<QString, QAction *> m_actions;
    QSet<QString> m_shortcuts;    // stringified non-empty canonical shortcuts
    /// #792: ids whose canonical shortcut was installed on a projection.
    /// Exactly ONE projection per command may install it — but different
    /// commands each own their binding, so ownership is a set, not one
    /// string (the single-string version aborted the process on the second
    /// command's installation).
    QSet<QString> m_shortcutOwners;
    std::function<SelectionContextSnapshot()> m_snapshotProvider;
    /// CommandSurfaceSeam availability callback (help controller).
    std::function<void()> m_availabilityCallback;
};

/// UI3-03-F04: registers the magic-wand canvas selection command
/// (`classification.magic_wand`, Classification category, checkable on the
/// canvas's active tool). The activation handler and the checked probe are
/// injected by the shell so this translation unit stays linkable from the
/// workbench test fixtures (no main-window symbols referenced here).
void registerMagicWandCommand( CommandRegistry *registry,
                               const std::function<void()> &activate,
                               const std::function<bool()> &active );

} // namespace sicnu::app
