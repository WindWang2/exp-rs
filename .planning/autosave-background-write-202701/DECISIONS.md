# DECISIONS — autosave-background-write-202701

Autonomy-default discharges (AGENTS.md §3.1 "surface options" duty). Every entry: options considered → taken default → why.

## D-1 · Serialization seam: staged-file write instead of `writeProject(QDomDocument&)`

The GOAL's stated seam (`界面线程用 writeProject(QDomDocument&) 得到文档字节`) is **not executable against the public API**: in the vendored tree `writeProject` is a SIGNAL (qgsproject.h :1846/:1878) and the full document assembly lives in the PRIVATE `writeProjectFile(const QString&)` (:3306). Emitting the signal from outside produces an incomplete document (projectlayers/properties/themes/etc. are assembled after the emission point).

Options:
- (a) Replicate the ~340-line assembly in the app layer on top of `writeProject(doc)` — **rejected**: not a public interface, drifts with every vendored-QGIS update, violates equivalence by construction.
- (b) Register a `QgsProjectStorage` and write through the storage branch — **rejected**: produces a ZIP (.qgz) format (violates Autonomy default 1: format = pre-change sync write), hijacks `mFile`/path-resolution semantics, `storage->writeProject` still runs on the UI thread.
- (c) **TAKEN**: UI thread runs the EXISTING dance with `project->write( stagingPath )` where `stagingPath` is a fresh file in `QStandardPaths::TempLocation` (fast local media). The two-stage split the GOAL wants is achieved at the target boundary: UI cost = assembly + one fast local write; the slow sidecar publish (fsync+rename on the project's storage) moves to the worker via `writeFileSyncAtomic`. Production `write()` itself already publishes atomically (ANTIGRAVITY QSaveFile path), so the staged file is complete-or-absent.
- Consequence recorded honestly: the UI thread still performs ONE fast local file write (not zero I/O); the expensive/slow-media I/O leaves the UI thread. Measured in WP-A; ADR 0226 "Consequences".

## D-2 · Relative-path base: force Absolute for the staged serialization, repair the entry in the bytes

`pathResolver()` uses the write TARGET as the relative base (qgsproject.cpp :3980–:4003). Today's sidecar copy carries `../`-relative sources (base = sidecar dir) and recovery resolves them against the sidecar dir. A temp-dir write under Relative mode would produce temp-relative sources — **recovery-breaking**.

Options:
- (a) Stage the temp file inside the sidecar dir (same base ⇒ byte-equal) — **rejected**: puts the full write on the possibly-slow project storage, defeating the track.
- (b) Force `setFilePathStorage(Absolute)` around the staged write (public API) and roll the LIVE project's entry back right after; then the worker repairs the `Paths/Absolute` entry INSIDE the staged bytes back to the project's original state (QDomDocument re-parse; QDom classes are reentrant; the bytes' layer sources stay absolute).
- (c) **TAKEN**: (b). Absolute sources in the sidecar file are a listed difference that is recovery-safe (they load regardless of sidecar location); the repaired `Paths/Absolute` entry keeps the RECOVERED project's path mode identical to today (it would otherwise persist `Absolute=true` and change the user's future saves — a recovery-visible difference that must be 补齐 per Autonomy default 2).
- Byte-level differences vs today's sync write (backup file, timestamps, source-path text) are enumerated in BASELINE §3/ADR 0226; recovery-equivalence is asserted by test (gate #2 fallback branch).

## D-3 · Flush point and the two-publishers race

`clearAutosaveSidecar` is the single choke point for save-success/edit-discard/project-switch/close ⇒ flush gate lives there, matched per project path. Publish stages serialize on one `std::mutex` (job publish stage holds it across copy-publish+marker-publish; UI-side clear and the close-timeout sync fallback run their publishes under the same lock, with an `abandoned` check at stage entry) ⇒ no two overlapping publishes and no publish-after-clear by construction. Options considered: generation-gated marker only (rejected: copy rename can still land after clear); thread-join-forever (rejected: violates the 5 s bound); sync-fallback-to-a-sidecar-suffixed-name (rejected: changes recovery semantics).

## D-4 · Existing-test adaptation scope

`test_session_window_wiring.cpp` asserts the sidecar exists immediately after `writeAutosaveSidecar()` returns. The contract legitimately changes (return = accepted-and-in-flight); the test gains a bounded idle-wait helper before its assertions. This is an autosave-related existing test touched minimally — recorded here as the GOAL's "tests/**（新增与自动保存相关的用例）" interpretation: adaptation of autosave subject tests to the new contract, no unrelated assertions touched. `test_contract_rulings_w1_app` source pins are NOT touched; the implementation keeps their literal strings truthful (PLAN.md §pin-compliance).

## D-5 · `writeAutosaveSidecar()` return value

Returns `true` when the autosave was accepted (staged + enqueued, or written synchronously in the fallback path); `false` on the existing failure conditions (no path/context/dirty/preflight-refused/dir/marker/invalidate/serialize-failure). Callers needing completion use the new `waitForAutosaveWriteMs(int)` (flush/idle helper, also the tests' bounded wait).

## D-6 · Delay-injection hook shape

`AutosaveWriter::setWriteDelayForTesting(std::chrono::milliseconds)` static setter writing an `std::atomic<long long>`; the worker sleeps that long between byte-read and publish. Production default 0 → a relaxed atomic load per write (zero overhead per Autonomy default 2). No env-var/config surface (nothing in production reads it).

## D-7 · Thread model

One worker `std::thread` per in-flight job (join in flush/completion), completion delivered via `QMetaObject::invokeMethod(window, lambda, Qt::QueuedConnection)` — no QObject in `AutosaveWriter`, no moc, `std::mutex`/`std::condition_variable` for flush. QDomDocument used ONLY inside the worker on locally-owned instances (reentrant; never touches `QgsProject`/widgets/layers). The backoff machine, notifications, interval clock stay on the UI thread.

## D-8 · Crash-or-valid protocol runs in the worker stage

REVISED from BASELINE §6: the marker read + `invalidateSidecar` move from the UI enqueue path INTO the worker's publish stage (read previous → invalidate → atomic copy → marker LAST), under the publish mutex. Consequences:
- the no-marker crash window shrinks back to exactly the publish duration (today's sync-write window) instead of serialize+publish;
- UI-side failures between staging and enqueue NEVER touch the sidecar (today's code also preflight-failed before invalidate — semantics preserved);
- a UI enqueue that is later abandoned (flush timeout) cannot have pre-invalidated the sidecar — strictly safer.
The GOAL's mission sentence "写失败时上一份自动保存完好" is preserved (previous copy untouched on copy-publish failure, previous marker restored from bytes re-read in the stage).

## D-9 · Flush lives in `clearAutosaveSidecar`; `closeEvent` untouched

`clearAutosaveSidecar` is the single choke point for save-success/edit-discard/project-switch/close. The flush (≤ 5 s wait → abandon) plus the close-specific synchronous fallback live THERE:
- fallback condition: flush timed out AND `projectPath == QgsProject::instance()->fileName()` AND the project is still dirty — save/switch/discard call sites naturally skip it (not dirty, or path mismatch), so only the close-with-dirty-project case pays the fallback;
- the fallback is the new PUBLIC `writeAutosaveSidecarSync()` — the pre-change body preserved so it reproduces TODAY's file bytes exactly (relative sources, no staging) — which also gives the equivalence test its legacy-shape producer;
- `main_window_misc.cpp` (where `closeEvent` lives) is NOT edited: the GOAL's write scope names `main_window.cpp` for 关闭时的冲洗, and hosting the flush in `clearAutosaveSidecar` (called BY closeEvent) achieves it without touching another file.

## D-10 · Source-pin compliance via an in-body completion lambda

`test_contract_rulings_w1_app` requires the literal `m_autosaveBackoff.onWriteCompleted( budget.elapsed(), kAutosaveBudgetMs )` inside `writeAutosaveSidecar()`'s body. A plain `QElapsedTimer budget` captured by value would measure serialize+publish+EVENT-LOOP-DELIVERY latency (a queued completion delayed by a busy UI would invent a slow write and falsely stretch the ADR 0224 interval). Instead the body defines a local
`struct AutosaveWriteBudget { qint64 serializeMs; qint64 publishMs; qint64 elapsed() const { return serializeMs + publishMs; } } budget;`
— `serializeMs` frozen when the staging write returns, `publishMs` taken from the typed result — so the verbatim pin string feeds the machine the HONEST write duration. The sync fallback feeds its own `QElapsedTimer` total (fully synchronous, no delivery lag).

## D-11 · Measurement harness is a permanent A/B test

WP-A registers `test_autosave_background` with the measurement case FIRST (compiles against the old path — `autosaveWriteBusy()` exists as scaffolding) and records trigger-to-return medians (few/many layers, 5 runs, median, printed) as the PRE-change baseline; WP-B re-runs the identical harness for the POST-change numbers. Tier 3 (injected background delay) is only meaningful post-change.

## D-12 · Build topology on the shared host

The GOAL's startup condition ("同批 01 已合入") is satisfied (#3050/#3051 merged), so a full baseline build is NOT required by Phase 0. Observed: a sibling session's build competes for the 16-core host (load ≈ 14, 6 cc1plus), and fresh worktree TUs are ccache misses (main checkout's tree covers an older master). Decision: kill the full build, build the TARGETED closure (`test_autosave_background test_autosave_store test_recovery_dialog test_session_window_wiring test_contract_rulings_w1_app test_atomic_fs_caller_contract`) at the preset's pinned `-j2`; `phase_gates`/`module_registry` are script tests (no compile). The full build is re-attempted at certification time if the gate needs it.

## D-13 · Master build blocker: minimal `slots`-identifier rename (P0, out of scope)

Origin/master (already at the GOAL's captured baseline `6d6d8ddb9`, commit `90181ed25c`) does not compile: two processing TUs use `slots` — a Qt macro expanding to nothing without `QT_NO_KEYWORDS`, which the `rs_processing_providers_qgis` subtarget does not define — as a variable name (`std::vector<BandSlot> slots;`). The GOAL's startup condition assumed 同批 01 had made master buildable; it did not cover this TU, and the track's entire verification duty (build green, targeted tests, `local-gate --fast`) is impossible without a compilable tree.

Options: (a) fix the two files (rename, 6 lines); (b) add `QT_NO_KEYWORDS` to the subtarget (invasive — the tree deliberately uses `emit` as a Qt keyword elsewhere); (c) report and stop (the runbook's step-9 path, but this is NOT one of its enumerated conditions and the fix is trivial). **Taken: (a)** — `slots` → `bandSlots` in `raster_calculator.cpp` + `band_math_algorithm.cpp`, zero behavior change, documented as `P0 (out of scope)` at the top of PR_BODY and in EVIDENCE.md's OUT_OF_SCOPE section per GOAL default 6. The edit is the smallest change that restores master's buildability; a maintainer can revert it independently of this track's content.

## D-14 · Phase-8 TU gate expectation update (out of write scope, convention-mandated)

Registering `session/autosave_writer.cpp` in `rs_app_shell_core` changes the app split's TU count, which `scripts/dev/check_phase8_processing_shell.py` pins (247 → 248; `rs_app_shell_core` 20 → 21). The gate script is outside the GOAL's write scope, but GOAL gate #7 requires `phase_gates` green and the script's own file documents the ESTABLISHED convention: every track that adds a TU appends a history line and bumps the expectation (see its comments `245→246 … 246→247`). **Taken**: update the two integers + append the history line naming this track and ADR 0226 — the same minimal mechanical class as D-13, revertible independently.

## D-15 · Review-finding dispositions (subagent #3, R3)

- F1 (P2) ADR ledger index: added the 0226 row to `docs/adr/README.md` + refreshed the stale "regenerated through 0221" prose. The remaining `index_missing=1` is the PRE-EXISTING 0225 omission (landed by its own track without a row; origin/master carries it) — reported to the maintainer in PR_BODY, not fixed here (out of scope, not this track's file).
- F4 (P3) PLAN.md stale protocol lines: annotated with the D-8 supersession (the plan text predates the revision).
- F6 (P3) EVIDENCE hygiene: fixed the malformed table row, pasted the required `git status --porcelain` outputs, re-recorded gate 12 with the unescaped regex.
- F7 (P3) "只做序列化" wording in USER_GUIDE/residuals: softened to name the one fast local staging write (the precise contract stays in ADR 0226).

## D-16 · Adversarial-review dispositions (subagent #2, R2: P0=0, P1=0, P2=2, P3=9)

- **R2-P2-1 (cross-project start failure)** — the writer is single-slot; a tick for the NEW project while the OLD project's publish was still in flight start-failed with a misleading typed error + backoff stretch. Options: (a) bounded `waitForIdle` before staging — rejected: reintroduces up-to-5 s UI blocking, and `start()` can STILL fail afterwards (an abandoned-but-unfinished job keeps `m_finished==false`); (b) quiet skip until the next interval — rejected: silently delays the save moment; (c) **TAKEN**: broaden the entry merge gate from `busyForProject(path)` to `busy()` — ANY in-flight job merges via `m_autosavePendingDirty`, and its completion re-drives the CURRENT project. One-line gate change, no UI wait, no false failure; the `start()` failure branch becomes genuinely unreachable from the GUI thread (comment updated). ADR 0226 Decision #4 reworded.
- **R2-P2-2 (soft 5 s flush bound)** — `condition_variable::wait_for` re-acquires the publish mutex before returning, so a close flush can block for 5 s + the tail of an already-running publish. **Taken**: document the soft bound (ADR 0226 Consequences, `autosave_writer.h waitForIdle`, `main_window.h waitForAutosaveWriteMs`, `clearAutosaveSidecar` comment); behavior kept — the ceiling is publish-tail-bounded, the same stall class the pre-change sync write cost on every tick.
- **Fixed P3s**: R2-P3-3 (`joinFinishedWorker` now rewrites the lifecycle flags UNDER `m_mutex`; `join()` provides thread-end synchronization), R2-P3-5 (`runPublishStage` aborts CopyFailed BEFORE invalidating when an existing marker is unreadable — mirrors the sync path's fail-closed read), R2-P3-6 (destructor comment: "no publish STARTS after destruction begins"), R2-P3-7 (`WriteScopeGuard` removes a staged attachments archive when the job was rejected — no TempLocation orphan on error paths), R2-P3-8 (`runJob` wraps the publish block in try/catch → typed CopyFailed instead of `std::terminate`), R2-P3-9 (RAII `AutosaveDelayReset` guard in every test case that sets a nonzero delay hook), R2-P3-10 (clarifying comments for the staging-time clock anchor and the ignored `waitForIdle` return).
- **Accepted P3s**: R2-P3-4 (a queued completion dropped at receiver destruction loses the final merged re-drive — only in teardown-without-`closeEvent`, process exiting; sidecar stays valid-but-one-step-old; noted in ADR 0226 Consequences), R2-P3-11 (`writeAutosaveSidecarSync` duplicates ~230 lines BY DESIGN — it is the ADR-listed equivalence baseline; the stale CMake banner comment predates this track).
