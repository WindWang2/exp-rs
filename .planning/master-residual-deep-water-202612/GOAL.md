# GOAL — 02 · 基础完善：master 测试残余 8 项深水收口（每项带线索的封闭清单，不跑全量）

/goal  target-agent=zcode  budget=360000000  subagents<=3  ci=none  autonomy=full  defaults=best

> **Track branch:** `zcode/master-residual-deep-water-202612` (worktree `../exp-rs-master-residual-deep-water-202612`, off `origin/master`)
> **Mode:** unattended long-running epic. **不使用 CI，也不等待 CI：全程不读取任何远端运行结果或 PR 检查状态，验收只认本地命令的实际输出。** 本 track 是**封闭清单**：只处理下列 8 项，每项一个独立的提交与一组定向测试；**不跑全量快速套件**（全量由 `scripts/dev/run_fast_suite.py` 另行安排），只跑这 8 项对应的测试目标与被改动模块的定向套件。
> **Write scope:** 第 1 项：`tests/test_build_wiring_drift.cpp`、`src/cli/outputs_crypto_commands.{h,cpp}`（仅 shim 的去留与 `SICNU_CLI_CRYPTO_SHIM` 宏一处）、`tests/CMakeLists.txt` 中 `cli_outputs_crypto_shim` 的注册行；第 2 项：`src/experiment/debugger/first_divergence.{h,cpp}`、`src/experiment/debugger/*`（`#2786` / `#2787` 的 verdict 逻辑）、`tests/test_experiment_debugger.cpp`——**这两个源文件与测试文件正在开放 PR #2882 中被改动，本项在其合入前让位**（见 Phase 0 第 3 步）；第 3 项：`src/app/display/network_probe.{h,cpp}`、`src/providers/wms/qgsblockingnetworkrequest.*`（若存在于 `src/providers`；`src/core/network/qgsblockingnetworkrequest.*` 属于 QGIS 上游区，只读，需要修改时记录为 `deferred-qgis-vendored` 并给出补丁建议）、`tests/test_network_probe.cpp`、`tests/test_project_context_remote_probe.cpp`；第 4 项：`src/operators/runtime/` 下模型运行时注册表与会话池的实现文件（Phase 0 以 `git grep -n 'cachedSessionCount'` 定位）、`tests/test_r31_t01_model_identity.cpp`；第 5 项：`src/operators/rs/rs_kmeans_operator.{h,cpp}`、`src/analysis/classification/rs_classification_pipeline.{h,cpp}`（仅 tile 预测路径的缩放与 seeding）、`tests/test_rs_operators.cpp`（仅 `RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)` 一例及其夹具）；第 6 项：`src/experiment/benchmark_runner.{h,cpp}`、`tests/test_experiment_benchmark_r4.cpp`、`docs/adr/0219-benchmark-label-vocabulary.md`（新：词表语义的裁决记录）——**源文件与测试文件同样在 #2882 中，合入前让位**；第 7 项：`src/geospatial/products/cn_product_metadata.{h,cpp}`、`data/products/sensor_profiles/cbers.json`、`tests/test_cn_product_fixtures.cpp`；第 8 项：`src/providers/wms/qgswmsprovider.cpp`、`tests/test_wms_provider_ocr_p1_2781.cpp`（**同样在 #2882 中**，只做复核）；公共：`docs/development/master-residuals.md`（新：8 项的处置台账）、`.planning/master-residual-deep-water-202612/`
> **Read-only:** `.github/workflows/**`；开放 PR #2882 改动的 22 个文件（Phase 0 取清单）；`pi/**`、`vendor/**`；`src/core`、`src/gui` 的 QGIS 上游原样代码；`src/platform/digest.*`、`src/verify/**`、`src/verification/**`（→ 04）；`scripts/local-gate.sh`、`resources/translations/*.ts`（→ 01）；`tests/CMakeLists.txt` 中非本 track 的注册行
> **Baseline captured:** 2026-12-26 · `origin/master` = `8e5b6a368`（2026-12-26）· open PRs 1（#2882）· open issues 10（含 #2865）

