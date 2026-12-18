# BASELINE — outputs-management-phase3-202612

Captured: 2026-12-17 · worktree `/home/kevin/projects/rs-studio/exp-rs-outputs-management-phase3-202612`

## 1. Git baseline

- GOAL captured `origin/master` = `239ce0303` (2026-12-16).
- Fresh `git fetch origin --prune` → new `origin/master` = `1797bdcf19bb256782d8f9b4c62ffb7df89c5bc5`.
- `git log --oneline 239ce0303..origin/master | wc -l` → **140 commits**. Head of the range (first 15):

```
1797bdcf19 fix(ui): reject empty ROI spectra (#2584)
de9a2dc426 fix(ui): roll back failed spectral library saves (#2583)
6835566406 Merge pull request #2581 from WindWang2/devin/1797442971-interaction-required-gate
f19bcda4fc fix(agent): enforce interaction input schemas
c630010090 Merge pull request #2580 from WindWang2/devin/1797442803-native-raster-stats
f12d277f91 fix(processing): validate native raster statistics
94d713f235 Merge pull request #2579 from WindWang2/devin/1797442639-otb-binary-channel
4656a87042 fix(processing): declare binary morphology channel
326af638fe Merge pull request #2578 from WindWang2/devin/1797442509-otb-output-diagnostics
647a8d7200 fix(processing): preserve OTB failure output
43d86610b4 Merge pull request #2577 from WindWang2/devin/1797442256-compose-radiometric-vocab
57acad4440 fix(agent): normalize radiometric facts in chain gates
0abb22f401 Merge pull request #2576 from WindWang2/devin/1797441944-lab-mapspec-json
513f9c2751 fix(agent): close mapspec artifact JSON boundary
75583437ba Merge pull request #2575 from WindWang2/devin/1797441773-study-output-abort
```

None of the 140 commits touch this track's core write scope (`pi/mcp_bridge.ts`, `src/agent/mcp_resources.*`, `src/processing/framework/output_retention.*`) — verified via the PR overlap scan below plus `git log origin/master --oneline -- <files>` spot checks during Phase 6 rebase.

## 2. gh auth + open PRs

