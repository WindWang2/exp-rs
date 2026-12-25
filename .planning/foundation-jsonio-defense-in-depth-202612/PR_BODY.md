> **未使用 CI，验收全部来自本地命令**；不读取、不等待任何远端运行或检查状态。本 PR 的全部验收来自本地命令的实际输出（`cmake --build --preset linux-dev`、`ctest --preset linux-dev`、`scripts/dev/scan_json_reader_sites.py`），逐条记录于 `.planning/foundation-jsonio-defense-in-depth-202612/EVIDENCE.md`。本 PR 不读取、不等待任何远端运行结果。关联 issue：#2862。

## 背景与前提修正

GOAL 原假设“60 个未设栈深上限的站点”。基线审计（subagent #1 与扫描器双重独立复核）证明：**60 个文件共 62 个真实构造点中，仅 13 个缺 `stackLimit`**，48 个已在 master 上设防（pin + catch/字节上限）。本 track 按 Autonomy 默认规则对全部 60 个文件逐站点裁决：不受信任/半信任输入一律收敛到 `sicnu::jsonio::parseBounded`（字节上限 → 定深 stackLimit → 类型化错误，jsoncpp 越限抛 `Json::Exception` 而非返回 false，故 catch 是契约的一部分）；可信输入最低限度显式 pin；已有等效防御的站点不再迁移（避免纯 churn）。成功路径解析结果不变（每个迁移站点配 corpus 等价/往返测试）；**每个迁移站点的字节上限都与 master 代码逐条对照**（见下节与 D-011/D-017）。

## 收口统计（与 `git diff origin/master` 逐文件核对）

| 处置 | 文件数 | 其中本 PR 有代码改动 |
| --- | --- | --- |
| migrated-parseBounded（迁移到 `sicnu::jsonio::parseBounded`） | 35 | 35 |
| stackLimit-pinned（builder 带 `stackLimit` pin） | 24 | 7 —— 新增 pin ×4、新增 pin+catch ×1、新增读取上限 ×2；其余 17 个为 master 上已设防、经逐站点核实后保持不动（严格选项不可复制，或与 parseBounded 等效） |
| no-change（仅注释提及，非解析站点） | 1 | 0 |
| **合计** | **60** | 42 |

## 站点处置表（60 文件 / 62 构造点）

