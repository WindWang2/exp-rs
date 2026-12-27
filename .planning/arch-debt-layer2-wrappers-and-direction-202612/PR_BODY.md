# refactor: 架构债务第二层 —— 删除摘要薄包装与验证转发层、operators→processing 单向化、接缝归位

> **未使用 CI，验收全部来自本地命令。** 本 PR 不读取任何 workflow 运行结果或 PR 检查状态；下文每条结论都对应 `.planning/arch-debt-layer2-wrappers-and-direction-202612/EVIDENCE.md` 里的一条本地命令与退出码。**不要合并**（按 GOAL：仅创建 PR）。

> **⚠️ 验证状态（先读）。** 本 PR 的完整绿色验证（全量构建、FAST 13156/13160、SLOW 106/115、local-gate）是在变基前的基线 `343362fdc4` 上做的。按 runbook 两次变基（先到 `17f3f48436`，push 前再到 `bcdc18da23`）之后，**master 自身此刻构建不过**——三处，全部在 #2993–#3001 拆库 epic 的文件里，本 PR 一个都没碰（诊断见"变基"一节）。因此变基后的验证分两态如实记录：① 原样提交的树：`libqgis_gui` 依赖锥以外全部目标构建通过；② 加三处**仅本地、未提交**的垫片绕过那三处之后（在 push 前的基线 `bcdc18da23` 上）：全量构建退出码 0，FAST 13167/13178、SLOW 105/115，`local-gate` 的 ctest 步骤因一条上游红测试失败（失败逐条归属见验收表）。垫片不在本 PR 里。

## 做了什么

承接 #2879（ADR 0218）在正文中如实留下的中间层与未动的债，四个工作包全部完成：

| WP | 内容 | 结果 |
| --- | --- | --- |
| **A** 删除摘要薄包装 | 三份只做转发的头（`faultlab/util/sha256.h`、`grader/grader_sha256.h`、`lab/sha256.h`）删除；17 个调用方文件直接使用 `sicnu::digest`（只改 `#include` 与命名空间限定） | `test_digest_unification` 及 8 个调用方既有套件全绿 |
| **B** 删除验证转发层 | `src/verify/`（11 个单行转发头 + `sicnu_verifier` INTERFACE 别名）整体删除；`src/verification` 成为唯一验证核心；`sicnu_verify_adapters` 与全部测试通道直接链接 `sicnu_verification` | 验证家族套件 100% 通过；`result_lattice` 接入点 7 个文件一个未少；新增 `test_verify_forwarding_removed` 用 `__has_include` 钉死旧路径 |
| **C** `operators → processing` 单向化 | 116 个文件迁移 / 2 个接缝抽取 / 包含方向门禁 | `src/operators` 下包含 `processing/` 的文件 **141 → 0**（487 条指令归零）；`check_includes.py --json --direction` 退出码 0 |
| **D** 接缝归位与文档 | `src/data/internal/network_probe.h` → `src/data/providers/data_source_probe.h`；`scripts/dev/README.md` 补 `check_includes.py`；模块映射再生成；ADR 0218 追加"后续"段 | `src/data/internal/` 下不再有该头 |

## WP C 的形态（最需要审的部分）

**声明搬到消费它的层，实现留在原处、链接边不变：**

- 99 个算法契约头 → `src/operators/algorithms/**`，1 个特征契约头（`feature_cube.h`）→ `src/operators/features/`（含级联头 `band_math_ast`、`band_math_simd`、`registration_types`）
- 6 个 gdal/栅格 I/O 头 → `src/data/raster/`
- `resource_estimation.h`、`runtime_paths.h`、`json_params_converter.h` → `src/operators/framework/`
- `scientific_contracts.{h,cpp}` → `src/data`（命名空间 `sicnu::processing::contracts` → `sicnu::contracts`；`contracts` 模块刻意不依赖 Qt，所以没有落到那里）
- **4 个头再往下落一层**（见"评审发现并修复的问题"第 1 条）：`math_utils.h`、`nodata_utils.h` → `src/data/raster/`，`tool_path_manager.h` → `src/data/`，`portable_random.h` → `src/platform/`
- `contract_inventory` 工具 + 目标 → `src/cli`（`contracts` 是 L0，不该上行包含算子注册表）

