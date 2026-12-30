# test: 全量快速套件最后九条 —— 源码钉住裁决、偶发消除、测试发现并发安全与钉住影响检查

**未使用 CI，验收全部来自本地命令**（`.planning/fast-suite-last-nine-202612/EVIDENCE.md`：每条声明 ↔ 本地命令 + 退出码）。全程未读取任何远端运行结果或检查状态。基点 `08653f39d8`（#3019 合入后的 origin/master；开放 PR = 0）。

## 处置总览

#3019 移交的 9 条预期失败 + #3002 §6 的 3 条测试基础设施债，**12 条全部处置，deferred = 0**。

| # | 用例 | 处置 | 现象 / 根因 / 修改 |
| --- | --- | --- | --- |
| 1 | `wave5 #2725: data doctor export warns on failure and writes via QFile` | `fixed-test` | `13300e82aa`（PR #3011，UI3-01-F05/F06/F07）把报告写入器换成 QSaveFile 原子交付（X-EN-04）。needle 由一枚 `QFile out(` 更新为 `QSaveFile out( filePath );` + `cancelWriting` + `commit` 三枚（收紧）；标题同步。**更正**：#3019 移交与本 GOAL 把改动归给 `3cd71d0665`（#3013），`git log -S'QSaveFile out( filePath );' origin/master -- src/app/dialogs/data_doctor_dialog.cpp` 唯一命中为 `13300e82aa`（审查 1-1） |
| 2 | `Dynamic estimates reflect actual working sets (QUAC / mosaic)` | `fixed-test` | EN-10-F16（#3007）把 QUAC 估计改为 256-tile 流式工作集、移除 `basis` 字段。断言改钉 256/256/1048576；estimator 不再按 method 分支，DOS 同型；mosaic 段不动 |
| 3 | `re-export never overwrites foreign files…`、`cleanup removes only product-marked staging directories` | **`fixed-source`** | **真实产品缺陷**：#3013 WP C 的 `exportDirectoryIsFullyOurs` 用 `QFileInfo::dir()`（= **父**目录）算 manifest 相对路径，manifest 被判 `delivered/manifest.json` ≠ `manifest.json` → 每个完全自有的导出目录都被拒删（"replace in place" 与 staging 清理静默降级为兄弟路径）。一行修复 `info.dir()` → `QDir( dir )`。回归用例即 #3013 自带、因 D-16 从未运行过的两条（两条转绿；二进制 176 assertions / 6 cases 全绿） |
| 4 | `D8 drift: derived sidecar fields match live descriptors` | `fixed-derived` | EN-10-F15 给活 descriptor 新增 limitation 而 sidecar 未同步。`capability_knowledge_tool gen-meta` 再生成（不手改）：恰 1 文件 +1 行 |
| 5 | `Exit path: GUI and MCP tails share the shutdown pair` | `fixed-test` | X-UI-07-F03（#3011）把两 tail 的 JobEngine shutdown 改为 `if ( … > 0 )` fail-closed（#177 teardown UAF 防线）。needle 钉 fail-closed 形态，`>= 2` 不变（丢任一 tail 仍触发） |
| 6 | `perf observatory verify: O6 baselines before all runs` | `fixed-test` | EN-31-F09（#3012）给 O6 加内容摘要与 in-place 变异检测。needle 更新为 `not added and not mutated and ok_c` + `run_pollution` 机制钉；两条 CHECK_FALSE 不动 |
| 7 | `W4-42 geometric transforms expose real conditioning` | `fixed-test` | EN-01-F02（#3005）：源二阶矩特征比冒充条件数，会错杀共线样本的 Rigid/Similarity。新契约 = 相似/刚性 rung 报中性 `1.0`、affine rung 用 `std::max(kappa, kappaY)`，两枚 needle 皆为实现字符串。**双侧**：这两枚在修复前源码的 Translation 分支本就存在（真回退后仍绿，审查 #1 发现），故把本用例修复前的两枚旧 needle 改为 `CHECK_FALSE`，并要求 `= 1.0;` 出现 ≥ 2 次——真回退到 `1bc4588754^` 时三条全红 |
| 8 | `test_i18n_string_audit` | `fixed-source` | #3005 新增 3 条中文 fail 消息 → `nonui_zh[band_tools.cpp]=23 > file cap 20`。三条英文化。**上限 20 未动**；`processing/algorithms` 其余文件零中文字面量；tr 包装需改写范围外的 `.ts`，弃。audit `GATE PASS`（1037→1034），freshness 0 new / 0 unfinished |
| 9 | `ObiaMainWindow: busy admission covers an in-flight rehydration (_ocr_p1_2818)` | `fixed-test` | 共享状态 = QtConcurrent 全局线程池：in-flight 窗口是 worker 读 4000×4000 栅格的时长，热缓存下毫秒级，admission 拒绝只是"通常"可观察。修复 = 占位门闩：`maxThreadCount()` 个阻塞在 `QSemaphore` 的任务先入队，FIFO 使 worker 确定性排队（queued future `isRunning()=1` 已实证）。无 sleep、无 RUN_SERIAL、无超时加长、产品零改动。隔离 10/10 + 整二进制 5/5 |

