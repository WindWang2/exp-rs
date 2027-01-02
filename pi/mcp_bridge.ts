/**
 * Minimal newline-delimited JSON-RPC client for the exp-rs MCP server,
 * extracted from exp-rs-spatial.ts so the lifecycle can be unit-tested
 * without the Pi extension host (#669/#706).
 *
 * Uses only erasable TypeScript syntax (no parameter properties, enums, or
 * namespaces) so Node's native type-stripping can import it directly.
 */
import { spawn, type ChildProcess } from "node:child_process";
import { readFileSync } from "node:fs";
// tls-and-push WP-B (D-6): the transport lives on the built-in modules, not
// global fetch — only node:https can take a pinned CA at runtime without a
// third-party dependency.
import {
  request as nodeHttpRequest,
  type ClientRequest,
  type RequestOptions,
} from "node:http";
import { request as nodeHttpsRequest } from "node:https";
import { X509Certificate } from "node:crypto";

/** Max characters of a tool result kept (tail preserved). */
export const MAX_RESULT_CHARS = 50_000;
export const REQUEST_TIMEOUT_MS = 10 * 60 * 1000;
export const STARTUP_TIMEOUT_MS = 30 * 1000;
/** Inbound response-line cap in UTF-8 BYTES (desync detector — the server's
 * own line cap is 4 MiB, so a runaway buffer means stdio framing broke).
 * Byte-based like the outbound guard: JS string .length counts UTF-16 code
 * units and under-reports a CJK flood by up to 3x. */
export const MAX_LINE_BUFFER_BYTES = 32 * 1024 * 1024;
/** Inbound notification backpressure cap (outputs-management phase-3, GOAL
 * default 4): at most 256 notifications wait for the handler between read
 * ticks. Overflow drops the OLDEST queued frame and counts it — a storm
 * must never wedge the stdout read loop, and the drop is observable
 * (droppedNotifications) instead of silent. */
export const NOTIFICATION_QUEUE_CAP = 256;

/** One inbound server notification, forwarded verbatim (outputs-management
 * phase-3 WP A: notifications/resources/* reach the shell through this
 * seam instead of being dropped at the framing layer). */
export interface BridgeNotification {
  method: string;
  params: any;
}
/** The server's stdin line cap (McpServer kMaxMcpLine, 4 MiB). A request
 * payload larger than this is answered by a -32700 id:null error — which the
 * server cannot attribute to any single request, so the bridge-side handling
 * rejects ALL pending requests. Refusing the oversized request BEFORE it is
 * written keeps the failure to that one call (R14-C FIX-4). */
export const MAX_OUTBOUND_LINE_BYTES = 4 * 1024 * 1024;

/** Typed bridge-failure codes (R25-C). Every error the BRIDGE itself creates
 * carries one (err.bridgeError + err.retryable) so Pi classifies
 * retryability without parsing prose — the same rationale as the tool-level
 * errorCode/errorCategory passthrough (#645). Server-originated JSON-RPC
 * errors are NOT retyped: they already carry their own code/data. */
export const BRIDGE_ERRORS = {
  /** Child died mid-conversation; the lazy respawn makes a retry sane. */
  CHILD_EXITED: "CHILD_EXITED",
  /** A crash-triggered (or failed-start) respawn failed; the next request
   * retries the start automatically, so retrying is allowed. */
  RESTART_FAILED: "RESTART_FAILED",
  /** Spawn-class failure (ENOENT/EACCES/EFTYPE) — the binary itself. */
  LAUNCH_FAILED: "LAUNCH_FAILED",
  /** Per-request deadline fired; notifications/cancelled was already sent
   * so server-side work stopped too (R18-C C05). */
  REQUEST_TIMEOUT: "REQUEST_TIMEOUT",
  /** >32 MiB inbound line: stdio framing desynced; the child is killed and
   * the next request lazy-respawns (F-PI-1). */
  STREAM_DESYNC: "STREAM_DESYNC",
  /** Outbound payload exceeds the server's 4 MiB line cap. NOT retryable
   * as-is: the caller must split the argument or use a file path. */
  PAYLOAD_TOO_LARGE: "PAYLOAD_TOO_LARGE",
  /** Explicit stop(); terminal — the bridge is never resurrected. */
  BRIDGE_STOPPED: "BRIDGE_STOPPED",
  /** Caller aborted via AbortSignal; server-side cancel is fired when the
   * request was already dispatched (a pre-dispatch abort has no rpc id). */
  ABORTED: "ABORTED",
  /** Dispatch refused: the tool's live schema drifted from the schema this
   * Pi session registered (changed/removed on the current generation).
   * NOT retryable — the registration is fixed for the session; restart it.
   * (R30-T05: drift used to be reported only, never enforced.) */
  SCHEMA_DRIFT: "SCHEMA_DRIFT",
  /** Dispatch refused: the live generation's catalog comparison has not
   * settled (pending or failed); retry after the comparison lands. */
  SCHEMA_UNVERIFIED: "SCHEMA_UNVERIFIED",
  /** GOAL 01 WP D: EXP_RS_MCP_HTTP names something that is not a loopback
   * http URL. NOT retryable — the configuration itself is wrong, and the
   * bridge deliberately does NOT fall back to spawning a child. */
  HTTP_ENDPOINT_INVALID: "HTTP_ENDPOINT_INVALID",
  /** tls-and-push WP-B: EXP_RS_MCP_HTTP_CA_FILE is set but the file is
   * missing or holds no parseable PEM certificate. NOT retryable — a
   * configuration error; the bridge deliberately does NOT fall back to the
   * system trust store for an https endpoint. */
  HTTP_CA_INVALID: "HTTP_CA_INVALID",
} as const;
export type BridgeErrorCode = (typeof BRIDGE_ERRORS)[keyof typeof BRIDGE_ERRORS];

/** One bridge-thrown error with its typed classification attached. */
export function bridgeFailure(
  message: string,
  code: BridgeErrorCode,
  retryable: boolean,
): Error {
  const err = new Error(message);
  (err as any).bridgeError = code;
  (err as any).retryable = retryable;
  return err;
}

/** GOAL 01 WP D (wiring follow-up): when this env var names a loopback
 * Streamable HTTP endpoint (`http://127.0.0.1:<port>`, `http://localhost:<port>`,
 * `http://[::1]:<port>` — or the same hosts over `https://`, tls-and-push
 * WP-B), the bridge drives that endpoint instead of
 * spawning `--mcp` child processes. Unset/empty → stdio, byte-for-byte
 * unchanged. Anything else → a typed configuration error (never a silent
 * fallback to spawning). */
export const HTTP_TRANSPORT_ENV = "EXP_RS_MCP_HTTP";

/** GOAL 04 WP-D (outputs-mcp-http-sessions-auth-202612): when set together
 * with EXP_RS_MCP_HTTP, names a bearer token file (the server-side
 * McpHttpAuth contract: one trailing newline tolerated). The client reads
 * it ONCE at construction and sends `Authorization: Bearer <token>` on
 * every HTTP request; the token bytes never appear in logs or error
 * messages. Unset → no Authorization header. With stdio (EXP_RS_MCP_HTTP
 * unset) the variable is ignored entirely — the default path stays
 * byte-for-byte unchanged. */
export const HTTP_TOKEN_FILE_ENV = "EXP_RS_MCP_HTTP_TOKEN_FILE";

/** tls-and-push WP-B (ADR 0225): when set together with EXP_RS_MCP_HTTP
 * naming an `https://` endpoint, the file supplies the ONLY trust anchor
 * (a PEM certificate or bundle) — the system store is never consulted for
 * that endpoint. Missing/unparseable is a typed constructor error (every
 * request fails before leaving the process), never a silent fallback. The
 * variable is ignored for http:// endpoints and with stdio. The bytes are
 * validated, never logged. */
export const HTTP_CA_FILE_ENV = "EXP_RS_MCP_HTTP_CA_FILE";

/** tls-and-push WP-C (Autonomy default #1): the SSE channel's reconnect
 * backoff ladder — start at 250 ms, double per consecutive failure, cap at
 * 30 s. The ladder resets once the stream has proven alive (first frame
 * delivered), not on response headers — a flapping endpoint that answers
 * 200 and closes immediately must not pin the client at the floor. */
export const HTTP_SSE_BACKOFF_START_MS = 250;
export const HTTP_SSE_BACKOFF_MAX_MS = 30_000;

/** tls-and-push WP-C: deadline for the SSE GET's response headers. The
 * stream itself has no timeout once established (it is long-lived by
 * design), but a server that accepts and never answers would otherwise
 * strand the channel silently — this converts the stall into a normal
 * drop that the backoff reconnect handles. */
export const HTTP_SSE_RESPONSE_TIMEOUT_MS = 30_000;

/** Minimum token length and the byte contract check shared with the
 * server's McpHttpAuth (ADR 0222 §4): every byte visible ASCII. Returns the
 * reason string for a violating token, null for an acceptable one — the
 * reason never contains the bytes. */
const HTTP_TOKEN_MIN_BYTES = 16;
export function tokenContractViolation(token: string): string | null {
  if (token.length < HTTP_TOKEN_MIN_BYTES) return "shorter than the minimum token length";
  for (let index = 0; index < token.length; index++) {
    const code = token.charCodeAt(index);
    if (code < 0x21 || code > 0x7e) return "contains whitespace or non-visible-ASCII bytes";
  }
  return null;
}

const HTTP_LOOPBACK_HOSTS = new Set(["127.0.0.1", "localhost", "[::1]", "::1"]);

/** tls-and-push WP-B: reads and validates a PEM CA file (the ONLY trust
 * anchor for an https endpoint). Every PEM CERTIFICATE block must parse
 * (node's X509Certificate throws on garbage — the typed refusal the GOAL
 * demands instead of a silent system-trust fallback). Returns the raw PEM
 * buffer on success (node:https takes it verbatim as `ca`). */
function loadCaFile(path: string): { ca: Buffer; error: null } | { ca: null; error: string } {
  let content: Buffer;
  try {
    content = readFileSync(path);
  } catch (err) {
    return { ca: null, error: err instanceof Error ? err.message : String(err) };
  }
  const text = content.toString("utf8");
  const blocks = text.match(/-----BEGIN CERTIFICATE-----[\s\S]*?-----END CERTIFICATE-----/g) ?? [];
  if (blocks.length === 0) return { ca: null, error: "no PEM CERTIFICATE block found" };
  for (const block of blocks) {
    try {
      new X509Certificate(Buffer.from(block));
    } catch {
      return { ca: null, error: "contains an unparseable PEM certificate" };
    }
  }
  return { ca: content, error: null };
}

/** WHATWG URL normalization drops a default port (`:80` for http), so the
 * normalized `url.port` cannot tell whether the user wrote one. Inspect the
 * original authority instead; userinfo is stripped first and IPv6 brackets
 * are handled explicitly (#2974). */
