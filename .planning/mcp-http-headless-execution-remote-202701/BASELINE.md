# BASELINE — mcp-http-headless-execution-remote-202701

 captured: 2027-01-02（worktree HEAD `5dcd616996` = origin/master）

## 1. Git 基线

- GOAL 记录基线：`6d6d8ddb9`（2027-01-01）。实际开工时 `origin/master` 已前进到 **`5dcd616996c4d7d0c1650299bb3af3906618c515`**。
- `git log --oneline 6d6d8ddb9..origin/master`：
  ```
  5dcd616996 Merge pull request #3053 from WindWang2/track/ui-status-truth-20270101
  ad507c5c9b fix(ui): stop success messages that fire before the work succeeds
  0906310c7e Merge pull request #3052 from WindWang2/track/ocr-defect-pass-20270101
  32ed557030 fix: close the Open Code Review defect pass
  ```
- 与本 track Write scope 的交集：`src/agent/mcp_server.cpp`（#3052：`diagnosticArtifactPath` 的 `..` 段净化、missing-file canonical 处理；`handleRunWorkflow` 的 failed 状态透传——均与本 track 使命正交）与 `src/processing/framework/task_center.cpp`（#3052：fused-chain 成员仅在声明输出确为融合执行器产物时标记 Completed——与本 track 的普通单任务路径正交）。

## 2. OWNED_BY_OPEN_PR

`gh pr list --state open --limit 50` → **0 条开放 PR** → 表为空。

## 3. 两种宿主形态的并排对照

宿主公共段（`src/app/main.cpp:630-713`，两种形态共享）：

| 步骤 | 位置 | 作用 |
| --- | --- | --- |
| `McpServer::installWorkspaceSandbox()` | :636 | 解析/发布 `SICNU_MCP_WORKSPACE` 并 chdir |
| `DataManager`（裸实例） | :639 | MCP 工具调度的资产权威 |
| `WorkspaceService` + 治理库 | :643-666 | workspace 根下 `.exp-rs-governance/mcp.governance.db` |
| `TaskCenter::instance().setCatalog(...)` | :669 | 任务中心只读目录（owner 线程） |
| `temporal::setWorkspaceCatalog` / `InteractionToolRegistry::registerDataTools` / `AgentServices::setDataManager/setWorkspaceService` / `setWorkflowRunsProvider` / `recoverAtStartup(false)` / `installMissionToolHost()` | :670-702 | 各无头服务 |
| `JobEngine::instance().setFallbackExecutor(...)` | :580（更早的公共段） | provider 算法兜底执行器（AtomicAlgorithmRegistry adapter） |
| `AlgorithmEngine::instance().initialize()` | :569 | 注册 providers |

stdio 形态（`McpServer::start()`，mcp_server.cpp:692-719）：

| start() 步骤 | HTTP 宿主对应物 | 差异 |
| --- | --- | --- |
| `installWorkspaceSandbox()` | main.cpp:636（共享段） | 无差异 |
| `ProcessingJobAdapter::registerProcessingJobExecutor()` | main.cpp:744（HTTP 段显式） | 无差异（幂等 static） |
| `run_history::setRunRecordStorePathProvider(...)` | main.cpp:748（HTTP 段显式） | 无差异 |
| `mApp = app; mReader = new StdinReader(...); mReader->start();` | **无对应物** | stdio 传输专用；`mApp` 仅用于 StdinReader finished → quit 连接；HTTP 会话不需要 |
| `wireOutputNotifications()` | `HttpServer::activateTransport()`（mcp_http_bridge.cpp:212-215）＝同一函数；且 `setServerSetup`（:384-399）对 primary 实例补跑一次（review #2 F3 修复） | 无差异（Connection：UniqueConnection 幂等） |
| `server.setDataManager(...); server.setAgentOpsDriver(productionAgentOpsDriver());` | `bridge.setServerSetup(...)`（main.cpp:728-731）→ primary 立即应用（mcp_http_bridge.cpp:391-393），后续每会话新实例在 `createSession`（:632-644）应用 | 无差异 |
| 生命周期终点：`~McpServer`（flush experiment monitor）/ `StudyThreadRegistry::drain(90s)` / `TaskCenter::shutdown()` / `JobEngine::shutdown()` | main.cpp:788-818：bridge 析构 → 同一 drain/shutdown 序列 | 共享段（:803-818），无差异 |

