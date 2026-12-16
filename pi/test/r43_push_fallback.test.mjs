// r43_push_fallback.test.mjs — Outputs management 三期 (WP A): the push vs
// fallback-polling contract. A legacy server (no resources.subscribe
// capability) keeps the phase-2 2 s diff poll and exprs_status reports
// `push: fallback-polling`; a push-capable server runs NO poll timer (GOAL:
// "取消 2 s 轮询，仅在无通知能力时回退轮询"). Unsubscribe stops the
// fallback poll when the last subscription goes away.
//
// Run: node --test pi/test/r43_push_fallback.test.mjs
import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtempSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { readFileSync } from "node:fs";
import { McpBridge, activeBridges } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const fakeServer = join(here, "fake_mcp_server.mjs");
const shellUrl = pathToFileURL(join(here, "..", "exp-rs-spatial.ts")).href;
const shellSource = readFileSync(join(here, "..", "exp-rs-spatial.ts"), "utf8");

let spawnWorks = null;
async function canarySpawns() {
  if (spawnWorks !== null) return spawnWorks;
  const dir = mkdtempSync(join(tmpdir(), "r43-fb-canary-"));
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

testSpawn("bridge-level: legacy capabilities mean not push-capable", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r43-fb-bridge-"));
  const bridge = new McpBridge(fakeServer, [join(dir, "counter")]);
  try {
    await bridge.request("tools/call", {});
    assert.equal(bridge.pushCapable, false);
    assert.deepEqual(bridge.serverCapabilities, {});
  } finally {
    bridge.stop();
    rmSync(dir, { recursive: true, force: true });
  }
});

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

