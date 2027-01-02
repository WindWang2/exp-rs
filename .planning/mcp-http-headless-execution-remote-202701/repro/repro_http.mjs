// Throwaway Phase-0 reproduction harness (NOT a repo file; deleted with /tmp).
// Drives the real sicnu_geo_rs over MCP Streamable HTTP: initialize →
// execute_algorithm rs:radiometric_calibration → poll get_execution_status
// for up to N seconds; prints every state transition + artifact checks.
// Usage: node repro_http.mjs <binary> [seconds=75]
import { spawn } from "node:child_process";
import { execFileSync } from "node:child_process";
import { mkdtempSync, mkdirSync, existsSync, statSync, rmSync, copyFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";

const bin = process.argv[2];
const seconds = Number(process.argv[3] ?? 75);
if (!bin || !existsSync(bin)) {
  console.error("usage: node repro_http.mjs <sicnu_geo_rs> [seconds]");
  process.exit(2);
}

import { fileURLToPath } from "node:url";
import { dirname } from "node:path";
const repo = join(dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
const dir = mkdtempSync(join(tmpdir(), "r50-repro-"));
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
writeFileSync(join(ws, "input_MTL.txt"),
  "GROUP = LANDSAT_METADATA_FILE\n"
  + "  SPACECRAFT_ID = \"LANDSAT_8\"\n"
  + "  DATE_ACQUIRED = \"2027-01-01\"\n"
  + "  RADIANCE_MULT_BAND_1 = 2.0\n"
  + "  RADIANCE_ADD_BAND_1 = -1.0\n"
  + "END_GROUP = LANDSAT_METADATA_FILE\n"
  + "END\n");
const outputTif = join(ws, "out", "calibrated.tif");
mkdirSync(join(ws, "out"), { recursive: true });

const child = spawn(bin, ["--mcp-http", "0", "--mcp-http-host", "127.0.0.1"], {
  stdio: ["ignore", "pipe", "pipe"],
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
child.stderr.on("data", (c) => { stderrTail = (stderrTail + c).slice(-6000); });

const port = await new Promise((resolve, reject) => {
  let buffered = "";
  const deadline = setTimeout(() => reject(new Error("port announce timeout; stderr:\n" + stderrTail)), 60000);
  child.stdout.setEncoding("utf8");
  child.stdout.on("data", (chunk) => {
    buffered += chunk;
    let at = buffered.indexOf("\n");
    while (at >= 0) {
      const line = buffered.slice(0, at).trim();
      buffered = buffered.slice(at + 1);
      const brace = line.indexOf("{");
      if (brace >= 0) {
        try {
          const parsed = JSON.parse(line.slice(brace));
          if (Number.isInteger(parsed.mcp_http_port)) { clearTimeout(deadline); resolve(parsed.mcp_http_port); return; }
        } catch {}
      }
      at = buffered.indexOf("\n");
    }
  });
});

const base = `http://127.0.0.1:${port}/mcp`;
let nextId = 1;
let session = "";
async function rpc(method, params, { notify = false } = {}) {
  const body = { jsonrpc: "2.0", method, params };
  if (!notify) body.id = nextId++;
  const headers = { "Content-Type": "application/json" };
  if (session) headers["Mcp-Session-Id"] = session;
  const res = await fetch(base, { method: "POST", body: JSON.stringify(body), headers });
  const sid = res.headers.get("mcp-session-id");
  if (sid) session = sid;
  const text = await res.text();
  let json = null;
  try { json = text ? JSON.parse(text) : null; } catch {}
  return { status: res.status, json, text };
}

const init = await rpc("initialize", {
  protocolVersion: "2025-06-18",
  capabilities: {},
  clientInfo: { name: "r50-repro", version: "0" },
});
console.log("initialize:", init.status, JSON.stringify(init.json?.result?.protocolVersion ?? init.json?.error));
await rpc("notifications/initialized", {}, { notify: true });

const t0 = Date.now();
const call = await rpc("tools/call", {
  name: "execute_algorithm",
  arguments: {
    algorithm_id: "rs:radiometric_calibration",
    parameters: { input: inputTif, output: outputTif, unit: "radiance", gain: 1.0, bias: 0.0 },
  },
});
const content = call.json?.result?.content?.[0]?.text ?? "";
console.log("tools/call:", call.status, "elapsed_ms=", Date.now() - t0);
console.log("  content:", content.slice(0, 400));
let executionId = null;
try {
  const parsed = JSON.parse(content);
  executionId = parsed.execution_id ?? null;
} catch {}

const seen = new Map();
let lastLogged = "";
const deadline = Date.now() + seconds * 1000;
let finalInfo = null;
while (Date.now() < deadline) {
  await new Promise((r) => setTimeout(r, 2000));
  if (!executionId) break;
  const st = await rpc("tools/call", {
    name: "get_execution_status",
    arguments: { execution_id: executionId },
  });
  const text = st.json?.result?.content?.[0]?.text ?? "";
  let info = null;
  try { info = JSON.parse(text); } catch {}
  const statusLine = info ? `${info.status ?? "?"} progress=${info.progress ?? "?"}` : `unparsed: ${text.slice(0, 120)}`;
  if (statusLine !== lastLogged) {
    console.log(`[${Math.round((Date.now() - t0) / 1000)}s] status: ${statusLine}`);
    lastLogged = statusLine;
  }
  if (info && ["success", "error", "failed", "canceled", "completed"].includes(String(info.status))) {
    finalInfo = info;
    break;
  }
}
console.log("output exists:", existsSync(outputTif),
  statSync(outputTif, { throwIfNoEntry: false })?.size ?? "-");
console.log("final:", JSON.stringify(finalInfo)?.slice(0, 600));
console.log("stderr tail:\n" + stderrTail.split("\n").slice(-25).join("\n"));
child.kill("SIGTERM");
await new Promise((r) => child.once("exit", r));
console.log("exit code:", child.exitCode, "dir:", dir);
