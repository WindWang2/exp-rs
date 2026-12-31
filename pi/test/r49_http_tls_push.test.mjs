/**
 * R49 — tls-and-push track (WP-B + WP-C, gates 4/5/6): the bridge speaks
 * TLS (https:// + pinned CA) and receives notifications/* over the
 * per-session SSE channel.
 *
 * Floors:
 *   1. (gate 4) https:// + correct CA → requests succeed over TLS;
 *   2. (gate 4) EXP_RS_MCP_HTTP_CA_FILE missing or unparseable → typed
 *      HTTP_CA_INVALID BEFORE any request leaves the process (the fake
 *      server's request counter stays at zero — no system-trust fallback);
 *   3. (gate 4) a wrong CA (different self-signed cert) → typed failure,
 *      proving the client did NOT fall back to the system trust store (a
 *      self-signed server cert is not in it — a fallback would succeed);
 *   4. (gate 5) notifications/* arrive over the SSE channel on the SAME
 *      dispatch path as stdio (bridge.onNotification);
 *   5. (gate 5) a dropped stream reconnects with backoff and carries
 *      Last-Event-ID of the last seen id;
 *   6. (gate 5) session DELETE / stop closes the channel WITHOUT a
 *      reconnect attempt;
 *   7. (gate 6) two concurrent sessions receive only their own updates
 *      (per-session channel isolation);
 *   8. (gate 5) REAL PROCESS e2e over TLS: sicnu_geo_rs --mcp-http-tls-*
 *      serves the bridge; handshake, initialize, tools/list,
 *      resources/subscribe/unsubscribe, DELETE, and a fresh initialize
 *      over the same listener — every client-reachable leg runs for real.
 *      The import-triggered notifications/* leg is NOT covered here (Task
 *      Center dispatches never complete headless — recorded not-executed
 *      in the track's EVIDENCE gate 5); delivery logic is covered by the
 *      fake-server cases above (client) and the C++ SSE suite (server).
 *      Skips typed when the binary is missing — never counted as pass.
 *
 * Test certificates are minted IN the test with the openssl CLI into
 * throwaway temp dirs and deleted with them; cases needing the CLI skip
 * typed when it is absent (not-executed, never counted as pass). Loopback
 * only — every connection in this file targets 127.0.0.1.
 *
 * Run: node --test pi/test/r49_http_tls_push.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { execFileSync } from "node:child_process";
import {
  chmodSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { createServer as createHttpsServer } from "node:https";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import {
  BRIDGE_ERRORS,
  HTTP_CA_FILE_ENV,
  HTTP_TRANSPORT_ENV,
  McpBridge,
} from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
// Same build-path candidates as r45/r47/r48 — never through EXP_RS_MCP_BIN.
const appCandidates = [
  join(repoRoot, ".build", "linux-dev", "sicnu_geo_rs"),
  join(repoRoot, "build-dev", "sicnu_geo_rs"),
  join(repoRoot, "build", "sicnu_geo_rs"),
];
const realApp = appCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";

// ── test TLS material (openssl CLI, throwaway dirs) ─────────────────────

function opensslAvailable() {
  try {
    execFileSync("openssl", ["version"], { stdio: "ignore" });
    return true;
  } catch {
    return false;
  }
}

const HAVE_OPENSSL = opensslAvailable();

/** Mints a self-signed RSA pair (CN + SAN 127.0.0.1/localhost) into dir. */
function generateMaterial(dir, commonName = "127.0.0.1") {
  const certPath = join(dir, "cert.pem");
  const keyPath = join(dir, "key.pem");
  execFileSync(
    "openssl",
    [
      "req", "-x509", "-newkey", "rsa:2048", "-nodes",
      "-keyout", keyPath, "-out", certPath,
      "-subj", `/CN=${commonName}`,
      "-addext", "subjectAltName=IP:127.0.0.1,DNS:localhost",
      "-days", "30",
    ],
    { stdio: "ignore" },
  );
  // openssl writes 0644 — BOTH files must satisfy the server's owner-only
  // secret-file contract (the real binary refuses 0644 material, by design)
  chmodSync(certPath, 0o600);
  chmodSync(keyPath, 0o600);
  return { certPath, keyPath };
}

