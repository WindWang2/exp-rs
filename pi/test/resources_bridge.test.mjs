/**
 * Outputs management bridge tests (GOAL 05 / WP-B): the exp-rs shell must
 * (a) bridge the `asset` category by default so asset:list_outputs /
 * asset:export / asset:discard reach the Pi agent, and (b) project the MCP
 * resources/* protocol methods as two shell-owned Pi tools
 * (exprs_list_output_resources / exprs_read_output_resource) that register
 * unconditionally — before any bridge can fail, same rule as exprs_status.
 *
 * Run: node --test pi/test/resources_bridge.test.mjs
 *
 * Source-level assertions follow surface_snapshot.test.mjs's established
 * pattern (the shell is imported under node type-stripping elsewhere; the
 * registration path itself needs a live binary, which e2e hosts cover).
 */
import { test } from "node:test";
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { join, dirname } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const piDir = join(here, "..");
const shellSource = readFileSync(join(piDir, "exp-rs-spatial.ts"), "utf8");

function defaultCategories() {
  const match = shellSource.match(
    /EXP_RS_TOOL_CATEGORIES\s*\?\?\s*\n?\s*"([^"]+)"/,
  );
  assert.ok(match, "EXP_RS_TOOL_CATEGORIES default not found in the shell");
  return match[1]
    .split(",")
    .map((c) => c.trim().toLowerCase())
    .filter(Boolean);
}

test("the asset family is bridged by default", () => {
  assert.ok(
    defaultCategories().includes("asset"),
    "default EXP_RS_TOOL_CATEGORIES must include 'asset' (asset:list_outputs / asset:export / asset:discard)",
  );
});

for (const piName of ["exprs_list_output_resources", "exprs_read_output_resource"]) {
  test(`${piName} is registered by the shell`, () => {
    assert.ok(
      shellSource.includes(`name: "${piName}"`),
      `${piName} must be registered as a shell-owned Pi tool`,
    );
  });
}

test("the resources tools ride the MCP resources/* protocol methods", () => {
  assert.ok(
    shellSource.includes('"resources/list"'),
    "exprs_list_output_resources must call resources/list",
  );
  assert.ok(
    shellSource.includes('"resources/read"'),
    "exprs_read_output_resource must call resources/read",
  );
});

test("resources tools register unconditionally (before any bridge start)", () => {
  // Same shell-owned rule as exprs_status: registration must not sit behind
  // `await bridge.start()` or the `if (!bin)` early return, so a failed
  // bridge still exposes the tools (calls then fail loudly, exprs_status
  // explains why).
  const statusIdx = shellSource.indexOf("registerStatusTool();");
  const resourcesIdx = shellSource.indexOf("registerResourcesTools();");
  const noBinIdx = shellSource.indexOf('bridge: no binary found');
  const startIdx = shellSource.indexOf("await bridge.start();");
  assert.ok(statusIdx >= 0 && resourcesIdx >= 0 && noBinIdx >= 0 && startIdx >= 0);
  assert.ok(
    resourcesIdx > statusIdx && resourcesIdx < noBinIdx && resourcesIdx < startIdx,
    "registerResourcesTools() must be called beside registerStatusTool(), before the binary/start gates",
  );
});

test("the read tool documents the blob cap and the manifest fallback", () => {
  const readToolIdx = shellSource.indexOf('name: "exprs_read_output_resource"');
  assert.ok(readToolIdx > 0);
  const description = shellSource.slice(readToolIdx, readToolIdx + 1_500);
  assert.ok(description.includes("8 MiB"), "description must state the 8 MiB blob cap");
  assert.ok(description.includes("manifest"), "description must mention the large-file manifest fallback");
  assert.ok(
    description.includes("exp-rs://outputs/recent"),
    "description must advertise the virtual recent resource",
  );
});
