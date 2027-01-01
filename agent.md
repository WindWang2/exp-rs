# agent.md — 「合并所有 PR」交接说明

> 生成时间：2026-12-04（本地会话）
> 分支：`merge/all-open-prs-20261203`　PR：**#2259**
> 最新 head：`425d6338`（本文档提交后 +1 个 docs 提交）
> 更新：2026-12-21（**全部 5 个 open PR 已合入 master `61b0c992d`，0 个 open**。见下一节）
> 更新：2026-12-11 深夜（**全部 12 个 open PR 已合入 master `c8562957`，0 个 open**。见下一节）
> 更新：2026-12-11 晚（#2325、#2326、#2327 都已合并，master `a8b371d1`。见下一节）
> 更新：2026-12-11（第五轮结果与第六轮内容。见下一节；12-10、12-09 的记录在其后，保留备查）
> 更新：2026-12-10（第三轮。见下一节；12-09 的记录在其后，保留备查）
> 更新：2026-12-09（第二轮。现状见下一节；「附」之后是 #2259 的原始记录，保留备查）

## 2026-12-21 现状（全部 5 个 open PR 已合入 master `61b0c992d`，0 个 open）

- 用户指示「合并所有PRs」，沿用先例且**永不等 CI**。worktree `../exp-rs-merge-all`，分支 `merge/all-open-prs-20261221`，
  从 `07758c42c` 开出，按时间顺序逐个 `--no-ff`：#2740（产物管理四期）→ #2741（Pi P4/P5 宿主无关化）→ #2742（运行历史中心）→ #2743（主干 CI 转绿 + 第四波清偿）→ #2744（工程自动保存/崩溃恢复/安全模式）。
  **分支保护在这 10 天里已变：`required_status_checks` 整个没有了**（只剩 `enforce_admins=true` + `required_conversation_resolution`），
  直接 `git push origin HEAD:master` 就 fast-forward 成功（`07758c42c..61b0c992d`），不需要解除/恢复保护。5 个 PR 全部被 GitHub 自动标记 MERGED。远端分支都没删。
- **这棵树从未编译过。** 集成合计约 5 个 PR 的量；冲突解决记录：
  - #2742：`.gitignore`/`CHANGELOG` 并集（新段在前）；`agent_copilot_dock_widget.{h,cpp}` 前置声明/成员/include 并集（LineageGraphWidget + ConversationListWidget 都是各自新增）；
    `src/processing/CMakeLists.txt` 链接项并集（`Sicnu::Geospatial` + `sicnu_run_history_core`，库目标在同文件 381 行，核对过）。
  - #2743：`.gitignore`/`CHANGELOG` 并集。
  - #2744：`docs/ui-architecture.md` §38（运行历史）+ §39（会话弹性）按编号顺序并集；其余同类。
  - **`sicnu_zh_CN.ts` 两次合并的教训**：（1）`.ts` 冲突区两侧都是 `<message>` 片段、共享上下文就停在 message 边界中间，
    简单拼接会把两条 message **融合**成一个（多 source，XML 仍合法但 TS 结构坏）——本轮把 12-11 合并时融合的那处也修了；
    （2）一侧为空的冲突块，共享前文常以 `<message>` 开标签结尾，**不要**再插 `</message><message>` 边界，否则会造出空 message。
    验证方法：XML 解析 + 每个 `<message>` 恰好一个 `<source>` 的结构检查（本轮做完是 0 个坏 message；master 原版也是 0）。
  - 措辞类冲突（同一 source 两种译法）一律取 HEAD，等价译法无优劣。
- **#2743 自带的坦白**（它 CHANGELOG 里写的）：全量快速套件**不是绿的**，有宿主/产物类的预存失败和越界产品失败——master 的 CI 红不红不能全算在合并头上。
  另外它的标题说「GCC 编译与离线包守卫」：master 在合并前编译是否已绿，以它为准。
- 下一轮 master CI（推送自动触发）若红，先查本节列的语义合并点，再查各 PR 自带的已知失败。

## 2026-12-11 深夜现状（全部 12 个 open PR 已合入 master `c8562957`，0 个 open）

- 用户指示：「无需CI，直接合并」。按 #2259 先例走本地集成：worktree `../exp-rs-merge-all`，分支 `merge/all-open-prs-20261211`，
  从 `a8b371d1` 开出，按 12-09 的顺序 + 新 PR 收尾逐个 `--no-ff` 合并：#2266 → #2263 → #2262 → #2264 → #2265 → #2267 → #2268 → #2323 → #2328 → #2329 → #2330 → #2331。
  合计 1,119 文件、+51,627/−4,184。临时解除分支保护 → `git push origin HEAD:master`（fast-forward `a8b371d1..c8562957`）→ **原样恢复保护**（已核对）。
  10 个 PR 被 GitHub 自动标记 MERGED；#2263、#2264 没有自动检测，已注释后手动关闭。**远端分支都没删。**
- **这棵树从未编译过。** master 推送触发的 CI 是 run `48786582107`（主 CI）、`48786581992`（Python）、`48786582065`（Pi），12:53Z 起在 `c8562957` 上跑，没等结果。
  除了各 PR 自带的真实失败（12-11 节列的：#2265 的 4 个、#2267 的 CLI 命令表/allowlist/cli_data_doctor、#2268 的 catalog_locale、#2323 的 wiring drift/allowlist/pi_test_suite/i18n），
  还可能有下面的语义合并引入的新问题。下一轮修 master 时先对这些点做编译验证。
