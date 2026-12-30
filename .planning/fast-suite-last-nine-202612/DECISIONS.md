# DECISIONS — fast-suite-last-nine-202612

unattended 模式：每个"本应询问"的点在此记录选项与所取默认。

## D-1 · 基点前移（2026-12-29）

- 情形：GOAL 写作时 #3019 开放、基点 `8ef6a2daab`；Phase 0 实测 #3019 已合入，origin/master = `08653f39d8`，开放 PR = 0。
- 选项：(a) 停在 8ef6a2daab 建分支、合入后再 rebase；(b) 直接基于 08653f39d8。
- **取 (b)**：GOAL 的 track 定义即 "worktree … off `origin/master`"；#3019 的 16 文件进入无保护区，`master-residuals.md` 可直接追加（其追加许可条件"#3019 合入后"已满足）。风险（#3019 改动与本 track 冲突）由 rebase 节奏覆盖。

## D-2 · 历史查询必须显式 `origin/master`

- 情形：本地 `master` 停在 `8de0c23f44`（落后 origin），不带 revision 的 `git log -S` 会查旧历史得到假空（Case 2 的 EN-10-F16 初查即落此坑）。
- **取**：Phase 0 起一切 `git log/show/grep` 显式带 `origin/master` 或已验证的 SHA。

## D-3 · `git check-ignore -v` 的预期输出形态（runbook 第 2 步）

- 情形：runbook 要求 `git check-ignore -v <GOAL.md>` "无输出（exit 1）"；实际 `-v` 形式在白名单生效时输出命中的 `!` 规则行（exit 0），plain 形式才是"无输出 exit 1"。
- **取**：以 plain 形式为准（`git check-ignore .planning/fast-suite-last-nine-202612/GOAL.md` → exit 1 = 未被忽略 ✓，实测通过）；`-v` 输出一并留档佐证命中白名单规则。runbook 的语义要求（文件不被忽略）满足。

## D-4 · 条 8 棘轮修复形态

- 选项：(a) 3 条新中文串 `QObject::tr(...)` 包装（nonui_zh 23→20，tr_zh_source 0→3 ≤ 292 ✓）；(b) 3 条改英文（nonui_zh 23→20，其余门禁零接触）；(c) 抬高 allow 上限 —— GOAL 明令禁止。
- **取 (b)**，推翻初判 (a)。理由：`check_translation_freshness.py`（:27-30）对"regenerated catalog 含 tracked .ts 没有的消息"直接 FAIL——tr 包装必须同步给 `resources/translations/sicnu_zh_CN.ts` 补条目，而该文件不在本 track 写范围内；且 `src/processing/` 全层除 band_tools.cpp 外**零中文字面量**（英文/ tr 包装是 processing 层既定惯例），band_tools 的 20 条中文是 burn-down 遗留而非惯例。英文改写与惯例一致、不触碰写范围外文件、两个门禁（audit + freshness）均不新增负债。三条译文（R3 执行）：
  - `无法写入输出 NoData 声明。` → `Failed to write the output NoData declaration.`
  - `无法写入输出波段元数据 %1。` → `Failed to write the output band metadata %1.`
  - `无法写入输出数据集元数据 %1。` → `Failed to write the output dataset metadata %1.`

## D-5 · I1 锁超时失败路径（初判 2026-12-29；终判 R5；审查 3-1 更正记录）

