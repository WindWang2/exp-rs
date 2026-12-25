import path from "node:path";
import { pathToFileURL } from "node:url";

const root = process.argv[2];
const { ModelRuntime } = await import(pathToFileURL(path.join(root, "@earendil-works/pi-coding-agent/dist/index.js")).href);
const { InMemoryCredentialStore, InMemoryModelsStore } = await import(pathToFileURL(path.join(root, "@earendil-works/pi-ai/dist/index.js")).href);
const credentials = new InMemoryCredentialStore();
const hostProvider = "sicnu-lifecycle-fixture";
await credentials.modify(hostProvider, async () => ({ type: "api_key", key: "fixture-host-memory-key" }));
const verdict = {};
let envQueries = 0;
let fileQueries = 0;
const runtime = await ModelRuntime.create({
  credentials,
  modelsPath: null,
  modelsStore: new InMemoryModelsStore(),
  allowModelNetwork: false,
  refreshOnCreate: false,
  authContext: {
    async env() { envQueries += 1; return undefined; },
    async fileExists() { fileQueries += 1; return false; },
  },
});
runtime.registerProvider(hostProvider, {
  api: "openai-completions",
  baseUrl: "http://127.0.0.1:9/v1",
  models: [{
    id: "fixture-model",
    name: "Fixture model",
    reasoning: false,
    input: ["text"],
    cost: { input: 0, output: 0, cacheRead: 0, cacheWrite: 0 },
    contextWindow: 4096,
    maxTokens: 128,
  }],
});
await runtime.refresh({ allowNetwork: false });
verdict.created = (await runtime.getAvailable(hostProvider)).some((model) => model.id === "fixture-model");
verdict.authContextUsed = envQueries > 0 && fileQueries > 0;

// A credential write STARTED before dispose must survive it: pi-ai finishes a
// write whose request has already started (#11692), and dispose() itself
// resolves only after credential writes in progress have finished.
const write = runtime.setRuntimeApiKey(hostProvider, "fixture-rotated-key").then(
  () => true,
  () => false,
);
const disposeStarted = runtime.dispose().then(() => true, () => false);
const [writeSaved, disposeResolved] = await Promise.all([write, disposeStarted]);
verdict.credentialWriteSurvivedDispose = writeSaved;
verdict.disposeResolved = disposeResolved;
// The runtime key lives in the runtime credential layer: getProviderAuthStatus
// is the public readback that proves the write is present after dispose.
const authStatus = runtime.getProviderAuthStatus(hostProvider);
verdict.rotatedKeyDurable = authStatus.configured === true && authStatus.source === "runtime";

// After dispose the runtime's catalog/auth work stops: refresh reports the
// abort instead of doing work, and the state stays readable.
const postDisposeRefresh = await runtime.refresh({ allowNetwork: false }).then(
  (result) => result.aborted === true,
  () => false,
);
verdict.refreshStopsAfterDispose = postDisposeRefresh;
verdict.stateReadableAfterDispose = (await runtime.getAvailable(hostProvider)).some((model) => model.id === "fixture-model");
// Dispose is idempotent: a second call resolves without disturbing anything.
let secondDisposeResolved = false;
try { await runtime.dispose(); secondDisposeResolved = true; } catch { secondDisposeResolved = false; }
verdict.secondDisposeResolved = secondDisposeResolved;
console.log(JSON.stringify(verdict));
