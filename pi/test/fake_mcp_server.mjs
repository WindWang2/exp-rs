#!/usr/bin/env node
/**
 * Fake exp-rs MCP server for bridge lifecycle tests (#669).
 *
 * Spawned by McpBridge as: <this file> --mcp <counter-file>
 * - appends one line ("1") to the counter file on every spawn, so tests can
 *   assert exactly how many children were created.
 * - answers `initialize` and `tools/call` normally.
 * - a tools/call with arguments {crash: true} makes it exit(1) WITHOUT
 *   replying (simulates a child crash mid-run, the trigger from #669).
 *
 * Track 9 (mcp-surface-r4) additive modes, all opt-in via arguments so the
 * original triggers keep their exact shapes:
 * - --notify-log <path> (argv): every received notification is appended to
 *   the file as one JSON line (cancellation-count assertions).
 * - --hang-initialize (argv, no value): never answer `initialize` — the
 *   child spawns fine (counter still ticks) but the handshake hangs, so the
 *   bridge's startup deadline must fire and tear it down. The flag carries
 *   no value, so the last-argument counter detection below is unaffected.
 * - --hang-tool-calls (argv, no value): answer `initialize` normally but
 *   never answer `tools/call` — the per-request timeout must fire
 *   client-side, and (R18-C C05) the bridge must then send
 *   notifications/cancelled so server-side work stops too. Other methods
 *   still answer, so post-timeout bridge health is observable via ping.
 * - arguments {id_null_error: true}: instead of answering, emit an id:null
 *   JSON-RPC error frame (-32700, the server's unattributable parse-fault
 *   shape). The bridge must reject ALL pending requests on it and stay
 *   usable afterwards (R18-C C09).
 * - arguments {delay_ms}: reply late (abort-mid-flight races).
 * - arguments {error_shape: true}: reply with a structured tool error
 *   (isError + errorCode + errorCategory, the #645 passthrough contract).
 * - arguments {garbage_line: true}: emit a non-JSON stdout line before the
 *   valid response (framing-tolerance contract).
 * - arguments {huge: N}: reply with an N-char text (transport fidelity:
 *   the bridge must NOT truncate; MAX_RESULT_CHARS is the shell's budget).
 *
 * R25-C additive modes (generation-drift contract), opt-in via argv:
 * - --version-file <path> (argv): serverInfo.version is READ FROM the file
 *   at every `initialize`, so a test can rewrite it between a crash and the
 *   lazy respawn and assert the bridge observes the version drift.
 * - --tools-file <path> (argv): `tools/list` reads a JSON array of
 *   {name, description?, inputSchema?} from the file, so the catalog can
 *   change across generations the same way (R29-T03: inputSchema passes
 *   through so schema-level drift is testable). Absent/unreadable file →
 *   empty tool list.
 * - --die-if-exists <path> (argv): if the file EXISTS at spawn time, exit(1)
 *   immediately (before answering anything) — lets a test make the NEXT
 *   generation unstartable so the bridge's restart-failure path settles.
 *
 * R29-T03 additive modes:
 * - tools/list with `limit` (request params): pages the tools array with a
 *   numeric nextCursor continuation — the SAME opt-in pagination protocol
 *   the real server implements, so listAllTools is tested against real
 *   paging instead of single-page luck.
 * - arguments {retryable: B} with error_shape: the tool-error result's
 *   `retryable` field is B (default false) — the R29-T03 passthrough shape.
 * - arguments {json_result: V}: reply with text = JSON.stringify(V), the
 *   real server's single-text-JSON document shape (details mirror).
 * - arguments {structured: V}: reply with structuredContent = V plus a
 *   short text projection (native structured passthrough).
 * - arguments {resource_uri: "..."}: reply with a resource content item
 *   instead of text (content projection).
 */
import { appendFileSync, readFileSync, rmSync } from "node:fs";