- 初判只列了两项并取了 (a)：(a) 超时 → 走既有 `_DISCOVERY_FAILED` 占位路径（ctest 不中断，单条红）；(b) 超时 → FATAL_ERROR（中断整个 ctest）。
- R5 执行时实际取的是**当时未被记录的第三项 (c)**：`message(WARNING … falling back to an unlocked registry write …)` 后照常走 upstream 发现并无锁直写注册表——ctest 不中断、该二进制的用例照常注册，只是并发保护对该文件降级为 I1 之前的既有竞态面。代码注释、EVIDENCE §3、PR_BODY、REVIEW_LOG 2-V2 对 (c) 的描述一致，唯独本条记录与实现相反——审查 3-1 指出，此处更正（AGENTS.md §3.1：每个取舍必须落在本文件）。
- **取 (c) 的理由**：(a) 把"锁没拿到"变成每二进制一条红，而超时的成因是同伴 ctest 正在持锁做正常工作（或刚被 `kill -9`，内核随即释放）——不是该二进制坏了，记 `_DISCOVERY_FAILED` 是误报；(b) 违背 wrapper 的立身原则（一个坏点不拖垮整轮），且超时本身不代表任何人损坏了什么。(c) 恢复的恰是 I1 之前的行为（已知的竞态面，而非未知的失败模式），告警原文点名文件与超时值，可观测。锁为 fcntl 型：持锁进程死亡 OS 自动释放、残留锁文件无害，无需恢复路径。
- 超时预算默认 120 秒；可用环境变量 `SICNU_CATCH_DISCOVERY_LOCK_TIMEOUT`（正整数秒）覆盖——镜像同文件既有的 `SICNU_CATCH_DISCOVERY_TIMEOUT` 探测超时机制，用于验证降级路径与极端慢的宿主；它是运行期环境变量，不是构建选项/cache 变量（审查 3-7）。降级路径的运行时实证见 EVIDENCE §3（外部持锁 + 1 秒超时：仅告警、ctest exit 0、总数不变）。

## D-6 · 条 2 处置类别（初判，R3 执行时复核）

- 归因：`6cfb85b94f`（PR #3007）有意把 QUAC 估计改为 tile-streaming 并移除 `basis` 字段（提交正文明言"truthful QUAC estimate"、 admitted-gate false-reject 修复）。
- **取 `fixed-test`**：断言更新为 256-tile 工作集契约（tileWidth/tileHeight=256、ram=1048576、QUAC==DOS 同型），mosaic 断言不动（现行实现仍 basis=dynamic/512/4194304）。用例名保持不变（注册片段兼容 Completion gate）。

## D-7 · 构建策略：定向 target，不跑全图（2026-12-29 23:35）

- 情形：worktree 首次全图构建 = 28,846 条 ninja 边，-j2 全速估计 4 小时以上；而 `scripts/local-gate.sh --fast` 的 build 步**只构建受影响 target**（`--target …` 白名单，:121-135 注释明言"GOAL wording: build the AFFECTED targets — a full build on the shared host costs hours per track"）。
- 选项：(a) 等全图构建；(b) 定向构建本 track 需要的二进制。
- **取 (b)**：定向构建九条的 8 个 Catch2 二进制 + `capability_knowledge_tool`（条 4 再生成器）；后续每轮修复后仍走同一 preset 的定向 `--target` 重建；local-gate --fast 的 build 步按其自身白名单自足。全图构建不执行（EVIDENCE 如实记录）。资源纪律不变：`CMAKE_BUILD_PARALLEL_LEVEL=2`、load 阈值监控。

## D-8 · 条 9 偶发修复方案（初判，R4 执行时复核）

- 归因：in-flight 窗口 = `QtConcurrent::run`（QThreadPool 全局池）上的 `RsSegmentMap::fromGeoTIFF( bigLabels 4000×4000 )`，时长不确定（热页缓存下毫秒级）；断言 `isBusy()`/三条 admission `-1` 依赖 worker 仍在运行——满套件负载下窗口可能提前关闭。
- 选项：(a) RUN_SERIAL / 加 sleep / 加长等待 —— GOAL 明令禁止；(b) QThreadPool 占位门闩：startRehydrate 前用 N 个阻塞在 QSemaphore 上的任务占满全局池（N = maxThreadCount），worker 必然排队；admission 断言确定性通过后释放信号量，链路照常结算（成功路径 → errorModalCount==0 保持）；(c) FIFO/GDAL 阻塞文件 —— GTiff 需 seek，失败路径触发 error modal，破坏 `errorModalCount()==0` 断言，弃。
- **取 (b)**：纯测试内、产品零改动、无 sleep、确定性；占位任务在 qScopeGuard 中释放/回收，不跨用例泄漏（QtConcurrent 全局池即共享状态本身——该方案消除用例对池调度时序的依赖）。