**两处确实需要 processing 运行时服务的链路，抽成接缝而不是搬实现（autonomy default #2）：**

- `src/data/output_commit_seam.h`：算子面向抽象的 `OutputCommitSeam` 编程，`sicnu::OutputCommitter` 实现它（方法、信号、行为不变）
- `src/operators/framework/rs_atomic_provider.h`：算子层只枚举 `RSOperator`，由 processing 侧注册表包成 `RsOperatorAdapter`。只存回调、`initialize()/reset()` 时拉取的时序与 #707 的锁纪律原样保留

**方向门禁**并入 `check_includes.py`：低层不得包含高层；同层双向包含按违规；默认启用。它现在看得见两类以前看不见的包含（见"评审发现并修复的问题"第 1、2 条）：被唯一模块公开面认领的无主头，以及经 `$<TARGET_OBJECTS:…>` 组合进聚合库的 OBJECT 子目标的源文件。当前树上没有任何弃权。

**一个必须说清的结果**：两个同层模块之间的包含方向**翻转**了——`operators → processing` 141 个文件 / 487 条归零，`processing → operators` 从 9 个文件 / 12 条变为 131 个文件 / 187 条（实现侧引用声明）。这是同层单向、合法，也正是 GOAL 所述"抽到 `operators` 自己的公开头"的形态；但它意味着算法契约头现在归属于 `operators` 模块而 processing 不声明对它的依赖（只有头、无链接边）。更干净的长期归宿是一个独立的低层契约模块——见"§6 留待后续的债务"。

## 评审发现并修复的问题

三份只读审查（`.planning/…/REVIEW_LOG.md`）在提交的树上找到了一处 **P1**，提交 PR 前已修复并有复测：

1. **本轨自己造出了一对同层双向 `analysis ↔ operators`，而门禁看不见。** master 上 `analysis` 包含 5 个 `processing` 文件、0 个 `operators` 文件；WP C 把 `analysis` 消费的 4 个 processing 头搬进 `src/operators/`，而 `operators` 本来就包含 `analysis`（6 个文件）。门禁之所以没响：无源文件目录下的头没有归属，对它们的包含只进了一个计数器，从不进入模块对的统计。修复分两半——门禁现在把"被唯一模块公开面认领的无主头"归属到该模块再判方向（补单元测试）；4 个头按"下移到双方都依赖的低层模块"落地（见上），`analysis` 新增一条下行声明边 `analysis → data`。复测：`analysis → operators` 0，`analysis → processing` 0，`analysis → data` 4 个文件。
2. **变基后门禁在 master 自己身上是红的。** 上游 #2993–#3001 把各库拆成了未登记的 OBJECT 子目标，聚合库不再直接列 `.cpp`，`check_includes.py` 的"源列表归属"规则找不到任何源文件：在 master `17f3f48436` 上实测退出码 1（229 处"私有包含"、488 个无归属文件），`include_root_policy` 通道在 master 上即已失败。本 PR 让归属规则跟随 `$<TARGET_OBJECTS:…>` 组合关系（含 `set` / `list(APPEND)` 变量展开，补 3 个单元测试），并为上游新增、被跨模块包含却未声明的 8 个头补上 `public_headers` 声明（最后一个——`dialogs/dialog_utils.h`——是 push 前第二次变基时，上游自己刚收紧的"同目录包含也判归属"规则暴露出来的）。结果：私有包含 0、上行 0、同层双向 0，退出码 0。
3. GOAL 的字面门禁命令 `check_includes.py --json --direction` 曾因两处弃权只能靠 `--deferred` 生效而退出 1；常设弃权文件改为默认加载后单独通过。变基后上游已把这两处站点都修掉，弃权文件随之删除，该机制保留但目前为空。
4. `src/explain` 的"禁止链接"守卫仍在匹配已删除的 `sicnu_verifier`，已改为 `sicnu_verification`，守卫重新有效。
5. 两篇验证文档（`docs/verification/README.md`、`INTEGRATION.md`）开头的权威声明仍把 `src/verify/` 写成生产实现；各加一段带日期的"已被取代"说明，旧声明保留为历史。
6. 其余为证据文本与格式：glob 事实（git pathspec 的 `*` 跨目录）、`result_lattice` 基线 7（非 6）、16 而非 20 个测试 TU、`digest.h` 中仍提到已删除的 `lab/sha256.h`（该文件只读，见 §6）、两处 CMake 列表的顺序与缩进、unittest docstring、弃权理由措辞。

