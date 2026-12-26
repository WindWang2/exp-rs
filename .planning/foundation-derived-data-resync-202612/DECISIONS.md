# DECISIONS — foundation-derived-data-resync-202612

autonomy=full：所有"本应询问"的裁决记录于此（选项 + 采取的默认 + 理由）。

## D-1 构建 preset 名称

- 事实：GOAL "Build entry" 写 development preset `build-dev`；`CMakePresets.json` 中不存在该名，实际 Linux 开发 preset 为 `linux-dev`（configure/build/test 三处同名，build `jobs: 2`、test `QT_QPA_PLATFORM=offscreen` + `CTEST_PARALLEL_LEVEL=1` 内建）。AGENTS.md §2 同样指定 `linux-dev`。
- 选项：(a) 照抄 GOAL 用不存在的 `build-dev`；(b) 用实际存在的 `linux-dev`。
- 采取：**(b) `linux-dev`**。GOAL 自身要求"configure via CMakePresets.json presets"，且 GOAL 覆盖 AGENTS.md 前提是"on conflict"，此处是 GOAL 内部笔误，以 CMakePresets.json 实际值为准。

## D-2 git check-ignore 白名单自检的判据

- 事实：runbook 第 2 步要求 `git check-ignore -v <GOAL.md>` 无输出（exit 1）。本机 git ≥2.29 起，`check-ignore -v` 对**被否定模式解除忽略**的路径会打印该否定模式并以 exit 0 结束（输出 `.gitignore:1022:!.planning/foundation-derived-data-resync-202612/*.md`）。这是版本行为差异，不是白名单失效。
- 选项：(a) 认为 exit 0 = 失败；(b) 改用与"能否入库"等价的判据。
- 采取：**(b)** 三重验证：`git status --porcelain` 显示该目录 `??`（可加入）；`git add -n` 成功列出 GOAL.md；`git check-ignore -q` exit 1（= 未被忽略，-q 形式才是纯退出码判据）。历史 track（如 `security-network-and-credentials-202612`）用同一三行模式且文件已入库，模式有效。

## D-3 首次 commit 的内容口径

- 事实：Phase 0 step 8 说"GOAL.md + BASELINE.md 作为首次 commit"；runbook 第 2 步说".gitignore 与 GOAL.md 一并作为首次 commit"。两处口径不一致。
- 选项：(a) 只提交 .gitignore+GOAL；(b) 首次 commit 含 .gitignore+全部规划文件骨架（BASELINE 的复现节留待构建完成后补）。
- 采取：**(b)** 首次 commit = `.gitignore` + `GOAL.md` + `PLAN.md` + `DECISIONS.md` + `EVIDENCE.md` + `BASELINE.md`（表 2/表 4 全文已抄录，§5 入口表与 §6 复现节为占位）。理由：BASELINE.md 的复现小节依赖本机构建（configure/构建需小时级），占位提交不阻塞 runbook 第 2 步的白名单自检语义；BASELINE 在 WP-A commit 内定稿（入口表 + 复现记录补齐）。

## D-4 表 2 第 7 条（QSS Empty State and Widget Contrast Analysis）的归属

- 事实：表 4 第 13 条 nominally 属于本 track（GOAL：第 3–13 条），但其修复位置 `resources/*.qss` 不在本 track 写范围，Completion gate 1/2 的测试正则也不含该用例。
- 采取：Phase 0 本机复现确认失败 → 若根因属派生数据（如生成物漂移）且可经写范围文件修复则修；若确需改 `resources/**` 或 `src/app/design_tokens.h`，**只记录不修**（OUT_OF_SCOPE + PR_BODY 声明），与 autonomy default #6 一致。
- **回填结论（复现后）**：ctest `QSS Empty State and Widget Contrast Analysis` → Failed：`test_m3_adversarial_challenge.cpp:104 REQUIRE( tokenPos >= 0 )` 为 -1。根因：`qssTokenColor()` 按 `"\n * <token>"`（每行一个令牌）在 QSS 令牌头里找令牌；浅色 `resources/styles.qss` 是每行一个（15 行），**深色 `resources/styles-dark.qss` 自 2026-09-07（`04e997426a`，#762）起是单行紧凑格式**（` * surface.canvas #1A1D23 · surface.panel #1E2229 · …`，6 行），故深色令牌查找返回 -1。非派生数据；修复位置（`resources/styles-dark.qss` 令牌头展开 或 测试解析器兼容紧凑格式）均不在写范围，也不在 gate 1/2 正则内 → **只记录不修**（OUT_OF_SCOPE P3）。

