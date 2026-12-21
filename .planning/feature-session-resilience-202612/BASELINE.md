# BASELINE — feature-session-resilience-202612

Captured: 2026-12-20 · worktree `../exp-rs-feature-session-resilience-202612` · branch `zcode/feature-session-resilience-202612` · HEAD = `07758c42c7` (Merge PR #2739).

## Phase 0.1 — origin state

- `git fetch origin --prune` → exit 0（删除了 19 个陈旧 devin/* 远端分支）。
- `git rev-parse origin/master` → `07758c42c74ca69b086eec7239b284142fd71fe4` — 与 GOAL 基线 SHA 一致。
- `git log --oneline 07758c42c..origin/master` → 空输出（0 个新提交）。基线即最新。

## Phase 0.2 — gh 登录态与开放 PR

- `gh auth status` 首次调用失败（keyring token invalid + `Get "https://api.github.com/": EOF`）；同一命令重试 1 次成功：账号 `WindWang2`，token scopes 含 `repo`/`workflow`。
- `gh pr list --repo WindWang2/exp-rs --state open --limit 50 --json number,title,headRefName` → `[]`（0 个开放 PR）→ 无文件级重叠，无需从写范围剔除，无 Mission ≥50% 覆盖风险。退出码 0。

## Phase 0.3 — review 材料可得性

- GOAL 第 4 步指名的 `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 在 worktree 与主检出中均不存在（`find … -name FINAL_REPORT.md -path '*swarm*'` → 空）。`review/` 现存材料：`COVERAGE_LEDGER.csv`、`DEDUPE.md`、`DEEP_REVIEW_R2.md`、`PROMPT_DEFECTS.md`、`GOAL_MATRIX.csv`、`findings/`、`issues/`、`r6/`、`SKILL_INVENTORY.md`。
- 处置（记 DECISIONS.md D-003）：报告缺席，其引用结论（"一个手改坏的 JSON 文件…就能让桌面应用启动即崩"）作为设计约束保留——所有本 track 的 JSON 读取必须防御损坏输入，绝不让损坏文件使启动路径抛出未捕获异常。

## Phase 0.4 — 启动序列（src/app/main.cpp，行号 @ 07758c42c）

| # | 步骤 | 位置 | 本 track 关系 |
| --- | --- | --- | --- |
| 1 | trace sink（SICNU_TRACE） | main.cpp:116 | — |
| 2 | qInstallMessageHandler | :117 | — |
| 3 | 离线门（SICNU_OFFLINE → offline::setEnabled + applyGdalNetworkDeny） | :124-129 | **安全模式复用此开关** |
| 4 | SSRF 私网阻断 | :138-146 | — |
| 5 | ensureGdalInit | :151 | — |
| 6 | installGeospatialInputIdentityResolver | :156 | — |
| 7 | argv 扫描（仅 --mcp/--export-tools/--list-tools） | :158-169 | 安全模式/崩溃标记接线点在此扩展 |
| 8-10 | HighDPI + QgsApplication（org "SICNU" / app "SICNU GEO RS"）+ initShellResources | :172-193 | QSettings 身份来源 |
| 11 | setPrefixPath + QgsApplication::init()（QSettings 重定向到 INI） | :198-199 | 偏好读取必须晚于此 |
| 12 | installUiTranslations | :203 | — |
| 13-15 | initQgis / 色带 / AlgorithmEngine / cartography / JobEngine fallback | :208-253 | — |
| 16 | 早退 #1：tool query | :256-275 | 崩溃标记须排除 headless 早退 |
| 17 | 早退 #2：MCP mode（含 WorkflowRunCoordinator::recoverAtStartup(false) :345） | :277-393 | 同上 |
| 18 | QgsGui::instance | :397 | — |
| 19 | log-to-file（QSettings logging/*） | :401-427 | — |
| 20-21 | 字体 + Fusion + styles.qss | :430-445 | — |
| 22 | WorkflowRunCoordinator::recoverAtStartup(false)（GUI 路径 workflow 级崩溃恢复先例） | :450 | 语义先例：恢复不重放 |
| 23 | **窗口构造**（构造器内：restorePanelState :190 → applyProductShellLayout :192 → 主题 :195-199 → **插件加载 :201-262**：legacy PluginHost trusted-native {processing_plugin, layer_tree_plugin} :213-215 + exprs bootstrap :273-302 `loadAllValidated()` :302） | :454-460 | **安全模式插件禁用门必须进 main_window.cpp 构造器** |
| 24 | SICNU_DUMP_CHROME 诊断分支 | :466-658 | — |
| 25 | 样例数据自动加载（500 ms singleShot） | :659-672 | 起始页/重开上次工程的共存点 |
| 26 | app->exec() 与关停序列（drain 90 s → _Exit 拒绝、TaskCenter/JobEngine shutdown、PluginRegistry::unloadAll :717、StacClient::drainDetachedRequests :722） | :674-725 | **干净退出标记清除点在 exec 返回后**；:377/:693 的 `std::_Exit` 路径绕过正常析构 |

**Pi 后端选择**：非启动期决策。`src/agent/agent_copilot_dock_widget.cpp:285-299`：QSettings 键 **`agent/conversationBackend`**（默认 `"native"`；`"pi"` = Pi agent）在 dock 构造时读取（:289），运行时于 createConversationRuntime（~:1497-1506）构建 Pi/Native。→ 安全模式只需在 dock 构造前覆盖该键（只读层不改，经既有偏好生效；见 DECISIONS.md D-004）。

## Phase 0.5 — 接口盘点

### 工程 I/O（main_window_project.cpp @ 07758c42c）

- `newProject()` :259；`openProject()` :426（对话框）；**`openProjectFrom(path)` :340**（无对话框可测入口，事务在 `openProjectSession`，workbench/project_session_boundary）；`saveProject()` :470（`QgsProject::instance()->write()` :477）；`saveProjectAs()` :581 → **`saveProjectAsTo(path)` :490**（`QgsProject::instance()->write(filePath)` :535，#1097：mFile 先于 I/O 设置；失败全量回滚 :560-578）。
- `refuseUnserializableProjectData()` :441（`DataProjectSerializer::canWrite` 预检；`QgsProject::writeProject` 无法中止保存 #1747）→ **自动保存必须走独立 sidecar 路径，不得复用 writeProject 钩子**（递归风险 + 身份变更风险）。
- 脏跟踪：main_window_connections.cpp:218-224 `QgsProject::isDirtyChanged` → `m_projectDirty`（main_window.h:768）。`checkUnsavedChanges()` 在 main_window_vector.cpp:118。
- readProject/writeProject 信号连接在 main_window_connections.cpp:213-216（**非写范围** — 本 track 的新连接一律从可写的 main_window.cpp / main_window_project.cpp 建立）。
- **原子写先例**：`src/app/durable_file_write.{h,cpp}` `writeBytesDurably()`（symlink 解析、QSaveFile + fd fsync + 原子 rename + 目录 fsync）→ sidecar 写入复用。

### 诊断包（diagnostics_bundle.{h,cpp}）

- 命名空间 `sicnu::app::bundle`，入口 `prepareSupportBundle(const BundleOptions&)`（h:123）；成员经局部 `addMember(name, rawBytes, redact)` lambda（cpp:554-565）→ `writeMember`（:125-142，push 进 `manifest.files`，失败进 `manifest.missing`）。现员示例：`env-doctor.json` :574、`faults.json` :600、`build.json` :608、`data-doctor-summary.json` :615、`receipts/pi-runtime.json` :625、`metrics/agent-run-metrics.json` :648、`logs/*.tail.log` :664。staging → `manifest.json` 最后写（:676-680）→ 可选 zip（writeAtomically）。**崩溃记录成员加为 `crash-record.json`**。
- 调用方：GUI `dialogs/notification_center_dialog.cpp:376`、CLI `src/cli/data_doctor_commands.cpp:344`。

### 通知中心

- **GOAL 写范围所指 `notification_center.cpp` 不存在**（记 DECISIONS.md D-002）。实际：Qt-free `src/app/notification_store.{h,cpp}`（`sicnu::app::NotificationStore`，schema `sicnu.notification/1`）：`instance()`、`append(source, severity, title, detail, createdAtMs=0)→id`（250 ms 合并窗、cap 1000）、`list(filter)`、severity 为自由字符串（在用值 "info"/"warning"/"error"）。面板 `dialogs/notification_center_dialog.{h,cpp}`（1 s 可见轮询）。dock 接线 main_window_docks.cpp:477-521（objectName `NotificationCenterDock`）。
- 恢复/安全模式通知 = 从可写文件调用 `NotificationStore::instance().append(...)`，不改只读文件。

### 快捷键与 QSettings

- QAction 内联注册于 main_window_menus.cpp（~20 处 addAction/setShortcut，例：Undo :189、Cut :208、Ctrl+A :218、Ctrl+. :259、Ctrl+Shift+V :262）。**无任何快捷键持久化**。CommandRegistry（workbench/command_registry.cpp:99 存 QKeySequence 并按键匹配）为命令面；菜单 QAction 与 registry 命令是两个种群 — 编辑器以 QAction 全局清单为主体（findChildren<QAction*>），`test_shortcut_conflicts` 已护重复。
- QSettings：默认构造 everywhere；org/app = SICNU / SICNU GEO RS；INI 存储；键惯例斜杠路径（`preferences/theme`、`mainwindow/state`、`agent/conversationBackend`）。
- **新偏好键落点**：`PreferencesDialog::registerExternalPage(title, QWidget*)`（preferences_dialog.h:25-32，"ExpRS Developer Platform 3.0 plugin pages"）— 从可写的 main_window_misc.cpp 挂"会话"外挂页，**不改只读的 preferences_dialog.cpp**（DECISIONS.md D-005）。ui-architecture.md 扩展规则 #6（键的应用紧邻既有键）由外挂页 + main_window.cpp 启动消费满足。

### 偏好键读写方式

读 `QSettings().value("preferences/<key>", default)`（preferences_dialog.cpp:469-481；main_window.cpp:195-199）；写 `saveSettings` :488-500 或直接 setValue。

### 测试基础设施

- Catch2（`tests/sicnu_test_main.cpp` CATCH_CONFIG_RUNNER；或 `Catch2::Catch2WithMain`）；离屏 `QT_QPA_PLATFORM=offscreen`。
- 注册：`add_executable`/`qt_add_executable` + `target_link_libraries` + `target_include_directories(src, ${CMAKE_BINARY_DIR})` + `sicnu_discover_tests(NAME [TEST_PREFIX "NAME::"])`（tests/CMakeLists.txt:103 函数、:209 `sicnu_add_test`、轻量示例 test_notification_store :1742-1753、test_theme_selector_parity :1735-1956）。
- `test_workbench_full_shell_lifecycle`：链接真壳 `sicnu_geo_rs_shell`，经无对话框入口 `openProjectFrom`/`saveProjectAsTo` 驱动真窗口（注册块 :16793-16819）。`test_workspace_project_v3` :9946-9960。
- **CTest 目标名**：GOAL 要求 `test_autosave_store` 等 7 个 — 与现库共存（`test_workspace_project` 名不存在，实为 `test_workspace_project_v3`；Completion gate 第 5 条的正则 `test_workbench_full_shell_lifecycle|test_workspace_project` 前者精确命中、后者前缀命中 `-R` 正则可匹配 test_workspace_project_v3）。

### 翻译

- 唯一 TS：`resources/translations/sicnu_zh_CN.ts`；`add_custom_target(sicnu_i18n_update)`（root CMakeLists.txt:1113-1119）跑 lupdate（含 src/app）。
- `scripts/check_translation_freshness.py`：按 CMake 目标同款 lupdate 命令重生到临时文件，逐消息身份多重集比对；**PASS 要求 tracked .ts 的 unfinished 数 ≤ 容差(0) 且重生集合 ⊆ tracked 集合** → 新 tr() 串必须刷新 .ts（Phase 5 收口；`cmake --build --preset linux-dev --target sicnu_i18n_update` 可再生）。
- 标记惯例：`tr()`（+ QT_TRANSLATE_NOOP 仅 application_language.cpp 目录种子）。

### 设计令牌

`SicnuUi::Tokens`（design_tokens.h）：Light/Dark 色板、`statusOk/statusWarn/statusError(bool dark)`、`spacing(0..5)`、`kIcon*`、`kFont*`、`kRadius`、`themeIsDark(widget)`。用法示例 dialogs/data_doctor_dialog.cpp:57-62。**对话框/面板禁止本地 QColor 字面量**（test_theme_selector_parity 护栏）。

### ADR 编号

最高 **0212**（`0212-result-lattice-shared-algebra.md` 已存在）→ 本 track ADR = **`docs/adr/0213-session-resilience.md`**（0213 空闲，DECISIONS.md D-001）。

### 无既有会话恢复

无 reopen-last-project、无最近工程、无快捷键持久化、无 autosave、无崩溃记录、无 safe mode（12 组 grep 全 0 命中于 src/app；src/ 其余命中均为 vendored QGIS 无关码）。`src/ui/qgisapp.ui` 的 `mRecentProjectsMenu` 为未使用 decoy。

### 构建资源事实

- presets：`linux-dev`（canonical Linux dev，Debug -g1，ENABLE_TESTS=ON，.build/linux-dev）/ `win-dev` / `dev-default`（别名）/ ci-fast / ci-full / sanitizer-debug / release-package。buildPreset `jobs: 2`（**GOAL 所写 `build-dev` 预设名不存在** — 用 `linux-dev`，DECISIONS.md D-006）。
- `scripts/build.sh`：默认 -j1、硬帽 -j2、拒绝 -j3+、ctest 恒 -j1 + offscreen + 日志 tee。
- Linux 宿主：RSS 用 `ps`、负载用 `uptime` 均可测 → Build resources 触发条件可执行。
