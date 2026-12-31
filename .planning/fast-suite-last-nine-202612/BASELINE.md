# BASELINE — fast-suite-last-nine-202612

捕获时间：2026-12-29（Phase 0，全部分析基于 `origin/master` = `08653f39d8`）

## 0. 基点前移（相对 GOAL 文本的关键事实变化）

GOAL 写作时的基点 `8ef6a2daab` 已不再是 origin/master。**#3019 已合入**：

```
$ git fetch origin --prune
$ git rev-parse origin/master
08653f39d803257be6532d899e4bdb99562511ed
$ git log --oneline 8ef6a2daa..origin/master
08653f39d8 Merge pull request #3019 from WindWang2/zcode/foundation-fast-suite-last-mile-202612
8da56f680d docs: R8–R10 — final fast suite (13259/13207/12/40, verified), second rebase to 8ef6a2daab, module_registry closed by #3018, local-gate --fast exit 0, PR body
6436eea7d2 docs: Phase 7 — review log (3 reviews, P0/P1 = 0), ledger status column for out-of-scope reds (D-13), forensic precision fixes from review #1
ca674b465e test: Phase 7 — close adversarial-review gaps in the new pins (P2×2) and harden fixtures (P3)
55bb8446fb docs(ledger): GOAL 02 residuals — 8-row disposition table (open=0) + out-of-scope registry; D-9..D-12; EVIDENCE R0–R6
b1cfc489c4 test(gate): R5 — ci_gate_scripts lifecycle expectation follows the gate's skip-vs-fail contract (#2917 review round)
3608a5bb75 fix(gate): R4 — X-UI-02 ratchet follows repaid debt (5 -> 2); find_lupdate() maps a dangling $LUPDATE to its exit-2 environment error
ddddedb08f test(gui): R3 — pin the real QgsExpressionBuilderWidget::parserError() (#2908) instead of the retired constant-true stub
b8c4765a23 test(agent): R2 — pin llm settings status colors as a two-sided token sync (#2993 moved the lookup into file-local helpers)
8c6e0b6bc1 test(gate): R1 — local-gate self-test sandbox gets a git repo (github step fail-closes since #2990); register as LABELS SLOW (TIMEOUT 600 is minute-scale, w6b_55 rule)
d2da6a2a3e docs(planning): baseline fast suite (attempt-2⊕3, 13258/17 failed) — forensics, triage, out-of-scope attribution
80b3e249d3 chore(planning): fast-suite-last-mile track scaffolding — GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE + .gitignore whitelist
```

后果：
- 本 track 分支直接基于 `08653f39d8`（worktree 已建，`git worktree add ../exp-rs-fast-suite-last-nine-202612 -b zcode/fast-suite-last-nine-202612 origin/master` → HEAD `08653f39d8`）。
- #3019 的 16 个文件不再受开放 PR 保护（已入 master）；`docs/development/master-residuals.md` 追加许可生效。
- 本地 `master` 分支停在 `8de0c23f44`（落后）——所有历史查询显式使用 `origin/master`（已在 Phase 0 中执行，教训记录于 DECISIONS D-2）。

## 1. OWNED_BY_OPEN_PR 表

```
$ gh auth status   → Logged in to github.com account WindWang2 (keyring)
$ gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName
[]
```

**开放 PR 数 = 0**。表为空，无文件级避让义务。（GOAL 预期的 #3019 已合入；Phase 0 第 3 步的"≥50% 覆盖即停止"条款无对象。）

## 2. 九条的定向基线（注册名定位与静态归因；运行数字见 §7）

构建树：worktree 内 `.build/linux-dev`（`cmake --preset linux-dev` exit 0；`cmake --build --preset linux-dev` 后台运行中）。

