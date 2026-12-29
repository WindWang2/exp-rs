# BASELINE — foundation-fast-suite-last-mile-202612

> 采集：2026-12-28，worktree `../exp-rs-foundation-fast-suite-last-mile-202612`，分支 `zcode/foundation-fast-suite-last-mile-202612`。

## 0. Phase 0 时点漂移

- GOAL 撰写时 `origin/master` = `535b0b2ba`，open PRs = {#3002, #3015}。
- **Phase 0 实测（2026-12-28）**：`git fetch origin --prune` 后 `origin/master` = **`dec0e3d243`** —— **#3015（componentize-phase8-processing-shell）已合入**。`git log --oneline 535b0b2ba..origin/master`（19 commits，全部属 #3015 分支，含 merge commit）：
  ```
  dec0e3d243 Merge pull request #3015 from WindWang2/zcode/componentize-phase8-processing-shell-202612
  f2ad78cd3f Merge master into componentize-phase8: .gitignore 两侧白名单均保留（吸收 #3016 门禁修复）
  39af2a72d8 Merge master into componentize-phase8: .gitignore 两侧白名单均保留
  d5d50aa668 docs(planning): phase8 — exit record (push + PR #3015)
  ab51bd480c docs(planning): phase8 — final-commit local-gate record (pre-existing walls + verification-artifact node e2e attribution)
  0c5544ab2a docs(phase8): closing evidence — full build under local #3003 merge (8033/8040), TU-environment parity proof, cropped re-verification at HEAD, review log, final PR body
  a4c523573d fix(build): phase8 — restore TU-environment parity for split sub-targets
  4ec7703816 docs(planning): phase8 — D-16 wiring-drift oracle (baseline 85/81/4 identical; +51 rule-11 false positives from TARGET_OBJECTS owner model, disclosed)
  aea8e99ff1 docs(planning): phase8 — local-gate as-is record (pre-existing build wall + translation freshness probe), D-15
  f7e45ce055 docs(planning): phase8 — WP D cropped-profile evidence (headless_science green; raster_only gui slices hit pre-existing wall), D-11 ctest wrappers, D-13 open-PR recheck, D-14 closing-build strategy
  2decaf23b1 docs(planning): phase8 — RV-2 adversarial review findings (P0/P1/P2 all fixed) + RV-3 standards review + gate-5 delta evidence
  513faf990b fix(build): phase8 RV-2 — SICNU_HAS_CLASSIFY/OBIA on consuming subtarget (P0), SICNU_EMBED_PYTHON on all 11 subtargets (ODR, P1), gate target_sources/ODR guards (P2-1), teaching comment+guarded link (P2-2), verbatim header entries (P2-3)
  78dcc704eb docs(phase8): WP E — dev README gate row, module-map regen (13 domains), repo-layout Modules note + gate-5 evidence
  af54d51d97 docs(planning): phase8 — WP B evidence, RV-B1 orphan rule, D-10 wall scoping
  8e8f63b33d refactor(build): phase8 WP C — split sicnu_geo_rs_shell (245 TU) into 11 OBJECT subtargets, parent AUTOMOC OFF, domain_app_shell + modules.json targets
  100f891c98 docs(planning): phase8 — baseline audit corrections (subagent #1), D-10 pre-existing-full-break, RV-B1 moc orphan rule, WP A/B evidence
  bf9679ae30 refactor(build): phase8 WP B — split sicnu_processing (260 TU) into 10 OBJECT subtargets, parent AUTOMOC OFF (moc orphan rule), domain_processing + modules.json targets
  0ebf0fa513 test(gate): phase8 WP A — check_phase8_processing_shell.py (red on unsplit baseline) + test_phase8_assembly smoke
  bf63488d88 chore(planning): phase8 track scaffolding — GOAL/BASELINE/DECISIONS/PLAN/EVIDENCE + .gitignore whitelist
  ```
- 影响：① Phase 8 之后的新红由本 track 基线全量确定（GOAL 预期内）；② 开放 PR 只剩 #3002，其文件清单（100 个）与本 track 写范围的交集 = **仅 `.gitignore`**（`tests/CMakeLists.txt` 不在 #3002 内；`src/agent/llm_settings_dialog.cpp` 归已合入的 #2993）。#3002 不覆盖本 Mission 任何条目 → 无 tripwire。

## 1. 工作清单（封闭）

| # | 注册名 / 用例 | 类别 | #3016 行号 |
| --- | --- | --- | --- |
| 1 | `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens` | source-pin（源码侧被 #2993 改写） | 行 1 |
| 2 | `test_mixed_swarm_w4_34::expression line edits validate for real while builder stubs stay conservative [w4-34]` | source-pin（needle 过期于 #2908） | 行 2 |
| 3 | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels` | 登记表（唯一违规 `test_local_gate_semantics`） | 行 3 |
| 4 | `test_xui02_theme_scaling_bypass` | 棘轮基线（债务已还清未下调） | 行 4 |
| 5 | `test_local_gate_semantics` | 自测夹具（pass-path exit 1） | 行 5 |
| 6 | `module_registry` | 库拆分登记 —— **归 track 01（`zcode/module-registry-completeness-202612`，已在其 worktree `dec0e3d243` 上）** | 行 6 |
| 7 | `ci_gate_scripts::test_model_lifecycle_without_locked_node_modules_is_not_executed` | 期望过时（门禁已演进） | 行 7（GOAL Mission 表未列，#3016 PR 表实有 7 行） |

外加（GOAL 写范围内、复现触发才修）：`scripts/check_translation_freshness.py` 的 `find_lupdate()` 缺陷（见 §4）。

## 2. 基线全量（Phase 0.5；基点 `dec0e3d243`）

- 有效运行 = **attempt-2[chunk 00–41] ⊕ attempt-3[chunk 42–66]**（注册表一致；attempt-1/2 的无效原因与取证链全文见 EVIDENCE `FAST_SUITE` 节）。核验：meta 名单 vs 日志实名 **13258 条 0 错位**；never-ran = 0；label-leak = 0。（`summary.json` 的 `test_name_coverage`/`ctest_index_coverage` 标志不构成有效性证据，见 EVIDENCE。）
- **TOTAL: 13258 / 13201 passed / 17 failed / 40 skipped / 0 not run**（chunk 墙钟合计 6541.6 s）。
- `summary.json` 失败清单（17 条）与分流：

| # | chunk | 用例（注册名） | 失败断言（摘） | 清单 | 分流 |
| --- | --- | --- | --- | --- | --- |
| 1 | 00 | `test_app_wave5_review2739_pins::wave5 #2725: data doctor export warns on failure and writes via QFile` | `:99 CHECK( text.contains("QFile out( filePath );") )` → false | 新红 | OUT_OF_SCOPE：source-pin 漂移；被钉 `src/app/dialogs/data_doctor_dialog.cpp` 由 `3cd71d0665`（2026-12-28 outputs-phase5 审查修复）改为 QSaveFile |
| 2 | 05 | `test_preflight::Dynamic estimates reflect actual working sets (QUAC / mosaic)` | `:258 REQUIRE( est["basis"].asString() == "dynamic" )` → `"" == "dynamic"` | 新红 | OUT_OF_SCOPE：环境/夹具型（无动态估计来源），`tests/test_preflight.cpp` 最后改于 `5df691737a` |
| 3 | 08 | `test_download_center_restore::re-export never overwrites foreign files…` | `:391 REQUIRE_FALSE( QFileInfo::exists( dir ) )` → `!true` | 新红 | OUT_OF_SCOPE：outputs-phase5 `3cd71d0665` 同 PR 改了产品与测试 |
| 4 | 08 | `test_download_center_restore::cleanup removes only product-marked staging directories` | `:444 REQUIRE_FALSE( QFileInfo::exists( staging ) )` → `!true` | 新红 | 同 #3 |
| 5 | 40 | `D8 drift: derived sidecar fields match live descriptors`（`test_capability_knowledge`） | `:206 REQUIRE( committed["capability"] == derived )` | 新红 | OUT_OF_SCOPE：`data/processing/algorithm_meta/*.json` 与活描述符漂移，`scripts/dev/check_derived_freshness.py` 归属 |
| 6 | 51 | `Exit path: GUI and MCP tails share the shutdown pair`（`test_exit_path_contracts_r4`） | `:80 REQUIRE( countOf( je ) >= 2 )` → `0 >= 2` | 新红 | OUT_OF_SCOPE：source-pin 钉 `src/app/main.cpp` |
| 7 | 58 | `perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]`（`test_buildci_swarm_w2b_18`） | `:38 CHECK( script.contains("report.add(not added and ok_c,") )` → false | 新红 | OUT_OF_SCOPE：source-pin 钉 `scripts/bench/perf_observatory_verify.py`，脚本由 `bfcdd5cb2a`（2026-12-27 EN-31 批）改写 |
| 8 | 60 | `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens` | `:987` needle 缺失 | **清单 #1** | fixed-test（R2，D-4） |
| 9 | 61 | `test_mixed_swarm_w4_34::expression line edits validate for real…` | `:34` needle 缺失 | **清单 #2** | fixed-test（R3，D-5） |
| 10 | 61 | `test_processing_swarm_w4_42::W4-42 geometric transforms expose real conditioning` | `:28` needle 缺失 | 新红 | OUT_OF_SCOPE：source-pin 钉 `src/processing/algorithms/geometric_transform.cpp`，`1bc4588754`（2026-12-27 EN-01-F21）改写了 "lambdaMax / lambdaMin" |
| 11 | 65 | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels` | `:301 CHECK( nonSlowLabels.isEmpty() )` | **清单 #3** | fixed-registration（R1） |
| 12 | 66 | `test_i18n_string_audit` | `GATE FAIL: nonui_zh[src/processing/algorithms/band_tools.cpp]=23 > file cap 20` | 新红 | OUT_OF_SCOPE：`band_tools.cpp` 由 `73b8b3657d`（2026-12-27 EN-01-F10）增至 23 条非 UI 中文串，超文件上限 |
| 13 | 66 | `test_xui02_theme_scaling_bypass` | `stylesheet_font shrank 5 -> 2 — debt repaid!` | **清单 #4** | fixed-test（棘轮基线数据；R4） |
| 14 | 66 | `test_local_gate_semantics` | `BAD pass path exits 0 (got 1)` | **清单 #5** | fixed-fixture（R1，D-6） |
| 15 | 66 | `r23_e_merge_registration_integrity` | `registration lost vs origin/master: target 'test_verify_forwarding_removed' … not at HEAD` | 新红（伪影） | **base-drift 伪影**：套件运行期间 #3002 合入（`2941ef0cf2` **新增** `test_verify_forwarding_removed`；lost = base − head，旧基点 HEAD 缺它即报 lost）→ rebase 后复验 **Passed** → closed-as-passing |
| 16 | 66 | `module_registry` | `library target 'rs_analysis_classification' … is not in any module` | **清单 #6** | deferred-owned-by-01（`zcode/module-registry-completeness-202612`） |
| 17 | 66 | `ci_gate_scripts` | `test_model_lifecycle_without_locked_node_modules_is_not_executed` 期望 `not-executed`，实际 `PASS (included per GOAL 05 WP C)` | **清单 #7** | fixed-test（R5，D-3） |

- **清单覆盖**：#3016 的 7 条在有效基线中**全部复现为红**（attempt-2 漏跑的 xui02 / module_registry / ci_gate_scripts 由 attempt-3 补齐）。
- **新红 10 条**：9 条为其他已合入 PR 的 source-pin / 夹具 / 棘轮漂移（文件均在本 track 写范围之外）→ OUT_OF_SCOPE；1 条（#15）为 base-drift 伪影。
- **基线后事件**：套件结束后 `git fetch` 发现 **#3002 已合入**（`origin/master` = `8251370945`，较基点 873 文件变更；与本 track 写范围重叠仅 `.gitignore`、`tests/CMakeLists.txt`；本 track 清单 7 条的被钉文件逐文件 diff 为空；范围外红的 `main.cpp`/`geometric_transform.cpp`/`test_preflight.cpp` 仅 include 路径调整、未触 needle）→ 按 runbook 第 3 步在修复轮前 rebase，重建后对 17 条做**定向**复验（不再跑全量）。

## 3. 逐条定向复现（Phase 0.6/0.7，套件前完成）

### 3.1 `test_local_gate_semantics`（自测直跑）

命令：`bash tests/test_local_gate_semantics.sh` → **exit 1**，18 passed / 1 failed：

```
BAD  pass path exits 0 (expected eq 0, got exit=1)
ok   pass path: words PASS
ok   failure path exits non-zero (exit=1)
...（其余 16 条 ok）
semantics self-test: 18 passed, 1 failed
```

归因实验（纯沙箱复刻 pass-path：仅门禁副本 + planning 目录，无 git 仓库）：

```
[gate] words: PASS
致命错误：不是 Git 仓库（或者直至挂载点 / 的任何父目录）
[gate] github: FAIL
[gate]   origin/master is unavailable; zero-diff assertion cannot be evaluated (fail-closed, #2975)
[gate] failed steps: github
[gate] exit=1
```

- **根因**：`#2990`（`89161e7377`，2026-12-27）给 github 步加了 fail-closed（`git rev-parse origin/master^{commit}` 失败即 FAIL，注明 #2975）；该提交**晚于**夹具（`becc5873ff`）——夹具沙箱从不创建 git 仓库，words 步之后执行的 github 步必然 fail-closed。`scripts/local-gate.sh` 语义本身正确（fail-closed 是 #2975 的意图）→ **fixed-fixture**：沙箱补 `git init` + 初始 commit + `refs/remotes/origin/master` 指向同一提交。

### 3.2 source-pin #1 — llm settings status colors

- needle（`tests/test_app_swarm_w4_21.cpp:977-990`）：
  ```cpp
  TEST_CASE( "x-ag-01-p3-5: llm settings status colors come from design tokens", "[swarm][x-ag][01-p3-5]" )
  {
      const QByteArray raw = sourceFile( "src/agent/llm_settings_dialog.cpp" );
      // Hardcoded hex status colors bypass the token system (no dark-theme
      // tracking), and the in-progress probe must not re-match translated text.
      REQUIRE( source.find( "#0284c7" ) == std::string::npos );
      REQUIRE( source.find( "#16a34a" ) == std::string::npos );
      REQUIRE( source.find( "#dc2626" ) == std::string::npos );
      REQUIRE( source.find( "#d97706" ) == std::string::npos );
      REQUIRE( source.find( "statusOk( SicnuUi::Tokens::themeIsDark" ) != std::string::npos );
      REQUIRE( source.find( "contains(tr(\"Testing\"))" ) == std::string::npos );
      REQUIRE( source.find( "m_testInFlight" ) != std::string::npos );
  }
  ```
- 提交先后：
  - 测试侧：needle 随 `23f3d7ae9f 2026-12-17 fix(agent): token-driven status colors in llm settings dialog (#2697)` 时期的源码形态钉住。
  - 源码侧：`git log -3 -- src/agent/llm_settings_dialog.cpp` →
    `10d5063ba8 2026-12-27 refactor(modules): Phase 0 decouple upward #include leaks & deduplicate library sources (#2993)`（**晚于测试**）、`23f3d7ae9f 2026-12-17 (#2697)`、`03ad895455 2026-09-27 (i18n tr)`。
- #2993 PR 正文（gh pr view 2993）第 29 行："`llm_settings_dialog.cpp` 改为本地状态色辅助函数（保持 `src/app/design_tokens.h` 原样以兼容 `test_theme_selector_parity`）" —— 明确写明改为本地辅助函数；动机 = 解除 `agent`(L4) → `app_shell`(L5) 的向上 include 泄漏（10 边 → 2 边）。
- **逐值比对（8/8 全同）**：局部 `llmDialogThemeIsDark` = 令牌 `themeIsDark` 逐字拷贝（palette lightness < 128）；`llmStatusRunning` dark 0x4DA3E0 = `Dark::mapSelect`、light 0x0969DA = `statusRunning` light；`llmStatusOk` dark 0x3DCF6A = `Dark::ok`、light 0x1A7F37 = `Light::ok`；`llmStatusError` dark 0xF07167 = `Dark::err`、light 0xC9372C = `Light::err`；`llmStatusWarn` dark 0xE0A458 = `Dark::warn`、light 0x8C5B00 = `Light::warn`。
- **裁决**：**fixed-test** —— 意图被有意变更且 PR 说明写明（Autonomy default 2 第 2 分支）；补回源码会回退 #2993 的解环并加重向上泄漏。needle 更新为新契约：局部辅助函数存在 + 主题跟踪 + 令牌原色保留（见 PLAN.md R2）。

### 3.3 source-pin #2 — expression line edits

- needle（`tests/test_mixed_swarm_w4_34.cpp:87-100`）钉 `src/gui/antigravity_codeeditor_stubs.cpp` 5 个字符串，前 4 个仍在（`:380/:382/:383/:424`），缺失的是第 5 个：
  ```cpp
  // #2826: the frozen constant-false stub disabled the Field Calculator
  // for every input; the guard now pins the REAL-validation contract.
  "parserError() const { return true; }",
  ```
- 提交先后：
  - 测试侧：needle `parserError() const { return true; }` 随文件创建于 `80ee411448 2026-12-09`（`0aa7f5f425 2026-12-24 #2826` 只替换相邻的 `isExpressionValid` 针，该行为上下文——审查 #1 修正）。
  - 源码侧：`632f50d087 2026-12-27 fix(gui): resolve GUI/UI issues #2905-#2912`（**晚于测试**），其中 #2908："implement QgsExpressionBuilderWidget::parserError() in antigravity_codeeditor_stubs.cpp using QgsExpression::hasParserError()"。现状 `:905-911`：
    ```cpp
    bool QgsExpressionBuilderWidget::parserError() const
    {
      ...
      return exp.hasParserError();
    ```
- **裁决**：**fixed-test** —— #2908 有意以真实现替换保守桩（commit message 写明）；needle 更新为钉真实现（`bool QgsExpressionBuilderWidget::parserError() const` + `return exp.hasParserError();`），TEST_CASE 尾段 "while builder stubs stay conservative" 相应改写（保持 gate 正则 `expression line edits validate` 前缀匹配）。

### 3.4 w6b_55 minute-scale labels

- 规则（`tests/test_buildci_swarm_w6b_55.cpp:262`）：扫描 `set_tests_properties(...)` 块，`TIMEOUT ∈ [300,900]` 者必须含 `LABELS SLOW` / `LABELS LONG_RUN`（`platform_tier_` 前缀豁免）。
- 唯一违规：`tests/CMakeLists.txt:21087-21092` —— `add_test(NAME test_local_gate_semantics …)` `TIMEOUT 600` + `LABELS FAST` → **fixed-registration**：改 `LABELS SLOW`。
- 影响：fast suite 以 `-LE "SLOW|LONG_RUN|tier=platform"` 选测试（`run_fast_suite.py:50,152`）→ 改标签后该自测退出 fast suite 人口（与全部 SLOW 测试同等）；其验收改由定向 `ctest -R '^test_local_gate_semantics$'` 承担（Completion gate 1）。

### 3.5 X-UI-02 棘轮

- `python3 -I tools/X-UI-02/check_theme_scaling_bypass.py --baseline tools/X-UI-02/baseline.json` → exit 1：
  ```
  X-UI-02 FAIL — 1 drift(s):
    ✗ src/app/georeferencer/rs_georef_flowchart_widget.cpp: stylesheet_font shrank 5 -> 2 — debt repaid! update tools/X-UI-02/baseline.json in the same commit
  ```
- baseline.json 自注："shrinkage means debt was repaid (UPDATE the baseline in the same commit)" → **fixed-test**（棘轮基线数据）：该文件条目 5 → 2（仅下调方向），复跑 PASS。

### 3.6 ci_gate_scripts

- 红用例：`tests/test_ci_gate_scripts.py::LocalGateAssertions::test_model_lifecycle_without_locked_node_modules_is_not_executed`（`:246-275`）。夹具**创建了** lifecycle 文件 + 假 node（echo `ℹ tests 1`; exit 0），断言 `assertIn("model-runtime-lifecycle: not-executed", ...)`。
- 门禁已演进（#2917 review round `becc5873ff`）：文件存在 → 实跑；exit 0 无 skip marker → `model-runtime-lifecycle: PASS (included per GOAL 05 WP C)`；文件缺失 → `node-lifecycle: not-executed` + note `not-executed: model-runtime-lifecycle (test file not present in this tree)`。
- **裁决**：期望过时（#3016 行 7 同归因）→ **fixed-test**：夹具改为钉"prerequisite 未满足 → skipped 而非失败"这一现行契约（假 node 输出随附 shipped lifecycle 测试的 `# SKIP reason=prerequisite-unmet` marker），断言改 `model-runtime-lifecycle: skipped`；用例名相应改写（unittest 方法名，不影响 ctest 注册名 `ci_gate_scripts`）。
- Write scope 注记：`tests/test_ci_gate_scripts.py` 不在 GOAL 文件清单内，但 `ci_gate_scripts` 是封闭清单第 7 条、WP-D "其余条目逐条处置"的对象——修该文件是清单项处置的必要手段；记 DECISIONS.md D-3。

## 4. 翻译新鲜度（Phase 0.8）

- `python3 scripts/check_translation_freshness.py --repo-root .` → **exit 0，PASS**：
  ```
  lupdate dirs (from CMakeLists sicnu_i18n_update): src/app src/gui src/core src/processing src/analysis src/agent src/agent_ops src/workflow src/experiment_studio src/teaching_admin src/teaching src/operators src/ui src/python
  tracked .ts : 24754 messages
  regenerated : 24754 messages
  FRESHNESS GATE: PASS (unfinished=0<= 0, new messages=0)
  ```
  #3014 记录的红（QgsAbstractContentCache / QgsProjectStoredObjectManagerModel 4 条）在当前基线**不复现**——已由 #2917 WP-C（17 条补译）与后续主干漂移补译清偿 → **closed-as-passing**。
- **`find_lupdate()` 缺陷复现成功**：`LUPDATE=/nonexistent/lupdate python3 -I scripts/check_translation_freshness.py --repo-root .` → 未捕获 `FileNotFoundError` traceback，**exit 1**（契约要求 exit 2）→ 按 GOAL 写范围修复：`find_lupdate()` 补存在性检查，环境错误走 exit 2 路径。

## 5. 构建与资源（Phase 0.4）

- preset 实名 = `linux-dev`（GOAL 文中 `build-dev` 为陈旧名；`CMakePresets.json` 与 AGENTS.md 均为 `linux-dev`）。
- `cmake --preset linux-dev`（worktree 冷配置）→ **exit 0**（/tmp/fsm-configure.log）。
- 全图构建 `cmake --build --preset linux-dev`（-j2 预设上限 + 60s RSS/LOAD 采样，`/tmp/fsm-build.log`、`/tmp/fsm-build-monitor.log`）→ **exit 0，12185/12185**（`/tmp/fsm-build.log`；60s 采样 105 样本，RSS 峰 21%，load 峰 4.12）。
- 开工时点：load 1.53/16 核、RSS 17%（64 GB）—— 未触发降速阈值。
