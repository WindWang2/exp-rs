# PLAN — outputs-management-phase2-202612

Execution follows the GOAL's phase order verbatim. This file records per-phase implementation targets and the concrete seams.

## Phase 1 — WP A: MCP resource subscription push

Core (Qt-free, `src/agent/mcp_resources.{h,cpp}`):
- `OutputResourceEvent{uri, kind: created|updated|discarded|archived, executionId, assetId}`.
- `OutputSubscriptionTable`: session-keyed (`sessionId` string; MCP stdio has one client — session = the connection id "stdio" unless arguments carry `_meta.sessionId`), per-session cap ≤ 64, mutex-guarded (rule D-001c). API: `subscribe(session,uri)→bool(tooMany)`, `unsubscribe(session,uri)→bool(existed)`, `dropSession(session)`, `matches(event)` → matched subscribers.
- `OutputNotificationProjector`: input events + subscription table → ordered list of outbound notifications; coalescing window 250 ms for `notifications/resources/list_changed` per execution (mergeWindowMs injectable for tests). Pure and deterministic.

Server adapter (`src/agent/mcp_server.{h,cpp}`, subscribe branches only):
- `resources/subscribe` / `resources/unsubscribe` method branches beside `resources/list` (same try/catch discipline).
- `sendResourceSubscribe/SendResourceUnsubscribe(id, params)`: validate uri (parseOutputResourceUri → -32602), cap check → `-32602 too many subscriptions`.
- Wire-up in `setDataManager`/`start()`: `assetAdded→created`, `assetChanged→updated`, `assetRemoved→discarded` events → projector → `sendNotification("notifications/resources/updated", {uri, kind, executionId, assetId})` + coalesced `sendNotification("notifications/resources/list_changed", {})`. Archived kind exposed in projector; production trigger documented (no wired archive surface yet).
- Completion-gate test `tests/test_mcp_resources_subscribe.cpp` (TestMcpServer subclass pattern): subscribe→commit→notification received; 250 ms merge; cap refusal; unsubscribe → silence.

## Phase 2 — WP B: reverse index

Core (`output_catalog.{h,cpp}`):
- `OutputCatalog` gains hash index `unordered_map<string, vector<size_t>> executionId→record slots`, maintained on replace/add/remove.
- New: `removeRecords(predicate/ids)` for discard invalidation; `findByExecution(executionId, limit, cursor)` O(1) lookup + same ordering/pagination contract; `indexStale()` flag; stale fallback → linear scan + result marked `index: stale` + same-frame rebuild.
- Persistence: `saveIndex(path)` / `loadIndex(path)` — JSON schema `sicnu.output-index/1` `{schema, builtAtMs (epoch ms, toLongLong), entries: [{executionId, assetIds[]}]}`.
- Invalidation hooks (allowed scope): OutputCommitter commit/discard paths call a catalog-level invalidation callback when a catalog instance is attached (optional seam — no transaction semantics change).
- Test `tests/test_output_catalog_index.cpp`: O(1) query correctness, invalidation on commit/discard/state change, stale fallback + rebuild, persistence round-trip, ≤ 50,000 records rebuild < 5 s (bounded synthetic bench).

## Phase 3 — WP C: split & resumable export

Core (`output_export.{h,cpp}`):
- `ExportOptions` gains `splitSizeBytes` (0 = off) + `resume` mode inputs. Split naming `<name>.partNN` + `<name>.manifest.json` per volume set? — GOAL default 1: one `<name>.manifest.json` recording volume order + per-volume sha256 + total size (single manifest for the volume set).
- Large single files: streamed chunked copy into parts; each part hashed while writing (single pass).
- Resume: `resumeExport(...)` — given destination + manifest(-in-progress), verify bytes written (size + sha256 of prefix); mismatch → discard partial part and restart that part (`resume-rejected` recorded in result); cancellation cooperative via shouldStop, mid-part interruption leaves a `.resume-state` record.
- CLI `outputs_commands.cpp`: `outputs export ... --split-size=<MiB>` / `--resume` (flag parsing local to outputs_commands; `cli_commands.cpp` untouched).
- Tests `tests/test_output_export_split_resume.cpp`: split → reassemble → sha256 equality; interruption mid-volume → resume completes; corrupted partial → resume-rejected + full restart. CLI e2e `cli_outputs_split` via existing fixture pattern.

## Phase 4 — WP D: preview & drag-drop

- New `src/agent/widgets/output_preview_widget.{h,cpp}` (`OutputPreviewWidget`): raster thumbnail (≤512 px, ≤2 s budget, downsampled read) via raster_display_service; JSON viewer (bounded, plain-text render) for json/report kinds.
- `results_panel_widget`: preview pane follows selection; drag-drop from list rows → QMimeData with record ids + source paths; drop targets outside governed asset root export via worker thread (by-value records — rule D-001a) with progress list + cancel (reuses m_exportCancel pattern).
- Out-of-allowed-root drop targets → refusal message (GOAL default 2).
- Test `tests/test_results_panel_preview_dnd.cpp` (offscreen): preview renders both kinds; drag mime data correct; out-of-root rejection; cancel flags cooperatively.

## Phase 5 — WP E: bridge subscription + docs

- `pi/exp-rs-spatial.ts` subscription segment only: `exprs_subscribe_outputs` / `exprs_unsubscribe_outputs` shell tools riding `resources/subscribe`/`resources/unsubscribe`; notification → session event mechanism designed against McpBridge's public API (bridge file untouched). Doc "Pi bridge" section updated.
- `pi/test/resources_subscribe_bridge.test.mjs` (node --test, source-level + fake server style).
- Docs: `docs/agent/mcp-resources.md` (subscribe section), `docs/agent/asset-output-tools.md`, `docs/cli/outputs.md`, `docs/ui-architecture.md` (preview pane).

## Phase 6 — tests/docs/translations

- Full gate suite run; translations regenerated (`resources/translations/sicnu_zh_CN.ts` lupdate-convention per repo tooling); `check_translation_freshness.py`; theme parity test.

## Phase 7 — 3 read-only subagents (adversarial + standards) → REVIEW_LOG.md; Phase 8 fixes; Phase 9 rebase + existence assertions + push + PR.

## Commit cadence

One commit per phase (runbook step 3); rebase onto origin/master after each (step 4). `git status --porcelain` output pasted into EVIDENCE.md per phase.
