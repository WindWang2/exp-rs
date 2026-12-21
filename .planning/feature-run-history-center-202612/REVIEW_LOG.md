# REVIEW_LOG — feature-run-history-center-202612

三份独立复核（GOAL 完成门槛 7：P0/P1 = 0）。每条发现标注严重级
（P0=破坏完成门槛或损坏数据；P1=正常使用可达的真实缺陷；P2=健壮性/边界；
P3=风格/瑕疵）与处置（Phase 7 修复或在 PR_BODY「未完成工作包」中论证）。

## 复核 #1 — Phase 0 基线审计（只读子代理 #1，2026-12-20）

范围：origin 状态、gh 登录态与开放 PR、引用材料存在性、.gitignore 白名单、
构建资源可测性、既有设施盘点。全程命令+退出码留痕于 EVIDENCE.md「Phase 0」节。

结论与发现：

- **[UNDETERMINED→已处置] 引用材料缺失**：`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md`
  与 `review/swarm-full-2026-11-10/FINAL_REPORT.md` 在本地与 origin/master 均不存在。
  处置（DECISIONS D-01）：以 GOAL 内联要求为准（毫秒精度时间戳往返、治理 DB 竞争安全），
  两条要求分别落入 `epochMsToJson/jsonToEpochMs` 往返测试与 store 并发/集成测试。
  无需等待材料，不构成阻塞。P0/P1 计数不计（非代码缺陷）。
- **[INFO] 开放 PR 为空**：`gh pr list --state open` → `[]`，无文件重叠需剔除。
- **[INFO] 基线即 origin/master**：`07758c42c` 无漂移。
- **[INFO] 既有内存式历史面板**（`src/app/workbench/processing_history_model.*`，
  cap 5000、重启即失）：与本 track 持久化记录互补不冲突（D-04），旧面板不在写范围。
- 白名单判据备注：`git check-ignore -v` 对白名单命中路径打印 `!` 规则且 exit 0，
  「未忽略」以 plain 形式 exit 1 为准（EVIDENCE 有双形式留痕）。

**复核 #1 判定：P0 = 0，P1 = 0。**

## 复核 #2 — 对抗审查（只读子代理 #2，2026-12-21）

范围：全部新增/钩子文件逐一通读（含 GOAL/DECISIONS/ADR 对照）。审查者明确
验证为干净的方面：互斥单序无逆路径、noteTaskSurface 上限与恰好消费、滚动上限
边界正确、REAL ms 往返精确、fork 源文件所有路径只读、导出仅写操作者选择路径、
终态钩子语义增量、CLI 退出码表与代码一致、测试无硬编码路径/无午夜竞态。

### P1（4 项，Phase 7 全部修复）

| # | 发现 | 位置 | 处置 |
|---|---|---|---|
| 2-P1-1 | 一键重跑原样再提交 basename 脱敏后的参数——绝对路径输入的重跑无法复现原运行（甚至静默解析到同名错误文件）；测试用例全是已基名化的值，无法暴露 | run_history_dialog.cpp:396-419 + run_record.cpp:124-136 | 路径启发式收紧为"绝对路径才 basename 化"（同修 2-P2-4）+ 记录时对被缩减条目加 `pathReduced` 附加标记 + `rerunDrifts` 新增"pathReduced"漂移项，确认对话框（默认 Cancel）要求用户确认后再提交 |
| 2-P1-2 | 1 秒轮询 `refresh()` 不带任何筛选/搜索——筛选视图每秒回弹全量列表 | run_history_dialog.cpp:235-246 vs 282-309 | 筛选构造提取单一辅助路径，`refresh()` 与 `applyFilters()` 共用（Phase 7） |
| 2-P1-3 | CLI `history` 文档称只读，实际 `SQLITE_OPEN_READWRITE\|CREATE` + WAL + DDL——`history list project.qgz` 会凭空创建治理 DB（与复核 #3 3-P1-3 同源） | history_commands.cpp:112-116、run_record_store.cpp:221-298 | CLI 路径改无 CREATE 打开：目标 DB 不存在 → `E-6:INVALID_INPUT`（提示先在应用内运行一次以建立历史）；已存在但打不开 → `E-6`（对齐已发布退出码表与 outputs 家族，吸收 3-P2-3）；文档/PR_BODY 同步 |
| 2-P1-4 | 打开失败会先 close 掉原可用句柄且对话框 `m_openStorePath` 成功才赋值——A→B 切换失败后回到 A 永久降级会话本地 | run_record_store.cpp:215-219、run_history_dialog.cpp:225-233 | store：打开走局部句柄，成功才换入 `m_db`；dialog：provider 答案与 `m_openStorePath` 不同且未成功打开时清除闩（Phase 7） |

