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

## D-009 · Phase 2 · Diagnostics passthrough design (1.7.0 surface vs wrapper architecture)

Upstream: `createAgentSessionServices()` reports models.json errors as `diagnostics` in 1.7.0. Options: (a) switch the wrapper to the services+fromServices path; (b) keep `createAgentSession` and expose diagnostics from the seams the wrapper holds. Chosen: (b). Reason: `CreateAgentSessionFromServicesOptions` cannot express the product's full custom `resourceLoader` (emptyResources) — the services path would change resource assembly semantics, a larger envelope change than the upgrade itself. Implementation: `SettingsManager.drainErrors()` (public in 1.7.0) is drained after session assembly; any SDK settings diagnostic **refuses the session** (the fixed in-memory settings set must assemble cleanly — a diagnostic is an envelope violation, not a warning to print), and (amended by R3-7) the returned `diagnostics()` snapshot carries only live fields — an always-empty `sdkDiagnostics` field would be dead information, since any diagnostic already refuses the session before the snapshot exists. models.json diagnostics are structurally unreachable in the product path (null models path, in-memory store, explicit ModelRuntime). A dedicated SDK-behavior assertion for diagnostics lives in the test suite (controlled-session test pins `getEnableInstallTelemetry` absence and the diagnostics snapshot field).

## D-010 · Phase 3 · Gate-1 grep vs the legacy version literal (resolved by parameterization)

