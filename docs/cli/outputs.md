# CLI: `outputs` — generated outputs management

Outputs management track (GOAL 05 / WP-D). The `outputs` command family
manages the artifacts agent runs committed into a governed project — the
same seam the agent tools (`asset:list_outputs` / `asset:export` /
`asset:discard`) and the Dock outputs panel use. All errors follow the
ADR 0211 stable contract (exit codes 0–7 + the `E-n:SYMBOL` four-tuple;
`--json` adds `error_details`).

```
outputs list   <project.qgz|.qgs> [--execution=task-N] [--state=temp|committed|archived|orphaned]
               [--from-ms=N] [--to-ms=N] [--limit=N] [--cursor=N]
outputs export <project.qgz|.qgs> --dest=<dir> (--execution=task-N | --asset=<id>[,...])
               [--zip[=<path>]] [--split-size=<MiB>] [--resume] [--format=native|cog|pngw|kmz]
outputs verify <dir-with-manifest.json>
outputs purge  --temp <project.qgz|.qgs> [--dry-run]
outputs publish <project.qgz|.qgs> --execution=task-N --dest=<dir>   (phase 4)
outputs archive <project> (--execution=<id> | --older-than=<days>) --dest=<cold-dir> [--dry-run] [--force]
outputs restore <project> --asset=<id>[,...]
```

## outputs list

Lists generated outputs recorded in the project's governance store. Each
entry: `executionId` (`task-<taskId>` wire form), `assetId`, `path`,
`displayName`, `kind`, `format`, `state`, `sizeBytes`, `completedAtMs`,
`lineageReferenced`. Ordered `completedAtMs` descending; `--limit` clamps to
the catalog page ceiling (200); `--cursor` continues from a previous
`nextCursor`. Missing backing files mark the entry `orphaned` (the record is
listed, never dropped). Execution-filtered queries answer through the
catalog's reverse index (phase-2 WP B `queryByExecution` — O(1) bucket
lookup; stale/missing persisted indexes fall back to the linear scan and
rebuild in the same frame).

## outputs export

Delivers outputs into an explicitly given `--dest` directory. Selection is
mandatory (`--execution` or `--asset` — an unbounded export is refused with
E-6). Behavior mirrors the agent tool: `manifest.json`
(`sicnu.output-manifest/1`) with per-entry SHA-256, ≤ 2 GiB / ≤ 500 files
budget (exceeding → `E-2:VALIDATION_FAILURE` `EXPORT_TOO_LARGE`), atomic
staged publish, per-entry `status:"missing"` on failures with the run
ending `EXPORT_PARTIAL` (exit 3, the manifest names what is missing).
The destination must not overlap the governed asset tree — neither inside a
source directory nor an ancestor of one, compared on the weakly-canonical
(deepest-existing-ancestor) form so a symlinked destination cannot smuggle
an export into the tree; an unresolvable path refuses closed
(`E-3:EXECUTION_FAILURE` `EXPORT_DEST_INVALID`).
`--zip[=<path>]` additionally zips the exported tree (default
`<dest>.zip`, published atomically — a failed zip never destroys a
previous deliverable).

### Split volumes (`--split-size`) and resume (`--resume`) — phase 2

`--split-size=<MiB>` (positive integer) streams every artifact into
`<name>.partNN` volumes of at most that size, described by a
`<name>.manifest.json` (`sicnu.output-split-manifest/1`: volume order,
per-volume SHA-256, total size). The run-level `manifest.json` still
exists; its split entries point at the volume manifest as `file` and carry
`volumes`. `outputs verify` walks the volume manifests (每个卷 size +
SHA-256，且卷字节总和等于条目记录的产物大小) — reassembly is
`cat <name>.part01 <name>.part02 … > <name>`.

`--resume` (requires `--split-size`) continues an INTERRUPTED split export
from the retained staging directory (deterministic name
`.exp-rs-export-<dest>` next to the destination): every already-written
volume is validated by size + SHA-256 of the same source prefix. Valid
volumes are reused/continued; a mismatched volume restarts and the run
reports `resume-rejected` (plus `rejectedParts` / `resumedParts` in the
`--json` result). A cancelled split run does NOT publish the destination —
the complete volumes stay in staging for the next `--resume` (a volume is
atomic; cancellation is honoured between volumes).
`--resume` without `--split-size` is a usage error (E-6).

