// output_retention.cpp — see output_retention.h for the contract.
#include "processing/framework/output_retention.h"

#include <algorithm>
#include <functional>

namespace sicnu::outputs
{

namespace
{
constexpr long long kMsPerDay = 24LL * 60 * 60 * 1000;
}

std::string retentionActionToString( RetentionAction action )
{
    switch ( action )
    {
        case RetentionAction::Keep:
            return "keep";
        case RetentionAction::Archive:
            return "archive";
        case RetentionAction::Purge:
            return "purge";
        case RetentionAction::MarkOrphaned:
            return "mark_orphaned";
    }
    return "keep";
}

OutputRecord applyRetentionTransition( const OutputRecord &record )
{
    if ( record.state == OutputState::Temp )
    {
        OutputRecord archived = record;
        archived.state = OutputState::Archived;
        return archived;
    }
    return record;
}

namespace
{
// GOAL 02 WP A: dry-run plans feed the notification center through this
// injectable sink. The setter is declared in app/notification_store.h
// because output_retention.h sits outside that track's write scope
// (DECISIONS D-012). Processes that never register (e.g. the CLI) produce
// no notification row.
std::function<void( const RetentionPlan & )> g_retentionDryRunSink;
} // namespace

void setRetentionDryRunSink( std::function<void( const RetentionPlan & )> sink )
{
    g_retentionDryRunSink = std::move( sink );
}

RetentionPlan evaluateRetention( const std::vector<OutputRecord> &records,
                                 const RetentionRule &rule, long long nowMs,
                                 bool dryRun )
{
    RetentionPlan plan;
    plan.evaluatedAtMs = nowMs;
    plan.dryRun = dryRun;
    plan.quotaBytes = rule.quotaMB > 0 ? rule.quotaMB * 1024 * 1024 : 0;

    struct Orderable
    {
        const OutputRecord *record;
        long long completedAtMs;
    };
    std::vector<Orderable> ordered;
    ordered.reserve( records.size() );
    long long liveBytes = 0;
    for ( const OutputRecord &record : records )
    {
        ordered.push_back( { &record, record.completedAtMs } );
        // Quota scope is the non-committed, live (file-present) set —
        // committed records are never counted or purged by quota.
        if ( record.state != OutputState::Orphaned && record.state != OutputState::Committed )
            liveBytes += record.sizeBytes > 0 ? record.sizeBytes : 0;
    }
    // Oldest first — quota purges and archive windows both walk this order.
    std::stable_sort( ordered.begin(), ordered.end(),
                      []( const Orderable &a, const Orderable &b )
                      { return a.completedAtMs < b.completedAtMs; } );

    plan.totalBytes = liveBytes;
    // Quota sweep: active until the remaining non-committed bytes fit.
    bool quotaActive = plan.quotaBytes > 0 && liveBytes > plan.quotaBytes;

    for ( const Orderable &entry : ordered )
    {
        const OutputRecord &record = *entry.record;
        RetentionCandidate candidate;
        candidate.record = record;

        if ( record.state == OutputState::Orphaned )
        {
            candidate.action = RetentionAction::MarkOrphaned;
            candidate.reason = "file-missing";
            plan.markedOrphaned++;
            plan.candidates.push_back( std::move( candidate ) );
            continue;
        }

        if ( record.state == OutputState::Committed )
        {
            // committed is never auto-deleted (GOAL 05 hard rule).
            candidate.action = RetentionAction::Keep;
            candidate.reason = "committed-protected";
            plan.kept++;
            plan.candidates.push_back( std::move( candidate ) );
            continue;
        }

        if ( record.lineageReferenced )
        {
            candidate.action = RetentionAction::Keep;
            candidate.reason = "lineage-referenced";
            plan.kept++;
            plan.candidates.push_back( std::move( candidate ) );
            continue;
        }

        const long long ageMs = nowMs - record.completedAtMs;
        const bool overAge = rule.retentionDays > 0 && ageMs >= rule.retentionDays * kMsPerDay;
        if ( overAge || quotaActive )
        {
            candidate.action = RetentionAction::Purge;
            candidate.reason = overAge ? "age" : "quota";
            plan.toPurge++;
            if ( quotaActive && record.sizeBytes > 0 )
            {
                liveBytes -= record.sizeBytes;
                if ( liveBytes <= plan.quotaBytes )
                    quotaActive = false;
            }
            plan.candidates.push_back( std::move( candidate ) );
            continue;
        }

        candidate.action = RetentionAction::Keep;
        candidate.reason = "within-retention";
        plan.kept++;
        plan.candidates.push_back( std::move( candidate ) );
    }

    if ( dryRun && g_retentionDryRunSink )
        g_retentionDryRunSink( plan );

    return plan;
}

} // namespace sicnu::outputs
