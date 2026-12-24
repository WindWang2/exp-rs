# DECISIONS — run-history-cross-project-and-bridge-sync-202612

格式：`D-n · 决策 · 备选项 · 取定 + 依据`。全程 unattended，所有裁决记此处。

## D-1 · 构建预设名
- 备选：(a) GOAL 正文的 `build-dev`；(b) 仓库实际存在的 `linux-dev`。
- 取定：**(b) `linux-dev`**。依据：CMakePresets.json:19/:122 实测存在、AGENTS.md §2 与历史 track 一致；`build-dev` 在 CMakePresets.json 中不存在（GOAL 正文陈旧表述）。构建目录 `.build/linux-dev`。

## D-2 · 聚合/导出/清理代码的放置
- 备选：(a) 全部进 `run_record_store.{h,cpp}`；(b) 声明追加到 `run_record_store.h`、实现全部在新文件 `run_record_export.{h,cpp}`；(c) 完全独立于 store 命名空间的新模块。
- 取定：**(b)**。依据：GOAL 头部约定（新方法优先新文件；store.h 只追加声明）；`run_record_store.cpp` 被 #2863 持有，实现落在其中即违反只读约束。`run_record_export.{h,cpp}` 同时承载导出/清理/聚合三块 Qt-free 逻辑（同一链接单元 `sicnu_run_history_core`，与 store.h 的声明配对）。不改既有 `list/find/pin/counts` 签名。

## D-3 · tests/CMakeLists.txt 注册行（该文件被 4 条开放 PR 持有）
- 备选：(a) 不改，注册列为后续项；(b) 按 GOAL Write scope 明文授权追加注册行。
- 取定：**(b)**。依据：GOAL Write scope 逐字包含"`tests/CMakeLists.txt` 的注册行"；注册为纯追加（新 add_executable 块 + sicnu_discover_tests），与 4 条 PR 的改动区域（各自新增测试块）冲突面最小；rebase 冲突时按 resolving-merge-conflicts 技能处理。风险已识别并接受。

## D-4 · 聚合视图的写操作边界
- 备选：(a) 聚合视图禁用全部写按钮（pin/rerun）；(b) pin 路由回原册执行。
- 取定：**(a) 禁用**。依据：GOAL Mission"只读聚合各项目治理 DB……不改写任何项目的数据库"；(b) 需要为每行携带可写册句柄，复杂度不成比例（YAGNI）；用户可切回单项目视图做 pin/rerun。清理同理：面板清理入口只在单项目（打开册）视图可用，聚合视图不提供跨项目删除。

## D-5 · ADR 0213 "跨项目视图"一节的落点
- 备选：(a) 直接改 `docs/adr/0213-run-history-record.md`；(b) 写进 `docs/adr/README.md` 待办 + PR_BODY 注明。
- 取定：**(b)**。依据：GOAL 头部明文（该 ADR 被 #2867 持有，未合入前不改）；`docs/adr/README.md` 实测未被任何开放 PR 持有。

## D-6 · 聚合数据来源与限量
- 取定：册列表 = `RecentProjects::list(sessionDataDir())`（Qt-free core 收路径参数）逐项 `defaultStorePathFor` + 当前打开工作区 `storePath()`，按路径去重，截断 ≤30 册；每册最近 1,000 条（复用 filter.limit 语义 + ORDER BY finished_at_ms DESC）；单册打开全部走 `SQLITE_OPEN_READONLY` + `query_only`（照 openReadOnly 语义）；缺表/损坏/schema 版本较新 → unreadable 列表，界面标注"不可读"，不中断。依据：GOAL autonomy default 4 + 子代理 #1 证实的前向容忍行为（gov_meta 版本 > 1 连只读都拒绝——聚合按同类处置）。

## D-7 · r40 两测试无版本闸门
- 事实：`r40_c_e2e_pi_1_7`、`r40_c_agent_dir_isolation` 不检查 installedVersion，devDep 升 1.11.0 后会真实运行。
- 取定：不添闸门、不冻结它们——升版后照常运行，作为 1.11.0 兼容性的额外证据；若失败按 GOAL autonomy default 2 分流（扩展侧 → 最小修正逐条记录；服务端 → OUT_OF_SCOPE）。依据：它们的存在正是"桥接对 1.11.0 是否仍工作"的最直接信号；加版本闸反而减少证据面。

## D-8 · 聚合行携带的"项目"标注
- 取定：聚合记录增加 `projectLabel`（项目文件 completeBaseName）与 `projectPath` 两个字段（Qt-free 值语义，不进 sicnu.run-record/1 schema——聚合是视图层的投影，不落盘）。模型列 = 既有 7 列 + Project 列。依据：GOAL"跳转到所属项目"需要路径；不落盘则零迁移成本。

## D-9 · CLI export/prune 的分发接线
- 事实：`cli_commands.cpp` 被 #2863 持有，`command == "history"` 分支不可改。
- 取定：`history export` / `history prune` 实现完整写入 `history_commands.{h,cpp}`（新的 `commandHistoryExport` / `commandHistoryPrune` 函数），分发接线列为后续项；测试直接驱动命令函数（照 cli_history_fixture 范式），不依赖 cli_commands.cpp。依据：GOAL Write scope 预案"实现文件，分发接线视开放 PR 而定"。

## D-10 · cli_history_export 的测试形态
- 备选：(a) C++ Catch2；(b) Python e2e（GOAL 命名 `tests/cli_history_export.py`）。
- 取定：**(b)** Python 驱动真实二进制（照 GOAL 命名）；注册照仓库既有 Python 测试范式（先查 tests/CMakeLists.txt 既有 .py 注册行再照抄）。若仓库无 .py 测试先例，则以 CMake `add_test` 包 `python3` 命令实现并记此处。

## D-11 · 导出脱敏的再保证
- 取定：导出直接使用记录内已脱敏字段（RunRecord 自带 basename 化 + 凭据 redaction）；导出层不"解包"任何原始值，CSV/JSON 同源同脱敏。附加断言进测试：导出内容中不得出现以 `/` 或 `X:\` 开头的参数值（pathReduced=false 的值除外——本就非路径）。依据：GOAL"脱敏：参数摘要中的路径只保留文件名"（记录层已完成），导出层只负责不放大。

## D-12 · local-gate 的受影响测试默认族（--fast）
- 取定：`--fast` 默认 ctest -R `'test_run_record|test_run_record_store|test_run_history|test_run_rerun|test_run_history_cross_project|test_run_record_export|cli_history_export|cli_history|test_theme_selector_parity'` + Node 套件 + 翻译新鲜度 + 不可判定词 + .github 零改动；`--full` 追加全量 ctest。`--tests` 参数覆盖默认族；给定 regex 在 ctest 中匹配 0 个测试 → 该步 FAIL（空选择拒绝通过）。依据：GOAL completion gate 4 的空选择反例。
