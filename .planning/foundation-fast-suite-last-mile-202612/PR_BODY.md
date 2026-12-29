# PR BODY — foundation-fast-suite-last-mile-202612

## 概述

全量快速套件最后一段（封闭清单 = #3016 收尾剩余 7 条）：本地门禁自测的夹具与登记、两条 source-pin 裁决、棘轮基线下调、门禁脚本演进后的期望对齐，以及 GOAL 写范围内复现触发的 `find_lupdate()` 环境错误契约修复。

**未使用 CI，验收全部来自本地命令**（`.planning/foundation-fast-suite-last-mile-202612/EVIDENCE.md`；每条结论对应命令 + 退出码，未执行项显式标注）。基点 `origin/master` = `8ef6a2daab`（两次 rebase：#3002、#3017+#3018 均在 track 期间合入）。

### 处置表（封闭清单 7 条 + 1 条随附）

| # | 用例 | 处置 | 状态 | 复验（rebase 后基点，`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R … -j1`） |
| --- | --- | --- | --- | --- |
| 1 | `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens` | **fixed-test**（D-4）：#2993 有意改为文件局部状态色辅助函数（解 agent L4 → app_shell L5 向上 include），与 `design_tokens.h` 逐值一致 8/8。needle 更新为**双文件同步钉**：每个辅助函数的完整暗/亮三元组 + 每个状态令牌在 `design_tokens.h` 中**带名字的行**。对抗审查后加固（审查 #2 P2×2），突变测试证明：极性对调 → FAIL；仅改 `Dark::ok`（与 `accentHover` 共享 RGB）→ FAIL 且点名；对照改 `accentHover` → PASS 无误报 | fixed-test | 2/2（与 #2 合跑）；整二进制 120/120 |
| 2 | `test_mixed_swarm_w4_34::expression line edits validate for real and the builder parserError reports for real [w4-34]` | **fixed-test**（D-5）：#2908 有意以 `QgsExpression::hasParserError()` 真实现替换常真保守桩（晚于 needle 18 天）。needle 改钉数据源行 + 定义行 + 判定行；突变：回退常真桩 → FAIL（7/8） | fixed-test | 同上 |
| 3 | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels` | **fixed-registration**：`tests/CMakeLists.txt` 该自测（TIMEOUT 600）`LABELS FAST` → `LABELS SLOW`；fast suite 以 `-LE SLOW\|LONG_RUN\|tier=platform` 选取，自测随之退出 fast 人口、由定向 gate 承担 | fixed-registration | `-R '^test_buildci_swarm_w6b_55::'` → 10/10 |
| 4 | `test_xui02_theme_scaling_bypass` | **fixed-test**（棘轮基线数据）：`rs_georef_flowchart_widget.cpp.stylesheet_font` 5 → 2（仅下调；债务由主干 `8e6efac529` 还清；独立重数 = 2） | fixed-test | 1/1；checker `PASS — 27 pinned, zero drift` |
| 5 | `test_local_gate_semantics` | **fixed-fixture**（D-6）：#2990 起 github 步 fail-closed（`origin/master` 不可解析即 FAIL），夹具沙箱非 git 仓库 → 必红。沙箱补 `git init` + 基线提交 + `refs/remotes/origin/master`（hooksPath / gpgsign 隔离）；§1 增 `github: PASS` 显式断言。**`scripts/local-gate.sh` 零触碰**（blob 相同），fail-closed 未弱化 | fixed-fixture | 直跑 **20 passed / 0 failed**（原 18/19）；`-R '^test_local_gate_semantics$'` → 1/1 |
| 6 | `module_registry` | **closed-as-passing**：原 `deferred-owned-by-module-registry-completeness-202612`（track 01 = #3018），该 PR 于本 track 收尾期间合入；本 PR 零触碰 `cmake/modules.json` | closed-as-passing | rebase 到 `8ef6a2daab` 后 1/1 Passed |
| 7 | `ci_gate_scripts` | **fixed-test**（D-3）：#2917 review round 起门禁对**存在的** lifecycle 文件实跑；prerequisite 未满足由测试自身 `# SKIP reason=prerequisite-unmet` 标记报告为 `skipped`。夹具假 node 改发 marker；断言钉 `skipped` 并拒绝现行两种 not-executed / FAIL 措辞 | fixed-test | `-R '^ci_gate_scripts$'` → 1/1；`unittest` → Ran 13, OK |
| 8 | `check_translation_freshness.py` `find_lupdate()`（随附；#2917 记录的 P3，GOAL 写范围"复现即修"） | **fixed-source**：dangling `$LUPDATE` 原以未捕获 `FileNotFoundError` 退出 exit 1，违背其自身"环境错误 = exit 2"契约 → 补存在性检查（裸名 PATH 可解析者仍受理） | fixed-source | dangling → **exit 2** 无 traceback；有效 env → 0 PASS；未设 → 0 PASS；`--selftest` PASS |

