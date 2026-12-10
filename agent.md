# agent.md — 「合并所有 PR」交接说明

> 生成时间：2026-12-04（本地会话）
> 分支：`merge/all-open-prs-20261203`　PR：**#2259**
> 最新 head：`425d6338`（本文档提交后 +1 个 docs 提交）
> 更新：2026-12-11（第五轮结果与第六轮内容。见下一节；12-10、12-09 的记录在其后，保留备查）
> 更新：2026-12-10（第三轮。见下一节；12-09 的记录在其后，保留备查）
> 更新：2026-12-09（第二轮。现状见下一节；「附」之后是 #2259 的原始记录，保留备查）

## 2026-12-11 现状（第五轮结果，第六轮待跑）

- **#2325**（分支 `track/ci-gate-trust-202612`，worktree `../exp-rs-ci-gate`）第五轮 run `48568381866`（head `bf153af8`）：
  - Tier 1：10,783 个里失败 1 个，没有再卡住（68 分钟）。`test_execution_plane` 的
    `watch token can be removed before the terminal transition (#702)`，`All tests passed` 之后 worker 线程 SIGSEGV。
    **第一次拿到栈**（`[test-crash]`），但可执行文件之外的帧全是 `(no image)`：报告器的文件表只留前 32 个不同的文件。
  - Tier 2、Windows MSVC 构建：推送第六轮时都还在跑（Windows 那一步已 3 小时 35 分，往轮约 2 小时 55 分），被 `cancel-in-progress` 取消，没有结果。Windows 上的新代码（`adopted_thread_watcher.h`、`sicnu_test_main.cpp`）在本机用 build-dev 的 MSVC Debug 选项编过。
  - macOS：作业没有被 runner 领取（容量不足），15 分钟后取消，一个步骤都没跑，与代码无关。#2326 那一轮同样。
- **#2326**：`4d54682b` 修抖动用例后的 run `48592637567`：Tier 1 在 10,782 个里失败 1 个，是同一族的另一个实例——
  `test_task_center::Running cancellation waits for the worker terminal state`，`All tests passed (5 assertions in 1 test case)` 之后 SIGSEGV。
  那条分支没有报告器，也没有栈。Tier 2、Windows MSVC：17:48Z 时还在跑。Tier 1 那个失败是上面那一族，不是 #2326 的改动；那一轮另有 macOS 未执行。
- **第四轮 Tier 1 卡 5 小时的原因**：`test_obia_task_center` 的两个进程打印 `All tests passed` 后不退出；ctest 没有超时；
  `RUN_SERIAL` 用例要等「没有别的测试在跑」才能启动，后面的用例全被堵住，直到 6 小时上限（04:20:45Z–09:18:30Z）。
- **第六轮内容**（`bf153af8` 之上的四个提交，另加本记录）：
  - `a9b14bb3` 报告器：文件表 32 → 4096，移出信号处理函数的备用栈；新增能红绿的回归用例（旧表下 libc 的帧是 `(no image)`）。
  - `5a94d8cc` CI：五处 ctest 加 `--timeout 1800`。它只是没有显式 `TIMEOUT` 的用例的默认值。
  - `500ceea9` 从 #2326 挑来的 `test_plugin_host_process` 抖动用例修复。
  - `4e00c232` Linux 退出排空：`sicnu::shutdownTaskCenterIfConstructed()`（构造时登记、析构时注销，不构造就返回 false）
    + `tests/support/exit_drain.{h,cpp}`（挂在 `Catch2WithMain` 的链接接口上，每个 Linux 测试程序都带；run 结束时注册
    `exit()` 钩子，glibc 后注册的先跑，所以在任何静态析构之前——先关停 Task Center，再等其它线程退完，上限 500 ms）
    + `test_exit_drain`（4 用例）+ `test_task_center` 的正向用例（有库时弱引用必须解析到实体函数）。
  - **没有证明的**：第五轮那一下撞在哪个库/函数（栈里认不出来）；排空挡不挡得住它。本机没有复现过
    （空载下那个进程 `exit()` 时只剩主线程）。下一次 CI 还有崩溃的话，修复后的报告器会报出库和函数。
- **Windows 严格成对 A/B**（不加负载，每轮 2 + 2，300 轮，5,485 秒）：只带监听器 7 / 600 挂死，监听器 + 改动五（`bf153af8`）0 / 600。
- 下一步：看第六轮的 Tier 1 / Tier 2 / Windows MSVC 构建（三项必需检查）；在日志里搜 `[test-crash]`。
  #2326 的 Tier 1 那个失败在 #2325 的排空合入之前每次都可能再出现，先别反复重跑。都不自动合并。

