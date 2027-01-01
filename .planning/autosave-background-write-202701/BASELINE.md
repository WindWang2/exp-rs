# BASELINE — autosave-background-write-202701

Recorded: 2027-01-01, worktree `../exp-rs-autosave-background-write-202701`, branch `zcode/autosave-background-write-202701`.

## 1. Fetch / PR / issue audit (Phase 0 steps 1–3)

- `git fetch origin --prune` → origin/master moved **`6d6d8ddb9` → `5dcd616996c4d7d0c1650299bb3af3906618c515`**.
- `git log --oneline 6d6d8ddb9..origin/master`:
  ```
  5dcd616996 Merge pull request #3053 from WindWang2/track/ui-status-truth-20270101
  ad507c5c9b fix(ui): stop success messages that fire before the work succeeds
  0906310c7e Merge pull request #3052 from WindWang2/track/ocr-defect-pass-20270101
  32ed557030 fix: close the Open Code Review defect pass
  ```
- `gh auth status`: logged in as WindWang2 (keyring) — Linux host, no APPDATA workaround needed. No retries needed.
- Open PRs (`gh pr list --state open --limit 50`): **0**.
- `gh issue list --state open`: **#2857** only (“[P2/P3][app] 2026-12-23 全项目深审：应用层 P2/P3 清单（28 条）”).
- Startup condition (同批 01 已合入 or master builds): #3050/#3051 both MERGED (2027-01-01, in baseline SHA `6d6d8ddb9` family). The two newer merges #3052/#3053 both touched `src/app/main_window.cpp` — our branch starts FROM them, no conflict possible at branch point.

### OWNED_BY_OPEN_PR

| PR | Path | Disposition |
| --- | --- | --- |
| (none — open PR list is empty) | | |

- #2857 checker comment (last): “UI3-02-F13：自动保存的 `QgsProject::write` 仍在界面线程。工程对象绑在 GUI 线程，这次没有把它挪走。” — confirmed; UI3-01-F02 was fixed by #3051, leaving UI3-02-F13 as this track's mandate.
- PR #3050 “Still open” section quoted verbatim in GOAL.md; PR #3051 closing line: “UI3-02-F13 is not in this change. ADR 0224 already chose bounded autosave backoff, and left a background project snapshot as a later track.”

## 2. Current autosave path inventory (Phase 0 step 5)

### `src/app/main_window.cpp` (branch point 5dcd616996)

| Location | Content |
| --- | --- |
| :79–:81 | `#include "session/autosave_store.h"` etc. |
| :414–:416 | constructor tail: `startAutosaveTimer(); registerSessionPreferencesPage();` |
| :423–:431 | constants: `kAutosavePollSeconds = 15`, `kAutosaveDefaultIntervalSec = 120`, `kAutosaveIntervalFloorSec = 30`, `kAutosaveIntervalCeilingSec = 600`, `kAutosaveIntervalKey = "preferences/session/autosaveIntervalSec"`, `kAutosaveBudgetMs = 2000` |
| :433–:445 | `desktopAutosaveIntervalSec()` — QSettings read + clamp (0 = off, else 30–600) |
| :447–:459 | `startAutosaveTimer()` — single `QTimer` (CoarseTimer) at fixed 15 s poll, decimated by `autosaveTick` |
| :461–:490 | `autosaveTick()` — `updateCrashPayload()` every tick; guard: project path non-empty AND dirty; interval gate via `m_autosaveBackoff.effectiveIntervalSec( intervalSec )`; canvas-drawing guard (`m_mapCanvas->isDrawing()` → defer to next poll); then `writeAutosaveSidecar()` |
| :492–:735 | `writeAutosaveSidecar()` — the synchronous GUI-thread write: guards (path, `m_projectContext`, dirty) → `DataProjectSerializer::canWrite` preflight (skip + one notification per state) → mkpath sidecar dir → temporary `QgsProject::writeProject` handler embedding ONLY the data catalog (`DataProjectSerializer::write`), disconnect `onProjectWrite` → read previous `state.json` bytes (restore-on-failure) → `AutosaveStore::invalidateSidecar()` (crash-or-valid: invalidate BEFORE rewrite) → `WriteScopeGuard` (restores `setFileName(projectPath)`, `setDirty(true)`, temp handler disconnect, `onProjectWrite` reconnect on every exit) → **`project->write( sidecarCopyQt )` — the GUI-thread disk I/O this track removes** → on failure: restore previous marker iff copy unchanged, `chargeFailedAutosave` (moves interval clock, backoff stretch, notify) → on success: `writeSidecarState` marker, `m_lastAutosaveMs`, backoff feed `onWriteCompleted( budget.elapsed(), kAutosaveBudgetMs )` + stretch/return notifications, over-budget warning |
| :737–:750 | `clearAutosaveSidecar()` — `AutosaveStore::clearSidecar` (UI3-02-F16: failure notifies), resets `m_lastAutosaveMs`/preflight flag. **Single choke point** called from: `saveProject` success (`main_window_project.cpp:592`), vector-edit save/discard (`main_window_vector.cpp:161,167`), project switch (`main_window_project.cpp:683–684`), `closeEvent` (`main_window_misc.cpp:635`) |
| :752–:757 | `notifyAutosaveIssue()` — qWarning + NotificationStore append (source "autosave", warning, non-modal) |