### P2（8 项）

| # | 发现 | 处置 |
|---|---|---|
| 2-P2-1 | camelCase 凭据键（`privateKey` 等）不脱敏（两份实现：run_record.cpp 与 conversation_checkpoint_store.cpp redactValue） | 键归一化（去 `-`/`_` + 小写）后匹配无分隔词干；两处同修 |
| 2-P2-2 | 非凭据键下的含密值（`uri`/`connection` 内嵌 `password=`）、logTail、metrics 原样入库 | 值级 scrub（`password=…`/URI userinfo → `[redacted]`）+ 单行长度界限 + metrics 凭据键递归脱敏 |
| 2-P2-3 | `scrubPaths` 破坏嵌套路径 URL（`https://host/data/scene.tif` → `https://hostscene.tif`）；既有测试单段 URL 结构性免疫 | POSIX/Windows 模式锚定"行首或空白/引号后"，嵌套 URL 段不再命中；补嵌套 URL 测试 |
| 2-P2-4 | 非路径含 `/` 字符串（表达式 `(B4-B8)/(B4+B8)`、日期 `2024/12/01`）被错误 basename 化 | 并入 2-P1-1 启发式收紧（非绝对路径原样保留） |
| 2-P2-5 | `rerunParams` 把 `(null)`/`[array:N]`/`[object]` 占位串当真值再提交，null 类型漂移检查还放行 | 占位类型不再进 params；`rerunDrifts` 对 null/array/object 出"不可复原，已省略"漂移项 |
| 2-P2-6 | 跨进程去重竞态：SELECT 与 INSERT 无事务，UNIQUE 冲突被报成写失败告警 | `INSERT OR IGNORE` + 影响行数为 0 时按去重成功处理 |
| 2-P2-7 | `recordTerminalRun` 无异常隔离——抛出会穿透任务终态回调（回调已被擦除，恰好一次被破坏） | catch-all 包裹 + 走既有 warning sink（放 store 内实现，task_center 保持 ≤30 行） |
| 2-P2-8 | 分支仅会话叶级，GOAL"从消息分支"未实现且决策未记录（复核者定级 P2，给出的可接受处置含"记录决策"） | **已实现消息级分支**：会话列表新增消息锚点选择器（`listMessages`），`forkConversation` 按所选 message id 仅保留祖先链并另存新绑定；无效/脱链锚点拒绝。源文件字节不变，新增回归测试（D-13） |

### P3（8 项，修复 5 / 论证 3）

- **[修]** DB 与内存去重语义相反（first-wins vs latest-wins）→ 统一 first-wins（内存路径改为保留首个）
- **[修]** `find()` 搜索对 execution_id 列未小写化（`TASK-12` 搜不到）→ 列一并 lower（并入 #3 3-P2-6 的两路径统一）
- **[修]** `--from-ms/--to-ms` 未校验（`--from-ms=abc` 静默变 0）→ 非整数即 usage 错误；`--limit=0` 语义文档化
- **[修]** CLI `volatile` 字段恒 false 为死字段 → 移除（文档 + e2e 同步）
- **[修]** Markdown 导出正文不转义（消息含 `## user` 被渲染为结构）→ 正文块加围栏（fenced block）
- **[修]** `numericText` 整数经 double（>2^53 失真）→ `isIntegral` 优先走 int64 路径
- **[论]** 重复 `toggled` connect（#3 定 P2，本处 P3）→ 修（见 3-P2-1）
- **[论]** 漂移启发式盲区（可选端口改名、字符串端口类型变更）→ PR_BODY/ADR 已记边界，保持