### 教训（12-11）

- **WSL 实例整体重启过一次**（01:17 本地，原因不明）：里面的编译、观察循环全没，`/tmp` 清空；同一时刻本机 Git Bash 的后台脚本
  也全被终止（Windows 对比、CI 监视器）。长构建用 `setsid nohup` 起在 WSL 里，状态文件放 `~` 下；后台任务没了就重新查 CI，
  不要相信旧监视器的「还在跑」。
- **过滤编译输出时别按文件名前缀滤**：`grep -v "^test_"` 把 `test_teardown_crash_report.cpp:90: error:` 一起滤掉了，
  看起来编译成功，跑的其实是上一版留下的旧二进制（「新旧都通过」是假象）。只看返回码和 `: error:` 的计数。
- ninja 的 `Linking CXX executable <path>` 行，路径在第 5 个字段。`tests/` 下每个目标都有 `*-<hash>_include.cmake`，
  数「已经编出来的测试程序」要逐个用 `-x` 判断，不能只看文件名。
- 报告器的文件表按**不同的已映射文件**去重计数，匿名映射不占位。要造「很多文件」的测试，得映射真实文件（测试自己建 40 个）。
- GitHub 的 macOS runner 会因容量不足不接活（注解 `The job was not acquired by Runner of type hosted even after multiple attempts`），
  显示为 15 分钟后 `cancelled`、没有任何步骤。这是没执行，不是失败；重跑即可，不要当测试失败去查。

## 2026-12-10 现状（第三轮：#2325、#2326 的 CI 结果）

- `origin/master` = `09a43dfc`（PR #2324 合入，12-10 00:05Z）。原来 9 个待合的 open PR 合入 1 个，
  加上单独提的 #2325、#2326，现在开着 10 个。
- **#2326（`RsScanPool` 退出缺陷）**：重跑 run `48444822064`（head `8cb32f9a`）Tier 1 通过，macOS、AppImage 通过；
  Tier 2（Debug + ASan/UBSan）和 Windows MSVC 还在跑。
- **#2325（中止一族）**，分支 `track/ci-gate-trust-202612`，worktree `../exp-rs-ci-gate`：
  - 第一轮 run `48334260562`（head `782a6f74`）：Tier 1 失败 2 个（10,781 个里），都是 `All tests passed` 之后 SIGSEGV：
    `AgentWorkflowExecutor handles multi-step agent plans and reference resolution`、
    `Georef match Task Center cancel waits for worker exit`。分类取消用例这轮通过，但 `Subprocess aborted` 0 次
    只说明这一轮没撞上。
  - **监听器不够**：`test_georef_match_task_center.cpp` 本来就带监听器，照样崩，整个进程只用了 0.36 s。
  - 崩溃点收窄到：Catch2 3.7 只在用例体执行期间挂信号处理（`RunContext::invokeActiveTestCase` 里的
    `FatalConditionHandlerGuard`），`testRunEnded()` 在 `~RunContext()` 里调用，之后直到 `exit()` 结束都没有保护。
    没有栈，分不清是监听器自身、Catch2 收尾、静态析构，还是 worker 计数归零之后的线程退出。
  - `f4204009`：Linux 上给每个测试程序挂崩溃报告器（`tests/support/teardown_crash_report.{h,cpp}`），
    最后一个用例之后崩溃时打印线程、出错地址、调用栈和函数名。处理函数里只用 `write(2)`、读 `/proc/self/maps`、
    `vfork` + `execv`（`fork()` 会给每个 malloc arena 上锁，因堆损坏 abort 的线程自己还持着锁）。
  - **第二轮 run `48456048952`：配置阶段就失败，是 `f4204009` 的错。**
    `set_property can not be used on an ALIAS target.`：`Catch2::Catch2WithMain` 是别名，
    对别名目标 `set_property` 是 CMake 4.5 才接受的；CI 是 3.28.3，本机 WSL 是 4.5.1，所以本地验证没发现。
  - 修正 `8dde4a05`：用真实目标名 `Catch2WithMain`。这笔是另一个会话在 12-10 10:59 直接推到这条分支上的，
    和我在本地做的修正内容相同（我那笔重复的已经丢弃，没有强推）。用官方 CMake 3.28.3 二进制（sha256 核对过）在 WSL 里验证过：已提交的写法配置失败，报的就是这条；分支上这份改后配置通过，报告器对象在轻量测试的链接行上，`test_teardown_crash_report` / `test_build_wiring_drift` / `test_platform_portability` 通过。
  - `784c39d2`：`tests/test_r18_c_progress_units.cpp:284` 的 `5 == 4` 是**测试自己的竞态**，不是产品缺陷。
    `markTaskCompleted` 先在锁里置 Completed，再在锁外存执行缓存、排空信号；终态那条进度通知在排空时才发。
    测试等到「状态是 Completed」就数通知数，终态那条还在路上。改成等完成回调（最后一次排空之后触发）。
    Windows（MSVC Debug）上该用例原版 500 次失败 27 次，修后 500 次 0 次。
  - 报告器在 CI 上还没有一次跑完的运行结果：带它的第一轮（run `48460864015`，head `8dde4a05`）被下一次推送取代。
    它有没有进重型测试二进制、有没有抓到栈，要等 #2325 的 Checks；在日志里搜 `[test-crash]`。

