// src/processing/framework/run_record.h
//
// sicnu.run-record/1 — Qt-free persisted run record model (GOAL 04 WP A).
// One record = one Task Center execution observed at its terminal
// transition: the execution id (wire form "task-<taskId>", byte-frozen,
// execution_id.h), the algorithm id, a sanitized parameter summary, the
// terminal status, epoch-ms start/finish times, the committed-output count,
// lineage parents, the submitting surface and the pin timestamp. Records are
// stored in the workspace governance DB through run_record_store.h
// (additive sicnu_run_record table).
//
// Timestamp convention (governance-DB precedent #51): epoch milliseconds are
// WRITTEN to JSON as double and READ back through a double→qint64 hop —
// never through toInt()/asInt(), which zeroes values beyond 2^31 ms.
#pragma once

#include <json/json.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace sicnu::run_history
{

/// Wall-clock epoch milliseconds — the common time base of every field below.
inline long long runRecordNowMs()
{
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch() )
      .count();
}

/// Submitting surface — closed vocabulary (GOAL autonomy default 1).
enum class RunSurface
{
  Gui,
  Cli,
  Mcp,
  Pi
};

/// Canonical lower-case name of @p surface.
std::string runSurfaceName( RunSurface surface );

/// Canonical name → surface; std::nullopt for anything else.
std::optional<RunSurface> runSurfaceFromName( const std::string &name );

/// Task Center source-tag → surface mapping (DECISIONS D-08): the
/// interactive tags (gui/ui/dialog/toolbox/task_panel/module/guided_lab/app)
/// and the machinery/unknown tags (workflow/plane/dispatcher/empty) map to
/// Gui; "cli" → Cli; "mcp" → Mcp; the copilot tags "agent"/"pi" → Pi.
RunSurface runSurfaceFromSourceTag( const std::string &sourceTag );

/// One sanitized parameter summary entry: key name + JSON type name +
/// sanitized value. Absolute-path values keep only their basename
/// (GOAL autonomy default 1) with @p pathReduced marking the reduction —
/// the rerun drift dialog surfaces those entries because a basename alone
/// cannot reproduce the original absolute path. Credential-like keys are
/// fully redacted and long strings are bounded to kMaxParamTextLength.
struct RunParamValue
{
  std::string name;
  std::string type;
  std::string value;
  bool pathReduced = false; ///< additive /1 flag: value was basename-reduced
};

/// Bound for every stored/exported summary string (value or name).
inline constexpr size_t kMaxParamTextLength = 256;
/// Per-line bound for stored log tails.
inline constexpr size_t kMaxLogLineLength = 500;
/// Log tail bound in lines (GOAL autonomy default 4).
inline constexpr size_t kLogTailMaxLines = 200;

/// True when @p key contains a credential-like stem. Matching normalizes the
/// key first (lower-case, '-'/'_' stripped), so "privateKey", "PRIVATE-KEY"
/// and "private_key" all hit; stems: password/passwd/pwd/token/secret/
/// apikey/credential/authorization/privatekey/accesskey.
bool isCredentialLikeKey( const std::string &key );

/// Redacts embedded secrets in free text: `password=…`-style assignments
/// (password/passwd/pwd/token/secret/api-key/authorization) and URI user
/// info (`scheme://user:secret@host`) become `[redacted]`. Used for stored
/// log tails and non-path parameter strings, where secrets ride values
/// rather than key names.
std::string scrubSecretText( const std::string &text );

/// Recursively replaces the values of credential-like object keys with
/// "[redacted]" (used for the terminal metrics snapshot).
void redactCredentialKeys( Json::Value &value );

/// Absolute-looking paths (leading '/' or '\', or a "X:\"/"X:/" drive
/// prefix) → basename; any other text is kept verbatim. Both branches are
/// secret-scrubbed first (sanitizeParamText additionally bounds the result).
std::string sanitizeParamText( const std::string &rawValue );

/// Binds one JSON parameter object into the bounded sanitized summary
/// (members in jsoncpp's sorted order; compound values summarized as typed
/// placeholders; absolute paths basename-reduced with pathReduced set).
std::vector<RunParamValue> sanitizeParamSummary( const Json::Value &params );

/// Keeps at most @p maxLines LAST lines joined with '\n'. Every line is
/// secret-scrubbed and bounded to kMaxLogLineLength.
std::string joinLogTail( const std::vector<std::string> &lines,
                         size_t maxLines = kLogTailMaxLines );

/// Counts committed outputs visible in a terminal result payload
/// (committed "assetId", or "output" array/object forms; 0 when absent).
long long countCommittedOutputs( const Json::Value &resultPayload );

struct RunRecord
{
  std::string executionId; ///< "task-<taskId>" wire form (execution_id.h)
  std::string algorithmId;
  std::vector<RunParamValue> paramSummary;
  std::string status;       ///< "completed" | "failed" | "canceled"
  long long startedAtMs = 0;
  long long finishedAtMs = 0;
  long long outputCount = 0;
  std::vector<std::string> parentExecutionIds;
  RunSurface surface = RunSurface::Gui;
  long long pinnedAtMs = 0; ///< 0 = not pinned

  /// Additive fields under the same /1 schema (ADR 0213): the bounded log
  /// tail and the terminal metrics snapshot (object; empty = none captured).
  std::string logTail;
  Json::Value metrics{ Json::objectValue };

  static const std::string &schemaName();
  /// Exactly the /1 fields in schema order; ms timestamps as double.
  Json::Value toJson() const;
  /// std::nullopt on malformed input (missing/invalid mandatory fields).
  static std::optional<RunRecord> fromJson( const Json::Value &json );
};

/// Epoch-ms ↔ JSON: written as double, read back via a double→qint64 hop.
Json::Value epochMsToJson( long long ms );
long long jsonToEpochMs( const Json::Value &value );

} // namespace sicnu::run_history
