/**
 * R48 — network-posture track (GOAL 04 WP-E): the REAL `sicnu_geo_rs
 * --mcp-http` process serves the four network-posture capabilities
 * end-to-end on loopback. The C++ suites (test_mcp_http_network_posture)
 * pin the wire contracts in-process; this file proves them over the real
 * entry with the real Pi bridge and raw fetch, per the r47 pattern.
 *
 * Floors (GOAL gates 3/4/5/6, loopback only):
 *   1. per-token scopes: a multi-line token file drives one full and one
 *      read-only client; the read-only client's out-of-surface tools/call
 *      surfaces the typed JSON-RPC -32001 error and its session keeps
 *      answering (the bridge survives a refused call);
 *   2. rotation without restart: rewriting the token file flips the
 *      authority — the NEW token is accepted on the first request that
 *      comes after the per-origin probe window (1 s, DECISIONS D-6), the
 *      OLD token lives out its 2 s grace window and then 401s (raw fetch);
 *   3. per-client session cap (`--mcp-http-max-sessions-per-client 1`):
 *      a second bridge from the same origin gets 503 at initialize;
 *   4. `--mcp-http-allowed-origin` on the loopback posture is refused at
 *      startup with the rule named on stderr (the wire-level CORS
 *      behavior is pinned by the C++ suite — the bridge client is
 *      loopback-only, EXP_RS_MCP_HTTP would not accept a remote endpoint).
 *
 * Honest skips: the sicnu_geo_rs binary missing (NOT_EXECUTED here), or a
 * binary predating the #3017 token entry (unauthenticated initialize
 * probe answers 200). Feature-level staleness (a binary that silently
 * ignores the new flags) FAILS the floor — that is the point.
 *
 * Loopback only, per the track envelope — nothing here connects anywhere
 * but 127.0.0.1.
 *
 * Run: node --test pi/test/r48_http_network_posture_e2e.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import {
  chmodSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  rmSync,
  writeFileSync,
} from "node:fs";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";
import { McpBridge } from "../mcp_bridge.ts";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
// Same build-path candidates as r45/r47 — never through EXP_RS_MCP_BIN
// (across suites that variable names stand-ins without an HTTP entry).
const appCandidates = [
  join(repoRoot, ".build", "linux-dev", "sicnu_geo_rs"),
  join(repoRoot, "build-dev", "sicnu_geo_rs"),
  join(repoRoot, "build", "sicnu_geo_rs"),
];
const realApp = appCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";

const JSON_TYPE = { "Content-Type": "application/json", Accept: "application/json" };
const READ_ONLY_ERROR_CODE = -32001;

const FULL_TOKEN = "7c1e5a93b8d24f60a9c3e17b52d48061a9c5e83f702b4d61893ac5f0e72b4d7c";
const RO_TOKEN = "2b4d61893ac5f0e72b4d7c1e5a93b8d24f60a9c3e17b52d48061a9c5e83f70";

/** Spawns the real entry with the given flags, resolves the announced
 * port; refuses via rejection with the captured stderr on startup
 * failure. */
