# EVIDENCE — foundation-fast-suite-last-mile-202612

> 规则：每条能力声明对应一条本地命令 + 退出码；未执行的能力显式标 not-executed。无 CI 证据。

## Phase 0 基线审计

| 项 | 命令 | 结果 |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| origin/master | `git rev-parse origin/master` | `dec0e3d243a055e074787a19a3b53e8682bbc58d`（#3015 已合入；GOAL 基线 SHA `535b0b2ba` 之后 19 commits） |
| gh 登录 | `gh auth status` | Logged in (WindWang2) |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | 仅 `#3002`（arch-debt-layer2-wrappers-and-direction-202612） |
| #3002 文件重叠 | `gh pr view 3002 --json files`（3 次重试内成功） | 100 文件；∩ 本 track 写范围 = `{.gitignore}` |
| #2993 读取 | `gh pr view 2993 --json body,files` | 正文第 29 行写明 llm_settings_dialog 改本地辅助函数；files 含 `src/agent/llm_settings_dialog.cpp` |
| worktree | `git worktree add ../exp-rs-foundation-fast-suite-last-mile-202612 -b zcode/foundation-fast-suite-last-mile-202612 origin/master` | exit 0，HEAD = `dec0e3d243` |

## 构建（Build resources 硬约束执行记录）

- 配置：`cmake --preset linux-dev` → **exit 0**（`/tmp/fsm-configure.log`）。
- 构建：`cmake --build --preset linux-dev`（预设 -j2 上限）→ **exit 0，12185/12185 步**（`/tmp/fsm-build.log`；末步 `Linking CXX executable tests/components/test_phase8_assembly`）。
- 60s RSS/LOAD 采样（105 个样本，`/tmp/fsm-build-monitor.log`）：**MAX_RSS% = 21**（阈值 70）；LOAD 峰值 4.12（16 核，阈值 24）→ 全程未触发 -j1 降速。
- 开工资源时点：`uptime` load 1.53；`free -m` RSS 10.8G/64G（17%）。
- 触发器可测性：Linux 宿主 `/proc/meminfo`、`/proc/loadavg` 均可读 → 两个降速触发器**可测**，非 "not-executed" 情形。

- **重建（rebase 到 `8251370945` 之后，#3002 变更 873 文件）**：`cmake --preset linux-dev` → exit 0；`cmake --build --preset linux-dev` → **exit 0，4077/4077**（`/tmp/fsm-build2.log`）；采样峰值 **RSS 23% / load 8.47**（16 核，阈值 24）→ 未触发 -j1。
- **增量构建（R1 的 LABELS 变更 + R2/R3 后）**：`cmake --build --preset linux-dev --target test_app_swarm_w4_21 test_mixed_swarm_w4_34` → exit 0（7 步，含 CMakeLists 变更触发的 re-configure）。

## FAST_SUITE — 基线全量（本 track 的唯一一次有效基线）

### attempt-1（01:38:07–01:40:21，infra-refused，未成为运行；时间按 `/tmp/fsm-suite-baseline*.log` 文件 birth 修正，原记 01:34 为估计值）

`discover()` 的 `ctest -N` 在解析 `tests/test_execution_plane_7-b12d07c_tests.cmake:31` 时报 "Function missing ending ')' … unterminated bracket" → exit 2。根因 = **本 track 自致的并发写竞态**：构建后 673+ 个 `*_tests.cmake` 旧于二进制，ctest 首次枚举时惰性重跑 `catch_discover_tests_impl` 并重写（`SicnuCatchAddTests.cmake` 机制）；同一时刻本 track 的夹具预验证实验（/tmp 镜像，其 `.build` 为指向真实构建树的符号链接）正并发运行 `ctest -N`，写中被读。

### attempt-2（01:43–03:34，运行完成但**部分无效**）

`QT_QPA_PLATFORM=offscreen python3 scripts/dev/run_fast_suite.py` → exit 1，脚本自报 `13180 passed / 14 failed / 50 skipped`，6631.5 s。**事后核验证明该自报数不可采信为基线**：

