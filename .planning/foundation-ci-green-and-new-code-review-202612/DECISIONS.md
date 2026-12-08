# DECISIONS — foundation-ci-green-and-new-code-review-202612

每条：背景 → 选项 → 取定默认 → 依据。全 track 追加式。

## D-001 平台差异：Windows 指令按 Linux 等价执行

- 背景：GOAL 在两处以 Windows/PowerShell 形式给出指令；本 host 是 Linux（zsh）。
- 选项：(a) 在 Windows 语义下放弃执行记 not-executed；(b) Linux 等价替换。
- 取定：(b)。
  - Phase 0 第 2 步 `APPDATA` 变通 → 直接 `gh auth status`（Linux 无该问题；实测已登录 WindWang2）。
  - Build resources 的 `tasklist` → `free`/`ps`/`top -bn1`；`uptime` 原样可用。
- 依据：GOAL 本身写明「Measure RSS with `tasklist` on Windows (`ps` on Linux)」，已预设双平台语义。

## D-002 R1 目标用例改判：#3656（断言原文优先），#5807 仅复验

- 背景：GOAL Mission/Completion gate 写的是 `#5807 test_workflow_crash_recovery_r4::edge: an empty DAG is refused...`；但 Phase 0 抓取的 run 47751493057 失败日志显示唯一失败用例是 `#3656 Classification Task Center keeps cancellation running until its worker exits`（5 断言全过后 `malloc(): unaligned fastbin chunk detected` 堆损坏中止）；该日志中 `Test #5807` 无命中。
- 选项：(a) 按原文只盯 #5807；(b) 按 Autonomy default #1「CI 失败以 Phase 0 抓取的断言原文为准」改判 R1 目标为 #3656，同时对 #5807 按 gate 1 原文跑 `--repeat until-fail:20` 复验。
- 取定：(b)。R1 = 修复 #3656 堆损坏 + `ctest -R test_workflow_crash_recovery_r4 -j1 --repeat until-fail:20` 全绿双证据。
- 依据：Autonomy default #1 明文；且 gate 1 的命令行本身仍被执行，原文要求未丢失。

## D-003 与开放 PR 重叠文件的剔除

- 背景：#2263 触及 `src/processing/framework/task_center.{cpp,h}`；#2265 触及 `src/geospatial/cog/cog_remote.{cpp,h}`；两者均与本 track Write scope 重叠。
- 取定：四文件全部剔除出 Write scope：复审可读可报，修复记 `deferred-owned-by-2263` / `deferred-owned-by-2265`。R1 若根因落 `task_center.cpp`：生产侧修复随 #2263；本 track 在 tests/**（属本 track）内消除测试侧时序依赖并保持 oracle 强度，PR_BODY 声明指向。
- 依据：GOAL Phase 0 第 3 步「本文 Write scope 内与之重叠的文件一律剔除并记 DECISIONS.md」+ Autonomy default #2。

## D-004 新开放 PR #2265 纳入 OWNED_BY_OPEN_PR

- 背景：GOAL 基线列了 3 个开放 PR；Phase 0 实测有 4 个（新增 #2265，`fix/ocr-delegate-egress-20261208`，触及 `src/geospatial/cog/cog_remote.*` + `src/agent/**` 出口门禁 + 5 个 tests）。
- 取定：纳入 §3 表并按 D-003 剔除重叠；不等待、不基于它运行任何 CI。
- 依据：Phase 0 第 3 步要求取得当前实况；#2265 不覆盖 Mission ≥ 50%，不触发停止条款。

## D-005 configure 参数：OpenCV_DIR 来自主 checkout 缓存

- 背景：`cmake --preset dev-default` 首跑 exit 1（`sicnu_processing requires OpenCV`）；主 checkout `build-dev/CMakeCache.txt` 含 `OpenCV_DIR:UNINITIALIZED=/home/kevin/.cache/exp-rs-agent/opencv5-prefix/lib/cmake/opencv5`。
- 选项：(a) 安装系统 OpenCV（新增依赖，违反 Autonomy default 7）；(b) 复用主 checkout 已验证的 opencv5-prefix 路径。
- 取定：(b)，`cmake --preset dev-default -DOpenCV_DIR=<该路径>`。该路径是既有本机缓存的复用，不是新依赖。
- 依据：Build entry 条款只要求经由 presets 配置并记录退出码；defect D-028 禁的是 repo 根部过期的 `configure_*.cmd`。

## D-006 （占位：R1 根因判定后回填）
