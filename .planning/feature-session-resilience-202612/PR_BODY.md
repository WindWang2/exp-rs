# PR 摘要 — feat(app): 工程自动保存、崩溃恢复与安全模式、最近工程与起始页、快捷键编辑器

> track `zcode/feature-session-resilience-202612` · worktree `../exp-rs-feature-session-resilience-202612` · base `07758c42c`
> 本文件是 PR body 的落盘源（runbook 第 8 步 `--body-file`）。

## 未完成工作包

（Phase 6–8 收尾时更新；空 = 全部完成）

## Mission 回顾

origin/master `07758c42c` 上四项能力均为 0 命中（autosave / crash+safe-mode / recent projects / shortcut editor，grep 证据见 BASELINE.md）。本 track 落地：

- **工程自动保存**：`AutosaveStore`（Qt-free，`sicnu.autosave/1` 提交标记、crash-or-valid 顺序、原子发布），sidecar `<name>.sicnu-autosave/`；偏好 `preferences/session/autosaveIntervalSec`（默认 120 s，30–600，0=关，会话页可改）；不触碰 writeProject 完整钩子（mission 权限不进副本、身份与脏标记写后恢复）；真实保存/干净退出清除。
- **崩溃恢复与安全模式**：异步信号安全的 `CrashRecord`（`sicnu.crash-record/1`：buildId/signal/crashedAtMs + 最近通知 ≤20 + 最近任务 ≤20，定长双缓冲 + open/write/close）；`session-live.json` 存活标记覆盖 SIGKILL/断电；启动检测 → `RecoveryDialog`（恢复 / 丢弃 / 查看诊断；源工程缺失仅提供另存为新工程）；崩溃记录进入诊断包（`crash-record.json` / `crash-record-last.json` 成员）；一次性安全模式（Settings 菜单请求 / `SICNU_SAFE_MODE=1` / `--safe-mode`：插件双系统禁用、Pi 后端经既有偏好 `agent/conversationBackend` 回退 Native（崩溃安全恢复）、远端源走既有离线门）。
- **最近工程与起始页**：`RecentProjects`（`sicnu.recent-projects/1`，≤20 滚动、pin 免淘汰、缺失读时标记）；工程 ▸ 最近工程菜单；`StartPageDialog`（新建 / 打开 / 最近 / 快速体检 → Data Doctor dock，纯信号选择器）；`preferences/session/reopenLastProject`。
- **快捷键编辑器**：`ShortcutEditorDialog`（列出/搜索/修改/冲突高亮/恢复默认），持久化 `preferences/shortcuts/<objectName>`，启动时一次应用；CommandRegistry 权威与 `test_shortcut_conflicts` 门不动。

## 设计

- Qt-free 核心 `Sicnu::session_core`（`src/app/session/`，notification_core 同款独立性规则）；对话框是薄适配层，仅 `SicnuUi::Tokens` 配色、dialog_utils 外壳。
- 行为决策：`docs/adr/0213-session-resilience.md`（D1–D6 + 拒绝项）；操作者契约：`docs/development/session-resilience.md`；UI 契约补 `docs/ui-architecture.md` §39。
- 安全模式对 `src/agent/**` 只读边界零修改——影响只经由既有偏好与进程级门生效。

## 验证（本地，无 CI）

| Completion gate | 命令 | 结果 |
| --- | --- | --- |
| A | `QT_QPA_PLATFORM=offscreen ctest -R test_autosave_store -j1` | 100% passed (6) |
| B | `ctest -R 'test_crash_record|test_recovery_dialog|test_safe_mode' -j1` | （Phase 5 后填写） |
| B 诊断包 | `rg -n 'crash-record' src/app/diagnostics_bundle.cpp` | ≥1 |
| C | `ctest -R 'test_recent_projects|test_start_page_dialog' -j1` | （Phase 5 后填写） |
| D | `ctest -R test_shortcut_editor -j1` | （Phase 5 后填写） |
| 回归 | `ctest -R 'test_workbench_full_shell_lifecycle|test_workspace_project' -j1` | （Phase 5 后填写） |
| 双语/令牌 | `python scripts/check_translation_freshness.py --repo-root .` + `ctest -R test_theme_selector_parity -j1` | （Phase 5 后填写） |

完整命令+退出码清单见 `.planning/feature-session-resilience-202612/EVIDENCE.md`。

## P0 (out of scope)

（无 / Phase 0–7 发现时更新）
