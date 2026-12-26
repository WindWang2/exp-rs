# chore(data): 派生数据再同步 —— 科学配方、能力元数据、契约快照、帮助页与实验室文档，并加本地新鲜度检查

> **未使用 CI，验收全部来自本地命令。** 不读取任何远端运行结果或 PR 检查状态；每项结论都对应一条本机命令 + 退出码，完整记录见 `.planning/foundation-derived-data-resync-202612/EVIDENCE.md`。
>
> **P0 (out of scope)：无。**
>
> **如实声明 —— `bash scripts/local-gate.sh --fast` 在本机为 exit 1**（见文末"未达成项"）。七个步骤里五个 PASS（configure / build / ctest / words / github），两个 FAIL 都与本 PR 的改动无关：`translations`（17 条其它 track 新增的源串未进 `.ts`，逐条核对均存在于 origin/master）与 `node`（主套件 142 测试 0 fail；附加的 `model-runtime-lifecycle` 因本机没有 staging 流水线产出的锁定 SDK 而未能执行——该测试与 `pi/**` 相对 origin/master 零差，同一宿主上对 master 的结果相同）。本 PR 自身的两条 Completion gate（下文）均为 100% passed。未使用 `--skip` 规避。

## 做了什么

#2875 把 18 条快速套件失败判为"不可本机处置"，根因是**提交的派生数据落后于生成它们的源**。本 PR 让这些数据全部由各自的生成器再生成（**零手改生成物**），清掉周围的零散数据债，并交付一条命令在提 PR 前回答"派生数据是否新鲜"。

| 类别 | 修前 | 再生成方式 | 退出码 | 差异 |
| --- | --- | --- | --- | --- |
| 科学配方（15） | 15/15 与 `serializeRecipe(compileLabToRecipe(…))` 字节不一致 | `scripts/dev/regen_scientific_recipes.cpp`（镜像 drift gate 的加载/编译/序列化路径；树内原本没有任何再生成入口） | 0 | 15 文件 +32 −35 |
| 实验室文档 | `gen_lab_docs.py --check` exit 1（lab13 / lab14） | `python3 scripts/gen_lab_docs.py` | 0 | 2 文件 +2 −2 |
| 能力元数据 · 顶层 | drift gate 报 8 个 sidecar | `sicnu_geo_rs_cli catalog export data/processing/algorithm_meta`（同一 `exportCatalog`；见"范围外发现"P1） | 0 | 8 文件 |
| 能力元数据 · capability/ | D8 drift gate 报 `rs:ace` 等 | `capability_knowledge_tool gen-meta`；`capability_enrichment.py --check` 确认 157/157 人工内容完好 | 0 | 5 文件 +7 −7 |
| 帮助条目 | 注册表有 `layer.relocate`、帮助表无条目 | 手工作者化 `command.layer.relocate`（该文件非生成物），19 行纯新增 | — | 1 文件 +19 −0 |
| 帮助参考页 | zero-diff gate 失败 | `SICNU_REGEN_HELP_DOCS=1` 下的 `HelpMarkdownWriter`（顺带带上其它 track 积累的 35 个新主题） | 0 | 4 文件 +287 −130 |
| 契约图快照 | `differences: 3 (+3 -0 ~0)` | `contract_inventory --source-root <repo> --out data/contracts/contract_graph.snap.json` | 0 | 1 文件 +16 −0 |
| 确定性普查快照 | 已新鲜 | 无需再生成（对照生成逐字节相同） | — | 0 |

每一类都先导出到临时目录或 `--check` 模式对照，确认差异只落在预期文件上，再对仓库目录执行；每一类都连续生成两次核对逐字节一致（记录见 EVIDENCE"WP-B"表）。再生成的顺序依赖已写进文档：帮助条目 → 参考页 → 契约图；能力元数据 → 配方。

**零散数据债**：`spatial_scientist_tasks.json` 的 8 处 `"host": "TaskPanel"` → typed `0`；`tools/X-UI-02/baseline.json` 的 `stylesheet_font` 5 → 0；i18n 扫描器识别对象名查找（先加自测用例变红、再实现变绿）；Catch2 discovery 占位片段的生成缺陷（多参数 `set()` 以 `;` 连接 → 改 `string(CONCAT)`）；一条 `tr_zh_source` 回归。

