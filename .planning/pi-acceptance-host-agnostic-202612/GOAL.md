# GOAL — 03 · 最新 Pi 结合（收口）：P4/P5 验收的宿主无关化 · 本地模型服务行实跑 · Linux 形态发布探针 · Windows 证据通道

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-acceptance-host-agnostic-202612` (worktree `../exp-rs-pi-acceptance-host-agnostic-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **任何宿主都必须出 PR**：宿主无关的工作包在 Linux/Windows 上都执行；仅 Windows 可执行的部分在非 Windows 宿主上记 `not-executed` 并交付可被 Windows 作业或本机运行的脚本。Local build/test evidence only — never block on, trigger, or cite online CI. 本 track 允许向**本地** OpenAI 兼容服务发起请求；真实云端模型采样仅在有凭据时执行，密钥只从环境变量读取，任何日志/证据文件不得含密钥、endpoint 或模型文本。本 track 产出安装包与截图证据，不发布到任何外部渠道。
> **Write scope:** `cmake/SicnuTestEnv.cmake`（仅打包 Python 运行时的 ctest 验证入口）；`scripts/pi_p4_acceptance.py`（本地模型服务驱动路径）、`scripts/pi_p5_release_probe.sh`（新，Linux 形态）、`scripts/pi_p5_release_probe.ps1`（仅与 `.sh` 对齐报告 schema）、`scripts/ci/prepare_managed_env.sh`（仅 Pi/Python stage 的版本同步，如需）；`pi/product-runtime/test/fixtures/openai_server_acceptance.mjs`（新：验收用本地服务夹具）、`tests/test_python_agent_gui_delivery.cpp`（仅受管 Python 路径来源）、`tests/test_pi_p5_probe_schema.cpp`（新）、`tests/test_agent_backend_default.cpp`、默认后端常量所在文件（Phase 0 定位；若落在 04/05 的写范围，仅改默认值一行并记 DECISIONS.md）；`.github/workflows/platform-tests-optin.yml`（仅新增 `pi-p5-release-probe` dispatch 作业）、`.github/workflows/pi-runtime.yml`（仅复用其 stage 准备步骤，如需）；`docs/development/pi-product-agent/{implementation-ledger.md,windows-packaging.md,model-validation.md}`、`docs/ci/queue-governance.md`（仅新增作业一段）；`.planning/pi-acceptance-host-agnostic-202612/`
> **Read-only:** `pi/product-runtime/*.mjs`（除新增夹具）、`src/agent/runtime/pi_*`、`scripts/prepare_pi_runtime.py`；`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`（→ 05）；`src/app/main_window_*.cpp`；`.github/workflows/ci.yml`（→ 06）
> **Baseline captured:** 2026-12-20 · `origin/master` = `07758c42c`（2026-12-18）· open PRs 0 · 产品 Pi SDK 1.10.0 = npm latest 1.10.0

## Mission

产品运行时已与上游同版（`src/agent/runtime/pi_process.cpp:265`、`:561` 握手钉 1.10.0，npm `latest` 仍为 1.10.0），验收夹具的版本硬编码也已由 #2582 解耦。Pi 产品化唯一未闭合的是验收本身，而且它已经连续三波没有完成：

- #2324（第三波）在 Linux 宿主执行：P5 Windows 探针 `not-executed`，P4 真实采样五项前置全缺，验收矩阵"SDK 与模型兼容"行的**本地 OpenAI 兼容服务**驱动也是 `not-executed`，Python 变化掩膜 GUI 四组合被 `SicnuTestEnv.cmake`（#730）钉值阻塞。
- 第四波 04 把自己限定为"只能在 Windows 宿主执行"，而执行主机是 Linux——结果它在宿主硬门处停止，**没有产生任何 PR 或分支**（`git branch -r | grep p4-p5-windows-host` 为空）。