- **语义合并决定**（冲突不只是文本并集的地方，日后审查以这些为准）：
  - `rs_scan_pool.{h,cpp}`：#2326 的强析构（先判过期再 waitForDone）保留，#2262/#2264 血统里的弱重复析构删掉（出现了两次，都一样）。注释取并集。
  - `data_doctor_dialog.cpp`：#2267 的结构（`runBatchConcurrent` + try/catch 必落地）+ HEAD 的 R2-02 修复应用到**两条** marshalTo 路径
    （成功和 catch 都 marshal 到 qApp，不在 pool 线程上解引用 QPointer）。
  - `output_export.cpp`：#2323 的分卷导出与 HEAD 的 R2-13 符号链接防护交织。合并结果：分卷模式用确定性暂存名（resume 靠它），
    但叶子一律 `create_directory` 单级创建；resume 复用已存在的暂存树前用 `symlink_status`（不跟随）确认是真目录，种下的符号链接 fail-closed；
    非分卷保留 64 次随机后缀重试。路径转换一律 `sicnu::portable::pathFromUtf8/pathToUtf8`。
  - `results_panel_widget.cpp`：#2323 的 `launchExport` 多记录引擎 + HEAD 的 R2-01 按值拷贝；ort 自动并出的 `launchExport( { *record }, …)` 是坏文本
    （record 已是值不是指针），已修为 `{ record }`；`exportSelection` 残渣已清。
  - `qgsclassificationmainwindow.cpp` 预览点：取 HEAD 的 `outForLog = std::move(outPath)` 语义，下游捕获与 `req.params["output"]` 都已改回 `outForLog`；
    核对过移动后无任何 `outPath` 使用。
  - `.gitignore` / `CHANGELOG.md` / `tests/CMakeLists.txt`：全部取并集。`sicnu_zh_CN.ts` 唯一冲突区对方为空取 HEAD，XML 解析验证通过。
    `CHANGELOG` 的 Foundation Hardening 标题保留 `, PR #2257` 后缀（#2266 带来的写法）。
- **GitHub 新 PR 的注意点**：#2328–2331 是 devin 云会话当天开的（基于新 master），合并干净，只有 #2330 在分类主窗口一处冲突。
- **教训（12-11 深夜）**：
  - `gh api -X PUT .../protection` 的 payload 里 `checks` 和 `contexts` **互斥**，两个都给会 422（`anyOf` 报错）。只给 `checks`（带 `app_id: 15368`）。
  - 链式命令里 `gh api --input - <<EOF` 的 heredoc 在 Git Bash 里没喂进去，保护恢复静默失败——**恢复保护后必须单独 GET 核对**（这次就真没恢复上，补了一遍）。
    用 `--input /tmp/file.json` 可靠。
  - ort 三方合并会把「一侧重构掉的结构」按上下文拼进另一侧的文本里而不报冲突（`{ *record }`、`exportSelection`、preview 点的 `outPath` 捕获都是）。
    语义合并后必须按符号 grep 核对（`exportSelection`、移动后使用、重复定义）。
  - Windows Git Bash 里 `git show origin/master:.github/workflows/ci.yml` 的路径会被 MSYS 转换弄坏，用 `git ls-tree` 验证文件存在性。
  - `git diff --check` 报的 `data/agent/scientific_recipes/lab.lab11_obia_classification.json:44` trailing whitespace 是 PR 自带内容，未动。
- **下一步**：等 master CI（`48786582107`）结果。红了就按上面的「语义合并决定」清单逐个排查编译问题，再处理各 PR 自带的真实失败。
  #2266 合入后是否停止临时解除分支保护（路线图 D5）仍未表态——本次是用户明确指示后才解除的，已原样恢复。
  `../exp-rs-merge-all` worktree 留着备查（分支 `merge/all-open-prs-20261211` = master）。

## 2026-12-11 现状（#2325 / #2326 / #2327 都已合并，master `a8b371d1`）

- **03:41–03:42Z 合并了 #2325、#2326**（用户：「按建议合并」）。都是 merge commit：`506695c0`（#2325）、`b0d820dc`（#2326）；master 上这两次推送的 CI 是 run `48707673608`、`48707743983`，没等结果。远端分支没删。
  **#2327 也在 06:16:40Z 合并了**（用户：「继续，该合并就合并」）：它的 Tier 1（03:09Z）、Tier 2（04:57Z）、Windows 构建（03:23Z）在 68038b26 上都通过，`mergeStateStatus=CLEAN`，合并提交 `a8b371d1`。**master 现在 = `a8b371d1`**。
- **#2325**（分支 `track/ci-gate-trust-202612`，worktree `../exp-rs-ci-gate`）第五轮 run `48568381866`（head `bf153af8`）：
  - **第六轮 run `48613109519`（head `76d5ece5`）：Tier 1 通过，10,789 / 10,789**，ctest 965.57 秒；第五轮（没有排空）是 962.72 秒，
    排空在 CI 上的实测开销是 **+2.85 秒**。六轮里第一次 Tier 1 全绿：此前跑到 ctest 的三轮（第一、四、五轮）每轮都有这一族的失败。
    这和「排空起了作用」相符，但仍是概率性的，一轮通过不是证明。clang-tidy 也过了。**Windows MSVC 构建验证通过**（18:15–21:19Z）。**Tier 2 通过**（10,786 / 10,786，SLOW 70 / 70，0 条 sanitizer 报告；sanitizer 档 ctest 比第四轮重跑多 379 秒，+3.7%，单次对比分不清多少是排空）。**三项必需检查全绿后，已于 2026-12-11 03:41:26Z 合并**（合并提交 `506695c0`）。macOS（非必需）重跑通过（job 149578879610，22:57–00:06Z）。PR 说明 v19。分支已合并；`../exp-rs-ci-gate` 工作树里那两处（本记录的后续更新、`ci.yml` 注释里「约 4 小时 45 分」的更正）没有提交，要进 master 得另开 PR。
  - Tier 1：10,783 个里失败 1 个，没有再卡住（68 分钟）。`test_execution_plane` 的
    `watch token can be removed before the terminal transition (#702)`，`All tests passed` 之后 worker 线程 SIGSEGV。
    **第一次拿到栈**（`[test-crash]`），但可执行文件之外的帧全是 `(no image)`：报告器的文件表只留前 32 个不同的文件。
  - Tier 2、Windows MSVC 构建：推送第六轮时都还在跑（Windows 那一步已 3 小时 35 分，往轮约 2 小时 55 分），被 `cancel-in-progress` 取消，没有结果。Windows 上的新代码（`adopted_thread_watcher.h`、`sicnu_test_main.cpp`）在本机用 build-dev 的 MSVC Debug 选项编过。
  - macOS：作业没有被 runner 领取（容量不足），15 分钟后取消，一个步骤都没跑，与代码无关。#2326 那一轮同样。
