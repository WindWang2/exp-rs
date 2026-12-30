# REVIEW_LOG — fast-suite-last-nine-202612

三份只读子代理审查（GOAL 规定名额 ≤3，各一职，不派生子代理）。格式照 #3016/#3019 先例。

## 审查 #2 —— 内循环对抗审查（补丁级）

- 审查者：只读子代理（Explore），对 `cmake/SicnuCatchAddTests.cmake`、`scripts/dev/check_source_pin_impact.py` + 单测、`scripts/local-gate.sh`、`tests/test_catch_discovery_concurrency.sh` + 注册、六条测试侧修复与两处产品侧修复做对抗审查。快照：wrapper md5 `417223c9…` @11:01:26。
- 审查者结论：**P0 = 0，P1 = 2**；五块补丁均无 oracle 减弱（逐条核对 needle 强度、obia 门闩生命周期、band_tools、download_center 修复）。
- 审查者独立核实为干净的点：CTEST_FILE 双传（实值 + 空）下锁扫描与重定向取同一值；只有降级路径会非原子地写真实注册表；两种模式下印章恰出现一次；`.inflight`/`.tmp.*`/`.lock` 永不被 include；`IS_NEWER_THAN` 与 rename 的 mtime 语义安全；占位暂存名每调用唯一；local-gate 的两处 hunk 全在 step 3 内、并入先于 `ctest -N -R` 与空选择守卫、`set -u` 安全、PASS 撤销不可绕过；harness 的临时目录不会跨 track 冲突、删除模式不会误删；checker 的字面量扫描在本树无漏报（对 46 个含 `'"'` 字面或串内 `/*` 的文件做词法级比对，0 漏）、转义对 CMake 4.5.2 正则引擎有效、已删除的被钉文件计入。

