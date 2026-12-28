# EVIDENCE — foundation-residual-red-zero-202612

政策：每条能力声明对应一条本地命令 + 退出码；未执行项显式标 `not-executed`。资源监视：构建期间每 60 s 记 load / mem（`/tmp/rsz-resmon*.log`，本机宿主 16 核 62 GB；降级阈值 RSS>70%（≈43.4 GB）或 load>24）。

## R0 — Phase 0 基线审计

### git / PR 状态（Phase 0 步 1–3）

- `git fetch origin --prune` → exit 0；`git rev-parse origin/master` = `12906c22f369301dbab64ea2630017aac7568027`（与基线一致）。
- `git log --oneline 12906c22f..origin/master` → 空（无新提交）。
- `git rev-list --count master..origin/master` = 394（主检出陈旧，本 track 全部工作在 worktree）；`origin/master..master` = 0。
- `gh auth status` → Logged in (WindWang2, keyring)。
- 开放 PR：`gh pr list --state open` → **2 个**（基线记 0）：#3002 `zcode/arch-debt-layer2-wrappers-and-direction-202612`（100 文件）、#3003 `zcode/hotfix-master-red-202612`（5 文件）。文件清单核对 → 与本 track 写范围零重叠（明细见 DECISIONS D-002）。#3003 的 5 文件：`src/gui/CMakeLists.txt`、`src/plugins/host/plugin_host_process_runtime.cpp`、`src/plugins/host/plugin_host_proxies.cpp`、`src/plugins/host/plugin_host_worker_main.cpp`、`tests/test_plugin_host_process.cpp`。
- 开放 issue：8 个（#2945、#2861、#2860、#2859、#2858、#2857、#2855、#2854）——与基线一致。
- 全程未执行 `gh run` / `gh pr checks` / 未读任何检查状态（No-CI 硬规则）。

### 工作区（runbook 步 1–2）

- `git worktree add ../exp-rs-foundation-residual-red-zero-202612 -b zcode/foundation-residual-red-zero-202612 origin/master` → exit 0，HEAD = `12906c22f3`。
- `.gitignore` 追加 3 行白名单（模式与 `lab-spec-data-driven` 一致）→ `git add -n` 实测 `add '.planning/foundation-residual-red-zero-202612/GOAL.md'` + `add '.gitignore'`（check-ignore -v 打出的是否定模式行，dry-run add 为权威验证）。
- 首次 commit：`b5abf72570`（`.gitignore` + GOAL.md）。
- gate-10 自检：`grep -E "尽量|适当|必要时|合理|充分|酌情" GOAL.md | grep -vc "grep -E"` → **0**。

### configure

| 命令 | 退出码 | 备注 |
| --- | --- | --- |
| `cmake --preset linux-dev`（worktree） | **0** | preset 记录见 D-001 |
| `cmake --preset ci-full`（worktree） | **1** | `SICNU_BUILD_OTB=ON requires the optional vendored ITK tree at itk_ref/CMakeLists.txt`——本机无 `itk_ref/`/`otb_ref/`（主检出亦无，环境限制）→ D-003 |
| `cmake --preset ci-full -DSICNU_BUILD_OTB=OFF` | **0** | `Configuring done` + `Generating done`；CMakeCache `SICNU_EMBED_PYTHON:BOOL=ON`；嵌入 lane 6 目标在构建图中（`ninja -t targets` 实测 `test_python_engine/test_python_plugin_manager/test_plugin_host/test_python_plugin_host/test_python_processing_provider/test_python_script_editor` 的 `qgis_python.cpp.o` 条目） |

### `test_build_debt.py` 复现（item-8，无需构建）

- `python3 scripts/dev/test_build_debt.py`（cwd worktree）→ **exit 1**；输出：`production sources compiled directly by test targets: 90 (115 target compilations)`；`sources compiled by >= 2 targets: 8`：
  `sicnu_app_interface.cpp(5) plugin_host.cpp(5) qgis_python.cpp(5) sicnu_python_api.cpp(5) sicnu_python_runner.cpp(5) active_view_host.cpp(3) rs_pipeline_runner.cpp(3) sicnu_algorithm_dialog.cpp(2)` —— 与 #2996「needs-source-seam」登记的 8 条逐条一致。
- `python3 scripts/dev/test_build_debt.py --json` → exit 0（dump 语义），top keys: `cmake_file / min_count / production_sources / sources_compiled_by_two_or_more / entries`。
- 豁免机制核查：`grep -nE 'allowlist|exempt|waiver' scripts/dev/test_build_debt.py` → 0 命中（R5 落地 `--allowlist`）。

### 基线定向构建（Phase 0 步 6 前置）



- `cmake --build --preset linux-dev --target test_m2_dialog_stress test_batch_processing_dialog test_edit_roi_semantics test_mission_runtime_parity test_obia_main_window test_buildci_swarm_w6b_01 test_build_wiring_drift test_gdal_errors test_network_probe` → 后台运行（全量依赖图，-j2 预设上限）。多轮结果：baseline9 exit 1（obia 第二层断链，见复现表）→ obia 修复后 `test_obia_main_window` exit 0；`test_edit_roi_semantics`/`test_mission_runtime_parity` 补建 exit 0；最终 linux-dev 全图 `cmake --build --preset linux-dev` → `ninja: no work to do`（FULLDEV3_EXIT=0，1464 个测试可执行文件）。
- 资源监视（`/tmp/rsz-resmon*.log`，60 s 间隔，全程 211 个采样）：**load 峰值 22.12**（1 分钟均值；阈值 24 = 1.5×16 核，未触发降级——峰值出现在 linux-dev 全图 + ci-full 嵌入 lane 双构建并发的 -j2×2 期间，两起 ld 信号 11 与 fast-suite attempt-1 的枚举失败均发生于该窗口，与内存压力一致）。**RSS：not-executed**——监视器 awk 的 `rss_mib=` 字段在全部 211 个采样中为空（表达式缺陷），未取得任何内存读数；不以 load 推断内存。补救：fast-suite attempt-2 期间 `free -g` 单点读数 已用 9 GB / 可用 53 GB（62 GB 宿主）。

