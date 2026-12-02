# PLAN — pi-sdk-1-7-integration

Execution order follows GOAL "Execution order". This file records the concrete implementation plan each phase commits against.

## Environment facts driving the plan

- Host: Linux x64 (no Windows). `scripts/prepare_pi_runtime.py::native_target()` currently raises for non-Windows; Completion gate 2 requires the prepare script to run here → the vendor Node lock gains an `x86_64-unknown-linux-gnu` distribution (official `node-v24.22.3-linux-x64.tar.gz`, sha256 from nodejs.org SHASUMS256.txt) and the script gains tar-archive extraction + target-aware executable/env handling. Windows behavior and the shipped `x86_64-pc-windows-msvc` target stay byte-for-byte identical (C++ `verify()` keeps pinning the Windows target; the product remains Windows-shipped — the Linux entry exists so the recipe closure is verifiable on this host, mirroring the R31-T02 Linux-host E2E precedent).
- `SICNU_PI_RECIPE_DIGEST` is computed at configure time by `cmake/PiRuntime.cmake` → no manual digest edit needed.
- The AuthContext patch anchors are all present in the 1.7.0 npm dist (BASELINE §4); pi-ai 1.7.0 still exposes `CreateModelsOptions.authContext`.

## Phase 1 — Work package A: recipe / locks / patch / rebuild (1.7.0)

1. `vendor/pi/package.json`: dependencies → `@earendil-works/pi-ai` `1.7.0` + `@earendil-works/pi-coding-agent` `1.7.0`; engines stays `24.22.3`.
2. Regenerate `vendor/pi/package-lock.json` for 1.7.0 with host npm, `--ignore-scripts`, `--lockfile-version 3`, registry npmjs, empty user/global npmrc; verify `validate_npm_lock` constraints hold (all `@earendil-works/pi-*` at one coherent version, exact registry+integrity).
3. Rename recipe files to carry the version per Autonomy default #3: `vendor/pi/runtime.lock.json` → `vendor/pi/pi-1.7.0-runtime.lock.json` (plus the two references in `scripts/prepare_pi_runtime.py`); `package.json`/`package-lock.json` keep their npm-mandated names (npm requires exactly these names; recorded in DECISIONS.md).
4. `pi-1.7.0-runtime.lock.json`: `pi_version 1.7.0`, source commit `fb0fe823539f6d04850f6e34748c01f01f212e1f`, archive_url + archive_sha256 `5b665fc6…`, `package_integrity` `sha512-opRelA1oq…`, `node_lock` unchanged path.
5. `vendor/node/runtime.lock.json`: add `x86_64-unknown-linux-gnu` distribution (tar.gz, sha256 `061ec3e3…`, archive_root `node-v24.22.3-linux-x64`, executable `node`, runtime_files `["node","LICENSE","README.md","CHANGELOG.md"]`).
6. `scripts/prepare_pi_runtime.py`: tar.gz/tar.xz extraction alongside zip; executable name per artifact; `PI_TELEMETRY` removed from `process_environment`; Linux env block (PATH without System32).
7. Regenerate the AuthContext patch for 1.7.0: rebuild `0001-model-runtime-auth-context.{source,dist}.patch` from the 1.7.0 sources/dist; recompute all `*_sha256` values in `vendor/pi/patches/manifest.json` (upstream version/commit/tarball/integrity updated; replacements unchanged — anchors identical).
8. Update `vendor/pi/README.md` + `vendor/pi/patches/README.md` version references.
9. Download the Node linux archive into the local cache; run `prepare_pi_runtime.py --destination <prefix> --cache-dir <cache> --offline --node-archive <linux-tar.gz>` → exit 0 (this is the offline rebuild evidence; the win-x64 zip entry stays pinned for the product but is not exercised on this host — recorded as not-executed).

## Phase 2 — Work package A continued: constants / handshake / behavior / diagnostics

1. `pi/product-runtime/controlled-session.mjs`: `PI_VERSION = "1.7.0"`; drop `enableInstallTelemetry` from SettingsManager.inMemory; drop the `PI_TELEMETRY` half of the env guard (keep `PI_OFFLINE`); verify remaining settings keys against 1.7.0 `dist/*.d.ts` (`cacheWarming`, `retry`, `compaction`, `transport`, `enableAnalytics`, `enableSkillCommands`); wire `createAgentSessionServices`/session `diagnostics` passthrough if the 1.7.0 shape requires adaptation; TDD: update `auth-context.test.mjs` red/green first.
2. `pi/product-runtime/checkpoint.mjs`: `CHECKPOINT_PI_VERSION` handling per admission table (Phase 3 owns the table; here only the pinned-version constant + doc comment).
3. `pi/product-runtime/main.mjs`: drop `PI_TELEMETRY`; version flows from PI_VERSION.
4. `src/agent/runtime/pi_process.cpp`: verify() pin `1.7.0` (:250); handshake ready pin `1.7.0` (:542); drop `PI_TELEMETRY` env insert (:699).
5. `pi/product-runtime/README.md`: drop `PI_TELEMETRY`, document 1.7.0.
6. `pi/product-runtime/test/*`: update version fixtures + removed env refs; add diagnostics assertion (gate 5).
7. Node/SDK suite green on the prepared 1.7.0 stage (Node suite on host node v24.21.0 ≥ 22.19.0 floor, plus vendored node where the suite requires the installed prefix).