四条源码钉住（1、5、6、7）各有突变检查记录（源码临时回退 → 用例失败 → 逐字节还原 → 通过），见 EVIDENCE §1。

## 基础设施三条（#3002 §6）

| 债 | 修复 | 验证 |
| --- | --- | --- |
| I1：PRE_TEST 发现无锁写共享 `_tests.cmake`（两次造成全量作废） | `cmake/SicnuCatchAddTests.cmake`：每二进制的注册表生成串行化在一把 `file(LOCK)` 侧车锁后（fcntl 型：持有者死亡由内核释放，杀掉的 ctest 不可能楔死树；残留锁文件惰性）；upstream 的写入被重定向到无人 include 的 scratch，印章追加其上后**一次 rename** 发布——并发读者只见完整的旧文件或新文件；改名经 `_sicnu_publish`（带 `RESULT`）报告失败而不抛错（wrapper 跑在 ctest 的 include 处理里，致命错误会中断整轮）：改名被拒且目标已存在时保留上一份完整注册表、仅首次发布才退回就地写（`COPY_FILE … RESULT`），目标是目录则拒绝发布；锁超时（默认 120s）响亮降级为既有直写；探测失败的占位路径同样原子发布（暂存名每调用唯一）。助手五条分支经独立 `cmake -P` 探针全部非致命 | 新增 `tests/test_catch_discovery_concurrency.sh`（`LABELS SLOW`）：先取串行基线，再 20 轮 × 两个并发 `ctest -N`，每轮要求双侧 exit 0、两份清单与基线逐字相同、恰好再生成全部注册表。**终版：20 轮 × 30 发现点（2031 用例）PASS，123 秒**（此前两次 146 / 124 秒），无残留；`ROUNDS=00` 被拒（exit 2）。另实证：`kill -9` 持锁者后取锁立即成功；外部持锁 + 1s 超时时 ctest 仅告警、exit 0、总数不变 |
| I2：FAST 测试把 `data/spectral/tools/__pycache__/` 落进源码树 | `PYTHONDONTWRITEBYTECODE=set:1` 入 `cmake/SicnuTestEnv.cmake` 既有注入点（birth-stamp 自动携带到全部 PRE_TEST 用例） | 写入者 = `test_data_swarm_w4_02` 的 importlib 调用：直跑二进制（无注入）产出 `.pyc`（负样本）；ctest 环境下零残留，`test ! -d …` exit 0 |
| I3：`test_faultlab_params_r8` 在发现下没有用例名 | 登记缺 house 惯例的 `TEST_PREFIX` → 补 `test_faultlab_params_r8::` | `ctest -N -R 'test_faultlab_params_r8::'`：0 → **5**；运行 5/5 |

## 工作包 D —— 钉住影响检查（防复发）

