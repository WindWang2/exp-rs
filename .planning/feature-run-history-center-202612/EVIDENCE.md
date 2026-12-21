# EVIDENCE — feature-run-history-center-202612

Local evidence only. Never cites online CI. Every claim = command + exit code（或显式标 not-executed）。

## Environment

- Host: Linux 6.18.67-1-cachyos-lts x64 · 16 cores（`uptime` load 基线 1.5× 判据）· zsh
- Worktree: `/home/kevin/projects/rs-studio/exp-rs-feature-run-history-center-202612`（branch `zcode/feature-run-history-center-202612` off `origin/master@07758c42c`）
- Build preset: `linux-dev` → `.build/linux-dev`（Ninja；`CMAKE_BUILD_PARALLEL_LEVEL=2`）

## Phase 0 — baseline audit

### origin 状态

```
git fetch origin --prune        # exit 0（无输出 = 无变更拉取）
git rev-parse origin/master     # → 07758c42c74ca69b086eec7239b284142fd71fe4
git log --oneline 07758c42c..origin/master   # → 空（基线 SHA 即当前 origin/master，无新提交）
```

### gh 登录态与开放 PR

```
gh auth status                  # exit 0 · logged in (WindWang2, keyring)
gh pr list --state open --limit 50 --json number,title,headRefName,files
                                # → []（exit 0）· 无开放 PR → 无文件重叠需剔除
```

### 引用材料存在性核验

- `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` → 不存在（本地 + `git ls-tree origin/master review/` 均无 swarm 目录）→ **UNDETERMINED**（处置见 DECISIONS D-01）
- `review/swarm-full-2026-11-10/FINAL_REPORT.md` → 不存在 → **UNDETERMINED**；其被引要求（毫秒精度时间戳往返、治理 DB 竞争安全）已内联进实现与 Phase 6 审查清单
- `docs/ui-architecture.md` / `src/app/design_tokens.h` / `docs/agents/goal-template.md` / `docs/adr/0211-…md` → 存在，已读
- `.planning/outputs-management-phase2-202612/PR_BODY.md` → 存在，已读（`sicnu.output-index/1`、`queryByExecution`、`OutputCommitter::outputCommitted`）

### .gitignore 白名单验证

```
git check-ignore -v .planning/feature-run-history-center-202612/GOAL.md
# → .gitignore:963:!.planning/feature-run-history-center-202612/*.md  GOAL.md（最后匹配 = ! 白名单规则）
git check-ignore .planning/feature-run-history-center-202612/GOAL.md
# → 无输出，exit 1（未忽略 —— runbook 第 2 步判据）
git add -n .planning/feature-run-history-center-202612/GOAL.md
# → add '.planning/…/GOAL.md'，exit 0（可添加）
```

注：`-v` 形式对命中白名单的路径会打印该 `!` 规则且 exit 0，这是 `-v` 打印最后匹配规则的行为；"未忽略"判据以 plain 形式 exit 1 为准。

### Build 资源探针（host 可测性）

- RSS/负载：Linux 宿主 `ps`/`uptime` 可测 → 构建期按 60 s 间隔记录（monitor 脚本 `/tmp/sicnu-build-monitor.sh`，RSS 70% 阈值 = MemTotal×0.7，load 阈值 = 1.5×nproc）；越界时降 `-j1`
- Configure：`cmake --preset linux-dev`（worktree 内）→ **exit 0**，build files written to `.build/linux-dev`（Generating done 46.2 s；仅一条既有 SQLite::SQLite3 deprecated author warning，与本 track 无关）

### 既有设施盘点（影响设计）

- 既有 `src/app/workbench/processing_history_model.{h,cpp}` + `processing_history_panel.{h,cpp}`（Workbench 7.0 §17）：**内存投影**、cap 5000、无持久化、重启即失。与本 track 的持久化 `RunRecord`/`RunHistoryDock` 互补，不冲突（D-04）。旧面板不在本 track 写范围。

## Phase 1 — WP A（运行记录模型与钩子）

### 交付物

