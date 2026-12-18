// r43_push_storm.test.mjs — Outputs management 三期 (WP A): notification
// storm backpressure. GOAL default 4: the bridge-side queue caps at 256
// entries; overflow drops the OLDEST frame and counts it — the read loop
// and the child must survive, and the bridge must stay usable afterwards.
//
// Run: node --test pi/test/r43_push_storm.test.mjs
import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import { McpBridge, NOTIFICATION_QUEUE_CAP } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const fakeServer = join(here, "fake_mcp_server.mjs");

let spawnWorks = null;
async function canarySpawns() {
  if (spawnWorks !== null) return spawnWorks;
  const dir = mkdtempSync(join(tmpdir(), "r43-storm-canary-"));
  const bridge = new McpBridge(fakeServer, [join(dir, "counter")]);
  try {
    await bridge.request("tools/call", {});
    spawnWorks = true;
  } catch (err) {
    const msg = String(err?.message ?? err);
    if (!/^Failed to launch|EFTYPE/i.test(msg)) throw err;
    spawnWorks = false;
    console.log(`canary: fake MCP server cannot spawn on this host: ${msg}`);
  } finally {
    bridge.stop();
    rmSync(dir, { recursive: true, force: true });
  }
  return spawnWorks;
}
const canSpawnFakeServer = await canarySpawns();
const kSkipReason = "host cannot exec the fake MCP server (pre-existing Windows limitation)";
const testSpawn = (name, fn) =>
  test(name, { skip: canSpawnFakeServer ? false : kSkipReason }, fn);

testSpawn("a 300-notification storm drops the oldest past the cap and keeps the bridge healthy", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r43-storm-"));
  const received = [];
  let handlerThrows = 0;
  const bridge = new McpBridge(fakeServer, ["--push-capabilities", join(dir, "counter")], {
    onNotification: (n) => {
      if (n.params?.poison) throw new Error("poison frame");
      received.push(n.params?.i);
    },
  });
  try {
    await bridge.request("tools/call", {});
    assert.equal(bridge.pushCapable, true);

    // One tools/call whose reply carries a burst of 300 notifications plus
    // a poison frame (exception containment: the throwing consumer must
    // not kill the drain or the child). All frames land in ONE read pass,
    // so the FIFO cap decides deterministically.
    const burst = [];
    for (let i = 0; i < 300; i++) {
      burst.push({ params: { i, kind: "created", uri: `exp-rs://outputs/t-${i}/a` } });
    }
    burst.push({ params: { poison: true } });
    await bridge.request("tools/call", {
      name: "x",
      arguments: { emit_notifications: burst },
    });
    // Drain is batched on setImmediate; give it a few turns.
    await new Promise((resolve) => setTimeout(resolve, 120));

    assert.equal(bridge.receivedNotifications, 301);
    assert.equal(bridge.droppedNotifications, 301 - NOTIFICATION_QUEUE_CAP);
    // 301 frames queued, cap 256 → the first 45 (oldest) were dropped; the
    // handler saw exactly the 256 survivors MINUS the poison frame's slot
    // (it survived into delivery, where it threw and was contained).
    assert.equal(received.length, NOTIFICATION_QUEUE_CAP - 1);
    assert.deepEqual(received[0], 301 - NOTIFICATION_QUEUE_CAP);
    assert.equal(bridge.handlerFailures, 1);

    // The bridge is still healthy: requests keep working after the storm.
    const result = await bridge.request("tools/call", { name: "x" });
    assert.equal(result?.content?.[0]?.text, "ok");
  } finally {
    bridge.stop();
    rmSync(dir, { recursive: true, force: true });
  }
});

testSpawn("a slow consumer never blocks the read loop (interleaved drains)", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r43-slow-"));
  let delivered = 0;
  const bridge = new McpBridge(fakeServer, ["--push-capabilities", join(dir, "counter")], {
    onNotification: () => {
      delivered++;
      // Simulate per-frame work: the drain loop must still finish all
      // queued frames (bounded per burst) without wedging requests.
      const spinStart = Date.now();
      while (Date.now() - spinStart < 2) {} // 2 ms busy per frame
    },
  });
  try {
    await bridge.request("tools/call", {});
    const burst = [];
    for (let i = 0; i < 64; i++) {
      burst.push({ params: { i, kind: "created", uri: `exp-rs://outputs/t/a-${i}` } });
    }
    const started = Date.now();
    await bridge.request("tools/call", {
      name: "x",
      arguments: { emit_notifications: burst },
    });
    // The tools/call reply is NOT hostage to the drain: it resolves while
    // the notification queue is still draining.
    assert.ok(Date.now() - started < 1000, "reply not blocked by the drain");
    await new Promise((resolve) => setTimeout(resolve, 400));
    assert.equal(delivered, 64);
    assert.equal(bridge.droppedNotifications, 0);
  } finally {
    bridge.stop();
    rmSync(dir, { recursive: true, force: true });
  }
});
