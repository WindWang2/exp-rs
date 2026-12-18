// r43_push_forward.test.mjs — Outputs management 三期 (WP A): the bridge
// forwards inbound notifications/resources/* to the shell, and the shell
// turns them into exp-rs.outputs.updated Pi session messages. Three seams,
// mirroring the established pi-test styles:
//   • bridge-level (real transport + fake server): push-capability
//     detection, notification forwarding, unknown-method pass-through;
//   • shell-level (real extension shell + fake Pi host): subscribe →
//     server push → session message; list_changed → re-list diff →
//     session message; unknown kinds counted, not fatal;
//   • source-level: the drop point in mcp_bridge.ts is gone (the gate's
//     `rg 'notifications/resources' pi/mcp_bridge.ts ≥ 1` contract).
//
// Run: node --test pi/test/r43_push_forward.test.mjs
import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { readFileSync } from "node:fs";
import { McpBridge, NOTIFICATION_QUEUE_CAP, activeBridges } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const fakeServer = join(here, "fake_mcp_server.mjs");
const shellUrl = pathToFileURL(join(here, "..", "exp-rs-spatial.ts")).href;
const piDir = join(here, "..");
const bridgeSource = readFileSync(join(piDir, "mcp_bridge.ts"), "utf8");
const shellSource = readFileSync(join(piDir, "exp-rs-spatial.ts"), "utf8");

// ── host canary (same discipline as mcp_bridge.test.mjs) ─────────────────
let spawnWorks = null;
async function canarySpawns() {
  if (spawnWorks !== null) return spawnWorks;
  const dir = mkdtempSync(join(tmpdir(), "r43-canary-"));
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

// ── bridge-level: forwarding + capability detection ──────────────────────

testSpawn("bridge forwards notifications/resources/* and detects push capability", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r43-forward-"));
  const bridge = new McpBridge(fakeServer, ["--push-capabilities", join(dir, "counter")], {
    onNotification: (n) => received.push(n),
  });
  const received = [];
  try {
    // First request completes the handshake (capabilities captured).
    await bridge.request("tools/call", {});
    assert.equal(bridge.pushCapable, true, "server advertised resources.subscribe");
    assert.ok(bridge.serverCapabilities?.resources?.subscribe === true);

    // One notification frame rides the same stdout framing.
    const params = {
      uri: "exp-rs://outputs/task-7/asset-9",
      kind: "created",
      executionId: "task-7",
      assetId: "asset-9",
    };
    await bridge.request("tools/call", {
      name: "x",
      arguments: { emit_notification: { params } },
    });
    // Drain is async (setImmediate) — wait one macrotask turn.
    await new Promise((resolve) => setTimeout(resolve, 50));
    assert.equal(received.length, 1, `forwarded frames: ${JSON.stringify(received)}`);
    assert.equal(received[0].method, "notifications/resources/updated");
    assert.deepEqual(received[0].params, params);
    assert.equal(bridge.receivedNotifications, 1);
    assert.equal(bridge.droppedNotifications, 0);
  } finally {
    bridge.stop();
    rmSync(dir, { recursive: true, force: true });
  }
});

testSpawn("bridge passes non-resources notifications through with counters", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r43-other-"));
  const received = [];
  const bridge = new McpBridge(fakeServer, [join(dir, "counter")], {
    onNotification: (n) => received.push(n),
  });
  try {
    await bridge.request("tools/call", {
      name: "x",
      arguments: {
        emit_notification: { method: "notifications/progress", params: { token: 1 } },
      },
    });
    await new Promise((resolve) => setTimeout(resolve, 50));
    // The bridge forwards ALL server notifications (method-agnostic seam —
    // filtering/kind policy lives in the shell per GOAL default 2).
    assert.equal(received.length, 1);
    assert.equal(received[0].method, "notifications/progress");
    assert.equal(bridge.receivedNotifications, 1);
    assert.equal(bridge.pushCapable, false, "legacy capabilities object");
  } finally {
    bridge.stop();
    rmSync(dir, { recursive: true, force: true });
  }
});

testSpawn("queue cap constant is exported for the storm contract", () => {
  assert.equal(NOTIFICATION_QUEUE_CAP, 256);
});

test("source-level: the notification drop point is replaced by forwarding", () => {
  // The gate contract: the bridge must reference notifications/resources.
  assert.match(bridgeSource, /notifications\/resources/);
  // The old bare drop must be gone — notifications route to the seam.
  assert.doesNotMatch(bridgeSource, /msg\.id === undefined \|\| msg\.id === null\) return;\s*\/\/ notification/);
  assert.match(bridgeSource, /onNotificationFrame/);
  assert.match(bridgeSource, /NOTIFICATION_QUEUE_CAP = 256/);
});

