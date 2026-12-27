# refactor: 架构债务第二层 —— 删除摘要薄包装与验证转发层、operators→processing 单向化、接缝归位

> **未使用 CI，验收全部来自本地命令。** 本 PR 不读取任何 workflow 运行结果或 PR 检查状态；下文每条结论都对应 `.planning/arch-debt-layer2-wrappers-and-direction-202612/EVIDENCE.md` 里的一条本地命令与退出码。**不要合并**（按 GOAL：仅创建 PR）。

## 做了什么

承接 #2879（ADR 0218）在正文中如实留下的中间层与未动的债，四个工作包全部完成：

| WP | 内容 | 结果 |
| --- | --- | --- |
| **A** 删除摘要薄包装 | 三份只做转发的头（`faultlab/util/sha256.h`、`grader/grader_sha256.h`、`lab/sha256.h`）删除；17 个调用方文件直接使用 `sicnu::digest`（只改 `#include` 与命名空间限定） | `test_digest_unification` 及 8 个调用方既有套件全绿 |
| **B** 删除验证转发层 | `src/verify/`（11 个单行转发头 + `sicnu_verifier` INTERFACE 别名）整体删除；`src/verification` 成为唯一验证核心；`sicnu_verify_adapters` 与全部测试通道直接链接 `sicnu_verification` | 验证家族套件 100% 通过；`result_lattice` 接入点 7 个文件一个未少；新增 `test_verify_forwarding_removed` 用 `__has_include` 钉死旧路径 |
| **C** `operators → processing` 单向化 | 118 个文件迁移 / 2 个接缝抽取 / 包含方向门禁 | `src/operators` 下包含 `processing/` 的文件 **141 → 0**（487 条指令归零）；`check_includes.py --json --direction` 退出码 0 |
| **D** 接缝归位与文档 | `src/data/internal/network_probe.h` → `src/data/providers/data_source_probe.h`；`scripts/dev/README.md` 补 `check_includes.py`；模块映射再生成；ADR 0218 追加"后续"段 | `src/data/internal/` 下不再有该头 |

## WP C 的形态（最需要审的部分）

**声明搬到消费它的层，实现留在原处、链接边不变：**

- 99 个算法契约头 → `src/operators/algorithms/**`，1 个特征契约头（`feature_cube.h`）→ `src/operators/features/`（含级联头 `band_math_ast`、`band_math_simd`、`registration_types`）
- 6 个 gdal/栅格 I/O 头 + `radiometric_state.h` → `src/data/raster/`
- `resource_estimation.h`、`runtime_paths.h`、`json_params_converter.h` → `src/operators/framework/`
- `scientific_contracts.{h,cpp}` → `src/data`（命名空间 `sicnu::processing::contracts` → `sicnu::contracts`；`contracts` 模块刻意不依赖 Qt，所以没有落到那里）
- **4 个头在评审阶段继续下移**（见"评审发现并修复的问题"第 1 条）：`math_utils.h`、`nodata_utils.h` → `src/data/raster/`，`tool_path_manager.h` → `src/data/`，`portable_random.h` → `src/platform/`

**两处确实需要 processing 运行时服务的链路，抽成接缝而不是搬实现（autonomy default #2）：**

- `src/data/output_commit_seam.h`：算子面向抽象的 `OutputCommitSeam` 编程，`sicnu::OutputCommitter` 实现它（方法、信号、行为不变）
- `src/operators/framework/rs_atomic_provider.h`：算子层只枚举 `RSOperator`，由 processing 侧注册表包成 `RsOperatorAdapter`。只存回调、`initialize()/reset()` 时拉取的时序与 #707 的锁纪律原样保留

**方向门禁**并入 `check_includes.py`：低层不得包含高层；同层双向包含按违规。常设弃权文件 `cmake/include-deferred.json` 默认加载（不传 `--deferred` 也生效），所以裸命令与 ctest 通道判定的是同一件事。首次启用暴露了 `operators ↔ processing` 之外的若干既有站点，全部处理（见下），不新增弃权机制以外的任何豁免。

**一个必须说清的结果**：两个同层模块之间的包含方向**翻转**了——`operators → processing` 141 个文件 / 487 条归零，`processing → operators` 从 9 个文件 / 12 条变为 131 个文件 / 187 条（实现侧引用声明）。这是同层单向、合法，也正是 GOAL 所述"抽到 `operators` 自己的公开头"的形态；但它意味着算法契约头现在归属于 `operators` 模块而 processing 不声明对它的依赖（只有头、无链接边）。更干净的长期归宿是一个独立的低层契约模块——见"§6 留待后续的债务"。

## 方向门禁首次启用时处理的既有站点

