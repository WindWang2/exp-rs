# Headless CLI 3.0

`sicnu_geo_rs_cli` is the automation entry point for agents, scripts and
CI-style pipelines. The legacy flag surface (`--pipeline --list --schema
--resume --list-runs --export-catalog ...`) is preserved verbatim; the
command layer below is additive.

## Commands

The table is the complete command surface — `tests/test_cli_command_surface.cpp`
gates it against `isCliCommand()`/`dispatchCliCommand()` in
`src/cli/cli_commands.cpp`, so a command added to the code without a row (or a
row without a dispatch branch) fails the suite.

| command | sub-commands |
|---|---|
| `algorithms` | `list`, `search [text] [filters…]` — text or at least one filter is required (`--group g`, `--tag a,b`, `--purpose p`, `--task f`, `--modality m`, `--input-type T`, `--output-type T`, `--large-raster-safe`, `--limit n`, `--cursor n`), `schema <id>` |
| `run` | `<operator-id> [--param k=v ...] [--params-file f]` |
| `pipeline` | `run <file.json>`, `validate <file>`, `resume <run_id>` |
| `workflow` | `run <file>`, `validate <file>`, `list-runs`, `resume <id>` |
| `plugin` | `list`, `validate <plugin-dir>`, `doctor <plugin-dir>`, `test <plugin-dir>`, `enable <id>`, `disable <id>`, `install <package-dir>`, `uninstall <id>`, `inspect <id>`, `index`, `debug-bundle <id>` |
| `models` | `list`, `inspect <name>` |
| `catalog` | `export <dir>` |
| `project` | `info`, `validate`, `health`, `search`, `migrate`, `relink`, `lineage`, `import`, `export-manifest`, `audit` (each `<file.qgz\|.qgs>`) |
| `data` | `inspect`, `doctor`, `probe`, `capabilities`, `product describe`, `plan`, `stac <dataset>`, `identity <url>`, `cache status\|clear\|<url> [--bytes N]`, `cube plan\|window <spec.json> [-o out.tif]`, `mirror materialize\|stats …` |
| `data-doctor` | `run <path…>`, `report <in> --format html\|json --out <path>` |
| `history` | `list`, `show --execution=task-N` — run-record history over a project or governance DB |
| `data-providers` | (lists registered providers) |
| `dataset` | `create`, `inspect`, `validate`, `diff`, `stats`, `list`, `version`, `label-schema`, `split`, `leakage` |
| `experiment` | `create`, `inspect`, `compare`, `list`, `run` |
| `reproduce` | `export`, `validate`, `inspect`, `import`, `compare` |
| `lab` | `--lab <id\|.rules.json> --grade <artifact>`, `--lab <id> --batch <dir>`, `--self-check`, `--report` |
| `env-doctor` | (no sub-command; `--json` only — see `docs/deployment/env-doctor.md`) |
| `tools` | `list`, `search <query>`, `schema <tool-id>` |
| `batch` | `run <manifest.json\|jsonl> [--fail-fast] [--dry-run]`, `validate <manifest.json\|jsonl>` |
| `outputs` | `list <project.qgz> [filters] [--limit n] [--cursor n]`, `export <project.qgz> <dest> [--asset ID ...]`, `verify <manifest.json>`, `purge <project.qgz> [--temp] [--dry-run]` — see `docs/cli/outputs.md` |
| `doctor` | `bundle --out <zip>` — one-shot redacted support bundle (`sicnu.support-bundle/1`; exit 0 complete, 2 partial with `missing[]`, see `docs/cli/doctor-bundle.md`) |
| `session` | `<action>` — `run`, `resume`, `reconcile`, `status`, `timeline`, `export`, `pause`, `cancel`, `clear-pause`, `clear-cancel`, `approve-repair`, `clear_pause`, `clear_cancel`, `actions` (agent ops driver over OperationsCoordinator) |
| `passport` | `--path <file> [--json] [--teaching] [--diff <passport.json>]` |

Global flags are parsed by the command layer, so they must appear **after** the
command (`sicnu_geo_rs_cli algorithms list --json`); placed before it they reach
the legacy flag parser and are rejected as unknown options. `--offline` is the
one exception — it is stripped before routing and is accepted in any position.

## Machine-readable output

| flag | effect |
|---|---|
| `--json` | one JSON envelope on stdout: `{"ok":bool,"command":str,"data":...,"diagnostics":[...],"error":str?,"api_version":"3.0"}` |
| `--json-lines` | NDJSON records for multi-record results |
| `--quiet` | suppress non-essential output |
| `--progress-json` | NDJSON `{"type":"progress","percent":N,...}` on **stderr** |

stdout carries only the final envelope in `--json` mode; diagnostics and
progress go to stderr, so `| jq` pipelines are safe.

