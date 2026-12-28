# PLAN — pi-acceptance-partial-rows-202612

## Phase 0 (this commit)

- Capture master/PR/preflight/follow-up baseline in BASELINE.md.
- Create the planning whitelist, GOAL.md, PLAN.md, BASELINE.md, DECISIONS.md, EVIDENCE.md, REVIEW_LOG.md.
- Start the targeted linux-dev build of existing acceptance binaries under the hard resource caps.

## Phase 1 — work package A: partial-row checks

Seams under test (TDD seam inventory; unattended default, no user checkpoint):

1. `scripts/pi_p4_acceptance.py --row <name>` as the public orchestration seam. It executes row checks, emits per-subitem `checks[]`, and merges them into the matrix JSON.
2. Node product-runtime test seam (`pi/product-runtime/test/*.test.mjs`) for SDK-level default-enforcement checks that can run without product C++ changes.
3. Existing C++ harness seams (`test_pi_p5_visible_rows`, `test_python_agent_gui_delivery`, `test_native_conversation_runtime`, external Pi bridge Node tests) for host/approval/cancel/regression evidence. Where a product-behavior test would require new production seams outside the write scope, the row records a static/source-contract or fixture-level check honestly rather than overstating it.

For every new check: first run a mutation/negative experiment that must fail; retain the command and result in EVIDENCE.md. A check that does not fail under mutation is discarded or rewritten.

Implementation order:

1. Extend the Python driver's row-check model, `--row`, JSON `checks[]`, redaction and truthful verdict aggregation.
2. Add/execute default-enforcement checks (bait user files/extensions/endpoint containment) at the strongest available seam.
3. Add/execute approval/host/cancel/regression checks by orchestrating existing harnesses and adding only write-scope test coverage.
4. Run the preflight matrix, compare unexecuted-subitem counts with BASELINE.md.

## Phase 2 — work package B: four follow-ups

1. Add an offscreen regression test proving `displayAsset` schedules a canvas render on a previously empty-extent canvas; then add the single final `targetCanvas->refresh()` in `displayAsset`.
2. Exclude `__pycache__` and `*.pyc` from the Python runtime inventory and add/extend tests.
3. Update `pi/README.md` r44/1.11.0 prose to r46/1.12.0 without touching vendored runtime files.
4. Make release-probe build budget host-adaptive (90–150 min), record inputs and chosen budget in both report forms, and align schema tests.

## Phase 3 — work package C: Windows one-command acceptance

Add `scripts/dev/run_pi_windows_acceptance.ps1` with `-Root -SkipStage -Language -SelfTest`; verify statically on Linux (and with pwsh only if present) that it contains stage preparation, probe invocation and matrix JSON output steps.

## Phase 4 — work package D: real cloud sampling

Use credentials only if already present in the environment. No credential is printed or persisted. Otherwise keep `P4-REAL` `not-executed` and document the exact roles/remedies.

## Phase 5 — work package E + certification

Update ledger/runbook/windows packaging docs, matrix evidence table, PR body. Run required C++/Python/Node tests and `bash scripts/local-gate.sh --fast`.

## Phase 6 — review

Run the two remaining read-only review subagents (adversarial and standards/spec), write REVIEW_LOG.md, fix P0/P1 and fix or justify P2/P3.

## Phase 7 — finish

Rebase only while no probe is running, run final existence assertions/local gate, push once, create the PR, report URL, stop.