| # | 级别 | 文件:行 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 2-1 | P1 | `scripts/dev/check_source_pin_impact.py` `pinned_paths_in` | `#include "…"` 行被计为钉住：2535 对里 668 对仅由 include 产生；`data/raster/gdal_dataset_wrapper.h` 一个文件就有 178 个钉住源，片段约 144 KB，超过 Linux `MAX_ARG_STRLEN`（131072）→ `ctest -N -R` 以 E2BIG 失败并显示误导性的"registry unavailable"；且 `--fast` 树里这些目标基本未构建，改一个核心头文件就变成约 178 个 `*_NOT_BUILT` 与一个红门禁 | 扫描前剔除 `#include` 行（`INCLUDE_LINE`），单测 `test_include_lines_are_not_pins`；片段上限 `FRAGMENT_MAX_BYTES = 100_000`，超出时 `--tests` 退出码 4 并点名所属目标（`SELECTION TOO LARGE`），单测 `test_oversized_selection_is_refused_with_targets_named`。复测：1867 对、最大扇入 11（`tests/CMakeLists.txt`） | fixed |
| 2-2 | P1 | `check_source_pin_impact.py` `changed_files`；`scripts/local-gate.sh` | 变更集只取 `git status`：一旦提交，变更集为空，检查器报告"无钉住影响"，什么都不并入——"提交后跑门禁"恰是 #3016/#3019 的形态，防护在最需要时静默关闭 | `changed_files` 改为工作树状态 **∪** `git diff --name-only <ref>`；门禁传入 `--diff "$(git merge-base HEAD origin/master)"`（解析失败则仅工作树并 `note` 说明）。单测 `test_diff_ref_is_unioned_with_the_working_tree` | fixed |
| 2-3 | P2 | `check_source_pin_impact.py` `main` | `--tests` 模式下"无钉住影响"的提示打到 stdout，被门禁当成正则分支并入：每个干净运行都会多出 `…\|no changed file is pinned by a test` | `--tests` 模式下该提示改走 stderr；单测断言 stdout 为空 | fixed |
| 2-4 | P2 | `check_source_pin_impact.py` `main`；`local-gate.sh` | UNMAPPED 在门禁里不是 fail-closed：`--tests` 无论 unmapped 与否都退出 0；片段为空时报告也不显示 | `--tests` 模式下 unmapped 非空 → 退出码 3；门禁把任何非零退出都计为"未得到可运行的选择"并撤销 ctest PASS、打印报告（60 行）。单测更新为期望 3 | fixed |
| 2-5 | P2 | `tests/test_catch_discovery_concurrency.sh`；EVIDENCE R5 I1 | 已提交版 harness 用 `'^Test #\|^Total Tests'`，而 ctest 缩进了用例行，两份清单都只剩 `Total Tests: N`，所记"清单逐字相同"是空证据；14400 秒预算也未实测 | 主代理在审查返回前已自查发现并重写（允许缩进；串行基线对照；非空与发现点计数断言；扫描整棵构建树）。强版运行结果见 EVIDENCE「并发 harness（强版）」，含实测耗时 | fixed |
| 2-6 | P3 | `cmake/SicnuCatchAddTests.cmake` 重定向循环 vs 首段参数扫描 | 重定向循环跨空值保持武装而首段在空值处解除：`CTEST_FILE "" TEST_DL_PATHS /x` 形态下重定向会命中 `/x` | 改为**按值**重定向（只替换等于 `_SICNU_ctest_file` 的那个参数），并在首段加护栏：全大写关键字的 token 不当作注册表路径 | fixed |
| 2-7 | P3 | `check_source_pin_impact.py` `resolve` | 钉住源既是自己的目标又是别处的次要 TU 时，只解析次要目标 | 候选目标恒含自身 stem：`stem_targets.get(stem, set()) \| {stem}`；单测 `test_source_that_is_its_own_target_and_a_secondary_tu_resolves_both` | fixed |
| 2-8 | P3 | `scripts/local-gate.sh` | 无 python3 时钉住影响被静默跳过，无 note、无 not-executed 行 | 加 `note "pin-impact: not-executed (python3 unavailable) — pinned-test impact NOT evaluated"` | fixed |
| 2-9 | P3 | `scripts/local-gate.sh` | 回显里的字面 `+N` 从未被替换 | 改为 `$(( ${#TEST_REGEX} - 300 ))` | fixed |
| 2-10 | P3 | `tests/test_catch_discovery_concurrency.sh` | `ROUNDS=0` 或非数值会跑零轮并打印 PASS；SIGKILL/信号时 EXIT trap 不执行，临时目录泄漏、两个 `ctest -N` 子进程成孤儿（树本身自愈） | `ROUNDS` 校验为正整数（否则 exit 2）；`trap cleanup EXIT` + `trap 'exit 130' INT` / `'exit 143' TERM`，cleanup 杀掉两个子进程 | fixed |
| 2-11 | P3 | `cmake/SicnuCatchAddTests.cmake` 锁内 upstream `--list-tests` | 锁内的 upstream 探测无超时：二进制若恰在锁内卡死，持锁直到 ctest 进程消亡；同伴等 120 秒后走降级直写（读者可能读到 WRITE 与 APPEND 之间的注册表） | **justified**：wrapper 自身的预探测（锁前，30 秒超时）已拦截确定性卡死的二进制并走占位路径；"间歇性只在第二次卡死"属既有现状（审查者亦注明 "documented status quo"），fcntl 锁保证持有者死亡即释放，不会楔死树。不在本 track 写范围内给 upstream 加超时 | justified |
| 2-V1 | 验证 | 构建树 wrapper 副本 | 需确认配置副本随源刷新 | 已重新配置；固定字符串核对：append-to-scratch ×1、按值重定向 ×1、`stage_id` ×3、关键字护栏 ×1 | verified |
| 2-V2 | 验证 | 降级 WARNING 是否非致命 | 需运行验证 | 外部持锁 + `SICNU_CATCH_DISCOVERY_LOCK_TIMEOUT=1 ctest -N`：`CMake Warning … discovery lock not acquired within 1s (Timeout reached)`，ctest exit 0，`Total Tests: 2031` 前后一致，注册表照常再生成且带印章 | verified |

### 审查 #2 增量审查（delta）

- 审查者：同一只读子代理（上下文延续），对主代理自查修正后的 wrapper（占位暂存名每调用唯一、追加到 scratch 再改名、按值重定向 + 全大写关键字护栏）做增量对抗审查。
- 审查者结论：**P0 = 0，P1 = 0，P2 = 0，P3 = 3**。

