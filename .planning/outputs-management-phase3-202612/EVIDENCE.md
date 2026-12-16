# EVIDENCE — outputs-management-phase3-202612

Local evidence only (GOAL: never block on, trigger, or cite online CI). Every claim maps to a command + exit code.

## Phase 0

Clock: 2026-12-17 (CST, Linux host `cachyos-lts`, 16 cores / 62 GB — see AGENTS.md resource caps).

| Check | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| new baseline | `git rev-parse origin/master` | `1797bdcf19bb256782d8f9b4c62ffb7df89c5bc5` |
| delta | `git log --oneline 239ce0303..origin/master \| wc -l` | 140 |
| gh auth | `gh auth status` | exit 0 (WindWang2, keyring) |
| PR scan | `gh pr list --state open --limit 50 --json number,title,headRefName,files` | 2 open PRs (#2582, #2566); overlap analysis in BASELINE.md §2 + DECISIONS.md D-0-3 |
| bridge drop point | `rg -n 'notifications/resources' pi/mcp_bridge.ts` | 0 hits (pre-change) |
| whitelist | `git add -n .planning/outputs-management-phase3-202612/GOAL.md` | `add '.planning/...GOAL.md'` (addable ✓; `check-ignore -v` shows only the `!` negation rule for the untracked file) |
| GOAL verbatim gate | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |

Worktree: `git worktree add ../exp-rs-outputs-management-phase3-202612 -b zcode/outputs-management-phase3-202612 origin/master` → HEAD `1797bdcf19`, clean checkout (17734 files).

Subagent #1 (baseline audit): launched read-only Explore agent; report lands in REVIEW_LOG.md §Phase 0 and BASELINE.md §6. (Result pending at first-commit time; appended below on arrival, or inline-audited per the GOAL failure rule.)

`git status --porcelain` (first commit content):

```
 M .gitignore
?? .planning/outputs-management-phase3-202612/
```

## Phase 1 — WP A: bridge real-time push

Clock: 2026-12-17, ~2.5 h into the track.

Implementation:
- `pi/mcp_bridge.ts` (exclusive): inbound notification seam — `onNotificationFrame` routes every inbound notification frame (the old line-639 drop) into a bounded FIFO (`NOTIFICATION_QUEUE_CAP = 256`, drop-oldest + `droppedNotifications` counter), drained asynchronously via `setImmediate`; handler exceptions contained per frame (`handlerFailures`); queue cleared on generation change (no cross-generation replay); server capabilities captured from the initialize result (`serverCapabilities` / `pushCapable` getters).
- `pi/exp-rs-spatial.ts` (notification-handling section only): `handleServerNotification` converts `notifications/resources/updated` payloads to `exp-rs.outputs.updated` Pi session messages (shared `emitOutputDeltaMessage` with the poll path); `list_changed` → one re-list + `diffOutputResourceLists`; unknown kinds/methods → `pushStats` counters (GOAL default 2); push mode when `bridge.pushCapable` (no poll timer, baseline seeded at subscribe); fallback keeps the 2 s diff poll; `exprs_status` reports `outputs push: push|fallback-polling` + counters; `resubscribeAfterRespawn` re-issues active URIs after a respawn.
- `pi/test/fake_mcp_server.mjs`: opt-in `--push-capabilities`, `--push-trigger-uri`, `--push-trigger-kind`, `--resources-file`, `--delay-resources-list`, `--list-changed-after-list`, tools/call args `emit_notification`/`emit_notifications` (storm burst = ONE stdout write).

Verification (all exit 0 unless noted):

| Check | Command | Result |
| --- | --- | --- |
| Gate A | `node --test pi/test/r43_push_forward.test.mjs pi/test/r43_push_fallback.test.mjs` | exit 0, 14/14 pass |
| Gate A rg | `rg -n 'notifications/resources' pi/mcp_bridge.ts` | ≥ 1 (line 28) |
| Storm | `node --test pi/test/r43_push_storm.test.mjs` × 3 | 2/2 pass, stable ×3 (301-frame burst → 45 drops oldest-first, poison handler contained, bridge healthy after) |
| Pi regression | `node --test $(ls pi/test/*.test.mjs \|\| grep -v scientific_workflow_compiler_11)` | 118/118 pass ×2 consecutive runs |

Pre-existing / recorded:
- `pi/test/scientific_workflow_compiler_11.test.mjs` "capability-temporal.md is 34883 content bytes" — fails on PRISTINE `origin/master` (verified in the main checkout at `/home/kevin/projects/rs-studio/main`, 4 pass / 1 fail). Knowledge-page budget drift, untouched by this track → OUT_OF_SCOPE note.
- `pi/test/r29_t03_status_tool.test.mjs` registration-list assertions stale since phase 2 (subscription pair registered unconditionally but the two "no binary / failed start" tests pinned the pre-phase-2 list) — verified failing on pristine master, fixed here (2-line expected-list update) because the file contracts this track's status-tool surface.
- `resources_subscribe_bridge.test.mjs` poll-failure assertion updated to the fallback-conditional shape (`if (!bridge.pushCapable) stopSubscriptionWatcher();`) — semantics preserved (poll failure stops the watcher in fallback mode).
- Flake fixed in the shell, not papered over: the fallback baseline seed raced list rewrites (fire-and-forget seed) — `ensureSubscriptionWatcher` now awaits the seed inside the subscribe tool, making "baseline fixed before execute returns" the contract.

`git status --porcelain` (phase commit content):

```
 M .planning/outputs-management-phase3-202612/REVIEW_LOG.md
 M pi/exp-rs-spatial.ts
 M pi/mcp_bridge.ts
 M pi/test/fake_mcp_server.mjs
 M pi/test/r29_t03_status_tool.test.mjs
 M pi/test/resources_subscribe_bridge.test.mjs
?? pi/test/r43_push_fallback.test.mjs
?? pi/test/r43_push_forward.test.mjs
?? pi/test/r43_push_storm.test.mjs
```

## Phase 2 — WP B: session isolation

(appended during Phase 2)

## Phase 3 — WP C: archive & restore

(appended during Phase 3)

## Phase 4 — WP D: download center

(appended during Phase 4)

## Phase 5 — regression + docs + i18n

(appended during Phase 5)

## Phase 6 — cross-review

(appended during Phase 6)

## Phase 7 — fixes

(appended during Phase 7)

## Phase 8 — rebase + PR

(appended during Phase 8)

## OUT_OF_SCOPE (findings recorded, not fixed in this track)

- 导出加密 (carried from phase 2; still no crypto primitives — re-verified in Phase 0 audit).
- (appended as found)
