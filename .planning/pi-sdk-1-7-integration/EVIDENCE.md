# EVIDENCE — pi-sdk-1-7-integration

Evidence policy: every capability claim maps to a local command + exit code, or is explicitly marked not-executed. No CI is used, triggered, or cited.

## Phase 0 — baseline audit (2026-12-03)

### Commands and results

| Step | Command | Exit | Result |
| --- | --- | --- | --- |
| fetch | `git fetch origin --prune` | 0 | `origin/master = c728cf9a8026d3f03070a6b755652cbc1a4e591e` |
| drift | `git log --oneline c728cf9a..origin/master` | 0 | empty (0 new commits) |
| PR list | `gh auth status` → logged in (WindWang2); `gh pr list --state open --limit 50 --json number,title,headRefName` | 0 | 11 PRs #2241–#2252 (list in BASELINE §2) |
| PR overlap | `gh pr view <n> --json files --jq '.files[].path'` for 2241–2252 | 0 | only `pi/knowledge/capability-temporal.md` (#2242, #2247); no dock/exp-rs-spatial overlap |
| upstream CHANGES | `curl -sfL https://raw.githubusercontent.com/earendil-works/pi/main/packages/coding-agent/CHANGELOG.md` | 0 | 6839 lines; [1.7.0]/[1.6.1]/[1.6.0] sections pasted verbatim into BASELINE §6 |
| npm values | `npm view @earendil-works/pi-coding-agent@1.7.0 dist.integrity dist.tarball dist.shasum engines gitHead` (+ pi-ai, + time fields) | 0 | BASELINE §3 |
| reference scan | `rg -n 'enableInstallTelemetry|PI_TELEMETRY|showCacheMissNotices|PI_CODING_AGENT_DIR|agent-dir' pi/ scripts/prepare_pi_runtime.py tests/ src/agent/runtime` | 1 (no match is still informative) | 15 hits, classified in BASELINE §5 |
| tag | `git ls-remote https://github.com/earendil-works/pi v1.7.0` + shallow fetch | 0 | `fb0fe823539f6d04850f6e34748c01f01f212e1f` |
| source archive | `curl -sfL https://codeload.github.com/earendil-works/pi/tar.gz/fb0fe823…` + `sha256sum` | 0 | `5b665fc60ca28fe17b7858b04716078c1ce2ef50533b37a6ae51b471586eeea3` |
| npm tarball | `curl -sfL https://registry.npmjs.org/@earendil-works/pi-coding-agent/-/pi-coding-agent-1.7.0.tgz` + `sha256sum` | 0 | `cb031ff39b75d042797d748033987dd9c0e567373397172c0b4ed661d0bf4824` |
| patch anchors | grep over extracted 1.7.0 `dist/core/model-runtime.{js,d.ts}` | 0 | all anchors present (BASELINE §4) |
| node SHASUMS | `curl -sfL https://nodejs.org/dist/v24.22.3/SHASUMS256.txt` | 0 | linux-x64 tar.gz `061ec3e3…`; win-x64 zip matches existing lock |

GitHub REST without auth returned HTTP 403 (rate limit) — `gh` CLI path used, per GOAL precedence. Recorded once; not a failure of the PR-inventory step.

### Required reading (GOAL Phase 0 step 4)

- `review/swarm-full-2026-11-10/FINAL_REPORT.md` — **path does not exist in the worktree** (`ls review/`: COVERAGE_LEDGER.csv, DEDUPE.md, DEEP_REVIEW_R2.md, findings/, issues/, r6/, PROMPT_DEFECTS.md, GOAL_MATRIX.csv, SKILL_*.md). The F-PI-1/F-PI-2 findings were read from their canonical location `review/findings/pi.md` (F-PI-1: newline-less overflow desync → bridge zombie; F-PI-2: startup-deadline cleanup drift; both already fixed and pinned by `pi/test/no_drift.test.mjs` per `pi/README.md:113-120`). Recorded as a GOAL-path correction, not a skipped step.
- `review/PROMPT_DEFECTS.md` Part II — read (de facto conventions L1/L2/L3 table; this GOAL already conforms: zcode/ branch, .planning whitelist, -j2 family, evidence policy).
- `docs/agents/goal-template.md` — read incl. 存在性断言 commands (used at runbook step 6).
- `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` §7–10 — read (special-PR upgrade rule at §7 line 169; acceptance matrix §9 rows "SDK 与模型兼容 / 默认行为收口 / 依赖/许可" owned by reviewer #3; P0–P5 exit conditions).
- `docs/development/pi-product-agent/implementation-ledger.md` — read in full (P0 red/green 44→0; 15,541 files / 209 MiB closure; R31-T02 Linux-host E2E precedent; `prepare_pi_runtime.py` symlink-order fix history).
- `docs/development/pi-product-agent/conversation-recovery.md` — read in full (P3 semantics: restore never prompts/approves/replays; 1 MiB cap; binding checks).
- `docs/development/pi-product-agent/model-validation.md` — read in full (metrics boundaries; unpriced cost).
- `docs/research/2026-11-15-vendored-pi-agent-upstream.md` — read (1.5.2 verification record; createAgentSession tools/customTools contract; codemode `mode` has no `off` in 1.5.2).
- `docs/adr/0122-pi-spatial-intelligence-layer.md` — read (historical no-MCP-client constraint superseded; external extension keeps own transport).
- `pi/README.md`, `pi/test/no_drift.test.mjs` — read (`no_drift` guards single-transport ownership: no second McpBridge copy/constants/teardown hook).

### Independent subagent #1 audit (read-only, one duty: baseline cross-check)

Ran concurrently with the main-agent audit; report highlights (full report preserved in the agent transcript; key deltas below):

- Confirmed the four GOAL version pins and **added the fifth**: `src/agent/runtime/conversation_checkpoint_store.cpp:128` (already covered by the Mission text).
- Full "1.5.2" hit census across `pi/ scripts/ src/agent/runtime/ tests/ vendor/ docs/` (fixture pins in `test_pi_process.cpp:95,118,138,186,208,708,743`, `test_conversation_checkpoint_store.cpp:58`, `test_agent_catalog_locale.cpp:80`, `test_r31_t02_gui.cpp:239,280,451`, `test_r31_t02_core.cpp:175`, `test_pi_runtime_packaging.py` ×13, Node tests ×8, vendor locks/manifests, doc prose). Drive D-002.
- `render(`/`ctx.ui`: zero hits in extensions and product-runtime → 1.6.0 readonly-render breaking change not applicable.
- `showCacheMissNotices`: zero hits → no migration needed.
- Recipes live in `vendor/{pi,node}/`; `prepare_pi_runtime.py` CLI has no `--recipe`; "15K file check" = `file_inventory`/`verify_inventory` full path+sha256+size equality (15,541 files per P0 ledger).
- Open-PR overlap re-verified independently: no misses.
- Local `master` is 5 commits ahead of origin/master with 76 dirty files in the main checkout; exactly one dirty path in write scope (`pi/knowledge/capability-temporal.md`, same file as #2242/#2247) — untouched by this track per D-001.

### Phase 0 artifacts written

`GOAL.md` (verbatim), `BASELINE.md` (upstream diff + supply chain + CHANGELOG ×3 + reference surface), `PLAN.md`, `DECISIONS.md` (D-001…D-008 initial), this file. `.gitignore` whitelist added (three-line pattern per `.planning/lab-spec-data-driven/`); `git check-ignore -v` result recorded below.

### Phase 0 commit

`git status --porcelain` immediately after the commit: **empty** (clean tree).

### Budget line (GOAL envelope requirement)

Phase 0 within allocation (22M). Clock: started 2026-12-03 session start; commands run and files touched are enumerated above and in BASELINE.md.

## Phase 1 — Work package A: recipe / locks / patch / rebuild (2026-12-03, commit 0b4ca6a355)

### Patch regeneration (TDD-adjacent: anchors verified before replacement)

| Step | Command / evidence | Exit | Result |
| --- | --- | --- | --- |
| anchors | grep over downloaded 1.7.0 `dist/core/model-runtime.{js,d.ts}` + `model-runtime.ts` | 0 | all 1.5.2 manifest anchors present byte-identically (BASELINE §4) |
| regenerate | `python3 -I gen_patch_1_7_0.py` (workspace /tmp/pi17-patchgen) | 0 | js before `0f05531e…` → after `480da36c…`; d.ts before/after identical to 1.5.2 (byte-identical dist d.ts); source.patch sha `9e90b4dd…` **unchanged**; dist.patch sha `7a312cfb…` (only hunk offsets moved 771→775) |
| syntax | `node --check work/patched/model-runtime.js` | 0 | patched dist parses |
| locale | first `diff -u` emitted localized markers → regenerated under `LC_ALL=C` | 0 | canonical English patch text |

### Locks and scripts

- `vendor/pi/pi-1.7.0-runtime.lock.json` (renamed per default #3; D-004), `package.json`/`package-lock.json` at 1.7.0 (regenerated `npm install --package-lock-only --ignore-scripts --omit=dev --include=optional`; lockfileVersion 3; 123 packages; **undici 8.12.4** verified in closure; no dev/link entries; all registry.npmjs.org + integrity).
- `vendor/node/runtime.lock.json` gains `x86_64-unknown-linux-gnu` (sha256 `061ec3e3…` from nodejs.org SHASUMS256.txt; win-x64 entry byte-identical).
- `scripts/prepare_pi_runtime.py`: tar.gz extraction (symlink shims skipped, `filter="data"`), `archive_file()` declared-layout resolution (root / `bin/` / `lib/`), `PI_TELEMETRY` removed from `process_environment`, target-aware smoke executable.

### Rebuild evidence (gate 2 first half)

| Command | Exit | Result |
| --- | --- | --- |
| warm prepare (background) | 0 | `Prepared Pi 1.7.0 / Node 24.22.3`; 43 s; **16,167 files** hashed into the receipt (the "15K file check"); 296 MB stage |
| `--smoke build-logs/pi-runtime-stage` | 0 | `{"node":"v24.22.3","sdkExports":true,"aiExports":true,"modelSessionCreated":false}` on the staged Node |
| `--offline --node-archive <linux tar.gz>` (gate 2 literal form) | 0 | 9 s rebuild from warm npm cache; 16,167 files |

Iteration notes (kept for the record): three prepare failures were fixed in sequence — tar symlink rejection on the official `bin/` shims (now skipped; we invoke npm via `node_modules/npm/bin/npm-cli.js` only), `TarFile` double-iteration exhaustion (members cached), and `bin/node` + `lib/node_modules/npm/...` archive layouts resolved via declared candidates (`archive_file`). Windows extraction path unchanged.

### Tests

- `python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → **25/25 OK** (gate 4 shape already green at Phase 1; re-run after every later change).

### Phase 1 commit

`0b4ca6a355 feat(pi): pin SDK 1.7.0 recipe, regenerate AuthContext patch, support Linux verification` — `git status --porcelain` at commit: vendor/node/runtime.lock.json M, vendor/pi/{README.md, package-lock.json, package.json, patches/0001…dist.patch, patches/README.md} M, patches/manifest.json M, runtime.lock.json D, pi-1.7.0-runtime.lock.json A, scripts/prepare_pi_runtime.py M, tests/test_pi_runtime_packaging.py M.

## Phase 2 — Work package A continued: constants / handshake / behavior / diagnostics (commit 50ad04f7b4)

### AuthContext red/green (gate 2 second half)

| Run | Command | Exit | Result |
| --- | --- | --- | --- |
| GREEN | `SICNU_TEST_PI_NODE_MODULES=<stage node_modules> <staged node> --test pi/product-runtime/test/auth-context.test.mjs` | 0 | pass 1 / fail 0; ambient OpenAI and ADC fixtures unauthorized; injected env/file resolvers consulted; host memory credential usable |
| RED | same test against an **unpatched** 1.7.0 closure (fresh `npm ci --offline` from the same lock into /tmp/pi17-redfixture; `grep -c authContext dist/core/model-runtime.js` → 0) | 1 | `AssertionError: Ambient OpenAI environment must not authorize a built-in provider` (`build-logs/pi-1.7.0-auth-red.log`) |

### Full Node/SDK suite (gate 3 Node half)

`<staged node> --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` with `SICNU_TEST_PI_NODE_MODULES` and `SICNU_TEST_PI_PRODUCT_PREFIX` set → final run: **53 tests, 53 pass, 0 fail, 0 skipped** (`build-logs/pi-1.7.0-sdk-suite-3.log`). Suite exit 0.

Failure iterations (root causes per `.agents/skills/diagnosing-bugs` — all upstream-behavior or fixture fallout, each fixed, none skipped):
1. `controlled-session.test.mjs` called the removed `getEnableInstallTelemetry` getter → now pins absence + `getEnableAnalytics() == false`.
2. Wrapper receipt test / relocated-entry skip → product stage regenerated with `prepare_pi_product.py` (exit 0) and relocated prefix assembled; test spawn made platform-aware.
3. `checkpoint-protocol.test.mjs` cwd-leak assert → **upstream 1.7.0 embeds the session cwd in system-prompt sections** (`buildSystemPromptSections.promptSections.cwd`, unconditional) → capture-time scrub `scrubOwnedCwd` in protocol.mjs (D-12); located via a temporary file-writing probe (removed after diagnosis).
4. `main.mjs` TARGET hardened against the Linux verification stage → platform-aware export (D-13).

### Gate greps after Phase 2

| Gate | Command | Expected | Actual |
| --- | --- | --- | --- |
| 1a | `rg -n '1\.5\.2' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp \| wc -l` | 0 | **0** |
| 1b | `rg -n '1\.7\.0' pi/product-runtime/controlled-session.mjs pi/product-runtime/checkpoint.mjs src/agent/runtime/pi_process.cpp \| wc -l` | ≥4 | **6** |
| 5a | `rg -n 'enableInstallTelemetry\|PI_TELEMETRY\|showCacheMissNotices' pi scripts src/agent/runtime tests \| wc -l` | 0 | **0** (final negative-assertion broadened to `any("TELEMETRY" in key)`) |
| 5b | `rg -n 'diagnostics' pi/product-runtime/test/*.test.mjs \| wc -l` | ≥1 | **3** |

### Phase 2 commit

`50ad04f7b4` (amended to include `src/agent/runtime/pi_process.cpp`); rebase on origin/master: up to date. `git status --porcelain` at commit: pi/product-runtime/** (13 files M/A) + src/agent/runtime/pi_process.cpp M.

## Phase 3 — Work package B: admission table / migration projection / Dock copy

### Node migration module + tests

- `pi/product-runtime/checkpoint_migrate.mjs` (new): `migrateCheckpoint(input, {pinnedVersion, legacyPiVersion, …bindings})` → `{restoreMode, migratedFrom, checkpoint, droppedEntries}`. Deep legacy validation reuses the single implementation via `checkpoint.mjs::parseLegacyCheckpoint` (D-010); projection keeps user turns / assistant prose / inert tool records only (no arguments, details, usage, pending state, branch metadata) and rebuilds a linear parent chain.
- `node --test pi/product-runtime/test/checkpoint-migrate.test.mjs` → **8/8 pass, 0 skipped** (projection + droppedEntries, compaction retention, pinned→full, newer→`checkpoint-newer-than-runtime`, other→`checkpoint-unsupported-version`, tamper family (`CHECKPOINT_INVALID_TREE` / `CHECKPOINT_TOOL_PAIRS` / `CHECKPOINT_BINDING_MISMATCH`), malformed input→`checkpoint-invalid` (default #2), oversize→`checkpoint-too-large`, ≤5 s bound).
- Test-driven fixes captured: empty-display dereference order bug (module), unconstructable marker-only fixture removed with an explanatory note (the legacy validator guarantees a completed displayable final turn).

### C++ store admission table

- `conversation_checkpoint_store.{h,cpp}`: `restoreModeFor()` implements the table; typed codes `checkpoint-newer-than-runtime` / `checkpoint-unsupported-version` (existing snake_case codes untouched per D-006); `restoreMode`/`migratedFrom` persisted in the store envelope (optional keys accepted on read; old files derive both from the payload version; recorded-mode-vs-payload mismatch is corruption); `ConversationCheckpointLoadResult` carries both out.
- `pi_conversation_runtime.cpp` + `agent_conversation_runtime.h`: `restoreHistoryOnly()` presents legacy data via the `historyRestored` signal without touching the process; `startSession` refuses legacy checkpoints with `checkpoint_history_only` before any spawn.
- `agent_copilot_dock_widget.cpp` (restore branch only): typed refusal notices for both new codes, history-only display path calling `restoreHistoryOnly` → `renderRestoredHistory` with the read-only notice, and a defensive `checkpoint_history_only` status branch. Four new tr() strings + zh_CN translations (23,923 → 23,927 messages).

## Phase 4 — Work package C: bridge on 1.7.0 CLI (evidence as of this entry)

| Item | Command | Exit | Result |
| --- | --- | --- | --- |
| CLI devDependency | `npm install --ignore-scripts` in `pi/` (devDependency `@earendil-works/pi-coding-agent@1.7.0`) | 0 | `dist/bundle/cli.js --version` → `1.7.0`; 123 packages |
| isolation (env form) | `node --test pi/test/r40_c_agent_dir_isolation.test.mjs` | 0 | **2/2 pass**: `PI_CODING_AGENT_DIR` and `--agent-dir` both adopt the owned dir, no `~/.pi` outside it, user-level snapshot unchanged |
| drift guard | `node --test pi/test/no_drift.test.mjs` | 0 | **4/4 pass** (single transport ownership, F-PI-1/F-PI-2 anchors) |
| knowledge alignment | spot check `rs:spectral_index`, `rs:qa_mask`, `rs:apply_mask`, `rs:change_detection`, `rs:obia_segment`, `rs:infer`, `rs:terrain_analysis`, `lab.preprocess.optical` against `data/processing/` + `src/operators/` + `src/workflow/builtin_definitions.cpp` | 0 | all referenced ids/DAG exist — no SDK-era drift in `pi/knowledge/spatial-algorithm-guide.md`; `capability-temporal.md` excluded per D-001; `pi/roles/README.md` carries no version-specific content (checked, unchanged) |
| docs | `pi/README.md` (1.7.0 loading, `--agent-dir`, optional built-in MCP fragment), `docs/agent/pi-external-bridge.md` (new contract doc) | — | gate 7d grep `rg -n '1\.7\.0' pi/README.md` → 3 |
| e2e | `node --test pi/test/r40_c_e2e_pi_1_7.test.mjs` | 0 | **1/1 pass (1,088 ms)**: 1.7.0 CLI `--mode json -p` → extension → real `surface_mcp_host` (126 tools bridged) → 2 loopback model rounds (`exprs_status` executed against the live host, final text emitted) → `agent_settled` → **natural exit 0**; user-level `~/.pi` path snapshot unchanged |
| e2e unit companion | `node --test pi/test/r40_c_session_shutdown.test.mjs` | 0 | **1/1 pass**: `session_shutdown` stops every live bridge; regression pin for the hang described below |
| full bridge suite | `cd pi && npm test` (`node --test test/*.test.mjs`) | 0 | **94 tests: 93 pass, 0 fail, 1 skipped**; the single skip is the pre-existing honest canary `E3-B: production host — UNKNOWN_SESSION + journal reconcile verdicts (# no production binary — NOT_EXECUTED)`, unrelated to this track |

### e2e failure chain and the lifecycle defect it exposed

Three iterations before green, all recorded honestly:

1. **Plain JSON completions** → pi-ai consumes SSE and rejected the body: `Stream ended without finish_reason` ×3 retries, then `agent_settled` with `stopReason:"error"`, CLI never exited (SIGTERM at 170 s). Fixture rewritten to the exact chunk framing used by the product fixture (`object:"chat.completion.chunk"` deltas + usage chunk with `choices: []` + `data: [DONE]`).
2. **SSE fixture** → the run **succeeded** (`turn_end:stop`, `agent_end`, `agent_settled` on stdout, 2 model requests) but the CLI still hung until SIGTERM. Root cause: print mode disposes the runtime and returns **without** `process.exit()`; the extension's MCP child (open stdio pipes) pinned the event loop, so the module's `process.on("exit")` teardown was unreachable — a genuine standalone-CLI lifecycle defect, not a fixture problem.
3. **Fix** (both files in write scope): `pi/mcp_bridge.ts` exports `stopAllBridges()`; `pi/exp-rs-spatial.ts` registers `pi.on("session_shutdown", () => stopAllBridges())` — the same teardown contract the SDK's built-in MCP extension uses (`dist/extensions/mcp/index.js`). Test fakes in 8 existing suites gained `on() {}` to model the real `ExtensionAPI` surface. e2e then exits 0 in ~1.1 s.

Translations: `resources/translations/sicnu_zh_CN.ts` gained the four dock strings (freshness count 23,927; verified by the i18n freshness check in Phase 5 if the target is reachable).

## Phase 5 — verification matrix (full rerun)

### C++ — pi runtime trio (gate 3 C++ half)

Gate 3's literal command `ctest -R 'test_pi_process|test_pi_conversation_runtime|test_conversation_checkpoint_store'` selects **0 tests** here: the suites register per-case names under `TEST_PREFIX` (`pi_process::…`, `pi_conversation::…`, `conversation_store::…`, `tests/CMakeLists.txt:8865,8874,8877`); the literal run prints `No tests were found!!!` and still exits 0 (`build-logs/gate3-ctest-literal.log`) — a vacuous pass this track refuses to claim. The faithful equivalent:

`QT_QPA_PLATFORM=offscreen SICNU_TEST_PI_NODE=<stage>/libexec/sicnu-geo-rs/node/node SICNU_TEST_PI_PRODUCT_PREFIX=<relocated prefix> ctest --test-dir build-dev -R 'pi_process::|pi_conversation::|conversation_store::' -j1 --output-on-failure` → **exit 0, 34/34 tests passed (100%), 0 Skipped**, 36.87 s (`build-logs/gate3-ctest-provisioned.log`); re-run after the Phase 8 review fixes: exit 0, 34/34, 0 Skipped (`build-logs/phase8-ctest-provisioned.log`).

Honesty note (reviewer R3-1): an earlier unprovisioned run (`build-logs/phase5-ctest-pi-trio.log`) reported ctest's "100% passed out of 34" while **19 of 34 cases were `***Skipped`** (installed-SDK cases require `SICNU_TEST_PI_NODE`/`SICNU_TEST_PI_PRODUCT_PREFIX`); ctest counts skips inside "passed". The provisioned rerun above executes all 34 with zero skips and supersedes it.

### C++ — fixture-pinned families (gate 6 / dock regression)

Build: `cmake --build build-dev --target test_agent_catalog_locale test_r31_t02_core test_agent_copilot_ui test_r31_t02_gui -j2` → **exit 0** (`build-logs/phase56-fixture-family-build.log`). Run with `QT_QPA_PLATFORM=offscreen`, repo root as cwd:

| Family | Exit | Result |
| --- | --- | --- |
| `test_agent_catalog_locale` | 0 | 1 case, 35 assertions |
| `test_r31_t02_core` | 0 | 5 cases, 255 assertions |
| `test_agent_copilot_ui` (dock regression) | 0 | 18 cases, 218 assertions |
| `test_r31_t02_gui` (staged host-Node approval/delivery/restore) | 0 | 2 cases, 278 assertions |

Fixture fallout found by this matrix and fixed (honest history, all in `tests/test_r31_t02_gui.cpp`):

1. The staged receipt was Windows-only (`x86_64-pc-windows-msvc` + `node.exe`) and pinned the pre-rename `vendor/pi/runtime.lock.json`. Phase 1 renamed the lock and Phase 2 (D-015) made host verification target-aware, so the GUI fixture was red at the recipe step and then at the dock stage ("The Pi conversation could not continue"). Fixed: compile-time `kNativeTarget` / `kNodeExecutableName` (mirroring D-015) used for the SDK receipt, the staged node path and the product receipt's `requires_sdk.target`; recipe key now `vendor/pi/pi-1.7.0-runtime.lock.json` (matches `prepare_pi_runtime.recipe_hashes` repo-relative keys).
2. `QStringLiteral( kNodeExecutableName )` rejects variables — replaced with `QString::fromLatin1` after the compile error (caught before any test claim).

Out-of-scope observation for review: `src/agent/CMakeLists.txt` `CMAKE_CONFIGURE_DEPENDS` still lists the pre-rename `vendor/pi/runtime.lock.json`. Harmless (the digest is computed live via `prepare_pi_product.py` → `prepare_pi_runtime.load_locks()`, and the other six recipe inputs still trigger reconfigure); left untouched because that file is outside this track's write scope.

### Packaging (gate 4 rerun after Phase 4 changes)

`python3 -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → **exit 0, 25/25 OK** (`build-logs/phase5-packaging.log`).

### i18n freshness (dock copy)

`python3 -I -B scripts/check_translation_freshness.py` → **exit 0**, `FRESHNESS GATE: PASS (unfinished=0<=0, new messages=0)`; tracked 24,003 messages / regenerated 23,990 (the 13-entry stale-source WARN is pre-existing and unrelated to the four new dock strings) (`build-logs/phase5-i18n-freshness.log`).

### Gate greps (post-Phase 4)

| Gate | Command | Expected | Actual |
| --- | --- | --- | --- |
| 1a | `rg -n '1\.5\.2' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp \| wc -l` | 0 | **0** |
| 1b | `rg -n '1\.7\.0' pi/product-runtime/controlled-session.mjs pi/product-runtime/checkpoint.mjs src/agent/runtime/pi_process.cpp \| wc -l` | ≥4 | **6** |
| 5a | `rg -n 'enableInstallTelemetry\|PI_TELEMETRY\|showCacheMissNotices' pi scripts src/agent/runtime tests \| wc -l` | 0 | **0** |
| 5b | `rg -n 'diagnostics' pi/product-runtime/test/*.test.mjs \| wc -l` | ≥1 | **3** |
| 7d | `rg -n '1\.7\.0' pi/README.md \| wc -l` | ≥1 | **4** |

Numeric-metric notes (reviewer R3-10): the Phase 4 row's "3" for gate 7d was measured before the README's final wording (a fourth `1.7.0` mention landed in the Phase 4 commit); the Phase 5 value **4** is final. The Phase 3 translation count 23,927 and the Phase 5 freshness-tool counts (tracked 24,003 / regenerated 23,990) come from different tools/metrics and are not comparable numbers; only the freshness gate's verdict (`unfinished=0`, new messages=0) is asserted.

## Phase-commit inventories (backfilled per reviewer R3-5, 2026-12-03)
The per-phase `git status --porcelain` snapshots were taken in the working session but only
summarized in the phase sections above; this appendix is the equivalent machine inventory
from git history (`git show --name-status` per phase commit). Phase 0's post-commit porcelain
was empty (clean tree) and is recorded in its section.

### Phase 2 (amended) — `50ad04f7b4`
```
M	pi/product-runtime/README.md
M	pi/product-runtime/checkpoint.mjs
A	pi/product-runtime/checkpoint_migrate.mjs
M	pi/product-runtime/controlled-session.mjs
M	pi/product-runtime/main.mjs
M	pi/product-runtime/protocol.mjs
M	pi/product-runtime/test/auth-context.test.mjs
M	pi/product-runtime/test/checkpoint-protocol.test.mjs
M	pi/product-runtime/test/checkpoint-redaction.test.mjs
M	pi/product-runtime/test/checkpoint.test.mjs
M	pi/product-runtime/test/controlled-session.test.mjs
M	pi/product-runtime/test/protocol.test.mjs
M	pi/product-runtime/test/session-metrics.mjs
M	src/agent/runtime/pi_process.cpp
M	tests/test_pi_process.cpp
M	tests/test_pi_runtime_packaging.py
```
### Phase 3 — `a1ad90515e`
```
M	pi/product-runtime/checkpoint_migrate.mjs
A	pi/product-runtime/test/checkpoint-migrate.test.mjs
M	resources/translations/sicnu_zh_CN.ts
M	src/agent/agent_copilot_dock_widget.cpp
M	src/agent/runtime/agent_conversation_runtime.h
M	src/agent/runtime/conversation_checkpoint_store.cpp
M	src/agent/runtime/conversation_checkpoint_store.h
M	src/agent/runtime/pi_conversation_runtime.cpp
M	src/agent/runtime/pi_conversation_runtime.h
M	tests/test_agent_catalog_locale.cpp
M	tests/test_conversation_checkpoint_store.cpp
M	tests/test_pi_conversation_runtime.cpp
M	tests/test_r31_t02_core.cpp
M	tests/test_r31_t02_gui.cpp
```
### Phase 4 — `74fd862126`
```
A	docs/agent/pi-external-bridge.md
A	pi/.gitignore
M	pi/README.md
M	pi/exp-rs-spatial.ts
M	pi/mcp_bridge.ts
A	pi/package-lock.json
M	pi/package.json
M	pi/test/r29_t03_details_passthrough.test.mjs
M	pi/test/r29_t03_schema_drift.test.mjs
M	pi/test/r29_t03_status_tool.test.mjs
M	pi/test/r30_t05_details_continuation.test.mjs
M	pi/test/r30_t05_drift_dispatch.test.mjs
M	pi/test/r30_t05_e2e_real_host.test.mjs
M	pi/test/r30_t05_e2e_restart_durable.test.mjs
M	pi/test/r30_t05_wait_semantics.test.mjs
A	pi/test/r40_c_agent_dir_isolation.test.mjs
A	pi/test/r40_c_e2e_pi_1_7.test.mjs
A	pi/test/r40_c_session_shutdown.test.mjs
```
### Phase 5 — `c300b9d205`
```
M	.planning/pi-sdk-1-7-integration/EVIDENCE.md
```
### Phase 6 — `bf76f35505`
```
M	.planning/pi-sdk-1-7-integration/DECISIONS.md
A	.planning/pi-sdk-1-7-integration/PR_BODY.md
M	CHANGELOG.md
M	docs/development/pi-product-agent/implementation-ledger.md
```

## Phase 7 — independent reviews (gate 8)

Two read-only subagents, one duty each, no further spawning. Full findings and dispositions live in `REVIEW_LOG.md`.

| Reviewer | P0 | P1 | P2 | P3 | P4 | Outcome |
| --- | --- | --- | --- | --- | --- | --- |
| #2 adversarial (supply chain / migration replay / bridge isolation) | 0 | 1 (R2-1, fixed) | 1 (justified) | 6 (4 fixed, 2 justified) | 3 (2 fixed, 1 justified) | all dispositions closed |
| #3 standards/spec (AGENTS four rules / acceptance §9 / gates 1–9) | 0 | 3 (R3-1/R3-2/R3-3, all fixed) | 2 (1 fixed, 1 justified) | 4 (2 fixed, 2 justified) | 1 (fixed) | all dispositions closed |

Gate 8 command: `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-sdk-1-7-integration/REVIEW_LOG.md` → **0**.

Reviewer #2 clean checks worth recording: all patch/lock hashes recomputed and matched; both patch files applied in memory to the published 1.7.0 bytes with `before/after_sha256` matching and each replacement occurring exactly once; recipe digest recomputed `0e71adc4…` equals the CMake pin and the GUI fixture; cached Node archive matches `061ec3e3…`; `prepare_pi_runtime.py` fail-closed on hash/schema/path/symlink/duplicate checks with `npm ci --ignore-scripts` and `--offline` never reaching `urlopen`; no product path writes under a user-level `~/.pi`; handshake binds receipt hash, versions, tool revision, entry path and native target; no model/tool/workflow path exists in the history-only restore.

## Phase 8 — review fixes (gate 8 P0/P1 = 0)

- **R2-1 (P1, the substantive finding).** Strict five-way binding compared a legacy record's *own* runtime facts (1.5.2 receipt hash, prompt hash, tool revision) with the *current* runtime, so every genuine 1.5.2 record was refused before the history-only branch. Fixed in both layers: C++ `validateCheckpoint` binds history-only to project/conversation only (digest format still validated; full restores keep strict five-way binding); Node `parseLegacyCheckpoint` enters a `historyOnly` mode (`HISTORY_ONLY_BINDING_KEYS`, no current-allowlist membership, tool-name shape still checked). New regressions: store test "Genuine legacy records bind identities only and still restore after the upgrade" (foreign receipt/prompt/catalog → history-only; a pinned foreign snapshot still mismatches and does not rewrite), migrate test "a genuine legacy record with its own runtime bindings still migrates".
- R3-7/R3-8, R2-9: dead ternary and always-empty `sdkDiagnostics` removed; `test_pi_process` pins `SICNU_TEST_PI_NODE_EXECUTABLE`; `stop()` no longer arms a SIGKILL timer for an already-exited child.
- R2-5/R2-6/R2-7: e2e asserts the real host identity (`exp-rs-mcp v1.0.0`) and `>100` bridged tools; agent-dir adoption is a pre/post set difference; `~/.pi` snapshots include size+mtime.
- R2-8/R2-11: in-scope product-agent README now says 1.7.0; product stage regenerated from final sources (`--verify-stage` and `--verify-install` exit 0).

Verification after the fixes (all commands run on the final tree):

| Check | Command | Exit | Result |
| --- | --- | --- | --- |
| Migration suite | staged Node `--test product-runtime/test/checkpoint-migrate.test.mjs` | 0 | **9/9** (incl. genuine-legacy case) |
| Full product suite | staged Node `--test --test-concurrency=1 product-runtime/test/*.test.mjs` | 0 | **62/62, 0 fail, 0 skip** |
| C++ trio | provisioned ctest `-R 'pi_process::\|pi_conversation::\|conversation_store::' -j1` | 0 | **35/35 (100%), 0 Skipped** (`build-logs/phase8-ctest-provisioned.log`) |
| Bridge suites | `node --test pi/test/r40_c_e2e_pi_1_7.test.mjs pi/test/r40_c_agent_dir_isolation.test.mjs pi/test/r40_c_session_shutdown.test.mjs` | 0 | **4/4** |
| `npm test` | `cd pi && npm test` | 0 | 94 tests: 93 pass, 0 fail, 1 pre-existing honest skip (`E3-B` production-binary canary) |
| GUI restore family | `QT_QPA_PLATFORM=offscreen ./build-dev/tests/test_r31_t02_gui` | 0 | 2 cases, 278 assertions |
| Packaging | `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` | 0 | 25/25 OK |
| Stage/prefix | `prepare_pi_product.py --verify-stage` + `--verify-install` | 0 / 0 | integrity and SDK receipt binding passed |

## Phase 9 — final gate re-run, existence assertions, push/PR

- Rebase on `origin/master`: up to date (exit 0). Phase 8 commit `f3edf6439c`; this section's commit follows.
- **Existence assertions** (runbook step 6, commands from `docs/agents/goal-template.md` §存在性断言):
  - Command 1 (`\.agents/skills/*/SKILL.md` referenced by GOAL/templates/AGENTS/CLAUDE): output **empty** → pass.
  - Command 2 (`docs/agents/*.md` / `review/*` / `.planning/*` backticks): output **empty** → pass.
- Final completion-gate greps on the final tree: gate 1a **0**, gate 1b **6**, gate 5a **0**, gate 5b **3**, gate 7d **4**, gate 8 **0** (`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md`), gate 9 **0**.
- Push: `git push -u origin zcode/pi-sdk-1-7-integration` (runbook step 7); PR via `gh pr create` (step 8), not merged.