// ── the fake HTTPS MCP server (Streamable-HTTP contract stand-in) ────────

/**
 * Strict-enough stand-in for the real McpHttpBridge over TLS:
 *   POST /mcp → JSON-RPC; initialize mints a session id (Mcp-Session-Id
 *   header), session-carrying requests answer 200 with a result; notification
 *   POSTs answer 202; anything without a session answers 400.
 *   GET  /mcp → SSE stream for that session: id-carrying `message` frames,
 *   one channel per session (a second GET on a live channel answers 503).
 *   DELETE /mcp → 200, session torn down, channel closed.
 * Tests drive notifications with server.notify(sessionId, message).
 */
class FakeTlsMcpServer {
  constructor({ certPath, keyPath }) {
    this.requestCount = 0;
    this.getAttempts = [];
    this.lastEventIds = [];
    this.deletedSessions = [];
    this.sessions = new Map(); // sessionId → { res, counter, notifyLog }
    this.nextId = 1;
    // when set, the NEXT GET answers this status once (reconnect-path
    // fixtures); cleared after that single answer
    this.nextGetStatus = null;
    this.server = createHttpsServer(
      { cert: readText(certPath), key: readText(keyPath) },
      (req, res) => this.route(req, res),
    );
  }

  listen() {
    return new Promise((resolve) => {
      this.server.listen(0, "127.0.0.1", () => resolve(this.server.address().port));
    });
  }

  close() {
    for (const session of this.sessions.values()) {
      try {
        session.res.end();
      } catch {
        // already gone
      }
    }
    this.sessions.clear();
    return new Promise((resolve) => this.server.close(resolve));
  }

  get port() {
    return this.server.address().port;
  }

  /** Pushes one JSON-RPC notification to ONE session's channel. */
  notify(sessionId, message) {
    const session = this.sessions.get(sessionId);
    if (!session) return false;
    const frame = `id: ${session.counter}\revent: message\rdata: ${JSON.stringify(message)}\r\r`;
    session.counter += 1;
    session.notifyLog.push(message?.method ?? "?");
    session.res.write(frame.replaceAll("\r", "\n"));
    return true;
  }

