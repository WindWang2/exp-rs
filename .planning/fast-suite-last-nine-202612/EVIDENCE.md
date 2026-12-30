# EVIDENCE — fast-suite-last-nine-202612

原则：每个能力声明 ↔ 一条本地命令 + 退出码；未执行的明确标 `not-executed`。不读取任何 CI 运行结果。所有 ctest 命令：`QT_QPA_PLATFORM=offscreen`、`-j1`；同一构建树同时只运行一个 ctest（唯一例外是并发 harness 本身，且仅限发现阶段 `ctest -N`）。

构建树：worktree 内 `.build/linux-dev`（`linux-dev` 预设；`CMAKE_BUILD_PARALLEL_LEVEL=2`）。

## 0. Phase 0（2026-12-29）

| # | 命令 | 结果 |
| --- | --- | --- |
| 0.1 | `git fetch origin --prune` | exit 0 |
| 0.2 | `git rev-parse origin/master` | `08653f39d803257be6532d899e4bdb99562511ed`（#3019 已合入；DECISIONS D-1） |
| 0.3 | `git log --oneline 8ef6a2daa..origin/master` | 12 条，粘 BASELINE §0 |
| 0.4 | `gh auth status` | Logged in (WindWang2, keyring) |
| 0.5 | `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]`（0 开放 PR） |
| 0.6 | `git worktree add ../exp-rs-fast-suite-last-nine-202612 -b zcode/fast-suite-last-nine-202612 origin/master` | exit 0，HEAD `08653f39d8` |
| 0.7 | `cmake --preset linux-dev`（worktree） | exit 0 |
| 0.8 | `git check-ignore -v .planning/fast-suite-last-nine-202612/GOAL.md` | 命中白名单 `!.planning/fast-suite-last-nine-202612/*.md` |
| 0.9 | `git check-ignore .planning/fast-suite-last-nine-202612/GOAL.md` | 无输出，exit 1（未被忽略；DECISIONS D-3） |
| 0.10 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |
| 0.11 | 定向构建 9 个 target（八个九条用例二进制 + `capability_knowledge_tool`，3562 条边） | exit 0 |

- 定向基线（九条的 `ctest -N -R` 匹配数、运行结果、失败断言原文）与四条源码钉住的裁决材料：BASELINE §2–§3、§7。
- 资源：load 峰 ~11.6（16 核，阈值 24，未触发 `-j1`）；RSS 未达 70%。
- 构建策略（DECISIONS D-7 / D-11）：全图构建两次放弃——首次因共享宿主上耗时过长改定向（28,846 边）；重启后的全图尝试遇 ENOSPC 中断、随后随应用重启被打断（剩 ~2300 编译 + 1480 链接）。最终按检查器清单定向构建 12 个钉住测试（370 条边）与门禁白名单 12 个目标（136 条边）。`local-gate --fast` 的 build 步只构建受影响 target，不依赖全图。

## 1. 突变检查（Completion gate 2）

每条 `fixed-test` 的"源码临时回退 → 测试失败 → 还原 → 测试通过"。源码契约测试直接读文件文本，突变与还原均为文本级，以 `git diff` 为空判定逐字节还原。

