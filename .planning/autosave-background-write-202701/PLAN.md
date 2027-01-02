# PLAN — autosave-background-write-202701

## The seam (D-1, DECISIONS.md)

Vendored `QgsProject` exposes no document-without-file API (`writeProject` is a signal; assembly lives in private `writeProjectFile`). The split therefore is:

- **UI thread (per autosave tick):** unchanged guards/preflight/mkpath/marker-read/`invalidateSidecar`; then the existing temp-handler dance (`writeProject` signal handling: catalog embed, `onProjectWrite` detached, `WriteScopeGuard` restores identity/dirty/handlers) but writing to a **fast local staging file** `QStandardPaths::TempLocation/sicnu-autosave-<pid>-<uuid>.qgs` via `project->write(stagingPath)` under **forced `Qgis::FilePathType::Absolute`** (rolled back on the live project right after; keeps relative-path mode semantics of the user's project intact in memory). UI cost = document assembly + one local-temp write+fsync.
- **AutosaveWriter worker thread (`src/app/session/autosave_writer.{h,cpp}`, registered in `rs_app_shell_core`):** read staging bytes → XML repair (restore the project's ORIGINAL `Paths/Absolute` entry state inside the bytes, so the published sidecar keeps the project's path mode; absolute layer sources are a listed, recovery-safe difference) → `writeFileSyncAtomic(sidecarCopy, bytes)` → move attachments zip if present → `writeSidecarState(marker)` → delete staging files → typed result to the window via `QMetaObject::invokeMethod` queued lambda. **(Superseded per D-8: the marker read + `invalidateSidecar` moved INTO this worker publish stage — the crash-or-valid protocol runs entirely here, not at UI enqueue time.)**
- Backoff input = `budget.elapsed()` where `budget` is a by-value-captured `QElapsedTimer` started at serialize begin — elapsed() read at completion = serialize+background wall time (ADR 0224 semantics preserved; source-pin string kept verbatim).
- Stallors: max 1 in-flight job; extra tick → `m_autosavePendingDirty=true` (merge; re-drive once on completion). Flush on `clearAutosaveSidecar` (≤ 5 s wait; save/switch: abandon+clear; **close**: abandon + `writeAutosaveSidecarSync()` fallback = the pre-change synchronous path, then clear).
- Failure: previous copy+marker preserved (atomic publish; marker restored from pre-read bytes when the copy was not replaced); typed error + backoff stretch (existing texts reused; new strings only for background-failure report).
- Crash-or-valid protocol: ordering unchanged, stage moved per D-8 — read previous marker → invalidate → copy publish (atomic) → marker LAST, all in the worker publish stage under the publish mutex.

## Pin compliance (`test_contract_rulings_w1_app` source pins)

- `autosaveTick()` keeps `m_autosaveBackoff.effectiveIntervalSec( intervalSec )`.
- `writeAutosaveSidecar()` body contains, inside the function's own braces (completion lambda defined in-body): verbatim `m_autosaveBackoff.onWriteCompleted( budget.elapsed(), kAutosaveBudgetMs )` (lambda runs on UI thread at completion; `budget` captured by value), `m_autosaveBackoff.effectiveIntervalSec( configuredSec )`, `notifyAutosaveIssue`.

## Work packages

- **WP-A (Phase 1):** staging-file seam in `writeAutosaveSidecar` (still synchronous publish for now? NO — WP-A = measurement + delay hook + equivalence probe). Concretely: (a) `AutosaveWriter` skeleton with the test delay hook + staged-bytes plumbing; (b) the equivalence probe as a temporary scratch target → results into BASELINE §3; (c) measurement harness numbers into BASELINE §4. Commit.
- **WP-B (Phase 2):** full async path in `main_window.cpp` (enqueue/merge/flush/failure) + `AutosaveWriter` worker (repair, publish, restore). Commit.
- **WP-C (Phase 3):** `tests/test_autosave_background.cpp` (≥ 8 cases: responsiveness ×2s-delay/0ms-timer, trigger-to-return, equivalence+recovery-read, in-flight merge ×2 publishes, failure preserves previous+marker+typed error+backoff, flush ≤5s, flush timeout→sync fallback valid, staging orphan sweep, attachments-move optional) + `tests/CMakeLists.txt` registration line + adapt `test_session_window_wiring` (bounded idle wait). Commit.
- **WP-D (Phase 4):** ADR 0226 + ADR 0224 ruling-12 pointer line + `session-resilience.md` autosave section + USER_GUIDE zh/en autosave paragraph + `master-residuals.md` UI3-02-F13 line + zh_CN translation regeneration + certification runs (all new targets post-rebase, `local-gate --fast`, `phase_gates`, `module_registry`, baseline table targets). Commit.
- **Phase 5:** subagents #1/#2/#3 (read-only) → REVIEW_LOG.md.
- **Phase 6:** fix findings, rebase, existence assertions, `local-gate --fast`, push, PR.

## Build/test discipline

- `cmake --preset linux-dev` (done at Phase 0) / `cmake --build --preset linux-dev` with `CMAKE_BUILD_PARALLEL_LEVEL=2`; `-j1` fallback on resource trigger; 60 s CPU/RSS logging during builds.
- Targeted tests only: `ctest --preset linux-dev -R '<family>'` (preset pins `-j1` + offscreen); `ctest -N` match-count recorded BEFORE each evidentiary run.
- No `scripts/dev/run_fast_suite.py` anywhere in EVIDENCE.md.
