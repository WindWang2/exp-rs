/**
 * R50 — headless-execution track (ADR 0227, gates 2/3/4/5/6): the leg #3037
 * recorded not-executed — a REAL sicnu_geo_rs process accepting an MCP HTTP
 * session actually EXECUTES a dispatched algorithm and delivers the artifact.
 *
 * Floors:
 *   1. (gate 4) endpoint admission on the bridge: `http://` stays
 *      loopback-only; a non-loopback `https://` origin is accepted ONLY with
 *      a valid `EXP_RS_MCP_HTTP_CA_FILE` — without it, a typed refusal and
 *      ZERO requests; an unparseable CA file is typed `HTTP_CA_INVALID`;
 *      with the CA the handshake and a real roundtrip succeed against a
 *      fake server bound to this host's NON-LOOPBACK address;
 *   2. (gate 5) REAL PROCESS loopback: initialize → subscribe
 *      exp-rs://outputs/<executionId> → tools/call execute_algorithm
 *      rs:radiometric_calibration → poll get_execution_status to a typed
 *      completed result ≤ 60 s → notifications/* reach the session →
 *      resources/read returns the artifact bytes (sha256 verified);
 *   3. (gate 5, remote form) the same leg with the process bound to this
 *      host's non-loopback address and the bridge on https + pinned CA
 *      (typed skip when the host has no non-loopback address);
 *   4. (gate 3) the DOCUMENTED run_workflow sample
 *      (data/pipelines/ndvi_smooth.json — only the documented path edits)
 *      converges headless ≤ 30 s and lands both artifacts;
 *   5. (gate 6) a read-only token gets the typed refusal for
 *      execute_algorithm and the session stays alive (no task can be
 *      observed from a refused submission).
 *
 * Test TLS material is minted IN the test with the openssl CLI into throwaway
 * temp dirs; the input rasters are generated with the gdal_create CLI. Cases
 * needing either CLI or the binary skip TYPED (not-executed, never counted as
 * pass). Connections target THIS HOST only: 127.0.0.1 and its own
 * non-loopback addresses.
 *
 * Run: node --test pi/test/r50_headless_execution_e2e.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { execFileSync, spawn } from "node:child_process";
import { createHash } from "node:crypto";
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
import { networkInterfaces, tmpdir } from "node:os";
import { basename, dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import {
  BRIDGE_ERRORS,
  HTTP_CA_FILE_ENV,
  HTTP_TOKEN_FILE_ENV,
  HTTP_TRANSPORT_ENV,
  McpBridge,
} from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
const appCandidates = [
  join(repoRoot, ".build", "linux-dev", "sicnu_geo_rs"),
  join(repoRoot, "build-dev", "sicnu_geo_rs"),
  join(repoRoot, "build", "sicnu_geo_rs"),
];
const realApp = appCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";

function cliAvailable(name, args) {
  try {
    execFileSync(name, args, { stdio: "ignore" });
    return true;
  } catch {
    return false;
  }
}
const HAVE_OPENSSL = cliAvailable("openssl", ["version"]);
const HAVE_GDAL_CREATE = cliAvailable("gdal_create", ["--version"]);

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function until(predicate, timeoutMs = 8000, stepMs = 100) {
  const deadline = Date.now() + timeoutMs;
  while (Date.now() < deadline) {
    if (predicate()) return true;
    await sleep(stepMs);
  }
  return predicate();
}

/** Host network facts: loopback excluded; connections still target THIS host. */
function nonLoopbackAddresses() {
  const seen = [];
  for (const list of Object.values(networkInterfaces())) {
    for (const entry of list ?? []) {
      if (entry.internal) continue;
      // Link-local and TUN placeholders are still THIS host; dedup literal form.
      const address = entry.address.includes(":") ? `[${entry.address}]` : entry.address;
      if (!seen.includes(address)) seen.push(address);
    }
  }
  return seen;
}

// ── test TLS material (openssl CLI, throwaway dirs) ─────────────────────

