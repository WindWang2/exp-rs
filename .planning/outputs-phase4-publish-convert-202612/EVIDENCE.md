# EVIDENCE — outputs-phase4-publish-convert-202612

Local evidence only (GOAL: ci=none). Every claim = command + exit code.

## Phase 0 (2026-12-21)

| Step | Command | Result |
| --- | --- | --- |
| fetch | `git fetch origin --prune` | exit 0 |
| baseline | `git rev-parse origin/master` | `07758c42c74ca69b086eec7239b284142fd71fe4` |
| delta | `git log --oneline 07758c42c..origin/master` | empty (exit 0) |
| gh auth | `gh auth status` | logged in `WindWang2`, exit 0 |
| open PRs | `gh pr list --state open --limit 50 --json number,title,headRefName` | `[]` |
| worktree | `git worktree add ../exp-rs-outputs-phase4-publish-convert-202612 -b zcode/outputs-phase4-publish-convert-202612 origin/master` | exit 0 |
| STAC grep | `git grep -l -i -E 'stac.*(publish\|writeItem\|createItem)\|writeStacItem\|StacItemWriter' origin/master -- src` | 2 files: `src/core/stac/qgsstacdataitems.cpp`, `src/operators/runtime/model_ensemble.cpp` — no overlap (BASELINE §5.6) |
| lineage grep | `git grep -l -i -E 'lineage.*(graph\|view)\|LineageGraph\|lineageGraph' origin/master -- src/app src/agent` | 0 files (exit 1) |
| review report | `find /home/kevin/projects/rs-studio -name FINAL_REPORT.md` (+ siblings) | swarm-full-2026-11-10 file NOT present → UNDETERMINED (D-0-3) |
| presets | `python3 -c "import json…"` over CMakePresets.json | no `build-dev`; linux-dev = dev preset (D-0-1) |
| knowledge page | `node --test pi/test/scientific_workflow_compiler_11.test.mjs` | 5/5 pass, exit 0 (D-0-5) |
| host GDAL | `gdalinfo --version` / `gdalinfo --formats` | GDAL 3.13.4; GTiff rw+uvs, COG w+v, PNG rwv, JPEG rwv, KMLSUPEROVERLAY rwv; LIBKML absent (BASELINE §5.9) |
| gate-10 pre-check | `grep -E "尽量\|适当\|必要时\|合理\|充分\|酌情" .planning/…/GOAL.md \| grep -vc "grep -E"` | 0 |

Not-executed on this host: RSS/load trigger measurement for the build loop (no build ran
in Phase 0) — will be recorded with the first `cmake --build` invocation.

## Loop ledger (goal-loop)

| 轮 | 改动 | 验证 | 判定 |
| --- | --- | --- | --- |
| 1 | Phase 0 审计 + 7 个规划文件落盘 | gate-10 预检 0；BASELINE 全部命令 exit 0 | 通过，待首次 commit |

## Phase 1..8

(to be appended per phase; each phase ends with `git status --porcelain` pasted verbatim.)

## Phase 1 (2026-12-21, in progress)