## 变基到 #2993–#3001 时发生的事

本轨在 Phase 5–6 期间，上游合入了"Phase 0–7 域拆库"（8 个提交，102 个文件）。两边处理的是同一批上行站点、手法不同。处置原则：**同一站点以上游的修复为准，撤回本轨已无必要的搬动**；上游没碰的保留。因此下面的内容不在这个 diff 里，但曾出现在评审过的树上：

| 站点 | 本轨原做法 | 上游 #2993 的做法（保留） |
| --- | --- | --- |
| `operators`/`processing` → `core_bridge`（`radiometric_state.h`） | 头搬到 `src/data/raster/` | 词汇抽到 `platform/radiometric_vocabulary.h`，头留在 `src/core` |
| `agent` → `app_shell`（`design_tokens.h`） | 头搬到 `src/app/display/` | 两处上行包含改成本地调色板，头留在 `src/app` |
| `geospatial` → `processing`（STAC 发布读归档账本） | 账本声明切到 `archive_ledger.h` | 依赖倒置：processing 注册 `ArchiveColdCopyVerifier` 钩子 |
| `sdk` → `operators`（`plugin_interface.h`） | 前向声明 `RSOperator` | 同样是前向声明 |
| `python` → `core_bridge`、`agent` → `app_shell`（mission store） | 显式弃权 | 上游已修（`mission_value_types.h` 下沉；`sicnu_app_interface.cpp` 改编入 display） |

rebase 的两次停顿（WP B 一处、WP C 11 个文件）逐个按此原则解决；上游新增的 `src/app/help/help_guide_locale.h` 包含了已搬走的 `processing/framework/runtime_paths.h`，随头改写；上游用同目录写法 `#include "design_tokens.h"` 的 17 个文件在回退搬动时曾被写成带 `app/` 前缀的形式，变基树上的构建抓到后已恢复上游拼写。这段对账由主代理自审（GOAL 的 3 个只读子代理名额已用完），没有再经独立审查。

**master 自身的三处构建损坏（诊断，供上游修复；本 PR 没有改这些文件）：**

