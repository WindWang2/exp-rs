# test: 全量套件残余清零 —— 5 个基线红目标、3 条范围外 P1（嵌入 Python 构建线等）与 lab14 配方 preflight

> 状态词表：`fixed` / `closed-as-passing` / `deferred-owned-by-<track>` / `needs-domain-ruling` / `wontfix-environment`；本 PR **open = 0**。
> **未使用 CI，验收全部来自本地命令**：全程未读取任何远端运行结果或 PR 检查状态（No-CI 硬规则）；每条结论对应 `.planning/foundation-residual-red-zero-202612/EVIDENCE.md` 中的命令 + 退出码。

## 交付范围（13 行处置台账，`docs/development/master-residuals.md` GOAL-03 节）

- **5 个基线红目标**：
  1. `test_m2_dialog_stress` —— **实红**（`M2 Batch B :550 REQUIRE( dlg.minimumWidth() >= 500 )` → `0 >= 500`，`ProductImportDialog`）。归因：#2928（`8e6efac529`）有意删除硬编码 `setMinimumWidth(560)`，但该对话框从未接入设计系统 `SicnuUi::polishDialog`（兄弟对话框均靠它兜底）→ 迁移遗漏；产品修复一行 `SicnuUi::polishDialog( this, 560 )`，**断言逐字不动** → `fixed`（D-010）；
  2. `test_batch_processing_dialog` —— 全覆盖 7/7 绿（含 #2996 所记两个 `[layout]` 用例）→ `closed-as-passing`；
  3. `test_edit_roi_semantics` —— 夹具双哨兵（255/1255）违反 GeoTIFF 单 GDAL_NODATA 约束（GDAL 官方警告实证），重开后 band1 哨兵失标 → 夹具共享 255 哨兵；**产品 `RsRoiSemantics` 无缺陷**；oracle 断言逐字保留 → `fixed`；
  4. `test_mission_runtime_parity` —— pi 源钉住清单新增 `asset` 族（GOAL 05）→ 测试侧 needle 更新（整串精确断言不减）→ `fixed`；二进制全量 6/6；
  5. `test_obia_main_window` —— 两层断链：①#3003 的 libqgis_gui 多重定义（其文件归 #3003，本 PR 零提交 src/gui，本地未提交解锁见下）；②归档序断链：`a1029d69d9` 让 classify 主窗口引用 GuiJobHandle/RsScanPool，而定义 TU 所在 `test_fixture_dialog` 在链接线上排于 `libqgis_app_classify.a` 之前 → `qgis_app_classify` 提为直接依赖并置于夹具之前 → `fixed`。
- **3 条范围外 P1**：
  6. `qgis_python.cpp:827` —— `QStringConverterBase::Flag::ConvertInvalidToNull` + 显式指针/长度 `toUnicode`（QtCore5Compat 下语义逐字保留）；编译探针 rc=1→0；
  7. `test_build_wiring_drift` Rule 11/13 —— 门禁六缺陷修复（PARSE_ARGV erase+2 本体、helper 位置参数别名、list(APPEND) 折叠、`$<TARGET_OBJECTS:>` 承载边、Rule 11 定义点归属、Rule 13 显式 qt6_wrap_cpp）+ 3 条 #2994/#3000 真实漂移修复；3 个人造违规 SECTION 证明规则仍报错；pristine 基线 221 违例 → 0；
  8. `test_build_debt.py` —— `--allowlist`（schema + stale/dup/坏 JSON 退出码契约）；`test_fixture_python_host` 夹具清偿 7 条双编源（debt 8→2）；未登记债务仍 exit 1。
- **清单 9–11**：lab14 preflight 编译器侧裁决（`required_operators` 恒 = 可执行 operator 阶段，#2480 手工对齐永久化；再生成后 `--check` 0 drifted、15 artifacts 仅 lab14 变更）；mission wired 用例（同 4）；`test_network_probe` 新增真 fetcher 打 loopback 用例（#2991 遗留 5 清偿）。
- **P2 ×2**：`execution_id.h` `closed-as-passing`（危害已结构性解决）；`test_gdal_errors.cpp` `closed-as-passing`（线索已失效，仅删残留 include）。

## 基线漂移声明（GOAL 撰写后 master 合入 #2994/#3000）

