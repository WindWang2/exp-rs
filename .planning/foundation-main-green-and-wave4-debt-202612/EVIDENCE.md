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
| 全量构建(第 1 次) | `cmake --build --preset linux-dev` | **exit 1** @ [179/12122] `moc` on `src/core/layout/qgslayoutitemgroup.h` signal 11;非资源压力(load 3.3,RSS<1GB);重试后最终 exit 0,见「实测验证」 |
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

## R9 第二轮(2026-12-21,有效块 1–24)

- 命令:`env -u PYTHONHOME /tmp/run_fast_suite.sh <worktree>/.build/linux-dev /tmp/fast_suite_logs2 200`;发现 12813 条 FAST(12930 总量,排除 117 条 SLOW/LONG_RUN/tier=platform)。
- 有效结果:块 1–24 共 **4800** 条,**4681 passed / 119 failed**,分块 wall time 合计 **2022.45 s(33.71 min)**。第 25 块起因并行重建测试目标使 Catch2 重生成 `*_tests.cmake`,CTest 解析失败;该块及以后不计为测试结果(D-007),修正目标全部重建后从 index 4801 续跑。
- 宿主复核:`uid=1000`,`CapEff=0000000000000000`,CMake/CTest 4.5.1,GDAL 3.13.4,Qt 6.12.1;`chmod 500` 目录写探针被正确拒绝。权限类失败因此归产品契约,不归 root 豁免。
- 开放 PR 复核:`gh pr list --state open --limit 50 --json number,title,headRefName,files` → 新出现 #2741/#2740;文件级重叠仅 `tests/CMakeLists.txt`、`.gitignore` / `CHANGELOG.md`,mission 重叠 <50%,按 D-012 继续。
- 首批 20 条修正(不再扩大):
  - 前一轮已修并 9/9 复跑:operator GDAL fixture 初始化 ×9。
  - 本轮已修并定向 9/9 复跑:Byte palette padding ×1、tiled-hints fixture ×1、range-cache 内存单删 ×2、Python harness interpreter ×2、io-hints 其余 3 条同族回归。
  - 本轮已改并最终重建复跑:`test_gdal_errors` 的 CTest-workdir 源根路径 helper ×5(`QDir::current().absoluteFilePath("../../../CMakeLists.txt")`);8/8 target 用例通过。
- 有效块内 119 条失败的分类(不含前一轮已消失的 9 条):

| 分类 | 数量 | 证据 / 代表断言 | 处置 |
| --- | ---: | --- | --- |
| 本 track 首批已修 | 11 | 298/464/465/629/794/795 + 2823/2824/2825/2827/2830;最终受影响块复跑后全部转绿 | 保留修正,最终 gate 复跑 |
| out-of-source fixture 路径 | 55 | 错误统一指向不存在的 `.build/tests/data/test_infer_identity.onnx` 或 `py_worker_fake.py`(2646 为临时 model 目录中 copy 失败);源文件 `tests/data/*` 实际存在,`QFileInfo(__FILE__)` 在相对 `__FILE__` 下解析到 build 树 | 基线测试基础设施问题;涉及 16 个 target,不做超首批预算的批量重构 |
| host GDAL/Qt/perf | 7 | 207 ballpark 诊断、579 libgdal SIGSEGV、1129 RSS 169.98 MiB > 64、2522 loopback 被 HTTP 策略拒绝、3607 SIGSEGV、4039 RPC SHA 漂移、4255 Qt layout 无位移 | 宿主 GDAL 3.13 / Qt / 分配器/策略差异;实现与测试均未被本 track 修改 |
| product-baseline(写范围外) | 46 | 逐条断言见下 | OUT_OF_SCOPE;不弱化测试、不改只读模块 |

- product-baseline 46 条清单:
  - permission/catalog(2):414,903。宿主 uid=1000 且无 effective capabilities;独立 `chmod 500` 目录写探针被正确拒绝,故 414 的恢复成功与 903 的 unreadable-root 异常均属产品契约失败,不是 root 环境豁免。
  - preflight/catalog/UI(5):1031,1042,1047,1526,1585。preflight/golden 的 output 被兼容性探测当成 input,报 `input_not_found`(D-009)。
  - geospatial operators(13):2072,2110,2140,2479,2641,2682,4397,4504,4514,4526,4636,4697,4773。
  - surface/meta/provider(7):2358,2359,2360,2374,2451,2455,2723。
  - dataset/experiment/execution(19):2972,2974,2975,2980,2983,2984,2990,3082,3182,3183,3234,3337,3339,3341,3342,3373,3379,3380,3474。其中 3373 的 20k-run scan 超过 120 s 被手动 SIGTERM,按 Subprocess terminated 计入,不计为通过。