- **核验方法**：逐块比对 `chunk-NN.meta.json` 的发现名单（`numbers`/`names`）与 `chunk-NN.log` 中 ctest 实际执行的 `Test #N: <name>`。
- **结果**：chunk 00–41 共 0 条错位；**chunk 42 自 #8609 起、chunk 43–66 全部**按错位索引执行——发现名单与实际执行名 **4693 条不一致**（= 13244 − 8551 个 #8609 之前的人口条目；审查 #1 复算修正，原记 4667 漏计了 26 条无空白前导的 `***Failed`/`***Skipped` 行——与本 track 比对脚本早期同一个正则缺陷）。
- **根因**（取证链）：
  1. 当前注册表比 attempt-2 发现名单多 **14 条**：`test_guided_workflow_sync` 的 6 条（lab02/LabSpec 卡片，new-index 8609–8614）+ `test_classification_postprocess` 的 8 条（new-index 8676–8683）。发现名单中**既无这 14 条、也无 `_NOT_BUILT`/`_DISCOVERY_FAILED` 占位**——这两个二进制在发现时贡献了 0 条。
  2. 这两个二进制的 `*_tests.cmake` mtime = **01:43:39 / 01:43:43**，恰在 attempt-2 启动的头几秒；分块执行期间（01:47–03:35）构建树只被写了 8 个无害数据文件，**零** `*_tests.cmake` / `CTestTestfile.cmake` 重写。
  3. 推论：attempt-2 的发现 ctest 在 include 这两个文件时读到了**截断/空内容**（0 条 add_test），随后文件被另一写者写完整。并发写者 = attempt-1 期间启动的镜像实验 ctest（PID 2750899，`ctest --preset linux-dev -N -R …`，cwd `/tmp/fsm-fixture2`，经符号链接爬真实树）。**本 track 在 attempt-1 失败后执行的 `pkill -f fsm-fixture2` 匹配的是命令行，而该进程命令行不含此字样——它从未被杀死**（当时的 `pgrep` 输出已显示其仍存活，但本 track 误判为"已清"）。
  4. 注册表现在稳定：连续两次 `ctest -N -LE "SLOW|LONG_RUN|tier=platform"` 均为 **13258** 条，`binaries newer than their tests.cmake: 0`。
- **后果**（以稳定注册表为准，`executed unique 13243` vs 人口 13258）：
  - **48 条从未运行**（人口内）：#11303、#11339–11340、#11504–11515（索引置换造成的空洞）；#13270–13384 尾部 33 条（超出套件 max-index 13370 的位移尾部）——**含 #3016 清单的 `test_xui02_theme_scaling_bypass`（#13336）、`module_registry`（#13376）、`ci_gate_scripts`（#13378）**。
  - **34 条标签泄漏**（人口外、按错位索引被执行）：`test_r28_t02_closed_loop`、`test_r29_t02_chains`、`test_python_agent_mvp`×9、`python_gui`×2、`visible_rows`、`test_whittaker_smooth` 等 6 条、`test_challenger_m3_*_harness`×2、`test_edit_roi_semantics`/`test_edit_index`、`launcher_parity_conformance`、`test_r29_t01_evaluation_bench`、`test_pi_p4_real_model`、`platform_tier_*`×6。
  - 对 attempt-2 自报 14 条失败的影响：**`launcher_parity_conformance` 是泄漏测试**（人口外，标签属 SLOW），其失败不属 fast suite；其余 13 条均在人口内、在错位索引上真实运行并真实失败（日志名为实跑名），**结果有效**。
  - chunk 42–55 虽错位，但该区间（new-index < 11303）人口内每条恰好执行一次、零泄漏 → 结果有效。

### attempt-3（10:28 起，块级重跑 `--chunks 42-66`，非第二次全量）

- 依据 #3016 先例（"块级重跑（脚本 `--chunks` resume 语义，非第二次全量）"）。新分块（13258 → 67 块）下 chunk 00–41 ↔ idx #1–8457 ↔ 全部位于位移起点 #8609 之前 → 旧/新注册表逐条相同→ 保留 attempt-2 的 0–41 结果；**chunk 42–66 按稳定注册表重跑**，meta/log 覆盖。
- 启动前核验：`pgrep -af "ctest|run_fast_suite|ninja|cmake --build"` → 无（exit 1）；load 1.80 / 16 核；RSS 21%。
- **基线 = attempt-2[chunk 00–41] ⊕ attempt-3[chunk 42–66]**，两者注册表一致。
- **结果**：`--chunks 42-66` → exit 1；聚合 **`TOTAL: 13258 / 13201 passed / 17 failed / 40 skipped / 0 not run`**（6541.6 s）；`categories: {"product-baseline": 17}`；`test_name_coverage` / `ctest_index_coverage` = True/True。
- **采信前核验**（本 track 自写脚本，对全部 67 块）：meta 名单 vs 日志实名 **13258 条、0 错位、0 缺失**；never-ran = **0**；label-leak = **0**；状态计数 Passed 13200 / Skipped 40 / Failed 17（按名去重后 13257，重名 = `Stage vocabulary is closed` ×2）。**审查 #1 独立复算全部一致**（含 14/48/34 与 00–41 拼接口径）。注：`summary.json` 的 `test_name_coverage`/`ctest_index_coverage` 标志**不构成有效性证据**（attempt-2 的两标志同样为 True——脚本比的是发现名单 vs meta，不比日志），有效性仅由上述 meta-vs-log 核验建立。
- 17 条失败清单、断言原文与分流 → BASELINE §2。

