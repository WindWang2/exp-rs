# PR 摘要 — feat(app): 工程自动保存、崩溃恢复与安全模式、最近工程与起始页、快捷键编辑器

> track `zcode/feature-session-resilience-202612` · worktree `../exp-rs-feature-session-resilience-202612` · base `07758c42c`
> 本文件是 PR body 的落盘源（runbook 第 8 步 `--body-file`）。

## 未完成工作包

工作包：无。

Completion gate 5/6 受基线已有问题阻塞：gate 6 的 `test_theme_selector_parity` 缺少 `#rsRibbonQat` 精确选择器；gate 5 的既有 full-shell 回归受 `InspectorHost` 析构缺陷与字体/UI-scale 用例问题影响。本 track 未修改 `resources/styles*.qss` 或 `src/app/workbench/inspector_host.*`（均超出 GOAL 写范围）；证据见 EVIDENCE 的 OUT_OF_SCOPE-04/05。

## Mission 回顾

origin/master `07758c42c` 上四项能力均为 0 命中（autosave / crash+safe-mode / recent projects / shortcut editor，grep 证据见 BASELINE.md）。本 track 落地：

- **工程自动保存**：`AutosaveStore`（Qt-free，`sicnu.autosave/1` 提交标记、crash-or-valid 顺序、原子发布），sidecar `<name>.sicnu-autosave/`；偏好 `preferences/session/autosaveIntervalSec`（默认 120 s，30–600，0=关，会话页可改）；不触碰 writeProject 完整钩子（mission 权限不进副本、身份与脏标记写后恢复）；真实保存/干净退出清除。
- **崩溃恢复与安全模式**：异步信号安全的 `CrashRecord`（`sicnu.crash-record/1`：buildId/signal/crashedAtMs + 最近通知 ≤20 + 最近任务 ≤20，定长双缓冲 + open/write/close）；`session-live.json` 存活标记覆盖 SIGKILL/断电；启动检测 → `RecoveryDialog`（恢复 / 丢弃 / 查看诊断；源工程缺失仅提供另存为新工程）；崩溃记录进入诊断包（`crash-record.json` / `crash-record-last.json` 成员）；一次性安全模式（Settings 菜单请求 / `SICNU_SAFE_MODE=1` / `--safe-mode`：插件双系统禁用、Pi 后端经既有偏好 `agent/conversationBackend` 回退 Native（崩溃安全恢复）、远端源走既有离线门）。
- **最近工程与起始页**：`RecentProjects`（`sicnu.recent-projects/1`，≤20 滚动、pin 免淘汰、缺失读时标记）；工程 ▸ 最近工程菜单；`StartPageDialog`（新建 / 打开 / 最近 / 快速体检 → Data Doctor dock，纯信号选择器）；`preferences/session/reopenLastProject`。
- **快捷键编辑器**：`ShortcutEditorDialog`（列出/搜索/修改/冲突高亮/恢复默认），持久化 `preferences/shortcuts/<objectName>`，启动时一次应用；CommandRegistry 仍拥有 canonical 默认与声明期去重门，用户覆盖在运行时生效于门外，`test_shortcut_conflicts` 门不变。

## 设计

- Qt-free 核心 `Sicnu::session_core`（`src/app/session/`，notification_core 同款独立性规则）；对话框是薄适配层，仅 `SicnuUi::Tokens` 配色、dialog_utils 外壳。
- 行为决策：`docs/adr/0213-session-resilience.md`（D1–D7 + 拒绝项）；操作者契约：`docs/development/session-resilience.md`；UI 契约补 `docs/ui-architecture.md` §39。
- 安全模式对 `src/agent/**` 只读边界零修改——影响只经由既有偏好与进程级门生效。

## 验证（本地，无 CI）

| Completion gate | 命令 | 结果 |
| --- | --- | --- |
| A | `QT_QPA_PLATFORM=offscreen ctest -R test_autosave_store -j1` | 100% passed (6) |
| B | `ctest -R 'test_crash_record|test_recovery_dialog|test_safe_mode' -j1` | 100% passed (18) |
| B 诊断包 | `rg -n 'crash-record' src/app/diagnostics_bundle.cpp` | 3 处命中，exit 0 |
| C | `ctest -R 'test_recent_projects|test_start_page_dialog' -j1` | 100% passed (11) |
| D | `ctest -R test_shortcut_editor -j1` | 100% passed (5) |
| 审查修复接线 | `ctest -R test_session_window_wiring -j1` | 100% passed (4) |
| 合并契约套件 | `ctest -R 'test_autosave_store\|test_crash_record\|test_recovery_dialog\|test_safe_mode\|test_recent_projects\|test_start_page_dialog\|test_shortcut_editor\|test_session_window_wiring' -j1` | 100% passed (44) |
| 回归 | `ctest -R 'test_workbench_full_shell_lifecycle\|test_workspace_project' -j1` | 原正则无匹配；workspace 9/9，full-shell 10/14（3 项隔离重跑通过，1 项基线字体失败） |
| 双语/令牌 | `python scripts/check_translation_freshness.py --repo-root .` + `ctest -R test_theme_selector_parity -j1` | 翻译 PASS；parity 3/4，基线失败 1 |
| 未完成工作包 | PR_BODY.md 含“未完成工作包”节 | 存在；工作包无，基线 gate 阻塞已列明 |
| 审查台账 | `grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` | 0 |
| 不可判定词 | GOAL.md 五词 grep 计数 | 0 |

完整命令+退出码清单见 `.planning/feature-session-resilience-202612/EVIDENCE.md`。

## 已知基线问题（out of scope）

- `test_theme_selector_parity` 在 `origin/master` 上即失败：测试要求 `#rsRibbonQat`，两份 QSS 都只有 `#rsRibbonQatBrand` / `#rsRibbonQatSep`。本 track 的 QSS 与基线逐字一致，未越出写范围修改。
- Completion gate 5 的原命令使用目标名作 CTest 正则，但这两个既有目标注册的是用例名（无 `TEST_PREFIX`），因此原命令显示 `No tests were found`。本 PR 改用 `ctest -R 'Full shell:'` 与 `test_workspace_project_v3` 二进制运行同一组回归；既有失败/超时单独列明。
- 既有 `InspectorHost` 析构顺序缺陷（成员 QList 先于 QWidget 子对象销毁，destroyed 回调修改已析构列表）使部分 full-shell 用例出现堆损坏/SIGABRT/超时；本 track 的窗口接线夹具显式先删 sections 规避。独立基线对照：workspace 9/9；full-shell 单次 10/14，Save As/right workbenches/UI scale 逐用例重跑均通过；work-panels 的 `fontId >= 0` 失败在本 track 与基线完全相同。生产修复需改 `src/app/workbench/inspector_host.*`，超出写范围。

## P0 (out of scope)

- 基线 `test_theme_selector_parity` 失败：`origin/master` 的 QSS 缺少 `#rsRibbonQat` 精确选择器；修复需改 `resources/styles*.qss`，超出本 GOAL 写范围。详见 EVIDENCE 的 OUT_OF_SCOPE-04。
- 既有 `InspectorHost` 析构顺序缺陷导致部分 full-shell 回归堆损坏/超时；修复需改 `src/app/workbench/inspector_host.*`，超出本 GOAL 写范围。详见 OUT_OF_SCOPE-05。