会话模型（ADR 0222）：HTTP 形态每会话一个 `HttpServer`（`McpServer` 子类，mcp_http_bridge.cpp:197-244）；primary 实例服务第一个会话；后续会话 `new HttpServer(this)` + `m_serverSetup(instance)` + `activateTransport()` + `wireServer(instance)`。全部在主线程构造（QTcpServer 信号驱动）。

任务中心 / 作业引擎 / 进度 / 取消的绑定归属：

| 对象 | 归属 | 两形态差异 |
| --- | --- | --- |
| `TaskCenter::instance()` | 进程级单例，owner 线程 = 主线程 | 无 |
| `JobEngine::instance()` | 进程级单例；worker = `std::thread` 池（job_engine.cpp:858-901 `ensureWorkersLocked`），事件循环无关 | 无 |
| `ToolCallDispatcher` | **每 McpServer 实例一个成员**（mcp_server.h:328） | 每会话实例各有一个；其 `m_commitBridge`（QObject）亲和 = 创建线程 = 主线程 |
| 执行提交 | `ToolCallDispatcher` 默认构造（tool_call_dispatcher_task_center.cpp:370-434）：sink → `ExecutionPlane::submit` → `TaskCenter::enqueueTask`（提交线程内联 `processNextQueuedTasks` + `flushPendingLaunches`，task_center.cpp:2057-2076） | 无 |
| 进度回报 | JobEngine worker → listener（`TaskCenter::jobStarted/Finished` 等接口）→ TaskCenter 状态 + 队列信号 | 无 |
| 取消 | `handleCancelExecution` → `TaskCenter::cancelTask` → JobEngine cancel 标志 | 无 |
| 完成回报 | TaskCenter 终态回调（线程 = 终态迁移线程，通常 JobEngine worker）→ `ExecutionPlane::deliverOnAffinity`（execution_plane.cpp:185-199）→ QueuedConnection 到 `m_commitBridge`（主线程） | 无 |
| MCP 结果 | 算法工具调用**异步**：`dispatchToolCall` 提交后立即返回 `{execution_id, status:"running"}`（mcp_server.cpp:2728-2746）；客户端轮询 `execution status`（`handleGetExecutionStatus` :2802-2828） | 无 |

**静态对照结论**：两种形态的任务执行链组件与绑定完全一致；静态可见的差异只有 StdinReader/mApp（stdio 传输专用，与执行面无关）。因此 E1 根因不在"HTTP 宿主少启动了执行面"这一层——待复现基线定位动态差异（Phase 0 第 6 步）。

## 4. 复现基线（2027-01-02，基线 `5dcd616996` + slots 修复，`sicnu_geo_rs` 3967/3967 全量目标构建 exit 0）

### 4.1 E1 判定：无头 HTTP 派发任务**在当前主干上不复现"永不完成"**

复现方法按 #3037 记录：真实进程 `--mcp-http 0`，loopback，桥接提交 `rs:radiometric_calibration`（输入 = `gdal_create` 16×16 Float32 栅格 + 最小 `*_MTL.txt`，输出在 workspace 内），轮询 `get_execution_status`。

| 形态 | 提交应答 | 终态 | 耗时 | 载荷 |
| --- | --- | --- | --- | --- |
| HTTP（`--mcp-http 0`，原始 fetch 客户端） | `{execution_id: task-1, status: running}`（4 ms） | **completed**，progress 1，asset_id 已提交，产物 `calibrated_committed.tif` 落盘 | **2 s** | `{"status":"completed","result":{"output":<声明路径>,"unit":"radiance","bandCount":1},"asset_id":"…","asset_name":"calibrated_committed"}` |
| stdio（`--mcp`，同一请求） | 同上（2 ms） | **completed**，同上 | **2 s** | **逐字段一致** |

第二遍复跑（确定性确认）同样 completed。类型化失败路径也复现正确（无 MTL 输入 → 2 s 内 `failed`，errorMessage = "Failed to load calibration metadata: …"——typed 失败而非挂死）。

**根因记录**：#3037 期申报的"派发任务永不完成"在当前树不可复现；静态对照（§3）证明两宿主执行面逐项对等，且 `f4ac91982`（#3037 验证基线）→ `5dcd616996` 之间 `src/app/main.cpp` 的 `--mcp-http` 段唯一 delta 是 TLS 旗标（`90181ed25c`），`task_center.cpp` 的 delta 是 fused-chain 成员完成语义（不触及普通单任务提交路径）。结论：历史观察属于当时的树状态（该窗口内主干从未被完整编译过——`90181ed25c` 令树断裂直至本 track 修复），无法在今日证据下重建根因；本 track 的交付改为**用测试钉住该执行面**（`test_mcp_http_headless_execution` 5 用例 + r50 真实进程），并把 stdio 对照与 HTTP 成功路径如实记录于此。

