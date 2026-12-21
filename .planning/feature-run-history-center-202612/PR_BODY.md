# feat: 运行历史中心（跨会话运行记录、面板、一键重跑、CLI history）与副驾驶会话工作台

Track: `zcode/feature-run-history-center-202612` · baseline `origin/master@07758c42c`（2026-12-20）· local evidence only（未等待/未触发任何远端 CI，全部证据见 `.planning/feature-run-history-center-202612/EVIDENCE.md`）。

## P0 (out of scope)

（无）

## 未完成工作包

A/B/C/D 四个工作包全部交付。以下为 GOAL 允许记录的已知 provenance 偏差（均已记 DECISIONS/ADR，属后续 track 范围）：

- **CLI 发起的 pipeline 步骤记为 surface `gui`**（D-08 已知偏差）：surface 闭枚举由 GOAL 冻结为 {gui,cli,mcp,pi}，TaskCenter 的 source 词表中 pipeline 步骤不带 per-step surface 信息；注入点在 `rs_pipeline_runner`/workflow 文件，不在本 track 写范围。修正需 workflow 侧接线，已记 ADR 0213 后续项（OUT_OF_SCOPE P3）。
- **MCP server 进程内的记录为会话本地**：`src/agent/mcp_server.cpp` 在本 track 只读；跨会话持久化需 MCP server 进程接入 store path provider（后续 track）。

## 摘要

四个执行面（GUI / CLI / MCP / copilot·Pi）的每次执行在到达终态时，恰好写一条 `sicnu.run-record/1` 持久记录进治理 DB（ADR 0213，NotificationStore additive-table 先例）；主窗口新增运行历史 Dock（搜索、状态/算法/时间窗/来源面筛选、参数/日志尾/指标/产物链接详情、固定）；一键重跑走既有 TaskCenter/Tool Call Dispatcher 提交路径，不新增执行面，重跑前对照算法 descriptor 与记录可复原性做漂移检查并弹差异确认；CLI 新增 `history list|show --json`（ADR 0211 契约，绝不创建/追加）；副驾驶新增会话工作台（会话列表、从所选消息派生新会话的分支——仅保留该消息祖先链、原件字节不改写、Markdown/JSON 导出——凭据脱敏 + 机器路径收敛为 basename）。

| WP | 交付 | 关键验证（本地，offscreen） |
| --- | --- | --- |
| A | Qt-free `RunRecord`（`sicnu.run-record/1`：epoch ms double 写/qint64 读；绝对路径 basename 化并带 additive `pathReduced`；凭据键分隔符/大小写归一化；值级 `password=…`/URI userinfo scrub；整数最短精确表示；日志尾 ≤200 行且单行 ≤500 字符；metrics 递归脱敏）；`RunRecordStore`（治理 DB additive 表，WAL + busy_timeout 5000 + gov_meta 前向容忍；execution_id 去重；10,000 条滚动上限（固定豁免）；volatile 回退；四筛选 + 大小写不敏感搜索；pin/unpin；局部句柄成功才换入；`INSERT OR IGNORE` 跨进程去重；终态钩子 catch-all 隔离）；新 Qt-free 静态库 `sicnu_run_history_core`；`task_center.cpp` +29 行终态汇聚点 + `tool_call_dispatcher.cpp` +7 行提交时 surface 注记 | `ctest -R 'test_run_record\|test_run_record_store' -j1` → 100%（含绝对/相对路径、表达式/日期不误伤、camelCase 凭据、值级脱敏、日志行界限、metrics 递归脱敏、大整数、重开失败保留旧连接、DB/内存搜索一致） |
| B | `RunHistoryModel`/`RunHistoryDelegate` + `RunHistoryDialog`：7 列模型；状态色 delegate 走 `SicnuUi::Tokens`；搜索 + 状态/算法/时间窗/来源面筛选；详情（参数树、日志尾、指标、产物链接 → 副驾驶产物 tab 按 executionId 过滤）；固定/取消固定；`main_window_docks.cpp` 注册 `RunHistoryDock`（store path provider 接 workspaceService，警告 sink → 通知中心，与 workflow Dock tabify）；1 秒轮询与筛选共用同一 filter 构造，筛选视图不回弹 | `ctest -R test_run_history_dialog -j1` → 100%（含筛选状态跨 refresh 保持）；`rg -n 'RunHistoryDock' src/app/main_window_docks.cpp` → 2 处（≥1） |
| C | 一键重跑：`rerunParams` 还原 number/boolean/string；`rerunDrifts` 覆盖算法未注册、缺必需输入、端口类型漂移，以及 basename 缩减路径、null/array/object 占位、redacted 值等不可复原项（后三类从提交中省略）；确认对话框默认 Cancel；`enqueueTask(autoLoad=false, autoDispatch=true, source="gui")` 沿既有提交路径，审批门不绕过；CLI `history list\|show`（`--status/--algorithm/--surface/--from-ms/--to-ms/--search/--limit`；`--execution`；`--json` 在命令词之后；仅 0/6 退出码；store 必须已存在并以 `SQLITE_OPEN_READONLY` + `query_only` 打开（不建文件/表/索引、不切 WAL、不追加）；缺失/损坏/无历史表均 E-6；`extractGlobalFlags`；from/to 校验；移除恒 false 的 volatile 字段） | `ctest -R test_run_rerun -j1` → 100%（含 pathReduced/占位/redacted 漂移与省略）；`ctest -R cli_history -j1` → 100%（e2e：缺 target、未知子命令、缺 store、损坏 store、list/show、筛选、envelope）；`git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` → 13（含 `+++` 头行；内容 +12，≤15） |
| D | `ConversationListWidget`：会话列表 + **消息锚点选择器**（`listMessages` 列出叶链消息，预览重新脱敏）；`forkConversation` 支持 messageId：仅保留所选消息祖先 entries、leafId 设为该消息、另存新绑定，源文件字节逐位不变；无效/脱链锚点返回 `checkpoint_fork_message_invalid`；中断未确认检查点拒绝；导出 `sicnu.conversation-export/1` 双形态（Markdown 正文围栏防结构注入 / JSON 全文档），凭据键递归脱敏 + 机器路径收敛 basename（嵌套 URL 完整保留），仅写操作者显式选择路径；copilot dock 的 Sessions 入口在活动运行/原生任务未终态时拒绝切换或分支；`focusOutputsTab` 支撑产物链接；产物链接在 copilot dock 内复用 GOAL 05 既有 `outputsFilterEdit` 命名过滤框，零越界源码改动（D-12） | `ctest -R 'test_conversation_list\|test_conversation_fork_export' -j1` → 100%（含消息锚点列表/选择、消息级 fork 祖先截断、源件字节不变、无效锚点拒绝、双形态导出 + camelCase 凭据脱敏 + 嵌套 URL 保留 + Markdown 围栏）；`ctest -R test_agent_copilot_ui -j1` → 100%（18 tests） |