## D-9 · 条 3 裁决 = `fixed-source`（运行时实证，2026-12-30）

- 定向基线断言原文：`tests/test_download_center_restore.cpp:391 REQUIRE_FALSE( QFileInfo::exists( dir ) )` → `!true`、`:444` 同型。#3019 表中"REQUIRE_FALSE( QFileInfo::exists(…) ) → !true"逐字吻合。
- 实证（临时 INFO/WARN 探针 + 直接运行二进制）：fullyOurs 拒绝原因为 **"file outside the manifest: delivered/manifest.json"** —— manifest 自己被当成外来文件。
- 根因：`260ca76b40`（PR **#3013** WP C）写 `info.dir().relativeFilePath( path )`，而 `QFileInfo::dir()` 返回的是**父目录**（把 `…/delivered` 当文件取其所在目录），相对路径带上 `delivered/` 前缀，永不等于裸 `manifest.json` → 每个完全自有导出目录都被判外来 → "replace in place" 与 staging 清理全部静默降级为兄弟路径新导出。同提交引入该测试且自述"GUI 测试二进制仍被 D-16 阻塞"——回归从未运行。
- 处置：**`fixed-source`**（改动无意、实现背离同 PR 声明的 "replace in place" 契约）：`info.dir()` → `QDir( dir )`（`src/agent/widgets/download_center_widget.cpp` 一行 + 注释）。回归用例 = #3013 自带的、因 D-16 未跑过的既有用例（TDD 形态天然成立：失败用例先于修复存在）。
- 产品源候选集合更新（写范围条款）：`src/agent/widgets/download_center_widget.cpp` 正式入集（BASELINE §3.5 三栏）。PLAN.md"预期产品源改动 = 空集"据此推翻。
- 验证：`./tests/test_download_center_restore` → All tests passed (176 assertions in 6 test cases)；`ctest -R 're-export never overwrites|cleanup removes only product-marked' -j1` → 100% passed（2/2）。

## D-10 · 工作包 D 的映射与门禁语义（2026-12-30，重启后返工）

- 触发：首版按"二进制名前缀"解析 ctest 名。实测 `ctest -N --show-only=json-v1` 证明 static-lane（`sicnu_add_buildci_static_test`，无 `TEST_PREFIX`——源码钉住测试最集中的地方）的用例名完全不含二进制名（如 `perf observatory verify: O6 …` 属于 `test_buildci_swarm_w2b_18`），首版对它们**整体漏报**。本 track 自己的 diff 就被 12 个这样的测试钉住（`cmake/SicnuCatchAddTests.cmake`、`cmake/SicnuTestEnv.cmake`、`tests/CMakeLists.txt`）。
- **取**：(1) 名字解析改以 JSON 的 `command[0]`（所属可执行文件）为准，有无前缀皆可；次要 TU 经 `tests/**/CMakeLists.txt` 的 `add_executable` 源列表归到目标；`tests/**/CMakeLists.txt` 里 `${NAME}` 形式的函数体跳过（此时 stem 即目标）。(2) 每个钉住源只解析一次（同一源钉住多个被改文件时，首版把名字重复并入片段：159 vs 实际 157）。(3) 三个桶都必须响亮：RESOLVED / NOT_BUILT / UNMAPPED。
- NOT_BUILT 的语义——选项：(a) 只记备注（不并入）；(b) 把 `<target>_NOT_BUILT` 占位并入 `-R`，让门禁按既有占位失败语义 **fail-closed**，并在摘要里给出一条构建命令。
  **取 (b)**：本仓门禁哲学即 fail-closed（空选择拒绝通过、`<exe>_NOT_BUILT` 本就是既有的合法红），"并入了却因为没构建而静默不跑"正是 D 要消灭的静默通过；代价有界——只需构建钉住了**你实际改动文件**的那几个测试。
