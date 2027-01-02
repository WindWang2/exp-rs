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
- `sicnu_add_test(test_context_checkpoint TEST_PREFIX "test_context_checkpoint::")`（L14154；rebase 后行号）
- `sicnu_discover_tests(test_recipe_validator TEST_PREFIX "test_recipe_validator::")`（L14566；rebase 后行号）

验证：`cmake --preset linux-dev` 重配 exit 0（41.2s）；`ctest -N -R "Stage vocabulary"` → 2 条匹配，新名 `test_context_checkpoint::Stage vocabulary is closed`（#7162）与 `test_recipe_validator::Stage vocabulary is closed`（#7679）；`cmake --build --preset linux-dev` 增量 1813 步 exit 0（重配触发的 custom targets）。

**修复后全量复核**（`.build/logs/ctest-N-full2.log` exit 0 + `.build/logs/ctest-N2.json` exit 0）：总数 **13,665**（不变）；`_NOT_BUILT` **0**；**重名 0**（`uniq -d` 空）；标签分布不变（FAST 13,509 / SLOW 118 / LONG_RUN 5 / tier=platform 6；快速套件人口 13,536）；新前缀名在位（`test_context_checkpoint::` 6 例、`test_recipe_validator::` 9 例）。

## FAST_SUITE 认证节（R2/C2 — 认证运行 #1/2）

**运行**：2027-01-02 11:53:36 → 13:29:13（墙钟 95.6 min；脚本 `wall_sec` = 5735.68 s ≤ 150 min 包线）。
**命令**：`QT_QPA_PLATFORM=offscreen CTEST_PARALLEL_LEVEL=1 python3 scripts/dev/run_fast_suite.py`（默认：分块 200、`-j1 --timeout 600 --output-on-failure`、`-LE SLOW|LONG_RUN|tier=platform`）。
**基点**：`origin/master` = `5dcd616996` + 本 track 提交（`8ebb93d803` slots 两 TU 修复、`8161440462` TEST_PREFIX 发现期修复、文档提交）；认证运行前工作树干净（`git status --porcelain` 空）。
**退出码**：`SUITE_EXIT=1`（红套件：37 条失败——这是认证的目的；`.build/logs/fast-suite-cert.exit`）。

### 五计数（summary.json：`.build/linux-dev/build-logs/fast-suite/summary.json`；复证运行前已备份为 `fast-suite-cert1/`，`diff -rq` 逐字节一致——审查 #1 P3 备注）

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

**续跑构建结果**：`BUILD_EXIT=0`，[10750/10750] 全部完成，**0 error / 0 FAILED**，耗时 **1:30:36.97**（9607.54s user / 210% cpu）。累计全量构建耗时 = 37:07.81 + 1:30:36.97 = **2:07:44.78（127.7 min ≤ 180 min 包线）**。两次构建合计覆盖全部 12,323 个 ninja 步（首跑 1575 步 + 续跑 10750 步 ≈ 12325，含两 TU 重编）。资源峰值（build2 采样，`.build/logs/resource-log-build2.csv`）：mem 峰值 **31.1%**、load1 峰值 **10.55**——降档线（70% / 24）从未触发，全程 `-j2`。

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


## OUT_OF_SCOPE

（空——无范围外发现时保持为空）

## R3–R6 失败封闭处置（37 条）

**流程**：认证运行（5dcd616996+track 提交）→ rebase 到 `579f062b28`（#3054/#3055/#3056）→ 增量重建（26:37.48 exit 0）→ 逐条归因 → 处置 → 定向重建 → 复跑 37 条选择（`ctest -N -R <regex>` = **37** 匹配，无多无漏）。定向复跑 1（第一轮处置后）23/37 过；定向复跑 2（第二轮处置后）**34/37 过**，剩 3 条均为 `deferred-owned-by-3057`（#2/#8/#35）。

### 处置总表（37 条）

