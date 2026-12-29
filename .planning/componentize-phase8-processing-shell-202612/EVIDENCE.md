# EVIDENCE — componentize-phase8-processing-shell-202612

规则：每条能力声明 = 本地命令 + 退出码，或显式标 `not-executed`。不读取任何 CI 运行结果。

## P0 基线审计

- `git fetch origin --prune` → exit 0；`git rev-parse origin/master` → `12906c22f369301dbab64ea2630017aac7568027`；`git log --oneline 12906c22f..origin/master` → 空（0 新提交）。
- `gh auth status` → Logged in (WindWang2)，exit 0。
- `gh pr list --state open --limit 50 --json …` → #3003、#3002（GOAL 基线"open PRs 0"已过期）；文件级比对见 BASELINE.md §1 / DECISIONS D-01。仅读取标题/正文/文件清单，未读取任何 workflow/检查状态。
- 工作树：`git worktree add ../exp-rs-componentize-phase8-processing-shell-202612 -b zcode/componentize-phase8-processing-shell-202612 origin/master` → exit 0（18,191 文件检出，HEAD=12906c22f3）。
- 子域取证命令与结果 → BASELINE.md §5（providers→algorithms 96 处包含、algorithms→providers 0 处、sar/temporal/registration 被引用数 0/0/0）。
- `git check-ignore -v .planning/componentize-phase8-processing-shell-202612/GOAL.md` → exit 1（无输出，白名单生效）。
- 宿主事实：16 核 / 62GB；ccache 预热（总命中率 64.15%）；`ninja` 在宿主 shell 被别名 `-j16`（违禁）→ 本 track 一切构建经 `cmake --build`（其内部不经 shell 别名）。

## P0 CONFIGURE（full）

- 命令：`cd <worktree> && cmake --preset linux-dev`
- **exit 0**；`Generating done (53.3s)`；warning 计数 2（既有：`src/cli/CMakeLists.txt:140 target_link_libraries` author warning ×2）；`sicnu-module-graph.json` 已生成；`SicnuModules`/`SicnuDomains`/`SicnuFeatureFlags` STATUS 行被 Ninja 进度行覆盖未单独捕获（以产物存在为准）。

## P0-BUILD（full 基线完整构建）—— **失败（pre-existing master 红，零归因本 track）**

- 命令：`flock /tmp/exp-rs-phase8-build.lock cmake --build --preset linux-dev`（Ninja，preset 钉 -j2）
- 时窗：23:50 启动 → 00:56 停止，约 **66 分钟**，推进到 **`[3341/12131]`** 后链接失败。资源采样：`build_resources_baseline.log`（load 6.5–10.7，mem 9–11GB，远低于 -j1 降速阈值 RSS>70%/load>24）。
- 失败原文（关键行）：
  ```
  /usr/bin/ld: src/gui/CMakeFiles/qgis_gui.dir/qgsbrowserdockwidget_p.cpp.o: in function `QgsDockBrowserTreeView::qt_metacast(char const*)':
  .../src/gui/qgis_gui_autogen/include/moc_qgsbrowserdockwidget_p.cpp:408: multiple definition of `QgsDockBrowserTreeView::qt_metacast(char const*)';
  src/gui/CMakeFiles/rs_gui_layertree_browser.dir/rs_gui_layertree_browser_autogen/EWIEGA46WW/moc_qgsbrowserdockwidget_p.cpp:408: first defined here
  collect2: error: ld 返回 1
  ninja: build stopped: subcommand failed.
  ```
- 归因证据链：(a) ninja 在 23:50 一次性加载 build.ninja——彼时工作树与 origin/master 逐字一致（本 track 对 CMakeLists 的首笔编辑发生在 23:57 之后，未被本次构建读取）；(b) 失败点 `src/gui/CMakeLists.txt` **不在本 track 写入范围**；(c) 开放 PR #3003 标题"master 红热修 —— qgis_gui moc 多重定义（Phase 7 孤儿规则）…"与本失败逐字对应（零文件重叠，无法由本 track 修复：src/gui 与 src/**/*.cpp|h 均只读）。
- **判定：pre-existing-full-break（master 红）**。处置 → DECISIONS D-10：track 继续，完成全部不依赖 qgis_gui 链接的验收项；收尾用第二次完整构建复测（若 #3003 届时已合入则恢复完整绿）。
- 注：后台包装任务的 shell 退出码为 0（echo），真实构建退出码以 ninja 语义为准 = 1；本条以日志原文为准。

## 基线构建产物面（失败前的有效证据）

- configure exit 0（53.3s）、`sicnu-module-graph.json` 生成、66 分钟推进 3341/12131 步：qgis_core/qgis_gui 的 3300+ 编译步全绿（含 4 个测试目标与 `libsicnu_task_center.a` 归档成功），失败仅发生在 **qgis_gui 的 SHARED 链接**一步。

