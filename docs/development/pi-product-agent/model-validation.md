# Model validation evidence

The normal application reuses the existing model settings and secret store.
Real-provider validation runs through its packaged GUI and native tool host.
Loopback SSE fixtures validate deterministic contracts and are reported
separately from StepFun calls. A candidate PR-head application is labelled as a
candidate; the final Windows application must come from synchronized master.

Enable the existing trace bootstrap with `SICNU_TRACE=1` and a fresh
`SICNU_TRACE_DIR`. Each accepted, traced conversation round produces a bounded
`agent.run.metrics` observation in the shared trace sink. Extract only that event
into validation evidence: the global trace can contain unrelated diagnostics and
must not be copied wholesale into a report or artifact.

Metrics contain backend, terminal classification, provider invocation attempts,
usage report counts and coverage, numeric tokens, monotonic elapsed time and
time to first content/reasoning delta. They contain no profile IDs, endpoints,
headers, prompts, model text, tool payloads, raw provider errors or credentials.
They do not schedule, approve, cancel, retry or publish work.

`elapsed_us` includes model and tool/approval waiting through conversation
settlement. It excludes initial installation verification and does not prove
native task or asset completion. `first_model_delta_us` is the first observed
content/reasoning delta, not an exact provider first-token timestamp. Attempts
include compaction and failed invocations; they are not confirmed billable HTTP
requests. Explicit cancellation remains cancelled; destruction before any
settlement is incomplete.

Native tracing requests standard OpenAI streaming usage and preserves final
empty-choice usage frames. Other clients and untraced Native runs keep their
previous request body. Pi SDK usage and provider SSE usage have different source
labels. SDK defaults may contain zero when the provider omits usage. Missing or
partial coverage remains explicit; observed token sums are not invented totals.
Cached input is a subset of prompt tokens and reasoning is not double-counted.

`cost_status` is `unpriced` and `cost` is null. Currency cost needs a separately
verified provider bill or dated price source; SDK default zero proves neither
free requests nor savings. Report every attempted scenario and its denominator,
with error, cancellation and incomplete outcomes distinguished. A successful
single scenario is not a stable error-rate or performance estimate.

Record host and owned Node process working-set/private-byte peaks and CPU deltas
externally, without command-line or environment dumps. Keep package source SHA,
full artifact inventory, sample interval and measurement gaps with those results.
The scientific oracle remains the native task, validated GeoTIFF pixels/CRS,
asset ID and input lineage; assistant prose and runtime metrics cannot replace it.

## Acceptance driver (pi-p4-p5-acceptance-default)

`scripts/pi_p4_acceptance.py` runs the env-gated acceptance test case in
`tests/test_python_agent_gui_delivery.cpp` and writes per-run evidence plus a
summary report. Its fixture mode drives the in-product Pi backend through a
staged host-Node prefix speaking the real `pi/product-runtime` protocol; its
`--real` mode drives the configured provider endpoint and requires the
credential environment variables plus an installed Pi product prefix and a
prepared managed Python environment. Credential values are read from the
environment only, injected through the product config source, and scrubbed
—together with the credential variable names— from every artifact the driver
writes. A missing environment is reported as `not-executed` (driver exit 3),
never as a pass. Reports live in `build-logs/pi-p4-real/`; screenshots are
written only to the `SICNU_PI_P4_SCREENSHOT_DIR` directory. Metrics in the
evidence files are the `agent.run.metrics` snapshot fields exactly as defined
above: fixed statuses and numbers, `cost_status` unpriced, no profile,
endpoint, prompt, model text or tool payloads.

## Local-model-service mode (pi-acceptance-host-agnostic-202612)

`--local-service` is the third driver mode: it proves the "SDK 与模型兼容"
acceptance row against a REAL model loop without any cloud dependency. The
driver starts `pi/product-runtime/test/fixtures/openai_server_acceptance.mjs`
(a scripted loopback-only OpenAI-compatible SSE service) under the prepared
SDK Node, assembles a self-contained install prefix from the prepared stages,
verifies it with `prepare_pi_product.py --verify-install`, spawns the real
installed product entry `main.mjs`, and acts as the `sicnu.pi/1` protocol host:
it validates the handshake against the stage receipt hash, submits prompts,
answers host tool requests and records the model/usage/tool/terminal frames. The fixture
answers are scripted into the five classes the row requires (multi-turn,
streamed tool-call arguments reassembled by the SDK, a scripted HTTP 429
provider refusal, a non-zero usage frame, terminal `settled` states plus
`[DONE]`), so the evidence records assertion booleans and counters only —
endpoints, keys and model answer text are never written. The driver runs a
fixed three-sample suite (tool loop, session follow-up and provider error),
within the six-sample cap and with each sample bounded to five minutes. This
mode exercises the real SDK session (model streaming, tool execution,
checkpoint-capable session assembly) end to end; it does not substitute for
the `--real` cloud row or for the GUI acceptance paths.

## Pinned-SDK 1.11.0 rerun (pi-sdk-1-11-and-probe-readiness-202612)

The local-service mode and the in-test loopback fixtures were rerun against
the pinned 1.11.0 SDK: the full Node/SDK suite passes 69/69 with the staged
Node 24.22.3 and the merged install prefix (`--verify-install`), the
`SettingsManager.drainErrors()` envelope assertion still holds (no diagnostics
leak on 1.11.0), and the AuthContext patch red/green pair was redone on the
new distribution (unpatched closure authorizes 39 ambient OpenAI models in the
synthetic-decoy home; the patched closure authorizes none). The driver itself
needed no change — it reads `PI_VERSION` from `pi/product-runtime/version.mjs`
(single source), so a report records `pi_version: 1.11.0` without edits. Real
cloud sampling stays a separate `--real` row (credential variables unset on
this host: `not-executed`).

## Pinned-SDK 1.12.0 rerun and acceptance preflight (pi-sdk-1-12-and-acceptance-closure-202612)

1.12.0 is a supply-chain security release (`semver` 7.8.5 → 7.8.6, GHSA-rfgr-cjwv-66j6)
with no new API and no wrapper change; the same validation skeleton was rerun on
the new pinned distribution (see the track EVIDENCE for every exit code). The
driver grew one read-only addition: `scripts/pi_p4_acceptance.py --preflight
[--json]` reports, per acceptance-matrix row, the recorded verdict with its
evidence anchor, live host runnability, and every missing prerequisite with a
remedy command; `--json` writes `build-logs/pi-acceptance/matrix.json` (schema
`sicnu.pi-acceptance/1`). Credential variables are presence-only booleans there —
values and credential variable names never reach an artifact, and a set-but-bogus
stage path never counts as satisfied. `docs/development/pi-product-agent/
acceptance-runbook.md` documents how to rerun every matrix row on any host.