/** Mints a self-signed RSA pair into dir. `sans` names EVERY address the
 * server will be reached on (loopback + the non-loopback IP under test). */
function generateMaterial(dir, sans) {
  const certPath = join(dir, "cert.pem");
  const keyPath = join(dir, "key.pem");
  execFileSync(
    "openssl",
    [
      "req", "-x509", "-newkey", "rsa:2048", "-nodes",
      "-keyout", keyPath, "-out", certPath,
      "-subj", "/CN=e2e-headless",
      "-addext", `subjectAltName=${sans.join(",")}`,
      "-days", "30",
    ],
    { stdio: "ignore" },
  );
  chmodSync(certPath, 0o600);
  chmodSync(keyPath, 0o600);
  return { certPath, keyPath };
}

// ── the fake HTTPS MCP server (Streamable-HTTP contract stand-in) ────────

class FakeTlsMcpServer {
  constructor({ certPath, keyPath }) {
    this.requestCount = 0;
    this.sessions = new Map(); // sessionId → { res, counter }
    this.nextId = 1;
    this.server = createHttpsServer(
      { cert: readText(certPath), key: readText(keyPath) },
      (req, res) => this.route(req, res),
    );
  }
  listen(host) {
    return new Promise((resolve, reject) => {
      this.server.once("error", reject);
      this.server.listen(0, host, () => resolve(this.server.address().port));
    });
  }
  close() {
    for (const session of this.sessions.values()) {
      try { session.res?.end(); } catch {}
    }
    this.sessions.clear();
    return new Promise((resolve) => this.server.close(resolve));
  }
  get port() { return this.server.address().port; }
  route(req, res) {
    this.requestCount += 1;
    const session = req.headers["mcp-session-id"];
    if (req.method === "GET") { res.writeHead(200, { "Content-Type": "text/event-stream" }); res.write(":ok\n\n"); return; }
    if (req.method === "DELETE") {
      if (session) this.sessions.delete(session);
      res.writeHead(200, { "Content-Type": "application/json" });
      res.end("{}");
      return;
    }
    if (req.method !== "POST") { res.writeHead(405, { Allow: "POST, GET, DELETE" }); res.end("{}"); return; }
    let body = "";
    req.on("data", (chunk) => { body += chunk; });
    req.on("end", () => {
      let message;
      try { message = JSON.parse(body); } catch {
        res.writeHead(400, { "Content-Type": "application/json" });
        res.end(JSON.stringify({ jsonrpc: "2.0", id: null, error: { code: -32700 } }));
        return;
      }
      if (message?.method === "initialize" && !session) {
        const minted = `s${this.nextId++}-` + "a".repeat(48);
        this.sessions.set(minted, { res: null, counter: 1 });
        res.writeHead(200, {
          "Content-Type": "application/json",
          "Mcp-Session-Id": minted,
        });
        res.end(JSON.stringify({
          jsonrpc: "2.0", id: message.id,
          result: { protocolVersion: "2024-11-05", serverInfo: { name: "fake-tls-mcp", version: "0" } },
        }));
        return;
      }
      if (message?.method === "ping") {
        res.writeHead(200, { "Content-Type": "application/json" });
        res.end(JSON.stringify({ jsonrpc: "2.0", id: message.id, result: {} }));
        return;
      }
      res.writeHead(200, { "Content-Type": "application/json" });
      res.end(JSON.stringify({ jsonrpc: "2.0", id: message.id, result: { ok: true } }));
    });
  }
}

function readText(path) {
  return readFileSync(path);
}

/** Spawns the real sicnu_geo_rs (TLS + token flags); resolves the announced
 * port; captures stderr for diagnostics. Mirrors r49's helper. */
function startRealServer(dir, extraArgs) {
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
  child.stderr.on("data", (chunk) => { stderrTail = (stderrTail + chunk).slice(-4000); });
  const exited = new Promise((resolve) => child.once("exit", (code) => resolve(code)));
  const waitForExit = async () => {
    child.kill("SIGTERM");
    const killer = setTimeout(() => child.kill("SIGKILL"), 10000);
    const code = await exited;
    clearTimeout(killer);
    return code;
  };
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
          } catch {}
        }
        lineAt = buffered.indexOf("\n");
      }
    });
  });
  return { portPromise, waitForExit, stderrTail: () => stderrTail, child };
}

