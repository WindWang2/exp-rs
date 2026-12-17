# DECISIONS — outputs-management-phase3-202612

Unattended mode: every taken decision lives here (options considered → default applied). Autonomy defaults 1-7 from the GOAL are inherited wholesale and not re-listed except where implementation had to pick a concrete shape the GOAL left open.

## Phase 0

### D-0-1 · Build preset on Linux

- Options: (a) GOAL names development preset `build-dev`; (b) AGENTS.md quick commands name `linux-dev`.
- **Taken**: use whatever `CMakePresets.json` actually defines for Linux development (verified at configure time in Phase 1; the configure exit code lands in EVIDENCE.md). GOAL precedence over AGENTS.md applies only on real conflict; if both preset names exist they configure the same development entry, so the first that configures cleanly on this host is used and recorded. Build/test evidence always cites the exact preset + exit code.

### D-0-2 · gh auth step adapted to Linux

- GOAL's `$env:APPDATA` prelude is a Windows-only workaround for the gh keyring backend. On this Linux host `gh auth status` worked directly (exit 0, account WindWang2). Taken: record as-is; the intent (verified login before PR scans) is satisfied.

### D-0-3 · Open-PR overlap handling

- #2582 (track 03) touches `pi/exp-rs-spatial.ts` (pending-namespace segment) but NOT `pi/mcp_bridge.ts`; #2566 touches only `.gitignore`. Neither covers ≥ 50 % of the Mission → proceed. Confined-edit rule for this track in `exp-rs-spatial.ts`: only the phase-2 subscription/notification section and the bridge construction site; if a rebase conflict appears there, the pending-namespace segment always resolves toward origin/master's version (03 owns it).

### D-0-4 · Archive state visibility without touching read-only scope

- Options: (a) extend `collectOutputRecords` (src/agent/spatial_tools/governance_tools.cpp) to map a persistence marker → Archived; (b) ledger-overlay in the CLI `outputs list` path.
- (a) requires editing a file outside the write scope (spatial_tools is neither listed writable nor read-only; the conservative reading is do-not-touch) and changing the shared collector vocabulary mid-track. (b) keeps all edits inside `output_retention.*` + `outputs_commands.*` (both writable), stores the fact in the GOAL-mandated `sicnu.output-archive/1` ledger, and leaves lineage (assetId-keyed, untouched) and the reverse index (executionId→assetIds, assetIds unchanged) intact by construction.
- **Taken**: (b) ledger overlay. `outputs list` joins collected records with the ledger and projects `state=archived` + cold path for entries whose original file is gone. MCP `resources/read` for an archived asset answers RESOURCE_MISSING (honest: the live file is gone; cold copy is in the archive manifest). Recorded as a known cross-surface asymmetry (P3, documented in docs/cli/outputs.md).

## Phase 1

### D-1-1 · Bridge notification seam shape

- Options: (a) constructor option `onNotification`; (b) public `setNotificationHandler` / on-demand listener set.
- **Taken**: (a) constructor option `onNotification` — mirrors the existing `onGeneration` option pattern, keeps handler registration atomic with construction (no window where notifications drop), and stays test-friendly. Getters (`serverCapabilities`, `pushCapable`, notification counters) expose state without a second subscription API.

### D-1-2 · Backpressure queue mechanics

- GOAL default 4 fixes the contract (≤ 256, drop-oldest, count). Implementation picks: FIFO drained asynchronously (microtask-batched), one in-flight drain, handler exceptions caught + counted (never crash the read loop), queue cleared on generation change so a respawned child's stale frames never replay into the new generation (same rationale as the buffer reset in spawnAndInitialize).

### D-1-3 · list_changed handling in the shell

- `list_changed` carries no params (spec), so the shell computes deltas by re-listing `resources/list` once per notification and running the existing `diffOutputResourceLists`. This reuses the phase-2 pure function and keeps a single delta→session-message path for both push and fallback modes. `updated` notifications bypass the re-list (payload already carries uri/kind/executionId/assetId).

### D-1-4 · Push/fallback selection + respawn re-subscribe

- Capability check: `bridge.pushCapable` (server advertised `resources.subscribe`). Push mode does not start the poll timer; the active-subscription set (shell-side, mirroring what was successfully subscribed) is re-issued on every generation ≥ 2 handshake because subscriptions are per-server-process state. Fallback mode keeps the phase-2 poll watcher unchanged. `exprs_status` reports `push: push` / `push: fallback-polling` plus the dropped-notification counter.

## Phase 2

### D-2-1 · Session key source

- GOAL default 1: "订阅会话键 = MCP 连接的会话 id". For the stdio transport the connection is the McpServer process itself; the taken key is a per-instance generated id (`stdio-<pid>-<seq>`, unique across instances in one test process), set at construction, exposed via an accessor, and dropped on teardown. A multi-session transport would set the same member per connection — the seam (member + accessor + dropSession) is the deliverable; inventing an HTTP transport is out of scope.

## Phase 3

