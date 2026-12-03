/**
 * R40-C E2E: the 1.7.0 standalone Pi CLI loads the REAL extension
 * (pi/exp-rs-spatial.ts + pi/mcp_bridge.ts) which spawns the REAL MCP host
 * (tests/surface_mcp_host — the production McpServer on real stdio), driven
 * by a local loopback model fixture. Everything runs against an ISOLATED
 * agent directory: PI_CODING_AGENT_DIR + the 1.7.0 --agent-dir flag point at
 * an owned temp directory and the user-level ~/.pi is snapshotted before and
 * after to prove no leak. No network beyond 127.0.0.1; no global install.
 *
 * Chain: CLI 1.7.0 (--mode json -p) → extension tool registration → fixture
 * model requests exprs_status → extension answers from the live bridge →
 * fixture model emits the final text → CLI settles with exit 0.
 *
 * Skips honestly (never fails green) when the CLI devDependency or a built
 * surface_mcp_host is missing — the same canary contract as r25.
 *
 * Run: node --test pi/test/r40_c_e2e_pi_1_7.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readdirSync as readDir, rmSync, statSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const repoRoot = join(here, "..", "..");
const cli = join(here, "..", "node_modules", "@earendil-works", "pi-coding-agent", "dist", "bundle", "cli.js");
const extension = join(here, "..", "exp-rs-spatial.ts");
const hostCandidates = [
  process.env.EXP_RS_MCP_BIN ?? "",
  join(repoRoot, "build-dev", "tests", "surface_mcp_host"),
  join(repoRoot, "build", "tests", "surface_mcp_host"),
];
const host = hostCandidates.find((candidate) => candidate && existsSync(candidate)) ?? "";
const ready = existsSync(cli) && !!host && existsSync(extension);

/** OpenAI-compatible streaming fixture: turn 1 requests exprs_status, turn 2 concludes. */
function startModelFixture() {
  const seen = [];
  const server = createServer((request, response) => {
    let body = "";
    request.on("data", (chunk) => { body += chunk; });
    request.on("end", () => {
      seen.push(body);
      // pi-ai consumes SSE: the fixture must frame every completion as
      // chat.completion.chunk events terminated by data: [DONE], exactly like
      // pi/product-runtime/test/fixtures/openai-server.mjs.
      response.writeHead(200, { "content-type": "text/event-stream", "cache-control": "no-cache" });
      const emit = (delta, finish_reason = null) => response.write(`data: ${JSON.stringify({
        id: "fixture-completion", object: "chat.completion.chunk", created: 1, model: "fixture-model",
        choices: [{ index: 0, delta, finish_reason }],
      })}\n\n`);
      const toolRound = !seen.some((previous) => previous.includes("tool_call_id"));
      emit({ role: "assistant", content: "" });
      if (toolRound) {
        emit({ tool_calls: [{ index: 0, id: "call-r40-1", type: "function", function: { name: "exprs_status", arguments: "" } }] });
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

test(
  "1.7.0 CLI e2e: extension bridges the real MCP host inside an isolated agent dir",
  { skip: ready ? false : `pi CLI or surface_mcp_host missing (${cli ? "cli ok" : "cli missing"} / ${host || "host missing"}) — NOT_EXECUTED here`, timeout: 180000 },
  async () => {
    const realAgentDir = process.env.PI_CODING_AGENT_DIR || join(process.env.HOME ?? "", ".pi");
    // Path names alone would miss an in-place write to an existing file
    // (review R2-7): include each entry's size and mtime.
    const snapshot = (root) => {
      if (!existsSync(root)) return "missing";
      const lines = [];
      const walk = (current) => {
        let entries = [];
        try { entries = readDir(current, { withFileTypes: true }); } catch { lines.push(`${current}|unreadable`); return; }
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
    };
    const before = snapshot(realAgentDir);

    const { server, port, seen } = await startModelFixture();
    const workspace = mkdtempSync(join(tmpdir(), "r40c-e2e-"));
    const home = join(workspace, "home");
    const agentDir = join(workspace, "agent");
    mkdirSync(home, { recursive: true });
    mkdirSync(agentDir, { recursive: true });
    const agentDirBefore = new Set(readdirSync(agentDir));
    // The isolated models.json names the loopback fixture provider; the
    // literal fixture key is synthetic and the endpoint is 127.0.0.1 only.
    writeFileSync(join(agentDir, "models.json"), JSON.stringify({
      providers: {
        fixture: {
          baseUrl: `http://127.0.0.1:${port}/v1`,
          api: "openai-completions",
          apiKey: "r40-fixture-only-key",
          models: [{ id: "fixture-model" }],
        },
      },
    }, null, 2));
    try {
      const child = spawn(process.execPath, [
        cli,
        "--agent-dir", agentDir,
        "--mode", "json",
        "--model", "fixture/fixture-model",
        "--api-key", "r40-fixture-only-key",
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
          EXP_RS_MCP_BIN: host,
          // No model/network env from the developer may leak into the CLI.
          OPENAI_API_KEY: undefined, GOOGLE_APPLICATION_CREDENTIALS: undefined,
        },
        stdio: ["ignore", "pipe", "pipe"],
      });
      let stdout = "";
      let stderr = "";
      const timeout = setTimeout(() => child.kill(), 170000);
      const code = await new Promise((resolveExit, rejectExit) => {
        child.stdout.setEncoding("utf8").on("data", (chunk) => { stdout += chunk; });
        child.stderr.setEncoding("utf8").on("data", (chunk) => { stderr += chunk; });
        child.once("error", rejectExit);
        child.once("close", (exitCode, signal) => resolveExit(exitCode ?? signal));
      });
      clearTimeout(timeout);

      assert.equal(code, 0, `CLI exited ${code}; stderr: ${stderr.slice(-2000)}`);
      // The fixture model drove exactly the planned two rounds.
      assert.equal(seen.length, 2, `expected two model requests, saw ${seen.length}`);
      // The extension's exprs_status answered from the LIVE bridge: the text
      // must carry the REAL host identity (tests/surface_mcp_host serves
      // "exp-rs-mcp" v1.0.0) and the real catalog size — a stub or decoy
      // binary cannot satisfy both (review R2-5).
      assert.match(stdout, /server: exp-rs-mcp v1\.0\.0/, "exprs_status must report the real host handshake");
      const capability = stdout.match(/bridge capabilities: (\d+) tools/);
      assert.ok(capability, "exprs_status must report the bridged tool count");
      assert.ok(Number(capability[1]) > 100, `the real host bridges its full catalog, saw ${capability[1]}`);
      assert.match(stdout, /Bridge fixture completed\./, "the fixture model's final text must reach CLI output");
      assert.ok(!stdout.includes("r40-fixture-only-key"), "the fixture key must never be echoed");
      // Isolation: the CLI itself created configuration inside the owned
      // agent dir. models.json was written by THIS test before the run, so
      // only entries absent from the pre-run snapshot count (review R2-6).
      const created = readdirSync(agentDir).filter((name) => !agentDirBefore.has(name));
      assert.ok(created.length > 0, `the CLI must adopt the isolated agent dir, created ${created.join(",")}`);
      // …no ~/.pi tree appeared in the isolated HOME…
      const leaked = [];
      const scan = (root) => {
        if (!existsSync(root)) return;
        for (const item of readdirSync(root)) {
          const path = join(root, item);
          if (item === ".pi" || item === "pi") leaked.push(path);
          else if (statSync(path).isDirectory()) scan(path);
        }
      };
      scan(home);
      assert.deepEqual(leaked, [], "no ~/.pi tree outside the agent dir");
      // …and the user-level ~/.pi is byte-for-byte path-identical.
      assert.equal(snapshot(realAgentDir), before);
    } finally {
      server.close();
      rmSync(workspace, { recursive: true, force: true });
    }
  },
);