| # | 片段 | 测试文件（origin/master 定位） | 注册形态 | Phase 0 静态归因 |
| --- | --- | --- | --- | --- |
| 1 | `wave5 #2725: data doctor` | `tests/test_app_wave5_review2739_pins.cpp:87` | Catch2 发现（`test_app_wave5_review2739_pins::` 前缀） | needle `QFile out( filePath );` 已被 `13300e82aa`（PR #3011，UI3-01-F05/F06/F07）改为 `QSaveFile out( filePath );`（现 `src/app/dialogs/data_doctor_dialog.cpp:403`）。**更正（审查 1-1）**：Phase 0 初记为 `3cd71d0665`（#3013），`git log -S'QSaveFile out( filePath );' origin/master -- src/app/dialogs/data_doctor_dialog.cpp` 只命中 `13300e82aa`；`3cd71d0665` 及其父提交均无该行 |
| 2 | `Dynamic estimates reflect actual working` | `tests/test_preflight.cpp:234` | `test_preflight::` 前缀 | QUAC 分支断言 `basis=="dynamic"`，而 `6cfb85b94f`（PR #3007，EN-10-F16）把 QUAC 估计改为 256-tile 流式工作集且无 `basis` 字段；DOS 512 KiB 断言同因失效 |
| 3a | `re-export never overwrites foreign` | `tests/test_download_center_restore.cpp:343` | `test_download_center_restore::` 前缀 | 静态初判归给 `3cd71d0665`，**被运行时证据推翻**：真实根因是 `260ca76b40`（#3013 WP C）的 `QFileInfo::dir()` 父目录语义错用，见 §3.5 与 DECISIONS D-9 |
| 3b | `cleanup removes only product-marked` | `tests/test_download_center_restore.cpp:415` | 同上 | 同 3a：同一根因（`exportDirectoryIsFullyOurs` 把 manifest 判为外来文件，带 manifest 的 staging 目录被拒删） |
| 4 | `^D8 drift: derived sidecar` | `tests/test_capability_knowledge.cpp:190` | `test_capability_knowledge::` 前缀 | 派生 capability 块与 committed sidecar 漂移；INFO 提示再生成命令 `capability_knowledge_tool gen-meta` |
| 5 | `^Exit path: GUI and MCP tails` | `tests/test_exit_path_contracts_r4.cpp:54` | `test_exit_path_contracts_r4::` 前缀 | needle `sicnu::jobs::JobEngine::instance().shutdown();` 计数 0：`0cac8a4abe`+`08c346f23c`（PR #3011，X-UI-07-F03）把两个 exit tail 的 JobEngine shutdown 改为 `if ( ...shutdown() > 0 )` fail-closed 形态 |
| 6 | `^perf observatory verify: O6` | `tests/test_buildci_swarm_w2b_18.cpp:26` | `test_buildci_swarm_w2b_18::` 前缀 | needle `report.add(not added and ok_c,` 失配：`bfcdd5cb2a`（PR #3012，EN-31-F09）把 O6 判定改为 `not added and not mutated and ok_c`（内容摘要 + in-place 变异） |
| 7 | `W4-42 geometric transforms` | `tests/test_processing_swarm_w4_42.cpp:61` | `test_processing_swarm_w4_42::` 前缀 | needle `{ "centered source second moments", "lambdaMax / lambdaMin" }` 失配：`1bc4588754`（PR #3005，EN-01-F02）把相似变换条件数从源二阶矩特征比改为中性 1 |
| 8 | `^test_i18n_string_audit$` | `tests/CMakeLists.txt:20322`（直接 `add_test`） | 直接注册名有效 | `nonui_zh[src/processing/algorithms/band_tools.cpp]=23 > file cap 20`；`73b8b3657d`（PR #3005）新增 3 条中文字面量（:256/:271/:284） |
| 9 | `_ocr_p1_2818` | `tests/test_obia_main_window.cpp:576` | `test_obia_main_window::` 前缀 | 偶发；#3019 记录隔离 3/3、整二进制 11/11、基线通过。运行取证见 §4 |

## 3. 源码钉住四条的裁决材料

### 条 1 — data_doctor_dialog.cpp：`QFile out(` → `QSaveFile out(`

- **测试 needle（`tests/test_app_wave5_review2739_pins.cpp:87-102`）**：
  ```cpp
  TEST_CASE( "wave5 #2725: data doctor export warns on failure and writes via QFile",
             "[app][wave5][contract]" )
  {
    const QString text = readSource( QStringLiteral( "src/app/dialogs/data_doctor_dialog.cpp" ) );
    REQUIRE_FALSE( text.isEmpty() );
    // Export handlers check the writer result and warn; the writer is QFile
    // (QString path — ofstream(toStdString()) drops non-ASCII paths through
    // the narrow ANSI code page).
    CHECK( text.contains( QStringLiteral( "Failed to write the report." ) ) );
    CHECK( text.contains( QStringLiteral( "!exportReport( file, QStringLiteral( \"json\" ) )" ) ) );
    CHECK( text.contains( QStringLiteral( "!exportReport( file, QStringLiteral( \"html\" ) )" ) ) );
    CHECK( text.contains( QStringLiteral( "QFile out( filePath );" ) ) );
    CHECK_FALSE( text.contains( QStringLiteral( "std::ofstream out( filePath.toStdString()" ) ) );
  }
  ```