载荷形状勘误（复现中发现，供 E4 断言对齐）：`get_execution_status` 的 `result` 是**算子原始载荷**（声明输出路径），提交资产在**顶层 `asset_id`**；磁盘产物为 `<base>_committed.tif`（OutputCommitter 稳定名，`processing_job_adapter` 侧 `ToolCallDispatcher::setDataManager` 的 stablePath 规则）；`tools/call` 完成回调与 `executionStatusResponse` 是两条不同的载荷构造路径。

### 4.2 E2 判定：校验器拒绝原文复现；文档化样例补 id + 占位符交接后 1 s 收敛

- **拒绝原文复现**（stdio 形态、按原样例逐字提交）：`run_workflow: Path outside SICNU_MCP_WORKSPACE: /tmp/sicnu_ndvi.tif`（字面 /tmp 输出先撞容器；路径改入容器后即撞 `step: missing 'id'`，§10 的静态定位）。`#3037 EVIDENCE` 的"最小管线定义被校验器拒绝"成立。
- **收敛验证**（stdio 复现脚本 + 无头 HTTP 由 r50 钉）：文档化样例 `data/pipelines/ndvi_smooth.json` 补 `id`（ndvi/smooth）、第 2 步输入改用工作流原生占位符 **`$ndvi.output`**（自动建立 DAG 依赖边——否则两步并发、第 2 步读不到第 1 步产物，实测 1 s 内 failed）、输入/输出改相对路径（workspace 根）。结果：**`[1s] ndvi:completed smooth:completed`，`ndvi.tif` + `ndvi_smooth.tif` 双产物落盘**。
- 勘误：pipeline 步骤任务**不经过** ToolCallDispatcher 的 commit 重命名（`ndvi.tif` 保持原名落盘），与普通工具调用的 `_committed` 语义不同。

### 4.3 E4 新缺陷（当前树真实存在）：产物提交的通知不送达——已定位并修复

诊断（真实进程 + 真实 McpBridge，loopback）：订阅 `exp-rs://outputs/task-1` 成功；任务 completed、资产注册、`resources/list` 4 秒后可见记录、`resources/read` 取回字节——但 **`notifications/*` 送达数 = 0**。

根因（文件与函数）：`OutputCommitter::commitImpl`（src/processing/framework/output_committer.cpp:355-397 区段）先 `m_dataManager->registerSource(...)`（同步发出 `assetAdded` → `McpServer::handleOutputAssetAdded`）**后** `m_dataManager->attachDerivationRecord(...)` 写 provenance；而记录快照 `collectOutputRecords`（src/agent/spatial_tools/governance_tools.cpp:918-977）需要 provenance 的 taskReference 才构成 OutputRecord（execution identity 来源）——事件时刻 provenance 尚不存在 → `findRecordByAssetId` 落空 → 通知丢失。既有 C++ SSE 用例（test_mcp_http_bridge:298）与假服务器用例都直驱 `notifyOutputEvent`，绕过了这条真实顺序，故从未暴露。

修复：`handleOutputAssetAdded` 把记录查询延后一个事件循环轮（`QMetaObject::invokeMethod(..., Qt::QueuedConnection)`，context = 会话实例）——提交栈在同一调用栈内完成 provenance 写入后才回到事件循环，此时记录必然可见；回归用例 = 本 track C++ 套件第 5 用例（真实 commit → SSE 帧）+ r50 真实进程推送腿。

## 5. 任务执行链调用图（MCP 工具调用 → 结果）