- 显式 `--tests`：`tests/test_local_gate_semantics.sh` 第 4 条用真实仓库 + 显式 `--tests '<不存在的族>'` 断言"空选择"；头注释写明 "`--tests` overrides wholesale"。**取**：显式 `--tests` 时不做并入（保持该契约；否则任何改动了被钉文件的脏树都会让这条测试翻红）。
- 检查器自身失败（ctest -N 不可用等）：`pass()` 会覆盖先前的 `fail()`，故在 ctest 主分支**之后**原地翻转 `SUMMARY_STATE[ctest]`（不重复 `fail ctest` 以免汇总重复打印）。**取**：撤销 ctest PASS——不能评估钉住影响的门禁不通过。
- 并入片段只转义 CMake 正则的特殊字符 `\.^$*+?()[]{}|`（不用 `re.escape` 的 `\ `、`\-`、`\#`），实测 157 个名字的片段在 `ctest -N -R` 下精确匹配 157 个。

## D-11 · I1 补丁与 harness 的自查更正（2026-12-30）

- 占位路径（探测失败 → `<exe>_DISCOVERY_FAILED`）在锁**之前**执行，首版用固定的 `<file>.tmp` 暂存名：两个并发 ctest 同时为同一个坏二进制生成占位时会互相截断暂存文件，后者的 `RENAME` 因文件已被前者搬走而报错——在 ctest 的 include 处理里这会中断整轮。**取**：暂存名加 12 位随机后缀。
- 锁内发布首版为"读 scratch → 写 tmp → 改名"。**取**：直接把印章**追加**到 scratch 再整体改名（仅持锁者触碰 scratch）——少一个临时文件、无读写往返。
- 恢复路径实证：`kill -9` 持锁的 `cmake -P` 进程后，另一进程立即取锁成功（rc=0，锁文件残留但无害）；持锁期间取锁在超时后返回 `Timeout reached`（非 `"0"`，走降级路径）。
- **harness 证据更正**：首版 `list_names` 用 `^Test #` 锚定，而 `ctest -N` 的用例行带两个空格缩进——首版实际只比对了 `Total Tests` 行。因此重启前那次"20 轮全绿"**只证明了双侧 exit 0 与总数一致**，不证明清单逐字相同。新版：允许缩进；先取**串行基线**，每轮两份清单都必须与基线逐字相同；清单为空或零发现点即 FAIL；每轮必须恰好再生成基线数量的注册表；扫描范围从 `tests/` 一层放宽到整棵构建树（`test_app_swarm_w4_21` 的注册表在树根）。
- 全图构建：重启前的尝试因 ENOSPC 中断、重启后被打断（剩 ~2300 编译 + 1480 链接）。**取**：不再全图；按检查器清单定向构建 12 个钉住测试（含 `src/gui` 依赖，370 条边），gate-4 的强版以实际构建出的发现点执行并在 EVIDENCE 写明数量。

## D-12 · 条 9 门闩的生命周期（2026-12-30，对抗清单自查）

- 首版阻塞任务按引用捕获栈上 `QSemaphore`，并在通过路径显式 `release(N)`、再由守卫 `release(N)`（双重释放）。缺陷：若用例在断言失败处提前退出，而某些阻塞任务仍排在全局池队列里尚未开跑，它们稍后 `acquire()` 时访问的是已销毁的信号量（use-after-free）。
- **取**：信号量改由 `shared_ptr` 持有（阻塞任务按值捕获），`gateOpened` 标志保证只释放一次——晚开跑的阻塞任务总能拿到留给它的许可，既无悬垂引用也无永久阻塞。FIFO 论证：阻塞任务先于 worker 入队、数量等于 `maxThreadCount()`，worker 轮到时无空闲线程。