| # | 失败用例（chunk） | 处置 | 根因与修改 | 定向复验 |
| --- | --- | --- | --- | --- |
| 6,7,9,10,11,14,36 | 簇 A：7 条 SIGSEGV（search_tools：`Capability ranking…`/`MCP Server tests`/`Every projected meta…`/`AgentToolCatalog: Search Capabilities`/`Spatial Scientist Benchmark suite`/`Product host excludes…`/`test_a1_w2::AG3-02-F12…`） | **closed-as-passing** | 构建产物损坏：`agent_tool_catalog.cpp.o` 单字节翻转（`48 89 d6`→`58 89 d6`：`mov %rdx,%rsi` 变 `pop %rax` + 32 位截断）→ `searchTools` 的 `stable_sort` move 段 SIGSEGV。重编（ccache 好条目 + `CCACHE_DISABLE=1` 复证）→ bad=0 good=1 → relink → 原崩溃用例全过 | 7/7 通过（复跑 1、2） |
| 16,17,22,23,32,33 | 簇 B：6 条 mission runtime last-good 恢复 | **fixed-test** | #3053（ad507c5c9b）有意改契约（"An empty project XML does not adopt .last-good"）：`loadMissionRuntime` 的 last-good 回退加 `xmlSupplied` 门。6 条测试传空 `QDomDocument` → 改传非空 `QDomDocument("qgis")` 保留恢复断言 + 每条加"空 doc 不采纳 last-good"新契约钉 + 新增 1 条独立契约用例（`an empty project document does not adopt the last-good snapshot (#3053)`） | 7/7 通过（复跑 1、2） |
| 12 | `Production writeBandWindow rejects an invalid band after a valid write` | **fixed-fixture** | #3050（EN-07-F09）给 `GdalDatasetWrapper::create` 加 staged 发布（fsync+rename 真实 FS）→ `/vsimem` 目标无法 publish。夹具改 `QTemporaryDir` 真实路径（保留并发隔离） | 通过（复跑 1、2） |
| 15,21 | `committed census snapshot byte-matches…` / `committed snapshots equal…` | **fixed-derived** | 生成器（census builder）新增 `gradeLiteral`/`gradeOverride`/`schemaGrade` 字段而 committed 快照未再生成。`contract_inventory --source-root . --census-out data/contracts/determinism_census.snap.json` 再生成（197 条；`--census-check` exit 0） | 2/2 通过 |
| 24 | `teaching_cockpit_smoke: smoke: lab operator params pass the runtime registry validator` | **fixed-source**（真实产品缺陷） | `referenceInputSchemaProps` 的 inline `refs` schema 只有 `"type":"array"` 无 `items` → adapter 默认 `itemType=String` → 运行时校验器拒绝 `rs:sam_classify` 的嵌套数组 refs（lab10 新 params）。修：schema 补 `"items":{"type":"array"}`（经 X-AG-06 `typeStringToDataType("array")`→`Any`）；另 `checked` 普查 19→28（#3050 给 lab9/lab10 加 params） | 通过（复跑 2；复跑 1 时仍卡 19 计数） |
| 4 | `test_io_fabric_replay_11::offline misses are honest, corrupted chunks are misses, expiry is controlled` | **fixed-source**（真实产品缺陷） | #3050 的 `g_verifiedChunks` sha256 证明缓存以秒级 `st_mtime`+size 为键 → 同秒内同尺寸原地篡改命中缓存、跳过 sha256 复验。修：`fileMtimeNanoseconds()`（POSIX `st_mtim` 纳秒 / macOS `st_mtimespec` / Windows 秒级保持） | 通过（复跑 2） |
| 1 | `test_io_products::generic rasters take only declared metadata; unknown adapters fail structured` | **fixed-test** | #3050 新增 Sentinel-3 SAFE 族识别（"Import preflight recognizes additional published satellite packages"）→ `detectProductKind(S3A…/manifest.safe)` = `Sentinel3Safe`（非 GenericRaster）。oracle 更新 | 通过（复跑 2） |
| 3 | `test_io_range_cache::concurrent readers of one resource share the origin fetch` | **fixed-test** | #3050 短读延长到块边界（`fetchStart+blockSize`，块整存）→ 4 个 128×128 tile（跨 5 块）实测 330744 B（原界 4 块+32K=288K）。界更新为 5 块+32K（仍 ≪ 无去重 ~1.3 MB） | 通过（复跑 2） |
| 5 | `test_io_fabric_plan::prefetch pulls REAL origin bytes through the range cache and honors a byte budget` | **fixed-test** | #3050 块整存后，~18 KB 夹具在默认 64 KB 块下一次 metadata open 即整文件缓存 → prefetch 全 cache-hit。夹具 install 改 `blockSize=4096`（多块）；默认预算下实际拉取 ~12.7 KB < 16 KB 预算 → `budgetExhausted == false`（预算跳过由 starved 运行覆盖） | 通过（复跑 2） |
| 18 | `test_geometric_agent_tools - multimodal_register refuses a flat pair instead of guessing` | **fixed-test** | #3052 把 `multimodalRegister` 的 `envelope(true,…)` 改为 `envelope(trustworthy,…)`（"false tool successes no longer publish a bad result"）→ 拒绝时 `success=false`。oracle 更新 | 通过（复跑 1、2） |
| 19 | `Scheduler-forming constructs are frozen to the audited allowlist` | **fixed-test** | 新 scheduler 构造需补冻结 allowlist：#3050 `product_import_dialog.cpp`、#3052 `temporal_analysis_dialog.cpp`、#3053 `workspace_browser_panel.cpp`（QtConcurrent::run + QFutureWatcher）；#3054 `autosave_writer.{cpp,h}`（专用 std::thread，ADR 0226） | 通过（复跑 2） |
| 20 | `Chunked Operator Parity: Pipeline vs Resumable Execution Modes` | **fixed-test** | #3050 契约：非空 `resumeStateBase` 是 resume 请求 → 强制 Resumable。pipeline 跑法不再传 `resumeStateBase`（`removeMember`） | 通过（复跑 2） |
| 25 | `test_r25_d_result_open_link::result-open surfaces route through the kind-inferring seam` | **fixed-test** | #3053 把 result-open 连接从成员指针改为 lambda（`if (!loadDataLayer(path)) statusBar()->showMessage(...)`）。三处源码钉更新为带守卫的 lambda 形态 | 通过（复跑 1、2） |
| 26,27 | `swarm fix OPS-R1-2: apply_mask / post_classification_change fails truthfully on a close-time flush failure…` | **fixed-test** | #3050 staged `create()` 内部 `closeDatasetFailClosed()` → 预置 close-flush 故障在 create 触发 → 抛 `FileNotWritable`(2002)（旧 oracle 钉末段 `GdalError`(3000)）。oracle 更新为 `FileNotWritable` + 消息含 `close-time flush failure` | 2/2 通过（复跑 1、2） |
| 28,29,30,31 | 4 条 already_published claim 测试（r29_t02 / r33_t04 ×2 / r30_t04） | **fixed-test** | #3050 默认运行模式从 Resumable 降为 Pipeline（"only an explicit resumable mode or a resume base keeps the checkpointed run"）→ 未显式请求 resumable 时无 `.published` 命中。4 条测试 helper/调用显式 `executionMode="resumable"` | 4/4 通过（复跑 2） |
| 34 | `Spectral curves: band NoData is not folded into class means [F-S-app-classification-02-02]` | **fixed-test** | #3050/UI3-01-F12 契约：无有效样本 band 报 NaN（"no measurement"），非假零。oracle 更新 `std::isnan` | 通过（复跑 2） |
| 37 | `r23_e_merge_registration_integrity` | **closed-as-passing** | base-drift：#3054/#3055 在 master 新增 `test_autosave_background`/`test_raster_histogram_page`，认证树（5dcd616996）缺失 → 伪红。rebase 后通过 | 通过（复跑 1、2） |
| 13 | `test_contract_rulings_w1_wms::EN-20-F11: an oversized GetFeatureInfo answer is aborted at the receive-stage cap` | **flaky-contained** | 认证时（宿主加载其它会话构建）服务器发出 102 MiB > 64 MiB+8 MiB 界；2 次定向复跑 + 5×隔离 + 5×整二进制（`flaky-contained` 取证：`.build/logs/flaky-en20f11-5x5.txt`，隔离 5/5 通过 60.6–61.2s，整二进制 5/5 通过 18 assertions/2 cases）均通过，未复现；源码零改动（无串行/sleep/超时改动） | 5+5 通过 |
| 2,8,35 | `test_io_product_registry::Sentinel-3 SAFE, DIMAP and VIIRS register as their own families` / `test_mcp_http_network_posture::per-origin connection slots…` / `test_processing_swarm_w4_47::W4-47…` | **deferred-owned-by-3057** | 均落在开放 PR #3057（`zcode/landing-verify-uncompiled-merges-202701`）文件：`src/geospatial/products/product_registry.cpp`（Sentinel3 platform 修复）、`tests/test_mcp_http_network_posture.cpp`（还原竞态改写）、`tests/test_processing_swarm_w4_47.cpp`（needle 更新） | 仍红（归属 #3057） |

