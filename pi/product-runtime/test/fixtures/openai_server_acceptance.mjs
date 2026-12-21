// Acceptance fixture for the "SDK 与模型兼容" acceptance row: a scripted,
// loopback-only OpenAI-compatible Chat Completions service whose responses
// cover the five scripted classes that row requires:
//   1. multi-turn            — an acc-loop run issues two model requests (the
//                              second one continues after the host tool
//                              result), and the session survives several
//                              prompts without re-creation;
//   2. streaming tool args   — tool-call arguments are always split across two
//                              SSE deltas (inherited from openai-server.mjs),
//                              so a complete tool.request proves the SDK
//                              reassembled the streamed fragments;
//   3. error                 — the acc-error scenario answers every request
//                              with an HTTP 429 provider refusal;
//   4. usage                 — every success response ends with a non-zero
//                              usage frame (30/20/50 tokens);
//   5. terminal              — finish_reason tool_calls/stop and the final
//                              data: [DONE] terminate every success stream.
// The scenario is selected by the model name ("acc-loop" / "acc-error"); no
// credentials or cloud calls are involved. Reuses the request guard, SSE
// writer and loopback binding of openai-server.mjs unchanged.
//
// CLI mode (consumed by scripts/pi_p4_acceptance.py --local-service):
//   node openai_server_acceptance.mjs
// prints exactly one readiness line {"origin":"http://127.0.0.1:<port>/v1"}
// on stdout, then serves until stdin closes or SIGTERM arrives.
import { isAbsolute, resolve } from "node:path";
import { pathToFileURL } from "node:url";
import { openAiFixture } from "./openai-server.mjs";

export const TOOL_NAME = "rs_spectral_index";
export const TOOL_ARGUMENTS = Object.freeze({
  input: "workspace/before.tif",
  output: "workspace/acceptance_ndvi.tif",
  index: "NDVI",
  red: 1,
  nir: 2,
});
export const ANSWER_TEXT = "Acceptance answer: the tool result arrived and was verified.";
export const USAGE_TOKENS = Object.freeze({ prompt: 30, completion: 20, total: 50 });

async function acceptanceHandler(body) {
  if (body.model === "acc-error") return { status: 429 };
  const sawToolResult = Array.isArray(body.messages) && body.messages.some((message) => message.role === "tool");
  if (body.model === "acc-loop" && !sawToolResult) {
    return { tool: { id: "call-acceptance-1", name: TOOL_NAME, arguments: { ...TOOL_ARGUMENTS } } };
  }
  return { text: ANSWER_TEXT };
}

export async function startAcceptanceServer() {
  return openAiFixture(acceptanceHandler);
}

const isMain = process.argv[1] && pathToFileURL(resolve(process.argv[1])).href === import.meta.url;
if (isMain) {
  if (!isAbsolute(process.argv[1])) {
    console.error("invoke the fixture with an absolute script path");
    process.exit(2);
  }
  const fixture = await startAcceptanceServer();
  process.stdout.write(JSON.stringify({ origin: fixture.baseUrl }) + "\n");
  let stopping = false;
  const shutdown = () => {
    if (stopping) return;
    stopping = true;
    fixture.close().then(() => process.exit(0), () => process.exit(1));
  };
  process.on("SIGTERM", shutdown);
  process.on("SIGINT", shutdown);
  process.stdin.on("end", shutdown);
  process.stdin.on("close", shutdown);
}
