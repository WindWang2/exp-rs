# BASELINE — foundation-residual-red-zero-202612

基线：`origin/master` = `12906c22f369301dbab64ea2630017aac7568027`（2026-12-27，`git log --oneline 12906c22f..origin/master` 空——无新提交）。
worktree HEAD（首次 commit 后）：`b5abf72570`。主检出 `master` 落后 394 提交（仅说明主检出台账陈旧，不影响本 track）。

---

## §1 清单来源抄录（Phase 0 步 4，逐字）

### §1.1 #2996 `.planning/foundation-test-build-debt-202612/PR_BODY.md` 「基线红」

> ## 基线红（不计入本 track，夹具库前后同码同用例）
>
> | 目标 | 现象 | 归属证据 |
> | --- | --- | --- |
> | `test_m2_dialog_stress` | rc=42：5 用例 4 过 1 败（`dlg.minimumWidth() >= 500`） | stash 本轮改动 → 以 `origin/master` 的 `tests/CMakeLists.txt` 构建 → 同码同用例集（EVIDENCE R7） |
> | `test_batch_processing_dialog` | rc=42：7 用例 5 过 2 败 | R8 前态 = master 配方，同码 |
> | `test_edit_roi_semantics` | rc=42：5 用例 4 过 1 败 | R9 前态 = master 配方，同码 |
> | `test_mission_runtime_parity` | rc=42：6 用例 5 过 1 败（`pi/exp-rs-spatial.ts` 工具清单的 source-pin） | R3 前态 = master 配方，同码；`pi/**` 对本 track 只读 |
> | `test_obia_main_window` | 链接失败，无二进制 | master 配方自身从未正确链接（R4 前态构建日志 FAILED：`vtable for sicnu::app::GuiJobHandle`；收口构建仅此 1 个 FAILED） |
>
> R4 的 112 个消费者中，51 个在 master 配方下本就构建失败（AUTOMOC/链接缺陷）；夹具库修复了其中 50 个（终态逐个复核，仅 `test_obia_main_window` 仍无法链接）。收口逐目标比对（290 个目标）：同绿 241、同红 5（4 个基线红 + 1 个前后均无二进制）、转绿 40、输出等价 4、回归 0；用例集合实际比对 210 对，差异 0。

### §1.2 #2996 「needs-source-seam」

> | 源 | 消费目标 | 类型 | 所需接缝 |
> | --- | --- | --- | --- |
> | `src/python/qgis_python.cpp` | `test_python_engine` / `test_python_plugin_manager` / `test_plugin_host` / `test_python_plugin_host` / `test_python_processing_provider` / `test_python_script_editor`（均在 `if(SICNU_EMBED_PYTHON)` 内） | 必须改源 | 第 827 行 `QTextCodec::ConverterState state( Qt::ConvertInvalidToNull )` 使用 Qt4 时代的 `Qt::ConvertInvalidToNull`，Qt6 下不存在（仅有 `QStringConverterBase::ConvertInvalidToNull`）。用 ninja 真实编译命令 + `-DSICNU_EMBED_PYTHON=1` + 系统 Python 头做编译探针：其余 4 个 TU rc=0，此 TU rc=1。`src/**` 对本 track 只读。 |
> | `src/python/sicnu_python_api.cpp`、`src/python/sicnu_python_runner.cpp`、`src/app/python/sicnu_app_interface.cpp`、`src/core/plugin_host.cpp` | 同上 6 个嵌入 lane 目标；后两者另被 `test_pipeline_runner` / `test_workflow_resume_provenance` 在 `if(SICNU_EMBED_PYTHON)` 内直接编译 | lane 守卫 | 修掉上一条的枚举后：`if(SICNU_EMBED_PYTHON)` 内建 `test_fixture_python_host`（5 源）并把上述目标改为链接它。linux-dev 预设下 `SICNU_EMBED_PYTHON=OFF`，这些目标不存在，本 track 无法做构建验证（编译探针 4/5 通过）。 |
> | `src/app/active_view_host.cpp` | `test_python_engine` / `test_python_processing_provider` / `test_python_script_editor`（嵌入 lane） | lane 守卫 | 其 moc 已在 `test_fixture_app_shell`；这三个目标仍直接编译实现 TU，落地 python 夹具时须同时改为链接 `test_fixture_app_shell`（+ `test_fixture_dialog`）。三者各自都编译 `qgis_python.cpp`，在 Qt6 lane 上本就不可构建，linux-dev 上为幻影，改动不可验证。 |
> | `src/cli/rs_pipeline_runner.cpp` | `test_pipeline_runner` / `test_workflow_resume_provenance`（真实；ci-full 上以 `SICNU_EMBED_PYTHON=1` 编译），`test_python_plugin_host`（嵌入 lane） | lane 私有宏 | 该 TU 有 4 处 `SICNU_EMBED_PYTHON` 条件编译（其头 1 处）：夹具副本需要在 `if(SICNU_EMBED_PYTHON)` 内带同一编译定义，并在 ci-full lane 上做一次构建验证；linux-dev 无法验证该分支。 |
> | `src/app/dialogs/sicnu_algorithm_dialog.cpp` | `test_gui_wave8_short_help_dialog` / `test_m2_batch_b_dialogs`（与 master 相同：经 `sicnu_add_dialog_test` 位置参数直接编译） | 构建接线门禁 | `test_build_wiring_drift` 规则 11 把该 TU 的 `#include "main_window.h"` 判为"使用了 `main_window.cpp`"（TU 自身的 `SicnuAlgorithmDialog::closeEvent` 覆写与头中声明的 `QgisDesktopWindow::closeEvent` 同名），要求嵌入它的夹具链接 `sicnu_geo_rs_shell`（`EXCLUDE_FROM_ALL` 的整壳静态库，25 个消费者不能挂）。目标文件实测不引用任何 MainWindow 符号（nm 为空）。接缝：删掉该 TU 未使用的 `#include "main_window.h"`，即可并入 `test_fixture_dialog_forms`。 |

