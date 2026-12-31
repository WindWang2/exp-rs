/**
 * R45 — GOAL 01 WP D (wiring follow-up): the bridge's OPTIONAL Streamable
 * HTTP transport. EXP_RS_MCP_HTTP (form `http://127.0.0.1:<port>`, the
 * server's ORIGIN) switches McpBridge from spawning `--mcp` children to
 * POSTing that server's single /mcp endpoint; unset means stdio,
 * byte-for-byte unchanged.
 *
 * Floors, mirroring the GOAL's WP-D deliverable:
 *   1. endpoint parsing: loopback-only, explicit-port, typed rejection of
 *      everything else (the bridge must NEVER silently fall back to stdio
 *      on a misconfigured value);
 *   2. stdio path unchanged: with the env unset the bridge still spawns the
 *      fake stdio server and completes a request (the transport branch must
 *      not perturb the default path — no_drift's "one implementation");
 *   3. HTTP roundtrip against an in-process STRICT stub of the McpHttpBridge
 *      endpoint contract (docs/agent/mcp-resources.md): initialize (session
 *      minted), session header on later requests, notification POST, DELETE
 *      on stop;
 *   4. failure semantics: server-originated JSON-RPC errors pass through
 *      untyped; a deadline is REQUEST_TIMEOUT + notifications/cancelled; a
 *      dead server is the lazy-respawn analog (typed, retryable, next request
 *      re-initializes); a redirect is refused (loopback-only is a transport
 *      invariant, not just an env check);
 *   5. real entry e2e: `sicnu_geo_rs --mcp-http 0` + the bridge over the
 *      REAL C++ server. Skips honestly when the binary is missing (the
 *      C++-side entry contract is pinned by tests/test_mcp_http_entry.cpp).
 *
 * Loopback only, per the track envelope — nothing here connects anywhere
 * but 127.0.0.1 (the redirect test's target is a second LOOPBACK listener,
 * so even a broken guard never sends traffic off-loopback).
 *
 * Run: node --test pi/test/r45_c_http_transport.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { existsSync, mkdirSync, mkdtempSync, readFileSync, rmSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { BRIDGE_ERRORS, HTTP_TRANSPORT_ENV, McpBridge, parseHttpEndpoint } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
const fakeServer = join(here, "fake_mcp_server.mjs");
// The desktop binary behind `--mcp-http <port>` is located by build path
// only — NOT through EXP_RS_MCP_BIN: across this suite that variable names
// whatever stands in for the server on `--mcp` (the surface_mcp_host test
// binary, for the other e2e suites), and a stand-in has no HTTP entry.
const appCandidates = [
  join(repoRoot, ".build", "linux-dev", "sicnu_geo_rs"),
  join(repoRoot, "build-dev", "sicnu_geo_rs"),
  join(repoRoot, "build", "sicnu_geo_rs"),
];
const realApp = appCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";

const JSON_TYPE = { "Content-Type": "application/json" };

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

/** In-process STAND-IN for McpHttpBridge's endpoint contract, as strict as
 * the real server: one /mcp endpoint (anything else → 404 "unknown
 * endpoint", mcp_http_bridge.cpp `pendingPath != endpointPath`), session
 * minted at initialize, notifications → 202, DELETE → 200. A permissive stub
 * (any path accepted) hid a real client bug until the real-entry test ran. */
