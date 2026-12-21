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
```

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

## Exit codes

| case | exit | symbol |
|---|---|---|
| success | 0 | — |
| missing/unknown subcommand, missing target, unreadable target, missing `--execution`, unknown execution, bad `--limit`/`--from-ms`/`--to-ms`, missing store file, store present but unreadable | 6 | `E-6:INVALID_INPUT` |

Unreadable input files are `InvalidInput` (6) — the same failure class
keeps the same code across the published table and the `outputs` family.

## Examples

```
sicnu_geo_rs_cli history list project.qgz --json
sicnu_geo_rs_cli history list project.qgz --status=failed --limit=20
sicnu_geo_rs_cli history show project.qgz --execution=task-42 --json | jq '.data.record.paramSummary'
```