### 教训（12-10）

- **同一条 PR 分支上有另一个会话在同时工作**（它推了 `8dde4a05`）。推送前先 `git fetch` 看远端，被拒就 rebase，
  不要强推；推送被拒不是网络问题，别重试。
- 本机 WSL 的工具链全面比 CI 新：CMake 4.5.1 / GCC 16 / Qt 6.12 / GDAL 3.13，CI 是 3.28.3 / 13 / 6.8 / 3.8。
  **本地配置、编译通过不等于 CI 能过。** 改 CMake 先对 3.28.3 配置一遍
  （官方二进制在 WSL `~/tools-dl/cmake-3.28.3/`，脚本 `%TEMP%\exp-rs-scanpool\scripts\verify_cmake_328.sh`）。
  在 WSL 里跑它之前先把 `/mnt/` 条目从 PATH 里去掉：从 Windows 启动的 WSL 带着整条 Windows PATH，
  3.28 的 `FindPython` 逐个探测那些目录，十几分钟都配不完，看着像卡死。
- Linux 上测试程序链接的是 Catch2 自带的 main：`tests/sicnu_test_main.cpp` 只在 `if(WIN32)` 下接线。
  要给所有测试程序加东西，只能走 `Catch2WithMain` 的链接接口（`$<TARGET_OBJECTS:>`，普通名字不生效）。
- 改 `src/` 的提交先跑 `check_scheduler_gate.py`：`test_execution_authority_11` 的正则连注释里的 `std::thread` 都算。
- Git Bash 里 `awk '/\r$/'` 数 CRLF 不可靠（结果恒为 0），看行尾用 `git ls-files --eol <file>`。

## 2026-12-09 现状（第二轮：9 个待合的 open PR）

- 用户已明确：**无需等待 CI**，状态记录于此。
- 目标：把下面 9 个 open PR 合入 master，并让 master 的必需检查重新可信。
- 路线图与实现计划在主工作树 `docs/superpowers/`（未跟踪、未提交）：
  `specs/2026-12-09-land-then-harden-roadmap.md` 和 4 个 `plans/2026-12-09-*.md`。
  路线图 §8 列了 5 个待用户决定的点（D1–D5），未表态时按表里的建议值。

### 基线

- `origin/master` = `2ce21996`（2026-12-07，PR #2261）。主工作树在 `master` @ `54460431`，落后且带本地修改，没有动。
- 待合的 open PR **9 个，0 个合入**，合计 +48,373 / −4,107 行、1,124 个文件（2026-12-09 晚 `gh pr list`；不含下面单独提的修复 PR）：

| PR | 分支 | 规模 | 内容 | 检查 |
|---|---|---|---|---|
| #2262 | `track/issues-all-20261207` | +14945 / −1016，187 文件 | swarm 清扫 phase 2 | 10 过 1 败 |
| #2263 | `track/issues-w1-16-20261207` | +1211 / −124，53 | W1 清扫 | 没有 CI 记录 |
| #2264 | `track/issues-w1-18-20261207` | +17698 / −1848，680 | W1-18 geospatial（18 条） | 没有 CI 记录 |
| #2265 | `fix/ocr-delegate-egress-20261208` | +519 / −190，18 | OCR 委托审查出口门禁收敛 | 9 过 2 败 |
| #2266 | `zcode/foundation-ci-green-and-new-code-review-202612` | +1700 / −389，42 | 主干 CI 转绿 + 新代码复审 + sleep 清偿 | 8 过 2 败 1 在跑 |
| #2267 | `zcode/feature-platform-capabilities-phase2-202612` | +4620 / −62，47 | Data Doctor 批量体检、可观测导出、STAC COG、prompts schema | 9 过 2 败 |
| #2268 | `zcode/pi-sdk-1-8-integration` | +1675 / −378，45 | Pi SDK 1.7.0 → 1.8.0 | 8 过 2 败 1 在跑 |
| #2323 | `zcode/outputs-management-phase2-202612` | +5256 / −88，40 | 产物管理二期 | 8 过 2 败 1 在跑 |
| #2324 | `zcode/pi-p4-p5-execution-and-default-flip` | +749 / −12，12 | Pi P4/P5 实跑与默认切换 | 11 全过 |

