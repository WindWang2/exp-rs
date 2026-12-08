/**
 * R41-C: pin the pi-coding-agent 1.8.0 SessionManager.open session-directory
 * semantics that this track's breaking-change audit relies on.
 *
 * Upstream 1.8.0 changed SessionManager.open(path): without an explicit
 * sessionDir, NEW sessions (/new, /fork, /clone) are created in the default
 * directory of the session's cwd instead of the opened file's folder. The
 * product wrapper never calls open() (proven by
 * pi/product-runtime/test/breaking-changes-1-8.test.mjs), so the contract to
 * pin here is the standalone-CLI surface the bridge e2e uses: an explicit
 * --session-dir must keep session files inside the owned directory, and the
 * default per-cwd tree must not appear next to the config agent dir.
 *
 * Runs the 1.8.0 CLI headless against a loopback model fixture, inside an
 * isolated agent dir + explicit session dir. Isolation is enforced by
 * HOME/USERPROFILE redirection into the owned workspace plus an explicit
 * no-user-level-~/.pi assertion (the full snapshot-unchanged proof lives in
 * r41_c_e2e_pi_1_8). No network beyond 127.0.0.1; no global install.
 *
 * Skips honestly (never fails green) when the 1.8.0 CLI devDependency is
 * missing.
 *
 * Run: node --test pi/test/r41_c_session_dir.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { createServer } from "node:http";
import { tmpdir } from "node:os";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const cliRoot = join(here, "..", "node_modules", "@earendil-works", "pi-coding-agent");
const cli = join(cliRoot, "dist", "bundle", "cli.js");
const installedVersion = (() => {
  try { return JSON.parse(readFileSync(join(cliRoot, "package.json"), "utf8")).version; } catch { return undefined; }
})();
const ready = existsSync(cli) && installedVersion === "1.8.0";

function startModelFixture() {
  const server = createServer((request, response) => {
    let body = "";
    request.on("data", (chunk) => { body += chunk; });
    request.on("end", () => {
      response.writeHead(200, { "content-type": "text/event-stream", "cache-control": "no-cache" });
      const emit = (delta, finish_reason = null) => response.write(`data: ${JSON.stringify({
        id: "fixture-completion", object: "chat.completion.chunk", created: 1, model: "fixture-model",
        choices: [{ index: 0, delta, finish_reason }],
      })}\n\n`);
      emit({ role: "assistant", content: "Session dir fixture done." });
      emit({}, "stop");
      response.write(`data: ${JSON.stringify({
        id: "fixture-completion", object: "chat.completion.chunk", choices: [],
        usage: { prompt_tokens: 1, completion_tokens: 1, total_tokens: 2 },
      })}\n\n`);
      response.end("data: [DONE]\n\n");
    });
  });
  return new Promise((resolveListen) => {
    server.listen(0, "127.0.0.1", () => resolveListen({ server, port: server.address().port }));
  });
}

const sessionFiles = (root) => {
  const found = [];
  const walk = (current) => {
    if (!existsSync(current)) return;
    for (const item of readdirSync(current, { withFileTypes: true })) {
      const path = join(current, item.name);
      if (item.isDirectory()) walk(path);
      else if (item.name.endsWith(".jsonl") || item.name.endsWith(".json")) found.push(path);
    }
  };
  walk(root);
  return found;
};

test(
  "1.8.0 CLI writes session files only into the explicit --session-dir",
  { skip: ready ? false : `pi 1.8.0 CLI missing (${installedVersion ?? "no devDependency installed"}) — NOT_EXECUTED here`, timeout: 180000 },
  async () => {
    const { server, port } = await startModelFixture();
    const workspace = mkdtempSync(join(tmpdir(), "r41c-session-dir-"));
    const home = join(workspace, "home");
    const agentDir = join(workspace, "agent");
    const sessionDir = join(workspace, "owned-sessions");
    mkdirSync(home, { recursive: true });
    mkdirSync(agentDir, { recursive: true });
    mkdirSync(sessionDir, { recursive: true });
    writeFileSync(join(agentDir, "models.json"), JSON.stringify({
      providers: {
        fixture: {
          baseUrl: `http://127.0.0.1:${port}/v1`,
          api: "openai-completions",
          apiKey: "r41-session-fixture-key",
          models: [{ id: "fixture-model" }],
        },
      },
    }, null, 2));
    try {
      const child = spawn(process.execPath, [
        cli,
        "--agent-dir", agentDir,
        "--session-dir", sessionDir,
        "--mode", "json",
        "--model", "fixture/fixture-model",
        "--api-key", "r41-session-fixture-key",
        "-p", "Reply with one short line.",
      ], {
        cwd: workspace,
        env: {
          PATH: `${dirname(process.execPath)}${process.platform === "win32" ? ";" : ":"}/usr/bin:/bin`,
          HOME: home, USERPROFILE: home, APPDATA: join(home, "AppData", "Roaming"),
          LOCALAPPDATA: join(home, "AppData", "Local"), XDG_CONFIG_HOME: join(home, ".config"),
          TEMP: home, TMP: home,
          PI_CODING_AGENT_DIR: agentDir,
          PI_CODING_AGENT_SESSION_DIR: sessionDir,
          PI_OFFLINE: "0",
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
      assert.match(stdout, /Session dir fixture done\./, "the fixture reply must reach CLI output");
      // The explicit session directory holds the session file…
      const owned = sessionFiles(sessionDir);
      assert.ok(owned.length > 0, `a session file must be written under the explicit session dir, saw ${owned.join(",")}`);
      // …and the 1.8.0 default per-cwd tree never appears next to the config
      // agent dir (that would be the breaking-change relocation this track
      // refuses to depend on).
      assert.equal(existsSync(join(agentDir, "sessions")), false, "no default sessions tree inside the agent dir");
      assert.deepEqual(sessionFiles(agentDir).filter((path) => path.includes("sessions")), [],
        "no session file anywhere in the config agent dir");
      // The isolated HOME never grows a user-level ~/.pi either.
      assert.equal(existsSync(join(home, ".pi")), false, "no user-level ~/.pi in the owned HOME");
    } finally {
      server.close();
      rmSync(workspace, { recursive: true, force: true });
    }
  },
);