## Phase 3 — Work package B: admission table / migration projection / Dock copy

1. `pi/product-runtime/checkpoint_migrate.mjs` (new): exports `migrateCheckpoint` — history-only projection of a 1.5.2 checkpoint; ≤5 s / ≤1 MiB; rejects tampered envelopes (`checkpoint-invalid`); output carries retained display history + `droppedEntries` count; never includes tool calls/results/pending state in the projection output.
2. `checkpoint.mjs`: admission per `{pinned 1.7.0: FullRestore, "1.5.2": HistoryOnly, higher semver: checkpoint-newer-than-runtime, other: checkpoint-unsupported-version}`; `checkpoint-too-large` code naming per default #3.
3. `conversation_checkpoint_store.{h,cpp}`: version admission table (accept pinned + `1.5.2`); new fields `restoreMode: "full" | "history-only"`, `migratedFrom`; typed rejection codes `checkpoint-newer-than-runtime` / `checkpoint-unsupported-version`; original record SHA unchanged for history-only stores.
4. `pi_conversation_runtime.cpp` + `agent_conversation_runtime.h`: history-only restore path that does NOT start an SDK session (`startSession` call count 0 asserted in tests).
5. `agent_copilot_dock_widget.cpp`: three-state restore copy, bilingual (full / history-only / version-refused) — text branch only.
6. Tests: `pi/product-runtime/test/checkpoint-migrate.test.mjs` (four fixture classes); `tests/test_conversation_checkpoint_store.cpp` (restoreMode/migratedFrom/codes/SHA-stability); `tests/test_pi_conversation_runtime*` startSession==0.

## Phase 4 — Work package C: bridge on 1.7.0 CLI, isolation, knowledge, docs

1. Install `@earendil-works/pi-coding-agent@1.7.0` as devDependency in `pi/package.json` (exact pin).
2. `pi/test/r40_c_e2e_pi_1_7.test.mjs`: e2e against the 1.7.0 CLI with isolated `PI_CODING_AGENT_DIR` (temp dir), offline-guarded, ≤3 min.
3. `pi/test/r40_c_agent_dir_isolation.test.mjs`: proves the agent dir is truly isolated (no `~/.pi` writes; reads/writes confined to the temp dir).
4. Adjust any existing bridge tests broken by 1.7.0 behavior (assertion-level, each recorded in DECISIONS.md); `no_drift` must stay green.
5. `pi/knowledge/spatial-algorithm-guide.md` + `pi/knowledge/capability-*.md` (except `capability-temporal.md` — excluded, D-001; index excluded): correct for 1.7.0 wording.
6. `pi/README.md`: document 1.7.0 loading, `--agent-dir`, built-in MCP optional fragment; `pi/roles/README.md` version reference.
7. New `docs/agent/pi-external-bridge.md`: external bridge contract on 1.7.0.

## Phase 5 — Work package D: verification matrix

Full matrix per Completion gate 1–7: red/green auth-context, full Node/SDK suite, targeted ctest families, Python packaging tests, bridge tests, README grep. Resource logging per Build resources. Configure via `CMakePresets.json` development preset (`build-dev`) once; record exit code.

## Phase 6 — Ledger + CHANGELOG + bilingual copies

`docs/development/pi-product-agent/implementation-ledger.md` new section (1.7.0 upgrade record); app CHANGELOG entry if the repo keeps one; translations for new dock copy (follow existing .ts/.qm regeneration flow used by tests).

## Phase 7 — Review (3 read-only subagents) → Phase 8 — fixes → Phase 9 — rebase + docs sync + PR

Per runbook. Subagent #2 adversarial (supply chain / migration replay / bridge isolation); #3 standards/spec (AGENTS.md four rules + acceptance-matrix rows + Completion gate). Main agent performs implementation 100%.

## Test fixture fallout outside write scope (anticipated, DECISIONS.md D-002)

`tests/test_pi_process.cpp`, `tests/test_r31_t02_gui.cpp`, `tests/test_r31_t02_core.cpp`, `tests/test_agent_catalog_locale.cpp` pin receipt/handshake/checkpoint fixtures to `"1.5.2"`. After the upgrade these fixtures must match the new pin or those targets fail. Policy: update fixture constants where the test's purpose is to emulate the pinned runtime (recorded decision; keeps master green, avoids a "partial upgrade" PR).