```
McpServer::handleRequest (mcp_server.cpp:745)                       [主线程]
  → tools/call → dispatchToolCall (:2694-2746)
    → ToolCallDispatcher::submit (tool_call_dispatcher.cpp)
      → sink（tool_call_dispatcher_task_center.cpp:371-382）
        → ExecutionPlane::submit (execution_plane.cpp:85-140)
          → TaskCenter::enqueueTask (task_center.cpp)
            → processNextQueuedTasks (task_center.cpp:~2900)
            → flushPendingLaunches (task_center.cpp:3262-3346)
              → ensureJobListener + JobEngine::submitJob … [内联，提交线程]
                → JobEngine worker thread 执行 executor
                  - rs:/gdal:/otb:/opencv: → RSOperatorRegistry::create（job_engine.cpp:1368 fallback）
                  - processing: → ProcessingJobAdapter（processing_job_adapter.cpp:36-66）
                  - 未知 id → main.cpp:580 兜底（AtomicAlgorithmRegistry adapter）
  ← 返回 {execution_id, status:"running"}（立即，不阻塞）
  → JobEngine worker 完成 → JobEngine::Listener（jobStarted/jobFinished）→ TaskCenter
    → markTaskCompleted (task_center.cpp:~3653) → 终态回调（迁移线程）
      → ExecutionPlane::watch 的 deliver → deliverOnAffinity → QueuedConnection → m_commitBridge（主线程）
        → buildCommittedResultPayload → OutputCommitter.commit（临时 → 稳定资产）
客户端轮询：tools/call execution status → handleGetExecutionStatus (:2802-2828)
  → TaskCenter::getTaskInfo → executionStatusResponse（含 commit-once 重建）
事件循环依赖点：
  * 提交/派发：无（内联在提交线程）
  * worker 执行：无（std::thread）
  * 完成回报 → commit：QueuedConnection 需要主线程事件循环在跑（app->exec() 两种形态都在跑）
  * JobEngine→TaskCenter listener：经 ensureJobListener 的连接（待复现核对线程语义）
  * QTimer::singleShot(250) RSS 重臂（task_center.cpp:3241）：需要主线程事件循环
```

## 6. 桥接侧现状（E3 前基线）

- `pi/mcp_bridge.ts:168`：`const HTTP_LOOPBACK_HOSTS = new Set(["127.0.0.1", "localhost", "[::1]", "::1"]);`
- `parseHttpEndpoint`（:202-248）：`http:`/`https:` 皆可；**两种 scheme 都强制 loopback**（:233-237 类型化拒绝 `must point at loopback`）；显式端口必需；空/根路径规范化到 `/mcp`。
- `HTTP_CA_FILE_ENV = "EXP_RS_MCP_HTTP_CA_FILE"`（:137）：`https://` 端点的唯一信任锚；缺失/不可解析 → 构造期类型化 `HTTP_CA_INVALID`，零请求发出（`loadCaFile` :172-191，X509 逐块校验）。
- `DECISIONS D-8`（.planning/mcp-http-tls-and-push-202612/DECISIONS.md:65-68）：客户端保持 loopback-only 的原始理由——(i) 上 track 已把非回环客户端登记为范围外；(ii) 该 GOAL 的 gate 4 断言全部可在 loopback 完成；(iii) SSH 隧道/端口转发路径不断。放开是显式「后续项」。
- 服务端已支持非回环绑定：`--mcp-http-host` + 令牌源（+TLS 或 `--mcp-http-allow-plaintext`）。

## 7. 文档漂移（E3 修正对象）

- `docs/headless/README.md:140-143`："The entry takes no address argument — it always binds `127.0.0.1`, and the underlying `McpHttpBridge` refuses any non-loopback bind in its API" —— 与 `--mcp-http-host` 自 #3017 起已存在的事实不符（同文件 :104 行的表格本身已记载 `--mcp-http-host`，属段落间漂移）。

## 8. 宿主网络事实

- `ip -o addr`（2027-01-02）：本机有多个非回环地址——`wlan0` = `192.168.31.130/24`（+ 全局 IPv6 `2409:8a62:a3:8770::51a`、`2409:8a62:a3:8770:6b57:f92d:35d1:6fb8`）、`ztfcaundtq` = `192.168.193.127/24`、`Meta` = `198.18.0.1/30`。
- 结论：**远程形态的端到端用例可在本机执行**（服务端绑非回环本机地址，客户端连同一地址——满足 GOAL"只连接本机"约束，Autonomy default D-5）。

## 9. ADR 编号复核

- `ls docs/adr`：最高 0225；`0226*`、`0227*` 均无匹配。**本 track 固定使用 0227**；0226 预留给同批 03。

## 10. E2 静态根因（复现前的代码定位）

- 校验器：`workflowDefinitionFromJson`（src/workflow/workflow_definition.cpp:82-）对每个 step fail-closed 要求字符串 `id`（缺 → `"step: missing 'id'"`，:158-172）；DAG 依赖按 id 引用、checkpoint 双空 id 会拒绝恢复（注释记录的设计决定）。
- 文档化样例：`data/pipelines/*.json` 的 steps 只有 `operator`+`params`，**无 `id`**（为 CLI `--pipeline` 面所写）。
- 结论（待复现验证）：`run_workflow` 提交文档化样例 → INVALID_PIPELINE（"step: missing 'id'"）。对齐方向见 DECISIONS D-3。
