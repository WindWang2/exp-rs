# test: 主干全量认证 2027-01 —— 全量构建、一次全量快速套件与失败的封闭处置

**未使用 CI，验收全部来自本地命令**（`.planning/master-full-suite-certification-202701/EVIDENCE.md`：每条声明 ↔ 本地命令 + 退出码；全程未读取任何远端运行结果或检查状态）。

**认证是否完成**：是（认证运行 #1/2 完成 + 处置 + 定向复证 + 复证全量 #2/2，见下）。**P0 (out of scope)：无。**

## 基线

- 起点：`origin/master` = `5dcd616996`（GOAL 文基线 `6d6d8ddb9` 后 +4 提交：#3052、#3053）；同批 01 未合入 → 按 GOAL 启动条件做构建探针。
- 构建探针：`cmake --preset linux-dev` exit 0（5:09）；`cmake --build --preset linux-dev` exit **1**（37:07，唯一天败 TU `raster_calculator.cpp`：Qt `slots` 宏吞变量名 `slots`，由 #3050 的 `90181ed25c` 引入）。
- 用户指示「继续」（D-6）：在 track 分支逐字复用 01 分支同款两 TU 修复（`slots`→`bandSlots`，raster_calculator.cpp + band_math_algorithm.cpp；`DIFF_IDENTICAL_TO_01`）→ 续跑构建 exit **0**（1:30:37；累计 127.7 min ≤ 180 min 包线）。
- 发现期（C1）：13,665 用例；`_NOT_BUILT` = 0；重名 1 对（`Stage vocabulary is closed` ×2，历史 quirk）→ `fixed-registration` 补 `TEST_PREFIX`（`tests/CMakeLists.txt` L14154/L14566（rebase 后行号；原 L14089/L14501））→ 复核重名 0；标签 FAST 13,509 / SLOW 118 / LONG_RUN 5 / tier=platform 6；快速套件人口 13,536（68 块）。
- rebase：`origin/master` 前进到 `579f062b28`（#3054 autosave / #3055 raster-histogram / #3056 deep-review-fixes；#3054 已含 slots 修复 → track 的 slots 提交被自动丢弃）→ rebase（`.gitignore` 冲突合并两侧白名单）→ 增量重建 exit 0（26:37）→ 发现期 13,685 用例（#3054/#3055 新增测试）→ 修复后 13,686（新增 1 条 #3053 契约钉用例）。

## 认证运行 #1/2（FAST_SUITE 认证节，独占）

- 命令：`QT_QPA_PLATFORM=offscreen CTEST_PARALLEL_LEVEL=1 python3 scripts/dev/run_fast_suite.py`（分块 200、`-j1 --timeout 600`、`-LE SLOW|LONG_RUN|tier=platform`）。
- **计数**：**13,536 total / 13,459 passed / 37 failed / 40 skipped / 0 not run**；killed chunks 0；**5735.7 s（95.6 min ≤ 150 min）**；`test_name_coverage=true`；`SUITE_EXIT=1`。
- 独占：运行前 `pgrep ctest/ninja/cmake` 全空；运行后 `ctest` 空（`ninja`/`cmake` 命中经 `/proc/<pid>/cwd` 核实属另一 track 的 worktree，不在本树）。
- 名单 vs 实名：独立核验脚本（不 import 被审解析器）68 块逐条比对：`total=13536 passed=13459 failed=37 skipped=40 not_run=0 unknown=0; problems=0`（0 错位 / 0 缺失 / 0 泄漏 / 0 重名）。
- 37 条失败清单全文见 `.planning/master-full-suite-certification-202701/BASELINE.md`。

## 处置总表（37 条全部有结局）