## Mission

master 上的测试失败已经被两条线追了很久。我方下发的"快速套件清零"track 连续三次没有产出（`foundation-fast-suite-green-202612`、`…-202612b` 合入的是别的范围、`…-202612c` 启动后无 PR）——原因是它把目标写成了"全量清零"：开放式、每次全量约 100 分钟、没有可判定的工作包。另一条线（Devin 的 `master-test-burndown`，PR #2882）换了一种做法并留下了目前最可靠的作战图 `.planning/master-test-burndown-202612/TRIAGE.md`：94 条失败分六类，约 30 条修复、约 24 条核销候选，**最后剩下 8 项"残余深水"**，每一项都带 narrowing 线索：

1. **build wiring drift ×3**：`cli_outputs_crypto_shim` 故意自供 `CliIO` 定义、不链 `cli_commands.cpp`（文档化架构；#2878 之后真 CLI 已接管 `pack` / `unpack`，shim 作为 command-body contract 保留）——gate 需要"原则性豁免"或"shim 退役"的裁决；另两项（test-TU-includes、Q_OBJECT-moc）疑 #2876 模块化造成的真漂移，未勘。
2. **experiment_debugger ×2**：Slice C（`#2786`：digest-less pipelines 应判 incomplete，`gapNamed` 为 false）与 Slice D（`#2787`：operator group verdict 同族）——比较 / 裁决逻辑契约断裂。
3. **remote_probe case2**：过了 #2842 的私网守卫后，实况 fetch 得到 `Offline(5)` 而非 `Ready`；"无一只单元测试用真的 `QgsBlockingCapabilitiesFetcher` 打 loopback"——最小复现方案在案。
4. **r31_t01**：模型注册表真回归——`cachedSessionCount` 2 vs 1，directed reload 后身份未换。
5. **kmeans scale**：缩放实现与 pipeline 的应用点都已被排除，残余嫌疑是 `cv::kmeans` 的确定性 seeding 落入局部最优（z 空间全局最优为 {A,C}/{B,D}，Lloyd 迭代不保证）。
6. **EXP-4 / benchmark_r4**：`#2785` 的计数语义需要裁决——未匹配的可评估行计为错误，还是预测侧忽略标签豁免整行；两种读法对应不同的计数。
7. **cn_fixtures cbers**：fixture XML 的产品本地编号 1–4 与 W2b-03 纠正后的官方编号 B5–B8 不一致，两者皆"真"但解析契约断裂；正确的解可能是"产品本地编号 → 官方波段"的别名解析层。
8. **wms_provider_ocr 残余**：typed refusal 已修，待复核。

做完之后：8 项各有明确处置——修复（配回归用例）、语义裁决（写入 ADR 或决策记录并有测试固化）、或有证据的 `deferred`；每一项的测试目标在本机通过，或该项以书面理由移交；`docs/development/master-residuals.md` 成为这 8 项的处置台账，后续任何人接手都能从台账继续。

## Phase 0 — 先读最新 master / PR / review（必做，不得跳过）