### R8 收尾全量（第 2 次全量，`8251370945` + 本 PR 至 `62e8210e3b`）

- 启动前核验（硬约束逐条）：`git fetch` → origin/master = `8251370945` = merge-base（无漂移）；`pgrep -af "ctest|run_fast_suite|ninja|cmake --build"` → 无；预热 `ctest -N -LE …` ×2 → **13259 / 13259**；stale tests.cmake = 0；load 0.86、RSS 20%。
- 运行：12:10:39 → 13:36:26（85.8 min），`QT_QPA_PLATFORM=offscreen python3 scripts/dev/run_fast_suite.py` → exit 1；**`TOTAL: 13259 / 13207 passed / 12 failed / 40 skipped / 0 not run`**（0 chunk killed，5146.9 s）。
- 采信前核验：meta 名单 vs 日志实名 **13259 条、0 错位、0 缺失、无坏块**；never-ran = **0**；label-leak = **0**；状态计数 Passed 13206 / Skipped 40 / Failed 12（按名去重 13258）。
- **12 条失败分解**：

| 用例 | chunk | 归因 |
| --- | --- | --- |
| `wave5 #2725` / `Dynamic estimates` / `re-export` / `cleanup` / `D8 drift` / `Exit path` / `perf observatory O6` / `W4-42 geometric` / `test_i18n_string_audit` | 0/5/8/8/40/51/58/61/66 | 9 条范围外红（基线即红，本 track 写范围外）→ 新基点 `8ef6a2daab` 定向复验 **9/9 仍红** |
| `module_registry` | 66 | 清单 #6，归 01 → #3018 于套件期间合入 → rebase 后 **Passed** |
| `r23_e_merge_registration_integrity` | 66 | 套件期间 #3017/#3018 合入 → 活引用伪红 → rebase 后 **Passed**（与基线时 #3002 同款） |
| `ObiaMainWindow: busy admission covers an in-flight rehydration (_ocr_p1_2818)` | 22 | **flaky**：基线通过；隔离重跑 **3/3 Passed**（1.17/1.18/1.16 s）、整二进制 `^ObiaMainWindow` **11/11**；失败原文 `CHECK( startSegmentationTask(opts) == -1 )` → `1 == -1` + `[test error modal] Segmentation output is unreadable` |

- 与基线对比：failed **17 → 12**（原始）。本 track 判 fixed 的 6 条（清单 #1–#5、#7）**全部转绿**；`r23_e` 伪红关闭；`test_local_gate_semantics` 改标签后退出 fast 人口（定向 1/1 + 直跑 20/20）。Gate 5 字面公式（≤ 17 − 6 = 11）对原始 12 不成立——差 2 条 = `r23_e` 伪红 + `ObiaMainWindow` flaky，均非本 track 引入；最终基点 `8ef6a2daab` 定向复验后有效失败集 = **9（全部范围外）**。

### R9 第二次 rebase（`8ef6a2daab`）与最终定向复验（D-14）

