## [Unreleased] - Wiring closeout: outputs pack/unpack, history export/prune, --mcp-http entry (zcode/wiring-debts-202612)

GOAL 01: five pieces delivered on 12-25 but unreachable from their entry
points are wired, each with an end-to-end test from the real CLI binary or
the real program entry. Command bodies are unchanged; no new feature surface.
Usage docs: `docs/cli/outputs.md`, `docs/cli/history.md`,
`docs/agent/mcp-resources.md`, `docs/headless/README.md`, `pi/README.md`.

- **CLI 接线**: `sicnu_geo_rs_cli outputs pack|unpack` and `history
  export|prune` now route from the real dispatcher (`cli_commands.cpp`).
  `outputs_crypto_commands.cpp` joins the `sicnu_geo_rs_cli` target — it had
  been compiled only into the test shim, so the two follow-ups recorded
  above are now reachable. Password source is unchanged
  (`SICNU_EXPORT_VAULT_PASSWORD` or an echo-disabled prompt, never argv);
  `history prune` stays a dry-run plan unless `--apply` is given.
- **`--mcp-http <port>` 入口**: `sicnu_geo_rs --mcp-http <port>` starts the
  loopback-only `McpHttpBridge` with the same data manager, workspace sandbox
  and processing / run-record wiring as `--mcp`; `0` picks a random port and
  the resolved port is printed as one stdout JSON line
  (`{"mcp_http_port": N}`). The port token is a decimal literal in
  0..65535; anything else is a startup usage error.
- **桥接 HTTP 传输**: `EXP_RS_MCP_HTTP=http://127.0.0.1:<port>` switches the
  external Pi extension's bridge to MCP Streamable HTTP (loopback only;
  redirects refused); unset keeps the stdio path unchanged.
- **ADR 0213**: the "跨项目视图" section moves from the README holding area
  into the ADR.

## [Unreleased] - Test debt P2/P3 burn (#2859, 191 items) (zcode/foundation-test-debt-p2p3-burn-202612b)

Track branch `zcode/foundation-test-debt-p2p3-burn-202612b` addresses all 191 OCR
P2/P3 test findings from #2859 (122 P2 / 69 P3): 142 `fixed`, 34 `wontfix-with-reason`,
8 `not-reproduced`, 3 `already-fixed`, 3 `needs-product-track`, 1 `deferred-owned-by-04`;
0 items left `open`. 未使用 CI，验收全部来自本地命令（CTest `-j1` + 本地 Python 检查；
逐条证据见 `.planning/foundation-test-debt-p2p3-burn-202612b/EVIDENCE.md` 与 `BASELINE.md`）。

- **产品侧修复（2 处）**：`src/geospatial/util/atomic_fs.cpp` sidecar 配对改为双方扩展名
  并集索引对齐，修复暂存与目标主扩展名不同时按下标越界导致的 SIGABRT（回归用例
  `test_io_atomic_failures` 中 `TE-07-F15 regression _te_p2p3_`）；`src/operators/runtime/python_worker_provider.cpp`
  改为在单一超时预算内循环排空 `bytesToWrite()`，修复 Qt 6.12 `waitForBytesWritten` 提前
  返回 true 使 R18-B 写超时保护失效的问题。
- **测试侧修复与 oracle 收紧（142 项 fixed）**：断言前补空指针/下标/列存在性守卫；用
  `qScopeGuard` / RAII / Python `addCleanup` 在失败路径也恢复 QSettings、单例目录、环境变量、
  注册表与线程池状态；消除循环自证（如 goal kind→intent 改独立字面量期望表）与恒真条件等待；
  containment 判断改为 `std::filesystem::path` 逐组件前缀比较；MSVC 下 `std::ofstream` 改用
  `pathFromUtf8` 宽路径；修基线暴露的 10 个测试侧陈旧/缺陷红用例。
- **清单导入与 CTest 注册**：`scripts/dev/import_review_list.py` 规范化 `extra_locations`
  并提供自包含 `--check`；测试内 `SICNU_OFFLINE_GUARD`（`_Exit(77)`）使用目标
  `test_r33_t02_wire_admission`、`test_provider_http`、`test_r15_B_cli_private_network`
  补 `SKIP_RETURN_CODE 77`；`cli_outputs*` 四测试加共享 `RESOURCE_LOCK`；
  `test_diagnostics_bundle_redaction` 链接 `ZLIB::ZLIB`。

## [Unreleased] - Outputs encryption & MCP HTTP (zcode/outputs-encryption-and-mcp-http-202612)

GOAL 04: the two deferred items of outputs phases 1–4 land. Password-protected
export vaults (`sicnu.export-vault/1`) and MCP Streamable HTTP on loopback.
Decision record: ADR 0217; security/usage docs:
`docs/security/export-encryption.md`, `docs/cli/outputs.md`,
`docs/agent/mcp-resources.md`.

- **导出加密**: Qt-free container core `src/processing/framework/output_crypto.{h,cpp}`
  — PBKDF2-HMAC-SHA256 (600k rounds), HMAC-SHA256 header+file MACs
  (Encrypt-then-MAC: wrong password and tampering both fail closed before any
  plaintext is written), AES-256-CTR via a pluggable backend whose default
  drives the system `openssl` tool (key in env, never argv; typed refusal when
  absent — no home-grown cipher). Plaintext header lists name/size/sha256 so a
  vault's listing is readable without the password. Streaming 64 KiB, 8 GiB
  per file, memory flat.
- **编排与 CLI**: `export_archive.{h,cpp}` reconnects the restored tree to the
  `sicnu.output-manifest/1` chain (`verifyExportedTree`; manifest mismatch →
  exit 2, vault auth failure → exit 3, backend missing → exit 5). `outputs
  pack|unpack` in `src/cli/outputs_crypto_commands.cpp` (dispatch wiring into
  cli_commands.cpp is a follow-up — that file is in open PR #2863; a
  macro-gated shim exercises the identical command code, `ctest -R
  cli_outputs_crypto`).
- **Dock 入口**: 「窗口 → 加密导出包…」 opens `ExportCryptoDialog` (password +
  confirm + strength hint, nothing persisted; fields wiped on close).
