# GOAL — 03 · 最新 Pi 结合：产品运行时 SDK 1.7.0 → 1.8.0 · 破坏性变更适配 · 外部桥接对齐 1.8.0 · mcp.json schema

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-sdk-1-8-integration` (worktree `../exp-rs-pi-sdk-1-8-integration`, off `origin/master`)
> **Mode:** unattended long-running epic（升级不完整时不得出"部分升级"的 PR）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `pi/product-runtime/**`；`scripts/prepare_pi_runtime.py`；`src/agent/runtime/pi_process.cpp`、`pi_conversation_runtime.cpp`（握手常量与 SDK 事件变化）、`src/agent/runtime/conversation_metrics.{h,cpp}`（仅当采用 `pi.appendUsage()` 时新增字段，向后兼容）；`tests/test_pi_*`、`tests/test_pi_runtime_packaging.py`、`tests/test_pi_product_packaging.py`；`pi/exp-rs-spatial.ts`、`pi/mcp_bridge.ts`（与开放 PR #2262 重叠——Phase 0 取其 hunk，本 track 只改 1.8.0 相关段并在其合入后 rebase）、`pi/test/**`（新增 `r41_*`）、`pi/README.md`、`pi/package.json`（devDependency 精确版本 `@earendil-works/pi-coding-agent@1.8.0`）、`docs/agent/pi-external-bridge.md`、`docs/development/pi-product-agent/{implementation-ledger.md,windows-packaging.md}`、`docs/research/2026-12-08-pi-1-8-upstream.md`（新）；`.planning/pi-sdk-1-8-integration/`
> **Read-only:** `src/agent/runtime/conversation_checkpoint_store.*`（准入表已支持当前钉定版本；若 1.8.0 不改变 checkpoint 结构则不改）；`src/app/**`；`src/agent/mcp_server.cpp`（服务端协议不改；1.8.0 的 MCP 2026-07-28 无状态修订只影响客户端，服务端继续以 `initialize` 握手）
> **Baseline captured:** 2026-12-08 · `origin/master` = `2ce21996` · 3 open PRs #2262–#2264 · npm `@earendil-works/pi-coding-agent` latest = 1.8.0（2026-12-03）· 产品钉定 1.7.0

## Mission

上一波（#2256）把产品运行时从 1.5.2 升到 1.7.0：`pi/product-runtime/controlled-session.mjs:9`（`PI_VERSION = "1.7.0"`）、`pi/product-runtime/checkpoint.mjs:9`、`src/agent/runtime/pi_process.cpp:265` 与 `:557`（握手 `pi_version` / `piVersion` 必须等于 1.7.0）。npm 在 2026-12-03 发布了 1.8.0，CHANGELOG 中与产品直接相关的变化：

- **破坏性**：`SessionManager.open(path)` 不带 `sessionDir` 时，新会话（`/new`、`/fork`、`/clone`）改为创建在该会话 cwd 的默认目录，而不是被打开文件所在目录——产品 wrapper 若依赖旧行为，会话文件会"搬家"；`getShellConfig()` 在 Windows 的 Git Bash/`bash.exe` 上改为 `commandTransport: "env"`（产品禁用 Shell，但须证明零引用）；OpenRouter 图片 API 改名（产品不用）。
- **新增**：MCP `2026-07-28` 无状态修订与 `mcp.json` 的 `$schema`；`pi.appendUsage()` 让扩展登记会话消息不携带的用量（子代理）——产品的 `agent.run.metrics` 可借此把子代理 token 计入；新依赖 `@earendil-works/pi-schema@1.8.0` 进入闭包，供应链锁与许可证 notices 必须更新。

做完之后：recipe/锁/integrity/补丁指向 1.8.0，四处置常量同步，AuthContext 补丁在 1.8.0 上 red/green 重做；`SessionManager.open` 的调用点显式传 `sessionDir`（或证明无调用），`getShellConfig` 零引用有断言；`pi.appendUsage()` 接入指标（向后兼容字段，缺省不改变既有 metrics 输出）；外部桥接在隔离 `PI_CODING_AGENT_DIR` 下用 1.8.0 CLI 完成 e2e，`no_drift` 通过，README 记录 `mcp.json` 的 `$schema` 可选片段；研究记录 `docs/research/2026-12-08-pi-1-8-upstream.md` 把三处破坏性变更的逐项核对写成表。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 2ce21996..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：先执行 `$env:APPDATA = Join-Path $env:USERPROFILE 'AppData\Roaming'` 再 `gh auth status`；仍失败才改用无认证 REST。两者都失败 → 记 `UNDETERMINED`。
3. 开放 PR 文件级比对：`gh pr view 2262 --json files --jq '.files[].path'` 中与本文 Write scope 的交集（已知含 `pi/mcp_bridge.ts`）；重叠文件的改动限定在 1.8.0 相关段，并在 #2262 合入后 rebase；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` 中 `pi/` 相关发现（F-PI-1/F-PI-2）、`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8 节（依赖/许可：升级以专门 PR 更新锁、制品、SBOM、补丁和验收）；`docs/development/pi-product-agent/implementation-ledger.md`（#2256 后的台账）；`docs/research/2026-11-15-vendored-pi-agent-upstream.md`。
5. 上游差异盘点：下载 1.8.0 的 CHANGELOG 段全文粘入 BASELINE.md；`rg -n 'SessionManager\.open|getShellConfig|appendUsage|openrouter-images' pi/ scripts/prepare_pi_runtime.py tests/ src/agent/runtime` 记录命中；`npm view @earendil-works/pi-coding-agent@1.8.0 dist.integrity dist.tarball dependencies --json` 记录供应链值（含 `pi-schema`）。
6. 落盘 `.planning/pi-sdk-1-8-integration/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-sdk-1-8-integration/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 9 步出 PR，PR_BODY.md 顶部声明未完成项清单；若 recipe 无法在 1.8.0 上通过完整性校验，则不出 PR、写收尾报告。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 1.8.0 CHANGELOG 三处破坏性变更与产品引用面；输出与开放 PR 的重叠）；#2 = Phase 7 对抗审查（供应链闭合：integrity/SRI/补丁 hash/新依赖 notices；`SessionManager.open` 语义变化是否导致会话文件落点漂移；`appendUsage` 是否可能双计费用；桥接 e2e 是否依赖网络/全局安装）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 方案第 9 节"SDK 与模型兼容 / 默认行为收口 / 依赖·许可"三行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/pi-sdk-1-8-integration/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`) to produce the `--mcp` 二进制（桥接 e2e 用）与 C++ 测试目标；record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. SDK 准备脚本（15K 文件校验）与 Node 测试与编译错峰运行。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`; Node 侧 `node.exe --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` 与 `npm test`（`pi/`）；Python 打包测试 `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 升级后套件失败时定位是 SDK 行为变化还是 wrapper 假设失效 | 1–5 |
| `.agents/skills/tdd/SKILL.md` | AuthContext red/green 重做；破坏性变更的回归断言先红后绿 | 1–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 #2262 在 `mcp_bridge.ts` 的重叠） | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：版本唯一来源 = npm registry `dist-tags.latest`（记录 1.8.0 的 `dist.integrity` 与 `gitHead`）；上游行为以 1.8.0 CHANGELOG 与发行包 `dist/*.d.ts` 为准；receipt schema 不变（`sicnu.pi-receipt/1`），新增字段向后兼容。
2. **失败项处置**：1.8.0 上某条产品测试失败且根因是上游行为变化 → 以方案第 9 节验收矩阵为准调整 wrapper（不改 SDK 发行文件，补丁除外）并记 DECISIONS.md；根因无法定位 → 标 `blocked-upstream`；`SessionManager.open` 调用点无法确认语义 → 显式传 `sessionDir`（保守）并加测试；`appendUsage` 与既有 metrics 冲突 → 不接入，记 DECISIONS.md。
3. **命名/编号**：recipe 文件名含版本 `pi-1.8.0-*.json`；新测试 `pi/test/r41_c_e2e_pi_1_8.test.mjs`、`r41_c_session_dir.test.mjs`；研究记录 `docs/research/2026-12-08-pi-1-8-upstream.md`；devDependency 精确版本 `@earendil-works/pi-coding-agent@1.8.0`。
4. **资源与超时**：SDK 准备（下载 + 15K 文件校验）≤ 15 分钟，超时重试一次；Node 套件 ≤ 10 分钟；桥接单次 e2e ≤ 3 分钟。
5. **对外动作**：允许访问 npm registry 与 GitHub raw 下载 SDK、CHANGELOG 与测试对端（`--ignore-scripts`）；对 origin 只读 `git fetch`；push 仅在 runbook 第 8 步；禁止 npm 生命周期脚本、禁止上传补丁到上游、不向用户级 `~/.pi` 写入。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；P4/P5 实跑交 04。
7. **依赖新增**：仅 devDependency 一个精确版本包与 SDK 自身闭包内的 `pi-schema`（随锁文件）；产品运行时不新增其它依赖；Node 版本沿用台账钉定值（若 1.8.0 要求更高 Node，记 DECISIONS.md 并停止出 PR，写收尾报告）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 产品钉定 1.7.0（四处） | `pi/product-runtime/controlled-session.mjs:9`、`pi/product-runtime/checkpoint.mjs:9`、`src/agent/runtime/pi_process.cpp:265`、`:557` |
| npm latest 1.8.0（2026-12-03） | `Invoke-RestMethod https://registry.npmjs.org/@earendil-works/pi-coding-agent` → `dist-tags.latest = 1.8.0`；`time` 字段 |
| 1.8.0 破坏性变更 | 上游 `packages/coding-agent/CHANGELOG.md` [1.8.0] Breaking Changes：`getShellConfig()` Windows `commandTransport: "env"`；`SessionManager.open(path)` 无 `sessionDir` 时新会话落到 cwd 默认目录；`openrouter-images` 改名 |
| 1.8.0 新增 | 同上 Added：MCP `2026-07-28`、`pi.appendUsage()`、`mcp.json` `$schema`、`SessionManager.getCustomSessionDir()` |
| 1.8.0 闭包含新依赖 | npm registry `/1.8.0` → `@earendil-works/pi-schema@1.8.0`、`pi-ai@1.8.0`、`pi-mcp@1.8.0`、`pi-codemode@1.8.0`、`undici@8.12.4` |
| 上一波升级 PR 与 AuthContext 证据 | `git log --merges` → `Merge PR #2256 from zcode/pi-sdk-1-7-integration`；`docs/development/pi-product-agent/implementation-ledger.md` |
| 升级须走专门 PR 更新锁/制品/SBOM/补丁/验收 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8 节 |
| 桥接文件与清扫 PR 重叠 | `gh pr view 2262 --json files` 含 `pi/mcp_bridge.ts` |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | SDK 升级 | 1.8.0 recipe / 锁 / integrity / `pi-schema` notices / 补丁重定位与 hash；`--offline` 重建；四处置常量 |
| B | 破坏性变更适配 | `SessionManager.open` 显式 `sessionDir` + 测试；`getShellConfig` 零引用断言；`appendUsage` 接入（可选、向后兼容）；研究记录表 |
| C | 外部桥接对齐 1.8.0 | 隔离 `PI_CODING_AGENT_DIR` + 1.8.0 CLI e2e（`r41_*`）；`no_drift`；README 记录 `mcp.json` `$schema` 与 MCP 2026-07-28 兼容性（服务端仍 `initialize`） |
| D | 验证矩阵 | AuthContext red/green；Node/SDK 套件；`test_pi_process`、`test_pi_conversation_runtime`；Python 打包测试；台账 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 1.8.0 差异盘点 + 供应链值 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A：recipe / 锁 / notices / 补丁 / 重建 | 64 |
| 2 | 工作包 B：常量、握手、破坏性变更适配 | 58 |
| 3 | 工作包 B 续：`appendUsage` 指标接入（门控） | 50 |
| 4 | 工作包 C：桥接 e2e、隔离、文档 | 50 |
| 5 | 工作包 D：验证矩阵 | 50 |
| 6 | 研究记录 + 台账 + CHANGELOG | 18 |
| 7 | 交叉复核（3 只读子代理） | 20 |
| 8 | 复核发现修复 | 14 |
| 9 | Rebase + docs 同步 + PR | 14 |

## Required planning files

`.planning/pi-sdk-1-8-integration/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 1.8.0 差异表、供应链值）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 版本常量同步 → `rg -n '1\.7\.0' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp` → 0 命中；`rg -n '1\.8\.0' pi/product-runtime/controlled-session.mjs pi/product-runtime/checkpoint.mjs src/agent/runtime/pi_process.cpp` → ≥ 4 命中。
2. 离线重建与 red/green → `python scripts/prepare_pi_runtime.py --destination <prefix> --cache-dir <cache> --offline --node-archive <zip>` → 退出码 0；`node --test pi/product-runtime/test/auth-context.test.mjs` → 退出码 0。
3. 破坏性变更有断言 → `rg -n 'sessionDir' pi/product-runtime/*.mjs pi/product-runtime/test/*.test.mjs` → ≥ 2 命中；`rg -n 'getShellConfig' pi/ src/agent/runtime` → 0 命中。
4. Node/SDK 全套件与 C++ 侧 → `node.exe --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` → 0 失败 0 跳过；`QT_QPA_PLATFORM=offscreen ctest -R 'test_pi_process|test_pi_conversation_runtime' -j1` → 100% passed。
5. 打包测试 → `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → OK；notices 含 `pi-schema` → `rg -n 'pi-schema' <staging notices 路径>` → ≥ 1（路径记 EVIDENCE.md）。
6. 桥接 → `node --test pi/test/r41_c_e2e_pi_1_8.test.mjs pi/test/r41_c_session_dir.test.mjs` → 退出码 0；`npm test`（`pi/`）→ 0 失败；`node --test pi/test/no_drift.test.mjs` → 退出码 0；`rg -n 'mcp.schema.json' pi/README.md` → ≥ 1。
7. 研究记录存在 → `test -s docs/research/2026-12-08-pi-1-8-upstream.md` → exit 0。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-sdk-1-8-integration/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-sdk-1-8-integration/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-sdk-1-8-integration -b zcode/pi-sdk-1-8-integration origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-sdk-1-8-integration/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/pi-sdk-1-8-integration`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/pi-sdk-1-8-integration --title "feat(pi): 产品运行时 SDK 1.7.0 → 1.8.0、破坏性变更适配与外部桥接对齐" --body-file .planning/pi-sdk-1-8-integration/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、1.8.0 要求更高 Node、recipe 无法通过完整性校验）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