### §1.3 #2996 「P0 / P1（范围外，另开 issue）」

> - **P1** `src/python/qgis_python.cpp:827`：Qt4 时代的 `Qt::ConvertInvalidToNull` 使 `SICNU_EMBED_PYTHON=ON` lane 上所有编译该 TU 的目标无法在 Qt6 下构建。
> - **P1** `tests/test_build_wiring_drift.cpp` 规则 11 的标识符归属会把 TU 自身的覆写算到无关头上，且不绑定 helper 调用点的位置参数（同一个 TU 写在 `add_library` 里会被报、经 helper 位置参数嵌入则不报）；规则 13 不认识显式 moc。给门禁补这两点后 `sicnu_algorithm_dialog.cpp` 类误报即可消除。
> - **P1** `scripts/dev/test_build_debt.py` 在 8 条已登记剩余存在时恒 exit 1，作为回归报警需要一个"已登记豁免"机制（如 `--allowlist`）才能重新可用。
> - **P2** `src/execution/execution_id.h` include `<QString>` 却不自带 Qt 包含路径（`test_fixture_outputs_framework` 因此需链接 `Qt6::Core`）；`tests/test_gdal_errors.cpp` 以 `QDir::current()` 取路径，只在 ctest 的工作目录下成立。

### §1.4 #2883 `.planning/foundation-fast-suite-green-202612c/PR_BODY.md` 「终跑原始失败去向明细」第 3、6 行

> | 3 | `the mission family is wired into every surface` | out-of-write-scope (`pi/**` Read-only 只读区) | `QT_QPA_PLATFORM=offscreen ctest -R '^(the\ mission\ family\ is\ wired\ into\ every\ surface)$' -j1 --timeout 150 --output-on-failure` | `pi/exp-rs-spatial.ts` 的 tool-domain 列表缺 mission（`"meta,spatial,...,mission"` 字面检查失败）；GOAL Read-only 明列 `pi/**`，本 track 禁改，故本机不可处置 |