| 位置 | 现象 | 原因 | 修复方向 |
| --- | --- | --- | --- |
| `src/gui/CMakeLists.txt`（#3001） | `libqgis_gui.so` 链接：`QgsBrowserLayerProperties::…`、`QgsFeatureFilterWidget::…` 的 moc 符号重复定义 | `QGIS_GUI_PRIVATE_HDRS` 里列着 `qgsbrowserdockwidget_p.cpp`（一个 `.cpp`）；新的"孤儿头"循环把它原样放进 `QGIS_GUI_ORPHAN_HDRS`，聚合库自己编译它（它又 `#include "moc_…"`），而编译 `qgsbrowserdockwidget.cpp` 的 `rs_gui_layertree_browser` 已经 AUTOMOC 过同一个头；同时聚合库对孤儿头的传递包含也会 moc（如 `attributetable/qgsfeaturefilterwidget_p.h`），与 `rs_gui_attributetable_forms` 重复 | 孤儿循环只收 `.h`，把 `.cpp` 条目放进其所属域的子目标；并明确只由一个目标 moc 头文件式的 Q_OBJECT（例如聚合库 `AUTOMOC OFF`、孤儿头交给一个指定子目标） |
| `mission-runtime-gate/tests/test_mission_runtime_parity.cpp`（#2993） | 编译失败：`QJsonArray` 不完整、`objectKindToken` 未声明 | 依赖的传递包含随 mission 头文件改动消失 | 补 `#include <QJsonArray>` 与 `#include "app/workbench/object_identity.h"` |
| `tests/CMakeLists.txt`（#3000） | `test_active_view_host_data_context`、`test_active_view_host_viewport`、`test_r22_workbench_view_tree`、`test_r30_t06_group_zoom` 链接：`ActiveViewHost` moc 重复 | 这四个测试自己编译 `src/app/active_view_host.cpp`，而 #3000 又把它编进了 `sicnu_qgis_display` | 测试不再嵌入该源文件（或不再链接该库） |

push 前又按 runbook 变基了一次（到 `bcdc18da23`，57 个提交，含本轨此前避让的开放 PR #2882）：三处停顿都是双方在同一位置各自追加的内容（`.gitignore` 的两条 track 白名单、`tests/CMakeLists.txt` 的 `ci_gate_scripts` 与本轨的方向通道、`test_include_root_policy.py` 的两个测试类），两边全部保留；上游新增的 `tests/test_pi_p5_visible_rows.cpp` 引用了已搬走的 `gdal_dataset_wrapper.h`，随头改写。上面三处构建损坏在 `bcdc18da23` 上原样存在。

本地验证用的三处垫片分别是：`qgis_gui` 与那四个测试目标上的 `-Wl,--allow-multiple-definition`（重复的 moc 来自同一个头、内容相同），以及上表的两个 include。它们都带 `LOCAL VERIFICATION HACK` 标记，验证后已全部撤回。

## 变更面

- 相对变基基线 `bcdc18da23`：875 个文件，+3391 / −2173（重命名 117 / 新增 11 / 删除 15 / 修改 732）。push 时 master 已再前进 25 个提交（#2917、#2996），与本分支重叠的只有 `.gitignore` 与 `tests/CMakeLists.txt` 的追加区域
- `src` + `tests` 下 39 个文件（含新增文件）有 include、注释、路径字符串以外的改动；其余均为 include 改写、路径 pin、被搬文件自身路径注释
- 模块注册表：`processing` 公开头 147 → 36（#2879 §6 所记"146 个嵌套公开头"自然收窄）；`operators` 14 → 24；`data` 11 → 12；`depends_on` 仅新增 `cli → contracts` 与 `analysis → data`（都是头级别、无链接边）；`sicnu_verifier` 离开 `excluded_targets`；另为上游新增的 8 个跨模块头补了 `public_headers` 声明（见上第 2 条）
- `modules.py includes`（信息性报告）：`cross_module_includes` 1028 → 1183（4 个头从 `operators` 内部包含变成跨模块包含）；`violating_directives` 5 → 6——3 对都是基线即有的"头包含 + `digest.cpp` 直接编入、无链接边"（faultlab/grader/repair_planner → platform）。其中 grader 的指令数 1 → 2 是因为 WP A 把 include 从包装头移进了两个 TU

## 验收（逐条对应 Completion gate）

