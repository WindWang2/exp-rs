// Throwaway Phase-0 run_workflow reproduction (NOT a repo file).
// Reproduces "the minimal pipeline definition is rejected by the validator"
// with the DOCUMENTED sample (data/pipelines/ndvi_smooth.json), then retries
// with step ids added, over stdio (fastest observable surface).
// Usage: node repro_workflow.mjs <binary>
import { spawn, execFileSync } from "node:child_process";
import { mkdtempSync, mkdirSync, existsSync, readFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const bin = process.argv[2];
if (!bin) { console.error("usage: node repro_workflow.mjs <binary>"); process.exit(2); }

import { fileURLToPath } from "node:url";
import { dirname } from "node:path";
const repo = join(dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
const dir = mkdtempSync(join(tmpdir(), "r50-wf-"));
const ws = join(dir, "ws");
const home = join(dir, "home");
mkdirSync(ws, { recursive: true });
mkdirSync(home, { recursive: true });
execFileSync("gdal_create", [
  "-ot", "Float32", "-of", "GTiff", "-outsize", "16", "16", "-bands", "4",
  "-a_srs", "EPSG:4326", "-a_ullr", "116.0", "39.01", "116.01", "39.0",
  "-burn", "100", join(ws, "input.tif"),
], { stdio: "ignore" });

const rawSample = JSON.parse(readFileSync(join(repo, "data/pipelines/ndvi_smooth.json"), "utf8"));
// Leg 1 — the BASELINE document shape (steps carry NO id, literal /tmp handoff):
// the pre-fix sample, reconstructed by stripping ids and restoring the old paths.
const legacySample = {
  name: rawSample.name,
  description: rawSample.description,
  steps: [
    { operator: "rs:spectral_index", params: { input: "data/samples/landsat_sample.tif",
      output: "/tmp/sicnu_ndvi.tif", index: "NDVI", nir: 4, red: 3 } },
    { operator: "opencv:gaussian_blur", params: { input: "/tmp/sicnu_ndvi.tif",
      output: "/tmp/sicnu_ndvi_smooth.tif", kernelSize: 5, sigma: 1.0 } },
  ],
};
// Leg 2 — the committed sample, used AS DOCUMENTED (relative workspace paths +
// the $ndvi.output handoff); only input.tif must exist in the workspace.
const sample = rawSample;

const child = spawn(bin, ["--mcp"], {
  stdio: ["pipe", "pipe", "pipe"],
  env: {
    ...process.env,
    QT_QPA_PLATFORM: "offscreen",
    SICNU_MCP_WORKSPACE: ws,
    HOME: home,
    XDG_CONFIG_HOME: join(home, ".config"),
    XDG_DATA_HOME: join(home, ".local", "share"),
    XDG_CACHE_HOME: join(home, ".cache"),
    XDG_STATE_HOME: join(home, ".local", "state"),
  },
});
let stderrTail = "";
child.stderr.setEncoding("utf8");
child.stderr.on("data", (c) => { stderrTail = (stderrTail + c).slice(-3000); });

let nextId = 1;
const pending = new Map();
let buffered = "";
child.stdout.setEncoding("utf8");
child.stdout.on("data", (chunk) => {
  buffered += chunk;
  let at = buffered.indexOf("\n");
  while (at >= 0) {
    const line = buffered.slice(0, at).trim();
    buffered = buffered.slice(at + 1);
    if (line) {
      try {
        const msg = JSON.parse(line);
        if (msg.id !== undefined && pending.has(msg.id)) { pending.get(msg.id)(msg); pending.delete(msg.id); }
      } catch {}
    }
    at = buffered.indexOf("\n");
  }
});
function rpc(method, params, timeoutMs = 45000) {
  const id = nextId++;
  return new Promise((resolve) => {
    const timer = setTimeout(() => resolve({ timeout: true, id }), timeoutMs);
    pending.set(id, (msg) => { clearTimeout(timer); resolve(msg); });
    child.stdin.write(JSON.stringify({ jsonrpc: "2.0", id, method, params }) + "\n");
  });
}

const init = await rpc("initialize", { protocolVersion: "2025-06-18", capabilities: {}, clientInfo: { name: "r50-wf", version: "0" } });
console.log("initialize ok:", Boolean(init.result?.protocolVersion));
child.stdin.write(JSON.stringify({ jsonrpc: "2.0", method: "notifications/initialized" }) + "\n");

const t0 = Date.now();
const legacyCall = await rpc("tools/call", { name: "run_workflow", arguments: { pipeline: legacySample } });
const legacyText = legacyCall.result?.content?.[0]?.text ?? legacyCall.error?.message ?? "";
console.log("LEGACY (no step ids) response:", legacyText.slice(0, 300));

const call = await rpc("tools/call", { name: "run_workflow", arguments: { pipeline: sample } });
const text = call.result?.content?.[0]?.text ?? call.error?.message ?? "";
console.log("run_workflow (documented sample, ids added) elapsed_ms=", Date.now() - t0);
console.log("  response:", text.slice(0, 400));

// If accepted, poll to convergence for 30 s.
let pipelineId = null;
try { pipelineId = JSON.parse(text).pipeline_id ?? null; } catch {}
if (pipelineId) {
  const deadline = Date.now() + 30000;
  let last = "";
  while (Date.now() < deadline) {
    await new Promise((r) => setTimeout(r, 1000));
    const st = await rpc("tools/call", { name: "get_workflow_status", arguments: { pipeline_id: pipelineId } });
    const s = st.result?.content?.[0]?.text ?? "";
    try {
      const steps = JSON.parse(s).steps ?? [];
      const line = steps.map((x) => `${x.step_id}:${x.status}`).join(" ");
      if (line !== last) { console.log(`[${Math.round((Date.now() - t0) / 1000)}s] ${line}`); last = line; }
      if (steps.length && steps.every((x) => ["completed", "failed", "canceled"].includes(String(x.status)))) break;
    } catch {}
  }
  console.log("ndvi artifact:", existsSync(join(ws, "ndvi.tif")), "smooth artifact:", existsSync(join(ws, "ndvi_smooth.tif")));
}
child.kill("SIGTERM");
await new Promise((r) => child.once("exit", r));
console.log("exit:", child.exitCode, "dir:", dir);
