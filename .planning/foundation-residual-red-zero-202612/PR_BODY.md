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

- 定向（**全覆盖**，审查 #3 纠正子集正则后）：M2 5/5（修复后）、Batch 7/7、obia 14/14、mission 6/6、edit_roi 5/5；门禁 wiring 12/12（含 3+1 个人造违规 SECTION）、w6b 23/23、drift-free 1/1、teaching 4/4、gdal ×2 各 6/6、probe 9/9。注册名注记：对话框/窗口/mission/probe 族按纯 TEST_CASE 名注册，`ctest -R '<目标名>'` 会空匹配且 exit 0（假绿）——本 PR 所有证据改用全覆盖模式。
- 收尾：`python scripts/dev/run_fast_suite.py` 单次全量快速套件 → （FAST_SUITE 结果待回填：passed / failed / skipped / Not Run / 总耗时）。
- `bash scripts/local-gate.sh --fast` → （待运行，回填退出码）；`.github/**` 对 origin/master 零 diff（`git diff --name-only origin/master -- .github` → 无输出）。

## 资源纪律

`cmake --build` 全程 preset 上限 `-j2`；ctest 一律 `-j1` + `QT_QPA_PLATFORM=offscreen`；网络类新用例仅连接 loopback（worker 线程 `QTcpServer` 假 WMS-CAPS）；不新增 ADR/第三方依赖/构建选项；master 只读；无 force push。
