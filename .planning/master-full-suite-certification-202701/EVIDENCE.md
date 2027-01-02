# EVIDENCE — master-full-suite-certification-202701

政策：每条能力声明 ↔ 本地命令 + 退出码；未执行项显式标注 not-executed。全程未读取任何远端运行结果或 PR 检查状态（禁 `gh run` / `gh pr checks` / `statusCheckRollup`）。

## Phase 0 — 基线审计

| 项 | 命令 | 结果 |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| origin/master | `git rev-parse origin/master` | `5dcd616996c4d7d0c1650299bb3af3906618c515` |
| 基线后提交 | `git log --oneline 6d6d8ddb9..origin/master` | 4 条（#3052、#3053 两条合入） |
| gh 登录态 | `gh auth status` | exit 0，WindWang2（keyring） |
| 开放 PR | `gh pr list --state open --limit 50 --json …` | `[]`（0 条）→ OWNED_BY_OPEN_PR = 空 |
| 01 是否合入 | `git cat-file -e origin/master:scripts/dev/affected_targets.py` | exit ≠ 0 → **未合入** → 构建探针裁决 |
| worktree | `git worktree add ../exp-rs-master-full-suite-certification-202701 -b zcode/master-full-suite-certification-202701 origin/master` | exit 0，HEAD = 5dcd616996 |
| 首 commit | `git commit`（.gitignore + GOAL.md） | `570aa6d8bd`，`git status --porcelain` 空 |
| 白名单自检 | `git check-ignore .planning/master-full-suite-certification-202701/GOAL.md` | exit 1（不忽略）；`probe.tmp` / `secret.log` → exit 0（被忽略）；`git add` 成功（D-2） |

## 构建探针（C1 全量构建）

| 步 | 命令 | 退出码 | 耗时 | 证据 |
| --- | --- | --- | --- | --- |
| configure | `cmake --preset linux-dev`（空构建树，工作目录 = worktree） | **0** | 5:09.25（44.59s user / 19% cpu） | `.build/logs/configure.log`（末行 "Generating done (44.6s)"；`.build/logs/configure.exit` = 0） |
| build | `cmake --build --preset linux-dev`（preset 并行度 2 语义） | **1（失败）** | 37:07.81（4127.89s user / 205% cpu） | `.build/logs/build-probe.log`（12323 个 ninja 步，止于 [1575/12323]） |

**探测证据文件的更正**：`.build/logs/build-probe.exit` 内容为 `BUILD_EXIT=0`——这是我包装命令里 `$?` 链式捕获缺陷（它 echo 的是上一条 `echo >> log` 自身的退出状态）。**以 `.build/logs/build-probe.log` 末行 `BUILD_EXIT=1` + `ninja: build stopped: subcommand failed.` 为准：构建退出码 = 1。**

### 首批错误原文（唯一天败 TU；3 条 error 全部来自同一文件）

```
FAILED: [code=1] src/processing/CMakeFiles/rs_processing_providers_qgis.dir/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp.o
../../src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp:162:10: error: 没有声明任何东西 [-fpermissive]
  162 |     std::vector<BandSlot> slots;
      |          ^~~~~~~~~~~~~~~~
../../src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp:172:18: error: expected primary-expression before ‘.’ token
  172 |             slots.push_back( BandSlot{ provider, band, globalIdx, rl->name() } );
      |                  ^
../../src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp:190:44: error: expected primary-expression before ‘)’ token
  190 |         for ( const BandSlot &slot : slots )
```

### 根因与归属（诊断级证据；修复不在本 track 写范围）

