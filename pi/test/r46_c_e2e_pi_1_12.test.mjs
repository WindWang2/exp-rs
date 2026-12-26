/**
 * R46-C E2E: the 1.12.0 standalone Pi CLI loads the REAL extension
 * (pi/exp-rs-spatial.ts + pi/mcp_bridge.ts) and drives the pending-namespace
 * lifecycle end to end against the REAL MCP host (surface_mcp_host — the
 * production McpServer on real stdio) with a local loopback model fixture.
 * Everything runs inside an ISOLATED agent directory (PI_CODING_AGENT_DIR +
 * --agent-dir) and the user-level ~/.pi is snapshotted before/after. No
 * network beyond 127.0.0.1; no global install.
 *
 * Two outcomes of the pending-namespace declaration (the lifecycle is
 * version-neutral):
 *   1. resolved: the bridge starts, tools register, the startup window
 *      closes — exprs_status reports `pending namespace [exprs]: resolved`.
 *   2. rejected: the server binary is missing, the extension's startup
 *      failure path rejects `ready` with the reason — exprs_status (which
 *      is registered BEFORE the bridge spawns) reports
 *      `pending namespace [exprs]: rejected (...)` and the CLI completes
 *      the session instead of hanging on a never-settling declaration.
 *
 * This is the 1.12.0 counterpart of r44_c_e2e_pi_1_11 (kept frozen as the
 * 1.11.0 record; it honestly skips once the devDependency moves to 1.12.0),
 * itself the successor of r42_c_e2e_pi_1_10 / r41_c_e2e_pi_1_8 /
 * r40_c_e2e_pi_1_7 — one file per release so the bridge e2e evidence per Pi
 * version stays replayable. The installed CLI closure is pinned to exactly
 * 1.12.0 (npm registry dist-tags.latest at track time; dist.integrity
 * sha512-DI7YaoRnLoudJD1Foj+eN1aqTuXowMkM8Biix+IAstlSNPOMSdcESqQO8/YGLenf/JZOBzt5Cgc4FZs+ZANtXQ==;
 * security-only release — semver 7.8.6, GHSA-rfgr-cjwv-66j6) so the bridge
 * e2e evidence cannot drift to another release. Skips honestly (never fails
 * green) when the CLI devDependency or a built surface_mcp_host is missing.
 *
 * Run: node --test pi/test/r46_c_e2e_pi_1_12.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readdirSync, rmSync, statSync, writeFileSync, readFileSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
const cliRoot = join(here, "..", "node_modules", "@earendil-works", "pi-coding-agent");
const cli = join(cliRoot, "dist", "bundle", "cli.js");
const extension = join(here, "..", "exp-rs-spatial.ts");
const hostCandidates = [
  process.env.EXP_RS_MCP_BIN ?? "",
  join(repoRoot, ".build", "linux-dev", "tests", "surface_mcp_host"),
  join(repoRoot, "build-dev", "tests", "surface_mcp_host"),
  join(repoRoot, "build", "tests", "surface_mcp_host"),
];
const host = hostCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";
const installedVersion = (() => {
  try { return JSON.parse(readFileSync(join(cliRoot, "package.json"), "utf8")).version; } catch { return undefined; }
})();
const ready = existsSync(cli) && !!host && existsSync(extension) && installedVersion === "1.12.0";

/** OpenAI-compatible streaming fixture: turn 1 requests exprs_status, turn 2 concludes. */
function startModelFixture() {
  const seen = [];
  const server = createServer((request, response) => {
    let body = "";
    request.on("data", (chunk) => { body += chunk; });
    request.on("end", () => {
      seen.push(body);
      response.writeHead(200, { "content-type": "text/event-stream", "cache-control": "no-cache" });
      const emit = (delta, finish_reason = null) => response.write(`data: ${JSON.stringify({
        id: "fixture-completion", object: "chat.completion.chunk", created: 1, model: "fixture-model",
        choices: [{ index: 0, delta, finish_reason }],
      })}\n\n`);
      const toolRound = !seen.some((previous) => previous.includes("tool_call_id"));
      emit({ role: "assistant", content: "" });
      if (toolRound) {
        emit({ tool_calls: [{ index: 0, id: "call-r46-1", type: "function", function: { name: "exprs_status", arguments: "" } }] });
        emit({ tool_calls: [{ index: 0, function: { arguments: "{}" } }] });
        emit({}, "tool_calls");
      } else {
        emit({ content: "Bridge fixture completed." });
        emit({}, "stop");
      }
      response.write(`data: ${JSON.stringify({
        id: "fixture-completion", object: "chat.completion.chunk", choices: [],
        usage: { prompt_tokens: 30, completion_tokens: 20, total_tokens: 50 },
      })}\n\n`);
      response.end("data: [DONE]\n\n");
    });
  });
  return new Promise((resolveListen) => {
    server.listen(0, "127.0.0.1", () => resolveListen({ server, port: server.address().port, seen }));
  });
}

/** Snapshot a directory tree (paths + sizes + mtimes) into a stable hash. */
function snapshot(root) {
  if (!existsSync(root)) return "missing";
  const lines = [];
  const walk = (current) => {
    let entries = [];
    try { entries = readdirSync(current, { withFileTypes: true }); } catch { lines.push(`${current}|unreadable`); return; }
    if (entries.length === 0) { lines.push(`${current}|dir`); return; }
    for (const item of entries) {
      const path = join(current, item.name);
      if (item.isDirectory()) { walk(path); continue; }
      try { const stat = statSync(path); lines.push(`${path}|${stat.size}|${stat.mtimeMs}`); }
      catch { lines.push(`${path}|stat-failed`); }
    }
  };
  walk(root);
  lines.sort();
  return createHash("sha256").update(lines.join("\n")).digest("hex");
}