function makeStub() {
  const seen = {
    paths: new Set(),
    generations: 0,
    initializeWithoutSession: false,
    sessionHeader: "",
    deleteWithSession: "",
    initializedNotification: false,
    cancelled: [],
  };
  const server = createServer((req, res) => {
    const requestUrl = new URL(req.url, "http://127.0.0.1");
    seen.paths.add(`${req.method} ${requestUrl.pathname}`);
    if (requestUrl.pathname !== "/mcp") {
      res.writeHead(404, JSON_TYPE);
      res.end(
        JSON.stringify({
          jsonrpc: "2.0",
          id: null,
          error: { code: -32601, message: "unknown endpoint" },
        }),
      );
      return;
    }
    let body = "";
    req.on("data", (chunk) => {
      body += chunk;
    });
    req.on("end", () => {
      if (req.method === "DELETE") {
        seen.deleteWithSession = String(req.headers["mcp-session-id"] ?? "");
        res.writeHead(200, JSON_TYPE);
        res.end('{"ok":true}');
        return;
      }
      if (req.method !== "POST") {
        res.writeHead(405, { Allow: "POST, GET, DELETE" });
        res.end();
        return;
      }
      const message = JSON.parse(body);
      if (message.method === "notifications/cancelled") seen.cancelled.push(message.params?.requestId);
      if (message.method === "initialize") {
        seen.generations++;
        seen.initializeWithoutSession = req.headers["mcp-session-id"] === undefined;
        res.writeHead(200, {
          ...JSON_TYPE,
          // 64 visible-ASCII chars, like the real server's OS-entropy id
          "Mcp-Session-Id": `stub-session-${String(seen.generations).padEnd(51, "0")}`,
        });
        res.end(
          JSON.stringify({
            jsonrpc: "2.0",
            id: message.id,
            result: {
              protocolVersion: "2024-11-05",
              capabilities: {},
              serverInfo: { name: "r45-stub", version: `0.0.${seen.generations}` },
            },
          }),
        );
        return;
      }
      if (message.id === undefined) {
        // notification → 202, no body (McpHttpBridge contract)
        if (message.method === "notifications/initialized") seen.initializedNotification = true;
        res.writeHead(202);
        res.end();
        return;
      }
      seen.sessionHeader = String(req.headers["mcp-session-id"] ?? "");
      if (message.method === "tools/hang") return; // never answers (deadline test)
      if (message.method === "tools/error") {
        res.writeHead(200, JSON_TYPE);
        res.end(
          JSON.stringify({
            jsonrpc: "2.0",
            id: message.id,
            error: { code: -32601, message: "stub: no such tool", data: { k: 1 } },
          }),
        );
        return;
      }
      res.writeHead(200, JSON_TYPE);
      res.end(
        JSON.stringify({
          jsonrpc: "2.0",
          id: message.id,
          result: { tools: [{ name: "stub:tool" }] },
        }),
      );
    });
  });
  return {
    server,
    seen,
    listen: (port = 0) =>
      new Promise((resolve) => server.listen(port, "127.0.0.1", () => resolve(server.address().port))),
    close: () =>
      new Promise((resolve) => {
        server.closeAllConnections();
        server.close(() => resolve());
      }),
  };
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
  // WHATWG normalization erases http's default port from url.port; explicit
  // :80 is still a valid user-written endpoint (#2974).
  for (const raw of ["http://127.0.0.1:80", "http://localhost:080", "http://[::1]:80"]) {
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
    "http://127.0.0.1:80@example.invalid", // loopback text is only the userinfo
    "http://0.0.0.0:8765", // unspecified address, not a loopback name
    "http://localhost.:8765", // trailing-dot form is not whitelisted
    "http://127.0.0.1", // no port
    "ftp://127.0.0.1:9",
    "not a url",
  ]) {
    const parsed = parseHttpEndpoint(raw);
    assert.equal(parsed.endpoint, null, raw);
    assert.match(String(parsed.error), /EXP_RS_MCP_HTTP/, raw);
  }
  // tls-and-push track (WP-B): `https://` selects TLS — same loopback
  // host/port/path rules, scheme-independent. (This raw URL was pinned as
  // a wrong-scheme rejection before the track; the scheme gate moved to
  // http-or-https by design, DECISIONS D-6/D-8 of
  // mcp-http-tls-and-push-202612.)
  const httpsParsed = parseHttpEndpoint("https://127.0.0.1:8765");
  assert.equal(httpsParsed.error, null);
  assert.equal(httpsParsed.endpoint?.protocol, "https:");
  assert.equal(httpsParsed.endpoint?.pathname, "/mcp");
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

