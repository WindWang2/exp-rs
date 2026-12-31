# EVIDENCE — teaching-magic-wand-and-background-export-202612

证据纪律：每条能力声明 → 本地命令 + 退出码；未执行项显式标 not-executed。无 CI 读取。

## Phase 0 — 基线（2027-01-01）

| 命令 | 结果 |
| --- | --- |
| `git fetch origin --prune` | exit 0；`origin/master` = `f4ac91982bba75a003942fe069fea6143cb6db0d`（较 GOAL 基线 `8610e22ff` 前进 10 提交，清单见 BASELINE §1） |
| `gh auth status` | Logged in (WindWang2, https, keyring) |
| `gh pr list --state open --limit 50 --json number,title,headRefName,baseRefName` | `[]` → 0 条开放 PR |
| `gh pr view 3022 --json title,body` | AG3-02-F06 裁决原文在案（asset:export 不下放 / 两工具下放 + 两项对等保障） |
| `cmake --preset linux-dev` | exit 0（worktree `.build/linux-dev`） |
| `ctest -N -R '^phase_gates$'` | 匹配 1（#1779） |
| `ctest -N -R '^module_registry$'` | 匹配 1（#1777） |
| `ctest -N -R 'test_classification_studio_widget::'`（二进制未建时） | 匹配 0（发现依赖目标构建；构建后重记） |
| `ctest -N -R 'test_asset_output_tools::'`（二进制未建时） | 匹配 0（同上） |

基线定向构建：`cmake --build --preset linux-dev -j2 --target test_classification_studio_widget
test_asset_output_tools test_swipe_map_tool test_roi_spectrum_tool` → 结果与退出码见下
（构建资源监测：load 每 60 s → /tmp/track05_buildlog.txt，摘要粘本节。首段监测脚本的
RSS 求和 awk 模式有误（RSS 列恒 0，not-executed 如实记录）；后续构建改用
`ps -eo rss,comm --sort=-rss | awk '$2 ~ /^(ninja|cc1plus)$/ {s+=$1} END {print int(s/1024)}'`）。
共享宿主（16 核）存在并行 epic：构建期间 cc1plus 进程数 5–10、load 3–6.5，
本 track 构建严格 `-j2`。vendored qgis_core/qgis_gui 为冷编译（ccache 对该树大量 miss，
`ccache -s`: 直接命中率 ~46%）→ 基线构建以 vendored 栈为主耗时。

（待补：Phase 4 门禁全集与最终 rebase 复验。）

## 工作包提交与定向测试（实现轮，2027-01-01）

构建收敛过程（如实记录）：实现首轮 5 个编译/链接缺陷（governance 替换的类结构残片、
host 未限定 `spatial_tools::SpatialToolResult`、Catch2 断言内 `||`、`GuiJobHandle` 全局
作用域误前向声明、Q_OBJECT 头的 moc 未生成）——分别以类结构修复、限定名、括号、
`sicnu::app::` 前向声明、链接 `test_fixture_dialog`（fixture 的 qt6_wrap_cpp 对
`gui_job_adapter.h` 做了 tests/ 目录级 SKIP_AUTOMOC，自编该 TU 必须链 fixture，
见 tests/CMakeLists.txt:494 注释）解决；最终 `cmake --build --preset linux-dev -j2
--target test_magic_wand_core test_magic_wand_map_tool test_asset_export_background
test_classification_studio_widget test_asset_output_tools` → exit 0。

测试用例修正（如实记录）：夹具原始字符串头行重复（SIGABRT 根因）＋
`parseMaskFixture` 用 `mask.size()/width` 做行号（常数，越界 abort）→ 独立行计数；
阈值用例期望 4→14（全 100 场景只有 1 个远点）；连通性用例数据重排（相似度恒对比
种子而非邻居链）；hole 解析期望 15→11（4×3 矩形减洞）；地图工具 `lastTaskId` 改为
提交时捕获（GuiJobHandle 终态自清 taskId）；导出测试的 executionId 必须为
`task-<数字>` wire 形式；两个 QtConcurrent 用例补 `QCoreApplication`（queued
finished 信号依赖事件循环）；竞态用例目的地需非空（POSIX rename 会原子替换空目录，
与内核行为一致）；重型资产 8000²→4000²（慢盘墙钟）。