**open = 0**（6 条 fixed + 1 条 closed-as-passing）。台账：`docs/development/master-residuals.md` GOAL 02 节。

### Completion gate 字面命令的两处空匹配（D-11，请 reviewer 知悉）

GOAL gate 1/2 的字面正则 `ctest -R '^test_buildci_swarm_w6b_55$'` 与 `ctest -R '^test_theme_selector_parity$'` 均为 **"No tests were found!!!" + exit 0（假绿）**——这两个二进制按 Catch2 TEST_CASE 名注册（`test_buildci_swarm_w6b_55::<case>`、`test_theme_selector_parity::Theme: …`）。本 PR 全部结论以真实注册名验证（`-R '^test_buildci_swarm_w6b_55::'` 10/10；`-R 'theme_selector_parity'` 4/4），并先以 `ctest -N` 确认匹配数 > 0。

### 门禁层可见的一处语义变化（有意，GOAL 预授权）

dangling `$LUPDATE` 下，`local-gate.sh` 的 translations 步由 **FAIL（exit 1，traceback）** 变为 **`translations: not-executed`**（非严格 exit 0 / `--strict` exit 1）——这是 checker 文档契约（环境错误 = exit 2 → not-executed）的正确落地（Autonomy default 2）。`scripts/local-gate.sh:277` 的注释仍写 "no existence check"（注释级；该文件本 PR 零触碰，范围外）。

### 基线与收尾全量

- **基线**（`dec0e3d243`）：**13258 / 13201 passed / 17 failed / 40 skipped / 0 not run**。有效运行 = attempt-2[chunk 00–41] ⊕ attempt-3[chunk 42–66]（attempt-1 被拒、attempt-2 部分无效——均为本 track 自致的并发 ctest 写竞态，取证链见 EVIDENCE `FAST_SUITE`，三份只读审查之一的 #1 独立复算全部承重数字一致）。
- **收尾**（`8251370945` + 本 PR）：**13259 / 13207 passed / 12 failed / 40 skipped / 0 not run**（85.8 min，独占运行）。采信前核验：meta 名单 vs 日志实名 **13259 条 0 错位 / 0 缺失**；never-ran = 0；label-leak = 0。收尾全量期间 master 再次前进（#3017、#3018 合入）→ 随后 rebase 到 `8ef6a2daab` 并**定向**复验（不第三次跑全量）：`module_registry` Passed、`r23_e` Passed、本 PR gates 19/19、自测 20/20、9 条范围外红 9/9 仍红。
- **变化**：failed 17 → **12（原始）→ 9（最终基点有效集，全部范围外）**。本 PR 判 fixed 的 6 条（#1–#5、#7）全部转绿；`r23_e_merge_registration_integrity` 在旧基点为 base-drift 伪红（#3002 在基线期间合入、新增 `test_verify_forwarding_removed`），rebase 后转绿（closed-as-passing）；`test_local_gate_semantics` 因改标签退出 fast 人口（由定向 gate 验证）。

### 未通过（收尾全量剩余，均非本 PR 引入；本 PR 写范围之外未修复）

