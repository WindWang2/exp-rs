/**
 * R40-C agent-dir isolation: the standalone 1.7.0 Pi CLI must treat the
 * product-supplied agent directory as its ONLY configuration home. Neither
 * PI_CODING_AGENT_DIR nor the 1.7.0 --agent-dir flag may read or write the
 * user-level ~/.pi, and nothing may depend on a global install.
 *
 * Skips honestly when the pinned CLI devDependency is absent.
 *
 * Run: node --test pi/test/r40_c_agent_dir_isolation.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { existsSync, readdirSync, statSync, mkdtempSync, mkdirSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";
import { dirname } from "node:path";

const here = dirname(fileURLToPath(import.meta.url));
const cli = join(here, "..", "node_modules", "@earendil-works", "pi-coding-agent", "dist", "bundle", "cli.js");
const cliUsable = existsSync(cli);

/** Recursive snapshot of every path under a directory with its size and
 * mtime (or "missing") — names alone would miss in-place writes (R2-7). */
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

function runIsolated(args, agentDir, home) {
  return spawnSync(process.execPath, [cli, ...args], {
    encoding: "utf8",
    timeout: 60000,
    env: {
      PATH: `${dirname(process.execPath)}${process.platform === "win32" ? ";" : ":"}/usr/bin:/bin`,
      HOME: home, USERPROFILE: home, APPDATA: join(home, "AppData", "Roaming"),
      LOCALAPPDATA: join(home, "AppData", "Local"), XDG_CONFIG_HOME: join(home, ".config"),
      TEMP: home, TMP: home,
      PI_CODING_AGENT_DIR: agentDir,
    },
  });
}

test(
  "PI_CODING_AGENT_DIR keeps CLI configuration inside the supplied directory",
  { skip: cliUsable ? false : "pi CLI devDependency not installed — NOT_EXECUTED here" },
  () => {
    const realAgentDir = process.env.PI_CODING_AGENT_DIR || join(process.env.HOME ?? "", ".pi");
    const before = snapshot(realAgentDir);
    const workspace = mkdtempSync(join(tmpdir(), "r40c-isolation-"));
    try {
      const home = join(workspace, "home");
      const agentDir = join(workspace, "agent");
      mkdirSync(home, { recursive: true });
      mkdirSync(agentDir, { recursive: true });
      const result = runIsolated(["--help"], agentDir, home);
      assert.equal(result.status, 0, `CLI --help failed: ${result.stderr}`);
      // The CLI adopted the supplied directory as its configuration home…
      const adopted = readdirSync(agentDir).filter((name) => name.endsWith(".json"));
      assert.ok(adopted.length > 0, `expected configuration writes inside ${agentDir}, found none`);
      // …and nothing appeared in the isolated HOME's own ~/.pi or config.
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
      assert.deepEqual(leaked, [], "no ~/.pi tree may appear outside the agent dir");
      // The user-level agent directory is untouched.
      assert.equal(snapshot(realAgentDir), before);
    } finally {
      rmSync(workspace, { recursive: true, force: true });
    }
  },
);

test(
  "the 1.7.0 --agent-dir flag isolates configuration identically",
  { skip: cliUsable ? false : "pi CLI devDependency not installed — NOT_EXECUTED here" },
  () => {
    const realAgentDir = process.env.PI_CODING_AGENT_DIR || join(process.env.HOME ?? "", ".pi");
    const before = snapshot(realAgentDir);
    const workspace = mkdtempSync(join(tmpdir(), "r40c-flag-"));
    try {
      const home = join(workspace, "home");
      const agentDir = join(workspace, "agent");
      mkdirSync(home, { recursive: true });
      mkdirSync(agentDir, { recursive: true });
      // Same isolated environment as runIsolated, but the directory comes
      // from the flag instead of the environment variable.
      const result = spawnSync(process.execPath, [cli, "--agent-dir", agentDir, "--help"], {
        encoding: "utf8",
        timeout: 60000,
        env: {
          PATH: `${dirname(process.execPath)}${process.platform === "win32" ? ";" : ":"}/usr/bin:/bin`,
          HOME: home, USERPROFILE: home, APPDATA: join(home, "AppData", "Roaming"),
          LOCALAPPDATA: join(home, "AppData", "Local"), XDG_CONFIG_HOME: join(home, ".config"),
          TEMP: home, TMP: home,
        },
      });
      assert.equal(result.status, 0, `CLI --agent-dir --help failed: ${result.stderr}`);
      const adopted = readdirSync(agentDir).filter((name) => name.endsWith(".json"));
      assert.ok(adopted.length > 0, "the --agent-dir flag must own configuration placement");
      assert.equal(snapshot(realAgentDir), before);
    } finally {
      rmSync(workspace, { recursive: true, force: true });
    }
  },
);
