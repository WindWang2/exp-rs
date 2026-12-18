# 产物管理三期：桥接实时推送 · 多会话订阅 · 归档/恢复 · 下载中心

## 未完成工作包

（无 —— 四个工作包全部完成：A 桥接实时推送 / B 会话键隔离 / C 归档与恢复 / D 下载中心。范围外记录见文末。）

## Summary

产物管理二期（#2323）在自己的 OUT_OF_SCOPE 里列了四件事；本三期按 GOAL 05 的四个工作包全部落地：

- **WP A · 桥接实时推送**：`pi/mcp_bridge.ts` 不再丢弃入站通知 —— `notifications/resources/*` 帧经有界 FIFO（≤ 256，溢出丢弃最旧并计数）转发给 shell；`exp-rs-spatial.ts` 按 initialize 能力选路：`resources.subscribe` → 推送模式（`updated` 直转 `exp-rs.outputs.updated` 会话消息，`list_changed` 触发一次 re-list 差分，重启后代际重订阅），旧服务端 → 保留 2 s 差分轮询并在 `exprs_status` 标 `outputs push: fallback-polling`。未知 kind/方法忽略 + 计数。
- **WP B · 订阅会话键隔离**：服务端订阅键从常量 `"stdio"` 改为每连接生成的 `stdio-<pid>-<seq>`（双实例不碰撞），`setResourcesSessionId`/`dropResourcesSession` 为多会话传输与连接拆除留缝；双实例互不串扰、单会话退订/丢弃不影响另一会话、每会话 64 上限由 `test_mcp_resources_sessions` 证明。
- **WP C · 归档与恢复**：`output_retention` 新增产线动作 —— `archiveOutputs`（≤ 500 文件 / ≤ 2 GiB 元数据先检、血缘保护 + `--force`、单文件原子 rename、任一失败整批回滚、冷目录写入 `sicnu.output-manifest/1` 清单使 `outputs verify <cold>` 直接可用、`sicnu.output-archive/1` 台账原子落盘）与 `restoreOutputs`（先解析后移动、路径穿越拒绝、清单重写、台账行清除）；CLI `outputs archive --execution|--older-than --dest [--dry-run] [--force]` / `outputs restore --asset`（ADR 0211 退出码；`cli_commands.cpp` 零改动）；`outputs list --state=archived` 经台账 overlay 投影（血缘与反向索引按构造保留）。
- **WP D · 下载中心**：Dock 新页签 `DownloadCenterTab`（`DownloadCenterWidget`）——导出历史持久化 `sicnu.download-history/1`（时间 / 目标 / 文件数 / 大小 / 状态，≤ 500 滚动），打开目标文件夹 / 重跑 / 复制 manifest 路径；记录由面板 `exportRecorded` 事件驱动（GOAL default 4），重跑经 Dock 解析资产 id 后走面板同一条异步导出路径（无第二实现）。

## Verification（本地证据，全部 exit 0 / 100% passed；详见 .planning/.../EVIDENCE.md）

- `node --test pi/test/r43_push_forward.test.mjs pi/test/r43_push_fallback.test.mjs pi/test/r43_push_storm.test.mjs`（17/17，含 301 帧风暴 → 45 丢最旧、毒帧异常被吞、桥存活）+ Pi 全套 123/123
- `ctest -R test_mcp_resources_sessions -j1`（双实例隔离）/ `test_output_retention_archive`（移动、回滚、血缘拒绝、预算、台账、穿越拒绝、overlay）/ `cli_outputs_archive`（usage ×5、资产根内拒绝 E-2、dry-run、归档 + 冷 verify + archived 投影、恢复）/ `test_download_center`（历史、持久化、滚动上限、三动作）—— 全部 100%
- 一/二期回归电池 `ctest -R 'cli_outputs_fixture_setup|test_output_catalog|test_asset_output_tools|test_mcp_resources|test_results_panel|cli_outputs|test_output_retention|test_download_center|test_mcp_resources_sessions' -j1` → **100% / 80**；复审修复后全门禁电池（13 家族／33 用例：retention-archive 12、download-center 3、theme-parity 4、resources-subscribe 6、resources-sessions 5、fixture + cli_outputs + cli_outputs_archive）→ **100% / 33**
- `python scripts/check_translation_freshness.py --repo-root .` → PASS（含 master 漂移的 253 条 + 复审后 rebase 带入的 #2625 一条 + `-rerun-%1` 一并翻译；该门禁在 master 上本已 FAIL，已在本地验证）
- 存在性断言（goal-template 两条命令）→ 无 MISSING
- rebase 到 `origin/master` `16c856a4df`（含已合并 #2582/#2566）后重跑：构建 GREEN、ctest 电池 33/33、Pi 全套 135 tests / 124 pass / 0 fail / 11 skip（exit 0，r43 17/17）、freshness PASS、存在性断言空输出

## Cross-review

三份独立审查（#1 基线审计 / #2 对抗 / #3 规范）记录于 `.planning/outputs-management-phase3-202612/REVIEW_LOG.md`；P0/P1 = 0，P2/P3 全部 fixed 或 justified。

## Notes for reviewers

- 测试主机工具链（GCC 16.2.1 snapshot + binutils 2.47）存在**瞬时**编译器/链接器段错误（大 TU，约每 150–300 步一次）；构建经 keep-going 重试循环收敛至 GREEN，其中一次 ld 段错误把 `libqgis_core.so` 写坏（readelf 检出 → 删除重链）。与本 track 代码无关，重试即愈。
- `pi/test/r29_t03_status_tool.test.mjs` 的两处注册表断言在 master 上已过期（二期新增订阅工具后未更新，本地验证 master 上即红）；本 track 顺手修复。`scientific_workflow_compiler_11` 的知识页预算超限为 master 预先存在的问题，本 track 不动（见 OUT_OF_SCOPE）。
- 与已合并的 #2582（pi SDK 1.10.0，`c75c769409`）在 rebase 时于 `pi/exp-rs-spatial.ts` 的 `exprs_status` 行构造处有并行编辑：两侧都保留（`lines = [..., pendingLine]` 后再 `lines.push(outputsPush)`）；`pi/test/r29_t03_status_tool.test.mjs` 的过期注册表注释冲突取 master 侧（两侧断言列表本来就一致）。rebase 后重建 + 门禁重跑全绿（见 EVIDENCE Phase 8）。

## OUT_OF_SCOPE（记录）

- 导出加密（仓库无加密原语；继续列为后续，GOAL default 6）。
- 多会话/网络传输的真实落地（会话键缝隙已就位，传输本身不做；GOAL WP B 范围即"会话键隔离 + 双实例证明"）。
- `scientific_workflow_compiler_11.test.mjs` 的 knowledge-page 预算超限（master 上预先存在，未触碰该页）。
- MCP `resources/read` 对已归档资产应答 RESOURCE_MISSING（活文件已入冷目录；冷副本经 `outputs verify <cold>` 校验）——跨面语义记录于 docs/cli/outputs.md。
