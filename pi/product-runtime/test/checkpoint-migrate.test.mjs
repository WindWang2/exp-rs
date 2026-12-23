// History-only migration of legacy pre-upgrade product checkpoints.
// Admission table, inert display projection, typed rejections, bounded cost.
// Pure data: this suite never imports the SDK and runs without a prepared stage.
import assert from "node:assert/strict";
import { test } from "node:test";
import { readFileSync } from "node:fs";
import { CheckpointError, CHECKPOINT_SCHEMA, CHECKPOINT_PI_VERSION } from "../checkpoint.mjs";
import { migrateCheckpoint, MigrateError } from "../checkpoint_migrate.mjs";
import { PI_VERSION } from "../controlled-session.mjs";

// The host's admission policy, mirroring conversation_checkpoint_store:
// pinned → full restore; legacy → history-only; higher → typed refusal.
const pinned = CHECKPOINT_PI_VERSION;
const legacyVersion = "1.5.2";
const time = "2026-11-15T00:00:00.000Z";
const toolName = "exprs_python_run_script";
const tool = {
  name: toolName, canonicalId: "python:run_script", description: "Execute only through the current approved host.",
  parameters: { type: "object", properties: { input: { type: "string" } }, required: ["input"], additionalProperties: false },
};
const bindings = () => ({
  conversationId: "conversation-1", projectId: "project-1", toolRevision: "catalog-1",
  sdkReceiptSha256: "a".repeat(64), systemPromptSha256: "b".repeat(64), allowedToolNames: [toolName],
});
const options = () => ({ pinnedVersion: pinned, legacyPiVersion: legacyVersion, ...bindings() });
const usage = () => ({ input: 30, output: 20, cacheRead: 0, cacheWrite: 0, totalTokens: 50, cost: { input: 0, output: 0, cacheRead: 0, cacheWrite: 0, total: 0 } });
const assistant = (content, stopReason = "stop") => ({ role: "assistant", content, api: "openai-completions", provider: "exp-rs-product", model: "step-5-preview", usage: usage(), stopReason, timestamp: 1 });
const entry = (id, parentId, message) => ({ type: "message", id, parentId, timestamp: time, message });
function legacyBaseline() {
  return {
    schema: CHECKPOINT_SCHEMA, piVersion: legacyVersion,
    checkpointId: "checkpoint-1", conversationId: bindings().conversationId, projectId: bindings().projectId,
    completedRunId: "run-1", toolRevision: bindings().toolRevision, sdkReceiptSha256: bindings().sdkReceiptSha256,
    systemPromptSha256: bindings().systemPromptSha256, status: "completed",
    // 1.5.2 capture already replaced the owned path with the token (protocol.mjs).
    header: { type: "session", version: 3, id: "sdk-session-1", timestamp: time, cwd: "sicnu-product-owned" },
    entries: [
      { type: "model_change", id: "model", parentId: null, timestamp: time, provider: "exp-rs-product", modelId: "step-5-preview" },
      { type: "thinking_level_change", id: "thinking", parentId: "model", timestamp: time, thinkingLevel: "off" },
      entry("system", "thinking", { role: "system", content: "Only host tools.", toolsAdded: [{ name: toolName, description: tool.description, parameters: tool.parameters }], timestamp: 1 }),
      entry("user", "system", { role: "user", content: "Run the approved host fixture.", timestamp: 1 }),
      entry("call", "user", assistant([{ type: "toolCall", id: "call-1", name: toolName, arguments: { input: "变化.tif" } }], "toolUse")),
      entry("result", "call", { role: "toolResult", toolCallId: "call-1", toolName, content: [{ type: "text", text: "committed" }], details: { status: "success", assetId: "asset-1" }, isError: false, timestamp: 1 }),
      entry("final", "result", assistant([{ type: "text", text: "The approved result was committed." }])),
    ], leafId: "final",
  };
}
function migrateCode(operation, code) {
  assert.throws(operation, (error) => error instanceof MigrateError && error.code === code && error.message === code);
}
function checkpointCode(operation, code) {
  assert.throws(operation, (error) => error instanceof CheckpointError && error.code === code && error.message === code);
}