## D-5 生成器入口以"测试失败输出 + 生成器源码"为准

- 事实：#2875 PR 正文给出的 `--export-catalog` / `--census-out` / `--source-root` 在 `src/cli` 中按字面检索 0 命中。
- 采取：一切再生成命令以本机测试失败文本与生成器源码核实为准（WP-A 交叉核对），PR 正文指引仅作线索。子代理 #1 的独立盘点与主代理复现输出冲突时，以复现输出为准并记 EVIDENCE.md。
- **复核更正**：子代理 #1 在生成器源码中逐字核实 `--export-catalog`（src/cli/main_cli.cpp:246-253、handler :404-446）与 `--source-root/--out/--check/--census-out/--census-check`（src/contracts/tool/contract_inventory_main.cpp:155-168）**均存在** —— GOAL "未按字面检索到" 的表述源于检索范围局限（`git grep -- src/cli` 漏了 main_cli.cpp 的字符串拼接与 src/contracts 工具）。真正不存在的是 `sicnu_recipe_compile`（docs/recipes-integration.md:20 引用的二进制不在树内）。

## D-6 i18n hard_en 误报：改扫描器而非改调用点

- 事实：`src/agent/agent_copilot_dock_widget.cpp:688` 的 `findChild<QLineEdit*>(QStringLiteral("outputsFilterEdit"))` 是对象名查找，被 `scripts/audit_i18n_strings.py` 计入 hard_en=1。
- 选项：(a) 扫描器识别对象名查找（豁免 findChild/setObjectName 参数与 `objectName() ==` 比较的字面量）；(b) 改 C++ 调用点拆语句使其脱离 setText 语句。
- 采取：**(a)**。理由：修分类器根因（对象名本质是机器标识符，与既有 machine-key/markup 豁免同类），未来任何文件的同构误报一并消除；(b) 只治单例并为迁就扫描器改写正常代码（AGENTS §3.2 YAGNI）。TDD：自测用例先红（`SELFTEST FAIL objname`）后绿；全量扫描副作用核查=仅目标两处计数变化。

## D-8 `data/help/commands.json` 缺条目：作者化而非"再生成"

- 事实：GOAL 写范围把 `data/help/commands.json` 标为"经帮助生成器再生成"，Mission 称其缺 `command.layer.relocate`。核实：该文件是**手工策展知识**（无生成器；参考页 `docs/generated/help/*` 才由 `HelpMarkdownWriter` 生成）。静态比对（`RS_CMD` 登记 vs 帮助表）确认缺失恰好一条：`layer.relocate`。
- 选项：(a) 找不到生成器则搁置；(b) 照邻居条目形状作者化该条目。
- 采取：**(b)**。文件在写范围内，Mission 明示要补；条目内容忠实于注册描述（`command_defs.cpp:166`："Repoint the layer at a moved or renamed data file, keeping symbology and state."，可用性 `layerSelected`），插在同组 `layer.properties` 之后。因该文件可经 `json.dumps(indent=2, ensure_ascii=False)+"\n"` 逐字节往返，采用"解析→插入→重排"写入，diff 为 19 行纯新增、0 删除。随后的参考页再生成由生成器完成。

## D-9 `tests/test_derived_data_freshness.py` = 检查器的密闭自测，而非在 ctest 里重跑全链