| # | 文件 | 信任 | 处置状态 | 说明 |
| --- | --- | --- | --- | --- |
| 1 | src/agent/autonomy/autonomy_policy.cpp | SEMI | migrated-parseBounded | 保留原深 64 / 1 MiB（master 无字节上限；策略文档 KB 级；当前无生产调用方） |
| 2 | src/agent/cartography/solution_registry.cpp | SEMI | migrated-parseBounded | 128 / 512 KiB（原上限保留） |
| 3 | src/agent/cartography/style_spec.cpp | SEMI | migrated-parseBounded | 128 / 512 KiB |
| 4 | src/agent/copilot_tool_gate.h | UNTRUSTED | migrated-parseBounded | 64 / 1 MiB（master 无字节上限；dispatcher 在上游拒绝同样字节；当前无生产调用方） |
| 5 | src/agent/harness/capability_catalog.cpp | SEMI | stackLimit-pinned | 本地 readJsonFileBounded 已 pin128+4 MiB+catch，等效 |
| 6 | src/agent/harness/capability_knowledge.cpp | SEMI | stackLimit-pinned | 同 #5 helper |
| 7 | src/agent/harness/capability_relations.cpp | SEMI | stackLimit-pinned | 同 #5 helper |
| 8 | src/agent/spatial_tools/explain_step_tool.cpp | TRUSTED | stackLimit-pinned | 本 PR 新增 pin 128 |
| 9 | src/agent/spatial_tools/mission_tools.cpp | TRUSTED | stackLimit-pinned | 本 PR 新增 pin 128 |
| 10 | src/agent/spatial_tools/temporal_workspace_tools.cpp | UNTRUSTED | migrated-parseBounded | 保留 64 / 8 MiB |
| 11 | src/agent/spatial_tools/vector_inspect_tool.cpp | SEMI | migrated-parseBounded | 128 / 16 MiB（master 无字节上限；超限几何回退为原始 JSON 字符串，工具仍成功） |
| 12 | src/agent_loop/session_journal.cpp | SEMI/UNTRUSTED | stackLimit-pinned | failIfExtra+rejectDupKeys 强于 parseBounded；64 MiB |
| 13 | src/agentbench/case_schema.cpp | SEMI | migrated-parseBounded | 128 / 16 MiB（master 无字节上限；语料 ≤3 KiB/文件） |
| 14 | src/agentbench/fake_agent.cpp | SEMI | migrated-parseBounded | 128 / 16 MiB（master 无字节上限） |
| 15 | src/agentbench/suite.cpp | SEMI | migrated-parseBounded | 128 / 16 MiB（master 无字节上限） |
| 16 | src/agentbench/trace.cpp | SEMI | migrated-parseBounded | 128 / 256 MiB（master 无字节上限；按 100000 步预算推导且步长无界 —— D-013/D-017） |
| 17 | src/app/main_window_workbench.cpp | TRUSTED | stackLimit-pinned | 本 PR 新增 pin 128 |
| 18 | src/app/stac_client.cpp | UNTRUSTED | migrated-parseBounded | 64 / 16 MiB（master 无字节上限；内存中的目录条目） |
| 19 | src/app/teaching/lab_cockpit_dock.cpp | SEMI | migrated-parseBounded | 保留 256 / 16 MiB |
| 20 | src/app/teaching/lab_operator_launch.cpp（站点 ×2） | UNTRUSTED | migrated-parseBounded | 256 / 16 MiB ×2（master 无字节上限；用户可粘贴的算子参数） |
| 21 | src/app/workbench/temporal_workbench_panel.cpp | SEMI | migrated-parseBounded | 64 / 16 MiB（存储的集合描述随集合规模增长；master 无字节上限；source-contract 覆盖） |
| 22 | src/app/workflow/pipeline_editor_dock.cpp | UNTRUSTED | migrated-parseBounded | 保留 256 / 16 MiB（source-contract 覆盖）；`tr("Refused to parse %1: %2")` 诊断文案保留 |
| 23 | src/cli/cli_agent_ops_commands.cpp（站点 ×2） | UNTRUSTED | migrated-parseBounded | parseRefs :48 → 128 / 256 KiB（argv 单参数平台上限 128 KiB）；token-file :85 keep（master 上已 1 MiB+pin128+catch，等效不迁移） |
| 24 | src/contracts/contract_descriptor.cpp | SEMI | migrated-parseBounded | 128 / 256 KiB（参数默认值，schema 级小文档；master 无字节上限）；paramToJson 回退保持 |
| 25 | src/contracts/graph_assembly.cpp | SEMI | migrated-parseBounded | 128 / 4 MiB + readFileBounded（master 无上限；最大数据文件 456 KB） |
| 26 | src/contracts/tool/contract_inventory_main.cpp | SEMI | migrated-parseBounded | 128 / 4 MiB + readFileBounded（master 无上限；契约数据通道，同 graph_assembly） |
| 27 | src/explain/adapters/workflow_projection.cpp | TRUSTED | stackLimit-pinned | 本 PR 新增 pin 128 |
| 28 | src/explain/guidance_store.cpp | SEMI | stackLimit-pinned | master 上已 pin128+catch；`allowComments=true` 即 jsoncpp 默认，与 parseBounded 等价，迁移属纯 churn |
| 29 | src/faultlab/fault_scenario.cpp | UNTRUSTED | stackLimit-pinned | failIfExtra+noComments，4 MiB |
| 30 | src/geospatial/metadata/canonical_metadata.cpp | SEMI | migrated-parseBounded | 128 / 1 MiB（master 无字节上限；当前无生产调用方）；公开 rasterMetadataFromJsonText |
| 31 | src/grader/grader_json.cpp | UNTRUSTED | stackLimit-pinned | failIfExtra+noComments；输入为 Qt 重序列化字节 |
| 32 | src/help/help_content_store.cpp | SEMI | stackLimit-pinned | pin64 已在 master；builder 保留（failIfExtra/rejectDupKeys）+ 本 PR 新增 1 MiB 读取上限（master readAll 无上限；已提交语料 ≤100 KB） |
| 33 | src/help/terminology_provider.cpp | SEMI | stackLimit-pinned | pin64 已在 master；同 #32 + 本 PR 新增 1 MiB 读取上限（语料 86 KB） |
| 34 | src/lab/session_store.cpp | SEMI | migrated-parseBounded | master 无上限；16 MiB 预读尺寸检查（`portable::pathFromUtf8` 打开）+ parseBounded 64；makeStrictReader 删除 |
| 35 | src/lab_pack/lab_pack.cpp | UNTRUSTED | migrated-parseBounded | 128 / 16 MiB（字节重载 master 无上限；文件路径原为 1 MiB / 16 MiB） |
| 36 | src/operators/runtime/python_script_operator.cpp | UNTRUSTED | stackLimit-pinned | 本 PR 新增 pin 128 + try/catch（保留 failIfExtra/rejectDupKeys/noComments + 64 KiB） |
| 37 | src/preflight/capability_mirror.cpp | SEMI | migrated-parseBounded | 1000→128 收紧 + 检查返回值（D-009） |
| 38 | src/processing/framework/output_catalog.cpp | SEMI | migrated-parseBounded | 128 / 16 MiB + readFileBounded（master 无上限；索引随记录数增长）；恢复“never throw”契约 |
| 39 | src/recipes/lab_document.cpp | UNTRUSTED | migrated-parseBounded | 256 / 16 MiB（= master 读取门的 kMaxLabDocumentBytes） |
| 40 | src/recipes/lab_source.cpp | SEMI | migrated-parseBounded | 保留 256 / 16 MiB（读取路径已有 readCapped） |
| 41 | src/recipes/provider_interfaces.cpp | SEMI | migrated-parseBounded | 保留 256 / 16 MiB |
| 42 | src/recipes/scientific_recipe.cpp | SEMI | migrated-parseBounded | 256 / 16 MiB（= recipe_registry 读取门的 kMaxRecipeBytes） |
| 43 | src/runtime/worker/worker_protocol.h | UNTRUSTED | migrated-parseBounded | 128 / 32 MiB（kMaxFrameBytes，仓库帧硬上限；master 无字节上限；上游行读上限缺口另行记录） |
| 44 | src/scientific_state/asset_state_json.cpp | UNTRUSTED | migrated-parseBounded | 128 / 16 MiB（master 无字节上限；状态文档随资产数量增长） |
| 45 | src/scientific_state/model_sidecar.cpp | SEMI | migrated-parseBounded | 128 / 4 MiB（4096 类别条目预算之上；master 无字节上限）；裸 new/delete 顺带清理 |
| 46 | src/scientific_state/model_sidecar.h | — | no-change | 仅注释提及（约定说明块），非解析站点 |
| 47 | src/sdk/exprs/ipc_envelope.cpp | UNTRUSTED | migrated-parseBounded | 128 / 无字节上限（成帧层按协商配额在读写两侧设界；E6002 typed 错误） |
| 48 | src/sdk/exprs/plugin_discovery.cpp | UNTRUSTED | migrated-parseBounded | 128 / 1 MiB；炸弹缓存等同空缓存忽略 |
| 49 | src/sdk/exprs/plugin_manifest.cpp | UNTRUSTED | stackLimit-pinned | master 上已 pin128+catch；`allowComments=true` 即 jsoncpp 默认，与 parseBounded 等价（注释仅不收集，src 内无 `getComment` 使用者） |
| 50 | src/sdk/exprs/plugin_package.cpp | SEMI/UNTRUSTED | migrated-parseBounded | 保留 16 / 1 MiB（source-contract 覆盖） |
| 51 | src/sdk/exprs/plugin_snapshot.cpp | SEMI | migrated-parseBounded | 32 / 64 KiB（master 无上限，扁平标记文档）；预读尺寸检查（`portable::pathFromUtf8` 打开） |
| 52 | src/teaching/lab_completion_ledger.cpp | SEMI | stackLimit-pinned | failIfExtra，32 MiB sidecar 上限 |
| 53 | src/teaching/lab_draft_store.cpp | SEMI | stackLimit-pinned | failIfExtra，调用方上限 |
| 54 | src/teaching/lab_session_state.cpp | SEMI | stackLimit-pinned | failIfExtra |
| 55 | src/teaching/verdict_stamp.cpp | SEMI/UNTRUSTED | stackLimit-pinned | failIfExtra |
| 56 | src/verify/verify_pack.cpp | SEMI/UNTRUSTED | stackLimit-pinned | ClassicNumericLocale pin + allowComments=false 不可复制；已 pin128+catch |
| 57 | src/verify/verify_types.cpp | SEMI/UNTRUSTED | stackLimit-pinned | 同 #56 locale 纪律 |
| 58 | src/verify_adapters/bounded_io.cpp | SEMI | stackLimit-pinned | 本地有界解析示范站点；上游 readFileBounded 已封顶 |
| 59 | src/workflow/ir2_registry_node_executor.cpp | TRUSTED | stackLimit-pinned | pin 1024 有书面依据（对齐 Qt 解析深度上限）+ catch + fail-closed |
| 60 | src/workflow/workflow_checkpoint.cpp | UNTRUSTED | stackLimit-pinned | pin 128 + catch + kMaxCheckpointDocumentBytes —— master 上已完整设防 |