| 站点 | 处置 |
| --- | --- |
| `contracts → operators`（`contract_inventory` 工具枚举算子注册表） | 工具 + 目标迁到 cli 模块（新增声明边：`cli → contracts`）；二进制路径引用（脚本/测试/4 篇文档）同步 |
| `geospatial → processing`（STAC 发布读归档账本） | 账本文档与两个查询的声明切到 `src/geospatial/stac/publish/archive_ledger.h`（命名空间不变）；产物摘要改用本地流式 `sicnu::digest`。**实现仍在 processing**——链接层的上行依赖是基线即有，见 §6 |
| `operators/processing → core_bridge`（`radiometric_state.h`） | 头移到 `src/data/raster/`（`.cpp` 编入的是 vendored `qgis_core`，无需新边） |
| `sdk → operators`（`plugin_interface.h`） | 前向声明 `RSOperator`（sdk 只转发工厂）；需要完整类型的 3 个插件宿主 TU 与 16 个测试 TU 显式包含 |
| `agent → app_shell`（`design_tokens.h`） | 头移到 `src/app/display/`（display 模块）；27 处引用 + parity 测试路径 + 文档同步 |
| `python → core_bridge`、`agent → app_shell`（mission runtime store） | **显式弃权**，见"暂缓链路" |

## 评审发现并修复的问题

三份只读审查（`.planning/…/REVIEW_LOG.md`）在提交的树上找到了一处 **P1**，提交 PR 前已修复并有复测：

1. **本轨自己造出了一对同层双向 `analysis ↔ operators`，而门禁看不见。** master 上 `analysis` 包含 5 个 `processing` 文件、0 个 `operators` 文件；WP C 把 `analysis` 消费的 4 个 processing 头搬进 `src/operators/`，而 `operators` 本来就包含 `analysis`（6 个文件）。门禁之所以没响：无源文件目录下的头没有归属，对它们的包含只进了一个计数器，从不进入模块对的统计。修复分两半——门禁现在把"被唯一模块公开面认领的无主头"归属到该模块再判方向（补 3 个单元测试）；4 个头按"下移到双方都依赖的低层模块"落地（见上），`analysis` 新增一条下行声明边 `analysis → data`。复测：`analysis → operators` 0，`analysis → processing` 0，`analysis → data` 4 个文件。
2. GOAL 的字面门禁命令 `check_includes.py --json --direction` 曾因两处弃权只能靠 `--deferred` 生效而退出 1；现在常设弃权文件默认加载，该命令单独退出 0。
3. `src/explain` 的"禁止链接"守卫仍在匹配已删除的 `sicnu_verifier`，已改为 `sicnu_verification`，守卫重新有效。
4. 两篇验证文档（`docs/verification/README.md`、`INTEGRATION.md`）开头的权威声明仍把 `src/verify/` 写成生产实现；各加一段带日期的"已被取代"说明，旧声明保留为历史。
5. 其余为证据文本与格式：glob 事实（git pathspec 的 `*` 跨目录）、`result_lattice` 基线 7（非 6）、16 而非 20 个测试 TU、`digest.h` 中仍提到已删除的 `lab/sha256.h`（该文件只读，见 §6）、两处 CMake 列表的顺序与缩进、`stac_item_writer.cpp` 的辅助函数位置、弃权理由措辞、一个推荐了不可用调用形式的 docstring。

## 变更面

- 相对 `origin/master`：910 个文件，+3263 / −2260（重命名 119 / 新增 13 / 删除 15 / 修改 763）
- `src` + `tests` 下 43 个文件（含新增文件）有 include、注释、路径字符串以外的改动；其余均为 include 改写、路径 pin、被搬文件自身路径注释
- 模块注册表：`processing` 公开头 147 → 36（#2879 §6 所记"146 个嵌套公开头"自然收窄）；`operators` 14 → 24；`data` 11 → 12；`depends_on` 仅新增 `cli → contracts` 与 `analysis → data`（都是头级别、无链接边）；`sicnu_verifier` 离开 `excluded_targets`
- `modules.py includes`（信息性报告）：`cross_module_includes` 1144 → 1524（4 个头从 `operators` 内部包含变成跨模块包含）；`violating_directives` 3 → 6——3 对都是基线即有的"头包含 + `digest.cpp` 直接编入、无链接边"（faultlab/grader/repair_planner → platform）。其中 grader 的指令数 1 → 2 是因为 WP A 把 include 从包装头移进了两个 TU；faultlab 的 +2 来自上游 #2938

## 验收（逐条对应 Completion gate）