**计数**：closed-as-passing 8（簇 A 7 + #37）· flaky-contained 1（#13）· fixed-test 20（簇 B 6 + #1/#3/#5/#18/#19/#20/#25/#26/#27/#28/#29/#30/#31/#34 = 20）· fixed-source 2（#4、#24）· fixed-fixture 1（#12）· fixed-derived 2（#15/#21）· deferred-owned-by-3057 3（#2/#8/#35）。合计 8+1+20+2+1+2+3 = 37。**deferred + flaky = 4 ≤ 18.5（37 之半）**；改跳过的条数 = 0。

### 突变检查记录（gate 4：源码临时回退/突变 → 测试失败 → 还原 → 通过）

| 项 | 覆盖用例 | 源码突变（临时） | 突变结果 | 还原结果 |
| --- | --- | --- | --- | --- |
| M1 | 簇 B 6 条 + 新钉 | `mission_runtime_store.cpp` 去掉 `xmlSupplied &&`（回退 #3053） | 7 条全失败（store 2+2+5 assertions；persist 2+2；sidecar 2+2） | `git checkout` + 重建 → 7/7 通过 |
| M2 | #25 | `main_window_docks.cpp` jobPanel lambda → 旧成员指针连接 | `test_r25_d_result_open_link` 失败（1/1） | 还原 → 通过（13 assertions） |
| M3 | #19 | allowlist 删 `src/app/session/autosave_writer.cpp` | `test_execution_authority_11` 失败（NEW scheduler…） | 还原 → 通过（4 assertions） |
| M4 | #26/#27 | apply_mask/post_classification_change 的 create 失败码 `FileNotWritable`→`GdalError` | 2 条失败（3000 != 2002） | 还原 → 通过（19 assertions） |
| M5 | #18 | `geometric_tool.cpp` `envelope(trustworthy,…)`→`envelope(true,…)` | 失败（test_geometric_agent_tools:350） | 还原 → 通过（6 assertions） |
| M6 | #34 | `qgsclassificationmainwindow.cpp` NaN 分支→0.0 | 失败（CHECK std::isnan） | 还原 → 通过 |
| M7 | #1 | `product_adapters.cpp` detectProductKind Sentinel-3 分支禁用 | 失败（33 == 5） | 还原 → 通过 |
| M8 | #20 + #28–31 | `resumable_tile_run.cpp` `writeMarker()` 提前 return | 5/5 失败（0% passed） | 还原 → 5/5 通过 |
| M9a | #3 | `range_cache.cpp` 两处 dedup tryServe 禁用 | 失败（fetched 991466 超界、dedup_hits=0） | 还原 → 通过 |
| M9b | #5 | `prefetch.cpp` 预算跳过检查禁用 | 失败（skippedBudget/budgetExhausted） | 还原 → 通过 |
| M10 | #1746（复证新红 fixed-test） | `qgsclassificationmainwindow.cpp` 在 `m_pendingClassMerge = {};` 与 `Post-processing failed: %1` 之间插入 `setClassDefs( /* M10 mutation */ );` 文本（源码扫描测试运行时读取源文件） | 失败（test_r27_t04_classification_orphan:211 CHECK setClassDefs < 0） | 还原 → Passed |

