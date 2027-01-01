// output_retention.cpp — see output_retention.h for the contract.
#include <stdexcept>
#include "geospatial/util/atomic_fs.h"
#include "processing/framework/output_retention.h"

#include "platform/jsonio.h"
#include "platform/portable.h"
#include "processing/framework/output_export.h"
#include "runtime/observability/fault_point.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <set>
#include <fstream>
#include <json/json.h>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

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

// ── Outputs phase-5 (WP D): structured evaluation output + since-last delta

RetentionTempStats retentionTempStats( const RetentionPlan &plan )
{
    RetentionTempStats stats;
    for ( const RetentionCandidate &candidate : plan.candidates )
    {
        if ( candidate.record.state != OutputState::Temp )
            continue;
        const long long bytes = candidate.record.sizeBytes > 0 ? candidate.record.sizeBytes : 0;
        stats.tempCount++;
        stats.tempBytes += bytes;
        if ( candidate.action == RetentionAction::Purge )
        {
            stats.recoverableCount++;
            stats.recoverableBytes += bytes;
        }
    }
    return stats;
}

RetentionEvalDelta retentionEvalDelta( const std::vector<OutputRecord> &records,
                                       const RetentionEvalState &state )
{
    RetentionEvalDelta delta;
    delta.sinceMs = state.lastEvaluatedAtMs;
    for ( const OutputRecord &record : records )
    {
        if ( record.state != OutputState::Temp )
            continue;
        // First evaluation (0) counts every temp record as new; afterwards
        // the completedAt timestamp is the delta boundary.
        if ( state.lastEvaluatedAtMs > 0 && record.completedAtMs <= state.lastEvaluatedAtMs )
            continue;
        delta.newTempCount++;
        delta.newTempBytes += record.sizeBytes > 0 ? record.sizeBytes : 0;
    }
    return delta;
}

bool loadRetentionEvalState( const std::string &statePath, RetentionEvalState &out )
{
    out = RetentionEvalState{};
    std::error_code ec;
    if ( !fs::exists( sicnu::portable::pathFromUtf8( statePath ), ec ) )
        return true; // missing = first evaluation, not malformed
    try
    {
        std::string text;
        std::string error;
        if ( !sicnu::jsonio::readFileBounded( statePath, text, &error, 1 * 1024 * 1024 ) )
            return false;
        Json::Value parsed;
        if ( !sicnu::jsonio::parseBounded( text, parsed, &error, 8, 1 * 1024 * 1024 ) )
            return false;
        if ( parsed["schema"].asString() != "sicnu.retention-eval-state/1" )
            return false;
        out.lastEvaluatedAtMs = parsed["lastEvaluatedAtMs"].asInt64();
        return true;
    }
    catch ( ... )
    {
        return false;
    }
}

// ── Phase-3 (WP C): archive / restore production actions ─────────────────

