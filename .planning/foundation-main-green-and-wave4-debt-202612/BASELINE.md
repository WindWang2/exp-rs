# BASELINE — foundation-main-green-and-wave4-debt-202612

Baseline captured: 2026-12-20 · worktree `/home/kevin/projects/rs-studio/exp-rs-foundation-main-green-and-wave4-debt-202612` · branch `zcode/foundation-main-green-and-wave4-debt-202612` off `origin/master`.

## 1. Master state (Phase 0 step 1)

- `git fetch origin --prune` → exit 0(首次调用因并行 epic fetch 竞态报 `cannot lock ref 'refs/remotes/origin/master'`,重试后干净;详见 DECISIONS.md D-001)。
- `git rev-parse origin/master` → `07758c42c74ca69b086eec7239b284142fd71fe4`(= GOAL 基线 SHA,2026-12-18)。
- `git log --oneline 07758c42c..origin/master` → **空**(主干未前进,无人在本 track 启动后修复编译错误 → A 包维持"修复 + 扫描",不重复修改风险解除)。
- `gh auth status` → 已登录 `WindWang2`(keyring),exit 0。
- `gh pr list --state open --limit 50` → `[]`(0 个);`gh issue list --state open` → `[]`(0 个)。无写范围重叠,无 Mission ≥ 50% 覆盖的外部 PR。

## 2. CI failure evidence (Phase 0 step 4, read-only retrieval)

Run `50308062127`("SICNU GEO RS - Autonomous Platform CI",push @ `07758c42c`,2026-12-18)job 结论(`gh run view 50308062127 --json jobs`):