## R7 复证准备 — 修复后发现期复核

`ctest -N`（`.build/logs/ctest-N-full3.log` exit 0 + `ctest-N3.json` exit 0）：总数 **13,686**（13,685 + 1 条新增 #3053 契约钉用例）；`_NOT_BUILT` **0**；重名 **0**；标签 FAST 13,530 / SLOW 118 / LONG_RUN 5 / tier=platform 6；快速套件人口 **13,557**。
复证全量 #2/2：`python3 scripts/dev/run_fast_suite.py --log-root .build/linux-dev/build-logs/fast-suite-cert2`（认证 #1 产物已备份 `fast-suite-cert1`），独占（前后 pgrep 证据：`.build/logs/cert2-pgrep-before.txt` / `cert2-pgrep-after.txt`）。结果见下方「FAST_SUITE 复证节（R7/C4 — 复证运行 #2/2）」与「终态定向复验」节。

## FAST_SUITE 复证节（R7/C4 — 复证运行 #2/2）

**运行**：2027-01-02 15:23:53 → 16:54:47（墙钟 90.9 min；脚本 `wall_sec` = 5452.76 s ≤ 150 min 包线）。
**命令**：`QT_QPA_PLATFORM=offscreen CTEST_PARALLEL_LEVEL=1 python3 scripts/dev/run_fast_suite.py --log-root .build/linux-dev/build-logs/fast-suite-cert2`（认证 #1 产物已备份 `fast-suite-cert1`）。
**基点**：`origin/master` = `579f062b28` + track 提交（`78bdb9c609` R3 处置 + `ace45d0435` 派生再生成/#4 钉 + 文档提交）；修复后发现期：13,686 用例、`_NOT_BUILT` 0、重名 0、FAST 13,530 / SLOW 118 / LONG_RUN 5 / tier=platform 6（快速人口 13,557）。
**退出码**：`SUITE_EXIT=1`（8 条失败）。
**独占**：运行前（`.build/logs/cert2-pgrep-before.txt`，15:23:53）与运行后（`cert2-pgrep-after.txt`，16:54:47）`pgrep ctest/ninja/cmake` 全部无命中（rc=1/1/1）。