（60 个文件行覆盖 62 个构造点：lab_operator_launch.cpp 与 cli_agent_ops_commands.cpp 各含双站点。表中“master 无字节上限”表示该上限为本 PR 新增，理由见 D-011。）

## 字节上限等价性（D-011 / D-017）

迁移站点新增的字节上限逐条与 master 代码对照（对抗评审第三轮，39 个站点）：12 个与 master 相同、26 个比 master 更严、0 个更松。其中 3 个会拒绝 master 明确接受的输入，已修正并加回归锁定：

- `ipc_envelope.cpp` 的解码器不再设字节上限——成帧层已按协商配额在读写两侧设界。此前的 1 MiB 上限会拒绝 `test_plugin_host_process`「protocol 1.2 directional caps」在 4 MiB 配额下发送的约 1 MiB 合法响应（由 gate 4 家族之外的消费者回归发现，非本 PR 验收所要求的范围）。
- `lab_document.cpp`、`scientific_recipe.cpp` 的解析上限与各自读取门的 16 MiB 对齐（此前 1 MiB，使读取门与解析门自相矛盾）。

采用的规则：上游已有边界的不重复设限；master 有上限的原样保留；master 无上限且输入随数据增长的取 16 MiB 参数级（契约数据通道 4 MiB）；预算化文档按预算推导（agentbench trace 256 MiB）；无成帧边界的线路输入取仓库帧硬上限（worker 帧 32 MiB）。逐站点表（master 上限 / 本 PR 上限 / 来源）见 `.planning/foundation-jsonio-defense-in-depth-202612/DECISIONS.md` D-011。