namespace
{

/// Fails-closed containment: true when `candidate` (weakly canonicalized to
/// an absolute normalized form) is `root` itself or anywhere inside it.
bool pathInside( const std::string &candidate, const std::string &root )
{
    if ( candidate.empty() || root.empty() )
        return false;
    const fs::path candidatePath =
        portable::pathFromUtf8( portable::absolutePathUtf8( candidate ) ).lexically_normal();
    const fs::path rootPath = portable::pathFromUtf8( portable::absolutePathUtf8( root ) ).lexically_normal();
    // Component-wise prefix test instead of a '/'-joined string prefix:
    // pathToUtf8() yields NATIVE separators, so on Windows the candidate
    // "C:\\cold\\file" never matched the prefix "C:\\cold/" and every
    // legitimate restore was refused as "invalid-path" (and the archive
    // self-archival guard failed open). Iterating components is separator-
    // agnostic and still refuses sibling names ("cold-evil" vs "cold").
    // Trailing separators (and a trailing "/.") survive lexically_normal()
    // as an empty trailing component, so compare the component lists with
    // empty components dropped: "--dest=<dir>/" is the same directory.
    const auto components = []( const fs::path &path )
    {
        std::vector<fs::path> out;
        for ( auto it = path.begin(); it != path.end(); ++it )
            if ( !it->empty() )
                out.push_back( *it );
        return out;
    };
    const std::vector<fs::path> rootComponents = components( rootPath );
    const std::vector<fs::path> candidateComponents = components( candidatePath );
    if ( candidateComponents.size() < rootComponents.size() )
        return false;
    return std::equal( rootComponents.begin(), rootComponents.end(), candidateComponents.begin() );
}

/// Deterministic cold relative path: <assetId>-<filename> — a BARE filename
/// (no separators) because the cold manifest rides the export-manifest
/// vocabulary whose verifier refuses anything but bare names ("unsafe
/// manifest file name"); assetId prefixes keep file names unique across
/// records.
std::string coldRelativePathFor( const OutputRecord &record )
{
    std::string fileName = record.displayName;
    if ( fileName.empty() )
        fileName = portable::pathToUtf8( portable::pathFromUtf8( record.path ).filename() );
    for ( char &c : fileName )
        if ( c == '/' || c == '\\' )
            c = '_';
    return record.assetId + "-" + fileName;
}

/// Best-effort removal of directories CREATED by a rolled-back batch
/// (deepest first; failures ignored — best-effort cleanup only).
void removeCreatedDirsBestEffort( const std::vector<std::string> &dirs,
                                  const std::string &coldRoot )
{
    std::vector<std::string> ordered = dirs;
    std::sort( ordered.begin(), ordered.end(), std::greater<>{} );
    std::error_code ec;
    for ( const std::string &dir : ordered )
    {
        if ( pathInside( dir, coldRoot ) )
            fs::remove( portable::pathFromUtf8( dir ), ec ); // ignore errors
    }
}

Json::Value ledgerToJson( const ArchiveLedger &ledger )
{
    Json::Value doc( Json::objectValue );
    doc["schema"] = ledger.schema;
    doc["coldDir"] = ledger.coldDir;
    Json::Value entries( Json::arrayValue );
    for ( const ArchiveLedgerEntry &entry : ledger.entries )
    {
        Json::Value row( Json::objectValue );
        row["assetId"] = entry.assetId;
        row["executionId"] = entry.executionId;
        row["originalPath"] = entry.originalPath;
        row["coldRelativePath"] = entry.coldRelativePath;
        row["archivedAtMs"] = static_cast<Json::Int64>( entry.archivedAtMs );
        row["manifestSha256"] = entry.manifestSha256;
        row["kind"] = entry.kind;
        row["sizeBytes"] = static_cast<Json::Int64>( entry.sizeBytes );
        entries.append( row );
    }
    doc["entries"] = entries;
    return doc;
}

bool ledgerFromJson( const Json::Value &doc, ArchiveLedger &out )
{
    if ( !doc.isObject() || !doc.isMember( "schema" ) ||
         doc["schema"].asString() != kOutputArchiveSchema )
        return false;
    out = ArchiveLedger{};
    out.schema = doc["schema"].asString();
    out.coldDir = doc.isMember( "coldDir" ) ? doc["coldDir"].asString() : std::string();
    if ( !doc.isMember( "entries" ) || !doc["entries"].isArray() )
        return false;
    for ( const Json::Value &row : doc["entries"] )
    {
        if ( !row.isObject() || !row.isMember( "assetId" ) || !row.isMember( "originalPath" ) ||
             !row.isMember( "coldRelativePath" ) )
            return false;
        ArchiveLedgerEntry entry;
        entry.assetId = row["assetId"].asString();
        entry.executionId = row.isMember( "executionId" ) ? row["executionId"].asString() : std::string();
        entry.originalPath = row["originalPath"].asString();
        entry.coldRelativePath = row["coldRelativePath"].asString();
        entry.archivedAtMs = row.isMember( "archivedAtMs" ) ? row["archivedAtMs"].asInt64() : 0;
        entry.manifestSha256 = row.isMember( "manifestSha256" ) ? row["manifestSha256"].asString() : std::string();
        entry.kind = row.isMember( "kind" ) ? row["kind"].asString() : std::string();
        entry.sizeBytes = row.isMember( "sizeBytes" ) ? row["sizeBytes"].asInt64() : 0;
        out.entries.push_back( std::move( entry ) );
    }
    return true;
}

/// The cold manifest reuses the export-manifest vocabulary so `outputs
/// verify <coldDir>` checks the archived bytes unchanged.
Json::Value manifestToJson( const std::string &coldDir, const std::vector<ArchiveFileResult> &files,
                            const std::set<std::string> *missingFiles = nullptr )
{
    Json::Value doc( Json::objectValue );
    doc["schema"] = "sicnu.output-manifest/1";
    doc["destination"] = coldDir;
    Json::Value entries( Json::arrayValue );
    long long bytes = 0;
    for ( const ArchiveFileResult &file : files )
    {
        Json::Value row( Json::objectValue );
        row["assetId"] = file.assetId;
        row["executionId"] = file.executionId;
        row["file"] = file.coldRelativePath;
        row["sourcePath"] = file.originalPath;
        row["bytes"] = static_cast<Json::Int64>( file.bytes );
        row["sha256"] = file.sha256;
        row["status"] = ( missingFiles && missingFiles->count( file.coldRelativePath ) > 0 )
                            ? "missing"
                            : "ok";
        entries.append( row );
        bytes += file.bytes;
    }
    doc["entries"] = entries;
    Json::Value summary( Json::objectValue );
    summary["total"] = static_cast<Json::Int64>( files.size() );
    summary["copied"] = static_cast<Json::Int64>( files.size() );
    summary["missing"] = 0;
    summary["bytes"] = static_cast<Json::Int64>( bytes );
    doc["summary"] = summary;
    return doc;
}

bool writeJsonFileAtomically( const std::string &path, const Json::Value &doc, std::string *error )
{
    const std::string text = Json::writeString( Json::StreamWriterBuilder(), doc ) + "\n";
    const fs::path target = portable::pathFromUtf8( path );
    fs::path temp = target;
    temp += ".tmp-" + std::to_string( portable::pid() );
    {
        std::ofstream out( temp, std::ios::binary | std::ios::trunc );
        if ( !out )
        {
            if ( error )
                *error = "cannot write " + portable::pathToUtf8( temp );
            return false;
        }
        out.write( text.data(), static_cast<std::streamsize>( text.size() ) );
        out.close();
        if ( !out )
        {
            if ( error )
                *error = "write failed for " + portable::pathToUtf8( temp );
            return false;
        }
    }
    std::error_code ec;
    fs::rename( temp, target, ec );
    if ( ec )
    {
        fs::remove( temp, ec );
        if ( error )
            *error = "cannot replace " + path + ": " + ec.message();
        return false;
    }
    return true;
}

} // namespace

bool loadArchiveLedger( const std::string &ledgerPath, ArchiveLedger &out )
{
    std::error_code ec;
    if ( !fs::exists( portable::pathFromUtf8( ledgerPath ), ec ) )
    {
        out = ArchiveLedger{};
        return true; // missing = empty, not malformed
    }
    try
    {
        std::string text;
        std::string error;
        if ( !sicnu::jsonio::readFileBounded( ledgerPath, text, &error, 16 * 1024 * 1024 ) )
            return false;
        Json::Value parsed;
        if ( !sicnu::jsonio::parseBounded( text, parsed, &error, 128, 16 * 1024 * 1024 ) )
            return false;
        return ledgerFromJson( parsed, out );
    }
    catch ( ... )
    {
        return false;
    }
}

bool saveArchiveLedger( const std::string &ledgerPath, const ArchiveLedger &ledger )
{
    std::string error;
    return writeJsonFileAtomically( ledgerPath, ledgerToJson( ledger ), &error );
}

bool saveRetentionEvalState( const std::string &statePath, const RetentionEvalState &state )
{
    Json::Value doc( Json::objectValue );
    doc["schema"] = state.schema;
    doc["lastEvaluatedAtMs"] = static_cast<Json::Int64>( state.lastEvaluatedAtMs );
    std::string error;
    return writeJsonFileAtomically( statePath, doc, &error );
}