| 项 | 值 |
| --- | --- |
| 总数 | **13,557** |
| passed | **13,509** |
| failed | **8** |
| skipped | **40** |
| not run | **0** |
| killed chunks | 0（68 块） |
| test_name_coverage | true |

**名单 vs 日志实名（cert2 独立核验）**：独立核验脚本 `python3 .build/logs/tools/verify_fast_suite.py .build/linux-dev/build-logs/fast-suite-cert2` → `INDEPENDENT COUNTS: total=13557 passed=13509 failed=8 skipped=40 not_run=0 unknown=0; chunks parsed: 68; problems: 0`（`.build/linux-dev/build-logs/fast-suite-cert2/verify-report.json`）；另由只读子代理 #1 独立复算复核（REVIEW_LOG）。

**8 条失败及处置**（详见 PR_BODY 复证节）：
1. `test_io_product_registry::Sentinel-3 SAFE, DIMAP and VIIRS register as their own families` — deferred-owned-by-3057（#3057 已合入 → rebase 后定向复验）
2. `test_mcp_http_network_posture::per-origin connection slots…` — deferred-owned-by-3057（同上）
3. `D8 drift: derived sidecar fields match live descriptors` — #24 schema 修复的派生漂移 → `capability_knowledge_tool gen-meta` 再生成（157 sidecars，9 变更）→ fixed-derived
4. `Classification: merge rollback keeps class definitions (source contract, #1746)` — #3056 新 invalid-layer 消息致 `indexOf` 取错 → 钉精确到 `Post-processing failed: %1` → fixed-test
5. `knowledge_drift::knowledge pages document only schema-declared parameters (#2317)` — 同上派生漂移 → `gen-pages` 再生成（3 页）→ fixed-derived
6. `environment stamping is structural and the target-scan finaliser stays last` — #3055 注册追加在 finaliser 后；master 已由 `d9bb0d257b` 修复 → rebase 后自愈 → closed-as-passing
7. `test_processing_swarm_w4_47::W4-47…` — deferred-owned-by-3057（同上）
8. `r23_e_merge_registration_integrity` — 运行期间 master 前进（#3057 新增 `test_affected_targets`、#3058 新增 `test_mcp_http_headless_execution`）→ base-drift → rebase 后通过 → closed-as-passing

