/***************************************************************************
  geospatial/stac/publish/stac_item_writer.h
  Outputs management phase 4 (WP C) — run → STAC Item publish.
  ---------------------------
  Begin                : 2026-12
  Copyright            : (C) 2026 SICNU GEO RS

  Publishes one execution's generated outputs as a self-contained static
  STAC 1.0.0 catalog: catalog.json + items/<id>.json + assets/<file>, all
  hrefs RELATIVE to the publish dir (GOAL phase-4 autonomy default 1),
  everything copied into the destination (the publish survives the
  original files moving into the archive cold dir).

  Item content rides the EXISTING mapper (`canonicalToStacItem` over
  `RasterMetadata` — bbox from the geotransform, datetime from the
  acquisition time); a missing metadata datetime falls back to the run's
  completion time (recorded as `datetimeSource: "completedAt"` — the
  mapper never invents datetimes, the fallback is disclosed per item).
  Raster assets carry the COG validation verdict as an asset property
  ("sicnu:cog" → cog_validator's report). Vector/report assets are SKIPPED
  typed in v1 (raster-centric GOAL; recorded in DECISIONS D-3-3).

  Qt-free: std::filesystem + jsoncpp only, same idiom as the stac mapper.
  The destination publishes ATOMICALLY (staged beside it, renamed) and
  must not exist — a failed publish leaves nothing behind, mirroring the
  output_export contract.
 ***************************************************************************/

#ifndef SICNU_GEOSPATIAL_STAC_PUBLISH_STAC_ITEM_WRITER_H
#define SICNU_GEOSPATIAL_STAC_PUBLISH_STAC_ITEM_WRITER_H

#include <json/json.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace sicnu::outputs
{
struct ArchiveLedger; // output_retention.h — the pointer below stays opaque
}

namespace sicnu::geo
{

/// Item ceiling (GOAL phase-4 autonomy default 4): a publish of more
/// assets than this refuses upfront instead of silently truncating.
inline constexpr int kMaxStacPublishItems = 500;

/// Wire schema of the publish manifest.
inline constexpr const char *kStacPublishSchema = "sicnu.stac-publish/1";

/// One input asset of a run. Identity is the governed (executionId,
/// assetId) pair; `path` is the live file to publish (an archived source
/// publishes its cold copy the same way — set fromArchive so the writer
/// verifies the cold bytes against the ledger first).
struct StacPublishAsset
{
    std::string assetId;
    std::string executionId;
    std::string path;
    std::string displayName; ///< empty → file name of `path`
    std::string kind;        ///< "raster" | "vector" | "report" | …
    /// True when the caller resolved this record through the archive
    /// overlay (path points into the cold dir; the writer verifies before
    /// serving — GOAL WP A contract, mirrored from export).
    bool fromArchive = false;
    long long completedAtMs = 0; ///< run completion (datetime fallback)
};

/// One published / skipped asset.
struct StacPublishEntry
{
    std::string assetId;
    /// "published" | "skipped"
    std::string status;
    /// Typed reason when skipped ("no datetime available", "not a raster
    /// asset", "unreadable source", "conversion of metadata failed").
    std::string reason;
    /// Relative hrefs inside the publish dir (published only).
    std::string itemHref; ///< "items/<id>.json"
    std::string assetHref; ///< "assets/<file>"
    std::string itemId;
    /// sha256 of the copied asset bytes (published only).
    std::string sha256;
    /// "metadata" | "completedAt" — where the Item datetime came from.
    std::string datetimeSource;
    /// True when the delivered asset passed validateCog (published rasters
    /// only; the verdict also rides the Item's asset property).
    bool cogValidated = false;
};

struct StacPublishResult
{
    bool ok = false;
    /// Typed failure class when !ok: "budget" | "destination" | "io".
    std::string errorCode;
    std::string error;
    std::vector<StacPublishEntry> entries;
    /// Relative paths of the published catalog + manifest (ok only).
    std::string catalogHref;
    std::string manifestPath; ///< absolute path of the written manifest
    int published = 0;
    int skipped = 0;
    long long totalBytes = 0;
};

struct StacPublishOptions
{
    long long generatedAtMs = 0; ///< manifest stamp (caller-owned clock)
    /// When set together with an asset's fromArchive flag, the cold copy is
    /// served only after verifyColdCopy proves it (ledger batch manifest,
    /// size + sha256) — unverified cold bytes are never shipped.
    const sicnu::outputs::ArchiveLedger *archiveLedger = nullptr;
};

/// Publishes `assets` (one run's outputs) as a static STAC catalog under
/// `destDir`. The destination must not exist and is renamed in from a
/// staging dir (atomic; failures clean the staging tree). Asset file
/// names are sanitized ([A-Za-z0-9._-], collisions resolved with the
/// assetId prefix) so every href stays relative and traversal-free.
StacPublishResult publishRunAsStac( const std::vector<StacPublishAsset> &assets,
                                    const std::string &destDir,
                                    const StacPublishOptions &options = {} );

/// Parses a publish manifest document; std::nullopt on malformed JSON or a
/// foreign schema. This is the wire-schema gate for ANY consumer of the
/// `<dest>.stac-publish.json` sidecar (today: the publish unit suite; the
/// document is display-only provenance — never executable state).
std::optional<Json::Value> parseStacPublishManifest( const std::string &jsonText );

/// Dependency-inversion hook (Phase 0): L2 processing registers its cold-copy
/// verifier here so L0 geospatial never includes or links L2 processing headers.
using ArchiveColdCopyVerifier = std::function<bool(
    const sicnu::outputs::ArchiveLedger &ledger,
    const std::string &executionId,
    const std::string &assetId,
    std::string &errorOut )>;

void registerStacArchiveColdCopyVerifier( ArchiveColdCopyVerifier verifier );

} // namespace sicnu::geo

#endif // SICNU_GEOSPATIAL_STAC_PUBLISH_STAC_ITEM_WRITER_H
