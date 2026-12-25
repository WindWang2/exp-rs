# GOAL — 05 · 测试可移植性与 Windows 构建解锁 · 运行历史 provenance 偏差 · 导出格式校验 · 知识镜像同步

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/foundation-test-portability-and-provenance-202612` (worktree `../exp-rs-foundation-test-portability-and-provenance-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（四个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 在非 Windows 宿主上，Windows 构建可编译性以预处理级扫描 + 交叉可移植层自测代替，并记 `verified-on: static`。
> **Write scope:** `tests/**` 中含 POSIX 头文件与进程/环境/socket API 的测试（#2800、#2802、#2803、#2807、#2809、#2810、#2811、#2812、#2813、#2814、#2815 所列目标，以及 `git grep -l -E '#include <unistd\.h>' -- tests` 命中的 79 个文件里会在规范 Windows/MSVC 构建中失败的那些）；`tests/test_support/**` 或既有测试辅助头所在目录（仅新增可移植层：`sicnu_test::process` / `env` / `pid`）；`tests/CMakeLists.txt`（仅 LABELS 与条件编译行）；`tests/test_cli_batch_manifest.cpp` 及其注册行（仅 #2833：使目标名与 CTest 用例名正则一致）；`src/operators/runtime/provenance_verify.cpp`（仅 #2795 的身份覆盖面——该文件在开放 PR #2863 清单内，Phase 0 取其 hunk，冲突则 `deferred-owned-by-2863`）、`scripts/verification_ladder.py`（仅 #2795 的 resume 身份）；`src/processing/framework/run_record_store.{h,cpp}`、`src/processing/framework/task_center.cpp`（仅 surface 来源的写入点）、`src/workflow/**` 或 `rs_pipeline_runner` 所在文件（仅 pipeline 步骤的 surface 透传——Phase 0 定位）、`src/agent/mcp_server.cpp`（仅 MCP 进程接入 store path provider 的一处接线）、`docs/adr/0213-run-history-record.md`（仅后续项一节）；`src/cli/outputs_commands.cpp` 与 `src/processing/framework/output_export.{h,cpp}`（仅 #2834 的 format 校验——与 02 协调：本 track 负责 CLI 与 `output_export` 的校验实现与测试，02 在其工作包 D 中只做复核，不重复修改）；`src/processing/framework/output_retention.cpp`（仅 #2837 的 archive/restore manifest+ledger 提交顺序——该 issue 在 #2864 清单内，默认 `deferred-owned-by-2864`）；`pi/knowledge/**` 与 `docs/agent/**`（仅 #2849 的凭据形态说明与网络边界文档互链，正文归 03）；`.planning/foundation-test-portability-and-provenance-202612/`
> **Read-only:** `.github/workflows/**`（不改）；`pi/**`（除知识文档）；`src/providers/**`、`src/geospatial/remote/**`、`src/geospatial/cog/**`（→ 03）；`src/operators/rs/**`、`src/sdk/exprs/**`、`src/experiment/**`（→ 02）；`src/agent/runtime/**`、`scripts/pi_p5_release_probe.ps1`、`vendor/pi/**`（→ 04）；`src/core`、`src/gui` 的 QGIS 上游原样代码；开放 PR #2863 / #2864 改动的其余文件
> **Baseline captured:** 2026-12-23 · `origin/master` = `8de0c23f4`（2026-12-22）· open PRs 2（#2863、#2864）· OCR 深审未认领 P1 共 60 条，本 track 认领 14 条

## Mission

第五波的两条基础 track 都指向同一个事实：**本机只能证明 Linux 上的测试结论，Windows 上的测试根本编译不过**。OCR 深审把这件事逐条列了出来（均未被 #2863 / #2864 认领）：三个 R18-E 测试目标在规范 Windows/MSVC 构建中无条件包含 POSIX `unistd.h` 并调用 `getpid()`（#2809）；`test_r27_t04_export_atomic` 只对 `geteuid()` 做了 Windows 排除却无条件包含 `unistd.h`（#2810）；`test_r29_t02_published_claim` 把 `unistd.h` 放在非 Windows 分支却仍无条件调用 `::getpid()`（#2811）；`test_r31_t01_model_identity` 的全局初始化器无条件调用 `setenv`（#2812）；五个 session/runtime 目标（#2813）与 start-page / STAC COG / spatial notifications 目标（#2814）同样直接依赖 POSIX 进程/环境/socket API；`tests/cli_data_doctor.py` 在 Windows 向子进程发送不支持的 SIGINT 且异常路径不回收子进程（#2800）；`test_chunk_resume_11.cpp` 的 Windows 命令 `set VAR="value"` 把引号写进环境变量（#2802）。在 `origin/master` 上，`tests/` 下有 79 个文件包含 `unistd.h`、37 个调用 `getpid`、15 个调用 `setenv`/`unsetenv`。另有三条属于"测试在说谎"：RPC Z-offset 测试的期望轴写反（#2803）、一个 http provider 用例仍断言已删除的拒绝契约（#2807）、`test_cli_batch_manifest` 被 macOS 通道构建却因 CTest 正则只匹配用例名而 12 个 `[cli_batch]` cases 确定性漏跑（#2833）。

