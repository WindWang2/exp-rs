# CURRENT_ARCHITECTURE — 执行底座权威与接缝图（Execution Runtime 11.0）

基线 `origin/master@a5b11b7f` + 本 track 增量。本文是执行域的 authority 真值图；修改任一权威所有者必须同步本文与 `tests/test_execution_authority_11.cpp` 的 allowlist。

## 1. 权威所有者（单一真值）

| 关注点 | 唯一权威 | 位置 | 说明 |
|---|---|---|---|
| 任务状态 + DAG + admission + auto-retry | **TaskCenter**（singleton QObject） | `src/processing/framework/task_center.{h,cpp}` | TaskStatus 超集（Paused/WaitingResource/Dispatching/Cancelling）；ready-heap 准入（优先级/全局槽位/per-profile 上限/RSS/RAM/临时盘/VRAM）；transient 自动重试 0..3。 |
| Job 调度（线程池） | **JobEngine**（singleton, Qt-free） | `src/jobs/job_engine.{h,cpp}` | 唯一 job 线程池（cores−1，floor 2）；优先级桶 + exclusive FIFO；`submitWithId` 由 TaskCenter 预注册 task↔job 映射。**任何新并发形态必须落这里或经其批准**（见 §4 架构网）。 |
| 持久 run 生命周期 | **WorkflowRunCoordinator** | `src/workflow/workflow_run_coordinator.{h,cpp}` | 唯一持久状态机：原子 checkpoint、startup 恢复、resume 跳过已验证输出、跨进程 run 锁。 |
| 出版本（事务） | **OutputCommitter** | `src/processing/framework/output_committer.cpp` | publish-then-swap + 回滚；任务级 commit-once 由 ExecutionPlane 缓存守卫。operator 级 partial-output 删除由 `PartialOutputGuard`（rs_partial_output_guard.h）承担。 |
| Worker 进程生命周期 | **LocalWorkerPool / LocalWorkerHost** | `src/processing/framework/local_worker_{pool,host}.cpp` | 自我声明"NOT a second job scheduler"：warm 隔离 sicnu_worker 进程，路由由 worker_execution_route 决定；lease/poison 判定委托 `sicnu::runtime::worker::WorkerLeaseTracker`（本 track 新增，见 §3）。 |
| VRAM / 模型会话 | **ModelSessionPool (gpu_plane)** | `src/runtime/gpu/gpu_plane.{h,cpp}` | 身份键控会话池 + OOM 阶梯（Acquired/Reduced/CpuFallback/Busy）。 |
| 遥测/跟踪 | **ExecutionTelemetry + Trace** | `src/runtime/observability/*` | telemetry：8192 ring + 原子计数器（有界）；trace：NDJSON span 链（Pi/Harness→Workflow→TaskCenter→JobEngine→Worker→Operator→OutputCommitter）。 |

## 2. 取消链（唯一路径）

```
surface(GUI/CLI/agent/workflow)
  → TaskCenter::cancelTask/cancelPipeline（cascade: descendants + owned children + QgsTask + scratch）
    → JobEngine::cancel（queued 同步取消；running: per-job flag + CancelHook，锁外触发）
      → RSOperatorContext::isCancelled()/throwIfCancelled()（flag 优先，callback 次之）
        → operator body 轮询（throwIfCancelled）
        → chunk 执行：ChunkPipeline/ChunkGraph.setCancelFlag(context.cancelFlag()) + body 内 isCancelled() 轮询
          （fused_chain 自 11.0 起桥接；此前 cancelFlag 死代码）
      → 终态 Cancelled → TaskCenter markTaskCanceled（typed TaskCancelReason）→ coordinator rollup
```

## 3. 本 track 新增的底座接缝（Qt-free，位于 src/runtime）

