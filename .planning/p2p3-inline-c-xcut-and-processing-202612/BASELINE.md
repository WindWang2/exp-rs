# BASELINE — p2p3-inline-c-xcut-and-processing-202612

- Captured: 2026-12-31, worktree `../exp-rs-p2p3-inline-c-xcut-and-processing-202612`
- `origin/master` = `8610e22ffe0b49871cfa61e70de374575a78dabe` (2026-12-31)
- `git log --oneline 8610e22ff..origin/master` → empty (0 commits; baseline exact match)
- `gh auth status` → logged in (WindWang2); open PRs: `gh pr list --state open` → `[]` (0)
- **OWNED_BY_OPEN_PR**: (empty table — 0 open PRs, no deferrals)

## 43 条定位核对与现状判定

Status legend: STAY = defect reproduced at HEAD; AF = already-fixed (evidence = in-code
item-ID pin and/or `git log -S`); TBD = needs round-round diagnosis.

| # | 编号 | 位置 (HEAD 实测) | 现状 | 证据（HEAD 上下文摘要） |
|---|------|------------------|------|--------------------------|
| 1 | X-BUILD-01-F02 | CMakeLists.txt:1 (`cmake_minimum_required(VERSION 3.20)`); cmake/SicnuTestEnv.cmake:6-11 | AF | SicnuTestEnv.cmake:63/372 call `_sicnu_require_test_env_cmake_version()` → FATAL_ERROR on <3.22; pinned by tests/test_buildci_swarm_w6b_21.cpp:26-27 |
| 2 | X-DATA-01-F03 | output_committer.cpp:216-289 (publish-then-swap), reconcilePublishedImpl:463-475 | **STAY** | old→`.old` first, staging→stable rename later; crash between = stable absent; reconcilePublishedImpl:472-475 returns `output.reconcile_missing` WITHOUT trying `<stable>.old` restore |
| 3 | X-DATA-01-F11 | output_export.cpp:712-760 verifyExportedTree | AF | :732 `// X-DATA-01-F11: a pngw export is only complete with its world file` + .pgw check |
| 4 | X-DATA-01-F12 | output_export.cpp:1246-1250 | AF | non-resume staging = `.exp-rs-export-<uniqueSuffix()` (unique per attempt) — no deterministic staging to clobber; resume reuse is symlink_status-guarded |
| 5 | X-DOC-01-F05 | harness_error.cpp:295-317, cli_agent_ops_commands.cpp:308-310 | AF | `cliExitCodeForSessionRefusal`: NO_SESSION→ValidationFailure(2), SEAMS_UNAVAILABLE→MissingDependency(5); single mapping home, pinned by test_cli_agent_ops |
| 6 | X-EN-01-F01 | tile_inference_engine.cpp:342-348 (budget throw), failMorphology:294-299 | **STAY** | budget branch `throw RSOperatorError(...)` AFTER GDALCreate(morphStage) — bypasses failMorphology → strands `.morph~` file + dst dataset handle (comment at :275 requires every post-create exit to use it) |
| 7 | X-EN-02-F01 | sar_complex.cpp:191-200 | AF | `// 64-bit grid arithmetic (X-EN-02-F01)` int64 cols/rows/total + int-max refusal |
| 8 | X-EN-02-F05 | rs_zonal_stats_operator.cpp:156-165 | AF | `// Integrality is part of the contract (X-EN-02-F05)` — fractional band refused |
| 9 | X-EN-02-F06 | rs_feature_select_operator.cpp:162-175 | AF | `// Integrality is part of the contract (X-EN-02-F06)` — fractional index refused |
| 10 | X-EN-03-F10 | gdal_grid.cpp:139-143; gdal_rasterize.cpp:153-157 | TBD | summary truncated upstream (only `[P3][已知:R1/150-14 同类新站点]`); sites = uniform `QProcess::splitCommand(EXTRA)` QGIS pattern + hardened EXTENT/PIXEL_SIZE validation (EN-08-F12); round-round diagnosis |
| 11 | X-EN-04-F02 | algorithm_preflight.cpp:107-113, 349-356 | AF | `fs::exists(sicnu::portable::pathFromUtf8(...))` both branches |
| 12 | X-EN-04-F03 | data_doctor_commands.cpp:176-178 | AF | `// UTF-8 command-line paths must survive on Windows ... (X-EN-04-F03)` + `pathFromUtf8` |
| 13 | X-EN-04-F10 | output_retention.cpp (portable::pathFromUtf8 throughout 560-890) | AF | coldDir flows through `portable::pathFromUtf8(portable::absolutePathUtf8(request.coldDir))` |
| 14 | X-EN-04-F12 | output_committer.cpp:216-289 | **STAY** | same crash window / same non-healing reconcile as X-DATA-01-F03 (one fix covers both) |
| 15 | X-EN-04-F14 | task_center.cpp:5558-5566 | AF | `// Atomic replace on both platforms (X-EN-04-F14): renameReplaceQuiet` |
| 16 | X-EN-04-F15 | output_catalog.cpp:326-347 | AF | `// Atomic publish through the canonical primitive (X-EN-04-F15)` writeFileAtomic |
| 17 | X-EN-04-F19 | feature_cube.cpp:122-137 writeSidecar | AF | `// Atomic write (X-EN-04-F19)` QSaveFile stage+commit |
| 18 | X-EN-04-F21 | rs_mnf_operator.cpp:266-278 | TBD | round-round check |
| 19 | X-EN-04-F25 | output_retention.cpp:575-591 rollback loop, 855-880 manifest rollback | TBD | rollback loop tracked (unresolvedMoves + typed error), manifest restore guarded try/catch — round-round confirm no truncation path |
| 20 | X-EN-05-F01 | task_center.cpp:2126 region + job_engine.cpp:337-359 | TBD | JobEngine::shutdown has bounded wait + abandoned-worker count + watchdog retirement; TaskCenter static-dtor ordering hazard needs round diagnosis |
| 21 | X-EN-05-F02 | cli_commands.cpp:1510-1585 runBounded, :1691 unload/restore | **STAY** | `runner.detach()` on budget exceed (:1513/:1585) while instance->run may still execute; conformance later `registry.unload(pluginId)` (:1691) |
| 22 | X-EN-05-F10 | batch_assessment.cpp:848-866 | AF | `// X-EN-05-F10: thread construction failure ... must not destroy joinable threads` try/catch + serial fallback + join all |
| 23 | X-EN-05-F12 | run_record_store.cpp:196-200 emitWarning | AF | `// X-EN-05-F12: copy the sink under the lock, invoke outside it` |
| 24 | X-EN-05-F14 | canonical_json.cpp:117-140 | AF | `// X-EN-05-F14: a first-call failure must not be cached forever` atomic retry + CAS |
| 25 | X-EN-05-F15 | spectral_library_scale.cpp:134-147 match() | AF | local `Stats stats` + `StatsCopyOut` guard — const match() no longer writes shared m_lastStats |
| 26 | X-IO-01-F05 | rs_temporal_extract_regions_operator.cpp:55-77 | AF | `// X-IO-01-F05: ... READ is bounded too` read(64MiB+1) + parseBounded(128 depth) |
| 27 | X-IO-01-F07 | cli_tool_discovery.cpp:157-176 | AF | `// X-IO-01-F07: a malformed manifest must not vanish silently` qWarning + 256 KiB bound |
| 28 | X-IO-02-F04 | cli_batch_runner.cpp:235-239 | AF | `// An empty array is not a batch (X-IO-02-F04)` → fail(...) |
| 29 | X-IO-02-F05 | schema_validator.cpp:113-121 | AF | `// X-IO-02-F05: cardinality first — minItems/maxItems` |
| 30 | X-IO-02-F08 | native_clip.h:86-94 | AF | `// X-IO-02-F08: skipping a broken overlay feature is NOT a safe degradation` → throw QgsProcessingException |
| 31 | X-UI-07-F04 | cli_commands.cpp:1510-1585 + :1691 | **STAY** | runBounded has no execution lease / no in-flight gate before unload+dlclose (executeBounded has lease; runBounded does not) |
| 32 | EN-05-F02 | algorithm_preflight.cpp:435-497 compat block | **STAY (partial)** | preflight mirrors only pixel-size(abs)+sub-pixel-origin; runtime compareGrids (src/data/raster_grid_compat.cpp:145+) also blocks single-side-missing-CRS, axis-orientation flip, rotation terms — preflight says valid=true, runtime refuses |
| 33 | EN-05-F03 | fused_chain.cpp:88-118 makeNdviStage | **STAY** | unfused applies explicit `offset` param (rs_spectral_index_operator.cpp:313-330 "explicit offset param wins"); fused path never checks `params["offset"]` and producer subtracts only declaredNumericOffset |
| 34 | EN-05-F04 | terrain_analysis.cpp:818-842 | AF | `// Per-pixel validity (#2094)` gradient-evidence gate `(!validF&&!validD)||(!validH&&!validB) → valid=0` |
| 35 | EN-05-F05 | feature_cube.cpp:344-356 parseJson | AF | `// #2759: bounded parse — depth pin + byte cap` via sicnu::jsonio::parseBounded (128, 64 MiB) |
| 36 | EN-05-F06 | feature_cube.cpp:122-137 | AF | same QSaveFile atomic write as X-EN-04-F19 (previous sidecar survives failed overwrite) |
| 37 | EN-05-F07 | algorithm_meta_store.cpp:318-352 exportCatalog | AF | outDir → QString::fromStdString(QDir) for dir ops; targets published via atomic_fs::writeFileAtomic → pathFromUtf8 (atomic_fs.cpp:88,141) |
| 38 | EN-14-F02 | device_planner.cpp:71-137 tryReserve | **STAY** | 64-bit `projected` refusal only when `capacityMb > 0`; unenforced path falls through to `entry.reservedMb += vramMb` (int accumulation) — INT_MAX estimate wraps the int ledger |
| 39 | EN-14-F03 | http_provider.cpp:185 | **STAY** | `std::max(1, (m_timeoutMs + 999) / 1000) + 1` — m_timeoutMs=INT_MAX (catalog accepts 0..INT_MAX) → signed overflow wraps negative → timeout collapses to 2 s |
| 40 | EN-14-F04 | rs_zonal_stats_operator.cpp:154-165 | AF | same integrality guard as X-EN-02-F05 (independent numbered pin) |
| 41 | EN-14-F05 | detection_postprocess.cpp:230-247 dedupKeyComponent, 300-324 dedup | **STAY** | key = llround(v*100) → x=0 and x=0.001 collide → exact-dedup drops a box NMS(iou=1.0) would keep |
| 42 | EN-14-F06 | inference_plan.h:105-111, inference_plan.cpp:464/602/640/958 | TBD | fedChannels computed+serialized; batchWorkingSetMiB assigned (:958) + serialized — whether planning consumes it = round check |
| 43 | EN-14-F07 | model_runtime.h:13-19, http_provider.cpp:403-425 loadContractIdentity | AF | `// R30-T02 (WP03): the factory pins url/timeout/max-body into the session` — identity = url(+userinfo fingerprint)\|t\|b |

