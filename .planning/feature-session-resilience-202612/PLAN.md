# PLAN — feature-session-resilience-202612

执行顺序按 GOAL Phase 0–8。本文件是实施级计划（类/文件/接线/测试矩阵）；决策依据见 DECISIONS.md，证据见 EVIDENCE.md。

## 新文件与目标（src/app/CMakeLists.txt）

- `qt_add_library(sicnu_session_core STATIC)`（新目标，别名 `Sicnu::session_core`；Qt Core-only，无 widget；贴 notification_core 先例）：
  - `session/autosave_store.{h,cpp}` — Qt-free，std::string/Json::Value。
  - `session/crash_record.{h,cpp}` — Qt-free；POSIX signal 路径 + `#ifdef _WIN32` SEH 路径。
  - `session/recent_projects.{h,cpp}` — Qt-free。
  - `session/safe_mode.{h,cpp}` — Qt-free（D-009）。
- `sicnu_geo_rs_shell` 追加（widget 层）：
  - `session/start_page_dialog.{h,cpp}`
  - `session/recovery_dialog.{h,cpp}`
  - `session/shortcut_editor_dialog.{h,cpp}`

## 工作包 A — 工程自动保存（Phase 1）

1. `AutosaveStore`（Qt-free）：
   - `sidecarDirFor(projectPath)` → `<dir>/<name>.sicnu-autosave/`。
   - `writeSidecar(projectPath, const std::string& projectFileBytes, summaryJson) → Result`：原子写（复用 `durable_file_write::writeBytesDurably`）`project.qgs` + `state.json`（`sicnu.autosave/1`：savedAtMs、sourceProjectPath、summary）。
   - `readSidecar(projectPath) → {ok | corrupted(reason) | missing}`：损坏/版本不符 → 不恢复、保留文件（默认 2）。
   - `clearSidecar(projectPath)`；损坏检测：schema 校验 + JSON parse fail → corrupted。
2. 窗口接线（main_window.cpp / main_window_project.cpp / main_window.h）：
   - `m_autosaveTimer`（QTimer），间隔 = `preferences/session/autosaveIntervalSec`（默认 120，0=off，clamp 30–600）；`isDirty() && fileName 非空` 才写；`DataProjectSerializer::canWrite` 预检失败 → 跳过 + NotificationStore warning；写入经 sidecar（`QgsProject::write(sidecarProjectPath)` 后 rename 进 sidecar 目录，避免 writeProject 递归）。
   - saveProject/saveProjectAsTo 成功 → clearSidecar；openProjectFrom 成功 → 重定向目标；干净退出（main.cpp exec 后）→ 若偏好关闭则不残留。
3. 偏好项：main_window_misc.cpp "会话"外挂页（D-005）：autosaveIntervalSec spin(0,30–600)。
4. `tests/test_autosave_store.cpp`：定时写入（模拟 tick）、原子性（写中断残留 temp 不损旧 sidecar）、干净退出清除、损坏 sidecar 不恢复（截断/错 schema/错版本）。注册轻量链 `Sicnu::session_core`。

## 工作包 B — 崩溃恢复与安全模式（Phase 2）

1. `CrashRecord`（Qt-free crash_record.{h,cpp}，D-010/D-011）：
   - `armSessionRecords(sessionDir, buildId)`：写 `session-live.json`（pid、startedAtMs、buildId）。
   - `markCleanExit(sessionDir)`：删 session-live + crash-record。
   - `detectAtStartup(sessionDir) → {Clean | Crashed(record) | Unclean}`：crash-record 存在 → Crashed；session-live 存在 → Unclean；否则 Clean。
   - 信号层：`installCrashSignalHandlers(payloadJson)`（SIGSEGV/SIGABRT/SIGFPE/SIGILL/SIGBUS + `#ifdef _WIN32` SetUnhandledExceptionFilter）；处理器仅 `write()` 预组缓冲（预序列化通知/任务前缀 + signal/crashedAtMs 尾）到 `crash-record.json`（≤1 s 预算，失败静默）。
   - `setLivePayload(notificationsJson, tasksJson)`（事件循环侧刷新预序列化缓冲，≤20 条/类）。
   - `crashRecordJson()` 读取接口（恢复对话框/诊断包共用）。
