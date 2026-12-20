# CLI: `history` — persisted run history (read-only)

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
`.db` path is taken verbatim. The store is opened read-only; nothing in
`history` mutates the governance DB.

## history list

Newest-first records. Each entry carries the full `sicnu.run-record/1`
field set: `executionId` (`task-<taskId>` wire form), `algorithmId`,
`paramSummary` (`[{name, type, value}]` — path values keep only the
basename, credential-like keys are `[redacted]`), `status`, `startedAtMs`,
`finishedAtMs` (epoch milliseconds), `outputCount`, `parentExecutionIds`,
`surface` and `pinnedAtMs` (0 = unpinned), plus the additive `logTail`
(≤200 lines) and `metrics` fields. Filters AND-combine; `--limit` clamps
after ordering. The `data` object is `{records, count, volatile}` —
`volatile: true` means the store degraded to a session-local buffer
(no governance DB reachable), so the history may be incomplete.

## history show

One record by wire execution id. Unknown ids refuse with `E-6:INVALID_INPUT`
(`hint: run 'history list' to discover execution ids`); the record body is
identical to the list form.

## Exit codes

| case | exit | symbol |
|---|---|---|
| success | 0 | — |
| missing/unknown subcommand, missing target, unreadable target, missing `--execution`, unknown execution, bad `--limit` | 6 | `E-6:INVALID_INPUT` |
| governance DB present but cannot be opened/read | 3 | `E-3:EXECUTION_FAILURE` |

## Examples

```
sicnu_geo_rs_cli history list project.qgz --json
sicnu_geo_rs_cli history list project.qgz --status=failed --limit=20
sicnu_geo_rs_cli history show project.qgz --execution=task-42 --json | jq '.data.record.paramSummary'
```