| # | 级别 | 文件:行 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 2-D1 | P3 | `cmake/SicnuCatchAddTests.cmake` 发布回退 | 改名被拒时的就地回退由 `file(READ)` + `file(WRITE)` 组成，两者失败都抛致命 CMake 错误——而 wrapper 跑在 ctest 的 include 处理里，致命错误会中止整次运行（比"注册表没写上"严重得多） | 回退改 `file(COPY_FILE … RESULT)`，不抛；`CMAKE_VERSION VERSION_LESS 3.21` 守卫保留（仓库声明下限 3.20，`RESULT`/`COPY_FILE` 需 3.21）。独立探针五分支全部非致命（见 EVIDENCE §3） | fixed |
| 2-D2 | P3 | 同上 | 就地写在并发读者面前仍是"先截断再写"——恰是 I1 要消除的窗口，只是概率更低 | 仅当目标**不存在**（首次发布）才就地写；目标**已存在**（改名被拒）则删除暂存、保留上一份完整注册表并告警 `the previous complete registry stays in place`；目标若是目录则拒绝发布并保留暂存 | fixed |
| 2-D3 | P3 | `tests/test_buildcitests_swarm_w6b_17.cpp` | 可选：为锁超时降级路径再加一枚钉 | **declined**：每枚钉都是一处新的漂移面（#3016/#3019 的形态）；降级路径已有运行时实证（2-V2） | declined |

### 审查 #2 第二次增量（`_sicnu_publish` 助手 + w6b_17 再钉）

- 审查者：同一只读子代理，只审两处新改动（助手及其两处调用；w6b_17 由 2 条到 5 条的再钉）。快照：wrapper md5 `fc10a811…` @11:45:15（359 行）、`test_buildcitests_swarm_w6b_17.cpp` md5 `53b78e81…` @11:37:59。审查者未访问 `.build/`（审查 #1 当时占用构建树）。
- 审查者结论：**P0 = 0，P1 = 0，P2 = 0，P3 = 3**。
- 审查者独立核实为干净的点：助手内部（CMake ≥ 3.21）无任何抛致命错误的路径——用真实助手文本驱动三条失败分支，全部只出 WARNING 并继续；`IS_DIRECTORY` 先于 `EXISTS` 的顺序正确（`EXISTS` 对目录也为真）；五条路径的暂存去留正确；`VERSION_LESS 3.21` 守卫与顶层 `cmake_minimum_required(3.20)` 一致（presets 要求 3.25，该分支实际不可达）；占位路径暂存名每调用唯一；锁内路径仍是"追加印章 → 一次改名"；助手所有分支正常返回，锁总会释放；五枚 needle 对当前 wrapper 逐字命中。

| # | 级别 | 文件:行 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 2-E1 | P3 | `tests/test_buildcitests_swarm_w6b_17.cpp:40-44` | 原钉的反向断言 `file(WRITE "${_ctest_file}" ${_placeholder_script})`（直接 + 未加引号）没有带进新 5 条。审查者以内存突变证明：保留暂存发布、另加一行直接未加引号写（M2）→ 5 条全过——oracle 相对原钉有一个缺口 | 原样加回作第 6 条（直接/暂存 × 加引号/未加引号四种形态现在全部覆盖）。主代理内存复核：基线 6/6 pass；M2 → 第 4 条 FAIL；M1（直接未加引号替换暂存发布）→ 第 4、5 条 FAIL；改 `_sicnu_publish_rc` 名 → 第 6 条 FAIL | fixed |
| 2-E2 | P3 | `tests/test_buildcitests_swarm_w6b_17.cpp:43-44` | 钉绑在实现标识符上（`.tmp.`、`_SICNU_stage_id`、`_sicnu_publish_rc`、`${FROM}`、`${TO}`），改局部变量名就会红；建议改正则级契约钉 | **declined**：字面 needle 是整个源码钉住家族（157 例）的既定写法，本文件只引入 `QDir`/`QFile`/`QString`，正则钉会是独一份的写法；这类漂移的代价恰由工作包 D 在合并前兜住（本 track 已两次实证）。不改 | declined |
| 2-E3 | P3 | `cmake/SicnuCatchAddTests.cmake` `file(LOCK …)` | `RESULT_VARIABLE` 只覆盖超时：锁文件无法创建（注册表目录缺失或不可写）时仍抛致命错误——审查者更正了自己上轮"带 RESULT_VARIABLE 即非致命"的说法。可达性：此时 upstream 写注册表同样会抛，属 I1 之前的同类；健康树里不可达 | 在 `file(LOCK)` 前补注释写明"锁创建失败会抛，与 I1 之前同类，不另设降级路径"（仅注释；wrapper md5 `fc10a811…` → `419da681…`，差异为该 4 行注释） | fixed |

