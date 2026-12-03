# exp-rs external Pi bridge (standalone CLI, Pi 1.7.0)

The external bridge is the **ADR 0122** surface: a standalone Pi CLI drives
exp-rs through the first-party extension `pi/exp-rs-spatial.ts`, whose only
transport lives in `pi/mcp_bridge.ts`. This document records the contract
verified for the **Pi 1.7.0** CLI. The in-product copilot is a different
integration — see `pi/README.md` and
`docs/development/pi-product-agent/`; it never spawns `--mcp` and never uses
this bridge.

## Loading (Pi 1.7.0)

```sh
# Isolated configuration: settings, auth and sessions stay inside the owned
# directory and never touch the user-level ~/.pi.
pi --agent-dir "$PWD/.pi-exp-rs" -e pi/exp-rs-spatial.ts
```

- `PI_CODING_AGENT_DIR` (environment form) and `--agent-dir` (1.7.0 flag
  form) are equivalent for isolation; pick one and keep it consistent for a
  project tree.
- `pi/test/r40_c_agent_dir_isolation.test.mjs` proves both forms: all CLI
  configuration lands inside the supplied directory, no `~/.pi` tree appears
  elsewhere, and the user-level agent directory is untouched.
- No global install is required: the CLI used by the tests is the exact
  `@earendil-works/pi-coding-agent@1.7.0` devDependency of `pi/`
  (`npm install --ignore-scripts`), resolved by absolute path.

## Environment

| Variable | Meaning on 1.7.0 |
|---|---|
| `EXP_RS_MCP_BIN` | Binary launched with `--mcp` (auto-detects `build/sicnu_geo_rs`, `build-dev/…`). The tests use the production `surface_mcp_host`. |
| `EXP_RS_TOOL_CATEGORIES` | Bridged tool families; `exprs_status` always registers and reports what else bridged. |
| `SICNU_MCP_WORKSPACE` | Sandbox root for server file access (default-deny). |

## What 1.7.0 changes for this surface

- **Removed telemetry surfaces** (`enableInstallTelemetry`, `PI_TELEMETRY`):
  the bridge never referenced them; nothing to migrate.
- **`--agent-dir` flag**: first-class isolation without the environment
  variable; used by the r40 e2e.
- **`render()` readonly components / `notices.*` settings**: not used by the
  extension (no TUI components, no settings writes) — verified zero
  references.
- The bridge's own contract is unchanged: newline-delimited JSON-RPC over
  stdio, request/response correlation, cancellation, circuit breaker, and
  the F-PI-1 overflow recovery (a runaway line kills the child so the next
  request lazy-respawns).
- **Session teardown**: the extension stops every bridge on
  `session_shutdown` (the same contract the SDK's built-in MCP extension
  uses). Print mode (`pi -p` / `--mode json`) disposes the runtime and then
  lets the event loop drain without calling `process.exit()`; an MCP child
  holding open stdio pipes would otherwise pin the CLI forever.
  `pi/test/r40_c_session_shutdown.test.mjs` pins the unit contract and the
  r40 e2e proves the natural exit.

## Verification matrix (local evidence only)

| Claim | Test |
|---|---|
| Extension + bridge drive the real host through the 1.7.0 CLI with an isolated agent dir | `pi/test/r40_c_e2e_pi_1_7.test.mjs` (loopback model fixture, `exprs_status` reports the real handshake, two model rounds, user `~/.pi` snapshot unchanged) |
| Isolation of both directory forms | `pi/test/r40_c_agent_dir_isolation.test.mjs` |
| Single-transport ownership (no second McpBridge copy/constants/hooks) | `pi/test/no_drift.test.mjs` (F-PI-1/F-PI-2 drift guard) |
| Bridge lifecycle | `pi/test/mcp_bridge.test.mjs` |
| Existing behavior suite | `npm test` in `pi/` |

The e2e skips honestly (never green-fails) when the CLI devDependency or a
built `surface_mcp_host` is absent — absence is reported, never claimed as
passed. No test writes outside owned temp directories; no npm lifecycle
scripts run; no provider network is contacted (the model endpoint is a
loopback fixture defined in the isolated `models.json`).