- **#2326**：`4d54682b` 修抖动用例后的 run `48592637567`：Tier 1 在 10,782 个里失败 1 个，是同一族的另一个实例——
  `test_task_center::Running cancellation waits for the worker terminal state`，`All tests passed (5 assertions in 1 test case)` 之后 SIGSEGV。
  那条分支没有报告器，也没有栈。**Tier 2 通过**（10,782 / 10,782，SLOW 70 / 70，0 条 sanitizer 报告，21:39Z 结束）、**Windows MSVC 构建通过**（19:51Z）。PR 说明 v9。21:40Z 起只重跑失败的 Tier 1（attempt 2）：**通过，10,782 / 10,782**（22:48Z，ctest 795 秒），这一轮没有再撞上。**三项必需检查全绿后，已于 2026-12-11 03:42:01Z 合并**（合并提交 `b0d820dc`）。第一次败、重跑才过，正是这一族时有时无的样子。macOS 的重跑通过（job 149536766094，21:50–23:34Z）。PR 说明 v11。Tier 1 那个失败是上面那一族，不是 #2326 的改动；那一轮另有 macOS 未执行。
- **产品侧：`JobEngine::shutdown()` 等 worker 的线程收尾结束再返回（PR #2327，分支 `track/jobengine-worker-exit-202612`，worktree `../exp-rs-jobengine-exit`，从 `09a43dfc` 开出，提交 `68038b26`）**：
  - master 上 `shutdown()` 只等 `m_liveWorkers` 归零。这个计数在 `workerLoop()` 返回之后减，之后的 lambda 返回、pthread 退出、线程本地析构（Qt 给被收养线程做的收尾）都没有人等：worker 创建时就 detach 了。
    修法：句柄保留为可 join，计数归零后 join；到 deadline 还在跑的照旧 detach（#1767 / RIO-8 的有界性不变）。干净路径上的 join 不受 deadline 约束，头文件里写明了。
  - 新用例 `shutdown joins workers through TLS destruction`：master 的引擎在 Windows / Linux 上都是 100 / 100 败在 `REQUIRE_FALSE( returnedBeforeTlsRelease )`；修后 100 / 100、200 / 200 通过，整份二进制 30 / 30、50 / 50。MSVC 编译无警告。
  - **A/B（同一棵带 #2325 的 WSL 构建树，只换 `job_engine.cpp`，一用例一进程）**：退出钩子里 `waited > 0` 的进程数，master 的引擎是 595 / 600（键析构延迟 30 ms，每次约 31 ms）、264 / 300（不加延迟，不超过 2 ms）；修后 0 / 900。1,800 次里没有崩溃、非零退出。也就是 master 上 `exit()` 开始时 worker 多半还在收尾，空载时窗口不超过 2 ms。
  - 和 #2325 互补（排空只在测试进程里，这个是产品代码），做法和 #2233 的看门狗修复（`2e605003`）一样。CI run `48684451379`（2026-12-11 00:46Z 起）：**Tier 1 一次通过**（03:09Z 结束；这条分支上没有 #2325 的排空，一轮通过是概率性证据，不是证明），Windows MSVC 构建、macOS、AppImage 也通过；Tier 2 还在跑 sanitizer 套件（02:04Z 起）。**2026-12-11 06:16:40Z 已合并**（合并提交 `a8b371d1`；三项必需检查是对着合并前的 master 跑的，与合并后的 master 没有冲突）。
  - 没证明的：第五轮那次 SIGSEGV 是不是这个窗口（栈里的库没解析出来）。Windows 上它不替代 #2325 的看护线程等待。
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
    （空载下那个进程 `exit()` 时只剩主线程；窗口本身 12-11 晚在别的测试程序上做出来了，见 #2327 那一条，崩溃本身没有复现）。下一次 CI 还有崩溃的话，修复后的报告器会报出库和函数。
- **Windows 严格成对 A/B**（不加负载，每轮 2 + 2，300 轮，5,485 秒）：只带监听器 7 / 600 挂死，监听器 + 改动五（`bf153af8`）0 / 600。
- **其它开着的 PR 被什么挡住**（12-11 06:30 本地核对，取各自最近一轮 CI 的失败用例；共 10 个开着，`#2264`、`#2263` 三项必需检查已绿）：
  - 只被这一族挡住 Tier 1 的：`#2266`（Tier 1 只败 `Classification Task Center keeps cancellation running until its worker exits`：`All tests passed` 之后 `malloc(): unaligned fastbin chunk detected`；
    它的 Tier 2 另败两个，其中 `doctor dialog destroyed mid-examination survives the pool landing` 是 #2326 修的那个 use-after-free）。
  - 自己有真实失败、要各自修的：`#2323`（build wiring drift、Scheduler allowlist、`pi_test_suite`、i18n freshness；Tier 1 另有 1 个这一族，`All tests passed` 之后 SIGSEGV）、
    `#2267`（CLI 命令表、Scheduler allowlist、`cli_data_doctor`；Tier 1 另有 2 个这一族，都是 `All tests passed` 之后同一个 glibc 报错）、`#2265`（4 个，两档相同）、
    `#2268`（Tier 2 的 `catalog_locale` SLOW 用例）。
  - `#2262`：Tier 2 只败 `channel fails in-flight requests when the peer dies (Subprocess aborted)`，是不是这一族没有核对。
  - 这一族在 #2323、#2267、#2266、#2325、#2326 的 Tier 1 里都出现过（逐个看过输出，形态都是断言全过之后才出事），确实是跨 PR 的阻塞项。
    它在 CI 上有三种面貌：worker 线程 SIGSEGV（#2325 第五轮、#2326）、`All tests passed` 之后 glibc 报堆损坏并 abort、进程不退出（#2325 第四轮）。Windows MSVC 构建在所有 PR 上都通过。
    这些 CI 都是 12-07 到 12-09 跑的，master 之后又动过，重跑前先 rebase。