### `src/app/main_window.h`

- `struct AutosaveBackoff` (:206, namespace `sicnu::app::session`): factor 1→2→4→8 capped, `effectiveIntervalSec` (0=off stays off), `onWriteCompleted(elapsedMs, budgetMs)` → true when effective interval CHANGED (stretch or 2-in-budget-streak return).
- Members: `m_autosaveTimer`, `m_lastAutosaveMs`, `m_autosaveBackoff`, `m_autosavePreflightNotified` (:880–:892); slots `autosaveTick` (:617), `startAutosaveTimer` (:669), `clearAutosaveSidecar` (:674), `notifyAutosaveIssue` (:676); public `writeAutosaveSidecar()` (:384).
- `desktopAutosaveIntervalSec()` free function (:1035).

### `src/app/session/autosave_store.{h,cpp}` (Qt-free, `Sicnu::session_core`)

- Sidecar layout `<dir>/<base>.sicnu-autosave/{project.qgs,state.json}`; schema `sicnu.autosave/1`.
- `writeFileSyncAtomic(target, bytes)`: temp `.<base>.tmp.<pid>` O_EXCL in target dir → write+fsync+close → rename replace → best-effort dir fsync. Whole payload in memory.
- `invalidateSidecar` (unlink marker), `writeSidecarState` (atomic marker publish; **no mkpath** — the UI thread mkpaths the dir), `writeSidecar` (tests-only one-shot with `create_directories`), `readSidecar`, `clearSidecar` (removes dir; refuses empty/derived-self paths).
- Crash-or-valid ordering (ADR 0219 D2): invalidate marker → rewrite copy → publish marker LAST.

### Recovery (read path)

- `RecoveryDialog` (`src/app/session/recovery_dialog.cpp`, out of write scope) reads via `AutosaveStore::readSidecar` + opens `sidecarProjectPathFor(project).qgs` with `QgsProject::read(path)` — `read()` dispatches zip-vs-plain by content; relative layer sources resolve against the sidecar file's own directory (so today's `../`-relative sources written with base = sidecar copy path resolve back to the project dir).
- `.last-good`: the autosave sidecar does NOT use the `lastGoodSuffix` rotation family (`grep last-good` hits are in `src/runtime/chunk`, `src/agent_loop`, `src/lab`, `src/teaching_admin` — different stores). For this track “`.last-good` 语义不受影响” = the crash-or-valid marker contract (old autosave stays complete+valid until the new one is fully published and marked) is preserved.

## 3. Serialization-equivalence forensics (Phase 0 step 6)

### Static findings (vendored `src/core/project/qgsproject.{h,cpp}` @ 5dcd616996)

