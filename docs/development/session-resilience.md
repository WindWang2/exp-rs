# Session resilience — autosave, crash recovery, safe mode, recent projects, shortcuts

What the desktop does after a bad event: where the state lives, what each
piece guarantees, and how to test it. The behavior decisions are recorded in
[ADR 0219](../adr/0219-session-resilience.md); this page is the operator /
developer contract.

## On-disk layout

| Path | Content | Lifecycle |
| --- | --- | --- |
| `<projectDir>/<name>.sicnu-autosave/project.qgs` | autosaved project copy | rewritten per autosave tick; removed by a real save, Save As, or clean exit |
| `<projectDir>/<name>.sicnu-autosave/state.json` | `sicnu.autosave/1` commit marker (savedAtMs, sourceProjectPath, summary) | written LAST of every autosave; its absence = torn write = nothing recoverable |
| `AppDataLocation/session/session-live.json` | `sicnu.session-live/1` liveness marker (pid, buildId, startedAtMs, currentProjectPath) | armed at startup, updated on project open/switch, dropped at clean exit and after recovery |
| `AppDataLocation/session/crash-record.json` | `sicnu.crash-record/1` (buildId, signal, crashedAtMs, recent notifications ≤ 20, recent tasks ≤ 20) | written ONLY by the crash handler; archived to `crash-record-last.json` once the recovery dialog has shown it |
| `AppDataLocation/session/safe-mode-once.json` | `sicnu.safe-mode/1` one-shot request (+ backend-override state while a safe session runs) | consumed by the next launch; carries the original backend for crash-safe restore |
| `AppDataLocation/session/recent-projects.json` | `sicnu.recent-projects/1` (path, openedAtMs, pin) ≤ 20 | rolling, pinned exempt; cleared via the 工程 menu |

`AppDataLocation` = the same profile QSettings uses (organization `SICNU`,
application `SICNU GEO RS`): `~/.local/share/SICNU/SICNU GEO RS/session` on
Linux, `%APPDATA%\SICNU\SICNU GEO RS\session` on Windows, `~/Library/Application
Support/SICNU/SICNU GEO RS/session` on macOS.

## Autosave

- Cadence: `preferences/session/autosaveIntervalSec` (default **120**, clamp
  30–600, **0 = off**), edited on the 会话 Preferences page. The poll timer
  fires every 15 s and decimates to the configured interval, so changes apply
  live.
- Adaptive backoff (ADR 0224, UI3-02-F13): a write that took over the 2 s
  budget stretches the effective interval (doubling per over-budget write,
  at most 8 × configured and never below it); two consecutive in-budget
  writes restore the configured value; every stretch and every return is
  announced through the autosave notification channel. The preference itself
  is never rewritten.
