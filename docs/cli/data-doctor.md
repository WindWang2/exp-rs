# `data-doctor` — batch dataset diagnosis (CLI)

Phase-2 WP B surface over the Qt-free doctor kernels
(`src/geospatial/doctor/data_doctor_batch.h` + `data_doctor_report_render.h`).
Read-only: the command diagnoses, it never repairs. Concurrency is fixed at 2
workers; the per-dataset budget defaults to 30 s (`--timeout`, max 120) and is
enforced at the kernel's phase boundaries.

```text
sicnu_geo_rs_cli data-doctor run <path…> [--timeout <seconds>]
sicnu_geo_rs_cli data-doctor report <in> --format html|json --out <path>
```

Global output flags (`--json`, `--json-lines`, `--quiet`, `--progress-json`)
are stripped from the argument list by both subcommands; `--json` and
`--json-lines` switch the stdout envelope, `--quiet`/`--progress-json` are
accepted and currently carry no additional behavior on this command.

## `run`

Examines every path (files, vector sources, remote URLs the transport policy
accepts) and prints one line per finding, then a summary line:

```text
ERROR [readability] /tmp/garbage.tif — GDAL open failed: not recognized…
DATA DOCTOR 2 input(s), 2 completed, 0 cancelled, 0 timed out, 1 error(s), 0 warning(s)
```

With `--json`, `data` is one `sicnu.doctor-report/1` document:

```json
{
  "kind": "sicnu.doctor-report",
  "schema": "sicnu.doctor-report/1",
  "generatedAt": 1765267200000,
  "inputs":  [ { "path": "…", "state": "completed", "readable": false, "error_count": 1, "…": "…" } ],
  "findings": [ { "path": "…", "state": "completed", "check": "readability",
                  "severity": "error", "message": "…" } ],
  "summary": { "total": 2, "completed": 2, "cancelled": 0, "timeout": 0,
               "errors": 1, "warnings": 0 }
}
```

`generatedAt` is epoch milliseconds. Every input yields a usable report — a
missing or corrupt file is a finding, never a command failure, so one bad
input never blocks or fails the others.

## `report`

Re-renders a `sicnu.doctor-report/1` document (the `run --json` output, or the
desktop panel's JSON export) into `--format json` (normalized passthrough) or
`--format html` (standalone, dependency-free table; every dynamic string is
HTML-escaped, including hostile finding text). The input must be a
`kind: "sicnu.doctor-report"` JSON document.

## Exit codes (stable contract, ADR 0211)

| code | when |
| --- | --- |
| 0 | the batch or the re-render finished — **data-quality verdicts live in the report** (`summary.errors`/`summary.warnings`), not in the exit code; scripts tell "bad data" from "failed tool" via the document |
| 4 | the run was interrupted (SIGINT/SIGTERM) — in BOTH output modes; inputs already examined ride along in the report (partial results are honest results) |
| 6 | usage error: no/unknown subcommand, no paths, `--timeout` outside 1–120, missing/unreadable/`<in>` not a doctor-report document, missing `--out`, unwritable `--out` |

Errors carry the four-tuple (`[E-6:INVALID_INPUT] …` line, and `error_details`
with `code`/`expected`/`actual`/`hint` under `--json`); the subcommand
vocabulary (`run|report`, `html|json`) is named in `error_details.expected`.

## Repair actions

The CLI never repairs. Repair submission is a desktop-panel action routed
through the Task Center, recorded as one JSON line per submission in the
panel's audit trail (`<AppLocalDataLocation>/doctor-audit.jsonl`,
schema `sicnu.doctor-audit/1`).