1. `git fetch origin --prune`；记录 `origin/master` SHA；`git log --oneline 8e5b6a368..origin/master` 粘入 BASELINE.md。
2. `gh` 登录态：Linux 宿主直接 `gh auth status`；Windows 沙箱里 `APPDATA` 为空时 `gh` 会误报未登录——先 `export APPDATA="<用户目录>/AppData/Roaming"`（Git Bash）再检查；GitHub 接口偶发 EOF，同一命令重试 2 次；仍失败才改用无认证 REST。三者都失败 → 记 `UNDETERMINED`。**只允许读取 PR 与 issue 的正文、标题和文件清单；不得读取任何 workflow 运行、检查结果或队列状态。**
3. 开放 PR 文件级比对：`gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName,files`。若 #2882 仍开放：其 22 个文件列入 `OWNED_BY_OPEN_PR` 表；第 2、6、8 项涉及的 `src/experiment/benchmark_runner.cpp`、`src/experiment/debugger/first_divergence.cpp`、`tests/test_experiment_debugger.cpp`、`src/providers/wms/qgswmsprovider.cpp`、`tests/test_platform7_library.cpp`、`tests/test_r31_t01_model_identity.cpp` 等在其中——**这几项先做"归因与裁决"部分（读代码、写决策记录、写好测试但不在被占用的文件上落笔），等 #2882 合入后再在其之上实现**；若启动时 #2882 已合入，则直接以其合入后的代码为基线。若某开放 PR 覆盖本文 Mission ≥ 50%：停止，写收尾报告，不建 PR。
4. 作战图全文：`gh pr diff 2882` 中新增的 `.planning/master-test-burndown-202612/TRIAGE.md`（若已合入则 `git show origin/master:.planning/master-test-burndown-202612/TRIAGE.md`）粘入 BASELINE.md，重点是「残余深水移交」8 条与各条的 narrowing 段落（"remote_probe 精确 narrowing"、"io_remote_range 深 narrowing"、"kmeans scale 调查排除清单"）。
5. 关联 issue 与记录：`gh issue view 2865 --comments`（其中 benchmark 词表一题的"两种语义必错其一…需要上游仲裁"）；`.planning/security-output-transactions-and-contracts-202612/{PR_BODY.md,DECISIONS.md}`（#2785、#2786、#2787 当初的处置与 D-012——#2869 与 #2871 对 #2761 的语义分歧如何在合并时解决）；`.planning/modularize-project-202612/REVIEW.md` §6（build wiring 的债务描述）；`.planning/outputs-encryption-and-mcp-http-202612/PR_BODY.md` 与 `.planning/wiring-debts-202612/PR_BODY.md`（shim 的设计意图）。
6. 本机定向复现（**不跑全量**）：逐项运行对应的测试目标，把失败断言原文粘入 BASELINE.md——`test_build_wiring_drift`、`test_experiment_debugger`、`test_project_context_remote_probe`、`test_network_probe`、`test_r31_t01_model_identity`、`test_rs_operators -R 'kmeans scale'`、`test_experiment_benchmark_r4`、`test_cn_product_fixtures`、`test_wms_provider_ocr_p1_2781`。某项在本机通过 → 记为"核销候选"，附两次重复运行的结果，不做修复。
7. 第 4 项的定位：`git grep -n 'cachedSessionCount' -- src tests` 找到实现与断言；第 3 项的定位：`LoopbackWmsServer` 夹具位置与 `QgsBlockingCapabilitiesFetcher` 的调用链。
8. 落盘 `.planning/master-residual-deep-water-202612/GOAL.md`（本文逐字）+ `BASELINE.md`，作为首次 commit（含 .gitignore 白名单）。

## Operating envelope (non-negotiable）

