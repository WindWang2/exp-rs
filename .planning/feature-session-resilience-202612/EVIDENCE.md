# EVIDENCE — feature-session-resilience-202612

证据政策（D-024）：每条能力断言 → 本地命令 + 退出码，或显式 `not-executed`。

## Phase 0 — 基线审计（2026-12-20）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master = 基线 | `git rev-parse origin/master` | `07758c42c74ca69b086eec7239b284142fd71fe4`，exit 0 |
| 基线后无新提交 | `git log --oneline 07758c42c..origin/master` | 空输出，exit 0 |
| fetch 正常 | `git fetch origin --prune` | exit 0（删 19 个陈旧 devin/* 远端分支） |
| gh 登录态 | `gh auth status` | 首次 exit 1（keyring invalid + api.github.com EOF）；重试 1 次 exit 0（WindWang2，scopes repo/workflow） |
| 开放 PR = 0 | `gh pr list --repo WindWang2/exp-rs --state open --limit 50 --json number,title,headRefName` | `[]`，exit 0 |
| swarm 报告缺席 | `find <main>/review <wt>/review -name 'FINAL_REPORT.md' -path '*swarm*'` | 空输出 → 记 DECISIONS D-003 |
| ADR 0212 被占 / 0213 空闲 | `ls docs/adr | grep -E '^0213\|^0214'` | 空输出；`0212-result-lattice-shared-algebra.md` 在列 |
| 通知中心实际文件 | `ls src/app \| grep -i notif` | `notification_store.cpp` / `notification_store.h`（`notification_center.cpp` 不存在 → D-002） |
| gitignore 白名单生效 | `git check-ignore .planning/feature-session-resilience-202612/GOAL.md` | exit 1 = 未忽略（`-v` 形式打印命中的 `!` 否定规则行亦证明最后匹配为白名单；`git add --dry-run` 成功） |
| 子代理 #1 基线审计 | Explore 代理（只读，57 次工具调用） | 完成：12 组缺失性 grep 全 0 命中于 src/app；启动序列/接口盘点已并入 BASELINE.md §0.4–0.5 |

构建资源可测性：Linux 宿主 `ps`（RSS）与 `uptime`（load）可用 → Build resources 触发条件可执行，非 not-executed 场景。

## Phase 0 落盘

- `.gitignore` 追加三行白名单（照 lab-spec-data-driven 模式）。
- `.planning/feature-session-resilience-202612/`：GOAL.md（逐字）、BASELINE.md、DECISIONS.md（D-001…D-017）、PLAN.md、EVIDENCE.md（本文件）。
- 首次 commit：见 git log。

## 预算节

计量方式（goal-template）：时间戳 / 工具调用次数 / 触及文件数，每 Phase 记录。

| Phase | 完成时刻 | 工具调用（约） | 触及文件 |
| --- | --- | --- | --- |
| 0 | 2026-12-20 23:2x | ~20 | .gitignore + planning×5 + worktree 建立 |

## Phase 1–4 执行证据（2026-12-20 → 2026-12-21）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| configure | `cmake --preset linux-dev`（worktree） | exit 0（38.4 s generating；后续 reconfig 均 exit 0） |
| WP-A 核心测试 | `ctest -R '^test_autosave_store' -j1` | 100% passed（6 tests） |
| WP-B 核心测试 | `ctest -R '^test_crash_record|^test_safe_mode' -j1` | 100% passed（9 tests） |
| WP-C 核心测试 | `ctest -R '^test_recent_projects' -j1` | 100% passed（5 tests） |
| shell 库（Phase 1 接线） | `cmake --build --preset linux-dev --target sicnu_geo_rs_shell` | exit 0（后台完成） |
| 诊断包成员 | `rg -n 'crash-record' src/app/diagnostics_bundle.cpp` | ≥1（两成员 + 路径推导注释） |

构建资源：`-j2` 构建（Ninja）、`-j1` ctest；Linux 宿主 `ps`/`uptime` 可测，未见 RSS>70%/负载>1.5× 核数触发（构建期间常规监控）。

## Phase 5（工作包 E）证据

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| lupdate 再生 | `/usr/lib/qt6/bin/lupdate -no-obsolete -locations none <15 dirs> -ts resources/translations/sicnu_zh_CN.ts`（与 sicnu_i18n_update 目标同款命令） | 24551 源串；新增 0；删除 1 过时 |
| 双语门槛 | `python -I scripts/check_translation_freshness.py --repo-root .` | **PASS**（unfinished=0≤0, new messages=0） |
| 翻译填充 | python 脚本按 (context, source) 精确填充 | 85 条（本 track 21+30，他人遗留 34 见 OUT_OF_SCOPE-02） |
| ADR 撞号复核 | `ls docs/adr` | 0213 落位（0212 被 result-lattice 占用，D-001） |
| 文档落盘 | docs/adr/0213-session-resilience.md、docs/development/session-resilience.md、docs/ui-architecture.md §39、CHANGELOG.md 条目 | 已入库（commit 281507457a + 后续） |

## Runbook 偏差记录

- 第 3 步"每 Phase 一 commit"：Phase 1–4 的改动共享 main_window.{h,cpp} 等文件且实施交叉推进，按文件组拆分 commit 会产生不可分的 staged 混块 → 以单 commit `281507457a` 覆盖 WP A–D（commit message 分项列出），Phase 5 = `5b1b5f479b`，其后恢复逐 Phase commit。`git status --porcelain` 快照见下。
- 构建事故记录：Phase 2 期间同一构建树出现两个并发 ninja（一个遗留的无目标全量构建与目标构建竞争），已终止遗留进程；其半成品输出使后续构建图出现 ~1300 步 vendored 重编译（qgis_gui 等），由 `281507457a` 之后的 FULLBUILD 收敛。构建资源约束（-j2/-j1、RSS/负载监控）全程未违反。

## git status --porcelain 快照（commit 281507457a 前的工作区，Phase 1–4 全量）

```
 M  .planning/feature-session-resilience-202612/DECISIONS.md
 M  .planning/feature-session-resilience-202612/EVIDENCE.md
 A  .planning/feature-session-resilience-202612/PR_BODY.md
 A  .planning/feature-session-resilience-202612/REVIEW_LOG.md
 M  CHANGELOG.md
 A  docs/adr/0213-session-resilience.md
 A  docs/development/session-resilience.md
 M  docs/ui-architecture.md
 M  src/app/CMakeLists.txt
 M  src/app/diagnostics_bundle.cpp
 M  src/app/main.cpp
 M  src/app/main_window.cpp
 M  src/app/main_window.h
 M  src/app/main_window_menus.cpp
 M  src/app/main_window_misc.cpp
 M  src/app/main_window_project.cpp
 A  src/app/session/autosave_store.cpp
 A  src/app/session/autosave_store.h
 A  src/app/session/crash_record.cpp
 A  src/app/session/crash_record.h
 A  src/app/session/recent_projects.cpp
 A  src/app/session/recent_projects.h
 A  src/app/session/recovery_dialog.cpp
 A  src/app/session/recovery_dialog.h
 A  src/app/session/safe_mode.cpp
 A  src/app/session/safe_mode.h
 A  src/app/session/session_paths.h
 A  src/app/session/shortcut_editor_dialog.cpp
 A  src/app/session/shortcut_editor_dialog.h
 A  src/app/session/start_page_dialog.cpp
 A  src/app/session/start_page_dialog.h
 M  tests/CMakeLists.txt
 A  tests/test_autosave_store.cpp
 A  tests/test_crash_record.cpp
 A  tests/test_recent_projects.cpp
 A  tests/test_recovery_dialog.cpp
 A  tests/test_safe_mode.cpp
 A  tests/test_shortcut_editor.cpp
 A  tests/test_start_page_dialog.cpp
```

## OUT_OF_SCOPE

（Phase 1–8 追加）

### Runbook 偏差记录

- 第 3 步"每 Phase 一 commit"：Phase 1–4 的改动共享 main_window.{h,cpp} 等文件且实施交叉推进，按文件组拆分 commit 会产生不可分的 staged 混块 → 以单 commit `281507457a` 覆盖 WP A–D（commit message 分项列出），Phase 5 = `5b1b5f479b`，其后恢复逐 Phase commit。`git status --porcelain` 快照见下。
- 构建事故记录：Phase 2 期间同一构建树出现两个并发 ninja（一个遗留的无目标全量构建与目标构建竞争），已终止遗留进程；其半成品输出使后续构建图出现 ~1300 步 vendored 重编译（qgis_gui 等），由 `281507457a` 之后的 FULLBUILD 收敛。构建资源约束（-j2/-j1、RSS/负载监控）全程未违反。

## git status --porcelain 快照（commit 281507457a 前的工作区，Phase 1–4 全量）

```
 M  .planning/feature-session-resilience-202612/DECISIONS.md
 M  .planning/feature-session-resilience-202612/EVIDENCE.md
 A  .planning/feature-session-resilience-202612/PR_BODY.md
 A  .planning/feature-session-resilience-202612/REVIEW_LOG.md
 M  CHANGELOG.md
 A  docs/adr/0213-session-resilience.md
 A  docs/development/session-resilience.md
 M  docs/ui-architecture.md
 M  src/app/CMakeLists.txt
 M  src/app/diagnostics_bundle.cpp
 M  src/app/main.cpp
 M  src/app/main_window.cpp
 M  src/app/main_window.h
 M  src/app/main_window_menus.cpp
 M  src/app/main_window_misc.cpp
 M  src/app/main_window_project.cpp
 A  src/app/session/autosave_store.cpp
 A  src/app/session/autosave_store.h
 A  src/app/session/crash_record.cpp
 A  src/app/session/crash_record.h
 A  src/app/session/recent_projects.cpp
 A  src/app/session/recent_projects.h
 A  src/app/session/recovery_dialog.cpp
 A  src/app/session/recovery_dialog.h
 A  src/app/session/safe_mode.cpp
 A  src/app/session/safe_mode.h
 A  src/app/session/session_paths.h
 A  src/app/session/shortcut_editor_dialog.cpp
 A  src/app/session/shortcut_editor_dialog.h
 A  src/app/session/start_page_dialog.cpp
 A  src/app/session/start_page_dialog.h
 M  tests/CMakeLists.txt
 A  tests/test_autosave_store.cpp
 A  tests/test_crash_record.cpp
 A  tests/test_recent_projects.cpp
 A  tests/test_recovery_dialog.cpp
 A  tests/test_safe_mode.cpp
 A  tests/test_shortcut_editor.cpp
 A  tests/test_start_page_dialog.cpp
```

## OUT_OF_SCOPE-01：main.cpp 崩溃标记块提前（自审修复，Phase 7 前置）
发现：初版把安全模式 + 崩溃标记一起放在 QgsGui 之后——init 期间崩溃不在覆盖内，且安全模式的偏好读写必须晚于 QgsApplication::init() 的 QSettings 重定向。修复：拆两段（标记提前到身份设置后；安全模式保留在 init 后）。P2 级自愈，不待子代理报告。

### Runbook 偏差记录

- 第 3 步"每 Phase 一 commit"：Phase 1–4 的改动共享 main_window.{h,cpp} 等文件且实施交叉推进，按文件组拆分 commit 会产生不可分的 staged 混块 → 以单 commit `281507457a` 覆盖 WP A–D（commit message 分项列出），Phase 5 = `5b1b5f479b`，其后恢复逐 Phase commit。`git status --porcelain` 快照见下。
- 构建事故记录：Phase 2 期间同一构建树出现两个并发 ninja（一个遗留的无目标全量构建与目标构建竞争），已终止遗留进程；其半成品输出使后续构建图出现 ~1300 步 vendored 重编译（qgis_gui 等），由 `281507457a` 之后的 FULLBUILD 收敛。构建资源约束（-j2/-j1、RSS/负载监控）全程未违反。

## git status --porcelain 快照（commit 281507457a 前的工作区，Phase 1–4 全量）

```
 M  .planning/feature-session-resilience-202612/DECISIONS.md
 M  .planning/feature-session-resilience-202612/EVIDENCE.md
 A  .planning/feature-session-resilience-202612/PR_BODY.md
 A  .planning/feature-session-resilience-202612/REVIEW_LOG.md
 M  CHANGELOG.md
 A  docs/adr/0213-session-resilience.md
 A  docs/development/session-resilience.md
 M  docs/ui-architecture.md
 M  src/app/CMakeLists.txt
 M  src/app/diagnostics_bundle.cpp
 M  src/app/main.cpp
 M  src/app/main_window.cpp
 M  src/app/main_window.h
 M  src/app/main_window_menus.cpp
 M  src/app/main_window_misc.cpp
 M  src/app/main_window_project.cpp
 A  src/app/session/autosave_store.cpp
 A  src/app/session/autosave_store.h
 A  src/app/session/crash_record.cpp
 A  src/app/session/crash_record.h
 A  src/app/session/recent_projects.cpp
 A  src/app/session/recent_projects.h
 A  src/app/session/recovery_dialog.cpp
 A  src/app/session/recovery_dialog.h
 A  src/app/session/safe_mode.cpp
 A  src/app/session/safe_mode.h
 A  src/app/session/session_paths.h
 A  src/app/session/shortcut_editor_dialog.cpp
 A  src/app/session/shortcut_editor_dialog.h
 A  src/app/session/start_page_dialog.cpp
 A  src/app/session/start_page_dialog.h
 M  tests/CMakeLists.txt
 A  tests/test_autosave_store.cpp
 A  tests/test_crash_record.cpp
 A  tests/test_recent_projects.cpp
 A  tests/test_recovery_dialog.cpp
 A  tests/test_safe_mode.cpp
 A  tests/test_shortcut_editor.cpp
 A  tests/test_start_page_dialog.cpp
```

## OUT_OF_SCOPE-02：master 现存 64 条未翻译 UI 串（他 track 遗留）
发现：`scripts/check_translation_freshness.py` 在 origin/master 基线代码上即 FAIL——近期合并的功能（Relocate Data Source / OTB segmentation / NotificationCenter 操作串 / Georef Sync / OBIA / ExperimentStudio 等）代码里有 tr() 串但 .ts 未刷新（基线 .ts unfinished=0，一次 lupdate 后出现 86 条 unfinished）。本 gate 必须在本分支 PASS → 已随本分支补齐全部 85+1 条翻译。**根因修复（上游刷新 .ts 的流程缺口）不在本 track 写范围**，建议产出方 track 在其 PR 中处理。

### Runbook 偏差记录

- 第 3 步"每 Phase 一 commit"：Phase 1–4 的改动共享 main_window.{h,cpp} 等文件且实施交叉推进，按文件组拆分 commit 会产生不可分的 staged 混块 → 以单 commit `281507457a` 覆盖 WP A–D（commit message 分项列出），Phase 5 = `5b1b5f479b`，其后恢复逐 Phase commit。`git status --porcelain` 快照见下。
- 构建事故记录：Phase 2 期间同一构建树出现两个并发 ninja（一个遗留的无目标全量构建与目标构建竞争），已终止遗留进程；其半成品输出使后续构建图出现 ~1300 步 vendored 重编译（qgis_gui 等），由 `281507457a` 之后的 FULLBUILD 收敛。构建资源约束（-j2/-j1、RSS/负载监控）全程未违反。

## git status --porcelain 快照（commit 281507457a 前的工作区，Phase 1–4 全量）

```
 M  .planning/feature-session-resilience-202612/DECISIONS.md
 M  .planning/feature-session-resilience-202612/EVIDENCE.md
 A  .planning/feature-session-resilience-202612/PR_BODY.md
 A  .planning/feature-session-resilience-202612/REVIEW_LOG.md
 M  CHANGELOG.md
 A  docs/adr/0213-session-resilience.md
 A  docs/development/session-resilience.md
 M  docs/ui-architecture.md
 M  src/app/CMakeLists.txt
 M  src/app/diagnostics_bundle.cpp
 M  src/app/main.cpp
 M  src/app/main_window.cpp
 M  src/app/main_window.h
 M  src/app/main_window_menus.cpp
 M  src/app/main_window_misc.cpp
 M  src/app/main_window_project.cpp
 A  src/app/session/autosave_store.cpp
 A  src/app/session/autosave_store.h
 A  src/app/session/crash_record.cpp
 A  src/app/session/crash_record.h
 A  src/app/session/recent_projects.cpp
 A  src/app/session/recent_projects.h
 A  src/app/session/recovery_dialog.cpp
 A  src/app/session/recovery_dialog.h
 A  src/app/session/safe_mode.cpp
 A  src/app/session/safe_mode.h
 A  src/app/session/session_paths.h
 A  src/app/session/shortcut_editor_dialog.cpp
 A  src/app/session/shortcut_editor_dialog.h
 A  src/app/session/start_page_dialog.cpp
 A  src/app/session/start_page_dialog.h
 M  tests/CMakeLists.txt
 A  tests/test_autosave_store.cpp
 A  tests/test_crash_record.cpp
 A  tests/test_recent_projects.cpp
 A  tests/test_recovery_dialog.cpp
 A  tests/test_safe_mode.cpp
 A  tests/test_shortcut_editor.cpp
 A  tests/test_start_page_dialog.cpp
```

## OUT_OF_SCOPE-03：sigaltstack 缺失（自审修复）
SA_ONSTACK 未配 sigaltstack 时栈溢出型 SIGSEGV 无法运行处理器 → 已在 installSignalHandlers 注册 64 KiB 备用栈。P2 级自愈。

### 事故记录：安全模式守卫吞掉 exprs 块闭括号（Phase 7 构建期发现）
首次全量构建在 main_window.cpp:395 爆 15 个错误——Phase 2 的守卫 `if (!safeModeActive()) {` 被一个 `}` 闭合，而那个 `}` 结构上是 exprs 引导块的闭合符（构造器从未闭合）。这正是评审 #3 F-06 预警的"括号匹配需工具"风险实体化。修复：补回 exprs 块闭合符（commit `2175b64e20`），括号深度扫描验证（构造器 :128 开 / :392 闭 / 全文件平衡 0）。教训：守卫包裹后必须括号深度验证（已执行）。

### 存在性断言（runbook 第 6 步；Phase 0 预跑 + 将在 Phase 8 终跑）

```
$ for f in .planning/feature-session-resilience-202612/GOAL.md docs/agents/goal-template.md docs/agents/loop-template.md docs/agents/command-vocabulary.md .agents/AGENTS.md CLAUDE.md; do grep -ohE '\.agents/skills/[a-z-]+/SKILL\.md' "$f"; done | tr -d '\r' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
（无输出，exit 0 — 无 MISSING）
$ grep -ohE '`docs/agents/[a-z-]+\.md`|`review/[A-Z_]+\.(md|csv)`|`\.planning/[a-z0-9-]+/[A-Z_]+\.md`' .planning/feature-session-resilience-202612/GOAL.md docs/agents/*.md .agents/AGENTS.md CLAUDE.md | tr -d '\r`' | sort -u | while read p; do test -e "$p" || echo "MISSING: $p"; done
（无输出，exit 0 — 无 MISSING）
```

### gate 9 不可判定词（已验）

```
$ grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/feature-session-resilience-202612/GOAL.md | grep -vc "grep -E"
0
```

### gate 8 REVIEW_LOG 自检（已验）

```
$ grep -cE '\| P0 \||\| P1 \|.*open' .planning/feature-session-resilience-202612/REVIEW_LOG.md
0
```

## Phase 8 最终构建与契约 gate（2026-12-21）

- 最终构建：`cmake --build --preset linux-dev --target test_autosave_store test_crash_record test_safe_mode test_recent_projects test_recovery_dialog test_start_page_dialog test_shortcut_editor test_session_window_wiring sicnu_geo_rs test_workbench_full_shell_lifecycle test_workspace_project_v3 test_theme_selector_parity -j2` → `ninja: no work to do.` / exit 0。
- 合并契约套件：`QT_QPA_PLATFORM=offscreen ctest -R 'test_autosave_store|test_crash_record|test_recovery_dialog|test_safe_mode|test_recent_projects|test_start_page_dialog|test_shortcut_editor|test_session_window_wiring' -j1 --output-on-failure` → **100% passed (44)**，exit 0。
- 分项：A 6/6；B 18/18；C 11/11；D 5/5；窗口接线 4/4。
- 诊断包：`rg -n 'crash-record' src/app/diagnostics_bundle.cpp` → 3 处命中，exit 0。
- 资源：最终重建全程 `-j2`；`/tmp/sr_build11_resources.log` 记录 load 峰值低于 16 核阈值的 1.5×，编译器/链接进程 RSS 峰值约 2.4 GiB，未触发降并发。
- 翻译：`python scripts/check_translation_freshness.py --repo-root .` → `FRESHNESS GATE: PASS (unfinished=0<= 0, new messages=0)`，exit 0。
- gate 8：`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → `0`（grep 无匹配 exit 1，符合预期）。
- gate 9：GOAL.md 五词 grep 计数 → `0`（grep 无匹配 exit 1，符合预期）。
- 存在性断言：两条 runbook 命令均无输出、exit 0（无 `MISSING:`）。

## OUT_OF_SCOPE-04：基线主题 parity gate 失败

`test_theme_selector_parity` 在 `origin/master` 上即失败：测试要求精确选择器 `#rsRibbonQat`，基线 `resources/styles.qss` / `resources/styles-dark.qss` 均只有 `#rsRibbonQatBrand` 与 `#rsRibbonQatSep`。本 track 未修改这两份 QSS（`git diff --quiet origin/master -- resources/styles.qss resources/styles-dark.qss` → exit 0）。独立基线 worktree 实跑同一二进制：3/4 通过、同一 `#rsRibbonQat` 断言失败（exit 42）。修复超出 GOAL 写范围，Completion gate 6 因此不能宣称 100% green；PR_BODY 顶部已按 P0 (out of scope) 标注。

## OUT_OF_SCOPE-05：既有 InspectorHost 析构顺序缺陷

`InspectorHost` 无显式析构；成员 `m_sections` 先于基类 `QWidget` 销毁，而 `QWidget` 随后删除 section 子对象，`QObject::destroyed` 回调仍调用 `m_sections.removeAll()`，形成已析构 QList 的写访问。full-shell 多窗口/空 shell 用例因此出现 `corrupted size vs. prev_size` / `corrupted double-linked list` / SIGABRT 或挂起。本 track 的窗口接线测试在夹具析构中、宿主仍存活时显式删除 sections 规避；生产修复需改 `src/app/workbench/inspector_host.*`，超出 GOAL 写范围。

回归对照（独立 `origin/master` worktree，同一编译器/预设）：

- `test_workspace_project_v3`：本 track 9/9 通过（154 assertions）。
- full-shell 单次 CTest：10/14 通过；Save As、right workbenches、UI scale 三项在逐用例隔离重跑中通过，UI scale 在基线单独运行也通过（344 assertions）；saved-layout 在本 track 与基线均单独通过。
- `work panels share control sizing...`：本 track 与基线均在同一 `fontId >= 0` 断言失败（`QFontDatabase::addApplicationFont` 返回 -1），确认既有。
- full-shell 整套重复运行仍出现 Designer/UI-scale 挂起或堆损坏，符合上述既有析构缺陷的偶发特征；不将其误报为本 track 的确定性回归。

## Phase 8 gate 执行发现（2026-12-21）

- **#gate-F-01（P1，已 fixed）**：`RecoveryDialog::onRecover` 把 `RecoveryContext::sidecarProjectPath`（源工程路径）直接当作 autosave 副本路径，导致“恢复”打开源文件、“另存为”复制源文件。改为 `AutosaveStore::sidecarProjectPathFor(source)` 派生 `<source>.sicnu-autosave/project.qgs`；恢复、源缺失另存为、覆盖既有目标三条用例均复证。
- 测试夹具修正：恢复用例创建真实源工程；诊断用例先 `show()` 父对话框；起始页星号用 `QStringLiteral`（`QLatin1String` 不能表示 ★）；快捷键清键后模拟新进程从出厂绑定启动；窗口 autosave 用例按 full-shell 顺序先建窗口再进入工程 I/O。
- 窗口接线用例使用 `QgsApplication`（真实 canvas/CRS 栈需要它）。空 normal shell 拆毁会触发既有 `InspectorHost` 析构 bug（成员 QList 先于 QWidget 子对象销毁，destroyed 回调修改已析构列表）；测试夹具在宿主存活时显式删除 sections，安全规避该范围外缺陷后，normal/safe-mode 对照与 autosave 两项接线全部稳定通过（4/4）。
- 构建接线修正：`test_start_page_dialog` 链接 `Qt6::Test`；`test_session_window_wiring` 链接 `exprs_sdk` 以获得 `exprs/plugin_registry.h` 搜索路径；起始页测试设置与生产一致的 org/app identity。
- Ninja 事故：多次失败构建使 `.ninja_deps` 出现 truncated trailing record，后续 CMake 构建进入 `premature end of file; recovering` 并重编译依赖闭包；全程维持 `-j2`，资源日志见 `/tmp/sr_build*_resources.log`。

## 收尾报告

（仅 runbook 第 10 步触发时填写）
