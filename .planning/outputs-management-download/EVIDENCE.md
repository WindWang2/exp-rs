# EVIDENCE — outputs-management-download

All evidence is local-command based. No CI is used, triggered, or cited.

## Phase 0

### Commands & exits

| Command | Exit | Note |
| --- | --- | --- |
| `git fetch origin --prune` | 0 | origin/master = `c728cf9a8026…`（GOAL 基线一致，无新提交） |
| `git log --oneline c728cf9a..origin/master` | 0 | 空 |
| `gh auth status` | 0 | logged in (WindWang2) |
| `gh pr list --state open --limit 50 --json number,title,headRefName,files` | 0 | 12 PRs (#2241–#2253)；重叠核对见 BASELINE §2 / DECISIONS D-002 |
| `git worktree add ../exp-rs-outputs-management-download -b zcode/outputs-management-download origin/master` | 0 | HEAD c728cf9a80 |
| `git check-ignore -q .planning/outputs-management-download/GOAL.md` | 1 | 未被忽略（白名单生效）；`-v` 显示否定规则 `!.planning/outputs-management-download/*.md` |
| `cmake --preset dev-default -DCMAKE_BUILD_PARALLEL_LEVEL=2` | **1** | OpenCV 缺失（src/processing/CMakeLists.txt:12） |
| `cmake --preset dev-default -DCMAKE_BUILD_PARALLEL_LEVEL=2 -DOpenCV_DIR=/home/kevin/projects/rs-studio/main/.scratch/ui-build-deps/opencv/usr/lib/cmake/opencv5` | **0** | Generating done 37.9s（DECISIONS D-006） |
| gate#10 不可判定词检查 | 0 hits | 通过 |
| smoke `cmake --build build-dev --parallel 2 --target sicnu_task_center` | 0 | 工具链验证 |

### Build resource log

- Host: Linux, 16 cores; RSS via `ps`, load via `uptime`（可用，已记录于各 build 条目）。
- Generator: Unix Makefiles (preset default)；并行度以 `cmake --build --parallel 2` 执行（等价 Ninja -j2 约束；未使用 `-j$(nproc)`）。
- 构建期负载观测：sicnu_processing 全量构建结束时 load 6.20/16 cores（0.39×），无需降 -j1。

## Phase 1 (WP-A) — OutputCatalog + output_export

| Command | Exit | Note |
| --- | --- | --- |
| `cmake --build build-dev --parallel 2 --target test_output_catalog` | 0（数轮修复后） | 首轮 error：catch2 v2 include、getpid、optional 解引用、OutputOptions 命名——均已修 |
| `QT_QPA_PLATFORM=offscreen ctest -R test_output_catalog -j1` | **10/10 passed (100%)** | gate#1 ✅（execution 过滤、时间窗、state、分页 ≤200 + cursor、导出 manifest sha256、missing→PARTIAL、TOO_LARGE 先于写入、dest 冲突拒绝、非文件源→failed entry） |
| `cmake --build build-dev --parallel 2 --target sicnu_processing` | 0 | 新 framework 源并入主库（854 TUs 结束时 load 6.20，RSS 顶 2.2GB firefox 非构建进程） |

首次 commit：`e9ce7dcbc1`（.gitignore 白名单 + GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE）。Phase1 提交粒度见 DECISIONS D-015。

## Phase 2 (WP-B) — asset tools + MCP resources + bridge

| Command | Exit | Note |
| --- | --- | --- |
| `cmake --build build-dev --parallel 2 --target test_mcp_resources test_output_catalog` | 0 | 修复：output_export.h include 路径（src-rooted）、readOutputResource 成功路径漏置 ok=true（独立 g++ repro 定位） |
| `QT_QPA_PLATFORM=offscreen ctest -R test_mcp_resources -j1` | **5/5 passed** | URI 严格解析（engine jobId 拒绝）、分页 cap 100、blob + Qt QCryptographicHash 交叉校验、>8MiB manifest + readHint、-32602/-32001 |
| `node --test pi/test/resources_bridge.test.mjs` | **0（6/6 pass）** | 默认前缀含 asset、两桥接工具注册、resources/* 方法、无条件注册次序、blob 上限文案 |
| `node --test pi/test/surface_snapshot.test.mjs pi/test/no_drift.test.mjs pi/test/bridge_parity.test.mjs` | 0（14/14） | 相邻桥接契约未回归 |
| `cmake --build build-dev --parallel 2 --target test_asset_output_tools` | （进行中） | 全链 sicnu_agent 构建；gate#2 待其完成后执行 |

Phase 2 涉及文件：governance_tools.{h,cpp}（collector + 三工具 + zip 适配）、tool_taxonomy.cpp、agent_tool_host.cpp、mcp_resources.{h,cpp}（新）、mcp_server.{h,cpp}、pi/exp-rs-spatial.ts、pi/test/resources_bridge.test.mjs（新）、docs/agent/{asset-output-tools,mcp-resources}.md、tests/test_asset_output_tools.cpp、tests/test_mcp_resources.cpp、tests/CMakeLists.txt。

## Phase 3 (WP-C) — Dock ResultsPanel（已实现，gate 待统一构建）

- `widgets/results_panel_model.{h,cpp}`（新）：两级 QAbstractItemModel（run 组 → outputs），文本+状态筛选，action roles。
- `widgets/results_panel_widget.{h,cpp}`（新）：objectName `OutputsTab`；五动作（上图信号中继/打开文件夹/导出下载(工作线程+协作取消)/复制路径/丢弃——被引用禁用）；刷新事件驱动（toolCompleted/runIdle/assetAdded/assetChanged UniqueConnection，无轮询）。
- `agent_copilot_dock_widget.{h,cpp}`：内容重构为 QTabWidget（对话/产物），objectName 全部保留（test_agent_copilot_ui 的 findChild 兼容）；`OutputsTab` 页签挂载；`showResultOnMapRequested` 沿用既有信号；导出完成 → 会话内通知卡。
- `tests/test_results_panel.cpp`（新）+ CMake 注册。
- 已知约束：dock 仅一处 QScrollArea（测试第 363 行 findChild 单数语义）——面板用 QTreeView，未新增 scroll area。

## Phase 4 (WP-D) — CLI outputs（已实现，gate 待统一构建）

- `src/cli/outputs_commands.{h,cpp}`（新）：list/export/verify/purge；ADR 0177 退出码 + 四元组；export 预算拒绝先于写入；partial → exit 3 + manifest missing 条目；purge --temp 逐条事务 reap + failed[] 审计 + RetentionRecord 追加。
- `cli_commands.cpp`：仅 +1 include、+3 行 kCommands、+6 行分发分支（gate#5 ≤15 行约束预计满足——最终以 `git diff origin/master -- src/cli/cli_commands.cpp | grep -c '^+'` 记录）。
- `tests/cli_outputs_fixture.cpp`（新，CTest fixture）+ `tests/cli_outputs.py`（新，子进程 e2e：四命令 × 用法错/成功/部分成功）。

## Phase 5 (WP-E) — retention（已实现，gate 待统一构建）

- `output_retention.{h,cpp}`（新，Qt-free）：规则评估（committed 保护/引用保护/配额 oldest-first/孤立标记/temp→archived 转移）；dry-run 纯计划；评估器自身永不删除。
- `src/data/governance/retention_records.{h,cpp}`（新）：sicnu.retention-record/1；evaluatedAt epoch ms（JSON double 写、qint64 读，roundtrip 测试含 1764723456789）；append/tail 经 WorkspaceService 审计。
- `src/app/dialogs/preferences_dialog.{h,cpp}`：新增"Generated Outputs"页——三键 `preferences/outputs/defaultDownloadDir|retentionDays|quotaMB`（默认 7 天/配额 0）；页面文案明确"不自动删除"。**无启动自动清理**（gate#6 的 rg 断言在 Phase 6 复核）。
- `tests/test_output_retention.cpp`（新，轻量 Qt Core）+ `tests/test_preferences_outputs.cpp`（新）。

## Phase 6（进行中）

- docs：asset-output-tools.md、mcp-resources.md、cli/outputs.md、output-retention.md、ui-architecture.md 面板条目 ✅
- 待办：translations（新 tr() 串入 sicnu_zh_CN.ts，freshness gate）、surface_diff_snapshot.json 重生成、theme parity 复核、EVIDENCE 汇总。

## OUT_OF_SCOPE

- `resources/subscribe`（MCP 资源变更通知）：后续项（GOAL 默认 6 预列）。
- `pi/mcp_bridge.ts`：归 track 03（GOAL read-only 边界）；本次 resources 桥接以 exp-rs-spatial.ts 的 shell 自有工具实现，未改 mcp_bridge.ts。
- `prompts/*` 分支：归 track 02；未触碰。
- 治理库反向 task→assets 索引（SQL 化）：本次以 collector 快照 + 分页实现，索引化为后续优化项。
- 导出 zip 的密码/分卷能力：未要求，未实现。

## Phase 2–5 构建与修复日志（统一 gate 构建）

| 修复 | 根因 | 类别 |
| --- | --- | --- |
| dock TU "incomplete type ResultsPanelWidget" | 面板类定义在 `sicnu::agent` 而前向声明/引用写成 `sicnu::agent::widgets` → 统一为平面命名空间 | 编译 |
| retention_records.cpp QJsonArray incomplete | 缺 `<QJsonArray>` include | 编译 |
| tool_taxonomy.cpp "too many initializers (87)" | 固定尺寸 `std::array<Override, 87>` + 3 新行 → 90（实测行数 90 与声明一致） | 编译 |
| QVector::toStdVector（Qt6 QList 无此 API）×4 | governance_tools / cli / widget / mcp_server → 手写 (cbegin,cend) 构造 | 编译 |
| QFileInfo(QString)、AssetId::fromString(QString)、toWire().toStdString() | std::string↔QString 转换 ×5 | 编译 |
| QJsonValueConstRef::value 私有（Qt 6.9） | 测试 `.at(0).toObject().value(...)` | 编译 |
| QStringLiteral(kDirKey) 非字面量 | 测试改 QLatin1String | 编译 |
| **manifestPath 在 rename 后失效**（staged 路径） | `output_export.cpp` rename 成功后重指 `destDir/manifest.json` | 功能缺陷（同时影响 CLI verify） |
| **quota 误算 committed 字节** | `output_retention.cpp` liveBytes 只计非 committed/非 orphaned | 功能缺陷 |
| ResultsPanelModel 分组未按最近排序 | rebuild() 增加按组内最新 completedAtMs 的稳定排序（与 OutputCatalog 同契约） | 功能缺陷 |
| ctest -R 找不到新套件 | 三处注册缺 `TEST_PREFIX "<name>::"`（与 test_output_catalog 同教训） | 测试基建 |
| test_results_panel 枚举未限定 | `sicnu::agent::ResultsPanelModel::` 限定 | 测试 |
| manifest 解析测试 QFile 未 open | readAll 返回空 | 测试 |
| catalog.tools 是 QJsonArray（非 QMap） | 测试按 canonicalId 扫描数组 | 测试 |
| 配额/kept 断言算术 | 测试按身份检索而非索引；kept==3 | 测试 |

### Security self-fixes（修复前发现，独立 g++ repro 验证）

1. `exportFileNameFor` 接受 ".." 会写出 staging 目录 → 现拒 "."/".."/含分隔符（fallback `assetId + ".bin"`）。
2. `readOutputResource` 先整读文件再查 8MiB 上限 → 现 `file_size` 先行；超限走流式 sha256，从不整读。
3. export 的 dest 存在性预检与 rename 竞态 → rename 失败且 dest 已存在时 **fail closed**（拒绝合并他人目录）；不存在才走 copy 兜底。

### Gate 结果（本节实时更新）

| Gate | 结果 |
| --- | --- |
| ctest -R test_output_catalog -j1 | 10/10 (100%) |
| ctest -R test_mcp_resources -j1 | 5/5（合并跑 19/19 含 catalog+asset tools） |
| ctest -R test_asset_output_tools -j1 | 4/4（19/19 合并） |
| ctest -R test_results_panel -j1 | 2/2 (100%) |
| ctest -R test_output_retention -j1 | 7/7（43 assertions） |
| ctest -R test_preferences_outputs -j1 | 1/1 |
| node --test resources_bridge.test.mjs | 6/6 |
| node --test surface_snapshot/no_drift/bridge_parity | 14/14 |
| 翻译 freshness gate | PASS (44/44 填译，unfinished=0) |
| 其余（agent_copilot_ui / cli_outputs / theme parity / rg 组） | 构建中/待跑 |