/** Run the real CLI once with the extension, isolated agent dir and fixture model. */
async function runCli({ modelPort, mcpBin, testLabel }) {
  const realAgentDir = process.env.PI_CODING_AGENT_DIR || join(process.env.HOME ?? "", ".pi");
  const before = snapshot(realAgentDir);
  const workspace = mkdtempSync(join(tmpdir(), "r46c-e2e-"));
  const home = join(workspace, "home");
  const agentDir = join(workspace, "agent");
  mkdirSync(home, { recursive: true });
  mkdirSync(agentDir, { recursive: true });
  const agentDirBefore = new Set(readdirSync(agentDir));
  writeFileSync(join(agentDir, "models.json"), JSON.stringify({
    providers: {
      fixture: {
        baseUrl: `http://127.0.0.1:${modelPort}/v1`,
        api: "openai-completions",
        apiKey: "r46-fixture-only-key",
        models: [{ id: "fixture-model" }],
      },
    },
  }, null, 2));
  let stdout = "";
  let stderr = "";
  let code;
  try {
    const child = spawn(process.execPath, [
      cli,
      "--agent-dir", agentDir,
      "--mode", "json",
      "--model", "fixture/fixture-model",
      "--api-key", "r46-fixture-only-key",
      "-e", extension,
      "-p", "Report the exp-rs bridge status, then stop.",
    ], {
      cwd: repoRoot,
      env: {
        PATH: `${dirname(process.execPath)}${process.platform === "win32" ? ";" : ":"}/usr/bin:/bin`,
        HOME: home, USERPROFILE: home, APPDATA: join(home, "AppData", "Roaming"),
        LOCALAPPDATA: join(home, "AppData", "Local"), XDG_CONFIG_HOME: join(home, ".config"),
        TEMP: home, TMP: home,
        PI_CODING_AGENT_DIR: agentDir,
        PI_OFFLINE: "0",
        EXP_RS_MCP_BIN: mcpBin,
        OPENAI_API_KEY: undefined, GOOGLE_APPLICATION_CREDENTIALS: undefined,
      },
      stdio: ["ignore", "pipe", "pipe"],
    });
    const timeout = setTimeout(() => child.kill(), 170000);
    code = await new Promise((resolveExit, rejectExit) => {
      child.stdout.setEncoding("utf8").on("data", (chunk) => { stdout += chunk; });
      child.stderr.setEncoding("utf8").on("data", (chunk) => { stderr += chunk; });
      child.once("error", rejectExit);
      child.once("close", (exitCode, signal) => resolveExit(exitCode ?? signal));
    });
    clearTimeout(timeout);
  } finally {
    rmSync(workspace, { recursive: true, force: true });
  }
  // Isolation invariants shared by both outcomes.
  assert.equal(snapshot(realAgentDir), before, `${testLabel}: the user-level ~/.pi must stay untouched`);
  assert.ok(!stdout.includes("r46-fixture-only-key"), `${testLabel}: the fixture key must never be echoed`);
  return { code, stdout, stderr };
}

test(
  "1.12.0 CLI e2e: pending namespace resolves once the bridge registers its tools",
  { skip: ready ? false : `pi 1.12.0 CLI or surface_mcp_host missing (${installedVersion ? `cli ${installedVersion}` : "cli missing"} / ${host || "host missing"}) — NOT_EXECUTED here`, timeout: 180000 },
  async () => {
    const { server, port, seen } = await startModelFixture();
    try {
      const { code, stdout, stderr } = await runCli({ modelPort: port, mcpBin: host, testLabel: "resolved" });
      assert.equal(code, 0, `CLI exited ${code}; stderr: ${stderr.slice(-2000)}`);
      assert.equal(seen.length, 2, `expected two model requests, saw ${seen.length}`);
      assert.match(stdout, /server: exp-rs-mcp v1\.0\.0/, "exprs_status must report the real host handshake");
      const capability = stdout.match(/bridge capabilities: (\d+) tools/);
      assert.ok(capability, "exprs_status must report the bridged tool count");
      assert.ok(Number(capability[1]) > 100, `the real host bridges its full catalog, saw ${capability[1]}`);
      assert.match(stdout, /pending namespace \[exprs\]: resolved/,
        "the R46-C declaration must settle as resolved once the tools registered");
      assert.match(stdout, /Bridge fixture completed\./, "the fixture model's final text must reach CLI output");
    } finally {
      server.close();
    }
  },
);

test(
  "1.12.0 CLI e2e: a missing server binary rejects the pending namespace with its reason",
  { skip: ready ? false : `pi 1.12.0 CLI or surface_mcp_host missing (${installedVersion ? `cli ${installedVersion}` : "cli missing"} / ${host || "host missing"}) — NOT_EXECUTED here`, timeout: 180000 },
  async () => {
    const { server, port, seen } = await startModelFixture();
    try {
      const brokenBin = join(tmpdir(), "r46c-no-such-binary-sicnu_geo_rs");
      const { code, stdout, stderr } = await runCli({ modelPort: port, mcpBin: brokenBin, testLabel: "rejected" });
      // The declaration settled with a rejection; the session still completes.
      assert.equal(code, 0, `CLI exited ${code}; stderr: ${stderr.slice(-2000)}`);
      assert.equal(seen.length, 2, `expected two model requests, saw ${seen.length}`);
      assert.match(stderr, /exp-rs bridge failed to start/,
        "the startup failure must be reported");
      assert.match(stdout, /pending namespace \[exprs\]: rejected/,
        "the R46-C declaration must settle as rejected, not hang");
      assert.doesNotMatch(stdout, /pending namespace \[exprs\]: resolved/,
        "the declaration must not claim resolution when the server never started");
    } finally {
      server.close();
    }
  },
);
