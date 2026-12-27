# DECISIONS — foundation-test-build-debt-202612

Autonomy=full：所有裁决在此登记（选项 + 采用的默认）。

## D-001 · 构建预设名映射
GOAL 写的 development preset `build-dev` 在 `CMakePresets.json` 中不存在（预设集：base/linux-dev/win-dev/dev-default/offline-lab/ci-fast/ci-full/sanitizer-debug/release-package）。AGENTS.md §2 与 presets 均指向 `linux-dev`，binaryDir = `.build/linux-dev`。选项：(a) 新增 build-dev 预设（超 Write scope，拒绝）；(b) 映射到 `linux-dev`（采纳）。→ GOAL 中所有 `build-dev` / `-C build-dev` 一律按 `.build/linux-dev` 执行。

## D-002 · 债务口径：解析器而非 raw grep
GOAL 的 249/44 等数字来自文本出现口径，会把 helper 定义体与注释计入、且不区分目标归属。Autonomy default #1 已定解析器为准。Phase 0 实测：236 唯一源 / 1,115 次目标级编译 / 168 个 ≥2 命中；`rs_scan_pool.cpp` 真实被 66 个目标编译（非 44）。BASELINE §3.1 有逐项对账。

## D-003 · gate 3（ctest -N 用例集合）的落地口径
`catch_discover_tests` 是 PRE_TEST：用例枚举需二进制已构建；GOAL 同时禁止全量构建 1,669 个二进制。选项：(a) 全量构建后做全树 ctest -N（与 GOAL 资源规则冲突，拒绝）；(b) 三层口径（采纳）：① 构建图目标名集合 Phase0 vs 收尾差集为空（ninja -t targets）；② 已构建二进制集合一致的前提下 ctest -N json-v1 名称集合差集为空；③ 每轮改动目标夹具库前后各一次 ctest -N + 实跑比对。BASELINE §6 存档。

## D-004 · 暂缓集合按 Phase 0 实测重建
#2882 文件清单已从 GOAL 撰写时的 22 个增长到 ~100 个（24 个测试 `.cpp`，GOAL 列举的 15 个已被部分合入/替换）；新增 #2917 触及 `tests/CMakeLists.txt`。处理：暂缓集合以 `gh pr view 2882 --json files` 的实测清单为准（BASELINE §2）；`test_descriptor_outputs`（#2917 唯一测试 .cpp）谨慎起见一并暂缓。

## D-005 · 夹具库实现形态：STATIC（非 OBJECT）
选项：(a) OBJECT 库经 `$<TARGET_OBJECTS:>` 注入（tests 文件头部注释记录过 OBJECT + AUTOMOC OFF 的坑，且 genex 注入无 target 级依赖边，历史教训在 sicnu_test_crash_report）；(b) STATIC 库 + 普通 `target_link_libraries`（采纳）。理由：STATIC 链接语义与"直接编译进二进制"对消费端完全同构（按需拉对象、符号解析顺序一致），依赖边自动建立，AUTOMOC ON 可用，不需要改动每个消费目标的注入方式。`--whole-archive` 不使用。

## D-006 · 夹具库 AUTOMOC 与包含路径（R1 实测修订）
对话框族源是 Qt GUI 对象。初版夹具用 `AUTOMOC ON`——**实测失败**（4 个链接错误，`test_change_detection_dialog` 等）：AUTOMOC 把所有 moc 塞进单一 `mocs_compilation.cpp.o`，而消费者自己的 AUTOMOC 只为它们直接 include 的头生成部分 moc；其余 moc 符号（`GuiJobHandle::*` 信号、`RsScanPool` vtable 等）未定义 → 链接器拉入夹具的整体 `mocs_compilation.o` → 与消费者已有的 moc 强符号冲突。**修订**：夹具 `AUTOMOC OFF` + `qt6_wrap_cpp(... TARGET <fixture>)` 逐头生成独立 moc 对象——档拉取恢复逐对象粒度，消费者只补缺、不撞车。所有 Qt 夹具组沿用此模式（R2+ 的 workbench/mission 组同）。

**更正（R10，D-035）**：这里的因果归因不准。R1 冲突的真实来源是 `sicnu_add_dialog_test(test_change_detection_dialog …)` 调用点自己又传了一次 `raster_layer_combo.cpp`（helper 固定清单之外的重复，CMake 对目标内重复源去重，master 上无害）；helper 改为链接夹具后它成为该目标对夹具成员的直接编译，于是"自带 moc + 夹具捆绑"相撞。终态下"没有目标直接编译夹具成员"，捆绑 moc 不会因此冲突——但捆绑仍不可用，原因是另一个：生产静态库与夹具共享 TU（`libqgis_app_classify.a` vs `test_fixture_app_shell`，`test_r27_t04_async_bench` 两个捆绑都被拉入 → `multiple definition`），见 D-035。逐头 moc 的结论不变，依据更正。

## D-007 · 桩与夹具库的关系
Phase 0 盘点：前 20 项债务源全部无桩（直译：`tests/support/**` 不含这些源对应的桩）。`mcp_server.cpp` 组的消费目标带支持桩（interaction 假工具等），但桩属于测试目标侧而非源侧——夹具库只收生产源；若某组实测存在"必须与源同库编译"的桩（链接期冲突），按 Autonomy default #2 回退并评估 `needs-source-seam`。

