// resources_subscribe_bridge.test.mjs — Outputs management phase-2 (WP E):
// the resources/subscribe bridging contract. Two seams, mirroring the
// repo's established pi-test styles:
//   • import-the-TS: diffOutputResourceLists / splitOutputResourceUri are
//     exported pure functions of exp-rs-spatial.ts and contracted directly
//     (same style as mcp_bridge.test.mjs importing ../mcp_bridge.ts);
//   • source-level: the shell registers exprs_subscribe_outputs /
//     exprs_unsubscribe_outputs riding resources/subscribe|unsubscribe,
//     claims their Pi names before the bridged slice, registers them
//     unconditionally, gates the diff poll on a completed handshake, and
//     stops the watcher at session_shutdown.
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";

import {
  diffOutputResourceLists,
  splitOutputResourceUri,
} from "../exp-rs-spatial.ts";

const here = dirname(fileURLToPath(import.meta.url));
const piDir = join(here, "..");
const shellSource = readFileSync(join(piDir, "exp-rs-spatial.ts"), "utf8");

function entry(uri, name = uri) {
  return { uri, name };
}

// ── splitOutputResourceUri ───────────────────────────────────────────────

test("splitOutputResourceUri parses canonical asset uris and rejects the rest", () => {
  assert.deepEqual(splitOutputResourceUri("exp-rs://outputs/task-7/asset-9"), {
    executionId: "task-7",
    assetId: "asset-9",
  });
  assert.equal(splitOutputResourceUri("exp-rs://outputs/task-7"), null);
  assert.equal(splitOutputResourceUri("exp-rs://outputs/recent"), null);
  assert.equal(splitOutputResourceUri("file:///tmp/x"), null);
  assert.equal(splitOutputResourceUri("exp-rs://outputs/task-7/asset-9/extra"), null);
  assert.equal(splitOutputResourceUri(undefined), null);
});

// ── diffOutputResourceLists ──────────────────────────────────────────────

test("diff reports created uris with the GOAL-default payload", () => {
  const deltas = diffOutputResourceLists(
    [],
    [entry("exp-rs://outputs/task-7/asset-1")],
  );
  assert.deepEqual(deltas, [
    {
      uri: "exp-rs://outputs/task-7/asset-1",
      kind: "created",
      executionId: "task-7",
      assetId: "asset-1",
    },
  ]);
});

test("diff reports discarded uris in before-order", () => {
  const deltas = diffOutputResourceLists(
    [
      entry("exp-rs://outputs/task-7/asset-1"),
      entry("exp-rs://outputs/task-7/asset-2"),
    ],
    [entry("exp-rs://outputs/task-7/asset-1")],
  );
  assert.equal(deltas.length, 1);
  assert.equal(deltas[0].kind, "discarded");
  assert.equal(deltas[0].assetId, "asset-2");
});

test("diff reports updated only when a descriptor field changed", () => {
  const same = diffOutputResourceLists(
    [{ uri: "exp-rs://outputs/task-7/asset-1", name: "a", description: "d", mimeType: "image/tiff" }],
    [{ uri: "exp-rs://outputs/task-7/asset-1", name: "a", description: "d", mimeType: "image/tiff" }],
  );
  assert.deepEqual(same, []);
  const changed = diffOutputResourceLists(
    [{ uri: "exp-rs://outputs/task-7/asset-1", name: "a" }],
    [{ uri: "exp-rs://outputs/task-7/asset-1", name: "a (updated)" }],
  );
  assert.equal(changed.length, 1);
  assert.equal(changed[0].kind, "updated");
});

test("diff is deterministic and ignores foreign/recent uris", () => {
  const deltas = diffOutputResourceLists(
    [entry("exp-rs://outputs/recent"), entry("file:///tmp/x")],
    [entry("exp-rs://outputs/recent"), entry("file:///tmp/x"), entry("exp-rs://outputs/task-1/asset-1")],
  );
  assert.equal(deltas.length, 1);
  assert.equal(deltas[0].kind, "created");
  assert.equal(deltas[0].executionId, "task-1");
});

test("diff handles empty/nullish snapshots like a fresh watcher seed", () => {
  assert.deepEqual(diffOutputResourceLists([], []), []);
  assert.deepEqual(diffOutputResourceLists(undefined, []), []);
});

// ── source-level shell contract ──────────────────────────────────────────

test("the shell registers the subscription tools riding resources/subscribe|unsubscribe", () => {
  assert.match(shellSource, /name:\s*"exprs_subscribe_outputs"/);
  assert.match(shellSource, /name:\s*"exprs_unsubscribe_outputs"/);
  assert.match(shellSource, /requestOrAbort\(bridge,\s*"resources\/subscribe"/);
  assert.match(shellSource, /requestOrAbort\(bridge,\s*"resources\/unsubscribe"/);
});

test("subscription tool names are claimed before the bridged slice", () => {
  const claimedBlock = shellSource.match(/claimedPiNames\s*=\s*new Set<string>\(\[([\s\S]*?)\]\)/);
  assert.ok(claimedBlock, "claimedPiNames block not found");
  assert.match(claimedBlock[1], /"exprs_subscribe_outputs"/);
  assert.match(claimedBlock[1], /"exprs_unsubscribe_outputs"/);
  // Claimed BEFORE the bridged loop touches the set.
  const claimAt = shellSource.indexOf('"exprs_subscribe_outputs"');
  const loopAt = shellSource.indexOf("for (const tool of tools ?? [])");
  assert.ok(claimAt >= 0 && loopAt > claimAt, "claim must precede the bridged registration loop");
});

test("subscription tools register unconditionally with the other shell-owned tools", () => {
  const callAt = shellSource.indexOf("registerSubscriptionTools();");
  const statusAt = shellSource.indexOf("registerStatusTool();");
  const resourcesAt = shellSource.indexOf("registerResourcesTools();");
  const gateAt = shellSource.indexOf("no binary found");
  assert.ok(statusAt > 0 && resourcesAt > statusAt && callAt > resourcesAt, "registration order: status → resources → subscription");
  assert.ok(gateAt > callAt, "subscription tools register before the no-binary gate (unconditional)");
});

test("the diff poll is gated on a completed handshake and self-stops on failure", () => {
  assert.match(shellSource, /bridge\.protocolVersion === null\)\s*return/);
  // 三期 (WP A): the poll is the FALLBACK path now — a fetch failure stops
  // the watcher only while the server lacks push (push mode has no timer
  // to stop; its next event retries the fetch).
  assert.match(
    shellSource,
    /catch\s*\{\s*\n\s*if\s*\(!bridge\.pushCapable\)\s*stopSubscriptionWatcher\(\);/,
  );
  // Poller never runs without at least one subscription (spawn-loop guard).
  assert.match(shellSource, /SUBSCRIPTION_POLL_INTERVAL_MS = 2000/);
});

test("session_shutdown stops the subscription watcher", () => {
  const hook = shellSource.match(/pi\.on\("session_shutdown",\s*\(\)\s*=>\s*\{([\s\S]*?)\}\);/);
  assert.ok(hook, "session_shutdown hook not found");
  assert.match(hook[1], /stopSubscriptionWatcher\(\)/);
  assert.match(hook[1], /stopAllBridges\(\)/);
});

test("subscription events deliver as Pi session messages with the delta payload", () => {
  assert.match(shellSource, /customType:\s*"exp-rs\.outputs\.updated"/);
  assert.match(shellSource, /deliverAs:\s*"followUp"/);
  assert.match(shellSource, /diffOutputResourceLists\(subscriptionSnapshot/);
});