| 条 | 突变 | 突变态结果 | 还原后结果 |
| --- | --- | --- | --- |
| 1 | `src/app/dialogs/data_doctor_dialog.cpp:403` `QSaveFile out( filePath );` → `QFile out( filePath );` | `./tests/test_app_wave5_review2739_pins` → **FAILED**（:103，`1 failed`） | `git diff` 空；**All tests passed (30 assertions in 5 test cases)** |
| 5 | `src/app/main.cpp` MCP tail `if ( …shutdown() > 0 )` → `if ( …shutdown() /* MUTATION */ > -100 )`（一个 tail 的 fail-closed 门失效 → needle 计数 1 < 2） | `./tests/test_exit_path_contracts_r4` → **FAILED**（:85，`3/4 test cases`） | `git diff` 空；17 assertions 全绿；`ctest -R 'wave5 #2725: data doctor\|^Exit path: GUI and MCP tails' -j1` → **100% passed out of 2** |
| 6 | `scripts/bench/perf_observatory_verify.py` `report.add(not added and not mutated and ok_c,` → 旧形 `report.add(not added and ok_c,` | `./tests/test_buildci_swarm_w2b_18` → **FAILED**（:43，`1 failed`） | diff 空；**All tests passed (9 assertions in 1 test case)** |
| 7 | **真回退**（审查 1-2 后重做）：`git checkout 1bc4588754^ -- src/processing/algorithms/geometric_transform.cpp`（EN-01-F02 修复前源码） | `./tests/test_processing_swarm_w4_42` → **FAILED**（:79、:80、:81 三条——`lambdaMax / lambdaMin` 与 `centered source second moments` 两枚 `CHECK_FALSE` + `count( "result.conditionNumber = 1.0;" ) >= 2`；`1 failed`） | `cmp` 与突变前备份逐字节一致、`git status` 空；**All tests passed (83 assertions in 13 test cases)** |
| w6b_17（终版 6 条钉） | (a) 审查 2-E1 的缺口形态 M2：保留暂存发布，另加一行直接 + 未加引号写 `file(WRITE "${_ctest_file}" ${_placeholder_script})`；(b) 发布去掉 `_sicnu_publish`，改回裸 `file(RENAME …)` | `./tests/test_buildcitests_swarm_w6b_17` → (a) **FAILED**（:45，第 6 条）、(b) **FAILED**（:46，第 5 条）；各 `1 failed` | 两次 `cmp` 与突变前备份逐字节一致；**All tests passed (14 assertions in 2 test cases)** |

条 7 的首次突变尝试无效（仅在行尾加注释，needle 子串仍在；且两处出现只改了一处）。**第二次突变（两处 `= 1.0;` :221 与 :295 同时改成不含 needle 子串的表达式）亦被审查 1-2 判为不构成"回退到旧写法"**：`:295` 是 Translation 分支（不是"层级包装"），而两枚正向 needle 在修复前源码里本就存在于该分支——即旧写法被忠实回退时测试仍绿。上表的真回退与双侧钉据此重做；突变必须是"回到修复前的源码"，而不是"移除 needle 子串"。

## 2. 轮次表（处置与提交）

| 轮 | 条目 | 处置 | 验证 | commit |
| --- | --- | --- | --- | --- |
| R0 | — | 基线与裁决材料落盘 | BASELINE.md | `d0251e41f2` |
| R1 | 3a+3b | `fixed-source`：`exportDirectoryIsFullyOurs` 以 `QFileInfo::dir()`（父目录）算 manifest 相对路径（DECISIONS D-9） | `./tests/test_download_center_restore` 176 assertions / 6 cases 全绿；ctest 2/2 | `65bd085a00` |
| R1 | 1、5 | `fixed-test`：needle 更新为新契约（条 1 由一枚收为三枚；条 5 钉 fail-closed 形态，`>= 2` 不变） | 突变检查 ✓；ctest 2/2 | `43904e6083` |
| R2 | 6、7 | `fixed-test`：needle 更新为新契约（条 6 加 `run_pollution` 机制钉；条 7 钉中性 1 + affine 真实条件数） | 突变检查 ✓；ctest 2/2 | `3e20139a2c` |
| R3 | 2 | `fixed-test`：QUAC/DOS 断言改钉 EN-10-F16 的 256-tile 工作集 | `./tests/test_preflight` 288 assertions / 11 cases | `b5b841f678` |
| R3 | 8 | `fixed-source`：`band_tools.cpp` 三条消息英文化，文件上限 20 不动（DECISIONS D-4） | audit `GATE PASS`（nonui_zh 1037→1034）；translation-freshness `PASS`（0 new / 0 unfinished） | `b5b841f678` |
| R4 | 4 | `fixed-derived`：`capability_knowledge_tool gen-meta` 再生成，恰 1 个 sidecar +1 行 | `ctest -R '^D8 drift: derived sidecar'` → 100%（684 assertions） | `6ae6f4d472` |
| R4 | 9 | `fixed-test`：QThreadPool 占位门闩（DECISIONS D-8 / D-12） | 见 §6 | `362ba0936d` + `424b4c1c8b` |
| R5 | I1 | `fixed-source`：发现加锁 + 原子发布（DECISIONS D-5 / D-11） | 见 §3 | `80631d009f` + `424b4c1c8b` |
| R5 | I2 | `fixed-fixture`：`PYTHONDONTWRITEBYTECODE=set:1` 入测试环境注入 | 见 §4 | `80631d009f` |
| R5 | I3 | `fixed-registration`：`test_faultlab_params_r8` 补 `TEST_PREFIX` | 见 §4 | `80631d009f` |
| R6 | D | 钉住影响检查 + 门禁并入 + 单测；I1 追修；harness 重写；w6b_17 再钉；条 9 门闩生命周期 | 见 §1 末行、§3、§5 | `424b4c1c8b` |
| R7 | 审查追修 | `_sicnu_publish` 非致命发布助手（D-15）；w6b_17 再钉至 6 条（D-15 / 2-E1）；条 7 双侧钉（D-16 / 1-2）；条 1 归属更正（D-16 / 1-1）；条 9 FIFO 注释（1-7） | §1 终版两行（M2、裸改名、真回退）；§3 五分支探针 + 终版 harness 124 秒；§6 gate 3 字面形式；四个二进制重建后 14/30/83/120 断言全绿 | `020251db57` |
| R8 | 审查追修（#3） | `GateMergeTest` 5 条覆盖门禁并入逻辑（D-17 / 3-4）；单测导入前禁写字节码（3-11）；`tests/CMakeLists.txt` 两处注释改为与事实相符（3-3、3-14）；harness `ROUNDS>=1` 守卫（3-13）；`<memory>` 独立成组（3-12）；检查器文档串（3-10）；产品源注释措辞（3-18c） | 单测 31 OK；重建后 `test_obia_main_window` 120/14、`test_download_center_restore` 176/6；终版 harness 20 轮 PASS 123 秒；gate 3 字面形式 10/10 + 5/5；十三条片段/家族 ctest 序列 `/tmp/final-ctest2.log` | `2f24ba7fdc` |

