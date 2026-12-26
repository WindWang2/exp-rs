# 派生数据（Derived Data）：源、生成器与再生成时机

仓库里提交在 `data/`、`docs/generated/`、`docs/labs/`、`tools/` 的一部分文件是**派生物**：
它们的权威内容由别处的源（源码注册表、LabSpec、契约图、命令注册表）决定。源变了而派生
物没跟上时，仓库的新鲜度门禁（测试名里带 "drift-free"、"byte-for-byte"、"zero diff"、
"snapshot is fresh" 的那批）会变红。修复方式**永远是通过对应生成器再生成并整文件提交，
禁止手改生成物**；生成器自身有缺陷时先写复现用例再修生成器。

提 PR 前一条命令核对全部类别（任一类别不新鲜退出码 1）：

```bash
python3 scripts/dev/check_derived_freshness.py            # 人类可读
python3 scripts/dev/check_derived_freshness.py --json     # JSON 报告
python3 scripts/dev/check_derived_freshness.py --only labs-docs,contract-snapshots
```

ctest 侧的 `test_derived_data_freshness` 是这条检查链的密闭自测（钉死 fresh⇒0 / stale⇒1 /
未知或空选择⇒2），不依赖构建树；套件里对派生数据的强制力仍来自下表各单项门禁本身。

## 类别表

| 类别 | 权威源 | 生成器 | 再生成命令 | 输出 | 新鲜度门禁 | 何时需要再生成 |
| --- | --- | --- | --- | --- | --- | --- |
| 科学配方 | `data/labs/*.lab.json` + `data/labs/lab-registry.json`（`loadLabDirectory`）+ sidecar 目录（`data/processing/algorithm_meta`、`data/agent/capabilities`） | `compileLabToRecipe`（`src/recipes/recipe_compiler.cpp`）+ 确定性序列化器 `serializeRecipe`（`src/recipes/scientific_recipe.cpp`）；**树内无 CLI**（历史文档提到的 `sicnu_recipe_compile` 从未落地） | `scripts/dev/regen_scientific_recipes.cpp`（镜像 `tests/test_recipe_equivalence.cpp` 的加载与编译路径；不进构建图，按需编译）：`g++ -std=c++20 $(pkg-config --cflags jsoncpp) -I<repo>/src <repo>/scripts/dev/regen_scientific_recipes.cpp -o /tmp/regen <build>/src/recipes/libsicnu_recipes.a -ljsoncpp`，然后 `/tmp/regen <repo>`（未变文件不触碰）；校验 `/tmp/regen <repo> --check` | `data/agent/scientific_recipes/lab.<id>.json` | `Committed artifacts are drift-free vs a fresh compile`（字节级）；`teaching_foundation_e2e: E2E: shipped labs…`（lab01 字节级） | 改了 lab 文档（步骤/判分意图）、配方编译器或序列化器之后；**能力元数据再生成之后也要复跑** |
| 算法能力元数据（顶层 59） | `AtomicAlgorithmRegistry` 注册表描述符 | `AlgorithmMetaStore::exportCatalog` | `<build>/sicnu_geo_rs_cli catalog export data/processing/algorithm_meta`（**不要用 `--export-catalog`**，见下方"已知陷阱"） | `data/processing/algorithm_meta/*.json`（顶层 59 个；`README.md`、`capability/`、`toolbox/` 不被触碰） | `Shipped algorithm_meta sidecars agree with the registry descriptors (#707, #729)`（恰好 59 文件 + 字节对比） | 注册表增删算法或改描述符字段之后 |
| 算法能力元数据（capability/ 158） | rs: 算子注册表 + 人工 enrichment（随文件保留） | `capability_knowledge_tool`（源码 `scripts/capability_knowledge_tool.cpp`，测试目标） | `<build>/tests/capability_knowledge_tool gen-meta <repo-root>`，然后 `python3 scripts/capability_enrichment.py --check`（不通过则去掉 `--check` 重新注入人工内容） | `data/processing/algorithm_meta/capability/rs-*.json` + `capability_relations.json` | `D8 drift: derived sidecar fields match live descriptors`（`ctest -R 'D8 '`） | rs: 算子增删或参数签名变化之后 |
| 契约图快照 | 全源码树契约图（`contract_inventory` 现场装配；含 `data/help/commands.json` 的帮助主题与边） | `contract_inventory`（`src/contracts/tool/contract_inventory_main.cpp`） | `<build>/src/contracts/contract_inventory --source-root <repo> --out data/contracts/contract_graph.snap.json`（约 25 s） | `data/contracts/contract_graph.snap.json` | `Contract snapshot is fresh (byte-compare against live graph)`；`committed contract graph snapshot mirrors the live surface`；`committed snapshots equal the fresh generation byte-for-byte` | 新增/修改契约面（可观察 surface、JSON I/O 边界、帮助条目）之后；`--check <snap>` 随时字节校验并打印差异摘要 |
| 确定性普查快照 | 源码树确定性字面量普查（含手工输入 `data/contracts/contract_exemptions.json`） | 同上（`contract_inventory`） | `<build>/src/contracts/contract_inventory --source-root <repo> --census-out data/contracts/determinism_census.snap.json`（约 30 s） | `data/contracts/determinism_census.snap.json` | `committed census snapshot byte-matches a fresh generation`；`--census-check <snap>` | 改动会被普查扫描的确定性字面量/豁免清单之后 |
| 帮助参考页 | `data/help/*.json`（手工知识）+ 命令注册表 + 算子 schema | `HelpMarkdownWriter`（`src/help/help_markdown_writer.cpp`），由 `test_help_coverage` 二进制的 opt-in 写模式驱动 | `SICNU_REGEN_HELP_DOCS=1 QT_QPA_PLATFORM=offscreen <build>/tests/test_help_coverage "Committed reference pages match regeneration byte-for-byte (zero-diff)"`（不设该环境变量则绝不写仓库） | `docs/generated/help/{commands,operators,parameters,diagnostics,index}.md` | `Committed reference pages match regeneration byte-for-byte (zero-diff)` | `data/help/*.json`、命令注册表、算子 schema 或 writer 模板变化之后 |
| 帮助注册表条目 | 命令注册表（`src/app/workbench/command_defs.cpp` 的 `RS_CMD` 登记） | **手工编写**（非生成物）：新增命令时在 `data/help/commands.json` 补对应 `command.<id>` 条目 | 手工补条目（条目形状照既有命令） | `data/help/commands.json` | `Help ↔ registry: no phantom and no uncovered commands (#869 class)`（允许清单为空）；`Shell command ids all have help knowledge` | 引入任何新 workbench 命令（同提交补条目） |
| CLI 文档表 | `sicnu_geo_rs_cli` 的子命令面 | **手工维护** | 手工编辑 `docs/headless/README.md` 的命令表 | `docs/headless/README.md` | `the documented CLI command table matches the implemented surface` | CLI 增删子命令或参数之后 |
| 实验室文档 | `data/labs/*.lab.json`（LabSpec） | `scripts/gen_lab_docs.py`（`HAND_WRITTEN` 白名单永不覆盖） | `python3 scripts/gen_lab_docs.py`；校验：`python3 scripts/gen_lab_docs.py --check` | `docs/labs/README.md` + `docs/labs/<lab_id>.md` | `Generated lab documentation is in sync (zero diff)` | 改 LabSpec（产物、判分意图）之后 |