- **`writeProject( QDomDocument & )` is a SIGNAL** (header :1846 `signals :` section, :1878), not a document-assembling method. Emitting it from outside only invokes connected handlers (e.g. the autosave catalog embedder) on whatever document the caller passes — it does NOT assemble the project XML.
- **The full document assembly lives in the PRIVATE `bool QgsProject::writeProjectFile( const QString &filename )`** (:3306): doc-type + `<qgis projectname version saveUser saveUserFull saveDateTime>` (unless `projects/anonymize_saved_projects`) → homePath → title → transaction → projectFlags → projectCrs/verticalCrs → elevation-shading → layer-tree CLONE (`mRootGroup->clone()`, embedded groups replaced) → snapping → **`emit writeProject( *doc )`** (mid-assembly!) → main-annotation-layer → `projectlayers` (per-layer `writeLayerXml` or `originalXmlProperties` fallback) → layerorder → labeling engine settings → Gui canvas/selection colors → Measurement units → `mProperties` → dataDefinedServerProperties → map themes → transform context → metadata → annotations → layouts → elevation profile → selective masking → 3D views → bookmarks → sensors → view settings → style settings → time settings → elevation properties → display settings → GPS settings → `doc->normalize()` → **file I/O**.
- `write( const QString &filename )` (:3200): `mFile.setFileName(filename)`, `emit fileNameChanged()`, `mCachedHomePath.clear()`, then `write()` (:3210): suppress intermediate completion → storage/zip branch or plain branch (`saveAuxiliaryStorage()` → `writeProjectFile(mFile)` → attachments zip **beside the target**: `<targetBase>_attachments.zip`) → `setDirty(false)`, `emit projectSaved()`.
- **There is NO public API producing the assembled document without a file write.** Fork extensions (ANTIGRAVITY comments :3214/:3636/:3713) only add atomic-save + completion suppression; no write-to-device/document hook. → GOAL's literal premise (“界面线程用 `writeProject(QDomDocument&)` 得到文档字节”) is **not executable against the public API**; see DECISIONS.md D-1 for the selected seam.
- `pathResolver()` (:3980): Relative mode → `QgsPathResolver( fileName(), mArchive->dir() )` — **the write TARGET is the relative-path base**. Today's autosave (target = sidecar copy inside `<projectDir>/<base>.sicnu-autosave/`) therefore writes layer sources as `../`-relative-to-sidecar-dir, and recovery resolves them from the same dir. Writing to any OTHER directory (e.g. system temp) under Relative mode would produce sources relative to that directory → **recovery-breaking difference**.
- `setFilePathStorage( Qgis::FilePathType )` (:376 public; :992): PERSISTS `Paths/Absolute` into the project properties (`writeEntry("Paths","/Absolute",true/false)`) — usable to force absolute sources for an out-of-tree temp write, but it (a) pollutes the live project unless rolled back and (b) bakes `Paths/Absolute=true` into the produced XML unless the published bytes are repaired (see D-1/D-2).
- `writeProjectFile` file-I/O specifics that depend on the target path: backup file `<target>~` created iff `fileName()` (= the target itself) already exists; `QSaveFile` temp+fsync+commit in the TARGET dir + dir fsync. Both move off the GUI thread with the background stage.

### Dynamic probe (planned, runs on the built tree — WP-A)