清单 12 条全部处置，deferred = 0。

## 3. I1 —— 测试发现并发安全

**机制实证**（独立 `cmake -P` 探针，`/tmp/locktest`）：

| 探针 | 结果 |
| --- | --- |
| 持锁期间，另一进程以 2 秒超时取同一锁 | 2 秒后 `rc='Timeout reached'`（非 `"0"` → 走降级路径） |
| `kill -9` 持锁进程后，另一进程以 5 秒超时取锁 | 立即 `rc='0'`（0 秒）；锁文件仍在磁盘上（惰性） |
| `file(RENAME)` 覆盖已存在的目标 | 成功，目标内容为新内容（原子替换） |
| `_sicnu_publish` 五分支（助手源经 `sed -n '/^function(_sicnu_publish/,/^endfunction()/p'` 抽出，独立 `cmake -P` 于 `/tmp/pubtest2`；审查 #2 增量 D1/D2 后） | A 改名成功：目标 = 新内容、暂存消失；B 源缺失 + 目标已存在：上一份保留；C 目标是目录：拒绝发布、目录与暂存都在；D 目录只读（改名 `Permission denied`）+ 目标已存在：告警 `the previous complete registry stays in place`，目标内容逐字未变；E 首次发布 + 源缺失：告警、目标未出现。**`SCRIPT_RC=0`——无一条分支抛致命错误** |
| `cmake_parse_arguments` 对 Catch2 片段形态 `CTEST_FILE real … CTEST_FILE <空>`（upstream 的 `${ARGN}` 展开丢掉末尾空串） | `_CTEST_FILE='real'`——upstream 使用的正是**第一个非空值**，与 wrapper 的重定向目标一致 |
| 降级路径（外部进程持锁，删除一个注册表，`SICNU_CATCH_DISCOVERY_LOCK_TIMEOUT=1 ctest -N`） | `CMake Warning … discovery lock not acquired within 1s (Timeout reached) … falling back to an unlocked registry write`；**ctest exit 0**；`Total Tests: 2031` 前后一致；注册表再生成且带环境印章 |

**并发 harness（强版，`tests/test_catch_discovery_concurrency.sh` 终版）**：

```
$ ROUNDS=20 bash tests/test_catch_discovery_concurrency.sh "$PWD/.build/linux-dev"
baseline: 2031 test(s), 30 discovery point(s) per pass
PASS: 20 concurrent ctest -N rounds x 2 processes over 30 discovery points (2031 tests): exit 0 both, lists identical to the serial baseline
HARNESS_EXIT=0 elapsed=123s
```

