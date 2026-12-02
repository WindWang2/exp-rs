# feat: Data Doctor 面板、MCP 配方 prompts、运行时可观测面板、STAC COG 校验与 sidecar 全覆盖

Track 02 (`zcode/feature-platform-capabilities-202612`), baseline
`origin/master` = `c728cf9a`. Local evidence only — no CI was triggered,
waited on, or cited (goal `ci=none`). Planning artifacts:
`.planning/feature-platform-capabilities-202612/` (GOAL/BASELINE/PLAN/
DECISIONS/EVIDENCE/REVIEW_LOG/CAPABILITY_MATRIX).

## 五个工作包（内核已有、产品面补齐；不新建执行路径）

| WP | 交付 | 关键文件 | 本地证据 |
| --- | --- | --- | --- |
| A | Data Doctor 面板 | `src/geospatial/doctor/data_doctor_batch.*`（新增 Qt-free `runBatch`：路径感知取消 + 相位边界 30 s 预算）、`src/app/dialogs/data_doctor_dialog.*`、`DataDoctorDock` 注册 | `ctest -R "test_data_doctor" -j1`（offscreen）9/9 passed |
| B | MCP 配方 prompts | `recipe_catalog` 只读投影（`promptSummaries`/`promptDocument`）、`mcp_server` prompts/list+get（分页 ≤100、-32602/-32000、64 KiB 上限、凭据 redaction）、initialize 广播 prompts 能力、Pi 桥接 `exprs_list_prompts`/`exprs_get_prompt` | `ctest -R test_mcp_prompts -j1` 5/5 passed；`node --test "pi/test/*.test.mjs"` 93 tests / 0 fail, exit 0 |
| C | 运行时可观测面板 | `runtime_observability_dialog.*`（GPU / 会话池 / agent.run.metrics / 故障登记 四分区，只读，1000 ms 轮询隐藏即停）、`fault_registry` 新增只读快照 `armedFaults()` | `ctest -R test_runtime_observability_dialog -j1` 4/4 passed；面板源码无写操作扫描 = 0（作为套内用例断言） |
| D | STAC COG 校验 | `src/geospatial/cog/cog_remote.*`（ADR 0139：typed probe + `/vsicurl/` 结构校验）、STAC 浏览器徽标列（`pass/fail/checking/not-applicable/unreachable`）、本地 HTTP 夹具 | `ctest -R test_stac_cog_validation -j1` 7/7 passed（五种徽标状态各 ≥1 断言 + ranged 字节计数） |
| E | sidecar 全覆盖 | `data/processing/algorithm_meta/toolbox/` 50 个 sidecar（分母 = toolbox_manifest 类目 ∪ handcrafted）、`scripts/algorithm_meta/{coverage,validate}.py`、`tests/processing/test_algorithm_meta_coverage.cpp` | `coverage.py --json` → `"missing": []`；`validate.py --require-handcrafted` → 0；`ctest -R test_algorithm_meta_coverage -j1` 4/4 passed |

共用：双语（zh_CN 目录按 `sicnu_i18n_update` 同款 lupdate 刷新 + 翻译齐备）、
设计令牌只用 `SicnuUi::Tokens`、`docs/agent/mcp-prompts.md`、
`docs/processing/algorithm-meta.md`、`docs/ui-architecture.md` Part VII、
CHANGELOG。本地门禁与证据逐条见 `EVIDENCE.md`（每条能力声明对应本地命令 + 退出码）。

## 设计要点（不可判定处均按 Autonomy defaults 取默认并记录 DECISIONS.md）

- D-001 GOAL 引用的 review/swarm-full-2026-11-10/FINAL_REPORT.md 在仓库不存在 → 记 UNDETERMINED，按 GOAL 自述的两条原则执行（投影 API 不复刻 harness 初始化顺序；UI 不重复补偿上游 STAC parser）。
- D-002 开放 PR 重叠：#2242/#2247 改 rs-temporal sidecar → WP E 不改任何既有 sidecar（只新增 toolbox/）；#2245 同文件（src/app/CMakeLists.txt、tests/CMakeLists.txt）为纯追加行，rebase 时按 runbook 第 4 步处理。无 PR 覆盖 ≥50% Mission → 不触发停止条件。
- D-007 prompts/get 渲染 = 结构化投影 + 参数逐字回显（不解析数据集 → 天然不含本机路径）；D-008 新 sidecar 落 `toolbox/` 子目录（顶层被 drift 测试按字节级钉死；capability/ 先例）。drift 测试未改动、保持绿色。

## 未完成工作包

（本节按 GOAL Completion gate 第 7 条要求保留；全部五个工作包完成后此处为空——以最终测试运行为准，见 EVIDENCE.md Phase 6/7 记录。）

## Review

两份独立只读子代理审查（对抗审查 P0=0 P1=2 P2=3 P3=7；Standards 审查
P0=0 P1=1 P2=3 P3=5）+ 主代理对每条 P0/P1/P2 的逐行核验与门禁复跑，
全部逐条记录在 `.planning/feature-platform-capabilities-202612/REVIEW_LOG.md`；
终态 P0/P1 = 0（P1×3 全部以代码修复闭环），P2/P3 fixed or justified。

Do not merge. Created per the track runbook (push at step 7, PR at step 8).
