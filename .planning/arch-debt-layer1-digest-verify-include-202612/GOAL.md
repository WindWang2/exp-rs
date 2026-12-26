# GOAL — 03 · 架构债务第一层：统一摘要实现 · 合并双验证核心 · 收紧 include 根（以 51 模块注册表为基座）

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/arch-debt-layer1-digest-verify-include-202612` (worktree `../exp-rs-arch-debt-layer1-digest-verify-include-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（三个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。**
> **Write scope:** `src/platform/digest.{h,cpp}`（新：唯一的 SHA-256 实现，Qt-free）；`src/faultlab/util/sha256.{h,cpp}`、`src/geospatial/util/sha256.{h,cpp}`、`src/grader/grader_sha256.{h,cpp}`、`src/lab/sha256.{h,cpp}`、`src/operators/framework/artifact_digest.{h,cpp}` 及 Phase 0 盘点出的其余摘要实现（改为转发到 `src/platform/digest.h` 的薄包装或直接删除并改调用方）；这些实现的全部调用方（只改 `#include` 与命名空间限定，不改调用语义）；`src/verify/**`、`src/verification/**`、`src/verify_adapters/**`（合并双验证核心：保留一个权威实现，另一个成为转发层或并入）；`CMakeLists.txt`、`src/CMakeLists.txt`、各模块的 `CMakeLists.txt`（仅 include 目录声明）；`cmake/modules.json`（仅因模块合并而更新的 `targets` / `depends_on`，经 `cmake/SicnuModules.cmake` 的校验）；`tests/test_digest_unification.cpp`、`tests/test_verify_core_unification.cpp`、`tests/test_include_root_policy.py`（新）与 `tests/CMakeLists.txt` 的注册行；`scripts/dev/check_includes.py`（新或在既有 `scripts/dev/modules.py includes` 上扩展）；`docs/architecture/module-map.md`（经 `modules.py graph --format markdown` 再生成）、`docs/repo-layout.md`（Modules 一节的更新）；`.planning/arch-debt-layer1-digest-verify-include-202612/`
> **Read-only:** `.github/workflows/**`；`pi/**`、`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码（其中的 `qgsauthcrypto` 不迁移动——它属于上游）；`src/platform/jsonio.h`（#2876 刚迁入，只读其模式作为新文件的范式）；`scripts/dev/modules.py`（只读调用，除非 include 根检查必须扩展它）
> **Baseline captured:** 2026-12-25 · `origin/master` = `33dbcba45`（2026-12-25）· open PRs 0 · 模块注册表 51 个模块 / 6 层 / 82 个库目标 / 223 条跨模块链接边

## Mission

#2876（今天合入）把项目重新划分成 51 个模块、6 个层次，给每个模块登记了所属目标与依赖，并在 configure 阶段校验"实际链接边 ⊆ 声明的边"、把包含方向违规从 77 条清到 0。它的 REVIEW.md §6 同时如实列出了一串**记录在案、未处理**的架构债务，其中三项属于"同一件事有多份实现、或没有强制边界"：

- **8 份 SHA-256 实现**：`src/faultlab/util/sha256.*`、`src/geospatial/util/sha256.*`、`src/grader/grader_sha256.*`、`src/lab/sha256.*`、`src/operators/framework/artifact_digest.*` 等——同一算法在仓库里被写了多遍，分别服务于故障注入、地理 I/O 摘要、实验评分、教学账本与产物指纹。任何一份出现缺陷或性能问题都要改多处，而它们之间没有一致性测试。
- **双验证核心**：`src/verify`（22 个条目）与 `src/verification`（45 个条目）并存，外加 `src/verify_adapters`。#2319 的 `result_lattice` 已在 `src/verification` 落地并接入 7 个文件，`src/verify` 侧则保留着 bundle 清单校验、类型与有界 I/O 等实现（其中 `verify_pack.cpp`、`verify_types.cpp`、`verify_adapters/bounded_io.cpp` 还在 #2862 的站点清单里）。
- **include 隐私无强制**：`${CMAKE_SOURCE_DIR}/src` 是全局 include 根，任何模块都能包含任何其它模块的内部头；#2876 只校验了包含**方向**（低层不得包含高层），没有校验**跨模块的内部头**是否经由该模块的公开接口。

做完之后：SHA-256 只有一份实现（`src/platform/digest`），原有各处成为薄包装或被调用方替换，并有一份跨调用方的一致性测试（同一输入在所有入口得到同一摘要，含空输入、块边界与分块更新）；双验证核心合并为一个权威实现加一个兼容转发层（或彻底并入），公开调用方全部指向权威实现，行为由既有测试锁定；跨模块包含必须经过各模块的公开头（每个模块在注册表里声明 `public_headers`，`scripts/dev/check_includes.py` 在本地把"包含他模块非公开头"的站点归零，并作为可重复运行的检查保留）。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 33dbcba45..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`（当前为 0，启动时复核）；重叠文件让位并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/` 与前序记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；`.planning/modularize-project-202612/REVIEW.md` §6（债务清单全文）与 `DECISIONS.md`、`FINAL_REPORT.md`；`gh pr view 2876` 正文；`docs/architecture/module-map.md`、`docs/repo-layout.md` 的 Modules 一节；`.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「#2319 接入表」（`result_lattice` 的接入点，合并验证核心时不得破坏）。
5. 摘要实现盘点写入 BASELINE.md：`git grep -l -E '(class|struct|namespace) [A-Za-z_]*(Sha256|SHA256)|sha256\(' -- src`（基线为 17 个非测试文件）逐个记录——路径、公开接口、调用方清单（`git grep -n '<头文件名>' -- src tests`）、是否有测试、实现差异（分块更新接口、十六进制/二进制输出、是否依赖 Qt）。
6. 验证核心盘点写入 BASELINE.md：`src/verify`、`src/verification`、`src/verify_adapters` 的文件清单与各自职责；两者的公开接口与调用方（含 CLI `verify`、实验评分、复现包校验、`result_lattice` 接入点）；功能重叠的函数对（同一件事在两侧各有一份的）。
7. include 根现状写入 BASELINE.md：`python scripts/dev/modules.py includes` 的当前输出（跨模块包含 1,126 处、违规 0）；按"被包含的头是否位于对方模块的公开目录"再做一次统计，得到"包含他模块非公开头"的站点数与按模块的分布。
8. 落盘 `.planning/arch-debt-layer1-digest-verify-include-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/arch-debt-layer1-digest-verify-include-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算摘要实现清单、验证核心的重叠面与 include 站点分布）；#2 = Phase 6 对抗审查（P0/P1：统一后的摘要实现在各调用方的字节语义是否一致——十六进制大小写、截断长度、流式与一次性接口；合并验证核心是否改变任何拒绝/通过判定；include 根收紧是否引入循环依赖或改变链接行为）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则——尤其"外科手术式修改"与"不做无关重构"——+ 模块注册表校验 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/arch-debt-layer1-digest-verify-include-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 按"每个受影响模块单独构建"推进：`python scripts/dev/build_module.py <module>`。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run；模块注册表校验 `ctest -R '^module_registry$' -j1`；收尾运行 `bash scripts/local-gate.sh --fast`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 摘要与验证核心作为深模块的接口设计；薄包装的边界 | 1–2 |
| `.agents/skills/tdd/SKILL.md` | 合并前先用测试锁定两侧行为（特征测试），再合并 | 1–2 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：摘要权威实现 = 新建 `src/platform/digest.{h,cpp}`（Qt-free、属于注册表的 `platform` 层），接口提供一次性与分块更新两种形态，输出为小写十六进制与原始字节两种；验证核心的权威一侧 = `src/verification`（`result_lattice` 与"空 → Indeterminate"语义所在的一侧），`src/verify` 中独有且仍被使用的功能迁入权威一侧、原位置留转发层；`public_headers` 的声明方式沿用 `cmake/modules.json` 既有字段风格（每个模块一个 glob 列表），未声明的模块默认其目录下的顶层 `*.h` 为公开。
2. **失败项处置**：某份摘要实现与权威实现在字节语义上有差异且调用方依赖该差异 → 在调用方做显式转换并记录，不改权威实现的语义；合并验证核心时发现两侧对同一输入的判定不同 → 以特征测试暴露差异，取与 ADR 及 `result_lattice` 语义一致的一侧，另一侧的调用方逐个确认，无法确认的记 `needs-contract-review`；include 根收紧后出现循环依赖 → 不强行断开，该站点记入 BASELINE.md 的"暂缓"表并给出原因；`src/core` 的 `qgsauthcrypto` 属于 QGIS 上游，不迁移。
3. **命名/编号**：命名空间 `sicnu::digest`；检查脚本 `scripts/dev/check_includes.py`（`--json`，命中数 > 0 时退出码 1）；新测试 `tests/test_digest_unification.cpp`、`tests/test_verify_core_unification.cpp`、`tests/test_include_root_policy.py`；架构决策记录 `docs/adr/0218-single-digest-and-verify-core.md`（Phase 0 以 `ls docs/adr` 复核——当前最高 0217，且 0213 存在撞号，取第一个空号并记录）；不新增模块（新文件归入既有的 `platform` 与 `verification` 模块）。
4. **资源与超时**：单个调用方的迁移 + 其所在模块构建 + 定向测试 ≤ 20 分钟；`check_includes.py` 单次 ≤ 2 分钟；超时记 EVIDENCE.md 并在本工作包末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（REVIEW.md §6 的其余债务：`qgis_core` / `qgis_gui` 巨石、`operators ↔ processing` 双向包含、58 条前向引用、测试直接编译生产源码等——留给后续波次）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项（CMake 改动仅限 include 目录声明与模块注册表字段）。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 模块注册表已落地 | PR #2876 正文与 `cmake/modules.json`（schema `sicnu.modules/1`）：51 个模块、6 层（各层 11 / 7 / 9 / 11 / 9 / 4 个）、82 个库目标、223 条跨模块链接边在 configure 阶段校验；`python scripts/dev/modules.py includes` → 1,126 处跨模块包含、0 违规 |
| 债务清单被明确记录为未处理 | `.planning/modularize-project-202612/FINAL_REPORT.md`「遗留债务（记录在案，未在本轮处理）」指向 `REVIEW.md` §6 |
| §6 列出的三项 | `REVIEW.md:77`："…58 条前向引用（root 顺序）；跨目录源文件编译与 **8 份 sha256 重复实现**；**`src/verify` 与 `src/verification` 双验证核心**；测试 9 库重栈 451 个 + 265 个直接编译生产源码的测试；**include 隐私无强制（`${CMAKE_SOURCE_DIR}/src` 全局 include 根）**" |
| 摘要实现的实际分布 | `git grep -l -E 'sha256\|Sha256\|SHA256' -- src` 中名为 sha/hash/digest/crypto 的文件：`src/faultlab/util/sha256.{h,cpp}`、`src/geospatial/util/sha256.{h,cpp}`、`src/grader/grader_sha256.{h,cpp}`、`src/lab/sha256.{h,cpp}`、`src/operators/framework/artifact_digest.{h,cpp}`、`src/core/auth/qgsauthcrypto.{h,cpp}`（上游）；含 SHA-256 实现的非测试文件共 17 个 |
| 双验证核心 | `git ls-tree --name-only origin/master src/` 含 `src/verify`（22 个条目）与 `src/verification`（45 个条目）；另有 `src/verify_adapters`；`result_lattice` 落在 `src/verification`（`git grep -l -F result_lattice -- src` → 7 文件） |
| jsonio 的迁移先例 | PR #2876："Boundary fix — `agent/harness/jsonio.h` → `src/platform/jsonio.h`（96 文件，removes 10 direct include 2-cycles）"——新文件归入 `platform` 层的做法已有先例 |
| include 根 | `REVIEW.md:77`：`${CMAKE_SOURCE_DIR}/src` 为全局 include 根 |
| 开放 PR | `gh pr list --state open` → 空 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 统一摘要实现 | `sicnu::digest`（一次性 + 分块更新）；特征测试锁定各调用方当前输出；各处实现改为薄包装或替换；`test_digest_unification`（跨入口一致性、空输入、块边界、分块与一次性等价）；被影响模块逐个构建与定向测试 |
| B | 合并双验证核心 | 两侧重叠面的特征测试；独有功能迁入权威一侧；`src/verify` 留转发层或并入；公开调用方改指权威实现；`test_verify_core_unification`（拒绝/通过判定不变、`result_lattice` 接入点不变） |
| C | 收紧 include 根 | 注册表为每个模块声明 `public_headers`；`scripts/dev/check_includes.py` 统计并归零"包含他模块非公开头"；模块映射与 `docs/repo-layout.md` 再生成；暂缓站点表 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 三项盘点（摘要、验证核心、include 站点）+ GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 96 |
| 2 | 工作包 B | 112 |
| 3 | 工作包 C | 64 |
| 4 | 文档（ADR、模块映射、repo-layout）+ 认证（`local-gate --fast`） | 34 |
| 5 | 交叉复核（3 只读子代理） | 18 |
| 6 | 复核发现修复 + Rebase + PR | 14 |

## Required planning files

`.planning/arch-debt-layer1-digest-verify-include-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含摘要实现表、验证核心重叠面、include 站点分布）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：SHA-256 只有一份实现 → `git grep -l -E '(class|struct|namespace) [A-Za-z_]*(Sha256|SHA256)' -- src` 的命中仅剩 `src/platform/digest.{h,cpp}`（以及 `src/core` 的上游文件）；`QT_QPA_PLATFORM=offscreen ctest -R test_digest_unification -j1` → 100% passed；原各实现的既有测试全部通过。
2. A 的调用方逐个验证 → 每个被修改的调用方模块 `python scripts/dev/build_module.py <module>` → 退出码 0，其定向测试 100% passed（逐模块计数写入 EVIDENCE.md）。
3. B：验证核心合并 → `ctest -R test_verify_core_unification -j1` → 100% passed；`ctest -R 'verify|verification|lattice|repro_bundle' -j1` 中与本 track 触及文件对应的测试全绿；`rg -n 'result_lattice' src/verification` 的接入点数量不少于基线（7 个文件）。
4. C：include 站点归零 → `python scripts/dev/check_includes.py --json` → 退出码 0（输出 `cross_module_private_includes=0`，暂缓站点以 `--deferred` 单列并逐条有原因）；`python scripts/dev/modules.py check` → 退出码 0；`ctest -R '^module_registry$' -j1` → 100% passed。
5. 行为不变 → 被修改模块的既有定向套件全绿（既有失败逐条标注是否与本 track 相关）；`bash scripts/local-gate.sh --fast` → 退出码 0。
6. 文档与 ADR → `test -s docs/adr/0218-single-digest-and-verify-core.md` → exit 0（编号以 Phase 0 复核为准）；`docs/architecture/module-map.md` 由 `modules.py graph --format markdown` 再生成且与注册表一致。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」，并列出"未完成工作包"与"§6 留待后续的债务"两节；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/arch-debt-layer1-digest-verify-include-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/arch-debt-layer1-digest-verify-include-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-arch-debt-layer1-digest-verify-include-202612 -b zcode/arch-debt-layer1-digest-verify-include-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/arch-debt-layer1-digest-verify-include-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/arch-debt-layer1-digest-verify-include-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/arch-debt-layer1-digest-verify-include-202612 --title "refactor: 架构债务第一层 —— 统一 SHA-256 实现、合并双验证核心、收紧跨模块 include" --body-file .planning/arch-debt-layer1-digest-verify-include-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、失败步骤原文、退出码），向用户报告后停止。
