// mcp_resources.h — MCP `resources/*` support for generated outputs
// (Outputs management track, GOAL 05 / WP-B). No QGIS dependency: URI
// parsing, listing pagination and bounded reads live here (Qt Core only,
// via ExecutionId's wire form); src/agent/mcp_server.cpp adapts them to
// JSON-RPC and collects the record snapshot.
//
// URI scheme (GOAL autonomy default 1):
//   exp-rs://outputs/{executionId}/{assetId}   one artifact
//   exp-rs://outputs/recent                    the most recent artifacts
//
// Read contract: files ≤ kMaxResourceBlobBytes go out as one base64 blob
// (with sha256); larger files answer with the export manifest + chunked-read
// guidance instead of the bytes. Out-of-scope URIs are INVALID_PARAMS
// (-32602); a URI inside scope whose file is missing is RESOURCE_MISSING
// (-32001, implementation-defined MCP server-error range).
#pragma once

#include <json/json.h>

#include <functional>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace sicnu::outputs
{
struct OutputRecord;
struct ArchiveLedger;
}

namespace sicnu::agent
{

inline constexpr const char *kOutputUriScheme = "exp-rs://outputs";
inline constexpr long long kMaxResourceBlobBytes = 8LL * 1024 * 1024; // 8 MiB
inline constexpr int kMaxResourcesPage = 100;

/// Parsed `exp-rs://outputs/...` URI.
struct OutputResourceUri
{
  bool valid = false;
  /// True for the virtual "recent" collection.
  bool recent = false;
  std::string executionId;
  std::string assetId;
  std::string error; ///< set when !valid
};

OutputResourceUri parseOutputResourceUri( const std::string &uri );

/// One `resources/list` entry (MCP spec shape: uri/name/description/mimeType).
struct OutputResourceDescriptor
{
  std::string uri;
  std::string name;
  std::string description;
  std::string mimeType;
};

/// One page of the resource listing. Ordering matches OutputCatalog
/// (completedAtMs desc, assetId asc) so cursors stay stable.
struct OutputResourcePage
{
  std::vector<OutputResourceDescriptor> resources;
  int nextCursor = 0; ///< 0 = last page
};

/// Lists `resources` over a record snapshot. `limit` clamps to
/// [1, kMaxResourcesPage] (0 → 50); `cursor` from the previous page (0 =
/// first). `uriFor` builds the canonical URI of a record (exposed for tests).
OutputResourcePage listOutputResources( const std::vector<sicnu::outputs::OutputRecord> &records,
                                        int limit, int cursor );

std::string outputResourceUriFor( const sicnu::outputs::OutputRecord &record );

/// The two URI templates advertised by `resources/templates/list`.
Json::Value outputResourceTemplates();

/// Result of `resources/read` on one URI.
struct OutputResourceRead
{
  bool ok = false;
  /// -32602 (invalid uri) / -32001 (resource missing) when !ok.
  int errorCode = 0;
  std::string errorMessage;
  std::string uri;
  std::string mimeType;
  /// True when the bytes ride in `blobBase64` (file ≤ 8 MiB).
  bool blob = false;
  std::string blobBase64;
  std::string sha256;
  long long sizeBytes = 0;
  /// True when the file exceeded the blob cap: `manifestJson` carries the
  /// export manifest shape + chunked-read guidance instead of bytes.
  bool asManifest = false;
  Json::Value manifestJson = Json::Value( Json::objectValue );
  std::string readHint;
  /// Phase-4 (WP A): true when the bytes came from the archive ledger's
  /// verified cold copy (the live file had moved into the cold dir). The
  /// MCP contents element stays spec-shaped (uri/mimeType/blob|text) — this
  /// flag is the struct-level fact; the large-file manifest document also
  /// carries `archived: true` on the wire.
  bool archived = false;
};

/// Reads one output resource from the snapshot. The record's file must exist
/// and be a non-symlink regular file (missing or a symlink → RESOURCE_MISSING;
/// links are not followed) — unless a phase-4 archive ledger resolves the
/// record (see readOutputResourceWithLedger). Record lookup is by
/// (executionId, assetId) or the virtual recent collection (most recent
/// record). The archive ledger comes from the installed resolver
/// (setArchiveLedgerResolver); without one this is the historical
/// live-file-only behavior. Qt-free: streams the file in chunks.
OutputResourceRead readOutputResource( const std::vector<sicnu::outputs::OutputRecord> &records,
                                       const std::string &uri );

/// Phase-4 (WP A): readOutputResource with an EXPLICIT archive ledger. When
/// the record's live path is not a readable regular file and the ledger has
/// a matching (executionId, assetId) row, the cold copy is verified (size +
/// sha256 against the cold batch manifest — output_retention.h
/// verifyColdCopy) and served with `archived=true`. A missing cold copy or
/// a verification failure answers -32001 "resource missing" with the typed
/// reason; the bytes are never served unproven. A null ledger (or a record
/// with no ledger row) keeps the historical behavior byte-for-byte.
OutputResourceRead readOutputResourceWithLedger(
    const std::vector<sicnu::outputs::OutputRecord> &records, const std::string &uri,
    const sicnu::outputs::ArchiveLedger *ledger );

/// Ledger resolver hook for the service-wired readOutputResource overload.
/// The spatial-tool registration (governance_tools.cpp — every host that
/// registers the tool surface) installs a resolver that loads the current
/// workspace's `sicnu.output-archive/1` ledger next to the project; without
/// one (tests, headless tool-less use) the 2-arg overload stays
/// live-file-only. Returns false when no ledger applies.
using ArchiveLedgerResolver = std::function<bool( sicnu::outputs::ArchiveLedger &out )>;
void setArchiveLedgerResolver( ArchiveLedgerResolver resolver );

/// MIME type wire name for an output record (raster → image/tiff; GeoJSON →
/// application/geo+json; json/report/text → text/plain …). Exposed for tests.
std::string outputResourceMimeType( const sicnu::outputs::OutputRecord &record );

// ── Outputs management phase-2 (WP A): resource subscription + push ──────
//
// MCP resources/subscribe / resources/unsubscribe over the exp-rs://outputs
// space, plus the notification projection. The table and projector here are
// Qt-free and deterministic (the caller owns the clock), so tests drive the
// merge window with synthetic timestamps; src/agent/mcp_server.cpp adapts
// them to JSON-RPC and wires the DataManager lifecycle signals.
//
// Subscription targets (DECISIONS D-P1-4):
//   exp-rs://outputs/{executionId}/{assetId}   one artifact
//   exp-rs://outputs/{executionId}             every artifact of one run —
//       the pre-commit subscription form: a client watching a running task
//       subscribes before the asset ids exist and learns of new files
//       through the notifications. The virtual `recent` collection is NOT
//       subscribable (per-run watch is the intended granularity).

/// One outputs lifecycle event projected into a notification. `kind` is one
/// of "created" | "updated" | "discarded" | "archived" (archived has no
/// production trigger yet — DECISIONS D-P1-2).
struct OutputResourceEvent
{
    std::string uri;
    std::string kind;
    std::string executionId;
    std::string assetId;
};

/// Per-session subscription cap (GOAL autonomy default 2: breach answers
/// -32602 "too many subscriptions").
inline constexpr int kMaxSubscriptionsPerSession = 64;

/// Parsed subscription target: a concrete asset URI or the execution-level
/// collection URI of one run.
struct OutputSubscriptionTarget
{
    bool valid = false;
    /// True for the execution-level form (assetId empty).
    bool executionLevel = false;
    std::string executionId;
    std::string assetId;
    /// Canonical URI as subscribed.
    std::string uri;
    std::string error; ///< set when !valid
};

/// Parses a subscription target URI. Strict: only the two in-scope forms
/// above; `recent` and anything foreign is invalid with a typed reason.
OutputSubscriptionTarget parseOutputSubscriptionTarget( const std::string &uri );

/// True when a subscription URI matches an event: exact URI equality, or the
/// subscription is execution-level and the event belongs to that execution.
bool outputSubscriptionMatches( const std::string &subscribedUri, const OutputResourceEvent &event );

/// Session-keyed subscription table. Mutex-guarded: the DataManager wiring
/// may deliver lifecycle signals on the receiving thread while protocol
/// handlers run on the main loop (review rule: governance state locks
/// cross-thread access). Duplicate subscribe is idempotent.
class OutputSubscriptionTable
{
  public:
    /// Subscribes `session` to `uri`. Returns false only when the session
    /// already holds kMaxSubscriptionsPerSession subscriptions (the caller
    /// refuses with -32602 "too many subscriptions").
    bool subscribe( const std::string &session, const std::string &uri );