test("EXP_RS_MCP_HTTP drives a Streamable HTTP endpoint end to end (strict stub)", async () => {
  const stub = makeStub();
  const port = await stub.listen();
  try {
    await withHttpEnv(`http://127.0.0.1:${port}`, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      const tools = await bridge.request("tools/list", {});
      assert.ok(Array.isArray(tools.tools), "tools/list roundtrip over HTTP");
      assert.equal(bridge.serverInfo?.name, "r45-stub");
      assert.equal(bridge.protocolVersion, "2024-11-05");
      assert.equal(bridge.generations, 1);
      assert.equal(bridge.alive, true);
      assert.ok(stub.seen.initializeWithoutSession, "initialize POST carries no session header");
      assert.match(stub.seen.sessionHeader, /^stub-session-/, "later requests carry the minted session");
      assert.ok(stub.seen.initializedNotification, "notifications/initialized rode a POST");
      bridge.stop();
      assert.equal(bridge.alive, false);
      // DELETE is fire-and-forget; give the event loop a beat, then assert.
      await new Promise((resolve) => setTimeout(resolve, 100));
      assert.equal(stub.seen.deleteWithSession, `stub-session-${"1".padEnd(51, "0")}`);
      // Every message rode the single /mcp endpoint (origin-only env value).
      // tls-and-push WP-C adds the per-session SSE channel: the bridge now
      // also opens ONE GET stream after initialize (between the POSTs and
      // the DELETE).
      assert.deepEqual([...stub.seen.paths], ["POST /mcp", "GET /mcp", "DELETE /mcp"]);
    });
  } finally {
    await stub.close();
  }
});

test("a server-originated JSON-RPC error passes through untyped and keeps the session", async () => {
  const stub = makeStub();
  const port = await stub.listen();
  try {
    await withHttpEnv(`http://127.0.0.1:${port}`, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      await assert.rejects(
        bridge.request("tools/error", {}),
        (err) => err?.code === -32601 && err?.data?.k === 1 && err?.bridgeError === undefined,
      );
      // The session survived: the next request answers without a re-initialize.
      const tools = await bridge.request("tools/list", {});
      assert.ok(Array.isArray(tools.tools));
      assert.equal(bridge.generations, 1);
      bridge.stop();
    });
  } finally {
    await stub.close();
  }
});

test("a request past its deadline is REQUEST_TIMEOUT and cancels server-side work", async () => {
  const stub = makeStub();
  const port = await stub.listen();
  try {
    await withHttpEnv(`http://127.0.0.1:${port}`, async () => {
      const bridge = new McpBridge("no-binary-needed", [], { requestTimeoutMs: 300 });
      await assert.rejects(
        bridge.request("tools/hang", {}),
        (err) =>
          err?.bridgeError === BRIDGE_ERRORS.REQUEST_TIMEOUT && err?.retryable === true,
      );
      // notifications/cancelled is fire-and-forget; give the event loop a beat.
      await new Promise((resolve) => setTimeout(resolve, 150));
      assert.ok(stub.seen.cancelled.length >= 1, "the deadline sent notifications/cancelled");
      // A deadline does not invalidate the session (unlike a dead server).
      assert.equal(bridge.alive, true);
      bridge.stop();
    });
  } finally {
    await stub.close();
  }
});

test("a dead server is the lazy-respawn analog: typed, retryable, next request re-initializes", async () => {
  const stub = makeStub();
  const port = await stub.listen();
  try {
    await withHttpEnv(`http://127.0.0.1:${port}`, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      await bridge.request("tools/list", {});
      assert.equal(bridge.generations, 1);

      await stub.close(); // the server behind the endpoint goes away
      await assert.rejects(
        bridge.request("tools/list", {}),
        (err) => err?.bridgeError === BRIDGE_ERRORS.CHILD_EXITED && err?.retryable === true,
      );
      assert.equal(bridge.alive, false, "the dropped session is no longer live");

      await stub.listen(port); // a new server takes the same port (new session)
      const tools = await bridge.request("tools/list", {});
      assert.ok(Array.isArray(tools.tools));
      assert.equal(bridge.generations, 2, "the request re-initialized onto the new server");
      bridge.stop();
    });
  } finally {
    await stub.close();
  }
});

