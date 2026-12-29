#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "processing/framework/output_catalog.h"

namespace sicnu::outputs
{

struct ArchiveLedger; // output_retention.h — phase-4 archived-source verification


/// Outcome of one export run.
///   Success        — every entry copied, manifest complete.
///   Partial        — at least one entry failed/missing; manifest records it
///                    (`status:"missing"`), the rest still exported.
///   TooLarge       — the pre-flight budget check failed (bytes or file
///                    count); NOTHING is created.
///   InvalidDestination — the destination already exists or is not a
///                    directory we may create; NOTHING is created.
///   IoError        — the staging directory could not be created/renamed.
///   SplitFormatConflict — splitSizeBytes > 0 with format != Native was
///                    requested (#2834): the split branch does not convert,
///                    so the combination would silently deliver native
///                    volumes under a foreign format label; NOTHING is
///                    created.
enum class ExportStatus
{
  Success,
  Partial,
  TooLarge,
  InvalidDestination,
  IoError,
  SplitFormatConflict,
};

/// Wire name for an ExportStatus (stable across tool/CLI/Dock surfaces).
std::string exportStatusToString( ExportStatus status );

/// Phase-4 (WP B): delivery format for the export-as-convert (GOAL work
/// package B). Conversions ride the EXISTING kernels — the sanctioned COG
/// preset path (geospatial/convert), the GDAL PNG driver plus a
/// hand-written 6-line world file, and the raster KMLSUPEROVERLAY driver
/// for KMZ (Google Earth overlay). `Native` is the byte-exact phase-1..3
/// behavior.
enum class ExportFormat
{
  Native,
  Cog,
  Pngw,
  Kmz,
};

/// Parses `native|cog|pngw|kmz` (case-insensitive); std::nullopt for
/// anything else (callers refuse closed — no format guessing).
std::optional<ExportFormat> exportFormatFromString( const std::string &text );

/// Stable wire name of a format.
std::string exportFormatToString( ExportFormat format );

/// True when the LINKED GDAL exposes `driverName` (COG / PNG /
/// KMLSUPEROVERLAY probes gate the UI combo and the CLI refusal — the
/// truth follows the linked build, not the host's gdalinfo).
bool gdalDriverAvailable( const std::string &driverName );

/// GOAL 05 (WP B): restore-point lifecycle event. Fired through
/// ExportOptions::onRestorePoint at the three time points the surfaces
/// register with the Download Center history (`kind: restore-point`
/// records): started / completed / interrupted(=failed|cancelled). Fired on
/// the CALLER's thread (the export worker) — the callback must not touch
/// QWidget state directly.
struct RestorePointEvent
{
  enum class Phase
  {
    Started,
    Completed,
    Interrupted
  };
  Phase phase = Phase::Started;
  /// Record status: "running" (Started) or the ending state — "ok" |
  /// "partial" (Completed, published) | "failed" | "cancelled"
  /// (Interrupted; cancelled = split staging retained for resume).
  std::string status;
  /// The destination as requested (utf-8; may not exist for Interrupted).
  std::string destinationDir;
  /// manifest.json path when one exists (Completed: the published one;
  /// split-cancelled Interrupted: inside the retained staging).
  std::string manifestPath;
  long long timestampMs = 0;
  int fileCount = 0;      ///< copied entries (Completed only, else 0)
  long long totalBytes = 0;
  /// Failure/cancel reason when Interrupted ("" for Completed).
  std::string error;
};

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
  /// Cooperative cancellation, checked between files (and between volumes in
  /// split mode — a volume is atomic). When it fires, the remaining entries
  /// are recorded as `"missing"` with a `cancelled` error note and the run
  /// ends `EXPORT_PARTIAL` — the manifest and the already copied files are
  /// still delivered honestly.
  std::function<bool()> shouldStop;
  /// Phase-2 (WP C) split mode: > 0 → every artifact streams into
  /// `<name>.partNN` volumes of at most splitSizeBytes each, described by a
  /// `<name>.manifest.json` (schema `sicnu.output-split-manifest/1`: volume
  /// order, per-volume sha256, total size). 0 = off; negative → the run
  /// refuses with InvalidDestination ("invalid split size").
  long long splitSizeBytes = 0;
  /// Phase-2 (WP C) resume: continue an interrupted split export from the
  /// deterministic staging directory. Already-written volume bytes are
  /// validated (size + streamed sha256 prefix against the source); a
  /// mismatched volume restarts and is recorded as "resume-rejected".
  /// Only meaningful with splitSizeBytes > 0 (the CLI validates the pair).
  bool resume = false;
  /// Phase-4 (WP A): when set, an overlay-projected Archived record
  /// (state == Archived, path = cold copy) is verified against the cold
  /// batch manifest BEFORE the copy; a missing or failing cold copy marks
  /// the entry status "failed" (reason in `error`) and skips the copy —
  /// the run continues and ends Partial, the deliverable never ships
  /// unproven bytes. Records in any other state are untouched.
  const ArchiveLedger *archiveLedger = nullptr;
  /// Phase-4 (WP B): delivery format (default Native = plain copy). A
  /// conversion runs on the staged copy after the verified source copy;
  /// the delivered file replaces the raw copy in staging and the manifest
  /// entry records `format` + `derivedFrom` (the source assetId). Sources
  /// without CRS refuse Pngw/Kmz typed (GOAL autonomy default 2); a
  /// failing conversion is a typed per-entry failure and the run
  /// continues. Budgets unchanged (≤ 120 s / file is the caller's
  /// wall-clock expectation; the cooperative cancel is honoured between
  /// files).
  ExportFormat format = ExportFormat::Native;
  /// GOAL 05 (WP B): restore-point hook. Fires at the three time points
  /// (started / completed / interrupted) on the export worker thread; empty
  /// → no recording (zero cost). The Download Center's static recorder turns
  /// these into `kind: restore-point` history entries.
  std::function<void( const RestorePointEvent & )> onRestorePoint;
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
  /// Lowercase hex SHA-256 of the copied bytes; empty for failures. In split
  /// mode there is no single-file digest (volumes are hashed individually in
  /// the volume manifest) — this stays empty and verification walks the
  /// volume manifest instead.
  std::string sha256;
  bool ok = false;
  /// "ok", "missing" (source absent / not a regular file / unreadable /
  /// cancelled) or "failed" (phase-4: archived source present but its
  /// verification against the cold manifest failed — the copy was skipped).
  std::string status;
  std::string error;
  /// Phase-4 (WP A): true when the bytes came from the archive ledger's
  /// cold dir (the manifest row also carries `fromArchive: true`).
  bool fromArchive = false;
  /// Phase-4 (WP B): wire name of the delivery format ("cog"/"pngw"/"kmz")
  /// and the source assetId the delivered file was converted from — empty
  /// for Native copies (the manifest rows then omit both keys, staying
  /// byte-compatible with phase-1..3 manifests).
  std::string format;
  std::string derivedFrom;
  /// Phase-2 (WP C): volumes written (1 for every non-split entry) and the
  /// volume manifest file name inside the export directory (split mode only).
  int volumes = 1;
  std::string volumeManifest;
};

