# `doctor bundle` — one-shot support bundle (CLI)

GOAL 02 / WP-B surface over the Qt-free DiagnosticsBundle core
(`src/app/diagnostics_bundle.{h,cpp}`). The command collects, redacts and
packages "what happened on this machine" into one zip for support:

```text
sicnu_geo_rs_cli doctor bundle --out <path.zip>
```

The only write target is the `--out` path given on the command line (the
desktop panel's button does the same behind a file dialog) — nothing is
uploaded.

## Bundle contents

Members are staged, redacted, then packed as STORE (uncompressed) zip
entries — byte-identical to the staged files, readable by any standard unzip
tool. `manifest.json` carries `sicnu.support-bundle/1`:

```json
{
  "schema": "sicnu.support-bundle/1",
  "generatedAtMs": 1765929600000,
  "build":  { "gitSha": "…", "version": "…", "platform": "linux" },
  "redaction": ["secret-assignment", "bearer-token", "query-secret",
                "endpoint-host", "home-path", "email"],
  "missing": ["receipts/node-runtime.json (file not found)", "…"],
  "files":  [ { "name": "env-doctor.json", "bytes": 1234, "sha256": "<64 hex>" } ]
}
```

| member | source | when missing |
| --- | --- | --- |
| `env-doctor.json` | `runEnvironmentDoctor` (`exp.env.report.v1`) | never (pure in-memory probe) |
| `faults.json` | fault registry `armedFaults()` snapshot | never |
| `build.json` | build identity (git sha, version, platform) | never |
| `data-doctor-summary.json` | the desktop panel's most recent batch report | `missing[]` when no report was produced yet |
| `receipts/pi-runtime.json`, `receipts/pi-product.json`, `receipts/python-runtime.json`, `receipts/node-runtime.json` | `<installationPrefix>/share/sicnu-geo-rs/*.json` | `missing[]` per absent receipt (the node slot has no producer yet) |
| `metrics/agent-run-metrics.json` | most recent N `agent.run.metrics` trace records (fixed fields only — no profile/endpoint/model text) | `missing[]` when no trace sink is installed |
| `logs/<name>.tail.log` | tail of each configured log/trace file, ≤ 2,000 lines per file (the NDJSON trace files behind `SICNU_TRACE=1` are wired by both surfaces) | `missing[]` when no log file exists, or "no sources configured" when tracing is off |
| `manifest.json` | written last; lists every member above with byte count and sha256 | never |

Budgets (GOAL autonomy default 4): staged total ≤ 50 MiB, collection ≤ 60 s
wall clock, log tails ≤ 2,000 lines per file. A member that would exceed its
budget lands in `missing[]` instead — the bundle is still generated.

## Redaction

Every textual member passes all seven rules before it is written; a hit that
is merely plausible is still redacted (`<redacted>` / `<home>` /
`<endpoint>` / `<email>`). The applied rule names are recorded in
`manifest.redaction[]`, and `missing[]` entries pass the same redaction so a
user path can never leak through a failure reason.

Rules apply in the order listed (bearer first — the assignment rule must
never consume the literal word "Bearer"); plural key forms
(`tokens`, `api_keys`, …) and JSON-escaped quoted values are covered.

| rule | matches | replacement |
| --- | --- | --- |
| `bearer-token` | `Bearer <token>` (≥ 8 token chars) | token → `<redacted>` |
| `basic-auth` | `Authorization:` / `Proxy-Authorization:` header form with a `Basic`, `Digest`, `Negotiate` or `NTLM` scheme — the rest of the header line (runs before `secret-assignment`, which would otherwise consume only the scheme word and leave the credentials) | credentials → `<redacted>` |
| `secret-assignment` | `(api[_-]?keys?\|tokens?\|secrets?\|passwords?\|pwds?\|authorizations?\|credentials?\|keys?)` followed by `:`/`=` and a value (kv and JSON forms, escape-aware quotes) | value → `<redacted>` |
| `query-secret` | URL query `key/token/sig/signature/access_token=<value>` | value → `<redacted>` |
| `endpoint-host` | `userinfo:password@` credentials are dropped entirely; host of `http(s)/tcp/ws(s)/postgresql/mysql/redis/ssh/ftp` URLs (scheme and port kept) | userinfo removed, host → `<endpoint>` |
| `home-path` | the process's real user home directory (never hardcoded; JSON-escaped form covered) | → `<home>` |
| `email` | email addresses | → `<email>` |

Canary-locked: `test_diagnostics_bundle_redaction` injects synthetic keys,
tokens, user paths, endpoints and addresses into receipts/logs and asserts
they appear in **no** staged member and not in the raw zip bytes.

## Exit codes (stable contract, ADR 0211)

| code | when |
| --- | --- |
| 0 | every member collected; `manifest.missing[]` empty |
| 2 | partial success — **the zip IS generated**; `manifest.missing[]` (text mode: `missing:` lines on stderr) names the unavailable members. Same degraded-verdict code env-doctor uses |
| 3 | the zip — or the manifest.json staging step — could not be written |
| 6 | usage error — missing/empty `--out`, unknown argument, unknown subcommand |
| 7 | the staging directory cannot be created |

With `--json`, `data` is the `sicnu.support-bundle/1` manifest plus
`zipPath` and `zipBytes`; a partial run keeps `ok:false` with the manifest
riding along (scripts read `data.missing[]` to distinguish "incomplete
bundle" from "failed tool").
