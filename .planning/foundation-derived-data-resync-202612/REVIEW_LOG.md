# REVIEW_LOG — foundation-derived-data-resync-202612

Phase 6 交叉复核。三只只读子代理（GOAL 上限 3 只）：#1 = Phase 0 基线审计（生成器入口盘点），#2 = Phase 6 对抗审查，#3 = Phase 6 Standards/Spec 审查。三者均不修改任何文件；主代理承担 100% 实现与判断，并逐条处置发现。

发现级别口径：P0 = 错误/危险，合并前必修；P1 = 真实缺陷，应修；P2 = 应修，不阻塞；P3 = 细节。状态：`已修复` / `已说明`（不改的理由成立）/ `未修-范围外`。

## 审查 #1 — Phase 0 基线审计（生成器入口盘点）

**职责**：独立盘点五类派生物与五项数据债的生成器入口，核对 #2875 的根因归类。

**结论与被主代理采纳的更正**：

| 发现 | 价值 | 处置 |
| --- | --- | --- |
| 科学配方在树内**没有任何再生成入口**（文档宣称的 `sicnu_recipe_compile` / `recipe_compile_main.cpp` 从未落地），唯一执行编译器+序列化器的是 Catch2 门禁 | 纠正了 GOAL"经配方编译器再导出"的假设 | 以镜像测试路径的工具完成再生成，并把工具纳入 `scripts/dev/`（DECISIONS D-13） |
| `--export-catalog`、`--source-root`、`--census-out` 等 flag **确实存在**（分别在 `src/cli/main_cli.cpp:246-253`、`src/contracts/tool/contract_inventory_main.cpp:155-168`） | 更正了 GOAL"未按字面检索到"的表述（检索范围漏了 `main_cli.cpp` 与 `src/contracts`） | DECISIONS D-5 回填 |
| `data/help/commands.json` 是手工策展知识而非生成物 | 决定了该类别是"作者化条目"而非"再生成" | DECISIONS D-8 |
| Pi 桥接在本分支**已含** `mission`；真实缺口另有所在 | 提示 #18 可能已免修 | ctest 确认 #18 Passed，未改 `pi/**` |
| `host` 的合法取值：`enum class HostKind { TaskPanel, Workspace }`，JSON 为 int 0/1 | 给出数据修正的权威词表 | 8 处 → `0` |
| X-UI-02 基线须精确相等；`SicnuCatchAddTests.cmake` 的占位注册是设计行为，套件里出现占位说明某处 discovery 失败 | 定向了复现路径 | 分别以数据编辑与片段生成器修复处置 |

**遗漏**（主代理复核时补上）：盘点未发现 `catalog export` 孪生入口与 `--export-catalog` 的 fail-closed 差异（D-10 由主代理在再生成被拒后定位）。

## 审查 #3 — Standards / Spec（AGENTS.md 四准则 + Completion gate 逐条）

**职责**：逐文件判定 3.1–3.4 四准则；独立复核 Completion gate 1–9；核对规划文件约定与资源纪律。

**准则判定**：3.1（先想后写）满足；3.2（简洁/YAGNI）满足——600 s 全局预算是 GOAL 资源规则的直接实现而非镀金，`--repo-root`/`--build-dir` 均被自测消费，无未用参数；3.3（外科手术式改动）满足，越界四处均有 DECISIONS 条目；3.4（验证）满足——每处代码改动都有可运行的验证器。

| # | 级别 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- |
| 3-a | P2 | `tests/test_derived_data_freshness.py` 断言了 `"No such file"` 这一平台相关报错文本，而该测试在 Windows 上也无条件注册 | 改为断言 `ok is False` 且解释器回显的脚本名出现在输出中（CPython 在所有平台都会打印打不开的文件路径） | 已修复 |
| 3-b | P2 | local-gate 的第二个失败步 `node` 在审查时未在 EVIDENCE 中归类 | 已补：主套件 142/0 fail；lifecycle 测试因缺 staging SDK 未能执行；归因证据 = `pi/**` 相对 origin/master 零差 + 断言只读未设的环境变量 | 已修复 |
| 3-c | P3 | i18n 豁免的"窄"未被自测钉住：夹具只把变量传给 sink，没有断言"同一语句里的真实 copy 字面量仍计为 hard_en" | 自测夹具增加一条 `other->setText("Export")`，断言 `hard_en == 1`（原为 `!= 0`） | 已修复 |
| 3-d | P3 | `--only ''`（显式空串）被当作"全选"，与"空选择拒绝通过"存在措辞歧义 | `--only` 默认改为 `None`：只有省略 `--only` 才全选，显式空值退出 2；自测新增一条（19/19） | 已修复 |
| 3-e | P3 | 再生成工具先解析选项后检查参数个数，`regen --check`（漏写根）报出误导性的"artifacts dir missing: --check/…" | 先检查 `argc`，并拒绝以 `--` 开头的根 | 已修复 |
| 3-f | P3 | 序列化器向已提交的配方输出尾随空白（`"key" : ⏎[`），`git diff --check` 会标出新增的此类行 | 生成物不手改（字节级门禁）；origin/master 的 15 个文件皆为该形态；改序列化器需另立 track | 已说明 |

**Completion gate 独立复核**：gate 1、2（审计日志，逐条核对用例名与通过状态，无 Not Run / Disabled / Skipped）、3、4、5、6、9 → **MET**；gate 7 → **PARTIALLY MET**（`.github` 零差 ✓；local-gate exit 1，两个失败步均为基线既有/环境前置）；gate 8 → 待本文件定稿。审查确认：gate 2 正则 `mission family` 以非锚定方式匹配现用例名；`ctest -R '_derived_'` 在构建树中只匹配 `test_derived_data_freshness`；文档 `derived-data.md` 中的每条命令都与源码逐一核对无误；`docs/development`、`.gitignore` 白名单三行模式、无新增构建目录/依赖/FetchContent 均符合约定。