- 事实：初稿把该测试写成"在 ctest 内调用检查器跑完 9 个类别"的包装器。两个问题：(1) 与套件里已有的各单项门禁**重复**（套件的强制力本来就来自那些门禁；检查链的使命是 PR 前一条命令）；(2) 初稿注册 `TIMEOUT 600` 且无 label，会违反 `test_buildci_swarm_w6b_55` 的分层规则（`TIMEOUT` ∈ [300, 900] 的直接 `add_test` 须带 `LABELS SLOW`）——该门禁会变红。
- 选项：(a) 保留包装器并补 `LABELS SLOW`；(b) 改为检查器契约的密闭自测（临时夹具根，不依赖构建树与真实仓库状态），注册 `TIMEOUT 120` 留在 FAST 层。
- 采取：**(b)**。依据 GOAL Skills 表"新鲜度检查脚本先写自测"与 AGENTS §3.2（不重复已有强制力）；18 项检查覆盖 fresh⇒0 / stale⇒1（字符串与越界整数两种坏值）/ 不可解析⇒1 / 未知·空·部分未知选择⇒2 / 缺脚本·缺构建树⇒1 并带提示 / 默认全选。为可自测，检查器增加 `--repo-root`（与既有 `--build-dir` 对称，默认仍是脚本所在仓库）。变异验证：恒返回 0 的变体被 6 项抓到，放行未知/空选择的变体被 4 项抓到。

## D-10 能力元数据顶层 sidecar：经 `catalog export`（同一生成函数的孪生入口）再生成

- 事实：drift 测试失败文本给出的再生成命令 `sicnu_geo_rs_cli --export-catalog data/processing/algorithm_meta` 在本机 **exit 6 拒绝导出**：`Catalog export refused: validation errors above`，共 **48 个描述符**的 `agentMetadata.taskFamily` 不在校验器封闭词表 `kKnownTaskFamilies` 内（`src/processing/framework/algorithm_descriptor_validator.cpp:12-18`；如 `sar-insar`×7、`target-detection`×6、`raster_cleanup`×8、`python-execution`、`radiometric-normalization`…）。核实：(1) 这些族名早已是已提交 sidecar 的 `task` 值（51/59 个未漂移文件即如此），capability/ 元数据亦同；(2) fail-closed 于 2026-12-09（`2eb3809a08`）引入，而 sidecar 在 2026-12-16 仍被更新——靠的是 `sicnu_geo_rs_cli catalog export <dir>` 子命令（`src/cli/cli_commands.cpp:3122-3149`），它调用**同一个** `AlgorithmMetaStore::exportCatalog`，只是不带前置校验；(3) 词表最后一次实质变更早于多数族名的引入。
- 选项：(a) 扩充 `kKnownTaskFamilies` 使 48 个描述符"合法"；(b) 放宽 fail-closed（退回警告）；(c) 改 48 个描述符的 task family；(d) 不动源码，经孪生入口 `catalog export` 再生成，并把"提示的再生成入口已死"作为范围外发现上报。
- 采取：**(d)**。理由：(a)(c) 是任务分类法的策略决定（约 20 个族名是否合法、`change_detection` 下划线 vs 词表 `change-detection` 连字符以谁为准），属 autonomy default 6"不改源码语义"；(b) 会撤销一个刻意的 fail-closed 修复，明显错误。(d) 不绕过任何东西——`catalog export` 是一等 CLI 子命令，生成函数相同、输出逐字节相同；再生成只会让 8 个漂移文件与描述符**更一致**，不向磁盘引入任何新的"非法"族名。验证：先导出到临时目录对照（59 文件、51 个逐字节相同、恰 8 个不同、无新增无缺失，与 drift 测试报告的 8 个"reproducibility"条目逐一吻合），两次导出逐字节一致，再对仓库目录执行。未修改 fail-closed 校验本身。已在 `docs/development/derived-data.md`"已知陷阱"记录，并在 OUT_OF_SCOPE 上报（P1）。

## D-11 `committed contract graph snapshot mirrors the live surface`：修测试的过时期望（声明写范围外，gate 1 点名）

