# REVIEW_LOG — outputs-management-phase3-202612

Three independent reviews (GOAL envelope): #1 Phase-0 baseline audit, #2 adversarial, #3 standards/spec. All read-only subagents; findings tracked with severity + status until P0/P1 = 0 and every P2/P3 is fixed or justified.

| # | Reviewer | Phase | Scope | Findings | Status |
| --- | --- | --- | --- | --- | --- |
| 1 | read-only subagent (Explore) | 0 | 二期 OUT_OF_SCOPE 核对 + 接口现状 + 与开放 PR / 03 的重叠 | 6 flags (R1-1..R1-6 below) | closed — facts folded into BASELINE/DECISIONS |
| 2 | read-only subagent | 6 | 对抗审查：通知风暴与背压、会话键碰撞、归档移动原子性与跨卷失败、restore 路径穿越、下载中心敏感路径 | 16 findings（4×P1、4×P2、8×P3、无 P0） | closed — P1/P2 all fixed (R2-1..R2-8), P3 fixed or justified below |
| 3 | read-only subagent | 6 | Standards/Spec：AGENTS.md 四准则、MCP 规范、workspace containment、ADR 0211、Completion gate 逐条 | 13 findings（1×P2、12×P3、无 P0/P1）；MCP 规范 / ADR 0211 / i18n / 写范围全项核验通过 | closed — P2 fixed (R3-1), P3 fixed or justified below |

## Review #1 — Phase-0 baseline audit (subagent, 2026-12-17)

Verified all four phase-2 OUT_OF_SCOPE items against code (bridge drop at mcp_bridge.ts:639; `"stdio"` constant session key at mcp_server.cpp:1997; zero archive callers; no crypto in the outputs surface). Full report archived in BASELINE.md §6. Flags:

| ID | Sev | Where | Finding | Status |
| --- | --- | --- | --- | --- |
| R1-1 | P3 | output_retention.cpp | Archive gap broader than stated: `evaluateRetention` never emits `RetentionAction::Archive`; `applyRetentionTransition` (temp→archived) has ZERO callers. WP C adds the production actions from scratch. | informed WP C design |
| R1-2 | P3 | .gitignore / CHANGELOG.md | BOTH open PRs (#2582, #2566) touch `.gitignore` + CHANGELOG.md (GOAL named only #2566). Additive whitelist lines → rebase conflict at worst. | justified (no action) |
| R1-3 | P2 | pi/exp-rs-spatial.ts + pi/test/r29_t03_status_tool.test.mjs | #2582 edits the shell AND the r29 status-tool contract test; this track's `exprs_status` push-line addition must keep r29 green and rebase against #2582's version. | fixed by plan (run r29 after WP A; rebase-aware edits confined to the subscription section) |
| R1-4 | P3 | src/agent/widgets/ | `download_center.*` does not exist yet (trivially untouched); export surface = results_panel_widget/model + output_preview_widget. | informed WP D design |
| R1-5 | P3 | mcp_server.cpp | Session-key reservation is structural only — production always passes the constant `"stdio"`. | informed WP B design |
| R1-6 | P2 | tests/CMakeLists.txt:23403 | `test_mcp_resources_subscribe` recompiles `src/agent/mcp_server.cpp` + `processing_job_adapter.cpp` — WP B's mcp_server edits must keep BOTH binaries compiling and green. | fixed by plan (run both families in WP B verification) |

## Findings ledger (reviews #2/#3)

Format: `| ID | Sev | Where | Finding | Status (open/fixed/justified) |`

### Review #2 — adversarial (2026-12-17)

| ID | Sev | Where | Finding | Status |
| --- | --- | --- | --- | --- |
| R2-1 | P1 | output_retention.cpp:517 | Archive rename silently overwrites a pre-existing cold-dir file | fixed — typed precheck (regular/symlink → `invalid-state` "cold target already exists"); a pre-existing DIRECTORY stays left to the move's EISDIR (the deterministic rollback trigger) + unit test |
| R2-2 | P1 | output_retention.cpp:656 | Restore rename silently overwrites a regenerated file at originalPath | fixed — resolve-before-move overwrite guard (`invalid-state` "restore target already exists") + unit test |
| R2-3 | P1 | output_retention.cpp:535-561 | Batch manifest clobbers prior batches; not rolled back | fixed — manifest merges previous rows (verify covers the whole cold dir) and previous bytes are staged/restored on rollback + unit test |
| R2-4 | P1 | agent_copilot_dock_widget.cpp | Re-run export always fails (recorded dest exists → InvalidDestination), silently | fixed — dock derives a fresh sibling dest `-rerun-<timestamp>` when the recorded dest exists |
| R2-5 | P2 | exp-rs-spatial.ts | Push mode double-delivers (updated + coalesced list_changed diff) | fixed — `pushedSinceList` marks consumed by the next diff; test r43_push_forward pins updated+list_changed → exactly one delivery each |
| R2-6 | P2 | exp-rs-spatial.ts | Respawn legacy→push flap leaves the stale 2 s poll running | fixed — resubscribeAfterRespawn stops the poll timer when the new generation is push-capable |
| R2-7 | P2 | output_retention.cpp:559 | Second archive to a different cold dir orphans batch-1 rows | fixed — typed refusal "ledger already bound to cold dir X" + unit test |
| R2-8 | P2 | output_retention.cpp rollback | Rollback could delete a pre-existing empty user cold dir | fixed — createdDirs only records dirs the batch created |
| R2-9 | P3 | mcp_bridge.ts | Generation-clear drops queued frames uncounted | fixed — cleared count added to droppedNotifications (invariant received == delivered + dropped holds across respawns) |
| R2-10 | P3 | mcp_bridge.ts | Poison-handler stderr spam per frame | fixed — one summary line per drain with count + first failure |
| R2-11 | P3 | mcp_server.{h,cpp} | setResourcesSessionId rebind leak footgun; non-atomic seq | fixed — atomic counter; setter documents drop-before-rebind (no production caller today) |
| R2-12 | P3 | output_retention.cpp restore | Symlink inside cold dir would be relocated + dishonest manifest row | fixed — symlinked cold sources refuse typed "invalid-path" |
| R2-13 | P3 | output_retention.cpp | sha256-after-move TOCTOU | justified — honest once R2-1 removes competing writers (reviewer's own verdict) |
| R2-14 | P3 | output_retention.cpp | Restore manifest rewrite writes empty digests for out-of-band-deleted cold files | fixed — such rows are marked status="missing" (verifier skips non-ok) |
| R2-15 | P3 | download_center_widget.cpp | History path exposure / openUrl trust boundary | justified — reviewer verdict: acceptable trust boundary (app-data is 0700-class, no scheme injection) |
| R2-16 | P3 | cli/widget/dock bundle | (a) --execution+--older-than silently prefers one; (b) malformed ledger silently skipped in list; (c) humanSize sub-KiB shows "0 B"; (d) rerun store scan on GUI thread | (a) fixed — mutual exclusion is a usage error; (b) justified — display-only fail-open, documented (docs/cli/outputs.md); (c)(d) justified — cosmetic / same-thread scan class as the panel refresh (bounded ≤ 10k rows) |

### Review #3 — standards/spec (2026-12-17)

| ID | Sev | Where | Finding | Status |
| --- | --- | --- | --- | --- |
| R3-1 | P2 | outputs_commands.cpp | Containment check fails OPEN for an unresolvable --dest (.. in unresolvable tail / dangling symlink) | fixed — empty weaklyCanonicalPath refuses typed `COLD_DIR_UNRESOLVABLE` (E-2) |
| R3-2 | P3 | outputs_commands.cpp | Unused `sub` param in archiveFailure | fixed |
| R3-3 | P3 | outputs_commands.cpp | projectLoadFailure hint omits archive/restore | fixed |
| R3-4 | P3 | docs/cli/outputs.md | Exit-code table not extended for archive/restore | fixed — rows added |
| R3-5 | P3 | outputs_commands.cpp | --execution + --older-than not mutually exclusive | fixed — usage error (same as R2-16a) |
| R3-6 | P3 | src/agent/CMakeLists.txt | Library CMake touched outside declared write scope, unrecorded | fixed — DECISIONS D-0-5 records the GOAL-text gap (necessary registration) |
| R3-7 | P3 | output_retention.h | New section uses 4-space member indent vs the file's 2-space | fixed — reindented to the file convention |
| R3-8 | P3 | download_center_widget.cpp | QFile used via transitive include | fixed — direct include |
| R3-9 | P3 | PR_BODY.md | Cross-review completion asserted before reviews landed | fixed by sequencing — both ledgers landed BEFORE `gh pr create` (this entry) |
| R3-10 | P3 | mcp_server.cpp destructor | D-2-2 says the destructor calls dropResourcesSession(); it inlined the call | fixed — destructor now calls the seam |
| R3-11 | P3 | outputs_commands.cpp | Comment describes an unreachable CLI path | fixed — reworded |
| R3-12 | P3 | download_center_widget.cpp | humanSize caps at MiB | justified — display only, history rows are ≤ 2 GiB-scale exports; "3072 MiB" stays unambiguous |
| R3-13 | P3 | mcp_bridge.ts | One stray blank line in an untouched function | fixed — removed |


## Main-agent inline findings (pre-existing, recorded)

| ID | Sev | Where | Finding | Status |
| --- | --- | --- | --- | --- |
| M-1 | P3 | pi/test/scientific_workflow_compiler_11.test.mjs | `capability-temporal.md` exceeds the knowledge-page budget (34883 bytes) — fails on PRISTINE origin/master (verified in the main checkout). Knowledge-page drift, untouched by this track. | justified (out of scope; recorded in PR_BODY out-of-scope note) |
| M-2 | P3 | pi/test/r29_t03_status_tool.test.mjs | Two registration-list assertions stale since phase 2 (subscription tools register unconditionally but the tests pinned the pre-phase-2 list) — verified failing on pristine master. Fixed in this track (2-line expected-list update) because the file contracts this track's status-tool surface. | fixed |
| M-3 | P2 | GCC 12 ICE on qgsvirtualpointcloudprovider.cpp (transient) | First full-build pass hit an internal compiler error (segfault) on an UNTOUCHED qgis_core TU; clean retry compiled it (02:48). No code action. | closed (transient; no repo defect) |