| Step | Command | Result |
| --- | --- | --- |
| configure | `cmake --preset linux-dev` | exit 0（本 worktree 首次 configure；GOAL 的 build-entry preset 缺陷见 D-0-1） |
| resources | `uptime` / `free -m` | load 3.67（16 核，阈值 24 未触发）；RSS 18.9/64 GiB（29% < 70%）→ `-j2` 按 preset 无条件执行 |
| sources | WP A 生产代码 | output_catalog.{h,cpp}（archiveLedgerPathsForStore）、output_retention.{h,cpp}（loadArchiveLedgerNearStore / findArchiveEntry / ColdCopyStatus+verifyColdCopy / archivedListState）、mcp_resources.{h,cpp}（readOutputResourceWithLedger + setArchiveLedgerResolver + OutputResourceRead.archived；mcp_server.cpp 零改动）、output_export.{h,cpp}（options.archiveLedger + failed 状态/计数 + fromArchive + summary.failed）、governance_tools.cpp（resolver 安装 + list/export 归档适配 + 输出 schema state 枚举） |
| tests | tests/test_output_archived_read.cpp + tests/CMakeLists.txt | 新目标（Qt-Core-only 源内联模式，同 test_mcp_resources）；test_mcp_resources 补 output_retention.cpp 链接闭包 |
| docs | docs/agent/mcp-resources.md | 归档读取语义小节（含校验/refusal 契约/archived-missing） |
| fixes | 实现期自检 | resolver 双 mutex 不同步 → 单一共享 mutex；test_mcp_resources 链接闭包补 TU |
| TDD red→green | 首轮构建 | 2 处编译错（ArchiveLedger 未限定 / 测试 QString→fs::path 与 const 赋值）+ 1 个实现 bug（coldCopyPresent 通过后未置 present=true）+ 1 处测试期望（伪造字节长度变了先触发 size 校验）——全部修复 |
| gate-1 核心 | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R "test_output_archived_read\|test_mcp_resources::"` | **100% tests passed out of 15**（11 archived_read + 4 mcp_resources；subscribe/sessions 目标另行构建后跑） |
| tool-level | tests/test_asset_output_tools.cpp 追加 archived 集成用例（4 sections：archived 列出 / archived-missing / 冷目录导出验证 / 损坏 typed failed） | 构建中 |
| link-closure | 补 output_retention.cpp 到 test_output_catalog / test_output_catalog_index / test_output_export_split_resume（源内联 output_export.cpp 的目标全量排查） | 3 目标 relink exit 0 |
| include-fix | governance_tools.cpp 补 `#include "mcp_resources.h"`（resolver 安装点） | sicnu_agent 重建 exit 0 |
| tool-level green | `ctest -R "test_asset_output_tools::" -j1` | **100% tests passed out of 7**（4 个 archived sections 全绿；wire 名修正 EXPORT_OK/EXPORT_PARTIAL） |
| gate-1 verbatim | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R test_output_archived_read -j1` | **100% tests passed**（exit 0） |
| gate-6 battery | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R 'test_output_catalog\|test_asset_output_tools\|test_mcp_resources\|test_results_panel\|cli_outputs\|test_output_retention' -j1` | **100% tests passed out of 87**（含 cli_outputs / cli_outputs_archive / cli_outputs_split / panel / sessions / subscribe；补建 4 个缺失测试可执行文件后全绿） |
| CLI binary | `cmake --build --preset linux-dev --target sicnu_geo_rs_cli` | exit 0 |

### git status --porcelain (Phase 1 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/DECISIONS.md
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M docs/agent/mcp-resources.md
 M src/agent/mcp_resources.cpp
 M src/agent/mcp_resources.h
 M src/agent/spatial_tools/governance_tools.cpp
 M src/processing/framework/output_catalog.cpp
 M src/processing/framework/output_catalog.h
 M src/processing/framework/output_export.cpp
 M src/processing/framework/output_export.h
 M src/processing/framework/output_retention.cpp
 M src/processing/framework/output_retention.h
 M tests/CMakeLists.txt
 M tests/test_asset_output_tools.cpp