### 编译探针（Phase 0 步 8）—— 基线（修复前）rc=1 / 修复后 rc=0

**修复后复验（R4，gate 2 要求粘入）**：`bash /tmp/rsz-probe-clean.sh`（同一命令：真实 ci-full 编译命令剥 `-o/-c/-MD/-MT/-MF/-MMD` 加 `-fsyntax-only`）→ **exit 0**，输出 grep "error" 计 **0**（`/tmp/rsz-probe-after.txt`，2026-12-28 实测）。gate 2 另一断言：`rg -n 'Qt::ConvertInvalidToNull' src` → 无命中（RG_RC=1）。

**修复前基线**（下表保留）：

命令来源：`ninja -t commands "tests/CMakeFiles/test_python_engine.dir/__/src/python/qgis_python.cpp.o"`（cwd `.build/ci-full`，tail -1，16,497 字节真实编译命令；该命令已含 `-DSICNU_EMBED_PYTHON` 定义与 Qt 包含路径；探针脚本剥去 `-o/-c/-MD/-MT/-MF/-MMD` 后加 `-fsyntax-only`，存 `.planning/.../probe-clean.sh`（本地留档，markdown 白名单不入库））。

退出码：**1**。错误原文（`/tmp/rsz-probe-clean-out.txt`，grep "error" 计 4 处 = 2 个错误 × 2 次出现）：

```
qgis_python.cpp:827:47: error: 'ConvertInvalidToNull'不是'Qt'的成员
  827 |         QTextCodec::ConverterState state( Qt::ConvertInvalidToNull );
      |                                               ^~~~~~~~~~~~~~~~~~~~
qgis_python.cpp:828:63: error: invalid conversion from 'QTextCodec::ConverterState*' {aka 'QStringConverterBase::State*'} to 'int'
  828 |         const QString decoded = codec->toUnicode( utf8Source, &state );
note: 候选来自 /usr/include/qt6/QtCore5Compat/qtextcodec.h:59:
  QString toUnicode(const char *in, int length, ConverterState *state = nullptr) const
```

两个编译错误（非一个）：① `Qt::ConvertInvalidToNull` 在 Qt6 不存在（#2996 记录的）；② `toUnicode(utf8Source, &state)` 在 Qt6 下落入 `(const char*, int, ConverterState*)` 重载、`&state` 无法转 `int`——R4 修复需两处同改。另注：`QTextCodec` 来自 `QtCore5Compat`（Qt6 的 Qt5 兼容库），其 `ConverterState` = `QStringConverterBase::State`，构造器收 `QStringConverterBase::Flags`。

### 复现记录（Phase 0 步 6/7）

前提：9 个基线二进制在 linux-dev 全部构建成功（`ls tests/test_*` 实测）。ctest 均为 `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '^<target>$' -j1 --output-on-failure`（cwd = worktree 根；注意 `ctest --preset` 不能在 `.build/linux-dev` 内运行——CMakePresets.json 不在该目录，首轮误跑已记入过程）。

