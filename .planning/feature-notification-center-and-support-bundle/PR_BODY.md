# feat: 通知中心、一键诊断包（Dock + CLI doctor bundle）与只读告警工具

## 未完成工作包

无 — WP-A（通知中心 + 四类来源接入）、WP-B（一键诊断包 Dock + CLI）、WP-C
（`spatial:notifications` 只读工具）、WP-D（文档）四个工作包全部交付并通过
本地完成门禁；边界与残余项见下方 Notes for reviewers（无半做项）。

## 摘要

四类"会告警但无处安放"的来源（可观测阈值、Data Doctor 批量体检、保留策略
dry-run、Task Center 失败终态）此前各自以状态栏瞬时提示或对话框出现，关掉
即消失；出问题时也没有把"这台机器上发生了什么"打包给支持人员的手段。本
track 以两个 Qt-free 核心（`notification_store.*`、`diagnostics_bundle.*`）
+ 两个薄适配面（停靠面板、CLI）补齐：

- **WP-A 通知中心**：`NotificationStore`（schema `sicnu.notification/1`）经
  独立第二 SQLite 连接持久化到 workspace 治理 DB 的附加表
  `sicnu_notification`（WAL 多连接共存； GovernanceStore schema 零改动——
  其 append-only audit trail 无删除 API，滚动上限无法在该层表达，
  DECISIONS D-008）。250 ms 合并窗口（仅未确认行、仅时间前向；distinct
  detail 有界累加 ≤2000 字符）、1,000 条滚动上限（最旧已确认先逐出）、
  内存回退（治理库未开/前向容忍只读时）。停靠面板
  `NotificationCenterDialog`（objectName `NotificationCenterDock`，默认隐藏，
  窗口菜单 toggle）：来源/级别/仅未确认筛选、单条与全部确认、清空已确认、
  生成诊断包按钮；showEvent/hideEvent 门控 1 s 轮询；颜色只用
  `SicnuUi::Tokens`。四类来源接入：observability 阈值告警（`emit` 旁路
  append，状态栏行为保留）、Data Doctor 批量结论（每批 1 条聚合，最重
  级别）、保留策略 dry-run（`output_retention.cpp` 可注入 sink，GUI 注册；
  CLI 进程不注册故不产通知行，DECISIONS D-012）、Task Center 失败终态
  （面板内 `taskUpdated` queued 连接，隐藏时也落账）。双语
  （NotificationCenterDialog 22 条 + 3 context 9 条）。
- **WP-B 一键诊断包**：Qt-free `DiagnosticsBundle`——收集 env-doctor、
  Data Doctor 摘要、Pi/Python/Node receipts（`share/sicnu-geo-rs/*.json`，
  实证修正 GOAL 的 `sicnu.pi-receipt/1` 转述，DECISIONS D-015）、最近 N 条
  `agent.run.metrics`（trace sink 快照或文件尾读，固定字段）、fault
  registry 快照、日志尾部（SICNU_TRACE 的 NDJSON 尾 ≤2,000 行/文件）、构建
  身份 → `sicnu-support-bundle/1` manifest（files[]{name,bytes,sha256}、
  missing[]、redaction[]）。六条脱敏规则（bearer 先行——顺序陷阱；userinfo
  凭据整体丢弃；JSON 转义感知；复数键；home 转义形态；金丝雀测试锁定）。
  ≤50 MiB / ≤60 s 预算，成员失败降级 missing[] 整体仍生成（exit 2 部分成功，
  DECISIONS D-014）。zip 为核心内置 STORE 写入器（GOAL 的"复用 output_export"
  前提与事实不符——它无 zip 能力；QgsZipUtils Qt 绑定且 CLI 不可达，
  DECISIONS D-016）。Dock 按钮（QtConcurrent worker 化，GUI 不冻结）；CLI
  `doctor bundle --out`（ADR 0211：0 全齐 / 2 部分 / 3 写失败 / 6 用法 /
  7 暂存不可建）；`cli_commands.cpp` 仅 +6 行（gate ≤15）。
- **WP-C 只读告警工具**：`spatial:notifications`（taxonomy `context/read`，
  宿主 readDiscovery 准入，MCP `spatial:` 前缀既有桥接零改动）列历史 +
  来源/级别/未确认/limit 过滤；出口 title/detail 过同一 redactText（agent
  出机面与人工包同 doctrine）；无 append/ack/clear 路径。
- **WP-D 文档**：`docs/cli/doctor-bundle.md`（内容/脱敏/退出码）、
  `docs/ui-architecture.md` §38、CHANGELOG、`docs/headless/README.md` 命令表
  一行（`doctor` 进面后契约测试所迫，DECISIONS D-020）。

## 与开放 PR 的重叠声明

Phase 0 实测 `gh pr list --state open` → 0 个开放 PR（基线
`origin/master@9af771a925`，239ce0303..origin/master 60 提交均不触碰写范围，
`git diff --stat` 为空）。rebase 于 runbook 第 4/9 步执行。

## Review

两份独立审查（对抗 + Standards/Spec）共 33 项发现，Phase 8 全部闭环：
P0×2 / P1×4 / P2×13 fixed，P3×14 中 fixed×10、justified×4（明细与逐项处置
见 `REVIEW_LOG.md` R2/R3 两表）。代表性条目：

- fixed (P0)：`Authorization: Bearer <token>` 形态下 assignment 规则先行吞掉
  字面量 Bearer 而 token 明文存活 → 规则重排为 bearer 先行（金丝雀回归
  锁定）；`diagnostics_bundle.cpp` 缺 `notificationNowMs` 声明头 → 编译必败
  → 补 include。
- fixed (P1)：工具 headless 路径解析与 main.cpp 分叉且不建父目录（套件
  必败）→ 逐字对齐 + mkpath；`docs/headless/README.md` 命令表缺 `doctor` 行
  （契约测试必败）→ 补行（D-020）；"日志尾部"成员无生产调用方（半做）→
  `defaultTraceLogPaths()` 双面接入。
- justified (P3)：retention sink 在 GUI 进程无 dry-run 调用点（接口存在、
  sink 语义已被测试锁定、产品面超出写范围）；治理库"同路径原地重建"的
  重开探测残余（WorkspaceService 信号不在写范围）；home 大小写不敏感替换
  （产品目标 Linux）；`beforeMs` 预留泛化（注释标明）。

## P0 (out of scope)

无。
