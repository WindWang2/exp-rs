# BASELINE — master-full-suite-certification-202701

Capture date: 2027-01-01（宿主本地 23:36 起）

## 基点

- GOAL 文基线：`origin/master` = `6d6d8ddb9`（2027-01-01）
- 本 track 实际基点：`origin/master` = **`5dcd616996c4d7d0c1650299bb3af3906618c515`**（fetch 于 Phase 0）
- `git log --oneline 6d6d8ddb9..origin/master`（4 条）：

```
5dcd616996 Merge pull request #3053 from WindWang2/track/ui-status-truth-20270101
ad507c5c9b fix(ui): stop success messages that fire before the work succeeds
0906310c7e Merge pull request #3052 from WindWang2/track/ocr-defect-pass-20270101
32ed557030 fix: close the Open Code Review defect pass
```

## 启动条件裁决

- 同批 01（`zcode/landing-verify-uncompiled-merges-202701`）：**未合入**（`git cat-file -e origin/master:scripts/dev/affected_targets.py` exit ≠ 0）
- → 按 GOAL：构建探针裁决（空构建树 `cmake --preset linux-dev && cmake --build --preset linux-dev`，exit 0 才继续）

## OWNED_BY_OPEN_PR 表

`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files` → `[]`（0 条开放 PR）。

| PR# | 分支 | 文件 | 认证失败的归属规则 |
| --- | --- | --- | --- |
| （空——无开放 PR） | | | n/a |

## 宿主事实（Phase 0 采集）

| 项 | 值 |
| --- | --- |
| 内核 | `Linux cachyos-3080 6.18.68-1-cachyos-lts #1 SMP PREEMPT_DYNAMIC Thu, 17 Dec 2026 16:37:52 +0000 x86_64 GNU/Linux` |
| CPU | 16 核（`nproc` = 16） |
| 内存 | 62 GB 总量，57 GB 可用（`free -g`） |
| 负载 | load 1.24 / 0.49 / 0.19（uptime @ 开机 +3 min） |
| 并发 | `pgrep -a ctest` / `pgrep -a ninja` / `pgrep -a make` 全部无命中（本构建树独占可行） |
| 其它活动构建树 | `pgrep -a cmake`（P0 后段补测）见 **同批 01 的会话**在 `exp-rs-landing-verify-uncompiled-merges-202701/.build/linux-dev` 做 pybind11 populate——不同构建树，不违反本树独占；资源余量充足（双 -j2 ≪ 触发线 RSS 43.4 GB / load 24） |
| gh | 登录 WindWang2（keyring），Git protocol https |

## Phase 0 读取的规范与前序记录

- `review/PROMPT_DEFECTS.md` Part II（事实标准 L1/L2/L3 归纳）
- `docs/agents/goal-template.md`（含「存在性断言」两条命令）
- `gh pr view 3019`（全量体例：计数格式 `总数/passed/failed/skipped/not run`、meta 名单 vs 日志实名核验、never-ran=0、label-leak=0；分块重跑的无效集剔除规则）
- `gh pr view 3023`（处置词表：fixed-test/fixed-source/fixed-derived/fixed-fixture/fixed-registration/closed-as-passing/flaky-contained；源码钉住裁决体例：`git log -S` 定位改动 PR → needle 更新 → 突变检查）
- `scripts/dev/run_fast_suite.py` 文档串与 argparse（分块 200、`-j1 --timeout 600`、`-LE SLOW\|LONG_RUN\|tier=platform`、日志与 meta JSON 落 `<build-dir>/build-logs/fast-suite/`、exit 0/1/2、构建树写入独占约束）
- `docs/development/master-residuals.md` 结构与最近三节（`总表` / `范围外新红` / `wave 2` / `GOAL 02 · fast-suite-last-nine-202612`）

## 认证运行失败清单（C2 — 认证运行 #1/2，37 条全文）

来源：`.build/linux-dev/build-logs/fast-suite/summary.json`（chunk 00–67，`-j1`）。`how` = 脚本解析的失败形态；detail 截断至信号行。

