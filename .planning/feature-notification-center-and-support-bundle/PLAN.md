# PLAN — feature-notification-center-and-support-bundle (GOAL 02)

Branch `zcode/feature-notification-center-and-support-bundle`, worktree
`../exp-rs-feature-notification-center-and-support-bundle`, off `origin/master`.

## 设计总纲

两个 Qt-free 核心 + 两个薄适配面（codebase-design 技能:核心无 Qt,适配层薄壳）:

1. **`src/app/notification_store.{h,cpp}`** — Qt-free 通知存储（WanderStatus 风格接口,
   nlohmann::json 序列化,无 QString）。落地点:
   - 打开/迁移治理 DB（复用 `src/data/governance/workspace_service.h` 打开的同一 SQLite;
     自建表 `notification_history`,migration 模式照抄既有治理表建表模式）
   - schema `sicnu.notification/1`:`id, source, severity, title, detail, createdAtMs, acknowledgedAtMs`
   - `append(source, severity, title, detail, createdAtMs)` → id;250 ms 合并窗口
     （同 source+severity+title 在窗口内合并为一条,detail 追加计数或更新 latest）
   - `list(filter{sources, severities, unacknowledgedOnly, limit, beforeMs})` → 时间倒序
   - `acknowledge(ids)`, `acknowledgeAll(beforeMs)`, `clearAcknowledged()`;`counts()`（徽标用）
   - 上限 1,000 条滚动:超限时先丢最旧已确认,再丢最旧未确认（保底）
2. **`src/app/diagnostics_bundle.{h,cpp}`** — Qt-free 组装与脱敏:
   - `collect(targetZip, options) → BundleResult{manifest, missing[], partial}`
   - 成员:env-doctor JSON、Data Doctor 摘要（`sicnu.doctor-report/1` 汇总或"无报告"占位）、
     Pi/Python/Node receipt（找到即收,找不到记 missing）、`agent.run.metrics` 最近 N 条
     （固定字段,来自 RingTraceSink/file sink）、fault registry `armedFaults()` 快照、
     日志尾部 ≤2,000 行/文件、构建身份（git sha + 版本 + 平台）+ manifest sha256
   - 脱敏规则(全部先于写盘):token/密钥赋值行、URL query 中的 token、
     用户主目录路径(→`<HOME>`)、endpoint 主机名(→`<ENDPOINT>`)、
     不确定命中一律脱（保守原则）;规则名列表写入 manifest `redaction[]`
   - manifest `sicnu.support-bundle/1`:`files[]{name,bytes,sha256}, generatedAtMs,
     build{gitSha,version,platform}, redaction[], missing[]`
   - zip 复用 `output_export` 的 zip 写入路径（不新增依赖）;≤50 MiB、收集 ≤60 s 预算
3. **`src/app/dialogs/notification_center_dialog.{h,cpp}` + dock** — Qt 面板薄壳:
   dock objectName `NotificationCenterDock`（默认隐藏,窗口菜单 toggle,saveState/restoreState）;
   `NotificationCenterDialog` 承载列表(QTreeWidget/QTableView)+来源/级别筛选+单条/批量确认+
   清空已确认+"一键诊断包"按钮(文件对话框选 --out 路径);颜色只用 `SicnuUi::Tokens`;
   所有字符串 QObject::tr() 双语
4. **薄接入点**（每个 ≤ ~30 行改动）:
   - `runtime_observability_dialog.cpp`:阈值告警处 `NotificationStore::instance().append(...)`
     (source `observability`)——保留原状态栏行为不变
   - `data_doctor_dialog.cpp`:批量体检落地处按 findings 严重级聚合 1 条(source `data-doctor`)
   - `output_retention.cpp`:dry-run 结果处 1 条(source `retention`,计划条数/可释放字节)
   - Task Center 失败终态:在 main_window_connections 的 TaskCenter 失败信号处
     （或 TaskCenter 发射失败信号的既有 UI 接线点）append(source `task-center`)
     ——以 Phase 0 盘点的实际接线点为准
5. **`src/agent/spatial_tools/notifications_tool.cpp`** — 只读工具 `spatial:notifications`:
   照 `raster_inspect` 模式（HarnessError/SpatialToolResult）,参数 `limit/sources/severities`,
   从 NotificationStore 只读 `list()`;taxonomy 新条目 + 宿主只读准入;Qt-free(直接读存储)

## 测试（TDD:先测后实现）

| CTest 名 | 文件 | 覆盖 |
| --- | --- | --- |
| `test_notification_store` | tests/test_notification_store.cpp | 四类来源各一条、合并窗口、1000 上限滚动（先丢最旧已确认）、确认/批量确认/清空、schema 字段完整、持久化 reopen |
| `test_notification_center_dialog` | tests/test_notification_center_dialog.cpp | offscreen 面板:列表投影、筛选、确认/清空按钮、来源不可用占位 |
| `test_diagnostics_bundle_redaction` | tests/test_diagnostics_bundle_redaction.cpp | 金丝雀密钥/token/用户目录/endpoint 注入日志→zip 任一成员 grep 不到;manifest 完整性;missing 降级;50MiB/2000 行预算 |
| `cli_doctor_bundle` | tests/cli_doctor_bundle.py | 子进程 e2e:生成 zip + manifest 校验;缺 `--out` → ADR 0211 用法错误码 |
| `test_spatial_notifications_tool` | tests/test_spatial_notifications_tool.cpp | 工具 list 过滤、只读（append 后不变形）、HarnessError 参数错 |

## 文件触点（写范围）

新增:`notification_store.{h,cpp}`、`diagnostics_bundle.{h,cpp}`、
`dialogs/notification_center_dialog.{h,cpp}`、`spatial_tools/notifications_tool.cpp`、
上述 5 个测试、`docs/cli/doctor-bundle.md`。
修改:`main_window_docks.cpp`（dock）、`main_window_misc.cpp`（菜单/状态栏入口）、
`src/app/CMakeLists.txt`、`runtime_observability_dialog.cpp`、`data_doctor_dialog.cpp`、
`output_retention.cpp`、Task Center 失败接线点、`spatial_tools/CMakeLists.txt`、
`tool_taxonomy.cpp`、`agent_tool_host.cpp`、`cli_commands.cpp`（≤15 行）、
`data_doctor_commands.{h,cpp}`（`doctor bundle --out`）、`resources/translations/sicnu_zh_CN.ts`、
`docs/ui-architecture.md`、CHANGELOG。

## 阶段映射

Phase 1 = 核心 1+3+测试(存储/面板);Phase 2 = 接入点 4;Phase 3 = 核心 2+脱敏测试;
Phase 4 = Dock 按钮+CLI;Phase 5 = 工具 C+文档 D;Phase 6 = 全量 gate 复跑;
Phase 7 = 子代理 #2/#3 复核（#1 已用于 Phase 0）;Phase 8 = 修复;Phase 9 = rebase+PR。