- `src/processing/framework/run_record.{h,cpp}`（新，Qt-free）：`sicnu.run-record/1` 编解码（时间戳 double 写入/qint64 读回，#51 教训）、`RunSurface` 闭枚举 + source-tag 映射（D-08）、参数脱敏（路径→basename、凭据键→`[redacted]`、数值 to_chars 最短表示、256 字符界限）、日志尾 ≤200 行、`countCommittedOutputs`
- `src/processing/framework/run_record_store.{h,cpp}`（新，Qt-free）：治理 DB additive 表 `sicnu_run_record`（WAL + busy_timeout 5000 + gov_meta 前向容忍，照 GOAL 02 先例）、execution_id 唯一去重、10,000 上限滚动（最旧未固定优先，固定豁免）、内存 volatile 回退、四筛选（状态/算法/来源面/时间窗）+ 大小写不敏感子串搜索 + limit、pin/unpin、终态钩子机械（provider/sink/note map ≤4096）
- 新静态库 `sicnu_run_history_core`（`Sicnu::run_history_core` alias；SQLite + jsoncpp + Qt6::Core include；照 `sicnu_notification_core` 定义模式）
- 终态钩子：`task_center.cpp` +29 行（≤30 门槛；`fireTaskCompletionCallbacks` 结构调整——回调映射为空不再提前返回，运行记录在快照后必写；status 三元映射）；`tool_call_dispatcher.cpp` +7 行（`submitParsed` 提交时 `noteTaskSurface(taskId, mSourceTag)`）
- 测试：`tests/test_run_record.cpp`（7 cases）、`tests/test_run_record_store.cpp`（8 cases，含 10,005 条上限滚动与 TaskCenter 真实集成）；`tests/CMakeLists.txt` 注册（TEST_PREFIX 按 gate 1 正则）

### 关键修正（实现期自审）

1. `task_center.h` 拖入 QGIS 头 → 钩子入口改为纯 Qt-free `TerminalRun`（转换内联在 task_center 钩子，D-10 最终形态）
2. `sicnu_processing` 为 `--no-undefined` 共享库 → 显式链接 `sicnu_run_history_core`（叶库，无环）
3. 类级 `static const std::string kSchema` 同时链入 `.so` 与 exe → 退出 double free（gdb 栈确诊：`__do_global_dtors_aux` 双重析构）→ 改 `constexpr std::string_view`（无析构注册）
4. `ensureOpenLocked` 持锁调 `open()` 二次加锁死锁 → 拆 `openLocked`
5. `close()` 清 lazy-open 闩 → 打开失败后每条记录重复告警 → 闩只在 `resetOpenState()` 清
6. `fireTaskCompletionCallbacks` 无回调注册时 early-return → 运行记录永不落库（集成测试发现）→ 结构调整（见上）
7. `waitForTask` 状态轮询与记录写入异步 → 集成测试对 store.find 有界轮询（≤5 s）
8. jsoncpp `getMemberNames()` 字母序 + 数字 `asString()` 17 位全精度 → 测试断言按字母序、数值走 `std::to_chars` 最短表示

### Gate 1 验证

```
cmake --build --preset linux-dev --target test_run_record test_run_record_store  # exit 0
QT_QPA_PLATFORM=offscreen ctest -R 'test_run_record|test_run_record_store' -j1 --timeout 400
# → 100% tests passed out of 15（四来源面各一条、脱敏、毫秒往返、上限滚动、固定豁免、
#   volatile 回退、警告 sink 一次、TaskCenter 真实集成含真实参数脱敏）
```

### Gate 5 回归

```
cmake --build --preset linux-dev --target test_tool_call_dispatcher test_output_committer test_agent_copilot_ui
QT_QPA_PLATFORM=offscreen ctest -R 'test_tool_call_dispatcher|test_output_committer|test_agent_copilot_ui' -j1 --timeout 600
# → （结果追加于下）
```

### 构建资源

- wpA-build 系列 monitor：`/tmp/sicnu-monitor-wpA*.log`，RSS 峰值 ≈22 GB（阈值 45.98 GB）、负载峰值 8.0（阈值 24）→ 全程 `-j2` 未降档

## Phase 2–8 证据随各 Phase 追加。

## Phase 1（WP A）Gate 1 结果

```
ctest -R 'test_run_record|test_run_record_store' -j1
# → 100% tests passed out of 15
ctest -R 'test_tool_call_dispatcher|test_output_committer|test_agent_copilot_ui' -j1
# → 100% tests passed out of 18
```

