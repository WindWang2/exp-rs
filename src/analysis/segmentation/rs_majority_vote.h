// rs_majority_vote.h — ADR 0060: single owner of the pixel-majority
// tie-break rule.
//
// The rule "pick the id with the most votes; ties → smaller id" was previously
// re-implemented in rs_parent_link.cpp (P1 coarse-parent selection), in the
// rs:obia_hierarchy labelFromRoi helper, in the rs:obia_classify labeler, and
// inlined in tests. All sites now delegate to majorityKeyWithTieBreak, which
// is the only implementation of the decision kernel. The vote-collecting
// loops (pixel scans, rasterize masks, point-in-polygon) legitimately differ
// per site and stay where they are.
//
// Semantics:
//   - empty votes        → 0 (no majority; callers treat 0 as "no label")
//   - clear majority     → the id with the most votes
//   - tie                → the smaller id
//   - all-zero counts    → the first id encountered (defensive only; no
//                          caller produces zero counts)
// Count is any signed integer. bestCount starts at 0, so a negative count
// is ignored. Callers that can exceed INT_MAX pixels must pass a 64-bit
// count: an int counter wraps negative and the true majority loses (#2735,
// #2736). The tie-break rule itself is unchanged.
#pragma once

#include <QHash>

/// Pick the vote key with the maximum count; ties → smaller key; empty → 0.
template <typename Key, typename Count>
Key majorityKeyWithTieBreak( const QHash<Key, Count> &votes )
{
    Key best = 0;
    Count bestCount = 0;
    // "Unset" is tracked explicitly: testing `best == 0` misread a genuine
    // key-0 winner as "no winner yet" and let any later tied key steal the
    // decision, violating the "ties → smaller id" rule whenever id 0
    // participated in the tie (R26-S7).
    bool hasBest = false;
    for ( auto it = votes.constBegin(); it != votes.constEnd(); ++it )
    {
        if ( it.value() > bestCount
             || ( it.value() == bestCount && ( !hasBest || it.key() < best ) ) )
        {
            bestCount = it.value();
            best = it.key();
            hasBest = true;
        }
    }
    return best;
}