Synthetic multi-layer project (N raster+vector layers in a temp dir), compare:
1. `write(sidecarPath)` (today's sync shape), vs
2. temp-dir write under forced Absolute (`setFilePathStorage(Absolute)` around the write, entry rolled back after),
3. and the background repair transform (restore the original `Paths/Absolute` entry state in the bytes).
Differences listed per-hunk with a recovery-impact ruling each. Results → this section + ADR 0226. (Filled in WP-A.)

## 4. Measurement baseline (Phase 0 step 7)

Method: UI-thread wall time around the autosave trigger (`writeAutosaveSidecar()` trigger→return) measured with `QElapsedTimer` in a Catch2 harness driving the real `QgisDesktopWindow` offscreen (`test_session_window_wiring` fixture discipline); synthetic project tiers — few layers / many layers measured as 5-run medians, the injected-delay tier measured single-shot inside the `responsive` gate case. Delay injection seam: `AutosaveWriter::setWriteDelayForTesting()` static test hook (atomic, default zero → zero overhead in production).

### PRE-change baseline (synchronous write, measured 2027-01-02 on the WP-A build; harness `test_autosave_background::measurement`, 5 runs, median trigger→return)

| Tier | Median UI-thread occupancy |
| --- | --- |
| 3 memory-vector layers | **9 ms** |
| 40 memory-vector layers | **70 ms** |

(local tmpfs-backed temp dir; the median scales with layer count — the GOAL's ≤ 1 s many-layer bound is met with two orders of magnitude of margin. Post-change numbers appended below after WP-B.)

### POST-change (staging + background publish) — measured 2027-01-02 on the WP-B/C build, same harness

| Tier | Median trigger→return | Notes |
| --- | --- | --- |
| 3 memory-vector layers | **8 ms** | identical class to the pre-change number — the UI cost does not grow |
| 40 memory-vector layers | **70 ms** | same |
| 12 layers + 2 s injected background delay | **31 ms** trigger→return, 48585 zero-ms timer fires | gate 1: the 2 s background delay stays invisible to the UI thread |

### Dynamic equivalence findings (probe + `test_autosave_background::equivalence`, superseding the static table where they differ)

- The staged bytes carry the forced `<properties name="Absolute" type="bool">true</properties>` ✓; the published bytes carry the project's ORIGINAL entry — under the default settings explicit **`false`**, because `QgsProject::clear()` (constructor path, qgsproject.cpp :1337) writes `Paths/Absolute=false` whenever the `qgis/defaultProjectPathsRelative` setting keeps its `true` default (audited: nothing in the tree overrides it). The repair therefore reproduces the sync write's entry byte-for-byte for every project under default settings; the absent-entry and explicit-true repair branches cover the remaining settings states.
- Serialized .qgs documents begin with `<!DOCTYPE qgis PUBLIC 'http://mrcc.com/qgis.dtd' 'SYSTEM'>` — no XML declaration in EITHER shape (pre-existing; `QgsProjectProperty` writers at every level emit tag `properties` with a `name` attribute).
- The sync-vs-background recovery-read comparison (layer list, names, CRS authid, validity, provider) matches for the same project state.

## 5. Test targets table (Phase 0 step 8)

| Target | Covers | Baseline run |
| --- | --- | --- |
| `test_autosave_store` | marker contract, torn copy, corrupted retention, atomic publish | `ctest -N -R 'test_autosave_store::'` + one run (WP-A) |
| `test_recovery_dialog` | three choices vs real sidecar state | same |
| `test_session_window_wiring` | window-level autosave wiring (F-01/F-02), identity+dirty preservation, real-save clears sidecar | same |
| `test_contract_rulings_w1_app` | UI3-02-F13 backoff machine + SOURCE-LEVEL pins on `autosaveTick`/`writeAutosaveSidecar` | same |
| `test_recent_projects`, `test_start_page_dialog`, `test_shortcut_editor`, `test_safe_mode`, `test_crash_record` | session-resilience family | targeted run at close |
| `test_atomic_fs_caller_contract` | atomic_fs caller contract | targeted run at close |
| (new) `test_autosave_background` | this track: responsiveness, equivalence, merge, failure+flush | created WP-B/C |

Source-pin constraint discovered: `test_contract_rulings_w1_app` (“UI3-02-F13: … wired to the backoff”) requires INSIDE `bool QgisDesktopWindow::writeAutosaveSidecar()` (source text up to the first `\n}\n`): the literal strings
- `m_autosaveBackoff.effectiveIntervalSec( intervalSec )` in `autosaveTick()` block,
- `m_autosaveBackoff.onWriteCompleted( budget.elapsed(), kAutosaveBudgetMs )`,
- `m_autosaveBackoff.effectiveIntervalSec( configuredSec )`,
- `notifyAutosaveIssue`.
The async design keeps all four truthful (see PLAN.md §pin-compliance).

Known required adaptation: `test_session_window_wiring.cpp` asserts `sidecarExists` IMMEDIATELY after `writeAutosaveSidecar()` returns (:144–:149) — with an async write the sidecar publish completes later; the test gains a bounded idle-wait after the call (recorded in DECISIONS.md; target still passes ⇒ gate #5 “一致或更好”).

## 6. Concurrency/flush design constraints (derived)

- `clearAutosaveSidecar` is the single choke point for save-success / edit-discard / project-switch / close → the flush gate lives there (per-target matching against the in-flight job's project path).
- Job pipeline (background): read staged temp bytes → repair `Paths/Absolute` entry in the bytes to the project's ORIGINAL state (QDomDocument, reentrant) → `writeFileSyncAtomic(copy)` → `writeSidecarState(marker)`; `invalidateSidecar` + mkpath + marker read stay on the UI thread at enqueue time (today's exact crash-or-valid protocol).
- Publish serialization: one `std::mutex` per writer; job publish stage = {lock → abandoned-check → copy publish → marker publish} atomically; UI-side clear/flush-timeout-fallback runs its full publish under the same lock ⇒ **no two overlapping publishes, no publish-after-clear** (adversarial question #2 answered by construction).
- Close flush: wait for completion ≤ 5 s; on timeout → abandon + run the pre-change SYNCHRONOUS write (fallback function `writeAutosaveSidecarSync()`) so the sidecar reflects close-time state; then clear.
- In-flight merge: writer busy at tick → `m_autosavePendingDirty = true` only; on job completion the window re-drives exactly one more write with the current state (gate #3: 2 publishes, final file = last modification).
- Failure: copy publish failed ⇒ previous copy untouched (atomic write) ⇒ previous marker restored (by the worker, bytes pre-read on the UI thread); marker publish failed ⇒ copy replaced ⇒ marker stays absent; both report a typed error to the window (queued) which notifies + stretches backoff (existing `chargeFailedAutosave` semantics).
