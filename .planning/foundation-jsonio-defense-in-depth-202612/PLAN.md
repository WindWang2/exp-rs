# PLAN — foundation-jsonio-defense-in-depth-202612

## Round map (rounds ≤ 10, ≤ 8 sites/round, per-site ≤ 15 min)

| Round | Content | Package |
| --- | --- | --- |
| R1 | Finalize site table (trust levels from audit) + `scripts/dev/scan_json_reader_sites.py` + baseline count | A |
| R2 | Migrate batch 1 (≤ 8 UNTRUSTED/SEMI_TRUSTED sites; module-grouped: agent/spatial_tools) | B |
| R3 | Migrate batch 2 (≤ 8 sites: agentbench, app, cli, contracts) | B |
| R4 | Migrate batch 3 + TRUSTED sites stackLimit pinning; scanner → 0 on track scope | B/C |
| R5 | Migrate remainder (sdk, teaching/lab/recipes/verify/scientific_state/...) + tests | B/C |
| R6 | Caller error-path review (no silent empty-value on parse failure) + module regression suites | D |
| R7 | Existing targeted suite regression run (families per GOAL gate 4) + fix fallout | D |
| R8 | Deep re-review buffer / overflow from R5–R7 | D |
| R9 | `docs/development/json-io-boundaries.md` + PR_BODY site disposition table + 33-file recheck list | E |
| R10 | Closure: full gate run, review findings fixed, existence assertions | E |

Inner-loop protocol per round: pick batch → write equivalence + deep-nesting tests (red) → migrate/pin → `ctest -R <module> -j1` → commit `refactor(<module>): bound jsoncpp parsing at <sites>` → update EVIDENCE.md.

## Verification plan

- Configure once: `cmake --preset linux-dev` (record exit code).
- Per-round targeted: `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<module>' -j1` — wait: preset pins `-j1`; manual run inside `.build/linux-dev` with `QT_QPA_PLATFORM=offscreen ctest -R <module> -j1`.
- New tests: `tests/test_<module>_jsonio_sites.cpp`, registered in `tests/CMakeLists.txt` (append-only lines), test names contain `_jsonio_sites` so gate 3's `-R '_jsonio_sites'` selects them.
- Final: `ctest -R 'agent|harness|agentbench|recipes|teaching|lab|verify|sdk|workflow|contracts|grader|scientific_state|explain' -j1`.

## Resource discipline

- `CMAKE_BUILD_PARALLEL_LEVEL=2`, Ninja `-j2` (preset-pinned), `ctest -j1`.
- RSS/load sampling every 60 s during builds: `ps`/`uptime` on Linux; drop to `-j1` when RSS > 70% of 62 GB or load > 1.5 × 16.

## Subagent allocation (3 max, read-only)

| # | Duty | Phase |
| --- | --- | --- |
| 1 | Baseline audit: independent site recount, trust-level initial classification, PR intersection | 0 |
| 2 | Adversarial review of migrations + Phase 6 re-review (equivalence, byte-cap truncation, silent-empty error paths, stackLimit false positives) | R1–R9 + 6 |
| 3 | Standards/spec review (AGENTS.md four principles + #2862 recommendations + gate checklist) | 6 |
