# GOAL — 04 · 最新 Pi 结合（收口）：P4 真实采样与 P5 探针在本机实跑 · 默认后端切换

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-p4-p5-execution-and-default-flip` (worktree `../exp-rs-pi-p4-p5-execution-and-default-flip`, off `origin/master`)
> **Mode:** unattended long-running epic. Local build/test evidence only — never block on, trigger, or cite online CI. **启动顺序：在 03（`pi-sdk-1-8-integration`）合入后启动；若 03 未合入，则在 1.7.0 上执行并在证据中标注 SDK 版本。** 本 track 允许受控的真实模型调用；密钥只从环境变量读取，任何日志/证据文件不得含密钥、endpoint 或模型文本。本 track 产出 Windows ZIP 与截图证据，不发布到任何外部渠道。
> **Write scope:** `scripts/pi_p4_acceptance.py`、`scripts/pi_p5_release_probe.ps1`（仅在实跑暴露缺陷时修改；修改须附复现）、`scripts/stage_windows_application.ps1`、CMake 安装/CPack 规则（仅当搬迁验收暴露缺口）、`tests/test_python_agent_gui_delivery.cpp`（仅真实模型开关分支）、`tests/test_pi_p4_real_model.py`、`tests/test_agent_backend_default.cpp`（新）、默认后端常量所在文件（Phase 0 定位；若落在 05 的文件，仅改默认值一行并记 DECISIONS.md）、`src/agent/runtime/conversation_metrics.{h,cpp}`（仅当采样字段缺失）、`docs/development/pi-product-agent/{implementation-ledger.md,windows-packaging.md,model-validation.md}`、`.planning/pi-p4-p5-execution-and-default-flip/`
> **Read-only:** `pi/product-runtime/**`、`src/agent/runtime/pi_process.cpp`（→ 03）；`src/agent/llm_config_manager.*`（配置来源只读）；`src/app/main_window_*.cpp`
> **Baseline captured:** 2026-12-08 · `origin/master` = `2ce21996` · 3 open PRs #2262–#2264 · 上一波 #2254 的四项实跑全部 `not-executed`

## Mission

上一波 #2254 交付了 P4 验收驱动与 P5 发布探针的脚本，但 PR_BODY「未完成项清单」如实写着四项没有执行：P4 真实模型采样（需凭据环境变量 + 已装 stage 的 Windows 宿主）、P5 探针的 Windows 实际运行（需 pwsh ≥ 7.4 + MSVC/dumpbin + 已备三 stage）、Python 变化掩膜 oracle 在 Linux 宿主、以及依赖上述三项的默认后端切换（`not-executed`）。结果是：产品内 Pi 后端至今没有在当前 master 上完成过一次真实模型闭环，也没有一个 Windows 包通过过可见双语交付取证，Dock 默认仍是 Native——方案第 10 节的"P5 通过后切默认"一直无法触发。

本机已具备执行条件：pwsh 7.6.10（≥ 7.4）、`vswhere.exe` 存在（MSVC 工具链可定位）、`scripts/prepare_pi_runtime.py` 等准备脚本在仓库内；唯一缺的是真实模型密钥（沙箱环境当前无 `STEPFUN_API_KEY`，变量名以 `llm_config_manager` 的读取为准）。

做完之后：三 stage（Node / Python / Pi）按既有脚本在本机备齐并记录 receipt；`pi_p5_release_probe.ps1` 在本机**真实跑完**（Release 构建 → staging → ZIP → 搬迁到含空格与中文的仓库外路径 → 清空 PATH 中的系统 Node/npm/Python → 冷启动 → 离屏双语 NDVI 交付 → 截图 + JSON），验收矩阵"离线·搬迁 / 结果界面 / 双语"三行各有命令 + 退出码 + 截图；若密钥存在，P4 真实采样 ≥ 3 次（中英文）并记录首 token 延迟 / 总时长 / token 用量 / 费用 `unpriced`，否则 `not-executed` 并写明所需变量名；**默认后端切换仅在 P5 三行全过且 P4 `accepted` 时执行**（Native 保留为可选项，偏好键迁移周期内不删除），否则默认值不变并在台账如实标注。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 2ce21996..origin/master` 粘入 BASELINE.md；确认 03 状态（`rg -n '1\.8\.0' src/agent/runtime/pi_process.cpp`），记 DECISIONS.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；仍失败才改用无认证 REST。两者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9–10 节（验收矩阵全文粘入 BASELINE.md）；`docs/development/pi-product-agent/implementation-ledger.md`（P4/P5 行与 #2254 后的记录）、`windows-packaging.md`、`model-validation.md`；`.planning/pi-p4-p5-acceptance-default/{PR_BODY.md,REVIEW_LOG.md,DECISIONS.md}`（四项 not-executed 的原因与 P1 修复记录）。
5. 本机前置自检写入 BASELINE.md：`$PSVersionTable.PSVersion`、`vswhere.exe -latest -property installationPath`、`Get-Command dumpbin`（经 MSVC 环境导入后）、三个 stage 目录是否存在、密钥变量名（从 `src/agent/llm_config_manager.h` 读出）与是否存在（`Test-Path Env:<name>`，不打印值）。
6. 默认后端常量定位：`rg -n -i 'Native' src/agent/agent_copilot_dock_widget.cpp src/app/preferences*`，记入 BASELINE.md。
7. 落盘 `.planning/pi-p4-p5-execution-and-default-flip/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-p4-p5-execution-and-default-flip/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成项清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对前置自检结果与 #2254 的四项原因；输出与开放 PR / 03 / 05 的重叠）；#2 = Phase 6 对抗审查（脱敏：报告/日志/截图是否泄漏密钥、endpoint、模型文本；探针是否真的隔离系统 Node/npm/Python；P5 通过是否可能来自环境残留而非包内容；默认切换回退是否可达）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 验收矩阵逐行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`；Release 包按 `windows-packaging.md` 既有流程). `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows. Log CPU/RSS every 60 s during builds. Release 全量构建在本 track 内只执行一次（Release `ENABLE_TESTS=OFF` 以保留增量缓存，台账既有约束）；回归用同一构建的 Debug 测试目标。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；真实模型驱动为显式开关的测试（默认跳过）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 探针实跑失败归因（包内容 vs 环境残留 vs 脚本）；真实模型偏离归因 | 1–4 |
| `.agents/skills/tdd/SKILL.md` | 默认切换先写失败测试；探针脚本修改先写复现 | 4–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：不变量以方案第 9 节为准；指标字段以 `agent.run.metrics` 既有 schema 为准；证据命名沿用台账惯例 `build-logs/pi-p5-<日期>-<sha>/*.{json,png,log}` 与 `build-logs/pi-p4-real/*.json`（脱敏）；截图用 Qt `QWidget::grab()` 离屏生成。
2. **失败项处置**：探针某步失败 → 先判"脚本缺陷 / 包内容缺陷 / 环境残留"，脚本缺陷可改（附复现），包内容缺陷修 staging/CMake 安装规则（≤ 40 行），环境残留记录并以更严格隔离复跑；P5 任一行不通过 → 默认值不变；真实采样单次失败最多重试 3 次，3 次失败 → P4 `failed`；无密钥 → P4 `not-executed` 并写出所需变量名。
3. **命名/编号**：脚本参数不变（`pi_p4_acceptance.py --language en|zh_CN --runs N --real`；`pi_p5_release_probe.ps1 -Prefix -Language -OutDir`）；测试 `test_pi_p4_real_model`（默认 skip）、`test_agent_backend_default`。
4. **资源与超时**：真实模型单次 ≤ 15 分钟、采样串行、间隔 ≥ 10 s、总采样 ≤ 6 次；Release 构建 ≤ 90 分钟；搬迁校验 ≤ 15 分钟；冷启动 ≤ 120 s；离屏交付 ≤ 15 分钟。
5. **对外动作**：允许向配置的模型端点发起请求（仅产品既有配置来源）；三 stage 准备允许访问 npm registry / Python 包源（`--ignore-scripts`，按既有准备脚本的锁定清单）；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步；不发布、不上传 ZIP；报告与日志脱敏后再写盘。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；SDK 行为问题交 03。
7. **依赖新增**：无。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| #2254 已合入但四项实跑 not-executed | `git log --merges` → `Merge PR #2254 from zcode/zcode/pi-p4-p5-acceptance-default`（2026-12-03）；`.planning/pi-p4-p5-acceptance-default/PR_BODY.md` "未完成项清单（如实声明）"：P4 真实采样、P5 探针 Windows 实跑、Linux oracle、默认切换 |
| 探针从未执行过，fails-loud | 同 PR_BODY "复核"节："4 个 P1（全部集中于 P5 探针脚本——从未执行、全部 fails-loud 不产生假通过…）全部 fixed" |
| 默认仍为 Native | `docs/development/pi-product-agent/implementation-ledger.md` 首段（P5 通过后才切默认） |
| 本机前置：pwsh 7.6.10、vswhere 存在、无密钥变量 | `$PSVersionTable.PSVersion` → 7.6.10；`Test-Path 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'` → True；`Test-Path Env:STEPFUN_API_KEY` → False（沙箱） |
| P5 定义与 Release 约束 | 台账阶段表 P5 行；P4 段 "Release 测试缓存原本关闭 `ENABLE_TESTS=OFF`" |
| 验收矩阵 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9 节 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 前置与三 stage | 自检表；按既有脚本备齐 Node / Python / Pi stage；receipt 记录 |
| B | P5 实跑 | 探针真实运行（≤ 3 次复跑）；失败归因与修复；三行取证（命令 / 退出码 / 截图） |
| C | P4 实跑 | 夹具路径验证 → 有密钥则真实采样 ≥ 3 次（中英文）→ 脱敏报告；无密钥则 `not-executed` + 所需变量名 |
| D | 默认切换（条件）与台账 | 条件满足 → 默认 Pi + Native 回退 + `test_agent_backend_default`；否则默认值不变；台账 P4/P5 行、`windows-packaging.md` 探针节 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 前置自检 + 密钥探测 + 默认常量定位 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A：三 stage 准备 | 50 |
| 2 | 工作包 B：P5 实跑、归因、复跑 | 60 |
| 3 | 工作包 C：P4 夹具 / 真实采样 | 50 |
| 4 | 工作包 C 续：脱敏复核 + 报告 | 40 |
| 5 | 工作包 D：默认切换（条件）+ 台账 + 文档 | 38 |
| 6 | 交叉复核（3 只读子代理） | 24 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 8 |

## Required planning files

`.planning/pi-p4-p5-execution-and-default-flip/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含自检表、验收矩阵表）· `DECISIONS.md` · `EVIDENCE.md`（含 `P4-REAL` 节与矩阵逐行表）· `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 三 stage 备齐 → EVIDENCE.md 记录每个 stage 的准备命令、退出码与 receipt 路径。
2. P5 探针真实运行 → `pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-<sha>` 退出码 ∈ {0, 2}（2 = 验收项失败但报告完整）；报告 JSON 含 `path_isolated: true`、`system_node_found: false`、`system_python_found: false`。
3. 验收矩阵三行每行有命令 + 退出码 + 截图路径 → EVIDENCE.md 表中三行均非空，截图文件存在。
4. P4 终态显式 → EVIDENCE.md `P4-REAL` 节含 `status: accepted | failed | not-executed` 之一；`accepted` 时附 ≥ 3 次采样（含 `cost: unpriced` 与 token 用量）；`not-executed` 时写明所需变量名。
5. 脱敏断言 → `rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/pi-p4-p5-execution-and-default-flip/EVIDENCE.md build-logs/pi-p4-real/ build-logs/pi-p5-*/` → 0 命中（检查命令自身除外）。
6. 默认切换与验收结果一致 → P5 三行全过且 P4 `accepted`：`QT_QPA_PLATFORM=offscreen ctest -R test_agent_backend_default -j1` → 100% passed（默认 Pi 且可切回 Native）；否则默认常量未改且 EVIDENCE.md 写明 `default-flip: not-executed` 与原因。
7. 台账 P4/P5 行更新且与证据一致 → `rg -n 'P4|P5' docs/development/pi-product-agent/implementation-ledger.md` → 含 2026-12-08 的结论行。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-p4-p5-execution-and-default-flip/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-p4-p5-execution-and-default-flip/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-p4-p5-execution-and-default-flip -b zcode/pi-p4-p5-execution-and-default-flip origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-p4-p5-execution-and-default-flip/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/pi-p4-p5-execution-and-default-flip`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/pi-p4-p5-execution-and-default-flip --title "feat(pi): P5 发布探针与 P4 真实采样实跑取证，达标后默认后端切换" --body-file .planning/pi-p4-p5-execution-and-default-flip/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、Release 构建失败且不可归因于本 track 改动、三 stage 无法备齐）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
