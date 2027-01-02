// Throwaway Phase-0 stdio comparison (NOT a repo file).
// Same request as repro_http.mjs but over stdio JSON-RPC: initialize →
// execute_algorithm → poll get_execution_status. Prints every transition.
// Usage: node repro_stdio.mjs <binary> [seconds=75]
import { spawn, execFileSync } from "node:child_process";
import { mkdtempSync, mkdirSync, existsSync, statSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const bin = process.argv[2];
const seconds = Number(process.argv[3] ?? 75);
if (!bin) { console.error("usage: node repro_stdio.mjs <binary> [seconds]"); process.exit(2); }

const dir = mkdtempSync(join(tmpdir(), "r50-stdio-"));
const ws = join(dir, "ws");
const home = join(dir, "home");
mkdirSync(ws, { recursive: true });
mkdirSync(home, { recursive: true });

const inputTif = join(ws, "input.tif");
execFileSync("gdal_create", [
  "-ot", "Float32", "-of", "GTiff", "-outsize", "16", "16", "-bands", "1",
  "-a_srs", "EPSG:4326", "-a_ullr", "116.0", "39.01", "116.01", "39.0",
  "-burn", "100", inputTif,
], { stdio: "ignore" });
const { writeFileSync } = await import("node:fs");
writeFileSync(join(ws, "input_MTL.txt"),
  "GROUP = LANDSAT_METADATA_FILE\n"
  + "  SPACECRAFT_ID = \"LANDSAT_8\"\n"
  + "  DATE_ACQUIRED = \"2027-01-01\"\n"
  + "  RADIANCE_MULT_BAND_1 = 2.0\n"
  + "  RADIANCE_ADD_BAND_1 = -1.0\n"
  + "END_GROUP = LANDSAT_METADATA_FILE\n"
  + "END\n");
await import("node:fs").then((fs) => fs.mkdirSync(join(ws, "out"), { recursive: true }));
const outputTif = join(ws, "out", "calibrated.tif");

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
child.stderr.on("data", (c) => { stderrTail = (stderrTail + c).slice(-4000); });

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
        if (msg.id !== undefined && pending.has(msg.id)) {
          pending.get(msg.id)(msg);
          pending.delete(msg.id);
        }
      } catch {}
    }
    at = buffered.indexOf("\n");
  }
});

function rpc(method, params, timeoutMs = 30000) {
  const id = nextId++;
  const body = JSON.stringify({ jsonrpc: "2.0", id, method, params });
  return new Promise((resolve) => {
    const timer = setTimeout(() => resolve({ timeout: true, id }), timeoutMs);
    pending.set(id, (msg) => { clearTimeout(timer); resolve(msg); });
    child.stdin.write(body + "\n");
  });
}

const init = await rpc("initialize", {
  protocolVersion: "2025-06-18", capabilities: {},
  clientInfo: { name: "r50-stdio", version: "0" },
});
console.log("initialize ok:", Boolean(init.result?.protocolVersion), init.result?.protocolVersion);
await child.stdin.write(JSON.stringify({ jsonrpc: "2.0", method: "notifications/initialized" }) + "\n");

const t0 = Date.now();
const call = await rpc("tools/call", {
  name: "execute_algorithm",
  arguments: {
    algorithm_id: "rs:radiometric_calibration",
    parameters: { input: inputTif, output: outputTif, unit: "radiance", gain: 1.0, bias: 0.0 },
  },
});
const content = call.result?.content?.[0]?.text ?? "";
console.log("tools/call elapsed_ms=", Date.now() - t0);
console.log("  content:", content.slice(0, 300));
let executionId = null;
try { executionId = JSON.parse(content).execution_id ?? null; } catch {}

let lastLogged = "";
let finalInfo = null;
const deadline = Date.now() + seconds * 1000;
while (Date.now() < deadline && executionId) {
  await new Promise((r) => setTimeout(r, 2000));
  const st = await rpc("tools/call", { name: "get_execution_status", arguments: { execution_id: executionId } });
  const text = st.result?.content?.[0]?.text ?? "";
  let info = null; try { info = JSON.parse(text); } catch {}
  const line = info ? `${info.status ?? "?"} progress=${info.progress ?? "?"}` : `unparsed: ${text.slice(0, 120)}`;
  if (line !== lastLogged) { console.log(`[${Math.round((Date.now() - t0) / 1000)}s] status: ${line}`); lastLogged = line; }
  if (info && ["success", "error", "failed", "canceled", "completed"].includes(String(info.status))) { finalInfo = info; break; }
}
console.log("output exists:", existsSync(outputTif), statSync(outputTif, { throwIfNoEntry: false })?.size ?? "-");
console.log("final:", JSON.stringify(finalInfo)?.slice(0, 500));
child.kill("SIGTERM");
await new Promise((r) => child.once("exit", r));
console.log("exit code:", child.exitCode, "dir:", dir);