function rawAuthorityHasExplicitPort(raw: string): boolean {
  const schemeEnd = raw.trim().indexOf("://");
  if (schemeEnd < 0) return false;
  let authority = raw.trim().slice(schemeEnd + 3).split(/[/?#]/, 1)[0];
  const userinfoEnd = authority.lastIndexOf("@");
  if (userinfoEnd >= 0) authority = authority.slice(userinfoEnd + 1);
  if (authority.startsWith("[")) {
    const bracketEnd = authority.indexOf("]");
    if (bracketEnd < 0) return false;
    return /^:\d+$/.test(authority.slice(bracketEnd + 1));
  }
  return /:\d+$/.test(authority);
}

/** Invariant: a valid URL → {endpoint, error: null}; unset/empty →
 * {endpoint: null, error: null} (stdio stays); anything else →
 * {endpoint: null, error: <typed reason>}. tls-and-push WP-B: `https://`
 * selects TLS. headless-execution track (ADR 0227) supersedes the old
 * loopback-for-both-schemes rule (tls-and-push DECISIONS D-8): `http://`
 * stays loopback-only, while a non-loopback `https://` host is accepted
 * ONLY when a CA file is configured (`EXP_RS_MCP_HTTP_CA_FILE` — the
 * pinned anchor is what makes a named remote host trustworthy; hostname
 * verification follows node:https' default rules, nothing allow-listed).
 * A non-loopback https WITHOUT the CA file is a typed refusal so the
 * failure never silently rides system trust. */
export function parseHttpEndpoint(
  raw: string | undefined,
  options: { caFileSet: boolean } = { caFileSet: false },
): { endpoint: URL | null; error: string | null } {
  if (raw === undefined || raw === "") return { endpoint: null, error: null };
  let url: URL;
  try {
    url = new URL(raw);
  } catch {
    return { endpoint: null, error: `${HTTP_TRANSPORT_ENV} is not a valid URL: ${raw}` };
  }
  if (url.protocol !== "http:" && url.protocol !== "https:") {
    return {
      endpoint: null,
      error: `${HTTP_TRANSPORT_ENV} must be an http:// or https:// URL (got ${url.protocol})`,
    };
  }
  if (!HTTP_LOOPBACK_HOSTS.has(url.hostname.toLowerCase())) {
    if (url.protocol === "https:" && options.caFileSet) {
      // TLS + pinned CA: accept the named host. Certificate identity is
      // checked by node:https against this CA (SAN hostname/IP), which is
      // the only trust path — plaintext remote hosts never reach here.
    } else if (url.protocol === "https:") {
      return {
        endpoint: null,
        error: `${HTTP_TRANSPORT_ENV} points at a non-loopback https host (${url.hostname}); `
          + `set ${HTTP_CA_FILE_ENV} to a PEM certificate/bundle that anchors it — without a `
          + `pinned CA a named remote host is not accepted`,
      };
    } else {
      return {
        endpoint: null,
        error: `${HTTP_TRANSPORT_ENV} must point at loopback (127.0.0.1, localhost, ::1); got ${url.hostname}`,
      };
    }
  }
  if (!rawAuthorityHasExplicitPort(raw)) {
    return {
      endpoint: null,
      error: `${HTTP_TRANSPORT_ENV} must carry an explicit port (form: http://127.0.0.1:<port>)`,
    };
  }
  // The env var names the server's ORIGIN. `sicnu_geo_rs --mcp-http` serves
  // exactly one endpoint, /mcp (McpHttpBridge Options.endpointPath), and
  // answers any other path with 404 "unknown endpoint" — so an empty or
  // root path is normalized onto it (found by the real-entry test: the raw
  // origin `http://127.0.0.1:<port>` posted to `/` and got that 404). An
  // explicit non-root path is kept as given.
  if (url.pathname === "" || url.pathname === "/") url.pathname = "/mcp";
  return { endpoint: url, error: null };
}

/** Identity + drift report for one completed handshake (R25-C). The shell
 * uses previousServerInfo to detect a respawn onto a DIFFERENT binary
 * version and re-list the tool catalog (stale registerTool sets are
 * otherwise undetectable — the bridge respawns transparently). */
export interface GenerationInfo
{
  generation: number;
  serverInfo: any;
  previousServerInfo: any;
}

export type Pending = {
  resolve: (value: any) => void;
  reject: (err: Error) => void;
  timer: NodeJS.Timeout;
};

/** node:http(s) request options of one HTTP transport call (tls-and-push
 * WP-B: the transport moved off global fetch — only node:https takes a
 * pinned CA at runtime without a third-party dependency). Built by
 * McpBridge.httpRequestOptions, the single place the endpoint, scheme and
 * CA pinning are enforced; no call site builds its own options. */
type HttpEndpointOptions = {
  method: "POST" | "DELETE" | "GET";
  headers: Record<string, string>;
};

/** MCP ids contain ":" which some providers reject; sanitize for Pi/OpenAI.
 * Lives beside the bridge (not in the extension shell) so the mapping is
 * importable — and therefore contract-testable — from node --test
 * (pi/test/surface_snapshot.test.mjs pins it against the surface snapshot). */
export function piToolName(mcpName: string): string {
  return "exprs_" + mcpName.replace(/[^a-zA-Z0-9_-]/g, "_");
}

/** The family (category) of an MCP tool id: the text before the first ':';
 * unprefixed ids are protocol-level "meta" tools. Consumed by the shell's
 * registration filter and pinned by pi/test/surface_snapshot.test.mjs
 * against the shared surface snapshot (single source, same reason as
 * piToolName). */
export function toolCategory(mcpName: string): string {
  if (!mcpName.includes(":")) return "meta";
  return mcpName.split(":", 1)[0];
}

/** Canonical JSON serialization with recursively sorted object keys, so two
 * structurally equal schemas compare equal as strings (R29-T03 schema-drift
 * detection). Key order in a tools/list response is not a semantic signal —
 * without canonicalization a reordered-but-equal schema would be reported
 * as drift. Arrays keep their order (order IS semantic in JSON arrays). */
export function stableStringify(value: unknown): string {
  return JSON.stringify(sortKeysRecursive(value));
}

function sortKeysRecursive(value: unknown): unknown {
  if (Array.isArray(value)) return value.map(sortKeysRecursive);
  if (value !== null && typeof value === "object") {
    const sorted: Record<string, unknown> = {};
    for (const key of Object.keys(value as Record<string, unknown>).sort()) {
      sorted[key] = sortKeysRecursive((value as Record<string, unknown>)[key]);
    }
    return sorted;
  }
  return value;
}

/** Consume the server's OPT-IN tools/list pagination to the end (R29-T03):
 * the server pages only when the caller sends `limit`; it then answers with
 * a numeric `nextCursor` continuation. This helper never invents a cursor —
 * without a `nextCursor` in the response it stops after page one — but when
 * one IS present it follows it so a catalog comparison never sees a partial
 * page. Bounded: a server looping on the same cursor exhausts the page
 * budget instead of hanging the drift check. */
export async function listAllTools(
  bridge: McpBridge,
  options: { includeSchemas?: boolean; pageSize?: number } = {},
  signal?: AbortSignal,
): Promise<any[]> {
  const tools: any[] = [];
  let cursor: number | undefined;
  for (let page = 0; page < 1000; page++) {
    const params: Record<string, unknown> = {};
    if (options.includeSchemas) params.includeSchemas = true;
    // pageSize opts INTO the server's paging (a future server may also page
    // by default); without it the server returns everything in one page.
    if (typeof options.pageSize === "number" && options.pageSize > 0)
      params.limit = options.pageSize;
    if (cursor !== undefined) params.cursor = cursor;
    const res = await bridge.request("tools/list", params, signal);
    const batch = Array.isArray(res?.tools) ? res.tools : [];
    tools.push(...batch);
    const next = res?.nextCursor;
    if (typeof next !== "number" || !(next >= 0)) break;
    if (next === cursor) break; // same cursor twice: server bug, refuse to loop
    cursor = next;
  }
  return tools;
}

/** Poll-interval clamp for the wait tool (R21-C F4): the model controls
 * poll_interval_ms, and 0/negative/non-finite values used to hit setTimeout
 * directly — an event-loop-speed poll storm for the whole timeout window,
 * where even the deadline check `Date.now() + interval > deadline` can
 * never fire early with interval <= 0. Floor 100 ms, ceiling 60 s, default
 * 1 s when absent or unusable. Exported beside piToolName so the shell
 * imports it and node --test pins it (single source, same reason). */
export const POLL_INTERVAL_FLOOR_MS = 100;
export const POLL_INTERVAL_CEILING_MS = 60_000;
export function clampPollIntervalMs(
  value: number | undefined,
  fallback = 1_000,
): number {
  if (typeof value !== "number" || !Number.isFinite(value)) return fallback;
  return Math.min(
    POLL_INTERVAL_CEILING_MS,
    Math.max(POLL_INTERVAL_FLOOR_MS, Math.floor(value)),
  );
}

/** Tail-keeping truncation for tool results: the caller sees HOW MUCH was
 * dropped (never a silent cut), and the tail — the part agents act on —
 * survives. Track 9: moved here for the same single-source reason as
 * piToolName; the shell imports it. */
export function truncateTail(text: string, max = MAX_RESULT_CHARS): string {
  if (text.length <= max) return text;
  const cut = text.length - max;
  return `[… ${cut} characters truncated, tail kept …]\n${text.slice(cut)}`;
}

/** Live bridges, so the (single) process-exit hook tears all of them down.
 * Extension reload used to leak the previous child for the whole session
 * because start() re-registered `process.on("exit")` per spawn and Pi never
 * invoked an unload hook (#645). */
export const activeBridges = new Set<McpBridge>();
let exitHookInstalled = false;
export function installExitHook(): void {
  if (exitHookInstalled) return;
  exitHookInstalled = true;
  // During exit, timers never fire, so stop()'s SIGKILL escalation cannot
  // run. Best-effort teardown: destroy stdin (the server exits on stdin
  // EOF) and escalate to SIGKILL IMMEDIATELY — a child that ignores
  // SIGTERM while wedged in Qt teardown would otherwise outlive this
  // process as an unreapable orphan holding the workflow run's flock
  // (observed in the R25-C crash→resume E2E: a lingering host made
  // resume_workflow refuse "owned by a live process" against a session
  // that no longer exists). SIGKILL here is safe: the bridge is already
  // unreachable, so there is nothing graceful left to flush.
  process.on("exit", () => {
    // SIGKILL FIRST: stop() removes the bridge from activeBridges and nulls
    // its child reference, so a second loop would iterate zero bridges —
    // the killNow() escalation was dead code and a SIGTERM-ignoring child
    // still leaked (R2 P2-1).
    for (const bridge of activeBridges) bridge.killNow();
    for (const bridge of activeBridges) bridge.stop();
  });
}

/** Session teardown: stop every live bridge so no child outlives the session.
 * The standalone CLI disposes its runtime (emitting `session_shutdown`) and
 * then relies on the event loop draining — it never calls process.exit(). The
 * bridge child holds open stdio pipes, so without this the exit hook above is
 * unreachable (the loop it would run in never drains). */
export function stopAllBridges(): void {
  for (const bridge of [...activeBridges]) bridge.stop();
}

export class McpBridge {
  private child: ChildProcess | null = null;
  private nextId = 1;
  private pending = new Map<number, Pending>();
  private buffer = "";
  private bufferBytes = 0;
  private startError: string | null = null;
  private exited = false;
  private stopped = false;
  private stderrTail = "";
  /** In-flight start, so concurrent requests after a crash share ONE
   * respawn instead of each forking its own child (#669). */
  private starting: Promise<void> | null = null;
  /** Circuit-breaker accounting (absorbed from the exp-rs-spatial.ts copy):
   * a child dying within 10s of spawn is a fast crash; 5 in a row disables
   * lazy respawn instead of looping. */
  private lastSpawnAt = 0;
  private fastCrashCount = 0;
  private lastExitError: string | null = null;
  /** Handshake identity of the CURRENT generation (R25-C): captured from
   * the initialize response so a respawn onto a different binary version is
   * observable instead of silently absorbed. Null before the first
   * successful handshake. */
  private serverInfoValue: any = null;
  private protocolVersionValue: string | null = null;
  /** Number of completed handshakes (successful generations), R25-C. */
  private generationsValue = 0;
  /** Fired after every completed handshake (including the first). */
  private onGeneration?: (info: GenerationInfo) => void;
  /** Fired for every forwarded inbound notification (WP A). Fixed at
   * construction so there is never a window where frames drop silently. */
  private onNotification?: (notification: BridgeNotification) => void;
  /** Backpressure queue for inbound notifications (GOAL default 4):
   * FIFO between the read loop and the async drain, capped at
   * NOTIFICATION_QUEUE_CAP with drop-oldest accounting. Cleared on every
   * generation change — a respawned child must never replay stale frames. */
  private notificationQueue: BridgeNotification[] = [];
  private notificationDrainScheduled = false;
  private receivedNotificationsValue = 0;
  private droppedNotificationsValue = 0;
  private handlerFailuresValue = 0;
  /** The CURRENT generation's server capabilities from the initialize
   * result (null before the first handshake). `resources.subscribe` drives
   * the shell's push vs fallback-polling choice (WP A). */
  private serverCapabilitiesValue: any = null;

  /** GOAL 01 WP D: non-null when EXP_RS_MCP_HTTP selects the loopback
   * Streamable HTTP transport; the stdio child fields stay null and none of
   * the child paths run. A misconfigured value keeps this null and sets
   * httpConfigError — requests fail typed instead of falling back. */
  private httpEndpoint: URL | null = null;
  private httpConfigError: string | null = null;
  /** The typed code httpStart answers with when httpConfigError is set
   * (HTTP_ENDPOINT_INVALID by default; HTTP_CA_INVALID for a broken CA
   * file — tls-and-push WP-B). */
  private httpConfigErrorCode: BridgeErrorCode = "HTTP_ENDPOINT_INVALID";
  private httpSessionId: string | null = null;
  private httpInitialized = false;
  /** GOAL 04 WP-D: bearer token from HTTP_TOKEN_FILE_ENV (read once at
   * construction, one trailing newline trimmed). Sent as `Authorization:
   * Bearer <token>` on every HTTP call; null when no token source is
   * configured. Never logged — errors name the file path, not the bytes. */
  private httpToken: string | null = null;
  /** tls-and-push WP-B: the PEM bytes of HTTP_CA_FILE_ENV — the ONLY trust
   * anchor for an https endpoint (never the system store). Null = system
   * trust (no CA file given). Read and validated once at construction;
   * the bytes are never logged. */
  private httpCaCertificates: Buffer | null = null;
  /** tls-and-push WP-C: this session's SSE channel state. The channel
   * opens right after the initialize handshake mints a session, feeds
   * every notifications/* frame into the SAME dispatch path the stdio
   * transport uses (onNotificationFrame), reconnects with an exponential
   * backoff carrying Last-Event-ID, and closes — without a reconnect —
   * when the session ends (DELETE / 404 / stop). */
  private httpSseRequest: ClientRequest | null = null;
  private httpSseLastEventId: string | null = null;
  private httpSseReconnectTimer: NodeJS.Timeout | null = null;
  private httpSseBackoffMs = HTTP_SSE_BACKOFF_START_MS;
  /** True from httpCloseSseChannel on: the session is over, no reconnect. */
  private httpSseClosed = true;

  readonly bin: string;
  readonly extraArgs: string[];
  readonly startupTimeoutMs: number;
  readonly requestTimeoutMs: number;

  constructor(
    bin: string,
    extraArgs: string[],
    options: {
      startupTimeoutMs?: number;
      requestTimeoutMs?: number;
      onGeneration?: (info: GenerationInfo) => void;
      onNotification?: (notification: BridgeNotification) => void;
    } = {},
  ) {
    this.bin = bin;
    this.extraArgs = extraArgs;
    this.startupTimeoutMs = options.startupTimeoutMs ?? STARTUP_TIMEOUT_MS;
    this.requestTimeoutMs = options.requestTimeoutMs ?? REQUEST_TIMEOUT_MS;
    this.onGeneration = options.onGeneration;
    this.onNotification = options.onNotification;
    // GOAL 01 WP D: transport selection happens at construction so a bad
    // EXP_RS_MCP_HTTP value fails every request typed (startError surfaces
    // in exprs_status) instead of spawning a child nobody asked for.
    const httpCaPath = process.env[HTTP_CA_FILE_ENV];
    const httpSelection = parseHttpEndpoint(process.env[HTTP_TRANSPORT_ENV], {
      caFileSet: httpCaPath !== undefined && httpCaPath !== "",
    });
    if (httpSelection.error) {
      this.httpConfigError = httpSelection.error;
      this.startError = httpSelection.error;
    } else {
      this.httpEndpoint = httpSelection.endpoint;
    }
    // GOAL 04 WP-D: the token file is read exactly once, here — no hot
    // reload (the server re-reads only on restart either side). A failure
    // is a typed configuration error on the same channel as a bad endpoint:
    // every request fails before leaving the process. Only the HTTP
    // transport reads it; with stdio the env var is ignored. The byte
    // contract mirrors the server's McpHttpAuth (≥ 16 bytes, visible ASCII
    // 0x21..0x7E after trimming ONE trailing newline): a token with an
    // interior CR/LF/NUL would otherwise make fetch() throw a TypeError
    // whose message embeds the full `Bearer <secret>` (review #2 F2) —
    // refused here, and the error names the path, never the bytes.
    if (this.httpEndpoint !== null) {
      const tokenPath = process.env[HTTP_TOKEN_FILE_ENV];
      if (tokenPath !== undefined && tokenPath !== "") {
        try {
          let token = readFileSync(tokenPath, "utf8");
          if (token.endsWith("\n")) token = token.slice(0, -1);
          if (token.endsWith("\r")) token = token.slice(0, -1);
          const contractError = tokenContractViolation(token);
          if (contractError) throw new Error(contractError);
          this.httpToken = token;
        } catch (err) {
          const reason = err instanceof Error ? err.message : String(err);
          this.httpConfigError =
            `${HTTP_TOKEN_FILE_ENV} must name a token file meeting the byte contract ` +
            `(got ${tokenPath}): ${reason}`;
          this.startError = this.httpConfigError;
        }
      }
      // tls-and-push WP-B: the CA file is read and validated ONCE here.
      // A missing or unparseable file is a typed constructor error on the
      // same channel as a bad endpoint — every request fails before
      // leaving the process, and when a CA file IS set an https endpoint
      // never falls back to the system trust store (Autonomy default #2;
      // a loopback https endpoint with NO CA file set uses the default
      // trust store — pre-existing ADR 0225 behavior). Only meaningful
      // for https endpoints; ignored for http and stdio.
      if (httpCaPath !== undefined && httpCaPath !== "" && this.httpEndpoint.protocol === "https:") {
        const loaded = loadCaFile(httpCaPath);
        if (loaded.error !== null) {
          this.httpConfigError =
            `${HTTP_CA_FILE_ENV} must name a file of parseable PEM certificates ` +
            `(got ${httpCaPath}): ${loaded.error}`;
          this.httpConfigErrorCode = BRIDGE_ERRORS.HTTP_CA_INVALID;
          this.startError = this.httpConfigError;
        } else {
          this.httpCaCertificates = loaded.ca;
        }
      }
    }
    installExitHook();
    activeBridges.add(this);
  }

  get error(): string | null {
    return this.startError;
  }

  /** The CURRENT generation's serverInfo ({name, version}) from the last
   * completed initialize handshake; null before the first (R25-C). */
  get serverInfo(): any {
    return this.serverInfoValue;
  }

  /** The CURRENT generation's protocolVersion string; null before the first
   * completed handshake (R25-C). */
  get protocolVersion(): string | null {
    return this.protocolVersionValue;
  }

  /** Count of completed handshakes — increments on every successful
   * (re)spawn, so a value >1 means the child crashed and was replaced
   * (R25-C drift observability). */
  get generations(): number {
    return this.generationsValue;
  }

  /** The CURRENT generation's capabilities object from the initialize
   * result; null before the first completed handshake (WP A). */
  get serverCapabilities(): any {
    return this.serverCapabilitiesValue;
  }

  /** True when the CURRENT generation advertised the MCP resources
   * subscribe capability (`resources.subscribe === true`) — the push vs
   * fallback-polling selector for the shell's subscription tools (WP A). */
  get pushCapable(): boolean {
    return this.serverCapabilitiesValue?.resources?.subscribe === true;
  }

  /** Lifetime count of inbound notification frames received (all methods,
   * including ones the shell ignores — WP A diagnostics). */
  get receivedNotifications(): number {
    return this.receivedNotificationsValue;
  }

  /** Lifetime count of notifications dropped by the backpressure cap
   * (oldest-first). > 0 means the handler could not keep up with a burst;
   * exprs_status surfaces it (WP A storm contract). */
  get droppedNotifications(): number {
    return this.droppedNotificationsValue;
  }

  /** Lifetime count of handler exceptions — a throwing consumer is
   * contained per frame and counted, never crashes the read loop (WP A). */
  get handlerFailures(): number {
    return this.handlerFailuresValue;
  }

  /** Idempotent lifecycle entry: a healthy child short-circuits, concurrent
   * callers share one in-flight start, and after a crash exactly one
   * respawn happens per start batch (#669). */
  start(): Promise<void> {
    if (this.stopped) {
      return Promise.reject(
        bridgeFailure("exp-rs MCP bridge was stopped", BRIDGE_ERRORS.BRIDGE_STOPPED, false),
      );
    }
    // GOAL 01 WP D: HTTP transport — "start" is the initialize handshake
    // over POST (no child to spawn). A misconfigured endpoint rejects here
    // with the typed HTTP_ENDPOINT_INVALID error.
    if (this.httpSelected) {
      if (this.httpInitialized) return Promise.resolve();
      if (this.starting) return this.starting;
      this.starting = this.httpStart().finally(() => {
        this.starting = null;
      });
      return this.starting;
    }
    if (this.starting) return this.starting;
    if (this.child && !this.exited) return Promise.resolve();
    this.starting = this.spawnAndInitialize().finally(() => {
      this.starting = null;
    });
    return this.starting;
  }

  private async spawnAndInitialize(): Promise<void> {
    // Startup-race guard (absorbed from the exp-rs-spatial.ts copy): if a
    // previous spawn's child is somehow still alive (e.g. an initialize
    // timeout left it hanging with exited=false), kill it before spawning a
    // replacement — otherwise it blocks every respawn while its stdio goes
    // nowhere. terminateChild, not a bare kill(): a hung child ignoring
    // SIGTERM would keep its pipe handles open forever.
    if (this.child && !this.exited) {
      this.terminateChild(this.child);
    }
    this.lastSpawnAt = Date.now();
    // Clear the crash latch BEFORE any await: the initialize request below
    // flows through request(), which re-reads this.exited to decide whether
    // it needs another start(). Leaving the latch set across that await is
    // what made every post-crash request re-enter start() and fork children
    // in an unbounded microtask loop (#669).
    this.exited = false;
    this.startError = null;
    // AS-011 (#1802): the child is a local tool server, not a shell — it
    // needs PATH/HOME/locale/tmp and the project's own SICNU_*/QT_*
    // settings, nothing else. Forwarding the WHOLE launcher environment
    // leaked every secret the host happened to carry (API keys, tokens,
    // credentials) into a process the model drives tool calls through.
    const envAllow =
      /^(PATH|HOME|USER|LOGNAME|SHELL|LANG|LANGUAGE|LC_[A-Z_]+|TZ|TERM|TMPDIR|TEMP|TMP|XDG_[A-Z_]+|SICNU_[A-Z0-9_]+|QT_[A-Z0-9_]+|SYSTEMROOT|SYSTEMDRIVE|WINDIR|COMSPEC|PATHEXT|PROCESSOR_ARCHITECTURE|NUMBER_OF_PROCESSORS|USERPROFILE|APPDATA|LOCALAPPDATA|PROGRAMDATA|PROGRAMFILES|PROGRAMFILES\(X86\)|COMMONPROGRAMFILES|ALLUSERSPROFILE|HOMEDRIVE|HOMEPATH|USERDOMAIN)$/;
    const childEnv: Record<string, string> = {};
    for (const [k, v] of Object.entries(process.env)) {
      if (v !== undefined && envAllow.test(k)) childEnv[k] = v;
    }
    // The desktop binary resolves its own Qt/QGIS stack; inherited launcher
    // library paths (AppImage mounts, snap/flatpak) break its plugins.
    delete childEnv.LD_LIBRARY_PATH;
    childEnv.QT_QPA_PLATFORM = "offscreen";

    // A desync kill leaves unread bytes in the OLD child's pipe; they must
    // never glue onto the new generation's frames (F-PI-1 replay bug):
    // reset the framing buffer and drop stdout chunks from any generation
    // that is no longer current.
    this.buffer = "";
    this.bufferBytes = 0;
    // Same replay reason: queued notifications of a dead generation must
    // not drain into the new one (WP A) — subscriptions are per-server-
    // process state and the new generation knows nothing about them. The
    // discarded frames count as dropped, so received == delivered + dropped
    // stays a verifiable invariant across respawns too (R2-9).
    this.droppedNotificationsValue += this.notificationQueue.length;
    this.notificationQueue = [];
    // Same replay reason as buffer: a new generation must not report the
    // PREVIOUS child's crash output in its own exit error.
    this.stderrTail = "";
    const child = (this.child = spawn(this.bin, ["--mcp", ...this.extraArgs], {
      stdio: ["pipe", "pipe", "pipe"],
      env: childEnv,
    }));
    this.child.stdout!.setEncoding("utf8");
    this.child.stdout!.on("data", (chunk) => {
      if (this.child !== child) return; // stale generation
      this.onStdout(chunk);
    });
    // spawn() reports late ENOENT/EACCES via an "error" event, not a throw.
    const spawnFailure = new Promise<never>((_, reject) => {
      child.once("error", (err) => {
        this.startError = `Failed to launch ${this.bin}: ${err?.message ?? err}`;
        reject(bridgeFailure(this.startError, BRIDGE_ERRORS.LAUNCH_FAILED, false));
      });
    });

    // Keep a stderr tail so a child crash is diagnosable from exprs_status
    // and the exit error (Qt/QGIS plugin failures precede most crashes).
    child.stderr!.setEncoding("utf8");
    child.stderr!.on("data", (chunk: string) => {
      if (this.child !== child) return;
      this.stderrTail = (this.stderrTail + chunk).slice(-4000);
    });
    // Persistent handler: once("error") left later child errors unhandled
    // (EventEmitter throws on an "error" event with no listener).
    child.on("error", (err) => {
      if (this.child !== child) return; // stale event from a previous child
      // The spawn-failure listener above records the more specific
      // "Failed to launch <bin>: ..." first; don't clobber it with the
      // generic wording — it is what exprs_status surfaces.
      this.startError ??= `exp-rs MCP server error: ${err?.message ?? err}`;
    });
    const spawned = this.child;
    this.child.on("exit", (code) => {
      // Only the CURRENT generation's exit may flip bridge state: a stale
      // child killed by a later spawn must not reject the new child's
      // in-flight calls (review R-B5).
      if (this.child !== spawned) return;
      this.exited = true;
      const tail = this.stderrTail.trim();
      const err = bridgeFailure(
        `exp-rs MCP server exited (code ${code})${tail ? `; stderr tail:\n${tail}` : ""}`,
        BRIDGE_ERRORS.CHILD_EXITED,
        true,
      );
      this.lastExitError = err.message;
      // Circuit-breaker accounting: a child dying within 10s of spawn is a
      // fast crash; 5 in a row disables lazy respawn instead of looping.
      if (Date.now() - this.lastSpawnAt < 10_000) this.fastCrashCount++;
      else this.fastCrashCount = 0;
      for (const p of this.pending.values()) {
        clearTimeout(p.timer);
        p.reject(err);
      }
      this.pending.clear();
    });
    child.stdin!.on("error", () => {});
    // Process-exit teardown is installed once at module level (see
    // installExitHook) - registering it here stacked a listener per
    // (re)spawn and MaxListeners-warned after ~10 respawns (#645).

    // Startup deadline: a child that spawns but hangs during Qt/QGIS init
    // must not stall extension load for the full 10-minute request timeout.
    let cancelStartupDeadline: () => void = () => {};
    const startupDeadline = new Promise<never>((_, reject) => {
      const t = setTimeout(
        () =>
          reject(
            new Error(
              `exp-rs MCP server did not initialize within ${this.startupTimeoutMs / 1000}s`,
            ),
          ),
        this.startupTimeoutMs,
      );
      cancelStartupDeadline = () => clearTimeout(t);
      spawnFailure.catch(() => {}).finally(() => clearTimeout(t));
    });
    let generationInfo: GenerationInfo | null = null;
    try {
      const initResult = await Promise.race([
        this.sendRequest(child, "initialize", {
          protocolVersion: "2024-11-05",
          capabilities: {},
          clientInfo: { name: "pi-exp-rs-spatial", version: "1.0.0" },
        }),
        spawnFailure,
        startupDeadline,
      ]);
      // R25-C: capture the handshake identity so generation drift (a
      // respawn onto a rebuilt/older binary) is observable — the response
      // used to be discarded, making every respawn indistinguishable.
      this.protocolVersionValue = initResult?.protocolVersion ?? null;
      // WP A: the capabilities object rides the same result — without it
      // the shell cannot tell a push-capable server from a legacy one.
      this.serverCapabilitiesValue = initResult?.capabilities ?? null;
      const previousServerInfo = this.serverInfoValue;
      this.serverInfoValue = initResult?.serverInfo ?? null;
      this.generationsValue++;
      generationInfo = {
        generation: this.generationsValue,
        serverInfo: this.serverInfoValue,
        previousServerInfo,
      };
    } catch (err) {
      this.discardFailedStart(child, err);
      throw err;
    } finally {
      // Clear on EVERY settle path: a healthy initialize used to leave the
      // 30s timer armed, pinning the event loop after every spawn/respawn.
      cancelStartupDeadline();
    }
    // A child that completed the handshake is healthy: re-arm the fast-crash
    // circuit from zero. Without this, five crashes that each happened <10s
    // after their spawn — spread arbitrarily far apart by healthy uptime —
    // accumulated to a permanent respawn disable for the whole session
    // (R14-C FIX-4).
    this.fastCrashCount = 0;
    this.notify("notifications/initialized", {});
    // R25-C: announce the completed generation AFTER the child is fully
    // initialized, so a shell callback may immediately re-list the tool
    // catalog. The callback is third-party code (the hook is exported API),
    // so BOTH failure modes are contained: a synchronous throw AND a
    // returned rejected promise — the latter would otherwise surface as an
    // unhandledRejection and terminate the Node process by default.
    if (generationInfo) {
      try {
        const outcome = this.onGeneration?.(generationInfo) as
          | Promise<unknown>
          | undefined;
        if (outcome && typeof (outcome as any).then === "function")
          (outcome as Promise<unknown>).then(undefined, (err: unknown) => {
            console.error(
              "[exp-rs-spatial] onGeneration callback failed:",
              err instanceof Error ? err.message : err,
            );
          });
      } catch (err) {
        console.error(
          "[exp-rs-spatial] onGeneration callback failed:",
          err instanceof Error ? err.message : err,
        );
      }
    }
  }

  /** A generation whose handshake failed (spawn ENOENT/EACCES, initialize
   * timeout) is DEAD, not "healthy": Node emits no "exit" for a child that
   * never spawned, and a hung child stays alive. Leaving it as `this.child`
   * with exited=false made start() short-circuit as "healthy", so every
   * later request wrote into a destroyed/uninitialized stream with no
   * respawn and exprs_status reported CONNECTED. Tear the generation down,
   * book it as a fast crash for the circuit breaker, and let the next
   * request respawn. */
  private discardFailedStart(child: ChildProcess, err: unknown): void {
    if (this.child !== child) return; // superseded by a newer generation
    const message = err instanceof Error ? err.message : String(err);
    this.child = null;
    this.exited = true;
    this.startError = this.startError ?? message;
    this.lastExitError = `exp-rs MCP server failed to start: ${message}`;
    this.fastCrashCount++;
    // RESTART_FAILED, retryable: the next request automatically retries the
    // start, so a caller-side retry is consistent with bridge behavior.
    const failure = bridgeFailure(
      this.lastExitError,
      BRIDGE_ERRORS.RESTART_FAILED,
      true,
    );
    for (const p of this.pending.values()) {
      clearTimeout(p.timer);
      p.reject(failure);
    }
    this.pending.clear();
    this.terminateChild(child);
  }

  /** Shared teardown ladder: destroy stdin (the server exits on EOF even
   * inside the process-exit hook, where timers never run), SIGTERM for a
   * graceful Qt flush, then an armed SIGKILL so a stalled child cannot
   * keep `exited` false forever.
   *
   * The killer is armed with a LISTENER so it survives a quiet event loop
   * and is cleared on exit — NOT unref'd. An unref'd killer never fires
   * while nothing else keeps the loop alive, which is exactly the
   * crash-teardown case: the SIGTERM was ignored by a wedged Qt child and
   * the SIGKILL escalation silently never happened, leaving the orphan
   * holding the workflow run's flock forever (R25-C E2E crash→resume
   * chain: "owned by a live process" refused against a dead session). A
   * 5s grace timer with a listener cannot pin a healthy session: it is
   * cleared the moment the child exits. */
  private terminateChild(child: ChildProcess): void {
    try {
      child.stdin?.destroy();
    } catch {
      // already gone
    }
    child.kill();
    const killer = setTimeout(() => child.kill("SIGKILL"), 5000);
    child.once("exit", () => clearTimeout(killer));
    child.once("error", () => clearTimeout(killer));
  }

  private onStdout(chunk: string): void {
    this.buffer += chunk;
    this.bufferBytes += Buffer.byteLength(chunk, "utf8");
    if (this.bufferBytes > MAX_LINE_BUFFER_BYTES) {
      // A >32 MiB "line" means stdio framing is desynced (the server's own
      // line cap is 4 MiB). Without a terminating newline every later
      // response glues onto this one: each tool call would burn the full
      // 10-minute timeout with no diagnosis. Reject pending AND kill the
      // child so the next request takes the lazy-respawn path instead of
      // talking into a zombie stream (whole-repo review F-PI-1).
      this.failDesyncedStream(
        bridgeFailure(
          `exp-rs MCP bridge: response line exceeded ${MAX_LINE_BUFFER_BYTES} bytes; ` +
            `stdio framing desynced - respawning`,
          BRIDGE_ERRORS.STREAM_DESYNC,
          true,
        ),
      );
      return;
    }
    let newline = this.buffer.indexOf("\n");
    while (newline >= 0) {
      const line = this.buffer.slice(0, newline).trim();
      this.buffer = this.buffer.slice(newline + 1);
      if (line) this.onLine(line);
      newline = this.buffer.indexOf("\n");
    }
    // The post-consumption tail is usually tiny, so recounting it is cheap
    // and immune to surrogate-pair drift across chunk boundaries.
    this.bufferBytes = Buffer.byteLength(this.buffer, "utf8");
  }

  /** Shared desync teardown: reject everything, then tear the child down so
   * `exited` flips and lazy respawn replaces it (F-PI-1). */
  private failDesyncedStream(err: Error): void {
    this.buffer = "";
    this.bufferBytes = 0;
    for (const p of this.pending.values()) {
      clearTimeout(p.timer);
      p.reject(err);
    }
    this.pending.clear();
    const child = this.child;
    if (child && !this.exited) {
      // A child stalling in SIGTERM teardown would otherwise keep `exited`
      // false forever and the lazy respawn would never fire (review R-B4).
      this.terminateChild(child);
    }
  }

  /** WP A: routes one inbound notification frame into the backpressure
   * queue and arms the async drain. The cap is NOTIFICATION_QUEUE_CAP with
   * drop-oldest accounting (GOAL default 4) — a notification storm must
   * never wedge the read loop, and the drop must be observable. */
  private onNotificationFrame(msg: any): void {
    this.receivedNotificationsValue++;
    if (typeof this.onNotification !== "function") {
      // No consumer registered: nothing to drain, nothing to cap.
      return;
    }
    this.notificationQueue.push({
      method: typeof msg.method === "string" ? msg.method : String(msg.method ?? ""),
      params: msg.params ?? {},
    });
    if (this.notificationQueue.length > NOTIFICATION_QUEUE_CAP) {
      this.notificationQueue.shift();
      this.droppedNotificationsValue++;
    }
    this.scheduleNotificationDrain();
  }

  /** Drains the queue FIFO into the handler, one setImmediate per batch so
   * the read loop is never blocked by a slow consumer. A throwing handler
   * is contained per frame and counted (handlerFailures) — it must not
   * kill the drain loop or the child. */
  private scheduleNotificationDrain(): void {
    if (this.notificationDrainScheduled) return;
    this.notificationDrainScheduled = true;
    setImmediate(() => {
      this.notificationDrainScheduled = false;
      const handler = this.onNotification;
      // A poison handler must not spam stderr per frame under a storm:
      // failures are counted per frame and summarized ONCE per drain (R2-10).
      let failuresThisDrain = 0;
      let firstFailureMessage = "";
      while (this.notificationQueue.length > 0) {
        const notification = this.notificationQueue.shift()!;
        try {
          handler?.(notification);
        } catch (err) {
          if (failuresThisDrain === 0)
            firstFailureMessage = err instanceof Error ? err.message : String(err);
          failuresThisDrain++;
          this.handlerFailuresValue++;
        }
      }
      if (failuresThisDrain > 0)
        console.error(
          `[exp-rs-spatial] notification handler failed for ${failuresThisDrain} frame(s) this drain; ` +
            `first failure: ${firstFailureMessage}`,
        );
    });
  }

  private onLine(line: string): void {
    let msg: any;
    try {
      msg = JSON.parse(line);
    } catch {
      console.error("[exp-rs-spatial] dropping non-JSON line from server");
      return;
    }
    // A spec-conformant error response with id:null (e.g. a payload larger
    // than the server's 4 MiB line cap) answers ALL pending requests with a
    // parse fault - surface it instead of timing out for 10 minutes.
    if (msg.id === null && msg.error) {
      const err = new Error(msg.error.message ?? "MCP protocol error (id:null)");
      for (const p of this.pending.values()) {
        clearTimeout(p.timer);
        p.reject(err);
      }
      this.pending.clear();
      return;
    }
    if (msg.id === undefined || msg.id === null) {
      // WP A: inbound notifications are FORWARDED, not dropped (the phase-2
      // poll degraded delivery to 2 s because this line used to `return`).
      // Unknown methods still count as received — the SHELL decides which
      // kinds it understands (unknown kind → ignore + counter there).
      this.onNotificationFrame(msg);
      return;
    }
    const pending = this.pending.get(msg.id);
    if (!pending) return;
    this.pending.delete(msg.id);
    clearTimeout(pending.timer);
    if (msg.error) {
      // Preserve the structured code/data (errorCode/errorCategory) so Pi
      // can classify retryable vs fatal instead of parsing prose.
      const err = new Error(msg.error.message ?? JSON.stringify(msg.error));
      (err as any).code = msg.error.code;
      (err as any).data = msg.error.data;
      pending.reject(err);
    } else {
      pending.resolve(msg.result);
    }
  }

  request(method: string, params: any, signal?: AbortSignal): Promise<any> {
    if (this.stopped) {
      return Promise.reject(bridgeFailure("exp-rs MCP bridge was stopped", BRIDGE_ERRORS.BRIDGE_STOPPED, false));
    }
    // A pre-aborted call has no server-side work to cancel: do not spawn a
    // generation, reserve an rpc id, or write notifications/cancelled for a
    // request that was never dispatched.
    if (signal?.aborted) {
      return Promise.reject(bridgeFailure("Aborted during exp-rs tool call", BRIDGE_ERRORS.ABORTED, true));
    }
    // GOAL 01 WP D: HTTP transport — the session handshake substitutes for
    // the spawn; everything else mirrors the stdio flow (fast path when the
    // generation is initialized, otherwise queue on start()).
    if (this.httpSelected) {
      if (this.httpInitialized && !this.starting) {
        return this.httpSendRequest(method, params, signal);
      }
      return this.start().then(
        () => this.httpSendRequest(method, params, signal),
        (err) => {
          throw bridgeFailure(
            `exp-rs MCP server connect failed: ${err?.message ?? err}`,
            err?.bridgeError ?? BRIDGE_ERRORS.RESTART_FAILED,
            err?.retryable ?? true,
          );
        },
      );
    }
    if (this.child && !this.exited && !this.starting) {
      return this.sendRequest(this.child, method, params, signal);
    }
    if (!this.starting && this.fastCrashCount >= 5) {
      return Promise.reject(bridgeFailure(
        `exp-rs MCP server keeps crashing (${this.fastCrashCount} fast crashes); ` +
          `lazy respawn disabled. Last exit: ${this.lastExitError ?? "unknown"}`,
        BRIDGE_ERRORS.CHILD_EXITED,
        false,
      ));
    }
    // A spawned child may still be negotiating initialize. Queue every
    // caller on the same handshake before sending any tool request.
    return this.start().then(
      () => this.request(method, params, signal),
      (err) => {
        throw bridgeFailure(
          `exp-rs MCP server crashed and restart failed: ${err?.message ?? err}`,
          err?.bridgeError ?? BRIDGE_ERRORS.RESTART_FAILED,
          err?.retryable ?? true,
        );
      },
    );
  }

  private sendRequest(child: ChildProcess, method: string, params: any, signal?: AbortSignal): Promise<any> {
    return new Promise((resolve, reject) => {
      const id = this.nextId++;
      const cleanup = () => {
        if (signal) signal.removeEventListener("abort", onAbort);
      };
      const timer = setTimeout(() => {
        this.pending.delete(id);
        // A timeout must stop SERVER-side work too — the same reason the
        // abort path sends notifications/cancelled (#623/#645): without it a
        // timed-out tools/call (e.g. a stuck classification) keeps burning
        // CPU after the client has already given up on it (R18-C C05).
        this.notify("notifications/cancelled", { requestId: id });
        cleanup();
        reject(
          bridgeFailure(
            `MCP request timed out: ${method}`,
            BRIDGE_ERRORS.REQUEST_TIMEOUT,
            true,
          ),
        );
      }, this.requestTimeoutMs);
      // Abort must also stop SERVER-side work once this rpc id was
      // dispatched: fire notifications/cancelled so the server cancels the
      // task behind the call - without it an aborted long execution kept
      // burning CPU (#623/#645).
      const onAbort = () => {
        this.pending.delete(id);
        clearTimeout(timer);
        this.notify("notifications/cancelled", { requestId: id });
        cleanup();
        reject(bridgeFailure("Aborted during exp-rs tool call", BRIDGE_ERRORS.ABORTED, true));
      };
      if (signal) {
        if (signal.aborted) {
          // Defensive pre-dispatch path (request() normally refuses before
          // this): there is no server-side rpc id to cancel yet.
          clearTimeout(timer);
          cleanup();
          reject(bridgeFailure("Aborted during exp-rs tool call", BRIDGE_ERRORS.ABORTED, true));
          return;
        }
        signal.addEventListener("abort", onAbort, { once: true });
      }
      // Every settle path must drop the abort listener: a long-lived signal
      // otherwise accumulated one onAbort closure per request, firing
      // spurious notifications/cancelled for already-completed rpc ids
      // (harmless server-side, but a leak) (#645).
      const wrappedResolve = (value: any) => {
        cleanup();
        resolve(value);
      };
      const wrappedReject = (err: Error) => {
        cleanup();
        reject(err);
      };
      this.pending.set(id, { resolve: wrappedResolve, reject: wrappedReject, timer });
      const payload = JSON.stringify({ jsonrpc: "2.0", id, method, params });
      // Outbound size guard: the server caps stdin lines at 4 MiB of UTF-8
      // BYTES and answers anything larger with an id:null parse fault that
      // cannot be matched to this request — the bridge-side handling then
      // rejects EVERY pending request. Refuse here so only the oversized
      // call fails (e.g. a tools/call embedding a giant GeoJSON argument
      // must not kill ten concurrent exprs_wait_for_execution polls). The
      // check is byte-based: string .length counts UTF-16 code units, which
      // under-reports multibyte (CJK) payloads by up to 3x (review R1-P2).
      const payloadBytes = Buffer.byteLength(payload, "utf8");
      if (payloadBytes > MAX_OUTBOUND_LINE_BYTES) {
        this.pending.delete(id);
        clearTimeout(timer);
        cleanup();
        reject(
          bridgeFailure(
            `MCP request payload exceeds the server's ${MAX_OUTBOUND_LINE_BYTES}-byte line cap ` +
              `(${payloadBytes} bytes, method ${method}); split the argument or use a file path`,
            BRIDGE_ERRORS.PAYLOAD_TOO_LARGE,
            false,
          ),
        );
        return;
      }
      child.stdin!.write(payload + "\n", (err) => {
        if (err) {
          this.pending.delete(id);
          clearTimeout(timer);
          cleanup();
          // Write failures are virtually always EPIPE-class: the child's
          // stdin closed because it is dying. Typed CHILD_EXITED/retryable —
          // the exit event or the next request's lazy respawn will confirm.
          reject(
            bridgeFailure(
              `MCP write failed: ${err.message}`,
              BRIDGE_ERRORS.CHILD_EXITED,
              true,
            ),
          );
        }
      });
    });
  }

  private notify(method: string, params: any): void {
    // GOAL 01 WP D: HTTP transport — fire-and-forget POST (202), same
    // outbound byte cap. No SSE channel is opened: server→client push is
    // dropped by the server with a note (loopback single-session posture);
    // resources/updated consumers fall back to polling, exactly like a
    // push-less stdio server (r43 fallback).
    if (this.httpSelected) {
      this.httpSendNotification(method, params);
      return;
    }
    if (!this.child || this.exited) return;
    // R28-T03: the same outbound byte cap the request path enforces. A
    // notification that exceeds the server's line cap would draw an
    // id:null parse fault rejecting EVERY pending request — the current
    // payloads (notifications/cancelled etc.) are tiny, but the guard is
    // cheap and the failure mode is not; refuse the write instead.
    const payload = JSON.stringify({ jsonrpc: "2.0", method, params });
    if (Buffer.byteLength(payload, "utf8") > MAX_OUTBOUND_LINE_BYTES) {
      console.error(
        `exp-rs bridge: dropping ${Buffer.byteLength(payload, "utf8")}-byte notification ` +
          `${method} (over the ${MAX_OUTBOUND_LINE_BYTES}-byte line cap)`,
      );
      return;
    }
    this.child.stdin!.write(payload + "\n");
  }

  stop(): void {
    // Capture liveness BEFORE flipping the latch: terminateChild arms a 5 s
    // SIGKILL fallback timer that is cleared by the child's "exit" event. A
    // child that already exited will never fire it again, and the stray
    // timer would keep a print-mode CLI alive for another 5 s (review R2-9).
    const alreadyExited = this.exited;
    this.stopped = true;
    this.exited = true;
    const err = bridgeFailure("exp-rs MCP bridge stopped", BRIDGE_ERRORS.BRIDGE_STOPPED, false);
    for (const p of this.pending.values()) {
      clearTimeout(p.timer);
      p.reject(err);
    }
    this.pending.clear();
    // GOAL 01 WP D: HTTP transport — the DELETE closes the server-side
    // session; there is no child to terminate. A DELETE that cannot run
    // (process-exit hook, where timers/fetch callbacks never fire) leaves
    // an orphaned loopback session, which the server reaps via the
    // crash-recovery rule (a header-less initialize replaces it) — the same
    // posture as a stdio client dying without a clean EOF.
    if (this.httpSelected) {
      this.httpStop();
      return;
    }
    const child = this.child;
    if (child && !alreadyExited) {
      // Destroying stdin first (inside terminateChild) makes the server
      // exit on EOF even when this runs inside the process-exit hook,
      // where timers (SIGKILL escalation) never fire (#645).
      this.terminateChild(child);
    }
    activeBridges.delete(this);
    this.child = null;
  }

  /** Immediate, unconditional SIGKILL for the current child. Used by the
   * process-exit hook, where no timer can run and a SIGTERM-ignoring
   * child would leak. */
  killNow(): void {
    // GOAL 01 WP D: HTTP transport has no child to kill.
    if (this.httpSelected) return;
    const child = this.child;
    if (!child || this.exited) return;
    try {
      child.kill("SIGKILL");
    } catch {
      // already gone
    }
  }

  /** True when the child process is alive (for exprs_status liveness). */
  get alive(): boolean {
    // GOAL 01 WP D: an initialized HTTP session is the liveness analog.
    if (this.httpSelected) {
      return this.httpInitialized && !this.stopped;
    }
    return !!this.child && !this.exited;
  }

  /** The most recent generation failure: why the last child died or failed
   * to start (exit error, spawn error — whichever is newer), or null when
   * every generation so far was healthy. Surfaces UNMET-dependency style
   * facts in exprs_status without exposing bridge internals. */
  get lastFailure(): string | null {
    return this.lastExitError ?? this.startError;
  }

  /** Current fast-crash streak (circuit breaker proximity): 5 disables lazy
   * respawn. exprs_status reports it so an agent can distinguish "one
   * crash, retry is fine" from "the binary is crash-looping". */
  get fastCrashes(): number {
    return this.fastCrashCount;
  }

  // ── GOAL 01 WP D: Streamable HTTP transport (loopback only) ─────────────
  // One POST per JSON-RPC message on the single /mcp endpoint; the session
  // id comes from the initialize response's Mcp-Session-Id header and rides
  // every later request; stop() DELETEs it. After the handshake the bridge
  // opens ONE per-session SSE GET channel (tls-and-push WP-C, below) so
  // notifications/* arrive on the stdio dispatch path instead of consumers
  // falling back to polling. The generation/handshake bookkeeping
  // (serverInfo, protocolVersion, capabilities, onGeneration) mirrors
  // spawnAndInitialize so the shell's drift detection works unchanged over
  // HTTP.

  /** True when the env var selected the HTTP transport — with a valid
   * endpoint or with a rejected value (the HTTP branch then fails typed). The
   * one predicate every transport switch consults; unset means stdio. */
  private get httpSelected(): boolean {
    return Boolean(this.httpEndpoint || this.httpConfigError);
  }

  /** Headers of every JSON-RPC POST: the session id rides each request once
   * the initialize response minted it (none until then); the bearer token
   * rides every request once a token source is configured (GOAL 04 WP-D). */
  private httpJsonHeaders(): Record<string, string> {
    return {
      "Content-Type": "application/json",
      Accept: "application/json, text/event-stream",
      ...(this.httpToken ? { Authorization: `Bearer ${this.httpToken}` } : {}),
      ...(this.httpSessionId ? { "Mcp-Session-Id": this.httpSessionId } : {}),
    };
  }

  /** node:http(s) request options for every HTTP transport call (tls-and-push
   * WP-B, DECISIONS D-6) — the single place the endpoint, scheme and CA
   * pinning are enforced. Over https the ONLY trust anchor is
   * EXP_RS_MCP_HTTP_CA_FILE when set (rejectUnauthorized stays true — a
   * pinned CA that does not sign the server's certificate is a typed
   * failure, never a system-store fallback); over http the options are the
   * plain node ones. node never follows redirects, which preserves the old
   * `redirect: "error"` invariant (a 3xx comes back as a status for the
   * caller to judge, the body is never re-sent anywhere). */
  private httpRequestOptions(method: HttpEndpointOptions["method"], headers: Record<string, string>): RequestOptions & { method: string } {
    const endpoint = this.httpEndpoint!;
    const isTls = endpoint.protocol === "https:";
    const options: RequestOptions & { method: string } = {
      method,
      host: endpoint.hostname,
      port: endpoint.port ? Number(endpoint.port) : isTls ? 443 : 80,
      path: `${endpoint.pathname}${endpoint.search}`,
      headers,
      // One connection per request (no keep-alive pool): node's default
      // agent reuses pooled sockets, and a request issued against a socket
      // the server just closed surfaces as a spurious "socket hang up" —
      // the stale-keep-alive race the fetch transport hid. The loopback
      // per-request connect cost is negligible and the C++ bridge handles
      // each connection independently anyway.
      agent: false,
    };
    if (isTls) {
      options.rejectUnauthorized = true;
      if (this.httpCaCertificates !== null) options.ca = this.httpCaCertificates;
    }
    return options;
  }

  /** One buffered HTTP(S) request over node:http / node:https. The
   * per-request deadline (@p timeoutMs) and an external @p signal both
   * abort the request; which one fired is reported through
   * @p outcome.timedOut so callers classify without sniffing error names.
   * Only transport-level failures reject this promise (connection refused,
   * TLS alert, dropped connection, deadline, abort) — HTTP statuses and
   * bodies are returned for the caller to judge. The deadline timer and
   * the abort listener are always released, so a settled request never
   * pins the event loop. */
  private async httpRawRequest(
    method: HttpEndpointOptions["method"],
    headers: Record<string, string>,
    body: string | undefined,
    timeoutMs: number,
    signal?: AbortSignal,
    outcome?: { timedOut: boolean },
  ): Promise<{ status: number; sessionId: string | null; text: string }> {
    const endpoint = this.httpEndpoint!;
    const isTls = endpoint.protocol === "https:";
    const requestFactory = isTls ? nodeHttpsRequest : nodeHttpRequest;
    const controller = new AbortController();
    const onAbort = () => controller.abort();
    if (signal) {
      if (signal.aborted) onAbort();
      else signal.addEventListener("abort", onAbort, { once: true });
    }
    const timer = setTimeout(() => {
      if (outcome) outcome.timedOut = true;
      controller.abort();
    }, timeoutMs);
    // A body without Content-Length would ride chunked transfer encoding,
    // which the server's single-request transport refuses (400 "chunked
    // transfer encoding is not supported"). fetch computed the length
    // implicitly; node needs it spelled out.
    if (body !== undefined) headers["Content-Length"] = String(Buffer.byteLength(body, "utf8"));
    try {
      return await new Promise((resolve, reject) => {
        const options = this.httpRequestOptions(method, headers);
        if (controller.signal.aborted) {
          reject(controller.signal.reason ?? new Error("aborted"));
          return;
        }
        const request = requestFactory(options, (response) => {
          const chunks: Buffer[] = [];
          response.on("data", (chunk: Buffer) => chunks.push(chunk));
          response.on("end", () => {
            const headerSession = response.headers["mcp-session-id"];
            const sessionId = Array.isArray(headerSession) ? headerSession[0] : headerSession;
            resolve({
              status: response.statusCode ?? 0,
              sessionId: sessionId ?? null,
              text: Buffer.concat(chunks).toString("utf8"),
            });
          });
          response.on("error", reject);
        });
        request.on("error", reject);
        controller.signal.addEventListener(
          "abort",
          () => request.destroy(controller.signal.reason ?? new Error("aborted")),
          { once: true },
        );
        if (body !== undefined) request.write(body);
        request.end();
      });
    } finally {
      clearTimeout(timer);
      signal?.removeEventListener("abort", onAbort);
    }
  }

  /** One HTTP POST carrying one JSON-RPC message (over httpRawRequest,
   * tls-and-push WP-B). Enforces the same outbound byte cap as stdio. */
  private async httpPostMessage(
    message: any,
    timeoutMs: number,
    signal: AbortSignal | undefined,
    outcome: { timedOut: boolean } = { timedOut: false },
  ): Promise<{ status: number; sessionId: string | null; body: any; text: string }> {
    const payload = JSON.stringify(message);
    if (Buffer.byteLength(payload, "utf8") > MAX_OUTBOUND_LINE_BYTES) {
      throw bridgeFailure(
        `MCP request payload exceeds the ${MAX_OUTBOUND_LINE_BYTES}-byte cap ` +
          `(method ${message?.method ?? "?"}); split the argument or use a file path`,
        BRIDGE_ERRORS.PAYLOAD_TOO_LARGE,
        false,
      );
    }
    const { status, sessionId, text } = await this.httpRawRequest(
      "POST",
      this.httpJsonHeaders(),
      payload,
      timeoutMs,
      signal,
      outcome,
    );
    let body: any = null;
    if (text) {
      try {
        body = JSON.parse(text);
      } catch {
        body = null;
      }
    }
    return { status, sessionId, body, text };
  }

  /** The HTTP initialize handshake: POST initialize (no session header —
   * the response mints one), capture the handshake identity exactly like
   * spawnAndInitialize, then POST notifications/initialized (202). */
  private async httpStart(): Promise<void> {
    if (this.httpConfigError) {
      throw bridgeFailure(
        this.httpConfigError,
        this.httpConfigErrorCode,
        false,
      );
    }
    // A re-handshake is a NEW session: the previous generation's channel
    // must not survive it (same replay reason as the stdio notification
    // queue reset).
    this.httpCloseSseChannel();
    this.httpSessionId = null;
    this.httpInitialized = false;
    this.startError = null;
    const outcome = { timedOut: false };
    let status = 0;
    let sessionId: string | null = null;
    let body: any = null;
    let text = "";
    try {
      ({ status, sessionId, body, text } = await this.httpPostMessage(
        {
          jsonrpc: "2.0",
          id: 0,
          method: "initialize",
          params: {
            protocolVersion: "2024-11-05",
            capabilities: {},
            clientInfo: { name: "pi-exp-rs-spatial", version: "1.0.0" },
          },
        },
        this.startupTimeoutMs,
        undefined,
        outcome,
      ));
    } catch (err) {
      throw bridgeFailure(
        outcome.timedOut
          ? `exp-rs MCP HTTP endpoint ${this.httpEndpoint!.origin} did not initialize within ` +
            `${this.startupTimeoutMs / 1000}s`
          : `exp-rs MCP HTTP endpoint ${this.httpEndpoint!.origin} is unreachable: ` +
            `${err instanceof Error ? err.message : String(err)}`,
        BRIDGE_ERRORS.RESTART_FAILED,
        true,
      );
    }
    if (status !== 200) {
      throw bridgeFailure(
        `exp-rs MCP HTTP endpoint rejected initialize (HTTP ${status})` +
          (text ? `: ${text.slice(0, 200)}` : "") +
          (status === 404
            ? ` — the server serves a single endpoint; is ${this.httpEndpoint!.pathname} its /mcp endpoint?`
            : ""),
        BRIDGE_ERRORS.RESTART_FAILED,
        true,
      );
    }
    if (!sessionId || sessionId.length < 32) {
      throw bridgeFailure(
        "exp-rs MCP HTTP endpoint did not mint a Mcp-Session-Id at initialize",
        BRIDGE_ERRORS.STREAM_DESYNC,
        true,
      );
    }
    if (!body || typeof body !== "object" || body.error) {
      throw bridgeFailure(
        "exp-rs MCP HTTP endpoint returned no JSON-RPC result for initialize",
        BRIDGE_ERRORS.STREAM_DESYNC,
        true,
      );
    }
    this.httpSessionId = sessionId;
    // R25-C handshake identity — same fields the stdio path captures, so a
    // generation over HTTP is comparable with one over stdio.
    this.protocolVersionValue = body.result?.protocolVersion ?? null;
    this.serverCapabilitiesValue = body.result?.capabilities ?? null;
    const previousServerInfo = this.serverInfoValue;
    this.serverInfoValue = body.result?.serverInfo ?? null;
    this.generationsValue++;
    this.fastCrashCount = 0; // R14-C FIX-4 analog: a completed handshake re-arms
    this.httpInitialized = true;
    // R25-C announce AFTER the handshake completes (contained callback, the
    // same containment rules as the stdio path).
    try {
      const outcome = this.onGeneration?.({
        generation: this.generationsValue,
        serverInfo: this.serverInfoValue,
        previousServerInfo,
      }) as Promise<unknown> | undefined;
      if (outcome && typeof (outcome as any).then === "function")
        (outcome as Promise<unknown>).then(undefined, (err: unknown) => {
          console.error(
            "[exp-rs-spatial] onGeneration callback failed:",
            err instanceof Error ? err.message : err,
          );
        });
    } catch (err) {
      console.error(
        "[exp-rs-spatial] onGeneration callback failed:",
        err instanceof Error ? err.message : err,
      );
    }
    this.notify("notifications/initialized", {});
    // tls-and-push WP-C: the session exists — open its SSE channel so
    // notifications/* reach Pi on the same dispatch path as stdio. A
    // server-side notification emitted before this line is not replayed
    // (the server keeps no backlog; documented in ADR 0225).
    this.httpOpenSseChannel();
  }

  /** One correlated JSON-RPC request over POST. Mirrors sendRequest's
   * timeout + abort semantics (notifications/cancelled stops server-side
   * work, R18-C). The try/catch wraps ONLY the transport call, so everything
   * it catches is a transport-level failure; protocol verdicts (HTTP status,
   * JSON-RPC error) are judged after it and keep their own shape. */
  private async httpSendRequest(method: string, params: any, signal?: AbortSignal): Promise<any> {
    if (this.stopped) {
      throw bridgeFailure("exp-rs MCP bridge was stopped", BRIDGE_ERRORS.BRIDGE_STOPPED, false);
    }
    if (signal?.aborted) {
      throw bridgeFailure("Aborted during exp-rs tool call", BRIDGE_ERRORS.ABORTED, true);
    }
    const id = this.nextId++;
    const outcome = { timedOut: false };
    let reply: Awaited<ReturnType<McpBridge["httpPostMessage"]>>;
    try {
      reply = await this.httpPostMessage(
        { jsonrpc: "2.0", id, method, params },
        this.requestTimeoutMs,
        signal,
        outcome,
      );
    } catch (err) {
      // Already-typed refusals thrown before the fetch (payload cap) pass through.
      if ((err as any)?.bridgeError) throw err;
      if (signal?.aborted) {
        // External abort: stop server-side work too, same as stdio (#623/#645).
        this.notify("notifications/cancelled", { requestId: id });
        throw bridgeFailure("Aborted during exp-rs tool call", BRIDGE_ERRORS.ABORTED, true);
      }
      if (outcome.timedOut) {
        // Same server-side stop-the-work rule as the stdio timeout.
        this.notify("notifications/cancelled", { requestId: id });
        throw bridgeFailure(`MCP request timed out: ${method}`, BRIDGE_ERRORS.REQUEST_TIMEOUT, true);
      }
      // Connection refused, a dropped connection or a redirect: the server
      // behind the endpoint is gone, or is no longer the one this session
      // was initialized against. The lazy-respawn analog — drop the session
      // so the next request re-initializes, and answer typed + retryable.
      this.httpSessionId = null;
      this.httpInitialized = false;
      this.httpCloseSseChannel();
      throw bridgeFailure(
        `exp-rs MCP HTTP request failed: ${err instanceof Error ? err.message : String(err)}`,
        BRIDGE_ERRORS.CHILD_EXITED,
        true,
      );
    }
    const { status, body, text } = reply;
    if (status === 404) {
      // Session terminated server-side (server restarted or reaped): drop it
      // so the next request re-initializes onto the new session.
      this.httpSessionId = null;
      this.httpInitialized = false;
      this.httpCloseSseChannel();
      throw bridgeFailure(
        "exp-rs MCP HTTP session ended server-side (404); re-initializing on next use",
        BRIDGE_ERRORS.CHILD_EXITED,
        true,
      );
    }
    if (status !== 200) {
      throw bridgeFailure(
        `exp-rs MCP HTTP request failed (HTTP ${status})` +
          (text ? `: ${text.slice(0, 200)}` : ""),
        BRIDGE_ERRORS.CHILD_EXITED,
        true,
      );
    }
    if (!body || typeof body !== "object") {
      throw bridgeFailure(
        `exp-rs MCP HTTP endpoint returned a non-JSON body for ${method}`,
        BRIDGE_ERRORS.STREAM_DESYNC,
        true,
      );
    }
    if (body.error) {
      // Server-originated JSON-RPC errors keep their own code/data (no bridge
      // retyping), exactly like onLine does for stdio.
      const err = new Error(body.error.message ?? JSON.stringify(body.error));
      (err as any).code = body.error.code;
      (err as any).data = body.error.data;
      throw err;
    }
    return body.result;
  }

  /** Fire-and-forget notification POST (202 expected); failures surface on
   * stderr and are never fatal — the payloads (notifications/cancelled,
   * notifications/initialized) carry no awaited answer. */
  private httpSendNotification(method: string, params: any): void {
    if (!this.httpInitialized || this.stopped) return;
    const payload = JSON.stringify({ jsonrpc: "2.0", method, params });
    if (Buffer.byteLength(payload, "utf8") > MAX_OUTBOUND_LINE_BYTES) {
      console.error(
        `exp-rs bridge: dropping ${Buffer.byteLength(payload, "utf8")}-byte notification ` +
          `${method} (over the ${MAX_OUTBOUND_LINE_BYTES}-byte cap)`,
      );
      return;
    }
    this.httpRawRequest("POST", this.httpJsonHeaders(), payload, REQUEST_TIMEOUT_MS).catch(
      (err) => {
        console.error(`exp-rs bridge: notification ${method} failed: ${err?.message ?? err}`);
      },
    );
  }

  // ── tls-and-push WP-C: the per-session SSE channel ──────────────────────
  // One GET stream per HTTP session on the same /mcp endpoint; frames are
  // parsed per the SSE grammar (event:/id:/data:) and every id-less JSON-RPC
  // frame — a notification — is fed into onNotificationFrame, the SAME
  // dispatch path the stdio transport uses. The server may close the stream
  // at any time (its idle ceiling, backpressure): the client reconnects with
  // an exponential backoff (Autonomy default #1: 250 ms ×2, 30 s cap) and
  // carries Last-Event-ID from the last seen id. The server does NOT
  // backfill events (ADR 0225) — the header is resumability bookkeeping,
  // not a redelivery guarantee. Session teardown (DELETE / 404 / stop)
  // closes the channel without a reconnect.

  /** Opens the channel for the live session (no-op when there is none). */
  private httpOpenSseChannel(): void {
    if (this.stopped || !this.httpEndpoint || !this.httpSessionId) return;
    this.httpSseClosed = false;
    this.httpSseBackoffMs = HTTP_SSE_BACKOFF_START_MS;
    this.httpOpenSseSocket();
  }

  /** One GET request for the stream. Non-200 answers and transport errors
   * schedule a reconnect (unless the session is over); a 200 response is
   * parsed frame by frame until it ends. Single-flight: a second open while
   * one GET is still in flight is a bug-shaped double schedule, not a
   * refresh — the server's single-channel rule would 503 the loser into a
   * reconnect churn (review #3 S-F2 / #2 F-2). */
  private httpOpenSseSocket(): void {
    const endpoint = this.httpEndpoint;
    const session = this.httpSessionId;
    if (!endpoint || !session || this.httpSseClosed || this.stopped) return;
    if (this.httpSseRequest !== null) return;
    const isTls = endpoint.protocol === "https:";
    const requestFactory = isTls ? nodeHttpsRequest : nodeHttpRequest;
    const headers: Record<string, string> = {
      Accept: "text/event-stream",
      "Cache-Control": "no-store",
      "Mcp-Session-Id": session,
      ...(this.httpToken ? { Authorization: `Bearer ${this.httpToken}` } : {}),
      ...(this.httpSseLastEventId ? { "Last-Event-ID": this.httpSseLastEventId } : {}),
    };
    // Response-header deadline (HTTP_SSE_RESPONSE_TIMEOUT_MS): a server
    // that accepts and stalls must not strand the channel silently. The
    // long-lived stream itself is never timed out.
    let headerTimer: ReturnType<typeof setTimeout> | null = null;
    const clearHeaderTimer = () => {
      if (headerTimer !== null) {
        clearTimeout(headerTimer);
        headerTimer = null;
      }
    };
    let sawFrame = false;
    const request = requestFactory(this.httpRequestOptions("GET", headers), (response) => {
      clearHeaderTimer();
      if (response.statusCode !== 200) {
        // The response listeners that retire the single-flight slot are
        // registered on the 200 path only — retire it HERE, or the slot
        // stays claimed forever and the scheduled reconnect cannot open
        // (found by the r49 non-200 regression case).
        if (this.httpSseRequest === request) this.httpSseRequest = null;
        response.resume(); // drain and discard
        if (response.statusCode === 404) {
          // The session is gone server-side (reaper or a peer DELETE): the
          // same reset as the POST 404 branch — no reconnect may chase a
          // dead session at the backoff cap forever.
          this.httpSessionId = null;
          this.httpInitialized = false;
          this.httpCloseSseChannel();
          console.error(
            `exp-rs bridge: SSE stream on ${endpoint.origin} answered 404; session ended server-side`,
          );
          return;
        }
        this.httpScheduleSseReconnect(`HTTP ${response.statusCode}`);
        return;
      }
      response.setEncoding("utf8");
      let buffer = "";
      response.on("data", (chunk: string) => {
        buffer += chunk;
        // SSE allows blank-line delimiters as \r\n\r\n or \n\n; the server
        // writes the former, the parser accepts both.
        let boundary = buffer.indexOf("\r\n\r\n");
        let alternate = buffer.indexOf("\n\n");
        while (boundary >= 0 || alternate >= 0) {
          const splitAt =
            boundary >= 0 && (alternate < 0 || boundary < alternate)
              ? boundary + 4
              : alternate + 2;
          const frame = buffer.slice(0, splitAt);
          buffer = buffer.slice(splitAt);
          this.httpHandleSseFrame(frame);
          if (!sawFrame) {
            // The ladder resets once the stream has proven alive — first
            // frame delivered, not headers — so a flapping endpoint that
            // answers 200 and closes immediately keeps backing off instead
            // of pinning the client at the 250 ms floor (review #2 F-8).
            sawFrame = true;
            this.httpSseBackoffMs = HTTP_SSE_BACKOFF_START_MS;
          }
          boundary = buffer.indexOf("\r\n\r\n");
          alternate = buffer.indexOf("\n\n");
        }
      });
      response.on("close", () => {
        if (this.httpSseRequest === request) this.httpSseRequest = null;
        this.httpScheduleSseReconnect(
          response.complete ? "server closed the stream" : "connection dropped",
        );
      });
    });
    request.on("error", (err) => {
      clearHeaderTimer();
      if (this.httpSseRequest === request) this.httpSseRequest = null;
      this.httpScheduleSseReconnect(err instanceof Error ? err.message : String(err));
    });
    this.httpSseRequest = request;
    headerTimer = setTimeout(() => {
      request.destroy(new Error(`SSE response deadline (${HTTP_SSE_RESPONSE_TIMEOUT_MS} ms)`));
    }, HTTP_SSE_RESPONSE_TIMEOUT_MS);
    headerTimer.unref?.();
    request.end();
  }

  /** Parses one SSE frame (field lines + the trailing blank line) and
   * dispatches its payload: an id updates Last-Event-ID bookkeeping; an
   * id-less JSON-RPC frame is a notification and rides onNotificationFrame
   * (the stdio path verbatim). This build's server never sends frames with
   * an rpc id on the stream (no server→client requests exist), so those —
   * and non-JSON payloads — are counted on stderr and dropped. */
  private httpHandleSseFrame(frame: string): void {
    let data = "";
    let id: string | null = null;
    for (const line of frame.split(/\r?\n/)) {
      if (line === "" || line.startsWith(":")) continue;
      const colon = line.indexOf(":");
      const field = colon >= 0 ? line.slice(0, colon) : line;
      let value = colon >= 0 ? line.slice(colon + 1) : "";
      if (value.startsWith(" ")) value = value.slice(1);
      if (field === "data") data += (data ? "\n" : "") + value;
      else if (field === "id" && value !== "") id = value;
      // "event:" is always "message" on this transport; retry: is unused
    }
    if (id !== null) this.httpSseLastEventId = id;
    if (!data) return;
    let msg: any;
    try {
      msg = JSON.parse(data);
    } catch {
      console.error("[exp-rs-spatial] dropping non-JSON SSE frame");
      return;
    }
    if (msg && (msg.id === undefined || msg.id === null)) {
      this.onNotificationFrame(msg);
      return;
    }
    console.error("[exp-rs-spatial] dropping id-carrying SSE frame (no server→client requests)");
  }

  /** Backoff reconnect for the channel. Honest stderr note per drop; the
   * timer is unref'd so a live reconnect never pins a dying event loop
   * (same posture as the process-exit hook, whose timers cannot fire).
   * Deduped: several drop paths can fire for one stream (non-200 response
   * status, then its 'close', then an 'error') — one pending timer is the
   * truth, a second schedule for an already-pending reconnect is dropped. */
  private httpScheduleSseReconnect(reason: string): void {
    if (this.httpSseClosed || this.stopped || !this.httpSessionId) return;
    if (this.httpSseReconnectTimer !== null) return;
    const delay = this.httpSseBackoffMs;
    this.httpSseBackoffMs = Math.min(this.httpSseBackoffMs * 2, HTTP_SSE_BACKOFF_MAX_MS);
    console.error(
      `exp-rs bridge: SSE channel lost (${reason}); reconnecting in ${delay} ms` +
        (this.httpSseLastEventId ? " with Last-Event-ID" : ""),
    );
    this.httpSseReconnectTimer = setTimeout(() => {
      this.httpSseReconnectTimer = null;
      if (this.httpSseClosed || this.stopped || !this.httpSessionId) return;
      this.httpOpenSseSocket();
    }, delay);
    this.httpSseReconnectTimer.unref?.();
  }

  /** Closes the channel and cancels any pending reconnect. Called from
   * httpStop (DELETE), the 404/transport session-drop branches and the
   * start of a re-handshake — every point where the session is over. */
  private httpCloseSseChannel(): void {
    this.httpSseClosed = true;
    this.httpSseLastEventId = null;
    if (this.httpSseReconnectTimer !== null) {
      clearTimeout(this.httpSseReconnectTimer);
      this.httpSseReconnectTimer = null;
    }
    if (this.httpSseRequest !== null) {
      const request = this.httpSseRequest;
      this.httpSseRequest = null;
      request.destroy();
    }
  }

  /** HTTP stop: end the server-side session with DELETE and reset the
   * transport state. Fire-and-forget (same posture as stdio stop inside the
   * process-exit hook); an orphaned loopback session is reaped by the
   * server's crash-recovery rule. Also closes this session's SSE channel
   * (tls-and-push WP-C): no reconnect may fire after stop. */
  private httpStop(): void {
    const endpoint = this.httpEndpoint;
    const session = this.httpSessionId;
    this.httpInitialized = false;
    this.httpSessionId = null;
    this.child = null;
    this.httpCloseSseChannel();
    activeBridges.delete(this);
    if (endpoint && session) {
      const deleteHeaders: Record<string, string> = {
        "Mcp-Session-Id": session,
        // the token gate covers DELETE too (GOAL 04 WP-D)
        ...(this.httpToken ? { Authorization: `Bearer ${this.httpToken}` } : {}),
      };
      this.httpRawRequest("DELETE", deleteHeaders, undefined, REQUEST_TIMEOUT_MS)
        .then((response) => {
          if (response.status !== 200 && response.status !== 404) {
            console.error(
              `exp-rs bridge: DELETE on ${endpoint.origin} answered HTTP ${response.status}`,
            );
          }
        })
        .catch(() => {
          // loopback DELETE best-effort; the server reaps orphans.
        });
    }
  }
}
