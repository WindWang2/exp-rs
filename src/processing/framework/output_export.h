#pragma once

#include <functional>
#include <string>
#include <vector>

#include "processing/framework/output_catalog.h"

namespace sicnu::outputs
{

/// Outcome of one export run.
///   Success        — every entry copied, manifest complete.
///   Partial        — at least one entry failed/missing; manifest records it
///                    (`status:"missing"`), the rest still exported.
///   TooLarge       — the pre-flight budget check failed (bytes or file
///                    count); NOTHING is created.
///   InvalidDestination — the destination already exists or is not a
///                    directory we may create; NOTHING is created.
///   IoError        — the staging directory could not be created/renamed.
enum class ExportStatus
{
  Success,
  Partial,
  TooLarge,
  InvalidDestination,
  IoError,
};

/// Wire name for an ExportStatus (stable across tool/CLI/Dock surfaces).
std::string exportStatusToString( ExportStatus status );

/// Export limits (GOAL 05 defaults: ≤ 2 GiB and ≤ 500 files per run).
inline constexpr long long kMaxExportBytes = 2LL * 1024 * 1024 * 1024;
inline constexpr int kMaxExportFiles = 500;

struct ExportOptions
{
  /// Combined byte budget for sources; exceeding it fails the run with
  /// TooLarge before anything is written. Negative → default budget.
  long long maxTotalBytes = kMaxExportBytes;
  /// Maximum file count; exceeding it fails the run with TooLarge before
  /// anything is written. Negative → default count.
  int maxFiles = kMaxExportFiles;
  /// Directory the staging folder is created under (defaults to the
  /// destination's parent). The staging folder is renamed onto the
  /// destination, which is why the destination must not exist yet.
  std::string stagingRoot;
  /// Cooperative cancellation, checked between files. When it fires, the
  /// remaining entries are recorded as `"missing"` with a `cancelled` error
  /// note and the run ends `EXPORT_PARTIAL` — the manifest and the already
  /// copied files are still delivered honestly.
  std::function<bool()> shouldStop;
};

/// One exported (or failed) artifact.
struct ExportEntry
{
  std::string assetId;
  std::string executionId;
  /// Source path from the record.
  std::string sourcePath;
  /// File name inside the export directory.
  std::string fileName;
  long long bytes = 0;
  /// Lowercase hex SHA-256 of the copied bytes; empty for failures.
  std::string sha256;
  bool ok = false;
  /// "ok" or "missing" (source absent / not a regular file / unreadable).
  std::string status;
  std::string error;
};

struct ExportResult
{
  ExportStatus status = ExportStatus::IoError;
  /// Absolute path of the written manifest.json (Success/Partial only).
  std::string manifestPath;
  std::vector<ExportEntry> entries;
  int copied = 0;
  int missing = 0;
  long long totalBytes = 0;
  /// Human-readable reason for non-Success outcomes.
  std::string error;
};

/// Exports `records` into `destDir` as plain files + `manifest.json`
/// (schema `sicnu.output-manifest/1`). The destination must not exist and
/// must not overlap the governed asset tree: neither the destination nor any
/// selected record's source directory may contain the other, compared on the
/// weakly-canonical (deepest-existing-ancestor) form so a symlinked
/// destination cannot smuggle an export inside a governed directory; a path
/// that cannot be resolved safely refuses closed. Files are copied into a
/// uniquely-named staging directory next to `destDir`, then atomically
/// renamed onto `destDir` — a failed run never leaves a half-populated
/// destination. Duplicate file names inside one run get `assetId`-prefixed
/// disambiguation. Qt-free: std::filesystem only.
ExportResult exportOutputsToDirectory( const std::vector<OutputRecord> &records,
                                       const std::string &destDir,
                                       const ExportOptions &options );

/// Parsed view of a `sicnu.output-manifest/1` document (used by
/// `outputs verify` and the MCP resource path for large files).
struct ManifestEntry
{
  std::string assetId;
  std::string executionId;
  std::string file;
  std::string sourcePath;
  long long bytes = 0;
  std::string sha256;
  std::string status;
};

struct Manifest
{
  std::string schema;
  std::string destination;
  std::vector<ManifestEntry> entries;
  struct
  {
    int total = 0;
    int copied = 0;
    int missing = 0;
    long long bytes = 0;
  } summary;
};

/// Parses a manifest JSON document. Returns std::nullopt on a malformed
/// document or a foreign schema value.
std::optional<Manifest> parseManifestJson( const std::string &jsonText );

/// Verifies an exported tree against its manifest: every `ok` entry must
/// exist under the manifest's directory with matching size and SHA-256.
/// Returns an empty string on success, otherwise the first mismatch reason.
std::string verifyExportedTree( const std::string &manifestPath );

/// SHA-256 of a byte range, lowercase hex (FIPS 180-4; no third-party or Qt
/// dependency — the Qt side cross-checks with QCryptographicHash, which
/// implements the same algorithm).
std::string sha256HexBytes( const char *data, size_t length );

/// SHA-256 of a file's contents streamed in 64 KiB chunks; empty string when
/// the file cannot be opened for reading.
std::string sha256HexFile( const std::string &path );

} // namespace sicnu::outputs