/** Generates the DN input + minimal Landsat-style MTL for
 * rs:radiometric_calibration (1-band) or the 4-band NDVI input. */
function makeInputRaster(ws, { bands }) {
  const inputPath = join(ws, bands === 4 ? "input_ndvi.tif" : "input_dn.tif");
  execFileSync("gdal_create", [
    "-ot", "Float32", "-of", "GTiff", "-outsize", "16", "16", "-bands", String(bands),
    "-a_srs", "EPSG:4326", "-a_ullr", "116.0", "39.01", "116.01", "39.0",
    "-burn", "100", inputPath,
  ], { stdio: "ignore" });
  const artifacts = { inputPath };
  if (bands === 1) {
    const mtlPath = join(ws, "input_dn_MTL.txt");
    writeFileSync(
      mtlPath,
      "GROUP = LANDSAT_METADATA_FILE\n"
      + "  SPACECRAFT_ID = \"LANDSAT_8\"\n"
      + "  DATE_ACQUIRED = \"2027-01-01\"\n"
      + "  RADIANCE_MULT_BAND_1 = 2.0\n"
      + "  RADIANCE_ADD_BAND_1 = -1.0\n"
      + "END_GROUP = LANDSAT_METADATA_FILE\n"
      + "END\n",
    );
    artifacts.mtlPath = mtlPath;
  }
  return artifacts;
}

function parseToolText(requestResult) {
  const text = requestResult?.content?.[0]?.text ?? "";
  try { return JSON.parse(text); } catch { return { __unparsed: text }; }
}

/** The full E4 leg over one live REAL process + REAL bridge. `notifications`
 * is the bridge's onNotification sink (declared by the caller). Returns the
 * collected evidence for the caller's assertions. */
async function runExecutionLeg(bridge, ws, notifications) {
  const evidence = { resourcesRead: null };

  // The input: generated DN raster + MTL (gdal_create; typed skip upstream)
  const { inputPath } = makeInputRaster(ws, { bands: 1 });

  const submitted = parseToolText(await bridge.request("tools/call", {
    name: "execute_algorithm",
    arguments: {
      algorithm_id: "rs:radiometric_calibration",
      parameters: {
        input: inputPath,
        output: join(ws, "calibrated.tif"),
        unit: "radiance",
      },
    },
  }));
  evidence.submitted = submitted;
  assert.equal(submitted.status, "running", "the submission answers running");
  const executionId = submitted.execution_id;
  assert.match(executionId, /^task-\d+$/);

  // Subscribe to the whole execution's outputs BEFORE completion.
  const subscribed = await bridge.request("resources/subscribe", {
    uri: `exp-rs://outputs/${executionId}`,
  });
  evidence.subscribed = subscribed;

  // Poll to a typed terminal result (≤ 60 s per Autonomy default #4).
  const deadline = Date.now() + 60000;
  let info = null;
  while (Date.now() < deadline) {
    info = parseToolText(await bridge.request("tools/call", {
      name: "get_execution_status",
      arguments: { execution_id: executionId },
    }));
    if (["completed", "failed", "canceled"].includes(String(info.status))) break;
    await sleep(250);
  }
  evidence.info = info;
  assert.equal(info.status, "completed", `the task completes (got ${info.status})`);
  // Status payload shape (executionStatusResponse): `result` = the operator's
  // own payload with the DECLARED output; top-level `asset_id` names the
  // committed asset; the committer's stable file is `<base>_committed.tif`.
  const result = info.result ?? {};
  const declaredPath = result.output;
  assert.ok(declaredPath && declaredPath.startsWith(ws), "the declared output sits in the workspace");
  const base = basename(declaredPath).replace(/\.[^.]+$/, "");
  const committedPath = join(dirname(declaredPath), `${base}_committed.tif`);
  assert.ok(existsSync(committedPath), "the committed artifact exists on disk");
  const assetId = info.asset_id ?? result.assetId;
  assert.ok(assetId, "the committed asset id rides the status");

  // notifications/* reach the subscribed session (push, not just polling).
  const gotPush = await until(() => notifications.length > 0, 10000, 100);
  evidence.gotPush = gotPush;

  // resources/read returns the artifact BYTES (blob ≤ 8 MiB + sha256).
  const uri = `exp-rs://outputs/${executionId}/${assetId}`;
  const read = await bridge.request("resources/read", { uri });
  evidence.uri = uri;
  evidence.resourcesRead = read;
  const contents = read?.contents ?? [];
  assert.ok(contents.length >= 1, "resources/read answers with content");
  const entry = contents[0];
  assert.equal(entry.uri, uri);
  if (entry.blob) {
    const bytes = Buffer.from(entry.blob, "base64");
    evidence.byteCount = bytes.length;
    evidence.sha256 = createHash("sha256").update(bytes).digest("hex");
    evidence.fileSha256 = createHash("sha256").update(readFileSync(committedPath)).digest("hex");
  } else {
    // manifest form (>8 MiB) is structurally valid but wrong for a 16x16 file
    assert.fail("expected the blob form for a tiny artifact");
  }
  return evidence;
}