namespace
{

/// Crash-recovery journal for the archive transaction (#2837): written
/// BEFORE the first file move, deleted only after the ledger commit
/// lands. A journal surviving process death means the transaction state
/// is ambiguous — files may be cold but untracked.
std::string archiveJournalPath( const std::string &coldRoot )
{
    return portable::pathToUtf8( portable::pathFromUtf8( coldRoot ) / ".archive-journal.json" );
}

Json::Value archiveJournalToJson( const std::vector<std::pair<std::string, std::string>> &planned,
                                  const std::string &direction )
{
    Json::Value doc( Json::objectValue );
    doc["schema"] = "sicnu.archive-journal/1";
    doc["direction"] = direction;
    Json::Value rows( Json::arrayValue );
    for ( const auto &[original, target] : planned )
    {
        Json::Value row( Json::objectValue );
        row["original"] = original;
        row["target"] = target;
        rows.append( row );
    }
    doc["rows"] = rows;
    return doc;
}

/// Resolve a surviving journal exactly once. Rollback recovery: files the
/// crash stranded in the cold dir move back to their original locations —
/// the pre-transaction state — so no output can exist as a cold file the
/// ledger does not track. Returns true when the journal is fully resolved
/// (or absent); false leaves it in place for the next attempt, and the
/// caller refuses to start a new batch on top of unresolved state.
bool recoverArchiveJournal( const std::string &coldRoot, const ArchiveLedger &ledger, std::string *error )
{
    const std::string journalPath = archiveJournalPath( coldRoot );
    std::error_code ec;
    if ( !fs::exists( portable::pathFromUtf8( journalPath ), ec ) )
        return true;

    std::ifstream in( portable::pathFromUtf8( journalPath ), std::ios::binary );
    Json::Value doc;
    if ( !( in >> doc ) || !doc.isObject() || doc["schema"].asString() != "sicnu.archive-journal/1" )
    {
        *error = "archive journal is malformed: " + journalPath;
        return false;
    }

    // A ledger already carrying these rows means the crash happened after
    // the commit but before journal deletion — the transaction is DONE.
    const std::string direction = doc["direction"].asString();
    const bool isRestore = direction == "restore";

    bool unresolvedMoves = false;
    std::vector<std::pair<std::string, std::string>> toRollBack;
    for ( const Json::Value &row : doc["rows"] )
    {
        const std::string original = row["original"].asString();
        const std::string target = row["target"].asString();
        if ( original.empty() || target.empty() )
        {
            *error = "archive journal row malformed in " + journalPath;
            return false;
        }
        // Ledger hit → already committed, nothing to resolve.
        bool committed = false;
        for ( const auto &entry : ledger.entries )
        {
            const std::string ledgerTarget =
                portable::pathToUtf8( portable::pathFromUtf8( ledger.coldDir ) /
                                      portable::pathFromUtf8( entry.coldRelativePath ) );
            if ( ledgerTarget == target && entry.originalPath == original )
            {
                committed = true;
                break;
            }
        }
        const bool atTarget = fs::exists( portable::pathFromUtf8( target ), ec );
        const bool atOriginal = fs::exists( portable::pathFromUtf8( original ), ec );
        if ( isRestore )
        {
            // Restore removes entries from the ledger at commit. A row still
            // PRESENT in the ledger was never committed as restored — its
            // pre-transaction state is COLD, so a file stranded at original
            // moves back. Rows already absent completed before the crash.
            if ( !committed )
                continue; // fully restored pre-crash — nothing to resolve
            if ( atOriginal && !atTarget )
                toRollBack.emplace_back( original, target );
        }
        else
        {
            // Archive adds entries at commit: a row already present means
            // the transaction completed — nothing to resolve.
            if ( committed )
                continue;
            if ( atTarget && !atOriginal )
                toRollBack.emplace_back( original, target ); // stranded cold file
        }
        // anything else (unmoved, or operator already intervened) needs no action
    }

    for ( const auto &[original, target] : toRollBack )
    {
        // archive recovery: target(cold) → original; restore recovery: original → target(cold)
        const std::string &from = isRestore ? original : target;
        const std::string &to = isRestore ? target : original;
        std::error_code moveEc;
        const fs::path parent = portable::pathFromUtf8( to ).parent_path();
        if ( !parent.empty() )
            fs::create_directories( parent, moveEc );
        fs::rename( portable::pathFromUtf8( from ), portable::pathFromUtf8( to ), moveEc );
        if ( moveEc )
        {
            unresolvedMoves = true;
            *error = "crash recovery could not move " + from + " back to " + to + ": " + moveEc.message();
        }
    }
    if ( unresolvedMoves )
        return false;

    fs::remove( portable::pathFromUtf8( journalPath ), ec );
    if ( ec )
    {
        *error = "crash recovery completed but the journal cannot be deleted: " + ec.message();
        return false;
    }
    return true;
}

} // namespace