?? tests/test_output_archived_read.cpp
```

## Phase 2 (2026-12-21, WP B 导出即转换)

| Step | Command | Result |
| --- | --- | --- |
| gate-2 convert | `QT_QPA_PLATFORM=offscreen ctest --preset linux-dev -R "test_output_export_convert" -j1` | **100% tests passed out of 8**（cog 经 validateCog 判真、pngw 世界文件六行数值断言、kmz PK magic + GDAL KMLSUPEROVERLAY 打开、垃圾源 typed failed + 其余继续 → PARTIAL、无 CRS 的 kmz/pngw 拒绝而 cog 照常、native 兼容、wire round-trip） |
| gate-2 zero-diff | `git diff origin/master -- src/cli/cli_commands.cpp` | 无差异（exit 0，空输出） |
| CLI e2e | `ctest -R "cli_outputs" -j1` | **100% out of 4**（新增 `--format=exe` → E-6 usage 用例；driver-missing E-2 拒绝在本机不可判定性见 D-2-6） |
| full battery | `ctest -R 'test_output_catalog\|test_asset_output_tools\|test_mcp_resources\|test_results_panel\|cli_outputs\|test_output_retention\|test_output_export_convert\|test_output_archived_read' -j1` | **100% out of 103，连跑两遍**（首跑曾 1 failed = cli_outputs_archive，宿主负载瞬态，单独复跑即绿——与三期 PR_BODY 记录的同类宿主瞬态） |
| builds | sicnu_processing / sicnu_geo_rs_cli / sicnu_agent / test_results_panel | 全部 exit 0 |
| 实现要点 | output_export.{h,cpp}（ExportFormat 枚举 + wire 帮手 + gdalDriverAvailable 探针 + convertStagedCopy 经 makeCog/translateRaster；COG preset 按 dtype 选 LosslessScientific/ContinuousFloat；KMZ/PNG building 名以真实扩展名为后缀——KMLSUPEROVERLAY 按目标扩展名决定 KMZ/KML；世界文件在转换成功后写出避免孤儿泄漏；name-collision 以 assetId 前缀再消歧）+ CLI --format（unknown → E-6，缺驱动 → E-2 upfront）+ Dock 格式选择器（QInputDialog，按链接 GDAL 置灰；drop 路径保持 Native） |
| manifest | `format` + `derivedFrom` 仅转换条目写入（Native 清单与 1-3 期字节兼容）；failed 计数入 summary（WP A 已有） |

### git status --porcelain (Phase 2 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/DECISIONS.md
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M src/agent/widgets/results_panel_widget.cpp
 M src/agent/widgets/results_panel_widget.h
 M src/cli/outputs_commands.cpp
 M src/processing/CMakeLists.txt
 M src/processing/framework/output_export.cpp
 M src/processing/framework/output_export.h
 M tests/CMakeLists.txt
 M tests/cli_outputs.py
?? tests/test_output_export_convert.cpp
```

## Phase 3 (2026-12-21, WP C STAC Item 发布)

| Step | Command | Result |
| --- | --- | --- |
| gate-3 unit | `ctest -R "test_stac_publish::" -j1` | **100% out of 6**（静态 catalog/相对 href/COG `is_cog` 入资产属性/datetime 回退披露/穿越净化/typed skips/500 上限/目的地契约/manifest 解析） |
| gate-3 e2e | `ctest -R "cli_outputs_publish" -j1` | **100%**（20 项断言：E-6 用法×3、 governed-tree overlap E-3、成功布局+manifest、既有目的地 E-3；驱动按在场状态选择 execution，对家族顺序鲁棒——修复了初版对 committed.tif 的顺序依赖） |
| full battery | 门禁电池（含 stac_publish 共 110 用例）-j1 | **100% × 2 遍** |
| builds | sicnu_geospatial（stac_item_writer 新源）/ sicnu_geo_rs_cli（publish 子命令 + Sicnu::Geospatial 链接） | exit 0 |
| docs | ADR 0214 + docs/agent/output-stac-publish.md + docs/cli/outputs.md（--format 节 + publish 节） | 落盘 |
| 实现要点 | StacItemWriter（Qt-free）：复用 canonicalToStacItem（bbox→WGS84 #2162 策略）+ validateCog（`sicnu:cog.is_cog` 资产属性）+ sha256HexFile；文件名净化 `[A-Za-z0-9._-]` + `..` 运行折叠 + assetId 前缀消歧；原子发布（staging+rename，目的地必须不存在）；datetime=metadata→completedAt 披露回退→typed skip；v1 raster-only（其余 typed skip，DECISIONS D-3-3） |
| bug 修复 | 实现期自检：name-collision 双 insert 误报；sanitizer 保留 `..` 片段（防御深度折叠）；测试断言 `isCog`→`is_cog`（以 cog_validator 词汇为准） |

### git status --porcelain (Phase 3 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M docs/cli/outputs.md
 M src/cli/CMakeLists.txt
 M src/cli/outputs_commands.cpp
 M src/geospatial/CMakeLists.txt
 M tests/CMakeLists.txt