审查者另列"助手之外仍可能抛致命错误"的清单，均为既有同类、不在本 track 写范围内：`< 3.21` 的裸 `file(RENAME)`（已在案）、`FATAL_ERROR "no CTEST_FILE"`、暂存 `file(WRITE)`、`file(APPEND)`、首次发布失败后生成片段的无条件 `include`（其前的 WARNING 可见）。

## 审查 #1 —— Phase 0 基线审计复核（九条独立复现 + 四条源码钉住材料核对）

- 审查者：只读子代理（Explore），八项职责：九条独立复现（`ctest -N` 匹配数 + 运行）；四条源码钉住的提交归属、新 needle 逐字存在与测试 diff 强度；条 3 的根因与修复核对；i18n 棘轮与上限核对；条 9 门闩的共享状态/生命周期与隔离复跑；I2/I3 实物核对；过程如实性与 gate-9 正则；检查器单测/报告/harness 注册。快照：HEAD `424b4c1c8b`，merge-base = `08653f39d8`；ctest 数字取自审查者 11:34–11:46 的运行记录（`.build/linux-dev`，`QT_QPA_PLATFORM=offscreen`，`-j1`）。
- 审查者结论：**P0 = 0，P1 = 1，P2 = 2，P3 = 4**；"不实或夸大"仅 1-1、1-2、1-4 三处。
- 审查者独立核实为干净的点：11 个片段匹配数（十条为 1，`test_faultlab_params_r8::` 为 5）且全部 100% passed、无失败断言；四条源码钉住的新 needle 逐字存在（条 1 `:403/:409/:417`、条 5 `:595/:1092`、条 6 `:386/:392`、条 7 `:130/:221/:295`）、旧 needle 全部不存在；四个测试 diff 无 CHECK 删除或减弱、无用例跳过、无放宽为文件存在（条 1 CHECK 5→7、条 5 净 0 且 `>= 2` 不变、条 6 5→6 且两条 `CHECK_FALSE` 保留）；PR 归属以 first-parent 合并提交 + `merge-base --is-ancestor` 核实（#3011 含 `13300e82aa`/`0cac8a4abe`/`08c346f23c`、#3012 含 `bfcdd5cb2a`、#3005 含 `1bc4588754`/`73b8b3657d`、#3007 含 `6cfb85b94f`、#3013 含 `3cd71d0665`/`260ca76b40`）；条 3：`65bd085a00` 只改一行加注释，`260ca76b40` 是旧写法的 pickaxe 唯一命中，正向 SECTION 在旧码下必红（非空洞）；`i18n_string_baseline.json` 零改动、`allow` 仍 20，audit `GATE PASS`（nonui_zh 1034），band_tools.cpp 20/20 且是 `processing/algorithms` 下唯一含中文字面量的文件；条 9：diff 新增行无 sleep/RUN_SERIAL/timeout，`QtConcurrent::run` 走全局池，`isBusy()` 读 `isRunning()`，blocker 同优先级先入队、无 `reserveThread`/`clear`，生命周期无悬垂、无永久阻塞，隔离 5/5 + 整二进制 1/1；30/30 注册表含 `PYTHONDONTWRITEBYTECODE`、`__pycache__` 不存在；`tests/CMakeLists.txt:14390` 已登记；单测 26 OK、检查器报告 157/0/0、harness 注册 1 且在 `SLOW`、`.github` diff 0 文件、EVIDENCE 无全量套件调用、锁超时默认 120、`local-gate.sh` 仅两处 hunk；首版 harness 空证据与修复前红态未复现均已如实记录。

