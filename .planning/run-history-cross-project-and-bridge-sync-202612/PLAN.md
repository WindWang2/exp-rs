# PLAN — run-history-cross-project-and-bridge-sync-202612

四个工作包按序执行；每个工作包 = 先写失败用例（tdd）→ 最小实现 → 定向 ctest/node 验证 → commit → rebase origin/master。

## 工作包 A — 跨项目运行历史视图（Phase 1）

新增（Qt-free core，随 `sicnu_run_history_core` 链接）：
- `src/processing/framework/run_record_export.h/.cpp` 内的**跨项目聚合只读入口**（或独立小节）：给定「项目路径 → 分册 DB 路径」列表，逐册 `sqlite3_open_v2(READONLY)` + 只读 SQL，合并为带项目来源标注的记录列表；单册失败/无表/版本较新 → 记入 unreadable 列表并跳过；单册取最近 1,000 条、≤30 册；聚合全程无写语句。

  放置决策：聚合**读**逻辑放新文件 `run_record_export.{h,cpp}`（GOAL 头部约定：新方法优先新文件，`run_record_store.h` 只追加声明；`run_record_store.cpp` 被 #2863 持有不可改）。`run_record_store.h` 追加聚合入口声明，实现全部在新 .cpp。

GUI：
- `RunHistoryAggregateModel`（`src/app/run_history/`）：在既有 7 列之上加「项目」列（或 Project 列 + source path 角色），行值 = 聚合记录（含 projectLabel）。
- `RunHistoryDialog` 加「全部项目」开关（QCheckBox「全部项目」/ All projects）：关闭 = 现行为（单册，可写 pin/rerun）；打开 = 聚合只读视图（排序按 finishedAtMs、既有筛选仍适用、详情/筛选可用；pin/rerun 等写操作对聚合行禁用或降级——pin 走原册亦可，但 MVP 按 GOAL「只读聚合：不改写任何项目的数据库」对聚合视图禁用写按钮）；不可读册在界面标注（计数标签追加 "N 册不可读"）。
- 「跳转所属项目」：详情区显示所属项目路径 + 跳转按钮 → 信号 `jumpToProjectRequested(QString)`，dock 接线走既有项目打开路径（main_window_docks.cpp 允许改；若打开流程复杂则最小实现为发信号 + 状态栏提示，记 DECISIONS）。
- store path provider 不变；聚合的册列表 = 最近工程列表（RecentProjects::list(sessionDataDir())）每项 defaultStorePathFor，加当前打开工作区 storePath 去重。

测试：`tests/test_run_history_cross_project.cpp`（Qt-free core 层为主：多册播种 → 聚合排序/筛选/来源标注；损坏册/空文件/无表册跳过；聚合前后各册 mtime+内容字节不变）。对话框层最小 offscreen 测试可并入同文件（仅聚合开关与不可读标注）。

## 工作包 B — 运行记录导出与清理（Phase 2）

Qt-free `run_record_export.{h,cpp}`：
- `sicnu.run-history-export/1`：JSON 形态（schema 名 + generatedAtMs + source 描述 + records[]，records 与 `RunRecord::toJson` 同源）与 CSV 形态（同一记录集序列化；列 = schema 字段；paramSummary 序列化为 JSON 字符串列；RFC4180 引号转义；路径类值沿用记录内已脱敏值——记录本身已 basename 化，导出不再放大权限）。
- `sicnu.run-history-prune-plan/1`：输入（每册 DB 路径 + olderThanDays，默认 90）→ 计划（每册：candidate executionIds、pinned exempt、total counts）；执行：逐册事务删除 candidates（pinned 永不删）；单册失败回滚该册、继续其它册。

GUI：RunHistoryDialog 加「导出…」（打开态单册 + 聚合视图均可用：聚合视图导出聚合记录集）与「清理…」（打开态单册；聚合视图不提供清理——跨项目删除超 GOAL 只读聚合边界；记 DECISIONS）入口：导出走 QFileDialog 显式路径；清理先展示计划（dry-run 结果）→ 确认对话框（默认 Cancel）→ 执行。