- **被钉源码现状（origin/master `src/app/dialogs/data_doctor_dialog.cpp:393-423`）**：`exportReport` 现以 `QSaveFile out( filePath );` 打开，失败路径 `out.cancelWriting(); return false;`，成功 `return out.commit();`；注释明确：
  ```
  // QSaveFile stages the bytes and commits with a rename (X-EN-04 idiom): a
  // write/flush failure (disk full, quota, device error) must not leave a
  // torn report where a complete previous one existed.
  ```
  其余 needle（`Failed to write the report.`、两个 `!exportReport( file, QStringLiteral( "…" ) )`、`std::ofstream` 的 CHECK_FALSE）在当前源码中仍然成立。
- **改动提交**：`13300e82aa`（2026-12-27，"fix(dialogs): UI3-01-F05,F06,F07 — QSaveFile staged commit for report/metrics/batch exports"，PR **#3011** `zcode/swarm-fix-app-202612-w1`）——`git show --stat`：`data_doctor_dialog.cpp`、`runtime_observability_dialog.cpp`、`stac_browser_dialog.cpp` 三文件 +40/−10；对本文件的 hunk 恰为 `QFile out( filePath );` → `QSaveFile out( filePath );` + 两处 `cancelWriting()` + `return out.commit();`。QSaveFile 契约在 X-EN-04 注释中自明（原子 staged-write + commit-rename，替换"写一半撕毁旧报告"的风险）。**更正（审查 1-1）**：本条初记为 `3cd71d0665`（#3013 outputs-phase5 审查修复，该提交同样触及本文件但不含此改动，沿用自 GOAL/#3019 的归因）；以 `git log -S'QSaveFile out( filePath );' origin/master -- src/app/dialogs/data_doctor_dialog.cpp` 的唯一命中为准。
- **裁决（定稿）**：`fixed-test`——改动有意（原子写交付契约），needle 更新为 `QSaveFile out( filePath );` 并可加 `cancelWriting`/`commit` 断言收紧 oracle；测试名中的 "QFile" 同步改 "QSaveFile"（注册片段 `wave5 #2725: data doctor` 不变）。
- **测试文件在基点上的最后改动**：`git log -1 --format='%h %ad %s' --date=short origin/master -- tests/test_app_wave5_review2739_pins.cpp` → `ff9fbe6523 2026-12-27 fix(tests): X-TE-01-F02 — wave5 #2723 cancel pin binds the real counters and dispatch`

### 条 5 — src/app/main.cpp：shutdown pair 的 fail-closed 形态

- **测试 needle（`tests/test_exit_path_contracts_r4.cpp:54-81`）**：读 `SICNU_SOURCE_DIR "/src/app/main.cpp"` 全文，统计子串出现次数：`REQUIRE( countOf( tc ) >= 2 )`（tc = `sicnu::TaskCenter::instance().shutdown();`）与 `REQUIRE( countOf( je ) >= 2 )`（je = `sicnu::jobs::JobEngine::instance().shutdown();`）。注释："Both interactive exit tails (GUI and MCP) must run the same pair; the drift gate trips if a future mode tail drops either call."
- **被钉源码现状（origin/master src/app/main.cpp）**：
  - MCP tail（:591, :595）：`sicnu::TaskCenter::instance().shutdown();` 照旧；JobEngine 变为 `if ( sicnu::jobs::JobEngine::instance().shutdown() > 0 ) { std::fputs( "MCP shutdown refused: …", stderr ); std::_Exit( EXIT_FAILURE ); }`
  - GUI tail（:1087, :1092）：同型（"GUI shutdown refused: JobEngine workers stuck at teardown"）
  - 故 `countOf(je)==0`（旧字面量带 `);` 结尾不再出现），`countOf(tc)==2` 仍成立。
