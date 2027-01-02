# ADR 0227 — MCP HTTP: headless task execution and remote bridge endpoints

- Status: accepted (2027-01)
- Track: mcp-http-headless-execution-remote-202701 (GOAL 04)
- Extends ADR 0222 / 0223 / 0225; supersedes ADR 0225 **Decision 3**'s
  bridge-client loopback-only clause for `https://` origins with a pinned CA
  (the server-side refusal of plaintext non-loopback binds without the
  relief valve is unchanged).
  **Default posture**: with none of the new endpoint values set, the
  listener's bind/auth/scope/rotation/cap/throttle/TLS semantics are
  unchanged, and an HTTP session's algorithm execution returns the SAME
  typed status payload shape as the same request over stdio (one
  dispatcher, one TaskCenter, one commit path — pinned by r50's
  stdio-parity case). Two behaviour deltas ARE declared explicitly rather
  than hidden under a "byte-for-byte" slogan:
  (a) a `--mcp-http` process now leaves `app->exec()` on SIGINT/SIGTERM and
  runs the shared drain chain (previously SIGINT/SIGTERM used the default
  disposition and killed the process with tasks still in flight);
  (b) `McpServer::handleOutputAssetAdded` is shared by both host forms, so
  its deferred lookup also delivers `created` push notifications to
  **stdio** subscribers of a newly committed output — notifications those
  subscribers previously never received. Stdio tool responses, JSON-RPC
  framing and admission rules are untouched; only that push delivery is
  added.

## Context

After #3017/#3024/#3037 a remote client could connect encrypted, subscribe,
and download existing artifacts — but PR #3037's evidence recorded that
asking it to RUN an algorithm got no terminal result in headless HTTP: the
MCP surface answers `execute_algorithm` with `{execution_id, status:
"running"}` and completion is observable only through
`get_execution_status` polls and notifications. The same evidence recorded
the documented `run_workflow` sample rejected by the workflow validator, so
the push leg had no real trigger at all. Separately, the Pi bridge's
`parseHttpEndpoint` kept both schemes loopback-only (ADR 0225 Decision 3,
from tls-and-push DECISIONS D-8), so a server legally bound to a non-loopback
address with a token + TLS could not be reached by the bridge that exists
to talk to it.

## Decision

1. **The execution face is host-wired, not bridge-owned — and it is pinned
   by tests.** The `--mcp-http` host branch in `src/app/main.cpp` installs
   the same headless execution dependencies the stdio `McpServer::start()`
   performs (workspace sandbox, bare `DataManager`, `TaskCenter::setCatalog`,
   `ProcessingJobAdapter::registerProcessingJobExecutor()`, the JobEngine
   fallback executor, the per-session `setServerSetup` injection) and the
   same teardown chain after `app->exec()` (`StudyThreadRegistry::drain(90s)`,
   `TaskCenter::shutdown()` which arms cancel on every non-terminal task and
   runs the engine's bounded join — default cap 5000 ms — cancelling and
   force-finalizing stragglers). The bridge never gains execution authority;
   sessions keep per-instance `McpServer`s whose `ToolCallDispatcher`s submit
   into the process-global TaskCenter. Within a session, progress binds by
   task id to that instance's `m_progressSubscriptions` (progressToken) and
   is pushed on that instance's channel; cancel resolves through that
   instance's rpc-id map; output notifications consult that instance's
   `m_outputSubscriptions`.

   **Exit trigger (review finding R1).** Before this track the `--mcp-http`
   branch called `app->exec()` with no in-process exit path: the stdio form
   leaves `exec()` when stdin closes (`StdinReader::finished → quit`), while
   SIGINT/SIGTERM on `--mcp-http` took the default disposition and never
   returned from `exec()`, leaving the drain chain unreachable in a real
   process. The `--mcp-http` branch now installs a `SIGINT`/`SIGTERM`
   handler that only writes one byte to a self-pipe and restores `SIG_DFL`
   for both signals (so a second signal ends the process immediately even
   mid-drain); a `QSocketNotifier` on the read end runs `app->quit()` on the
   main thread. Signal handlers stay async-signal-safe; no Qt call happens
   inside the signal context. Normal drain exits with code 0. (`QSocketNotifier`
   + self-pipe is used because Qt's `QUnixSignalNotifier` header is not
   shipped in this Qt installation.)

   **E1 verdict — not reproduced, stated honestly.** On the repaired tree
   (master `5dcd616996` plus the `slots`-macro build fix, and again after
   rebasing onto `579f062b28`) the #3037-era observation "dispatched tasks
   never complete headless" does NOT reproduce: the same
   `rs:radiometric_calibration` request reaches a typed `completed` result
   in ~2 s over HTTP and over stdio with field-identical status payloads,
   and the typed failure path fails in ~2 s instead of hanging. Item-by-item
   host comparison (BASELINE §3) shows the execution chain — dispatcher,
   ExecutionPlane, TaskCenter, JobEngine worker pool, commit-on-main —
   identical in both forms. Why stdio was unaffected: stdio shares that
   exact chain, so a defect inside the shared chain would have broken stdio
   too; the only pre-fix host differences were the stdio transport itself
   (`StdinReader` / `mApp`) and the HTTP exit trigger (above). Whether the
   historical observation came from the broken, never-fully-compiled window
   between `90181ed25c` and the `slots` repair is an **inference**, not a
   reconstructed root cause: today's evidence cannot reproduce it, so the
   root cause of #3037's specific hang is **not established** (GOAL §9
   fallback: root-cause record + reproduction + tests delivered; BASELINE
   §3/§4 record the file-and-function comparison). The execution face is
   pinned by `test_mcp_http_headless_execution` (five cases) and the
   real-process r50 leg so a future regression of that shape fails CI-local
   tests instead of passing unnoticed.