1. **`libqgis_gui.so` 断链（开放 PR #3003 标题缺陷）**：`qgsbrowserdockwidget_p.cpp` 误列 `QGIS_GUI_PRIVATE_HDRS` → 双重 AUTOMOC multiple definition。该文件属 #3003 写范围 → 本 PR **不提交 src/gui/CMakeLists.txt**（每次提交前后断言 `git show --stat` 无该文件）；本地以未提交解锁绕行以完成验证（`.o` 归位 QGIS_GUI_SRCS + orphan-header 规则识别 `_p.h→X.cpp` 伴生约定，对账守卫 775=775）。若 #3003 先合入，rebase 后本 PR 直接丢弃该本地改动。
2. **门禁 221 条 pristine 违例**：#2994/#3000 的库拆分/provider 搬迁让"读 CMake 文本"门禁在 master 大面积变红（`git stash` 复测 exit 42/221 证明与本 track 无关）→ 随 item-7 修复（见上 7）。

## 验证（本地）

- 定向（**全覆盖**，审查 #3 纠正子集正则后）：M2 5/5（修复后）、Batch 7/7、obia 14/14、mission 6/6、edit_roi 5/5；门禁 wiring 12/12（含 3+1 个人造违规 SECTION）、w6b 23/23、drift-free 1/1、teaching 4/4、gdal ×2 各 8/8、probe 12/12。注册名注记：对话框/窗口/mission/probe 族按纯 TEST_CASE 名注册，`ctest -R '<目标名>'` 会空匹配且 exit 0（假绿）——本 PR 所有证据改用全覆盖模式。
- 收尾：`python scripts/dev/run_fast_suite.py` 单次全量快速套件（独占资源）→ **passed 13120 / failed 9 / skipped 40 / Not Run 0，总耗时 5342.6 s**（66 块）。9 条失败：2 条属本 PR 目标且已修复（`M2 Batch B` = item-1，套件跑的是修复前二进制；`wiring …(mutation)` = 审查修复的瞬态中间态）——修复后 `--chunks 29,37` 重跑各 200/200 passed（聚合终态 **13122 / 7 / 40 / 0**）；剩余 7 条为 master 既有漂移（下表）。
- `bash scripts/local-gate.sh --fast` → **exit 0**（7 步全 PASS；首轮 translations 步因 master 既有 4 条未收录的 vendored QGIS 字符串而红，本 PR 顺带补录 `.ts`——与前一 track `58a8069639` 同类维护）；`.github/**` 对 origin/master 零 diff（`git diff --name-only origin/master -- .github` → 无输出）。
- 存在性断言两条（`docs/agents/goal-template.md`）→ 均空输出。

## 未通过（fast suite 剩余 7 条，均非本 PR 引入）

| 用例 | 类别 | 复现命令 | 理由 |
| --- | --- | --- | --- |
| `test_app_swarm_w4_21::x-ag-01-p3-5: llm settings status colors come from design tokens` | master 既有漂移（源钉住） | `ctest -R 'llm settings status colors'` | `src/agent/llm_settings_dialog.cpp` 缺 `statusOk( SicnuUi::Tokens::themeIsDark`；被钉文件零触碰，`src/agent/**` 属 #3002 写范围 |
| `test_mixed_swarm_w4_34::expression line edits validate for real…` | master 既有漂移（源钉住） | `ctest -R 'expression line edits validate'` | needle `parserError() const { return true; }` 缺失；被钉文件零触碰 |
| `test_buildci_swarm_w6b_55::minute-scale direct add_test gates carry explicit slow tier labels` | master 既有漂移（登记表） | `ctest -R 'minute-scale direct add_test gates'` | 唯一违规名 `test_local_gate_semantics`（master 的 add_test 缺 `LABELS SLOW`）；该行零触碰 |
| `test_xui02_theme_scaling_bypass` | master 既有漂移（棘轮基线） | `ctest -R '^test_xui02_theme_scaling_bypass$'` | `rs_georef_flowchart_widget.cpp: stylesheet_font shrank 5 -> 2 — debt repaid! update baseline.json`；债务减少型，被钉文件零触碰 |
| `test_local_gate_semantics` | master 既有漂移（local-gate 自测） | `ctest -R '^test_local_gate_semantics$'` | pass-path 夹具 exit 1；`scripts/local-gate.sh` 零触碰 |
| `module_registry` | master 既有漂移（#3000 库拆分登记） | `ctest -R '^module_registry$'` | `rs_analysis_*`/`rs_classify_*`/`rs_georef_*` 新库目标 not in any module；被检文件零触碰 |
| `ci_gate_scripts` | master 既有漂移（期望过时） | `ctest -R '^ci_gate_scripts$'` | 期望 `model-runtime-lifecycle: not-executed`，脚本已演进为 `PASS (included per GOAL 05 WP C)`；零触碰 |

## 资源纪律

`cmake --build` 全程 preset 上限 `-j2`；ctest 一律 `-j1` + `QT_QPA_PLATFORM=offscreen`；网络类新用例仅连接 loopback（worker 线程 `QTcpServer` 假 WMS-CAPS）；不新增 ADR/第三方依赖/构建选项；master 只读；无 force push。