> | 6 | `test_buildci_swarm_w6b_01::w6b01 scientific-recipe preflight operators match executable stages` | 数据派生物/源规格对齐回退（04 再生成覆盖 #2480 手工对齐） | `QT_QPA_PLATFORM=offscreen ctest -R '^(test_buildci_swarm_w6b_01::w6b01\ scientific\-recipe\ preflight\ operators\ match\ executable\ stages)$' -j1 --timeout 150 --output-on-failure` | 测试比对 `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json` 内 `preflight.required_operators`（3 个：`rs:temporal_composite,rs:temporal_index_series,rs:threshold_raster`）与其 `stages` 中 `kind=="operator"` 阶段（1 个：`rs:temporal_composite`，其余含 temporal_index_series/threshold_raster 的步骤为 `human_only`）。#2480（`0deafe2b82`）曾专门手工修该 JSON preflight 并新增本测试钉死，04 的再生成提交 `650f20ecbf` 用编译器整体重生成覆盖了该手工对齐（编译器 `recipe_compiler.cpp:472-475` 把 `lab.requiredOperatorIds` 并入 preflight 以保持 `data` 编译 drift 门禁绿）。修复需要改 `data/**`（源 lab 规格或重生成配方 JSON），而 `data/**` 是 GOAL Read-only 交 04 区；本分支对该 JSON、`data/labs`、`src/recipes` 和 `tests/test_buildci_swarm_w6b_01.cpp` 全部零 diff，且 `Committed artifacts are drift-free` 与 `teaching_foundation_e2e` 在终跑中均绿，改编译器或弱化 14 绿 1 红的测试 oracle 都会破坏既有契约 → 正当 `deferred-owned-by-04` |

### §1.5 #2883 「移交 04 清单（deferred-owned-by-04）」表头与第 1 行

> 下表状态列全部为 `deferred-owned-by-04`，每行含类别、复现命令与书面理由；覆盖收尾全量 `summary.json` 中所有归入该归属的失败（生成时脚本断言了与「表 2」合并后的失败名集合与终跑失败名集合**精确相等**）。
>
> | 1 | `test_buildci_swarm_w6b_01::w6b01 scientific-recipe preflight operators match executable stages` | deferred-owned-by-04 | 数据派生物/源规格对齐回退（04 再生成覆盖 #2480 手工对齐） | （复现命令同 §1.4 第 6 行） | （理由同 §1.4 第 6 行） |

### §1.6 #2991 `.planning/master-residual-deep-water-202612/PR_BODY.md` 「遗留（不在本 PR 范围）」5 条

> 1. **R6 的 benchmark 词表 ADR**：裁决（truth 词表为权威）目前只在 `.planning/foundation-fast-suite-green-202612c/DECISIONS.md` D-010 / D-030，`docs/adr/` 无条目。按 AGENTS.md 现行规则下一个号是 0219。
> 2. **ADR 0213 撞号**：`0213-run-history-record.md` 与 `0213-session-resilience.md` 并存，README 映射未收录；AGENTS.md 仍称"每个编号唯一"。
> 3. **R7 的别名解析层**（"产品本地编号 → 官方波段"，未知降级 unknown）：需 INPE 官方文档裁定（`needs-domain-ruling`）。
> 4. **其余引用 kmeans 的 14 个测试二进制**在 `attempts=10` 下未实测——属 #2882 合并前的职责。
> 5. **R3 的单元级最小复现**（`test_network_probe.cpp` 内"真 fetcher 打 loopback"一例）未写；case2 已通过集成路径转绿，不再阻塞。

#2991 遗留与本 track 清单的关系：第 5 条 = 本 track item-11；第 1/2/3 条不在 GOAL 封闭清单内（ADR 类，本 track "不新增 ADR"；别名层 needs-domain-ruling）；第 4 条随 #2882 已合并。Phase 0 实测：`docs/adr/` 中 0219 是否已由其它 track 补上、0213 撞号是否仍在——结果见 §5。

---

## §2 11 项清单与定向复现（Phase 0 步 6–7）