- `git rebase origin/master`：`.gitignore` 冲突（追加式）；首次解析的 shell 链在断言失败后仍 `git add && continue` → 提交了带 marker 的文件 → `git rebase --abort` 回到 `62e8210e3b` → 重做，`&&` 守卫（marker = 0 才继续）→ **成功**；历史 10 commits，**逐提交核验 `.gitignore` 零 marker**；原 fix-forward 提交作为空提交被丢弃；`git diff origin/master HEAD -- .gitignore` = +5/−0（1 空行分隔 + 4 行白名单）。
- 被钉文件核对：`git diff --name-only 8251370945 8ef6a2daab -- <本 track 清单文件>` → 仅 `.gitignore`、`tests/CMakeLists.txt`（4 hunk 不在注册行附近）。
- 重建：`cmake --build --preset linux-dev` → 首次 exit 1（`collect2: ld 以信号 11` 链接 `tests/test_run_rerun`，1891/2758，瞬态）→ 续建 **exit 0，872/872**；注册表 **13289 ×2**，stale = 0。
- **最终定向复验（`8ef6a2daab` + 本 PR）**：`-R '^module_registry$'` → **1/1 Passed**；`-R '^r23_e_merge_registration_integrity$'` → **1/1 Passed**；gates 1–3 合并正则（selftest + `^test_buildci_swarm_w6b_55::` + 两条 source-pin + `theme_selector_parity` + xui02 + ci_gate_scripts）→ **19/19**；`bash tests/test_local_gate_semantics.sh` → **20 passed / 0 failed**；9 条范围外红 → 9/9 仍红（`ctest -N` 匹配 9）。

### R10 存在性断言与 local-gate（gate 7）

