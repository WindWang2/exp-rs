# DECISIONS — feature-platform-capabilities-202612

Running log of decisions taken under the GOAL's Autonomy defaults (no questions asked; each entry: situation → options → taken default → rationale).

## Phase 0

### D-001 — referenced review report absent (Phase 0 step 4)
- Situation: `review/swarm-full-2026-11-10/FINAL_REPORT.md` (§3.1 harness init order, §3.4 #43 STAC parser defect) does not exist in the repo. `review/` contains a different set: `findings/{operators,pi}.md`, `issues/F-OPS-*.md`, `issues/F-PI-*.md`, `r6/`, `DEEP_REVIEW_R2.md`, censuses.
- Options: (a) stop as unresolvable; (b) record UNDETERMINED and apply the two principles directly from the GOAL's own statement of them.
- Taken: (b). Principles applied: (1) projection APIs (recipe prompts, observability snapshots) must NOT replicate harness initialization order — they read already-initialized singletons/stores or return typed "unavailable"; (2) the UI layer does not duplicate compensation for upstream STAC parser defects — STAC parse stays in `src/geospatial/stac` (the transport/data authority per `review/r6/DECISIONS.md` WP-F), UI only projects parse results.
- Evidence: `ls review/swarm-full-2026-11-10/` → No such file or directory; `find . -maxdepth 3 -name FINAL_REPORT.md` → only `.planning/*` hits.

### D-002 — open-PR overlap resolution (Phase 0 step 3)
- Verified via `gh pr view <n> --json files` for all 11 open PRs (#2241–#2252; #2246 absent = closed/not found, consistent with "11 open PRs").
- Overlaps found:
  1. **PR #2242 + #2247** touch `data/processing/algorithm_meta/capability/rs-temporal-*.json` (20 files) — inside WP E write scope. **Resolution:** WP E will not modify ANY existing sidecar file; it only ADDS new sidecars for algorithms that lack one + the scripts/tests. If a missing-sidecar gap overlaps a file #2242 touches, it is not a gap (file exists). Rebase may bring #2242's fixed versions in — no conflict expected since we never touch those files.
  2. **PR #2245** touches `src/app/CMakeLists.txt` (adds experiment_studio sources) — WP A/C/D need the same file for new dialog sources + tests registration. **Resolution:** keep `src/app/CMakeLists.txt` in scope; edits are additive target-sources lines in a different section than #2245's; conflict risk handled at rebase (runbook step 4). Excluding it would make A/C/D unbuildable, which the overlap rule cannot intend.
  3. **PR #2245** touches `tests/CMakeLists.txt` — same situation; new test families require registration. `tests/CMakeLists.txt` is treated as a mechanical registration file (same status as `src/app/CMakeLists.txt`), recorded here.
  4. **PR #2243** does NOT touch `src/app/stac_client.*` (verified file list: display/qgis_display_manager, remote_map_uri.h, providers/wms/*) — WP D unaffected. GOAL's suspicion (§Phase 0.3) resolved: no exclusion needed.
  5. No open PR touches `src/agent/mcp_server.*`, `src/agent/harness/recipe_catalog.*`, `src/runtime/observability/**`, `src/runtime/gpu/**`, `src/geospatial/doctor/**`, `src/geospatial/cog/**`, `src/app/main_window_docks.cpp`, `src/app/main_window_misc.cpp`, `pi/exp-rs-spatial.ts`.
- ≥50% Mission coverage check: none of the 11 PRs implements any of A–E (all are fix/merge of defects) → no stop condition. Proceed.

### D-003 — main checkout state
- The main checkout (`/home/kevin/projects/rs-studio/main`) carries 76 uncommitted modified files matching in-flight PR content (#2242 sidecars, #2243 qgis_display, #2245 studio/main/CMakeLists, #2248 jobs). These belong to other tracks. Untouched; all track work happens in the worktree off `origin/master` = `c728cf9a` (clean).

### D-004 — subagent roster (locked)
- #1 Phase 0 baseline audit (read-only Explore) — launched.
- #2 Phase 7 adversarial review (read-only).
- #3 Phase 7 standards/spec review (read-only).
- If any fails or returns empty → main agent performs that review inline, recorded in EVIDENCE.md; no replacements.

### D-005 — prompts capability advertisement (Phase 2)
- Situation: the initialize branch advertises only `tools`; GOAL write scope lists only the prompts/list + prompts/get branches in mcp_server.cpp.
- Taken: one additive block advertising `prompts: {listChanged: false}` in the initialize result. Without it no MCP client would discover prompts, making B dead on arrival; the addition is a capability declaration, not an execution path.

### D-007 — prompts/get render semantics (Phase 2)
- Options: (a) render = instantiated AgentPlan JSON (echoes resolver-resolved absolute paths — violates completion-gate "messages 不含本机路径"); (b) render = structured recipe projection (title/intent/steps/outputs/verification) with caller arguments echoed verbatim; resolution stays at execution time.
- Taken: (b). Validation in the projection = declared-slot name check + required-slot presence (typed HarnessError → -32602); render cap 64 KiB → -32000; shared credential redaction applied. Gate satisfied by construction (the render cannot add a path it never resolved).

### D-008 — WP E sidecar location (Phase 5)
- Facts: `tests/test_algorithm_meta_drift.cpp` pins the TOP-LEVEL `data/processing/algorithm_meta/*.json` set to exactly the 59 descriptor-generated files (size equality + byte-identical regeneration + every id resolving through AtomicAlgorithmRegistry/RSOperatorRegistry adapters). The 50 toolbox_manifest ids (`gdal_tools:*`, `otb_tools:*`, `qgis_algorithms:*`) are not in that descriptor catalog, so top-level placement would break the drift test — which this track must not modify (not in Write scope).
- Taken: new sidecars land in `data/processing/algorithm_meta/toolbox/` (new subdirectory). Subdirectory extension is the sanctioned pattern (`capability/` precedent; the drift test scans only top-level FILES). `coverage.py` matches manifest ids against sidecars in top-level + `capability/` + `toolbox/` by id field or canonical filename (`idToFileName`).

### D-009 — test subdirectories (Phase 2/5)
- `tests/agent/` and `tests/processing/` do not exist upstream; GOAL Write scope names `tests/agent/test_mcp_prompts.cpp` and `tests/processing/test_algorithm_meta_coverage.cpp` — created as written, registered in `tests/CMakeLists.txt` (mechanical registration per D-002).

### D-010 — COG validator private-host env seam (Phase 4)
- Facts: `validateCog` refuses remote private/loopback hosts unconditionally; `probeRemote` owns its own per-call policy (default allows loopback); the STAC client already solves the identical problem with `SICNU_STAC_ALLOW_PRIVATE` + test-side `ScopedEnvFlag` RAII.
- Taken: `validateCog` gains the same env opt-in (`SICNU_COG_ALLOW_PRIVATE`, same shared flag semantics, Qt-free reader mirroring stac_client.cpp). Default posture unchanged (refusal); loopback HTTP fixtures set both flags per test case. The production story is consistent: browsing a loopback STAC catalog already requires SICNU_STAC_ALLOW_PRIVATE=1, and badge validation rides the same opt-in.

### D-011 — batch landing acceptance semantics (Phase 1 fix)
- Facts: `RsScanPool::isStale()` cannot distinguish "user canceled this generation" from "superseded/closed". A canceled Data Doctor batch's landing IS the honest final report (partial items marked cancelled) — dropping it left the panel busy forever (test caught it).
- Taken: Data Doctor accepts a landing iff its generation equals `activeGeneration()`; the WORKER-side stop still uses isStale (owner death or cancel stop the scan). STAC badges keep isStale (hide→cancel→drop is their contract) but take ONE generation per results page — per-row nextGeneration() made every row supersede its siblings (test caught it). Both fixes are test-driven; recorded because they sharpen the pool-generation contract for future callers.

### D-012 — dialog test registration prefix (Phase 6)
- Facts: the GOAL gates select families with `ctest -R test_<target>`; `sicnu_add_io_test` always prefixes `${NAME}::` but `sicnu_add_dialog_test` did not forward TEST_PREFIX, so dialog cases registered under bare Catch2 names and the gate regex matched nothing.
- Taken: optional TEST_PREFIX forwarding added to `sicnu_add_dialog_test` (same D15 mechanism as the other adders; existing callers unaffected — no prefix passed, no behavior change), and the three track dialog tests pass explicit prefixes. `test_algorithm_meta_coverage` already used sicnu_discover_tests with a prefix.

### D-013 — badge-test environment flags (Phase 4)
- The badge state machine covers the full pipeline (catalog item → asset selection → remote validation), so its loopback fixtures need BOTH opt-ins: `SICNU_STAC_ALLOW_PRIVATE` (asset-href egress policy in selectCogVsicurlHref) and `SICNU_COG_ALLOW_PRIVATE` (D-010). Set per case via ScopedEnvFlag RAII; production never sets them.

### D-014 — recipe catalog size drift (Phase 2 test fix)
- The shipped recipe catalog holds 101 recipes (not the assumed 100+ with "unpaged returns all" semantics — prompts/list defaults to one 50-item page plus an honest `total`). The pagination test therefore pins page mechanics (default page ≥50, cursor walk visits `total` prompts exactly once, cap ≤100) instead of a snapshot count, so catalog growth cannot flake the suite.

### D-015 — mechanical scope notes (Phase 7 standards review, findings 2/3/7)
- `src/app/main_window.h` (+2 dock member pointers) and
  `src/geospatial/CMakeLists.txt` (+5 source registrations) are outside the
  GOAL's enumerated WP A/C file lists but are mechanically required for the
  listed files to compile/link — same justification class as D-002's CMake
  entries; both hunks purely additive. Accepted and recorded here.
- `mcp_server.cpp` additions beyond the two branch bodies: the initialize
  `prompts` capability broadcast (D-005), the three pagination/render
  constants and their includes — all prompts-surface support; `resources/*`
  branches untouched (verified: resources/list still answers the baseline
  empty list verbatim).
- `pi/exp-rs-spatial.ts` `claimedPiNames` extension: required by the GOAL's
  own naming defaults (the two bridge tool names must be collision-guarded).
- `data_doctor.cpp` DOCTOR_CHECKPOINT hooks + `runDoctor`→`runDoctorImpl`
  factor-out: the mechanism by which the mandated "新增批量诊断 API" exposes
  cancellability; public `runDoctor(path, options)` signature and behavior
  unchanged (nullptr control).
- `cog_validator.cpp` env seam (D-010) explicitly signed off by standards
  review #3 finding 2 as "additive and behavior-preserving by default".

### D-016 — runtime observability metrics columns (Phase 8 fix)
- Standards review #3 finding 4: the "First delta" column could never render
  data (the `TraceEvent` struct carries no such field; the code never parsed
  the detail payload). Honest-projection rule → drop the column rather than
  ship a dead UI promise. Metrics table is now Run | Status | Elapsed.

### D-017 — STAC validation cancel/stale semantics (Phase 8, review R2-1/2/3)
- `CogRemoteOptions::cancelled` is the kernel's cooperative hook; it fires at
  phase boundaries only (entry / post-probe / pre-structural) and yields the
  kernel-only state "cancelled" — NOT a badge state (the five-state badge
  taxonomy is unchanged; canceled callers drop their landing anyway).
- The dialog wires the predicate to `RsScanPool::isStale(generation, ownerKey)`
  with the owner key captured on the GUI thread; hiding or superseding a page
  therefore frees workers at the next boundary. Reads already in flight are
  bounded by per-request transport timeouts, not a per-asset wall clock —
  stated in code comments and EVIDENCE rather than claimed as a 20 s total.
- A stale landing is terminal and visible: the row's badge becomes "—"
  ("no verdict was produced for this row") instead of sitting at "checking"
  forever. Concurrency bound: the sanctioned scan pool's 2 workers (inside
  the GOAL cap of 4 concurrent validations).