| Gate | 命令 | 结果 |
| --- | --- | --- |
| 1 薄包装删除 | `git ls-files 'src/*/sha256.*' 'src/*/grader_sha256.*'` | 输出仅 `src/preflight/sha256.h`——写权限外的包装头之一（见下注）；三份点名的包装头已不存在 |
| 1 | `ctest -R test_digest_unification -j1` 及调用方套件 | 全绿（`test_faultlab_params_r8` 在 ctest 发现下没有用例名，单独以二进制运行通过） |
| 2 转发层删除 | `git ls-tree -r --name-only HEAD -- src/verify` | 0 条 |
| 2 | `ctest -R 'test_verify_forwarding_removed\|test_verify_core_unification'`；验证家族 | 100% 通过；`result_lattice` 接入点 7 个文件 = 基线 7 |
| 3 方向 | `modules.py includes --json` 的 `operators → processing` 对 | `[]` |
| 3 | `check_includes.py --json --direction`（GOAL 字面形式，不传 `--deferred`） | 退出码 0：私有包含 0、上行 0、同层双向 0、弃权 2、陈旧弃权 0 |
| 3 | `python3 -I -B tests/test_operators_processing_direction.py` | OK（2 tests）。GOAL 写的 `-I -B -m unittest tests/…py` 形式在 Python ≥ 3.11 上结构性不可用（`-I` 隐含 `-P`，cwd 不在 `sys.path`），等价的两种调用均 OK，ctest 通道 `operators_processing_direction` 已注册并通过 |
| 4 注册表 | `modules.py check`；`ctest -R '^module_registry$'` | OK / 通过 |
| 4 构建 | `cmake --preset linux-dev` + `cmake --build --preset linux-dev`（全量，-j2） | 退出码 0、0 FAILED（评审修复后的全量重建；随后增量 50 步与 `ninja: no work to do`），`_NOT_BUILT` 占位 0 |
| 5 接缝与文档 | `ls src/data/internal/network_probe.h`；`grep -c check_includes scripts/dev/README.md`；模块映射再生成 | 不存在 / 1 / 由 `modules.py graph --format markdown` 生成，与注册表一致 |
| 6 行为不变 | FAST 标签全套（13160 条） | 13156 通过，4 条失败，全部为基线红（逐条归属见 EVIDENCE） |
| 6 | SLOW 标签全套（115 条） | 106 通过，9 条失败，全部为基线红 / 本机环境（逐条归属见 EVIDENCE） |
| 6 | `bash scripts/local-gate.sh --fast` | 退出码 1：configure / build / ctest / words / github PASS，**node 与 translations FAIL**——GOAL 的 Tests 行预先允许记录的两项（`pi/`、`resources/` 相对 master 0 改动，`src/` 新增 `tr()` 0 行）；`--skip node,translations` → 退出码 0 |
| 7 | `git diff --name-only origin/master -- .github` | 无输出 |
| 8 | 三份独立审查，P0/P1 = 0 | 见 `REVIEW_LOG.md`：#2 报出的 1 条 P1 已修复并复测；`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → 0 |

**Gate 1 注**：GOAL 的 glob `src/*/sha256.*` 里 git pathspec 的 `*` 跨目录，所以它在 master 上匹配 4 个文件——三份点名的包装头中的 `src/faultlab/util/sha256.h`（两层深）也被匹配到。按写权限删除三份之后，它仍命中 `src/preflight/sha256.h`；`planner/sha256_util.h`、`repair_planner/repair_sha256.h` 文件名不同、不被该 glob 匹配，同样还在（ADR 0218 D1 有意保留、各有活跃调用方、不在本轨写权限内）。Mission 与写权限点名的是三份，不是 glob 能匹配到的全部（DECISIONS D-002）。

## 未完成工作包

无。四个工作包全部完成。

## 暂缓链路

Phase 0 预判的 `output_export.cpp` / `output_crypto.cpp`（开放 PR #2882）不在任何 `operators → processing` 包含链上，**没有因 #2882 而暂缓的链路**。

方向门禁的显式弃权（`cmake/include-deferred.json`，与隐私门禁共用同一机制：站点 + 头 + 理由，站点消失即判失败）：

| 站点 | 为什么不在此修 |
| --- | --- |
| `src/python/isolated/python_plugin_adapter.cpp` → `src/app/python/sicnu_app_interface.h` | 嵌入式 Python 控制台的 `SicnuAppInterface` 接缝（该 TU 始终编译，只在 `SICNU_EMBED_PYTHON` 下链入桌面应用）；反转它会改变对外契约 |
| `src/agent/spatial_tools/mission_tools.h` → `src/app/workbench/mission_runtime_store.h` | mission 文档家族（context / stage / timeline model / timeline **panel**）横跨 app_shell 工作台 UI，抽取状态词汇是一次架构 epic |

## §6 留待后续的债务

本 PR 不处理、如实留下：