## D-13 · 第 10 个测试文件：`tests/test_buildcitests_swarm_w6b_17.cpp`（2026-12-30）

- 情形：用终版检查器检视本 track 自己的 diff，发现 3 个被改文件被 12 个既有测试钉住；构建并运行这 157 例后 1 条红——`R1-build-ci-tests-P3-16` 钉的是 `cmake/SicnuCatchAddTests.cmake` 里占位脚本的写出语句，而 I1 把它改成了"暂存 + 改名"。该测试保护的真实保证是"占位脚本以**带引号的单参数**传给 `file(WRITE)`"（否则分号被列表拼接损坏），本 track 的改动保留了这个保证，只是目标文件名变了。
- 选项：(a) 不动该测试，带着一条新红进 master；(b) 撤回占位路径的原子化；(c) 更新该钉的 needle。
- **取 (c)**，`fixed-test`：needle 平移到暂存名，正反两条保留，并加钉改名发布（2 条 → 4 条）；突变检查通过（EVIDENCE §1 末行）。该文件不在 GOAL 的测试文件清单内，但它是"本 track 的改动所触发的源码钉住漂移"的唯一处置手段——与 #3019 的 D-3（`tests/test_ci_gate_scripts.py`）同理，在 PR_BODY「写范围说明」中声明。

## D-14 · 对抗审查后的门禁语义定稿（2026-12-30，承接 D-10）

- 变更集必须是"工作树 ∪ 自 merge-base 以来的已提交变更"（审查 2-2）：门禁在提交之后运行，只看 `git status` 会让检查在最常见的流程里静默关闭。merge-base 解析失败时退化为仅工作树并 `note` 说明。
- `#include` 行不算钉住（审查 2-1）：它说明的是测试**编译依赖**什么，不是钉住什么文本；不剔除时一个广被包含的头文件就能造出超过 `MAX_ARG_STRLEN` 的片段。片段仍设 100 KB 上限，超出时退出码 4 并点名目标，而不是让 ctest 以 E2BIG 失败后被误报为"注册表不可用"。
- `--tests` 模式的 stdout 只放片段（审查 2-3）；UNMAPPED 使 `--tests` 退出码 3（审查 2-4）——"无法执行的钉"是缺口不是通过；检查器的任何非零退出都撤销 ctest 的 PASS。
- 无 python3 → `note` 记为 not-executed（审查 2-8）；harness 校验 `ROUNDS` 并在信号时清理子进程（审查 2-10）；wrapper 的重定向改为按值匹配（审查 2-6）。
- 审查 2-11（锁内 upstream 探测无超时）取 **justified**：wrapper 自身的锁前预探测已拦截确定性卡死；间歇性卡死属既有现状，fcntl 锁保证持有者死亡即释放。

## D-15 · 注册表发布的改名必须非致命（2026-12-30，终稿通读自查）

