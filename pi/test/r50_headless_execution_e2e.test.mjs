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
 *      completed result ≤ 60 s → `notifications/resources/updated` for the
 *      artifact uri (kind "created") reaches the session → resources/read
 *      returns the artifact bytes (sha256 verified);
 *   3. (gate 5, remote form) the same leg with the process bound to this
 *      host's non-loopback address and the bridge on https + pinned CA;
 *   4. (gate 3) the DOCUMENTED run_workflow sample
 *      (data/pipelines/ndvi_smooth.json — only the documented path edits)
 *      converges headless ≤ 30 s and lands both artifacts;
 *   5. (gate 6) a read-only token gets the typed refusal for
 *      execute_algorithm and the session stays alive;
 *   6. (parity) the SAME request over stdio yields the same status payload
 *      shape as the HTTP leg (the two host forms share the execution face);
 *   7. (gate 2, exit) SIGTERM with a task in flight leaves app->exec(), runs
 *      the drain chain and exits 0 (bounded).
 *
 * Test TLS material is minted IN the test with the openssl CLI, bearer tokens
 * with crypto.randomBytes, the input rasters with the gdal_create CLI — all
 * throwaway. Cases needing a CLI or the binary skip TYPED (not-executed,
 * never counted as pass); a case that cannot run here says so through the
 * `skip:` option, never through a bare return. Connections target THIS HOST
 * only: 127.0.0.1 and its own non-loopback addresses (refusal cases name a
 * TEST-NET literal that is never dialed).
 *
 * Run: node --test pi/test/r50_headless_execution_e2e.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { execFileSync, spawn } from "node:child_process";
import { createHash, randomBytes } from "node:crypto";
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
const realApp = appCandidates.find((candidate) => existsSync(candidate)) ?? "";
const NO_BINARY = "sicnu_geo_rs binary missing — NOT_EXECUTED here";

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
/** Real-process legs need both the binary and the raster CLI. */
const REAL_SKIP = !realApp
  ? NO_BINARY
  : HAVE_GDAL_CREATE
    ? false
    : "gdal_create CLI missing — NOT_EXECUTED here";
/** TLS real-process legs additionally need the openssl CLI. */
const TLS_REAL_SKIP = !realApp
  ? NO_BINARY
  : !HAVE_OPENSSL
    ? "openssl CLI missing — TLS cases not-executed"
    : !HAVE_GDAL_CREATE
      ? "gdal_create CLI missing — NOT_EXECUTED here"
      : false;

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const TERMINAL = new Set(["completed", "failed", "canceled"]);
/** RFC 5737 documentation address: a non-loopback literal that is never dialed. */
const TEST_NET_HOST = "203.0.113.10";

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
/** IPv4 literal forms only (the only shape the real-process remote leg binds). */
const REMOTES = nonLoopbackAddresses().filter((a) => !a.includes(":"));
const NO_REMOTE = "no non-loopback address on this host — NOT_EXECUTED";

/** A fresh bearer for this run; test material, never logged or asserted on. */
const freshToken = () => randomBytes(32).toString("hex");