| Job | Conclusion | Failed step |
| --- | --- | --- |
| Scripts/Dev Oracle Tests | success | — |
| Tier 1 - Fast Required (Linux GCC) | **failure** | Compile Core & Test Targets(其后步骤 skipped) |
| Tier 2 - Full Integration & Sanitizers | **failure** | Build Sanitizer Test Targets(ASan+UBSan 套件 skipped) |
| Tier 3 - macOS Clang Configure & Build Seam | **failure** | Offline Bundle Guard Test (#1697) |
| Tier 3 - Windows MSVC / vcpkg、AppImage | success | — |

断言原文(均以 `gh run view --job <id> --log-failed` / `gh api .../logs` 抓取,逐字):

- Tier 1(job 155254235623):
  ```
  /home/runner/work/exp-rs/exp-rs/tests/test_obia_integration.cpp:45:39: error: invalid conversion from 'const double*' to 'double*' [-fpermissive]
  ninja: build stopped: subcommand failed.
  ```
- Tier 2(job 155254236138):同文件同错误,同 `ninja: build stopped: subcommand failed.`
- macOS(job 155254235741):
  ```
  Run sh tests/test_r22_infra_bundle_guard.sh --repo-root .
  test_r22_infra_bundle_guard: FAIL: incremental: existing bundle content was deleted
  ##[error]Process completed with exit code 1.
  ```
  (守卫失败发生在同 job 内一组 2 个 FAST/tier=platform ctest 全过、Total Test time 3.46 s 之后 —— 脚本自身的 incremental 模式报"既有 bundle 内容被删除"。)

错误写法仍在 HEAD:`git show origin/master:tests/test_obia_integration.cpp` 第 44-45 行:

```cpp
const double geoTransform[6] = { 100.0, 2.0, 0.0, 50.0, 0.0, -2.0 };
REQUIRE( GDALSetGeoTransform( ds, geoTransform ) == CE_None );
```

## 3. #2739 inventory (Phase 0 step 6)

`git show --stat 07758c42c^2` → merge commit `2f330b15d9a5c91aeed290f2a5774ab0772f146f` "fix: correct 25 confirmed defects from the module review",50 files changed, 2006 insertions(+), 236 deletions(-)。PR #2739 正文逐条声明 Closes #2714–#2738,且明示"本地 `build-dev` 没有可编译工程,这批回归测试还没有跑过"。

25 行清单(问题号 · 修复文件 · 回归测试 · 验证命令;映射由 PR 正文分组 + `git show 07758c42c^2 -- <file>` 逐文件核对得出):

| 问题 | 修复文件(#2739 diff) | 对应测试(是否存在) | 验证命令 |
| --- | --- | --- | --- |
| 2714 | `src/processing/providers/gdal_tools/gdal_tool_wrapper.cpp` | `tests/test_gdal_tool_wrapper.cpp` 新增用例(+195) | `ctest -R test_gdal_tool_wrapper -j1` |
| 2715 | 同上(暂存路径只替换完全相同的参数) | 同上 | 同上 |
| 2716 | `src/operators/rs/rs_spectral_index_operator.cpp`(DNBR→dNBR 身份) | `tests/test_r33_t04_spectral_claim_contract.cpp` 新增 "dNBR resume identity distinguishes post-fire bands" | `ctest -R test_r33_t04_spectral_claim_contract -j1` |
| 2717 | `src/operators/rs/rs_terrain_landform_operator.cpp`(Byte / NoData 255) | `tests/test_terrain_analytics_e2e.cpp` 新增用例(+42) | `ctest -R test_terrain_analytics_e2e -j1` |
| 2718 | `src/operators/gdal/gdal_polygonize_operator.cpp`(GDALClose 失败不发布) | `tests/test_operators_swarm_w4_35.cpp` 源契约钉(`dstCloseErr != CE_None` + 清理文案,+2 行;子代理 #1 核对) | `ctest -R test_operators_swarm_w4_35 -j1` |
| 2719 | `src/processing/algorithms/mosaic_blend.cpp`(奇数边进粗网格) | `tests/test_mosaic_blend.cpp` 新增用例(+32) | `ctest -R test_mosaic_blend -j1` |
| 2720 | `src/app/georeferencer/rs_sift_matcher.cpp`/`.h` + `rs_sift_dialog.h`(内点率用截断匹配数) | `tests/test_sift_matcher.cpp` 新增用例(+37) | `ctest -R test_sift_matcher -j1` |
| 2721 | `src/operators/rs/rs_recode_operator.cpp` + `src/app/classification/rs_post_process_task.cpp`(identity 后置,保目标类色;两处均带 #2721 注释) | `tests/test_r31_t03_post_process_cancel.cpp` "Post-process recode: identity mapping keeps the surviving class color"(+96;子代理 #1 勘误) | `ctest -R test_r31_t03_post_process_cancel -j1` |
| 2722 | `src/analysis/segmentation/rs_hierarchy_class_consolidator.cpp` + `src/app/classification/qgsclassificationmainwindow.cpp`/`.h`(重编码成功后才改样本/类定义) | `tests/test_r26_workbench_classification_ux.cpp` "ClassificationStudio: a failed class merge leaves samples and defs unchanged"(+128;子代理 #1 勘误) + `tests/test_r27_t04_classification_orphan.cpp`(+52) | `ctest -R test_r26_workbench_classification_ux -j1` |
| 2723 | `src/app/dialogs/batch_processing_dialog.cpp`(+4,取消分支 QMessageBox 计数;子代理 #1 勘误:+4 属本条非 2714/2715 共享) | **#2739 无任何测试**(r31_t03 的 +96 全属 2721)→ wave5 源契约钉补 | wave5:`ctest -R test_app_wave5_review2739_pins -j1` |
| 2724 | `src/app/dialogs/stac_browser_dialog.cpp`(3 处回调 receiver 改 qApp) | #2739 无对应测试 → wave5 源契约钉补 | wave5:`ctest -R test_app_wave5_review2739_pins -j1` |
| 2725 | `src/app/dialogs/runtime_observability_dialog.cpp` + `src/app/dialogs/data_doctor_dialog.cpp`(导出失败提示 + QFile 路径) | #2739 无对应测试 → wave5 源契约钉补 | wave5:`ctest -R test_app_wave5_review2739_pins -j1` |
| 2726 | `src/processing/algorithms/temporal/temporal_fit.cpp` + `src/operators/rs/rs_temporal_phenology_operator.cpp`(doy 0 = 无时相) | `tests/test_temporal_irregular.cpp` 新增用例(+46) | `ctest -R test_temporal_irregular -j1` |
| 2727 | `src/geospatial/remote/remote_identity_token.cpp`(去分号与 %3D 凭据) | `tests/test_io_uri.cpp` 新增用例(+30) | `ctest -R test_io_uri -j1` |
| 2728 | `src/dataset/split.cpp`(时间切分忽略缺失时间) | `tests/test_split_leakage.cpp` 新增用例(+183) | `ctest -R test_split_leakage -j1` |
| 2729 | `src/dataset/split.cpp`(无范围样本不进空间缓冲训练集) | 同上 | 同上 |
| 2730 | `src/geospatial/cog/cog_validator.cpp`(概览两轴都要进一瓦片) | R2–R3 核对(test_geospatial_swarm_w4_31 扩展 +85) | `ctest -R test_geospatial_swarm_w4_31 -j1` |
| 2731 | `src/geospatial/crs/grid_descriptor.cpp`(footprintPolygon 沿边界走) | `tests/test_io_grid_descriptor.cpp` 新增用例(+56) | `ctest -R test_io_grid_descriptor -j1` |
| 2732 | `src/app/obia/rs_obia_main_window.cpp`(GUI tooltip "metres"→"spectral distance";操作面快照无涉,已核对无回归) | #2739 无对应测试 → wave5 源契约钉补 | wave5:`ctest -R test_app_wave5_review2739_pins -j1` |
| 2733 | `src/agent/spatial_tools/sample_tools.cpp`(EPSG:4326 OAMS_TRADITIONAL_GIS_ORDER) | `tests/test_agent_swarm_p2_spatial_tools.cpp` 扩展(+118) | `ctest -R test_agent_swarm_p2_spatial_tools -j1` |
| 2734 | `src/agent/spatial_tools/spectral_spatial_tools.cpp`(完整逆仿射) | `tests/test_spectral_agent_tools.cpp` 扩展(+88) | `ctest -R test_spectral_agent_tools -j1` |
| 2735 | `src/analysis/segmentation/rs_parent_link.cpp` + `src/analysis/segmentation/rs_majority_vote.h`(宽下标 / Count 模板化) | `tests/test_object_hierarchy.cpp` "ParentLink visits every pixel on a wide index"(带 #2735 注释;子代理 #1 核对) | `ctest -R test_object_hierarchy -j1` |
| 2736 | `src/analysis/segmentation/rs_object_hierarchy.cpp` + `rs_hierarchy_class_consolidator.cpp` + `rs_majority_vote.h`(pixelCount64) | `tests/test_object_hierarchy.cpp` 扩展(+192) | `ctest -R test_object_hierarchy -j1` |
| 2737 | `src/analysis/segmentation/rs_otb_segmenter.cpp`(崩溃退出不算成功) | `tests/test_object_hierarchy.cpp` "OtbSegmenter treats CrashExit as failure even when a label GeoTIFF exists"(伪造 otbcli 写 label 后 kill 自身;仅非 Unix SKIP;子代理 #1 勘误) | `ctest -R test_object_hierarchy -j1` |
| 2738 | `src/analysis/classification/rs_classifier_mlp.cpp`/`.h`(NaN 第 0 列不做 argmax) | `tests/test_classifier_mlp.cpp` 扩展(+64) | `ctest -R test_classifier_mlp -j1` |

R2–R3 起点结论:25 处修复中 ≥ 14 处已带 #2739 自带回归测试;标"R2–R3 核对"的 11 处在 R2–R3 逐一定查,缺用例的按 Autonomy default #2 补最小用例(目标 ≥ 10 条,命名 `test_<module>_wave5_<topic>`)。

## 4. Wave-4 deferred lists (#2652,source of work package C)

来源:`.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`"P2 处置总表"与"剩余清单 / 边界"(本 track 从 `git show origin/master:` 读取,只读)。

### 4a. `deferred-<scope>` 9 行(当时写范围外;本 track 写范围已含其文件)

| 编号 | issue | 位置 | 原状态 | 缺陷要点 |
| --- | --- | --- | --- | --- |
| X-UI-06-F02 | #2311 | `src/processing/algorithm_engine.cpp:48` | deferred-processing | 处理引擎缺陷(见处置时定位) |
| AG-13-F01 | #2314 | `src/agent_ops/task_center_executor.cpp:245-255` | deferred-agent-ops | task executor 缺陷 |
| AG-13-F02 | #2314 | `src/agent_ops/repair_approval.cpp:245` | deferred-agent-ops | repair approval 缺陷 |
| SP-02-F03 | #2313 | `src/workflow/artifact_gc.cpp:235-246` | deferred-workflow | artifact GC 缺陷 |
| SP-04-F01 | #2313 | `src/grader/grader_matcher.cpp:47-52` | deferred-grader | grader matcher 缺陷 |
| SP-05-F06 | #2313 | `src/recipes/lab_source.cpp:103-107` | deferred-recipes | lab source 缺陷 |
| SP-07-F02 | #2313 | `src/science_context/broker.cpp:155` | deferred-science-context | broker 缺陷 |
| SP-07-F03 | #2313 | `src/science_context/agent_adapter.cpp:369-370` | deferred-science-context | adapter 缺陷 |
| UI-18-F03 | #2310 | `src/teaching/lab_completion_ledger.cpp:361-363` | deferred-teaching | ledger 缺陷 |

### 4b. `deferred-followup` 15 行(设计/线程类)

| 编号 | issue | 位置 | 理由(原注) |
| --- | --- | --- | --- |
| UI-07-F02 | #2310 | stac_browser_dialog.cpp:465 | worker-fetch cursor timeout/cancel 需 async STAC open 重设计(网络+UI 生命周期) |
| UI-08-F05 | #2310 | qgsgeoreftransform.cpp:234,260 | per-call QgsCoordinateTransform cache + worker offload 是 perf 重构,无安全 seam |
| UI-11-F02 | #2310 | qgsclassificationmainwindow.cpp:3007-3012 | in-flight callback guard 跨 open-image 状态机(需独立 slice) |
| UI-11-F03 | #2310 | qgsclassificationmainwindow.cpp:4485-4492 | path-restore ordering 依赖同 UI-11-F02 状态机 slice |
| UI-11-F05 | #2310 | rs_classify_flowchart_widget.cpp:355,367 | flowchart setter wiring 需跨 5 条 result path 的 per-flow state |
| UI-12-F05 | #2310 | band_role_combo.cpp:19-30 | async populate 改 combo 契约,需 caller audit |
| UI-16-F03 | #2310 | rs_obia_main_window.cpp:947-952 | OBIA rehydrate worker offload(GUI-thread IO 重设计) |
| UI-17-F04 | #2310 | teaching_admin_dock.cpp:151-156 | Windows batch-grader terminate 平台特定,本宿主不可测 |
| X-UI-02-F02 | #2311 | rs_classify_flowchart_widget.cpp:69 | inline setStyleSheet px scaling 需 uiScale token 转换设计 |
| X-UI-03-F02 | #2311 | teaching_admin_dock.cpp:157-176 | 同 UI-17-F04 的 Windows-only GUI-join 家族 |
| X-UI-03-F03 | #2311 | agent_copilot_dock_widget.cpp:534-540 | copilot nested-processEvents 状态机重设计(**文件被本 track 写范围排除 → 03/04/05**) |
| X-UI-03-F04 | #2311 | python_script_editor.cpp:42 | python editor in-process QThread 架构漂移(已记录 follow-up) |
| X-UI-06-F03 | #2311 | georef_dual_window.cpp:250-252 | dual-window sync 生产不可达,wiring 属产品决策 |
| AG-03-F02 | #2312 | raster_display_service.cpp:42 | bandStatistics worker offload 是 display-pipeline 线程重设计 |
| AG-12-F03 | #2312 | agent_tool_host.cpp:858-864 | discovery execute offload 需 host worker pool 契约 |

注:src/core、src/gui 属 QGIS 衍生只读层 — 上表条目若落在其中处置为 `deferred-qgis-vendored`(qgsgeoreftransform、qgsclassificationmainwindow、band_role_combo 等按实际所在目录核对)。

### 4c. W1b 悬挂(基线既有,非第四波引入)

`tests/test_r14_D_vector_edit_honesty.cpp` 2 用例在第四波 track 宿主上 300 s 超时(首个 RED 轮、未打补丁时即挂):
- "Facade toggleEditing stop releases the DataManager Edit Lease (W1b)"
- "Facade saveEdits on a refused commit keeps the lease and the buffer (W1b)"
第四波 EVIDENCE 记为 OUT_OF_SCOPE;本 track Completion gate 第 5 条要求收敛或给出产品侧根因 + 复现命令。

### 4d. #2646 justified P3 4 条(来源:`.planning/feature-notification-center-and-support-bundle/REVIEW_LOG.md` R2/R3 表)

| # | 级别 | 位置 | 内容 | 原 justification |
| --- | --- | --- | --- | --- |
| R2-8 | P3 | `output_retention.cpp` sink | retention 在 GUI 进程无 dry-run 调用点 | 接口存在、sink 语义已被测试锁定;GUI dry-run 面属新增产品面(source-track D-012) |
| R2-15(残余) | P3 | `notification_center_dialog.cpp` | 治理库"同路径原地重建"的重开探测残余 | WorkspaceService 无 store 生命周期信号(头不在当时写范围),file-identity 探测列后续 |
| R2-17(限界) | P3 | `diagnostics_bundle.cpp` | home 大小写不敏感替换不做 | 产品目标 Linux |
| R3-8 | P3 | `notification_store.h` | `NotificationFilter::beforeMs` 仅测试使用 | 头注释已标 Reserved,SQL/内存双路径对称性所需 |

## 5. Local build baseline (this host)

- Configure:`cmake --preset linux-dev` → **exit 0**(Configuring done 47.8 s,Generating done 37.1 s,binary dir `.build/linux-dev`)。资源:16 核 / 64 GB,fetch 后 RSS 24.6 GB / load 记录见 EVIDENCE.md。
- 后台全量构建 `cmake --build --preset linux-dev`(-j2,Ninja)启动于 Phase 0;60 s 间隔 CPU/RSS 采样写入 `/tmp/build_resources.log`(经 DECISIONS.md D-003 裁决:宿主可测,按硬约束降级规则执行)。
- 首次 commit 后的既有事实:`.gitignore` 白名单三行模式与 `.planning/lab-spec-data-driven/` 条目一致;`git check-ignore -v` 命中否定模式行(exit 0),`git status --porcelain` 仍列出 `?? .planning/foundation-main-green-and-wave4-debt-202612/` → 实际可追踪(与既往 6 个 track 行为一致,见 DECISIONS.md D-002)。