ArchiveResult archiveOutputs( const std::vector<OutputRecord> &records,
                              const ArchiveRequest &request,
                              const std::string &ledgerPath )
{
    ArchiveResult result;

    if ( request.coldDir.empty() )
    {
        result.errorCode = "invalid-path";
        result.error = "archive needs a cold directory";
        return result;
    }
    if ( records.empty() )
    {
        result.errorCode = "invalid-state";
        result.error = "no candidate records selected for archiving";
        return result;
    }

    // Eligibility + budget checks BEFORE any disk effect (typed refusals).
    // The batch budget is METADATA-first: an oversized batch refuses
    // without touching the files.
    if ( static_cast<int>( records.size() ) > kMaxArchiveFiles )
    {
        result.errorCode = "budget";
        result.error = "archive batch exceeds " + std::to_string( kMaxArchiveFiles ) + " files";
        return result;
    }
    // Duplicate cold targets refuse typed before anything moves (two
    // records mapping to one cold filename would silently overwrite).
    // The same refusal covers PRE-EXISTING files at the cold targets:
    // POSIX rename silently REPLACES an existing file, and overwritten
    // foreign bytes are unrecoverable — nothing may be destroyed by an
    // archive run (adversarial review R2-1).
    {
        std::set<std::string> seenTargets;
        for ( const OutputRecord &record : records )
        {
            if ( !seenTargets.insert( coldRelativePathFor( record ) ).second )
            {
                result.errorCode = "invalid-state";
                result.error = "duplicate archive target: " + record.assetId;
                return result;
            }
        }
        for ( const OutputRecord &record : records )
        {
            const fs::path target = portable::pathFromUtf8( portable::absolutePathUtf8( request.coldDir ) ) /
                                    portable::pathFromUtf8( coldRelativePathFor( record ) );
            std::error_code ec;
            const fs::file_type existing = fs::symlink_status( target, ec ).type();
            // Regular files and symlinks are DATA a rename would silently
            // destroy — refused here. A pre-existing DIRECTORY at the target
            // is left to the move itself, which fails with EISDIR and drives
            // the batch rollback (that failure class is the deterministic
            // mid-batch rollback trigger in the unit tests).
            if ( existing == fs::file_type::regular || existing == fs::file_type::symlink )
            {
                result.errorCode = "invalid-state";
                result.error = "cold target already exists: " + portable::pathToUtf8( target ) +
                               " (asset " + record.assetId + ")";
                return result;
            }
        }
    }
    long long budgetBytes = 0;
    for ( const OutputRecord &record : records )
        budgetBytes += record.sizeBytes > 0 ? record.sizeBytes : 0;
    if ( budgetBytes > kMaxArchiveTotalBytes )
    {
        result.errorCode = "budget";
        result.error = "archive batch exceeds the 2 GiB budget";
        return result;
    }
    long long totalBytes = 0;
    // EN-06-F04: resolved byte sizes per record (metadata size when known,
    // statted on-disk size otherwise) reused for the plan rows below.
    std::vector<long long> resolvedSizes;
    resolvedSizes.reserve( records.size() );
    for ( const OutputRecord &record : records )
    {
        if ( record.state == OutputState::Archived )
        {
            result.errorCode = "invalid-state";
            result.error = "already archived: " + record.assetId;
            return result;
        }
        if ( record.state == OutputState::Orphaned )
        {
            result.errorCode = "invalid-state";
            result.error = "backing file missing (orphaned): " + record.assetId;
            return result;
        }
        if ( record.state != OutputState::Committed && record.state != OutputState::Temp )
        {
            result.errorCode = "invalid-state";
            result.error = "unsupported state for archive: " + record.assetId;
            return result;
        }
        if ( record.lineageReferenced && !request.force )
        {
            result.errorCode = "referenced";
            result.error = "lineage-referenced output refuses archive without --force: " + record.assetId;
            return result;
        }
        if ( record.path.empty() )
        {
            result.errorCode = "invalid-state";
            result.error = "record without backing path: " + record.assetId;
            return result;
        }
        // Self-archival guard: the cold dir must not contain the original.
        if ( pathInside( record.path, request.coldDir ) )
        {
            result.errorCode = "invalid-path";
            result.error = "cold directory contains the original file of " + record.assetId;
            return result;
        }
        std::error_code ec;
        if ( !fs::exists( portable::pathFromUtf8( record.path ), ec ) || ec )
        {
            result.errorCode = "io";
            result.error = "backing file missing: " + record.path + " (" + record.assetId + ")";
            return result;
        }
        // EN-06-F04: a record with an unknown metadata size (sizeBytes <= 0)
        // contributes its REAL on-disk size here — the metadata-first budget
        // check above would otherwise count it as zero and a batch of
        // unknown-size files could sail past the 2 GiB cap. stat() is
        // read-only, so the "no disk effect before the budget" contract
        // holds; the refusal is typed ("budget") like the metadata check.
        long long bytes = record.sizeBytes;
        if ( bytes <= 0 )
        {
            bytes = static_cast<long long>(
                fs::file_size( portable::pathFromUtf8( record.path ), ec ) );
            if ( ec )
            {
                result.errorCode = "io";
                result.error = "cannot size backing file: " + record.path + " (" + record.assetId + ")";
                return result;
            }
        }
        totalBytes += bytes;
        resolvedSizes.push_back( bytes );
        if ( totalBytes > kMaxArchiveTotalBytes )
        {
            result.errorCode = "budget";
            result.error = "archive batch exceeds the 2 GiB budget";
            return result;
        }
    }

    result.totalBytes = totalBytes;
    for ( size_t i = 0; i < records.size(); ++i )
    {
        const OutputRecord &record = records[i];
        ArchiveFileResult row;
        row.assetId = record.assetId;
        row.executionId = record.executionId;
        row.originalPath = record.path;
        row.coldRelativePath = coldRelativePathFor( record );
        // EN-06-F04: unknown-size records report their statted real size,
        // not a misleading 0.
        row.bytes = resolvedSizes[i];
        result.archived.push_back( std::move( row ) );
    }

    if ( request.dryRun )
    {
        // Dry-run is a pure plan: nothing moved, nothing written.
        result.ok = true;
        return result;
    }

    // Load the ledger FIRST so a malformed/foreign ledger fails before any
    // move (fail closed).
    ArchiveLedger ledger;
    if ( !loadArchiveLedger( ledgerPath, ledger ) )
    {
        result.errorCode = "ledger";
        result.error = "archive ledger is malformed or foreign: " + ledgerPath;
        return result;
    }

    const std::string coldRoot = portable::absolutePathUtf8( request.coldDir );
    // The ledger binds one cold dir (restore resolves every row through
    // it): a second archive pointing at a DIFFERENT cold dir would orphan
    // the earlier rows (their files stay in the old dir the ledger no
    // longer names) — refuse typed instead (adversarial review R2-7).
    if ( !ledger.entries.empty() && !ledger.coldDir.empty() &&
         portable::pathToUtf8( portable::pathFromUtf8( ledger.coldDir ).lexically_normal() ) !=
             portable::pathToUtf8( portable::pathFromUtf8( coldRoot ).lexically_normal() ) )
    {
        result.errorCode = "invalid-state";
        result.error = "ledger already bound to cold dir " + ledger.coldDir +
                       "; restore its entries or clear the ledger first";
        return result;
    }
    // Crash recovery before ANY new transaction (#2837): a surviving
    // journal means the last batch died mid-transaction. Refuse to stack a
    // new transaction on unresolved state.
    {
        std::string recoveryError;
        if ( !recoverArchiveJournal( coldRoot, ledger, &recoveryError ) )
        {
            result.errorCode = "crash-recovery";
            result.error = "unresolved archive journal: " + recoveryError +
                           "; inspect the cold dir manually or restore ledger consistency first";
            return result;
        }
    }

    std::vector<std::string> createdDirs;
    std::vector<std::pair<std::string, std::string>> moved; // <from, to>
    // The manifest bytes that existed before this batch (empty = none);
    // rollback restores them, or removes the freshly written manifest — a
    // failed batch never destroys a pre-existing manifest (R2-3).
    std::string previousManifestBytes;
    auto rollback = [&]( const std::string &stage, const std::string &detail )
    {
        bool rollbackFailed = false;
        std::error_code ec;
        for ( const auto &[from, to] : moved )
        {
            const bool injectedFailure = SICNU_FAULT_POINT( "output_retention.rollbackRename" );
            if ( !injectedFailure )
                fs::rename( portable::pathFromUtf8( to ), portable::pathFromUtf8( from ), ec );
            if ( injectedFailure || ec )
            {
                rollbackFailed = true;
                result.error += "; rollback failed for " + to + ": " +
                                ( injectedFailure ? std::string( "injected fault" ) : ec.message() );
            }
            else
            {
                result.rolledBack++;
            }
        }
        removeCreatedDirsBestEffort( createdDirs, coldRoot );
        if ( !result.manifestPath.empty() )
        {
            if ( !previousManifestBytes.empty() )
            {
                // Atomic restore (X-EN-04-F25): even inside rollback, the
                // manifest rewrite must not truncate-in-place — a crash
                // mid-restore would otherwise destroy the very evidence the
                // rollback exists to preserve.
                const std::string bytesCopy = previousManifestBytes;
                try
                {
                    sicnu::geo::atomic_fs::writeFileAtomic( result.manifestPath,
                                                            [&bytesCopy]( const std::string &staged ) {
                        std::ofstream restoreOut( portable::pathFromUtf8( staged ), std::ios::binary | std::ios::trunc );
                        restoreOut.write( bytesCopy.data(), static_cast<std::streamsize>( bytesCopy.size() ) );
                        restoreOut.close();
                        if ( !restoreOut )
                            throw std::runtime_error( "manifest rollback rewrite failed" );
                    } );
                }
                catch ( const std::exception & )
                {
                    rollbackFailed = true;
                    result.error += "; rollback failed to restore the cold manifest " + result.manifestPath;
                }
            }
            else
            {
                fs::remove( portable::pathFromUtf8( result.manifestPath ), ec );
                if ( ec )
                {
                    rollbackFailed = true;
                    result.error += "; rollback failed to remove the new cold manifest " + result.manifestPath + ": " + ec.message();
                }
            }
        }
        if ( rollbackFailed )
        {
            result.error += "; transaction journal retained for recovery: " + archiveJournalPath( coldRoot );
        }
        else
        {
            std::error_code journalEc;
            fs::remove( portable::pathFromUtf8( archiveJournalPath( coldRoot ) ), journalEc );
        }
        result.errorCode = stage;
        result.error += detail.empty() ? std::string() : ("; " + detail);
        result.archived.clear();
        result.manifestPath.clear();
        result.manifestSha256.clear();
        return result;
    };

    // Write-ahead intent journal: from this point until the ledger commit
    // deletes it, a crash leaves recoverable evidence of every planned move.
    // The cold root itself may not exist yet on a first-ever archive — the
    // journal cannot be written into a missing directory.
    {
        std::error_code coldEc;
        fs::create_directories( portable::pathFromUtf8( coldRoot ), coldEc );
        if ( coldEc )
            return rollback( "io", "cannot create the cold dir " + coldRoot + ": " + coldEc.message() );
    }
    {
        std::vector<std::pair<std::string, std::string>> planned;
        for ( const ArchiveFileResult &row : result.archived )
            planned.emplace_back( row.originalPath,
                                  portable::pathToUtf8( portable::pathFromUtf8( coldRoot ) /
                                                        portable::pathFromUtf8( row.coldRelativePath ) ) );
        if ( !writeJsonFileAtomically( archiveJournalPath( coldRoot ), archiveJournalToJson( planned, "archive" ), nullptr ) )
            return rollback( "journal", "cannot write the archive intent journal — refusing to move files unjournalled" );
    }

    for ( ArchiveFileResult &row : result.archived )
    {
        const fs::path target = portable::pathFromUtf8( coldRoot ) / portable::pathFromUtf8( row.coldRelativePath );
        std::error_code ec;
        const fs::path parent = target.parent_path();
        if ( !pathInside( portable::pathToUtf8( parent ), coldRoot ) )
            return rollback( "invalid-path", "target escapes the cold dir: " + row.coldRelativePath );
        // Only dirs THIS batch created may be removed on rollback — a
        // pre-existing cold dir (the user chose it) stays (R2-8).
        const bool parentExisted = fs::exists( parent, ec );
        fs::create_directories( parent, ec );
        if ( ec )
            return rollback( "io", "cannot create " + portable::pathToUtf8( parent ) + ": " + ec.message() );
        const std::string parentUtf8 = portable::pathToUtf8( parent );
        if ( !parentExisted &&
             std::find( createdDirs.begin(), createdDirs.end(), parentUtf8 ) == createdDirs.end() )
            createdDirs.push_back( parentUtf8 );
        fs::rename( portable::pathFromUtf8( row.originalPath ), target, ec );
        if ( ec )
            return rollback( "io",
                             "move failed for " + row.originalPath + " -> " + portable::pathToUtf8( target ) +
                                 ": " + ec.message() );
        moved.emplace_back( row.originalPath, portable::pathToUtf8( target ) );
        // Manifest facts come from the MOVED file (the record's mirror
        // sizeBytes can drift from reality; `outputs verify` compares the
        // manifest against the actual cold bytes).
        std::error_code sizeEc;
        const long long realBytes = static_cast<long long>( fs::file_size( target, sizeEc ) );
        if ( !sizeEc )
            row.bytes = realBytes;
        row.sha256 = sha256HexFile( portable::pathToUtf8( target ) );
        // #2766 fail-closed: a moved file that cannot be hashed (vanishing
        // media, ACP-mangled path before the portable conversion, IO fault)
        // must not enter the manifest as an "ok" row — its empty digest
        // could never verify, making the archive unexportable after the
        // fact. Roll the batch back instead.
        if ( row.sha256.empty() )
            return rollback( "io", "moved file could not be hashed: " + portable::pathToUtf8( target ) );
    }

    // Batch manifest (export-manifest vocabulary; `outputs verify` works on
    // the cold dir unchanged). The manifest describes the WHOLE cold dir,
    // not only this batch: previous rows are kept (rows this batch would
    // replace cannot exist — pre-existing cold targets are refused), so
    // verify keeps describing earlier batches too. Previous bytes are
    // staged for exact restoration on rollback (R2-3).
    const std::string manifestPath = portable::pathToUtf8( portable::pathFromUtf8( coldRoot ) / "manifest.json" );
    {
        std::ifstream previousIn( portable::pathFromUtf8( manifestPath ), std::ios::binary );
        if ( previousIn )
        {
            // EN-06-F12: do not slurp a manifest larger than parseBounded accepts.
            previousIn.seekg( 0, std::ios::end );
            const std::streamoff previousBytes = previousIn.tellg();
            if ( previousBytes < 0 || previousBytes > 8 * 1024 * 1024 )
                return rollback( "ledger", "cold manifest exceeds 8MiB: " + manifestPath );
            previousIn.seekg( 0 );
            previousManifestBytes.assign( ( std::istreambuf_iterator<char>( previousIn ) ),
                                          std::istreambuf_iterator<char>() );
        }
    }
    std::vector<ArchiveFileResult> manifestRows = result.archived;
    if ( !previousManifestBytes.empty() )
    {
        const auto previous = parseManifestJson( previousManifestBytes );
        if ( previous )
        {
            std::set<std::string> batchPaths;
            for ( const ArchiveFileResult &row : result.archived )
                batchPaths.insert( row.coldRelativePath );
            for ( const ManifestEntry &entry : previous->entries )
            {
                if ( entry.status != "ok" || batchPaths.count( entry.file ) > 0 )
                    continue;
                ArchiveFileResult row;
                row.assetId = entry.assetId;
                row.executionId = entry.executionId;
                row.originalPath = entry.sourcePath;
                row.coldRelativePath = entry.file;
                row.bytes = entry.bytes;
                row.sha256 = entry.sha256;
                manifestRows.push_back( std::move( row ) );
            }
        }
    }
    if ( !writeJsonFileAtomically( manifestPath,
                                   manifestToJson( coldRoot, manifestRows ), &result.error ) )
        return rollback( "ledger", result.error );
    result.manifestPath = manifestPath;
    result.manifestSha256 = sha256HexFile( manifestPath );

    // Ledger append + atomic save. A ledger failure rolls the moves back —
    // moved files without a recorded path would be unreachable for restore.
    for ( const ArchiveFileResult &row : result.archived )
    {
        ArchiveLedgerEntry entry;
        entry.assetId = row.assetId;
        entry.executionId = row.executionId;
        entry.originalPath = row.originalPath;
        entry.coldRelativePath = row.coldRelativePath;
        entry.archivedAtMs = request.nowMs;
        entry.manifestSha256 = result.manifestSha256;
        for ( const OutputRecord &record : records )
            if ( record.assetId == row.assetId && record.executionId == row.executionId )
                entry.kind = record.kind;
        entry.sizeBytes = row.bytes;
        ledger.entries.push_back( std::move( entry ) );
    }
    ledger.coldDir = coldRoot;
    if ( !saveArchiveLedger( ledgerPath, ledger ) )
        return rollback( "ledger", "cannot save " + ledgerPath );

    // Commit point passed: the transaction is durable, the journal is
    // vestigial. A crash between here and deletion is harmless — recovery
    // finds every row already in the ledger and just removes the journal.
    {
        std::error_code journalEc;
        fs::remove( portable::pathFromUtf8( archiveJournalPath( coldRoot ) ), journalEc );
    }

    result.ok = true;
    return result;
}