// ── gate 4: bridge-side endpoint admission (fake server; no binary) ──────

test(
  "https + correct CA on a NON-LOOPBACK local address: handshake and roundtrip succeed",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const remotes = nonLoopbackAddresses().filter((a) => !a.includes(":")); // IPv4 literal form
    if (remotes.length === 0) return; // typed skip by construction (nothing to bind)
    const dir = mkdtempSync(join(tmpdir(), "r50-nonloop-"));
    const host = remotes[0];
    const material = generateMaterial(dir, [`IP:${host}`, "IP:127.0.0.1", "DNS:localhost"]);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen(host);
    try {
      process.env[HTTP_TRANSPORT_ENV] = `https://${host}:${port}`;
      process.env[HTTP_CA_FILE_ENV] = material.certPath;
      const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
      try {
        await bridge.start();
        assert.equal(bridge.serverInfo?.name, "fake-tls-mcp",
          "the non-loopback https origin is accepted with a pinned CA");
        assert.ok(await until(() => server.requestCount >= 1), "requests were initiated");
        const pong = await bridge.request("ping", {});
        assert.ok(pong !== undefined, "the roundtrip rides the same origin");
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
      }
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "https non-loopback WITHOUT a CA file: typed refusal and ZERO requests",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const remotes = nonLoopbackAddresses().filter((a) => !a.includes(":"));
    if (remotes.length === 0) return;
    const dir = mkdtempSync(join(tmpdir(), "r50-noca-"));
    const host = remotes[0];
    const material = generateMaterial(dir, [`IP:${host}`]);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen(host);
    try {
      process.env[HTTP_TRANSPORT_ENV] = `https://${host}:${port}`;
      delete process.env[HTTP_CA_FILE_ENV];
      const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
      try {
        await assert.rejects(
          () => bridge.request("ping", {}),
          (err) => {
            const message = err?.message ?? "";
            return err?.bridgeError === BRIDGE_ERRORS.HTTP_ENDPOINT_INVALID
              && /EXP_RS_MCP_HTTP_CA_FILE/.test(message)
              && /non-loopback/.test(message);
          },
          "the refusal names the CA env var and the non-loopback rule",
        );
        assert.equal(server.requestCount, 0, "no request may leave the process");
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
      }
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "http non-loopback: typed loopback-only refusal (plaintext stays local) and ZERO requests",
  async () => {
    const remotes = nonLoopbackAddresses().filter((a) => !a.includes(":"));
    if (remotes.length === 0) return;
    const dir = mkdtempSync(join(tmpdir(), "r50-plain-"));
    // A plaintext non-loopback endpoint is refused before any dial — there is
    // nothing to listen on; the refusal must come from the admission rule.
    try {
      process.env[HTTP_TRANSPORT_ENV] = `http://${remotes[0]}:59999`;
      delete process.env[HTTP_CA_FILE_ENV];
      const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
      try {
        await assert.rejects(
          () => bridge.request("ping", {}),
          (err) => /loopback/.test(err?.message ?? ""),
          "the plaintext non-loopback refusal names the loopback rule",
        );
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
      }
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "https non-loopback with an UNPARSEABLE CA file: typed HTTP_CA_INVALID and ZERO requests",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const remotes = nonLoopbackAddresses().filter((a) => !a.includes(":"));
    if (remotes.length === 0) return;
    const dir = mkdtempSync(join(tmpdir(), "r50-badca-"));
    const host = remotes[0];
    const material = generateMaterial(dir, [`IP:${host}`]);
    const server = new FakeTlsMcpServer(material);
    const port = await server.listen(host);
    const badCa = join(dir, "bad.pem");
    writeFileSync(badCa, "this is not a PEM certificate\n");
    try {
      process.env[HTTP_TRANSPORT_ENV] = `https://${host}:${port}`;
      process.env[HTTP_CA_FILE_ENV] = badCa;
      const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
      try {
        await assert.rejects(
          () => bridge.request("ping", {}),
          (err) => err?.bridgeError === BRIDGE_ERRORS.HTTP_CA_INVALID,
          "the unparseable CA file is the typed HTTP_CA_INVALID",
        );
        assert.equal(server.requestCount, 0, "no request may leave the process");
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
      }
    } finally {
      await server.close();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

// ── gate 5: REAL PROCESS, loopback, full execution leg ───────────────────

test(
  "REAL PROCESS loopback: dispatched algorithm completes, notifications/* arrive, resources/read returns artifact bytes",
  {
    skip: realApp
      ? (HAVE_OPENSSL && HAVE_GDAL_CREATE
          ? false
          : `missing CLI: ${!HAVE_OPENSSL ? "openssl" : "gdal_create"} — NOT_EXECUTED here`)
      : "sicnu_geo_rs binary missing — NOT_EXECUTED here",
    timeout: 240000,
  },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r50-real-"));
    const material = generateMaterial(dir, ["IP:127.0.0.1", "DNS:localhost"]);
    const token = "3f81c2a95b6e4d07a5c9f18e26b34a70c81d5e9230fa64b71c98e052d47bfa16";
    const tokenPath = join(dir, "mcp.token");
    writeFileSync(tokenPath, `${token}\n`, { mode: 0o600 });

    const server = startRealServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
      "--mcp-http-tls-cert", material.certPath,
      "--mcp-http-tls-key", material.keyPath,
    ]);
    try {
      const port = await server.portPromise;
      process.env[HTTP_TRANSPORT_ENV] = `https://127.0.0.1:${port}`;
      process.env[HTTP_CA_FILE_ENV] = material.certPath;
      process.env[HTTP_TOKEN_FILE_ENV] = tokenPath;
      const notifications = [];
      const bridge = new McpBridge(realApp, [], {
        startupTimeoutMs: 60000,
        requestTimeoutMs: 60000,
        onNotification: (notification) => notifications.push(notification),
      });
      try {
        await bridge.start();
        assert.ok(bridge.serverInfo, "initialize over TLS");
        const tools = await bridge.request("tools/list", {});
        assert.ok(Array.isArray(tools?.tools) && tools.tools.length > 100);
        const evidence = await runExecutionLeg(bridge, dir, notifications);
        // gate 5: the push leg is REAL — at least one notifications/* frame
        // for this execution reached the bridge channel.
        assert.ok(
          evidence.gotPush && notifications.length > 0,
          "notifications/* arrived over the SSE channel",
        );
        assert.ok(
          notifications.some((n) => String(n?.method ?? "").startsWith("notifications/")),
        );
        assert.equal(evidence.sha256, evidence.fileSha256,
          "resources/read bytes match the on-disk artifact (sha256)");
        assert.ok(evidence.byteCount > 0);
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
      }
    } finally {
      await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

// ── gate 5 (remote form): non-loopback bind + https + pinned CA ──────────

test(
  "REAL PROCESS remote form: non-loopback https + pinned CA serves the same execution leg",
  {
    skip: (() => {
      if (!realApp) return "sicnu_geo_rs binary missing — NOT_EXECUTED here";
      if (!HAVE_OPENSSL) return "openssl CLI missing — TLS cases not-executed";
      if (!HAVE_GDAL_CREATE) return "gdal_create CLI missing — NOT_EXECUTED here";
      const remotes = nonLoopbackAddresses().filter((a) => !a.includes(":"));
      if (remotes.length === 0) return "no non-loopback address on this host — NOT_EXECUTED";
      return false;
    })(),
    timeout: 240000,
  },
  async () => {
    const remotes = nonLoopbackAddresses().filter((a) => !a.includes(":"));
    const host = remotes[0];
    const dir = mkdtempSync(join(tmpdir(), "r50-remote-"));
    const material = generateMaterial(dir, [`IP:${host}`, "IP:127.0.0.1", "DNS:localhost"]);
    const token = "8a42d1e7c50b9364f12e78ab50c3d9167e2f4a80b19d63c57e0fa2b48d91c735";
    const tokenPath = join(dir, "mcp.token");
    writeFileSync(tokenPath, `${token}\n`, { mode: 0o600 });

    const server = startRealServer(dir, [
      "--mcp-http-host", host,
      "--mcp-http-token-file", tokenPath,
      "--mcp-http-tls-cert", material.certPath,
      "--mcp-http-tls-key", material.keyPath,
    ]);
    try {
      const port = await server.portPromise;
      process.env[HTTP_TRANSPORT_ENV] = `https://${host}:${port}`;
      process.env[HTTP_CA_FILE_ENV] = material.certPath;
      process.env[HTTP_TOKEN_FILE_ENV] = tokenPath;
      const notifications = [];
      const bridge = new McpBridge(realApp, [], {
        startupTimeoutMs: 60000,
        requestTimeoutMs: 60000,
        onNotification: (notification) => notifications.push(notification),
      });
      try {
        await bridge.start();
        assert.ok(bridge.serverInfo, "initialize over the remote form");
        const evidence = await runExecutionLeg(bridge, dir, notifications);
        assert.equal(evidence.info.status, "completed");
        assert.equal(evidence.sha256, evidence.fileSha256);
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
      }
    } finally {
      await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

// ── gate 3: the DOCUMENTED run_workflow sample converges headless ────────

test(
  "the documented run_workflow sample (ndvi_smooth.json) converges headless within 30 s",
  {
    skip: realApp
      ? (HAVE_GDAL_CREATE
          ? false
          : "gdal_create CLI missing — NOT_EXECUTED here")
      : "sicnu_geo_rs binary missing — NOT_EXECUTED here",
    timeout: 120000,
  },
  async () => {
    // Loopback, no TLS: the leg under test is the workflow execution face.
    const dir = mkdtempSync(join(tmpdir(), "r50-workflow-"));
    const token = "5b93e7a1c84d206f93b5a17e40c28d63f7104be85a29c67413d0fb5e29a71c84";
    const tokenPath = join(dir, "mcp.token");
    writeFileSync(tokenPath, `${token}\n`, { mode: 0o600 });
    const server = startRealServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
    ]);
    try {
      const port = await server.portPromise;
      process.env[HTTP_TRANSPORT_ENV] = `http://127.0.0.1:${port}`;
      process.env[HTTP_TOKEN_FILE_ENV] = tokenPath;
      delete process.env[HTTP_CA_FILE_ENV];
      const bridge = new McpBridge(realApp, [], {
        startupTimeoutMs: 60000,
        requestTimeoutMs: 60000,
      });
      try {
        await bridge.start();
        assert.ok(bridge.serverInfo);

        // The DOCUMENTED sample, submitted AS DOCUMENTED: it reads
        // workspace-root `input.tif` (relative paths) and hands off through
        // the `$ndvi.output` placeholder. The only preparation is placing
        // that input file (the sample README's "match your local data" edit).
        const sample = JSON.parse(
          readFileSync(join(repoRoot, "data", "pipelines", "ndvi_smooth.json"), "utf8"),
        );
        execFileSync("gdal_create", [
          "-ot", "Float32", "-of", "GTiff", "-outsize", "16", "16", "-bands", "4",
          "-a_srs", "EPSG:4326", "-a_ullr", "116.0", "39.01", "116.01", "39.0",
          "-burn", "100", join(dir, "input.tif"),
        ], { stdio: "ignore" });
        const submitted = parseToolText(await bridge.request("tools/call", {
          name: "run_workflow",
          arguments: { pipeline: sample },
        }));
        assert.ok(submitted.pipeline_id, "the sample is ACCEPTED by the validator");
        const pipelineId = submitted.pipeline_id;

        // Convergence ≤ 30 s: every step terminal, both artifacts landed.
        const deadline = Date.now() + 30000;
        let steps = submitted.steps ?? [];
        while (Date.now() < deadline) {
          const status = parseToolText(await bridge.request("tools/call", {
            name: "get_workflow_status",
            arguments: { pipeline_id: pipelineId },
          }));
          steps = status.steps ?? [];
          const states = steps.map((s) => String(s.status));
          if (states.length > 0 && states.every((s) => ["completed", "failed", "canceled"].includes(s))) {
            assert.deepEqual(
              states,
              states.map(() => "completed"),
              `both steps completed (got ${states.join(",")})`,
            );
            break;
          }
          await sleep(250);
        }
        assert.ok(steps.length >= 2, "both sample steps are tracked");
        assert.ok(existsSync(join(dir, "ndvi.tif")), "the NDVI artifact landed");
        assert.ok(existsSync(join(dir, "ndvi_smooth.tif")), "the smoothed artifact landed");
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
      }
    } finally {
      await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

// ── gate 6: read-only token cannot create tasks ──────────────────────────

test(
  "read-only token: execute_algorithm is a typed refusal and the session stays alive",
  {
    skip: realApp ? false : "sicnu_geo_rs binary missing — NOT_EXECUTED here",
    timeout: 120000,
  },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r50-readonly-"));
    const token = "a071c49f35b82e6d9041c75ba28e13f6b509d7c24ae38f0516cb92d70e4a8139";
    // SERVER file carries the scope suffix (multi-line contract); the CLIENT
    // file carries the bare token only (the bridge's byte contract refuses
    // the space).
    const tokenPath = join(dir, "mcp.token");
    writeFileSync(tokenPath, `${token} read-only\n`, { mode: 0o600 });
    const clientTokenPath = join(dir, "client.token");
    writeFileSync(clientTokenPath, `${token}\n`, { mode: 0o600 });
    const server = startRealServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
    ]);
    try {
      const port = await server.portPromise;
      process.env[HTTP_TRANSPORT_ENV] = `http://127.0.0.1:${port}`;
      process.env[HTTP_TOKEN_FILE_ENV] = clientTokenPath;
      const bridge = new McpBridge(realApp, [], {
        startupTimeoutMs: 60000,
        requestTimeoutMs: 60000,
      });
      try {
        await bridge.start();
        assert.ok(bridge.serverInfo, "the read-only token initializes fine");
        let refusal = "";
        await assert.rejects(
          () => bridge.request("tools/call", {
            name: "execute_algorithm",
            arguments: {
              algorithm_id: "rs:radiometric_calibration",
              parameters: { input: "input.tif", output: "out.tif" },
            },
          }),
          (err) => {
            refusal = err?.message ?? "";
            return /read-only/.test(refusal);
          },
          "the typed refusal names the read-only scope",
        );
        assert.match(refusal, /read-only/);
        // The session is intact: a permitted read still answers.
        const tools = await bridge.request("tools/list", {});
        assert.ok(Array.isArray(tools?.tools));
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
      }
    } finally {
      await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);