- **改动提交**：`0cac8a4abe`（GUI 链）与 `08c346f23c`（MCP 链，"fix(app): X-UI-07-F03 — same stuck-worker fail-closed in the MCP exit chain"），PR **#3011**（swarm-fix-app-202612-w1）。新契约（提交正文/注释自明）：`shutdown()` 返回卡死 worker 数；两个交互退出 tail 必须在 TaskCenter shutdown 后检查 `JobEngine::shutdown() > 0` 并 fail-closed `_Exit(EXIT_FAILURE)`——#177 形态的 teardown UAF 防线。
- **裁决（定稿）**：`fixed-test`——je needle 更新为 `sicnu::jobs::JobEngine::instance().shutdown() > 0`（count >= 2 保持不变 = 两 tail 仍成对；新形态下若未来 tail 丢弃该调用，计数回落 1，gate 仍触发，oracle 强度不减）。
- **测试文件在基点上的最后改动**：`82e6254aaa 2026-12-12 test(sweep): close final W6 test-oracle clusters (250 findings)`

### 条 6 — scripts/bench/perf_observatory_verify.py：O6 判定强化

- **测试 needle（`tests/test_buildci_swarm_w2b_18.cpp:26-41`）**：
  - `before = git_status(TRACK_PATHS)`（下标）须早于 `ok_a, log_a = run_ctest(build, run_a, args.jobs)`（下标），`CHECK( baseline < firstRun )`
  - `CHECK( script.contains( "ok_c, log_c = run_ctest(build, os.path.join(workdir, \"run-c\"), args.jobs)" ) )`
  - `CHECK( script.contains( "report.add(not added and ok_c," ) )` ← **失配点**
  - `CHECK_FALSE( "pollution = git_status(TRACK_PATHS)" )`、`CHECK_FALSE( "status-before.txt" )` —— 现脚本仍满足
- **被钉源码现状（origin/master scripts/bench/perf_observatory_verify.py:318-392）**：
  - `:318 before = git_status(TRACK_PATHS)`、`:321 ok_a, log_a = run_ctest(build, run_a, args.jobs)`（顺序契约成立）
  - `:384 ok_c, log_c = run_ctest(build, os.path.join(workdir, "run-c"), args.jobs)` 成立
  - `:392 report.add(not added and not mutated and ok_c,` ← **新增 `not mutated`**
  - `run_pollution(before, after)` 返回 `(added, mutated)`；`git_status` 现返回 `(lines, digests)`（sha256 内容摘要）
- **改动提交**：`bfcdd5cb2a`（2026-12-27，"fix(scripts): EN-31-F14, X-IO-01-F08, EN-31-F10/F09/F11 — script robustness batch"，Refs #2854），PR **#3012**（swarm-fix-scripts-build-202612-w1）。新契约（提交正文）："`perf_observatory_verify.py (EN-31-F09): O6 compared porcelain LINES, so a run rewriting the content of an already-dirty path stayed invisible; snapshots now carry content digests and run_pollution() reports in-place mutations too.`"
- **裁决（定稿）**：`fixed-test`——needle 更新为 `report.add(not added and not mutated and ok_c,`（oracle 收紧：新判定条件更严）；顺序契约与两条 CHECK_FALSE 不动。
- **测试文件在基点上的最后改动**：`49ef26440e 2026-12-08 fix(build): dispose clusters W2b-07..33 (40 findings)`

### 条 7 — src/processing/algorithms/geometric_transform.cpp：条件数契约改写

- **测试 needle（`tests/test_processing_swarm_w4_42.cpp:61-65`）**：
  ```cpp
  requireSourceContract( "src/processing/algorithms/geometric_transform.cpp",
    { "centered source second moments", "lambdaMax / lambdaMin" } );
  ```
- **被钉源码现状（origin/master :212-215 附近）**：
  ```
  // conditioning is governed by point degeneracy — a collapsed source is
  // refused as !success at the t <= 1e-300 guard. The old eigen-ratio of
  ```
  旧字符串（"centered source second moments"、"lambdaMax / lambdaMin"）已不存在。