同一批里还有四处前几条 track 留下的偏差：运行历史把 CLI 发起的 pipeline 步骤记为 surface `gui`（#2742 的 D-08，需要 workflow 侧接线）、MCP server 进程内的运行记录只在本会话可见（`mcp_server.cpp` 当时只读）；split 导出绕过 delivery-format 转换但 CLI 仍接受并报告 `format=cog/pngw/kmz`（#2834，合法参数组合静默产生 native 分卷）；archive/restore 在移动文件之后才提交 manifest 与 ledger（#2837，已在 #2864 清单内，本 track 默认只复核）。以及 verification ladder 的 CTest resume 身份只覆盖注册文件，不覆盖测试二进制或源码，"改测试 → 重建 → resume"会直接复用旧 passed 并输出 `OVERALL: PASSED`（#2795）。

做完之后：一个可移植层（`sicnu_test::process` / `env` / `pid`）取代测试里的 POSIX 直调；`tests/` 在规范 Windows/MSVC 构建下可编译（非 Windows 宿主以预处理级扫描证明不再有无条件 POSIX 包含，并附逐文件清单）；三条说谎的测试恢复为会失败的测试；#2834 与 #2795 修复并配回归用例；运行历史的两处 provenance 偏差闭合（pipeline 步骤 surface 透传、MCP 进程跨会话持久化）；ADR 0213 的后续项一节更新。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。#2863 / #2864 的路径列入 `OWNED_BY_OPEN_PR` 表（含 `tests/test_autosave_store.cpp`、`tests/test_notification_store.cpp`、`tests/test_model_manifest7.cpp`、`src/operators/runtime/provenance_verify.cpp`——这些文件里 #2801 / #2804 / #2805 已被认领，本 track 不改）；本文认领的 14 条 issue 逐条 `gh issue view <n>`，已被认领或关闭者移除并记 DECISIONS.md；若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；OCR 深审索引 #2861 正文；14 条 issue 正文全文粘入 BASELINE.md（每条含目标文件与复现描述）；`.planning/feature-run-history-center-202612/{PR_BODY.md,DECISIONS.md}`（D-08、未完成工作包、OUT_OF_SCOPE）；`.planning/outputs-phase4-publish-convert-202612/PR_BODY.md`（split 分支与 format 的现状）；`docs/adr/0213-run-history-record.md`。
5. POSIX 使用面盘点写入 BASELINE.md：`git grep -n -E '#include <(unistd|signal|sys/wait|sys/socket|netinet/in|arpa/inet|pwd|dl)\.h>' -- tests`、`git grep -n -E '::?(getpid|geteuid|getuid|setenv|unsetenv|fork|kill)\(' -- tests`、`git grep -n -E 'SIGINT|SIGTERM|SIGKILL' -- tests`，逐文件标注"无条件 / 已有 Windows 分支 / 仅在 `_WIN32` 之外"三类；另列 `tests/CMakeLists.txt` 中这些目标的注册行。
6. provenance 接线点盘点写入 BASELINE.md：`task_center.cpp` 中任务来源（source）词表与写入点；`rs_pipeline_runner` / workflow 执行入口中可获知"CLI 发起"的位置；`mcp_server.cpp` 的进程初始化与 store path provider 的接口；`verification_ladder.py` 的 resume 身份计算。
7. 落盘 `.planning/foundation-test-portability-and-provenance-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/foundation-test-portability-and-provenance-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未认领完成的 issue 清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复算 POSIX 使用面分类与开放 PR 的文件交集）；#2 = Phase 6 对抗审查（P0/P1：可移植层是否改变被测语义、环境变量替换是否有竞态或泄漏到后续用例、子进程是否在异常路径被回收、resume 身份是否仍可被绕过、surface 透传是否影响调度或审批）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 各 issue 的验收描述 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/foundation-test-portability-and-provenance-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条 issue 先按正文复现（非 Windows 宿主上用预处理扫描与条件编译模拟） | 1–4 |
| `.agents/skills/tdd/SKILL.md` | 说谎的测试先恢复为会失败，再修被测或期望；provenance 与 format 校验先写失败用例 | 1–4 |
| `.agents/skills/codebase-design/SKILL.md` | 可移植层作为测试侧唯一 seam，禁止各测试自行 `#ifdef` | 1 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（含与 #2863 的 `tests/**` 重叠） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：各 issue 的验收以其正文为准；可移植层 API 命名沿用仓库既有 `sicnu_test` 命名空间（如 `sicnu_test::waitUntil`）；Windows 构建可编译性的证据 = 预处理级扫描（`git grep` 无无条件 POSIX 头文件包含与无条件 POSIX 调用）+ 本机对可移植层自身的编译与单测；surface 词表沿用 {gui, cli, mcp, pi}，不新增取值。
2. **失败项处置**：某测试依赖的功能在 Windows 上没有等价物（如 `fork`、信号语义）→ 该测试在 Windows 上条件编译排除，并在 BASELINE.md 写明"Windows 不适用 + 理由"，不得静默跳过而不留痕；某条 issue 在本机不复现 → 标 `not-reproduced`；issue 落在开放 PR 文件 → `deferred-owned-by-<PR#>`（#2801/#2804/#2805 归 #2863，#2837 归 #2864）；pipeline 步骤 surface 透传需要改动执行语义 → 只做来源信息的透传，不改调度、优先级与审批。
3. **命名/编号**：可移植层 `tests/test_support/sicnu_process_portability.{h,cpp}`（或并入既有 `sicnu_test` 头）；新增回归测试 `tests/test_<module>_ocr_p1_<issue#>.cpp`（CTest 同名）；预处理扫描脚本 `scripts/dev/scan_posix_in_tests.py`；不新增 ADR（只更新 0213 的后续项一节）。
4. **资源与超时**：单个测试目标的迁移 + 本机复跑 ≤ 20 分钟；单条 issue 的复现 + 修复 ≤ 30 分钟；超时记 EVIDENCE.md 并在本工作包末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| OCR 深审规模与认领情况 | `gh issue list --state open --limit 150` → 117 个；PR #2863 认领 14 P0 + 20 P1（含测试可移植性 #2801/#2804/#2805），#2864 认领 5 P1（含 #2837）；未认领 P1 = 60 |
| 测试里的 POSIX 使用面 | `git grep -l -E '#include <unistd\.h>' origin/master -- tests` → 79 文件；`::?getpid\(` → 37 文件；`::?setenv\(\|::?unsetenv\(` → 15 文件 |
| 可移植性 issue（未认领） | #2800（`cli_data_doctor.py` SIGINT）、#2802（`test_chunk_resume_11.cpp` 的 `set VAR="value"`）、#2809（三个 R18-E 目标无条件 `unistd.h` + `getpid()`）、#2810（`test_r27_t04_export_atomic`）、#2811（`test_r29_t02_published_claim`）、#2812（`test_r31_t01_model_identity` 的 `setenv` 初始化器）、#2813（五个 session/runtime 目标）、#2814（start-page / STAC COG / spatial notifications 目标）、#2815（STAC thumbnail 用例把非法文件字符当真实文件名） |
| 测试在说谎（未认领） | #2803（RPC Z-offset 期望轴写反）、#2807（http provider 用例断言已删除的契约）、#2833（`test_cli_batch_manifest` 的 CTest 正则漏跑 12 个 cases） |
| 运行历史 provenance 偏差 | `.planning/feature-run-history-center-202612/PR_BODY.md`「未完成工作包」："CLI 发起的 pipeline 步骤记为 surface `gui`（D-08）…修正需 workflow 侧接线"、"MCP server 进程内的记录为会话本地…跨会话持久化需 MCP server 进程接入 store path provider" |
| split 与 format 的缺陷（未认领） | issue #2834："split 分支绕过 delivery-format 转换，但 CLI 仍接受并报告 format=cog/pngw/kmz" |
| resume 身份缺陷（未认领） | issue #2795："verification ladder 的 CTest resume 身份只覆盖注册文件，不覆盖测试二进制或源码"；`scripts/verification_ladder.py` 存在 |
| archive/restore 提交顺序（#2864 已认领） | issue #2837 在 PR #2864 正文；文件 `src/data/governance/repro_bundle.cpp` 等在 #2864 清单内 → 本 track 默认只复核 |
| 目标文件存在 | `tests/test_chunk_resume_11.cpp`、`tests/test_r27_t04_export_atomic.cpp`、`tests/test_r29_t02_published_claim.cpp`、`tests/test_r31_t01_model_identity.cpp`、`tests/cli_data_doctor.py` 均存在于 `origin/master` |
| 运行历史已落地 | `git grep -l -F RunRecordStore origin/master -- src scripts tests pi cmake .github` → 11 文件；`RunHistoryDock` → 2 文件 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 可移植层与 POSIX 迁移（#2809 #2810 #2811 #2812 #2813 #2814 #2815 #2802） | `sicnu_test` 可移植层（pid / env / 进程启动与信号 / 路径夹具）；逐文件迁移；预处理扫描脚本归零；本机复跑这些目标全绿 |
| B | 测试诚实性（#2800 #2803 #2807 #2833） | `cli_data_doctor.py` 跨平台终止与子进程回收；RPC Z-offset 期望轴修正并说明依据；http provider 用例对齐现行契约或恢复拒绝契约（二者取一并记录）；`test_cli_batch_manifest` 的目标名与 CTest 正则一致且 12 个 cases 被执行 |
| C | 运行历史 provenance | pipeline 步骤的 surface 透传（CLI 发起记为 `cli`）；MCP server 进程接入 store path provider 使记录跨会话持久化；回归用例；ADR 0213 后续项更新 |
| D | 导出与验证的契约（#2834 #2795；复核 #2837） | split 与 format 的非法组合类型化拒绝（CLI 与 `output_export` 校验入口）；verification ladder 的 resume 身份纳入测试二进制哈希与源码哈希；#2837 在 #2864 合入后复核 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + POSIX 使用面盘点 + provenance 接线点盘点 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 110 |
| 2 | 工作包 B | 54 |
| 3 | 工作包 C | 66 |
| 4 | 工作包 D | 56 |
| 5 | 测试收口 + 文档（CHANGELOG、ADR 0213）+ 认证 | 24 |
| 6 | 交叉复核（3 只读子代理） | 14 |
| 7 | 复核发现修复 + Rebase + PR | 14 |

