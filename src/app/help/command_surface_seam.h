/***************************************************************************
 * command_surface_seam.h — the command-surface contract the help layer
 * programs against (standing-gates-green track)
 *
 * Before this header, app_help TUs included app/workbench/command_registry.h
 * to declare command facts — an app_help → app_shell upward include, the
 * leak class the module-includes gate exists to prevent. The contract's
 * vocabulary (CommandDefinition) and the read-only surface the help layer
 * actually consumes (enumerate / look up / projection action / availability
 * notification) are declared here, in the consuming module; the concrete
 * CommandRegistry (app_shell) implements the seam by inheritance, so the
 * shell's existing call sites — HelpSystemController::compose(registry),
 * attachCommandRegistry(registry, …) — keep passing a CommandRegistry and
 * bind through the derived-to-base conversion unchanged. Deliberately NOT a
 * QObject: one abstract base, no moc, no signal re-exposure — availability
 * notification travels as a callback (the pre-existing availabilityChanged
 * QObject signal keeps firing for shell-side listeners). Names keep their
 * historical namespace (sicnu::app) so call sites do not churn.
 ***************************************************************************/
#pragma once

#include <QAction>
#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

namespace sicnu::app
{

class SelectionContextSnapshot; // full definition: help/selection_snapshot.h

struct CommandDefinition
{
    /// Stable, dotted id (e.g. "project.open", "map.zoomIn", "rs.bandMath").
    QString id;
    /// User-facing label (中文, no "..." suffix — surfaces add ellipsis).
    QString title;
    /// Tooltip / palette subtitle.
    QString description;
    /// Resource alias under :/icons (e.g. "new_project").
    QString iconName;
    QKeySequence shortcut;      ///< canonical binding; registry enforces uniqueness
    QString category;           ///< grouping (ribbon tab / palette section)
    QStringList keywords;       ///< palette search terms (中/EN)
    bool checkable = false;
    bool destructive = false;   ///< confirm-on-trigger surfaces may consult
    /// Availability against the current selection context (default: true).
    std::function<bool( const SelectionContextSnapshot & )> availability;
    /// For checkable commands: current state (default: false).
    std::function<bool( const SelectionContextSnapshot & )> checkedState;
    /// Human reason when unavailable (default: ContextRules::unavailabilityReason).
    std::function<QString( const SelectionContextSnapshot & )> explain;
    /// The ONE execution path (forwards to an existing shell slot/service).
    std::function<void()> handler;
};

/// Read-only command-surface seam. The help layer depends on this abstract
/// shape only; the concrete registry (sicnu::app::CommandRegistry, app_shell)
/// is injected by the shell. Method set mirrors the CommandRegistry members
/// the help layer already called — behavior is the registry's own.
class CommandSurfaceSeam
{
  public:
    virtual ~CommandSurfaceSeam() = default;

    /// All definitions sorted by id (stable for tests/palette).
    virtual QList<const CommandDefinition *> definitions() const = 0;
    /// Definition for @p id, or nullptr when unknown.
    virtual const CommandDefinition *definition( const QString &id ) const = 0;
    /// Registered ids (unsorted, registry order).
    virtual QStringList commandIds() const = 0;
    /// Projection QAction for @p id (registry-owned and cached); see
    /// CommandRegistry::action for the shortcut-owner contract.
    virtual QAction *action( const QString &id, bool installShortcut = false ) = 0;

    /// Availability notification, Qt-signal equivalent: invoked after the
    /// concrete registry recomputes projections (refreshAll). Setting a new
    /// callback replaces the previous one; an empty function clears it.
    virtual void setAvailabilityCallback( std::function<void()> callback ) = 0;
};

} // namespace sicnu::app