const args = process.argv.slice(2);
function argAfter(flag) {
  const i = args.indexOf(flag);
  return i >= 0 && i + 1 < args.length ? args[i + 1] : undefined;
}
// The counter is the LAST argument that is neither a flag nor the notify
// log's value: it may ride directly after --mcp (legacy shape
// ["--mcp", counter]) or after other flag/value pairs
// (["--mcp", "--notify-log", path, counter]). The notify log rides its own
// "--notify-log <path>" pair.
const notifyLog = argAfter("--notify-log");
const versionFile = argAfter("--version-file");
const toolsFile = argAfter("--tools-file");
const dieIfExists = argAfter("--die-if-exists");
// R30-T05 drift-gate fixtures: --delay-tools-list <ms> slows every
// tools/list answer (the post-respawn catalog comparison is observably in
// flight when the first call arrives); --fail-tools-list-file <path> makes
// the NEXT tools/list answer a JSON-RPC error and then consumes the marker
// file, so exactly one comparison fails and a gate retry recovers.
const delayToolsListMs = Number(argAfter("--delay-tools-list"));
const failToolsListFile = argAfter("--fail-tools-list-file");
// R30-T05 wait-tool fixtures: --status-script <path> drives get_execution_status
// with a per-call sequence of {delay_ms?, json?|text?, isError?, errorCode?,
// errorCategory?, retryable?} entries (last repeats); --call-log <path>
// appends one JSON line per tools/call so tests can assert exactly which
// server calls a wait issued (e.g. a single cancel_execution on abort).
const statusScriptFile = argAfter("--status-script");
const callLogFile = argAfter("--call-log");
const hangInitialize = args.includes("--hang-initialize");
const hangToolCalls = args.includes("--hang-tool-calls");
// R43 (outputs-management phase-3 WP A) push fixtures, all opt-in:
// - --push-capabilities: the initialize result advertises the resources
//   subscribe capability ({resources: {subscribe: true}}) — the bridge's
//   push-capability detection contract. Without the flag the fake answers
//   the legacy empty capabilities object (fallback-polling class).
// - --push-trigger-uri <uri>: when resources/subscribe arrives for THIS uri,
//   emit a notifications/resources/updated frame for it BEFORE answering
//   (subscribe→push end-to-end, no test-side traffic injection).
// - --push-trigger-kind <kind>: the kind the trigger frame carries
//   (default "created"; an unknown kind drives the shell's ignore+count
//   contract for the r43 forward test).
// - --resources-file <path>: resources/list reads {resources: [...]} from
//   the file per request (the poll/list_changed diff source).
// - --delay-resources-list <ms>: slows every resources/list answer so a
//   test can rewrite the resources file before the shell's re-list lands.
// - --list-changed-after-list <n>: after answering the Nth resources/list,
//   emit notifications/resources/list_changed (the coalesced-collection
//   trigger, deterministic without test-side frame injection).
const pushCapabilities = args.includes("--push-capabilities");
const pushTriggerUri = argAfter("--push-trigger-uri");
const pushTriggerKind = argAfter("--push-trigger-kind") ?? "created";
const resourcesFile = argAfter("--resources-file");
const delayResourcesListMs = Number(argAfter("--delay-resources-list"));
const listChangedAfterRaw = argAfter("--list-changed-after-list");
const listChangedAfterList = Number.isFinite(Number(listChangedAfterRaw))
  ? Number(listChangedAfterRaw)
  : -1;
let resourcesListCount = 0;
// The counter must not collide with the VALUE of any flag/value pair.
const pairValues = new Set([
  notifyLog, versionFile, toolsFile, dieIfExists, failToolsListFile,
  statusScriptFile, callLogFile, pushTriggerUri, pushTriggerKind, resourcesFile,
  Number.isFinite(delayToolsListMs) && delayToolsListMs > 0 ? String(delayToolsListMs) : undefined,
  Number.isFinite(delayResourcesListMs) && delayResourcesListMs > 0 ? String(delayResourcesListMs) : undefined,
  Number.isFinite(listChangedAfterList) && listChangedAfterList > 0 ? listChangedAfterRaw : undefined,
]);
let statusScript = null;
let statusScriptIndex = 0;
if (statusScriptFile) {
  try {
    statusScript = JSON.parse(readFileSync(statusScriptFile, "utf8"));
  } catch {
    statusScript = null;
  }
}
const counterPath = [...args]
  .reverse()
  .find((a) => !a.startsWith("--") && !pairValues.has(a));