`algorithms search` runs the same authoritative engine as MCP
`search_algorithms`: all filters match declared descriptor metadata (AND
across fields, comma lists are ANY-of, case-insensitive), results share one
deterministic ranking, and `data` is `{algorithms, count, total, limit,
cursor, next_cursor, hints?}` — `hints` (zero hits only) carries the declared
filter vocabulary and closest id suggestions.

## Exit codes (stable contract)

| code | meaning |
|---|---|
| 0 | success |
| 1 | unclassified failure (legacy value preserved) |
| 2 | validation failure (schema/contract) |
| 3 | execution failure (operator/workflow step failed) |
| 4 | cancelled (SIGINT/SIGTERM or cooperative cancel) |
| 5 | missing dependency (unknown algorithm/model/plugin) |
| 6 | invalid input (malformed arguments/unreadable files) |
| 7 | runtime unavailable (core failed to initialize) |

## Error message format (stable contract)

Every command-level error is a four-tuple: **code + one-sentence reason +
expected/actual + suggested action**.

In text mode it is one stderr line:

```
[E-6:INVALID_INPUT] --dataset-db <path> is required; expected: --dataset-db <path>; hint: usage: dataset <subcommand> --dataset-db <path> [options]
```

`expected:`/`actual:` segments are present only when the failure is a
mismatch or names a resource; `hint:` carries the usage line or the fix.
In `--json` mode the envelope keeps its published fields and adds the same
tuple as an object:

```json
{"ok":false,"command":"dataset","error":"--dataset-db <path> is required",
 "error_details":{"code":"E-6:INVALID_INPUT","expected":"--dataset-db <path>",
                  "hint":"usage: dataset <subcommand> --dataset-db <path> [options]"},
 "data":null,"api_version":"3.0"}
```

The `E-<exit>:<SYMBOL>` code is anchored to the exit-code table above, so
scripts can match errors without parsing prose. Unknown-subcommand errors
carry the full valid vocabulary in `error_details.expected`
(e.g. `create|inspect|validate|...`).

This contract is stable: the fields above never change shape. The
agent/MCP surface uses a different error envelope
(`{success:false,error:{code,category,…}}`, the HarnessError taxonomy); the
two are bridged by additive adapters, never by converging this table — the
rationale, the mapping, and the deprecation-gated path to a future
`api_version` 4.0 envelope are recorded in
[docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md](../adr/0211-cli-error-contract-vs-agent-envelope-adapter.md).

## MCP server entry (desktop binary)

The desktop binary `sicnu_geo_rs` is the MCP server host. Two transports:

| launch | transport | notes |
|---|---|---|
| `sicnu_geo_rs --mcp` | stdio | JSON-RPC on stdin/stdout (the classic Pi bridge path) |
| `sicnu_geo_rs --mcp-http <port>` | MCP Streamable HTTP | loopback-only (`127.0.0.1`); `<port>` 0 = pick a random free port |
| `… --mcp-http-host <addr>` | — | optional bind address; literal IPv4/IPv6 only (hostnames are refused, never resolved); a NON-loopback address requires `--mcp-http-token-file` or startup fails with the missing item named (ADR 0222) |
| `… --mcp-http-token-file <path>` | — | opt-in bearer auth: the token file must be owner-only (`chmod 600`), ≤ 4 KiB, ≥ 16 bytes, visible ASCII only; every request then needs `Authorization: Bearer <token>` (uniform 401 otherwise); no hot reload |
| `SICNU_MCP_HTTP_TOKEN=<token>` | — | the second token source (exactly one of file / env): same byte contract, weaker because the environment is same-user readable; both given, or a set-but-empty variable, is a startup usage error |
| `… --mcp-http-max-sessions <n>` | — | session capacity 1..64 (default 1 = the historical single session); 503 past the capacity; idle sessions reaped only when > 1 (30 min default idle ceiling) |
| `… --mcp-http-token-grace <seconds>` | — | rotation grace (network-posture, ADR 0223): seconds a token keeps authenticating after a token-FILE rotation removed it (default 300; 0 = none); the file re-reads automatically — no restart; consecutive 401s per origin are throttled (0/100/200/400/800/1600/2000 ms, capped 2 s) |
| `… --mcp-http-max-sessions-per-client <n>` | — | per-client session ceiling (network-posture): how many concurrent sessions ONE origin address may hold (1..64); default = no per-client limit beyond the global capacity; a refused second session answers 503 `session capacity reached for this origin` |
| `… --mcp-http-allowed-origin <origin>` | — | repeatable remote Origin allow-list (network-posture): exact `scheme://host[:port]` matches; accepted only with a NON-loopback `--mcp-http-host` AND a token source, else startup refuses; matched requests get `Access-Control-Allow-Origin` + `Vary: Origin` (never `Allow-Credentials`), CORS preflight `OPTIONS` answered; unlisted origins stay 403 |
| `… --mcp-http-tls-cert <pem>` | — | PEM certificate for IN-PROCESS TLS (ADR 0225); must be given together with `--mcp-http-tls-key` (exactly one half is a startup refusal naming the missing item); the certificate must be unexpired at startup; the listener upgrades every accepted connection to TLS (min TLS 1.2, ALPN `http/1.1`, 10 s handshake ceiling — plaintext clients are closed without an HTTP response) |
| `… --mcp-http-tls-key <pem>` | — | PEM private key matching the certificate; the FILE rides the token-file contract: owner-only permissions (`chmod 600`), ≤ 1 MiB — an over-permissive key file is a startup refusal |
| `… --mcp-http-allow-plaintext` | — | explicit relief valve (ADR 0225): a NON-loopback bind WITHOUT TLS refuses at startup with both remedies named; with this flag the bind proceeds and one stderr warning line says tokens/payloads are wire-visible (a non-loopback bind still always needs a token source) |

