# REVIEW_LOG — outputs-management-phase2-202612

Three independent review passes (GOAL Phase 7 + gate 9): subagent #2
adversarial, subagent #3 standards/spec, and the main-agent self-review
(implementation-time red→green loop findings, labeled SELF). Ledger format:

| ID | Source | Severity | Finding | Status | Fix/justification |
| --- | --- | --- | --- | --- | --- |

Gate 9: P0/P1 = 0 after disposition; `grep -cE '\| P0 \||\| P1 \|.*open'` → 0.

## Main-agent self-review (implementation loop, SELF-…)

All findings below were caught by the target tests during development and
fixed before the phase commits — recorded for honesty of the loop.

| ID | Severity | Finding | Status | Fix |
| --- | --- | --- | --- | --- |
| SELF-01 | P1 | `OutputPage::indexStale` was dropped by the shared `paginate()` (returned a fresh page) — stale fallback answered unmarked | fixed | queryByExecution sets the flag on the returned page (output_catalog.cpp) |
| SELF-02 | P1 | Qt coarse timer may wake up to ~5% EARLY: flush saw `now < deadline`, dropped the pending list_changed and (worse) left the window armed but unscheduled | fixed | `Qt::PreciseTimer` + flush re-arms for `pendingListChangedDueInMs` remainder (mcp_server.cpp) |
| SELF-03 | P1 | libstdc++ `is_regular_file(missing, ec)` sets ENOENT through ec on this toolchain — every fresh (missing) volume read as a stat failure → resume could never write | fixed | existence via `symlink_status` with ENOENT cleared; genuine errors stay fatal (output_export.cpp) |
| SELF-04 | P1 | Split entries' run-manifest `file` pointed at the bare name, but verification keys split entries on the `.manifest.json` suffix → `outputs verify` reported "missing exported file" for every split export | fixed | manifest `file` = volume manifest for split entries; verify walks parts + sum check (output_export.cpp) |
| SELF-05 | P2 | Drop-initiated exports opened modal `QMessageBox`es — deadlocks headless/unattended flows (off-screen tests hung) | fixed | drop flow (`m_exportFromDrop`) reports inline in the status label only (results_panel_widget.cpp) |
| SELF-06 | P2 | Dropped folder cannot BE the export destination: the atomic-publish contract requires a non-existent path, so a real file-manager folder drop always refused | fixed | export lands in `<dropped>/outputs-export-<timestamp>` (child inherits containment; core overlap refusal still applies) — D-P4-5 |
| SELF-07 | P2 | Split-mode cancellation published the partial destination, destroying the resumable staging state | fixed | split mode + cancellation does NOT rename; staging (complete volumes only) is the resume state (output_export.cpp) |
| SELF-08 | P3 | `QHash::erase(key)` does not exist in Qt6 (const_iterator only) — compile break caught at first build | fixed | `QHash::remove` (mcp_server.cpp) |
| SELF-09 | P1 | Preview thumbnail jobs raced process teardown: concurrent GDAL calls aborted inside libgdal (vector assertion) and a late `invokeMethod` targeted a destroyed widget — phase-1 `test_results_panel` passed its assertions then SIGSEGV'd/aborted at exit (exit 139) | fixed | Serialized all GDAL calls behind a process-wide mutex; replaced the detached `std::thread` with a `QFutureWatcher` parented to the widget (no widget access off-thread, auto-disconnect on destruction); `~OutputPreviewWidget` drains outstanding watchers (bounded by the thumbnail budget). 4 consecutive clean runs (output_preview_widget.cpp) |

## Subagent #2 — adversarial review (Phase 7)

(pending — fills when the review returns)

## Subagent #3 — standards/spec review (Phase 7)

(pending — fills when the review returns)