### Delivery formats (`--format`) — phase 4

`--format=native|cog|pngw|kmz` (default `native` = byte-exact copy) converts
each staged copy through the existing kernels after the verified source copy:

- `cog` — Cloud Optimized GeoTIFF via the sanctioned preset path
  (`raster_convert::makeCog`; lossless-scientific preset for integer dtypes,
  continuous-float for float bands). The delivered file is validated with
  `validateCog` in `test_output_export_convert`.
- `pngw` — PNG + a 6-line world file (`<name>.pgw`) written from the source
  geotransform after a successful conversion.
- `kmz` — raster KMZ overlay (Google Earth) through the `KMLSUPEROVERLAY`
  driver.

Converted manifest entries carry `format` + `derivedFrom` (the source assetId)
on top of `sicnu.output-manifest/1` (additive — Native manifests stay
byte-compatible). Failure semantics: a conversion failure is a per-entry
`status:"failed"` with the typed reason (the rest of the selection still
exports, the run ends `EXPORT_PARTIAL`); a source without a CRS refuses
`pngw`/`kmz` typed and keeps `cog` (GOAL autonomy default 2). The driver gate
follows the LINKED GDAL: an unknown `--format` value is a usage error (E-6); a
format whose driver the linked build lacks is refused upfront
(`E-2 "driver missing: <DRIVER>"`, and the Dock greys the option out).

## outputs publish（四期 WP-C）

```
outputs publish <project> --execution=task-N --dest=<dir>
```

Publishes one run's outputs as a self-contained static STAC 1.0.0 catalog:
`<dest>/catalog.json` + `items/<id>.json` + `assets/<file>` (all hrefs
relative; sanitized names — traversal is impossible), with
`<dest>.stac-publish.json` (`sicnu.stac-publish/1`) recording item paths,
sha256, COG validation results and generatedAtMs. Item datetime comes from the
metadata acquisition time (fallback: the run's completion time, disclosed per
item as `datetimeSource: "completedAt"`). Non-raster assets and unreadable
sources are skipped typed; a selection where NOTHING is publishable refuses
typed (E-3) instead of writing an empty catalog; ≤ 500 items per publish (E-2
above that). Missing `--dest`/`--execution` are usage errors (E-6); the
destination contract mirrors the archive surface — an unresolvable `--dest`
or one inside the workspace asset root is a typed ValidationFailure
(E-2 `PUBLISH_DEST_UNRESOLVABLE` / `PUBLISH_DEST_INSIDE_ASSET_ROOT`), a
destination overlapping a governed source directory is E-3, already-exists
is E-3; the destination publishes atomically (staged + renamed). Archived
records publish from their ledger cold copy only after the batch manifest
verifies the bytes (WP A contract, same as export). See
`docs/agent/output-stac-publish.md` and ADR 0214.



## outputs verify

Re-opens an exported tree: every `ok` manifest entry must exist under the
directory with matching size and SHA-256. Exit 0 clean; exit 2
(`E-2:VALIDATION_FAILURE`) on a missing manifest, size mismatch, digest
mismatch or a type-mismatched (untrusted) manifest document.

## outputs purge

`purge --temp` is the EXPLICIT "evaluate now" surface for the retention
rules (the policy never runs automatically at startup). It evaluates every
generated output through `evaluateRetention` with the rules from the
application preferences (`preferences/outputs/retentionDays`, default 7 —
0 keeps everything; `preferences/outputs/quotaMB`, default 0 = off):
committed records are protected, lineage-referenced records are protected,
orphaned records are only marked. `--temp` scopes the applied sweep to
TEMP-state purge candidates (archived purge candidates are reported as
`archivedPurgeCandidates`, never touched). Each candidate is reaped
transactionally: a failing file deletion never aborts the sweep and is
audited into the retention record's `failed[]` list. `--dry-run` prints the
actual plan (rule echoed, candidates with reasons, kept/markedOrphaned
counts) without deleting or auditing anything. Every applied run appends an
audit record (schema `sicnu.retention-record/1`) to the workspace audit
trail (see `docs/agent/output-retention.md`).

