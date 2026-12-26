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

审查 #1 结论：修复后脚本 250/1193/174 与独立第二解释器逐项一致（containment 精确，全部 delta 对账到具名 CMake 行）；6 个抽样目标的归属与 CMake 文本逐一相符。