| # | 级别 | 文件:行 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 1-1 | P1 | `BASELINE.md:49,88` · `PR_BODY.md:11` · `docs/development/master-residuals.md:197` · `tests/test_app_wave5_review2739_pins.cpp:98` | 条 1 的"改动提交"归属错误：`3cd71d0665`（#3013）未触碰写入器（该提交及其父提交均为 `QFile out( filePath );`，其 diff 不含 `QSaveFile\|QFile out`）；真实提交是 `13300e82aa`（#3011，UI3-01-F05-F06-F07），提交正文明示 QSaveFile 新契约。裁决 `fixed-test` 成立，但 Phase 0 第 6 步对该条未实际执行（sha 自 #3019/GOAL 沿用未核） | 四处改为 `13300e82aa` / PR #3011 / UI3-01-F05-F06-F07；`GOAL.md:19` 为逐字存档不动，BASELINE 两处记勘误。主代理独立复核：`git log -S'QSaveFile out( filePath );' origin/master -- src/app/dialogs/data_doctor_dialog.cpp` 唯一命中 `13300e82aa`；`3cd71d0665` 与 `13300e82aa` 互不为祖先（并行分支线）。测试注释改后重建重跑 | fixed |
| 1-2 | P2 | `tests/test_processing_swarm_w4_42.cpp:71` · EVIDENCE §1 条 7 · PR_BODY gate 7 | 条 7 的两枚新 needle 在修复前源码 `1bc4588754^` 已存在（:124、:291 Translation 分支）→ 忠实回退 EN-01-F02 后测试仍绿；EVIDENCE 所记突变同时改了 :221 与 :295（后者是 Translation 分支，不是"层级包装"），不构成"回退到旧写法"；"needle 均为收紧或等价"对条 7 不成立。行为侧由 `tests/test_geometric_transform.cpp:310` 守住，故不升 P1 | 采纳审查者的双侧钉：本用例修复前的两枚旧 needle（`lambdaMax / lambdaMin`、`centered source second moments`）改为 `CHECK_FALSE`，加 `CHECK( count("result.conditionNumber = 1.0;") >= 2 )`；突变改为真回退（`git checkout 1bc4588754^ -- <file>` → 失败 → 还原 → 通过）重记 EVIDENCE §1；gate 7 措辞改为"条 7 的 oracle 由单侧变双侧" | fixed |
| 1-3 | P2 | `cmake/SicnuCatchAddTests.cmake` · `tests/test_buildcitests_swarm_w6b_17.cpp` · EVIDENCE §1/§3/§5/§7 | 审计期间树在动：11:34:49 wrapper 改为 `_sicnu_publish`、11:37:59 w6b_17 再钉；HEAD 的 w6b_17 钉在当前树已不存在，旧二进制直跑 `:40 FAILED`（exit 42）。EVIDENCE 的 harness 146 s、157/157、gate ctest 216/216 均早于 wrapper 改动，对最终提交态已过期 | 重建四个被触及的测试目标；在最终 wrapper 上重取 harness、157 例批、`local-gate --fast`（终版数字见 EVIDENCE §3/§5/§7）；占位符随终稿回填 | fixed |
| 1-4 | P3 | `PR_BODY.md:13` | "两条（176 assertions 全绿）"：176 是整二进制 6 例的数字，不是两条回归用例的 | 改为"两条转绿；二进制 176 assertions / 6 cases 全绿" | fixed |
| 1-5 | P3 | `src/processing/algorithms/band_tools.cpp` | 文件计数恰等于上限 20/20（零余量，棘轮设计使然）；3 条用户可见 `errorMessage` 由中文改英文，同文件其余 20 条仍为中文，zh_CN 用户会看到未翻译英文。D-4 已记录 | 登记 follow-up（EVIDENCE §9：整体 tr 包装 + `.ts` 条目，需写范围外文件）；GOAL 自治默认 2 明文规定"把计数降到上限以下"，上限不得提高（gate 7） | justified |
| 1-6 | P3 | `tests/test_preflight.cpp` 用例名 | QUAC 段现钉静态 256/256/1048576，用例名仍为 "actual working sets"；D-6 有意保留名称，断言由 3+1 增至 3+3 且精确化 | 无需动作（改名会改变注册名，与 Mission 表片段脱钩） | justified |
| 1-7 | P3 | `tests/test_obia_main_window.cpp:622-626` | FIFO 论证依赖 QThreadPool 实现（同优先级 FIFO、不插队），不是文档契约；Qt 6.12.1 头文件已核全局池、同优先级、`reportStarted()` 先于入队 | 注释补一句 Qt 版本依据（`Qt 6.12.1 qtconcurrentrunbase.h`）；注释改动后重建并按 gate 3 字面形式（`ctest -R '_ocr_p1_2818'`）重取 10 次 + 整二进制 5 次 | fixed |

