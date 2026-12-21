# GOAL — 02 · 增加功能：工程自动保存 · 崩溃恢复与安全模式 · 最近工程与起始页 · 快捷键编辑器

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/feature-session-resilience-202612` (worktree `../exp-rs-feature-session-resilience-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `src/app/session/autosave_store.{h,cpp}`（新，Qt-free 核心）、`src/app/session/crash_record.{h,cpp}`（新）、`src/app/session/recent_projects.{h,cpp}`（新）、`src/app/session/start_page_dialog.{h,cpp}`（新）、`src/app/session/recovery_dialog.{h,cpp}`（新）、`src/app/session/shortcut_editor_dialog.{h,cpp}`（新）、`src/app/main.cpp`（仅启动序列接线：崩溃标记、恢复检测、安全模式开关）、`src/app/main_window.cpp`、`src/app/main_window_project.cpp`（自动保存触发与工程打开/保存钩子）、`src/app/main_window_menus.cpp`（最近工程菜单、快捷键编辑器动作）、`src/app/main_window_misc.cpp`（偏好项）、`src/app/CMakeLists.txt`、`src/app/diagnostics_bundle.cpp`（仅加入崩溃记录成员）、`src/app/notification_center.cpp`（仅恢复/安全模式通知写入）；`tests/**`（对应测试与注册）；`resources/translations/*.ts`；`docs/ui-architecture.md`、`docs/development/session-resilience.md`（新）；`.planning/feature-session-resilience-202612/`
> **Read-only:** `src/agent/**`（副驾驶与 Pi 运行时 → 03/04；安全模式对 Pi 后端的影响只通过既有后端选择偏好生效）；`src/processing/framework/**`（→ 04/05）；`src/core`、`src/gui`；`.github/workflows/**`
> **Baseline captured:** 2026-12-20 · `origin/master` = `07758c42c`（2026-12-18）· open PRs 0 · open issues 0

## Mission

桌面端目前没有任何"出事之后还能接着干"的机制。在 `origin/master` 上：`git grep -l -i 'recentProjects|recent_projects|RecentProjects' -- src/app` 为 0 文件；`crashreporter|safemode|safe_mode` 为 0；`autosave|auto_save|recoveryFile` 为 0；`QKeySequenceEdit|shortcuteditor` 为 0。也就是说：应用崩溃或被强杀后，未保存的工程改动全部丢失，下次启动没有任何提示；用户无法安全地以"关掉插件与 Pi 后端"的方式启动来定位问题；最近打开过的工程没有入口；快捷键不可查看与修改。与此同时，通知中心（`NotificationCenterDock`）与一键诊断包（`doctor bundle`）在第四波已经落地，正好可以作为恢复提示与崩溃记录的落点。