| 用例 | 类别 | 复现命令（`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R … -j1`） | 归属 / 说明 |
| --- | --- | --- | --- |
| `test_app_wave5_review2739_pins::wave5 #2725: data doctor export warns on failure and writes via QFile` | source-pin 漂移 | `'wave5 #2725: data doctor'` | outputs-phase5（`3cd71d0665` 将 `data_doctor_dialog.cpp` 的 `QFile out(` 改为 QSaveFile）→ `deferred-owned-by-outputs-phase5` |
| `test_preflight::Dynamic estimates reflect actual working sets (QUAC / mosaic)` | 环境/夹具 | `'Dynamic estimates reflect actual working'` | `est["basis"] == ""`；preflight（`5df691737a`）→ `deferred-owned-by-preflight` |
| `test_download_center_restore::re-export never overwrites foreign files…` / `::cleanup removes only product-marked staging directories` | 产品/夹具 | `'re-export never overwrites foreign'`、`'cleanup removes only product-marked'` | `REQUIRE_FALSE( QFileInfo::exists(…) )` → `!true`；outputs-phase5（`3cd71d0665`）→ `deferred-owned-by-outputs-phase5` |
| `D8 drift: derived sidecar fields match live descriptors` | 派生数据漂移 | `'^D8 drift: derived sidecar'` | `committed["capability"] != derived` → `deferred-owned-by-derived-data` |
| `Exit path: GUI and MCP tails share the shutdown pair` | source-pin 漂移 | `'^Exit path: GUI and MCP tails'` | `countOf( je ) = 0`（钉 `src/app/main.cpp`）→ `deferred-owned-by-app-shell` |
| `perf observatory verify: O6 baselines before all runs [F-O-scripts-02-03]` | source-pin 漂移 | `'^perf observatory verify: O6'` | `scripts/bench/perf_observatory_verify.py` 被 `bfcdd5cb2a` 改写 → `deferred-owned-by-scripts` |
| `test_processing_swarm_w4_42::W4-42 geometric transforms expose real conditioning` | source-pin 漂移 | `'W4-42 geometric transforms'` | `geometric_transform.cpp` 被 `1bc4588754` 改写 → `deferred-owned-by-processing` |
| `test_i18n_string_audit` | 棘轮上限 | `'^test_i18n_string_audit$'` | `band_tools.cpp=23 > file cap 20`（`73b8b3657d`）→ `deferred-owned-by-processing-i18n` |

收尾全量原始 12 条中另有 3 条**不属本 PR 的红**，rebase 后已定向复验关闭：`module_registry`（清单 #6，**#3018 于收尾期间合入 → rebase 后 Passed**）；`r23_e_merge_registration_integrity`（活引用伪红：#3017/#3018 套件期间合入 → rebase 后 Passed）；`ObiaMainWindow: busy admission covers an in-flight rehydration (_ocr_p1_2818)`（**flaky**：隔离 3/3 Passed、整二进制 11/11、基线通过；`deferred-owned-by-obia`）。**最终基点 `8ef6a2daab` + 本 PR 的预期 fast-suite 失败集 = 上表 9 条，全部范围外。**

上述 9 条范围外红已按归属登记为 `deferred-owned-by-<owner>`（台账 GOAL 02 节），**当前无活跃 track 拥有它们，需分诊**。

### 资源纪律

`local-gate --fast` → **exit 0，七步全 PASS**（configure / build / ctest 59 matched / node 144 pass 0 fail 15 skipped / translations / words / github），摘要见 EVIDENCE R10。

`cmake --build` 全程 preset 上限 `-j2`（两次全图构建 RSS 峰 21% / 23%，load 峰 8.47 < 24，未触发 -j1）；ctest 一律 `-j1` + `QT_QPA_PLATFORM=offscreen`；收尾全量独占运行（预热 `ctest -N` ×2 人口一致、无残留进程）；不新增 ADR / 第三方依赖 / 构建选项；master 只读；无 force push；`.github/**` 零差。

### Write scope 说明

- `tests/test_ci_gate_scripts.py`：不在 GOAL 文件清单内，但是封闭清单第 7 条（`ci_gate_scripts`）的唯一处置手段（D-3）；仅改该过期用例的夹具与断言。
- `.gitignore`：runbook 第 2 步白名单（恰 +4 行）；rebase 时与 #3002 两侧白名单均保留。
- 零触碰：`scripts/local-gate.sh`、`src/**`、`resources/translations/**`、`.github/**`、`tests/test_buildci_swarm_w6b_55.cpp`、`tests/test_xui02_theme_scaling_bypass.cpp`。

### 审查

三份只读子代理审查（`.planning/foundation-fast-suite-last-mile-202612/REVIEW_LOG.md`）：**P0 = 0，P1 = 0**；P2 ×3（两个 oracle 精度缺口 + 台账状态列）与 P3 ×11 全部 fixed or justified；`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0。

### 过程说明（如实）

- 基线全量的 attempt-1 被拒、attempt-2 部分无效，均为本 track 自致（并发 ctest 写竞态；清理残留进程时误判）。attempt-2 的 chunk 00–41 有效、42–66 以 `--chunks 42-66` 在稳定注册表上重跑（#3016 块级重跑先例）；采信前以 meta-vs-log 逐条核验（13258 / 0 错位 / 0 漏跑 / 0 泄漏），审查 #1 独立复算一致。
- 第二次 rebase 的首次 `.gitignore` 冲突解析中，shell 链在断言失败后仍提交了带 marker 的文件；以 `git rebase --abort` 回滚并重做（`&&` 守卫），最终历史中**无任何含 marker 的提交**。