- 下一步：#2325（带上退出排空）、#2326 已合入 master。之后 #2264、#2263 已是 CLEAN，#2266 rebase 后重跑 Tier 1 大概率能解开。
  #2326 的 Tier 1 那个失败在 #2325 的排空合入之前每次都可能再出现，别反复重跑。
  #2327 已于 06:16Z 合并（用户：「继续，该合并就合并」），走的是直接合那条路（`strict=false`）；#2325 + #2327 的组合在 WSL 里测过，6 个测试程序各 150 次全过。其余 PR（#2264、#2263 CLEAN；#2266 rebase 后重跑 Tier 1）不变，都不自动合并。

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
- **把 detached 线程改成可 join 之前，先查遍容器的所有接触点**：可 join 的 `std::thread` 析构会 `std::terminate`。`m_workers` 只有 4 处接触（两次 `swap`、`size()`、`emplace_back`），单例永不析构，所以安全；换一个类未必。
- **测试里造「卡住的线程」，要保证任何退出路径都放行**：断言提前返回留下的闸门会让下一次 `shutdown()` 永远 join 不上，一个干净的失败变成 `***Timeout`。用作用域守卫开闸，让探针自己持有闸门，别依赖两个 `thread_local` 之间的析构顺序。
- **量窗口比量崩溃率可靠**：`libdelay_key_dtor.so` 的小样本撞不出崩溃（每个延迟 2–3 次都是 0），但配合退出钩子的 `[exit-drain] … waited=` 跟踪行（设了 `SICNU_TEST_EXIT_DRAIN_TRACE` 才打印）可以把窗口做成确定性的：master 595 / 600，修后 0 / 600。
- `gh` 在不是仓库的目录里要带 `-R`；`> file && …` 这种写法里重定向会先把文件清空，命令再失败。今天犯了两次。
- **永远不要等 CI**（用户 12-09、12-11 说了三次，最后一次原话「永远不要等CI」，是长期规则）：推送或开 PR 之后核对请求本身成功，把 head、run 号写进记录就收尾，不要挂 `gh run view` 轮询，也不要主动盯 run 状态。
- 合并用 `gh pr merge <n> -R WindWang2/exp-rs --merge --match-head-commit <核对过的 head>`。合完第一个之后，下一个 PR 的 `mergeStateStatus` 会有一两秒是 UNKNOWN，等它回到 CLEAN 再合（`strict=false`，2026-12-11 现查）。

## 2026-12-10 现状（第三轮：#2325、#2326 的 CI 结果）

- `origin/master` = `09a43dfc`（PR #2324 合入，12-10 00:05Z）。原来 9 个待合的 open PR 合入 1 个，
  加上单独提的 #2325、#2326，现在开着 10 个。
- **#2326（`RsScanPool` 退出缺陷）**：重跑 run `48444822064`（head `8cb32f9a`）Tier 1、macOS、AppImage 通过。
  Windows vcpkg 依赖 job 失败是 GitHub runner 失联（`The hosted runner lost communication with the server`），
  没有编译日志（`BlobNotFound`），后面的 Windows MSVC 起初被跳过；该 job 已单独重跑成功，Windows MSVC 也已通过（10:55Z）。Tier 2 失败 1 个 / 10,782：
  `test_runtime_pool_recovery_r5` 的 SIGKILL 崩溃分类竞态（socket EOF 先于 QProcess finished，原因里缺 crashExit/stderr），
  没有 ASan/UBSan 报告，与 RsScanPool 无关；Tier 2 已单独重跑（attempt 3，10:58Z 开始）。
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
    Windows（MSVC Debug）上该用例原版 500 次失败 27 次，修后 500 次 0 次；Linux（WSL Release）修后 500 次也 0 次。
  - 本机 Linux 全量构建已完成：报告器进入 5 个重型测试二进制，冒烟测试 16 条断言通过。
    原始构建顺序 4×300 次、带报告器顺序 4×300 次、带报告器四路并行 4×1000 次，共 6,400 次相关执行全部通过，
    **本机仍未复现退出崩溃**。不再增加本机次数，等 CI 的栈。
  - 当前 CI 是第四轮（run `48463203802`，head `0b9fa56d`）：Configure、编译、clang-tidy、Windows 依赖、macOS、AppImage、Windows MSVC 均已通过。
    Tier 2 失败 2 个 / 10,781（SLOW 70/70 通过，r18_c 通过）：test_device_planner 并发用例 SIGABRT；test_plugin_host_process
    的测试 sink 在并发 unload 中无锁清 map 导致 ASan UAF。两者都不在本 PR 改动路径上；本机 plugin host 100 次通过，device planner Linux 500 次通过；
    Windows device planner 复现过 Catch2 output redirect 断言并卡住，单次 cdb 运行通过。Tier 1 结束后只重跑 Tier 2。
    Tier 1 卡在两条 OBIA Task Center 用例（operator failure、cancellation）直到 360 分钟取消；另有 agent_ops UI dock 1 条断言失败。
    本机 Linux OBIA cancellation 100/100、Windows 单次通过；agent_ops Windows 50/50 通过。OBIA 旧 JobEngine / 修复版各 100 次也全部通过，
    所以不能把 CI 卡死归因于当前 JobEngine 退出竞态。
    **12-10 15:35Z 补记：卡死原因已定位，是退出阶段停滞，见下面「Tier 1 卡死的原因（已定位）」。**
    **Tier 2 单独重跑（attempt 2，09:25–13:39Z）通过**：10,781 / 10,781，SLOW 70/70，0 条 sanitizer 报告，0 个 `[test-crash]` 块。
    Tier 1 没有补跑，这一轮的检查状态是 Cancelled，所以第四轮头上 PR 仍是 BLOCKED。
  - **第五轮（14:29Z 推送）**：head `bf153af8`，run `48568381866`。在第四轮头上加了三个提交：
    `6d94c81a`（OBIA）、`7c53bf44`（agent / trace）接上收尾监听器，`bf153af8`（Windows：离开 `main()` 前等 Qt 的
    收养线程看护线程，见下面「Windows 退出挂死」一节）。PR 说明已改为 v14。
    Tier 1 / Tier 2 / Windows MSVC 构建在盯，结果出来后更新这里和 PR 说明。