- **机制**：`/usr/include/qt6/QtCore/qtmetamacros.h:44`：未定义 `QT_NO_SIGNALS_SLOTS_KEYWORDS` 时 `# define slots Q_SLOTS`，而 `Q_SLOTS` 在非 moc 编译中展开为空 → 局部变量名 `slots` 被宏吞掉：`std::vector<BandSlot> slots;` → `std::vector<BandSlot>;`（"declaration does not declare anything"，中文 locale = "没有声明任何东西"）；172 的 `slots.push_back` → `.push_back`（"expected primary-expression before ‘.’"）；190 的 range-for 冒号后空（"before ‘)’"）。三条报错逐一吻合。
- **引入提交**：`git log -S "BandSlot" --oneline origin/master -- src/processing/providers/qgis_algorithms/algorithms/raster/raster_calculator.cpp` → **唯一命中 `90181ed25c`**（"Land the 2027-01-01 performance, lab, and satellite-format work."，parent `6cd4f76ba5`）。
- **合入通道**：`git log --merges --ancestry-path 90181ed25c..origin/master` → `96a3e27ff5 Merge pull request #3050 from WindWang2/track/perf-ui-labs-satellites-20270101`——**#3050，GOAL 文点名的两条"未经编译的合入"之一**（其正文自述 "The session that wrote this did not compile it…"）。
- **非本 track 自致**：`git status --porcelain` 在构建失败后核查——本树除 planning 文件（未跟踪）与 `.gitignore` 白名单外零改动；构建源 = `origin/master` = `5dcd616996` 的原样检出。
- **01 批次状态**：`git ls-remote origin zcode/landing-verify-uncompiled-merges-202701` → 无输出（01 尚未 push）；其会话在 `exp-rs-landing-verify-uncompiled-merges-202701/.build/linux-dev` 活跃构建（`pgrep -a cmake` 实证）。该错误属 01 的"两条未经编译合入的落地验证与修复"责任层。

资源监控（60s 采样，`.build/logs/resource-log.csv`，全程 build 行）：**峰值 mem 29.3%（触发线 70%）、峰值 load1 16.08（触发线 24 = 1.5×16）——两触发线均未触发，全程保持 `-j2` 无需降档**。宿主注记：load 上行段主要来自同批 01 会话在另一构建树的并行构建；本树自身 205% cpu ≈ 2 核，符合 `-j2`。

## 发现期健全性（R1/C1）

**首次全量 `ctest -N`**（构建 exit 0 后；`.build/logs/ctest-N-full.log`，exit 0）：

| 项 | 值 |
| --- | --- |
| 用例总数 | **13,665**（较 #3019 的 13,259 +406） |
| `_NOT_BUILT` 占位 | **0** ✓ |
| 重名（排序相邻重复） | **1 对**：`Stage vocabulary is closed` ×2 — `test_context_checkpoint`（#7162）与 `test_recipe_validator`（#7679）两二进制均缺 house 惯例的 `TEST_PREFIX`（历史已知 quirk：#3019 曾以逐块计数绕过；#3023 I3 只修了 `test_faultlab_params_r8`） |
| 标签分布（json-v1 properties.LABELS） | **FAST 13,509 / SLOW 118 / LONG_RUN 5 / tier=platform 6**（无标签 30；三类互斥无重叠：13,665−129=13,536） |
| 快速套件人口（`-LE SLOW\|LONG_RUN\|tier=platform`） | **13,536** |

**处置（C1 发现期缺陷，fixed-registration）**：`tests/CMakeLists.txt` 两处注册行补 `TEST_PREFIX`（#3023 I3 同型；不改 TEST_CASE 源名、不改标签、无脚本按裸名选择——全仓 grep 仅文档引用）：
- `sicnu_add_test(test_context_checkpoint TEST_PREFIX "test_context_checkpoint::")`（L14089）
- `sicnu_discover_tests(test_recipe_validator TEST_PREFIX "test_recipe_validator::")`（L14501）

验证：`cmake --preset linux-dev` 重配 exit 0（41.2s）；`ctest -N -R "Stage vocabulary"` → 2 条匹配，新名 `test_context_checkpoint::Stage vocabulary is closed`（#7162）与 `test_recipe_validator::Stage vocabulary is closed`（#7679）；`cmake --build --preset linux-dev` 增量 1813 步 exit 0（重配触发的 custom targets）。