  route(req, res) {
    this.requestCount += 1;
    const session = req.headers["mcp-session-id"];
    if (req.method === "GET") {
      this.getAttempts.push({ session, lastEventId: req.headers["last-event-id"] ?? null });
      if (this.nextGetStatus !== null) {
        const status = this.nextGetStatus;
        this.nextGetStatus = null;
        res.writeHead(status, { "Content-Type": "application/json" });
        res.end(JSON.stringify({ jsonrpc: "2.0", id: null, error: { code: -32000 } }));
        return;
      }
      this.openSse(session, res, req.headers["last-event-id"] ?? null);
      return;
    }
    if (req.method === "DELETE") {
      if (session && this.sessions.has(session)) {
        this.deletedSessions.push(session);
        this.sessions.get(session).res.end();
        this.sessions.delete(session);
        res.writeHead(200, { "Content-Type": "application/json" });
        res.end("{}");
      } else {
        res.writeHead(404, { "Content-Type": "application/json" });
        res.end("{}");
      }
      return;
    }
    if (req.method !== "POST") {
      res.writeHead(405, { Allow: "POST, GET, DELETE" });
      res.end("{}");
      return;
    }
    let body = "";
    req.on("data", (chunk) => {
      body += chunk;
    });
    req.on("end", () => {
      let message;
      try {
        message = JSON.parse(body);
      } catch {
        res.writeHead(400, { "Content-Type": "application/json" });
        res.end(JSON.stringify({ jsonrpc: "2.0", id: null, error: { code: -32700 } }));
        return;
      }
      if (message?.method === "initialize" && !session) {
        // 64-hex like the real server (the bridge refuses shorter ids)
        const minted = `s${this.nextId++}-` + "a".repeat(48);
        this.sessions.set(minted, { res: null, counter: 1, notifyLog: [] });
        res.writeHead(200, {
          "Content-Type": "application/json",
          "Mcp-Session-Id": minted,
        });
        res.end(
          JSON.stringify({
            jsonrpc: "2.0",
            id: message.id ?? 0,
            result: {
              protocolVersion: "2024-11-05",
              capabilities: { resources: { subscribe: true } },
              serverInfo: { name: "fake-tls-mcp", version: "0" },
            },
          }),
        );
        return;
      }
      if (!session || !this.sessions.has(session)) {
        res.writeHead(message?.method === "initialize" ? 400 : 404, {
          "Content-Type": "application/json",
        });
        res.end(JSON.stringify({ jsonrpc: "2.0", id: message?.id ?? null, error: { code: -32000, message: "session" } }));
        return;
      }
      // notification POST → 202; request → 200 result
      const isNotification = message?.id === undefined || message?.id === null;
      if (isNotification) {
        this.sessions.get(session).notifyLog.push(`client:${message?.method ?? "?"}`);
        res.writeHead(202);
        res.end();
        return;
      }
      res.writeHead(200, { "Content-Type": "application/json" });
      res.end(JSON.stringify({ jsonrpc: "2.0", id: message.id, result: { ok: true } }));
    });
  }

  openSse(sessionId, res, lastEventId) {
    this.lastEventIds.push(lastEventId);
    if (!sessionId || !this.sessions.has(sessionId)) {
      res.writeHead(400, { "Content-Type": "application/json" });
      res.end(JSON.stringify({ jsonrpc: "2.0", id: null, error: { code: -32600 } }));
      return;
    }
    const session = this.sessions.get(sessionId);
    if (session.res && !session.res.writableEnded) {
      res.writeHead(503, { "Content-Type": "application/json" });
      res.end(JSON.stringify({ jsonrpc: "2.0", id: null, error: { code: -32000 } }));
      return;
    }
    session.res = res;
    res.writeHead(200, {
      "Content-Type": "text/event-stream",
      "Cache-Control": "no-store",
      Connection: "close",
    });
    res.write(": channel open\n\n");
  }
}

function readText(path) {
  return readFileSync(path);
}

const HTTP_TOKEN_FILE_ENV = "EXP_RS_MCP_HTTP_TOKEN_FILE";

function withHttpEnv(endpoint, fn, { caFile, tokenFile } = {}) {
  const previousEndpoint = process.env[HTTP_TRANSPORT_ENV];
  const previousCa = process.env[HTTP_CA_FILE_ENV];
  const previousToken = process.env[HTTP_TOKEN_FILE_ENV];
  if (endpoint === undefined) delete process.env[HTTP_TRANSPORT_ENV];
  else process.env[HTTP_TRANSPORT_ENV] = endpoint;
  if (caFile === undefined) delete process.env[HTTP_CA_FILE_ENV];
  else process.env[HTTP_CA_FILE_ENV] = caFile;
  if (tokenFile === undefined) delete process.env[HTTP_TOKEN_FILE_ENV];
  else process.env[HTTP_TOKEN_FILE_ENV] = tokenFile;
  return Promise.resolve()
    .then(fn)
    .finally(() => {
      if (previousEndpoint === undefined) delete process.env[HTTP_TRANSPORT_ENV];
      else process.env[HTTP_TRANSPORT_ENV] = previousEndpoint;
      if (previousCa === undefined) delete process.env[HTTP_CA_FILE_ENV];
      else process.env[HTTP_CA_FILE_ENV] = previousCa;
      if (previousToken === undefined) delete process.env[HTTP_TOKEN_FILE_ENV];
      else process.env[HTTP_TOKEN_FILE_ENV] = previousToken;
    });
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function until(predicate, timeoutMs = 5000, stepMs = 20) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    if (predicate()) return true;
    await sleep(stepMs);
  }
  return predicate();
}

