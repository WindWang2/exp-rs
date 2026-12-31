# GOAL — 02 · 基础完善：全量快速套件最后九条（封闭清单）· 测试发现并发安全 · 源码钉住漂移的防复发

/goal-loop  target-agent=zcode  budget=300000000  subagents<=3  ci=none  autonomy=full  defaults=best  rounds<=6

> **Track branch:** `zcode/fast-suite-last-nine-202612` (worktree `../exp-rs-fast-suite-last-nine-202612`, off `origin/master`)
> **Mode:** unattended long-running epic with an inner loop. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 这是一个**封闭清单**的循环：清单 = #3019 在基点 `8ef6a2daab` 上给出的全量快速套件预期失败集（9 条用例）+ #3002 正文列出的 3 条测试基础设施债。**本 track 不运行全量快速套件**——每条用例都有定向复现命令，验证全部是定向的。
> **Write scope:** 上文 9 条用例所在的测试源文件（Phase 0 由 `ctest -N` 的注册名定位；已知：`tests/test_app_wave5_review2739_pins.cpp`、`tests/test_download_center_restore.cpp`、`tests/test_processing_swarm_w4_42.cpp`、`test_i18n_string_audit` 的登记与基线文件、`test_obia_main_window` 的测试源文件）；产品源文件**仅限**被裁决为真实产品缺陷的那几条所指向的文件（每处在 PR_BODY 中有"现象 / 根因 / 修改"三栏；候选集合在 Phase 0 写入 BASELINE.md，集合之外不改）；派生数据（仅经其生成器再生成，不手改）；`cmake/SicnuCatchAddTests.cmake`、`cmake/SicnuTestEnv.cmake`（测试发现并发安全；Python 字节码不落源码树）；`tests/CMakeLists.txt`（仅本 track 测试的注册行与标签）；`tests/test_catch_discovery_concurrency.sh`（新）；`scripts/dev/check_source_pin_impact.py`（新，仅工作包 D）、`tests/test_source_pin_impact.py`（新，仅工作包 D）；`scripts/local-gate.sh`（仅工作包 D：在 ctest 步调用上述脚本；不动其余步骤的语义）；`docs/development/master-residuals.md`（追加本 track 小节）；`.planning/fast-suite-last-nine-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #3019 的文件（Phase 0 取清单：`tests/test_app_swarm_w4_21.cpp`、`tests/test_mixed_swarm_w4_34.cpp`、`tests/test_local_gate_semantics.sh`、`tests/test_ci_gate_scripts.py`、`scripts/check_translation_freshness.py`、`tools/X-UI-02/baseline.json` 等 16 个——其 7 条已由 #3019 处置，不在本清单内；`tests/CMakeLists.txt` 与 `.gitignore` 为公共文件，本 track 只动自己的行；`docs/development/master-residuals.md` 在 #3019 合入后才追加）；`cmake/modules.json`、`cmake/SicnuDomains.cmake`、`scripts/dev/check_*.py`（→ 01）；`src/agent/mcp_http_*`（→ 04）；`pi/**`、`vendor/**`、`src/core`、`src/gui`
> **Baseline captured:** 2026-12-29 · `origin/master` = `8ef6a2daa`（2026-12-29）· open PRs 1（#3019）

## Mission

全量快速套件（约 13,259 条，单次约 86 分钟）已经走到最后九条。#3019（开放中）把此前的 7 条处置掉 6 条，并在正文的「未通过」表里给出基点 `8ef6a2daab` 上的预期失败集——**9 条用例，"全部范围外……当前无活跃 track 拥有它们，需分诊"**。它们的归属方都是已经合入的 track，所以不会再有人去接；本 track 把它们逐条裁决并修掉。

九条用例分四类，每一类都有确定的处置方法：

| # | 用例（注册名片段） | 类别 | #3019 给出的现象 | 复现（`ctest -R '<片段>' -j1`，先 `ctest -N` 确认匹配数） |
| --- | --- | --- | --- | --- |
| 1 | `wave5 #2725: data doctor export warns on failure and writes via QFile` | 源码钉住漂移 | `data_doctor_dialog.cpp` 的 `QFile out(` 被 outputs-phase5（`3cd71d0665`）有意改为 QSaveFile | `wave5 #2725: data doctor` |
| 2 | `Dynamic estimates reflect actual working sets (QUAC / mosaic)` | 环境 / 夹具 | `est["basis"] == ""`；preflight（`5df691737a`） | `Dynamic estimates reflect actual working` |
| 3 | `re-export never overwrites foreign files…`、`cleanup removes only product-marked staging directories` | 产品 / 夹具 | `REQUIRE_FALSE( QFileInfo::exists(…) )` → `!true`；outputs-phase5（`3cd71d0665`） | `re-export never overwrites foreign`、`cleanup removes only product-marked` |
| 4 | `D8 drift: derived sidecar fields match live descriptors` | 派生数据漂移 | `committed["capability"] != derived` | `^D8 drift: derived sidecar` |
| 5 | `Exit path: GUI and MCP tails share the shutdown pair` | 源码钉住漂移 | `countOf( je ) = 0`（钉 `src/app/main.cpp`） | `^Exit path: GUI and MCP tails` |
| 6 | `perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]` | 源码钉住漂移 | `scripts/bench/perf_observatory_verify.py` 被 `bfcdd5cb2a` 改写 | `^perf observatory verify: O6` |
| 7 | `W4-42 geometric transforms expose real conditioning` | 源码钉住漂移 | `geometric_transform.cpp` 被 `1bc4588754` 改写 | `W4-42 geometric transforms` |
| 8 | `test_i18n_string_audit`（直接 `add_test`） | 棘轮上限 | `band_tools.cpp=23 > file cap 20`（`73b8b3657d`） | `^test_i18n_string_audit$` |
| 9 | `ObiaMainWindow: busy admission covers an in-flight rehydration (_ocr_p1_2818)` | 偶发 | 隔离 3/3 通过、整二进制 11/11 通过、基线通过 | `_ocr_p1_2818` |

其中 4 条是同一类病：**测试把一条源码契约钉在某个字符串上，而后的 PR 有意改了那段源码**——#3016 遇到 2 条，#3019 又遇到 4 条。每个 track 都只能写一句"归属已合入的某某 track"。除了把这 4 条修掉，本 track 加一道很小的防复发检查（工作包 D）：门禁发现改动过的文件被某些测试钉住时，把这些测试并入本次门禁的定向选择。

另有 3 条测试基础设施债（#3002 正文「§6」），其中第一条已经两次造成实际损失——#3002 实测踩到，#3019 的基线全量因此作废重跑（白跑约 85 分钟）：

| # | 债 | 后果 |
| --- | --- | --- |
| I1 | `sicnu_discover_tests` 用 `DISCOVERY_MODE PRE_TEST`，用例发现在 ctest 内部写共享的 `_tests.cmake` 且无锁 | 同一构建树上两个 ctest 并发会互相写坏 |
| I2 | 某个 FAST 测试把 `data/spectral/tools/__pycache__/` 留在源码树里 | 源码树被测试污染 |
| I3 | `test_faultlab_params_r8` 在 ctest 发现下没有用例名 | `ctest -N -R test_faultlab_params_r8` 匹配数为 0——该二进制的用例从未被跑到 |

做完之后：九条用例在本机全部通过（或个别条目有书面裁决并移交，数量写入 PR 正文）；`ctest -N -R test_faultlab_params_r8::` 匹配数 > 0；两个并发 ctest 的发现结果一致且都退出码 0；门禁含"钉住影响"检查；台账更新。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8ef6a2daa..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF 或 TLS 握手超时，同一命令重试 3 次；仍失败才改用无认证 REST。全部失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。每个路径列入 BASELINE.md 的 `OWNED_BY_OPEN_PR` 表。#3019 若仍开放：本 track 不碰它的 16 个文件（`tests/CMakeLists.txt`、`.gitignore` 除外，只动自己的行），并在其合入后 rebase。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读前序记录：`.planning/foundation-fast-suite-last-mile-202612/PR_BODY.md`（#3019：「未通过」表、「Completion gate 字面命令的两处空匹配（D-11）」——Catch2 二进制按用例名注册，`^test_x$` 匹配不到任何用例却退出码 0）；`.planning/arch-debt-layer2-wrappers-and-direction-202612/PR_BODY.md`（#3002：「§6 留待后续的债务」的"测试基础设施"一条）；`.planning/foundation-residual-red-zero-202612/PR_BODY.md`（#3016：处置状态词表与台账体例）；`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`。
5. **定向基线（不跑全量）**：对 Mission 表的 9 条，各自执行 `ctest -N -R '<片段>'`（记录匹配数）与 `QT_QPA_PLATFORM=offscreen ctest -R '<片段>' -j1`（记录结果与失败断言原文）；匹配数为 0 时用 `ctest -N | grep -F '<片段中的稳定子串>'` 找到真实注册名并记入 BASELINE.md。再对 I3 执行 `ctest -N -R test_faultlab_params_r8`。
6. 源码钉住四条（1、5、6、7）的裁决材料写入 BASELINE.md：测试中 needle 的完整上下文；被钉源文件在 `origin/master` 上的对应代码段；改动它的那个提交的 `git show --stat` 与所属 PR 正文里对新契约的说明（#3019 已给出四个提交号）；`git log -1 --format='%h %ad %s' --date=short -- <测试文件>`。
7. 偶发一条（9）的取证写入 BASELINE.md：隔离运行 5 次、整二进制运行 3 次（`--repeat until-fail:5` 形式或循环）各自的结果；该用例与同二进制内其它用例共享的状态清单（QSettings、临时目录、静态/单例、信号连接、`QApplication` 级状态）。
8. 基础设施三条的现状写入 BASELINE.md：`cmake/SicnuCatchAddTests.cmake` 中生成与包含 `_tests.cmake` 的全部代码位置；`data/spectral/tools/__pycache__/` 是否存在于当前构建树（先 `git status --porcelain --ignored` 取证，再定位是哪条测试写入——对 `data/spectral/tools` 下脚本的调用方逐条定向运行后检查该目录）；`tests/test_faultlab_params_r8.cpp` 的 `main`、`TEST_CASE` 数量与 `sicnu_discover_tests` 的登记方式（`tests/CMakeLists.txt:14378-14386`）。
9. 落盘 `.planning/fast-suite-last-nine-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/fast-suite-last-nine-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 300,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新轮次，按已完成轮次走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明剩余清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复现九条、核对四条源码钉住的裁决材料）；#2 = 内循环对抗审查 + 终审（P0/P1：oracle 是否被减弱——尤其不得把源码钉住改成"文件存在即通过"、不得把失败用例改成跳过、不得提高棘轮上限来过关；偶发用例的"修复"是否只是把用例改串行或加大等待而没有消除共享状态；发现加锁是否会让 ctest 在异常退出后永久持锁——锁文件残留时的恢复路径；钉住影响检查是否可能漏报——它声称覆盖的测试必须全部能在其映射中找到）；#3 = Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验 + 证据正则的匹配数核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/fast-suite-last-nine-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: `CMakePresets.json` 的 `linux-dev` 预设——`cmake --preset linux-dev && cmake --build --preset linux-dev`，产物在 `.build/linux-dev`；Windows 为 `pwsh -File scripts/build.ps1 -Test`。**严禁在仓库内新建 `build`、`build-*`、`cmake-build-*` 目录。** `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. **同一构建树上同时只运行一个 ctest**——并发安全的验证在工作包 I1 完成之后、且只针对发现阶段（`ctest -N`）进行。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**不运行全量快速套件**（EVIDENCE.md 中不得出现 `run_fast_suite.py` 的调用）；收尾运行 `bash scripts/local-gate.sh --fast`（退出码 0）。**证据正则先验匹配**：凡以 `ctest -R` 为证据，先 `ctest -N -R <pattern>` 并把匹配数写入 EVIDENCE.md；匹配数为 0 的"通过"不算证据；Catch2 二进制按用例名注册（形如 `test_x::<case>`），对它们不得使用 `^test_x$`。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 四条源码钉住的归因；偶发用例的共享状态定位；`__pycache__` 的写入者定位 | R1–R5 |
| `.agents/skills/tdd/SKILL.md` | 产品侧修复先写失败用例；发现加锁先有可复现的并发损坏 | R1–R6 |
| `.agents/skills/code-review/SKILL.md` | 子代理 #2/#3 的审查流程 | R1–R6, 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | `tests/CMakeLists.txt`、`.gitignore`、`docs/development/master-residuals.md` 的 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：处置状态 ∈ {fixed-source, fixed-test, fixed-fixture, fixed-registration, fixed-derived, closed-as-passing, deferred-owned-by-<track>}；源码钉住的契约以"改动它的已合入 PR 正文所声明的新契约"为准；棘轮上限以审计脚本现有阈值为准。
2. **失败项处置**：源码钉住——改动是有意的且新契约在 PR 正文中写明 → `fixed-test`：把 needle 更新为新契约，并做突变检查（把源码临时回退到旧写法，测试必须失败；检查后还原）；改动无意、或丢了测试所保护的保证 → `fixed-source`。派生数据漂移 → `fixed-derived`：用其生成器再生成（`python3 scripts/dev/check_derived_freshness.py` 给出命令），不手改。棘轮上限 → 只做"把 `band_tools.cpp` 的计数降到 20 以下"的修复（按审计脚本计数规则处理多出的字符串），不提高上限；规则本身有缺陷则记 `OUT_OF_SCOPE`。偶发用例 → 找到并消除共享状态（每条用例自备临时目录与 QSettings 重定向——照 `tests/support/qsettings_redirect.h` 的既有做法），不得以改标签为 RUN_SERIAL、加 sleep 或加长超时代替；找不到共享状态 → 保留用例、把取证材料写入 PR_BODY 并标 `deferred-owned-by-obia`。I1 → 在发现脚本的生成段外层加 `file(LOCK)`（带超时）并采用"写临时文件后改名"的落盘方式；I2 → 在测试环境变量中设置 `PYTHONDONTWRITEBYTECODE=1`（落在 `cmake/SicnuTestEnv.cmake` 的既有环境注入点），并清理当前源码树里的残留目录；I3 → 使该二进制在发现下有用例名（补 `CATCH_CONFIG_DEFAULT_REPORTER`/注册宏等实际缺失项，以 Phase 0 的定位为准）。
3. **命名/编号**：并发安全回归测试 `tests/test_catch_discovery_concurrency.sh`（`LABELS SLOW`：同一构建树上两个 `ctest -N` 并发 20 轮，断言两者退出码 0 且用例清单逐字相同）；钉住影响检查 `scripts/dev/check_source_pin_impact.py`；处置台账追加在 `docs/development/master-residuals.md`；不新增 ADR。
4. **资源与超时**：单条的复现 + 归因 + 修复 + 定向测试 ≤ 30 分钟；每轮 ≤ 3 条；`ctest -N` 单次 ≤ 5 分钟；超时记 EVIDENCE.md 并在本轮末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；不改写其它 track 的 `.planning/` 历史文件。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注；清单之外的红（Phase 0 定向基线中新出现的）只登记归属，不处理。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 基点上的预期失败集是九条且无人拥有 | `.planning/foundation-fast-suite-last-mile-202612/PR_BODY.md`（#3019）「未通过（收尾全量剩余，均非本 PR 引入；本 PR 写范围之外未修复）」表（8 行 / 9 用例）与表后一句："最终基点 `8ef6a2daab` + 本 PR 的预期 fast-suite 失败集 = 上表 9 条，全部范围外"、"当前无活跃 track 拥有它们，需分诊" |
| 全量套件规模 | 同上「基线与收尾全量」：收尾 13259 条 / 12 failed（原始）→ 9（最终基点有效集），85.8 分钟，独占运行 |
| 源码钉住是一类反复出现的病 | #3016「未通过」表：2 条"master 既有漂移（源钉住）"；#3019「未通过」表：4 条 `source-pin 漂移`，归属 `deferred-owned-by-outputs-phase5 / app-shell / scripts / processing`——四个归属 track 均已合入 |
| 第 1 条的被钉源码现状 | `git grep -n QSaveFile origin/master -- src/app/dialogs/data_doctor_dialog.cpp` → `:26 #include <QSaveFile>`、`:400 // QSaveFile stages the bytes and commits with a rename (X-EN-04 idiom)` |
| 证据正则会假绿 | #3019「Completion gate 字面命令的两处空匹配（D-11）」：`ctest -R '^test_buildci_swarm_w6b_55$'` 与 `'^test_theme_selector_parity$'` 均为 "No tests were found!!!" + exit 0；真实注册名为 `test_buildci_swarm_w6b_55::<case>`、`test_theme_selector_parity::Theme: …` |
| 发现竞态已两次造成损失 | #3002「§6」："`sicnu_discover_tests` 用 `DISCOVERY_MODE PRE_TEST`，用例发现在 ctest 内部写共享的 `_tests.cmake` 且无锁——两个 ctest 并发（同一构建树上的两个 agent）会互相写坏（本轨实测踩到，已串行重跑）"；#3019「过程说明」："基线全量的 attempt-1 被拒、attempt-2 部分无效，均为本 track 自致的并发 ctest 写竞态" |
| I3 的登记形态 | `tests/CMakeLists.txt:14378-14386`：`add_executable(test_faultlab_params_r8 …)` → `sicnu_discover_tests(test_faultlab_params_r8)`；#3002「§6 留待后续的债务」："`test_faultlab_params_r8` 在 ctest 发现下没有用例名" |
| 第 8 条的登记形态 | `tests/CMakeLists.txt:20322`：`add_test(NAME test_i18n_string_audit …`（直接登记，`^test_i18n_string_audit$` 有效） |
| 本地门禁的最近记录 | #3019「资源纪律」："`local-gate --fast` → exit 0，七步全 PASS（… ctest 59 matched … node 144 pass 0 fail 15 skipped …）" |
| 开放 PR 与本 track 的关系 | `gh pr list --state open` → 仅 #3019（16 文件，+925 −15）；它处置的 7 条不在本清单内 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A（R1–R2） | 源码钉住四条（1、5、6、7） | 每条 `fixed-test` 或 `fixed-source` 的裁决 + 突变检查记录；定向通过 |
| B（R3–R4） | 夹具 / 产品 / 派生 / 棘轮（2、3、4、8） | 每条的根因与处置；产品侧修改附回归用例；派生数据经生成器再生成 |
| C（R4） | 偶发一条（9） | 共享状态的定位与消除；隔离 10 次 + 整二进制 5 次全通过 |
| I（R5–R6） | 测试基础设施三条（I1、I2、I3） | 发现加锁 + 并发回归测试；`__pycache__` 不再落源码树；`test_faultlab_params_r8` 在发现下有用例名 |
| D（清单清空后） | 钉住影响检查（防复发） | `check_source_pin_impact.py`：自动派生"被钉住的源文件 → 钉它的测试"（扫描 `tests/**/*.cpp` 中形如仓库文件路径的字符串字面量，不维护手工登记表）；`local-gate.sh` 的 ctest 步把"改动过的被钉文件"所对应的测试并入 `-R` 选择；单测覆盖映射与并入逻辑 |

## Execution order & token budget (300,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 九条定向基线 + 裁决材料 + 基础设施现状 + GOAL/BASELINE 落盘 | 30 |
| 1–6（R1–R6，每轮 26） | 内循环：R1–R2 工作包 A；R3–R4 工作包 B；R4 工作包 C；R5–R6 工作包 I | 156 |
| 5 | 工作包 D + 认证（`local-gate --fast`）+ 台账 | 54 |
| 6 | 交叉复核（3 只读子代理） | 32 |
| 7 | 复核发现修复 + Rebase + PR | 28 |

内循环协议（每轮）：① 从 BASELINE.md 清单取一至三条 → ② 定向复现（先 `ctest -N` 记匹配数）并归因 → ③ 写失败用例（产品侧）或确认 oracle 不变（测试侧）→ ④ 最小修复 → ⑤ 定向 `ctest -R` → ⑥ commit → ⑦ 在 EVIDENCE.md 轮次表与台账回填处置。循环出口：清单 12 条全部有处置 / 达到 rounds<=6 / 阶段包线用尽。工作包 D 只在清单 12 条全部处置之后开始；清单未清空则不做 D，并在 PR_BODY 写明。

## Required planning files

`.planning/fast-suite-last-nine-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含九条的定向基线、裁决材料、偶发送证、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 九条各有结局 → 对 Mission 表每一行：`ctest -N -R '<片段>'` 匹配数 ≥ 1，且 `QT_QPA_PLATFORM=offscreen ctest -R '<片段>' -j1` → 100% passed；未通过的条目在 PR_BODY 中有 `deferred-owned-by-<track>` 状态、取证材料与移交对象，且这样的条目 ≤ 2。
2. 突变检查 → 四条源码钉住中每条 `fixed-test` 的处置在 EVIDENCE.md 中有"源码临时回退 → 测试失败 → 还原 → 测试通过"的记录。
3. 偶发不再偶发 → `ctest -R '_ocr_p1_2818'`（先 `ctest -N` 记匹配数）隔离连续 10 次 + 所属二进制整跑 5 次 → 全部通过；EVIDENCE.md 记录被消除的共享状态。
4. 发现并发安全 → `tests/test_catch_discovery_concurrency.sh`：两个 `ctest -N` 并发 20 轮 → 两者退出码均为 0、用例清单逐字相同（脚本自身退出码 0）；`ctest -N -R test_catch_discovery_concurrency` 匹配数 = 1，`LABELS SLOW`。
5. I2、I3 → 目标测试定向运行后 `test ! -d data/spectral/tools/__pycache__` → 退出码 0；`ctest -N -R 'test_faultlab_params_r8::'` 匹配数 ≥ 1 并运行 100% passed。
6. 防复发（清单清空时） → `python3 -m unittest tests/test_source_pin_impact.py -v` → 通过；对一个人为改动（临时修改第 1 条的被钉文件后运行 `python3 scripts/dev/check_source_pin_impact.py`）→ 脚本输出中含第 1 条的测试名且退出码非 0（随后还原）；`bash scripts/local-gate.sh --fast` 的 ctest 步摘要中可见并入的测试数。清单未清空时本条改为：PR_BODY 写明"工作包 D 未做"。
7. oracle 不减弱 → 把失败用例改成跳过的条数 = 0；`test_i18n_string_audit` 的阈值未被提高；源码钉住的 needle 未被放宽为"文件存在即通过"（对抗审查逐条确认，结论写入 REVIEW_LOG）。
8. 门禁与声明 → `bash scripts/local-gate.sh --fast` → 退出码 0（摘要粘入 EVIDENCE.md）；PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出；EVIDENCE.md 中不出现 `run_fast_suite.py`。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/fast-suite-last-nine-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/fast-suite-last-nine-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-fast-suite-last-nine-202612 -b zcode/fast-suite-last-nine-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/fast-suite-last-nine-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每轮完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。每两轮执行一次 `git fetch origin && git rebase origin/master`；#3019 合入后立即 rebase 一次；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），随后运行 `bash scripts/local-gate.sh --fast`，两者的输出摘要粘入 EVIDENCE.md。
6. `git push -u origin zcode/fast-suite-last-nine-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/fast-suite-last-nine-202612 --title "test: 全量快速套件最后九条 —— 源码钉住裁决、偶发消除、测试发现并发安全与钉住影响检查" --body-file .planning/fast-suite-last-nine-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用、发现加锁导致 ctest 挂起且无法在预算内定位）：在 EVIDENCE.md 写收尾报告（已完成轮次、处置现状、失败步骤原文、退出码），向用户报告后停止。
