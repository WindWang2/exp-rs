# GOAL — 04 · 最新 Pi 结合：SDK 1.10.0 → 1.11.0 · Windows 发布探针脚本修复 · 原生运行时响应上限 · 验收矩阵补齐

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-sdk-1-11-and-probe-readiness-202612` (worktree `../exp-rs-pi-sdk-1-11-and-probe-readiness-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（升级不完整时不得出"部分升级"的 PR；任何宿主都必须出 PR——仅 Windows 可执行的部分在非 Windows 宿主上以脚本自测与静态校验代替，并记 `not-executed`）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 允许向本地 OpenAI 兼容服务发起请求；真实云端采样仅在有凭据时执行，密钥只从环境变量读取，任何日志/证据文件不得含密钥、endpoint 或模型文本。
> **Write scope:** `vendor/pi/pi-1.11.0-runtime.lock.json`（新）、`vendor/pi/patches/manifest.json`、`patches/**`（仅 Pi 补丁的 hash 与上游块）；`pi/product-runtime/**`（版本常量 `version.mjs`、`controlled-session.mjs`、测试与夹具）；`scripts/prepare_pi_runtime.py`、`scripts/prepare_pi_product.py`（仅版本与清单同步）；`src/agent/runtime/pi_process.cpp`（仅握手常量与 verify 文件集）；`src/agent/runtime/native_conversation_runtime.{h,cpp}`（仅 #2847 的聚合上限与总时长——与 03 协调：本 track 认领 #2847，03 不改该文件）；`scripts/pi_p5_release_probe.ps1`（三处既有缺陷）、`scripts/pi_p5_release_probe.sh`（仅报告 schema 对齐）；`cmake/PiRecipe.cmake`（仅 lock 文件名）；`tests/test_pi_*`、`tests/test_pi_runtime_packaging.py`、`tests/test_pi_product_packaging.py`、`tests/test_pi_p5_probe_schema.cpp`；`.github/workflows/platform-tests-optin.yml`（**本 track 不改**；见 No CI 硬规则）；`docs/research/2026-12-23-pi-1-11-upstream.md`（新）、`docs/development/pi-product-agent/{implementation-ledger.md,model-validation.md,windows-packaging.md}`；`.planning/pi-sdk-1-11-and-probe-readiness-202612/`
> **Read-only:** `.github/workflows/**`（不改）；`pi/exp-rs-spatial.ts`、`pi/mcp_bridge.ts`、`pi/test/**`（桥接侧，除非升级影响其 e2e——此时只允许更新版本断言并记录）；`src/agent/runtime/conversation_checkpoint_store.*`、`scripts/pi_p4_acceptance.py`（版本已单一来源化，无需改动；Phase 0 复核）；`src/app/**`
> **Baseline captured:** 2026-12-23 · `origin/master` = `8de0c23f4`（2026-12-22）· open PRs 2（#2863、#2864）· 产品 Pi SDK 1.10.0 · npm `@earendil-works/pi-coding-agent` latest = 1.11.0（2026-12-21）

## Mission

产品运行时钉在 1.10.0（`src/agent/runtime/pi_process.cpp:265`、`:561` 的握手常量），npm 在 12-21 发布了 1.11.0。该版 CHANGELOG 没有 Breaking Changes 节；与产品相关的变化是：`models.json` 新增 classifier / image 模型类型与 `classifierModelOverrides` / `imageModelOverrides`；新增 `ModelRuntime.dispose()`（停止目录刷新与认证解析，并等待进行中的凭据写入完成，`AgentSessionRuntime` 会在会话不再使用的运行时上调用它）；新增 `ToolDefinition.directCallError(name, loadout)`；新模型与 Radius 默认模型选择。产品 wrapper 在 `pi/product-runtime/controlled-session.mjs:135` 直接 `await sdk.ModelRuntime.create({...})`，且自 1.8 起依赖 `diagnostics` 通道读取 `models.json` / 设置问题——这两处需要在新版上重新验证；AuthContext 补丁（阻断 ambient env/file 探测）同样必须在 1.11.0 上重做 red/green。

比升级更紧的是验收本身。第五波 03（#2741）第一次把 Pi 验收做成了宿主无关并出了 PR，但它的 PR_BODY 如实留下了三处 Windows 探针脚本缺陷，使新增的 Windows 证据通道处于"dispatchable / not pass-ready"：① 空 `managed-env` 目录未预置；② 含逗号的 Catch2 测试名被解析成多个 filter；③ 独立 `.ps1` 未强制 `SICNU_TEST_REQUIRE_PI=1` 或四图清单，可能空过跳过 Pi 组合的执行（workflow 后处理已强制四图清单，独立脚本没有）。另有一处 P3：非 Windows guard 仍写 `platform='windows'`。只要这三处不修，Windows 证据即便产生也不可信，方案第 10 节的默认切换就继续无法触发——这是连续四波悬而未决的唯一原因。OCR 深审还指出原生对话运行时（`NativeConversationRuntime`，默认后端）对单次模型响应无聚合字节上限、仅有 inactivity timeout（#2847，未认领），本 track 一并修复。