所以默认后端仍是 Native，方案第 10 节的"P5 通过后切默认"从未被触发。本 track 换一种做法：把能在 Linux 宿主完成的验收全部真实做完并出 PR——用仓库已有的 OpenAI 兼容服务夹具（`pi/product-runtime/test/fixtures/openai-server.mjs`）驱动真实 Pi loop 补齐"SDK 与模型兼容"行；用 `.sh` 形态的发布探针在 Linux 本机完成"构建 → 打包 → 搬迁到含空格与中文的路径 → PATH 隔离 → 冷启动 → 离屏双语交付 → 截图与报告"；解除 #730 后在本机实跑 GUI 四组合；再为 Windows 增加一条不需要本机执行的证据通道（`platform-tests-optin.yml` 的 dispatch 作业，上传报告与截图为 artifacts）。默认切换仍然只认 Windows 证据 + P4 结论，条件不满足就如实标注。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 07758c42c..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9–10 节（验收矩阵全文粘入 BASELINE.md）；`docs/development/pi-product-agent/implementation-ledger.md`、`windows-packaging.md`、`model-validation.md`；`.planning/pi-p4-p5-execution-and-default-flip/{PR_BODY.md,EVIDENCE.md}`（未完成项、O2 的 #730 归因、Phase 3 bonus 的两次复现）；`.planning/pi-sdk-1-10-and-fixture-sync/PR_BODY.md`（夹具解耦现状与遗留）。
5. #730 现状核对写入 BASELINE.md：`cmake/SicnuTestEnv.cmake` 中 `SICNU_PYTHON_EXECUTABLE` / `SICNU_TEST_PYTHON_EXECUTABLE` 的全部出现位置与语义（是缓存变量、普通变量还是 option），以及 `ctest` 实际读取的值。
6. 本机前置自检写入 BASELINE.md：宿主平台与编译器、三个 stage 目录是否存在、`pwsh` 是否可用、密钥变量名（从 `src/agent/llm_config_manager.h` 读出）与是否存在（只判断存在性，不打印值）、默认后端常量位置、`.github/workflows/platform-tests-optin.yml` 的现有输入与作业。
7. 落盘 `.planning/pi-acceptance-host-agnostic-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-acceptance-host-agnostic-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（核对 #730 语义、三份前序台账的未完成项与本文工作包的对应；输出与开放 PR 的重叠）；#2 = Phase 6 对抗审查（脱敏：报告/日志/截图是否可能含密钥、endpoint、模型文本；探针是否真的隔离了系统 Node/npm/Python；本地服务夹具是否会伪装成真实模型结论；Windows 作业是否可能把失败包装成通过）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 验收矩阵逐行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions as a pass/fail gate. Local evidence only → `.planning/pi-acceptance-host-agnostic-202612/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed. 新增的 Windows 作业在本 track 内不触发；其 YAML 只做静态校验。
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`；发布形态按 `windows-packaging.md` 与 `scripts/stage_windows_application.ps1` 的既有流程取其平台无关步骤). `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 发布构建在本 track 内只执行一次；回归用同一构建的测试目标。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；真实云端采样为显式开关（默认跳过）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | #730 解除后 GUI 四组合失败归因；探针某步失败的归因（包内容 / 环境残留 / 脚本） | 1–4 |
| `.agents/skills/tdd/SKILL.md` | 报告 schema 一致性测试先红后绿；默认切换先写失败测试 | 2–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突 | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：不变量以方案第 9 节为准；指标字段以 `agent.run.metrics` 既有 schema 为准；探针报告 schema `sicnu.pi-p5-report/1` 由 `.ps1` 与 `.sh` 共用（字段、退出码语义一致：0 全过、2 验收项失败但报告完整、3 宿主不支持）；证据命名沿用台账惯例 `build-logs/pi-p5-<日期>-<sha>/*.{json,png,log}` 与 `build-logs/pi-p4-real/*.json`（脱敏）。
2. **失败项处置**：探针某步失败 → 先判"脚本缺陷 / 打包内容缺陷 / 环境残留"，脚本缺陷可改（附复现），打包内容缺陷修 staging / 安装规则（≤ 40 行），环境残留记录并以更严格隔离复跑；本地模型服务驱动失败且根因在产品 wrapper → 修复并在台账记录，根因在 SDK → 标 `blocked-upstream`；无云端凭据 → 真实采样 `not-executed` 并写出所需变量名；非 Windows 宿主 → Windows 行 `not-executed`。
3. **命名/编号**：脚本 `scripts/pi_p5_release_probe.sh`（`--prefix --language --out-dir`）；夹具 `pi/product-runtime/test/fixtures/openai_server_acceptance.mjs`；测试 `test_pi_p5_probe_schema`、`test_agent_backend_default`（沿用）、`test_pi_p4_real_model`（沿用，默认 skip）；Windows 作业名 `pi-p5-release-probe`（仅 `workflow_dispatch`）。
4. **资源与超时**：发布构建 ≤ 90 分钟；搬迁校验 ≤ 15 分钟；冷启动 ≤ 120 s；离屏交付 ≤ 15 分钟；GUI 四组合单次 ≤ 10 分钟；本地服务驱动的 Pi loop 采样 ≤ 6 次、每次 ≤ 5 分钟。
5. **对外动作**：允许访问 npm registry / Python 包源备齐 stage（`--ignore-scripts`，按既有准备脚本的锁定清单）；本地模型服务只监听 `127.0.0.1` 随机端口；有凭据时允许向产品既有配置的端点发起请求；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步；不发布、不上传安装包；报告与日志脱敏后再写盘。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；桥接文件交 05。
7. **依赖新增**：不新增第三方依赖。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 产品 SDK 与上游同版（1.10.0） | `git grep -n -o -E 'QLatin1String\( "1\.[0-9]+\.[0-9]+" \)' origin/master -- src/agent/runtime/pi_process.cpp` → `:265`、`:561` 均为 `"1.10.0"`；npm registry `dist-tags.latest = 1.10.0`（2026-12-11） |
| 第四波 04 未产出 PR 或分支 | `gh pr list --state all --head zcode/pi-p4-p5-windows-host-execution` → 空；`git branch -r` 中无 `p4-p5-windows-host` |
| 第三波 04 的未完成项 | `.planning/pi-p4-p5-execution-and-default-flip/PR_BODY.md`："P5 探针的 Windows 实际运行：`not-executed`"、"P4 真实模型采样：`not-executed`"、"本地 OpenAI 兼容服务 not-executed"、"默认后端切换：`not-executed`" |
| GUI 四组合被 #730 阻塞 | 同 PR_BODY："受 `cmake/SicnuTestEnv.cmake:159-165`（#730）钉值与受管 env root 未预准备双重阻塞"；`git grep -n SICNU_TEST_PYTHON_EXECUTABLE origin/master -- cmake/SicnuTestEnv.cmake` → `:151 set(SICNU_TEST_PYTHON_EXECUTABLE "${Python_EXECUTABLE}" PARENT_SCOPE)` |
| 本地模型服务夹具已存在 | `git ls-tree -r --name-only origin/master -- pi/product-runtime/test/fixtures` → `openai-server.mjs` |
| P5 探针仅有 Windows 形态 | `git ls-tree -r --name-only origin/master -- scripts` → `pi_p5_release_probe.ps1`（无 `.sh`） |
| 默认仍为 Native | 同 PR_BODY："`agent_copilot_dock_widget.cpp` 默认值未改动；`test_agent_backend_default` 断言 native 默认 + 显式 pi/native 双向可达" |
| 可挂接的 dispatch 工作流 | `git show origin/master:.github/workflows/platform-tests-optin.yml`：`on: workflow_dispatch`，输入 `test_regex`、`targets`，含 `macos-test-tier` 作业 |
| 验收矩阵与默认切换规则 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9–10 节 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 解除 #730 与 GUI 四组合 | `SicnuTestEnv.cmake` 提供"打包运行时优先"的 ctest 验证入口；受管 env root 用 `scripts/ci/prepare_managed_env.sh` 预置；四组合在宿主机 ctest 实跑并记录所用 Python 路径 |
| B | "SDK 与模型兼容"行实跑 | `openai_server_acceptance.mjs`（多轮、流式工具参数、错误、usage、终态五类脚本化响应）驱动真实 Pi loop；脱敏报告；`model-validation.md` 更新 |
| C | Linux 形态发布探针 | `pi_p5_release_probe.sh` 与 `.ps1` 共用报告 schema（`test_pi_p5_probe_schema` 锁定字段）；本机真实跑完并取"离线·搬迁 / 结果界面 / 双语"三行证据 |
| D | Windows 证据通道 | `platform-tests-optin.yml` 新增 `pi-p5-release-probe`（`windows-latest`，dispatch 触发，上传报告与截图 artifacts，结论写入 job summary）；静态校验 + 文档 |
| E | 默认切换判定与台账 | 条件 = Windows 证据（本机实跑或该作业产物）+ P4 `accepted`；满足则默认 Pi 并保留 Native 回退，否则默认值不变；台账 P4/P5 行与 `queue-governance.md` 更新 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + #730 语义核对 + 前置自检 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A | 52 |
| 2 | 工作包 B | 58 |
| 3 | 工作包 C | 56 |
| 4 | 工作包 D | 50 |
| 5 | 工作包 E | 26 |
| 6 | 交叉复核（3 只读子代理） | 22 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 6 |