```
RSOperator::run(params, RSOperatorContext)
  └─ adoption kit: operators/framework/chunked_run.h —— runChunkedOperator(ctx, TileRunSpec, kernel)
       ├─ runtime/chunk/tile_run_contract.h    统一 TileRun 合约（identity/halo/determinism/envelope）
       ├─ runtime/chunk/resumable_tile_run.{h,cpp} crash-safe resume driver（journal+checkpoint+exactly-once publish）
       ├─ runtime/exec/execution_governor.{h,cpp} 统一预算面（RAM planner/scratch/write-gate/leak 检测）
       ├─ runtime/chunk/{chunk_pipeline,chunk_graph} 有界流水线（consumer-abort fail-closed；per-chunk telemetry 采样）
       └─ runtime/worker/worker_lease.{h,cpp} lease/poison 判定（host 侧，注入时钟）
错误信封：chunk 异常族 → operators/framework/chunk_error_bridge.h → RSOperatorError
（Cancelled / CorruptArtifactData / ResourceBudgetExceeded / ComputationError）
```

## 4. "无第二 scheduler" 架构网

`tests/test_execution_authority_11.cpp` 以源扫描冻结 scheduler 形态（std::thread/jthread 池、QThreadPool、QtConcurrent::、std::async）的文件 allowlist（权威清单是测试内的 `schedulerAllowlist()`，基准审计记录在 `.planning/execution-runtime-convergence-11/BASELINE.md`；基准时点 master@a5b11b7f 为 36 个文件，随裁决逐年扩充，当前为 75 个——以测试内的清单为准，本节数字会过时）。新增命中即测试失败。现存合法形态分三类：
1. **job 级**：JobEngine（唯一跨 job 调度器）；ChunkedProcessor 的 job 内 QThreadPool fan-out（在 job 预算内，注释已知）。
2. **job 内流式 runner**：ChunkPipeline/ChunkGraph per-node 线程（生命周期=run() 调用）。
3. **IO/辅助线程**：trace 后台写、worker/插件进程 stdin 读、GUI 预览池、governance 导入池、pipeline_run_coordinator 进度聚合——均不做 job 调度决策。

### 4.0 #2348 裁决记录（2026-12-15）

- **chunk_graph.cpp**：本属第 2 类（per-node 流式 runner，与 chunk_pipeline 同族同约）——文档早已列名但测试 allowlist 漏收，纯账目归位。
- **http_provider.cpp 的 `std::thread fetcher`**：判为第 3 类 IO 见证线程而非调度器——单次调用域、零排队语义，存在的唯一理由是让调用线程的 Qt 事件派发器在阻塞式 curl 期间持续泵事件（进程内测试 HTTP 服务器由同一派发器服务，阻塞即饿死）。迁移进 JobEngine 语义不变但绕远，审计豁免成立。

### 4.0c 2027-01 认证 track 的 allowlist 补录（2027-01-02）

- **product_import_dialog.cpp**（#3050）、**temporal_analysis_dialog.cpp**（#3052）、**workspace_browser_panel.cpp**（#3053）：均为 `QFutureWatcher` + `QtConcurrent::run` 的 GUI 预览/状态读取（第 3 类 IO/辅助线程，无 job 调度语义；三个 PR 有意把长探测/状态读取移出 GUI 线程）。
- **autosave_writer.{cpp,h}**（#3054，ADR 0226）：专用单个 `std::thread` 的 autosave 后台写入器（第 3 类，一个持久写入线程，不参与 job 调度）。

### 4.0b #2348 任务内有界 fan-out 裁决（2026-12-15）

**cog_batch.cpp / data_doctor_batch.cpp 判为合法的第 2 类亲族：任务内有界 fan-out**——非第二调度器。裁决四要件（缺一即债务，未来仿效者同样适用）：

1. **有界并发**：worker 数 capped（cog_batch GOAL cap 4、doctor CLI 硬编码 2），非 hardware 裸奔；
2. **调用域生命周期**：线程在函数内 spawn 并 join，无队列存续、无后台残留；
3. **取消线程化**：caller 的取消谓词逐项传达（stac_browser_dialog 的 RsScanPool isStale 代际、CLI 的 SIGINT 标志）；
4. **结果归位有序**：无工作窃取语义外的调度决策——atomic 计数器仅为分工不是调度。

