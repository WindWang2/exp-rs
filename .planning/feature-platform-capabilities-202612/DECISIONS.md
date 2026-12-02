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
