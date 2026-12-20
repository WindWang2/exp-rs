# PLAN — feature-run-history-center-202612

Track: `zcode/feature-run-history-center-202612` · worktree `../exp-rs-feature-run-history-center-202612` · baseline `origin/master@07758c42c`.

## Execution order

| Phase | WP | Deliverables | Verification |
| --- | --- | --- | --- |
| 0 | — | GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE 落盘 + 首次 commit | `git check-ignore` exit 1（plain） |
| 1 | A | `src/processing/framework/run_record.{h,cpp}`（Qt-free `sicnu.run-record/1`）、`run_record_store.{h,cpp}`（治理 DB、10,000 上限滚动、固定豁免）、四来源面终态钩子（`tool_call_dispatcher.cpp` 终态处 + `task_center.cpp` ≤30 行通知钩子） | `ctest -R 'test_run_record|test_run_record_store' -j1` 100% |
| 2 | B | `src/app/run_history/{model,delegate}.{h,cpp}`、`src/app/dialogs/run_history_dialog.{h,cpp}`（搜索/四筛选/详情/固定/产物链接）、`main_window_docks.cpp` 注册 `RunHistoryDock` | `ctest -R test_run_history_dialog -j1` 100%；`rg 'RunHistoryDock' main_window_docks.cpp` ≥1 |
| 3 | C | 重跑（参数复用 + schema 漂移提示，经 Task Center 既有路径）、`src/cli/history_commands.{h,cpp}` + `cli_commands.cpp` history 分发（≤15 行新增） | `ctest -R 'test_run_rerun|cli_history' -j1` 100% |
| 4 | D | `src/agent/runtime/conversation_checkpoint_store.{h,cpp}` 新增 list/fork/export；`src/agent/widgets/conversation_list_widget.{h,cpp}`；copilot dock 会话入口/分支/导出动作 | `ctest -R 'test_conversation_list|test_conversation_fork_export' -j1` 100% |
| 5 | — | 回归（dispatcher/committer/copilot_ui）、双语 `.ts`、`docs/cli/history.md`、ADR 0213、`docs/ui-architecture.md`、`conversation-recovery.md` 分支/导出一节、CHANGELOG | freshness PASS；`test_theme_selector_parity`；回归 ctest 全绿 |
| 6 | — | 子代理 #2 对抗审查 + #3 规范审查（+#1 已在 Phase 0 完成） | REVIEW_LOG.md 三份记录 |
| 7 | — | P0/P1=0；P2 修复 + 回归测试；P3 justified | 同上 |
| 8 | — | rebase、存在性断言、push、PR | PR URL |

## Key design seams

- **运行记录 = Qt-free 深 seam**（`codebase-design`）：`RunRecord`/`RunRecordStore` 不 include Qt GUI；面板/CLI 只做薄适配。
- **终态钩子单点**：Tool Call Dispatcher 的终态完成回调是四个来源面的共同咽喉（MCP/Pi 经 dispatcher；GUI 经 TaskCenter 由 dispatcher watch；CLI 直连 TaskCenter 的路径在 dispatcher 终态处同样覆盖——以 #1 审计结论为准，BASELINE.md 记录钩子位置表）。
- **重跑不新建执行路径**：`TaskCenter::enqueueTask(algorithmId, params)` 原样复用；审批门照常生效。
- **时间戳毫秒往返**：epoch ms 存储；JSON 以 double 写入、读回 qint64（防 toInt 归零，先例 #51）。
- **导出脱敏**：Markdown/JSON 同源 `sicnu.conversation-export/1`；凭据沿用 checkpoint 既有 scrub 语义；导出内容不含本机绝对路径。
