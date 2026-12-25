# EVIDENCE — foundation-fast-suite-green-202612b

证据政策：每条能力断言映射到一条本地命令 + 退出码，或显式标注 `not-executed`。不使用"验证过/没问题"类无命令表述。不读取任何 CI 运行结果。

## Phase 0 — 基线（2026-12-25）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 未前进 | `git fetch origin --prune && git log --oneline 8de0c23f4..origin/master` | 空，0 新提交 |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2 (keyring)，exit 0 |
| 开放 PR 文件并集 | `gh pr view <n> --json files --jq '.files[].path'` × 8 | 331 文件并集（84 tests / 182 src），清单入 BASELINE.md；GOAL 快照 323/82 的漂移记 D-003 |
| 第六波本地分支 | `git log --oneline origin/master..zcode/foundation-fast-suite-green-202612` | 15 提交，merge-base `8de0c23f44`；其 worktree 另有 38 文件未提交改动（+734/−426） |
| 第六波提交与 PR 并集交集 | `comm -12 <(git diff --name-only origin/master..zcode/foundation-fast-suite-green-202612) pr_union` | 12 文件（含 `tests/CMakeLists.txt`），11 个代码文件 → D-003 回退清单 |
| 第六波清偿账目 | `python3 -c "json.load(...dispositions.json)"` | 354 条 dict（round/status/note/command/category 字段） |
| worktree 创建 | `git worktree add ../exp-rs-foundation-fast-suite-green-202612b -b zcode/foundation-fast-suite-green-202612b origin/master` | exit 0，HEAD `8de0c23f44` |
| configure | `cmake --preset linux-dev -DFETCHCONTENT_SOURCE_DIR_PYBIND11=<main>/.build/linux-dev/_deps/pybind11-src -DFETCHCONTENT_SOURCE_DIR_CATCH2=<main>/.build/linux-dev/_deps/catch2-src` | **exit 0**，"Generating done (40.6s)" |
| .gitignore 白名单生效 | `git check-ignore -q .planning/foundation-fast-suite-green-202612b/GOAL.md` | exit 1（未被忽略 = 白名单生效）；对照 `foo.log` exit 0（被忽略） |
| 全量构建 | `cmake --build --preset linux-dev`（Ninja -j2 + 60 s 资源采样 `.build/build_resources.log`、`.build/build_resources_r1.log`） | **exit 0**（`BUILD_EXIT=0 attempt=1 at=09:06:23`）。过程：pass 1 @1413 被工具超时中断；重启后 @104 汇编器 `Internal error (段错误)`（瞬时）；再重启 @1413 外部中断；pass 2 跑到 10356/10514 时 `tests/test_mixed_swarm_w4_30` 链接 `collect2: fatal error: ld 以信号 11 [段错误]`（02:22，宿主 4 个并发构建竞争下的瞬时崩溃，非代码错误）；09:04 重启后剩余 192 步一次通过 |
| FAST 总数 | `ctest --test-dir .build/linux-dev -N -LE "SLOW\|LONG_RUN\|tier=platform"` | **Total Tests: 12925**（#2743 = 12813，+112：#2744 会话韧性等新目标 +106 至第六波的 12919，再 +6 = 本 track wave7 两目标 6 例）。`ctest -N` 耗时 ≈10 min 属正常：Catch2 为 PRE_TEST 发现模式，每次 ctest 调用都启动全部测试可执行文件枚举用例 |
| #2865 复现（字面 gate 命令） | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R 'test_platform7_library\|test_sar_radiometric_state' -j1 --output-on-failure` | **`No tests were found!!!`，exit 0（空真，见 D-012）**——两目标按 Catch2 用例名注册（无 TEST_PREFIX），目标名正则命中 0 条（`--show-only=json-v1` 复核：0 命中） |
| #2865 复现（直接运行二进制） | `cd .build/linux-dev/tests && QT_QPA_PLATFORM=offscreen ./test_platform7_library` | **exit 42：`test cases: 19 \| 15 passed \| 4 failed`；`assertions: 270 \| 266 passed \| 4 failed`**；失败点 `../../tests/test_platform7_library.cpp:153 / :240 / :290 / :355` 均为 `REQUIRE( promoted.has_value() )` / `REQUIRE( first.has_value() )`——与 #2865 逐条吻合（产品码 == master） |
| #2865 复现（直接运行二进制） | `QT_QPA_PLATFORM=offscreen ./test_sar_radiometric_state` | **exit 42：`test cases: 16 \| 15 passed \| 1 failed`**；`../../tests/test_sar_radiometric_state.cpp:607: FAILED: REQUIRE( metaItem( declaredOut, "SICNU_SAR_DOMAIN_ASSUMED" ) == "linear_power" )` → `"" == "linear_power"` |
| wave7 修复前状态 | `./test_sar_wave7_domain_assumed` / `./test_dataset_wave7_promotion` | SAR：**3 \| 2 passed \| 1 failed**（`:139 CHECK( metaItem(out,"SICNU_SAR_DOMAIN_ASSUMED") == "linear_power" )` → `"" == "linear_power"`，correction 腿红 = TDD 红已捕获）；dataset：3 \| 2 passed \| 1 failed——第 2 例失败为**测试自身缺陷**（只给 `{7→water}` 一条规则却用 raw 7/9 两个 region，被更早的 `promotion_unmapped_values` 拒绝，polygonSamples=0），非产品行为，待基线结束后修正 |