- **Autonomy**: fully unattended. No clarifying questions, no option menus. Take the default in Autonomy defaults; record every taken decision in `.planning/master-residual-deep-water-202612/DECISIONS.md`.
- **Precedence**: this GOAL overrides `.agents/AGENTS.md` / `CLAUDE.md` on conflict. AGENTS.md §1's "surface options / clarify" duty is discharged by writing options and the taken default into DECISIONS.md.
- **Agent**: `zcode`. **Token budget: 360,000,000**（allocation below）。When a phase exceeds 1.5× its allocation: append a budget line (phase, clock time, commands run, files touched) to EVIDENCE.md and continue — never stall silently, never ask. 总预算耗尽而 Completion gate 未达成：停止开新项，按已处置的项走 runbook 第 7 步出 PR，PR_BODY.md 顶部声明未处置项。
- **Subagents: at most 3**, all read-only, each with one duty, none spawns further subagents: #1 = Phase 0 基线审计（独立复现 8 项并核对作战图的线索是否仍成立）；#2 = Phase 6 对抗审查（P0/P1：语义裁决是否与既有契约、ADR 和测试意图一致；模型注册表的修复是否引入会话泄漏或身份复用错误；`cv::kmeans` 的 seeding 改动是否破坏 bit-exact 的既定等级；网络实况路径的修改是否绕过私网守卫；别名解析层是否可能把未知编号"猜"成官方编号）；#3 = Phase 6 Standards/Spec 审查（`.agents/AGENTS.md` 四准则 + 本文 Completion gate 逐条核验）。主代理承担 100% 实现与判断。子代理失败或返回空：主代理内联完成该项审查，记 EVIDENCE.md，不追加名额。
- **No CI（硬规则）**: 不读取 CI 运行结果或 PR 检查状态（禁止 `gh run`、`gh pr checks`、`statusCheckRollup`），不做队列分诊，不改 `.github/workflows/**`，PR 创建后不回头读检查状态。验收只认本地命令的实际输出 → `.planning/master-residual-deep-water-202612/EVIDENCE.md`。Every capability claim maps to a local command + exit code, or is explicitly marked not-executed.
- **Branching**: `master` is read-only. Create worktree + branch before the first edit.
- **Build entry**: configure via `CMakePresets.json` presets (development preset `build-dev`); record the configure exit code once in EVIDENCE.md. `build.cmd` / `configure_*.cmd` at repo root carry stale absolute paths from past tracks — do not follow them (defect D-028).
- **Build resources (hard)**: `CMAKE_BUILD_PARALLEL_LEVEL=2`, `CTEST_PARALLEL_LEVEL=1`; Ninja `-j2`, drop to `-j1` when RSS > 70% or load > 1.5× cores; `-j$(nproc)` is forbidden. Measure RSS with `tasklist` on Windows (`ps` on Linux); load via `uptime` (Linux). On a host where a trigger is not measurable, record that fact once in EVIDENCE.md as not-executed and run `-j2` unconditionally. Log CPU/RSS every 60 s during builds. 注意 `test_rs_operators` 是大二进制，构建约 10 分钟——一次改完再编。
- **Tests**: `QT_QPA_PLATFORM=offscreen`; targeted `ctest -R <family> -j1`；**禁止运行全量快速套件**。
- **Exit**: PR created, not merged; worktree retained until merge, then removed.

## Skills (load proactively)

| Skill | Use it for | Phase |
| --- | --- | --- |
| `.agents/skills/diagnosing-bugs/SKILL.md` | 8 项逐一按线索复现与归因；判别实验（最小独立二进制打正常服务器） | 1–8 |
| `.agents/skills/tdd/SKILL.md` | 每项修复先有失败用例；语义裁决先写成会失败的测试 | 1–8 |
| `.agents/skills/code-review/SKILL.md` | Phase 6 子代理 #2/#3 的审查流程 | 6 |
| `.agents/skills/resolving-merge-conflicts/SKILL.md` | runbook 第 3 步 rebase 冲突（含 #2882 合入后的同文件） | 7 |

## Autonomy defaults (do not ask — apply these)