RestoreResult restoreOutputs( const std::vector<std::string> &assetIds,
                              const std::string &ledgerPath,
                              const RestoreRequest &request )
{
    (void) request; // reserved for restore-side options (no policy today)
    RestoreResult result;

    ArchiveLedger ledger;
    if ( !loadArchiveLedger( ledgerPath, ledger ) )
    {
        result.errorCode = "ledger";
        result.error = "archive ledger is malformed or foreign: " + ledgerPath;
        return result;
    }
    // A missing/empty ledger means no archive history exists: every
    // requested asset is an unknown id (E-6, not an execution failure).
    if ( ledger.entries.empty() )
    {
        result.errorCode = "unknown-asset";
        result.error = "no archive history (ledger missing or empty): " + ledgerPath;
        return result;
    }
    if ( ledger.coldDir.empty() )
    {
        result.errorCode = "ledger";
        result.error = "archive ledger carries no cold directory";
        return result;
    }

    // Resolve every requested asset BEFORE any move (typed unknown-asset
    // refusal).
    std::vector<const ArchiveLedgerEntry *> selected;
    for ( const std::string &assetId : assetIds )
    {
        const ArchiveLedgerEntry *found = nullptr;
        for ( const ArchiveLedgerEntry &entry : ledger.entries )
        {
            if ( entry.assetId == assetId )
            {
                found = &entry;
                break;
            }
        }
        if ( !found )
        {
            result.errorCode = "unknown-asset";
            result.error = "asset is not in the archive ledger: " + assetId;
            return result;
        }
        selected.push_back( found );
    }

    const std::string coldRoot = portable::absolutePathUtf8( ledger.coldDir );
    // Same crash-recovery gate as archive (#2837): a surviving journal means
    // the last transaction (either direction) died incomplete — resolve or
    // refuse before touching anything.
    {
        std::string recoveryError;
        if ( !recoverArchiveJournal( coldRoot, ledger, &recoveryError ) )
        {
            result.errorCode = "crash-recovery";
            result.error = "unresolved archive journal: " + recoveryError;
            return result;
        }
    }
    std::vector<std::pair<std::string, std::string>> moved; // <cold, original>
    // Cold-manifest bytes before this restore (staged below, right before
    // the rewrite). If the ledger save fails AFTER the manifest was
    // rewritten, rollback moves the files back into the cold dir — the
    // manifest must then describe them again, otherwise `outputs verify`
    // would no longer list files that are back in cold storage.
    std::string previousManifestBytes;
    bool manifestRewritten = false;
    bool previousManifestExisted = false;
    auto rollback = [&]( const std::string &stage, const std::string &detail )
    {
        bool rollbackFailed = false;
        if ( manifestRewritten && previousManifestExisted )
        {
            const std::string manifestToRestore = portable::pathToUtf8(
                portable::pathFromUtf8( coldRoot ) / "manifest.json" );
            // Atomic rewrite (X-EN-04-F25): a crash mid-restore must not
            // destroy the manifest evidence the rollback exists to preserve.
            const std::string bytesCopy = previousManifestBytes;
            try
            {
                sicnu::geo::atomic_fs::writeFileAtomic( manifestToRestore,
                                                        [&bytesCopy]( const std::string &staged ) {
                    std::ofstream restoreOut( portable::pathFromUtf8( staged ), std::ios::binary | std::ios::trunc );
                    restoreOut.write( bytesCopy.data(), static_cast<std::streamsize>( bytesCopy.size() ) );
                    restoreOut.close();
                    if ( !restoreOut )
                        throw std::runtime_error( "manifest rollback rewrite failed" );
                } );
            }
            catch ( const std::exception & )
            {
                rollbackFailed = true;
                result.error += "; rollback failed to restore the cold manifest " + manifestToRestore;
            }
        }
        else if ( manifestRewritten )
        {
            // No manifest existed before this restore: drop the one this
            // restore wrote so the rolled-back cold dir is as it was.
            std::error_code removeEc;
            fs::remove( portable::pathFromUtf8( coldRoot ) / "manifest.json", removeEc );
            if ( removeEc )
            {
                rollbackFailed = true;
                result.error += "; rollback failed to remove the new cold manifest: " + removeEc.message();
            }
        }
        std::error_code ec;
        for ( const auto &[from, to] : moved )
        {
            const bool injectedFailure = SICNU_FAULT_POINT( "output_retention.rollbackRename" );
            if ( !injectedFailure )
                fs::rename( portable::pathFromUtf8( to ), portable::pathFromUtf8( from ), ec );
            if ( injectedFailure || ec )
            {
                rollbackFailed = true;
                result.error += "; rollback failed for " + to + ": " +
                                ( injectedFailure ? std::string( "injected fault" ) : ec.message() );
            }
            else
            {
                result.rolledBack++;
            }
        }
        if ( rollbackFailed )
        {
            result.error += "; transaction journal retained for recovery: " + archiveJournalPath( coldRoot );
        }
        else
        {
            std::error_code journalEc;
            fs::remove( portable::pathFromUtf8( archiveJournalPath( coldRoot ) ), journalEc );
        }
        result.errorCode = stage;
        result.error += detail.empty() ? std::string() : ("; " + detail);
        result.restored.clear();
        return result;
    };

    // Overwrite guard (R2-2) BEFORE any move: if a file already exists at
    // an original path (e.g. the same job re-ran and re-created the
    // output), restore would silently REPLACE it — refuse typed instead.
    for ( const ArchiveLedgerEntry *entry : selected )
    {
        std::error_code ec;
        if ( fs::symlink_status( portable::pathFromUtf8( entry->originalPath ), ec ).type() !=
             fs::file_type::not_found )
        {
            result.errorCode = "invalid-state";
            result.error = "restore target already exists: " + entry->originalPath +
                           " (asset " + entry->assetId + ")";
            return result;
        }
    }
    // Write-ahead restore journal: rows in canonical (original, target)
    // form — the recovery direction flag decides which side is "home".
    {
        std::error_code coldEc;
        fs::create_directories( portable::pathFromUtf8( coldRoot ), coldEc );
    }
    {
        std::vector<std::pair<std::string, std::string>> planned;
        for ( const ArchiveLedgerEntry *entry : selected )
            planned.emplace_back( entry->originalPath,
                                  portable::pathToUtf8( ( portable::pathFromUtf8( coldRoot ) /
                                                          portable::pathFromUtf8( entry->coldRelativePath ) )
                                                          .lexically_normal() ) );
        if ( !writeJsonFileAtomically( archiveJournalPath( coldRoot ), archiveJournalToJson( planned, "restore" ), nullptr ) )
        {
            result.errorCode = "journal";
            result.error = "cannot write the restore intent journal — refusing to move files unjournalled";
            return result;
        }
    }

    for ( const ArchiveLedgerEntry *entry : selected )
    {
        // Traversal guard (adversarial-review target): the recorded
        // relative path must stay inside the ledger's cold dir, and the
        // restore target must NOT resolve inside the cold dir.
        const fs::path source = portable::pathFromUtf8( coldRoot ) / portable::pathFromUtf8( entry->coldRelativePath );
        const std::string sourceUtf8 = portable::pathToUtf8( source.lexically_normal() );
        if ( !pathInside( sourceUtf8, coldRoot ) )
            return rollback( "invalid-path", "ledger path escapes the cold dir: " + entry->coldRelativePath );
        if ( pathInside( entry->originalPath, coldRoot ) )
            return rollback( "invalid-path", "original path resolves inside the cold dir: " + entry->originalPath );
        std::error_code ec;
        if ( fs::is_symlink( fs::symlink_status( source, ec ) ) )
            return rollback( "invalid-path", "ledger path is a symlink: " + entry->coldRelativePath );
        if ( !fs::exists( source, ec ) || ec )
            return rollback( "io", "archived file missing: " + sourceUtf8 );
        const fs::path target = portable::pathFromUtf8( entry->originalPath );
        fs::create_directories( target.parent_path(), ec );
        if ( ec )
            return rollback( "io", "cannot create " + portable::pathToUtf8( target.parent_path() ) + ": " + ec.message() );
        fs::rename( source, target, ec );
        if ( ec )
            return rollback( "io",
                             "restore move failed for " + sourceUtf8 + " -> " + entry->originalPath + ": " + ec.message() );
        moved.emplace_back( sourceUtf8, entry->originalPath );
        result.restored.push_back( *entry );
    }

    // Rewrite the cold manifest without the restored entries so `outputs
    // verify <coldDir>` keeps describing reality; then drop the ledger rows.
    auto isRestored = [&]( const ArchiveLedgerEntry &entry )
    {
        for ( const ArchiveLedgerEntry &restored : result.restored )
            if ( restored.assetId == entry.assetId )
                return true;
        return false;
    };
    std::vector<ArchiveFileResult> remaining;
    std::set<std::string> missingColdFiles;
    for ( const ArchiveLedgerEntry &entry : ledger.entries )
    {
        if ( isRestored( entry ) )
            continue;
        ArchiveFileResult row;
        row.assetId = entry.assetId;
        row.executionId = entry.executionId;
        row.originalPath = entry.originalPath;
        row.coldRelativePath = entry.coldRelativePath;
        row.bytes = entry.sizeBytes;
        const std::string coldFile = portable::pathToUtf8(
            portable::pathFromUtf8( coldRoot ) / portable::pathFromUtf8( entry.coldRelativePath ) );
        row.sha256 = sha256HexFile( coldFile );
        // A cold file deleted out-of-band must not be asserted as ok with an
        // empty digest — mark it missing (the verifier skips non-ok rows).
        if ( row.sha256.empty() )
            missingColdFiles.insert( row.coldRelativePath );
        remaining.push_back( std::move( row ) );
    }
    const std::string manifestPath = portable::pathToUtf8( portable::pathFromUtf8( coldRoot ) / "manifest.json" );
    {
        std::ifstream previousIn( portable::pathFromUtf8( manifestPath ), std::ios::binary );
        if ( previousIn )
        {
            previousManifestExisted = true;
            // EN-06-F12: the rollback copy must not load an unbounded file.
            previousIn.seekg( 0, std::ios::end );
            const std::streamoff previousBytes = previousIn.tellg();
            if ( previousBytes < 0 || previousBytes > 8 * 1024 * 1024 )
                return rollback( "ledger", "cold manifest exceeds 8MiB: " + manifestPath );
            previousIn.seekg( 0 );
            previousManifestBytes.assign( ( std::istreambuf_iterator<char>( previousIn ) ),
                                          std::istreambuf_iterator<char>() );
        }
    }
    std::string manifestError;
    if ( !writeJsonFileAtomically( manifestPath,
                                   manifestToJson( coldRoot, remaining, &missingColdFiles ),
                                   &manifestError ) )
        return rollback( "ledger", manifestError );
    manifestRewritten = true;

    std::vector<ArchiveLedgerEntry> kept;
    for ( const ArchiveLedgerEntry &entry : ledger.entries )
        if ( !isRestored( entry ) )
            kept.push_back( entry );
    ledger.entries = std::move( kept );
    if ( !saveArchiveLedger( ledgerPath, ledger ) )
        return rollback( "ledger", "cannot save " + ledgerPath );

    // Commit point passed: the restore is durable, the journal is vestigial
    // (recovery would find every row absent from the ledger and skip it).
    {
        std::error_code journalEc;
        fs::remove( portable::pathFromUtf8( archiveJournalPath( coldRoot ) ), journalEc );
    }

    result.ok = true;
    return result;
}