CLI（`src/cli/history_commands.{h,cpp}`）：
- `history export <project|.governance.db> --format=csv|json --out=<path> [筛选同 list]`
- `history prune <project|.governance.db> --older-than=<days> --dry-run|--apply`
- ADR 0211 契约（E-6 不可读、E-2/InvalidInput 用法错、--json envelope）；分发接线 = 后续项（cli_commands.cpp 被 #2863 持有），本 track 交付可独立测试的命令实现函数。

测试：`tests/test_run_record_export.cpp`（两种格式同源一致、脱敏、固定豁免、dry-run 零删除、单册失败回滚）+ `tests/cli_history_export.py`（CLI e2e：exit codes + envelope + dry-run 不删 + export 文件内容）。Python CLI 测试注册进 tests/CMakeLists.txt（查仓库既有 .py 测试注册范式后照抄）。

## 工作包 C — 桥接侧对齐 Pi 1.11.0（Phase 3）

- `pi/package.json` devDependency → `1.11.0`（精确）；生成/更新 `pi/package-lock.json`（npm install --package-lock-only 或完整 install；node_modules 不入库——核对 .gitignore）。
- 新增 `pi/test/r44_c_e2e_pi_1_11.test.mjs`：照 r42 范式（REAL extension + REAL host + loopback fixture + 隔离 PI_CODING_AGENT_DIR + ~/.pi 快照比对），版本断言 = 1.11.0 + integrity 记录。
- 复跑 `node --test pi/test/`（--test-concurrency=1）：老版本 e2e（r40/r41/r42）应诚实 skip；漂移守卫与单元桥接测试须全绿。失败且根因在扩展侧 → 最小修正并逐条记录；根因在服务端 → OUT_OF_SCOPE。
- `pi/README.md` 加"与 Pi 1.11.0 的兼容性"一节（版本来源、integrity、行为差异记录）；`pi/roles/README.md` 断链检查（仅断链时修正）。
- 工作包 D 的 local-gate 把 `model-runtime-lifecycle.test.mjs` 纳入 Node 套件列表（不改该文件本身）。

## 工作包 D — 本地一键门禁（Phase 4）

`scripts/local-gate.sh`（bash，Linux 为主；参数：`--fast` | `--full`、`--tests <regex>`（后值覆盖）、`--targets <list>`、`--skip <step>`）：
1. 配置：`cmake --preset linux-dev`（已配置则跳过，exit 0 判定）
2. 构建受影响目标：`cmake --build --preset linux-dev`（-j2 硬约束；--full 构建全量）
3. 定向 ctest：`ctest --preset linux-dev -j1 -R <受影响族>`（--fast 默认族 = 本 track 影响面 + 冒烟族；--tests 覆盖默认；--tests 给定但 ctest 匹配 0 → 失败（空选择拒绝通过））
4. Node 套件：`node --test --test-concurrency=1 pi/test/*.test.mjs` + `pi/product-runtime/test/model-runtime-lifecycle.test.mjs`
5. 翻译新鲜度：`python scripts/check_translation_freshness.py --repo-root .`
6. 不可判定词：对 `.planning/<slug>/GOAL.md` 与本 track 规划文件跑 GOAL gate 9 的 grep
7. `.github` 零改动：`git diff --name-only origin/master -- .github` 非空 → 失败
- 退出码：0 全过 / 1 有失败 / 2 用法错误；某步工具不可用（缺 Node 等）→ 该步 `not-executed` 单列，不改整体退出码；每步输出 `[gate] <step>: PASS/FAIL/not-executed`。
- 用法说明一句写入 `docs/agents/goal-template.md` runbook 提示处。

## Phase 5 — 收口

- 翻译：`resources/translations/*.ts` 新串补录（lupdate 范式照仓库既有流程）；`check_translation_freshness.py` PASS。
- 全量回归：completion gate 1–6 逐条跑，输出粘 EVIDENCE.md。
- `bash scripts/local-gate.sh --fast` 自检收尾。

## Phase 6 — 交叉复核

- #2 对抗审查（5 个 P0/P1 问题域）；#3 Standards/Spec 审查。发现 → REVIEW_LOG.md → Phase 7 修复。

## Phase 7 — 修复 + Rebase + PR

runbook 3–7 步逐字执行。
