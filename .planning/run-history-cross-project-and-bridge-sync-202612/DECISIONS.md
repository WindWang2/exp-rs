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

## D-13 · run_record_store.h 的声明追加范围
- 事实：实现全部落在新文件 `run_record_export.{h,cpp}` 后，`run_record_store.h` 无需任何改动（聚合/导出/清理都不需要动 RunRecordStore 类面）。
- 取定：**不追加**。依据：GOAL 头部"只在 run_record_store.h 追加声明"是许可而非义务；零改动进一步缩小与 #2863 的冲突面。

## D-14 · 聚合模型列布局
- 备选：(a) Project 列放第 0 列；(b) 追加为最后一列（索引 7）。
- 取定：**(b)**。依据：共享的 RunHistoryDelegate 按 `RunHistoryModel::Status`(=1)/`Pinned`(=6) 列索引绘制；把 Project 放前面会移位绘制且需改 delegate（#2867 不持有 delegate，但改动面无谓扩大）。列 = 既有 7 列 + Project(7)，delegate 零改动。

## D-15 · 聚合视图轮询
- 备选：(a) 1s 轮询照跑聚合；(b) 聚合模式下停轮询，切换/筛选变化时显式刷新。
- 取定：**(b)**。依据：单次聚合预算 ≤2s，1s 轮询会造成堆积；聚合是只读快照（GOAL Mission），filter/toggle 触发已覆盖筛选需求。showEvent 同理只在单册视图恢复轮询。

## D-16 · 聚合视图 count 标注
- 取定：`"%1 runs · N project(s) unreadable"`（n>0，tr 复数形式）/ `"%1 runs · N project(s)"`（n=0）。依据：GOAL"损坏册跳过并在界面标注不可读"；复数走 Qt tr %n。

## D-17 · WP B 的 CLI e2e 驱动方式
- 事实：`cli_commands.cpp`（分发）被 #2863 持有 → 接线为后续项 → 真实二进制暂不可达 `history export|prune`；`CliIO::finish/reportProgress/reportLog` 定义在被持有的 cli_commands.cpp，但 `extractGlobalFlags` 内联于 cli_commands.h。
- 备选：(a) fixture 内重写 envelope writer；(b) 镜像 TU + 源码漂移守卫；(c) 把整个 cli_commands.cpp 编进 fixture。
- 取定：**(b)**。`cli_history_export_cli_io.cpp` 逐字镜像三个 CliIO 成员，`test_run_record_export.cpp` 的 drift_guard 用例逐函数（规范化空白后）比对 `src/cli/cli_commands.cpp` 原文——fixture 驱动的就是真实命令体 + 真实 envelope 字节，镜像漂移立即红灯。(c) 的链接闭包（GDAL/help/Geospatial/…）脆弱性不成比例。

## D-18 · cli_history_export.py 的播种
- 取定：fixture 增加 `seed <db>` 模式，经真实 RunRecordStore API 建库播种（schema 由实现保证）；ctest 走 FIXTURES_SETUP（照 cli_history 范式），python 侧 db 缺失时自播（本地可独立复跑）。e2e 的 pin 再验证：apply 前额外 pin 一条旧记录，断言其幸存（"plan 后 pin 的记录仍不被删"）。

## D-19 · model-runtime-lifecycle.test.mjs 在本地门禁中的处理
- 事实：该文件在 origin/master 上**不存在**——它随未合并的 PR #2868 进入树。
- 取定：local-gate 的 Node 套件步骤在文件存在时纳入、不存在时输出 `not-executed (file arrives with open PR #2868)` 单列且不改整体退出码；#2868 合入后自动纳入。依据：GOAL autonomy default 2（不可用项 not-executed 单列）+ No-CI 口径下不能依赖未合并 PR 的文件。

## D-20 · 聚合数据来源不含会话目录全量扫描
- 备选：(a) 扫描磁盘上全部 *.governance.db；(b) 最近工程列表（RecentProjects）+ 当前工作区。
- 取定：**(b)**。依据：GOAL Work package A"来源 = 最近工程列表"；磁盘扫描会聚合到用户已遗忘/已删除工程，语义与隐私都不对；RecentProjects 自带 20 条上限 + missing 标记。

## D-21 · 提交切分
- 事实：WP A/B 共享新文件与注册块，按 hunks 拆分 commit 易错且无信息增益。
- 取定：A+B 一次 commit，C、D 各一次（共 3 次 + 首次 planning commit）。runbook 第 3 步"每个工作包 commit 一次"的意图（增量可回溯）由三次提交与 EVIDENCE 小节承担。

## D-22 · 聚合导出携带项目归属（review 2-P2 修复）
- 取定：`exportRunsJson/Csv/RunHistory` 追加可选 `projectLabels`（与 records 等长）；JSON 逐记录加 additive `"project"` 成员，CSV 追加尾列 `project`；仅聚合视图导出传入。`sicnu.run-history-export/1` 的 additive 演进不破坏既有消费。

## D-23 · CSV 公式注入中性化（review 2-P2 修复）
- 取定：csvCell 对首字符 `= + - @ TAB CR` 加 `'` 前缀（先例：`csvSafeCell`，cli/lab_batch_runner.cpp + scripts/run_classroom_batch.py::csv_safe；classroom-safety 13.0 的同一规则与字符集）。

## D-24 · 聚合部分读守卫（review 2-P2 修复）
- 取定：聚合对每册在**无收窄筛选**时比对 `counts().total` 与返回行数（受 perVolumeLimit 截断取 min），短少即整册转 unreadable 并给出 "partial read" 错误。根因（store list() 中途 CORRUPT 静默截断）在被持有的 run_record_store.cpp，本层守卫是可落地的唯一修复位；收窄筛选下期望行数不可知，不做误报。
- review 2-P2（prune 失败路径句柄泄漏）：**复核为误报**——现码 `sqlite3_step` 失败不 break，`sqlite3_finalize` 在两分支后必达（run_record_export.cpp:311-335），prepare 失败分支 stmt 为空无需 finalize；全 finalize 后 `sqlite3_close` 无 BUSY。REVIEW_LOG 记录反证。

## D-25 · gate `--skip` 与 P3 处置
- `--skip` 的依据：GOAL autonomy default 2（不可用项 not-executed 且整体退出码不变）+ 操作者显式选择（每步打印 SKIP，头部文档警示 `--skip build` 测的是陈旧产物）。PLAN.md 已声明。
- `--tests` 覆盖语义：修正 PLAN.md 措辞（后值覆盖），gate 头部本就写 "overrides"。
- `export 目标不可写` 归 E-6：bad-argument 视角可辩护；history.md 退出码表补该 case。
- export `source` 值改字面量 `all-projects`（schema 值不随 UI 语言漂移）；GUI 导出格式扩展名优先；python e2e 行数改 csv.reader；gate not-executed 在 summary 单列状态、/tmp 日志加 `$$`。
- AggregateOptions `0 = unbounded` 生产未用：保留（--fast 的默认常量与测试 maxVolumes=2 都经它；语义即文档）。