### 退出路径只读审查（2026-12-10，待 CI 栈确认）

审查覆盖 `0b9fa56d`，没有改代码。已证明的事实：

- Catch2 的监听器排在 reporters 前，所以 georef / classification 打印 `All tests passed` 时，
  `TaskCenterLifecycle::testRunEnded()` 已经返回；它们的崩溃不在第一次 `shutdown()` 里面。
- agent / trace 两个文件没有这个监听器，第一次显式关停可能要到 `exit()` 的 `~TaskCenter()`。
- `JobEngine` 的 worker 是 detach 的；lambda 先 `m_liveWorkers.fetch_sub()`，再解锁、通知、返回，
  之后才是 `std::thread` 状态销毁、pthread 退出和 TLS 析构。`shutdown()` 只等计数器归零（`job_engine.cpp:826-845`、`:318-323`）。

待栈验证的假设，按优先级（12-10 晚：Windows 上的退出挂死已经证实第 2 条，见下面「Windows 退出挂死」一节）：

1. **worker 计数归零 ≠ 线程已经退出。** `shutdown()` 返回后 `exit()` 开始静态析构，worker 可能还在线程/TLS 收尾。
   若栈显示 worker 在 `__call_tls_dtors`、`QAdoptedThread::~QAdoptedThread`、`tcache_thread_shutdown`，或主线程在
   `__cxa_finalize` 里 abort，就支持这一条。它能同时解释四条用例，也符合 CI `-j4` 比本机串行更容易撞窗口。
2. **agent 的失败路径可能早退。** `waitForPipeline()` 在 `isFailed` 时就返回，而 worker 可能还在级联取消、
   `WorkflowRunCoordinator` 的直接回调或同步 checkpoint IO；agent 文件没有监听器。若 worker 栈在
   `WorkflowRunCoordinator::onTaskUpdated` / `persistRun` / `saveCheckpoint`，就支持这一条。
3. **终态状态先可见、完成尾部后执行**可能让分类测试的栈上对象先销毁；但直接 UAF 证据不足，优先级低于前两条。
4. **5 秒超时放弃 worker** 后，晚到的 `JobEngine::notify()` 会裸调 `TaskCenter::onJobRecord()`；若栈显示
   `onJobRecord` 且崩溃明显晚于 5 秒才支持。georef 整个进程约 0.36 s，不像这一条。

不支持的假设：这四个用例的失败路径没有构造 `QCoreApplication`，也没有走到 `ProtocolServer`；
Catch2 自定义监听器本身无状态。不要在没有栈的情况下把问题归到 Qt 应用析构或 ProtocolServer。

**下一步只看报告器的线程标签：** worker 的 TLS/pthread 帧 → 假设 1；worker 的 coordinator/checkpoint 帧 →
假设 2/3；worker 的 `onJobRecord` 且晚到 → 假设 4；主线程只在 `__cxa_finalize` → 某个库的静态析构。

### OBIA 测试收尾监听器（已推送，`6d94c81a`）

- 提交 `6d94c81a`：`tests/test_obia_task_center.cpp` 包含已有的 `support/task_center_lifecycle.h`。
  Tier 1 run `48463203802` 卡在两条 OBIA 用例直到 360 分钟取消，清理时仍有两个 `test_obia_task_center` 进程；
  该文件原来没有 run-end 监听器，第一次显式关停可能要到 `exit()` 的 `~TaskCenter()`。
- Windows / Linux：完整 4 个用例 / 24 条断言通过，取消用例各循环 100 次 0 失败。
- 旧 JobEngine / 修复版各 100 次也全部通过，所以这条监听器**不宣称**修复独立的 worker 线程/TLS 退出竞态。
- 已随第五轮推送（14:29Z），新一轮完整 CI 同时覆盖 Tier 1 / Tier 2。

### Tier 1 卡死的原因（2026-12-10，已定位）

- **不是用例中途挂死，是退出阶段停滞。** 本机 Linux 用不带监听器的 `test_obia_task_center`（第四轮 CI 的状态）复现：
  4 个用例并发、不钉核，约 3,000 次运行里复现 1 次：`operator failure surfaces as a failed task` 打印 `All tests passed (3 assertions in 1 test case)` 之后
  又活了 30 秒以上（超时后立刻去附加时进程已经自己退出，这一例没抓到栈，也说明至少有一档是有限时长的拖延）。
  Windows 上旧构建（没有监听器、没有看护线程等待）第 12 轮同样在 `All tests passed` 之后挂在 `exit()`。