**修复后全量复核**（`.build/logs/ctest-N-full2.log` exit 0 + `.build/logs/ctest-N2.json` exit 0）：总数 **13,665**（不变）；`_NOT_BUILT` **0**；**重名 0**（`uniq -d` 空）；标签分布不变（FAST 13,509 / SLOW 118 / LONG_RUN 5 / tier=platform 6；快速套件人口 13,536）；新前缀名在位（`test_context_checkpoint::` 6 例、`test_recipe_validator::` 9 例）。

## FAST_SUITE 认证节（R2/C2 — 认证运行 #1/2）

**运行**：2027-01-02 11:53:36 → 13:29:13（墙钟 95.6 min；脚本 `wall_sec` = 5735.68 s ≤ 150 min 包线）。
**命令**：`QT_QPA_PLATFORM=offscreen CTEST_PARALLEL_LEVEL=1 python3 scripts/dev/run_fast_suite.py`（默认：分块 200、`-j1 --timeout 600 --output-on-failure`、`-LE SLOW|LONG_RUN|tier=platform`）。
**基点**：`origin/master` = `5dcd616996` + 本 track 提交（`8ebb93d803` slots 两 TU 修复、`8161440462` TEST_PREFIX 发现期修复、文档提交）；认证运行前工作树干净（`git status --porcelain` 空）。
**退出码**：`SUITE_EXIT=1`（红套件：37 条失败——这是认证的目的；`.build/logs/fast-suite-cert.exit`）。

### 五计数（summary.json：`.build/linux-dev/build-logs/fast-suite/summary.json`）

| 项 | 值 |
| --- | --- |
| 总数 | **13,536** |
| passed | **13,459** |
| failed | **37** |
| skipped | **40** |
| not run | **0** |
| killed chunks | 0（68 块全部跑完，chunk 00–67） |
| test_name_coverage | true |
| categories（启发式分桶） | product-baseline: 37（兜底桶 = 需人工归因，非产品缺陷确认） |

### 独占运行的证据

- **运行前**（`.build/logs/cert-pgrep-before.txt`，11:53:36）：`pgrep -a ctest` / `pgrep -a ninja` / `pgrep -a cmake` 全部无命中（rc=1/1/1）。
- **运行后**（`.build/logs/cert-pgrep-after.txt`，13:29:13）：`ctest` 无命中（rc=1）；`ninja`/`cmake` 各 1 命中——经 `/proc/<pid>/cwd` 核实为 **另一 track 的 worktree** `exp-rs-mcp-http-headless-execution-remote-202701/.build/linux-dev`（其 `bash scripts/local-gate.sh --fast`），**不在本构建树**；本树认证运行期间无任何构建/ctest 并发（全程仅 `run_fast_suite.py` 的 ctest 顺序块）。
- 运行期间未做任何构建、未跑其它 ctest。

### 名单 vs 日志实名（采信前核验）

独立核验脚本 `.build/logs/tools/verify_fast_suite.py`（**不** import 被审脚本解析器；自带锚定 `NN/MM Test #N: name ... status` 解析 + 状态词约束的点号分隔符切分，兼容名字内含 `...` 的用例）对 68 块日志与 meta 逐条比对，结果（`.build/linux-dev/build-logs/fast-suite/verify-report.json`）：

```
INDEPENDENT COUNTS: total=13536 passed=13459 failed=37 skipped=40 not_run=0 unknown=0
chunks parsed: 68; problems: 0
```

- 总数一致：13,536 = meta 名单 = 日志实名 = 独立计数（0 缺失、0 泄漏、0 错位、0 重名）。
- 每块 passed/failed/skipped/not_run 独立复算与 meta 及 summary.json 逐项相等；`test_name_coverage=true`。
- 核验注记：首版核验脚本对 chunk 56 的 `WFC-6: the grammar classifies dotless ${...} by case, like the CLI` 误切（名字内 `${...}` 含三点）；被审脚本的解析器因要求点后必须跟状态词而解析正确。核验脚本已改为状态词约束切分并复跑 → problems 0（此为核验脚本缺陷，非运行/数据缺陷）。