std::vector<OutputRecord> applyArchiveOverlay( std::vector<OutputRecord> records,
                                               const ArchiveLedger &ledger )
{
    for ( OutputRecord &record : records )
    {
        if ( record.state != OutputState::Orphaned )
            continue; // only a vanished original projects as archived
        for ( const ArchiveLedgerEntry &entry : ledger.entries )
        {
            if ( entry.assetId != record.assetId )
                continue;
            record.state = OutputState::Archived;
            record.path = ledger.coldDir + "/" + entry.coldRelativePath;
            break;
        }
    }
    return records;
}

// ── Phase-4 (WP A): cold-dir query interface ─────────────────────────────

namespace
{

/// Presence half of the cold-copy contract, shared by verifyColdCopy and
/// archivedListState: the recorded relative path must resolve INSIDE the
/// cold dir (traversal guard, same discipline as restoreOutputs) as a
/// regular file whose FINAL component is not a symlink (symlink_status
/// does not follow). Intermediate-directory symlinks follow the
/// operator's own filesystem — the cold dir is user-named and trusted at
/// directory level; the trust boundary is the ledger's recorded relative
/// path (R2-9 documented trust model).
bool coldCopyPresent( const ArchiveLedger &ledger, const ArchiveLedgerEntry &entry,
                      ColdCopyStatus &status )
{
    if ( ledger.coldDir.empty() || entry.coldRelativePath.empty() )
    {
        status.error = "empty cold dir or relative path in the ledger";
        return false;
    }
    const fs::path coldRoot = portable::pathFromUtf8(
        portable::absolutePathUtf8( ledger.coldDir ) );
    const fs::path candidate = coldRoot / portable::pathFromUtf8( entry.coldRelativePath );
    if ( !pathInside( portable::pathToUtf8( candidate ), portable::absolutePathUtf8( ledger.coldDir ) ) )
    {
        status.error = "ledger path escapes the cold dir: " + entry.coldRelativePath;
        return false;
    }
    std::error_code typeEc;
    const fs::file_status typeStatus = fs::symlink_status( candidate, typeEc );
    if ( typeEc || typeStatus.type() != fs::file_type::regular )
    {
        status.error = "cold path is a symlink or not a regular file: " + entry.coldRelativePath;
        return false;
    }
    status.present = true;
    status.coldPath = portable::pathToUtf8( candidate );
    return true;
}

} // namespace