Note: `purge` runs in its own process and cannot see leases held by a
running desktop session (leases are in-process by design). Run applied
purges while the project is not open elsewhere.

## Exit codes

| Outcome | Exit |
| --- | --- |
| success (incl. `--dry-run`) | 0 |
| partial export (`EXPORT_PARTIAL`) | 3 (`E-3:EXECUTION_FAILURE`) |
| destination invalid / unresolvable (`EXPORT_DEST_INVALID`) | 3 (`E-3:EXECUTION_FAILURE`) |
| usage error / unknown subcommand / unknown project / unknown ids / unbounded export | 6 (`E-6:INVALID_INPUT`) |
| export budget exceeded (`EXPORT_TOO_LARGE`) | 2 (`E-2:VALIDATION_FAILURE`) |
| verify mismatch / missing manifest | 2 (`E-2:VALIDATION_FAILURE`) |
| archive batch over budget / lineage-referenced without `--force` / cold dir inside asset root or unresolvable | 2 (`E-2:VALIDATION_FAILURE`) |
| archive or restore IO failure (batch rolled back) / ledger failure | 3 (`E-3:EXECUTION_FAILURE`) |
| archive invalid state (already archived / orphaned / no selection / duplicate or existing cold target) / restore unknown asset or existing restore target | 6 (`E-6:INVALID_INPUT`) |

## 加密导出包 (outputs pack / outputs unpack)

Outputs encryption track (GOAL 04). Packs an export directory into a single
password-protected `sicnu.export-vault/1` container, and unpacks it back —
re-verifying the restored `manifest.json` through the existing
`verifyExportedTree` chain. Format and threat model:
[docs/security/export-encryption.md](../security/export-encryption.md).

```
outputs pack   <dir> --out=<vault.vault> [--iterations=N]
outputs unpack <vault.vault> --dest=<dir>
```

- The password is read from `SICNU_EXPORT_VAULT_PASSWORD` or, when stdin is
  a terminal, an echo-disabled prompt (`pack` asks twice to confirm). It
  never appears in argv, logs, or on disk.
- Exit codes (ADR 0211): usage/missing argument/missing source → 6;
  wrong password or tampered container (typed `AUTH_FAILED` — wrong
  password and tampering are deliberately indistinguishable) → 3; missing
  cipher backend (`openssl` tool absent) → 5; unpack ok but the restored
  manifest chain fails → 2; success → 0.
- `pack` refuses an existing `<vault>` (E-6); `unpack` refuses an existing
  `<--dest>` directory (E-3) and never writes a plaintext byte before the
  whole container authenticates.
- Dispatch: `outputs pack|unpack` route through `cli_commands.cpp` to
  `commandOutputsCrypto` (wiring follow-up, GOAL 01); the command TU is
  compiled into `sicnu_geo_rs_cli`. For usage, run a verb with no arguments:
  `sicnu_geo_rs_cli outputs pack` answers `E-6:INVALID_INPUT` with the
  verb's usage line in `error_details.expected` (the CLI 3.0 convention).
  Note `outputs --help` does **not** list the family: any `--help` is
  answered by the global Unified Help projection before command dispatch.
  The command implementation itself is `outputs_crypto_commands.cpp`,
  exercised end-to-end over the real CLI by
  `test_cli_outputs_crypto_dispatch` and over the command body by
  `ctest -R cli_outputs_crypto` (the shim compiles the exact production
  command file).

### `outputs pack --check-backend` (Outputs phase-5, GOAL 05 五期 / WP-A)

```
outputs pack --check-backend
```

Probes the cipher backend WITHOUT touching any user data — no source dir or
`--out` is required (any given ones are ignored) — and prints a
`sicnu.crypto-backend-status/1` JSON document to stdout in every mode: the
backend name, `available`, what is `missing` (when absent), the tool's
version line (when found) and three executable `next_steps` (install the
system openssl tool / use the unencrypted `outputs export` path / the
pending in-process-backend decision, see
[docs/security/export-encryption.md](../security/export-encryption.md)
"后端可用性与决策所需事实"). Exit 0 when available, 5 (`MISSING_DEPENDENCY`)
when not; in text mode the standard `[E-5:MISSING_DEPENDENCY]` four-tuple
accompanies the document on stderr. The same probe result and three next
steps ride the `hint` of any pack/unpack failure caused by
`BACKEND_UNAVAILABLE`. The probe never reads vaults, never prints
environment variable values or user paths. Budget ≤ 2 s (one `openssl
version` query).