## P1 / WP A — 门禁脚本先行（TDD 红）

- 新文件：`scripts/dev/check_phase8_processing_shell.py`（零依赖 stdlib，体例照 check_phase6_heavy_domains.py；SPLIT_SPECS：processing 10 子目标/260 TU + shell 11 子目标/245 TU；PIC/隔离守卫/父库零直接源/父库禁 target_sources/覆盖/去重/存在性（含 `${CMAKE_SOURCE_DIR}` 外部路径）/SicnuDomains 13 域/modules.json 登记/`--build` Ninja 图）。
- **TDD 红证据**（未拆分基线上运行）：
  - 命令：`python3 scripts/dev/check_phase8_processing_shell.py` → **exit 1**
  - 输出摘要：`Phase 8 gate FAILED:`（21 个 missing OBJECT sub-target + 父库直接 .cpp 清单 + domains/modules/测试接线缺失）+ `Phase 8 gate summary: subtargets=21 tus=0 duplicates=0 missing=21`
- `tests/components/test_phase8_assembly.cpp` 新增（3 个用例：编译期 profile ↔ 装配宿主互证 / 无头装配+反序关闭 / 未知 profile 拒绝）；`tests/components/CMakeLists.txt` 尾部追加注册块（既有行未动）。
- Commit：`test(gate): phase8 WP A — check_phase8_processing_shell.py (red on unsplit baseline) + test_phase8_assembly smoke`；runbook 第 4 步 `git fetch origin && git rebase origin/master` → "分支是最新的"（origin 未动）。

## P2 / WP B — 拆分 sicnu_processing（完成）

- Reconfigure（吸收拆分）：`cmake --preset linux-dev` → **exit 0**（56.2s）；第二次（AUTOMOC OFF 修订后）→ **exit 0**（54.6s）。
- 构建：`flock /tmp/exp-rs-phase8-build.lock cmake --build --preset linux-dev --target domain_processing sicnu_operators` → **exit 0**；产物 `libsicnu_processing.so`（45,368,456 B，01:04 新链接，10 个 OBJECT 子目标聚合，--no-undefined 下零重复符号）+ `libsicnu_operators.so`（61,780,920 B，SHARED 消费者链接接口兼容实证）。
- 产物清点（逐子目标 .o 计数）：framework 31 / algorithms 75 / sar 23 / temporal 18 / registration 7 / gdal 7 / providers_gdal 28 / providers_otb 32 / providers_qgis 37 / providers_cli 2 = **260，与门禁规格精确一致**。
- 中间发现 RV-B1（moc 孤儿规则）：父库 AUTOMOC 扫描 `$<TARGET_OBJECTS:>` 源 → 重复 moc → 链接失败；实证两步（删残留复现 → 父库 AUTOMOC OFF 转绿）；门禁脚本已加对应守卫。详 REVIEW_LOG RV-B1。
- `sicnu_workflow_runtime`（无头消费者）本可作第二验证点，但其归档边 order-依赖 `libqgis_gui.so`（CMake target 级链接依赖）→ 被 pre-existing-full-break 挡住，**不作为 WP B 失败项记录**（非拆分引入；sicnu_operators 已覆盖"SHARED 消费者链接 sicnu_processing"兼容性）。
- `modules.py check`：exit 1（pre-existing 红），problem 集与基线 **逐项相同（delta=0）**；library_targets 190→200（+10 = 本 track 新 OBJECT 目标），link_edges 234→298（新图 64 条边全部已声明，无 undeclared）。
- 门禁中间态：`python3 scripts/dev/check_phase8_processing_shell.py` → exit 1，`subtargets=21 tus=260 duplicates=0 missing=11`（仅剩 shell 侧预期缺项）。
- Commit `bf9679ae30` + planning commit `100f891c98`；`git fetch origin && git rebase origin/master` → 最新（origin 未动）。

## P5 / WP C+E — 门禁复跑全景（gate 5）

