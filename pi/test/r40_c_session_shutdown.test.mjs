/**
 * R40-C session teardown: the extension must stop its MCP bridge children on
 * `session_shutdown`. Print mode (`pi -p` / `--mode json`) disposes the
 * runtime — which emits session_shutdown — and never calls process.exit();
 * the event loop only drains if no child with open stdio pipes remains.
 * Without this hook the r40 e2e reproduced a CLI that emitted agent_settled
 * and then hung until SIGTERM: the process.on("exit") fallback is unreachable
 * because the child it would kill is exactly what keeps the loop alive.
 *
 * Run: node --test pi/test/r40_c_session_shutdown.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

import { activeBridges } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const fakeServer = join(here, "fake_mcp_server.mjs");
const shellUrl = pathToFileURL(join(here, "..", "exp-rs-spatial.ts")).href;

/** Minimal ExtensionAPI double: the shell registers tools and one lifecycle
 * hook; the real SDK offers both (types.d.ts `on(...)`). */
function fakePi() {
  const tools = [];
  const handlers = new Map();
  return {
    tools,
    handlers,
    on(event, handler) {
      handlers.set(event, handler);
    },
    registerTool(def) {
      tools.push(def);
    },
  };
}

test("session_shutdown tears every bridge child down so the host can exit", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r40c-shutdown-"));
  const toolsFile = join(dir, "tools.json");
  writeFileSync(toolsFile, JSON.stringify([{ name: "meta:probe" }]));
  const saved = Object.fromEntries(
    ["EXP_RS_MCP_BIN", "EXP_RS_MCP_ARGS", "EXP_RS_TOOL_CATEGORIES"].map((k) => [k, process.env[k]]),
  );
  try {
    process.env.EXP_RS_MCP_BIN = fakeServer;
    // The fake server appends one line per spawn to its trailing counter file.
    process.env.EXP_RS_MCP_ARGS = `--tools-file ${toolsFile} ${join(dir, "counter")}`;
    process.env.EXP_RS_TOOL_CATEGORIES = "meta";
    const mod = await import(`${shellUrl}?r40shutdown=${Math.random()}`);
    const pi = fakePi();
    await mod.default(pi);

    // Tool registration connects the bridge eagerly (the catalog is listed
    // before tools register), so a live child exists and would pin the
    // event loop after the run settles.
    assert.ok(activeBridges.size > 0, "expected a live bridge after registration");

    const handler = pi.handlers.get("session_shutdown");
    assert.equal(typeof handler, "function", "extension must register a session_shutdown handler");
    await handler({ type: "session_shutdown", reason: "quit" });

    assert.equal(activeBridges.size, 0, "session_shutdown must stop every bridge");
  } finally {
    for (const bridge of [...activeBridges]) bridge.stop();
    for (const [k, v] of Object.entries(saved)) {
      if (v === undefined) delete process.env[k];
      else process.env[k] = v;
    }
    rmSync(dir, { recursive: true, force: true });
  }
});
