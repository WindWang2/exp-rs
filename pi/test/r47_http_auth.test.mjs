/**
 * R47 — GOAL 04 WP-D (outputs-mcp-http-sessions-auth-202612): the bridge's
 * HTTP transport carries a bearer token. EXP_RS_MCP_HTTP_TOKEN_FILE names a
 * token file; the client reads it once (one trailing newline trimmed, the
 * server-side McpHttpAuth contract) and sends `Authorization: Bearer
 * <token>` on EVERY HTTP request — initialize, notifications, requests and
 * the DELETE on stop. stdio ignores the env var entirely (byte-for-byte
 * unchanged default path).
 *
 * Floors (GOAL gate 6):
 *   1. missing/unreadable token file → typed configuration error naming the
 *      env var, before any request leaves the process;
 *   2. the Authorization header rides initialize, requests and DELETE
 *      (in-process STRICT stub asserting the wire shape, r45-style);
 *   3. a wrong token → the server's 401 surfaces typed (HTTP 401 ...);
 *   4. stdio path: token env set without EXP_RS_MCP_HTTP → ignored, the
 *      stdio spawn works unchanged (no_drift's "one implementation" holds);
 *   5. real entry e2e: `sicnu_geo_rs --mcp-http 0 --mcp-http-token-file
 *      <path>` + the bridge over the REAL C++ server; honestly skipped when
 *      the binary is missing, or when it predates the token entry (the
 *      probe initialize answers 200 unauthenticated — WP C lands that flag
 *      on this very track).
 *
 * Loopback only, per the track envelope — nothing here connects anywhere
 * but 127.0.0.1.
 *
 * Run: node --test pi/test/r47_http_auth.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import {
  chmodSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import {
  BRIDGE_ERRORS,
  HTTP_TOKEN_FILE_ENV,
  HTTP_TRANSPORT_ENV,
  McpBridge,
  parseHttpEndpoint,
  tokenContractViolation,
} from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
const fakeServer = join(here, "fake_mcp_server.mjs");
// Same build-path candidates as r45 — never through EXP_RS_MCP_BIN (across
// suites that variable names stand-ins without an HTTP entry).
const appCandidates = [
  join(repoRoot, ".build", "linux-dev", "sicnu_geo_rs"),
  join(repoRoot, "build-dev", "sicnu_geo_rs"),
  join(repoRoot, "build", "sicnu_geo_rs"),
];
const realApp = appCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";

const JSON_TYPE = { "Content-Type": "application/json" };
const STUB_TOKEN = "r47stubtoken0123456789abcdef";
const REAL_TOKEN = "5f3c9a17b2e84d60af15c8b39e72d4061a9c5e83f702b4d61893ac5f0e72b4d1";

/** Manage both transport envs for one async body, restoring afterwards. */
function withHttpEnvs({ http, token }, fn) {
  const setEnv = (name, value) => {
    if (value === undefined) delete process.env[name];
    else process.env[name] = value;
  };
  setEnv(HTTP_TRANSPORT_ENV, http);
  setEnv(HTTP_TOKEN_FILE_ENV, token);
  return Promise.resolve()
    .then(fn)
    .finally(() => {
      setEnv(HTTP_TRANSPORT_ENV, undefined);
      setEnv(HTTP_TOKEN_FILE_ENV, undefined);
    });
}

/** STRICT stub of the authenticated endpoint contract: any request without
 * exactly `Bearer <STUB_TOKEN>` gets the bridge's uniform 401 envelope
 * (WWW-Authenticate: Bearer, JSON-RPC -32000 "unauthorized"); everything
 * else mirrors McpHttpBridge (single /mcp endpoint, session minted at
 * initialize, notifications → 202, DELETE → 200). The seen.authorization
 * log asserts the exact wire bytes. */