- **终版运行（提交态 `2f24ba7fdc`，含 `_sicnu_publish` 助手、w6b_17 六条钉与 `ROUNDS>=1` 守卫；配置副本已随 `cmake --preset linux-dev` 刷新，与源码只差三处 `@…@` 替换）**：上表 123 秒，日志 `/tmp/harness-final.log`；跑后残留 `.inflight` / `.tmp.*` = 0。此前两次（`020251db57` 态 124 秒；助手上一次改动前 146 秒，`/tmp/harness-strong.log`）同为 PASS；三次均 20 轮 × 30 发现点。守卫实测：`ROUNDS=00` → `FAIL: ROUNDS must be >= 1`、exit 2；`ROUNDS=abc` → exit 2。

- 每轮：删除构建树内全部生成注册表 → 两个完整 `ctest -N` 并发 → 双侧 exit 0 → 两份清单都与**串行基线**逐字相同 → 无损坏标记 → 恰好再生成 30 个注册表。
- 跑后残留：`.inflight` / `.tmp.*` = 0；锁侧车 30 个（惰性）。
- 注册：`ctest -N -R 'test_catch_discovery_concurrency$'` 匹配 1；`ctest -N -L SLOW` 含该名；TIMEOUT 14400（终版实测 123 秒，21 次完整发现）。

**更正（如实）**：重启前曾以首版 harness 跑过"20 轮"并记为通过（`74.97 sec`）。首版的清单提取用 `^Test #` 锚定，而 `ctest -N` 的用例行带两个空格缩进——两份清单实际都只剩 `Total Tests: N` 一行。**该次运行只证明了双侧 exit 0 与总数一致，不证明清单逐字相同**，且当时树上仅 11 个二进制可被发现。上表的强版运行取代它作为 gate 4 的证据。

**修复前的红态复现**：未复现（首版 harness 在修复前跑 3 轮无损坏；损坏的既有证据为 #3002、#3019 的实测记录）。如实记为 not-reproduced。

## 4. I2 / I3

| 项 | 命令 | 结果 |
| --- | --- | --- |
| I2 负样本 | 直接运行 `./tests/test_data_swarm_w4_02`（绕过 ctest 的环境注入） | `data/spectral/tools/__pycache__/generate_library.cpython-314.pyc` 出现在源码树 |
| I2 正样本 | `ctest -R 'spectral library check\|spectral library generator' -j1`（即 w4_02 的两个用例）→ `test ! -d data/spectral/tools/__pycache__` | 100% passed out of 2；`test ! -d` **exit 0**；`git status --porcelain --ignored -- data/` 无输出 |
| I3 | `ctest -N -R 'test_faultlab_params_r8::'` → `ctest -R 'test_faultlab_params_r8::' -j1` | 匹配数 **5**（修复前 0）；100% passed out of 5 |

## 5. 工作包 D —— 钉住影响检查

- 单测：`python3 -B -m unittest tests/test_source_pin_impact.py` → **Ran 31 tests … OK**（字面量扫描 5、pin map 1、变更集 2、CMake 目标归属 3、注册表解析 3、名字解析 7、正则转义 1、CLI 4、**门禁并入 5**——审查 3-4 后新增 `GateMergeTest`：沙箱复制 `local-gate.sh` + 假检查器 + PATH 首位假 `ctest`，断言片段并入默认族之后、检查器收到 `--diff <merge-base>`、退出码 3/4/2 各自撤销 ctest PASS 且不并入片段、空片段不改选择、显式 `--tests` 不调用检查器；不碰构建树）。GOAL gate 6 的字面命令（不带 `-B`）亦通过，但 unittest 加载器会为测试模块自身写 `tests/__pycache__/`（gitignored，所有 `tests/*.py` 同此）；对 `scripts/dev` 的导入不再写字节码（审查 3-11）。覆盖审查 #2 的每条发现（`#include` 剔除、diff 并集、stdout 只放片段、UNMAPPED 退出 3、过大选择退出 4、按自身 stem 解析、去重）。
- pin map 统计（剔除 `#include` 行后，终版复算）：扫描 **1757** 个测试源（`tests/**/*.cpp`），其中 **1610** 个至少钉住一个文件；**1867** 对（被钉文件，测试源）；**253** 个不同的被钉文件；最大扇入 11（`tests/CMakeLists.txt`）。修复前 `data/raster/gdal_dataset_wrapper.h` 一个文件被 178 个测试源钉住、片段约 144 KB。
- **端到端（本 track 自己的 diff 作为被检对象）**：`check_source_pin_impact.py --diff "$(git merge-base HEAD origin/master)" --tests` → `pin-impact: 3 changed pinned file(s); 157 test(s) selected (157 resolved, 0 not-built placeholder(s)); 0 unmapped source(s)`；片段 157 个分支 → `ctest -N -R "$FRAG"` → `Total Tests: 157`（精确匹配，无多无少）→ `ctest -R "$FRAG" -j1`：**156/157 通过**，1 条红——`test_buildcitests_swarm_w6b_17::Catch discovery placeholder script writes semicolons losslessly [R1-build-ci-tests-P3-16]`，钉的正是本 track 在 I1 里改动的占位写路径。按规则 `fixed-test`（有意改动、所保护的"带引号单参数写入"保证未丢）：needle 平移到暂存名并加钉改名发布，突变检查见 §1 末行；重跑 **All tests passed (12 assertions in 2 test cases)**（4 条钉时的数字；终版 6 条钉 → 14 断言，见 §1）。→ **157/157**（当时）。
  - 这一步之前，这 12 个钉住测试在本树里一个都没构建：若不先构建并运行，合并后它们会在全量里爆红，重演 #3019 的形态。
