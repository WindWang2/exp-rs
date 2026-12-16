# GOAL — 03 · 最新 Pi 结合：产品运行时 SDK 1.8.0 → 1.10.0 · 验收夹具版本解耦 · 桥接采用 pending namespace

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-sdk-1-10-and-fixture-sync` (worktree `../exp-rs-pi-sdk-1-10-and-fixture-sync`, off `origin/master`)
> **Mode:** unattended long-running epic（升级不完整时不得出"部分升级"的 PR）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `pi/product-runtime/**`；`scripts/prepare_pi_runtime.py`；`src/agent/runtime/pi_process.cpp`（仅握手常量）；`scripts/pi_p4_acceptance.py`、`tests/test_python_agent_gui_delivery.cpp`（仅版本常量解耦：改为从单一来源读取）；`tests/test_pi_*`、`tests/test_pi_runtime_packaging.py`、`tests/test_pi_product_packaging.py`；`pi/exp-rs-spatial.ts`（pending namespace 段——与 05 重叠，Phase 0 协调）、`pi/test/**`（新增 `r42_*`）、`pi/README.md`、`pi/package.json`（devDependency 精确版本 `@earendil-works/pi-coding-agent@1.10.0`）、`docs/research/2026-12-16-pi-1-10-upstream.md`（新）、`docs/development/pi-product-agent/{implementation-ledger.md,model-validation.md}`；`.planning/pi-sdk-1-10-and-fixture-sync/`
> **Read-only:** `pi/mcp_bridge.ts`（→ 05）；`src/agent/runtime/conversation_checkpoint_store.*`；`src/app/**`；`src/agent/mcp_server.cpp`（服务端协议不改）
> **Baseline captured:** 2026-12-16 · `origin/master` = `239ce0303` · open PRs 0 · 产品钉定 1.8.0 · npm `@earendil-works/pi-coding-agent` latest = 1.10.0（2026-12-11）

## Mission

产品运行时钉在 1.8.0（`pi/product-runtime/controlled-session.mjs:9`、`pi/product-runtime/checkpoint.mjs:9`、`src/agent/runtime/pi_process.cpp:265` 与 `:557`），npm 已到 1.10.0：1.9.0（12-09，Google AI Ultra 登录、codemode `api()` 查找）、1.9.1（12-10，修复）、1.10.0（12-11，`pi.registerPendingNamespace(namespace, ready)` / `pi.getPendingNamespaces()`——扩展可先声明"工具尚在到达"的命名空间，`ready` 在工具注册完成时 resolve）。三版 CHANGELOG 均无 Breaking Changes 条目（Phase 0 复核），升级风险低；`registerPendingNamespace` 对外部桥接有直接价值：`exp-rs-spatial.ts` 在服务端懒重生（lazy respawn）期间工具尚未注册，模型此时调用会得到"未知工具"，用 pending namespace 可以把这一窗口变成可等待的声明。

更紧的一处债在验收夹具：上一波 #2324 的 PR_BODY「后续风险」写明"SDK 硬编码 `1.7.0`（夹具 6 处 + 驱动报告字段）… 03 合入后 lock 改名且 verify/handshake 升版，夹具需同步常量并重跑"。现状 `rg -n '1\.7\.0' scripts/pi_p4_acceptance.py tests/test_python_agent_gui_delivery.cpp` → 7 命中，其中 `tests/test_python_agent_gui_delivery.cpp:684` 仍引用已不存在的 `vendor/pi/pi-1.7.0-runtime.lock.json`——验收夹具与产品（1.8.0）已漂移，P4/P5 的 fixture 级证据在当前 master 上不可信。

做完之后：recipe/锁/integrity/补丁指向 1.10.0，四处置常量同步，AuthContext 补丁 red/green 重做；验收夹具与驱动不再硬编码版本——改为从 `pi/product-runtime/controlled-session.mjs` 导出的 `PI_VERSION`（或仓库内单一常量文件）读取，并在测试中断言"夹具版本 == 产品钉定版本"；外部桥接采用 `registerPendingNamespace` 声明 `exprs_*` 命名空间并配 e2e（1.10.0 CLI、隔离 `PI_CODING_AGENT_DIR`）；`no_drift` 通过；研究记录一页。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 239ce0303..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对（`gh pr list --state open --limit 50 --json number,title,headRefName,files`）；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8 节；`docs/development/pi-product-agent/implementation-ledger.md`（1.8.0 升级后的台账）；`.planning/pi-p4-p5-execution-and-default-flip/PR_BODY.md`「后续风险」与「范围外发现」；`.planning/pi-sdk-1-8-integration/PR_BODY.md`。
5. 上游差异盘点：下载 1.9.0 / 1.9.1 / 1.10.0 三段 CHANGELOG 粘入 BASELINE.md，逐段确认 Breaking Changes 为空；`rg -n 'registerPendingNamespace|getPendingNamespaces' <1.10.0 包 dist/*.d.ts>` 记录签名；`npm view @earendil-works/pi-coding-agent@1.10.0 dist.integrity dist.tarball dependencies --json` 记录供应链值。
6. 夹具硬编码盘点：`rg -n '1\.7\.0|1\.8\.0|pi-1\.[0-9]\.0-runtime\.lock\.json' scripts/pi_p4_acceptance.py tests/test_python_agent_gui_delivery.cpp tests/test_pi_p4_real_model.py scripts/pi_p5_release_probe.ps1` 全部命中粘入 BASELINE.md。
7. 落盘 `.planning/pi-sdk-1-10-and-fixture-sync/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-sdk-1-10-and-fixture-sync/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 8 步出 PR，PR_BODY.md 顶部声明未完成项清单；若 recipe 无法在 1.10.0 上通过完整性校验，则不出 PR、写收尾报告。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对三段 CHANGELOG 与夹具硬编码清单；输出与开放 PR 的重叠）；#2 = Phase 6 对抗审查（供应链闭合、pending namespace 的 ready 拒绝路径、夹具解耦后是否仍有隐藏硬编码、e2e 是否依赖网络/全局安装）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 方案第 9 节"SDK 与模型兼容 / 默认行为收口 / 依赖·许可"三行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/pi-sdk-1-10-and-fixture-sync/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`) to produce the `--mcp` 二进制（桥接 e2e 用）与 C++ 测试目标；record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. SDK 准备脚本（15K 文件校验）与 Node 测试与编译错峰运行。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`; Node 侧 `node.exe --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` 与 `npm test`（`pi/`）；Python 打包测试 `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v`；验收夹具 `python scripts/pi_p4_acceptance.py --language en --runs 1`（无 `--real`）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 升级后套件失败时定位是 SDK 行为变化还是 wrapper 假设失效 | 1–4 |
| `.agents/skills/tdd/SKILL.md` | 夹具解耦先写"版本不一致必失败"的断言；pending namespace e2e 先红后绿 | 2–4 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 05 在 `exp-rs-spatial.ts` 的重叠） | 8 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：版本唯一来源 = npm registry `dist-tags.latest`（记录 1.10.0 的 `dist.integrity` 与 `gitHead`）；夹具版本唯一来源 = `pi/product-runtime/controlled-session.mjs` 的 `PI_VERSION`（Python 驱动用正则读取该行，C++ 测试经 CMake configure 把版本注入为编译定义，二选一后记 DECISIONS.md）；receipt schema 不变（`sicnu.pi-receipt/1`）。
2. **失败项处置**：1.10.0 上某条产品测试失败且根因是上游行为变化 → 以方案第 9 节验收矩阵为准调整 wrapper 并记 DECISIONS.md；根因无法定位 → 标 `blocked-upstream`；`registerPendingNamespace` 在 1.10.0 CLI 上行为与签名不符 → 不采用，记录现象并保留现有懒重生逻辑。
3. **命名/编号**：recipe 文件名含版本 `pi-1.10.0-*.json`；编译定义 `SICNU_PI_SDK_VERSION`（若选 CMake 注入）；新测试 `pi/test/r42_c_pending_namespace.test.mjs`、`r42_c_e2e_pi_1_10.test.mjs`；研究记录 `docs/research/2026-12-16-pi-1-10-upstream.md`。
4. **资源与超时**：SDK 准备（下载 + 15K 文件校验）≤ 15 分钟，超时重试一次；Node 套件 ≤ 10 分钟；桥接单次 e2e ≤ 3 分钟。
5. **对外动作**：允许访问 npm registry 与 GitHub raw 下载 SDK、CHANGELOG 与测试对端（`--ignore-scripts`）；对 origin 只读 `git fetch`；push 仅在 runbook 第 7 步；禁止 npm 生命周期脚本、禁止上传补丁到上游、不向用户级 `~/.pi` 写入。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；P4/P5 Windows 实跑交 04。
7. **依赖新增**：仅 devDependency 一个精确版本包与 SDK 自身闭包；Node 版本沿用台账钉定值（若 1.10.0 要求更高 Node，记 DECISIONS.md 并停止出 PR，写收尾报告）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 产品钉定 1.8.0（四处） | `pi/product-runtime/controlled-session.mjs:9`、`pi/product-runtime/checkpoint.mjs:9`、`src/agent/runtime/pi_process.cpp:265`、`:557` |
| npm latest 1.10.0；1.9.1（12-10）；1.9.0（12-09） | `Invoke-RestMethod https://registry.npmjs.org/@earendil-works/pi-coding-agent` → `dist-tags.latest = 1.10.0`；`time` 字段 |
| 1.10.0 新增 pending namespace；1.9.0–1.10.0 无 Breaking Changes 条目 | 上游 `packages/coding-agent/CHANGELOG.md` [1.10.0] Added："Added `pi.registerPendingNamespace(namespace, ready)` and `pi.getPendingNamespaces()`…"；三段 `### Breaking Changes` 为空 |
| 验收夹具仍硬编码 1.7.0（已漂移） | `rg -n '1\.7\.0' scripts/pi_p4_acceptance.py tests/test_python_agent_gui_delivery.cpp` → 7 命中（含 `:684` 的 `vendor/pi/pi-1.7.0-runtime.lock.json`） |
| 上一波已预警该漂移 | `.planning/pi-p4-p5-execution-and-default-flip/PR_BODY.md`「后续风险」："SDK 硬编码 `1.7.0`（夹具 6 处 + 驱动报告字段）：03（#2268，1.8.0）合入后 lock 改名 … 夹具需同步常量并重跑" |
| 桥接未采用 pending namespace | `rg -n 'registerPendingNamespace' pi/` → 0 命中 |
| 升级须走专门 PR 更新锁/制品/SBOM/补丁/验收 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8 节 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | SDK 升级 | 1.10.0 recipe / 锁 / integrity / notices / 补丁重定位与 hash；`--offline` 重建；四处置常量 |
| B | 验收夹具版本解耦 | 驱动与 C++ 夹具从单一来源读版本；"夹具版本 == 产品钉定版本"断言；陈旧 lock 路径清除；`pi_p4_acceptance.py --language en --runs 1` 夹具路径重跑 |
| C | 桥接 pending namespace | `registerPendingNamespace` 声明 `exprs_*`；ready 拒绝路径；1.10.0 CLI e2e（`r42_*`）；`no_drift`；README |
| D | 验证与记录 | AuthContext red/green；Node/SDK 套件；`test_pi_process`、`test_pi_conversation_runtime`；Python 打包测试；研究记录；台账 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 三段差异盘点 + 夹具硬编码盘点 + GOAL/BASELINE 落盘 | 18 |
| 1 | 工作包 A：recipe / 锁 / notices / 补丁 / 重建 | 56 |
| 2 | 工作包 B：夹具版本解耦 | 50 |
| 3 | 工作包 C：桥接 pending namespace 与 e2e | 46 |
| 4 | 工作包 D：验证矩阵 | 44 |
| 5 | 研究记录 + 台账 + CHANGELOG | 42 |
| 6 | 交叉复核（3 只读子代理） | 24 |
| 7 | 复核发现修复 | 12 |
| 8 | Rebase + docs 同步 + PR | 8 |

## Required planning files

`.planning/pi-sdk-1-10-and-fixture-sync/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含三段差异表、供应链值、夹具硬编码表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 版本常量同步 → `rg -n '1\.8\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp` → 0 命中；`rg -n '1\.10\.0' pi/product-runtime/controlled-session.mjs pi/product-runtime/checkpoint.mjs src/agent/runtime/pi_process.cpp` → ≥ 4 命中。
2. 离线重建与 red/green → `python scripts/prepare_pi_runtime.py --destination <prefix> --cache-dir <cache> --offline --node-archive <zip>` → 退出码 0；`node --test pi/product-runtime/test/auth-context.test.mjs` → 退出码 0。
3. 夹具不再硬编码 → `rg -n '"1\.[0-9]\.0"|pi-1\.[0-9]\.0-runtime\.lock\.json' scripts/pi_p4_acceptance.py tests/test_python_agent_gui_delivery.cpp` → 0 命中；一致性断言存在 → `rg -n 'PI_VERSION|SICNU_PI_SDK_VERSION' scripts/pi_p4_acceptance.py tests/test_python_agent_gui_delivery.cpp` → ≥ 2 命中。
4. 夹具路径重跑 → `python scripts/pi_p4_acceptance.py --language en --runs 1` → 退出码 0，报告 `sdk.pi_version` == 1.10.0。
5. Node/SDK 全套件与 C++ 侧 → `node.exe --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` → 0 失败 0 跳过；`QT_QPA_PLATFORM=offscreen ctest -R 'test_pi_process|test_pi_conversation_runtime|test_python_agent_gui_delivery' -j1` → 100% passed。
6. 打包测试 → `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → OK。
7. 桥接 → `node --test pi/test/r42_c_pending_namespace.test.mjs pi/test/r42_c_e2e_pi_1_10.test.mjs` → 退出码 0；`npm test`（`pi/`）→ 0 失败；`node --test pi/test/no_drift.test.mjs` → 退出码 0。
8. 研究记录存在 → `test -s docs/research/2026-12-16-pi-1-10-upstream.md` → exit 0。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-sdk-1-10-and-fixture-sync/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-sdk-1-10-and-fixture-sync/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-sdk-1-10-and-fixture-sync -b zcode/pi-sdk-1-10-and-fixture-sync origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-sdk-1-10-and-fixture-sync/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/pi-sdk-1-10-and-fixture-sync`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/pi-sdk-1-10-and-fixture-sync --title "feat(pi): 产品运行时 SDK 1.8.0 → 1.10.0、验收夹具版本解耦与桥接 pending namespace" --body-file .planning/pi-sdk-1-10-and-fixture-sync/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、1.10.0 要求更高 Node、recipe 无法通过完整性校验）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