| # | 用例 | 状态 | 根因 / 修改 / 证据 |
| --- | --- | --- | --- |
| 6,7,9,10,11,14,36 | 簇 A：7 条 SIGSEGV（search_tools 全链：`Capability ranking…` / `MCP Server tests` / `Every projected meta…` / `AgentToolCatalog: Search Capabilities` / `Spatial Scientist Benchmark suite` / `Product host excludes…` / `test_a1_w2::AG3-02-F12…`） | closed-as-passing | 构建产物单字节损坏：`agent_tool_catalog.cpp.o` 的 `48 89 d6`→`58 89 d6`（`mov %rdx,%rsi`→`pop %rax`+32 位截断）→ `searchTools` `stable_sort` move 段 SIGSEGV（gdb 栈 + 原始字节 + 对象文件模式计数）。重编（ccache 好条目 + `CCACHE_DISABLE=1` 复证 bad=0 good=1）+ relink → 7/7 通过 |
| 16,17,22,23,32,33 | 簇 B：6 条 mission runtime last-good 恢复 | fixed-test | #3053（ad507c5c9b）新契约 "An empty project XML does not adopt `.last-good`"（`xmlSupplied` 门）。6 条测试改传非空 `QDomDocument("qgis")` + 每条加空 doc 不采纳断言 + 新增 `an empty project document does not adopt the last-good snapshot (#3053)`；突变 M1 回退 `xmlSupplied` → 7 条全失败 → 还原通过 |
| 12 | `Production writeBandWindow rejects an invalid band after a valid write` | fixed-fixture | #3050（EN-07-F09）staged create（fsync+rename 真实 FS）不支持 `/vsimem` 目标 → 夹具改 `QTemporaryDir` |
| 15,21 | census snapshot 字节比对 ×2 | fixed-derived | 生成器新增 `gradeLiteral`/`gradeOverride`/`schemaGrade`；`contract_inventory --source-root . --census-out data/contracts/determinism_census.snap.json` 再生成（197 条，`--census-check` exit 0） |
| 24 | `teaching_cockpit_smoke: smoke: lab operator params pass the runtime registry validator` | **fixed-source** | 真实产品缺陷：`referenceInputSchemaProps` 的 `refs` schema 缺 `items` → adapter 默认 `itemType=String` → 运行时校验器拒绝嵌套数组（lab10 `rs:sam_classify` 新 params）。修：`src/operators/rs/rs_spectral_reference_input.cpp` 补 `"items":{"type":"array"}`（X-AG-06 → Any）；另 `checked` 普查 19→28（#3050 给 lab9/lab10 加 params） |
| 4 | `test_io_fabric_replay_11::offline misses are honest, corrupted chunks are misses, expiry is controlled` | **fixed-source** | 真实产品缺陷：#3050 `g_verifiedChunks` sha256 证明缓存以秒级 `st_mtime` 为键 → 同秒同尺寸原地篡改命中缓存跳过复验。修：`src/geospatial/fabric/mirror.cpp` `fileMtimeNanoseconds()`（POSIX 纳秒 / macOS `st_mtimespec` / Windows 秒级保持） |
| 1 | `test_io_products::generic rasters take only declared metadata…` | fixed-test | #3050 Sentinel-3 SAFE 族识别 → `detectProductKind(S3A…/manifest.safe)` = `Sentinel3Safe`；oracle 更新 |
| 3 | `test_io_range_cache::concurrent readers of one resource share the origin fetch` | fixed-test | #3050 短读延长到块边界（块整存）→ 4 tile 跨 5 块实测 330744 B；界 4→5 块+32K（仍 ≪ 无去重 ~1.3 MB） |
| 5 | `test_io_fabric_plan::prefetch pulls REAL origin bytes through the range cache and honors a byte budget` | fixed-test | #3050 块整存 → 18 KB 夹具默认 64 KB 块一次 open 即全缓存；夹具 install `blockSize=4096` 多块化；默认预算下实际拉取 < 预算 → `budgetExhausted==false`（预算跳过由 starved 运行覆盖） |
| 18 | `test_geometric_agent_tools - multimodal_register refuses a flat pair instead of guessing` | fixed-test | #3052 `envelope(true,…)`→`envelope(trustworthy,…)`；oracle 更新 `success=false` |
| 19 | `Scheduler-forming constructs are frozen to the audited allowlist` | fixed-test | 新 scheduler 构造补冻结 allowlist：product_import_dialog.cpp（#3050）、temporal_analysis_dialog.cpp（#3052）、workspace_browser_panel.cpp（#3053）、autosave_writer.{cpp,h}（#3054/ADR 0226） |
| 20 | `Chunked Operator Parity: Pipeline vs Resumable Execution Modes` | fixed-test | #3050 契约：非空 `resumeStateBase` 强制 Resumable；pipeline 跑法不再传 `resumeStateBase` |
| 25 | `test_r25_d_result_open_link::result-open surfaces route through the kind-inferring seam` | fixed-test | #3053 result-open 连接改带守卫 lambda；三处源码钉更新 |
| 26,27 | `swarm fix OPS-R1-2: apply_mask / post_classification_change…` | fixed-test | #3050 staged create 内部 close → 预置故障在 create 触发 → `FileNotWritable`(2002)；oracle 更新 + 消息钉 |
| 28,29,30,31 | 4 条 already_published claim 测试（r29_t02 / r33_t04 ×2 / r30_t04） | fixed-test | #3050 默认模式 Resumable→Pipeline；测试显式 `executionMode="resumable"` |
| 34 | `Spectral curves: band NoData is not folded into class means [F-S-app-classification-02-02]` | fixed-test | #3050/UI3-01-F12 契约：无有效样本 band → NaN；oracle 更新 `std::isnan` |
| 37 | `r23_e_merge_registration_integrity` | closed-as-passing | base-drift：#3054/#3055 新增测试在认证树缺失；rebase 后通过 |
| 13 | `test_contract_rulings_w1_wms::EN-20-F11…` | flaky-contained | 认证时（宿主加载）超 8 MiB slack；隔离 5/5 + 整二进制 5/5 均通过（`.build/logs/flaky-en20f11-5x5.txt`）；源码零改动（无串行/sleep/超时改动） |
| 2,8,35 | `test_io_product_registry::Sentinel-3 SAFE…` / `test_mcp_http_network_posture::per-origin connection slots…` / `test_processing_swarm_w4_47::W4-47…` | **deferred-owned-by-3057** | 均落在开放 PR #3057 文件（`src/geospatial/products/product_registry.cpp` / `tests/test_mcp_http_network_posture.cpp` / `tests/test_processing_swarm_w4_47.cpp`） |