- **Windows 栈（pid 150132）**：`exit()` → `LdrShutdownProcess` → Qt6Svgd 的 `DllMain`（进程分离）→ 它的 onexit 表 →
  静态析构 → `QBasicMutex::lockInternal()`（Qt 6.8.0 `qmutex.cpp:640`）→ `futexWait` → `WaitOnAddress(INFINITE)`。
  等的地址是 `Qt6Cored+0xED8008`，值是 3（已锁且有等待者）：一把 Qt6Core 的静态 `QBasicMutex`，就在资源注册表那组
  静态数据里（`0xED80C0` 那把这次是空闲的），看护线程表里还挂着 1 个待处理项。也就是某个线程持有这把锁时被 `exit()`
  杀掉——和「Windows 退出挂死」一节是同一个根因、同一组锁（离开 `main()` 时还有线程活着），只是这次不是 `0xED80C0` 那把。
  帧的函数名是按 Qt 导出表换算 RVA、再用 `.pdata` 取函数边界、逐条对照 Qt 6.8.0 源码和断言字符串定下来的
  （`pe_funcs.py`、`inspect_hang5.cmd`）；`kn` 里的「最近导出符号 + 大偏移」不是函数名。
- **为什么整个 Tier 1 停住**：ctest 没有任何超时（`sicnu_discover_tests` 不带默认 `TIMEOUT`，Tier 1 的
  `ctest … -j4 --output-on-failure` 也没有 `--timeout`）；`RUN_SERIAL` 的测试要求没有别的测试在跑才能启动，
  两个不退出的进程把后面的队列全堵住。清理时孤儿进程只有 ctest 和两个 `test_obia_task_center`。
  这两点本机最小工程验证过（`ctest_timeout_probe.sh`）。
- **监听器够不够（Linux 上还没有统计证据）**：WSL 带监听器（完整构建，对应第五轮）4 个用例并发 800 轮（3,200 次）
  0 挂死 0 失败，但不带监听器约 3,000 次里也只复现 1 次——按这个率，监听器完全无效时 3,200 次全不挂的概率约 34%，
  **说明不了监听器有效**。CI 上 4 个 OBIA 进程挂了 2 个，说明 4 核被占满时发生率高得多；
  正在用 `taskset -c 0` 把 4 个进程钉在同一个核上制造争用重做（`obia_exit_wsl.sh`）。
  Windows 上 `bf153af8` 的看护线程等待按机制应当覆盖这一形态（等的是线程，不是某把锁），
  但对 OBIA 这个二进制还没有单独做红绿。
- **已知缺口**：没有监听器的测试二进制仍然可能这样挂（清单 60 个文件）；一旦挂了，CI 还是空等到被取消。
  `ctest --timeout` 能把它变成带输出的 `***Timeout`（本机验证：没有显式超时的用例按全局值判超时，显式 `TIMEOUT` 不受影响，
  `--output-on-failure` 会打印用例自己的输出，串行测试随后能跑）。Tier 1 里最慢的 FAST 用例 105 秒，sanitizer 档同样的
  FAST 标签能到 677 秒，所以全局值取 1800 秒。**还没有加**：PR 事件是 `cancel-in-progress`，现在推送会取消第五轮，等结果再定。
- **产品侧含义**：`~TaskCenter()` 在 `exit()` 的静态析构里跑完整的 `shutdown()`（取消、关引擎、
  `shutdownSharedWorkerPool()`、碰 `ArtifactGC`，`task_center.cpp:502-618`），此时其它单例可能已经销毁、worker 可能还在跑。
  监听器把这一步提前到一切还活着的时候；应用自己退出前必须显式调 `TaskCenter::instance().shutdown()`，不能靠静态析构。

### agent / trace 测试收尾监听器（已推送，`7c53bf44`）

- 提交 `7c53bf44`：`tests/test_agent_workflow_executor.cpp` 和 `tests/test_trace_chain_8.cpp` 包含已有的
  `support/task_center_lifecycle.h`。这两个文件都曾在 `All tests passed` 后崩溃，且原来没有 run-end 监听器。
- Windows 完整套件通过（agent 4 用例 / 18 断言，trace 6 用例 / 57 断言）；Linux 完整套件也通过，
  两条历史崩溃用例各循环 100 次 0 失败。Windows agent 长循环两次卡住：不是断言失败，也不只是外层 shell——测试进程自己在 `exit()` 里挂死了，见下面「Windows 退出挂死」一节。
- 与 OBIA / classification 一样，这是逐文件接线，不加全局 Catch2 钩子；不宣称修复独立的 worker/TLS 竞态。
- 已随第五轮推送（14:29Z）。

### JobEngine worker 退出竞态：本地红绿修复（未提交、未推送）

- 独立 worktree：`../exp-rs-jobengine-exit`，分支 `track/jobengine-worker-exit-202612`，从 `origin/master` `09a43dfc` 开出。
  目前只有工作区改动，没有提交、没有推送、没有提 PR。
- 修法：worker 不再在 spawn 时 detach，而是保留 joinable `std::thread` 句柄。`shutdown()` / `shutdownForTests()`
  先按原 deadline 等 `m_liveWorkers` 归零；归零后 `join()` 所有句柄，等 lambda、pthread、TLS 真正结束；
  超时则 detach，保留原来的有界放弃语义。`TaskCenter` 不需要改。
- 回归测试 `shutdown joins workers through TLS destruction`：worker 的 `thread_local` 析构器进入后阻塞在
  promise 上；旧实现会提前返回，修后必须等释放。测试总是先释放再断言，失败不会遗留阻塞 worker。
