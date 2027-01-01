# GOAL — 03 · 增加功能：自动保存不再占用界面线程 —— 界面线程序列化、后台原子落盘

/goal  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/autosave-background-write-202701` (worktree `../exp-rs-autosave-background-write-202701`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 处理的是仓库里**唯一还开着的 issue（#2857）的最后一项**：自动保存仍在界面线程上调用 `QgsProject::write`。ADR 0224 已为它选了“自适应退避”并明确把“后台快照写”记为后续 track——本 track 就是那条后续。**不运行全量快速套件**，只跑定向测试。**启动条件**：同批 01（两条未经编译的合入的落地验证与修复）已合入主干，或 Phase 0 确认主干可完整构建——#3050 改过本 track 要动的 `src/app/main_window.cpp`。
> **Write scope:** `src/app/main_window.cpp`（仅自动保存相关段落：定时、写路径、退避判定、关闭时的冲洗）、`src/app/main_window.h`（仅自动保存相关的成员与槽）；`src/app/session/autosave_store.{h,cpp}` 及自动保存专用的辅助文件（新建时放在 `src/app/session/`）；`src/app/CMakeLists.txt`（仅新源文件的登记行）；`tests/**`（新增与自动保存相关的用例；`tests/CMakeLists.txt` 只追加本 track 的注册行）；`docs/development/session-resilience.md`、`docs/USER_GUIDE.md`、`docs/USER_GUIDE.en.md`（自动保存一节）、`docs/development/master-residuals.md`（`UI3-02-F13` 一行补记）；`docs/adr/0226-autosave-background-write.md`（新；编号固定为 0226——同批 04 预占 0227）与 `docs/adr/0224-product-contract-rulings-2026-12.md`（仅在第 12 条末尾追加一行指向 0226）；`resources/translations/sicnu_zh_CN.ts`（仅新增字符串，经仓库既有的 lupdate 流程再生成后填译）；`.planning/autosave-background-write-202701/`
> **Read-only:** `.github/workflows/**`；`src/core/project/qgsproject.*`（vendored QGIS 核心——工程对象的序列化接口不改，只调用其既有公开接口）；同批其它 track 的文件（Phase 0 取清单）：`scripts/local-gate.sh`、`scripts/dev/affected_targets.py`、`cmake/**`（→ 01、02）；`src/agent/mcp_http_*`、`src/app/main.cpp`、`src/processing/framework/task_center*`、`src/jobs/**`、`pi/**`（→ 04）；`src/gui/raster/**`（→ 05）；`src/app` 中除自动保存相关段落以外的文件；`vendor/**`
> **Baseline captured:** 2027-01-01 · `origin/master` = `6d6d8ddb9`（2027-01-01）· open PRs 0 · open issues 1（#2857，剩 `UI3-02-F13` 一项）

## Mission

会话韧性（ADR 0219）给桌面应用加了项目自动保存；ADR 0224 的第 12 条裁决为它选了“自适应退避”——写得慢就拉长间隔。但写本身仍在界面线程上：每到一个自动保存间隔，界面会冻结一次，冻结时长等于 `QgsProject::write` 的耗时。今天合入的两条 PR 都把这一点留在了明面上：

> #3050「Still open」：Autosave still calls `QgsProject::write` on the GUI thread. The project object is bound to that thread.
> #3051：UI3-02-F13 is not in this change. ADR 0224 already chose bounded autosave backoff, and left a background project snapshot as a later track.
> issue #2857 的核对评论：UI3-02-F13：自动保存的 `QgsProject::write` 仍在界面线程。工程对象绑在 GUI 线程，这次没有把它挪走。

“工程对象绑在界面线程”意味着不能把 `QgsProject::write(文件)` 整个丢到工作线程。但一次自动保存其实由两段组成：**把工程序列化成 XML**（必须在界面线程，代价与图层数量成正比）与**把字节写到位并落盘**（在慢速或网络存储上才是大头）。`QgsProject` 的公开接口里有一个只做前一段的方法：

```
src/core/project/qgsproject.h
  bool write( const QString &filename );
  bool write();
  void writeProject( QDomDocument &document );
```

本 track 把两段拆开：界面线程用 `writeProject(QDomDocument&)` 得到文档字节，工作线程经仓库既有的原子写原语落盘。界面线程的成本从“序列化 + 磁盘 I/O”降为“序列化”。

做完之后：一次自动保存期间界面线程只承担序列化；后台写入期间若又到了一个保存时刻，只追加一次写入而不是排队；应用关闭时在途的写入被冲洗（有上限），冲洗不及则退回同步写；写失败时上一份自动保存完好、退避照常生效；后台写出的文件与改动前同步写出的文件逐字节一致（或有逐条列明的差异）；会话恢复（ADR 0219 的 `.last-good` 语义）不受影响；ADR 0226 记录这次拆分；`UI3-02-F13` 一行在台账里补记为已落地。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 6d6d8ddb9..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表；同批 01 若仍开放且改动了 `src/app/main_window.cpp` → 等它合入后再动这个文件（在它之前只做不落盘的测量与设计）。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读规范与记录：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`、`.agents/skills/domain-modeling/ADR-FORMAT.md`；`docs/adr/0219-session-resilience.md`、`docs/adr/0221-atomic-journal-graceful-recovery.md`、`docs/adr/0224-product-contract-rulings-2026-12.md` 第 12 条；`docs/development/session-resilience.md`；`gh pr view 3050`（「Still open」两条）与 `gh pr view 3051`（结尾一句）；`gh issue view 2857 --comments`（最后一条核对评论）；`src/geospatial/util/atomic_fs.h`（原子写的既有契约）。
5. **现行自动保存路径的全文盘点**写入 BASELINE.md：`src/app/main_window.cpp` 中与自动保存有关的全部代码（定时器与轮询常量 `kAutosavePollSeconds = 15`、`kAutosaveDefaultIntervalSec = 120`、间隔的上下限；脏判定；`writeProject` 信号的临时接管——约在第 514–606 行之间；`m_autosaveBackoff`（#3043 引入）的判定与通知；关闭时的处理）；`src/app/session/autosave_store.{h,cpp}` 的职责；会话恢复如何读取自动保存文件与 `.last-good`。
6. **序列化等价性的取证**（只读实验，写入 BASELINE.md）：对一个合成的多图层工程，分别用 `QgsProject::write(路径)` 与 `writeProject(QDomDocument&)` 后 `QDomDocument::toByteArray()` 产出两份 XML，逐字节比较；有差异则逐条列出（例如前者可能附带层路径解析、辅助存储或项目文件名相关的属性），并判定每条差异对“自动保存文件只用于崩溃恢复”这一用途是否有影响。同时读 `src/core/project/qgsproject.cpp` 中 `write(路径)` 的实现，列出它在 `writeProject` 之外还做了什么。
7. **测量基线**写入 BASELINE.md：为“界面线程被占用多久”建立一个可重复的测量——在自动保存路径上取界面线程从开始到返回的耗时；对三档合成工程（少图层 / 多图层 / 多图层且写入目录经过一个可注入延迟的包装）各测 5 次取中位数。延迟注入的接缝若不存在，在本 track 中以测试专用钩子的形式加入（生产路径默认零延迟）。
8. **测试落点**写入 BASELINE.md：自动保存与会话恢复的既有测试目标（含 `test_contract_rulings_w1_app` 中 `UI3-02-F13` 的用例、会话韧性相关测试）各自的 `ctest -N -R '<名>::'` 匹配数与一次定向运行的基线结果。
9. 落盘 `.planning/autosave-background-write-202701/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/autosave-background-write-202701/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作包，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未完成工作包清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复核序列化等价性的差异清单与测量基线）；#2 = 对抗审查 + 终审（P0/P1：后台阶段是否触碰了任何只能在界面线程使用的对象（`QgsProject`、`QWidget`、图层与提供方）；在途写入与关闭、与项目切换、与“另存为”之间的竞态；合并保存是否可能丢掉最后一次修改；冲洗超时后退回同步写时是否可能产生两份互相覆盖的写入；`.last-good` 的更新时机是否仍然正确；延迟注入钩子是否可能进入生产路径）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + ADR 0219 / 0221 / 0224 的契约 + ADR 体例 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/autosave-background-write-202701/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028)。新源文件登记到所属的 `OBJECT` 子目标后，`ctest -R '^phase_gates$'` 与 `ctest -R '^module_registry$'` 必须仍为绿。
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest。**
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（不调用 `scripts/dev/run_fast_suite.py`）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0；并把本 track 新增的全部测试目标经 `--targets` 交给门禁构建，或逐个显式构建）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的“通过”不算证据；Catch2 二进制按用例名注册，新增测试目标登记时带 `TEST_PREFIX <目标名>::`，对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/codebase-design/SKILL.md` | 序列化与落盘之间的接缝放在哪一层；关闭冲洗的接口 | 0–2 |
| `.agents/skills/tdd/SKILL.md` | 响应性、等价性、失败与冲洗每一项先写失败用例 | 1–3 |
| `.agents/skills/domain-modeling/SKILL.md` | ADR 0226 的体例 | 4 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | 5 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `src/app/main_window.cpp`、`tests/CMakeLists.txt`、`.gitignore`、`resources/translations/sicnu_zh_CN.ts` 的 rebase 冲突 | 6 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：自动保存的触发间隔、脏判定、退避规则（ADR 0224 第 12 条）与用户可见的通知文案保持不变；后台落盘经 `atomic_fs` 的既有操作完成；关闭时的冲洗上限为 5 秒；自动保存文件的格式以改动前同步写出的文件为准。
2. **失败项处置**：`writeProject(QDomDocument&)` 产出的字节与 `write(路径)` 有差异 → 以 Phase 0 第 6 步的差异清单为准：不影响崩溃恢复用途的差异保留并在 ADR 中列明；影响的差异在界面线程补齐（例如缺失的属性或附属块），直到恢复路径读出的结果与改动前一致；后台写入期间又到保存时刻 → 只记“又脏了”，在途写入结束后立刻再写一次，不排队多次；关闭时在途写入超过 5 秒未完成 → 放弃等待、改走改动前的同步写；后台写入失败 → 保留上一份自动保存与 `.last-good`，记录类型化错误，并按既有规则拉长退避；测量显示序列化本身（而非磁盘 I/O）占界面线程成本的一半以上 → 如实记录，仍按本方案交付，并在 ADR 的“后续”里写明“进一步降低需要线程安全的项目快照设计”；延迟注入只经测试专用钩子生效，生产构建中该钩子为零开销。
3. **命名/编号**：后台落盘的执行器类放在 `src/app/session/`（名称以 `AutosaveWriter` 为准）；新测试 `tests/test_autosave_background.cpp`；ADR 文件名固定 `docs/adr/0226-autosave-background-write.md`。
4. **资源与超时**：界面线程单次自动保存的序列化耗时在“多图层”合成工程上 ≤ 1 秒（超出如实记录为后续项，不阻塞交付）；单个用例 ≤ 20 秒；超时记 EVIDENCE.md 并重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论（#2857 的关闭由维护者决定）；不读取任何 CI 运行结果；测试工程与自动保存目录一律在临时目录内。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（线程安全的项目快照设计；手动保存与另存为的后台化）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 自动保存仍在界面线程写 | PR #3050（MERGED 2027-01-01）正文「Still open」：“Autosave still calls `QgsProject::write` on the GUI thread. The project object is bound to that thread.”；issue #2857 的核对评论：“UI3-02-F13：自动保存的 `QgsProject::write` 仍在界面线程。工程对象绑在 GUI 线程，这次没有把它挪走。” |
| 裁决已把后台写记为后续 | PR #3051（MERGED 2027-01-01）正文：“UI3-02-F13 is not in this change. ADR 0224 already chose bounded autosave backoff, and left a background project snapshot as a later track.”；`docs/adr/0224-product-contract-rulings-2026-12.md` 第 12 条：“(b) 自适应退避……(c) 后台快照写记为后续 track” |
| 序列化接口 | `src/core/project/qgsproject.h`：`bool write( const QString &filename );`、`bool write();`、`void writeProject( QDomDocument &document );`——没有以设备为参数的重载 |
| 现行实现的位置 | `src/app/main_window.cpp`：`#include "session/autosave_store.h"`（:81）；自动保存段自 :399 起（`kAutosavePollSeconds = 15`、`kAutosaveDefaultIntervalSec = 120`、`kAutosaveIntervalFloorSec = 30`、`kAutosaveIntervalCeilingSec = 600`）；`writeProject` 信号的临时接管（:514–:606）；退避判定 `m_autosaveBackoff.effectiveIntervalSec( intervalSec )`（:455–:456，#3043 引入） |
| 原子写与恢复的既有契约 | `src/geospatial/util/atomic_fs.{h,cpp}`（带调用方源码契约测试 `tests/test_atomic_fs_caller_contract.cpp`）；`docs/adr/0219-session-resilience.md`、`docs/adr/0221-atomic-journal-graceful-recovery.md` |
| 这是最后一张清单的最后一项 | `gh issue list --state open` → 仅 #2857；其核对评论列出剩余两项，其中工作区恢复已由 #3051 处理 |
| ADR 编号 | `ls docs/adr` 当前最高 0225；0226 由本 track 使用，0227 预留给同批 04 |
| 开放 PR | `gh pr list --state open` → 0 条 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 测量与接缝 | 界面线程耗时的测量方法与三档基线；序列化等价性的差异清单；延迟注入的测试钩子 |
| B | 后台落盘 | `AutosaveWriter`：界面线程序列化 → 工作线程经 `atomic_fs` 落盘；在途合并；关闭冲洗（上限 5 秒，超时退回同步写）；失败保留上一份并拉长退避 |
| C | 测试 | 响应性、等价性、失败、冲洗、与退避的配合；既有自动保存与会话恢复测试不变通过 |
| D | 文档与 ADR | ADR 0226；`session-resilience.md` 与用户手册的自动保存一节；台账 `UI3-02-F13` 补记；zh_CN 翻译 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 现行路径盘点 + 等价性取证 + 测量基线 + GOAL/BASELINE 落盘 | 24 |
| 1 | 工作包 A | 64 |
| 2 | 工作包 B | 64 |
| 3 | 工作包 C | 40 |
| 4 | 工作包 D + 认证（最终 rebase 后重新构建并运行本 track 全部新增测试目标；`local-gate --fast`；`phase_gates`、`module_registry`） | 24 |
| 5 | 交叉复核（3 只读子代理） | 44 |
| 6 | 复核发现修复 + Rebase + PR | 40 |

## Required planning files

`.planning/autosave-background-write-202701/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含现行路径盘点、差异清单、测量基线、测试落点、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 界面线程不再等待磁盘 → `ctest -N -R 'test_autosave_background::'` 匹配数 ≥ 8，运行 100% passed；其中响应性用例：后台写入被注入 2 秒延迟时，界面线程上的零毫秒定时器在一次自动保存期间触发次数 ≥ 20，且界面线程从触发到返回的耗时不超过序列化耗时加 50 毫秒。
2. 输出等价 → 等价性用例：同一工程状态下，后台写出的自动保存文件与改动前同步写出的文件逐字节一致；若 Phase 0 的差异清单中有被判定为“不影响崩溃恢复”的差异，则用例断言“恢复路径从两种文件读出的图层清单与关键属性一致”，差异清单全文写入 ADR 0226。
3. 在途合并 → 用例：后台写入未完成时连续触发两个保存时刻，写入次数为 2（在途的一次 + 结束后追加的一次），且最终文件反映最后一次修改。
4. 失败与冲洗 → 用例：后台写入失败后上一份自动保存与 `.last-good` 完好、退避被拉长、记录了类型化错误；关闭时在途写入在 5 秒内完成则被冲洗，超过 5 秒则退回同步写且文件有效。
5. 既有行为不变 → BASELINE.md 测试落点表中的每个目标（含 `test_contract_rulings_w1_app` 与会话韧性相关目标）在收尾时定向运行一次，结果与基线一致或更好；`ctest -N -R 'UI3-02-F13'` 匹配数 ≥ 1 且运行 100% passed。
6. 后台阶段不碰界面线程对象 → 子代理 #2 对后台阶段的每个调用逐项确认并写入 REVIEW_LOG；PR_BODY 列出后台阶段访问的全部对象。
7. 构建图门禁仍绿 → `ctest -N -R '^phase_gates$'` 与 `ctest -N -R '^module_registry$'` 匹配数各 = 1 且运行 passed。
8. 新增测试确实被编译并运行 → PR_BODY 列出本 track 新增的全部测试目标；对其中每一个，EVIDENCE.md 有“最终 rebase 之后：构建退出码 0”与"`ctest -N -R '<目标>::'` 匹配数 ≥ 1、运行 100% passed"的记录。
9. 文档与 ADR → `test -s docs/adr/0226-autosave-background-write.md` → exit 0；`rg -n '后台' docs/development/session-resilience.md` → ≥ 1 命中；`docs/development/master-residuals.md` 中 `UI3-02-F13` 一行标注已由本 track 落地。
10. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；`git diff --name-only origin/master -- src/core` → 无输出；EVIDENCE.md 中不出现 `run_fast_suite.py`。
11. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/autosave-background-write-202701/REVIEW_LOG.md` → 0。
12. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/autosave-background-write-202701/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-autosave-background-write-202701 -b zcode/autosave-background-write-202701 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/autosave-background-write-202701/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` “存在性断言”节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/autosave-background-write-202701`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/autosave-background-write-202701 --title "feat(session): 自动保存不再占用界面线程 —— 界面线程序列化、后台原子落盘（ADR 0226）" --body-file .planning/autosave-background-write-202701/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（序列化无法在不触碰界面线程对象的前提下与磁盘写入分离、同批 01 长期不合入使 `src/app/main_window.cpp` 无法落笔、push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、测量结果、失败步骤原文、退出码），向用户报告后停止。
