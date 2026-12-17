# exp-rs external Pi bridge (standalone CLI, Pi 1.10.0)

The external bridge is the **ADR 0122** surface: a standalone Pi CLI drives
exp-rs through the first-party extension `pi/exp-rs-spatial.ts`, whose only
transport lives in `pi/mcp_bridge.ts`. This document records the contract
verified for the **Pi 1.10.0** CLI (the 1.7.0/1.8.0 records stay in the
frozen r40/r41 tests and the git history of this file; the pending-namespace
surface is covered by the r42 tests). The in-product copilot is a different
integration — see `pi/README.md` and
`docs/development/pi-product-agent/`; it never spawns `--mcp` and never uses
this bridge.

## Loading (Pi 1.10.0)

```sh
# Isolated configuration: settings, auth and sessions stay inside the owned
# directory and never touch the user-level ~/.pi.
pi --agent-dir "$PWD/.pi-exp-rs" -e pi/exp-rs-spatial.ts
```

- `PI_CODING_AGENT_DIR` (environment form) and `--agent-dir` (flag form) are
  equivalent for isolation; pick one and keep it consistent for a project
  tree.
- `pi/test/r40_c_agent_dir_isolation.test.mjs` proves both forms: all CLI
  configuration lands inside the supplied directory, no `~/.pi` tree appears
  elsewhere, and the user-level agent directory is untouched.
- No global install is required: the CLI used by the tests is the exact
  `@earendil-works/pi-coding-agent@1.10.0` devDependency of `pi/`
  (`npm install --ignore-scripts`), resolved by absolute path.

## Environment

| Variable | Meaning |
|---|---|
| `EXP_RS_MCP_BIN` | Binary launched with `--mcp` (auto-detects `build/sicnu_geo_rs`, `build-dev/…`). The tests use the production `surface_mcp_host`. |
| `EXP_RS_TOOL_CATEGORIES` | Bridged tool families; `exprs_status` always registers and reports what else bridged. |
| `SICNU_MCP_WORKSPACE` | Sandbox root for server file access (default-deny). |

## What 1.8.0 changes for this surface

- **`SessionManager.open(path)` default-directory change**: without an
  explicit session directory, new sessions are created in the default
  directory of the session's cwd. The bridge e2e always runs with an
  explicit isolated agent dir and the in-product wrapper never calls
  `open()` at all (asserted in
  `pi/product-runtime/test/breaking-changes-1-8.test.mjs`); the explicit
  `--session-dir` placement is pinned by `pi/test/r41_c_session_dir.test.mjs`.
- **`getShellConfig()` Windows env transport**: the extension never spawns a
  shell (its child is the `--mcp` server, and the env allowlist strips
  shell-related variables); zero references, nothing to migrate.
- **MCP `2026-07-28` stateless revision**: the CLI client starts every
  connection with `initialize` and only falls back to the stateless revision
  with servers that reject `initialize` (or when forced by
  `"protocol": "2026-07-28"` in the optional `mcp.json`). The exp-rs
  `--mcp` server keeps the standard `initialize` handshake, so it works
  unchanged; `src/agent/mcp_server.cpp` needs no revision switch. The
  optional `mcp.json` fragment may now carry
  `"$schema": "https://pi.dev/schemas/mcp.schema.json"` for editor
  validation (see `pi/README.md`).
- **OpenRouter image API rename**: no OpenRouter reference in the extension
  or the bridge — nothing to migrate.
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
  r41 e2e proves the natural exit on the 1.8.0 CLI.

## Verification matrix (local evidence only)

| Claim | Test |
|---|---|
| Extension + bridge drive the real host through the 1.8.0 CLI with an isolated agent dir | `pi/test/r41_c_e2e_pi_1_8.test.mjs` (loopback model fixture, `exprs_status` reports the real handshake, two model rounds, user `~/.pi` snapshot unchanged) |
| Explicit `--session-dir` placement (1.8.0 breaking-change contract) | `pi/test/r41_c_session_dir.test.mjs` |
| Same chain on the frozen 1.7.0 record | `pi/test/r40_c_e2e_pi_1_7.test.mjs` |
| Isolation of both directory forms | `pi/test/r40_c_agent_dir_isolation.test.mjs` |
| Single-transport ownership (no second McpBridge copy/constants/hooks) | `pi/test/no_drift.test.mjs` (F-PI-1/F-PI-2 drift guard) |
| Bridge lifecycle | `pi/test/mcp_bridge.test.mjs` |
| Existing behavior suite | `npm test` in `pi/` |

The e2e skips honestly (never green-fails) when the CLI devDependency or a
built `surface_mcp_host` is absent — absence is reported, never claimed as
passed. No test writes outside owned temp directories; no npm lifecycle
scripts run; no provider network is contacted (the model endpoint is a
loopback fixture defined in the isolated `models.json`).