## 非生成物的手工数据（同属本检查链）

| 文件 | 校验 | 修复方式 |
| --- | --- | --- |
| `data/benchmarks/spatial_scientist_tasks.json` 的 `host` 字段 | typed int ∈ {0=TaskPanel, 1=Workspace}（#2314 校验器 `workflowDefinitionFromJson`）；`check_derived_freshness.py --only benchmark-host-typing` | 把字符串形态改为对应整数（数据编辑） |
| `pi/exp-rs-spatial.ts` 的 `EXP_RS_TOOL_CATEGORIES` | 与 MCP allow-list（`src/agent/tool_catalog/surface_registry.cpp`）一致，mission 在列；`check_derived_freshness.py --only pi-bridge-domains` | 桥接域列表补项 |
| `tools/X-UI-02/baseline.json` | `python3 tools/X-UI-02/check_theme_scaling_bypass.py`（计数精确相等） | 债务清偿/新增时同步基线（同提交） |
| i18n 字符串审计基线 | `python3 scripts/audit_i18n_strings.py --files tests/fixtures/i18n_audit_files.txt --gate tests/fixtures/i18n_string_baseline.json --selftest` | 扫描器误报 → 修扫描器分类（如对象名查找豁免）；真实违规 → 改源串 |

## 再生成顺序（类别之间有依赖）

1. **帮助条目**（`data/help/commands.json`，手工）→ **帮助参考页**（生成器）→ **契约图快照**。
   契约图把 `commands.json` 里的每个条目收成 `help_topic` 节点，并向对应命令连一条
   `command_help` 边：先补条目再生成快照，否则快照会立刻二次漂移。
2. **算法能力元数据**（顶层 + capability/）→ **科学配方**。配方编译经
   `SidecarOperatorCatalog` 读取 `data/processing/algorithm_meta` 与 `data/agent/capabilities`，
   sidecar 变化后必须复跑配方门禁（`ctest -R 'drift-free'`）。
3. 全部做完后跑一次 `python3 scripts/dev/check_derived_freshness.py` 收口。

## 已知陷阱

- **`sicnu_geo_rs_cli --export-catalog <dir>` 目前在 master 上不可用**。该入口先做 fail-closed
  校验，而 59 个描述符里有 48 个的 `agentMetadata.taskFamily` 不在校验器的封闭词表
  `kKnownTaskFamilies`（`src/processing/framework/algorithm_descriptor_validator.cpp`）内，于是导出
  被整体拒绝（exit 6，`Catalog export refused`）。drift 测试的失败提示仍然指向这个入口。
  `catalog export <dir>` 子命令调用的是同一个 `AlgorithmMetaStore::exportCatalog`，输出逐字节
  相同，只是不带这道前置校验。词表与描述符以哪边为准是任务分类法的策略决定，需单独裁决；
  裁决之前顶层 sidecar 的再生成走 `catalog export`。
- 再生成前先导出到临时目录对照一遍（例如 `catalog export /tmp/x` 后 `cmp`），确认差异只落在
  预期文件上，再对仓库目录执行——五类生成器都是"整类重写"，对照能提前暴露格式化噪声。

## 注意事项

- **再生成必须是确定性的**：同一类别连续两次再生成的输出应逐字节一致；不一致说明生成器
  混入了时间戳/路径/排序不确定性，先修生成器再提交（本仓库的快照门禁按字节比对）。
- **树内无 CLI 的类别**（科学配方）用 `scripts/dev/regen_scientific_recipes.cpp` 按文档命令编译运行；
  不要为此新增构建选项或构建目标。
- `docs/generated/help` 与 `docs/labs` 的生成器都不会触碰人工内容：前者只在
  `SICNU_REGEN_HELP_DOCS=1` 下覆写，后者维护 `HAND_WRITTEN` 白名单。
- ctest 侧的新鲜度门禁需要对应测试二进制已构建（`cmake --preset linux-dev` 后按 target
  定向构建即可）；`check_derived_freshness.py` 对缺失的二进制报告 stale（附构建提示），
  绝不静默放行。
