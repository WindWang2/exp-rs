# REVIEW_LOG — outputs-management-download

Three independent reviews (GOAL Phase 7): #1 baseline audit (done in Phase 0,
see BASELINE.md §5.4), #2 adversarial security review, #3 standards/spec
review. Findings table: ID / severity (P0-P3) / status (open | fixed |
justified) / where.

## Review #1 — baseline audit（Phase 0，已完成）

见 BASELINE.md §5（尤其 §5.4 权威记录约定：Committer 写 BARE 数字 taskReference，
collector 端归一化）与 DECISIONS.md D-001（子代理引用的 review 路径 UNDETERMINED，
改为 GOAL 自身四条经验教训硬规则化）。无代码发现。

## Review #3 — standards/spec（.agents/AGENTS.md 四准则、workspace_containment 约束、MCP 规范、ADR 0177、docs/ui-architecture.md、Completion gate 逐条核验）

**结论：PASS with conditions。** 全部完成门禁命令组（7a–7h）逐条原样复跑通过
（计数与 EVIDENCE.md 最终表一致）；七份规划文件齐备；MCP resources 形状逐字段合规、
ADR 0177 CLI 契约合规、ui-architecture §9 合规、CONTEXT.md 词汇合规。
AGENTS.md 四准则（Think Before Coding / Simplicity First / Surgical Changes /
Goal-Driven Execution）均合规。发现：1×P1（流程）、1×P2（代码）、4×P3。