test("a redirect is refused: loopback-only is a transport invariant", async () => {
  // The "off-limits" target is itself a LOOPBACK listener, so even a broken
  // guard never sends traffic off-loopback — it just makes the canary ring.
  let canaryHits = 0;
  const canary = createServer((req, res) => {
    canaryHits++;
    res.writeHead(200, JSON_TYPE);
    res.end("{}");
  });
  const canaryPort = await new Promise((resolve) => canary.listen(0, "127.0.0.1", resolve)).then(
    () => canary.address().port,
  );
  const redirector = createServer((req, res) => {
    res.writeHead(307, { Location: `http://127.0.0.1:${canaryPort}/mcp` });
    res.end();
  });
  const redirectorPort = await new Promise((resolve) => redirector.listen(0, "127.0.0.1", resolve)).then(
    () => redirector.address().port,
  );
  try {
    await withHttpEnv(`http://127.0.0.1:${redirectorPort}`, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      await assert.rejects(
        bridge.start(),
        (err) => err?.bridgeError === BRIDGE_ERRORS.RESTART_FAILED && err?.retryable === true,
      );
      assert.equal(bridge.alive, false);
      bridge.stop();
    });
    assert.equal(canaryHits, 0, "the redirected request must never be followed");
  } finally {
    redirector.closeAllConnections();
    canary.closeAllConnections();
    redirector.close();
    canary.close();
  }
});

test(
  "real entry: --mcp-http 0 + the bridge over the C++ server (loopback only)",
  { skip: realApp ? false : `sicnu_geo_rs binary missing — NOT_EXECUTED here`, timeout: 120000 },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r45-real-entry-"));
    // Isolated HOME/XDG roots: the desktop binary must not touch the
    // developer's real profile or QSettings while a test drives it.
    const home = join(dir, "home");
    mkdirSync(home, { recursive: true });
    const child = spawn(realApp, ["--mcp-http", "0"], {
      stdio: ["ignore", "pipe", "pipe"],
      env: {
        ...process.env,
        QT_QPA_PLATFORM: "offscreen",
        SICNU_MCP_WORKSPACE: dir,
        HOME: home,
        XDG_CONFIG_HOME: join(home, ".config"),
        XDG_DATA_HOME: join(home, ".local", "share"),
        XDG_CACHE_HOME: join(home, ".cache"),
        XDG_STATE_HOME: join(home, ".local", "state"),
      },
    });
    // Keep the stderr pipe drained (an unread pipe fills at 64 KiB and then
    // blocks the server) and retain a tail for failure diagnostics.
    let stderrTail = "";
    child.stderr.setEncoding("utf8");
    child.stderr.on("data", (chunk) => {
      stderrTail = (stderrTail + chunk).slice(-2000);
    });
    // SIGTERM, then SIGKILL if the server ignores it — both waits bounded,
    // so the test never leaves the process behind whatever went wrong.
    const exited = new Promise((resolve) => child.once("exit", () => resolve()));
    const exitedWithin = (ms) =>
      new Promise((resolve) => {
        const timer = setTimeout(() => resolve(false), ms);
        exited.then(() => {
          clearTimeout(timer);
          resolve(true);
        });
      });
    const waitForExit = async () => {
      child.kill("SIGTERM");
      if (await exitedWithin(10000)) return;
      child.kill("SIGKILL");
      await exitedWithin(10000);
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
          reject(
            new Error(`entry exited (code ${code}) before announcing a port; stderr tail:\n${stderrTail}`),
          );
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