### 复核 #2 认可项（抽样）

mutex 单序、note map 4096 上限恰好消费、10,000 滚动边界、REAL ms 往返、
fork 源件字节只读、导出仅写显式路径、终态钩子 placement、退出码表一致性、
测试无时间竞态。

**复核 #2 判定：P0 = 0，P1 = 4（全部已列入 Phase 7 处置）。**

## Phase 7 处置汇总

两份复核合计 P1 = 8（去重后 7 项独立修复，2-P1-3 与 3-P1-3 同源合并）、
P2 = 14（全部修复，含 2-P2-8 消息级分支补齐）、P3 修复 12 / 论证 5。逐项落地情况见
EVIDENCE.md Phase 7 节与下列终态判定：

- 复核 #2 终态：P1 全修（2-P1-1 启发式+标记+漂移项；2-P1-2 筛选统一；2-P1-3
  无 CREATE+E-6；2-P1-4 局部句柄+闩清除）；P2 修复 8（含 2-P2-8 消息级分支，D-13）
- 复核 #3 终态：P1 全修（3-P1-1 撤销越界写入+dock 内复用命名过滤框；3-P1-2 残留删除；
  3-P1-3 并入 2-P1-3；3-P1-4 本文件填实后成立）；P2 修复 6
- **终态判定：P0 = 0，P1 = 0**（修复明细与验证命令见 EVIDENCE.md Phase 7 节）

## 复核 #3 — 规范审查（只读子代理 #3，2026-12-21）

范围：`07758c42c7..HEAD` 全 diff（50 文件，+6760/−132）对照 AGENTS.md 四原则、
写范围、ADR 0211 CLI 契约、文档-代码一致性、九项完成门槛证据、双语、测试基建。
审查者实测复现：freshness PASS、RunHistoryDock 2 处、cli_commands `grep -c '^+'`=13。

### P1（4 项，Phase 7 全部处置）

| # | 发现 | 位置 | 处置 |
|---|---|---|---|
| 3-P1-1 | `results_panel_widget.{h,cpp}` 改动不在声明写范围，代码注释引用的 DECISIONS "D-12" 未记录 | results_panel_widget.{h,cpp}；agent_copilot_dock_widget.h:74 | **已零越界修复**：撤销 results_panel 两文件改动，`focusOutputsTab` 在 dock 内 findChild `outputsFilterEdit` 后 setText，复用既有 textChanged→applyFilter；D-12 记录该接缝选择 |
| 3-P1-2 | `docs/ui-architecture.md` 尾部混入 shell 残留三行（工具输出泄漏入已提交文档） | docs/ui-architecture.md 文件尾 | 删除三行，§39 为文件真尾（Phase 7） |
| 3-P1-3 | `docs/cli/history.md` "只读/不改写治理 DB" 与 store 实现矛盾（`SQLITE_OPEN_READWRITE\|CREATE` + WAL + DDL；`history list project.qgz` 会在无 DB 时建库建表） | history_commands.cpp:43-52、run_record_store.cpp:221-298 | 重写文档为"首次使用创建 additive 表；list/show 从不增删行"；同步 PR_BODY 措辞（Phase 7） |
| 3-P1-4 | PR_BODY 断言"终态 P0=0, P1=0"而 REVIEW_LOG #2/#3 当时还是占位符 | PR_BODY.md:41 | REVIEW_LOG 填实后才允许随 PR 提交；P1 修毕后断言才为真（Phase 7/8 收口） |

### P2（6 项）

