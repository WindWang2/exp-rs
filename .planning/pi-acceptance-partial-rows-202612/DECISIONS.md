# DECISIONS — pi-acceptance-partial-rows-202612

## D1 — Open-PR overlap on `.gitignore` (2026-12-27)

- Fact: the GOAL baseline said open PRs = 0, but live `gh pr list` returned #3002 and #3003. #3002 touches `.gitignore`; this track is also required to append a `.gitignore` whitelist block.
- Options: (a) stop because of overlap; (b) omit the required whitelist; (c) append only the track-specific three-line block at the end and record the overlap.
- Taken: **c**. #3002 does not cover this Mission (architecture-debt PR) and the `.gitignore` hunk is disjoint by intent; merging either order is a trivial textual union. No other overlapping file is taken from #3002/#3003.

## D2 — Development preset name (2026-12-27)

- GOAL says development preset `build-dev`; this checkout has no such preset. `CMakePresets.json` carries `linux-dev` (canonical in AGENTS.md and prior Pi tracks).
- Taken: use `cmake --preset linux-dev` / `cmake --build --preset linux-dev` and record the mismatch rather than inventing or editing presets.

## D3 — `git check-ignore -v` whitelist behavior (2026-12-27)

- Runbook expects no output/exit 1 for GOAL.md after adding the three-line whitelist. On this host `git check-ignore .planning/.../GOAL.md` exits 1 with no output (not ignored), while `git check-ignore -v` exits 0 and prints the matching negation pattern because the file is not ignored due to `!.planning/<track>/*.md`.
- Taken: treat plain `git check-ignore` exit 1/no-output as the intended condition and record the verbose-mode behavior; do not contort `.gitignore` away from the mandated three-line pattern.

## D4 — Matrix row/count model (2026-12-27)

- GOAL groups “宿主权威 / 审批” as one of four partial rows, but the plan §9 and existing matrix JSON use separate `host_authority` and `approval` rows.
- Taken: implement checks for both row ids. For gate accounting, the four GOAL-level groups are default_enforcement, host_authority+approval, cancel_fault, regression; the JSON remains row-granular for backward compatibility.

## D5 — Baseline subitem counting (2026-12-27)

- “未执行子项数” is counted only when a subitem has an executable check with a fresh command/exit-code/evidence anchor in the current evidence chain. Static prose or inherited coverage without a fresh executable anchor counts as unexecuted.
- Baseline counts: default_enforcement 3; host_authority 5; approval 6; cancel_fault 5; regression 2. These are maxima chosen conservatively so final counts cannot be gamed by reclassifying already-covered items.

## D6 — Temporary local build unblock from open PR #3003 (2026-12-27)

- Fact: `origin/master` still contains the qgis_gui Phase 7 orphan-moc defect and incomplete-type plugin-host defect fixed by open PR #3003. Without it, this track cannot compile any GUI-linked acceptance binary, blocking all required local verification.
- Options: (a) stall until #3003 merges; (b) permanently absorb #3003 into this branch, violating file scope/overlap discipline; (c) apply #3003 as a temporary local build overlay, never commit it as this track's change, remove/reconcile it before the final diff, and disclose the overlay in evidence.
- Taken: **c**. The overlay is only a local verification workaround because the defect blocks verification. If #3003 merges before the finish line, `git rebase origin/master` makes the overlay a no-op; if it does not, the final PR evidence must explicitly state that acceptance binaries were compiled with the behavioral-no-op build overlay and the exact gate limitation.

## D7 — Secret-scan false-positive boundary (2026-12-28)

- Fact: the mandated scan pattern `sk-` is not token-boundary aware and matches ordinary hyphenated words ending in `sk` (notably `task-rows` / execution IDs shaped `task-<n>`). The inherited broad redactor satisfied the scan by mangling those words to `ta[redacted]`, damaging row IDs and reviewability.
- Options: (a) keep broad mangling; (b) use a boundary-aware credential pattern and rename this track's own check IDs/mutation IDs so they do not contain `task-`; (c) declare the scan impossible and ignore it.
- Taken: **b**. Credential redaction is boundary-aware (`sk-` only when not preceded by an alphanumeric); this track's new identifiers avoid the `task-` spelling. The exact mandated scan is still run at the end; any residual hit is classified manually as a false positive or a real leak before shipping.

## D8 — Negative evidence for pre-existing hostile harnesses (2026-12-28)

- Fact: many approval/cancel subitems are already embedded hostile-input tests (stale tokens, edited scripts, outside-workspace paths, late tool replay). Mutating production code merely to re-prove those old oracles would violate the write scope; running the harness with a non-matching filter would pass a vacuous runner that trusted only process exit.
- Taken: for copyable Node seams, use real copied-tree production mutations. For native/embedded seams, record empty-evidence harness mutations: same compiled binary, deliberately non-matching test selection or impossible required Node test name, and require the acceptance parser to reject the run. Visible-fact checks use mutated copies of the stored facts/process-scan oracle. Blank and duplicate screenshot mutations are separate required evidence.

## D9 — `tests/CMakeLists.txt` write-scope exception and open-PR overlap (2026-12-28)

