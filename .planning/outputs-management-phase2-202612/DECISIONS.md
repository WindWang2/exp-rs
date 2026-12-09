# DECISIONS — outputs-management-phase2-202612

Every decision taken autonomously under GOAL "Operating envelope". Format: ID · context · options · taken default · rationale.

## Phase 0

- **D-P0-0 · Platform adaptation (Windows GOAL on Linux).** The GOAL's Phase 0 step 2 (`$env:APPDATA` + `gh auth status`), Build-resources section (`tasklist` for RSS) and any `.cmd`-specific notes are Windows PowerShell instructions. Options: (a) skip as N/A, (b) emulate. Taken: (a) — this host is Linux; `gh auth status` runs directly (authenticated, account WindWang2); RSS measured via `ps`/`top`; repo-root `.cmd` files ignored per D-028 anyway. Rationale: env-invariant intent (record gh auth, bound build resources) is preserved; the literal commands do not exist on this platform.
- **D-P0-1 · Missing review source.** `review/swarm-full-2026-11-10/FINAL_REPORT.md` does not exist (subagent #1 verified; phase-1 BASELINE recorded UNDETERMINED). Options: (a) treat as blocker, (b) adopt phase-1 D-001's four distilled hard rules as operative substitute. Taken: (b), rules restated in BASELINE.md §4. Rationale: the substance survives in GOAL.md's own quoting and phase-1 already adjudicated it.
- **D-P0-2 · PR overlap exclusions.** Options: (a) exclude every overlapping file from write scope, (b) exclude only semantically-owned regions. Taken: (b) — `pi/mcp_bridge.ts` stays excluded (open PRs #2262/#2263 own it; GOAL marks it read-only → 03). `mcp_resources.cpp`, `output_export.cpp`, `results_panel_widget.cpp` (#2266), `mcp_server.cpp`, `exp-rs-spatial.ts`, `ui-architecture.md`, translations (#2267) remain in scope because #2266/#2267 make localized additive fixes in regions disjoint from this track's segments, and none covers ≥ 50% of the Mission. Textual conflicts are handled at per-phase rebase (runbook step 4). Phase-2 additionally pledges non-regression of #2266's R2-01/06/07/13 fixes where they touch the same files.
- **D-P0-3 · Phase-1 OUT_OF_SCOPE mapping.** `resources/subscribe` → WP A/E; reverse task→assets index → WP B (catalog-level hash index as GOAL specifies `sicnu.output-index/1`; SQL-ization stays out — GOAL does not request it); split volumes → WP C; **export encryption stays OUT** (repo has no crypto primitive; GOAL default 6 pre-lists it as后续项).

## Phase 1 (WP A)

- **D-P1-1 · Session identity.** MCP here is a single stdio client; the protocol has no session id on `resources/subscribe`. Options: (a) one implicit session per server process, (b) per-uri global table. Taken: (a) — table keyed by a constant connection id, cap 64 enforced per session (satisfies "会话绑定" trivially and honestly; multi-session arrives with network transports, out of scope). The table API keeps a session key so the shape is transport-ready.
- **D-P1-2 · Archive push trigger.** No production surface applies `applyRetentionTransition` today (only CLI purge evaluates retention; nothing archives). Options: (a) skip archived kind, (b) projector supports `archived` + wire where state transitions become observable. Taken: (b) — the projector/table accept `archived` events (tested at core level); server wiring covers created/updated/discarded from DataManager signals; the archived production trigger is documented in docs as arriving with a retention-application surface. Rationale: honest capability; no fake events.
- **D-P1-3 · Event source.** Commit/discard reach the server through `DataManager` signals (`assetAdded/assetChanged/assetRemoved`) rather than direct `OutputCommitter` coupling — the committer is instantiated per caller while the DataManager is the single process-wide authority the server already holds (`m_dataManager`). `output_committer` hooks (allowed scope) are used in WP B for index invalidation, where the transactional seam lives.

## Phase 2 (WP B)

- **D-P2-1 · Index placement.** Hash index inside `OutputCatalog` (same Qt-free TU), persisted via explicit `saveIndex/loadIndex(path)`; adapters choose the file location. Options: (a) separate Index class + catalog composition, (b) in-catalog. Taken: (a/b hybrid) — index state lives in OutputCatalog private members (O(1) by construction, cannot desync from records), persistence exposed as free-standing member operations. Rationale: "查询 O(1) 且分页不变" with zero adapter drift.
- **D-P2-2 · Stale semantics.** On `loadIndex` content mismatching live records or on missing file: queries fall back to linear scan, results carry `index: stale`, index rebuilt in the same call frame (GOAL default 2). `removeRecords` invalidates affected execution buckets only (no full rebuild on discard).

## Phase 3 (WP C)

- **D-P3-1 · Split manifest shape.** GOAL default 1: `<name>.partNN` + `<name>.manifest.json` (volume order, per-volume sha256, total size). Taken: ONE manifest per export directory describing all volumes (schema `sicnu.output-split-manifest/1`), consistent with phase-1's single-manifest convention; `verifyExportedTree` extended to check parts.
- **D-P3-2 · Resume granularity.** Per-part resume: on restart, each part with valid prefix (size ≤ target, sha256 of written prefix matches running hash) continues; any mismatch → part truncated and restarted, run records `resume-rejected`. CLI `--resume` only meaningful with `--split-size` (validated: lone `--resume` → usage error).

## Phase 4 (WP D)

- **D-P4-1 · Drag-drop export target policy.** Allowed targets = directories the user explicitly drops onto (the OS drop action IS the explicit user path action), refused when inside the governed asset root (overlap check reuses `exportOutputsToDirectory`'s core rejection). Preview/drag sources are the governed files; destinations follow GOAL default 5.
- **D-P4-2 · Thumbnail source.** Raster thumbnails via `raster_display_service` (existing seam); JSON/report via bounded text view. >2 s generation → placeholder icon + async completion.

## Phase 5 (WP E)

- **D-P5-1 · Inbound notification path.** `pi/mcp_bridge.ts` is read-only (03 / open PRs own it) and has NO server→client dispatch — verified at Phase 5 start: `mcp_bridge.ts:639` `if (msg.id === undefined || msg.id === null) return; // notification` drops inbound notifications with no callback/emitter seam. Options: (a) touch the bridge (forbidden), (b) subscription tools + shell-side diff poller emitting the same event shape, (c) reach into the private dispatch via `as any` subclass hacks. Taken: **(b)**. `exprs_subscribe_outputs` / `exprs_unsubscribe_outputs` ride the protocol requests (server-side subscription is real and stateful — WP A), and the shell segment runs a diff-poll (`resources/list` every 2 s while subscriptions exist) converting snapshot deltas into Pi session events carrying the GOAL-default payload `{uri, kind: created|updated|discarded, executionId, assetId}`. The pure diff helper is a named export (`diffOutputResourceLists`) so `resources_subscribe_bridge.test.mjs` unit-tests it directly (import-the-TS style, like `mcp_bridge.test.mjs`). Docs state the limitation verbatim: real-time push needs `mcp_bridge.ts` to forward inbound notifications (track 03 / open PRs); until then delivery is the 2 s poll. Rationale: mission outcome (agent learns of new outputs without manual polling) delivered without touching forbidden files; zero protocol lies on the C++ side.

## Budget escalations

(none yet — appended per GOAL when a phase exceeds 1.5× allocation)