- **MCP Streamable HTTP（回环）**: `src/agent/mcp_http_bridge.{h,cpp}` — a
  QTcpServer on 127.0.0.1 only driving `McpServer` through its virtual
  transport seams (no mcp_server changes): POST/GET-SSE/DELETE, OS-entropy
  `Mcp-Session-Id` reusing the phase-3 subscription session key, Origin
  validation, 8 MiB body cap, 90 s SSE idle, non-loopback binds refused in
  the API. Entry wiring (`--mcp-http`) is a follow-up (main.cpp is in open
  PR #2870); `ctest -R test_mcp_http_bridge`.
## [Unreleased] - Fast suite green: local chunked runner & full-suite debt (zcode/foundation-fast-suite-green-202612b)

GOAL 01 (second wave): the full fast suite (12,925 tests, `-LE "SLOW|LONG_RUN|tier=platform"`)
is green on the host or every remaining failure carries a written reason; the two
#2865 upstream regressions are fixed with wave-7 regression tests; a reusable local
chunked driver answers "is the full fast suite green?".

- **本地分块运行器**: `scripts/dev/run_fast_suite.py` — 200 tests per chunk, `-j1`
  pinned (refuses `--jobs > 1`), `--timeout 600`, `-LE "SLOW|LONG_RUN|tier=platform"`,
  per-chunk `chunk-NN.log` + meta + `summary.json` under
  `<build-dir>/build-logs/fast-suite/`; `--dry-run`, `--chunks`, `--aggregate-only`,
  `--reparse`, `--log-root`; exit codes 0 green / 1 red / 2 refused.
- **#2865 上游回归**: `rs:sar_terrain_correction` writes `SICNU_SAR_DOMAIN_ASSUMED`
  for declared-sigma0 inputs again (the write had slipped inside the undeclared
  branch); `sample_promotion.h` model-block contract names the numeric `threshold`
  and the non-empty `generation_config`; wave-7 regressions
  `test_sar_wave7_domain_assumed` + `test_dataset_wave7_promotion`.
- **产品缺陷**: GDAL >= 3.13 `VSIFileManager` destroys the handler `InstallHandler`
  replaces (`/vsicurl/` and `/vsicurl?` share one object) — the private-network
  policy wrapper no longer dereferences it and the range-cache guard follows
  engage/disengage; `run_record` scrub patterns outlive worker threads;
  `rs:quality_mosaic` no longer clobbers the dataset NaN NoData with a per-band 0;
  `hillshadeMultidirectional` keeps the exact NoData sentinel and takes validity from the DEM (centre nodata or no gradient evidence on an axis), so a legitimate shadow 0 with nodata = 0 stays evidence; `rs:sar_unwrap_provider`
  leaves no half product on refusal; `rs:band_ratio` reports out-of-range bands as
  typed `OutOfRange`; checkpoint `artifactStamp` covers the gap after the head
  window; sixth-wave product fixes carried in (jsoncpp `isMember` guards,
  cartography source-root fallback, publish directory-target refusal, CTA hidden
  gating, toolbar toggle-state preservation, CLI positional passport path,
  `OGR_F_SetGeometry` double-free, preflight output fileRole, plugin index
  non-mutating reads, interpreter probe environment, CSV WKT geometry).
- **测试对齐（sweep 过紧 oracle / 夹具）**: the R1 baseline failures are aligned to
  the measured contract (each marked `needs-contract-review` and listed in the PR);
  fixture paths and `SICNU_SOURCE_DIR` come from `cmake/SicnuTestEnv.cmake`.
- **边界**: 35 failures sit in files owned by open PRs (deferred-owned-by-<PR#>),
  17 need files outside the write scope (`data/**` regeneration etc.); per-item
  reasons in the PR tables. No CI was used — every acceptance fact is a local
  command + exit code (`.planning/foundation-fast-suite-green-202612b/EVIDENCE.md`).
## [Unreleased] - Network & credential hardening (zcode/security-network-and-credentials-202612)

GOAL 03: the OCR-deep-audit P1s in the network-boundary cluster that open PRs
#2863/#2864 did not claim — SSRF trust boundary, receive-stage response byte
caps, URL redaction — plus the behavior contract table. 11 fixed,
#2847 deferred to track 04 (native conversation runtime untouched).

- **SSRF 信任边界**: GDAL safe-open gate judges the unwrapped innermost
  http(s) URL — nested `/vsizip//vsicurl/http://…` no longer dials private
  hosts on the policy-off library path (#2790); `/vsicurl_streaming/` is
  normalized to the bare URL before the safe-open contract and the guarded
  branch rebuilds `openPath` as outer wrappers + safe path (#2791); the ops
  session channel's autonomy gate no longer trusts the wire domain — course
  policy binds via `AutonomyPolicyHolder` with explicit-injection priority
  (#2760).
- **响应接收上限**: CPL HTTP fetch enforces the byte budget mid-transfer via
  a `CPLHTTPFetchEx` write callback (abort at budget, peak ≈ budget) (#2778);
  GetCapabilities carries an 8 MiB receive cap incl. the redirected hop
  (#2779); a single-instant WMS-T time URI builds a start==end request
  instead of reading `timeParts.at(1)` out of bounds (#2780); a WMTS
  TileMatrixSet with zero tile matrices is rejected at construction with a
  typed error, with `sample()`/`identify()` hardened (#2781); RemoteMap
  capabilities parsing gets body ≤ 8 MiB + DOCTYPE/ENTITY refusal + DOM
  depth ≤ 64 gates (#2846).
- **URL 脱敏**: `sicnu::url::redact()` is the single redaction entry (thin
  delegate over `ResourceUri::display()`); probe `toJson()` (#2776) and the
  governance persistence sinks — SQLite locator row + repro bundle
  `inputs.json` (#2849) — emit redacted locators; WMS manual redirects carry
  authorization only when same-origin (capabilities, identify, gettile,
  repeated tile request, legend; #2863 idiom) (#2844).
- **行为契约**: `docs/security/network-boundaries.md` — 15 network entry
  points × policy × cap, process-level layers, opt-in switches, historical
  credential detection/cleanup SQL, residuals.
- Phase 6 adversarial-review hardening: GDAL's `/vsicurl?url=` option form
  and beyond-bound nested spellings can no longer bypass the safe-open gate
  (fail-closed `unwrap_depth_exceeded`); `/vsirangecache/`-wrapped spellings
  no longer reassemble double-wrapped; WMS redirect guards anchor on the
  ORIGINAL authority, so a two-hop chain cannot re-enable credentials.
- Regression suite: 11 Catch2 binaries (CTest names contain
  `_ocr_p1_<issue>`); all network fixtures loopback-only (random ports,
  scripted responses), no real endpoints.
## [Unreleased] - Test portability, provenance closure & export/verification contracts (zcode/foundation-test-portability-and-provenance-202612)

GOAL 05 (OCR deep-review unclaimed P1s, 14 issues + two ADR 0213 follow-ups):
the test tree compiles in the canonical Windows/MSVC build (non-Windows hosts
prove it with a preprocessor-level scan), three lying tests tell the truth
again, the run history records the real submission surface, and the export /
verification contracts refuse their illegal inputs typed.

- **可移植层** (`tests/support/sicnu_test_portability.h`): `sicnu_test::pid`
  / `setEnv` / `unsetEnv` / `ScopedEnv` — the single seam for test-side
  process-id and environment access (#2809–#2814); 17 test files migrated
  off direct POSIX calls, the STAC loopback JSON fixture rides QTcpServer
  (#2814), the STAC thumbnail injection fixture stops creating a
  Windows-illegal file name (#2815), `cli_data_doctor.py` interrupts via
  console control event on Windows and always reaps its child (#2800), and
  the crash-resume Windows command uses `set "VAR=value"` quoting (#2802).
  Scanner: `scripts/dev/scan_posix_in_tests.py` (`unconditional_posix=0`).
- **测试诚实性**: the RPC Z-offset expectation now follows the coefficient
  order `[const, Lat, Lon, H]` — height shifts LATITUDE (Δlat = −5e-5),
  not longitude (#2803); the http-provider no-dispatcher case asserts the
  CURRENT marshalling contract (worker call succeeds, endpoint serves the
  request) instead of the retired refusal (#2807); `test_cli_batch_manifest`
  carries a `test_cli_batch_manifest::` CTest prefix so the lane regex
  actually selects its 12 cases (#2833).
- **运行历史 provenance** (ADR 0213 follow-ups): pipeline steps record
  surface `cli` when CLI-initiated (`WorkflowDefinition::surface` →
  TaskCenter write point; resume path included; provenance only — no
  scheduling change) and MCP-server processes persist records across
  sessions via the store-path provider (`McpServer::start` wiring;
  memory-only fallback intact). Regressions:
  `test_processing_ocr_p1_surface`, `test_agent_ocr_p1_mcp_persist`.
- **导出与验证契约**: `outputs export --split-size` with a non-native
  `--format` is a typed refusal (`EXPORT_SPLIT_FORMAT_CONFLICT`, nothing
  created) at the CLI and the export seam (#2834); the verification ladder's
  CTest resume identity now covers registered test binaries (path/size/
  mtime) and the test source tree, so edit→rebuild→resume re-runs instead
  of reusing a stale pass (#2795); `#2837` (archive/restore commit ordering)
  reviewed — confirmed present, explicitly NOT covered by PR #2864, left
  for a later batch.
## [Unreleased] - Output transactions, input trust & evidence honesty (zcode/security-output-transactions-and-contracts-202612)

GOAL 02: the 21 unclaimed P1 defects from the 2026-12-23 OCR deep audit
(#2861) — every raster/operator write path now publishes transactionally
("staged → validate → atomic publish", ADR 0214 precedent), untrusted
inputs are rejected with typed errors, and evidence-poor runs report
Indeterminate / typed gaps instead of confident wrong verdicts.

- **输出事务化**: #2762 modis_georeference reprojection warps to a staged
  path and publishes only on success (cancel/failure leaves the old
  output byte-identical); #2767 resample + native clip use staged
  writers (clip gains cancel wiring); #2768 OTB operator outputs run on
  staged paths and cleanup renames only staged files, never the real
  target; #2772 spectral unmixing stages both abundance and error outputs,
  registers the close-first guard before both dataset creates, and publishes
  only after clean close (cancel/failure keeps prior outputs byte-identical);
  #2797 continuum_removal /
  feature_stack / feature_normalize create via `reservedStagedPathFor`,
  publish sidecar-first, and failure paths remove staged files only.
- **输入信任**: #2763 Landsat MTL `FILE_NAME_BAND_*` confined to the
  scene directory (absolute paths / `..` / `/vsi` rejected, canonical
  symlink containment, hostile entries fail closed); #2769 `rs:recode`
  honors finite NoData (bypasses mapping + dtype range scan, output
  NoData preserved, sentinel-representable dtype policy); #2798
  `rs:obia_features` typed refusal when the labels grid
  (CRS/geotransform) mismatches the raster.
- **生命周期与宿主**: #2782 `PluginRegistry::loaded()` returns a
  `std::optional<LoadedPlugin>` snapshot instead of an interior pointer;
  #2799 `WorkflowStepBuilder` holds owner + step index instead of a
  jsoncpp element pointer (no UAF across `addStep` reallocation);
  #2783 Windows plugin host worker discovery via wide APIs
  (`GetModuleFileNameW` / `GetFileAttributesW`), internal paths stay
  UTF-8.
- **证据诚实性**: #2761 SAR speckle declares per-band radiometric state
  (`effectiveBandRadiometricState`); #2777 CN numeric BandID normalized
  on the calibration path; #2784 dataset annotation queries are scoped
  by `dataset_version_id`; #2785 benchmark denominators count truth rows
  without a confusion-matrix cell; #2786/#2787 first-divergence and
  profile analysis refuse identity/equivalence without verifiable output
  digests and report the evidence gap instead; #2818/#2819 the OBIA
  window's busy contract covers rehydration and a refused apply keeps
  the last confirmed label paths (pending/confirmed separation).
- **脚本加固**: #2796 the ELF dependency reporter bounds every read
  against the real file size (64 MiB header-table / 256 MiB section
  caps); corrupt bundles degrade to typed `unparsed` entries instead of
  multi-GB allocations or uncaught OverflowError/MemoryError.
- #2773 (managed-python `QLockFile` false busy) is deferred-owned-by
  #2863 (file overlap in that open PR; its hunk does not touch the
  defect).
- Regression proof: every issue carries a red→green Catch2 case tagged
  `_ocr_p1_<issue>`; targeted families
  `ctest -R '_ocr_p1_(2761|2762|2763|2767|2768|2769|2772|2777|2782|2783|2784|2785|2786|2787|2796|2797|2798|2799|2818|2819)' -j1`
  → 100% passed (evidence in
  `.planning/security-output-transactions-and-contracts-202612/EVIDENCE.md`).

## [Unreleased] - Session resilience (zcode/feature-session-resilience-202612)

GOAL 02: the desktop finally keeps working after a bad event — autosave,
crash recovery, one-shot safe mode, recent projects / start page and a
shortcut editor. Qt-free cores in `src/app/session/` (`Sicnu::session_core`),
thin dialogs in the shell; behavior contract in ADR 0213 +
`docs/development/session-resilience.md`.

- **工程自动保存**: `AutosaveStore` sidecar `<name>.sicnu-autosave/`
  (`sicnu.autosave/1` commit marker, crash-or-valid ordering), default
  120 s (30–600, 0 = off) via `preferences/session/autosaveIntervalSec` on
  the new 会话 preferences page. Never rides `writeProject` (mission
  authority stays out); identity/dirty restored after the copy write;
  cleared by a real save and clean exit.
- **崩溃恢复与安全模式**: async-signal-safe `CrashRecord`
  (`sicnu.crash-record/1` — POSIX sigaction + Windows SEH; pre-serialized
  bounded payload double buffer; recent notifications/tasks ≤ 20 each),
  `session-live.json` liveness marker for SIGKILL/power loss, startup
  triage + `RecoveryDialog` (恢复 / 丢弃 / 查看诊断), crash records land in
  the doctor bundle. One-shot safe mode (Settings menu request, env, or
  `--safe-mode`): plugins unloaded, Pi backend falls back to Native through
  the existing `agent/conversationBackend` preference (crash-safe restore),
  remote sources offline via the existing gate.
- **最近工程与起始页**: `RecentProjects` (`sicnu.recent-projects/1`, cap 20,
  pins exempt, read-time missing marks), 工程 ▸ Recent Projects menu,
  `StartPageDialog` (新建 / 打开 / 最近 / 快速体检 → Data Doctor dock),
  `preferences/session/reopenLastProject`.
- **快捷键编辑器**: `ShortcutEditorDialog` — list/search/rebind/conflict
  highlight/restore-default over the named shortcut-bearing QActions;
  persists `preferences/shortcuts/<objectName>`, applied once per launch.
- ADR `0213-session-resilience.md`; ui-architecture §39; seven new test
  suites (`test_autosave_store`, `test_crash_record`, `test_safe_mode`,
  `test_recovery_dialog`, `test_recent_projects`, `test_start_page_dialog`,
  `test_shortcut_editor`); bilingual (en-source `tr()` + `sicnu_zh_CN.ts`).
## [Unreleased] - Main-green & wave-4 debt (zcode/foundation-main-green-and-wave4-debt-202612)

GOAL 01: master CI was red at compile time (Linux GCC), the #2739 defect-fix
batch had never had its regressions executed, and the 12-08 review wave left
24 deferred findings plus two permanently hanging W1b cases. This track clears
the compile blockers, verifies the regressions and settles the deferred debt.
The full fast suite was also executed in bounded chunks; it is **not green**,
with pre-existing host/artifact and out-of-scope product failures recorded in
`EVIDENCE.md` rather than hidden or weakened.

- **GCC compile green (Tier 1/Tier 2 blocker)**: `tests/test_obia_integration.cpp`
  passed a `const double[6]` to `GDALSetGeoTransform(double*)` (MSVC permissive,
  GCC refuses — CI run 50308062127). Same-pattern scanner
  `scripts/ci/compile_changed_guard.{sh,py}` now covers both the C API and the
  C++ member (`->SetGeoTransform`) forms across all 258 call sites (24 legal
  `const_cast` uses); it caught and the track fixed the second, unreported
  violation in `tests/test_harness9_contracts.cpp`.
- **Offline bundle guard green (macOS CI blocker)**: `49ef26440e` reworked the
  `--incremental` contract (keep only manifest-verified `data/samples`, clear
  every other entry — a plain overlay re-lists stale files into the rescanned
  manifest) without updating `tests/test_r22_infra_bundle_guard.sh`; the stale
  oracle failed platform-independently. The incremental leg now pins the new
  contract both ways (verified samples reused, stale payload cleared, no
  deletion outside the bundle).
- **#2739 regression verification (25 fixes, compile + run)**: the merge
  message admitted "no compilable build locally — regressions not run".
  All 25 fixes verified with their #2739-supplied tests; the four fixes that
  shipped with no test at all (#2723 batch-cancel honesty, #2724 qApp
  marshaling, #2725 export-failure warnings + QFile path, #2732 radius unit)
  gained 11 wave5 regression cases (source-contract pins, behavioral export
  cases and one adversarial-review negative in `tests/test_*_wave5_*.cpp`).
- **Wave-4 deferred debt settled (24 + 4 rows)**: of the 9 `deferred-<scope>`
  findings, six were healed by later waves (verified at the sites), three are
  fixed here — SP-04-F01 grader sequencing probes now honor a criterion's
  `acceptedAlternatives`, SP-05-F06 `filesWithSuffix` walks with error codes
  (#1463 shape), SP-07-F02 `ScienceContextBroker::synthesize` runs resolver
  and router IO with the broker lock released (one metadata snapshot under
  the lock, internally-synchronized members outside). Of the 15
  `deferred-followup` rows, one was healed (AG-03-F02) and 14 stay
  wontfix-needs-design with per-row justification; the four justified P3s of
  #2646 are re-verified in the disposition table.
- **W1b baseline hang diagnosed and fixed**: `64f8a43629` added a modal
  Save/Discard confirmation to `QgisApp::toggleEditing`'s save path; the two
  W1b cases drove the facade on a modified layer without arming the file's
  own modal recorder, so their `exec()` blocked until the 300 s ctest
  timeout — deterministically, on every host, since 12-08. The cases arm the
  recorder; the suite now converges under `--timeout 120`.
- **R9 fast-suite sweep and first-batch fixes**: 12,813 FAST tests were
  discovered for a 200-test-chunk run at `-j1`. Twenty first-batch failures
  were fixed: nine missing GDAL fixture initializations, Byte-palette padding,
  tiled-hint geometry, two memory-only cache evictions, two Python interpreter
  selections and five out-of-source GDAL error-fixture paths. Final result:
  **12,461 passed / 352 failed / 35 skipped / 0 Not Run** in 6,331.69 s.
  Remaining failures are explicitly classified as fixture paths (87),
  source-root test env (36), Python env (32), host/perf (7), host UI (5) or
  untouched product contracts (185). The suite remains red; no baseline
  failure is relabelled as a pass.
## [Unreleased] - Run history center (zcode/feature-run-history-center-202612)

GOAL 04: executions finally keep a cross-session memory, parameters can be
reused in one click, and copilot conversations can be listed, branched and
exported.

- **运行历史中心**: Qt-free `RunRecord` (`sicnu.run-record/1`: executionId,
  algorithmId, sanitized paramSummary — absolute paths basename-reduced with
  the additive `pathReduced` flag, credentials `[redacted]` (separator- and
  case-insensitive keys), value-level secret scrub (`password=…` / URI user
  info), shortest-repr numbers —, status, epoch-ms start/finish with
  double↔qint64 round trip (#51), outputCount, parentExecutionIds, surface
  gui|cli|mcp|pi, pinnedAtMs, ≤200-line logTail (secret-scrubbed, 500-char
  line bound), credential-redacted metrics) persisted into
  the workspace governance DB via an additive `sicnu_run_record` table
  (WAL, gov_meta forward-tolerance, 10,000-row rolling cap dropping oldest
  unpinned first, session-local volatile fallback). Exactly-once terminal
  hooks for all four surfaces at `TaskCenter::fireTaskCompletionCallbacks`
  (dispatcher-mediated flows refine the surface via a submit-time note;
  ADR 0213). Docked panel `RunHistoryDialog` (objectName `RunHistoryDock`):
  search + status/algorithm/time/surface filters, details pane
  (params / ≤200-line log tail / metrics, plain text only), pin, outputs
  link jumping to the copilot 产物 Outputs tab for the same execution.
- **一键重跑与 CLI**: rerun reconstructs typed parameters from the
  sanitized summary, lists schema drift against the CURRENT descriptor
  input ports (unregistered / missing required input / drifted type) plus
  every non-reproducible value (basename-reduced paths, null/array/object
  placeholders, redacted entries — all omitted from the resubmission) and
  gates the resubmission behind a confirm dialog (cancel default) —
  resubmission goes through `TaskCenter::enqueueTask` (the original seam,
  approval gates unchanged); CLI `history list|show` over the ADR 0211
  contract — the family never creates or appends (a missing store is a
  usage error; the application creates the table on its first run) —
  `docs/cli/history.md`.
- **副驾驶会话工作台**: `ConversationListWidget` (Sessions toggle in the
  Chat page) over the Pi checkpoint store — restore entry, message-anchored
  branch (select any message on the checkpoint leaf chain; the fork retains
  only its ancestors and becomes a NEW conversation; source bytes never
  rewritten; invalid anchors/interrupted checkpoints refuse), and export
  (`sicnu.conversation-export/1`, Markdown
  and JSON from one redacted document; credential keys masked, absolute
  paths reduced to basenames, URLs preserved; payload reaches only the
  operator-chosen file). `docs/development/pi-product-agent/
  conversation-recovery.md` gains the branch/export section.
- **双语与令牌**: every translatable user-facing string goes through
  `tr()` with a zh_CN catalog entry (pure numeric/unit format strings —
  durations, row summaries — carry no words and stay untranslated); panel
  colors come exclusively from `SicnuUi::Tokens`.
## [Unreleased] - Outputs management phase 4 (zcode/outputs-phase4-publish-convert-202612)

GOAL 05 四期: the four phase-3 OUT_OF_SCOPE items that affected daily use —
archived outputs readable again, export-as-convert, STAC publish, and the
lineage graph view.

- **归档产物可读 (WP A)**: the `sicnu.output-archive/1` ledger serves all
  three read surfaces. `resources/read` serves the VERIFIED cold copy
  (`archived=true`; >8 MiB manifest carries the flag; missing/failing cold
  copy → typed `resource missing` — bytes are never served unproven);
  `asset:list_outputs` projects `archived` / `archived-missing` states; 
  `asset:export` serves archived sources from the cold dir with the same
  verification (failing copy = typed `failed` entry, run continues). The
  cold-dir query interface (locate/verify/wire-state) lives Qt-free in
  output_retention; the MCP resolver hook keeps `mcp_server.cpp`
  byte-identical.
- **导出即转换 (WP B)**: `outputs export --format=native|cog|pngw|kmz` —
  COG via the sanctioned preset path (dtype-chosen), PNG + hand-written
  6-line world file, KMZ raster overlay via KMLSUPEROVERLAY. Conversions
  run on the staged copy after the verified source copy; manifest rows
  carry `format` + `derivedFrom` additively; conversion failures are
  typed per-entry `failed` and the run ends PARTIAL; no-CRS sources refuse
  pngw/kmz typed (cog stays available). Dock export dialog gains the
  driver-gated format combo.
- **STAC Item 发布 (WP C)**: `outputs publish <project> --execution=task-N
  --dest=<dir>` — self-contained static STAC 1.0.0 catalog (relative
  hrefs only, sanitized names, traversal impossible) with bbox/datetime
  from canonical metadata (completedAt fallback disclosed per item) and
  the COG verdict as the data-asset property `sicnu:cog`. Publish
  manifest `sicnu.stac-publish/1`; atomic staged publish; ≤ 500 items.
  ADR 0214; docs in `docs/agent/output-stac-publish.md`.
- **血缘图视图 (WP D)**: the AI Copilot's fourth tab `Lineage`
  (`LineageGraphWidget`, objectName `LineageTab`) renders 输入 → 运行 →
  产物 → 下游运行 for one run (default: most recent) from the governance
  mirror + provenance — 2,000-node ceiling with same-run output folding
  and an honest disclosure; click-through routes through the panel's
  existing seam. Palette-neutral painting (theme-correct by
  construction). Tests: `test_lineage_graph`.
- **知识页/回归**: `scientific_workflow_compiler_11.test.mjs` green on
  master (phase-3's budget excess was fixed upstream; re-verified locally,
  exit 0). Full outputs battery 100% (110+ cases, run twice); MCP/-32001
  resource-missing contract documented against the 2025-06-18 spec.

## [Unreleased] - Notification center / support bundle (zcode/feature-notification-center-and-support-bundle)

GOAL 02: alerts finally have a place to land, and "what happened on this
machine" can be packaged for support in one click.

- **通知中心**: Qt-free `NotificationStore` (`sicnu.notification/1`; id,
  source, severity, title, detail, createdAtMs, acknowledgedAtMs) persisting
  into the workspace governance DB via a dedicated additive
  `sicnu_notification` table (250 ms merge window, 1,000-row rolling cap
  dropping oldest-acknowledged first, memory-only fallback). Docked panel
  `NotificationCenterDialog` (objectName `NotificationCenterDock`) with
  source/severity/unacknowledged filters, acknowledge selected/all,
  clear-acknowledged. Four sources wired: observability thresholds, Data
  Doctor batch verdicts, retention dry-run plans (injectable sink), Task
  Center failed terminal states. Bilingual; `SicnuUi::Tokens` colors only.
- **一键诊断包**: Qt-free `DiagnosticsBundle` (assembly + redaction +
  manifest `sicnu.support-bundle/1`) packing env-doctor, Data Doctor
  summary, Pi/Python/Node receipts, recent `agent.run.metrics`, fault
  registry snapshot, redacted log tails (≤2,000 lines/file) and build
  identity into `sicnu-support-bundle-<ts>.zip` (≤50 MiB, ≤60 s, atomic
  publish; STORE zip writer — no new dependency). Six redaction rules,
  canary-locked by `test_diagnostics_bundle_redaction`. Dock button +
  CLI `doctor bundle --out` (ADR 0211 exit codes: 0 complete, 2 partial
  success with `missing[]`, 3 zip failure, 6 usage, 7 staging).
- **只读告警工具**: `spatial:notifications` (taxonomy `context`/`read`,
  host read-discovery admission) lists the history with
  source/severity/unacknowledged/limit filters for agent-side diagnosis;
  never writes.

## [Unreleased] - Testenv & CI queue governance (zcode/testenv-and-ci-queue-governance-202612)

CI 队列治理与测试环境基础设施：工作流并发收敛、Runtime Package 路径过滤、
只读队列报表、受管 env 幂等预置、抖动家族重复监视与 tier=platform 标签审计。
背景：2026-12-16 只读统计显示近 7 天 500 条 workflow 运行全部滞留 queued。

- **工作流并发收敛**: 三条工作流的 push 分组从 per-SHA 改为
  `<workflow>-<branch>`——新 push 取代仍 pending 的旧运行，进行中的运行
  不腰斩（PR 仍按 PR 号分组并 `cancel-in-progress`）；反转 #1490 的取舍、
  理由与恢复条件记录在 `docs/ci/queue-governance.md`。
- **Runtime Package 路径过滤**: `pi-runtime.yml` 与 `python-runtime.yml`
  仅在输入闭包变化时触发（vendor 锁、prepare/打包脚本、`tools/ci` CMake
  项目、`cmake/{Pi,Python}Runtime.cmake`、打包契约测试、workflow 自身）——
  只改 `src/**` 的 push 不再稀释执行器。
- **`scripts/ci/queue_report.py`**: gh api 只读队列报表（queued/cancelled/
  completed 计数、job 级排队时长下钻采样、运行时长分布、superseded 启发
  式），单次 27s，从不触发或修改任何运行。
- **`scripts/ci/prepare_managed_env.{ps1,sh}`**: 一键幂等预置受管 env root
  （python-runtime 3.12.16 + geospatial wheelhouse、pi-sdk Pi 1.8.0/Node
  24.22.3、pi-product），全部经 freshness-aware `--verify-stage` 复核，
  重复运行输出 `unchanged` 且无网络无重写；供 04 与本地 ctest 消费。
- **`scripts/ci/flake_watch.ps1`**: 抖动家族 N 轮串行 ctest 监视——逐轮
  wall time、ctest 进程树峰值 RSS、首失败原文留档与轮次；`ctest -N` 空
  选择拒绝运行防 vacuous pass。
- **`scripts/ci/audit_labels.py`**: `tier=platform` 四源（注册处、两个
  run_test_tier 驱动、opt-in workflow 默认值）一致性审计，输出 missing/
  dangling/unexercised 缺口；当前 `labeled=5 missing=0`。

## [Unreleased] - Pi SDK 1.10.0 + fixture sync (zcode/pi-sdk-1-10-and-fixture-sync)

- **The vendored in-product Pi SDK is pinned to 1.10.0** (`vendor/pi/`):
  1.9.0/1.9.1 carry no breaking changes and 1.10.0's single breaking change
  (codemode `reachesTools`) is outside the product wrapper surface, which
  keeps codemode excluded (asserted in the breaking-changes suite). The
  AuthContext patch anchors survive 1.10.0 byte-exactly once each — the
  `.d.ts` is byte-identical to 1.8.0 (hashes unchanged), the `.js` gained
  upstream edits so its before/after digests and the reviewable dist patch
  were regenerated; red/green re-proven on 1.10.0 (unpatched closure
  authorizes ambient decoy credentials, patched closure refuses and uses
  the injected resolver). Third-party closure is package-identical to
  1.8.0; the six `pi-*` packages move to 1.10.0 plus transitive
  `pi-telemetry` (MIT, licensed in the receipt).
- **Checkpoint admission table moves one notch**: pinned 1.10.0 restores
  fully, legacy 1.8.0 downgrades to history-only, 1.7.0 and older are
  refused as unsupported (store + runtime constants and expectation tables
  move together, per the in-file contract).
- **#2403 follow-up fixes on master**: staging/receipt/verify chains that
  predate this track missed the centralized `version.mjs` —
  `prepare_pi_product.py` now stages it, `main.mjs` `loadInstallation` and
  `pi_process.cpp` verification admit the five-file wrapper set (previously
  the staged product crashed on startup and five-file receipts were
  rejected), and the four test fixtures that build staged prefixes now
  ship the file.
- **Acceptance fixtures no longer hardcode SDK versions**: the driver reads
  the pinned versions from `pi/product-runtime/version.mjs` and
  `vendor/node/runtime.lock.json` (hard failure on unreadable pins) and
  rejects evidence stamped with a different `pi_version`; the C++ fixture
  gets `SICNU_PI_SDK_VERSION`/`SICNU_PI_NODE_VERSION` injected at configure
  time from the same two sources, derives the lock file name from the
  exactly-one `pi-*-runtime.lock.json` match, and the staged harness reads
  ready-frame versions from the receipt it already loads. The stale
  `pi-1.7.0-runtime.lock.json` reference is gone.
- **External bridge adopts the 1.10.0 pending namespace** (ADR 0122):
  `exp-rs-spatial.ts` declares namespace `exprs` before the `--mcp` server
  spawns — `ready` resolves when the tools register and rejects with the
  reason when the binary is missing or startup fails (optional call keeps
  <=1.9 CLIs on the plain path; the rejection is caught on the extension
  side so it can never surface as an unhandled rejection). `exprs_status`
  reports `pending|resolved|rejected`. Known naming-contract limitation is
  documented: codemode's strict `<namespace>__<tool>` prefix wait does not
  match the bridge's `exprs_<tool>` names (rename lives in `mcp_bridge.ts`,
  owned by the outputs-management track). r42 unit tests drive the real
  1.10.0 loader and the r42 e2e covers resolved and rejected outcomes on
  the real CLI with an isolated agent dir; r41 stays as the frozen 1.8.0
  record.

## [Unreleased] - 12-08 UI/agent audit P2 burn-down + shared result lattice

- **#2319 result lattice**: adoption widened onto the shared header-only algebra
  (`src/verification/result_lattice.h`, ADR 0212): `status_lattice` delegates
  its combine (private copy removed), `agent_loop` VerificationReport rolls up
  through `latticeCombine`, the harness plan binding expresses declared-output
  downgrade as a lattice combine, and the lab grading kernels refuse vacuous
  empty assertion lists with a typed error. Wire spellings unchanged.
  New `tests/test_verification_wave4_lattice.cpp`.
- **P2 burn-down (159-row universe; 10 fixed by track, 125 fixed upstream —
  116 verified earlier + 9 co-landed during the track's rebase, 9 deferred by
  write scope, 15 deferred-followup)**: app/gui —
  saveEdits status interpolates the layer name (UI-03-F02), ribbon sync uses
  the captured command id (UI-10-F03), scatter filter fails closed on shape
  mismatch (UI-16-F04), stac provider applies authcfg first (UI-20-F04),
  vertex-editor radius edit rejects without a midpoint (UI-13-F06), measure
  tool reprojects committed points on destination-CRS change (X-UI-05-F01),
  studio spatial-failure recorded in the report (UI-19-F03), conditional
  studio session persistence (UI-19-F01), index-driven OBIA strategy
  (UI-16-F05), scalable status bar / CRS selector (X-UI-02-F03), palette-aware
  JM matrix (X-UI-02-F04), band-selection refusal across five sites
  (UI-11-F04), stac COG open via RsScanPool (X-UI-04-F01), RPC-mode dest-CRS
  restore (UI-09-F03); agent — preflight derives scene counts from the dates
  array and warns on partial facts (AG-06-F03/X-AG-04-F03), bounded leakage
  audit view (AG-02-F03), failure envelopes preserve partial output in toJson
  and MCP structuredContent (AG-10-F02), workflow runners pass the autonomy
  gate (X-AG-05-F02).
- **Test hygiene**: 6 sleep-then-assert pairs replaced with bounded condition
  waits (`sicnu_test::waitUntil`); 53 documented negative oracles / deadline
  loops remain (sleep_assert_sites 59 → 53, positive pairs 0).
- **ACP path boundary**: single `portable::toLocalPath` helper; the five
  implicit string→fs::path conversions in `mcp_resources.cpp` route through
  it, and the export-seam boundaries in `governance_tools.cpp` /
  `outputs_commands.cpp` name the same helper.
- **Build**: Pi vendor recipe digest + `CMAKE_CONFIGURE_DEPENDS` list moved to
  `cmake/PiRecipe.cmake`; the renamed `pi-1.8.0-runtime.lock.json` is the
  freshness entry again and the live node lock stays listed.

## [Unreleased] - Platform capabilities phase 2 (zcode/feature-platform-capabilities-phase2-202612)

Second pass over the five phase-1 surfaces:批量体检、报告导出、CLI 面、
阈值告警、批量校验、prompts 参数 schema。

- **Data Doctor 批量与导出**: concurrent batch kernel `runBatchConcurrent`
  (≤ 2 workers, input-order results, identical per-file semantics to
  `runBatch`; per-file budget/cancel checkpoints now also reach inside the
  per-band / per-layer sections), report export as `sicnu.doctor-report/1`
  JSON + escaped HTML (`data_doctor_report_render.*`), and a JSON-lines
  repair audit trail (`sicnu.doctor-audit/1`) written when a repair is
  submitted through the Task Center seam.
- **CLI `data-doctor`**: `run <path…> [--timeout]` (concurrency 2, ADR 0211
  exit codes — data-quality verdicts live in the report, exit 0 on a
  completed batch) and `report <in> --format html|json --out <path>`;
  subprocess-tested by `tests/cli_data_doctor.py`
  (`docs/cli/data-doctor.md`).
- **可观测导出与告警**: Qt-free `observability_export.*` (CSV / JSON export,
  most-recent-N with a 10,000-record cap; pure threshold evaluation — pool
  usage ≥ 90%, fault additions ≥ 5 / 60 s by default, configurable under
  `preferences/observability/*`) plus panel export buttons, the
  `observabilityAlertRaised` signal and status-bar notices; the panel's
  no-write source gate is unchanged.
- **STAC 批量 COG 校验**: add-only `validateCogBatch` (≤ 4 concurrent,
  20 s per-asset wall-clock budget → `unreachable` without blocking
  others), whole-page / whole-item actions in the STAC browser with
  progress, cooperative cancel and `cog_batch` JSON export.
- **prompts 参数 schema**: `prompts/list` entries carry per-argument
  `schema` ({"type":"string"} + `x-sicnu-slot-kind`) and
  `descriptionLocale {en, zh}` (authored zh with en fallback);
  `prompts/get` returns the same `arguments[]` projection; the Pi bridge
  tool descriptions name the schema fields.
- **Translations**: 25 new zh_CN messages for the three touched dialogs.

## [Unreleased] - Foundation Hardening (zcode/foundation-hardening-202612, PR #2257)

Swarm P2 burn-down across the agent / processing / operators / app /
geospatial modules, test determinism, a bounded Win/mac test tier, and the
document ledger.

- **Test determinism (#1751)**: new `scripts/test_hygiene/scan_sleep_assert.py`
  scanner (sleep-then-assert sites: 171 → 110 on the tests tree) and 61
  sleep→condition-wait conversions across 14 test files; the five
  negative-wait cases deliberately keep a bounded fixed wait because
  "nothing happens within the window" is the oracle.
- **Bounded platform test tier (#1682)**: `windows-test-tier` (dispatch-only,
  ci.yml) and `macos-test-tier` (platform-tests-optin.yml) build only the
  `tier=platform` targets and run `ctest -L tier=platform`; the label is
  carried by five monolithic alias registrations, so per-case discovery,
  existing lanes and case-name regexes are untouched.
- **Flake diagnostics (#2234)**: `scripts/ci/diagnose_flake.ps1` classifies
  the four catalogued flake families (detached-thread exit crashes,
  plugin-host crash-code flapping, pi-bridge timeout/abort races,
  sleep-then-assert) and `scripts/ci/run_test_tier.{ps1,sh}` drive the
  bounded lanes with the -j2 / ctest -j1 discipline.
- **Swarm P2 dispositions**: 65 items dispositioned (43 fixed with
  red→green regression cases in `tests/test_*_swarm_p2_*.cpp`, 1
  already-fixed, 20 deferred to open PRs / other tracks with reasons) —
  see `.planning/foundation-hardening-202612/PR_BODY.md` for the full table
  and the residual list.
- **Document ledger**: ADR numbering deduplicated (19 groups, 33 renames,
  `docs/adr/README.md` mapping, new top 0211), stale CLAUDE.md note updated,
  `subagents<=N` template note, and the stale root `build.cmd` moved to
  `scripts/legacy/`.

## [Unreleased] - Platform capabilities 2026-12 (track 02: feature-platform-capabilities-202612, PR #2253)

Five product surfaces that already had kernels gained their missing front
doors (GUI / MCP / Pi / gate scripts); no new execution path anywhere:

- **Data Doctor panel** (`src/app/dialogs/data_doctor_dialog.*`, dock
  `DataDoctorDock`): the read-only doctor kernel got a Qt-free batch API
  (`runBatch` in `src/geospatial/doctor/data_doctor_batch.*` — sequential,
  ordered, path-aware cancellation, per-file phase-boundary budget, partial
  reports stay well-formed). The panel runs batches on the sanctioned
  `RsScanPool` with `marshalTo` delivery; repairs route through the Task
  Center seam and are enabled only when the finding's advice names an
  operator this build registered (the doctor's `auto_fixable=false`
  advice-only contract is preserved).
- **MCP recipe prompts** (`src/agent/mcp_server.*`,
  `src/agent/harness/recipe_catalog.*`): `prompts/list` now projects the
  recipe catalog (paged, ≤100/page, typed `-32602` cursor refusals) and
  `prompts/get` renders bounded (≤64 KiB), path-safe, credential-redacted
  messages for `recipe/<id>` names with slot-validated arguments.
  `initialize` advertises the prompts capability. The Pi extension maps the
  surface to `exprs_list_prompts` / `exprs_get_prompt`
  (`pi/test/prompts_bridge.test.mjs`).
- **Runtime observability panel** (`RuntimeObservabilityDock`): read-only
  projection over the GPU plane (NVML inventory), model session pool
  (`poolStats`), `agent.run.metrics` trace events and the fault registry.
  The fault registry gained its missing read-only snapshot
  (`armedFaults()`); the panel polls at 1000 ms only while visible and
  renders 不可用 with the kernel's own reason when a surface is absent.
  A source-scan gate keeps the dialog free of destructive calls.
- **STAC COG badge validation** (`src/geospatial/cog/cog_remote.*`, STAC
  browser dialog): bounded remote range validation per ADR 0139 (typed
  probe + `/vsicurl/` structural pass — no second network stack), rendered
  as a badge column with the honest taxonomy `pass / fail(reason) /
  checking / not-applicable / unreachable`; generation-stamped so newer
  pages or a hidden dialog drop stale landings. ADR 0139's local range
  fixture drives the tests (all five states asserted).
- **Algorithm sidecar full coverage** (`data/processing/algorithm_meta/toolbox/`,
  `scripts/algorithm_meta/{coverage,validate}.py`): the 50 toolbox-manifest
  ids (`gdal_tools:*` / `otb_tools:*` / `qgis_algorithms:*`) now have
  sidecars with fields authored from the provider sources
  (`handcrafted_required` ids carry `"authoring": "handcrafted"`); the two
  Python gates plus `tests/processing/test_algorithm_meta_coverage.cpp` run
  as local gates. The descriptor-generated top-level set is untouched
  (drift test unchanged and green).

Docs: `docs/agent/mcp-prompts.md`, `docs/processing/algorithm-meta.md`,
`docs/ui-architecture.md` Part VII. All new UI strings are bilingual
(zh_CN catalog refreshed through the `sicnu_i18n_update` lupdate
invocation).

## [Unreleased] - Pi SDK 1.7.0 Integration (zcode/pi-sdk-1-7-integration, PR #2256)

- **The vendored in-product Pi SDK is pinned to 1.7.0** (`vendor/pi/`): the
  1.6.0 `undici` 8.12.4 security closure ships with the product network
  stack; 1.7.0's removed telemetry surfaces (`enableInstallTelemetry`,
  `PI_TELEMETRY`) are now zero-reference across wrapper, host, tests and
  packaging. The AuthContext patch was regenerated against the 1.7.0
  published bytes (all anchors unchanged; red/green re-proven: unpatched
  closure authorizes ambient decoy credentials, patched closure refuses).
- **Checkpoint version admission** (`conversation_checkpoint_store`): the
  pinned runtime restores fully; legacy 1.5.2 records load as
  `restoreMode: "history-only"` with `migratedFrom` and are presented
  read-only (no SDK session is initialized — `startSession` call count is
  asserted zero); newer versions refuse as `checkpoint-newer-than-runtime`,
  other versions as `checkpoint-unsupported-version`, and refusals never
  rewrite the stored record. The Node side gains
  `pi/product-runtime/checkpoint_migrate.mjs` (`migrateCheckpoint` with
  `droppedEntries`). Dock restore copy is bilingual-tested (full /
  history-only / version-refused, en + zh_CN).
- **1.7.0 behavior adaptation**: the SDK now embeds the session cwd in
  system-prompt sections; capture scrubs the owned path with the same
  `sicnu-product-owned` token as `header.cwd`. Settings diagnostics are
  drained after assembly and refuse the session instead of running degraded.
- **Linux verification target**: `vendor/node/runtime.lock.json` adds the
  official linux-x64 archive so the same reviewed recipe prepares and
  verifies on Linux build hosts; Windows remains the only shipped target.
- **External bridge on the 1.7.0 CLI** (ADR 0122): e2e with an isolated
  agent directory (`--agent-dir` / `PI_CODING_AGENT_DIR`) against the real
  `surface_mcp_host`, plus `pi/test/r40_c_agent_dir_isolation.test.mjs`;
  `docs/agent/pi-external-bridge.md` records the contract and `pi/README.md`
  documents 1.7.0 loading.

## [Unreleased] - Generated Outputs Management & Download (zcode/outputs-management-download, PR #2255)

Outputs management track (GOAL 05). Five work packages behind the Qt-free
`OutputCatalog` + `output_export` seam:

- **Core seam**: `output_catalog.{h,cpp}` (filter / stable sort / pagination
  <=200) and `output_export.{h,cpp}` (directory + `sicnu.output-manifest/1`
  manifest, per-entry sha256 with a built-in FIPS 180-4 implementation
  cross-checked against Qt's, 2 GiB / 500-file budget refused before any
  write, staged atomic publish, missing entries -> `EXPORT_PARTIAL`,
  cooperative cancel hooks).
- **Agent tools & MCP**: `asset:list_outputs` (read-only) / `asset:export` /
  `asset:discard` (`asset-write` approval class; discard additionally requires
  `confirm:true`; lineage-referenced artifacts refused whole); MCP
  `mcp_resources.{h,cpp}` with `resources/list|read|templates/list`
  (`exp-rs://outputs/{executionId}/{assetId}` + `/recent`, <=8 MiB blobs,
  out-of-scope -32602, missing -32001); Pi bridge prefix + two protocol docs.
- **Dock outputs panel**: `ResultsPanelModel`/`ResultsPanelWidget`
  (`OutputsTab`) — per-run grouping, filters, show-on-map / open folder /
  export download (worker thread + cooperative cancel) / copy path / discard;
  event-driven refresh, no polling; the copilot dock becomes a
  conversation/outputs tab pair with all existing objectNames preserved.
- **CLI outputs**: `list|export|verify|purge --temp [--dry-run]` per ADR 0177
  exit codes; `cli_commands.cpp` grew only the dispatch branches; Python
  subprocess e2e against the real CLI.
- **Retention governance**: `output_retention.{h,cpp}` (committed is never
  auto-deleted, referenced records protected, quota oldest-first, orphan
  marking, temp->archived transition) + `sicnu.retention-record/1` via the
  workspace audit; preferences page with three keys (default 7 days, quota
  0=off). No startup auto-cleanup anywhere.

## [Unreleased] - Pi P4/P5 Acceptance & Default Backend Evidence (zcode/pi-p4-p5-acceptance-default, PR #2254)

- **P4 acceptance driver** (`scripts/pi_p4_acceptance.py` + env-gated
  TEST_CASE in `tests/test_python_agent_gui_delivery.cpp`): staged host-Node
  prefix drives the in-product Pi backend with the real product protocol
  modules through bilingual (en / zh_CN) NDVI delivery; oracles assert the
  4x3 pixel grid, EPSG:32648, GeoTIFF, assetId, lineage, approval gate,
  result-card map load and non-replay restore, plus full
  `agent.run.metrics` recording. Gated by `SICNU_PI_P4_ACCEPTANCE=1` so the
  regular suite skips without counting a failure.
- **P5 release probe** (`scripts/pi_p5_release_probe.ps1`): Release build ->
  staged application -> relocated install -> path-isolated subprocess probes
  -> offscreen cold start -> four-combination delivery with redacted console
  capture, `probe-report.json` and screenshots; exit codes 0/1/2/3.
- **Default backend evidence**: the Native default stays (the acceptance
  matrix's offline-relocated row was not-executed on the Linux authoring
  host); `tests/test_agent_backend_default` pins the documented default and
  the explicit pi/native reachability so a future flip is one commit.

## [Unreleased] - Swarm P2 Sweep Wave 1 (issues-sweep-20261206, PR #2261; waves 2-3 open as #2262/#2263/#2264)

- `track/issues-*` dispositioned the swarm-review P2 backlog clusters
  (W1-01..W1-18 etc.) across app / dataset / experiment / geospatial /
  scripts surfaces, each with its JSONL ledger under
  `.planning/issues-sweep-20261206/ledgers/`; #2261 merged wave 1 and the
  stacked open PRs carry the remaining waves.

## [Unreleased] - Agent Execution Reliability 9.0 (hardening/r9-agent-execution-reliability)

Direction-B hardening of the agent/execution runtime, plugin SDK and isolated
Python worker. Six work packages, each closed with a failing reproduction first
and a regression case after:

- **IPC event-sink replay no longer self-deadlocks** (`src/sdk/exprs/ipc_channel.cpp`):
  `setEventSink` replayed its queued events while holding the channel state lock,
  so a sink that re-entered any channel API (`close()`, `protocolFailure()`,
  `request()`) deadlocked the non-recursive mutex. The replay now runs outside
  the lock behind an explicit `EventDeliveryPhase` gate, and the reader parks
  newer events until the drain ends — the `worker.hello`-first ordering
  (#1449) is preserved by the phase, not by the lock.
- **Windows external-process program resolution is single-sourced**
  (`src/sdk/exprs/external_process.cpp`): the pre-spawn probe and the spawn now
  share one resolver, so a rooted `argv[0]` such as `/tools/worker.exe` can no
  longer be validated against one path and executed from another. Bare names
  now follow `%PATHEXT%` order for the directly-executable extensions, and a
  `.cmd`/`.bat`-only hit is refused with a typed diagnostic naming the shim
  instead of the misleading "not found in PATH" (this spawn contract never
  invokes a shell). **Behavior change to note**: with the default
  `.COM;.EXE;…` PATHEXT, a directory holding both `foo.com` and `foo.exe`
  resolves to `foo.com` — the same order `CreateProcessW` itself applies.
- **Plugin record snapshots are caller-owned and bounded**
  (`src/sdk/exprs/plugin_registry.cpp`): `record()` retained one registry-owned
  copy per call with no eviction, which grew without bound for any polling
  caller. It now returns a `shared_ptr` the caller owns; the registry retains
  nothing, and the #943 guarantee (the snapshot survives a `refresh()`) still
  holds.
- **Same-key model loads coalesce** (`src/operators/runtime/model_runtime.cpp`):
  the factory load runs outside the registry lock, so two concurrent acquires of
  the same model each took a VRAM admission — the second was falsely refused
  ("device unavailable") while the identical session was loading — and each paid
  its own weight parse. An in-flight table now makes later same-key acquires
  ride the loader's outcome: one ticket, one load, failures broadcast typed.
- **TaskCenter's catalog seam is guarded** (`src/processing/framework/task_center.cpp`):
  a host that destroyed its `DataManager` without `shutdown()`/`setCatalog(nullptr)`
  left a dangling pointer. The seam is now a `QPointer` plus a `destroyed()`
  guard held as a connection handle, so `shutdown()` severs it too — a stale
  catalog dying after `shutdown()` + `setCatalog(B)` can no longer clear B's seam.
- **Python worker pool hand-out is atomic and bounded**
  (`src/python/isolated/python_worker_process_pool.cpp`): `acquireWorker`'s
  check-then-mark was unsynchronized (two callers could leave with one node) and
  its wait was a fixed ~1 s spin; it now marks under a node mutex and waits for
  the caller's own budget. The plugin adapter's nested poll event loop is gone.
- Known pre-existing (not from this change, reproduced on master at the same
  rate): `test_execution_plane_9 [ep9][observability]`'s `runLocks held: 0`
  assertion flakes because `WorkflowRunCoordinator` releases the run lock on a
  worker thread with no happens-before against `drainPersists()`.

## [RS14-09 Scientific Task Planner Recovery] - completion/scientific-planner-recovery

- **Goal → explainable ScientificPlan decision layer restored** (PR #1193's
  implementation never landed; only its phase 0-2 planning docs merged). New
  Qt-free leaf `src/planner` (`sicnu_planner`, links `sicnu_contracts` +
  jsoncpp only): versioned fail-closed `scientific_goal/1.0`,
  `planning_context/1.0`, `scientific_plan/1.0` documents with canonical
  key-sorted JSON and SHA-256/16 content fingerprints (plan_id excluded).
- **Deterministic baseline planner** (`planScientificWork`): staged spine per
  goal kind (import → grid-alignment gate → numeric-domain calibration gate →
  analyze → verify → publish) with contracts-verified operator bridges; every
  unmet need is a typed open question (insufficient_data / ambiguity /
  decision_required) — no silent fallbacks; every lawful analysis variant
  becomes a ranked candidate with alternatives (why/whyNot + candidateIndex).
- **Constraints/budgets**: forbidden operators, required determinism and
  family allowlists narrow candidates while a lawful sibling exists; step/RAM/
  cost-class budget overruns add `resource_over_budget` risks + blocking
  decisions while keeping the plan fully visible.
- **Untrusted proposal seam**: deterministic validator over external
  `scientific_plan/1.0` documents with a closed sorted `planner:proposal_*`
  rejection-code vocabulary; accepted proposals re-mint identity from content.
- **Projections**: teaching views (honest hidden-answer masking of
  student-decision parameters in teaching+guided/minimal only; explanation
  view with per-step rationale, transition whys, thinking questions) and a
  workflow_ir 1.0-shaped projection with an explicit, fully covering
  contracts→artifact_facts domain map (honest "unknown" degradations carry
  warnings). Planning-only: never executes operators, never opens datasets.
- **Provider seam**: all capability facts enter via injected
  `CapabilityProvider` and are cross-checked against the linked contracts
  registry (single truth source); 4 offline golden scenarios with
  update-by-env-var discipline; drift tests pin the asset-lifecycle, domain
  and intent mirrors against their authorities.

## [Cartography Production 11.0] - zcode/cartography-production-11

- **Governed production chain**: `cartography:produce` (agent tool +
  RSOperator + GUI produce button) orchestrates upgrade → validate →
  compose → bounded repair → export → manifest over the SAME engine free
  functions; typed refusal codes; atomic publish with full rollback on
  failure/cancel; cooperative cancel per stage and per atlas page.
- **Export manifests**: `<base>.<format>.manifest.json` sidecar written
  atomically next to every delivery — per-page sha256/bytes, compose-time
  structural digest, template/component/binding provenance, and an honest
  (digest-excluded) environment block. `readExportManifest` re-verifies a
  delivery from disk alone.
- **Atlas delivery**: `exportMapAtlas` iterates `QgsLayoutAtlas` features —
  per-feature pages named by the filename expression (sanitized), coverage
  extents and feature ids recorded per page, 512-page runaway guard,
  cancellable at page boundaries; closes the previously unbacked
  atlas-guide export claim. png-only; pdf/svg atlas layouts stay static
  all-pages exports (manifest mode "single").
- **Series planner** (`planSeries`): single-page template + table/vector
  series definition → multi-page MapSpec v6 with per-page `variables`,
  `series_row` provenance, per-page extents, `{{name}}`/`{{page_number}}`
  token substitution, optional index page; id-clone/remap for pages >= 1;
  10-page materialized cap directs larger products to the atlas path.
- **MapSpec v6**: `pages[].variables` / `series_row` / `crs` and the
  "index" page role (strict superset; `upgradeMapSpec` bumps idempotently).
- **Template governance**: `descriptor_version` + idempotent v1→v2 load
  migration (required_furniture derived from slot roles); `deprecated` /
  `replaced_by` lifecycle stamped into drafts; `required_furniture`
  contract enforced by preflight `MAP_REQUIRED_FURNITURE_MISSING` with
  repair routed into the add_* furniture fixes.
- **New preflight rules (append-only)**: `MAP_TINY_FONT_PRINT` (7pt floor
  at declared print dpi >= 300), `MAP_ALIGNMENT_DEVIATION` (near-column x
  drift), `MAP_WHITESPACE_IMBALANCE` (one-sided margins) — each with a
  bounded, ledger-logged repair.
- **Map-anchored annotations**: `annotations[]` may declare `map_ref` +
  `anchor` ([x,y] map coordinates) and a styled leader line compiles to
  the projected page point (locator-connector geometry contract).
- **Production render-hazard guard**: `UNSAFE_LEGEND_AUTO_UPDATE` refuses a
  delivery whose DECLARED auto-update legend mirrors an empty layer set
  (this QGIS build loops forever in `QgsLayoutItemLegend::paint` for that
  configuration); fires before repair so the refusal names the author's
  declaration.
- **Async cartography GUI**: the CartographyDock submits every action as a
  TaskCenter job (registry dispatch identical to workflow nodes) with
  progress mirroring, busy gating and a Stop action; new "produce" button
  runs the full production chain.

All notable changes to the `exp-rs` project will be documented in this file.

## [Unreleased] - Execution Runtime Convergence 11.0 (zcode/execution-runtime-convergence-11)

- **Authority convergence (WP-A)**: ChunkPipeline consumer-abort is now
  fail-closed (`ChunkConsumerAborted`, a `ChunkCancelled` subtype) instead of
  a silent success return; the fused chain's dead cancel flag is wired
  through the new `ChunkCancelBridge` (flag AND callback contexts) with the
  chunk family translated onto typed `RSOperatorError` codes; a source-scan
  architecture gate (`test_execution_authority_11`) freezes every
  scheduler-forming construct (std::thread/jthread, QThreadPool,
  QtConcurrent::, std::async, QThread::create, pthread_create, CreateThread)
  to an audited 36-file allowlist — a second scheduler now fails tests.
- **Unified TileRun contract (WP-B)**: `runtime/chunk/tile_run_contract.h` —
  operator-independent chunk invocation identity (operator + input +
  partition digest over tagged canonical fields, independent FNV-1a oracle
  vectors), O(1) `tileSpecAt`, determinism grade, cancellation source, and
  the error-envelope bridge `operators/framework/chunk_error_bridge.h`
  (Cancelled / CorruptArtifactData 2005 / ResourceBudgetExceeded 4103 /
  ComputationError).
- **Crash-safe resume (WP-C)**: `runtime/chunk/resumable_tile_run.h` —
  append-only commit journal + TileCheckpoint + run-level PUBLISHED marker;
  committed tiles replay from digest-verified disk state (zero kernel
  re-runs), torn journal tails truncate, mid-file corruption fails closed,
  corrupt tiles self-heal, identity drift wipes stale state; verified
  against REAL child-process hard kills (exit 70) with byte-equal output and
  exactly-once publication.
- **Resource governance (WP-D)**: memory planner is now a true upper bound
  (in-hand term (2S+2)·I incl. the stage input/output overlap — randomized
  occupancy-simulation oracle); `runtime/exec/execution_governor.h` unifies
  RAM admission + budgeted scratch leases + write-in-flight backpressure
  with leak detection emitting the first production `exp.diag.v1` report.
- **Worker lease & poison (WP-E)**: `runtime/worker/worker_lease.h`
  (injectable-clock policy): job-held silence past TTL expires (enforced in
  the pool's read loop), consecutive operator failures quarantine a worker
  (never reused; idle-scan recycle), bounded takeover ladder; the pool keeps
  its fail-loud no-auto-retry contract.
- **Per-chunk observability (WP-F)**: ChunkPipeline/ResumableTileRun emit
  the previously-dead telemetry vocabulary — queue-wait / chunk-progress /
  stage-duration spans sampled at tiles/rate+O(1), exact `tiles_processed`
  / cache-hit counters, `RunResumed` events.
- **Adoption kit (WP-G)**: `operators/framework/chunked_run.h` — one call
  gives an operator bounded memory, cancellation, progress, typed errors,
  crash-safe resume and exactly-once publication (Resumable & Pipeline
  modes, byte-equal contract); synthetic reference adopter + guide
  (docs/execution/ADOPTION_GUIDE.md).
- **Scale & fault matrix (WP-H)**: 10^6-logical-tile arithmetic (no
  materialization), seeded cancel storms, intermittent crash-resets to
  exactly-once completion, opt-in 100k-tile journal round-trip
  (SICNU_SCALE_11=1).
## [Unreleased] - Chinese EO Product Physics & Import Platform 11.0 (zcode/cn-eo-product-physics-11)

- **Sensor registry schema 2.0 (ADR 0159)**: strict per-field validation for
  `data/products/sensor_profiles/*.json` — required identity fields, closed
  modality/ADR-0065-role vocabularies, finite positive physical quantities,
  case-insensitive band-id uniqueness, wavelength-agreement rule
  (`wavelength_nm` pinned to the declared spectral range: published centre
  when present, range midpoint otherwise), hyperspectral `band_axis` block
  (extent + ordering + bad-band ids; bands are always written out, never
  generated). v1 files stay readable under their historical rules.
  Registry-wide `validateSensorProfiles()` reports dangling pan/ms links,
  duplicate keys and per-entry violations; `tests/test_sensor_schema.cpp`
  pins the committed registry to zero findings (drift gate). Field contract:
  `docs/products/SENSOR_SCHEMA.md`.
- **New CN product families (ADR 0159)**: GF-3 SAR (`gaofen3_sar_product`,
  declared-metadata level: identity/mode/HH-HV-VH-VV polarizations/orbit/
  level/incidence; unknown polarization tokens reported, unknown generations
  refused; SAR stamps `SICNU_POLARIZATIONS`/`SICNU_ORBIT_DIRECTION`; no σ⁰
  kernel claimed), GF-4 PMI (`gaofen4_product`, pan/MS via the registry
  pan_variant link), GF-5 AHSI (`gaofen5_product`, 330-band axis aggregated
  into one measurement asset; per-band wavelengths transported from declared
  metadata only — never fabricated), ZY-1 02B CCD/HR, 02D/02E PMS/AHSI
  (166-band axis) and CBERS-4 MUX/WFI/PAN10 via a third, separate INPE
  sidecar generation (`cbers_inpe_metadata`) with typed unknown-root refusal.
  Refusals for the remaining payloads stay concrete (GF-4 infrared, GF-5
  VIMS/GMI/EMI/SATS, ZY-1 IRS, other CBERS missions/cameras).
- **ImportPlan dry run (ADR 0159)**: `dryRunCnProductImport` — read-only
  plan plus constituent graph (sidecar/image/RPC/PMS sibling) with
  byte sizes and sha256 checksums; files above the declared per-file budget
  get an explicitly labelled prefix digest. Surfaces: CLI
  `data product plan [--hash-budget N]`, agent tool `io:product_plan`, and a
  CN preflight summary in the product import dialog.
- **Zero-half-product cancellation**: a cancel raised through the stack
  progress bridge now removes the partial output before the typed
  `Cancelled` error propagates (previously the exception unwound past the
  stack's IO-failure cleanup and left a half-stacked GeoTIFF); a failed
  metadata stamp likewise removes the unstamped output. Covered by
  `tests/test_product_import_plan11.cpp` together with read-only-source and
  Chinese-path end-to-end cases.
- **Fixture corpus**: `tests/fixtures/cn_products/` — legal, corrupt,
  missing-identity and multi-generation sidecar XMLs with hand-written
  golden metadata and a manifest drift gate
  (`tests/test_cn_product_fixtures.cpp`); TIFFs are synthesized at runtime,
  no real imagery is committed.
## [Unreleased] - QGIS Editing, Annotation & ROI Platform 11.0 (zcode/qgis-editing-annotation-11)

- **Editing session authority (A)**: `RsEditSession` (`src/app/editing/`) — aggregated
  per-layer edit facts (editing/modified/locked/undo-redo depth/feature & selection
  counts, O(1) incremental `featureCount`), undo/redo delegation, commit/rollback that
  **reports** failures instead of discarding `commitChanges()`'s result, session locks
  that never block save paths, and project-removal-safe lifecycle (`layerWillBeRemoved`
  drops tracking before the layer dies).
- **Sample brush & erase tools (B)**: `RsSampleBrushTool` / `RsSampleEraseTool` —
  disc-stamp painting on polygon sample layers; one stroke = one edit command (single
  undo step); stamps coalesce beyond a bounded cap; radius in layer CRS units; erase is
  whole-feature; refusal contract for locked/uneditable/unattached targets.
- **Annotation surface (B)**: `RsAnnotationController` — first app-level consumer of the
  vendored annotation toolset: project-owned single `QgsAnnotationLayer` (reused on
  reopen), programmatic point-text/marker items, interactive create/modify/select tools.
- **Snapping & validity (C)**: `RsSnappingController` (single writer of the canvas
  `QgsSnappingUtils` config: vertex/segment, tolerance, units, intersection snapping) and
  `RsGeometryValidity` (structured issue report + `makeValid` **preview**; repairs are
  never applied implicitly).
- **ROI ↔ raster semantics (D)**: `RsRoiSemantics` — fail-closed ROI→raster CRS
  transform, windowed center-of-pixel footprint via `RsPixelRasterizer`, NoData-aware
  `pixelCount`/`validPixelCount`, cancelable per-band stats previews with a fail-closed
  pixel budget, edit-command-wrapped class-label write-back.
- **Large-editing index (E)**: `RsEditIndex` — `QgsSpatialIndex` bulk-build (bounded,
  cancelable, env-overridable cap) kept consistent incrementally across
  add/delete/geometry-change (incl. undo), `intersects/nearest/bounds/selectionBounds`
  queries with no layer scans and no UI rebuilds.
- **Agent facts surface (F)**: read-only `editing:state` spatial tool (catalog group
  `editing`) exposing session/snapping facts through `SpatialToolRegistry` and the
  `SpatialToolProvider`; no agent write path exists by design.
- **Atomic persistence (G)**: `RsEditPersistence` — GeoJSON/GPKG export via
  `QgsVectorFileWriter` into a temp file atomically renamed over the target, failure-path
  temp cleanup, suffix-based driver selection (refuses unknown formats), and
  `commitReported` per-layer error collection.
- **Interaction tests (H)**: offscreen Catch2 suites `test_edit_session`,
  `test_edit_snapping`, `test_edit_validity`, `test_edit_sample_tools`,
  `test_edit_annotation`, `test_edit_roi_semantics`, `test_edit_index` (100k-feature
  logical scale vs brute-force oracles), `test_edit_agent_state`,
  `test_edit_persistence`, and the composed `test_editing_e2e`.
## [Unreleased] - Temporal Intelligence 11.0 (zcode/temporal-intelligence-11)

- **Seasonal-component break attribution**: new `rs:temporal_seasonal_breaks` operator and
  `temporal_selection` kernel — after the shared joint harmonic+trend segmentation, every
  break is attributed with nested weighted-LS F tests: did the seasonal basis (harmonic
  sin/cos amplitude/phase) change beyond the trend change? Per-break kind
  (none/trend/seasonal/both/untestable), seasonal shift norm, harmonic-1 amplitude/phase
  change, F statistic and p-value (closes the ADR 0148 seasonal-attribution debt; honest
  naming: BFAST-inspired, not full BFAST/CCDC).
- **Bounded per-segment model selection**: new `rs:temporal_model_select` operator —
  {harmonic order} × {break budget} candidate grid scored by AICc / BIC / deterministic
  contiguous-block CV with parsimony tie-breaking; per-pixel selected order/budget/params/
  score bands plus selection histograms; degenerate pixels report a NaN refusal
  (closes the ADR 0148 model-selection debt).
- **Uncertainty & confidence**: new `temporal_uncertainty` kernel — analytic weighted-LS
  coefficient CIs (diag((XᵀWX)⁻¹)·σ̂², normal quantile) and a seeded deterministic residual
  bootstrap (fixed design, observed-time support only, bounded resamples, ≥60% success
  floor) exposed as opt-in `compute_ci` bands on `rs:temporal_seasonal_breaks`; quality
  weights propagate through the weighted fits.
- **Phenology 2.0**: new `rs:temporal_phenology_multi` operator — automatic cycle
  candidates from the pixel's own seasonal climatology (bounded peaks, min-span merge),
  wrapped windows assigned to the HARVEST year, per-window quality flags
  {sampleCount, coverage, gapFraction, amplitudeRatio} with refusal semantics (no
  low-sample guessing), median-of-seasons day bands and a cropping-system cycle count.
- **Break attribution exposed in the Time Series Analysis dialog** (three new algorithms
  with parameter pages) and full capability knowledge sync (agent capabilities JSON,
  capability catalog sidecars, family map, `docs/processing/temporal.md` rows).
- **Deterministic synthetic corpus** (`tests/temporal_corpus.h`): closed-form scenario
  builders (trend/seasonal/both breaks, double season, winter cross-year, missing, spikes,
  no-change negative controls) with independent-oracle tests for the new kernels
  (attribution separation, selection determinism/tie rules, CI coverage, refusal codes).
## [Unreleased] - Multimodal Registration 11.0 (zcode/multimodal-registration-11)

- **Cross-modal matching (`sicnu::registration::MultimodalMatcher`)**: deterministic FFT
  phase correlation + normalized mutual information / NCC metrics, NaN-aware [1,2,1]/4
  pyramid with coarse-to-fine offset propagation, per-window metric fallback, RANSAC
  consensus, full-extent coverage gating (clustered matches cannot rate high), and explicit
  refusal semantics (`too_few_matches`, `flat_region`, `low_peak_snr`, `insufficient_coverage`,
  `low_consensus`, `cancelled`, `cap_exhausted`).
- **Evidence-driven model selection (`ModelSelector`)**: Translation→Similarity→Affine→
  Projective→Poly2→Poly3→TPS ladder adopted only on ≥10% k-fold held-out RMSE improvement
  with the κ gate; full per-candidate evidence table returned.
- **RPC bias refinement (`RpcBiasModel`)**: robust median constant or 6-parameter affine
  ground bias, promoted on held-out evidence (≥6 samples), plus height-sensitivity
  statistics; preserves ADR 0057 semantics (GDAL RPC coefficients untouched).
- **Stack registration (`StackRegistrator`)**: global translation least squares over a
  weighted pair graph (≤256 scenes), reference suggestion, disconnected-scene reporting,
  loop-closure drift via post-adjustment edge residuals.
- **Quality products (`RegistrationQuality`)**: empirical CE90 (degraded flag below 20
  samples, Rayleigh reference alongside), residual vector field, per-point local confidence
  capped by coverage, `exp_rs_registration_quality/1` atomic JSON sidecar.
- **Operators**: `rs:register_images` (match→fit→warp→GeoTIFF+report; refusal writes
  nothing) and `rs:stack_register` (adjustment + `exp_rs_stack_registration/1` sidecar).
- **Agent surface**: the D14 `spatial:geometric_registration` tool is finally registered in
  `SpatialToolRegistry` (via `GeometricSpatialTool`) with three new actions —
  `multimodal_register`, `select_model`, `stack_register`.
- **#1005 (fail-closed georef picks)**: `QgsGeorefShellWindow::mapPickToLayerCrs` returns
  `std::optional<QgsPointXY>`; invalid/throwing CRS transforms refuse the GCP pick instead
  of silently storing canvas coordinates.
- **Docs**: `docs/processing/geometric-registration.md`, ADR 0160.
## [Geospatial I/O, COG & Interchange 11.0] - 2026-09-16

- **Finalize manifests** (`io/finalize_manifest`): streamed SHA-256 digest +
  provenance sidecar published inside the atomic group transaction;
  `io:verify_dataset` recomputes digest/shape and fails closed on tampering
  or missing manifests (legacy tolerance reported, never green-washed).
- **Staging ledger** (`io/stage_ledger`): dataset-level resume seam — journal,
  attach-existing trust boundary (driver/shape vs declaration), finalize or
  discard, and an explicit-opt-in orphan sweep with redacted display paths.
- **Explicit COG options** (`io/cog_options`): blocksize / overview policy /
  deterministic mode (NUM_THREADS=1 + pinned DEFLATE level; byte-identical
  within one GDAL/libtiff build) merged with REPLACE semantics — the COG
  driver's first-match-wins lookup makes appended `-co` overrides dead
  letters; every key's provenance explained in the result `cog_plan`.
  `docs/io/cog-guide.md` OVERVIEWS drift corrected (ALL → AUTO).
- **Capability-gated vector interchange** (`io/vector_interchange`):
  `io:convert_format` routes by `DCAP_VECTOR`+`DCAP_CREATE` instead of a
  hard-coded name list; declared-but-unwritable vector drivers get typed
  refusals.
- **Subdataset inventory** (`io:subdatasets`): bounded, redacted, classified
  HDF/NetCDF/VRT inventory with selection projection into the canonical
  metadata model.
- **Metadata write-back** (`io:metadata_patch`): whitelist-validated patches
  (scale/offset/unit/nodata/role/wavelength/fwhm/color + SICNU_* stamps),
  validate-then-apply, update-capability gate, fresh read-only back-check,
  finalize-manifest refresh with patch history.
- **Boundary path guards** (`io/param_guard`): operator paths classified via
  ResourceUri; remote writes and read-only projection targets refused;
  missing target directories refused; redacted error surfaces.
- **io:clip fix (#1001)**: `srcCrsOverride` is a source declaration again
  (reaches the warp as `-s_srs`); an override on an input that already
  carries a CRS is refused instead of silently re-tagging pixels.
## [Radiometric Physics 11.0] - 2026-09-15 (zcode/radiometric-physics-11)

- **Solar-earth geometry (`SolarGeometry`)**: sun zenith/elevation/azimuth, declination,
  equation of time, earth-sun distance and the inverse-square `E₀` factor from acquisition
  date/UTC time/scene centre (Spencer 1971 / NOAA closed forms, no refraction), with
  fail-closed input validation. New `rs:solar_geometry` operator stamps
  `SICNU_SUN_*` / `SICNU_EARTH_SUN_*` dataset metadata for downstream calibration.
- **Transition authority (`RadiometricTransition`)**: lawful-conversion planning over the
  ADR 0114 `SICNU_RADIOMETRIC_STATE` vocabulary — the DN→radiance→TOA→surface DAG plus the
  thermal branch, each edge bound to its required inputs (MTL coefficients, real sun
  elevation, ESUN, K1/K2, atmospheric provider) with stable missing-input tokens and a
  versioned `exp_rs_radiometric_provenance/1` record. Inversions and unit-jumping shortcuts
  refuse.
- **Atmospheric provider seam (`AtmosphericProvider`)**: registry + provider interface with
  declarative auxiliary-input requirements; built-in `dos1`/`dos2`/`quac` adapters over the
  house kernels; unregistered provider ids are typed refusals naming the alternatives, never
  silent fallbacks. (LUT/6S-class providers plug in without platform changes.)
- **BRDF normalization (`BrdfNormalization`)**: Ross-Thick + Li-Sparse-Reciprocal kernels,
  anisotropy-factor normalization to nadir reference geometry with per-band caller-provided
  weights, plus the empirical two-date c-factor pair leveling with explicit validity
  conditions. New streaming `rs:brdf_normalization` operator (kernel-driven) requires sun/view
  angles from parameters or `SICNU_*` metadata; the output keeps the input radiometric state.
- **Radiometric QA flags (`RadiometricQa`)**: frozen uint16 flag vocabulary (saturation,
  negative, over-range, non-finite, cloud/shadow/snow propagation, QA_RADSAT bits, invalid
  angles), union-only propagation, per-band summaries, and linear gain/bias uncertainty
  propagation. New streaming `rs:radiometric_qa` operator writes uint16 flag bands with
  schema `exp_rs_radiometric_qa_flags/1`.
- **Tests**: five new Catch2 executables (`test_solar_geometry`, `test_radiometric_transition`,
  `test_atmospheric_provider`, `test_brdf_normalization`, `test_radiometric_qa`) with
  independent closed-form oracles and negative/failure coverage. Domain doc:
  `docs/processing/radiometric-physics-11.md`.
## [Unreleased] - Context Help, Diagnostics & UX Guidance 11.0 (zcode/context-help-diagnostics-11)

- **Command census closed (A)**: the 10 registered commands without help
  knowledge (`cartography.compose/export/preflight/repair`,
  `workbench.cartography/visualAnalytics/operatorCatalog/classifyStudio/georefDual/ir2Pipeline`)
  gained curated pages; `test_help_coverage` now extracts the command
  vocabulary through the shared `contracts/CommandRefScanner` (one oracle
  with `test_command_contract_9`) instead of a stale private prefix
  whitelist that was blind to `workflow.*`/`cartography.*`.
- **Diagnostics census closed (D)**: 12 harness codes without curated pages
  (`IO_ERROR`, `COMPLEX_BANDS_REQUIRED`, `ACQUISITION_DATES_MISSING`,
  `DATES_NOT_ASCENDING`, `UNWRAP_PROVIDER_UNAVAILABLE`, and the 7 ADR-0149
  compiler codes) gained pages authored against `retryClassForCode` truth;
  the census oracle now unions the runtime `allErrorCodes()` table with the
  scanned constants; unknown `retry` values in diagnostics.json fail the
  load (fail-closed) instead of silently degrading to Derived; the invalid
  `"retryable"` value on `runtime_provider_failed` was corrected to
  `manual`.
- **Glossary resource partition**: the RS glossary moved from
  `:/help/terms/…` to its own `:/terms/…` prefix — `HelpContentStore` loads
  every JSON under `:/help` as a knowledge page and reported 307
  "invalid id ''" content errors on master (`test_help_core` was red).
- **Availability facts from the enabled-state truth (C)**:
  `ContextRules::requirementFacts` is the single derivation behind
  `unavailabilityReason()` and the structured facts (stable machine reason
  codes like `raster.selected`); the hand-maintained 24-row adapter table —
  which silently reported `workbench.obia` as available — is gone.
- **Contextual guidance resolver (B)**: `ContextualHelpResolver`
  (`src/app/help`, pure) composes detail topic + short tip + machine-readable
  disabled reason + next step per (snapshot, focus command).
- **GUI error diagnostics wiring (D)**: workflow run failures carrying a
  curated machine code link to the diagnostic page (`helpId` property on the
  failed panel → F1 opens it) via the new `ErrorDiagnosticsBridge`
  (registry-driven code detection, no string guessing).
- **Accessibility channels (F)**: disabled reasons surface on the status
  tip, `disabledReason`/`disabledReasonCode` action properties, and ribbon
  buttons' accessible description — the tooltip is no longer the only
  carrier.
- **i18n pipeline (E)**: `SicnuDialogHelp` (118 messages) fully translated
  into `sicnu_zh_CN.ts`, completing #983; NOOP-context↔ts drift gates +
  placeholder-parity checks added to `test_i18n`.
- **Generated reference zero-diff gate (G)**: the committed
  `docs/generated/help/*.md` pages are byte-compared against regeneration in
  `test_help_coverage` (opt-in `SICNU_REGEN_HELP_DOCS=1` rewrite); the gate
  exposed and the regen fixed a ~2k-line silent drift across all five pages.
- **UX guidance corpus (H)**: `test_ux_guidance_corpus` pins the guidance
  contract over canonical scenarios (known/unknown error codes, disabled
  commands, empty workspace, missing model) incl. secret-shape scans.
## [Unreleased] - Deployment / Offline Packaging 11.0 (deployment-packaging-11)

- **Canonical bundle verifier** (`scripts/verify_bundle_manifest.py`): single
  verify authority for the offline bundle (dev host, tests, and the shipped
  in-bundle copy); accepts `sicnu.offline_bundle/1` and `/2`, refuses newer
  majors with a typed exit-2 refusal naming the supported versions, flags
  escaping symlinks, and validates the `/2` declared-provenance sections.
- **Manifest schema `/2`** (additive; `/1` stays valid): optional
  `components` (resolved Qt/GDAL/PROJ/GEOS/QGIS/python versions with
  declared source), `build_options` (allowlisted configure options from the
  build tree's CMakeCache), `compat` (`min_reader_schema`, `bundle_kind`);
  `required` gains the in-bundle Linux verifier (`VERIFY.sh`,
  `tools/verify_bundle_manifest.py`).
- **In-bundle Linux integrity** (`packaging/bundle/VERIFY.sh`): the target
  machine verifies the bundle with the same canonical rules as the builder,
  without repo access — previously a Windows-only capability.
- **Manifest conformance gate** (`tests/fixtures/bundle_manifest/
  conformance.py`, ctest `bundle_manifest_conformance`): independently
  synthesized golden bundles (valid /1 and /2, tamper, missing, extra,
  unsafe path, empty required prefix, ceiling breach, future major,
  min_reader_schema, symlink escape) driven from another cwd; PowerShell
  twin lane executes where pwsh exists.
- **First-run environment self-check** (`sicnu_geo_rs_cli env-doctor`,
  `docs/deployment/env-doctor.md`): report-only probes for GDAL
  version/required drivers, proj.db candidate scan + operational EPSG:4326
  roundtrip, runtime data resolution, temp writability, Chinese-path
  roundtrip, offline-gate state, Qt version/platform plugins, SSL runtime
  availability; `exp.env.report.v1` envelope with exit contract
  0 healthy / 2 degraded-broken; findings map to 12 new curated
  `diagnostic.env.*` help entries.
- **Windows offline**: `build_offline_bundle.cmd --check-runtime` runs the
  bundled CLI's env-doctor fail-closed before shipping; the manifest writer
  collects component versions from shipped DLL version resources
  (`-ComponentsFromBin`); `VERIFY.ps1` accepts /1+/2, refuses newer majors,
  and gains `-Runtime`; `scripts/windows/_env.cmd` replaces a
  hardwired user-profile `vcpkg_installed` default with a
  `SICNU_WORKSPACES`-relative fallback plus a loud warning.
- **AppImage reproducibility**: linuxdeploy + Qt plugin pinned to
  `1-alpha-20240109` with SHA256 verification via
  `packaging/appimage_toolchain.sh` (fail-closed while hashes are
  `PENDING` in `packaging/appimage-tool-checksums.txt`; `--tools-dir`
  pre-provisioning verified against the same file); full dereferenced PROJ
  share instead of proj.db only; AppDir payload gets a verified /2 manifest
  (bundle_kind `appimage-payload`); build parallelism envelope-compliant.
- **Dependency inventory** (`scripts/report_bundle_dependencies.py`):
  stdlib ELF parser writes `dependencies.json` (shipped / host /
  unresolved closure per shipped binary) into the bundle before the
  manifest hashes it; Windows twin via dumpbin-optional PowerShell.
- **Clean-machine simulation** (`scripts/cleanroom/cleanroom_smoke.sh`):
  env-starve mode (`env -i`, no proxy vars, bundle-only PATH, shipped
  verifier + env-doctor) and container mode (docker/podman, `--network=none`).
- **Migration guidance** (`docs/deployment/MIGRATION.md`): side-by-side
  bundle upgrades, verify-first discipline, rollback by directory, no
  auto-update by design; manifest compat negotiation is the machine-level
  contract.
## [Unreleased] - CLI, MCP & Agent Surface Convergence 11.0 (zcode/cli-mcp-agent-surface-11)

- **Union surface projection**: `AgentToolCatalog` + meta protocol tools + data-platform
  tools converge into one discovery projection (`tool_catalog/surface_registry.h`);
  MCP `tools/list`, the new CLI `tools list|search|schema` command, and the
  `get_tool_schema` fallback (now resolves meta/data-platform ids that previously
  answered "Unknown tool") all render the same source; the allow-prefix policy moved
  verbatim out of mcp_server.cpp so listing and dispatch can no longer drift apart
  (gated by `tests/test_surface_parity`, incl. a real-binary CLI leg and a stale
  Pi-category check).
- **MCP progress notifications**: `tools/call` with `params._meta.progressToken`
  (MCP 2024-11-05) now receives `notifications/progress` relayed from TaskCenter —
  rate-limited (5-point threshold + state changes), exactly one terminal notification
  per task, zero notifications without a token (previous behavior preserved).
- **`artifact_read` meta tool**: bounded reader for file artifacts (256 KiB slices,
  whole-file sha256, nextOffset cursor, workspace sandbox on the resolved path,
  UTF-8 rejection -> base64), so large results stay referenced instead of inlined.
- **CLI batch manifests**: `sicnu_geo_rs_cli batch run|validate` — JSON/JSONL
  manifests (version/variables/policy/tasks), strict parsing (unknown keys fail),
  `${var}` interpolation with `--var` overrides, fail-fast/continue policy, SIGINT
  cancel (exit 4 + skipped tail), atomic NDJSON result index (tmp+rename),
  exprs::ExitCode aggregation, redacted error/operator echoes.
- **Redaction at the protocol boundary**: credential-shaped text (bearer tokens,
  PEM blocks, key/password assignments, connection-URL passwords) is scrubbed from
  MCP tool error results and batch records/index.
- **Docs**: `docs/agents/surface-contracts.md` — discovery parity, bounded results,
  progress/cancel, batch manifest, and redaction contracts for MCP/CLI/Pi authors.
## [Unreleased] - Spectral Intelligence 11 (zcode/spectral-intelligence-11)

- **Local dual-window RX (A)**: `rs:local_rx_anomaly` — Reed–Xiaoli distance to the LOCAL
  background (outer window minus inner guard, clamped raster edges, scaled diagonal
  loading, full/diagonal covariance modes) with a per-pixel background-sample quality
  plane; statistically under-sampled windows stay NaN (unscored), never faked
  (`src/processing/algorithms/spectral_local_rx.*`, ADR 0163).
- **Sparse unmixing (B)**: `rs:sparse_unmixing` — FISTA solver for
  min ½‖x−Ea‖² + λ‖a‖₁ s.t. a ≥ 0 with the FCLS-convention sum-to-one penalty;
  overcomplete dictionaries (atoms > bands, cap 2048), fail-closed near-collinear
  refusals, honest per-pixel convergence/iteration diagnostics
  (`src/processing/algorithms/spectral_sparse_unmixing.*`).
- **SID-SAM hybrid similarity (C)**: `rs:spectral_similarity` — bounded
  `product_normalized` (sam′·sid′ ∈ [0,1]) and classic `SID·tanθ` forms over the
  master SAM/SID kernels (kernel-level wavelength-comparability guard: disjoint
  grids refuse; the operator resolves references through the shared
  resampling seam) (`src/processing/algorithms/spectral_hybrid_similarity.*`).
- **Endmember analysis (D)**: `rs:endmember_analysis` — average-link spectral-angle
  clustering with PPI-ranked representatives, pairwise SAM matrix, Gaussian-SRF
  sensor projection with mandatory wavelength metadata and coverage flags; output is
  a derived `exp-rs:spectral-table` carrying inherited license/citation and fresh
  digests (`src/processing/algorithms/endmember_analysis.*`).
- **Workbench panel (F)**: `SpectralWorkbenchPanel` — independent dock consuming
  spectral-table artifacts: spectra list, SAM matrix view, provenance/digest/license
  status, `spectrumSelected` linkage seam (no D18/profile-widget files touched).
## [Unreleased] - Terrain Hydrology & Visibility 11.0 (zcode/terrain-hydrology-11)

- **Flat resolution (A)**: `rs:terrain_flow product=flat_resolve` — epsilon-gradient
  priority-flood (epsilon scaled from the DEM relief, monotone, byte-compat with
  `fill` when unused); closes the documented filled-flat sink debt.
- **D∞ flow (B)**: `product=flow_direction_inf` — Tarboton steepest-facet descent,
  degrees clockwise from north, exact gradient azimuth on planar surfaces,
  single-receiver accumulation with exact mass identity.
- **Stream network (C)**: `product=stream_network` — threshold extraction + Strahler
  orders with connectivity stats and optional Strahler-link polylines in map
  coordinates; `product=outlets` lists sinks/rim outflows as a mask + JSON.
- **Viewshed/horizon (D)**: new `rs:terrain_viewshed` (products `viewshed`,
  `cumulative`) — deterministic ring-sweep R3 viewshed with observer/target
  heights, radius, and pairwise-exact Earth-curvature/refraction correction
  (refused on geographic CRS); NoData is opaque.
- **Solar terrain (E)**: new `rs:terrain_solar` (products `shadow_duration`,
  `hillshade_series`) — exact parallel-ray shadow duration over a weighted sun
  track (explicit or generated from date/latitude via the declared ±1° solar
  position); hillshade series reuses the existing hillshade kernel per band.
- **Landform (F)**: new `rs:terrain_landform` (products `tpi_multiscale`,
  `landform_class`, `geomorphon`) — square-window multiscale TPI, Weiss (2001)
  six-class terrain position, and J&S geomorphon ternary patterns with the
  unambiguous v1 form subset.
- **Surface (G)**: Terrain dialog routes the new product families to their
  domain operators (observer/threshold/date-latitude fields per product);
  agent tools `spatial:terrain_profile` and `spatial:terrain_viewshed_inspect`
  registered as read-only built-ins.
- **Resource model**: full-frame terrain operators fail closed above
  `SICNU_TERRAIN_MAX_CELLS` (2²⁸ cells default) with honest per-frame memory
  estimates; cancellation surfaces as `Cancelled` with no partial output files.
- Contracts: `docs/processing/terrain-analytics.md`; known-answer/E2E suites
  `test_terrain_hydrology`, `test_terrain_viewshed`, `test_terrain_solar`,
  `test_terrain_landform`, `test_terrain_analytics_e2e` with independent
  closed-form oracles.
## [Unreleased] - Cloud Data Fabric 11.0 (zcode/cloud-data-fabric-11)

- **Unified object identity (WP A)**: canonical object keys converge every
  object-store spelling (s3/s3a/s3c//vsis3/ and gs/az families) onto one
  credential-free identity; `fabricAssetIdentity` becomes the fabric's ONE
  identity entry point (strong-ETag fail-closed tokens over the VSI-stack
  HEAD, proven against a real loopback S3 endpoint).
- **Object-path range cache (WP B)**: /vsirangecache/ now wraps
  /vsis3//vsigs//vsiaz/ payloads — fetches and fallbacks go through the
  signed VSI stack, and cache entries are keyed per credential context
  (non-secret principal fingerprint), so blocks never cross accounts.
- **Offline mirror replay (WP C)**: mirror manifest v2 records an offline
  index (asset key → token + grid facts); VirtualCube builds from recorded
  facts and readWindow consults the mirror BEFORE any network open — a
  forced-offline replay resolves mirrored windows with zero requests
  (byte-equal, request-count-proven). Integrity (size + sha256) and expiry
  (writtenUtc + maxAge) are typed misses, never guesses.
- **Multidim slicing + execution (WP D/E)**: CubeSlice.dimensionRanges and
  CubeChunkShape.perDimension bring real slicing to multidim plans; the
  trailing-time silent-zero plan is a typed refusal; FabricIntent.multidim
  plans/executeChunks run multidim stores through the single readSliceWindow
  path. Million-chunk plans stay bounded (u64, windowed enumeration).
- **CLI/operator parity (WP G)**: data mirror materialize|stats, data cache
  prefetch (D-1012 delivered), multidim intent vocabulary in the one shared
  parser, and data cube window output parity with io:cube_window (NoData /
  Float64 band, guarded CRS).
- **Mirror/report hardening**: bounded MirrorReport outcomes, unified budget
  basis, manifest throttling with unconditional final flush, per-chunk sha256.
## [Unreleased] - Teaching Lab, Grading & Reproducibility Platform 11.0 (zcode/teaching-lab-platform-11)

- **Grader 2.0 kernels**: `zone_stats` (per-zone(/band) mean bounds, cross-zone
  deltas, ENL ratio vs a reference raster, Fisher separability), `band_layout`
  (band count, per-band valid fractions, exact valid-pixel counts),
  `spatial_agreement` (position-sensitive: binary hit/false-alarm rates,
  per-zone label accuracy, continuous |diff| tolerance), `series_separation`
  (per-zone slope over a declared axis), `spectral_signature` (SAM angle vs
  declared references) and file-mode `file_check` (PNG page geometry, MapSpec
  structural validation + cartography preflight) — all through the unchanged
  `OutputVerifier::gradeArtifact` seam (ADR 0150) with the same evidence,
  determinism and byte-budget contracts.
- **Executable rules for labspec labs 8-11**: `temporal_analysis`, `sar_processing`,
  `hyperspectral_analysis` and file-mode `cartographic_mapping` implement the
  D3 grading intents (weights sum 100, derivations quote the intent tolerances).
- **Deterministic grading fixtures**: closed-form committed scenes for the new
  labs (`tests/lab_grading_fixture_gen.cpp` is the osgeo-free regeneration
  tool); reference + wrong-answer corpus entries extend the known-answer
  machinery in `test_lab_grading`.
- **Batch classroom 2.0**: `lab --batch` gains `--roster` (student_id,display_name
  cross-check), sha256 submission identity with `duplicate_of` flags,
  `--max-submissions` caps, a cancel probe, and deterministic JSON/HTML
  summaries (`sicnu.lab.batch-summary/1`, atomic writes, no wall clock).
- **Headless lab report**: `lab --report --experiment-db <db> --experiment <id>
  --report-out <base>` exports the recorded `sicnu.labreport.v1` projection as
  json/md/html and embeds a `lab --grade --out` transcript as the RECORDED
  grade variant (gradingRef = transcript digest). The grade seam of the D5
  report is finally reachable without the GUI.
- **`lab --self-check`**: offline classroom environment diagnostics — offline
  gate state, EPSG:4326 authority sanity, lab data pack verification and
  rules-parsing through the real grading seam; typed `sicnu.lab.self-check/1`
  document, deterministic bytes.
- **Lab data pack contract** (`sicnu.lab-pack/1`): per-lab deployment manifests
  (`data/labs/packs/*.pack.json`, 17 packs incl. the grading corpus) with
  sha256-pinned committed fixtures, presence/size checks for regenerable
  inputs, license + sensor-truth declarations; drift guards keep packs in sync
  (`gen_lab_packs.py --check`).
- **Injection/leak corpus** (`lab_injection_corpus`): systematic adversarial
  prompt regression for the teaching copilot — teacher-surface attacks must
  produce the typed TEACHING_REFUSAL; leak attempts must never expose fixture
  solution values.
## [Unreleased] - Scientific Contract & Verification Platform 11.0 (zcode/scientific-contract-verification-11)

- **Determinism census 2.0** (`src/contracts/determinism_census.*`): a
  source-grounded projection of every registered operator's determinism facts
  (class override literal, direct schema stamp, capability-sidecar claim,
  runtime grade) plus contract coverage; canonical JSON
  (`exp.determinism_census.v1`) snapshotted and byte-gated.
- **Contract-or-exemption over the whole live registry**: first-party
  prefixes (rs:/gdal:/io:/cartography:), 14 io: + 5 cartography: contract
  records, 17 previously-unrecorded rs: operators declared (caught live by
  the census gate), and reviewed exemptions for the gdal:/otb:/opencv:
  adapter families (`data/contracts/contract_exemptions.json`).
  Vocabulary: `phase`, `displacement`.
- **Determinism truth lane**: cross-family replay corpus with
  triple-publication binding (class scan ≡ schema stamp ≡ sidecar); first
  execution-evidenced stamps on rs:band_ratio, rs:threshold_raster,
  rs:mosaic.
- **band_ratio NoData fix**: the ratio path masked declared sentinels only in
  IHS mode; a NoData hole silently produced ratio 1.0. `bandRatioTile` gains
  a sentinel/NaN masking overload (IHS #380 semantics) wired into the ratio
  operator path (found by the new metamorphic M4 lane).
- **Verification lanes 11.0**: six metamorphic relations with sensitivity
  controls, long-double numeric references, a mutation-kill oracle
  discrimination suite (10 mutants, all caught), and a failure/cancel/atomic
  lane with zero-partial-artifact assertions.
- **Cross-surface welding**: help↔registry and agent-knowledge↔surface
  anti-phantom gates, monotone help-coverage baseline, contract-graph
  snapshot welding, and P0 host-portability fixes (MSVC `<fcntl.h>` include,
  `BenchmarkService` using-declaration) that unblock Windows builds.
- **Capability-aware ladder**: Windows `.exe` resolution, host capability
  declarations with per-item `requires` → explicit `skipped(reason)`,
  measured L2 timeouts, seven 11.0 suites in L2, and READINESS rows for the
  11.0 capabilities.

## [Unreleased] - Temporal Platform 10.0 (zcode/temporal-eo-phenology-change-10)

## [Unreleased] - F15 Mosaic, Fusion & Quality Composite 11.0 (zcode/mosaic-fusion-11)

- **Quality mosaic operator (E/A/G)**: `rs:quality_mosaic` — streaming 512²-window
  production mosaic with a deterministic scene/grid plan (union extent, placement,
  mixed-CRS diagnostics with fail-closed actionable errors), robust inter-scene
  radiometric balancing, DP seamline placement, feather blending, quality-score
  compositing, a dominant-source provenance band, tiled+deflate atomic output with
  optional overviews and an atomically written JSON report.
- **Radiometric balancing (B)**: `mosaic_balancing` — overlap-graph BFS from a
  reference scene, three-pass streaming robust gain/bias fit (LSQ → residual-MAD
  trim → inlier refit), gain clamp + bias-sigma anomaly gates, fail/drop policy.
- **Seamline (C)**: `mosaic_seamline` — cost surface (radiometric |Δ|, gradient
  disagreement, cloud penalty, edge-distance pull), deterministic DP min-cost path
  (3-connected, smaller-index tie-break), binned builder bounding seam memory to
  ≤512×512 cells regardless of scene size.
- **Blending (D)**: `mosaic_blend` — feather ramp with unit-sum weights and per-pixel
  NoData fallback (no cracks, no double boundaries); windowed Laplacian multiband
  blending kernel with halo clamp and exact constant-input reconstruction.
- **Quality scoring (E)**: `mosaic_quality` — cloud/quality/time/view scoring with
  renormalized weights, clamped out-of-range inputs, deterministic composite order.
- **Fusion quality (F)**: `fusion_quality_report` — Q index, RASE, per-band mean/std
  distortion ratios, ERGAS/CC/RMSE/SSIM, configurable spectral-distortion guard,
  streaming accumulator, fixed-schema JSON artifact with atomic writes;
  `rs:image_fusion` gains the `hpf` method and an optional `qualityReport` output.
- **New docs**: `docs/processing/mosaic_fusion.md`, ADR 0163.

- **Regular-calendar normalization (T-2)**: `rs:temporal_regularize` re-casts irregular
  acquisitions onto a configurable calendar (`16d`-style or monthly, anchored on the
  collection epoch) with nearest / window_mean / linear / whittaker-on-grid methods,
  valid_count + filled_count provenance bands and a no-extrapolation refusal.
- **Joint seasonal-trend change (T-3)**: `rs:temporal_harmonic_breaks` — greedy
  seasonality-adjusted trend-break segmentation with per-segment harmonic + linear-trend
  refit (BFAST/CCDC-inspired, honest naming), break day/magnitude bands and disturbance
  onset/recovery semantics.
- **Batch multi-ROI extraction (C-2)**: `rs:temporal_extract_regions` — one call for many
  points/polygons with caller-owned ids; streaming by date (each scene read once), CSV
  region×date table (mean/min/max/stddev/median/valid_count), O(regions) memory,
  bounded median scratch with declared degradation.
- **ML feature artifact (G)**: `rs:temporal_region_features` — typed per-region feature
  table (quality, distribution, Sen/OLS trend, anomaly z, change features, multi-cycle
  phenology medians) with a versioned schema sidecar (`exp_rs_temporal_region_features/1`)
  for label joins by region_id.
- **Monitor scenes seam (T-1)**: `rs:temporal_monitor` accepts inline `scenes` arrays;
  headless pipelines no longer need a workspace collection.
- **Smoothing & phenology extensions**: `whittaker_robust` (IRLS Cauchy reweighting) in
  `rs:temporal_smooth`; `cycles=2` double-cropping phenology in `rs:temporal_phenology`
  (second window explicit or the complement of the first; `c2_*` + `cycle_count` bands);
  per-year per-cycle kernel `phenologyCyclesPerYear`.
- **Scientific contracts**: `docs/processing/temporal.md` gains the Platform 10.0
  per-operator rows and kernel notes; architecture in `docs/temporal/ARCHITECTURE_V3.md`;
  decision record in ADR 0148.
## [Unreleased] - Classification & Object Intelligence 11.0 (F12)

- **Class-order authority (`RsClassOrder`)**: every probability / decision-score
  matrix column k refers to the k-th strictly ascending training class id;
  the order is serialised as a bare JSON array (the RF/MLP companion-file
  format) and embedded in model sidecars. NormalBayes gains a fail-closed
  `.labels.json` sidecar (legacy sidecar-less models still load).
- **Calibration (`RsProbabilityCalibrator`)**: per-class Platt scaling
  (deterministic Newton) and isotonic regression (PAV), fitted outside the
  classifier on a held-out calibration set, one-vs-rest with row
  normalisation, fail-closed on degenerate input, JSON round-trip.
- **Reliability metrics (`RsCalibrationMetrics`)**: multiclass Brier,
  confidence-ECE, reliability bins and log-loss.
- **SVM one-vs-rest decision scores (opt-in)**: `RsClassifierSvm(true)`
  trains K binary C_SVC models at fit time; `decisionScores()` returns
  sign-calibrated margins (`classOrder()` columns). Plain `RsClassifierSvm`
  behaviour and cost are unchanged.
- **Uncertainty (`RsUncertainty`)**: entropy / margin / confidence /
  ensemble-disagreement definitions locked by tests, with a per-measure
  reject-direction policy.
- **Pipeline uncertainty raster**: `uncertaintyOutput` writes a 3-band
  Float32 GTiff (normalised entropy, margin, rejected mask; NoData -1),
  `rejectThreshold` + `uncertaintyMeasure` drive the mask; hard labels are
  never rewritten by rejection. `calibrationModel` (explicit) or the
  sidecar calibration section (opt-in) is applied to confidence statistics.
- **Model sidecar v2**: adds `classOrder`, `calibration`, `featureSchema`
  and `training{seed, trainSamples}` sections; v1 files stay readable.
- **Spatial CV 2.0 (`RsSpatialCrossValidation`)**: group / block /
  buffered-block folds with a per-fold leakage audit (min retained
  train-test distance + group overlap); a synthetic spatial leak is caught
  by construction in tests. No dataset-platform dependency.
- **Feature schema (`RsFeatureSchema`/`RsFeatureAssembler`)**: named typed
  feature columns with a deterministic FNV-1a fingerprint and a NaN/NoData
  sentinel contract with per-column valid counts.
- **Object-level cleanup (`ClassificationObjectPostProcessor`)**: segment
  adjacency graph, per-segment majority vote (tie -> lowest class id),
  deterministic min-area merge and iterative strict-majority smoothing;
  NoData never absorbs.
- **Scaler hardening**: `RsFeatureScaler::fit` fails closed on non-finite
  training values.
- **Studio 11**: probability, reliability, confusion-pair and feature-
  importance panels (pure-data painters) plus a mean-confidence summary in
  the classification studio workbench.
- **`rs:supervised_classification`**: optional `uncertaintyOutput`,
  `uncertaintyMeasure`, `rejectThreshold` parameters.
- Contracts and definitions: `docs/processing/classification-intelligence.md`.

## [Data Fabric 10.0] - 2026-09-13

### Cloud-Native Data Fabric / Data Cube 10.0 (goal series)

- **Object storage seam** (`fabric/object_store`): `s3://`/`gs://`/`az://`
  profile registry over GDAL's own /vsi* stack (no SDK), credential injection
  as an RAII window that restores prior config state exactly and wipes GDAL's
  per-URL handle cache on close (signed contexts never linger), offline typed
  refusals, and a REAL /vsis3/ loopback integration proof.
- **Unified catalog service** (`fabric/catalog_service`): local STAC trees
  (VSI walk + link-following, cycle-safe), remote STAC APIs and in-memory
  records behind one `CatalogQuery` vocabulary (bbox/temporal/collections/ids/
  cloud cover/platform/sensors/asset role), bounded pagination, cooperative
  cancel, honest `unresolvable`/`clientFilteredOut`/`truncatedByCap` accounts.
- **Virtual mosaic / time cube** (`fabric/virtual_cube`): many scene assets →
  one logical grid with bounded-probe grid negotiation, deterministic
  FirstWins overlap that lets declared NoData lose to later scenes, on-demand
  window reads with per-asset provenance; cross-CRS is a typed refusal (no
  hidden warp).
- **Chunk plans** (`fabric/chunk_plan`): named dimensions (time/y/x/band),
  u64 chunk counts with windowed materialization only (million-chunk plans
  never materialize), temporal/spatial/band slicing for EO cubes, declared-
  dtype byte estimates.
- **Query planner** (`fabric/query_planner`): intent → five inspectable
  stages with scene/chunk/bytes/memory/remote-call cost hints; streaming
  top-K selection keeps memory O(page + selected scenes) — 100k-record plans
  add < 2 MiB peak RSS (measured); bounded identity probes report
  cacheability; execution honors byte budgets (reported skips, not crashes)
  and typed cancellation.
- **Cache 10.0** (`fabric/prefetch`, `fabric/mirror`): range-cache warming
  driven by chunk plans with telemetry-measured bytes and mirror-hit skips;
  an explicit token-keyed offline mirror (fail-closed on unprovable identity,
  single-writer, atomic manifest) with corruption-degrading reads.
- **Surfaces**: `io:catalog_search` / `io:cube_plan` / `io:cube_window` /
  `io:cache_prefetch` operators; `data catalog search` and
  `data cube plan|window` CLI commands; one shared JSON intent parser
  (`fabricIntentFromJson`).
- Evidence: six green suites (330 assertions) in `tests/test_io_fabric_*.cpp`;
  decisions D-1001..D-1017 in `.planning/cloud-data-fabric-datacube-10/`.
## [Verification Platform 10.0] - 2026-09-13

### Scientific Correctness, Contract & Verification Platform 10.0 (zcode/scientific-contract-verification-10)
- **Whole-repo review findings fixed (7/7, re-verified live on `7d78059d1a`)**: `io:reproject` `srcCrsOverride` now reaches the warp as `-s_srs` (F-OPS-4/P1 — a CRS-less input previously reprojected as identity while being tagged with the target CRS); Labels `class_mapping` drives the output raster encoding (`1+max(classMapping)` escalates Byte→UInt16; manifest refuses targets ≥65535; F-OPS-1); `rs:qa_mask` fails CLOSED on unreadable QA samples (NaN/negative/declared-NoData → masked=1; SCL `all` masks class 0; result gains `unreadableSamples`; F-OPS-3); detection dedup/NMS is cancelable and spatially bucketed with an exactly-equal kept set (F-OPS-5); `TensorBlob::fromMat` handles non-continuous N-D Mats (F-OPS-2); pi bridges kill the child on stdio desync and cancel the startup deadline on every settle path, with a structural parity test (F-PI-1/F-PI-2).
- **Scientific Contract Registry**: `src/contracts/scientific_contract.*` — one machine-readable record per first-party `rs:` operator covering the dimensions that had no authority (numeric domain, scale/offset, NoData semantics, categorical encoding, class-id range, time alignment, wavelength policy, seed policy, cancellation granularity, atomic publication, provenance); completeness enforced against the LIVE registry; schema `exp.scientific_contract.v1`; projected into the contract graph snapshot.
- **Cross-projection drift gates**: `test_drift_projection_10` — schema determinism stamps must agree with capability sidecar grades; capability sidecar io parameters must match the live schema in both directions; every LabSpec `operator_id` must resolve in the live registry. The three CN-satellite import operators gained their missing capability sidecars.
- **Verification Platform 10.0 lanes**: `test_science_verification_10` — metamorphic NDVI scale-invariance, byte-identical reproducibility replay, kmeans seed determinism, bounded deterministic CRS-refusal fuzz, provenance metadata verification; registered in the verification ladder (L2) and readiness collector.
## [Hyperspectral & Spectral Intelligence 10.0] - 2026-09-13

### 🛰️ Spectral Intelligence Platform 10.0 (zcode/hyperspectral-spectral-intelligence-10, ADR 0148)
- **Structured spectral artifacts (H-2)**: `SpectralTable` — typed
  `exp-rs:spectral-table` JSON with SHA-256 digest over a canonical
  round-trip-exact spectra block, provenance block, optional nm
  wavelength/FWHM grids, anti-abuse 4 Mi-cell bound, and a machine-checked
  provenance/license rule (measured field tables require license+citation;
  operator-derived tables carry `derived` + recorded source). `rs:endmember_extraction`
  gains `endmembersOut`; the artifact path lands in the result payload
  (`endmembersArtifact`) and binds downstream via the existing placeholder
  contract — WorkflowRuntime records `<stepId>.<port>` payload strings on
  both execution paths, so PPI → SAM/SID/unmixing runs as one workflow
  (pinned by `test_spectral_pipeline` against the synthetic simplex).
- **Libraries as first-class operator inputs (H-1)**: one shared reference
  seam (`rs_spectral_reference_input`) resolves `refs`/`endmembers`/`target`
  inline arrays XOR `refsRef`/`endmembersRef`/`targetRef` artifact paths XOR
  `libraryPath` (+`libraryMaterials`) across `rs:sam_classify`,
  `rs:spectral_unmixing`, `rs:matched_filter`, `rs:ace`. Wavelength
  reconciliation resamples references onto the input band grid (Gaussian SRF
  with FWHM, linear otherwise; ADR 0079 kernels); disjoint coverage and
  missing-axis mismatches are typed refusals; provenance/license echo in
  every result payload.
- **Complete MNF chain (H-3)**: `MnfTransform` — double-precision, row-streaming
  (two statistics passes + one application pass, O(row·bands + bands²)
  memory) with the transform model exposed as a digest-verified
  `exp-rs:mnf-transform` artifact. `rs:mnf` streams and emits the model;
  new `rs:mnf_inverse` reconstructs band space from a component raster
  (component subset with quantified dropped-mass `errorOut`, wavelength
  metadata restored) and converts single MNF-space spectra back to
  reflectance space (`spectrumRef`/`spectrumOut`) — the classic
  MNF→PPI→SAM chain with safe-conversion rules. Singular noise covariance
  is a typed refusal (the legacy kernel's 1e-9 clamp is gone from the new
  path); legacy `ImageEnhancement` untouched. 256-band logical-cube scale
  case in `test_mnf_transform`.
- **True FCLS unmixing**: `SpectralUnmixing::unmixFcls` — Lawson–Hanson
  active-set NNLS on penalty-augmented normal equations (sum-to-one to
  ~1e-6), fail-closed collinearity and zero-norm endmember refusals;
  `rs:spectral_unmixing` gains `method` (`ols` default, unchanged).
- **Preprocessing & library composition**: `rs:spectral_band_select`
  (explicit bands / wavelength window / bad-band exclusion ranges, unit
  normalization to nm, metadata propagation); `rs:library_select`
  (material/wavelength subsets and sensor projection written as validated
  library artifacts; near-duplicate pairs reported by SAM angle; license
  mix reported).
## [Unreleased] - 2026-09-14

### Large-Scale Execution / External-Memory / Multi-Worker Engine 10.0 (goal series)

- **Capability contract (ADR 0148)**: `RSOperatorMemoryPolicy` gains
  `global_reduction_streaming` (two-pass with a pass-1 global statistic) and
  `external_memory_streaming` (bounded RAM + declared scratch spill);
  `RSOperator::streamingHaloPixels()` declares the neighborhood radius.
  Projected through the conservative RAM-class defaults, the descriptor
  validator's closed list, `largeRasterSafe`, agent metadata
  (`execution.haloPixels`), and the tool-catalog `largeRasterSafeOnly`
  filter. All additive; no operator re-classified.
- **Tile DAG**: `runtime/chunk/ChunkGraph` runs source/stage/join/sink node
  graphs over bounded queues — N-input joins pop in declared order for
  deterministic tuple alignment, a drained input beside a delivering one is
  a typed `ChunkPartitionMismatch`, cancel unwinds by cancelling every
  queue (no parked-waiter deadlock), fan-out construction is rejected, and
  `ChunkGraphCancelled` derives `ChunkCancelled`. `TileSpec` gains additive
  `bandOffset`/`timeIndex` identity.
- **Memory planner**: an overflow-saturating tile working-set model with the
  Admit → ReduceConcurrency → Spill → Refuse ladder and structured
  need/have reasons; preflight attaches the advisory `resources.tilePlan`
  for streaming operators over probed rasters.
- **External memory**: `ScratchRegistry` (byte-budgeted leases, RAII
  refcounting, atomic finalize with digest sidecar, stale-run sweep),
  `DiskTileStore` (self-describing tile files, header+payload digests,
  validate-before-allocate fail-closed reads), `BoundedWriteGate` (disk
  writer backpressure), `TileCheckpointWriter` (versioned mid-task tile
  checkpoints with identity gates — any drift re-executes).
- **Scheduler integration**: `wireVramBudgetFromDeviceTruth` feeds the vram
  admission dimension from the Model Runtime's NVML inventory (injectable,
  host opt-in); the execution fingerprint contract moves to v3 with
  environment pins (GDAL release) installed through a shared once-seam used
  by TaskCenter AND WorkflowRunCoordinator, so resume stamps and cache
  identities never fork on install order.
- **#971**: detection NMS/dedup poll the task's cancel flag per suppression
  round and surface `RSOperatorError(Cancelled)` — a candidate set near the
  `max_detections` budget can no longer block a cancel for the whole O(n²)
  pass; terminal semantics classify through the existing Canceled path.
- **Scale evidence**: a synthetic suite proves bounded in-flight memory for
  4-input joins over 10^6 logical tiles (gated `SICNU_LSEE10_STRESS`),
  scratch-budget storms, mid-stream checkpoint restart, 3000-entry cache
  hit/miss/self-heal, and poison-task convergence to terminal Failed after
  exactly the bounded retry budget.
## [Unreleased] - 2026-09-14

### EO AI Model Runtime / Foundation Model Platform 10.0 (goal series)

- **EO manifest truth layer (manifest_version 6)**: additive `eo` section —
  per-band-role wavelength windows (`wavelengths_nm`), required radiometric
  calibration (`calibration.state`/`enforced`, SICNU_RADIOMETRIC_STATE
  vocabulary) and a CRS-family grid assumption. Enforced facts are verified
  against the canonical metadata layer BEFORE inference (typed refusals,
  fail-closed on undeclared state); checks and advisories land in run stats
  and provenance sidecars.
- **Canonical EO task vocabulary + task adapters**: `canonicalEoTask()` with
  1:1 aliases; `rs:classify` (single-scene forward pass →
  `exp-rs-classification/1` JSON artifact with probabilities + fingerprint),
  `rs:change` (two co-registered feeds over the multi-input seam), and
  `rs:regress` (continuous-value raster). Task-intent gates refuse models
  whose canonical task does not match the operator.
- **Manifest-driven pre/postprocessing**: `preprocess.offset` (after scale;
  refused with normalize "none"), `postprocess.calibration_temperature`
  (probability-space temperature scaling before the derived collapse) and
  `postprocess.morphology` / `morphology_kernel_px` (sentinel-aware streaming
  cleanup on published labels/mask products, bounded O(W·rows) memory,
  seam-exact halos). All recorded in the provenance sidecar.
- **Optional deployment providers**: TensorRT (prebuilt .engine/.plan) and
  OpenVINO (IR/ONNX) adapters behind `SICNU_ENABLE_TENSORRT` /
  `SICNU_ENABLE_OPENVINO` — absent SDKs degrade to typed
  `UnsupportedRuntime`; the default build is unchanged.
- **Defect fixes (whole-repo line review)**: F-OPS-5 — detection NMS/dedup is
  grid-bounded (bit-identical kept set) and honours the cancel predicate;
  F-OPS-1 — Labels encoding derives from the PRODUCT class domain and
  `class_mapping` is validated below the UInt16 NoData sentinel (values ≥255
  no longer clamp into silent class loss); F-OPS-2 — `TensorBlob::fromMat`
  copies non-continuous ND Mats byte-exact (was: uninitialized blob).
- **MLOps seam**: `verifyProductAgainstModel(outputPath, modelReference)` —
  model-anchored provenance verification for benchmark sets, promotion
  evidence and replay-deviation checks.
- **Bounded stderr for the python worker**: worker stderr is drained on the
  exchange cadence and kept as a bounded 64 KiB tail — a chatty worker can no
  longer balloon host memory while a stdout exchange waits.
- **Agent knowledge**: capability entries for the new operators + a
  manifest-facts model-selection guide (never pick a model by name).

## [Workbench 9.0] - 2026-09-12

### 🚀 Professional QGIS Remote-Sensing Workbench 9.0 (feat/professional-workbench-9)
- **Workbench state model (M1)**: `WorkbenchStateModel` — single aggregation point for project phase / tool mode / in-flight task / broken-layer facts with pure `WorkbenchRules` projections; empty-state switches now derive from one signal path.
- **Command & shortcut authority (M2)**: 22 registry-backed menu items consume `CommandRegistry` projections (single shortcut owner; 19 of them were previously double-shortcut-authority); workflow.new/open/save/run/stop join the registry; two mechanical gates (cross-source shortcut union; tooltips may not claim unbound shortcuts).
- **UI safety burn-down (M0)**: `marshal_ui.h` completion-delivery helper; histogram scan failures surface on the GUI thread; ROI request epoch made atomic; per-owner scan-pool generation regression tests; 48-cycle project clear/import/view-churn stress.
- **SchemaForm Host 5.0 (M6)**: production `WorkbenchEnumProvider` (layers/assets/models, 200-entry cap with truthful truncation) installed in TaskPanelHost; model/asset ports resolve live instead of rendering empty.
- **Large catalog UX (M7)**: bounded pagination over the filtered catalog — exact slices and totals, selection identity survives page flips; 200k logical records stay browsable in bounded windows.
- **Plugin declarative UI placement (M8)**: shell-side integration of protocol 1.1 — describe → host-render → attach through the reverse-ownership sink, production invoke delegate, and one registry command per rendered menu contribution (auto-disabled on unload/crash).
- **Master build repair**: GDAL 3.13.3 `count`-parameter type compat in canonical metadata; experiment run bridge const-qualification (GCC 16).
## [Unreleased] - 2026-09-12

### AI Model Runtime & Multimodal EO Inference 9.0 (goal series)

- **Real device truth (NVML)**: hardware detection probes the actual NVIDIA
  driver (dlopen, optional) for device names, total and free VRAM per card,
  refreshed on every acquire. Direct-CUDA runtimes (onnxruntime) resolve
  against the real-driver gate; opencv-dnn keeps its cv::dnn-backend gate.
  Admission free-VRAM is the honest minimum of ledger-reserved and
  driver-reported free. `SICNU_MODEL_*` env overrides remain the test seams.
- **CUDA EP executed for real**: a resolved CUDA device attempts the CUDA
  execution provider; failures are typed `DeviceUnavailable` (never a silent
  CPU demotion). Sessions expose `providerDetails()` (execution provider +
  backend version) into payloads and provenance sidecars. Python worker
  sessions pin `CUDA_VISIBLE_DEVICES` to the resolved device and may declare
  providers/runtime version in the handshake.
- **Timeout taxonomy**: a live-but-unresponsive provider (`timed out`) is a
  new append-only `Timeout` failure kind (`ExternalProcessTimeout`), distinct
  from `ProviderCrash`.
- **Per-feed preprocessing**: `inputs[].preprocess` overrides the global
  contract per feed (closed vocabulary, arity validated per feed); the
  effective contract is recorded per feed in payload + sidecar.
- **Feed identity fingerprints**: deterministic structure + bounded content
  digest per feed (honest `file-too-large` marker beyond the bound).
- **Feather tile blending**: `tiling.blend: "feather"` / rs:infer `blend`
  averages overlapping tile windows (cosine ramp across the halo) in a
  bounded sliding-row accumulator; probabilities blend before the derived
  collapse; NaN predictions skip; halo and grid-preserving geometry required
  (typed refusals otherwise); multi-input refuses feather in 9.0.
- **Per-class product metadata**: Labels/Mask products tally per-product-class
  pixels during the final streaming pass; payload + sidecar carry
  `class_pixel_counts` (and class names).
- **Package identity**: `package.aux_files[]` digest-bound at resolve time
  (missing/size/checksum mismatch → typed readiness failures); the package
  digest extends the session cache key.
- **Consumer-side provenance verification**: `verifyProductProvenance()`
  returns typed verdicts (MissingSidecar / Malformed / UnsupportedSchema /
  ModelMismatch / GridMismatch / StaleProduct) — the 8.0 crash window is now
  consumer-detectable.
- **Contract truth pinned (#872)**: rs:infer schema declares `device` and
  `blend`; a mechanical regression pins "every parsed parameter is declared
  in the schema" for all model operators.
- **Real CUDA evidence**: capability-gated ORT suites and a gated benchmark
  record real CUDAExecutionProvider execution (RTX 3080 Laptop) with
  CPU↔GPU bit-exact known answers; CPU-only hosts keep the honest
  typed-refusal path (marked, never claimed).
- **Cross-track build unblocks (minimal)**: GDAL 3.13 `GDALMDArrayRead`
  count-parameter compat in `canonical_metadata.cpp` (the geospatial
  track's file; mirrors its own 3.13 pattern) and a `const auto` fix in
  `run_bridge.cpp` (mlops track's file; the fetched copy is mutated by
  design).
### Scientific MLOps / Reproducibility 9.0 (goal series)

- **Split-boundary correctness (M0, fixes #875)**: total split-config
  validation — finite-positive block sizes for every spatial grid method
  (the old guard missed `spatial_k_fold`, and NaN slipped every `<= 0`
  check), finite non-negative ratios for all methods, guarded spatial
  grid-index arithmetic (no float→int UB for tiny block sizes), degenerate
  fold refusals (fewer samples/groups/blocks than folds; single-key
  leave-one-out), and a new `spatiotemporal_block` method whose atomic
  unit is the (grid cell × time window) pair. Split manifests now embed a
  bounded generation summary (role/fold counts + per-role class
  distribution, capped with an explicit truncation flag); the manifest
  fingerprint excludes the derived summary.
- **Dataset version lineage DAG (M1)**: parent links are validated at
  write time (dangling/cross-dataset/cyclic lineages are typed refusals);
  `versionAncestors` is total (dangling legacy links surface as typed
  failures, never silently truncated chains); `versionChildren` inverts
  the link; `createDerivedVersion` forks committed content into a fresh
  draft.
- **Sample temporal validity (M2)**: optional label validity windows with
  round-trip persistence and validation (empty windows and observations
  outside the window are refused); window-less samples are unchanged.
- **CLI pipeline auto-recording (M3, the 8.0 follow-up)**: opt-in
  `--experiment-record` (+ experiment metadata and `--pin-*` identity
  flags) records CLI pipelines and resumes into an ExperimentStore through
  the same workflow monitor as MCP submissions; identity pins bind at
  start; terminal outcomes are recorded truthfully (failures stay
  failures); resuming an unrecorded execution records nothing.
- **Scientific evidence (M4)**: schema-versioned evidence projection with
  typed completeness verdicts (missing dimensions are named, never
  filled); metric records carry a layout schema version.
- **Experiment matrix (M5)**: bounded sweep descriptors (typed refusal
  above 1000 cells), deterministic content-hash cell ids, an explicit
  cell↔run ledger over store lineage edges, honest aggregation
  (missing/failed cells reported), pareto selection restricted to cells
  that recorded every objective metric.
- **Comparison diagnostics (M6)**: `RunComparison` adds artifacts
  (digest-set diff) and runtime (wall-time beyond max(1 s, 1 %))
  dimensions with explicit missing-evidence details.
- **Replay deviation reporting (M7)**: original-vs-replay verdicts
  (identical/equivalent/deviated/incomplete) with environment drift and
  pin deviations; metric deltas only within comparable identity.
- **Model promotion seam (M8)**: promotion EVIDENCE records (criteria
  results, benchmark-set membership, append-only approval trail with a
  conflict rule) keyed by existing model-catalog ids — no new registry.
- **Scale & durability evidence (M9)**: 100k-run store stress with bounded
  paged access, concurrent readers under a writer, corruption refusal, and
  injected commit-fault rollback/recovery.
### Intelligent Cartography / MapSpec / Template Platform 9.0

- **Solver 9.0 evidence surfaces**: the bounded composition solver now
  attributes non-convergence (oscillation) — the constraints still writing
  when the 24-pass budget was exhausted are named in `oscillations` and a
  human-readable note; the layout rolls back to its pre-solve snapshot (the
  #864 contract). A bounded per-pass `trace` records which constraints wrote
  in each pass. Permanently-failed constraints are recorded in the decisions
  ledger exactly once across unsat-core restore sweeps.
- **Text-driven sizing**: `fit_content` accepts `text_ref` — content is
  derived at solve time from a referenced text item under the deterministic
  typography model (wrap width = declared rect or max_size width; height =
  lines × pt × leading). `content_mm` and `text_ref` are mutually exclusive
  and validated.
- **Scoped re-solve**: `resolveCompositionScoped` restricts the bounded
  pipeline to constraints/anchors/clamps touching a focus set (anchor
  authority stays global), keeping repair loops cheap on large documents.
- **Multi-page 9.0**: `page_break` constraint kind (validated target page,
  solver-applied, idempotent); `pages[].furniture` master furniture
  materialized as provenance-stamped clones (`<id>-p<n>`, `master_of`)
  through the standard compile path; atlas-driven `expression` on titles and
  labels compiles to QGIS-native `[% … %]` markup (unparseable expressions
  are compile failures); `continuation` blocks compile cross-page reference
  captions with resolved display page numbers.
- **Thematic 9.0**: raster `scale_ranges` scale-dependent visibility (same
  scale semantics as the vector `scaledenominator`); `bivariate` symbology
  is declaration-gated — valid only with an explicit semantic contract, two
  distinct axes, and per-axis fields/classes.
- **Charts/tables 9.0**: `MAP_CHART_OVER_MAP` preflight rule + repair
  (opaque chart/colorbar pictures may not silently cover map frames);
  `dual_axis` declarations are honestly reported as unsupported by the
  single-axis renderers (`MAP_DUAL_AXIS_UNSUPPORTED`); numeric formatting
  pinned locale-independent.
- **QA 9.0**: `repairMapSpecWithLedger` attributes outcomes per finding
  (applied / still_reported) via one post-repair preflight; the
  `cartography:repair` tool surfaces the per-pass ledger; map frames may
  declare `crs` and satisfy the report CRS obligation.
- **Export 9.0**: `cartography:export` — governed atomic export (temp file,
  exporter-result verification, SHA-256 over the written bytes, rename);
  png supports declared page selection, pdf/svg honestly refuse page
  selection on this QGIS build; font substitutions reported as diagnostics.
- **Tools 9.0**: `cartography:explain` (bounded per-item solver + preflight
  evidence) and `cartography:diff_templates` (bounded semantic template
  diff) join the typed tool surface; compose provenance carries structured
  template lineage (`template_provenance`).
- **Component catalog**: new `table--accuracy-matrix` component; catalog
  index regenerated.
### Plugin SDK / Isolated Extension Ecosystem 9.0 (feat/plugin-platform-9)
- **Protocol 1.2** (additive): per-direction frame caps
  (`limits.maxRequestBytes` / `maxResponseBytes`; fixes the 1.1 defect where
  a small response quota also capped host->worker request frames),
  `worker.hello` feature negotiation, quota `maxRequestBytes`, and honest
  E6003 reporting from `statusCode()`. Seeded fuzz suites over the
  frame/envelope codecs.
- **Capability enforcement**: model-framework gate, declarative-UI gate
  (ui:false refuses describe/invoke), external-tool spawn gate
  (PolicyRefused 4102), worker-side provider scheme gate, and the
  machine-readable capability enforcement matrix surfaced by
  `plugin inspect` and the debug bundle.
- **Concurrency/process observability**: gate waiters, peak in-flight,
  typed last failure, restart-policy state and an honest post-unload
  process-group probe (retiredGroups) in the runtime snapshot; rendezvous
  stress suite (7 callers x 3 rounds of colliding fates, bounded waits).
- **Declarative UI 2.0**: host-side ui.invoke validation (bounded ids,
  renderer-vocabulary whitelist, value cap) with typed E6010 refusals that
  never touch the channel; optional capped accessibility metadata.
- **Packaging 3.0**: install-time dependency-constraint probe (semver-ish
  ranges, typed warnings, load-time enforcement unchanged).
- **Offline plugin index**: `plugin index` — manifest-only local scan with
  api/abi/platform compatibility filtering and pure-function pin
  annotation; no network, no service.
- **Conformance kit 3.0**: pass/fail/skipped status per check, new
  PT_PROVIDERS / PT_AGENTTOOL / PT_MODEL / PT_PERMISSIONS / PT_QUOTA /
  PT_PROCESS_CLEANUP, strict verdict (any failed check fails the run).
- **Diagnostics**: `plugin debug-bundle` with recursive secret redaction.

### Scientific Algorithms 9.0 (goal series) — scientific defect remediation

- **Hydrology — priority-flood NoData-boundary seeding (#848)**:
  `TerrainFlow::fillDepressions` seeds the flood on the rectangular rim AND
  every valid cell adjacent (8-neighbourhood) to NoData. Rim-only seeding left
  rasters with NoData borders (reprojected/clipped DEMs) with an empty queue —
  the flood returned success having filled nothing and every interior
  depression survived into the D8 graph. NoData-adjacent valid cells are
  drainage-boundary cells: they seed at their own elevation and are never
  raised.
- **Hydrology — UB-free D8 direction decoding (#853)**: float→int casts on
  direction buffers are gated to finite values in [0, 128] first; GDAL Float32
  sentinels (±3.4e38) were out-of-int-range UB ([conv.fpint]). UBSan
  old-vs-new evidence in `.planning/scientific-algorithms-9/`.
- **SAR — per-axis Horn spacing (#855)**: `slopeAspectAt` normalizes dz/dx and
  dz/dy by their own axis spacings instead of an averaged scalar; on 2:1
  anisotropic grids the averaged spacing skewed slope and rotated the
  downslope aspect by ~19°, distorting gamma0 RTC. Closed-form known-answer
  tests at kernel and operator level.
- **SAR — per-band NoData on the flatten output (#854)**:
  `rs:sar_terrain_flatten` declares band 1 NaN and the Byte-valued validity
  mask 255 (the `rs:sar_terrain_correction` convention); the dataset-wide NaN
  made the mask's 255 no-data pixels read back as valid foreground. GTiff
  serializes one GDAL_NODATA tag, so the mask sentinel is written last and is
  the persisted declaration (documented).
- **Spectral — positive-only scale probing (#856)**: the numeric-domain probe
  observes positive finite samples only; an undeclared negative sentinel used
  to fold to a huge positive under `abs` and falsely flip unit-reflectance
  scenes into DN scale, collapsing EVI/SAVI/MSAVI to ~0. The write-only
  re-probe block with hardcoded sentinel guesses (`-9999`/`65535`) is removed.
- **Contracts — finite declared scales (#873)**: `domainFromDeclaredScale`
  honors a declaration verbatim only when `isfinite(s) && s > 0`; +Inf used to
  pass and divide every pixel by zero.
- **New test corpus**: `test_scientific_defects_9` (old-code-fails regressions
  for all six defects, incl. E2E closed-form EVI and anisotropic gamma0),
  `test_semantic_drift_9` (mechanical semantics-contract anchors), and the
  first coverage of the `rs:sar_geocode` over-budget source-window fallback
  (bounded-but-untested since 8.0; analytic round-trip on a 2600×2600 scene).
- **Baseline build fixes (out-of-ownership, disclosed)**: `GDALMDArrayRead`
  count-argument type (`size_t`, not `GUInt64`) for GDAL 3.13 headers, and a
  const-correctness fix in `experiment/run_bridge.cpp` (clang 22 rejects the
  const local the setters mutate). No behavior change in either.

## [Unreleased] - 2026-09-11

### Spatial Scientist Harness 9.0 (goal series)

- **Closed suggested-action vocabulary (#881, P1)**: every blocker/warning
  action the harness emits now resolves through `harness_actions` to a
  registered SpatialTool id and/or a registered workbench command
  (`{action, arguments, kind, tool?, workbench_command?, resolved}`); the
  historical `check_dataset`/`select_model`/… pseudo-actions are mapped, not
  renamed, and unknown keys ship `resolved: false` (visible drift, never
  silent invention). A mechanical floor test cross-checks the table against
  the live tool registry and the authoritative workbench command source.
- **Recipe gate truth + substitution fidelity (#867, P1)**: `when_param`
  gates now have total truth semantics (numeric bindings are VALUES — a
  bound `0` threshold opens the manual-thresholding branch instead of
  silently degrading to statistical; bool semantics unchanged), and
  `$params.X` substitution renders numerics through the JSON writer
  (shortest round-trip) instead of leaking `0.40000000000000002`-style
  binary expansions into operator parameters.
- **Transitive degradation with per-edge precision (#867)**: a fallback-less
  step on a dropped/skipped dependency is now DROPPED (it used to survive as
  an orphan consuming an intermediate nobody produced); a dependency that
  exists only in `params_when_skipped` never flips a healthy normal
  template. Instantiation emits a bounded `degradations` record
  (`{step, mode, reason}`) consumed by explain.
- **MapSpec condition semantics (#866, #877)**: `has(x)` is a first-class
  operand (`has(x) == false` evaluates instead of erroring exactly when x is
  absent), and NaN is unordered in comparisons (`==` false, `!=` true,
  orderings false) instead of comparing equal to everything.
- **Recipe schema versioning (M4)**: fail-closed validation of recipe
  `schema_version` (1.0/1.1/2.0); instantiated plans record
  `recipe_id`/`recipe_version` alongside the fingerprint.
- **Preflight 9.0 (M3)**: three-tier grading (blocker / warning=assumption /
  advice) — pure improvements (co-pol preference, model resolution windows)
  are advice and never flip verdicts; the preflight answer carries a safe
  **preparation table** (only deterministic data transforms:
  reproject/align/normalize/calibrate).
- **Typed intent documents (M2)**: `typedIntentDocument(intent)` — required
  facts (with why), optional facts with degradation class, expected products,
  and quality expectations derived from capability knowledge — surfaced by
  `harness:preflight` and `harness:resolve_intent`.
- **Typed context 3.0 (M1)**: per-slot `fact_status`
  (`known`/`assumed`/`unknown`) on DatasetUnderstanding; modality is stamped
  `assumed` (heuristic inference), metadata-declared facts `known`.
- **Bounded run diagnosis (M5)**: new `harness:diagnose_run` reads
  authoritative run state + persisted verification sidecars and emits
  structured repair proposals `{kind, summary, risk, rationale, action}`
  with an explicit per-run diagnose budget and typed `stop` conditions; it
  never executes repairs (Pi remains the only loop).
- **Evidence-aware retention (M6)**: bounded run summaries (verified
  artifacts, failed attempts, assumption load) with a token meter
  (12 entries / 8192 approx tokens, oldest-first eviction) recorded on the
  evidence path and surfaced by `harness:context`.
- **Explainability 2.0 (M7)**: `harness:explain` adds degradations, resource
  decisions (estimates + cleanup), failure explanation (error + failed
  steps), and reproducibility anchors (run id, plan fingerprint,
  verification sidecars).
- **Eval corpus 9.0 (M9)**: six new closed categories — `invalid_input`,
  `modality_mismatch`, `recovery`, `long_plan`, `cartography`,
  `prompt_injection` (+ `typed_contract` for the new M1/M2/M3 surfaces);
  prompt-injection cases pin that hostile metadata stays opaque data and
  never changes deterministic control flow.
- **Baseline portability repairs (needed to build on Linux/GCC; pre-existing
  master defects)**: `GDALMDArrayRead` count argument must be `size_t`
  (LP64), and `RunExecutionBridge` must mutate a local run copy instead of a
  const one.

### Cloud-Native Geospatial Data Fabric 8.0 (goal series)

- **Range-cache handler lifetime fix (P0)**: the `/vsirangecache/` VSI handler
  was registered from static storage while GDAL's `VSIFileManager::RemoveHandler()`
  deletes the registered handler — the first uninstall left a deleted object in
  use (use-after-free during the run, double free at process exit; reproduced
  with ASan on GDAL 3.13.3). Handlers are now heap-allocated per install cycle
  and owned by GDAL; re-install never re-registers.
- **Test-fixture teardown hardening**: `http_range_server`/`http_stac_server`
  destructors could hang forever when a client connection outlived the last
  request (Linux does not wake `accept()` on a closed listener). Destructors
  now wake the accept loop with a loopback connect, accepted sockets carry a
  bounded receive window, and the in-flight client is shut down on teardown.
- **Remote identity as a first-class contract (8.0)**: new
  `remoteIdentityToken()` derives a fail-closed, credential-safe identity
  token (`ri1:v1:<sha256>`) for remote inputs — non-empty only with a strong
  ETag; credential-shaped query values are stripped from the basis so
  re-signed URLs keep a stable identity. A self-contained FIPS 180-4 SHA-256
  backs the token (`src/geospatial/util/sha256.*`), validated against the
  known-answer vectors.
- **Execution-cache identity bridge activated**: the 7.0
  `execution_identity_resolver` seam (previously contract-only, no collector)
  is now installed by hosts (app, CLI) with the geospatial-backed resolver;
  unregistered remote inputs in `fingerprintInputsForOperatorParams` (generic
  and scene paths) fingerprint through the token instead of failing, and stay
  uncacheable (fail-closed) when no provable identity exists.
- **STAC datetime normalization**: Qt-free ISO-8601/RFC 3339 instant parsing
  (mixed offsets, assumed-UTC flagging for offset-less values, strict
  refusals); `StacItem` carries normalized UTC forms (wire forms stay
  verbatim); `buildTemporalSeries` orders by parsed instants with
  deterministic tie-breaks, and `buildTemporalSeriesDetailed` reports
  duplicate acquisition instants (kept, never dropped).
- **Range-cache 8.0 fault evidence**: concurrent-reader dedup byte
  accounting, adjacent/overlapping window reads, transient mid-range
  connection resets degrading to the `/vsicurl/` fallback without wrong
  bytes, changed-content-under-same-URL generation invalidation, and
  COG overview/window reads with byte accounting. `updateEntrySize` no longer
  fabricates a zero size when an Unchanged revalidation proves nothing about
  size.
- **Multidim string datetime axes**: `DimensionInfo` captures string
  coordinate axes (CF datetime labels) alongside numeric ones, with symmetric
  JSON round-trip (7.0 dropped numeric axis values from `toJson` — fixed);
  `MultidimView::resolveCoordinateIndexByString` selects by exact label or
  offset-normalized equal instant and refuses everything else; an end-to-end
  EO-cube workflow (instant selection → bounded window → `maxCells` refusal)
  is exercised over netCDF-4.
- **GeoParquet certified round-trip**: the foundation writer produces
  GeoParquet (driver-gated, create-capability checked); round-trip fidelity
  for field types, null vs empty, polygons, projected CRS and null geometry
  is test-certified on GDAL 3.13; the format profile upgrades to Certified
  with honest capability gating (GDAL `CreateCopy` into Parquet is
  unavailable in several builds and is no longer assumed).
- **Data Doctor 3.0 additions**: `cacheability` and `reproducibility`
  verdicts over the probed remote identity (advice-only), categorical
  `resampling_risk` for palette/QA/classification bands, and `multidim_axes`
  posture reporting numeric/string/bounded coordinate-axis coverage.
- **CLI**: `data identity <url> [--revalidate]` (bounded identity probe with
  provability verdict) and `data cache check <url> [--bytes N]` (bounded
  through-the-cache read with cache telemetry delta and config), both
  projection-only over the geospatial contracts.
- **Docs**: `docs/io/cloud-credentials.md` documents the provider-neutral,
  credential-safe boundary (CPL owns credentials; redaction vocabulary; the
  surfaces that must never carry credentials); `docs/io/certified-formats.md`
  and `docs/io/stac-interop.md` updated for the 8.0 behavior.

### Scientific Remote Sensing & Geospatial Algorithms 8.0 (goal series)
- **Forward Range-Doppler geocoding (`rs:sar_geocode`, package A)**: the 7.0
  backward orbit product is closed into a full geocoding chain — every DEM
  map-grid cell goes through forward range-Doppler (bounded bisection on the
  declared orbit contract) to a source SAR position, bilinear/nearest
  radiometry resampling through a byte-budgeted window (per-pixel 2x2
  fallback — never a whole-image read), and real-line-of-sight geometry:
  reference + facet incidence, real look-elevation layover/shadow classes,
  and the Ulander sin(theta0)/sin(thetaL) area factor as gamma0 RTC.
  Fixed five-band product with per-cause NoData counters; typed refusals for
  incomplete/contradictory orbit contracts, CRS-less DEMs and rotated grids.
  `tests/test_sar_geocoding.cpp`: analytic circular-orbit known answers,
  backward round-trip closure < 1 mm, independent-vector-math facet
  validation, operator E2E and refusal matrix.
- **Multi-date SAR statistics (`rs:sar_temporal_stats`, package B)**:
  per-pixel linear-domain mean/dispersion/cv over N >= 2 co-registered
  scenes with dB reporting and speckle-robust log-domain change against the
  per-pixel median baseline; declared-domain resolution with the dualpol
  rule (mixed declarations are typed refusals); minValid gating.
  `tests/test_sar_temporal_stats.cpp`: closed forms, threshold counting,
  invalid-sample bookkeeping, domain conversion, refusals.
- **Raster-vector analytics (`rs:rasterize`, `rs:zonal_stats`, package D)**:
  one shared windowed rasterization seam (`rs_raster_vector`) so burn
  semantics cannot drift between the operators. `rs:rasterize` burns
  constant or numeric-attribute values onto a reference grid (last-wins
  overlap, ALL_TOUCHED, NaN NoData); `rs:zonal_stats` computes exact
  per-(zone,band) count/nodata/min/max/mean/stddev (Welford) plus a
  budgeted exact median over zones streamed through the geospatial
  VectorReader contract with declared CRS transforms. Byte-budgeted feature
  cache — oversized vectors are typed refusals, never unbounded buffers.
  `tests/test_raster_vector.cpp`: analytic zones, window-spanning
  accumulation, sentinel exclusion, CRS84-to-UTM transforms, refusals.
- **Spectral formula drift guard (package E)**:
  `tests/test_spectral_formula_drift.cpp` pins every `rs:spectral_index`
  schema-enum index to an independent implementation of its documented
  formula and enforces schema-enum/table coverage plus the degenerate-
  denominator NaN contract — kernel constant changes now fail the suite
  until both sides move together.
- **Docs**: `docs/processing/sar-domain.md` sections 4-5 (geocoding,
  multi-date SAR statistics authority) and `docs/processing/raster-vector.md`
  (raster-vector family authority); algorithm_meta sidecars for the four
  new operators (meta drift tests extended by coverage).
- **Audit verdicts (no duplicate implementations)**: the temporal family
  (Mann-Kendall/Sen, harmonic, phenology, breakpoints, decomposition,
  anomaly, gap fill) was already implemented on master with one documented
  time-axis contract; terrain/hydrology, classification and the scientific
  contract layer were audited and recorded in
  `.planning/scientific-processing-8/CAPABILITY_MATRIX.md`.

### Professional Remote Sensing Workbench 8.0 (goal series)
- **SchemaForm 4.0**: schema-driven nested objects (recursive groups with
  per-group `required`, optional-group absence semantics, depth-capped with
  JSON-editor degradation); object arrays as repeatable item editors with
  min/maxItems gating and honest bounded import (≤256, visible truncation
  hint); dynamic enum choices via an injected `SchemaEnumProvider`
  (`x-ui-enum-source`) with free-text degradation instead of dead lists;
  async `x-ui-check` value checks (path_exists) on the bounded RsScanPool
  with 350 ms debounce, generation cancellation and teardown safety;
  accessible names/descriptions on every editor at every nesting level.
- **AssetPreviewService**: the single bounded async owner of catalog
  previews — raster thumbnails through `RasterReader::readWindowResampled`
  (Nearest overview policy), vector previews through QGIS's
  `QgsMapRendererCustomPainterJob` with a typed >200k-feature refusal; LRU
  cache (64 entries / 32 MiB) keyed by path+size+mtime+target; supersede,
  cancel and dead-receiver delivery drops (no UAF after teardown). The Data
  Manager detail pane consumes it lazily on selection.
- **Data Manager catalog scaling**: light incremental `AssetCatalogIndex`
  maintained from per-asset signals (refresh no longer re-fetches every full
  snapshot); coalesced filter box (name/source/id substring); lazy
  collection children above 50 (populate on first expand); bounded
  standalone rendering (default 20 000 rows) with a truthful truncation
  sentinel naming exact totals; selection preservation unchanged.
- **Context facts 8.0**: `SelectionContextSnapshot.hasInFlightTask` (shell-
  injected TaskCenter predicate) and `ContextFacts.hasBrokenLayer` /
  `hasInFlightTask`; `ContextRules::suggestedNextAction` — a deterministic,
  registry-anchored "what next" projection with unit-tested priority.
- Contracts documented in `docs/ui-architecture.md` Part IV (§21–§24);
  tests: `test_schema_form_4`, `test_asset_preview_service`,
  `test_asset_catalog_index`, `test_context_facts_8`.


### Dataset / Experiment / Scientific MLOps 8.0 (goal series, ADR 0143)
- **Automatic execution→experiment lifecycle wiring**: the 7.0
  `ExperimentRunRecorder` (previously called by nothing) is now driven by the
  authoritative `WorkflowRunCoordinator` lifecycle through a two-layer
  bridge — a workflow-free state machine (`ExperimentRunBridge`,
  `sicnu_experiment`) plus a thin workflow adapter
  (`sicnu_experiment_bridge`). Tracked workflow runs record truthfully as
  Created/Running/Succeeded/Failed/Cancelled/Interrupted; a resumed
  execution continues the SAME experiment record; terminal events for
  unknown executions are typed errors, never fabricated history.
- **Truthful interruption + stale reconciliation**: `markInterrupted` /
  `markResumed` on the recorder; at recording-enable time recorded
  non-terminal runs are reconciled against checkpoint evidence (flock-probed
  live owners are never touched; completed checkpoints without artifact
  evidence are reported, not closed as success).
- **MCP opt-in recording**: `run_workflow` accepts `experiment_db`,
  `experiment_id` (+ name/objective), optional `dataset_db`-verified pins
  (`dataset_version`, `split_manifest`, `model_id`, `model_digest`, `seed`);
  absent arguments leave behavior unchanged. Recorded runs are visible
  through the existing read-only `experiment:`/`reproducibility:` tools and
  CLI verbs.
- **Step-level provenance in auto-recorded runs**: per-step summaries
  (operator, status, error, output path/size/content digest) and the
  workflow definition snapshot ride the run's evidence document, bounded
  (≤256 steps).
- New tests: `test_mlops8_bridge` (lifecycle truth matrix, pins, stale
  decisions) and `test_mlops8_e2e` (real tracked pipelines recorded
  end-to-end, cancel/interrupt/resume stories).

### 🧭 Pi Spatial Scientist Harness 8.0 (goal series, ADR 0144)

- **Typed spatial context 2.0**: `DatasetUnderstanding` keeps every product
  fact in its own typed slot (`sensor`, `product_type`, `product_id`,
  `processing_level`, `acquisition_time`, `radiometric_state`), fixing the 7.0
  builder that folded all `SICNU_*` metadata into `radiometric_state` (last
  key won, so spacecraft/acquisition dates clobbered the radiometric state);
  adds sparse per-band `nodata`, `quality_masks` (cloud/QA band roles), and a
  bounded `SICNU_*` passthrough. `ContextLedger` records per-asset contexts
  with read-time stale detection (file identity) and bounded model
  contracts/readiness; `harness:context` surfaces `asset_contexts` and
  `model_contracts`.
- **Capability knowledge graph completion (Area A)**: knowledge entries gain
  a `surface` discriminator (`operator` | `spatial_tool` |
  `data_platform_tool`); the catalog now covers every registered operator
  (132, was 91) — preprocess, spectral-transform, filter/morphology, OpenCV,
  OTB families — plus the platform tool families (`cartography:*`,
  `workflow:*`, `style:*`, `template:*`, `solution:*`, model selection,
  `dataset:*`, `experiment:*`, `reproducibility:*`). Drift tests pin: every
  registry operator and every platform tool carries knowledge; tool-surface
  entries resolve against their authoritative registry; recipe `capabilities`
  chains resolve in registry + knowledge.
- **Evidence sidecars (Area F)** — the 7.0 known gap closes: harness-owned
  atomic writers beside each artifact produce `<out>.verification.json`
  (verdict, checks, expectations, quality summary, run identity) and
  run-identity `<out>.provenance.json` when the engine did not write one
  (never overwritten); `<out>.uncertainty.json` is written ONLY from
  operator-declared result facts (closed key list) — no fabrication; a
  declared-but-unwritable uncertainty sidecar is error-class. Run documents
  gain an `evidence[]` block; the Tier-B suite asserts sidecars land on disk.
- **Plans 8.0 (Area E)**: identity `pins` (datasets/model) validated against
  resolved entities at execute — mismatches block with the new stable code
  `IDENTITY_MISMATCH`; `cleanup` policy and step `role` vocabularies;
  deterministic `planFingerprint` recorded in bindings, run responses,
  compiled workflow `metadata`, and every evidence sidecar.
- **Intent & feasibility 2.0 (Area C)**: `harness:resolve_intent` reports
  `missing_facts` (demands vs known slots), `preparations` (static
  code→action table; unsafe fixes are marked, never guessed), and
  `solution_paths` (recipes serving the intent).
- **Explainability (Area J)**: new `harness:explain {run_id, plan?}` assembles
  data used, method applicability, execution facts, verification evidence,
  assumptions, and unknowns from authoritative stores only.
- **Preflight 8.0 (Area D)**: preflight documents expose `assumptions` (the
  warning-class issues); optical index intents on SAR-only inputs are now a
  `MODALITY_MISMATCH` blocker (fusion with an optical input still skips the
  SAR branch with a warning, unchanged).
- **Verification 8.0 (Area G)**: declared `expected_band_count` check;
  post-verification evidence checks recompute the verdict (FAIL-never-success
  preserved); meter trim path now reports `original_bytes` (7.0 pin was red
  on master).
- **Externalized eval corpus (Area I)**: `data/agent/evals/cases/*.json` —
  versioned, schema-guarded corpus (closed categories, `foreach` expansion,
  runtime fixtures, ≤ 400 cases) with a deterministic Tier-A runner
  (`test_harness_eval_corpus`); seeded with 63 expanded cases across
  anti-hallucination, invalid science, ambiguity, missing data, impossible
  tasks, multimodal, context continuation, map confirmation, and budget
  categories.
- **Test repairs of 7.0 master-red pins**: three `test_capability_drift`
  regression pins were red on origin/master (intent-only plan document;
  `original_bytes` never set by the meter trim; a text-file fixture failing
  `opens` before the advisory checks) — all repaired with the pins now
  asserting what they claim.
- `tests/helper_external_process.cpp` gains `<sys/wait.h>` (master did not
  compile the test helper on Linux/glibc).
### Execution Plane / Worker Runtime / Admission / Cache & Recovery 8.0
- **Admission scaling (cliff removed)**: TaskCenter admission now maintains
  incremental active-set counters through a single status-transition seam and
  orders launch candidates in an indexed ready heap (lazy serial
  invalidation, bounded per-pass scan, FIFO rotation for gate-held
  candidates) instead of rescanning and re-sorting the whole task map on
  every submit/transition; placeholder substitution and dispatch-fingerprint
  verification run once at staging. JobEngine's queue became priority
  buckets + an exclusive FIFO (pick O(log P) instead of full-deque scans).
  The 10k short-job drain drops from the recorded 83.3 s Debug baseline to
  seconds on this host, with launch order, never-starve and exclusive
  drain-then-alone semantics preserved.
- **Dynamic resource availability**: every resource-limit setter re-runs
  admission, so raised limits admit held work immediately (gates only ever
  delay launches).
- **Worker containment & liveness**: workers are bound to OS-level tree
  containment — POSIX session/process group with group-wide
  SIGTERM->SIGKILL ladders (a SIGTERM-immune helper is reaped; e2e tested),
  Windows kill-on-close Job Object assigned right after start. Workers emit
  optional heartbeat frames (15 s while a job runs, wire-compatible); hosts
  may enable a hang window (`SICNU_WORKER_HANG_TIMEOUT_MS`, default off).
- **Retry evidence**: the transient-failure classifier is a documented
  public seam; retry attempt/class and budget exhaustion are recorded in the
  task log and the unified trace.
- **Resume identity 3.0**: completed steps stamp their operator's
  implementation identity (schema + determinism grade + contract + platform)
  into the checkpoint (additive optional field); resume re-executes when the
  current identity differs or cannot be proven (fail-closed). A moved output
  whose checkpoint records a content digest is re-hydrated from the
  content-addressed pool only after the restored bytes re-prove the digest.
- **Remote identity in the execution fingerprint**: remote http(s) inputs
  resolve through a strong-ETag-only identity resolver (bounded session
  cache, TTL, no network under any lock — warmed before the scheduler lock),
  installed by TaskCenter unless a host wired its own; the token rides the
  canonical fingerprint as an additive optional field. Weak/inconclusive
  verdicts stay uncacheable.
- **Observability**: bounded trace events for admitted/held/retry/cancel/
  terminal/cache and resume served/rehydrated/operator_changed transitions
  (one relaxed atomic load when tracing is off).

### Intelligent Cartography, MapSpec & Template Platform 8.0
- **Raster NoData wired into the QGIS renderer (closes the 7.0 known
  limitation)**: `style:apply` pushes `raster.nodata` into the renderer —
  the declared `value` becomes a provider user-nodata range on the declared
  band, `transparent: false` shades nodata pixels through
  `QgsRasterRenderer::setNodataColor` (new optional `color`, default
  black); re-apply is idempotent; `buildRasterRenderer` carries the shading
  so the knowledge path and the live path agree.
- **Locator connector graphics**: `inset_maps[].locator.connector` compiles
  to a QGIS-native polyline (`QgsLayoutItemPolyline`, new LayoutService
  `line`/`polyline` item type) from the inset frame edge to the referenced
  frame's projected extent anchor; deterministic geometry; validated shape.
- **MapSpec v5 (strict superset)**: envelope `output` delivery declaration
  (`formats: png|pdf`, `dpi` 72..1200, optional `dir`) validated and
  surfaced through `cartography:compose` / Harness `confirmMapOutput`
  (compilation never auto-exports); per-item `binding` shape validation
  (string mode/layer/field/expression, bounded inline data, square ≤24×24
  matrices); `upgradeMapSpec` stamps v≤4 documents to 5.
- **Page-aware solver evidence**: `keep_with`/`avoid_overlap` refuse pins
  that would push a companion past its own page bottom with a
  `page_overflow` reason carried into `unsatisfied`/`violated`/decisions
  (violation reasons now preserve the permanent-failure cause) instead of
  silently writing off-page geometry.
- **Typography 2.0 additions**: declared `font.break_policy`
  (`none | halfwidth` — deterministic line-final CJK closing-punctuation
  compression) and `font.line_height` (leading override), consumed by the
  wrap-aware overflow rule; defaults reproduce 7.0 output exactly.
- **NoData legend QA**: new `MAP_NODATA_LEGEND` preflight rule (legend
  referencing a style that declares `raster.nodata` must mention NoData)
  with a converging repair stamping `legend.nodata` from the style; the
  compiler renders the entry as a QGIS-backed swatch composite.
- **Compose identity**: `cartography:compose` returns the rendering-free
  `structural_digest` plus `provenance` (declared template + component
  references) and the declared output block; Harness `confirmMapOutput`
  carries them so final-map confirmation identifies what was composed.
- **Chart labels**: bar/histogram/grouped-bar category labels elide
  deterministically (matching the table/series paths).
- **Visual evidence**: the `[visual][determinism]`/`[visual][golden]` PNG
  layers are verified end-to-end on Linux (real `QgsLayoutExporter`
  renders; golden references generate and compare in tolerance); docs
  drift fixed (`mapspec-reference` current-version header, NoData wiring
  claims, limitations).

### Model Runtime & Multimodal EO Inference Platform 8.0 (goal series, ADR 0143)
- **Real ONNX Runtime lane (WP-A)**: the 7.0 ORT provider is compiled and
  executed for the first time (ORT 1.20.1, CPU EP). Real execution fixed
  three latent defects: a dangling `Ort::TypeInfo` shape view in `warmup()`
  (read freed memory), the removed `AppendExecutionProvider_CUDA(int)`
  overload, and the removed `const T*` `CreateTensor` overload; cv::Mat
  head selection now requests exactly the named output. CMake discovers
  both official SDK layouts. 11 test cases (2168 assertions) run named
  N-D multi-input inference, multi-head rank-3/4 selection, dynamic shapes,
  int64/double/uint8 transport, warmup, health/memory accounting and
  in-forward cancellation (~25 ms latency); CUDA stays capability-gated.
- **Grid/CRS authority (WP-C)**: multimodal co-registration now includes
  semantic CRS equality — identical geotransform numbers under different
  CRS are refused. `alignment: "reference"` refuses CRS-less feeds. The
  runtime never warps; caller pre-alignment is recorded via feed
  `prepared_from` provenance.
- **Temporal sequence lane (WP-D)**: `temporal_collapse: "sequence"`
  (layout NCTHW) feeds the explicit rank-5 time axis; `temporal_dynamic`
  lets the feed define T; feed timestamps are validated strictly
  increasing; per-frame quality masks follow NoData semantics across the
  whole window. `rs:infer` gains `named_inputs[]` (paths, bands,
  timestamps, quality masks, prepared_from) and local STAC collection
  expansion; remote STAC refuses instead of silently fetching.
- **Device planner 2.0 (WP-B)**: `DevicePlacementPolicy` (LowestFitting |
  LeastLoaded) placement knob plus `deviceReport()` per-device pressure
  snapshot; admission and the bounded pressure valve unchanged.
- **Pre/post completion (WP-E)**: `postprocess.class_mapping` remaps model
  classes to product classes in labels products (injective, non-negative,
  arity-checked; palette keyed by product ids).
- **Provider resilience (WP-F)**: python worker handshake capability
  negotiation (max_rank/multi_input/dtypes replace defaults); ONE
  respawn + replay per session after a mid-exchange worker death
  (live-but-stuck workers are never restarted — a request is never replayed
  into a live worker and there are never two delivered responses); exhausted
  restart budget is a typed ProviderCrash.
- **Provenance sidecars (WP-G)**: every published raster inference product
  carries `<output>.prov.json` (model identity/digest, backend/device,
  per-input grid+CRS verdicts, execution counters, band semantics)
  published through the governed staged-rename path; sidecar failure
  removes the product.
- **Performance evidence (WP-H)**: ORT cold/warm session acquire 21.9/1.2 ms,
  named N-D forwards ≈ 23k/s, in-forward cancel latency 24.9 ms
  (`benchmarks/model-runtime-4.json`, schema `model-runtime-bench-ort/1`).

### Cartography Knowledge, Template & Recipe Platform 6.0 (goal series, ADR 0135)
- **Declarative correctness fixes**: single-item `fit_content` no longer
  discarded (#781); QGIS rule-based renderers compile declared rules as
  siblings under a symbol-less root (plus bounded nested sub-rules) instead
  of inverting the hierarchy (#782); recipe gate degradation propagates per
  branch along declared `inputs` wiring instead of a recipe-global flag
  (#784); condition pruning accepts an external runtime context without the
  redundant embedded `condition_context` (#802); condition `and`/`or`
  evaluate both operands so evaluation errors never hide behind
  short-circuit and bare literals are rejected at validation (#804); token
  references resolve through multi-hop alias chains with cycle detection
  (#815).
- **Bounded constraint-graph solver (#805)**: anchors, size clamps and all
  13 constraint kinds resolve through normalize -> dependency graph (cycle
  detection) -> propagation -> bounded relaxation (<= 24 passes) ->
  collision handling -> scoring -> convergence report. Consistent layouts
  converge to declaration-order-independent geometry; contradictions and
  non-convergence are reported with the constraint ids involved; the result
  adds `constraints_total`, `passes`, `converged`.
- **Composable components (C)**: bounded role-qualified `children[]`
  grammar (depth 1, <= 16, unique roles) with materialization onto MapSpec
  items (item children win per role); shipped legend components model
  title/classes/ramp/nodata/footer.
- **Template taxonomy (D)**: closed task/medium/purpose facet vocabularies,
  parameterized page `variants`, explainable faceted search
  (`searchTemplates`/`TemplateRegistry::search`, `match.reasons`), all 56
  shipped templates annotated; `cartography:list_templates` gained
  `medium`/`purpose`/`keyword` filters.
- **Style knowledge (E)**: `applicability` surface (value domain, band
  count, modalities) with `checkStyleApplicability`; multiband band-range
  refusal; semantically wrong renderers are reported, never silently
  applied.
- **Recipe knowledge (F)**: decisionable metadata (capabilities,
  applicability, presets, limitations, expected_artifacts, quality_gates)
  validated at load; `when_slots` conjunction gate; declared outputs of
  gate-dropped steps filtered to keep plans valid; new
  `harness.flood_mapping` exemplar (optical/SAR/fusion branches).
- **Solution explainability (G)**: `solution:search` hits carry
  `match.reasons`; the envelope explains up to 10 rejections with reasons.
- **Cross-layer drift checks (H)**: `test_knowledge_drift` mechanically
  validates recipe->operator, solution->recipe/template/style,
  template->component, style->token-set and children->component references
  across the shipped catalogs.
- **Preflight & repair 6.0 (I)**: `MAP_STYLE_REF_UNKNOWN`,
  `MAP_STYLE_DATA_MISMATCH`, `MAP_UNCERTAINTY_NOTE_MISSING` semantic rule
  families; solver diagnostics surface through
  `MAP_CONSTRAINT_UNSATISFIABLE`.
- **Visual/structural matrix (J)**: constraint-heavy double-compile
  structural-hash determinism and conditional-branch compile tests join the
  existing PNG-determinism/geometry fixture harness.

### Scientific Computing & Data Foundation 6.0 (goal series)
- **P0/P1 scientific correctness remediation (23 tracked issues)**:
  Minnaert regression slope no longer inverted (k = +m; #773) with
  physically valid synthetic scenes (#806); D8 flow accumulation keeps DEM
  NoData out of the routing graph and writes the sentinel (#783); SAR
  terrain geometry consumes the antenna LOOK AZIMUTH, derived from flight
  heading + `lookDirection: right|left` or an explicit `lookAzimuthDeg`
  (#785), with `SICNU_SAR_LOOK_AZIMUTH_DEG` output metadata and split
  heading/look vocabulary; SAR speckle queries per-band NoData sentinels
  (#803).
- **Canonical scientific contracts (Foundation 6.0, Milestone B)**: new
  `processing/contracts/scientific_contracts.h` — the numeric domain
  (DN-scale vs unit reflectance) resolves ONCE PER RASTER from declared
  `SICNU_NUMERIC_SCALE` metadata or a bounded decimated whole-raster probe,
  is logged with evidence and reported in operator results (#801 tile-boundary
  seams removed from rs:spectral_index and rs:temporal_index_series);
  explicit-regime kernel variants (`eviUnit/eviDn/...`) replace per-tile
  regime guessing in streaming loops.
- **Dataset split/leakage hardening (#775, #786, #787, #788)**: spatial
  blocks are atomic split units; ratio targets use Hare-Niemeyer
  largest-remainder with zero-ratio pinning; spatial-buffer vetoed samples
  no longer starve Validation; leakage-audit spatial hashing is injective
  across negative coordinates.
- **Experiment integrity (#774, #789, #811)**: dataset deletion commits its
  transaction (no leaked SQLite write lock); the reproduction bundle
  re-applies secret filtering at the export boundary and masks
  secret-shaped parameter keys; run upsert validates inside BEGIN IMMEDIATE
  (no TOCTOU).
- **Geospatial I/O boundedness & credential safety (#776, #790, #791, #807,
  #808, #809, #810)**: URI display() redacts token-only userinfo and
  credential-shaped queries for every scheme, with an expanded denylist;
  readBlock pads edge blocks to the uniform blockSize() contract; readWindow
  enforces a 1 GiB byte budget (typed error, never bad_alloc); group publish
  backs up and restores the main file; POSIX cross-device publish falls back
  to copy+fsync+atomic rename; remote probes run under bounded HTTP
  timeout/retry config.
- **Test integrity (#806, #814, #816, #817)**: physically valid topo test
  data + inversion refusal; numerical composition-solver assertions with
  declared tolerances; a full readBlock/iterateTiles contract suite; spatial
  block-isolation assertions; new `test_scientific_contracts` target.

### Professional Remote Sensing Workbench 5.0 (goal series, ADR 0134)
- **WorkbenchHost / IWorkbench**: every professional workspace (map, layout,
  classification, georef I2I/I2M, OBIA) registers as a workbench with a
  uniform lifecycle (activate/deactivate, dirty query, close semantics,
  selection/command context). Session windows stay dedicated top-level
  surfaces (external benches) - no MDI, no compute moves. A checkable
  workspace switcher section landed in the window menu.
- **SelectionContext**: one debounced (<=150 ms) projection of "what the user
  is operating on" - canvas current layer, layer-tree selection, Data
  Manager asset selection, governance entity selection, active workbench.
  Pure ContextRules map snapshots to capability groups (raster/vector/
  SAR/edit/result/asset) and human-readable unavailability reasons.
- **CommandRegistry 5.0**: one definition per capability (single handler,
  availability predicate, canonical shortcut with duplicate rejection,
  destructive flag, explain hook). ~50 shell commands registered; ribbon
  map-tab buttons and the layer-tree context menu now project registry
  commands (enablement + reasons shared with the menu host), the layer menu
  is uniformly Chinese, and a new layer.attributeTable command landed.
- **Command palette**: keyboard-first searchable surface over the whole
  registry (fuzzy rank, bounded rows, recent commands via QSettings,
  unavailable entries visible with reasons, no handler bypass).
- **InspectorHost**: sectioned inspector following the selection context
  (lazy population, stale cancel, placeholder for empty selection) with
  built-in General/Metadata layer sections in a new inspector dock.
- **InteractiveSession contract (batch 1)**: shared lifecycle surface
  (dirty, in-flight compute, cancel through the TaskCenter seam, close
  confirmation) + classification lab adapter and window probes
  (isSessionDirty/hasInFlightCompute/cancelInFlightCompute).
- **Data/Results surfaces emit selection**: DataManagerPanel gained
  assetSelectionChanged, WorkspaceBrowserPanel gained entitySelectionChanged
  - both now feed the shell context projection.
- **Windows fresh-build fixes found by this track** (each verified):
  plugin_loader.cpp raw ::dlsym routed through the findSymbol seam;
  WorkflowRunCoordinator missing notifyRunStateLocked/runStateChanged
  declarations (PR #764 shipped a broken header); external_tool_operator
  32-bit-long jsoncpp assignment now an explicit Json::Int64 cast;
  vestigial include of main.moc removed (AUTOMOC hard-fails on the
  dangling include with no Q_OBJECT type in main.cpp).
- **Tests**: six new contract binaries - test_workbench_host,
  test_selection_context, test_command_registry, test_command_palette,
  test_inspector_host, test_interactive_session_contract (all green
  offscreen), with the 4.0 guardrails (theme parity, shortcut conflicts,
  task-center thin-client, schema form, layer bridge, workspace wiring,
  data manager) still green.
- **Docs**: docs/ui-architecture.md Part II, ADR 0134,
  .planning/professional-workbench-5/ audit + models.

## [Unreleased] - 2026-09-07

### 🤖 Model Runtime & AI Inference Platform 4.0 (goal series, ADR 0130)
- **Manifest 4.0 identity**: `id`/`model_version`/`license`/`source`/`manifest_version` fields; the artifact's SHA-256 content digest is always computed and anchors session identity (same path, different bytes never share a session); `runtime.device` token (`cpu`|`cuda`|`cuda:N`|`auto`).
- **Unified runtime contract**: `IModelRuntime` gains warmup/cancel/health/memory-estimate; deterministic device resolution (`auto` = lowest fitting CUDA device, else CPU); structured failure classification (OOM/cancel/shape/corrupt) driving the OOM ladder.
- **Authoritative tiler**: atomic publish (same-dir stage + previous-output backup + restore on failure) for raster and vector outputs; OOM retries batches tile-by-tile (batch=1 is terminal with a diagnostic); memory stays O(batch x tile); a 100k x 100k logical raster runs as bounded windows.
- **Declarative postprocess**: `output.format` (`labels` argmax raster + palette / `mask` / `confidence`); `output.detection` decode contract (v5/v8 layouts, NMS tile dedup, georeferenced GPKG/GeoJSON/SHP); unimplemented knobs keep failing loudly.
- **Authoritative registry**: `registerManifestJson`/`unregister`/`inspect`/`validateManifestJson`/`resolve(id@version)`/`health` on `ModelCatalog`; all surfaces reference models by stable id.
- **One execution seam**: `runModelInference` serves `rs:infer` (unchanged payload keys), `rs:segment`, `rs:detect`, `rs:embedding`; bounded session pool (LRU + idle eviction + per-key release + stats).
- **Failure matrix + benchmark**: 14 dedicated failure/device/pool/registry tests (corrupt bytes, OOM ladder, mid-run cancel/crash, disk-full, removed artifact, 100k logical extent, concurrent pool bounds); env-gated benchmark (cold/warm load, tiles/s, pixels/s, RSS, cancel latency -> benchmarks/model-runtime-4.json).
- **Docs**: docs/models/model-manifest.md, docs/inference/ (runtime architecture, tiled inference, device & memory policy, backend compatibility, pre/post reference, authoring guide), ADR 0130.

### 🧭 Pi Spatial Scientist & Agent Harness 4.0 (goal series, ADR 0130)

Pi stays the generic agent foundation (ADR 0122); this series makes ExpRS the
complete geospatial harness around it: stable contracts instead of prose,
deterministic science gates instead of LLM judgment, one authoritative engine.

- **Harness module (`src/agent/harness/`)**: error taxonomy, tool taxonomy +
  manifests, entity resolution, typed context, scientific preflight, plan
  model/compiler/estimates, verification, plan runner, recipes — all exposed
  as `harness:*` tools through the unified catalog (MCP allow-list and the Pi
  bridge categories extended).
- **Stable error taxonomy**: closed code table (`DATASET_NOT_FOUND`,
  `BAND_ROLE_UNRESOLVED`, `CRS_MISMATCH`, `GRID_MISMATCH`,
  `INVALID_RADIOMETRY`, `INSUFFICIENT_MEMORY`, `MODEL_INCOMPATIBLE`,
  `EXECUTION_FAILED`, `CANCELLED`, `OUTPUT_INVALID`, `MAP_PREFLIGHT_FAILED`,
  + harness-internal codes) with category / retry class / recoverable /
  suggested actions; legacy codes normalize into it.
- **Tool manifests (Phases 1/2/14)**: every catalog entry carries a bounded
  `harness` block — taxonomy `domain.action`, risk class, side effects,
  resource hints, cancellability, preconditions, expected artifacts — derived
  from `AgentMetadata` + a namespace risk table; `outputSchema` now reaches
  `tools/list` / `get_tool_schema`.
- **Dataset grounding (Phases 4/19)**: `EntityResolver` resolves `asset-N` /
  governed UUID / path / display name against authoritative registries;
  ambiguity returns `ENTITY_AMBIGUOUS` with candidates, unknown returns
  `DATASET_NOT_FOUND`. `spatial:understand` returns a typed
  DatasetUnderstanding document with deterministic single-scene modality
  inference (sar / optical / dem).
- **Typed spatial context (Phase 3)**: `harness:context` with content-hashed
  revisions — unchanged revisions short-circuit to `{unchanged:true}`.
- **Deterministic scientific preflight (Phase 5)**: intent rule packs —
  `ndvi` (NIR/Red by role or wavelength window, radiometry, NoData), `change`
  (CRS/grid/size/resolution/radiometry), `sar_change` (modality,
  polarization, calibration domain, grid), `classify` (training slots),
  `phenology` (ordering/roles) — over inspected facts; `blocked` vetoes
  execution and cannot be overridden by the model.
- **Plan lifecycle (Phases 6/7/8)**: AgentPlan v2 (goal/intent/inputs/steps/
  outputs/verification/map_output; v1 accepted) validates with typed issues
  and compiles to WorkflowDefinition JSON — the single bridge into
  `WorkflowRunCoordinator` -> `TaskCenter`; per-step + aggregate RAM
  estimates before submission; recipe step gates (`when_slot` /
  `when_param`) compile to engine DAG dependencies.
- **Automatic output verification (Phase 9)**: `PASS / PASS_WITH_WARNINGS /
  FAIL` per artifact (existence, openability, CRS, dimensions, finite/NoData
  fractions, class domain, non-empty, provenance) and for the whole run;
  FAIL forces run status `failed` — there is no false-success path.
- **Final map confirmation (Phase 10)**: map-producing plans get layout
  presence checks and a MapSpec compose -> preflight -> bounded repair loop
  through the existing cartography seams; export only on non-FAIL.
- **Structured run results + bounded retry (Phases 11/13)**:
  `harness:run_status` reports the real engine state, per-step results, and
  verification verdicts; a transient failure may auto-resume exactly once via
  the engine's own resume (completed steps never re-run).
- **Scientific recipes (Phase 16)**: five metadata recipes under
  `data/agent/recipes/` (optical vegetation, optical change, SAR change,
  land cover, phenology) instantiate plans from bound slots; operators stay
  the only algorithms.
- **Pi subagents (Phase 17)**: role cards in `pi/roles/` (data-inspector,
  remote-sensing-planner, scientific-reviewer, cartography-reviewer,
  result-verifier) with a single-writer rule; bridge default categories now
  include `harness,layout`.
- **Harness evals (Phases 18-20)**: `tests/test_harness_evals.cpp` — nine
  deterministic cases covering six RS scenarios (NDVI and optical change
  executed end-to-end through the real engine on synthetic GeoTIFFs; SAR /
  classification / phenology / paper-figure contract grades), typed-failure
  anti-hallucination checks, FAIL-never-success, and token budgets (measured:
  context 2411 B / cap 256 KiB, error catalog 1729 B / cap 8 KiB,
  50-tool manifest page 12501 B / cap 64 KiB;
  `benchmarks/harness-token-budgets.json`).
- **Docs**: `docs/agent/` gains spatial-scientist-architecture,
  tool-contracts, scientific-preflight, result-verification,
  evaluation-suite, workflow-integration, pi-adapter; ADR 0130.

### 🔌 Plugin SDK, Isolation & Extension Ecosystem 4.0 (ADR 0130)
- **Safe unload lifecycle (#747)**: one ordered unload seam — arm the execution-barrier drain (new dispatch refused with a typed failure), bounded wait for in-flight executions (`SICNU_PLUGIN_UNLOAD_TIMEOUT_MS`, default 30 s, shared deadline at shutdown; timeout refuses with `E4005 PluginInUse` and keeps the plugin loaded), release UI contributions through a shell sink, revoke registrations (including cached model-runtime sessions), `shutdown()`, delete, `dlclose` last. Owner-scoped RAII execution leases cover operator run, agent-tool execute, model-runtime factory/infer paths, and the direct RSOperatorRegistry path (JobEngine/workflow) through lease-holding operator wrappers; after unload the barrier entry stays closed under a bumped generation so stale handles refuse instead of calling unmapped code. GUI exit unloads plugins before QApplication destruction (CLI `ShutdownGuard` parity); `unloadAll` leaves a still-busy plugin mapped for process exit instead of forcing it out.
- **UI reverse ownership (#747)**: plugin docks/menu actions/preferences pages attach and release through `ExprsPluginShellUi`; plugin-created widgets/actions are detached AND deleted while the binary is still mapped, including detaching a settings page from an open Preferences dialog.
- **Real enable/disable round-trip (#755)**: disable = unload (+ `setEnabled(false)` only when the unload succeeded); enable = load + re-attach — no restart. A fresh load reopens the plugin's execution-barrier entry under a new generation (pre-unload handles stay invalid) and reinstalls manifest-declared contributions, including the atomic-catalog adapters revoke removed; the CLI `plugin enable/disable` implements the same contract. `py:` algorithms are revoked on Python plugin unload (host bridge removes catalog/registry entries; the worker daemon pops the plugin's executors); reload re-registers cleanly with no dead entries or duplicates.
- **Entrypoint containment (#756)**: `exprs::PathPolicy` — manifest `entrypoint` must resolve to a regular file inside the canonical plugin root; absolute paths, `..` components and symlink escapes rejected at validation (`E3007`) AND re-checked immediately before mapping (validation→load TOCTOU closed).
- **Workspace effect policy (#757)**: with `SICNU_MCP_WORKSPACE` set, `ExternalProcess::run` refuses before spawn (`E5005 workspace_escape`) when the resolved working directory, an argv path (except argv[0], resolved against the child's working directory), or a manifest env value escapes the workspace; the owning plugin's directory and the operator temp work directory are accepted extra roots. Declared output publish targets are gated at the operator layer. Documented honestly as a path policy, not an OS sandbox.
- **SDK portability by design (#748)**: `sicnu_sdk` is `std::filesystem`-based (discovery, package, validator, registry index); the loader uses `LoadLibraryW/GetProcAddress/FreeLibrary` on Windows and `dlopen` elsewhere. `ExternalProcess` on Windows is a typed "not supported" refusal — documented limitation, no untested claims.
- **Conformance kit (milestone J)**: `sicnu_geo_rs_cli plugin test <dir>` — PT_MANIFEST / PT_COMPAT / PT_CONTAINMENT / PT_LOAD / PT_REGISTER / PT_REVOKE / PT_ROUNDTRIP with structured JSON output.
- **Scaffolding (milestone I)**: `scripts/exprs_new_plugin.py` generates conformance-shaped plugins for all seven contribution kinds.
- **New state**: `Quiescing` appears in plugin records while an unload drains; refusal restores `Loaded`.
- **Tests**: barrier suite, unload-refusal integration, containment (validator + loader TOCTOU + swap-after-validate), sandbox policy matrix, python register→unload→absent→reload round-trip.

### 🛡️ Data Plane, Runtime, Governance & Reproducibility Reliability 4.0 (goal series, ADR 0130)
- **Governed-state data-loss invariants (#746)**: a v3 project can no longer be silently rewritten as v1 — the governed document is cached on read (even with the governance store unavailable) and re-persisted on save; a save probes store integrity (`PRAGMA quick_check`) and falls back to the cache when the store is corrupt; the cached document and v3-seen mark are cleared on project transitions (no cross-project bleed); a state that cannot produce the governed document fails the save with `workspace.downgrade_refused` instead of dropping state silently.
- **Snapshot consistency (#751)**: `GovernanceStore::checkpointForBackup()` folds the WAL (`PRAGMA wal_checkpoint(TRUNCATE)`) before the copy; a snapshot refuses with a checkpoint diagnostic when the checkpoint fails; sidecars are copied only defensively; `busy_timeout=5000` now applies to every connection (read-only ones included).
- **Explicit restore diagnostics (#752)**: `fromProjectJson` aggregates every failed upsert into `workspace.restore_failed` with per-entity counts; read-only (newer-schema) stores surface `workspace.store_read_only`; the project document wins on the next save.
- **SQLite store hardening (#758 1–4)**: every `COMMIT` checked with rollback-on-failure; unchecked single-statement writers (`addTag`, `linkRunOutput` → `Result<void>`, `upsertPathMapping`, `clearOutgoingLineage`) verify `step()` and report typed failures; alias ownership is collision-checked symmetrically (`store.alias_collision`, existing owner kept); `project:summary` reports real `COUNT(*)` totals (`entityCounts()`); bulk read paths reuse prepare-once statements (100k mirror no longer pays 2–3 prepares per row).
- **Reference-safe artifact identity (#758 5–7)**: pool eviction keeps content-addressed objects that live records still reference; incremental storage accounting removes the per-store objects-dir tree walk; asset removal deletes only the removed asset's own lineage edges (downstream provenance survives); `ReproBundleExporter` no longer const-mutates caller options.
- **Cache correctness under external mutation (#749)**: registered (non-chained) inputs are stat-bound into cache entries and re-validated at lookup; small registered inputs carry a content digest in the execution fingerprint (contract-v2 `lazyContentDigest`, `SICNU_CACHE_INPUT_DIGEST_MAX_MB` budget, default 64 MiB) so same-size/same-mtime rewrites miss; a bounded `DataManager` file watcher (`SICNU_DATA_WATCH_LIMIT`, default 4096) advances revisions through `notifyExternalContentChange`.
- **Crash-resume artifact identity (#750)**: step checkpoints record a completion identity (size+mtime always, SHA-256 within `SICNU_RESUME_DIGEST_MAX_MB`, default 256 MiB); the resume gate re-verifies and re-executes mismatched or unverifiable (legacy) outputs — foreign bytes are never fed downstream as a resumed result.
- **Truthful governance run states (#754)**: `WorkflowRunCoordinator` exposes a run-state observer (Running/Completed/Failed/Canceled/Interrupted) bound by `ProjectContext` to `WorkspaceService::recordRun`; the mirror stops fabricating `state="Completed"`; orphan results include outputs anchored only by failed/canceled/interrupted runs.
- **ImportCenter cancellation (#753)**: cancel now stops registration at the next batch boundary with a truthful partial tally.
- **Worker runtime**: `LocalWorkerPool` — bounded warm pool of isolated operator workers (handshake health checks, per-job timeout, cancel escalation, crash → typed error + replacement, lifetime recycling, telemetry, safe shutdown), shipped as a tested seam with production wiring as tracked follow-up; `runInLocalWorker` job ids made collision-free.
- **Fault matrix**: `docs/architecture/FAULT_MATRIX_4.md` — 24 failure rows (corrupt DB, hot WAL, failed COMMIT, killed worker/workflow, stale checkpoint, external replacement, cancellation, project switch, …) with expected safe behavior + covering tests; 100k scale contract re-verified after hardening (ingest ~1.1 s, paged query 76 ms, facet 5–22 ms, 1000 lookups 39 ms, 10k bulk tag 15 ms).

### 🗺️ Cartography Components, Templates & Design System 4.0 (goal series, ADR 0130/0131)
- **Design tokens**: versioned token sets (`data/cartography/tokens/`, `TokenSetRegistry`) — typography hierarchy with CJK fallback chains, spacing/lines, semantic/status colors, colorblind-safe Okabe-Ito qualitative + ColorBrewer sequential/diverging palettes, furniture metrics, chart defaults; `print`/`screen` medium variants; `scientific-light` (default) and `scientific-dark` (screen) shipped. Total, pure resolution (`resolveTokenSet`); the compiler maps tokens onto QGIS label fonts/colors, chart painter options and colorbar palette stops. Precedence pinned by tests: item fields (incl. template slot content drafts) > component variant > component defaults > tokens > built-in.
- **Component library 4.0**: schema v2 (`version`, `variants[]`, item-shaped `defaults`, `data_bindings`, `validation` hints, `compatibility`) and 47 descriptors (from 10 seeds) across 15 categories — titles/text, categorical/continuous/grouped/uncertainty/change-transition/raster-class legends, sequential/diverging/discrete/log/asymmetric/SAR-dB/probability colorbars, five QGIS scale-bar styles + dual-unit, three north arrows, graticule/metric grids, primary/comparison/small-multiple map frames + locator inset, bar/line/area/scatter/histogram/pie/time-series/class-area/confusion-matrix/metric-card charts (new `stacked_bar`, `matrix`, `metric` painter kinds), publication furniture. `source_component` references now resolve at compile time with the documented precedence; unknown refs surface as `MAP_UNKNOWN_COMPONENT` and repair strips them.
- **Template library 4.0**: 50 task-oriented templates (from 8) with single-inheritance `extends` page families (A4/A3, portrait/landscape, 16:9 screen, dark presentation, atlas map-series sheet) — classification/LULC, change + before/after, SAR backscatter/change, vegetation/water-flood/terrain/slope/crop/forest/urban/road/heatmap/time-series/uncertainty/accuracy/burned-area/snow/ship/night-lights/soil-moisture/cloud, scientific publication, report page, operational sheet, choropleth, multi-panel, locator. Slots carry item-shaped `content` drafts and component refs; layout generator rules (margins, no furniture/frames collisions) drift-tested: every template instantiates → validates → repairs → passes → compiles.
- **MapSpec 2.0 (additive)**: `style` block; item `anchor`/`min_size_mm`/`max_size_mm`/`z_index`/`page`/`binding`; `slots[]`; typed `constraints` (align/match_width/match_height/stack/distribute); `pages[]` (≤10); `page.atlas` hook (`QgsLayoutAtlas`); `page.margin_mm`. Strict validation, idempotent v0→v1→v2 migration, extract() fidelity via stamped `semantic_role` (v1 bold-heuristic misclassification removed).
- **Composition solver**: deterministic pre-compile pass (`resolveComposition`) — anchors, size clamps, constraints solved once each in declared order; mutates geometry only; unsatisfiable outcomes reported, never silently moved. Runs inside compile and the repair loop.
- **Preflight/repair maturation**: rule catalog (machine-readable via `preflightRuleCatalog()`/`cartography:list_rules`) adds title/source-note/label text overflow (platform-independent CJK-aware estimator), declared-margin violations, legend density, byte-identical-duplicate furniture (content-safe removal only), invalid chart bindings, unbalanced multi-map frames, inset placement, unknown component refs, unsatisfiable constraints. Repairs deterministic and bounded; the repair loop converges byte-identically (test-pinned).
- **Visual regression harness**: deterministic render harness over an 8-scene benchmark set (classification, change, time series, SAR, publication, multi-panel, dense legend, CJK title) — SHA-256 render determinism, geometry contracts separate from pixels, opt-in out-of-tree golden references (25% downscale, mean-abs-diff < 12); no binary fixtures committed.
- **Agent tools**: new `cartography:list_token_sets`, `cartography:get_token_set`, `cartography:validate`, `cartography:list_rules`, `cartography:catalog_index`; `compose`/`preflight` now solve and echo the resolved composition. Both acceptance intents (land-cover page with locator + class chart; before/after change page with transition legend + uncertainty note) run end-to-end in tests without manual coordinates.
- **Docs**: `docs/cartography/` — MapSpec 2.0 reference, component/template/token guides, preflight rule catalog, visual-regression methodology, generated gallery (`gallery.md` + `data/cartography/index.json`, drift-tested), migration notes, QGIS-backed limitations; ADR 0130/0131.

### 🖥️ Desktop Workbench & Unified UX 4.0 (goal series, ADR 0130–0133)
- **Unified shell**: 工作区治理 dock is now wired to the project `WorkspaceService` (previously created inert) and refreshes on store open/reopen; window title shows `<project> — SICNU GEO RS` with a dirty marker; ribbon collapse state persists; 遥感 (ADR 0099) is the single menu entry for product preprocessing/spectral/change/fusion/terrain — 栅格/分析 keep only unique entries; dead `TaskCenterDock`/`MosaicPanel` panels and the zombie `BandCompositionRail` chrome removed with their tests.
- **Schema-driven operator UI**: `SchemaFormBuilder` gains schema-validated forms (required/range/minItems/color/JSON checks, inline error marks + summary line, Run gating), new field kinds (vector, governed-asset selector with stable ids, ModelCatalog selector, CRS via `CrsSelector`, color picker, JSON editor), accessible names from schema labels, and advanced sections that collapse but stay reachable. Operator schema defaults are the single source of truth (e.g. rs:pca dialog now defaults to the schema's 0 = all bands instead of a hardcoded 3).
- **Thin-client convergence**: dialog kernels promoted verbatim to operators — `rs:band_ratio` (ratio | IHS), `rs:extract_bands`, `rs:contrast_stretch`, `rs:image_enhancement` (stretch/filter/ratio-IHS/speckle, tile-streamed), `otb:bundle_to_perfect_sensor`, `gdal:pansharpen`; the band-ratio/extract/contrast-stretch dialogs, the enhancement panel and the fusion CLI paths now submit through the Task Center seam; batch processing resolves `rs:` ids through `RSOperatorRegistry` (adapter bypass removed); a source-scan guardrail bans inline raster kernels in dialogs. IHS outputs now mask NoData to NaN (panel #380 semantics shared with the new operator).
- **Task/result UX**: `RsJobPanel` groups pipeline steps under their parent task (expanded by default) and gains a structured 结果 tab; the shared `RsResultSummary` widget renders status/context, key metrics, warnings and double-click-to-map artifacts in `TaskPanelHost` and the job panel; 工作区治理 rows open on the map via the Data/Display seam.
- **Design tokens**: `src/app/design_tokens.h` (`SicnuUi::Tokens`) becomes the single C++ owner of semantic/status colors, spacing, icon and type sizes; RsJobPanel, the georef task list and `applyDarkPalette` converge on it; `test_theme_selector_parity` now enforces QSS↔C++ token sync.
- **Keyboard/a11y**: `test_shortcut_conflicts` pins that no two actions in the shell action host claim the same key sequence.
- **New docs**: `docs/ui-architecture.md` (information architecture, form contract, task/result contract, extension rules); tests: `test_workspace_browser_wiring`, `test_rs_band_tools_operators`, `test_schema_form_builder_v2`, `test_rs_result_summary`, `test_shortcut_conflicts`.

### 🔬 Scientific Algorithms & Processing Foundation 4.0 (goal series, ADR 0130)
- **Issue #759 fixed**: `rs:temporal_breakpoints` RMSE now divides the segment RSS by valid (finite) observations only — NaN gaps no longer understate the error; `BreakpointResult` exposes `validCount`, and an all-NaN series reports NaN instead of a fictitious `0.0`. Hand-derived regression tests (√3 case) pin it (`temporal_fit.*`).
- **Non-parametric trend**: new `rs:temporal_sen_trend` operator — Sen's median pairwise day slope with the tie-corrected Mann-Kendall test (Gilbert 1987; continuity-corrected z, two-sided erfc p-value), NaN contracts for < 3 valid observations and duplicate instants, bit-exact grade; writes slope/intercept/z/p_value/n bands plus `significantPixelFraction` (`temporal_fit.h`, `rs_temporal_sen_trend_operator.*`).
- **One NoData policy**: `processing/algorithms/nodata_utils.h` centralizes declared-sentinel resolution (`bandNoDataSentinel`, NaN when undeclared) and exact float-cast validity (`isNoDataValue` — epsilons forbidden); adopted across the seven `rs:sar_*` operators, SAR calibration's incidence raster, and `rs:kmeans_classification` (which previously epsilon-dropped values near the sentinel). Pinned by `test_nodata_utils`.
- **Typed grid refusals**: dNBR refuses CRS/geotransform-mismatched post-fire rasters (previously dims-only — wrong locations sampled silently); SAR calibration refuses grid-incompatible incidence rasters; both reuse the shared `compareGrids` service (ADR 0066/0098).
- **Determinism-grade truthfulness (ADR 0124)**: `rs:ndvi/evi/ndwi/savi/ndbi/mndwi` declare `bit-exact`, matching their `rs:spectral_index` facade for the identical streaming kernel.
- **Shared change kernels**: `ChangeDetection::cvaMagnitudeBip` (the streaming CVA loop moves under the same NaN-policy owner as the per-band kernel) and `ChangeDetection::histogramBin` (one fixed-range binning convention for Otsu/Kittler/percentile and the streaming change-mask histogram).
- **Validation framework**: `docs/processing/` policy pages — numerical tolerance grades (exact / bit-exact float / tolerance, tied to ADR 0124), the ten-fixture taxonomy per family, the valid-observation denominator rule, the sample-vs-population variance table, grid/resampling refusal policy, radiometric scale/offset policy, and the temporal per-operator semantics reference with citations (Gilbert 1987, Sen 1968).
- **Validation tests added**: SAR pure-conversion IEEE NaN/domain-edge contracts; `rs:threshold_raster` first numeric known-answer test (manual at/above + 255-NoData + valid-observation counting); streaming `rs:endmember_extraction` pinned to the full-scene PPI kernel (identical indices and PPI counts — the RNG contract is now test-enforced).
- **Build fix**: `tests/test_layout_tools.cpp` restored the anonymous-namespace opener missing from master HEAD (fresh builds failed).
- **Deliberately deferred**: full-range-Doppler SAR terrain correction (the plane-fit RTC keeps its honest name), per-scene quality weighting for all temporal statistics, and consolidation of the atmospheric-correction percentile variants — each documented in ADR 0130 with rationale.

## [Unreleased] - 2026-09-05

### 🗂️ Project Workspace, Data Governance & Reproducibility Platform 3.0 (goal series, ADR 0129)
- **Stable domain identities**: `sicnu::workspace` strong ids (Workspace/Dataset/Result/Experiment/SmartCollection/Export) with entity revisions and lifecycle vocabularies (legal result transitions draft→validated→approved/superseded/archived); paths are storage locators, never identity (`data/governance/governance_types.h`).
- **Governance store**: single SQLite WAL index (`<project>.governance.db`, schema v1, forward read-only tolerance) mirroring DataManager assets with enrichment (SHA-256 content fingerprint, sensor, modality, CRS, band roles, availability), plus datasets, results+inputs+artifacts, runs, experiments, cycle-safe recursive-CTE lineage edges, smart collections, exports, path mappings, paged faceted queries and an append-only audit log (`data/governance/governance_store.*`).
- **Project Format v3**: `<sicnuDataManager version="3">` keeps v1 blocks byte-compatible and adds one `<workspace>` JSON block; v1 files migrate in memory (full mirror, non-destructive read) and upgrade on next save; unknown sections reported then skipped; a downgrade guard re-persists the cached document when the store is unavailable (`app/data_project_serializer.*`).
- **Atomic crash-safe save**: `QgsProject::writeProjectFile` writes a temp file in the target directory, fsyncs and POSIX-replaces the target — a crash leaves the old or the new file, never a truncated one (`core/project/qgsproject.cpp`).
- **Workspace services**: `WorkspaceService` facade (mirroring, tagging, datasets, result lifecycle, runs, experiments, smart collections, impact analysis, producer lookup, audit) plus RelinkService (root moves + fingerprint-verified relink), WorkspaceValidator (machine-readable diagnostics with repair suggestions), MetadataPipeline (bounded incremental async verify/enrich with GDAL structure refresh), ImportCenter (bounded incremental scan + durable dedup), ReproBundleExporter (reference-only/metadata-only/portable), SnapshotService (collision-proof project+DB snapshots with pruning), CleanupService (protected/orphan plan, rows-only execution), WorkspaceTransactionStack (undo/redo) (`data/governance/*`).
- **Agent surfaces (Phase T)**: 11 bounded structured tools — `project:summary/search/health`, `asset:inspect/validate/relink`, `collection:query`, `lineage:upstream/downstream`, `result:inspect`, `run:compare` — every listing paged (≤100), MCP namespaces registered.
- **CLI (Phase U)**: `project validate|health|search|migrate|relink|lineage|export-manifest|audit` drive the same service layer headlessly (JSON envelope, stable exit codes).
- **Workspace UI (Phase S)**: 工作区治理 dock with paged `QAbstractTableModel` (fetchMore, 200/page), text/kind/state/sensor facets, governed details pane and bounded health check — no per-asset widgets.
- **Scale contract**: 100k assets (SICNU_WS3_STRESS=1): ingest 1.0s, paged query 84ms, facet 5–21ms, 1000 indexed point lookups 42ms, 10k bulk tag 14ms, depth-64 lineage <1ms (`benchmarks/workspace-governance-3-100k.json`).

## [Unreleased] - 2026-09-04

### 🛰️ Multimodal SpatioTemporal RS Platform 3.0 (goal series)
- **SpatioTemporal observation contracts**: typed `Modality` vocabulary + `ObservationContract` view over `TemporalCollection` (`spatiotemporal_contracts.h`, alias `SpatioTemporalCollection`); STAC ingest now maps SAR (`sar:polarizations`, `sar:instrument_mode`, `eo:gsd`) and DEM products; `inspectScene` populates modality/sensor/polarizations/radiometric state from product metadata (explicit inline claims always win); `ModalityProfile` preflight facts with new gates `temporal.modality_mismatch`, `temporal.polarization_mismatch`, `temporal.polarization_partial`, `temporal.dem_unit_undeclared`.
- **SAR operator family**: kernels in `processing/algorithms/sar/` (calibration σ0=(DN²−noise)/A², backscatter conversions, DEM plane-fit terrain flattening with layover/shadow mask, speckle incl. refined-Lee + multitemporal, GLCM texture, ratio/log-ratio) behind 8 unified operators: `rs:sar_calibrate`, `rs:sar_backscatter`, `rs:sar_terrain_flatten`, `rs:sar_terrain_correction`, `rs:sar_speckle`, `rs:sar_ratio`, `rs:sar_texture`, `rs:sar_change`. The speckle dialog is now a thin client over `rs:sar_speckle` (GUI executes no kernels).
- **Temporal Analysis 2.0**: pure fit kernels (`temporal_fit.h`: Savitzky–Golay, Whittaker banded solve, harmonic regression w/ IRLS, phenology metrics, greedy piecewise-linear breakpoints, seasonal decomposition) behind `rs:temporal_smooth`, `rs:temporal_gap_fill`, `rs:temporal_harmonic_fit`, `rs:temporal_phenology`, `rs:temporal_breakpoints`, `rs:temporal_decompose`.
- **Multimodal Feature Cube**: self-describing feature stacks (`processing/features/feature_cube.*`, dataset metadata + sidecar) behind `rs:feature_stack`, `rs:feature_normalize`, `rs:feature_select`; model-input matching for `rs:infer` preflight.
- **Model Runtime 3.0**: manifest v3 `inputs[]` (named multi-input), per-input `temporal_length`/`temporal_collapse`, `output.uncertainty` (entropy/margin); `IModelRuntime::inferMulti` with named-input OpenCV DNN support; optional ONNX Runtime provider behind `SICNU_WITH_ONNX_RUNTIME` (graceful stub without the dependency).
- **Tile Inference Engine 2.0**: multi-head output stacking with `SICNU_OUTPUT_HEADS` layout metadata, softmax-entropy/margin uncertainty bands, flip-TTA averaging, VRAM/RAM-budget-aware batch sizing.
- **Agent surfaces**: `WorkspaceSnapshot` collection info + `temporal:*` tools expose modalities/sensors/polarizations.
- **Model library**: 24 new high-quality manifest templates (buildings/roads/water/landcover/crops/forest/change/cloud/ship/airplane, UNet/SAM/YOLO/SegFormer/Swin/Siamese/temporal families, optical-SAR fusion, SAR water/flood/ship) with a catalog validation test (`test_model_library_manifests`).
- **Baseline repair**: regenerated `algorithm_meta` sidecars for the #738 taskFamily drift (7 sidecars, drift test updated from the pinned 6).
### 🛰️ Pi Spatial Scientist & Cartography Workbench 3.0 (ADR 0127/0128)
- **Spatial Reasoning Contracts (`src/agent/contracts/`)**: versioned structured documents — DatasetUnderstanding, CapabilityCandidate, PreflightResult, ExecutionPlan, ResultAssessment, MapQualityReport — with builders, validators, and bounded-output helpers (`paginate`, serialized-size caps).
- **Workspace Understanding 3.0 (`workspace_state.*`)**: `WorkspaceState` document with stable entity ids (`asset-N`, `layer-N`, `collection-N`, `layout-N`) persisted in project properties; visible/selected/active layers, selected-feature counts, layouts, models, running tasks, recent outputs, and workflow-run summaries via a provider seam (no agent→workflow link dependency). Exposed through `spatial:workspace_summary` and `spatial:layer_summary`.
- **Bounded Inspection Tools**: `spatial:sample_pixels` (≤64 point reads, CRS transform), `spatial:sample_features` (≤20 attribute rows, attribute filter), `spatial:compare_rasters` (grid compatibility + decimated difference verdict: identical/within_tolerance/different/incomparable).
- **Capability Discovery (`spatial:search_capabilities`)**: fused ranking over the unified catalog — task-text relevance, band-role affinity, GPU fit, large-raster safety, determinism — returning CapabilityCandidate summaries with reasons/warnings/estimated cost; schemas stay behind `get_tool_schema`.
- **Automatic Model Selection (`spatial:select_model`)**: task-contract driven ranking over `ModelCatalog::rankModels` with readiness and artifact resolution surfaced; no hardcoded model names.
- **Static Workflow Preflight (`workflow:preflight`)**: schema/topology/operator/param/input/output/model checks with `WF_*` codes, repairability flags, and suggested actions — planners fix DAGs before executing.
- **Result Assessment (`spatial:assess_result`)**: empty-output, nodata-ratio, constant-output, value-range/class-count expectations, CRS presence, vector geometry validity → ResultAssessment verdict (pass/warn/fail) with provenance echo.
- **MapSpec (`src/agent/mapspec/`, ADR 0127)**: declarative cartographic document (page, map_frames, layers, legends, north arrows, scale bars, titles, labels, charts, colorbars, grids, annotations, source notes, constraints) with strict validation, v0→v1 migration, id-stable patch ops, `MapSpecCompiler` (MapSpec → QgsPrintLayout via LayoutService item factories) and best-effort `extract` roundtrip.
- **Component & Template Libraries (`data/cartography/`, `src/agent/cartography/registry.*`)**: 10 component descriptors (variants, layout constraints, compatibility) and 8 map templates (semantic slots → concrete MapSpec drafts via `cartography:instantiate_template`), with embedded fallbacks for headless runs.
- **Charts as First-Class Components**: `ChartRegistry` workspace entities (`chart-N`), QGIS-native `QgsLayoutItemChart` binding for layer-expression series (bar/line), QPainter inline renderer (bar/line/pie/area/scatter/histogram — no QtCharts), and color-bar rendering.
- **Compose → Preflight → Repair Loop (`cartography:compose/preflight/repair`)**: MapQualityReport with `code/severity/item_id/repairable/suggested_action` issues and 0–100 quality score; deterministic repair passes add missing furniture, move off-page items, bump tiny fonts, separate overlaps.
- **Symbology Intelligence (`symbology:describe/apply_categorical/apply_graduated/apply_raster_ramp`)**: bounded scans, bounded category counts, previous-renderer capture with rollback.
- **Workspace Command Model (`src/agent/commands/`, `workspace:undo/redo/history`)**: unified transaction stack for agent/symbology workspace mutations; layout mutations keep QGIS-native `QgsLayoutUndoStack`.
- **MCP & Pi Bridge**: `cartography:`/`symbology:`/`workflow:`/`workspace:` namespaces routed to the SpatialToolRegistry; Pi extension default `EXP_RS_TOOL_CATEGORIES` extended accordingly.
- **Benchmark**: `tests/test_spatial_scientist_benchmark.cpp` — 111 structured tasks across data understanding, tool discovery, interaction, scientific analysis, model selection, workflow, cartography, repair, and bounded-context graders, graded against live registries.
- **Tests**: new suites for contracts, workspace state/entity ids, MapSpec model/compiler/roundtrip, registries, charts, preflight/repair, symbology rollback, workflow preflight, capability ranking, and the benchmark harness.

## [Unreleased] - 2026-08-24

### 🚀 Pi-Based Spatial Intelligence Layer (ADR 0122)
- **Pi Adapter (`pi/`)**: TypeScript Pi extension (`exp-rs-spatial.ts`) bridging the exp-rs MCP server into the Pi agent runtime — spawn + handshake + `tools/list` → `pi.registerTool`, abort-aware dispatch, output truncation, and a `wait_for_execution` convenience tool. Includes the agent knowledge base (`pi/knowledge/`).
- **Spatial Tool Framework**: `SpatialTool` contract (`name/description/input_schema/execute/output_schema`) with a process-wide registry; `SpatialToolProvider` feeds the unified `AgentToolCatalog`; `spatial:` joins the MCP allow-list and executes inline.
- **Spatial Inspection Tools**: `spatial:raster_inspect` (GDAL metadata, band roles, wavelengths, nodata, radiometric state, optional subsampled statistics) and `spatial:vector_inspect` (OGR layers, schemas, extents, sampled features).
- **Agent Workflows**: MCP meta tools `run_workflow` (agent-generated pipeline JSON → `TaskCenter::submitPipelineJson`, per-step execution ids) and `get_workflow_status` (aggregate DAG status).
- **Model Runtime Catalog**: `ModelCatalog` scanning `models/*/model.json`; exposed via `spatial:list_models`; `rs:infer` resolves catalog names to weight paths.
- **Algorithm Capability Sidecars**: `AlgorithmMetaStore` over `data/processing/algorithm_meta/*.json` (task/input/output/gpu/accuracy) merged into `list_algorithms` / `search_algorithms` / `get_algorithm_schema` responses.
- **MCP `tools/list`**: now enumerates the unified tool catalog (algorithms, interaction, data, spatial) with full JSON Schemas alongside the meta tools.
- **Documentation Sync**: README (Spatial Intelligence section, corrected test count to 1,758 Catch2 cases, current architecture tree), CLAUDE.md (architecture map + language note), CONTEXT.md (new domain terms: Spatial Tool / Spatial Tool Registry / Model Catalog / Algorithm Capability Sidecar / Pi Bridge; ADR 0062–0122 index), docs/repo-layout.md, HANDOFF.md.

## [Unreleased] - 2026-08-03

### 🚀 Features & Deepening Architecture
- **Pipeline Status Enrichment**: Integrated `PipelineStatusResolver` callback injection in `WorkflowSession`, enabling authoritative DAG pipeline step completion status sync from `TaskCenter` without circular library dependencies.
- **Dynamic Worker Pool Control**: Implemented `PythonWorkerProcessPool::setPoolSize(int)` with dynamic grow/shrink capabilities and busy-worker protection.
- **Viewport Encapsulation**: Refactored `ActiveViewHost::viewportSnapshot()` to consolidate map canvas state into value-semantic `ViewportSnapshot` structs with single-point null safety.

### 🛡️ Security & Quality Fixes
- **IPC Socket Permissions (SEC-001)**: Restricted `QLocalServer` Unix domain socket permissions to `QLocalServer::UserAccessOption` (User-only `0700` access) to prevent multi-user local privilege escalation.
- **Transactional Upfront Shrink**: Added idle-count pre-validation to `PythonWorkerProcessPool::setPoolSize()` to guarantee atomicity and prevent pool size state desynchronization.
- **Qt6 Deprecation & Macro Safety**: Replaced deprecated `qMax` with `(std::max)` for header safety on Windows (`NOMINMAX`).
- **Container Growth Cap**: Enforced definition step bounds on `WorkflowSession::markStepComplete` and `snapshot()` step IDs.

### 🛠️ Agent & Tooling Integration
- **Agent Guidelines (`AGENTS.md`)**: Configured project-scoped behavioral rules integrating Andrej Karpathy's 4 core guidelines (Think Before Coding, Simplicity First, Surgical Changes, Goal-Driven Verification).
- **Skill Suites**: Installed `karpathy-guidelines` and the full `gstack` 59-skill suite for automated PR reviews, security auditing, and performance benchmarking.

---
*Historical per-sprint assertion counts above are dated evidence from their
own entries; see PROJECT.md for the current verification policy.*
