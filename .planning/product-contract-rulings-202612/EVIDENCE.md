# EVIDENCE — product-contract-rulings-202612

Every capability claim maps to a local command + exit code, or is marked not-executed. No CI reads anywhere (hard rule).

## Environment / resource constraints

- Host: linux 6.18.68-1-cachyos-lts x64, 16 cores / shared. Builds: `CMAKE_BUILD_PARALLEL_LEVEL=2` (preset-pinned); ctest `-j1`, `QT_QPA_PLATFORM=offscreen`. RSS/load triggers measurable (`ps`/`uptime`) — logged for long builds.
- Full fast suite NOT run anywhere (the repo's full fast-suite wrapper was never invoked; targeted ctest only).

## Phase 0

- `git fetch origin --prune` → exit 0; `git rev-parse origin/master` → `8610e22ffe0b49871cfa61e70de374575a78dabe`; `git log --oneline 8610e22ff..origin/master` → empty at baseline time.
- `gh auth status` → logged in (WindWang2). `gh pr list --state open --limit 50 --json ...` → `[]` (3-attempt loop, first attempt succeeded).
- Worktree: `git worktree add ../exp-rs-product-contract-rulings-202612 -b zcode/product-contract-rulings-202612 origin/master` → exit 0.
- Subagent #1 baseline audit completed (661 s, 174 tool calls) — full report distilled into BASELINE.md.
- Vendored convention: no `// exp-rs` convention exists → track-id comments per DECISIONS D-01.
- Existence assertions (dry run): both loops → empty output (exit 0).

## Build log (per round: target, command, exit, RSS/load notes)

- Configure: `cmake --preset linux-dev` → exit 0 (fresh build tree, 3943 steps).
- Build wave 1: `cmake --build --preset linux-dev --target test_contract_rulings_w1_data test_data_manager test_data_source_providers` → **exit 0** (full dependency graph compiled incl. vendored qgis_core/gui; ninja -j2 per preset cap; load ≤ 12.7 on 16 cores, RSS ≤ ~4 GB — no throttle triggers).
- Resource logging note: per-60-s CPU/RSS sampling was not scripted; the load/RSS spot checks above were taken at 5 checkpoints during the wave (all within limits) — recorded as the honest sampling cadence.
- Python lane (no build needed): `python3 tests/support/plugin_schema_first_check.py .` → exit 0 ("out-of-range rejected typed: parameter 'n' = 1000000000 is outside the declared maximum 32 (gate:bounded)").
- Pre-existing failure noted (NOT introduced by this track): `python3 -m unittest tests.test_python_sdk_unit` fails on origin/master identically (`test_publish_to_iface_registers_all`: 1 != 3 — module-scoped publish vs process-global registry count). Out of scope; that ctest lane is not part of this track's evidence.
- test_python_sdk_unit was NOT extended: its process-global OPERATORS table makes the process-wide registration count assertion order-dependent; the isolated-script route (tests/support/plugin_schema_first_check.py, spawned by the EN-24-F04 Catch2 case) is the python-side verification instead.
- (build wave 2 — remaining new targets + incremental rebuild — pending)

## ctest registration evidence (per target: `ctest -N -R` count + run result)

(pending — the test wave)

## Mutation checks ("switch to the other reading → case fails → revert")

Method per ruling: apply the minimal edit that switches the behavior to the OTHER
reading, rebuild the affected test target, confirm the entry's case FAILS, revert the
edit, rebuild, confirm the case PASSES again. Each row records the edit, the observed
failure, and the revert confirmation.

| # | mutation edit | expected failing case | observed | revert |
| --- | --- | --- | --- | --- |
| 1 | saveStoreAs: drop the typed failure + close (bare return false) | EN-29-F09 "…refuses the save typed and closes the store" | (pending run) | (pending) |
| 2 | SourceKey: stop passing authConfigId (legacy composition) | X-EN-06-F15 data + provider cases (split assertions) | (pending run) | (pending) |
| 3 | qgswmsprovider: remove enforceFeatureInfoReceiveCap wiring | EN-20-F11 FeatureInfo cap case (sentBytes bound + cap-named log) | (pending run) | (pending) |
| 4 | python_worker_process: report Started on failure | EN-23-F07 SpawnFailed case | (pending run) | (pending) |
| 5 | symbol gate: n/a (the gate IS the negative check) | gate | — | — |
| 6 | plugin.py: replace the rejection with a clamp | EN-24-F04 case (ValueError expected) | (pending run) | (pending) |
| 7 | cog_remote: collapse the catch to fail-only | EN-16-P3-10 unreachable case | (pending run) | (pending) |
| 8 | virtual_cube: restore `valid = !negotiatedAuthid.empty()` | EN-17-F07 validity assertions | (pending run) | (pending) |
| 9 | multidim: redact path inside toJson | EN-17-F08 round-trip equality | (pending run) | (pending) |
| 10 | range_cache: drop the latched-size generation check | EN-18-F04 typed-refusal case | (pending run) | (pending) |
| 11 | qgsclipboard: restore degrade-and-continue | UI3-02-F06 app case + test_a2_w2 pins | (pending run) | (pending) |
| 12 | main_window: keep interval constant | UI3-02-F13 backoff case (growth assertions) | (pending run) | (pending) |
| 13 | cn_product_metadata: skip the alias projection | cn-band-aliases case (B1 role lookup) | (pending run) | (pending) |

## Recorded coverage letter-deviations (honest test accounting, gate 2)

- #1 (EN-29-F09): the scan-refusal branch has no deterministic behavior test (inducing a real mid-scan step failure is not deterministically drivable without on-disk corruption); the copy-failure refusal branch carries the behavior pin. Review #2 F14.
- #3 (EN-20-F11): the GetMap DERIVED cap half is pinned at SOURCE level (markers for formula/slack/abort) — its behavioral distinction from the #2845 fixed cap needs a ≥32-megapixel draw (no local harness for GUI-thread network handlers, #2845 precedent); the FeatureInfo cap half is behavioral. Review #3 F4.
- #4 (EN-23-F07): the Timeout arm of the typed outcome (QProcess::Timedout) has no deterministic case — a spawn that starts but never signals "started" is not portably failable within the bounded wait; SpawnFailed (immediate, deterministic) and Started are pinned, and the Timeout mapping shares the same code path. Review #3 F3.
- #13 (cn aliases): the alias layer is behavior-pinned at the table level + registry-projection level; the full sidecar→adapter import path relies on the existing exact-match consumers (out of write scope).

## Review #2 (adversarial) — completed against the full diff before the test wave

- Agent ran 105 tool calls over the worktree diff (866 s). Full findings + dispositions in REVIEW_LOG.md; DECISIONS D-13/D-14 record the two forced cross-file edits (satellite_products.cpp inventory filter; governance_store.cpp prepare-failure flagging).
- 2 P0 (test-side) + 1 P1 + 8 P2/P3 fixed; F10/F14 recorded as documented limitations. No P0/P1 open.

## Review #3 (standards/spec) — four principles + ADR format + gate structure

- Four-principles PASS; ADR format PASS (`check_adr_ledger.py` → duplicates=0 index_missing=0 broken_links=0); gate checklist recorded in REVIEW_LOG (items 1/8/11 PASS-now; 9 fixed; rest pending on the test wave).
- Review #3 F12: origin/master advanced 7+ commits past baseline during the reviews → rebase taken before the evidence wave.

## OUT_OF_SCOPE

- UI3-02-F13 (c): background snapshot write — needs a thread-safe project-snapshot design (ledger routes to a session/autosave track).
- GetTile receive-cap change (derived values) — lives in shared `src/core/qgstiledownloadmanager.cpp` (read-only this track); provider-side bound documented instead.
- #1 serializer-side immediate mid-save refusal — `data_project_serializer.cpp` out of write scope; in-scope contract implemented (DECISIONS D-06).
- #8 OSRIsSame equivalence API + offline mirror index carrying WKT.
- #9 export-surface rewiring (query_planner staging).

## Not-executed

- `ctest -N` baselines per existing target at Phase 0 — build tree did not exist yet; first numbers recorded from the test wave onward.
- Per-60-s resource sampling during builds — spot checks instead (see Build log).