**终态 rebase**：复证运行期间 `origin/master` 前进到 `72375aab77`（#3057 合入 08:10Z + #3058 mcp-http track 合入）→ rebase（`.gitignore` 冲突合并两侧白名单）→ 增量重建 exit 0（23:17.58）→ 定向复验（41 条选择 = 37 原失败 + 4 条复证新红；`ctest -N -R <regex>` = **41** 匹配）：结果见下节。

## 终态定向复验（rebase `72375aab77` 后）

命令：`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R "$(cat /tmp/fail41_regex.txt)" -j1 --output-on-failure`（41 条选择 = 37 原失败 + 4 条复证新红；先 `ctest -N -R` = **41** 匹配，无多无漏）。
结果（`/tmp/ctest41_run.log`）：**100% tests passed out of 41**（158.99 s）。
- 37 条原失败全部转绿（含 3 条 deferred-3057：#3057 已合入 → product_registry / mcp_http_network_posture / w4_47 修复随 master 落地）。
- 4 条复证新红全部转绿：D8 drift + knowledge_drift（gen-meta/gen-pages 再生成）；#1746 merge rollback 钉（`Post-processing failed: %1`）；environment stamping（master `d9bb0d257b` 修复随 rebase 落地）。
- `r23_e_merge_registration_integrity` 转绿（rebase 后树含 #3057/#3058 新注册）。

### 突变检查命令与输出摘要（M1–M9b）

