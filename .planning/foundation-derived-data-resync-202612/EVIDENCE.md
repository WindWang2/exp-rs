# EVIDENCE — foundation-derived-data-resync-202612

证据政策：每条能力声明映射到 本机命令 + 退出码，或显式标注 not-executed。不读取任何 CI 运行结果。

## Phase 0

### 上游复核

- `git fetch origin --prune` → OK。
- `git rev-parse origin/master` → `33dbcba45762ec9bece2c8a965f6bf9fa2946757`；`git log --oneline 33dbcba45..origin/master` → 空。
- `gh auth status` → exit 0，账号 WindWang2（keyring）。
- `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` → `[]`（开放 PR 为 0）。未读取任何 workflow 运行/检查状态。

### 构建

- configure 第 1 次：`cmake --preset linux-dev` → **exit 1**（Catch2 FetchContent TLS 抖动：`TLS connect error: error:0A000126:SSL routines::unexpected eof while reading` ×2 → `ninja: build stopped: interrupted by user`；`pybind11` 同机制填充成功）。失败原文见 `/tmp/rs_resync_configure.log`（摘要已录 BASELINE.md §7）。
- configure 第 2 次（清理残留 catch2-src/subbuild 后原命令重试）：**exit 0**（`Generating done`；`build.ninja` 就绪）。GOAL 写的 `build-dev` preset 不存在，实际用 `linux-dev`（D-1）。
- 定向构建 #1（`-j2`，19 个有效目标；`test_catch_forwarding` 不是 ninja 目标已从列表移除）：`cmake --build --preset linux-dev --target sicnu_geo_rs_cli contract_inventory capability_knowledge_tool test_recipe_equivalence test_teaching_foundation_e2e test_algorithm_meta_drift test_capability_knowledge test_contract_platform_9 test_snapshot_gate_r4 test_contract_census_11 test_contract_cross_surface_11 test_snapshot_drift_12 test_help_coverage test_command_contract_9 test_cli_command_surface test_labspec test_mission_surface_parity test_spatial_scientist_benchmark test_m3_adversarial_challenge -- -j2` → **exit 1**，于 03:41 在步骤 3164/3904 停止：`src/gui/…/qgsprocessingmeshdatasetwidget.cpp.o` 编译时 **GCC internal compiler error（段错误）**，崩溃点在编译器垃圾回收器 `gt_ggc_mx_lang_tree_node`（实例化 `Q_DECLARE_METATYPE(QgsFeatureList)` 时）。`dmesg`/`journalctl` 无 OOM 记录。日志：`/tmp/rs_resync_build1.log`。
  - **流程失误（如实记录）**：构建 03:41 失败，主代理直到 09:09 才发现 —— 中间 5.5 小时墙钟损失。直接原因：主代理用固定 `sleep N; tail` 的后台轮询代替"等待退出信号"，通知未被消费。纠正：构建改由 `run_build.sh` 包裹，退出码写入 `/tmp/rs_resync_<tag>.done`，后台任务本体即构建命令（退出即通知）。
  - **资源日志缺陷（如实记录）**：构建 #1 期间的 60 s 日志（`/tmp/rs_resync_resources.log`）**只记到了 load，RSS 列缺失** —— 日志脚本用 `free -m | awk '/^Mem:/'`，而中文 locale 下输出首列为 `内存：`，awk 未匹配。因此 ICE 发生时的宿主内存状态**无数据**（not-measured），不能据此断言或排除内存压力。已修正脚本改读 `/proc/meminfo`（与 locale 无关）；构建 #2 起 RSS 列有效。load 列有效：构建期间 load 峰值 ≈ 5（< 24 触发线）。
- 定向构建 #2（续跑，ninja 从失败步骤续起）：同 19 个目标、`-j2` → **exit 0**（ICE 的那个 TU 在重试第 2 步一次通过 ⇒ 该段错误是瞬时故障，非可复现的编译器 bug）。峰值 load1 = 8.56、峰值 mem = 25%（触发线 load 24 / mem 70%，未触发）。资源日志：`/tmp/rs_resync_resources_b2.log`。
- 定向构建 #3（波及面目标 ×13：help 5 个、配方族 4 个、`test_buildci_swarm_w6b_55/25/26`、`test_contracts_jsonio_sites`）→ **exit 0**。
- 定向构建 #4（`test_contract_cross_surface_11`，D-11 修正后重建）→ **exit 0**。
- 降级触发线（宿主 16 核 / 64 GB）：RSS > 70% 或 load > 24；两者在本宿主均可测，全程未触发，始终 `-j2`。

## WP-B — 五类派生物再生成记录（gate 3：每类"生成命令 + 退出码"）

> 所有再生成均为**生成器整类输出**，零手改生成物。每类先导出到临时目录 / `--check` 模式对照，再对仓库目录执行。