**计数**：closed-as-passing 8 · flaky-contained 1（#13）· fixed-test 20 · fixed-source 2 · fixed-fixture 1 · fixed-derived 2 · deferred-owned-by-3057 3 = 37。deferred+flaky = 4 ≤ 18.5；改跳过 = 0。
**突变检查**（gate 4）：M1–M9b 共 10 项（每条 fixed-test 均有"源码临时回退/突变 → 测试失败 → 还原 → 通过"记录），见 EVIDENCE「突变检查记录」。

## 复证（C4）

- 定向复证：处置后复跑 37 条选择（`ctest -N -R <regex>` = 37 匹配）→ **34/37 通过**；仅剩 3 条 deferred-3057。
- **复证全量 #2/2**（基点 `579f062b28` + track 提交，独占）：**13,557 total / 13,509 passed / 8 failed / 40 skipped / 0 not run**；0 killed；5452.8 s（90.9 min）；名单 vs 实名核验见 EVIDENCE。8 条失败：
  - 3 条 deferred-3057（#2/#8/#35）——随后 #3057 合入。
  - **D8 drift** + **knowledge_drift #2317**（2 条）：#24 schema 修复（`refs` items=array）后的机械派生漂移 → `capability_knowledge_tool gen-meta`（157 sidecars，9 变更）+ `gen-pages`（3 页）再生成（**fixed-derived**）。
  - **Classification: merge rollback (source contract, #1746)**（1 条）：#3056 新增 `Post-processing failed: … is not a valid layer` 消息使 `indexOf("Post-processing failed:")` 取到新消息处（距 pending merge 1690）；钉精确到失败分支消息 `Post-processing failed: %1`（**fixed-test**；语义契约不变，距离 434 < 600）。
  - **environment stamping … target-scan finaliser stays last**（1 条）：#3055 的 `test_raster_histogram_page` 注册追加在 finaliser 之后；master 已由 `d9bb0d257b`（mcp-http track out-of-scope）修正 → rebase 后自愈（**closed-as-passing**）。
  - **r23_e_merge_registration_integrity**（1 条）：复证运行期间 master 前进（#3057 新增 `test_affected_targets`、#3058 新增 `test_mcp_http_headless_execution`）→ base-drift；rebase 后通过（**closed-as-passing**）。
- 终态 rebase `72375aab77`（#3057 + #3058 合入后）：增量重建 exit 0（23:17.58）；定向复验 41 条选择（37 原失败 + 4 条复证新红；`ctest -N -R` = 41 匹配）→ **41/41 通过（100%，158.99 s）**。本 track 全量快速套件已用满两次（认证 #1 + 复证 #2），按 GOAL 不再做第三次全量。


### fixed-source 四栏（现象 / 根因 / 修改 / 证据）

- **#24 teaching_cockpit_smoke（registry 校验器拒嵌套数组）**
  - 现象：`teaching_cockpit_smoke: smoke: lab operator params pass the runtime registry validator` 报 `参数 refs[0] 被拒绝: Array item at 'refs[0]' has an invalid type.（期望 String，实际 array）`（lab10 `rs:sam_classify` 新 params）。
  - 根因：`referenceInputSchemaProps` 的 inline `refs` schema 只有 `"type":"array"` 无 `items` → `atomic_algorithm_adapter` 默认 `itemType=DataType::String` → `schema_validator` 拒绝嵌套数组。
  - 修改：`src/operators/rs/rs_spectral_reference_input.cpp` 补 `"items":{"type":"array"}`（X-AG-06 `typeStringToDataType("array")→Any`，诚实降级）；连带的派生再生成：`capability_knowledge_tool gen-meta`（9 sidecars）+ `gen-pages`（3 页）；`checked` 普查 19→28（#3050 给 lab9/lab10 加 params）。
  - 证据：定向复跑通过；复证全量后 D8 drift / knowledge_drift 由再生成转绿（终态 41/41）。
- **#4 test_io_fabric_replay_11（同秒篡改绕过 sha256 复验）**
  - 现象：`CHECK( !tampered.hit )` 失败——同尺寸原地篡改的 chunk 被当作命中（`skippedCorrupt` 无 sha256）。
  - 根因：#3050 的 `g_verifiedChunks` sha256 证明缓存以秒级 `st_mtime` + size 为键 → 同秒内同尺寸原地修改命中缓存、跳过 sha256 复验。
  - 修改：`src/geospatial/fabric/mirror.cpp` 新增 `fileMtimeNanoseconds()`（POSIX `st_mtim` 纳秒 / macOS `st_mtimespec` / Windows 秒级保持），缓存键改用纳秒 mtime。
  - 证据：定向复跑通过；复证全量通过；终态 41/41。

## 范围外发现（OUT_OF_SCOPE）

（无 P0；无清单外新发现。）