**新增**：`scripts/dev/check_derived_freshness.py`（9 个类别串成一条命令，`--json` / `--only`；退出码 0 全新鲜、1 有不新鲜或不可运行、2 选择无效；600 s 全局预算）、其密闭自测 `tests/test_derived_data_freshness.py`（22 项，经三种变异体验证确有能力失败）；每个 ctest 族先清点门禁数，族缩水即判不新鲜、`docs/development/derived-data.md`（每类派生物的源 / 生成器 / 确切命令 / 门禁 / 何时再生成）。

## 声明写范围之外的修改（四处，均附理由）

| 文件 | 修改 | 为什么必须 |
| --- | --- | --- |
| `src/app/main_window_docks.cpp`（1 行） | `tr("加密导出包…")` → `tr("Encrypted Export Vault…")` | `test_i18n_string_audit` 除了 #2875 报的 `hard_en`，还有一条基线之后才出现的 `tr_zh_source` 失败；同 track 的对话框与本文件其余 81 处都用英文源串 |
| `resources/translations/sicnu_zh_CN.ts`（1 行替换） | 该消息的 `<source>` 随源串迁移，译文仍是"加密导出包…" | 上一行的必然配套：不迁移则 zh_CN 下该菜单项变英文，且翻译新鲜度门禁多一条本 PR 引入的失败 |
| `tests/test_contract_cross_surface_11.cpp` | 硬编码的六元 `cartography:*`"预期缺失"清单 → `graphMissing.empty()` | **这条测试的失败不是数据漂移**：六个算子自 #2474 起已在快照里（测试期望停在 2026-09-21）。新断言更严——任何契约记录丢了图节点都会失败 |
| `tests/CMakeLists.txt` | 注册 `test_derived_data_freshness`（TIMEOUT 120，FAST 层） | 让新测试进套件 |

## 验证（全部为本机命令）

| 命令 | 结果 |
| --- | --- |
| Completion gate 1：`ctest --preset linux-dev -R 'drift-free\|match regeneration\|snapshot is fresh\|in sync\|no phantom\|agree with the registry\|mirrors the live surface\|equal the fresh generation\|documented CLI command table' -j1` | **9/9 passed，exit 0**（修前同命令：5 failed / 9） |
| Completion gate 2：`ctest -R 'Spatial Scientist Benchmark\|test_i18n_string_audit\|test_xui02_theme_scaling_bypass\|test_catch_forwarding\|mission family' -j1` | **5/5 passed，exit 0** |
| `ctest -R 'D8 '`（capability 知识） | 16/16 passed |
| 波及面 74 条（配方族、帮助、契约、注册、实验室…） | 71/74 passed；3 条失败均为基线既有且与派生数据无关（见"范围外发现"） |
| `python3 scripts/dev/check_derived_freshness.py --json` | **exit 0，9 类别全部 FRESH，约 70 s** |
| `python3 scripts/dev/check_derived_freshness.py --only __no_such_category__` | exit 2 |
| `python3 tests/test_derived_data_freshness.py` | 22/22 checks passed |
| Completion gate 4：`ctest -R '_derived_' -j1` | 4/4 passed，exit 0 |
| `git diff --name-only origin/master -- .github` | 无输出 |

## 对 #2875 归类的更正

本机逐条核实后，18 条并不都是派生数据漂移：

- **派生数据漂移（9 条）**：#1、#13（配方）、#2（参考页）、#3、#12（契约快照）、#5（实验室文档）、#6、#8（帮助条目）、#9（能力元数据）——已再生成。
- **数据债 / 生成器缺陷（4 条）**：#10（host 字符串）、#14（ctest 片段生成器）、#15（i18n 扫描器）、#16（X-UI-02 基线）——已修。
- **不是数据漂移（2 条）**：#11（测试的过时期望，见上表）；#7（深色 QSS 令牌头是单行紧凑格式，测试按每行一令牌解析；`resources/**` 不在写范围，**未修**）。
- **本已通过、无需改动（2 条）**：#17 CLI 命令表（静态比对 23 = 23，ctest Passed）；#18 mission 平价（桥接早已含 `mission`，ctest Passed）。本 PR 未改 `pi/**` 与 `docs/headless/README.md`。
- **不属本 track（1 条）**：#4（`src/gui` 只读区的 double free，#2875 标为 `deferred-qgis-vendored`）。