## 超出本 track 范围、逐条记录在案

- 33 个 `CharReaderBuilder` 文件由在途 PR 持有（#2863 #2864 #2866 #2867 #2868 #2869 #2870 #2871），本 track 未触碰；合并后复查清单见 [docs/development/json-io-boundaries.md](../../docs/development/json-io-boundaries.md)，扫描器 `--exclude-owned-by-open-prs` 单独计数。
- `src/processing/framework/run_record_store.cpp` 的 3 处弃用 `Json::Reader`：#2863 所有，合并后迁 `parseBounded`。
- `src/runtime/worker/worker_process_io.h` 无显式行长上限（worker 传输层所有，非解析器问题）。

## 测试与证据

- 新增 16 个 `tests/test_<module>_jsonio_sites.cpp`，`QT_QPA_PLATFORM=offscreen ctest -R '_jsonio_sites' -j1` → **100% tests passed out of 77**。每个迁移站点配 corpus 等价/往返 + 深度炸弹类型化拒绝两用例；不可达 seam（对话框/安装流）用 source-contract 覆盖（D-014）；每个调整过的字节上限配一条“明显大于早期上限的合法文档必须通过”的回归锁定用例（D-017）。
- gate 4 家族回归 `ctest -R 'agent|harness|agentbench|recipes|teaching|lab|verify|sdk|workflow|contracts|grader|scientific_state|explain' -j1`（最终代码树，1725 用例）：98% 通过，36 个未通过。**逐条以相同调用方式在近乎 master 的构建上对照，全部为既有失败/环境问题，与本 PR 无关**（缺 `.onnx` 制品、文档与配方内容漂移、主机 Python 环境 `SRE module mismatch`、测试注册债务、automoc 接线等）；对照方法与逐用例表见 `EVIDENCE.md`。
- 额外的消费者回归（家族之外、直接链接本 PR 所改代码的 505 个用例；非验收所要求）：96% 通过，20 个未通过，同样全部定性为既有。正是这一轮发现了 `ipc_envelope` 的 1 MiB 上限回归并促成上一节的修正。
- 评审（基线审计 / 对抗三轮 / 规范 / 字节上限等价性审计 + 收尾核验）记录于 `REVIEW_LOG.md`：P0 = 0；P1 共 8 条，全部修复并经测试与复审验证。
- 规范文档：`docs/development/json-io-boundaries.md`（信任级定义、字节上限规则、新增站点流程、扫描器用法、33 文件复查清单）。