驳回的替代方案及其理由：
- **JobEngine 迁移**：同步批量扫描的 API 形态与引擎的异步 job 生命周期阻抗失配；CLI 一次性进程无遥测消费方，迁移零收益高风险；
- **逐项进 RsScanPool**：池 cap 2 面向 UI 扫描调优，批量吞吐场景 100 资产×20s 预算将串行化至不可接受；且 cog_batch 调用方本就在池槽内，嵌套已是有界双层（外层槽位+内层 4-worker cap）——机器负载双重有界，会计不完美但危害缺失。

### 4.1 R4 收口轮新增的 allowlist 条目（2026-09-26，+15 审计记录）

R3 波次合并（#1325/#1326/#1331/#1332 及 STAC/光谱剖面/任务中心 watchlog）
引入了 14 个文件级的 scheduler 形态命中（15 个 allowlist 条目，含 .h）。
逐点审计结论——全部属第 3 类"IO/辅助线程"，不做 job 调度决策：

- `experiment_studio_dock.{cpp,h}`：live run 线程（member unique_ptr<thread>，析构 join）。
- `teaching_admin_dock.{cpp,h}` + `batch_assessment.cpp`：批量评估 worker 池（成员线程 + pool，异常屏障注释，join 纪律）。
- `spectral_profile_widget.cpp`：QtConcurrent::run 采样 + QFutureWatcher（Qt 池，无自建线程）。
- `stac_client.cpp`：并发请求 worker 池（局部 vector<thread>，join）。
- `model_ensemble.cpp`：ensemble 推理 workers（joinable-destroy 危险有显式注释，先 join 再重建）。
- `task_center.{cpp,h}`：watchdog 成员线程（生命周期=服务）。
- `exprs/plugin_registry.h`：`std::thread::id` 重载保护映射（无线程创建，注释级命中）。
- `exprs/plugin_snapshot.cpp`：快照导出 worker（budget 限额，join）。
- `ir2_registry_node_executor.cpp`：注释提及 QThreadPool（栈深护栏设计说明，非创建点）。

### 4.2 Agent 会话与取消辅助线程

- `agent/runtime/agent_tool_host.cpp` 和 `pi_process.cpp`：通过 QtConcurrent 读取并核验审批快照、运行时文件。通过后的工具调用仍交给宿主提交。
- `agent/mcp_server.{cpp,h}` 和 `app/agent_ops/agent_ops_control_center_dock.{cpp,h}`：各自串行处理会话操作，使 MCP 请求循环和 GUI 能继续接收状态、取消等事件。
- `operators/runtime/forward_cancel_bridge.{cpp,h}`：仅在提供方支持取消时启动监听线程，将当前执行上下文的取消信号传给提供方，析构时回收线程。

### 4.3 2026-12 集成批次新增条目（+4 文件）

- `agent/widgets/results_panel_widget.cpp`：产物面板导出/下载工作线程（QtConcurrent::run + QFutureWatcher，协作取消）——IO/辅助线程，不做 job 调度决策（第 3 类）。
- `app/experiment_studio/study_thread_registry.{cpp,h}`：studio worker 有界收尾的进程 reaper 线程（#2233；生命周期=dock teardown，join 纪律）——第 3 类。
- `processing/framework/output_export.cpp`：仅 `std::thread::id` 线程身份用于导出诊断，不创建线程（注释级/类型级命中）——第 3 类。
- `app/panels/data_manager_panel.cpp`（W1-08，2026-12-07）：temporal collection precheck 通过 `QtConcurrent::run + QFutureWatcher` 在 Qt 池上执行一次阻塞式 `runPreflight`，避免 GUI 线程冻结；结果回到面板线程，不做 job 调度决策——第 3 类 IO/辅助线程。

## 5. 已知重复/残留（记录，不扩权）

- ExecutionPlane 的 ExecutionState 是 TaskStatus 镜像 + TimedOut（文档化镜像，第三枚举——保留：plane 需在无 TaskCenter 语境下运行）。
- transient 允许量两层各 8（TaskCenter kMaxTransientChildren / JobEngine kMaxTransientWorkers）——有意分层（DAG 子任务 vs 引擎槽位）。
- ChunkedProcessor 注释声称 JobEngine clamp 2..4 与实际 cores−1 不符（P3，域属 src/processing）。