- `gh auth status` → logged in as `WindWang2` (keyring), exit 0. (GOAL's `$env:APPDATA` step is Windows-specific; on Linux the keyring backend works directly.)
- `gh pr list --state open --limit 50 --json number,title,headRefName,files` → 2 open PRs:

| PR | Branch | Files | Overlap with this track |
| --- | --- | --- | --- |
| #2582 feat(pi): 产品运行时 SDK 1.8.0 → 1.10.0、验收夹具版本解耦与桥接 pending namespace | `zcode/pi-sdk-1-10-and-fixture-sync` | 53 | `pi/exp-rs-spatial.ts` (pending-namespace segment — track 03), `pi/test/r42_c_pending_namespace.test.mjs`, `.gitignore`, pi/package* |
| #2566 ci: 工作流并发与路径过滤、队列报表、受管 env 预置与抖动监视 | `zcode/testenv-and-ci-queue-governance-202612` | 18 | `.gitignore` only |

- **Coverage verdict**: no open PR covers ≥ 50 % of this Mission. #2582 does NOT touch `pi/mcp_bridge.ts` (this track's exclusive file) and does not implement notifications/resources forwarding — its `exp-rs-spatial.ts` edits are the pending-namespace segment. This track keeps `exp-rs-spatial.ts` edits confined to the notification-handling section (WP A) and rebase-conflict awareness per runbook step 4. `.gitignore` overlap = additive whitelist lines only (append conflict at worst). Decision recorded in DECISIONS.md (D-3-1).
- `pi/mcp_bridge.ts` is untouched by any open PR → exclusive ownership confirmed.

## 3. MCP spec — `resources/subscribe` + `notifications/resources/*` wire shapes

Reference: MCP specification (resources subtree, protocol version 2024-11-05 as negotiated by this repo's bridges) + the exp-rs implementation (`src/agent/mcp_resources.cpp`, `src/agent/mcp_server.cpp`).

- **`resources/subscribe`** — client→server request, params `{uri: string}`. Server answers `{}` (empty result) on success; `-32602` on invalid uri / over-cap (`kMaxSubscriptionsPerSession = 64` per session). Requires the server capability `resources: {subscribe: true}` in the initialize result. Implemented server-side in phase 2 (`sendResourceSubscribe`, mcp_server.cpp:2007).
- **`resources/unsubscribe`** — params `{uri}`; unknown uri → `-32602 "not subscribed"`.
- **`notifications/resources/updated`** — server→client notification, params `{uri, kind, executionId, assetId}` (exp-rs extension of the spec's `{uri}`): one resource's state changed. `kind ∈ created|updated|discarded|archived`.
- **`notifications/resources/list_changed`** — server→client notification, params `{}` per spec (the collection listing changed; clients re-`resources/list`). exp-rs coalesces bursts inside a 250 ms window (`kOutputListChangedMergeMs`).
- Server-side projection: `OutputNotificationProjector` emits `updated` immediately for matching subscriptions and anchors one coalesced `list_changed` per 250 ms window; the stdio channel is the single transport (session key `"stdio"`).

## 4. Phase-2 assets (extracted)

From `.planning/outputs-management-phase2-202612/PR_BODY.md` §OUT_OF_SCOPE（记录）, verbatim:

> - 导出加密（仓库无加密原语；GOAL default 6 预列）。
> - 实时推送入 Pi 需 `mcp_bridge.ts` 转发入站通知（归 03 / 开放 PR #2262/#2263）；当前为 2 s 差分轮询（D-P5-1）。
> - 多会话/网络传输（订阅表已按会话键预留；当前仅 stdio 单会话）。
> - 归档事件的生产触发面（投影核心支持 `archived`；尚无应用保留转移的产线表面，D-P1-2）。

All four map to this track's Mission (① WP A, ② WP B, ③ WP C, ④ stays out of scope per autonomy default 6).

- **D-P5-1** (poll decision): the bridge dropped inbound notifications, so delivery degraded to a bounded 2 s `resources/list` diff poll (`SUBSCRIPTION_POLL_INTERVAL_MS`, exp-rs-spatial.ts:1129) converting deltas to `exp-rs.outputs.updated` Pi session messages via `diffOutputResourceLists` (pure, contract-tested).
- **D-P1-2** (archive trigger gap): `evaluateRetention` / `applyRetentionTransition` (temp→archived record projection) exist Qt-free; NO surface moves files or drives the committed→archived transition. `applyRetentionTransition` only rewrites an in-memory record — it never touches disk or the workspace store.
- **Subscription table design**: `OutputSubscriptionTable` (mcp_resources.h:170) — `m_bySession` + `m_byUri` dual maps, mutex-guarded, 64/session cap, idempotent duplicate subscribe, `dropSession` teardown, `hasSubscriberForEvent` match (exact URI or execution-level).

## 5. Interface inventory (Phase 0 step 6)

### pi/mcp_bridge.ts (867 lines) — inbound message loop

- `onStdout` (line 569) → NDJSON framing (`onLine`, line 619): JSON.parse; `id:null` error fan-out (line 630); **`if (msg.id === undefined || msg.id === null) return; // notification` (line 639) — the drop point** this track replaces with forwarding.
- Outbound: `request()` (line 656) with pending-map correlation, per-request timeout + `notifications/cancelled`; `notify()` (line 792) for outbound notifications; 4 MiB line guards both ways.
- Lifecycle: generation handshake (`serverInfo`/`protocolVersion`/`generations`), lazy respawn, circuit breaker (`fastCrashes`), `activeBridges` exit hook. `initialize` request currently sends `capabilities: {}` (line 452) and stores only `protocolVersion` + `serverInfo` from the result — **server capabilities are discarded today**; WP A stores them to detect `resources.subscribe`.

### pi/exp-rs-spatial.ts (1340 lines) — subscription surface

- `exprs_subscribe_outputs` (line 1196): `resources/subscribe` request → `ensureSubscriptionWatcher()` (2 s poll fallback). `exprs_unsubscribe_outputs` (line 1228): `resources/unsubscribe`.
- Poll watcher (lines 1129-1188): `subscriptionPollTimer` setInterval 2000 ms; `pollSubscriptionsOnce` health-gates on `bridge.protocolVersion !== null`, diffs snapshots via `diffOutputResourceLists`, and emits Pi session messages `pi.sendMessage({customType: "exp-rs.outputs.updated", content, display, details}, {deliverAs: "followUp"})` — **the session-message API and message shape WP A keeps**.
- `stopSubscriptionWatcher` wired into `session_shutdown` (line 377).
- `exprs_status` (line 1008): the surface where `push:` mode reporting lands.
- Track-03 overlap: the file's pending-namespace segment belongs to open PR #2582; this track edits ONLY the phase-2 subscription/notification section (lines ~1116-1253) plus the bridge-construction site to pass the notification handler.

### src/agent/mcp_resources.h — subscription table + projector

- `OutputSubscriptionTable` (session→URIs + URI→sessions, 64/session cap), `OutputNotificationProjector` (immediate `updated`, 250 ms coalesced `list_changed`, caller-owned clock), `parseOutputSubscriptionTarget` (strict two-form), `outputSubscriptionMatches`.
- `kOutputResourceSession = "stdio"` lives in mcp_server.cpp:1997 — the constant WP B replaces with a per-connection session id.

### results_panel / Dock export entries (WP D attachment points)

See DECISIONS.md D-4-1 for the design; harness facts verified in-repo: `src/agent/widgets/results_panel_widget.h` exposes the export/drop progress surface; `agent_copilot_dock_widget.cpp` registers panels with objectNames; `sicnu_set_test_env` + `QT_QPA_PLATFORM=offscreen` cover widget tests (`test_results_panel` precedent at tests/CMakeLists.txt:1818).

### CLI outputs commands

- `commandOutputs(sub, args, io)` (outputs_commands.cpp:162) — `kKnownSubs` gate at line 171; `argValue`/`hasFlag` parsing helpers; `invalidUsage`/`projectLoadFailure` typed ADR-0211 finishes; `purge` (line 507) is the flag-pattern precedent for `archive`.
- Exit codes: `exprs::ExitCode` — Ok=0, GenericError=1, ValidationFailure=2, ExecutionFailure=3, Cancelled=4, MissingDependency=5, InvalidInput=6, RuntimeUnavailable=7 (src/sdk/exprs/exit_codes.h:12).

### Test infrastructure

- `test_mcp_resources` (tests/CMakeLists.txt:1750): Catch2 + Qt6::Core + jsoncpp, compiles `mcp_resources.cpp` + `output_catalog.cpp` + `output_export.cpp` directly. `test_mcp_resources_sessions` (WP B) joins this binary family with its own target.
- `test_output_retention` (line 1770): retention semantics + audit-record round trip; `test_output_retention_archive` (WP C) follows the same Qt-free pattern.
- `cli_outputs` e2e (line 10042+): `cli_outputs_fixture` builds a REAL governed project (FIXTURES_SETUP), python drivers (`cli_outputs.py`, `cli_outputs_split.py`) run `$<TARGET_FILE:sicnu_geo_rs_cli>` subprocesses; `cli_outputs_archive` (WP C) reuses the fixture with a new driver.
- `test_results_panel` (line 1818): qt_add_executable widget-test precedent for `test_download_center` (WP D).
- Pi tests: `pi/test/*.test.mjs` under `node --test`; `fake_mcp_server.mjs` is the spawn-based fake (initialize/tools/list/tools/call modes); `resources_subscribe_bridge.test.mjs` shows the import-the-TS + source-level contract style. WP A adds `--push` modes to the fake + `r43_*` drivers.

## 6. Subagent #1 audit result

(To be appended after the read-only baseline audit completes — see REVIEW_LOG.md cross-references. If the subagent returned empty, the main agent's inline audit above stands as the audit record per the GOAL's subagent-failure rule.)
