# feat: 生成产物管理与下载——OutputCatalog、asset 工具、MCP resources、Dock 产物面板、CLI outputs 与保留治理

Outputs management track (GOAL 05). Branch `zcode/outputs-management-download`, baseline `origin/master@c728cf9a`.

## Summary

一次 agent 运行提交的产物此前"生成之后"在四个面都缺失（agent 工具只有 inspect/validate/relink；MCP `resources/list` 返回空数组且无 `resources/read`；Dock 只有"上图"；CLI 无 outputs 命令族、无保留治理）。本 track 以 Qt-free `OutputCatalog` + `output_export` 为唯一 seam 补齐五个工作包：

- **WP-A 核心 seam**：`output_catalog.{h,cpp}`（过滤/稳定排序/分页 ≤200）、`output_export.{h,cpp}`（目录+manifest `sicnu.output-manifest/1`、逐条 sha256（FIPS 180-4 内置实现，与 Qt QCryptographicHash 交叉测试）、2GiB/500 文件预算先于写入拒绝、staged 原子发布、missing→`EXPORT_PARTIAL`、协作取消钩子）。
- **WP-B 工具与 MCP**：`asset:list_outputs`（只读）/`asset:export`/`asset:discard`（审批类别 `asset-write`，discard 另需 `confirm:true`，被血缘引用整体拒绝）；taxonomy 行、宿主目录/路由准入（`spatialOutputsWrite`）、MCP 前缀 `asset:`；`mcp_resources.{h,cpp}` + `resources/list|read|templates/list` 三分支（URI `exp-rs://outputs/{executionId}/{assetId}` + `/recent`；≤8MiB blob；越界 -32602；缺失 -32001）；Pi 桥接默认前缀 + `asset` 与 `exprs_list_output_resources`/`exprs_read_output_resource`；两份协议文档。
- **WP-C Dock 产物面板**：`ResultsPanelModel`/`ResultsPanelWidget`（objectName `OutputsTab`）——按运行分组、筛选、上图/打开文件夹/导出下载（工作线程+协作取消）/复制路径/丢弃（被引用禁用）；刷新事件驱动（运行终态+资产提交），无轮询；copilot dock 重构为 对话/产物 页签（全部既有 objectName 保留）。
- **WP-D CLI outputs**：`list|export|verify|purge --temp [--dry-run]` 按 ADR 0177 退出码与四元组；`cli_commands.cpp` 仅 +10 行（分发分支+词汇表）；`tests/cli_outputs.py` 子进程 e2e（真实 CLI × fixture 工程）。
- **WP-E 保留治理**：`output_retention.{h,cpp}`（Qt-free 评估：committed 永不自动删、被引用不删、配额 oldest-first、孤儿标记、temp→archived 转移）；`retention_records.{h,cpp}`（`sicnu.retention-record/1`，evaluatedAt epoch-ms double 写/qint64 读）经 workspace 审计；偏好"Generated Outputs"页三键（默认 7 天、配额 0=关闭）——**无启动自动清理**。

## 未完成工作包

无。WP-A（核心 seam）、WP-B（asset 工具 + MCP resources + Pi 桥接）、WP-C（Dock 产物面板）、WP-D（CLI outputs）、WP-E（保留治理）五个工作包全部实现并通过本地完成门禁；后续项见 OUT_OF_SCOPE（`resources/subscribe`、反向 task→assets 索引化、导出 zip 加密分卷）。

## Test evidence（local only — no CI）

见 `.planning/outputs-management-download/EVIDENCE.md`（每个 gate 一条命令 + 退出码）。关键 gates（Phase 8 修复后复跑）：

- `ctest -R test_output_catalog -j1` → 14/14（含符号链接目标走私/悬空符号链接/类型不匹配 manifest/manifest 文件名穿越新用例）
- `ctest -R test_mcp_resources -j1` → 6/6（+FIFO 拒绝）；`node --test pi/test/resources_bridge.test.mjs` → 6/6
- `ctest -R test_asset_output_tools -j1` → 6/6（含宿主审批类别 `asset-write`、discard confirm、孤儿+被引用整体拒绝、BARE taskReference 归一化）
- `ctest -R test_results_panel -j1` → 2/2；`ctest -R test_agent_copilot_ui -j1` → 18/18（dock 页签重构零回归）
- `ctest -R cli_outputs -j1` → 2/2（python 子进程 e2e，真实 `sicnu_geo_rs_cli` × fixture 工程，含重叠拒绝/坏 manifest/purge 计划形态断言；`cli_commands.cpp` diff +13 ≤ 15）
- `ctest -R 'test_output_retention|test_preferences_outputs' -j1` → 8/8（committed/引用保护、配额 oldest-first、孤儿标记、retention-record ms roundtrip）
- `python3 scripts/check_translation_freshness.py --repo-root .` → PASS（45/45 填译，unfinished=0）；`ctest -R test_theme_selector_parity -j1` → 4/4
- GOAL 不可判定词检查 → 0 hits；三份独立审查写入 REVIEW_LOG.md，P0/P1 open = 0

## Notes for reviewers

- 本 track 在提交后跑了两轮只读审查子代理（对抗性 + 标准/规范），发现 3×P1、~15×P2 并全部修复（重叠拒绝下沉 output_export 核心并免疫符号链接、resources/read 非-regular-file 守卫、purge 接线保留规则评估器等）；处置台账见 `.planning/outputs-management-download/REVIEW_LOG.md`，决策见 DECISIONS.md D-016…D-020。
- `resources/subscribe` 明确列为后续项（OUT_OF_SCOPE）；`prompts/*` 归 02；`pi/mcp_bridge.ts` 归 03。
- 与开放 PR 的重叠：#2252（cli_commands.cpp，hunk 不相交）、#2253（mcp_server.cpp prompts 分支相邻，语义无重叠）——rebase 处理，见 DECISIONS.md D-002。
- P0 (out of scope)：无。

## P0 (out of scope)

无。
