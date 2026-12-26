/**
 * R45 — GOAL 01 WP D (wiring follow-up): the bridge's OPTIONAL Streamable
 * HTTP transport. EXP_RS_MCP_HTTP (form `http://127.0.0.1:<port>`) switches
 * McpBridge from spawning `--mcp` children to POSTing the single /mcp
 * endpoint; unset means stdio, byte-for-byte unchanged.
 *
 * Four floors, mirroring the GOAL's WP-D deliverable:
 *   1. endpoint parsing: loopback-only, explicit-port, typed rejection of
 *      everything else (the bridge must NEVER silently fall back to stdio
 *      on a misconfigured value);
 *   2. stdio path unchanged: with the env unset the bridge still spawns the
 *      fake stdio server and completes a request (the transport branch must
 *      not perturb the default path — no_drift's "one implementation");
 *   3. HTTP roundtrip: initialize (session id minted), tools/list with the
 *      session header, notification POST, DELETE on stop — against an
 *      in-process stub implementing the same endpoint contract as
 *      McpHttpBridge (docs/agent/mcp-resources.md);
 *   4. real entry e2e: `sicnu_geo_rs --mcp-http 0` + the bridge over the
 *      REAL C++ server. Skips honestly when the binary is missing (the
 *      C++-side entry contract is pinned by tests/test_mcp_http_entry.cpp).
 *
 * Loopback only, per the track envelope — nothing here connects anywhere
 * but 127.0.0.1.
 *
 * Run: node --test pi/test/r45_c_http_transport.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { existsSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { BRIDGE_ERRORS, HTTP_TRANSPORT_ENV, McpBridge, parseHttpEndpoint } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
const fakeServer = join(here, "fake_mcp_server.mjs");
const appCandidates = [
  process.env.EXP_RS_MCP_BIN ?? "",
  join(repoRoot, ".build", "linux-dev", "sicnu_geo_rs"),
  join(repoRoot, "build-dev", "sicnu_geo_rs"),
  join(repoRoot, "build", "sicnu_geo_rs"),
];
const realApp = appCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";

function spawnCount(counterPath) {
  try {
    return readFileSync(counterPath, "utf8").split("\n").filter((l) => l.trim() === "1").length;
  } catch {
    return 0; // no generation has appended its spawn mark yet
  }
}

function withHttpEnv(value, fn) {
  if (value === undefined) delete process.env[HTTP_TRANSPORT_ENV];
  else process.env[HTTP_TRANSPORT_ENV] = value;
  return Promise.resolve()
    .then(fn)
    .finally(() => {
      delete process.env[HTTP_TRANSPORT_ENV];
    });
}

test("endpoint parsing accepts only loopback http URLs with an explicit port", () => {
  // unset / empty → stdio, no error
  assert.deepEqual(parseHttpEndpoint(undefined), { endpoint: null, error: null });
  assert.deepEqual(parseHttpEndpoint(""), { endpoint: null, error: null });
  // loopback forms
  for (const raw of ["http://127.0.0.1:8765", "http://localhost:8765", "http://[::1]:8765"]) {
    const parsed = parseHttpEndpoint(raw);
    assert.equal(parsed.error, null, raw);
    assert.ok(parsed.endpoint instanceof URL, raw);
  }
  // The env var names the ORIGIN: an empty/root path lands on the server's
  // single /mcp endpoint. (The real C++ server answers any other path with
  // 404 "unknown endpoint" — the real-entry test below caught the raw origin
  // posting to `/`.) An explicit non-root path is kept as given.
  assert.equal(parseHttpEndpoint("http://127.0.0.1:8765").endpoint.pathname, "/mcp");
  assert.equal(parseHttpEndpoint("http://localhost:8765/").endpoint.pathname, "/mcp");
  assert.equal(parseHttpEndpoint("http://127.0.0.1:8765/mcp").endpoint.pathname, "/mcp");
  assert.equal(parseHttpEndpoint("http://127.0.0.1:8765/other").endpoint.pathname, "/other");
  // everything else is a typed configuration error
  for (const raw of [
    "http://10.0.0.5:9", // non-loopback IP
    "http://example.invalid:9", // hostname
    "https://127.0.0.1:8765", // wrong scheme
    "http://127.0.0.1", // no port
    "ftp://127.0.0.1:9",
    "not a url",
  ]) {
    const parsed = parseHttpEndpoint(raw);
    assert.equal(parsed.endpoint, null, raw);
    assert.match(String(parsed.error), /EXP_RS_MCP_HTTP/, raw);
  }
});

test("a misconfigured endpoint is typed-rejected and never spawns a child", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r45-nonloopback-"));
  const counter = join(dir, "spawns");
  try {
    await withHttpEnv("http://10.0.0.5:9", async () => {
      const bridge = new McpBridge(fakeServer, ["--mcp", counter]);
      await assert.rejects(
        bridge.start(),
        (err) => err?.bridgeError === BRIDGE_ERRORS.HTTP_ENDPOINT_INVALID,
      );
      assert.equal(bridge.alive, false);
      bridge.stop();
    });
    assert.equal(spawnCount(counter), 0, "no child may spawn for a misconfigured endpoint");
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test("with the env unset the stdio path is unchanged (spawn + roundtrip)", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r45-stdio-"));
  const counter = join(dir, "spawns");
  try {
    await withHttpEnv(undefined, async () => {
      const bridge = new McpBridge(fakeServer, ["--mcp", counter]);
      const result = await bridge.request("tools/call", { name: "ping", arguments: {} });
      assert.ok(result !== undefined);
      assert.equal(bridge.generations, 1);
      assert.equal(spawnCount(counter), 1, "exactly one stdio child");
      bridge.stop();
    });
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test("EXP_RS_MCP_HTTP drives a Streamable HTTP endpoint end to end (stub)", async () => {
  const seen = {
    initializeWithoutSession: false,
    sessionHeader: "",
    deleteWithSession: "",
    notificationPost: false,
    requestPath: new Set(),
  };
  const server = createServer((req, res) => {
    // The real server (McpHttpBridge) serves exactly ONE endpoint and
    // answers any other path with 404 "unknown endpoint"
    // (mcp_http_bridge.cpp: `pendingPath != endpointPath`). Mirror that
    // contract: a permissive stub here accepted a client posting to `/` and
    // hid the bug until the real-entry test ran against the C++ server.
    const requestUrl = new URL(req.url, "http://127.0.0.1");
    if (requestUrl.pathname !== "/mcp") {
      res.writeHead(404, { "Content-Type": "application/json" });
      res.end(
        JSON.stringify({
          jsonrpc: "2.0",
          id: null,
          error: { code: -32601, message: "unknown endpoint" },
        }),
      );
      return;
    }
    seen.requestPath.add(`${req.method} ${requestUrl.pathname}`);
    const sessionHeader = req.headers["mcp-session-id"];
    let body = "";
    req.on("data", (chunk) => {
      body += chunk;
    });
    req.on("end", () => {
      if (req.method === "DELETE") {
        seen.deleteWithSession = String(sessionHeader ?? "");
        res.writeHead(200, { "Content-Type": "application/json" });
        res.end('{"ok":true}');
        return;
      }
      if (req.method !== "POST") {
        res.writeHead(405, { Allow: "POST, GET, DELETE" });
        res.end();
        return;
      }
      const message = JSON.parse(body);
      if (message.method === "initialize") {
        seen.initializeWithoutSession = sessionHeader === undefined;
        res.writeHead(200, {
          "Content-Type": "application/json",
          "Mcp-Session-Id": "stub-session-0123456789abcdef0123456789abcdef",
        });
        res.end(
          JSON.stringify({
            jsonrpc: "2.0",
            id: message.id,
            result: {
              protocolVersion: "2024-11-05",
              capabilities: {},
              serverInfo: { name: "r45-stub", version: "0.0.1" },
            },
          }),
        );
        return;
      }
      if (String(message.id ?? "") === "" || message.id === undefined) {
        // notification → 202, no body (McpHttpBridge contract)
        seen.notificationPost = seen.notificationPost || message.method === "notifications/initialized";
        res.writeHead(202);
        res.end();
        return;
      }
      // everything else: require the session header, answer JSON-RPC
      seen.sessionHeader = String(sessionHeader ?? "");
      res.writeHead(200, { "Content-Type": "application/json" });
      res.end(
        JSON.stringify({
          jsonrpc: "2.0",
          id: message.id,
          result: { tools: [{ name: "stub:tool" }] },
        }),
      );
    });
  });
  await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
  const port = server.address().port;
  try {
    await withHttpEnv(`http://127.0.0.1:${port}`, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      const tools = await bridge.request("tools/list", {});
      assert.ok(Array.isArray(tools.tools), "tools/list roundtrip over HTTP");
      assert.equal(bridge.serverInfo?.name, "r45-stub");
      assert.equal(bridge.protocolVersion, "2024-11-05");
      assert.equal(bridge.generations, 1);
      assert.equal(bridge.alive, true);
      assert.ok(seen.initializeWithoutSession, "initialize POST carries no session header");
      assert.match(seen.sessionHeader, /^stub-session-/, "later requests carry the minted session");
      assert.ok(seen.notificationPost, "notifications/initialized rode a POST");
      bridge.stop();
      assert.equal(bridge.alive, false);
      // DELETE is fire-and-forget; give the event loop a beat, then assert.
      await new Promise((resolve) => setTimeout(resolve, 100));
      assert.equal(seen.deleteWithSession, "stub-session-0123456789abcdef0123456789abcdef");
      // Every message rode the single /mcp endpoint (origin-only env value).
      assert.deepEqual([...seen.requestPath], ["POST /mcp", "DELETE /mcp"]);
    });
  } finally {
    server.close();
  }
});

test(
  "real entry: --mcp-http 0 + the bridge over the C++ server (loopback only)",
  { skip: realApp ? false : `sicnu_geo_rs binary missing — NOT_EXECUTED here`, timeout: 120000 },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r45-real-entry-"));
    const child = spawn(realApp, ["--mcp-http", "0"], {
      stdio: ["ignore", "pipe", "pipe"],
      env: { ...process.env, QT_QPA_PLATFORM: "offscreen", SICNU_MCP_WORKSPACE: dir },
    });
    // Keep the stderr pipe drained (an unread pipe fills at 64 KiB and then
    // blocks the server) and retain a tail for failure diagnostics.
    let stderrTail = "";
    child.stderr.setEncoding("utf8");
    child.stderr.on("data", (chunk) => {
      stderrTail = (stderrTail + chunk).slice(-2000);
    });
    // Resolves when the child has exited (bounded), so the test never leaves
    // a server process behind.
    const exited = new Promise((resolve) => child.once("exit", () => resolve()));
    const waitForExit = async () => {
      child.kill("SIGTERM");
      await Promise.race([exited, new Promise((resolve) => setTimeout(resolve, 10000))]);
    };
    try {
      const port = await new Promise((resolve, reject) => {
        let buffered = "";
        const deadline = setTimeout(
          () => reject(new Error(`port announcement timeout; stderr tail:\n${stderrTail}`)),
          60000,
        );
        child.stdout.setEncoding("utf8");
        child.stdout.on("data", (chunk) => {
          buffered += chunk;
          let lineAt = buffered.indexOf("\n");
          while (lineAt >= 0) {
            const line = buffered.slice(0, lineAt).trim();
            buffered = buffered.slice(lineAt + 1);
            const braceAt = line.indexOf("{");
            if (braceAt >= 0) {
              try {
                const parsed = JSON.parse(line.slice(braceAt));
                if (Number.isInteger(parsed.mcp_http_port) && parsed.mcp_http_port > 0) {
                  clearTimeout(deadline);
                  resolve(parsed.mcp_http_port);
                  return;
                }
              } catch {
                // non-JSON stdout line (e.g. Qt chatter) — keep scanning
              }
            }
            lineAt = buffered.indexOf("\n");
          }
        });
        child.once("exit", (code) => {
          clearTimeout(deadline);
          reject(new Error(`entry exited (code ${code}) before announcing a port; stderr tail:\n${stderrTail}`));
        });
      });
      await withHttpEnv(`http://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge(realApp, []);
        const tools = await bridge.request("tools/list", {});
        assert.ok(Array.isArray(tools.tools), "tools/list over the real loopback HTTP server");
        assert.ok(bridge.serverInfo, "handshake identity captured over HTTP");
        bridge.stop(); // DELETE ends the server-side session
      });
    } finally {
      await waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);
