## Summary

**未使用 CI；验收全部来自本地命令。** This PR does not read or rely on any workflow run, PR check status, queue state, or remote result.

- Adds executable per-subitem acceptance rows (`python3 scripts/pi_p4_acceptance.py --row <row>`) for the five matrix row ids behind the four former partial groups. Local results: default enforcement 5/5, host authority 6/6, approval 9/9, cancel/fault 8/8, regression 6/6, all passed; `--preflight --json` merges the same results into backward-compatible `checks[]` evidence. Stored row evidence is input-fingerprinted, so stale driver/test/binary/stage results do not silently promote a later matrix.
- Adds 34 sensitive row-check negative experiments plus explicit blank/duplicate screenshot mutations so visible and harness evidence cannot pass on empty evidence. The row-scoped visible suite uses real task rows, result-card display, canvas rendering, localized error dialogs, and a fresh reopen process in English and Chinese.
- Fixes the four known follow-ups: `displayAsset` schedules the first canvas render itself; Python runtime receipts exclude interpreter bytecode; Pi README version prose is updated to r46 / 1.12.0; release-build budgets are host-adaptive within a 90–150 minute hard cap, record host readings, and are enforced by terminating the build process group/tree at the deadline.
- Adds `scripts/dev/run_pi_windows_acceptance.ps1`: one Windows command chains stage preparation, the release probe, and matrix JSON generation. On this Linux host it is `verified-on: static`; no Windows evidence is claimed.
- Updates the implementation ledger, acceptance runbook, and Windows packaging documentation. Real cloud sampling remains `not-executed` because the credential roles are absent; default-flip remains `not-executed` because both plan §10 conditions remain unmet.

## Acceptance matrix delta

| row | before | after | local evidence |
| --- | --- | --- | --- |
| default_enforcement | partial | passed | 5/5 checks, `build-logs/pi-acceptance/rows/default_enforcement.json` |
| host_authority | partial | passed | 6/6 checks, `build-logs/pi-acceptance/rows/host_authority.json` |
| approval | partial | passed | 9/9 checks, `build-logs/pi-acceptance/rows/approval.json` |
| cancel_fault | partial | passed | 8/8 checks, `build-logs/pi-acceptance/rows/cancel_fault.json` |
| regression | partial | passed | 6/6 checks, `build-logs/pi-acceptance/rows/regression.json` |
| P4 real cloud sampling | not-executed | not-executed | credential roles absent; acquisition guidance added to preflight/runbook |
| offline / relocation, Windows form | not-executed | not-executed on this host | one-command lane added; static verification only on Linux |

## P0 (out of scope) / completion exceptions

1. **P0 (out of scope): local gate translations step is red on master.** `bash scripts/local-gate.sh --fast ...` exits 1. Configure, build, ctest, node, words, and `.github` zero-diff steps pass; the translations step fails on four pre-existing message identities in `QgsAbstractContentCache` / `QgsProjectStoredObjectManagerModel`. This branch does not touch those sources, translation catalogs, the checker, or the gate script, and all are outside the GOAL write scope. The exact output is in `build-logs/pi-acceptance/local-gate-fast-final.log`; the failure is not hidden or skipped.
2. **Completion regex mismatch:** the literal CTest regex in the GOAL selects only `test_pi_p5_probe_schema` because the orchestrated registrations are prefixed `visible_rows::` / `python_gui::`, and `test_pi_p4_preflight.py` is a Python unittest. The vacuous one-test regex pass is disclosed, not used as evidence. The actual harnesses were executed through the row runner/direct unittest with the required environment and are green as tabulated below.
3. **Build overlay disclosure:** open PR #3003's master-red hotfix was applied only as an uncommitted local overlay while compiling/running GUI evidence. It is not part of this PR's committed diff. Until #3003 (or equivalent) merges, a clean checkout of this branch may not compile the GUI acceptance binaries on the captured master.

## Local verification

| Command | Result |
| --- | --- |
| `python3 scripts/pi_p4_acceptance.py --row default_enforcement` | exit 0, 5/5 passed |
| `python3 scripts/pi_p4_acceptance.py --row host_authority` | exit 0, 6/6 passed |
| `python3 scripts/pi_p4_acceptance.py --row approval` | exit 0, 9/9 passed |
| `python3 scripts/pi_p4_acceptance.py --row cancel_fault` | exit 0, 8/8 passed |
| `python3 scripts/pi_p4_acceptance.py --row regression` | exit 0, 6/6 passed |
| `python3 scripts/pi_p4_acceptance.py --language en --runs 1` | exit 0, report passed, 147 assertions |
| staged pinned Node + `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` | 69 tests, 68 pass, 0 fail, 1 explicit prerequisite skip |
| `python3 -B tests/test_pi_p4_preflight.py` | 13/13 OK |
| `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` | 25/25 OK |
| `python3 -B tests/test_python_runtime_packaging.py` | 22/22 OK |
| `ctest -R test_pi_p5_probe_schema -j1` | 1/1 passed |
| `ctest -R test_active_view_host_refresh -j1` | 1/1 passed |
| existence assertions from `docs/agents/goal-template.md` | both outputs empty |
| `bash scripts/local-gate.sh --fast ...` | **exit 1 — translations only; see exception 1** |

#### Test plan

- [x] Partial rows rerun locally with fresh row JSON evidence
- [x] 34/34 row-check negative records sensitive; blank and duplicate screenshot mutations caught; all 36 negative records carry `record_anchor`
- [x] Python runtime inventory mutation/integrity tests green
- [x] Windows wrapper statically verified (`verified-on: static`)
- [x] Credential scan over evidence paths has zero non-self hits
- [x] Stored-evidence freshness mutation degrades the affected check to `not-executed`, then fresh restored evidence promotes it again
- [ ] Full local gate green — blocked by the pre-existing out-of-scope translation freshness failure disclosed above
- [ ] Windows host execution — not executed, no Windows/pwsh host
- [ ] Real cloud sampling — not executed, credential roles absent

Review closure: three independent reviews are recorded in `REVIEW_LOG.md`; no P0/P1 implementation finding remains undisclosed, and P2/P3 findings are fixed or justified. The two spec exceptions above are intentionally prominent rather than counted as passes.

Detailed evidence: `.planning/pi-acceptance-partial-rows-202612/EVIDENCE.md`.
