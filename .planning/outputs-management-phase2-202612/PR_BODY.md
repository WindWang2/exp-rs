# feat: 产物管理二期——MCP 资源订阅推送、反向索引、分卷与续传导出、预览与拖放

Track: `zcode/outputs-management-phase2-202612` · baseline `origin/master@2ce21996`（2026-12-08）· local evidence only（未等待/未触发任何远端 CI）。

## P0 (out of scope)

（无）

## 未完成工作包

（无 — A/B/C/D/E 五个工作包全部交付）

## 摘要

一期 #2255 把产物管理从零建到了一（`OutputCatalog` + `output_export` Qt-free seam、`asset:list_outputs/export/discard`、MCP `resources/list|read|templates`、Dock 产物面板五个动作、CLI `outputs list|export|verify|purge`、保留治理）。其 PR_BODY 列出的三项后续——`resources/subscribe`、反向 task→assets 索引、分卷/续传导出——本 PR 全部落地，并补齐 Dock 预览/拖放与 Pi 桥接订阅。

| WP | 交付 | 关键验证（本地，offscreen） |
| --- | --- | --- |
| A | `resources/subscribe` / `resources/unsubscribe`（按资产与按执行两级目标；每会话 64 上限；typed -32602）；`notifications/resources/updated`（`{uri, kind: created\|updated\|discarded, executionId, assetId}`）与合并窗口 250 ms 的 `notifications/resources/list_changed`（PreciseTimer，提前唤醒自动重挂）；DataManager 提交/变更/丢弃事件接线；Qt-free 订阅表/投影器核心（互斥保护、会话键） | `ctest -R test_mcp_resources_subscribe -j1` → 6 cases / 163 assertions 全绿（订阅后提交收到通知、合并窗口单条、上限拒绝、退订静默） |
| B | `sicnu.output-index/1` 持久化反向索引（executionId → assetIds[]，builtAtMs epoch ms）；`queryByExecution` O(1) 且排序/分页与线性路径逐字一致；`removeRecords` 失效；缺失/损坏/过期索引 → 线性回退 + `indexStale` 标记 + 同帧重建；`saveIndex` 原子写（tmp+rename）；`OutputCommitter::outputCommitted` 成功钩子（不改事务语义） | `ctest -R test_output_catalog_index -j1` → 7 cases / 71 assertions 全绿（含 50,000 记录重建 <5 s） |
| C | `--split-size` 分卷导出（`<name>.partNN` + `<name>.manifest.json`，卷序/每卷 sha256/总大小）；中断续传（已写卷按 源前缀 sha256 + 尺寸 校验，复用/续写；不符 → `resume-rejected` 重写）；分卷模式下取消不发布、staging 保留可续传；`verifyExportedTree` 卷感知；CLI `outputs export --split-size=<MiB> --resume` | `ctest -R 'test_output_export_split_resume\|cli_outputs_split' -j1` → 6 cases / 50 assertions + e2e 21 checks 全绿（重组逐位一致、中断续传、校验不符拒绝） |
| D | `OutputPreviewWidget`（栅格缩略图 ≤512 px、工作线程生成、generation 计数丢弃过期结果；JSON/报告 256 KiB 只读纯文本视图——无富文本注入面）；产物行拖出（`application/x-sicnu-output-records` + `text/uri-list`，资源管理器原生复制）；掉落文件夹 → 时间戳子目录导出（原子发布语义保持）+ 每产物进度列表 + 协作取消；drop 发起流程不弹模态框 | `ctest -R test_results_panel_preview_dnd -j1` → 5 cases / 74 assertions 全绿（两类预览、拖放成功、位于资产树内的目标拒绝、取消） |
| E | `exprs_subscribe_outputs` / `exprs_unsubscribe_outputs`（协议方法直连，shell-owned）；桥接丢弃入站通知（`mcp_bridge.ts` 归 03/开放 PR）→ 2 s `resources/list` 差分轮询转 `exp-rs.outputs.updated` Pi 会话消息（D-P5-1，如实记录）；文档三份 | `node --test pi/test/resources_subscribe_bridge.test.mjs` → 12/12；`docs/agent/mcp-resources.md`、`docs/cli/outputs.md`、`docs/ui-architecture.md` 更新 |

## 一期回归

`ctest -R 'test_output_catalog|test_asset_output_tools|test_mcp_resources|test_results_panel|cli_outputs|test_output_retention' -j1` → 全绿（结果见 EVIDENCE.md）；`test_output_committer`（14 cases）不受 `outputCommitted` 钩子影响；`cli_outputs.py` e2e 40 checks 在扩展 fixture 下保持通过。

## 双语文档

`python3 scripts/check_translation_freshness.py --repo-root .` → PASS（unfinished=0, new=0；本 track 新增 24 条 zh_CN 译文）；`ctest -R test_theme_selector_parity -j1` → 4 cases / 125 assertions 全绿。

## 审查（详见 `REVIEW_LOG.md`）

三份独立审查：主代理实现期自审（SELF-01…09——Qt coarse-timer 提前唤醒、libstdc++ ENOENT 语义、manifest 文件字段、模态框死锁、预览线程/析构竞态等，均带回归修复）+ 对抗性审查 + 规范/门禁审查（#2/#3 子代理超时后按 GOAL 回退内联完成，逐条处置见 REVIEW_LOG）。终态 **P0 = 0，P1 open = 0**；对抗性发现的两项 P2（分卷数量爆炸上限、伪造卷清单顺序/去重）已修并带回归测试；其余 P3 记 justified。

## 设计决策（详见 `.planning/outputs-management-phase2-202612/DECISIONS.md`）

- 订阅目标两级：`exp-rs://outputs/{executionId}`（提交前订阅，客户端在运行产出新文件时被推送——mission 场景）与 `…/{assetId}`；`recent` 不可订阅（-32602）。
- 通知合并：`updated` 即时逐事件；`list_changed` 250 ms 窗口合并为一条。
- 索引为目录（execution→assetIds），不是记录存储：空快照 + 已载索引回答空页并标 stale。
- 分卷取消不发布（staging 保留 = 可续传状态）；卷原子、取消在卷边界生效。
- 掉落文件夹导出至 `<dropped>/outputs-export-<timestamp>`（原子 rename 发布要求目标不存在；子目录继承包含性，资产树内目标仍被核心重叠拒绝——不复制包含性权威，D-017）。
- 拖放发起导出只写内联状态标签，不弹模态框（无头/无人值守路径不被阻塞）。

## OUT_OF_SCOPE（记录）

- 导出加密（仓库无加密原语；GOAL default 6 预列）。
- 实时推送入 Pi 需 `mcp_bridge.ts` 转发入站通知（归 03 / 开放 PR #2262/#2263）；当前为 2 s 差分轮询（D-P5-1）。
- 多会话/网络传输（订阅表已按会话键预留；当前仅 stdio 单会话）。
- 归档事件的生产触发面（投影核心支持 `archived`；尚无应用保留转移的产线表面，D-P1-2）。