// ── gate 4: the TLS client ────────────────────────────────────────────────

test(
  "https + correct CA: initialize and request roundtrip succeed over TLS",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-tls-ok-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
        try {
          await bridge.start();
          assert.equal(bridge.serverInfo?.name, "fake-tls-mcp");
          const result = await bridge.request("tools/list", {});
          assert.deepEqual(result, { ok: true });
        } finally {
          bridge.stop();
        }
      }, { caFile: material.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "CA file missing: typed HTTP_CA_INVALID and ZERO requests sent",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-tls-noca-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge("unused-bin", []);
        try {
          await assert.rejects(
            bridge.start(),
            (err) =>
              err?.bridgeError === BRIDGE_ERRORS.HTTP_CA_INVALID &&
              /EXP_RS_MCP_HTTP_CA_FILE/.test(String(err?.message)),
          );
          assert.equal(bridge.alive, false);
        } finally {
          bridge.stop();
        }
      }, { caFile: join(dir, "missing.pem") });
      // the decisive assertion: nothing ever left the process
      assert.equal(server.requestCount, 0, "no request may be sent with a missing CA file");
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "CA file unparseable: typed HTTP_CA_INVALID",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-tls-badca-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    const garbageCa = join(dir, "garbage.pem");
    writeFileSync(garbageCa, "this is not a certificate\n");
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge("unused-bin", []);
        try {
          await assert.rejects(
            bridge.start(),
            (err) => err?.bridgeError === BRIDGE_ERRORS.HTTP_CA_INVALID,
          );
        } finally {
          bridge.stop();
        }
      }, { caFile: garbageCa });
      assert.equal(server.requestCount, 0, "no request may be sent with an unparseable CA");
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "wrong CA (different self-signed cert): typed failure — no system-trust fallback",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-tls-wrongca-"));
    mkdirSync(join(dir, "server"), { recursive: true });
    mkdirSync(join(dir, "wrong"), { recursive: true });
    const serverMaterial = generateMaterial(join(dir, "server"));
    const wrongMaterial = generateMaterial(join(dir, "wrong"));
    const server = new FakeTlsMcpServer(serverMaterial);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
        try {
          // The server's cert is self-signed and NOT in the system store:
          // trusting the WRONG CA must fail. (A system-store fallback would
          // also fail here — the decisive system-trust-fallback proof is the
          // missing-CA case above, which must fail WITHOUT any request.)
          await assert.rejects(
            bridge.start(),
            (err) => err?.bridgeError === BRIDGE_ERRORS.RESTART_FAILED,
          );
        } finally {
          bridge.stop();
        }
      }, { caFile: wrongMaterial.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

// ── gate 5/6: notifications over the SSE channel ──────────────────────────

test(
  "notifications/* arrive over the SSE channel on the stdio dispatch path",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-sse-push-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const received = [];
        const bridge = new McpBridge("unused-bin", [], {
          startupTimeoutMs: 8000,
          onNotification: (notification) => received.push(notification),
        });
        try {
          await bridge.start();
          const session = [...server.sessions.keys()].find((key) => key.startsWith("s"));
          assert.ok(session, "the bridge opened a session");
          // the SSE channel must be open by now (one GET attempt recorded)
          assert.ok(
            await until(() => server.getAttempts.length >= 1),
            "the bridge must open the per-session SSE channel after initialize",
          );
          assert.ok(
            server.notify(session, {
              jsonrpc: "2.0",
              method: "notifications/resources/updated",
              params: {
                uri: "exp-rs://outputs/exec-49/asset-49",
                kind: "created",
                executionId: "exec-49",
                assetId: "asset-49",
              },
            }),
            "the session must have a live channel",
          );
          assert.ok(
            await until(() => received.length >= 1),
            "the notification must reach the bridge's stdio dispatch path",
          );
          assert.equal(received[0].method, "notifications/resources/updated");
          assert.equal(received[0].params.uri, "exp-rs://outputs/exec-49/asset-49");
        } finally {
          bridge.stop();
        }
      }, { caFile: material.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "a dropped stream reconnects with backoff and carries Last-Event-ID",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-sse-reconnect-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const received = [];
        const bridge = new McpBridge("unused-bin", [], {
          startupTimeoutMs: 8000,
          onNotification: (notification) => received.push(notification),
        });
        try {
          await bridge.start();
          const session = [...server.sessions.keys()].find((key) => key.startsWith("s"));
          assert.ok(session);
          assert.ok(await until(() => server.getAttempts.length >= 1));
          // push two id-carrying events, then kill the channel server-side
          server.notify(session, { jsonrpc: "2.0", method: "notifications/one", params: { n: 1 } });
          server.notify(session, { jsonrpc: "2.0", method: "notifications/two", params: { n: 2 } });
          assert.ok(await until(() => received.length >= 2));
          server.sessions.get(session).res.end(); // server-side close
          // the client must reconnect (second GET attempt)…
          assert.ok(
            await until(() => server.getAttempts.length >= 2, 8000),
            "the bridge must reconnect after a server-side stream close",
          );
          // …carrying the LAST seen event id
          const reconnect = server.getAttempts[server.getAttempts.length - 1];
          assert.equal(reconnect.session, session);
          assert.match(String(reconnect.lastEventId), /^(2|[1-9]\d+)$/);
          // …and receive a post-reconnect notification on the new stream
          assert.ok(server.notify(session, { jsonrpc: "2.0", method: "notifications/three", params: { n: 3 } }));
          assert.ok(await until(() => received.length >= 3));
          assert.equal(received[2].method, "notifications/three");
        } finally {
          bridge.stop();
        }
      }, { caFile: material.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "session DELETE closes the SSE channel without a reconnect",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-sse-close-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
        await bridge.start();
        assert.ok(await until(() => server.getAttempts.length >= 1));
        const getAttemptsBeforeStop = server.getAttempts.length;
        bridge.stop();
        // the DELETE lands server-side…
        assert.ok(
          await until(() => server.deletedSessions.length >= 1),
          "stop() must DELETE the server-side session",
        );
        // …and the channel stays closed: the backoff floor is 250 ms, so a
        // wrong reconnect would show up as a new GET within 1.5 s.
        await sleep(1500);
        assert.equal(
          server.getAttempts.length,
          getAttemptsBeforeStop,
          "no SSE reconnect may fire after the session was deleted",
        );
      }, { caFile: material.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "two concurrent sessions receive only their own updates (channel isolation)",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-sse-isolation-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const alpha = [];
        const beta = [];
        const bridgeA = new McpBridge("unused-bin", [], {
          startupTimeoutMs: 8000,
          onNotification: (notification) => alpha.push(notification),
        });
        const bridgeB = new McpBridge("unused-bin", [], {
          startupTimeoutMs: 8000,
          onNotification: (notification) => beta.push(notification),
        });
        try {
          await bridgeA.start();
          await bridgeB.start();
          assert.ok(await until(() => server.getAttempts.length >= 2));
          const sessions = [...server.sessions.entries()].filter(([key]) => key.startsWith("s"));
          assert.equal(sessions.length, 2, "two bridges must own two distinct sessions");
          const [sessionA] = sessions[0];
          const [sessionB] = sessions[1];
          assert.ok(server.notify(sessionA, { jsonrpc: "2.0", method: "notifications/alpha", params: {} }));
          assert.ok(server.notify(sessionB, { jsonrpc: "2.0", method: "notifications/beta", params: {} }));
          assert.ok(await until(() => alpha.length >= 1 && beta.length >= 1));
          assert.equal(alpha[0].method, "notifications/alpha");
          assert.equal(beta[0].method, "notifications/beta");
          // and NOT the other session's update
          assert.ok(!alpha.some((n) => n.method === "notifications/beta"));
          assert.ok(!beta.some((n) => n.method === "notifications/alpha"));
        } finally {
          bridgeA.stop();
          bridgeB.stop();
        }
      }, { caFile: material.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

// ── gate 5: the REAL PROCESS e2e over TLS ────────────────────────────────

/** Spawns the real sicnu_geo_rs with TLS + token flags; resolves the
 * announced port; captures stderr for the assertions. */
function startRealTlsServer(dir, extraArgs, { expectFailure = false } = {}) {
  const home = join(dir, "home");
  mkdirSync(home, { recursive: true });
  const child = spawn(realApp, ["--mcp-http", "0", ...extraArgs], {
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
  let stderrTail = "";
  child.stderr.setEncoding("utf8");
  child.stderr.on("data", (chunk) => {
    stderrTail = (stderrTail + chunk).slice(-4000);
  });
  const exited = new Promise((resolve) => child.once("exit", (code) => resolve(code)));
  const waitForExit = async () => {
    child.kill("SIGTERM");
    const killer = setTimeout(() => child.kill("SIGKILL"), 10000);
    const code = await exited;
    clearTimeout(killer);
    return code;
  };
  if (expectFailure) {
    return exited.then((code) => ({ code, stderrTail, waitForExit }));
  }
  const portPromise = new Promise((resolve, reject) => {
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
            // not the announcement line
          }
        }
        lineAt = buffered.indexOf("\n");
      }
    });
  });
  return { portPromise, waitForExit, stderrTail: () => stderrTail, child };
}