- **改动提交**：`1bc4588754`（2026-12-27，"fix(processing): EN-01-F21,EN-01-F02 — transform find guard + similarity conditioning"），PR **#3005**（swarm-fix-processing-202612-w1）；`git show --stat`：`geometric_transform.cpp | 34 +++---`、`tests/test_geometric_transform.cpp | 27 +++`。新契约（提交正文原文）："`EN-01-F02: solveRigidOrSimilarity reported the source second-moment eigen-ratio as its condition number, so the model-selection gate (conditionNumber > 1e14) rejected Rigid/Similarity for collinear road/coastline transects — the exact layouts those models fit exactly… Well-posed sources now report a neutral 1; anisotropy remains measured by the affine-ladder rungs' own solves`"
- **裁决（定稿）**：`fixed-test`——旧 needle 钉的是**已被 #3005 判定错误并修掉的旧实现**（特征比冒充条件数）。新 needle 换成新契约的两枚实现字符串（`result.conditionNumber = 1.0;` 与 affine rung 的 `result.conditionNumber = std::max(kappa, kappaY);`），同文件、两枚，未放宽为"文件存在"。
- **测试文件在基点上的最后改动**：`0ea2d21528 2026-12-27 refactor(architecture): make operators -> processing one-way and gate include direction`

## 4. 偶发条（9）取证

- 测试：`tests/test_obia_main_window.cpp:576` `ObiaMainWindow: busy admission covers an in-flight rehydration (_ocr_p1_2818)`，tag `[obia][ui][ocr_p1_2818]`。
- 共享状态清单（定稿；消除方式见 DECISIONS D-8 / D-12，验证见 EVIDENCE §6）：
  - `sicnu::TaskCenter::instance()` / `sicnu::jobs::JobEngine::instance()` 全局单例：用例开头 `shutdownForTests()` + `engine.clearExecutors()`，注册 mock executor，`qScopeGuard` 恢复（:594-601）——同二进制内前后用例共享
  - `errorModalCount()` / `expectConfirmNo()`：文件级静态（:587-588 显式重置）
  - `QTemporaryDir tmp`：用例私有 ✓
  - `QSettings` / `QStandardPaths`：`rs_obia_main_window.cpp` 内零引用——不是共享来源
  - `modalTimer` 事件泵（15ms QTimer → handleModalDialogs）：用例私有栈对象
  - `RsObiaMainWindow window`：栈对象；真正跨用例共享的是它派发到的 **`QtConcurrent` 全局线程池**
- #3019 先前取证：隔离 3/3 Passed、整二进制 11/11 Passed、基线（全量）通过；其台账记录的失败断言为 `CHECK( startSegmentationTask(opts) == -1 )` → `1 == -1`（`Segmentation output is unreadable`）——即 worker 已完成、admission 不再被拒。
- 归因：全局线程池的调度时序依赖。Phase 0 的隔离 ×5 / 整二进制 ×3 均通过（与"偶发"一致：定向运行中不出现，只在全量负载下出现），故处置以**消除时序依赖**为目标而非复现。

## 5. 基础设施三条现状

### I1 — PRE_TEST 发现写共享 `_tests.cmake` 无锁

- 生成点 1：`.build/linux-dev/_deps/catch2-src/extras/Catch.cmake:193` `set(ctest_tests_file "${ctest_file_base}_tests.cmake")`；`:206` BYPRODUCTS；`:224` `-D "CTEST_FILE=${ctest_tests_file}"`；`:230-231` configure 期写入 include 片段 `if(EXISTS …) include("${ctest_tests_file}")`。
- 写盘点 2：`extras/CatchAddTests.cmake:189` `file(WRITE "${_CTEST_FILE}" "${script}")`（PRE_TEST 下由 ctest 伪测试在**每次 ctest 运行时**执行 `-P "${_CATCH_DISCOVER_TESTS_SCRIPT}"` 重新生成）。
- 追加点 3：`cmake/SicnuCatchAddTests.cmake` 末段 birth-stamp `file(APPEND "${_ctest_file}" …)`（SICNU_TEST_ENV_MODS_AT_BIRTH，#2361）。
- 竞态面：两个 ctest 并发 → 两个 `-P` 脚本进程同时 `file(WRITE)` 同一 `_tests.cmake`（写-写撕写）；读者 ctest include 半写文件（写-读撕读）。`DISCOVERY_MODE PRE_TEST` 登记于 `tests/CMakeLists.txt:189/18923/19074`。
- 修复方向（GOAL 默认）：wrapper 的生成段外层 `file(LOCK)`（带超时；fcntl 型 OS 锁，进程死亡自动释放，残留锁文件无害）+ 落盘改"写临时文件后改名"。