- 情形：`file(RENAME)` 在 Windows 上替换一个正被并发 ctest 读者打开的文件会被拒绝（共享冲突）；而 wrapper 运行在 ctest 的 include 处理内部，CMake 错误会**中断整轮**——这正是本 wrapper 的立身原则所要防止的（"一个坏点不能拖垮整轮"）。
- 选项：(a) 保持裸 `file(RENAME)`（Linux 正确；Windows 并发场景下由"静默撕裂"变成"中断整轮"）；(b) 带非致命回退的发布助手。
- **取 (b)**：`_sicnu_publish(FROM TO)` 用 `file(RENAME … RESULT)`（3.21 起，文档明言带 RESULT 时失败不报错；presets 已要求 3.25，但顶层 `cmake_minimum_required` 仍写 3.20，故对 < 3.21 保留裸改名并早返回）。失败分支：目标是目录 → 告警、保留暂存、不动目录；目标已存在（改名被拒）→ 删除暂存、**保留上一份完整注册表**并告警；目标不存在（首次发布）→ `file(COPY_FILE … RESULT)` 就地写，失败则告警、不写任何东西。
- 增量审查后的两处修正（审查 2-D1 / 2-D2）：就地回退原由 `file(READ)` + `file(WRITE)` 组成，二者失败都会抛致命错误（与助手的目的相悖）→ 改 `COPY_FILE … RESULT`；就地写原在"目标已存在"时也执行，对并发读者仍是截断窗口 → 仅限首次发布。独立探针（`cmake -P`，助手源码经 `sed` 原样抽出）五分支全部非致命、脚本退出码 0（EVIDENCE §3）。
- 随动：`tests/test_buildcitests_swarm_w6b_17.cpp` 的钉再次随实现更新（钉 `_sicnu_publish(…)` 调用与 `file(RENAME … RESULT …)` 行，2 条 → 5 条）。这是本 track 上同一处"源码钉住漂移"的第二次现场重演，均由钉住影响检查在合并前拦下。
- 审查 2-E1 后补第 6 条：原钉的反向断言 `file(WRITE "${_ctest_file}" ${_placeholder_script})`（直接 + 未加引号）在再钉时被漏带——保留暂存发布、另加一行直接未加引号写的变体能通过 5 条。加回后"直接/暂存 × 加引号/未加引号"四种形态全覆盖（2 条 → **6 条**）。审查 2-E2（钉绑实现标识符，建议正则级钉）取 **declined**：字面 needle 是整个钉住家族的既定写法，其漂移代价恰由工作包 D 在合并前兜住。审查 2-E3（`file(LOCK)` 在锁文件无法创建时仍抛致命错误）只补注释：与 I1 之前 upstream 写注册表的失败同类，健康树里不可达。

## D-16 · 基线审计复核后的两处更正（2026-12-30，审查 #1）

- **条 1 的改动提交归属**（审查 1-1，P1）：Phase 0 把 `QFile out( filePath );` → `QSaveFile out( filePath );` 归给 `3cd71d0665`（#3013），sha 自 #3019/GOAL 沿用未核。`git log -S'QSaveFile out( filePath );' origin/master -- src/app/dialogs/data_doctor_dialog.cpp` 唯一命中 `13300e82aa`（#3011，UI3-01-F05/F06/F07）；`3cd71d0665` 及其父提交仍是 `QFile`，其 diff 不触及写入行，两提交互不为祖先（并行分支线）。处置不变（`fixed-test`），四处文档与测试注释改为真实归属；`GOAL.md:19` 为逐字存档不动，BASELINE 记勘误。教训：移交材料里的 sha 也必须以 pickaxe 复核，Phase 0 第 6 步不得沿用。
- **条 7 的双侧钉**（审查 1-2，P2）：两枚正向 needle 在修复前源码 `1bc4588754^` 的 Translation 分支本就存在，忠实回退 EN-01-F02 后测试仍绿；原突变（两处文本同时改）因此不是"回退到旧写法"。采纳审查者方案：本用例修复前的两枚旧 needle（`lambdaMax / lambdaMin`、`centered source second moments`）改为 `CHECK_FALSE`，加 `count("result.conditionNumber = 1.0;") >= 2`；突变改为 `git checkout 1bc4588754^ -- <file>` 的真回退（三条全红）。突变检查的判据由此明确：**回到修复前的源码**，而非"移除 needle 子串"。
- 审查 1-5（band_tools.cpp 20/20 零余量，3 条消息英文化后 zh_CN 用户看到未翻译英文）登记为 follow-up（EVIDENCE §9）：整体 `tr()` 包装需写范围外的 `.ts`，而 GOAL 自治默认 2 明文规定"把计数降到上限以下"、gate 7 禁止提高上限。审查 1-6（用例名保留）justified；审查 1-7（FIFO 非文档契约）在注释补 Qt 版本依据。

