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

### 编译探针（Phase 0 步 8）—— 基线（修复前）rc=1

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

（构建完成后逐项粘入：5 个基线红目标、`test_buildci_swarm_w6b_01`、mission 用例、`test_build_wiring_drift`、`test_build_debt.py`）

## OUT_OF_SCOPE

（暂无）

## 预算记录

| 阶段 | 时钟 | 说明 |
| --- | --- | --- |
| R0 | 23:40 起 | configure + 基线构建 + 审计读 |