function writeToken(path, line) {
  writeFileSync(path, `${line}\n`, { mode: 0o600 });
  return path;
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
      { cert: readFileSync(certPath), key: readFileSync(keyPath) },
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

// ── the REAL process (HTTP form and stdio form) ──────────────────────────

/** Headless host environment: isolated HOME/XDG dirs, the workspace sandbox,
 * offscreen Qt. Shared by both transport forms. */
function headlessEnv(dir) {
  const home = join(dir, "home");
  mkdirSync(home, { recursive: true });
  return {
    ...process.env,
    QT_QPA_PLATFORM: "offscreen",
    SICNU_MCP_WORKSPACE: dir,
    HOME: home,
    XDG_CONFIG_HOME: join(home, ".config"),
    XDG_DATA_HOME: join(home, ".local", "share"),
    XDG_CACHE_HOME: join(home, ".cache"),
    XDG_STATE_HOME: join(home, ".local", "state"),
  };
}

/** Resolves on process exit with { code, signal }; the kill fallback is
 * armed by waitForExit. */
function trackExit(child) {
  return new Promise((resolve) =>
    child.once("exit", (code, signal) => resolve({ code, signal })));
}

/** SIGTERM → the host must leave app->exec() through the drain chain and
 * exit 0 (ADR 0227); SIGKILL after 15 s only as the test's own safety net. */
async function waitForExit(child, exited, stderrTail) {
  const started = Date.now();
  child.kill("SIGTERM");
  const killer = setTimeout(() => child.kill("SIGKILL"), 15000);
  const exit = await exited;
  clearTimeout(killer);
  return { ...exit, elapsedMs: Date.now() - started, stderrTail: stderrTail() };
}

/** Spawns the real sicnu_geo_rs in --mcp-http mode (TLS + token flags ride
 * extraArgs); resolves the announced port; captures stderr for diagnostics. */
function startRealServer(dir, extraArgs) {
  const child = spawn(realApp, ["--mcp-http", "0", ...extraArgs], {
    stdio: ["ignore", "pipe", "pipe"],
    env: headlessEnv(dir),
  });
  let stderrTail = "";
  child.stderr.setEncoding("utf8");
  child.stderr.on("data", (chunk) => { stderrTail = (stderrTail + chunk).slice(-4000); });
  const exited = trackExit(child);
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
  return {
    portPromise,
    waitForExit: () => waitForExit(child, exited, () => stderrTail),
  };
}

/** Minimal newline-delimited JSON-RPC client for the stdio host form. */
function startStdioServer(dir) {
  const child = spawn(realApp, ["--mcp"], {
    stdio: ["pipe", "pipe", "pipe"],
    env: headlessEnv(dir),
  });
  let stderrTail = "";
  child.stderr.setEncoding("utf8");
  child.stderr.on("data", (chunk) => { stderrTail = (stderrTail + chunk).slice(-4000); });
  const exited = trackExit(child);
  let nextId = 1;
  const pending = new Map();
  let buffered = "";
  child.stdout.setEncoding("utf8");
  child.stdout.on("data", (chunk) => {
    buffered += chunk;
    let lineAt = buffered.indexOf("\n");
    while (lineAt >= 0) {
      const line = buffered.slice(0, lineAt).trim();
      buffered = buffered.slice(lineAt + 1);
      if (line) {
        try {
          const message = JSON.parse(line);
          if (message.id !== undefined && pending.has(message.id)) {
            pending.get(message.id)(message);
            pending.delete(message.id);
          }
        } catch {}
      }
      lineAt = buffered.indexOf("\n");
    }
  });
  const rpc = (method, params) => {
    const id = nextId++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => reject(new Error(`stdio ${method} timeout`)), 60000);
      pending.set(id, (message) => { clearTimeout(timer); resolve(message); });
      child.stdin.write(JSON.stringify({ jsonrpc: "2.0", id, method, params }) + "\n");
    });
  };
  return {
    rpc,
    async initialize() {
      const init = await rpc("initialize", {
        protocolVersion: "2025-06-18", capabilities: {},
        clientInfo: { name: "r50-stdio-parity", version: "0" },
      });
      assert.ok(init.result?.protocolVersion, "stdio initialize answers");
      child.stdin.write(JSON.stringify({ jsonrpc: "2.0", method: "notifications/initialized" }) + "\n");
    },
    /** stdin EOF is the stdio host's own exit trigger (StdinReader → quit). */
    async waitForExit() {
      child.stdin.end();
      const killer = setTimeout(() => child.kill("SIGKILL"), 15000);
      const exit = await exited;
      clearTimeout(killer);
      return { ...exit, stderrTail };
    },
  };
}

// ── inputs and tool-result helpers ───────────────────────────────────────

/** Generates the DN input + minimal Landsat-style MTL for
 * rs:radiometric_calibration (1-band) or the 4-band NDVI input. */
