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

## Phase 6 — 测试 + 文档 + 认证（完成）

- docs：asset-output-tools.md、mcp-resources.md、cli/outputs.md、output-retention.md、ui-architecture.md 面板条目 ✅
- translations：44 条新 tr() 串入 sicnu_zh_CN.ts（PreferencesDialog 14 / AgentCopilotDockWidget 3 / ResultsPanelModel 7 / ResultsPanelWidget 20）；freshness gate PASS（见下方 gate 表）
- surface_diff_snapshot.json 重生成：376 工具（资产域 3→6 族）；ctest test_surface_snapshot 7/7、node no_drift/surface/parity 14/14 复核通过
- theme parity：ctest test_theme_selector_parity 4/4（未新增颜色/令牌）
- 实现提交 `5fdae98c7a`（WP-A..E 全量）+ 规划基线 `e9ce7dcbc1`；rebase origin/master 干净（up to date）

## Phase 7 — 交叉复核（3 只读子代理）

| Review | 形态 | 结论 | 产出 |
| --- | --- | --- | --- |
| #1 基线审计 | Phase 0（见 BASELINE.md §5） | 记录型，无代码发现 | D-001 |
| #2 对抗性审查 | 只读子代理（路径穿越/符号链接/审批绕过/discard 血缘/异步裸指针/URI 注入/blob 上限/脱敏/并发竞态 + 既有 data_manager/qgsziputils 旁证） | 3×P1、11×P2、7×P3；核心 seam 无注入/审批绕过确认 | REVIEW_LOG.md S2-* |
| #3 标准/规范审查 | 只读子代理（AGENTS.md 四准则、workspace_containment、MCP 形状逐字段、ADR 0177、ui-architecture §9、完成门禁逐条复跑） | PASS with conditions：1×P1（流程）、1×P2、4×P3；全部门禁命令原样复跑通过 | REVIEW_LOG.md S3-* |

P0/P1 open = 0；P2/P3 全部 fixed or justified（处置：D-016…D-020）。

## Phase 8 — 修复（全部 gates 复跑）

