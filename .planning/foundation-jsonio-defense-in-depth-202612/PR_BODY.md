> **未使用 CI，也不等待任何远端运行或检查状态**：本 PR 的全部验收来自本地命令的实际输出（`cmake --build --preset linux-dev`、`ctest --preset linux-dev`、`scripts/dev/scan_json_reader_sites.py`），逐条记录于 `.planning/foundation-jsonio-defense-in-depth-202612/EVIDENCE.md`。本 PR 不读取、不等待任何远端运行结果。关联 issue：#2862。

## 背景与前提修正

GOAL 原假设“60 个未设栈深上限的站点”。基线审计（subagent #1 与扫描器双重独立复核）证明：**60 个文件共 62 个真实构造点中，仅 13 个缺 `stackLimit`**，48 个已在 master 上设防（pin + catch/字节上限）。本 track 按 Autonomy 默认规则对全部 60 个文件逐站点裁决：不受信任/半信任输入一律收敛到 `sicnu::jsonio::parseBounded`（字节上限 → 定深 stackLimit → 类型化错误，jsoncpp 越限抛 `Json::Exception` 而非返回 false，故 catch 是契约的一部分）；可信输入最低限度显式 pin；已有等效防御的站点不再迁移（避免纯 churn）。成功路径解析结果不变（每个迁移站点配 corpus 等价/往返测试）。

## 收口统计（与 `git diff origin/master` 逐文件核对）

| 处置 | 文件数 |
| --- | --- |
| migrated-parseBounded（迁移到 `sicnu::jsonio::parseBounded`） | 35 |
| stackLimit-pinned（可信输入，补显式 pin 128） | 4 |
| stackLimit-pinned + catch（严格选项不可复制，pin+catch 收口） | 1 |
| keep + read-cap（保留 builder，补字节上限） | 2 |
| keep（master 上已等效设防，或严格选项不可复制，书面理由） | 17 |
| no-change（仅注释提及，非解析站点） | 1 |
| **合计** | **60** |

## 站点处置表（60 文件 / 62 构造点）

