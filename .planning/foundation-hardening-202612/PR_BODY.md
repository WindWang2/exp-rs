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

## sleep→条件等待对照（gate 1）

（待填）

## 剩余清单（供下一轮续跑）

（待填）