- Windows（MSVC Debug，现有构建树原始命令重编/重链接）：旧实现该用例失败（`returnedBeforeTlsRelease == true`）；
  修后新用例通过，完整 `test_r27_t02_job_engine` 5 个用例 / 35 条断言通过；新用例循环 100 次 0 失败。
- Linux（WSL archlinux，GCC 16 / Qt 6.12，Release）：同样先红后绿；完整 5 个用例 / 35 条断言通过；
  新用例循环 100 次 0 失败。换上该修复后重编 4 条历史崩溃用例，各循环 300 次也全部通过、无 crash 标记。
- `check_scheduler_gate.py` 通过（61 个命中全部在 allowlist）；`git diff --check` 通过。
- 残留边界：deadline 仍只约束 `workerLoop()` 退出；如果某个 TLS 析构器自己卡死，clean `join()` 会等它。
  这是「关机必须等线程真正结束」与「TLS 析构器永不返回」之间的固有冲突，本次没有引入平台定时 join。
  从 worker 线程调用 `shutdown()` 仍走 timeout/detach 路径，不能同步保证自身退出。

### Windows 退出挂死：证据链（2026-12-10，持锁线程已证实）

本机循环 agent 同步用例时，测试进程两次卡死在 `exit()` 里（build-dev 原始二进制一次、只重链了监听器的版本一次）。
用 cdb 非侵入附加取到的栈和锁状态，配合在 `ucrtbased!exit` 处断下的线程普查（原始二进制 40 次、监听器版本 12 次）：

- **主线程卡在哪**：`exit()` → `LdrShutdownProcess`（`sicnu_operators.dll` 的 DLL_PROCESS_DETACH）→ atexit 析构 →
  `qCleanupResources_python_environments()` → `qUnregisterResourceData(3, …)` → `qt_scoped_lock(resourceMutex())` → `WaitOnAddress`。
  rcc 给每个 `.qrc` 生成的源文件里都有一个全局 `dummy`，析构时注销资源；注销要拿 Qt 的资源注册表锁。两个样本卡在同一把锁上。
- **锁的状态**（对照 Qt 6.8.0 源码：`QRecursiveMutex::count` 只记递归重入，`owner=线程, count=0` 就是正常持有）：
  样本 1 `owner=0x1d604`，而进程里只剩主线程 `0x20638`——持锁线程已经不存在。
  样本 2 `owner=0`、锁字 3（已锁且有等待者）：持有者停在获取或释放的过程里，没能确认是哪个线程。
- **谁在跑**（原始二进制，断在 `ucrtbased!exit`）：平均 16.8 个线程；**39/40 次有 JobEngine worker 还在跑收尾**——
  `TaskCenter::taskUpdated` → `WorkflowRunCoordinator::onTaskUpdated`（`Qt::DirectConnection`，`workflow_run_coordinator.cpp:755`）
  → `persistRun()` 同步写检查点（CreateFileW / FlushBuffersFile / ReplaceFileW / WriteFile）和 jsoncpp 序列化。
  第 27 次快照之后进程没在 90 秒内退出，调试器下复现了挂死；快照那一刻资源锁是空的，
  所以决定性的时刻是稍后其它线程被终止的瞬间，不是进入 `exit()` 的瞬间。
- **监听器版本**：平均 4.2 个线程，退出时没有任何 JobEngine worker（0/12），`testRunEnded` 的 `TaskCenter::shutdown()`
  确实把 worker 挡在了退出之前；但**监听器不消除挂死**（四路并行循环 4/160，约 40 次一次；空载时 0–1 次 / 80）。
  12 次里仍有 3 次（run 2/7/10）有一个 Qt 内部线程不空闲，停在 `qthread_win.cpp:212` 的 `QThreadPrivate::finish(thread)` 调用点。
- **持锁者是谁（已证实）**：Qt 的**收养线程看护线程** `qt_adopted_thread_watcher_function`（Qt 6.8.0 `qthread_win.cpp:158`）。
  非 Qt 创建的线程（`std::thread`，如 JobEngine worker）第一次碰 Qt 就被「收养」，句柄登记进静态表；它退出时由看护线程代跑
  `QThreadPrivate::finish`，`join()` 不覆盖这段。看护线程第一次干活要走 Qt 的惰性初始化
  （`QLoggingCategory` → `QLoggingRegistry` → `QLibraryInfoPrivate::paths` → `QFileSelector` → `QResource`），
  期间持有资源注册表锁；`exit()` 一开始就终止其它线程，看护线程死在持锁状态。
  证据：线程起始地址是 Qt 传给 `CreateThread` 的跳板（`Qt6Cored` RVA `0xDCBA`）；5 个新样本里资源锁 `owner` 字段
  **逐一等于** `qt_adopted_thread_watcher_id`（`0x1d3b0` / `0x2094c` / `0x1d0b0` / `0x177f4` / `0x10b1c`），
  收养句柄表停在 2 项（唤醒 event + 1 个待处理线程）。
- **因果链**：`markTaskCompleted` 在持锁段里调 `queueTaskUpdatedLocked`（`task_center.cpp:3527`），它当场 `wakeAll`；按状态轮询的等待方由此返回，
  同一个 worker 接着在锁外 `flushPendingSignals()`，
  直接连接的 `onTaskUpdated` 同步做检查点 IO。进程退出时这段收尾还在跑——这是原始二进制多出来的一层，
  worker 被终止时持有的其它锁和堆同样可能让静态析构卡住；资源注册表锁本身是看护线程持有的，见上面「持锁者是谁」。
  也就是假设 2 在 Windows 上被普查证实；假设 1（计数归零后线程没有 join）在 Linux 上的对应路径是下面「验证」里的推论，仍没有直接证据。