## Required planning files

`.planning/foundation-test-portability-and-provenance-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 14 条 issue 表、POSIX 使用面分类表、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 可移植层 → 可移植层自身单测 `ctest -R 'test_support_portability' -j1` → 100% passed。
2. 无条件 POSIX 归零 → `python scripts/dev/scan_posix_in_tests.py --root tests` → 退出码 0（输出 `unconditional_posix=0`，附逐文件清单）；EVIDENCE.md 记录 `verified-on: static`（非 Windows 宿主）或本机 Windows 构建结果。
3. 迁移后的目标本机复跑 → `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2802\|2809\|2810\|2811\|2812\|2813\|2814\|2815)\|test_chunk_resume_11\|test_r27_t04_export_atomic\|test_r29_t02_published_claim\|test_r31_t01_model_identity' -j1` → 100% passed。
4. 测试诚实性 → `ctest -R '_ocr_p1_(2800\|2803\|2807\|2833)\|cli_data_doctor\|cli_batch_manifest' -j1` → 100% passed；#2833 → `ctest -N -R cli_batch_manifest` 列出的用例数 ≥ 12（修复前为 0）。
5. provenance → `ctest -R '_ocr_p1_(surface\|mcp_persist)\|test_run_record\|test_run_history' -j1` → 100% passed（CLI 发起的 pipeline 步骤记为 `cli`；MCP 进程重启后运行记录仍可读）。
6. 导出与验证契约 → `ctest -R '_ocr_p1_(2834\|2795)\|cli_outputs' -j1` → 100% passed（split+format 被类型化拒绝；改测试源码后 resume 不复用旧 passed）；`python scripts/verification_ladder.py --help` → 退出码 0。
7. issue 处置表完整 → PR_BODY.md 中 14 行，每行有且仅有一个状态；`open` 状态行数 = 0。
8. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出。
9. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/foundation-test-portability-and-provenance-202612/REVIEW_LOG.md` → 0。
10. 全文不可判定词命中数 = 0 → `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/foundation-test-portability-and-provenance-202612/GOAL.md \| grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-foundation-test-portability-and-provenance-202612 -b zcode/foundation-test-portability-and-provenance-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/foundation-test-portability-and-provenance-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/foundation-test-portability-and-provenance-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/foundation-test-portability-and-provenance-202612 --title "test: 测试可移植层与 Windows 构建解锁、测试诚实性修复、运行历史 provenance 与导出/验证契约（OCR 深审未认领 P1，14 条）" --body-file .planning/foundation-test-portability-and-provenance-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、issue 处置现状、失败步骤原文、退出码），向用户报告后停止。