| 命令（均在 `.build/linux-dev`，QT_QPA_PLATFORM=offscreen，-j1） | 结果 |
| --- | --- |
| `ctest -N -R 'test_magic_wand_core::'` | 匹配 **10** |
| `ctest -N -R 'test_magic_wand_map_tool::'` | 匹配 **5** |
| `ctest -N -R 'test_asset_export_background::'` | 匹配 **6** |
| 合并 `ctest -R 'test_magic_wand_core::|test_magic_wand_map_tool::|test_asset_export_background::|test_classification_studio_widget::|test_asset_output_tools::' -j1` | **100% tests passed out of 37**（20.68 s） |
| `ctest -R 'test_classification_studio_widget::' -j1`（重构后回归） | 100% passed（9/9，与基线同匹配数） |
| `ctest -R 'test_asset_output_tools::' -j1`（asset:export 断言回归） | 100% passed（7/7） |
| `git diff origin/master -- tests/test_classification_studio_widget.cpp` | 空（gate 1 通过：零改动） |
| `ctest -N -R '^phase_gates$'` / `'^module_registry$'` | 各匹配 1（Phase 4 复验见下） |

夹具对比声明：`test_magic_wand_core` 的 hole 12×12 掩码与 disk 预算 1000 截断掩码
均与基线 scratch dump **逐像元相等**（后者钉住出队序相关的截断构成）；map-tool
parity 用例断言薄封装路径的 `path.contains(像元中心) == core mask`。

### Phase 0 最终结果（补记，2027-01-01）

| 命令 | 结果 |
| --- | --- |
| `cmake --build --preset linux-dev -j2 --target test_classification_studio_widget test_asset_output_tools test_swipe_map_tool test_roi_spectrum_tool` | 4137/4137 步，exit 0（BUILD_EXIT=0） |
| `ctest -N -R 'test_classification_studio_widget::'` | 匹配 **9** |
| `ctest -N -R 'test_asset_output_tools::'` | 匹配 **7** |
| `ctest -N -R '[Ss]wipe'`（swipe/roi-spectrum 目标按基线惯例无 TEST_PREFIX） | 匹配 7（仅体例参照，非本 track 门禁目标） |
| `QT_QPA_PLATFORM=offscreen ctest -R 'test_classification_studio_widget::' -j1` | **100% passed out of 9**（3.91 s），exit 0 |
| `QT_QPA_PLATFORM=offscreen ctest -R 'test_asset_output_tools::' -j1` | **100% passed out of 7**（2.33 s），exit 0 |

### 夹具 dump（重构前输出，scratch 目标已按 runbook 回退）

- `test_scratch_mw_dump.cpp`（含基线 `floodFillMask` 逐字副本）+ tests/CMakeLists.txt
  临时块 → 构建 exit 0 → `QT_QPA_PLATFORM=offscreen ./tests/test_scratch_mw_dump` →
  All tests passed → `/tmp/mw_fixture_{disk_mask,disk_mask4,disk_budget,disk_path,hole_mask,hole_path}.txt`。
- 夹具内容已字面内联进 `tests/test_magic_wand_core.cpp`（hole 掩码 + 预算截断 disk
  掩码，逐像元对比）；disk 路径顶点夹具（`/tmp/mw_fixture_disk_path.txt`）保留备查，
  map-tool 侧 parity 用 `path.contains(像元中心) == mask` 断言（见 A1 用例）。
- scratch 目标与 CMake 块已回退（`git checkout -- tests/CMakeLists.txt` + 文件删除），
  worktree 无残留。

## OUT_OF_SCOPE

（待补：魔棒形态学后处理、多种子生长；导出增量/断点续传；其余随记）

## Budget log

（超 1.5× 阶段配额时按 GOAL 规定追加行；当前：无）