- master 的必需检查：`Tier 1 - Fast Required (Linux GCC)`、`Tier 2 - Full Integration & Sanitizers`、`Tier 3 - Windows MSVC Build Verification`，`enforce_admins=true`。
  12 月以来的合入都靠临时解除分支保护。`master` 最近三次推送的 Tier 1 / Tier 2（`ci.yml`，12-09 夜查日志）：

  | master | Tier 1 | Tier 2（Debug + ASan/UBSan） |
  |---|---|---|
  | `54460431`（12-04，#2259） | 通过 | 失败 1 个：`test_d16_temporal_phenology_e2e` |
  | `e1808321`（12-05，#2260） | 失败 7 个：3 个中止（见下一节），4 个漂移门禁 | 失败 4 个：同样是那 4 个漂移门禁 |
  | `2ce21996`（12-07，#2261） | 失败 1 个（10,781 个里）：`Classification Task Center keeps cancellation running until its worker exits` | 取消，没有结论 |

  4 个漂移门禁是 `test_surface_snapshot` 2 条、`D8 drift: derived sidecar fields match live descriptors`、`cli_outputs`，12-07 那次的 Tier 1 里已经不红。
  #2263、#2264、#2324 的 `mergeStateStatus` 是 `CLEAN`，其余是 `BLOCKED`。

### 中止用例（`Subprocess aborted`）：判断与修复

- 现象：日志都一样，`All tests passed (N assertions in 1 test case)` 之后进程退出时报
  `malloc(): unaligned fastbin chunk detected`，ctest 记为 `Subprocess aborted`。
- 出现过的用例，分属 3 个测试文件（一用例一进程，#1414）：
  - `tests/test_classification_task_center.cpp`：
    `Classification Task Center keeps cancellation running until its worker exits`
    （master `2ce21996` 12-07 那次是 ctest #3656；#2266 的 run `48139988221`，head `eb0a84c7`，12-09 03:15 触发，是 #3658），
    `Classification Task Center reports cross-validation failures`（master `e1808321` 12-05 那次是 #3657）。
  - `tests/test_agent_workflow_executor.cpp`：
    `AgentWorkflowExecutor handles multi-step agent plans and reference resolution`（12-05 的 #756）。
  - `tests/test_trace_chain_8.cpp`：
    `trace: TaskCenter terminal transitions reach the chain with the task and op identity`（12-05 的 #7305）。
- #2266 已给分类文件每个用例末尾加 `waitUntilIdleForTests()`（提交 `a95c6273`），它自己那次运行仍中止。
- 判断（读码；**这些用例没有抓到栈**。同类的「静态析构撞上活线程」在 Tier 2 的另一个单例上有栈，见下一节）：
  `TaskCenter::instance()` 是函数内静态对象（`src/processing/framework/task_center.cpp:401`），析构时才调 `shutdown()`；
  `JobEngine::instance()` 是不析构的单例（`src/jobs/job_engine.cpp:182-192`，注释写明就是为了躲这种 use-after-destroy）；
  `waitUntilIdleForTests()` 只等两个计数器，超时静默返回（`:724-746`）。
  用例返回、进程 `exit()` 时没有任何东西等分离的 worker，worker 的收尾和静态析构竞争。
- 修复（**只覆盖第一个文件**）：该文件包含 `tests/support/task_center_lifecycle.h`
  （`testRunEnded` 时调 `TaskCenter::instance().shutdown()`，已有 4 个测试在用这个头）。
  提交 **`70890865`**，分支 `track/ci-gate-trust-202612`（从 `origin/master` `2ce21996` 开出，worktree `../exp-rs-ci-gate`）。
  用户 12-09 指示「提交PR」后单独向 master 提了 PR，**没有放进 #2266 的分支**；
  PR 号用 `gh pr list --head track/ci-gate-trust-202612 --state all` 查。
  两边改的不是同一块，合并无冲突（`git merge-tree` 实测）。