| 脚本 | 基线 exit | 分支 exit | 判定 |
|---|---|---|---|
| `check_phase3_assembly.py` | 0 | 0 | PASS："74 TUs / 11 OBJECT / 0 duplicates / 0 GUI leaks" |
| `check_phase4_domains.py` | 0 | 0 | PASS："6 libraries, 22 OBJECT, 106 TUs, 0 duplicates" |
| `check_phase5_domains.py` | 0 | 0 | PASS："9 libraries, 28 subtargets, 86 tus, 0 duplicates" |
| `check_phase6_heavy_domains.py` | 0 | 0 | PASS："4 libs / 19 OBJECT / 301 TUs + 10 domain_* + bootstrap" |
| `check_phase7_display_cli.py` | 0 | 0 | PASS："8 rs_gui_* + 13 core/cli = 21 OBJECT, 11 domain_*"（13 域登记不触发其存在性断言） |
| `check_domain_targets.py` | 0 | 0 | PASS："sicnu_agent_core 226 TUs / 9 OBJECT / 9 domain_*" |
| `check_module_includes.py`（裸跑） | 0 | 0 | PASS（基线 probe worktree 实测） |
| `check_module_includes.py --build .build/linux-dev` | 未运行（基线无此形态） | 1 | **pre-existing 重复编译**：`platform/digest.cpp` 双目标——基线为 `['sicnu_processing','sicnu_platform']`（原父库即编入该文件），分支为 `['rs_processing_framework','sicnu_platform']`（同名重复、参与者改名，delta=0）。修复需动 platform 所有权，超写入范围 |
| `check_includes.py` | **1** | **1** | **pre-existing 红**：违规集与基线**逐项相同**（`src/agent/harness/tool_shortlist.cpp:6 includes spatial_tool.h (processing private)`；probe worktree diff 仅 coverage 计数行微移：cross 1698→1688、unmapped 488→490、unowned 122→127，纯归因口径变化，无新增违规） |
| `modules.py check` | 1（108） | 1（108，集合逐项相同） | pre-existing 红，delta=0；library_targets 190→211、link_edges 234→652 全部已声明 |

基线取证方式：临时 detached worktree（origin/master）内运行后 `git worktree remove`（非 --force）移除。

## P3 / WP C — 拆分主壳（完成，受 D-10 墙限定验证形态）

- Reconfigure（吸收主壳拆分 + domain_app_shell + modules.json app_shell 字段）：`cmake --preset linux-dev` → **exit 0**（60.6s），"SicnuDomains: registered 13 functional-domain aggregate targets"。
- 组件测试（gate 7 证据）：`cmake --build --preset linux-dev --target test_phase8_assembly test_shell_component_bootstrap` → **exit 0**；`QT_QPA_PLATFORM=offscreen ctest -R 'test_phase8_assembly|test_shell_component_bootstrap' -j1` → **2/2 Passed (100%)**。两测试闭包 `ninja -t inputs` qgis_gui 引用数 = 0（无头可达性实证）。
- 11 个 rs_app_shell_* OBJECT 的 TU 编译验证被 pre-existing-full-break 阻断：CMake 对所有带链接项目标施加 `cmake_object_order_depends_target_<t>` 排序（含 qgis_gui 的 .so 工件），旧图的 shell TU 同样排后（sicnu_geo_rs_shell 原本就链接 qgis_gui）→ 非拆分引入；`ninja -k 0` 亦无法越过 order-only 依赖（实测 3 FAILED / 0 shell .o）。文本层验证由门禁承担。
- 中间修复：`test_phase8_assembly` 注册块的 `${SICNU_FEATURE_FLAGS_GENERATED_DIR}` 在 tests/components 作用域为空（变量仅在 src/plugins 目录作用域存在）→ 改用 `${CMAKE_BINARY_DIR}/generated` 并注释根因。
- 门禁（WP C 落位后）：`check_phase8_processing_shell.py` 裸跑与 `--build .build/linux-dev` 均 **exit 0**："2 parents / 21 OBJECT sub-targets / tus=505 duplicates=0 missing=0 + 13 domain_* targets + test_phase8_assembly + Ninja graph"。
- Completion gate 断言数字：`git grep -c -E 'add_library\(rs_processing_[a-z_]+ OBJECT' -- src/processing/CMakeLists.txt` → **10**（≥4 ✓）；`git grep -c -E 'add_library\(rs_app_shell_[a-z_]+ OBJECT' -- src/app/CMakeLists.txt` → **11**（≥5 ✓）；shell 父库主块直接 .cpp **240 → 0**（gate 3 "较基线下降" ✓，降幅 240）。
- Commit：WP C `refactor(build): phase8 WP C — …`（4 files, +374/−172）。

## P5 / WP E — 文档

- `scripts/dev/README.md`：工具表追加 `check_phase8_processing_shell.py` 一行（GOAL"补一行"；与 #3002 的追加式重叠约定见 D-01）。
- `docs/architecture/module-map.md`：`python3 scripts/dev/modules.py graph --format markdown > docs/architecture/module-map.md` 再生成（diff 仅 processing/app_shell 两行模块表更新，新 targets 全部入表）。
- `docs/repo-layout.md`：Modules 节追加 Phase 8 拆分说明三句。

## P4 / WP D — 裁剪配置本机验证

### headless_science（display OFF；声称域 = foundation / raster_base / vector_base / preprocess / classification / spatial_analysis / extensions + 无头切片）

- Configure（独立构建目录，replicate linux-dev 缓存变量 + profile，见 D-04）：
  ```
  cmake -S <worktree> -B /var/tmp/exp-rs-phase8-cropped-headless_science -G Ninja \
    -DCMAKE_BUILD_TYPE=Debug -DCMAKE_C_FLAGS_DEBUG=-g1 -DCMAKE_CXX_FLAGS_DEBUG=-g1 \
    -DENABLE_TESTS=ON -DENABLE_LOCAL_BUILD_SHORTCUTS=ON \
    -DCMAKE_EXPORT_COMPILE_COMMANDS=ON -DEXP_RS_DOMAIN_PROFILE=headless_science
  ```
  → **exit 0**（45.3s）。