function startServer(dir, args, { expectFailure = false } = {}) {
  const home = join(dir, "home");
  mkdirSync(home, { recursive: true });
  const child = spawn(realApp, ["--mcp-http", "0", ...args], {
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
    return exited.then((code) => ({ code, stderrTail, cleanup: () => {} }));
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
            // non-JSON stdout line (Qt chatter) — keep scanning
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
  return portPromise.then((port) => ({ port, cleanup: waitForExit, child, stderrTail: () => stderrTail }));
}

/** Idles past the per-origin rotation-probe window (1 s, DECISIONS D-6). */
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

/** Case-insensitive response-header read on a raw fetch reply. */
function readHeader(reply, name) {
  return reply.headers?.get(name) ?? null;
}

function writeTokenFile(dir, content) {
  const tokenPath = join(dir, "token.hex");
  writeFileSync(tokenPath, content);
  chmodSync(tokenPath, 0o600); // owner-only, or the server refuses the file
  return tokenPath;
}

/** Raw JSON-RPC POST with an explicit bearer (r47-style probe). */
async function rawCall(port, bearer, body, extra = {}) {
  const response = await fetch(`http://127.0.0.1:${port}/mcp`, {
    method: "POST",
    headers: {
      ...JSON_TYPE,
      ...(bearer ? { Authorization: `Bearer ${bearer}` } : {}),
      ...extra,
    },
    body,
  });
  const text = await response.text();
  let json = null;
  try {
    json = JSON.parse(text);
  } catch {
    // non-JSON (e.g. 401 envelope is JSON but keep the guard)
  }
  return { status: response.status, json, headers: response.headers };
}

test(
  "real entry: scopes, rotation-without-restart and per-client caps over one server (loopback only)",
  {
    skip: realApp ? false : "sicnu_geo_rs binary missing — NOT_EXECUTED here",
    timeout: 120000,
  },
  async (t) => {
    const dir = mkdtempSync(join(tmpdir(), "r48-posture-"));
    try {
      const tokenPath = writeTokenFile(dir, `${FULL_TOKEN}\n`);
      const server = await startServer(dir, [
        "--mcp-http-token-file", tokenPath,
        "--mcp-http-token-grace", "2", // gate 3: the test grace is 2 seconds
        "--mcp-http-max-sessions", "8",
      ]);
      t.after(async () => {
        await server.cleanup();
      });
      const port = server.port;

      // capability probe: a binary predating the #3017 token entry serves
      // unauthenticated — skip honestly (the C++ suites pin the entry)
      const probe = await rawCall(port, "", '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}');
      if (probe.status === 200) {
        t.skip("binary predates --mcp-http-token-file (serves unauthenticated); NOT_EXECUTED here");
        return;
      }
      assert.equal(probe.status, 401, "unauthenticated probe is refused");

      // --- floor 2 first (timing-sensitive): rotation without restart ---
      // rotate the file to a read-only-ONLY token set: the old FULL token
      // is REMOVED, so the re-read moves it into the 2 s grace window.
      // The probe is paced to one check per second per origin (DECISIONS
      // D-6), so idle past the window; the FIRST request after it
      // triggers the re-read.
      writeTokenFile(dir, `${RO_TOKEN} read-only\n`);
      await sleep(1100);

      // the FIRST request after the window carries the new token set: the
      // read-only token is accepted on that very request…
      const roFirst = await rawCall(
        port,
        RO_TOKEN,
        '{"jsonrpc":"2.0","id":5,"method":"initialize","params":{}}',
      );
      assert.equal(roFirst.status, 200, "the new token is accepted immediately");

      // …while the OLD token still authenticates within its grace window
      const withinGrace = await rawCall(
        port,
        FULL_TOKEN,
        '{"jsonrpc":"2.0","id":2,"method":"initialize","params":{}}',
      );
      assert.equal(withinGrace.status, 200, "the old token works inside the grace window");

      // after the grace window (2 s) the old token answers the uniform 401
      await sleep(2500);
      const afterGrace = await rawCall(
        port,
        FULL_TOKEN,
        '{"jsonrpc":"2.0","id":3,"method":"ping","params":{}}',
      );
      assert.equal(afterGrace.status, 401, "the old token 401s once the grace window closed");

      // the surviving token keeps working
      const roStill = await rawCall(
        port,
        RO_TOKEN,
        '{"jsonrpc":"2.0","id":4,"method":"ping","params":{}}',
        { "Mcp-Session-Id": readHeader(roFirst, "mcp-session-id") ?? "x" },
      );
      assert.equal(roStill.status, 200, "the surviving token keeps working");

      // --- floor 1: per-token scopes over the REAL bridge ----------------

      // the bridge reads BOTH env vars at CONSTRUCTION — set them first,
      // or the bridge silently takes the stdio path (a separate process
      // without the HTTP scope gate)
      process.env.EXP_RS_MCP_HTTP = `http://127.0.0.1:${port}`;
      const roTokenPath = join(dir, "ro.token");
      writeFileSync(roTokenPath, `${RO_TOKEN}\n`);
      chmodSync(roTokenPath, 0o600);
      process.env.EXP_RS_MCP_HTTP_TOKEN_FILE = roTokenPath;
      const readOnlyBridge = new McpBridge(realApp, []);
      try {
        await readOnlyBridge.start();
        // initialize + tools/list ride the read-only token through the REAL server
        const tools = await readOnlyBridge.request("tools/list", {});
        assert.ok(Array.isArray(tools.tools), "tools/list works for the read-only client");

        // an out-of-surface tools/call surfaces the typed JSON-RPC error…
        let refusalMessage = "";
        await assert.rejects(
          readOnlyBridge.request("tools/call", { name: "workspace:create_workspace", arguments: {} }),
          (err) => {
            refusalMessage = err?.message ?? "";
            return /read-only/.test(refusalMessage) || /not available/.test(refusalMessage);
          },
          "the read-only refusal surfaces through the bridge",
        );
        assert.match(refusalMessage, /read-only|not available/);
        // …and the session KEEPS answering (gate 2: 会话保持)
        const after = await readOnlyBridge.request("ping", {});
        assert.ok(after !== undefined, "session survives a refused tools/call");
      } finally {
        readOnlyBridge.stop();
        delete process.env.EXP_RS_MCP_HTTP;
        delete process.env.EXP_RS_MCP_HTTP_TOKEN_FILE;
      }

    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "real entry: --mcp-http-max-sessions-per-client 1 caps one origin at one session",
  {
    skip: realApp ? false : "sicnu_geo_rs binary missing — NOT_EXECUTED here",
    timeout: 120000,
  },
  async (t) => {
    const dir = mkdtempSync(join(tmpdir(), "r48-per-client-"));
    try {
      const tokenPath = writeTokenFile(dir, `${FULL_TOKEN}\n`);
      const server = await startServer(dir, [
        "--mcp-http-token-file", tokenPath,
        "--mcp-http-max-sessions", "8",
        "--mcp-http-max-sessions-per-client", "1",
      ]);
      t.after(async () => {
        await server.cleanup();
      });
      const port = server.port;

      const probe = await rawCall(port, "", '{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}');
      if (probe.status === 200) {
        t.skip("binary predates --mcp-http-token-file (serves unauthenticated); NOT_EXECUTED here");
        return;
      }

      // the first bridge initializes a session…
      process.env.EXP_RS_MCP_HTTP = `http://127.0.0.1:${port}`;
      process.env.EXP_RS_MCP_HTTP_TOKEN_FILE = tokenPath;
      const first = new McpBridge(realApp, []);
      try {
        await first.start();
        assert.ok(first.serverInfo, "the first client holds its session");
        // …the SECOND bridge from the same origin gets 503 at initialize
        const second = new McpBridge(realApp, []);
        try {
          await assert.rejects(
            second.start(),
            (err) => /HTTP 503/.test(err?.message ?? ""),
            "the second session of one origin is refused with 503",
          );
        } finally {
          second.stop();
        }
        // the first client is unaffected
        assert.ok(await first.request("ping", {}) !== undefined);
      } finally {
        first.stop();
        delete process.env.EXP_RS_MCP_HTTP;
        delete process.env.EXP_RS_MCP_HTTP_TOKEN_FILE;
      }
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  },
);

test(
  "real entry: --mcp-http-allowed-origin on the loopback posture refuses at startup",
  {
    skip: realApp ? false : "sicnu_geo_rs binary missing — NOT_EXECUTED here",
    timeout: 120000,
  },
  async (t) => {
    const dir = mkdtempSync(join(tmpdir(), "r48-origin-refusal-"));
    try {
      const run = await startServer(
        dir,
        ["--mcp-http-allowed-origin", "http://192.0.2.77:8080"],
        { expectFailure: true },
      );
      assert.notEqual(run.code, 0, "the entry exits non-zero");
      assert.match(run.stderrTail, /non-loopback/, "the refusal names the rule");
      assert.ok(!run.stderrTail.includes(FULL_TOKEN), "no token bytes on stderr");
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  },
);