| 目标 | 复现结果 | 归因 | 处置 | 复验 |
| --- | --- | --- | --- | --- |
| test_m2_dialog_stress | **exit 0**（绿） | GOAL 所述 `minimumWidth>=500` 基线红在当前基线态不再出现（上游已修复或环境差异；GOAL 允许 closed-as-passing） | closed-as-passing | 同命令 exit 0 |
| test_batch_processing_dialog | **exit 0**（绿） | 同上（2 处 [layout] 失败未再现） | closed-as-passing | 同命令 exit 0 |
| test_edit_roi_semantics | **exit 8**：`:209 CHECK( result.validPixelCount == 12 )` → `30 == 12`；`:213 CHECK( result.bands[0].max == 20.0*8+9 )` → `255.0 == 169.0`（60/62 断言、4/5 用例过） | **夹具违反 GeoTIFF 格式约束**：GDAL 实证 `The TIFFTAG_GDAL_NODATA only supports one value per dataset … This value of 1255 will be used for all bands on re-opening`——夹具给 band1 写 255、band2 写 1255 两个哨兵，重开后 band1 nodata 元数据 = 1255 → band1 的 255 哨兵不再被标记（max=255、42 全有效），band2 正常（30 有效）→ 交集 30。产品 `bandStatsPreview`（src/app/editing/rs_roi_semantics.cpp）忠实按 GDAL 报告判定，**产品无缺陷** | 夹具修复：两波段共享哨兵 255、掩膜区不相交（`tests/test_edit_roi_semantics.cpp` makeRoiRaster + 注释）；**全部 oracle 断言原样保留**（12/104/169/1044/1169），不减弱 | **exit 0**，`100% tests passed` |
| test_mission_runtime_parity | 首次运行：编译面修复后 **exit 0**（needle 更新为含 `,asset` 的 12 族清单，见 D-007） | pi/** 源钉住清单随 GOAL-05 新增 asset 族 | test 侧 needle 更新（D-007） | exit 0 |
| test_obia_main_window | 基线：**链接失败**。#3003 的 libqgis_gui 多重定义解锁后暴露第二层：`undefined reference to sicnu::app::GuiJobHandle::* / RsScanPool::*`（来自 `libqgis_app_classify.a` qgsclassificationmainwindow.cpp.o；用法由上游 `a1029d69d9` 引入） | 静态归档左到右解析：`test_fixture_dialog`（内含 gui_job_adapter.cpp + rs_scan_pool.cpp 两个定义 TU）在链接线上排在 `libqgis_app_classify.a` **之前**，扫描夹具时尚无 pending 未定义 → 成员不被拉入 | tests/CMakeLists.txt：`qgis_app_classify` 提为 test_obia_main_window 直接依赖、置于 test_fixture_dialog 之前（附注释） | 重建 OBIA_EXIT=0（0 条 undefined reference），ctest **exit 0** |

- 结论（**已被审查 #3 全覆盖复验修正**，见「审查 #3 回补」表）：item-2 batch 7/7 绿（closed-as-passing 成立）；item-3 edit_roi 归因产品正确；item-5 obia 为测试链接序；**item-1 m2 实红 → 产品修复一行**（`ProductImportDialog` 接入 `SicnuUi::polishDialog`，D-010）——产品源改动 = `src/app/dialogs/product_import_dialog.cpp` +6 行；item-4 mission 测试侧 needle。
- 运行时探针证据：GDAL C 探针 `/tmp/rsz-roi-probe/probe.c`（复刻夹具调用序列）打印 GDAL 官方警告 + reopen 后 `band 1 nodata=1255.000 ok=1`（应 255）。

**过程注记（假绿纠正）**：首轮 `-R '^test_<target>$'` 对 m2/batch/mission/obia 是**空匹配**（这些目标按纯 TEST_CASE 名注册、无目标名前缀，`No tests were found` 时 ctest 仍 exit 0）——首轮日志 `grep 'No tests were found'` 计 1 即识别；仅 edit_roi 首轮真实运行。纠正后以上表注册名形态重跑，全部带实测用例数与 `N% tests passed` 行（复验日志 `/tmp/rsz-ct2-*.log`，非空匹配实测 0 vacuous）。

## R6 — lab14 preflight 裁决 + 编译器再生成（提前执行，不依赖 A 组构建）

### 裁决（Autonomy default 2 的"二选一"）

**采纳编译器侧**：`required_operators` 保持 = 可执行 operator 阶段的算子集；`lab.requiredOperatorIds`（D3 `operators[].operator_id` 元数据）不再并入（`src/recipes/recipe_compiler.cpp` preflight 段删除 union 循环，加注释说明依据）。
依据：① #2480 的意图就是 preflight 与可执行阶段一致（其手工对齐 + 新增 w6b01 门禁钉死）；② #2883 记录的回归机制恰是"编译器整体输出覆盖手工对齐"——编译器侧不修，任何再生成都会再次覆盖；③ 实测影响面（子代理审计 + 本地 `--check`）：交集==并集对其余全部 lab 成立，唯一改变输出的就是 lab14 的 D3 源 `lab11_cartographic_mapping.labspec.json`——无需动任何 `data/**` 源规格；④ 源规格侧方案会让"operators[] 元数据"与"运行必需"两个概念在其它 lab 上继续耦合。

### 命令与退出码

| 步 | 命令 | 退出码 | 结果 |
| --- | --- | --- | --- |
| 编译器修复 | `src/recipes/recipe_compiler.cpp:474-475` union 循环删除（写范围"preflight 并入逻辑"内） | — | diff 见 commit |
| recipes 对象库 | `ninja -C .build/ci-full sicnu_recipes_model sicnu_recipes_compiler sicnu_recipes_registry` | 0 | OBJECT 库（无 `.a`，regen 直接链 `.o`） |
| regen 工具编译 | `g++ -std=c++20 $(pkg-config --cflags jsoncpp) -I src scripts/dev/regen_scientific_recipes.cpp -o /tmp/regen_scientific_recipes <3 组 .o> -ljsoncpp` | 0 | 按 `scripts/dev/regen_scientific_recipes.cpp:16-18` 头注配方 |
| 修复后 `--check`（基线漂移证据） | `/tmp/regen_scientific_recipes . --check` | **1** | `DRIFT lab.lab14_cartographic_mapping.json (committed 13684 bytes vs fresh 13606 bytes)`；`checked 15 artifact(s): 1 drifted`——15 个 artifacts 中恰 1 个漂移 = 交集语义对其它 14 个逐字节不变 |
| 再生成 | `/tmp/regen_scientific_recipes .` | **0** | `regenerated lab.lab14_cartographic_mapping.json (13606 bytes)`；`done: 1 regenerated, 14 unchanged` |
| diff 范围 | `git diff --name-only origin/master -- data/agent/scientific_recipes` | — | 仅 `data/agent/scientific_recipes/lab.lab14_cartographic_mapping.json`（gate 4 ✓） |
| 内容断言 | python 核对 | — | `preflight.required_operators = ['rs:temporal_composite']` == executable operator stages `['rs:temporal_composite']` → MATCH（= #2480 `0deafe2b82` 的手工对齐逐字恢复） |
| 复检 byte-drift | `/tmp/regen_scientific_recipes . --check` | **0** | `checked 15 artifact(s): 0 drifted` |

### 连带面核查

- `recipe_validator.cpp:330-333`：对 `required_operators` 只断言 isArray，无子集约束 → 修复不破坏 validator。
- `tests/test_teaching_foundation_e2e.cpp`：grep `required_operators|preflight` → 0 命中 → 无连带。
- `tests/test_recipe_equivalence.cpp` 的 5 个 exemplars（lab01/02/05/07/11_obia）均无 requiredOperatorIds → 输出不变（`--check` 0 drifted 已证）。
- 二进制门禁：见「R6/R7/R8 验证组 ctest 终局记录」（w6b 23/23、drift-free 1/1、teaching 4/4 全绿）。

## R5 — 门禁与嵌入 lane（含基线漂移清偿）

### item-7 复现升级：门禁在 pristine 基线 **221 条**违例（#2994/#3000 基线漂移）

- 复现方法：`git stash`（全部 track 改动）→ 运行 ci-full 门禁二进制（只读树文本）→ exit **42**、`neither embedded nor linked` 计 **221**；`git stash pop` 恢复。证明与 track 改动无关。
- 违例构成：rule 3（tests/components 两条未注册）、rule 10（sicnu_range_cache_disk_pid_guard 缺 jsoncpp）、rule 11 ×217（#3000 库拆分后 provider 搬迁：sicnu_workflow/_obj、sicnu_agent_ui、rs_operators_framework/preprocess 等）、rule 12（test_analysis_swarm_w1_07 缺 QJsonArray/QJsonDocument 直含）。
- 结论：#2994/#3000（GOAL 撰写后合入）让"读 CMake 文本"门禁在 master 上大面积变红（这类门禁不在常规定向验证路径，#2883 自述 R3–R9 从未构建运行过它们）。

### 门禁缺陷修复（全部在 tests/test_build_wiring_drift.cpp）

| 缺陷 | 根因 | 修复 | 红→绿证据 |
| --- | --- | --- | --- |
| flaw B 本体：helper 调用点关键字/位置参数从不绑定 | `cmake_parse_arguments(PARSE_ARGV <n> <prefix> …)` 的切片 `erase(begin, begin+3)` 把 **prefix 也吃掉**（应删 2）→ 唯一使用 PARSE_ARGV 形式的 `sicnu_add_dialog_test`（tests/CMakeLists.txt:552）prefix='' → `${ARG_*}` 全不可解析 | 删 2（两处同型：目标创建扫描 + link-only 扫描） | 运行时探针 `[cma] … asize=3 a0='NO_DEFAULT_MAIN' RAWARGS='PARSE_ARGV 1 ARG …'` → 修复后 `asize=4 a0='ARG'` |
| 位置参数落点 | parse_call_args 把多余位置 token 记为 `__positional`，但 helper 体的 `${ARG_UNPARSED_ARGUMENTS}` 从未映射到它 | bind_helper_call 开头 `bound["UNPARSED_ARGUMENTS"] = bound["__positional"]` 别名 | 人造违规 SECTION "rule 11 binds helper call-site positional args" 红→绿 |
| `${_srcs}` 源列表不完整 | helper 体 `add_executable(${NAME} ${_srcs})`，而 `${_srcs}` 由 `set()` + `list(APPEND …)` 组成；模型只折叠 `set()`（且跳过 `$` token），`list(APPEND)` 从不折叠 | body 事实扫描增加 `list(APPEND)` 折叠 + expand 的 body_set_vars 分支加一层 `${VAR}` 间接解引用 | 探针 `body_args=${_srcs}`（只此一个 token）；TEMP 探针 test_embed sources 无 a.cpp（0）→ 修复后真实模型把 sicnu_algorithm_dialog.cpp 绑入 test_m2_batch_b_dialogs（TEMP CHECK 绿） |
| rule 11 flaw A：TU 自身覆写被记为使用 | `mentions_identifier` 命中 `SicnuAlgorithmDialog::closeEvent`（TU 自身定义）即判 used | 新增 `tu::has_non_definition_mention`：限定 `X::ident(` 且参数表平衡后接 `{` 的定义点不计为使用；真实调用（限定或非限定）仍计 | 人造违规 SECTION "rule 11 does not count the TU's own override …; real calls still kill" 红→绿（3 断言：仅定义绿 / 非限定调用红 / 限定调用红） |
| rule 13 不识显式 moc | 模型无 qt6_wrap_cpp 概念 | RepoModel.explicit_moc_targets + 解释器 case（TARGET 字面名）+ rule 13 skip/provider 双侧认可 | 人造违规 SECTION "rule 13 accepts explicit qt6_wrap_cpp …; still kills without it" 红→绿（wrap 绿 / provider 绿 / 全无红） |
| `$<TARGET_OBJECTS:x>` 不建模 | #3000 父库（sicnu_workflow 等）源列表是生成器表达式 → 模型 sources 空 → 闭包断链 → 217 条误报 | 目标创建扫描识别该 token，把 x 记入父目标 links（承载边） | 修复后 rule 11 违例 217 → 15 |
| rule 3 注册面 | #3000 的 tests/components/CMakeLists.txt（根 CMakeLists:1057 add_subdirectory）注册的两条测试被 rule 3 判未注册 | rule 3 接受 `tests/<sub>/CMakeLists.txt`（rule 1 已保证该脚本可达，孤儿目录仍红） | "build wiring drift gate"（line 198）红→绿 |

- 中途事故与修复：bind 别名首版把 `bound.find()` 的迭代器与 **bindings.end()** 比较（不同容器，UB）→ SIGSEGV（gdb/addr2line 定位到 `_M_construct` 收到悬垂 `"Qt6::Widgets"`）→ 改为 `bound.end()`。全程在案。
- 红→绿记录（gate 3 要求）：命令均为 `QT_QPA_PLATFORM=offscreen ./.build/linux-dev/tests/test_build_wiring_drift`（二进制全量 12 用例）。run1（旧规则 + 新增 3 个人造 SECTION）→ **exit 42**，3 SECTION 红（日志行 3689/3726/3746：`rule 11 does not count the TU's own override` / `rule 11 binds helper call-site positional args` / `rule 13 accepts explicit qt6_wrap_cpp`）；逐项修复后 run6/run8 → mutation SECTION 全绿；**终局 exit 0，`All tests passed (96 assertions in 12 test cases)`**（审查 #3 F-07 回补 Rule 3 负测试后：mutation 单跑 84 断言、全量 96 断言）。
- 修复后剩余 3 个真实树契约案（纯 #3000 漂移）：
  1. rule 10（platform link guard）：`sicnu_range_cache_disk_pid_guard` 缺 jsoncpp → `target_link_libraries(sicnu_range_cache_disk_pid_guard PRIVATE Sicnu::Geospatial jsoncpp)`（tests/CMakeLists.txt，附 D-037 注释）；
  2. rule 11（embed companion）：#3000 把 `rs_operators_*` provider 搬进 OBJECT 库后消费者断链 → 由 `$<TARGET_OBJECTS:>` 承载边建模修复（见上表）+ 6 个嵌入 lane 目标改链 `test_fixture_python_host`；
  3. rule 12（test TU includes）：`tests/test_analysis_swarm_w1_07.cpp` 缺 `QJsonArray`/`QJsonDocument` 直含 → 补 include。

### 嵌入 lane（R5 主体）

- `test_fixture_python_host`（`if(SICNU_EMBED_PYTHON)` 内，6 源：qgis_python/sicnu_python_api/sicnu_python_runner/sicnu_app_interface/plugin_host/rs_pipeline_runner + 4 逐头 moc：qgis_python.h/sicnu_python_api.h/sicnu_app_interface.h/plugin_host.h；AUTOMOC ON；PUBLIC 链 = 6 个消费者链接面并集；`SICNU_EMBED_PYTHON=1` PUBLIC 定义随夹具）。
- 6 个嵌入 lane 目标改链接（engine/plugin_manager/plugin_host/python_plugin_host/processing_provider/script_editor 各删直编源、补夹具链接；active_view_host.cpp 三处删源由 test_fixture_app_shell（其源表含该 TU）/Sicnu::qgis_display 供符号——master 基线即如此）。
- test_pipeline_runner / test_workflow_resume_provenance 的 `if(SICNU_EMBED_PYTHON)` 块：target_sources 删除、改链夹具（保留其 SICNU_EMBED_PYTHON=1 定义与包含目录）。
- debt 解析器实测：命中 8 → **2**（sicnu_algorithm_dialog.cpp=2、rs_pipeline_runner.cpp=2——两者均有书面豁免）；84 源 / 86 次。
- allowlist：`.planning/foundation-residual-red-zero-202612/allowlist.json`（2 条，各含 source/reason/recheck）；`--allowlist` → exit **0**；无参 → exit **1**；PARTIAL（1/8 临时文件）→ 1 + 7 条 UNREGISTERED；stale/schema/坏 JSON → 1/2/2；`--json` 恒 0。

### 嵌入 lane 链接验证（ci-full，3988 步全图）

- 首轮 `cmake --build --preset ci-full --target <6 目标>` → 到 **[3977/3987]** 失败，唯一真失败 TU = `tests/test_python_plugin_host.cpp`：`:460 INFO( "leaked /dev/shm entries: " << ownShm << ", " << ownSem )` → `no match for 'operator<<' (std::ostream, const QString)`（随后 cc1plus 段错误为级联）。该行在 master 原样存在（`cbf57f61fd` 引入），本 track 零触碰该文件 → **嵌入 lane 从未在本机构建过而暴露的基线红**（与 `qgis_python.cpp:827` 同性质）。
- 修复：改用同文件既有惯例 `.toStdString()`（`:48/:204` 先例）；扫 6 个嵌入 TU 无其它 `QString` 直流入 INFO 的命中。
- 其余 5 个目标 + 夹具 `test_fixture_python_host` 的 3977 步全部编译链接通过（含 `qgis_python.cpp` 在真实 ci-full 编译面的编译——探针之外的第二重证据）。
- 重建：`cmake --build --preset ci-full --target test_python_engine test_python_plugin_manager test_plugin_host test_python_plugin_host test_python_processing_provider test_python_script_editor` → **EMBED2_EXIT=0**（11 步：1 TU 重编 + 6 个 `Linking CXX executable`：test_python_engine / test_python_plugin_manager / test_plugin_host / test_python_processing_provider / test_python_script_editor / test_python_plugin_host）。夹具 `test_fixture_python_host` 作为 6 个链接面的 PUBLIC 依赖随之归档并链接（静态归档随消费者拉入）——**嵌入 lane 6 目标全部链接通过**。
- 审查修复后终验（`tests/CMakeLists.txt` 变更 → ci-full re-run cmake）：同一命令 + `test_pipeline_runner test_workflow_resume_provenance` → **EMBED_FINAL_EXIT=0**（27 步，8 个目标全部 `Linking CXX executable`，0 条 multiple definition）。
- 结论：`test_fixture_python_host` 链接接口完整（无符号缺失）；`qgis_python.cpp` 在 ci-full 真实编译面下编译通过（探针之外的第二重证据）；F-06 两目标在 ci-full 实测链接通过。

### 审查 #3 回补：全覆盖复验（子集正则纠正）

| 目标 | 全覆盖命令 | 结果 | 说明 |
| --- | --- | --- | --- |
| test_batch_processing_dialog | `ctest -R '^Batch (dialog\|run\|algorithm\|RS) '` | **7/7 passed** | 含 #2996 所记两个 `[layout]` 用例（`Batch algorithm changes keep large Boolean captions…`、`Batch RS enum rebuilds tolerate long option captions…`）→ item-2 `closed-as-passing` 成立 |
| test_obia_main_window | `./tests/test_obia_main_window`（二进制全量） | **14/14，120 断言，exit 0** | 含 `ObiaAdapter:*` 1 例 + `OBIA/MapTools:*` 2 例 |
| test_mission_runtime_parity | `./tests/test_mission_runtime_parity`（二进制全量） | **6/6，123 断言，exit 0** | 含 `shell hunks reference only declared ContextRules predicates`、`the harness stubs match the real object identity source` |
| test_m2_dialog_stress | `ctest -R '^M2 '` | **4/5，exit 8** → **实红**（修复前） | `M2 Batch B Dialogs Structure and Reset Verification` `:550 REQUIRE( dlg.minimumWidth() >= 500 )` → `0 >= 500`（1053/1054 断言）。归因与修复见 D-010 |
| test_m2_dialog_stress（修复后） | 同命令 `ctest -R '^M2 '`（产品修复 `SicnuUi::polishDialog(this,560)` 入库后全图重建） | **5/5 passed，exit 0**（`M2 Batch B … Passed 0.46 sec`；1054/1054 断言） | 审查 #2 P0 F-01 闭环 |

## R9 — FAST_SUITE（收尾全量，仅此一节）

- **attempt-1（2026-12-28，infra-refused，未成为有效运行）**：与 ci-full 嵌入 lane 构建（-j2）并发时启动，`run_fast_suite.py` 在 `discover()` 的 `ctest -N` 枚举期退出 **2**（`SicnuCatchAddTests.cmake:132 _catch_discover_tests_impl` 发现子进程失败，点名 `test_r29_t02_virtual_warp` 与 `test_radiometric_calibration` 占位）。两二进制事后单跑 `--list-tests` 均 rc=0；本机无 OOM 记录；与 R5 两起 ld 信号 11 同类（双构建并发资源尖峰）。**未产生任何 chunk/结果 → 不计为套件运行**；处置 = 等嵌入 lane 完成后独占重跑。
- **attempt-2（2026-12-28，独占资源，有效运行）**：`QT_QPA_PLATFORM=offscreen python3 scripts/dev/run_fast_suite.py` → **exit 1**；`TOTAL: 13120 passed / 9 failed / 40 skipped / 0 not run (0 chunk(s) killed, 5342.6 s)`；66 块（65 × 200 + 169 = 13169 条）；分类器 `{"product-baseline": 9}`（= 需人眼归因）。逐块日志 `.build/linux-dev/build-logs/fast-suite/chunk-NN.log` + `.meta.json`。

**9 条未通过的归因**：

| # | chunk | 用例 | 归因 | 本 track 关系 | 处置 |
| --- | --- | --- | --- | --- | --- |
| 1 | 29 | `M2 Batch B Dialogs Structure and Reset Verification` | **item-1**（`ProductImportDialog minimumWidth 0`，D-010）——套件跑的是修复前二进制 | 本 track 目标 | 产品修复已写；套件后重建复验 + `--chunks 29` 重跑（见下） |
| 2 | 37 | `wiring oracle rules kill injected faults (mutation)` | 审查 #2 F-02 修复**中间态**（新 SECTION 已加、`expand()` 修复一度回退做红证明时恰被套件跑到） | 本 track（瞬态） | 修复完成后二进制全量 103 断言/12 用例 exit 0；`--chunks 37` 重跑 |
| 3 | 59 | `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens` | 源钉住测试：`src/agent/llm_settings_dialog.cpp` 缺 `statusOk( SicnuUi::Tokens::themeIsDark`（`:987`） | 被钉文件零触碰；`src/agent/**` 属 #3002 写范围 | master 既有漂移（非清单项） |
| 4 | 61 | `test_mixed_swarm_w4_34::expression line edits validate for real…` | 源钉住：needle `parserError() const { return true; }` 缺失（`:34`） | 被钉文件零触碰 | master 既有漂移 |
| 5 | 64 | `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels` | 唯一违规名 = `test_local_gate_semantics`（master 的 local-gate 自测 add_test 缺 `LABELS SLOW`） | 该 add_test 行本 track 零触碰（diff 仅 obia/network_probe 两处注释/链接） | master 既有漂移 |
| 6 | 65 | `test_xui02_theme_scaling_bypass` | 棘轮基线：`rs_georef_flowchart_widget.cpp: stylesheet_font shrank 5 -> 2 — debt repaid! update tools/X-UI-02/baseline.json` | 被钉文件零触碰 | master 既有漂移（债务减少型） |
| 7 | 65 | `test_local_gate_semantics` | `pass path exits 0 → got exit=1`（local-gate 自测的 pass-path 夹具） | `scripts/local-gate.sh` 零触碰 | master 既有漂移 |
| 8 | 65 | `module_registry` | 模块登记表：`library target 'rs_analysis_classification' (src/analysis/classification/CMakeLists.txt) is not in any module` 等 ≥10 条（`rs_analysis_*`/`rs_classify_*`/`rs_georef_*`/`rs_data_*`）——#3000 库拆分新目标未登记 | 被检文件零触碰（`src/analysis/**`、`src/app/classification/**` 等） | master 既有漂移 |
| 9 | 65 | `ci_gate_scripts` | `test_model_lifecycle_without_locked_node_modules_is_not_executed` 期望 `model-runtime-lifecycle: not-executed`，实际 `PASS (included per GOAL 05 WP C)`——脚本已演进、测试期望过时 | `scripts/local-gate.sh` 零触碰 | master 既有漂移 |

- **修复后块级重跑（脚本 `--chunks` resume 语义，非第二次全量）**：`QT_QPA_PLATFORM=offscreen python3 scripts/dev/run_fast_suite.py --chunks 29,37` → `[chunk 29] passed=200 failed=0`（58.69 s；含 `M2 Batch B` 转绿）、`[chunk 37] passed=200 failed=0`（558.71 s；含 `wiring oracle rules kill injected faults (mutation)` 转绿）。聚合终态（`--aggregate-only` 口径）：**13122 passed / 7 failed / 40 skipped / 0 not run**——剩余 7 条 = 上表 #3–#9，全部 master 既有漂移。
- 依据：`git diff origin/master --name-only` ∪ `git diff --name-only` 对上述被钉文件（`src/agent/llm_settings_dialog.cpp`、`src/app/georeferencer/rs_georef_flowchart_widget.cpp`、`scripts/local-gate.sh` 等）**零命中**；唯一交集 `tests/CMakeLists.txt` 的 w6b_55 违规项不是本 track 新增行。
- 结论：9 条中 2 条属本 track 且已修复（#1 item-1、#2 瞬态），7 条为 GOAL 封闭清单外的 master 既有漂移 → 记入 PR_BODY「未通过」表（类别 + 复现命令 + 理由），并追加 OUT_OF_SCOPE O-8。

## R6/R7/R8 — 验证组 ctest 终局记录（全部真实注册名匹配，0 空匹配）

| 组 | 命令（`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<pat>' -j1 --output-on-failure`） | 结果 |
| --- | --- | --- |
| lab14 门禁 | `-R 'test_buildci_swarm_w6b_01'` | **exit 0，23/23 passed**（含 `scientific-recipe preflight operators match executable stages`） |
| 配方漂移 | `-R 'Committed artifacts are drift-free'` | **exit 0，1/1 passed** |
| 教学链 E2E | `-R 'teaching_foundation_e2e'` | **exit 0，4/4 passed** |
| 布线门禁 | `-R 'build wiring drift'` | **exit 0，11/11 passed**（单节 ~90 s，全树文本解析） |
| gdal_errors ×2 | 二进制全量 `./tests/test_gdal_errors`（**8 用例**；此前 `-R 'GdalErrorHandler'` 6/8 为子集） | **两遍各 8/8，15 断言，exit 0**（R7 双跑要求） |
| network_probe | 二进制全量 `./tests/test_network_probe`（**12 用例**；此前 `-R 'QgisNetworkProbe\|GetCapabilities over loopback'` 9/12 为子集） | **12/12，40 断言，exit 0**；含 `the production blocking fetcher fetches GetCapabilities over loopback`（实抓 loopback 假 WMS-CAPS，仅 127.0.0.1）与 3 个 `probe …(#2842)` 用例 |
| mission parity | 四用例名联合正则 | **exit 0，4/4 passed**（含 `the mission family is wired into every surface`） |
| m2/batch/obia | `'M2 Dialogs'` / `'Batch (dialog\|run)'` / `'ObiaMainWindow'` | **3/3、5/5、11/11 passed** |

日志：`/tmp/rsz-ct2-*.log`。结论：GOAL gate 1/3/4 的本地断言全绿。

## R7 — 两条 P2（execution_id.h 与 test_gdal_errors.cpp）

### item-12：`src/processing/framework/execution_id.h`（GOAL 写 `src/execution/`，实际路径见 §6.c）

- 头文件核查：`#include <QString>`（line 4）——`QString` 深度使用于接口（`fromWire(const QString&)`、`toWire() -> QString`、QChar/QLatin1String）。GOAL 给定的两条修复路径均不适用：**"移除对 <QString> 的依赖"= 接口变更**（wire 格式语义 + `src/processing/**` 接口属 01 区），**"自带包含路径"= 头文件不可行**（包含路径无法驻留头文件）。
- P2 的实际危害（消费者缺 Qt 包含面）核查为**已被结构性解决**：
  1. `src/processing/CMakeLists.txt:332` `target_link_libraries(sicnu_processing PUBLIC Qt6::Core …)`——经生产库的规范消费路径自动携带 Qt6::Core 包含面；
  2. `test_execution_id`（sicnu_add_test → 链 Qt6::Core）；
  3. `test_fixture_outputs_framework`（tests/CMakeLists.txt:2313-2322 显式链 Qt6::Core，附注释明言正是为了 `execution_id.h`——#2996 自己的接缝方案已落地）。
- 处置：**closed-as-passing**（两次核查通过：消费者编译面核查 + 头接口依赖核查；无残留可修项）。依据同记 DECISIONS。

### item-13：`tests/test_gdal_errors.cpp`

- master 现状：路径全部来自 `QTemporaryDir`（line 35/62 两处 static）——`QDir::current()` 已不存在（#2996 之后被上游修复）。
- 本 track 收尾：删除残留的未使用 `#include <QDir>`（line 8，rule 12 类表不含 QDir、无门禁影响）。
- 验证：二进制全量 `./tests/test_gdal_errors` 两遍 → **两遍各 8/8，15 断言，exit 0**（见 R6/R7/R8 终局表）。

## OUT_OF_SCOPE

（#3003 所述的 master 红与 #2994/#3000 门禁漂移按 D-006 处理，见 R5 节；以下为核查中发现、不在 GOAL 封闭清单内的残余——Autonomy default 6）

| # | 项 | 归属 / 原因 | 建议 |
| --- | --- | --- | --- |
| O-1 | `docs/adr/0219-benchmark-label-vocabulary.md` 不存在（R6 benchmark 词表 ADR 未落，`master-residuals.md` 接手清单第 1 条） | GOAL 约束「不新增 ADR」 | 由 ADR 属主 track 补（引用 D-010 / D-030 与 `test_experiment_benchmark_r4.cpp:222`） |
| O-2 | ADR `0213` 撞号仍在（`0213-run-history-record.md` 与 `0213-session-resilience.md` 并存；AGENTS.md 声称 every number is unique） | 不在 GOAL 清单；改 ADR 编号属 ADR 台账维护 | 按 AGENTS.md 流程补登记映射 |
| O-3 | `test_plugin_lifecycle_unload_order_r4.cpp` / `test_exprs_plugin_loader.cpp` 的 `RSOperator` 不完全类型（#2994/#3000 库拆分后） | 已在本 track 修复（tests/** 在写范围内，提交 `6ec6b3bd55`）——列出以说明其不属于 11 项清单 | 已清偿 |
| O-4 | `src/plugins/host/*` 3 文件 + `tests/test_plugin_host_process.cpp` 同型缺 include（master 红第二层） | #3003 写范围 → 本 track 零提交，本地解锁 | 随 #3003 合入根治 |
| O-5 | ~~`test_build_debt.py` 豁免按 `source` 键匹配，已登记源新增编译目标不会触发告警（审查 #3 F-22）~~ | 已清偿：`max_targets` 字段落地（审查 #2 F-05） | 已清偿 |
| O-6 | `LabDocument::requiredOperatorIds`（`lab_document.h:114`）在编译器侧裁决后写而不读（审查 #2 F-07） | 删除字段属产品接口变更（`src/recipes` 写范围边缘、D-011 已声明字段语义） | 后续 track 评估删除或显式标注 teaching metadata |
| O-8 | **fast-suite 7 条 master 既有漂移**（EVIDENCE FAST_SUITE 表 #3–#9：w4_21 design-token 钉、w4_34 parserError 钉、w6b_55 的 `test_local_gate_semantics` 缺 SLOW 标签、xui02 棘轮基线债务减少、`test_local_gate_semantics` pass-path、`module_registry` 新库目标未登记、`ci_gate_scripts` 期望过时） | 不在 GOAL 11 项封闭清单；被钉/被检文件本 track 零触碰；多数落在 #3002/#3000 写范围（`src/agent/**`、库拆分登记） | 记入 PR_BODY「未通过」表；由对应 track 清偿 |
| O-7 | `qgis_python.cpp` 非 UTF-8 cookie 拒绝路径（`state.invalidChars > 0`）无单元测试（审查 #2 F-15；嵌入 lane 在 linux-dev 为 OFF） | 新增嵌入 lane 测试超出 GOAL「替换 + 编译探针验证」范围 | 建议随嵌入 lane 测试建设补 Shift-JIS/GBK 非法字节用例 |



（暂无）



（暂无）

### git status --porcelain（runbook 步 3，各轮提交后）

- 提交 `31d6fcc820` 后：` M src/gui/CMakeLists.txt` / ` M src/plugins/host/plugin_host_process_runtime.cpp` / ` M src/plugins/host/plugin_host_proxies.cpp` / ` M src/plugins/host/plugin_host_worker_main.cpp` / ` M tests/test_plugin_host_process.cpp`（= 且仅 = #3003 写范围内的 5 个本地解锁文件；每次提交后 `git show --stat HEAD | grep -cE "gui/CMakeLists|plugins/host|test_plugin_host_process"` → 0）。
- fetch/rebase（Phase 7 实测）：`git fetch origin --prune` → `origin/master` = `12906c22f3`（**未前移**，`git rev-list --count 12906c22f..origin/master` = 0）；`git rebase --autostash origin/master` → `当前分支 … 是最新的`（no-op；autostash 自动储藏并恢复 #3003 的 5 个本地解锁文件，`git status` 复核 5 文件仍在、未入库）。开放 PR 重叠核查（14 个开放 PR × 本 track 26 文件）：`.gitignore` ×6（EOF 追加白名单，预案 both-hunks）、`tests/CMakeLists.txt` ×3（#3012 @:26336、#3014 @:10720——与本 track 最近 hunk :10783 相距 63 行，超出三方合并上下文；#3013 未查 hunk 位置）、`sicnu_zh_CN.ts` ×1（#3013，lupdate 产物）、`master-residuals.md` ×1（#3009，追加节）。无同 hunk 冲突；后 rebase 者按 D-002 预案处置。
- 存在性断言 rebase 后复跑：两条均空输出。提交区间终态断言：#3003 五文件 0 / `pi/**` 0 / `.github/**` 0 / `vcpkg.json` 0；提交数 10。

## Phase 5 — 存在性断言 + local-gate（gate 8 / runbook 步 5–6）

- **存在性断言**（`docs/agents/goal-template.md` 两条命令，GOAL.md 为本 track GOAL）：
  - 断言 1（`.agents/skills/*/SKILL.md` 引用）→ **空输出**（通过）。
  - 断言 2（`docs/agents/*.md` / `review/*` / `.planning/*/[A-Z_]*.md` 引用）→ **空输出**（通过）。
- **`bash scripts/local-gate.sh --fast` 首轮** → **exit 1**：configure/build/ctest/node/words/github 6 步 PASS，**translations FAIL**（`FRESHNESS GATE: FAIL (4 problem(s))`：`QgsAbstractContentCache` 2 条 + `QgsProjectStoredObjectManagerModel` 2 条新未翻译消息；另 WARN 20 条 stale）。归因：源文件 `src/core/qgsabstractcontentcache_p.h`、`src/core/project/qgsprojectstoredobjectmanagermodel.cpp` 本 track 零触碰、自 vendor（`6dd11772ce`）即存在，而 .ts 最近由前一 track `1c58a3250b` 更新 → **master 既有漂移**（同类先例：`58a8069639 i18n: translate the … message master gained mid-track`）。
- **处置**：`cmake --build --preset linux-dev --target sicnu_i18n_update` → LUPDATE_EXIT=0（+4 新消息 / −20 过时条目，`-no-obsolete` 语义与门禁 WARN 一致）；4 条 lupdate 自动匹配的中文译文核对后去 `type="unfinished"`（`%3 请求失败 [错误: %1 - url: %2]`、`%4 请求错误 [状态: %1 - 原因短语: %2]（针对 %3）`、`重命名布局`、`已存在名为“%1”的布局。`）；`python3 scripts/check_translation_freshness.py --repo-root .` → **exit 0**（`tracked 24715 = regenerated 24715`，`FRESHNESS GATE: PASS (unfinished=0<= 0, new messages=0)`）。
- **`bash scripts/local-gate.sh --fast` 重跑** → **exit 0**，7 步全 PASS（`[gate] exit=0 (0 all passed / 1 failures / 2 usage)` 为脚本自身的退出码文档行，非失败）。ctest 步选中的 run-record/history/theme-selector 族 PASS；node 套件 PASS；words（不可判定词）PASS；**github（`.github/**` 对 origin/master 零 diff）PASS**。
- `.github` 零 diff 独立复核：`git diff --name-only origin/master -- .github` → 无输出。

## Phase 7 — push + PR（runbook 步 7–8）

- `git push -u origin zcode/foundation-residual-red-zero-202612` → **PUSH_EXIT=0**（`* [new branch]`，无 hook/BLOCKED 字样，无需重试）。
- `gh pr create --repo WindWang2/exp-rs --base master --head zcode/foundation-residual-red-zero-202612 --title "test: 全量套件残余清零 —— 5 个基线红目标、3 条范围外 P1（嵌入 Python 构建线等）与 lab14 配方 preflight" --body-file .planning/…/PR_BODY.md` → **PRCREATE_EXIT=0** → **https://github.com/WindWang2/exp-rs/pull/3016**。未合并；未读取任何 PR 检查状态（No-CI 硬规则，PR 创建后亦未回头读）。
- 终态：11 个提交（`b5abf72570` GOAL 首提交 → `73128be24c`）；#3003 的 5 个本地解锁文件留在工作区未入库（`git status` 恒为该 5 文件）；若 #3003 先合入则 `git restore` 丢弃。

## 预算记录

| 阶段 | 时钟 | 说明 |
| --- | --- | --- |
| R0 | 23:40 起 | configure + 基线构建 + 审计读 |