- **`scripts/dev/check_source_pin_impact.py`**：扫描 `tests/**/*.cpp` 中形如仓库路径的字符串字面量（**`#include` 行不算钉住**），运行时派生"被钉文件 → 钉它的测试"，不维护手工登记表；变更集 = 工作树 **∪** 自 `--diff <ref>` 以来的已提交变更；用 `ctest -N --show-only=json-v1` 的 `command[0]` 把测试源解析成 ctest 用例（有无 `TEST_PREFIX` 皆可，次要 TU 经 `add_executable` 源列表归属）。每个钉住源必落一桶：RESOLVED / NOT_BUILT / UNMAPPED——后两者都不是静默通过。
- **`scripts/local-gate.sh`（仅 ctest 步）**：未显式给 `--tests` 时，把检查器给出的片段并入 `-R` 选择；diff 基 = 与 `origin/master` 的 merge-base；未构建的钉住测试以 `<exe>_NOT_BUILT` 占位并入（fail-closed，摘要给出构建命令）；检查器任何非零退出（UNMAPPED=3、选择过大=4、其它失败）都会**撤销 ctest 的 PASS**；无 python3 记为 not-executed。显式 `--tests` 保持"整体覆盖"的既有契约（`test_local_gate_semantics` 第 4 条依赖它）。
- **`tests/test_source_pin_impact.py`**：31 个 unittest → OK（扫描 / 映射 / CMake 归属 / 注册表解析 / 名字解析 / 转义 / CLI，以及**门禁并入逻辑** 5 条：沙箱复制 `local-gate.sh` + 假检查器 + PATH 首位假 `ctest`，断言片段并入默认族之后、检查器收到 `--diff <merge-base>`、退出码 3/4/2 各自撤销 ctest PASS 且不并入片段、空片段不改选择、显式 `--tests` 不调用检查器；不碰构建树）。
- **它在本 track 自己身上抓到的一次真漂移**：本 diff 改动的 3 个文件被 12 个既有测试钉住，此前在本树里一个都没构建。并入后 157 例跑出 **1 条红**——`test_buildcitests_swarm_w6b_17::Catch discovery placeholder script writes semicolons losslessly` 钉的正是 I1 改动的占位写路径（`fixed-test`，见下"写范围说明"；其后发布改走的 `_sicnu_publish` 助手又触到同一处一次）。这正是 #3016/#3019 反复遇到的形态，这次在合并前被拦住了。

## 验收（Completion gate）

| gate | 证据 |
| --- | --- |
| 1 | Mission 表十个片段 `ctest -N -R` 匹配数均 1、运行均 100% passed；deferred = 0 |
| 2 | 四条源码钉住 + w6b_17 的突变检查（EVIDENCE §1） |
| 3 | 偶发条隔离 10/10 + 整二进制 5/5；被消除的共享状态 = 全局线程池的调度时序依赖 |
| 4 | harness 20 轮 exit 0；注册匹配 1；`LABELS SLOW` |
| 5 | `test ! -d data/spectral/tools/__pycache__` exit 0；`test_faultlab_params_r8::` 匹配 5、5/5 |
| 6 | 单测 31 OK；人为改动被钉文件 → 输出含该条测试名 + exit 1 → 还原；`local-gate --fast` ctest 步可见 `pin-impact: 3 changed pinned file(s); 157 test(s) selected`、`matched 216` |
| 7 | 失败用例改跳过 = 0；i18n 基线文件零改动；needle 均收紧、等价或由单侧变双侧（审查 #2 逐条确认；条 7 经审查 #1 改为双侧钉）；无一枚放宽为"文件存在即通过" |
| 8 | `bash scripts/local-gate.sh --fast`（终版提交态 `2f24ba7fdc`）→ **exit 0**（686 秒）：configure / build / ctest **216/216**（602 秒，含并入的 157 例钉住测试）/ node 141 pass · 0 fail · 18 skipped / translations / words / github 七步全 PASS；`.github` diff 无输出；EVIDENCE 未调用全量套件 |
| 9 | REVIEW_LOG：三份只读审查全部写入并处置，**P0 = 0，P1 全部 fixed**——#2 对抗审查（首轮 P1 ×2：`#include` 行被计为钉住致片段超 `MAX_ARG_STRLEN`、变更集提交后为空；两次增量各 P3 ×3）；#1 基线审计复核（P1 ×1：条 1 的改动提交归属错误，实为 `13300e82aa`/#3011；P2 ×2：条 7 的 needle 对真回退无判别力 → 双侧钉、终版证据重取）；#3 Standards/Spec（P1 ×1：D-5 决策记录与实现相反 → 更正；P2 ×5：并入逻辑无单测 → 补 5 条、台账 needle 写错、`tests/CMakeLists.txt` 注释失实、状态快照缺行、BASELINE 写范围表漏 `band_tools.cpp`）。P2/P3 fixed / justified / declined 均有决策记录；`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → 0 |
| 10 | GOAL.md 不可判定词命中 0 |

