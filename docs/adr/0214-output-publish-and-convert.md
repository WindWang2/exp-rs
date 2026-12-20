# ADR 0214 — Output publish (STAC) and export-as-convert

- Status: accepted (2026-12-21)
- Track: outputs-phase4-publish-convert-202612 (GOAL 05 四期 WP B / WP C)
- Supersedes: none; extends ADR 0130 (STAC canonical client), ADR 0211 (CLI exit
  contract)

## Context

Phase 3 (#2644) left two gaps in the outputs surface: export only ever copied or
zipped artifacts (users handed results to QGIS/ArcGIS, Google Earth, or data
portals through manual re-conversion), and there was no way to publish a run's
products as data-portal-ready metadata. Both needs are offline, local-first, and
must ride the kernels the repo already trusts.

## Decision

1. **Export-as-convert lives in the export core** (`output_export.{h,cpp}`), not
   in a parallel tool: `ExportFormat {Native, Cog, Pngw, Kmz}` converts the
   STAGED copy after the verified source copy, and the converted file replaces
   the raw copy before the atomic publish. Conversions ride the existing
   kernels exclusively — `raster_convert`'s `makeCog` (sanctioned preset path)
   and `translateRaster` (PNG driver + hand-written 6-line world file;
   KMLSUPEROVERLAY for raster KMZ). No new GDAL usage patterns, no new
   dependencies.
2. **Provenance is additive**: converted manifest entries carry `format` +
   `derivedFrom` (source assetId); Native manifests stay byte-compatible with
   the phase-1..3 schema. Per-entry failures are `status:"failed"` with a typed
   reason; the run continues and ends PARTIAL. Sources without a CRS refuse
   Pngw/Kmz typed and keep the convertible formats (COG needs no CRS).
3. **Driver truth = the LINKED GDAL**: `gdalDriverAvailable` probes
   `GDALGetDriverByName` at runtime; the CLI refuses a missing-driver format
   upfront (E-2) and the Dock greys the option out. The host's `gdalinfo
   --formats` is documentation, not authority.
4. **STAC publish is a self-contained static catalog** written by
   `sicnu::geo::publishRunAsStac` (`src/geospatial/stac/publish/`, Qt-free):
   `catalog.json` + `items/<id>.json` + `assets/<file>`, every href relative
   to the DOCUMENT that carries it (STAC relative-resolution rule): catalog →
   item links read `./items/<id>.json`, Item asset hrefs read
   `../assets/<file>` (Items live one level down), and Item `links` (REQUIRED:
   parent/root → `../catalog.json`, self) are injected by the writer. Item
   content rides `canonicalToStacItem` over the canonical
   metadata (bbox from the geotransform, WGS84-reprojected per #2162; datetime
   from the acquisition time with the run's completion time as a per-item
   disclosed fallback `datetimeSource: "completedAt"`); sources whose
   footprint cannot be stated honestly (no CRS, no geotransform) skip typed.
   The COG verdict rides
   the Item's data-asset property `sicnu:cog` (cog_validator's report, `is_cog`
   verdict included). Version = 1.0.0 — the repo's existing client vocabulary.
5. **Publish atomicity and budgets mirror export**: staging dir + single rename,
   destination must not exist, ≤ 500 items per publish
   (`kMaxStacPublishItems`), publish manifest `sicnu.stac-publish/1` beside the
   destination. File names are sanitized (`[A-Za-z0-9._-]`, `..` runs collapsed,
   collisions resolved with the assetId prefix) so generated hrefs can never
   traverse.
6. **CLI surface**: `outputs export --format=native|cog|pngw|kmz` (unknown →
   E-6, missing driver → E-2) and `outputs publish <project> --execution=task-N
   --dest=<dir>` (missing args → E-6 per ADR 0211; overlap/destination failures
   → E-3). `cli_commands.cpp` stays untouched.

## Consequences

- A COG the linked GDAL cannot produce (no COG driver) degrades typed instead of
  silently copying — surfaced per entry, per GOAL autonomy default 2.
- The publish copies asset bytes (self-contained): publishing an archived
  asset's cold copy works, and the publish survives the original moving into the
  cold dir. Publishes are as large as the assets themselves — the 2 GiB export
  budget does NOT apply (publish budget is item-count based); the CLI reports
  totalBytes.
- Vector/report assets are skipped typed in v1 (raster-centric GOAL); the entry
  reason names the scope, so widening later is additive.
- `KMLSUPEROVERLAY` decides KMZ vs bare KML by the TARGET EXTENSION — building
  temp names must carry the real extension as a suffix.

## Verification

`ctest -R test_output_export_convert` (8 cases), `ctest -R test_stac_publish`
(6 cases), `ctest -R cli_outputs_publish` (20 e2e checks) — all local, exit 0;
evidence in `.planning/outputs-phase4-publish-convert-202612/EVIDENCE.md`.
