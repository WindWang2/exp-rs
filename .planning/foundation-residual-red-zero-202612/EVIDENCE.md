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



- `cmake --build --preset linux-dev --target test_m2_dialog_stress test_batch_processing_dialog test_edit_roi_semantics test_mission_runtime_parity test_obia_main_window test_buildci_swarm_w6b_01 test_build_wiring_drift test_gdal_errors test_network_probe` → 后台运行中（全量依赖图 4344 步，-j2 预设上限），BUILD_EXIT 待补。
- 资源监视：`/tmp/rsz-resmon3.log`（60 s 间隔）。实测 load 峰值 < 8（阈值 24，未触发降级）；mem 待补。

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

- 结论：5/5 基线红目标全部绿（2 个 closed-as-passing + 3 个修复后绿）；产品源零改动（edit_roi 归因产品正确、obia 为测试链接序）。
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
- 二进制门禁（`test_buildci_swarm_w6b_01` / `test_recipe_equivalence` / teaching_e2e / derived-freshness）待 linux-dev 构建完成后运行（本节待补 ctest 行）。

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
- 红→绿记录（gate 3 要求）：run1（旧规则 + 3 个人造 SECTION）exit 42、3 SECTION 红（run1 log 3689/3726/3746 行）；修复后 run6/run8 全部 mutation SECTION 绿。
- 修复后剩余 3 个真实树契约案（rule 10/11/12）= 纯 #3000 漂移，修复见下节。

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
- 重建结果：（见下）

## R9 — FAST_SUITE（收尾全量，仅此一节）

- **attempt-1（2026-12-28，infra-refused，未成为有效运行）**：与 ci-full 嵌入 lane 构建（-j2）并发时启动，`run_fast_suite.py` 在 `discover()` 的 `ctest -N` 枚举期退出 **2**（`SicnuCatchAddTests.cmake:132 _catch_discover_tests_impl` 发现子进程失败，点名 `test_r29_t02_virtual_warp` 与 `test_radiometric_calibration` 占位）。两二进制事后单跑 `--list-tests` 均 rc=0；本机无 OOM 记录；与 R5 两起 ld 信号 11 同类（双构建并发资源尖峰）。**未产生任何 chunk/结果 → 不计为套件运行**；处置 = 等嵌入 lane 完成后独占重跑。
- **attempt-2**：（待回填——嵌入 lane 完成后独占运行）

## R6/R7/R8 — 验证组 ctest 终局记录（全部真实注册名匹配，0 空匹配）

| 组 | 命令（`QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R '<pat>' -j1 --output-on-failure`） | 结果 |
| --- | --- | --- |
| lab14 门禁 | `-R 'test_buildci_swarm_w6b_01'` | **exit 0，23/23 passed**（含 `scientific-recipe preflight operators match executable stages`） |
| 配方漂移 | `-R 'Committed artifacts are drift-free'` | **exit 0，1/1 passed** |
| 教学链 E2E | `-R 'teaching_foundation_e2e'` | **exit 0，4/4 passed** |
| 布线门禁 | `-R 'build wiring drift'` | **exit 0，11/11 passed**（单节 ~90 s，全树文本解析） |
| gdal_errors ×2 | `-R 'GdalErrorHandler'`（两遍） | **exit 0，两遍各 6/6 passed**（R7 双跑要求） |
| network_probe | `-R 'QgisNetworkProbe\|GetCapabilities over loopback'` | **exit 0，9/9 passed**；`9/9 Test #750: the production blocking fetcher fetches GetCapabilities over loopback … Passed 0.63s`（新用例实抓 loopback 假 WMS-CAPS，仅 127.0.0.1） |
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
- 验证：`-R 'GdalErrorHandler'` 两遍 → **两遍各 6/6 passed**（见 R6/R7/R8 终局表）。

## OUT_OF_SCOPE



（暂无——#3003 所述的 master 红与 #2994/#3000 门禁漂移按 D-006 处理，见 R5 节）



（暂无）



（暂无）

## 预算记录

| 阶段 | 时钟 | 说明 |
| --- | --- | --- |
| R0 | 23:40 起 | configure + 基线构建 + 审计读 |