## 审查 #3 —— Standards/Spec 审查（AGENTS.md 四准则 + Completion gate 逐条 + 证据正则匹配数）

- 审查者：只读子代理（Explore），审查窗口 12:28–12:48，HEAD 全程 `020251db57`。六项职责：AGENTS.md §1 构建纪律；§3.1–3.4 逐 hunk；§6 / 项目惯例；Completion gate 1–10 逐条（证据位置 + 独立复核 + 判定）；Spec 一致性（硬约束 / 未要求却做了的改动 / 规划文件齐全）；证据完整性（数字交叉核对）。构建树只用于 `ctest -N`。
- 审查者结论：**P0 = 0，P1 = 1，P2 = 5，P3 = 12**。
- 审查者独立核实为干净的点：§1.1–1.4 全部符合（无 build 目录、worktree 开发、无 Junction、`vcpkg.json`/`CMakePresets.json`/顶层 `CMakeLists.txt` 零差、无 FetchContent、无新 ADR、无新构建选项/cache 变量）；§3.2 YAGNI——`_sicnu_publish` 除 3-9 所列分支外均为"新引入的 rename 在 ctest 内抛错"这一确切问题所需，锁 + 重定向 + 印章 + 一次 rename 是 GOAL 自治默认 2 的字面要求；`local-gate.sh` 两处 hunk 全在 step 3 内、`note`/`fail`/`SUMMARY_STATE`/`FAILED_STEPS` 用法与既有一致、`${PIN_IMPACT_DIFF_ARGS[@]+"…"}` 与 `${PIN_IMPACT_FAILED:-0}` `set -u` 安全、`bash -n` 通过；§3.3 外科手术式——`git diff -w --stat` 与普通 stat 仅差 19/19 行必要缩进，旧内联扫描被新扫描取代（孤儿清理正确）；§6——`QStringLiteral`/`QString::fromLatin1`/`qScopeGuard`/`std::make_shared` 与邻近一致，Python 脚本具备 shebang/`from __future__`/类型注解/argparse，harness shell 健壮（`set -u`、trap、`mktemp -d`、`bash -n`）；Completion gate 可独立复核的部分全部 verified（十个片段 `-N` 各 1；harness 注册 1 且 `LABELS ['SLOW']`、`TIMEOUT 14400`；faultlab 5；单测 OK；检查器报告 157/0/0 且 13 条 RESOLVED 去重后 12 个钉住源加总 157；i18n 基线 0 字节且 allow 20；无新增跳过；`.github` 0 文件；EVIDENCE 无全量套件；PR_BODY 含「未使用 CI」；gate-9 grep 0；GOAL 不可判定词 0），需运行的大项标 unverifiable 但记录含命令/退出码/耗时；Spec：`.github/**` 零差、其它 track 的 `.planning/` 零改动、GOAL.md 与首次提交逐字节相同、七个规划文件齐全；数字交叉核对（2031 / 30 / 3-157-0-0 / 216 = 157 + 59 / 12 / 0→5 / 14+120 / 176+6 / 288+11 / 684 / 1037→1034 / allow 20 / 1867 = 2535 − 668）**无互相矛盾的数字**；存在性断言两条命令审查者独立执行均为空。