1. **格式/来源**：8 项以 TRIAGE.md「残余深水移交」为准；每项的处置状态 ∈ {fixed, adjudicated-and-fixed, deferred-owned-by-2882, deferred-qgis-vendored, wontfix-environment, closed-as-passing}；语义裁决取与既有契约文档、ADR 与同一提交内测试意图一致的一侧，另一种读法与不选的理由写入 DECISIONS.md，并在 `docs/adr/0219-benchmark-label-vocabulary.md` 固化（Phase 0 以 `ls docs/adr` 复核——当前最高 0218，且 0213 存在撞号，取第一个空号）。
2. **失败项处置**：本机不复现 → 重复两次仍通过则 `closed-as-passing`（附两次输出），不修复；需要改 `src/core`、`src/gui` 的上游代码 → `deferred-qgis-vendored`，并在台账中给出补丁建议与复现；需要 INPE 官方文档才能裁决波段编号（第 7 项）→ 实现别名解析层时坚持"未知编号降级为 unknown、绝不猜测"的既定原则（`cn_product_metadata` 的 WFI note），只登记确有依据的别名，其余交 `needs-domain-ruling`；`cv::kmeans` 的 seeding（第 5 项）若无法在不违反确定性等级的前提下修复 → 记录判别实验的结论并把该用例改为"记录局部最优的稳定输出"或标 `wontfix-nondeterministic-solver`，不放宽断言到恒真；shim（第 1 项）的去留 → 取"退役"：#2878 之后真实 CLI 已可达且有用例覆盖，shim 作为 command-body contract 的职责已由 `test_cli_outputs_crypto_dispatch` 承担——若退役会丢失 shim 独有的用例，则改为在 gate 中登记一条带理由的豁免。
3. **命名/编号**：台账 `docs/development/master-residuals.md`；新增回归用例命名含原线索编号（如 `R1-shim-retired`、`R3-real-fetcher-loopback`）；新测试 `tests/test_network_probe.cpp` 内新增"真 fetcher 打 loopback"一例（不新建文件，除非该文件在 #2882 内）；不新增模块。
4. **资源与超时**：单项的复现 + 归因 + 修复 + 定向测试 ≤ 60 分钟（`test_rs_operators` 的构建另计）；超时记 EVIDENCE.md 并在本项末尾重试一次。
5. **对外动作**：对 origin 只读 `git fetch` 允许；push 仅在 runbook 第 6 步；不触发 workflow；不在 issue 下评论；不读取任何 CI 运行结果；网络类测试只连接 loopback。
6. **范围外发现**：记入 EVIDENCE.md 的 `OUT_OF_SCOPE` 节（不在 8 项内的失败一律只登记不处理）；P0 级另在 PR_BODY.md 顶部以 `P0 (out of scope)` 标注。
7. **依赖新增**：不新增第三方依赖、不新增构建选项。

## Current state & evidence (verified)

| Fact | Evidence |
| --- | --- |
| 作战图与余量 | `.planning/master-test-burndown-202612/TRIAGE.md`（经 PR #2882 新增）：基线 94 条失败 / 六类；「94 基线最终处置账目」：修复实证绿约 30 例、核销候选约 24、**残余真失败约 15，归并为 8 项深水** |
| 8 项深水的原文 | 同文「残余深水移交（全部有 narrowing）」：① build wiring drift ×3（shim 自供给需 gate 豁免或退役裁决；TU-includes / moc 疑 #2876 真漂移未勘）；② experiment_debugger ×2（#2786 / #2787 verdict 契约，incomplete 判定断裂）；③ remote_probe case2（过守卫后实况 fetch Offline；"无一例用真 blocking fetcher 打 loopback"）；④ r31_t01（模型注册表真回归，cachedSessionCount / 身份）；⑤ kmeans scale（cv::kmeans seeding 局部最优）；⑥ EXP-4 / benchmark_r4（#2785 计数语义裁决点）；⑦ cn_fixtures cbers（INPE 编号 1–4 vs 官方 B5–B8）；⑧ wms_provider_ocr 残余（已修 typed refusal，待复核） |
| 我方"清零"track 连续未产出 | `gh pr list --state all --head zcode/foundation-fast-suite-green-202612c` → 空；远端无该分支的 PR；#2880 的披露提到本地工作区 `exp-rs-foundation-fast-suite-green-202612c` 出现过未提交修改但无 PR |
| #2882 仍在开放且与本 track 有文件交集 | `gh pr view 2882`：22 个文件、19 个提交，最近更新 2026-12-26T14:47Z；含 `src/experiment/benchmark_runner.cpp`、`src/experiment/debugger/first_divergence.cpp`、`tests/test_experiment_debugger.cpp`、`tests/test_r31_t01_model_identity.cpp`、`tests/test_platform7_library.cpp`、`src/providers/wms/qgswmsprovider.cpp` |
| 关键位置 | `src/experiment/benchmark_runner.cpp:369-382`（`labelSet` 并入 prediction 侧标签）；`tests/test_rs_operators.cpp:4647`（`RS kmeans scale=false clusters on raw DN, scale=true on z-scores (AG5-1)`）；`tests/CMakeLists.txt:2280`（`cli_outputs_crypto_shim`）、`src/cli/outputs_crypto_commands.cpp:372`（shim 编译点）；`src/core/network/qgsblockingnetworkrequest.*`（上游区）；`tests/test_cn_product_fixtures.cpp:116`（`cbers4_mux_inpe`）、`data/products/sensor_profiles/cbers.json` |
| #2785 的语义争议早有记录 | `gh issue view 2865 --comments`："两种语义必错其一…倾向后者（schema 词表不应被模型的臆造类别稀释），但这是语义决策，需要上游仲裁" |
| 全量套件的成本 | `.planning/foundation-fast-suite-green-202612b/PR_BODY.md`（#2875）：单次全量 5895–6060 s——这是本 track 不跑全量的理由 |

