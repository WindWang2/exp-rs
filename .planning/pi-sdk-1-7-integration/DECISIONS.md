# DECISIONS — pi-sdk-1-7-integration

Every taken decision under Autonomy defaults, with the options considered. Updated per phase.

## D-001 · Phase 0 · Exclude `pi/knowledge/capability-temporal.md` from write scope

GOAL Phase 0 step 3 requires: open-PR overlap files are removed from this track's write scope and recorded. PR #2242 and merge-PR #2247 both modify `pi/knowledge/capability-temporal.md` (the only overlapping file across #2241–#2252; verified via `gh pr view <n> --json files`). This track's knowledge corrections therefore skip that file entirely; all other `pi/knowledge/capability-*.md` (except the index) remain in scope. No open PR covers ≥ 50% of the Mission → proceed.

## D-002 · Phase 0 · Out-of-write-scope test fixtures pinned to "1.5.2" will be updated where the upgrade breaks them

Options: (a) leave them and record OUT_OF_SCOPE; (b) update the fixture constants. Chosen: (b), narrowly. `tests/test_pi_process.cpp`, `tests/test_r31_t02_gui.cpp`, `tests/test_r31_t02_core.cpp`, `tests/test_agent_catalog_locale.cpp` (and Node/py tests already in write scope) pin fixture receipts/handshakes/checkpoints to the SDK version. The Mission forbids a "partial upgrade" PR and gate 3 requires the C++ families green; a deliberately red `test_r31_t02_*` after merge would leave master broken. Edits are limited to version constants inside test fixtures — no behavioral assertions changed beyond what the upgrade mandates. Recorded here because those files are not in the GOAL write list.

## D-003 · Phase 0/1 · Linux distribution added to `vendor/node/runtime.lock.json` + tar extraction in `prepare_pi_runtime.py`

The host is Linux; gate 2 requires `prepare_pi_runtime.py --destination … --offline --node-archive …` exit 0 here, but `native_target()` raises for non-Windows and `extract_node` is zip-only. Options: (a) mark gate 2 not-executed on this host; (b) add the official linux-x64 distribution to the lock and extend the script. Chosen: (b). Precedent: the repo already validates Pi behavior on Linux hosts (`test_r31_t02_core/gui` per implementation ledger R31-T02). The shipped product target stays `x86_64-pc-windows-msvc` (C++ `verify()` keeps that pin; win-x64 zip entry byte-identical). Script changes: suffix-based archive extraction (zip / tar.gz / tar.xz via stdlib), artifact-declared executable name, `PI_TELEMETRY` removal, Linux env block without System32. `SICNU_BUNDLE_PI` remains Windows-only (PiRuntime.cmake untouched).

## D-004 · Phase 1 · Recipe file naming vs Autonomy default #3

Default #3 says "recipe 文件名含版本 pi-1.7.0-*.json". The Pi SDK lock file is renamed `vendor/pi/runtime.lock.json` → `vendor/pi/pi-1.7.0-runtime.lock.json` and the prepare script reference updated. `vendor/pi/package.json` and `package-lock.json` cannot carry version-suffixed names: npm resolves those exact filenames from the SDK staging root (`prepare_pi_runtime.py` copies them verbatim and `npm ci` requires them); renaming would break the npm contract. The version is instead pinned inside both files (`"dependencies": … "1.7.0"`) and in the renamed lock's `pi_version`. This satisfies the default's intent (version-explicit recipes) where mechanically possible; recorded as the taken default.

## D-005 · Phase 1 · Receipt schema strings unchanged

GOAL default #3 says "receipt schema 不变（sicnu.pi-receipt/1）". The code's actual schema constants are `sicnu.pi-runtime/1` (SDK receipt), `sicnu.pi-product/1` (product receipt), `sicnu.pi-conversation-store/1` (store envelope), `sicnu.pi-runtime-lock/1` (lock), `sicnu.pi-vendor-patches/1` (patch manifest), `sicnu.pi-checkpoint/1` (checkpoint). Interpretation: "receipt schema 不变" = do not change any schema string in this upgrade; `sicnu.pi-receipt/1` does not exist in the codebase and is not introduced. All schema strings stay as-is.

## D-006 · Phase 3 · Error-code naming per default #3

The three typed codes are introduced exactly as named: `checkpoint-newer-than-runtime`, `checkpoint-unsupported-version`, `checkpoint-too-large` (kebab-case, per default #3). The store's pre-existing snake_case codes (`checkpoint_version_unsupported`, `checkpoint_too_large`, …) keep their names where they already exist, to avoid breaking the translated-UI mapping and shipped behavior; the admission-table outcomes use the new kebab-case codes. Where both could apply (size overflow), the existing `checkpoint_too_large` outcome is preserved and `checkpoint-too-large` is the Node-side migration-module code. Recorded to keep the GOAL naming and shipped compatibility both true.

## D-007 · Phase 1 · Host Node for local test runs

Host node is v24.21.0; the lock pins 24.22.3 with engines floor ≥22.19.0 (all of 1.5.2→1.7.0). Local Node-suite runs use host node where the suite does not require the installed prefix, and the vendored Node from the prepared stage where it does (session-metrics, installed-entry tests). No Node upgrade needed (default #7 satisfied).

## D-008 · Phase 4 · Bridge e2e network posture

The 1.7.0 CLI for bridge e2e is installed from the npm registry with `--ignore-scripts` into the `pi/` devDependency tree (allowed by default #5). e2e tests run against a fake `--mcp` server / locally built `exp-rs --mcp` binary only; no provider network, no global install, no user-level `~/.pi` writes (isolation asserted by `r40_c_agent_dir_isolation.test.mjs`).
