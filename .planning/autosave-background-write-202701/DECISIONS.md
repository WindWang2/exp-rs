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