| # | 项 | 来源 | 复现命令 | 复现结果（原文摘录） | 初判 |
| --- | --- | --- | --- | --- | --- |
| 1 | `test_m2_dialog_stress`（`dlg.minimumWidth() >= 500`） | #2996 基线红 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '^M2 ' -j1 --output-on-failure`（**全覆盖 5 用例**；注册名为纯 TEST_CASE 名。首轮 `-R 'M2 Dialogs'` 为子集匹配 3/5，恰好排除 Batch A/B 两用例——审查 #3 P0 纠正） | **实红**：`M2 Batch B Dialogs Structure and Reset Verification` → `:550 REQUIRE( dlg.minimumWidth() >= 500 )` → `0 >= 500`（1053/1054）；SECTION `ProductImportDialog` | 修复后绿（产品：`SicnuUi::polishDialog(this,560)`，D-010） |
| 2 | `test_batch_processing_dialog`（2 败） | #2996 基线红 | 同上 -R `'^Batch (dialog\|run\|algorithm\|RS) '`（**全覆盖 7 用例**） | **7/7 全绿**，含 #2996 所记两个 `[layout]` 用例（`Batch algorithm changes keep large Boolean captions…`:250、`Batch RS enum rebuilds tolerate long option captions…`:324）；红未再现 | closed-as-passing |
| 3 | `test_edit_roi_semantics`（1 败） | #2996 基线红 | 同上 -R `'^test_edit_roi_semantics$'` | 首跑 **exit 8**：`:209 CHECK( result.validPixelCount == 12 )` → `30 == 12`；`:213 CHECK( result.bands[0].max == 20.0*8+9 )` → `255.0 == 169.0`。归因+修复后 **exit 0，100% passed**（D-008：夹具双哨兵违反 GeoTIFF 单 GDAL_NODATA 约束；oracle 断言逐字未动） | 修复后绿（产品零改动） |
| 4 | `test_mission_runtime_parity`（`the mission family is wired into every surface`） | #2996 基线红 + #2883 行 3 | 二进制全量 `./tests/test_mission_runtime_parity`（**6 用例**） | needle 更新（D-007）后 **6/6，123 断言，exit 0**。原断言 `"meta,spatial,data,temporal,cartography,symbology,workflow,workspace,layout,harness,mission"`（引号须紧跟 mission）→ 新断言 `"…,harness,mission,asset"`；依据：`pi/exp-rs-spatial.ts` 默认族清单尾部新增 `asset`（GOAL 05），`pi/**` 归 track 06 不可改 | 修复后绿（测试侧 needle） |
| 5 | `test_obia_main_window`（链接失败） | #2996 基线红 | `cmake --build --preset linux-dev --target test_obia_main_window` + 二进制全量 `./tests/test_obia_main_window`（**14 用例**） | 两层断链（§3）；修复后链接 exit 0 + **14/14，120 断言，exit 0**（含 `ObiaAdapter:*`、`OBIA/MapTools:*`） | 修复后绿（测试链接序） |
| 6 | `qgis_python.cpp:827` `Qt::ConvertInvalidToNull` | #2996 P1 | 编译探针（§4） | `python scripts/dev/test_build_debt.py` 默认 exit 1，含 `src/python/qgis_python.cpp`（5 消费者）✓ 已复现 | |
| 7 | `test_build_wiring_drift` Rule 11 / Rule 13 | #2996 P1 | `ctest -R 'build wiring drift' -j1`（11 个注册分节） | pristine 基线 **221 违例**（#2994/#3000 漂移，D-006②）；缺陷修复 + 漂移修复后 **11/11 全绿**（红→绿记录见 R5） | |
| 8 | `test_build_debt.py` 无豁免机制 | #2996 P1 | `python scripts/dev/test_build_debt.py` | **已复现**：默认 exit **1**，命中 8 条——`sicnu_app_interface.cpp`(5)、`plugin_host.cpp`(5)、`qgis_python.cpp`(5)、`sicnu_python_api.cpp`(5)、`sicnu_python_runner.cpp`(5)、`active_view_host.cpp`(3)、`rs_pipeline_runner.cpp`(3)、`sicnu_algorithm_dialog.cpp`(2)；`--json` exit 0（top keys: cmake_file/min_count/production_sources/sources_compiled_by_two_or_more/entries）；grep `allowlist\|exempt\|waiver\|registered` 于脚本 0 命中 | R5 夹具清偿 7 条 → 2 条；`--allowlist` 落地，exit 0/1 行为 8 分支实测 |
| 9 | lab14 preflight（3 required vs 1 executable） | #2883 行 6 | `ctest -R 'test_buildci_swarm_w6b_01'`（23 用例）+ `-R 'Committed artifacts are drift-free'` | 编译器侧修复（D-011）后：w6b **23/23 全绿**（含 `scientific-recipe preflight operators match executable stages`）+ drift-free **1/1 绿** | |
| 10 | `the mission family is wired into every surface` | #2883 行 3 | 同 item-4（同一二进制） | needle 更新后 6/6 绿（含该用例）——**非** closed-as-passing，需测试侧更新（D-007） | 修复后绿 |
| 11 | `test_network_probe.cpp` 缺"真 fetcher 打 loopback"例 | #2991 遗留 5 | `-R 'QgisNetworkProbe\|GetCapabilities over loopback'` | 新用例 `the production blocking fetcher fetches GetCapabilities over loopback` 实跑 **9/9 passed**（`Test #750 … Passed 0.63s`，仅连 127.0.0.1） | |
| 12 | `execution_id.h` include `<QString>` 不自带 Qt 包含路径（P2） | #2996 P2 | 源码核查 + 消费目标核查 | 线索修正：实际路径 `src/processing/framework/execution_id.h`（§6.c）；两个测试消费者均已显式提供 Qt6::Core 编译面（`test_execution_id` 经 `sicnu_add_test`；`test_fixture_outputs_framework` 显式链 Qt6::Core 并带注释） | R7 复核后处置（候选：closed-as-passing / 残留收尾） |
| 13 | `test_gdal_errors.cpp` 用 `QDir::current()` 取路径（P2） | #2996 P2 | 源码核查 + `-R 'GdalErrorHandler'` ×2 | **线索已失效**：master 现用 `QTemporaryDir`（line 35/62），无 `QDir::current()`；残留未使用的 `#include <QDir>`（line 8）已删 | closed-as-passing：删残留 include + 两次定向复跑（结果见 R7） |

