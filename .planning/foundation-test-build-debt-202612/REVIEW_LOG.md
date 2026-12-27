# REVIEW_LOG — foundation-test-build-debt-202612

四份独立审查的发现与处置；P0/P1 必须为 0（fixed or justified）。"级别·状态"合写一格：`P0 fixed` / `P1 justified` 等。
- R-01 = 子代理 #1：Phase 0 基线审计（自写第二解释器逐项对账）。
- R-02 = 子代理 #2：内循环对抗审查（隔离语义：静态初始化顺序、单例共享、桩可见性、PIC/链接顺序、误删源、双定义静默择一）。
- R-03 = 主代理收口复核（R10：全量重建 + 逐目标运行比对 + 读 CMake 文本的元测试）。
- R-04 = 子代理 #3：Standards/Spec 审查（AGENTS.md 四准则 + Completion gate 九条逐条核验）。
- R-05 = 主代理终检（runbook 第 7 步 `scripts/local-gate.sh` + 守卫结构扫描；在 R-04 之后执行）。

| # | 审查人 | 范围 | 发现 ID | 级别·状态 | 处置 |
| --- | --- | --- | --- | --- | --- |
| R-01 | 子代理 #1（Phase 0 基线审计） | 度量脚本独立复算 + 前置记录核验 | F01 | P0 fixed | `_eval_cond` 对 bare 变量操作数未解引用（CMP0054 语义）→ w4_production 路由全落 else、`test_processing_swarm_w4_44` 的 11 源丢失。已加 `_deref()`；复验 temporal_time.cpp→w4_44、gdal_dataset_wrapper=12 |
| R-01 | | | F02 | P0 fixed | `include()` 未处理 → `SicnuMissionRuntimeSources.cmake` 的 17 源 ×4 门禁目标全漏。已加 `_run_include`（路径解析 + 循环护栏）+ `get_filename_component` 仿真 + 绝对路径→仓库相对归一化；复验 mission_run_authority=4 目标 |
| R-01 | | | F03 | P1 fixed | BASELINE 数字按修复后脚本重生成（250/1193/174，与独立复算逐项一致） |
| R-01 | | | F04 | P1 fixed | §3.1 对账表重写（gdal_dataset_wrapper 12=11 直接+1 helper；raw-grep 249 vs 目标口径 250 的构成差异说明） |
| R-01 | | | F05 | P2 fixed | 对话框家族 24 = 23 helper 调用 + 1 手工仿写 `test_parity_state_mirror_r4`（:18448），已写入 §4.2 与 R1 消费者清单 |
| R-01 | | | F06 | P2 fixed | mission_runtime 组消费者 2→6（4 门禁目标）；§4.2 分组表重排（新增 `mission_runtime_gate` 组） |
| R-01 | | | F07 | P2 justified | `if(TARGET x)` 保持 union 语义（None→两分支都跑）。理由：现文件中相关守卫（`qgis_app_classify`、`sicnu_operators`）在真实 configure 为真，union 恰好覆盖；若改为 definite-False 需预载 src/** 目标宇宙，超出解析器职责；union 的过归因方向一致、偏保守（多修不漏修） |
| R-01 | | | F08 | P2 fixed | `cmake_parse_arguments` 选项关键字现绑 TRUE（此前从不绑定） |
| R-01 | | | F09 | P2 fixed | 修复过程中引入的 prefix-before-strip 回归（PARSE_ARGV 前缀错位）当场发现并修复；BASELINE 各节一次性重生成 |
| R-01 | | | F10 | P3 fixed | foreach ITEMS/LISTS/plain 三种形态均先展开再按 `;`/空白切分 |
| R-01 | | | F11 | P3 fixed | PARSE_ARGV 0 走 ARGV 分支 |
| R-01 | | | F12 | P3 fixed | `read_commands` 用引号感知的 `_last_unquoted_paren` |
| R-01 | | | F13 | P3 fixed | `while()` 块整体跳过（今日无实例） |
| R-02 | 子代理 #2（对抗审查，隔离语义） | R1–R3 夹具库 CMake 文本 + 决策一致性 | F14 | P1 fixed/documented | R3 经 `$<LINK_ONLY>` 给 44 个消费二进制新增 `sicnu_agent.so` 加载边（此前不加载）——静态初始化实例化点审计为低风险（SpatialToolRegistry app 驱动填充、访问器函数局部静态、门禁仅 Q_OS_LINUX 门控）；已写入 D-014 第 3 条并附回退路径 |
| R-02 | | | F15 | P2 fixed | `digest.cpp` 同时存在于夹具档、`Sicnu::Geospatial`（静态）与 `sicnu_processing`（共享）；`test_export_archive` 共链竞争档——"夹具档先于生产档"不变式写入 D-014 + docs 规则 6 |
| R-02 | | | F16 | P2 fixed | `sicnu_geo_rs_shell` 以 3 个 shell 私有宏编译 workbench 源（与夹具字节级不同）——写入 D-014 第 2 条 |
| R-02 | | | F17 | P2 fixed | `test_fixture_run_history` 补 `${CMAKE_SOURCE_DIR}/src/app` 包含（D-017 规则 3 对齐）并复验 3 目标 |
| R-02 | | | F18 | P2 fixed（R10 更正） | R3 构建与前后运行证据补齐（构建期修复 Qt6::Xml ×2、help_gui 档序 ×2）。原记"46 rc=0 + 2 基线红一致"有误：`test_mission_runtime_parity` 是基线红，`test_mission_surface_parity` 是 R3 引入的回归——见 F23 |
| R-02 | | | F19 | P3 fixed | 死变量 `set(SICNU_MISSION_RUNTIME_SOURCES …)` 删除并留注释 |
| R-02 | | | F20 | P3 fixed（R10 更正） | BASELINE §4.2 的 `AUTOMOC ON` 陈述改为指向 D-006/D-017/D-019。D-035 又把 Qt 夹具改回 `AUTOMOC ON`（D-006 的归因已更正），BASELINE 作为 Phase 0 快照不再改写 |
| R-02 | | | F21 | P3 fixed | docs 规则 6 增补 whole-archive 永久禁令与档序不变式 |
| R-02 | | | F22 | P3 fixed | transformer 二次缺陷（独立链接调用插在消费方一行式链接语句之前 → help_gui 档序失败）——D-019 固化"最后一条链接语句之后"规则 |
| R-03 | 主代理收口复核（R10） | 253 个被切换目标全量重建 + 运行比对；读 CMake 文本的 37 个元测试 | F23 | P0 fixed | `test_mission_surface_parity` 在 R3 前态 rc=0、后态 rc=42——它是解析 `tests/CMakeLists.txt` 字面清单的 build-wiring 契约，R3 删掉了被钉住的两处清单却被误记为基线红。D-034：逐字恢复 `set(SICNU_MISSION_TASK_SPACE_SOURCES …)`（夹具消费该变量）与 `test_mission_timeline_surface` 的字面 9 TU；复验 rc=0（73 断言 / 8 用例，与前态逐字一致） |
| R-03 | | | F24 | P0 fixed | `test_build_wiring_drift` 在 master 文本 rc=0（85/12）、本 track 文本 rc=42（2 用例）——回归。规则 13 不认识逐头 moc、规则 11 要求夹具自身链接闭包提供伴生实现。D-035：先试"纯 `AUTOMOC ON` 捆绑"被收口构建证伪（`test_r27_t04_async_bench` 与 `libqgis_app_classify.a` 的捆绑 `multiple definition`）；终态 = 保留逐头 moc + 夹具 `AUTOMOC ON`（`qt6_wrap_cpp` 的目录级 `SKIP_AUTOMOC` 使 AUTOMOC 不重复生成）、5 个夹具补声明提供者依赖、`sicnu_algorithm_dialog.cpp` 退出夹具（8 号剩余）。复验 rc=0（85/12） |
| R-03 | | | F25 | P1 fixed | 收口前各轮从未构建运行"读 CMake 文本但不编译生产源"的测试；R10 构建运行 37 个：35 rc=0，`test_gdal_errors` rc=42 为运行目录假阳性（按 ctest 口径复跑），其余即 F23/F24 |
| R-03 | | | F26 | P1 fixed | 一次性变换脚本的两处失误当场发现并修正：(a) 空行归一化波及约 30 处与 master 相同的双空行（无关改动）→ 改为只在删块接缝定点补行；(b) 重写 B2 段时丢失"从夹具删除 `sicnu_algorithm_dialog.cpp` 成员"的一行 → 补删后 moc 审计与门禁复验 |
| R-03 | | | F27 | P1 fixed | 把 `test_fixture_dialog` 的 AUTOMOC 从 OFF 改回 ON 后，ninja 把 R1 首次尝试遗留的捆绑对象（02:41）视为最新（`ninja -n -d explain` → "no work to do"），档内同时存在旧捆绑与逐头对象，链接不报错但捆绑粒度悄然复活。删除其 `*_autogen` 产物后重建；新增档级审计（逐头对象与清单逐一相符、捆绑对象无 moc 符号：11 个夹具 107 个对象 0 不一致）。教训写入 docs 规则 8 |
| R-04 | 子代理 #3（Standards/Spec 审查） | AGENTS.md §3 四准则 + 9 条 Completion gate 逐条核验 | F30 | P2 fixed | 文档规则 1 的 `# after add_library()` 与 D-022"统一 add_library → qt6_wrap_cpp → target_sources 顺序"跟 3 个夹具（dialog / run_history / workbench_shell）的实际排布（wrap 在 add_library 之前、moc 经源列表传入）不符。docs 改为如实陈述两种形态，D-022 补更正 |
| R-04 | | | F31 | P1 fixed（R-05 更正） | EVIDENCE/PR_BODY 的"290 = 同绿 241 + 同红 5 + 转绿 40 + 输出等价 3 + 回归 0"跟分类器产物（`REGRESSED 1` = surface_mcp_host）矛盾且分项和为 289。**审查指对了，当时的处置错了**：改为"同红 6"并写明归类依据"master 配方下从不链接"，而 R4 前态构建日志显示 master 配方下该目标链接成功——分类器判 REGRESSED 是对的，那是一处真实回归（F37）。终态：同绿 241 + 同红 5 + 转绿 40 + 输出等价 4 + 回归 0，分项和 290 |
| R-04 | | | F32 | P3 fixed | gate 3 证据"3,641 = 94 + 1,382 + 2,164"加和差 1：ctest 列表含 1 个重名（3,640 个唯一名），已写明 |
| R-04 | | | F33 | P3 fixed | R4 行括注"121 − 暂缓 stress − 7 幻影 − 2 基线坏构建豁免"算术不平（得 111）。改为引用可核验的清单文件（/tmp/tbd-r4-consumers.txt 112 行；7 个幻影另表） |
| R-04 | | | F34 | P3 fixed | PR_BODY"不能改为链接夹具"按字面自相矛盾（该目标既保留字面源又链接夹具取 moc）。改为"不能改为只链接夹具、删掉字面源" |
| R-04 | | | F35 | P3 fixed | 4 个 ensemble 测试块整体移位（逐字不变，审查以块提取 diff 为空核实）未登记 → D-036 补记 |
| R-04 | | | F36 | P3 fixed | BASELINE.md 的"Qt 组一律 AUTOMOC OFF + 旧因果"陈旧 → 该行补"终态见 D-035"指针（快照本身不改写） |
| R-05 | 主代理终检（本地门禁） | `scripts/local-gate.sh --fast`（runbook 第 7 步）+ 守卫结构扫描 | F37 | P0 fixed | 门禁 build 步 FAILED：`tests/surface_mcp_host` `undefined reference to McpServer::*`。R4 前态（master 配方）构建日志显示该目标正常链接（`[126/208]`，51 处 FAILED 中无它）——本 track 自 R4 起的回归，此前被误记为基线坏构建（F31、EVIDENCE R4 段）。根因：R4 变换器按 D-019"最后一条链接语句之后"插入夹具链接，而那句在 `if(TARGET jsoncpp)` 内；本机无 `jsoncpp` 目标 → 夹具链接被跳过。它是 `test_surface_e2e` 实际拉起的 stdio 宿主。D-037：四处链接移出无关守卫（`surface_mcp_host`、`surface_snapshot_gen`、`test_perf_observatory`、`test_app_swarm_w4_16`），原 `if/endif` 块与 master 逐字相同；复验 4 目标 + `test_surface_protocol`（103/10）+ `test_surface_e2e`（4771/1）全过，收口重建 FAILED=1，默认目标集门禁 exit=0 |
| R-05 | | | F38 | P2 fixed | 守卫结构扫描：328 条含夹具的 `target_link_libraries` 中 22 条位于 `if()` 之下，修复前 4 条的守卫不包含目标定义处的守卫（F37 的四处）；修复后 0。docs 规则 2 与 D-019 的插入规则同步补"守卫之外"约束 |
| R-05 | | | F39 | P2 fixed | EVIDENCE R4 段的"51 个基线坏构建"名单叙述不是从日志机械得出的：误含 mcp 家族（`surface_mcp_host`、`surface_snapshot_gen` 等），"修复 49"按 51−2 计算而多扣了不属该名单的 `surface_mcp_host`。改为 `grep ^FAILED` 的精确 51 名 + 终态复核（50 通过、`test_obia_main_window` 仍无二进制） |
| R-05 | | | F40 | P3 fixed | 门禁一次运行（--targets 变体）的唯一失败 `test_cli_history_dispatch_NOT_BUILT (Not Run)` 是从未构建的二进制的占位符被门禁正则 `cli_history` 命中（目标不在被切换集合、CMake 块与 master 相同）。构建该目标后消失；以挪开二进制 + `ctest -N` 复现并还原 |
| R-05 | | | F41 | P3 fixed | `/tmp/tbd-run-test_obia_main_window-final.txt` 只有一行 `rc=0` 而二进制不存在（验证脚本 noexe 分支写出的陈旧值）。EVIDENCE 加注，以收口构建日志 FAILED 与 `ls` 为准 |
| R-05 | | 结论 | | P0=0, P1=0（已修复） | 本地门禁默认目标集 `--fast --skip node,translations` exit=0；未加 --skip 时 node（`SICNU_TEST_PI_NODE_MODULES` 未设）与 translations（21 个问题与纯 master 普查 worktree 逐条相同）两项为环境/基线。gate 1/2/3/5/6/7/9 复跑不变，gate 8/9 在提交前复跑 |
| R-04 | | 结论 | | P0=0, P1=1（已修复） | 写范围零越界（`.gitignore` 5 行为 GOAL runbook 第 2 步所要求）；helper 签名逐字未动（function/cmake_parse_arguments 行集合与 master 完全一致）；diff 305 hunk 无空白噪声、无重排；22 夹具 / 169 成员 / 107 moc / 249 消费者三方互恰；`--json` 复算 90/115/8；8 条剩余全部登记接缝；gate 8/9 机械核验为 0；仓库内无 build* 目录。gate 4：ctest 2,158 / 2,161 通过，3 个失败均为基线红用例（EVIDENCE R10） |
| R-02 | | 结论 | | P0=0, P1=1（已文档化） | 隔离语义保持：42 个夹具成员 TU 无宏依赖代码、moc 粒度复原、无源丢失、47/48 目标前后一致（1 个为基线红 parity；另一项更正见 F18/F23） |

审查 #1 结论：修复后脚本 250/1193/174 与独立第二解释器逐项一致（containment 精确，全部 delta 对账到具名 CMake 行）；6 个抽样目标的归属与 CMake 文本逐一相符。