- **算法契约头的归宿**：归 `operators` 模块、processing 不声明依赖（只有头）。长期应落到独立的低层契约模块，而不是两个同层模块互相知道对方的目录。本轨不新增模块（`modules.json` 的改动限于文件移动与目标调整）
- **注册表 glob 的副作用**：`algorithms/*.h` 这类声明会把该目录下**未来新增**的任何头也认领为公开（名为私有的除外）。这是机制的属性，新增私有头时要显式命名
- **无主头的归属只在唯一认领时成立**：被多个模块认领的头（如 `src/app` 下的共享目录家族）仍不进入方向判定
- **链接层的上行依赖（门禁看不到）**：`stac_item_writer.cpp`（geospatial，L0）解析由 `sicnu_processing`（L2）实现的 `sicnu::outputs::findArchiveEntry` / `verifyColdCopy`。基线即如此（外加 `sha256HexFile`，本轨已去掉这一个）；实现绑着 processing 内部的冷清单校验机制，下沉不是"只含声明"的抽取
- **`src/platform/digest.h:19` 的注释仍提到已删除的 `lab/sha256.h`**：该文件对本轨只读（接口不改、与 master 逐字节一致），下次改动时顺手修正
- **planner / preflight / repair_planner 三份摘要包装头**：写权限外，仍在使用
- **Qt 仍是 SHA-256 的第二个提供方**（layer1 D-023）
- `modules.py includes` 的 3 对 depends_on 闭包缺失（faultlab/grader/repair_planner → platform）
- #2879 §6 的其余项原样保留：`qgis_core` / `qgis_gui` 巨石、58 条前向引用、测试直接编译生产源码、共享声明目录下未配对头的归属
- **测试基础设施**：`sicnu_discover_tests` 用 `DISCOVERY_MODE PRE_TEST`，用例发现在 ctest 内部写共享的 `_tests.cmake` 且无锁——两个 ctest 并发（同一构建树上的两个 agent）会互相写坏（本轨实测踩到，已串行重跑）；某个 FAST 测试会把 `data/spectral/tools/__pycache__/` 留在源码树里；`test_faultlab_params_r8` 在 ctest 发现下没有用例名
- `sicnu::data::internal` 仍是公开探针接缝的命名空间（与真正留在 `internal/` 的 `source_provider` / `catalog_record_store` 共用，D-015）
- 本轨基线红的测试（FAST 4 条、SLOW 9 条），逐条归属见 EVIDENCE；均与本轨改动无关

## 超出枚举写权限、但已记录的改动

- **因文件移动/删除而必须修的引用**（layer1 D-011 先例，本轨 D-010/D-014）：被搬头的同目录/包含根相对 include（resolver 覆盖不到的形态）、19 个源码契约测试的路径 pin、被搬文件自身的路径注释、`src/runtime` 与 `src/scientific_state` 各一处交叉引用注释；`src/explain` 守卫列表里已删除的目标名
- **活文档**：路径 token 替换（`AGENTS.md`、`README.md`、`CONTEXT.md`、`docs/ui-architecture.md`、`docs/development/derived-data.md`、`docs/verification/CONTRACT_PLATFORM_9.md`、`docs/verification/SCIENTIFIC_CONTRACT_10.md`、`docs/processing/*`、`docs/scientific-state/overview.md`、`docs/temporal/ARCHITECTURE*`、`docs/math-utils.md` 的 include 示例）；两篇验证文档的带日期"已被取代"说明。历史记录（CHANGELOG、既有 ADR 正文、`docs/superpowers/`、review 账本）保持原样；ADR 0133 的一处改动已为此撤回
- **测试目标接线**：`test_toolbar_flow_host` 增加 `src/` include 目录；16 个测试 TU + 3 个插件宿主 TU 显式包含 `rs_operator.h`；方向通道注册在 `include_root_policy` 旁并使用框架钉死的解释器变量（我最初的注册方式违反了 `tests use the harness-pinned Python interpreter` 这条测试，已改）；`test_include_root_policy.py` 接入常设弃权文件与方向判定，并新增 3 个单元测试
- **模块 `CMakeLists.txt` 的源列表**：`scientific_contracts.cpp` processing → data；`contract_inventory` 目标 contracts → cli；`rs_operator.cpp` / `rs_operation_logger.cpp` 曾试移入 `operators_core`，因后者依赖 `<QFile>` 而撤回（源列表已恢复原样）
- **`check_includes.py` 的 `--deferred` 默认值**：未传时加载 `cmake/include-deferred.json`（存在才加载；显式传参仍可覆盖，显式路径不存在仍报错）

## 评审

三份独立只读审查（基线审计复算、对抗审查、标准 / 规格 + 门禁核验）的逐条结果与处置见 `.planning/arch-debt-layer2-wrappers-and-direction-202612/REVIEW_LOG.md`：P0 0 条；P1 1 条（#2 对抗审查报出的 `analysis ↔ operators` 同层双向对，已修复并复测）；P2 5 条、P3 12 条，全部有处置；主代理复核时另发现 2 处（两篇验证文档的权威声明、repo-layout 的路径笔误），已修。最终树上 P0/P1 = 0。
