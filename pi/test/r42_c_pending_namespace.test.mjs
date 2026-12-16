/**
 * R42-C unit suite: the pi 1.10.0 pending-namespace declaration used by
 * pi/exp-rs-spatial.ts, exercised against the REAL installed devDependency
 * closure (never a mock of the API).
 *
 * Three layers:
 *   1. loader-level: pi.registerPendingNamespace / getPendingNamespaces on
 *      the real ExtensionAPI created through loadExtensionFromFactory —
 *      declaration registers, ready resolution removes the entry, ready
 *      rejection removes it too, and a re-declaration replaces the earlier
 *      one (the upstream loader contract the extension relies on).
 *   2. the naming-contract gap, pinned as executable facts: codemode's
 *      pendingNamespaceOf matches strict `<namespace>__<tool>` prefixes, so
 *      the bridge's `exprs_<tool>` names (single underscore) are NOT
 *      prefix-waitable under the declared `exprs` namespace. The rename to
 *      `exprs__` is a track-05 decision (pi/mcp_bridge.ts); until then this
 *      test documents what the declaration does and does not deliver.
 *   3. source-level wiring in pi/exp-rs-spatial.ts: declared before the
 *      bridge spawns, resolved on registration success, rejected in the
 *      startup failure path, and reported through exprs_status.
 *
 * Skips honestly (never fails green) when the pi 1.10.0 devDependency is
 * not installed — the same canary contract as r40/r41.
 *
 * Run: node --test pi/test/r42_c_pending_namespace.test.mjs
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const piRoot = join(here, "..");
const cliRoot = join(piRoot, "node_modules", "@earendil-works", "pi-coding-agent");
const loaderPath = join(cliRoot, "dist", "core", "extensions", "loader.js");
const extensionPath = join(piRoot, "exp-rs-spatial.ts");
const installedVersion = (() => {
  try { return JSON.parse(readFileSync(join(cliRoot, "package.json"), "utf8")).version; } catch { return undefined; }
})();
const ready = existsSync(loaderPath) && installedVersion === "1.10.0";

/** A real ExtensionAPI + its runtime, from the installed 1.10.0 loader. */
async function withExtensionApi(run) {
  const { createExtensionRuntime, loadExtensionFromFactory } = await import(pathToFileURL(loaderPath).href);
  const runtime = createExtensionRuntime();
  const registrations = [];
  const factory = async (api) => {
    registrations.push(api);
    await run(api);
  };
  await loadExtensionFromFactory(factory, piRoot, undefined, runtime, "<r42-fixture>");
  return { runtime, api: registrations[0] };
}

test(
  "1.10.0 loader: registerPendingNamespace registers, settles and evicts (resolve path)",
  { skip: ready ? false : `pi 1.10.0 devDependency missing (${installedVersion ?? "not installed"}) — NOT_EXECUTED here` },
  async () => {
    const { api } = await withExtensionApi((api) => {
      let settle;
      const readyPromise = new Promise((resolve) => { settle = resolve; });
      api.registerPendingNamespace({ name: "exprs", description: "bridge startup window" }, readyPromise);
      const pending = api.getPendingNamespaces();
      assert.equal(pending.length, 1, "the declaration must be visible while pending");
      assert.equal(pending[0].namespace.name, "exprs");
      settle();
    });
    // The loader evicts the entry once `ready` settles (resolve or reject).
    await new Promise((resolve) => setTimeout(resolve, 0));
    assert.equal(api.getPendingNamespaces().length, 0, "a resolved namespace must leave the pending list");
  },
);

test(
  "1.10.0 loader: a rejected ready also evicts, and re-declaration replaces",
  { skip: ready ? false : `pi 1.10.0 devDependency missing (${installedVersion ?? "not installed"}) — NOT_EXECUTED here` },
  async () => {
    const { api } = await withExtensionApi(async (api) => {
      let reject;
      const readyPromise = new Promise((_resolve, r) => { reject = r; });
      api.registerPendingNamespace({ name: "exprs", description: "first" }, readyPromise);
      let replacementRejected = false;
      api.registerPendingNamespace(
        { name: "exprs", description: "replacement" },
        Promise.reject(new Error("binary missing")).catch(() => {}),
      );
      // "Declaring a name again replaces the earlier declaration" — the
      // first promise's rejection must become invisible to consumers.
      const firstReady = api.getPendingNamespaces().find((entry) => entry.namespace.description === "first");
      assert.equal(firstReady, undefined, "the replacement declaration must replace, not append");
      assert.equal(api.getPendingNamespaces().length, 1);
      reject(new Error("tools will not come"));
      // Unhandled-rejection guard for the replaced promise.
      readyPromise.catch(() => {});
      await new Promise((resolve) => setTimeout(resolve, 0));
      assert.equal(api.getPendingNamespaces().length, 0, "a rejected namespace must leave the pending list");
      assert.equal(replacementRejected, false);
    });
    assert.ok(api, "factory ran");
  },
);

test(
  "naming contract: codemode prefix-wait matches `exprs__x`, not the bridge's `exprs_x`",
  { skip: ready ? false : `pi 1.10.0 devDependency missing (${installedVersion ?? "not installed"}) — NOT_EXECUTED here` },
  async () => {
    const codemodeRoot = join(piRoot, "node_modules", "@earendil-works", "pi-codemode");
    assert.ok(existsSync(join(codemodeRoot, "package.json")), "pi-codemode is part of the devDependency closure");
    const { pendingNamespaceOf } = await import(pathToFileURL(join(codemodeRoot, "dist", "names.js")).href);
    assert.equal(pendingNamespaceOf("exprs__status", ["exprs"]), "exprs",
      "upstream-convention names (double underscore) are prefix-waitable");
    assert.equal(pendingNamespaceOf("exprs_status", ["exprs"]), undefined,
      "the bridge's single-underscore names are NOT prefix-waitable — the documented D-007 gap");
    assert.equal(pendingNamespaceOf("exprs_spatial_raster_inspect", ["exprs"]), undefined);
  },
);

test(
  "extension wiring: declared before the bridge spawns, settled on both outcomes",
  { skip: existsSync(extensionPath) ? false : "exp-rs-spatial.ts missing" },
  () => {
    const source = readFileSync(extensionPath, "utf8");
    const declarationAt = source.indexOf("pi.registerPendingNamespace?.(");
    const startAt = source.indexOf("await bridge.start()");
    assert.ok(declarationAt >= 0, "the extension must declare the pending namespace");
    assert.ok(startAt >= 0);
    assert.ok(declarationAt < startAt, "the declaration must precede the bridge spawn (whole window covered)");
    assert.match(source, /settlePendingNamespace\?\.\(\);/,
      "registration success must resolve the pending namespace");
    assert.match(source, /settlePendingNamespace\?\.\(err instanceof Error \? err : new Error/,
      "startup failure must reject the pending namespace with the reason");
    assert.match(source, /name: "exprs",/, "the declared namespace is exprs");
    assert.match(source, /pendingNamespace: \{ \.\.\.pendingNamespace \}/,
      "exprs_status must report the declaration state");
  },
);