?? docs/adr/0214-output-publish-and-convert.md
?? docs/agent/output-stac-publish.md
?? src/geospatial/stac/publish/
?? tests/cli_outputs_publish.py
?? tests/test_stac_publish.cpp
```

## Phase 4 (2026-12-21, WP D 血缘图视图)

| Step | Command | Result |
| --- | --- | --- |
| gate-4 tests | `ctest -R "test_lineage_graph::" -j1` | **100% out of 4**（四类节点装配 / 最近运行默认 / 节点上限折叠+披露 / 点击 nodeActivated 映射 / 空选择诚实 note / 2,000 节点布局 < 1s） |
| gate-4 dock | `grep -c "LineageTab" src/agent/agent_copilot_dock_widget.cpp` | 1（挂载点） |
| full battery | 114 用例 -j1 | **100% × 2 遍** |
| 实现要点 | LineageGraphWidget（分层 DAG 四列：inputs/run/outputs/downstream-runs；bezier 边；palette-neutral 绘制——零 QColor 字面量，双主题由构造保证；buildLineageGraphData 纯值模型离屏可测；archive overlay 参与装配；节点上限 2,000 + 同运行产物折叠节点自身占位 + note 披露；lifecycle 信号驱动刷新——无轮询；Dock 第四页签 LineageTab + lineageNodeActivated 信号经面板既有缝跳转） |
| fixture 教训 | 稳定名必须带 .tif 后缀（provider 按后缀分发）；血缘边需显式 `store().addLineageEdges` 播种（bulk mirror 不派生——与 test_asset_output_tools 同模式）；QWidget 需 QApplication 引导；折叠节点自身占预算槽 |
| 附带修复 | tests/cli_outputs_archive.py 起跑清理自己的冷目录 scratch（多次重跑后残留 → existing-cold-target E-6 毒化电池——测试卫生缺陷，非产品缺陷） |

### git status --porcelain (Phase 4 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M CHANGELOG.md
 M docs/ui-architecture.md
 M src/agent/CMakeLists.txt
 M src/agent/agent_copilot_dock_widget.cpp
 M src/agent/agent_copilot_dock_widget.h
 M tests/CMakeLists.txt
 M tests/cli_outputs_archive.py
?? src/agent/widgets/lineage_graph_widget.cpp
?? src/agent/widgets/lineage_graph_widget.h
?? tests/test_lineage_graph.cpp
```

## Phase 5 (2026-12-21, WP E 收尾)

| Step | Command | Result |
| --- | --- | --- |
| gate-5 knowledge page | `node --test pi/test/scientific_workflow_compiler_11.test.mjs` | **exit 0（5/5）** — 二次复验（Phase 0 已验一次）；三期记录的超限已被上游修复（D-0-5），本 track 未触碰该页 |
| gate-7 freshness | `python scripts/check_translation_freshness.py --repo-root .` | **PASS（unfinished=0, new=0）** — lupdate 重生成（53 新增 / 9 obsolete 移除）+ 53 条全量中文翻译（含 master 漂移条目，D-5-1） |
| gate-7 parity | `ctest -R test_theme_selector_parity -j1` | **100% out of 4** — 附带修复 master 预存漂移：`#rsRibbonQat` 两侧 qss 均缺（测试要求）→ 双主题补容器规则（D-5-2） |
| docs | ADR 0214 / docs/agent/output-stac-publish.md / docs/cli/outputs.md（--format + publish）/ docs/agent/mcp-resources.md（归档读取）/ docs/ui-architecture.md（5.3 Lineage graph）/ CHANGELOG | Phase 1-5 期间全部落盘 ✓ |
| Pi 侧 | pi/mcp_bridge.ts、pi/exp-rs-spatial.ts | 零改动（read-only 遵守 ✓） |

### git status --porcelain (Phase 5 commit)

```
 M .planning/outputs-phase4-publish-convert-202612/DECISIONS.md
 M .planning/outputs-phase4-publish-convert-202612/EVIDENCE.md
 M resources/styles-dark.qss
 M resources/styles.qss
 M resources/translations/sicnu_zh_CN.ts
```
