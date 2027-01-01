# GOAL — 01 · 基础完善：OCR 深审 P2/P3 清单 wave 3 —— 横切与 processing / operators 中从未认领的 43 条（内嵌清单）

/goal-loop  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/p2p3-inline-c-xcut-and-processing-202612` (worktree `../exp-rs-p2p3-inline-c-xcut-and-processing-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 工作清单**已经写在本文里**（下方「内嵌工作清单」三张表，共 43 条，逐字取自清单附件）：**不需要取 gist、不需要比对历史 PR**。每轮取 ≤ 5 条；只跑定向测试，**不运行全量快速套件**。
> **Write scope:** 三张表的"位置"列所指向的文件及其直接私有助手（`src/processing/**`、`src/operators/**`、`src/cli/**`、`src/teaching_admin/**`、`src/faultlab/**`、`src/agent/spatial_tools/notifications_tool.cpp`、`CMakeLists.txt` 中与 CMake 版本守卫有关的行）；`tests/**`（回归用例与 fixture；`tests/CMakeLists.txt` 只追加或修改本 track 触及测试的注册行，分钟级用例带 `LABELS SLOW`）；`docs/development/master-residuals.md`（追加本 track 的处置台账）；`.planning/p2p3-inline-c-xcut-and-processing-202612/`
> **Read-only:** `.github/**`（清单条目 `X-BUILD-01-F06` 的位置在 `.github/workflows/` 下——按 No CI 硬规则不处理，也不在本清单内）；同批的其它 track 可能改动的文件（Phase 0 取清单）：`scripts/local-gate.sh`、`cmake/**`、`tests/CMakeLists.txt` 中他人的行（→ 02）；`src/data/**`、`src/providers/**`、`src/python/**`、`src/geospatial/**`（→ 03）；`src/agent/mcp_http_*`、`src/app/main.cpp` 的参数段、`pi/**`（→ 04）；`src/app/**`、`src/agent/spatial_tools/governance_tools.cpp`（→ 03、05）；`vendor/**`、`src/core`、`src/gui`；清单"位置"列未指向的任何源文件
> **Baseline captured:** 2026-12-31 · `origin/master` = `8610e22ff`（2026-12-31）· open PRs 0 · 六张清单可解析 844 条中，从未出现在 2026-12-20 以来任何已合入 PR 正文中的剩 234 条（engine 202、横切 32）

## Mission

深审 P2/P3 清单的清偿已经走了三批：12-28 的九条批次（约 114 条）、#3020 的 wave 2（255 条：fixed 148、already-fixed 71、wontfix 18、needs-product-track 13、not-reproduced 5）与 #3022 的 39 条。#3020 在正文里声明了**未处置分片：252 条**（`src/processing` 112、`src/operators` 84、`src/cli` 31、`scripts` 21、杂项 4），留待 wave 3。

本次分析扫描了 12-20 以来全部 71 个已合入 PR 的正文：844 条可解析条目中 610 条已被提及，**234 条从未被提及**——engine 202 条（`src/processing` 94、`src/operators` 71、`src/cli` 26、`scripts` 11）与横切 32 条。本 track 认领其中 **43 条**：横切清单里除 `.github` 那一条以外的全部 31 条，加上 engine 的两个小分片（`EN-05` 6 条、`EN-14` 6 条）。

#3022 留下了一条必须遵守的经验：**"从未被提及"不等于"未被修复"**——它接手的 39 条里有 25 条其实早被更早的批次修掉了，只是没在清单上销账。所以每一条都先按位置核对现状：已修的标 `already-fixed` 并**补一个钉住测试**，防止回归；没修的才动手。

## 内嵌工作清单（逐字取自清单附件；行号以 `origin/master` = `8610e22ff` 为准，漂移时按符号名重定位）

**C1 · 横切清单（#2860）中从未被提及的 31 条**

