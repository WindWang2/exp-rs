# EVIDENCE — foundation-main-green-and-wave4-debt-202612

证据政策:每条能力断言映射到一条本地命令 + 退出码,或显式标注 `not-executed`。不使用"验证过/没问题"类无命令表述。

## Phase 0 — 基线(2026-12-20)

| 断言 | 命令 | 结果 |
| --- | --- | --- |
| origin/master 未前进 | `git log --oneline 07758c42c..origin/master` | 空,exit 0 |
| gh 登录态 | `gh auth status` | Logged in to github.com account WindWang2, exit 0 |
| 开放 PR = 0 | `gh pr list --state open --limit 50 --json number,title,headRefName,files` | `[]`, exit 0 |
| 开放 issue = 0 | `gh issue list --state open --limit 50` | `[]`, exit 0 |
| Tier1 失败步 | `gh run view 50308062127 --json jobs` | failure @ Compile Core & Test Targets |
| Tier2 失败步 | 同上 | failure @ Build Sanitizer Test Targets |
| macOS 失败步 | 同上 | failure @ Offline Bundle Guard Test (#1697) |
| Tier1 断言原文 | `gh run view --job 155254235623 --log-failed` | `tests/test_obia_integration.cpp:45:39: error: invalid conversion from 'const double*' to 'double*' [-fpermissive]` + `ninja: build stopped: subcommand failed.` |
| Tier2 断言原文 | `gh run view --job 155254236138 --log-failed` | 同文件同错误 |
| macOS 断言原文 | `gh api repos/WindWang2/exp-rs/actions/jobs/155254235741/logs --allow-escape-sequences` | `test_r22_infra_bundle_guard: FAIL: incremental: existing bundle content was deleted`(脚本行 `sh tests/test_r22_infra_bundle_guard.sh --repo-root .`,exit 1;前置 2 个 FAST ctest 全过) |
| #2739 清单 | `git show --stat 07758c42c^2` | 50 files, +2006/−236;25 行清单见 BASELINE.md §3 |
| configure | `cmake --preset linux-dev`(worktree 内) | **exit 0**,Configuring done 47.8 s,Generating done 37.1 s,binary `.build/linux-dev` |
| 全量构建(第 1 次) | `cmake --build --preset linux-dev` | **exit 1** @ [179/12122] `moc` on `src/core/layout/qgslayoutitemgroup.h` signal 11;非资源压力(load 3.3,RSS<1GB);重试进行中 |
| 资源监控 | `for i in $(seq 1 400); do …; sleep 60; done > /tmp/build_resources.log` | 每 60 s 采样 load + RSS(后台,400 上限) |

预算计量(Phase 0 @ 23:08–23:22):时间戳/工具调用次数/触及文件数 — 工具调用 22 次,触及文件:worktree 内 GOAL/BASELINE/PLAN/DECISIONS/EVIDENCE + .gitignore。

## 实测验证(2026-12-21)

- 全量构建:`cmake --build --preset linux-dev` 最终 exit 0(首次 moc signal 11、重试被外部中断、续建曾暴露 wave5 export 目标误用 MAIN_SOURCE 导致 undefined main;修复注册后全量构建通过)。
- wave5:`cd .build/linux-dev && QT_QPA_PLATFORM=offscreen ctest -R '_wave5_' -j1` → **100% tests passed, 11/11**,exit 0。首轮 9/11 暴露两个测试自身错误(#2723 钉锚点到 status-label 分支、grader 两 criterion 权重未重平衡),修正后 11/11。
- master 对照:`git show 07758c42c:tests/test_r14_D_vector_edit_honesty.cpp` 重建同目标后 `ctest -R test_r14_D_vector_edit_honesty -j1 --timeout 120` → **8/24 failed**(Delete/Cut/Paste/Digitizing/Edit-menu/Facade-toggle/Facade-batch/Facade-refused),证明全套件失败为基线既有;本 track 版本首轮亦 8/24 failed,但失败集合不同(模态看门狗把部分 timeout 转为 subprocess aborted)。
- gdb 定位本 track 版本 teardown abort:`InspectorHost::registerSection` destroyed lambda 访问已析构 `m_sections`(P0 out-of-scope);测试侧显式清理后 `ctest -R test_r14_D_vector_edit_honesty -j1 --timeout 120` → **100% tests passed, 24/24**,exit 0,总耗时 64.76 s。


## R9 首轮(2026-12-21,环境修正前)

- 命令:`/tmp/run_fast_suite.sh .build/linux-dev /tmp/fast_suite_logs 200`(实际发现 12813 条 FAST;12930 总量,排除 117 条 SLOW/LONG_RUN/tier=platform)。完成块 1–4,第 5 块进行中主动停止,保留日志 `/tmp/fast_suite_logs/`。
- 块 1:200/200 passed;块 2:198/200;块 3:197/200;块 4:182/200。累计 18 个失败。
- 归因:
  - 9 个 operator 失败 = 测试 fixture 未 `GDALAllRegister()`(`test_operators_swarm_w1_23.cpp` / `test_mixed_swarm_w1_22.cpp` 的 4 个 helper)→ 本 track 测试侧补初始化,目标 9 例复跑全绿。
  - 2 个 Python 脚本失败 = 宿主 `PYTHONHOME` 指向 3.12 而 `python3` 为 3.14,`assert _sre.MAGIC == MAGIC` → 环境变量问题;后续运行统一 `env -u PYTHONHOME`。
  - 7 个其余失败(CRS ballpark、palette count、permission edge、range-cache disk×2、vector interchange SIGSEGV、io hints)所在实现与测试文件相对 `07758c42c` 均未修改,且不链接本 track 修改的 grader/recipes/science-context → 基线/宿主环境候选,留待全套件结论后逐条记录。

## 轮次表

| 轮 | 改动 | 验证 | 结果 | 下一步 |
| --- | --- | --- | --- | --- |
| R1a | `tests/test_obia_integration.cpp:44` 去 const(CI 50308062127 断言原位);`scripts/ci/compile_changed_guard.{sh,py}` 新建 | `sh scripts/ci/compile_changed_guard.sh .` | 166 call sites / 19 const_cast / **0 violation**, exit 0(修复前 1 violation) | R1b |
| R1b | `tests/test_harness9_contracts.cpp:736` 去 const(子代理 #1 审计发现的 C++ 成员形式盲区外违规,`GDALDataset::SetGeoTransform(double*)` 收 const 数组);扫描器补成员形式 | 扫描器变异验证 | 红:`tests/test_harness9_contracts.cpp:738` 1 violation exit 1 → 绿:258 sites / 24 casts / 0 violation exit 0 | R1c |
| R1c | `tests/test_r22_infra_bundle_guard.sh` incremental 腿 oracle 同步 12.0 契约(根因:49ef26440e 改语义未同步 oracle) | `sh tests/test_r22_infra_bundle_guard.sh --repo-root .`;变异(`rm -rf "$bundle"` 注入) | all legs passed, exit 0;变异后 FAIL: verified data/samples was not reused(oracle 咬合),还原后 exit 0 | R2–R3 |
| R2–R3(准备) | #2739 25 行映射核对(子代理 #1 独立复核:4 处勘误已入 BASELINE §3 — 2718/2721/2722/2737 测试归属、2723 无测试、2714/15 范围收窄);wave5 目标 4 个 11 用例注册(含 R2-6 负例)(grader×2 / broker×1 / 源契约钉×5 / 行为导出×2) | `cmake --preset linux-dev` ×2 | exit 0 ×2 | 构建完成后跑 wave5 + 25 行回归 |
| 构建中断(外部) | 首次重试构建在 [1918/11943](链接 libqgis_core 时)被外部信号终止:`ninja: build stopped: interrupted by user.`(非本 track 发出;宿主 3 个并行 track 构建,未见本 track 内 kill)。日志 /tmp/build.log,断点续建 /tmp/build2.log | (监控中) |
| R4 | 9 条 scope-deferred 处置:already-fixed ×5(X-UI-06-F02 #2630 / AG-13-F01 #2694 / AG-13-F02 #1733+5cf0127d3f+抽样复核 / SP-02-F03 fa305efdbc / SP-07-F03 totalMatches)+ UI-18-F03 already-fixed(R30-T07 #2061)= 6 条;实修 ×3(SP-04-F01/05-F06/07-F02) | 现场逐条核对 + 修复后定向 ctest(待构建) | (回填) | R5–R8 |
| R5–R8 | 15 条 followup:already-fixed ×1(AG-03-F02,raster_display_service.cpp:44 现场注释)+ wontfix-needs-design ×14(逐条依据 = 原审查理由,现场现状逐一核实未变);#2646 P3 ×4 复核入表;W1b 悬挂根因(64f8a43629 模态 Save/Discard;两用例未武装 armModalRecorder → exec() 永久阻塞,自 12-08 必然悬挂)+ 测试侧修复 | 现场 grep/reads + ctest -R test_r14_D_vector_edit_honesty --timeout 120(待构建) | (回填) | R9 |

## `git status --porcelain` 存档

首次 commit 前(Phase 0):

```
?? .planning/foundation-main-green-and-wave4-debt-202612/
 M .gitignore
```


## P0 (out of scope) — InspectorHost teardown UAF

- 命令:`cd .build/linux-dev/tests && QT_QPA_PLATFORM=offscreen ./test_r14_D_vector_edit_honesty "Save Edits: failed commit does not fall through to the Edits saved status"` → SIGABRT / `double free or corruption (!prev)`;同用例在 `.build/linux-dev` 直接运行通过。
- gdb 子进程栈:`QList<InspectorSection*>::detach` → `qt_assert` → `QObject::destroyed` → `InspectorHost::registerSection` lambda(`inspector_host.cpp:43`)→ `InspectorHost::~InspectorHost` → `QgisDesktopWindow::~QgisDesktopWindow` → `ShellFixture::~ShellFixture`。
- 根因:`m_sections` 是 `InspectorHost` 成员,析构顺序先成员后基类;`QWidget` 基类删除子 section 时 lambda 仍访问已销毁成员。引入提交 cd1e30a895。
- 处置:产品文件不在本 track 写范围 → P0 out-of-scope;测试侧 `ShellFixture::~ShellFixture` 在 host 存活时显式删除 sections(不删除/弱化任何断言)。

## OUT_OF_SCOPE

(暂无)

## NOT_EXECUTED 明细

- SP-05-F06(filesWithSuffix)竞态降级:确定性复现需 mid-scan 删除注入,无确定性测试;归因 = 与 #1463 已验证先例(recipe_registry.cpp:130、provider_interfaces.cpp:96)逐字同型改写;既有 test_lab_source 套件作为行为面回归运行(R3-4 justified)。

## 存在性断言

(Phase 8 执行,届时粘贴两条命令与输出)

## 不可判定词断言

(Phase 5 执行,届时粘贴)
