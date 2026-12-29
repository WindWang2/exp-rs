# GOAL — 06 · 最新 Pi 结合：验收矩阵 partial 行补齐 · 四个已知后续项 · 需人工前置的两行变成"一条命令可完成"

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-acceptance-partial-rows-202612` (worktree `../exp-rs-pi-acceptance-partial-rows-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **任何宿主都必须出 PR**：宿主无关的工作包在 Linux/Windows 上都执行；仅 Windows 或仅凭据可执行的步骤在缺少前置时以 `not-executed` 如实标注，并交付"前置就绪后一条命令即可完成"的脚本。**不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 允许向本地 OpenAI 兼容服务发起请求；真实云端模型采样仅在有凭据时执行，密钥只从环境变量读取，任何日志/证据文件不得含密钥、endpoint 或模型文本。
> **Write scope:** `scripts/pi_p4_acceptance.py`（仅：为四个 partial 行新增可执行的检查步骤，并把结果并入矩阵 JSON；新增 `--row <name>` 只跑指定行）；`scripts/pi_p5_release_probe.sh`（仅：发布构建预算的宿主负载自适应——依据空闲内存与负载在 90–150 分钟之间取上限，并在报告中记录所取值与依据）；`scripts/pi_p5_release_probe.ps1`（仅：与 `.sh` 对齐报告字段）；`scripts/prepare_python_runtime.py`（仅：inventory 排除 `__pycache__` 与 `*.pyc`）；`scripts/dev/run_pi_windows_acceptance.ps1`（新：Windows 一键验收——备齐三 stage → `pi_p5_release_probe.ps1` → 输出矩阵 JSON）；`src/app/active_view_host.cpp`（仅 `displayAsset` 末尾统一 `canvas->refresh()` 一处）；`pi/README.md`（仅修正陈旧的版本叙述：r44 / 1.11.0 → 当前的 r46 / 1.12.0）；`pi/product-runtime/test/**`、`tests/test_pi_*`、`tests/test_pi_p4_preflight.py`、`tests/test_active_view_host_refresh.cpp`（新）；`docs/development/pi-product-agent/{implementation-ledger.md,acceptance-runbook.md,windows-packaging.md}`；`.planning/pi-acceptance-partial-rows-202612/`
> **Read-only:** `.github/workflows/**`；`vendor/pi/**`、`pi/product-runtime/*.mjs`（SDK 已是 1.12.0，本 track 不升级）；`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`；`src/app/**`（除 `active_view_host.cpp` 的一处）；默认后端常量（切换仍只认方案第 10 节的双条件，本 track 不切换）；`src/processing/CMakeLists.txt`、`src/app/CMakeLists.txt`、`cmake/SicnuDomains.cmake`（→ 02）
> **Baseline captured:** 2026-12-27 · `origin/master` = `12906c22f`（2026-12-27）· open PRs 0 · 产品 Pi SDK 1.12.0 = npm latest 1.12.0

## Mission

Pi 产品化的验收矩阵从未像现在这样接近闭合。第九波的 03（#2988）把 SDK 升到 1.12.0，给验收加了一条前置探测命令（`scripts/pi_p4_acceptance.py --preflight --json`，逐行报告结论、证据级别与所缺前置），把 Linux 形态的发布探针补齐到可执行，并写了一份验收手册。矩阵现在的状态是：

- **已 `passed`（7 行）**：SDK 与模型兼容、NDVI、结果界面、双语、依赖 / 许可，以及 #2988 表格中的若干行；
- **`partial`（4 行）**：默认行为收口、宿主权威 / 审批、取消·故障、回归——#2988 的原话是"各行剩余子项与基线相同…本 track 未扩大范围"；
- **`not-executed`（2 行）**：`P4 真实云端采样`（需要凭据——九个环境变量在执行主机上全部未设置）与 `离线 / 搬迁` 的 **Windows 形态**（执行主机是 Linux，没有 pwsh / MSVC）。

另有四个 #2988 明确留下的后续项：`ActiveViewHost::displayAsset` 在画布 extent 为空时不会自行调度渲染（建议在函数末尾统一 `canvas->refresh()`）；共享 Python 运行时的收据里混入了解释器启动时生成的 `__pycache__/*.pyc`，使 stage 对任何非 `-B` 的解释器运行都脆弱（#2988 自己就因此被收据完整性守卫拦截过一次）；`pi/README.md` 仍写着"r44 pins the current 1.11.0 CLI"；发布探针的 90 分钟构建预算在共享宿主争用下会被超出（那次是 104 分钟）。