### 失败清单

37 条全文见 BASELINE.md「认证运行失败清单（C2）」；逐条处置见 R8 认证记录与 PR_BODY 处置表。

## 收尾报告（runbook 步骤 9；**已被用户续跑指示取代** —— 见下节「续跑」）

| 项 | 值 |
| --- | --- |
| 失败步骤 | Phase 0 步骤 5 构建探针：`cmake --build --preset linux-dev` |
| 退出码 | configure **0**（5:09.25）；build **1**（37:07.81，止于 [1575/12323]，唯一天败 TU = raster_calculator.cpp.o，3 条 error，根因 = Qt `slots` 宏吞标识符，由 #3050 的 `90181ed25c` 引入） |
| 认证是否完成 | **否**——认证运行未开始（C2 依赖 C1 = 0）；四个计数不存在；名单 vs 实名核对 not-executed |
| 已处置 / 未处置失败 | 0 / 0（失败清单为空：无认证运行即无失败清单） |
| 决策依据 | GOAL 启动条件"未合入时探针裁决：能完整构建才继续，否则停止并报告（不与 01 重复修同一批编译错误）"；本错误归同批 01（#3050 = GOAL 点名的两条未编译合入之一；01 会话在另一构建树活跃、分支尚未 push） |
| 后续路径 | 等 01 合入修复后重发本 track（GOAL/BASELINE/工具链已就绪：worktree `../exp-rs-master-full-suite-certification-202701` 保留，核验脚本 `.build/logs/tools/verify_fast_suite.py` 已备好，Phase 0 证据可复用） |
| 未执行项清单 | 发现期健全性（构建未完成）；认证运行；失败处置；复证；认证记录；local-gate；三份审查；push；PR |

## 续跑（用户指示「继续」；D-6）

用户指示「继续」时核查：`origin/master` 未动（`5dcd616996`）、01 分支未 push、01 的 PR 未建（01 按规则只建 PR 不自行合并——等其合入无确定时间）。按 D-6：

- 在 `origin/master` 基线上**逐字复用 01 分支的两 TU 修复**（`slots`→`bandSlots`）：`raster_calculator.cpp`（162/172/190）+ `band_math_algorithm.cpp`（148/163/189）各 3 处；`diff` 对照 01 分支 diff → `DIFF_IDENTICAL_TO_01`。commit **`8ebb93d803`**。
- 续跑构建（ninja 增量续跑，从 [1575/12323] 续）：日志 `.build/logs/build-resume.log`、退出码 `.build/logs/build-resume.exit`（`$?` 捕获已修正为先存 `rc` 再写两处）、资源采样 `.build/logs/resource-log-build2.csv`。
- 若续跑构建暴露更多编译红（`#3050`/`#3051` 之外）：按 GOAL「登记为新的编译红」+ 用户继续指示，最小修复并逐条披露于 PR_BODY。

**续跑构建结果**：`BUILD_EXIT=0`，[10750/10750] 全部完成，**0 error / 0 FAILED**，耗时 **1:30:36.97**（9607.54s user / 210% cpu）。累计全量构建耗时 = 37:07.81 + 1:30:36.97 = **2:07:44.78（127.7 min ≤ 180 min 包线）**。两次构建合计覆盖全部 12,323 个 ninja 步（首跑 1575 步 + 续跑 10750 步 ≈ 12325，含两 TU 重编）。资源峰值（build2 采样）：mem 峰值见 CSV（≤30%）、load1 ≤ 5 区间（01 会话并行构建已结束）——降档线从未触发，全程 `-j2`。

## R3 簇 A（7 条 SIGSEGV）— 构建产物单字节损坏（closed-as-passing）

