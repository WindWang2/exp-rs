// Diagnostic: which notifications fire for a dispatched task on the REAL
// process (loopback, no TLS) — with subscriptions on the execution URI and
// the virtual recent head; prints resources/list before/after.
import { spawn, execFileSync } from "node:child_process";
import { randomBytes } from "node:crypto";
import { fileURLToPath } from "node:url";
import { mkdtempSync, mkdirSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { McpBridge, HTTP_TRANSPORT_ENV, HTTP_TOKEN_FILE_ENV } from "../../../pi/mcp_bridge.ts";

const repoRoot = join(dirname(fileURLToPath(import.meta.url)), "..", "..", "..");
import { dirname } from "node:path";
const bin = join(repoRoot, ".build", "linux-dev", "sicnu_geo_rs");
const dir = mkdtempSync(join(tmpdir(), "r50-diag-"));
const home = join(dir, "home");
mkdirSync(home, { recursive: true });
execFileSync("gdal_create", [
  "-ot", "Float32", "-of", "GTiff", "-outsize", "16", "16", "-bands", "1",
  "-a_srs", "EPSG:4326", "-a_ullr", "116.0", "39.01", "116.01", "39.0",
  "-burn", "100", join(dir, "input.tif"),
], { stdio: "ignore" });
writeFileSync(join(dir, "input_MTL.txt"),
  "GROUP = LANDSAT_METADATA_FILE\n  SPACECRAFT_ID = \"LANDSAT_8\"\n  DATE_ACQUIRED = \"2027-01-01\"\n"
  + "  RADIANCE_MULT_BAND_1 = 2.0\n  RADIANCE_ADD_BAND_1 = -1.0\nEND_GROUP = LANDSAT_METADATA_FILE\nEND\n");

const token = randomBytes(32).toString("hex"); // throwaway per-run token, never logged
const tokenPath = join(dir, "mcp.token");
writeFileSync(tokenPath, `${token}\n`, { mode: 0o600 });

const child = spawn(bin, ["--mcp-http", "0", "--mcp-http-host", "127.0.0.1", "--mcp-http-token-file", tokenPath], {
  stdio: ["ignore", "pipe", "pipe"],
  env: { ...process.env, QT_QPA_PLATFORM: "offscreen", SICNU_MCP_WORKSPACE: dir, HOME: home,
    XDG_CONFIG_HOME: join(home, ".config"), XDG_DATA_HOME: join(home, ".local", "share"),
    XDG_CACHE_HOME: join(home, ".cache"), XDG_STATE_HOME: join(home, ".local", "state") },
});
const port = await new Promise((resolve, reject) => {
  let buffered = "";
  const deadline = setTimeout(() => reject(new Error("port timeout")), 60000);
  child.stdout.setEncoding("utf8");
  child.stdout.on("data", (chunk) => {
    buffered += chunk;
    let at = buffered.indexOf("\n");
    while (at >= 0) {
      const line = buffered.slice(0, at).trim(); buffered = buffered.slice(at + 1);
      const brace = line.indexOf("{");
      if (brace >= 0) { try { const p = JSON.parse(line.slice(brace)); if (Number.isInteger(p.mcp_http_port)) { clearTimeout(deadline); resolve(p.mcp_http_port); return; } } catch {} }
      at = buffered.indexOf("\n");
    }
  });
});

process.env[HTTP_TRANSPORT_ENV] = `http://127.0.0.1:${port}`;
process.env[HTTP_TOKEN_FILE_ENV] = tokenPath;
const notifications = [];
const bridge = new McpBridge(bin, [], {
  startupTimeoutMs: 60000, requestTimeoutMs: 60000,
  onNotification: (n) => { console.log("NOTIFICATION:", JSON.stringify(n).slice(0, 220)); notifications.push(n); },
});
await bridge.start();
const listBefore = await bridge.request("resources/list", {});
console.log("list before:", JSON.stringify(listBefore).slice(0, 200));
console.log("sub exec:", JSON.stringify(await bridge.request("resources/subscribe", { uri: "exp-rs://outputs/task-1" })));
// recent is not subscribable (typed); per-execution only

const submitted = JSON.parse((await bridge.request("tools/call", {
  name: "execute_algorithm",
  arguments: { algorithm_id: "rs:radiometric_calibration",
    parameters: { input: join(dir, "input.tif"), output: join(dir, "calibrated.tif"), unit: "radiance" } },
})).content?.[0]?.text ?? "{}");
console.log("submitted:", JSON.stringify(submitted));
const deadline = Date.now() + 30000;
let info = null;
while (Date.now() < deadline) {
  info = JSON.parse((await bridge.request("tools/call", { name: "get_execution_status",
    arguments: { execution_id: submitted.execution_id } })).content?.[0]?.text ?? "{}");
  if (["completed", "failed", "canceled"].includes(info.status)) break;
  await new Promise((r) => setTimeout(r, 250));
}
console.log("terminal:", info.status, "asset_id:", info.asset_id);
await new Promise((r) => setTimeout(r, 4000));
const listAfter = await bridge.request("resources/list", {});
console.log("list after:", JSON.stringify(listAfter).slice(0, 400));
if (info.asset_id) {
  const read = await bridge.request("resources/read", { uri: `exp-rs://outputs/${submitted.execution_id}/${info.asset_id}` });
  console.log("read ok:", Boolean(read?.contents?.[0]?.blob), "mime:", read?.contents?.[0]?.mimeType);
}
console.log("total notifications:", notifications.length);
bridge.stop();
child.kill("SIGTERM");
await new Promise((r) => child.once("exit", r));
console.log("dir:", dir);
