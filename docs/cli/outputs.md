# CLI: `outputs` — generated outputs management

Outputs management track (GOAL 05 / WP-D). The `outputs` command family
manages the artifacts agent runs committed into a governed project — the
same seam the agent tools (`asset:list_outputs` / `asset:export` /
`asset:discard`) and the Dock outputs panel use. All errors follow the
ADR 0177 stable contract (exit codes 0–7 + the `E-n:SYMBOL` four-tuple;
`--json` adds `error_details`).

```
outputs list   <project.qgz|.qgs> [--execution=task-N] [--state=temp|committed|archived|orphaned]
               [--from-ms=N] [--to-ms=N] [--limit=N] [--cursor=N]
outputs export <project.qgz|.qgs> --dest=<dir> (--execution=task-N | --asset=<id>[,...])
               [--zip[=<path>]]
outputs verify <dir-with-manifest.json>
outputs purge  --temp <project.qgz|.qgs> [--dry-run]
```

## outputs list

Lists generated outputs recorded in the project's governance store. Each
entry: `executionId` (`task-<taskId>` wire form), `assetId`, `path`,
`displayName`, `kind`, `format`, `state`, `sizeBytes`, `completedAtMs`,
`lineageReferenced`. Ordered `completedAtMs` descending; `--limit` clamps to
the catalog page ceiling (200); `--cursor` continues from a previous
`nextCursor`. Missing backing files mark the entry `orphaned` (the record is
listed, never dropped).

## outputs export

Delivers outputs into an explicitly given `--dest` directory. Selection is
mandatory (`--execution` or `--asset` — an unbounded export is refused with
E-6). Behavior mirrors the agent tool: `manifest.json`
(`sicnu.output-manifest/1`) with per-entry SHA-256, ≤ 2 GiB / ≤ 500 files
budget (exceeding → `E-2:VALIDATION_FAILURE` `EXPORT_TOO_LARGE`), atomic
staged publish, per-entry `status:"missing"` on failures with the run
ending `EXPORT_PARTIAL` (exit 3, the manifest names what is missing).
`--zip[=<path>]` additionally zips the exported tree (default
`<dest>.zip`).

## outputs verify

Re-opens an exported tree: every `ok` manifest entry must exist under the
directory with matching size and SHA-256. Exit 0 clean; exit 2
(`E-2:VALIDATION_FAILURE`) on a missing manifest, size mismatch or digest
mismatch.

## outputs purge

`--temp` discards temporary-state outputs through the DataManager's
transactional reap (per-record: a failing file deletion never aborts the
sweep and is audited into the retention record's `failed[]` list). Committed
outputs are never purged here. `--dry-run` prints the plan (candidates)
without deleting anything. Every applied run appends an audit record
(schema `sicnu.retention-record/1`) to the workspace audit trail (see
`docs/agent/output-retention.md`).

## Exit codes

| Outcome | Exit |
| --- | --- |
| success (incl. `--dry-run`) | 0 |
| partial export (`EXPORT_PARTIAL`) | 3 (`E-3:EXECUTION_FAILURE`) |
| usage error / unknown subcommand / unknown project / unknown ids / unbounded export | 6 (`E-6:INVALID_INPUT`) |
| export budget exceeded (`EXPORT_TOO_LARGE`) | 2 (`E-2:VALIDATION_FAILURE`) |
| verify mismatch / missing manifest | 2 (`E-2:VALIDATION_FAILURE`) |

## Tests

`ctest -R cli_outputs` (subprocess e2e over the real `sicnu_geo_rs_cli`
binary against a fixture project built by `cli_outputs_fixture_setup`).
