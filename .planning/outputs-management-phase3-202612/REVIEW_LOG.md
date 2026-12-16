# REVIEW_LOG — outputs-management-phase3-202612

Three independent reviews (GOAL envelope): #1 Phase-0 baseline audit, #2 adversarial, #3 standards/spec. All read-only subagents; findings tracked with severity + status until P0/P1 = 0 and every P2/P3 is fixed or justified.

| # | Reviewer | Phase | Scope | Findings | Status |
| --- | --- | --- | --- | --- | --- |
| 1 | read-only subagent (Explore) | 0 | 二期 OUT_OF_SCOPE 核对 + 接口现状 + 与开放 PR / 03 的重叠 | 6 flags (R1-1..R1-6 below) | closed — facts folded into BASELINE/DECISIONS |
| 2 | read-only subagent | 6 | 对抗审查：通知风暴与背压、会话键碰撞、归档移动原子性与跨卷失败、restore 路径穿越、下载中心敏感路径 | pending | pending |
| 3 | read-only subagent | 6 | Standards/Spec：AGENTS.md 四准则、MCP 规范、workspace containment、ADR 0211、Completion gate 逐条 | pending | pending |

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

(pending — appended when reviews land)

## Main-agent inline findings (pre-existing, recorded)

| ID | Sev | Where | Finding | Status |
| --- | --- | --- | --- | --- |
| M-1 | P3 | pi/test/scientific_workflow_compiler_11.test.mjs | `capability-temporal.md` exceeds the knowledge-page budget (34883 bytes) — fails on PRISTINE origin/master (verified in the main checkout). Knowledge-page drift, untouched by this track. | justified (out of scope; recorded in PR_BODY out-of-scope note) |
| M-2 | P3 | pi/test/r29_t03_status_tool.test.mjs | Two registration-list assertions stale since phase 2 (subscription tools register unconditionally but the tests pinned the pre-phase-2 list) — verified failing on pristine master. Fixed in this track (2-line expected-list update) because the file contracts this track's status-tool surface. | fixed |
| M-3 | P2 | GCC 12 ICE on qgsvirtualpointcloudprovider.cpp (transient) | First full-build pass hit an internal compiler error (segfault) on an UNTOUCHED qgis_core TU; clean retry compiled it (02:48). No code action. | closed (transient; no repo defect) |