Phase 0 步 6 的"两次通过 → 核销候选"规则适用对象：item-10（mission）。

---

## §3 `test_obia_main_window` 链接失败定位（Phase 0 步 7）

两层链接失败（复现原文见 EVIDENCE 复现表）：

1. **第一层（#3003 缺陷，本地未提交解锁）**：`libqgis_gui.so` 本体构建失败——`qgsbrowserdockwidget_p.cpp` 误列 `QGIS_GUI_PRIVATE_HDRS` → 双重 AUTOMOC multiple definition `moc_qgsbrowserdockwidget_p`。处置 = D-006 ①。
2. **第二层（归档序，本 track 修复）**：解锁后链接继续，暴露 15 条 `undefined reference to sicnu::app::GuiJobHandle::* / RsScanPool::*`，全部来自 `src/app/classification/libqgis_app_classify.a(qgsclassificationmainwindow.cpp.o)`（用法由上游 `a1029d69d9` "fix(sweep): dispose W4 second-wave production clusters (295 findings)" 引入）。定义 TU = `src/app/shell/gui_job_adapter.cpp` + `src/app/widgets/rs_scan_pool.cpp`，仅由两处编译：`sicnu_geo_rs_shell`（STATIC EXCLUDE_FROM_ALL，仅最终可执行体链接）与 `test_fixture_dialog`（tests/CMakeLists.txt:518）。链接线上 `libtest_fixture_dialog.a` 排在 `libqgis_app_classify.a` 之前 → ld 扫夹具时无 pending 未定义 → 成员不拉入。
   - 修复：`qgis_app_classify` 提为直接依赖、列于 `test_fixture_dialog` 之前（D-009）；重建 OBIA_EXIT=0、0 条 undefined reference。
   - 目标块核对：`add_executable(test_obia_main_window)` 链 `qgis_app_obia`（注释言明 classify 经其传递），夹具在第二个 `target_link_libraries` 追加——传递依赖（classify）落位在直接夹具之后，即断链根因。


**原始错误行粘录**：

第一层（`/usr/bin/ld`，libqgis_gui.so）：

```
src/gui/CMakeFiles/qgis_gui.dir/qgis_gui_autogen/mocs_compilation.cpp.o:…/src/gui/qgis_gui_autogen/KGL6C277NT/moc_qgsfeaturefilterwidget_p.cpp:127: multiple definition of `QgsFeatureFilterWidget::staticMetaObject'
…/qgis_gui_autogen/KGL6C277NT/moc_qgsfeaturefilterwidget_p.cpp:166: multiple definition of `QgsFeatureFilterWidget::metaObject() const'
```

第二层（解锁 gui 后链接 `tests/test_obia_main_window`）：

