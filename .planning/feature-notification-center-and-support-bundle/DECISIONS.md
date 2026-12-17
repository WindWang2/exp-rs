# DECISIONS — feature-notification-center-and-support-bundle

未无人值守模式：所有"本应询问用户"的分叉在此记录（GOAL overrides AGENTS.md §3.1）。

| # | 阶段 | 分叉 | 选项 | 采用默认 | 依据 |
| --- | --- | --- | --- | --- | --- |
| D-001 | P0 | 构建预设名 | GOAL 写 `build-dev`；CMakePresets.json 实际为 `linux-dev`（`build-dev` 不存在） | 用 `linux-dev`（Linux 开发预设即它，AGENTS.md §2 同） | 预设文件 `displayName: "Linux Developer Debug"`；`dev-default` 仅为兼容别名 |
| D-002 | P0 | 开放 PR 重叠 | GraphQL 超时 ×1 后重试成功 | `gh pr list --state open` → `[]`（0 个开放 PR）；无需从写范围剔除文件；无 PR 覆盖 Mission | runbook Phase 0.3 |
| D-003 | P0 | review 轨迹读取 | `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 不存在（review/ 仅 findings/operators.md、findings/pi.md 等非 UI 文件） | 记 UNDETERMINED；替代动作：通读 `docs/ui-architecture.md` §2/§4/§5/§35/§36（面板所有权、thin-client 法、既有 track-02 面板模式）作为 UI 缺陷规避依据 | GOAL Phase 0.4 要求读的文件缺失，按 Phase 0.2 的 UNDETERMINED 约定处理 |
| D-004 | P0 | master 漂移 | 239ce0303..origin/master(9af771a925) 60 个新提交 | `git diff --stat <range> -- <写范围文件>` 为空 → 全部 60 提交均不触碰本 track 写范围；无重叠风险 | runbook Phase 0.1 |
| D-005 | P0 | 治理 DB 落点 | GOAL 写 `src/data/governance/workspace_service.h`（已核实存在） | 通知表挂在治理 DB 打开路径上，模式照既有治理表 | GOAL autonomy default 1 |
| D-006 | P1 | Task Center 失败接线点 | GOAL 未给文件 | 待 Phase 0 盘点（子代理 #1）确定：优先 main_window_connections 的 TaskCenter 失败信号槽 | GOAL WP-A"四类来源接入" |
| D-007 | P1 | 面板控件选型 | QTreeWidget vs QTableView+model | 待 Phase 1 定；倾向 QTreeWidget（与既有 dock 列表一致、无自定义 model 成本） | YAGNI |
| D-008 | P0 | 治理 DB 落库方式 | (a) 改 governance_store 加表（CMake/源不在写范围）；(b) **第二 SQLite 连接打开同一治理 DB 文件，自建 `sicnu_notification` 表** | (b)：WAL+busy_timeout 下多连接安全；`CREATE TABLE IF NOT EXISTS` 不触碰 `gov_meta.schema_version`；零 governance 源码改动 | 写范围 + 治理 DB 语义保持 |
| D-009 | P0 | Task Center 失败接入点 | `main_window_connections.cpp` 不在写范围 | `NotificationCenterDialog` 构造内直接 `connect(&TaskCenter::instance(), &taskUpdated, …)`（dock 常驻、隐藏不销毁；queued 连接防跨线程） | 写范围 |
| D-010 | P0 | dock 成员变量 | `main_window.h` 不在写范围，无法加 `m_notificationCenterDock` | dock 以局部创建 + `this` 父化 + `findChild`（objectName `NotificationCenterDock`）可达；toggleViewAction 直接加入窗口菜单 | 写范围；Qt 父子所有权保证生命周期 |
| D-011 | P0 | CLI 如何链接 Qt-free 核心 | `src/cli/CMakeLists.txt` 不在写范围 | 新静态库 `sicnu_notification_core`（notification_store + diagnostics_bundle）定义于 src/app/CMakeLists.txt，由 CLI 已链接的 `sicnu_qgis_display` PUBLIC 链接 → GUI/CLI 双向可达，CLI CMake 零改动 | 写范围 + 既有链接拓扑（BASELINE §10） |
| D-012 | P0 | retention sink 声明位置 | `output_retention.h` 不在写范围 | setter 定义在 `output_retention.cpp`（写范围），声明放 `notification_store.h`（`sicnu::outputs` 命名空间）；GUI dock 装配处注册。CLI 进程不注册 → CLI dry-run 不产通知（如实在 PR_BODY 注明；`outputs_commands.cpp` 接入交后续 track，记 OUT_OF_SCOPE） | 写范围 + YAGNI |
| D-013 | P0 | spatial 工具 CMake 落点 | GOAL 写 `src/agent/spatial_tools/CMakeLists.txt`——该文件不存在 | 实际编辑点 `src/agent/CMakeLists.txt`（agent 库直列文件，:183-218）；同一库目标的等价编辑点 | BASELINE §8 |
| D-014 | P0 | 部分成功退出码 | ADR 0211 无"partial success"专码 | zip 生成但有 missing[] → exit 2（VALIDATION_FAILURE，与 env-doctor 降级语义一致）；`doctor bundle` 契约注释按此写 | GOAL default 2 + env-doctor 先例 |
| D-015 | P0 | receipt 收集事实修正 | GOAL 称 `sicnu.pi-receipt/1` 与"Node receipt"；实际为 `pi-runtime.json`/`pi-product.json`/`python-runtime.json`（无 node） | 按实际文件名收集三份 + node 槽位记 missing[]；BASELINE §5 已记偏差 | 证据优先于 GOAL 转述 |
| D-016 | P1 | zip 写入方式 | GOAL 称"zip 复用 `output_export`"——盘点证实 `output_export` **无 zip 能力**（Qt-free 目录+manifest）；在库唯一 zip 写法 `QgsZipUtils` 是 Qt 绑定，CLI 无 qgis include 路径（`src/cli/CMakeLists.txt` 不在写范围，无法补） | DiagnosticsBundle 核心内置 ~120 行 **STORE 法 zip 写入器**（零新依赖；条目=暂存字节，任何 unzip/Python zipfile 可读；GUI/CLI/测试共用同一实现；temp+rename 原子发布照 `zipExportedDirectory` 范式）。复用的是 `output_export::sha256HexFile`（成员摘要） | 证据优先于 GOAL 前提；不新增依赖（default 7） |
| D-017 | P2 | Data Doctor 摘要入包路径 | `data_doctor_dialog.cpp` 写范围仅限"告警写入调用"；批量报告不落盘 | bundle 的 doctor provider 缺省为空 → `missing[]`（诚实降级）；面板注册 provider 留给后续 track | 写范围 + GOAL default 2 |
| D-018 | P2 | 来源不可用占位 | GOAL default 2 要求不可用来源显示"来源不可用" | 四类来源接口全部存在 → 无不可用来源 → 不实现占位（YAGNI）；retention 的 CLI 进程不产通知已单列 D-012 | 接口盘点（BASELINE §2） |
| D-019 | P2 | 工具注册点 | `src/agent/spatial_tools/spatial_tool.cpp` 不在 GOAL 写范围，但 `SpatialToolRegistry::registerBuiltinTools()` 是唯一注册入口 | +3 行（include + make_shared 注册）；D-013 同类必要偏差 | 唯一接缝，无可替代点 |
| D-020 | P1 | `docs/headless/README.md` 命令表 | 不在写范围；但 `doctor` 进入 `isCliCommand()` 后 `test_cli_command_surface`（文档=实现契约测试）会以 undocumented={doctor} 失败 | 表中补 `doctor` 一行（契约测试所迫，R3-1） | 契约一致性 gate 优先于范围字面；该测试即权威 |
| D-021 | P2 | 诊断包收集线程模型 | R2-10：正则+8MiB 尾读在 GUI 线程会冻结 UI | `QtConcurrent::run` + QFutureWatcher 回 GUI 线程；`Qt6::Concurrent` 加入 sicnu_geo_rs_shell PRIVATE 链接（src/app/CMakeLists.txt 在写范围） | 既有"重活不进 GUI 线程"惯例 |

（后续按阶段追加。）