| # | 发现 | 位置 | 处置 |
|---|---|---|---|
| 3-P2-1 | `m_sessionsBtn` 两个逐字节相同的 `toggled` lambda 背靠背连接 → 每次切换双重刷新列表 | agent_copilot_dock_widget.cpp:181-202 | 删一处（Phase 7） |
| 3-P2-2 | 死公共 API `toggleConversationList()`（零调用方） | agent_copilot_dock_widget.h:79、.cpp:631 | 删除（自家孤儿，Phase 7） |
| 3-P2-3 | 治理 DB 打不开映射 exit 3，与已发布表（headless README: 6=unreadable files）及 outputs 家族不一致 | history_commands.cpp:43-52 | 改为 exit 6 `E-6:INVALID_INPUT`，更新 docs/cli/history.md 退出码表与 PR_BODY（Phase 7） |
| 3-P2-4 | REVIEW_LOG/PR_BODY 未提交（PR 阅者看不到被引证据） | .planning/…/REVIEW_LOG.md、PR_BODY.md | Phase 8 最终提交纳入（计划内） |
| 3-P2-5 | e2e 未覆盖 PR 所称 "E-3 契约"（只断言 0/6） | tests/cli_history.py:23-24 | 3-P2-3 改 6 后 e2e 增加"损坏 DB → exit 6"用例，PR_BODY 措辞同步（Phase 7） |
| 3-P2-6 | store 搜索大小写敏感性在内存路径与 SQL 路径不一致 | run_record_store.cpp | 核实并对齐两路径（Phase 7） |

### P3（记录处置）

- `databasePath()` 零调用 → 删除（自家孤儿，Phase 7）
- `kSchema`（string_view）与 `RunRecord::schemaName()`（函数级 static string）双源 → 单一常量（Phase 7）
- `run_record_store.cpp:587` 注释与实现不符（称走 `list()`，实为专用 SQL + 内存扫描）→ 修正注释（Phase 7）
- delegate `run_history_delegate.cpp:43` 冗余 Antialiasing（:50 全量覆写使其为死代码）→ 删（Phase 7）
- EVIDENCE 行号漂移（536/613 实为 536/615）与 cli_commands 计数 12/13 歧义（逐字命令 13 含 `+++` 头行，内容行恰 12）→ EVIDENCE 措辞精确化（Phase 7）
- 模型 tooltip/时长单位串、会话行格式串未经 `tr()`（纯格式无词）→ CHANGELOG 断言措辞修正（Phase 7）
- `history.md` show 的 `{record, volatile}` data 形状未记、"full field set" 措辞（CLI 剥离 schema 键）→ 文档补正（Phase 7）
- **[justified]** `counts()` 仅测试用：保留为测试观测缝（镜像 NotificationStore 先例）
- **[justified]** run_record.* 2 空格 vs run_record_store.* 4 空格：目录邻居本身混合（execution_id.h 2 空格 / task_center.cpp 4 空格）；run_record 系跟 QGIS 规范与最近邻 execution_id.h
- **[justified]** 静态函数内 `QObject::tr()` 上下文（:52,428,446,453）：静态成员函数无法用类 tr()；译文已存在且生效，上下文卫生学问题不构成缺陷
- **[justified]** `src/processing/CMakeLists.txt` 与 `.gitignore` 越声明清单：前者为 D-10 新静态库的必要载体（决策已记），后者为 runbook 第 2 步明令

### 复核 #3 认可项

ADR 0211 契约本体合规（envelope/四元组/--json 位置/usage 风格）；七个固定 CTest 名
与注册模式全对；测试 offscreen 安全（无 exec 模态、有界轮询、RAII 单例复位）；
ADR 0213/ui-architecture §38-§39/conversation-recovery 文档与代码无漂移；
双语抽检全数命中。任务中心钩子 29 行 ≤ 30 预算属实。

**复核 #3 判定：P0 = 0，P1 = 4（全部已列入 Phase 7 处置）。**
