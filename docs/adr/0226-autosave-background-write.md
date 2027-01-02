# 0226 — Autosave background write: serialize on the GUI thread, publish on a worker

Status: accepted (autosave-background-write-202701 track, 2027-01)
Deciders: agent track `zcode/autosave-background-write-202701`; lands the follow-up that ADR 0224 ruling #12(c) reserved ("后台快照写记为后续 track") and closes UI3-02-F13 (issue #2857's last item).

## Context

The autosave sidecar write (ADR 0219 D2, backoff per ADR 0224 #12) ran entirely on the GUI thread: every interval, the UI froze for the duration of `QgsProject::write` — serialization PLUS the disk I/O against the project's storage, which is the expensive half on slow or network media (#3050 "Still open", #2857 UI3-02-F13). The project object is bound to the GUI thread, so the write cannot simply move to a worker.

Phase 0 forensics (track BASELINE §3) found the seam the GOAL assumed does NOT exist: `QgsProject::writeProject(QDomDocument&)` is a **signal** (qgsproject.h :1846/:1878), and the full document assembly lives in the **private** `writeProjectFile(const QString&)` (qgsproject.cpp :3306) — there is no public document-without-file API, and upstream-shaped alternatives (a `QgsProjectStorage` write would produce a ZIP and hijack path semantics) violate the format contract. What IS public and decisive: `pathResolver()` uses the write TARGET as its relative-path base (:3980), and `setFilePathStorage` (:376) can force absolute path mode.

## Decision

Split the autosave at the **target boundary**, not inside the serializer:

1. **GUI thread — stage.** `writeAutosaveSidecar()` keeps every guard, the `canWrite` preflight, the sidecar-dir mkpath and the temporary `writeProject`-handler dance (catalog embed, `onProjectWrite` detached, scope guard restoring identity/dirty/handlers), but writes to a fresh **staging file** in `QStandardPaths::TempLocation` via plain `QgsProject::write(stagingPath)` — fast local media, assembly only in cost. The staging write runs under **forced `Qgis::FilePathType::Absolute`** (rolled back on the live project immediately after; the original entry state travels with the job), because a staging write under Relative mode would produce temp-dir-relative layer sources that recovery cannot resolve.

2. **Worker thread — publish.** `session/autosave_writer.h` (`AutosaveWriter`, registered in `rs_app_shell_core`) runs the crash-or-valid protocol on the staged bytes: read previous `state.json` → `invalidateSidecar` → repair the `Paths/Absolute` **entry** inside the bytes back to the project's original state (QDomDocument on locally owned instances; the absolute **sources** stay — listed difference) → publish the copy through AutosaveStore's atomic primitive (temp+fsync+rename) → move a staged attachments archive if one exists (faithful port: the sync write put it beside the target) → publish the `sicnu.autosave/1` marker **LAST** → remove staging files → report a typed result (`Ok / CopyFailed / MarkerFailed / Abandoned`) via one queued callback. The worker touches NO `QgsProject`/widget/layer/provider object; completion, backoff and notifications stay on the GUI thread.

3. **Cadence semantics unchanged.** The tick, the configured interval, the dirty gate and the ADR 0224 backoff machine are untouched (`autosaveTick()` has no new code). `m_autosaveBackoff.onWriteCompleted` is fed `serializeMs + publishMs` — the write's own wall time, with event-loop delivery latency deliberately excluded — through the same source shape the UI3-02-F13 pin checks; slow media still stretches the interval exactly as before. The over-budget notification and all existing notification texts are unchanged; new text exists only for the typed background failure.

4. **Merge, never queue.** A second save moment while ANY publish is in flight sets `m_autosavePendingDirty` — including right after a project switch, where the still-publishing job belongs to the PREVIOUS project (merging avoids a misleading start failure + backoff stretch for the new project; review R2-P2-1); when the job lands, exactly ONE more write with the current state runs (gate: two save moments → two publishes, final file = last modification).

5. **Flush in `clearAutosaveSidecar` (≤ 5 s).** That method is the single choke point for save-success, edit-discard, project-switch and close. It waits up to `kAutosaveFlushMs = 5000` for the in-flight publish of the SAME project; the close-flush timeout then falls back to `writeAutosaveSidecarSync()` — the pre-change synchronous write preserved verbatim (relative sources, no staging), public so tests and the flush contract share it — and the clear runs under the writer's **publish mutex** together with the worker's publish stage, so two writers can never interleave and nothing can publish after a clear. `closeEvent` itself is unchanged: every confirmed-close path already routes through `clearAutosaveSidecar` (save in `checkUnsavedChanges`, discard likewise, then closeEvent's own call).

## Byte-level differences vs the pre-change sync write (recovery-safe, listed)

| Difference | Why | Recovery impact |
| --- | --- | --- |
| Layer sources absolute (vs `../`-relative to the sidecar dir) | staging write resolves relative to TempLocation; Absolute mode keeps sources resolvable from anywhere | none — sources load regardless of sidecar location; the recovered project's path MODE is preserved by the entry repair |
| No `project.qgs~` backup beside the sidecar copy | the backup step keys off the target existing; the staging file never does | none — the backup is never read |
| `Paths/Absolute` entry equals the project's original state (repaired) | the staged bytes briefly carry `true`; the worker restores the original value — in practice explicit `false`, which `QgsProject::clear()` writes into EVERY project, so the entry is byte-identical to the sync write's (verified by `test_autosave_background::equivalence`); a project that genuinely lacks the entry is repaired to absent | none — the recovered project saves exactly as before |
| `saveUser`/`saveDateTime` timestamps | inherent | none — cosmetic |
| Attachments archive (when present) published under the project's name, not the staging base's | staging base differs from the project base | none — same final name as the sync write |
| Document prolog | `QgsProject` serialization emits `<!DOCTYPE qgis …>` without an XML declaration in BOTH shapes (pre-existing) | none — neither shape carries one |

Recovery reads both shapes identically (test: layer list, names, CRS, validity, resolved sources — `test_autosave_background::equivalence`).

## Consequences

- A GUI-thread autosave now costs the document assembly plus one fast local write; the slow-media fsync+rename moves off the UI thread (measured in the track BASELINE §4; per-run medians printed by `test_autosave_background::measurement`). The injected-delay seam (`AutosaveWriter::setWriteDelayForTesting`) is a test-only atomic with a zero production default.
- Failure semantics: copy-publish failure leaves the previous copy untouched and restores the previous marker (last good autosave stays recoverable, backoff stretches via the existing charge path); marker failure leaves the sidecar reading Missing (never Ok with half-published content). Abandoned jobs (flush/clear superseded them) notify nothing and charge nothing.
- The crash-or-valid protocol is unchanged in KIND (invalidate → copy → marker LAST) but runs in the worker: the no-marker window equals the publish duration (the sync write's window), and UI-side failures between staging and enqueue never touch the sidecar at all.
- Saving/switching/closing while a publish is in flight may block the UI up to 5 s (the flush wait) — a SOFT bound (review R2-P2-2): the wait re-acquires the publish mutex before returning, so the block extends by the tail of an already-running publish stage; the real ceiling is 5 s + publish duration, not 5 s. Same class of wait the synchronous write used to cost on every tick, now bounded and rare.
- The close-flush timeout fallback writes the sidecar synchronously before the confirmed-close clear deletes it; its value is robustness when the clear itself fails or the process dies in the teardown window — a leftover sidecar is then valid and current, never torn.
- Known corner (accepted, review R2-P3-4): a queued completion delivered after receiver destruction is dropped by Qt, so in the teardown-without-`closeEvent` path a pending merge is lost and the sidecar stays valid-but-one-step-old; every confirmed close/switch/discard routes through `clearAutosaveSidecar`, which resets the merge flag first.
- Follow-ups (out of scope here): a thread-safe project snapshot design would remove the serialize cost from the GUI thread too (ADR 0224 #12 reading (c)'s full ambition); manual save / Save As backgrounding; staging-file sweep after crashes (orphaned `sicnu-autosave-<pid>-*.qgs` files in TempLocation are left to OS temp hygiene).