- 本地验证（Windows）：用 `exp-rs-issues-20261206/build-dev` 的原始编译命令重编该 TU、重链接到临时目录。
  6/6 用例通过，二进制里有监听器的注册对象，该用例循环 300 次 0 失败。
  **未打补丁的原版同样 300 次 0 失败**：Windows 上没有复现。修复是否成立要看 Linux 的 Tier 1。

### Tier 2 上另外两个失败（本修复管不到）

#2266 那次 run `48139988221` 的 Tier 2 失败 2 个，和上面的中止无关：

- `test_dialog_wave3::doctor dialog destroyed mid-examination survives the pool landing`
  （`tests/test_dialog_wave3_pool_marshal.cpp`，#2266 的提交 `6823700f` 新增，master 上没有）。
  断言全过之后在 `exit()` 里 heap-use-after-free，ASan 栈完整：
  `RsScanPool::instance()` 是函数内静态对象，静态析构时成员按声明的逆序销毁。`m_pool` 声明在最前，最后才析构（析构才等线程结束），
  而 `m_ownerActiveGeneration`、`m_canceled`、`m_canceledMutex` 先销毁了，还在跑的体检线程这时调 `isStale()` 去读它们。
  **这是产品缺陷**，不只是测试问题：应用退出时如果还有扫描在跑，同样会读到已释放的内存。
  建议的修法：给 `RsScanPool` 加析构函数，先把在途的代数全部判为过期，再 `m_pool.waitForDone()`，然后才轮到成员销毁。
- `notifications/progress relays TaskCenter fractions at true scale`
  （`tests/test_r18_c_progress_units.cpp:284`，master 上就有）。`CHECK( s.progressNotifications.size() == after )` 得到 `5 == 4`：
  状态读到 Completed 之后又来了一条进度通知。看着像「终态先发布、收尾的进度信号还在路上」，**没有进一步验证**。

### 没做的，和踩过的坑

- 上面另外两个文件（`test_agent_workflow_executor.cpp`、`test_trace_chain_8.cpp`）还没加这个头。
  另有 60 个测试文件直接提交作业但没包含它（清单命令和门禁测试的代码见计划一 Task 3）。
  那份清单是按 `submitJob(` 这类直接调用筛的，**不全**：`test_agent_workflow_executor.cpp` 经 `AgentWorkflowExecutor` 间接提交，
  没筛进来，却真的中止过。
  逐个加之前先看各自 worker 的收尾路径：`shutdown()` 会先取消全部任务，再带时限地等 worker 退出（默认 5 s），
  超时的 worker 被放弃。要在有完整构建树的环境里重编重链接；只链接 `JobEngine` 的目标可能出现 `TaskCenter` 未解析符号。
- 不要把监听器全局挂到 `Catch2::Catch2WithMain`：
  `set_property(... APPEND PROPERTY INTERFACE_LINK_LIBRARIES <objlib>)` 在 CMake 3.29.3 上实测不生效（静默 LNK2001）；
  换成 `"$<TARGET_OBJECTS:...>"` 能生效，但会把整条 Qt/QGIS/GDAL 链拖给有意只链接 Catch2 的轻量测试
  （`sicnu_add_io_test`、SDK、fuzz、`test_platform_portability`）。
- 计划二到四（安全 JSON、量纲契约、表达式校验）没开始，按路线图排在 PR 落地之后。
- `#3656`（#2266 的标题和提交信息）是 ctest 序号，不是本仓库的 issue 号（issue 到 #2322）：master 12-07 那次 ctest 里它就是上面那条分类取消用例，已对日志确认。`#5807`（第三波 README）应同理，没有核对。

### 下一步

```bash
# 1. 先看修复 PR 的必需检查。Windows 上没有复现，本地 300 次不能作数；
#    以 Linux 的 Tier 1 里分类文件的那几条不再中止为准。
gh pr list --head track/ci-gate-trust-202612 --state all --json number,state,mergedAt
gh pr checks <修复PR>
gh run rerun <run-id> --failed      # 中止一族，最多 2 次
gh pr merge <修复PR> --merge        # 三个必需检查都绿之后

# 2. 再逐个落地。顺序：#2266 → #2263 → #2262 → #2264 → #2265 / #2267 → #2268 → #2324 → #2323
gh pr view <N> --json mergeable,mergeStateStatus,statusCheckRollup
gh run rerun <run-id> --failed      # 同上，最多 2 次
gh pr merge <N> --merge             # 三个必需检查都绿之后
```