test("source-level: shell keeps the session-message contract", () => {
  assert.match(shellSource, /customType: "exp-rs\.outputs\.updated"/);
  assert.match(shellSource, /deliverAs: "followUp"/);
  assert.match(shellSource, /handleServerNotification/);
  assert.match(shellSource, /notifications\/resources\/updated/);
  assert.match(shellSource, /notifications\/resources\/list_changed/);
});

// ── shell-level: subscribe → push → session message ──────────────────────

function fakePi() {
  const tools = [];
  const messages = [];
  return {
    tools,
    messages,
    on() {},
    registerTool(def) {
      tools.push(def);
    },
    sendMessage(message, options) {
      messages.push({ message, options });
    },
  };
}
const toolByName = (pi, name) => pi.tools.find((t) => t.name === name);

const kEnvKeys = ["EXP_RS_MCP_BIN", "EXP_RS_MCP_ARGS", "EXP_RS_TOOL_CATEGORIES"];

async function loadShell(pi, { extraArgs, resourcesFile } = {}) {
  const dir = mkdtempSync(join(tmpdir(), "r43-shell-"));
  const counter = join(dir, "counter");
  const saved = Object.fromEntries(kEnvKeys.map((k) => [k, process.env[k]]));
  try {
    process.env.EXP_RS_MCP_BIN = fakeServer;
    process.env.EXP_RS_MCP_ARGS =
      [...(extraArgs ?? []), counter].join(" ") +
      (resourcesFile ? "" : " --tools-file " + join(dir, "tools.json"));
    if (resourcesFile) process.env.EXP_RS_MCP_ARGS += " --resources-file " + resourcesFile;
    else writeFileSync(join(dir, "tools.json"), "[]");
    const mod = await import(`${shellUrl}?r43=${Math.random()}`);
    await mod.default(pi);
    return { dir, mod };
  } finally {
    for (const [k, v] of Object.entries(saved)) {
      if (v === undefined) delete process.env[k];
      else process.env[k] = v;
    }
  }
}

function cleanup(dir) {
  for (const b of [...activeBridges]) b.stop();
  rmSync(dir, { recursive: true, force: true });
}

testSpawn("subscribe on a push-capable server yields a session message from the push", async () => {
  const pi = fakePi();
  const uri = "exp-rs://outputs/task-42/asset-7";
  const { dir } = await loadShell(pi, {
    extraArgs: ["--push-capabilities", `--push-trigger-uri ${uri}`],
  });
  try {
    const subscribe = toolByName(pi, "exprs_subscribe_outputs");
    assert.ok(subscribe, "exprs_subscribe_outputs registered");
    const result = await subscribe.execute("call-1", { uri }, undefined);
    const body = JSON.parse(result.content[0].text);
    assert.equal(body.subscribed, uri);
    assert.match(body.delivery, /server push/);

    // The fake pushed notifications/resources/updated right after the
    // subscribe request; the bridge drain + shell handler run async.
    await new Promise((resolve) => setTimeout(resolve, 100));
    const pushed = pi.messages.filter((m) => m.message.customType === "exp-rs.outputs.updated");
    assert.equal(pushed.length, 1, `messages: ${JSON.stringify(pi.messages)}`);
    assert.match(pushed[0].message.content, /created/);
    assert.deepEqual(pushed[0].message.details, {
      uri,
      kind: "created",
      executionId: "task-42",
      assetId: "asset-7",
    });
    assert.deepEqual(pushed[0].options, { deliverAs: "followUp" });

    // Status reports push mode with the forwarded counters.
    const status = toolByName(pi, "exprs_status");
    const out = await status.execute("call-2", {}, undefined);
    assert.match(out.content[0].text, /outputs push: push/);
    assert.equal(out.details.outputsPush.mode, "push");
    assert.ok(out.details.outputsPush.receivedNotifications >= 1);
  } finally {
    cleanup(dir);
  }
});

