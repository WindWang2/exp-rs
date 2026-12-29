# GOAL — 04 · 架构债务第二层：删除摘要薄包装与验证转发层 · `operators ↔ processing` 单向化 · 模块公开面收窄

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/arch-debt-layer2-wrappers-and-direction-202612` (worktree `../exp-rs-arch-debt-layer2-wrappers-and-direction-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。**
> **Write scope:** `src/faultlab/util/sha256.{h,cpp}`、`src/grader/grader_sha256.{h,cpp}`、`src/lab/sha256.{h,cpp}`（删除薄包装或并入调用方）；上述头的全部调用方（只改 `#include` 与命名空间限定，共 17 个文件：`faultlab/util/sha256.h` 3 个、`grader/grader_sha256.h` 6 个、`lab/sha256.h` 8 个）；`src/verify/**`（把兼容转发层并入权威侧后删除）、`src/verify_adapters/**`、`src/verification/**`（接收迁入的功能）；转发层的全部调用方；`src/data/internal/network_probe.h`（移到公开名称下，如 `src/data/providers/network_probe.h`，与其 `.cpp` 同目录）及其调用方；`src/operators/**`、`src/processing/**` 中造成 `operators → processing` 反向包含的文件（仅 include 与必要的接口抽取；Phase 0 以 `scripts/dev/modules.py includes` 定位，基线为 `src/operators` 下 141 个文件包含 `processing/`）；`cmake/modules.json`（仅因文件移动与目标调整而更新，经 `cmake/SicnuModules.cmake` 校验）；`scripts/dev/check_includes.py`（仅新增方向检查项）、`scripts/dev/README.md`（补 `check_includes.py` 条目）；`docs/architecture/module-map.md`（经 `modules.py graph --format markdown` 再生成）、`docs/repo-layout.md`（Modules 一节）；`tests/test_verify_forwarding_removed.cpp`、`tests/test_operators_processing_direction.py`（新）与 `tests/CMakeLists.txt` 的注册行；`.planning/arch-debt-layer2-wrappers-and-direction-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #2882 改动的文件（Phase 0 取清单；含 `src/processing/framework/output_export.cpp`——若它在 `operators → processing` 的包含链上，该文件让位）；`pi/**`、`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码；`src/platform/digest.{h,cpp}`、`src/platform/jsonio.h`（权威实现，接口不改）；`tests/**` 中被开放 PR #2882 占用的测试文件
> **Baseline captured:** 2026-12-26 · `origin/master` = `8e5b6a368`（2026-12-26）· open PRs 1（#2882）· 模块注册表 51 个模块 / 6 层

## Mission

第八波的 03（#2879，已合入）处理了架构债务的第一层：SHA-256 收敛为 `src/platform/digest` 的唯一实现、`src/verify` 与 `src/verification` 合并为"权威一侧 + 转发层"、跨模块包含必须经过公开头（`scripts/dev/check_includes.py` 把私有包含从 1542 清到 0）。它在 PR 正文里如实写下了**它留下的中间层和没动的债**：

- **摘要薄包装还在**："`src/verify/` 的转发层与 7 个摘要薄包装是为兼容而保留的中间层；待所有调用方改指权威侧后可删。" 今天主干上仍有三份薄包装在被使用——`src/faultlab/util/sha256.h`（3 个调用方）、`src/grader/grader_sha256.h`（6 个）、`src/lab/sha256.h`（8 个）。它们存在的唯一理由是兼容，而调用方的数量已经少到可以一次改完。
- **`operators ↔ processing` 双向包含**："`operators → processing` 446 条、`operators → operators_core` 290 条跨模块 include，现已全部声明为公开，方向问题原样保留。" #2879 为了让包含门禁通过，把这些包含**全部声明成公开**——门禁绿了，但方向问题没有被处理：`src/operators` 下有 141 个文件包含 `processing/`，而反方向只有 9 个。
- **一处放错位置的接缝**："`src/data/internal/network_probe.h` 是一个有文档的宿主↔模块接缝，却放在 `internal/` 下；本 PR 以一行显式声明放行（D-021），应把它挪到公开名称下。"
- **工具可发现性**："`scripts/dev/README.md` 的工具表还没有 `check_includes.py` 条目。"

做完之后：三份摘要薄包装删除，调用方直接使用 `sicnu::digest`；`src/verify` 的转发层删除，`src/verification` 成为唯一的验证核心；`operators → processing` 的反向包含消除（把被包含的接口抽取到 `operators` 自己的公开头或下移到双方都依赖的低层模块），并在 `check_includes.py` 里加一条方向检查使它不再复发；`network_probe.h` 移到公开名称下；`scripts/dev/README.md` 补全工具表。每一项都以"行为不变"为前提，由既有测试与 #2879 留下的特征测试锁定。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8e5b6a368..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。若 #2882 仍开放，其 22 个文件列入 `OWNED_BY_OPEN_PR` 表；本 track 需要改动而恰在其中的文件（最可能是 `src/processing/framework/output_export.cpp`）让位——该文件所在的包含链在本 track 中标为"暂缓"，等 #2882 合入后处理。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序记录：`.planning/arch-debt-layer1-digest-verify-include-202612/{PR_BODY.md,DECISIONS.md,BASELINE.md}`（"§6 留待后续的债务"全文；D-020、D-021 的裁决；薄包装与转发层的清单）；`.planning/modularize-project-202612/REVIEW.md` §6；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`docs/adr/0218-single-digest-and-verify-core.md`。
5. 薄包装与转发层盘点写入 BASELINE.md：三份薄包装的公开接口与全部调用方（`git grep -n -E 'faultlab/util/sha256\.h|grader/grader_sha256\.h|lab/sha256\.h' -- src tests`）；`src/verify` 现存 12 个条目各自转发了什么、调用方是谁（`git grep -n '"verify/' -- src tests`）；`src/verify_adapters` 的现状。
6. 方向盘点写入 BASELINE.md：`python scripts/dev/modules.py includes` 的当前输出；`git grep -l -E '#include "processing/' -- src/operators`（基线 141 个文件）按被包含的头聚合——哪些 `processing/` 头被 `operators` 包含、各被多少文件包含、这些头属于哪个模块；反方向 `git grep -l -E '#include "operators/' -- src/processing`（基线 9 个文件）。
7. 接缝位置盘点：`src/data/internal/network_probe.h` 与 `src/app/display/network_probe.h` 各自的职责、调用方与所属模块（避免移动后重名混淆）。
8. 落盘 `.planning/arch-debt-layer2-wrappers-and-direction-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable）

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/arch-debt-layer2-wrappers-and-direction-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算薄包装调用方、转发层清单与包含方向的聚合结果）；#2 = Phase 6 对抗审查（P0/P1：删除转发层后是否有调用方静默链接到空符号；接口抽取是否改变了被包含函数的实体位置从而导致 ODR 违规或静态初始化顺序变化；方向检查是否把合法的同层互包含误判为违规；`network_probe.h` 移动后两个同名头是否被调用方混用）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则——尤其"外科手术式修改"与"不做无关重构"——+ 模块注册表校验 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/arch-debt-layer2-wrappers-and-direction-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 按"每个受影响模块单独构建"推进：`python scripts/dev/build_module.py <module>`。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；`ctest -R '^module_registry$' -j1`；收尾运行 `bash scripts/local-gate.sh --fast`（若 01 尚未合入导致其 `node` / `translations` 两步失败，如实记录并附 `--skip node,translations` 的结果，不改脚本）。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 接口抽取的落点选择（留在 `operators` 的公开头，还是下移到双方共依赖的低层模块） | 3 |
| `.agents/skills/tdd/SKILL.md` | 删除前先确认特征测试覆盖被删接口的全部调用方行为 | 1–2 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（含 #2882 合入后） | 7 |

## Autonomy defaults (do not ask — apply these）

1. **格式/来源**：权威实现与接口不变——`src/platform/digest`、`src/verification`（含 `result_lattice`）；模块归属以 `cmake/modules.json` 为准；方向规则取"低层不得包含高层"（`modules.json` 的 `layers` 顺序），同层之间的双向包含按违规处理。
2. **失败项处置**：某条 `operators → processing` 包含所依赖的功能确实属于 `processing`（算子需要调用处理框架的运行时服务）→ 不强行搬实现：把算子所需的接口抽成一个只含声明的小头，放在双方都依赖的低层模块（按 `layers` 选），`processing` 侧提供实现，`operators` 只包含那个声明头；该链路涉及开放 PR #2882 的文件 → 标"暂缓"并在 BASELINE.md 列出；删除转发层后发现外部调用方（CLI、Python SDK、插件）依赖旧路径 → 保留一个带弃用注释的最小别名头并列入"待删"表，其余照删；`network_probe.h` 移动造成与 `src/app/display/network_probe.h` 重名 → 移动时改成不重名的文件名（如 `data_source_probe.h`）并更新调用方。
3. **命名/编号**：方向检查并入 `scripts/dev/check_includes.py`（新增 `--direction` 开关，默认启用）；新测试 `tests/test_verify_forwarding_removed.cpp`（断言旧转发头不再存在、调用方编译通过且行为由 #2879 的 `test_verify_core_unification` 锁定）、`tests/test_operators_processing_direction.py`（读 `modules.py includes --json`，断言反向包含数为 0）；不新增 ADR（接口抽取的落点决策记入 DECISIONS.md，并在 `docs/adr/0218-single-digest-and-verify-core.md` 末尾追加一段"后续：中间层移除"）。
4. **资源与超时**：单个调用方的迁移 + 其所在模块构建 + 定向测试 ≤ 20 分钟；一条包含链的接口抽取 ≤ 60 分钟；`check_includes.py` 单次 ≤ 2 分钟；超时记 EVIDENCE.md 并在本工作包末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（§6 的其余债务：`qgis_core` / `qgis_gui` 巨石、58 条前向引用、测试直接编译生产源码、`processing` 模块 146 个嵌套公开头的收窄——后者若在本 track 的接口抽取中自然减少则如实记录，但不作为目标）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 第一层已完成 | PR #2879（已合入）「验收结果」：摘要实现唯一（仅 `src/platform/digest.h`）；`result_lattice` 接入点 7 个文件一个未少；`check_includes.py --json` → `cross_module_private_includes=0`（声明前 1542） |
| 薄包装仍在使用 | `git grep -l -F` 在 `origin/master`：`faultlab/util/sha256.h` 被 3 个文件包含、`grader/grader_sha256.h` 被 6 个、`lab/sha256.h` 被 8 个；三份头文件均存在且转发到 `sicnu::digest`；#2879 原文："`src/verify/` 的转发层与 7 个摘要薄包装是为兼容而保留的中间层；待所有调用方改指权威侧后可删" |
| 双向包含未被处理、只是被声明为公开 | #2879「§6 留待后续的债务」："`operators ↔ processing` 双向包含（`operators → processing` 446 条、`operators → operators_core` 290 条跨模块 include，现已全部声明为公开，方向问题原样保留）" |
| 方向的实测 | `git grep -l -E '#include "processing/' origin/master -- src/operators` → 141 个文件；反向 `git grep -l -E '#include "operators/' origin/master -- src/processing` → 9 个文件 |
| 放错位置的接缝 | #2879："`src/data/internal/network_probe.h` 是一个有文档的宿主↔模块接缝，却放在 `internal/` 下；本 PR 以一行显式声明放行（D-021），应把它挪到公开名称下"；该文件与 `src/app/display/network_probe.h` 同名并存 |
| 工具表缺条目 | #2879："`scripts/dev/README.md` 的工具表还没有 `check_includes.py` 条目"；`git grep -c check_includes origin/master -- scripts/dev/README.md` → 0 |
| 验证核心两目录的规模 | `src/verify` 现存 12 个条目（转发层），`src/verification` 65 个条目 |
| 开放 PR | `gh pr list --state open` → 仅 #2882（22 个文件，含 `src/processing/framework/output_export.cpp`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 删除摘要薄包装 | 三份薄包装的 17 个调用方改指 `sicnu::digest`；删除薄包装；`test_digest_unification` 与各调用方既有测试全绿 |
| B | 删除验证转发层 | `src/verify` 的转发头逐个并入或删除；`src/verify_adapters` 归位；`test_verify_forwarding_removed`；#2879 的 `test_verify_core_unification` 不变 |
| C | `operators → processing` 单向化 | 按被包含的头聚合，逐链路抽取接口声明到低层模块；反向包含数 0；`check_includes.py --direction` 与 `test_operators_processing_direction`；涉及 #2882 的链路标"暂缓" |
| D | 接缝归位与文档 | `src/data/internal/network_probe.h` 移到公开名称下（改不重名的文件名）；`scripts/dev/README.md` 补 `check_includes.py`；模块映射与 `docs/repo-layout.md` 再生成；ADR 0218 追加一段 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 薄包装 / 转发层 / 方向 / 接缝四项盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 60 |
| 2 | 工作包 B | 86 |
| 3 | 工作包 C | 124 |
| 4 | 工作包 D | 28 |
| 5 | 文档与认证（`local-gate --fast`） | 10 |
| 6 | 交叉复核（3 只读子代理） | 16 |
| 7 | 复核发现修复 + Rebase + PR | 14 |

## Required planning files

`.planning/arch-debt-layer2-wrappers-and-direction-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含薄包装调用方表、转发层清单、包含方向聚合表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：薄包装删除 → `git ls-files 'src/*/sha256.*' 'src/*/grader_sha256.*'` 的命中为空（`src/platform/digest.*` 不在此列）；`ctest -R test_digest_unification -j1` → 100% passed；被修改调用方的既有测试全绿（逐模块计数写入 EVIDENCE.md）。
2. B：转发层删除 → `git ls-tree -r --name-only HEAD -- src/verify` 的条目数为 0（或仅剩 BASELINE.md「待删」表列出的带弃用注释的别名头）；`ctest -R 'test_verify_forwarding_removed|test_verify_core_unification' -j1` → 100% passed；`rg -n 'result_lattice' src/verification` 的接入点不少于基线。
3. C：方向 → `python scripts/dev/modules.py includes --json` 中 `operators → processing` 的跨模块包含数为 0（暂缓链路涉及的条目除外，逐条列入 PR_BODY 的暂缓表）；`python scripts/dev/check_includes.py --json --direction` → 退出码 0；`python -I -B -m unittest tests/test_operators_processing_direction.py -v` → OK。
4. 模块注册表一致 → `python scripts/dev/modules.py check` → 退出码 0；`ctest -R '^module_registry$' -j1` → 100% passed；被修改模块逐个 `python scripts/dev/build_module.py <module>` → 退出码 0。
5. D：接缝与文档 → `src/data/internal/` 下不再有 `network_probe.h`；`rg -n 'check_includes' scripts/dev/README.md` → ≥ 1 命中；`docs/architecture/module-map.md` 由生成器再生成且与注册表一致。
6. 行为不变 → 被修改模块的既有定向套件全绿（基线上已红的测试逐条标注归属，不计入本 track）；`bash scripts/local-gate.sh --fast` 的退出码与摘要写入 EVIDENCE.md（01 未合入时 `node` / `translations` 两步的失败如实记录）。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出"未完成工作包""暂缓链路""§6 留待后续的债务"三节；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/arch-debt-layer2-wrappers-and-direction-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/arch-debt-layer2-wrappers-and-direction-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-arch-debt-layer2-wrappers-and-direction-202612 -b zcode/arch-debt-layer2-wrappers-and-direction-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/arch-debt-layer2-wrappers-and-direction-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/arch-debt-layer2-wrappers-and-direction-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/arch-debt-layer2-wrappers-and-direction-202612 --title "refactor: 架构债务第二层 —— 删除摘要薄包装与验证转发层、operators→processing 单向化、接缝归位" --body-file .planning/arch-debt-layer2-wrappers-and-direction-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、某条包含链的接口抽取会改变对外契约）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