这两行 `not-executed` 的性质与前面的不同：**它们缺的不是代码，而是执行主机上没有的两样东西——云端凭据和 Windows。** 默认后端的切换（方案第 10 节）依赖这两行，所以它们已经连续多波悬而未决。

做完之后：四个 partial 行各新增可执行的检查步骤并在本机得出 passed / partial 的如实结论（每行剩余子项数减少）；四个后续项修复并各有测试；Windows 一键验收脚本写好并做静态与语法自测（`-SelfTest`），使在任意一台 Windows 机器上"备齐三 stage → 跑探针 → 得到矩阵 JSON"成为一条命令；有云端凭据时执行真实采样，没有时把所需变量与获取方式写进 `--preflight` 输出与验收手册；矩阵 JSON 反映上述全部变化。默认后端是否切换取决于这两行是否转为 passed，本 track 不越过条件。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 12906c22f..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；重叠文件让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 9–10 节（验收矩阵全文与默认切换的双条件，粘入 BASELINE.md）；`docs/development/pi-product-agent/acceptance-runbook.md` 全文、`implementation-ledger.md` 的最新各节、`windows-packaging.md`；`.planning/pi-sdk-1-12-and-acceptance-closure-202612/{PR_BODY.md,EVIDENCE.md,DECISIONS.md}`（矩阵终态表、"如实披露的四起事故"——尤其 D17 的空证据事故与 D14 的"探针运行期禁 rebase"红线、「已知后续项」四条）。
5. **四个 partial 行的子项拆解**写入 BASELINE.md：对默认行为收口、宿主权威 / 审批、取消·故障、回归各行，从方案第 9 节的"必须观察到的结果"逐条列出子项，并标注每一子项在现有脚本（`pi_p4_acceptance.py`、`pi_p5_release_probe.sh`、`tests/test_pi_p5_visible_rows.cpp`）中是否已有对应的检查；没有的即为本 track 要补的步骤。
6. 本机前置自检写入 BASELINE.md：`python scripts/pi_p4_acceptance.py --preflight --json` 的完整输出（哪些行可执行、各缺什么）；宿主平台、`pwsh` 是否可用、三个 stage 是否齐备；云端凭据变量是否设置（只判断存在性，不打印值）。
7. 四个后续项的定位写入 BASELINE.md：`src/app/active_view_host.cpp` 中 `displayAsset` 的实现与 `setLayers` / `refresh()` 的早退条件；`scripts/prepare_python_runtime.py` 的 inventory 生成逻辑；`pi/README.md` 中陈旧的版本叙述行号；`pi_p5_release_probe.sh` 中构建预算的常量与守卫。
8. 落盘 `.planning/pi-acceptance-partial-rows-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-acceptance-partial-rows-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成项清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对四个 partial 行的子项拆解与前置自检结果）；#2 = Phase 6 对抗审查（P0/P1：新补的检查是否可能"空证据通过"——#2988 的 D17 正是首轮探针 passed 之后自查发现四张截图是同一张白底；截图与断言必须绑定到被测内容；脱敏——报告 / 日志 / 截图是否可能含密钥、endpoint、模型文本或用户目录；预算自适应是否可能被用来无限期等待；`__pycache__` 排除是否可能掩盖 stage 被篡改；`canvas->refresh()` 是否可能在析构后触发）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 方案第 9 节矩阵逐行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/pi-acceptance-partial-rows-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`) to build C++ 测试目标与探针所需的二进制；record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 发布构建在本 track 内至多一次；探针运行期间禁止 rebase（#2988 的 D14 红线）。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`; Node 侧 `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`；验收夹具 `python scripts/pi_p4_acceptance.py --language en --runs 1`（无 `--real`）；收尾运行 `bash scripts/local-gate.sh --fast`（要求退出码 0）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 每个新检查先制造一次"应失败"的情形证明它不是空证据 | 1–4 |
| `.agents/skills/diagnosing-bugs/SKILL.md` | partial 行子项在本机失败时的归因（产品缺陷 / 夹具 / 环境） | 1–3 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：矩阵以方案第 9 节为准；每行结论 ∈ {passed, partial, not-executed} 并注明证据级别（本机实跑 / fixture 级）；矩阵 JSON schema 沿用 `sicnu.pi-acceptance/1`（新增 `checks[]` 字段记录每个子项的结论与证据锚点，向后兼容）；构建预算上限 = 90 分钟 + 按宿主空闲内存与 1 分钟负载计算的延长量（上限 150 分钟），所取值与原始读数写入报告。
2. **失败项处置**：某子项在本机因缺 GPU、网络或仓库外数据无法执行 → 该子项 `not-executed` 并在前置输出中列出所缺项；新检查在"应失败"的负向实验中没有失败 → 该检查作废重写，不得保留；`canvas->refresh()` 的修改使既有上图用例行为变化 → 回退并把该后续项标 `needs-design-review`；Windows 一键脚本在非 Windows 宿主上 → 以 `-SelfTest`（参数解析、依赖步骤的存在性、报告 schema）与 `pwsh` 语法解析代替实跑，并记 `verified-on: static`；无云端凭据 → `P4 真实云端采样` 保持 `not-executed`，不改用本地服务冒充。
3. **命名/编号**：`python scripts/pi_p4_acceptance.py --row <name> [--json]`；Windows 一键脚本 `scripts/dev/run_pi_windows_acceptance.ps1`（参数 `-Root -SkipStage -Language`，支持 `-SelfTest`）；新测试 `tests/test_active_view_host_refresh.cpp`；不新增 ADR。
4. **资源与超时**：单行检查 ≤ 15 分钟；本地服务驱动的采样 ≤ 6 次、每次 ≤ 5 分钟；发布构建 ≤ 150 分钟（按第 1 条自适应）；搬迁校验 ≤ 15 分钟；冷启动 ≤ 120 s；离屏交付 ≤ 15 分钟。
5. **对外动作**：允许访问 npm registry 与 Python 包源备齐 stage（`--ignore-scripts`，按既有准备脚本的锁定清单）；本地模型服务只监听 `127.0.0.1` 随机端口；有凭据时允许向产品既有配置的端点发起请求；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步；不触发任何 dispatch 作业；报告与日志脱敏后再写盘。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；默认后端切换不在本 track。
7. **依赖新增**：不新增任何依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| SDK 已与上游同版 | PR #2988（已合入）：`pi/product-runtime/version.mjs` 与 `src/agent/runtime/pi_process.cpp` 升到 1.12.0；npm registry `dist-tags.latest = 1.12.0`（2026-12-25） |
| 矩阵终态 | PR #2988「验收矩阵终态」：SDK 与模型兼容、NDVI、结果界面、双语、依赖 / 许可为 `passed`；默认行为收口 / 宿主权威 / 审批 / 取消·故障 / 回归为 `partial`（"各行剩余子项与基线相同"）；P4 真实云端采样与"离线 / 搬迁"的 Windows 形态为 `not-executed` |
| 前置探测已存在 | PR #2988 工作包 B：`scripts/pi_p4_acceptance.py --preflight [--json]`（`sicnu.pi-acceptance/1`，恒 exit 0，逐行列出所缺前置与补齐命令；凭据变量 presence-only） |
| 四个已知后续项 | PR #2988「已知后续项」：`ActiveViewHost::displayAsset` 在画布 extent 为空时不调度渲染；Python 运行时收据含 `encodings/__pycache__/*.pyc`；`pi/README.md:27/101/166-180` 仍述 "r44 pins the current 1.11.0 CLI"；发布构建预算 90 min 在宿主争用下被超出（104 min） |
| 空证据事故的先例 | PR #2988「如实披露的四起事故」第 3 条："首轮探针 passed 之后自查发现空证据：四张画布截图字节相同的白底…重做 harness（真实面板、渲染等待、逐格 oracle），旧证据集作废保留" |
| 陈旧叙述仍在 | `pi/README.md:27`："…r44 pins the current 1.11.0 CLI"；`:166`："### Compatibility with Pi 1.11.0" |
| `displayAsset` 的位置 | `src/app/active_view_host.cpp:260`：`ActiveViewHost::displayAsset( sicnu::data::AssetId assetId, bool zoomToLayer )` |
| 默认切换的双条件 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 10 节：P5 可见交付通过后才将 Pi 设为默认，并保留 Native 回退；PR #2988："default-flip: not-executed（方案第 10 节双条件均不满足）" |
| 开放 PR | `gh pr list --state open` → 空 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | partial 行的子项检查 | 为四个 partial 行补齐缺失的检查步骤（各步骤先做负向实验）；`--row <name>`；矩阵 JSON 的 `checks[]`；本机实跑得出各行的如实结论 |
| B | 四个后续项 | `displayAsset` 末尾统一 `refresh()` + 离屏用例；`prepare_python_runtime.py` 的 inventory 排除 `__pycache__`；`pi/README.md` 版本叙述更新；探针构建预算的宿主自适应（含读数记录） |
| C | Windows 一键验收 | `scripts/dev/run_pi_windows_acceptance.ps1`（备齐三 stage → 探针 → 矩阵 JSON）；`-SelfTest`；非 Windows 宿主上以静态与语法自测验证 |
| D | 真实云端采样（有凭据时） | `--preflight` 列出所需变量；有凭据则采样 ≥ 3 次并脱敏记录；无则保持 `not-executed` |
| E | 台账与手册 | `implementation-ledger.md`、`acceptance-runbook.md`、`windows-packaging.md` 更新为当前结论；PR_BODY 的矩阵表 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + partial 行子项拆解 + 前置自检 + 四个后续项定位 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A | 104 |
| 2 | 工作包 B | 62 |
| 3 | 工作包 C | 44 |
| 4 | 工作包 D | 24 |
| 5 | 工作包 E + 认证（`local-gate --fast` 退出码 0） | 24 |
| 6 | 交叉复核（3 只读子代理） | 12 |
| 7 | 复核发现修复 + Rebase + PR | 6 |