test("a genuine legacy record with its own runtime bindings still migrates", () => {
  // Captured by the 1.5.2 runtime: its own receipt/prompt hashes and catalog
  // revision, none of which can equal the current runtime's binding. The
  // current allowlist no longer names the old tool. History-only admission
  // binds project/conversation only (review R2-1).
  const legacy = legacyBaseline();
  legacy.sdkReceiptSha256 = "c".repeat(64);
  legacy.systemPromptSha256 = "d".repeat(64);
  legacy.toolRevision = "catalog-1.5.2";
  const current = { ...options(), allowedToolNames: [] };
  const { restoreMode, migratedFrom, checkpoint, droppedEntries } = migrateCheckpoint(legacy, current);
  assert.equal(restoreMode, "history-only");
  assert.equal(migratedFrom, legacyVersion);
  assert.equal(droppedEntries, 4);
  assert.deepEqual(checkpoint.entries.map((value) => value.message.role), ["user", "toolResult", "assistant"]);
  assert.equal(checkpoint.entries[1].message.toolName, toolName);
});

test("legacy checkpoint projects to a linear inert history with a dropped-entry count", () => {
  const { restoreMode, migratedFrom, checkpoint, droppedEntries } = migrateCheckpoint(legacyBaseline(), options());
  assert.equal(restoreMode, "history-only");
  assert.equal(migratedFrom, legacyVersion);
  assert.equal(droppedEntries, 4); // model_change, thinking_level_change, system, pure toolCall turn
  const projected = checkpoint.entries.map((value) => value.message.role);
  assert.deepEqual(projected, ["user", "toolResult", "assistant"]);
  // A single parent chain: display history has no branches to traverse.
  assert.equal(checkpoint.leafId, "final");
  for (const [index, value] of checkpoint.entries.entries()) {
    assert.equal(value.parentId, index === 0 ? null : checkpoint.entries[index - 1].id);
    assert.equal(value.type, "message");
  }
  const serialized = JSON.stringify(checkpoint);
  // Nothing executable or machine-owned survives: no tool-call arguments,
  // no host details, no usage, no pending state, no model bookkeeping.
  assert.equal(serialized.includes("变化.tif"), false);
  assert.equal(serialized.includes("assetId"), false);
  assert.equal(serialized.includes("details"), false);
  assert.equal(serialized.includes("usage"), false);
  assert.equal(serialized.includes("toolUse"), false);
  const result = checkpoint.entries[1].message;
  assert.deepEqual(result, { role: "toolResult", toolCallId: "call-1", toolName,
    content: [{ type: "text", text: "committed" }], isError: false, timestamp: 1 });
  assert.equal(checkpoint.piVersion, legacyVersion);
  assert.equal(checkpoint.header.cwd, "sicnu-product-owned");
  assert.equal(checkpoint.status, "completed");
});

test("compaction bookkeeping drops while its retained conversation survives", () => {
  const legacy = legacyBaseline();
  legacy.entries.push({ type: "compaction", id: "compaction", parentId: "final", timestamp: time,
    summary: "Earlier work summarized.", firstKeptEntryId: "user", tokensBefore: 900 });
  legacy.leafId = "compaction";
  const { checkpoint, droppedEntries } = migrateCheckpoint(legacy, options());
  assert.deepEqual(checkpoint.entries.map((value) => value.id), ["user", "result", "final"]);
  assert.equal(checkpoint.leafId, "final");
  assert.equal(droppedEntries, 5);
});

test("pinned version is a full restore and is never migrated", () => {
  const legacy = legacyBaseline();
  legacy.piVersion = pinned;
  const result = migrateCheckpoint(legacy, options());
  assert.deepEqual(result, { restoreMode: "full", migratedFrom: null, checkpoint: null, droppedEntries: 0 });
});