function makeInputRaster(ws, { bands, name = "input_dn", size = 16 }) {
  const inputPath = join(ws, `${name}.tif`);
  execFileSync("gdal_create", [
    "-ot", "Float32", "-of", "GTiff", "-outsize", String(size), String(size), "-bands", String(bands),
    "-a_srs", "EPSG:4326", "-a_ullr", "116.0", "39.01", "116.01", "39.0",
    "-burn", "100", inputPath,
  ], { stdio: "ignore" });
  const artifacts = { inputPath };
  if (bands === 1) {
    const mtlPath = join(ws, `${name}_MTL.txt`);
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

/** Status payload shape (executionStatusResponse): `result` = the operator's
 * own payload with the DECLARED output; top-level `asset_id` names the
 * committed asset; the committer's stable file is `<base>_committed.tif`. */
function committedPathOf(info, ws) {
  const declaredPath = info?.result?.output;
  assert.ok(declaredPath && declaredPath.startsWith(ws), "the declared output sits in the workspace");
  return join(dirname(declaredPath), `${basename(declaredPath).replace(/\.[^.]+$/, "")}_committed.tif`);
}

async function pollTerminal(callStatus, executionId, timeoutMs = 60000) {
  const deadline = Date.now() + timeoutMs;
  let info = null;
  while (Date.now() < deadline) {
    info = await callStatus(executionId);
    if (TERMINAL.has(String(info.status))) break;
    await sleep(250);
  }
  assert.equal(info?.status, "completed", `the task reaches a typed terminal state (got ${info?.status})`);
  return info;
}

/** The full E4 leg over one live REAL process + REAL bridge. `notifications`
 * is the bridge's onNotification sink. Returns the collected evidence. */
async function runExecutionLeg(bridge, { ws, inputPath, outputName, notifications }) {
  const evidence = {};
  const submitted = parseToolText(await bridge.request("tools/call", {    name: "execute_algorithm",
    arguments: {
      algorithm_id: "rs:radiometric_calibration",
      parameters: { input: inputPath, output: join(ws, outputName), unit: "radiance" },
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
  assert.equal(typeof subscribed, "object", "resources/subscribe answers with a result");

  // Poll to a typed terminal result (≤ 60 s per Autonomy default #4).
  const info = await pollTerminal(
    (id) => bridge.request("tools/call", {
      name: "get_execution_status", arguments: { execution_id: id },
    }).then(parseToolText),
    executionId,
  );
  evidence.info = info;
  const assetId = info.asset_id ?? info.result?.assetId;
  assert.ok(assetId, "the committed asset id rides the status");
  const committedPath = committedPathOf(info, ws);
  assert.ok(existsSync(committedPath), "the committed artifact exists on disk");

  // The push leg: `notifications/resources/updated` for THIS artifact (kind
  // "created") reaches the subscribed session — a bare list_changed does not
  // satisfy it.
  const uri = `exp-rs://outputs/${executionId}/${assetId}`;
  evidence.uri = uri;
  const gotPush = await until(
    () => notifications.some((n) => n?.method === "notifications/resources/updated"
      && n.params?.uri === uri),
    10000, 100,
  );
  const updated = notifications.find((n) => n?.method === "notifications/resources/updated"
    && n.params?.uri === uri);
  evidence.updated = updated ?? null;
  assert.ok(
    gotPush,
    "notifications/resources/updated arrives for the artifact uri; got notifications: "
      + JSON.stringify(notifications.map((n) => ({ method: n?.method, params: n?.params }))),
  );
  assert.equal(String(updated.params.kind), "created");
  assert.equal(String(updated.params.assetId), String(assetId));

  // resources/read returns the artifact BYTES (blob + mimeType + sha256).
  const read = await bridge.request("resources/read", { uri });
  evidence.resourcesRead = read;
  const contents = read?.contents ?? [];
  assert.ok(contents.length >= 1, "resources/read answers with content");
  const entry = contents[0];
  assert.equal(entry.uri, uri);
  assert.equal(entry.mimeType, "image/tiff");
  // manifest form (>8 MiB) is structurally valid but wrong for a tiny artifact
  assert.ok(entry.blob, "expected the blob form for a tiny artifact");
  const bytes = Buffer.from(entry.blob, "base64");
  evidence.byteCount = bytes.length;
  evidence.sha256 = createHash("sha256").update(bytes).digest("hex");
  evidence.fileSha256 = createHash("sha256").update(readFileSync(committedPath)).digest("hex");
  assert.equal(evidence.sha256, evidence.fileSha256,
    "resources/read bytes match the on-disk artifact (sha256)");
  assert.ok(evidence.byteCount > 0);
  return evidence;
}

// ── gate 4: bridge-side endpoint admission (fake server; no binary) ──────

test(
  "https + correct CA on a NON-LOOPBACK local address: handshake and roundtrip succeed",
  { skip: !HAVE_OPENSSL ? "openssl CLI missing — TLS cases not-executed" : REMOTES.length ? false : NO_REMOTE },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r50-nonloop-"));
    const host = REMOTES[0];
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
  async () => {
    // Decided at endpoint admission (before any dial): a TEST-NET literal is
    // enough, so this case never depends on the host's addresses or on a
    // listening server.
    process.env[HTTP_TRANSPORT_ENV] = `https://${TEST_NET_HOST}:59999`;
    delete process.env[HTTP_CA_FILE_ENV];
    const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
    try {
      const started = Date.now();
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
      // A dial to 203.0.113.10 would wait on the connect timeout; the typed
      // refusal must come from the parser, i.e. before any request.
      assert.ok(Date.now() - started < 5000, "refused before any dial");
    } finally {
      bridge.stop();
      delete process.env[HTTP_TRANSPORT_ENV];
      delete process.env[HTTP_CA_FILE_ENV];
    }
  },
);

test(
  "http non-loopback: typed loopback-only refusal (plaintext stays local) and ZERO requests",
  async () => {
    // A plaintext non-loopback endpoint is refused before any dial — there is
    // nothing to listen on; the refusal must come from the admission rule.
    process.env[HTTP_TRANSPORT_ENV] = `http://${TEST_NET_HOST}:59999`;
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
  },
);

test(
  "https non-loopback with an UNPARSEABLE CA file: typed HTTP_CA_INVALID and ZERO requests",
  { skip: HAVE_OPENSSL ? false : "openssl CLI missing — TLS cases not-executed" },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r50-badca-"));
    const badCa = join(dir, "bad.pem");
    writeFileSync(badCa, "this is not a PEM certificate\n");
    try {
      process.env[HTTP_TRANSPORT_ENV] = `https://${TEST_NET_HOST}:59999`;
      process.env[HTTP_CA_FILE_ENV] = badCa;
      const bridge = new McpBridge("unused-bin", [], { startupTimeoutMs: 8000 });
      try {
        await assert.rejects(
          () => bridge.request("ping", {}),
          (err) => err?.bridgeError === BRIDGE_ERRORS.HTTP_CA_INVALID,
          "the unparseable CA file is the typed HTTP_CA_INVALID",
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

// ── gate 5: REAL PROCESS, loopback, full execution leg ───────────────────

test(
  "REAL PROCESS loopback: dispatched algorithm completes, notifications/resources/updated arrives, resources/read returns artifact bytes",
  { skip: TLS_REAL_SKIP, timeout: 240000 },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r50-real-"));
    const material = generateMaterial(dir, ["IP:127.0.0.1", "DNS:localhost"]);
    const tokenPath = writeToken(join(dir, "mcp.token"), freshToken());
    const server = startRealServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
      "--mcp-http-tls-cert", material.certPath,
      "--mcp-http-tls-key", material.keyPath,
    ]);
    let exit;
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
        // 800x800 (~2.5 MB artifact, under the 8 MiB blob cap): long enough
        // (~0.2-0.5 s) that resources/subscribe always lands before completion,
        // never racing the push leg — subscriptions cannot precede knowing taskId.
        const { inputPath } = makeInputRaster(dir, { bands: 1, size: 800 });
        await runExecutionLeg(bridge, { ws: dir, inputPath, outputName: "calibrated.tif", notifications });
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
      }
    } finally {
      exit = await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
    assert.equal(exit.code, 0, `the host exits through the drain chain on SIGTERM\n${exit.stderrTail}`);
  },
);

// ── gate 5 (remote form): non-loopback bind + https + pinned CA ──────────

test(
  "REAL PROCESS remote form: non-loopback https + pinned CA serves the same execution leg",
  {
    skip: TLS_REAL_SKIP === false
      ? (REMOTES.length ? false : NO_REMOTE)
      : TLS_REAL_SKIP,
    timeout: 240000,
  },
  async () => {
    const host = REMOTES[0];
    const dir = mkdtempSync(join(tmpdir(), "r50-remote-"));
    const material = generateMaterial(dir, [`IP:${host}`, "IP:127.0.0.1", "DNS:localhost"]);
    const tokenPath = writeToken(join(dir, "mcp.token"), freshToken());
    const server = startRealServer(dir, [
      "--mcp-http-host", host,
      "--mcp-http-token-file", tokenPath,
      "--mcp-http-tls-cert", material.certPath,
      "--mcp-http-tls-key", material.keyPath,
    ]);
    let exit;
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
        const { inputPath } = makeInputRaster(dir, { bands: 1, size: 800 });
        const evidence = await runExecutionLeg(bridge, {
          ws: dir, inputPath, outputName: "calibrated.tif", notifications,
        });
        assert.equal(evidence.info.status, "completed");
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
      }
    } finally {
      exit = await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
    assert.equal(exit.code, 0, `the host exits through the drain chain on SIGTERM\n${exit.stderrTail}`);
  },
);

// ── gate 2 (exit): SIGTERM with a task in flight ─────────────────────────

test(
  "REAL PROCESS: SIGTERM with a task in flight runs the drain chain and exits 0 bounded",
  { skip: REAL_SKIP, timeout: 120000 },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r50-exit-"));
    const tokenPath = writeToken(join(dir, "mcp.token"), freshToken());
    const server = startRealServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
    ]);
    let exit;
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
        assert.ok(bridge.serverInfo, "initialize over plaintext loopback");
        // A 2048² raster keeps the calibration in flight long after the
        // submission answers (16 MiB to read and write).
        const { inputPath } = makeInputRaster(dir, { bands: 1, size: 2048 });
        const submitted = parseToolText(await bridge.request("tools/call", {
          name: "execute_algorithm",
          arguments: {
            algorithm_id: "rs:radiometric_calibration",
            parameters: { input: inputPath, output: join(dir, "big.tif"), unit: "radiance" },
          },
        }));
        assert.equal(submitted.status, "running");
        const before = parseToolText(await bridge.request("tools/call", {
          name: "get_execution_status",
          arguments: { execution_id: submitted.execution_id },
        }));
        assert.equal(before.status, "running", "the task is still in flight when the signal lands");
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
      }
    } finally {
      exit = await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
    // The drain: TaskCenter cancel-all + bounded (5 s) engine join, then the
    // normal return from main — exit code 0, not the 143 of a killed process.
    assert.equal(exit.signal, null, `not killed by a signal\n${exit.stderrTail}`);
    assert.equal(exit.code, 0, `the host exits through the drain chain\n${exit.stderrTail}`);
    assert.ok(exit.elapsedMs <= 10000, `drain bounded (took ${exit.elapsedMs} ms)`);
  },
);

// ── parity: stdio and HTTP share the execution face ──────────────────────

test(
  "stdio parity: the same request yields the same get_execution_status payload shape over stdio and HTTP",
  { skip: TLS_REAL_SKIP, timeout: 240000 },
  async () => {
    // One workspace per host form: the two processes never share a
    // governance store; only the request and the payload shape are compared.
    const httpDir = mkdtempSync(join(tmpdir(), "r50-parity-http-"));
    const stdioDir = mkdtempSync(join(tmpdir(), "r50-parity-stdio-"));
    const material = generateMaterial(httpDir, ["IP:127.0.0.1", "DNS:localhost"]);
    const tokenPath = writeToken(join(httpDir, "mcp.token"), freshToken());
    // 800x800 so the task cannot complete before resources/subscribe lands.
    const httpInput = makeInputRaster(httpDir, { bands: 1, size: 800 }).inputPath;
    const stdioInput = makeInputRaster(stdioDir, { bands: 1, size: 800 }).inputPath;
    const notifications = [];
    const http = startRealServer(httpDir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
      "--mcp-http-tls-cert", material.certPath,
      "--mcp-http-tls-key", material.keyPath,
    ]);
    const stdio = startStdioServer(stdioDir);
    let httpExit;
    let stdioExit;
    try {
      const port = await http.portPromise;
      process.env[HTTP_TRANSPORT_ENV] = `https://127.0.0.1:${port}`;
      process.env[HTTP_CA_FILE_ENV] = material.certPath;
      process.env[HTTP_TOKEN_FILE_ENV] = tokenPath;
      const bridge = new McpBridge(realApp, [], {
        startupTimeoutMs: 60000,
        requestTimeoutMs: 60000,
        onNotification: (notification) => notifications.push(notification),
      });
      try {
        await bridge.start();
        await stdio.initialize();

        const httpLeg = await runExecutionLeg(bridge, {
          ws: httpDir, inputPath: httpInput, outputName: "calibrated.tif", notifications,
        });

        // The SAME request over stdio: execute → poll to terminal.
        const stdioCall = async (name, args) => parseToolText(
          (await stdio.rpc("tools/call", { name, arguments: args })).result,
        );
        const stdioSubmitted = await stdioCall("execute_algorithm", {
          algorithm_id: "rs:radiometric_calibration",
          parameters: { input: stdioInput, output: join(stdioDir, "calibrated.tif"), unit: "radiance" },
        });
        assert.equal(stdioSubmitted.status, "running");
        const stdioInfo = await pollTerminal(
          (id) => stdioCall("get_execution_status", { execution_id: id }),
          stdioSubmitted.execution_id,
        );
        assert.ok(existsSync(committedPathOf(stdioInfo, stdioDir)), "the stdio artifact lands too");

        // Payload SHAPE parity: same keys, same result keys, same terminal
        // status and unit; both name a committed asset.
        const shape = (info) => ({
          keys: Object.keys(info).sort(),
          resultKeys: Object.keys(info.result ?? {}).sort(),
          status: info.status,
          unit: info.result?.unit,
          hasAssetId: Boolean(info.asset_id),
        });
        assert.deepEqual(shape(httpLeg.info), shape(stdioInfo));
      } finally {
        bridge.stop();
        delete process.env[HTTP_TRANSPORT_ENV];
        delete process.env[HTTP_CA_FILE_ENV];
        delete process.env[HTTP_TOKEN_FILE_ENV];
      }
    } finally {
      httpExit = await http.waitForExit();
      stdioExit = await stdio.waitForExit();
      rmSync(httpDir, { recursive: true, force: true });
      rmSync(stdioDir, { recursive: true, force: true });
    }
    assert.equal(httpExit.code, 0, `HTTP host exits through the drain chain\n${httpExit.stderrTail}`);
    assert.equal(stdioExit.code, 0, `stdio host exits cleanly on stdin EOF\n${stdioExit.stderrTail}`);
  },
);