bool loadArchiveLedgerNearStore( const std::string &storePath, ArchiveLedger &out,
                                 std::string *loadedPathOut )
{
    out = ArchiveLedger{};
    if ( loadedPathOut )
        loadedPathOut->clear();
    for ( const std::string &candidate : archiveLedgerPathsForStore( storePath ) )
    {
        std::error_code ec;
        if ( !fs::exists( portable::pathFromUtf8( candidate ), ec ) || ec )
            continue;
        // The file is THE ledger for this project: a malformed one fails
        // closed instead of silently downgrading to the no-archive case.
        if ( !loadArchiveLedger( candidate, out ) )
            return false;
        if ( loadedPathOut )
            *loadedPathOut = candidate;
        return true;
    }
    return true; // no ledger anywhere — the normal phase-1..3 case
}

std::optional<ArchiveLedgerEntry> findArchiveEntry( const ArchiveLedger &ledger,
                                                    const std::string &executionId,
                                                    const std::string &assetId )
{
    for ( const ArchiveLedgerEntry &entry : ledger.entries )
        if ( entry.assetId == assetId && entry.executionId == executionId )
            return entry;
    return std::nullopt;
}

ColdCopyStatus verifyColdCopy( const ArchiveLedger &ledger, const ArchiveLedgerEntry &entry )
{
    ColdCopyStatus status;
    if ( !coldCopyPresent( ledger, entry, status ) )
        return status;

    std::error_code sizeEc;
    const long long actualSize =
        static_cast<long long>( fs::file_size( portable::pathFromUtf8( status.coldPath ), sizeEc ) );
    if ( sizeEc )
    {
        status.error = "cold copy is not readable: " + status.coldPath;
        return status;
    }
    status.sizeBytes = actualSize;
    status.sha256 = sha256HexFile( status.coldPath );
    if ( status.sha256.empty() )
    {
        status.error = "cold copy could not be hashed: " + status.coldPath;
        return status;
    }

    // The archive proof: the cold batch manifest must declare this file
    // with the size and digest the copy actually carries.
    const fs::path manifestPath = portable::pathFromUtf8(
        portable::absolutePathUtf8( ledger.coldDir ) ) / "manifest.json";
    std::ifstream in( manifestPath, std::ios::binary );
    if ( !in )
    {
        status.verified = false;
        status.error = "cold manifest is missing: " + portable::pathToUtf8( manifestPath );
        return status;
    }
    // EN-06-F12: size-cap before the full read. parseBounded cannot bound
    // a string that is already resident.
    in.seekg( 0, std::ios::end );
    const std::streamoff manifestBytes = in.tellg();
    if ( manifestBytes < 0 || manifestBytes > 8 * 1024 * 1024 )
    {
        status.verified = false;
        status.error = "cold manifest exceeds 8MiB: " + portable::pathToUtf8( manifestPath );
        return status;
    }
    in.seekg( 0 );
    std::string text( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
    const std::optional<Manifest> manifest = parseManifestJson( text );
    if ( !manifest )
    {
        status.verified = false;
        status.error = "cold manifest is malformed: " + portable::pathToUtf8( manifestPath );
        return status;
    }
    for ( const ManifestEntry &declared : manifest->entries )
    {
        if ( declared.file != entry.coldRelativePath || declared.status != "ok" )
            continue;
        if ( declared.bytes != status.sizeBytes )
        {
            status.verified = false;
            status.error = "cold copy size mismatch: " + std::to_string( status.sizeBytes )
                           + " bytes on disk, " + std::to_string( declared.bytes ) + " in manifest";
            return status;
        }
        if ( declared.sha256 != status.sha256 )
        {
            status.verified = false;
            status.error = "cold copy sha256 mismatch against the manifest";
            return status;
        }
        status.verified = true;
        return status;
    }
    status.verified = false;
    status.error = "cold manifest has no ok entry for " + entry.coldRelativePath;
    return status;
}

std::string archivedListState( const OutputRecord &record, const ArchiveLedger &ledger )
{
    if ( record.state != OutputState::Archived )
        return outputStateToString( record.state );
    // The (executionId, assetId) lookup — the same key the resolver and
    // exporter use, not an assetId-only scan (R2-10).
    if ( const std::optional<ArchiveLedgerEntry> entry =
             findArchiveEntry( ledger, record.executionId, record.assetId ) )
    {
        ColdCopyStatus status;
        if ( !coldCopyPresent( ledger, *entry, status ) )
            return "archived-missing";
        return "archived";
    }
    // No ledger row — the overlay would not have projected this record;
    // keep the plain wire name rather than inventing a state.
    return "archived";
}

} // namespace sicnu::outputs
