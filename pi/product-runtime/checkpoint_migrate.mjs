// History-only projection of a legacy pre-upgrade product checkpoint.
// Pure data only: no filesystem, transport, credential or model calls.
//
// A legacy snapshot is never loaded as a live SDK session tree: the pinned
// runtime rejects its version outright. Migration downgrades it to read-only
// display history (user turns, assistant prose, inert tool records) and never
// emits pending tool calls, compaction bookkeeping, branch metadata or any
// structure a host could mistake for replayable work.
import { parseLegacyCheckpoint, MAX_CHECKPOINT_BYTES } from "./checkpoint.mjs";

const ENVELOPE = ["schema", "piVersion", "checkpointId", "conversationId", "projectId", "completedRunId", "toolRevision", "sdkReceiptSha256", "systemPromptSha256", "status", "header", "entries", "leafId"];
const MAX_DROPPED = 1 << 24;

export class MigrateError extends Error {
  constructor(code = "checkpoint-unsupported-version") { super(code); this.name = "MigrateError"; this.code = code; }
}

function fail(code) { throw new MigrateError(code); }
function record(value) { return value !== null && typeof value === "object" && !Array.isArray(value); }

function compareVersion(left, right) {
  const parse = (value) => {
    const parts = String(value).split(".");
    if (parts.length !== 3 || parts.some((part) => !/^\d+$/.test(part))) return null;
    return parts.map((part) => Number(part));
  };
  const a = parse(left);
  const b = parse(right);
  if (!a || !b) return null;
  for (let index = 0; index < 3; index++) {
    if (a[index] !== b[index]) return a[index] < b[index] ? -1 : 1;
  }
  return 0;
}

// Display projection only: string/text content survives; images, thinking,
// tool-call arguments and machine bookkeeping are dropped with their entry.
function projectedContent(role, content) {
  if (typeof content === "string") return content;
  if (!Array.isArray(content)) fail("checkpoint-invalid");
  const blocks = [];
  for (const block of content) {
    if (record(block) && block.type === "text" && typeof block.text === "string") blocks.push({ type: "text", text: block.text });
  }
  return role === "user" && blocks.length === 0 ? "" : blocks;
}

function projectedMessage(message) {
  if (message.role === "user") {
    return { role: "user", content: projectedContent("user", message.content), timestamp: message.timestamp };
  }
  if (message.role === "assistant") {
    return { role: "assistant", content: projectedContent("assistant", message.content), timestamp: message.timestamp };
  }
  if (message.role === "toolResult") {
    // Inert record for the transcript view. Details, nested calls, usage and
    // arguments are dropped: a restored record shows what ran, never with what.
    const content = projectedContent("toolResult", message.content);
    return { role: "toolResult", toolCallId: message.toolCallId, toolName: message.toolName, content, isError: message.isError === true, timestamp: message.timestamp };
  }
  return null;
}

/**
 * Project a legacy checkpoint into history-only display data.
 *
 * `options.pinnedVersion` / `options.legacyPiVersion` carry the host's
 * admission policy; `options` also forwards the checkpoint binding fields
 * (conversationId, projectId, toolRevision, sdkReceiptSha256,
 * systemPromptSha256, allowedToolNames). Returns
 * `{ restoreMode, migratedFrom, checkpoint, droppedEntries }` where
 * `checkpoint` is null when nothing is displayable, or a same-schema
 * snapshot whose active branch holds only projected display entries.
 */
export function migrateCheckpoint(input, options) {
  if (!record(options) || typeof options.pinnedVersion !== "string" || !options.pinnedVersion
      || typeof options.legacyPiVersion !== "string" || !options.legacyPiVersion
      || options.legacyPiVersion === options.pinnedVersion) fail("checkpoint-unsupported-version");
  if (typeof input === "string") {
    if (Buffer.byteLength(input, "utf8") > MAX_CHECKPOINT_BYTES) fail("checkpoint-too-large");
    try { input = JSON.parse(input); } catch { fail("checkpoint-invalid"); }
  }
  // Classify before any deep validation so a foreign version gets its typed
  // rejection instead of a generic structural one.
  if (!record(input) || input.schema !== "sicnu.pi-checkpoint/1" || typeof input.piVersion !== "string") fail("checkpoint-invalid");
  if (input.piVersion === options.pinnedVersion) {
    return { restoreMode: "full", migratedFrom: null, checkpoint: null, droppedEntries: 0 };
  }
  const order = compareVersion(input.piVersion, options.pinnedVersion);
  if (order === null) fail("checkpoint-unsupported-version");
  if (order > 0) fail("checkpoint-newer-than-runtime");
  if (input.piVersion !== options.legacyPiVersion) fail("checkpoint-unsupported-version");

  const bindings = {
    conversationId: options.conversationId,
    projectId: options.projectId,
    toolRevision: options.toolRevision,
    sdkReceiptSha256: options.sdkReceiptSha256,
    systemPromptSha256: options.systemPromptSha256,
    allowedToolNames: options.allowedToolNames,
  };
  const legacy = parseLegacyCheckpoint(input, bindings, options.legacyPiVersion);

  const byId = new Map(legacy.entries.map((entry) => [entry.id, entry]));
  const active = [];
  for (let id = legacy.leafId; id !== null; id = byId.get(id)?.parentId ?? null) active.push(byId.get(id));
  active.reverse();
  if (active.length !== legacy.entries.length && active.some((entry) => entry === undefined)) fail("checkpoint-invalid");

  let droppedEntries = 0;
  const entries = [];
  let previousId = null;
  let leafId = null;
  for (const entry of active) {
    if (entry.type !== "message") { droppedEntries++; continue; }
    const message = projectedMessage(entry.message);
    if (!message) { droppedEntries++; continue; }
    // Turns without displayable text carry nothing for the history view:
    // assistant turns that were pure tool calls, image-only user turns.
    if ((typeof message.content === "string" ? message.content.length : message.content.length) === 0) {
      droppedEntries++;
      continue;
    }
    const projected = { type: "message", id: entry.id, parentId: previousId, timestamp: entry.timestamp, message };
    entries.push(projected);
    previousId = entry.id;
    leafId = entry.id;
  }
  if (droppedEntries > MAX_DROPPED) fail("checkpoint-too-large");
  if (entries.length === 0) {
    return { restoreMode: "history-only", migratedFrom: options.legacyPiVersion, checkpoint: null, droppedEntries };
  }
  const checkpoint = {};
  for (const key of ENVELOPE) checkpoint[key] = legacy[key];
  checkpoint.entries = entries;
  checkpoint.leafId = leafId;
  return { restoreMode: "history-only", migratedFrom: options.legacyPiVersion, checkpoint, droppedEntries };
}