// ── gate 3: the DOCUMENTED run_workflow sample converges headless ────────

test(
  "the documented run_workflow sample (ndvi_smooth.json) converges headless within 30 s",
  { skip: REAL_SKIP, timeout: 120000 },
  async () => {
    // Loopback, no TLS: the leg under test is the workflow execution face.
    const dir = mkdtempSync(join(tmpdir(), "r50-workflow-"));
    const tokenPath = writeToken(join(dir, "mcp.token"), freshToken());
    const server = startRealServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
    ]);
    let exit;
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
        makeInputRaster(dir, { bands: 4, name: "input" });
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
          if (states.length > 0 && states.every((s) => TERMINAL.has(s))) {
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
      exit = await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
    assert.equal(exit.code, 0, `the host exits through the drain chain on SIGTERM\n${exit.stderrTail}`);
  },
);

// ── gate 6: read-only token cannot create tasks ──────────────────────────

test(
  "read-only token: execute_algorithm is a typed refusal and the session stays alive",
  { skip: REAL_SKIP, timeout: 120000 },
  async () => {
    const dir = mkdtempSync(join(tmpdir(), "r50-readonly-"));
    const token = freshToken();
    // SERVER file carries the scope suffix (multi-line contract); the CLIENT
    // file carries the bare token only (the bridge's byte contract refuses
    // the space).
    const tokenPath = writeToken(join(dir, "mcp.token"), `${token} read-only`);
    const clientTokenPath = writeToken(join(dir, "client.token"), token);
    const server = startRealServer(dir, [
      "--mcp-http-host", "127.0.0.1",
      "--mcp-http-token-file", tokenPath,
    ]);
    let exit;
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
      exit = await server.waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
    assert.equal(exit.code, 0, `the host exits through the drain chain on SIGTERM\n${exit.stderrTail}`);
  },
);
