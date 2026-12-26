# BASELINE — foundation-derived-data-resync-202612

基线抓取时间：2026-12-26（本 track 启动时）。

## 1. 上游状态复核（Phase 0 step 1–3）

| 项 | 值 | 证据 |
| --- | --- | --- |
| `origin/master` SHA（启动时） | `33dbcba45762ec9bece2c8a965f6bf9fa2946757` | `git rev-parse origin/master` |
| `git log --oneline 33dbcba45..origin/master` | 空（无新提交） | 本地输出 |
| `gh auth status` | 已登录 `WindWang2`（keyring） | `gh auth status` exit 0 |
| 开放 PR | **0**（空数组） | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]` |
| 开放 issue | 10（基线口径，含 7 个 P2/P3 汇总清单） | 基线陈述；本 track 不依赖 issue 状态推进 |
| worktree | `../exp-rs-foundation-derived-data-resync-202612` @ `33dbcba457` | `git worktree list` |

结论：基线与 GOAL 抓取时一致，无重叠开放 PR，无 Mission ≥50% 覆盖风险，无需让位。

## 2. 表 2 — #2875 不可本机处置表（18 条全文抄录）

来源：`.planning/foundation-fast-suite-green-202612b/PR_BODY.md` 表 2（#2875）。
本 track 范围：第 1–3、5–18 条（`out-of-write-scope`）；第 4 条 `deferred-qgis-vendored`（src/gui 只读区 double free）**不属于本 track**。

| # | 基线用例 | 类别 | 复现命令 | 理由 / 再生成指引 | 本 track 归属 |
| --- | --- | --- | --- | --- | --- |
| 1 | `Committed artifacts are drift-free vs a fresh compile` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Committed artifacts are drift-free vs a fresh compile$' -j1` | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ | WP-B 科学配方 |
| 2 | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Committed reference pages match regeneration byte-for-byte \(zero-diff\)$' -j1` | docs/generated/help regeneration | WP-B 帮助页 |
| 3 | `Contract snapshot is fresh (byte-compare against live graph)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Contract snapshot is fresh \(byte-compare against live graph\)$' -j1` | generated contract snapshot under data/ — verify | WP-B 契约快照 |
| 4 | `Full shell: work panels share control sizing and toolbox actions follow selection` | deferred-qgis-vendored | `QT_QPA_PLATFORM=offscreen ctest -R '^Full shell: work panels share control sizing and toolbox actions follow selection$' -j1` | src/gui/processing/qgsprocessingalgorithmdialogbase.cpp:468 moveShortHelpToTab double free（sweep 6f82436040 引入）；修复建议 QPointer 或 delete 前移 | **不在本 track**（src/gui 只读） |
| 5 | `Generated lab documentation is in sync (zero diff)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Generated lab documentation is in sync \(zero diff\)$' -j1` | docs/labs regeneration | WP-B 实验室文档 |
| 6 | `Help ↔ registry: no phantom and no uncovered commands (#869 class)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Help ↔ registry: no phantom and no uncovered commands \(#869 class\)$' -j1` | help registry data — verify | WP-B 帮助页 |
| 7 | `QSS Empty State and Widget Contrast Analysis` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^QSS Empty State and Widget Contrast Analysis$' -j1` | resources/*.qss (theme) — verify | Phase 0 复现后定性（写范围无 resources/**） |
| 8 | `Shell command ids all have help knowledge` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Shell command ids all have help knowledge$' -j1` | command.layer.relocate missing from data/help/commands.json | WP-B 帮助页 |
| 9 | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Shipped algorithm_meta sidecars agree with the registry descriptors \(#707, #729\)$' -j1` | data/processing/algorithm_meta/*.json regeneration | WP-B 能力元数据 |
| 10 | `Spatial Scientist Benchmark suite` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^Spatial Scientist Benchmark suite$' -j1` | data/benchmarks/spatial_scientist_tasks.json wf-001..008 carry "host": "TaskPanel" (string); #2314 typed host validation rejects it — fix is a data edit | WP-C host 字段 |
| 11 | `committed contract graph snapshot mirrors the live surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^committed contract graph snapshot mirrors the live surface$' -j1` | data/contracts snapshot | WP-B 契约快照 |
| 12 | `committed snapshots equal the fresh generation byte-for-byte` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^committed snapshots equal the fresh generation byte-for-byte$' -j1` | data/ snapshot (command layer.relocate node) | WP-B 契约快照/帮助 |
| 13 | `teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^teaching_foundation_e2e: E2E: shipped labs compile, validate and match the committed artifacts$' -j1` | data/agent/scientific_recipes/*.json carry pre-1c68d9ab11 intents; regeneration writes data/ | WP-B 科学配方 |
| 14 | `test_catch_forwarding` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_catch_forwarding$' -j1` | cmake/SicnuCatchAddTests.cmake discovery probe registers failure-cmake_DISCOVERY_FAILED | WP-C discovery probe |
| 15 | `test_i18n_string_audit` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_i18n_string_audit$' -j1` | hard_en=1: agent_copilot_dock_widget.cpp:688 findChild(..., QStringLiteral("outputsFilterEdit")) 是对象名查找被计为硬编码英文（9d5bc3be8e 引入）；修复 = 扫描器白名单或改写调用点 | WP-C i18n 审计 |
| 16 | `test_xui02_theme_scaling_bypass` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^test_xui02_theme_scaling_bypass$' -j1` | rs_classify_flowchart_widget.cpp stylesheet_font 5 → 0 债务已还清，tools/X-UI-02/baseline.json 未同提交更新 | WP-C X-UI-02 基线 |
| 17 | `the documented CLI command table matches the implemented surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^the documented CLI command table matches the implemented surface$' -j1` | docs — verify | WP-B 帮助/CLI 文档表 |
| 18 | `the mission family is wired into every surface` | out-of-write-scope | `QT_QPA_PLATFORM=offscreen ctest -R '^the mission family is wired into every surface$' -j1` | pi/exp-rs-spatial.ts tool-domain list lacks mission | WP-C Pi mission |

## 3. 表 4 第 3–13 条（本 track 范围内）全文抄录

来源：`.planning/foundation-fast-suite-green-202612b/PR_BODY.md` 表 4（#2875）。

| # | 级别 | 发现 | 位置 | 建议（PR 正文） |
| --- | --- | --- | --- | --- |
| 3 | P1 | `data/agent/scientific_recipes/*.json` 仍是 pre-`1c68d9ab11` 的 intent（`test_recipe_equivalence`、`test_teaching_foundation_e2e` 漂移） | `data/agent/scientific_recipes/` | 用 recipe 编译器重新导出并提交（与 `tests/data/scientific_recipes/reference/*` 同契约，D-017） |
| 4 | P1 | `data/processing/algorithm_meta/*.json` 与 registry 描述符漂移（#707/#729） | `data/processing/algorithm_meta/` | `sicnu_geo_rs_cli --export-catalog data/processing/algorithm_meta` |
| 5 | P2 | 契约快照漂移（`contract_graph.snap.json` / `determinism_census.snap.json` / contract inventory） | `data/contracts/` | `contract_inventory --source-root <repo> --out data/contracts/…`、`--census-out …`（`test_contract_platform_9`/`test_snapshot_gate_r4` 的 FAIL 文本给出精确命令） |
| 6 | P2 | `data/help/commands.json` 缺 `command.layer.relocate`；CLI 文档表 / help registry 与实现漂移 | `data/help/`、`docs/` | 重新生成 help 数据与参考页 |
| 7 | P2 | `docs/labs/*.md` 再生成漂移；`docs/generated/help` 参考页漂移 | `docs/` | `scripts/gen_lab_docs.py` / help 参考页生成器 |
| 8 | P2 | `data/benchmarks/spatial_scientist_tasks.json` 的 wf-001..008 `"host": "TaskPanel"` 是字符串，#2314 的 typed host 校验拒绝 | `data/benchmarks/` | 改数据为 typed host 词表值 |
| 9 | P2 | `pi/exp-rs-spatial.ts` 的 tool-domain 列表缺 `mission` | `pi/` | 在 Pi 适配器补 `mission` |
| 10 | P3 | `test_i18n_string_audit` `hard_en=1` 误报：`findChild(..., QStringLiteral("outputsFilterEdit"))` 是对象名查找 | `scripts/audit_i18n_strings.py` + `src/agent/agent_copilot_dock_widget.cpp:688`（#2870） | 扫描器识别对象名查找，或改名 |
| 11 | P3 | `test_xui02_theme_scaling_bypass`：`rs_classify_flowchart_widget.cpp` stylesheet_font 5→0 已还债，`tools/X-UI-02/baseline.json` 未同提交更新 | `tools/` | 与 widget 改动同提交更新基线 |
| 12 | P3 | `test_catch_forwarding`：`cmake/SicnuCatchAddTests.cmake` 的 discovery probe 注册了 `failure-cmake_DISCOVERY_FAILED` | `cmake/SicnuCatchAddTests.cmake` | 修 probe 或一致地注册失败条目 |
| 13 | P3 | QSS Empty State and Widget Contrast Analysis | `resources/*.qss` | 复核主题对比度 |

**PR 正文给出的命令行标志警示**：`--export-catalog`、`--census-out`、`--source-root` 在 `src/cli` 中未按字面检索到（GOAL 已复核 0 命中）。真实入口必须从各测试失败输出与生成器源码核实 —— 见 §5 生成器入口表（WP-A 定稿）。

## 4. 科学配方数据日期佐证

`git log -1 --format='%h %ad' --date=short origin/master -- data/agent/scientific_recipes/` → `0deafe2b8 2026-12-16`；配方 JSON 15 个。

## 5. 生成器入口表（WP-A：只读子代理 #1 盘点 × 主代理源码复核；本机复现后定稿）

> PR 正文警示复核结果：`--export-catalog` / `--source-root` / `--census-out` 实际**存在**（子代理在 `src/cli/main_cli.cpp:246-253`、`src/contracts/tool/contract_inventory_main.cpp:155-168` 的 argv 解析中逐一核实）；不存在的是文档引用的 `sicnu_recipe_compile` / `recipe_compile_main.cpp`（全树无此文件）——科学配方无 CLI 导出器，再生成 = 进程内调用编译器 + 确定性序列化器（与测试同路径）。

| 类别 | 源 | 生成器（文件） | 再生成命令 | 输出 | 新鲜度测试（测试文件） |
| --- | --- | --- | --- | --- | --- |
| 科学配方（15 个 JSON） | `data/labs/*.lab.json` + `lab-registry.json`（`loadLabDirectory`）+ sidecar 目录（`data/processing/algorithm_meta` + `data/agent/capabilities`） | `compileLabToRecipe`（`src/recipes/recipe_compiler.*`）+ 确定性序列化 `serializeRecipe`（`src/recipes/scientific_recipe.cpp:25`） | 无 CLI；需复刻测试路径的进程内再生成（drift gate 本身即 `REQUIRE(committed == serializeRecipe(compileLabToRecipe(lab, ops)))`，tests/test_recipe_equivalence.cpp:153-178、test_teaching_foundation_e2e.cpp:202） | `data/agent/scientific_recipes/lab.<id>.json` | `Committed artifacts are drift-free vs a fresh compile`（test_recipe_equivalence）；`teaching_foundation_e2e: E2E: shipped labs…`（test_teaching_foundation_e2e，lab01 字节门禁） |
| 算法能力元数据（267 = 59 顶层 + 158 capability/ + 50 toolbox/ 手工） | 顶层：`AtomicAlgorithmRegistry::listDescriptors()`；capability/：rs: 描述符 + 人工 enrichment | 顶层：`AlgorithmMetaStore::exportCatalog`；capability/：`scripts/capability_knowledge_tool.cpp`（`gen-meta <repo-root>`）+ `python3 scripts/capability_enrichment.py` | `sicnu_geo_rs_cli --export-catalog data/processing/algorithm_meta`（main_cli.cpp:246-253、handler :404-446）；capability/：`capability_knowledge_tool gen-meta <repo-root>` + enrichment.py | 顶层 59 个 + `README.md`（不生成）；capability/rs-*.json + capability_relations.json | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)`（test_algorithm_meta_drift，恰好 59 文件、字节对比）；`D8 drift/coverage/knowledge mirror`（test_capability_knowledge） |
| 契约快照 | 全源码树契约图（census 输入含 `data/contracts/contract_exemptions.json`） | `contract_inventory`（`src/contracts/tool/contract_inventory_main.cpp`；目标在 src/contracts/CMakeLists.txt:57-58） | 图：`contract_inventory --source-root <repo> --out data/contracts/contract_graph.snap.json`；census：`… --census-out data/contracts/determinism_census.snap.json`；校验：`… --check <snap>` | `data/contracts/contract_graph.snap.json`、`determinism_census.snap.json`（目录就这 3 个文件，graph snap 即契约清单，contract_exemptions.json 为手工输入） | `Contract snapshot is fresh (byte-compare against live graph)`（test_contract_platform_9）；`committed snapshots equal the fresh generation byte-for-byte`（test_snapshot_gate_r4）；`committed census snapshot byte-matches a fresh generation`（test_contract_census_11）；`committed contract graph snapshot mirrors the live surface`（test_contract_cross_surface_11）；`the committed contract snapshot parses…`（test_snapshot_drift_12） |
| 帮助数据 + 参考页 | `data/help/commands.json` 为**手工知识**（非生成物），与命令注册表（`src/app/workbench/command_defs.cpp`）交叉门禁；参考页由 `HelpMarkdownWriter` 生成 | 参考页生成：`test_help_coverage` 测试二进制的 opt-in 写模式（`SICNU_REGEN_HELP_DOCS=1`，tests/test_help_coverage.cpp:348-369，普通运行绝不写仓库）；无 CLI 子命令 | 页面：`SICNU_REGEN_HELP_DOCS=1 ctest -R test_help_coverage`（或直接跑该二进制带 env）；缺条目补 `data/help/commands.json` 的 `command.layer.relocate`（#2703，`src/app/workbench/command_defs.cpp:166` 已注册、JSON 无条目、允许清单为空） | `docs/generated/help/{commands,operators,parameters,diagnostics,index}.md`；CLI 文档表 = `docs/headless/README.md`（手工，`documentedCommands()` 解析，test_cli_command_surface.cpp:128-131） | `Help ↔ registry: no phantom and no uncovered commands (#869 class)`（test_command_contract_9，允许清单为空）；`Shell command ids all have help knowledge`（test_help_coverage）；`Committed reference pages match regeneration byte-for-byte (zero-diff)`（test_help_coverage）；`the documented CLI command table matches the implemented surface`（test_cli_command_surface） |
| 实验室文档 | `data/labs/*.lab.json`（LABS_DIR） | `scripts/gen_lab_docs.py`（仅 `--check` 一个 flag；手工白名单 HAND_WRITTEN 不覆盖不告警） | 再生成：`python3 scripts/gen_lab_docs.py`；门禁：`python3 scripts/gen_lab_docs.py --check`（exit 1 + unified diff + 未跟踪文档检查） | `docs/labs/README.md` + `docs/labs/<lab_id>.md` | `Generated lab documentation is in sync (zero diff)`（test_labspec.cpp:181，测试以 cwd=data/labs 调 `--check`） |

### 零散数据债盘点（WP-C）

| 项 | 根因（已核实） | 修复 | 合法值 / 关键代码 |
| --- | --- | --- | --- |
| host 字段 | `workflowDefinitionFromJson` 拒绝非整数 host（src/workflow/workflow_definition.cpp:117-123 `"Invalid host kind: not an integer"`） | wf-001..008 `"host": "TaskPanel"` → typed 整数 | `enum class HostKind { TaskPanel, Workspace }`（src/workflow/workflow_types.h:13）；序列化 `static_cast<int>` → **合法值 `0`=TaskPanel、`1`=Workspace**；owner：test_spatial_scientist_benchmark.cpp:468 |
| Pi mission | 本分支 `pi/exp-rs-spatial.ts:128` 的 `EXP_RS_TOOL_CATEGORIES` **已含 mission**；`src/agent/tool_catalog/surface_registry.cpp:82` 允许 `mission:`。剩余缺口待复现定位（候选：`src/agent/harness/tool_taxonomy.cpp` kDomains 12 域无 mission） | 待复现后定；GOAL 预设的"桥接补 mission"可能已被前序 PR 完成 | kDomains：data, raster, processing, workflow, model, map, project, result, provenance, context, harness, other；owner：test_mission_surface_parity.cpp:175-186 |
| i18n 误报 | 扫描器按 `;{}` 切语句，`if (QLineEdit *filter = m_resultsPanel->findChild<>(QStringLiteral("outputsFilterEdit"))) filter->setText(...)` 是一条语句；`USER_VISIBLE_RE` 匹配 setText → 字面量被计 hard_en（scripts/audit_i18n_strings.py:53-55,115-134,175-195,261-263） | 二选一（GOAL）：(a) 扫描器识别对象名查找豁免；(b) 改 C++ 调用点拆语句。倾向 (a)（修根因，见 DECISIONS D-6） | 基线 tests/fixtures/i18n_string_baseline.json:43 该文件 cap=0；注册带 `--selftest` |
| X-UI-02 基线 | `rs_classify_flowchart_widget.cpp` stylesheet_font 5→0 已还债，基线未同提交更新 | `tools/X-UI-02/baseline.json` 该文件 `"stylesheet_font": 5` → `0` | 计数必须精确相等（tools/X-UI-02/check_theme_scaling_bypass.py:63-65） |
| Catch2 discovery probe | `<exe> --list-tests` 失败 → 注册占位 `<exe>_DISCOVERY_FAILED`（设计如此，cmake/SicnuCatchAddTests.cmake:60-78,96-106）；套件里存在该占位说明**某个真实测试二进制 discovery 失败** | 待复现：找出是哪个二进制、为何失败；test_catch_forwarding 本身是对机制的断言 | test_catch_forwarding 断言参数转发不变 + 失败路径注册带属性的占位（tests/cmake/test_catch_forwarding.cmake） |

## 6. 本机复现记录（Phase 0 step 7）

构建依赖条目的 ctest 级复现按"先复现失败 → 再生成 → 复验"推进；脚本级条目直接复现已完成（详见 EVIDENCE.md Phase 0 节）。本节持续追加。

| 条目（表 2 #） | 复现方式 | 复现结果 | 处置 |
| --- | --- | --- | --- |
| #5 实验室文档 | `python3 scripts/gen_lab_docs.py --check`（与测试同调用） | exit 1，2 文档漂移（lab13/lab14：源已改具体产物路径） | 再生成 → exit 0（EVIDENCE 记录，ctest 确认待构建） |
| #16 X-UI-02 基线 | `python3 tools/X-UI-02/check_theme_scaling_bypass.py` | exit 1，`stylesheet_font shrank 5 -> 0 — debt repaid` | 基线 5→0 → exit 0（ctest 确认待构建） |
| #15 i18n 审计 | `python3 scripts/audit_i18n_strings.py --files … --gate … --selftest` | exit 1，`hard_en=1` + `tr_zh_source=1`（后者为基线后新回归） | 扫描器豁免（TDD）+ vault 文案改英文源串 → exit 0（ctest 确认待构建） |
| #10 host 字段 | `grep -c '"host": "TaskPanel"'` | 8（全部为字符串） | → typed 整数 0 ×8；JSON 校验通过（ctest 确认待构建） |
| #18 mission 平价 | 源码核查 | `.ts` 已含 mission；用例已改名，gate 正则仍匹配 | 预期免修（ctest 确认待构建） |
| #14 test_catch_forwarding | `cmake -DWRAPPER=… -P tests/cmake/test_catch_forwarding.cmake` | **失败**：`failure_tests.cmake:2 Parse error ";set_tests_properties"` —— wrapper 用多参数 set() 拼片段混入 `;`（生成器缺陷） | 修 wrapper（set→string(CONCAT)）→ 独立复跑 exit 0；**ctest Test #1725 Passed 0.02s（1/1）** |
| #1/#13 科学配方 | 再生成程序 `--check` 模式（镜像 drift gate 的进程内字节对比，复刻 tests/test_recipe_equivalence.cpp 路径） | **exit 1：15/15 drifted**（committed vs fresh 字节数全列表） | 再生成 15 个 → --check exit 0；连续两次再生成 md5 逐字节一致 |
| #9 能力元数据 / #3/#11/#12 契约快照 / #2/#6/#8/#17 帮助面 | 构建完成后 gate-1 正则首跑（`gate1_run1.log`）：**exit 8，5 failed / 9** —— #298 `agree with the registry`（8 个 `reproducibility:` 条目，提示 `sicnu_geo_rs_cli --export-catalog`）、#825 `snapshot is fresh`（`588 == 589`）、#913 `reference pages match regeneration`、#1076 `mirrors the live surface`、#1086 `equal the fresh generation`（`differences: 3 (+3 -0 ~0)`：`+ command layer.relocate`、`+ edge command_help layer.relocate -> command.layer.relocate`、`+ help_topic command.layer.relocate`） | 逐类再生成（命令与退出码见 EVIDENCE WP-B 表）；最终 gate 1 **9/9 passed** |

### 复现后的根因归类（对 #2875 归类的更正，详见 DECISIONS D-12）

| 表 2 # | #2875 的归类 | 本机核实 |
| --- | --- | --- |
| 1, 13 | 配方漂移 | ✓ 15/15 漂移，再生成修复 |
| 2 | 参考页漂移 | ✓ 再生成修复（含他 track 积累的 35 个新主题） |
| 3, 12 | 契约快照漂移 | ✓ +3 节点/边，再生成修复 |
| 5 | 实验室文档漂移 | ✓ 2 文档，再生成修复 |
| 6, 8 | 缺帮助条目 | ✓ 恰缺 `command.layer.relocate`，作者化修复 |
| 9 | 能力元数据漂移 | ✓ 顶层 8 + capability/ 5，再生成修复（入口问题见 D-10） |
| 10 | host 字符串 | ✓ 8 处 → typed 0 |
| 11 | 契约快照漂移 | ✗ **不是数据漂移**：测试的六元期望清单过时（D-11） |
| 14 | discovery probe | ✓ 实为片段生成器缺陷（多参数 `set()` 混入 `;`） |
| 15 | i18n 误报 | ✓ 且另有一条基线后新回归 `tr_zh_source`（D-7） |
| 16 | X-UI-02 基线 | ✓ 5 → 0 |
| 17 | docs — verify | ✗ **本已一致**（静态 23=23，ctest Passed），未改动 |
| 18 | Pi 缺 mission | ✗ **桥接已含 mission**（ctest Passed），未改动 `pi/**` |
| 7 | QSS — verify | ✗ **非派生数据**：深色 QSS 令牌头格式 vs 测试解析器（写范围外，未修） |

## 7. 构建记录

- configure：`cmake --preset linux-dev`（GOAL 写的 `build-dev` preset 不存在，实际开发 preset 为 `linux-dev`，CMakePresets.json 三处一致）——见 DECISIONS.md D-1。
- 第 1 次 configure：**exit 1** —— Catch2 FetchContent `git clone` 连续两次 TLS 失败（`unexpected eof while reading`，GitHub 连接抖动）后 ninja 中止；pybind11 同步骤已成功填充，证明网络可用但抖动。残留 `catch2-src/catch2-subbuild` 已清理后原命令重试（第 2 次）。
- 第 2 次 configure：**exit 0**（`Generating done`）。GOAL 写的 `build-dev` preset 不存在，实际为 `linux-dev`。
- 定向构建：#1 exit 1（GCC ICE，瞬时）→ #2 exit 0（19 个门禁目标）→ #3 exit 0（13 个波及面目标）→ #4 exit 0（1 个目标重建）。峰值 load 8.56 / mem 25%，未触发降级。