| 类别 | 复现（修前） | 再生成命令 | 退出码 | 差异规模 | 确定性（连续两次） | 门禁 |
| --- | --- | --- | --- | --- | --- | --- |
| 科学配方（15） | 对照程序 `--check`：`checked 15 artifact(s): 15 drifted`（exit 1） | `regen_scientific_recipes <repo>`（镜像 `tests/test_recipe_equivalence.cpp` 的 `serializeRecipe(compileLabToRecipe(loadLabDirectory(...), SidecarOperatorCatalog{algorithm_meta, capabilities}))`，链接 `.build/linux-dev/src/recipes/libsicnu_recipes.a`；树内无 CLI，工具源码已入 `scripts/dev/regen_scientific_recipes.cpp`） | 0 | 15 文件，+32 −35 | md5 逐字节一致 | `drift-free vs a fresh compile`、`teaching_foundation_e2e: E2E: shipped labs…` Passed |
| 实验室文档（17 写 2 变） | `python3 scripts/gen_lab_docs.py --check` exit 1（lab13/lab14） | `python3 scripts/gen_lab_docs.py` | 0 | 2 文件，+2 −2 | `--check` exit 0（`ok: 17 generated doc(s) in sync`） | `Generated lab documentation is in sync (zero diff)` Passed |
| 能力元数据 · 顶层（59 写 8 变） | ctest `Shipped algorithm_meta sidecars agree…` Failed，8 个 `reproducibility:` 条目 | `<build>/sicnu_geo_rs_cli catalog export data/processing/algorithm_meta`（D-10：测试提示的 `--export-catalog` exit 6 拒绝） | 0（`--export-catalog` 为 6） | 8 文件（`input` 由空变有值、`notes` 更新） | 两次导出 59 文件逐字节一致 | `agree with the registry descriptors` Passed |
| 能力元数据 · capability/（157 写 5 变） | ctest `D8 drift: derived sidecar fields match live descriptors` Failed（`rs:ace`） | `<build>/tests/capability_knowledge_tool gen-meta <repo>`；`python3 scripts/capability_enrichment.py --check` → exit 0（157/157 authored 完好） | 0 | 5 文件 +7 −7（检测算子输入端口 `required: true→false`） | 158 文件 md5 逐字节一致 | `ctest -R 'D8 '` 16/16 Passed |
| 契约图快照 | `contract_inventory --check`：`SNAPSHOT STALE … differences: 3 (+3 -0 ~0)`（exit 1） | `<build>/src/contracts/contract_inventory --source-root <repo> --out data/contracts/contract_graph.snap.json` | 0 | 1 文件 +16 −0（`layer.relocate` 命令节点、`command_help` 边、`help_topic` 节点） | 对照跑 = 就地跑 1 = 就地跑 2（md5 `4a4725d1…`） | `snapshot is fresh`、`equal the fresh generation` Passed；`mirrors the live surface` 见 D-11 |
| 确定性普查快照 | `contract_inventory --census-check`：`census snapshot up to date: entries 197`（exit 0） | **无需再生成**（临时目录生成结果与已提交文件逐字节相同） | — | 0 | — | 同上族 |
| 帮助参考页（5 写 4 变） | ctest `Committed reference pages match regeneration byte-for-byte (zero-diff)` Failed | `SICNU_REGEN_HELP_DOCS=1 QT_QPA_PLATFORM=offscreen <build>/tests/test_help_coverage "Committed reference pages match regeneration byte-for-byte (zero-diff)"` | 0 | commands.md +7 −0；index.md +160 −110；operators.md +1 −1；parameters.md +119 −19；diagnostics.md 0 | （同一生成器、同一注册表；复跑门禁零差） | `match regeneration byte-for-byte` Passed |

### 帮助参考页的人工内容核查（autonomy default 2）

### 科学配方再生成工具的可复现性

- 执行再生成时用的是树外同逻辑程序（`/tmp/rs-resync-tools/regen_recipes.cpp`）。为使结果可复现，同一逻辑整理为 `scripts/dev/regen_scientific_recipes.cpp`（不进构建图）。
- 验证树内版本与已再生成文件一致：按 `docs/development/derived-data.md` 的 g++ 命令编译 → exit 0；`--check` → `checked 15 artifact(s): 0 drifted`（exit 0）；实跑 → `done: 0 regenerated, 15 unchanged`，md5 核对零文件变化；无参数 / 未知参数 → exit 2。

- 页面由 `HelpMarkdownWriter` 从 `globalHelpRegistry()` 生成，契约是"已提交页面 == 生成器输出"。按主题 id 做集合对比（`git show HEAD:` vs 再生成后）：index.md 2218 → 2253，**丢失 4 个**（`parameter.rs.atmospheric_dos{1,2}.{bias,gain}`）、新增 39 个；parameters.md 标题 1454 → 1488，丢失同 4 个、新增 38 个。其余 106 行"删除"仅是诊断主题换了分组位置。
- 丢失的 4 个：参数帮助自 `52b1d4c84a` 起由算子 schema 派生；`gain`/`bias` 现仅属复合算子 `rs:atmospheric_correction` 的 schema（`rs_atmospheric_correction_operator.cpp:47-48`），薄封装 `rs:atmospheric_dos{1,2}`（`rs_atmospheric_aliases.h`）不再暴露 → 生成器如实反映实现面，属积累漂移的修复而非内容丢失。相关覆盖门禁（`Shell command ids all have help knowledge`、`Help composition against live registries is clean`、`help coverage of the live rs: surface is monotone` 等）全部 Passed。
- 结论：未覆盖任何人工撰写内容（这些页面不含人工区）。

## Completion gate 1（逐字命令）

`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R 'drift-free|match regeneration|snapshot is fresh|in sync|no phantom|agree with the registry|mirrors the live surface|equal the fresh generation|documented CLI command table' -j1` → **exit 0，100% tests passed out of 9**（日志 `/tmp/rs-resync-tools/gate1_final2.log`）：