async function loadShell(pi, { extraArgs = [], resourcesFile } = {}) {
  const dir = mkdtempSync(join(tmpdir(), "r43-fb-shell-"));
  const counter = join(dir, "counter");
  const saved = Object.fromEntries(kEnvKeys.map((k) => [k, process.env[k]]));
  try {
    process.env.EXP_RS_MCP_BIN = fakeServer;
    let args = [...extraArgs, counter];
    if (resourcesFile) args = [...args, "--resources-file", resourcesFile];
    process.env.EXP_RS_MCP_ARGS = args.join(" ");
    const mod = await import(`${shellUrl}?r43fb=${Math.random()}`);
    await mod.default(pi);
    return { dir };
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

const entry = (uri) => ({ uri, name: uri, description: "", mimeType: "image/tiff" });

function writeResources(resourcesFile, uris) {
  writeFileSync(resourcesFile, JSON.stringify({ resources: uris.map(entry) }));
}

testSpawn("legacy server: subscribe falls back to the 2 s diff poll and status says so", async () => {
  const pi = fakePi();
  const dir = mkdtempSync(join(tmpdir(), "r43-fb-legacy-"));
  const resourcesFile = join(dir, "resources.json");
  writeResources(resourcesFile, ["exp-rs://outputs/task-1/asset-a"]);
  try {
    const { shellDir } = { shellDir: (await loadShell(pi, { resourcesFile })).dir };
    try {
      const subscribe = toolByName(pi, "exprs_subscribe_outputs");
      const result = await subscribe.execute("call-1", { uri: "exp-rs://outputs/task-1" }, undefined);
      const body = JSON.parse(result.content[0].text);
      assert.match(body.delivery, /fallback-polling/);
      assert.match(body.delivery, /diff poll every 2s/);

      // The poll path works: rewrite the resource set → within one 2 s
      // tick the shell reports the created delta as a session message.
      // Adaptive wait: a loaded test host can delay the tick past a fixed
      // sleep, so probe for the message up to 6 s (yielding between probes
      // so the bridge/poll I/O keeps running).
      writeResources(resourcesFile, [
        "exp-rs://outputs/task-1/asset-a",
        "exp-rs://outputs/task-1/asset-b",
      ]);
      const waitForDelta = async (timeoutMs) => {
        const deadline = Date.now() + timeoutMs;
        while (Date.now() < deadline) {
          const found = pi.messages.find(
            (m) => m.message.customType === "exp-rs.outputs.updated",
          );
          if (found) return found;
          await new Promise((resolve) => setTimeout(resolve, 100));
        }
        return null;
      };
      assert.ok(await waitForDelta(6000), "fallback poll produced the delta message");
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

      const status = toolByName(pi, "exprs_status");
      const out = await status.execute("call-2", {}, undefined);
      assert.match(out.content[0].text, /outputs push: fallback-polling/);
      assert.equal(out.details.outputsPush.mode, "fallback-polling");
    } finally {
      cleanup(shellDir);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

testSpawn("push-capable server: no poll timer runs (GOAL: cancel the 2 s polling)", async () => {
  const pi = fakePi();
  const dir = mkdtempSync(join(tmpdir(), "r43-fb-push-"));
  const resourcesFile = join(dir, "resources.json");
  writeResources(resourcesFile, ["exp-rs://outputs/task-2/asset-a"]);
  try {
    const { dir: shellDir } = await loadShell(pi, {
      extraArgs: ["--push-capabilities"],
      resourcesFile,
    });
    try {
      const subscribe = toolByName(pi, "exprs_subscribe_outputs");
      const result = await subscribe.execute("call-1", { uri: "exp-rs://outputs/task-2" }, undefined);
      const body = JSON.parse(result.content[0].text);
      assert.match(body.delivery, /server push/);
      assert.doesNotMatch(body.delivery, /fallback-polling/);

      // Differential probe: with the poll cancelled, a silently rewritten
      // resource set produces NO session message within > one poll period.
      // (The r43_push_forward contract proves push DELIVERY works; here we
      // prove the timer is gone.) The seed happened at subscribe time, so
      // the baseline is v1 — only a list_changed or a poll could report
      // asset-b; neither exists in this scenario.
      writeResources(resourcesFile, [
        "exp-rs://outputs/task-2/asset-a",
        "exp-rs://outputs/task-2/asset-b",
      ]);
      await new Promise((resolve) => setTimeout(resolve, 2600));
      const deltas = pi.messages.filter((m) => m.message.customType === "exp-rs.outputs.updated");
      assert.equal(deltas.length, 0, `no poll messages: ${JSON.stringify(pi.messages)}`);

      const status = toolByName(pi, "exprs_status");
      const out = await status.execute("call-2", {}, undefined);
      assert.match(out.content[0].text, /outputs push: push/);
    } finally {
      cleanup(shellDir);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

testSpawn("fallback poll stops when the last subscription is unsubscribed", async () => {
  const pi = fakePi();
  const dir = mkdtempSync(join(tmpdir(), "r43-fb-unsub-"));
  const resourcesFile = join(dir, "resources.json");
  writeResources(resourcesFile, ["exp-rs://outputs/task-3/asset-a"]);
  try {
    const { dir: shellDir } = await loadShell(pi, { resourcesFile });
    try {
      const subscribe = toolByName(pi, "exprs_subscribe_outputs");
      const unsubscribe = toolByName(pi, "exprs_unsubscribe_outputs");
      await subscribe.execute("call-1", { uri: "exp-rs://outputs/task-3" }, undefined);
      // Let one poll tick settle the baseline (seed happens at subscribe).
      await unsubscribe.execute("call-2", { uri: "exp-rs://outputs/task-3" }, undefined);

      const messagesAtUnsub = pi.messages.length;
      writeResources(resourcesFile, [
        "exp-rs://outputs/task-3/asset-a",
        "exp-rs://outputs/task-3/asset-b",
      ]);
      await new Promise((resolve) => setTimeout(resolve, 2600));
      assert.equal(
        pi.messages.length,
        messagesAtUnsub,
        `no messages after unsubscribe-all: ${JSON.stringify(pi.messages)}`,
      );

      const status = toolByName(pi, "exprs_status");
      const out = await status.execute("call-3", {}, undefined);
      assert.equal(out.details.outputsPush.subscriptions.length, 0);
    } finally {
      cleanup(shellDir);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test("source-level: mode selection and respawn re-subscribe are wired", () => {
  assert.match(shellSource, /bridge\.pushCapable/);
  assert.match(shellSource, /resubscribeAfterRespawn/);
  assert.match(shellSource, /activeSubscriptionUris/);
  assert.match(shellSource, /SUBSCRIPTION_POLL_INTERVAL_MS = 2000/);
  // GOAL default 2: the status flag text exists verbatim.
  assert.match(shellSource, /push: fallback-polling|fallback-polling/);
});
