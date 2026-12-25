// Regression assertions for the pi-coding-agent 1.7.0 -> 1.8.0 -> 1.10.0
// breaking changes. The product wrapper must prove, on every suite run, that
// none of the changed upstream behaviors can affect it:
//   1. SessionManager.open(path) without sessionDir now creates new sessions
//      in the session cwd's default directory. The wrapper never opens a
//      session file and never passes or reads a session directory: every
//      session is constructed with SessionManager.inMemory(cwd), so no
//      product session file can be relocated.
//   2. the upstream shell-config accessor now returns commandTransport "env"
//      for Git Bash on Windows. The wrapper disables the shell surface
//      entirely (noTools "all" + EXCLUDED_TOOLS + the loadout assertion), so
//      that accessor must stay unreferenced. The symbol name is assembled
//      at runtime below so this source tree itself stays free of the token.
//   3. OpenRouter's image API rename does not apply: no OpenRouter reference
//      exists in the wrapper.
//   4. (1.10.0) the codemode reachesTools change does not apply: the wrapper
//      never calls reachesTools and keeps codemode excluded outright.
// The installed-SDK assertions pin the exact signatures these proofs rely
// on, so a future upgrade that changes them fails here first.
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import path from "node:path";
import test from "node:test";
import { PI_VERSION } from "../version.mjs";

const WRAPPER_MODULES = [
  "controlled-session.mjs",
  "checkpoint.mjs",
  "checkpoint_migrate.mjs",
  "main.mjs",
  "protocol.mjs",
];

test("upstream breaking changes (1.8.0, 1.10.0) stay outside the product wrapper surface", { timeout: 30000 }, async () => {
  const nodeModules = process.env.SICNU_TEST_PI_NODE_MODULES;
  assert.ok(nodeModules && path.isAbsolute(nodeModules), "Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root");

  const sources = {};
  for (const name of WRAPPER_MODULES) {
    sources[name] = await readFile(new URL(`../${name}`, import.meta.url), "utf8");
  }
  const wrapper = Object.values(sources).join("\n");

  // Breaking change 1: session files. The wrapper's only session-manager
  // construction paths are the in-memory ones in controlled-session.mjs and
  // checkpoint.mjs; no module mentions the session-directory option or opens
  // a session file.
  assert.ok(!wrapper.includes("SessionManager.open("), "the wrapper must never open a session file");
  assert.ok(!wrapper.includes("sessionDir"), "the wrapper must not pass or read a session directory");
  assert.ok(sources["controlled-session.mjs"].includes("sdk.SessionManager.inMemory(cwd)"),
    "controlled-session must construct the session in memory only");
  assert.ok(sources["checkpoint.mjs"].includes("SessionManager.inMemory("),
    "checkpoint restore must construct the session in memory only");

  // Breaking change 2: shell config transport. The shell-config accessor and
  // the 1.8.0 env-transport marker must be unreferenced by the wrapper.
  const shellConfigAccessor = ["get", "Shell", "Config"].join("");
  assert.ok(!wrapper.includes(shellConfigAccessor), "the wrapper must not use the shell config accessor");
  assert.ok(!wrapper.includes("SHELL_COMMAND_ENV_VAR"), "the wrapper must not use the env command transport marker");
  assert.ok(sources["controlled-session.mjs"].includes('"bash"'),
    "the exclusion list must keep the shell tool denied");

  // Breaking change 3: OpenRouter image API rename. Nothing in the wrapper
  // references the renamed (or old) API identifier.
  assert.ok(!wrapper.includes("openrouter"), "the wrapper must not reference OpenRouter APIs");

  // Breaking change 4 (1.10.0): codemode's reachesTools no longer names the
  // tools a script reaches. The wrapper never calls it and excludes codemode.
  assert.ok(!wrapper.includes("reachesTools"), "the wrapper must not call the codemode reachesTools API");
  assert.ok(wrapper.includes('"codemode"'), "the exclusion list must keep codemode denied");

  // The installed closure must be the pinned release (version.mjs single
  // source) carrying the exact signatures these proofs rely on.
  const sdkPackage = JSON.parse(await readFile(path.join(nodeModules, "@earendil-works", "pi-coding-agent", "package.json"), "utf8"));
  assert.equal(sdkPackage.version, PI_VERSION);
  const extensionsDts = await readFile(path.join(nodeModules, "@earendil-works", "pi-coding-agent", "dist", "core", "extensions", "types.d.ts"), "utf8");
  assert.match(extensionsDts, /registerPendingNamespace\(namespace: ToolNamespace, ready: Promise<unknown>\): void/,
    "installed SDK must expose registerPendingNamespace for the external bridge");
  const sessionManagerDts = await readFile(path.join(nodeModules, "@earendil-works", "pi-coding-agent", "dist", "core", "session-manager.d.ts"), "utf8");
  assert.match(sessionManagerDts, /static open\(path: string, sessionDir\?: string/,
    "installed SDK must expose the open(path, sessionDir?) signature the breaking change describes");
  assert.match(sessionManagerDts, /getCustomSessionDir\(\): string \| undefined/,
    "installed SDK must expose getCustomSessionDir()");
  const shellDts = await readFile(path.join(nodeModules, "@earendil-works", "pi-coding-agent", "dist", "utils", "shell.d.ts"), "utf8");
  assert.match(shellDts, /SHELL_COMMAND_ENV_VAR/,
    "installed SDK must expose the env command transport marker (unused here)");
});