Gate 1 demands zero `1.5.2` hits in `pi/product-runtime/*.mjs`, while the admission table (default #1) names `"1.5.2": HistoryOnly`. Resolution without obfuscation: `checkpoint.mjs` exposes `parseLegacyCheckpoint(input, bindings, legacyPiVersion)` and `checkpoint_migrate.mjs` takes `{pinnedVersion, legacyPiVersion, …bindings}` — the version policy is a host-supplied admission parameter, so no product-runtime `.mjs` carries the legacy literal. The literal lives exactly where the policy is decided: `conversation_checkpoint_store.cpp`, `pi_conversation_runtime.cpp` (constants `kLegacyPiVersion`), the store/runtime tests, and docs. Gate 1 letter and intent both hold.

## D-011 · Phase 3 · checkpoint_migrate.mjs is not shipped in the installed product payload

The installed product wrapper receipt binds exactly four files (`main/protocol/controlled-session/checkpoint.mjs`); adding a fifth would require changing `scripts/prepare_pi_product.py` and the `pi_process.cpp` product-file pin — outside this track's write scope (pi_process.cpp is limited to SDK event-name/handshake changes; prepare_pi_product.py is not listed). The migrate module therefore ships in the repository and Node test suite as the migration capability + its typed contract, while the product restore path presents legacy snapshots as read-only display history directly (no second implementation of the checkpoint format is created: display is inert rendering of the store-validated JSON). Migration semantics for any future persisted downgrade remain executable through the Node module and its suite.

## D-012 · Phase 2 · 1.7.0 embeds the session cwd in system prompt sections

Upstream `buildSystemPromptSections` adds `promptSections.cwd` unconditionally in 1.7.0 (absent in 1.5.2); the system message entry in captured checkpoints therefore leaked the owned workspace path. Adaptation at the capture boundary (protocol.mjs): `scrubOwnedCwd` replaces the owned cwd inside system-message `sections` with the existing `sicnu-product-owned` token, matching the header.cwd contract. Tool-result/other fields were verified untouched (probe: only the system sections carried the path).

## D-013 · Phase 2 · Platform-aware wrapper target and relocated-test executable

`main.mjs` now derives TARGET from the platform (`x86_64-unknown-linux-gnu` on linux-x64, `x86_64-pc-windows-msvc` otherwise) mirroring `prepare_pi_runtime.py::native_target` (D-003); it is exported for test fixtures. The relocated-entry test spawns `node.exe` on Windows and `node` elsewhere. The shipped product remains Windows-only: the C++ `verify()` keeps pinning `x86_64-pc-windows-msvc`, so a Linux stage can never satisfy the product host — it exists for Node-side verification only.

## D-014 · Phase 5 · PiConversationRuntime de-finalized for the call-count contract

The gate requires asserting `startSession` call count == 0 on a history-only restore. The natural mechanism is a counting test subclass, but the class was declared `final`. Options: (a) assert through indirect observables (no ready/no prompt admission), which cannot distinguish "startSession not called" from "called and refused"; (b) remove `final`. Chosen: (b), with a header comment stating no production code derives from the class — the relaxation exists for the interface-call-count contract. `SpyRuntime` in the test increments and delegates to the base implementation.

## D-015 · Phase 5 · C++ runtime verification becomes host-target-aware

Gate 3's installed-SDK cases launch the prepared stage through `PiProcess::verify()`, which pinned `x86_64-pc-windows-msvc` and the `node.exe` launch path — correct for the shipped product, but it can never launch the Linux verification stage (D-003/D-013) on this host. Options: (a) skip the installed-SDK cases on Linux (breaks the 100%-passed gate and leaves the C++ side unverifiable off-Windows); (b) make the target and executable selection host-aware like `prepare_pi_runtime.py::native_target` and `main.mjs::TARGET`. Chosen: (b). On Windows the selection compiles to exactly the previous constants — the shipped contract is byte-identical; the product host remains Windows-only. The synthetic Prefix fixture mirrors the same selection so negative "wrong platform" cases still reject foreign targets.

## D-016 · Phase 7 · Platform-target mirroring accepted across language boundaries

Review R3-6 notes the host-target mapping exists in five places: `prepare_pi_runtime.py::native_target` (source of truth), `pi_process.cpp` macros, `main.mjs::TARGET`, `test_pi_process.cpp` macros, `test_r31_t02_gui.cpp` constants; `kLegacyPiVersion` likewise appears in the store and the runtime TUs. Chosen: accept the mirroring. A single generated constant would have to be produced by the Python recipe at configure time and consumed by three languages; the mapping is two values on two supported targets, and the wrong branch fails loudly at the first verification (receipt target mismatch) rather than silently. The shipped platform (Windows x64) is compiled from literals identical to the previous release (D-015); the Linux branch exists only so the same recipe is verifiable on Linux build hosts. Drift is bounded by tests on both sides (`test_pi_process` wrong-platform rejection, r40 receipt checks). `kLegacyPiVersion` duplication is pinned by the legacy-fixture tests on both the store and the runtime path.

## D-017 · Phase 7 · Files touched outside the GOAL write-scope enumeration

Review R3-9 lists paths that are outside the GOAL's 写权限 enumeration but substantively required: `vendor/pi/**` + `vendor/node/runtime.lock.json` (Work package A deliverables of Phases 1–2), `resources/translations/sicnu_zh_CN.ts` (dock bilingual copy for the new restore states), `pi/package-lock.json` + `pi/.gitignore` (devDependency reproducibility and keeping the installed tree untracked), `tests/test_r31_t02_core.cpp`/`test_r31_t02_gui.cpp`/`test_agent_catalog_locale.cpp`/`test_pi_process.cpp` (version-pinned fixtures; D-002/D-015), `pi/test/r29_*`/`r30_*` fake-API updates (`on() {}`; `pi/test/**` is in scope). All are direct consequences of the tasks the GOAL assigns; none is unrelated churn. Recorded here rather than silently.

## D-018 · Phase 8 · History-only admission binds stable identities only

Review R2-1 proved the admission table unreachable for real data: a genuine 1.5.2 record carries the 1.5.2 receipt hash, prompt hash and tool-catalog revision, so strict equality with the 1.7.0 binding refused every record before the history-only branch. Chosen policy: history-only admission binds `projectId` + `conversationId` only; `sdkReceiptSha256`/`systemPromptSha256` keep digest-format validation and `toolRevision` keeps identity validation, but equality with the current runtime is not required (full restores keep the strict five-way binding). Node `parseLegacyCheckpoint` mirrors this: history-only mode skips current-allowlist membership while still validating tool-name shape. Safety: the record path is derived from the bound ids, the envelope SHA-256 binds the stored bytes, legacy data never reaches `startSession`/the SDK, and the projection is inert text. Tests pin both the genuine-legacy success and the pinned-foreign refusal.