- Background write (ADR 0226): the UI thread only SERIALIZES the project
  into a staging file under the OS temp location (fast local media; the
  staged write forces absolute layer-source paths so recovery can resolve
  them from the sidecar, while the `Paths/Absolute` entry inside the bytes is
  repaired back to the project's own state). The slow sidecar publish —
  atomic copy, then the commit marker LAST — runs on the `AutosaveWriter`
  worker (后台落盘), so slow disks or network shares no longer freeze the
  interface. A second save moment during an in-flight publish MERGES: exactly
  one more write with the current state runs when it lands (never a queue).
  The backoff machine is fed serialize+publish time, with event-loop
  delivery latency excluded.
- Failure and close: a failed background publish keeps the previous copy and
  restores the previous marker (typed error in the notification channel, and
  the interval stretches via the ADR 0224 charge path). `clearAutosaveSidecar`
  — the single choke point for real-save, edit-discard, project switch and
  clean exit — flushes the in-flight publish of the same project first
  (bounded at 5 s, soft: the wait extends by the tail of a publish already
  holding the mutex), then clears under the writer's publish mutex so nothing
  can publish after the clear. A close that times out falls back to the
  pre-change SYNCHRONOUS write (`writeAutosaveSidecarSync`, the recovery-
  byte baseline) before clearing.
- Condition: the project is dirty AND has an on-disk path AND passes the
  `DataProjectSerializer::canWrite` preflight. Unserializable projects are
  skipped with a single notification-center warning (never a modal box).
- Single-save budget 2 s; an overrun (serialize + publish, delivery latency
  excluded) is reported as a warning.
- The write detaches the window's `writeProject` handler and embeds ONLY the
  SICNU data catalog into the copy — the mission authority is not published
  by autosave. After recovery, mission state re-syncs from the project's own
  sidecar (honest degradation, see ADR 0219 D2).
- A real save (`saveProject` / `saveProjectAsTo`) and a confirmed clean exit
  delete the sidecar: it never describes a saved project.

## Crash detection and recovery

Startup triage (`CrashRecord::detectAtStartup`):

1. `crash-record.json` present → **Crashed** (signal + time + build known).
2. Else `session-live.json` present → **Unclean** (SIGKILL / power loss /
   fail-closed exit; no handler ran).
3. Else → **Clean**; no UI.

A non-clean startup shows `RecoveryDialog` after the shell is visible:

- **恢复自动保存副本** — opens the sidecar's `project.qgs` copy
  (source project must exist; unsaved changes return to the canvas, save
  again to persist). Never replays work.
- **副本另存为新工程…** — the only option when the source project file is
  gone; copies the autosave project file to a chosen path and opens that.
- **丢弃自动保存** — deletes the sidecar (files of a CORRUPTED sidecar are
  never deleted; the user keeps the evidence).
- **查看诊断** — read-only view of the crash record (signal, time, build,
  recent notifications/tasks). The record also rides the doctor bundle.
- **继续（不恢复）** — plain empty session.

After the dialog closes (any outcome), the active record is archived to
`crash-record-last.json` so the next launch does not re-prompt. Both record
names are collected as doctor-bundle members (`crash-record.json`,
`crash-record-last.json`).

The crash path itself is async-signal-safe: fixed buffers, pre-serialized
payload (double-buffered, atomically swapped), `open/write/close` only. A
failed record write is silently swallowed — the crash path must not raise.

## Safe mode (one shot)

Request it from the Settings menu (下次以安全模式重启…) or launch with
`SICNU_SAFE_MODE=1` / `--safe-mode`. For that ONE session:

- plugin systems stay unloaded (legacy in-process host AND the validated
  exprs registry),
- the Pi conversation backend falls back to Native THROUGH the existing
  `agent/conversationBackend` preference — the original value is stored in
  the request marker and restored on clean exit, or by the next launch if
  the safe session crashed,
- remote data sources are refused (the same offline gate `SICNU_OFFLINE`
  uses).

A notification-center row marks the safe session. Nothing persists after
the session ends.

## Recent projects and the start page

- `RecentProjects` store: dedupe by path, newest-first, cap 20, pinned
  (★) entries exempt from eviction, missing files marked at READ time
  (never persisted state). Written on every successful open / Save As.
- 工程 ▸ Recent Projects: rebuilt on show; missing entries visible but
  disabled; Clear Recent Projects resets the store.
- Start page (`preferences/session/showStartPage`, default **on**): four
  entries — 新建工程, 打开工程, 最近工程, 快速体检 (opens the Data Doctor
  dock). It emits signals; the shell routes them through its own slots —
  the page opens nothing itself.
- `preferences/session/reopenLastProject` (default **off**): reopens the
  most recent non-missing project instead of the start page. A session
  that showed the recovery dialog never shows the start page.

## Shortcuts

- Overrides persist as `preferences/shortcuts/<action-objectName>`
  (portable key sequence; an empty/removed key = factory default).
- Applied once per launch after menu construction
  (`ShortcutEditorDialog::applyPersistedShortcuts`).
- Editor (Settings ▸ Keyboard Shortcuts…): lists named shortcut-bearing
  actions, search by name/objectName/sequence, per-row rebind via
  `QKeySequenceEdit`, live conflict highlighting (within this population),
  restore row/all to the factory sequences. Rows equal to the factory
  default leave no INI entry behind. Authority split: CommandRegistry owns
  the CANONICAL defaults and the declaration-time duplicate gate; a
  persisted user override applies at runtime on top of the canonical value,
  outside that gate.

## Tests

| Suite | Covers |
| --- | --- |
| `test_autosave_store` | marker contract, torn copy refusal, corrupted retention, atomic publish, clearing |
| `test_autosave_background` | ADR 0226: UI responsiveness under a delayed background publish, staged-vs-published equivalence and recovery reads, in-flight merge (two save moments → two publishes), failure keeps the previous autosave + stretches backoff, bounded close flush and its synchronous fallback |
| `test_session_window_wiring` | window-level autosave wiring: identity/dirty preservation across a background sidecar write, real-save clears the sidecar, interval clamps |
| `test_crash_record` | marker lifecycle, startup triage, bounded payload, payload swap atomicity, torn-record tolerance |
| `test_safe_mode` | request marker lifecycle, backend-override preservation, corrupted markers, engagement channels |
| `test_recovery_dialog` | the three choices against real sidecar state, vanished-source save-as path, corrupted-sidecar reporting |
| `test_recent_projects` | dedupe, cap, pin protection, read-time missing marks, corrupted store |
| `test_start_page_dialog` | four entries, list projection, pinned-first order, empty hint |
| `test_shortcut_editor` | modify+persist round trip, conflicts, restore defaults, injection safety |

Run: `QT_QPA_PLATFORM=offscreen ctest -R 'test_autosave_store|test_autosave_background|test_session_window_wiring|test_crash_record|test_safe_mode|test_recovery_dialog|test_recent_projects|test_start_page_dialog|test_shortcut_editor' -j1`
(in the `linux-dev` build tree; the preset already sets offscreen + `-j1`).