另：#15 实际有两处失败（见上表第 1 行）。

## 范围外发现（均未修改，待裁决）

| 级别 | 发现 | 建议 |
| --- | --- | --- |
| P1 | drift 测试提示的再生成入口 `sicnu_geo_rs_cli --export-catalog` **在 master 上不可用**：59 个描述符里 48 个的 `taskFamily` 不在校验器封闭词表 `kKnownTaskFamilies` 内，fail-closed 校验拒绝整个导出（exit 6）。sidecar 与描述符一致使用这些族名，唯独词表落单；近期靠不校验的 `catalog export` 孪生入口更新 | 裁决任务分类法（扩词表，约 20 个族，含 `change_detection` vs `change-detection` 的命名统一）或改描述符；之后让 drift 测试的提示指向可用入口 |
| P2 | `test_buildci_swarm_w6b_55` 在 master 上为红：`cli_history_export_fixture_setup`、`cli_history_export`（TIMEOUT 300/600 无 `LABELS`）、`cli_outputs_crypto`（TIMEOUT 300 + `LABELS FAST`）违反分层规则 | 补 `LABELS SLOW` 或把 TIMEOUT 降到 300 以下 |
| P2 | 翻译新鲜度门禁在 master 上为红：17 条其它 track 的源串未进 `.ts`，另 1 条过期条目 | 各所属 track 运行 `sicnu_i18n_update` 后补译文 |
| P3 | 深色 QSS 令牌头自 2026-09-07 起为单行紧凑格式，`qssTokenColor()` 返回 -1 | 把令牌头展开为每行一令牌（纯注释），或让解析器兼容 |
| P3 | `test_r16_E_help_parsing_robustness` 的"huge fields"用例在宿主 Qt 6.12.1 下失败（合成输入） | 确认目标 Qt 版本的 JSON 键长上限后调整用例 |
| P3 | 再生成后的 lab12 配方同时带 `lab1_image_enhancement…` 与 `lab01_image_enhancement…` 两条近乎相同的先修条目：前者是 D3 源 `data/labs/lab9_sar_processing.labspec.json:10` 里少一个 0 的实验室 id，编译器合并后不去重。生成器如实输出，未手改 | 修正源里的 id（可同时让编译器去重）后重新导出配方 |
| P3 | 历史文档引用从未落地的 `sicnu_recipe_compile`；`docs/teaching-reuse-report.md` 自称由它生成 | 更正文档；为 reuse report 补生成器或改为手工维护声明 |
| P3 | `local-gate.sh` 把"前置条件未满足"的 lifecycle 测试计为 FAIL，与其注释里的 not-executed 承诺不符 | 环境变量未设时打印 not-executed |

## 未达成项

- Completion gate 7 的第三项：`bash scripts/local-gate.sh --fast` → **exit 1**（原因见顶部声明；其余两项——`.github` 零差与本文声明——已满足）。

## 评审

三份独立只读审查（Phase 0 生成器入口盘点、Phase 6 对抗审查、Phase 6 Standards/Spec 审查）的结论与处置见 `.planning/foundation-derived-data-resync-202612/REVIEW_LOG.md`。

- **审查 #1 · Phase 0 生成器入口盘点**：纠正了 GOAL 的三处前提（科学配方树内无再生成入口；`--export-catalog` 等 flag 实际存在；帮助表是手工知识）。
- **审查 #3 · Standards/Spec（AGENTS.md 四准则 + Completion gate 逐条）**：无 P0/P1；2 个 P2、4 个 P3 —— 5 项已修复（平台相关断言、`--only ''` 歧义、i18n 自测未钉住字面量仍计入、工具用法校验、local-gate node 失败归因），1 项已说明（序列化器的尾随空白）。
- **审查 #2 · 对抗审查**：无 P0/P1/P2；7 个 P3、2 条信息 —— 4 项已修复（**检查链在门禁族缩水时会失败开放** → 加门数守卫与自测；Pi 桥接检查的魔数窗口；自测的类别数与布尔 host；`findChildren` 豁免），1 项部分修复，其余已说明或记入范围外发现。它引出的正则改动里有一处缺陷（`findChildren?` 弄丢了单数形式）被自测当场拦下，未进入提交。
- 三份审查合计 **P0 = 0、P1 = 0**；`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → 0。