### I2 — `data/spectral/tools/__pycache__/` 源码树污染

- 取证：`git status --porcelain --ignored -- data/spectral/tools/` 无输出；`ls -d data/spectral/tools/__pycache__` 两树均不存在（当前无残留）。
- 注入点：`cmake/SicnuTestEnv.cmake` `set(_mods …)`（:185-189 起）→ `SICNU_TEST_ENV_MODS` + birth-stamp fragment 自动携带。修复：追加 `"PYTHONDONTWRITEBYTECODE=set:1"`。
- 写入者定位：构建后对 `data/spectral/tools` 脚本的调用方逐条定向运行并检查目录（`git grep -ln "spectral/tools"` 的测试侧）。

### I3 — `test_faultlab_params_r8` 发现无名

- 登记：`tests/CMakeLists.txt:14378-14386`：`add_executable(test_faultlab_params_r8 …)`（链接 `Catch2::Catch2WithMain` + `sicnu_faultlab`）→ `sicnu_discover_tests(test_faultlab_params_r8)` —— **无 `TEST_PREFIX`**。
- 对比：house 惯例是 `sicnu_discover_tests(${NAME} TEST_PREFIX "${NAME}::")`（`tests/CMakeLists.txt:272/321/345` 等）。无前缀 → 发现的用例名是裸 Catch2 名（无二进制名前缀）→ `ctest -N -R test_faultlab_params_r8` 匹配 0（也不匹配 `test_faultlab_params_r8::`）。
- 二进制本身：5 个 `TEST_CASE`、无自定义 `main`（`Catch2WithMain` 提供）。
- 修复方向（Phase 0 定位）：登记行补 `TEST_PREFIX "test_faultlab_params_r8::"`（`fixed-registration`），使 `ctest -N -R 'test_faultlab_params_r8::'` 匹配 ≥ 5。构建后先跑 `ctest -N -R test_faultlab_params_r8` 实测匹配数确认。

## 6. Case 8（棘轮）补充材料

- 门禁命令：`python3 scripts/audit_i18n_strings.py --files tests/fixtures/i18n_audit_files.txt --gate tests/fixtures/i18n_string_baseline.json` → `GATE FAIL: nonui_zh[src/processing/algorithms/band_tools.cpp]=23 > file cap 20`（该输出在 main checkout 采集；worktree 同码同结果）。
- 基线结构：`ceilings = {nonui_zh: 1059}`（全局）、`allow = {… "src/processing/algorithms/band_tools.cpp": 20 …}`（文件级 nonui_zh 上限，R6 WP-H #1392 机制：burn-down 降上限 / 合法新增需显式抬升）、`floors = {tr_wrapped_en: 2295}`、`phase0_totals = {tr_zh_source: 292, hard_zh: 15, hard_en: 9, …}`、`must_be_zero` 检查 = 超过 phase0 即 fail。
- 当前总量（无 --gate 运行）：`tr_wrapped_en=2972 tr_zh_source=0 hard_zh=0 hard_en=0 fmt_concat=0 nonui_zh=1037 log_zh=0 comment_zh=113` —— **tr_zh_source 余量 = 292−0**。
- 计数规则（`classify_file`）：语句命中 USER_VISIBLE_RE/LOG_RE 之外且无 tr 包装 → 中文字面量计 `nonui_zh`；有 tr 包装 → 计 `tr_zh_source`（全局受 phase0 封顶）。`TR_WRAPPER_RE` 匹配 `tr|QObject::tr|QCoreApplication::translate|…(` 后直接跟 `"`。
- 多出的 3 条（`73b8b3657d`，PR #3005，NoData 印章契约修复）：
  - `band_tools.cpp:256 无法写入输出 NoData 声明。`
  - `band_tools.cpp:271 无法写入输出波段元数据 %1。`
  - `band_tools.cpp:284 无法写入输出数据集元数据 %1。`
- 文件语境：band_tools.cpp 是 `src/processing/algorithms/` 唯一含中文字面量的文件（其余全 0）；现有 20 条全部经 `fail( QString *errorMessage, const QString & )` 助手出参上抛（errorMessage 面向用户呈现）。
- 处置方向（R3 定稿）：3 条新字符串 `QObject::tr(...)` 包装 → 文件 nonui_zh 23→20（≤ cap ✓，上限不动）；全局 tr_zh_source 0→3（≤ phase0 292 ✓）。需复核 `check_translation_freshness.py` 对新增 tr 串与 .ts 覆盖的要求。