Note on `outputs verify` (the same `verifyExportedTree` chain the Download
Center's restore-point view reuses): manifest-declared names are bare
filenames (path traversal refused); a declared name that is a symbolic link
verifies by hashing the link's TARGET bytes — the verdict is pass/fail only
and no digest is disclosed, but users should know verification follows the
link rather than refusing it.

## Tests

`ctest -R cli_outputs` (subprocess e2e over the real `sicnu_geo_rs_cli`
binary against a fixture project built by `cli_outputs_fixture_setup`);
`ctest -R cli_outputs_split` covers `--split-size` / `--resume` e2e.
Core contracts: `test_output_catalog_index` (reverse index),
`test_output_export_split_resume` (volumes, resume, resume-rejected).

## outputs archive（三期 WP-C）

The production committed→archived surface (the retention evaluator could
assess and dry-run before; archive actually moves files):

```
outputs archive <project> (--execution=<id> | --older-than=<days>) --dest=<cold-dir> [--dry-run] [--force]
```

- Moves each selected output's backing file into the cold dir with a
  per-file atomic rename. Eligible states: committed / temp. Single-run
  budget: ≤ 500 files / ≤ 2 GiB (metadata-checked before any disk effect).
- Any move/manifest/ledger failure rolls the WHOLE batch back (moved files
  renamed back, created dirs removed) and reports the typed IO failure —
  a cross-volume rename is the canonical rollback case (no copy fallback).
- Lineage-referenced outputs refuse without `--force` (E-2).
- The cold dir must be OUTSIDE the workspace asset root (checked with the
  shared workspace-containment policy, E-2 `COLD_DIR_INSIDE_ASSET_ROOT`).
- On success the batch manifest (`sicnu.output-manifest/1`) lands in the
  cold dir — `outputs verify <cold-dir>` checks the archived bytes — and
  the sidecar ledger `sicnu.output-archive/1` (`<project>.output-archive.json`)
  records {assetId, executionId, originalPath, coldRelativePath,
  archivedAtMs, manifestSha256, kind, sizeBytes} plus the cold dir.
  Readers re-derive the ledger path from the governance store: exact
  `<project>.qgz|.qgs.output-archive.json` candidates first, then a sorted
  `<project>*.output-archive.json` glob beside the store (covers project
  names that do not end in .qgz/.qgs — R2-8).
- `outputs list --state=archived` projects archived records by joining the
  ledger (the shared collector cannot know the ledger; the asset id is
  untouched so lineage and the reverse index keep answering).

## outputs restore（三期 WP-C）

```
outputs restore <project> --asset=<id>[,...]
```

- Moves each named asset from the ledger's cold dir back to its original
  path, rewrites the cold manifest without the restored entries, and
  removes the ledger rows. All-or-nothing: unknown assets fail typed
  (E-6) before any move; any failure rolls the batch back (E-3).
- Traversal guard: the recorded relative path must resolve inside the
  ledger's cold dir and the original path must not — a crafted
  `../`-ledger refuses typed (E-2) before any move.

## Tests

`ctest -R cli_outputs` (subprocess e2e over the real `sicnu_geo_rs_cli`
binary against a fixture project built by `cli_outputs_fixture_setup`);
`ctest -R cli_outputs_split` covers `--split-size` / `--resume` e2e;
`ctest -R cli_outputs_archive` covers the archive/restore e2e (usage,
containment refusal, dry-run, applied archive + cold verify + archived
projection, restore). Core contracts: `test_output_catalog_index`
(reverse index), `test_output_export_split_resume` (volumes, resume,
resume-rejected), `test_output_retention_archive` (archive/restore
actions: atomic move, batch rollback, referenced refusal, budget,
ledger round trip, traversal guard, overlay). The vault layer adds
`ctest -R test_output_crypto` (FIPS/RFC vectors, roundtrip, tamper,
typed failures, streaming memory ceiling) and
`ctest -R test_export_archive` (manifest-chain reconnect).