- 构建声称的无头域切片：`flock /tmp/exp-rs-phase8-build.lock cmake --build <dir> --target domain_foundation domain_headless_all domain_processing -j2` → **exit 0**；**2097 步**；产物（构建后新增 .o/.a/.so）= **1987** 个；关键产物 `src/processing/libsicnu_processing.so`（拆分后的 SHARED 父库在裁剪配置下链接成功）+ `src/operators/libsicnu_operators.so`。
- Profile 产物横幅：`sicnu-feature-flags.json` → `"profile": "headless_science", "display": false`（其余 true）。
- domain_display 未构建（display OFF 属 profile 语义 + qgis_gui 既有红墙双因）——按 D-10 记录。

### raster_only（vector_base / classification / spatial_analysis / extensions OFF；display / raster_base / preprocess ON）

- Configure（独立构建目录；命令同上，`-DEXP_RS_DOMAIN_PROFILE=raster_only`，目录 `/var/tmp/exp-rs-phase8-cropped-raster_only`）→ **exit 0**（58.2s）。
- Profile 产物横幅：`sicnu-feature-flags.json` → `"profile": "raster_only"`，`vector_base=false, classification=false, spatial_analysis=false, extension=false`。
- 四个域目标合建：`cmake --build <dir> --target domain_foundation domain_raster_base domain_preprocess domain_processing -j2` → **exit 1**，停在 `[3310/3900]`，此前已产出 2651 个 .o/.a/.so。失败原文（唯一失败步）：
  ```
  FAILED: src/gui/libqgis_gui.so.1.0.0
  multiple definition of `QgsDockBrowserTreeView::qt_metacast(char const*)';
    .../rs_gui_layertree_browser.dir/rs_gui_layertree_browser_autogen/mocs_compilation.cpp.o: .../moc_qgsbrowserdockwidget_p.cpp:408: first defined here
  multiple definition of `QgsFeatureFilterWidget::qt_metacast(char const*)';   (rs_gui_attributetable_forms)
  multiple definition of `QgsBrowserPropertiesWrapLabel::staticMetaObject';   (rs_gui_layertree_browser)
  ninja: build stopped: subcommand failed.
  ```
  根因 = D-10 的既有红墙（Phase 7 的 qgis_gui 父库孤儿头路由，`src/gui`，本 track 未触碰）。拉入路径：`domain_preprocess` 成员 `rs_georef_core` / `rs_georef_canvas_tools` / `rs_georef_ui` / `qgis_app_georef` 的 target 级排序依赖 `libqgis_gui.so`（`ninja -t inputs` 各含 2 处引用）。
- 拆分取证（把可建与被挡部分分开）：
  - `--target domain_foundation domain_raster_base domain_processing` → **exit 0**；10 个 `rs_processing_*` 的 .o 计数 31/75/23/18/7/7/28/32/37/2 = **260**（与 full 配置逐一相同）；`libsicnu_processing.so` 45,402,200 B、`libsicnu_operators.so` 61,806,648 B 均在裁剪配置下链接成功。
  - `domain_preprocess` 的无 gui 成员 `--target rs_analysis_georef rs_operators_preprocess rs_operators_sar sicnu_spectral_analysis` → **exit 0**。
  - `domain_preprocess` 的 4 个 GUI 成员与 `domain_display`（raster_only 声称 `display=true`）被既有红墙阻断 → 标 **`pre-existing-cropped-break`（根因 = D-10 `pre-existing-full-break`）**，不归因本 track 拆分。
- 结论：raster_only 配置下，本 track 新增的 `domain_processing` 及其 260 个 TU 全部构建通过；该 profile 声称的域中，凡不依赖 `qgis_gui` 的切片全部 exit 0；依赖 `qgis_gui` 的切片因 master 既有红墙不可建（与 full 配置同墙）。

### HEAD 重验（`a4c523573d`，D-17 之后；本节为最终提交上的权威数字）

D-17 改动了 processing 子目标的编译标志（`sicnu_processing_EXPORTS`、OpenCV SYSTEM include），故在最终提交上重跑两个裁剪配置（命令同上；脚本 `/tmp/p8_cropped_reverify.sh`，bash，串行 -j2，结束即删临时目录）。首次重跑尝试因 zsh 未对未加引号变量分词而把三个目标当成一个（`ninja: unknown target`，非构建失败），改用 bash 后重跑：

| Profile | Configure exit | 目标 | Build exit | 步数 | 产物 | `libsicnu_processing.so` | `rs_processing_*` .o |
|---|---:|---|---:|---|---:|---:|---|
| `headless_science` | 0 | `domain_foundation domain_headless_all domain_processing` | **0** | `[2097/2097]` | 1987 | 45,402,304 B | 31/75/23/18/7/7/28/32/37/2 = 260 |
| `raster_only` | 0 | `domain_foundation domain_raster_base domain_processing` | **0** | `[1988/1988]` | 1903 | 45,402,200 B | 31/75/23/18/7/7/28/32/37/2 = 260 |

`raster_only` 的 `domain_preprocess` 无 gui 成员（`rs_analysis_georef`、`rs_operators_preprocess`、`rs_operators_sar`、`sicnu_spectral_analysis`）的 exit 0 证据取自 D-17 之前的提交；D-17 未改动这些目标的 TU 及其编译标志（只改了 `rs_processing_*` / `rs_app_shell_*`），且 `domain_processing` 已在两个 profile 下于 HEAD 重验通过。

### 裁剪相关 ctest 面（gate 4 的 ctest 子句）

- `QT_QPA_PLATFORM=offscreen ctest -R '^module_registry$' -j1` → **Failed（pre-existing）**：该测试即 `modules.py check --build-dir <build> --json` 的包装（tests/CMakeLists.txt:26236-26240），失败根因 = D-03 的 108 个基线未登记目标，与本 track 无关（问题集 delta=0）。同理 `include_root_policy`（check_includes.py 包装）亦基线即红。两者在 PR_BODY 顶部披露清单内。

## P7 收尾 — local-gate（分支现状，D-14(a)）

- 命令：`flock /tmp/exp-rs-phase8-build.lock bash scripts/local-gate.sh --fast`（分支 `f7e45ce055`，master 基线 `12906c22f` 未变）→ **exit 1**。逐步：

| 步骤 | 结果 | 说明 |
|---|---|---|
| configure | PASS | 已配置（`.build/linux-dev`） |
| build | **FAIL** | `FAILED: [code=1] src/gui/libqgis_gui.so.1.0.0` / `collect2: error: ld 返回 1` —— D-10 既有红墙（第 4 次复现，同一位置） |
| ctest | FAIL | "ctest skipped: build did not succeed"（随 build） |
| node | PASS | `tests 153 / pass 133 / fail 0 / skipped 20`；model-runtime-lifecycle 因前提未满足跳过（如实报告） |
| translations | **FAIL** | `FRESHNESS GATE: FAIL (4 problem(s))`——4 条"new untranslated message"全部位于 QGIS 原生类（`QgsAbstractContentCache` ×2、`QgsProjectStoredObjectManagerModel` ×2）。**基线探针坐实 pre-existing**：在 origin/master 的临时 detached worktree 上运行 `python3 scripts/check_translation_freshness.py --repo-root .` → exit 1，**同样 4 条消息逐字相同**（本 track 未改任何源码与 .ts，delta=0） |
| words | PASS | 脚本硬编码的规划目录不属于本 track → not-executed（如实报告） |
| github | PASS | `.github` 零 diff |

- 判定：`local-gate.sh --fast → 退出码 0`（gate 8）在 master 现状下因**两个独立的 pre-existing 红**不可达——(1) gui 链接墙（D-10），(2) 翻译新鲜度（本节）。二者均非本 track 引入；合入 #3003 后 (1) 消除、(2) 仍在。→ DECISIONS D-15。

## P7 收尾完整构建（D-14(d)；取证方式与还原证据）

### 取证状态与还原

| 项 | 值 |
|---|---|
| 合入对象 | `origin/pr-3003-head` = `af04eb69d9`（开放 PR #3003，5 文件；`git merge-tree` 预演无冲突） |
| 合入方式 | `git merge --no-commit --no-ff`，两次；均不 commit、不 push |
| HEAD（合入前 / 合入后 / 中止后） | 第 1 次：`4ec7703816` / `4ec7703816` / `4ec7703816`；第 2 次：`a4c523573d` / `a4c523573d` / `a4c523573d` |
| 中止后 | `git status --porcelain` 0 行；`MERGE_HEAD` 消失；`src/gui/CMakeLists.txt` 中 #3003 的循环出现次数 0 |

原始流水：`verify_notes.log`（被 .gitignore 忽略，摘要如下）。

### 三次调用（同一构建目录增量；构建次数口径 = 基线 1 次 + 收尾 1 次）

| # | 时窗 | 模式 | 推进 | 结果 |
|---|---|---|---|---|
| 1 | 09:52:30–09:55:08 | `cmake --build --preset linux-dev` | `[378/8083]` | `libqgis_gui.so.1.0.0`（152,689,160 B）链接成功——**master 既有墙 #1 被 #3003 打通**；随后 `rs_app_shell_core.dir/main_window_view.cpp.o` 失败（`fatal error: rs_obia_main_window.h`）→ 本拆分缺陷，中止合并 → D-17 修复 |
| 2 | 10:05:12–10:23:41 | 同上 | `[4359/8040]` | **`libsicnu_geo_rs_shell.a`（151,088,482 B，10:17:27）与产品 exe `sicnu_geo_rs`（117,764,480 B，10:17:58）产出**；停在 `tests/test_exprs_plugin_loader.cpp.o`（见下，既有墙 #2） |
| 3 | 10:24:29–10:53:52 | `-- -k 0` | `[3678/3681]` | 除 7 步外全部完成；`command ninja -j2 -n` 显示剩余恰为 7 步 → **8040 步中 8033 步已构建** |

资源：60s 采样 78 次，load1 峰值 6.09、内存峰值 12 GB（-j1 阈值：RSS>70%≈43GB / load>24），全程 -j2。

### shell 子目标首次真编译的产物清点（`.build/linux-dev/src/app/CMakeFiles`）

`rs_app_shell_core` 20（19 + `durable_file_write`）· `workbench` 36（34 + 2 个 classify 适配）· `dialogs` 41 · `maptools` 32 · `widgets` 24 · `shell` 20 · `editing` 44 · `workflow` 7 · `pipeline` 7 · `studio` 12 · `teaching` 5 = **248 个源对象**，每个子目标各 1 个 autogen moc 对象；父库 `sicnu_geo_rs_shell.dir` 只有 `qrc_icons.cpp.o` 与 `qrc_help_content.cpp.o`（零源父库，D-05 / RV-B1）。

### 未能构建的 7 步（4 个测试可执行文件，全部 master 既有；归属逐项有证据）

| 可执行文件 | 失败形态 | 归属证据 |
|---|---|---|
| `tests/test_exprs_plugin_loader` | 编译：`对不完全的类型 sicnu::operators::RSOperator 的非法使用`（:200, :757） | 该 TU 的编译命令与 origin/master **逐字节相同**；`src/sdk/exprs/plugin_interface.h:40` 仅前向声明；文件不在本 PR diff |
| `tests/test_plugin_lifecycle_unload_order_r4` | 编译：`invalid application of 'sizeof' to incomplete type RSOperator` | 编译命令与基线逐字节相同；文件不在 diff |
| `tests/test_mission_runtime_parity`（源在 `mission-runtime-gate/`） | 编译：`objectKindToken 未声明`、`QJsonArray 不完全类型` | 编译命令与基线逐字节相同；目录不在 diff |
| `tests/test_obia_main_window` | 链接：`undefined reference to sicnu::app::GuiJobHandle::* / RsScanPool::*` | 链接行与基线**完全相同**（186 项，diff 为空）；顺序 `libqgis_app_obia.a` → `libtest_fixture_app_shell.a` → `libqgis_app_classify.a`，引用出现在夹具归档之后（静态归档顺序问题）；shell 归档不在其链接行上，与拆分无关 |

另有 3 步 `collect2: fatal error: ld 以信号 11 [段错误]`（`tests/test_layers`、`tests/test_task_center`、`test_study_export`）：链接行与基线相同、不含本拆分的任何归档；**隔离重试各 exit 0（2s / 3s / 1s）**——并发链接负载下的工具链偶发（与 `cmake/raise-compiler-stack.sh` 头注释记载的 "intermittently dies with segfault" 同类；该包装只覆盖编译，不覆盖链接，默认栈 8MB）。

### 合入态下的收尾验证

- **oracle 假阳性的 12 个内嵌目标**（D-16）：`cmake --build --target …` → `ninja: no work to do`、**exit 0**（`test_python_plugin_host` 为 `SICNU_EMBED_PYTHON` 条件目标，本配置未定义）。可执行的 6 个直接运行：`test_pipeline_runner`（110 断言/14 用例）、`test_roi_spectrum_tool`（26/4）、`test_workflow_resume_provenance`（67/2）、`test_georef_dual_window_workbench`（38/7）、`test_product_import_dialog`（82/7）、`test_temporal_scene_model`（23/3）全部通过——"链接聚合父库即可解析符号"成立。
- **链接真实 shell 归档的 9 个测试**：ctest 33/33 通过（`test_recent_projects` 7、`test_recovery_dialog` 8、`test_safe_mode` 5、`test_session_window_wiring` 4、`test_shortcut_editor` 5、`test_start_page_dialog` 4，462.86s）；直接运行 `test_maptool_layer_guard`（17/7）与 `test_bilingual_delivery_ui`（223/3）通过；`test_agent_catalog_locale` 5 条中 1 条失败（子进程 `english_binding_save_failed`，`ConversationCheckpointStore::saveCompleted`，位于 `src/agent`）——其链接行与基线相同，且在**两个不含本拆分的 master 系构建**（worktree `exp-rs-foundation-residual-red-zero-202612` @ `5cd2592bc7`、`exp-rs-foundation-fast-suite-green-202612c` @ `03d14188ea`）上以完全相同的方式失败 → 既有。
- **`local-gate.sh --fast`（合入态）→ exit 1**：configure PASS · **build PASS** · **ctest PASS（58/58）** · node PASS（153 / 138 通过 / 0 失败 / 15 跳过）· translations FAIL（既有 4 条）· words PASS · github PASS。唯一红步 = translations。
- 组件测试 `test_phase8_assembly|test_shell_component_bootstrap|test_component_framework` → 3/3 通过。
- 结构类测试（`test_app_swarm_w4_21` 等 131 用例）→ 129/131，2 个失败均为既有：`llm settings status colors`（断言 `src/agent/llm_settings_dialog.cpp` 源码文本，该文件 diff 为 0 行）、`minute-scale add_test slow tier labels`（offender = `tests/test_local_gate_semantics`，`tests/CMakeLists.txt:20956`，该文件 diff 为 0 行）。`test_buildci_swarm_w2b_{09,21,22,27,32}` 直接运行 53 断言全过。
- `python -m unittest discover -s scripts/dev/tests -t scripts/dev` → **91 tests OK，exit 0**。

### 分支现状（中止合并后）的最终验证

| 检查 | 结果 |
|---|---|
| `check_phase8_processing_shell.py` / `--build .build/linux-dev` | exit 0 / exit 0（`2 parents / 21 OBJECT / tus=505 duplicates=0 missing=0 + 13 domain_*`） |
| `git grep -c 'add_library\(rs_processing_[a-z_]+ OBJECT'` / `rs_app_shell_` | 10 / 11 |
| phase3 / 4 / 5 / 6 / 7、`check_domain_targets`、`check_module_includes`（裸跑） | 全部 exit 0（D-17 改动后复跑） |
| `modules.py check` | exit 1（既有）；问题集与基线逐项相同（delta=0）；library_targets=211 |
| `git diff --name-only origin/master -- .github` / `-- 'src/**/*.cpp' 'src/**/*.h'` | 0 行 / 0 行 |
| GOAL.md 不可判定词 | 0 |
| 存在性断言（两条命令） | 输出均为空 |
| `git diff --name-only origin/master HEAD` | 恰为写入范围 12 个文件 + 7 个规划文档 |

### 清理

`/var/tmp/exp-rs-phase8-cropped-headless_science`（2.5G）与 `…-raster_only`（4.5G）已删除；基线探针 worktree 以不带 `--force` 的 `git worktree remove` 移除；临时 ref `origin/pr-3003-head` 已删除。`.build/linux-dev` 保留（worktree 内的 preset 构建目录，产物为合入态构建）。

## P7 最终提交上的 local-gate（分支现状，`0c5544ab2a`，master 未动）

- `flock /tmp/exp-rs-phase8-build.lock bash scripts/local-gate.sh --fast` → **exit 1**；failed steps：build · ctest · node · translations。
  - build FAIL：`FAILED: src/gui/libqgis_gui.so.1.0.0`（既有墙 #1，第 5 次复现）与 `FAILED: src/plugins/host/…/plugin_host_process_runtime.cpp.o`（#3003 标题的后半句"插件宿主 RSOperator 不完整类型"，同为 master 既有；该 TU 不在本 PR diff）。
  - ctest FAIL：随 build。
  - translations FAIL：既有 4 条（D-15）。
  - **node FAIL（5 个 e2e）——验证构建目录的残留所致，非本拆分**：`pi/` 在本分支 0 文件改动。失败全为驱动真实 MCP 宿主的 e2e，报错 `tests/surface_mcp_host: error while loading shared libraries: libqgis_gui.so.1.0.0: cannot open shared object file`。成因：`surface_mcp_host`（10:17）是 D-14(d) 合入态验证构建留下的二进制；中止合并后本次 local-gate 以 master 源重链接 `libqgis_gui.so` 撞墙，ninja 删除失败产物，残留的宿主二进制随之失去依赖（`ldd` → `libqgis_gui.so.1.0.0 => not found`）。三种状态的 node 步数据点：

| 构建目录状态 | node 结果 |
|---|---|
| 分支现状、无合入态产物（`f7e45ce055`，§P7 首次记录） | PASS：153 / 133 通过 / 0 失败 / 20 跳过（e2e 因无宿主二进制而跳过） |
| 本地合入 #3003（D-14(d)） | PASS：153 / 138 通过 / 0 失败 / 15 跳过（5 个 e2e 实跑通过） |
| 分支现状、含合入态残留产物（最终提交） | FAIL：133 / 5 失败 / 15 跳过（宿主二进制存在但 .so 缺失） |

- 结论：`local-gate.sh --fast → 0`（gate 8）在 master 现状下不可达，红项全部 pre-existing（墙 #1 / #2 的宿主侧、translations）或其残留效应；本 PR 在合入 #3003 后除 translations 外全部转绿。`.build/linux-dev` 保留了合入态产物，待 #3003 合入并 rebase 后的首次完整构建即恢复一致。

## OUT_OF_SCOPE（范围外发现）

| 级别 | 发现 | 证据 | 处置 |
|---|---|---|---|
| P1 | `python3 scripts/dev/modules.py check` 在基线 master 即红：exit 1，108 个 "library target '…' is not in any module"（全部为 Phase 6/7 的 rs_* OBJECT 子目标与 sicni_agent_* 拆分目标未登记 `cmake/modules.json`） | `/tmp/modules_check_baseline.txt` 快照 110 行；BASELINE.md §8 | 不修（超 GOAL 两字段授权）；本 track 保持 delta=0；PR_BODY 顶部标注 |
| P2 | open PR #3003 标题称 master 存在 qgis_gui moc 多重定义与插件宿主不完整类型（红热修未合入） | `gh pr view 3003` 文件清单；本机基线构建为最终裁决（§P0-BUILD） | 若基线构建在本机复现同一红 → 按 runbook 步骤 9 处理；否则记录为"未复现" |
| P2 | 宿主 shell `ninja` 别名 `-j16`（违反 -j2 硬约束的环境陷阱） | `alias ninja` 输出 | 已规避（DECISIONS D-09） |
| P1 | **master 既有墙 #2**（测试树）：`tests/test_exprs_plugin_loader.cpp`、`tests/test_plugin_lifecycle_unload_order_r4.cpp` 对不完全类型 `sicnu::operators::RSOperator` 的非法使用（Phase 0 解环遗留；#3003 只修了插件宿主侧与 `test_plugin_host_process`） | 编译命令与基线逐字节相同（§P7 表） | 不修（`tests/**` 与 `src/sdk` 不在写入范围）；PR_BODY 顶部披露
| P2 | `tests/test_mission_runtime_parity`（`mission-runtime-gate/`）编译失败：`objectKindToken` 未声明、`QJsonArray` 不完全类型 | 编译命令与基线逐字节相同 | 不修；披露
| P2 | `tests/test_obia_main_window` 链接失败：`GuiJobHandle` / `RsScanPool` 未定义——静态归档顺序（夹具归档被扫描早于 `qgis_app_classify` 的引用） | 链接行与基线完全相同（186 项） | 不修（`tests/CMakeLists.txt` 不在写入范围）；披露
| P2 | `test_agent_catalog_locale`：子进程 `english_binding_save_failed`（`ConversationCheckpointStore::saveCompleted`，`src/agent`） | 在两个不含本拆分的 master 系构建上同样失败 | 不修；披露
| P2 | `test_app_swarm_w4_21::x-ag-01-p3-5`（`src/agent/llm_settings_dialog.cpp` 源码文本断言）与 `test_buildci_swarm_w6b_55` 的 slow-tier 标签（offender `test_local_gate_semantics`） | 被断言文件相对 origin/master 的 diff 为 0 行 | 不修；披露
| P3 | 链接期 `ld` 偶发 SIGSEGV：`cmake/raise-compiler-stack.sh` 只为编译提升栈上限，链接命令走裸 `c++`（默认 8MB 栈） | 隔离重试 exit 0 | 环境项；记录供 toolchain 维护者参考
| P3 | `test_build_wiring_drift` 规则 3 要求测试在顶层 `tests/CMakeLists.txt` 注册，与 `tests/components/` 目录惯例冲突（基线已 2 个 offender） | D-16 | oracle 归属其他 track；披露 |
| P2 | `test_build_wiring_drift` 规则 11 不追踪 `$<TARGET_OBJECTS:>`（本 PR +51 offender，均为假阳性；Phase 5/6/7 在基线已有同类） | D-16；§P7 12 个内嵌目标链接与运行通过 | 建议后续让 oracle 识别聚合父库；披露 |

## 预算日志（phase 超出 1.5× 分配时追加）

（暂无）

## Exit（runbook 第 6–7 步）

- `git push -u origin zcode/componentize-phase8-processing-shell-202612` → **exit 0**（新分支，15 个提交，未 force）。
- `gh pr create --base master --head zcode/componentize-phase8-processing-shell-202612 --title "refactor(build): 组件化 Phase 8 —— 拆分 sicnu_processing（278 TU）与主壳剩余域，裁剪配置本机验证" --body-file .planning/componentize-phase8-processing-shell-202612/PR_BODY.md` → **exit 0** → **PR #3015**：https://github.com/WindWang2/exp-rs/pull/3015
- 未 merge；未读取任何 PR 检查状态或 CI 运行结果。worktree 保留至合入。
- 预算：全程未触发"phase 超 1.5× 分配"的上报条件（各 phase 的实际消耗未逐 phase 计量，如实说明：本 track 未做逐 phase 的 token 计量，仅记录了各 phase 的命令与产物）。