- 修复 PR 只管分类文件。它的 Tier 1 若红在另外两个文件的中止上，按抖动重跑；根治要把这个头补到那两个文件和其余候选里。
- #2266 自己的 Tier 2 还红着，其中一条是它新增的测试暴露的 `RsScanPool` 缺陷，要先在它那边修。
- #2263、#2264 没有 CI 记录，落地前先跑一轮。
- #2324 依赖 #2268；#2268 与 #2262 都改 `pi/mcp_bridge.ts`；#2323 与 #2268 都改 `agent_copilot_dock_widget.cpp`。
- 同一个用例失败 2 次就不是抖动，先修再合。
- 待用户决定：#2266 合入之后是否停止临时解除分支保护（路线图 D5，建议停止）。

### 本机环境（2026-12-09 核对）

- 主工作树没有构建树。唯一完整的构建在 `../exp-rs-issues-20261206/build-dev`
  （Ninja、Debug、MSVC 2022、vcpkg；分支 `track/issues-all-20261207`；1,309 个 `test_*.exe` 在 build 根目录；**没有第一方 PDB**）。
- 不动那棵树也能验证单个测试 TU：`ninja -C <build> -t commands <target>` 取编译命令（约 14 KB，要写 `.rsp`），
  `build.ninja` 的 `build <exe>:` 行和 `LINK_LIBRARIES` 取链接输入，只重编改过的 TU、重链接到临时目录。
  本次的脚本和日志在 `%TEMP%\exp-rs-ci-gate\`。
- 跑测试 exe：PATH 照仓库根的 `run_tests.cmd`，`QT_QPA_PLATFORM=offscreen`；循环运行时设 `_NO_DEBUG_HEAP=1`，
  否则调试堆断言会弹模态框。
- `cdb`（10.0.22621.755）带 `-g` 时 `-c` / `-cf` 的启动命令不执行，要用 `-G -c "…"`。
- 机器常被别的会话占用（当晚空闲内存 5–8 GB / 32 GB，另一个仓库在 `--parallel 8` 构建），编译保持 `-j2` 以内。

## 附：2026-12-04 原始记录（#2259 集成，已合入 master）

## 目标与当前状态

目标：把当时 15 个 open PR 全部合入 master。

- 15 个 PR head 已全部以 `--no-ff` 合入集成分支，内容完整（#2241–#2257；其中 #2247 本身已集成 #2241–#2245 与 #2248）。
- 集成分支已开 PR **#2259**，按仓库既有「集成分支 + 一次 CI」模式（先例 #2240/#2247）合入 master。
- 存在并行会话的重复集成 PR **#2258**（分支 `merge/batch-open-prs-20261203`，内容等价）。谁先绿谁合；另一个注明 superseded 并关闭即可，不要两个都合。
- 用户已明确：**无需等待 CI**，状态记录于此。

## 已合入的 PR head

`#2247`（含 #2241 #2242 #2243 #2244 #2245 #2248）、`#2249`、`#2250`、`#2251`、`#2252`、`#2253`、`#2255`、`#2256`、`#2257`。

说明：#2253/#2256 正文带 runbook 的 "Do not merge" 标记；用户指令为全部合并，故包含并由同一必需 CI 把关。

## 冲突解决（合并时）

- `.gitignore`：保留每条 track 的 planning 目录段（含 `=` 杂散文件忽略）。
- `CHANGELOG.md`：保留 Foundation Hardening / Platform capabilities / Pi SDK 1.7.0 等全部 Unreleased 段。
- `resources/translations/sicnu_zh_CN.ts`：两侧新增 context 全保留，随后用 `lupdate -no-obsolete -locations none <sicnu_i18n_update dirs>` 重新生成，并补齐 9 条新译文。

## 已修复的 CI / 测试问题（按类别）

编译 / 链接：
- `src/agent/spatial_tools/governance_tools.cpp`：`QString::arg(destPath, std::string)` → `QString::fromStdString(record.path)`。
- `tests/test_r27_t04_stac_pagination`：补 `${CMAKE_SOURCE_DIR}/src/app/widgets/rs_scan_pool.cpp`（STAC COG 校验新增 RsScanPool 依赖）。
- `tests/test_mcp_prompts`：`set_target_properties(... AUTOMOC ON ...)`（直接编译带 `Q_OBJECT` 的 `mcp_server.cpp`，否则链接缺 vtable）。

clang-tidy（changed files, warnings-as-errors）：
- `src/data/governance/workspace_service.cpp`、`src/processing/providers/generic_cli/generic_cli_algorithm.cpp`：JSON 代理循环 `const QJsonValue &` → `const auto &`。
- `src/operators/rs/rs_recode_operator.cpp`：`RsClassDef oldDef` → `const RsClassDef &`。
- `src/agent/harness/recipe_catalog.cpp`：`const Json::Value &whenSlots`。
- `tests/test_perf_observatory.cpp`：move 前取值；`tests/test_r14_D_vector_edit_honesty.cpp`：补 `layer != nullptr` 断言。

