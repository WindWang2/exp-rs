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

#include <optional>
#include <string>
#include <vector>

namespace sicnu::outputs
{
struct OutputRecord;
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
};

/// Reads one output resource from the snapshot. The record's file must exist
/// and be a non-symlink regular file (missing or a symlink → RESOURCE_MISSING;
/// links are not followed). Record lookup is by (executionId, assetId) or the
/// virtual recent collection (most recent record). Qt-free: streams the file
/// in chunks.
OutputResourceRead readOutputResource( const std::vector<sicnu::outputs::OutputRecord> &records,
                                       const std::string &uri );

/// MIME type wire name for an output record (raster → image/tiff; GeoJSON →
/// application/geo+json; json/report/text → text/plain …). Exposed for tests.
std::string outputResourceMimeType( const sicnu::outputs::OutputRecord &record );

} // namespace sicnu::agent