testSpawn("list_changed triggers one re-list diff → session message", async () => {
  const pi = fakePi();
  const dir = mkdtempSync(join(tmpdir(), "r43-listchg-"));
  const resourcesFile = join(dir, "resources.json");
  const entry = (uri) => ({ uri, name: uri, description: "", mimeType: "image/tiff" });
  writeFileSync(resourcesFile, JSON.stringify({ resources: [entry("exp-rs://outputs/task-1/asset-a")] }));
  try {
    // resources/list #1 seeds the baseline (v1); AFTER answering it the
    // fake emits list_changed; the shell's re-list (#2, delayed) then
    // reads the rewritten v2 → exactly one created delta.
    const { dir: shellDir } = await loadShell(pi, {
      extraArgs: ["--push-capabilities", "--delay-resources-list 120", "--list-changed-after-list 1"],
      resourcesFile,
    });
    try {
      const subscribe = toolByName(pi, "exprs_subscribe_outputs");
      await subscribe.execute("call-1", { uri: "exp-rs://outputs/task-1" }, undefined);
      // Rewrite AFTER the baseline seeding landed (#1 answered before the
      // list_changed emission, and the tool awaited the seed).
      writeFileSync(
        resourcesFile,
        JSON.stringify({
          resources: [
            entry("exp-rs://outputs/task-1/asset-a"),
            entry("exp-rs://outputs/task-1/asset-b"),
          ],
        }),
      );
      await new Promise((resolve) => setTimeout(resolve, 400));
      const deltas = pi.messages
        .filter((m) => m.message.customType === "exp-rs.outputs.updated")
        .map((m) => m.message.details);
      assert.deepEqual(deltas, [
        {
          uri: "exp-rs://outputs/task-1/asset-b",
          kind: "created",
          executionId: "task-1",
          assetId: "asset-b",
        },
      ]);
    } finally {
      cleanup(shellDir);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

testSpawn("unknown notification kinds are counted, never fatal", async () => {
  const pi = fakePi();
  const { dir } = await loadShell(pi, {
    extraArgs: [
      "--push-capabilities",
      "--push-trigger-uri exp-rs://outputs/task-9/asset-1",
      "--push-trigger-kind teleported",
    ],
  });
  try {
    const subscribe = toolByName(pi, "exprs_subscribe_outputs");
    // The trigger frame carries an unknown kind: ignored + counted (GOAL
    // default 2), nothing delivered, session stays healthy.
    await subscribe.execute("call-1", { uri: "exp-rs://outputs/task-9/asset-1" }, undefined);
    await new Promise((resolve) => setTimeout(resolve, 150));
    const delivered = pi.messages.filter((m) => m.message.customType === "exp-rs.outputs.updated");
    assert.equal(delivered.length, 0, `unknown kind not delivered: ${JSON.stringify(pi.messages)}`);

    const status = toolByName(pi, "exprs_status");
    const out = await status.execute("call-2", {}, undefined);
    assert.equal(out.details.outputsPush.unknownKinds, 1);
    assert.equal(out.details.outputsPush.unknownMethods, 0);
    assert.match(out.content[0].text, /unknown kinds: 1/);
    // The known-kind delivery path is contracted by the subscribe→push
    // test above; the bridge-level received counter saw the frame.
    assert.ok(out.details.outputsPush.receivedNotifications >= 1);
  } finally {
    cleanup(dir);
  }
});

test("source-level: unknown kinds are ignored + counted, not fatal", () => {
  assert.match(shellSource, /pushStats\.unknownKinds\+\+/);
  assert.match(shellSource, /pushStats\.unknownMethods\+\+/);
  assert.match(shellSource, /NOTIFICATION_KINDS/);
  // GOAL default 2: fallback-polling status flag exists.
  assert.match(shellSource, /fallback-polling/);
});

testSpawn("push dedupe: an updated frame is not re-emitted by the coalesced list_changed", async () => {
  const pi = fakePi();
  const dir = mkdtempSync(join(tmpdir(), "r43-dedupe-"));
  const resourcesFile = join(dir, "resources.json");
  const entry = (uri) => ({ uri, name: uri, description: "", mimeType: "image/tiff" });
  writeFileSync(resourcesFile, JSON.stringify({ resources: [entry("exp-rs://outputs/task-1/asset-a")] }));
  try {
    const { dir: shellDir } = await loadShell(pi, {
      extraArgs: [
        "--push-capabilities",
        "--push-trigger-uri exp-rs://outputs/task-1/asset-x",
        "--delay-resources-list 120",
        "--list-changed-after-list 1",
      ],
      resourcesFile,
    });
    try {
      const subscribe = toolByName(pi, "exprs_subscribe_outputs");
      // Subscribe to the execution: the trigger pushes updated(asset-x) and
      // the seed list answers; the fake then emits list_changed (after list
      // #1). The test rewrites the resource set BEFORE the shell's re-list
      // lands (delayed), so the diff WOULD report asset-x AND asset-b —
      // asset-x must be deduped (already pushed), asset-b must be delivered.
      await subscribe.execute("call-1", { uri: "exp-rs://outputs/task-1" }, undefined);
      writeFileSync(
        resourcesFile,
        JSON.stringify({
          resources: [
            entry("exp-rs://outputs/task-1/asset-a"),
            entry("exp-rs://outputs/task-1/asset-x"),
            entry("exp-rs://outputs/task-1/asset-b"),
          ],
        }),
      );
      await new Promise((resolve) => setTimeout(resolve, 400));
      const deltas = pi.messages
        .filter((m) => m.message.customType === "exp-rs.outputs.updated")
        .map((m) => m.message.details);
      const pushed = deltas.filter((d) => d.assetId === "asset-x");
      const fromDiff = deltas.filter((d) => d.assetId === "asset-b");
      assert.equal(pushed.length, 1, `asset-x exactly once: ${JSON.stringify(deltas)}`);
      assert.equal(fromDiff.length, 1, `asset-b delivered once: ${JSON.stringify(deltas)}`);
      assert.equal(deltas.length, 2, `no third copy: ${JSON.stringify(deltas)}`);
    } finally {
      cleanup(shellDir);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