做完之后：recipe / 锁 / integrity / 补丁指向 1.11.0，握手常量与 verify 文件集同步，AuthContext red/green 在 1.11.0 上通过，`ModelRuntime` 的生命周期在新版下有测试覆盖（创建、`dispose` 被调用、凭据写入不丢）；Windows 探针脚本三处缺陷修复并各配自测（非 Windows 宿主用 `pwsh` 运行脚本的自测入口；无 `pwsh` 时以静态断言代替并记录）；原生运行时具备聚合上限与总时长上限并有回归用例；验收矩阵各行的结论按"本机实跑 / fixture 级 / not-executed"三类如实更新，默认后端切换仍只认 Windows 证据 + P4 `accepted`。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`；重叠文件从本 track 写范围剔除并记 DECISIONS.md；`gh issue view 2847` 确认未被其它 PR 认领（已被认领则本 track 不改 `native_conversation_runtime.*` 并记 DECISIONS.md）；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8–10 节（验收矩阵全文粘入 BASELINE.md）；`docs/development/pi-product-agent/implementation-ledger.md`、`windows-packaging.md`、`model-validation.md`、`docs/research/2026-12-16-pi-1-10-upstream.md`；`.planning/pi-acceptance-host-agnostic-202612/{PR_BODY.md,EVIDENCE.md}`（未完成项、`.ps1` 三处缺陷的原文与位置、范围外发现）。
5. 上游差异盘点：下载 1.11.0 的 CHANGELOG 段全文粘入 BASELINE.md，逐项核对 Breaking Changes 为空；从 1.11.0 发行包 `dist/*.d.ts` 记录 `ModelRuntime.dispose`、`ToolDefinition.directCallError`、`classifierModelOverrides` 的签名；`npm view @earendil-works/pi-coding-agent@1.11.0 dist.integrity dist.tarball dependencies --json` 记录供应链值。
6. 探针脚本缺陷定位：`scripts/pi_p5_release_probe.ps1` 中 managed-env 预置、Catch2 filter 解析、`SICNU_TEST_REQUIRE_PI` / 四图清单、`platform` 字段的代码位置与行号粘入 BASELINE.md；记录 `pwsh` 是否可用。
7. 本机前置自检写入 BASELINE.md：宿主平台与编译器、三个 stage 目录、密钥变量名（从 `scripts/pi_p4_acceptance.py` 的 `_TEST_ENV_NAMES` 读出；只判断存在性）。
8. 落盘 `.planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-sdk-1-11-and-probe-readiness-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成项清单；若 recipe 无法在 1.11.0 上通过完整性校验，则不出 PR、写收尾报告。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 1.11.0 差异、`.ps1` 三处缺陷位置与 03 track 的范围外记录）；#2 = Phase 6 对抗审查（供应链闭合：integrity/SRI/补丁 hash/新增依赖 notices；握手校验是否可绕过；`ModelRuntime` 生命周期改动是否可能丢失凭据写入或引入悬垂；探针脚本是否可能空过；聚合上限是否截断合法长响应；脱敏）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 方案第 9 节验收矩阵逐行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/pi-sdk-1-11-and-probe-readiness-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`) to build the `--mcp` 二进制与 C++ 测试目标；record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. SDK 准备脚本（15K 文件校验）与 Node 测试与编译错峰运行。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`; Node 侧 `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`; Python 打包测试 `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v`; 验收夹具 `python scripts/pi_p4_acceptance.py --language en --runs 1`（无 `--real`）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 升级后套件失败时定位是 SDK 行为变化还是 wrapper 假设失效；探针自测失败归因 | 1–4 |
| `.agents/skills/tdd/SKILL.md` | AuthContext red/green 重做；`ModelRuntime` 生命周期与聚合上限先写失败用例；探针缺陷先写自测 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：版本唯一来源 = npm registry `dist-tags.latest`（记录 1.11.0 的 `dist.integrity` 与 `gitHead`）；产品侧版本单一来源 = `pi/product-runtime/version.mjs`（#2403 / #2582 已建立），本 track 只改该处与握手常量；receipt schema 不变（`sicnu.pi-receipt/1`）；探针报告 schema `sicnu.pi-p5-report/1` 不变；原生运行时上限默认：单次模型响应聚合 ≤ 16 MiB、总时长 ≤ 10 分钟（与产品既有运行预算取较小者）。
2. **失败项处置**：1.11.0 上某条产品测试失败且根因是上游行为变化 → 以方案第 9 节验收矩阵为准调整 wrapper（不改 SDK 发行文件，补丁除外）并记 DECISIONS.md；根因无法定位 → 标 `blocked-upstream`；`ModelRuntime.dispose()` 的调用语义与产品会话模型冲突 → 不接入，记录上游行为并保留现有生命周期（须有测试证明凭据写入不丢）；探针某处缺陷只能在 Windows 上复现 → 按 #2741 记录的复现描述修复，自测以静态断言与 `pwsh` 语法/解析检查代替，并记 `verified-on: static`。
3. **命名/编号**：lock `vendor/pi/pi-1.11.0-runtime.lock.json`；新测试 `tests/test_native_conversation_runtime_limits.cpp`（#2847）、`tests/test_pi_model_runtime_lifecycle.py` 或并入既有 Node 套件；探针自测入口 `scripts/pi_p5_release_probe.ps1 -SelfTest`；研究记录 `docs/research/2026-12-23-pi-1-11-upstream.md`。
4. **资源与超时**：SDK 准备（下载 + 15K 文件校验）≤ 15 分钟，超时重试一次；Node 套件 ≤ 10 分钟；本地模型服务驱动的采样 ≤ 6 次、每次 ≤ 5 分钟；发布构建不在本 track 执行。
5. **对外动作**：允许访问 npm registry 与 GitHub raw 下载 SDK、CHANGELOG（`--ignore-scripts`）；本地模型服务只监听 `127.0.0.1` 随机端口；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步；禁止 npm 生命周期脚本、禁止上传补丁到上游、不向用户级 `~/.pi` 写入；报告与日志脱敏后再写盘。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；桥接文件问题记 OUT_OF_SCOPE。
7. **依赖新增**：仅 SDK 自身闭包随锁文件更新；产品运行时不新增其它依赖；Node 版本沿用台账钉定值（若 1.11.0 要求更高 Node，记 DECISIONS.md 并停止出 PR，写收尾报告）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 产品钉定 1.10.0 | `git grep -n -o -E 'QLatin1String\( "1\.[0-9]+\.[0-9]+" \)' origin/master -- src/agent/runtime/pi_process.cpp` → `:265`、`:561` 均为 `"1.10.0"` |
| npm latest 1.11.0（2026-12-21），无 Breaking Changes 节 | npm registry `dist-tags.latest = 1.11.0`；上游 `packages/coding-agent/CHANGELOG.md` [1.11.0] 无 `### Breaking Changes`，Added 含 `ModelRuntime.dispose()`、`ToolDefinition.directCallError`、classifier / image 模型 |
| 产品直接创建 ModelRuntime 并依赖 diagnostics | `pi/product-runtime/controlled-session.mjs:135`（`await sdk.ModelRuntime.create({`）、`:188-191`（"Since 1.8 the SDK reports models.json/settings problems as diagnostics"） |
| `.ps1` 探针三处既有缺陷 | `.planning/pi-acceptance-host-agnostic-202612/PR_BODY.md`「范围外发现」："空 `managed-env` 目录未预置；含逗号 Catch2 测试名被解析为多个 filter"、"独立 `.ps1` 仍未强制 `SICNU_TEST_REQUIRE_PI=1` 或四图清单，可能空过"、"非 Windows guard 仍写 `platform='windows'`" |
| Windows 证据通道 not pass-ready | 同 PR_BODY「未完成项清单」："新增 dispatch 作业…当前为 dispatchable / not pass-ready…修复前不构成 Windows 通过证据" |
| 默认仍为 Native，切换条件未满足 | 同 PR_BODY："默认后端切换：`not-executed`…默认保持 Native，Native 回退双向可达" |
| 原生运行时无聚合上限（未认领 P1） | issue #2847："NativeConversationRuntime 对单次模型响应的 content/reasoning 无聚合字节上限，且仅有 inactivity timeout"；`src/agent/runtime/native_conversation_runtime.{h,cpp}` 存在 |
| 验收夹具版本已单一来源 | `.planning/pi-sdk-1-10-and-fixture-sync/PR_BODY.md` WP B：驱动运行时读 `pi/product-runtime/version.mjs` 的 `PI_VERSION`，漂移即 run 失败 |
| 升级须走专门 PR 更新锁/制品/SBOM/补丁/验收 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8 节 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | SDK 升级 | 1.11.0 lock / integrity / patches manifest / 补丁 hash；`version.mjs` 与握手常量、verify 文件集；`--offline` 重建；notices 更新 |
| B | 新 API 适配与验证 | AuthContext red/green 重做；`ModelRuntime` 生命周期测试（创建 / `dispose` 被调用 / 凭据写入不丢）；`directCallError` 若产品可见则补测试；研究记录 |
| C | Windows 探针脚本修复 | managed-env 预置；Catch2 filter 解析（含逗号名）；`SICNU_TEST_REQUIRE_PI=1` 与四图清单强制；`platform` 字段按宿主取值；`-SelfTest` 入口与三处自测 |
| D | 原生运行时上限（#2847） | 聚合字节上限与总时长上限；超限的类型化错误；回归用例（loopback SSE 夹具） |
| E | 验收矩阵与台账 | 用 1.11.0 重跑本地服务驱动行与 dev 四组合；矩阵各行按三类结论更新；台账 P4/P5 行、`model-validation.md`、`windows-packaging.md` |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 1.11.0 差异盘点 + `.ps1` 缺陷定位 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A | 58 |
| 2 | 工作包 B | 56 |
| 3 | 工作包 C | 50 |
| 4 | 工作包 D | 46 |
| 5 | 工作包 E | 44 |
| 6 | 交叉复核（3 只读子代理） | 16 |
| 7 | 复核发现修复 + Rebase + PR | 12 |

## Required planning files

`.planning/pi-sdk-1-11-and-probe-readiness-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 1.11.0 差异表、供应链值、`.ps1` 缺陷定位表、自检表）· `DECISIONS.md` · `EVIDENCE.md`（含验收矩阵逐行表）· `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 版本同步 → `rg -n '1\.10\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake` → 0 命中；`rg -n '1\.11\.0' pi/product-runtime/version.mjs src/agent/runtime/pi_process.cpp` → ≥ 3 命中。
2. 离线重建与 red/green → `python scripts/prepare_pi_runtime.py --destination <prefix> --cache-dir <cache> --offline --node-archive <zip>` → 退出码 0；`node --test pi/product-runtime/test/auth-context.test.mjs` → 退出码 0。
3. 新 API 有测试 → `rg -n 'dispose' pi/product-runtime/test/*.test.mjs` → ≥ 1 命中；Node/SDK 全套件 → `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` → 0 失败 0 跳过。
4. C++ 侧与打包 → `QT_QPA_PLATFORM=offscreen ctest -R 'test_pi_process|test_pi_conversation_runtime|test_pi_p5_probe_schema|test_python_agent_gui_delivery' -j1` → 100% passed；`python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → OK。
5. 探针脚本三处修复各有自测 → `pwsh scripts/pi_p5_release_probe.ps1 -SelfTest` → 退出码 0（无 `pwsh` 时以静态断言脚本代替并记 `verified-on: static`）；`rg -n 'SICNU_TEST_REQUIRE_PI' scripts/pi_p5_release_probe.ps1` → ≥ 1。
6. #2847 → `ctest -R test_native_conversation_runtime_limits -j1` → 100% passed（超限响应返回类型化错误、总时长到期终止、合法长响应不被截断）。
7. 验收矩阵如实 → EVIDENCE.md 矩阵每行结论 ∈ {passed, partial, not-executed} 且注明证据级别；`python scripts/pi_p4_acceptance.py --language en --runs 1` → 退出码 0，报告 `pi_version` == 1.11.0；脱敏断言 `rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/pi-sdk-1-11-and-probe-readiness-202612/EVIDENCE.md build-logs/pi-p4-real/` → 0 命中（检查命令自身除外）。
8. 默认切换只在条件满足时执行 → 否则 EVIDENCE.md 写明 `default-flip: not-executed` 与原因。
9. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；研究记录 `test -s docs/research/2026-12-23-pi-1-11-upstream.md` → exit 0。
10. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-sdk-1-11-and-probe-readiness-202612/REVIEW_LOG.md` → 0。
11. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-sdk-1-11-and-probe-readiness-202612 -b zcode/pi-sdk-1-11-and-probe-readiness-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-sdk-1-11-and-probe-readiness-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/pi-sdk-1-11-and-probe-readiness-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/pi-sdk-1-11-and-probe-readiness-202612 --title "feat(pi): SDK 1.10.0 → 1.11.0、Windows 发布探针脚本修复、原生运行时响应上限（#2847）与验收矩阵补齐" --body-file .planning/pi-sdk-1-11-and-probe-readiness-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、1.11.0 要求更高 Node、recipe 无法通过完整性校验）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