## D-008 · 每轮范围与构建目标集
每轮 = 一个分组（或 ≤12 个测试目标）。轮内构建 = 该轮全部改动目标（夹具库前后各一次）。跨轮不重复构建未改动目标。轮预算 30 分钟超时 → 记 EVIDENCE.md + 轮末重试一次。

## D-009 · 消费目标改法
把源列表中的生产 `.cpp` 行删除，目标已链接的库列表追加 `test_fixture_<group>`。`sicnu_add_dialog_test` 的固定列表行从 helper 体内移除（helper 签名不变——`EXTRA_LIBS`/`SOURCES` 等既有参数全部保留），helper 体内改为 `target_link_libraries(${NAME} PRIVATE test_fixture_dialog)` 等价物；helper 的既有调用点零改动。

## D-010 · 债务计数对"1 次目标"的源不动
168 个 ≥2 命中是工作清单；67 个单目标源保持原样（把它们也搬进夹具库只会增加一层间接而无收益，且把"单目标源"也算债会无限扩张清单口径）。脚本 `--min-count` 默认 2 锁定该口径。

## D-011 · helper 体改造惠及全部 24 个家族目标（含暂缓的 test_m2_dialog_stress）
`sicnu_add_dialog_test` 体内固定列表 → 夹具库是唯一不炸调用点的改法；test_m2_dialog_stress 经 helper 获得 `test_fixture_dialog` 链接（其 `.cpp` 与其源列表**调用行**均不动——#2882 实测不含 `tests/CMakeLists.txt`，冲突面为空）。其 bare-arg 附加源（batch_a/batch_b 的 19 个对话框源）仍走暂缓路径，不在本 track 改其调用行。

## D-012 · 暂缓目标保持源列表不动
暂缓集合（BASELINE §2）中目标的源列表调用行/`add_executable` 块一律不改；这些目标夹具库前后的构建与运行照做（证据完整性），但不作为消费方切换对象。

## D-013 · 债务消费方 = 测试可执行目标
度量意图是"改一处生产源要重编多少测试二进制"。`add_library`（本 track 新建的 `test_fixture_*` 与既有支撑库如 `sicnu_test_crash_report`）不是消费方——脚本只把 `add_executable` / `qt_add_executable` 目标计入计数。基线因该口径修正为 235/1114（`range_cache_disk.cpp` 仅被库目标编译，出列）；168 命中不变。此口径使 gate 2 的"命中数 0"在语义上严格成立：夹具库收敛后的源若仅剩"夹具库 + 1 个暂缓目标"的编译面，计数已 < 2。

## D-014 · 同源双副本的链接顺序与差异注记（审计 R-02 扩充）
若未来某测试目标同时链接 `test_fixture_<g>` 与 `sicnu_geo_rs_shell`（后者已含部分同源，EXCLUDE_FROM_ALL，现无交集目标），夹具库应排在 shell 之前以保持"测试表面编译副本优先"的现状语义。**R-02 扩充的三条事实**：
1. `platform/digest.cpp` 同时存在于 `test_fixture_digest_crypto`、`Sicnu::Geospatial`（静态档）与 `sicnu_processing`（共享库）；`test_export_archive` 同时链接竞争档——今天 CMake 计算的档序让夹具副本被拉入（与 R2 前行为一致）；不变式：**夹具档必须排在生产档之前**。
2. `sicnu_geo_rs_shell` 以三个 shell 私有宏（`SICNU_EMBED_PYTHON=1`、`SICNU_HAS_CLASSIFY=1`、`SICNU_HAS_OBIA=1`）编译其 workbench 源——与夹具的无宏编译**字节级不同**；当前零共链目标且无 TU 读这些宏，但未来共链时静默择一不再是"同一份代码的两份拷贝"而是"不同行为的两份拷贝"。
3. R3 起 `test_fixture_workbench_shell` 私有链接 `sicnu_agent`（SHARED）→ 44 个此前不加载它的消费二进制经 `$<LINK_ONLY>` 传递继承该加载边并执行其 TU 静态初始化器（实例化点审计：SpatialToolRegistry 填充是 app 驱动、访问器为函数局部静态、门禁仅 `Q_OS_LINUX` 门控——静态低风险）。已接受并记录；回退路径：若某消费二进制出现初始化器行为差异，改为"夹具不链 sicnu_agent + 需要它的消费目标自行补链"。

