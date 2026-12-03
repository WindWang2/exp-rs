# CAPABILITY MATRIX — outputs-management-download

能力 × 准入面（copilot 宿主 / MCP / Pi 桥接 / CLI / Dock / 治理）。

| 能力 | Copilot 宿主 | MCP 协议 | Pi 桥接 | CLI | Dock 面板 | 治理/审计 |
| --- | --- | --- | --- | --- | --- | --- |
| 列出产物（按 execution/时间窗/状态） | `asset:list_outputs`（readDiscovery，免审批） | —（经 resources/list 承担） | `exprs_asset_list_outputs` | `outputs list`（exit 0/6） | OutputsTab 树 + 筛选 | GovernanceStore 镜像 + DataManager provenance（collectOutputRecords 单一采集） |
| MCP 资源化（URI/分页/blob/manifest） | — | `resources/list` / `resources/read` / `resources/templates/list`（≤100/页，≤8MiB blob，大文件 manifest+artifact_read 指引；越界 -32602 / 缺失 -32001） | `exprs_list_output_resources` / `exprs_read_output_resource`（无条件注册） | — | — | 快照经同一 collector；URI 解析 Qt-free（mcp_resources） |
| 导出到用户目录（manifest + sha256，预算/原子） | `asset:export`（审批 asset-write；MCP 面由 workspace 沙箱containment） | 经 tools/call 沙箱门 | `exprs_asset_export` | `outputs export`（partial→3，too-large→2） | 导出下载按钮（工作线程+取消） | manifest schema `sicnu.output-manifest/1` |
| 丢弃误操作产物 | `asset:discard`（审批 asset-write + confirm:true；被引用整体拒绝） | 经 tools/call | `exprs_asset_discard` | —（purge 仅 temp 域） | 丢弃按钮（被引用**禁用**+确认+复核拒绝） | DataManager::reap（DeletableSource 门控；assetRemoved 事件） |
| 上图 | `showResultOnMapRequested`（既有信号） | — | — | — | 上图按钮 → dock 信号 → main_window_docks 既有连接 | — |
| 保留评估/清理 | — | — | — | `outputs purge --temp [--dry-run]`（逐条事务 reap，failed[] 审计） | —（策略仅在偏好页配置） | `RetentionRecord`（sicnu.retention-record/1）→ workspace 审计；规则三键 preferences/outputs/* |
| 运行终态/资产提交刷新 | —（宿主 runIdle/toolCompleted） | — | — | — | assetAdded/assetChanged + run 事件触发刷新，无轮询 | DataManager 信号 |

审批类别：`asset-write` = {asset:export, asset:discard}（approvalPlan step.category）；discard 另需 `confirm:true`（工具内 CONFIRM_REQUIRED）。只读面：asset:list_outputs / resources/* / outputs list / verify / dry-run。