## Required planning files

`.planning/pi-acceptance-host-agnostic-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含自检表、验收矩阵表、#730 语义表）· `DECISIONS.md` · `EVIDENCE.md`（含 `P4-REAL` 节与矩阵逐行表）· `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. GUI 四组合实跑 → `QT_QPA_PLATFORM=offscreen ctest -R test_python_agent_gui_delivery -j1` → 100% passed；EVIDENCE.md 记录所用 Python 可执行文件路径（来自打包 stage）。
2. "SDK 与模型兼容"行有结论 → EVIDENCE.md 矩阵该行为 `passed`，附本地服务驱动的采样次数（≥ 3）与五类响应各被覆盖的断言；报告 `sdk.pi_version` == 1.10.0。
3. Linux 探针真实运行 → `bash scripts/pi_p5_release_probe.sh --language en --out-dir build-logs/pi-p5-<sha>` 退出码 ∈ {0, 2}；报告含 `path_isolated: true`、`system_node_found: false`、`system_python_found: false`、`executed: true`。
4. 报告 schema 一致 → `ctest -R test_pi_p5_probe_schema -j1` → 100% passed（`.sh` 与 `.ps1` 输出字段集合相同）。
5. Windows 作业就绪 → `python -c "import yaml; yaml.safe_load(open('.github/workflows/platform-tests-optin.yml', encoding='utf-8')); print('ok')"` → `ok`；`rg -n 'pi-p5-release-probe' .github/workflows/platform-tests-optin.yml` → ≥ 1；EVIDENCE.md 把 Windows 行标为 `passed`（有证据时）或 `not-executed`。
6. 脱敏断言 → `rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/pi-acceptance-host-agnostic-202612/EVIDENCE.md build-logs/pi-p4-real/ build-logs/pi-p5-*/` → 0 命中（检查命令自身除外）。
7. 默认切换与证据一致 → 条件满足：`ctest -R test_agent_backend_default -j1` → 100% passed（默认 Pi 且可切回 Native）；否则默认常量未改且 EVIDENCE.md 写明 `default-flip: not-executed` 与原因。
8. 台账更新 → `rg -n '2026-12-2' docs/development/pi-product-agent/implementation-ledger.md` → ≥ 1。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-acceptance-host-agnostic-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-acceptance-host-agnostic-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-acceptance-host-agnostic-202612 -b zcode/pi-acceptance-host-agnostic-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-acceptance-host-agnostic-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/pi-acceptance-host-agnostic-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/pi-acceptance-host-agnostic-202612 --title "feat(pi): P4/P5 验收宿主无关化——本地模型服务行实跑、Linux 形态发布探针、GUI 四组合与 Windows 证据通道" --body-file .planning/pi-acceptance-host-agnostic-202612/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、发布构建失败且不可归因于本 track 改动、stage 无法备齐）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