## 回归与认证

- 完整构建：`cmake --build --preset linux-dev` → exit 0；最终源码硬化后全量增量构建 1027/1027 → exit 0（过程中一次无关目标链接器 SIGSEGV 与一次损坏 `.so` 已通过隔离重试/clean rebuild 收敛，详见 EVIDENCE.md Phase 7）。
- 本轨道目标族分组终跑：43/43 + 11/11 = **54/54，100%**（七个固定 CTest 名、copilot UI、parity）。
- 门禁 5 真实回归族：`ToolCallDispatcher|OutputCommitter|test_agent_copilot_ui` → **51/51，100%**。GOAL 字面正则只匹配 agent UI 的 18 例（另两个二进制按用例名注册），因此额外按真实族补跑，避免假绿。
- 双语：`python3 scripts/check_translation_freshness.py --repo-root .` → **PASS（unfinished=0, new messages=0）**；`ctest -R test_theme_selector_parity -j1` → **100%**。

## master 欠账修复（轨道外发现，`tests/**` 写范围内）

- `test_theme_selector_parity` 在 origin/master 即红：`1aefca77c0`（#2683，2026-12-17）删除死 QSS 规则 `#rsRibbonQat`（无控件再设该 objectName，仅剩 Brand/Sep；C++ 侧只剩 `ribbon_controller.cpp:1359` 容忍性 findChild 空探针）但未同步测试的 `requiredCoreSelectors` 清单。本 track 移除该陈旧条目并注明依据；不回退 #2683 的清理决策。

## 审查（详见 `REVIEW_LOG.md`）

三份独立复核：#1 Phase-0 基线审计；#2 对抗审查（钩子异常安全、脱敏、治理 DB、重跑、fork、导出、CLI）；#3 规范审查（AGENTS.md 四原则、写范围、ADR 0211、完成门槛、双语、测试基建）。两份代码复核初判合计 P0=0、P1=8（一项同源合并）；Phase 7 全部修复并补回归，**终态 P0 = 0，P1 = 0**。消息级分支在复核后补齐，而非留作未完成工作包。

## 设计决策（详见 `.planning/feature-run-history-center-202612/DECISIONS.md`）

- **单点终态写**（D-07）：TaskCenter `fireTaskCompletionCallbacks` 是四来源面真实汇聚点，恰好一次；dispatcher 只在提交时注记 surface。
- **来源面闭枚举映射**（D-08）：{gui,cli,mcp,pi}；TaskCenter source 词表精确映射 + 机制词回退 gui。
- **Qt-free 叶库**（D-10）：`sicnu_run_history_core` 可被 CLI/app/tests 独立链接；钩子入口为纯数据 `TerminalRun`。
- **失败降级**（D-11）：终态写记录失败 → warning sink 记通知中心 warning；store 打不开 → volatile 内存回退。
- **产物链接接缝**（D-12）：copilot dock 通过 `outputsFilterEdit` 命名子对象复用产物面板既有文本过滤，不修改 GOAL 05 源码、不复制产物逻辑。
- **消息级分支**（D-13）：会话工作台消息选择器 + store 祖先链截断，源文件永不改写。
- **CLI 绝不创建或改写**（D-14）：store 必须已存在，只读打开 + `query_only`；缺失/损坏/无历史表均 `E-6`，应用首跑负责建表。
- **重跑不绕审批门**：`enqueueTask` 既有 `source="gui"` 路径原样提交；不可复原值进入漂移列表且不提交。
- **类静态 schema 常量无动态析构**：避免多 DSO 链接时退出 double free。

## OUT_OF_SCOPE（记录）

- CLI pipeline 步骤的精确 surface（见「未完成工作包」，ADR 0213 后续项）。
- MCP server 进程跨会话持久化（`mcp_server.cpp` 只读约束）。
- 运行记录的导出/清理 UI（store 已有 10k 滚动上限与固定豁免）。
- 跨项目运行记录聚合视图（store 按项目治理 DB 分册）。