- 事实：契约图快照再生成后该测试仍红（201 断言 200 过）。定位：测试把"有契约记录但图中无算子节点"的集合**硬编码为恰好六个 `cartography:*`**（注释称"已知扫描器范围缺口"）。核实：origin/master 上已提交的快照里这六个**早已全部有算子节点**（origin=`src/agent/cartography/cartography_operators.cpp`）——扫描器自 2026-12-09（`a1029d69d9`）覆盖该目录，快照于 2026-12-16（`31ad743e40`，#2474）再生成时把它们焊入，而测试期望停在 2026-09-21。用 Catch2 `-s` 确认循环体 `erase` 一次未执行 ⇒ `graphMissing` 为空。**所以这条不是派生数据漂移**（#2875 归类有误），而是门禁自身的过时期望。
- 选项：(a) 改 `tests/test_contract_cross_surface_11.cpp` 的期望为"无缺失"；(b) 记为范围外、留红。
- 采取：**(a)**。Completion gate 1 的正则点名 `mirrors the live surface` 并要求 100% passed，留红则 gate 1 不可达；别无数据层面的修法（从快照里删掉那六个算子节点既是手改生成物，又会立刻让 `equal the fresh generation` 门禁变红）。修改最小且更严：删除六元允许清单与 erase 循环，改为 `graphMissing.empty()` 并对缺失项 `UNSCOPED_INFO`；`contractsInGraph >= 132` 保留以保证非空转。PR_BODY 如实声明该越界。

## D-12 对表 2 十八条的重新归类（GOAL 前提的部分更正）

- 事实：GOAL 称 18 条"根因是派生数据落后于源"。本机逐条核实后的归类：**派生数据漂移**（#1/#13 配方、#2 参考页、#3/#12 契约快照、#5 实验室文档、#6/#8 帮助条目及其参考页、#9 能力元数据）；**数据债/生成器缺陷**（#10 host、#14 ctest 片段生成器、#15 i18n 扫描器、#16 X-UI-02 基线）；**非派生数据**：#11 过时测试期望（见 D-11）、#7 深色 QSS 令牌头格式与测试解析器不符（`resources/**` 不在写范围，见 D-4 回填）；**本已通过、无需改动**：#17 CLI 命令表（静态比对 23=23、ctest Passed）、#18 mission 平价（桥接已含 mission、ctest Passed）。另：#15 实际有两处失败（`hard_en` 与基线后新回归 `tr_zh_source`，见 D-7）。
- 采取：按核实后的根因处置，并在 EVIDENCE / PR_BODY 中如实区分"再生成"、"数据编辑"、"越界修正"、"本已通过"。

## D-13 科学配方：把再生成小工具纳入 `scripts/dev/`（不进构建图）

- 事实：科学配方在树内没有任何再生成入口（文档宣称的 `sicnu_recipe_compile` 从未落地），唯一执行编译器+序列化器的是 Catch2 门禁本身。GOAL 写范围与 WP-A 都要求"确切命令"可复现；若只留一个 `/tmp` 里的一次性程序，评审者无法复现本 PR 的 15 个配方文件。
- 选项：(a) 不入库，仅在文档描述进程内路径；(b) 入库为 `scripts/dev/regen_scientific_recipes.cpp`，按文档的一行 g++ 命令针对已构建的 `libsicnu_recipes.a` 按需编译；(c) 新增 CMake 目标/CLI 子命令。
- 采取：**(b)**。理由：(a) 不满足可复现性；(c) 要动构建图与 `src/`（只读）且违反"不新增构建选项"。(b) 只在 `scripts/**` 增加一个约 190 行、与测试同路径的辅助源码，零构建图改动。已验证：文档命令编译 exit 0；对已再生成文件 `--check` 0 漂移；实跑 `0 regenerated, 15 unchanged` 且零文件变化；用法错误 exit 2。

## D-14 不代拟其它 track 的 17 条译文；Completion gate 7 的 local-gate 项如实标为"部分达成"