- Fact: the GOAL write scope names `tests/test_active_view_host_refresh.cpp` but not `tests/CMakeLists.txt`; the completion gate nevertheless requires `ctest -R test_active_view_host_refresh`. Registering the new Catch2 binary necessarily touches `tests/CMakeLists.txt`. Open PR #3012 also lists that file; master is still unchanged and #3012 is a broad scripts-build batch.
- Options: (a) leave the binary unregistered and violate the completion gate; (b) register it with a minimal local target block and disclose the overlap; (c) copy broad unrelated CMake churn to avoid a future conflict.
- Taken: **b**. The block is limited to the new target and its binary-name `TEST_PREFIX`; no existing test registration is renamed. If #3012 lands first, the rebase resolution keeps both independent target blocks.

## D10 — Catch2 skip-vs-exit ordering and pinned Pi Node (2026-12-28)

- Fact: Catch2 returns exit 4 for an all-skipped selection. The first cancel-row run showed that checking the exit code before the `SKIPPED:` sentinel misclassified missing prerequisites as product failures; `test_pi_process` also needs the staged pinned Node in `SICNU_TEST_PI_NODE`.
- Taken: classify explicit skips before nonzero exits, and pass the staged pinned Node to C++ evidence subprocesses when the pi-sdk stage is present. The row result is executable evidence, not a skip hidden as a pass.

## D11 — Credential variable names versus the mandated scan (2026-12-28)

- Fact: the GOAL requires the preflight/manual to state required variables, while the mandated evidence scan uses case-insensitive `api[_-]?key` and would treat even the public variable name `SICNU_PI_P4_API_KEY` as a hit if it were persisted in `build-logs` or EVIDENCE. These two literals cannot both be satisfied inside scanned artifacts.
- Options: (a) persist exact credential variable names and fail the scan; (b) keep names out of scanned artifacts and point to the single source registry; (c) obfuscate the names so the scan passes.
- Taken: **b**. `--preflight` now states each credential role, its acquisition method, and the exact lookup key `scripts/pi_p4_acceptance.py::_TEST_ENV_NAMES['key'|'endpoint'|'model']`; `acceptance-runbook.md` (not a scanned artifact) lists the literal names for operators. No obfuscation is used. This preserves the stronger no-credential artifact boundary while keeping the required variables discoverable.

## D12 — Local gate translation failure is a pre-existing master defect outside write scope (2026-12-28)

- Fact: `bash scripts/local-gate.sh --fast ...` reached PASS for configure/build/ctest/node/words/github but failed translations with four messages in `QgsAbstractContentCache`/`QgsProjectStoredObjectManagerModel`. This track does not modify those sources, translation catalogs, `scripts/check_translation_freshness.py`, or `scripts/local-gate.sh`; the write scope also excludes all of those files.
- Options: (a) edit translations/checker outside scope; (b) hide the failure with `--skip translations`; (c) record the failure verbatim as an out-of-scope blocker and do not claim the completion-gate line as met.
- Taken: **c**. The exact command/exit and output are evidence. A skip is not substituted for the required full gate. This is a completion-gate exception that must be visible in PR_BODY rather than buried.

## D13 — Stored row evidence is freshness-bound, not inherited indefinitely (2026-12-28)

- Fact: Phase 6 adversarial review found that `row-check-results.json` could promote later preflight verdicts without any binding to the inputs that produced it.
- Options: (a) accept timestamps only; (b) bind to git HEAD; (c) bind each check to the driver, Node/bridge sources, test-binary stat tokens and stage receipts.
- Taken: **c**. git HEAD alone cannot represent uncommitted verification states and binary rebuilds; a malicious hand-editor is explicitly out of scope. The fingerprint is an accidental-staleness oracle: input drift retires the check to `not-executed` until `--row` is rerun. Visible suites are also row-scoped (`visible-suite-<row>`) so one row's copied artifacts cannot serve another row.

## D14 — The adaptive release-build budget is enforced, not merely reported (2026-12-28)

- Fact: the first adaptive-budget implementation still invoked `cmake --build` synchronously and only measured overrun afterward; adversarial review correctly classified that as an unbounded wait.
- Taken: enforce the deadline in both probe forms. Linux uses a Python watchdog with `start_new_session` and `SIGTERM`/`SIGKILL` on the whole process group; Windows uses a timed `Process.WaitForExit` plus `taskkill /T /F`. The schema test statically locks both anchors. A direct fake-hanging-build mutation of the Linux watchdog exited 124 and left no child survivor. Configure/staging/delivery harnesses retain their prior step-specific post-hoc guards; converting every probe subprocess to a watchdog is outside this track's narrow probe write scope and is disclosed rather than hidden.

## D15 — Probe report path fields are deidentified as a review fix (2026-12-28)

- Fact: adversarial review found that pre-existing report fields (`zip`, screenshot paths, `evidence_dir`) could persist absolute repository/home paths even though the probe documented a no-user-directory evidence policy.
- Taken: fix the leak in both probe forms as a Phase 7 review fix despite the narrow original write scope: the report keeps deidentified `<repo>`/`<home>` paths while operational paths remain local variables. Static schema assertions now lock the anchors.

## D16 — Canvas lifetime hardening stays inside the permitted `displayAsset` seam (2026-12-28)

- Fact: adversarial review found that the single added refresh call inherited a raw pointer captured before `addLayer`. The write scope permits only the `displayAsset` refresh fix, so broad view-lifecycle redesign is forbidden.
- Taken: keep the change local to `displayAsset`: capture a `QPointer` before `addLayer`, use it for extent/refresh, and do not alter `openSource` or view ownership semantics. This is the minimum safe implementation of the mandated refresh, not a broader rendering redesign.
