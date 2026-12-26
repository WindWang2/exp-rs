# GOAL — 03 · 最新 Pi 结合：SDK 1.11.0 → 1.12.0（安全更新）· 验收矩阵补齐未执行行 · 可复现的验收夹具

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-sdk-1-12-and-acceptance-closure-202612` (worktree `../exp-rs-pi-sdk-1-12-and-acceptance-closure-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **任何宿主都必须出 PR**：宿主无关的工作包在 Linux/Windows 上都执行；仅 Windows 可执行的部分在非 Windows 宿主上以脚本自测与静态校验代替，并记 `not-executed`。**不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 允许向本地 OpenAI 兼容服务发起请求；真实云端模型采样仅在有凭据时执行，密钥只从环境变量读取，任何日志/证据文件不得含密钥、endpoint 或模型文本。
> **Write scope:** `vendor/pi/pi-1.12.0-runtime.lock.json`（新）、`vendor/pi/package.json`、`vendor/pi/package-lock.json`、`vendor/pi/patches/manifest.json` 与补丁的 hash / 上游块；`pi/product-runtime/version.mjs`、`pi/product-runtime/README.md`、`pi/product-runtime/test/**`（版本断言、新夹具）；`scripts/prepare_pi_runtime.py`、`scripts/prepare_pi_product.py`（仅版本与清单同步）、`cmake/PiRecipe.cmake`（仅 lock 文件名）；`src/agent/runtime/pi_process.cpp`（仅握手常量与 verify 文件集）；`pi/package.json`（devDependency → 1.12.0）与 `pi/test/**`（版本断言与 e2e；新增用例命名 `r46_*`）；`scripts/pi_p4_acceptance.py`（仅：把"所需变量名"探测扩展为明确的 `--preflight` 子命令；把矩阵每行的结论写成机器可读的 JSON）、`scripts/pi_p5_release_probe.sh`（仅：把 Linux 形态下仍为 partial 的"结果界面 / 双语"两行补齐到可执行——离屏截图、工程重开、错误弹窗）、`scripts/pi_p5_release_probe.ps1`（仅与 `.sh` 对齐报告字段）；`docs/research/2026-12-26-pi-1-12-upstream.md`（新）、`docs/development/pi-product-agent/{implementation-ledger.md,model-validation.md,windows-packaging.md}`、`docs/development/pi-product-agent/acceptance-runbook.md`（新：如何在任意宿主上重跑矩阵每一行）；`tests/test_pi_*`、`tests/test_pi_p5_probe_schema.cpp`；`.planning/pi-sdk-1-12-and-acceptance-closure-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #2882 改动的文件（Phase 0 取清单）；`pi/mcp_bridge.ts`、`pi/exp-rs-spatial.ts`（桥接实现不改，除非 1.12.0 下 e2e 失败且根因在扩展侧——此时只做最小修正并逐条记录）；`src/app/**`（默认后端常量不在本 track 改——切换条件见 Autonomy defaults）；`src/agent/runtime/{native_conversation_runtime,conversation_checkpoint_store}.*`
> **Baseline captured:** 2026-12-26 · `origin/master` = `8e5b6a368`（2026-12-26）· open PRs 1（#2882）· 产品 Pi SDK 1.11.0 · npm `@earendil-works/pi-coding-agent` latest = 1.12.0（2026-12-25）

## Mission

产品运行时钉在 1.11.0（`src/agent/runtime/pi_process.cpp` 的握手常量、`pi/product-runtime/version.mjs`）。npm 在 12-25 发布了 1.12.0：没有 Breaking Changes、没有新 API，只有三条 Changed 与两条 Fixed——其中一条是**安全更新**：`semver` 升到 7.8.6 以修复版本范围解析里的中等程度 ReDoS（[GHSA-rfgr-cjwv-66j6](https://github.com/advisories/GHSA-rfgr-cjwv-66j6)）。产品的闭包随 SDK 锁文件带入 `semver`，所以这次升级的理由是供应链安全，而不是功能。

升级本身是例行公事；真正拖了很久的是**验收矩阵始终没有闭合**。台账（`implementation-ledger.md`）今天的状态仍然是：

- **P4 真实模型（not-executed）**：凭据环境变量在执行主机上全部未设置；
- **P5 发布探针（运行 not-executed）**：Linux 形态的探针实跑过（ZIP 搬迁 / PATH 隔离 / 冷启动 / 离屏四组合），结论是 exit 2——"result_ui partial"；
- **默认切换（not-executed）**：方案第 10 节规定默认后端仅在 P5 可见交付通过后翻转，矩阵"离线·搬迁"行未执行 → 默认仍为 Native。

这条线从第三波起每波都有 track 在推进，但每一波都留下同一类尾巴：某一行的结论是 partial 或 not-executed，原因是"这台机器上缺某样东西"，而且缺什么、怎么补，只散落在各 track 的 PR 正文里。

做完之后：SDK 升到 1.12.0（锁、integrity、补丁、握手常量、AuthContext red/green 重做）；`pi_p4_acceptance.py --preflight` 一条命令列出每一行还缺什么前置（变量名、工具、stage），`--json` 输出矩阵每行的机器可读结论；Linux 形态的发布探针把仍是 partial 的"结果界面 / 双语"两行补齐到可执行（离屏截图、工程重开、错误弹窗）并实跑；`acceptance-runbook.md` 让任何人都能在一台新机器上把矩阵每一行重跑一遍；矩阵各行按"本机实跑 / fixture 级 / not-executed（附所缺前置）"三类如实更新。默认后端切换仍只认方案第 10 节的条件，本 track 不切换。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8e5b6a368..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`；#2882 的路径列入 `OWNED_BY_OPEN_PR` 表；本文 Write scope 与之重叠的文件剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/` 与前序记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8–10 节（验收矩阵与默认切换条件全文粘入 BASELINE.md）；`docs/development/pi-product-agent/implementation-ledger.md` 中 2026-12-21 与之后的各节、`model-validation.md`、`windows-packaging.md`；`.planning/pi-sdk-1-11-and-probe-readiness-202612/{PR_BODY.md,EVIDENCE.md}`（或 PR #2868 正文：未完成项、`.ps1` 自测结论、桥接侧 OUT_OF_SCOPE）与 `.planning/pi-acceptance-host-agnostic-202612/PR_BODY.md`（Linux 探针 exit 2、"result_ui partial" 的具体缺口）；`docs/research/2026-12-23-pi-1-11-upstream.md`（研究记录的格式先例）。
5. 上游差异盘点：下载 1.12.0 的 CHANGELOG 段全文粘入 BASELINE.md（预期只有 Changed 与 Fixed，无 Breaking Changes）；从 1.12.0 发行包核对依赖闭包里 `semver` 的版本确为 7.8.6；`npm view @earendil-works/pi-coding-agent@1.12.0 dist.integrity dist.tarball dependencies --json` 记录供应链值。
6. 矩阵现状盘点写入 BASELINE.md：逐行列出方案第 9 节矩阵的每一行在台账里的最新结论（passed / partial / not-executed）、证据级别（本机实跑 / fixture 级）、以及 partial 或 not-executed 的原因；对 Linux 探针 exit 2 的 "result_ui partial"，读 `scripts/pi_p5_release_probe.sh` 找出它目前在哪一步停下、缺哪一步。
7. 本机前置自检写入 BASELINE.md：宿主平台与编译器、三个 stage 目录是否存在、`pwsh` 是否可用、`scripts/pi_p4_acceptance.py` 的 `_TEST_ENV_NAMES` 中哪些已设置（只判断存在性，不打印值）。
8. 落盘 `.planning/pi-sdk-1-12-and-acceptance-closure-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable）

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-sdk-1-12-and-acceptance-closure-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成项清单；若 recipe 无法在 1.12.0 上通过完整性校验，则不出 PR、写收尾报告。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 1.12.0 差异、矩阵各行现状与 Linux 探针的缺口）；#2 = Phase 6 对抗审查（P0/P1：供应链闭合——integrity / SRI / 补丁 hash、`semver` 是否确实升到 7.8.6；脱敏——报告 / 日志 / 截图是否可能含密钥、endpoint、模型文本；`--preflight` 是否可能把"变量已设置但无效"误报为满足；探针补齐的步骤是否可能空过——四图清单、`SICNU_TEST_REQUIRE_PI`；截图是否泄漏用户目录）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 方案第 9 节验收矩阵逐行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/pi-sdk-1-12-and-acceptance-closure-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`) to build the `--mcp` / `--mcp-http` 二进制与 C++ 测试目标；record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. SDK 准备脚本（15K 文件校验）与 Node 测试和编译错峰运行；发布构建在本 track 内只执行一次。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`; Node 侧 `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs`；Python 打包测试 `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v`；验收夹具 `python scripts/pi_p4_acceptance.py --language en --runs 1`（无 `--real`）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 升级后套件失败时定位是 SDK 行为变化还是 wrapper 假设失效；探针补齐步骤失败时的归因 | 1–4 |
| `.agents/skills/tdd/SKILL.md` | AuthContext red/green 重做；`--preflight` 与矩阵 JSON 先写自测；探针补齐步骤先写失败断言 | 1–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：版本唯一来源 = npm registry `dist-tags.latest`（记录 1.12.0 的 `dist.integrity` 与 `gitHead`）；产品侧版本单一来源 = `pi/product-runtime/version.mjs`；矩阵以方案第 9 节为准，每行结论 ∈ {passed, partial, not-executed} 并注明证据级别；矩阵 JSON schema `sicnu.pi-acceptance/1`（行名、结论、证据级别、所缺前置列表、时间戳）。
2. **失败项处置**：1.12.0 上某条产品测试失败且根因是上游行为变化 → 以方案第 9 节为准调整 wrapper 并记 DECISIONS.md；根因无法定位 → 标 `blocked-upstream`；某行在本机无法执行 → 结论 `not-executed`，并在 `--preflight` 输出中列出所缺的每一项前置（变量名 / 工具 / stage）与补齐命令，不得只写"环境不具备"；Linux 探针补齐"结果界面 / 双语"时需要 Windows 才有的步骤 → 该子步在 `.sh` 中标 `not-executed-on-this-host` 并在 `.ps1` 中给出对应实现；无云端凭据 → 真实采样 `not-executed`，不改用本地服务冒充。
3. **命名/编号**：lock `vendor/pi/pi-1.12.0-runtime.lock.json`；`python scripts/pi_p4_acceptance.py --preflight [--json]`；矩阵输出 `build-logs/pi-acceptance/matrix.json`（脱敏）；新测试 `pi/test/r46_c_e2e_pi_1_12.test.mjs`、`tests/test_pi_p4_preflight.py`；研究记录 `docs/research/2026-12-26-pi-1-12-upstream.md`；手册 `docs/development/pi-product-agent/acceptance-runbook.md`；不新增 ADR。
4. **资源与超时**：SDK 准备（下载 + 15K 文件校验）≤ 15 分钟，超时重试一次；Node 套件 ≤ 10 分钟；本地服务驱动的采样 ≤ 6 次、每次 ≤ 5 分钟；发布构建 ≤ 90 分钟；搬迁校验 ≤ 15 分钟；冷启动 ≤ 120 s；离屏交付 ≤ 15 分钟。
5. **对外动作**：允许访问 npm registry 与 GitHub raw 下载 SDK、CHANGELOG 与安全公告（`--ignore-scripts`）；本地模型服务只监听 `127.0.0.1` 随机端口；有凭据时允许向产品既有配置的端点发起请求；对 origin 只读 `git fetch`；push 仅在 runbook 第 6 步；不发布、不上传安装包；不触发任何 dispatch 作业；报告与日志脱敏后再写盘。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；默认后端切换不在本 track。
7. **依赖新增**：仅 SDK 自身闭包随锁文件更新（含 `semver` 7.8.6 的安全更新）与桥接测试对端的一个精确版本；产品运行时不新增其它依赖；Node 版本沿用台账钉定值（若 1.12.0 要求更高 Node，记 DECISIONS.md 并停止出 PR，写收尾报告）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 产品钉定 1.11.0 | PR #2868（已合入）：`src/agent/runtime/pi_process.cpp` 握手常量与 `pi/product-runtime/version.mjs` 升到 1.11.0；`pi/package.json` devDependency 同为 1.11.0 |
| npm latest 1.12.0（2026-12-25） | npm registry `dist-tags.latest = 1.12.0`；上游 `packages/coding-agent/CHANGELOG.md` [1.12.0]：仅 `### Changed`（2 条）与 `### Fixed`（2 条），**无 Breaking Changes** |
| 1.12.0 含安全更新 | 同段 Fixed："Fixed a moderate ReDoS in version range parsing by updating `semver` to 7.8.6（GHSA-rfgr-cjwv-66j6）" |
| 验收矩阵未闭合 | `docs/development/pi-product-agent/implementation-ledger.md`："P4 真实模型（not-executed）：凭据环境变量在本机全部未设置"、"P5 发布探针（脚本交付，运行 not-executed）"、"默认切换（not-executed）…默认后端仅在 P5 可见交付通过后翻转" |
| Linux 形态探针的结论是 partial | 同台账阶段表："P5 合并后 master Windows 发布 \| Linux 形态发布探针已实跑（2026-12-21，ZIP 搬迁/PATH 隔离/冷启动/离屏四组合，exit 2：result_ui partial…" |
| 缺少的不是脚本而是前置的可判定性 | `.planning/pi-sdk-1-11-and-probe-readiness-202612` / PR #2868「未完成项清单」："P4 真实云端采样：`not-executed` — 凭据变量未设（九个 `_TEST_ENV_NAMES` 变量全 UNSET）"、"Windows P5 实际运行：`not-executed` — 本机无 pwsh/MSVC"；每一波都靠人工从 PR 正文里拼出所缺前置 |
| 验收夹具与探针均已存在 | `scripts/pi_p4_acceptance.py`、`scripts/pi_p5_release_probe.sh`、`scripts/pi_p5_release_probe.ps1`、`pi/product-runtime/test/fixtures/{openai-server,openai_server_acceptance}.mjs` |
| 默认切换条件 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 10 节：P5 可见交付通过后才将 Pi 设为默认，并保留 Native 回退 |
| 开放 PR | `gh pr list --state open` → 仅 #2882（22 个文件，与本文 Write scope 无交集） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | SDK 升级 1.12.0 | lock / integrity / patches manifest / 补丁 hash；`version.mjs`、握手常量、verify 文件集、`cmake/PiRecipe.cmake`；`semver` 7.8.6 核对；`--offline` 重建；notices 更新；桥接测试对端同步；研究记录 |
| B | 验收前置探测 | `pi_p4_acceptance.py --preflight [--json]`：逐行列出所缺前置（变量名 / 工具 / stage）与补齐命令；矩阵 JSON（`sicnu.pi-acceptance/1`）；自测 `tests/test_pi_p4_preflight.py` |
| C | Linux 探针补齐 | `pi_p5_release_probe.sh` 补齐"结果界面 / 双语"两行（离屏截图：结果卡点击上图、工程重开、错误弹窗、任务标题；四图清单强制）；`.ps1` 报告字段对齐；本机实跑并把 exit 2 的缺口逐项关闭 |
| D | 验收手册 | `acceptance-runbook.md`：在任意宿主上重跑矩阵每一行的命令、前置与判读；台账 P4/P5 行与 `model-validation.md`、`windows-packaging.md` 更新 |
| E | 验证 | AuthContext red/green；Node/SDK 套件；`test_pi_process`、`test_pi_conversation_runtime`、`test_pi_p5_probe_schema`、`test_python_agent_gui_delivery`；Python 打包测试；用 1.12.0 重跑本地服务驱动行与 dev 四组合 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 1.12.0 差异盘点 + 矩阵现状盘点 + 前置自检 + GOAL/BASELINE 落盘 | 20 |
| 1 | 工作包 A | 62 |
| 2 | 工作包 B | 54 |
| 3 | 工作包 C | 76 |
| 4 | 工作包 D | 40 |
| 5 | 工作包 E | 30 |
| 6 | 交叉复核（3 只读子代理） | 12 |
| 7 | 复核发现修复 + Rebase + PR | 6 |

## Required planning files

`.planning/pi-sdk-1-12-and-acceptance-closure-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 1.12.0 差异表、供应链值、矩阵现状表、自检表）· `DECISIONS.md` · `EVIDENCE.md`（含矩阵逐行表与 `P4-REAL` 节）· `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 版本同步 → `rg -n '1\.11\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp cmake/PiRecipe.cmake pi/package.json` → 0 命中；`rg -n '1\.12\.0' pi/product-runtime/version.mjs src/agent/runtime/pi_process.cpp pi/package.json` → ≥ 3 命中；锁文件中 `semver` 版本为 7.8.6（命令与输出记入 EVIDENCE.md）。
2. 离线重建与 red/green → `python scripts/prepare_pi_runtime.py --destination <prefix> --cache-dir <cache> --offline --node-archive <zip>` → 退出码 0；`node --test pi/product-runtime/test/auth-context.test.mjs` → 退出码 0。
3. Node/SDK 与桥接 → `node --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` → 0 失败；`node --test pi/test/r46_c_e2e_pi_1_12.test.mjs` → 退出码 0；`node --test pi/test/no_drift.test.mjs` → 退出码 0。
4. 前置探测 → `python scripts/pi_p4_acceptance.py --preflight --json` → 退出码 0（无论前置是否满足），输出为 `sicnu.pi-acceptance/1`，每一行有结论、证据级别与所缺前置列表；`python -I -B -m unittest tests/test_pi_p4_preflight.py -v` → OK。
5. Linux 探针补齐 → `bash scripts/pi_p5_release_probe.sh --language en --out-dir build-logs/pi-p5-<sha>` 退出码 ∈ {0, 2}；报告中"结果界面"与"双语"两行不再因缺少步骤而 partial（仍有不满足的子项则逐项列出）；四图清单中的每一张截图文件存在。
6. C++ 侧与打包 → `QT_QPA_PLATFORM=offscreen ctest -R 'test_pi_process|test_pi_conversation_runtime|test_pi_p5_probe_schema|test_python_agent_gui_delivery' -j1` → 100% passed；`python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → OK。
7. 验收矩阵如实 → EVIDENCE.md 矩阵每行结论 ∈ {passed, partial, not-executed} 且注明证据级别；`not-executed` 的每一行在 `--preflight` 输出中有所缺前置；脱敏断言 `rg -n -i 'sk-|api[_-]?key|Bearer ' .planning/pi-sdk-1-12-and-acceptance-closure-202612/EVIDENCE.md build-logs/pi-acceptance/ build-logs/pi-p5-*/` → 0 命中（检查命令自身除外）。
8. 手册存在 → `test -s docs/development/pi-product-agent/acceptance-runbook.md` → exit 0；覆盖矩阵全部行；研究记录 `test -s docs/research/2026-12-26-pi-1-12-upstream.md` → exit 0。
9. 默认切换未被触碰 → EVIDENCE.md 写明 `default-flip: not-executed` 与依据的方案条款；`git diff --name-only origin/master -- src/app` → 无输出。
10. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出。
11. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-sdk-1-12-and-acceptance-closure-202612/REVIEW_LOG.md` → 0。
12. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-sdk-1-12-and-acceptance-closure-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-sdk-1-12-and-acceptance-closure-202612 -b zcode/pi-sdk-1-12-and-acceptance-closure-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-sdk-1-12-and-acceptance-closure-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md；随后运行 `bash scripts/local-gate.sh --fast`（若 01 尚未合入导致其 `node` / `translations` 两步失败，如实记录并附 `--skip node,translations` 的结果，不改脚本）。
6. `git push -u origin zcode/pi-sdk-1-12-and-acceptance-closure-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/pi-sdk-1-12-and-acceptance-closure-202612 --title "feat(pi): SDK 1.11.0 → 1.12.0（semver 安全更新）与验收矩阵补齐 —— 前置探测、Linux 探针补齐、验收手册" --body-file .planning/pi-sdk-1-12-and-acceptance-closure-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、1.12.0 要求更高 Node、recipe 无法通过完整性校验、发布构建失败且不可归因于本 track 改动）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
