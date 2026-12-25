# CLI: `history` — persisted run history (never creates, never appends)

Run history center track (GOAL 04 / WP-C). The `history` command family
reads the persisted `sicnu.run-record/1` records that every execution
surface (GUI dialogs, CLI pipelines, MCP, copilot/Pi) writes at its Task
Center terminal state (ADR 0213). All errors follow the ADR 0211 stable
contract (exit codes 0–7 + the `E-n:SYMBOL` four-tuple; `--json` adds
`error_details`).

```
history list   <project.qgz|.qgs|.governance.db>
               [--status=completed|failed|canceled] [--algorithm=<id>]
               [--surface=gui|cli|mcp|pi] [--from-ms=N] [--to-ms=N]
               [--search=<text>] [--limit=N]
history show   <project.qgz|.qgs|.governance.db> --execution=task-N
history export <project.qgz|.qgs|.governance.db> --format=csv|json
               --out=<path> [list filters]
history prune  <project.qgz|.qgs|.governance.db> [--older-than=<days>]
               [--dry-run|--apply]
```

`history export` / `history prune` (GOAL 05 WP B) share the read-only open
discipline of the family; `prune --apply` is the family's only deliberate
write, and it is transactional per store.

> Wiring note (GOAL 05 D-9): the argv dispatch branch for `export`/`prune`
> lives in `src/cli/cli_commands.cpp`, which was held by open PR #2863 at
> track time — until that wiring lands, the two verbs are exercised through
> the command functions directly (tests/cli_history_export_fixture) and the
> real binary answers them with `E-6:INVALID_INPUT` "unknown history
> subcommand". This doc describes the published surface those commands
> already implement.

A project document argument resolves through the governance facade
(`<project>.governance.db`, the same derivation the asset panels use); a
`.db` path is taken verbatim. The family opens the resolved store with
`SQLITE_OPEN_READONLY` and `PRAGMA query_only`: it never creates the
file/table/indexes, switches WAL mode, or inserts, updates or deletes rows.
The store must already exist with the run-history table — the application
creates the additive table on its first run. A project without run history
yet is a usage error naming the resolution.

## history list

Newest-first records. Each entry carries the `sicnu.run-record/1` field
set minus the `schema` envelope key: `executionId` (`task-<taskId>` wire
form), `algorithmId`, `paramSummary` (`[{name, type, value[, pathReduced]}]`
— absolute-path values keep only the basename and carry the additive
`pathReduced` flag when they do; credential-like keys are `[redacted]`),
`status`, `startedAtMs`, `finishedAtMs` (epoch milliseconds),
`outputCount`, `parentExecutionIds`, `surface` and `pinnedAtMs`
(0 = unpinned), plus the additive `logTail` (≤200 lines; embedded
`password=…`-style secrets redacted) and `metrics` fields. Filters
AND-combine; `--limit` clamps after ordering (`--limit=0` = unbounded;
`--from-ms`/`--to-ms` must be integers). The `data` object is
`{records, count}`.

## history show

One record by wire execution id; `data` is `{record}`. Unknown ids refuse
with `E-6:INVALID_INPUT` (`hint: run 'history list' to discover execution
ids`); the record body is identical to the list form.

## history export

Writes the projected records to the operator-provided `--out` path — the
export lands only where you explicitly point it. `--format` is required and
exactly `csv` or `json`; the list filters (`--status/--algorithm/--surface/
--from-ms/--to-ms/--search/--limit`) ride along, so a filtered export
exports exactly the `history list` projection. The two formats are the SAME
record set: the JSON form is the `sicnu.run-history-export/1` document
(`{schema, generatedAtMs, source, count, records[]}`, each record carrying
the `sicnu.run-record/1` fields), the CSV form is one RFC 4180 row per
record with the record fields as columns (summary/array fields ride as JSON
text cells). Redaction is the record's own — basename-reduced paths and
`[redacted]` credentials — and export never widens it. The `data` object is
`{format, out, rows, bytes}`.

## history prune

Dry-run by default: builds the `sicnu.run-history-prune-plan/1` plan
(`{schema, db, older_than_days, cutoff_ms, total, pinned, candidates[],
candidate_count}`) — candidates are records finished before the cutoff
(`now - --older-than` days, default 90) that are not pinned; pinned records
are never candidates. The plan is computed read-only; nothing is deleted.

Only the explicit `--apply` executes the plan, in one transaction per
store: a candidate row is deleted only where `execution_id` matches AND
`pinned_at_ms <= 0`, so a pin that lands between planning and applying
still keeps the row. Any failure rolls the whole store's deletion back
(never a partial prune) and reports `E-6:INVALID_INPUT`-class failure with
the reason. `--apply` and `--dry-run` are mutually exclusive. The `data`
object is the plan plus `mode: dry-run|apply` and, on apply, `deleted`.

## Exit codes

| case | exit | symbol |
|---|---|---|
| success | 0 | — |
| missing/unknown subcommand, missing target, unreadable target, missing `--execution`, unknown execution, bad `--limit`/`--from-ms`/`--to-ms`, missing `--format`/unknown format/missing `--out` (export), bad `--older-than`, `--apply` + `--dry-run` together, missing store file, store present but unreadable, failed (rolled-back) prune, unwritable/creatable export destination | 6 | `E-6:INVALID_INPUT` |

Unreadable input files are `InvalidInput` (6) — the same failure class
keeps the same code across the published table and the `outputs` family.

## Examples

```
sicnu_geo_rs_cli history list project.qgz --json
sicnu_geo_rs_cli history list project.qgz --status=failed --limit=20
sicnu_geo_rs_cli history show project.qgz --execution=task-42 --json | jq '.data.record.paramSummary'
sicnu_geo_rs_cli history export project.qgz --format=csv --out=/tmp/runs.csv --status=completed
sicnu_geo_rs_cli history prune project.qgz --older-than=90            # dry-run plan
sicnu_geo_rs_cli history prune project.qgz --older-than=90 --apply    # confirmed delete
```