| # | 文件 | 信任 | 处置状态 | 说明 |
| --- | --- | --- | --- | --- |
| 1 | src/agent/autonomy/autonomy_policy.cpp | SEMI | migrated-parseBounded | 保留原深 64；typed failure |
| 2 | src/agent/cartography/solution_registry.cpp | SEMI | migrated-parseBounded | 128 / 512 KiB（原上限保留） |
| 3 | src/agent/cartography/style_spec.cpp | SEMI | migrated-parseBounded | 128 / 512 KiB |
| 4 | src/agent/copilot_tool_gate.h | UNTRUSTED | migrated-parseBounded | 64 / 1 MiB（对齐 dispatcher 上限） |
| 5 | src/agent/harness/capability_catalog.cpp | SEMI | keep | 本地 readJsonFileBounded 已 pin128+4 MiB+catch，等效 |
| 6 | src/agent/harness/capability_knowledge.cpp | SEMI | keep | 同 #5 helper |
| 7 | src/agent/harness/capability_relations.cpp | SEMI | keep | 同 #5 helper |
| 8 | src/agent/spatial_tools/explain_step_tool.cpp | TRUSTED | stackLimit-pinned | 补 pin 128 |
| 9 | src/agent/spatial_tools/mission_tools.cpp | TRUSTED | stackLimit-pinned | 补 pin 128 |
| 10 | src/agent/spatial_tools/temporal_workspace_tools.cpp | UNTRUSTED | migrated-parseBounded | 保留 64 / 8 MiB |
| 11 | src/agent/spatial_tools/vector_inspect_tool.cpp | SEMI | migrated-parseBounded | 128 / 16 MiB（大型合法几何） |
| 12 | src/agent_loop/session_journal.cpp | SEMI/UNTRUSTED | keep | failIfExtra+rejectDupKeys 强于 parseBounded；64 MiB |
| 13 | src/agentbench/case_schema.cpp | SEMI | migrated-parseBounded | 128 / 256 KiB（语料 ≤3 KiB/文件） |
| 14 | src/agentbench/fake_agent.cpp | SEMI | migrated-parseBounded | 128 / 256 KiB |
| 15 | src/agentbench/suite.cpp | SEMI | migrated-parseBounded | 128 / 256 KiB |
| 16 | src/agentbench/trace.cpp | SEMI | migrated-parseBounded | 128 / 64 MiB（D-013：解析器自身 100000 步预算） |
| 17 | src/app/main_window_workbench.cpp | TRUSTED | stackLimit-pinned | 补 pin 128 |
| 18 | src/app/stac_client.cpp | UNTRUSTED | migrated-parseBounded | 保留 64 / 8 MiB（对齐 STAC 结果上限） |
| 19 | src/app/teaching/lab_cockpit_dock.cpp | SEMI | migrated-parseBounded | 保留 256 / 16 MiB |
| 20 | src/app/teaching/lab_operator_launch.cpp（站点 ×2） | UNTRUSTED | migrated-parseBounded | 256 / 256 KiB ×2 |
| 21 | src/app/workbench/temporal_workbench_panel.cpp | SEMI | migrated-parseBounded | 64 / 256 KiB（source-contract 覆盖） |
| 22 | src/app/workflow/pipeline_editor_dock.cpp | UNTRUSTED | migrated-parseBounded | 保留 256 / 16 MiB（source-contract 覆盖）；`tr("Refused to parse %1: %2")` 诊断文案保留 |
| 23 | src/cli/cli_agent_ops_commands.cpp（站点 ×2） | UNTRUSTED | migrated-parseBounded | parseRefs :48 → 128 / 256 KiB（argv 量级）；token-file :85 keep（master 上已 1 MiB+pin128+catch，等效不迁移） |
| 24 | src/contracts/contract_descriptor.cpp | SEMI | migrated-parseBounded | 128 / 256 KiB；paramToJson 回退保持 |
| 25 | src/contracts/graph_assembly.cpp | SEMI | migrated-parseBounded | 128 / 4 MiB + readFileBounded（最大数据文件 456 KB） |
| 26 | src/contracts/tool/contract_inventory_main.cpp | SEMI | migrated-parseBounded | 128 / 1 MiB + readFileBounded |
| 27 | src/explain/adapters/workflow_projection.cpp | TRUSTED | stackLimit-pinned | 补 pin 128 |
| 28 | src/explain/guidance_store.cpp | SEMI | keep | master 上已 pin128+catch；`allowComments=true` 即 jsoncpp 默认，与 parseBounded 等价，迁移属纯 churn |
| 29 | src/faultlab/fault_scenario.cpp | UNTRUSTED | keep | failIfExtra+noComments，4 MiB |
| 30 | src/geospatial/metadata/canonical_metadata.cpp | SEMI | migrated-parseBounded | 128 / 1 MiB；公开 rasterMetadataFromJsonText |
| 31 | src/grader/grader_json.cpp | UNTRUSTED | keep | failIfExtra+noComments；输入为 Qt 重序列化字节 |
| 32 | src/help/help_content_store.cpp | SEMI | keep+read-cap | builder 保留（pin64/failIfExtra/rejectDupKeys）+ 1 MiB 读取上限 |
| 33 | src/help/terminology_provider.cpp | SEMI | keep+read-cap | 同 #32 + 1 MiB 读取上限 |
| 34 | src/lab/session_store.cpp | SEMI | migrated-parseBounded | 16 MiB 预读尺寸检查（`portable::pathFromUtf8` 打开）+ parseBounded 64；makeStrictReader 删除 |
| 35 | src/lab_pack/lab_pack.cpp | UNTRUSTED | migrated-parseBounded | 保留 128 / 16 MiB |
| 36 | src/operators/runtime/python_script_operator.cpp | UNTRUSTED | stackLimit-pinned+catch | pin 128 + try/catch（保留 failIfExtra/rejectDupKeys/noComments + 64 KiB） |
| 37 | src/preflight/capability_mirror.cpp | SEMI | migrated-parseBounded | 1000→128 收紧 + 检查返回值（D-009） |
| 38 | src/processing/framework/output_catalog.cpp | SEMI | migrated-parseBounded | 128 / 16 MiB + readFileBounded；恢复“never throw”契约 |
| 39 | src/recipes/lab_document.cpp | UNTRUSTED | migrated-parseBounded | 保留 256 / 1 MiB |
| 40 | src/recipes/lab_source.cpp | SEMI | migrated-parseBounded | 保留 256 / 16 MiB（读取路径已有 readCapped） |
| 41 | src/recipes/provider_interfaces.cpp | SEMI | migrated-parseBounded | 保留 256 / 16 MiB |
| 42 | src/recipes/scientific_recipe.cpp | SEMI | migrated-parseBounded | 保留 256 / 1 MiB |
| 43 | src/runtime/worker/worker_protocol.h | UNTRUSTED | migrated-parseBounded | 128 / 1 MiB（上游行读上限缺口另行记录，见文档） |
| 44 | src/scientific_state/asset_state_json.cpp | UNTRUSTED | migrated-parseBounded | 128 / 1 MiB |
| 45 | src/scientific_state/model_sidecar.cpp | SEMI | migrated-parseBounded | 128 / 1 MiB；裸 new/delete 顺带清理 |
| 46 | src/scientific_state/model_sidecar.h | — | no-change | 仅注释提及（约定说明块），非解析站点 |
| 47 | src/sdk/exprs/ipc_envelope.cpp | UNTRUSTED | migrated-parseBounded | 保留 128 / 1 MiB；E6002 typed 错误 |
| 48 | src/sdk/exprs/plugin_discovery.cpp | UNTRUSTED | migrated-parseBounded | 128 / 1 MiB；炸弹缓存等同空缓存忽略 |
| 49 | src/sdk/exprs/plugin_manifest.cpp | UNTRUSTED | keep | master 上已 pin128+catch；`allowComments=true` 即 jsoncpp 默认，与 parseBounded 等价（注释仅不收集，src 内无 `getComment` 使用者） |
| 50 | src/sdk/exprs/plugin_package.cpp | SEMI/UNTRUSTED | migrated-parseBounded | 保留 16 / 1 MiB（source-contract 覆盖） |
| 51 | src/sdk/exprs/plugin_snapshot.cpp | SEMI | migrated-parseBounded | 保留 32 / 64 KiB；64 KiB 预读尺寸检查（`portable::pathFromUtf8` 打开） |
| 52 | src/teaching/lab_completion_ledger.cpp | SEMI | keep | failIfExtra，32 MiB sidecar 上限 |
| 53 | src/teaching/lab_draft_store.cpp | SEMI | keep | failIfExtra，调用方上限 |
| 54 | src/teaching/lab_session_state.cpp | SEMI | keep | failIfExtra |
| 55 | src/teaching/verdict_stamp.cpp | SEMI/UNTRUSTED | keep | failIfExtra |
| 56 | src/verify/verify_pack.cpp | SEMI/UNTRUSTED | keep | ClassicNumericLocale pin + allowComments=false 不可复制；已 pin128+catch |
| 57 | src/verify/verify_types.cpp | SEMI/UNTRUSTED | keep | 同 #56 locale 纪律 |
| 58 | src/verify_adapters/bounded_io.cpp | SEMI | keep | 本地有界解析示范站点；上游 readFileBounded 已封顶 |
| 59 | src/workflow/ir2_registry_node_executor.cpp | TRUSTED | keep | pin 1024 有书面依据（对齐 Qt 解析深度上限）+ catch + fail-closed |
| 60 | src/workflow/workflow_checkpoint.cpp | UNTRUSTED | keep | pin 128 + catch + kMaxCheckpointDocumentBytes —— master 上已完整设防 |