- gate-6 人为改动：向 `src/app/dialogs/data_doctor_dialog.cpp` 追加一行 → `python3 scripts/dev/check_source_pin_impact.py` → **exit 1**，输出含 `PINNED src/app/dialogs/data_doctor_dialog.cpp` 与 `test_app_wave5_review2739_pins::wave5 #2725: data doctor export warns on failure and writes via QSaveFile` → 还原（md5 一致、`git diff` 空）→ 该 `PINNED` 行消失。
- **终版提交态 `2f24ba7fdc`**：`python3 -B -m unittest tests/test_source_pin_impact.py` → `Ran 31 tests … OK`（源码树无 `__pycache__` 残留）；`local-gate --fast` 的 ctest 步在终版上重取：`pin-impact: 3 changed pinned file(s); 157 test(s) selected (157 resolved, 0 not-built placeholder(s)); 0 unmapped source(s)`——`PINNED cmake/SicnuCatchAddTests.cmake`、`PINNED cmake/SicnuTestEnv.cmake`、`PINNED tests/CMakeLists.txt`（报告只回显前 40 行，逐文件计数不在此转述）——`matched 216 test(s)` → **216/216 passed**（602 秒；`020251db57` 态 598 秒）。

## 6. 偶发条（条 9，Completion gate 3）

- 共享状态：`QtConcurrent::run` 使用的全局 `QThreadPool`。in-flight 窗口 = worker 读取 4000×4000 标注栅格的时长，热页缓存下毫秒级；#3019 记录的失败断言（`startSegmentationTask(opts) == -1` → `1 == -1`，`Segmentation output is unreadable`）与"worker 已完成、admission 不再被拒"完全吻合。
- 消除方式：`maxThreadCount()` 个阻塞在 `QSemaphore` 上的任务先于 worker 入队；FIFO 保证 worker 轮到时无空闲线程 → worker 确定性排队。queued future 的 `isRunning()=1` 由独立探针（`/tmp/qfut_probe`）在本机 Qt 上实证。信号量由 `shared_ptr` 持有、只释放一次（DECISIONS D-12）。无 sleep、无 RUN_SERIAL、无超时加长、产品零改动。
- 终版验证（`362ba0936d` + D-12 修正后）：隔离 `./tests/test_obia_main_window "[ocr_p1_2818]"` 连续 **10/10**；整二进制 `./tests/test_obia_main_window` 连续 **5/5**（每次 120 assertions / 14 cases）。
- **gate 3 字面形式（提交态 `020251db57`，含审查 1-7 的注释改动后重建）**：`ctest --preset linux-dev -N -R '_ocr_p1_2818'` → `Total Tests: 1`；`ctest --preset linux-dev -R '_ocr_p1_2818'` 隔离连续 **10/10**（每次 `100% tests passed out of 1`，rc=0）；整二进制 `./.build/linux-dev/tests/test_obia_main_window` 连续 **5/5**（每次 `All tests passed (120 assertions in 14 test cases)`）。日志 `/tmp/final-gate3.log`。R8 重建（`<memory>` 分组）后重取：隔离 **10/10**、整二进制 **5/5**。

## 7. 最终认证（Completion gate 逐条）

