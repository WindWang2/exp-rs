# GOAL — 02 · 基础完善：JSON 解析防御纵深 · 60 个未设栈深上限的 `CharReaderBuilder` 站点收口（#2862）

/goal-loop  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=10

> **Track branch:** `zcode/foundation-jsonio-defense-in-depth-202612` (worktree `../exp-rs-foundation-jsonio-defense-in-depth-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。**
> **Write scope:** `src/**` 中含 `Json::CharReaderBuilder` 且**不在任何开放 PR 文件清单内**的源文件（Phase 0 实时取清单；基线快照为 60 个：`src/agent/autonomy/autonomy_policy.cpp`、`src/agent/cartography/{solution_registry,style_spec}.cpp`、`src/agent/copilot_tool_gate.h`、`src/agent/harness/{capability_catalog,capability_knowledge,capability_relations}.cpp`、`src/agent/spatial_tools/{explain_step_tool,mission_tools,temporal_workspace_tools,vector_inspect_tool}.cpp`、`src/agent_loop/session_journal.cpp`、`src/agentbench/{case_schema,fake_agent,suite,trace}.cpp`、`src/app/{main_window_workbench,stac_client}.cpp`、`src/app/teaching/{lab_cockpit_dock,lab_operator_launch}.cpp`、`src/app/workbench/temporal_workbench_panel.cpp`、`src/app/workflow/pipeline_editor_dock.cpp`、`src/cli/{cli_agent_ops_commands}.cpp`、`src/contracts/{contract_descriptor,graph_assembly}.cpp`、`src/contracts/tool/contract_inventory_main.cpp`、`src/explain/adapters/workflow_projection.cpp`、`src/explain/guidance_store.cpp`、`src/faultlab/fault_scenario.cpp`、`src/geospatial/metadata/canonical_metadata.cpp`、`src/grader/grader_json.cpp`、`src/help/{help_content_store,terminology_provider}.cpp`、`src/lab/session_store.cpp`、`src/lab_pack/lab_pack.cpp`、`src/operators/runtime/python_script_operator.cpp`、`src/preflight/capability_mirror.cpp`、`src/processing/framework/output_catalog.cpp`、`src/recipes/{lab_document,lab_source,provider_interfaces,scientific_recipe}.cpp`、`src/runtime/worker/worker_protocol.h`、`src/scientific_state/{asset_state_json,model_sidecar}.cpp`、`src/scientific_state/model_sidecar.h`、`src/sdk/exprs/{ipc_envelope,plugin_discovery,plugin_manifest,plugin_package,plugin_snapshot}.cpp`、`src/teaching/{lab_completion_ledger,lab_draft_store,lab_session_state,verdict_stamp}.cpp`、`src/verify/{verify_pack,verify_types}.cpp`、`src/verify_adapters/bounded_io.cpp`、`src/workflow/{ir2_registry_node_executor,workflow_checkpoint}.cpp`）；`src/agent/harness/jsonio.h`（仅在需要新增助手时追加，不改既有签名）；`tests/**`（新增测试；`tests/CMakeLists.txt` 只追加自己的注册行）；`docs/development/json-io-boundaries.md`（新）；`.planning/foundation-jsonio-defense-in-depth-202612/`
> **Read-only:** 8 条开放 PR 改动的全部文件（含 `src/agent/harness/jsonio.h` 在 #2870 中的改动、`src/cli/cli_commands.cpp`、`src/cli/cli_project_ops.cpp`、`src/geospatial/io/finalize_manifest.cpp`、`src/geospatial/io/stage_ledger.cpp` 等 33 个同样含 `CharReaderBuilder` 的文件——它们随各自 PR 收口）；`.github/workflows/**`；`pi/**`、`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码
> **Baseline captured:** 2026-12-24 · `origin/master` = `8de0c23f4`（2026-12-22）· open PRs 8 · open issues 10

## Mission

OCR 深审的 #2759 把 19 个暴露于不可信输入的 jsoncpp 解析站点迁移到了 `sicnu::jsonio::parseBounded`（header-only，位于 `src/agent/harness/jsonio.h`：栈深上限 128、字节上限 256 KiB、异常捕获）。排查时另外发现一批站点仍在使用未设 `stackLimit` 的 `Json::CharReaderBuilder`，当时因为"位于内部可信路径"而未纳入，随后立为 #2862（开放，P2）。其风险定性是准确的：这些站点的输入并非直接外部可控，但深度嵌套或畸形文件——磁盘损坏、手工编辑、跨版本漂移、被攻陷的下游进程——仍可在解析阶段耗尽线程栈，而 jsoncpp 的栈溢出不是可捕获的异常，会直接终止进程。

今天的实际规模比 issue 记录的大：`git grep -l 'CharReaderBuilder' origin/master -- src` 命中 **93 个文件**。其中 33 个正被 8 条开放 PR 改动（随各自 PR 收口），剩余 **60 个文件**没有任何 PR 触碰，分布在 agent harness 与空间工具、agentbench、应用层工作台、教学与实验（lab、recipes、teaching、grading、verify）、SDK 插件（清单、包、快照、IPC 信封）、工作流检查点、worker 协议头等处。

做完之后：这 60 个文件逐个定信任级——输入可被外部或半外部影响的，迁移到 `parseBounded`（参数级 payload 沿用 16 MiB 上限的既有先例）；纯内部可信路径的，至少统一设置栈深上限；迁移过程不改变任何成功路径的解析结果（每个站点配"等价解析"测试）并各有"深嵌套输入被类型化拒绝而不崩溃"的用例；交付一个仓库内扫描脚本，使"未设上限的 `CharReaderBuilder`"从此可以在本地归零，并把 33 个由开放 PR 持有的站点列为这些 PR 合入后的复核项。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`，路径并集列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；`git grep -l 'CharReaderBuilder' -- src` 的实时清单与之做差，得到本 track 的站点表（文件 · 行号 · 调用上下文 · 当前上限设置）。差集与基线快照不一致时以实时结果为准并记录差异；本文 Write scope 与开放 PR 重叠的文件一律 `deferred-owned-by-<PR#>`。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`gh issue view 2862` 与 `gh issue view 2759` 正文（迁移约定、字节上限先例）；`review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md` 中关于启动期加载器与废弃 `Json::Reader` 的结论（"一个手改坏的 JSON 文件就能让桌面应用启动即崩"）。
5. 接口盘点写入 BASELINE.md：`jsonio.h` 的 `parseBounded` / `readFileBounded` / `copyString` 等既有助手的签名与默认值；每个站点当前使用的解析方式（`CharReaderBuilder` + `parseFromString`、`Json::Reader`、`fromString`）与错误处理方式（返回 bool、抛异常、忽略返回值）；各站点输入的来源分类（进程自身生成的状态回读 / 外部文件 / IPC 应答 / 网络或用户输入）。
6. 落盘 `.planning/foundation-jsonio-defense-in-depth-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-jsonio-defense-in-depth-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余站点清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算站点清单、信任级初判与开放 PR 的交集）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：迁移是否改变成功路径的解析结果、字节上限是否截断合法的大 payload、错误路径是否把"解析失败"静默当作空值继续、栈深上限对合法深度的误伤）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + #2862 的建议逐条 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-jsonio-defense-in-depth-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` ( Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/tdd/SKILL.md` | 每个站点先写"等价解析"与"深嵌套被拒绝"两条用例，再迁移 | R1–R9 |
| `.agents/skills/codebase-design/SKILL.md` | 信任级判定与助手选择：`parseBounded` 是唯一深 seam，站点只做薄接入 | R1 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R9, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：信任级三分类——**不可信**（网络、用户输入、IPC 应答、插件提供的文件）、**半可信**（磁盘上的状态/日志/清单，可能损坏或跨版本）、**可信**（进程内刚生成即回读的字符串）。不可信与半可信站点迁移 `sicnu::jsonio::parseBounded`；可信站点至少设置 `stackLimit`（取 128，与 `parseBounded` 默认一致）；字节上限：参数级 payload 用 16 MiB，其余沿用 256 KiB 默认，确有更大的合法负载时在 DECISIONS.md 记录依据与取值。
2. **失败项处置**：某站点迁移后既有测试失败且失败原因是合法负载超过字节上限 → 按第 1 条调整上限并记录；失败原因是解析结果变化 → 回退该站点并查差异（不得修改测试期望去适配）；站点位于开放 PR 文件 → `deferred-owned-by-<PR#>`；`jsonio.h` 本身在 #2870 的改动合入前需要新增助手 → 把助手先放在本 track 新建的 `src/agent/harness/jsonio_depth.h`（同样 header-only），合并后再择机并回。
3. **命名/编号**：扫描脚本 `scripts/dev/scan_json_reader_sites.py`（输出未设上限的站点清单，命中数 > 0 时退出码 1）；新增测试按模块归入 `tests/test_<module>_jsonio_sites.cpp`（CTest 同名）；文档 `docs/development/json-io-boundaries.md`；不新增 ADR。
4. **资源与超时**：单个站点的用例 + 迁移 + 定向测试 ≤ 15 分钟；每轮 ≤ 8 个站点；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；发现仍在使用废弃 `Json::Reader` 的站点一律列出（不在本 track 迁移范围时）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| #2862 的定性与建议 | `gh issue view 2862`："23 个文件仍使用未 pin `stackLimit` 的 `Json::CharReaderBuilder`…深度嵌套或畸形文件仍可在解析阶段耗尽线程栈。jsoncpp 的栈溢出不是可捕获异常，会直接终止进程"；建议"不可信或半可信的全部迁移 `sicnu::jsonio::parseBounded`…纯内部可信路径至少统一 pin `stackLimit`…参数级 payload 用 16 MiB 上限的既有先例" |
| 实际站点规模大于 issue 记录 | `git grep -l 'CharReaderBuilder' origin/master -- src` → 93 个文件（issue 记为 23，并注明"需重新核对"） |
| 其中无开放 PR 触碰的站点 | 93 个文件与 8 条开放 PR 文件并集（323 个）做差 → 60 个文件（清单见 Write scope） |
| 由开放 PR 持有的站点 | 交集 33 个文件，含 `src/cli/cli_commands.cpp`、`src/cli/cli_project_ops.cpp`、`src/geospatial/io/{finalize_manifest,stage_ledger}.cpp`、`src/agent/harness/jsonio.h`、`src/app/session/*`、`src/operators/runtime/python_environment.cpp` 等 |
| 既有有界解析助手 | `src/agent/harness/jsonio.h`：`inline bool parseBounded(std::string_view bytes, Json::Value &out, std::string *error, int stackLimit = 128, std::size_t maxBytes = 256 * 1024)`、`readFileBounded(...)`、`copyString/copyInt/copyBool/copyDouble` |
| 启动期坏 JSON 的既有结论 | `review/swarm-ui-agent-2026-12-08/FINAL_REPORT.md`：两条 P0 均为坏 JSON 导致的启动即崩（`AG-05-F01`、`AG-09-F01`） |
| 开放 issue 现状 | `gh issue list --state open` → 10 个：#2854–#2860（P2/P3 清单）、#2861（索引）、#2862（本 track）、#2865 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 站点表与扫描器 | 每个站点的信任级、输入来源、当前上限；`scripts/dev/scan_json_reader_sites.py`；首轮基线计数 |
| B（R2–R3） | 不可信与半可信站点迁移 | 迁移到 `parseBounded`；每个站点两条用例（等价解析、深嵌套被类型化拒绝）；按模块提交 |
| C（R4） | 可信站点统一上限 | 设置 `stackLimit`；扫描器计数归零 |
| D（R5–R8） | 深复核与既有套件回归 | 迁移站点的调用方错误路径核对（解析失败不得静默当作空值）；各模块既有定向套件复跑 |
| E（R9–R10） | 文档与收口 | `docs/development/json-io-boundaries.md`（信任级、上限取值、如何新增站点、扫描器用法）；33 个由开放 PR 持有站点的复核清单；PR_BODY 站点处置表 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 站点表落盘 + 开放 PR 交集 + GOAL/BASELINE 落盘 | 18 |
| 1–4（R1–R10，每轮 21） | 内循环：R1 站点表与扫描器；R2–R3 迁移；R4 上限统一；R5–R8 深复核与回归；R9–R10 文档与收口 | 210 |
| 5 | 测试收口 + 认证 | 34 |
| 6 | 交叉复核（3 只读子代理） | 20 |
| 7 | 复核发现修复 + Rebase + PR | 18 |

内循环协议（每轮）：① 从 BASELINE.md 站点表取一批（≤ 8 个）→ ② 写"等价解析"与"深嵌套被拒绝"两条用例（红）→ ③ 迁移或设置上限 → ④ `ctest -R <模块> -j1` → ⑤ commit（`refactor(<module>): bound jsoncpp parsing at <站点>`）→ ⑥ 更新 EVIDENCE.md 轮次表。循环出口：60 个站点全部有处置 / 达到 rounds<=10 / 阶段包线用尽。

## Required planning files

`.planning/foundation-jsonio-defense-in-depth-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含站点表、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 扫描器可用且归零 → `python scripts/dev/scan_json_reader_sites.py --root src` → 退出码 0，输出 `unbounded_sites=0`（开放 PR 持有的 33 个文件以 `--exclude-owned-by-open-prs` 参数排除，并在输出中单列计数）。
2. 站点处置表完整 → PR_BODY.md 中本 track 范围内每个文件一行，状态 ∈ {migrated-parseBounded, stackLimit-pinned, deferred-owned-by-…}；`open` 状态行数 = 0。
3. 每个迁移站点有两条用例 → `QT_QPA_PLATFORM=offscreen ctest -R '_jsonio_sites' -j1` → 100% passed（等价解析、深嵌套输入返回类型化错误且进程不终止）。
4. 成功路径解析结果不变 → 迁移站点的既有定向套件 `ctest -R 'agent|harness|agentbench|recipes|teaching|lab|verify|sdk|workflow|contracts|grader|scientific_state|explain' -j1` 中与本 track 触及文件对应的测试全绿（逐家族计数写入 EVIDENCE.md；既有失败逐条标注是否与本 track 相关）。
5. 文档存在 → `test -s docs/development/json-io-boundaries.md` → exit 0；含信任级定义与上限取值表。
6. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出。
7. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-jsonio-defense-in-depth-202612/REVIEW_LOG.md` → 0。
8. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-jsonio-defense-in-depth-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-jsonio-defense-in-depth-202612 -b zcode/foundation-jsonio-defense-in-depth-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-jsonio-defense-in-depth-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/foundation-jsonio-defense-in-depth-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-jsonio-defense-in-depth-202612 --title "refactor: JSON 解析防御纵深 —— 60 个未设栈深上限的 CharReaderBuilder 站点收口（#2862）" --body-file .planning/foundation-jsonio-defense-in-depth-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成轮次、站点处置现状、失败步骤原文、退出码），向用户报告后停止。
