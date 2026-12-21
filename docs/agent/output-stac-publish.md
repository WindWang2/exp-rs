# STAC Item publish (`outputs publish`, phase-4 WP C)

`outputs publish <project> --execution=task-N --dest=<dir>` turns one run's
generated outputs into a self-contained static STAC catalog — data-portal
ready, offline, no upload (the destination is a user-named local directory
outside the governed asset tree, same contract as `outputs export`).

## What lands in `--dest`

```
<dest>/catalog.json          static catalog (stac_version 1.0.0)
<dest>/items/<assetId>.json  one Item per raster asset
<dest>/assets/<file>         the asset bytes, COPIED (publish survives the
                             original later moving into an archive cold dir)
```

Plus a publish manifest **beside** the destination:
`<dest>.stac-publish.json` (schema `sicnu.stac-publish/1` — item paths,
asset list with sha256, COG validation results, generatedAtMs).

## Item content

- **stac_version 1.0.0** — the repo's client vocabulary (ADR 0130); Items are
  produced by the existing mapper (`canonicalToStacItem` over canonical
  metadata), never hand-rolled JSON.
- **bbox / geometry** from the metadata geotransform, reprojected to WGS84 per
  the #2162 policy when the CRS is declared non-4326.
- **datetime**: metadata acquisition time when declared; otherwise the run's
  completion time, and the manifest row discloses which source was used
  (`datetimeSource: "metadata" | "completedAt"`). An asset with neither is
  SKIPPED with a typed reason (STAC mandates datetime — nothing is invented).
- **COG validation** rides the data-asset property `sicnu:cog`
  (`cog_validator`'s report — `is_cog` verdict + the structural checks).
  A plain GTiff publishes honestly with `is_cog: false`.
- **hrefs are always relative to the document that carries them** (the STAC
  relative-resolution rule): the catalog's item links read `./items/<id>.json`,
  and each Item's asset href reads `../assets/<file>` because Items live one
  level down in `items/` — `./assets/…` would resolve to `items/assets/…`,
  which does not exist. File names are sanitized
  (`[A-Za-z0-9._-]`, `..` runs collapsed, collisions resolved with the assetId
  prefix) — a crafted display name cannot traverse or smuggle an absolute path.

## Budgets and failure semantics

- ≤ 500 items per publish (`kMaxStacPublishItems` — exceeding refuses upfront,
  E-2). No byte budget (the publish copies the selected run's assets; the CLI
  reports `totalBytes`).
- Non-raster assets (vector/report) are skipped typed in v1
  (`reason: "not a raster asset (v1 publishes rasters only)"`); unreadable
  sources skip typed too; the publish continues and the manifest records every
  row.
- Atomicity mirrors export: the destination must not exist, everything stages
  beside it and ONE rename publishes — a failed publish leaves nothing behind
  (E-3 on overlap/destination failures, E-6 on usage errors per ADR 0211).

## Reading the publish from a client

Any static-JSON reader works: point a STAC client (the repo's browser dialog,
or pystac) at `<dest>/catalog.json` and follow the relative links — no server,
no absolute paths, works from a USB stick or a tarball. Items carry the
REQUIRED `links` member (parent/root → `../catalog.json`, self → this
document), and sources whose footprint cannot be stated honestly (no CRS, or
no geotransform) are skipped typed rather than published with a fabricated or
verbatim-units bbox.

## Tests

- `ctest -R test_stac_publish` — catalog/href structure, COG verdict property,
  sanitization (traversal attempts), typed skips, ceiling, destination
  contract, manifest parser.
- `ctest -R cli_outputs_publish` — e2e over the real CLI binary: usage errors
  (E-6), governed-tree overlap refusal (E-3), success layout + manifest,
  existing-destination refusal (E-3).

See ADR 0214 for the decision record.