## 7. 基线命令与构建状态

- `cmake --preset linux-dev`（worktree）→ exit 0
- 定向构建 9 target（DECISIONS D-7）→ exit 0（3562 ninja 边，含 qgis_core/processing/app 依赖闭包）
- 定向基线运行数字（2026-12-30 捕获，全文 `.planning/fast-suite-last-nine-202612/baseline_run.log`）：

| # | `ctest -N -R` 匹配数 | 运行结果 | 失败断言原文 |
| --- | --- | --- | --- |
| 1 | 1（Test #3） | Failed 0.01s | `tests/test_app_wave5_review2739_pins.cpp:99 CHECK( text.contains( "QFile out( filePath );" ) )` |
| 2 | 1（Test #148） | Failed 0.32s | `tests/test_preflight.cpp:258 REQUIRE( est["basis"].asString() == "dynamic" )` |
| 3a | 1（Test #208） | Failed 0.38s | `tests/test_download_center_restore.cpp:391 REQUIRE_FALSE( QFileInfo::exists( dir ) )` → `!true` |
| 3b | 1（Test #209） | Failed | `tests/test_download_center_restore.cpp:444 REQUIRE_FALSE( QFileInfo::exists( staging ) )` → `!true` |
| 4 | 1 | Failed | `tests/test_capability_knowledge.cpp:206 REQUIRE( committed[ "capability" ] == derived )` |
| 5 | 1（Test #1202） | Failed 0.24s | （countOf(je)==0 → REQUIRE 失败） |
| 6 | 1（Test #1514） | Failed 0.01s | （needle `report.add(not added and ok_c,` 缺失） |
| 7 | 1（Test #1602） | Failed 0.02s | （两 needle 缺失） |
| 8 | 1（Test #1778） | Failed 0.76s | `GATE FAIL: nonui_zh[src/processing/algorithms/band_tools.cpp]=23 > file cap 20` |
| 9 | 1（Test #579） | **Passed 1.66s** | —（偶发；与 #3019 记录一致） |
| I3 | `ctest -N -R test_faultlab_params_r8` = 1（`test_faultlab_params_r8_NOT_BUILT` 占位）；`-R 'test_faultlab_params_r8::'` = **0** | — | 二进制不在定向构建清单 → NOT_BUILT；R5 补建后复测 |

- 注册表总条目（构建部分二进制后）= 1833
- 资源：load 峰 ~11.6（16 核阈值 24，未触发 -j1）；同树单 ctest 纪律生效

## 3.5 产品源候选集合（写范围条款登记）

| 文件 | 现象 | 根因 | 修改 |
| --- | --- | --- | --- |
| `src/agent/widgets/download_center_widget.cpp` | 条 3 两用例红：`REQUIRE_FALSE( QFileInfo::exists(…) )` → `!true`（:391/:444） | `260ca76b40`（PR #3013 WP C）`exportDirectoryIsFullyOurs` 用 `QFileInfo::dir()`（=父目录）算 manifest 相对路径 → manifest 被判"file outside the manifest: delivered/manifest.json"→ 完全自有目录永不 replace-in-place/清理；其回归测试因 D-16 从未运行 | `info.dir()` → `QDir( dir )`（一行 + 注释）；DECISIONS D-9；验证 176 assertions 全绿 |

| `src/processing/algorithms/band_tools.cpp` | 条 8：`test_i18n_string_audit` 红——`nonui_zh[band_tools.cpp]=23 > file cap 20`（`73b8b3657d`，PR #3005 新增 3 条中文 `errorMessage` 字面量，:256/:271/:284） | 棘轮的文件上限被新字面量突破；上限不得提高（gate 7），`tr()` 包装需改动写范围外的 `.ts` 且 freshness 检查会对新 `tr()` 报未翻译 | 三条消息英文化（D-4）：`Failed to write the output NoData declaration.` / `Failed to write the output band metadata %1.` / `Failed to write the output dataset metadata %1.`；audit `GATE PASS`（1037→1034，文件 20/20）；后续事项见 EVIDENCE §9 |

（集合外文件不改。）