- 上述 46 条所在 `src/**` 实现均不在本 track diff 中;本 track 仅修改 grader/recipes/science-context 三个产品模块,失败 target 不链接这些模块。归类为基线产品/测试契约问题,不宣称全套件绿。

## FAST_SUITE(最终,post-fix)

- 命令:`QT_QPA_PLATFORM=offscreen ctest -LE "SLOW|LONG_RUN|tier=platform" -I <200-test chunk> -j1 --timeout 120 --output-on-failure`;发现 **12813** 条 FAST(12930 总量,排除 117 条 SLOW/LONG_RUN/tier=platform)。
- 最终合成:第 1–24 块中仅受修正影响的第 2/3/4/15 块在最终构建后复跑(`/tmp/fast_suite_final_fixes/`),其余第 1、5–14、16–24 块保留有效原始日志(`/tmp/fast_suite_logs2/`);第 25–65 块使用续跑日志(`/tmp/fast_suite_logs5/`)。没有重复计数。
- 第 65 块的 `Parse error` 来自 `test_catch_forwarding` 的故意失败探针;CTest 仍给出完整 `13` 条总结(`2 failed`),计入有效结果。

| 指标 | 最终计数 |
| --- | ---: |
| Total | 12813 |
| Passed(含 Skipped) | 12461 |
| Failed | 352 |
| Skipped | 35 |
| Not Run | 0 |
| 总 wall time | 6331.69 s(105.53 min / 1 h 45 m 31.69 s) |

- 首 24 块原始 `4681 passed / 119 failed`;受影响块复跑后为 `4692 passed / 108 failed`(11 条首批修正转绿)。第 25–65 块为 `7769 passed / 244 failed`。
- 最终 352 条失败分类:

| 分类 | 数量 | 代表证据 / 处置 |
| --- | ---: | --- |
| artifact-path | 87 | 相对 `__FILE__` 使已提交的 `tests/data/test_infer_identity.onnx`、`py_worker_fake.py`、adversarial corpus 指向 `.build/tests/data`;涉及 model runtime/ensemble/provider 等 target,测试基础设施批量迁移超出首批 20 条预算 |
| source-root-env | 36 | `test_processing_swarm_w4_43/46` 依赖 `SICNU_SOURCE_DIR`,CTest workdir 下回退 `"."` 后 `in.good()` 失败;未修改产品源码 |
| python-env | 32 | 27 条 `SRE module mismatch`(CTest 固定 Python 3.12,测试启动 PATH 上的 3.14)+ 5 条 Python packaging 解释器输出解析失败;宿主环境问题 |
| host/perf | 7 | GDAL 3.13 ballpark/SIGSEGV、RPC SHA 漂移、RSS 超预算、Qt layout 等;实现与测试均未被本 track 修改 |
| host-ui | 5 | offscreen 字体/图标/预览渲染差异;未修改产品模块 |
| product-baseline | 185 | 未修改模块的契约漂移、崩溃或悬挂;逐条 target/断言见 `/tmp/fast_suite_summary.json` 与原始 chunk 日志 |
| **合计** | **352** | — |

- 手动终止的基线悬挂:3373(20k-run scan)、8022(favorite toggling)、9525/9528/9530(full-shell lifecycle)。均在 >120 s 后 SIGTERM,按 Subprocess terminated/aborted 计入,不计为通过。
- 结论:**全套件不是绿的**;12461 passed / 352 failed / 35 skipped / 0 Not Run。失败均不位于本 track 修改的三个产品模块;grader、lab_source、science-context、honesty 的全套件回归均通过。

### 最终定向门禁(2026-12-21)