| # | 级别 | 文件:行 | 发现 | 处置 | 状态 |
| --- | --- | --- | --- | --- | --- |
| 3-1 | P1 | `DECISIONS.md` D-5 vs `cmake/SicnuCatchAddTests.cmake` | D-5 记录的锁超时决策是 (a)"走 `_DISCOVERY_FAILED` 占位路径（单条红）"，备选 (b) FATAL_ERROR；实现取的是未被记录的第三种 (c)：WARNING 后无锁直写。代码注释、EVIDENCE §3、PR_BODY、REVIEW_LOG 2-V2 对 (c) 的描述一致，只有 DECISIONS 是错的——读者会以为超时 → 一条红，实际是告警 + 绿（AGENTS.md §3.1） | 重写 D-5：列出 (a)/(b)/(c) 与取 (c) 的理由（超时成因是同伴持锁做正常工作而非该二进制坏了，(a) 是误报；(b) 违背"一个坏点不拖垮整轮"；(c) 恢复的是 I1 之前的已知竞态面且告警可观测） | fixed |
| 3-2 | P2 | `docs/development/master-residuals.md:203` vs `tests/test_processing_swarm_w4_42.cpp:79-81` | 台账写条 7 钉的是 `result.conditionNumber = lambdaMin > 0.0` 不存在；测试实际钉的是 `lambdaMax / lambdaMin`、`centered source second moments` 不存在 + `= 1.0;` 出现 ≥ 2（该串只在修复前源码）。PR_BODY 与 EVIDENCE 正确，台账是唯一写错的文档 | 台账改为与 PR_BODY 相同的三枚 needle | fixed |
| 3-3 | P2 | `tests/CMakeLists.txt:14386-14389` | I3 登记处注释称"每个其它 `sicnu_discover_tests` 调用都带 TEST_PREFIX"，与事实相反（本文件 914 处单行调用里 600 处不带），且与本 track 自己 EVIDENCE §9"static-lane 普遍缺 `TEST_PREFIX`"矛盾 | 注释改为不含惯例声明的措辞（"这样发现名是 `<binary>::<case>`"） | fixed |
| 3-4 | P2 | `scripts/local-gate.sh` 并入逻辑；`tests/test_source_pin_impact.py` | GOAL 工作包 D 的交付项是"单测覆盖映射与**并入逻辑**"；26 个单测全在 Python 侧，bash 侧的并入、PASS 撤销、`--tests` 旁路无自动化测试（仅端到端门禁覆盖），交付项只完成一半 | 新增 `GateMergeTest`（5 条，沙箱复制门禁 + 假检查器 + PATH 首位假 `ctest` + 带 `origin/master` 的微型仓库，不碰构建树）：片段并入、`--diff <merge-base>`、退出码 3/4/2 撤销 PASS、空片段、显式 `--tests` 旁路。单测 26 → **31 OK**（D-17） | fixed |
| 3-5 | P2 | `EVIDENCE.md` §10 | runbook 第 3 步要求每次提交后粘 `git status --porcelain`；§10 缺 `424b4c1c8b` 与 `020251db57` 两行，最终提交后的状态行仍是占位符 | 补两行（如实写"非空"及内容）；R8 与最终提交后两行随后回填 | fixed |
| 3-6 | P2 | `BASELINE.md` §3.5 | GOAL 写范围条款要求产品源候选集合登记在 BASELINE 且"集合之外不改"；§3.5 只登记了 `download_center_widget.cpp`，被修改的 `band_tools.cpp` 不在表中（GOAL 自治默认 2 点名该文件，PR_BODY 已覆盖，不是越权，但表不完整） | §3.5 补 `band_tools.cpp` 一行（现象/根因/修改，引 D-4） | fixed |
| 3-7 | P3 | `cmake/SicnuCatchAddTests.cmake:242-247` | `SICNU_CATCH_DISCOVERY_LOCK_TIMEOUT` 环境变量覆盖：GOAL 未要求；镜像同文件既有的 `SICNU_CATCH_DISCOVERY_TIMEOUT` 且被 2-V2 用到，不算投机，但 DECISIONS 未提。不是构建选项/cache 变量 | D-5 补一句（用途、与既有探测超时的关系、非构建选项） | fixed |
| 3-8 | P3 | `cmake/SicnuCatchAddTests.cmake:148-159` vs `:221-238` | 同一函数里两段近似相同的 ARGN 扫描（占位路径旧的、锁前新增的），护栏不同；建议把新扫描提到探针块之前并删掉旧的 12 行 | **declined**（D-17）：旧扫描是本 track 之前就存在的代码，只服务探针失败后的占位路径；w6b_17 的钉绑定了该路径的变量名，合并意味着第三次再钉；审查者标注的形态是假想排序 | declined |
| 3-9 | P3 | `cmake/SicnuCatchAddTests.cmake:42-48` | `_sicnu_publish` 的 `IS_DIRECTORY` 分支纯防御（健康树里注册表路径不会是目录）；其余分支具体、非投机 | **justified**（D-17）：POSIX 上改名到目录以 EISDIR 失败，去掉该分支会落入"目标已存在"分支——删除暂存并宣称"上一份完整注册表保留"而"上一份"是目录，告警失准；6 行换一条准确告警 | justified |
| 3-10 | P3 | `scripts/dev/check_source_pin_impact.py:31-40` | 文档串称默认模式"exit 1 when any changed file is pinned"，实际默认模式也会返回 4；`--registry` 缓存分支是 GOAL 未要求的测试缝（local-gate 从不传） | 文档串补默认模式的退出码 4；`--registry` 保留（CLI 单测的注入点，无它则 CLI 用例必须碰构建树） | fixed |
| 3-11 | P3 | `tests/test_source_pin_impact.py:19-20` | 模块导入时从 `scripts/dev` import；不带 `-B` 时会写 `scripts/dev/__pycache__/`——正是 I2 要消除的形态；GOAL gate 6 的字面命令恰无 `-B` | 导入前 `sys.dont_write_bytecode = True`；以字面命令 `python3 -m unittest …` 复核无 `scripts/dev/__pycache__`（unittest 加载器为测试模块自身写的 `tests/__pycache__/` 是 gitignored 的既有行为，所有 `tests/*.py` 同此，已记 EVIDENCE §5） | fixed |
| 3-12 | P3 | `tests/test_obia_main_window.cpp:32` | `#include <memory>` 插在 Qt 头组中间 | 移到独立的标准库组（Qt 组之后、`<gdal.h>` 之前）；重建后 120 assertions / 14 cases 全绿，gate 3 字面形式重取 | fixed |
| 3-13 | P3 | `tests/test_catch_discovery_concurrency.sh:32-35, 48` | `ROUNDS=00` 通过模式守卫却零轮并打印 PASS；`list_names` 先排序，"逐字相同"实为集合相等 | 守卫后加 `[ "$ROUNDS" -lt 1 ] → exit 2`（实测 `00` → exit 2）；注释写明排序后比较是集合相等及其理由 | fixed |
| 3-14 | P3 | `tests/CMakeLists.txt:21175` | harness 登记处注释带计时"146 s"——助手落地前的测量，且会随构建树增长过期 | 去掉秒数 | fixed |
| 3-15 | P3 | `tests/test_app_wave5_review2739_pins.cpp:87`；`BASELINE.md:89` | 条 1 的 TEST_CASE 标题 QFile→QSaveFile 改变了注册名，只记在 BASELINE，不在 DECISIONS；条 2 做了相反选择却记了（1-6） | D-17 补一句（标题陈述已不成立故改；注册片段不含该词，gate 不受影响；条 2 标题仍成立故保留） | fixed |
| 3-16 | P3 | `GOAL.md:7-8` | GOAL 自相矛盾：Read-only 列有 `scripts/dev/check_*.py`，Write scope 又点名新建 `scripts/dev/check_source_pin_impact.py`；"特定条款优先、且只对新文件生效"的解读未记入 DECISIONS | D-17 记一笔（本 track 未改任何既有 `scripts/dev/check_*.py`，diff 只含新文件） | fixed |
| 3-17 | P3 | `EVIDENCE.md:104` | "253 个钉住源 / 1757"中的 1757 无定义 | 以检查器复算后改写：扫描 1757 个测试源、1610 个至少钉住一个文件、1867 对、253 个不同的被钉文件、最大扇入 11 | fixed |
| 3-18 | P3 | `EVIDENCE.md:105, 77-83`；`download_center_widget.cpp:476-484`；`BASELINE.md:219` | (a) "12 assertions in 2 test cases"是 4 钉时的数字，终版 14 断言/6 钉，未标"已被取代"；(b) 终版 124 秒的 harness 运行无日志路径；(c) 产品源注释引用别 track 的决策编号"D-16"，本文件语境不可解；(d) BASELINE 文件末多一空行 | (a) 标注；(b) 补 `/tmp/harness-final.log`；(c) 改为"surfaced by the same change's regression tests once they ran"（该 TU 重建、`test_download_center_restore` 176/6 全绿）；(d) 删空行，`git diff --check` 干净 | fixed |

## 结论

三份审查（#2 含两次增量）全部处置：**P0 = 0；P1 全部 fixed**（2-1、2-2、1-1、3-1）；P2 全部 fixed 或 justified；P3 fixed / justified / declined 均有决策记录（DECISIONS D-10–D-17）。
`grep -cE '\| P0 \||\| P1 \|.*open' REVIEW_LOG.md` → 0