## 资源监控

- 采样器：`for i in $(seq 1 720); do echo "$(date +%H:%M:%S) load=… rss_build_kb=…"; sleep 60; done > .build/build_resources.log`（后台，60 s 间隔）。
- 降级阈值：RSS > 70%（62 GB ≈ 43.4 GB）或 load > 24（16 核 × 1.5）；两者均可测（Linux 宿主）→ 无 not-executed 事项。
- 采样数据：`.build/build_resources.log`。

## FAST_SUITE — 基线复跑（R1）

（待 R1 回填；基线 = 接续第六波已清偿状态后的本机全量复跑，见 D-010）

## R3+ 预诊断记录（构建等待期，只读代码分析；每条待基线复现后按内循环协议执行）

| 条目 | 预诊断（代码证据） | 拟处置 |
| --- | --- | --- |
| hillshadeMultidirectional NoData (#2094) | `terrain_analysis.cpp:809-848`：`valid[]` 仅跟踪**中心** NoData（:824-827），未跟踪方向级梯度证据缺失（PROC-A2-4，hillshade.cpp:107 返回 nodata）；sentinel/8 累加 8 次浮点漂移 → -99999.890625 ≠ 精确 sentinel。头注释（:817-823）已声明该契约但代码未实现 | 产品修复：方向级 `isNoDataValue(shade[i])` → fullEvidence 清零 → 终态写精确 nodata；oracle = 既有 test_r33_t01_hillshade_nodata（红→绿） |
| rs:temporal_smooth 输出 NoData | 产品自 `bd96a42f01`（Platform 3.0）钉 NaN nodata（:395），且帮助文本明文 "NaN gaps stay NaN"（:218/:99）；测试值断言 -9999.0 由 `7b38017431`（W6 test-oracle sweep）追加——产品从未交付过 -9999.0 | 契约漂移、产品侧自洽 → 修测试断言 NaN 契约（test_r24_a_e2e_temporal.cpp:155，文件不在 PR 并集）+ needs-contract-review |
| #2865 SAR | `rs_sar_terrain_correction_operator.cpp:325-331` DOMAIN_ASSUMED 写嵌套在 OkUndeclared 分支内；flatten:374-381 在分支外（正确）。双代理独立证实 | R2 修复（un-nest）+ test_sar_wave7_domain_assumed 红→绿 |

## 构建门与 dry-run（2026-12-25 09:05–09:15）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| Completion gate 1（运行器 dry-run） | `python3 scripts/dev/run_fast_suite.py --dry-run` | `fast suite: 12925 tests -> 65 chunks of 200 (log root: .../.build/linux-dev/build-logs/fast-suite)`，**exit 0** |
| 证据落盘 | `cp /tmp/*_direct.log … .build/evidence/phase0/` | repro_p7 / repro_sar / wave7_ds / wave7_sar 四份原始输出 + repro_2865.log（No tests were found）+ post_build.log 存入 `.build/evidence/phase0/`（/tmp 有清理风险，#2743 原始 chunk 日志即因此丢失） |

## 事故记录 — watcher 自杀（2026-12-25 00:54 布防 → 02:22 构建失败 → 09:03 才被发现）

- 现象：构建在 02:22:25 以 `BUILD_EXIT=1` 结束（ld 段错误），post-build watcher 未触发，无 marker、无日志，空等 6 h 41 min。
- 根因（主代理自己的操作缺陷）：重新布防 watcher 的命令里用了 `pkill -f post_build_watch.sh`；`-f` 模式出现在**执行该命令的 shell 自身的命令行**里，pkill 在杀掉旧 watcher 的同时杀掉了当前 shell，其后的 heredoc 重写与 `setsid nohup` 启动新 watcher 的语句从未执行。随后用 `pgrep -f post_build_watch` 自检时同样自匹配到当前 shell，给出了"已布防"的假阳性。
- 纠正：① 改用**单一顺序编排脚本** `/tmp/orchestrate_202612b.sh`（构建→门→复现→dry-run→基线），不依赖 pgrep 式 watcher；② 进程清理一律按 PID `kill`，不再 `pkill -f`；③ 自检用 `ps -eo pid,args | grep '[o]rchestrate'`（方括号技巧）避免自匹配。
- 影响：仅 wall-clock（−6.7 h），不影响任何证据的正确性；构建产物未受损（重启后 192 步一次通过）。

## 构建资源采样（R1 构建期）

- 采样器：`.build/build_resources.log`（00:37 起，60 s 间隔）与 `.build/build_resources_r1.log`（09:04 起）。降级阈值 RSS > 43.4 GB 或 load > 24；采样期间未触发（观测 load 峰值 ≈11.7，构建进程 RSS 峰值 ≈2.4 GB）。

## 接续执行记录（2026-12-25 00:00–01:00）

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| 运行器 cherry-pick | `git cherry-pick 7cca517203 c3bd2b6e6e a3cc58ac62` | 3 提交落位（406c3b8778/b8abc0a810/737a16a147），仅 `scripts/dev/run_fast_suite.py` |
| 11 提交 cherry-pick | `/tmp/cherry_pick_11.sh`（逐提交 cherry-pick + .planning 冲突丢弃 + 排除文件回退 + amend） | 11/11 落位：d698fd2c81/5df691737a/6aef135117/5bb68fd4cf/bef643985f/efc5a7eaad/4811c470c2/c764891241/c540997fe9/50914a371d/88d09bb8f8；**0 冲突**（.planning/ 文件按 D-002 丢弃） |
| 排除文件回退验证 | `git diff --quiet 8de0c23f44 HEAD -- <file>` × 11 | 11/11 OK（与 origin/master 逐字节一致） |
| 第六波 planning 目录 | `ls .planning/ \| grep foundation-fast` | 仅本 track 目录（-b），无第六波目录 |
| `.github` 零改动 | `git diff --name-only 8de0c23f44 HEAD -- .github` | 空，0 行（gate 6 预检通过） |
| 未提交改动拆分与采纳 | `git apply --check /tmp/adopt_src.diff /tmp/adopt_tests.diff` → apply → commit | `3f3a56e582`，34 文件 +337/−69；排除 `src/agent/agent_copilot_dock_widget.cpp`（PR 并集）与 `tests/test_r31_t01_model_identity.cpp`（PR 并集） |
| 构建中断 ×2 | `ninja: build stopped: interrupted by user.`（外部信号，非本 track；00:29 汇编器段错误一次 + 00:53 外部中断一次） | 均断点续跑成功；详见下方构建节 |
| 重配置并入 cherry-pick | 重启构建后 ninja 自动触发 CMake reconfigure（log 首行为 "-- Test harness env (#730)..."） | tests/CMakeLists.txt 与 cmake/SicnuTestEnv.cmake 的变更已进 manifest |

## 构建（接续树）

| 项 | 值 |
| --- | --- |
| 命令 | `cmake --build --preset linux-dev`（Ninja，-j2 preset 钉定） |
| 资源采样 | `.build/build_resources.log`（60 s 间隔；采样器一度被误清理后重启） |
| 并行竞争 | 宿主另有其它 track 构建（观测 4 × cc1plus，load 3.4–6.2，阈值 24 未触发降级） |
| 状态 | 进行中（pass 2：重配置 + cherry-pick 增量；pass 1 的 qgis_core 等 src/core 目标未受 cherry-pick 影响、对象复用） |

## 轮次表

| 轮 | 模块 / 类别 | 改动与归因 | 验证（本地命令 + 结果） | 结果 |
| --- | --- | --- | --- | --- |
| Phase 0 | 基线审计 + 接续决策 | D-001…D-009 落盘 | 见 Phase 0 表 | 首次 commit |