test("newer versions refuse as checkpoint-newer-than-runtime", () => {
  const [major, minor, patch] = pinned.split(".").map(Number);
  for (const version of [`${major}.${minor}.${patch + 1}`, `${major}.${Number(minor) + 1}.0`, "2.0.0"]) {
    const legacy = legacyBaseline();
    legacy.piVersion = version;
    migrateCode(() => migrateCheckpoint(legacy, options()), "checkpoint-newer-than-runtime");
  }
});

test("other versions refuse as checkpoint-unsupported-version", () => {
  for (const version of ["1.8.1", "1.9.0", "1.7.1", "1.5.1", "1.4.0", "0.9.9", "not-a-version", ""]) {
    const legacy = legacyBaseline();
    legacy.piVersion = version;
    migrateCode(() => migrateCheckpoint(legacy, options()), "checkpoint-unsupported-version");
  }
  migrateCode(() => migrateCheckpoint({ ...legacyBaseline(), schema: "sicnu.pi-checkpoint/2" }, options()), "checkpoint-invalid");
});

test("tampered legacy snapshots refuse migration instead of projecting", () => {
  const brokenTree = legacyBaseline();
  brokenTree.entries[4].parentId = "nonexistent";
  checkpointCode(() => migrateCheckpoint(brokenTree, options()), "CHECKPOINT_INVALID_TREE");
  const orphanResult = legacyBaseline();
  orphanResult.entries.splice(4, 1); // drop the assistant toolCall turn itself
  orphanResult.entries[4].parentId = "user"; // result survives with a valid tree…
  // …but its tool call is no longer pending anywhere: incomplete pair.
  checkpointCode(() => migrateCheckpoint(orphanResult, options()), "CHECKPOINT_TOOL_PAIRS");
  const wrongBinding = legacyBaseline();
  checkpointCode(() => migrateCheckpoint(wrongBinding, { ...options(), projectId: "project-2" }), "CHECKPOINT_BINDING_MISMATCH");
  // Malformed input text refuses at classification with the migration code
  // before any deep validation runs (admission default: checkpoint-invalid).
  migrateCode(() => migrateCheckpoint("{not json", options()), "checkpoint-invalid");
  const foreignEnvelope = legacyBaseline();
  delete foreignEnvelope.completedRunId;
  checkpointCode(() => migrateCheckpoint(foreignEnvelope, options()), "CHECKPOINT_INVALID");
});

test("oversize input refuses before validation without truncation", () => {
  migrateCode(() => migrateCheckpoint(" ".repeat(1024 * 1024 + 1), options()), "checkpoint-too-large");
});

test("migration cost stays bounded for the largest admitted snapshot", () => {
  const legacy = legacyBaseline();
  const start = process.hrtime.bigint();
  migrateCheckpoint(legacy, options());
  const milliseconds = Number(process.hrtime.bigint() - start) / 1e6;
  assert.ok(milliseconds < 5000, `Migration took ${milliseconds}ms, budget is 5000ms`);
});

test("pinned Pi version has one source of truth", () => {
  assert.equal(CHECKPOINT_PI_VERSION, PI_VERSION);
  const version = readFileSync(new URL("../version.mjs", import.meta.url), "utf8");
  const checkpoint = readFileSync(new URL("../checkpoint.mjs", import.meta.url), "utf8");
  const controlled = readFileSync(new URL("../controlled-session.mjs", import.meta.url), "utf8");
  assert.match(version, /export const PI_VERSION = "\d+\.\d+\.\d+"/);
  assert.doesNotMatch(checkpoint, /CHECKPOINT_PI_VERSION = "\d/);
  assert.doesNotMatch(controlled, /export const PI_VERSION = "\d/);
});
// Note: a valid legacy snapshot always ends with a completed assistant turn
// carrying display text (the legacy validator enforces completion), so the
// module's null-checkpoint fallback for empty projections is defensive only
// and cannot be constructed from admitted input.
