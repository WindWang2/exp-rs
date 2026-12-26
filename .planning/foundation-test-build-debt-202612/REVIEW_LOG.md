# REVIEW_LOG — foundation-test-build-debt-202612

三份独立只读审查的发现与处置；P0/P1 必须为 0（fixed or justified）。
- R-01 = 子代理 #1：Phase 0 基线审计（自写第二解释器逐项对账）。
- R-02 = 子代理 #2：内循环对抗审查（隔离语义：静态初始化顺序、单例共享、桩可见性、PIC/链接顺序、误删源、双定义静默择一）。
- R-03 = 子代理 #3：Standards/Spec 审查（AGENTS.md 四准则 + Completion gate 九条逐条核验）。

| # | 审查人 | 范围 | 发现 ID | 级别 | 状态 |
| --- | --- | --- | --- | --- | --- |
| R-01 | 子代理 #1（Phase 0 基线审计） | 度量脚本独立复算 + 前置记录核验 | F01 | P0 | **fixed**：`_eval_cond` 对 bare 变量操作数未解引用（CMP0054 语义）→ w4_production 路由全落 else、`test_processing_swarm_w4_44` 的 11 源丢失。已加 `_deref()`；复验 temporal_time.cpp→w4_44、gdal_dataset_wrapper=12 |
| R-01 | | | F02 | P0 | **fixed**：`include()` 未处理 → `SicnuMissionRuntimeSources.cmake` 的 17 源 ×4 门禁目标全漏。已加 `_run_include`（路径解析 + 循环护栏）+ `get_filename_component` 仿真 + 绝对路径→仓库相对归一化；复验 mission_run_authority=4 目标 |
| R-01 | | | F03 | P1 | **fixed**：BASELINE 数字按修复后脚本重生成（250/1193/174，与独立复算逐项一致） |
| R-01 | | | F04 | P1 | **fixed**：§3.1 对账表重写（gdal_dataset_wrapper 12=11 直接+1 helper；raw-grep 249 vs 目标口径 250 的构成差异说明） |
| R-01 | | | F05 | P2 | **fixed**：对话框家族 24 = 23 helper 调用 + 1 手工仿写 `test_parity_state_mirror_r4`（:18448），已写入 §4.2 与 R1 消费者清单 |
| R-01 | | | F06 | P2 | **fixed**：mission_runtime 组消费者 2→6（4 门禁目标）；§4.2 分组表重排（新增 `mission_runtime_gate` 组） |
| R-01 | | | F07 | P2 | **justified**：`if(TARGET x)` 保持 union 语义（None→两分支都跑）。理由：现文件中相关守卫（`qgis_app_classify`、`sicnu_operators`）在真实 configure 为真，union 恰好覆盖；若改为 definite-False 需预载 src/** 目标宇宙，超出解析器职责；union 的过归因方向一致、偏保守（多修不漏修） |
| R-01 | | | F08 | P2 | **fixed**：`cmake_parse_arguments` 选项关键字现绑 TRUE（此前从不绑定） |
| R-01 | | | F09 | P2 | **fixed**：修复过程中引入的 prefix-before-strip 回归（PARSE_ARGV 前缀错位）当场发现并修复；BASELINE 各节一次性重生成 |
| R-01 | | | F10 | P3 | **fixed**：foreach ITEMS/LISTS/plain 三种形态均先展开再按 `;`/空白切分 |
| R-01 | | | F11 | P3 | **fixed**：PARSE_ARGV 0 走 ARGV 分支 |
| R-01 | | | F12 | P3 | **fixed**：`read_commands` 用引号感知的 `_last_unquoted_paren` |
| R-01 | | | F13 | P3 | **fixed**：`while()` 块整体跳过（今日无实例） |
| R-02 | 子代理 #2（对抗审查，隔离语义） | R1–R3 夹具库 CMake 文本 + 决策一致性 | F14 | P1 | **fixed/documented**：R3 经 `$<LINK_ONLY>` 给 44 个消费二进制新增 `sicnu_agent.so` 加载边（此前不加载）——静态初始化实例化点审计为低风险（SpatialToolRegistry app 驱动填充、访问器函数局部静态、门禁仅 Q_OS_LINUX 门控）；已写入 D-014 第 3 条并附回退路径 |
| R-02 | | | F15 | P2 | **fixed**：`digest.cpp` 同时存在于夹具档、`Sicnu::Geospatial`（静态）与 `sicnu_processing`（共享）；`test_export_archive` 共链竞争档——"夹具档先于生产档"不变式写入 D-014 + docs 规则 6 |
| R-02 | | | F16 | P2 | **fixed**：`sicnu_geo_rs_shell` 以 3 个 shell 私有宏编译 workbench 源（与夹具字节级不同）——写入 D-014 第 2 条 |
| R-02 | | | F17 | P2 | **fixed**：`test_fixture_run_history` 补 `${CMAKE_SOURCE_DIR}/src/app` 包含（D-017 规则 3 对齐）并复验 3 目标 |
| R-02 | | | F18 | P2 | **fixed**：R3 构建与前后运行证据补齐（48 目标 = 46 rc=0 + 2 基线红 parity 一致；构建期修复 Qt6::Xml ×2、help_gui 档序 ×2） |
| R-02 | | | F19 | P3 | **fixed**：死变量 `set(SICNU_MISSION_RUNTIME_SOURCES …)` 删除并留注释 |
| R-02 | | | F20 | P3 | **fixed**：BASELINE §4.2 的 `AUTOMOC ON` 陈述改为指向 D-006/D-017/D-019 |
| R-02 | | | F21 | P3 | **fixed**：docs 规则 6 增补 whole-archive 永久禁令与档序不变式 |
| R-02 | | | F22 | P3 | **fixed**：transformer 二次缺陷（独立链接调用插在消费方一行式链接语句之前 → help_gui 档序失败）——D-019 固化"最后一条链接语句之后"规则 |
| R-02 | | 结论 | | | P0=0, P1=1（已文档化）；隔离语义保持：42 个夹具成员 TU 无宏依赖代码、moc 粒度复原、无源丢失、47/48 目标前后一致（1 个为基线红 parity） |

审查 #1 结论：修复后脚本 250/1193/174 与独立第二解释器逐项一致（containment 精确，全部 delta 对账到具名 CMake 行）；6 个抽样目标的归属与 CMake 文本逐一相符。