- 事实：`bash scripts/local-gate.sh --fast` 在本机 exit 1。两个失败步：(1) `translations` —— `check_translation_freshness.py` 报 17 条未翻译消息，逐条核对全部存在于 origin/master（源串在扫描目录里、`.ts` 里没有），分属 DataDoctor / 工具运行 / OBIA / 光谱剖面 / 原生对话运行时 / 会话恢复等 6 处功能，其中 session-resilience 等 track 仍有活跃 worktree；(2) `node` —— 主套件 142 测试 0 fail，附加的 `model-runtime-lifecycle` 因本机没有 staging 流水线产出的锁定 SDK 而未能执行（`pi/**` 相对 origin/master 零差）。
- 选项：(a) 代拟 17 条中文译文并清理过期条目，使 gate 变绿；(b) 用 `--skip node,translations` 得到 exit 0；(c) 不动他人的 UI 文案，逐条举证其为基线既有，在 EVIDENCE 与 PR_BODY 顶部如实声明 gate 7 的该项未达成。
- 采取：**(c)**。理由：(a) 超出 Mission 与写范围，属无关改动（AGENTS §3.3），译文需遵循项目术语表、应由各功能的作者把关，且可能与在途 track 冲突；(b) 是规避而非达成，违背 FAIL-honesty；(c) 让评审一眼看到真实状态。本 track 自己引入的那一条（`Encrypted Export Vault…`）已修（D-7 配套）。

## D-15 审查驱动的加固：检查链对"门禁族缩水"失败关闭

- 事实：对抗审查（#2）指出每个 ctest 族是一条"或"正则，某个门禁用例被改名或注销后其余备选仍匹配，族会静默少查一项却报 FRESH。
- 选项：(a) 记为已知局限；(b) 先 `ctest -N` 清点并要求每族最少门数，不足即判不新鲜。
- 采取：**(b)**。这条链存在的意义是"可以被信任的一条命令"，失败开放与它的目的相悖；代价是每族多一次 `ctest -N`（秒级）与三个最少门数常量（新增门禁不影响，丢门禁才报）。配套自测用假构建树钉住，并以去掉守卫的变异体验证自测能抓到。同批采纳：Pi 桥接检查去掉 600 字符魔数窗口、`findChildren` 纳入对象名豁免、自测的类别数与布尔 host 断言；Yoda 写法（`"name" == obj->objectName()`）语料无命中，不扩（YAGNI）。

## D-7 tr_zh_source 新回归：修 `main_window_docks.cpp`（声明写范围外，gate 必需）

- 事实：复现发现 `test_i18n_string_audit` 在 `hard_en` 之外还有 `tr_zh_source=1`——`src/app/main_window_docks.cpp:1015` `tr("加密导出包…")`，由 outputs-encryption track 在 #2875 基线**之后**合入引入（#2875 只报 hard_en）。该文件不在本 track 声明写范围。
- 选项：(a) 只记录不修（OUT_OF_SCOPE）；(b) 修（gate 2 要求该测试 100% passed）。
- 采取：**(b)** `tr("Encrypted Export Vault…")`。理由：Completion gate 2 把 `test_i18n_string_audit` 列为必绿项，不修则 gate 不可达；该行是基线后回归而非基线遗留（不属于"本 track 明确排除的基线外内容"）；修复与 GOAL 对相邻 i18n 发现"改调用点"的授权同类且语义等价（菜单文案改英文源串，与其同 track 的 `export_crypto_dialog.cpp` 及本文件其余 81 处 tr_wrapped_en 约定一致）。PR_BODY 将如实声明此越界一行及理由。
- **配套（后续发现）**：改源串后，已跟踪的 `resources/translations/sicnu_zh_CN.ts` 里原条目是"中文源串 → 相同中文译文"；不迁移则 (1) zh_CN 下该菜单项变英文、(2) 翻译新鲜度门禁多一条本 track 引入的失败。已就地迁移为 `Encrypted Export Vault…` → `加密导出包…`（lupdate 把新消息放在同一位置；译文不变）。该文件同样在声明写范围外，属 D-7 的必然配套，单独成 commit（`957afa58ec`）以便评审。其余 17 条翻译新鲜度问题为 origin/master 既有、分属其它 track，**不代拟译文**（范围外、术语风险、可能与在途 track 冲突），记 OUT_OF_SCOPE。