- **修复**：监听器挡住 worker 的收尾（OBIA / agent / trace 三个文件已接上）；Windows 上在 `tests/sicnu_test_main.cpp`
  离开 `main()` 前等看护线程自己退出（`tests/support/adopted_thread_watcher.h`：进程内枚举线程，找「无线程描述且起点在 QtCore 里」
  的那个，通常等 10–25 ms，上限 2 秒，只用 Win32、不加链接依赖）；JobEngine 关停后 join 线程（本地修复，未提交）。
  验证（Windows 本地，循环都带看门狗）：带诊断输出的 12 次里 9 次在 `main()` 结束时检测到看护线程、等 18–24 ms 到它退出，0 挂死——排空在每一种有看护线程的情形下都成立，这是主要证据。统计上：带排空的最终版 0/260（四路并行 0/160、纯 CPU 占满的配对 A/B 0/100）；只带监听器的基线 7/420（四路并行 2/80、2/80、0/80、3/80，配对 A/B 0/100），按 2.2% 的基线率 260 次全不挂的概率约 0.3%。两臂不是严格同时跑的，配对 A/B 那一轮没有造出红，所以以机制证据为主。Linux 上的对应推论（未证实）：`qthread_unix.cpp:87` 的 `destroy_current_thread_data` 在**线程自己退出时**跑同一个 `QThreadPrivate::finish`，所以 worker 的线程退出路径本身就在做 Qt 收尾，`JobEngine::shutdown()` 只等计数归零挡不住它。
- **没动的产品侧缺口**：`waitForPipeline` 先于协调器收尾返回，任何紧接着返回 `main` 的嵌入方都会撞上；
  应用本身退出时同样有 `std::thread` 工作者被 Qt 收养，同一机制可以让应用退出挂死；
  `WorkflowRunCoordinator::drainPersists()` 已有但没接进退出序列。
- **没有证明的**：Linux 上 `All tests passed` 之后的 SIGSEGV 是不是同一段收尾（仍没有 `[test-crash]` 栈，等监听器提交的新一轮 CI）；
  OBIA 那次停滞在 Linux 上具体停在哪一行（原因已定位，见上面「Tier 1 卡死的原因」；那一个进程在超时后自己退出了，
  没抓到栈，观察循环还在跑）；
  样本 2（`owner=0`）的持锁线程，机制上多半也是看护线程在取锁途中被终止，但没有逐一对上。
- 工具：`%TEMP%\exp-rs-scanpool\scripts\` 下 `dump_hang*.cmd`、`hang_calls.py`、`hang_mutex.py`、
  `inspect_hang3.cmd`（一次取看护线程静态块 + 资源锁 + 各线程栈）、`inspect_qpm.cmd`（解析 IAT 导入）、
  `qt_exports.py`（Qt 导出跳板解析）、`hang_rate2.sh`（带看门狗的挂死率循环）、`ab_hang.sh`（同负载配对 A/B）、
  `census.sh` / `census.cdb` / `census_summary.py`，日志在 `out\hang\`。Qt 6.8.0 的相关源码在 `%TEMP%\exp-rs-scanpool\qt-src\`。
  坑：挂在 `exit()` 里的进程 `timeout` 和 `taskkill` 都杀不掉，普通循环会被它卡死；
  `CreateToolhelp32Snapshot` 在本机要 0.5 秒以上（约 17,700 个系统线程），不能放进轮询；
  `NtQueryInformationThread` 查线程起始地址需要 `THREAD_QUERY_INFORMATION`，`NtGetNextThread` 的 `SkipTerminated=TRUE` 在本机恒失败。
  坑：tasklist 里 16 K / 0 CPU / 状态 Unknown 的进程不一定是僵尸；`kn` 的「最近导出符号 + 大偏移」不是函数名，要逐帧 `ub`；
  `-cf` 脚本不能和 `-g` 同用；断点用 `bu`；某帧真实的 `rsp` 用 `.frame /r N` 取。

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
- 待合的 open PR **9 个，0 个合入**，合计 +48,373 / −4,107 行、1,124 个文件（2026-12-09 晚 `gh pr list`；不含下面单独提的两个修复 PR #2325、#2326）：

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
  PR 是 **#2325**。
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
  修法就是给 `RsScanPool` 加析构函数：先把在途的代数全部判为过期，再 `m_pool.waitForDone()`，然后才轮到成员销毁。
  **已修**：PR #2326（分支 `track/rsscanpool-exit-uaf-202612`，提交 `f43f5fd9`），带回归测试。
  Windows 本地未修复时该用例 70 次全失败（`mutex destroyed while busy` 或段错误），修复后 200 次 0 失败；CI 结果未出。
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
gh pr checks 2325
gh run rerun <run-id> --failed      # 中止一族，最多 2 次
gh pr merge 2325 --merge            # 三个必需检查都绿之后

gh pr checks 2326                   # RsScanPool 退出时 use-after-free
gh pr merge 2326 --merge            # 同上；与 #2325 文件不重叠，先后都行

# 2. 再逐个落地。顺序：#2266 → #2263 → #2262 → #2264 → #2265 / #2267 → #2268 → #2324 → #2323
gh pr view <N> --json mergeable,mergeStateStatus,statusCheckRollup
gh run rerun <run-id> --failed      # 同上，最多 2 次
gh pr merge <N> --merge             # 三个必需检查都绿之后
```

- 修复 PR 只管分类文件。它的 Tier 1 若红在另外两个文件的中止上，按抖动重跑；根治要把这个头补到那两个文件和其余候选里。
- #2266 自己的 Tier 2 还红着：一条是它新增的测试暴露的 `RsScanPool` 缺陷（已单独修，PR #2326，合入后再看），
  另一条是 `tests/test_r18_c_progress_units.cpp:284`（`5 == 4`），还没查。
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