| Gate | 命令 | 结果 |
| --- | --- | --- |
| 1 薄包装删除 | `git ls-files 'src/*/sha256.*' 'src/*/grader_sha256.*'` | 输出仅 `src/preflight/sha256.h`——写权限外的包装头之一（见下注）；三份点名的包装头已不存在 |
| 1 | `ctest -R test_digest_unification -j1` 及调用方套件 | 全绿（`test_faultlab_params_r8` 在 ctest 发现下没有用例名，单独以二进制运行通过） |
| 2 转发层删除 | `git ls-tree -r --name-only HEAD -- src/verify` | 0 条 |
| 2 | `ctest -R 'test_verify_forwarding_removed\|test_verify_core_unification'`；验证家族 | 100% 通过；`result_lattice` 接入点 7 个文件 = 基线 7 |
| 3 方向 | `modules.py includes --json` 的 `operators → processing` 对 | `[]` |
| 3 | `check_includes.py --json --direction`（GOAL 字面形式，不传 `--deferred`） | 退出码 0：私有包含 0、上行 0、同层双向 0、弃权 0、陈旧弃权 0 |
| 3 | `python3 -I -B tests/test_operators_processing_direction.py` | OK（2 tests）。GOAL 写的 `-I -B -m unittest tests/…py` 形式在 Python ≥ 3.11 上结构性不可用（`-I` 隐含 `-P`，cwd 不在 `sys.path`），等价的两种调用均 OK，ctest 通道 `operators_processing_direction` 已注册并通过 |
| 4 注册表 | `modules.py check`；`ctest -R '^module_registry$'` | **变基后不满足，原因在上游**：该命令在 master `17f3f48436` 与 `bcdc18da23` 上同样退出码 1——同样的 108 条"library target … is not in any module"（#2993–#3001 新增的 OBJECT 子目标没有登记）。本轨没有增加任何一条；登记它们属于拆库 epic 自己的后续。变基前该命令在本轨树上为 OK（51 / 6 / 81 / 223） |
| 4 构建 | `cmake --preset linux-dev` + `cmake --build --preset linux-dev`（全量，-j2） | **变基后原样提交的树：不满足，原因在上游**——构建在 `src/gui/libqgis_gui.so` 链接处停止（见"变基"一节的诊断），其依赖锥以外全部构建通过。加三处仅本地的垫片后：退出码 0，`[5170/5170]`。变基前的树上为退出码 0（`[1495/1495]`） |
| 5 接缝与文档 | `ls src/data/internal/network_probe.h`；`grep -c check_includes scripts/dev/README.md`；模块映射再生成 | 不存在 / 1 / 由 `modules.py graph --format markdown` 生成，与注册表一致 |
| 6 行为不变 | FAST 标签全套（13178 条） | 垫片在位的变基树：13167 通过，11 条失败——4 条为此前的基线红，7 条为上游的红（`module_registry` 与 5 条 `build wiring drift` 是上游新门禁对着上游自己的欠账；1 条是 #2993 改了实现而测试未改），这些测试及其读取的文件与基线逐字节一致。变基前：13156 / 13160，4 条基线红 |
| 6 | SLOW 标签全套（115 条） | 105 通过，10 条失败：9 条与变基前完全相同（基线红 / 本机环境），1 条 `cli_history_export` 为上游在两次基线之间新引入——它在上一个基线上通过，测试与 run-history 源码与基线逐字节一致（逐条归属见 EVIDENCE） |
| 6 | `bash scripts/local-gate.sh --fast` | 垫片在位的变基树：退出码 1——configure / build / node / words / github PASS，**ctest FAIL**（gate 的 ctest 步骤跑 run-history 家族，其中的 `cli_history_export` 是上游红）与 translations FAIL（GOAL 的 Tests 行预先允许记录；`resources/` 相对基线 0 改动）；`--skip node,translations` → 仍因 ctest 退出码 1。变基前：退出码 1（仅 node、translations），`--skip` 后为 0 |
| 7 | `git diff --name-only origin/master -- .github` | 无输出 |
| 8 | 三份独立审查，P0/P1 = 0 | 见 `REVIEW_LOG.md`：#2 报出的 1 条 P1 已修复并复测；`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → 0 |