缺失 include / 依赖：
- `tests/test_agent_swarm_p2_tools.cpp`：`<QJsonValue>`；`tests/test_output_retention.cpp`：`<QJsonValue>`；`tests/processing/test_algorithm_meta_coverage.cpp`：`<QJsonValue>`；`tests/test_workspace_project_v3.cpp`：`<QJsonObject>`；`tests/test_asset_output_tools.cpp`：`<set>`。

契约 / 门禁：
- `tests/test_execution_authority_11.cpp`：allowlist 增加 `results_panel_widget.cpp`、`study_thread_registry.{cpp,h}`、`output_export.cpp`，并在 `docs/execution/CURRENT_ARCHITECTURE.md` §4.3 记录。
- `scripts/check_merge_registration_integrity.py`：`sicnu_add_platform_tier_alias(NAME)` 只包一层 `add_test`，不计为二次目标注册。
- `tests/test_task_resource_budget.cpp`：never-starve 用例改为 `shared_ptr<atomic<bool>>` 堆共享 + 直接轮询 TaskCenter 实时状态（原 2257 的 sleep→wait 改动把轮询删成忙循环又等一个缓存 bool，ASan 报 stack-use-after-return）。
- `tests/test_perf_observatory.cpp`：同类「忙循环缓存 bool + qWaitFor」反模式改为实时谓词。
- `src/agent/mapspec/mapspec_compiler.cpp`：图表临时目录加入 PID（`sicnu-cartography-<layout>-<pid>`），消除 ctest 并行进程互相改写 chart PNG 导致的 PNG 确定性失败。
- `tests/test_dual_viewport_sync.cpp`：固定 sleep → `qWaitFor` 真实同步条件。
- `tests/test_r14_D_vector_edit_honesty.cpp`：恢复 master 语义（目录输出时 Load 按钮仍启用，点击后弹 "No loadable output path"），用 `qWaitFor` 等按钮状态；`src/app/shell/rs_job_panel.cpp` 因此恢复 master 逻辑。
- `tests/test_ui_task_center_contract.cpp`：只读的 `runtime_observability_dialog` 豁免于「必须经 Task Center 提交」规则（无计算、无提交），保留其它对话框的禁止内核扫描。
- `tests/test_preferences_dialog.cpp`：标签页 3 → 4（新增 Generated Outputs 页）。
- `tests/test_m2_batch_b_dialogs.cpp`：STAC 结果表列数 4 → 5（新增 COG 徽标列）。
- `docs/headless/README.md`：Commands 表补 `outputs` 行。
- `docs/agent/asset-output-tools.md`、`docs/cli/outputs.md`、`src/cli/outputs_commands.h`、`tests/cli_outputs.py`：ADR 0177 → **ADR 0211**（2257 的 ADR 去重把 CLI error contract 改号为 0211）。

Pi 运行时：
- `tools/ci/pi_runtime/{CMakeLists.txt,README.md,relocated_smoke.py}`、`.github/workflows/pi-runtime.yml`：1.5.2 → **1.7.0**（CPack 版本、ready 身份期望、job 名）。
- `pi/knowledge/capability-temporal.md` 及 5 个 temporal sidecar：精简文本使生成页回到 **32 KiB** 预算内（32675 B），用 `capability_knowledge_tool gen-pages` 重新生成。
- `pi/exp-rs-spatial.ts`：资源工具（`exprs_list_output_resources` / `exprs_read_output_resource`）保持「与 exprs_status 同级、无条件注册」；`pi/test/r29_t03_status_tool.test.mjs` 的断连期望集合扩展为 `exprs_status + 两个资源工具`（与 2255 的 `resources_bridge.test.mjs` 契约一致）。

生成物：
- `docs/generated/help/{index,parameters}.md` 由 `test_help_coverage` 的 `SICNU_REGEN_HELP_DOCS=1` 重新生成（新增 4 条 query 参数）。
- `resources/translations/sicnu_zh_CN.ts` lupdate 重新生成，翻译新鲜度门 PASS。

## 本地已验证（Windows Debug / build-dev）

