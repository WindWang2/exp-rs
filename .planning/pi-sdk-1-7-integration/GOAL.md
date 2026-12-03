# GOAL — 03 · 最新 Pi 结合：产品运行时 SDK 1.5.2 → 1.7.0 · checkpoint 版本迁移 · 外部桥接对齐 1.7.0

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/pi-sdk-1-7-integration` (worktree `../exp-rs-pi-sdk-1-7-integration`, off `origin/master`)
> **Mode:** unattended long-running epic（三段按序：SDK 升级 → checkpoint 迁移 → 外部桥接；升级不完整时不得出"部分升级"的 PR）. Local build/test evidence only — never block on, trigger, or cite online CI.
> **Write scope:** `pi/product-runtime/**`（含新增 `checkpoint_migrate.mjs`）；`scripts/prepare_pi_runtime.py`；`src/agent/runtime/pi_process.cpp`、`pi_conversation_runtime.cpp`（仅 SDK 事件名/握手变化）；`src/agent/runtime/conversation_checkpoint_store.{h,cpp}`、`agent_conversation_runtime.h`（版本准入与 `HistoryOnly`）；`src/agent/agent_copilot_dock_widget.cpp`（仅恢复状态文案分支——与 track 05 重叠，rebase 可合）；`tests/test_pi_*`、`tests/test_pi_runtime_packaging.py`、`tests/test_pi_product_packaging.py`、`tests/test_conversation_checkpoint_store.cpp`；`pi/exp-rs-spatial.ts`（除 prompts 映射段 → 02）、`pi/mcp_bridge.ts`、`pi/test/**`（新增 `r40_*`）、`pi/knowledge/spatial-algorithm-guide.md`、`pi/knowledge/capability-*.md`（index 除外）、`pi/README.md`、`pi/roles/README.md`、`pi/package.json`（devDependency）；`docs/development/pi-product-agent/**`、`docs/agent/pi-external-bridge.md`（新）；`.planning/pi-sdk-1-7-integration/`
> **Read-only:** `src/app/**`（除 dock 文案分支）；`src/agent/mcp_server.cpp`（服务端协议不改）；`src/agent/llm_config_manager.*`
> **Baseline captured:** 2026-12-02 · `origin/master` = `c728cf9a` · 11 open PRs #2241–#2252（全部 fix/merge）· 43 open issues · npm `@earendil-works/pi-coding-agent` latest = 1.7.0（2026-11-27）

## Mission

产品内副驾驶把 Pi SDK 钉在 1.5.2：`pi/product-runtime/controlled-session.mjs:9`、`pi/product-runtime/checkpoint.mjs:7`、`src/agent/runtime/pi_process.cpp:250` 与 `:542`。npm 最新为 1.7.0，中间 1.6.0 把 `undici` 升到 8.12.4 修复六条安全公告（产品网络栈随 SDK 发布），1.7.0 删除了 `enableInstallTelemetry` / `PI_TELEMETRY` 并让 `createAgentSessionServices()` 以 `diagnostics` 返回 `models.json` 错误，1.6.1 用 `notices.*` 取代 `showCacheMissNotices`。产品 wrapper 还带一个 `AuthContext` 补丁（阻断 ambient env/file 探测；原版诱饵环境发现 44 个 OpenAI 模型、补丁后 0），升级后必须重做 red/green。

升级的直接后果是 `conversation_checkpoint_store.cpp:128` 只认 1.5.2——旧检查点会被整体拒绝，而 P3 的设计本意是"恢复只显示历史、不提交 prompt 或不重放原生任务"。正确迁移不是让 1.7.0 的 SDK 加载 1.5.2 的会话树，而是把旧检查点降级为 history-only。外部桥接（ADR 0122，`pi/exp-rs-spatial.ts` + `mcp_bridge.ts`）的全部测试也都以 1.5.2 时代的 Pi 运行时写成，需在 1.7.0 的独立 CLI 上重新证明。

做完之后：recipe/锁/integrity/补丁指向 1.7.0，四处置常量同步，AuthContext red/green 重做，Node/SDK 套件与 C++ 侧测试通过；store 有版本准入表（当前钉定 → 完整恢复；1.5.2 → history-only；更新版本 → 类型化拒绝），Node 侧 `checkpoint_migrate.mjs` 做投影迁移，Dock 三态文案双语；外部桥接在隔离 `PI_CODING_AGENT_DIR` 下用 1.7.0 CLI 完成 e2e，`no_drift` 通过，knowledge 与算子目录对齐，README 记录 1.7.0 加载方式。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline c728cf9a..origin/master` 全文粘入 BASELINE.md。
2. 开放 PR 清单：优先 `gh pr list --state open --limit 50 --json number,title,headRefName,files`；`gh auth status` 失败时改用无认证 REST：`Invoke-RestMethod 'https://api.github.com/repos/WindWang2/exp-rs/pulls?state=open&per_page=100'`。两者都失败 → 记 `UNDETERMINED`，按本地 `git log origin/master` 继续。
3. 与本文 Write scope 比对每个开放 PR 的改动文件；重叠文件从本 track 写范围剔除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/swarm-full-2026-11-10/FINAL_REPORT.md` 中 `src/agent/runtime` 与 `pi/` 相关发现（F-PI-1/F-PI-2 漂移守卫来历）；`review/PROMPT_DEFECTS.md` Part II；`docs/agents/goal-template.md`；`docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8–10 节；`docs/development/pi-product-agent/implementation-ledger.md`、`conversation-recovery.md`、`model-validation.md`；`docs/research/2026-11-15-vendored-pi-agent-upstream.md`；`docs/adr/0122-pi-spatial-intelligence-layer.md`；`pi/README.md`、`pi/test/no_drift.test.mjs`。
5. 上游差异盘点：下载 1.5.2 → 1.7.0 的 CHANGELOG（`packages/coding-agent/CHANGELOG.md`）三段全文粘入 BASELINE.md；`rg -n 'enableInstallTelemetry|PI_TELEMETRY|showCacheMissNotices|render\(|ctx\.ui|PI_CODING_AGENT_DIR|agent-dir' pi/ scripts/prepare_pi_runtime.py tests/ src/agent/runtime` 记录命中；`npm view @earendil-works/pi-coding-agent@1.7.0 dist.integrity dist.tarball` 记录供应链值。
6. 落盘 `.planning/pi-sdk-1-7-integration/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/pi-sdk-1-7-integration/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 9 步出 PR，PR_BODY.md 顶部声明未完成项清单；若 recipe 无法在 1.7.0 上通过完整性校验，则不出 PR、写收尾报告。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对上游 CHANGELOG 三段与产品引用面；输出与开放 PR / 02 / 05 的重叠）；#2 = Phase 7 对抗审查（供应链：integrity/SRI/补丁 hash 闭合、握手校验绕过、已删除设置引用；迁移：旧 SDK 会话树是否可能被新 SDK 加载、history-only 是否可能触发重放；桥接：隔离 agent dir 是否真隔离、e2e 是否依赖网络/全局安装）；#3 = Phase 7 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 方案第 9 节验收矩阵"SDK 与模型兼容 / 默认行为收口 / 依赖/许可"三行 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI**: never wait on, trigger, or cite GitHub Actions. Local evidence only → `.planning/pi-sdk-1-7-integration/EVIDENCE.md`. Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`) to produce the `--mcp` 二进制（桥接 e2e 用）与 C++ 测试目标；record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. SDK 准备脚本（15K 文件校验）与 Node 测试与编译错峰运行。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`; Node 侧 `node.exe --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` 与 `npm test`（`pi/`）；Python 打包测试 `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 升级后套件失败时定位是 SDK 行为变化还是 wrapper 假设失效 | 1–5 |
| `.agents/skills/tdd/SKILL.md` | AuthContext red/green 重做；准入表四类夹具；e2e 先红后绿 | 1–5 |
| `.agents/skills/code-review/SKILL.md` | Phase 7 子代理 #2/#3 的审查流程 | 7 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 4 步 rebase 冲突（含与 02 在 `exp-rs-spatial.ts`、与 05 在 dock 文案的重叠） | 9 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：版本唯一来源 = npm registry `dist-tags.latest`（记录 1.7.0 的 `dist.integrity` 与 `gitHead`）；补丁以 `.patch` 随 recipe 走；checkpoint 准入表 `{当前钉定: FullRestore, "1.5.2": HistoryOnly, 更高语义版本: checkpoint-newer-than-runtime, 其它: Reject}`；上游行为以 1.7.0 CHANGELOG 与发行包 `dist/*.d.ts` 为准。
2. **失败项处置**：1.7.0 上某条产品测试失败且根因是上游行为变化 → 以方案第 9 节验收矩阵为准调整 wrapper（不改 SDK 发行文件，补丁除外）并记 DECISIONS.md；根因无法定位 → 标 `blocked-upstream`；旧 envelope 校验失败 → 拒绝且不迁移（`checkpoint-invalid`）；桥接既有测试因上游破坏性变更失败 → 调整断言并逐条记录依据。
3. **命名/编号**：recipe 文件名含版本 `pi-1.7.0-*.json`；receipt schema 不变（`sicnu.pi-receipt/1`）；Node 模块 `pi/product-runtime/checkpoint_migrate.mjs`（导出 `migrateCheckpoint`）；store 字段 `restoreMode: "full" | "history-only"`、`migratedFrom`；错误码 `checkpoint-newer-than-runtime`、`checkpoint-unsupported-version`、`checkpoint-too-large`；新测试 `r40_c_e2e_pi_1_7.test.mjs`、`r40_c_agent_dir_isolation.test.mjs`、`checkpoint-migrate.test.mjs`；devDependency 精确版本 `@earendil-works/pi-coding-agent@1.7.0`。
4. **资源与超时**：SDK 准备（下载 + 15K 文件校验）≤ 15 分钟，超时重试一次；Node 套件 ≤ 10 分钟；迁移单次 ≤ 5 s / ≤ 1 MiB；桥接单次 e2e ≤ 3 分钟。
5. **对外动作**：允许访问 npm registry 与 GitHub raw 下载 SDK、CHANGELOG 与测试对端（`--ignore-scripts`）；对 origin 只读 `git fetch`；push 仅在 runbook 第 8 步；禁止 npm 生命周期脚本、禁止上传补丁到上游、不向用户级 `~/.pi` 写入。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；P4/P5 验收交 04。
7. **依赖新增**：仅 devDependency 一个精确版本包；产品运行时不新增依赖；Node 版本沿用 24.22.3（若 1.7.0 要求更高 Node，记 DECISIONS.md 并停止出 PR，写收尾报告）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 四处版本常量 = 1.5.2 | `pi/product-runtime/controlled-session.mjs:9`、`pi/product-runtime/checkpoint.mjs:7`、`src/agent/runtime/pi_process.cpp:250`、`:542` |
| npm latest 1.7.0（2026-11-27）；1.6.1（11-25）；1.6.0（11-20） | `Invoke-RestMethod https://registry.npmjs.org/@earendil-works/pi-coding-agent` → `dist-tags.latest = 1.7.0`；`time` 字段 |
| 1.7.0 删除 telemetry 设置、`createAgentSessionServices()` 返回 diagnostics | 上游 `packages/coding-agent/CHANGELOG.md` [1.7.0] Breaking Changes / Fixed |
| 1.6.0 undici 8.12.4（六条安全公告）、`render()` readonly | 同上 [1.6.0] Breaking Changes / Changed |
| 1.6.1 `notices.*` 取代 `showCacheMissNotices` | 同上 [1.6.1] Breaking Changes |
| AuthContext 补丁 red/green 证据 | `docs/development/pi-product-agent/implementation-ledger.md` P0 段（44 → 0 模型） |
| store 只接受 1.5.2 | `src/agent/runtime/conversation_checkpoint_store.cpp:128` |
| P3 恢复语义 | 台账 P3 段："恢复只初始化内存 SDK 并显示历史，不提交 prompt 或不重放原生任务" |
| 外部桥接与漂移守卫 | `pi/README.md`（dependency-free、自持 transport、`no_drift.test.mjs`）；`pi/test/r25_c_e2e_real_host.test.mjs`、`fake_mcp_server.mjs` |
| 升级须走专门 PR 更新锁/制品/SBOM/补丁/验收 | `docs/superpowers/plans/2026-11-15-vendored-pi-product-agent.md` 第 8 节 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | SDK 升级 | 1.7.0 recipe / 锁 / integrity / 补丁重定位与 hash；`--offline` 重建；四处置常量；已删除设置零引用；`diagnostics` 透传；许可证 notices |
| B | checkpoint 迁移 | store 准入表 + `restoreMode` / `migratedFrom` + 三类拒绝码；`checkpoint_migrate.mjs`（history-only 投影，`droppedEntries`）；`HistoryOnly` 不初始化 SDK 会话；Dock 三态文案双语 |
| C | 外部桥接对齐 | 1.7.0 CLI + 隔离 `PI_CODING_AGENT_DIR` e2e；隔离测试；`no_drift`；knowledge 校正；README（1.7.0 加载、`--agent-dir`、内建 MCP 可选片段）；`docs/agent/pi-external-bridge.md` |
| D | 验证矩阵 | AuthContext red/green；Node/SDK 套件；`test_pi_process`、`test_pi_conversation_runtime`、`test_conversation_checkpoint_store`；Python 打包测试；台账 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 上游差异盘点 + 供应链值落盘 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A：recipe / 锁 / 补丁 / 重建 | 64 |
| 2 | 工作包 A 续：常量、握手、行为适配、diagnostics | 56 |
| 3 | 工作包 B：准入表、迁移投影、Dock 文案 | 56 |
| 4 | 工作包 C：桥接 e2e、隔离、knowledge、文档 | 50 |
| 5 | 工作包 D：验证矩阵 | 50 |
| 6 | 台账更新 + CHANGELOG + 认证 | 18 |
| 7 | 交叉复核（3 只读子代理） | 20 |
| 8 | 复核发现修复 | 12 |
| 9 | Rebase + docs 同步 + PR | 12 |

## Required planning files

`.planning/pi-sdk-1-7-integration/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含上游差异表、供应链值）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。按需追加：`CAPABILITY_MATRIX.md`（1.5.2 vs 1.7.0 行为对照）。

## Completion gate

1. 版本常量同步 → `rg -n '1\.5\.2' pi/product-runtime/*.mjs src/agent/runtime/pi_process.cpp` → 0 命中；`rg -n '1\.7\.0' pi/product-runtime/controlled-session.mjs pi/product-runtime/checkpoint.mjs src/agent/runtime/pi_process.cpp` → ≥ 4 命中。
2. 离线重建与 red/green → `python scripts/prepare_pi_runtime.py --destination <prefix> --cache-dir <cache> --offline --node-archive <zip>` → 退出码 0；`node --test pi/product-runtime/test/auth-context.test.mjs` → 退出码 0（原版夹具发现模型 > 0、补丁后 = 0）。
3. Node/SDK 全套件与 C++ 侧 → `node.exe --test --test-concurrency=1 pi/product-runtime/test/*.test.mjs` → 0 失败 0 跳过；`QT_QPA_PLATFORM=offscreen ctest -R 'test_pi_process|test_pi_conversation_runtime|test_conversation_checkpoint_store' -j1` → 100% passed。
4. 打包测试 → `python -I -B -m unittest discover -s tests -p 'test_pi_*packaging.py' -v` → OK。
5. 已删除设置零引用、diagnostics 有测试 → `rg -n 'enableInstallTelemetry|PI_TELEMETRY|showCacheMissNotices' pi scripts src/agent/runtime tests` → 0；`rg -n 'diagnostics' pi/product-runtime/test/*.test.mjs` → ≥ 1。
6. 迁移四类夹具 → `node --test pi/product-runtime/test/checkpoint-migrate.test.mjs` → 退出码 0（篡改拒绝、`droppedEntries`）；store 测试含 `restoreMode == history-only && migratedFrom == "1.5.2"`、`checkpoint-newer-than-runtime`、原记录 SHA 不变；`test_pi_conversation_runtime` 断言 history-only 时 `startSession` 调用次数 = 0。
7. 桥接 → `node --test pi/test/r40_c_e2e_pi_1_7.test.mjs pi/test/r40_c_agent_dir_isolation.test.mjs` → 退出码 0；`npm test`（`pi/`）→ 0 失败；`node --test pi/test/no_drift.test.mjs` → 退出码 0；`rg -n '1\.7\.0' pi/README.md` → ≥ 1。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/pi-sdk-1-7-integration/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/pi-sdk-1-7-integration/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-pi-sdk-1-7-integration -b zcode/pi-sdk-1-7-integration origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/pi-sdk-1-7-integration/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个 Phase 完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应 Phase 小节。
4. 每个 Phase commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
6. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
7. `git push -u origin zcode/pi-sdk-1-7-integration`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 10 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
8. `gh pr create --base master --head zcode/pi-sdk-1-7-integration --title "feat(pi): 产品运行时 SDK 1.5.2 → 1.7.0、checkpoint 版本迁移与外部桥接对齐" --body-file .planning/pi-sdk-1-7-integration/PR_BODY.md`。Do not merge. Do not wait for checks. Report the PR URL and stop.
9. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 6 步断言；仍 do not merge。
10. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、1.7.0 要求更高 Node、recipe 无法通过完整性校验）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
