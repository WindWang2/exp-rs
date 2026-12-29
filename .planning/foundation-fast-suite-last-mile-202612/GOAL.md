# GOAL — 02 · 基础完善：全量快速套件最后 7 条 · 本地门禁自测 · 翻译新鲜度（封闭清单）

/goal-loop  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=8

> **Track branch:** `zcode/foundation-fast-suite-last-mile-202612` (worktree `../exp-rs-foundation-fast-suite-last-mile-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 这是一个**封闭清单**的循环：清单 = #3016 收尾时全量快速套件剩余的 7 条（外加 Phase 8 之后可能新出现的红，由 Phase 0 的基线全量确定）；**全量快速套件在本 track 中只运行两次**——Phase 0 的基线一次、收尾一次——其余验证一律是定向测试。
> **Write scope:** `scripts/local-gate.sh`（仅：门禁自测所暴露的退出码或步骤语义缺陷）；`tests/test_local_gate_semantics.sh`（仅：夹具与断言的修正）与 `tests/CMakeLists.txt` 中该测试的注册行（补 `LABELS SLOW`）；`tests/test_app_swarm_w4_21.cpp`、`tests/test_mixed_swarm_w4_34.cpp`、`tests/test_buildci_swarm_w6b_55.cpp`、`tests/test_xui02_theme_scaling_bypass.cpp`（仅与 7 条对应的用例及其 needle）；`src/agent/llm_settings_dialog.cpp`（仅 source-pin 所钉住的 `statusOk( SicnuUi::Tokens::themeIsDark… )` 一处——若裁决为补回源码）；`tools/X-UI-02/baseline.json`（仅 `stylesheet_font` 基线随已还清的债务下调）；`resources/translations/sicnu_zh_CN.ts`（仅 Phase 0 复现出的未翻译或过期条目——经 `sicnu_i18n_update` 再生成后填译，不手写结构）；`scripts/check_translation_freshness.py`（仅当 `find_lupdate()` 的缺陷——对 `$LUPDATE` 不做存在性检查、抛未捕获的 `FileNotFoundError` 而违背其自身"环境错误 = exit 2"的契约——在本 track 中被复现时修掉）；`docs/development/master-residuals.md`（追加 7 条处置）；`.planning/foundation-fast-suite-last-mile-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #3002、#3015 改动的文件（Phase 0 取清单；`cmake/modules.json`、`tests/CMakeLists.txt` 为公共文件——本 track 只动 `test_local_gate_semantics` 的注册行）；`cmake/modules.json`、`cmake/SicnuDomains.cmake`（`module_registry` 归 01）；`pi/**`、`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码（翻译条目只加在 `.ts` 里，不改上游源码）；`src/**` 中除上面点名的一处之外的全部文件
> **Baseline captured:** 2026-12-28 · `origin/master` = `535b0b2ba`（2026-12-28）· open PRs 2（#3002、#3015）

## Mission

全量快速套件已经走到最后一段路：#2883 的终跑是 7 条失败，#3016（今天合入）把其中 5 个"基线红"目标、3 条范围外 P1 与 lab14 配方处理掉，自己的收尾全量还剩 **7 条**，并在 PR 正文的「未通过」表里逐条写明"均非本 PR 引入"：

| # | 用例 | #3016 给出的原因 |
| --- | --- | --- |
| 1 | `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens` | master 既有漂移（源钉住）：`src/agent/llm_settings_dialog.cpp` 缺 `statusOk( SicnuUi::Tokens::themeIsDark…`；被钉文件零触碰 |
| 2 | `test_mixed_swarm_w4_34::expression line edits validate for real…` | master 既有漂移（源钉住）：needle `parserError() const { return true; }` 缺失 |
| 3 | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels` | master 既有漂移（登记表）：唯一违规名 `test_local_gate_semantics`（`add_test` 缺 `LABELS SLOW`） |
| 4 | `test_xui02_theme_scaling_bypass` | master 既有漂移（棘轮基线）：`rs_georef_flowchart_widget.cpp: stylesheet_font shrank 5 -> 2 — debt repaid! update baseline.json` |
| 5 | `test_local_gate_semantics` | master 既有漂移（local-gate 自测）：pass-path 夹具 exit 1；`scripts/local-gate.sh` 零触碰 |
| 6 | `module_registry` | master 既有漂移（库拆分登记）——**归 01，本 track 不处理** |

这里的 3 和 5 是同一件事的两面：#2917 给本地门禁加了一个自测 `test_local_gate_semantics`，注册为 `TIMEOUT 600` + `LABELS FAST`——这违反了另一条既有门禁（第 3 条："分钟级的直接 `add_test` 必须带显式的 SLOW 标签"）；同时这个自测自己的"通过路径"夹具在主干上退出码为 1。也就是说，**为门禁新加的自测，既违反了一条旧门禁，自身也是红的**。第 1、2 条是另一类：测试把一条源码契约"钉"在某个字符串上（`statusOk( SicnuUi::Tokens::themeIsDark` 、`parserError() const { return true; }`），而 Phase 0 的解环（#2993："`llm_settings_dialog.cpp` 改为本地状态色辅助函数（保持 `src/app/design_tokens.h` 原色以兼容 `test_theme_selector_parity`）"）恰好在同一时期改动了这段代码——需要裁决是源码丢了令牌取色、还是测试的 needle 过期。

做完之后：这 5 条（第 6 条除外）在本机全部通过，或对应条目有书面理由移交；`test_local_gate_semantics` 带上 `LABELS SLOW` 且其四种路径的退出码断言全部成立；`local-gate.sh --fast` 的通过路径在沙箱夹具里确实退出 0；收尾全量快速套件的 failed 数较基线下降，剩余每条都有归属。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 535b0b2ba..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。#3002 与 #3015 的路径列入 `OWNED_BY_OPEN_PR` 表；本文 Write scope 与之重叠的文件剔除并记 DECISIONS.md（已知重叠：`tests/CMakeLists.txt`、`.gitignore`——本 track 只改自己的一行 / 一节）；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序记录：`.planning/foundation-residual-red-zero-202612/PR_BODY.md`（#3016）的「未通过」表与 `docs/development/master-residuals.md`；`.planning/local-gate-green-202612/{PR_BODY.md,EVIDENCE.md}`（#2917：自测脚本的设计、"本机未验证项"一节）；`gh pr view 2993`（Phase 0 对 `llm_settings_dialog.cpp` 的改动说明）；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`。
5. **基线全量（本 track 的第一次也是 Phase 0 唯一一次）**：按 Build resources 配置并构建测试目标后，`python scripts/dev/run_fast_suite.py` 跑一次全量，把 `summary.json` 的失败清单**全文**粘入 BASELINE.md——这是本 track 的工作清单：#3016 列出的 6 条（第 6 条除外）加上 Phase 8 之后新出现的红。清单之外的失败不在本 track 范围。
6. 逐条定向复现并把失败断言原文粘入 BASELINE.md。对 source-pin 的两条（第 1、2 条），同时取：测试中 needle 的完整上下文、被钉源文件在 `origin/master` 上的对应代码段、以及 `git log -3 --format='%h %ad %s' --date=short -- <源文件>` 与 `git log -1 -- <测试文件>`——用来判定是"源码在测试之后改了、丢了契约"还是"测试钉的是旧实现"。
7. `test_local_gate_semantics` 的失败定位：单独运行 `bash tests/test_local_gate_semantics.sh`，把输出粘入 BASELINE.md；读 `scripts/local-gate.sh` 的步骤 6（words）与步骤 7（github）在自测沙箱（一个只含门禁副本与 planning 目录的临时 git 仓库）中的行为，找出"通过路径"为何退出 1。
8. 翻译新鲜度的现状：`python scripts/check_translation_freshness.py --repo-root .` 的退出码与输出粘入 BASELINE.md（#3014 记录其在主干上为红：`QgsAbstractContentCache` / `QgsProjectStoredObjectManagerModel` 的 4 条消息；而当前 `.ts` 中这四个 context 均无 `unfinished`——以本机复现为准）。
9. 落盘 `.planning/foundation-fast-suite-last-mile-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-fast-suite-last-mile-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复现清单并核对 source-pin 两条的提交先后）；#2 = 内循环对抗审查 + Phase 6 复审（P0/P1：测试修复是否弱化 oracle——尤其不得把 source-pin 改成"只要文件存在就通过"；`local-gate.sh` 的修改是否改变了真实门禁的退出码语义——自测夹具的修正不得让"失败路径"变成通过；补回源码是否引入与 `test_theme_selector_parity` 的冲突；翻译是否有语义错误）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-fast-suite-last-mile-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 全量快速套件单次约 90–110 分钟，本 track 只跑两次（基线与收尾）。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；收尾运行 `bash scripts/local-gate.sh --fast`（要求退出码 0）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | source-pin 两条的归因（源码丢了契约，还是 needle 过期）；自测通过路径为何退出 1 | R1–R6 |
| `.agents/skills/tdd/SKILL.md` | 源码侧修复先写失败用例；自测夹具修正前后对比四种路径 | R1–R7 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R6, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：工作清单以 Phase 0 基线全量的 `summary.json` 为准（#3016 的表作为对照）；source-pin 的契约以**测试钉住的那一行所表达的意图**为准——它是否仍然成立，由被钉源码的提交历史与同期的 ADR / PR 说明判定；每条处置状态 ∈ {fixed-source, fixed-test, fixed-registration, fixed-fixture, closed-as-passing, deferred-owned-by-<track>}。
2. **失败项处置**：source-pin 的意图仍成立而源码丢了它（例如状态色确实应来自设计令牌）→ `fixed-source`，补回源码并保持 `test_theme_selector_parity` 通过；意图已被有意变更（PR 说明写明改为本地辅助函数）→ `fixed-test`，把 needle 更新为新契约并写明依据；两者都无法判定 → 取保持令牌取色的一侧（与 `CLAUDE.md` 第 8 节"设计令牌须同步"一致），并标 `needs-contract-review` 写入 PR_BODY；`test_xui02_theme_scaling_bypass` 的棘轮基线只在债务**减少**方向上下调，并复跑确认 widget 的实际值与基线一致；`test_local_gate_semantics` 补 `LABELS SLOW`；其通过路径的失败若源于 `local-gate.sh` 在沙箱中的真实缺陷 → 修脚本；若源于夹具假设（例如步骤名或参数在新版本中变化）→ 修夹具；`check_translation_freshness.py` 的 `find_lupdate()` 缺陷被复现 → 补存在性检查并映射为 exit 2；清单之外的新红 → 记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 并写明归属，不处理。
3. **命名/编号**：处置台账追加在 `docs/development/master-residuals.md`（每条含状态、根因、用例名、复现命令）；不新增 ADR；不新增测试文件（`local-gate` 自测的修正并入既有 `tests/test_local_gate_semantics.sh`）。
4. **资源与超时**：单条的复现 + 归因 + 修复 + 定向测试 ≤ 30 分钟；每轮 ≤ 3 条；两次全量各 ≤ 150 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；不改写其它 track 的 `.planning/` 历史文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；`module_registry` 归 01；`include_root_policy` 归 #3002；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 全量套件余留 7 条且有逐条原因 | `.planning/foundation-residual-red-zero-202612/PR_BODY.md`（#3016）「未通过（fast suite 剩余 7 条，均非本 PR 引入）」：6 行列表 + `module_registry`（归 01） |
| source-pin 两条的 needle 仍存在于测试、源码中已无对应字符串 | `git grep -n 'parserError() const { return true; }' origin/master -- src tests` → 仅 `tests/test_mixed_swarm_w4_34.cpp:98`；`git grep -n -E 'statusOk\|themeIsDark' origin/master -- src/agent/llm_settings_dialog.cpp` → 0 命中 |
| `llm_settings_dialog.cpp` 的同期改动 | PR #2993（Phase 0）："`llm_settings_dialog.cpp` 改为本地状态色辅助函数（保持 `src/app/design_tokens.h` 原样以兼容 `test_theme_selector_parity`）" |
| 自测的注册方式违反 SLOW 分层规则 | `tests/CMakeLists.txt:21086-21093`：`add_test(NAME test_local_gate_semantics … TIMEOUT 600 … LABELS FAST)`；`tests/test_buildci_swarm_w6b_55.cpp:262`：`TEST_CASE("minute-scale direct add_test gates carry explicit slow tier labels …")` |
| 自测自身在主干上失败 | #3016「未通过」第 5 行：`test_local_gate_semantics` — "pass-path 夹具 exit 1；`scripts/local-gate.sh` 零触碰" |
| 自测的设计 | `tests/test_local_gate_semantics.sh:9-13`：四条路径（pass → 0；failure → 非 0；工具缺失 → 0 且输出含 `not-executed`，`--strict` → 非 0；空选择 → 非 0）；通过路径为 `--fast --skip configure,build,ctest,node,translations` |
| 棘轮基线 | `tools/X-UI-02/baseline.json` 中 `stylesheet_font` 当前值；#3016："stylesheet_font shrank 5 -> 2 — debt repaid! update baseline.json" |
| 翻译门禁的记录彼此不一致 | #3014：translations 步失败于 `QgsAbstractContentCache` / `QgsProjectStoredObjectManagerModel` 的 4 条消息；当前 `.ts` 中这四个 context 各 2 条消息、`unfinished` 为 0——需以本机复现为准 |
| `find_lupdate()` 的已知缺陷 | `.planning/local-gate-green-202612/PR_BODY.md`（#2917）「范围外发现」P3："`find_lupdate()` 对 `$LUPDATE` 不做存在性检查…以未捕获的 `FileNotFoundError` 退出（exit 1），违背其自身「环境错误 = exit 2」契约" |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → #3002、#3015；与本 track 的重叠仅 `tests/CMakeLists.txt`（本 track 只动 `test_local_gate_semantics` 的注册行）与 `.gitignore` |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1） | 本地门禁自测 | `test_local_gate_semantics` 的通过路径在沙箱夹具中退出 0；四种路径断言全部成立；注册行补 `LABELS SLOW`（`test_buildci_swarm_w6b_55` 随之通过） |
| B（R2–R3） | source-pin 两条 | 逐条裁决（`fixed-source` / `fixed-test`），配回归用例；`test_theme_selector_parity` 不受影响 |
| C（R4） | 棘轮基线与翻译 | `X-UI-02` 基线随债务减少下调；翻译新鲜度门禁在本机复现后处置（补译或修 `find_lupdate()`） |
| D（R5–R7） | 基线全量中的其余条目 | Phase 0 清单内、上文未点名的条目逐条处置；清单外的新红登记归属 |
| E（R8） | 收尾全量与台账 | 第二次（收尾）全量快速套件；`docs/development/master-residuals.md` 追加处置；PR_BODY 的两张表（处置表、未通过表） |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 基线全量（第 1 次）+ 逐条定向复现 + source-pin 的提交先后 + GOAL/BASELINE 落盘 | 38 |
| 1–4（R1–R8，每轮 24） | 内循环：R1 门禁自测；R2–R3 source-pin；R4 基线与翻译；R5–R7 其余条目；R8 收尾全量（第 2 次）与台账 | 192 |
| 5 | 认证（`local-gate --fast` 退出码 0）+ 文档 | 26 |
| 6 | 交叉复核（3 只读子代理） | 24 |
| 7 | 复核发现修复 + Rebase + PR | 20 |

内循环协议（每轮）：① 从 BASELINE.md 清单取一至三条 → ② 定向复现并归因 → ③ 写失败用例（源码侧）或确认 oracle 不变（测试侧）→ ④ 最小修复 → ⑤ `ctest -R '<目标>' -j1` → ⑥ commit → ⑦ 更新 EVIDENCE.md 轮次表。循环出口：清单内条目全部有处置 / 达到 rounds<=8 / 阶段包线用尽。R8 执行收尾全量（仅此一次）。

## Required planning files

`.planning/foundation-fast-suite-last-mile-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含基线全量的失败清单、复现原文、source-pin 的提交先后）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 门禁自测 → `ctest -R '^test_local_gate_semantics$' -j1` → 100% passed；`ctest -R '^test_buildci_swarm_w6b_55$' -j1` → 100% passed；`rg -n -A6 'NAME test_local_gate_semantics' tests/CMakeLists.txt` 含 `LABELS SLOW`。
2. source-pin 两条 → `ctest -R 'llm settings status colors|expression line edits validate' -j1` → 100% passed，或对应条目为 `needs-contract-review` 并在 PR_BODY 中列出两种读法与所取一侧；`ctest -R '^test_theme_selector_parity$' -j1` → 100% passed。
3. 棘轮与翻译 → `ctest -R '^test_xui02_theme_scaling_bypass$' -j1` → 100% passed，且 `tools/X-UI-02/baseline.json` 中 `stylesheet_font` 的变化方向为下调；`python scripts/check_translation_freshness.py --repo-root .` → PASS，或其失败条目在 PR_BODY 中逐条列出并注明归属。
4. 处置台账完整 → `docs/development/master-residuals.md` 中本 track 小节覆盖基线清单内每一条，状态均在第 1 条 Autonomy default 的集合内；`open` 状态行数 = 0。
5. 收尾全量 → EVIDENCE.md `FAST_SUITE` 节含 passed / failed / skipped / Not Run 四个计数与总耗时；failed 数不多于基线（#3016 的 6 条 + 新红）减去本 track 判为 fixed 的条数；剩余每条在 PR_BODY 的「未通过」表中有类别、复现命令与归属。
6. oracle 不减弱 → 把失败测试改成跳过的条目数 = 0；source-pin 的 needle 未被放宽为"文件存在即通过"（对抗审查逐条确认，结论写入 REVIEW_LOG）。
7. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（完整摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-fast-suite-last-mile-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-fast-suite-last-mile-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-fast-suite-last-mile-202612 -b zcode/foundation-fast-suite-last-mile-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-fast-suite-last-mile-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/foundation-fast-suite-last-mile-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-fast-suite-last-mile-202612 --title "test: 全量快速套件最后一段 —— 门禁自测、两条 source-pin 裁决、棘轮基线与翻译门禁" --body-file .planning/foundation-fast-suite-last-mile-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、收尾全量在预算内未能完成）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