1b. **A committed output notifies subscribers after its provenance exists
   (both transports, declared).** The real defect found while proving the
   push leg: `OutputCommitter::commitImpl` calls `registerSource()` — which
   emits `assetAdded` synchronously (`output_committer.cpp:357`) — BEFORE
   `attachDerivationRecord()` writes the derivation (`:392`).
   `McpServer::handleOutputAssetAdded` resolved the record at emission time,
   but a record snapshot (`collectOutputRecords`,
   `src/agent/spatial_tools/governance_tools.cpp:1567-1622`) needs both the
   governance mirror row (written by `WorkspaceService::onAssetAdded`) and
   the provenance task reference (for the execution identity), so the
   lookup missed and `notifications/resources/updated` never fired:
   subscribers saw the artifact only through later `resources/list` polls
   (observed live — zero notifications, record visible moments later).
   Existing suites drove `notifyOutputEvent` directly and never exercised
   the real ordering. The fix defers the lookup by one event-loop turn
   (`QMetaObject::invokeMethod(..., Qt::QueuedConnection)` with the
   `McpServer` instance as context): both `registerSource` and
   `attachDerivationRecord` refuse off-thread callers
   (`data_manager.cpp:462`, `:959`), and the commit stack runs them on the
   main thread with no event-loop spin in between, so the queued call runs
   after provenance exists. Context lifetime drops the call if the session
   ends first. Commit semantics and signals are unchanged; an asset
   registered and unloaded within the same loop turn still produces no
   `created` (as before). `handleOutputAssetChanged` is unchanged. Because
   the handler serves both transports, **stdio subscribers also gain the
   previously dropped `created` notification** — declared in Status and
   Consequences rather than claimed as zero stdio delta.

2. **`run_workflow`'s documented sample carries step ids and hands off
   through the workflow placeholder.** The workflow validator
   (`workflowDefinitionFromJson`) stays fail-closed: every step needs a
   string `id` (DAG references and checkpoint restore depend on it; a
   blank-id duplicate would serialize an unrestorable checkpoint). The
   documented teaching sample `data/pipelines/ndvi_smooth.json` was written
   for the CLI `--pipeline` lane before the id contract existed: it carried
   no ids and wired its second step to a literal `/tmp` path. On the MCP
   surface that shape is refused twice — the literal `/tmp` output fails the
   `SICNU_MCP_WORKSPACE` containment, and once inside the sandbox the
   missing step ids fail the validator. The sample now carries ids, uses
   workspace-relative paths, and reads the first step's product through
   `$ndvi.output` (the engine derives the DAG edge from the reference and
   substitutes the produced path at dispatch — with a literal intermediate
   path the two steps run concurrently and the consumer fails within a
   second on a missing input). `data/pipelines/README.md` documents the id
   contract; the sample converges headless over HTTP in about a second
   (r50, submitted as documented) and its only preparation — placing
   `input.tif` in the workspace — remains the caller's.