| # | 用例 | 结果 |
| --- | --- | --- |
| 298 | Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729) | Passed 3.40s |
| 603 | Generated lab documentation is in sync (zero diff) | Passed 0.28s |
| 769 | the documented CLI command table matches the implemented surface | Passed 0.00s |
| 818 | Help ↔ registry: no phantom and no uncovered commands (#869 class) | Passed 1.36s |
| 825 | Contract snapshot is fresh (byte-compare against live graph) | Passed 24.16s |
| 885 | Committed artifacts are drift-free vs a fresh compile | Passed 0.02s |
| 938 | Committed reference pages match regeneration byte-for-byte (zero-diff) | Passed 0.33s |
| 1101 | committed contract graph snapshot mirrors the live surface | Passed 0.28s |
| 1111 | committed snapshots equal the fresh generation byte-for-byte | Passed 52.00s |

同命令的修前首跑（`gate1_run1.log`）：exit 8，5 failed / 9（#298、#825、#913、#1076、#1086）。

## Completion gate 2（逐字命令）

`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R 'Spatial Scientist Benchmark|test_i18n_string_audit|test_xui02_theme_scaling_bypass|test_catch_forwarding|mission family' -j1` → **exit 0，100% tests passed out of 5**：

| # | 用例 | 结果 |
| --- | --- | --- |
| 303 | Spatial Scientist Benchmark suite | Passed 0.63s |
| 997 | the mission family is wired into the MCP allow-list and the Pi bridge | Passed 0.01s |
| 1825 | test_i18n_string_audit | Passed 0.56s |
| 1830 | test_xui02_theme_scaling_bypass | Passed 0.82s |
| 1850 | test_catch_forwarding | Passed 0.03s |

- `rg -n '"host": "TaskPanel"' data/benchmarks/spatial_scientist_tasks.json` → 无命中（exit 1）。
- `rg -n 'mission' pi/exp-rs-spatial.ts` → 命中第 128 行（`EXP_RS_TOOL_CATEGORIES` 默认值列表含 `mission`）。
- 注：#18（mission）与 #17（CLI 命令表）**在 origin/master 上本已通过**，本 track 未改动 `pi/**` 与 `docs/headless/README.md`（见 D-12）。

## 波及面门禁（74 条）

`ctest -R 'recipe|help|Help|w6b_2[56]|w6b_55|contracts_jsonio|labspec|teaching_foundation_e2e|spatial_scientist|mission|derived_data|algorithm_meta|D8 |contract_platform_9|contract_census_11|contract_cross_surface_11|snapshot_gate_r4|snapshot_drift_12|registration|i18n_string|xui02|catch_forwarding|QSS Empty State|documented CLI' -E 'NOT_BUILT' -j1 --output-on-failure` → **exit 8，71/74 passed**（日志 `/tmp/rs-resync-tools/blast_run1.log`）。含 `test_derived_data_freshness` Passed 0.48s、`r23_e_merge_registration_integrity` Passed、`test_registration_census` Passed、配方族 4 目标全 Passed、帮助 5 目标中 4 个 Passed。**3 条失败均为基线既有、与本 track 的改动无关**（逐条定性见 OUT_OF_SCOPE）：

| # | 用例 | 失败点 | 定性 |
| --- | --- | --- | --- |
| 748 | QSS Empty State and Widget Contrast Analysis | `test_m3_adversarial_challenge.cpp:104 REQUIRE( tokenPos >= 0 )` → -1 | 深色 QSS 令牌头为单行紧凑格式（自 2026-09-07），测试按每行一令牌解析；`resources/**` 不在写范围（D-4 回填） |
| 1735 | test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels | `missingLabels = cli_history_export_fixture_setup, cli_history_export, cli_outputs_crypto` | origin/master 上既有注册缺 `LABELS SLOW`（`tests/CMakeLists.txt` origin 版 :764-783、:2282-2285），由 run-history / outputs track 引入；本 track 的 `test_derived_data_freshness`（TIMEOUT 120）不在名单 |
| 1833 | test_r16_E_help_parsing_robustness | 用例 `huge fields and huge field names parse within bounds`：`result.errors` 非空、registry 计数 0（8/9 用例过） | 该测试只解析写入临时目录的合成输入（2 MiB title + 1 MiB 字段名），不读仓库数据；宿主 Qt 6.12.1 下失败，属 Qt 版本相关的既有问题 |

### 测试名 → 源文件映射（复现准备）

| 测试名 | 源 |
| --- | --- |
| Committed artifacts are drift-free vs a fresh compile | tests/test_recipe_equivalence.cpp |
| teaching_foundation_e2e: E2E: shipped labs… | tests/test_teaching_foundation_e2e.cpp |
| Committed reference pages match regeneration byte-for-byte (zero-diff) / Shell command ids all have help knowledge | tests/test_help_coverage.cpp |
| Help ↔ registry: no phantom and no uncovered commands (#869 class) | tests/test_command_contract_9.cpp |
| the documented CLI command table matches the implemented surface | tests/test_cli_command_surface.cpp |
| Contract snapshot is fresh (byte-compare against live graph) | tests/test_contract_platform_9.cpp |
| committed contract graph snapshot mirrors the live surface | tests/test_contract_cross_surface_11.cpp |
| committed snapshots equal the fresh generation byte-for-byte | tests/test_snapshot_gate_r4.cpp |
| Generated lab documentation is in sync (zero diff) | tests/test_labspec.cpp |
| Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729) | tests/test_algorithm_meta_drift.cpp |
| the mission family is wired into every surface | tests/test_mission_surface_parity.cpp |
| QSS Empty State and Widget Contrast Analysis | tests/test_m3_adversarial_challenge.cpp |
| Spatial Scientist Benchmark suite | tests/test_spatial_scientist_benchmark.cpp |
| test_catch_forwarding / test_i18n_string_audit / test_xui02_theme_scaling_bypass | tests/CMakeLists.txt（脚本/cmake 级注册） |

### 资源日志（构建期间每 60 s）

> 待回填：RSS（`ps`/`free`）与 load（`uptime`）。宿主 16 核 / 62 GB，两者均可测。

## Phase 0 — 无构建依赖条目的复现与修复（脚本级；ctest 门禁在构建后确认）

### 实验室文档（表 2 #5）

- 复现：`python3 scripts/gen_lab_docs.py --check`（与测试同调用，tests/test_labspec.cpp:183-193，cwd=repo root）→ **exit 1**，`2 generated doc(s) out of sync: docs/labs/lab13_hyperspectral_analysis.md, docs/labs/lab14_cartographic_mapping.md`（差异：源 LabSpec 已改为具体产物路径 `ppi_result.json` / `threshold_stats.json`，提交文档仍是 `rs:endmember_extraction JSON 结果` / `rs:threshold_raster 步骤统计` 符号写法）。全文：`/tmp/rs-resync-tools/labs_check_before.log`。
- 再生成：`python3 scripts/gen_lab_docs.py` → exit 0，`wrote 17 doc(s)`；复验 `--check` → exit 0，`ok: 17 generated doc(s) in sync`。`git diff --stat -- docs/labs/`：2 files changed（lab13/lab14 各 1 行）。HAND_WRITTEN 白名单内容零触碰。

### X-UI-02 基线（表 2 #16）

- 复现：`python3 tools/X-UI-02/check_theme_scaling_bypass.py` → **exit 1**：`rs_classify_flowchart_widget.cpp: stylesheet_font shrank 5 -> 0 — debt repaid! update tools/X-UI-02/baseline.json in the same commit`。
- 修复：`tools/X-UI-02/baseline.json` 该文件 `stylesheet_font: 5 → 0`（数据编辑，GOAL 写范围明示项）。
- 复验：同命令 → **exit 0**，`X-UI-02 PASS — 30 baseline bypasses pinned, zero drift`。

### i18n 审计（表 2 #15）

- 复现：`python3 scripts/audit_i18n_strings.py --files tests/fixtures/i18n_audit_files.txt --gate tests/fixtures/i18n_string_baseline.json --selftest` → **exit 1**，两条 GATE FAIL：`hard_en=1` + **`tr_zh_source=1`**（后者为 #2875 基线之后新回归：`src/app/main_window_docks.cpp:1015` `tr("加密导出包…")` 由 outputs-encryption track 引入，其自身 dialog 均用英文 tr 源串）。
- 修复 1（新回归）：`main_window_docks.cpp:1015` 改 `tr( "Encrypted Export Vault…" )`（与同 track `export_crypto_dialog.cpp` 的 "Password-Protected Export Vault" 约定一致）→ `tr_zh_source=0`。**注意：该文件不在声明写范围**，处置理由记 DECISIONS.md D-7（gate 2 要求测试绿 + 回归引入于基线后 + 与 GOAL 对相邻 i18n 发现"改调用点"的授权同类）。
- 修复 2（hard_en，方案 (a) 扫描器豁免，TDD）：先加自测用例（RED：`SELFTEST FAIL objname`），再在 `scripts/audit_i18n_strings.py` 实现 `object_name_lookup_spans()`（findChild/setObjectName 参数跨度 + `objectName() ==` 后随字面量豁免）→ SELFTEST PASS（含新用例）。
- 全量扫描副作用核查：修复前后 findings JSON 对比 —— `hard_en 1→0`、`tr_zh_source 1→0`（两处目标修复），`tr_wrapped_en 2971→2972`（= vault 菜单文案改英文源串的迁移）、其余 5 类计数完全不变。
- 复验：同 gate 命令 → **exit 0**，`GATE PASS {... 'hard_en': 0, 'tr_zh_source': 0 ...}`。ctest `test_i18n_string_audit` 门禁待构建后确认。

### host 字段（表 2 #10）

- 根因核实：`workflowDefinitionFromJson`（src/workflow/workflow_definition.cpp:117-135）host 必须为 int ∈ [0,1]（`HostKind::TaskPanel=0, Workspace=1`，src/workflow/workflow_types.h:13）。
- 复现（数据级）：`grep -c '"host": "TaskPanel"'` → 8（全部 8 个 host 字段均为字符串形态）。
- 修复：`"host": "TaskPanel"` → `"host": 0` ×8（脚本化替换，断言恰好 8 处后写入）；JSON 解析校验通过（101 tasks）。
- 复验：`grep -c '"host": 0'` → 8；`grep -c '"host": "TaskPanel"'` → 0。ctest `Spatial Scientist Benchmark suite` 待构建后确认。

### mission 平价（表 2 #18）

- 事实核查：`pi/exp-rs-spatial.ts:128` `EXP_RS_TOOL_CATEGORIES` **已含 mission**（前序已合 PR 完成）；`src/agent/tool_catalog/surface_registry.cpp:82` 已允许 `"mission:"`。#2875 记录的用例名 `the mission family is wired into every surface` 在当前 master 已不存在 —— 该用例现名 `the mission family is wired into the MCP allow-list and the Pi bridge`（tests/test_mission_surface_parity.cpp:175），gate 正则 `mission family` 仍匹配。预期免修，待构建后 ctest 确认；若失败再按真实缺口处置。

### Catch2 discovery probe（表 2 #14）—— 生成器缺陷，已修

- 复现（独立可跑，无需编译产物）：`cmake -DWRAPPER=$PWD/cmake/SicnuCatchAddTests.cmake -DTEST_DIR=<tmp> -P tests/cmake/test_catch_forwarding.cmake` → **失败**：`CMake Error at failure_tests.cmake:2: Parse error. Expected a command name, got unquoted argument with text ";set_tests_properties"`。
- 根因（生成器缺陷）：`cmake/SicnuCatchAddTests.cmake:96-99` 用**多参数 `set(var "a" "b" "c")` 拼接**占位片段 —— CMake 将多参数 set 依 `;` 连接为 list，片段在每个字符串边界混入杂散 `;`，CTest include 时解析失败。
- 修复：改为 `string(CONCAT ...)`（无分隔符拼接），仅此一处（GOAL 写范围"仅 discovery probe 的失败条目注册一处"）。修复后片段干净：`add_test(...)\nset_tests_properties(... WORKING_DIRECTORY [==[]==])`。
- 复验（ctest，无需编译产物）：`cd .build/linux-dev && QT_QPA_PLATFORM=offscreen ctest -R '^test_catch_forwarding$' -j1` → **Test #1725 Passed（0.02s），1/1 = 100%**。gate 2 该项已绿。

## WP-D — 新鲜度检查链

- `python3 scripts/dev/check_derived_freshness.py --json` → **exit 0**，`"ok": true`，9 个类别 10 步全部 FRESH，**耗时 60 s**（GOAL 上限 10 min）。报告：`/tmp/rs-resync-tools/freshness_final.json`。
- `python3 scripts/dev/check_derived_freshness.py --only __no_such_category__` → exit 2（`unknown category selection`）；`--only ','` / `' , '` → exit 2（`empty category selection`）；合法子集 → exit 0。
- 终版复跑（`048f0ce45b`）：`--json` → **exit 0，9 类别 10 步全 FRESH，69 s**（`freshness_after_review.json`）；每个 ctest 族先 `ctest -N` 计数并要求最少门数（配方 2 / 能力元数据 2 / 帮助面 4），不足报 `family shrank`。自测另钉住：显式空串 `--only ''` 为空选择（exit 2），布尔型 host 被拒。
- `python3 tests/test_derived_data_freshness.py` → 首版 **18/18**；审查 #3 修正后 **19/19**；审查 #2 修正后（终版）**22/22 checks passed**。经 ctest：`test_derived_data_freshness` Passed。变异验证（临时目录副本，不动仓库）：恒返回 0 的变体 → 6 项 FAIL；放行未知/空选择的变体 → 4 项 FAIL；去掉 ctest 族门数守卫的变体 → 1 项 FAIL（21/22）。
- `test -s docs/development/derived-data.md` → exit 0；类别表 9 行（≥ 5）。
- 脚本内置 600 s 全局预算：每步超时取剩余预算，预算耗尽后的步骤报告为未运行（exit 124），整链不会超过 10 分钟。

## Phase 5 — 收尾断言与 local-gate

### 存在性断言（`docs/agents/goal-template.md` 两条命令，`<本 GOAL.md>` = 本 track GOAL.md）

- 断言 1（技能引用）：输出为空（无 `MISSING`）。
- 断言 2（`docs/agents` / `review` / `.planning` 引用）：输出为空（无 `MISSING`）。

### gate 9

`grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-derived-data-resync-202612/GOAL.md | grep -vc "grep -E"` → **0**。

### 末次快照复核（全部提交之后）

`contract_inventory --source-root <repo> --check data/contracts/contract_graph.snap.json` → `snapshot up to date: nodes 1386 edges 589`（exit 0）；`--census-check data/contracts/determinism_census.snap.json` → `census snapshot up to date: entries 197`（exit 0）。

### `bash scripts/local-gate.sh --fast` → **exit 1**（gate 7 的此项未达成，如实记录）

日志：`/tmp/rs_resync_localgate.log`，结束于 2026-12-26T10:01:59+08:00。

| 步骤 | 结果 | 说明 |
| --- | --- | --- |
| configure | PASS | 已配置 |
| build | PASS | 默认目标集 88/88，`-j2` |
| ctest | PASS | 默认族（run-history / cli_history / theme parity） |
| node | **FAIL** | 主套件 `node --test pi/test/*.test.mjs`：**142 tests，128 pass，0 fail，14 skipped → PASS**。失败来自附加的 `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`：`AssertionError: Set SICNU_TEST_PI_NODE_MODULES to the locked node_modules root` —— 需要 staging 流水线产出的打补丁锁定 SDK（`pi/product-runtime/README.md:41`；`scripts/pi_p5_release_probe.sh:398`），本机不存在、npm 缓存亦无。**未能执行（环境前置条件）**，与本 track 无关。归因证据：`git diff --name-only origin/master -- pi` 为空（0 个文件，该测试文件与 origin/master 逐字节相同），失败断言只读环境变量 `SICNU_TEST_PI_NODE_MODULES`（本机未设）——同一宿主上对 origin/master 运行的结果必然相同。另注：`local-gate.sh:240-256` 的注释承诺"文件不在时报告 not-executed"，但未处理"文件在、前置条件未满足"的情形，将其计为 FAIL。 |
| translations | **FAIL** | `check_translation_freshness.py`：**17 个问题，全部在 origin/master 上既已存在**（逐条核对：源串存在于 origin/master 的扫描目录、且不在 origin/master 的已跟踪 `.ts` 中 → 17/17）。本 track 引入的唯一一条（`QgisDesktopWindow` / `Encrypted Export Vault…`）已随 `957afa58ec` 修复：修前 18 个问题 + 1 条本 track 相关过期告警，修后 17 个问题 + 0 条。 |
| words | PASS | （脚本硬编码检查 `.planning/run-history-cross-project-and-bridge-sync-202612/`，非本 track 目录；本 track 的 gate 9 见上） |
| github | PASS | `git diff --name-only origin/master -- .github` 为空 |

**判定**：gate 7 的三项中，`.github` 零差 ✓、PR_BODY 声明 ✓、`local-gate --fast` 退出码 0 ✗（两个失败步均为基线既有/环境前置，不在本 track 写范围与 Mission 内；处置见 OUT_OF_SCOPE）。未使用 `--skip` 规避。

## 工作包提交记录（runbook 第 3–4 步）

每个工作包完成后 commit 一次；下表为每次 commit 后的 `git status --porcelain` 完整输出（`.planning/…/` 缩写为 `P/`）。

| commit | 内容 | 提交后 `git status --porcelain`（完整） |
| --- | --- | --- |
| `650f20ecbf` | WP-B①：科学配方 15 + 实验室文档 2 再生成 | 35 行：` M` P/BASELINE.md、P/DECISIONS.md、P/EVIDENCE.md、cmake/SicnuCatchAddTests.cmake、data/benchmarks/spatial_scientist_tasks.json、data/contracts/contract_graph.snap.json、data/help/commands.json、data/processing/algorithm_meta/capability/{rs-ace,rs-cem-detection,rs-matched-filter,rs-osp-detection,rs-tcimf-detection}.json、data/processing/algorithm_meta/{python-run-script,rs-connected-components,rs-endmember-analysis,rs-sar-network-inversion,rs-sar-pair-network,rs-sar-temporal-events,rs-sar-temporal-stats,rs-temporal-monitor}.json、docs/generated/help/{commands,index,operators,parameters}.md、scripts/audit_i18n_strings.py、src/app/main_window_docks.cpp、tests/CMakeLists.txt、tests/test_contract_cross_surface_11.cpp、tools/X-UI-02/baseline.json；`??` P/PR_BODY.md、P/REVIEW_LOG.md、docs/development/derived-data.md、scripts/dev/check_derived_freshness.py、scripts/dev/regen_scientific_recipes.cpp、tests/test_derived_data_freshness.py |
| `fb1352c392` | WP-B②：能力元数据 8 + 5 再生成 | 22 行：同上去掉 13 个 algorithm_meta 文件 |
| `ed540c70ea` | WP-B③：帮助条目 + 参考页 + 契约图快照 + D-11 测试期望 | 15 行：` M` P/BASELINE.md、P/DECISIONS.md、P/EVIDENCE.md、cmake/SicnuCatchAddTests.cmake、data/benchmarks/spatial_scientist_tasks.json、scripts/audit_i18n_strings.py、src/app/main_window_docks.cpp、tests/CMakeLists.txt、tools/X-UI-02/baseline.json；`??` 同上 6 项 |
| `efcee2afc3` | WP-C：五项零散数据债 | 10 行：` M` P/BASELINE.md、P/DECISIONS.md、P/EVIDENCE.md、tests/CMakeLists.txt；`??` 同上 6 项 |
| `6942fd7f22` | WP-D：新鲜度检查链 + 自测 + 注册 + 文档 + 配方再生成工具 | 5 行：` M` P/BASELINE.md、P/DECISIONS.md、P/EVIDENCE.md；`??` P/PR_BODY.md、P/REVIEW_LOG.md |
| `d013a5d33e` | 规划：WP-A..D 的证据、裁决与逐 commit 状态 | `??` P/PR_BODY.md、P/REVIEW_LOG.md |
| `957afa58ec` | D-7 配套：zh_CN 目录条目随源串迁移（1 行替换） | 同上 |
| `3041ebb96e` | 审查 #3（Standards/Spec）的 5 项修正 | ` M` P/DECISIONS.md、P/EVIDENCE.md；`??` 同上 |
| `048f0ce45b` | 审查 #2（对抗）的 4 项修正；代码定稿 | 同上 |

rebase：`git fetch origin` 后 `origin/master` 仍为 `33dbcba457`（`git log 33dbcba457..origin/master` 为空），分支基于其上。首次 `git rebase origin/master` 因工作树含未提交的规划文件被拒；提交规划文件（`d013a5d33e`）后重跑 → `当前分支 … 是最新的`，**exit 0**。其后追加 `957afa58ec`（zh_CN 目录配套，见越界修改清单）；再次 `git fetch origin` 后 `origin/master` 未动，开放 PR 为 0。

## 越界修改清单（声明写范围之外，均有 DECISIONS 条目）

| 文件 | 修改 | 依据 |
| --- | --- | --- |
| `src/app/main_window_docks.cpp`（1 行） | `tr("加密导出包…")` → `tr("Encrypted Export Vault…")` | D-7：`test_i18n_string_audit` 的第二条失败（基线后新回归），gate 2 要求必绿 |
| `resources/translations/sicnu_zh_CN.ts`（1 行替换，commit `957afa58ec`） | 同一消息的 `<source>` 随源串迁移，译文保持 `加密导出包…` | D-7 的必然配套：不改则 zh_CN 下该菜单项变英文，且翻译新鲜度门禁多一条本 track 引入的失败 |
| `tests/test_contract_cross_surface_11.cpp`（−10 +7） | 六元 `expectedMissing` 允许清单 → `graphMissing.empty()` | D-11：gate 1 正则点名该用例；期望自 2026-09-21 起过时 |
| `tests/CMakeLists.txt`（+17） | 注册 `test_derived_data_freshness` | gate 4 要求 `ctest -R '_derived_'` 可运行该测试（GOAL 命名的新测试） |

## OUT_OF_SCOPE（范围外发现，autonomy default #6）

| 级别 | 发现 | 位置 | 复现 | 建议 |
| --- | --- | --- | --- | --- |
| P1 | drift 测试提示的再生成入口 `sicnu_geo_rs_cli --export-catalog` 在 master 上**不可用**：48/59 个描述符的 `taskFamily` 不在 `kKnownTaskFamilies` 封闭词表内，fail-closed 校验拒绝整个导出。sidecar 与描述符一致使用这些族名，唯独词表落单；近期 track 靠不校验的 `catalog export` 孪生入口更新 sidecar | `src/processing/framework/algorithm_descriptor_validator.cpp:12-18`（词表）；`src/cli/main_cli.cpp:404-446`（fail-closed） | `.build/linux-dev/sicnu_geo_rs_cli --export-catalog /tmp/x` → exit 6，`Catalog export refused: validation errors above` | 裁决任务分类法：扩词表（约 20 个族，含 `change_detection` vs `change-detection` 命名统一）或改描述符；裁决后让 drift 测试的提示指向可用入口 |
| P2 | `test_buildci_swarm_w6b_55` 在 master 上为红：`cli_history_export_fixture_setup`（TIMEOUT 300 无 LABELS）、`cli_history_export`（TIMEOUT 600 无 LABELS）、`cli_outputs_crypto`（TIMEOUT 300 + `LABELS FAST`）违反"TIMEOUT ∈ [300,900] 须 `LABELS SLOW`/`LONG_RUN`"分层规则 | `tests/CMakeLists.txt`（origin/master :764-783、:2282-2285） | `ctest -R 'w6b_55.*minute-scale'` → Failed，`missingLabels = cli_history_export_fixture_setup, cli_history_export, cli_outputs_crypto` | 补 `LABELS SLOW`，或把 TIMEOUT 降到 < 300（改动测试分层属该两条 track 的语义） |
| P3 | `QSS Empty State and Widget Contrast Analysis`：深色 QSS 令牌头自 2026-09-07（`04e997426a`）为单行紧凑格式，`qssTokenColor()` 按 `"\n * <token>"` 查找返回 -1 | `resources/styles-dark.qss:4-7`；`tests/test_m3_adversarial_challenge.cpp:101-104` | `ctest -R 'QSS Empty State'` → Failed | 把深色令牌头展开为每行一令牌（纯注释，无视觉影响），或让解析器兼容 `·` 分隔 |
| P3 | `test_r16_E_help_parsing_robustness::huge fields and huge field names parse within bounds` 在宿主 Qt 6.12.1 下失败（合成输入：2 MiB title + 1 MiB 字段名） | `tests/test_r16_E_help_parsing_robustness.cpp:170-182` | `.build/linux-dev/test_r16_E_help_parsing_robustness` → exit 42，8/9 用例 | 确认目标 Qt 版本的 JSON 解析器对键长的上限；据此调整用例尺寸或解析策略 |
| P2 | **翻译新鲜度门禁在 origin/master 上为红**：17 条已合并 track 新增的 `tr()` 源串未进 `resources/translations/sicnu_zh_CN.ts`（`DataDoctorDialog`×1、`QObject`×7、`RsObiaMainWindow`×2、`SpectralProfileWidget`×1、`NativeConversationRuntime`×2、`RecoveryDialog`×4），另有 1 条过期条目（`RunHistoryDialog` / `all projects`）。这使 `local-gate.sh --fast` 的 translations 步在任何基于当前 master 的分支上都失败 | `resources/translations/sicnu_zh_CN.ts` | `python3 scripts/check_translation_freshness.py --repo-root .` → exit 1，`FRESHNESS GATE: FAIL (17 problem(s))` | 各所属 track 运行 `cmake --build --target sicnu_i18n_update` 后补译文并清理过期条目；或单开一条翻译清偿 track |
| P3 | `local-gate.sh --fast` 的 node 步在本机把"前置条件未满足"计为 FAIL：`model-runtime-lifecycle.test.mjs` 要求 `SICNU_TEST_PI_NODE_MODULES` 指向 staging 流水线产出的锁定 SDK，脚本注释承诺的 not-executed 分支只覆盖"文件不在" | `scripts/local-gate.sh:248-256`；`pi/product-runtime/test/model-runtime-lifecycle.test.mjs:16-17` | 无 staging SDK 的宿主上 `bash scripts/local-gate.sh --fast` → node 步 FAIL | 脚本在环境变量未设时打印 not-executed（与其注释一致），或由 CI/发布探测独占该测试 |
| P3 | lab12 配方的 `teaching_origin.prerequisite_knowledge` 同时含 `lab1_image_enhancement（空间滤波概念）` 与 `lab01_image_enhancement（空间滤波概念）`：前者来自 D3 源 `data/labs/lab9_sar_processing.labspec.json:10`（实验室 id 少一个 0 的拼写错误；规范 id 为 `lab01_image_enhancement`），后者来自封装 `data/labs/lab12_sar_processing.lab.json:18`；`recipe_compiler.cpp:238` 在封装/源合并后追加先修条目且不去重。origin/master 的旧配方只含其一，再生成后两者并存 | `data/labs/lab9_sar_processing.labspec.json:10`；`src/recipes/recipe_compiler.cpp:238` | `grep -n 'lab1_image_enhancement\|lab01_image_enhancement' data/agent/scientific_recipes/lab.lab12_sar_processing.json` → 第 269、271 行 | 修正源里的实验室 id（并考虑让编译器对先修条目去重），再经生成器重新导出配方；不在本 track 手改生成物 |
| P3 | 已提交的科学配方里，jsoncpp `StyledStreamWriter` 对容器值输出 `"key" : ⏎[`（冒号后留一个空格再换行）——origin/master 的全部 15 个配方文件都是这个形态（数百行）。`git diff --check` 会把本次 diff 中恰好新增的此类行报为尾随空白（`lab.lab14_cartographic_mapping.json:99`） | `data/agent/scientific_recipes/*.json`（生成器 `src/recipes/scientific_recipe.cpp` 的序列化器） | `git diff 33dbcba457..HEAD --check` → 1 处；`grep -cE ' +$'` 在 origin/master 的 15 个文件中均 > 0 | 生成物不手改（字节级门禁）；如需消除应改序列化器并接受 15 个文件的整体翻动，另立 track |
| P3 | 历史文档引用不存在的导出器 `sicnu_recipe_compile` / `recipe_compile_main.cpp`（科学配方实为无 CLI，需进程内再生成）；`docs/teaching-reuse-report.md` 更自称"Generated by `sicnu_recipe_compile --report`… Do not hand-edit"——一个没有生成器的派生物 | `docs/recipes-integration.md:20`、`docs/teaching-reuse-report.md:3` | `find . -name 'recipe_compile_main.cpp'` → 无 | 更正文档指向 `docs/development/derived-data.md`；为 reuse report 补生成器或改为手工维护声明 |
| P3 | `data/processing/algorithm_meta` 的规模口径：顶层 59 + capability/ 157 + `capability_relations.json` 1 + toolbox/ 50 = 267 | — | `ls` 计数 | 无需动作，仅口径说明 |

未发现 P0。未改动 `src/core`、`src/gui`、`.github/**`、`cmake/modules.json`、`pi/**`。

## 预算行（GOAL：phase 超 1.5× 分配时追加）

- **Phase 2（WP-B，分配 112M）— 时钟超支**：构建 #1 于 03:41 因 GCC 瞬时 ICE 失败，主代理至 09:09 才发现（固定 `sleep` 轮询代替等待退出信号），**空耗约 5.5 小时墙钟**；其后 Phase 2 实际工作（构建 #2–#5、五类再生成、门禁）约 2 小时。已执行命令与触碰文件见 WP-B 表与"构建"节。纠正措施已落实（完成信号文件 + 前台有界等待）。token 用量无法在本机精确计量，不虚报数字。

## Phase 7 — 复核发现处置与最终验证

审查 #3 的 5 项修正 → `3041ebb96e`；审查 #2 的 4 项修正（含自测拦下的 `findChildren?` 正则缺陷，见 REVIEW_LOG）→ `048f0ce45b`。代码定稿于 `048f0ce45b`，其上运行全部 Completion gate：

| gate | 命令 | 结果 |
| --- | --- | --- |
| 1 | `ctest --preset linux-dev -R 'drift-free\|match regeneration\|snapshot is fresh\|in sync\|no phantom\|agree with the registry\|mirrors the live surface\|equal the fresh generation\|documented CLI command table' -j1` | **exit 0，100% tests passed out of 9**（`FINAL_gate1.log`；#340、#645、#811、#860、#867、#927、#980、#1143、#1153 逐条 Passed） |
| 2 | `ctest -R 'Spatial Scientist Benchmark\|test_i18n_string_audit\|test_xui02_theme_scaling_bypass\|test_catch_forwarding\|mission family' -j1` | **exit 0，100% tests passed out of 5**（`FINAL_gate2.log`；#345、#1039、#1869、#1874、#1894）；`rg '"host": "TaskPanel"'` 0 命中；`rg mission pi/exp-rs-spatial.ts` 命中第 128 行 |
| 3 | 每个再生成文件对应一条生成命令 | 见 WP-B 表；`git diff --stat 33dbcba457..HEAD -- data docs/generated docs/labs` = 15 配方 + 13 能力元数据 + 1 契约图 + 1 帮助条目（手工）+ 4 参考页 + 2 实验室文档 + 1 benchmark（数据编辑，非生成）；无其它文件 |
| 4 | `ctest -R '_derived_' -j1` | **exit 0，100% tests passed out of 4**（`FINAL_gate4.log`；`test_derived_data_freshness` + 既有的 `test_r23_b_derived_output_roles::…` ×3）。正则撞名说明：该既有目标未构建时 Catch2 会登记必然失败的 `_NOT_BUILT` 占位（局部构建的产物，非 master 上的失败），构建后即为 3 条真实用例。修正过的"生成器/检查器"及复现：`cmake/SicnuCatchAddTests.cmake`（`test_catch_forwarding`）、`scripts/audit_i18n_strings.py`（内置自测 `objname`）、`tests/test_contract_cross_surface_11.cpp` 的期望；**未修改任何派生数据生成器本体**。确定性见 WP-B 表 |
| 5 | `python scripts/dev/check_derived_freshness.py --json`；`--only __no_such_category__` | exit 0（69 s，9 类别 FRESH）；exit 2 |
| 6 | `test -s docs/development/derived-data.md` | exit 0；类别表 9 行 |
| 7 | `.github` 零差；PR_BODY 声明；`local-gate.sh --fast` | `.github` 无输出 ✓；PR_BODY ✓；**local-gate exit 1**（translations / node 两步，均为基线既有或环境前置，见 Phase 5）→ **部分达成** |
| 8 | 三份审查入 REVIEW_LOG，`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | **0**；P0 = 0、P1 = 0 |
| 9 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | **0** |

## PR runbook 第 6–7 步

- `git push -u origin zcode/foundation-derived-data-resync-202612` → **exit 0**（`[new branch]`；无 hook 拦截，未重试，未 force push）。stderr 原文：`/tmp/rs_resync_push.log`。
- `gh pr create --base master --head zcode/foundation-derived-data-resync-202612 --title "chore(data): 派生数据再同步 —— 科学配方、能力元数据、契约快照、帮助页与实验室文档，并加本地新鲜度检查" --body-file .planning/foundation-derived-data-resync-202612/PR_BODY.md` → **exit 0**，PR **#2877**：https://github.com/WindWang2/exp-rs/pull/2877 。
- 未合并；未读取任何 PR 检查状态或 workflow 运行结果。worktree 保留至合并。
- 收尾状态：Completion gate 1–6、8、9 达成；gate 7 部分达成（`.github` 零差 ✓、PR_BODY 声明 ✓、`local-gate --fast` exit 1 ✗——两个失败步均为基线既有/环境前置，见 Phase 5 与 D-14）。