## D-17 · Standards/Spec 审查后的取舍（2026-12-30，审查 #3）

- **并入逻辑的单测**（审查 3-4，GOAL 工作包 D 交付项"单测覆盖映射与并入逻辑"）：`tests/test_source_pin_impact.py` 新增 `GateMergeTest`——沙箱复制 `scripts/local-gate.sh`、假检查器放在 `scripts/dev/`、PATH 首位放假 `ctest`、带 `origin/master` 的微型 git 仓库，`--skip` 其余步骤；不碰构建树。五条：片段并入默认族之后；检查器收到 `--diff <merge-base>`；退出码 3/4/2 各自撤销 ctest PASS 且不并入片段；空片段不改选择；显式 `--tests` 不调用检查器。沿用 `tests/test_local_gate_semantics.sh` 的沙箱法，但落在 GOAL 点名的 Python 文件里。
- **D-5 记录与实现相反**（审查 3-1）已更正，见 D-5。
- **两段 ARGN 扫描**（审查 3-8，建议把带全大写护栏的新扫描提到探针块之前并删掉旧的 12 行）取 **declined**：旧扫描是本 track 之前就存在的代码，只服务探针失败后的占位路径；w6b_17 的钉绑定了该路径里的变量名 `_ctest_file`，合并扫描意味着第三次再钉；审查者标注的形态（`CTEST_FILE "" TEST_DL_PATHS /x`）是假想排序，Catch2 实际只传"实值 + 空"两遍。按"外科手术式改动"不动。
- **`_sicnu_publish` 的 `IS_DIRECTORY` 分支**（审查 3-9，称纯防御）取 **justified**：POSIX 上 `rename(2)` 把文件改名到目录上会以 EISDIR 失败，去掉该分支后落入"目标已存在"分支——会删除暂存并宣称"上一份完整注册表保留"，而"上一份"是个目录，告警失准；6 行换一条准确的告警，保留。
- **条 1 的用例标题 QFile → QSaveFile**（审查 3-15，条 2 做了相反选择却只记了条 2）：与 D-6 对称地记一笔——改标题是因为标题陈述的"经 QFile 写入"已不成立，注册片段 `wave5 #2725: data doctor` 不含该词，Mission 表与 Completion gate 的 `ctest -R` 不受影响；条 2 的标题"actual working sets"仍成立（断言只是精确化），故保留。
- **GOAL 自相矛盾之处的解读**（审查 3-16）：Read-only 列有 `scripts/dev/check_*.py`（指 track 01 的既有检查器），Write scope 又点名新建 `scripts/dev/check_source_pin_impact.py`。取"具体条款优先 + 只对不与 01 重叠的新文件生效"——本 track 未改动任何既有 `scripts/dev/check_*.py`（`git diff origin/master --name-only -- scripts/dev/check_` 只有新文件）。
- **`tests/CMakeLists.txt` 两处注释失实**（审查 3-3、3-14）：I3 登记处"每个其它调用都带 TEST_PREFIX"与事实相反（`tests/CMakeLists.txt` 的 914 处单行 `sicnu_discover_tests(` 调用里 600 处不带，与本 track 自己 EVIDENCE §9 的记录矛盾）→ 改为不含惯例声明的措辞；harness 登记处的"146 秒"是助手落地前的测量且会随构建树过期 → 去掉秒数。
- 审查 3-10（文档串漏写默认模式的退出码 4）、3-11（单测导入检查器前 `sys.dont_write_bytecode = True`）、3-12（`<memory>` 独立成组）、3-13（`ROUNDS=00` 会零轮打印 PASS → `-lt 1` 守卫；`list_names` 注释写明排序后比较是集合相等）、3-18c（产品源注释引用别 track 的决策编号）照单修。审查 3-2、3-5、3-6、3-17、3-18a/b/d 为文档更正。