合规确认（无发现）：resources/* 方法仅收 uri/cursor/limit（无文件系统路径入参，
SICNU_MCP_WORKSPACE 包含性保持）；list/read/templates 形状逐字段符合 MCP 规范
（nextCursor=0 时省略=合规；未知方法 -32601、参数 -32602）；exit-code 表 0–7 与
四元组未动、api_version 3.0 未动；outputs 退出码映射与文档一致；新面板单一后端
seam（collectOutputRecords）+ objectName OutputsTab + 信号外联、零 setStyleSheet/
颜色字面量；Execution Id 全走 ExecutionId API、无手拼 "task-"。

- **S3-P1-1（流程）** REVIEW_LOG 审查节为占位符、发现台账零行——门禁 9 的
  grep 仅因空表而"空洞通过"，实质要求（三份审查写入）未满足。→ 本次写入即修复；
  Review #2 到达后补录。**Status: fixed**
- **S3-P2-1（代码）** `governance_tools.cpp` 的 `pathWithin` 是 containment
  权威（`workspace_containment.h`）之外的漂移副本：`canonicalFilePath()`+
  `absoluteFilePath()` 正是权威文件明令禁止的结构（词法折叠 `link/..`、不解析
  Windows junction）。它是 asset:export 目的地重叠拒绝的门，词法 `link/..` 形状
  的 dest 可在权威文档记载的 precisely 场景绕过该额外防线（缓解：MCP 沙箱主防线
  `validateWorkspacePaths` → containment 权威仍完好，故 P2 非 P1）。
  → 修复：以 `containment::weaklyCanonicalPath`/`canonicalPathWithin` 重实现。
  **Status: fixed（Phase 8）**
- **S3-P3-1** CLI `outputs export` 无 agent 工具的同款重叠拒绝，而
  `docs/cli/outputs.md:33` 声称 "mirrors the agent tool"——文档不符 + 非对称。
  → 修复：CLI 补同款拒绝（源/目的互相包含即拒绝）。**Status: fixed（Phase 8）**
- **S3-P3-2** `governance_tools.cpp:858` 游走缩进（样式）。**Status: fixed（Phase 8）**
- **S3-P3-3** fixture/测试手写 wire 形态 "task-101/102" 字面量；生产写 BARE 数字
  （`output_committer_task_center.h:46`），`executionIdFromTaskReference` 的
  BARE 回退分支无测试覆盖。→ 补单测覆盖 BARE 形态。**Status: fixed（Phase 8）**
- **S3-P3-4（观察，不违约）** 未知 (executionId,assetId) 发 -32602 而文件缺失发
  -32001——与 GOAL 默认 2 完全一致；仅记录（通用 MCP 惯例用 -32002 表未知资源）。
  **Status: justified**

## Review #2 — adversarial (path traversal, symlinks, approval bypass, discard
## of referenced assets, async bare pointers, URI injection, blob cap bypass, redaction, deletion races)

**结论：核心 seam 扎实**（OutputCatalog Qt-free 有界、URI 解析严格无注入路径、
copilot 宿主真实审批门、SHA-256 正确、导出/禁用/血缘机制基本 fail-closed），
但发现 **3×P1、11×P2、7×P3**。逐条处置见台账（S2-*）。

- **P1（全部 fixed，Phase 8）**
  - **S2-P1-1 符号链接目标绕过治理树重叠拒绝**（pathWithin 词法 vs canonical 比较）
    → 重叠判定改走 containment 权威的 weakly-canonical 形态并下沉 output_export
    核心（D-017）；悬空符号链接显式拒绝；测试：`a symlinked destination cannot
    smuggle an export into the governed tree`。
  - **S2-P1-2 resources/read 对非普通文件挂起/终止进程**（FIFO → open 阻塞/
    tellg -1 → length_error，resources/* 分支在 try/catch 之外 → std::terminate）
    → `is_regular_file` 先行拒绝（-32001）、读上限 cap+1（增长文件改走 manifest
    路径）、三个 resources/* 分支包进与 tools/call 同款 try/catch（-32603）；
    测试：`resources/read refuses a non-regular file at a governed path`。
  - **S2-P1-3 保留策略无生产调用方**（purge 无视规则、被引用 temp 会被删、
    dry-run 列出与规则无关的候选）→ purge 接线 evaluateRetention（D-016）；
    e2e 断言计划形态；评估语义由 test_output_retention 覆盖。
- **P2（fixed：4/5/7/8/9/10/13/19；justified：6→fixed、11、12；14/15/16/17/18/20 fixed）**
  逐条见台账；要点：导出 copy 兜底移除（无半填充目的地）、discard 诊断面
  （fileDeleted/warning）、孤儿豁免取消（被引用孤儿整体拒绝）、Dock TooLarge
  不再伪装成功、zip 临时文件+成功后原子改名、CLI export 重叠拒绝（核心继承）、
  verify 类型守卫+try/catch（不可信 manifest → exit 2 不崩溃）、刷新合并、
  游标 INT_MAX 截断、verifyExportedTree 文件名纪律（遍历/探测拒绝）。
- **P3**：导出字节重述自暂存副本；zip 失败保留成功 envelope（zipFailed）；
  list_outputs `truncated` 披露；大小写不敏感比较经 canonicalPathWithin 的
  平台规则解决；manifest 绝对路径为设计内（与 list_outputs 一致，无凭证——
  独立确认 DerivationRecord.parameters 从未被新代码读取）。
- **无发现类目**：URI 注入（严格解析+assetId 仅作快照键）、copilot 审批绕过、
  discard confirm 双层、reap 安全语义、exportFileNameFor 遍历、blob 上限常规
  路径、Pi 桥接参数、面板异步 worker（shared_ptr 取消 + queued 返回）、dock
  lambda 捕获/UniqueConnection、CLI 参数解析 fail-closed、QgsZipUtils 错误
  披露（本地日志）。

## Findings ledger

| ID | Review | Sev | Status | Location | Note |
| --- | --- | --- | --- | --- | --- |
| S2-P1-1 | #2 | P1 | fixed | governance_tools.cpp pathsOverlap + output_export.cpp 核心重叠拒绝 | D-017；符号链接/悬空链接测试覆盖 |
| S2-P1-2 | #2 | P1 | fixed | mcp_resources.cpp + mcp_server.cpp | regular-file 守卫 + cap+1 读 + resources/* try/catch；FIFO 测试 |
| S2-P1-3 | #2 | P1 | fixed | outputs_commands.cpp purge + src/processing/CMakeLists.txt | D-016；e2e 断言计划形态 |
| S2-P2-4 | #2 | P2 | fixed | output_export.cpp | copy 兜底移除 → rename 重试一次 + fail closed |
| S2-P2-5 | #2 | P2 | fixed | governance_tools.cpp (discard) + results_panel_widget.cpp | fileDeleted/warning 面板+工具两面 |
| S2-P2-6 | #2 | P2 | fixed | governance_tools.cpp (discard) | 孤儿豁免取消；测试覆盖 |
| S2-P2-7 | #2 | P2 | fixed | results_panel_widget.cpp | TooLarge → 警告分支，不发成功信号 |
| S2-P2-8 | #2 | P2 | fixed | governance_tools.cpp zipExportedDirectory | 临时 zip + 成功后替换；remove 失败拒绝 |
| S2-P2-9 | #2 | P2 | fixed | output_export.cpp 核心检查 | CLI export 重叠拒绝继承 |
| S2-P2-10 | #2 | P2 | fixed | output_export.cpp parseManifestJson + outputs_commands.cpp verify | 类型守卫 + try/catch → exit 2 |
| S2-P2-11 | #2 | P2 | justified | mcp_server.cpp | D-018：GOAL 指定 confirm 即门；本机 stdio；仅治理资产；硬化记 follow-up |
| S2-P2-12 | #2 | P2 | justified | docs/cli/outputs.md + docs/agent/output-retention.md | D-019：单写者约束文档化 |
| S2-P2-13 | #2 | P2 | fixed | results_panel_widget.cpp scheduleRefresh + dock 接线 | 250ms 合并；D-020 |
| S2-P3-14 | #2 | P3 | fixed | output_export.cpp verifyExportedTree | manifest 文件名纪律（裸文件名） |
| S2-P3-15 | #2 | P3 | fixed | output_export.cpp | entry.bytes 重述自暂存副本 |
| S2-P3-16 | #2 | P3 | fixed | governance_tools.cpp (export) | zip 失败保留 envelope（zipFailed/zipError） |
| S2-P3-17 | #2 | P3 | fixed | governance_tools.cpp (list_outputs) | 游标 clamp 到 INT_MAX |
| S2-P3-18 | #2 | P3 | fixed | governance_tools.cpp pathsOverlap | canonicalPathWithin 平台大小写规则 |
| S2-P3-19 | #2 | P3 | fixed | results_panel_widget.{h,cpp} | 死字段+头注释移除（D-020） |
| S2-P3-20 | #2 | P3 | fixed | governance_tools.h/.cpp collectOutputRecords | truncated 出参 + 工具输出披露 |
| S2-P3-21 | #2 | P3 | justified | output_export.cpp / mcp_resources.cpp | manifest 绝对路径与 list_outputs 一致（设计内）；无凭证独立确认 |
| S3-P1-1 | #3 | P1 | fixed | .planning/…/REVIEW_LOG.md | 本文件即修复（三审查齐 + 台账实 filled） |
| S3-P2-1 | #3 | P2 | fixed | src/agent/spatial_tools/governance_tools.cpp | 与 S2-P1-1 同根同修（containment 权威 API） |
| S3-P3-1 | #3 | P3 | fixed | src/cli/outputs_commands.cpp + docs/cli/outputs.md | 与 S2-P2-9 同修 + "mirrors" 措辞兑现 |
| S3-P3-2 | #3 | P3 | fixed | src/agent/spatial_tools/governance_tools.cpp:858 | 缩进修正 |
| S3-P3-3 | #3 | P3 | fixed | tests/test_asset_output_tools.cpp | BARE taskReference 归一化测试（生产路径覆盖） |
| S3-P3-4 | #3 | P3 | justified | src/agent/mcp_resources.cpp | 与 GOAL 默认 2 一致（未知资源 -32602/缺失 -32001） |

P0/P1 open 计数：**0**（P1 全部 fixed；P2/P3 fixed or justified）。
