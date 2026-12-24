# feat: 跨项目运行历史、运行记录导出与清理、桥接侧对齐 Pi 1.11.0 与本地一键门禁

**未使用 CI，验收全部来自本地命令**（每条声明 → 命令 + 退出码，见 `.planning/run-history-cross-project-and-bridge-sync-202612/EVIDENCE.md`）。本 track 不读取任何远端运行结果或 PR 检查状态（No CI 硬规则）。

## 摘要

运行历史中心（#2742）如实留下的两个边界由本 PR 收口；Pi 侧完成两件收尾。

| WP | 交付 | 关键验证（本地，offscreen / node） |
| --- | --- | --- |
| A 跨项目聚合视图 | `run_record_export.{h,cpp}`（Qt-free，随 `sicnu_run_history_core`）：`aggregateRunHistory` 逐册 `openReadOnly` 语义（`SQLITE_OPEN_READONLY` + `query_only`，零写入），≤30 册 × 每册最新 1,000 条，损坏/缺表/较新 schema 册跳过并计数；`RunHistoryAggregateModel`（7 列 + 尾部 Project 列，共享 delegate 零改动）；面板"全部项目"开关（写操作锁定、"%n 个项目不可读"标注、`jumpToProjectRequested` → `openProjectFrom` 接线）；聚合数据源 = `RecentProjects` + 当前工作区去重 | `ctest -R test_run_history_cross_project` → **8/8**（跨册按时间排序、筛选、跳转；损坏/缺表/缺文件册跳过且其它册照常；聚合前后各册字节不变） |
| B 导出与清理 | `sicnu.run-history-export/1`（CSV/JSON 同源；脱敏 = 记录自身的 basename/redaction，导出不再放大）；`sicnu.run-history-prune-plan/1`（固定豁免、默认 90 天、`--apply` 单册事务 + 回滚）；面板 `Export…` / `Clean up…`（清理先计划 → 确认 → 执行，默认 Cancel）；CLI `history export --format=csv\|json --out=<path> [筛选]` / `history prune [--older-than=N] [--dry-run\|--apply]`（ADR 0211 契约；**分发接线为后续项**，`cli_commands.cpp` 被开放 PR 持有——fixture 经真实命令函数 + 真实 envelope 驱动，镜像 TU 由源码漂移守卫钉住） | `ctest -R 'test_run_record_export\|cli_history_export'` → **11/11**（双格式一致、路径脱敏、固定不删、dry-run 零删除、plan 后 pin 幸存、DROP TABLE 破坏 → 整册回滚） |
| C 桥接对齐 1.11.0 | `pi/package.json` devDependency → 精确 `1.11.0`（integrity 记录）；`pi/package-lock.json` 入库；`pi/test/r44_c_e2e_pi_1_11.test.mjs`（真实扩展 + 真实 host + 回环模型 fixture + 隔离 `PI_CODING_AGENT_DIR`，resolved/rejected 双结果）；`pi/README.md` 兼容性一节；frozen 版本记录（r40/r41/r42）诚实 skip | `node --test --test-concurrency=1 pi/test/*.test.mjs` → **142 tests：132 pass / 0 fail / 10 诚实 skip**（frozen 版本记录）；`r44` 单跑 **2/2**；`no_drift` 4/4 |
| D 本地一键门禁 | `scripts/local-gate.sh`（`--fast`/`--full`，退出码 0/1/2）：配置、`-j2` 构建（RSS/负载触发降 `-j1`）、定向 ctest（**空选择拒绝通过**）、Node 套件（`model-runtime-lifecycle.test.mjs` 文件在树即纳入，未在树（随开放 PR #2868）则 `not-executed` 单列）、翻译新鲜度、不可判定词、`.github` 零改动断言；`docs/agents/goal-template.md` runbook 第 5 步一句引用 | `bash scripts/local-gate.sh --fast` → exit 0（输出摘要见 EVIDENCE）；`--tests '__no_such_test__'` → 非 0 且输出"空选择" |

## 后续项（本 PR 不做，均有归属）

- `history export` / `history prune` 的分发接线：`src/cli/cli_commands.cpp` 被开放 PR #2863 持有（本 track 只读）。命令体已完整交付并在 fixture 下按 ADR 0211 验证。
- ADR 0213 追加"跨项目视图"一节：`docs/adr/0213-run-history-record.md` 被 #2867 持有；该节全文已按 GOAL 写入 `docs/adr/README.md` 的"Pending ADR amendment"节，#2867 合入后落位。
- `model-runtime-lifecycle.test.mjs` 的 `node --test` 纳管：该文件随开放 PR #2868 进入主干；在此之前 `local-gate` 将其标注 `not-executed`，合入后自动纳入（本 track 禁改 `.github/**`）。
- P2（master 观察，越界不改）：store 持久化参数序列化（`run_record_store.cpp` 的 `paramSummaryToJson`，#2863 持有）不写 additive `pathReduced` 标志——重启后的记录经 `rerunDrifts` 无法把 basename 值标注为"路径缩减"。值本身已缩减，导出脱敏不受影响；修正归属 #2863 之后的 track。

## 写范围与只读约束

- 未触碰任何开放 PR 文件并集中的路径：`git diff --name-only origin/master -- .github` → 空；`run_record_store.{cpp}`、`cli_commands.cpp`、`docs/adr/0213-run-history-record.md`、`pi/product-runtime/**`、`vendor/pi/**`、`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`、`src/app/main_window_project.cpp` 均零改动。
- `tests/CMakeLists.txt` 仅追加注册行 + 为两个既有 run-history 对话框测试块补链 `run_history_aggregate_model.cpp` / `Sicnu::session_core`（本 track 新增符号的必要链接）。

## 设计决策

详见 `.planning/run-history-cross-project-and-bridge-sync-202612/DECISIONS.md`（D-1–D-21）：聚合只读边界（D-4/D-6）、列布局保持 delegate 不动（D-14）、聚合快照不轮询（D-15）、镜像 TU + 漂移守卫（D-17）、gate 的 not-executed 原则（D-19）等。

## 独立复核

三份审查（#1 Phase-0 基线审计；#2 对抗审查；#3 Standards/Spec 审查）记于 `REVIEW_LOG.md`。终态：**P0=0、P1=0**；P2×5 → fixed 4（docks 重复 connect、CSV 公式注入中性化、聚合部分读守卫、聚合导出携带项目归属）+ false-positive 1（prune 句柄泄漏，反证入 DECISIONS D-24）；P3×9 → fixed 6 + justified 3（逐条见 REVIEW_LOG）。

`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → **0**