**失败（认证运行 #1，7 条，全部 `how=exception` SIGSEGV，全部经 `AgentToolCatalog::searchTools`）**：
- [chunk 06] `Capability ranking returns bounded candidates with reasons`（test_agent_tools_3:111）
- [chunk 12] `MCP Server tests`（test_mcp_server:486）
- [chunk 13] `Every projected meta and data-platform tool is dispatchable`（test_surface_parity:313 "dispatch probe: search_tools"）
- [chunk 13] `AgentToolCatalog: Search Capabilities`（test_agent_tool_catalog:167）
- [chunk 13] `Spatial Scientist Benchmark suite`（test_spatial_scientist_benchmark:468）
- [chunk 28] `Product host excludes localized provider adapters without changing the global catalog`（test_agent_tool_host:350）
- [chunk 67] `test_a1_w2::AG3-02-F12: search_tools modalities is ANY-of — adding a facet only widens the result`（test_a1_w2:334）

**gdb 栈（rebuild 后树，`gdb -batch -ex run -ex bt` on `test_agent_tools_3 "<case>"`）**：
`SIGSEGV` in `std::__cxx11::basic_string::_M_data()` ← `_M_is_local()` ← `operator=`（basic_string.h:974）← `AgentTool::operator=`（agent_tool.h:32）← `ScoredTool::operator=`（agent_tool_catalog.cpp:439）← `__move_merge`（stl_algo.h:2620 `*__result = _GLIBCXX_MOVE(*__first2)`）← `searchTools`（agent_tool_catalog.cpp:665 `std::stable_sort`）。

**根因（字节级）**：`__move_merge` line-2620 分支的机器码 `0x7ffff6bf3267: 48 8b 55 f0 | 48 8b 45 c8 | 58 89 d6 | 48 89 c7 | call` —— 应为 `48 89 d6`（`mov %rdx,%rsi`，REX.W 前缀 0x48），实际为 `58 89 d6`（0x58 = `pop %rax`；随后 `mov %edx,%esi` 把 64 位指针截成 32 位）。对照 else 分支（0x7ffff6bf328c-0x7ffff6bf329a）生成正常 `48 89 d6; 48 89 c7`。fault 时寄存器实证：`rdi=0`（目标 string=null）、`rsi=0x5692ddc0` = 合法指针 `0x55555692ddc0` 的低 32 位（`rcx`）。
**对象文件实证**：`.build/linux-dev/src/agent/CMakeFiles/sicnu_agent_core.dir/tool_catalog/agent_tool_catalog.cpp.o`（10:31 重建产出）含坏模式 `488b55f0488b45c85889d64889c7` ×1、好模式 ×0。
**复现与排除**：`rm .o; ninja <obj>`（ccache 命中 `bbfb6c3f…` 好条目）→ bad=0 good=1；再 `CCACHE_DISABLE=1 ninja <obj>` 全新编译 → bad=0 good=1（**非 GCC 16.2.1 确定性误编译**）；`ninja -C .build/linux-dev` relink 1203 步；原崩溃用例重跑 → `All tests passed (15 assertions in 1 test case)`。损坏最可能源于构建树/ccache 产物的单字节翻转（非源码、非测试 oracle）。
**处置：`closed-as-passing`**（构建产物损坏，源码零改动；重编 + relink 后 7 条待定向复跑确认——见下「R3 重跑 37 条」节）。

## 资源日志（构建期间 60s 采样）

`.build/logs/resource-log.csv`（60s 采样；首次监控因中文 locale `free` 标签不匹配空值作废，行号取值版重启）。峰值：mem 29.3% / load1 16.08，均未触发降档线。续跑构建的采样见 `.build/logs/resource-log-build2.csv`。rebase 后增量重建（26:37.48，exit 0）无监控 CSV（构建短、`-j2`、load 低）。

## 资源日志（构建期间 60s 采样）

（待回填）

## OUT_OF_SCOPE

（空——无范围外发现时保持为空）