## Required planning files

`.planning/pi-acceptance-partial-rows-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含矩阵子项拆解表、前置自检输出、后续项定位）· `DECISIONS.md` · `EVIDENCE.md`（含矩阵逐行表与 `P4-REAL` 节）· `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. partial 行有进展 → `python scripts/pi_p4_acceptance.py --preflight --json` 输出的矩阵中，四个原 partial 行各自在 `checks[]` 里逐子项给出结论；每一行的"未执行子项数"不多于 Phase 0 的基线（数字与对比写入 EVIDENCE.md）；新增的每个检查都有一份负向实验记录（人为破坏后被检查捕获）。
2. 截图与断言绑定 → 新增或复用的每一张截图都在对应检查中被内容断言覆盖（空白或重复截图使检查失败）；EVIDENCE.md 记录一次"故意提交空白截图 → 检查失败"的实验。
3. 后续项 → `QT_QPA_PLATFORM=offscreen ctest -R test_active_view_host_refresh -j1` → 100% passed；`rg -n '__pycache__' scripts/prepare_python_runtime.py` → ≥ 1 命中且对应 inventory 过滤逻辑；`rg -n 'r44 pins the current 1.11.0' pi/README.md` → 0 命中、`rg -n '1\.12\.0' pi/README.md` → ≥ 1 命中；探针报告含构建预算所取值与宿主读数字段。
4. Windows 一键验收 → `pwsh scripts/dev/run_pi_windows_acceptance.ps1 -SelfTest` → 退出码 0（无 `pwsh` 时以静态断言脚本代替并记 `verified-on: static`）；脚本包含三 stage 准备、探针调用、矩阵 JSON 输出三个步骤（`rg -c` 各 ≥ 1）。
5. 真实云端采样如实 → EVIDENCE.md `P4-REAL` 节含 `status: accepted | not-executed`；`accepted` 时附 ≥ 3 次脱敏采样；脱敏断言 `rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/pi-acceptance-partial-rows-202612/EVIDENCE.md build-logs/pi-acceptance/ build-logs/pi-p5-*/` → 0 命中（检查命令自身除外）。
6. 既有验收不回退 → `ctest -R 'test_pi_p5_visible_rows|test_pi_p5_probe_schema|test_pi_p4_preflight|test_python_agent_gui_delivery' -j1` → 100% passed；`python scripts/pi_p4_acceptance.py --language en --runs 1` → 退出码 0；`node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` → 0 失败。
7. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0；PR_BODY 写明「未使用 CI，验收全部来自本地命令」并附矩阵表；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- vendor` → 无输出。
8. 默认切换按条件 → 仅当"P4 真实云端采样"与"离线 / 搬迁（Windows 形态）"均为 passed 时，才在本 track 中提出切换默认后端的建议（写入 PR_BODY，由维护者决定）；否则 EVIDENCE.md 写明 `default-flip: not-executed` 与未满足的条件。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-acceptance-partial-rows-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-acceptance-partial-rows-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-acceptance-partial-rows-202612 -b zcode/pi-acceptance-partial-rows-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-acceptance-partial-rows-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；**探针运行期间不执行 rebase**；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/pi-acceptance-partial-rows-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/pi-acceptance-partial-rows-202612 --title "test(pi): 验收矩阵 partial 行补齐、四个已知后续项与 Windows 一键验收脚本" --body-file .planning/pi-acceptance-partial-rows-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、发布构建失败且不可归因于本 track 改动、stage 无法备齐）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