struct ExportResult
{
  ExportStatus status = ExportStatus::IoError;
  /// Absolute path of the written manifest.json (Success/Partial only).
  std::string manifestPath;
  std::vector<ExportEntry> entries;
  int copied = 0;
  int missing = 0;
  /// Phase-4 (WP A): archived-source entries whose verification failed and
  /// were skipped (counted in the manifest summary as `failed` too).
  int failed = 0;
  long long totalBytes = 0;
  /// Human-readable reason for non-Success outcomes.
  std::string error;
  /// Phase-2 (WP C): volumes reused/continued from a previous interrupted
  /// run, and volumes discarded because their bytes no longer validated
  /// (each discard also appends a "resume-rejected: <file>" note).
  int resumedParts = 0;
  int rejectedParts = 0;
  /// Structured notes ("cancelled: <file>", "resume-rejected: <file>", …).
  std::vector<std::string> notes;
};

/// One volume of a split artifact.
struct SplitManifestPart
{
  int index = 0; ///< 1-based volume order
  std::string file;
  long long bytes = 0;
  std::string sha256; ///< lowercase hex of this volume's bytes
};

/// Parsed `<name>.manifest.json` (schema `sicnu.output-split-manifest/1`).
struct SplitManifest
{
  std::string schema;
  std::string name;
  long long totalBytes = 0;
  long long partSize = 0;
  std::vector<SplitManifestPart> parts;
};

/// Parses a split manifest JSON document. Returns std::nullopt on a
/// malformed document or a foreign schema value.
std::optional<SplitManifest> parseSplitManifestJson( const std::string &jsonText );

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
  /// Delivery format wire name ("cog"/"pngw"/"kmz"); empty for native
  /// copies and for manifests written before the format key existed.
  std::string format;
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
    /// Phase-4 (WP A): written by new exporters, absent (0) on older docs.
    int failed = 0;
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
