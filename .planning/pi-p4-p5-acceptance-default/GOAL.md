# GOAL — 04 · 最新 Pi 结合：P4 真实模型验收 · P5 Windows 发布可见双语交付 · 默认后端切换

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-p4-p5-acceptance-default` (worktree `../exp-rs-pi-p4-p5-acceptance-default`, off `origin/master`)
> **Mode:** unattended long-running epic. Local build/test evidence only — never block on, trigger, or cite online CI. **启动顺序：在 03（`pi-sdk-1-7-integration`）合入或 rebase 到其之上之后启动。** 本 track 允许受控的真实模型调用；密钥只从环境变量读取，任何日志/证据文件不得含密钥、endpoint 或模型文本。本 track 产出 Windows ZIP 与截图证据，不发布到任何外部渠道。
> **Write scope:** `tests/test_python_agent_gui_delivery.cpp`（新增真实模型开关分支，仅新增）、`tests/test_pi_p4_real_model.py`（新）、`scripts/pi_p4_acceptance.py`（新）、`scripts/pi_p5_release_probe.ps1`（新）、`scripts/stage_windows_application.ps1`、CMake 安装/CPack 规则（仅当搬迁验收暴露缺口）、默认后端常量所在文件（Phase 0 定位；预计 `src/agent/agent_copilot_dock_widget.cpp` 或 `src/app/preferences*`——若落在 05 的文件，仅改默认值一行并记 DECISIONS.md）、`tests/test_agent_backend_default.cpp`（新）、`src/agent/runtime/conversation_metrics.{h,cpp}`（仅当 P4 采样字段缺失时新增字段，向后兼容）、`docs/development/pi-product-agent/{implementation-ledger.md,windows-packaging.md,model-validation.md}`、`.planning/pi-p4-p5-acceptance-default/`
> **Read-only:** `pi/product-runtime/**`、`src/agent/runtime/pi_process.cpp`、`src/agent/runtime/conversation_checkpoint_store.*`（→ 03）；`src/agent/llm_config_manager.*`（配置来源只读）；`src/app/main_window_*.cpp`
> **Baseline captured:** 2026-12-02 · `origin/master` = `c728cf9a` · 11 open PRs #2241–#2252（全部 fix/merge）· 43 open issues

## Mission

Pi 产品化台账的 P4 行是"历史候选版的只读模型调用通过，完整云端 NDVI 待验"：真实 StepFun 只完成过一次 `get_tool_schema` 只读查询，"模型提出并执行工具调用 → 审批 → Task Center 执行 → 资产提交 → 结果卡 → 指标记录"的完整闭环从未在当前 master 上验收；P4 已落地的只有采样代码（`agent.run.metrics`，固定字段、费用 `unpriced/null`），验证全部基于本地 SSE 夹具。P5 行是"当前 Windows 包的可见双语交付待验"，而方案第 10 节规定"P5 可见交付通过后才将 Pi 设为默认，并保留一个迁移周期的 Native 回退"；此前候选包的可见验收曾两次被主动停止（`stopped-for-review.txt`、`stopped-for-language-recovery-review.txt`）——审查发现问题后不让候选包"冒充发布结果"。

做完之后：`scripts/pi_p4_acceptance.py` 在中英文两种界面语言下驱动产品内 Pi 后端完成 NDVI 任务，断言方案第 9 节不变量（4×3 oracle：9 有效 / 4 变化、NoData 255、EPSG:32648、assetId、2 条输入血缘、`agent.run.metrics` 记录且费用 unpriced），采样 ≥ 3 次并记录首 token 延迟、总时长、token 用量；`scripts/pi_p5_release_probe.ps1` 从 Release 构建到 ZIP、搬迁到含空格与中文的仓库外路径、清空 PATH 中的系统 Node/npm/Python、冷启动、离屏驱动一次双语 NDVI 交付并保存截图与 JSON 报告；验收矩阵"SDK 与模型兼容 / 离线·搬迁 / 结果界面 / 双语"四行全部有命令 + 退出码 + 截图；全部通过时默认后端切为 Pi（Native 保留为可选项），否则默认值不变、PR 只含探针脚本与如实标注的台账。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline c728cf9a..origin/master` 全文粘入 BASELINE.md；确认 03 是否已合入（`rg -n '1\.7\.0' src/agent/runtime/pi_process.cpp`）；未合入则在 `origin/zcode/pi-sdk-1-7-integration` 上 rebase 或按 1.5.2 常量先执行（结果标注 SDK 版本）。
2. 开放 PR 清单：优先 `gh pr list --state open --limit 50 --json number,title,headRefName,files`；`gh auth status` 失败时改用无认证 REST：`Invoke-RestMethod 'https://api.github.com/repos/WindWang2/exp-rs/pulls?state=open&per_page=100'`。两者都失败 → 记 `UNDETERMINED`，按本地 `git log origin/master` 继续。
3. 与本文 Write scope 比对每个开放 PR 的改动文件；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9–10 节（验收矩阵全文粘入 BASELINE.md）；`docs/development/pi-product-agent/implementation-ledger.md` P4/P5 段（采样语义、费用 `unpriced`、两次停止记录、Release `ENABLE_TESTS=OFF` 约束、`build-logs/` 证据命名惯例）、`windows-packaging.md`、`model-validation.md`；`tests/test_python_agent_gui_delivery.cpp` 现有本地 SSE 夹具路径；`src/agent/llm_config_manager.h`（密钥读取方式）；`scripts/stage_windows_application.ps1` 全文。
5. 默认后端常量定位：`rg -n -i 'Native' src/agent/agent_copilot_dock_widget.cpp src/app/preferences*` 记入 BASELINE.md；密钥探测只检查环境变量是否存在（变量名从 `llm_config_manager` 读出；`Test-Path Env:<name>`），不打印值。
6. 落盘 `.planning/pi-p4-p5-acceptance-default/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-p4-p5-acceptance-default/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成项清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对 P4/P5 既有证据、采样字段、默认常量位置；输出与开放 PR / 03 / 05 的重叠）；#2 = Phase 6 对抗审查（脱敏：报告/日志/截图是否泄漏密钥、endpoint、模型文本；探针是否真的隔离系统 Node/npm/Python；断言是否因非确定性而脆弱；默认切换的回退是否可达）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 验收矩阵逐行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/pi-p4-p5-acceptance-default/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`；Release 包按 `windows-packaging.md` 既有流程). `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. Release 全量构建在本 track 内只执行一次（Release `ENABLE_TESTS=OFF` 以保留增量缓存，台账既有约束）；回归用同一构建的 Debug 测试目标。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；真实模型驱动为显式开关的测试（默认跳过，不计入常规套件失败）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 验收驱动先用本地 SSE 夹具跑绿再切真实端点；默认切换先写失败测试 | 1–5 |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 真实模型偏离归因（模型 vs wrapper）；搬迁/冷启动失败归因（包内容 vs 环境残留） | 2–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：不变量以方案第 9 节"SDK 与模型兼容 / 审批 / 结果界面 / 宿主权威 / NDVI / 双语 / 离线·搬迁"行为准；指标字段以 `agent.run.metrics` 既有 schema 为准；证据命名沿用台账惯例 `build-logs/pi-p5-<日期>-<sha>/*.{json,png,log}` 与 `build-logs/pi-p4-real/*.json`（脱敏）；截图用 Qt `QWidget::grab()` 离屏生成。
2. **失败项处置**：单次真实采样失败（未调用工具 / 超时 / 审批未出现）→ 记录脱敏事件，最多重试 3 次；3 次均失败 → P4 真实模型项 `failed`；任一 P5 验收项不通过 → 默认值不变；不为通过验收放宽任何 receipt/完整性门禁。
3. **命名/编号**：脚本 `scripts/pi_p4_acceptance.py`（`--language en|zh_CN --runs N --real`）、`scripts/pi_p5_release_probe.ps1`（`-Prefix -Language -OutDir`）；测试 `test_pi_p4_real_model`（默认 skip 除非 `SICNU_PI_P4_REAL=1`）、`test_agent_backend_default`；偏好键沿用既有键名。
4. **资源与超时**：真实模型单次运行 ≤ 15 分钟、采样串行、间隔 ≥ 10 s、总采样 ≤ 6 次；Release 构建 ≤ 90 分钟；搬迁校验 ≤ 15 分钟；冷启动 ≤ 120 s；离屏交付 ≤ 15 分钟。
5. **对外动作**：允许向配置的模型端点发起请求（仅产品既有配置来源）；不下载任何运行时（包内已有）；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步；不发布、不上传 ZIP；报告与日志脱敏后再写盘。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；SDK 行为问题交 03。
7. **依赖新增**：无。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| P4 待验：真实模型完整 NDVI；仅做过只读工具查询 | `docs/development/pi-product-agent/implementation-ledger.md` 阶段表 P4 行与 11-16 记录 |
| 指标采样已落地、费用 unpriced、无敏感字段 | 同文 P4 段："费用固定为 `unpriced/null`"；"统计只含固定状态和数值，不含 profile、endpoint、模型文本、工具内容或凭据" |
| P5 待验；默认仍为 Native；两次候选包被停止 | 同文阶段表 P5 行、首段、P4 段（`stopped-for-review.txt`、`stopped-for-language-recovery-review.txt`） |
| P5 定义与 Release 约束 | 同表 P5 行："在无系统 Node/npm/Python 环境下，使用当前包完成可见任务与资产交付"；P4 段："Release 测试缓存原本关闭 `ENABLE_TESTS=OFF`，开启会改变共享 `qgsconfig.h` 并使 1,920 个步骤失去增量缓存" |
| 验收矩阵与第 10 节默认切换规则 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9–10 节 |
| 四组合本地夹具验证已通过（295 断言） | 台账 P3 表："双语 Native/Pi 真实 Python GUI NDVI … 四组全部通过" |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | P4 验收驱动 | `pi_p4_acceptance.py`：配置探测（不打印值）、运行产品 Pi 后端、采集脱敏事件与 metrics、断言不变量、写 JSON 报告；`SICNU_PI_P4_REAL` 开关；默认 skip 的测试 |
| B | P4 采样与报告 | ≥ 3 次 × 中英文；首 token / 总时长 / token 用量 / 工具调用序列（仅 id）；`model-validation.md` 更新；无密钥时 `not-executed` |
| C | P5 发布探针 | `pi_p5_release_probe.ps1`：构建 → staging → ZIP → 搬迁 → 环境隔离 → 冷启动 → 离屏双语交付 → 截图 + JSON |
| D | 默认切换（条件）与台账 | 四行验收全过 → 默认 Pi + Native 回退 + `test_agent_backend_default`；否则默认值不变；台账 P4/P5 行更新；`windows-packaging.md` 增"探针"节 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 03 状态确认 + 密钥探测 + 默认常量定位 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A（夹具路径跑绿） | 54 |
| 2 | 工作包 B：真实采样（或 not-executed 记录）+ 脱敏复核 | 50 |
| 3 | 工作包 C：探针脚本 | 50 |
| 4 | 工作包 C 续：首次完整运行、失败项修复（仅限包内容/脚本）与复跑 | 46 |
| 5 | 工作包 D：默认切换（条件）+ 台账 + 文档 | 40 |
| 6 | 交叉复核（3 只读子代理） | 24 |
| 7 | 复核发现修复 | 10 |
| 8 | Rebase + docs 同步 + PR | 8 |

## Required planning files

`.planning/pi-p4-p5-acceptance-default/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含验收矩阵表）· `DECISIONS.md` · `EVIDENCE.md`（含 `P4-REAL` 节与矩阵逐行表）· `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 驱动在夹具路径通过 → `python scripts/pi_p4_acceptance.py --language en --runs 1`（无 `--real`）→ 退出码 0，报告含 4×3 oracle 断言通过行。
2. 真实模型项有明确终态 → EVIDENCE.md `P4-REAL` 节含 `status: accepted | failed | not-executed` 之一，`accepted` 时附 ≥ 3 次采样记录（含 `cost: unpriced` 与 token 用量）。
3. 脱敏断言 → `rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/pi-p4-p5-acceptance-default/EVIDENCE.md build-logs/pi-p4-real/ build-logs/pi-p5-*/` → 0 命中（检查命令自身除外）。
4. 探针可运行并产出报告 → `pwsh scripts/pi_p5_release_probe.ps1 -Language en -OutDir build-logs/pi-p5-<sha>` → 退出码 0 或 2（2 = 验收项失败，报告仍完整写出）；报告 JSON 含 `path_isolated: true`、`system_node_found: false`、`system_python_found: false`。
5. 验收矩阵四行每行有命令 + 退出码 + 截图路径 → EVIDENCE.md 表中四行均非空，截图文件存在。
6. 默认切换与验收结果一致 → 四行全过：`QT_QPA_PLATFORM=offscreen ctest -R test_agent_backend_default -j1` → 100% passed（默认 Pi 且可切回 Native）；任一未过：默认常量未改且 EVIDENCE.md 写明 `default-flip: not-executed`。
7. 台账 P4/P5 行更新且与证据一致 → `rg -n 'P4\|P5' docs/development/pi-product-agent/implementation-ledger.md` → 含 2026-12 的结论行。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-p4-p5-acceptance-default/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-p4-p5-acceptance-default/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-p4-p5-acceptance-default -b zcode/pi-p4-p5-acceptance-default origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-p4-p5-acceptance-default/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/pi-p4-p5-acceptance-default`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/pi-p4-p5-acceptance-default --title "feat(pi): P4 真实模型验收、P5 Windows 发布可见双语交付取证与默认后端切换" --body-file .planning/pi-p4-p5-acceptance-default/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、Release 构建失败且不可归因于本 track 改动）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