**Gate 1 注**：GOAL 的 glob `src/*/sha256.*` 里 git pathspec 的 `*` 跨目录，所以它在 master 上匹配 4 个文件——三份点名的包装头中的 `src/faultlab/util/sha256.h`（两层深）也被匹配到。按写权限删除三份之后，它仍命中 `src/preflight/sha256.h`；`planner/sha256_util.h`、`repair_planner/repair_sha256.h` 文件名不同、不被该 glob 匹配，同样还在（ADR 0218 D1 有意保留、各有活跃调用方、不在本轨写权限内）。Mission 与写权限点名的是三份，不是 glob 能匹配到的全部（DECISIONS D-002）。

## 未完成工作包

无。四个工作包全部完成。变基后不满足的验收子句有三条，原因与归属已写明：第 4 条的 `modules.py check`（上游 108 个子目标未登记）；第 4 / 6 条在**原样提交的树**上的全量构建（上游 `libqgis_gui` 链接损坏；加垫片后的结果见表）；第 6 条的 `local-gate.sh --fast` 在加垫片后仍因上游红测试 `cli_history_export` 而失败。

## 暂缓链路

Phase 0 预判的 `output_export.cpp` / `output_crypto.cpp`（开放 PR #2882）不在任何 `operators → processing` 包含链上，**没有因 #2882 而暂缓的链路**。

方向门禁**当前没有任何弃权**。本轨曾弃权的两处站点（嵌入式 Python 的 `SicnuAppInterface` 接缝、mission runtime store）在变基时已由上游 #2993 修复，弃权条目随之删除；`--deferred` 机制（站点 + 头 + 理由，站点消失即判失败，常设文件 `cmake/include-deferred.json` 存在时默认加载）保留给以后需要的人。

## §6 留待后续的债务

本 PR 不处理、如实留下：

- **master 自身构建不过**（三处，见"变基"一节的诊断与修复方向）；在它修好之前，任何基于 `17f3f48436` 的 PR 都只能在加垫片的情况下做全量验证
- **`modules.py check` 在 master 上是红的**：#2993–#3001 新增的 108 个 OBJECT 子目标没有登记进 `cmake/modules.json`（`module_registry` 通道因此失败）。本 PR 只补了 8 个头的公开声明，没有登记子目标——那需要拆库 epic 自己决定子目标与模块的对应关系
- **门禁对 OBJECT 组合的读取是文本启发式**：`composed_objects` 展开 `set` / `list(APPEND)` 变量但不求值 `if()`，条件未定义的子目标靠"接线里不存在"自然跳过；被两个模块同时组合的文件保持无归属而不是猜
- **算法契约头的归宿**：归 `operators` 模块、processing 不声明依赖（只有头）。长期应落到独立的低层契约模块，而不是两个同层模块互相知道对方的目录。本轨不新增模块
- **注册表 glob 的副作用**：`algorithms/*.h` 这类声明会把该目录下**未来新增**的任何头也认领为公开（名为私有的除外）。这是机制的属性，新增私有头时要显式命名
- **无主头的归属只在唯一认领时成立**：被多个模块认领的头（如 `src/app` 下的共享目录家族）仍不进入方向判定
- **`src/platform/digest.h:19` 的注释仍提到已删除的 `lab/sha256.h`**：该文件对本轨只读（接口不改、与 master 逐字节一致），下次改动时顺手修正
- **planner / preflight / repair_planner 三份摘要包装头**：写权限外，仍在使用
- **Qt 仍是 SHA-256 的第二个提供方**（layer1 D-023）
- `modules.py includes` 的 3 对 depends_on 闭包缺失（faultlab/grader/repair_planner → platform）
- #2879 §6 的其余项原样保留：`qgis_core` / `qgis_gui` 巨石、58 条前向引用、测试直接编译生产源码、共享声明目录下未配对头的归属
- **测试基础设施**：`sicnu_discover_tests` 用 `DISCOVERY_MODE PRE_TEST`，用例发现在 ctest 内部写共享的 `_tests.cmake` 且无锁——两个 ctest 并发（同一构建树上的两个 agent）会互相写坏（本轨实测踩到，已串行重跑）；某个 FAST 测试会把 `data/spectral/tools/__pycache__/` 留在源码树里；`test_faultlab_params_r8` 在 ctest 发现下没有用例名
- `sicnu::data::internal` 仍是公开探针接缝的命名空间（与真正留在 `internal/` 的 `source_provider` / `catalog_record_store` 共用，D-015）
- 本轨基线红的测试（FAST 4 条、SLOW 9 条），逐条归属见 EVIDENCE；均与本轨改动无关
- **基线上另有一批上游的红测试**（`module_registry`、5 条 `build wiring drift`、`llm settings … design tokens`、`cli_history_export`），同样逐条归属在 EVIDENCE；它们的输入与基线逐字节一致