    /// Removes one subscription. Returns false when it did not exist.
    bool unsubscribe( const std::string &session, const std::string &uri );

    /// Drops every subscription of `session` (connection teardown).
    void dropSession( const std::string &session );

    /// True when any session holds a subscription matching `event` (exact
    /// URI or execution-level match).
    bool hasSubscriberForEvent( const OutputResourceEvent &event ) const;

    /// Number of subscriptions held by `session`.
    int subscriptionCount( const std::string &session ) const;

    /// Total subscription count (diagnostics/tests).
    size_t size() const;

  private:
    mutable std::mutex m_mutex;
    std::unordered_map<std::string, std::set<std::string>> m_bySession;
    std::unordered_map<std::string, std::set<std::string>> m_byUri;
};

/// One projected outbound notification.
struct OutputResourceNotification
{
    /// "notifications/resources/updated" or
    /// "notifications/resources/list_changed".
    std::string method;
    Json::Value params = Json::Value( Json::objectValue );
};

/// Coalescing window for notifications/resources/list_changed (GOAL autonomy
/// default 4: multiple events of one execution fold into one notification).
inline constexpr int kOutputListChangedMergeMs = 250;

/// Projects outputs lifecycle events into MCP resource notifications for the
/// subscribed set. `notifications/resources/updated` goes out immediately for
/// a matching event (payload {uri, kind, executionId, assetId} — GOAL
/// autonomy default 1); `notifications/resources/list_changed` is COALESCED
/// inside a 250 ms window anchored at the first pending event (GOAL autonomy
/// default 4): events arriving inside the window fold into the one pending
/// notification, which flushDue() emits once the anchor passed the window.
/// The clock is caller-owned so tests are deterministic.
class OutputNotificationProjector
{
  public:
    explicit OutputNotificationProjector( const OutputSubscriptionTable &table,
                                          long long mergeWindowMs = kOutputListChangedMergeMs );

    /// Projects one event. Returns the immediate notifications: one `updated`
    /// when any subscription matches (the stdio transport has one channel;
    /// multi-session transports fan out per session above this seam), and
    /// starts the list_changed window when one is not already pending.
    std::vector<OutputResourceNotification> project( const OutputResourceEvent &event, long long nowMs );

    /// Emits the coalesced list_changed once its window elapsed. Empty when
    /// nothing is pending or the window is still open.
    std::vector<OutputResourceNotification> flushDue( long long nowMs );

    /// True while a list_changed waits inside its window.
    bool pendingListChanged() const;

    /// Milliseconds until the pending list_changed is due (≤ 0 = due now;
    /// -1 = nothing pending). The server's timer uses it to re-arm itself:
    /// Qt coarse timers may wake up slightly early, so a flush that lands
    /// before the deadline must reschedule instead of dropping the event.
    long long pendingListChangedDueInMs( long long nowMs ) const;

  private:
    const OutputSubscriptionTable &m_table;
    long long m_mergeWindowMs = 250;
    /// Epoch-ms deadline of the pending list_changed; -1 = none pending.
    long long m_listChangedDeadlineMs = -1;
};

} // namespace sicnu::agent