appendFileSync(counterPath, "1\n");
// --die-if-exists: a poisoned generation dies before the handshake so the
// bridge's restart-failure path settles (R25-C typed-error contract).
if (dieIfExists) {
  try {
    readFileSync(dieIfExists);
    process.exit(1);
  } catch {
    // file absent → healthy generation
  }
}

let buffer = "";
process.stdin.setEncoding("utf8");
process.stdin.on("data", (chunk) => {
  buffer += chunk;
  let newline = buffer.indexOf("\n");
  while (newline >= 0) {
    const line = buffer.slice(0, newline).trim();
    buffer = buffer.slice(newline + 1);
    if (line) handle(line);
    newline = buffer.indexOf("\n");
  }
});

function send(msg) {
  process.stdout.write(JSON.stringify(msg) + "\n");
}

function handle(line) {
  let msg;
  try {
    msg = JSON.parse(line);
  } catch {
    return;
  }
  if (msg.id === undefined || msg.id === null) {
    // Notification: record it when a notify log was requested, so tests
    // can assert exactly how many notifications/cancelled arrived (#645).
    if (notifyLog) {
      try {
        appendFileSync(notifyLog, JSON.stringify(msg) + "\n");
      } catch {
        // best-effort only
      }
    }
    return;
  }
  if (msg.method === "initialize") {
    // --hang-initialize: spawn + counter still work; the handshake reply is
    // withheld forever, so the bridge-side startup deadline is what settles.
    if (hangInitialize) return;
    // --version-file: the version is read per-handshake so a test can
    // rewrite it between generations (R25-C version-drift contract).
    let version = "0";
    if (versionFile) {
      try {
        version = readFileSync(versionFile, "utf8").trim() || "0";
      } catch {
        // unreadable/absent → keep the default
      }
    }
    send({
      jsonrpc: "2.0",
      id: msg.id,
      result: {
        protocolVersion: "2024-11-05",
        capabilities: pushCapabilities ? { resources: { subscribe: true } } : {},
        serverInfo: { name: "fake", version },
      },
    });
    return;
  }
  if (msg.method === "resources/subscribe") {
    // --push-trigger-uri: a subscription for THIS uri pushes one
    // notifications/resources/updated before the empty-result answer
    // (subscribe→push end-to-end for the r43 forward contract).
    if (pushTriggerUri && msg.params?.uri === pushTriggerUri) {
      const segments = String(pushTriggerUri)
        .replace("exp-rs://outputs/", "")
        .split("/");
      send({
        jsonrpc: "2.0",
        method: "notifications/resources/updated",
        params: {
          uri: pushTriggerUri,
          kind: pushTriggerKind,
          executionId: segments[0] ?? "",
          assetId: segments[1] ?? "",
        },
      });
    }
    send({ jsonrpc: "2.0", id: msg.id, result: {} });
    return;
  }
  if (msg.method === "resources/unsubscribe") {
    send({ jsonrpc: "2.0", id: msg.id, result: {} });
    return;
  }
  if (msg.method === "resources/list") {
    // --resources-file: {resources: [...]} read per ANSWER (delayed answers
    // must observe the file as-of the answer, not as-of the request — the
    // deterministic --delay-resources-list pairing for list_changed tests).
    // Absent/unreadable → no key. The list_changed emission (count-based)
    // rides the SAME deferred step so it lands after the answer.
    let answered = false;
    const answerList = () => {
      if (answered) return;
      answered = true;
      const emit = () => {
        let resources;
        if (resourcesFile) {
          try {
            resources = JSON.parse(readFileSync(resourcesFile, "utf8")).resources;
          } catch {
            resources = undefined;
          }
        }
        const result = resources === undefined ? {} : { resources };
        send({ jsonrpc: "2.0", id: msg.id, result });
        resourcesListCount++;
        // AFTER the answer lands: the shell's next re-list sees the
        // rewritten file (the --delay-resources-list pairing).
        if (resourcesListCount === listChangedAfterList) {
          send({ jsonrpc: "2.0", method: "notifications/resources/list_changed", params: {} });
        }
      };
      if (Number.isFinite(delayResourcesListMs) && delayResourcesListMs > 0) {
        setTimeout(emit, delayResourcesListMs);
      } else {
        emit();
      }
    };
    answerList();
    return;
  }
  if (msg.method === "tools/list") {
    // --fail-tools-list-file: answer THIS request with a JSON-RPC error and
    // consume the marker so only one listing fails per marker write.
    if (failToolsListFile) {
      try {
        readFileSync(failToolsListFile);
        rmSync(failToolsListFile);
        send({
          jsonrpc: "2.0",
          id: msg.id,
          error: { code: -32000, message: "tools/list failed (fixture)" },
        });
        return;
      } catch {
        // marker absent → healthy listing
      }
    }
    // --tools-file: JSON array of {name, description?, inputSchema?} read
    // per-request so the catalog can drift across generations (R25-C
    // catalog-drift contract). Absent/unreadable → empty list (never a
    // fake catalog).
    let tools = [];
    if (toolsFile) {
      try {
        tools = JSON.parse(readFileSync(toolsFile, "utf8"));
      } catch {
        tools = [];
      }
    }
    // R29-T03: the real server's opt-in pagination — page only when the
    // caller sends limit, continue via numeric nextCursor, -1/absent = end.
    // --delay-tools-list defers the answer so a test can observe the
    // comparison in flight (applies to every page alike).
    const answer = (result) => {
      if (Number.isFinite(delayToolsListMs) && delayToolsListMs > 0) {
        setTimeout(() => send({ jsonrpc: "2.0", id: msg.id, result }), delayToolsListMs);
      } else {
        send({ jsonrpc: "2.0", id: msg.id, result });
      }
    };
    const limit = Number(msg.params?.limit);
    if (Number.isFinite(limit) && limit > 0) {
      const cursor = Number(msg.params?.cursor ?? 0) || 0;
      const page = tools.slice(cursor, cursor + limit);
      const result = { tools: page, count: page.length, total: tools.length, cursor };
      if (cursor + limit < tools.length) result.nextCursor = cursor + limit;
      answer(result);
      return;
    }
    answer({ tools });
    return;
  }
  if (msg.method === "tools/call") {
    // --hang-tool-calls: the handshake completed, so the bridge is healthy;
    // every tools/call is then withheld forever — the client-side request
    // timeout is the only way the call settles (R18-C C05 trigger).
    if (hangToolCalls) return;
    const a = msg.params ?? {};
    const args = a.arguments ?? {};
    if (callLogFile) {
      try {
        appendFileSync(callLogFile, JSON.stringify({ name: a.name ?? null, at: Date.now() }) + "\n");
      } catch {
        // best-effort only
      }
    }
    // --status-script: scripted get_execution_status responses (R30-T05).
    if (a.name === "get_execution_status" && statusScript) {
      const entries = statusScript.get_execution_status;
      if (Array.isArray(entries) && entries.length) {
        const entry = entries[Math.min(statusScriptIndex, entries.length - 1)];
        statusScriptIndex++;
        const reply = () => {
          if (entry?.text !== undefined) {
            send({ jsonrpc: "2.0", id: msg.id, result: { content: [{ type: "text", text: entry.text }] } });
          } else if (entry?.isError) {
            send({
              jsonrpc: "2.0", id: msg.id,
              result: {
                content: [{ type: "text", text: entry?.message ?? "status failed" }],
                isError: true,
                ...(entry?.errorCode ? { errorCode: entry.errorCode } : {}),
                ...(entry?.errorCategory ? { errorCategory: entry.errorCategory } : {}),
                ...(entry?.retryable !== undefined ? { retryable: entry.retryable } : {}),
              },
            });
          } else {
            send({
              jsonrpc: "2.0", id: msg.id,
              result: { content: [{ type: "text", text: JSON.stringify(entry?.json ?? { status: "running" }) }] },
            });
          }
        };
        const delay = Number(entry?.delay_ms);
        if (Number.isFinite(delay) && delay > 0) setTimeout(reply, delay);
        else reply();
        return;
      }
    }
    // R43: test-side notification injection — the server emits unsolicited
    // notifications/resources/* frames (no id) and still answers the call.
    // emit_notification = one frame; emit_notifications = burst (storm).
    if (args.emit_notification) {
      const n = args.emit_notification;
      send({
        jsonrpc: "2.0",
        method: n.method ?? "notifications/resources/updated",
        params: n.params ?? {},
      });
    }
    if (Array.isArray(args.emit_notifications)) {
      // ONE write for the whole burst: a real notification storm lands as a
      // single pipe read on the bridge side, and the r43 storm contract
      // needs that same all-at-once arrival to be deterministic (the FIFO
      // cap decides, not pipe chunking).
      const frames = args.emit_notifications
        .map((n) =>
          JSON.stringify({
            jsonrpc: "2.0",
            method: n.method ?? "notifications/resources/updated",
            params: n.params ?? {},
          }) + "\n",
        )
        .join("");
      process.stdout.write(frames);
    }
    if (args.id_null_error) {
      // Unattributable protocol fault: id:null errors cannot be matched to
      // a request, so the bridge must fail EVERY pending call (and must not
      // treat the frame as a notification to silently drop).
      send({ jsonrpc: "2.0", id: null, error: { code: -32700, message: "Parse error" } });
      return;
    }
    if (a.crash || args.crash) {
      // Crash mid-run without replying — the exact #669 trigger shape.
      process.exit(1);
    }
    if (a.flood || args.flood) {
      // F-PI-1 trigger shape: >32 MiB of bytes with NO terminating newline,
      // then normal operation. A bridge that only fails fast stays zombied —
      // every later response glues onto the runaway line.
      process.stdout.write("x".repeat(33 * 1024 * 1024));
      send({ jsonrpc: "2.0", id: msg.id, result: { content: [{ type: "text", text: "ok" }] } });
      return;
    }
    if (Number.isFinite(args.delay_ms) && args.delay_ms > 0) {
      setTimeout(() => {
        send({ jsonrpc: "2.0", id: msg.id, result: { content: [{ type: "text", text: "late" }] } });
      }, args.delay_ms);
      return;
    }
    if (args.error_shape) {
      send({
        jsonrpc: "2.0",
        id: msg.id,
        result: {
          content: [{ type: "text", text: "boom: invalid parameters" }],
          isError: true,
          errorCode: "E_TEST_SHAPE",
          errorCategory: "test",
          retryable: args.retryable === true,
        },
      });
      return;
    }
    if (args.json_result !== undefined) {
      // R29-T03: the real server's shape — ONE text content holding a JSON
      // document; the shell mirrors it into machine-readable details.
      send({
        jsonrpc: "2.0",
        id: msg.id,
        result: { content: [{ type: "text", text: JSON.stringify(args.json_result) }] },
      });
      return;
    }
    if (args.structured !== undefined) {
      send({
        jsonrpc: "2.0",
        id: msg.id,
        result: {
          content: [{ type: "text", text: "short projection" }],
          structuredContent: args.structured,
        },
      });
      return;
    }
    if (typeof args.resource_uri === "string") {
      send({
        jsonrpc: "2.0",
        id: msg.id,
        result: {
          content: [{ type: "resource", resource: { uri: args.resource_uri, text: "resource body" } }],
        },
      });
      return;
    }
    if (args.garbage_line) {
      process.stdout.write("}\x00not json at all {{\n");
      send({ jsonrpc: "2.0", id: msg.id, result: { content: [{ type: "text", text: "ok" }] } });
      return;
    }
    if (Number.isFinite(args.huge) && args.huge > 0) {
      send({ jsonrpc: "2.0", id: msg.id, result: { content: [{ type: "text", text: "y".repeat(args.huge) }] } });
      return;
    }
    send({ jsonrpc: "2.0", id: msg.id, result: { content: [{ type: "text", text: "ok" }] } });
    return;
  }
  send({ jsonrpc: "2.0", id: msg.id, result: {} });
}
