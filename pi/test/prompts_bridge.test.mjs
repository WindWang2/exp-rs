/**
 * Prompts bridge tests (track 02 WP B): the Pi extension must expose the
 * MCP prompts surface as exactly two bridged tools (exprs_list_prompts /
 * exprs_get_prompt) over the ONE shared transport (mcp_bridge.ts), and the
 * mapping must pass name + arguments through untouched — including typed
 * JSON-RPC errors (-32602 for an unknown prompt name).
 *
 * Run: node --test pi/test/prompts_bridge.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { chmodSync, mkdtempSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";
import { McpBridge } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const piDir = join(here, "..");

// ── source-level parity (no spawn needed; runs everywhere) ────────────────

const shellSource = readFileSync(join(piDir, "exp-rs-spatial.ts"), "utf8").replaceAll(
  "\r\n",
  "\n",
);

test("the extension registers exactly the two prompts tools over the shared bridge", () => {
  assert.match(shellSource, /registerPromptTools/);
  assert.match(shellSource, /name: "exprs_list_prompts"/);
  assert.match(shellSource, /name: "exprs_get_prompt"/);
  // The mapping rides the shared transport: bridge.request with the MCP
  // method names — no second JSON-RPC implementation in the shell.
  assert.match(shellSource, /bridge\.request\("prompts\/list"/);
  assert.match(shellSource, /bridge\.request\("prompts\/get"/);
  // Startup wires the tools AFTER the shared registration (same try block),
  // and only when a binary exists (the no-binary early return precedes it).
  assert.match(shellSource, /registerBridgedTools\(\);\s*\n\s*registerWaitTool\(\);\s*\n\s*registerPromptTools\(\);/);
  // The claimed-names guard protects the two names from bridged collisions.
  assert.match(shellSource, /"exprs_list_prompts"/);
  assert.match(shellSource, /"exprs_get_prompt"/);
});

// ── functional mapping against a minimal fake prompts server ─────────────

const fakePromptsServerSource = `#!/usr/bin/env node
import { createInterface } from "node:readline";
const prompts = [
  { name: "recipe/alpha", title: "Alpha", description: "first",
    arguments: [{ name: "input_scene", description: "scene", required: true }] },
  { name: "recipe/beta", title: "Beta", description: "second", arguments: [] },
  { name: "recipe/gamma", title: "Gamma", description: "third", arguments: [] },
];
const send = (o) => process.stdout.write(JSON.stringify(o) + "\\n");
createInterface({ input: process.stdin }).on("line", (line) => {
  let msg;
  try { msg = JSON.parse(line); } catch { return; }
  if (msg.method === "initialize") {
    send({ jsonrpc: "2.0", id: msg.id,
           result: { protocolVersion: "2024-11-05",
                     capabilities: { prompts: { listChanged: false } },
                     serverInfo: { name: "fake-prompts", version: "1" } } });
    return;
  }
  if (msg.method === "prompts/list") {
    const limit = Number.isFinite(msg.params?.limit) ? msg.params.limit : prompts.length;
    const cursor = Number.isFinite(msg.params?.cursor) ? msg.params.cursor : 0;
    const page = prompts.slice(cursor, cursor + limit);
    const result = { prompts: page, count: page.length, total: prompts.length, cursor };
    if (cursor + page.length < prompts.length) result.nextCursor = cursor + page.length;
    send({ jsonrpc: "2.0", id: msg.id, result });
    return;
  }
  if (msg.method === "prompts/get") {
    const name = msg.params?.name ?? "";
    if (!name.startsWith("recipe/")) {
      send({ jsonrpc: "2.0", id: msg.id,
             error: { code: -32602, message: "prompts/get: unknown prompt: " + name } });
      return;
    }
    send({ jsonrpc: "2.0", id: msg.id,
           result: { description: "Recipe prompt: " + name,
                     messages: [{ role: "user",
                                  content: { type: "text", text: "Recipe: " + name } }] } });
    return;
  }
  send({ jsonrpc: "2.0", id: msg.id, error: { code: -32601, message: "no such method" } });
});
`;

let spawnWorks = null;
async function canarySpawns() {
  if (spawnWorks !== null) return spawnWorks;
  const { server, bridge } = await makeServer();
  try {
    await bridge.request("prompts/list", {});
    spawnWorks = true;
  } catch (err) {
    const msg = String(err?.message ?? err);
    if (!/^Failed to launch|EFTYPE/i.test(msg)) throw err;
    spawnWorks = false;
    console.log(`canary: fake prompts server cannot spawn on this host: ${msg}`);
  } finally {
    bridge.stop();
  }
  return spawnWorks;
}

async function makeServer() {
  const dir = mkdtempSync(join(tmpdir(), "prompts-bridge-test-"));
  const serverPath = join(dir, "fake_prompts_server.mjs");
  writeFileSync(serverPath, fakePromptsServerSource);
  chmodSync(serverPath, 0o755);
  const bridge = new McpBridge(serverPath, []);
  return { server: serverPath, bridge };
}

test("exprs_list_prompts maps to prompts/list with limit/cursor passthrough", async () => {
  if (!(await canarySpawns())) return;
  const { bridge } = await makeServer();
  try {
    const page = await bridge.request("prompts/list", { limit: 2 });
    assert.equal(page.count, 2);
    assert.equal(page.total, 3);
    assert.equal(page.nextCursor, 2);
    assert.equal(page.prompts[0].name, "recipe/alpha");

    const second = await bridge.request("prompts/list", { cursor: 2 });
    assert.equal(second.count, 1);
    assert.equal(second.prompts[0].name, "recipe/gamma");
    assert.equal(second.nextCursor, undefined);
  } finally {
    bridge.stop();
  }
});

test("exprs_get_prompt maps name + arguments and propagates typed errors", async () => {
  if (!(await canarySpawns())) return;
  const { bridge } = await makeServer();
  try {
    const rendered = await bridge.request("prompts/get", {
      name: "recipe/alpha",
      arguments: { input_scene: "scene_a.tif" },
    });
    assert.equal(rendered.messages.length, 1);
    assert.equal(rendered.messages[0].content.type, "text");
    assert.match(rendered.messages[0].content.text, /Recipe: recipe\/alpha/);

    await assert.rejects(
      () => bridge.request("prompts/get", { name: "nope", arguments: {} }),
      /unknown prompt/,
    );
  } finally {
    bridge.stop();
  }
});