### D-3-1 · Move semantics (cross-volume)

- GOAL default 2 fixes the failure contract: rename-only per file (atomic), cross-volume rename failure → batch rollback + IO error (ExecutionFailure per ADR 0211 mapping; the CLI error text names the volume cause). A copy+delete fallback was rejected: it is not atomic per file and would silently do bulk copies the GOAL did not ask for.

### D-3-2 · Ledger location

- `sicnu.output-archive/1` ledger lives next to the project file (`<project>.output-archive.json`) — restore must be discoverable from the project alone (`outputs restore --asset` carries no dest), and the cold dir may be on removable storage. The ledger is rewritten atomically (temp + rename) on every archive/restore mutation.

### D-3-3 · Manifest sha256 in ledger entries

- Each archive batch writes `manifest.json` (export-manifest shape: per-file sha256 + sizes) into the cold dir; the ledger entry records that manifest's sha256 so a later `outputs verify <coldDir>` (existing command) can check the cold copy. This reuses `verifyExportedTree`/manifest machinery instead of inventing a second format.

## Phase 4

### D-4-1 · Download center persistence location

- `sicnu.download-history/1` under the user's app-data dir (`QStandardPaths::AppLocalData`, resolved via QSettings org/app consistent with the app), rolling ≤ 500 entries. The GUI needs no project to show history; CLI runs do not write it (the CLI is a different surface with its own envelope output).

### D-4-2 · Re-run semantics

- Re-run re-executes the recorded export operation (same selection + dest + options) through the same async export path the results panel uses; failures land back in the history as a new row (status failed). No speculative scheduling/retry logic.

### D-4-3 · Sensitive path display

- Dest paths are user-chosen local paths; the widget displays them verbatim (truncated in the middle for narrow columns) but never logs them to global logs; copy-manifest copies only the manifest path string. The adversarial review checks this surface (subagent #2 duty).

## Phase 2 (implementation)

### D-2-2 · Session-key seam shape

- The key is generated per McpServer instance at construction
  (`stdio-<pid>-<seq>`, process-wide counter → dual instances can never
  collide — adversarial-review target), exposed read-only via
  `resourcesSessionId()`, rebindable via `setResourcesSessionId()` (the
  multi-session transport seam), and `dropResourcesSession()` drops the
  CURRENT key's rows (destructor calls it). The subscribe/unsubscribe
  branches address the current key only. The Qt-free table needed NO
  change — it was already session-keyed; the fix was production using the
  constant `"stdio"`.

## Phase 3 (implementation)

### D-3-4 · Archive core stays Qt-free (std::filesystem + jsoncpp)

- `output_retention.cpp` gains the production actions in the same idiom as
  `output_export.cpp` (std::filesystem + `platform/portable.h` + jsoncpp +
  the export hashing helpers) — no Qt dependency added; `test_output_
  retention_archive` links only Catch2 + Qt6::Core (QTemporaryDir) +
  jsoncpp.
- Budget checks are METADATA-first: >500 files or >2 GiB refuse before any
  file is touched, so oversized batches cost zero disk effects.
- Batch atomicity: one `rollback` lambda per action (archive: move-back +
  best-effort removal of dirs CREATED by the batch — deepest first,
  never anything that pre-existed; restore: move-back). The ledger is
  loaded BEFORE any move (malformed ledger fails closed), and saved AFTER
  the moves — a ledger save failure rolls the moves back (a moved file
  without a ledger row would be unreachable for restore).
- Rollback trigger for the unit test: a pre-created regular file blocking
  the second target's parent directory makes the mid-batch
  create_directories/rename fail deterministically (same failure class as
  a cross-volume rename, same rollback path).

### D-3-5 · Cold manifest = export-manifest vocabulary

- The archive batch writes `manifest.json` (sicnu.output-manifest/1) into
  the cold dir, so the EXISTING `outputs verify <cold-dir>` command checks
  archived bytes unchanged — no second manifest format. Restore rewrites
  the manifest without the restored entries (recomputing per-file sha256
  from the remaining cold files) so verify keeps describing reality.

## Phase 4 (implementation)

### D-4-4 · Store path + test override

- The history store is `QStandardPaths::AppLocalDataLocation +
  download-history.json`; `SICNU_DOWNLOAD_HISTORY` overrides it so
  offscreen tests never pollute a developer's real history (the widget
  itself needs no services — the test constructs it directly).
- Re-run is a REQUEST, not an implementation: the widget emits
  `rerunRequested(assetIds, dest)`; the dock resolves ids against the live
  stores and drives the panel's existing async export path — there is no
  second export implementation to drift.

### D-0-5 · `src/agent/CMakeLists.txt` registration (scope note)

- The GOAL's write scope names `src/agent/widgets/download_center_*.{h,cpp}` as new files but omits the owning library's CMake list; adding the two sources to `sicnu_agent`'s sources is strictly necessary to build WP D. Recorded here as the (GOAL-text gap) deviation — review #3 flag R3-6.