- 存在性断言 ×2（`docs/agents/goal-template.md` 两条命令，GOAL.md + docs/agents/*.md + .agents/AGENTS.md + CLAUDE.md）：**两条输出均为空**（`MISSING:` 零行）。
- Gate 9：`grep -E "尽量|适当|必要时|合理|充分|酌情" GOAL.md | grep -vc "grep -E"` → **0**（PLAN/BASELINE/DECISIONS/EVIDENCE/REVIEW_LOG/PR_BODY 亦均 0）。
- `bash scripts/local-gate.sh --fast`：`bash scripts/local-gate.sh --fast` → **exit 0**；摘要原文：
```
[gate] ── summary ──
[gate] configure      PASS
[gate] build          PASS
[gate] ctest          PASS
[gate] node           PASS
[gate] translations   PASS
[gate] words          PASS
[gate] github         PASS
[gate] exit=0 (0 all passed / 1 failures / 2 usage)
```
（ctest 匹配 59、node 主套件 144 pass / 0 fail / 15 skipped、lifecycle prerequisite 未满足 → skipped）。


### 对 R8（收尾全量）的硬约束（由本节取证导出）

0. **套件运行期间不得 `git fetch` 后以新 origin/master 评估任何"对比 origin/master"的门禁**——#15 `r23_e_merge_registration_integrity` 以 `--base origin/master` 活引用比对，基线期间 #3002 合入使其报伪红；R8 前先 rebase 到当日 master。
1. 启动前 `pgrep -af ctest` 必须为空，并**逐条核对 pid 的命令行**而非按名字猜测；
2. 启动前先独占跑一次 `ctest -N -LE …` 作为预热，再跑第二次比对总数一致（证明注册表已稳定、无惰性重生成残余）；
3. 运行期间零触碰：不跑任何 ctest、不改任何 `tests/`、`src/`、`scripts/`、`tools/` 文件（大量 source-pin 测试直接读源文件）；规划档案改动走 /tmp 中转；
4. 结束后必须重做本节"核验方法"（meta 名单 vs 日志实名逐块比对 + never-ran/leak 两集为空）才采信自报数。

## 逐条复现（详见 BASELINE §3）

| 条目 | 命令 | 退出码 | 结论 |
| --- | --- | --- | --- |
| 5 自测直跑 | `bash tests/test_local_gate_semantics.sh` | 1 | 18 passed / 1 failed；唯一红 = pass-path exit≠0 |
| 5 沙箱归因 | 裸沙箱复刻 pass-path | 1 | `[gate] github: FAIL — origin/master is unavailable (fail-closed, #2975)` |
| 4 棘轮 | `python3 -I tools/X-UI-02/check_theme_scaling_bypass.py --baseline tools/X-UI-02/baseline.json` | 1 | `stylesheet_font shrank 5 -> 2 — debt repaid!` |
| 翻译 | `python3 scripts/check_translation_freshness.py --repo-root .` | 0 | PASS（unfinished=0, new=0；24754=24754） |
| find_lupdate | `LUPDATE=/nonexistent/lupdate python3 -I scripts/check_translation_freshness.py --repo-root .` | 1 | 未捕获 `FileNotFoundError` traceback（契约 exit 2）→ 缺陷复现 |
| source-pin 提交先后 | `git log -3 -- src/agent/llm_settings_dialog.cpp` 等 | — | #2993（12-27）晚于测试 needle（12-17）；#2908（12-27）晚于 needle（12-24） |
| 令牌逐值比对 | sed/grep 两侧文件 | — | 8/8 RGB 三元组一致；`llmDialogThemeIsDark` ≡ `themeIsDark` |
| git 夹具实证 | 临时仓 `git init -q -b master` + commit（`-c core.hooksPath=<不存在>`） | 0 | commit + update-ref + rev-parse 全通过 |

## Completion gate 字面命令的空匹配（D-11）

- `ctest --preset linux-dev -R '^test_buildci_swarm_w6b_55$' -j1` → `No tests were found!!!`，**exit 0**（假绿）。等价有效命令：`-R '^test_buildci_swarm_w6b_55::'` → 10/10（含 #13118 `minute-scale direct add_test gates carry explicit slow tier labels`）。
- `ctest --preset linux-dev -R '^test_theme_selector_parity$' -j1` → `No tests were found!!!`，**exit 0**（假绿）。等价有效命令：`-R 'theme_selector_parity'` → 4/4（`#1729–#1732 test_theme_selector_parity::Theme: …`）。
- 本 track 全部 ctest 结论均以 `ctest -N -R <pattern>` 先确认匹配数 > 0 为前提。

## R6 定向复验命令（新基点 `8251370945`）

`RE='wave5 #2725|Dynamic estimates reflect actual working sets|re-export never overwrites foreign|cleanup removes only product-marked|^D8 drift: derived sidecar|^Exit path: GUI and MCP tails|^perf observatory verify: O6|W4-42 geometric transforms|^test_i18n_string_audit$|^r23_e_merge_registration_integrity$|^module_registry$'` → `ctest -N` 匹配 14 → `ctest -R "$RE" -j1 --timeout 600` → **29% passed, 10 failed / 14**（exit 8）。Failed：`wave5 #2725`(pins)、`Dynamic estimates`、`re-export`、`cleanup`、`D8 drift`、`Exit path`、`perf observatory O6`、`W4-42 geometric`、`test_i18n_string_audit`、`module_registry`；Passed：`r23_e_merge_registration_integrity` + 3 条 `wave5 #2725` 兄弟用例（正则附带命中）。

## OUT_OF_SCOPE（范围外发现）

| 级别 | 发现 | 归属 |
| --- | --- | --- |
| P3 | `test_app_wave5_review2739_pins::wave5 #2725`：`data_doctor_dialog.cpp` 的 `QFile out( filePath );` 被 outputs-phase5 `3cd71d0665` 以 QSaveFile 替换，needle 过期 | outputs-phase5 owner |
| P3 | `test_download_center_restore` ×2：`REQUIRE_FALSE( QFileInfo::exists(...) )` 在 `3cd71d0665` 后为真（产品与测试同 PR 改动） | outputs-phase5 owner |
| P3 | `test_preflight::Dynamic estimates reflect actual working sets`：`est["basis"]` 为空串（本机无动态估计来源） | preflight owner（`5df691737a`） |
| P3 | `D8 drift: derived sidecar fields match live descriptors`：`committed["capability"] != derived` | derived-data owner（`scripts/dev/check_derived_freshness.py`） |
| P3 | `Exit path: GUI and MCP tails share the shutdown pair`：`countOf( je ) = 0`（钉 `src/app/main.cpp`） | app owner（`82e6254aaa`） |
| P3 | `perf observatory verify: O6 baselines`：`scripts/bench/perf_observatory_verify.py` 被 `bfcdd5cb2a` 改写，needle 过期 | scripts owner |
| P3 | `test_processing_swarm_w4_42::W4-42 geometric transforms`：`geometric_transform.cpp` 被 `1bc4588754` 改写，needle 过期 | processing owner |
| P3 | `test_i18n_string_audit`：`band_tools.cpp` 23 条非 UI 中文串 > 文件上限 20（`73b8b3657d`） | processing/i18n owner |
| 信息 | 基线套件运行在源码树留下未跟踪产物 `data/spectral/tools/__pycache__/`（某测试在 `data/` 下执行 Python；未被 .gitignore 覆盖）— 本 track 不入库 | 测试卫生 owner |
| 信息 | `r23_e_merge_registration_integrity` 以活引用 `origin/master` 为基，基线期间 #3002 合入 → 伪红（HEAD 未变）；rebase 后复验 | — |

## 轮次表

| 轮 | 条目 | 动作 | 验证 | 结果 |
| --- | --- | --- | --- | --- |
| P0 | — | 基线审计 + 复现 + 规划落盘 + 基线全量（attempt-2⊕3） | 本表各命令 + FAST_SUITE 节 | 基线 17 failed（清单 7 条全在） |
| R0 | — | #3002 合入 → rebase 到 `8251370945`；`.gitignore` 冲突两侧保留；残留 marker 修正 | `git rebase origin/master` exit 0；`git diff origin/master -- .gitignore` = 本 track 4 行 | `ea12f48d1b` |
| R1 | 清单 #3、#5 | 夹具补 git 仓库 + `LABELS SLOW` | `bash tests/test_local_gate_semantics.sh` → **19 passed / 0 failed, exit 0**；`ctest -R '^test_local_gate_semantics$' -j1` → 1/1 Passed（2.10 s）；`ctest -R '^test_buildci_swarm_w6b_55::' -j1` → **10/10**；`grep -A6 'NAME test_local_gate_semantics' tests/CMakeLists.txt | grep -c 'LABELS SLOW'` → 1 | `ea19940625` |
| R2 | 清单 #1 | needle → 双文件同步钉 | `ctest -R 'llm settings status colors\|expression line edits validate' -j1` → **2/2**；整二进制 `^test_app_swarm_w4_21::\|^test_mixed_swarm_w4_34::` → **120/120** | `8e4fed1e10` |
| R3 | 清单 #2 | needle → 真实现 | 同 R2 的 2/2 与 120/120 | `cb5411fffb` |
| R4 | 清单 #4 + find_lupdate | 基线 5→2；`is_file()` 检查 | `ctest -R '^test_xui02_theme_scaling_bypass$' -j1` → 1/1 Passed；`python3 -I tools/X-UI-02/check_theme_scaling_bypass.py` → exit 0 `PASS — 27 baseline bypasses pinned, zero drift`；独立重数（checker 同款正则 over `rs_georef_flowchart_widget.cpp`）→ `stylesheet_font actual = 2`（setStyleSheet 6 处，6 行窗口内含 `font(-size)?\s*:` 仅 L69/L132）；checker 四路径：dangling `$LUPDATE` → **exit 2**（无 traceback）、有效 env → 0 PASS、未设 → 0 PASS、`--selftest` → PASS | `1f30ba4e24` |
| R5 | 清单 #7 | 期望对齐 skip 契约 | `ctest -R '^ci_gate_scripts$' -j1` → 1/1 Passed；`python3 -m unittest tests.test_ci_gate_scripts` → **Ran 13 tests, OK** | `b9514c22f8` |
| R6 | 基线余 12 条定向复验（新基点） | 只读复验 | 正则见下 → **10 failed / 4 passed**：9 条范围外新红 + `module_registry` 仍红；`r23_e_merge_registration_integrity` **Passed**（base-drift 伪影关闭） | — |
| R7 | Phase 6/7 审查修复 | 封对抗缺口（#2 P2×2、P3×4）+ 夹具加固 | 重建 2 目标 exit 0；source-pin 2/2；整二进制 120/120；**自测 20/20**（+`github: PASS`）；ci_gate_scripts 13/13；find_lupdate 裸名 → 0 / dangling → 2 / selftest PASS；**突变测试**：M1 极性对调 → FAIL(9/10)、M2 仅改 `Dark::ok` → FAIL 点名(27/28)、M3 对照改 `accentHover` → PASS、M4 回退常真桩 → FAIL(7/8)，还原后全绿、树干净 | `e5829166bd` |
| R8 | 收尾全量 | 第 2 次全量，独占 | **13259 / 13207 passed / 12 failed / 40 skipped / 0 not run**；核验 0 错位 / 0 漏跑 / 0 泄漏；12 = 9 OOS + module_registry（#3018 关闭）+ r23_e（伪红）+ ObiaMainWindow（flaky，隔离 3/3） | — |
| R9 | 第二次 rebase | `8ef6a2daab`；重建；定向复验 | rebase 成功（历史零 marker）；重建 exit 0；module_registry 1/1、r23_e 1/1、gates 19/19、自测 20/20、OOS 9/9 仍红 | 本提交 |