## 资源纪律

`CMAKE_BUILD_PARALLEL_LEVEL=2` 全程；ctest 一律 `-j1` + `QT_QPA_PLATFORM=offscreen`；同树单 ctest（唯一例外是并发 harness，且仅发现阶段）；load 峰 ~11.6 < 24（16 核），RSS 未触发 70%；不新增 ADR / 第三方依赖 / 构建选项；master 只读；无 force push；`.github/**` 零差。未做全图构建：按检查器清单与门禁白名单定向构建。

## 写范围说明

- 产品源改动：`src/agent/widgets/download_center_widget.cpp`（条 3，上表三栏）、`src/processing/algorithms/band_tools.cpp`（条 8，GOAL 自治默认 2 明文规定的"把计数降到上限以下"）、派生数据 1 文件（条 4，经生成器）。
- `tests/test_buildcitests_swarm_w6b_17.cpp`：不在 GOAL 的测试文件清单内，但它钉住的本 track 改动文件 `cmake/SicnuCatchAddTests.cmake`；不更新该钉，本 PR 就会带着一条新红进 master。仅改该用例的 needle（2 条 → 6 条，强度增加；第 6 条来自审查发现的 oracle 缺口）。
- `scripts/local-gate.sh`：两处 hunk 均在 step 3（ctest）内，其余步骤零改动（`git diff -U0` 核对）。

## 过程说明（如实）

- **首版并发 harness 的证据是空的**：清单提取用 `^Test #` 锚定，而 ctest 的用例行带缩进，两份清单实际只剩 `Total Tests` 一行。重启前那次"20 轮通过"只证明了双侧 exit 0 与总数一致，且当时仅 11 个二进制可被发现。终版 harness 改为对照串行基线、断言非空与发现点数，并在 30 个发现点上重跑（三次：146 → 124 → 123 秒，最后一次含 `ROUNDS` 守卫）。修复前的红态未能复现（如实记 not-reproduced；既有损坏证据为 #3002/#3019 的实测记录）。
- **D 包首版对 static-lane 整体漏报**（按二进制名前缀解析，而无前缀的恰好是钉住测试最集中的地方），且提交后即失效（只看 `git status`）——均由对抗审查发现并修复。
- **I1 的三处自引入缺陷**由主代理自查发现并修正（占位暂存名并发截断、发布多一次读写往返、重定向按位置武装在病态顺序下会漏）。
- **审查抓到的三处主代理未见的问题**：条 1 的改动提交归属沿用了 #3019/GOAL 的错误 sha（实为 `13300e82aa`/#3011，审查 #1）；条 7 的两枚新 needle 在修复前源码已存在、真回退仍绿（审查 #1，已改双侧钉并以真回退重做突变检查）；w6b_17 再钉漏带原钉的反向断言（审查 #2 增量，已加回为第 6 条）。
- 机器重启打断过一次全图构建与首个审查子代理；重启后核对了工作树与构建树再继续。全图构建未完成（ENOSPC 中断 + 重启），改为定向构建。
- 条 3 的裁决与静态推演相反：以运行时探针取得拒绝原因后才定位到 `QFileInfo::dir()` 的父目录语义。

## 范围外登记

static-lane 普遍缺 `TEST_PREFIX`（I3 只是其中之一；系统性补齐会改变全量套件的用例名，需专项 track）；`local-gate.sh` 的 words 步硬编码了另一 track 的规划目录；`test_build_wiring_drift` 12 例约 12 分钟却标 FAST；`band_tools.cpp` 的 i18n 整体收口（计数恰在上限 20/20；条 8 英文化的 3 条消息与其余 20 条中文字面量需统一 `tr()` 包装并补 zh_CN 翻译，涉及写范围外的 `.ts`）。详见 EVIDENCE §9。
