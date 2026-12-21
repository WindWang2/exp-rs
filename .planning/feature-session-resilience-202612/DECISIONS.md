# DECISIONS — feature-session-resilience-202612

 autonomy=full：所有"呈现选项/澄清"义务在此 discharged。每条 = 选项 + 采用的默认 + 理由。

## D-001 ADR 编号顺延
GOAL 默认写 `docs/adr/0212-session-resilience.md`；`ls docs/adr` 复核发现 `0212-result-lattice-shared-algebra.md` 已存在（撞号）。**采用 `docs/adr/0213-session-resilience.md`**（0213 空闲）。

## D-002 通知中心文件名漂移
GOAL 写范围列 `src/app/notification_center.cpp`（仅恢复/安全模式通知写入）；该文件不存在，实际为 Qt-free `src/app/notification_store.{h,cpp}`（`NotificationStore::append`，BASELINE §接口盘点）。**采用：不修改任何只读通知文件，从本 track 可写文件（main.cpp / main_window*.cpp / session 对话框）调用既有 `NotificationStore::instance().append(...)`**。语义与 GOAL 意图一致（通知写入），且改动面更小。

## D-003 swarm FINAL_REPORT 缺席
`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 不存在于 worktree 与主检出（GOAL Phase 0.4 指名要读）。**采用：以 GOAL "Current state" 表中已引用的该报告结论为约束（损坏 JSON 不得使启动崩溃），所有 JSON 解析失败路径返回"损坏"态而非异常**；现存 review 材料无启动期加载器专项发现可补。

## D-004 Pi 后端经既有偏好回退
安全模式须"Pi 后端回退 Native"，且只读约束禁止改 `src/agent/**`；Pi/Native 由 QSettings 键 `agent/conversationBackend`（默认 native）在 copilot dock 构造时决定（agent_copilot_dock_widget.cpp:289）。**采用：安全模式会话启动时读原值；若非 native 则把原值记入 safe-mode 标记文件并写 `native`，干净退出时恢复原值并删标记；若上个安全模式会话崩溃遗留标记，则下次启动（无论是否安全模式）先从标记恢复偏好再删标记**。选项对比：永久改偏好（丢失用户选择，弃）；进程内 QSettings 覆盖（Qt 无此机制，弃）。标记文件使恢复崩溃安全。

## D-005 偏好项经 registerExternalPage
`dialogs/preferences_dialog.cpp` 不在写范围，但自动保存间隔、"启动时重新打开上次工程"需要偏好 UI。`PreferencesDialog::registerExternalPage(title, QWidget*)` 是既有外挂页契约（preferences_dialog.h:25-32）。**采用：main_window_misc.cpp 构造"会话"页 QWidget 并注册（注册前先 unregister 旧缓存并删除，防测试重复构造窗口时累积）**。

## D-006 构建预设名
GOAL envelope 写 "development preset `build-dev`"；CMakePresets.json 实际 canonical Linux 预设为 `linux-dev`（goal-template.md:85 同名）。**采用 `linux-dev`**（`build-dev` 不存在）。

## D-007 Qt-free 核心库落位
新会话核心（autosave/crash/recent/safe-mode）按 `sicnu_notification_core` 先例建 **`qt_add_library(sicnu_session_core STATIC)`** + 别名 `Sicnu::session_core`，源码在 `src/app/session/`；零 GUI 依赖（Qt Core 允许，与 notification_store 的"Qt-free = 无 widget"口径一致；核心用 std::string/Json::Value 以贴齐 notification_store 先例）。三个对话框（start_page/recovery/shortcut_editor）为 widget，加入 `sicnu_geo_rs_shell`（产品与全壳测试同链）。测试直接链 `Sicnu::session_core`（轻量注册）或 shell（对话框测试）。

## D-008 main_window.h 头文件编辑
GOAL 写范围列 main_window.cpp 等四个 cpp；为 QgisDesktopWindow 增加自动保存定时器成员、最近工程/起始页槽等必须改 `main_window.h`。**采用：头文件编辑仅限可写 cpp 改动所必需的成员/槽声明**（历史各 track 同口径；write scope 的 cpp 文件作为改动锚点）。

## D-009 安全模式模块文件
写范围在 `src/app/session/` 列名 6 个新文件；安全模式判定/标记文件逻辑无列名归属，但 `src/app/session/` 整目录为本 track 新增领地。**采用：新增 `src/app/session/safe_mode.{h,cpp}`（Qt-free 纯判定 + 标记文件 I/O + 偏好覆盖/恢复），供 main.cpp 接线与 `test_safe_mode` 独立测试**。

## D-010 崩溃记录与会话存活文件位置
崩溃可能发生在无工程状态，崩溃记录/存活标记放**用户级 AppDataLocation**（`session/` 子目录：`crash-record.json`、`session-live.json`、`safe-mode-once.json`）；自动保存 sidecar 按默认 1 放工程目录（`<工程文件名>.sicnu-autosave/state.json`）。核心 API 接收目录参数（Qt-free，路径由 app 层解析），测试用临时目录。`session-live.json`（启动写、干净退出删）使 SIGKILL/断电（信号处理器不运行）也判"未干净退出"；信号捕获路径另写 `crash-record.json`（含 signal 字段），二者区分崩溃类型。

## D-011 崩溃记录的异步信号安全 + 富内容
选项：(a) 信号处理器只写最小记录（丢最近通知/任务）；(b) 事件循环定期把"最近通知 ≤20 + 最近任务 ≤20"预序列化进缓冲，信号处理器以 `snprintf + open/write`（POSIX 异步信号安全）输出"预序列化前缀 + 信号/时间尾"。(b) 满足 GOAL schema 全部字段且不碰 mutex/sqlite/Qt。**采用 (b)**；Windows 走 `SetUnhandledExceptionFilter`（#ifdef _WIN32，本地不可测记 not-executed）。通知数据源 `NotificationStore::instance().list()`、任务数据源 TaskCenter 查询，均在事件循环侧刷新。

## D-012 最近工程存储
schema `sicnu.recent-projects/1` 为 JSON 文件（AppDataLocation `session/recent-projects.json`），非 QSettings（GOAL 默认 1 已定 schema；数组结构便于固定/排序/上限滚动）。上限 20，去重按规范路径，`pin` 项不滚动淘汰，缺失文件标记（exists 探测在读取时进行，不持久化缺失态）。

## D-013 起始页形态
选项：(a) 模态对话框在窗口 show 后弹出；(b) 非模态居中对话框。**采用 (a) 模态 QDialog（StartPageDialog），仅在启动且偏好开启时（`preferences/session/showStartPage` 默认 true）弹出**；四入口：新建工程 / 打开工程（走既有 openProject 槽）/ 最近工程列表（RecentProjects）/ 快速体检（打开 DataDoctorDialog 的入口动作）。样例数据自动加载 singleShot（main.cpp:659-672）保持现状：起始页关闭前它已在运行，不冲突（不阻塞事件循环之外的路径）。"启动时重新打开上次工程"（`preferences/session/reopenLastProject` 默认 false）为真时跳过起始页直接 `openProjectFrom(last)`。

## D-014 快捷键编辑器范围
以 **QAction 全局清单**（主窗口 findChildren<QAction*> + objectName 过滤未命名项）为编辑主体，持久化键 `preferences/shortcuts/<objectName>`（GOAL 默认 1）。冲突检测 = 编辑器内同序列多动作警示（跨 registry 命令的既有 `test_shortcut_conflicts` 护栏不动）。CommandRegistry 命令快捷键本 track 不动（菜单 QAction 是唯一编辑面，避免双权威）。默认值恢复 = 移除持久化键 + action->setShortcut(记录的出厂序列)（编辑器打开时快照出厂序列）。

## D-015 自动保存触发面
定时器挂 QgisDesktopWindow（可写 main_window.cpp）：仅当 `QgsProject::instance()->isDirty()` 且 fileName 非空时写 sidecar；`saveProject`/`saveProjectAsTo` 成功路径（main_window_project.cpp 可写）与干净退出清除 sidecar；`openProjectFrom` 成功后刷新自动保存目标。sidecar 内容 = `sicnu.autosave/1`（savedAtMs、源工程路径、状态摘要），**不含工程 XML 本体**：把 `QgsProject::write(sidecarPath)` 写入 `.sicnu-autosave/project.qgs` 副本 + state.json 状态摘要。选项对比：仅状态摘要无工程副本（"恢复"无从恢复图层，弃）；writeProject 钩子（递归+身份风险，BASELINE RISK 1，弃）。`DataProjectSerializer::canWrite` 预检失败的工程跳过自动保存副本写（记 warning 通知）。

## D-016 恢复对话框语义
`RecoveryDialog` 三选一：**恢复** = 若源工程存在：openProjectFrom(源工程) 成功后读 sidecar 恢复自动保存副本（打开 `.sicnu-autosave/project.qgs` 副本替代）→ 恢复动作本身打开副本工程（用户再自行另存）；源工程不存在 → 仅提供"另存为新工程"（把副本存到用户选路径）。**丢弃** = 删 sidecar + 删崩溃标记。**查看诊断** = 只读展示 crash-record.json 内容（有界文本框）+ 显示诊断包说明（崩溃记录已自动进入 doctor bundle 成员）。"恢复只显示、不重放工作"对齐 pi-product-agent P3 先例。

## D-017 GOAL 中"缺文件"与命名漂移汇总
- `notification_center.cpp` → 不存在，见 D-002。
- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` → 不存在，见 D-003。
- 预设 `build-dev` → 实为 `linux-dev`，见 D-006。
- `docs/adr/0212-*` 被占 → `0213`，见 D-001。
- CTest 名 `test_workspace_project` → 实库为 `test_workspace_project_v3`（`ctest -R 'test_workspace_project'` 正则前缀命中 v3）。
- `test_safe_mode` 等七个新 CTest 名均无冲突（ls tests/ 复核 0 同名）。

## D-018 新 UI 串以英文为源语言
项目 UI 源串惯例为英文（`tr("&Project")` → `工程` 经 `sicnu_zh_CN.ts`）；双语门槛（freshness gate）依赖英文源 + zh 翻译。**采用：本 track 全部新增 `tr()` 串以英文为源**（初稿曾写中文源，Phase 3 中段批量转英文）。理由：保住未来 en locale 与既有惯例；中文译文 Phase 5 落 `.ts`。

## D-019 自动保存绝不走 writeProject 完整钩子
`onProjectWrite` 会嵌 mission 权限、在目标旁发 sidecar、可弹模态框；`QgsProject::write(path)` 写前置 mFile、成功后清脏标记。**采用：自动保存期间断开本窗口 writeProject 处理器，临时专用处理器只嵌 `DataProjectSerializer::write`（数据目录），写后恢复 mFile 与 dirty 标记**。mission 块不进副本——恢复后由工程自身 sidecar 重同步（诚实退化，ADR 0213 D2）。

## D-020 崩溃记录归档语义
恢复对话框展示过后，活动 `crash-record.json` → 归档名 `crash-record-last.json`（下次启动不再重弹，诊断包两个名字都收）；`markCleanExit` 只删活动对（session-live + crash-record），归档跨干净退出保留作取证。

## D-021 起始页 v1 无缩略图
GOAL 资源默认 4 给了"起始页缩略图 ≤ 256 px"预算；工程缩略图需要 QGIS 渲染机器进对话框（违背 thin-client law）。**采用 v1 无缩略图**（预算约束在无缩略图实现下自然满足）；快速体检入口 = 显示/置顶既有 DataDoctor dock。

## D-022 快捷键编辑器 population 与"恢复默认"
population = 宿主窗口 findChildren<QAction*> 中"有 objectName 且有快捷键"的动作（无名动作无持久化键可寻址）。**"恢复默认" = 本构建菜单定义的出厂序列**（对话框打开时快照生效序列；shell 在应用持久化覆盖前无法区分出厂/覆盖，以生效序列为默认语义记录于 ADR 0213 D6）。冲突检测只覆盖编辑器内 population；CommandRegistry 的 `test_shortcut_conflicts` 门不动。

## D-023 会话偏好页写穿语义
`registerExternalPage` 的页面被对话框消费式接管、无 OK 提交回调。**采用写穿（编辑即落 QSettings）**，与"自动保存 tick 实时读键"闭环；取消按钮不回滚是记录在案的偏差。

## D-024 快捷键"恢复默认"语义升级（评审 #2 F-02 修复）
原 D-014/D-022 的"编辑器打开时快照生效序列"被评审判定为语义失真：覆盖已生效时"恢复默认"成 no-op 且 OK 静默删键。**采用：窗口构造器在 applyPersistedShortcuts 之前快照真出厂序列（m_factoryShortcuts + factoryShortcut 访问器），编辑器经 qobject_cast<QgisDesktopWindow*> 读取；非 shell 父（测试）回退现值快照；null 父守卫（F-19）。** OK 时 portable==factory → 删键 + 活动作设出厂序列，UI 态与重启态一致。

## D-025 崩溃标记时序与处理器强化（评审 #2 F-01/F-06/F-11/F-12 修复）
armSession 先于 detectAtStartup 会覆写旧 marker 的 currentProjectPath → 恢复链断。**采用：main.cpp 改为先 detect 后 arm + armSession 读改写保留旧 currentProjectPath（纵深）。** 处理器：sigaltstack（64 KiB，F-06 前半）、SA_RESETHAND（处理中二段故障即死，消除阻塞信号活锁）、尾部仅 raise、errno 保存恢复（F-12）、安装即发布空合法 payload（F-11 尾逗号）。

## D-026 自动保存写路径加固（评审 #2 F-03/F-04 修复 + F-05/F-07）
writeAutosaveSidecar：invalidate 失败即中止本次 tick（防止 Ok marker 背书撕裂副本）；disconnect→write→restore 段由单点 RAII 守卫负责（异常路径也恢复 mFile/dirty/handler，且守卫是唯一恢复点防双重连接）；增加 isDirty 前置（守卫的 setDirty(true) 与入口态一致）。RecentProjects：去重改 canonical（weakly_canonical）、重开保留 pin。恢复对话框"另存为新工程"：目标存在时先 remove（对话框已确认覆盖）。