## Work packages

| ID | Package | Key deliverables |
| --- | --- | --- |
| R1 | build wiring drift ×3 | shim 退役（或带理由的豁免）；TU-includes 与 moc 两项在 #2876 之后的真漂移归因与修复；`test_build_wiring_drift` 全绿 |
| R2 | experiment_debugger ×2 | `#2786` / `#2787` 的 incomplete 判定；Slice C / D 用例全绿（#2882 合入前只做归因与测试草稿） |
| R3 | remote_probe case2 | "真 `QgsBlockingCapabilitiesFetcher` 打 loopback"的最小复现单元测试；二分定位在 fetcher 本体还是 ProjectContext 集成路径；修复或 `deferred-qgis-vendored` 附补丁建议 |
| R4 | r31_t01 | `cachedSessionCount` 与 directed reload 身份的回归根因；修复 |
| R5 | kmeans scale | 判别实验（固定 seeding、多次初值）；在不破坏确定性等级的前提下修复，或如实记录并给用例一个稳定且非恒真的断言 |
| R6 | EXP-4 / benchmark_r4 | 词表语义裁决（truth 词表为权威，prediction 侧未知标签 skip + 计数）；ADR；`#2785` 与 EXP-4 两族用例同时通过 |
| R7 | cn_fixtures cbers | "产品本地编号 → 官方波段"别名解析层（不猜测）；或 `needs-domain-ruling` 并列出需要的官方依据 |
| R8 | wms_provider_ocr 残余 | 复核 typed refusal；本机两次通过则 `closed-as-passing` |
| R9 | 台账 | `docs/development/master-residuals.md`：8 项的根因、处置、用例与证据指针 |

## Execution order & token budget (360,000,000 total)

| Phase | Content | Budget (M tokens) |
| --- | --- | --- |
| 0 | 基线审计 + 作战图落盘 + 8 项定向复现 + #2882 交集 + GOAL/BASELINE 落盘 | 22 |
| 1 | R1 + R8（无文件冲突的两项） | 52 |
| 2 | R3 + R4 | 86 |
| 3 | R5 + R7 | 66 |
| 4 | R2 + R6（#2882 合入后实现；合入前完成归因、裁决与测试草稿） | 64 |
| 5 | R9 台账 + 文档 + 认证 | 30 |
| 6 | 交叉复核（3 只读子代理） | 22 |
| 7 | 复核发现修复 + Rebase + PR | 18 |

## Required planning files

`.planning/master-residual-deep-water-202612/`（在 worktree 内创建）：`GOAL.md`（本文逐字存档）· `PLAN.md` · `BASELINE.md`（含 8 项的复现原文、`OWNED_BY_OPEN_PR` 表）· `DECISIONS.md` · `EVIDENCE.md` · `REVIEW_LOG.md` · `PR_BODY.md`。

## Completion gate

