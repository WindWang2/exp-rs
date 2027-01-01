# ADR 0219 — Session resilience: autosave, crash records, safe mode, recent projects, shortcut persistence

- Renumbered from 0213 (docs-adr-ledger-truth-202612, 2026-12): in the 2026-12-21 batch merge the run-history ADR (#2742) entered the ledger four minutes ahead of this file (#2744) by master's merge-commit order and keeps 0213; see `docs/adr/README.md` mapping.
- Status: accepted (session-resilience track, 2026-12)
- Deciders: agent track `zcode/feature-session-resilience-202612`
- Supersedes: none; complements ADR 0179 (unified shell) and the WorkflowRunCoordinator recovery (workflow-scoped, #697 — that mechanism stays domain-specific and does NOT generalize to projects)

## Context

Before this track the desktop had no "continue after a bad event" story: a crash or `SIGKILL` lost every unsaved project change silently (`git grep` evidence in the track BASELINE: zero hits for autosave / crash reporter / safe mode / recent projects / shortcut editor in `src/app`). Four existing seams became the landing points: the notification center (`NotificationStore`), the doctor bundle (`prepareSupportBundle`), the offline gate (`sicnu::geo::offline`), and the Pi-backend preference (`agent/conversationBackend`).

## Decisions

### D1 — Qt-free session core, thin dialog layer

`src/app/session/autosave_store.{h,cpp}`, `crash_record.{h,cpp}`, `safe_mode.{h,cpp}`, `recent_projects.{h,cpp}` compile into a new static `Sicnu::session_core` (std::string / Json::Value / std::filesystem / POSIX only — the `sicnu_notification_core` independence rules). The three dialogs (`RecoveryDialog`, `StartPageDialog`, `ShortcutEditorDialog`) live in `sicnu_geo_rs_shell` and are thin adapters: every state they show comes from the cores, every mutation goes back through them. The cores take their directory as a parameter; the path itself is owned once by `session/session_paths.h` (`AppDataLocation/session`, org `SICNU` / app `SICNU GEO RS`).

### D2 — Autosave sidecar: crash-or-valid marker ordering, never through the save path

Sidecar = `<dir>/<projectBase>.sicnu-autosave/` with `project.qgs` (a `QgsProject::write` copy) and `state.json` (`sicnu.autosave/1` commit marker). Ordering: invalidate marker → write copy atomically → publish marker; a torn write can therefore never read as recoverable. The sidecar write **must not** ride the `writeProject` signal path: `onProjectWrite` embeds the mission authority, publishes sidecars beside the target and can raise modal dialogs — none of that may fire from a timer, and `QgsProject::write(path)` re-points `mFile` before I/O and clears the dirty flag on success (both restored immediately after the sidecar write; the project was NOT saved). The SICNU data catalog is re-embedded through a dedicated temporary handler that runs only `DataProjectSerializer::write`. Unserializable projects (the `canWrite` preflight family, #1747) are skipped with one notification, never half-copied. Cadence: poll timer at 15 s decimated by `preferences/session/autosaveIntervalSec` (default 120, clamp 30–600, 0 = off) so preference changes apply live. ADR 0224 adds adaptive backoff on top of the configured interval (UI3-02-F13, reading (b)): a write that finished over the 2 s budget stretches the effective interval (×2 per over-budget write, hard-capped at 8 × configured, never below it), two consecutive in-budget writes return to the configured value, and every stretch/return notifies the user — the configured preference itself is unchanged. Clean exit (`closeEvent` after the save prompt, or a real save) clears the sidecar.

### D3 — Crash record: fixed-buffer double-buffer payload, single-syscall write

`session-live.json` (armed at startup, dropped at clean exit) makes `SIGKILL`/power-loss visible; `crash-record.json` (`sicnu.crash-record/1`) is written ONLY from the signal path (POSIX `sigaction` for SIGSEGV/SIGBUS/SIGFPE/SIGILL/SIGABRT; `SetUnhandledExceptionFilter` on Windows — the POSIX lane is the tested one). The handler touches nothing but fixed buffers, `snprintf`, `clock_gettime` and `open/write/close`: no malloc, no Qt, no mutex stores. The rich payload (recent notifications ≤ 20, recent tasks ≤ 20) is pre-serialized on the event loop into a fixed-size double buffer swapped by an atomic index, so the handler can only ever observe a complete payload. After the record is written the default disposition is restored and the signal re-raised (core-dump semantics preserved). Once the recovery dialog has been shown, the record is renamed `crash-record-last.json` (archived for the bundle; never re-prompts); `markCleanExit` removes only the active pair.

### D4 — Safe mode is one-shot and rides existing seams

Engagement: `SICNU_SAFE_MODE=1`, `--safe-mode`, or the in-app request marker (`safe-mode-once.json`, consumed by the next launch). Effects, all through existing authorities: the offline gate (`sicnu::geo::offline::setEnabled` + GDAL deny — the same switch `SICNU_OFFLINE` uses), a shell-construction gate that skips BOTH plugin systems (legacy `PluginHost` and the validated exprs registry), and the Pi backend forced back to Native **through the existing `agent/conversationBackend` preference** (the agent layer is untouched). The overridden original value is written into the request marker, so a crashed safe session still restores the user's preference at the next launch; a clean exit restores it directly.

### D5 — Recent projects and the start page are projections, not authorities

`recent-projects.json` (`sicnu.recent-projects/1`): dedupe by path, newest-first, rolling cap 20, pinned entries exempt (an all-pinned tail may exceed the cap — pins are an explicit promise). Missing files are marked at READ time only (existence is never persisted). The 工程 menu gains a rebuilt-on-show 最近工程 submenu; the start page (`preferences/session/showStartPage`, default true) is a pure chooser emitting signals the shell routes through its own slots (`newProject` / `openProject` / Data Doctor dock / `openProjectFrom`); `preferences/session/reopenLastProject` (default false) reopens the most recent non-missing entry instead of showing the page. A session that just showed the recovery dialog never sees the start page — one startup surface per launch.

### D6 — Shortcut persistence lives beside the QAction population, not in CommandRegistry

Overrides persist as `preferences/shortcuts/<action-objectName>` (portable sequence; empty = cleared) and apply once per launch via `applyPersistedShortcuts` after menu construction — after the constructor snapshots the FACTORY sequences, so "restore default" reaches the build's real default, not the previously-applied override (review #2 F-02). The editor's population is named, shortcut-bearing QActions of the shell (registry-projected actions included); conflicts are flagged within that population live. Authority split (review #3 F-04 wording): CommandRegistry owns the CANONICAL defaults and the declaration-time duplicate gate (`test_shortcut_conflicts`); a persisted user override applies at runtime ON TOP of the canonical value, outside that gate.

### D7 — Safe-mode exclusions and honesty notes (review #2 F-15/F-16)

- The Python embed channel (`SICNU_EMBED_PYTHON`, OFF in every default build) is NOT covered by the safe-mode plugin gate: its interpreter is lazy-initialized and the save delegate wires into the existing save preflight, so the exposure is latent; documented here rather than gated (the safe-mode target set is "plugins + Pi + remote sources" per the GOAL).
- Safe mode forces the backend DEFAULT for the session; the copilot dock's backend combo stays interactive, so the user can switch to Pi mid-session deliberately. "Pi 后端回退 Native" is a startup default, not a session lock — deliberate (a user diagnosing with the combo is the point), recorded honestly here.
- Crash-marker files assume a single interactive desktop instance; concurrent second instances may clobber each other's liveness marker (review #2 F-10) — accepted for the desktop product form.

## Consequences

- A crash now costs at most one autosave interval of work; the recovery dialog offers 恢复 / 丢弃 / 查看诊断 against real on-disk state, and the crash record rides the doctor bundle (`crash-record.json` / `crash-record-last.json` members).
- Recovery opens the autosave COPY (unsaved changes return to the canvas); it never replays work (pi-product-agent P3 precedent). The sidecar survives until a successful save clears it.
- The autosave copy omits the mission authority block (the temp handler embeds only the data catalog): after recovery the mission timeline re-syncs from the project's own sidecar, honestly degraded, documented in `docs/development/session-resilience.md`.
- A restored-from-sidecar session autosaves into a nested `<...>.sicnu-autosave/project.qgs.sicnu-autosave/` until the user saves to a real path; contained and self-cleaning on the next real save.
- New preferences live under `preferences/session/*` on the 会话 external settings page (the `registerExternalPage` contract; the page writes through immediately — the dialog gives external pages no OK hook).
- Session preferences and new UI strings are English-source `tr()` strings; `sicnu_zh_CN.ts` carries the translations (freshness gate enforced).

## Alternatives rejected

- Autosave via the `writeProject` signal: recursion + identity mutation + modal dialogs from a timer.
- Autosaving only a state summary without the project copy: nothing to actually recover.
- A persistent backend kill switch in the agent layer: duplicates an existing preference; read-only boundary.
- breakpad/crashpad for capture: new third-party dependency against the track's constraint; POSIX signal + SEH cover the requirement.
- QSettings as the recent-projects store: the GOAL-defined schema is a JSON document; a file keeps pins/ordering/caps in one atomic write.
