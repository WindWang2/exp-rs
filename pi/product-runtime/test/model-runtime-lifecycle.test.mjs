// ModelRuntime lifecycle on the pinned SDK: create, dispose(), and credential
// durability across dispose (#11692 semantics on 1.11.0). The wrapper never
// retires a model runtime mid-process — this test pins the upstream behavior
// the product's per-session runtime ownership relies on.
import assert from "node:assert/strict";
import { spawn } from "node:child_process";
import { mkdtemp, rm } from "node:fs/promises";
import { tmpdir } from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import test from "node:test";

const fixture = fileURLToPath(new URL("./model-runtime-lifecycle-fixture.mjs", import.meta.url));

test("ModelRuntime create, dispose and credential-write durability on the pinned SDK", { timeout: 90000 }, async (t) => {
  const nodeModules = process.env.SICNU_TEST_PI_NODE_MODULES;
  if (!nodeModules || !path.isAbsolute(nodeModules)) {
    // Unmet prerequisite, not a regression: a host without the locked Pi SDK
    // stage must skip honestly instead of failing the suite. scripts/local-gate.sh
    // keys on the marker line below to report the skip separately from failures.
    console.log("# SKIP reason=prerequisite-unmet var=SICNU_TEST_PI_NODE_MODULES");
    t.skip("Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root (the @earendil-works stage) to run this test");
    return;
  }
  const temporaryRoot = path.resolve(tmpdir());
  const workspace = await mkdtemp(path.join(temporaryRoot, "sicnu-pi-lifecycle-"));
  try {
    const home = path.join(workspace, "home");
    const temporary = path.join(workspace, "temp");
    const environment = {
      PATH: path.dirname(process.execPath),
      HOME: home,
      USERPROFILE: home,
      APPDATA: path.join(home, "AppData", "Roaming"),
      LOCALAPPDATA: path.join(home, "AppData", "Local"),
      XDG_CONFIG_HOME: path.join(home, ".config"),
      TEMP: temporary,
      TMP: temporary,
      PI_OFFLINE: "1",
    };
    for (const name of ["SystemRoot", "WINDIR"]) {
      if (process.env[name]) environment[name] = process.env[name];
    }
    const result = await new Promise((resolve, reject) => {
      const child = spawn(process.execPath, [fixture, nodeModules], {
        cwd: workspace,
        env: environment,
        windowsHide: true,
        stdio: ["ignore", "pipe", "pipe"],
      });
      let output = "";
      let errors = "";
      const timeout = setTimeout(() => child.kill(), 75000);
      child.stdout.setEncoding("utf8").on("data", (chunk) => { output += chunk; });
      child.stderr.setEncoding("utf8").on("data", (chunk) => { errors += chunk; });
      child.once("error", (error) => { clearTimeout(timeout); reject(error); });
      child.once("close", (code, signal) => {
        clearTimeout(timeout);
        if (code !== 0) {
          reject(new Error(`Lifecycle fixture exited ${code ?? signal}: ${errors}`));
          return;
        }
        try { resolve(JSON.parse(output)); } catch (error) { reject(error); }
      });
    });

    assert.equal(result.created, true, "The pinned SDK must create a usable runtime with a registered host provider");
    assert.equal(result.authContextUsed, true, "ModelRuntime.create must consult the injected AuthContext resolvers");
    assert.equal(result.credentialWriteSurvivedDispose, true, "A credential write started before dispose must complete");
    assert.equal(result.disposeResolved, true, "dispose() must resolve once credential writes in progress finished");
    assert.equal(result.rotatedKeyDurable, true, "The rotated runtime API key must be durable after dispose");
    assert.equal(result.refreshStopsAfterDispose, true, "Catalog refresh must stop after dispose");
    assert.equal(result.stateReadableAfterDispose, true, "Dispose must not corrupt the provider state");
    assert.equal(result.secondDisposeResolved, true, "dispose() must be idempotent");
  } finally {
    assert.equal(path.dirname(path.resolve(workspace)), temporaryRoot, "Cleanup must stay under the owned temporary root");
    assert.ok(path.basename(workspace).startsWith("sicnu-pi-lifecycle-"), "Cleanup target must be this fixture's directory");
    await rm(workspace, { recursive: true, force: true });
  }
});
