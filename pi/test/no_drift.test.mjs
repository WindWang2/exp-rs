/**
 * Compiler 10.0 drift guard (review F-PI-1 / F-PI-2) — the TS bridge must
 * stay ONE implementation.
 *
 * Static floor: the extension shell (exp-rs-spatial.ts) imports the shared
 * McpBridge and never re-declares the transport (class, constants, teardown
 * hook). A second copy is exactly what let the startup-deadline fix drift
 * one way (F-PI-2) and the zombie-overflow behavior persist (F-PI-1).
 *
 * Behavioral floor: a runaway >32 MiB line kills the child — the next
 * request lazy-respawns onto a fresh process and SUCCEEDS (before the fix
 * the bridge zombied and every later call timed out).
 *
 * Run: node --test pi/test/*.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync, rmSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { McpBridge } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const fakeServer = join(here, "fake_mcp_server.mjs");
const bridgeSource = readFileSync(join(here, "..", "mcp_bridge.ts"), "utf8");
const extensionSource = readFileSync(join(here, "..", "exp-rs-spatial.ts"), "utf8");

test("the extension shell imports the shared bridge (no second implementation)", () => {
  assert.match(extensionSource, /from "\.\/mcp_bridge\.ts"/);
  // The transport must live in exactly one file: none of these may be
  // re-declared in the extension shell.
  assert.doesNotMatch(extensionSource, /class\s+McpBridge/);
  assert.doesNotMatch(extensionSource, /MAX_LINE_BUFFER_(CHARS|BYTES)\s*=/);
  assert.doesNotMatch(extensionSource, /STARTUP_TIMEOUT_MS\s*=/);
  assert.doesNotMatch(extensionSource, /REQUEST_TIMEOUT_MS\s*=/);
  assert.doesNotMatch(extensionSource, /new Set<McpBridge>/);
  assert.doesNotMatch(extensionSource, /function installExitHook/);
});

test("the shared bridge kills the child on a runaway line (F-PI-1 behavior anchor)", () => {
  // The overflow branch must route through the shared teardown instead of
  // only clearing the buffer. The kill itself lives in failDesyncedStream
  // (pinned by bridge_parity.test.mjs); `exited` flips via the child exit
  // handler so lazy respawn replaces the dead generation.
  const overflowBranch = bridgeSource.slice(
    bridgeSource.indexOf("MAX_LINE_BUFFER_BYTES) {"),
    bridgeSource.indexOf("private onLine"),
  );
  assert.ok(overflowBranch.length > 0, "overflow branch not found");
  assert.match(overflowBranch, /failDesyncedStream\(/);
  // The exit handler (not the overflow branch) owns the exited latch.
  const exitHandler = bridgeSource.slice(
    bridgeSource.indexOf('this.child.on("exit"'),
    bridgeSource.indexOf("child.stdin!.on"),
  );
  assert.ok(exitHandler.length > 0, "exit handler not found");
  assert.match(exitHandler, /this\.exited = true/);
});

test("the shared bridge clears the startup deadline on every settle path (F-PI-2)", () => {
  assert.match(bridgeSource, /cancelStartupDeadline/);
  // The fix shape is positional: `await Promise.race` inside a try whose
  // finally calls cancelStartupDeadline(). A loose regex would match any
  // earlier finally in the file.
  const raceAt = bridgeSource.indexOf("await Promise.race");
  assert.ok(raceAt >= 0, "initialize race not found");
  const tail = bridgeSource.slice(raceAt);
  const finallyAt = tail.indexOf("} finally {");
  const cancelAt = tail.indexOf("cancelStartupDeadline();");
  assert.ok(finallyAt >= 0, "startup try/finally missing");
  assert.ok(cancelAt > finallyAt, "cancelStartupDeadline not in the startup finally");
});

test("a >32 MiB unbounded line kills the child; the next request recovers", async (t) => {
  const { mkdtempSync } = await import("node:fs");
  const { tmpdir } = await import("node:os");
  // Host canary: the fake server runs via its shebang, which Windows cannot
  // exec (`spawn EFTYPE`, pre-existing limitation). Skip honestly there;
  // non-spawn failures are rethrown (a real regression must fail, not skip).
  {
    const canaryDir = mkdtempSync(join(tmpdir(), "pi-drift-canary-"));
    const probe = new McpBridge(fakeServer, [join(canaryDir, "s")]);
    let canSpawn = true;
    try {
      await probe.request("tools/call", {});
    } catch (err) {
      const msg = String(err?.message ?? err);
      // Launch-CLASS failures only: the bridge's own "Failed to launch"
      // prefix, or the Windows shebang EFTYPE. Everything else — a child
      // that spawned then died, a missing/renamed fixture (ENOENT), an
      // EPIPE from a real regression — is rethrown: the suite must fail
      // loudly, never skip green on a broken test fixture or bridge.
      if (!/^Failed to launch|EFTYPE/i.test(msg))
        throw err;
      canSpawn = false;
      console.log(`canary: fake MCP server cannot spawn on this host: ${msg}`);
    } finally {
      probe.stop();
      rmSync(canaryDir, { recursive: true, force: true });
    }
    if (!canSpawn) {
      t.skip("host cannot exec the fake MCP server (pre-existing Windows limitation)");
      return;
    }
  }
  const counter = join(mkdtempSync(join(tmpdir(), "pi-drift-")), "spawns");
  const bridge = new McpBridge(fakeServer, [counter]);
  try {
    // Healthy call first: spawn 1.
    assert.equal((await bridge.request("tools/call", {}))?.content?.[0]?.text, "ok");
    // Flood: the runaway line rejects the pending request…
    await assert.rejects(() => bridge.request("tools/call", { flood: true }), /response line exceeded/);
    // …and the child is dead (killed by the overflow branch). The kill is
    // asynchronous (SIGTERM, then the exit event flips `alive`), so poll for
    // it instead of asserting in the same tick as the rejection — the
    // in-tick assertion was a stale-shape false red (Track 9).
    for (let waited = 0; waited < 5000 && bridge.alive; waited += 25)
      await new Promise((r) => setTimeout(r, 25));
    assert.equal(bridge.alive, false);
    // The next request lazy-respawns and SUCCEEDS — before the fix the
    // bridge zombied and this call timed out against the desynced stream.
    const recovered = await bridge.request("tools/call", { after: "flood" });
    assert.equal(recovered?.content?.[0]?.text, "ok");
    assert.equal(bridge.alive, true);
  } finally {
    bridge.stop();
  }
});