2. main.cpp 接线（仅启动序列）：arg  early 段安装信号处理器（GUI 模式限定；`--mcp`/tool-query headless 不装）；`detectAtStartup` → 有记录则窗口 show 后弹 `RecoveryDialog`；干净退出路径 `markCleanExit`。
3. `RecoveryDialog`（session/recovery_dialog.{h,cpp}）：三选一（D-016）；信号/时间/buildId 摘要 + sidecar 摘要；通知中心 append 一条恢复/安全模式记录。
4. 安全模式（safe_mode.{h,cpp}，D-004/D-009）：`SafeModeRequest` 标记文件（AppDataLocation/session/safe-mode-once.json）；`consumeRequest()`（读+删）、`engageFromEnv()`（SICNU_SAFE_MODE=1 或 `--safe-mode`）；生效面：offline::setEnabled(true)+applyGdalNetworkDeny()（复用 main.cpp:124 既有门）、main_window.cpp 插件加载块前置 safe-mode 短路（legacy PluginHost + exprs loadAllValidated 都跳过）、`agent/conversationBackend`→native（原值存标记、退出恢复、崩溃遗留下次启动恢复）。菜单动作"下次以安全模式重启"（main_window_menus.cpp）写标记 + 状态栏提示。
5. 崩溃记录进诊断包：diagnostics_bundle.cpp 加成员 `crash-record.json`（addMember 既有模式，读 AppDataLocation session/crash-record.json，缺失进 manifest.missing）。
6. 测试：`test_crash_record`（记录生成/读取/干净退出/损坏容错 + writeBytesDurably 原子性）、`test_recovery_dialog`（三选一各一条：恢复→openProjectFrom 副本路径、丢弃→sidecar 删除、查看诊断→只读展示）、`test_safe_mode`（标记消费一次性、插件加载短路旗标、偏好覆盖/恢复往返、离线门 engaged）。

## 工作包 C — 最近工程与起始页（Phase 3）

1. `RecentProjects`（Qt-free）：load/save `session/recent-projects.json`（`sicnu.recent-projects/1`）；`recordOpen(path)`（去重置顶 openedAtMs、cap 20、pin 不淘汰）；`entries()` + `existsPath()` 缺失标记（读取时探测）；pin/unpin。
2. main_window_project.cpp：openProjectFrom/saveProjectAsTo 成功 → recordOpen；main_window_menus.cpp：文件菜单"最近工程"子菜单（≤20，缺失项禁用+后缀"(缺失)"，pin 项置顶固定符）。
3. `StartPageDialog`（D-013）：新建（信号→窗口 newProject）/ 打开（→openProject）/ 最近（列表）/ 快速体检（→打开 DataDoctorDialog 入口）；偏好 `preferences/session/showStartPage`（默认 true）、`preferences/session/reopenLastProject`（默认 false，真时跳过起始页直接 openProjectFrom(last)）。
4. 测试：`test_recent_projects`（去重、cap 滚动、pin 保护、缺失标记、损坏 JSON 容错）、`test_start_page_dialog`（四入口信号各一条、最近列表渲染、缺失标记显示）。

## 工作包 D — 快捷键编辑器（Phase 4）

1. `ShortcutEditorDialog`：列出（QAction objectName + text + 序列；未命名 action 隐藏）、搜索（text/objectName/序列子串）、`QKeySequenceEdit` 修改、冲突检测（同序列多 action 红标 + 保存确认）、恢复默认（出厂快照）、持久化 `preferences/shortcuts/<objectName>`。
2. 应用点：main_window.cpp 构造末尾 `applyPersistedShortcuts(this)`（遍历窗口 QAction，读偏好覆盖）— 动作注册处（menus）之后的单一应用点（D-014）。
3. 菜单入口：Settings 菜单"快捷键编辑器…"（main_window_menus.cpp）。
4. `tests/test_shortcut_editor`：修改往返（设置→持久化→重读→apply→序列生效）、冲突检测（两 action 同序列 → conflict 列表非空）、恢复默认（出厂序列还原 + 键删除）、持久化注入安全（objectName 越界键被忽略）。

## 工作包 E — 文档与认证（Phase 5）

1. `docs/development/session-resilience.md`（新）：schema 表、目录布局、安全模式语义、恢复流程、测试矩阵。
2. `docs/ui-architecture.md`：新增 §39（会话韧性面板/对话框）+ 扩展规则补充（preferences/session/* 键）。
3. `docs/adr/0213-session-resilience.md`（D-001）。
4. CHANGELOG（若仓库有此文件则追加；无则不入——Phase 5 落盘前核实）。
5. 双语：`cmake --build --preset linux-dev --target sicnu_i18n_update` 再生 `sicnu_zh_CN.ts` + 补译；`scripts/check_translation_freshness.py` PASS。

## Phase 6–8

- 3 只读子代理（对抗 / Standards+Spec / 已用 #1 于 Phase 0 — Phase 6 用 #2/#3；#1 已完成 Phase 0 职责，Phase 6 若需第三只补位（预算内名额 ≤3 总计）。
- 修复 → 复测 → rebase → push → PR。

## 风险与护栏（来自 BASELINE RISKS）

- 自动保存不得走 writeProject 钩子（递归/身份）；sidecar 写经 durable_file_write。
- 信号处理器内只 write()（不 malloc/Qt/sqlite）；`std::_Exit` 路径的崩溃记录由处理器负责。
- 插件短路在窗口构造器内（writable main_window.cpp）。
- 全部新 JSON 读取防御损坏（D-003）。
- 新 tr() 串 → Phase 5 统一刷新 .ts（中途 ctest 不受影响，翻译门槛只在 Phase 5/8 验收）。
