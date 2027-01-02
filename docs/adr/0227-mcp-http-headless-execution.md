# ADR 0227 — MCP HTTP: headless task execution and remote bridge endpoints

- Status: accepted (2027-01)
- Track: mcp-http-headless-execution-remote-202701 (GOAL 04)
- Extends ADR 0222 / 0223 / 0225. PR #3037's honest declaration left a
  platform gap ("dispatched tasks never complete in headless HTTP mode") and
  an explicit follow-up ("the bridge client still accepts loopback only").
  Both are closed here. **The default posture does not move**: with none of
  the new endpoints or flags, stdio behaves byte-for-byte as before, the
  listener's bind/auth/scope/rotation/cap/throttle/TLS semantics are
  unchanged, and an HTTP session's algorithm execution returns the SAME
  typed result shape as the same request over stdio (one dispatcher, one
  TaskCenter, one commit path).

## Context

After #3017/#3024/#3037 a remote client could connect encrypted, subscribe,
and download existing artifacts — but asking it to RUN an algorithm got no
result: the MCP surface answers `execute_algorithm` with
`{execution_id, status: "running"}` and completion is observable only
through `get_execution_status` polls and notifications. In the #3037-era
tree the dispatched task never reached a terminal state in the headless
HTTP host, and the documented `run_workflow` sample was rejected by the
workflow validator, so the push leg had no real trigger at all. Separately,
the Pi bridge's `parseHttpEndpoint` kept both schemes loopback-only
(tls-and-push DECISIONS D-8), so a server legally bound to a non-loopback
address with a token + TLS could not be reached by the bridge that exists
to talk to it.

## Decision

1. **The execution face is host-wired, not bridge-owned — and it is now
   pinned by tests instead of by a reproduction.** The `--mcp-http` host
   branch in `src/app/main.cpp` installs the same headless execution
   dependencies the stdio `McpServer::start()` performs (workspace sandbox,
   bare `DataManager`, `TaskCenter::setCatalog`,
   `ProcessingJobAdapter::registerProcessingJobExecutor()`, the JobEngine
   fallback executor, the per-session `setServerSetup` injection), and the
   same bounded teardown (drain on exit: `TaskCenter::shutdown()` cancels
   every in-flight task and joins the engine; the JobEngine shutdown is
   bounded and refuses the exit on stuck workers). The bridge never gains
   execution authority; sessions keep per-instance `McpServer`s whose
   `ToolCallDispatcher`s submit into the process-global TaskCenter, so
   progress, cancel and results bind to the submitting session by rpc id,
   exactly as over stdio. On the repaired tree (master `5dcd616996` plus
   the `slots`-macro build fix) the #3037-era observation "dispatched tasks
   never complete headless" does NOT reproduce: the same
   `rs:radiometric_calibration` request reaches a typed `completed` result
   in ~2 s over HTTP and over stdio with field-identical payloads, and the
   typed failure path fails in ~2 s instead of hanging. The two host shapes
   were compared item by item and differ only in the stdio transport
   (StdinReader / `mApp`); no execution-face delta exists between the
   #3037 verification baseline and this tree. The historical gap therefore
   belonged to a tree state that was never fully compiled (the `90181ed25c`
   payload broke `rs_processing_providers_qgis` until the build repair), and
   its root cause cannot be reconstructed from today's evidence. This track
   does not pretend otherwise: it records the comparison and the
   reproduction results, and pins the execution face with
   `test_mcp_http_headless_execution` (five cases) and the real-process r50
   leg so a regression of that shape cannot pass unnoticed again.

1b. **A committed output notifies the subscribed session after its
   provenance exists.** The real defect found while proving the push leg:
   `OutputCommitter::commitImpl` calls `registerSource()` — which emits
   `assetAdded` synchronously — BEFORE `attachDerivationRecord()` writes the
   derivation. `McpServer::handleOutputAssetAdded` resolved the record at
   emission time, but a record needs the provenance task reference for its
   execution identity (`collectOutputRecords`), so the lookup missed and
   `notifications/resources/updated` never fired: a subscribed session saw
   the artifact only through later polls (observed live — zero
   notifications, record visible in `resources/list` moments later). The
   existing suites drove `notifyOutputEvent` directly and never exercised
   the real ordering. The fix defers the lookup by one event-loop turn
   (`QMetaObject::invokeMethod(..., Qt::QueuedConnection)` on the session
   instance): the single-threaded commit stack always completes the
   provenance write before any queued call runs, the committer's commit
   semantics stay untouched, and no new signal is introduced.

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
   `EXP_RS_MCP_HTTP_CA_FILE` names a parseable PEM anchor: the pinned CA is
   what makes a named remote host trustworthy, hostname/chain verification
   ride node:https' defaults (nothing allow-listed, no override hatch),
   and a non-loopback https WITHOUT the CA file is a typed refusal before
   any request leaves the process. This supersedes the loopback-for-both-
   schemes ruling of tls-and-push DECISIONS D-8; D-8's stated reason (ii) —
   "this track's gates are all loopback-verifiable" — no longer holds for
   this track, whose gate is precisely the remote leg.

4. **Admission.** The acceptance matrix gains `mcp_http_headless_execution`
   (r50 + `test_mcp_http_headless_execution`): the real process executes a
   dispatched algorithm to a typed result with notifications and a
   `resources/read` byte fetch over loopback AND over this host's
   non-loopback address (typed `not-executed` on hosts without one); a
   read-only token gets the typed refusal without a task being created;
   two concurrent sessions observe only their own executions.

## Consequences

- Remote Pi sessions can finally run algorithms and receive pushed
  notifications for their own artifacts; polling stays the fallback, SSE
  stays the push channel (no new wire shape).
- The exit path of an HTTP host cancels in-flight work instead of racing
  static destruction — same fail-closed shape the GUI and stdio exits
  already had.
- A remote operator of the bridge must distribute the CA certificate of
  the server they intend to reach; the failure mode is a typed,
  actionable refusal naming `EXP_RS_MCP_HTTP_CA_FILE`.
- Out of scope (unchanged): OAuth / Resource Server forms, certificate
  auto-rotation, HTTP/2, server-side event backlogs / reliable replay,
  the Pi default-backend switch.