| gate | 命令 | 结果 |
| --- | --- | --- |
| 1 | 对 Mission 表每个片段：`ctest --preset linux-dev -N -R '<片段>'` → `ctest --preset linux-dev -R '<片段>'`（preset 已钉 `-j1` + offscreen） | 十个片段（条 3 含两例）匹配数均为 **1**，运行均 **100% tests passed out of 1**；deferred = 0。终版提交态 `2f24ba7fdc` 重取同结果（`Total Tests: 2031`；日志 `/tmp/final-ctest2.log`；前一次 `020251db57` 态见 `/tmp/final-ctest.log`） |
| 2 | 突变检查 | §1：四条源码钉住 + w6b_17，全部"回退→失败→还原→通过"；条 7 为真回退（`1bc4588754^`），w6b_17 为 M2 + 裸改名两种形态 |
| 3 | §6 | 隔离 `ctest -R '_ocr_p1_2818'`（N=1）**10/10** + 整二进制 **5/5**（120 assertions / 14 cases）；R8 重建后重取同结果 |
| 4 | §3 | harness 20 轮 exit 0（终版 123 秒；另经 `ctest -R 'test_catch_discovery_concurrency$'` 实跑 100% passed out of 1）；注册匹配 1；`LABELS SLOW` |
| 5 | §4 | `test ! -d data/spectral/tools/__pycache__` exit 0（终版重取）；`test_faultlab_params_r8::` 匹配 5、5/5 passed（终版重取） |
| 6 | §5 | 单测 31 OK（终版重取，含门禁并入 5 条）；人为改动 → 命中 + exit 1 → 还原；`local-gate --fast` ctest 步（终版重取）：`pin-impact: 3 changed pinned file(s); 157 test(s) selected (157 resolved, 0 not-built placeholder(s)); 0 unmapped source(s)`，`matched 216 test(s)`（157 并入 + 59 默认族） |
| 7 | oracle 不减弱 | 失败用例改成跳过的条数 = 0；`tests/fixtures/i18n_string_baseline.json` 零改动（`git diff origin/master -- tests/fixtures/i18n_string_baseline.json` 空；审查 #1 独立核实 `allow` 仍为 20）；needle 均收紧、等价或由单侧变双侧（审查 #2 逐条确认四条源码钉住的 diff：条 1 CHECK 5→7、条 5 净 0、条 6 5→6 保留两条 `CHECK_FALSE`、条 7 两枚对换 + 审查 #1 1-2 后加三条双侧断言）；w6b_17 的钉由 2 条变 6 条（D-13 四条 + D-15 加钉 `file(RENAME … RESULT)` 行 + 审查 2-E1 加回原钉的反向断言）；无一枚放宽为"文件存在即通过" |
| 8 | `bash scripts/local-gate.sh --fast`（终版提交态 `2f24ba7fdc`，代码全部已提交）；`git diff --name-only origin/master -- .github` | **`LOCAL_GATE_EXIT=0`**（686 秒），七步全 PASS：configure、build、**ctest 216/216 passed**（602 秒，含并入的 157 例钉住测试；`/tmp/local-gate-229574-ctest.log`）、node 141 pass / 0 fail / 18 skipped、translations、words、github；`.github` diff **无输出**。摘要原文：
```
[gate] configure      PASS
[gate] build          PASS
[gate] ctest          PASS
[gate] node           PASS
[gate] translations   PASS
[gate] words          PASS
[gate] github         PASS
[gate] exit=0 (0 all passed / 1 failures / 2 usage)
LOCAL_GATE_EXIT=0 elapsed=686s
```
（`exit=0 (0 all passed / 1 failures / 2 usage)` 是脚本自带的退出码图例，不是失败计数。）此前两次（`424b4c1c8b` 态 750 秒、`020251db57` 态 744 秒）同为 exit 0、ctest 216/216。 |
| 9 | REVIEW_LOG.md | 三份只读审查全部写入并处置：**#2 对抗审查**（首轮 P1 ×2 → 2-1/2-2 修复；两次增量各 P3 ×3 → fixed/declined）；**#1 基线审计复核**（P1 ×1 → 1-1 条 1 归属更正；P2 ×2 → 1-2 条 7 双侧钉 + 1-3 终版重取；P3 ×4）；**#3 Standards/Spec**（P1 ×1 → 3-1 D-5 记录更正；P2 ×5 → 3-4 并入逻辑单测 31 OK 等；P3 ×12）。P0 = 0；P1 全部 fixed；P2/P3 fixed / justified / declined 均有决策记录。`grep -cE '\| P0 \|\|\| P1 \|.*open' REVIEW_LOG.md` → **0** |
| 10 | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" GOAL.md \| grep -vc "grep -E"` | 0 |