```
/usr/bin/ld: src/app/classification/libqgis_app_classify.a(qgsclassificationmainwindow.cpp.o): in function `QgsClassificationMainWindow::QgsClassificationMainWindow(QgisInterface*, QWidget*)':
…/src/app/classification/qgsclassificationmainwindow.cpp:232:(.text+0xc6a): undefined reference to `sicnu::app::GuiJobHandle::GuiJobHandle(QObject*, sicnu::TaskCenter*)'
…/qgsclassificationmainwindow.cpp:338:(.text+0x2b6c): undefined reference to `sicnu::app::GuiJobHandle::~GuiJobHandle()'
…/qgsclassificationmainwindow.cpp:345:(.text+0x2c0b): undefined reference to `sicnu::app::RsScanPool::instance()'
…/qgsclassificationmainwindow.cpp:2882:(.text+0x20aeb): undefined reference to `sicnu::app::GuiJobHandle::cancel()'
```

## §4 嵌入 Python 编译探针（Phase 0 步 8）

命令来源：`ninja -t commands "tests/CMakeFiles/test_python_engine.dir/__/src/python/qgis_python.cpp.o"`（cwd `.build/ci-full`，tail -1，16,497 字节真实编译命令，含 `-DSICNU_EMBED_PYTHON` 与 Qt 包含路径）；探针脚本剥去 `-o/-c/-MD/-MT/-MF/-MMD` 后追加 `-fsyntax-only`（`/tmp/rsz-probe-clean.sh`，本地留档）。

**修复前（rc=1）原文**：

```
qgis_python.cpp:827:47: error: 'ConvertInvalidToNull'不是'Qt'的成员
  827 |         QTextCodec::ConverterState state( Qt::ConvertInvalidToNull );
qgis_python.cpp:828:63: error: invalid conversion from 'QTextCodec::ConverterState*' {aka 'QStringConverterBase::State*'} to 'int'
note: 候选来自 /usr/include/qt6/QtCore5Compat/qtextcodec.h:59:
  QString toUnicode(const char *in, int length, ConverterState *state = nullptr) const