（60 个文件行覆盖 62 个构造点：lab_operator_launch.cpp 与 cli_agent_ops_commands.cpp 各含双站点。）

## 超出本 track 范围、逐条记录在案

- 33 个 `CharReaderBuilder` 文件由在途 PR 持有（#2863 #2864 #2866 #2867 #2868 #2869 #2870 #2871），本 track 未触碰；合并后复查清单见 [docs/development/json-io-boundaries.md](../../docs/development/json-io-boundaries.md)，扫描器 `--exclude-owned-by-open-prs` 单独计数。
- `src/processing/framework/run_record_store.cpp` 的 3 处弃用 `Json::Reader`：#2863 所有，合并后迁 `parseBounded`。
- `src/runtime/worker/worker_process_io.h` 无显式行长上限（worker 传输层所有，非解析器问题）。

## 测试与证据

- 新增 16 个 `tests/test_<module>_jsonio_sites.cpp`（65 用例注册于 `ctest -R '_jsonio_sites'`；其中 R6 的 SidecarOperatorCatalog ×2 因 Catch2 PRE_TEST 发现时序在 R8 全量重建后首次执行 —— 见 EVIDENCE 对账说明）：每个迁移站点配 corpus 等价/往返 + 深度炸弹类型化拒绝两用例；不可达 seam（对话框/安装流）用 source-contract 覆盖（D-014）。
- 既有套件回归（gate 4 家族）与逐条本地命令输出：见 `EVIDENCE.md`。已知 **既有** 失败（经 master 版本复现证明与本 track 无关）：`test_stac_client buildSearchUrl`、`test_recipe_equivalence` ×3。
- 三轮评审（基线审计 / 对抗审查 / 规范审查）记录与 P0/P1=0 结论：见 `REVIEW_LOG.md`。
- 规范文档：[docs/development/json-io-boundaries.md](../../docs/development/json-io-boundaries.md)（信任级定义、字节上限表、新增站点流程、扫描器用法、33 文件复查清单）。