提交：`3830ce78d2`，提交后 `git status --porcelain` = 空。

## Phase 2+3（WP B+C）Gate 2/3 结果

```
ctest -R test_run_history_dialog -j1            # → 100% out of 2
ctest -R test_run_rerun -j1                     # → 100% out of 3
ctest -R cli_history -j1                        # → 100% out of 1（e2e，FIXTURES）
rg -n 'RunHistoryDock' src/app/main_window_docks.cpp   # → 2 处（536/613，≥1 达标）
git diff origin/master -- src/cli/cli_commands.cpp | grep -c '^+'   # → 12（≤15 达标）
```

提交：`9d5bc3be8e`（amended 修正提交信息），提交后 `git status --porcelain` = 空。

## Phase 4（WP D）Gate 4 结果

```
ctest -R 'test_conversation_list|test_conversation_fork_export' -j1   # → 100% out of 3
ctest -R test_agent_copilot_ui -j1                                    # → 100% out of 18
#（中途 4 例 stack_chk_fail 为 dock 头文件中途构建的陈旧二进制组合；
#  全量重建后 18/18 复绿，非代码缺陷，见问题记录）
ctest -R 'test_run_record|test_run_record_store|test_run_history_dialog|test_run_rerun|cli_history|test_conversation_list|test_conversation_fork_export|test_tool_call_dispatcher|test_output_committer|test_agent_copilot_ui' -j1
# → 100% tests passed out of 43（合并终跑）
```

提交：`63a620152e`，提交后 `git status --porcelain` = 空。

## Phase 5（双语与令牌）Gate 6 结果

- `lupdate -no-obsolete -locations none <14 dirs>` 合并后 unfinished=97（含 origin/master
  既有欠账：NotificationCenterDialog Acknowledge×2/Clear、GeorefDualWindow Sync×4、
  DataDoctorDialog×2、ProgressDialog Elapsed —— 主 checkout 陈旧版 232+ 条缺失可证欠账先于本轨道）
- 全部 97 条补齐 zh_CN 译文（两遍：明文 source + `&apos;` 转义 + same-text heuristic 预填非空项）

```
python3 scripts/check_translation_freshness.py --repo-root .
# → FRESHNESS GATE: PASS (unfinished=0 <= 0, new messages=0)
ctest -R test_theme_selector_parity -j1   # → 100% tests passed out of 4
ctest -R 'test_tool_call_dispatcher|test_output_committer|test_agent_copilot_ui' -j1
# → 100% tests passed out of 18
```

### 轨道外发现（master 欠账，已在其内修复并注明）