Initial tally (updated 2027-01-01 after R2 diagnosis): AF 31 · STAY 10
(X-DATA-01-F03, X-EN-04-F12, X-EN-01-F01, X-EN-05-F01, X-EN-05-F02, X-UI-07-F04,
EN-05-F02, EN-05-F03, EN-14-F02, EN-14-F03, EN-14-F05) · TBD→resolved:
X-EN-04-F21 AF (17f816c091), X-EN-04-F25 AF (17f816c091), EN-05-F05 AF
(#2759 parseBounded, bcbc20ca26 lane), EN-14-F06 AF (plan/engine 同一口径
源码契约，R6 落 pin)。X-EN-03-F10 → not-reproduced (描述截断，站点核对无缺陷可复现；
DECISIONS D6)。X-EN-05-F01 → STAY (根因：JobEngine::shutdown 不清 listener，
TaskCenter listener 捕获裸 this——修复落在 task_center.cpp 的 shutdown 内撤下 listener)。

## 修复提交取证（git log -S，基线内）

| item(s) | fix commit |
|---------|------------|
| X-EN-02-F01, X-EN-02-F05, X-EN-02-F06, X-IO-02-F04 | 49f6b80257 (2026-12-24 xcut P2 batch: numerical UB guards) |
| X-EN-04-F03, X-EN-04-F14, X-EN-04-F15, X-EN-04-F19, X-EN-04-F21, X-EN-04-F25 | 17f816c091 (2026-12-24 xcut P2 batch: atomic-write/publish hardening) |
| X-IO-01-F05, X-IO-01-F07, X-IO-02-F08 | 309231de73 |
| X-EN-05-F10 | 79cb150550 |
| X-EN-05-F12 | 7b61e3d92d |
| X-EN-05-F14 | 6f56fc5650 |
| X-EN-05-F15 | bac78de879 |
| X-IO-02-F05 | 6e48e84dea |
| X-DATA-01-F11 | ae06ffe6c1 |
| X-DATA-01-F12 (uniqueSuffix staging) | 5fdae98c7a |
| EN-05-F04 (#2094 evidence gate) | bcbc20ca26 lane (terrain) |
| X-BUILD-01-F02 / X-DOC-01-F05 / X-EN-04-F10 / X-EN-04-F02 / EN-14-F07 | 提交号未被 -S 命中（修复早于可达史或字符串分段）；证据 = HEAD 代码核对（BASELINE 主表行内引文） |

## 测试落点盘点（被改文件 → 既有测试目标）

Only files this track expects to MODIFY (fix sites); their dedicated/exercise targets
get one targeted run at baseline and one at closure:

| 修改文件 | 测试目标（tests/CMakeLists.txt） | 基线定向结果 |
|----------|-----------------------------------|--------------|
| src/processing/framework/output_committer.cpp | test_output_committer | R1 |
| src/processing/framework/algorithm_preflight.cpp | test_preflight, test_agent_golden_workflow | R6 |
| src/processing/framework/fused_chain.cpp | test_fused_chain | R6 |
| src/operators/runtime/tile_inference_engine.cpp | (morphology site; test_operators_swarm* families) | R4 |
| src/cli/cli_commands.cpp | test_cli_* plugin/conformance targets (R4 盘点具体目标) | R4 |
| src/operators/runtime/device_planner.cpp | test_device_planner, test_r15_C_chunk_admission | R8 |
| src/operators/runtime/http_provider.cpp | test_provider_http, test_r14_B_runtime_providers | R8 |
| src/operators/runtime/detection_postprocess.cpp | test_detection_nms_10, test_r15_C_detection_decode | R8 |
| (TBD 文件的落点在对应轮次回填) | | |

新增测试目标（本 track）：`test_c1_w3`（C1a+C1b）、`test_c2_w3`（C2）、`test_c3_w3`（C3），
均 `sicnu_discover_tests(<name> TEST_PREFIX "<name>::" TIMEOUT 120)`。

## Build facts

- Preset: `linux-dev`; build dir `.build/linux-dev` (worktree-internal, preset-managed).
- `CMAKE_BUILD_PARALLEL_LEVEL=2` / Ninja `-j2`; drop to `-j1` on RSS>70% or load>1.5×cores
  (Linux host: measurable via `ps`/`uptime`).
- `CTEST_PARALLEL_LEVEL=1`, `QT_QPA_PLATFORM=offscreen`, one ctest per build tree.