其它已运行（非 gate 条目，但因本 track 改动了对应文件而必须跑）：

| 测试 | 为什么 | 结果 |
| --- | --- | --- |
| `python3 -B -m unittest tests/test_ci_gate_scripts.py` | 改了 `scripts/local-gate.sh` | Ran 13 tests … OK |
| `ctest -R 'test_local_gate_semantics' -j1` | 同上（门禁退出码语义契约；其第 4 条依赖"显式 `--tests` 覆盖整体选择"，并入逻辑据此对显式 `--tests` 不生效） | 100% passed out of 1 |
| `ctest -R "$FRAG" -j1`（157 个钉住测试） | 见 §5 | 157/157（含 `build wiring drift` 12 例，单批 711 秒） |
| `ctest -N -L SLOW` | 并发 harness 的标签 | 含 `test_catch_discovery_concurrency` |

存在性断言（`docs/agents/goal-template.md`"存在性断言"节两条命令，于 worktree 内执行）：**两条命令输出均为空**（空输出声明；`tr -d '\r'` 保留）。最终文档提交前重取：两条命令输出仍为空（13:4x）。审查 #3 独立执行亦为空。

## 8. 过程说明（如实）

- **基点前移**：GOAL 写作时 #3019 开放；Phase 0 实测已合入、开放 PR = 0 → 直接基于 `08653f39d8`（D-1）。
- **本地 `master` 落后**：`8de0c23f44`；一次不带 revision 的 `git log -S` 得到假空，此后一切历史查询显式带 `origin/master`（D-2）。
- **条 3 的裁决反转**：静态推演（"测试夹具已有 `ageDir`，应当通过"）与失败现象矛盾；以临时 `INFO/WARN` 探针取得 fullyOurs 的拒绝原因 `file outside the manifest: delivered/manifest.json`，才定位到 `QFileInfo::dir()` 的父目录语义（D-9）。
- **条 7 首次突变无效**：见 §1 末注。
- **I1 自查发现并修正的自引入缺陷**：占位路径固定暂存名的并发截断（改为每调用唯一）；锁内发布多一次读写往返（改为追加 + 改名）；重定向按位置武装在病态顺序下会漏（改为按值）。
- **首版 harness 的空证据**：见 §3 更正。
- **D 包首版的漏报**：按二进制名前缀解析，对无前缀的 static-lane 整体漏报——本 track 自己的 diff 就被 12 个这样的测试钉住。改用 `ctest -N --show-only=json-v1` 的 `command[0]`（D-10）。
- **机器重启**：2026-12-30 应用重启（宿主 uptime 归零、磁盘设备名由 `nvme0n1p2` 变为 `nvme1n1p2`），后台全图构建与首个审查子代理被打断；重启后核对工作树（8 个 commit 与未提交改动完好）、构建树（`ninja -n` 干跑正常）后继续。
- **ENOSPC**：重启前一次全图构建在 ninja 日志压实处报 `No space left on device`，而 `df` 显示 602G 可用——疑为共享宿主上的瞬时占用；同一时段检查器一次 `ctest -N` 得到空注册表（现已改为响亮失败而非静默）。重启后未复现。
- **审查子代理**：首次派发因验证码超时失败、无产出；按 GOAL"子代理失败不追加名额"在同名额重发成功。
- **reconfigure 事故**：一次误用 `cmake -S … -B .`（源目录传成 worktree 根、且在构建目录内执行）把 pybind11 的 subbuild 状态弄脏；清掉该 subbuild 目录后 `cmake --preset linux-dev` 恢复 exit 0。
- **审查抓到的三处主代理未见的问题**（均已修复并重取证据，D-16）：条 1 的改动提交 sha 沿用了 #3019/GOAL 的归因而未用 pickaxe 复核（实为 `13300e82aa`/#3011）；条 7 的两枚新 needle 在修复前源码已存在，第二次突变（两处文本同改）仍不是"回退到旧写法"——改为双侧钉 + `git checkout 1bc4588754^ -- <file>` 的真回退；w6b_17 再钉漏带原钉的反向断言。
- **zsh 陷阱**：一次以 `git show "$r:src/…"` 逐修订核对写入行，zsh 把 `:s` 解析成历史修饰符，得到的 0 计数是垃圾值（审查者结论相左时才发现）；改用 `"${r}:src/…"` 后复核成立。另一次在构建目录内调用 `ctest --preset linux-dev` 得到 "Could not read presets"——预设必须在源码树根目录调用。
- **审查 #3 抓到的记录性缺陷**：DECISIONS D-5 记录的锁超时决策与实现相反（实现是告警 + 无锁直写，记录写的是占位路径；D-5 已重写）；工作包 D 的"并入逻辑"交付项只有端到端覆盖（补 `GateMergeTest` 5 条）；`tests/CMakeLists.txt` 的 I3 注释声称了一个 914 处调用里 600 处都不遵守的"惯例"（D-17）。
- **证据过期**：审查 #1 指出 harness、157 例批与 `local-gate --fast` 的记录均早于 `_sicnu_publish` 助手的改动；提交 `020251db57` 后全部在终版上重取（§1、§3、§5、§6、§7）。
- 时钟：Phase 0 约 2.6 小时（其中约 1.5 小时等待首次定向构建）；R1–R5 约 2 小时；重启后的返工、自检与认证约 4 小时（含三次定向构建、两轮 157 例钉住测试、门禁全跑）。token 用量无法在本机精确计量，not-executed。