| 编号 | 级别 | 位置 | 问题摘要 |
| --- | --- | --- | --- |
| X-BUILD-01-F02 | P2 | `CMakeLists.txt:1` | [P2][版本兼容] CMakeLists.txt:1 CMake 3.20/3.21 直接 cmake -S . -B ...，默认 ENABLE_TESTS=ON → CMakeLists.txt:1033-1042 → cmake/SicnuTestEnv.cmake:5-10 的 guard |
| X-DATA-01-F03 | P2 | `src/processing/framework/output_committer.cpp:205-278` | 重复提交同一 stable path 时，旧文件先被移到 .old，新文件随后才 rename；若进程在两步之间崩溃，stable path 暂时缺失，reconcilePublished() 不恢复 .old 而返回 output.reconcile_missing。建议使用单次原子 replace 或发布 journal/启动恢复 |
| X-DATA-01-F11 | P2 | `src/processing/framework/output_export.cpp:1015-1042` | [P2][校验和/转换产物] src/processing/framework/output_export.cpp:1015-1042 PNGW 导出成功后删除或篡改同名 .pgw → verifyExportedTree() 只检查 manifest 列出的 PNG，仍返回空错误 |
| X-DATA-01-F12 | P2 | `src/processing/framework/output_export.cpp:1250-1279` | [P2][并发发布] src/processing/framework/output_export.cpp:1250-1279 两个 CLI/API 同时对同一 destination 做非 resume split export → 第二个进程删除第一个进程正在写的 deterministic staging → 双方卷文件交错/覆盖 |
| X-DOC-01-F05 | P2 | `src/cli/cli_agent_ops_commands.cpp:316-318` | [P2][契约] src/cli/cli_agent_ops_commands.cpp:316-318 sicnu_geo_rs_cli session status 在无会话时返回 NO_SESSION/exit 2；或 session run 在无 seams 时返回 SEAMS_UNAVAILABLE/exit 5 |
| X-EN-01-F01 | P2 | `src/operators/runtime/tile_inference_engine.cpp:342-348` | [P2][资源泄漏][同类:R1/142-03] src/operators/runtime/tile_inference_engine.cpp:342-348 宽栅格 + 大 kernel 使流式窗口预算检查失败 → applyMorphologyPass() 在预算分支直接抛错 → 栈展开绕过 failMorphology |
| X-EN-02-F01 | P2 | `src/processing/algorithms/sar/sar_complex.cpp:191-193` | SAR 复数瓦片流用 32 位 int 计算 ceil 网格与总瓦片数，极端 VRT 尺寸可触发有符号溢出、空流或资源耗尽；入口只校验正尺寸和 CFloat32。位置 src/processing/algorithms/sar/sar_complex.cpp:191-194、src/operators/rs/rs_sar_phase_filter_operator.cpp:121-134 |
| X-EN-02-F05 | P2 | `src/operators/rs/rs_zonal_stats_operator.cpp:146-159` | [P2][数值/契约] src/operators/rs/rs_zonal_stats_operator.cpp:146-159 rs:zonal_stats 的 bands=[1.9]；schema 声明 integer，但 runtime 的 numeric 分支只检查 finite/int range，然后截断为 band 1 |
| X-EN-02-F06 | P2 | `src/operators/rs/rs_feature_select_operator.cpp:162-175` | [P2][数值/契约] src/operators/rs/rs_feature_select_operator.cpp:162-175 rs:feature_select 的 indices=[1.9] 被截断为 1，后续按 band 1 生成要素子集 |
| X-EN-03-F10 | P3 | `src/processing/providers/gdal_tools/algorithms/gdal_grid.cpp:141-143` | X-EN-03-F10 [P3][已知:R1/150-14 同类新站点] / src/processing/providers/gdal_tools/algorithms/gdal_grid.cpp:141-143；gdal_rasterize.cpp:155-157； |
| X-EN-04-F02 | P2 | `src/processing/framework/algorithm_preflight.cpp:106` | [P2][路径编码] src/processing/framework/algorithm_preflight.cpp:106,349 agent/MCP 或 execution plane 调用 preflightAlgorithm()，输入端口路径来自 JSON（UTF-8）；probeRasterDataset() 与 vector 分支先用窄 exists()，失败后直接返回 exists=false， |
| X-EN-04-F03 | P2 | `src/cli/data_doctor_commands.cpp:171` | [P2][路径编码] src/cli/data_doctor_commands.cpp:171 Windows 用户执行 data-doctor report --out <中文目录>/report.json；outPath 来自 QString 命令行参数，toStdString() 为 UTF-8 |
| X-EN-04-F10 | P2 | `src/processing/framework/output_retention.cpp:636` | [P2][路径编码] src/processing/framework/output_retention.cpp:636,638,667,671,870,872,881 outputs archive/restore --cold-dir <中文目录> 在 src/cli/outputs_commands.cpp:865 将 dest.toStdString() 传入；coldRoot 正确转成 fs::path， |
| X-EN-04-F12 | P2 | `src/processing/framework/output_committer.cpp:205-267` | OutputCommitter 的 publish-then-swap 在崩溃窗口留下 stable 缺失；旧输出仍在 .old，但启动 reconcile 不自动恢复，需手工找回 |
| X-EN-04-F14 | P2 | `src/processing/framework/task_center.cpp:5553-5566` | [P2][写入原子性] src/processing/framework/task_center.cpp:5553-5566 缓存命中交付到已存在目标；Windows rename 失败后进入 fallback，旧目标被删，第二次 rename 失败即返回 |
| X-EN-04-F15 | P2 | `src/processing/framework/output_catalog.cpp:324-347` | [P2][临时文件/写入原子性] src/processing/framework/output_catalog.cpp:324-347 同一 index 第二次保存或两个实例并发保存；固定 .tmp 被截断/复用，Windows std::filesystem::rename 又不会覆盖已存在目标 |
| X-EN-04-F19 | P2 | `src/processing/features/feature_cube.cpp:119-138` | feature cube 大 contract 的 sidecar 使用裸 truncate，覆盖写中断会损坏旧 sidecar，并使依赖它的 raster contract 不可用 |
| X-EN-04-F21 | P2 | `src/operators/rs/rs_mnf_operator.cpp:266-278` | MNF transform artifact 使用裸 truncate，覆盖写中断会留下不可加载的半 JSON，且写后创建的 PartialOutputGuard 无法恢复旧 artifact |
| X-EN-04-F25 | P3 | `src/processing/framework/output_retention.cpp:580` | [P3][写入原子性] src/processing/framework/output_retention.cpp:580,768 archive/restore 已重写 manifest 后，ledger 保存失败触发 rollback；rollback 自身再次截断 manifest |
| X-EN-05-F01 | P2 | `src/processing/framework/task_center.cpp:2126` | [P2][生命周期] src/processing/framework/task_center.cpp:2126 TaskCenter 提交任务 → executor 忽略取消并卡死 → JobEngine::shutdown() 在 src/jobs/job_engine.cpp:340-359 超时后 detach worker → TaskCenter 静态对象析构并完成 shutdown() |
| X-EN-05-F02 | P2 | `src/cli/cli_commands.cpp:1578` | [P2][生命周期] src/cli/cli_commands.cpp:1578 plugin test conformance → registry.load(pluginId) → runBounded() 在 src/cli/cli_commands.cpp:1531 直接调用插件 factory → target 超过 budget → runner.detach() |
| X-EN-05-F10 | P2 | `src/teaching_admin/batch_assessment.cpp:842` | 批量评分的手写线程池缺少启动失败 guard；资源紧张且部分 worker 已启动时，后续 std::thread 构造失败会终止进程，而不是返回 typed batch error |
| X-EN-05-F12 | P3 | `src/processing/framework/run_record_store.cpp:189-194` | X-EN-05-F12 [P3][并发] / src/processing/framework/run_record_store.cpp:189-194,377-380,789-807 / hookMutex 持锁调用外部 warning/path callback；callback 重入 setter 或 noteTaskSurface() 可死锁。 / 锁内复制 callback，锁外调用。 / |
| X-EN-05-F14 | P3 | `src/faultlab/util/canonical_json.cpp:125-128` | X-EN-05-F14 [P3][并发][同类:R1/chunk_157-13] / src/faultlab/util/canonical_json.cpp:125-128 / static locale_t classic = newlocale(...) 把首次失败缓存为 null，后续调用永久跳过 locale pin；canonical JSON 可能随线程 LC_NUMERIC 改变摘要。 |
| X-EN-05-F15 | P3 | `src/processing/algorithms/spectral_library_scale.cpp:140` | X-EN-05-F15 [P3][并发][已知:R1/147-13] / src/processing/algorithms/spectral_library_scale.cpp:140,177-182 / const match() 写共享 m_lastStats；同一 MatchIndex 被并发 match 时 data race。 / stats 改为局部/out-param，或加 mutex/thread_local。 / |
| X-IO-01-F05 | P2 | `src/operators/rs/rs_temporal_extract_regions_operator.cpp:55` | rs:temporal_extract_regions 的 regions_file 在大小/深度检查前整份 readAll() 并默认递归解析；超大或深嵌套文件可在 max_regions guard 生效前造成 OOM/栈溢出，但需要用户指定异常文件，维持 P2 |
| X-IO-01-F07 | P2 | `src/processing/tools/cli_tool_discovery.cpp:156-159` | [P2][QJson 静默默认] src/processing/tools/cli_tool_discovery.cpp:156-159 在 data/tools/custom/*.json 放入语法损坏 JSON → fromJson 返回 null document → .object() 得空对象 → command 空串 → 文件被静默跳过，无 warning/error。 |
| X-IO-02-F04 | P2 | `src/cli/cli_batch_runner.cpp:232` | [P2][空输入] src/cli/cli_batch_runner.cpp:232 batch validate 或 batch run 读取 JSON {"tasks":[]}；parseManifestDocument() 只检查数组类型，不检查空数组，runManifest() 生成空 records，aggregateExitCode() 返回 0。 |
| X-IO-02-F05 | P2 | `src/processing/framework/schema_validator.cpp:113` | [P2][空输入] src/processing/framework/schema_validator.cpp:113 PortDescriptor 不保存 minItems/maxItems，applyConstraints() 只读取 numeric minimum/maximum；validateValue() 对空数组不执行任何基数检查。gdal:clip 的 extent 声明 minItems=maxItems=4， |
| X-IO-02-F08 | P2 | `src/processing/providers/qgis_algorithms/algorithms/native/native_clip.h:84` | native clip 在 overlay 要素重投影失败时只记录 feedback error 并跳过，最终仍返回输出；adapter 不把 feedback error 转成失败，导致部分裁剪结果被 TaskCenter/CLI 当作完整成功。provenance: vendored-modified |
| X-UI-07-F04 | P2 | `src/cli/cli_commands.cpp:1501` | plugin test 的 runBounded() 在无 plugin execution lease 的 detached线程中直接调用 native 插件 factory/run；target 超时后 conformance 仍 unload/dlclose，可能执行已卸载代码并崩溃。executeBounded() 路径有 lease 保护，不应混入同一结论；定 P2 |

**C2 · engine 清单（#2854）`EN-05` 分片，6 条**

| 编号 | 级别 | 位置 | 问题摘要 |
| --- | --- | --- | --- |
| EN-05-F02 | P2 | `src/processing/framework/algorithm_preflight.cpp:444` | [P2][契约] src/processing/framework/algorithm_preflight.cpp:444 同网格算法的两个输入尺寸相同、像素大小相同，但 (a) 仅一侧无 CRS、(b) 一侧南北轴翻转、(c) geotransform 含旋转项 gt[2]/gt[4]，或 (d) origin 正好相差整数个像素。预检返回 valid=true； |
| EN-05-F03 | P2 | `src/processing/framework/fused_chain.cpp:100` | [P2][数值][契约] src/processing/framework/fused_chain.cpp:100 启用 SICNU_FUSED_CHAIN=1，工作流包含 rs:spectral_index→rs:threshold_raster，且 NDVI 步骤显式传 offset=1000；未融合路径按 readDeclaredOffset() 的 explicit param 优先级应用 1000，融合路径忽略该参数。 |
| EN-05-F04 | P2 | `src/processing/algorithms/terrain_analysis.cpp:824` | [P2][空输入][数值] src/processing/algorithms/terrain_analysis.cpp:824 3×3 DEM 中心为合法高程、周围 8 格均为有限 nodata（如 -99999.9f）。每个方向的 hillshade() 都因缺少 E/W 或 N/S gradient evidence 返回 nodata，但中心 valid[i] 仍为 1，最终把 nodata/8 累加 8 次 |
| EN-05-F05 | P2 | `src/processing/features/feature_cube.cpp:344` | feature-cube sidecar reader 未捕获 jsoncpp stackLimit 异常，深嵌套 sidecar 会使 rs:feature_normalize/rs:feature_select 以未分类失败中断，而不是返回 false 并合成 plain contract；生产边界可捕获，不构成已证明的进程崩溃。位置：src/processing/features/feature_cube.cpp:344-357, |
| EN-05-F06 | P2 | `src/processing/features/feature_cube.cpp:119` | feature-cube sidecar 以 Truncate 直接覆盖，短写/磁盘满后删除半成品而不恢复旧文件，导致已有 feature contract 永久丢失；位置：src/processing/features/feature_cube.cpp:119-138 及三个 feature operator 的失败清理分支 |
| EN-05-F07 | P2 | `src/processing/framework/algorithm_meta_store.cpp:342` | [P2][路径编码] src/processing/framework/algorithm_meta_store.cpp:342 Windows 下把 algorithm catalog 导出到中文目录，例如 C:\用户\...\algorithm_meta |

**C3 · engine 清单（#2854）`EN-14` 分片，6 条**

| 编号 | 级别 | 位置 | 问题摘要 |
| --- | --- | --- | --- |
| EN-14-F02 | P2 | `src/operators/runtime/device_planner.cpp:116` | 未强制 VRAM 容量时，VramLedger 仍用 int 累加预留额，极端 manifest 可触发 signed overflow 并破坏占用/释放账本；应将账本改为 int64 或对 projected > INT_MAX 直接 typed refusal |
| EN-14-F03 | P2 | `src/operators/runtime/http_provider.cpp:185` | [P2][数值] src/operators/runtime/http_provider.cpp:185 HTTP manifest 设置 runtime.provider.timeout_ms=2147483647。model_catalog.cpp:550-568 明确接受 0..INT_MAX，随后执行 HTTP forward |
| EN-14-F04 | P2 | `src/operators/rs/rs_zonal_stats_operator.cpp:154` | [P2][契约] src/operators/rs/rs_zonal_stats_operator.cpp:154 调用 rs:zonal_stats 并传 bands:[1.9]，栅格至少有两个波段 |
| EN-14-F05 | P2 | `src/operators/runtime/detection_postprocess.cpp:315` | [P2][边界] src/operators/runtime/detection_postprocess.cpp:315 两个 class/confidence/w/h 相同、x=0 与 x=0.001 的 box，调用 dedupDetections(boxes, 1.0)。两者的 llround(x*100) 都是 0，但 IoU 小于 1，本来都应保留 |
| EN-14-F06 | P3 | `src/operators/runtime/inference_plan.h:105` | [P3][契约] src/operators/runtime/inference_plan.h:105 阅读头文件并使用 fedChannels / batchWorkingSetMiB 做多 feed 显存规划 |
| EN-14-F07 | P3 | `src/operators/runtime/model_runtime.h:13` | [P3][契约] src/operators/runtime/model_runtime.h:13 阅读 session identity 注释，推断不同 endpoint/timeout/body-limit 的 HTTP 模型会共享缓存 |

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8610e22ff..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。基线为 0 条；若出现开放 PR，把它的每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表，清单条目的"位置"若落在其中 → 该条 `deferred-owned-by-<PR#>`，不改；对应 PR 合入后 rebase 并移回工作清单。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. **逐条定位核对**：对 43 条各执行一次——位置列的文件在 `origin/master` 上是否存在；引用行处是否仍是摘要所述的代码（粘入 BASELINE.md 每条 3–5 行上下文）；不是则按摘要中的符号名重定位并记录新行号。同一步里判定现状三选一：缺陷仍在 / 已被修复（给出修复它的提交：`git log -S '<关键符号>' -- <文件>`）/ 无法复现。
5. 读前序记录：`gh pr view 3020`（255 条的处置口径、"契约翻转声明"三条、REMAINDER 声明）；`gh pr view 3022`（"25 条 already-fixed 补钉住测试"的做法与"行为级钉住抓到的部分修复"两例）；`gh pr view 3025`（#3020 新增的测试文件使主干构建红：`tests/test_analysis_w2_r7.cpp:234` 把 `const double*` 传给需要 `double*` 的 `GDALSetGeoTransform`——**本 track 新增的每个测试目标必须在最终 rebase 之后从干净状态编译并运行一次**）；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`。
6. **测试落点盘点**写入 BASELINE.md：对 43 个位置文件，逐个找出 `tests/CMakeLists.txt` 中编译或链接到它的测试目标，以及同主题的既有测试；每个测试目标记一条 `ctest -N -R '<名>::'` 的匹配数与一次定向运行的基线结果。
7. 落盘 `.planning/p2p3-inline-c-xcut-and-processing-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/p2p3-inline-c-xcut-and-processing-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余条目的编号清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 43 个位置的"仍在 / 已修 / 无法复现"判定与测试落点）；#2 = 内循环对抗审查 + 终审（P0/P1：修复是否改变既有数值结果或对外契约；"防御性校验"是否把合法输入也拒绝；手写线程池补启动失败守卫后，已启动的 worker 是否被正确 join、异常是否被转换为类型化错误；修复是否引入新的生命周期或线程问题；wontfix 的理由是否成立；新增测试目标是否在最终 rebase 之后被重新编译并运行）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则——尤其"外科手术式修改"——+ 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/p2p3-inline-c-xcut-and-processing-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028). 每轮只构建该轮改动影响的测试目标。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0；并把本 track 新增的全部测试目标经 `--targets` 交给门禁构建，或逐个显式构建）。本 track 新增的每个 Catch2 测试目标在 `sicnu_discover_tests` 登记时带 `TEST_PREFIX <目标名>::`（用例注册名为 `<目标名>::<用例名>`）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条先按"位置 + 触发条件"复现，再判定是产品缺陷、已修、还是清单描述过期 | R1–R9 |
| `.agents/skills/tdd/SKILL.md` | 产品缺陷修复先写失败用例；已修条目补钉住测试（用例名含清单编号） | R1–R10 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R9, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`docs/development/master-residuals.md` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：清单以本文内嵌的三张表为准；处置状态 ∈ {fixed, fixed-test, already-fixed, not-reproduced, wontfix-with-reason, deferred-owned-by-<PR#>, deferred-ci-owned, needs-product-track}；每行带证据指针（用例名或复现命令）。
2. **失败项处置**：缺陷已被更早的提交修掉 → `already-fixed`，附修复提交号，并补一个钉住测试（行为级优先；无法确定性驱动的用源码契约钉并注明）——**行为级用例若显示前一批只修了一半，改判 `fixed` 并补全修复**；本机不复现 → `not-reproduced`，附最小复现尝试；修复会改变既有数值结果或对外契约且无法判定哪一侧正确 → `needs-product-track` 并写明两种读法（这类条目合计不超过 6 行）；条目要求的是重构而非缺陷修复 → `wontfix-with-reason`，理由写到"风险大于收益"的具体依据；位置在 `.github/**` → `deferred-ci-owned`，不处理。同类条目成组处理：`X-EN-05` 的手写线程池（`range_cache.cpp`、`stac_client.cpp`、`batch_assessment.cpp`、`plugin_ui_schema_host.cpp`）统一补"启动失败守卫 + 异常边界"；`X-EN-02` 的整型溢出与窄化统一按"先校验再运算"处理。
3. **命名/编号**：新增回归测试 `tests/test_c1_w3.cpp`、`tests/test_c2_w3.cpp`、`tests/test_c3_w3.cpp`（可各拆多个；每个 `TEST_CASE` 名含清单编号）；每轮一个 commit（`fix(<c1|c2|c3>): <编号列表> <一句话>`）；处置台账追加在 `docs/development/master-residuals.md`；不新增 ADR。
4. **资源与超时**：单条的复现 + 归因 + 修复 + 定向测试 ≤ 25 分钟；每轮 ≤ 5 条；超时记 EVIDENCE.md 并在本轮末尾重试一次，两次超时则该条按已有材料给出处置。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；不访问 gist；测试只在临时目录与回环地址上读写。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（engine 清单其余 190 条从未被提及的条目——`EN-02`、`EN-21`、`EN-12`、`EN-11` 等；`X-BUILD-01-F06`）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；清单之外的条目（即使同文件）不处理。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 清单规模与剩余量 | 六张清单附件（经带认证的 `gh api gists/<id>` 取得，未截断）：可解析 844 条；扫描 12-20 以来 71 个已合入 PR 的正文：610 条被提及、234 条从未被提及（EN 202 = `src/processing` 94 / `src/operators` 71 / `src/cli` 26 / `scripts` 11；X 32）；本 track 的 43 条属于后者，除 `X-BUILD-01-F06`（位置在 `.github/workflows/`）外的 31 条横切条目全部在内 |
| wave 2 的处置与余量 | PR #3020（MERGED 2026-12-31）：R2–R13 共 255 条，fixed 148 / already-fixed 71 / wontfix-with-reason 18 / needs-product-track 13 / not-reproduced 5；"未处置分片声明（REMAINDER）：252 条（src/processing 112、src/operators 84、src/cli 31、scripts 21、杂项 4）不在本封闭清单内，留待 wave 3" |
| "未提及"不等于"未修复" | PR #3022（MERGED 2026-12-31）：39 条中 "fixed 12 · already-fixed 25 · wontfix-with-reason 1 · needs-product-track 1"；"上一批 swarm PR 已修掉带注释守卫的多数条目，但从未在清单上销账"；两处"行为级钉住抓到的部分修复"（VD-04-F02、AG3-01-F05） |
| 新增测试必须重新编译 | PR #3025（MERGED 2026-12-31）："`tests/test_analysis_w2_r7.cpp:234` fails with `invalid conversion from 'const double*' to 'double*'`"——主干构建红，由热修恢复 |
| 43 个位置在当前主干有效 | 对 `origin/master` = `8610e22ff`：43 个位置文件全部存在 |
| 开放 PR | `gh pr list --state open` → 0 条 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| C1a（R1–R3） | 横切：写入原子性、路径编码与越界（`X-DATA-01`、`X-EN-02`、`X-EN-04`、`X-IO-*`） | 逐条处置；改接既有原语（`atomic_fs`、`pathFromUtf8`、`readFileBounded` / `parseBounded`）；`tests/test_c1_w3.cpp` |
| C1b（R4–R5） | 横切：生命周期与并发（`X-EN-01`、`X-EN-05`） | 线程池启动失败守卫与异常边界成组处理；取消 / 超时只杀直接子进程的进程树处置；`tests/test_c1_w3.cpp` |
| C2（R6–R7） | `src/processing` 6 条 | `tests/test_c2_w3.cpp` |
| C3（R8） | `src/operators` 6 条 | `tests/test_c3_w3.cpp` |
| R9–R10 | 补跑与台账 | 两次超时条目的补跑；`docs/development/master-residuals.md` 追加 43 行处置；PR_BODY 处置表 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 43 条定位核对与现状判定 + 测试落点盘点 + GOAL/BASELINE 落盘 | 28 |
| 1–4（R1–R10，每轮 18） | 内循环：R1–R3 工作包 C1a；R4–R5 工作包 C1b；R6–R7 工作包 C2；R8 工作包 C3；R9–R10 补跑与台账 | 180 |
| 5 | 收口（最终 rebase 后重新编译并运行本 track 全部新增测试目标）+ 认证（`local-gate --fast`）+ 文档 | 40 |
| 6 | 交叉复核（3 只读子代理） | 28 |
| 7 | 复核发现修复 + Rebase + PR | 24 |

内循环协议（每轮）：① 从当前分片取 ≤ 5 条 → ② 逐条按位置与触发条件复现并判定现状 → ③ 仍在：先写失败用例（名含编号）；已修：写钉住用例 → ④ 最小修复 → ⑤ 定向 `ctest -R`（先 `ctest -N` 记匹配数）→ ⑥ commit → ⑦ 在 EVIDENCE.md 轮次表回填处置。循环出口：43 条全部有处置 / 达到 rounds<=10 / 阶段包线用尽。

## Required planning files

`.planning/p2p3-inline-c-xcut-and-processing-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 43 条定位核对表与现状判定、测试落点表、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 43 条各有处置 → PR_BODY 的处置表恰 43 行，编号集合与本文三张表逐一对应；每行有且仅有一个状态与一个证据指针；`deferred-*` 与 `needs-product-track` 合计 ≤ 6 行。
2. 修复有回归 → 状态为 `fixed` 与 `already-fixed` 的条目各至少对应一个在本机通过的用例，用例名含清单编号；`fixed` 条目在 EVIDENCE.md 中另有"修复前：失败（断言原文）→ 修复后：通过"的记录；`ctest -N -R 'X-|EN-05-|EN-14-'` 的匹配数不少于 `fixed` 与 `already-fixed` 行数之和（数字写入 EVIDENCE.md），运行 100% passed。
3. 新增测试确实被编译并运行 → PR_BODY 列出本 track 新增与修改的全部测试目标；对其中每一个，EVIDENCE.md 有一条"最终 rebase 之后：`cmake --build --preset linux-dev --target <目标>` 退出码 0"与"`ctest -N -R '<目标>::'` 匹配数 ≥ 1、运行 100% passed"的记录。
4. 不越界 → `git diff --name-only origin/master -- src` 中除 `src/processing`、`src/operators`、`src/cli`、`src/teaching_admin`、`src/faultlab`、`src/agent/spatial_tools/notifications_tool.cpp` 之外无其它路径；`git diff --name-only origin/master -- .github` → 无输出。
5. 被改文件所属测试目标复跑 → BASELINE.md 测试落点表中的每个目标在收尾时定向运行一次，结果逐个写入 EVIDENCE.md；基线上已红的用例逐条标注归属，不得多于基线。
6. 不跑全量 → EVIDENCE.md 中不出现 `run_fast_suite.py` 的调用记录；所有验证均为定向测试。
7. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master` 与 `OWNED_BY_OPEN_PR` 表无交集。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0 → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/p2p3-inline-c-xcut-and-processing-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/p2p3-inline-c-xcut-and-processing-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-p2p3-inline-c-xcut-and-processing-202612 -b zcode/p2p3-inline-c-xcut-and-processing-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/p2p3-inline-c-xcut-and-processing-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/p2p3-inline-c-xcut-and-processing-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/p2p3-inline-c-xcut-and-processing-202612 --title "fix: OCR 深审 P2/P3 清单 wave 3 —— 横切与 processing / operators 中从未认领的 43 条（内嵌清单）" --body-file .planning/p2p3-inline-c-xcut-and-processing-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