## 超出枚举写权限、但已记录的改动

- **因文件移动/删除而必须修的引用**（layer1 D-011 先例，本轨 D-010/D-014）：被搬头的同目录/包含根相对 include（resolver 覆盖不到的形态）、源码契约测试的路径 pin、被搬文件自身的路径注释、`src/runtime` 的一处交叉引用注释、上游新增文件 `src/app/help/help_guide_locale.h` 的一行 include；`src/explain` 守卫列表里已删除的目标名
- **活文档**：路径 token 替换（`README.md`、`CONTEXT.md`、`docs/verification/CONTRACT_PLATFORM_9.md`、`docs/verification/SCIENTIFIC_CONTRACT_10.md`、`docs/processing/*`、`docs/temporal/ARCHITECTURE*`、`docs/math-utils.md` 的 include 示例、`docs/datasets/spectral-library.md` 的 API 标题）；两篇验证文档的带日期"已被取代"说明。历史记录（CHANGELOG、既有 ADR 正文、`docs/superpowers/`、review 账本）保持原样；ADR 0133 的一处改动已为此撤回
- **测试目标接线**：16 个测试 TU + 3 个插件宿主 TU 显式包含 `rs_operator.h`；方向通道注册在 `include_root_policy` 旁并使用框架钉死的解释器变量（我最初的注册方式违反了 `tests use the harness-pinned Python interpreter` 这条测试，已改）；`test_include_root_policy.py` 新增 6 个单元测试（认领头归属 3 个、OBJECT 组合 3 个）
- **模块 `CMakeLists.txt` 的源列表**：`scientific_contracts.cpp` processing → data（落在 `sicnu_data_core` 子目标）；`contract_inventory` 目标 contracts → cli；`rs_operator.cpp` / `rs_operation_logger.cpp` 曾试移入 `operators_core`，因后者依赖 `<QFile>` 而撤回
- **`check_includes.py` 的 `--deferred` 默认值**：未传时加载 `cmake/include-deferred.json`（存在才加载；显式传参仍可覆盖，显式路径不存在仍报错）
- **为上游新增的 8 个头补 `public_headers` 声明**（runtime ×2、plugins ×2、session ×2、display、agent 各 1）：它们的 TU 被上游移进新目标、又被别的模块包含，却从未声明；这是让门禁在变基后仍能成立的最小修正

## 评审

三份独立只读审查（基线审计复算、对抗审查、标准 / 规格 + 门禁核验）的逐条结果与处置见 `.planning/arch-debt-layer2-wrappers-and-direction-202612/REVIEW_LOG.md`：P0 0 条；P1 1 条（#2 对抗审查报出的 `analysis ↔ operators` 同层双向对，已修复并复测）；P2 5 条、P3 12 条，全部有处置；主代理复核时另发现 2 处（两篇验证文档的权威声明、repo-layout 的路径笔误），已修。最终树上 P0/P1 = 0。审查针对的是变基前的树；变基对账（见上节）为主代理自审。