3. **The bridge accepts remote endpoints under the same trust discipline
   the server already enforces.** `EXP_RS_MCP_HTTP` keeps `http://`
   loopback-only (plaintext remote origins stay refused — the server side
   must serve TLS or explicitly `--mcp-http-allow-plaintext`, ADR 0225's
   residual). A non-loopback `https://` origin is accepted ONLY when
   `EXP_RS_MCP_HTTP_CA_FILE` is set to a parseable PEM anchor: the pinned CA
   is what makes a named remote host trustworthy, hostname/chain verification
   ride node:https' defaults (`rejectUnauthorized: true`, default
   `checkServerIdentity`, `agent: false`, no redirect following, nothing
   allow-listed, no override hatch), and a non-loopback https WITHOUT the CA
   file is a typed refusal before any request leaves the process. A
   **loopback** `https://` origin without a CA file keeps its pre-existing
   ADR 0225 behaviour (Node's default trust store); non-loopback https never
   uses that fallback. This supersedes **ADR 0225 Decision 3**'s
   bridge-client loopback-only rule (itself recording tls-and-push
   DECISIONS D-8); D-8's stated reason (ii) — "this track's gates are all
   loopback-verifiable" — no longer holds for this track, whose gate is
   precisely the remote leg.

4. **Admission.** The acceptance matrix gains `mcp_http_headless_execution`
   (r50, with exact `required_tests` names):
   - bridge admission floors (fake TLS server / parser-level refusals that
     never dial): non-loopback `https://` + CA accepted with a real
     handshake and roundtrip on this host's non-loopback address (typed
     skip via `skip:` when the host has none — never a bare-return PASS);
     `https://` without CA refused `HTTP_ENDPOINT_INVALID` naming
     `EXP_RS_MCP_HTTP_CA_FILE` with zero requests; `http://` non-loopback
     refused naming loopback; unparseable CA refused `HTTP_CA_INVALID`
     with zero requests;
   - REAL PROCESS loopback and REAL PROCESS remote form (non-loopback bind,
     TLS + pinned CA): `rs:radiometric_calibration` reaches typed
     `completed` ≤ 60 s, the committed file lands, a
     `notifications/resources/updated` naming the exact artifact uri with
     `kind: "created"` arrives over SSE, and `resources/read` returns the
     bytes (`mimeType: image/tiff`, sha256 equal to the on-disk file); both
     exit 0 on SIGTERM through the drain chain;
   - SIGTERM with a task in flight runs the drain chain and exits 0
     bounded (not signal-killed); stdio `get_execution_status` payload
     shape equals HTTP's for the same request;
   - the documented `run_workflow` sample converges ≤ 30 s and lands both
     artifacts; a read-only token is refused typed and the session stays
     alive.

   The in-process C++ suite (`test_mcp_http_headless_execution`, five cases)
   additionally pins: HTTP `rs:radiometric_calibration` ≤ 60 s with the
   workspace artifact; two concurrent sessions each receiving
   `notifications/progress` for their own `progressToken` on their own SSE
   channel only (and never the other session's token) plus their own
   declared outputs; a read-only token getting JSON-RPC `-32003` with
   `TaskCenter::allTasks()` unchanged; an in-flight task with a 1.5 s
   safe-point delay after cancel draining in ≥ 1.4 s and ≤ 5 s to
   `Canceled` (so the join is proven to wait, not trivially satisfied);
   and a real `OutputCommitter::commit` producing a JSON-RPC
   `notifications/resources/updated` frame with the record uri and
   `kind: "created"`.

## Consequences

- Remote Pi sessions can run algorithms and receive pushed notifications
  for their own artifacts; polling stays the fallback, SSE stays the push
  channel (no new wire shape).
- SIGINT/SIGTERM on `--mcp-http` unwinds through the shared drain chain
  (in-flight tasks cancelled, engine joined within its bounded deadline)
  and exits 0 instead of dying by signal. A second SIGINT/SIGTERM aborts
  immediately via `SIG_DFL`.
- A task submitted by a session that is later `DELETE`d (or disconnects)
  **keeps running** in the process-global TaskCenter; `endSession` drops
  that session's subscriptions, connections and queued calls — it does
  not cancel its tasks (ADR 0222's session-teardown rules cover in-flight
  HTTP requests, not background TaskCenter work). Another session that
  knows the `execution_id` can still poll it; its result commits to the
  workspace as usual.
- `DataManager` notifications are process-global, but each `McpServer`
  projects only its own `m_outputSubscriptions`, so one session never
  receives another session's subscribed output events unless both
  subscribed to the same uri (uri-keyed semantics).
- Pre-existing (unchanged here, recorded out of scope): `TaskCenter::shutdown()`
  already calls `JobEngine::shutdown()` and discards its stuck-worker count,
  making the later `JobEngine::instance().shutdown() > 0` guard in
  `main.cpp` (and in stdio's teardown) unreachable as a stuck-worker
  check — the engine is stickily terminated and returns 0 on a second call.
  Changing that touches stdio exit behaviour and is left to a separate track.
- A remote operator of the bridge must distribute the CA certificate of
  the server they intend to reach; the failure mode is a typed,
  actionable refusal naming `EXP_RS_MCP_HTTP_CA_FILE`.
- Out of scope (unchanged): OAuth / Resource Server forms, certificate
  auto-rotation, HTTP/2, server-side event backlogs / reliable replay,
  the Pi default-backend switch.