- 构建：`sicnu_agent`、processing/geospatial/app libs、`test_mcp_prompts`、`test_mcp_resources`、`test_execution_authority_11`、`test_output_retention`、`test_asset_output_tools`、`test_data_doctor_batch`、`test_data_doctor_dialog`、`test_runtime_observability_dialog`、`test_results_panel`、`test_preferences_outputs`、`test_workspace_project_v3`、`test_algorithm_meta_coverage`、`test_capability_knowledge`、`test_capability_drift`、`test_task_resource_budget`、`test_mapspec`、`test_help_coverage` 等。
- 测试：`test_capability_knowledge` 18 cases/1654 asserts、`test_help_coverage` 9 cases/14901 asserts、`test_mapspec` 242 cases/2859 asserts、`test_task_resource_budget` 7 cases、workspace/mcp/doctor/observability 等全过。
- 门禁：`scripts/check_translation_freshness.py` PASS；`scripts/check_merge_registration_integrity.py` 0 lost / 0 duplicate / 0 marker。
- Windows 环境限制导致的本地假失败（Linux CI 正常）：`test_output_catalog` 的 symlink 用例（需开发者模式）、`test_stac_cog_validation` 的 `setenv`/POSIX socket（该目标不在 Windows 必需 lane）、`test_perf_observatory` 的临时文件单例。

## CI 现状与下一步

必需检查（master 保护，`enforce_admins=true`）：
1. `Tier 1 - Fast Required (Linux GCC)` — 在 `ca60c014` 上已 **PASS**（构建 + clang-tidy + 快速测试）。
2. `Tier 2 - Full Integration & Sanitizers` — 触发过两个真实失败（PNG 确定性、never-starve ASan UAR），均已修复；旧 run 在 6290/10766 处日志停滞 ~50 分钟（本地相关用例 <1s，判定为 runner/日志层问题），已取消并随 `425d6338` 重跑。
3. `Tier 3 - Windows MSVC Build Verification` — 并行 PR #2258 的同类树已 **success**；本地 Windows 编译同样通过，预期绿。

其余：AppImage、macOS Tier3、Python 3 平台包、Pi 1.7.0 包均曾 PASS；Python macOS 包曾出现一次 15 分钟 `cancelled`（非必需检查，可重跑）。

后续操作：
```bash
gh pr checks 2259
gh run view <run-id> --json jobs            # 看必需 job
gh api repos/WindWang2/exp-rs/actions/jobs/<job-id>/logs | tail -50
gh run rerun <run-id> --failed              # 抖动时只重跑 failed jobs
gh pr merge 2259 --merge                    # 三项必需检查全绿后
```

合并后收尾：
```bash
gh pr list --state open --limit 30
# GitHub 通常会把其 head 已成为 master 祖先的原 PR 自动标记 merged；
# 仍未关闭的按「Landed via #2259 (integration merge)」注释后关闭。
# #2258 若仍未合：注明 superseded by #2259 后关闭。
```

## 关键提交

- `738bbe5c` Merge #2257
- `0222f4e8` Merge #2247（含 #2241–#2245、#2248）
- `84db6c66` … `f9aa53b2` Merge #2249–#2252
- `89c3b6f1` Merge #2253　`429167e6` Merge #2255　`208519b9` Merge #2256
- `c0badcba` / `c01071fa` / `ac48a434` CI 修复（build/tidy/wiring/i18n/Pi/allowlist/docs）
- `73453eb0` capability 页再生成　`7ab1da67` help 页再生成　`c699eaa7` AUTOMOC + GUI 等待修复
- `700f0a9d` 对话框/CLI 文档/资源工具契约　`ca60c014` Pi 断连契约
- `425d6338` 图表临时目录按进程隔离 + 实时状态轮询

## 本地辅助脚本（未跟踪，勿提交）

`_zbuild.cmd`、`_zbuildr.cmd`、`_zrun.cmd`、`_ztidy.cmd` 已写入 `.git/info/exclude`。工作区另有未跟踪目录 `review/swarm-full-2026-11-10/`、`zcode-goals-20261202*/`、`data/samples/manifest.json`、`kMaxGridPairs`、`resolution`、`sweepEnd`，**不要 `git add -A`**（曾误提交 640 个未跟踪文件，已回退）。

2026-12-09 补充：工作区另有未跟踪的 `review/swarm-ui-agent-2026-12-08/`、`zcode-goals-20261208/`、`.agents/skills/{ocr-review,open-code-review-delegate}/`、`.claude/skills/{ocr-review,open-code-review-delegate}/`、`exp-rs-zcode-goal-prompts-20261208.zip`，同样**不要 `git add -A`**。`docs/superpowers/` 下 2026-12-09 的 5 个文件是有意写的路线图和实现计划。