`--mcp-http` announces the resolved port as one JSON line on stdout as soon
as the listener is up:

```json
{"mcp_http_port": 53291}
```

The entry binds per `--mcp-http-host`: the default is `127.0.0.1` (loopback),
and a NON-loopback literal IPv4/IPv6 binds only with a token source plus
in-process TLS (`--mcp-http-tls-cert/--mcp-http-tls-key`) or the explicit
`--mcp-http-allow-plaintext` relief valve (one stderr warning line);
`McpHttpBridge::listen()` enforces the address/token/transport posture in
one place and every refusal names the missing item (see
[docs/agent/mcp-resources.md](../agent/mcp-resources.md) § HTTP 传输 for the
endpoint/session contract, and `pi/README.md` § HTTP transport for pointing
the Pi extension at it via `EXP_RS_MCP_HTTP`). `<port>` is a decimal literal
in `0..65535` — anything else (missing, signed, padded, hex, out of range)
is a startup usage error: exit non-zero with one stderr line, before the
QGIS application is constructed. Given together with `--mcp`, the HTTP
transport wins; `--export-tools` / `--list-tools` keep their precedence over
either MCP mode. The same headless dependency set as `--mcp` applies
(workspace sandbox via `SICNU_MCP_WORKSPACE`, governance store, headless
data tools only).

Exit and session lifetime (ADR 0227): `--mcp-http` leaves its event loop on
`SIGINT` or `SIGTERM` and runs the shared teardown chain — in-flight tasks
are cancelled and the job engine is joined with a bounded deadline (default
5 s; tasks past the deadline are cancelled and finalized) — then exits with
code `0` on normal drain (a second signal terminates immediately via the
default disposition). Deleting a session (`DELETE /mcp` with
`Mcp-Session-Id`) closes that session and drops its subscriptions and
pending HTTP requests, but **does not cancel tasks it already submitted**:
they continue in the process-global TaskCenter and their committed outputs
remain readable by any session that knows the `execution_id`. Committed
outputs push `notifications/resources/updated` (`kind: "created"`) to
subscribed sessions of both `--mcp-http` and `--mcp` (the lookup runs one
event-loop turn after `assetAdded`, after derivation provenance is attached).

## Examples

```bash
sicnu_geo_rs_cli algorithms search ndvi --json
sicnu_geo_rs_cli run 'demo:stats' --param 'values=[1,2,3]' --json
sicnu_geo_rs_cli workflow validate my-workflow.json
sicnu_geo_rs_cli plugin doctor ~/.local/share/sicnu_geo_rs/plugins/org.example.cpp-operator-demo --json
```

### Minimal `run_workflow` pipeline (documented sample)

The MCP `run_workflow` tool accepts the same JSON documents as the CLI's
`--pipeline` lane. The smallest documented sample is
`data/pipelines/ndvi_smooth.json` — `rs:spectral_index` (NDVI) followed by
`opencv:gaussian_blur`. Every step carries a string `id` (the validator is
fail-closed about it, see `data/pipelines/README.md`); the second step reads
the first step's product through the workflow placeholder `$ndvi.output`
(the engine derives the DAG edge from the reference and substitutes the
produced path at dispatch), and the sample's paths are workspace-RELATIVE —
they resolve against `SICNU_MCP_WORKSPACE`, so the only preparation is
placing `input.tif` (a 4-band GeoTIFF) in the workspace:

```json
{"tool": "run_workflow", "arguments": {"pipeline": {"name": "ndvi_smooth_lab",
  "steps": [{"id": "ndvi", "operator": "rs:spectral_index", "params": {"input": "input.tif",
  "output": "ndvi.tif", "index": "NDVI", "nir": 4, "red": 3}},
  {"id": "smooth", "operator": "opencv:gaussian_blur", "params": {"input": "$ndvi.output",
  "output": "ndvi_smooth.tif", "kernelSize": 5, "sigma": 1.0}}]}}}
```

A run answers `{pipeline_id, status, stepCount, steps}` immediately and is
tracked — poll `get_workflow_status` (or read the run record) to convergence;
both artifacts land under the workspace and surface as `exp-rs://outputs/…`
resources.