1. 8 项各有处置 → `docs/development/master-residuals.md` 含 8 个小节，每节有根因、处置状态、用例名与证据指针；状态不在第 1 条 Autonomy default 所列集合内的小节数 = 0。
2. 可动的项在本机通过 → `QT_QPA_PLATFORM=offscreen ctest -R 'test_build_wiring_drift|test_network_probe|test_project_context_remote_probe|test_r31_t01_model_identity|test_cn_product_fixtures|test_wms_provider_ocr_p1_2781' -j1` → 100% passed（标 `deferred-qgis-vendored` 或 `wontfix-environment` 的项除外，逐条列出）；`ctest -R 'kmeans scale' -j1` → 100% passed 且该用例的断言不是恒真。
3. #2882 合入后可动的项 → 若启动时 #2882 已合入：`ctest -R 'test_experiment_debugger|test_experiment_benchmark_r4' -j1` → 100% passed；若仍开放：这两项以"归因 + 裁决 + 测试草稿"交付，并在台账标注 `deferred-owned-by-2882`。
4. 语义裁决有记录 → `test -s docs/adr/0219-benchmark-label-vocabulary.md` → exit 0（编号以 Phase 0 复核为准）；两种读法与取舍理由在 DECISIONS.md。
5. 最小复现资产 → `tests/test_network_probe.cpp` 含"真 fetcher 打 loopback"一例（若该文件不在 #2882 内）；其结论（绿 / 红）写入台账。
6. 未跑全量 → EVIDENCE.md 中不出现 `run_fast_suite.py` 的调用记录；所有验证均为定向测试。
7. PR_BODY 写明「未使用 CI，验收全部来自本地命令」并列出 8 项处置表；`git diff --name-only origin/master -- .github` → 无输出。
8. 三份独立审查写入 REVIEW_LOG.md，P0/P1 = 0，P2/P3 fixed or justified → `grep -cE '\| P0 \||\| P1 \|.*open' .planning/master-residual-deep-water-202612/REVIEW_LOG.md` → 0。
9. 全文不可判定词命中数 = 0 → `grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/master-residual-deep-water-202612/GOAL.md | grep -vc "grep -E"` → 0。

## PR runbook (execute verbatim)

1. `git worktree add ../exp-rs-master-residual-deep-water-202612 -b zcode/master-residual-deep-water-202612 origin/master`；此后全部工作只发生在 worktree 内。
2. 在 worktree 内向 `.gitignore` 追加本 track 白名单（照 `.planning/lab-spec-data-driven/` 条目的三行模式），执行 `git check-ignore -v .planning/master-residual-deep-water-202612/GOAL.md`，确认无输出（exit 1）后，把 `.gitignore` 与 GOAL.md 一并作为首次 commit。
3. 每完成一至两项 commit 一次；把 `git status --porcelain` 的完整输出粘进 EVIDENCE.md 对应小节。#2882 合入后立即 `git fetch origin && git rebase origin/master`，再实现 R2 与 R6；冲突时加载 `.agents/skills/resolving-merge-conflicts/SKILL.md`，其验证步骤按本 GOAL 的 Tests 行执行。
4. 本地验证按 Build resources 硬约束执行；输出进 EVIDENCE.md。
5. 最后提交前执行存在性断言（`docs/agents/goal-template.md` "存在性断言"节的两条命令），结果粘进 EVIDENCE.md；随后运行 `bash scripts/local-gate.sh --fast`（若 01 尚未合入导致其 `node` / `translations` 两步失败，在 EVIDENCE.md 如实记录并附 `--skip node,translations` 的结果，不改脚本）。
6. `git push -u origin zcode/master-residual-deep-water-202612`。失败时：stderr 原文记入 EVIDENCE.md；若错误含 hook/BLOCKED 字样，原样重试一次；仍失败则跳到第 9 步写收尾报告并停止。`git-guardrails-claude-code` 技能仅描述 hook 机制——禁止在本 track 内执行它的任何安装步骤。force push 在任何情况下禁止。
7. `gh pr create --base master --head zcode/master-residual-deep-water-202612 --title "test: master 残余 8 项深水收口 —— build wiring、debugger verdict、remote_probe、模型注册表、kmeans、benchmark 词表、CBERS 波段别名" --body-file .planning/master-residual-deep-water-202612/PR_BODY.md`。Do not merge. 不读取 PR 检查状态。Report the PR URL and stop.
8. 收到 reviewer 修改请求：视为同一 track 的续跑——逐条回复、修改、commit、push，重跑第 5 步断言；仍 do not merge。
9. 任何一步无法完成（push 被拦且重试无效、rebase 无法收敛、gh 不可用）：在 EVIDENCE.md 写收尾报告（已处置项、失败步骤原文、退出码），向用户报告后停止。
