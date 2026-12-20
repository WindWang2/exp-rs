# DECISIONS — feature-run-history-center-202612

逐条记录本 track 采取的决策（GOAL autonomy defaults 之外的选项/默认值；无人值守模式按 GOAL 以"写选项 + 取默认"代替提问）。

## Phase 0

| # | 决策点 | 选项 | 取默认 | 理由 |
| --- | --- | --- | --- | --- |
| D-01 | GOAL 引用的两份 review 报告缺失 | (a) 视为阻塞；(b) 记 UNDETERMINED 并以 GOAL 已提炼的要求执行 | (b) | `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 与 `review/swarm-full-2026-11-10/FINAL_REPORT.md` 在本地与 `origin/master` 均不存在（`find` + `git ls-tree` 验证）。GOAL 已把两份报告的要求内联（毫秒精度往返、治理 DB 写入线程、Dock 注册规范），按 GOAL 原文执行；报告缺失记入 BASELINE.md 为 UNDETERMINED |
| D-02 | 构建预设名 | GOAL 写 "development preset `build-dev`"；AGENTS.md §1/§2 绑定 Linux 预设 `linux-dev` | `linux-dev` | 本宿主为 Linux；`CMakePresets.json` 无 `build-dev` 预设；AGENTS.md 构建纪律为 binding，GOAL 的 build-dev 为 Windows 侧措辞。binaryDir `.build/linux-dev` 符合"统一预设"红线 |
| D-03 | 新 ADR 编号 | GOAL 预定 `docs/adr/0213-run-history-record.md` | 0213 | `ls docs/adr` 复核：当前最大 0212（`0212-result-lattice-shared-algebra.md`），0213 空闲，无撞号 |
| D-04 | 既有 `ProcessingHistoryModel`/`ProcessingHistoryPanel` 与新功能的关系 | (a) 扩展旧面板；(b) 按 GOAL 指定路径新建 RunHistory 家族 | (b) | 旧面板是内存投影（cap 5000、重启即失、无持久化、无 CLI、无固定/产物链接/漂移提示），与 GOAL 的跨会话持久化运行记录是不同能力；GOAL 逐字指定新类名/新路径/dock objectName。两者互补：旧面板看"当前进程"，新面板看"跨会话"；ADR 0213 中记录边界 |
| D-05 | `check-ignore -v` 在白名单命中时打印 `!` 规则且 exit 0 | (a) 视为失败；(b) 以 plain `check-ignore` exit 1 + `git add -n` 成功为准 | (b) | `-v` 会打印最后匹配规则（含 `!` 否定规则），退出码 0 是 `-v` 打印行为，不代表文件被忽略；plain 形式 exit 1 = 未忽略，`git add -n` 成功列出新文件为 ground truth（runbook 第 2 步意图达成） |
| D-06 | 审计代理读到的树与 worktree 基线不一致 | (a) 信审计行号；(b) 主 checkout（`9b8018da1c`）已确认为 `07758c42c` 的祖先（旧树），锚点按文件差异分类复核 | (b) | `tool_call_dispatcher.cpp`/`task_center.cpp`/`conversation_checkpoint_store.h` 两树一致（锚点有效）；其余 5 文件已在 worktree 重锚（BASELINE §5）；旧树缺 GOAL 02 通知中心的审计结论不适用于 worktree |
| D-07 | 四来源面终态钩子架构：TaskCenter 是真实汇聚点（GUI 直连、CLI pipeline 直连，dispatcher 仅覆盖 mcp/copilot/Pi），单点写在 TaskCenter 即全覆盖 | (a) 双写（dispatcher 终态 + TaskCenter 终态）+ 去重；(b) 分区写：dispatcher-noted 任务由 dispatcher 终态路径写、其余由 TaskCenter 钩子写，unique(execute_id) 索引兜底 | (b) | 覆盖 GOAL 写范围的两个钩子文件且 exactly-once：`submitParsed` 注记 surface（mSourceTag），`buildTaskResultPayload`（若确认每终态恰一次，Phase 1 复核）写 noted 记录；TaskCenter 钩子遇 noted taskId 跳过、未 noted 写 source 映射记录。interaction/canvas 内联路径（sentinel 9000001）不进 TaskCenter → 不写记录（spatial 交互非执行） |
| D-08 | surface 闭枚举 {gui,cli,mcp,pi} 对 TaskCenter source 词表（gui/ui/dialog/toolbox/task_panel/module/guided_lab/app/agent/mcp/pi/cli/workflow/plane/dispatcher）的映射 | (a) 扩枚举加 workflow；(b) 精确映射 + machinery/未知回退 gui；(c) 拒绝写 unmapped | (b) | 枚举由 GOAL default 1 冻结；`gui/ui/dialog/toolbox/task_panel/module/guided_lab/app`→gui、`cli`→cli、`mcp`→mcp、`agent`/`pi`→pi（copilot 面）；`workflow`/`plane`/`dispatcher`/空→gui（交互默认；已知偏差：CLI 发起的 pipeline 步骤会被标 gui——本 track 写范围不含 rs_pipeline_runner/workflow 文件，无法注入 per-step surface；记 OUT_OF_SCOPE P3 + ADR 后续项） |
| D-09 | CLI `run` 直连 adapter（cli_commands.cpp:547），不经 TaskCenter/dispatcher，无执行身份 | (a) 为其造 execution 身份；(b) 不产生运行记录 | (b) | ExecutionId 契约（CONTEXT.md）= `task-<taskId>` 字节冻结，`run` 无 taskId，伪造身份破坏持久化 provenance 契约；Mission "每次执行" 按可持久化执行身份解释；CLI 面的记录来自 pipeline 任务（有 taskId）；ADR 0213 记录边界 |
| D-10 | 运行记录库归属 | (a) 并入 sicnu_processing；(b) 新建 Qt-free 静态库 `sicnu_run_history_core`（照 `sicnu_notification_core` 模式），由 sicnu_task_center 链接 | (b) | adapter 需读 `AlgorithmTaskInfo`（task_center.h，仅 include-path 依赖、无链接依赖）；Qt-free 记录模型可被 CLI/app/tests 独立链接而不拖 TaskCenter/JobEngine 依赖（与 GOAL 02 D-011 同理） |
| D-11 | 终态写记录失败 → "通知中心 warning" 的接线（sicnu_task_center 无法链接 app shell 的 NotificationStore） | (a) 直接调用 NotificationStore；(b) `setRunRecordWarningSink(std::function<…>)` 注入 sink，app 侧 dock 注册时安装 | (b) | 照 `setRetentionDryRunSink`（notification_store.h:32-33，GOAL 02 D-012）既有模式；无 sink 时静默降级（CLI 进程） |