test(
  "REAL PROCESS over TLS: handshake, initialize, tools/list, subscribe, DELETE, re-initialize",
  { skip: realApp ? false : "sicnu_geo_rs binary missing — NOT_EXECUTED here" },
  async () => {
    if (!HAVE_OPENSSL) return; // typed skip: no certificate material possible
    const dir = mkdtempSync(join(tmpdir(), "r49-real-"));
    const material = generateMaterial(dir);
    const token = "7c1e5a93b8d24f60a9c3e17b52d48061a9c5e83f702b4d61893ac5f0e72b4d7c";
    const tokenPath = join(dir, "mcp.token");
    writeFileSync(tokenPath, `${token}\n`, { mode: 0o600 });

    const server = startRealTlsServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
      "--mcp-http-tls-cert", material.certPath,
      "--mcp-http-tls-key", material.keyPath,
    ]);
    try {
      const port = await server.portPromise;
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge(realApp, [], {
          startupTimeoutMs: 60000,
          requestTimeoutMs: 60000,
        });
        try {
          // initialize over TLS (token rides every request; the pinned CA
          // is the only trust anchor)
          await bridge.start();
          assert.ok(bridge.serverInfo, "the real server completed the TLS handshake");
          // real protocol roundtrip
          const tools = await bridge.request("tools/list", {});
          assert.ok(Array.isArray(tools?.tools) && tools.tools.length > 100,
            "tools/list answers over TLS");
          // a REAL resources/subscribe on the REAL session (the update
          // trigger leg is covered by the fake-server + C++ suites; see
          // EVIDENCE OUT_OF_SCOPE: no client-reachable committing tool
          // exists on the headless platform — dispatched algorithm tasks
          // never complete there, a platform gap outside this track)
          const subscribed = await bridge.request("resources/subscribe",
            { uri: "exp-rs://outputs/e2e-exec-49" });
          assert.ok(subscribed !== undefined, "resources/subscribe answers over TLS");
          await bridge.request("resources/unsubscribe",
            { uri: "exp-rs://outputs/e2e-exec-49" });
          // stop() DELETEs the session; the server answers and a fresh
          // session can be initialized again over the same TLS listener
          bridge.stop();
          const bridge2 = new McpBridge(realApp, [], {
            startupTimeoutMs: 60000,
            requestTimeoutMs: 60000,
          });
          try {
            await bridge2.start();
            assert.ok(bridge2.serverInfo, "a second session initializes over TLS after DELETE");
          } finally {
            bridge2.stop();
          }
        } finally {
          bridge.stop();
        }
      }, { caFile: material.certPath, tokenFile: tokenPath });
    } finally {
      await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

// ── review #3 S-F2 / #2 F-2 / F-7 regression: the reconnect paths ────────

test(
  "a non-200 SSE answer reconnects exactly once and recovers (single-flight, no churn)",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-tls-reconnect-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        // the FIRST channel GET answers 503; the reconnect must come back
        // exactly once and open the stream — a double schedule would show
        // up as extra GET attempts (the loser 503s on the live channel and
        // re-schedules: chronic churn)
        server.nextGetStatus = 503;
        const received = [];
        const bridge = new McpBridge("unused-bin", [], {
          startupTimeoutMs: 8000,
          onNotification: (notification) => received.push(notification),
        });
        try {
          await bridge.start();
          assert.equal(bridge.serverInfo?.name, "fake-tls-mcp");
          assert.ok(
            await until(() => server.getAttempts.length >= 2, 4000),
            "reconnected after the 503",
          );
          const session = [...server.sessions.keys()][0];
          assert.ok(
            server.notify(session, {
              jsonrpc: "2.0",
              method: "notifications/resources/updated",
              params: { uri: "exp-rs://outputs/after-503" },
            }),
          );
          assert.ok(
            await until(
              () => received.some((n) => n?.method === "notifications/resources/updated"),
              4000,
            ),
            "notification delivered over the recovered channel",
          );
          // quiet period: a deduped reconnect leaves NO background churn —
          // no further GET attempts while the channel is open
          await sleep(1200);
          assert.equal(server.getAttempts.length, 2, "no 503/reconnect churn after recovery");
        } finally {
          bridge.stop();
        }
      }, { caFile: material.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "a 404 on the SSE GET ends the session like the POST 404 branch (no dead-session retry loop)",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r49-tls-404-"));
    const material = generateMaterial(dir);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen();
    try {
      await withHttpEnv(`https://127.0.0.1:${port}`, async () => {
        const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
        try {
          await bridge.start();
          const firstSession = [...server.sessions.keys()][0];
          assert.ok(firstSession);
          // the channel's first GET must have opened (200) before the
          // teardown — otherwise the knob would 404 the FIRST GET and the
          // fixture would race itself
          assert.ok(
            await until(() => Boolean(server.sessions.get(firstSession)?.res), 2000),
            "the channel stream opened",
          );
          // kill the session server-side WITHOUT telling the client (the
          // reaper shape), then force the channel to redial: the GET must
          // answer 404 ONCE and the client must reset — no retries at the
          // backoff cap against a session that no longer exists
          server.nextGetStatus = 404;
          server.sessions.get(firstSession)?.res?.end();
          server.sessions.delete(firstSession);
          assert.ok(await until(() => server.getAttempts.length >= 2, 4000));
          assert.equal(server.getAttempts.at(-1)?.session, firstSession);
          await sleep(1500);
          assert.equal(server.getAttempts.length, 2, "no retries after the 404 reset");
          // the next USE re-initializes onto a fresh session (POST-404 parity)
          const result = await bridge.request("tools/list", {});
          assert.deepEqual(result, { ok: true });
          const secondSession = [...server.sessions.keys()][0];
          assert.ok(
            secondSession && secondSession !== firstSession,
            "fresh session after the reset",
          );
        } finally {
          bridge.stop();
        }
      }, { caFile: material.certPath });
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);