**未由审查独立验证的项**（审查受"不得构建/不得跑 ctest"约束）：gate 1/2 的实跑（以本 track 保存的日志为准）、`--export-catalog` 的 48/59 计数（主代理实跑所得）、波及面三条基线失败在 master 上的复现（w6b_55 与 QSS 两条已由审查对 origin/master 只读核实；help 解析一条由主代理以"合成输入 + 宿主 Qt 版本"归因）。

## 审查 #2 — 对抗审查

**职责**：尝试攻破再生成输出的确定性、工具修复的语义、人工内容保留、`catalog export` 裁决、命名冲突、检查链的失败关闭，以及写范围。

**结论**：**0 P0 / 0 P1 / 0 P2 / 9 P3**。审查独立完成了配方重编译对照（`checked 15 artifact(s): 0 drifted`）、i18n 扫描器在 92 文件语料上的基线版 vs HEAD 版前后对比（唯一差异即预期的 `agent_copilot_dock_widget.cpp` hard_en 1→0）、再生成文件逐行环境泄漏排查（0 命中）、8 个 sidecar 的 `task` 值新旧对比（无新族名）等验证。

| # | 级别 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- |
| 2-a | P3 | gate 4 的 `ctest -R '_derived_'` 还会命中无关的既有目标 `test_r23_b_derived_output_roles`（R23-B 的 derived output.format 门禁） | 已在 EVIDENCE"Completion gate 4"记录：该目标未构建时 Catch2 会登记必然失败的 `_NOT_BUILT` 占位；构建后 4/4 passed。gate 正则出自 GOAL，不改动 | 已说明 |
| 2-b | P3 | 检查链每个 ctest 族是一条"或"正则：某个门禁用例被改名或注销后，其余备选仍匹配，族会**静默少查一项却报 FRESH** | 先 `ctest -N` 列出选择并要求每族最少门数（配方 2、能力元数据 2、帮助面 4），不足即报 `family shrank`（不新鲜）；自测新增假构建树用例；去掉守卫的变异体被自测抓到（21/22） | 已修复 |
| 2-c | P3 | 自测对类别数只断言 `>= 5`；未钉住布尔型 host 被拒；文档仍写 18 项 | 默认选择改为与检查链自身类别表逐项相等；新增 `True` host 用例；自测 22/22，规划文件同步 | 已修复 |
| 2-d | P3 | lab12 配方的 `teaching_origin.prerequisite_knowledge` 同时含 `lab1_image_enhancement（空间滤波概念）` 与 `lab01_image_enhancement（空间滤波概念）` | 主代理核实：前者来自 D3 源 `data/labs/lab9_sar_processing.labspec.json:10`（少了 0 的拼写错误），后者来自封装 `lab12_sar_processing.lab.json:18`，编译器合并后不去重。生成器如实输出，**不手改生成物**；记 OUT_OF_SCOPE | 未修-范围外 |
| 2-e | P3 | 对象名豁免未覆盖 `findChildren<T>(`，也不覆盖 Yoda 写法 `"name" == obj->objectName()` | `findChildren` 已补（`findChild(?:ren)?`；见下方"自查发现的缺陷"）；Yoda 写法语料无命中，不扩（YAGNI） | 部分修复 / 已说明 |
| 2-f | P3 | Pi 桥接检查用 600 字符魔数窗口（照搬平价测试） | 改为读取 `process.env.EXP_RS_TOOL_CATEGORIES ?? "…"` 之后的默认列表并按逗号取成员；声明形态变了则报不新鲜 | 已修复 |
| 2-g | P3 | 规划文件未提交、REVIEW_LOG 为骨架 | 已随收尾提交；本文件即定稿 | 已修复 |
| 2-h | 信息 | 配方 `intent`/`modality` 变粗看似内容丢失 | 审查已核实为编译器的封闭词表行为（`recipe_compiler.cpp:45-101`），旧字节是旧版编译器的产物——确属漂移 | 无需处置 |
| 2-i | 信息 | 区间实为 8 个 commit 而非 7 个 | 多出的是规划首提交 `b8ee6e7536`，内容在声明范围内 | 无需处置 |

**自查发现的缺陷（审查引出、由自测拦下）**：为 2-e 扩展正则时，第一版写成 `findChildren?`，其含义是 `findChild` + `re` + 可选 `n`，只匹配 "findChildre"/"findChildren"，**把单数形式弄丢了**。内置自测随即变红（`hard_en` 3，应为 1），改为 `findChild(?:ren)?` 后转绿；新用例写成无花括号的 `for`，使查找与 sink 落在同一条语句里，旧正则在同一夹具上计 2 处（证明用例有效）。该缺陷未进入任何提交。


## 发现汇总表

| 审查 | 级别 | 数量 | 已修复 | 已说明 | 未修-范围外 |
| --- | --- | --- | --- | --- | --- |
| #1 Phase 0 盘点 | 信息 | 6 | — | — | — |
| #3 Standards/Spec | P2 ×2、P3 ×4 | 6 | 5 | 1 | 0 |
| #2 对抗审查 | P3 ×7、信息 ×2 | 9 | 4（另 1 项部分修复） | 3 | 1 | |

P0 与 P1：三份审查合计 **0**。