## D-015 · if(TARGET x) 保持 union 语义（审计 F07 裁决）
选项：(a) 预载 src/** 目标宇宙后做 definite 判定；(b) 保持 None→union（采纳）。理由：文件中起作用的守卫（`qgis_app_classify`、`sicnu_operators`）在真实 configure 为真，union 恰好覆盖现实；definite-False 化需要把解析器扩张到生产 CMake 图，超出脚本职责；union 的过归因方向恒定且偏保守（多算债 → 多修，不漏修）。

## D-016 · 审计修复轨迹
子代理 #1 审出 2 个 P0（bare 操作数解引用、include 处理）。修复过程中引入过一个回归（PARSE_ARGV 前缀在 strip 之前计算 → 前缀错位），由即时 diff（old/new JSON 对账）发现并当场修复；教训：每改解析器必跑 --file 抽样套（atmospheric_dialog/temporal_time/gdal_dataset_wrapper/mission_run_authority 四个探针已记入 EVIDENCE）。

## D-017 · 夹具库构建清单（R1/R2b 实测教训汇总）
每个 Qt 夹具组必须满足：
1. `AUTOMOC OFF` + `qt6_wrap_cpp(... TARGET <fixture>)`，moc 清单 = **实现体 .cpp 在夹具内**的 Q_OBJECT 头（跨界头如 `task_center.h`/`data_manager.h` 的实现体在生产库 → 不入夹具 moc 清单，其 moc 符号仍由生产库供给，保持现状语义）。
2. 夹具链接其源所 include 的 Qt 模块（R2b 实测：run_history_dialog.h 需 QWidget → Qt6::Widgets 必须在夹具链接面）。
3. include 目录复刻消费方编译表面（`src`、`src/app`、`CMAKE_BINARY_DIR`）。
4. `CMAKE_SOURCE_DIR` 定义 PUBLIC 或 PRIVATE 与消费方一致。
5. 后台命令链一律绝对路径（R2b 首次 after 构建因相对 `cd` 失败而静默跳过；且 stale 二进制的 rc=0 是假证据——重跑前必须核对二进制 mtime）。

## D-019 · 夹具链接的档序规则（R3 实测教训）
静态档是**单遍**扫描的：夹具档必须排在消费方**自有静态档之后**（如 `Sicnu::help_gui`），否则后者引出的未定义 workbench 符号无法被已扫过的夹具档回填（`test_help_coverage`/`test_ux_guidance_corpus` 实测失败）。变换器规则：独立 `target_link_libraries(<t> PRIVATE test_fixture_<g>)` 调用必须插在消费方**最后一条**链接语句之后；一行式链接调用则在行尾追加。这也是禁止 whole-archive 的第二重理由（见 docs/development/test-build-layout.md）。
**〔R10 更正（D-037）**"最后一条链接语句之后"不充分：那条语句可能在一个无关的条件守卫里（`surface_mcp_host` 的最后一条链接语句在 `if(TARGET jsoncpp)` 内）。完整的规则是"最后一条链接语句之后、**且在目标定义自身的守卫层级上**"；夹具链接替代的是源，而源列表在 master 上总是在目标定义处无条件给出。**〕**

## D-020 · R4 夹具：app_shell 超簇
`test_fixture_app_shell`（29 成员：widgets/shell/dialogs/panels/preview/stac_client + mcp_server/mcp_http_bridge/asset_preview_service）替代按精确目标集分组的多个小夹具：R3 残群的消费者列表高度异构（122 个目标、条目形态 6 种），超簇 + STATIC 按需拉取一次性收敛全部直列站点（asset_preview_service 与 mcp_server 因成员包含链与 mcp-lane 共现被并入）。命名偏离 GOAL 默认的 `test_fixture_<group>` 语义粒度——`<group>` = app_shell（应用外壳超簇），语义自洽。

## D-021 · 解析器幻影目标与变换器防御
1. 解析器 union 语义会给**条件式创建**的目标（`test_python_engine` 等 7 个：mcp prompts / python 家族）计债——构建图不存在（ninja -t targets 交叉核对）。影响：命中数轻微高估（方向保守）；轮内消费者清单必须先对 `ninja -t targets` 过滤。
2. 变换器 v1 的两个实测缺陷（已修复重做）：单行式 `add_executable(name a.cpp ../src/x.cpp)` 的源与命令同行未被分类；depth=0 的单行调用误吞后续多行块导致归因错串。v2 规则：单行块在行内重写、块仅在 depth>0 时保持打开、所有 `add_library` 块（不止新夹具）都做源行护栏。第三遍 token 级处理"一行多成员条目"与 set() 变量体。
3. 补链完备性以解析器期望消费者集为准（122 = 全部曾编译成员的目标；成员计数归零证明无残留），暂缓目标显式豁免。

## D-022 · 夹具成员互斥不变式（R4 实测教训：configure 级冲突）
同一 Q_OBJECT 头（如 `raster_processing_dialog_base.h`）被两个夹具的 `qt6_wrap_cpp` 处理 → 相同输出路径 → **CMake generate 直接失败**（`Files to be generated by multiple different commands`），且该失败发生在 ninja 的 build.ninja 再生步——此后所有"构建"都是陈旧二进制上的假跑（3 轮假证据）。规则：**每个生产源只能归属一个夹具**；跨夹具引用经消费方多夹具链接解决（成员互斥，链接面并集）。R4 因此把 dialog-7 从 app_shell 成员中剔除（归属 R1 的 test_fixture_dialog），其消费者补挂双夹具。附加不变式：**双夹具链接按依赖序**——被引用方（app_shell 成员引用 dialog-7 符号）在前、供给方（test_fixture_dialog）在后；同时 Qt6 的 `qt6_wrap_cpp(TARGET …)` 在目标未定义时不可靠 → 统一采用 `add_library → qt6_wrap_cpp → target_sources(mocs)` 顺序。

**更正（R10，审查 F30）**：R1–R3 的三个夹具（`test_fixture_dialog` / `test_fixture_run_history` / `test_fixture_workbench_shell`）实为 `qt6_wrap_cpp → add_library(… ${…_MOC_SRCS})` 顺序，构建、运行比对与档级审计均通过——两种顺序皆可；R4+ 的夹具统一用后者。文档规则 1 已改为如实陈述两种形态。

## D-023 · 老式源内 moc include 的解析（R4 实测）
两种 AUTOMOC 才处理的形态：`#include "moc_x.cpp"`（async_runner_base.cpp）与 `#include "x.moc"`（mcp_http_bridge.cpp，Q_OBJECT 实现在 .cpp）。`qt6_wrap_cpp` 输出按 `tests/__/src/...` 路径镜像展开 → 为每个成员目录把 `${CMAKE_CURRENT_BINARY_DIR}/__/<dir>` 加入夹具 PRIVATE include 面（这些目录只含 moc 产物，无遮蔽风险）；`.moc` 形态的源 .cpp 直接加入 moc 输入表。
1. 解析器 union 语义会给**条件式创建**的目标（`test_python_engine` 等 7 个：mcp prompts / python 家族）计债——构建图不存在（ninja -t targets 交叉核对）。影响：命中数轻微高估（方向保守）；轮内消费者清单必须先对 `ninja -t targets` 过滤。
2. 变换器 v1 的两个实测缺陷（已修复重做）：单行式 `add_executable(name a.cpp ../src/x.cpp)` 的源与命令同行未被分类；depth=0 的单行调用误吞后续多行块导致归因错串。v2 规则：单行块在行内重写、块仅在 depth>0 时保持打开、所有 `add_library` 块（不止新夹具）都做源行护栏。第三遍 token 级处理"一行多成员条目"与 set() 变量体。
3. 补链完备性以解析器期望消费者集为准（122 = 全部曾编译成员的目标；成员计数归零证明无残留），暂缓目标显式豁免。

## D-018 · R3 夹具边界：workbench_shell 与 agent_tools 分立
`test_fixture_workbench_shell`（21 个 `src/app/workbench/*.cpp` + 10 个同实现体 Q_OBJECT 头）服务异构消费集（33+ 目标，按需拉对象）；`test_fixture_agent_tools`（mission_tools/spatial_tool_registry/spatial_contracts/harness_actions 4 个 agent 源）服务 mission 门禁族。mission 门禁（17 源列表经 include 变量）改链两个夹具 + 保留其剩余直接源（`SICNU_MISSION_RUNTIME_SOURCES_FULL` 变量本身不动语义——门禁 helper 的源列表参数改为"夹具链接 + 差集直接编译"或者整表搬移，按轮内实测决定）。

## D-024 · python 簇撤回（R6 实测）
`test_fixture_python_host`（5 源：sicnu_app_interface / plugin_host / qgis_python / sicnu_python_api / sicnu_python_runner）在 R6 初版已建并切换 6 个消费者，实测后**整体撤回**，理由三条：① 6 个消费者（test_python_engine / test_python_plugin_manager / test_plugin_host / test_python_plugin_host / test_python_processing_provider / test_python_script_editor）全部位于 `if(SICNU_EMBED_PYTHON)` 守卫内，linux-dev 预设下为幻影目标（构建图不存在）；② 成员 `src/python/qgis_python.cpp:827` 使用 `Qt::ConvertInvalidToNull`（Qt4 枚举，Qt6 中仅有 `QStringConverterBase::ConvertInvalidToNull`）——用 ninja 真实编译命令 + `-DSICNU_EMBED_PYTHON=1` + 系统 Python 头做编译探针：其余 4 个 TU 全部通过，该 TU 在任何 Qt6 lane（含 ci-full）都编不过，属 master 既有基线坏构建，`src/**` 只读不可修；③ 夹具链接面（Python::Python 等）在本 lane 无法验证——提交未验证的 CMake 违反 AGENTS.md 3.4。处置：5 个源保留原直接编译形态，列入 PR_BODY deferred 表（python 嵌入簇：基线坏 + 幻影消费者）。同轮 `sicnu_experiment_studio_live` 挂入 experiment_studio 夹具链接面（档序：夹具成员引用 `experiment_studio::live::*`，该档需排在夹具之后）。

## D-025 · 暂缓集合按 Phase 0 以来的实测清单收缩（R6 末复核）
`gh pr view 2882 --json files`（R6 末，零 CI 读取）显示其测试 `.cpp` 已缩为 5 个：test_analysis_swarm_w1_07 / test_cartography_templates / test_classifier_mlp / test_gdal_errors / test_runtime_pool_recovery_r5；其余 18 个已随批次合入 master，不再属开放 PR。暂缓集 = 这 5 个 + #2917 的 test_descriptor_outputs。BASELINE §2 的 24 个名单保留为历史记录；R7 起按新口径执行，`test_m2_dialog_stress` / `test_m2_batch_a_dialogs` / `test_m2_batch_b_dialogs` 与 io_* 族进入可收敛范围。

## D-026 · `src/cli/rs_pipeline_runner.cpp` 不收敛（R7 实测）
其两个真实消费者（test_pipeline_runner / test_workflow_resume_provenance）在 ci-full lane 上都以私有宏 `SICNU_EMBED_PYTHON=1` 直接编译该 TU（tests/CMakeLists.txt 的 `if(SICNU_EMBED_PYTHON)` 块内 `target_compile_definitions(<t> PRIVATE SICNU_EMBED_PYTHON=1)`，宏作用于目标全部 TU）。共享夹具副本无该宏 → 在嵌入 lane 上行为分叉（D-014 第 2 条同类，且 linux-dev 不可验证）。处置：保留直接编译形态，列入 PR_BODY needs-source-seam 表。python 嵌入簇 5 源同理（D-024）。

## D-027 · R4 回归（三目标丢源无夹具链接）的发现与修复（R7）
R4 变换器从 `test_m2_dialog_stress` / `test_m2_batch_a_dialogs` / `test_r22_workbench_temporal_pages` 的源列表删除了 app_shell 成员源，但这三个目标没有（stress：R6 以 D-012 为由摘除了）对应的 `test_fixture_app_shell` 链接 → HEAD 上三者链接失败（`AsyncRunnerBase::qt_metacast` / `BandRoleCombo::*` / `vtable for TemporalAnalysisDialog` 未定义），由 R7 前态构建用编译器证实。此前两轮静态审计误报 OK 的根因：朴素的括号配平扫描不跳过 `#` 注释，遇注释中的 `)` 提前截断，使 master/HEAD 的截断块恰好相等。修复：注释感知的块扫描（`/tmp/tbd-cmake-scan.py`：跳过 `#` 注释与引号串；函数体以 `endfunction()` 为界）重做两项审计——"丢了源的目标必须链接含该源的夹具"、"暂缓目标块逐字等于 master"；三目标以 R4 的双夹具形态（app_shell → dialog）恢复覆盖并入 R7。教训写入 docs：**每轮前态构建必须包含本轮文本触碰过的全部目标，不以"暂缓"豁免构建**。

## D-028 · 夹具间依赖在夹具层声明（R8 实测）
CMake 对静态库依赖的发射顺序不等于链接列表顺序：dialog_forms 链接 `[app_shell, dialog]` 与 `[dialog, app_shell]` 两种写法，消费方链接行尾部均为 `dialog_forms > dialog > app_shell`，使最后被拉入的 app_shell 成员（引用 dialog 符号）无法解析。规则：**被引用方（上游）夹具在自身 `target_link_libraries` 中声明对供给方（下游）夹具的依赖**（app_shell → dialog；editing → atomic_fs；dialog_forms → app_shell + dialog），使下游档总是跟在上游档之后重发；消费方层面的双夹具块（R4 形态）保留为等价冗余。文档规则 6 已更新。

## D-029 · `qt6_wrap_cpp(TARGET)` 的目录级 `SKIP_AUTOMOC` 副作用与根治（R9 实测）
`qt6_wrap_cpp(... TARGET <fixture>)` 内部对每个输入执行 `set_source_files_properties(<头> PROPERTIES SKIP_AUTOMOC ON)`；源文件属性是**目录作用域**的，于是 tests/ 目录内所有目标的 AUTOMOC 都不再为该头生成 moc。只要还有任何目标直接编译该头的实现 `.cpp`（其 AUTOMOC 本来靠同名头扫描生成 moc），它就会链接失败（`vtable for X` / `X::signal()` 未定义）。实测：`test_app_swarm_w4_18` 经 `target_sources` 直接编译 6 个 editing 源，R9 把这些头交给夹具后链接失败；最小探针（/tmp/mocskip-probe，CMake 4.5.2 / Qt 6.12.1）复现：变体 A（wrap_cpp）另一目标失去 moc，变体 C（wrap_cpp 后复位 `SKIP_AUTOMOC OFF`）该目标恢复自带 moc 且无重复定义。选项：(a) 给每个受影响目标补挂夹具链接——静态扫描按"目标自身源直接 include"高估出 61 个目标，且留长期陷阱；(b) 复位源属性（采纳）：新增 `sicnu_test_fixture_moc()`（包裹 `qt6_wrap_cpp` 并对输入复位 `SKIP_AUTOMOC OFF`），11 处调用点改名。复位后未切换目标的 AUTOMOC 行为与 master 逐字节一致（按 CMake 文档，头扫描只覆盖"目标源文件中的头 + 同名头"；复核：无目标把夹具 moc 头显式列为源，亦无目标再直接编译夹具成员）。已切换消费者不产生重复定义：其自有对象（含自带 mocs）在链接行上位于夹具档之前，档按需拉取不会拉入已定义的 moc 对象。文档规则 2 同步。

## D-030 · 真实目标口径修正（R9 实测）
此前各轮的"真实目标"清单取自 `ninja -t targets all` 中 `tests/test_*` 路径，漏掉了 `RUNTIME_OUTPUT_DIRECTORY = ${CMAKE_BINARY_DIR}` 的目标（二进制在构建目录顶层，共 234 个可执行文件，如 `test_teaching_cockpit_smoke`、`cli_history_export_fixture`），以及非 `test_` 前缀的可执行文件（`benchmark_quality7`）。影响：R9 工作稿把 3 个 teaching 目标误判为幻影并撤回了其切换；债务清单漏记 teaching ×3、`mapspec_conditions.cpp`、`history_commands.cpp` 三簇。处置：口径改为"构建目录任意位置的可执行文件 basename"（/tmp/tbd-real-basenames.txt）；R9-b 恢复并补全这些切换；此前已提交轮次（R1–R8）未因此产生残留——修正口径后的两项审计（"丢了源的目标必须链接含该源的夹具"、"夹具成员不得再被直接编译"）在 R9 前的工作稿上仅多出本轮新增项。R10 收口构建按修正口径覆盖全部被切换目标。

## D-031 · `rs_sample_erase_tool.cpp` 并入 editing 夹具（R9 实测）
该源仅 1 个直接编译者（`test_edit_sample_tools`），按 D-010 本不搬移；但其头持有指向前置声明 `RsEditSession` 的 `QPointer`，该目标捆绑的 AUTOMOC TU 之所以能编译，是因为 `moc_rs_edit_session.cpp` 恰好排在同 TU 前面补全了类型；editing 源搬入夹具后它只剩自己的 moc，类型不完整而编译失败。处置：并入 `test_fixture_editing`，并对 `moc_rs_sample_brush_tool.cpp` / `moc_rs_sample_erase_tool.cpp` 两个 moc TU 设 `-include rs_edit_session.h`（消费方的捆绑 TU 靠顺序侥幸成立，逐头 moc TU 必须显式补全）。

## D-032 · `layer_tree_menu.cpp` 独立成 `test_fixture_layer_tree_menu`（R9 实测）
并入 `test_fixture_app_shell` 后，`test_r22_workbench_view_tree` / `test_r30_t06_group_zoom` 链接失败：该对象引用 `CommandRegistry::*`（workbench_shell 档在链接行上先于 app_shell 被扫过）。选项：(a) 让 app_shell 声明对 workbench_shell 的依赖（约 100 个 app_shell 消费者的链接行尾部与其 `$<LINK_ONLY>` 共享库加载边随之改变）；(b) 单源夹具，仅这 2 个消费者（本就链接三个夹具）受影响（采纳，AGENTS.md §3.3 外科手术式改动）。夹具链接 workbench_shell / app_shell / dialog，CMake 发射序为 `layer_tree_menu > app_shell > dialog > workbench_shell`，实测链接通过。

## D-033 · 嵌入 Python lane 的 3 个目标保持直接编译（R9 实测）
`test_python_engine` / `test_python_processing_provider` / `test_python_script_editor` 在 `if(SICNU_EMBED_PYTHON)` 内直接编译 `active_view_host.cpp`（app_shell 成员）。三者各自都编译 `qgis_python.cpp`（第 827 行使用 Qt4 时代的 `Qt::ConvertInvalidToNull`，Qt6 下无法编译），在 Qt6 lane 上本就不可构建；linux-dev 上为幻影，改动不可验证。处置：不改；随 D-024 的 python 簇一并列 needs-source-seam 表（落地夹具时须同时把它们改为链接 `test_fixture_app_shell`）。


## D-034 · `test_mission_surface_parity` 是针对 `tests/CMakeLists.txt` 文本的契约（R10 发现并修复）
核对基线红归属时发现该目标在 R3 前态（master 配方）rc=0（73 断言 / 8 用例全过），夹具切换后 rc=42；R3 证据把它与 `test_mission_runtime_parity` 一并误记为"基线红前后一致"。根因：该测试（`[mission][parity][build-wiring]`）运行期解析 CMake 文本——`set(SICNU_MISSION_TASK_SPACE_SOURCES …)` 的字面条目必须**恰好等于**三个 mission gate 测试 TU 的 include 闭包（缺一条、多一条都失败），`add_executable(test_mission_timeline_surface …)` 的字面条目必须恰好等于其 include 闭包（#1300 回归门禁）。R3 删除了该变量、把 `test_mission_timeline_surface` 改为链接夹具，两处字面清单随之消失。处置（GOAL 默认 #2：回退源列表、不改测试源码）：在原位置逐字恢复 `set(SICNU_MISSION_TASK_SPACE_SOURCES …)` trio，并由 `test_fixture_workbench_shell` 消费该变量（夹具成员集合不变，门禁继续守护夹具清单）；`test_mission_timeline_surface` 的 `add_executable` 回退为 master 的字面 9 个 TU、去掉夹具链接。结果：rc=0（73 断言 / 8 用例，与前态逐字一致）；9 个 TU 各剩 1 个直接编译者，不构成命中。教训：**读 CMake 文本的测试是任何源列表改动的消费者**，见 D-035。

## D-035 · 读 CMake 文本的元测试纳入收口验证；`test_build_wiring_drift` 两条规则的处置（R10）
`grep -l CMakeLists tests/*.cpp` 得 37 个在运行期读取 CMake 文本的测试目标，此前各轮均未构建运行（它们不直接编译生产源，不在"被切换目标"集合内）。R10 构建并运行：35 个 rc=0；`test_gdal_errors` rc=42 是运行目录造成的假阳性（它按 `QDir::current()/../../../CMakeLists.txt` 取路径，只在 ctest 的工作目录 `.build/<preset>/tests` 下成立）；`test_build_wiring_drift` rc=42 是**本 track 引入的回归**（同一二进制读 master 文本 rc=0：85 断言 / 12 用例全过，证据 /tmp/tbd-run-test_build_wiring_drift-MASTERTEXT.txt）。该门禁把 tests/ 下一切嵌入生产源的目标（含夹具库）建模：
- **规则 11**（伴生实现）：嵌入 TU 使用了某项目头，其同名 `.cpp` 必须由本目标嵌入或链接闭包内某目标编译。夹具的链接面窄于 master 上各消费者的并集。处置：夹具声明对提供者的依赖（D-028 同类）——`agent_tools` + `sicnu_agent` + `test_fixture_workbench_shell`（`mission_tools.cpp.o` 实测引用 `missionStageKey`）、`app_pipeline` + `sicnu_workflow`、`editing` + `sicnu_agent`、`app_shell` + `sicnu_workflow_runtime` + `test_fixture_workflow_canvas`（`workflow_session_controller.cpp.o` 实测引用 `PipelineCanvasWidget::*`；均为静态档，不改变消费者的共享库加载边）、`dialog_forms` + `sicnu_ui_language`。唯一例外 `sicnu_algorithm_dialog.cpp`：其目标文件不引用任何 MainWindow 符号（nm 为空），门禁因 TU 自身的 `SicnuAlgorithmDialog::closeEvent` 覆写与 `main_window.h` 声明的 `QgisDesktopWindow::closeEvent` 同名而判"使用了 main_window.h"，要求嵌入者链接 `sicnu_geo_rs_shell`（`EXCLUDE_FROM_ALL` 的整壳静态库）——不能挂到 25 个消费者上。处置：该 TU 退出夹具，按 master 原位回到 `test_gui_wave8_short_help_dialog` / `test_m2_batch_b_dialogs` 的源列表；命中数 7 → 8，登记 needs-source-seam（接缝：删掉该 TU 未使用的 `#include "main_window.h"`）。
- **规则 13**（AUTOMOC）：嵌入 TU 触及 Q_OBJECT 元对象而目标 `AUTOMOC OFF` 且链接闭包里没有 AUTOMOC-on 目标编译该类 → 报漂移。它不认识 `qt6_wrap_cpp` 的逐头 moc。改门禁测试源越权且 GOAL 禁止。先试的 (d)"夹具改纯 `AUTOMOC ON`、撤掉逐头 moc"（依据：AUTOMOC 同名头规则生成的集合与 master 消费者自编译时相同）被收口构建**证伪**：`test_r27_t04_async_bench` 的链接行里 `libqgis_app_classify.a` 先于 `test_fixture_app_shell.a`，前者自带的捆绑 moc 已定义 `RsClassifyWorkflowController::*`，后者因消费者还需要 app_shell 的另一个 moc 而被整体拉入 → `multiple definition`。捆绑 moc 只要被拉入就是整体，而生产静态库普遍与夹具共享 TU（`qgis_app_classify`、`sicnu_geo_rs_shell` 等都编译其中的成员）——**逐头粒度是正确性要求，不是风格**；R1 冲突的真实来源另见 D-006 更正（调用点重复传入同一 TU 的迁移半程状态）。终态处置 (θ)：保留逐头 moc（`qt6_wrap_cpp(TARGET)` + 107 条头清单 + D-023/D-031 补丁），11 个带 moc 的夹具改 `AUTOMOC ON`——`qt6_wrap_cpp` 给输入头打的目录级 `SKIP_AUTOMOC` 使 AUTOMOC 不会重复生成它们（Qt 文档记载的组合），门禁规则 13 得以满足；D-029 的复位 helper 删除（复位会让夹具自身的 AUTOMOC 把这些头再捆绑一份，与逐头对象同档重复）。`SKIP_AUTOMOC` 的目录级效应只剩一个承受者：直接编译夹具成员的目标失去自带 moc——终态唯一实例是 D-034 的 `test_mission_timeline_surface`（编译 9 个 workbench 成员），让它链接 `test_fixture_workbench_shell` 取 moc。`mcp_http_bridge.cpp` 的 `#include "x.moc"` 由 AUTOMOC 原生处理，其 moc 清单条目与 `tests/__/src/agent` 包含目录随之删除。

另记（同一轮）：把 AUTOMOC 从 OFF 改回 ON 后，ninja 把 R1 首次尝试留下的 `test_fixture_dialog` 捆绑对象（02:41）视为最新——对象 mtime 不早于其输入、autogen 目标未重跑，`ninja -n -d explain` 报 "no work to do"；`ar t` 审计发现档内同时存在旧捆绑（4 个 moc 符号）与逐头对象，链接不报错但捆绑粒度悄然复活。删除 `CMakeFiles/test_fixture_dialog.dir/test_fixture_dialog_autogen` 与 `tests/test_fixture_dialog_autogen` 后重建，捆绑对象为空（0 个 moc 符号）。档级审计（/tmp/tbd-archive-audit.py）：11 个 Qt 夹具、107 个逐头 moc 对象与清单逐一相符、捆绑对象均无 moc 符号。教训写入 docs 规则 8。

## D-036 · 收尾两处登记（R10，审查 F35/F36 补记）
- `tests/CMakeLists.txt` 中 4 个 ensemble 测试块（`test_ensemble_detection` / `_scene` / `_parallel` / `test_r35_t02_ensemble_acquire_cancel`，master 约 16507–16801 行）整体下移，为夹具定义块让位；块级提取对比逐字不变（审查 R-04 以块提取 diff 为空核实）。
- `test_fixture_outputs_framework` 链接 `Qt6::Core`：`mcp_resources.cpp` 经 `execution_id.h` 引入 `<QString>`，master 漂移后该头不再自带 Qt 包含路径（收口构建编译器实证 `QString` not found）；只补包含面，不链接任何 Qt 代码，夹具保持 `AUTOMOC OFF`。
- BASELINE.md 是 Phase 0 快照，不再改写；其中"Qt 组一律 AUTOMOC OFF"的陈述已由 D-035 取代，已在该行补"终态见 D-035"指针。

## D-037 · 夹具链接不得继承无关的条件守卫（R10 收口后由 runbook 的本地门禁发现的回归）
**现象**：`bash scripts/local-gate.sh --fast` 的 build 步失败——`tests/surface_mcp_host` 链接报 `undefined reference to McpServer::McpServer(QObject*)` / `start` / `~McpServer`。**归属核对**：R4 前态（master 配方）构建日志 `/tmp/tbd-build-r4-before.log:9906` 为 `[126/208] Linking CXX executable tests/surface_mcp_host`（无 FAILED），而 R10 收口构建 `/tmp/tbd-closure-build2.log:349` FAILED——即 master 能链接、本 track 不能，是**本 track 引入的回归**。此前 EVIDENCE/PR_BODY 把它写成"master 配方自身从未正确链接"是把同批 FAILED 的 `test_obia_main_window`（该目标在 master 配方下确有 FAILED：`tbd-build-r4-before.log:10177`，`vtable for sicnu::app::GuiJobHandle`）的归属错套了过来；机械分类器原本就把它判为 REGRESSED，是人工复核改成了同红——错在人工那一步。
**根因**：R4 变换器把 `target_link_libraries(<t> … test_fixture_…)` 追加在目标原有最后一条 `target_link_libraries` 之后；对 `surface_mcp_host` / `surface_snapshot_gen` 而言那是 `if(TARGET jsoncpp)` 内的 `target_link_libraries(<t> PRIVATE jsoncpp)`。顶层 `CMakeLists.txt`（732–760 行）只在存在上游/vcpkg 的 `jsoncpp` 目标或 Ubuntu 的 `jsoncpp_lib`/`jsoncpp_static` 时创建 `jsoncpp` 目标；Arch（pkg-config-only，CMakeCache `jsoncpp_DIR-NOTFOUND`）走 find_path/find_library 回退、**没有该目标** → 守卫为假 → 夹具链接一并被跳过，可执行文件既没有源也没有夹具。同一形态还有 `test_perf_observatory`（`if(TARGET Sicnu::session_map)`）与 `test_app_swarm_w4_16`（`if(TARGET test_app_swarm_w4_16)` 内嵌 `if(TARGET qgis_app_classify)`）——这两个守卫在 linux-dev 上为真，只会在别的配置上断，本机不可见。`surface_snapshot_gen` 之所以没报错：它的主 TU 不引用被移走的两个源的任何符号（ninja 从未重链过它，12:22 的二进制是陈旧产物），守卫同样是对的错。**此前各轮为何没抓到**：R4 后态构建的目标清单不含 `surface_mcp_host`（`/tmp/tbd-build-r4-after.log` 无任何相关行），其 R4 后态运行记录为 `timeout: … surface_mcp_host: 没有那个文件或目录`，被当作"无二进制"略过；收口构建虽报了 FAILED，却被上述错误归属抹平。
**处置**：四处夹具链接移出守卫（原 `if/endif` 块恢复为与 master 逐字相同，各加一行注释说明"夹具替代的是哪些源"）。`surface_mcp_host` 是 `test_surface_e2e` 实际拉起的 stdio 宿主（`SICNU_TEST_SURFACE_HOST`），它链接不上意味着该测试在 Arch 类主机上必然失败。
**验证**：`ninja -j2` 重建 rc=0；`surface_mcp_host` 运行 rc=0（打印 sandbox 行后在 EOF 正常退出）；`test_surface_protocol` 103 断言 / 10 用例、`test_surface_e2e` 4771 断言 / 1 用例全过；`surface_snapshot_gen` rc=2 用法提示与 R4 前态输出逐字相同；`test_perf_observatory` 13294 断言 / 9 用例、`test_app_swarm_w4_16` 30 断言 / 6 用例全过；读 CMake 文本的两道门禁不变（`test_build_wiring_drift` 85/12、`test_mission_surface_parity` 73/8）；收口全量构建 **FAILED=1**（仅 `test_obia_main_window`），干跑同集合只剩这 1 步；债务脚本（8 / 115 / 90，`--json` exit 0）、夹具清单（22 / 169 / 107 / 249）、gate 3 均不变；本地门禁以默认目标集 `--fast --skip node,translations` **exit=0**。
**结构扫描**（防同类）：对全部 328 条含夹具的 `target_link_libraries` 调用计算所在 `if()` 栈并与目标定义处的 `if()` 栈比对——22 条位于守卫之下；修复后每一条要么与目标定义同守卫（嵌入 Python lane、`if(TARGET qgis_app_classify)` 块等），要么以目标自身存在为条件（`if(TARGET <t>)`），"守卫不含定义处守卫"的为 0。规则写入 docs（规则 2）。**教训**：机械判出的 REGRESSED，在没有一行前态日志证明"之前也失败"之前不得改判。