- `test_theme_selector_parity` 在 origin/master 即红：`1aefca77c0`（#2683，2026-12-17）
  删除死 QSS 规则 `#rsRibbonQat`（无控件再设该 objectName，仅剩 Brand/Sep；C++ 只剩
  ribbon_controller.cpp:1359 容忍性 findChild 空探针），但未同步测试的
  `requiredCoreSelectors` 清单。本轨道在 `tests/**` 写范围内移除该陈旧条目并注明依据，
  master 决策不回退（resources/*.qss 不在写范围，且恢复死样式与 #2683 相悖）。

Phase 5 提交前 `git status --porcelain`：
 M resources/translations/sicnu_zh_CN.ts
 M tests/test_theme_selector_parity.cpp

## Phase 6–7 — 独立复核与修复认证

### 复核

- `REVIEW_LOG.md` 复核 #1：Phase-0 基线审计（只读子代理 #1）。
- `REVIEW_LOG.md` 复核 #2：对抗审查（只读子代理 #2），初判 P0=0 / P1=4 / P2=8。
- `REVIEW_LOG.md` 复核 #3：规范审查（只读子代理 #3），初判 P0=0 / P1=4 / P2=6。
- 两份代码复核 P1 合计 8（`history` 只读语义一项同源合并）；Phase 7 全部修复，
  终态 **P0=0 / P1=0**。消息级分支在复核后补齐，未留作未完成工作包。

### 修复清单（均带回归）

1. **重跑可复原性**：仅绝对路径 basename 化并写 additive `pathReduced`；相对路径、
   表达式、日期原样保留；`rerunDrifts` 列出 pathReduced、null/array/object、redacted
   等不可复原项，后三类从提交省略；确认框默认 Cancel。
2. **筛选轮询**：`refresh()` 与 `applyFilters()` 共用 `buildFilter()`，1 秒轮询不再
   回弹全量列表；对话框测试覆盖状态/搜索跨 refresh 保持。
3. **CLI 只读语义**：`history` 先检查 store 存在，并以 `SQLITE_OPEN_READONLY` +
   `PRAGMA query_only` 打开，绝不建文件/表/索引、不切 WAL、不追加；缺失、损坏或
   无历史表均 `E-6:INVALID_INPUT`；移除恒 false 的 `volatile` 字段；
   `extractGlobalFlags`；`--from-ms/--to-ms` 校验；e2e 覆盖缺 store / 损坏 store /
   空 DB 保持 0 字节。
4. **store 韧性**：局部句柄成功才换入；`INSERT OR IGNORE` + winner re-select；终态
   钩子 catch-all 隔离；内存去重统一 first-write-wins；execution id 搜索两路径
   大小写一致；失败重开保留旧连接测试。
5. **脱敏**：凭据键分隔符/大小写归一化（`privateKey` 等）；参数值级
   `password=…`/URI userinfo scrub；日志尾逐行 scrub + 500 字符界限；metrics
   递归脱敏；camelCase 凭据与值级脱敏测试。
6. **导出**：POSIX/Windows 路径 scrub 锚定 token 起点，嵌套 URL 完整保留；
   Markdown 正文使用动态长度围栏，消息内标题/代码块不能伪造文档结构。
7. **消息级分支**：`listMessages` 列出叶链消息锚点（预览重新脱敏）；
   `forkConversation(messageId)` 仅保留所选消息祖先 entries、leafId 设为该消息、
   另存新绑定；无效/脱链锚点拒绝；源文件字节不变；widget 信号携带 messageId。
8. **规范清理**：删除重复 `toggled` connect、死 `toggleConversationList()`、
   死 `databasePath()`、delegate 冗余 render hint；修正 find 注释；清理
   `docs/ui-architecture.md` 尾部 shell 残留；撤销 `results_panel_widget`
   越界改动，D-12 改为 dock 内复用 `outputsFilterEdit` 命名过滤框（零越界写入）。

### 本地验证

```
cmake --build --preset linux-dev --target test_run_record test_run_record_store
ctest -R 'test_run_record|test_run_record_store' -j1
# → 100% tests passed out of 16

ctest -R 'test_conversation_list|test_conversation_fork_export|test_agent_copilot_ui' -j1
# → 100% tests passed out of 22（消息级分支补齐后）

ctest -R cli_history -j1
# → 100% tests passed out of 2（fixture setup + e2e）

python3 scripts/check_translation_freshness.py --repo-root .
# → FRESHNESS GATE: PASS (unfinished=0 <= 0, new messages=0)
```

完整构建期间出现两次环境/产物故障：无关目标 `test_geometric_agent_tools` 链接器
SIGSEGV（隔离重试 exit 0），以及 `libsicnu_processing.so` invalid string offset。
后者经 `ninja -t clean sicnu_processing` + 目标重建（1504/1504，exit 0）恢复；
随后全量构建与合并终跑结果见 Phase 8 前认证节。

### 机械门槛复算

```
rg -c 'RunHistoryDock' src/app/main_window_docks.cpp
# → 2
git diff origin/master -- src/cli/cli_commands.cpp | grep -c '^+'
# → 13（含 +++ 头行；内容 +12，≤15）
git diff origin/master -- src/processing/framework/task_center.cpp | grep -c '^+'
# → 30（含 +++ 头行；内容 +29，≤30）
git diff origin/master -- src/processing/framework/tool_call_dispatcher.cpp | grep -c '^+'
# → 8（含 +++ 头行；内容 +7）
grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/feature-run-history-center-202612/GOAL.md | grep -vc "grep -E"
# → 0
```

### 正式存在性断言（runbook 第 6 步）

```
# goal-template 第一条命令
# → exit 0，输出 0 bytes（无 MISSING）
# goal-template 第二条命令
# → exit 0，输出 0 bytes（无 MISSING）
```

两条命令均在 Phase 7 最后提交前执行；`tr -d '\r'` 保留。

## Phase 7 最终认证（Phase 8 前）

```
git diff --check
# → exit 0

cmake --build --preset linux-dev --target sicnu_processing sicnu_agent sicnu_geo_rs_cli test_run_record test_run_record_store test_conversation_list test_conversation_fork_export test_agent_copilot_ui
# → exit 0（29/29，最终源码硬化后受影响目标重建）

QT_QPA_PLATFORM=offscreen ctest -j1 --output-on-failure \
  -R 'test_run_record|test_run_record_store|test_conversation_list|test_conversation_fork_export|test_agent_copilot_ui|cli_history'
# → 100% tests passed out of 43

QT_QPA_PLATFORM=offscreen ctest -j1 --output-on-failure \
  -R 'test_run_history_dialog|test_run_rerun|test_theme_selector_parity'
# → 100% tests passed out of 11
# 两组合计 54/54（本轨道七个固定 CTest 名 + 回归 + parity）

QT_QPA_PLATFORM=offscreen ctest -j1 --output-on-failure \
  -R 'ToolCallDispatcher|OutputCommitter|test_agent_copilot_ui'
# → 100% tests passed out of 51（真实门禁 5 家族）
# 注：GOAL 字面正则 test_tool_call_dispatcher|test_output_committer|test_agent_copilot_ui
# 只匹配到 agent UI 的 18 例；另两个二进制以用例名注册而非目标名，
# 因此额外按 ToolCallDispatcher/OutputCommitter 真实族补跑，避免假绿。

python3 scripts/check_translation_freshness.py --repo-root .
# → FRESHNESS GATE: PASS (unfinished=0 <= 0, new messages=0)
```

Phase 7 提交前 `git status --porcelain`：

最终全量增量构建（包含全部依赖方重链）：

```
cmake --build --preset linux-dev
# → 1027/1027，BUILD_EXIT=0
# 60 秒资源采样：父进程 RSS ≈22.5 GB，load average 9.0–9.5；
# 16 核 / 62 GB 宿主阈值（RSS 70%、load 1.5×cores）未越界，全程 -j2。
```

```
RunHistoryDock=2
cli_commands_plus=13
task_center_plus=30
dispatcher_plus=8
undecidable=0
pr_unfinished_section=1
review_final_p0_p1=1
adr0213=yes
dock_objectName=2
```
注：task_center/dispatcher 的 grep 计数含 +++ 头行；内容分别 +29/+7，均在上限内。

```
 M .planning/feature-run-history-center-202612/DECISIONS.md
 M .planning/feature-run-history-center-202612/EVIDENCE.md
 M CHANGELOG.md
 M docs/adr/0213-run-history-record.md
 M docs/cli/history.md
 M docs/development/pi-product-agent/conversation-recovery.md
 M docs/ui-architecture.md
 M resources/translations/sicnu_zh_CN.ts
 M src/agent/agent_copilot_dock_widget.cpp
 M src/agent/agent_copilot_dock_widget.h
 M src/agent/runtime/conversation_checkpoint_store.cpp
 M src/agent/runtime/conversation_checkpoint_store.h
 M src/agent/widgets/conversation_list_widget.cpp
 M src/agent/widgets/conversation_list_widget.h
M  src/agent/widgets/results_panel_widget.cpp
M  src/agent/widgets/results_panel_widget.h
 M src/app/dialogs/run_history_dialog.cpp
 M src/app/dialogs/run_history_dialog.h
 M src/app/run_history/run_history_delegate.cpp
 M src/cli/history_commands.cpp
 M src/processing/framework/run_record.cpp
 M src/processing/framework/run_record.h
 M src/processing/framework/run_record_store.cpp
 M src/processing/framework/run_record_store.h
 M tests/cli_history.py
 M tests/test_conversation_fork_export.cpp
 M tests/test_conversation_list.cpp
 M tests/test_run_history_dialog.cpp
 M tests/test_run_record.cpp
 M tests/test_run_record_store.cpp
 M tests/test_run_rerun.cpp
?? .planning/feature-run-history-center-202612/PR_BODY.md
?? .planning/feature-run-history-center-202612/REVIEW_LOG.md
```
