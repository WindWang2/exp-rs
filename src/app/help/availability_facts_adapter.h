/***************************************************************************
 * availability_facts_adapter.h — ContextRules → availability fact lists
 *
 * The help layer defines the AvailabilityExplanation shape; ContextRules owns
 * the actual predicates. This adapter composes the existing pure predicates
 * into per-command fact lists — no new availability logic is introduced, and
 * the flat ContextRules::unavailabilityReason stays the single flat-string
 * source for status-bar text.
 ***************************************************************************/
#pragma once

#include "help/availability_facts.h"
#include "help/selection_snapshot.h" // sunk contract (was app/workbench/selection_context.h)

#include <QString>

namespace sicnu::app
{

class AvailabilityFactsAdapter
{
  public:
    /// Command ids that have fact rows (drift-test seam).
    static QStringList coveredCommandIds();

    /// Composes the fact list for @p commandId against @p snapshot.
    static sicnu::help::AvailabilityExplanation explain( const SelectionContextSnapshot &snapshot,
                                                         const QString &commandId );
};


} // namespace sicnu::app