## 9. OUT_OF_SCOPE（登记归属，不在本 track 写范围）

| 发现 | 归属 | 说明 |
| --- | --- | --- |
| static-lane（`sicnu_add_buildci_static_test`、W4 系列 foreach 等）普遍缺 `TEST_PREFIX`，用例名为裸 Catch2 名 | tests 注册惯例 | I3 只是其中一个二进制；系统性补前缀会改动大量注册行并改变全量套件的用例名（影响既有 chunk 记录），需专项 track |
| `scripts/local-gate.sh` 的 words 步硬编码 `.planning/run-history-cross-project-and-bridge-sync-202612`（另一个 track 的目录）：在本树为 PASS，但它检查的不是当前 track 的规划文件 | 门禁 | 本 track 的 gate 10 单独核验；对 local-gate.sh 的写权限仅限 ctest 步 |
| 门禁默认选择未包含任何 static-lane 钉住测试；D 包并入后首次覆盖到它们 | — | 已由 D 包处置（157 例全绿），无需后续动作 |
| `test_build_wiring_drift` 单批 12 例约 12 分钟，却标 FAST | tests | 标签语义问题，非本 track 范围 |
| 共享宿主上 ENOSPC 的根因 | 宿主 | 见 §8；未复现 |
| `tests/test_ui_task_center_contract.cpp` 钉住 `src/app/dialogs/data_doctor_dialog.cpp`（gate-6 探针时显示 NOT_BUILT） | — | 仅在真实改动该文件时才需构建运行；本 track 未改动它 |
| `src/processing/algorithms/band_tools.cpp` 的 i18n：计数恰等于上限 20/20（零余量）；条 8 把 3 条用户可见 `errorMessage` 英文化后，同文件其余 20 条仍是中文字面量，zh_CN 用户会看到这 3 条未翻译英文（审查 1-5） | i18n / processing | 整体 tr 包装 + `.ts` 条目需改动写范围外的翻译文件，且上限不得提高（gate 7）；GOAL 自治默认 2 明文规定"把计数降到上限以下"。登记为 follow-up：该文件 23 条消息统一 `tr()` 包装并补 zh_CN 翻译 |

## 10. `git status --porcelain` 快照

各次提交后（worktree 内）：

- `d0251e41f2`、`65bd085a00`、`43904e6083`、`3e20139a2c`、`b5b841f678`、`6ae6f4d472`、`362ba0936d`、`80631d009f` 之后：均为空（逐次提交、无残留）。
- `424b4c1c8b` 之后：**非空**——`M cmake/SicnuCatchAddTests.cmake`、`M tests/test_buildcitests_swarm_w6b_17.cpp`（`_sicnu_publish` 助手与再钉当时尚未提交）+ 本目录 5 个 `.md` 与 `docs/development/master-residuals.md`。
- `020251db57` 之后：**非空**——仅本目录 5 个 `.md` 与 `docs/development/master-residuals.md`；审查 #3 的代码侧修正随后以 R8 提交（见 §2）。
- R8 `2f24ba7fdc`（审查 #3 追修）之后：仅余本目录 6 个 `.md` 与 `docs/development/master-residuals.md` 的文档改动（代码文件全部已提交）。
- 最终文档提交后：**空**（`git status --porcelain` 无输出——本行是该提交的一部分，提交后复核）。