```

**修复后（rc=0）**：同一命令 → `PROBE_AFTER_RC=0`；stdout+stderr 合计 **0 字节**（`wc -c /tmp/rsz-probe-after.txt` → 0——`-fsyntax-only` 成功时编译器零输出）；`grep -c error` → 0。gate 2 另一断言：`rg -n 'Qt::ConvertInvalidToNull' src` → 无输出、退出码 1（rg 的无命中语义）。

## §5 #2991 遗留现状核查（子代理实测）

- `docs/adr/0219-*.md` **仍不存在**（203 个 ADR；grep benchmark 无词表 ADR）→ 遗留 1 仍开放，不在本 track 清单（"不新增 ADR"）。
- ADR 撞号：`ls docs/adr | cut -c1-4 | uniq -d` → `0213`（`0213-run-history-record.md` 与 `0213-session-resilience.md` 并存）→ 遗留 2 仍开放，不在本 track 清单。
- 遗留 3（别名层 needs-domain-ruling）、遗留 4（kmeans attempts=10，#2882 已合并前职责）不在本 track 清单；遗留 5 = 本 track item-11。

## §6 子代理 #1 独立审计（归档摘要 + 线索修正）

子代理为只读审计（89 次工具调用，全程未改文件）。**与 GOAL 线索的偏差（以实测为准）**：

| # | 线索 | 实测 | 对处置的影响 |
| --- | --- | --- | --- |
| a | `Qt::ConvertInvalidToNull` 在 `qgis_python.cpp:827` | 实际在 **825 行**（`if ( state.invalidChars > 0 )` 在 827）；全 src 仅此一处；文件含 `<QTextCodec>`（QtCore5Compat），无 `<QStringConverter>` | R4 修复点以 825 行为准；GOAL 的"827"是 #2996 行号口径 |
| b | `pi/exp-rs-spatial.ts:129` 默认列表含 mission → 可能已愈 | mission 在列表中，但列表尾部新增 `asset`（GOAL 05）：`"meta,...,harness,mission,asset"`；而 `test_mission_runtime_parity.cpp:198-200` 钉的字面量要求 `...,harness,mission"`（引号紧跟）→ **仍红** | item-10 不可 closed-as-passing；修复须在测试侧更新针（`pi/**` 属 06） |
| c | `src/execution/execution_id.h` | 路径实为 **`src/processing/framework/execution_id.h`**（无 src/execution/）；`#include <QString>` 在 line 4；消费者 `test_execution_id`（`sicnu_add_test` 链 Qt6::Core）与 `test_fixture_outputs_framework`（显式链 Qt6::Core，附注释 2317-2318 说明正是为了这个头） | item-12 的编译面已由消费者按 #2996 的接缝方案补齐；R7 复核后处置 |
| d | `test_gdal_errors.cpp` 用 `QDir::current()` | **已不成立**：现用 `QTemporaryDir`（line 35/62 两处 static QTemporaryDir）；仅剩 line 8 未使用的 `#include <QDir>` 残留 | item-13 在 master 已被上游修复；本 track 收尾：删残留 include + 两次定向复跑 → closed-as-passing |
| e | lab14 源规格 = `data/labs/lab14_cartographic_mapping.labspec.json` | lab14 是 step-less v2 wrapper（无 steps/requiredOperatorIds）；经 `data/labs/lab-registry.json` 解析到 D3 源 **`data/labs/lab11_cartographic_mapping.labspec.json`**：其 `operators[]`（line 62-90）声明 3 算子，但步骤里仅 s2 带 `rs:temporal_composite`（其余为无 operator_id 的人类步骤——"human_only 步骤引用算子"的说法不成立，算子只在 operators[] 元数据里） | R6 编译器交集修复影响面实测：仅 lab14 的 D3 源输出改变（其余 labspec 交集==并集；纯 .lab.json 无 requiredOperatorIds，交集语义字面应用于全部文件会使 lab01-11 预检变空——故交集必须只作用于 requiredOperatorIds 并入项，步进算子并集保持） |
| f | `test_obia_main_window` 目标源列表缺 `gui_job_adapter.cpp` | 目标源列表只有 `test_obia_main_window.cpp`，但其第二个 `target_link_libraries`（tests/CMakeLists.txt:9292-9295）已链接 `test_fixture_app_shell` + `test_fixture_dialog`，且 `test_fixture_dialog` 源表 line 515 含 `gui_job_adapter.cpp`（析构定义 cpp:70） | "补齐实现或夹具库"在表面已成立；链接失败根因须以真实错误输出定位（§3 待构建） |
| g | Rule 11 位置 `:2747`、Rule 13 `:2952` | 确认：Rule 11 = `check_embed_companion_sources`（2747-2877，标识符归属 per-header + use-evidence），Rule 13 = `check_embed_automoc`（2952-3046，`automoc==1` 或链接闭包内 AUTOMOC-on 提供者）；**0 处 `qt6_wrap_cpp|.moc|moc_output`**——显式 moc 不被识别（当前树 test_fixture_dialog 恰好 AUTOMOC ON 才绿） | R5 的两处判定缺陷与 GOAL/#2996 描述一致；mutation TEST_CASE（"wiring oracle rules kill injected faults (mutation)"，line 3207）已有人造违规骨架可扩展 |
| h | `test_build_debt.py` 无豁免 | 确认（734 行，0 命中 allowlist/exempt/waiver）；exit 语义：2=cmake 缺失，0=`--file`/`--json`/无命中，1=有命中；`sicnu_add_dialog_test` 位置参数语义：`PARSE_ARGV 1` + `ARG_UNPARSED_ARGUMENTS` 追加为源 | allowlist 设计输入齐备 |
| i | mission 测试文件路径 | **`tests/test_mission_runtime_parity.cpp` 不存在**；实际文件 `mission-runtime-gate/tests/test_mission_runtime_parity.cpp`（姊妹 `tests/test_mission_surface_parity.cpp` 钉 bridge 较松、仍绿） | R3 修的针在 mission-runtime-gate 路径；GOAL 写范围的 `tests/test_mission_runtime_parity.cpp` 按条目（test 目标）理解 |
| j | 嵌入 lane 6 目标直编源 | `qgis_python.cpp` ×5、`sicnu_python_api.cpp` ×5、`sicnu_python_runner.cpp` ×5、`sicnu_app_interface.cpp` ×3、`plugin_host.cpp` ×3、`active_view_host.cpp` ×3、`rs_pipeline_runner.cpp` ×1（python_plugin_host）；`test_pipeline_runner`（9354-9357）与 `test_workflow_resume_provenance`（13138-13142）另直编 plugin_host/sicnu_app_interface（均在 `if(SICNU_EMBED_PYTHON)` 内）；`test_fixture_python_host` 不存在 | R5 夹具按 7 源设计（5 + active_view_host + rs_pipeline_runner 带 SICNU_EMBED_PYTHON 定义）；8 个 debt 源中 7 个可清偿，`sicnu_algorithm_dialog.cpp` 留 allowlist |

审计报告全文要点已并入 §2 各行初判与上表。