| 项 | 突变操作（临时） | 重建 | 突变运行输出（失败） | 还原结果 |
| --- | --- | --- | --- | --- |
| M1 | `sed` 去掉 `xmlSupplied &&`（mission_runtime_store.cpp:196，回退 #3053） | ninja test_mission_runtime_store test_mission_runtime_persistence test_r33_t05_sidecar_recovery | store 2+2+5 failed；persist 2+2 failed；sidecar 2 failed（7 条全失败） | git checkout + ninja → ctest -R 7/7 passed |
| M2 | main_window_docks.cpp jobPanel connect lambda→成员指针 | ninja test_r25_d_result_open_link | 1 failed（12/11 assertions） | restore → All tests passed (13 assertions) |
| M3 | allowlist 删 `src/app/session/autosave_writer.cpp` | ninja test_execution_authority_11 | NEW scheduler-forming construct …；1 failed | restore → All tests passed (4 assertions) |
| M4 | FileNotWritable→GdalError（apply_mask + post_classification_change） | ninja test_swarm_fix_ops_rs | 3000 != 2002（×2） | restore → All tests passed (19 assertions) |
| M5 | geometric_tool `envelope(trustworthy,…)`→`envelope(true,…)` | ninja test_geometric_agent_tools | test_geometric_agent_tools:350 FAILED | restore → All tests passed (6 assertions) |
| M6 | qgsclassificationmainwindow NaN 分支→0.0 | ninja test_app_swarm_w1_09 | CHECK std::isnan FAILED | restore → Passed |
| M7 | product_adapters.cpp detectProductKind Sentinel-3 分支 `false &&` | ninja test_io_products | 33 == 5（期望 Sentinel3Safe 失败） | restore → Passed |
| M8 | resumable_tile_run.cpp `writeMarker()` 提前 return | ninja 4 测试目标 | 5/5 failed（0% passed） | restore → 5/5 passed |
| M9a | range_cache.cpp 两处 dedup tryServe `false &&` | ninja test_io_range_cache | fetched 991466 超界、dedup_hits=0 → Failed | restore → Passed |
| M9b | prefetch.cpp 预算跳过检查 `false &&` | ninja test_io_fabric_plan | skippedBudget/budgetExhausted FAILED | restore → Passed |
| M10 | qgsclassificationmainwindow.cpp 在 pending merge 清除与 `Post-processing failed: %1` 之间插入 `setClassDefs( /* M10 mutation */ );` 文本 | 无需重建（源码扫描测试运行时读源文件） | test_r27_t04_classification_orphan:211 FAILED（setClassDefs 检查） | restore → Passed |

## 门禁与存在性断言（runbook 步骤 5）

- **存在性断言**（`docs/agents/goal-template.md` 两条命令，输入含本 GOAL.md）：两条命令输出均为空（exit 0）→ PASS。
- **`bash scripts/local-gate.sh --fast`**：**GATE_EXIT=0**（`.build/logs/local-gate-fast.exit`；日志 `.build/logs/local-gate-fast.log`）。摘要：
  - configure PASS · build PASS · ctest PASS（matched 265 test(s)）· node PASS（tests 183 / pass 168 / fail 0 / skipped 15）· translations PASS · words PASS · github PASS
  - `exit=0 (0 all passed / 1 failures / 2 usage)`

## 关键原始日志归档（.build/logs/archive/）

`ctest37_N.log` / `ctest37_run.log`（定向复跑 1：23/37）· `ctest37_run2.log`（定向复跑 2：34/37）· `ctest41_N.log` / `ctest41_run.log`（终态 41/41）· `m1..m9b_*_build.log` / `m8_result.txt`（突变检查）· `gdb_disasm.txt` / `gdb_bytes.txt`（簇 A gdb 栈与字节）。本目录位于 `.build/`（gitignored，本地留存）。

### 最终树 local-gate 复跑（Phase 6 复核修正后，commit 686359f5dd）

`bash scripts/local-gate.sh --fast` → **GATE_EXIT=0**（`.build/logs/local-gate-fast.exit`；日志 `.build/logs/local-gate-fast.log`；首轮日志备份 `local-gate-fast-1.log`）。摘要：configure PASS · build PASS · ctest PASS（matched 265 test(s)）· node PASS（tests 183 / pass 168 / fail 0 / skipped 15）· translations PASS · words PASS · github PASS；`exit=0 (0 all passed / 1 failures / 2 usage)`。

## Push 与 PR（runbook 步骤 6–7）

- `git push -u origin zcode/master-full-suite-certification-202701`：成功（新分支创建 + 跟踪设置；未读取任何检查状态）。
- `gh pr create --base master --head zcode/master-full-suite-certification-202701 --title "test: 主干全量认证 2027-01 —— 全量构建、一次全量快速套件与失败的封闭处置" --body-file .planning/master-full-suite-certification-202701/PR_BODY.md` → **PR #3059**（https://github.com/WindWang2/exp-rs/pull/3059）。**未合并；未读取 PR 检查状态。**
