# REVIEW_LOG — autosave-background-write-202701

Three read-only reviews land here (subagents #1/#2/#3), each with a findings table.

## R1 — Baseline audit (subagent #1, read-only, 2027-01-02)

Scope: verify BASELINE.md claims (path inventory, difference list, measurement baseline, test targets) against origin/master @ 5dcd616996 and the vendored QGIS source.

Verdict: **0 claims refuted.** 2 wording nuances (both fixed), 1 remote-state item recorded as unverifiable from inside the agent (justified).

| ID | Severity (P0–P3) | Finding | Disposition (fixed / justified) |
| --- | --- | --- | --- |
| R1-1 | P3 | BASELINE.md implied the staged-copy `Paths/Absolute=false` state is universal; in vendored QGIS the persisted value is settings-conditional (user-set absolute-path mode persists `true`); the staged copy must therefore FORCE absolute mode regardless of the setting, which the implementation does via the WriteScopeGuard | fixed — BASELINE.md wording corrected to "forced absolute mode on the staging write, restored on the live project" |
| R1-2 | P3 | ADR-0224 backoff stretch was described as a stepped/multi-level tier; the implementation is a single-shot stretch per over-budget write (up to 8×, restored after two consecutive in-budget writes) | fixed — BASELINE.md wording corrected to single-shot stretch |
| R1-3 | P3 | Remote-state claims (origin branch absence, open-PR list) are point-in-time `gh` reads from Phase 0; the agent cannot continuously re-verify remote state | justified — Phase 0 evidence table records the exact commands + exit codes; runbook re-checks re-run before push |

## R2 — Adversarial review (subagent #2, read-only, 2027-01-02)

Scope: attack the background-stage design and answer the GOAL's seven P0/P1 audit questions against the actual code (commits b8eb966d54 / 6e1bf91042 / cc35274464).

**Gate-6 per-call confirmation (worker stage, `runJob` → `runPublishStage`)**: `writeDelayMs()` atomic load → sleep → `readAllBytes` (worker-local `QFile`) → `repairAbsoluteEntry` (worker-local `QDomDocument`, reentrant) → lock → abandoned-check → `AutosaveStore::sidecarProjectPathFor`/`sidecarStatePathFor` (pure string ops) → `readAllBytes` → `invalidateSidecar` (POSIX unlink) → `writeFileSyncAtomic` (POSIX open/write/fsync/rename) → attachments read + atomic publish → `writeSidecarState` (JSON + atomic write) → `removeAllStaging` (`QFile::remove`) → atomic counter → `m_finished`/`notify_all` under the lock → one `QMetaObject::invokeMethod(receiver, functor, Qt::QueuedConnection)`. **No `QgsProject` / QWidget / `QgsMapLayer` / provider / NotificationStore / backoff object is touched**; job/callback state is copied into locals before use; lifecycle flags mutated under `m_mutex` (now uniformly, incl. `joinFinishedWorker`).

**Seven audit answers**: Q1 thread safety CLEAN · Q2 no publish-after-clear / no interleave (single publish-mutex critical section; Save-As re-point covered by the `fileName()` gate) · Q3 merge terminates, no material loss · Q4 no torn-copy window (pred holds after mutex reacquire; marker only validates atomically published bytes) · Q5 crash-or-valid strictly no-worse than pre-change (no-marker window shrank: publish-only vs serialize+publish) · Q6 delay hook production-clean (no production callers; one process per binary) · Q7 source pins PASS for the right reason (verified by replicating the pin's exact extraction — block 495–785 contains all required literals, the negative pin is absent).

Verdict: **P0 = 0, P1 = 0; 2 × P2, 9 × P3.**

| ID | Severity (P0–P3) | Finding | Disposition (fixed / justified) |
| --- | --- | --- | --- |
| R2-P2-1 | P2 | Single-slot writer: a write for project B start-failed (misleading typed error + backoff stretch) whenever a job for a different path (old project after a switch/Save-As) was still in flight; the "practically unreachable" comment was wrong | fixed — entry merge gate broadened to `busy()` (any in-flight job merges; completion re-drives the CURRENT project); start-fail branch now genuinely unreachable from the GUI thread, comment corrected (D-16) |
| R2-P2-2 | P2 | The 5 s flush bound is soft: `wait_for` re-acquires the publish mutex before returning, so close-time UI block = 5 s + publish tail; ADR + headers underquoted it | fixed — soft bound documented in ADR 0226 Consequences, `autosave_writer.h waitForIdle`, `main_window.h waitForAutosaveWriteMs` and the `clearAutosaveSidecar` comment; behavior kept (publish-tail-bounded, same stall class as the pre-change sync write) |
| R2-P3-3 | P3 | `joinFinishedWorker` rewrote `m_finished`/`m_abandoned` unlocked; `runJob` reads job/callback state unlocked (safe only via happens-before) | fixed — flag rewrite now under `m_mutex`; `join()` provides the thread-end synchronization |
| R2-P3-4 | P3 | A queued completion dropped at receiver destruction loses the final merged re-drive — teardown-without-`closeEvent` only (process exiting; sidecar stays valid-but-one-step-old) | justified/accepted — every confirmed close/switch/discard routes through `clearAutosaveSidecar` which resets the merge flag; corner noted in ADR 0226 Consequences |
| R2-P3-5 | P3 | Worker-side previous-marker READ failure did not abort before `invalidateSidecar` (read-fail + invalidate-success + copy-fail would degrade old-valid → unrecoverable; the sync path fails closed) | fixed — `runPublishStage` aborts with CopyFailed BEFORE invalidating when an existing marker is unreadable |
| R2-P3-6 | P3 | Destructor comment overclaimed ("nothing publishes after destruction begins") | fixed — reworded: no publish STARTS after destruction begins; an in-flight stage finishes under the join, never torn |
| R2-P3-7 | P3 | A rejected job (catalog-embed or start failure) orphaned the staged `_attachments.zip` in TempLocation | fixed — `WriteScopeGuard` removes the staged attachments file alongside the staging copy when the job was not accepted |
| R2-P3-8 | P3 | No try/catch in `runJob`: an exception inside the publish stage escapes the thread functor → `std::terminate` | fixed — publish block wrapped in try/catch, mapped to the typed CopyFailed outcome |
| R2-P3-9 | P3 | Nonzero delay hook could leak into the next test case on a mid-test REQUIRE failure (structurally safe today, fragile for future cases) | fixed — RAII `AutosaveDelayReset` guard declared in every case that sets a nonzero delay |
| R2-P3-10 | P3 | `m_lastAutosaveMs` anchors at staging acceptance (one publish tail earlier than pre-change); `clearAutosaveSidecar` ignores `waitForIdle`'s return | fixed (clarifying comments) — behavior accepted: drift = one publish tail per write (the stall class the sync write had every tick); the second `busyForProject()` disambiguates the ignored return |
| R2-P3-11 | P3 | `writeAutosaveSidecarSync` duplicates ~230 lines of the staged path (by design); `src/app/CMakeLists.txt` banner "(19 TU)" stale vs the phase gate's 21 (pre-existing) | justified — the duplication IS the ADR-listed equivalence baseline (drift-guarded by the equivalence test); the banner predates this track (churn out of scope) |

## R3 — Standards review (subagent #3, read-only, 2027-01-02)

Scope: AGENTS.md build discipline, docs/ADR ledger conventions, planning-file hygiene, user-guide wording.

Verdict: **P0 = 0, P1 = 0; 2 × P2, 4 × P3** (a seventh checked item — phase-gate edit convention — was verified conformant, no finding).

| ID | Severity (P0–P3) | Finding | Disposition (fixed / justified) |
| --- | --- | --- | --- |
| R3-F1 | P2 | `docs/adr/README.md` lacked the 0226 index row and its "complete index" prose was stale | fixed — 0226 row added, prose refreshed; the pre-existing 0225 index gap is flagged for the maintainer (not created by this track) |
| R3-F2 | P2 | EVIDENCE.md gaps: the 6 BASELINE targets were not re-run post-change; local-gate row pending; REVIEW_LOG rows pending | fixed — 6 targets built + run post-change (`100% tests passed out of 45`); local-gate row recorded with GATE_EXIT=0; REVIEW_LOG rows written (this file) |
| R3-F4 | P3 | PLAN.md still read as if `QgsProject::writeProject` were a document assembler; the D-1/D-2 pivot superseded work package text | fixed — supersession annotations added inline at the affected PLAN.md sections |
| R3-F5 | P3 | DECISIONS.md D-14 (phase-8 TU gate expected-count edit 247→248) lacked the full justification trail | fixed — D-14 expanded with the gate script's own history-line convention reference |
| R3-F6 | P3 | EVIDENCE.md hygiene: one malformed table row, un-pasted `git status --porcelain` outputs, gate-12 regex escaping inconsistent with the GOAL's literal command | fixed — row repaired, porcelain outputs pasted per work package, gate-12 re-run with the unescaped regex (0 matches) |
| R3-F7 | P3 | USER_GUIDE.md / USER_GUIDE.en.md / master-residuals.md wording overclaimed ("never freezes" style absolutes the implementation does not guarantee) | fixed — softened to the actual contract (UI thread does serialization + one fast staging write; slow publication off-thread) |
