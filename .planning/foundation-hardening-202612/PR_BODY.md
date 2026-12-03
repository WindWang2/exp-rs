# PR_BODY — foundation-hardening-202612

（Phase 8 完成时填充；此处为骨架）

## 摘要

（待填）

## P2 处置表（gate 2：`^\| P2 \|` ≥ 80 行）

| P2 | 编号 | 模块 | 状态 | 回归用例/证据 |
| --- | --- | --- | --- | --- |
| P2 | F-S-agent-02-01 | agent | fixed | tests/test_agent_swarm_p2_data_platform.cpp（commit 0c5f66f598） |
| P2 | F-S-agent-02-02 | agent | fixed | tests/test_agent_swarm_p2_data_platform.cpp（commit 0c5f66f598） |
| P2 | F-S-agent-02-03 | agent | fixed | tests/test_agent_swarm_p2_data_platform.cpp（commit 0c5f66f598） |
| P2 | F-S-agent-harness-01-01 | agent | fixed | tests/test_agent_swarm_p2_harness.cpp（0c5f66f598） |
| P2 | F-S-agent-harness-04-01 | agent | fixed | tests/test_agent_swarm_p2_harness.cpp（0c5f66f598） |
| P2 | F-S-agent-harness-06-03 | agent | fixed | tests/test_agent_swarm_p2_harness.cpp（0c5f66f598） |
| P2 | F-S-agent-spatial-tools-02-01 | agent | fixed | tests/test_agent_swarm_p2_spatial_tools.cpp（0c5f66f598） |
| P2 | F-S-agent-spatial-tools-02-02 | agent | fixed | tests/test_agent_swarm_p2_spatial_tools.cpp（0c5f66f598） |
| P2 | F-S-agent-agentbench-01-02 | agent | fixed | tests/test_agent_swarm_p2_agentbench.cpp（0c5f66f598） |
| P2 | F-S-agent-tool-catalog-01-01 | agent | fixed | tests/test_agent_swarm_p2_tool_catalog.cpp（0c5f66f598） |
| P2 | F-S-agent-03-03 | agent | deferred-owned-by-open-PR#2251 | 文件 src/agent/lab_grader_kernels.cpp / output_verifier.cpp 在 PR #2251 改动集中 |
| P2 | F-S-agent-03-09 | agent | deferred-owned-by-open-PR#2251 | 文件 src/agent/lab_grader_kernels.cpp / output_verifier.cpp 在 PR #2251 改动集中 |
| P2 | F-S-agent-05-01 | agent | deferred-owned-by-open-PR#2251 | 文件 src/agent/lab_grader_kernels.cpp / output_verifier.cpp 在 PR #2251 改动集中 |
| P2 | F-S-agent-05-02 | agent | deferred-owned-by-open-PR#2251 | 文件 src/agent/lab_grader_kernels.cpp / output_verifier.cpp 在 PR #2251 改动集中 |
| P2 | F-S-agent-03-04 | agent | deferred-owned-by-open-PR#2251 | 文件 src/agent/lab_grader_kernels.cpp / output_verifier.cpp 在 PR #2251 改动集中 |
| P2 | F-S-agent-03-05 | agent | deferred-owned-by-open-PR#2251 | 文件 src/agent/lab_grader_kernels.cpp / output_verifier.cpp 在 PR #2251 改动集中 |
| P2 | F-S-agent-05-03 | agent | deferred-owned-by-open-PR#2251 | 文件 src/agent/lab_grader_kernels.cpp / output_verifier.cpp 在 PR #2251 改动集中 |
| P2 | F-S-agent-ops-01-01 | agent | deferred-owned-by-open-PR#2241 | src/agent_ops/ops_driver.cpp（且 src/agent_ops 在写范围外） |
| P2 | F-S-processing-algorithms-12-03 | processing | deferred-owned-by-open-PR#2250 | src/processing/algorithms/terrain_analysis.cpp |
| P2 | F-S-operators-rs-15-01 | operators | deferred-owned-by-open-PR#2250 | src/operators/rs/rs_terrain_analysis_operator.cpp |
| P2 | F-S-app-04-01 | app | deferred-owned-by-open-PR#2249 | src/app/main_window_project.cpp |
| P2 | F-S-app-05-02 | app | deferred-owned-by-open-PR#2249 | src/app/project_context.cpp |
| P2 | F-S-app-experiment-studio-01-01 | app | deferred-owned-by-open-PR#2245 | src/app/experiment_studio/experiment_studio_dock.cpp |
| P2 | F-S-app-experiment-studio-01-02 | app | deferred-owned-by-open-PR#2245 | src/app/experiment_studio/experiment_studio_dock.cpp |
| P2 | F-S-app-experiment-studio-01-03 | app | deferred-owned-by-open-PR#2245 | src/app/experiment_studio/experiment_studio_dock.cpp |
| P2 | F-S-processing-02-01 | processing | fixed | tests/test_processing_swarm_p2_registration.cpp |
| P2 | F-S-processing-02-02 | processing | fixed | tests/test_processing_swarm_p2_registration.cpp |
| P2 | F-S-processing-03-03 | processing | fixed | tests/test_processing_swarm_p2_registration.cpp（工具+算子双侧校验） |
| P2 | F-S-processing-11-03 | processing | fixed | tests/test_processing_swarm_p2_otb.cpp |
| P2 | F-S-processing-11-04 | processing | fixed | tests/test_processing_swarm_p2_otb.cpp |
| P2 | F-S-processing-11-06 | processing | fixed | tests/test_processing_swarm_p2_otb.cpp |
| P2 | F-S-processing-08-03 | processing | fixed | tests/test_processing_swarm_p2_cli.cpp（gdal2xyz/ogr2ogr/retile 三处） |
| P2 | F-S-processing-10-02 | processing | fixed | tests/test_processing_swarm_p2_cli.cpp |
| P2 | F-S-operators-framework-02-01 | operators | fixed | tests/test_operators_swarm_p2_model_catalog.cpp |
| P2 | F-S-operators-framework-02-03 | operators | fixed | tests/test_operators_swarm_p2_model_catalog.cpp |
| P2 | F-S-operators-framework-02-04 | operators | fixed | tests/test_operators_swarm_p2_model_catalog.cpp |
| P2 | F-S-operators-rs-07-01 | operators | fixed | tests/test_operators_swarm_p2_schema.cpp |
| P2 | F-S-operators-rs-07-02 | operators | fixed | tests/test_operators_swarm_p2_misc.cpp |
| P2 | F-S-operators-gdal-01-02 | operators | fixed | tests/test_operators_swarm_p2_misc.cpp（red 需逗号 locale，本机无——green 为回归守卫） |
| P2 | F-S-processing-11-02 | processing | fixed | tests/test_processing_swarm_p2_otb.cpp（5 个波段参数声明） |
| P2 | F-S-operators-rs-06-01 | operators | fixed | tests/test_operators_swarm_p2_schema.cpp（object/boolean/array 类型对齐） |
| P2 | F-S-processing-05-02 | processing | fixed | tests/test_processing_swarm_p2_sar.cpp（负 noiseVariance 拒绝） |
| P2 | F-S-agent-tools-01-01 | agent | fixed | tests/test_agent_swarm_p2_tools.cpp（covs 按类展平；JM 距离恢复有限值） |
| P2 | F-S-agent-cartography-01-01 | agent | fixed | tests/test_operators_swarm_p2_schema.cpp（produce grade→tolerance；测试遍历全部注册算子 stamp，连带发现 temporal_seasonal_breaks 的带注解 grade 串并修复） |
| P2 | F-S-processing-12-04 | processing | fixed | tests/test_processing_swarm_p2_vector.cpp（MultiPoint 输入 hull 多边形写入 Polygon sink；按上游语义） |
| P2 | F-S-processing-14-03 | processing | fixed | tests/test_processing_swarm_p2_vector.cpp（sink singleType，单部件不再回包） |
| P2 | F-S-processing-algorithms-09-01 | processing | fixed | test_processing_swarm_p2_r8.cpp（b06→SWIR1/b07→SWIR2；连带修正 test_satellite_products 中固化旧映射的 oracle） |
| P2 | F-S-processing-algorithms-04-03 | processing | fixed | test_processing_swarm_p2_r8.cpp（RASE=RMS(per-band RMSE)，150→212.13） |
| P2 | F-S-processing-algorithms-12-01 | processing | already-fixed-or-moved | test_processing_swarm_p2_r8.cpp：origin/master 对半径 1e6 已返回 false（越界前提不可复现），保留守卫用例 |
| P2 | F-S-processing-algorithms-12-04 | processing | fixed | test_processing_swarm_p2_r8.cpp（searchRadiusCells 上界=max(w,h)） |
| P2 | F-S-processing-05-03 | processing | fixed | test_processing_swarm_p2_r8.cpp（displacement 钳到 window-1，方向 45° 复现原 NaN） |
| P2 | F-S-operators-rs-04-01 | operators | fixed | test_processing_swarm_p2_r8.cpp（非字符串 bands 数组在 IO 前拒绝） |
| P2 | F-S-geospatial-07-03 | geospatial | fixed | test_geospatial_swarm_p2_probe.cpp（URL userinfo 脱敏后进入 toJson） |
| P2 | F-S-geospatial-08-05 | geospatial | fixed | test_geospatial_swarm_p2_products.cpp（TM/ETM+ 用 legacy 波长表：B6=11450nm；OLI 保持 1610nm） |
| P2 | F-S-geospatial-05-05 | geospatial | fixed | test_geospatial_swarm_p2_products.cpp（gt[2]/gt[4]≠0 拒绝为无效网格/窗口） |
| P2 | F-S-agent-spatial-tools-01-01 | agent | deferred-owned-by-track05 | src/agent/spatial_tools/governance_tools.cpp 属排除文件（track 05） |
| P2 | F-S-agent-01-05 | agent | deferred-owned-by-track05 | src/agent/agent_copilot_dock_widget.cpp 属排除文件（track 05） |
| P2 | F-S-geospatial-02-02 | geospatial | deferred-owned-by-track02 | src/geospatial/cog/** 属排除文件（track 02 新增 API） |
| P2 | F-S-geospatial-02-03 | geospatial | deferred-owned-by-track02 | src/geospatial/cog/** 属排除文件（track 02 新增 API） |
| P2 | F-S-geospatial-03-01 | geospatial | deferred-owned-by-track02 | src/geospatial/doctor/** 属排除文件（track 02） |
| P2 | F-S-operators-rs-04-02 | operators | wontfix-with-reason | 修复点在 src/analysis/classification/rs_post_process.cpp —— src/analysis 不在本 track 写范围且无对应排除 track 归属；建议后续 analysis track 认领 |

## sleep→条件等待对照（gate 1）

（待填）

## 剩余清单（供下一轮续跑）

（待填）
