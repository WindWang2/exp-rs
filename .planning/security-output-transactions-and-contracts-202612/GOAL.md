# GOAL — 02 · 数据与输出安全：输出事务化 · 产品契约修复 · 证据诚实性（OCR 深审未认领 P1 · engine/app/agent/sdk 簇）

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/security-output-transactions-and-contracts-202612` (worktree `../exp-rs-security-output-transactions-and-contracts-202612`, off `origin/master`)
> **Mode:** unattended long-running epic（五个工作包按序；预算用尽时后续工作包整体列为未完成，不半做）. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** Local build/test evidence only.
> **Write scope:** `src/operators/rs/{rs_modis_georeference_operator,rs_continuum_removal_operator,rs_spectral_unmixing_operator,rs_obia_features_operator,rs_sar_speckle_operator,rs_landsat_import_operator}.{h,cpp}`（存在者；另有同名功能文件 Phase 0 以 `git grep` 定位）、`src/analysis/hyperspectral/continuum_removal.{h,cpp}`、`src/analysis/classification/rs_classifier_svm.{h,cpp}`；`src/sdk/exprs/{plugin_registry,workflow_builder}.{h,cpp}`；`src/plugins/framework/plugin_runtime_host.cpp`（仅 #2783 的路径发现）；`src/experiment/{benchmark_runner,debugger/first_divergence}.{h,cpp}`、`src/experiment_studio/first_divergence_projection.{h,cpp}`；`src/geospatial/products/{sensor_profile,cn_product_metadata}.cpp`、`src/analysis/classification/rs_probability_calibration.cpp`（仅 #2777）；`src/geospatial/util/atomic_fs.{h,cpp}`（仅新增可复用的 staged-publish 助手）、`src/geospatial/util/` 下便携路径助手（仅新增）；`src/app/obia/**`（仅 #2818、#2819）；`src/geospatial/fabric/catalog_service.cpp`（仅 #2775 的时间区间过滤函数；该文件在开放 PR #2863 清单内——Phase 0 核对其 hunk，冲突则 `deferred-owned-by-2863`）；`src/agent/runtime/python_approval_snapshot.cpp` 与 `src/operators/runtime/python_environment.cpp`（仅 #2773；后者在 #2863 清单内，同上规则）；`scripts/**/elf_dep*`（仅 #2796）；`tests/**`（对应回归测试与注册）；`.planning/security-output-transactions-and-contracts-202612/`
> **Read-only:** `.github/workflows/**`；`pi/**`、`src/agent/runtime/{native_conversation_runtime,pi_process}.cpp`、`scripts/pi_p5_release_probe.ps1`（→ 04）；`src/providers/**`、`src/geospatial/remote/**`、`src/geospatial/cog/**`、`src/data/providers/gdal_raster_source_provider.*`、`src/geospatial/probe/**`、`src/app/display/network_probe.cpp`（→ 03）；`tests/` 的 POSIX 头文件与可移植性（→ 05）；开放 PR #2863 / #2864 改动的其余文件
> **Baseline captured:** 2026-12-23 · `origin/master` = `8de0c23f4`（2026-12-22）· open PRs 2（#2863、#2864）· OCR 深审未认领 P1 共 60 条，本 track 认领 21 条

## Mission

2026-12-23 的 OCR 全项目深审（索引 #2861）开出 P0 14 条、P1 94 条；其中 P0 全部与 34 条 P1 已由栈式批处理 PR #2863 / #2864 认领，**仍有 60 条 P1 无人认领**。本 track 认领其中"运行一次就毁掉已有成果、或让结果与证据说谎"的 21 条，按四个共性问题成组修复，而不是逐条打补丁：

- **输出事务化缺口（#2762、#2767、#2768、#2772、#2797）**：`rs:modis_georeference` 的最终重投影、raster resample 与 native clip-by-extent、OTB 失败清理、linear spectral unmixing 的 `errorOut` 路径、`rs:continuum_removal`（及 feature normalize / stack）都直接写最终目标，或在失败/取消时删除/改名目标路径——一次失败或取消就会把上一份完好成果截断或变成 `.partial`。仓库已有 staged + atomic publish 的基础设施（`src/geospatial/util/atomic_fs.cpp` 的 `sicnu::portable::pathFromUtf8` 一族与原子改名），缺的是统一接入。
- **输入信任缺口（#2763、#2769、#2770 已被认领、#2798）**：Landsat MTL 的 `FILE_NAME_BAND_*` 接受绝对路径与 `../`，存在性检查后即被 GDAL 打开并写进输出 GeoTIFF，场景目录外的本地栅格就此泄露；`rs:recode` 不识别 GDAL 已声明的有限 NoData，背景像素静默变成真实地物类别；`rs:obia_features` 只校验 labels 的宽高，不校验 CRS/geotransform，同尺寸但空间网格不同的 labels 被用于逐像素统计。
- **生命周期缺口（#2782、#2799）**：`PluginRegistry::loaded()` 返回内部 `vector<LoadedPlugin>` 的裸指针，锁外解引用可与后台懒加载重分配或 unload erase 竞争；`WorkflowStepBuilder` 保存 jsoncpp 数组元素指针并假设其跨 `append` 稳定，修改旧 step 时触发 UAF。
- **宿主与工具链缺口（#2773、#2783、#2796）**：首次准备托管 Python 环境时 `QLockFile` 位于尚未创建的 `env.directory`，`tryLock(0)` 被误报为 `python.environment_busy`，冷环境永远无法完成准备并阻断后续脚本任务；Windows host-process worker 的默认路径发现与存在性预检使用 ANSI API，与后续 UTF-8→UTF-16 `CreateProcessW` 契约不一致，非 ASCII 安装路径下插件 worker 无法启动；ELF 依赖报告把外部 64 位节长度直接传给 `read()` 且不捕获 `OverflowError`/`MemoryError`。
- **证据诚实性缺口（#2761、#2777、#2784、#2785、#2786、#2787、#2818、#2819）**：SAR speckle 滤波 gamma0 波段后输出元数据仍写成 dataset 级 sigma0；`BenchmarkRunner` 把缺失 prediction 的可评估 truth 排除在 headline 分母之外却标记 Completed（只预测少量正确样本即可得到 100% accuracy）；`FirstDivergenceAnalyzer` 与 profile-aware 分析在输出证据缺失或不可比较时仍判 identical / equivalent 且无 evidence gap；OBIA 的 busy 契约与拒绝新结果路径会静默混用新旧分段证据。

做完之后：五类写入路径统一走"写 staging → 校验 → 原子发布"，失败/取消不触碰既有目标，且每条都有"已有旧成果 → 新运行失败 → 旧成果字节不变"的回归用例；输入路径受限、NoData 与网格校验生效；两处裸指针/悬垂指针消失；评估与分析在证据不足时给出 Indeterminate 或 typed refusal 而不是通过；OBIA 两条契约闭合；每条 issue 对应至少一个失败→通过的回归用例。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8de0c23f4..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。#2863（56 文件）与 #2864（15 文件，base 为 #2863 分支）的路径列入 `OWNED_BY_OPEN_PR` 表；本文认领的 issue 逐条 `gh issue view <n>` 读取正文，若已被其它 PR 认领或已关闭 → 从本 track 移除并记 DECISIONS.md；本文 Write scope 与开放 PR 重叠的文件（`src/geospatial/fabric/catalog_service.cpp`、`src/operators/runtime/python_environment.cpp`）→ `deferred-owned-by-2863`，不修改。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 读 `review/`：`review/PROMPT_DEFECTS.md` Part II、`docs/agents/goal-template.md`；OCR 深审索引 #2861 正文；本 track 21 条 issue 正文全文粘入 BASELINE.md（每条含位置与复现描述）；`.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「#2319 接入表」（`result_lattice` 的接入方式——证据诚实性修复复用它，不另起判定体系）。
5. 读 `CONTEXT.md` 词条：Operator、Determinism Grade、Tool Call Dispatcher、Execution Id；`docs/adr/0211-cli-error-contract-vs-agent-envelope-adapter.md`（退出码与类型化拒绝的契约）。
6. 接口盘点写入 BASELINE.md：`atomic_fs.h` 的 staged-publish 与原子改名入口；`src/verification/result_lattice.h` 的聚合接口；各被认领 issue 所在文件与函数（以 issue 正文的"位置"为准，行号过期时按符号名重定位）；OTB provider 的失败清理入口；`rs:recode` 的 NoData 处理点；`PluginRegistry::loaded()` 的调用点清单；`WorkflowStepBuilder` 的使用方。
7. 落盘 `.planning/security-output-transactions-and-contracts-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable)

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/security-output-transactions-and-contracts-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新工作，按已完成工作包走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未认领完成的 issue 清单。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立核对 21 条 issue 的位置与开放 PR 的文件交集）；#2 = Phase 6 对抗审查（P0/P1：staging 目录的路径与清理、取消与发布的竞态、符号链接与路径穿越、锁与生命周期的正确性、修复是否改变既有数值结果）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 各 issue 的验收描述 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/security-output-transactions-and-contracts-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds.
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1` before any broad run.
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 每条 issue 先按正文复现，再改 | 1–5 |
| `.agents/skills/tdd/SKILL.md` | 每条修复先写失败用例（红）再改（绿） | 1–5 |
| `.agents/skills/codebase-design/SKILL.md` | staged-publish 助手作为唯一深 seam，五个写入点只做薄接入 | 1 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突 | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：各 issue 的验收以其正文为准；类型化拒绝沿用 ADR 0211 的错误码体系；证据不足时的结论复用 `result_lattice`（空 → Indeterminate），不新增判定词；staged-publish 的 staging 目录命名与清理规则沿用 `atomic_fs` 既有约定。
2. **失败项处置**：某条 issue 在本机不复现 → 记录最小复现尝试，标 `not-reproduced`，不改代码；修复会改变既有数值结果（如 NoData 参与统计）→ 改，并在 EVIDENCE.md 记录修复前后的数值对照；issue 落在开放 PR 文件或其它 track 写范围 → `deferred-owned-by-<PR#/track>`；OBIA 两条需要跨线程重设计 → 以最小改动闭合契约，重设计部分记 `wontfix-needs-design`。
3. **命名/编号**：新增助手 `sicnu::publish::stagedWrite()`（或沿用 `atomic_fs` 既有命名，Phase 0 定）；新增测试 `tests/test_<module>_ocr_p1_<issue#>.cpp`（CTest 同名，一个 issue 一个目标或并入同模块目标并按 issue 号命名用例）；不新增 ADR（若 staged-publish 需要记录为统一约定，用 `docs/adr/0215-staged-output-publication.md`，Phase 0 以 `ls docs/adr` 复核——当前 0213 已被两份 ADR 占用，撞号顺延）。
4. **资源与超时**：单条 issue 的复现 + 修复 + 定向测试 ≤ 30 分钟；超时记 EVIDENCE.md 并在本工作包末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；测试只用仓库内夹具与合成数据。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| OCR 深审规模与认领情况 | `gh issue list --state open --limit 150` → 117 个（#2746–#2862）：P0 14、P1 94、P2-P3 清单 8；PR #2863 正文认领 14 P0 + 20 P1，#2864 认领 5 P1；正文比对后未认领 P1 = 60 |
| 输出事务化五条（未认领） | #2762（modis_georeference 绕过 staged publication）、#2767（resample / clip-by-extent 直接写最终目标）、#2768（OTB 失败清理不区分既有目标）、#2772（unmixing `errorOut` 未关闭数据集）、#2797（continuum_removal 失败时删除目标） |
| 输入信任三条（未认领） | #2763（Landsat MTL `FILE_NAME_BAND_*` 路径逃逸）、#2769（`rs:recode` 不识别有限 NoData）、#2798（`rs:obia_features` 不校验 CRS/geotransform） |
| 生命周期两条（未认领） | #2782（`PluginRegistry::loaded()` 裸指针）、#2799（`WorkflowStepBuilder` jsoncpp 元素指针跨 append） |
| 证据诚实性八条（未认领） | #2761、#2777、#2784、#2785、#2786、#2787、#2818、#2819；#2834（split 与 format）归 05 |
| 其余认领三条 | #2773（托管 Python 环境 `QLockFile` 目录未创建；`python_environment.cpp` 在 #2863 清单内 → 默认 deferred）、#2783（host-process worker 路径发现用 ANSI API）、#2796（ELF 依赖报告未捕获 `read()` 的溢出/内存错误） |
| 既有 staged / atomic 基础设施 | `git grep -n 'sicnu::portable::pathFromUtf8' origin/master -- src/geospatial/util/atomic_fs.cpp` → `:87`、`:140`、`:703`；`src/geospatial/util/atomic_fs.{h,cpp}` |
| 文件位置 | `src/operators/rs/{rs_modis_georeference_operator,rs_continuum_removal_operator,rs_spectral_unmixing_operator,rs_obia_features_operator,rs_landsat_import_operator}.{h,cpp}`、`src/analysis/classification/rs_classifier_svm.{h,cpp}`、`src/sdk/exprs/{plugin_registry,workflow_builder}.{h,cpp}`、`src/experiment/{benchmark_runner.cpp,debugger/first_divergence.cpp}`、`src/geospatial/products/{sensor_profile,cn_product_metadata}.cpp`、`src/plugins/framework/plugin_runtime_host.cpp` 均存在于 `origin/master` |
| 共享判定体系已落地 | `git grep -l -F result_lattice origin/master -- src` → 7 文件；`.planning/foundation-ui-agent-swarm-p2-burn-202612/PR_BODY.md`「#2319 接入表」 |
| 开放 PR 为栈式 | `gh pr list --state open`：#2863（base master）、#2864（base `zcode/p0-batch-202612`） |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| A | 输出事务化（#2762 #2767 #2768 #2772 #2797） | 统一 staged-publish 助手；五处接入；每条配"旧成果字节不变"回归用例 |
| B | 输入信任（#2763 #2769 #2798） | MTL 波段路径限定在场景目录内（拒绝绝对路径与 `..`）；`rs:recode` 识别有限 NoData 并在输出保留；`rs:obia_features` 校验 CRS/geotransform 并类型化拒绝 |
| C | 生命周期与宿主（#2782 #2799 #2783） | `PluginRegistry::loaded()` 返回快照或带锁访问器；`WorkflowStepBuilder` 改为按索引/重新查找而非保存元素指针；host-process worker 的路径发现改用 UTF-16 API；竞态、UAF 与非 ASCII 路径回归用例 |
| D | 证据诚实性（#2761 #2777 #2784 #2785 #2786 #2787 #2818 #2819） | SAR 元数据按波段声明；CN BandID 归一；annotation 查询补 `dataset_version_id`；Benchmark 缺失 prediction 计入分母或判 Indeterminate；FirstDivergence / profile 分析在证据缺失时给出 evidence gap；OBIA busy 契约覆盖 rehydration、拒绝新结果时恢复旧标签 |
| E | 收尾 | #2773（#2863 合入后复核或本 track 修复）；PR_BODY 的 issue 处置表（21 行）；CHANGELOG |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 21 条 issue 正文落盘 + 开放 PR 文件表 + GOAL/BASELINE 落盘 | 22 |
| 1 | 工作包 A | 80 |
| 2 | 工作包 B | 60 |
| 3 | 工作包 C | 44 |
| 4 | 工作包 D | 86 |
| 5 | 工作包 E + 测试收口 + 文档（CHANGELOG）+ 认证 | 28 |
| 6 | 交叉复核（3 只读子代理） | 22 |
| 7 | 复核发现修复 + Rebase + PR | 18 |

## Required planning files

`.planning/security-output-transactions-and-contracts-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 21 条 issue 表、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. A：五条各有一个回归用例 → `QT_QPA_PLATFORM=offscreen ctest -R '_ocr_p1_(2762|2767|2768|2772|2797)' -j1` → 100% passed（断言失败/取消后旧目标 sha256 不变、无 `.partial` 残留）。
2. B：三条回归用例 → `ctest -R '_ocr_p1_(2763|2769|2798)' -j1` → 100% passed（路径逃逸被拒绝、NoData 不参与映射、网格不一致被拒绝）。
3. C：三条回归用例 → `ctest -R '_ocr_p1_(2782|2799|2783)' -j1` → 100% passed；`git grep -n 'vector<LoadedPlugin>' origin/master -- src/sdk/exprs/plugin_registry.h` 所指接口在 worktree 中不再以裸指针形式返回（EVIDENCE.md 记录新签名）。
4. D：八条回归用例 → `ctest -R '_ocr_p1_(2761|2777|2784|2785|2786|2787|2818|2819)' -j1` → 100% passed（证据缺失时结论为 Indeterminate 或 typed refusal，而非通过）。
5. #2796 → `ctest -R '_ocr_p1_2796' -j1` → 100% passed（损坏 bundle 返回类型化错误而非巨量分配或异常中止）；被修改模块的既有定向套件全绿 → `ctest -R 'operator|classification|benchmark|first_divergence|plugin|workflow_builder|obia' -j1` → 100% passed（排除 01 负责的既有失败，逐条在 EVIDENCE.md 说明归属）。
6. issue 处置表完整 → PR_BODY.md 中 21 行，每行有且仅有一个状态（fixed / already-fixed / not-reproduced / deferred-owned-by-… / wontfix-needs-design）；`open` 状态行数 = 0。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/security-output-transactions-and-contracts-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/security-output-transactions-and-contracts-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-security-output-transactions-and-contracts-202612 -b zcode/security-output-transactions-and-contracts-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/security-output-transactions-and-contracts-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每个工作包完成后 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。
4. 每个工作包 commit 后执行 `git fetch origin && git rebase origin/master`；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
5. 本地验证按 Build resources 硬约束执行；最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md。
6. `git push -u origin zcode/security-output-transactions-and-contracts-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/security-output-transactions-and-contracts-202612 --title "fix: OCR 深审未认领 P1 —— 输出事务化、输入信任、生命周期与证据诚实性（21 条）" --body-file .planning/security-output-transactions-and-contracts-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已完成工作包、issue 处置现状、失败步骤原文、退出码），向用户报告后停止。