| 修复 | 根因 | 类别 |
| --- | --- | --- |
| 重叠拒绝下沉 output_export 核心（weakly-canonical 双向 + 悬空符号链接拒绝 + 拒绝关闭），CLI/工具两面继承 | S2-P1-1 / S3-P2-1：pathWithin 词法折叠 `link/..` | 功能缺陷（P1） |
| resources/read：非普通文件先行拒绝、读上限 cap+1、resources/* 三分支 try/catch | S2-P1-2：FIFO 挂起 + 未捕获异常 → std::terminate | 功能缺陷（P1） |
| purge --temp 接线 evaluateRetention（偏好规则、血缘盖章、--temp 作用域、真实 dry-run 计划）；output_retention.cpp 入 sicnu_processing | S2-P1-3：保留策略无生产调用方 | 功能缺陷（P1） |
| 导出 rename 失败兜底移除（重试一次 + fail closed） | S2-P2-4：copy 兜底可留半填充目的地 | 功能缺陷 |
| discard两面 fileDeleted/warning；孤儿豁免取消 | S2-P2-5/6：reap 诊断被丢弃、孤儿豁免破坏整体拒绝 | 功能缺陷 |
| Dock TooLarge 警告分支（不再伪装成功通知） | S2-P2-7 | 功能缺陷 |
| zip 临时文件 + 成功后替换 | S2-P2-8：先删后压破坏旧交付物 | 功能缺陷 |
| verify 类型守卫 + CLI try/catch + QFile open | S2-P2-10：不可信 manifest → LogicError 崩溃 | 功能缺陷 |
| parseManifestJson 全字段类型守卫；verifyExportedTree 裸文件名纪律 | S2-P2-10 / S2-P3-14 | 功能缺陷 |
| scheduleRefresh 250ms 合并 + 移除死字段 m_refreshGeneration | S2-P2-13 / S2-P3-19 | 性能/契约 |
| 游标 INT_MAX clamp；zip 失败保留 envelope（zipFailed）；list_outputs truncated 披露；entry.bytes 重述自暂存副本；discard 输出对象化（assetId/fileDeleted） | S2-P3-15/16/17/20 | 加固 |
| 新增测试：符号链接目标走私、悬空符号链接拒绝关闭、类型不匹配 manifest、manifest 文件名穿越、FIFO 拒绝、孤儿+被引用整体拒绝、BARE taskReference 归一化、e2e 重叠拒绝/坏 manifest/purge 计划形态 | 修复的回归锚 | 测试 |
| 翻译 +1（面板"目录条目已移除…"） | 新 tr() 串 | i18n |

justified（不修，理由记录）：S2-P2-11（discard MCP 面仅 confirm 门——GOAL 原文指定 + 本机 stdio + 仅治理资产；D-018）、S2-P2-12（跨进程租约——单写者约束文档化；D-019）、S2-P3-21（manifest 绝对路径为设计内）、S3-P3-4（错误码切分与 GOAL 默认 2 一致）。

### Phase 8 后 gate 复跑（全部通过）

| Gate | 结果 |
| --- | --- |
| ctest -R test_output_catalog -j1 | **14/14**（+4 新用例） |
| ctest -R test_mcp_resources -j1 | **6/6**（+1 FIFO 用例） |
| ctest -R test_asset_output_tools -j1 | **6/6**（+2 新用例） |
| ctest -R test_results_panel -j1 | 2/2 |
| ctest -R test_output_retention -j1 | 7/7 |
| ctest -R test_preferences_outputs -j1 | 1/1 |
| ctest -R test_agent_copilot_ui -j1 | 18/18 |
| ctest -R test_theme_selector_parity -j1 | 4/4 |
| ctest -R cli_outputs -j1 | 2/2（"all checks passed"，+9 新断言） |
| ctest -R test_surface_snapshot 等 -j1（合计 39 用例含 parity/prefs/panel） | 100% passed |
| node resources_bridge 6/6 + surface/no_drift/parity 14/14 | pass |
| 翻译 freshness gate | PASS（unfinished=0，new=0） |
| surface 快照重生成 | 376 工具，零 diff（输出 schema 不入快照） |

## Phase 9 — runbook

| 步骤 | 结果 |
| --- | --- |
| fetch + rebase origin/master | "当前分支 zcode/outputs-management-download 是最新的"（无需冲突处理） |
| 存在性断言 1（`.agents/skills/*/SKILL.md` 引用存在性） | 无 MISSING 输出，exit 0 ✅ |
| 存在性断言 2（`docs/agents/*.md` / `review/*` / `.planning/*/[A-Z_]+.md` 引用存在性） | 无 MISSING 输出，exit 0 ✅ |
| push | `git push -u origin zcode/outputs-management-download` → exit 0，new branch（无 hook/BLOCKED，无需重试，未 force-push） |
| PR | `gh pr create --base master --head zcode/outputs-management-download …` → exit 0 → **PR #2255**（https://github.com/WindWang2/exp-rs/pull/2255）；按 runbook **不合并**、不等待 checks，报告 URL 后停止 |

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

### Gate 结果（最终，GOAL 完成门禁逐条）

| Gate（GOAL 编号） | 命令 | 结果 | 状态 |
| --- | --- | --- | --- |
| #1 | `ctest -R test_output_catalog -j1`（QT_QPA_PLATFORM=offscreen, build-dev） | 10/10 (100%) | ✅ |
| #2 | `ctest -R test_asset_output_tools -j1`；`rg -n 'asset:list_outputs\|asset:export\|asset:discard' src/agent/harness/tool_taxonomy.cpp src/agent/runtime/agent_tool_host.cpp`；`rg -n 'asset' pi/exp-rs-spatial.ts`（默认前缀行） | 4/4；6 hits；L127 `…mission,asset` | ✅ |
| #3 | `ctest -R test_mcp_resources -j1`；`node --test pi/test/resources_bridge.test.mjs`；`rg -n 'resources/list\|resources/read\|resources/templates/list' src/agent/mcp_server.cpp` | 5/5；tests 6 pass 6 fail 0；5 hits | ✅ |
| #4 | `ctest -R test_results_panel -j1`；`rg -n 'OutputsTab' src/agent/agent_copilot_dock_widget.cpp`；`ctest -R test_agent_copilot_ui -j1` | 2/2；`agent_copilot_dock_widget.cpp:141`；18/18 | ✅ |
| #5 | `ctest -R cli_outputs -j1`（fixture setup + python e2e）；`git diff origin/master -- src/cli/cli_commands.cpp \| grep -c '^+'` | 2/2（"all checks passed"）；13 ≤ 15 | ✅ |
| #6 | `ctest -R 'test_output_retention\|test_preferences_outputs' -j1`；`rg -n -i 'retention' src/app/main.cpp src/app/main_window.cpp` | 8/8（7+1）；0 hits | ✅ |
| #7 | `python3 scripts/check_translation_freshness.py --repo-root .`；`ctest -R test_theme_selector_parity -j1` | PASS（unfinished=0，new=0）；4/4 | ✅ |
| #8 | surface 快照一致性：`ctest -R test_surface_snapshot -j1`；node no_drift/surface/parity 三件套 | 7/7；tests 14 pass 14 fail 0 | ✅ |
| #9 | `node --test pi/test/resources_bridge.test.mjs`（同 #3） | 6/6 | ✅ |
| #10 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/outputs-management-download/GOAL.md \| grep -vc "grep -E"` | 0 | ✅ |

### 附加证据

- **安全自检复验**（见上方 Security self-fixes）：遍历文件名拒绝、blob 上限预检、rename 竞态 fail-closed——均在 test_output_catalog / test_mcp_resources 断言覆盖。
- **工作树状态**：实现提交时 `git status --porcelain` 全量 54 行粘贴于 `logs/status_p1p5.txt`（HEAD `5fdae98c7a`，父 `e9ce7dcbc1`）。
- **rebase**：`git fetch origin && git rebase origin/master` → "Current branch zcode/outputs-management-download is up to date"。
- **表面快照**：376 工具注册，资产域族 3→6（list_outputs/export/discard 三行 + taxonomy 90 行数组扩容）。

### 预算（GOAL：超 1.5× 分配才需逐行记录）

各阶段用量均在 1.5× 分配内（Phase 0–6；0:22M / 1:58M / 2:56M / 3:56M / 4:50M / 5:50M / 6:24M），故按 GOAL 规则无需逐阶段超支行。Phase 2（asset tools 全链构建）为最重阶段，估约 0.9×。子代理 3 个配额未超（#1 Phase 0 审计 + #2/#3 Phase 7 审查，均只读）。