做完之后：工程自动保存（默认每 120 s 写一次 sidecar，干净退出即清除）；崩溃记录与恢复对话框（启动时检测未干净退出 → 恢复 / 丢弃 / 查看诊断三选一，崩溃记录进入诊断包）；一次性安全模式（禁用插件、Pi 后端回退 Native、远端数据源离线）；最近工程列表（≤ 20，缺失文件标记）与起始页（新建 / 打开 / 最近 / 快速体检）；快捷键编辑器（查看、搜索、修改、冲突检测、恢复默认，持久化）。全部双语、离屏可测。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 07758c42c..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 中关于启动期加载器、Qt 槽与线程的发现（自动保存与崩溃捕获不得复刻同类缺陷）；`docs/ui-architecture.md`、`src/app/design_tokens.h`、`docs/agents/goal-template.md`；`.agents/AGENTS.md`。
5. 接口盘点写入 BASELINE.md：`src/app/main.cpp` 的启动序列（插件加载、Pi 后端选择、远端源初始化的位置）；`main_window_project.cpp` 的工程读写入口与可序列化状态；QGIS 工程文件写入 API（`QgsProject::write` / `writeProjectFile`）；`src/app/diagnostics_bundle.cpp` 的成员注册方式；`src/app/notification_center.cpp` 的写入接口；`QAction` 快捷键的注册位置（菜单与工具栏）；`preferences/` 键的读写方式。
6. 落盘 `.planning/feature-session-resilience-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/feature-session-resilience-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对启动序列与四项能力的现状；输出与开放 PR 的重叠）；#2 = Phase 6 对抗审查（自动保存的线程与并发写、sidecar 损坏处理、信号处理器内的异步信号安全、恢复对话框被绕过、安全模式是否真的关闭了插件与 Pi 后端、快捷键持久化的注入与冲突）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + `docs/ui-architecture.md` + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/feature-session-resilience-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 四个工作包先写离屏/夹具测试 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 自动保存、崩溃记录、最近工程作为 Qt-free 核心；对话框只做薄适配 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：sidecar 命名 `<工程文件名>.sicnu-autosave/`（目录内 `state.json`）；记录 schema：`sicnu.autosave/1`（savedAtMs、源工程路径、状态摘要）、`sicnu.crash-record/1`（buildId、signal、crashedAtMs、最近通知 ≤ 20 条、最近任务 ≤ 20 条）、`sicnu.recent-projects/1`（path、openedAtMs、pin）；快捷键持久化 `preferences/shortcuts/<action-objectName>`。
2. **失败项处置**：sidecar 损坏或版本不符 → 不恢复，提示"自动保存已损坏"并保留文件；自动保存写入失败 → 通知中心记一条 warning，不弹模态框；崩溃记录写入失败 → 静默跳过（崩溃路径上不得再抛错）；恢复时源工程文件已不存在 → 仅提供"另存为新工程"。
3. **命名/编号**：类 `AutosaveStore` / `CrashRecord` / `RecentProjects` / `StartPageDialog` / `RecoveryDialog` / `ShortcutEditorDialog`；dock objectName 不新增；CTest 名 `test_autosave_store`、`test_crash_record`、`test_recovery_dialog`、`test_safe_mode`、`test_recent_projects`、`test_start_page_dialog`、`test_shortcut_editor`；设计令牌只用 `SicnuUi::Tokens`；行为决策记录 `docs/adr/0212-session-resilience.md`（Phase 0 以 `ls docs/adr` 复核，撞号顺延）。
4. **资源与超时**：自动保存间隔默认 120 s（偏好可设 30–600 s，0 = 关闭）；单次自动保存 ≤ 2 s（超时记 warning）；崩溃记录写入 ≤ 1 s；起始页缩略图 ≤ 256 px。
5. **对外动作**：对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步；自动保存只写入工程所在目录的 sidecar；不上传任何崩溃记录。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖；崩溃捕获只用 POSIX signal / Windows `SetUnhandledExceptionFilter` 与 Qt 现有能力，不引入 breakpad。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 无自动保存 / 恢复文件 | `git grep -l -i -E 'autosave\|auto_save\|AutoSave\|recoveryFile' origin/master -- src/app` → 0 文件 |
| 无崩溃记录 / 安全模式 | `git grep -l -i -E 'crashreporter\|crash_reporter\|safemode\|safe_mode\|SafeMode' origin/master -- src/app` → 0 文件 |
| 无最近工程 | `git grep -l -i -E 'recentProjects\|recent_projects\|RecentProjects' origin/master -- src/app` → 0 文件 |
| 无快捷键编辑器 | `git grep -l -i -E 'QKeySequenceEdit\|shortcuteditor\|ShortcutEditor' origin/master -- src/app` → 0 文件 |
| 通知中心与诊断包已落地（可作落点） | `git grep -l -F 'NotificationCenterDock' origin/master -- src` → 1 文件；`git grep -l -F 'doctor bundle' origin/master -- src pi scripts cmake tests .github` → 6 文件 |
| 恢复语义先例（不重放工作） | `docs/development/pi-product-agent/implementation-ledger.md` P3 段："恢复只初始化内存 SDK 并显示历史，不提交 prompt 或不重放原生任务" |
| UI 契约与令牌 | `docs/ui-architecture.md`；`src/app/design_tokens.h`（`test_theme_selector_parity`） |
| 启动期加载器的既有审查结论 | `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md`（"一个手改坏的 JSON 文件…就能让桌面应用启动即崩"） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 工程自动保存 | `AutosaveStore`（定时、原子写、干净退出清除、损坏检测）；偏好项；`test_autosave_store` |
| B | 崩溃恢复与安全模式 | `CrashRecord`（信号捕获、异步信号安全写入）；启动期未干净退出检测；`RecoveryDialog`（恢复 / 丢弃 / 查看诊断）；一次性安全模式（插件、Pi 后端回退 Native、远端源离线）；崩溃记录进诊断包；`test_crash_record`、`test_recovery_dialog`、`test_safe_mode` |
| C | 最近工程与起始页 | `RecentProjects`（去重、上限、缺失标记、固定）；`StartPageDialog`（新建 / 打开 / 最近 / 快速体检）；"启动时重新打开上次工程"偏好；`test_recent_projects`、`test_start_page_dialog` |
| D | 快捷键编辑器 | `ShortcutEditorDialog`（列出、搜索、修改、冲突检测、恢复默认）；持久化并在动作注册处应用；`test_shortcut_editor` |
| E | 文档与认证 | `docs/development/session-resilience.md`、`docs/ui-architecture.md` 条目、ADR；双语；CHANGELOG |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 启动序列与接口盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 72 |
| 2 | 工作包 B | 72 |
| 3 | 工作包 C | 64 |
| 4 | 工作包 D | 60 |
| 5 | 工作包 E | 26 |
| 6 | 交叉复核（3 只读子代理） | 18 |
| 7 | 复核发现修复 | 14 |
| 8 | Rebase + docs 同步 + PR | 12 |

## Completion gate

1. A：`QT_QPA_PLATFORM=offscreen ctest -R test_autosave_store -j1` → 100% passed（定时写入、原子性、干净退出清除、损坏 sidecar 不恢复）。
2. B：`ctest -R 'test_crash_record|test_recovery_dialog|test_safe_mode' -j1` → 100% passed（崩溃记录生成、三选一各一条、安全模式下插件与 Pi 后端关闭）；诊断包含崩溃记录 → `rg -n 'crash-record' src/app/diagnostics_bundle.cpp` → ≥ 1。
3. C：`ctest -R 'test_recent_projects|test_start_page_dialog' -j1` → 100% passed（上限滚动、缺失标记、四个入口各一条）。
4. D：`ctest -R test_shortcut_editor -j1` → 100% passed（修改、冲突检测、恢复默认、持久化往返）。
5. 既有启动与工程回归不受影响 → `ctest -R 'test_workbench_full_shell_lifecycle|test_workspace_project' -j1` → 100% passed。
6. 双语与令牌 → `python scripts/check_translation_freshness.py --repo-root .` → PASS；`ctest -R test_theme_selector_parity -j1` → 100% passed。
7. 未完成工作包显式列出 → PR_BODY.md 含"未完成工作包"节（可为空，但节必须存在）。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/feature-session-resilience-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/feature-session-resilience-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-feature-session-resilience-202612 -b zcode/feature-session-resilience-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/feature-session-resilience-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/feature-session-resilience-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/feature-session-resilience-202612 --title "feat(app): 工程自动保存、崩溃恢复与安全模式、最近工程与起始页、快捷键编辑器" --body-file .planning/feature-session-resilience-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