| # | chunk | 用例注册名 | how | detail（信号摘录） |
| --- | --- | --- | --- | --- |
| 1 | 01 | `test_io_products::generic rasters take only declared metadata; unknown adapters fail structured` | failed | generic rasters take only declared metadata; unknown adapters fail structured \| ../../tests/test_io_products.cpp:143 \| ../../tests/test_io_products.cpp:159: FAILED: \| CHECK( sicnu::geo::detectProductKind( "/data/S3A_O |
| 2 | 02 | `test_io_product_registry::Sentinel-3 SAFE, DIMAP and VIIRS register as their own families` | failed | Sentinel-3 SAFE, DIMAP and VIIRS register as their own families \| ../../tests/test_io_product_registry.cpp:305 \| ../../tests/test_io_product_registry.cpp:318: FAILED: \| CHECK( s3Assets.metadata.platform == "SENTINEL-3 |
| 3 | 02 | `test_io_range_cache::concurrent readers of one resource share the origin fetch` | failed | [SRV] 404 for path /fixture.xml \| [SRV] answering 404 \| [SRV] 404 for path /fixture.xml \| [SRV] answering 404 \| [SRV] 404 for path /fixture.xml \| [SRV] answering 404 \| [SRV] 404 for path /fixture.xml \| [SRV] answe |
| 4 | 03 | `test_io_fabric_replay_11::offline misses are honest, corrupted chunks are misses, expiry is controlled` | failed | offline misses are honest, corrupted chunks are misses, expiry is controlled \| ../../tests/test_io_fabric_replay_11.cpp:225 \| ../../tests/test_io_fabric_replay_11.cpp:242: warning: \| case2 probe probed=1 etag="etag-re |
| 5 | 04 | `test_io_fabric_plan::prefetch pulls REAL origin bytes through the range cache and honors a byte budget` | failed | [SRV] 404 for path /fixture.tif.aux.xml \| [SRV] answering 404 \| [SRV] 404 for path /fixture.aux \| [SRV] answering 404 \| [SRV] 404 for path /fixture.AUX \| [SRV] answering 404 \| [SRV] 404 for path /fixture.tif.aux \| |
| 6 | 06 | `Capability ranking returns bounded candidates with reasons` | exception | Capability ranking returns bounded candidates with reasons \| ../../tests/test_agent_tools_3.cpp:111 \| ../../tests/test_agent_tools_3.cpp:111: FAILED: \| due to a fatal error condition: \| SIGSEGV - Segmentation violati |
| 7 | 12 | `MCP Server tests` | exception | MCP Server tests \| search_tools searches unified catalog by query \| ../../tests/test_mcp_server.cpp:486 \| ../../tests/test_mcp_server.cpp:486: FAILED: \| due to a fatal error condition: \| SIGSEGV - Segmentation viola |
| 8 | 12 | `test_mcp_http_network_posture::per-origin connection slots: one origin holding its share answers 503 + Retry-After while another origin gets slots` | failed | per-origin connection slots: one origin holding its share answers 503 + Retry- \| After while another origin gets slots \| ../../tests/test_mcp_http_network_posture.cpp:691 \| ../../tests/test_mcp_http_network_posture.cp |
| 9 | 13 | `Every projected meta and data-platform tool is dispatchable` | exception | Every projected meta and data-platform tool is dispatchable \| ../../tests/test_surface_parity.cpp:313 \| ../../tests/test_surface_parity.cpp:313: FAILED: \| {Unknown expression after the reported line} \| due to a fatal |
| 10 | 13 | `AgentToolCatalog: Search Capabilities` | exception | AgentToolCatalog: Search Capabilities \| Search 'show raster' returns raster:set_band_composite and raster:set_stretch \| ../../tests/test_agent_tool_catalog.cpp:167 \| ../../tests/test_agent_tool_catalog.cpp:167: FAILED |
| 11 | 13 | `Spatial Scientist Benchmark suite` | exception | Spatial Scientist Benchmark suite \| ../../tests/test_spatial_scientist_benchmark.cpp:468 \| ../../tests/test_spatial_scientist_benchmark.cpp:468: FAILED: \| {Unknown expression after the reported line} \| due to a fatal |
| 12 | 15 | `Production writeBandWindow rejects an invalid band after a valid write` | failed | Production writeBandWindow rejects an invalid band after a valid write \| ../../tests/test_gdal_null_band.cpp:80 \| ../../tests/test_gdal_null_band.cpp:94: FAILED: \| REQUIRE( writer.create((QString(QtPrivate::qMakeStrin |
| 13 | 27 | `test_contract_rulings_w1_wms::EN-20-F11: an oversized GetFeatureInfo answer is aborted at the receive-stage cap` | failed | EN-20-F11: an oversized GetFeatureInfo answer is aborted at the receive-stage \| cap \| ../../tests/test_contract_rulings_w1_wms.cpp:149 \| ../../tests/test_contract_rulings_w1_wms.cpp:199: FAILED: \| CHECK( server.sentB |
| 14 | 28 | `Product host excludes localized provider adapters without changing the global catalog` | exception | Product host excludes localized provider adapters without changing the global \| catalog \| ../../tests/test_agent_tool_host.cpp:350 \| ../../tests/test_agent_tool_host.cpp:350: FAILED: \| {Unknown expression after the r |
| 15 | 39 | `committed census snapshot byte-matches a fresh generation` | failed | committed census snapshot byte-matches a fresh generation \| ../../tests/test_contract_census_11.cpp:395 \| ../../tests/test_contract_census_11.cpp:418: FAILED: \| explicitly with message: \| data/contracts/determinism_c |
| 16 | 41 | `a corrupt sidecar recovers from the last-good snapshot` | failed | a corrupt sidecar recovers from the last-good snapshot \| ../../tests/test_mission_runtime_store.cpp:195 \| ../../tests/test_mission_runtime_store.cpp:212: FAILED: \| REQUIRE( loadMissionRuntime( project, freshDoc, loade |
| 17 | 41 | `an absent sidecar with a last-good still recovers the authority` | failed | an absent sidecar with a last-good still recovers the authority \| ../../tests/test_mission_runtime_store.cpp:221 \| ../../tests/test_mission_runtime_store.cpp:242: FAILED: \| CHECK( loaded.authorityLoaded ) \| with expa |
| 18 | 42 | `test_geometric_agent_tools - multimodal_register refuses a flat pair instead of guessing` | failed | test_geometric_agent_tools - multimodal_register refuses a flat pair instead of \| guessing \| ../../tests/test_geometric_agent_tools.cpp:320 \| ../../tests/test_geometric_agent_tools.cpp:349: FAILED: \| REQUIRE( respons |
| 19 | 44 | `Scheduler-forming constructs are frozen to the audited allowlist` | failed | Scheduler-forming constructs are frozen to the audited allowlist \| ../../tests/test_execution_authority_11.cpp:230 \| ../../tests/test_execution_authority_11.cpp:260: FAILED: \| REQUIRE( unlisted.empty() ) \| with expan |
| 20 | 44 | `Chunked Operator Parity: Pipeline vs Resumable Execution Modes` | failed | Chunked Operator Parity: Pipeline vs Resumable Execution Modes \| ../../tests/test_chunked_operators_parity.cpp:570 \| ../../tests/test_chunked_operators_parity.cpp:622: FAILED: \| CHECK_FALSE( QFile::exists( pipelineSta |
| 21 | 45 | `committed snapshots equal the fresh generation byte-for-byte` | failed | committed snapshots equal the fresh generation byte-for-byte \| ../../tests/test_snapshot_gate_r4.cpp:100 \| ../../tests/test_snapshot_gate_r4.cpp:135: FAILED: \| explicitly with message: \| determinism_census.snap.json  |
| 22 | 46 | `a corrupt authority recovers from the last known good state` | failed | a corrupt authority recovers from the last known good state \| ../../mission-runtime-gate/tests/test_mission_runtime_persistence.cpp:402 \| ../../mission-runtime-gate/tests/test_mission_runtime_persistence.cpp:419: FAILE |
| 23 | 46 | `last-good recovers the authority when the sidecar is absent (#1169)` | failed | last-good recovers the authority when the sidecar is absent (#1169) \| ../../mission-runtime-gate/tests/test_mission_runtime_persistence.cpp:822 \| ../../mission-runtime-gate/tests/test_mission_runtime_persistence.cpp:84 |
| 24 | 49 | `teaching_cockpit_smoke: smoke: lab operator params pass the runtime registry validator` | failed | smoke: lab operator params pass the runtime registry validator \| ../../tests/test_teaching_cockpit_smoke.cpp:645 \| ../../tests/test_teaching_cockpit_smoke.cpp:681: warning: \| 参数 refs[0] 被拒绝: Array item at 'refs[0]' ha |
| 25 | 54 | `test_r25_d_result_open_link::result-open surfaces route through the kind-inferring seam` | failed | result-open surfaces route through the kind-inferring seam \| job panel result tab opens any artifact kind \| ../../tests/test_r25_d_result_open_link.cpp:39 \| ../../tests/test_r25_d_result_open_link.cpp:44: FAILED: \| R |
| 26 | 55 | `swarm fix OPS-R1-2: apply_mask fails truthfully on a close-time flush failure and removes the partial output` | failed | ERROR 1: gdal_wrapper: injected close-time flush failure \| swarm fix OPS-R1-2: apply_mask fails truthfully on a close-time flush failure \| and removes the partial output \| ../../tests/test_swarm_fix_ops_rs.cpp:468 \|  |
| 27 | 55 | `swarm fix OPS-R1-2: post_classification_change fails truthfully on a close-time flush failure and removes the partial output` | failed | ERROR 1: gdal_wrapper: injected close-time flush failure \| swarm fix OPS-R1-2: post_classification_change fails truthfully on a close-time \| flush failure and removes the partial output \| ../../tests/test_swarm_fix_op |
| 28 | 56 | `test_r29_t02_published_claim::Published claim is backed by a current artifact (D-T05-CHAIN1)` | failed | Published claim is backed by a current artifact (D-T05-CHAIN1) \| ../../tests/test_r29_t02_published_claim.cpp:215 \| ../../tests/test_r29_t02_published_claim.cpp:246: FAILED: \| REQUIRE( second.result["already_published |
| 29 | 56 | `test_r33_t04_spectral_claim_contract::a forged same-geometry artifact with a copied stamp never claims zero-work` | failed | a forged same-geometry artifact with a copied stamp never claims zero-work \| ../../tests/test_r33_t04_spectral_claim_contract.cpp:262 \| ../../tests/test_r33_t04_spectral_claim_contract.cpp:283: FAILED: \| REQUIRE( seco |
| 30 | 56 | `test_r33_t04_spectral_claim_contract::dNBR resume identity distinguishes post-fire bands` | failed | dNBR resume identity distinguishes post-fire bands \| ../../tests/test_r33_t04_spectral_claim_contract.cpp:351 \| ../../tests/test_r33_t04_spectral_claim_contract.cpp:386: FAILED: \| CHECK( again["already_published"].asB |
| 31 | 56 | `test_r30_t04_cache_delivery::Cache hit restores the full delivery identity and honest stats coverage` | failed | Cache hit restores the full delivery identity and honest stats coverage \| ../../tests/test_r30_t04_cache_delivery.cpp:131 \| ../../tests/test_r30_t04_cache_delivery.cpp:170: FAILED: \| REQUIRE( r2["already_published"].a |
| 32 | 58 | `r33_t05_sidecar::An oversized authority sidecar is refused without slurping and the last-known-good still recovers it` | failed | An oversized authority sidecar is refused without slurping and the last-known- \| good still recovers it \| ../../tests/test_r33_t05_sidecar_recovery.cpp:67 \| ../../tests/test_r33_t05_sidecar_recovery.cpp:96: FAILED: \| |
| 33 | 58 | `r33_t05_sidecar::The last-good copy is the exact validated byte set, and recovery prefers it` | failed | The last-good copy is the exact validated byte set, and recovery prefers it \| ../../tests/test_r33_t05_sidecar_recovery.cpp:143 \| ../../tests/test_r33_t05_sidecar_recovery.cpp:170: FAILED: \| REQUIRE( loadMissionRuntim |
| 34 | 59 | `Spectral curves: band NoData is not folded into class means [F-S-app-classification-02-02]` | failed | ERROR 1: spectral_nodata.tif, band 1: Failed to compute statistics, no valid pixels found in sampling. \| ERROR 5: spectral_nodata.tif, band 2: dfMax should be strictly greater than dfMin \| ERROR 5: spectral_nodata.tif, |
| 35 | 62 | `test_processing_swarm_w4_47::W4-47 atmospheric correction and band math fail before silent corruption` | failed | W4-47 atmospheric correction and band math fail before silent corruption \| ../../tests/test_processing_swarm_w4_47.cpp:109 \| ../../tests/test_processing_swarm_w4_47.cpp:26: FAILED: \| REQUIRE( source.find( needle ) !=  |
| 36 | 67 | `test_a1_w2::AG3-02-F12: search_tools modalities is ANY-of — adding a facet only widens the result` | exception | AG3-02-F12: search_tools modalities is ANY-of — adding a facet only widens \| the result \| ../../tests/test_a1_w2.cpp:334 \| ../../tests/test_a1_w2.cpp:334: FAILED: \| due to a fatal error condition: \| SIGSEGV - Segmen |
| 37 | 67 | `r23_e_merge_registration_integrity` | failed | merge-integrity findings: \| registration lost vs origin/master: target 'test_autosave_background' is registered at origin/master but not at HEAD (merge-loss, or name it in --allow-removed if the removal is intentional)  |


## 发现期健全性（C1）

| 项 | 值 |
| --- | --- |
| 用例总数 | **13,665**（首轮与修复后复核一致） |
| `_NOT_BUILT` | **0** |
| 重名 | 首轮 1 对（`Stage vocabulary is closed` ×2：test_context_checkpoint / test_recipe_validator 缺 TEST_PREFIX）→ `fixed-registration` 补前缀 → 复核 **0** |
| 标签 | FAST 13,509 · SLOW 118 · LONG_RUN 5 · tier=platform 6（无标签 30） |
| 快速套件人口 | **13,536**（`-LE SLOW\|LONG_RUN\|tier=platform`） |