| 门禁 | 结果 |
| --- | --- |
| `cmake --build --preset linux-dev -j2` + `--target test_obia_integration -j2` | exit 0 |
| `sh scripts/ci/compile_changed_guard.sh .` | 258 sites / 24 legal casts / 0 violations,exit 0 |
| `sh tests/test_r22_infra_bundle_guard.sh --repo-root .` | all legs passed,exit 0 |
| `ctest -R '_wave5_' -j1` | 11/11 passed,exit 0 |
| `ctest -R test_r14_D_vector_edit_honesty -j1 --timeout 120` | 24/24 passed,exit 0 |
| #2739 25 行精确回归 | 62/62 passed,exit 0 |
| #2739/deferred 定向族 | 108/108 passed,exit 0 |
| `test_lab_source` | 10/10 passed,exit 0 |
| R9 IO fixture 族 | 49/49 passed,exit 0 |
| GdalErrorHandler 精确族 | 8/8 passed,exit 0 |
| operator fixture 族 | 19/19 passed,exit 0 |
| OBIA integration | 3/3 passed,exit 0 |
| `git diff --check` | exit 0 |

## 轮次表

| 轮 | 改动 | 验证 | 结果 | 下一步 |
| --- | --- | --- | --- | --- |
| R1a | `tests/test_obia_integration.cpp:44` 去 const(CI 50308062127 断言原位);`scripts/ci/compile_changed_guard.{sh,py}` 新建 | `sh scripts/ci/compile_changed_guard.sh .` | 166 call sites / 19 const_cast / **0 violation**, exit 0(修复前 1 violation) | R1b |
| R1b | `tests/test_harness9_contracts.cpp:736` 去 const(子代理 #1 审计发现的 C++ 成员形式盲区外违规,`GDALDataset::SetGeoTransform(double*)` 收 const 数组);扫描器补成员形式 | 扫描器变异验证 | 红:`tests/test_harness9_contracts.cpp:738` 1 violation exit 1 → 绿:258 sites / 24 casts / 0 violation exit 0 | R1c |
| R1c | `tests/test_r22_infra_bundle_guard.sh` incremental 腿 oracle 同步 12.0 契约(根因:49ef26440e 改语义未同步 oracle) | `sh tests/test_r22_infra_bundle_guard.sh --repo-root .`;变异(`rm -rf "$bundle"` 注入) | all legs passed, exit 0;变异后 FAIL: verified data/samples was not reused(oracle 咬合),还原后 exit 0 | R2–R3 |
| R2–R3(准备) | #2739 25 行映射核对(子代理 #1 独立复核:4 处勘误已入 BASELINE §3 — 2718/2721/2722/2737 测试归属、2723 无测试、2714/15 范围收窄);wave5 目标 4 个 11 用例注册(含 R2-6 负例)(grader×2 / broker×1 / 源契约钉×5 / 行为导出×2) | `cmake --preset linux-dev` ×2 | exit 0 ×2 | 构建完成后跑 wave5 + 25 行回归 |
| 构建中断(外部) | 首次重试构建在 [1918/11943](链接 libqgis_core 时)被外部信号终止:`ninja: build stopped: interrupted by user.`(非本 track 发出;宿主 3 个并行 track 构建,未见本 track 内 kill)。日志 /tmp/build.log,断点续建 /tmp/build2.log | (监控中) |
| R4 | 9 条 scope-deferred 处置:already-fixed ×5(X-UI-06-F02 #2630 / AG-13-F01 #2694 / AG-13-F02 #1733+5cf0127d3f+抽样复核 / SP-02-F03 fa305efdbc / SP-07-F03 totalMatches)+ UI-18-F03 already-fixed(R30-T07 #2061)= 6 条;实修 ×3(SP-04-F01/05-F06/07-F02) | 现场逐条核对 + 定向 ctest | grader wave5 3/3、grader engine 8/8、broker concurrency 14/14 + wave5 lock 1/1、lab_source 10/10 均通过 | R5–R8 |
| R5–R8 | 15 条 followup:already-fixed ×1(AG-03-F02,raster_display_service.cpp:44 现场注释)+ wontfix-needs-design ×14(逐条依据 = 原审查理由,现场现状逐一核实未变);#2646 P3 ×4 复核入表;W1b 悬挂根因(64f8a43629 模态 Save/Discard;两用例未武装 armModalRecorder → exec() 永久阻塞,自 12-08 必然悬挂)+ 测试侧修复 | 现场 grep/reads + `ctest -R test_r14_D_vector_edit_honesty --timeout 120` | **24/24 passed**,exit 0;deferred 处置表 28 行,open=0 | R9 |

## `git status --porcelain` 存档

首次 commit 前(Phase 0):

```
?? .planning/foundation-main-green-and-wave4-debt-202612/
 M .gitignore
```

最终 commit 前(Phase 8):

```
 M .planning/foundation-main-green-and-wave4-debt-202612/DECISIONS.md
 M .planning/foundation-main-green-and-wave4-debt-202612/EVIDENCE.md
 M .planning/foundation-main-green-and-wave4-debt-202612/PR_BODY.md
 M .planning/foundation-main-green-and-wave4-debt-202612/REVIEW_LOG.md
 M CHANGELOG.md
```


## P0 (out of scope) — InspectorHost teardown UAF

- 命令:`cd .build/linux-dev/tests && QT_QPA_PLATFORM=offscreen ./test_r14_D_vector_edit_honesty "Save Edits: failed commit does not fall through to the Edits saved status"` → SIGABRT / `double free or corruption (!prev)`;同用例在 `.build/linux-dev` 直接运行通过。
- gdb 子进程栈:`QList<InspectorSection*>::detach` → `qt_assert` → `QObject::destroyed` → `InspectorHost::registerSection` lambda(`inspector_host.cpp:43`)→ `InspectorHost::~InspectorHost` → `QgisDesktopWindow::~QgisDesktopWindow` → `ShellFixture::~ShellFixture`。
- 根因:`m_sections` 是 `InspectorHost` 成员,析构顺序先成员后基类;`QWidget` 基类删除子 section 时 lambda 仍访问已销毁成员。引入提交 cd1e30a895。
- 处置:产品文件不在本 track 写范围 → P0 out-of-scope;测试侧 `ShellFixture::~ShellFixture` 在 host 存活时显式删除 sections(不删除/弱化任何断言)。

## OUT_OF_SCOPE

- **P0 — InspectorHost teardown UAF**:见上节 gdb 栈;产品文件 `src/app/workbench/inspector_host.*` 不在本 track 写范围,测试侧已 containment,24/24 honesty 通过。
- **product-baseline 185 条**:最终 FAST_SUITE 分类,全部位于本 track 未修改的产品模块。preflight/golden output-port 误判、permission/catalog 契约失败、catalog/surface/meta 漂移、dataset/experiment/promotion 契约失败、runtime 崩溃/悬挂等移交对应模块 owner。
- **artifact-path 87 条 + source-root-env 36 条**:相对 `__FILE__` / 缺失 `SICNU_SOURCE_DIR` 的测试基础设施问题;前者涉及 model/provider/corpus,后者为 W4-43/W4-46 源契约测试。属批量迁移,超出 R9 首批 20 条预算。
- **python-env 32 条**:27 条 SRE 解释器错配 + 5 条 Python packaging 解释器输出解析失败;宿主环境问题。
- **host/perf-baseline 7 条 + host-ui 5 条**:GDAL/Qt/perf/offscreen 差异;非本 track 引入,保留原始失败日志与断言(RSS 项只证明当前宿主未达阈值,不单独判定产品性能回归)。

## NOT_EXECUTED 明细

- SP-05-F06(filesWithSuffix)竞态降级:确定性复现需 mid-scan 删除注入,无确定性测试;归因 = 与 #1463 已验证先例(recipe_registry.cpp:130、provider_interfaces.cpp:96)逐字同型改写;既有 test_lab_source 套件作为行为面回归运行(R3-4 justified)。

## 存在性断言

2026-12-21,在 worktree 根执行 goal-template.md §存在性断言两条命令:

- assertion 1:`test -e` 未匹配缺失路径,输出 **0 行**,exit 0。
- assertion 2:`test -e` 未匹配缺失路径,输出 **0 行**,exit 0。

## 不可判定词断言

`grep -E "尽量|适当|必要时|合理|充分|酌情" .planning/foundation-main-green-and-wave4-debt-202612/GOAL.md | grep -vc "grep -E"` → **0**,exit 0(统计命令自身按模板排除)。