function makeAuthStub() {
  const seen = {
    paths: new Set(),
    authorization: [],
    deleteAuthorization: "",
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
      const auth = String(req.headers.authorization ?? "");
      seen.authorization.push(auth);
      if (req.method === "DELETE") {
        seen.deleteAuthorization = auth;
        res.writeHead(200, JSON_TYPE);
        res.end('{"ok":true}');
        return;
      }
      if (auth !== `Bearer ${STUB_TOKEN}`) {
        res.writeHead(401, { ...JSON_TYPE, "WWW-Authenticate": "Bearer" });
        res.end(
          JSON.stringify({
            jsonrpc: "2.0",
            id: null,
            error: { code: -32000, message: "unauthorized" },
          }),
        );
        return;
      }
      if (req.method !== "POST") {
        res.writeHead(405, { Allow: "POST, GET, DELETE" });
        res.end();
        return;
      }
      const message = JSON.parse(body);
      if (message.method === "initialize") {
        res.writeHead(200, {
          ...JSON_TYPE,
          "Mcp-Session-Id": `stub-session-${"".padEnd(38, "0")}`,
        });
        res.end(
          JSON.stringify({
            jsonrpc: "2.0",
            id: message.id,
            result: {
              protocolVersion: "2024-11-05",
              capabilities: {},
              serverInfo: { name: "r47-stub", version: "0.0.1" },
            },
          }),
        );
        return;
      }
      if (message.id === undefined) {
        res.writeHead(202);
        res.end();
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

test("a missing token file is a typed config error naming the env var, before any request", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r47-absent-"));
  try {
    await withHttpEnvs({ http: "http://127.0.0.1:9", token: join(dir, "absent.hex") }, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      await assert.rejects(
        bridge.start(),
        (err) =>
          err?.bridgeError === BRIDGE_ERRORS.HTTP_ENDPOINT_INVALID &&
          /EXP_RS_MCP_HTTP_TOKEN_FILE/.test(err?.message ?? ""),
      );
      assert.equal(bridge.alive, false);
      bridge.stop();
    });
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

test("the client applies the server's byte contract; a bad token file never reaches fetch (F2)", async () => {
  // The server refuses a token with an interior CR/LF/NUL/non-ASCII byte
  // (McpHttpAuth). The client must refuse it TOO and for its own sake:
  // handing such a value to fetch() throws a TypeError whose message embeds
  // the full `Bearer <secret>`, which would flow into tool errors and
  // stderr. Refusal happens at construction, typed, naming the path only.
  const secret = "f3a9c2e71b4d4e6f8a0b1c2d3e4f5061728394a5b6c7d8e9f0a1b2c3d4e5f60";
  const direct = tokenContractViolation(secret);
  assert.equal(direct, null);
  assert.match(tokenContractViolation("short"), /minimum token length/);
  assert.match(tokenContractViolation(`${secret}\n${secret}`), /non-visible-ASCII/);
  assert.match(tokenContractViolation(`${secret} `), /non-visible-ASCII/);
  assert.match(tokenContractViolation(`${secret.slice(0, 32)}\t${secret.slice(32)}`), /non-visible-ASCII/);
  assert.match(tokenContractViolation(`${secret.slice(0, 32)}\u0000${secret.slice(32)}`), /non-visible-ASCII/);
  assert.match(tokenContractViolation(`${secret.slice(0, 32)}\u00e9${secret.slice(32)}`), /non-visible-ASCII/);

  const dir = mkdtempSync(join(tmpdir(), "r47-badtoken-"));
  const tokenPath = join(dir, "token.hex");
  // a two-line token file: a stray comment line under the secret
  writeFileSync(tokenPath, `${secret}\n# pasted\n`);
  const captured = [];
  const originalError = console.error;
  console.error = (...args) => captured.push(args.map(String).join(" "));
  try {
    await withHttpEnvs({ http: "http://127.0.0.1:9", token: tokenPath }, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      await assert.rejects(
        bridge.start(),
        (err) =>
          err?.bridgeError === BRIDGE_ERRORS.HTTP_ENDPOINT_INVALID &&
          /non-visible-ASCII/.test(err?.message ?? "") &&
          !err.message.includes(secret) &&
          !err.message.includes(secret.slice(0, 16)),
      );
      bridge.stop();
      const thrown = [];
      try {
        await bridge.request("tools/list", {});
      } catch (err) {
        thrown.push(err);
      }
      assert.equal(thrown.length, 1);
      assert.ok(!String(thrown[0]?.message ?? "").includes(secret));
      assert.ok(!String(thrown[0]?.message ?? "").includes(secret.slice(0, 16)));
    });
  } finally {
    console.error = originalError;
    rmSync(dir, { recursive: true, force: true });
  }
  assert.equal(captured.length, 0, "no stderr line on a refused token file");
  for (const line of captured) assert.ok(!line.includes(secret));
});

test("the Authorization header rides initialize, requests and DELETE (exact wire bytes)", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r47-wire-"));
  const tokenPath = join(dir, "token.hex");
  // one trailing newline is part of the file contract — the header must
  // carry the TRIMMED token, so an untrimmed client would fail this test
  writeFileSync(tokenPath, `${STUB_TOKEN}\n`);
  const stub = makeAuthStub();
  const port = await stub.listen();
  try {
    await withHttpEnvs({ http: `http://127.0.0.1:${port}`, token: tokenPath }, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      const tools = await bridge.request("tools/list", {});
      assert.ok(Array.isArray(tools.tools), "tools/list through the token gate");
      assert.ok(bridge.serverInfo, "handshake identity captured");
      bridge.stop(); // DELETE — must carry the token too
      await new Promise((resolve) => setTimeout(resolve, 100));
    });
    const expected = `Bearer ${STUB_TOKEN}`;
    const authorized = stub.seen.authorization.filter((value) => value === expected);
    // initialize + notifications/initialized + tools/list at minimum
    assert.ok(authorized.length >= 3, "every POST carried the exact token header");
    assert.equal(stub.seen.deleteAuthorization, expected, "DELETE carried the exact token header");
    for (const value of stub.seen.authorization) {
      assert.equal(value, expected, "no alternate Authorization shape ever sent");
    }
  } finally {
    await stub.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test("a wrong token surfaces the server's 401 typed (RESTART_FAILED, message carries HTTP 401)", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r47-wrong-"));
  const tokenPath = join(dir, "token.hex");
  writeFileSync(tokenPath, `${"f".repeat(64)}\n`);
  const stub = makeAuthStub();
  const port = await stub.listen();
  try {
    await withHttpEnvs({ http: `http://127.0.0.1:${port}`, token: tokenPath }, async () => {
      const bridge = new McpBridge("no-binary-needed", []);
      await assert.rejects(
        bridge.start(),
        (err) =>
          err?.bridgeError === BRIDGE_ERRORS.RESTART_FAILED && /HTTP 401/.test(err?.message ?? ""),
      );
      bridge.stop();
    });
  } finally {
    await stub.close();
    rmSync(dir, { recursive: true, force: true });
  }
});

test("stdio ignores the token env entirely (default path byte-for-byte unchanged)", async () => {
  const dir = mkdtempSync(join(tmpdir(), "r47-stdio-"));
  const counter = join(dir, "spawns");
  try {
    // the env points at an ABSENT file — stdio must not care (no HTTP
    // endpoint selected, so no token is ever read)
    await withHttpEnvs({ http: undefined, token: join(dir, "absent.hex") }, async () => {
      const bridge = new McpBridge(fakeServer, ["--mcp", counter]);
      const tools = await bridge.request("tools/list", {});
      assert.ok(Array.isArray(tools.tools), "stdio roundtrip with a stray token env");
      assert.equal(readSpawnCount(counter), 1, "exactly one stdio spawn");
      bridge.stop();
    });
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});

function readSpawnCount(counterPath) {
  try {
    return readFileSync(counterPath, "utf8").split("\n").filter((l) => l.trim() === "1").length;
  } catch {
    return 0;
  }
}

test(
  "real entry: --mcp-http 0 --mcp-http-token-file + the bridge over the C++ server (loopback only)",
  {
    skip: realApp ? false : "sicnu_geo_rs binary missing — NOT_EXECUTED here",
    timeout: 120000,
  },
  async (t) => {
    const dir = mkdtempSync(join(tmpdir(), "r47-real-entry-"));
    const home = join(dir, "home");
    mkdirSync(home, { recursive: true });
    const tokenPath = join(dir, "token.hex");
    writeFileSync(tokenPath, `${REAL_TOKEN}\n`);
    chmodSync(tokenPath, 0o600); // owner-only, or the server refuses the file outright
    const child = spawn(
      realApp,
      ["--mcp-http", "0", "--mcp-http-token-file", tokenPath],
      {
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
      },
    );
    let stderrTail = "";
    child.stderr.setEncoding("utf8");
    child.stderr.on("data", (chunk) => {
      stderrTail = (stderrTail + chunk).slice(-2000);
    });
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

      // capability probe: a binary predating this track's WP C ignores the
      // unknown flag and serves unauthenticated — skip honestly, the C++
      // side pins the entry contract (tests/test_mcp_http_entry.cpp).
      const probe = await fetch(`http://127.0.0.1:${port}/mcp`, {
        method: "POST",
        headers: JSON_TYPE,
        body: '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}',
      });
      if (probe.status === 200) {
        t.skip("binary predates --mcp-http-token-file (serves unauthenticated); NOT_EXECUTED here");
        return;
      }
      assert.equal(probe.status, 401, "unauthenticated probe is refused");
      assert.match(probe.headers.get("www-authenticate") ?? "", /Bearer/i);

      await withHttpEnvs({ http: `http://127.0.0.1:${port}`, token: tokenPath }, async () => {
        const bridge = new McpBridge(realApp, []);
        const tools = await bridge.request("tools/list", {});
        assert.ok(Array.isArray(tools.tools), "tools/list over the REAL token-gated server");
        assert.ok(bridge.serverInfo, "handshake identity captured over HTTP");
        bridge.stop(); // DELETE ends the server-side session
      });

      // and without a token source the gate refuses (server-side 401)
      await withHttpEnvs({ http: `http://127.0.0.1:${port}`, token: undefined }, async () => {
        const bridge = new McpBridge(realApp, []);
        await assert.rejects(
          bridge.start(),
          (err) => err?.bridgeError === BRIDGE_ERRORS.RESTART_FAILED && /HTTP 401/.test(err?.message ?? ""),
        );
        bridge.stop();
      });
    } finally {
      await waitForExit();
      rmSync(dir, { recursive: true, force: true });
    }
  },
);
